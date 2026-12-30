#pragma once
// Receiver > FM radio and Spectrum (SondeScreen.h's balloons and ScanScreen.h's scanner too): the mesh's LR2021 as a receiver of other things
// (helpers/sdr/SdrReceiver.h). There's one radio, so the mesh waits while either
// is open: what is to be sent stays in its queue, what others send meanwhile
// isn't heard. Leaving the screen, whichever way, gives the radio back; an SOS
// takes it at once.
//
//   FM radio   the station's name and text (RDS), the band with the stations
//              found on it. Left and Right tune, held on they go from station to
//              station; Up and Down are the volume, OK is silence. It plays on
//              with the screen off, up to the sleep timer.
//   Spectrum   the air round a frequency and its last seconds under it (a
//              waterfall): 250 kHz heard as well, or up to 20 MHz swept. Left
//              and Right tune, Up and Down show less or more of it, OK listens.
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp after GalleryScreen.h.

#if HAS_SDR
#include <helpers/sdr/SdrReceiver.h>
#include <helpers/sdr/SweepPlan.h>
#include <helpers/sensors/GpsSky.h>
namespace gpsview { static GpsSky* sky(); }   // GpsScreen.h
#if defined(SIM_PLATFORM)
  #include <helpers/sdr/SdrFake.h>
#endif

// ── The receiver, whichever screen it's for ─────────────────────────────────
namespace tuner {

static sdr::Receiver s_rx;
static sdr::Config s_cfg;
static bool s_on = false;                // the chip is ours
static bool s_returning = false;         // stopped, the chip not back with the mesh yet
static uint32_t s_ask_ms = 0;            // asked for since: a packet may be going out
static bool s_waits = false;             // stopped with the screen off, to go on with it
static bool s_muted = false;
static bool s_hush = false;              // the scanner, while it hears nobody
static uint8_t s_vol = 6;                // 0..VOL_MAX
static const int VOL_MAX = 10;
static uint8_t s_sleep = 2;              // SLEEP_MIN[]
static const uint8_t SLEEP_MIN[] = { 0, 15, 30, 60 };
static uint32_t s_key_ms = 0;            // the last key
static sdr::Station s_st[sdr::Receiver::STATIONS];
static int s_st_n = 0;

static bool on() { return s_on; }
static bool wanted() { return s_on || s_ask_ms; }
static bool audible() { return s_on && !s_muted && !s_hush && s_vol && s_rx.state() == sdr::LISTENING; }

// The stations as text in the settings' store, with their strength: "1023/54ESKA,1067/61RADIO ZET".
static void stationsLoad() {
  static bool done = false;
  if (done) return;
  done = true;
  static PSRAM_BSS char t[900];
  lvport::nvs::getStr("mc_sdr", "st", t, sizeof(t));
  for (char* p = t; *p && s_st_n < sdr::Receiver::STATIONS;) {
    char* e = strchr(p, ',');
    if (e) *e = '\0';
    char* name;
    const long f = strtol(p, &name, 10);
    const long snr = *name == '/' ? strtol(name + 1, &name, 10) : 20;
    if (*name == ' ') name++;
    if (f >= 875 && f <= 1080) {
      s_st[s_st_n].hz = (uint32_t)f * 100000;
      s_st[s_st_n].snr = (uint8_t)LV_CLAMP(0, snr, 99);
      textfit::copy(s_st[s_st_n].name, sizeof(s_st[0].name), name);
      s_st_n++;
    }
    if (!e) break;
    p = e + 1;
  }
  s_vol = (uint8_t)LV_CLAMP(0, lvport::nvs::getU8("mc_sdr", "vol", s_vol), VOL_MAX);
  s_sleep = (uint8_t)LV_CLAMP(0, lvport::nvs::getU8("mc_sdr", "sleep", s_sleep), 3);
}
static void stationsSave() {
  static PSRAM_BSS char t[900];
  int k = 0;
  t[0] = '\0';
  for (int i = 0; i < s_st_n && k < (int)sizeof(t) - 20; i++) {
    char name[9];
    textfit::copy(name, sizeof(name), s_st[i].name);
    for (char* c = name; *c; c++) if (*c == ',' || (uint8_t)*c < ' ') *c = ' ';
    // A name that starts with a digit would read as the strength's.
    k += snprintf(t + k, sizeof(t) - k, "%s%u/%u%s%s", k ? "," : "", (unsigned)(s_st[i].hz / 100000), s_st[i].snr, name[0] >= '0' && name[0] <= '9' ? " " : "", name);
  }
  lvport::nvs::putStr("mc_sdr", "st", t);
}
static const sdr::Station* stationAt(uint32_t hz) {
  for (int i = 0; i < s_st_n; i++) if (s_st[i].hz == hz) return &s_st[i];
  return nullptr;
}

#if defined(BUZZER_I2S)
static int play(int16_t* out, int n) {
  // 3 dB a step under the speaker's ceiling (buzzer.cpp, peakFor()).
  static const uint16_t GAIN[VOL_MAX + 1] = { 0, 581, 821, 1160, 1638, 2314, 3268, 4616, 6521, 9211, 13000 };
  n = s_rx.audio(out, n);
  const int32_t g = s_muted ? 0 : GAIN[s_vol];
  for (int i = 0; i < n; i++) out[i] = (int16_t)(out[i] * g >> 15);
  return n;
}
#endif

static const char* fmtMhz(char* b, size_t n, uint32_t hz, int least) {   // no more places than it takes; -1: and no point without one
  snprintf(b, n, "%u.%05u", (unsigned)(hz / 1000000), (unsigned)(hz % 1000000 / 10));
  char* dot = strchr(b, '.');
  for (int i = (int)strlen(b) - 1; b + i > dot + least && b[i] == '0'; i--) b[i] = '\0';
  if (!least || !dot[1]) *dot = '\0';
  return b;
}

static void ask(const sdr::Config& c) {
  s_hush = s_waits = false;
  if (s_on && (s_cfg.mode == sdr::AIR) != (c.mode == sdr::AIR)) s_ui->sdrStop();   // the chip's own modems, or its samples: from the start
  s_cfg = c;
  s_key_ms = millis();
  if (s_on) s_rx.set(c);
  else if (!s_ask_ms) s_ask_ms = millis() | 1;
}

}  // namespace tuner

