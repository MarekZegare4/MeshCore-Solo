#pragma once
#include "../TextFit.h"
// Included into UITask.cpp only, where it stands (it uses what is defined above it).
// Settings: the schema-driven pages and the hand-built ones (Privacy ...).

// ── Rows that aren't in the schema ───────────────────────────────────────────

static lv_obj_t* s_kb_main_dd = nullptr;
static lv_obj_t* s_kb_alt_dd = nullptr;

static void onKeyboardAlphabet(lv_event_t* e) {
  (void)e;
#if FEAT_KID_MODE
  if (s_ui && s_ui->kidModeActive()) return;
#endif
  s_ui->setKeyboardAlphabets(choiceSelected(s_kb_main_dd), choiceSelected(s_kb_alt_dd));
}

static void onKeyboardType(lv_event_t* e) {   // a keyboard up later is of the new one
#if FEAT_KID_MODE
  if (s_ui && s_ui->kidModeActive()) return;
#endif
  NodePrefs* p = the_mesh.getNodePrefs();
  p->keyboard_type = (uint8_t)choiceSelected((lv_obj_t*)lv_event_get_target(e));
  prefsSave();
}

static void onGpsSwitch(lv_event_t* e) {
#if FEAT_KID_MODE
  if (s_ui && s_ui->kidModeActive()) return;
#endif
  s_ui->setGps(lv_obj_has_state((lv_obj_t*)lv_event_get_target(e), LV_STATE_CHECKED));
}

// ── Schema-driven settings (ui-core/SettingsSchema.h) ─────────────────────────

// Settings > Display: ui-new's Message alert as a switch -- the banner, or
// none (Normal / Off; the L2 has no corner for Compact's envelope).
static void onMsgBannerSwitch(lv_event_t* e) {
#if FEAT_KID_MODE
  if (s_ui && s_ui->kidModeActive()) return;
#endif
  s_ui->setMsgBanner(lv_obj_has_state((lv_obj_t*)lv_event_get_target(e), LV_STATE_CHECKED));
}
void UITask::msgBannerRow(lv_obj_t* card) {
  switchRow(card, TR("Message banner"), TR("A new message drops in from the top"), !_prefs || _prefs->msg_alert != NodePrefs::MSG_ALERT_OFF, onMsgBannerSwitch);
}
void UITask::setMsgBanner(bool on) {
  if (!_prefs) return;
  _prefs->msg_alert = on ? NodePrefs::MSG_ALERT_NORMAL : NodePrefs::MSG_ALERT_OFF;
  prefsSave();
}

static void onSchemaSwitch(lv_event_t* e) {
#if FEAT_KID_MODE
  if (s_ui && s_ui->kidModeActive()) return;
#endif
  s_ui->setSchemaValue((int)(uintptr_t)lv_event_get_user_data(e),
                       lv_obj_has_state((lv_obj_t*)lv_event_get_target(e), LV_STATE_CHECKED) ? 1 : 0);
}
static void onSchemaDropdown(lv_event_t* e) {
#if FEAT_KID_MODE
  if (s_ui && s_ui->kidModeActive()) return;
#endif
  s_ui->setSchemaValue((int)(uintptr_t)lv_event_get_user_data(e),
                       choiceSelected((lv_obj_t*)lv_event_get_target(e)));
}
static void onOpenSchemaPage(lv_event_t* e) {
  s_nav_section = -1;   // from Settings: all of a page
  s_ui->showSchemaSettings((int)(uintptr_t)lv_event_get_user_data(e));
}
static void onPruneContacts(lv_event_t* e) { (void)e; s_ui->pruneContacts(); }
static void onOpenQuickMsgs(lv_event_t* e);
static void onPinSetup(lv_event_t* e);   // DeviceScreen.h
#if FEAT_KID_MODE
static void onKidChannel(lv_event_t* e);
static void onKidModeRow(lv_event_t* e);
#endif
static void onBattCurve(lv_event_t* e) { (void)e; s_ui->showBattCurve(); }
static void onOpenOta(lv_event_t* e);    // OtaScreen.h
static void bluetoothRow(lv_obj_t* body);
static void onVolumeSlider(lv_event_t* e) {
#if FEAT_KID_MODE
  if (s_ui && s_ui->kidModeActive()) return;
#endif
  s_ui->setSoundVolume((int)lv_slider_get_value((lv_obj_t*)lv_event_get_target(e)));
}


// Map tools > Trail / Share / Alert options: that section of the Map options.
void UITask::showMapOptions(uint8_t section) {
  s_nav_section = section;
  showSchemaSettings(settings::PG_NAV);
}

void UITask::showSchemaSettings(int page) {
  if (page == settings::PG_NAV && !_nav_back) s_opts_from_map = _screen == SCR_MAP;
  _screen = SCR_SETTINGS_NAV;
  _settings_page = (uint8_t)(page < PG_ALL ? page : 0);
  buildSchemaSettings();
}

// Contacts > prune now: first tap shows how many, the second (within 3 s) removes them.
void UITask::pruneContacts() {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  int n = the_mesh.countStaleContacts();
  if (n == 0) {
    showToast(_prefs && _prefs->contact_expiry_idx == 0 ? TR("Contact expiry is off") : TR("No inactive contacts"));
    return;
  }
  char ask[40];
  textfit::fmt(ask, sizeof(ask), TRP("Remove %d contact?", "Remove %d contacts?", n), n);
  if (!tapConfirmed(_prune_lbl, ask)) return;
  int removed = the_mesh.pruneStaleContacts();
  char t[40];
  textfit::fmt(t, sizeof(t), TRP("Removed %d contact", "Removed %d contacts", removed), removed);
  showToast(t);
}

void UITask::applyDisplayPrefs() {
  if (!_prefs) return;
  if (_prefs->display_brightness_pct) lvport::setBacklightPct(_prefs->display_brightness_pct);
  else if (_display) _display->setBrightness(_prefs->display_brightness);
}

// Brightness sliders (Settings > Display, the quick panel), saved on release.
// The knob moves with the finger at once; the backlight (four writes to the
// LP5814 on the I2C bus the touch panel is read on) follows at most every
// BRIGHT_MS, the latest value only -- set on every touch read, they made the
// knob stutter. Let go: set and saved at once.
static const uint32_t BRIGHT_MS = 40;
static lv_timer_t* s_bright_tmr = nullptr;
static int32_t s_bright_want = -1;
static void brightApply(lv_timer_t* t) {   // once, BRIGHT_MS after a change
  lv_timer_delete(t);
  s_bright_tmr = nullptr;
  if (s_bright_want >= 0) s_ui->setBrightnessPct((uint8_t)s_bright_want, false);
}
static void onBrightnessSlider(lv_event_t* e) {
#if FEAT_KID_MODE
  if (s_ui && s_ui->kidModeActive()) return;
#endif
  lv_obj_t* sl = (lv_obj_t*)lv_event_get_target(e);
  s_bright_want = lv_slider_get_value(sl);
  if (lv_event_get_code(e) == LV_EVENT_RELEASED) {
    if (s_bright_tmr) { lv_timer_delete(s_bright_tmr); s_bright_tmr = nullptr; }
    s_ui->setBrightnessPct((uint8_t)s_bright_want, true);
    return;
  }
  if (!s_bright_tmr) s_bright_tmr = lv_timer_create(brightApply, BRIGHT_MS, NULL);
}

