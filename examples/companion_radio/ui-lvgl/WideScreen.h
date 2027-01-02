#pragma once
// 2.4 GHz: what is on the air where WiFi and Bluetooth are, seen by the
// ESP32-S3's own radio (helpers/sdr/WideScan.h): how strong, and how much of
// the time each WiFi channel is in use. The mesh's radio is another one, and
// goes on. WiFi and Bluetooth are off while it's looked at, and back as they
// were once it's left or the screen is off.
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp after SdrTick.h.

#if HAS_WIDE_RX
#ifdef SIM_PLATFORM
  #include <helpers/sdr/WideFake.h>
#else
  #include <helpers/sdr/WideScan.h>
  #include <helpers/esp32/SerialBLEInterface.h>
extern SerialBLEInterface bluetooth_interface;   // main.cpp
#endif

namespace wideview {

using sdr::WideDsp;
static const int W = WideDsp::COLS;
static_assert(W == bandpic::Picture::W, "a column each");
static const char* const BANDS[] = { TRN("2.4 GHz"), TRN("2.3 GHz"), TRN("LTE 2.6 GHz"), "" };   // sdr::WIDE_BANDS

// ── The radio ───────────────────────────────────────────────────────────────
static sdr::WideScan s_scan;
static uint32_t s_ask_ms = 0;            // since when it is wanted: WiFi takes half a second to go off
static bool s_on = false;                // Bluetooth is away, the scan has been started

static void bluetooth(bool on) {
#ifndef SIM_PLATFORM
  if (on) bluetooth_interface.resume(); else bluetooth_interface.suspend();
#else
  (void)on;
#endif
}
static void stop() {
  s_ask_ms = 0;
  if (s_on) {
    s_on = false;
    s_scan.end();
    bluetooth(true);
    lvport::cpuKeep(false);
    crashlog::note("2.4 GHz off");
  }
  lvport::netBar(false);
}

// ── What is seen ────────────────────────────────────────────────────────────
static uint8_t s_band = 0;
static uint8_t s_ch[sdr::WIDE_BANDS_N] = { 5, 10, 6 };   // the channel looked at
static bool s_loaded = false, s_held = false;
static bandpic::Picture s_pic;
static PSRAM_BSS float s_db[W], s_env[W];   // the last picture; the strongest lately
static float s_busy[WideDsp::CHANNELS];
static int s_quietest = 1;
static uint32_t s_seq = 0;
static Every s_next, s_next_text;
static lv_obj_t *s_box = nullptr, *s_name = nullptr, *s_use = nullptr, *s_least = nullptr, *s_pause = nullptr;

static const sdr::WideBand& band() { return sdr::WIDE_BANDS[s_band]; }
static float mhz(int c) { return band().first + 5 * c; }
static int colOf(float f) { return (int)((f - band().mid + WideDsp::SPAN / 2) * W / WideDsp::SPAN); }

static void load() {
  if (s_loaded) return;
  s_loaded = true;
  s_band = LV_MIN(lvport::nvs::getU8("mc_sdr", "wide", 0), sdr::WIDE_BANDS_N - 1);
}

static void draw() {
  const float f = mhz(s_ch[s_band]);
  s_pic.draw(s_env, colOf(f - band().width / 2.0f), colOf(f + band().width / 2.0f), colOf(f));
}
static void show() {
  if (!s_name) return;
  const int c = s_ch[s_band];
  if (band().wifi) setTextFmt(s_name, TR("Channel %d"), c + 1);
  else setTextFmt(s_name, "%u.%u MHz", (unsigned)mhz(c), (unsigned)(mhz(c) * 10) % 10);
  const sdr::WideScan::State st = s_scan.state();
  if (s_on && st == sdr::WideScan::FAILED) setText(s_use, TR("The receiver doesn't answer"));
  else if (s_on && st == sdr::WideScan::NO_MEMORY) setText(s_use, TR("Not enough memory"));
  else if (!s_seq) setText(s_use, TR("Starting..."));
  else setTextFmt(s_use, TR("In use %d%%"), (int)(s_busy[c] * 100 + 0.5f));
  if (band().wifi && s_seq) setTextFmt(s_least, TR("Least used: %d"), s_quietest); else setText(s_least, "");
  if (s_pause) setText(s_pause, s_held ? LV_SYMBOL_PLAY : LV_SYMBOL_PAUSE);
}
static void fresh() {
  s_seq = 0;
  for (int x = 0; x < W; x++) s_db[x] = s_env[x] = sdr::UNSEEN;
  s_pic.clear();
  s_held = false;
}
static void setBand(int i) {
  if (i < 0 || i >= sdr::WIDE_BANDS_N || i == s_band) return;
  s_band = (uint8_t)i;
  lvport::nvs::putU8("mc_sdr", "wide", s_band);
  s_scan.band(i);
  s_ui->showWide();
}
static void setChannel(int c) {
  c = LV_CLAMP(0, c, band().count - 1);
  if (c == s_ch[s_band]) return;
  s_ch[s_band] = (uint8_t)c;
  draw();
  show();
}
static void hold(bool on) { s_held = on; show(); }

static void onBand(lv_event_t* e) { setBand((int)lv_buttonmatrix_get_selected_button(lv_event_get_target_obj(e))); }
static void onBandChoice(lv_event_t* e) { setBand(choiceSelected(lv_event_get_target_obj(e))); }
static void onPause(lv_event_t*) { hold(!s_held); }
static void onPoint(lv_event_t*) {       // a finger on the picture, or drawn along it
  lv_indev_t* in = lv_indev_active();
  if (!in) return;
  lv_point_t p;
  lv_indev_get_point(in, &p);
  const float f = band().mid - WideDsp::SPAN / 2 + (float)p.x * WideDsp::SPAN / W;
  setChannel((int)lroundf((f - band().first) / 5));
}

}  // namespace wideview

