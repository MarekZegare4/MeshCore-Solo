#pragma once
// Receiver > Air traffic: airliners, gliders, paragliders, drones and whoever
// else says where they are (helpers/air/AirTraffic.h: ADS-B on 1090 MHz, ADS-L
// and FANET on 868.2, in turns). By the chip's own modems, not the SDR, but the mesh waits here too.
//
// Drones say it over WiFi and Bluetooth (Remote ID: helpers/air/DroneRx.h), which the ESP32 hears beside
// the rest. A board without the LR2021 has them alone, as an app of its own, and its mesh goes on.
//
// You are in the middle of the radar, north up, with a wedge where you look.
// Beside it whoever is picked: how high over you, how far, which way. Left and
// Right pick, Up and Down show less or more round you, OK opens the map with
// all of them, OK held has the rest. It listens on with the screen off, up to
// the sleep timer.
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp after ScanScreen.h.

#if HAS_AIR
#include <helpers/air/AirTraffic.h>
#if HAS_DRONE_RX
  #ifdef SIM_PLATFORM
    #include <helpers/air/DroneFake.h>
  #else
    #include <helpers/air/DroneRx.h>
  #endif
#endif

namespace airview {

static const int DRONES = air::Turns::SETS;                      // of what is listened to: drones alone, the mesh goes on
static PSRAM_BSS air::Table s_t;
static air::Turns s_turns;
static const uint8_t RANGES[] = { 1, 2, 5, 10, 20, 50, 100, 200 };   // km, or miles
static const int RANGE_N = sizeof(RANGES);
static uint8_t s_set = HAS_SDR ? air::Turns::ALL : DRONES, s_range = 0;            // 0: as far as it takes, else RANGES[s_range - 1]
static uint8_t s_shown = 2;                                      // in RANGES
static bool s_loaded = false, s_begun = false, s_map = false, s_chosen = false;
static int s_sel = -1;                                           // key() of the one picked; -1 nobody
static int s_goto = -1;                                          // navigated to: kept up to date
static int32_t s_goto_lat, s_goto_lon;
static uint32_t s_packets[air::PROTOS];                          // read
#if HAS_DRONE_RX
static air::DroneRx s_drones;
static PSRAM_BSS air::RemoteId s_rid;
static uint32_t s_rid_n = 0;                                     // read
#endif
static PSRAM_BSS int s_told[8];                                  // whose call for help was shown
static uint8_t s_told_n = 0;
static Every s_next_show, s_next_course;
static int s_course = -1;                                        // where you look, drawn
static lv_obj_t *s_box = nullptr, *s_radar = nullptr, *s_name = nullptr, *s_kind = nullptr, *s_big = nullptr, *s_dist = nullptr, *s_climb = nullptr, *s_speed = nullptr, *s_state = nullptr, *s_paused = nullptr;

static int key(const air::Craft& c) { return (int)(c.is.id | (c.is.random ? 1u << 24 : 0)); }
static int find(int k) { return k < 0 ? -1 : s_t.find((uint32_t)k & 0xFFFFFF, k >> 24); }
static air::Craft* picked() { const int i = find(s_sel); return i < 0 ? nullptr : &s_t.at(i); }

#if HAS_SDR
static bool lent() { return hasSdr() && s_set != DRONES; }       // the mesh's radio is
static bool listening() { return !lent() || tuner::on(); }
static bool broken() { return tuner::on() && tuner::s_rx.state() == sdr::FAILED; }
static sdr::Config config() {
  sdr::Config c;
  c.mode = sdr::AIR;
  c.air = s_turns.proto();
  c.hz = c.air == air::ADSB ? 1090000000 : 868200000;
  return c;
}
static void listen() {
  if (!lent()) { s_ui->sdrStop(); return; }
  s_turns.begin((air::Turns::Set)s_set, millis());
  tuner::ask(config());
}
#else
static bool lent() { return false; }
static bool listening() { return true; }
static bool broken() { return false; }
static void listen() {}
#endif
static void load() {
  if (s_loaded) return;
  s_loaded = true;
  if (HAS_SDR) s_set = (uint8_t)LV_CLAMP(0, lvport::nvs::getU8("mc_sdr", "air", 0), HAS_DRONE_RX ? DRONES : DRONES - 1);
  s_range = (uint8_t)LV_CLAMP(0, lvport::nvs::getU8("mc_sdr", "airkm", 0), RANGE_N);
}

static const char* kindName(air::Kind k) {
  static const char* const N[] = { TRN("Aircraft"), TRN("Light aircraft"), TRN("Aircraft"), TRN("Helicopter"), TRN("Glider"), TRN("Balloon"), TRN("Ultralight"), TRN("Hang glider"),
                                   TRN("Paraglider"), TRN("Parachutist"), TRN("Drone"), TRN("Model aircraft"), TRN("Paramotor"), TRN("On the ground"), TRN("Weather station") };
  static_assert(sizeof(N) / sizeof(N[0]) == air::STATION + 1, "a name for each");
  return i18n::tr(N[k]);
}
// What it calls itself, or else its number.
static const char* nameOf(const air::Craft& c, char* b, size_t n) {
  const char* s = c.is.name;
  const size_t len = strlen(s);
  // A drone's is a serial number of 20 letters: the end of it tells it from the others.
  if (c.is.remote && len > 10) snprintf(b, n, "%s%s", strncmp(s, "1581", 4) ? "\xE2\x80\xA6" : "DJI ", s + len - 6);
  else if (s[0]) textfit::copy(b, n, s);
  else snprintf(b, n, "%06lX", (unsigned long)c.is.id);
  return b;
}

// Everyone with a place, the nearest first; without a place of yours, the last heard.
static int sorted(uint8_t* out, const int32_t* me, float* km) {
  int n = 0;
  float d[air::Table::MAX];
  const uint32_t now = millis();
  for (int i = 0; i < s_t.count(); i++) {
    const air::Craft& c = s_t.at(i);
    if (!c.is.placed) continue;
    const float v = me ? geo::haversineKm(me[0], me[1], c.is.lat, c.is.lon) : (now - c.ms) / 1000.0f;
    int k = n++;
    for (; k > 0 && d[k - 1] > v; k--) { d[k] = d[k - 1]; out[k] = out[k - 1]; }
    d[k] = v;
    out[k] = (uint8_t)i;
  }
  if (km) memcpy(km, d, n * sizeof(float));
  return n;
}

// ── The radar ──
static bool s_imp = false, s_placed = false;
static int32_t s_me[2];
static float unitKm() { return s_imp ? 1.609344f : 1; }
// The least that has the picked one in it and those not far beyond.
static uint8_t fitRange() {
  if (s_range) return s_range - 1;
  uint8_t order[air::Table::MAX];
  float km[air::Table::MAX], far = 1.5f;
  const int n = s_placed ? sorted(order, s_me, km) : 0;
  for (int i = 0; i < n; i++) if (km[i] < RANGES[RANGE_N - 1] * unitKm() && (i < 4 || key(s_t.at(order[i])) == s_sel)) far = LV_MAX(far, km[i]);
  int k = 0;
  while (k < RANGE_N - 1 && RANGES[k] * unitKm() < far * 1.04f) k++;
  return (uint8_t)k;
}
static void tri(lv_layer_t* l, float x, float y, float deg, float len, float half, uint32_t col) { shape::arrow(l, x, y, deg, len, len * 0.7f, half, col); }
static uint32_t colorOf(const air::Craft& c, uint32_t now) {
  if (c.is.trouble >= air::MEDICAL) return theme::FAIL;
  if (key(c) == s_sel) return theme::ACCENT;
  return air::Table::old(c, now) ? theme::TEXT_MUTED : theme::TEXT;
}
static void onRadar(lv_event_t* e) {
  lv_area_t a;
  lv_obj_get_coords(lv_event_get_target_obj(e), &a);
  lv_layer_t* l = lv_event_get_layer(e);
  const int size = LV_MIN(lv_area_get_width(&a), lv_area_get_height(&a)), r = size / 2 - 2;
  const int cx = (a.x1 + a.x2) / 2, cy = (a.y1 + a.y2) / 2;
  const uint32_t now = millis();
  auto dot = [&](float x, float y, float d, uint32_t col, int border) {
    lv_draw_rect_dsc_t q;
    lv_draw_rect_dsc_init(&q);
    q.radius = LV_RADIUS_CIRCLE;
    if (border) { q.bg_opa = LV_OPA_TRANSP; q.border_width = border; q.border_color = lv_color_hex(col); } else q.bg_color = lv_color_hex(col);
    const lv_area_t b = { (int32_t)lroundf(x - d), (int32_t)lroundf(y - d), (int32_t)lroundf(x + d), (int32_t)lroundf(y + d) };
    lv_draw_rect(l, &q, &b);
  };
  dot(cx, cy, r, theme::SURFACE_2, 1);
  dot(cx, cy, r / 2, theme::SURFACE_2, 1);
  const int lh = lv_font_get_line_height(THEME_FONT_SMALL);
  chart::text(l, "N", cx - 8, cy - r + 1, cx + 9, LV_TEXT_ALIGN_CENTER, theme::TEXT_MUTED);
  char t[24];
  snprintf(t, sizeof(t), "%d %s", RANGES[s_shown], s_imp ? "mi" : "km");
  chart::text(l, t, cx - 30, cy + r - lh - 1, cx + 31, LV_TEXT_ALIGN_CENTER, theme::TEXT_MUTED);
  if (!s_placed) return;
  int c;
  if (s_course >= 0) { c = s_course; tri(l, cx + 11 * sinf(c * (float)M_PI / 180), cy - 11 * cosf(c * (float)M_PI / 180), c, 5, 4, theme::TEXT_MUTED); }
  dot(cx, cy, 3, theme::TEXT_MUTED, 0);
  const float per = r / (RANGES[s_shown] * unitKm()), wide = cosf(s_me[0] * 1e-6f * (float)M_PI / 180);
  auto at = [&](int32_t lat, int32_t lon, float& x, float& y) {   // false: past the edge, put on it
    float e = (lon - s_me[1]) * 1e-6f;
    if (e > 180) e -= 360; else if (e < -180) e += 360;
    x = e * 111.32f * wide * per;
    y = -(lat - s_me[0]) * 1e-6f * 111.32f * per;
    const float far = hypotf(x, y);
    const bool in = far <= r - 4;
    if (!in) { x *= (r - 4) / far; y *= (r - 4) / far; }
    x += cx;
    y += cy;
    return in;
  };
  if (const air::Craft* f = picked()) {                             // a drone's pilot
    float x, y;
    if (f->is.pilot_lat != air::NOWHERE && at(f->is.pilot_lat, f->is.pilot_lon, x, y)) dot(x, y, 4, theme::ACCENT, 1);
  }
  uint8_t order[air::Table::MAX];
  for (int i = sorted(order, s_me, nullptr) - 1; i >= 0; i--) {     // the nearest over the rest
    const air::Craft& f = s_t.at(order[i]);
    const uint32_t col = colorOf(f, now);
    float x, y, wx, wy;
    const bool in = at(f.is.lat, f.is.lon, x, y);
    if (!in) { if (key(f) == s_sel) dot(x, y, 3, col, 0); else if (f.is.kind != air::STATION) dot(x, y, 1, theme::TEXT_MUTED, 0); continue; }
    for (int k = 0; k < f.ways; k++) if (at(f.was[k][0], f.was[k][1], wx, wy)) dot(wx, wy, k < 3 ? 1 : 0.5f, theme::TEXT_MUTED, 0);
    if (f.is.kind == air::STATION) {                                // with the wind, to where it blows
      dot(x, y, 4, col, 1);
      if (f.is.wind_from >= 0 && f.is.wind >= 0.5f) {
        const float w = (f.is.wind_from + 180) * (float)M_PI / 180;
        tri(l, x + 9 * sinf(w), y - 9 * cosf(w), f.is.wind_from + 180, 4, 3, col);
      }
    } else if (f.is.track >= 0 && !f.is.ground) tri(l, x, y, f.is.track, 8, 5, col);
    else dot(x, y, 4, col, 0);
  }
}

static void onSet(lv_event_t* e) {
  s_set = (uint8_t)LV_CLAMP(0, choiceSelected(lv_event_get_target_obj(e)), DRONES);
  lvport::nvs::putU8("mc_sdr", "air", s_set);
  s_t.clear();               // those of the others would stand there for minutes
  s_chosen = false;
  listen();
  if (s_paused) lv_obj_set_hidden(s_paused, !lent());
  s_next_show.in(0);
}
static void setRange(int k) {   // 0: by itself
  s_range = (uint8_t)LV_CLAMP(0, k, RANGE_N);
  lvport::nvs::putU8("mc_sdr", "airkm", s_range);
  s_shown = fitRange();
  if (s_radar) lv_obj_invalidate(s_radar);
}
static void onRange(lv_event_t* e) { setRange(choiceSelected(lv_event_get_target_obj(e))); }
static void onMapBtn(lv_event_t*) { s_ui->airMap(); }
static void onGo(lv_event_t*) { s_ui->airGo(); }
static void onTouch(lv_event_t* e) {     // the one nearest to the finger
  lv_indev_t* in = lv_indev_active();
  if (!in || !s_placed) return;
  lv_area_t a;
  lv_obj_get_coords(lv_event_get_target_obj(e), &a);
  lv_point_t p;
  lv_indev_get_point(in, &p);
  const int r = LV_MIN(lv_area_get_width(&a), lv_area_get_height(&a)) / 2 - 2;
  const float per = r / (RANGES[s_shown] * unitKm()), wide = cosf(s_me[0] * 1e-6f * (float)M_PI / 180);
  int best = -1;
  float least = 34;
  for (int i = 0; i < s_t.count(); i++) {
    const air::Report& c = s_t.at(i).is;
    if (!c.placed) continue;
    float x = (c.lon - s_me[1]) * 1e-6f * 111.32f * wide * per, y = -(c.lat - s_me[0]) * 1e-6f * 111.32f * per;
    const float far = hypotf(x, y);
    if (far > r - 4) { x *= (r - 4) / far; y *= (r - 4) / far; }   // at the edge, as it's drawn
    const float d = hypotf((a.x1 + a.x2) / 2 + x - p.x, (a.y1 + a.y2) / 2 + y - p.y);
    if (d < least) { least = d; best = key(s_t.at(i)); }
  }
  if (best >= 0) s_ui->airPick(best);
}

}  // namespace airview

