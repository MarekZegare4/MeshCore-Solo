#pragma once
// Home > Weather balloons: the radiosondes the weather services send up twice
// a day, heard on 400-406 MHz by the mesh's LR2021 (helpers/sdr/Rs41.h reads
// them, SondeHunt.h finds them). The mesh waits meanwhile, as with the FM radio.
//
//   looking    the band as it was swept, and what is being listened to in it
//   one heard  how high, how far and which way, its flight so far, and where
//              and when it will come down
//   the map    where it is, the way it went and will go; the receiver goes on
//
// OK opens the map, Left and Right go round the balloons heard (and past the
// last look for others), OK held or Up has the rest. What was heard stays on
// the map after leaving, till the device restarts.
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp after SdrScreen.h.

#if HAS_SDR
#include <helpers/sdr/SondeHunt.h>

namespace sondeview {

static const int TRACK = 120, MAX_HEARD = 6;
struct Heard {
  sdr::Sonde last;                 // its position, when that frame had none: the one before's
  sdr::SondeFall fall;
  uint32_t hz, first_ms, last_ms;
  bool placed, land;
  double land_lat, land_lon;
  uint32_t land_ms;                // when, on millis()
  int32_t shown_lat, shown_lon;    // the landing it was last navigated to
  // The way it went: normalised, off (ox, oy); one more for where it is.
  double ox, oy;
  float x[TRACK + 1], y[TRACK + 1];
  int16_t tens[TRACK];             // height, in 10 m
  uint32_t at[TRACK];              // ms
  int n;
  uint32_t every;
};
static Heard* s_h = nullptr;       // PSRAM, on the first visit
static int s_n = 0, s_sel = -1;    // -1: looking
static PSRAM_BSS sdr::SondeHunt s_hunt;
static PSRAM_BSS float s_strip[sdr::Receiver::COLS];   // the last sweep, dB over the noise
static bool s_strip_on = false, s_map = false, s_begun = false;
static uint32_t s_seq = 0, s_frames = 0;
static int s_titled = 0;           // how many its title counts
static int s_skip = 0;             // pictures still from before the last tuning
static uint8_t s_gain = 0;
static char s_goto[9] = "";        // navigated to: its landing is kept up to date
static Every s_next, s_next_show, s_next_draw;
static PSRAM_BSS chart::Chart s_chart;
static char s_ago[24];
static lv_obj_t *s_box = nullptr, *s_big = nullptr, *s_unit = nullptr, *s_climb = nullptr, *s_dist = nullptr, *s_dir = nullptr, *s_land_l = nullptr,
                *s_nums = nullptr, *s_plot = nullptr, *s_state = nullptr, *s_chart_o = nullptr;
static lv_point_precise_t* s_pts = nullptr;
static int s_pts_n = 0, s_fall_n = 0;
static lv_point_precise_t s_fall_pts[8];
static int32_t s_px0 = 0, s_py0 = 0;
static lv_obj_t* s_line = nullptr;

static sdr::Config config() {
  sdr::Config c = s_hunt.config();
  c.gain = s_gain;
  return c;
}
// Another place to listen: not somebody at the keys, so the sleep timer runs on.
static void retune() {
  tuner::s_cfg = config();
  if (tuner::s_on) tuner::s_rx.set(tuner::s_cfg);
  s_skip = 2;
}
static Heard* shown() { return s_sel >= 0 && s_sel < s_n ? &s_h[s_sel] : nullptr; }
static bool following(const Heard& h) { return s_hunt.phase() == sdr::SondeHunt::FOLLOW && s_hunt.hz() == h.hz; }
static bool heardNow(const Heard& h, uint32_t now) { return now - h.last_ms < 6000; }
static bool down(const Heard& h) { return h.fall.top() > h.last.fix.alt + 1000 && !h.land; }

static void trackAdd(Heard& h, uint32_t now) {
  const double x = navmap::normX((int32_t)lround(h.last.fix.lon * 1e6)), y = navmap::normY((int32_t)lround(h.last.fix.lat * 1e6));
  if (!h.n) { h.ox = x; h.oy = y; h.every = 5000; }
  h.x[h.n] = (float)(x - h.ox);    // where it is: the line's end, till the next point
  h.y[h.n] = (float)(y - h.oy);
  if (h.n && now - h.at[h.n - 1] < h.every) return;
  if (h.n == TRACK) {              // full: every other one
    for (int i = 0; i < TRACK / 2; i++) { h.x[i] = h.x[2 * i]; h.y[i] = h.y[2 * i]; h.tens[i] = h.tens[2 * i]; h.at[i] = h.at[2 * i]; }
    h.n = TRACK / 2;
    h.every *= 2;
    h.x[h.n] = (float)(x - h.ox);
    h.y[h.n] = (float)(y - h.oy);
  }
  h.tens[h.n] = (int16_t)LV_CLAMP(-100, lroundf(h.last.fix.alt / 10), 5000);
  h.at[h.n] = now;
  h.n++;
  h.x[h.n] = h.x[h.n - 1];
  h.y[h.n] = h.y[h.n - 1];
}

// A frame came; which balloon's, -1: not known (its name was in a damaged part).
static int heard(const sdr::Sonde& s, uint32_t now, float ground) {
  int k = -1;
  for (int i = 0; i < s_n; i++) if (s.fix.serial[0] ? !strcmp(s_h[i].last.fix.serial, s.fix.serial) : following(s_h[i])) k = i;
  if (k < 0 && !s.fix.serial[0]) return -1;
  if (k < 0) {
    if (s_n < MAX_HEARD) k = s_n++;
    else {                         // the one not heard for the longest
      k = s_sel == 0 ? 1 : 0;
      for (int i = 0; i < s_n; i++) if (i != s_sel && now - s_h[i].last_ms > now - s_h[k].last_ms) k = i;
    }
    s_h[k] = Heard();
    s_h[k].first_ms = now;
  }
  Heard& h = s_h[k];
  const sdr::Rs41Fix was = h.last.fix;
  h.last = s;
  h.hz = s_hunt.hz();
  h.last_ms = now;
  if (!s.fix.placed) {
    h.last.fix.lat = was.lat; h.last.fix.lon = was.lon; h.last.fix.alt = was.alt;
    h.last.fix.east = was.east; h.last.fix.north = was.north; h.last.fix.up = was.up;
    return k;
  }
  h.placed = true;
  h.fall.add(s.fix);
  trackAdd(h, now);
  float sec;
  h.land = h.fall.land(s.fix, ground, h.land_lat, h.land_lon, sec);
  if (h.land) h.land_ms = now + (uint32_t)(sec * 1000);
  return k;
}

// ── What is drawn ──
static void onStrip(lv_event_t* e) {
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
  auto at = [&](uint32_t hz) { return x0 + (int)((uint64_t)(hz - sdr::SondeHunt::LO) * w / (sdr::SondeHunt::HI - sdr::SondeHunt::LO)); };
  bar(x0, x0 + w - 1, base, base, theme::SURFACE_2);
  for (int mhz = 400; mhz <= 406; mhz++) {
    const int x = LV_MIN(at((uint32_t)mhz * 1000000), x0 + w - 1);
    bar(x, x, base, base + 3, theme::TEXT_MUTED);
    char t[4];
    snprintf(t, sizeof(t), "%d", mhz);
    chart::text(layer, t, x - 20, base + 4, x + 20, LV_TEXT_ALIGN_CENTER, theme::TEXT_MUTED);
  }
  const uint32_t tried = s_hunt.hz();
  if (s_strip_on) {
    float hi = 15;
    for (float v : s_strip) if (v > hi) hi = v;
    const int C = sdr::Receiver::COLS;
    int c = 0;
    for (int x = 0; x + 1 < w; x += 3) {   // bars of two, a gap of one
      const int end = (x + 3) * C / w;
      float v = -200;
      for (; c < end && c < C; c++) if (s_strip[c] > v) v = s_strip[c];
      const int h = LV_CLAMP(1, (int)((v - 1) / hi * (base - top)), base - top);
      const bool on = tried && abs(x0 + x + 1 - at(tried)) <= 3;
      bar(x0 + x, x0 + x + 1, base - h, base - 1, on ? theme::ACCENT : theme::TEXT_MUTED);
    }
  }
  if (!tried || tried < sdr::SondeHunt::LO || tried > sdr::SondeHunt::HI) return;
  const int x = at(tried);
  lv_draw_triangle_dsc_t t;
  lv_draw_triangle_dsc_init(&t);
  t.color = lv_color_hex(theme::ACCENT);
  t.p[0].x = x - 5; t.p[0].y = a.y1;
  t.p[1].x = x + 5; t.p[1].y = a.y1;
  t.p[2].x = x;     t.p[2].y = a.y1 + 7;
  lv_draw_triangle(layer, &t);
}

static bool s_imp = false;
static void chartFill(const Heard& h, uint32_t now) {
  chart::Chart& c = s_chart;
  const uint32_t t0 = h.at[0], span = h.n > 1 && h.at[h.n - 1] > t0 ? h.at[h.n - 1] - t0 : 1;
  c.n = h.n;
  for (int i = 0; i < h.n; i++) {
    c.v[i] = s_imp ? (int16_t)lroundf(h.tens[i] * 0.328084f) : h.tens[i];   // 100 ft, or 10 m
    c.x[i] = (uint16_t)((uint64_t)(h.at[i] - t0) * 10000 / span);
  }
  if (now - t0 < 60000) s_ago[0] = '\0'; else chart::ago((now - t0) / 60000, s_ago, sizeof(s_ago));
}
static void chartMake() {
  chart::Chart& c = s_chart;
  c = chart::Chart();
  c.spaced = true;
  c.bg = theme::BG;
  c.unit = s_imp ? 10 : 100;
  c.min_span = c.unit;
  c.axis = [](int v, int, char* o, size_t n) { if (s_imp) snprintf(o, n, "%dk ft", v / 10); else snprintf(o, n, "%d km", v / 100); };
  c.value = [](const chart::Chart& ch, int i, char* o, size_t n) { snprintf(o, n, s_imp ? "%d ft" : "%d m", ch.v[i] * (s_imp ? 100 : 10)); };
  c.where = [](const chart::Chart&, int i, char* o, size_t n) { const Heard* h = shown(); if (h && i < h->n) chart::ago((millis() - h->at[i]) / 60000, o, n); else o[0] = '\0'; };
  c.under[0] = s_ago;
  c.under[1] = TR("now");
}

// ── The line on the map: the way it went, and dashed the rest of it ──
static void layout(double scale) {
  s_pts_n = s_fall_n = 0;
  if (!s_line || !s_h) return;
  lv_obj_invalidate(s_line);
  const Heard* h = shown();
  if (!h || !h->placed || !s_pts) return;
  lv_area_t a;
  lv_obj_get_coords(s_line, &a);
  s_px0 = a.x1; s_py0 = a.y1;
  if (h->n) s_pts_n = navmap::layoutLine(h->x, h->y, h->n + 1, h->ox, h->oy, a, scale, s_pts, TRACK + 7);
  if (!h->land) return;
  const float x[2] = { h->x[h->n], (float)(navmap::normX((int32_t)lround(h->land_lon * 1e6)) - h->ox) };
  const float y[2] = { h->y[h->n], (float)(navmap::normY((int32_t)lround(h->land_lat * 1e6)) - h->oy) };
  s_fall_n = navmap::layoutLine(x, y, 2, h->ox, h->oy, a, scale, s_fall_pts, 7);
}
static void onLineDraw(lv_event_t* e) {
  lv_obj_t* o = lv_event_get_current_target_obj(e);
  int32_t x0 = s_px0, y0 = s_py0;
  mapstyle::followObj(o, s_pts, s_pts_n, x0, y0);
  x0 = s_px0; y0 = s_py0;
  mapstyle::followObj(o, s_fall_pts, s_fall_n, x0, y0);
  s_px0 = x0; s_py0 = y0;
  mapstyle::dashedPolyline(lv_event_get_layer(e), s_fall_pts, s_fall_n, mapstyle::ROUTE, mapstyle::TRAIL_W, mapstyle::LIGHT_CASE);
  mapstyle::polyline(lv_event_get_layer(e), s_pts, s_pts_n, mapstyle::ROUTE, mapstyle::TRAIL_W, mapstyle::LIGHT_CASE);
}

static void onGain(lv_event_t* e) { s_gain = (uint8_t)(choiceSelected(lv_event_get_target_obj(e)) * 3); tuner::s_key_ms = millis(); retune(); }
static void onOthers(lv_event_t*) { s_ui->sondeStep(s_n - s_sel); }
static void onMapBtn(lv_event_t*) { s_ui->sondeMap(); }
static void onGo(lv_event_t*) { s_ui->sondeGo(); }
static void onSave(lv_event_t*) { s_ui->sondeSave(); }

}  // namespace sondeview