uint8_t UITask::brightnessPct() const {
  if (_prefs->display_brightness_pct) return _prefs->display_brightness_pct;
  return _prefs->display_brightness ? _prefs->display_brightness * 25 : 5;
}

void UITask::setBrightnessPct(uint8_t pct, bool save) {
  if (!_prefs) return;
  _prefs->display_brightness_pct = pct;
  _prefs->display_brightness = (uint8_t)((pct + 12) / 25 > 4 ? 4 : (pct + 12) / 25);   // nearest level, for anything reading it
  applyDisplayPrefs();
  if (save) prefsSave();
}

// Every screen is built in the theme's colours: a new one starts afresh.
static void onThemeChoice(lv_event_t* e) {
#if FEAT_KID_MODE
  if (s_ui && s_ui->kidModeActive()) return;
#endif
  const bool light = choiceSelected((lv_obj_t*)lv_event_get_target(e)) == 1;
  if (light == theme::s_light) return;
  lvport::saveLight(light);
  restartScreen(light ? TR("Starting in the light theme.") : TR("Starting in the dark theme."));
}

static void onTapWake(lv_event_t* e) {
#if FEAT_KID_MODE
  if (s_ui && s_ui->kidModeActive()) return;
#endif
  s_ui->setTapWake(lv_obj_has_state((lv_obj_t*)lv_event_get_target(e), LV_STATE_CHECKED));
}

void UITask::setTapWake(bool on) {
  _tap_wake = on;
  lvport::saveTapWake(on);
}

// The console's keys for what this frontend keeps or applies itself
// (UiCoreHost::FrontKey).
int UITask::frontValue(uint8_t k) {
  switch (k) {
    case FK_BLUETOOTH: return isBluetoothEnabled() ? 0 : 1;
#ifdef PIN_BUZZER
    case FK_SOUND:     return _prefs ? soundctl::mode(_prefs) : -1;
#endif
    case FK_TAP_WAKE:  return _tap_wake ? 0 : 1;
    case FK_THEME:     return theme::s_light ? 1 : 0;
    case FK_ACCENT:    return theme::s_accent;
    case FK_WIFI:      return lvport::wifiAllowed() ? 0 : 1;
  }
  return -1;
}
const char* UITask::frontChoice(uint8_t k, int i) {   // the rest: SettingsCli
  return k == FK_ACCENT && i >= 0 && i < theme::ACCENT_COUNT ? i18n::tr(theme::ACCENTS[i].name) : nullptr;   // English in the CLI's scope
}
int UITask::savedWifiCount() { return lvport::wifiSavedCount(); }
const char* UITask::savedWifiName(int i) { const lvport::WifiNet* w = lvport::wifiSaved(i); return w ? w->ssid : nullptr; }
const char* UITask::savedWifiPass(int i) { const lvport::WifiNet* w = lvport::wifiSaved(i); return w ? w->pass : nullptr; }
void UITask::forgetSavedWifi(int i) {
  if (!lvport::wifiSaved(i)) return;
  lvport::forgetWifi(i);
  wifiDropPending();
  if (_screen == SCR_MAP) mapLiveBegin();
}
void UITask::addSavedWifi(const char* ssid, const char* pass) {
  if (s_wifi_test_ms) { s_wifi_test_ms = 0; wifiTestClear(); if (wifiCanStop()) lvport::netEnd(); }
  else lvport::wifiClearKept();
  lvport::saveWifi(ssid, pass);
}

// A new theme restarts the device, as from Settings > Display: a moment after
// the console's "OK" has gone out -- from the loop (themeRestartTick()), not an
// LVGL timer: with the screen off LVGL's timers don't run, and the restart
// waited for the next wake.
void UITask::themeRestartTick() {
  if (!_theme_restart_ms || (int32_t)(millis() - _theme_restart_ms) < 0) return;
  _theme_restart_ms = 0;
  wake();   // the reason shown, not a dark screen going away
  restartScreen(theme::s_light ? TR("Starting in the dark theme.") : TR("Starting in the light theme."));
}
void UITask::setFrontValue(uint8_t k, int v) {
  switch (k) {
    case FK_BLUETOOTH: if (v == 0) enableBluetooth(); else disableBluetooth(); break;
    case FK_SOUND:     setSoundMode(v); break;
    case FK_TAP_WAKE:  setTapWake(v == 0); break;
    case FK_THEME:
      if ((v == 1) != theme::s_light) { lvport::saveLight(v == 1); _theme_restart_ms = (millis() + 300) | 1; }
      break;
    case FK_ACCENT:    setAccent(v); break;
    case FK_WIFI:      wifiSetAllowed(v == 0); break;
  }
}

static void onClockSet(lv_event_t* e)     { (void)e; s_ui->clockSetPopup(); }