static void onOpenAir(lv_event_t*) { s_ui->showAir(); }

void UITask::showAir() {
  using namespace airview;
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  load();
  _screen = SCR_AIR;
  s_map = false;
  s_imp = _prefs && _prefs->units_imperial;
#if HAS_SDR
  tuner::stationsLoad();   // the sleep timer
  if (!lent() || !tuner::on() || tuner::s_cfg.mode != sdr::AIR) {
    if (lent()) s_begun = s_chosen = false;
    listen();
  }
#endif
  s_t.expire(millis());
  s_placed = sondeFrom(s_me[0], s_me[1]);
  s_box = s_radar = s_name = s_kind = s_big = s_dist = s_climb = s_speed = s_state = nullptr;
  s_paused = nullptr;
  lv_obj_t* body = newScreen(hasSdr() ? TR("Air traffic") : TR("Drones"), true);
  lv_obj_set_scrollable(body, false);
  lv_obj_set_style_pad_row(body, 2, 0);
  lv_obj_set_style_pad_ver(body, 3, 0);
  headerButton(_header, i18n::Join(UI_SYMBOL_MAP " ", TR("Show on the map")), airview::onMapBtn, 0, NULL);
  headerButton(_header, i18n::Join(UI_SYMBOL_COMPASS " ", TR("Navigate")), airview::onGo, 0, NULL);
  static char ranges[64];
  textfit::copy(ranges, sizeof(ranges), TR("Auto"));
  int k = (int)strlen(ranges);
  for (const uint8_t r : RANGES) k += snprintf(ranges + k, sizeof(ranges) - k, "\n%d %s", r, s_imp ? "mi" : "km");
  sdrOption(body, ranges, s_range, TR("Range"), onRange);
#if HAS_SDR
  if (hasSdr()) {
    static char sets[80];
    textfit::fmt(sets, sizeof(sets), "%s\nADS-L\nFANET\nADS-B%s%s", TR("All"), HAS_DRONE_RX ? "\n" : "", HAS_DRONE_RX ? TR("Drones") : "");
    sdrOption(body, sets, s_set, TR("Listen to"), onSet);
    sdrSleepOption(body);
  }
#endif

  const bool wide = lv_display_get_horizontal_resolution(NULL) > lv_display_get_vertical_resolution(NULL);
  lv_obj_t* main = flexBox(body, wide ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN);
  lv_obj_set_width(main, LV_PCT(100));
  lv_obj_set_flex_grow(main, 1);
  lv_obj_set_style_pad_gap(main, wide ? 10 : 6, 0);
  lv_obj_set_flex_align(main, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  s_radar = lv_obj_create(main);
  lv_obj_remove_style_all(s_radar);
  lv_obj_set_clickable(s_radar, !keysUi());
  if (!keysUi()) lv_obj_add_event_cb(s_radar, onTouch, LV_EVENT_CLICKED, NULL);
  if (wide) lv_obj_set_size(s_radar, LV_PCT(56), LV_PCT(100)); else { lv_obj_set_width(s_radar, LV_PCT(100)); lv_obj_set_flex_grow(s_radar, 1); }
  lv_obj_add_event_cb(s_radar, onRadar, LV_EVENT_DRAW_MAIN, NULL);
  lv_obj_t* side = flexBox(main, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(side, 1, 0);
  if (wide) lv_obj_set_flex_grow(side, 1); else lv_obj_set_width(side, LV_PCT(100));
  auto line = [&](const lv_font_t* f, uint32_t col) {
    lv_obj_t* o = label(side, "", f, col);
    lv_obj_set_width(o, LV_PCT(100));
    lv_obj_set_height(o, lv_font_get_line_height(f));
    lv_label_set_long_mode(o, LV_LABEL_LONG_MODE_DOTS);
    return o;
  };
  s_name = line(THEME_FONT_TITLE, theme::ACCENT);
  s_kind = line(THEME_FONT_SMALL, theme::TEXT_MUTED);
  s_big = line(THEME_FONT_LARGE, theme::TEXT);
  lv_obj_set_style_margin_top(s_big, 6, 0);
  s_dist = line(THEME_FONT_BODY, theme::TEXT);
  s_climb = line(THEME_FONT_BODY, theme::TEXT);
  s_speed = line(THEME_FONT_SMALL, theme::TEXT_MUTED);
  lv_obj_set_height(s_speed, 2 * lv_font_get_line_height(THEME_FONT_SMALL));
  lv_label_set_long_mode(s_speed, LV_LABEL_LONG_MODE_WRAP);
  lv_obj_t* low = flexBox(body, LV_FLEX_FLOW_ROW);
  lv_obj_set_width(low, LV_PCT(100));
  lv_obj_set_flex_align(low, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  s_state = label(low, "", THEME_FONT_SMALL, theme::TEXT_MUTED);
#if HAS_SDR
  if (hasSdr()) { s_paused = sdrPaused(low); lv_obj_set_hidden(s_paused, !lent()); }
#endif
  s_box = body;
  lv_obj_add_event_cb(body, [](lv_event_t* e) {
    if (lv_event_get_target_obj(e) != s_box) return;   // the one before it, deleted once this is up
    s_box = s_radar = s_name = s_kind = s_big = s_dist = s_climb = s_speed = s_state = nullptr;
  }, LV_EVENT_DELETE, NULL);
  airShow();
}

void UITask::airShow() {
  using namespace airview;
  if (_screen != SCR_AIR || !s_name) return;
  const uint32_t now = millis();
  const bool was = s_placed;
  s_placed = sondeFrom(s_me[0], s_me[1]);
  if (was != s_placed) lv_obj_invalidate(s_radar);
  uint8_t order[air::Table::MAX];
  const int n = sorted(order, s_placed ? s_me : nullptr, nullptr);
  if (!picked()) s_chosen = false;
  if (!s_chosen) {   // nobody's choice: the nearest in the air, or else the nearest
    s_sel = n ? key(s_t.at(order[0])) : -1;
    for (int i = 0; i < n; i++) if (!s_t.at(order[i]).is.ground && !air::Table::old(s_t.at(order[i]), now)) { s_sel = key(s_t.at(order[i])); break; }
  }
  const uint8_t shown = fitRange();
  if (shown != s_shown) { s_shown = shown; lv_obj_invalidate(s_radar); }
  int flying = 0;
  for (int i = 0; i < n; i++) if (!s_t.at(order[i]).is.ground) flying++;
  if (broken()) setText(s_state, TR("The receiver doesn't answer"));
  else if (n) setTextFmt(s_state, TR("%d in the air"), flying);
  else setText(s_state, listening() ? TR("Listening") : "");

  char t[64], a[24];
  const air::Craft* c = picked();
  if (!c) {
    setText(s_name, "");
    setText(s_kind, "");
    setText(s_big, "");
    setText(s_dist, listening() ? TR("Nobody so far") : "");
    setText(s_climb, "");
    setText(s_speed, s_placed ? "" : TR("No GPS position"));
    return;
  }
  const air::Report& r = c->is;
  const bool station = r.kind == air::STATION;
  setText(s_name, nameOf(*c, a, sizeof(a)));
  setTextColor(s_name, r.trouble >= air::MEDICAL ? theme::FAIL : theme::ACCENT);
  setText(s_kind, r.trouble == air::DISTRESS ? TR("Calls for help") : r.trouble == air::MEDICAL ? TR("Needs a doctor") : r.trouble == air::TECHNICAL ? TR("Needs a hand") : kindName(r.kind));
  setTextColor(s_kind, r.trouble ? theme::FAIL : theme::TEXT_MUTED);
  const float kmh = s_imp ? 2.236936f : 3.6f;
  const char* per = s_imp ? "mph" : "km/h";
  float mine;
  if (station) {
    if (isnan(r.wind)) setText(s_big, ""); else setTextFmt(s_big, "%.0f %s", r.wind * kmh, per);
  } else if (r.alt == air::NO_ALT) setText(s_big, "");
  else if (_core->course.currentAltitude(mine)) {
    const int d = (int)lroundf((r.alt - mine) * (s_imp ? 3.28084f : 1));
    setTextFmt(s_big, "%s%d %s", d < 0 ? "\xE2\x88\x92" : "+", abs(d), s_imp ? "ft" : "m");
  } else { geo::fmtHeight(a, sizeof(a), r.alt, s_imp); setText(s_big, a); }
  if (s_placed) {
    const int deg = geo::bearingDeg(s_me[0], s_me[1], r.lat, r.lon);
    geo::fmtDist(a, sizeof(a), geo::haversineKm(s_me[0], s_me[1], r.lat, r.lon), s_imp, true);
    setTextFmt(s_dist, "%s  %s", a, geo::bearingCardinal(deg));
  } else setText(s_dist, "");
  if (station) {
    t[0] = '\0';
    if (!isnan(r.gust)) textfit::fmt(t, sizeof(t), TR("Gusts %d"), (int)lroundf(r.gust * kmh));
    setText(s_climb, t);
    t[0] = '\0';
    int k = 0;
    if (r.wind_from >= 0) k = textfit::fmt(t, sizeof(t), TR("From %s"), geo::bearingCardinal(r.wind_from));
    if (!isnan(r.celsius)) snprintf(t + k, sizeof(t) - k, "%s%.1f \xC2\xB0%s", k ? "\n" : "", s_imp ? r.celsius * 1.8f + 32 : r.celsius, s_imp ? "F" : "C");
    setText(s_speed, t);
    return;
  }
  if (isnan(r.climb) || r.ground) setText(s_climb, "");
  else if (fabsf(r.climb) < 0.15f) setText(s_climb, s_imp ? "0 ft/min" : "0 m/s");
  else if (s_imp) setTextFmt(s_climb, "%s %d ft/min", r.climb < 0 ? LV_SYMBOL_DOWN : LV_SYMBOL_UP, abs((int)lroundf(r.climb * 196.85f)));
  else setTextFmt(s_climb, "%s %.1f m/s", r.climb < 0 ? LV_SYMBOL_DOWN : LV_SYMBOL_UP, fabsf(r.climb));
  int k = 0;
  t[0] = '\0';
  if (!isnan(r.speed) && !r.ground) k = snprintf(t, sizeof(t), "%.0f %s\n", r.speed * kmh, per);
  const uint32_t quiet = (now - c->ms) / 1000;
  if (quiet >= 15) textfit::fmt(t + k, sizeof(t) - k, TR("%d s ago"), (int)quiet);
  else if (r.pilot_lat != air::NOWHERE && s_placed) {
    geo::fmtDist(a, sizeof(a), geo::haversineKm(s_me[0], s_me[1], r.pilot_lat, r.pilot_lon), s_imp, true);
    textfit::fmt(t + k, sizeof(t) - k, "%s %s %s", r.takeoff ? TR("Take-off") : TR("Pilot"), a, geo::bearingCardinal(geo::bearingDeg(s_me[0], s_me[1], r.pilot_lat, r.pilot_lon)));
  } else if (!isnan(c->rssi)) snprintf(t + k, sizeof(t) - k, "%d dBm", (int)lroundf(c->rssi));
  setText(s_speed, s_placed ? t : TR("No GPS position"));
}

void UITask::airKey(uint8_t key) {   // an arrow
  using namespace airview;
  if (key & (PAD_UP | PAD_DOWN)) { setRange(LV_CLAMP(1, s_shown + 1 + (key & PAD_DOWN ? 1 : -1), RANGE_N)); return; }
  uint8_t order[air::Table::MAX];
  const int n = sorted(order, s_placed ? s_me : nullptr, nullptr);
  if (!n) return;
  int at = 0;
  for (int i = 0; i < n; i++) if (airview::key(s_t.at(order[i])) == s_sel) at = i;
  airPick(airview::key(s_t.at(order[(at + (key & PAD_RIGHT ? 1 : n - 1)) % n])));
}

void UITask::airPick(int key) {
  using namespace airview;
  s_sel = key;
  s_chosen = true;
  if (s_radar) lv_obj_invalidate(s_radar);
  airShow();
}

void UITask::airMap() {
  using namespace airview;
  const air::Craft* c = picked();
  if (!c || !c->is.placed) { showToast(TR("Nothing to show yet")); return; }
  s_map = true;
  openMap(true);
  int32_t la0 = c->is.lat, la1 = la0, lo0 = c->is.lon, lo1 = lo0, la, lo;
  if (sondeFrom(la, lo)) { la0 = LV_MIN(la0, la); la1 = LV_MAX(la1, la); lo0 = LV_MIN(lo0, lo); lo1 = LV_MAX(lo1, lo); }
  if (la1 - la0 < 4000) { la0 -= 2000; la1 += 2000; }
  mapFit(la0, la1, lo0, lo1);
}
bool UITask::airOnMap() const { return airview::s_map; }

void UITask::airGo() {
  using namespace airview;
  const air::Craft* c = picked();
  if (!c || !c->is.placed) { showToast(TR("Nothing to show yet")); return; }
  char a[24];
  s_goto = s_sel;
  s_goto_lat = c->is.lat;
  s_goto_lon = c->is.lon;
  navSetTarget(0, nullptr, s_goto_lat, s_goto_lon, nameOf(*c, a, sizeof(a)));
  if (_screen != SCR_MAP) airMap();
}

// ── On the map (NavMap.h) ───────────────────────────────────────────────────
void UITask::airMarks() {
  using namespace airview;
  const uint32_t now = millis();
  for (int i = 0; i < s_t.count(); i++) {
    const air::Craft& c = s_t.at(i);
    if (!c.is.placed || now - c.ms > (c.is.kind == air::STATION ? air::Table::STATION_GONE_MS : air::Table::GONE_MS)) continue;
    char t[48], a[24], b[16];
    nameOf(c, a, sizeof(a));
    if (c.is.kind == air::STATION && !isnan(c.is.wind)) snprintf(b, sizeof(b), s_imp ? "%.0f mph" : "%.0f km/h", c.is.wind * (s_imp ? 2.236936f : 3.6f));
    else if (c.is.alt != air::NO_ALT) geo::fmtHeight(b, sizeof(b), c.is.alt, s_imp);
    else b[0] = '\0';
    textfit::fmt(t, sizeof(t), "%s%s%s", a, b[0] ? "  " : "", b);
    addMapMark(mapview::MK_AIR, key(c), c.is.lat, c.is.lon, c.is.trouble >= air::MEDICAL ? theme::FAIL : key(c) == s_sel ? theme::ACCENT : mapstyle::ROUTE, t, c.is.trouble == air::DISTRESS);
    if (c.is.pilot_lat != air::NOWHERE) {
      textfit::fmt(t, sizeof(t), "%s  %s", c.is.takeoff ? TR("Take-off") : TR("Pilot"), a);
      addMapMark(mapview::MK_AIR, key(c), c.is.pilot_lat, c.is.pilot_lon, theme::TEXT_MUTED, t, false);
    }
  }
}
void UITask::airMark(int k) {   // picked there
  using namespace airview;
  if (find(k) < 0) return;
  s_sel = k;
  s_chosen = true;
  airGo();
}

// ── Every pass of the loop, while it listens ────────────────────────────────
// Drones by the ESP32's own radio, beside the others: with the screen on, it
// takes as much as all the rest together. WiFi goes over the channels, or
// stays with the network when the map's tiles need one.
static void dronesHear(bool on, uint32_t now) {
#if HAS_DRONE_RX
  const int wifi = lvport::netHear(on);
  airview::s_drones.tick(now, on, wifi == 2 ? air::DroneRx::HOP : wifi ? air::DroneRx::STAY : air::DroneRx::NO_WIFI);
#endif
}
static bool airNext(air::Report& r, float& rssi, uint32_t now) {
  using namespace airview;
#if HAS_SDR
  if (tuner::on() && tuner::s_rx.aircraft(r, rssi)) { s_packets[s_turns.proto()]++; return true; }
#endif
#if HAS_DRONE_RX
  uint8_t mac[6];
  static uint8_t data[air::RemoteId::PACK];
  int n;
  while (s_drones.take(mac, data, n, rssi)) if (s_rid.read(mac, data, n, now, r)) { s_rid_n++; return true; }
#endif
  return false;
}
void UITask::airLoop() {
  using namespace airview;
  if (_screen != SCR_MAP && _screen != SCR_AIR) s_map = false;
  const bool here = _screen == SCR_AIR || s_map;
  static bool was = false;
  if (here || was) dronesHear(here && !_asleep && listening(), millis());
  was = here;
  if (here && listening()) airTick();
}

void UITask::airTick() {
  using namespace airview;
  const uint32_t now = millis();
#if HAS_SDR
  if (!s_begun) { s_begun = true; if (lent()) s_turns.begin((air::Turns::Set)s_set, now); }
#endif
  bool news = false;
  air::Report r;
  float rssi = NAN;
  int32_t me[2];
  const bool here = sondeFrom(me[0], me[1]);
  while (airNext(r, rssi, now)) {
    const int who = s_t.add(r, now, rssi, geoidM(), here ? me : nullptr);
    if (who < 0) continue;
    air::Craft& c = s_t.at(who);
    news = true;
    const int k = key(c);
    if (c.is.trouble == air::DISTRESS && c.is.placed) {   // once each
      bool told = false;
      for (int i = 0; i < 8 && i < s_told_n; i++) told |= s_told[i] == k;
      if (!told) {
        if (s_told_n < 8) s_told[s_told_n++] = k; else { memmove(s_told, s_told + 1, 7 * sizeof(int)); s_told[7] = k; }
        char a[24], t[80];
        textfit::fmt(t, sizeof(t), TR("%s calls for help"), nameOf(c, a, sizeof(a)));
        showToast(t, 6000);
        notify(UIEventType::contactMessage);
        s_sel = k;
        s_chosen = true;
        s_range = 0;         // in sight, till the next key
      }
    }
    if (k == s_goto && _prefs->locator_has_target && geo::haversineKm(c.is.lat, c.is.lon, s_goto_lat, s_goto_lon) > 0.05f) {
      char a[24];
      nameOf(c, a, sizeof(a));
      if (strncmp(_prefs->locator_label, a, sizeof(_prefs->locator_label) - 1)) s_goto = -1;   // somewhere else since
      else { s_goto_lat = c.is.lat; s_goto_lon = c.is.lon; _core->locator.setTarget(0, nullptr, s_goto_lat, s_goto_lon, a); }
    }
  }
#if HAS_SDR
  if (lent() && s_turns.tick(now)) { tuner::s_cfg = config(); tuner::s_rx.set(tuner::s_cfg); }
#endif
  if (_screen != SCR_AIR || _asleep) return;
  if (s_radar && s_next_course.due(150)) {   // where you look: the middle alone
    int c = -1;
    if (!_core->course.currentCourse(c)) c = -1;
    if (c < 0 ? s_course >= 0 : s_course < 0 || abs((c - s_course + 540) % 360 - 180) >= 3) {
      s_course = c;
      lv_area_t a;
      lv_obj_get_coords(s_radar, &a);
      const int cx = (a.x1 + a.x2) / 2, cy = (a.y1 + a.y2) / 2;
      const lv_area_t mid = { cx - 19, cy - 19, cx + 19, cy + 19 };
      lv_obj_invalidate_area(s_radar, &mid);
    }
  }
  const bool due = s_next_show.due(500);
  if (!news && !due) return;
  if (s_t.expire(now)) news = true;
  static uint32_t drawn = 0;
  if (s_radar && (news ? now - drawn > 400 : now - drawn > 5000)) { drawn = now; lv_obj_invalidate(s_radar); }
  airShow();
}
#endif  // HAS_AIR
