#include "../TextFit.h"
#include "UITask.h"
#include <helpers/TxtDataHelpers.h>
#include <helpers/esp32/LightSleep.h>
#include "../MyMesh.h"
#include "target.h"
#if defined(ESP32)
  #include <esp_heap_caps.h>
  // The UI runs on Arduino's loop task: LVGL's renderer, FAT on the card and
  // the map's decoders all nest on its stack, and the stock 8 KB left a few
  // hundred bytes at the deepest point (Diagnostics > Stack free, the lowest
  // ever) -- a screenshot's file write went past it and reset the device.
  SET_LOOP_TASK_STACK_SIZE(16 * 1024);
#endif
#include <new>
#include <src/core/lv_obj_event_private.h>   // lv_cover_check_info_t (coversOwnArea)
#include <src/widgets/label/lv_label_private.h>   // lv_label_t (labelShows)
#include <src/misc/lv_area_private.h>   // lv_area_intersect (clockview::wheelDraw)
#include <src/core/lv_obj_style_private.h>   // lv_obj_update_layer_type (styleBatchEnd, Widgets.h)
#include <stdarg.h>
#include <sys/stat.h>

// Flags: LVGL draws text one codepoint at a time, so a flag (a pair of regional
// indicator letters) would show as two letter tiles. Every label and span of
// this UI (all of it is this one file and the headers it includes) goes through
// these, which swap each pair for the codepoint fonts/ui_emoji.c keeps the
// flag's image under. Display only: what's stored and sent stays as it was.
// A label given the text it already shows is left alone: the status bar, the
// clocks and the live values are set every refresh, and each set is a redraw.
extern "C" char* ui_emoji_flags(const char* s);
static void ui_label_set_text(lv_obj_t* o, const char* t) {
  char* f = t ? ui_emoji_flags(t) : nullptr;   // t == NULL: LVGL's "redraw the current text"
  const char* s = f ? f : t;
  const char* cur = lv_label_get_text(o);
  if (!s || !cur || strcmp(cur, s) != 0) lv_label_set_text(o, s);
  lv_free(f);
}
static void ui_label_set_text_fmt(lv_obj_t* o, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
static void ui_label_set_text_fmt(lv_obj_t* o, const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  char buf[160];
  int n = vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  if (n < (int)sizeof(buf)) { ui_label_set_text(o, buf); return; }
  char* big = (char*)lv_malloc(n + 1);
  if (!big) return;
  va_start(ap, fmt);
  vsnprintf(big, n + 1, fmt, ap);
  va_end(ap);
  ui_label_set_text(o, big);
  lv_free(big);
}
static void ui_span_set_text(lv_span_t* s, const char* t) {
  char* f = ui_emoji_flags(t);
  lv_span_set_text(s, f ? f : t);
  lv_free(f);
}
#define lv_label_set_text ui_label_set_text
#define lv_label_set_text_fmt ui_label_set_text_fmt
#define lv_span_set_text ui_span_set_text

// A zeroed buffer of `n` T in PSRAM when the board has it: internal RAM is what
// BLE, WiFi and TLS need. Allocated once (at startup or first use), never freed.
template <class T> static T* psramBuf(size_t n) {
#if defined(ESP32)
  if (void* p = heap_caps_calloc(n, sizeof(T), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)) return (T*)p;
#endif
  return (T*)calloc(n, sizeof(T));
}

// Volatile byte-wise zeroing so the compiler does not elide credential / PIN scrubs.
static inline void scrubMem(void* p, size_t n) {
  volatile uint8_t* v = (volatile uint8_t*)p;
  while (n--) *v++ = 0;
}

static bool s_chats_stale = false;   // Messages: a refresh waits for a held row to be let go

#include "../ui-core/UiCore.h"   // shared UI Core (header-only, this TU)
#include "../ui-core/NearbyModel.h"
#include "../ui-core/EtaTracker.h"
#include "../ui-core/SettingsSchema.h"
#include "../ui-core/SettingsCli.h"   // the companion CLI's settings keys
#include "../ui-core/TestHooks.h"     // -D SOLO_TEST_HOOKS only: tools/hwtest.py's commands
#include "../ui-core/LinkQr.h"
#include "../ui-core/GpsAverager.h"
#include "../ui-core/TrailProfile.h"
#include "../ui-core/StatusHistory.h"
#include "../ui-core/BattLog.h"
#include "../ui-core/SensorLog.h"
#include "../ui-core/CalendarMath.h"
#include "../ui-core/RadioControl.h"
#include "../ui-core/RepeaterControl.h"
#include "../ui-core/Diagnostics.h"
#include "../ui-core/Battery.h"
#include "../ui-core/Telemetry.h"
#include "../ui-core/ChannelControl.h"
#include "../ui-core/BotConfig.h"
#include "../ui-core/SoundControl.h"
#include "../ui-core/SoundNotifier.h"
#include "../ui-core/MessageText.h"
#include "../ui-core/SiteQr.h"
#include "Board.h"
#include "Theme.h"
#include "Shape.h"
#include "Anim.h"
#include "SdRoot.h"
#include "CrashLog.h"   // after a crash: a report on the card, with the last things done
#include "LvglPort.h"
#include "lv_mem_psram.h"
#include "CardFile.h"         // a file on the card written over whole
#include "HistoryStore.h"
#include "../LongTask.h"        // a long job: longWait() below shows it
#include <helpers/Watchdog.h>
#include "map/MapLayers.h"
#include "map/LiveCache.h"
static histstore::SdArchive s_archive;   // message history on the SD card
namespace storeview { static void stopWalk(); }   // StorageScreen.h
static void mapDownloaderInit();   // MapScreen.h: wire TileDownloader WiFi owner guard
#include "../ui-core/KeyboardData.h"
#include "Keyboard.h"

static const char* waypointsFull() {
  static char t[48];
  textfit::fmt(t, sizeof(t), TR("Waypoints full (%d)"), WaypointStore::CAPACITY);
  return t;
}

// The L2's touch frontend (docs/solo/developer/ui-core.md): the loop, the
// status bar, screens and their switching; each screen is a file of its own,
// included below. Every piece of state it shows comes from the UI Core.

static UITask* s_ui = nullptr;   // for LVGL's C callbacks
static bool s_hdr_fit;           // the title bar's contents changed: fitHeader() before the next frame
// The title bar's battery, as Settings > Power > Battery display has it, and
// whether fitHeader() put the icon in its place (a long title).
static char s_hdr_batt_full[12], s_hdr_batt_icon[8];
static bool s_hdr_batt_short;

#if defined(SIM_PLATFORM)
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#else
#define EMSCRIPTEN_KEEPALIVE   // the native tests: called straight
#endif
// The board's one button, pressed from the simulator page (web/lvgl.html).
static bool s_sim_btn_click = false, s_sim_btn_hold = false, s_sim_wake = false;
extern "C" EMSCRIPTEN_KEEPALIVE void sim_lcd_button() { s_sim_btn_click = true; }
extern "C" EMSCRIPTEN_KEEPALIVE void sim_lcd_button_hold() { s_sim_btn_hold = true; }
extern "C" EMSCRIPTEN_KEEPALIVE void sim_wake_button() { s_sim_wake = true; }
static bool s_sim_wake_hold = false;   // the top button held 5 s
extern "C" EMSCRIPTEN_KEEPALIVE void sim_wake_hold() { s_sim_wake_hold = true; }
static bool s_sim_shot = false;   // the side + top button combo
extern "C" EMSCRIPTEN_KEEPALIVE void sim_screenshot() { s_sim_shot = true; }
// The speaker, polled every frame by the page's Web Audio oscillator.
extern "C" EMSCRIPTEN_KEEPALIVE int sim_buzzer_is_playing() { return s_ui && s_ui->isBuzzerPlaying() ? 1 : 0; }
extern "C" EMSCRIPTEN_KEEPALIVE int sim_buzzer_freq_hz() { return s_ui ? (int)s_ui->buzzerFreqHz() : 0; }
extern "C" EMSCRIPTEN_KEEPALIVE int sim_buzzer_get_volume() { return s_ui ? (int)s_ui->buzzerVolume() : 0; }
#endif

#ifdef PERF_PROF
#include "LvProf.h"
#endif
#include <src/widgets/buttonmatrix/lv_buttonmatrix_private.h>   // its keys, for tabsLook() and KeyNav.h
#include "Widgets.h"
#include "Options.h"
static lv_obj_t* s_hdr_grip = nullptr;   // the title bar's handle of the panel over it: in the accent when the screen has options there (KeyNav.h)
static void toOptions(lv_obj_t* o, bool choice, const char* name) { options::add(o, choice, name); }
#include "../ui-core/OwnWords.h"
#include "Suggest.h"
#include "KeyPad.h"
#include "KeyGrid.h"

// ── Lifecycle ─────────────────────────────────────────────────────────────────

static char s_crash_file[32] = "";   // the report written at this start (CrashLog.h)

// A long job holding the loop (../LongTask.h: a prune's save, a factory reset):
// "Please wait" and a bar in a popup on the top layer, drawn at once with
// lv_refr_now() -- the loop, and so LVGL's timers, wait for the job. As
// ui-core/PleaseWait.h: a counted job shows past 1 s, one without a count at
// once, redrawn at most every 250 ms -- at once when what it does changes
// (longtask::say(): a line under the words).
static lv_obj_t *s_wait_overlay = nullptr, *s_wait_bar = nullptr, *s_wait_what = nullptr;
static const char* s_wait_said = nullptr;
static uint32_t s_wait_from = 0, s_wait_drawn = 0;
static void longWait(longtask::Event e, uint32_t done, uint32_t total) {
  watchdog::feed();
  const uint32_t now = millis();
  if (e == longtask::END) {
    if (s_wait_overlay) lvport::deleteLater(s_wait_overlay);
    s_wait_overlay = s_wait_bar = s_wait_what = nullptr;
    s_wait_said = nullptr;
    return;
  }
  if (e == longtask::START) {
    s_wait_from = now ? now : 1;
    if (total) return;
  } else if (now - s_wait_from < 1000) {
    return;
  }
  const char* said = longtask::what();
  if (s_wait_overlay && said == s_wait_said && now - s_wait_drawn < 250 && done < total) return;
  s_wait_drawn = now;
  if (!s_wait_overlay) {
    s_wait_overlay = dimOverlay(lv_layer_top());
    lv_obj_t* panel = lv_obj_create(s_wait_overlay);
    lv_obj_set_size(panel, lv_display_get_horizontal_resolution(NULL) * 3 / 5, LV_SIZE_CONTENT);
    lv_obj_center(panel);
    lv_obj_set_scrollable(panel, false);
    lv_obj_set_style_bg_color(panel, lv_color_hex(theme::BG), 0);
    lv_obj_set_style_border_color(panel, lv_color_hex(theme::EDGE), 0);
    lv_obj_set_style_border_width(panel, 1, 0);
    lv_obj_set_style_radius(panel, theme::RADIUS, 0);
    lv_obj_set_style_pad_all(panel, theme::PAD * 2, 0);
    lv_obj_set_style_pad_row(panel, theme::PAD, 0);
    lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(panel, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    label(panel, TR("Please wait"), THEME_FONT_BODY, theme::TEXT);
    s_wait_what = label(panel, "", THEME_FONT_SMALL, theme::TEXT_MUTED);
    lv_obj_set_width(s_wait_what, LV_PCT(100));
    lv_obj_set_style_text_align(s_wait_what, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(s_wait_what, LV_LABEL_LONG_DOT);
    s_wait_bar = lv_bar_create(panel);
    lv_obj_set_size(s_wait_bar, LV_PCT(100), 6);
    lv_bar_set_range(s_wait_bar, 0, 1000);
    lv_obj_set_style_bg_color(s_wait_bar, lv_color_hex(theme::SURFACE_2), 0);
    lv_obj_set_style_bg_color(s_wait_bar, lv_color_hex(theme::ACCENT), LV_PART_INDICATOR);
  }
  if (said != s_wait_said || !s_wait_said) {
    s_wait_said = said;
    lv_label_set_text(s_wait_what, said ? ::i18n::tr(said) : "");
    lv_obj_set_hidden(s_wait_what, !said);
  }
  lv_obj_set_hidden(s_wait_bar, total == 0);
  if (total) lv_bar_set_value(s_wait_bar, (int32_t)((uint64_t)1000 * (done > total ? total : done) / total), LV_ANIM_OFF);
  lv_refr_now(NULL);
}

void UITask::begin(DisplayDriver* display_drv, SensorManager* sensors, NodePrefs* node_prefs) {
  crashlog::begin();   // the run before kept, if it ended in a crash, before anything is noted
  s_ui = this;
  _ui_started_ms = millis();
  _display = display_drv;
  _sensors = sensors;
  _prefs = node_prefs;
  longtask::hook() = longWait;   // a long job from here on: the popup above
  s_prefs = node_prefs;
  if (node_prefs) battery::useCurve(node_prefs->batt_curve_mv);   // Settings > Battery curve

  _core = new UiCore();
  _core->begin(node_prefs, sensors, this);
  _core->flow.keepHistory();   // the map's recent packets, to play again
  coverageBegin();             // MatterMap recording: only if turned on in Settings
  {  // history kept on the SD card: back into the ring, then every new entry to it
    int hk = lvport::loadHistKeep();
    s_archive.setKeep(histstore::KEEP[hk >= 0 && hk < histstore::KEEP_COUNT ? hk : histstore::KEEP_DEFAULT]);
    int lc = lvport::loadLiveCap();
    mapview::s_live_cache.setLimit((uint64_t)mapview::LIVE_CAP_MB[lc >= 0 && lc < mapview::LIVE_CAP_COUNT ? lc : mapview::LIVE_CAP_DEFAULT] << 20);
    mapDownloaderInit();
    s_archive.restore(_core->history, _core->dm_unread);
    _core->history.setArchive(&s_archive);
  }
  trailJournalRestore();   // a trail cut off by a restart or a flat battery
  {
    char fw[32];
    snprintf(fw, sizeof(fw), "solo-%s", FIRMWARE_VERSION);
    crashlog::writeReport(lvport::mountStorage(), fw, SOLO_BOARD_ID, lvport::resetReason(), s_crash_file, sizeof(s_crash_file));
  }
  _tap_wake = lvport::loadTapWake();
  msgtext::seedQuick(node_prefs);   // "OK" in quick message 1 on first boot
  _nearby = new NearbyModel();
  _nearby->bindModel(_core, node_prefs);
  _scan = new NearbyModel();
  _scan->bindModel(_core, node_prefs);
  _scan->setSource(NearbyModel::SRC_SCAN);

#ifdef PIN_USER_BTN
  user_btn.begin();
#endif
#ifdef PIN_BUZZER
  soundctl::applyMode(_prefs, _buzzer, isClientConnected(), rtc_clock.getCurrentTime());
  _buzzer.setVolume(_prefs ? _prefs->buzzer_volume : 4);
  _buzzer.begin();   // plays the startup sound unless muted
#endif

  lv_init();
  lv_tick_set_cb([]() -> uint32_t { return (uint32_t)millis(); });
  if (!lvport::begin()) {
    Serial.println("ui-lvgl: no memory for display buffers");
    return;
  }
  theme::setAccent(lvport::loadAccent());
  theme::setLight(lvport::loadLight());
  theme::install(lv_display_get_default());
  lv_display_add_event_cb(lv_display_get_default(), [](lv_event_t*) {
    styleBatchEnd();   // a screen just built: its styles in place before the frame (Widgets.h)
    rowsFitPending();
    if (s_hdr_fit && s_ui) { s_hdr_fit = false; s_ui->fitHeader(); }
    if (s_ui) s_ui->firstFrame();
  }, LV_EVENT_REFR_START, NULL);

  buildStatusBar();
  if (!keysUi()) quickPanelBuild();   // QuickPanel.h: ready before the first pull
  applyDisplayPrefs();   // a slider percentage overrides the level main.cpp set
  { char c[24]; lvport::crashSummary(c, sizeof(c)); }   // the dump in flash read now (~45 ms), not on the first Diagnostics
  showHome();
#if FEAT_KID_MODE
  if (kidmode::screenUnlockNeedsPin(_prefs)) lockScreen();   // a reboot doesn't get round the PIN (pocket lock only in Kid Mode)
#else
  if (pinSet()) lockScreen();   // a reboot doesn't get round the PIN
#endif
  showSplash();                // over both; fades out by itself
  if (s_crash_file[0]) {
    char t[80];
    textfit::fmt(t, sizeof(t), TR("Restarted after a fault - report in meshcore/crash/%s"), s_crash_file);
    showToast(t, 6000);
  }
}

MyMesh::Listener* UITask::meshListener() { return _core; }

// The USER button's hold: sound on / off, out of Auto and back to it.
void UITask::toggleMute() {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
#ifdef PIN_BUZZER
  if (!_prefs) return;
  soundctl::toggle(_prefs, _buzzer, isClientConnected());
  prefsSave();
  const bool on = !_buzzer.isQuiet();
  if (on) _buzzer.playForced(soundctl::MEL_VOLUME);
  if (!_asleep) {
    if (soundctl::mode(_prefs) == soundctl::MODE_AUTO) showToast(on ? TR("Auto") : TR("Auto, silent"), 1200);
    else showToast(on ? TR("Sound on") : TR("Sound off"), 1200);
    refreshStatusBar();
  }
#endif
}

static constexpr uint32_t LOCK_OFF_MS = 30000;   // the lock screen's own auto-off cap
static constexpr uint32_t SOS_HOLD_MS = 5000;    // the top button held: the SOS slider

#include "PerfTest.h"   // -D UI_PERF_TEST only: draw profiles and control timing


static void neighboursPoll(UiCore& core, bool imperial);   // NeighboursView.h
void UITask::loop() {
  if (lvport::s_mirror && millis() - lvport::s_mirror_ms > 60000) {   // the live view gone
    lvport::shotBufsFree();
  }
  lvport::netTick();     // WiFi off once its connections have closed
  lvport::deleteDue();   // screens and popups closed last pass, asleep or not
  pollConnection();
  drainCoreEvents();
  sampleHistory();

#if !UI_POWER_BUTTON
  pollButtons();
#endif
  pollPowerButton();
  pollKeys();
  autoSleep();

  _core->compass.inUse(!_asleep);
  _core->loop();
  drainCoreEvents();
  sosTick();
  prefsFlush();
  usbPoll();
  debugProbes();
#ifdef PIN_BUZZER
  _buzzer.loop();
  if (soundctl::tick(_prefs, _buzzer, isClientConnected(), rtc_clock.getCurrentTime()) && !_asleep) refreshStatusBar();
  // The alarm melody repeats until dismissed or the ring window ends.
  if (_core->clock.isRinging() && !_buzzer.isPlaying()) playMelody(soundctl::MEL_ALARM);
#endif
#if HAS_SDR
  sdrTick();
#endif
#if HAS_AIR
  airLoop();
#endif
#if HAS_WIDE_RX
  wideTick();
#endif
  checkLowBattery();
  mapDownloadTick();   // a map download keeps running on any screen, and asleep
  wifiClockTick();
  otaTick();           // so does a firmware update
  coverageTick();      // and a coverage upload
  if (_prefs && s_archive.loop(_core->history, NodePrefs::contactExpiryDays(_prefs->msg_expire))) _thread_dirty = true;
  s_archive.saveUnread(_core->history, _core->dm_unread);
  trailJournalTick();   // the live trail's copy on the card, once a minute
  routeImportTick();   // a GPX read in the background goes to its slot
  themeRestartTick();  // a theme set from the console, asleep or not
  if (_next_trackback.due(1000)) {   // following a route or the trail back, on any screen
    navPollRoute();   // the map and bar keep up
  }

  uint32_t lv_next = 0;
  if (!_asleep) {
    pollScreen();
    lvport::cpuSlow(!cpuNeeded());
    styleBatchEnd();   // a screen built this pass: its style refreshes, once (Widgets.h)
    lv_next = lv_timer_handler();
  } else if (_next_doze.due(2000)) {   // the screen off: doze on battery
    lvport::cpuDoze(dozeOk());
  }
  styleBatchEnd();   // (asleep: built by a message or an alarm, not drawn yet)
  lvport::idle(powerButtonNap(idleMillis(lv_next)));
}

// The buttons: USER (side) and WAKE (top) on the L2, the page's on the sim.
void UITask::pollButtons() {
  // USER (BOOT, side) button: Home's clock page; held and let go, mutes / unmutes, also with the
  // screen off, which it doesn't wake. WAKE (top) button: screen on at once, off on letting
  // go (a press that silenced the alarm, took a screenshot or woke the screen doesn't
  // also switch it off when let go).
  // Either one silences a ringing alarm first. Held in the first 8 s (once the
  // screen is up -- held at power-on it's the ESP32's download mode): CLI rescue.
  bool btn_click = false, btn_hold = false, wake_press = false, wake_release = false;
#ifdef PIN_USER_BTN
  int ev = user_btn.check();
  btn_click = ev == BUTTON_EVENT_CLICK;
  btn_hold = ev == BUTTON_EVENT_LONG_PRESS;
#elif defined(SIM_PLATFORM)
  btn_click = s_sim_btn_click;
  btn_hold = s_sim_btn_hold;
  wake_press = wake_release = s_sim_wake;   // the page's button is a click
  s_sim_btn_click = s_sim_btn_hold = s_sim_wake = false;
#endif
#if UI_WAKE_BUTTON
  if (_next_wake_poll.due(50)) {   // an I2C read, where it is on an expander
    bool down = board.readWakeButton();
    wake_press = down && !_wake_down;
    wake_release = !down && _wake_down;
    _wake_down = down;
    if (wake_press) _wake_since_ms = millis();
  }
#endif
  // Side button held + top button: a screenshot (and neither does its own thing).
  // With the screen off the top one always wakes it, whatever the side one reads.
  // A long hold only arms the mute, which happens on letting go -- so holding
  // the side button a bit long before the top one doesn't mute as well.
  static bool mute_armed = false;
  static bool wake_used = false;   // this press of the top button did something already
  bool shot = false, mute = false;
#ifdef PIN_USER_BTN
  bool side_down = user_btn.isPressed();
  if (wake_press && side_down && !_asleep) { user_btn.cancelClick(); shot = true; mute_armed = false; wake_used = true; }
  if (mute_armed && !side_down) { mute_armed = false; mute = true; }
#elif defined(SIM_PLATFORM)
  shot = s_sim_shot;
  s_sim_shot = false;
  if (mute_armed) { mute_armed = false; mute = true; }   // the page sends the hold on release
#endif
  // Top button held, alone: SOS. Its release then does nothing more.
  bool sos_hold = false;
#if UI_WAKE_BUTTON
  static bool sos_held = false;
  if (wake_release) sos_held = false;
  if (_wake_down && !sos_held && !user_btn.isPressed() && millis() - _wake_since_ms >= SOS_HOLD_MS) {
    sos_held = true;
    sos_hold = true;
  }
#elif defined(SIM_PLATFORM)
  sos_hold = s_sim_wake_hold;
  s_sim_wake_hold = false;
#endif
  // Someone is there: no more of a sound that repeats until read.
  lv_indev_t* touch = lv_indev_get_next(NULL);
  if (btn_click || btn_hold || wake_press || (touch && lv_indev_get_state(touch) == LV_INDEV_STATE_PRESSED)) userInput();
#if FEAT_KID_MODE
  if (kidModeActive()) { shot = false; sos_hold = false; }
#endif
  if (sos_hold) { wake_used = true; sosButtonHeld(); }
  if (wake_press && _core->clock.isRinging()) wake_used = true;
  const bool wake_now = wake_press && _asleep && !wake_used;
  if (wake_now) wake_used = true;   // its release must not put it back to sleep
  const bool sos_press = sosViewOpen() && ((wake_release && !wake_used) || btn_click);   // it takes the buttons
  const bool sleep_now = wake_release && !wake_used && !_asleep && !sos_press;
  if (wake_release) wake_used = false;
  if (shot) { if (!_asleep) takeScreenshot(); }
  else if ((btn_click || btn_hold || wake_press) && _core->clock.isRinging()) ringKey();
  else if (sos_press) sosButton();
  else if (wake_now) wake();
  else if (sleep_now) sleep();
  else if (btn_hold && millis() - _ui_started_ms < 8000) {   // held in the first 8 s: CLI rescue, as on the L1
#if FEAT_KID_MODE
    if (!kidModeActive()) {
      the_mesh.enterCLIRescue();
      showToast(TR("CLI rescue on the USB serial"), 4000);
    }
#else
    the_mesh.enterCLIRescue();
    showToast(TR("CLI rescue on the USB serial"), 4000);
#endif
  }
  else if (btn_hold) {
#if FEAT_KID_MODE
    if (!kidModeActive()) mute_armed = true;
#else
    mute_armed = true;
#endif
  }
  else if (mute) toggleMute();
  else if (btn_click) {   // the side button doesn't wake: pockets
    if (flashlightOn()) flashlightClose();
    else if (quickPanelOpen()) quickPanelClose(true);
    else if (!_asleep && !locked()) goHome();
  }
}

void UITask::userInput() { if (_core->userInput()) stopMelody(); }

// The screen off after the auto-off time (sooner when locked); asleep, a tap
// wakes it if Tap to wake is on.
void UITask::autoSleep() {
  if (_asleep) {
    // Tap to wake (off: the top button only). An I2C read on the touch panel.
    if (_tap_wake && _next_touch_poll.due(50)) {
      if (lvport::touched()) { lvport::swallowTouch(); userInput(); wake(); }
    }
  } else {
    if (lv_display_get_inactive_time(NULL) < 1000) the_mesh.noteUserInput();
    // Locked, nobody's using it: the lock screen goes dark after LOCK_OFF_MS
    // even with auto-off at Never (a woken-up pocket, a boot PIN, a message).
    uint32_t aoff = autoOffMillis();
#if FEAT_KID_MODE
    if (kidUnlockOpen() && lv_display_get_inactive_time(NULL) > LOCK_OFF_MS) kidUnlockClose();
#endif
    if (locked() && (aoff == 0 || aoff > LOCK_OFF_MS)) aoff = LOCK_OFF_MS;
    if (aoff > 0 && lv_display_get_inactive_time(NULL) > aoff && !_core->clock.isRinging() && !otaBusy() && !flashlightOn() && !_core->sos.counting()) sleep();
  }
}

// Build-flag experiments and reports (UI_HEAP_REPORT, LCD_READ_TEST, UI_PERF_TEST).
void UITask::debugProbes() {
#if defined(UI_HEAP_REPORT) && defined(ESP32)
  // -D UI_HEAP_REPORT: internal / PSRAM heap once, 20 s after boot.
  static bool heap_done = false;
  if (!heap_done && millis() > 20000) {
    heap_done = true;
    Serial.printf("HEAP internal free %u largest %u min %u | psram free %u | idf %s\n",
                  (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                  (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                  (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
                  (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), esp_get_idf_version());
  }
#endif
#if defined(LCD_READ_TEST) && defined(ESP32)
  // Experiment: can the panel be read (0x0A power mode, 0x04 ID, 0x45 scanline)?
  static bool lcd_done = false;
  if (!lcd_done && millis() > 12000) {
    lcd_done = true;
    auto& p = display.panel();
    for (uint8_t op : {0x03, 0x0B})
      for (uint8_t dummy : {0, 1, 8}) {
        uint32_t pm = p.readReg(op, 0x0A, dummy, 8), id = p.readReg(op, 0x04, dummy, 24);
        Serial.printf("LCD op %02X dummy %u: 0A=%08lX 04=%08lX 45:", op, dummy, (unsigned long)pm, (unsigned long)id);
        for (int i = 0; i < 12; i++) {
          uint32_t t = micros();
          uint32_t s = p.readReg(op, 0x45, dummy, 16);
          Serial.printf(" %04lX@%lu", (unsigned long)s, (unsigned long)(t % 100000));
          delayMicroseconds(1300);
        }
        Serial.println();
      }
  }
#endif
#if defined(UI_PERF_TEST) && defined(ESP32)
  perfWalk();   // PerfTest.h
#endif
}

// The open screen's own refreshes, each at its pace; the status bar and the
// open pages' readings once a second. Only with the screen on.
void UITask::pollScreen() {
  if (_next_status.due(1000)) {
    refreshStatusBar();
    refreshLock();
    if (_screen == SCR_HOME) refreshHome();
    if (s_chats_stale && !_nav_overlay) refreshChats();   // a row was held when it came
    refreshDiag();
    refreshGps();
    refreshBattCurve();
    if (quickPanelOpen() || options::isOpen()) quickPanelRefresh();
  }
  // The magnetometer's turns with the hand, a course walked once a second.
  if (_screen == SCR_COMPASS && _next_compass.due(_core->compass.calibrated() ? 100 : 1000)) refreshCompass();
#if HAS_COMPASS
  if (_screen == SCR_COMPASS_CAL && _next_compass.due(60)) pollCompassCal();
#endif
  if (sosViewOpen()) sosPoll();
  else if (locked()) lockPoll();
  else if (_screen == SCR_HOME) { homeSwipePoll(); homeMapLoop(); }
  else if (_screen == SCR_GALLERY) galleryTick();
  if ((_screen == SCR_NEARBY || _screen == SCR_NODE) && _next_nearby.due(_scanning ? 250 : 2000)) {
    // Scan results trickle in over a few seconds: poll fast while scanning.
    if (_scanning && (int32_t)(millis() - _scan_until_ms) >= 0) _scanning = false;
    if (_screen == SCR_NEARBY) {
      refreshNearbyList();
      if (_scan_overlay) refreshScanPopup();
    } else {
      refreshNode();
    }
  }
  fillTick();
  if (_screen == SCR_MAP) mapLoop();
  if (_screen == SCR_WIFI) pollWifiScan();
  if (_screen == SCR_STORAGE) pollStorage();
  if (_screen == SCR_ADMIN) adminPoll();
  neighboursPoll(*_core, _prefs && _prefs->units_imperial);
  if (_screen == SCR_ROUTE && _next_route.due(200)) {
    routePoll();
  }
  roomPoll();
  if (_screen == SCR_CLOCK && _next_clock.due(100)) {   // stopwatch tenths
    refreshClock();
  }
  if (_screen == SCR_MELODY && _next_clock.due(30)) {    // the playing note's highlight keeps up
    refreshMelody();
  }
  if (_screen == SCR_THREAD && _thread_list && _next_thread_check.due(500)) {
    uint32_t sig = threadSignature();
    if (_thread_dirty || sig != _thread_sig) refreshThread();
    else if (!_next_thread_ages.waiting()) refreshThreadAges();
    messagePopupTick();
  }
}

// How long loop() may sleep: nothing is due before then. A tick while the
// mesh has packets queued; briefly while a melody plays (its notes are timed
// here), frames to or from the app wait (read one a pass, sent spaced out) or
// the mesh makes them a pass at a time (the contact list: 112 contacts took 6 s
// with the screen off, a 50 ms sleep between two). A frame arriving from the
// app over BLE wakes the loop, as does a packet (LoopNap.h).
uint32_t UITask::idleMillis(uint32_t lv_next) {
  if (the_mesh.hasPendingWork()) return 1;   // a packet to go out may be waiting for a free channel
#ifdef PIN_BUZZER
  bool sound = _buzzer.isPlaying();
#if HAS_SDR
  if (sdrPlaying()) sound = false;   // the audio task's own: the loop isn't in it
#endif
  if (sound) return 1;
#endif
  if (the_mesh.appFramesPending()) return 1;
  if (isClientConnected() && _serial->hasPendingFrames()) return 2;
  // Asleep: as often as the buttons and tap to wake are polled; seldom where the button's own
  // interrupt ends the nap, but for a packet waiting for its time and the GPS's bytes.
  if (_asleep) return lightsleep::ready() && !lightsleep::held() && !the_mesh.hasQueuedSends() ? 250 : 50;
  return lv_next < 10 ? lv_next : 10;   // LVGL's next timer: a refresh, an animation, input
}

// The live trail to where the next start finds it.
void UITask::keepTrail() {
  if (!trailJournalTick(true)) _core->trail.onShutdown();   // no card: the internal slot, if enabled
}

void UITask::shutdown(bool restart) {
#if HAS_SDR
  sdrStop();
  sdrReturn();   // the radio as its driver left it, to be put to sleep
#endif
#if HAS_WIDE_RX
  wideStop();
#endif
  s_prefs_dirty_ms = s_prefs_save_at = 0;
  clearPinBuffers();
  saveBeforeShutdown();
  keepTrail();
  s_archive.saveUnread(_core->history, _core->dm_unread, true);
#if BATT_LEARN
  if (!restart) _core->battLearnOnPowerOff();   // a restart keeps the run, to go on
#endif
#ifdef PIN_BUZZER
  _buzzer.shutdown();   // the goodbye sound, unless muted
#ifndef SIM_PLATFORM   // the sim's single thread would freeze the page
  for (uint32_t t0 = millis(); _buzzer.isPlaying() && millis() - t0 < 2500; ) { _buzzer.loop(); delay(10); }
#endif
#endif
  lvport::panelSettle();
  powerDown(restart, _display, _sensors);
}

// Settings > Power > Battery shutdown (NodePrefs::low_batt_mv), as
// ui-new does it: a smoothed reading every 8 s, never while on USB power.
void UITask::checkLowBattery() {
  if (_next_batt.waiting()) return;
  if (!_board->isBattReadSafe(millis())) return;   // a transmit's sag isn't the charge: next pass
  _next_batt.in(8000);
  uint16_t raw = getBattMilliVolts();
  if (raw > 0) _batt_mv = _batt_smooth.add(raw);
#if BATT_LEARN
  _core->battLearnTick(millis(), _batt_mv, _board->isExternalPowered(), !_asleep);
  if (_prefs && _prefs->batt_learn_note) {   // what the last run came to
    const char* note = UiCore::battLearnNoteText(_prefs->batt_learn_note);
    _prefs->batt_learn_note = 0;
    prefsSave();
    showToast(note, 3000);
  }
#endif
  if (!_batt_smooth.settled() || !lowBatteryShutdownDue(_batt_mv, _prefs)) { _core->batteryTick(_batt_mv, _board->isExternalPowered()); return; }
#if BATT_LEARN
  _core->battLearnOnShutdown();   // saved with the prefs by shutdown()
#endif
  wake();
  showToast(TR("Low battery - shutting down"), 3000);
  lv_timer_handler();
  delay(2000);
  shutdown();
}

uint32_t UITask::autoOffMillis() const {
  return _core->sos.screenMs(_prefs ? (uint32_t)_prefs->auto_off_secs * 1000UL : 0);
}

static void bannerDismiss();   // below, with the banner

void UITask::sleep() {
  if (_asleep) return;
  _asleep = true;
  quickPanelClose(false);
  flashlightClose();
  bannerDismiss();
  if (sosViewOpen()) sosViewClose();
  if (_toast) {   // same: the toast's timer won't run while asleep
    if (_toast_timer) lv_timer_pause(_toast_timer);
    lv_anim_delete(_toast, NULL);
    lv_obj_set_hidden(_toast, true);
  }
  lvport::panelSettle();
  if (_display) _display->turnOff();
  prefsSaveSoon(0);   // nothing to stall now
  lvport::powerSave(true, _tap_wake);
  clearPinBuffers();
#if FEAT_KID_MODE
  if ((_prefs && _prefs->auto_lock) || kidmode::screenUnlockNeedsPin(_prefs)) lockScreen();   // Lock screen, or a screen PIN
#else
  if ((_prefs && _prefs->auto_lock) || pinSet()) lockScreen();   // Lock screen, or a screen PIN
#endif
}

void UITask::wake() {
  lv_display_trigger_activity(NULL);
  if (!_asleep) return;
  _asleep = false;
  lvport::powerSave(false, _tap_wake);
  if (_display) _display->turnOn();   // dark until the frame below is on the panel
  refreshStatusBar();
  if (_screen == SCR_HOME) refreshHome();
  if (_screen == SCR_THREAD) { if (locked()) refreshThread(); else reopenThreadIfUnread(); }   // locked: on unlocking
#if FEAT_KID_MODE
  if (_map_live_defer && _screen == SCR_MAP && !locked()) mapLiveBegin();
#endif
  if (_core->sos.acked()) sosLive();   // who answered, and what: it mustn't be missed
  lv_obj_invalidate(lv_screen_active());
  lv_refr_now(NULL);
  lvport::backlightFadeIn();
}

// ── Core events ───────────────────────────────────────────────────────────────

void UITask::drainCoreEvents() {
  UiEvent ev;
  while (_core->events.pop(ev)) {
    switch (ev.type) {
    case UiEventType::MessageArrived:
#if FEAT_KID_MODE
      if (kidModeActive() && (ev.kind != UIEventType::channelMessage || !the_mesh.kidChannelAllowed(ev.idx))) break;
#endif
      onMessageArrived(ev);
      break;
    case UiEventType::SosSent:
      if (ev.flag) {
        sosOpen();
        playMelody(soundctl::MEL_ARRIVE);
      }
      break;
    case UiEventType::SosAcked:
      sosOpen();
      playMelody(ev.flag ? soundctl::MEL_ALARM : soundctl::MEL_ARRIVE);
      break;
    case UiEventType::BatteryLow:
      showToast(ev.text, 5000);
#ifdef PIN_BUZZER
      if (!_buzzer.isQuiet()) playMelody(soundctl::MEL_LOW);
#endif
      break;
    case UiEventType::SaveFailed:
      showToast(TR("Not saved: storage full"), 5000);
      break;
    case UiEventType::RouteAlert:   // following a planned route: off it, back on, at its end
      showToast(ev.text, 4000);
#ifdef PIN_BUZZER
      if (!_buzzer.isQuiet()) playMelody(ev.flag ? soundctl::MEL_ARRIVE : soundctl::MEL_LEAVE);
#endif
      break;
    case UiEventType::SosTrialOver:
      showToast(TR("SOS test: no answer"), 5000);
      break;
    case UiEventType::SosHeard: {
      char text[48];
      textfit::fmt(text, sizeof(text), TR("SOS: %s"), ev.text);
      showToast(text, 5000);
      break;
    }
    case UiEventType::SosEnded: {
      char text[48];
      textfit::fmt(text, sizeof(text), TR("SOS over: %s"), ev.text);
      showToast(text, 4000);
      break;
    }
    case UiEventType::ClockAlert:
      showRing(ev.text);
      playMelody(soundctl::MEL_ALARM);
      break;
    case UiEventType::ClockRingEnded:
      stopMelody();
      hideRing();
      break;
    case UiEventType::LiveShareEnded:
      showToast(TR("Live share ended"));
      break;
    case UiEventType::LocatorCrossed:
      showToast(ev.text, 3000);
#ifdef PIN_BUZZER
      if (!_buzzer.isQuiet()) playMelody(ev.flag ? soundctl::MEL_ARRIVE : soundctl::MEL_LEAVE);
#endif
      break;
    case UiEventType::LocatorBeep:   // Settings > Map > Proximity beeper
      playMelody(soundctl::MEL_TICK);
      break;
    case UiEventType::MessageStillUnread:
#if FEAT_KID_MODE
      if (kidModeActive() && (ev.kind != UIEventType::channelMessage || !the_mesh.kidChannelAllowed(ev.idx))) break;
#endif
      notifyMessage(ev);
      break;
    case UiEventType::AdvertHeard:
      notify(ev.flag ? UIEventType::advertReceivedFlood : UIEventType::advertReceivedZeroHop);
      break;
    default:
      break;
    }
  }
}

// ── Message banner ──
// An incoming message slides down from under the status bar: an icon, the
// sender (or channel) and the start of the text. A tap opens the conversation
// (not while the screen is locked), a swipe up puts it away, and it goes by
// itself after BANNER_MS. The toast at the bottom stays for everything else.
static lv_obj_t*   s_banner = nullptr;
static lv_obj_t*   s_banner_icon = nullptr;
static lv_obj_t*   s_banner_title = nullptr;
static lv_obj_t*   s_banner_text = nullptr;
static lv_timer_t* s_banner_timer = nullptr;
static UIEventType s_banner_kind = UIEventType::none;
static int16_t     s_banner_ch = -1;
static uint8_t     s_banner_key[4];
static const uint32_t BANNER_MS = 4000;

static void bannerHidden(lv_anim_t* a) { lv_obj_set_hidden((lv_obj_t*)a->var, true); }
static void bannerHide() {
  if (!s_banner || lv_obj_is_hidden(s_banner)) return;
  if (s_banner_timer) lv_timer_pause(s_banner_timer);
  lv_anim_delete(s_banner, NULL);
  int32_t off = -(lv_obj_get_height(s_banner) + theme::STATUS_H);
  anim::run(s_banner, anim::setTy, lv_obj_get_style_translate_y(s_banner, LV_PART_MAIN), off, anim::OUT_MS, bannerHidden);
}
static void bannerTimerCb(lv_timer_t* t) { (void)t; bannerHide(); }
// Gone at once, no slide: LVGL's timers and animations stand still while the
// screen sleeps, so a banner left up would still be there on waking.
static void bannerDismiss() {
  if (!s_banner) return;
  if (s_banner_timer) lv_timer_pause(s_banner_timer);
  lv_anim_delete(s_banner, NULL);
  lv_obj_set_hidden(s_banner, true);
}
static void onBanner(lv_event_t* e) {
  if (lv_event_get_code(e) == LV_EVENT_GESTURE) {
    if (lv_indev_get_gesture_dir(lv_indev_active()) == LV_DIR_TOP) bannerHide();
    return;
  }
  bannerHide();
  s_ui->bannerOpen();
}

// Built once, behind the status bar (made just after it on the top layer).
static void bannerBuild() {
  const int32_t w = lv_display_get_horizontal_resolution(NULL);
  s_banner = lv_obj_create(lv_layer_top());
  lv_obj_set_scrollable(s_banner, false);
  lv_obj_set_gesture_bubble(s_banner, false);
  lv_obj_set_size(s_banner, w - 12, LV_SIZE_CONTENT);
  lv_obj_align(s_banner, LV_ALIGN_TOP_MID, 0, theme::STATUS_H + 2);
  // Raised off the page: lighter than it on the dark theme, white on the light.
  lv_obj_set_style_bg_color(s_banner, lv_color_hex(theme::s_light ? theme::SURFACE : theme::SURFACE_2), 0);
  lv_obj_set_style_bg_color(s_banner, lv_color_hex(theme::s_light ? theme::SURFACE_2 : theme::SURFACE), LV_STATE_PRESSED);
  lv_obj_set_style_border_color(s_banner, lv_color_hex(theme::EDGE), 0);
  lv_obj_set_style_border_width(s_banner, 1, 0);
  lv_obj_set_style_radius(s_banner, theme::RADIUS, 0);
  lv_obj_set_style_shadow_width(s_banner, 12, 0);
  lv_obj_set_style_shadow_color(s_banner, lv_color_hex(0x000000), 0);
  lv_obj_set_style_shadow_opa(s_banner, theme::s_light ? LV_OPA_20 : LV_OPA_60, 0);
  lv_obj_set_style_pad_all(s_banner, 8, 0);
  lv_obj_set_style_pad_column(s_banner, 10, 0);
  lv_obj_set_flex_flow(s_banner, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(s_banner, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_add_event_cb(s_banner, onBanner, LV_EVENT_CLICKED, NULL);
  lv_obj_add_event_cb(s_banner, onBanner, LV_EVENT_GESTURE, NULL);
  s_banner_icon = label(s_banner, LV_SYMBOL_ENVELOPE, THEME_FONT_TITLE, theme::ACCENT);
  lv_obj_set_width(s_banner_icon, 20);   // the text lines up whichever icon
  lv_obj_set_style_text_align(s_banner_icon, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_t* col = flexBox(s_banner, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_width(col, 1);
  lv_obj_set_flex_grow(col, 1);
  lv_obj_set_style_pad_row(col, 1, 0);
  s_banner_title = label(col, "", THEME_FONT_BODY, theme::TEXT);
  oneLine(s_banner_title);
  lv_obj_set_width(s_banner_title, LV_PCT(100));
  s_banner_text = label(col, "", THEME_FONT_SMALL, theme::TEXT_MUTED);
  lv_label_set_long_mode(s_banner_text, LV_LABEL_LONG_MODE_DOTS);   // (LONG_DOT cuts at the max height)
  lv_obj_set_width(s_banner_text, LV_PCT(100));
  lv_obj_set_style_max_height(s_banner_text, lv_font_get_line_height(THEME_FONT_SMALL) * 2, 0);   // two lines, then "..."
  lv_obj_set_hidden(s_banner, true);
}

static void bannerShow(const char* icon, const char* title, const char* text) {
  if (!s_banner) return;
  lv_label_set_text(s_banner_icon, icon);
  lv_label_set_text(s_banner_title, title);
  lv_label_set_text(s_banner_text, text);
  bool shown = !lv_obj_is_hidden(s_banner);
  lv_anim_delete(s_banner, NULL);
  lv_obj_set_hidden(s_banner, false);
  if (!shown) {   // a new one while it's up just changes the text
    lv_obj_align(s_banner, LV_ALIGN_TOP_MID, 0, belowTopBar() + 2);
    layoutNow(s_banner);
    anim::run(s_banner, anim::setTy, -(lv_obj_get_height(s_banner) + theme::STATUS_H), 0, anim::SCREEN_MS);
  } else {
    lv_obj_set_style_translate_y(s_banner, 0, 0);
  }
  if (!s_banner_timer) s_banner_timer = lv_timer_create(bannerTimerCb, BANNER_MS, NULL);
  lv_timer_set_period(s_banner_timer, BANNER_MS);
  lv_timer_reset(s_banner_timer);
  lv_timer_resume(s_banner_timer);
}

void UITask::bannerOpen() {
  if (locked()) return;   // the lock screen first
#if FEAT_KID_MODE
  if (kidModeActive()) {
    if (s_banner_kind == UIEventType::channelMessage && s_banner_ch >= 0 && the_mesh.kidChannelAllowed(s_banner_ch))
      openChannel((uint8_t)s_banner_ch);
    return;
  }
#endif
  if (s_banner_kind == UIEventType::channelMessage && s_banner_ch >= 0) openChannel((uint8_t)s_banner_ch);
  else if (s_banner_kind == UIEventType::contactMessage) openDM(s_banner_key);
  else showChats();   // a room post: the list
}

// The sound of the message's own conversation.
void UITask::notifyMessage(const UiEvent& ev) {
  if (ev.kind == UIEventType::contactMessage && ev.flag) {   // the sender's alert / melody overrides
    memcpy(_notif_dm_prefix, ev.key, 4);
    _notif_dm_valid = true;
  }
  if (ev.kind == UIEventType::channelMessage) _notif_ch_idx = ev.idx;
  notify(ev.kind);
}

void UITask::onMessageArrived(const UiEvent& ev) {
  notifyMessage(ev);
  // The banner: the name from the event, the text from the newest history entry.
  const char* text = "";
  const char* icon = LV_SYMBOL_ENVELOPE;
  s_banner_kind = ev.kind;
  s_banner_ch = ev.idx;
  memcpy(s_banner_key, ev.key, 4);
  if (ev.kind == UIEventType::channelMessage) {
    icon = "#";
    int pos = ev.idx >= 0 ? _core->history.histEntryForChannel(ev.idx, 0) : -1;
    if (pos >= 0) text = _core->history.chAtPos(pos).text;
  } else if (ev.kind == UIEventType::contactMessage) {
    int pos = _core->history.dmHistEntryForContact(ev.key, 0);
    if (pos >= 0) text = _core->history.dmAtPos(pos).text;
  } else {
    icon = LV_SYMBOL_LIST;   // a room
  }
  // Wake for the message unless an app is already showing it, or the user
  // turned message-wake off.
  bool wake_disabled = _prefs && (!_prefs->msg_wake || inQuietHours(*_prefs, rtc_clock.getCurrentTime()));   // quiet hours: dark too
  if (_asleep && !wake_disabled && !isClientConnected()) wake();
  else if (!_asleep) lv_display_trigger_activity(NULL);
  bool open_here = _screen == SCR_THREAD &&
      (ev.kind == UIEventType::channelMessage ? _thread_is_channel && ev.idx == _thread_channel
                                              : !_thread_is_channel && memcmp(_thread_key, ev.key, 4) == 0);
  bool banner = !_prefs || _prefs->msg_alert != NodePrefs::MSG_ALERT_OFF;
  if (!open_here && banner && !_asleep) bannerShow(icon, ev.text, text);   // not over the very conversation it's in
  if (_screen == SCR_CHATS && !_nav_overlay) refreshChats();   // new unread counts (not under an open popup)
}

// On screen: a conversation left open under the lock or a dark display isn't read.
bool UITask::threadInView() const {
  return !_asleep && !locked() && _screen == SCR_THREAD;
}

bool UITask::isViewingChannel(uint8_t channel_idx) {
  return threadInView() && _thread_is_channel && _thread_channel == channel_idx;
}

bool UITask::isViewingDM(const uint8_t* pub_key) {
  return threadInView() && !_thread_is_channel && memcmp(_thread_key, pub_key, 4) == 0;
}

// ── Status bar + toast (top layer, over every screen) ─────────────────────────

static void onStatusBarTouch(lv_event_t* e);   // QuickPanel.h

void UITask::buildStatusBar() {
  // The banner and the toast first: the status bar, made after them, covers
  // them as they slide in and out from under it.
  bannerBuild();
  _toast = lv_obj_create(lv_layer_top());
  lv_obj_set_scrollable(_toast, false);
  lv_obj_set_clickable(_toast, false);
  lv_obj_set_size(_toast, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  // On the light theme a dark pill, as a phone's: a light one was lost on the page.
  lv_obj_set_style_bg_color(_toast, lv_color_hex(theme::s_light ? theme::TEXT : theme::SURFACE_2), 0);
  lv_obj_set_style_border_color(_toast, lv_color_hex(theme::EDGE), 0);
  lv_obj_set_style_border_width(_toast, theme::s_light ? 0 : 1, 0);
  lv_obj_set_style_radius(_toast, theme::RADIUS, 0);
  lv_obj_set_style_pad_hor(_toast, 12, 0);
  lv_obj_set_style_pad_ver(_toast, 6, 0);
  lv_obj_align(_toast, LV_ALIGN_TOP_MID, 0, theme::STATUS_H + 4);   // slides down from under the status bar
  lv_obj_t* tl = label(_toast, "", THEME_FONT_BODY, theme::s_light ? theme::SURFACE : theme::TEXT);
  lv_label_set_long_mode(tl, LV_LABEL_LONG_MODE_WRAP);   // long texts wrap instead of running off the screen
  lv_obj_set_style_max_width(tl, lv_display_get_horizontal_resolution(NULL) - 40, 0);
  lv_obj_set_style_text_align(tl, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_hidden(_toast, true);
  lv_obj_t* bar = lv_obj_create(lv_layer_top());
  s_status_bar = bar;
  styleOpaque(bar, theme::BG);
  lv_obj_set_scrollable(bar, false);
  lv_obj_set_press_lock(bar, true);   // pulled down past it: still its touch (the quick panel)
  lv_obj_set_gesture_bubble(bar, false);
  lv_obj_add_event_cb(bar, onStatusBarTouch, LV_EVENT_ALL, NULL);
  lv_obj_set_size(bar, LV_PCT(100), theme::STATUS_H);
  lv_obj_align(bar, LV_ALIGN_TOP_MID, 0, 0);
  lv_obj_set_style_pad_hor(bar, theme::PAD, 0);

  _status_time = label(bar, "--:--", THEME_FONT_SMALL, theme::TEXT);
  lv_obj_align(_status_time, LV_ALIGN_LEFT_MID, 0, 0);
  _status_batt = label(bar, "", THEME_FONT_ICONS, theme::TEXT_MUTED);
  lv_obj_align(_status_batt, LV_ALIGN_RIGHT_MID, 0, 0);
  _status_chg = label(bar, LV_SYMBOL_CHARGE, THEME_FONT_ICONS, theme::OK);
  lv_obj_set_hidden(_status_chg, true);
  _status_icons = lv_obj_create(bar);
  lv_obj_remove_style_all(_status_icons);
  lv_obj_set_clickable(_status_icons, false);
  lv_obj_set_size(_status_icons, 200, LV_PCT(100));   // fixed: packed to its right edge
  lv_obj_set_flex_flow(_status_icons, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(_status_icons, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(_status_icons, 2, 0);


  refreshStatusBar();
}

// lv_obj_align_to(o, base, LV_ALIGN_OUT_LEFT_MID, dx, 0), `base` a sibling,
// for what's refreshed every second: LVGL restyles the box on every call, so
// it redraws moved or not -- here it's only moved.
static void placeLeftOf(lv_obj_t* o, lv_obj_t* base, int32_t dx) {
  layoutNow(o);
  int32_t x = lv_obj_get_x(base) - lv_obj_get_width(o) + dx;
  int32_t y = lv_obj_get_y(base) + (lv_obj_get_height(base) - lv_obj_get_height(o)) / 2;
  if (lv_obj_get_style_align(o, LV_PART_MAIN) != LV_ALIGN_TOP_LEFT || lv_obj_get_x(o) != x || lv_obj_get_y(o) != y)
    lv_obj_align_to(o, base, LV_ALIGN_OUT_LEFT_MID, dx, 0);
}

// Whether the title fits its bar. The bar is a row where the title takes what
// the rest leave, so the rest gives way: the words of the screen's buttons
// (their icons stay, last button first), then the battery's % or volts on the
// clock pill (its icon stays). Only when that is not enough is the title cut,
// on its one line, with "...".
void UITask::fitHeader() {
  if (!_header || !_hdr_clock || !_hdr_title) return;
  lv_obj_t* lbl[8];   // the collapsible labels, in the row's order
  int n = 0;
  const int cnt = (int)lv_obj_get_child_count(_header);
  for (int i = 0; i < cnt && n < 8; i++) {
    lv_obj_t* b = lv_obj_get_child(_header, i);
    if (!lv_obj_check_type(b, &lv_button_class) || lv_obj_get_child_count(b) == 0) continue;
    lv_obj_t* l = lv_obj_get_child(b, 0);
    if (lv_obj_check_type(l, &lv_label_class)) lbl[n++] = l;
  }
  lv_point_t tsz;
  lv_text_get_size(&tsz, lv_label_get_text(_hdr_title), THEME_FONT_TITLE, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
  auto place = [&]() {   // the row stops short of the clock pill
    layoutNow(_hdr_clock);
    const int32_t w = lv_obj_get_width(_hdr_clock);
    if (lv_obj_get_style_pad_right(_header, LV_PART_MAIN) != w) {
      lv_obj_set_style_pad_right(_header, w, 0);
      lv_obj_align(_hdr_clock, LV_ALIGN_RIGHT_MID, w, 0);   // aligned inside the padding: out into it
    }
    layoutNow(_header);
    return lv_obj_get_width(_hdr_title) >= tsz.x;
  };
  for (int i = 0; i < n; i++) collapseLabel(lbl[i], THEME_FONT_SMALL, false);
  if (_hdr_batt && s_hdr_batt_full[0]) { s_hdr_batt_short = false; setText(_hdr_batt, s_hdr_batt_full); }
  if (place()) return;
  for (int i = n - 1; i >= 0; i--) {
    collapseLabel(lbl[i], THEME_FONT_SMALL, true);
    if (place()) return;
  }
  if (_hdr_batt && s_hdr_batt_icon[0] && strcmp(s_hdr_batt_full, s_hdr_batt_icon) != 0) {
    s_hdr_batt_short = true;
    setText(_hdr_batt, s_hdr_batt_icon);
    place();
  }
}

// Four rising bars, `lit` of them in the grey of the other status icons, the
// rest faint: the status bar's signal, as tall as the icon font's glyphs. An
// old reading (`stale`) has its lit bars faded halfway.
static void signalBars(lv_obj_t* parent, int lit, bool stale) {
  static const int8_t H[4] = { 4, 7, 10, 13 };
  lv_obj_t* box = lv_obj_create(parent);
  lv_obj_remove_style_all(box);
  lv_obj_set_clickable(box, false);
  lv_obj_set_size(box, 4 * 3 + 3, 14);
  for (int i = 0; i < 4; i++) {
    lv_obj_t* b = lv_obj_create(box);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, 3, H[i]);
    lv_obj_set_pos(b, i * 4, 14 - H[i]);
    lv_obj_set_style_bg_opa(b, i >= lit ? LV_OPA_30 : stale ? LV_OPA_60 : LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(theme::TEXT_MUTED), 0);
    lv_obj_set_style_radius(b, 1, 0);
  }
}

void UITask::refreshStatusBar() {
  if (!_status_time) return;
  struct tm ti;
  if (localTime(_prefs, ti)) {
    char clk[12];
    fmtClock(clk, sizeof(clk), ti, _prefs, true);
    setText(_status_time, clk);
  } else {
    setText(_status_time, "--:--");
  }

  // Battery: an icon, % or volts per Settings > Power > Battery display. The
  // smoothed reading (checkLowBattery): an ADC read blocks the loop for 10 ms.
  uint16_t mv = _batt_mv ? _batt_mv : getBattMilliVolts();
  int pct = battery::percent(mv, _prefs ? _prefs->low_batt_mv : 0);
  const char* icon = pct > 80 ? LV_SYMBOL_BATTERY_FULL : pct > 55 ? LV_SYMBOL_BATTERY_3
                   : pct > 30 ? LV_SYMBOL_BATTERY_2 : pct > 10 ? LV_SYMBOL_BATTERY_1 : LV_SYMBOL_BATTERY_EMPTY;
  char batt[12];
  switch (battery::mode(_prefs ? _prefs->batt_display_mode : 0)) {
    case battery::PERCENT: snprintf(batt, sizeof(batt), "%d%%", pct); break;
    case battery::VOLTAGE: snprintf(batt, sizeof(batt), "%u.%02uV", mv / 1000, (mv % 1000) / 10); break;
    default:
      snprintf(batt, sizeof(batt), "%s", icon);
  }
  if (!mv) {   // not read (yet): unknown, not empty
    icon = "--";
    snprintf(batt, sizeof(batt), "%s", icon);
  }
  setText(_status_batt, batt);
  const bool chg = _board->isExternalPowered();
  if (_hdr_clock) {   // the title bar's: the time over the battery, green on the charger
    snprintf(s_hdr_batt_full, sizeof(s_hdr_batt_full), "%s", batt);
    snprintf(s_hdr_batt_icon, sizeof(s_hdr_batt_icon), "%s", icon);
    const char* hb = s_hdr_batt_short ? s_hdr_batt_icon : s_hdr_batt_full;
    // the pill's width changes with these: fitHeader() before the next frame
    if (!labelShows(_hdr_time, lv_label_get_text(_status_time)) || !labelShows(_hdr_batt, hb)) s_hdr_fit = true;
    setText(_hdr_time, lv_label_get_text(_status_time));
    setText(_hdr_batt, hb);
    setTextColor(_hdr_batt, chg ? theme::OK : theme::TEXT_MUTED);
  }
  lv_obj_t* left_of = _status_batt;   // the icons pack up to this
  if (chg && (!_board->hasChargerState() || _board->isChargerActive())) {   // the bolt goes once it's full
    lv_obj_set_hidden(_status_chg, false);
    placeLeftOf(_status_chg, _status_batt, -2);
    left_of = _status_chg;
  } else lv_obj_set_hidden(_status_chg, true);

  // Status icons, as the original's status bar (ui-new): the signal, Bluetooth (accent
  // when the app is connected), WiFi (when switched on, accent connected), GPS (green with a fix), the alarm, mute, then
  // the modes that keep running in the background -- auto-advert, trail, live
  // share, repeater, arrival alert -- in the accent colour. Right to left in
  // that order, next to the battery.
  struct Icon { const char* sym; uint32_t col; };
  Icon icons[13];
  int n = 0;
  // Signal (#60) first, next to the battery whatever else is up: bars for
  // how well repeaters were heard, faded once the last was 10-30 min ago,
  // empty after that and before the first since boot (always there, so its
  // place doesn't come and go). The colour only tells fresh (TEXT_MUTED)
  // from old (anything else) here.
  static const char* const SIG_SYM[5] = { "#s0", "#s1", "#s2", "#s3", "#s4" };   // bars drawn, not a glyph
  const SignalMeter::Reading sr = _core->signalNow();
  if (_prefs && _prefs->signal_show)
    icons[n++] = { SIG_SYM[sr.level], sr.age == SignalMeter::FRESH ? theme::TEXT_MUTED : theme::SURFACE_2 };
  static const char SOS_SYM[] = "SOS", TEST_SYM[] = "TEST";   // text, not in the icon font
  const bool trial = _core->sos.trial(), sos = !_core->sos.idle() && !trial;   // red is for a real one
  const uint32_t sos_col = _core->sos.acked() ? theme::OK : trial ? theme::ACCENT : theme::FAIL;   // green: someone has answered
  if (sos) icons[n++] = { SOS_SYM, sos_col };
  else if (trial) icons[n++] = { TEST_SYM, sos_col };
  if (_hdr_time) {   // a screen with a title bar has no status bar: its clock takes the colour
    setBgColor(lv_obj_get_parent(_hdr_time), sos || trial ? sos_col : theme::SURFACE);
    setTextColor(_hdr_time, sos || (trial && _core->sos.acked()) ? 0xFFFFFF : trial ? theme::ON_ACCENT : theme::TEXT);
  }
  if (isBluetoothEnabled()) icons[n++] = { LV_SYMBOL_BLUETOOTH, hasConnection() ? theme::ACCENT : theme::TEXT_MUTED };
  if (!kidModeActive() && lvport::wifiAllowed())   // WiFi switched on: accent while connected (map tiles, update)
    icons[n++] = { LV_SYMBOL_WIFI, lvport::netRadio() == lvport::NET_UP ? theme::ACCENT : theme::TEXT_MUTED };
  int32_t lat, lon;
  if (_core->gpsEnabled()) {   // switched off, the module still reports its last fix as valid
    bool fix = _core->course.currentLocation(lat, lon);
    icons[n++] = { LV_SYMBOL_GPS, fix ? theme::OK : theme::TEXT_MUTED };
  }
  if (_core->clock.armed()) icons[n++] = { LV_SYMBOL_BELL, theme::TEXT_MUTED };
#ifdef PIN_BUZZER
  if (_buzzer.isQuiet()) icons[n++] = { UI_SYMBOL_MUTE, theme::TEXT_MUTED };
#endif
  if (_prefs && _prefs->advert_auto_interval_sec > 0) icons[n++] = { UI_SYMBOL_HORN, theme::ACCENT };
  if (!kidModeActive() && _core->trail.isActive()) icons[n++] = { UI_SYMBOL_ROUTE, theme::ACCENT };
  if (!kidModeActive() && _prefs && _prefs->loc_share_enabled) icons[n++] = { UI_SYMBOL_PIN, theme::ACCENT };
  if (the_mesh.repeating()) icons[n++] = { LV_SYMBOL_LOOP, theme::ACCENT };
  if (!kidModeActive() && _prefs && _prefs->locator_enabled && _prefs->locator_has_target) icons[n++] = { UI_SYMBOL_FLAG, theme::ACCENT };
  char sig[sizeof(_status_sig)];
  int o = 0;
  for (int i = 0; i < n && o < (int)sizeof(sig) - 12; i++) o += snprintf(sig + o, sizeof(sig) - o, "%s%lx", icons[i].sym, (unsigned long)icons[i].col);
  sig[o] = '\0';
  if (strcmp(sig, _status_sig) != 0) {   // rebuilt only when something changed
    strcpy(_status_sig, sig);
    lv_obj_clean(_status_icons);
    for (int i = n - 1; i >= 0; i--) {   // the icon font gives each the same size and cell
      if (!strncmp(icons[i].sym, "#s", 2)) { signalBars(_status_icons, icons[i].sym[2] - '0', icons[i].col != theme::TEXT_MUTED); continue; }
      label(_status_icons, icons[i].sym, icons[i].sym == SOS_SYM || icons[i].sym == TEST_SYM ? THEME_FONT_BODY : THEME_FONT_ICONS, icons[i].col);
    }
  }
  placeLeftOf(_status_icons, left_of, -5);
}

// The status bar is up over a screen without a title bar (Home, the map, a
// conversation typing), and over the quick panel and the lock whatever the
// screen; a title bar carries the time and battery itself.
void UITask::statusBarSync() {
  if (!s_status_bar) return;
  const bool titled = _header && !lv_obj_is_hidden(_header);
  const bool hide = titled && !s_sb_panel && !s_sb_lock;
  if (hide != lv_obj_is_hidden(s_status_bar)) lv_obj_set_hidden(s_status_bar, hide);
}

void UITask::setGps(bool on) {
  if (!_core->setGpsEnabled(on, false)) { showToast(TR("No GPS on this device")); return; }
  prefsSave();   // written on leaving the screen, as the other switches
  refreshStatusBar();
}

void UITask::botSetGPS(bool on) { if (_core->setGpsEnabled(on)) refreshStatusBar(); }

// The bot's !buzz [seconds]: a find-me beep, through mute (a find-me that
// respects mute defeats itself).
void UITask::botBuzz(int seconds) {
#ifdef PIN_BUZZER
  static char buf[soundctl::BUZZ_BUF];   // read as it plays
  soundctl::botBuzz(_buzzer, buf, sizeof(buf), seconds);
#else
  (void)seconds;
#endif
}

bool UITask::ensureGps(GpsAsk what) {
  int32_t lat, lon;
  if (gpsAsked(what)) return false;   // off, its last fix still reads valid
  if (_core->course.currentLocation(lat, lon)) return true;
  showToast(TR("Waiting for a GPS fix"));
  return false;
}

// One persistent timer, paused between toasts: hides the toast when it fires.
static void toastHidden(lv_anim_t* a) { lv_obj_set_hidden((lv_obj_t*)a->var, true); }
static void toastTimerCb(lv_timer_t* t) {   // back up under the status bar
  lv_obj_t* o = (lv_obj_t*)lv_timer_get_user_data(t);
  anim::run(o, anim::setTy, 0, -(lv_obj_get_y(o) + lv_obj_get_height(o)), anim::OUT_MS, toastHidden);
  lv_timer_pause(t);
}

// A deliberate restart (the card formatted, the USB drive given back): a full
// screen saying so -- drawn at once, the loop stops here -- unsaved settings
// written, then the restart. Without it the screen just froze.
static void restartScreen(const char* why) {
  lv_obj_t* o = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(o);
  lv_obj_set_size(o, LV_PCT(100), LV_PCT(100));
  lv_obj_set_style_bg_color(o, lv_color_hex(theme::BG), 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_flex_flow(o, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(o, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(o, 8, 0);
  label(o, LV_SYMBOL_REFRESH, THEME_FONT_LARGE, theme::ACCENT);
  label(o, TR("Restarting..."), THEME_FONT_LARGE, theme::TEXT);
  lv_obj_t* w = label(o, why, THEME_FONT_SMALL, theme::TEXT_MUTED);
  lv_obj_set_style_text_align(w, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_invalidate(o);
  lv_refr_now(NULL);
  prefsSaveSoon(0);
  prefsFlush();
  s_ui->keepTrail();
  delay(1200);   // long enough to read
  lvport::restart();
  lv_obj_delete(o);   // the sim carries on
}

// The screen as it is, toasts and popups included, re-rendered band by
// band (UITask.h) into a buffer the flush callback fills (lvport::shotCopy).
// Each band is its own refresh of just that area, every layer in it; a
// thin buffer, so a long-running device with fragmented PSRAM still gets
// its screenshot (a whole frame needed one 150 KB block).
bool UITask::captureBands(int& w, int& h, bool bottom_up, ShotBand band, void* ctx) {
  lv_display_t* d = lv_display_get_default();
  w = lv_display_get_horizontal_resolution(d);
  h = lv_display_get_vertical_resolution(d);
  int rows = 40;   // 320 x 40 x 2 = 25 KB
  uint16_t* px = nullptr;
  for (; rows >= 5; rows /= 2) {   // thinner if even that much isn't there
#ifdef ESP32
    px = (uint16_t*)heap_caps_malloc((size_t)w * rows * 2, MALLOC_CAP_SPIRAM);
#else
    px = (uint16_t*)malloc((size_t)w * rows * 2);
#endif
    if (px) break;
  }
  if (!px) return false;
  const int nb = (h + rows - 1) / rows;
  for (int k = 0; k < nb; k++) {
    const int b = bottom_up ? nb - 1 - k : k;
    const int y0 = b * rows, n = y0 + rows > h ? h - y0 : rows;
    lv_area_t a = { 0, y0, w - 1, y0 + n - 1 };
    lvport::s_shot = px;
    lvport::s_shot_y0 = y0;
    lvport::s_shot_h = n;
    lv_obj_invalidate_area(lv_screen_active(), &a);   // every layer is drawn there
    lv_refr_now(d);
    lvport::s_shot = nullptr;
    band(ctx, y0, n, px);
  }
  free(px);
  lvport::s_drawn = false;   // what's on the panel is in this screenshot
  return true;
}

bool UITask::shotWorthIt() const { return lvport::shotWorthIt(); }

// The first time, the whole screen drawn into it once (captureBands: the
// flushes fill it); after that every flush keeps it up.
const uint16_t* UITask::shotMirror(int& w, int& h) {
  lv_display_t* d = lv_display_get_default();
  w = lv_display_get_horizontal_resolution(d);
  h = lv_display_get_vertical_resolution(d);
  if (!lvport::s_mirror) {
    lvport::s_mirror = lvport::shotBuf();
    if (!lvport::s_mirror) return nullptr;
    int bw, bh;
    if (!captureBands(bw, bh, false, [](void*, int, int, const uint16_t*) {}, nullptr)) {
      lvport::shotBufsFree();
      return nullptr;
    }
  }
  lvport::s_mirror_ms = millis();
  lvport::s_drawn = false;   // what's on the panel is in this screenshot
  return lvport::s_mirror;
}

uint16_t* UITask::shotSent(bool& fresh) {
  fresh = !lvport::s_sent;
  if (fresh) lvport::s_sent = lvport::shotBuf();
  return lvport::s_sent;
}

// The screen, written to the card as a 24-bit BMP: /sdcard/screenshots/scr_NNNN.bmp.
void UITask::takeScreenshot() {
  if (!lvport::mountStorage()) { showToast(TR("No SD card")); return; }
  mkdir(SD_ROOT, 0777);   // the sim's MEMFS may not have it yet (the card: fails, harmless)
  mkdir(SD_ROOT "/screenshots", 0777);
  // One past the highest number: a deleted one's isn't reused, so the newest
  // stays first in the Gallery (one pass over the folder, not a stat a file).
  int n = 0;
  if (DIR* d = opendir(SD_ROOT "/screenshots")) {
    while (struct dirent* de = readdir(d)) {
      int k;
      if (sscanf(de->d_name, "scr_%4d", &k) == 1 && k > n) n = k;
    }
    closedir(d);
  }
  if (++n > 9999) { showToast(TR("Screenshots folder full")); return; }
  char path[48];
  snprintf(path, sizeof(path), SD_ROOT "/screenshots/scr_%04d.bmp", n);
  FILE* f = fopen(path, "wb");
  if (!f) { showToast(TR("Couldn't save the screenshot")); return; }

  // Bottom-up BGR rows, as a BMP keeps them: the bands come bottom first.
  struct Out { FILE* f; bool ok; int w; };
  Out out = { f, true, 0 };
  int W = lv_display_get_horizontal_resolution(NULL), H = lv_display_get_vertical_resolution(NULL);
  const uint32_t row = (uint32_t)W * 3, size = 54 + row * H;   // W*3 is a multiple of 4 at 320
  uint8_t hdr[54] = {'B', 'M'};
  auto put32 = [&](int at, uint32_t v) { for (int i = 0; i < 4; i++) hdr[at + i] = (uint8_t)(v >> (8 * i)); };
  put32(2, size); put32(10, 54); put32(14, 40); put32(18, W); put32(22, H);
  hdr[26] = 1; hdr[28] = 24; put32(34, row * H);
  out.ok = fwrite(hdr, 1, 54, f) == 54;
  out.w = W;
  const bool have = captureBands(W, H, true, [](void* ctx, int y0, int rows, const uint16_t* px) {
    (void)y0;
    Out& o = *(Out*)ctx;
    static PSRAM_BSS uint8_t line[320 * 3];   // not on the loop task's stack
    for (int y = rows - 1; o.ok && y >= 0; y--) {   // bottom-up, BGR
      const uint16_t* s = px + y * o.w;
      for (int32_t x = 0; x < o.w && x < 320; x++) {
        uint16_t c = s[x];
        uint8_t r = (c >> 11) & 0x1F, g = (c >> 5) & 0x3F, b = c & 0x1F;
        line[x * 3 + 0] = (uint8_t)((b << 3) | (b >> 2));
        line[x * 3 + 1] = (uint8_t)((g << 2) | (g >> 4));
        line[x * 3 + 2] = (uint8_t)((r << 3) | (r >> 2));
      }
      o.ok = fwrite(line, 1, (size_t)o.w * 3, o.f) == (size_t)o.w * 3;
    }
  }, &out);
  bool ok = (fclose(f) == 0) && out.ok && have;
  if (!ok) { remove(path); showToast(have ? TR("Couldn't save the screenshot") : TR("Out of memory")); return; }

  // A white frame flashing round the edges, then where it went. Four thin
  // strips, not a full-screen layer: each frame of the fade redraws only
  // them (a whole 320x240 frame per step tore and stuttered on the panel).
  const int32_t T = 6;
  const int32_t strip[4][4] = { { 0, 0, W, T }, { 0, H - T, W, T }, { 0, T, T, H - 2 * T }, { W - T, T, T, H - 2 * T } };
  for (const auto& r : strip) {
    lv_obj_t* edge = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(edge);
    lv_obj_set_pos(edge, r[0], r[1]);
    lv_obj_set_size(edge, r[2], r[3]);
    lv_obj_set_style_bg_color(edge, lv_color_white(), 0);
    lv_obj_set_clickable(edge, false);
    anim::run(edge, anim::setBgOpa, LV_OPA_COVER, LV_OPA_TRANSP, 400, anim::coverDone);
  }
  char msg[40];
  textfit::fmt(msg, sizeof(msg), TR("Saved scr_%04d.bmp"), n);
  showToast(msg);
}

void UITask::showToast(const char* text, uint32_t ms) {
  if (!_toast) return;
  _toast_seq++;
  lv_label_set_text(lv_obj_get_child(_toast, 0), text);
  bool shown = !lv_obj_is_hidden(_toast);
  lv_anim_delete(_toast, NULL);   // on its way out
  lv_obj_set_hidden(_toast, false);
  // Under the message banner while that's up, else right under the top bar.
  int32_t y = belowTopBar() + 4;
  if (s_banner && !lv_obj_is_hidden(s_banner)) y = lv_obj_get_y(s_banner) + lv_obj_get_height(s_banner) + 4;
  lv_obj_align(_toast, LV_ALIGN_TOP_MID, 0, y);
  layoutNow(_toast);
  if (!shown) anim::run(_toast, anim::setTy, -(y + lv_obj_get_height(_toast)), 0, anim::POP_MS);   // a replaced text just changes
  else lv_obj_set_style_translate_y(_toast, 0, 0);
  if (!_toast_timer) _toast_timer = lv_timer_create(toastTimerCb, ms, _toast);
  lv_timer_set_period(_toast_timer, ms);
  lv_timer_reset(_toast_timer);
  lv_timer_resume(_toast_timer);
}

// ── Screens ───────────────────────────────────────────────────────────────────

static void onBack(lv_event_t* e) { (void)e; s_ui->back(); }

static uint32_t s_wifi_test_ms = 0;   // Settings > WiFi checking a just-saved network (WifiScreen.h)

namespace home { static void leave(); }   // HomeScreen.h

static int s_th_rows_n = 0;   // conversation bubbles built (refreshThread)
static lv_obj_t* s_th_bar = nullptr;   // the conversation's own scrollbar (ThreadView.h)

// A screen builds in pieces over several loop passes: what shows first at
// once, the rest as time allows. A widget costs ~1 ms on the L2 (they live in
// PSRAM), so 48 nodes, a few hundred contacts or a long settings page built
// in one go held the screen for up to a second. The pieces queue in order:
// fill(fn, from, to) makes fn(from) .. fn(to - 1), each from the data as it
// is then; then(fn, arg) makes its piece at once unless others still wait,
// keeping its place after them. A new screen drops what is left.
struct FillJob { void (UITask::*fn)(int); int next, end; };
static const int FILL_JOBS = 12;
static FillJob s_fill[FILL_JOBS];
static int s_fill_n = 0;
static const uint32_t FILL_BUDGET_US = 25000;   // pieces made per loop pass: about a frame's worth

void UITask::fill(void (UITask::*fn)(int), int from, int to) {
  if (from >= to) return;
  if (s_fill_n == FILL_JOBS) { while (from < to) (this->*fn)(from++); return; }   // no room: now
  s_fill[s_fill_n++] = { fn, from, to };
}

void UITask::then(void (UITask::*fn)(int), int arg) {
  if (s_fill_n) fill(fn, arg, arg + 1);
  else (this->*fn)(arg);
}

// Rows 0 .. n-1 of a list: the first `first` at once, the rest queued.
void UITask::fillStart(int n, int first, void (UITask::*row)(int)) {
  int now = first < n ? first : n;
  for (int i = 0; i < now; i++) (this->*row)(i);
  fill(row, now, n);
}

void UITask::fillStep() {
  FillJob& j = s_fill[0];
  (this->*j.fn)(j.next++);   // may queue more, behind
  if (!s_fill_n) return;     // the piece built a new screen: the queue went with the old one
  if (j.next >= j.end) memmove(s_fill, s_fill + 1, --s_fill_n * sizeof(FillJob));
}

void UITask::fillTick() {
  // Not while the screen moves in: its frames came a budget apart (Nodes,
  // 57 rows: 33 ms a frame, up to 65). What it shows first is built already.
  if (!s_fill_n || (_body && lv_anim_get(_body, NULL))) return;
  uint32_t t0 = micros();
  while (s_fill_n) {
    fillStep();
    if (micros() - t0 >= FILL_BUDGET_US) break;
  }
}

// Everything still queued, now: before scrolling to where the screen was.
void UITask::fillFlush() { while (s_fill_n) fillStep(); }

int UITask::fillPending() const {
  int n = 0;
  for (int k = 0; k < s_fill_n; k++) n += s_fill[k].end - s_fill[k].next;
  return n;
}

#include "NodeViz.h"   // the node detail's rose and path (newScreen() drops its card)
static void mapObjsForget();   // RouteMap.h: the map's own objects, gone with its screen
namespace gallery { static void detach(); }   // GalleryScreen.h: detach departing grid / full view before deleteLater(prev)
static void wifiTestClear();   // WifiScreen.h: scrub pending WiFi test credentials on screen change
static void mapAreasForget();  // MapAreas.h: area-selection objects, gone with its screen

// A fresh screen below the status bar, loaded in place of the current one;
// returns its content area (flex column). The old screen is deleted
// asynchronously -- this usually runs from a click on one of its own widgets.
namespace keynav { static bool s_back = false; }   // the next screen looked at: the keys stand where they stood on it (look(), KeyNav.h)

// The screen built again for what changed on it: scrolled to where it was, the
// keys on the same row.
void UITask::rebuildInPlace(void (UITask::*build)()) {
  const int32_t y = _body ? lv_obj_get_scroll_y(_body) : 0;
  (this->*build)();
  fillFlush();
  if (_body) { layoutNow(_body); lv_obj_scroll_to_y(_body, y, LV_ANIM_OFF); }
  keynav::s_back = true;
}

lv_obj_t* UITask::newScreen(const char* title, bool with_back) {
  quickPanelClose(false);
  s_fill_n = 0;   // what was still to be built goes with the screen
  _home_clock = _home_date = _home_unread = nullptr;
  _thread_list = _compose_ta = _keyboard = nullptr;
  s_th_rows_n = 0;   // the bubbles went with the screen
  s_th_bar = nullptr;
  if (_shown_screen == SCR_SETTINGS && _body) s_settings_y = lv_obj_get_scroll_y(_body);
  pickerClose();
  options::clear();
  _header = _body = s_hdr_grip = nullptr;
  _nearby_list = _nearby_status = nullptr;
  _node_info = _node_ping = _node_delete_lbl = nullptr;
  nodeviz::s_card = nullptr;
  _scan_overlay = _scan_list = _scan_status = nullptr;   // the popup went with the old screen
  _map_area = _map_marks = _map_me = _map_zoom_lbl = _map_hint = _map_dl_pill = _map_center_btn = nullptr;
  mapObjsForget();
  gallery::detach();
  mapAreasForget();
#if FEAT_KID_MODE
  if (_screen != SCR_MAP) _map_live_defer = false;
#endif
  _dl_overlay = _dl_info = _dl_sub = _dl_start_lbl = _dl_job_row = _dl_job_lbl = nullptr;
  _nav_bar = _nav_title = _nav_info = _nav_clear = nullptr;
  _nav_overlay = _nav_ta = _nav_kb = _nav_del_lbl = _nav_rec = _nav_avg_pill = nullptr;
  _nav_trail_lbl = _nav_trail_btn = _nav_reset_lbl = _nav_share_lbl = _nav_share_btn = _nav_tb_btn = nullptr;
  scrubMem(_pin_new, sizeof(_pin_new));
  if (!locked()) scrubMem(_pin_entry, sizeof(_pin_entry));
  _wifi_ssid = _wifi_pass = _wifi_kb = _wifi_list = _wifi_status = nullptr;
  const bool had_wifi_ui = _wifi_scanning || s_wifi_test_ms;
  if (s_wifi_test_ms) wifiTestClear();
  _wifi_scanning = false;
  s_wifi_test_ms = 0;
  if (had_wifi_ui && wifiCanStop()) lvport::netEnd();   // left mid-scan / check: the radio goes off
  _ota_status = _ota_bar = _ota_btn = _ota_btn_lbl = nullptr;
  for (lv_obj_t*& t : _map_tiles) t = nullptr;
  lv_obj_t* prev = _scr;
  if (prev) popupsForget(prev);
  const bool same = _screen == _shown_screen && strncmp(title ? title : "", _shown_title, sizeof(_shown_title) - 1) == 0;
  s_kept_tabs = same && prev && s_page_tabs && lv_obj_get_screen(s_page_tabs) == prev ? s_page_tabs : nullptr;   // pageTabs()
  _first_frame = true;
  lv_obj_t* scr = lv_obj_create(NULL);
  s_fit_screen = scr;   // rowsFit()
  s_fit_pending = true;
  styleBatchBegin(scr);   // style refreshes once for all, at the first layout (Widgets.h)
  styleOpaque(scr, theme::BG);
  lv_obj_set_scrollable(scr, false);

  // The title bar, at the very top in place of the status bar: back, the
  // title, the screen's actions (headerButton(), after the title in a row),
  // and at the right end the time and battery. A drag down on it brings the
  // quick panel, as on the status bar.
  int top = theme::STATUS_H;
  _hdr_clock = _hdr_time = _hdr_batt = _hdr_title = nullptr;
  if (title) {
    lv_obj_t* hdr = lv_obj_create(scr);
    styleSurface(hdr, theme::BG);
    lv_obj_set_scrollable(hdr, false);
    lv_obj_set_size(hdr, LV_PCT(100), theme::appbarH());
    lv_obj_set_pos(hdr, 0, 0);
    lv_obj_set_flex_flow(hdr, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(hdr, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_left(hdr, with_back && !keysUi() ? 4 : theme::PAD, 0);
    lv_obj_set_style_pad_column(hdr, theme::GAP, 0);
    lv_obj_set_clickable(hdr, true);
    lv_obj_set_press_lock(hdr, true);
    lv_obj_set_gesture_bubble(hdr, false);
    lv_obj_add_event_cb(hdr, onStatusBarTouch, LV_EVENT_ALL, (void*)1);   // a drag only: a tap on the title is nothing
    _header = hdr;
    if (with_back && !keysUi()) {   // else the Return key is
      lv_obj_t* b = lv_button_create(hdr);
      lv_obj_set_size(b, 40, theme::barBtnH());
      lv_obj_set_style_bg_color(b, lv_color_hex(theme::SURFACE), 0);
      lv_obj_set_style_shadow_width(b, 0, 0);
      lv_obj_add_event_cb(b, onBack, LV_EVENT_CLICKED, NULL);
      lv_obj_center(label(b, LV_SYMBOL_LEFT, THEME_FONT_BODY, theme::TEXT));
    }
    lv_obj_t* t = label(hdr, title, THEME_FONT_TITLE, theme::TEXT);
    lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_width(t, 1);
    lv_obj_set_height(t, lv_font_get_line_height(THEME_FONT_TITLE));   // one line: cut with "...", never wrapped
    lv_obj_set_flex_grow(t, 1);   // what the actions leave
    _hdr_title = t;
    s_hdr_fit = true;
    // The time and battery on a pill as the bar's buttons are, out of the
    // row: the row stops short of it (the bar's right padding, refreshStatusBar()).
    lv_obj_t* c = lv_obj_create(hdr);
    lv_obj_remove_style_all(c);
    lv_obj_set_ignore_layout(c, true);
    lv_obj_set_clickable(c, true);
    lv_obj_set_press_lock(c, true);
    lv_obj_set_gesture_bubble(c, false);
    lv_obj_add_event_cb(c, onStatusBarTouch, LV_EVENT_ALL, NULL);   // a tap opens the panel, as the status bar's
    lv_obj_set_size(c, LV_SIZE_CONTENT, LV_PCT(100));
    lv_obj_set_style_pad_left(c, theme::GAP, 0);
    lv_obj_set_style_pad_right(c, 4, 0);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_align(c, LV_ALIGN_RIGHT_MID, 0, 0);
    _hdr_clock = c;
    lv_obj_t* p = lv_obj_create(c);
    lv_obj_remove_style_all(p);
    lv_obj_set_clickable(p, false);
    lv_obj_set_size(p, LV_SIZE_CONTENT, theme::barBtnH());
    lv_obj_set_flex_flow(p, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(p, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(p, 6, 0);
    lv_obj_set_style_bg_color(p, lv_color_hex(theme::SURFACE), 0);
    lv_obj_set_style_bg_opa(p, keysUi() ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
    lv_obj_set_style_radius(p, theme::RADIUS, 0);
    lv_obj_set_style_pad_hor(p, 8, 0);
    if (keysUi()) {   // what's pulled down from here (Options.h)
      s_hdr_grip = lv_obj_create(hdr);
      lv_obj_remove_style_all(s_hdr_grip);
      lv_obj_set_ignore_layout(s_hdr_grip, true);
      lv_obj_set_clickable(s_hdr_grip, false);
      lv_obj_set_size(s_hdr_grip, 36, 3);
      lv_obj_set_pos(s_hdr_grip, (lv_display_get_horizontal_resolution(NULL) - 36) / 2 - theme::PAD, 1);   // the screen's middle, not of what the clock leaves
      lv_obj_set_style_radius(s_hdr_grip, LV_RADIUS_CIRCLE, 0);
      lv_obj_set_style_bg_color(s_hdr_grip, lv_color_hex(theme::LIT), 0);
      lv_obj_set_style_bg_opa(s_hdr_grip, LV_OPA_COVER, 0);
      lv_obj_set_hidden(s_hdr_grip, true);
    }
    _hdr_time = label(p, "", THEME_FONT_BODY, keysUi() ? theme::TEXT_MUTED : theme::TEXT);
    _hdr_batt = label(p, "", THEME_FONT_ICONS, theme::TEXT_MUTED);
    top = theme::appbarH();
  }

  lv_obj_t* body = lv_obj_create(scr);
  styleSurface(body, theme::BG);
  lv_obj_set_size(body, lv_display_get_horizontal_resolution(NULL), lv_display_get_vertical_resolution(NULL) - top - (title ? theme::hintsH() : 0));
  lv_obj_set_pos(body, 0, top);
  lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_all(body, theme::PAD, 0);
  lv_obj_set_style_pad_row(body, theme::GAP, 0);
  _body = body;
  // The new screen emerges from the middle (Anim.h); a screen rebuilt in
  // place (same screen, same title) swaps without motion.
  bool backward = _nav_back || screenDepth(_screen) < screenDepth(_shown_screen);
  if (screenDepth(_screen) <= 1) _direct = SCR_HOME;
  else if (!same && !_nav_back && jumped(_shown_screen, _screen)) _direct = _screen;
  _nav_back = false;
  if (!same) options::close();
  if (!same) prefsSaveSoon(anim::FADE_MS + 60);   // left the screen they were changed on
  if (_shown_screen == SCR_HOME && _screen != SCR_HOME) home::leave();   // arranging the apps ends, saved
  _shown_screen = _screen;
  textfit::copy(_shown_title, sizeof(_shown_title), title ? title : "");
  _scr = scr;
  if (!same) crashlog::note("scr %d %.14s", (int)_screen, title ? title : "");
  lv_screen_load(scr);
  if (prev) lvport::deleteLater(prev);   // this usually runs from one of its own widgets
  if (prev && !same && !_asleep) anim::screenIn(body, backward);
  statusBarSync();
  refreshStatusBar();   // the title bar's time and battery
#if FEAT_KID_MODE
  if (kidModeActive() && !kidScreenAllowed(_screen)) {
    lv_obj_set_hidden(body, true);
    lv_obj_set_clickable(body, false);
    if (_header) lv_obj_set_hidden(_header, true);
    lv_async_call([](void*) {
      if (s_ui && s_ui->kidModeActive() && !UITask::kidScreenAllowed(s_ui->_screen)) s_ui->showHome();
    }, nullptr);
  }
#endif
  return body;
}

// Just before a new screen's first frame: what the keys stand on is lit in it
// already (it came a frame or three later, and the note it unfolds moved the
// page).
void UITask::firstFrame() {
  if (!_first_frame || _asleep || !_scr || _scr != lv_screen_active()) return;
  _first_frame = false;
  keysFirstLook();
}

// A conversation or a settings page opened not from its list, but from Home (a
// favourite, the news), a banner or the quick panel: Back leads Home, not
// through a list nobody opened.
bool UITask::jumped(Screen from, Screen to) {
  auto settings = [](Screen s) { return s == SCR_SETTINGS || s == SCR_SETTINGS_NAV || s == SCR_WIFI || s == SCR_RADIO || screenDepth(s) == 3; };
  if (to == SCR_THREAD) return from != SCR_CHATS && from != SCR_CONTACTS && from != SCR_NODE && from != SCR_THREAD;
  return (to == SCR_WIFI || to == SCR_SETTINGS_NAV) && !settings(from);
}

// How deep a screen sits below Home, for the slide direction.
int UITask::screenDepth(Screen s) {
  switch (s) {
    case SCR_HOME: return 0;
    case SCR_CHATS: case SCR_NEARBY: case SCR_MAP: case SCR_SETTINGS:
    case SCR_COMPASS: case SCR_GALLERY: case SCR_CLOCK: case SCR_BOT: case SCR_SOS: case SCR_REPEATER: case SCR_ADMIN_PICK:
    case SCR_DIAG: case SCR_GPS: case SCR_RECEIVER: return 1;
    case SCR_THREAD: case SCR_CONTACTS: case SCR_CHANNEL_EDIT: case SCR_NODE:
    case SCR_FM: case SCR_SPECTRUM: case SCR_SONDE: case SCR_SCAN: case SCR_AIR: case SCR_USB_RX: case SCR_WIDE:
    case SCR_SETTINGS_NAV: case SCR_ADMIN: return 2;
    default: return 3;   // pages under a settings page
  }
}

void UITask::back() {
  if (quickPanelOpen()) { quickPanelClose(true); return; }
  if (s_pick_overlay) { pickerClose(); return; }
  if (options::isOpen()) { options::close(); return; }
  _nav_back = true;   // the screen shown from here slides back
  switch (_screen) {
    case SCR_THREAD:
      if (_nav_overlay) navClosePopup();
#if FEAT_KID_MODE
      else if (kidModeActive() || _direct == SCR_THREAD) showHome();
#else
      else if (_direct == SCR_THREAD) showHome();
#endif
      else showChats();
      break;
    case SCR_CONTACTS:
      if (_nav_overlay) navClosePopup();
      else if (nameFindOn()) nameFind();   // the whole list again
      else showChats();
      break;
    case SCR_CHANNEL_EDIT: showChats(); break;
    case SCR_BOT:      if (_nav_overlay) navClosePopup(); else showHome(); break;
    case SCR_SOS:      if (_nav_overlay) navClosePopup(); else showHome(); break;
    case SCR_DIAG:     if (_nav_overlay) navClosePopup(); else showHome(); break;
    case SCR_ADMIN_PICK: showHome(); break;
    case SCR_ROUTE:      // back to the node; a trace or discovery in flight is dropped
      _core->route.cancelTrace();
      _core->route.stopDiscover();
      _screen = SCR_NODE;
      buildNode();
      break;
    case SCR_ROUTE_PICK: _screen = SCR_ROUTE; buildRoute(); break;
    case SCR_OTA:      otaLeave(); break;
    case SCR_COMPASS: case SCR_RECEIVER: showHome(); break;
#if HAS_SDR
    case SCR_FM: case SCR_SPECTRUM: case SCR_SONDE: case SCR_SCAN: case SCR_USB_RX: showReceiver(); break;
#endif
#if HAS_AIR
    case SCR_AIR:
#if HAS_SDR
      if (hasSdr()) { showReceiver(); break; }
#endif
      showHome();
      break;
#endif
#if HAS_WIDE_RX
    case SCR_WIDE:
#if HAS_SDR
      if (hasSdr()) { showReceiver(); break; }
#endif
      showHome();
      break;
#endif
    case SCR_COMPASS_CAL: showCompass(); break;
    case SCR_GALLERY:  galleryBack(); break;
    case SCR_BATT:     showSchemaSettings(PG_POWER); break;
    case SCR_GPS:      if (_gps_from_settings) showSettings(); else showHome(); break;
    case SCR_ADMIN:    if (_nav_overlay) navClosePopup(); else adminLeave(); break;
    case SCR_SETTINGS: if (_nav_overlay) navClosePopup(); else showHome(); break;
    case SCR_SETTINGS_NAV:   // the map's options go back to the map
      if (_nav_overlay) { navClosePopup(); break; }
      if (_settings_page == settings::PG_NAV && s_opts_from_map) {
        // The map as it was left -- its mode and view, Map tools over it,
        // scrolled where it was.
        const bool tools = s_nav_section >= 0;
        showMap(false);
        if (tools) navToolsPopup(true);
      } else if (_settings_page == settings::PG_RADIO) {
        showRadio();
      } else if (_direct == SCR_SETTINGS_NAV) {
        showHome();
      } else {
        showSettings();
      }
      break;
    case SCR_QUICK:    // back to the conversation, or Messages & contacts' bottom, where the row is
      if (_nav_overlay) { navClosePopup(); break; }
      if (_quick_from_thread) { reopenThread(); break; }
      showSchemaSettings(settings::PG_MESSAGES);
      if (_body) { layoutNow(_body); lv_obj_scroll_by(_body, 0, -lv_obj_get_scroll_bottom(_body), LV_ANIM_OFF); }
      break;
    case SCR_MELODY:   // back to the Sound page's bottom, where the melodies are
      melodySave();
      stopMelody();
      showSchemaSettings(settings::PG_SOUND);
      if (_body) { layoutNow(_body); lv_obj_scroll_by(_body, 0, -lv_obj_get_scroll_bottom(_body), LV_ANIM_OFF); }
      break;
    case SCR_CLOCK:    showHome(); break;
    case SCR_RADIO:
      if (radioPopupOpen()) radioCloseFreq();
      else if (_nav_overlay) navClosePopup();
      else showSettings();
      break;
    case SCR_REPEATER:
      if (radioPopupOpen()) radioCloseFreq();
      else if (_nav_overlay) navClosePopup();
      else showHome();
      break;
    case SCR_SCOPES:   // back to the Radio screen's bottom, where Scopes is
      if (_nav_overlay) { navClosePopup(); break; }
      showRadio();
      if (_body) { layoutNow(_body); lv_obj_scroll_by(_body, 0, -lv_obj_get_scroll_bottom(_body), LV_ANIM_OFF); }
      break;
    case SCR_CHATS:    if (_nav_overlay) navClosePopup(); else showHome(); break;
    case SCR_NEARBY:
      if (_nav_overlay) navClosePopup();   // the advert popup
      else if (_scan_overlay) closeScanPopup();
      else if (nameFindOn()) nameFind();   // the whole list again
      else showHome();
      break;
    case SCR_NODE:     // back to where the node was picked: map, the list, or the scan popup over it
      if (_node_from_map) { _map_nodes = true; showMap(false); break; }   // the nodes map as it was left
      _screen = SCR_NEARBY;
      buildNearby();
      if (_node_from_scan) showScanPopup();
      break;
    case SCR_MAP:
      if (mapCardBack()) break;
      if (_nav_overlay) { navClosePopup(); break; }   // a popup over the map first
      if (_route_pick) { routeMapDone(); break; }
      if (_route_show) { routeShowDone(); break; }
      if (areaSelecting()) areaSelectEnd();
      else if (_dl_overlay) mapDownloadClose();
#if HAS_SDR
      else if (sondeOnMap()) showSonde();   // the balloon's
#endif
#if HAS_AIR
      else if (airOnMap()) showAir();
#endif
      else if (_map_nodes) { _screen = SCR_NEARBY; buildNearby(); }   // opened from Nodes
      else showHome();
      break;
    case SCR_WIFI:     if (_direct == SCR_WIFI) showHome(); else showSettings(); break;
    case SCR_STORAGE:  storeview::stopWalk(); showSettings(); break;
#if FEAT_SD_BACKUP
    case SCR_BACKUP:   backupBack(); break;
#endif
    default:           break;
  }
  _nav_back = false;   // only closed a popup
}

// ── Home ──────────────────────────────────────────────────────────────────────

static void onOpenChats(lv_event_t* e) { (void)e; s_ui->showChats(); }
static void onOpenSettings(lv_event_t* e) { (void)e; s_ui->showSettings(); }

static void onOpenNearby(lv_event_t* e) { (void)e; s_ui->showNearby(); }
static void onOpenNodesMap(lv_event_t* e) { (void)e; s_ui->openMap(false); }
static void onOpenClock(lv_event_t* e);   // ClockScreen.h
static void onOpenBot(lv_event_t* e);     // BotScreen.h
static void onOpenSos(lv_event_t* e);     // SosScreen.h
static void onOpenCompass(lv_event_t* e);   // CompassScreen.h
static void onOpenGallery(lv_event_t* e);   // GalleryScreen.h
#if HAS_SDR
static void onOpenReceiver(lv_event_t* e);   // ReceiverScreen.h
#endif
static void onOpenFlashlight(lv_event_t* e);   // Flashlight.h
static void onOpenDiag(lv_event_t* e);      // DiagScreen.h
static void onOpenGps(lv_event_t* e);       // GpsScreen.h
static void onOpenGpsFromSettings(lv_event_t* e);
static void onOpenRepeater(lv_event_t* e);  // RepeaterScreen.h
static void onOpenAdminPick(lv_event_t* e); // AdminScreen.h
static void onNodeName(lv_event_t* e);
static void onPowerRow(lv_event_t* e);
static void onFactoryReset(lv_event_t* e) { s_ui->factoryResetStep((int)(uintptr_t)lv_event_get_user_data(e)); }

// Home itself (pages, clock, minimap, apps) is HomeScreen.h.

#include "VirtualList.h"

#include "NameFind.h"
#include "ChatList.h"
#include "ChatTabs.h"

#include "NodesView.h"

#include "MapStyle.h"
#include "FastLine.h"       // the map's packet flow lines, drawn fast
#include "MapScreen.h"
#include "Chart.h"
#include "ProfileView.h"
#include "NeighboursView.h"
#include "NavMap.h"
#include "RouteMap.h"
#include "GalleryScreen.h"
#include "BandPicture.h"
#include "HearParts.h"
#include "SdrScreen.h"
#include "SondeScreen.h"
#include "ScanScreen.h"
#include "AirScreen.h"
#include "UsbRxScreen.h"
#include "SdrTick.h"
#include "WideScreen.h"
#include "MapAreas.h"
#include "MapRegions.h"
#include "HomeScreen.h"
#include "ReceiverScreen.h"
#include "ClockScreen.h"
static void onOpenSchemaPage(lv_event_t* e);   // Radio > Advanced
#include "RadioScreen.h"
#include "WifiScreen.h"
#include "ChannelScreen.h"
#include "AdminScreen.h"
#include "RouteScreen.h"
#include "BotScreen.h"

#include "ThreadView.h"

bool UITask::showScreenNamed(const char* name) {
  struct { const char* n; void (UITask::*fn)(); } static const SCREENS[] = {
    { "home", &UITask::showHome }, { "chats", &UITask::showChats }, { "contacts", &UITask::showContacts },
    { "settings", &UITask::showSettings }, { "nearby", &UITask::showNearby }, { "nodes", &UITask::showNearby },
    { "wifi", &UITask::showWifi }, { "clock", &UITask::showClock }, { "radio", &UITask::showRadio },
    { "scopes", &UITask::showScopes }, { "repeater", &UITask::showRepeater }, { "bot", &UITask::showBot },
    { "storage", &UITask::showStorage }, { "diag", &UITask::showDiag }, { "compass", &UITask::showCompass },
#if HAS_SDR
    { "receiver", &UITask::showReceiver }, { "fm", &UITask::showFm }, { "spectrum", &UITask::showSpectrum }, { "sonde", &UITask::showSonde }, { "scan", &UITask::showScan }, { "usbrx", &UITask::showUsbRx },
#endif
#if HAS_AIR
    { "air", &UITask::showAir },
#endif
#if HAS_WIDE_RX
    { "wide", &UITask::showWide },
#endif
    { "gallery", &UITask::showGallery }, { "quick", &UITask::showQuickMsgs }, { "quickmsgs", &UITask::showQuickMsgs },
    { "sos", &UITask::showSos }, { "ota", &UITask::showOta }, { "admin", &UITask::showAdminPick },
    { "battery", &UITask::showBattCurve }, { "battcurve", &UITask::showBattCurve },
#if FEAT_SD_BACKUP
    { "backup", &UITask::showBackup },
#endif
  };
  for (const auto& s : SCREENS) if (!strcmp(s.n, name)) {
#if FEAT_KID_MODE
    if (kidModeActive() && strcmp(name, "home") && strcmp(name, "chats") && strcmp(name, "settings") &&
        strcmp(name, "clock") && strcmp(name, "diag") && strcmp(name, "compass") &&
        strcmp(name, "battery") && strcmp(name, "battcurve")) return false;
#endif
    (this->*s.fn)();
    return true;
  }
  return false;
}

#include "SettingsPages.h"

#include "ConversationScreen.h"
#include "LockCard.h"
#include "DeviceScreen.h"
#include "DiagScreen.h"
#if HAS_COMPASS
  #include "CompassCal.h"
#endif
#include "CompassScreen.h"
#include "Flashlight.h"
#include "SosScreen.h"
#include "PowerMenu.h"
#include "BatteryScreen.h"
#include "GpsScreen.h"
#include "RadioExtras.h"
#include "RepeaterScreen.h"
#include "SoundScreen.h"
#include "QuickScreen.h"
#include "QuickPanel.h"
#include "Glide.h"
#include "MapKeys.h"
#include "Lit.h"
#include "KeyNav.h"
#include "TestCommands.h"   // test builds: their CLI commands (cliCommand asks it first)
#include "OtaScreen.h"
#include "CoverageUpload.h"
#include "StorageScreen.h"
#include "PerfLayers.h"   // -D PERF_LAYERS only
#if FEAT_SD_BACKUP
#include "BackupScreen.h"
#endif
#include "Splash.h"

#if FEAT_KID_MODE
bool UITask::kidModeActive() const { return _core && _core->kidModeActive(); }

bool UITask::kidScreenAllowed(Screen s) {
  switch (s) {
    case SCR_HOME:
    case SCR_THREAD:
    case SCR_SETTINGS:
    case SCR_SETTINGS_NAV:
    case SCR_MAP:
    case SCR_DIAG:
    case SCR_CLOCK:
    case SCR_COMPASS:
    case SCR_GPS:
    case SCR_BATT:
      return true;
    default:
      return false;
  }
}

void UITask::kidScrubPin() {
  scrubMem(_pin_entry, sizeof(_pin_entry));
  scrubMem(_pin_new, sizeof(_pin_new));
}

static bool kidIsInteractiveControl(lv_obj_t* o) {
  if (lv_obj_has_class(o, &lv_switch_class) || lv_obj_has_class(o, &lv_slider_class) ||
      lv_obj_has_class(o, &lv_button_class) || lv_obj_has_class(o, &lv_checkbox_class) ||
      lv_obj_has_class(o, &lv_dropdown_class) || lv_obj_has_class(o, &lv_textarea_class) ||
      lv_obj_has_class(o, &lv_roller_class)) return true;
  if (lv_obj_check_type(o, &lv_obj_class) && lv_obj_get_user_flag(o, FLAG_CHOICE)) return true;
  if (lv_obj_has_class(o, &lv_buttonmatrix_class) && !lv_obj_get_user_flag(o, FLAG_TABS)) return true;
  return false;
}

static bool kidHasClickListener(lv_obj_t* o) {
  if (!lv_obj_is_clickable(o)) return false;
  for (uint32_t i = 0; i < lv_obj_get_event_count(o); i++) {
    const int f = (int)lv_obj_get_event_dsc(o, i)->filter & ~LV_EVENT_PREPROCESS;
    if (f == LV_EVENT_CLICKED || f == LV_EVENT_SHORT_CLICKED || f == LV_EVENT_LONG_PRESSED) return true;
  }
  return false;
}

static void kidDisableOne(lv_obj_t* o) {
  lv_obj_add_state(o, LV_STATE_DISABLED);
  lv_obj_set_clickable(o, false);
  if (lv_obj_has_class(o, &lv_buttonmatrix_class))
    lv_buttonmatrix_set_button_ctrl_all(o, LV_BUTTONMATRIX_CTRL_DISABLED);
}

void UITask::kidDisableRow(lv_obj_t* row) {
  if (!row) return;
  kidDisableOne(row);
  kidDisableControls(row, nullptr);
}

void UITask::kidDisableControls(lv_obj_t* root, lv_obj_t* keep) {
  if (!root) return;
  struct Ctx { lv_obj_t *root, *keep; } ctx = { root, keep };
  lv_obj_tree_walk(root, [](lv_obj_t* o, void* u) -> lv_obj_tree_walk_res_t {
    const Ctx* c = (const Ctx*)u;
    if (o == c->keep) return LV_OBJ_TREE_WALK_SKIP_CHILDREN;
    if (o == c->root) return LV_OBJ_TREE_WALK_NEXT;
    if (lv_obj_has_class(o, &lv_buttonmatrix_class) && lv_obj_get_user_flag(o, FLAG_TABS))
      return LV_OBJ_TREE_WALK_SKIP_CHILDREN;
    if (keysUi() && lv_obj_check_type(o, &lv_label_class) && lv_obj_get_user_flag(o, FLAG_NOTE)) {
      lv_obj_set_user_flag(o, FLAG_NOTE, false);
      lv_obj_set_hidden(o, false);
    }
    if (kidIsInteractiveControl(o) || kidHasClickListener(o)) kidDisableOne(o);
    return LV_OBJ_TREE_WALK_NEXT;
  }, &ctx);
}

void UITask::kidLockUi(lv_obj_t* root, lv_obj_t* keep) {
  if (kidModeActive()) kidDisableControls(root, keep);
}

void UITask::onKidModeChanged(bool on) {
  i18n::Localized localized;
  if (on) clearPinBuffers(); else kidUnlockClose();
  kb::s_own_old = true;
  ownWords();
  if (on) {
#if HAS_SDR
    sondeview::s_map = false;
    tuner::s_waits = false;
    sdrStop();
#endif
#if HAS_AIR
    airview::s_map = false;
    dronesHear(false, millis());
#endif
#if HAS_WIDE_RX
    wideStop();
#endif
    // Stop active WiFi work without clobbering the parent's persisted NVS WiFi preference.
    if (mapview::s_dl.active()) mapDownloadStop();
    _wifi_scanning = false;
    wifiDropPending();
    if (s_bright_tmr) { lv_timer_delete(s_bright_tmr); s_bright_tmr = nullptr; }
    bannerDismiss();
    if (_toast) { if (_toast_timer) lv_timer_pause(_toast_timer); lv_anim_delete(_toast, NULL); lv_obj_set_hidden(_toast, true); }
    navClosePopup();
    pickerClose();
    options::close();
    quickPanelClose(false);
    flashlightClose();
    powerMenuClose();
    sosViewClose();
    if (usbview::s_overlay && !lvport::usbDriveOn()) { lvport::deleteLater(usbview::s_overlay); usbview::s_overlay = nullptr; }
    radioCloseFreq();
    closeScanPopup();
    storeview::stopWalk();
#if FEAT_SD_BACKUP
    bkview::dropOpened();
#endif
    gallery::s_dec.end();
    galleryCloseView();
    if (areaSelecting()) areaSelectEnd();
    mapDownloadClose();
    _route_pick = false;
    _route_show = false;
    _map_nodes = false;
    _map_z = 0;
    _map_cx = _map_cy = 0;
    _map_follow = true;
    trailJournalTick(true);
    navTrailSync();
    navmap::s_pts_n = 0;
    navmap::s_avg.cancel();
    navAvgPill(false);
    if (!_core->clock.isRinging()) stopMelody();
    home::leave();
    home::s_page = home::CLOCK;
    showHome();
    refreshStatusBar();
    refreshLock();
    return;
  }
  switch (_screen) {
    case SCR_SETTINGS_NAV: rebuildSchemaSettings(); break;
    case SCR_SETTINGS:     buildSettings(); break;
    case SCR_HOME:         buildHome(); break;
    case SCR_CLOCK:        showClock(); break;
    case SCR_GPS:          buildGps(); break;
    case SCR_BATT:         showBattCurve(); break;
    case SCR_DIAG:         showDiag(); break;
    case SCR_COMPASS:      showCompass(); break;
    case SCR_MAP:          showMap(false); break;
    case SCR_THREAD:
      if (_thread_is_channel) {
        if (_thread_channel < MAX_GROUP_CHANNELS) buildThread();
        else showChats();
      }
      break;
    case SCR_CHATS:        showChats(); break;
    default:               break;
  }
  refreshStatusBar();
  if (_asleep && !devview::s_lock && kidmode::screenUnlockNeedsPin(_prefs)) lockScreen();
  else refreshLock();
}
#endif

// The screen on, the full CPU clock while it's worth having: touched in the
// last CPU_IDLE_MS, something moving, map tiles to decode, a download or an
// update on WiFi. Otherwise 80 MHz (lvport::cpuSlow) -- a clock ticking over,
// a message being read.
static constexpr uint32_t CPU_IDLE_MS = 2000;
// Asleep: may the clock doze (lvport::cpuDoze())? Not on USB power (nothing
// to save, and USB wants its clock) nor with WiFi at work.
bool UITask::dozeOk() {
#ifdef SOLO_TEST_HOOKS
  if (g_test_nap_until && (int32_t)(g_test_nap_until - millis()) > 0) return !wifiInUse() && !mapview::s_dl.liveNet();
#endif
  return !wifiInUse() && !mapview::s_dl.liveNet() && !board.isExternalPowered();
}

bool UITask::cpuNeeded() {
#ifdef UI_PERF_TEST
  return true;   // measured at the full clock
#endif
  if (lv_display_get_inactive_time(NULL) < CPU_IDLE_MS || lv_anim_count_running() > 0) return true;
#if HAS_SDR
  if (tuner::on()) return true;
#endif
  if (wideOn()) return true;
  if (wifiInUse() || mapview::s_dl.liveQueued() > 0) return true;
  if (_screen == SCR_MAP && _map_pending) return true;
  if (_screen == SCR_MAP && millis() - mapview::s_flow_drawn_ms < 300) return true;   // packet flows moving
  if (_screen == SCR_MAP && millis() - mapview::turn::s_ms < 300) return true;   // heading up, turning
  if (_screen == SCR_HOME && home::mini::s_area && home::mini::s_pending) return true;
  return false;
}

#if defined(SIM_PLATFORM)
void UITask::simCompose(const char* text) {
  if (!_compose_ta) return;
  setKeyboardVisible(true);
  lv_textarea_set_text(_compose_ta, text);
}

void UITask::simDm() {
  for (int i = 0; i < the_mesh.getNumContacts(); i++) {
    ContactInfo c;
    if (the_mesh.getContactByIdx(MAX_ANON_CONTACTS + i, c) && c.type == ADV_TYPE_CHAT) { openDM(c.id.pub_key); return; }
  }
}

void UITask::simNavTarget(int32_t lat_1e6, int32_t lon_1e6) {
  _core->locator.setTarget(0, nullptr, lat_1e6, lon_1e6, "Rynek");
  if (_nav_bar) refreshNavBar();
}

void UITask::simTrail() {
  TrailStore& tr = _core->trail.store();
  const uint32_t now = rtc_clock.getCurrentTime();
  for (int i = 0; i <= 12; i++) {
    const float f = (12 - i) / 12.0f;
    tr.addPoint((int32_t)((50.0614f - 0.010f * f + 0.002f * (i % 3)) * 1e6f),
                (int32_t)((19.9372f - 0.018f * f * f) * 1e6f), now - (12 - i) * 60, 1);
  }
}

void UITask::simFlows() {
  if (_prefs) _prefs->flow_show = 1;
  // Kraków: three repeaters round the old town relaying to here, a channel
  // message, an advert from the west and a DM, each still on its way in.
  struct P { float lat, lon; };
  const P ME = { 50.0614f, 19.9372f };   // where simTrail ends
  const struct { uint8_t kind; int n; P p[4]; } F[] = {
    { PacketFlow::K_GROUP,  4, { { 50.0720f, 19.9080f }, { 50.0700f, 19.9230f }, { 50.0660f, 19.9300f }, ME } },
    { PacketFlow::K_ADVERT, 3, { { 50.0520f, 19.9000f }, { 50.0560f, 19.9180f }, ME } },
    { PacketFlow::K_MSG,    3, { { 50.0500f, 19.9600f }, { 50.0560f, 19.9500f }, ME } },
    { PacketFlow::K_REQ,    2, { { 50.0700f, 19.9580f }, ME } },
  };
  for (unsigned i = 0; i < sizeof(F) / sizeof(F[0]); i++) {
    PacketFlow::Flow f = {};
    f.t_ms = millis() - 600;   // the line drawn most of the way: full by a screenshot 0.9 s on
    f.id = 0x5100 + i;
    f.kind = F[i].kind;
    f.origin = true;
    for (int k = 0; k < F[i].n; k++) {
      f.lat[f.n] = (int32_t)(F[i].p[k].lat * 1e6f); f.lon[f.n] = (int32_t)(F[i].p[k].lon * 1e6f); f.node[f.n] = -1; f.n++;
    }
    _core->flow.simPush(f);
  }
}

void UITask::simUnread() {
  _core->simUnreadDemo();
  if (_screen == SCR_CHATS) refreshChats();
}

extern "C" EMSCRIPTEN_KEEPALIVE void sim_nav_target(int lat_1e6, int lon_1e6) { if (s_ui) s_ui->simNavTarget(lat_1e6, lon_1e6); }

// Sim tests: the route guide's state as JSON (as ui-new's).
extern "C" EMSCRIPTEN_KEEPALIVE const char* sim_route_info() {
  static char out[160];
  if (!s_ui) return "{}";
  const RouteGuide& g = s_ui->core().guide;
  int32_t la = 0, lo = 0;
  bool t = g.target(la, lo);
  snprintf(out, sizeof(out), "{\"state\":%d,\"slot\":%d,\"left\":%lu,\"off\":%lu,\"t\":%d,\"tlat\":%ld,\"tlon\":%ld}",
           (int)g.state(), g.slot(), (unsigned long)g.remainingM(), (unsigned long)g.offM(), t ? 1 : 0, (long)la, (long)lo);
  return out;
}

// Sim tests: straight to a screen by name.
extern "C" EMSCRIPTEN_KEEPALIVE void sim_open(const char* name) {
  if (!s_ui) return;
  if (s_ui->showScreenNamed(name)) return;
  if (!strncmp(name, "page", 4)) { s_ui->showSchemaSettings(atoi(name + 4)); return; }
  if (!strcmp(name, "map")) { s_ui->openMap(true); return; }
  if (!strcmp(name, "gps")) { s_ui->showGps(false); return; }
  if (!strcmp(name, "nodesmap")) { s_ui->openMap(false); return; }   // as from Nodes
  if (!strcmp(name, "homeedit")) { s_ui->showHome(); s_ui->homeEdit(true); return; }   // arranging the apps
  if (!strncmp(name, "accent@", 7)) { theme::setAccent(atoi(name + 7)); return; }   // "accent@4": Cyan
  if (!strncmp(name, "map@", 4)) { s_ui->simMapAt(name + 4); return; }   // "map@lat,lon,z"
  if (!strncmp(name, "channel@", 8)) { s_ui->openChannel(atoi(name + 8)); return; }
  if (!strcmp(name, "chanedit")) { s_ui->showChannelEdit(-1); return; }   // a new channel
  if (!strncmp(name, "compose@", 8)) { s_ui->simCompose(name + 8); return; }
  if (!strncmp(name, "field@", 6)) { s_ui->homeFieldSet(atoi(name + 6), atoi(name + 8)); return; }   // "field@0:1": slot 0 = Battery (V)
  if (!strcmp(name, "dm")) { s_ui->simDm(); return; }
  if (!strcmp(name, "trail")) { s_ui->simTrail(); return; }   // a 13-point trail, as ui-new's sim_trail
  if (!strcmp(name, "flowdemo")) { s_ui->simFlows(); return; }   // packet flow lines, as if just heard
  if (!strcmp(name, "gpson")) { s_ui->setGps(true); return; }
  if (!strcmp(name, "trackback")) { s_ui->setGps(true); s_ui->navToolAction(navmap::TL_TRACKBACK); return; }   // Map tools' button, GPS on
  if (!strcmp(name, "send")) { s_ui->simSend(); return; }
  if (!strcmp(name, "unread")) { s_ui->simUnread(); return; }
  if (!strcmp(name, "sleep")) { s_ui->simSleep(true); return; }
  if (!strcmp(name, "wake")) { s_ui->simSleep(false); return; }
  if (!strcmp(name, "lock")) { s_ui->simLock(true); return; }
  if (!strcmp(name, "unlock")) { s_ui->simLock(false); return; }
  if (!strcmp(name, "vector")) { s_ui->setVectorMap(true); return; }
  if (!strcmp(name, "maptools")) { s_ui->navToolsPopup(); return; }
  if (!strcmp(name, "clockset")) { s_ui->clockSetPopup(); return; }   // Settings > Time & units > Clock
  if (!strcmp(name, "routes")) { s_ui->routesPopup(); return; }
  if (!strncmp(name, "gallery@", 8)) { s_ui->showGallery(); s_ui->galleryTab(atoi(name + 8)); return; }
  if (!strcmp(name, "routegpx")) { s_ui->routeGpxPopup(); return; }
  if (!strncmp(name, "routeimport@", 12)) { routemap::scanGpx(); s_ui->routeImport(atoi(name + 12)); return; }
  if (!strncmp(name, "routefollow@", 12)) { routemap::s_sel = atoi(name + 12); s_ui->routeAction(routemap::RT_FOLLOW); return; }
  if (!strcmp(name, "areasel")) { s_ui->areaSelectBegin(); return; }
  if (!strcmp(name, "areas")) { s_ui->mapAreasPopup(); return; }
  if (!strcmp(name, "regions")) { s_ui->mapRegionsPopup(); return; }
  if (!strcmp(name, "region0")) { s_ui->mapRegionPopup(0); return; }
  if (!strcmp(name, "advert")) { s_ui->advertPopup(); return; }
  if (!strcmp(name, "trailsave")) { s_ui->navToolAction(navmap::TL_TRAIL_SAVE); return; }   // Map tools > Save
  if (!strcmp(name, "histdemo")) {   // 8 h of made-up history, for the charts
    using namespace diagview;
    for (int i = 0; i < 96; i++) {
      s_hist.batt.push((int16_t)(4150 - i * 4 + (i % 7) * 3));
      s_hist.noise.push((int16_t)(-112 + (i % 11 == 0 ? 6 : 0) + (i / 24)));
      s_hist.traffic.push((int16_t)((i * 37) % 13 + (i % 16 == 0 ? 20 : 0)));
    }
    for (int i = 0; i < 32; i++) s_hist.snr.push((int16_t)(4 * (8 - (i * 7) % 19)));
    s_hist.version++;
    s_batt = {};   // 20 h since boot: an hour on USB, then on battery
    for (unsigned long m = 0; m < 20 * 60; m++)
      s_batt.tick(m * 60000UL, m < 60 ? 4150 : 4120 - (int)(m - 60) * 300 / (19 * 60) + (int)(m % 7), m < 60);
    s_near.f0 = 869.525f - s_near.step * (s_near.n / 2);   // and a noise sweep
    for (int i = 0; i < s_near.n; i++) s_near.v[i] = (int16_t)(-118 + (i % 9 == 0 ? 7 : (i * 5) % 4));
    s_floor_med = -116; s_floor_lo = -118;
    s_noise_have = true;
    return;
  }
  if (!strcmp(name, "profdemo")) {   // a made-up height profile in a popup, for the chart
    using namespace profileview;
    s_prof = trailprofile::Sampler();
    for (int i = 0; i < 100; i++) {
      s_prof.dist[i] = i * 62.0f;
      s_prof.alt[i] = (int16_t)(420 + 80 * sinf(i / 14.0f) + i * 1.5f);
      s_prof.st.add(s_prof.alt[i]);
    }
    s_prof.n = 100; s_prof.total = 99 * 62.0f;
    lv_obj_t* box = lv_obj_create(lv_layer_top());
    styleSurface(box, theme::BG);
    lv_obj_set_size(box, 304, 132);
    lv_obj_center(box);
    profileChart(box, 120, false);
    return;
  }
  if (!strcmp(name, "savedtrail0")) { navmap::scanTrails(); s_ui->savedTrailPopup(0); return; }
  if (!strncmp(name, "trail@", 6)) {   // "trail@name.trl" from /sdcard/trails: Load, as the saved-trail popup does
    navmap::scanTrails();
    for (int i = 0; i < navmap::s_st_n; i++)
      if (!strcmp(navmap::s_st_names[i], name + 6)) { navmap::s_st_sel = i; s_ui->savedTrailAction(navmap::TL_ST_LOAD); }
    return;
  }
}
// Scrolls the screen's (or a popup's) main list by dy; returns what was left to scroll.
static void dbgScrollable(lv_obj_t* o, lv_obj_t*& best, int& h) {
  if (lv_obj_is_hidden(o) || lv_obj_check_type(o, &lv_roller_class) || lv_obj_check_type(o, &lv_dropdownlist_class)) return;
  int v = lv_obj_get_scroll_bottom(o) + lv_obj_get_scroll_y(o);
  if (lv_obj_is_scrollable(o) && v > h) { h = v; best = o; }
  for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) dbgScrollable(lv_obj_get_child(o, i), best, h);
}
extern "C" EMSCRIPTEN_KEEPALIVE int sim_scroll(int dy) {
  lv_obj_t* o = nullptr; int h = 10;
  dbgScrollable(lv_layer_top(), o, h);
  if (!o) dbgScrollable(lv_screen_active(), o, h);
  if (!o) return -1;
  int left = dy >= 0 ? lv_obj_get_scroll_bottom(o) : lv_obj_get_scroll_top(o);   // up: no further than the top
  const int step = dy >= 0 ? (dy < left ? dy : left) : (-dy < left ? dy : -left);
  lv_obj_scroll_by(o, 0, -step, LV_ANIM_OFF);
  return left;
}
#endif

#if defined(SIM_PLATFORM)
// The simulator page opens a screen by name (screenshots of the layout):
// home, chats, contacts, settings, settings:<page>, nearby, map, navmap, places, clock, radio,
// gps, diag, compass, storage, repeater, wifi, bot, quick, node, channel, layer:<n>.
extern "C" EMSCRIPTEN_KEEPALIVE int sim_ui_show(const char* name) {
  if (!s_ui || !name) return 0;
  UITask& u = *s_ui;
  if (u.showScreenNamed(name)) {}
  else if (!strncmp(name, "settings:", 9)) u.showSchemaSettings(atoi(name + 9));
  else if (!strcmp(name, "map")) u.openMap(false);
  else if (!strcmp(name, "navmap")) u.openMap(true);
  else if (!strcmp(name, "places")) { u.openMap(true); u.navTargetsPopup(); }
  else if (!strncmp(name, "layer:", 6)) u.setMapLayer(atoi(name + 6));   // the map's base layer (MapLayers.h)
  else if (!strcmp(name, "gps")) u.showGps(false);
  else if (!strcmp(name, "node")) { u.showNearby(); u.openNode(0); }
  else if (!strcmp(name, "channel")) u.openChannel(0);
  else return 0;
  return 1;
}
#endif

#if defined(SIM_PLATFORM) && !defined(__EMSCRIPTEN__)
bool UITask::simPinBuffersZero() const {
  for (size_t i = 0; i < sizeof(_pin_entry); i++) if (_pin_entry[i] != 0) return false;
  for (size_t i = 0; i < sizeof(_pin_new); i++) if (_pin_new[i] != 0) return false;
  return true;
}

#if FEAT_KID_MODE
bool UITask::simMapLiveOn() const { return mapview::s_dl.liveOn(); }
int  UITask::simTrailSyncCount() const { return navmap::s_sync_n; }
#endif

int UITask::simOtaLeaveCheck(int state, int hold_mode) {
  lvport::netBegin("home", "secret");
  ota::storeState((uint8_t)state);
  covup::storeState(hold_mode == 1 ? covup::UPLOADING : covup::IDLE);
  if (hold_mode == 2) wifiClockHold();
  else _ntp_hold_ms = 0;
  otaLeave();
  const int res = (lvport::netRadio() == lvport::NET_UP ? 1 : 0) | (ota::loadState() == ota::IDLE ? 2 : 0);
  ota::storeState(ota::IDLE);
  covup::storeState(covup::IDLE);
  _ntp_hold_ms = 0;
  lvport::netEnd();
  return res;
}

int UITask::simWifiOwnerHandoffCheck() {
  int flags = 0;
  // 1) liveEnd() via wifiSetAllowed(false) while coverage upload is active must NOT drop WiFi.
  lvport::setWifiAllowed(true);
  lvport::netBegin("home", "secret");
  mapview::s_dl.liveBegin("home", "secret");
  mapview::s_dl.liveRequest(13, 4549, 2777);
  mapview::s_dl.loop();
  mapview::s_dl.loop();
  covup::storeState(covup::UPLOADING);
  wifiSetAllowed(false);
  if (!mapview::s_dl.liveOn() && lvport::netRadio() == lvport::NET_UP) flags |= 1;
  covup::storeState(covup::IDLE);
  lvport::setWifiAllowed(true);

  // 2) Off-screen ota::CHECKED must not block wifiCanStop(), and wifiSetAllowed(false)
  // while on SCR_OTA in CHECKED (even with _ntp_hold_ms active), covup::CONNECTING,
  // or ota::FAILED must cancel pending owners and drop WiFi.
  addSavedWifi("Home", "home-pass");
  showHome();
  ota::storeState(ota::CHECKED);
  if (wifiCanStop()) flags |= 4;
  showOta();
  lvport::netBegin("Home", "home-pass");
  ota::storeState(ota::CHECKED);
  const bool checked_holds = !wifiCanStop();
  wifiClockHold();
  wifiSetAllowed(false);
  if (checked_holds && ota::loadState() == ota::IDLE && lvport::netRadio() != lvport::NET_UP) flags |= 8;
  lvport::setWifiAllowed(true);

  lvport::netBegin("Home", "home-pass");
  covup::storeState(covup::CONNECTING);
  wifiSetAllowed(false);
  if (covup::loadState() == covup::IDLE && lvport::netRadio() != lvport::NET_UP) flags |= 16;
  lvport::setWifiAllowed(true);

  showOta();
  lvport::netBegin("Home", "home-pass");
  ota::storeState(ota::FAILED);
  wifiSetAllowed(false);
  if (lvport::netRadio() != lvport::NET_UP) flags |= 32;
  ota::storeState(ota::IDLE);
  lvport::setWifiAllowed(true);
  forgetSavedWifi(0);

  // 3) Forgetting a saved WiFi network drops pending holds (live tiles, NTP clock hold,
  // OTA CHECKED, covup CONNECTING) and stops WiFi; on SCR_MAP with multiple networks it
  // drops the forgotten session before re-arming live tiles for the remaining network.
  addSavedWifi("OnlyNet", "only-pass");
  mapview::s_dl.liveBegin("OnlyNet", "only-pass");
  forgetSavedWifi(0);
  const bool stopped_on_forget = !mapview::s_dl.liveOn();
  mapLiveBegin();
  if (stopped_on_forget && !mapview::s_dl.liveOn()) flags |= 64;

  openMap(false);
  addSavedWifi("NetA", "pass-a");
  addSavedWifi("NetB", "pass-b");
  mapLiveBegin();
  mapview::s_dl.liveRequest(13, 4549, 2777);
  mapview::s_dl.loop();
  mapview::s_dl.loop();
  wifiClockHold();   // even an active NTP hold must not keep forgotten NetA connected
  forgetSavedWifi(0);
  if (!mapview::s_dl.liveNet() && lvport::netRadio() != lvport::NET_UP && mapview::s_dl.liveOn()) flags |= 128;
  showOta();
  lvport::netBegin("NetB", "pass-b");
  wifiClockHold();
  ota::storeState(ota::CHECKED);
  forgetSavedWifi(0);
  if (ota::loadState() == ota::IDLE && lvport::netRadio() != lvport::NET_UP) flags |= 256;

  // 4) wifiSave() taking over from live tiles or an active NTP hold clears those
  // prior owners so leaving SCR_WIFI mid-test stops WiFi; wifiScan() clears an
  // unconnected boot NTP hold while preserving a connected NTP hold.
  openMap(false);
  addSavedWifi("LiveNet", "live-pass");
  mapLiveBegin();
  mapview::s_dl.liveRequest(13, 4549, 2777);
  mapview::s_dl.loop();
  mapview::s_dl.loop();
  const bool was_live = mapview::s_dl.liveNet();
  showWifi();
  lv_textarea_set_text(_wifi_ssid, "NextNet");
  lv_textarea_set_text(_wifi_pass, "next-pass");
  wifiSave();
  showSettings();
  if (was_live && !mapview::s_dl.liveOn() && lvport::netRadio() != lvport::NET_UP) flags |= 512;

  showWifi();
  _ntp_hold_ms = 1;
  s_ntp_hold_up = false;
  wifiScan();
  const bool cleared_unconnected = _ntp_hold_ms == 0 && _wifi_scanning;
  _wifi_scanning = false;
  wifiClockHold();
  wifiScan();
  const bool kept_connected = _ntp_hold_ms != 0 && _wifi_scanning;
  _wifi_scanning = false;
  _ntp_hold_ms = 0;
  lvport::netEnd();
  if (cleared_unconnected && kept_connected) flags |= 1024;
  while (lvport::wifiSavedCount() > 0) forgetSavedWifi(0);
  showHome();

  // 5) Coverage upload piggybacking on an NTP hold that releases mid-upload must stop WiFi on DONE.
  lvport::netBegin("home", "secret");
  wifiClockHold();
  covup::storeState(covup::UPLOADING);
  _ntp_hold_ms = 0;
  covup::storeState(covup::DONE);
  if (lvport::netRadio() == lvport::NET_UP) flags |= 2;
  return flags;
}

int UITask::simOtaDisableFinishSetup(int finish_state, bool forget_last) {
  lvport::setWifiAllowed(true);
  if (lvport::wifiSavedCount() == 0) addSavedWifi("Home", "home-pass");
  showOta();
  lvport::netBegin("Home", "home-pass");
  ota::storeState(ota::CHECKING);
  if (forget_last) forgetSavedWifi(0);
  else wifiSetAllowed(false);
  int res = lvport::netRadio() == lvport::NET_UP ? 1 : 0;
  ota::storeState((uint8_t)finish_state);
  if (wifiCanStop()) res |= 2;
  return res;
}

int UITask::simOtaState() const { return ota::loadState(); }

static bool allZero(const void* p, size_t n) {
  const uint8_t* b = (const uint8_t*)p;
  for (size_t i = 0; i < n; i++) if (b[i] != 0) return false;
  return true;
}

extern "C" void sim_wifi_keep() { lvport::wifiKeep(); }
extern "C" void sim_wifi_put_back() { lvport::wifiPutBack(); }
extern "C" int sim_wifi_buffers_zero() {
  const int n = lvport::wifiSavedCount();
  bool tail_zero = n >= lvport::WIFI_SAVED_MAX ||
                   allZero(&lvport::s_nets[n], (size_t)(lvport::WIFI_SAVED_MAX - n) * sizeof(lvport::WifiNet));
  for (int i = 0; i < n && tail_zero; i++) {
    const size_t sl = strlen(lvport::s_nets[i].ssid);
    const size_t pl = strlen(lvport::s_nets[i].pass);
    tail_zero = allZero(lvport::s_nets[i].ssid + sl, sizeof(lvport::s_nets[i].ssid) - sl) &&
                allZero(lvport::s_nets[i].pass + pl, sizeof(lvport::s_nets[i].pass) - pl);
  }
  const bool kept_zero = allZero(lvport::s_nets_kept, sizeof(lvport::s_nets_kept));
  const bool pass_zero = allZero(s_wifi_test_pass, sizeof(s_wifi_test_pass));
  return (tail_zero ? 1 : 0) | (kept_zero ? 2 : 0) | (lvport::s_nets_kept_valid ? 4 : 0) | (pass_zero ? 8 : 0) |
         (s_wifi_test_ms ? 16 : 0) | (lvport::netRadio() == lvport::NET_UP ? 32 : 0);
}
extern "C" int sim_gallery_state() {
  return (gallery::s_view ? 1 : 0) | (gallery::s_dec.active() ? 2 : 0) | (gallery::s_thumbs ? 4 : 0);
}
#endif
