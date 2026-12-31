#pragma once
#include "../TextFit.h"
#include "../ui-core/JsonText.h"
// Settings > System > Firmware update: one-button OTA from this fork's GitHub
// Releases. The latest release's app image for this board (the asset whose
// name ends in OTA_ASSET_SUFFIX, published by build-solo-firmwares.yml) is
// streamed over verified TLS (the framework's Mozilla CA bundle) straight into
// the idle OTA slot; the device then restarts into it. Settings, contacts and
// messages live outside the app slots and are kept.
//
// Needs Arduino-ESP32 3.x for the CA bundle: the sim says so instead of
// offering the update.
//
// Single-TU fragment: included at the end of ui-lvgl/UITask.cpp.

#ifndef OTA_REPO
  #define OTA_REPO "MarekZegare4/MeshCore-Solo"
#endif

#if defined(ESP32) && defined(OTA_ASSET_SUFFIX) && defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  #define OTA_SUPPORTED 1
  #include <Update.h>
  #include <NetworkClientSecure.h>
  #include <HTTPClient.h>
  extern const uint8_t ota_crt_bundle_start[] asm("_binary_x509_crt_bundle_start");
  extern const uint8_t ota_crt_bundle_end[] asm("_binary_x509_crt_bundle_end");
#else
  #define OTA_SUPPORTED 0
#endif

