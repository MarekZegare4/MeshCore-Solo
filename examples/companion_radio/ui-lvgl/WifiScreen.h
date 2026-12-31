#pragma once
#include "../TextFit.h"
// WiFi settings (Settings > WiFi, or from the map's download popup): the saved
// networks -- up to lvport::WIFI_SAVED_MAX; map downloads, live tiles and
// updates join the strongest one in range -- and a form to add one or change
// a password. Scan lists nearby networks to pick from; the password field uses
// the same keyboard as compose. Saved through lvport::saveWifi() (NVS on the
// board). WiFi stays off except while something uses it (a scan, a map or
// update download, an upload, the clock's sync); Settings > Connections' WiFi
// switch forbids even that.
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp after MapScreen.h.

static PSRAM_BSS char s_wifi_names[lvport::WIFI_SCAN_MAX][33];

static void onWifiScan(lv_event_t* e) { (void)e; s_ui->wifiScan(); }
static void onWifiSave(lv_event_t* e) { (void)e; s_ui->wifiSave(); }
static void onWifiPick(lv_event_t* e) { s_ui->wifiPick((int)(uintptr_t)lv_event_get_user_data(e)); }
static void onWifiSaved(lv_event_t* e) { s_ui->wifiOpenSaved((int)(uintptr_t)lv_event_get_user_data(e)); }
// Forget: the first tap turns the button into a red "Forget?", the second
// forgets (another row's button, or a rebuild, disarms it).
static lv_obj_t* s_wifi_forget_btn = nullptr;
static void wifiForgetLook(lv_obj_t* b, bool armed) {
  lv_obj_set_style_bg_color(b, lv_color_hex(armed ? theme::FAIL : theme::SURFACE_2), 0);
  lv_label_set_text(lv_obj_get_child(b, 0), armed ? TR("Forget?") : LV_SYMBOL_TRASH);
}
static void onWifiForget(lv_event_t* e) {
  lv_obj_t* b = (lv_obj_t*)lv_event_get_current_target(e);
  if (s_wifi_forget_btn != b) {
    if (s_wifi_forget_btn) wifiForgetLook(s_wifi_forget_btn, false);
    s_wifi_forget_btn = b;
    wifiForgetLook(b, true);
    return;
  }
  s_wifi_forget_btn = nullptr;
  s_ui->wifiForget((int)(uintptr_t)lv_event_get_user_data(e));
}
static void wifiHint(char* sub, size_t n) {
  int saved = lvport::wifiSavedCount();
  if (!lvport::wifiAllowed()) textfit::copy(sub, n, TR("Off"));
#if FEAT_KID_MODE
  else if (s_ui && s_ui->kidModeActive() && saved > 0) textfit::copy(sub, n, TR("Locked"));
#endif
  else if (saved == 1) snprintf(sub, n, "%s", lvport::wifiSaved(0)->ssid);
  else if (saved > 1) textfit::fmt(sub, n, TR("%d saved networks"), saved);
  else textfit::copy(sub, n, TR("On  -  no network saved yet"));   // Settings and the WiFi screen both
}
static void onWifiAllowed(lv_event_t* e) {
#if FEAT_KID_MODE
  if (s_ui && s_ui->kidModeActive()) return;
#endif
  lv_obj_t* sw = (lv_obj_t*)lv_event_get_target(e);
  s_ui->wifiSetAllowed(lv_obj_has_state(sw, LV_STATE_CHECKED));
  char sub[48];
  wifiHint(sub, sizeof(sub));
  rowHintSet(lv_obj_get_parent(sw), sub);
}
static void onWifiField(lv_event_t* e) { s_ui->wifiEdit((lv_obj_t*)lv_event_get_target(e)); }
static void onWifiKb(lv_event_t* e) {
  if (lv_event_get_code(e) == LV_EVENT_READY) s_ui->wifiSave();
  else s_ui->wifiKeyboardHide();
}

static lv_obj_t* wifiField(lv_obj_t* parent, const char* placeholder, bool password) {
  lv_obj_t* ta = textField(parent, placeholder);
  lv_textarea_set_password_mode(ta, password);
  lv_obj_add_event_cb(ta, onWifiField, LV_EVENT_CLICKED, NULL);
  return ta;
}