void UITask::buildSchemaSettings() {
  static const char* const OWN[] = { TRN("Keyboard"), TRN("About"), TRN("Display"), TRN("Power"), TRN("Time & units"), TRN("Coverage map") };
  const char* title = _settings_page >= PG_KEYBOARD ? i18n::tr(OWN[_settings_page - PG_KEYBOARD])
                    : _settings_page == settings::PG_PRIVACY ? TR("Adverts & privacy")   // with Auto-advert here
                    : settings::pageTitle(_settings_page);
  if (_settings_page == settings::PG_NAV && s_nav_section >= 0)
    title = s_nav_section == settings::SEC_TRAIL ? TR("Trail options")
          : s_nav_section == settings::SEC_LIVE_SHARE ? TR("Share options") : TR("Alert options");
  lv_obj_t* body = newScreen(title, true);
  _prune_lbl = nullptr;
  switch (_settings_page) {
    case PG_KEYBOARD: buildKeyboardPage(body);
#if FEAT_KID_MODE
      kidLockUi(body);
#endif
      return;
    case PG_ABOUT:    buildAboutPage(body); return;
    case PG_COVERAGE: buildCoveragePage(body);
#if FEAT_KID_MODE
      kidLockUi(body);
#endif
      return;
    case PG_DISPLAY: {
      lv_obj_t* g = group(body, TR("SCREEN"));
      schemaRow(g, SETTING(display_brightness));
      schemaRow(g, SETTING(auto_off_secs));
      schemaRow(g, SETTING(msg_wake));
#if UI_TOUCH
      switchRow(g, TR("Tap to wake"), TR("Off: only the top button wakes it"), _tap_wake, onTapWake);
#endif
      g = group(body, TR("LOCK"));
      schemaRow(g, SETTING(auto_lock));
      listRow(g, TR("Screen PIN"), pinSet() ? TR("On  -  asked when the screen wakes") : TR("Off"), onPinSetup, NULL);
#if FEAT_KID_MODE
      lv_obj_t* kid_row = nullptr;
      {
        char ch_sub[40];
        const uint8_t kc = the_mesh.kidAllowedChannel();
        ChannelDetails cd;
        if (kc != NodePrefs::NO_CHANNEL && the_mesh.getChannel(kc, cd) && cd.name[0]) textfit::copy(ch_sub, sizeof(ch_sub), cd.name);
        else textfit::copy(ch_sub, sizeof(ch_sub), TR("(none)"));
        listRow(g, TR("Kid channel"), ch_sub, onKidChannel, NULL);
        kid_row = listRow(g, TR("Kid mode"), kidModeActive() ? TR("On  -  PIN to unlock") : TR("Off"), onKidModeRow, NULL);
      }
#endif
      g = group(body, TR("LOOK"));
      choiceRow(g, TR("Theme"), TR("Changing it restarts the device"), TR("Dark\nLight"), theme::s_light ? 1 : 0, onThemeChoice);
      accentRow(g);   // DeviceScreen.h
      schemaRow(g, SETTING(signal_show));
#if FEAT_KID_MODE
      kidLockUi(body, kid_row);
#endif
      return;
    }
    case PG_POWER: {   // one group: the page title says it (the GPS's power saving is under GPS > Options)
      lv_obj_t* g = group(body, nullptr);
      schemaRow(g, SETTING(batt_display_mode));
      schemaRow(g, SETTING(low_batt_mv));
      static const char* SRC[] = { TRN("Built in"), TRN("Set by hand"), TRN("Learned") };
      lv_obj_t* bc = listRow(g, TR("Battery curve"), i18n::tr(SRC[_prefs ? battlearn::source(_prefs->batt_curve_mv, _prefs->batt_curve_src) : 0]),
              onBattCurve, NULL);
#if BATT_LEARN
      schemaRow(g, SETTING(batt_learn));
#endif
      kidLockUi(body, bc);
      return;
    }
    case PG_TIME: {
      for (uint8_t sec : { settings::SEC_TIME, settings::SEC_UNITS }) {
        lv_obj_t* g = group(body, settings::sectionTitle(sec));
        if (sec == settings::SEC_TIME) {
          char now[24];
          clockText(now, sizeof(now));
          listRow(g, TR("Clock"), now, onClockSet, NULL);
        }
        for (int i = 0; i < settings::COUNT; i++) if (settings::ALL[i].section == sec) schemaRow(g, i);
      }
#if FEAT_KID_MODE
      kidLockUi(body);
#endif
      return;
    }
  }
  schemaRows(body, _settings_page);
  if (_settings_page == settings::PG_SOUND) then(&UITask::schemaExtras, settings::PG_SOUND);   // after its groups
  if (_settings_page == settings::PG_MESSAGES) then(&UITask::schemaExtras, settings::PG_MESSAGES);
}

// ── GPS > Options: the fixed position; Bluetooth: its PIN; factory reset ───────

static void onOwnPos(lv_event_t* e)     { (void)e; s_ui->ownPositionPopup(); }
static void onOwnPosPick(lv_event_t* e) { s_ui->ownPositionPick((int)(uintptr_t)lv_event_get_user_data(e)); }
static void onOwnPosKb(lv_event_t* e)   { s_ui->ownPositionDone(lv_event_get_code(e) == LV_EVENT_READY); }
static void onBlePin(lv_event_t* e)     { (void)e; s_ui->blePinPopup(); }
static void onBlePinKb(lv_event_t* e)   { s_ui->blePinDone(lv_event_get_code(e) == LV_EVENT_READY); }

enum : int { OWNPOS_TYPE, OWNPOS_WAYPOINTS, OWNPOS_CLEAR, OWNPOS_WP0 = 100 };

// The Fixed position row's value (GPS > Options).
void UITask::ownPositionText(char* sub, size_t n) {
  int32_t lat, lon;
  if (_core->gpsEnabled()) textfit::copy(sub, n, TR("From the GPS while it's on"));
  else if (_core->fixedPosition(lat, lon)) geo::fmtLatLon(sub, n, lat, lon, true);
  else textfit::copy(sub, n, TR("Not set"));
}

void UITask::ownPositionPopup() {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  if (_core->gpsEnabled()) { showToast(TR("The GPS sets your position while it's on"), 2500); return; }
  int32_t lat, lon;
  bool have = _core->fixedPosition(lat, lon);
  lv_obj_t* g = group(navPopupPanel(TR("Fixed position"), false), nullptr);
  listRow(g, TR("Type coordinates"), TR("Latitude, longitude in degrees"), onOwnPosPick, (void*)(uintptr_t)OWNPOS_TYPE);
  if (_core->waypoints.count() > 0) {
    char sub[24];
    textfit::fmt(sub, sizeof(sub), TR("%d saved"), _core->waypoints.count());
    listRow(g, TR("From a waypoint"), sub, onOwnPosPick, (void*)(uintptr_t)OWNPOS_WAYPOINTS);
  }
  if (have) actionRow(g, TR("Clear"), onOwnPosPick, (void*)(uintptr_t)OWNPOS_CLEAR);
}

void UITask::ownPositionPick(int code) {
  const WaypointModel& wp = _core->waypoints;
  if (code == OWNPOS_TYPE) {
    int32_t lat, lon;
    char cur[32] = "";
    if (_core->fixedPosition(lat, lon)) geo::fmtLatLon(cur, sizeof(cur), lat, lon, true);
    TextEntry t = { TR("Fixed position"), onOwnPosKb };
    t.text = cur;
    t.hint = "50.06143, 19.93658";
    t.max_bytes = 31;
    t.accepted = "0123456789.,- ";
    t.symbols = true;
    navTextEntry(t);
    return;
  }
  if (code == OWNPOS_WAYPOINTS) {
    lv_obj_t* list = scrollList(navPopupPanel(TR("From a waypoint"), true));
    for (int i = 0; i < wp.count(); i++) {
      const Waypoint& w = wp.at(i);
      char title[WAYPOINT_LABEL_LEN + 8], sub[40];
      textfit::fmt(title, sizeof(title), UI_SYMBOL_FLAG "  %s", w.label[0] ? w.label : TR("(unnamed)"));
      geo::fmtLatLon(sub, sizeof(sub), w.lat_1e6, w.lon_1e6, true);
      listRow(list, title, sub, onOwnPosPick, (void*)(uintptr_t)(OWNPOS_WP0 + i));
    }
    return;
  }
  if (code == OWNPOS_CLEAR) _core->setFixedPosition(0, 0);
  else if (code >= OWNPOS_WP0 && code - OWNPOS_WP0 < wp.count())
    _core->setFixedPosition(wp.at(code - OWNPOS_WP0).lat_1e6, wp.at(code - OWNPOS_WP0).lon_1e6);
  navClosePopup();
  if (_screen == SCR_GPS) buildGps();
}