// The receiver stops. The mesh gets its radio back once the chip has started
// again, a third of a second the loop doesn't wait for (sdrTick()).
void UITask::sdrStop() {
  using namespace tuner;
  s_ask_ms = 0;
  if (!s_on) { s_rx.unreserve(); lvport::dmaLend(false); return; }
  s_on = false;
#if defined(BUZZER_I2S)
  if (_buzzer.isStreaming()) _buzzer.stop();
#endif
  s_rx.end();
  s_returning = true;
  lvport::dmaLend(false);
  lvport::cpuKeep(false);
}

// The memory for the receiver, before its screen opens: `samples` for all but
// Air traffic, which has the chip's own modems. Short of it, the map's decoded
// tiles go (megabytes, once it's been moved round; decoded again when it's next
// open). False: there's none, which is said, and the screen isn't to open.
bool UITask::sdrRoom(bool samples) {
  using namespace tuner;
  if (!samples || (s_on && s_cfg.mode != sdr::AIR)) return true;
  lvport::dmaLend(true);   // its buffers and stacks are internal RAM
  if (s_rx.reserve() || (mapview::giveBack() && s_rx.reserve())) return true;
  lvport::dmaLend(false);
#ifdef ESP32
  crashlog::note("no room %u/%u KB", (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024, (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM) / 1024);
#endif
  if (_screen != SCR_RECEIVER) showReceiver();   // the one before may have shown the tiles
  showToast(TR("Not enough memory"), 3000);
  return false;
}

// False: it didn't start, which only a restart cures.
bool UITask::sdrReturn() {
  using namespace tuner;
  if (!s_returning) return true;
  s_returning = false;
  const bool ok = s_rx.giveBack();
  the_mesh.applyRadioPrefs();
  crashlog::note(ok ? "radio back" : "radio lost");
  return ok;
}

// ── FM radio ────────────────────────────────────────────────────────────────
namespace fmview {

static const uint32_t LO = 87500000, HI = 108000000, STEP = 100000;
static uint32_t s_hz = 100000000;
static bool s_loaded = false;
static uint8_t s_gain = 0;
static bool s_scanning = false;
static lv_obj_t *s_name = nullptr, *s_big = nullptr, *s_text = nullptr, *s_dial = nullptr, *s_sig = nullptr, *s_vol_lbl = nullptr, *s_pick = nullptr;
static Every s_next;

static sdr::Config config() {
  sdr::Config c;
  c.hz = s_hz;
  c.mode = sdr::WFM;
  c.gain = s_gain;
  return c;
}
static void load() {
  if (s_loaded) return;
  s_loaded = true;
  tuner::stationsLoad();
  const uint32_t f = (uint32_t)lvport::nvs::getU8("mc_sdr", "fm", 0);
  if (f) s_hz = LO + (f - 1) * STEP;
  if (s_hz > HI) s_hz = LO;
}
static void save() { lvport::nvs::putU8("mc_sdr", "fm", (int)((s_hz - LO) / STEP) + 1); }

// The band: a line a megahertz, the stations as tall as they are strong, the
// one tuned to under the marker.
static void onDialDraw(lv_event_t* e) {
  lv_area_t a;
  lv_obj_get_coords(lv_event_get_target_obj(e), &a);
  lv_layer_t* layer = lv_event_get_layer(e);
  const int x0 = a.x1 + 12, w = lv_area_get_width(&a) - 24, base = a.y2 - 22;
  auto at = [&](uint32_t hz) { return x0 + (int)((uint64_t)(hz - LO) * w / (HI - LO)); };
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  auto bar = [&](int x, int wide, int y1, int y2, uint32_t col, int r) {
    d.bg_color = lv_color_hex(col);
    d.radius = r;
    const lv_area_t b = { x - wide / 2, y1, x - wide / 2 + wide - 1, y2 };
    lv_draw_rect(layer, &d, &b);
  };
  d.bg_color = lv_color_hex(theme::SURFACE_2);
  const lv_area_t line = { x0, base, x0 + w - 1, base };
  lv_draw_rect(layer, &d, &line);
  lv_draw_label_dsc_t t;
  lv_draw_label_dsc_init(&t);
  t.font = THEME_FONT_SMALL;
  t.color = lv_color_hex(theme::TEXT_MUTED);
  t.align = LV_TEXT_ALIGN_CENTER;
  t.text_local = 1;
  for (int mhz = 88; mhz <= 108; mhz++) {
    const int x = at((uint32_t)mhz * 1000000);
    const bool big = mhz % 4 == 0;
    bar(x, 1, base, base + (big ? 5 : 2), theme::TEXT_MUTED, 0);
    if (!big) continue;
    char n[4];
    snprintf(n, sizeof(n), "%d", mhz);
    t.text = n;
    const lv_area_t la = { x - 18, base + 5, x + 17, a.y2 + 4 };
    lv_draw_label(layer, &t, &la);
  }
  for (int i = 0; i < tuner::s_st_n; i++) {
    const int h = LV_CLAMP(6, tuner::s_st[i].snr * 3 / 5, 24);
    bar(at(tuner::s_st[i].hz), 3, base - h, base - 1, tuner::s_st[i].hz == s_hz ? theme::ACCENT : theme::TEXT_MUTED, 1);
  }
  const int x = at(s_hz);
  bar(x, 2, a.y1 + 5, base + 3, theme::ACCENT, 0);
  lv_draw_triangle_dsc_t tr;
  lv_draw_triangle_dsc_init(&tr);
  tr.color = lv_color_hex(theme::ACCENT);
  tr.p[0].x = x - 5; tr.p[0].y = a.y1;
  tr.p[1].x = x + 5; tr.p[1].y = a.y1;
  tr.p[2].x = x;     tr.p[2].y = a.y1 + 7;
  lv_draw_triangle(layer, &tr);
}

static void trimmed(char* s) { for (int i = (int)strlen(s) - 1; i >= 0 && s[i] == ' '; i--) s[i] = '\0'; }

static void show() {
  if (!s_big) return;
  setTextFmt(s_big, "%u.%u", (unsigned)(s_hz / 1000000), (unsigned)(s_hz / 100000 % 10));
  char name[9] = "", text[65] = "";
  const bool scan = s_scanning, up = tuner::on();
  if (up && !scan) tuner::s_rx.rds(name, text);
  trimmed(name);
  trimmed(text);
  const sdr::Station* st = tuner::stationAt(s_hz);
  setText(s_name, scan ? TR("Looking for stations") : name[0] ? name : st && st->name[0] ? st->name : "");
  if (scan) setTextFmt(s_text, "%d%%", LV_CLAMP(0, tuner::s_rx.progress(), 100));
  else setText(s_text, text);
  const bool failed = up && tuner::s_rx.state() == sdr::FAILED;
  if (failed) setText(s_sig, TR("The receiver doesn't answer"));
  else if (!up || scan) setText(s_sig, "");
  else setTextFmt(s_sig, "%s %d dB", TR("Signal"), (int)(tuner::s_rx.snr() + 0.5f));
  if (tuner::s_muted || !tuner::s_vol) setText(s_vol_lbl, UI_SYMBOL_MUTE);
  else setTextFmt(s_vol_lbl, LV_SYMBOL_VOLUME_MAX " %d", tuner::s_vol);
  setTextColor(s_big, scan ? theme::TEXT_MUTED : theme::TEXT);
}

static void tune(uint32_t hz) {
  s_hz = hz < LO ? HI : hz > HI ? LO : hz;
  tuner::ask(config());
  if (s_dial) lv_obj_invalidate(s_dial);
  show();
}
// The next station that way, round the end; without any, a step.
static void station(int dir) {
  uint32_t best = 0, far = 0;
  for (int i = 0; i < tuner::s_st_n; i++) {
    const uint32_t f = tuner::s_st[i].hz;
    if (dir > 0 ? f > s_hz && (!best || f < best) : f < s_hz && f > best) best = f;
    if (!far || (dir > 0 ? f < far : f > far)) far = f;
  }
  if (best || far) tune(best ? best : far); else tune(s_hz + dir * (int)STEP);
}

static void pickFill() {
  if (!s_pick) return;
  static PSRAM_BSS char opts[sdr::Receiver::STATIONS * 18 + 40];
  int k = 0, sel = 0;
  opts[0] = '\0';
  if (!tuner::stationAt(s_hz)) k = snprintf(opts, sizeof(opts), "%u.%u", (unsigned)(s_hz / 1000000), (unsigned)(s_hz / 100000 % 10));
  const int own = k ? 1 : 0;
  for (int i = 0; i < tuner::s_st_n && k < (int)sizeof(opts) - 20; i++) {
    const uint32_t f = tuner::s_st[i].hz;
    if (f == s_hz) sel = i + own;
    k += snprintf(opts + k, sizeof(opts) - k, "%s%u.%u  %s", k ? "\n" : "", (unsigned)(f / 1000000), (unsigned)(f / 100000 % 10), tuner::s_st[i].name);
  }
  choiceSetOptions(s_pick, opts);
  choiceSetSelected(s_pick, sel);
}
static void onPick(lv_event_t* e) {
  char t[24];
  lv_obj_t* c = lv_event_get_target_obj(e);
  choiceItem(choiceOf(c), choiceSelected(c), t, sizeof(t));
  const uint32_t f = (uint32_t)(atof(t) * 10 + 0.5) * 100000;
  if (f >= LO && f <= HI) tune(f);
}
static void onScan(lv_event_t*) {
  if (!tuner::on()) return;
  s_scanning = true;
  tuner::s_rx.scan();
  show();
}
static void onGain(lv_event_t* e) {
  static const uint8_t G[] = { 0, 3, 6, 9, 12 };
  s_gain = G[LV_CLAMP(0, choiceSelected(lv_event_get_target_obj(e)), 4)];
  tuner::ask(config());
}
static void onSleepTimer(lv_event_t* e) {
  tuner::s_sleep = (uint8_t)choiceSelected(lv_event_get_target_obj(e));
  tuner::s_key_ms = millis();
  lvport::nvs::putU8("mc_sdr", "sleep", tuner::s_sleep);
}

}  // namespace fmview

static const char* sdrGainOpts() {
  static char t[48];
  textfit::fmt(t, sizeof(t), "%s\n3\n6\n9\n12", TR("Auto"));
  return t;
}
// Out of sight, for the screen's options (Options.h) alone.
static lv_obj_t* sdrOption(lv_obj_t* body, const char* opts, int sel, const char* name, lv_event_cb_t cb) {
  lv_obj_t* c = choiceCreate(body, opts, sel, name);
  lv_obj_set_ignore_layout(c, true);
  lv_obj_add_event_cb(c, cb, LV_EVENT_VALUE_CHANGED, NULL);
  toOptions(c, true, name);
  return c;
}
static void sdrSleepOption(lv_obj_t* body) {
  static char opts[64];
  textfit::fmt(opts, sizeof(opts), "%s\n15 min\n30 min\n60 min", TR("Off"));
  sdrOption(body, opts, tuner::s_sleep, TR("Sleep timer"), fmview::onSleepTimer);
}
static lv_obj_t* sdrPaused(lv_obj_t* row) { return label(row, i18n::Join(UI_SYMBOL_RADIO "  ", TR("Mesh paused")), THEME_FONT_SMALL, theme::TEXT_MUTED); }


// What the GPS says the sea's level is over the ellipsoid here (some 40 m in
// Poland), kept for when it's off: others tell their height from the latter.
static float geoidM() {
  static int kept = -1;
  if (kept < 0) kept = lvport::nvs::getU8("mc_sdr", "geoid", 110);
  const GpsSky* g = gpsview::sky();
  if (g && g->geoid_m != 0) {
    const int v = LV_CLAMP(1, (int)lroundf(g->geoid_m) + 110, 250);
    if (abs(v - kept) > 1) { kept = v; lvport::nvs::putU8("mc_sdr", "geoid", v); }
  }
  return kept - 110;
}

// lo..hi as it was swept: `db` over the noise, Receiver::COLS of them (null:
// not yet), its scale along the foot, what is tuned to (0: nothing) marked.
static void sdrStrip(lv_event_t* e, const float* db, uint32_t lo, uint32_t hi, uint32_t tuned) {
  lv_area_t a;
  lv_obj_get_coords(lv_event_get_target_obj(e), &a);
  lv_layer_t* layer = lv_event_get_layer(e);
  const int lh = lv_font_get_line_height(THEME_FONT_SMALL), base = a.y2 - lh - 3, x0 = a.x1 + 12, w = lv_area_get_width(&a) - 24, top = a.y1 + 9;
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  auto bar = [&](int x1, int x2, int y1, int y2, uint32_t col) {
    d.bg_color = lv_color_hex(col);
    const lv_area_t b = { x1, y1, x2, y2 };
    lv_draw_rect(layer, &d, &b);
  };
  auto at = [&](uint32_t hz) { return x0 + (int)((uint64_t)(hz - lo) * (w - 1) / (hi - lo)); };
  bar(x0, x0 + w - 1, base, base, theme::SURFACE_2);
  const uint32_t step = (uint32_t)chart::niceStep((int)((hi - lo) / 1000), 1, 6) * 1000;
  for (uint32_t hz = (lo + step - 1) / step * step; hz <= hi; hz += step) {
    const int x = at(hz);
    bar(x, x, base, base + 3, theme::TEXT_MUTED);
    char t[12];
    tuner::fmtMhz(t, sizeof(t), hz, -1);
    const int tw = chart::textW(t), tx = LV_CLAMP((int)a.x1, x - tw / 2, (int)a.x2 - tw);
    chart::text(layer, t, tx, base + 4, tx + tw + 1, LV_TEXT_ALIGN_LEFT, theme::TEXT_MUTED);
  }
  const bool mark = tuned >= lo && tuned <= hi;
  if (db) {
    const int C = sdr::Receiver::COLS;
    float most = 15;
    for (int i = 0; i < C; i++) if (db[i] > most) most = db[i];
    int c = 0;
    for (int x = 0; x + 1 < w; x += 3) {   // bars of two, a gap of one
      const int end = (x + 3) * C / w;
      float v = -200;
      for (; c < end && c < C; c++) if (db[c] > v) v = db[c];
      const int h = LV_CLAMP(1, (int)((v - 1) / most * (base - top)), base - top);
      bar(x0 + x, x0 + x + 1, base - h, base - 1, mark && abs(x0 + x + 1 - at(tuned)) <= 3 ? theme::ACCENT : theme::TEXT_MUTED);
    }
  }
  if (!mark) return;
  const int x = at(tuned);
  lv_draw_triangle_dsc_t t;
  lv_draw_triangle_dsc_init(&t);
  t.color = lv_color_hex(theme::ACCENT);
  t.p[0].x = x - 5; t.p[0].y = a.y1;
  t.p[1].x = x + 5; t.p[1].y = a.y1;
  t.p[2].x = x;     t.p[2].y = a.y1 + 7;
  lv_draw_triangle(layer, &t);
}

static void onOpenFm(lv_event_t*) { s_ui->showFm(); }
static void onOpenSpectrum(lv_event_t*) { s_ui->showSpectrum(); }

void UITask::showFm() {
  using namespace fmview;
  if (!sdrRoom()) return;
  load();
  _screen = SCR_FM;
  lv_obj_t* body = newScreen(TR("FM radio"), true);
  lv_obj_set_scrollable(body, false);
  lv_obj_set_flex_align(body, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(body, 0, 0);
  lv_obj_set_style_pad_ver(body, 3, 0);
  headerButton(_header, i18n::Join(LV_SYMBOL_REFRESH " ", TR("Look for stations")), onScan, 0, NULL);
  s_pick = sdrOption(body, "", 0, TR("Station"), onPick);
  sdrOption(body, sdrGainOpts(), s_gain / 3, TR("Gain"), onGain);
  sdrSleepOption(body);

  s_name = label(body, "", THEME_FONT_LARGE, theme::ACCENT);
  lv_obj_set_height(s_name, lv_font_get_line_height(THEME_FONT_LARGE));
  lv_obj_t* f = flexBox(body, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(f, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(f, 8, 0);
  s_big = label(f, "", THEME_FONT_CLOCK, theme::TEXT);
  lv_obj_set_style_pad_bottom(label(f, "MHz", THEME_FONT_BODY, theme::TEXT_MUTED), 6, 0);
  s_text = label(body, "", THEME_FONT_SMALL, theme::TEXT);
  lv_obj_set_width(s_text, LV_PCT(100));
  lv_obj_set_height(s_text, 2 * lv_font_get_line_height(THEME_FONT_SMALL));
  lv_obj_set_style_text_align(s_text, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_long_mode(s_text, LV_LABEL_LONG_MODE_DOTS);
  s_dial = lv_obj_create(body);
  lv_obj_remove_style_all(s_dial);
  lv_obj_set_clickable(s_dial, false);
  lv_obj_set_size(s_dial, LV_PCT(100), 54);
  lv_obj_add_event_cb(s_dial, onDialDraw, LV_EVENT_DRAW_MAIN, NULL);
  lv_obj_t* low = flexBox(body, LV_FLEX_FLOW_ROW);
  lv_obj_set_width(low, LV_PCT(100));
  lv_obj_set_flex_align(low, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  s_sig = label(low, "", THEME_FONT_SMALL, theme::TEXT_MUTED);
  sdrPaused(low);
  s_vol_lbl = label(low, "", THEME_FONT_SMALL, theme::TEXT);
  lv_obj_add_event_cb(body, [](lv_event_t*) { s_name = s_big = s_text = s_dial = s_sig = s_vol_lbl = s_pick = nullptr; }, LV_EVENT_DELETE, NULL);

  s_scanning = tuner::s_st_n == 0;   // the first time here
  tuner::s_muted = false;
  tuner::ask(config());
  pickFill();
  show();
}

// ── Spectrum ────────────────────────────────────────────────────────────────
namespace specview {

struct Band { const char* name; uint32_t hz; uint8_t mode; uint8_t step; uint8_t span; };
static const uint32_t STEPS[] = { 5000, 6250, 10000, 12500, 25000, 50000, 100000 };
static const char* const STEP_OPTS = "5 kHz\n6.25 kHz\n10 kHz\n12.5 kHz\n25 kHz\n50 kHz\n100 kHz";
static const int STEP_N = sizeof(STEPS) / sizeof(STEPS[0]);
static const uint32_t SPANS[] = { 0, 1000000, 2000000, 5000000, 10000000, 20000000 };
static const int SPAN_N = sizeof(SPANS) / sizeof(SPANS[0]);
static const uint8_t SQUELCH[] = { 0, 6, 10, 15 };
static const Band BANDS[] = {   // the first is where the mesh is
  { TRN("Mesh"),          869618000, sdr::NFM, 4, 1 },
  { TRN("Broadcast FM"),   98000000, sdr::WFM, 6, 5 },
  { TRN("Airband"),       127500000, sdr::AM,  4, 5 },
  { TRN("2 m amateur"),   145000000, sdr::NFM, 3, 2 },
  { TRN("Marine"),        156800000, sdr::NFM, 4, 0 },
  { TRN("70 cm amateur"), 433500000, sdr::NFM, 3, 2 },
  { TRN("PMR446"),        446100000, sdr::NFM, 1, 1 },
  { TRN("868 MHz"),       868500000, sdr::NFM, 4, 3 },
};
static const int BAND_N = sizeof(BANDS) / sizeof(BANDS[0]);

static uint32_t s_hz = 0;
static uint8_t s_mode = sdr::NFM, s_step = 4, s_span = 1, s_sq = 0, s_gain = 0;
static const int W = sdr::Receiver::COLS, PLOT_H = 72, FALL_H = 64, AXIS_H = 18;
static uint16_t* s_px = nullptr;         // the plot and the waterfall under it, in one picture each
static lv_image_dsc_t s_plot_dsc, s_fall_dsc;
static lv_obj_t* s_box = nullptr;        // the screen they're on
static PSRAM_BSS float s_db[W], s_mean[W];   // as it is, and over the last pictures
static float s_floor = -100, s_high = 40;   // the noise, and what the plot shows over it, dB
static uint32_t s_seq = 0;
static lv_obj_t *s_freq = nullptr, *s_what = nullptr, *s_plot = nullptr, *s_fall = nullptr, *s_axis[3] = {}, *s_sig = nullptr, *s_snd = nullptr, *s_mode_c = nullptr, *s_step_c = nullptr;
static Every s_next, s_next_pic;

static uint32_t span() { return SPANS[s_span] ? SPANS[s_span] : (uint32_t)sdr::RATE; }
using tuner::fmtMhz;
static sdr::Config config() {
  sdr::Config c;
  c.hz = s_hz;
  c.span = SPANS[s_span];
  c.mode = (sdr::Mode)s_mode;
  c.gain = s_gain;
  c.squelch = SQUELCH[s_sq];
  return c;
}
static void load() {
  if (s_hz) return;
  tuner::stationsLoad();
  char t[48];
  lvport::nvs::getStr("mc_sdr", "spec", t, sizeof(t));
  unsigned long hz = 0;
  int m = 0, st = 0, sp = 0, sq = 0;
  if (sscanf(t, "%lu,%d,%d,%d,%d", &hz, &m, &st, &sp, &sq) == 5 && hz >= sdr::MIN_HZ && hz <= sdr::MAX_HZ) {
    s_hz = (uint32_t)hz;
    s_mode = (uint8_t)LV_CLAMP(0, m, sdr::MODES - 1);
    s_step = (uint8_t)LV_CLAMP(0, st, STEP_N - 1);
    s_span = (uint8_t)LV_CLAMP(0, sp, SPAN_N - 1);
    s_sq = (uint8_t)LV_CLAMP(0, sq, 3);
  } else s_hz = (uint32_t)(the_mesh.radioFreq() * 1000.0f + 0.5f) * 1000;
  if (s_hz < sdr::MIN_HZ || s_hz > sdr::MAX_HZ) s_hz = BANDS[0].hz;
}
static void save() {
  if (!s_hz) return;
  char t[48];
  snprintf(t, sizeof(t), "%lu,%d,%d,%d,%d", (unsigned long)s_hz, s_mode, s_step, s_span, s_sq);
  lvport::nvs::putStr("mc_sdr", "spec", t);
}

static uint16_t rgb(uint32_t c) {
  const uint16_t v = (uint16_t)((c >> 8 & 0xF800) | (c >> 5 & 0x07E0) | (c >> 3 & 0x001F));
#ifdef UI_FLUSH_DMA
  return __builtin_bswap16(v);
#else
  return v;
#endif
}
// Quiet to strong: the background, the accent, the text's color.
static uint16_t s_heat[64];
static void heatMake() {
  for (int i = 0; i < 64; i++)
    s_heat[i] = rgb(i < 40 ? theme::mix(theme::ACCENT, theme::BG, i * 100 / 40) : theme::mix(theme::TEXT, theme::ACCENT, (i - 40) * 100 / 23));
}
static float unit(float db) { const float v = (db - s_floor) / s_high; return v < 0 ? 0 : v > 1 ? 1 : v; }

static int halfWidthCols() {   // what is heard
  const int hz = s_mode == sdr::WFM ? 90000 : s_mode == sdr::NFM ? 6250 : 4500;
  return (int)((int64_t)hz * W / span());
}
static void drawPlot() {
  const uint16_t bg = rgb(theme::BG), grid = rgb(theme::SURFACE), heard = rgb(theme::SURFACE_2), fill = rgb(theme::mix(theme::ACCENT, theme::BG, 28)), edge = rgb(theme::ACCENT), mark = rgb(theme::TEXT);
  const int hw = SPANS[s_span] ? 0 : halfWidthCols();
  int last = -1;
  for (int x = 0; x < W; x++) {
    const int y = PLOT_H - 1 - (int)(unit(s_db[x]) * (PLOT_H - 4));
    const bool in = hw && abs(x - W / 2) <= hw;
    uint16_t* p = s_px + x;
    for (int r = 0; r < PLOT_H; r++, p += W) *p = r > y ? fill : in ? heard : r % 18 == 0 ? grid : bg;
    if (last < 0) last = y;
    for (int r = y < last ? y : last; r <= (y < last ? last : y); r++) s_px[r * W + x] = edge;   // joined up
    last = y;
  }
  for (int r = 0; r < PLOT_H; r += 3) s_px[r * W + W / 2] = mark;
}
static void fallRow() {
  uint16_t* f = s_px + PLOT_H * W;
  memmove(f + W, f, (FALL_H - 1) * W * 2);
  for (int x = 0; x < W; x++) f[x] = s_heat[(int)(unit(s_db[x]) * 63)];
}
static void clearFall() {
  if (!s_px) return;
  const uint16_t bg = rgb(theme::BG);
  for (int i = PLOT_H * W; i < (PLOT_H + FALL_H) * W; i++) s_px[i] = bg;
}
// The noise is where a fifth of the columns are under; the plot is 40 dB high,
// more for a louder one.
static void range(bool now) {
  uint16_t hist[160] = {};
  float top = -200;
  int seen = 0;
  for (int x = 0; x < W; x++) {
    if (s_db[x] <= sdr::UNSEEN) continue;
    seen++;
    hist[LV_CLAMP(0, (int)(s_db[x] + 150), 159)]++;
    if (s_db[x] > top) top = s_db[x];
  }
  if (!seen) return;
  int under = 0, b = 0;
  while (b < 159 && (under += hist[b]) < seen / 5) b++;
  const float lo = b - 150 - 4, high = top + 4 - lo > 40 ? top + 4 - lo : 40;
  s_floor += (lo - s_floor) * (now ? 1 : 0.08f);
  s_high += (high - s_high) * (now ? 1 : high > s_high ? 0.3f : 0.08f);
}
static void meanAdd() {
  for (int x = 0; x < W; x++) if (s_db[x] > sdr::UNSEEN) s_mean[x] = s_mean[x] <= sdr::UNSEEN ? s_db[x] : s_mean[x] + (s_db[x] - s_mean[x]) * 0.3f;
}

static void show() {
  if (!s_freq) return;
  char f[16], a[48];
  setTextFmt(s_freq, "%s MHz", fmtMhz(f, sizeof(f), s_hz, 3));
  static const char* const MODE[] = { "FM", "NFM", "AM" };
  if (SPANS[s_span]) setTextFmt(s_what, "%u MHz", (unsigned)(SPANS[s_span] / 1000000));
  else setTextFmt(s_what, "%s  %u.%02u kHz", MODE[s_mode], (unsigned)(STEPS[s_step] / 1000), (unsigned)(STEPS[s_step] % 1000 / 10));
  const int places = SPANS[s_span] >= 5000000 ? 1 : SPANS[s_span] ? 2 : 3;
  for (int i = 0; i < 3; i++) setText(s_axis[i], fmtMhz(a, sizeof(a), s_hz - span() / 2 + (uint32_t)((uint64_t)span() * i / 2), places));
  const bool up = tuner::on();
  if (up && tuner::s_rx.state() == sdr::FAILED) setText(s_sig, TR("The receiver doesn't answer"));
  else if (!up || SPANS[s_span]) setText(s_sig, "");
  else setTextFmt(s_sig, "%s %d dB", TR("Signal"), (int)(tuner::s_rx.snr() + 0.5f));
  if (SPANS[s_span]) setText(s_snd, "");
  else if (tuner::s_muted || !tuner::s_vol) setText(s_snd, UI_SYMBOL_MUTE);
  else { setTextFmt(s_snd, LV_SYMBOL_VOLUME_MAX " %d", tuner::s_vol); setTextColor(s_snd, tuner::s_rx.open() ? theme::TEXT : theme::TEXT_MUTED); }
}

static void retune(bool fresh) {   // `fresh`: another place, another scale
  tuner::ask(config());
  if (fresh) {
    clearFall();
    for (int x = 0; x < W; x++) s_db[x] = s_mean[x] = sdr::UNSEEN;
    s_seq = 0;
  }
  show();
}
static void tune(uint32_t hz) {
  const uint32_t was = s_hz;
  s_hz = LV_CLAMP(sdr::MIN_HZ, hz, sdr::MAX_HZ);
  // What is seen goes along, and the last seconds of it.
  sdr::moveColumns(s_db, W, was, s_hz, span(), sdr::UNSEEN);
  sdr::moveColumns(s_mean, W, was, s_hz, span(), sdr::UNSEEN);
  if (s_px) {
    const uint16_t bg = rgb(theme::BG);
    for (int r = 0; r < FALL_H; r++) sdr::moveColumns(s_px + (PLOT_H + r) * W, W, was, s_hz, span(), bg);
    drawPlot();
    if (s_plot) { lv_obj_invalidate(s_plot); lv_obj_invalidate(s_fall); }
  }
  retune(false);
}
static uint32_t stepHz() {
  switch (s_span) { case 0: return STEPS[s_step]; case 1: return 25000; case 2: return 50000; case 3: return 125000; case 4: return 250000; default: return 500000; }
}
// The strongest within `reach` columns of the middle, on the channel it must be on.
static void toPeak(int reach) {
  int best = W / 2;
  for (int x = LV_CLAMP(0, W / 2 - reach, W - 1); x <= LV_CLAMP(0, W / 2 + reach, W - 1); x++) if (s_mean[x] > s_mean[best]) best = x;
  if (s_mean[best] < s_floor + 10) return;
  const bool wide = s_mode == sdr::WFM;
  const uint32_t grid = wide ? 100000 : s_mode == sdr::AM ? 5000 : 6250;
  const float per = (float)span() / W, at = wide ? sdr::middleOf(s_mean, W, best, LV_MAX(1, (int)(100000 / per))) : best;
  uint32_t hz = (uint32_t)((int64_t)s_hz + (int64_t)((at + 0.5f - W / 2) * per));
  hz = (hz + grid / 2) / grid * grid;
  // A station found before (FM radio) that it can only be.
  if (wide) for (int i = 0; i < tuner::s_st_n; i++) if (labs((long)tuner::s_st[i].hz - (long)hz) <= 100000) { hz = tuner::s_st[i].hz; break; }
  tune(hz);
}
static void setSpan(int i) {
  if (i < 0 || i >= SPAN_N || i == s_span) return;
  if (i == 0) toPeak(W / 40);   // to be heard: right on it
  s_span = (uint8_t)i;
  retune(true);
}

static void onBand(lv_event_t* e) {
  const int i = LV_CLAMP(0, choiceSelected(lv_event_get_target_obj(e)), BAND_N - 1);
  const Band& b = BANDS[i];
  s_hz = i == 0 ? (uint32_t)(the_mesh.radioFreq() * 1000.0f + 0.5f) * 1000 : b.hz;
  if (s_hz < sdr::MIN_HZ || s_hz > sdr::MAX_HZ) s_hz = b.hz;
  s_mode = b.mode;
  s_step = b.step;
  s_span = b.span;
  if (s_mode_c) choiceSetSelected(s_mode_c, s_mode);
  if (s_step_c) choiceSetSelected(s_step_c, s_step);
  retune(true);
}
static void onMode(lv_event_t* e)    { s_mode = (uint8_t)choiceSelected(lv_event_get_target_obj(e)); retune(false); }
static void onStep(lv_event_t* e)    { s_step = (uint8_t)choiceSelected(lv_event_get_target_obj(e)); show(); }
static void onSquelch(lv_event_t* e) { s_sq = (uint8_t)choiceSelected(lv_event_get_target_obj(e)); retune(false); }
static void onGain(lv_event_t* e)    { s_gain = (uint8_t)(choiceSelected(lv_event_get_target_obj(e)) * 3); retune(false); }
static void onVolume(lv_event_t* e)  { tuner::s_vol = (uint8_t)choiceSelected(lv_event_get_target_obj(e)); lvport::nvs::putU8("mc_sdr", "vol", tuner::s_vol); show(); }
static void onPeak(lv_event_t*)      { toPeak(W); }

}  // namespace specview

void UITask::showSpectrum() {
  using namespace specview;
  if (!sdrRoom()) return;
  load();
  if (!s_px) s_px = (uint16_t*)lv_malloc(W * (PLOT_H + FALL_H) * 2);
  if (!s_px) { sdrStop(); showToast(TR("Not enough memory")); return; }
  _screen = SCR_SPECTRUM;
  lv_obj_t* body = newScreen(TR("Spectrum"), true);
  lv_obj_set_scrollable(body, false);
  lv_obj_set_style_pad_all(body, 0, 0);
  lv_obj_set_style_pad_row(body, 0, 0);
  heatMake();
  clearFall();
  for (int x = 0; x < W; x++) s_db[x] = s_mean[x] = sdr::UNSEEN;
  headerButton(_header, i18n::Join(LV_SYMBOL_UP " ", TR("To the strongest")), onPeak, 0, NULL);
  static PSRAM_BSS char bands[200];
  int k = 0;
  for (int i = 0; i < BAND_N; i++) { textfit::fmt(bands + k, sizeof(bands) - k, "%s%s", i ? "\n" : "", i18n::tr(BANDS[i].name)); k = (int)strlen(bands); }
  int band = 0;
  for (int i = 1; i < BAND_N; i++) if (s_hz + 10000000 > BANDS[i].hz && s_hz < BANDS[i].hz + 10000000 && llabs((int64_t)s_hz - BANDS[i].hz) < llabs((int64_t)s_hz - BANDS[band].hz)) band = i;
  sdrOption(body, bands, band, TR("Band"), onBand);
  s_mode_c = sdrOption(body, "FM\nNFM\nAM", s_mode, TR("Mode"), onMode);
  s_step_c = sdrOption(body, STEP_OPTS, s_step, TR("Step"), onStep);
  static char sq[48];
  textfit::fmt(sq, sizeof(sq), "%s\n6 dB\n10 dB\n15 dB", TR("Off"));
  sdrOption(body, sq, s_sq, TR("Squelch"), onSquelch);
  sdrOption(body, "0\n1\n2\n3\n4\n5\n6\n7\n8\n9\n10", tuner::s_vol, TR("Volume"), onVolume);
  sdrOption(body, sdrGainOpts(), s_gain / 3, TR("Gain"), onGain);

  auto line = [&](int h) {
    lv_obj_t* r = flexBox(body, LV_FLEX_FLOW_ROW);
    lv_obj_set_size(r, LV_PCT(100), h);
    lv_obj_set_style_pad_hor(r, theme::PAD, 0);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    return r;
  };
  lv_obj_t* r = line(0);
  lv_obj_set_flex_grow(r, 1);
  s_freq = label(r, "", THEME_FONT_TITLE, theme::TEXT);
  s_what = label(r, "", THEME_FONT_SMALL, theme::TEXT_MUTED);
  gallery::dscInit(s_plot_dsc, s_px, W, PLOT_H);
  gallery::dscInit(s_fall_dsc, s_px + PLOT_H * W, W, FALL_H);
  drawPlot();
  s_plot = lv_image_create(body);
  lv_image_set_src(s_plot, &s_plot_dsc);
  r = line(AXIS_H);
  for (lv_obj_t*& l : s_axis) l = label(r, "", THEME_FONT_SMALL, theme::TEXT_MUTED);
  s_fall = lv_image_create(body);
  lv_image_set_src(s_fall, &s_fall_dsc);
  r = line(AXIS_H);
  s_sig = label(r, "", THEME_FONT_SMALL, theme::TEXT_MUTED);
  sdrPaused(r);
  s_snd = label(r, "", THEME_FONT_SMALL, theme::TEXT);
  s_box = body;
  lv_obj_add_event_cb(body, [](lv_event_t* e) {
    if (lv_event_get_target_obj(e) != s_box) return;   // the one before it, deleted once this is up
    lv_image_cache_drop(&s_plot_dsc);
    lv_image_cache_drop(&s_fall_dsc);
    lv_free(s_px);
    s_px = nullptr;
    s_box = s_freq = s_what = s_plot = s_fall = s_sig = s_snd = s_mode_c = s_step_c = nullptr; for (lv_obj_t*& l : s_axis) l = nullptr;
  }, LV_EVENT_DELETE, NULL);
  tuner::s_muted = false;
  retune(false);
}
#endif  // HAS_SDR