static void onOpenSonde(lv_event_t*) { s_ui->showSonde(); }

// Where you are, or else where the node was said to be.
bool UITask::sondeFrom(int32_t& lat, int32_t& lon) const {
  if (_core->course.currentLocation(lat, lon)) return true;
  if (!_sensors || (_sensors->node_lat == 0 && _sensors->node_lon == 0)) return false;
  lat = (int32_t)lround(_sensors->node_lat * 1e6);
  lon = (int32_t)lround(_sensors->node_lon * 1e6);
  return true;
}

void UITask::showSonde() {
  using namespace sondeview;
  if (!s_h) s_h = psramBuf<Heard>(MAX_HEARD);
  if (!s_pts) s_pts = psramBuf<lv_point_precise_t>(TRACK + 8);
  if (!s_h || !s_pts) { showToast(TR("Not enough memory")); return; }
  const uint32_t now = millis();
  _screen = SCR_SONDE;
  s_map = false;
  s_imp = _prefs && _prefs->units_imperial;
  if (!tuner::on()) {   // from Home: the last one, if it can still be up there
    tuner::stationsLoad();
    s_begun = false;
    s_strip_on = false;
    s_sel = -1;
    for (int i = 0; i < s_n; i++) if (now - s_h[i].last_ms < 3 * 3600000UL && (s_sel < 0 || now - s_h[i].last_ms < now - s_h[s_sel].last_ms)) s_sel = i;
    if (s_sel >= 0) s_hunt.go(s_h[s_sel].hz, now, 15000); else s_hunt.begin(now);
    s_hunt.changed();
    tuner::ask(config());
    s_skip = 2;
  }
  const Heard* h = shown();
  char name[24];
  if (h) snprintf(name, sizeof(name), s_n > 1 ? "%s   %d/%d" : "%s", h->last.fix.serial, s_sel + 1, s_n);
  s_titled = s_n;
  s_big = s_unit = s_climb = s_dist = s_dir = s_land_l = s_nums = s_plot = s_state = s_chart_o = nullptr;
  lv_obj_t* body = newScreen(h ? name : TR("Weather balloons"), true);
  lv_obj_set_scrollable(body, false);
  lv_obj_set_flex_align(body, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(body, 0, 0);
  lv_obj_set_style_pad_ver(body, 3, 0);
  if (h) {
    headerButton(_header, i18n::Join(UI_SYMBOL_MAP " ", TR("Show on the map")), sondeview::onMapBtn, 0, NULL);
    headerButton(_header, i18n::Join(LV_SYMBOL_GPS " ", TR("Navigate to it")), onGo, 0, NULL);
    headerButton(_header, i18n::Join(UI_SYMBOL_FLAG " ", TR("Save the place")), onSave, 0, NULL);
    headerButton(_header, i18n::Join(LV_SYMBOL_REFRESH " ", TR("Look for others")), onOthers, 0, NULL);
  }
  sdrOption(body, sdrGainOpts(), s_gain / 3, TR("Gain"), onGain);
  sdrSleepOption(body);

  auto line = [&](lv_flex_align_t cross) {
    lv_obj_t* r = flexBox(body, LV_FLEX_FLOW_ROW);
    lv_obj_set_width(r, LV_PCT(100));
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_SPACE_BETWEEN, cross, LV_FLEX_ALIGN_CENTER);
    return r;
  };
  if (h) {
    lv_obj_t* r = line(LV_FLEX_ALIGN_END);
    lv_obj_t* up = flexBox(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(up, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(up, 6, 0);
    s_big = label(up, "", THEME_FONT_CLOCK, theme::TEXT);
    s_unit = label(up, "", THEME_FONT_BODY, theme::TEXT_MUTED);
    lv_obj_set_style_pad_bottom(s_unit, 3, 0);
    lv_obj_t* far = flexBox(r, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(far, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(far, 0, 0);
    lv_obj_set_style_pad_bottom(far, 4, 0);
    s_dist = label(far, "", THEME_FONT_TITLE, theme::TEXT);
    s_dir = label(far, "", THEME_FONT_SMALL, theme::TEXT_MUTED);
    r = line(LV_FLEX_ALIGN_CENTER);
    s_climb = label(r, "", THEME_FONT_SMALL, theme::TEXT);
    s_nums = label(r, "", THEME_FONT_SMALL, theme::TEXT);
    chartMake();
    if (h->n) chartFill(*h, now);
    s_chart_o = chart::create(body, s_chart, 0);
    lv_obj_set_user_flag(s_chart_o, FLAG_KEYS, false);
    lv_obj_set_flex_grow(s_chart_o, 1);
    s_land_l = label(body, "", THEME_FONT_BODY, theme::ACCENT);
    lv_obj_set_width(s_land_l, LV_PCT(100));
    lv_label_set_long_mode(s_land_l, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(s_land_l, lv_font_get_line_height(THEME_FONT_BODY));
  } else {
    s_big = label(body, "", THEME_FONT_TITLE, theme::TEXT);
    s_plot = lv_obj_create(body);
    lv_obj_remove_style_all(s_plot);
    lv_obj_set_clickable(s_plot, false);
    lv_obj_set_width(s_plot, LV_PCT(100));
    lv_obj_set_flex_grow(s_plot, 1);
    lv_obj_add_event_cb(s_plot, onStrip, LV_EVENT_DRAW_MAIN, NULL);
    s_land_l = label(body, "", THEME_FONT_SMALL, theme::TEXT_MUTED);
    lv_obj_set_width(s_land_l, LV_PCT(100));
    lv_obj_set_style_text_align(s_land_l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_pad_ver(s_land_l, 4, 0);
    // They go up before the hours the weather models start from, 0 and 12 UTC.
    const uint32_t utc = rtc_clock.getCurrentTime();
    const int tz = tzMinAt(_prefs, utc);
    char a[2][16], t[160];
    for (int i = 0; i < 2; i++) {
      const int m = (675 + 720 * i + tz + 1440) % 1440;
      struct tm ti = {};
      ti.tm_hour = m / 60;
      ti.tm_min = m % 60;
      fmtClock(a[i], sizeof(a[i]), ti, _prefs, true);
    }
    const bool swap = (675 + tz + 1440) % 1440 > (675 + 720 + tz + 1440) % 1440;
    textfit::fmt(t, sizeof(t), TR("Sent up at about %s and %s,\nheard for some two hours"), a[swap ? 1 : 0], a[swap ? 0 : 1]);
    setText(s_land_l, t);
  }
  lv_obj_t* low = line(LV_FLEX_ALIGN_CENTER);
  s_state = label(low, "", THEME_FONT_SMALL, theme::TEXT_MUTED);
  sdrPaused(low);
  s_box = body;
  lv_obj_add_event_cb(body, [](lv_event_t* e) { if (lv_event_get_target_obj(e) != s_box) return;   // the one before it, deleted once this is up
    s_box = s_big = s_unit = s_climb = s_dist = s_dir = s_land_l = s_nums = s_plot = s_state = s_chart_o = nullptr; }, LV_EVENT_DELETE, NULL);
  sondeShow();
}

void UITask::sondeShow() {
  using namespace sondeview;
  if (_screen != SCR_SONDE || !s_state) return;
  const uint32_t now = millis();
  const Heard* h = shown();
  char t[96], a[24], b[24];
  if (tuner::on() && tuner::s_rx.state() == sdr::FAILED) { setText(s_state, TR("The receiver doesn't answer")); return; }
  const uint32_t hz = s_hunt.hz();
  if (!h) {
    if (hz) setTextFmt(s_big, "%.2f MHz?", hz / 1e6); else setText(s_big, TR("Looking for balloons"));
    if (!tuner::on()) setText(s_state, "");
    else if (hz) setTextFmt(s_state, "%s %d dB", TR("Signal"), (int)(tuner::s_rx.snr() + 0.5f));
    else if (s_hunt.rounds()) setText(s_state, TR("Nothing so far"));
    else setText(s_state, "");
    return;
  }
  const sdr::Rs41Fix& x = h->last.fix;
  const uint32_t quiet = now - h->last_ms;
  if (heardNow(*h, now)) setTextFmt(s_state, "%s MHz   %d dB", specview::fmtMhz(a, sizeof(a), h->last.set_hz ? h->last.set_hz : h->hz, 2), (int)(tuner::s_rx.snr() + 0.5f));
  else { char g[24]; chart::ago(quiet / 60000, g, sizeof(g)); textfit::fmt(t, sizeof(t), TR("Last heard: %s"), quiet < 60000 ? TR("under a minute ago") : g); setText(s_state, t); }
  if (!h->placed) {
    setText(s_big, "-");
    setText(s_unit, "");
    setText(s_climb, x.coded ? TR("A military one: its position is coded") : TR("It doesn't know where it is yet"));
    return;
  }
  setTextFmt(s_big, "%d", (int)lroundf(s_imp ? x.alt * 3.28084f : x.alt));
  setText(s_unit, s_imp ? "ft" : "m");
  setTextColor(s_big, heardNow(*h, now) ? theme::TEXT : theme::TEXT_MUTED);
  if (down(*h) && fabsf(x.up) < 1) setText(s_climb, TR("On the ground"));
  else if (s_imp) setTextFmt(s_climb, "%s %d ft/min", x.up < 0 ? LV_SYMBOL_DOWN : LV_SYMBOL_UP, abs((int)lroundf(x.up * 196.85f)));
  else setTextFmt(s_climb, "%s %.1f m/s", x.up < 0 ? LV_SYMBOL_DOWN : LV_SYMBOL_UP, fabsf(x.up));
  const float kmh = hypotf(x.east, x.north) * 3.6f;
  int k = snprintf(t, sizeof(t), s_imp ? "%.0f mph" : "%.0f km/h", s_imp ? kmh * 0.621371f : kmh);
  if (!isnan(h->last.celsius)) snprintf(t + k, sizeof(t) - k, "    %.1f \xC2\xB0%s", s_imp ? h->last.celsius * 1.8f + 32 : h->last.celsius, s_imp ? "F" : "C");
  setText(s_nums, t);
  int32_t la, lo;
  const bool from = sondeFrom(la, lo);
  auto way = [&](double lat, double lon, char* d, size_t dn) {   // how far; returns which way
    const int32_t y = (int32_t)lround(lat * 1e6), z = (int32_t)lround(lon * 1e6);
    geo::fmtDist(d, (int)dn, geo::haversineKm(la, lo, y, z), s_imp, true);
    return geo::bearingDeg(la, lo, y, z);
  };
  if (from) {
    const int deg = way(x.lat, x.lon, a, sizeof(a));
    setText(s_dist, a);
    setTextFmt(s_dir, "%d\xC2\xB0 %s", deg, geo::bearingCardinal(deg));
  } else {
    geo::fmtLatLon(t, sizeof(t), (int32_t)lround(x.lat * 1e6), (int32_t)lround(x.lon * 1e6), true);
    setText(s_dist, "");
    setText(s_dir, t);
  }
  t[0] = '\0';
  if (h->land) {
    const int32_t left = (int32_t)(h->land_ms - now);
    struct tm ti;
    const uint32_t utc = rtc_clock.getCurrentTime() + left / 1000;
    if (_core->localNow(ti) && localTm(utc, tzMinAt(_prefs, utc), ti)) fmtClock(b, sizeof(b), ti, _prefs, true);
    else snprintf(b, sizeof(b), "%d min", left > 0 ? (int)(left / 60000) : 0);
    if (from) {
      const int deg = way(h->land_lat, h->land_lon, a, sizeof(a));
      textfit::fmt(t, sizeof(t), TR("Lands about %s, %s %s of you"), b, a, geo::bearingCardinal(deg));
    } else textfit::fmt(t, sizeof(t), TR("Lands about %s"), b);
  }
  setText(s_land_l, t);
  if (s_chart_o && h->n) { chartFill(*h, now); lv_obj_invalidate(s_chart_o); }
}

// Another of the balloons heard; past the last one, looking for more.
void UITask::sondeStep(int by) {
  using namespace sondeview;
  if (!s_n) return;
  const uint32_t now = millis();
  const int k = ((s_sel < 0 ? s_n : s_sel) + by + 2 * (s_n + 1)) % (s_n + 1);
  tuner::s_key_ms = now;
  s_sel = k == s_n ? -1 : k;
  if (s_sel >= 0) s_hunt.go(s_h[k].hz, now, 15000); else s_hunt.next(now);
  s_hunt.changed();
  retune();
  showSonde();
}

void UITask::sondeMap() {
  using namespace sondeview;
  const Heard* h = shown();
  if (!h || !h->placed) { showToast(TR("Nothing to show yet")); return; }
  s_map = true;
  openMap(true);
  int32_t la0, la1, lo0, lo1, la, lo;
  la0 = la1 = (int32_t)lround(h->last.fix.lat * 1e6);
  lo0 = lo1 = (int32_t)lround(h->last.fix.lon * 1e6);
  auto fold = [&](int32_t a, int32_t b) { la0 = LV_MIN(la0, a); la1 = LV_MAX(la1, a); lo0 = LV_MIN(lo0, b); lo1 = LV_MAX(lo1, b); };
  if (h->land) fold((int32_t)lround(h->land_lat * 1e6), (int32_t)lround(h->land_lon * 1e6));
  if (sondeFrom(la, lo)) fold(la, lo);
  if (la1 - la0 < 4000) { la0 -= 2000; la1 += 2000; }
  mapFit(la0, la1, lo0, lo1);
}
bool UITask::sondeOnMap() const { return sondeview::s_map; }

// To where it comes down, or is.
bool UITask::sondePlace(int32_t& lat, int32_t& lon) const {
  const sondeview::Heard* h = sondeview::shown();
  if (!h || !h->placed) return false;
  lat = (int32_t)lround((h->land ? h->land_lat : h->last.fix.lat) * 1e6);
  lon = (int32_t)lround((h->land ? h->land_lon : h->last.fix.lon) * 1e6);
  return true;
}
void UITask::sondeGo() {
  using namespace sondeview;
  int32_t lat, lon;
  if (!sondePlace(lat, lon)) { showToast(TR("Nothing to show yet")); return; }
  strcpy(s_goto, shown()->last.fix.serial);
  s_h[s_sel].shown_lat = lat;
  s_h[s_sel].shown_lon = lon;
  navSetTarget(0, nullptr, lat, lon, s_goto);
  if (_screen != SCR_MAP) sondeMap();
}
void UITask::sondeSave() {
  int32_t lat, lon;
  if (!sondePlace(lat, lon)) { showToast(TR("Nothing to show yet")); return; }
  const char* name = sondeview::shown()->last.fix.serial;
  if (!_core->waypoints.add(lat, lon, rtc_clock.getCurrentTime(), name)) { showToast(waypointsFull()); return; }
  char t[40];
  textfit::fmt(t, sizeof(t), TR("Saved %s"), name);
  showToast(t);
}

// ── On the map (NavMap.h) ───────────────────────────────────────────────────
void UITask::sondeLayer(lv_obj_t* marks) {
  using namespace sondeview;
  s_line = lv_obj_create(marks);
  lv_obj_remove_style_all(s_line);
  lv_obj_set_size(s_line, LV_PCT(100), LV_PCT(100));
  lv_obj_set_clickable(s_line, false);
  lv_obj_add_event_cb(s_line, onLineDraw, LV_EVENT_DRAW_MAIN, nullptr);
  lv_obj_add_event_cb(s_line, [](lv_event_t*) { s_line = nullptr; }, LV_EVENT_DELETE, nullptr);
  s_pts_n = s_fall_n = 0;
}
void UITask::sondeLayout(double scale) { sondeview::layout(scale); }
void UITask::sondeMarks() {
  using namespace sondeview;
  for (int i = 0; i < s_n; i++) {
    const Heard& h = s_h[i];
    if (!h.placed || millis() - h.last_ms > 12 * 3600000UL) continue;
    char t[40], d[16];
    geo::fmtHeight(d, sizeof(d), (int)h.last.fix.alt, _prefs && _prefs->units_imperial);
    textfit::fmt(t, sizeof(t), "%s  %s", h.last.fix.serial, d);
    addMapMark(mapview::MK_SONDE, i, (int32_t)lround(h.last.fix.lat * 1e6), (int32_t)lround(h.last.fix.lon * 1e6), mapstyle::ROUTE, t);
    if (!h.land) continue;
    textfit::fmt(t, sizeof(t), TR("Landing of %s"), h.last.fix.serial);
    addMapMark(mapview::MK_SONDE, i, (int32_t)lround(h.land_lat * 1e6), (int32_t)lround(h.land_lon * 1e6), theme::ACCENT, t);
  }
}
void UITask::sondeMark(int i) {   // picked there
  using namespace sondeview;
  if (i < 0 || i >= s_n) return;
  s_sel = i;
  sondeGo();
}

// ── Every pass of the loop, while it listens ────────────────────────────────
void UITask::sondeTick() {
  using namespace sondeview;
  if (!s_next.due(100)) return;
  const uint32_t now = millis();
  if (!s_begun) { s_begun = true; s_seq = s_frames = 0; if (s_hunt.phase() == sdr::SondeHunt::SWEEP) s_hunt.begin(now); else s_hunt.go(s_hunt.hz(), now, 15000); s_hunt.changed(); }
  const sdr::SondeHunt::Phase was = s_hunt.phase();
  static PSRAM_BSS float db[sdr::Receiver::COLS];
  const uint32_t seq = tuner::s_rx.spectrum(db);
  const float* pic = nullptr;
  if (seq != s_seq) { s_seq = seq; if (s_skip) s_skip--; else pic = db; }
  sdr::Sonde x;
  const uint32_t n = tuner::s_rx.sonde(x);
  const bool frame = n && n != s_frames;
  s_frames = n;
  const int sel = s_sel;
  s_hunt.tick(now, pic, frame);
  if (frame) {
    float ground = 150;
    _core->course.currentAltitude(ground);
    const int k = heard(x, now, ground);
    if (k >= 0 && k != s_sel && (s_sel < 0 || !heardNow(s_h[s_sel], now))) s_sel = k;
    if (k >= 0 && !strcmp(s_goto, s_h[k].last.fix.serial) && _prefs->locator_has_target && !strncmp(_prefs->locator_label, s_goto, sizeof(_prefs->locator_label) - 1)) {
      Heard& h = s_h[k];   // navigated to: its landing moves with every wind it meets
      const int32_t la = (int32_t)lround((h.land ? h.land_lat : h.last.fix.lat) * 1e6), lo = (int32_t)lround((h.land ? h.land_lon : h.last.fix.lon) * 1e6);
      if (geo::haversineKm(la, lo, h.shown_lat, h.shown_lon) > 0.2f) { h.shown_lat = la; h.shown_lon = lo; _core->locator.setTarget(0, nullptr, la, lo, s_goto); }
    }
  }
  if (was == sdr::SondeHunt::SWEEP && pic) {
    if (s_hunt.phase() == was) s_hunt.picture(s_strip);
    s_strip_on = true;
    if (s_plot && s_next_draw.due(900)) lv_obj_invalidate(s_plot);   // seldom: drawing is heard, as noise
  }
  if (s_hunt.changed()) { retune(); if (s_plot) lv_obj_invalidate(s_plot); }
  if (_asleep) return;
  if (_screen == SCR_SONDE && s_sel != sel) { showSonde(); return; }
  if (_screen == SCR_SONDE && s_titled != s_n && s_sel >= 0) { showSonde(); return; }
  if (frame || s_next_show.due(500)) sondeShow();
}
#endif  // HAS_SDR