namespace ota {

enum State : uint8_t { IDLE, CONNECTING, CHECKING, CHECKED, INSTALLING, DONE, FAILED };
static uint8_t s_state = IDLE;
static inline uint8_t loadState() { return __atomic_load_n(&s_state, __ATOMIC_ACQUIRE); }
static inline void storeState(uint8_t st) { __atomic_store_n(&s_state, st, __ATOMIC_RELEASE); }
static char s_msg[96] = "";          // why it failed / what was found
static char s_latest[24] = "";       // the release tag
static char s_url[256] = "";         // the asset's download URL
static uint32_t s_size = 0, s_written = 0;
static uint32_t s_since = 0;         // WiFi connect start / restart countdown
static bool s_newer = false;         // the release is newer than this build
static uint8_t s_job = 0;            // what the task does once the WiFi is up: 1 check, 2 install

// "v1.28" / "1.28.3" / "v2.0-rc1" -> comparable number; 0 when it isn't a
// version (a dev build). A release candidate comes before its release
// (v2.0-rc1 < v2.0-rc2 < v2.0).
static uint32_t versionNum(const char* v) {
  if (*v == 'v' || *v == 'V') v++;
  unsigned a = 0, b = 0, c = 0, rc = 0;
  int n = sscanf(v, "%u.%u.%u", &a, &b, &c);
  if (n < 2) return 0;
  const char* r = strstr(v, "-rc");
  if (r) rc = (unsigned)atoi(r + 3);
  if (rc > 62) rc = 62;
  return (a << 22) | ((b & 1023) << 12) | ((c & 63) << 6) | (r ? rc : 63);
}

#if OTA_SUPPORTED
static TaskHandle_t s_task = nullptr;

static uint8_t failState(const char* m) { snprintf(s_msg, sizeof(s_msg), "%s", m); return FAILED; }
static void fail(const char* m) { storeState(failState(m)); }

static uint8_t check(HTTPClient& http, NetworkClientSecure& tls) {
  if (!http.begin(tls, "https://api.github.com/repos/" OTA_REPO "/releases/latest")) return failState(TR("Bad release URL"));
  http.addHeader("Accept", "application/vnd.github+json");
  int code = http.GET();
  if (code != 200) {
    if (code == 404) failState(TR("No published release yet"));
    else if (code < 0) failState(HTTPClient::errorToString(code).c_str());
    else textfit::fmt(s_msg, sizeof(s_msg), TR("GitHub answered %d"), code);
    http.end();
    return FAILED;
  }
  String body = http.getString();   // tens of KB: lands in PSRAM (large mallocs do)
  http.end();
  const char* b = body.c_str();
  if (!jsonr::findStr(b, "tag_name", s_latest, sizeof(s_latest))) return failState(TR("Unexpected answer from GitHub"));
  const char* a = strstr(b, OTA_ASSET_SUFFIX "\"");   // the asset's "name" comes before its size / URL
  if (!a) { textfit::fmt(s_msg, sizeof(s_msg), TR("%s has no image for this device"), s_latest); return FAILED; }
  const char* sz = strstr(a, "\"size\":");
  const uint32_t size = sz ? (uint32_t)strtoul(sz + 7, nullptr, 10) : 0;
  __atomic_store_n(&s_size, size, __ATOMIC_RELAXED);
  if (!jsonr::findStr(a, "browser_download_url", s_url, sizeof(s_url)) || !size) return failState(TR("Unexpected answer from GitHub"));
  uint32_t have = versionNum(FIRMWARE_VERSION), got = versionNum(s_latest);
  s_newer = !have || got > have;
  return CHECKED;
}

static uint8_t install(HTTPClient& http, NetworkClientSecure& tls) {
  uint32_t written = 0;
  __atomic_store_n(&s_written, written, __ATOMIC_RELAXED);
  if (!http.begin(tls, s_url)) return failState(TR("Bad download URL"));
  int code = http.GET();   // github.com answers with a redirect to its download host
  if (code != 200) {
    if (code < 0) failState(HTTPClient::errorToString(code).c_str());
    else textfit::fmt(s_msg, sizeof(s_msg), TR("Download answered %d"), code);
    http.end();
    return FAILED;
  }
  int len = http.getSize();
  const uint32_t size = __atomic_load_n(&s_size, __ATOMIC_RELAXED);
  if (len <= 0 || (uint32_t)len != size) { http.end(); return failState(TR("Download size doesn't match the release")); }
  if (!Update.begin(len)) { textfit::fmt(s_msg, sizeof(s_msg), TR("No room for the update: %s"), Update.errorString()); http.end(); return FAILED; }
  uint8_t* buf = (uint8_t*)heap_caps_malloc(4096, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!buf) buf = (uint8_t*)malloc(4096);
  NetworkClient* in = http.getStreamPtr();
  uint32_t last_data = millis();
  bool ok = buf != nullptr;
  if (!ok) textfit::copy(s_msg, sizeof(s_msg), TR("Out of memory"));
  while (ok && written < (uint32_t)len) {
    size_t avail = in->available();
    if (!avail || (written == 0 && avail < 16)) {   // the header check below wants its 16 bytes in one read
      if (!in->connected() || millis() - last_data > 20000) { textfit::copy(s_msg, sizeof(s_msg), TR("Download stalled")); ok = false; break; }
      vTaskDelay(pdMS_TO_TICKS(5));
      continue;
    }
    int n = in->readBytes(buf, avail > 4096 ? 4096 : avail);
    if (n <= 0) continue;
    last_data = millis();
    // The image header: ESP magic, and the chip (offset 12, little endian) must be this one.
    if (written == 0 && (n < 16 || buf[0] != 0xE9 || (buf[12] | (buf[13] << 8)) != CONFIG_IDF_FIRMWARE_CHIP_ID)) {
      textfit::copy(s_msg, sizeof(s_msg), TR("Not a firmware image for this chip"));
      ok = false;
      break;
    }
    if (Update.write(buf, n) != (size_t)n) { textfit::fmt(s_msg, sizeof(s_msg), TR("Flash write failed: %s"), Update.errorString()); ok = false; break; }
    written += (uint32_t)n;
    __atomic_store_n(&s_written, written, __ATOMIC_RELAXED);
  }
  free(buf);
  http.end();
  if (!ok) { Update.abort(); return FAILED; }
  if (!Update.end(true)) { textfit::fmt(s_msg, sizeof(s_msg), TR("Image rejected: %s"), Update.errorString()); return FAILED; }
  return DONE;
}

static void task(void*) {
  uint8_t next = FAILED;
  mbedtls_platform_set_calloc_free(lvport::tlsCalloc, heap_caps_free);   // TLS buffers in PSRAM
  {   // the connection is closed at its end, and only then let go of
    NetworkClientSecure tls;
    tls.setCACertBundle(ota_crt_bundle_start, ota_crt_bundle_end - ota_crt_bundle_start);
    tls.setHandshakeTimeout(20);
    HTTPClient http;
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.setConnectTimeout(10000);
    http.setTimeout(20000);
    http.setUserAgent("MeshCore-Solo-OTA");
    next = s_job == 1 ? check(http, tls) : install(http, tls);
  }
  lvport::netLetGo();
  s_task = nullptr;
  storeState(next);   // release after TLS teardown, netLetGo(), and result writes
  vTaskDelete(nullptr);
}

static bool startTask() {
  __atomic_store_n(&s_written, 0u, __ATOMIC_RELAXED);
  storeState(s_job == 1 ? CHECKING : INSTALLING);
  // Idle priority, as the tile fetch (LvglPort.h): HTTPClient only yields
  // with delay(0), which at priority 1 starves IDLE0 into a watchdog reset.
  lvport::netHold();
  if (xTaskCreatePinnedToCore(task, "ota", 12288, nullptr, tskIDLE_PRIORITY, &s_task, 0) != pdPASS) {
    s_task = nullptr;
    lvport::netLetGo();
    fail(TR("Out of memory (update task)"));
    return false;
  }
  return true;
}
#endif

}  // namespace ota

