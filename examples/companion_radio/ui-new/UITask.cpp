#include "../TextFit.h"
#include <new>   // std::nothrow
#include <helpers/UTF8Helpers.h>
#include "UITask.h"
#include "../ui-core/SoundNotifier.h"
#include "../ui-core/SoundControl.h"
#include "../ui-core/Telemetry.h"
#include <helpers/TxtDataHelpers.h>
#include "../MyMesh.h"
#include "../MsgExpand.h"
#include "../Features.h"
#include "../GeoUtils.h"

// One button's click, queued as this and turned into the screen's stepKey() as
// it is handed over: the screen decides then, from where its selection is.
static const char KEY_STEP = (char)0xF4;
// Four buttons (UI_FOUR_BUTTONS): Up, the screen's stepBackKey().
static const char KEY_STEP_BACK = (char)0xF5;
#include "target.h"

#include "CardKB.h"
#if defined(SIMPSON)
  #include <string.h>
#endif
#ifdef WIFI_SSID
  #include <WiFi.h>
#endif
#ifdef SIM_PLATFORM
  #include <sys/select.h>
  #include <unistd.h>
  #ifdef __EMSCRIPTEN__
    #include <emscripten.h>
    // The single UITask instance is a file-scope global in
    // examples/companion_radio/main.cpp (`UITask ui_task(...)`, only under
    // `#ifdef DISPLAY_CLASS`, which the sim build always defines) -- not
    // reachable from here by name, so UITask::begin() stashes `this` here
    // (see below) the same way every other single-instance sim glue point
    // does. Declared up here (rather than next to its use near enqueueKey(),
    // further down this file) since UITask::begin() -- also further down,
    // but earlier in the file -- needs it too.
    static UITask* g_sim_ui_task_for_js = nullptr;
  #endif
#endif

#ifndef AUTO_OFF_MILLIS
  #define AUTO_OFF_MILLIS     15000   // 15 seconds
#endif
#define BOOT_SCREEN_MILLIS   3000   // 3 seconds

#ifdef PIN_STATUS_LED
#define LED_ON_MILLIS     20
#define LED_ON_MSG_MILLIS 200
#define LED_CYCLE_MILLIS  4000
#endif

#define LONG_PRESS_MILLIS   1200


#include "icons.h"
#include "../ui-core/Lettering.h"   // boot splash wordmark + lettering (shared with the L2)
#include "GfxUtils.h"   // gfx::drawLine — connects trail points on the Home map preview
#include "SplashScreen.h"

static const int QUICK_MSGS_MAX = 10;


// Telemetry (ui-core/Telemetry.h) in this display's font and width: tight for
// the dashboard's short fields, spaced ("49 m") on the Status screen's rows.
static const telemetry::Style L1_TELEMETRY = { "\xc2\xb0", false, false, 3 };
static const telemetry::Style L1_INFO      = { "\xc2\xb0", true,  false, 5 };

// ── Screen fragments — included into THIS translation unit only ───────────────
// These headers are not standalone: they are compiled solely as part of
// UITask.cpp, in the order below. Two consequences a new screen must respect:
//   • Order matters. A `static inline` helper (drawList, msgReplyBody, geo::…)
//     or a shared scratch buffer (FullscreenMsgView's s_wrap_*) is only visible
//     to fragments included *after* the one that defines it. Add new screens
//     after their dependencies.
//   • Single-TU only. Some fragments define external-linkage symbols at file
//     scope (e.g. NearbyScreen::FILTER_LABELS), so including any of them from a
//     second .cpp is a duplicate-symbol link error. Keep them UITask-internal;
//     anything genuinely shareable belongs in a real header (icons.h, GeoUtils.h).

#include "FullscreenMsgView.h"
#include "../ui-core/MessageText.h"
#include "SensorPlaceholders.h"
#include "../ui-core/UiCore.h"   // shared UI Core: history rings + unread models (MessagesScreen views them)
#include "../ui-core/SettingsSchema.h"   // the settings both frontends share (SettingsScreen.h)
#include "../ui-core/SettingsCli.h"      // and their companion CLI keys
#include "../ui-core/TestHooks.h"        // -D SOLO_TEST_HOOKS only: tools/hwtest.py's commands
#include "../ui-core/PleaseWait.h"       // a long job (../LongTask.h): "Please wait" and a bar
#if FEAT_KID_MODE
bool UITask::kidModeActive() const { return the_mesh.kidModeActive(); }
#endif
#include "SettingsScreen.h"
#include "QrView.h"
#include "MessagesScreen.h"

// ── Custom screens (separate files to ease upstream merges) ───────────────────
#include "RingtoneEditorScreen.h"
#include "BotScreen.h"
#include "AdminScreen.h"
#include "../ui-core/NearbyModel.h"
#include "../ui-core/RadioControl.h"
#include "NearbyScreen.h"
#include "DashboardConfigScreen.h"
#include "AutoAdvertScreen.h"
#include "BatteryCurveScreen.h"
#include "LiveShareScreen.h"
#include "SosScreen.h"
#include "LocatorScreen.h"
#include "TrailScreen.h"
#include "CompassScreen.h"
#include "StatusScreen.h"   // Home › Status
#include "RepeaterScreen.h"
#if defined(PIN_GPIO1)
#include "GpioScreen.h"
#endif
#include "FlashlightScreen.h"
#include "../ui-core/HwCheck.h"   // -D SOLO_HWTEST only: the hardware test's line
#include "HwTestScreen.h"         // -D SOLO_HWTEST only: Tools > Hardware test
#include "ToolsScreen.h"
#include "CalendarView.h"       // the month under a tall clock, Clock tools › Calendar
#include "SunView.h"            // the sun's day, Clock tools › Daylight
#include "ClockToolsScreen.h"   // Alarm / Timer / Stopwatch / Calendar / Daylight (Clock page › Enter)

#include "../ui-core/Battery.h"

#include "HomeScreen.h"