void UITask::ownPositionDone(bool ok) {
  if (ok && _nav_ta) {
    int32_t lat, lon;
    if (!geo::parseLatLon(lv_textarea_get_text(_nav_ta), lat, lon) || (!lat && !lon)) {
      showToast(TR("Type it as latitude, longitude"));
      return;   // the field stays, to fix it
    }
    _core->setFixedPosition(lat, lon);
  }
  navClosePopup();
  if (ok && _screen == SCR_GPS) buildGps();
}

void UITask::blePinPopup() {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  if (!_prefs) return;
  char cur[8] = "";
  if (_prefs->ble_pin) snprintf(cur, sizeof(cur), "%06lu", (unsigned long)_prefs->ble_pin);
  TextEntry t = { TR("Bluetooth PIN"), onBlePinKb };
  t.text = cur;
  t.hint = TR("6 digits, empty for a random one");
  t.max_bytes = 6;
  t.accepted = "0123456789";
  t.symbols = true;
  navTextEntry(t);
}

void UITask::blePinDone(bool ok) {
  if (ok && _nav_ta) {
    const char* t = lv_textarea_get_text(_nav_ta);
    if ((t[0] && strlen(t) != 6) || !_core->setBlePin((uint32_t)strtoul(t, nullptr, 10))) {
      showToast(TR("Six digits, not starting with 0"));
      return;
    }
    showToast(TR("Used from the next start"), 2000);
  }
  navClosePopup();
}

// Time & units > Clock: the local date and time on wheels (year, month, day,
// hour, minute), as the alarm's; asked first when that puts it more than a few
// minutes back (UiCore::CLOCK_ASK_BACK). A day past the month's end is its last.
static lv_obj_t* s_clk_w[5];   // year (from 2024), month, day, hour, minute
static void onClockWheel(lv_event_t* e) { (void)e; }
static void onClockSetGo(lv_event_t* e)   { (void)e; s_ui->clockSetDone(true); }
static void onClockSetBack(lv_event_t* e) { (void)e; s_ui->clockSetApply(); }

void UITask::clockText(char* b, size_t n) {
  struct tm t;
  if (_core->localNow(t))
    snprintf(b, n, "%04d-%02d-%02d %02d:%02d", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min);
  else textfit::copy(b, n, TR("Not set"));
}

void UITask::clockSetPopup() {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  struct tm t;
  if (!_core->localNow(t)) { memset(&t, 0, sizeof(t)); t.tm_year = 126; t.tm_mday = 1; t.tm_hour = 12; }   // unset: 2026-01-01 12:00
  int y = t.tm_year + 1900 - 2024;
  if (y < 0) y = 0;
  if (y > 35) y = 35;
  lv_obj_t* panel = navPopupPanel(TR("Clock"), false);
  lv_obj_t* r = centerRow(panel);
  lv_obj_set_style_pad_column(r, 2, 0);
  using clockview::wheel;
  const int W = 46;
  s_clk_w[0] = wheel(r, 36, y, onClockWheel, 0, 24);
  label(r, "-", THEME_FONT_LARGE, theme::TEXT_MUTED);
  s_clk_w[1] = wheel(r, 12, t.tm_mon, onClockWheel, 1, 1);
  label(r, "-", THEME_FONT_LARGE, theme::TEXT_MUTED);
  s_clk_w[2] = wheel(r, 31, t.tm_mday - 1, onClockWheel, 2, 1);
  lv_obj_t* gap = lv_obj_create(r);
  styleSurface(gap, theme::BG);
  lv_obj_set_size(gap, 6, 1);
  s_clk_w[3] = wheel(r, 24, t.tm_hour, onClockWheel, 3);
  clockview::colon(r);
  s_clk_w[4] = wheel(r, 60, t.tm_min, onClockWheel, 4);
  for (lv_obj_t* w : s_clk_w) lv_obj_set_width(w, W);
  noteLabel(panel, TR("Year - month - day, hour : minute; local time."));
  lv_obj_t* b = lv_button_create(panel);
  lv_obj_set_size(b, LV_PCT(100), 40);
  lv_obj_set_style_shadow_width(b, 0, 0);
  lv_obj_set_style_radius(b, theme::RADIUS, 0);
  lv_obj_set_style_bg_color(b, lv_color_hex(theme::ACCENT), 0);
  lv_obj_add_event_cb(b, onClockSetGo, LV_EVENT_CLICKED, NULL);
  lv_obj_center(label(b, TR("Set the clock"), THEME_FONT_BODY, theme::TEXT));
}