static lv_obj_t* s_ota_latest = nullptr;   // the release found, once checked

static void onOpenOta(lv_event_t* e) { (void)e; s_ui->showOta(); }
static void onOtaButton(lv_event_t* e) { (void)e; s_ui->otaAction(); }

void UITask::showOta() {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  _screen = SCR_OTA;
  buildOta();
}

// Something else holds the WiFi: a scan leaves it up.
bool UITask::wifiInUse() const { return mapview::s_dl.active() || otaBusy() || ota::loadState() == ota::CONNECTING || coverageBusy(); }

bool UITask::wifiCanStop() const {
  return !wifiInUse() &&
         !(ota::loadState() == ota::CHECKED && _screen == SCR_OTA && lvport::wifiAllowed() && lvport::wifiSavedCount() > 0) &&
         !mapview::s_dl.liveNet() && !_wifi_scanning && !s_wifi_test_ms && !_ntp_hold_ms;
}

bool UITask::otaBusy() const {
  const uint8_t st = ota::loadState();
  return st == ota::CHECKING || st == ota::INSTALLING || st == ota::DONE;
}

void UITask::buildOta() {
  lv_obj_t* body = newScreen(TR("Firmware update"), true);
  lv_obj_t* card = infoCard(body);
  infoRow(card, TR("Installed"), FIRMWARE_VERSION);
  s_ota_latest = infoRow(card, TR("Latest release"), "");
  _ota_status = noteLabel(body, "", THEME_FONT_BODY, theme::TEXT);
  _ota_bar = lv_bar_create(body);
  lv_obj_set_size(_ota_bar, LV_PCT(100), 10);
  lv_bar_set_range(_ota_bar, 0, 1000);
  lv_obj_set_style_bg_color(_ota_bar, lv_color_hex(theme::SURFACE), LV_PART_MAIN);
  lv_obj_set_style_bg_color(_ota_bar, lv_color_hex(theme::ACCENT), LV_PART_INDICATOR);
  _ota_btn = primaryButton(body, "", onOtaButton);
  _ota_btn_lbl = lv_obj_get_child(_ota_btn, 0);
  {
    char note[200];
    textfit::fmt(note, sizeof(note), TR("From github.com/%s releases, over WiFi. About a minute; keep the device "
                                    "charged. Settings, contacts and messages are kept."), OTA_REPO);
    groupNote(body, note);
  }
  refreshOta();
}

void UITask::refreshOta() {
  if (_screen != SCR_OTA || !_ota_status) return;
  using namespace ota;
  const char* btn = TR("Check for update");
  bool bar = false, btn_on = true;
  char st[128];
  st[0] = '\0';
  const uint8_t state = loadState();
  const uint32_t size = __atomic_load_n(&s_size, __ATOMIC_RELAXED);
  const uint32_t written = __atomic_load_n(&s_written, __ATOMIC_RELAXED);
  switch (state) {
    case IDLE:
#if OTA_SUPPORTED
      textfit::copy(st, sizeof(st), TR("Looks for a newer release on GitHub."));
#elif defined(SIM_PLATFORM)
      textfit::copy(st, sizeof(st), TR("Not available in the simulator."));
      btn_on = false;
#else
      textfit::copy(st, sizeof(st), TR("Not available in this build (needs the Arduino-ESP32 3.x firmware line)."));
      btn_on = false;
#endif
      break;
    case CONNECTING: textfit::copy(st, sizeof(st), TR("Connecting to WiFi...")); btn_on = false; break;
    case CHECKING:   textfit::copy(st, sizeof(st), TR("Asking GitHub for the latest release...")); btn_on = false; break;
    case CHECKED:
      if (s_newer) {
        textfit::fmt(st, sizeof(st), TR("%s is available."), s_latest);
        static char b[48];
        textfit::fmt(b, sizeof(b), i18n::Join(LV_SYMBOL_DOWNLOAD "  ", TR("Install %s (%.1f MB)")), s_latest, size / 1048576.0);
        btn = b;
      } else {
        textfit::fmt(st, sizeof(st), TR("Up to date - the latest release is %s."), s_latest);
        btn = TR("Check again");
      }
      break;
    case INSTALLING:
      textfit::fmt(st, sizeof(st), TR("Installing %s: %lu of %lu KB. Don't turn the device off."), s_latest,
               (unsigned long)(written / 1024), (unsigned long)(size / 1024));
      bar = true; btn_on = false;
      if (size) lv_bar_set_value(_ota_bar, (int32_t)((uint64_t)written * 1000 / size), LV_ANIM_OFF);
      break;
    case DONE:
      textfit::fmt(st, sizeof(st), TR("Installed %s - restarting..."), s_latest);
      bar = true; btn_on = false;
      lv_bar_set_value(_ota_bar, 1000, LV_ANIM_OFF);
      break;
    case FAILED:
      snprintf(st, sizeof(st), "%s", s_msg);
      btn = TR("Try again");
      break;
  }
  lv_label_set_text(_ota_status, st);
  if (s_ota_latest && state != CHECKING) infoSet(s_ota_latest, s_latest);
  lv_label_set_text(_ota_btn_lbl, btn);
  if (bar) lv_obj_set_hidden(_ota_bar, false); else lv_obj_set_hidden(_ota_bar, true);
  if (btn_on) lv_obj_set_hidden(_ota_btn, false); else lv_obj_set_hidden(_ota_btn, true);
}