static void onOpenWide(lv_event_t*) { s_ui->showWide(); }

void UITask::showWide() {
  using namespace wideview;
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  if (_screen != SCR_WIDE && wifiInUse()) { showToast(TR("WiFi busy (a download or an update) - try later."), 3000); return; }
  load();
  _screen = SCR_WIDE;
  lv_obj_t* body = newScreen(i18n::tr(BANDS[keysUi() ? s_band : 0]), true);
  lv_obj_set_scrollable(body, false);
  lv_obj_set_style_pad_all(body, 0, 0);
  lv_obj_set_style_pad_row(body, 0, 0);
  const int tabs = keysUi() ? 0 : theme::TAB_H + 2 * theme::PAD, line = keysUi() ? 24 : 20, axis = lv_font_get_line_height(THEME_FONT_SMALL);
  const int room = lv_display_get_vertical_resolution(NULL) - theme::appbarH() - theme::hintsH() - tabs - 2 * line - axis;
  const int plot_h = room * 11 / 20;
  if (!s_pic.make(plot_h, room - plot_h)) { stop(); back(); showToast(TR("Not enough memory"), 3000); return; }
  bandpic::heatMake();
  fresh();
  if (tabs) {
    lv_obj_t* r = lv_obj_create(body);
    lv_obj_remove_style_all(r);
    lv_obj_set_size(r, LV_PCT(100), tabs);
    lv_obj_set_style_pad_all(r, theme::PAD, 0);
    pageTabs(r, (const char**)BANDS, s_band, onBand);
    headerButton(_header, LV_SYMBOL_PAUSE, onPause, 0, &s_pause);
  } else {
    static PSRAM_BSS char opts[96];
    textfit::fmt(opts, sizeof(opts), "%s\n%s\n%s", i18n::tr(BANDS[0]), i18n::tr(BANDS[1]), i18n::tr(BANDS[2]));
    lv_obj_t* c = choiceCreate(body, opts, s_band, TR("Band"));   // out of sight, for the options alone
    lv_obj_set_ignore_layout(c, true);
    lv_obj_add_event_cb(c, onBandChoice, LV_EVENT_VALUE_CHANGED, NULL);
    toOptions(c, true, TR("Band"));
  }
  auto row = [&](int h) {
    lv_obj_t* r = flexBox(body, LV_FLEX_FLOW_ROW);
    lv_obj_set_size(r, LV_PCT(100), h);
    lv_obj_set_style_pad_hor(r, theme::PAD, 0);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    return r;
  };
  lv_obj_t* r = row(line);
  s_name = label(r, "", THEME_FONT_BODY, theme::TEXT);
  s_use = label(r, "", THEME_FONT_BODY, theme::TEXT);
  draw();
  s_pic.showPlot(body);
  lv_obj_t* a = lv_obj_create(body);
  lv_obj_remove_style_all(a);
  lv_obj_set_size(a, W, axis);
  lv_obj_set_scrollable(a, false);
  auto mark = [&](float f, const char* t) {
    lv_obj_t* l = label(a, t, THEME_FONT_SMALL, theme::TEXT_MUTED);
    lv_obj_align(l, LV_ALIGN_LEFT_MID, LV_CLAMP(2, colOf(f) - chart::textW(t) / 2, W - 2 - chart::textW(t)), 0);
  };
  char t[8];
  if (band().wifi) for (int c : { 1, 6, 11 }) { snprintf(t, sizeof(t), "%d", c); mark(mhz(c - 1), t); }
  else for (int f = band().mid - 45; f <= band().mid + 45; f++) if (f % 20 == 0) { snprintf(t, sizeof(t), "%d", f); mark(f, t); }
  s_pic.showFall(body);
  for (lv_obj_t* o : { s_pic.plot, s_pic.fall }) {
    if (keysUi()) break;
    lv_obj_set_clickable(o, true);
    lv_obj_add_event_cb(o, onPoint, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(o, onPoint, LV_EVENT_PRESSING, NULL);
  }
  r = row(line);
  s_least = label(r, "", THEME_FONT_SMALL, theme::TEXT);
  label(r, TR("WiFi and Bluetooth off"), THEME_FONT_SMALL, theme::TEXT_MUTED);
  s_box = body;
  lv_obj_add_event_cb(body, [](lv_event_t* e) {
    if (lv_event_get_target_obj(e) != s_box) return;   // the one before it, deleted once this is up
    s_pic.drop();
    s_box = s_name = s_use = s_least = s_pause = nullptr;
  }, LV_EVENT_DELETE, NULL);
  show();
}

void UITask::wideStop() { wideview::stop(); }
bool UITask::wideOn() const { return wideview::s_on || wideview::s_ask_ms; }

void UITask::wideTick() {
  using namespace wideview;
  const uint32_t now = millis();
  if (_screen != SCR_WIDE || _asleep || !_core->sos.idle()) { if (wideOn()) stop(); return; }
  if (!s_on) {
    if (!s_ask_ms) {
      s_ask_ms = now | 1;
      mapview::s_dl.liveEnd();
      lvport::netBar(true);
    }
    if (!lvport::netQuiet() && now - s_ask_ms < 6000) return;
    crashlog::note("2.4 GHz on");
    lvport::cpuKeep(true);
    bluetooth(false);
    s_scan.begin(s_band);
    s_on = true;
    s_ask_ms = 0;
  }
  const bool covered = options::covered();
  s_scan.hold(covered);
  if (covered) return;
  if (!s_held && s_next.due(25)) {
    const uint32_t seq = s_scan.picture(s_db, s_busy, s_quietest);
    if (seq && seq != s_seq) {
      for (int x = 0; x < W; x++) s_env[x] = LV_MAX(s_db[x], s_env[x] - 0.7f);
      s_pic.range(s_db, !s_seq);
      s_pic.add(s_db);
      draw();
      s_seq = seq;
    }
  }
  if (s_next_text.due(400)) show();
}

// ── The keys (KeyNav.h) ─────────────────────────────────────────────────────
bool UITask::wideKeysOn(lv_obj_t* root) const { return _screen == SCR_WIDE && root == lv_screen_active(); }

void UITask::wideKeys(uint8_t held, uint8_t down, uint8_t up, uint32_t now) {
  using namespace wideview;
  static uint32_t ok_ms = 0, since = 0, step_ms = 0;
  static bool ok = false;
  if (down & PAD_OK) { ok = true; ok_ms = now; }
  if (ok && (held & PAD_OK) && now - ok_ms >= 500) { ok = false; options::open(); return; }
  if ((up & PAD_OK) && ok) { ok = false; hold(!s_held); return; }
  if (down & (PAD_UP | PAD_DOWN)) { setBand(s_band + (down & PAD_DOWN ? 1 : -1)); return; }
  const uint8_t a = held & (PAD_LEFT | PAD_RIGHT);
  if (!a || a == (PAD_LEFT | PAD_RIGHT) || (held & PAD_OK)) return;
  if (down & a) since = step_ms = now;
  else if (now - since < 400 || now - step_ms < 120) return;
  else step_ms = now;
  setChannel(s_ch[s_band] + (a & PAD_RIGHT ? 1 : -1));
}
#endif  // HAS_WIDE_RX