void UITask::clockSetDone(bool ok) {
  if (!ok || !_prefs || !s_clk_w[0] || !_nav_overlay) { navClosePopup(); return; }
  static const uint8_t DAYS[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
  using clockview::wheelValue;
  const int y = 2024 + wheelValue(s_clk_w[0]), mo = 1 + wheelValue(s_clk_w[1]);
  int d = 1 + wheelValue(s_clk_w[2]);
  int last = DAYS[mo - 1];
  if (mo == 2 && y % 4 == 0 && (y % 100 != 0 || y % 400 == 0)) last = 29;
  if (d > last) d = last;
  const uint32_t utc = utcFromLocal(*_prefs, y, mo, d, wheelValue(s_clk_w[3]), wheelValue(s_clk_w[4]), 0);
  if (!utc || clockrange::tooLate(utc)) { showToast(TR("Not a date")); return; }
  _clock_pending = utc;
  uint32_t back = UiCore::clockBackBy(utc);
  if (back <= UiCore::CLOCK_ASK_BACK) { clockSetApply(); return; }
  char title[32], span[16], text[200];
  UiCore::clockBackSpan(span, sizeof(span), back);
  textfit::fmt(title, sizeof(title), TR("Clock %s back?"), span);
  textfit::fmt(text, sizeof(text), TR("Other nodes keep the newest time they had from this one: for %s they won't take "
                                  "its adverts (a new name or position) or its logins to repeaters and rooms. Messages go as usual."), span);
  confirmBody(navPopupPanel(title, false), text, TR("Set the clock"), onClockSetBack, 0);
}

void UITask::clockSetApply() {
  navClosePopup();
  _core->setClock(_clock_pending);
  showToast(TR("Clock set"), 1500);
  if (_screen == SCR_SETTINGS_NAV && _settings_page == PG_TIME) rebuildSchemaSettings();
}

void UITask::factoryResetStep(int stage) {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  if (stage == 1)
    confirmBody(navPopupPanel(TR("Factory reset?"), false),
                TR("Erases contacts, channels, messages, settings and this node's keys. The SD card is left as it is."),
                TR("Continue"), onFactoryReset, 2);
  else if (stage == 2)
    confirmBody(navPopupPanel(TR("Erase everything?"), false),
                TR("This can't be undone. The device restarts as a new node."),
                i18n::Join(LV_SYMBOL_TRASH "  ", TR("Erase")), onFactoryReset, 3);
  else {
    navClosePopup();
    _core->factoryReset();   // restarts; back here only if the erase failed
    showToast(TR("Erase failed"));
  }
}

// The companion CLI's settings keys (ui-core/SettingsCli.h); a Settings page
// open on the screen is built again with the new value.
bool UITask::cliCommand(const char* command, char* reply, int n) {
  // The device driven from the configurator's live view (or the console):
  // "input" says how ("> touch"); a locked screen stays locked.
  if (!strcmp(command, "input")) { snprintf(reply, n, "> touch"); return true; }
  // "touch <x> <y>": the finger there, put down or moved; "touch up": lifted.
  if (!strncmp(command, "touch ", 6)) {
    int x, y;
    if (!strcmp(command + 6, "up")) lvport::ledTouchUp();
    else if (sscanf(command + 6, "%d %d", &x, &y) != 2) { snprintf(reply, n, "Error: touch x y, touch up"); return true; }
    else {
      if (!_display || !_display->isOn()) wake();
      lvport::ledTouch(constrain(x, 0, 319), constrain(y, 0, 239));
    }
    snprintf(reply, n, "OK");
    return true;
  }
  // "tap <x> <y> [ms]" (a hold: ms, 600 and over), "swipe <x0> <y0> <x1> <y1> [ms]": a
  // finger on the screen (320x240, landscape), as the panel would report it.
  if (!strncmp(command, "tap ", 4) || !strncmp(command, "swipe ", 6)) {
    int v[5] = { 0, 0, 0, 0, 0 };
    const bool tap = command[0] == 't';
    const int k = sscanf(command + (tap ? 4 : 6), "%d %d %d %d %d", &v[0], &v[1], &v[2], &v[3], &v[4]);
    if (tap ? k < 2 : k < 4) { snprintf(reply, n, "Error: %s", tap ? "tap x y [ms]" : "swipe x0 y0 x1 y1 [ms]"); return true; }
    if (!_display || !_display->isOn()) wake();
    if (tap) lvport::fakeTouch(v[0], v[1], v[0], v[1], k > 2 ? v[2] : 80);
    else lvport::fakeTouch(v[0], v[1], v[2], v[3], k > 4 ? v[4] : 300);
    snprintf(reply, n, "OK");
    return true;
  }
#ifdef SOLO_TEST_HOOKS
  if (!the_mesh.cliIsRemote() && testCommand(command, reply, n)) return true;   // TestCommands.h
#endif
#if HAS_SDR
  if (iqCommand(command, reply, n)) return true;   // UsbRxScreen.h
#endif
#if FEAT_KID_MODE
  const bool was_kid = kidModeActive();
#endif
  if (!settingscli::handle(*_core, command, reply, n)) return false;
  // The open page shows the new value; a read ("get", "keys") changes nothing.
#if FEAT_KID_MODE
  if (_screen == SCR_SETTINGS_NAV && !strncmp(command, "set ", 4) && was_kid == kidModeActive()) rebuildSchemaSettings();
#else
  if (_screen == SCR_SETTINGS_NAV && !strncmp(command, "set ", 4)) rebuildSchemaSettings();
#endif
  return true;
}

// What a page adds to its schema groups, once they are there.
void UITask::schemaExtras(int page) {
  if (page == settings::PG_SOUND) buildSoundRows(_body, false);   // the melodies
  if (page == settings::PG_MESSAGES) {
    lv_obj_t* c = s_sec_card[settings::SEC_CONTACTS];   // the action that goes with "Contact expiry"
    if (c) _prune_lbl = actionRow(c, i18n::Join(LV_SYMBOL_TRASH "  ", TR("Remove inactive contacts")), onPruneContacts, NULL, theme::FAIL);
    char sub[80];
    textfit::fmt(sub, sizeof(sub), TR("%d of %d set  -  sent with one press"), msgtext::quickUsed(_prefs), msgtext::QUICK_COUNT);
    if (lv_obj_t* m = s_sec_card[settings::SEC_MESSAGES]) listRow(m, TR("Quick messages"), sub, onOpenQuickMsgs, NULL);
  }
#if FEAT_KID_MODE
  kidLockUi(_body);
#endif
}

// Settings > Keyboard: the two scripts the keyboard switches between.
void UITask::buildKeyboardPage(lv_obj_t* body) {
  uint8_t main_a = _prefs ? _prefs->keyboard_main_alphabet : 0;
  uint8_t alt_a  = _prefs ? _prefs->keyboard_alt_alphabet : 0;
  if (main_a >= NodePrefs::KB_ALPHABET_COUNT) main_a = 0;
  if (alt_a >= NodePrefs::KB_ALPHABET_COUNT) alt_a = main_a;
  lv_obj_t* g = group(body, TR("SCRIPTS"));
  // Order matches NodePrefs::KB_ALPHABET_* (Latin, Cyrillic, Greek).
  s_kb_main_dd = choiceRow(g, TR("Main"), nullptr, TR("Latin\nCyrillic\nGreek"), main_a, onKeyboardAlphabet);
  // "None" = no second script (stored as alt == main, as ui-new does).
  s_kb_alt_dd  = choiceRow(g, TR("Additional"), TR("The globe key switches to it"), TR("None\nLatin\nCyrillic\nGreek"),
                           alt_a == main_a ? 0 : alt_a + 1, onKeyboardAlphabet);
  if (keysUi()) {
    g = group(body, TR("KEYBOARD"));
    choiceRow(g, TR("Type"), TR("Every letter, or a group and a letter in it"), i18n::Join("QWERTY\n", TR("Two presses")), _prefs && _prefs->keyboard_type, onKeyboardType);
  }
  groupNote(body, TR("Hold a letter for accents and other variants."));
}

// A QR code as a 1-bit image into dsc / data (the palette, then the rows):
// black on white with its quiet zone, s px a module. The image cache forgets
// an older picture at the same place.
template <class Dark>
static void qrImage(lv_image_dsc_t& dsc, uint8_t* data, size_t size, int n, int s, Dark dark) {
  const int side = n + 2 * siteqr::QUIET, px = side * s, stride = (px + 7) / 8;
  memset(data, 0, size);
  const lv_color32_t pal[2] = { lv_color32_make(0xFF, 0xFF, 0xFF, 0xFF), lv_color32_make(0, 0, 0, 0xFF) };
  memcpy(data, pal, sizeof(pal));
  uint8_t* rows = data + 8;
  for (int y = 0; y < px; y++)
    for (int x = 0; x < px; x++) {
      int mx = x / s - siteqr::QUIET, my = y / s - siteqr::QUIET;
      if (mx >= 0 && my >= 0 && mx < n && my < n && dark(mx, my)) rows[y * stride + x / 8] |= 0x80 >> (x % 8);
    }
  lv_image_cache_drop(&dsc);
  dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
  dsc.header.cf = LV_COLOR_FORMAT_I1;
  dsc.header.w = px;
  dsc.header.h = px;
  dsc.header.stride = stride;
  dsc.data_size = 8 + stride * px;
  dsc.data = data;
}

// The Solo site's QR code (ui-core/SiteQr.h), built once at 5 px a module.
static lv_obj_t* siteQr(lv_obj_t* parent) {
  static const int S = 5, PX = (siteqr::N + 2 * siteqr::QUIET) * S;
  static PSRAM_BSS uint8_t data[8 + (PX + 7) / 8 * PX];
  static lv_image_dsc_t dsc;
  if (!dsc.data) qrImage(dsc, data, sizeof(data), siteqr::N, S, siteqr::dark);
  lv_obj_t* img = lv_image_create(parent);
  lv_image_set_src(img, &dsc);
  return img;
}

// The link made last (ui-core/LinkQr.h) as a picture, made anew each time it
// is shown: 3 px a module, or as many as `fit` px a side hold.
static lv_obj_t* linkQr(lv_obj_t* parent, int fit = 0) {
  static const int S = 3, SIDE = linkqr::MAX_VERSION * 4 + 17 + 2 * siteqr::QUIET, PX = SIDE * S;
  static PSRAM_BSS uint8_t data[8 + (PX + 7) / 8 * PX];
  static lv_image_dsc_t dsc;
  const linkqr::Code& code = linkqr::s_code;
  const int side = code.n + 2 * siteqr::QUIET;
  const int s = fit ? LV_CLAMP(1, (fit < PX ? fit : PX) / side, 4) : S;
  qrImage(dsc, data, sizeof(data), code.n, s, [](int x, int y) { return linkqr::s_code.dark(x, y); });
  lv_obj_t* img = lv_image_create(parent);
  lv_image_set_src(img, &dsc);
  return img;
}

// Settings > About: this node, the firmware, the manual's QR code, credits.
void UITask::buildAboutPage(lv_obj_t* body) {
  lv_obj_t* about = infoCard(body);
  infoRow(about, TR("Node"), the_mesh.getNodeName());
  infoRow(about, TR("Firmware"), FIRMWARE_VERSION);
  if (!strstr(FIRMWARE_VERSION, FIRMWARE_BUILD_DATE)) infoRow(about, TR("Built"), FIRMWARE_BUILD_DATE);
  sectionTitle(body, TR("MY CONTACT"));   // the phone app scans it to add you
  lv_obj_t* me = infoCard(body);
  lv_obj_set_flex_align(me, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_ver(me, theme::PAD, 0);
  lv_obj_set_style_pad_row(me, 6, 0);
  if (linkqr::contact()) linkQr(me);
  label(me, TR("Scan with the MeshCore app to add this node"), THEME_FONT_SMALL, theme::TEXT_MUTED);
  sectionTitle(body, TR("MANUAL"));
  lv_obj_t* man = infoCard(body);
  lv_obj_set_flex_align(man, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_ver(man, theme::PAD, 0);
  lv_obj_set_style_pad_row(man, 6, 0);
  siteQr(man);
  label(man, siteqr::URL, THEME_FONT_SMALL, theme::TEXT_MUTED);
  sectionTitle(body, TR("CREDITS"));
  lv_obj_t* cr = infoCard(body);
  infoNote(cr, TR("Map data"), creditText((lvport::mountStorage() && mapview::s_provider->available())
                                          ? mapview::s_provider->attribution() : "\xC2\xA9 OpenStreetMap contributors"));
  infoNote(cr, TR("Emoji"), creditText("Twemoji \xC2\xA9 Twitter, Inc. and contributors (CC-BY\xC2\xA0" "4.0)"));
  infoNote(cr, TR("Coverage map"), creditText("MatterMap by MatterMesh OS (Andrea Quartararo), mattermeshos.com"));
#if HAS_SDR
  infoNote(cr, TR("Spectrum"), creditText("lr2021-sdr \xC2\xA9 SAMS0N1TE (MIT)"));
#endif
#if HAS_WIDE_RX
  infoNote(cr, TR("2.4 GHz"), creditText("eSpDR by h0m3us3r (0BSD)"));
#endif
}

// A page's schema rows, one group per section (Settings pages and the tools'
// options). Each section's card is kept in s_sec_card for rows added after.

// On a screen's body the first group shows at once and the others follow
// (fill); a popup's list gets them all now.
static lv_obj_t* s_schema_body = nullptr;
static bool s_schema_one = false;   // one section: its own page, no heading
static bool s_schema_bare = false;  // no section headings

void UITask::schemaRows(lv_obj_t* body, uint8_t page) {
  for (lv_obj_t*& c : s_sec_card) c = nullptr;
  s_schema_body = body;
  s_schema_one = page == settings::PG_NAV && s_nav_section >= 0;
  s_schema_bare = s_schema_one || page == settings::PG_RADIO;   // one section: the page title says it
  uint8_t sec = 0xFF;
  bool first = true;
  for (int i = 0; i < settings::COUNT; i++) {
    const settings::Setting& st = settings::ALL[i];
    if (settings::sectionPage(st.section) != page || st.section == sec) continue;
    if (s_schema_one && st.section != s_nav_section) continue;
    if (st.section == settings::SEC_MAP_VIEW) continue;   // Packet flow: Map tools > Layers, with the other layers
    sec = st.section;
    if (first || body != _body) schemaSection(i);
    else fill(&UITask::schemaSection, i, i + 1);
    first = false;
  }
}

// The group of the section setting i starts, with its rows.
void UITask::schemaSection(int i) {
  uint8_t sec = settings::ALL[i].section;
  lv_obj_t* card = s_sec_card[sec] = group(s_schema_body, s_schema_bare ? nullptr : settings::sectionTitle(sec));
  if (sec == settings::SEC_SOUND) buildSoundRows(card, true);   // On / Off / Auto
  if (sec == settings::SEC_PRIVACY) schemaRow(card, SETTING(advert_auto_interval_sec));   // all an advert carries, together
  for (int k = i; k < settings::COUNT && settings::ALL[k].section == sec; k++) {
    const settings::Setting& st = settings::ALL[k];
    if (!settings::shown(st)) continue;   // Language with no pack on the device
    if (st.offset == offsetof(NodePrefsFields, msg_alert)) { msgBannerRow(card); continue; }   // no corner envelope here
    if (st.offset == offsetof(NodePrefsFields, autoadd_config) && st.bit > 0x01 && _prefs && !_prefs->manual_add_contacts)
      continue;   // the node types count only with "By type"
    schemaRow(card, k);
  }
#if FEAT_KID_MODE
  kidLockUi(card);
#endif
}

// One schema setting as a row of `card`: a switch, a choice, or (brightness,
// volume) a slider.
void UITask::schemaRow(lv_obj_t* card, int i) {
  if (i < 0 || i >= settings::COUNT) return;
  const settings::Setting& st = settings::ALL[i];
  uint8_t v = settings::get(*_prefs, st);
  if (st.offset == offsetof(NodePrefsFields, buzzer_volume)) {   // a five-step slider, heard on release
    lv_obj_t* sl = rowSlider(settingRow(card, settings::label(st), NULL), 0, 4, v);
    lv_obj_add_event_cb(sl, onVolumeSlider, LV_EVENT_RELEASED, NULL);
    return;
  }
  if (st.offset == offsetof(NodePrefsFields, display_brightness)) {   // a slider here instead of five steps
    lv_obj_t* sl = rowSlider(settingRow(card, settings::label(st), NULL), 1, 100, brightnessPct());
    lv_obj_add_event_cb(sl, onBrightnessSlider, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(sl, onBrightnessSlider, LV_EVENT_RELEASED, NULL);
    return;
  }
  if (!st.option) {
    switchRow(card, settings::label(st), settings::hint(st), v, onSchemaSwitch, (void*)(uintptr_t)i);
    return;
  }
  // The longest list, the time zone, is 27 options and 167 bytes: at 160
  // it lost UTC+8 .. +14, and a zone set from the app showed as UTC-12.
  char opts[320];
  int o = 0;
  const uint8_t nopts = settings::choices(*_prefs, st);
  for (uint8_t k = 0; k < nopts && o < (int)sizeof(opts) - 16; k++) {
    if (k) opts[o++] = '\n';
    settings::option(*_prefs, st, k, opts + o, sizeof(opts) - o);
    o += strlen(opts + o);
  }
  opts[o] = '\0';
  choiceRow(card, settings::label(st), settings::hint(st), opts, v, onSchemaDropdown, (void*)(uintptr_t)i);
}

void UITask::setSchemaValue(int idx, int v) {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  if (!_prefs || idx < 0 || idx >= settings::COUNT) return;
  const settings::Setting& st = settings::ALL[idx];
  settings::set(*_prefs, st, (uint8_t)v);
  if (st.changed) st.changed(*_core);
  prefsSave();
  if ((st.offset == offsetof(NodePrefsFields, units_imperial) || st.offset == offsetof(NodePrefsFields, manual_add_contacts))
      && _screen == SCR_SETTINGS_NAV)   // other labels depend on it, or rows come and go
    rebuildSoon(&UITask::rebuildSchemaSettings);
}

// Settings > Display > Language: every screen is built when it is shown, so
// only the one showing now is built again -- later, out of the dropdown's event
// (and of the console's English scope, when it was set from there).
void UITask::applyLanguage() {
  if (_screen == SCR_SETTINGS_NAV) rebuildSoon(&UITask::rebuildSchemaSettings);
}

// A language pack came or went (the configurator, the console: never inside
// an LVGL event): Home, built again in the language now, its popups closed.
// No widget keeps a pointer into a pack (segmented() copies its texts), so
// this is for the language shown, not for safety.
void UITask::languagePackChanged() {
  if (_nav_overlay) navClosePopup();
  pickerClose();
  showHome();
}

void UITask::rebuildSchemaSettings() { rebuildInPlace(&UITask::buildSchemaSettings); }

// A screen rebuilt for what a switch or segmented row changed (hints, rows
// that come and go), once its knob has moved: rebuilt at once, the 80-130 ms
// cut the animation short and the knob jumped. Not if the screen's gone by then.
static lv_timer_t* s_rebuild_t = nullptr;
void UITask::rebuildSoon(void (UITask::*fn)()) {
  static void (UITask::*s_fn)() = nullptr;
  static uint8_t s_scr = 0;
  s_fn = fn;
  s_scr = (uint8_t)_screen;
  if (s_rebuild_t) lv_timer_delete(s_rebuild_t);
  s_rebuild_t = lv_timer_create([](lv_timer_t*) {
    s_rebuild_t = nullptr;
    if ((uint8_t)s_ui->_screen == s_scr) (s_ui->*s_fn)();
  }, 150, nullptr);
  lv_timer_set_repeat_count(s_rebuild_t, 1);
}

void UITask::showSettings() {
  _screen = SCR_SETTINGS;
  buildSettings();
}

static void onOpenRadio(lv_event_t* e);   // RadioScreen.h
static void onOpenStorage(lv_event_t* e); // StorageScreen.h
#if FEAT_SD_BACKUP
static void onOpenBackup(lv_event_t* e);  // BackupScreen.h
#endif

// Settings: groups of rows, each opening a page (chevron) or switching
// something on the spot. Who you are and on which network first, then the
// links (their switches side by side), the device, what the mesh carries, and
// the system last. Every row has its symbol; one-group pages have no heading.
void UITask::buildSettings() {
  bool restore = _nav_back;   // back from one of its pages: where it was
  lv_obj_t* body = newScreen(TR("Settings"), true);
  // A group at a time (fillStart): the first shows at once. Coming back to
  // where it was scrolled needs them all first.
  fillStart(SETTINGS_GROUPS, 1, &UITask::settingsGroup);
  if (restore) { fillFlush(); layoutNow(body); lv_obj_scroll_to_y(body, s_settings_y, LV_ANIM_OFF); }
}

void UITask::settingsGroup(int i) {
  lv_obj_t* body = _body;
  char sub[80];
  lv_obj_t* g;
  char v1[24];
  switch (i) {
  case 0:
    g = group(body, nullptr);
    listRow(g, i18n::Join(LV_SYMBOL_EDIT "  ", TR("Name")), the_mesh.getNodeName(), onNodeName, NULL);
    if (_prefs) {
      int pi = radioctl::currentPreset(_prefs);
      const char* pn = TR("Custom"); float f, b; uint8_t sf, cr;
      if (pi >= 0) radioctl::presetAt(_prefs, pi, pn, f, b, sf, cr);
      snprintf(sub, sizeof(sub), "%s  -  %.3f MHz, %d dBm", pn, _prefs->freq, _prefs->tx_power_dbm);
      listRow(g, i18n::Join(UI_SYMBOL_RADIO "  ", TR("Radio")), sub, onOpenRadio, NULL);
    }
#if FEAT_KID_MODE
    kidLockUi(g);
#endif
    break;

  case 1:   // the switch turns each on / off, the row opens its details
    g = group(body, TR("CONNECTIONS"));
    bluetoothRow(g);
    wifiRow(g);
    if (_core->gpsAvailable()) {
      lv_obj_t* gps_sw = switchRow(g, i18n::Join(LV_SYMBOL_GPS "  ", TR("GPS")), TR("Press for satellites and options"), _core->gpsEnabled(), onGpsSwitch);
      switchRowOpens(gps_sw, onOpenGpsFromSettings);
#if FEAT_KID_MODE
      if (kidModeActive()) {
        kidLockUi(g, lv_obj_get_parent(gps_sw));
        lv_obj_add_state(gps_sw, LV_STATE_DISABLED);
        lv_obj_set_clickable(gps_sw, false);
      }
    } else {
      kidLockUi(g);
#endif
    }
    break;

  case 2:
    if (!_prefs) break;
    g = group(body, TR("DEVICE"));
    listRow(g, i18n::Join(LV_SYMBOL_EYE_OPEN "  ", TR("Display")), TR("Brightness, screen off, lock, colour"),
            onOpenSchemaPage, (void*)(uintptr_t)PG_DISPLAY);
    {
      char vol[12];
      settings::optVolume(_prefs->buzzer_volume, vol, sizeof(vol), *_prefs);
      snprintf(sub, sizeof(sub), "%s, %s", soundctl::modeLabel(soundctl::mode(_prefs)), vol);
    }
    listRow(g, i18n::Join(LV_SYMBOL_VOLUME_MAX "  ", TR("Sound")), sub, onOpenSchemaPage, (void*)(uintptr_t)settings::PG_SOUND);
    textfit::fmt(sub, sizeof(sub), TR("Battery display, shutdown at %s, curve"), settingText(*_prefs, SETTING(low_batt_mv), v1, sizeof(v1)));
    listRow(g, i18n::Join(LV_SYMBOL_BATTERY_FULL "  ", TR("Power")), sub, onOpenSchemaPage, (void*)(uintptr_t)PG_POWER);
    textfit::fmt(sub, sizeof(sub), "%s%s, %s, %s", settingText(*_prefs, SETTING(tz_offset_min), v1, sizeof(v1)),
             inSummerTime(*_prefs, rtc_clock.getCurrentTime()) ? TR(" summer") : "", _prefs->clock_12h ? "12 h" : "24 h",
             _prefs->units_imperial ? TR("imperial") : TR("metric"));
    listRow(g, i18n::Join(UI_SYMBOL_CLOCK "  ", TR("Time & units")), sub, onOpenSchemaPage, (void*)(uintptr_t)PG_TIME);
    {
      static const char* const SCRIPT[] = { TRN("Latin"), TRN("Cyrillic"), TRN("Greek") };
      uint8_t ma = _prefs->keyboard_main_alphabet % NodePrefs::KB_ALPHABET_COUNT;
      uint8_t aa = _prefs->keyboard_alt_alphabet % NodePrefs::KB_ALPHABET_COUNT;
      textfit::fmt(sub, sizeof(sub), aa == ma ? "%s" : "%s + %s", i18n::tr(SCRIPT[ma]), i18n::tr(SCRIPT[aa]));
    }
    listRow(g, i18n::Join(LV_SYMBOL_KEYBOARD "  ", TR("Keyboard")), sub, onOpenSchemaPage, (void*)(uintptr_t)PG_KEYBOARD);
    break;

  case 3:
    g = group(body, TR("MESH & DATA"));
    if (_prefs) {
      listRow(g, i18n::Join(LV_SYMBOL_ENVELOPE "  ", TR("Messages & contacts")), TR("Resend, adding, expiry, quick messages"),
              onOpenSchemaPage, (void*)(uintptr_t)settings::PG_MESSAGES);
      listRow(g, i18n::Join(UI_SYMBOL_MAP "  ", TR("Map")), TR("Trail, live sharing, arrival alert"),
              onOpenSchemaPage, (void*)(uintptr_t)settings::PG_NAV);
      listRow(g, i18n::Join(UI_SYMBOL_HORN "  ", TR("Adverts & privacy")), TR("Auto-advert, position, telemetry"),
              onOpenSchemaPage, (void*)(uintptr_t)settings::PG_PRIVACY);
    }
    {
      lv_obj_t* st_row = listRow(g, i18n::Join(LV_SYMBOL_SD_CARD "  ", TR("Storage")), TR("SD card, message history"), onOpenStorage, NULL);
      if (kidModeActive()) kidDisableRow(st_row);
    }
    if (_prefs) listRow(g, i18n::Join(UI_SYMBOL_BARS "  ", TR("Coverage map")), _prefs->cov_on ? TR("Recording for MatterMap") : TR("Off  -  help map the mesh (MatterMap)"),
                        onOpenSchemaPage, (void*)(uintptr_t)PG_COVERAGE);
    break;

  case 4:
    g = group(body, TR("SYSTEM"));
    listRow(g, i18n::Join(LV_SYMBOL_DOWNLOAD "  ", TR("Firmware update")), FIRMWARE_VERSION, onOpenOta, NULL);
#if FEAT_SD_BACKUP
    listRow(g, i18n::Join(LV_SYMBOL_SAVE "  ", TR("Backup")), TR("The whole device to the SD card, and back"), onOpenBackup, NULL);
#endif
    {
      lv_obj_t* ab_row = listRow(g, i18n::Join(UI_SYMBOL_INFO "  ", TR("About")), TR("Node, your contact QR, manual, credits"), onOpenSchemaPage, (void*)(uintptr_t)PG_ABOUT);
      kidLockUi(g, ab_row);
    }
    break;

  case 5:
    g = group(body, nullptr);
    actionRow(g, i18n::Join(LV_SYMBOL_REFRESH "  ", TR("Restart")), onPowerRow, (void*)(uintptr_t)1);
    actionRow(g, i18n::Join(LV_SYMBOL_POWER "  ", TR("Power off")), onPowerRow, (void*)(uintptr_t)0, theme::FAIL);
    actionRow(g, i18n::Join(LV_SYMBOL_TRASH "  ", TR("Factory reset")), onFactoryReset, (void*)(uintptr_t)1, theme::FAIL);
#if FEAT_KID_MODE
    kidLockUi(g);
#endif
    break;
  }
}

void UITask::setKeyboardAlphabets(int main_idx, int alt_sel) {
  if (!_prefs) return;
  _prefs->keyboard_main_alphabet = (uint8_t)main_idx;
  _prefs->keyboard_alt_alphabet  = (uint8_t)(alt_sel == 0 ? main_idx : alt_sel - 1);
  prefsSave();
}