// The button: check (after bringing the WiFi up), then install what was found.
void UITask::otaAction() {
#if OTA_SUPPORTED
  using namespace ota;
  const uint8_t st = loadState();
  if (otaBusy() || st == CONNECTING) return;
  bool install = st == CHECKED && s_newer;
  char ssid[33], pass[65];
  if (!lvport::wifiAllowed()) { showToast(TR("WiFi is off - Settings > WiFi")); return; }
  if (!lvport::loadWifi(ssid, sizeof(ssid), pass, sizeof(pass))) {
    scrubMem(pass, sizeof(pass));
    showToast(TR("Pick a WiFi network first - Settings > WiFi"), 3000);
    return;
  }
  if (mapview::s_dl.active()) {
    scrubMem(pass, sizeof(pass));
    showToast(TR("A map download is running - stop it first"));
    return;
  }
  if (coverageBusy() || _wifi_scanning || s_wifi_test_ms) {
    scrubMem(pass, sizeof(pass));
    showToast(TR("WiFi busy (a download or an update) - try later"));
    return;
  }
  mapview::s_dl.liveEnd();   // the update owns the WiFi from here
  s_job = install ? 2 : 1;
  if (lvport::netState() == lvport::NET_UP) startTask();
  else { lvport::netBegin(ssid, pass); storeState(CONNECTING); s_since = millis(); }
  scrubMem(pass, sizeof(pass));
  refreshOta();
#endif
}

// Every loop pass (the install runs on with the screen off).
void UITask::otaTick() {
  using namespace ota;
  static Every next;
  const uint8_t st = loadState();
#if FEAT_KID_MODE
  if (kidModeActive()) {
    if (st == CONNECTING || st == FAILED || st == CHECKED) {
      storeState(IDLE);
      if (wifiCanStop()) lvport::netEnd();
    }
    if (st != DONE) return;
  }
#endif
  if (st == IDLE || !next.due(250)) return;
#if OTA_SUPPORTED
  if (st == CONNECTING) {
    if (!lvport::wifiAllowed() || lvport::wifiSavedCount() == 0) {
      storeState(IDLE);
      if (wifiCanStop()) lvport::netEnd();
    } else {
      int ns = lvport::netState();
      if (ns == lvport::NET_UP) startTask();
      else if (ns == lvport::NET_FAILED || millis() - s_since > 20000) {
        fail(TR("WiFi: can't connect"));
        if (wifiCanStop()) lvport::netEnd();
      }
    }
  } else if (st == DONE) {
    if (!s_since || s_job) { s_since = millis(); s_job = 0; }
    else if (millis() - s_since > 2000) { the_mesh.savePrefs(); ESP.restart(); }
  } else
#endif
  if ((st == FAILED || st == CHECKED) && _screen != SCR_OTA) {
    storeState(IDLE);
    if (wifiCanStop()) lvport::netEnd();
  } else if ((!lvport::wifiAllowed() || lvport::wifiSavedCount() == 0) && (st == CHECKED || st == FAILED)) {
    if (st == CHECKED) storeState(IDLE);
    if (!lvport::netQuiet() && !lvport::netStopping() && wifiCanStop()) lvport::netEnd();
  }
  refreshOta();
}

// Leaving the screen: the WiFi goes unless the update is running.
void UITask::otaLeave() {
  if (otaBusy()) { showToast(TR("Updating - wait for it to finish")); return; }
  if (ota::loadState() != ota::IDLE) {
    ota::storeState(ota::IDLE);
    if (wifiCanStop()) lvport::netEnd();
  }
  showSettings();
}

void UITask::otaCancelPending() {
  const uint8_t st = ota::loadState();
  if (st != ota::CONNECTING && st != ota::CHECKED) return;
  ota::storeState(ota::IDLE);
  refreshOta();
}