void UITask::begin(DisplayDriver* display, SensorManager* sensors, NodePrefs* node_prefs) {
  _display = display;
  // A long job from here on (a prune's save, a factory reset): the same words
  // and bar as setup()'s, in the UI's language; loop() redraws after it.
  pleasewait::state().disp = display;
  pleasewait::state().text = []() { return TR("Please wait"); };
  longtask::hook() = pleasewait::report;
  _sensors = sensors;
  _node_prefs = node_prefs;
  _kb.prefs = node_prefs;
#if defined(SIMPSON)
  if (!_simpson_keypad.begin()) {
    MESH_DEBUG_PRINTLN("Simpson keypad initialization failed");
  }
  _kb.input_mode_hint = "Ctl";
  _kb.hide_keyboard_grid = true;
#endif
#if defined(GAT562_T9)
  _t9_keypad.begin();
  _kb.hw_t9 = _kb.hide_keyboard_grid = _t9_keypad.ready();
#endif
  if (node_prefs) battery::useCurve(node_prefs->batt_curve_mv);   // Settings > Battery curve
  uint32_t aoff = autoOffMillis();
  _auto_off = millis() + (aoff > 0 ? aoff : AUTO_OFF_MILLIS);

#if defined(SIM_PLATFORM) && defined(__EMSCRIPTEN__)
  g_sim_ui_task_for_js = this;   // see sim_enqueue_key() below
#endif

#if defined(CARDKB_I2C)
  // On the ENV_PIN_SDA/SCL path, CARDKB_I2C is Wire1, already brought up by
  // sensors.begin() (EnvironmentSensorManager), which runs before this. On
  // boards that set CARDKB_I2C=Wire directly in platformio.ini, that bus is
  // brought up by the board's own begin() instead -- also before this.
  // Either way, just probe for a CardKB sitting on it.
  CARDKB_I2C.beginTransmission(0x5F);
  _has_cardkb = (CARDKB_I2C.endTransmission() == 0);
#endif

#if defined(PIN_HALL_SENSOR)
  // Internal pull matches the default polarity: pulled up so an active-low
  // sensor reads HIGH at rest, pulled down so an active-high one reads LOW at
  // rest. Most reed/Hall breakouts are open-drain, active-low -- HALL_ACTIVE_HIGH
  // is only for modules wired the other way.
  pinMode(PIN_HALL_SENSOR, HALL_ACTIVE_HIGH ? INPUT_PULLDOWN : INPUT_PULLUP);
  _hall_magnet_present = HALL_ACTIVE_HIGH ? (digitalRead(PIN_HALL_SENSOR) == HIGH)
                                           : (digitalRead(PIN_HALL_SENSOR) == LOW);

  // Handle booting with the cover already closed
  if (_hall_magnet_present) {
    _locked = true;
    syncLockToHome();
  }
#endif

  // Lock device on boot if password is enabled to prevent bypassing it by resetting device
#if FEAT_KID_MODE
  if (passwordLockEnabled() && !kidModeActive()) {
#else
  if (passwordLockEnabled()) {
#endif
    _locked = true;
    // Add BOOT_SCREEN_MILLIS to make sure splash screen still shows
    _lock_wake_until = millis() + BOOT_SCREEN_MILLIS + 5000;
  }

#if defined(PIN_USER_BTN)
  user_btn.begin();
#endif
#if UI_ONE_BUTTON && defined(PIN_BACK_BTN)
  back_btn.begin();   // a second button beside the one (the Watch13): Back
#endif
#if UI_HAS_JOYSTICK
  // The directional joystick + Back share the same MomentaryButton machinery as
  // user_btn but were never begin()'d — they only worked because the pins
  // default to INPUT and the board has external pulls. That left them on the
  // polling path: with BUTTON_USE_INTERRUPTS (e-ink) they'd silently never
  // attach a GPIOTE channel, so edges landing during a blocking panel refresh
  // were lost. begin() sets pinMode and claims an IRQ slot for each.
  joystick_left.begin();
  joystick_right.begin();
  back_btn.begin();
#if UI_HAS_JOYSTICK_UPDOWN
  joystick_up.begin();
  joystick_down.begin();
#endif
#endif
#if defined(PIN_USER_BTN_ANA)
  analog_btn.begin();
#endif

  if (_display != NULL) {
    _display->turnOn();
  }

#ifdef PIN_BUZZER
  soundctl::applyMode(_node_prefs, buzzer, false, rtc_clock.getCurrentTime());
  buzzer.setVolume(_node_prefs->buzzer_volume);
  buzzer.begin();
#endif

#ifdef PIN_VIBRATION
  vibration.begin();
#endif

  msgtext::seedQuick(_node_prefs);   // "OK" in quick message 1 on first boot

  ui_started_at = millis();
  _alert_expiry = 0;
  _batt_mv = UITaskBase::getBattMilliVolts();  // seed EMA with first reading

  _core = new UiCore();   // also loads the persisted waypoints   // before any screen -- MessagesScreen binds to its history
  _core->begin(node_prefs, sensors, this);
  splash = new SplashScreen(this);
  home = new HomeScreen(this, &rtc_clock, sensors, node_prefs);
  syncLockToHome();   // booted locked (e.g. cover closed) → home starts on the LOCK page
  settings = new SettingsScreen(this, &_kb);
  messages_screen = new MessagesScreen(this, &_kb);
  tools_screen  = new ToolsScreen(this);
  ringtone_edit = new RingtoneEditorScreen(this, node_prefs);
  bot_screen    = new BotScreen(this, node_prefs, &_kb);
  admin_screen  = new AdminScreen(this);
  nearby_screen = new NearbyScreen(this);
  dashboard_config = new DashboardConfigScreen(this, node_prefs);
  auto_advert_screen = new AutoAdvertScreen(this, node_prefs);
  batt_curve_screen = new BatteryCurveScreen(this, node_prefs);
  live_share_screen = new LiveShareScreen(this, node_prefs);
  sos_screen = new SosScreen(this, node_prefs, &_kb);
  locator_screen  = new LocatorScreen(this, node_prefs);
  trail_screen       = new TrailScreen(this, &_core->trail.store());
  compass_screen     = new CompassScreen(this);
  status_screen      = new StatusScreen(this);
  repeater_screen    = new RepeaterScreen(this);
  clock_tools        = new ClockToolsScreen(this, node_prefs);
  if (FEAT_DISPLAY_LIGHT) flashlight = new FlashlightScreen(this);
#if defined(PIN_GPIO1)
  gpio_screen        = new GpioScreen(this, node_prefs);
#endif
#ifdef SOLO_HWTEST
  hwtest_screen      = new HwTestScreen(this);
#endif
  startCardKBCapture();   // after every screen: an optional task must not starve one
  startSoundTask();
  applyBrightness();
  applyRotation();
  applyFullRefreshInterval();
  applyUiScale();   // Settings > Display > Text size / Icon size
  applyAllGpioModes();   // restore persisted pin modes to hardware before any UI/bot use
  // Locked above (a PIN, or the cover closed) before Home existed to be told.
  if (_locked) syncLockToHome();
  setCurrScreen(splash);
}

// onShow() is invoked by setCurrScreen(), so most navigators are just that.
void UITask::gotoSettingsScreen()  { setCurrScreen(settings); }
void UITask::gotoToolsScreen()     { _tool_from_home = false; setCurrScreen(tools_screen); }
void UITask::leaveTool() {
  if (_tool_from_home
#if FEAT_KID_MODE
      || (kidModeActive() && !kidScreenAllowed(tools_screen))
#endif
  ) gotoHomeScreen();
  else gotoToolsScreen();
}
void UITask::gotoBotScreen()       { setCurrScreen(bot_screen); }
void UITask::gotoNearbyScreen()    { setCurrScreen(nearby_screen); }

void UITask::pickAdminTarget() {
  setCurrScreen(nearby_screen);   // runs NearbyScreen::onShow()'s reset first
#if FEAT_KID_MODE
  if (curr != nearby_screen) return;
#endif
  ((NearbyScreen*)nearby_screen)->startPickAdminTarget();
}

void UITask::openAdminFor(const ContactInfo& ci, bool from_picker) {
  setCurrScreen(admin_screen);   // runs AdminScreen::onShow()'s reset first
#if FEAT_KID_MODE
  if (curr != admin_screen) return;
#endif
  ((AdminScreen*)admin_screen)->startFor(ci, from_picker);
}
bool UITask::openNodesMap() {
  setCurrScreen(nearby_screen);
#if FEAT_KID_MODE
  if (curr != nearby_screen) return false;
#endif
  return ((NearbyScreen*)nearby_screen)->openMap();
}
void UITask::openRouteFor(const uint8_t* pub_key) {
  setCurrScreen(nearby_screen);   // its onShow() reset first
#if FEAT_KID_MODE
  if (curr != nearby_screen) return;
#endif
  ((NearbyScreen*)nearby_screen)->openRoute(pub_key);
}
void UITask::gotoDashboardConfig() { setCurrScreen(dashboard_config); }
void UITask::gotoTrailScreen()     { setCurrScreen(trail_screen); }
void UITask::gotoCompassScreen()   { setCurrScreen(compass_screen); }
void UITask::gotoStatusScreen(uint8_t tab) {
  ((StatusScreen*)status_screen)->showTab(tab);
  setCurrScreen(status_screen);
}
void UITask::gotoRepeaterScreen()  { setCurrScreen(repeater_screen); }
void UITask::gotoClockTools()      { setCurrScreen(clock_tools); }
void UITask::gotoFlashlight()      { setCurrScreen(flashlight); }
#ifdef SOLO_HWTEST
void UITask::gotoHwTest()          { setCurrScreen(hwtest_screen); }

void UITask::hwtestLine(char* out, int n) {
  CayenneLPP lpp(160);
  { CardKBBusLock bus_lock; if (_sensors) _sensors->querySensors(TELEM_PERM_ENVIRONMENT, lpp); }   // shares the CardKB's bus
  char rest[72];
  if (_sensors) hwcheck::autoPart(rest, sizeof(rest), *_sensors, lpp.getBuffer(), lpp.getSize(),
                                  the_mesh.getDataStore(), getBattMilliVolts());
  else snprintf(rest, sizeof(rest), "-");
  const char* manual = hwcheck::manualRef();
  snprintf(out, n, "HW %s %s: %s %s", FIRMWARE_VERSION, board.getManufacturerName(),
           manual[0] ? manual : "keys ? light ? snd ? vib ? led ?", rest);
}

// `hwcheck`: the line, the automatic parts checked now ("?": Tools > Hardware
// test not run since the start).
bool UITask::hwtestCli(const char* cmd, char* reply, int n) {
  if (strcmp(cmd, "hwcheck") != 0) return false;
  char line[168];
  hwtestLine(line, sizeof(line));
  snprintf(reply, n, "> %s", line);
  return true;
}
#endif
void UITask::gotoGpioScreen() {
#if defined(PIN_GPIO1)
  setCurrScreen(gpio_screen);
#endif
}
void UITask::gotoLiveShareScreen() { setCurrScreen(live_share_screen); }
void UITask::gotoSosScreen()       { setCurrScreen(sos_screen); }

// ── Clock tools (engine in ui-core/ClockEngine.h) ───────────────────────────
// The melody (soundctl::MEL_ALARM) overrides mute (playMelody →
// buzzer.playForced); the ring auto-stops after ClockEngine::RING_MS if no key
// dismisses it (see loop()).

void UITask::wakeForAlarm() {
  if (_display != NULL) _display->turnOn();
  // Locked: the lock-screen blanking check (loop()) turns the display straight
  // back off once _lock_wake_until is in the past — which it always is by the
  // time an alarm fires. Hold the wake window open for the whole ring so the
  // lock screen (and its alert overlay) stays visible while ringing.
  if (_locked) _lock_wake_until = millis() + ClockEngine::RING_MS;
  _next_refresh = 0;   // draw the alert overlay immediately
}

void UITask::onAlarmChanged()                 { _core->clock.onAlarmChanged(); }
void UITask::startTimer(uint32_t duration_ms) { _core->clock.startTimer(duration_ms); }
void UITask::stopTimer()                      { _core->clock.stopTimer(); }
bool UITask::isTimerRunning() const           { return _core->clock.isTimerRunning(); }
uint32_t UITask::timerRemainingMs() const     { return _core->clock.timerRemainingMs(); }
bool UITask::isRinging() const                { return _core->clock.isRinging(); }
void UITask::dismissRing()                    { stopMelody(); _core->clock.dismissRing(); clearAlert(); }
void UITask::snoozeRing() {
  stopMelody();
  _core->clock.snooze();
  char text[32];
  textfit::fmt(text, sizeof(text), TR("Snoozed: %d min"), (int)_core->clock.snoozeMins());
  showAlert(text, 2500);
}

void UITask::tickCore() {
  _core->loop();
  drainCoreEvents();
  // Repeat the ring melody until dismissed or the ring window elapses.
  if (_core->clock.isRinging() && !isMelodyPlaying()) playMelody(soundctl::MEL_ALARM);
  tickSos();
}

// ── SOS (engine in ui-core/SosEngine.h) ─────────────────────────────────────
static const uint32_t SOS_HOLD_MS = 3000;    // Back held; the lock sequence is shorter (3 s for three presses) and uses Enter
static const uint32_t SOS_VIEW_MS = 30000;   // the status stays this long, then the display goes back to its usual rules

void UITask::openSosView(uint32_t ms) {
  if (_display) _display->turnOn();
  if (_unlock_kb) cancelUnlockPrompt();
  _sos_view_until = (millis() + ms) | 1;
  _next_refresh = 0;
}

void UITask::startSos(bool trial) {
  const bool replace = _core->sos.trial() && !trial;   // a real one doesn't wait for a trial
  if (!_core->sos.idle() && !replace) { openSosView(SOS_VIEW_MS); return; }
  if (!SosEngine::hasTargets(_node_prefs)) {
    if (_display) _display->turnOn();
    if (_locked) _lock_wake_until = millis() + 2000;
    showAlert(TR("SOS: no targets"), 2000);
    _next_refresh = 0;
    return;
  }
  _core->startSos(trial);
  _sos_left = 0;
  openSosView(SOS_VIEW_MS);
}

void UITask::onBackHeld() {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  if (_node_prefs && _node_prefs->sos_enabled) startSos();
  else if (!_core->sos.idle()) openSosView(SOS_VIEW_MS);
}

// Countdown: any key cancels it. After it, Back only hides the status: stopping
// takes a hold, so a pocket can't end a call for help.
void UITask::sosKey(char c) {
  const bool trial = _core->sos.trial();
  if (_core->sos.counting() || c == KEY_CONTEXT_MENU) {
    if (trial) showAlert(TR("SOS test ended"), 2000);
    else showAlert(_core->sos.counting() ? TR("SOS cancelled") : TR("SOS stopped"), 2000);
    if (_locked) _lock_wake_until = millis() + 2000;
    _core->stopSos();
    closeSosView();
  } else if (c == KEY_CANCEL) {
    closeSosView();
    if (trial) showAlert(TR("SOS test goes on"), 2500);   // Test SOS brings it back; Back held is a real one
    else showAlert(oneButtonUi() ? TR("Hold 5 s: SOS view") : TR("Hold Back: SOS view"), 2500);   // the way back, which was not obvious
  } else {
    openSosView(SOS_VIEW_MS);
  }
}

// A "shown for N seconds" deadline, set from the key or event that drew the frame,
// is past: counted from when that frame reached the glass, which on a colour
// e-ink is some 20 s later (frameLagMs()). Counted from the key, the screen went
// off, and a lockscreen blanked, before the user ever saw what they woke it for.
bool UITask::seenFor(unsigned long deadline) const {
  const uint32_t lag = _display ? _display->frameLagMs() : 0;
  return (int32_t)(millis() - (deadline + lag)) >= 0;
}

// begin() asks before _core exists: no SOS runs yet then. Reading through the null
// _core only went unnoticed on the nRF52 (address 0x3c1c is flash there); an ESP32
// faulted on it at every start (issue #58).
uint32_t UITask::autoOffMillis() const {
  const uint32_t ms = _node_prefs ? (uint32_t)_node_prefs->auto_off_secs * 1000UL : 0;
  return _core ? _core->sos.screenMs(ms) : ms;
}

int UITask::battPercent() {
  return _batt_mv ? battery::percent(_batt_mv, _node_prefs ? (int)_node_prefs->low_batt_mv : 0) : -1;
}

void UITask::onSosRunning(bool running) {
#ifdef PIN_BUZZER
  if (!_node_prefs) return;
  buzzer.setVolume(running ? 4 : _node_prefs->buzzer_volume);   // the countdown and the beep: to be heard, not to be polite
#endif
}

void UITask::sosSounds() {
  SosEngine& s = _core->sos;
  if (s.beepDue(millis())) playMelody(soundctl::MEL_SOS);
  if (s.counting()) {
    int left = s.secsLeft(millis());
    if (left != _sos_left) {   // a beep a second, past the buzzer's mute
      _sos_left = left;
      playMelody(soundctl::MEL_SOS_TICK);
      _next_refresh = 0;
    }
  }
}

void UITask::tickSos() {
  sosSounds();
  if (!_core->sos.counting() && sosViewOpen() && (_core->sos.idle() || (int32_t)(millis() - _sos_view_until) >= 0)) closeSosView();
}

void UITask::busyPump() {
#ifdef UI_SOUND_TASK
  if (_sound_mutex) return;   // the sound task has the whole frame
#endif
  if (!_core) return;
  sosSounds();
#ifdef PIN_BUZZER
  if (buzzer.isPlaying()) buzzer.loop();
#endif
}

#ifdef UI_SOUND_TASK
void UITask::soundTask(void* self) {
  UITask* t = (UITask*)self;
  SemaphoreHandle_t m = (SemaphoreHandle_t)t->_sound_mutex;
  for (;;) {
    if (t->_sound_bg_active && xSemaphoreTake(m, portMAX_DELAY) == pdTRUE) {
      if (t->_sound_bg_active) {   // re-check: the frame may have just ended
        t->sosSounds();
        if (t->buzzer.isPlaying()) t->buzzer.loop();
      }
      xSemaphoreGive(m);
    }
    vTaskDelay(ms2tick(5));
  }
}
#endif

// Like startCardKBCapture(): last in begin(), so a short heap costs the task
// (the buzzer then keeps time between frames only), never a screen.
void UITask::startSoundTask() {
#ifdef UI_SOUND_TASK
  SemaphoreHandle_t m = xSemaphoreCreateMutex();
  if (!m) return;
  _sound_mutex = (void*)m;   // before the task: it runs at once, above the loop
  if (xTaskCreate(&UITask::soundTask, "uisound", 384, this, TASK_PRIO_NORMAL, NULL) == pdPASS) return;
  _sound_mutex = nullptr;
  vSemaphoreDelete(m);
#endif
}

void UITask::setSoundBackground(bool on) {
#ifdef UI_SOUND_TASK
  if (!_sound_mutex) return;
  if (on) { _sound_bg_active = true; return; }
  SemaphoreHandle_t m = (SemaphoreHandle_t)_sound_mutex;
  xSemaphoreTake(m, portMAX_DELAY);   // a tick under way finishes first
  _sound_bg_active = false;
  xSemaphoreGive(m);
#else
  (void)on;
#endif
}

void UITask::drainCoreEvents() {
  UiEvent ev;
  while (_core->events.pop(ev)) {
    switch (ev.type) {
    case UiEventType::ClockAlert:
      wakeForAlarm();
      if (_core->clock.canSnooze()) {
        char text[sizeof(_alert)];
        textfit::fmt(text, sizeof(text), "%s\n%s\n%s", ev.text, oneButtonUi() ? TR("Click: snooze") : TR("Any key: snooze"),
                     oneButtonUi() ? TR("Hold: stop") : TR("Back: stop"));
        showAlert(text, ClockEngine::RING_MS);
      } else {
        showAlert(ev.text, ClockEngine::RING_MS);
      }
#if FEAT_KID_MODE
      _alert_is_alarm = true;
#endif
      playMelody(soundctl::MEL_ALARM);
      break;
    case UiEventType::ClockRingEnded:
      stopMelody();
      clearAlert();
      break;
    case UiEventType::LiveShareEnded:
      showAlert(TR("Live share ended"), 2500);
      break;
    case UiEventType::LocatorCrossed:
      showAlert(ev.text, 3000);
      if (!isBuzzerQuiet())
        playMelody(ev.flag ? soundctl::MEL_ARRIVE : soundctl::MEL_LEAVE);
      break;
    case UiEventType::LocatorBeep:
      playMelody(soundctl::MEL_TICK);
      break;
    case UiEventType::MessageArrived:
    case UiEventType::MessageStillUnread:
#if FEAT_KID_MODE
      if (ev.kind == UIEventType::channelMessage ? !the_mesh.kidChannelAllowed(ev.idx) : kidModeActive()) break;
#endif
      if (ev.type == UiEventType::MessageArrived) onMessageArrived(ev);
      else notifyMessage(ev);
      break;
    case UiEventType::AdvertHeard:
      notify(ev.flag ? UIEventType::advertReceivedFlood : UIEventType::advertReceivedZeroHop);
      break;
    case UiEventType::SosSent:
      if (ev.flag) { openSosView(SOS_VIEW_MS); playMelody(soundctl::MEL_ARRIVE); }
      _next_refresh = 0;
      break;
    case UiEventType::BatteryLow:
      showAlert(ev.text, 5000);
      if (!isBuzzerQuiet()) playMelody(soundctl::MEL_LOW);
      _next_refresh = 0;
      break;
    case UiEventType::SaveFailed:
      showAlert(TR("Not saved: storage full"), 5000);
      _next_refresh = 0;
      break;
    case UiEventType::RouteAlert:   // following a planned route: off it, back on, at the end
      showAlert(ev.text, 3000);
      if (!isBuzzerQuiet()) playMelody(ev.flag ? soundctl::MEL_ARRIVE : soundctl::MEL_LEAVE);
      _next_refresh = 0;
      break;
    case UiEventType::SosTrialOver:
      showAlert(TR("SOS test: no answer"), 5000);
      _next_refresh = 0;
      break;
    case UiEventType::SosHeard: {
      char text[48];
      textfit::fmt(text, sizeof(text), TR("SOS: %s"), ev.text);
      showAlert(text, 5000);
      _next_refresh = 0;
      break;
    }
    case UiEventType::SosEnded: {
      char text[48];
      textfit::fmt(text, sizeof(text), TR("SOS over: %s"), ev.text);
      showAlert(text, 4000);
      _next_refresh = 0;
      break;
    }
    case UiEventType::SosAcked:
      openSosView(SOS_VIEW_MS);
      playMelody(ev.flag ? soundctl::MEL_ALARM : soundctl::MEL_ARRIVE);
      break;
    default:
      break;
    }
  }
}

// Ringtone takes a slot argument that onShow() can't carry — pass it after the
// reset (setCurrScreen's onShow runs first, then this layers the slot on top).
void UITask::gotoRingtoneEditor(int slot) {
  setCurrScreen(ringtone_edit);
  ((RingtoneEditorScreen*)ringtone_edit)->selectSlot(slot);
}

// Map is a sub-view variant of the Trail screen: reset via onShow(), then
// switch into the map view.
void UITask::gotoMapScreen() {
  setCurrScreen(trail_screen);
  ((TrailScreen*)trail_screen)->showMapView();
}

void UITask::gotoLocatorScreen()    { setCurrScreen(locator_screen); }
void UITask::gotoAutoAdvertScreen() { setCurrScreen(auto_advert_screen); }
void UITask::gotoBatteryCurve() { setCurrScreen(batt_curve_screen); }

bool UITask::startPing(const uint8_t* pub_key) {
  return _core->ping.start(pub_key) == PingEngine::STARTED;
}
uint32_t UITask::pingTimeoutMs() const { return _core->ping.timeoutMs(); }
bool UITask::isPingActive() const { return _core->ping.isActive(); }
void UITask::getPingResult(int16_t& snr_out_x4, int16_t& snr_back_x4, uint32_t& rtt_ms) const {
  _core->ping.getResult(snr_out_x4, snr_back_x4, rtt_ms);
}
void UITask::clearPing() { _core->ping.clear(); }

void UITask::playMelody(const char* melody) {
#ifdef PIN_BUZZER
  buzzer.playForced(melody);
#endif
}

void UITask::stopMelody() {
#ifdef PIN_BUZZER
  buzzer.stop();
#endif
}

bool UITask::isMelodyPlaying() {
#ifdef PIN_BUZZER
  return buzzer.isPlaying();
#else
  return false;
#endif
}

void UITask::gotoMessagesScreen() {
  ((MessagesScreen*)messages_screen)->reset();
  setCurrScreen(messages_screen);
}

#if defined(SIMPSON)
void UITask::gotoBluetoothHomePage() {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  setCurrScreen(home);
  static_cast<HomeScreen*>(home)->showBluetoothPage();
  _next_refresh = 0;
}

void UITask::gotoGpsHomePage() {
#if FEAT_KID_MODE
  if (kidModeActive() && !kidScreenAllowed(status_screen)) return;
#endif
  setCurrScreen(home);
  static_cast<HomeScreen*>(home)->showGpsPage();
  _next_refresh = 0;
}
#endif

#ifdef SIM_PLATFORM
void UITask::simMessage(const char* text) {
  UiEvent ev = {};
  ev.type = UiEventType::MessageArrived;
  ev.kind = UIEventType::channelMessage;
  ev.idx = 0;
  textfit::copy(ev.text, sizeof(ev.text), text);
  onMessageArrived(ev);
}

// Sim tests: read and new messages (UiCore::simUnreadDemo), then channel 0
// (which 0) or the first chat contact (1) opened as from the list.
void UITask::simUnread(int which) {
  if (which < 0) { _core->simUnreadDemo(); return; }
  if (which == 0) { openChannelHistory(0); return; }
  for (int i = 0; i < the_mesh.getNumContacts(); i++) {
    ContactInfo c;
    if (the_mesh.getContactByIdx(MAX_ANON_CONTACTS + i, c) && c.type == ADV_TYPE_CHAT) { openContactDM(c); return; }
  }
}

// Sim tests: a GPS fix in Kraków and eight nodes around it, then Nodes.
void UITask::simNodes() {
  sim_location_provider().set(50.0614f, 19.9372f);
  static const struct { const char* name; float dla, dlo; uint8_t type; } N[] = {
    { "Kasia-T1", 0.012f, 0.020f, ADV_TYPE_CHAT },  { "Wawel rpt", -0.006f, -0.004f, ADV_TYPE_REPEATER },
    { "Kopiec", 0.004f, -0.045f, ADV_TYPE_REPEATER }, { "Tomek", 0.0005f, 0.0006f, ADV_TYPE_CHAT },
    { "Nowa Huta", 0.020f, 0.110f, ADV_TYPE_REPEATER }, { "Room Rynek", 0.0008f, 0.0004f, ADV_TYPE_ROOM },
    { "Ola", -0.030f, 0.015f, ADV_TYPE_CHAT },        { "Bielany", 0.000f, -0.080f, ADV_TYPE_REPEATER },
  };
  const uint32_t now = rtc_clock.getCurrentTime();
  for (int i = 0; i < (int)(sizeof(N) / sizeof(N[0])); i++) {
    uint8_t key[PUB_KEY_SIZE];
    for (int k = 0; k < PUB_KEY_SIZE; k++) key[k] = (uint8_t)(0x5A ^ (i * 37 + k * 11));
    the_mesh.addDiscoveredContact(key, N[i].name, N[i].type);
    if (ContactInfo* c = the_mesh.lookupContactByPubKey(key, PUB_KEY_SIZE)) {
      c->gps_lat = (int32_t)((50.0614f + N[i].dla) * 1e6f);
      c->gps_lon = (int32_t)((19.9372f + N[i].dlo) * 1e6f);
      c->lastmod = now - i * 600;
    }
  }
  setCurrScreen(nearby_screen);
}

// Sim tests: a walked trail ending at the GPS fix of simNodes(), and two
// waypoints beside it, for the maps.
void UITask::simNavWaypoint(int row) {
  setCurrScreen(trail_screen);
  ((TrailScreen*)trail_screen)->simWaypointNav(row);
}

void UITask::simTrail() {
  TrailStore& tr = _core->trail.store();
  const uint32_t now = rtc_clock.getCurrentTime();
  for (int i = 0; i <= 12; i++) {
    const float f = (12 - i) / 12.0f;
    tr.addPoint((int32_t)((50.0614f - 0.010f * f + 0.002f * (i % 3)) * 1e6f),
                (int32_t)((19.9372f - 0.018f * f * f) * 1e6f), now - (12 - i) * 60, 1);
  }
  waypoints().add((int32_t)(50.0560f * 1e6f), (int32_t)(19.9250f * 1e6f), now, "Car");
  waypoints().add((int32_t)(50.0680f * 1e6f), (int32_t)(19.9600f * 1e6f), now, "Hut");
}

// Sim tests: a planned route, an L of 2 km from the simNodes() fix east and
// then north, written as an upload would (PlannedRoute.h), and followed.
void UITask::simRoute(int what) {
#if FEAT_ROUTES
  if (what == 0) {
    PlannedRoutes up;
    const int N = 21;
    if (!up.begin(0, N, 0, "Test loop")) return;
    for (int i = 0; i < N; i++) {
      float la = 50.0614f, lo = 19.9372f;
      if (i <= 10) lo += 0.0014f * i;                       // ~100 m a step east
      else { lo += 0.014f; la += 0.0009f * (i - 10); }      // then ~100 m a step north
      up.add((int32_t)(la * 1e6f), (int32_t)(lo * 1e6f), ROUTE_ELE_NONE);
    }
    if (!up.finish()) return;
    _core->guide.start(0, false);
    what = 2;
  } else if (what == 4) {   // a loop: round a square, ending 15 m short of the start
    PlannedRoutes up;
    const int N = 41;
    if (!up.begin(1, N, 0, "Test ring")) return;
    for (int i = 0; i < N; i++) {
      float la = 50.0614f, lo = 19.9372f;
      if (i <= 10)      lo += 0.0014f * i;
      else if (i <= 20) { lo += 0.014f; la += 0.0009f * (i - 10); }
      else if (i <= 30) { lo += 0.014f - 0.0014f * (i - 20); la += 0.009f; }
      else              la += 0.009f - 0.0009f * (i - 30);
      if (i == N - 1) lo -= 0.0002f;   // 15 m west of the start
      up.add((int32_t)(la * 1e6f), (int32_t)(lo * 1e6f), ROUTE_ELE_NONE);
    }
    if (!up.finish()) return;
    _core->guide.start(1, false);
    what = 2;
  } else if (what == 5) {   // Track back along simTrail()'s trail
    if (!_core->startTrackBack()) return;
    what = 2;
  }
  if (what == 6) { gotoCompassScreen(); _next_refresh = 0; return; }
  if (what == 8) { gotoLocatorScreen(); _next_refresh = 0; return; }
  if (what == 9) { gotoBatteryCurve(); _next_refresh = 0; return; }   // Settings > System > Battery curve
  if (what == 7) { gotoHomeScreen(); static_cast<HomeScreen*>(home)->showMapPage(); _next_refresh = 0; return; }
  setCurrScreen(trail_screen);
  if (what == 3) ((TrailScreen*)trail_screen)->showMapView();
  else ((TrailScreen*)trail_screen)->simRoutes(what == 2);
  _next_refresh = 0;
#else
  (void)what;
#endif
}

void UITask::simDisplay(bool on) {
  if (!_display) return;
  if (on) _display->turnOn(); else _display->turnOff();
  _next_refresh = 0;
}

void UITask::simCompose(const char* text) {
  gotoMessagesScreen();
  ((MessagesScreen*)messages_screen)->simCompose(text);
}
#endif

void UITask::openContactDM(const ContactInfo& ci) {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  ((MessagesScreen*)messages_screen)->reset();
  ((MessagesScreen*)messages_screen)->enterDM(ci);
  setCurrScreen(messages_screen);
}

void UITask::openChannelHistory(uint8_t channel_idx) {
#if FEAT_KID_MODE
  if (kidModeActive() && !the_mesh.kidChannelAllowed(channel_idx)) return;
#endif
  ((MessagesScreen*)messages_screen)->reset();
  ((MessagesScreen*)messages_screen)->enterChannel(channel_idx);
  setCurrScreen(messages_screen);
}

void UITask::openRoomServer(const ContactInfo& ci) {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  ((MessagesScreen*)messages_screen)->reset();
  ((MessagesScreen*)messages_screen)->enterRoom(ci);
  setCurrScreen(messages_screen);
}

void UITask::shareToMessage(const char* text) {
  ((MessagesScreen*)messages_screen)->startShare(text);
  setCurrScreen(messages_screen);
}

void UITask::pickLocShareTarget() {
  ((MessagesScreen*)messages_screen)->startPickTarget();
  setCurrScreen(messages_screen);
}

void UITask::pickSosContact(int slot) {
  ((MessagesScreen*)messages_screen)->startPickSos(slot);
  setCurrScreen(messages_screen);
}

void UITask::pickFavouriteTarget(int slot) {
  ((MessagesScreen*)messages_screen)->startPickFavourite(slot);
  setCurrScreen(messages_screen);
}

void UITask::pickBotChannelTarget() {
  ((MessagesScreen*)messages_screen)->startPickBotChannel();
  setCurrScreen(messages_screen);
}

void UITask::pickBotRoomTarget() {
  ((MessagesScreen*)messages_screen)->startPickBotRoom();
  setCurrScreen(messages_screen);
}

// ── UI Core wiring ──────────────────────────────────────────────────────────
MyMesh::Listener* UITask::meshListener() { return _core; }

// On screen: a conversation left open under the lock or a dark display isn't read.
bool UITask::messagesInView() const {
  return curr == messages_screen && _display && _display->isOn() && !_locked;
}
bool UITask::isViewingChannel(uint8_t channel_idx) {
  return messagesInView() && ((MessagesScreen*)messages_screen)->isViewingChannel(channel_idx);
}
bool UITask::isViewingDM(const uint8_t* pub_key) {
  return messagesInView() && ((MessagesScreen*)messages_screen)->isViewingDM(pub_key);
}
void UITask::onViewedHistoryGrew(bool channel) {
  ((MessagesScreen*)messages_screen)->onViewedHistoryGrew(channel);
}

int  UITask::getMsgCount() const        { return _core->msgCount(); }
int  UITask::getRoomUnreadCount() const { return _core->roomUnread(); }
void UITask::clearRoomUnread()          { _core->clearRoomUnread(); }

int UITask::getChannelUnreadCount() const {
#if FEAT_KID_MODE
  if (kidModeActive()) return _core->kidUnreadTotal();
#endif
  return ((MessagesScreen*)messages_screen)->getTotalChannelUnread();
}

uint8_t UITask::getChannelUnread(uint8_t channel_idx) const {
  return ((MessagesScreen*)messages_screen)->chUnread(channel_idx);
}

bool UITask::getChannelUnreadOverflow(uint8_t channel_idx) const {
  return ((MessagesScreen*)messages_screen)->chUnreadOverflow(channel_idx);
}

bool UITask::getAnyChannelUnreadOverflow() const {
#if FEAT_KID_MODE
  if (kidModeActive()) {
    const int ch = the_mesh.kidAllowedChannel();
    return _core->history.chUnread(ch) > 0 && _core->history.chUnreadOverflow(ch);
  }
#endif
  return ((MessagesScreen*)messages_screen)->anyChannelUnreadOverflow();
}

bool UITask::getAnyUnreadOverflow() const {
  return getAnyChannelUnreadOverflow() || getAnyDMUnreadOverflow();
}

void UITask::onRoomLoginResult(const uint8_t* pub_key, bool success, uint8_t permissions) {
  // Admin logins are answered to the Core's AdminSession; what reaches here is
  // MessagesScreen's room login.
  ((MessagesScreen*)messages_screen)->onRoomLoginResult(pub_key, success, permissions);
  // Unlike the keypress-driven showAlert() calls elsewhere, this fires from a
  // background mesh response with no keypress to schedule a redraw — without
  // forcing one, the alert's short expiry can lapse before the next scheduled
  // refresh ever draws it.
  _next_refresh = 0;
}

void UITask::onAdminStateChanged() {
  _next_refresh = 0;   // same reasoning as onRoomLoginResult above
}

int UITask::getDMUnreadTotal() const { return _core->dmUnreadTotal(); }
uint8_t UITask::getDMUnread(const uint8_t* pub_key) const { return _core->dmUnread(pub_key); }
bool UITask::getDMUnreadOverflow(const uint8_t* pub_key) const { return _core->dmUnreadOverflow(pub_key); }
bool UITask::getAnyDMUnreadOverflow() const { return _core->anyDMUnreadOverflow(); }
void UITask::clearDMUnread(const uint8_t* pub_key) { _core->clearDMUnread(pub_key); }
void UITask::clearAllDMUnread() { _core->clearAllDMUnread(); }

void UITask::showAlert(const char* text, int duration_millis) {
  textfit::copy(_alert, sizeof(_alert), text);
  _alert_seq++;
  if (!alertShowing() || _alert_badge) _alert_t0 = millis();   // a banner already down only changes its text
  _alert_badge = false;
#if FEAT_KID_MODE
  _alert_is_alarm = false;
#endif
  _alert_expiry = (millis() + duration_millis) | 1;   // 0 means none
}

void UITask::notify(UIEventType t) {
#if defined(PIN_BUZZER)
if (soundctl::buzzing(buzzer)) {   // a bot !buzz plays on: this one's overrides dropped
  _last_notif_dm_valid = false;
  _last_notif_ch_idx = -1;
} else {
  SoundNotifier(buzzer, _node_prefs, _notif_mel_buf, sizeof(_notif_mel_buf))
    .play(t, _last_notif_dm_valid, _last_notif_dm_prefix, _last_notif_ch_idx);
}
#endif

#ifdef PIN_VIBRATION
  // Trigger vibration for all UI events except none
  if (t != UIEventType::none) {
    vibration.trigger();
  }
#endif
}


// Incoming message (UiEventType::MessageArrived, filed by the Core already):
// alert overlay, wake the display, and the per-contact / per-channel sound.
void UITask::onMessageArrived(const UiEvent& ev) {
  // No toast when the message lands in the thread that is open on screen:
  // it already shows up there, and the box would only cover it.
  bool in_view = curr == messages_screen && _display && _display->isOn() && !_locked &&
                 ((ev.kind == UIEventType::contactMessage && ev.flag && isViewingDM(ev.key)) ||
                  (ev.kind == UIEventType::channelMessage && ev.idx >= 0 && isViewingChannel((uint8_t)ev.idx)));
  const uint8_t style = _node_prefs ? _node_prefs->msg_alert : NodePrefs::MSG_ALERT_NORMAL;
  if (!in_view && style == NodePrefs::MSG_ALERT_COMPACT) {
    // The envelope counts the run: each message adds one and blinks it again.
    _alert_count = alertShowing() && _alert_badge ? _alert_count + 1 : 1;
    _alert_badge = true;
#if FEAT_KID_MODE
    _alert_is_alarm = false;
#endif
    _alert_t0 = millis();
    _alert_expiry = (millis() + BADGE_MS) | 1;
  } else if (!in_view && style == NodePrefs::MSG_ALERT_NORMAL) {
    char alert_buf[80];
    int cut = (int)mesh::validUtf8PrefixLength(ev.text, 20);   // never half a letter
    textfit::fmt(alert_buf, sizeof(alert_buf), TR("Msg: %.*s"), cut, ev.text);
    showAlert(alert_buf, 2000);
  }

  if (_display != NULL && !_locked) {
    bool wake_disabled = _node_prefs && (!_node_prefs->msg_wake || inQuietHours(*_node_prefs, rtc_clock.getCurrentTime()));
    if (!wake_disabled && !_display->isOn() && !isClientConnected()) {   // wake for the msg unless an app (BLE/USB) is already showing it, or the user disabled msg-wake
      _display->turnOn();
    }
    if (_display->isOn()) {
      uint32_t aoff = autoOffMillis();
      if (aoff > 0) _auto_off = millis() + aoff;
      _next_refresh = 0;
    }
  }
  notifyMessage(ev);
}

// The sound of the message's own conversation.
void UITask::notifyMessage(const UiEvent& ev) {
  if (ev.kind == UIEventType::contactMessage && ev.flag) {
    memcpy(_last_notif_dm_prefix, ev.key, 4);
    _last_notif_dm_valid = true;
  }
  if (ev.kind == UIEventType::channelMessage) _last_notif_ch_idx = ev.idx;
  notify(ev.kind);
}

void UITask::userLedHandler() {
#ifdef PIN_STATUS_LED
#ifdef SOLO_HWTEST
  if (_hwtest_led) return;   // Tools > Hardware test blinks it
#endif
  unsigned long cur_time = millis();
  if (cur_time > next_led_change) {
    if (led_state == 0) {
      led_state = 1;
      if (_core->msgCount() > 0) {
        last_led_increment = LED_ON_MSG_MILLIS;
      } else {
        last_led_increment = LED_ON_MILLIS;
      }
      next_led_change = cur_time + last_led_increment;
    } else {
      led_state = 0;
      next_led_change = cur_time + LED_CYCLE_MILLIS - last_led_increment;
    }
    digitalWrite(PIN_STATUS_LED, led_state == LED_STATE_ON);
  }
#endif
}

// The alert as a banner over the top edge: it slides down, stays, slides back
// up (e-ink just appears and goes), so what is on screen below it stays
// readable. Text wraps to up to three lines inside the banner. Uses the shared
// wrap scratch (s_wrap_*): one render path, one thread.
void UITask::renderAlertOverlay() {
  if (_alert_badge) { renderMsgBadge(); return; }
  _display->setTextSize(1);
  const int lh    = _display->getLineHeight();
  const int pad   = 3;
  const int W     = _display->width();
  _display->translateUTF8ToBlocks(s_wrap_trans, _alert, sizeof(s_wrap_trans));
  int nl = FullscreenMsgView::wrapLines(*_display, s_wrap_trans, W - pad * 2 - 2, s_wrap_lines, 3);
  if (nl < 1) nl = 1;
  const int h = nl * lh + pad * 2;
  // How far down it is, in percent: eased out over MOVE ms in and out.
  const int MOVE = 150;
  int k = 100;
  if (!_display->isEink()) {
    const int el = (int)(millis() - _alert_t0), rem = (int)(_alert_expiry - millis());
    if (el < MOVE) k = el * 100 / MOVE;
    if (rem < MOVE && rem * 100 / MOVE < k) k = rem * 100 / MOVE;
    if (k < 0) k = 0;
    k = 100 - (100 - k) * (100 - k) / 100;
  }
  const int y = -h + h * k / 100;
  _display->setColor(UIColor::window_bkg);
  _display->fillRect(0, y, W, h);
  _display->setColor(UIColor::primary_txt);
  _display->drawRect(0, y, W, h);
  for (int i = 0; i < nl; i++)
    _display->drawTextCentered(W / 2, y + pad + i * lh, s_wrap_lines[i]);
}

// Settings > Message alert Compact: an envelope and how many messages came. On
// Home it sits among the status icons (HomeScreen::renderBatteryIndicator);
// it blinks for a while after each one (not on e-ink), then holds till it goes.
void UITask::renderMsgBadge() {
  if (_badge_in_bar) return;   // among the Home status icons already
  // Elsewhere in the header's line, at its right, clear of the line under it.
  DisplayDriver& d = *_display;
  const int s = miniIconScale(d), h = d.headerH() - d.sepH(), w = mailCountWidth(d, _alert_count);
  const int x = d.width() - w - 2 * s;
  d.setColor(UIColor::window_bkg);
  d.fillRect(x - 2 * s, 0, w + 4 * s, h);
  d.setColor(UIColor::primary_txt);
  if (msgBadgeLit()) drawMailCount(d, x, 0, h, _alert_count);
}

// An SOS running behind whatever is showing: repeats go out and the GPS stays on
// until it's ended, so it mustn't be forgotten. In the header: at its left, clear
// of the centred title, and on Home in the middle, between the clock and the icons.
void UITask::renderSosBadge() {
  DisplayDriver& d = *_display;
  d.setTextSize(1);
  const char* const text = _core->sos.trial() ? TR("TEST") : TR("SOS");
  const int pad = d.pixelScale(), w = d.getTextWidth(text) + 2 * pad, h = d.getLineHeight();   // Home has its page icons under the bar
  const int x = (curr == home || _locked) ? (d.width() - w) / 2 : 0;
  d.setColor(UIColor::primary_txt);
  d.fillRect(x, 0, w, h);
  d.setColor(UIColor::window_bkg);
  d.setCursor(x + pad, 0);
  d.print(text);
  d.setColor(UIColor::primary_txt);
}

#if FEAT_KID_MODE
bool UITask::kidScreenAllowed(UIScreen* c) const {
  if (c == splash || c == home || c == messages_screen || c == settings) return true;
  const uint16_t mask = (_node_prefs && _node_prefs->home_pages_mask) ? _node_prefs->home_pages_mask : NodePrefs::HP_ALL;
  const uint16_t need =
    (c == status_screen) ? (NodePrefs::HP_RADIO | NodePrefs::HP_GPS | NodePrefs::HP_SENSORS) :
    (c == trail_screen)  ? (NodePrefs::HP_MAP | NodePrefs::HP_TOOLS) :
    (c == tools_screen || c == compass_screen || c == clock_tools) ? NodePrefs::HP_TOOLS : 0;
  return (mask & need) != 0;
}

#if defined(EINK_DISPLAY_MODEL) || defined(Vision_Master_E213) || defined(Vision_Master_E290) || defined(HELTEC_WIRELESS_PAPER)
void UITask::wakeEink() {
  if (!_display || !_display->isEink()) return;
  const bool was_on = _display->isOn();
  _display->noteInput();
  if (!was_on) _display->turnOn();
  if (_locked) {
    const unsigned long until = millis() + 2000;
    if (!was_on || (int32_t)(until - _lock_wake_until) > 0) _lock_wake_until = until;
  } else {
    uint32_t aoff = autoOffMillis();
    if (aoff > 0) _auto_off = millis() + aoff;
  }
}
#endif

__attribute__((noinline)) void UITask::clearPinBuf() {
  kidmode::scrub(_kb.buf, sizeof(_kb.buf));
  _kb.len = 0;
  _kb.cursor_pos = 0;
}

void UITask::onKidModeChanged(bool on) {
  if (_unlock_kb && (on || _unlock_for_kid)) cancelUnlockPrompt();
  if (on) {
    _kq_head = _kq_tail = 0;
    _kb.beginFrame();
    _kb.pin_mode = false;
    clearPinBuf();
    closeSosView();
    if (!isRinging()) stopMelody();
    if (!isRinging() || !_alert_is_alarm) {
      clearAlert();
      _alert_badge = false;
    }
    if (settings) static_cast<SettingsScreen*>(settings)->cancelSubmodes();
    if (messages_screen) static_cast<MessagesScreen*>(messages_screen)->reset();
    if (home) static_cast<HomeScreen*>(home)->showClockPage();
    syncLockToHome();
    setCurrScreen(home);
    wakeEink();
  } else if (_display && !_display->isOn() && !_locked && passwordLockEnabled()) {
    _locked = true;
    _lock_wake_until = 0;
    syncLockToHome();
  }
  _next_refresh = 0;
}
#endif

void UITask::setCurrScreen(UIScreen* c) {
  // Fail safe on a null target: a screen pointer left uninitialised (member
  // declared + navigator wired, but the `new XScreen()` line forgotten in
  // begin()) stays nullptr thanks to the in-class initialisers. Bail here so
  // that mistake is an inert no-op instead of a null deref in render()/poll().
  if (!c) return;
#if FEAT_KID_MODE
  if (kidModeActive() && !kidScreenAllowed(c)) {
    showAlert(TR("Kid mode"), 800);
    return;
  }
#endif
  if (flashlight && curr == flashlight && c != flashlight) applyBrightness();   // its full brightness goes with it
#if FEAT_KID_MODE
  if (settings && curr == settings && c != settings) ((SettingsScreen*)settings)->cancelPinSetup();
#endif
  curr = c;
  _ob_edit = false;     // a value being edited stays with its screen
  c->onShow();          // central per-visit reset hook (see UIScreen::onShow)
  _next_refresh = 0;
}

void UITask::syncLockToHome() {
  // Lock/unlock switches the home screen's page to LOCK (or back)
  if (home) static_cast<HomeScreen*>(home)->setLocked(_locked);
}

bool UITask::passwordLockEnabled() const {
  return _node_prefs && screenlock::isSet(*_node_prefs);
}

void UITask::setNodeLockPassword(const char* plain) {
  if (_node_prefs) screenlock::set(*_node_prefs, plain, the_mesh.getRNG());
}

void UITask::beginUnlockPrompt() {
  if (!_kb_held) _kb_held = new (std::nothrow) KeyboardWidget(_kb);
  _unlock_kb = true; // Track that keyboard is visible and is waiting for input
  _kb.beginPin("", KeyboardWidget::PIN_MAX_LEN, true, TR("PIN")); // masked
  _kb.clearPlaceholders();
#if FEAT_KID_MODE
  if (_unlock_for_kid && _display && !_display->isOn()) _display->turnOn();
  _lock_wake_until = millis() + (_unlock_for_kid ? 15000 : 5000);
#else
  _lock_wake_until = millis() + 5000; // keep the display on while typing
#endif
  _next_refresh = 0;
}

void UITask::endUnlockPrompt() {
  _unlock_kb = false;
  _kq_head = _kq_tail = 0;
#if FEAT_KID_MODE
  _unlock_for_kid = false;
  kidmode::scrub(_kb.buf, sizeof(_kb.buf));   // scrub the PIN
#else
  memset(_kb.buf, 0, sizeof(_kb.buf));   // the PIN
#endif
  if (_kb_held) {
    _kb_held->input_mode_hint = _kb.input_mode_hint;   // the keypad's mode may have changed meanwhile
    _kb_held->hide_keyboard_grid = _kb.hide_keyboard_grid;
    _kb_held->one_button = _kb.one_button;
    _kb = *_kb_held;
#if FEAT_KID_MODE
    kidmode::scrub(_kb_held->buf, sizeof(_kb_held->buf));
#endif
    delete _kb_held;
    _kb_held = nullptr;
  } else {   // no room to hold it
    _kb.pin_mode = false;
    _kb.len = 0;
    _kb.cursor_pos = 0;
  }
}

void UITask::cancelUnlockPrompt() {
  endUnlockPrompt();
  _next_refresh = 0;
}

void UITask::handleUnlockKey(char c) {
  auto res = _kb.handleInput(c);
  if (res == KeyboardWidget::DONE) { // Process input on submit
    const bool blocked = _pin_tries.blocked();
    if (!blocked && _node_prefs && screenlock::check(*_node_prefs, _kb.buf)) {
      // Match: Unlock
      _pin_tries.ok();
#if FEAT_KID_MODE
      const bool for_kid = _unlock_for_kid;
#endif
      endUnlockPrompt();
      uint32_t aoff = autoOffMillis();
      if (aoff > 0) _auto_off = millis() + aoff;
#if FEAT_KID_MODE
      if (for_kid) {
        _core->setKidMode(false);
        showAlert(TR("Kid mode off"), 1200);
        return;
      }
#endif
      _locked = false;
      if (_display && !_display->isOn()) _display->turnOn();
      syncLockToHome();
    } else {
      // Blocked or invalid: clear input and reset keyboard; TRIES misses pause the entry
      char msg[32];
      if (blocked) textfit::fmt(msg, sizeof(msg), TR("Wait %lu s"), (unsigned long)_pin_tries.secondsLeft());
      else if (_pin_tries.miss()) textfit::fmt(msg, sizeof(msg), TR("Wait %lu s"), (unsigned long)(screenlock::PAUSE_MS / 1000));
      else textfit::fmt(msg, sizeof(msg), TR("Wrong PIN, %u left"), (unsigned)_pin_tries.left());
      showAlert(msg, 1200);
#if FEAT_KID_MODE
      clearPinBuf();
#else
      _kb.buf[0] = '\0';
      _kb.len = 0;
      _kb.cursor_pos = 0;
#endif
      _kb.page = _kb.row = _kb.col = 0;
      _kb.strip_sel = 0;   // the lock's wheel back on 0
      _kb.caps = _kb.caps_lock = false;
      _next_refresh = 0;
    }
  } else if (res == KeyboardWidget::CANCELLED) {
    cancelUnlockPrompt();
  }
#if FEAT_KID_MODE
  _lock_wake_until = millis() + (_unlock_for_kid ? 15000 : 5000);
#else
  _lock_wake_until = millis() + 5000; // keep the display on while typing
#endif
}

void UITask::toggleLock() {
  if (_unlock_kb) {
    cancelUnlockPrompt();
    return;
  }
  if (_locked) {
#if FEAT_KID_MODE
    if (passwordLockEnabled() && !kidModeActive()) { // Prompt for password
#else
    if (passwordLockEnabled()) { // Prompt for password
#endif
      beginUnlockPrompt();
    } else {                     // ...or unlock instantly
      _locked = false;
      if (_display && !_display->isOn()) _display->turnOn();
      uint32_t aoff = autoOffMillis();
      if (aoff > 0) _auto_off = millis() + aoff;
    }
  } else { // Device is currently unlocked -> lock it
#if FEAT_KID_MODE
    if (settings) ((SettingsScreen*)settings)->cancelPinSetup();
#endif
    _locked = true;
    _lock_wake_until = millis() + 2000; // Briefly show lockscreen before blanking
  }
  syncLockToHome();
  _next_refresh = 0;
}

bool UITask::savePrefsIfDirty(bool& dirty) {
  if (!dirty) return false;
  the_mesh.savePrefs();
  dirty = false;
  return true;
}

/*
  hardware-agnostic pre-shutdown activity should be done here
*/
void UITask::shutdown(bool restart){
  // The screens that edit NodePrefs save on their way out (savePrefsIfDirty());
  // a power-off or restart with one still open would lose the change.
  // Unconditional: unchanged prefs write the same bytes.
  saveBeforeShutdown();

  // Auto-save the live GPS trail if enabled (covers low-battery auto-shutdown).
  _core->trail.onShutdown();
#ifdef HIST_FLASH
  _core->history_log.onShutdown();
#endif
#if BATT_LEARN
  if (!restart) _core->battLearnOnPowerOff();   // a restart keeps the run, to go on
#endif

  #ifdef PIN_BUZZER
  /* note: we have a choice here -
     we can do a blocking buzzer.loop() with non-deterministic consequences
     or we can set a flag and delay the shutdown for a couple of seconds
     while a non-blocking buzzer.loop() plays out in UITask::loop()
  */
  buzzer.shutdown();
#ifdef SIM_PLATFORM
  // The sim runs single-threaded on the browser's main JS thread (no real
  // hardware to actually shut down) -- up to 2.5s of a real, synchronous
  // busy-wait here blocks that thread and freezes the whole page for the
  // duration, same class of issue as the low-battery pre-shutdown pause
  // skipped below. Skip the wait entirely in the sim.
#else
  uint32_t buzzer_timer = millis(); // fail-safe shutdown
  while (buzzer.isPlaying() && (millis() - buzzer_timer) < 2500)
    buzzer.loop();
#endif

  #endif // PIN_BUZZER

  powerDown(restart, _display, _sensors);
}

bool UITask::isButtonPressed() const {
#ifdef PIN_USER_BTN
  return user_btn.isPressed();
#else
  return false;
#endif
}

void UITask::enqueueKey(char c) {
  if (c == 0) return;
  uint8_t next = (_kq_head + 1) % KEY_QUEUE_SIZE;
  if (next == _kq_tail) return;  // full: drop newest rather than clobber unprocessed keys
  _key_queue[_kq_head] = c;
  _kq_head = next;
}

#if defined(SIM_PLATFORM) && defined(__EMSCRIPTEN__)
void UITask::injectSimKey(char c) {
  enqueueKey(checkDisplayOn(c));
}

void UITask::injectSimKeyLongPress(char c) {
  enqueueKey(handleLongPress(c));
}

// Called directly from a host HTML page's JS (button onclick / keydown
// listener) -- e.g. `Module._sim_enqueue_key(keyCode)` -- to drive the real
// on-device menu. `c` is one of the KEY_* codes in src/helpers/ui/
// UIScreen.h (KEY_UP/DOWN/LEFT/RIGHT/ENTER/CANCEL/NEXT/PREV/SELECT), the
// exact same values the native build's stdin-poll branch above already
// enqueues -- so the host page owns key-mapping (arrow keys, on-screen
// D-pad buttons, whatever), not this function.
extern "C" EMSCRIPTEN_KEEPALIVE void sim_enqueue_key(char c) {
  if (g_sim_ui_task_for_js) g_sim_ui_task_for_js->injectSimKey(c);
}

// Sim tests: a channel post's keyboard, holding `text`.
extern "C" EMSCRIPTEN_KEEPALIVE void sim_compose(const char* text) {
  if (g_sim_ui_task_for_js) g_sim_ui_task_for_js->simCompose(text);
}

// Sim tests: -1 files read and new messages, 0 opens channel 0, 1 the first DM.
extern "C" EMSCRIPTEN_KEEPALIVE void sim_unread(int which) {
  if (g_sim_ui_task_for_js) g_sim_ui_task_for_js->simUnread(which);
}

extern "C" EMSCRIPTEN_KEEPALIVE void sim_nodes() {
  if (g_sim_ui_task_for_js) g_sim_ui_task_for_js->simNodes();
}

extern "C" EMSCRIPTEN_KEEPALIVE void sim_nav_waypoint(int row) {
  if (g_sim_ui_task_for_js) g_sim_ui_task_for_js->simNavWaypoint(row);
}

extern "C" EMSCRIPTEN_KEEPALIVE void sim_trail() {
  if (g_sim_ui_task_for_js) g_sim_ui_task_for_js->simTrail();
}

extern "C" EMSCRIPTEN_KEEPALIVE void sim_route(int what) {
  if (g_sim_ui_task_for_js) g_sim_ui_task_for_js->simRoute(what);
}

// Sim tests: the guide's state as JSON.
extern "C" EMSCRIPTEN_KEEPALIVE const char* sim_route_info() {
  static char out[160];
#if FEAT_ROUTES
  if (!g_sim_ui_task_for_js) return "{}";
  const RouteGuide& g = g_sim_ui_task_for_js->core().guide;
  int32_t la = 0, lo = 0;
  bool t = g.target(la, lo);
  snprintf(out, sizeof(out), "{\"state\":%d,\"slot\":%d,\"left\":%lu,\"off\":%lu,\"placed\":%d,\"tlat\":%ld,\"tlon\":%ld,\"t\":%d}",
           (int)g.state(), g.slot(), (unsigned long)g.remainingM(), (unsigned long)g.offM(), g.placed() ? 1 : 0,
           (long)la, (long)lo, t ? 1 : 0);
#else
  snprintf(out, sizeof(out), "{}");
#endif
  return out;
}

// Sim tests: the display off (0) or on (1), as the auto-off and a key press do.
extern "C" EMSCRIPTEN_KEEPALIVE void sim_display(int on) {
  if (g_sim_ui_task_for_js) g_sim_ui_task_for_js->simDisplay(on != 0);
}

// Sim tests: a channel message arrives, alerted in Settings > Message alert's
// style (0 Normal, 1 Compact, 2 Off).
extern "C" EMSCRIPTEN_KEEPALIVE void sim_message(const char* text, int style) {
  if (!g_sim_ui_task_for_js) return;
  if (NodePrefs* p = g_sim_ui_task_for_js->getNodePrefs()) p->msg_alert = (uint8_t)style;
  g_sim_ui_task_for_js->simMessage(text);
}

// Long-press counterpart -- the host page's own press-and-hold timer (see
// web/index.html/mesh.html) calls this instead of sim_enqueue_key() once a
// button/key has been held past the same ~1000ms threshold every real
// board's MomentaryButton uses. Real hardware never gets both a short-press
// AND a long-press event for the same physical press (MomentaryButton fires
// one or the other), so the host page's timer must do the same: fire this
// on hold-past-threshold and suppress the plain click that would otherwise
// follow on release.
extern "C" EMSCRIPTEN_KEEPALIVE void sim_enqueue_key_longpress(char c) {
  if (g_sim_ui_task_for_js) g_sim_ui_task_for_js->injectSimKeyLongPress(c);
}

// Sim tests: lock the screen (as Power > Lock screen; the PIN, if set, unlocks it).
extern "C" EMSCRIPTEN_KEEPALIVE void sim_lock() {
  if (g_sim_ui_task_for_js) g_sim_ui_task_for_js->simLock();
}

// Sim tests: the Ringtone editor on melody 1 (as Tools > Ringtone).
extern "C" EMSCRIPTEN_KEEPALIVE void sim_ringtone() {
  if (g_sim_ui_task_for_js) g_sim_ui_task_for_js->gotoRingtoneEditor(0);
}

// A one-button board: the page's button pressed (1) / let go (0). The gestures
// are timed by the firmware's own OneButton, as on a bare Heltec.
extern "C" EMSCRIPTEN_KEEPALIVE void sim_button(int down) {
  if (g_sim_ui_task_for_js) g_sim_ui_task_for_js->injectSimButton(down != 0);
}

#ifdef PIN_BUZZER
// Polled by the host page every ~20ms (see web/index.html/mesh.html) to
// drive a Web Audio oscillator standing in for the real piezo buzzer --
// genericBuzzer's own #ifdef SIM_PLATFORM branch (src/helpers/ui/buzzer.cpp)
// tracks (is a note sounding, at what frequency) instead of touching real
// PWM/timer hardware; these two exports are just the read side of that.
extern "C" EMSCRIPTEN_KEEPALIVE int sim_buzzer_is_playing() {
  return (g_sim_ui_task_for_js && g_sim_ui_task_for_js->isBuzzerPlaying()) ? 1 : 0;
}
extern "C" EMSCRIPTEN_KEEPALIVE int sim_buzzer_freq_hz() {
  return g_sim_ui_task_for_js ? (int)g_sim_ui_task_for_js->buzzerFreqHz() : 0;
}
extern "C" EMSCRIPTEN_KEEPALIVE int sim_buzzer_get_volume() {
  return g_sim_ui_task_for_js ? (int)g_sim_ui_task_for_js->buzzerVolume() : 0;
}

// Write side: a host page's own mute control (a button next to the d-pad,
// say) calling this fires UITask::toggleBuzzer() -- the literal function
// the real on-device Settings > Buzzer mute toggle calls, not a
// re-implementation of it. That single call already does everything the
// real toggle does: buzzer.quiet(), writes NodePrefs.buzzer_quiet, clears
// buzzer_auto (manual mute always wins over auto-mute-on-BT-connect,
// same as pressing it on the device would), the_mesh.savePrefs(), and
// the real on-screen "Buzzer: On/Off" alert -- so muting from the host
// page's button is visibly the same event as muting from the keypad.
extern "C" EMSCRIPTEN_KEEPALIVE void sim_buzzer_toggle_quiet() {
  if (g_sim_ui_task_for_js) g_sim_ui_task_for_js->toggleBuzzer();
}
extern "C" EMSCRIPTEN_KEEPALIVE int sim_buzzer_get_quiet() {
  return (g_sim_ui_task_for_js && g_sim_ui_task_for_js->isBuzzerQuiet()) ? 1 : 0;
}
#endif
#endif

bool UITask::dequeueKey(char& c) {
  if (_kq_tail == _kq_head) return false;
  c = _key_queue[_kq_tail];
  _kq_tail = (_kq_tail + 1) % KEY_QUEUE_SIZE;
  return true;
}


// Level-triggered, like pollCardKB() -- a magnet held near the sensor reads the
// same way every tick, so this only acts on the two edges (closed/opened), not
// on every poll. Fully autonomous: closing locks and blanks the display
// immediately (no wake grace -- the cover is physically over the screen, so
// there's nothing to show), opening unlocks and wakes it, with no combo or
// keypress either way. Independent of Auto-lock (Settings > Display), which is
// a timeout-driven setting -- this is a direct physical event.
//
// Debounced against a mechanical reed switch chattering for a few ms as the
// magnet crosses the trigger distance -- a raw flip only becomes the new
// _hall_magnet_present once it's been steady for HALL_DEBOUNCE_MS, so a bounce
// can't fire the lock/unlock actions (each including a full display
// off/on -- slow and disruptive on e-ink) more than once per real transition.
void UITask::pollHallSensor() {
#if defined(PIN_HALL_SENSOR)
  bool raw = HALL_ACTIVE_HIGH ? (digitalRead(PIN_HALL_SENSOR) == HIGH)
                               : (digitalRead(PIN_HALL_SENSOR) == LOW);
  if (raw != _hall_candidate) {
    _hall_candidate = raw;
    _hall_candidate_since = millis();
  }
  if (_hall_candidate == _hall_magnet_present) return;   // no debounced change yet
  if (millis() - _hall_candidate_since < HALL_DEBOUNCE_MS) return;   // not steady long enough

  bool present = _hall_candidate;
  _hall_magnet_present = present;

  if (present) {   // cover closed
#if FEAT_KID_MODE
    if (_unlock_kb) cancelUnlockPrompt();   // a cover can't be over the password prompt
    if (settings) ((SettingsScreen*)settings)->cancelPinSetup();
#else
    cancelUnlockPrompt();   // a cover can't be over the password prompt
#endif
    _locked = true;
    syncLockToHome();
    _lock_wake_until = 0;
    if (_display) _display->turnOff();
#ifdef PIN_LED
    digitalWrite(PIN_LED, LOW);   // same as the auto-off path -- one less thing lit under a closed cover
#endif
  } else {   // cover opened
#if FEAT_KID_MODE
    if (passwordLockEnabled() && !kidModeActive()) { // Redirect flow to usual unlock prompt when password is enabled
#else
    if (passwordLockEnabled()) { // Redirect flow to usual unlock prompt when password is enabled
#endif
      _locked = true;
      if (_display) _display->turnOn();
      beginUnlockPrompt();
    } else {
      _locked = false;
      syncLockToHome();
      if (_display && !_display->isOn()) _display->turnOn();
      uint32_t aoff = autoOffMillis();
      if (aoff > 0) _auto_off = millis() + aoff;
    }
  }
  _next_refresh = 0;
#endif
}

#if defined(SIMPSON)
void UITask::pollSimpsonKeypad() {
  const uint8_t key = _simpson_keypad.poll();
  if (key != SIMPSON_KEY_NONE) handleSimpsonKeypadKey(key);
}

void UITask::handleSimpsonKeypadKey(uint8_t key) {
  // A key that only woke the display does nothing else, a long Enter too.
  if (checkDisplayOn(KEY_ENTER) == 0 || (_locked && !_unlock_kb)) return;

  const uint32_t auto_off = autoOffMillis();
  if (auto_off > 0) _auto_off = millis() + auto_off;

  if (key == SIMPSON_KEY_ENTER_LONG) {
    enqueueKey(handleLongPress(KEY_ENTER));
    return;
  }

  if (key == SIMPSON_KEY_MODE_CHANGED) {
    static const char* const modes[] = { "Ctl", "abc", "ABC", "123" };
    _kb.input_mode_hint = modes[_simpson_keypad.mode()];
    _kb.hide_keyboard_grid = true;
    showAlert(modes[_simpson_keypad.mode()], 1200);
    _next_refresh = 0;
    return;
  }

  switch (key) {
    case SIMPSON_KEY_CANCEL:
      enqueueKey(KEY_CANCEL);
      break;
    case SIMPSON_KEY_UP:
      enqueueKey(KEY_UP);
      break;
    case SIMPSON_KEY_DOWN:
      enqueueKey(KEY_DOWN);
      break;
    case SIMPSON_KEY_LEFT:
      enqueueKey(KEY_LEFT);
      break;
    case SIMPSON_KEY_RIGHT:
      enqueueKey(KEY_RIGHT);
      break;
    case SIMPSON_KEY_ENTER:
      enqueueKey((_unlock_kb || _kb.isVisible()) ? KEY_KB_ENTER : KEY_ENTER);
      break;
    case SIMPSON_KEY_BLUETOOTH:
      if (!_unlock_kb) gotoBluetoothHomePage();
      break;
    case SIMPSON_KEY_GPS:
      if (!_unlock_kb) gotoGpsHomePage();
      break;
    case SIMPSON_KEY_MESSAGES:
      if (!_unlock_kb) gotoMessagesScreen();
      break;
    case SIMPSON_KEY_BRIGHTNESS_UP:
    case SIMPSON_KEY_BRIGHTNESS_DOWN:
      if (!_unlock_kb && _node_prefs && !kidModeActive()) {
        uint8_t& brightness = _node_prefs->display_brightness;
        if (key == SIMPSON_KEY_BRIGHTNESS_UP && brightness < 4) ++brightness;
        if (key == SIMPSON_KEY_BRIGHTNESS_DOWN && brightness > 0) --brightness;
        applyBrightness();
        bool dirty = true;
        savePrefsIfDirty(dirty);
      }
      break;
    case SIMPSON_KEY_SYMBOLS:
      if (_unlock_kb) break;
      if (_kb.isVisible()) _kb.openSymbolsPage();
      else showAlert(TR("Open a text field first"), 1200);
      break;
    case SIMPSON_KEY_BACKSPACE:
      if (_kb.isVisible()) {
        if (_unlock_kb) handleUnlockKey(0x08);
        else _kb.backspaceTyped();
      } else {
        enqueueKey(KEY_CANCEL);
      }
      break;
    default:
      if (_kb.isVisible()) {
        const auto typeInput = [this](char c) {
          if (_unlock_kb) handleUnlockKey(c);
          else _kb.handleInput(c);
        };
        switch (_simpson_keypad.mode()) {
          case SIMPSON_KEYPAD_ABC:
          case SIMPSON_KEYPAD_ABC_UPPER:
            if (key == ',') {
              _kb.typePhysicalT9Cell(0, _simpson_keypad.mode() == SIMPSON_KEYPAD_ABC_UPPER);
            } else {
              static const char t9_keys[] = "ADGJMPTW";
              const char* found = strchr(t9_keys, (char)key);
              if (found) {
                _kb.typePhysicalT9Cell((int)(found - t9_keys) + 1,
                  _simpson_keypad.mode() == SIMPSON_KEYPAD_ABC_UPPER);
              } else if (key == ' ') {
                typeInput(' ');
              }
            }
            break;
          case SIMPSON_KEYPAD_NUMERIC:
            if (key >= '0' && key <= '9') typeInput((char)key);
            break;
          case SIMPSON_KEYPAD_CONTROL:
            break;
        }
      }
      break;
  }
  _next_refresh = 0;
}
#endif

#if defined(GAT562_T9)
void UITask::pollT9Keypad() {
  const int8_t ev = _t9_keypad.poll();
  _kb.hw_t9 = _kb.hide_keyboard_grid = _t9_keypad.ready();
  if (ev == T9_EV_NONE) return;
  // A key that only woke the display does nothing else.
  if (checkDisplayOn(KEY_ENTER) == 0 || (_locked && !_unlock_kb)) return;
  const uint32_t auto_off = autoOffMillis();
  if (auto_off > 0) _auto_off = millis() + auto_off;

  if (ev == T9_EV_DEL_LONG) {
    enqueueKey(KEY_CANCEL);
  } else if (ev == T9_EV_DEL) {
    if (!_kb.isVisible()) enqueueKey(KEY_CANCEL);
    else if (_unlock_kb) handleUnlockKey(0x08);
    else _kb.backspaceTyped();
  } else if (_unlock_kb && _kb.isPin()) {
    if (ev <= 8) handleUnlockKey((char)('1' + ev));
    else if (ev == 10) handleUnlockKey('0');
  } else if (_kb.isVisible()) {
    _kb.typeHwT9(ev);
  }
  _next_refresh = 0;
}
#endif

#include "PerfL1.h"

// Every input the board has, into the key queue (enqueueKey): the joystick
// or buttons, one button's gestures, the sim's terminal, the CardKB, keypads,
// the hall sensor. loop() then hands the queue to the screen.
#if (defined(PIN_USER_BTN) && !UI_ONE_BUTTON) || defined(PIN_USER_BTN_ANA)   // its callers in pollInput()
// A MomentaryButton's events (a button beside other input, an analogue one):
// click Next, long press Enter, double click Prev, triple click Select (not
// while locked).
void UITask::momentaryKeys(int ev) {
  if (ev == BUTTON_EVENT_CLICK)             enqueueKey(checkDisplayOn(KEY_NEXT));
  else if (ev == BUTTON_EVENT_LONG_PRESS)   enqueueKey(handleLongPress(KEY_ENTER));
  else if (ev == BUTTON_EVENT_DOUBLE_CLICK) enqueueKey(handleDoubleClick(KEY_PREV));
  else if (ev == BUTTON_EVENT_TRIPLE_CLICK && !_locked) enqueueKey(handleTripleClick(KEY_SELECT));
}
#endif

void UITask::pollInput() {
#if defined(SIM_PLATFORM) && defined(__EMSCRIPTEN__)
  if (_ob_used) oneButtonGesture(_one_btn.update(_sim_btn_down, millis()));   // the page's one button
#endif
#if UI_HAS_JOYSTICK
  uint8_t joy_rot = _node_prefs ? _node_prefs->joystick_rotation : JOYSTICK_ROTATION;
#if FEAT_DISPLAY_ROTATION_SETTING && defined(JOYSTICK_UPRIGHT_ROTATION)
  if (_node_prefs) joy_rot += (JOYSTICK_UPRIGHT_ROTATION - _node_prefs->display_rotation) & 3;
#endif
  auto enterClick = [&]() {
    if (back_btn.isPressed() && !_unlock_kb) {
      // Enter clicked while Back is held — lock/unlock sequence
      if (_display && !_display->isOn()) {
        _display->turnOn();  // turn on display so hints are visible
      }
      _lock_wake_until = millis() + 5000;  // keep display on during sequence
      if (millis() - _lock_seq_ms > 3000) _lock_seq_count = 0;  // timeout reset
      _lock_seq_count++;
      _lock_seq_ms = millis();
      _next_refresh = 0;  // update hint immediately on each press
      if (_lock_seq_count >= 3) {
        _lock_seq_count = 0;
        _lock_seq_used = true;  // suppress Back release click
        toggleLock();
      }
      // eat the Enter — don't pass to curr
    } else {
      // While the password keyboard is open, Back+Enter is just typing
      if (_unlock_kb) {
        _lock_seq_count = 0;
        _lock_seq_ms = 0;
      }
#if UI_FOUR_BUTTONS
      // No left/right: OK on a value row edits it with Up/Down, OK again done.
      if (_ob_edit) { _ob_edit = false; checkDisplayOn(0); _next_refresh = 0; return; }
      if (_display && _display->isOn() && !_locked && curr && !_kb.isVisible()
          && _kq_head == _kq_tail && curr->valueRow()) {
        checkDisplayOn(0);
        _ob_edit = true;
        _next_refresh = 0;
        return;
      }
#endif
      enqueueKey(checkDisplayOn(KEY_ENTER));
    }
  };
  int ev = user_btn.check();
#ifdef UI_ENTER_DOUBLE_BACK
  // For a joystick without a reachable Back button: a double click on Enter goes
  // back. Multi-click delays a single Enter by the click window. Where text is
  // typed (on-screen keyboard, PIN pad) or the lock sequence is counting, a
  // double is just two Enters, so a repeated letter still works.
  if (ev == BUTTON_EVENT_DOUBLE_CLICK || ev == BUTTON_EVENT_TRIPLE_CLICK) {
    int n = (ev == BUTTON_EVENT_DOUBLE_CLICK) ? 2 : 3;
    if (_unlock_kb || _kb.isVisible() || back_btn.isPressed()) {
      for (int i = 0; i < n; i++) enterClick();
    } else {
      enqueueKey(checkDisplayOn(KEY_CANCEL));
    }
    ev = BUTTON_EVENT_NONE;
  }
#endif
  if (ev == BUTTON_EVENT_CLICK) {
    enterClick();
  } else if (ev == BUTTON_EVENT_LONG_PRESS) {
    enqueueKey(handleLongPress(KEY_ENTER));  // REVISIT: could be mapped to different key code
  }
  // Drain each direction fully: a burst of taps captured during a blocking
  // refresh replays as several CLICKs, queued here and applied before one
  // redraw (see enqueueKey / the dispatch at the end of loop()).
#if UI_FOUR_BUTTONS
  while (joystick_up.check() == BUTTON_EVENT_CLICK)   fourButtonStep(false);
  while (joystick_down.check() == BUTTON_EVENT_CLICK) fourButtonStep(true);
#elif UI_HAS_JOYSTICK_UPDOWN
  while (joystick_up.check() == BUTTON_EVENT_CLICK)
    enqueueKey(checkDisplayOn(rotateJoystickKey(KEY_UP, joy_rot)));
  while (joystick_down.check() == BUTTON_EVENT_CLICK)
    enqueueKey(checkDisplayOn(rotateJoystickKey(KEY_DOWN, joy_rot)));
#endif
  while ((ev = joystick_left.check()) != BUTTON_EVENT_NONE) {
    if (ev == BUTTON_EVENT_CLICK) enqueueKey(checkDisplayOn(rotateJoystickKey(KEY_LEFT, joy_rot)));
    else { if (ev == BUTTON_EVENT_LONG_PRESS) enqueueKey(handleLongPress(rotateJoystickKey(KEY_LEFT, joy_rot))); break; }
  }
  while ((ev = joystick_right.check()) != BUTTON_EVENT_NONE) {
    if (ev == BUTTON_EVENT_CLICK) enqueueKey(checkDisplayOn(rotateJoystickKey(KEY_RIGHT, joy_rot)));
    else { if (ev == BUTTON_EVENT_LONG_PRESS) enqueueKey(handleLongPress(rotateJoystickKey(KEY_RIGHT, joy_rot))); break; }
  }
  if (_lock_seq_used && millis() - _lock_seq_ms > 5000) {
    _lock_seq_used = false;  // safety reset if Back release event was missed
  }
  // The lock sequence lives while Back is held. A long hold gives no click on
  // release, so a sequence left half done stayed and kept the SOS hold off:
  // cleared once Back has been up past the click window.
  if (back_btn.isPressed()) _back_up_at = 0;
  else if (!_back_up_at) _back_up_at = (millis() - 1) | 1;
  else if ((_lock_seq_count > 0 || _lock_seq_used) && millis() - _back_up_at > 500) {
    _lock_seq_count = 0;
    _lock_seq_used = false;
  }
  // Back held on its own: past the button's long press, so no click comes of it.
  // Enter during the hold is the lock sequence, not this.
  if (!back_btn.isPressed() || user_btn.isPressed() || _lock_seq_count > 0 || _lock_seq_used) {
    _back_held_at = back_btn.isPressed() ? 1 : 0;   // 1: spoken for until released
  } else if (_back_held_at == 0) {
    _back_held_at = (millis() - 2) | 2;   // never 0 or 1, never ahead of millis(): ahead, the next pass read 3 s held
  } else if (_back_held_at != 1 && millis() - _back_held_at >= SOS_HOLD_MS) {
    _back_held_at = 1;
    onBackHeld();
  }
  ev = back_btn.check();
  if (ev == BUTTON_EVENT_CLICK) {
    if (_lock_seq_count > 0 || _lock_seq_used) {
      // Back released mid-sequence or after completing it — cancel/suppress
      _lock_seq_count = 0;
      _lock_seq_used = false;
    } else {
#if UI_FOUR_BUTTONS
      if (_ob_edit) { _ob_edit = false; checkDisplayOn(0); _next_refresh = 0; }
      else
#endif
      enqueueKey(checkDisplayOn(KEY_CANCEL));
    }
  } else if (ev == BUTTON_EVENT_TRIPLE_CLICK) {
    if (!_locked) enqueueKey(handleTripleClick(KEY_SELECT));
  }
#elif defined(PIN_USER_BTN) && !UI_ONE_BUTTON
  // A board with a button beside other input (the Simpson's keypad): the
  // MomentaryButton's events, as before one-button boards.
  momentaryKeys(user_btn.check());
#elif defined(PIN_USER_BTN)
  pollOneButton();
#if defined(PIN_BACK_BTN)
  // A second button (the Watch13, the T-Echo's touch key): Back, as the double
  // click is -- leaving an edit too. Locked, it only wakes the screen or shows
  // the hint. Held, the panel's front light on or off (the T-Echo), locked too.
  const int back_ev = back_btn.check();
  if (back_ev == BUTTON_EVENT_CLICK) {
    _ob_used = true;
    if (_ob_edit) { _ob_edit = false; checkDisplayOn(0); _next_refresh = 0; }
    else enqueueKey(checkDisplayOn(_locked && !_core->clock.canSnooze() ? KEY_STEP : KEY_CANCEL));
  } else if (back_ev == BUTTON_EVENT_LONG_PRESS && _display && _display->hasFrontlight()) {
    const bool was_on = _display->isOn();
    checkDisplayOn(0);
    _display->setFrontlight(!was_on || !_display->frontlight());   // a dark screen wakes lit
  }
#endif
#elif defined(SIM_PLATFORM) && !defined(__EMSCRIPTEN__)
  // Native terminal input only. In the wasm build a read of stdin ends in a
  // blocking window.prompt(); its keys come through sim_enqueue_key().
  //
  // stdin is put into raw/non-canonical mode by
  // variants/sim/sim_main.cpp's main(), so keys arrive here one at a time
  // with no Enter-to-submit line buffering. Non-blocking select() on fd 0
  // (VMIN=0/VTIME=0 on the fd itself would also work, but select() keeps
  // the intent -- "is there a key waiting?" -- explicit) takes the place of
  // every concrete MomentaryButton/GPIO poll above. Every real board maps
  // its own physical buttons down to the same enqueueKey() choke point;
  // this is the sim's one input source instead.
  //   Arrow keys   -> KEY_UP/DOWN/LEFT/RIGHT
  //   Enter/Space  -> KEY_ENTER
  //   Esc/Backspace-> KEY_CANCEL
  //   w/a/s/d      -> up/left/down/right (arrow keys need a real terminal;
  //                   WASD works even through a dumb pipe/redirected stdin)
  //   n / p        -> KEY_NEXT / KEY_PREV
  {
    fd_set fds;
    FD_ZERO(&fds);
    FD_SET(0, &fds);
    struct timeval tv = {0, 0};
    if (select(1, &fds, NULL, NULL, &tv) > 0) {
      uint8_t buf[16];
      int n = (int)read(0, buf, sizeof(buf));
      int i = 0;
      while (i < n) {
        uint8_t c = buf[i++];
        char key = 0;
        if (c == 0x1b && i + 1 < n && buf[i] == '[') {
          uint8_t code = buf[i + 1];
          i += 2;
          switch (code) {
            case 'A': key = KEY_UP;    break;
            case 'B': key = KEY_DOWN;  break;
            case 'C': key = KEY_RIGHT; break;
            case 'D': key = KEY_LEFT;  break;
            default:  key = 0;         break;
          }
        } else if (c == 0x1b) {
          key = KEY_CANCEL;
        } else if (c == '\r' || c == '\n' || c == ' ') {
          key = KEY_ENTER;
        } else if (c == 127 || c == 8) {
          key = KEY_CANCEL;
        } else if (c == 'w' || c == 'W') {
          key = KEY_UP;
        } else if (c == 's' || c == 'S') {
          key = KEY_DOWN;
        } else if (c == 'a' || c == 'A') {
          key = KEY_LEFT;
        } else if (c == 'd' || c == 'D') {
          key = KEY_RIGHT;
        } else if (c == 'n') {
          key = KEY_NEXT;
        } else if (c == 'p') {
          key = KEY_PREV;
        }
        if (key) enqueueKey(checkDisplayOn(key));
      }
    }
  }
#endif
#if defined(PIN_USER_BTN_ANA)
  if (millis() - _analogue_pin_read_millis > 10) {
    momentaryKeys(analog_btn.check());
    _analogue_pin_read_millis = millis();
  }
#endif
  pollCardKB();
#if defined(SIMPSON)
  pollSimpsonKeypad();
#endif
#if defined(GAT562_T9)
  pollT9Keypad();
#endif
  pollHallSensor();
#ifdef ENV_USE_TCA8418
  {
    extern char tca8418_keypad_read();   // provided by the active variant
    char k = tca8418_keypad_read();
#if defined(CARDPUTER_ADV)
    if (k) handleCardputerKey((uint8_t)k);
#else
    if (k) {
      if (k == KEY_HOME) {
        checkDisplayOn(k);   // wake/extend same as every other key here, even though Home has no nav action
        #ifdef LILYGO_TECHO_LITE_KEYSHIELD
        extern void techo_keyshield_backlight_toggle();
        techo_keyshield_backlight_toggle();
        #endif
      } else {
        enqueueKey(checkDisplayOn(k));
      }
    }
#endif
  }
#endif
#if defined(BACKLIGHT_BTN)
  if ((int32_t)(millis() - next_backlight_btn_check) >= 0) {
    bool touch_state = digitalRead(PIN_BUTTON2);
#if defined(DISP_BACKLIGHT)
    digitalWrite(DISP_BACKLIGHT, !touch_state);
#elif defined(EXP_PIN_BACKLIGHT)
    expander.digitalWrite(EXP_PIN_BACKLIGHT, !touch_state);
#endif
    next_backlight_btn_check = millis() + 300;
  }
#endif
}

#ifdef SOLO_TEST_HOOKS
static bool s_nap_as_on_battery = false;   // "nap battery": measured over USB
#endif

// A packet, a transmit's end and a frame from the app over Bluetooth wake the
// loop at once (LoopNap.h); the rest is polled this often: the buttons, a
// CardKB, bytes from USB and the GPS. The nRF52's serial port holds 64 bytes:
// at 115200 baud, 5.5 ms of a GPS.
uint32_t UITask::napMillis() {
  static const uint32_t DARK_MS = 10, LIT_MS = 5;
#ifdef PIN_BUZZER
  if (buzzer.isPlaying()) return 1;
#endif
  // A packet to go out may be waiting for a free channel, so the loop sleeps
  // here too: it spun at full clock till then.
  if (the_mesh.hasPendingWork() || the_mesh.appFramesPending()) return 1;
  if (_serial->hasPendingFrames()) return 1;   // read one a pass, sent spaced out
#ifdef SOLO_TEST_HOOKS
  if (!s_nap_as_on_battery)
#endif
  if (board.isExternalPowered()) return 1;     // nothing to save: a page or a script gets its answers sooner
#if defined(NRF52_PLATFORM) && ENV_INCLUDE_GPS == 1 && (defined(GPS_BAUD_PROBE_LIST) || GPS_BAUD_RATE > 38400)
  if (LocationProvider* loc = _sensors ? _sensors->getLocationProvider() : nullptr)
    if (loc->isActive()) return 3;
#endif
  return _display && _display->isOn() ? LIT_MS : DARK_MS;
}

void UITask::loop() {
  if (pleasewait::redrawn()) _next_refresh = 0;   // a long job had the screen
  if (_gps_search && !_core->gpsSearching()) {   // applyGpsState()'s search over
    _gps_search = false;
    if (hasGPS()) applyGpsState(true, true);
#ifdef BOARD_POWER_SWITCH
    // A module wedged silent survives restarts and the wake-up pulse; only
    // cutting its supply brought one back (#72).
    else showAlert(TR("No GPS found. Power switch off, then on"), 4000);
#else
    else showAlert(TR("No GPS found"), 2000);
#endif
    _next_refresh = 0;
  }
#if defined(UI_PERF_L1) && defined(NRF52_PLATFORM)
  { static uint32_t start = millis();
    perfl1::disp = _display;
    { static bool sz = false;
      if (!sz && millis() - start > 7000) { sz = true;
        Serial.printf("SIZE UiCore %u Splash %u Home %u Settings %u Messages %u Tools %u Ringtone %u Bot %u Admin %u Nearby %u Dash %u AutoAdv %u LiveSh %u Locator %u Trail %u Compass %u Status %u Repeater %u ClockTools %u Kbd %u UITask %u StaticPool32 %u Packet %u\n",
          sizeof(UiCore), sizeof(SplashScreen), sizeof(HomeScreen), sizeof(SettingsScreen), sizeof(MessagesScreen), sizeof(ToolsScreen),
          sizeof(RingtoneEditorScreen), sizeof(BotScreen), sizeof(AdminScreen), sizeof(NearbyScreen), sizeof(DashboardConfigScreen),
          sizeof(AutoAdvertScreen), sizeof(LiveShareScreen), sizeof(LocatorScreen), sizeof(TrailScreen), sizeof(CompassScreen),
          sizeof(StatusScreen), sizeof(RepeaterScreen), sizeof(ClockToolsScreen), sizeof(KeyboardWidget), sizeof(UITask),
          sizeof(StaticPoolPacketManager), sizeof(mesh::Packet));
        TaskStatus_t st[16]; uint32_t tot = 0;
        UBaseType_t n = uxTaskGetSystemState(st, 16, NULL);
        (void)n; (void)tot;
      } }
    if (millis() - start > 8000) {
      char k = perfl1::tick();
      if (k) enqueueKey(checkDisplayOn(k));
      if (perfl1::open_now != perfl1::NONE) {
        checkDisplayOn(0);
        switch (perfl1::open_now) {
          case perfl1::HOME: gotoHomeScreen(); break;
          case perfl1::SETTINGS: gotoSettingsScreen(); break;
          case perfl1::MESSAGES: gotoMessagesScreen(); break;
          case perfl1::TOOLS: gotoToolsScreen(); break;
          case perfl1::NEARBY: gotoNearbyScreen(); break;
          case perfl1::TRAIL: gotoTrailScreen(); break;
          case perfl1::MAP: gotoMapScreen(); break;
          case perfl1::COMPASS: gotoCompassScreen(); break;
          case perfl1::STATUS: gotoStatusScreen(StatusScreen::TAB_RADIO); break;
          case perfl1::LIVE: gotoLiveShareScreen(); break;
          case perfl1::LOCATOR: gotoLocatorScreen(); break;
          case perfl1::ADVERT: gotoAutoAdvertScreen(); break;
          case perfl1::REPEATER: gotoRepeaterScreen(); break;
          case perfl1::BOT: gotoBotScreen(); break;
          case perfl1::CLOCKTOOLS: gotoClockTools(); break;
          case perfl1::CHANNEL0: openChannelHistory(0); break;
          default: break;
        }
        perfl1::open_now = perfl1::NONE;
        _next_refresh = 0;
      }
    } }
#endif
  pollConnection();   // BLE link state -> hasConnection() (see UITaskBase)
  drainCoreEvents();  // react to what the Core filed during mesh processing (alerts, wake, sounds)
  {  // a conversation in view again (display on, unlocked): on to what came in meanwhile.
     // Only on the display or lock changing -- not on opening the screen, which
     // positions itself (a second pass would re-anchor on what the first frame
     // had just marked read, and the list jumped).
    bool on = _display && _display->isOn() && !_locked;
    if (on && !_display_was_on && curr == messages_screen) ((MessagesScreen*)messages_screen)->onDisplayOn();
    _display_was_on = on;
  }
  if (status_screen) ((StatusScreen*)status_screen)->sample();   // Status history lines, once a minute
  _kb.one_button = oneButtonUi();   // the keyboard as the strip (KeyboardWidget::stripKey); not with a CardKB
  pollInput();

  // A ringing alarm/timer is dismissed by ANY key (with Snooze an alarm by Back,
  // and put off by any other), even when locked or on another
  // screen — and the queued keys are swallowed so they don't also act on the view.
  if (_kq_head != _kq_tail && isRinging()) {
    char k = 0;
    dequeueKey(k);
    if (_core->clock.canSnooze() && k != KEY_CANCEL) snoozeRing();
    else dismissRing();
    _kq_head = _kq_tail = 0;
    _next_refresh = 0;
    // Locked: wakeForAlarm() held the wake window open for the whole ring;
    // once dismissed, fall back to the usual brief lock-screen glance.
    if (_locked) _lock_wake_until = millis() + 5000;
  }

  // Over everything else, locked or not.
  if (_kq_head != _kq_tail && sosViewOpen()) {
    char k;
    while (sosViewOpen() && dequeueKey(k)) sosKey(k);
    _kq_head = _kq_tail = 0;
    { uint32_t aoff = autoOffMillis(); if (aoff > 0) _auto_off = millis() + aoff; }
    _next_refresh = 0;
  }

  if (_kq_head != _kq_tail) {
    if (_unlock_kb) {
      // Lock-screen / Kid Mode password keyboard: Consume every key press
      char k;
#if FEAT_KID_MODE
      while (_unlock_kb && dequeueKey(k)) handleUnlockKey(k);
#else
      while (dequeueKey(k)) handleUnlockKey(k);
#endif
      _next_refresh = 0;  // redraw immediately after key press
    } else if (!_locked && curr) {
      // Apply the whole queued burst, then redraw once — N taps captured during
      // a blocking refresh become N navigation steps at the cost of one refresh.
      char k;
#if FEAT_KID_MODE
      while (!_locked && !_unlock_kb && dequeueKey(k))
        curr->handleInput(k == KEY_STEP ? curr->stepKey() : k == KEY_STEP_BACK ? curr->stepBackKey() : k);
      if (_locked || _unlock_kb) _kq_head = _kq_tail = 0;
#else
      while (dequeueKey(k))
        curr->handleInput(k == KEY_STEP ? curr->stepKey() : k == KEY_STEP_BACK ? curr->stepBackKey() : k);
#endif
      // Notes are timed by the TIMER1 IRQ (buzzer.cpp), so a redraw right after a
      // keypress can't clip one.
      _next_refresh = 0;  // trigger refresh immediately
    } else {
      _kq_head = _kq_tail = 0;  // locked or no screen: eat all queued keys
      // Locked: wake window is set only when display first turns on
      if (_locked) { _lock_hint_ms = millis(); _next_refresh = 0; }   // the hint; not on the waking press, so a glance shows the data
    }
    if (!_locked) { uint32_t aoff = autoOffMillis(); if (aoff > 0) _auto_off = millis() + aoff; }  // extend auto-off timer
  }

  userLedHandler();

#ifdef PIN_BUZZER
  if (soundctl::tick(_node_prefs, buzzer, isClientConnected(), rtc_clock.getCurrentTime()))   // BLE bonded or an open USB port
    _next_refresh = 0;
  if (buzzer.isPlaying())  buzzer.loop();
#endif

  if (curr) curr->poll();

  // A cable plugged in or pulled out: redraw at once, so the bolt by the
  // battery follows it instead of waiting for the screen's next refresh.
  { static bool ext = board.isExternalPowered();
    const bool now = board.isExternalPowered();
    if (now != ext) { ext = now; _next_refresh = 0; } }

  if (_display != NULL && _display->isOn()) {
    setCardKBBackground(true);   // keep sampling the keyboard while the frame blocks
    setSoundBackground(true);    // and keep the buzzer's time
    // Lock-screen / Kid Mode password prompt idle timeout
#if FEAT_KID_MODE
    if (_unlock_kb && seenFor(_lock_wake_until)) {
#else
    if (_locked && _unlock_kb && seenFor(_lock_wake_until)) {
#endif
      cancelUnlockPrompt(); // Cancel unlock attempt on idle
      _next_refresh = 0;
    }
    if (sosViewOpen()) {
      if (refreshDue()) {
        _display->startFrame();
        _badge_in_bar = false;
        _next_refresh = millis() + ((SosScreen*)sos_screen)->renderStatus(*_display);
        _display->endFrame();
      }
    } else if (_locked && !_unlock_kb && seenFor(_lock_wake_until)) {
      _display->turnOff();
#if FEAT_KID_MODE
    } else if (_unlock_kb && refreshDue()) {
#else
    } else if (_locked && _unlock_kb && refreshDue()) {
#endif
      // While the prompt is up the password keyboard replaces the active view
      PERF_T0();
      _display->startFrame();
      _badge_in_bar = false;
      _kb.beginFrame();
      int delay_millis = _kb.render(*_display);
      if (alertShowing()) renderAlertOverlay();   // "Wrong PIN", and a ringing alarm
      PERF_T1();
      _display->endFrame();
      PERF_T2();
      _next_refresh = millis() + delay_millis;
      alertFrameCap();
    } else if (_locked && refreshDue() && home) {
      PERF_T0();
      _display->startFrame();
      _badge_in_bar = false;
      if (curr && curr != home && (millis() - ui_started_at < BOOT_SCREEN_MILLIS)) {
        // Boot splash is still up on a boot-locked device
        _next_refresh = millis() + curr->render(*_display);
      } else {
        home->render(*_display);
        _next_refresh = millis() + Features::LOCKSCREEN_REFRESH_MS;
        if (!_core->sos.idle()) renderSosBadge();
      }
      // Alert overlay on top — without this a ringing alarm on a locked device
      // played its melody against a screen that never said what was ringing.
      if (alertShowing()) {
        renderAlertOverlay();
        alertFrameCap();
      }
      PERF_T1();
      _display->endFrame();
      PERF_T2();
    } else if (!_locked && refreshDue() && curr) {
      PERF_T0();
      _display->startFrame();
      _badge_in_bar = false;
      _kb.beginFrame();
      int delay_millis = curr->render(*_display);
      if (_ob_edit || (oneButtonUi() && curr->editMode() == UIScreen::EDIT_VALUE)) renderEditCue();
      if (tabbar::endFrame(*_display) && delay_millis > 15) delay_millis = 15;   // a tab turn sliding
      if (!_core->sos.idle() && !_kb.isVisible()) renderSosBadge();
      // Skip the alert overlay (new-message toast) while the keyboard is the
      // thing actually on screen this frame -- it's shared across Messages/
      // Bot/Settings/Admin/etc., so this covers every screen that uses it for
      // full-screen text entry, not just message compose. Otherwise a message
      // arriving mid-typing blanks out the letter grid for 3s with no way to
      // see what's being typed.
      if (alertShowing() && !_kb.isVisible()) {  // alert overlay on top of any (non-keyboard) screen
        renderAlertOverlay();
        // Keep refreshing the underlying screen at its own cadence (capped at the
        // alert's expiry) so layouts that settle over a frame — e.g. the message-
        // history scrollbar reserve — don't stay stuck behind the alert. Unchanged
        // frames are skipped by the display CRC, so e-ink isn't thrashed.
        _next_refresh = millis() + delay_millis;
        alertFrameCap();   // the slide or the blink, a frame at a time
        if ((int32_t)(_next_refresh - _alert_expiry) > 0) _next_refresh = _alert_expiry;
      } else {
        _next_refresh = millis() + delay_millis;
      }
      PERF_T1();
      _display->endFrame();
      PERF_T2();
    }
    setCardKBBackground(false);
    setSoundBackground(false);
#if AUTO_OFF_MILLIS > 0
#ifdef KEEP_DISPLAY_ON_USB
    // Opt-in: refresh the auto-off deadline while externally powered, so the
    // timer counts from the moment external power is removed. Off by default
    // because OLED panels burn in quickly; only enable for LCD targets or
    // where the display is replaceable.
    if (board.isExternalPowered()) {
      _auto_off = millis() + AUTO_OFF_MILLIS;
    }
#endif
#ifdef SOLO_HWTEST
    if (hwtest_screen && curr == hwtest_screen) _auto_off = millis() + AUTO_OFF_MILLIS;   // the test waits on nobody
#endif
    if (flashlight && curr == flashlight) {   // a torch stays lit; after it, the usual timeout
      uint32_t aoff = autoOffMillis();
      _auto_off = millis() + (aoff > 0 ? aoff : AUTO_OFF_MILLIS);
    }
    if (_display->isOn() && !_locked && autoOffMillis() > 0 && seenFor(_auto_off) && !isRinging() && !sosViewOpen()) {
      _display->turnOff();
#ifdef PIN_LED
      digitalWrite(PIN_LED, LOW);  // turn off status LED with display to save power
#endif
#if FEAT_KID_MODE
      if (_unlock_kb) cancelUnlockPrompt();   // scrub PIN buffer on idle blank
      if (settings) ((SettingsScreen*)settings)->cancelPinSetup();
      if (_node_prefs && _node_prefs->auto_lock) {
#else
      if (_node_prefs && _node_prefs->auto_lock) {
        cancelUnlockPrompt();   // idle-lock isn't a password prompt
#endif
        _locked = true;
        _lock_wake_until = 0;
        syncLockToHome();
      }
    }
#endif
  }
  if (_display != NULL) _display->idle();   // on or off: an e-ink panel sleeps a while after its last frame (Panel sleep)

#ifdef PIN_VIBRATION
  vibration.loop();
#endif

  // Not during or just after a transmit: its sag isn't the charge (MainBoard::isBattReadSafe)
  if ((int32_t)(millis() - next_batt_chck) >= 0 && board.isBattReadSafe(millis())) {
    uint16_t raw = UITaskBase::getBattMilliVolts();
    if (raw > 0) {
#ifdef SIM_PLATFORM
      // SimMainBoard::getBattMilliVolts() returns exactly whatever value the
      // host page's JS last set (see sim_battery_set_mv() in
      // variants/sim/SimMainBoard.h) -- a clean, instantaneous number, not a
      // noisy ADC reading. Real hardware needs the EMA below to smooth a
      // voltage divider's jitter under load; applying that same filter here
      // just makes a value typed into the demo UI visibly crawl toward its
      // target over several 8s samples, which reads as the whole sim being
      // laggy for no benefit the sim actually needs.
      _batt_mv = raw;
#else
      _batt_mv = _batt_smooth.add(raw);
#endif
    }
#if BATT_LEARN
    _core->battLearnTick(millis(), _batt_mv, board.isExternalPowered(), _display && _display->isOn());
    if (_node_prefs && _node_prefs->batt_learn_note) {   // what the last run came to
      const char* note = UiCore::battLearnNoteText(_node_prefs->batt_learn_note);
      _node_prefs->batt_learn_note = 0;
      bool dirty = true;
      savePrefsIfDirty(dirty);
      showAlert(note, 3000);
    }
#endif
#ifdef SIM_PLATFORM
    const bool sure = true;
#else
    const bool sure = _batt_smooth.settled();
#endif
    if (sure && lowBatteryShutdownDue(_batt_mv, _node_prefs)) {
#if BATT_LEARN
      _core->battLearnOnShutdown();   // saved with the prefs by shutdown()
#endif
      if (_display != NULL) {
        _display->startFrame();
        _display->setTextSize(1);
        _display->setColor(UIColor::primary_txt);
        int mid = _display->height() / 2;
        int step = _display->lineStep();
        _display->drawTextCentered(_display->width() / 2, mid - step, TR("Low Battery"));
        _display->drawTextCentered(_display->width() / 2, mid, TR("Shutting down"));
        _display->endFrame();
#ifdef SIM_PLATFORM
        // Skip the pre-shutdown UX pause in the sim.
#else
        if (_display->isEink() == false) { delay(2000); }
#endif
      }
      shutdown();
    }
    _core->batteryTick(_batt_mv, board.isExternalPowered());
#ifdef SIM_PLATFORM
    // A real ADC read has a real cost, worth spacing out 8s apart; the sim's
    // "read" is just returning a JS-set integer, so there's no reason to sit
    // on a stale value for up to 8s after Set was clicked. 250ms keeps this
    // a poll (not a push wired to the input's own event, which would need
    // its own plumbing) while feeling immediate.
    next_batt_chck = millis() + 250;
#else
    next_batt_chck = millis() + 8000;
#endif
  }

  // GPS duty-cycle hold — tells the sensor manager whether *anything* needs
  // an unbroken stream of fixes right now, so it knows it's safe to let GPS
  // nap between reads (EnvironmentSensorManager::gpsDutyCycleLoop()).
  // Deliberately excludes the COG sampler just below: that one runs
  // unconditionally every ~1s specifically so a heading is ready whenever a
  // screen opens, and including it here would keep GPS permanently awake and
  // defeat duty-cycling entirely — it just goes stale during a sleep window
  // and catches up whenever GPS is awake for any other reason.
  if (_sensors) {
    const bool no_kid = !kidModeActive() && _node_prefs;
    bool gps_needed_live =
        _core->trail.isRecording()
        || (no_kid && _node_prefs->loc_share_enabled)
        || _core->sos.gpsWanted()
#if FEAT_ROUTES
        || _core->guide.active()
#endif
        || (no_kid && _node_prefs->locator_enabled && _node_prefs->locator_has_target)
        || curr == compass_screen
        || (curr == status_screen && ((StatusScreen*)status_screen)->wantsLiveGps())
        || (curr == nearby_screen && ((NearbyScreen*)nearby_screen)->isNavigating())
        || (curr == trail_screen && ((TrailScreen*)trail_screen)->wpNeedsLiveGps())
        || (curr == messages_screen && ((MessagesScreen*)messages_screen)->navActive())
        || the_mesh.isGpsFixPending();
    _sensors->setGpsKeepAwake(gps_needed_live);
    // A fresh wake (either a duty-cycle wake, or GPS forced continuously back
    // on) may deliver a still-settling first fix — re-seed the locator's
    // crossing state so that doesn't read as a spurious geofence crossing.
    if (_sensors->consumeGpsWakeEvent()) resetLocator();
  }

  // UI Core engines (alarm + countdown, COG, live share, locator, trail, …) run
  // regardless of the current screen / display state. Last in the loop, after
  // the GPS keep-awake check above (a fresh GPS wake re-seeds the locator first).
  tickCore();
}

// Locator (engine in ui-core/LocatorEngine.h).
void UITask::resetLocator() { _core->locator.reset(); }
bool UITask::resolvePersonPos(const uint8_t* key, int32_t& lat, int32_t& lon,
                              bool* live, uint32_t* ts) const {
  return _core->locator.resolvePersonPos(key, lat, lon, live, ts);
}
bool UITask::activeTargetPos(int32_t& lat, int32_t& lon) const { return _core->locator.activeTargetPos(lat, lon); }
void UITask::setTarget(uint8_t kind, const uint8_t* key, int32_t lat, int32_t lon, const char* name) {
  _core->locator.setTarget(kind, key, lat, lon, name);
}

void UITask::setTargetNow(uint8_t kind, const uint8_t* key, int32_t lat, int32_t lon, const char* name) {
  if (!_node_prefs) return;
  setTarget(kind, key, lat, lon, name);
  the_mesh.savePrefs();
  showAlert(TR("Target set"), 1200);
}

void UITask::clearTarget() { _core->locator.clearTarget(); }
void UITask::clearTargetIfWaypoint(int32_t lat_1e6, int32_t lon_1e6) { _core->locator.clearTargetIfWaypoint(lat_1e6, lon_1e6); }

TrailStore& UITask::trail() { return _core->trail.store(); }

bool UITask::currentCourse(int& deg_out) const { return _core->course.currentCourse(deg_out); }
bool UITask::currentLocation(int32_t& lat, int32_t& lon) const { return _core->course.currentLocation(lat, lon); }

bool UITask::sendLocationShare(int32_t lat, int32_t lon) { return _core->live_share.send(lat, lon); }
void UITask::restartLocShareClock()   { _core->live_share.restartClock(); }
LiveTrackStore& UITask::liveTrack()   { return _core->live_share.track(); }

// One-shot "share my position" from the home Map page (Hold Enter). When live
// sharing is already on, push an immediate [LOC] to the same target; otherwise
// hand an MECP P05 message to the recipient picker so the user chooses where it
// goes (no accidental broadcast to a default channel).
void UITask::quickShareMyLocation() {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  int32_t lat, lon;
  if (!currentLocation(lat, lon)) { showAlert(TR("No GPS fix"), 1000); return; }
  if (_node_prefs && _node_prefs->loc_share_enabled && sendLocationShare(lat, lon)) {
    showAlert(TR("Position shared"), 900);
    return;
  }
  char text[40];
  geo::fmtPositionOnce(text, sizeof(text), lat, lon);
  shareToMessage(text);
}

WaypointStore& UITask::waypoints() { return _core->waypoints.store(); }
void UITask::saveWaypoints() { _core->waypoints.save(); }

bool UITask::addWaypoint(int32_t lat, int32_t lon, uint32_t ts, const char* label) {
  if (_core->waypoints.full()) { showAlert(TR("Waypoints full"), 1000); return false; }
  if (_core->waypoints.add(lat, lon, ts, label)) {
    showAlert(TR("Waypoint saved"), 800);
    return true;
  }
  showAlert(TR("Waypoints full"), 1000);
  return false;
}

bool UITask::addWaypoint(int32_t lat, int32_t lon, const char* label) {
  return addWaypoint(lat, lon, (uint32_t)rtc_clock.getCurrentTime(), label);
}

char UITask::checkDisplayOn(char c) {
  the_mesh.noteUserInput();
  if (_core->userInput()) stopMelody();
  if (_display != NULL) {
    _display->noteInput();
    if (!_display->isOn()) {
      _display->turnOn();
#ifdef PIN_LED
      digitalWrite(PIN_LED, LOW);  // ensure LED is off when waking display (userLedHandler takes over)
#endif
      if (_locked) {
        _lock_wake_until = millis() + 5000;
        _next_refresh = 0;
        return 0;  // eat the waking key press
      }
      _lock_seq_count = 0;
      _lock_seq_used = false;
      c = 0;
    }
    if (!_locked) {
      uint32_t aoff = autoOffMillis();
      if (aoff > 0) _auto_off = millis() + aoff;  // extend auto-off timer
    }
    _next_refresh = 0;  // trigger refresh
  }
  return c;
}

char UITask::handleLongPress(char c) {
  // Same checkDisplayOn() gate every other input path goes through (see
  // pollCardKB()'s Fn+letter handling for the same shape) -- without it, a long
  // press while the display is off neither wakes it nor extends auto-off, and
  // while unlocked it delivers KEY_CONTEXT_MENU to the invisible screen (found
  // already open at the next wake instead of the press being consumed as a wake).
  c = checkDisplayOn(c);
  if (c == 0) return 0;
  if (millis() - ui_started_at < 8000) {   // long press in first 8 seconds since startup -> CLI/rescue
    if (!kidModeActive()) the_mesh.enterCLIRescue();
    return 0;
  }
  if (c == KEY_ENTER) return KEY_CONTEXT_MENU;
  return c;
}

// One button's gestures (OneButton.h), into keys. Locked: a very long hold
// unlocks, anything else wakes the screen or shows the hint. Editing a value:
// click +1, double -1, long (or very long) done. Otherwise click the next row
// (KEY_STEP: the screen's stepKey()), double back, long OK -- or, on a value
// row, the edit mode -- very long the context menu.
#if UI_ONE_BUTTON && defined(PIN_USER_BTN)
// Its gestures timed here (OneButton.h), not by the MomentaryButton's
// events. Fed edge by edge, each at the time it happened: on e-ink the loop
// stands still through a refresh, and the presses made meanwhile (caught by
// BUTTON_USE_INTERRUPTS) still count as the clicks and holds they were.
void UITask::pollOneButton() {
  bool pressed;
  uint32_t at;
  while (user_btn.nextEdge(pressed, at))
    _one_btn.feedEdge(pressed, at, [this](OneButton::Gesture g) { oneButtonGesture(g); });
#ifdef SOLO_TEST_HOOKS
  oneButtonGesture(_one_btn.update(_one_btn.level() || _test_btn, millis()));   // or tools/hwtest.py's "btn"
#else
  oneButtonGesture(_one_btn.update(_one_btn.level(), millis()));
#endif
}
#endif

void UITask::oneButtonGesture(OneButton::Gesture g) {
  if (g == OneButton::NONE) return;
  _ob_used = true;
  if (_remote_keys) { _remote_keys = false; _next_refresh = 0; }   // the button again: its own UI
  if (g == OneButton::HOLD_SOS) { checkDisplayOn(0); onBackHeld(); return; }   // as Back held on a joystick board
  if (_core->clock.canSnooze()) {   // locked or in an edit too
    enqueueKey(checkDisplayOn(g == OneButton::CLICK ? KEY_STEP : KEY_CANCEL));
    return;
  }
  if (_locked && !_unlock_kb) {
    if (g == OneButton::VERY_LONG) {
      checkDisplayOn(0);
      _lock_wake_until = millis() + 5000;
      toggleLock();
    } else {
      enqueueKey(checkDisplayOn(KEY_STEP));   // eaten while locked: wakes, or the hint
    }
    return;
  }
  // The keyboard (or the PIN pad on the lock screen) is the strip: as a digit editor.
  const UIScreen::EditMode em = _kb.isVisible() || _unlock_kb ? UIScreen::EDIT_DIGITS
                   : curr ? curr->editMode() : UIScreen::EDIT_NONE;
  if (em == UIScreen::EDIT_DIGITS) {
    enqueueKey(checkDisplayOn(g == OneButton::CLICK ? KEY_UP : g == OneButton::DOUBLE ? KEY_DOWN
                            : g == OneButton::LONG ? KEY_NEXT : KEY_CANCEL));
    return;
  }
  if (_ob_edit || em == UIScreen::EDIT_VALUE) {
    char k = g == OneButton::CLICK ? KEY_RIGHT : g == OneButton::DOUBLE ? KEY_LEFT
           : g == OneButton::LONG ? KEY_ENTER : KEY_CANCEL;
    if (_ob_edit && (g == OneButton::LONG || g == OneButton::VERY_LONG)) { _ob_edit = false; k = 0; }   // ours: just done
    if (k) enqueueKey(checkDisplayOn(k));
    else checkDisplayOn(0);
    _next_refresh = 0;
    return;
  }
  switch (g) {
    case OneButton::CLICK:  enqueueKey(checkDisplayOn(KEY_STEP)); break;
    case OneButton::DOUBLE: enqueueKey(checkDisplayOn(KEY_CANCEL)); break;
    case OneButton::LONG: {
      const char c = checkDisplayOn(KEY_ENTER);
      if (c && curr && _kq_head == _kq_tail && !_kb.isVisible() && curr->valueRow()) { _ob_edit = true; _next_refresh = 0; }
      else enqueueKey(c);
      break;
    }
    default: enqueueKey(handleLongPress(KEY_ENTER)); break;   // very long: the context menu (CLI rescue at boot)
  }
}

#if UI_FOUR_BUTTONS
// Up (fwd false) / Down on a four-button board: a value being edited -/+, the
// keyboard or PIN pad as on the one-button strip, otherwise the screen's own
// next step (stepKey()) or its step back (stepBackKey()).
void UITask::fourButtonStep(bool fwd) {
  const UIScreen::EditMode em = _kb.isVisible() || _unlock_kb ? UIScreen::EDIT_DIGITS
                   : curr ? curr->editMode() : UIScreen::EDIT_NONE;
  char k;
  if (em == UIScreen::EDIT_DIGITS)                  k = fwd ? KEY_DOWN : KEY_UP;
  else if (_ob_edit || em == UIScreen::EDIT_VALUE)  k = fwd ? KEY_LEFT : KEY_RIGHT;
  else                                              k = fwd ? KEY_STEP : KEY_STEP_BACK;
  enqueueKey(checkDisplayOn(k));
  _next_refresh = 0;
}
#endif

// The edit mode's cue: "-/+" in a box at the bottom right, over the screen.
void UITask::renderEditCue() {
  DisplayDriver& d = *_display;
  d.setTextSize(1);
  const char* t = "-/+";
  const int w = d.getTextWidth(t) + 4, h = d.getLineHeight() + 2;
  const int x = d.width() - w, y = d.height() - h;
  d.setColor(UIColor::primary_txt);
  d.fillRect(x, y, w, h);
  d.setColor(UIColor::window_bkg);
  d.setCursor(x + 2, y + 1);
  d.print(t);
  d.setColor(UIColor::primary_txt);
}

char UITask::handleDoubleClick(char c) {
  MESH_DEBUG_PRINTLN("UITask: double-click triggered");
  checkDisplayOn(c);
  return c;
}

char UITask::handleTripleClick(char c) {
#if FEAT_KID_MODE
  if (kidModeActive()) return 0;
#endif
  checkDisplayOn(c);
  toggleBuzzer();
  return 0;
}

bool UITask::getGPSState() { return _core && _core->gpsEnabled(); }
bool UITask::hasGPS()      { return _core && _core->gpsAvailable(); }

void UITask::toggleGPS(bool announce) {
  applyGpsState(!getGPSState(), announce);
}

// Sets GPS to an absolute state (vs. toggleGPS()'s flip) -- shared by the
// Home-page manual toggle and the bot's !gps on/off command, which needs to
// set a specific state rather than flip whatever it currently is.
void UITask::applyGpsState(bool on, bool announce) {
  if (on && !hasGPS()) {   // not heard at the start: listened for again, switched on if it answers (#72)
    if (_core->searchGps(GPS_SEARCH_MS)) { _gps_search = true; showAlert(TR("Looking for the GPS..."), GPS_SEARCH_MS + 1500); }
    else showAlert(TR("No GPS on this device"), 1500);
    return;
  }
  if (!_core->setGpsEnabled(on)) return;   // no GPS on this board
  notify(UIEventType::ack);
  if (announce) showAlert(on ? TR("GPS: On") : TR("GPS: Off"), 800);
  _next_refresh = 0;
}

void UITask::botSetGPS(bool on) {
  applyGpsState(on);
}

// Bot !buzz [seconds] -- a find-me signal, so it deliberately uses
// playForced() (bypasses the buzzer_quiet mute) rather than play(): a
// find-me beep that respects mute defeats its own purpose. Builds a simple
// repeating beep/rest RTTTL string (soundctl::buzzMelody) into the
// persistent _bot_buzz_buf -- the nRF52 RTTTL player keeps a raw pointer into
// whatever buffer it's given and reads from it across loop() calls for the
// whole playback (same constraint as _notif_mel_buf), so this can't be a
// local/stack buffer.
void UITask::botBuzz(int seconds) {
#if defined(PIN_BUZZER)
  soundctl::botBuzz(buzzer, _bot_buzz_buf, sizeof(_bot_buzz_buf), seconds);
#endif
}

#if defined(PIN_GPIO1)
static uint32_t gpioPin(int idx) {   // idx 1..4
  static const uint32_t pins[4] = { PIN_GPIO1, PIN_GPIO2, PIN_GPIO3, PIN_GPIO4 };
  return (idx >= 1 && idx <= 4) ? pins[idx - 1] : 0xFFFFFFFF;
}

static uint8_t* gpioModeField(NodePrefs* p, int idx) {   // idx 1..4
  switch (idx) {
    case 1: return &p->gpio1_mode;
    case 2: return &p->gpio2_mode;
    case 3: return &p->gpio3_mode;
    case 4: return &p->gpio4_mode;
    default: return NULL;
  }
}

// Push a saved mode value to the actual pin hardware -- shared by
// setGpioMode() (live edits from the UI) and applyAllGpioModes() (boot
// restore), which differ only in whether the mode gets persisted. Mode 4
// (Analog) uses the same "leave it alone" config as Off: the SAADC reads the
// pin directly regardless of the GPIO block's state, and cfg_default (no
// pull, disconnected buffer) is exactly what Nordic recommends for an ADC
// input to avoid extra leakage current -- there's nothing separate to set up
// here, unlike Input/Output.
static void applyGpioModeToPin(uint32_t pin, uint8_t mode) {
  switch (mode) {
    case 1: nrf_gpio_cfg_input(pin, NRF_GPIO_PIN_PULLUP); break;        // Input
    case 2: nrf_gpio_cfg_output(pin); nrf_gpio_pin_clear(pin); break;   // Output, off
    case 3: nrf_gpio_cfg_output(pin); nrf_gpio_pin_set(pin);   break;   // Output, on
    default: nrf_gpio_cfg_default(pin); break;                         // Off / Analog
  }
}

// GPIO1 (P0.02) = AIN0, GPIO2 (P0.29) = AIN5 -- the only two user pins wired
// to the nRF52840's SAADC (confirmed against wiring_analog_nRF52.c's own
// pin->channel switch). GPIO3/GPIO4 (P0.09/P0.10) have no ADC channel.
static uint32_t gpioAnalogPsel(int idx) {   // idx 1..4; 0 (NC) if unsupported
  if (idx == 1) return SAADC_CH_PSELP_PSELP_AnalogInput0;
  if (idx == 2) return SAADC_CH_PSELP_PSELP_AnalogInput5;
  return SAADC_CH_PSELP_PSELP_NC;
}

// One-shot SAADC read, bypassing Arduino's analogRead() -- that function
// treats its argument as an ARDUINO PIN INDEX (looked up through
// g_ADigitalPinMap[]), not a raw channel, and no Arduino index maps to our
// raw GPIO1/GPIO2 pins (same reason digitalWrite()/pinMode() can't be used
// for these pins either -- see the file-level notes on PIN_GPIO1..4).
// Mirrors wiring_analog_nRF52.c's analogRead_internal() exactly (10-bit,
// 0.6V internal reference, 1/6 gain -> 0-3.6V range) so the numbers read the
// same as a normal analogRead() would, just addressing the SAADC channel
// directly instead of going through the pin-index dispatch.
static uint16_t readAnalogMv(uint32_t psel) {
  NRF_SAADC->RESOLUTION = SAADC_RESOLUTION_VAL_10bit;
  NRF_SAADC->ENABLE = (SAADC_ENABLE_ENABLE_Enabled << SAADC_ENABLE_ENABLE_Pos);
  for (int i = 0; i < 8; i++) {
    NRF_SAADC->CH[i].PSELN = SAADC_CH_PSELP_PSELP_NC;
    NRF_SAADC->CH[i].PSELP = SAADC_CH_PSELP_PSELP_NC;
  }
  NRF_SAADC->CH[0].CONFIG =
      ((SAADC_CH_CONFIG_RESP_Bypass     << SAADC_CH_CONFIG_RESP_Pos)   & SAADC_CH_CONFIG_RESP_Msk)
    | ((SAADC_CH_CONFIG_RESP_Bypass     << SAADC_CH_CONFIG_RESN_Pos)   & SAADC_CH_CONFIG_RESN_Msk)
    | ((SAADC_CH_CONFIG_GAIN_Gain1_6    << SAADC_CH_CONFIG_GAIN_Pos)   & SAADC_CH_CONFIG_GAIN_Msk)
    | ((SAADC_CH_CONFIG_REFSEL_Internal << SAADC_CH_CONFIG_REFSEL_Pos) & SAADC_CH_CONFIG_REFSEL_Msk)
    | ((SAADC_CH_CONFIG_TACQ_3us        << SAADC_CH_CONFIG_TACQ_Pos)   & SAADC_CH_CONFIG_TACQ_Msk)
    | ((SAADC_CH_CONFIG_MODE_SE         << SAADC_CH_CONFIG_MODE_Pos)   & SAADC_CH_CONFIG_MODE_Msk);
  NRF_SAADC->CH[0].PSELN = psel;
  NRF_SAADC->CH[0].PSELP = psel;

  volatile int16_t value = 0;
  NRF_SAADC->RESULT.PTR = (uint32_t)&value;
  NRF_SAADC->RESULT.MAXCNT = 1;

  NRF_SAADC->TASKS_START = 1;
  while (!NRF_SAADC->EVENTS_STARTED);
  NRF_SAADC->EVENTS_STARTED = 0;

  NRF_SAADC->TASKS_SAMPLE = 1;
  while (!NRF_SAADC->EVENTS_END);
  NRF_SAADC->EVENTS_END = 0;

  NRF_SAADC->TASKS_STOP = 1;
  while (!NRF_SAADC->EVENTS_STOPPED);
  NRF_SAADC->EVENTS_STOPPED = 0;

  NRF_SAADC->ENABLE = (SAADC_ENABLE_ENABLE_Disabled << SAADC_ENABLE_ENABLE_Pos);

  if (value < 0) value = 0;
  // 10-bit, 1/6 gain, 0.6V internal ref -> full-scale = 0.6V / (1/6) = 3.6V
  return (uint16_t)(((uint32_t)value * 3600) / 1024);
}
#endif

// Set a user GPIO pin to a specific mode (0=Off 1=In 2=Out-low 3=Out-high
// 4=Analog), apply it to the actual pin, and persist. The Off->In->Out->...
// cycling itself lives in GpioScreen; the bot's !gpioN on/off and boot
// restore also route through here.
void UITask::setGpioMode(int idx, uint8_t mode) {
#if defined(PIN_GPIO1)
  if (!_node_prefs) return;
  uint8_t* f = gpioModeField(_node_prefs, idx);
  uint32_t pin = gpioPin(idx);
  if (!f || pin == 0xFFFFFFFF) return;
  if (mode == 4 && !gpioSupportsAnalog(idx)) mode = 0;   // no ADC channel on this pin -- fall back to Off
  *f = mode;
  applyGpioModeToPin(pin, mode);
  the_mesh.savePrefs();
#else
  (void)idx; (void)mode;
#endif
}

// Boot-time restore: push each pin's saved mode to hardware before any UI/bot
// interaction (mirrors MyMesh::applyGpsPrefs()'s role for the GPS toggle --
// there's no generic "restore all settings" hook in this codebase, each
// persisted hardware toggle gets its own bespoke boot call). Deliberately
// doesn't call savePrefs() -- nothing changed, just re-applying what's
// already on disk.
void UITask::applyAllGpioModes() {
#if defined(PIN_GPIO1)
  if (!_node_prefs) return;
  for (int i = 1; i <= 4; i++) {
    uint8_t* f = gpioModeField(_node_prefs, i);
    if (f) applyGpioModeToPin(gpioPin(i), *f);
  }
#endif
}

bool UITask::botSetGPIO(int idx, bool on) {
#if defined(PIN_GPIO1)
  if (!_node_prefs) return false;
  uint8_t* f = gpioModeField(_node_prefs, idx);
  if (!f || (*f != 2 && *f != 3)) return false;   // not configured as Output
  setGpioMode(idx, on ? 3 : 2);
  return true;
#else
  (void)idx; (void)on;
  return false;
#endif
}

bool UITask::botGetGPIO(int idx, bool& is_output, bool& value) {
#if defined(PIN_GPIO1)
  if (!_node_prefs) return false;
  uint8_t* f = gpioModeField(_node_prefs, idx);
  uint32_t pin = gpioPin(idx);
  if (!f || *f == 0 || *f == 4 || pin == 0xFFFFFFFF) return false;   // Off / Analog / unsupported
  is_output = (*f == 2 || *f == 3);
  value = is_output ? (nrf_gpio_pin_out_read(pin) != 0) : (nrf_gpio_pin_read(pin) != 0);
  return true;
#else
  (void)idx; (void)is_output; (void)value;
  return false;
#endif
}

bool UITask::gpioSupportsAnalog(int idx) const {
#if defined(PIN_GPIO1)
  return idx == 1 || idx == 2;
#else
  (void)idx;
  return false;
#endif
}

bool UITask::botGetGPIOAnalog(int idx, int& millivolts) {
#if defined(PIN_GPIO1)
  if (!_node_prefs || !gpioSupportsAnalog(idx)) return false;
  uint8_t* f = gpioModeField(_node_prefs, idx);
  if (!f || *f != 4) return false;   // not in Analog mode
  millivolts = readAnalogMv(gpioAnalogPsel(idx));
  return true;
#else
  (void)idx; (void)millivolts;
  return false;
#endif
}

void UITask::applyTxPower() {
  radioctl::applyTxPower(_node_prefs);
}

void UITask::applyPowerSave() {
  rptctl::applyPowerSave(_node_prefs);   // forced off while repeating (ui-core/RepeaterControl.h)
}

void UITask::applyApc() {
  radioctl::applyApc();
}

void UITask::applyRadioParams() {
  if (_node_prefs == NULL) return;
  radioctl::applyParams();   // companion params, or the repeater profile if relaying with one set
}

void UITask::applyBrightness() {
  if (_display != NULL && _node_prefs != NULL) {
    _display->setBrightness(_node_prefs->display_brightness);
  }
}

void UITask::applyRotation() {
  if (_display != NULL && _node_prefs != NULL) {
#if FEAT_DISPLAY_ROTATION_SETTING && defined(DISPLAY_ROTATION)
    // Each build is laid out for one shape and only turns it upside down: a
    // rotation of the other shape (a fresh device's 0, another build's, or
    // from before the split) comes back to this build's own.
    // A square panel (DISPLAY_ROTATION_QUARTERS) has one shape whichever way.
    uint8_t& rot = _node_prefs->display_rotation;
    if (!DISPLAY_ROTATION_QUARTERS && ((rot ^ DISPLAY_ROTATION) & 1)) rot = DISPLAY_ROTATION & 3;
#endif
    _display->setDisplayRotation(_node_prefs->display_rotation);
    _next_refresh = 0;
  }
}

void UITask::applyFullRefreshInterval() {
  if (_display != NULL && _node_prefs != NULL) {
    static const uint8_t OPTS[] = { 0, 5, 10, 20, 30 };
    static const int OPTS_COUNT = 5;
    uint8_t idx = _node_prefs->eink_full_refresh_every;
    if (idx >= OPTS_COUNT) idx = 0;
    _display->setFullRefreshInterval(OPTS[idx]);
    _display->setPanelSleep(_node_prefs->eink_panel_sleep != 0);
  }
}

// Text size and Icon size (Settings > Display, NodePrefs ui_text_scale /
// ui_icon_scale), on the builds that offer them. Elsewhere the fields stay 0:
// the build's font scale and Auto icons, as stock.
void UITask::applyUiScale() {
  if (!_node_prefs) return;
#ifdef EINK_FONT_SCALE
  if (_display != NULL) _display->setUiScale(_node_prefs->ui_text_scale);
#endif
#if STATUS_ICONS_SCALED
  statusIconScaleSetting() = _node_prefs->ui_icon_scale;
#endif
}

void UITask::applySoundPrefs() {
#ifdef PIN_BUZZER
  if (_node_prefs) setBuzzerVolumeLevel(_node_prefs->buzzer_volume);   // with a sample at the new level
#endif
}

// Home's pages for the CLI, in the order Settings > Home pages lists them by
// default: their page_order bits (NodePrefs::HomePageBit). Status stands in the
// old Radio slot; Settings and Messages have no mask bit (always shown).
static const uint8_t CLI_PAGES[] = {
  NodePrefs::HPB_CLOCK, NodePrefs::HPB_FAVOURITES, NodePrefs::HPB_RADIO, NodePrefs::HPB_BLUETOOTH,
  NodePrefs::HPB_ADVERT, NodePrefs::HPB_SETTINGS, NodePrefs::HPB_MAP, NodePrefs::HPB_TOOLS,
  NodePrefs::HPB_QUICK_MSG, NodePrefs::HPB_SHUTDOWN };
static const int CLI_PAGE_N = sizeof(CLI_PAGES) / sizeof(CLI_PAGES[0]);
static uint16_t cliPageMask(uint8_t bit) {
  if (bit == NodePrefs::HPB_SETTINGS || bit == NodePrefs::HPB_QUICK_MSG) return 0;
  if (bit == NodePrefs::HPB_RADIO) return NodePrefs::HP_RADIO | NodePrefs::HP_GPS | NodePrefs::HP_SENSORS;
  return (uint16_t)(1u << bit);
}

// "pages": Home's pages in order, then the hidden ones. "set pages Clock,
// Status, Messages ...": that order, the pages named shown and the rest hidden
// (Settings and Messages always show: put last when left out).
static bool homePagesCli(NodePrefs* p, const char* cmd, char* reply, int n) {
  const bool set = !strncmp(cmd, "set pages", 9) && (!cmd[9] || cmd[9] == ' ');
  if (!set && strcmp(cmd, "pages") && strcmp(cmd, "get pages")) return false;
  uint8_t order[CLI_PAGE_N];
  int cnt = 0;
  auto have = [&](uint8_t b) { for (int i = 0; i < cnt; i++) if (order[i] == b) return true; return false; };
  auto known = [&](uint8_t b) { for (int i = 0; i < CLI_PAGE_N; i++) if (CLI_PAGES[i] == b) return true; return false; };
  uint16_t mask = p->home_pages_mask ? p->home_pages_mask : NodePrefs::HP_ALL;
  int o = 0;   // the reply so far, never past its end
  auto add = [&](const char* a, const char* b) { if (o < n - 1) { const int w = snprintf(reply + o, n - o, "%s%s", a, b); o = w < n - o ? o + w : n - 1; } };
  if (!set) {
    if (p->page_order_set == NodePrefs::PAGE_ORDER_MAGIC)
      for (int i = 0; i < NodePrefs::PAGE_ORDER_LEN; i++) {
        const uint8_t v = p->page_order[i];
        if (v < 1 || v > NodePrefs::HPB_COUNT) break;
        if (known(v - 1) && !have(v - 1)) order[cnt++] = v - 1;
      }
    for (int i = 0; i < CLI_PAGE_N; i++) if (!have(CLI_PAGES[i])) order[cnt++] = CLI_PAGES[i];
    add("> ", "");
    for (int pass = 0; pass < 2; pass++) {   // shown, then hidden
      bool first = true;
      for (int i = 0; i < cnt; i++) {
        const uint16_t m = cliPageMask(order[i]);
        if ((!m || (mask & m)) != (pass == 0)) continue;
        if (pass && first) add(" | hidden: ", "");
        add(first ? "" : ", ", NodePrefs::homePageLabel(order[i]));
        first = false;
      }
    }
    return true;
  }
  for (const char* c = cmd + 9; *c;) {   // names, split at commas or spaces
    while (*c == ' ' || *c == ',') c++;
    const char* e = c;
    while (*e && *e != ' ' && *e != ',') e++;
    if (e == c) break;
    int hit = -1;
    for (int i = 0; i < CLI_PAGE_N; i++) {
      const char* l = NodePrefs::homePageLabel(CLI_PAGES[i]);
      if ((int)strlen(l) == e - c && !strncasecmp(l, c, e - c)) hit = CLI_PAGES[i];
    }
    if (hit < 0) {
      add("Error, pages are: ", "");
      for (int i = 0; i < CLI_PAGE_N; i++) add(i ? ", " : "", NodePrefs::homePageLabel(CLI_PAGES[i]));
      return true;
    }
    if (!have((uint8_t)hit)) order[cnt++] = (uint8_t)hit;
    c = e;
  }
  if (!cnt) { snprintf(reply, n, "Error, set pages <names in order>"); return true; }
  for (int i = 0; i < CLI_PAGE_N; i++) {   // shown or hidden as named
    const uint16_t m = cliPageMask(CLI_PAGES[i]);
    if (have(CLI_PAGES[i])) mask |= m; else mask &= ~m;
  }
  mask |= NodePrefs::HP_RECENT;   // a retired page's bit: the mask never 0 (which is "all")
  const int named = cnt;
  for (int i = 0; i < CLI_PAGE_N; i++) if (!have(CLI_PAGES[i])) order[cnt++] = CLI_PAGES[i];
  memset(p->page_order, 0, sizeof(p->page_order));
  int j = 0;
  for (int i = 0; i < cnt; i++) p->page_order[j++] = order[i] + 1;
  const uint8_t retired[] = { NodePrefs::HPB_RECENT, NodePrefs::HPB_GPS, NodePrefs::HPB_SENSORS };
  for (uint8_t b : retired) if (j < NodePrefs::PAGE_ORDER_LEN) p->page_order[j++] = b + 1;
  p->page_order_set = NodePrefs::PAGE_ORDER_MAGIC;
  p->home_pages_mask = mask;
  the_mesh.savePrefs();
  snprintf(reply, n, named < cnt ? "OK (the rest hidden)" : "OK");
  return true;
}

// The console's keys for what this frontend applies itself (UiCoreHost::FrontKey).
int UITask::frontValue(uint8_t k) {
  switch (k) {
#ifdef BLE_PIN_CODE   // not on a board without Bluetooth (the Sharp's ESP-NOW build)
    case FK_BLUETOOTH: return isBluetoothEnabled() ? 0 : 1;
#endif
#ifdef PIN_BUZZER
    case FK_SOUND: return getBuzzerMode();
#endif
  }
  return -1;
}
void UITask::setFrontValue(uint8_t k, int v) {
  if (k == FK_BLUETOOTH) { if (v == 0) enableBluetooth(); else disableBluetooth(); }
#ifdef PIN_BUZZER
  if (k == FK_SOUND && _node_prefs) {
    soundctl::setMode(_node_prefs, buzzer, (uint8_t)v, isClientConnected());
    if (v == soundctl::MODE_ON) notify(UIEventType::ack);
  }
#endif
  _next_refresh = 0;
}

bool UITask::cliCommand(const char* command, char* reply, int n) {
#ifdef SOLO_HWTEST
  if (!the_mesh.cliIsRemote() && hwtestCli(command, reply, n)) return true;
#endif
#ifdef SOLO_TEST_HOOKS
  if (!the_mesh.cliIsRemote() && testCli(command, reply, n)) return true;
#endif
  if (remoteInput(command, reply, n)) return true;
  if (_node_prefs && homePagesCli(_node_prefs, command, reply, n)) {
#if FEAT_KID_MODE
    if (kidModeActive() && reply[0] == 'O' && reply[1] == 'K') {
      if (curr && !kidScreenAllowed(curr)) setCurrScreen(home);
      if (curr == home) wakeEink();
    }
#endif
    _next_refresh = 0;
    return true;
  }
  if (!settingscli::handle(*_core, command, reply, n)) return false;
  _next_refresh = 0;   // a screen showing the value draws it anew
  return true;
}

// The device driven from the configurator's live view (or the console): the
// same presses its own keys make, waking the screen as they do; a locked
// screen stays locked, its PIN asked as on the device.
//   input   "> keys": every board takes them -- a one-button board's UI turns
//           into the keys' one with the first, as with a CardKB, and back when
//           its button is used (oneButtonUi())
//   key <up|down|left|right|enter|cancel|next|prev|select|home|menu> [long]
//           a press of that key; "long" a held one (Enter held: the context menu)
//   btn <click|double|long|hold>   the one button's gestures (a one-button UI
//           only: on another, a gesture would turn it into one)
bool UITask::remoteInput(const char* cmd, char* reply, int n) {
  if (!strcmp(cmd, "input")) { snprintf(reply, n, "> keys"); return true; }
  if (!strncmp(cmd, "btn ", 4)) {
    static const struct { const char* name; OneButton::Gesture g; } G[] = {
      { "click", OneButton::CLICK }, { "double", OneButton::DOUBLE }, { "long", OneButton::LONG }, { "hold", OneButton::VERY_LONG },
    };
    if (!(UI_ONE_BUTTON || _ob_used) || hasCardKB()) { snprintf(reply, n, "Error, not a one-button UI: key <name>"); return true; }   // keys sent before: back to its own
    for (const auto& e : G) {
      if (strcmp(cmd + 4, e.name)) continue;
      oneButtonGesture(e.g);
      snprintf(reply, n, "OK");
      return true;
    }
    snprintf(reply, n, "Error, btn click/double/long/hold");
    return true;
  }
  if (!strncmp(cmd, "key ", 4)) {
    static const struct { const char* name; char key; } KEYS[] = {
      { "up", (char)KEY_UP }, { "down", (char)KEY_DOWN }, { "left", (char)KEY_LEFT }, { "right", (char)KEY_RIGHT },
      { "enter", (char)KEY_ENTER }, { "cancel", (char)KEY_CANCEL }, { "next", (char)KEY_NEXT },
      { "prev", (char)KEY_PREV }, { "select", (char)KEY_SELECT }, { "home", (char)KEY_HOME },
      { "menu", (char)KEY_CONTEXT_MENU },
    };
    const char* a = cmd + 4;
    const char* sp = strchr(a, ' ');
    const int len = sp ? (int)(sp - a) : (int)strlen(a);
    const bool hold = sp && !strcmp(sp + 1, "long");
    for (const auto& k : KEYS) {
      if ((int)strlen(k.name) != len || strncmp(k.name, a, len)) continue;
      if (!_remote_keys && (UI_ONE_BUTTON || _ob_used)) { _remote_keys = true; _ob_edit = false; _next_refresh = 0; }
      enqueueKey(hold ? handleLongPress(k.key) : checkDisplayOn(k.key));
      snprintf(reply, n, "OK");
      return true;
    }
    snprintf(reply, n, "Error, key up/down/left/right/enter/cancel/next/prev/select/home/menu [long]");
    return true;
  }
  return false;
}

#ifdef SOLO_TEST_HOOKS
#if FEAT_KID_MODE
bool UITask::pinBuffersClean() const {
  for (char c : _kb.buf) if (c != '\0') return false;
  return !settings || ((const SettingsScreen*)settings)->pinFirstClean();
}
#endif

// tools/hwtest.py's commands (ui-core/TestHooks.h has the shared ones):
//   ui  "> <screen>|<banner or ->|<locked 0/1>|<display on/off>|<banners so far>"
//   btn down|up  the one button (a one-button board) pressed / let go: its
//       gestures timed by OneButton as for the real one (remoteInput() has
//       the gestures themselves, and the keys)
//   screen on|off  the display on, or off as its timeout does
//   open <screen>  a screen, as its menu entry opens it (its goto); the names
//       are ui's. Only the ones that change nothing by being opened.
//   cardkb <hex>  the bytes a CardKB sends, plugged in or not
//   type [text]  typed on a physical keyboard; none: its submit key
bool UITask::testCli(const char* cmd, char* reply, int n) {
  if (!strncmp(cmd, "open ", 5)) {
    static const struct { const char* name; void (UITask::*go)(); } OPEN[] = {
      { "home", &UITask::gotoHomeScreen }, { "settings", &UITask::gotoSettingsScreen },
      { "messages", &UITask::gotoMessagesScreen }, { "tools", &UITask::gotoToolsScreen },
      { "nearby", &UITask::gotoNearbyScreen }, { "dashboard", &UITask::gotoDashboardConfig },
      { "auto-advert", &UITask::gotoAutoAdvertScreen }, { "battery", &UITask::gotoBatteryCurve },
      { "live-share", &UITask::gotoLiveShareScreen }, { "locator", &UITask::gotoLocatorScreen },
      { "trail", &UITask::gotoTrailScreen }, { "compass", &UITask::gotoCompassScreen },
      { "repeater", &UITask::gotoRepeaterScreen }, { "clock", &UITask::gotoClockTools },
      { "flashlight", &UITask::gotoFlashlight }, { "sos", &UITask::gotoSosScreen },
      { "bot", &UITask::gotoBotScreen },
#ifdef SOLO_HWTEST
      { "hwtest", &UITask::gotoHwTest },
#endif
    };
    for (const auto& e : OPEN) {
      if (strcmp(cmd + 5, e.name)) continue;
      (this->*e.go)();
      _next_refresh = 0;
      snprintf(reply, n, "OK");
      return true;
    }
    if (!strcmp(cmd + 5, "ringtone")) { gotoRingtoneEditor(); snprintf(reply, n, "OK"); return true; }
    if (!strcmp(cmd + 5, "status"))   { gotoStatusScreen(0); snprintf(reply, n, "OK"); return true; }
    if (!strncmp(cmd + 5, "admin ", 6)) {   // a repeater or room by its key's first 4 bytes
      uint8_t key[4];
      ContactInfo* c = strlen(cmd + 11) == 8 && mesh::Utils::fromHex(key, 4, cmd + 11) ? the_mesh.lookupContactByPubKey(key, 4) : nullptr;
      if (c) openAdminFor(*c, false);
      snprintf(reply, n, c ? "OK" : "Error, no such contact");
      return true;
    }
    snprintf(reply, n, "Error, open <screen>");
    return true;
  }
  if (!strncmp(cmd, "type", 4) && (!cmd[4] || cmd[4] == ' ')) {
    if (!cmd[4]) enqueueKey(checkDisplayOn(KEY_KB_ENTER));
    else for (const char* p = cmd + 5; *p; p++) enqueueKey(checkDisplayOn(*p));
    snprintf(reply, n, "OK");
    return true;
  }
#if UI_EXT_KEYBOARD
  if (!strncmp(cmd, "cardkb ", 7)) {   // the CardKB's bytes, in hex
    uint8_t b[32];
    const int len = (int)strlen(cmd + 7) / 2;
    if (len > (int)sizeof(b) || !mesh::Utils::fromHex(b, len, cmd + 7)) { snprintf(reply, n, "Error, cardkb <hex>"); return true; }
    for (int i = 0; i < len; i++) handleCardKBByte(b[i]);
    snprintf(reply, n, "OK");
    return true;
  }
#endif
  // "chat <slot>": a channel's history, as the Favourites dial opens it;
  // "histview": that list's state (MessagesScreen::testView).
  if (!strncmp(cmd, "chat ", 5)) {
    openChannelHistory((uint8_t)atoi(cmd + 5));
    _next_refresh = 0;
    snprintf(reply, n, "OK");
    return true;
  }
  if (!strcmp(cmd, "histview")) {
    ((MessagesScreen*)messages_screen)->testView(reply, n);
    return true;
  }
  if (!strcmp(cmd, "nap battery") || !strcmp(cmd, "nap usb")) {
    s_nap_as_on_battery = cmd[4] == 'b';
    snprintf(reply, n, "OK");
    return true;
  }
  if (!strcmp(cmd, "screen on") || !strcmp(cmd, "screen off")) {
    if (!_display) { snprintf(reply, n, "Error, no display"); return true; }
    if (cmd[8] == 'n') { checkDisplayOn(0); }
    else { _display->turnOff(); }
    _next_refresh = 0;
    snprintf(reply, n, "OK");
    return true;
  }
  if (!strcmp(cmd, "btn down") || !strcmp(cmd, "btn up")) {
#if defined(PIN_USER_BTN) && !UI_HAS_JOYSTICK
    _test_btn = cmd[4] == 'd';   // "btn down": its 'd' is at 4
    snprintf(reply, n, "OK");
#else
    snprintf(reply, n, "Error, not a one-button board");
#endif
    return true;
  }
  if (!strcmp(cmd, "ui")) {
    const struct { UIScreen* s; const char* name; } SCREENS[] = {
      { splash, "splash" }, { home, "home" }, { settings, "settings" }, { messages_screen, "messages" },
      { tools_screen, "tools" }, { ringtone_edit, "ringtone" }, { bot_screen, "bot" }, { admin_screen, "admin" },
      { nearby_screen, "nearby" }, { dashboard_config, "dashboard" }, { auto_advert_screen, "auto-advert" },
      { batt_curve_screen, "battery" }, { live_share_screen, "live-share" }, { sos_screen, "sos" },
      { locator_screen, "locator" }, { trail_screen, "trail" }, { compass_screen, "compass" },
      { status_screen, "status" }, { repeater_screen, "repeater" }, { clock_tools, "clock" },
      { flashlight, "flashlight" },
#ifdef SOLO_HWTEST
      { hwtest_screen, "hwtest" },
#endif
    };
    const char* name = "?";
    for (const auto& e : SCREENS) if (e.s && e.s == curr) { name = e.name; break; }
    char where[32];
    textfit::copy(where, sizeof(where), name);
    if (curr && curr == home) {   // Home's page too: "home/tools"
      static const char* const PAGES[] = { "clock", "favourites", "status", "bluetooth", "advert", "settings",
                                           "map", "tools", "quick", "shutdown", "?", "lock" };
      const uint8_t pg = ((HomeScreen*)home)->page();
      snprintf(where, sizeof(where), "home/%s", pg < sizeof(PAGES) / sizeof(PAGES[0]) ? PAGES[pg] : "?");
    }
    snprintf(reply, n, "> %s|%s|%d|%s|%u", where, alertShowing() ? _alert : "-", _locked ? 1 : 0,
             (_display && _display->isOn()) ? "on" : "off", (unsigned)_alert_seq);
    return true;
  }
  return testhooks::handle(*_core, cmd, reply, n);
}
#endif

void UITask::setBuzzerVolumeLevel(uint8_t level) {
#ifdef PIN_BUZZER
  if (_node_prefs == NULL) return;
  soundctl::setVolume(_node_prefs, buzzer, level);
  _next_refresh = 0;
#endif
}

void UITask::toggleBuzzer() {
  #ifdef PIN_BUZZER
    if (!_node_prefs) return;
    soundctl::toggle(_node_prefs, buzzer, isClientConnected());   // out of Auto and back to it
    if (!buzzer.isQuiet()) notify(UIEventType::ack);
    the_mesh.savePrefs();
    showAlert(soundctl::mode(_node_prefs) == soundctl::MODE_AUTO ? TR("Sound: Auto") : buzzer.isQuiet() ? TR("Sound: Off") : TR("Sound: On"), 800);
    _next_refresh = 0;
  #endif
}

int UITask::getBuzzerMode() {
#ifdef PIN_BUZZER
  return soundctl::mode(_node_prefs);
#else
  return 1;
#endif
}

void UITask::cycleBuzzerMode() {
#ifdef PIN_BUZZER
  if (!_node_prefs) return;
  int mode = getBuzzerMode();
  mode = (mode + 1) % soundctl::MODE_COUNT;  // ON → OFF → Auto → ON
  soundctl::setMode(_node_prefs, buzzer, (uint8_t)mode, isClientConnected());
  if (mode == soundctl::MODE_ON) notify(UIEventType::ack);
  static const char* labels[] = { TRN("Sound: On"), TRN("Sound: Off"), TRN("Sound: Auto") };
  showAlert(i18n::tr(labels[mode]), 800);
  _next_refresh = 0;
#endif
}