void UITask::showWifi() {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  _screen = SCR_WIFI;
  buildWifi();
}

void UITask::buildWifi() {
  lv_obj_t* body = newScreen(TR("WiFi"), true);
  s_wifi_forget_btn = nullptr;
  lv_obj_set_style_pad_row(body, 4, 0);
  {   // the same switch as Settings' row
    char sub[48];
    wifiHint(sub, sizeof(sub));
    switchRow(group(body, nullptr), i18n::Join(LV_SYMBOL_WIFI "  ", TR("WiFi")), sub, lvport::wifiAllowed(), onWifiAllowed);
    groupNote(body, TR("For map downloads, live map tiles and updates."));
  }

  // Saved networks: a tap loads one into the form below; Forget takes two taps.
  int n = lvport::wifiSavedCount();
  char joined[33];
  lvport::netSsid(joined, sizeof(joined));
  lv_obj_t* card = group(body, TR("SAVED NETWORKS"));
  for (int i = 0; i < n; i++) {
    const lvport::WifiNet* w = lvport::wifiSaved(i);
    lv_obj_t* row = groupLine(card, true);
    groupText(row, w->ssid, !strcmp(w->ssid, joined) ? TR("Connected") : w->pass[0] ? nullptr : TR("Open network"));
    lv_obj_add_event_cb(row, onWifiSaved, LV_EVENT_CLICKED, (void*)(uintptr_t)i);
    lv_obj_t* fb = lv_button_create(row);
    lv_obj_set_size(fb, LV_SIZE_CONTENT, 30);
    lv_obj_set_style_pad_hor(fb, 10, 0);
    lv_obj_set_style_shadow_width(fb, 0, 0);
    lv_obj_set_style_radius(fb, theme::RADIUS, 0);
    lv_obj_add_event_cb(fb, onWifiForget, LV_EVENT_CLICKED, (void*)(uintptr_t)i);
    lv_obj_center(label(fb, "", THEME_FONT_SMALL, theme::TEXT));
    wifiForgetLook(fb, false);
  }
  if (!n) groupText(groupLine(card, false), TR("None yet"), TR("Add one below."), theme::TEXT_MUTED);
  if (n > 1) groupNote(body, TR("The strongest one in range is used."));

  sectionTitle(body, n >= lvport::WIFI_SAVED_MAX ? TR("ADD A NETWORK (REPLACES THE OLDEST)") : TR("ADD A NETWORK"));
  lv_obj_t* row = lv_obj_create(body);
  styleSurface(row, theme::BG);
  lv_obj_set_scrollable(row, false);
  lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(row, theme::GAP, 0);
  _wifi_ssid = wifiField(row, TR("Network name"), false);
  lv_obj_set_width(_wifi_ssid, 0);
  lv_obj_set_flex_grow(_wifi_ssid, 1);
  lv_obj_t* scan = lv_button_create(row);
  lv_obj_set_size(scan, 64, 34);
  lv_obj_set_style_shadow_width(scan, 0, 0);
  lv_obj_set_style_radius(scan, theme::RADIUS, 0);
  lv_obj_set_style_bg_color(scan, lv_color_hex(theme::SURFACE), 0);
  lv_obj_add_event_cb(scan, onWifiScan, LV_EVENT_CLICKED, NULL);
  lv_obj_center(label(scan, TR("Scan"), THEME_FONT_SMALL, theme::TEXT));

  _wifi_list = lv_obj_create(body);   // scan results, shown after a scan
  styleSurface(_wifi_list, theme::BG);
  lv_obj_set_scrollable(_wifi_list, false);
  lv_obj_set_size(_wifi_list, LV_PCT(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(_wifi_list, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_style_pad_column(_wifi_list, 4, 0);
  lv_obj_set_style_pad_row(_wifi_list, 4, 0);
  lv_obj_set_hidden(_wifi_list, true);

  _wifi_pass = wifiField(body, TR("Password"), true);

  primaryButton(body, i18n::Join(LV_SYMBOL_OK "  ", TR("Save")), onWifiSave);
  _wifi_status = label(body, "", THEME_FONT_SMALL, theme::TEXT_MUTED);

  // Keyboard over the bottom of the screen; the body shrinks above it while
  // it is up, so the field being edited stays visible.
  _wifi_kb = kb::create(screen(), _prefs);
  lv_obj_set_size(_wifi_kb, LV_PCT(100), kb::height());
  lv_obj_align(_wifi_kb, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_add_event_cb(_wifi_kb, onWifiKb, LV_EVENT_READY, NULL);
  lv_obj_add_event_cb(_wifi_kb, onWifiKb, LV_EVENT_CANCEL, NULL);
  lv_obj_set_hidden(_wifi_kb, true);
}

// Rebuilt in place (a network saved or forgotten), at the same scroll.
static void wifiRebuild(UITask* ui, lv_obj_t*& body) {
  int32_t y = body ? lv_obj_get_scroll_y(body) : 0;
  ui->showWifi();
  if (body) { layoutNow(body); lv_obj_scroll_to_y(body, y, LV_ANIM_OFF); }
}

void UITask::wifiEdit(lv_obj_t* ta) {
  if (!_wifi_kb) return;
  fieldFocus(_wifi_ssid, false);
  fieldFocus(_wifi_pass, false);
  lv_keyboard_set_textarea(_wifi_kb, ta);
  fieldFocus(ta, true);
  if (lv_obj_is_hidden(_wifi_kb)) {
    lv_obj_set_hidden(_wifi_kb, false);
    if (_body) lv_obj_set_height(_body, lv_obj_get_height(_body) - lv_obj_get_height(_wifi_kb));
  }
  layoutNow(screen());
  lv_obj_scroll_to_view(ta, LV_ANIM_OFF);
}

void UITask::wifiKeyboardHide() {
  if (!_wifi_kb || lv_obj_is_hidden(_wifi_kb)) return;
  lv_obj_set_hidden(_wifi_kb, true);
  fieldFocus(_wifi_ssid, false);
  fieldFocus(_wifi_pass, false);
  if (_body) lv_obj_set_height(_body, lv_obj_get_height(_body) + lv_obj_get_height(_wifi_kb));
}

// Settings > Connections > WiFi, as the Bluetooth row: the switch turns it
// on / off, the row opens the network settings.
static void wifiRow(lv_obj_t* body) {
  char sub[48];
  wifiHint(sub, sizeof(sub));
  switchRowOpens(switchRow(body, i18n::Join(LV_SYMBOL_WIFI "  ", TR("WiFi")), sub, lvport::wifiAllowed(), onWifiAllowed),
                 [](lv_event_t* e) { (void)e; s_ui->showWifi(); });
}

static const uint32_t WIFI_CLOCK_HOLD_MS = 30000;
static const uint32_t WIFI_CLOCK_JOIN_MS = 50000;
static const uint32_t WIFI_CLOCK_BOOT_MS = 15000;
static uint32_t s_ntp_hold_for = WIFI_CLOCK_HOLD_MS;
static bool s_ntp_hold_up = false;    // the held connection was up at some point
static bool s_ntp_boot_done = false;  // the boot-time join made (or not needed)

void UITask::wifiDropPending() {
  mapview::s_dl.liveEnd();
  otaCancelPending();
  coverageCancelPending();
  if (s_wifi_test_ms) { s_wifi_test_ms = 0; wifiTestClear(); }
  _ntp_hold_ms = 0;
  if (wifiCanStop()) lvport::netEnd();
}

void UITask::wifiSetAllowed(bool on) {
  lvport::setWifiAllowed(on);
  if (!on) {
    if (mapview::s_dl.active()) mapDownloadStop();
    _wifi_scanning = false;
    wifiDropPending();
  }
}

void UITask::wifiScan() {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  if (_wifi_scanning) return;
  if (!lvport::wifiAllowed()) { lv_label_set_text(_wifi_status, TR("Turn WiFi on first.")); return; }
  if (wifiInUse() || s_wifi_test_ms) { lv_label_set_text(_wifi_status, TR("WiFi busy (a download or an update) - try later.")); return; }
  if (_ntp_hold_ms && !s_ntp_hold_up) _ntp_hold_ms = 0;
  lvport::scanStart();
  _wifi_scanning = true;
  lv_label_set_text(_wifi_status, i18n::Join(LV_SYMBOL_REFRESH "  ", TR("Scanning...")));
}

// A just-saved network, joined once to check the password: connected, turned
// away (the password, most likely: the saved list is as before, the form keeps
// it to fix) or not found (kept: maybe it's just out of range now).
static char s_wifi_test_ssid[33], s_wifi_test_pass[65];
static const uint32_t WIFI_TEST_MS = 15000;

static void wifiTestClear() {
  lvport::wifiClearKept();
  scrubMem(s_wifi_test_pass, sizeof(s_wifi_test_pass));
}

static void wifiTestPoll(UITask* ui) {
  if (!s_wifi_test_ms) return;
  int ns = lvport::netState();
  bool timed_out = millis() - s_wifi_test_ms > WIFI_TEST_MS;
  if (ns != lvport::NET_UP && ns != lvport::NET_FAILED && !timed_out) return;
  s_wifi_test_ms = 0;
  char msg[128];
  if (ns == lvport::NET_UP) {
    lvport::wifiClearKept();
    textfit::fmt(msg, sizeof(msg), i18n::Join(LV_SYMBOL_OK "  ", TR("Connected to %s - password OK.")), s_wifi_test_ssid);
  } else if (lvport::netNotFound()) {
    lvport::wifiClearKept();
    textfit::fmt(msg, sizeof(msg), TR("Saved. %s isn't in range now - the password is checked when it is."), s_wifi_test_ssid);
  } else {
    lvport::wifiPutBack();
    textfit::fmt(msg, sizeof(msg), i18n::Join(LV_SYMBOL_WARNING "  ", TR("%s turned the password down - not saved.")), s_wifi_test_ssid);
  }
  // Connected: kept on until the clock has heard from the network (or
  // half a minute), see wifiClockTick(); else the radio goes now.
  if (ns == lvport::NET_UP) ui->wifiClockHold();
  else if (ui->wifiCanStop()) lvport::netEnd();
  bool failed = ns != lvport::NET_UP && !lvport::netNotFound();
  ui->showWifi();   // the saved list may have changed
  ui->wifiTestShow(msg, failed ? s_wifi_test_ssid : nullptr, s_wifi_test_pass);
  scrubMem(s_wifi_test_pass, sizeof(s_wifi_test_pass));
}

void UITask::wifiTestShow(const char* msg, const char* ssid, const char* pass) {
  if (!_wifi_status) return;
  lv_label_set_text(_wifi_status, msg);
  lv_label_set_long_mode(_wifi_status, LV_LABEL_LONG_MODE_WRAP);
  lv_obj_set_width(_wifi_status, LV_PCT(100));
  if (ssid) {   // back in the form, to fix
    lv_textarea_set_text(_wifi_ssid, ssid);
    lv_textarea_set_text(_wifi_pass, pass);
  }
  layoutNow(_body);
  lv_obj_scroll_to_view(_wifi_status, LV_ANIM_ON);
}

void UITask::pollWifiScan() {
  wifiTestPoll(this);
  if (!_wifi_scanning || !_wifi_list) return;
  int n = lvport::scanResults(s_wifi_names, lvport::WIFI_SCAN_MAX);
  if (n < 0) return;
  _wifi_scanning = false;
  lv_obj_clean(_wifi_list);
  for (int i = 0; i < n; i++) {
    lv_obj_t* b = lv_button_create(_wifi_list);
    lv_obj_set_height(b, 30);
    lv_obj_set_style_pad_hor(b, 10, 0);
    lv_obj_set_style_pad_ver(b, 0, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(theme::SURFACE), 0);
    lv_obj_add_event_cb(b, onWifiPick, LV_EVENT_CLICKED, (void*)(uintptr_t)i);
    char text[40];
    bool known = lvport::wifiFind(s_wifi_names[i]) >= 0;
    snprintf(text, sizeof(text), known ? LV_SYMBOL_OK " %s" : "%s", s_wifi_names[i]);
    lv_obj_center(label(b, text, THEME_FONT_SMALL, known ? theme::ACCENT : theme::TEXT));
  }
  if (n > 0) lv_obj_set_hidden(_wifi_list, false);
  setText(_wifi_status, n > 0 ? TR("Pick a network, then enter its password.") : TR("No networks found."));
  if (wifiCanStop()) lvport::netEnd();   // the scan switched the radio on
}

void UITask::wifiPick(int idx) {
  if (idx < 0 || idx >= lvport::WIFI_SCAN_MAX) return;
  lv_textarea_set_text(_wifi_ssid, s_wifi_names[idx]);
  const lvport::WifiNet* w = lvport::wifiSaved(lvport::wifiFind(s_wifi_names[idx]));
  lv_textarea_set_text(_wifi_pass, w ? w->pass : "");
  lv_obj_set_hidden(_wifi_list, true);
  wifiEdit(_wifi_pass);
}

void UITask::wifiOpenSaved(int idx) {
  const lvport::WifiNet* w = lvport::wifiSaved(idx);
  if (!w) return;
  lv_textarea_set_text(_wifi_ssid, w->ssid);
  lv_textarea_set_text(_wifi_pass, w->pass);
  lv_label_set_text(_wifi_status, TR("Change the password, then Save."));
  wifiEdit(_wifi_pass);
}

void UITask::wifiForget(int idx) {
  const lvport::WifiNet* w = lvport::wifiSaved(idx);
  if (!w) return;
  char msg[96];
  textfit::fmt(msg, sizeof(msg), TR("Forgot %s"), w->ssid);
  lvport::forgetWifi(idx);
  wifiDropPending();
  wifiRebuild(this, _body);
  showToast(msg);
}

void UITask::wifiSave() {
  const char* ssid = lv_textarea_get_text(_wifi_ssid);
  const char* pass = lv_textarea_get_text(_wifi_pass);
  if (!ssid[0]) { lv_label_set_text(_wifi_status, TR("Enter a network name.")); return; }
  snprintf(s_wifi_test_ssid, sizeof(s_wifi_test_ssid), "%s", ssid);
  scrubMem(s_wifi_test_pass, sizeof(s_wifi_test_pass));
  snprintf(s_wifi_test_pass, sizeof(s_wifi_test_pass), "%s", pass);
  const bool was_testing = s_wifi_test_ms != 0;
  const bool test = lvport::wifiAllowed() && !wifiInUse();
  s_wifi_test_ms = 0;   // do not let wifiRebuild()'s newScreen() drop the snapshot below
  if (was_testing) lvport::wifiPutBack();   // restore last known-good list before snapshotting a new attempt
  if (test) lvport::wifiKeep(); else lvport::wifiClearKept();
  lvport::saveWifi(s_wifi_test_ssid, s_wifi_test_pass);
  wifiKeyboardHide();
  wifiRebuild(this, _body);
  // Then joined once, to check the password -- unless WiFi is off or busy.
  char msg[128];
  if (!test) {
    scrubMem(s_wifi_test_pass, sizeof(s_wifi_test_pass));
    if (was_testing && wifiCanStop()) lvport::netEnd();
    textfit::fmt(msg, sizeof(msg), TR("Saved %s"), s_wifi_test_ssid);
    showToast(msg);
    return;
  }
  mapview::s_dl.liveEnd();
  _ntp_hold_ms = 0;
  lvport::netEnd();   // a scan might have left the radio on
  lvport::netJoin(s_wifi_test_ssid, s_wifi_test_pass);
  s_wifi_test_ms = (millis() - 1) | 1;   // never 0, never ahead of millis()
  textfit::fmt(msg, sizeof(msg), i18n::Join(LV_SYMBOL_REFRESH "  ", TR("Connecting to %s...")), s_wifi_test_ssid);
  wifiTestShow(msg, nullptr, nullptr);
}

// From loop(), any screen, once a second: SNTP runs while WiFi is connected
// (Settings > WiFi, a map download, an update, the app over WiFi), and each
// time it answers the clock takes the time -- ahead or behind, as from GPS.
// The first answer of a connection says so when it moved the clock --
// judged against the clock a tick before: without a clock chip rtc_clock is
// the system time, which SNTP has set already by the time we hear of it.
//
// A connection that was only there to check a password (Settings > WiFi)
// is held for the clock: SNTP waits up to 5 s before its first request and
// 15 s for a router that names an NTP server it doesn't run, so the radio
// stays on until the answer, or WIFI_CLOCK_HOLD_MS -- then it goes, unless
// something else took the WiFi meanwhile.
//
// And once after boot (WIFI_CLOCK_BOOT_MS in, so the start isn't slowed),
// with WiFi allowed and a network saved: joined for the clock alone, held
// the same way, the join included (WIFI_CLOCK_JOIN_MS). WiFi off then (or
// no network saved yet): tried when it's switched on. Once per boot,
// answered or not -- the radio isn't kept trying. Not while the receiver is on
// (SdrScreen.h): WiFi starting makes a gap in its sound.
void UITask::wifiClockHold() { _ntp_hold_ms = (millis() - 1) | 1; s_ntp_hold_for = WIFI_CLOCK_HOLD_MS; s_ntp_hold_up = true; }

void UITask::wifiClockTick() {
  static Every next;
  static uint32_t ref_wall = 0, ref_ms = 0;
  static bool first = false;
  if (!next.due(1000)) return;
  const bool idle = !wifiInUse() && !mapview::s_dl.liveNet() && !_wifi_scanning && !s_wifi_test_ms;
  if (!kidModeActive() && !s_ntp_boot_done && !_ntp_hold_ms && !sdrOn() && !wideOn() && millis() > WIFI_CLOCK_BOOT_MS && lvport::wifiAllowed() && wifiCanStop() &&
      lvport::netRadio() != lvport::NET_UP) {
    char ssid[33], pass[65];
    if (lvport::loadWifi(ssid, sizeof(ssid), pass, sizeof(pass))) {
      s_ntp_boot_done = true;
      lvport::netBegin(ssid, pass);
      _ntp_hold_ms = (millis() - 1) | 1;
      s_ntp_hold_for = WIFI_CLOCK_JOIN_MS;
      s_ntp_hold_up = false;
    }
    scrubMem(pass, sizeof(pass));
  }
  bool join_failed = false;   // a join in progress: its scan picks the network
  if (_ntp_hold_ms && !s_ntp_hold_up && idle) join_failed = lvport::netState() == lvport::NET_FAILED;
  const bool up = lvport::netRadio() == lvport::NET_UP;
  if (up) s_ntp_hold_up = true;
  if (up != _ntp_on) {
    _ntp_on = up;
    if (up) lvport::ntpStart(); else lvport::ntpStop();
    first = up;
  }
  const uint32_t t = lvport::ntpTake();
  const bool held = _ntp_hold_ms != 0;
  if (t > 1700000000UL) {
    const uint32_t now = rtc_clock.getCurrentTime();
    if (t > now + 1 || now > t + 1) rtc_clock.setCurrentTime(t);   // a clock chip: SNTP set only the system time
    const uint32_t was = ref_wall + (millis() - ref_ms) / 1000;
    const bool moved = t > was + 2 || was > t + 2;
    if (first && !_asleep && (moved || (held && s_ntp_hold_for == WIFI_CLOCK_HOLD_MS))) showToast(moved ? TR("Clock set from the network") : TR("Clock checked: on time"));
    first = false;
  }
  if (t > 1700000000UL) s_ntp_boot_done = true;   // the clock is set this boot: no join for it
  if (held && (t > 1700000000UL || (s_ntp_hold_up && !up) || join_failed || millis() - _ntp_hold_ms > s_ntp_hold_for)) {
    _ntp_hold_ms = 0;
    if (wifiCanStop()) lvport::netEnd();
  }
  ref_wall = rtc_clock.getCurrentTime();
  ref_ms = millis();
}
