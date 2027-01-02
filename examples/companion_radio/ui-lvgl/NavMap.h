#pragma once
#include "../TextFit.h"
// Navigation map (Home > Map): one of the map screen's two modes. It shows only
// what you navigate by: saved waypoints, people sharing their position live,
// the recorded trail, and the Locator's active target with a line to it and a
// bar with distance, bearing, course and ETA. The Nodes map (Nearby > map
// button) is the one with every contact.
//
// Everything shown lives in the UI Core (waypoints, locator target, live
// shares, trail), so ui-new's Trail / Waypoints / Locator screens and this map
// work on the same data. Here: the pin (Places) opens the waypoint list (add at
// the GPS position or by coordinates; tap one for its menu: navigate, rename,
// share, delete), a long-press on the map offers that spot as a waypoint or a
// target, the bar opens the target list.
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp after MapScreen.h.

namespace navmap {

enum : uint8_t { WP_NAV, WP_RENAME, WP_SHARE, WP_DELETE };

// Trail: normalised Web-Mercator coords (0..1) cached as points are added, so
// a redraw only scales and offsets them. Drawn by one object as a single
// polyline with breaks (LV_DRAW_LINE_POINT_NONE) where a pause starts a new
// segment and where a stretch lies outside the view: an lv_line per stretch
// would make LVGL queue one draw task per point, the queue walked to its end
// for each -- tens of thousands of points made every frame crawl.
static const int TRAIL_SEGS = 256;   // pauses / saves split the trail; beyond this, segments join
// Stored as float offsets from the first point (s_ox/s_oy): a float holds a
// small offset exactly enough, but not a whole 0..1 coordinate at street zoom
// (2^18 * 256 px across -- a float is off by pixels there).
static float* s_nx = nullptr;   // TrailStore::CAPACITY each, in PSRAM (first trail drawn)
static float* s_ny = nullptr;
static double s_ox = 0, s_oy = 0;
// Bounding box of each CHUNK points (and the next chunk's first, so the line
// joining them is inside too): a chunk off the view is skipped whole.
static const int CHUNK = 64;
static const int CHUNKS = (TrailStore::CAPACITY + CHUNK - 1) / CHUNK;
static float* s_cb = nullptr;   // min x, min y, max x, max y per chunk
// Screen points of the visible stretches, with breaks.
static const int PTS_MAX = TrailStore::CAPACITY + 2 * CHUNKS + TRAIL_SEGS + 4;
static lv_point_precise_t* s_pts = nullptr;
static int s_pts_n = 0;
static int32_t s_pts_x0 = 0, s_pts_y0 = 0;   // the trail object's screen origin s_pts was made for
static PSRAM_BSS int s_seg_first[TRAIL_SEGS], s_segs = 0;
// What navTrailSync() has converted so far (s_sync_gen reset: all of it again).
static uint32_t s_sync_gen = 0xFFFFFFFF, s_sync_seq = 0, s_sync_full_at = 0;
static int s_sync_n = 0;
static lv_obj_t* s_trail = nullptr;
static lv_obj_t* s_target_line = nullptr;
static lv_point_precise_t s_target_pts[2];   // relative to the line's object
static uint32_t s_target_col = 0;   // the route's next bend: the route's colour; else the accent
static lv_obj_t* s_target_ring = nullptr;
static lv_obj_t* s_target_dot = nullptr;
static const int RING_D = 30;   // clear of a 12 px marker dot inside it
static navview::EtaTracker s_eta;
static GpsAverager s_avg;   // "mark here" with Settings > Map > Waypoint averaging

// Web-Mercator 0..1. double: at z18 one pixel is 1/67M of the world.
static double normX(int32_t lon_e6) { return (lon_e6 / 1e6 + 180.0) / 360.0; }
static double normY(int32_t lat_e6) {
  double r = lat_e6 / 1e6 * M_PI / 180.0;
  return (1.0 - asinh(tan(r)) / M_PI) / 2.0;
}

// A polyline's screen points for the view (the followed route's, the
// preview's): normalised Web-Mercator offsets from (ox, oy) scaled into the
// layer `a`. A segment whose box misses the view breaks the line (one
// crossing it, both ends outside, stays: a long straight stretch zoomed in),
// and within a stretch points closer than 2 px to the last are left out but
// for its end. Returns how many it wrote (at most `cap`).
static int layoutLine(const float* nx, const float* ny, int n, double ox, double oy, const lv_area_t& a, double scale,
                      lv_point_precise_t* pts, int cap) {
  int pn = 0;
  const float fs = (float)scale;
  double sx = ox * scale - mapview::s_left, sy = oy * scale - mapview::s_top;
  mapview::turn::to(sx, sy);
  const float fx = (float)sx + a.x1, fy = (float)sy + a.y1;
  const float fc = fs * mapview::turn::s_c, fn = fs * mapview::turn::s_s;   // heading up: turned (MapTurn.h)
  const float M = 8, L = a.x1 - M, R = a.x2 + M, T = a.y1 - M, B = a.y2 + M;
  bool open = false, held = false;
  float px = 0, py = 0, lx = 0, ly = 0, hx = 0, hy = 0;
  auto push = [&](float x, float y) {
    if (pn >= cap) return;
    pts[pn].x = (lv_value_precise_t)lroundf(x);
    pts[pn].y = (lv_value_precise_t)lroundf(y);
    pn++;
    lx = x; ly = y;
  };
  auto brk = [&]() {
    if (held) push(hx, hy);
    if (open && pn < cap) { pts[pn].x = LV_DRAW_LINE_POINT_NONE; pts[pn].y = LV_DRAW_LINE_POINT_NONE; pn++; }
    open = held = false;
  };
  for (int i = 0; i < n; i++) {
    const float x = nx[i] * fc + ny[i] * fn + fx, y = ny[i] * fc - nx[i] * fn + fy;
    if (i > 0) {
      const bool vis = fminf(px, x) <= R && fmaxf(px, x) >= L && fminf(py, y) <= B && fmaxf(py, y) >= T;
      if (!vis) {
        if (open) brk();
      } else {
        if (!open) { push(px, py); open = true; }
        if (fabsf(x - lx) < 2 && fabsf(y - ly) < 2) { hx = x; hy = y; held = true; }
        else { push(x, y); held = false; }
      }
    }
    px = x; py = y;
  }
  if (held) push(hx, hy);
  return pn;
}

// The preview: a saved trail or a planned route looked at from its card
// (the Gallery, Map tools > Load / Routes) -- drawn dashed over the map and
// framed above the card until the card closes; then the map goes back where
// it was (as a map area's preview). Load / Follow draw the real one.
static lv_obj_t* s_card = nullptr;     // what a preview shows, with keys (mapPreviewCard())
static int s_card_h = 0;               // of the map's bottom, under its card
static bool s_from_gallery = false;    // opened there: Back leads back

namespace pv {
static const int MAX = ROUTE_MAX_POINTS;   // a route whole; a longer trail every k-th point
static float* s_x = nullptr;
static float* s_y = nullptr;
static double s_ox = 0, s_oy = 0;
static int s_n = 0;
static double s_x0 = 1, s_x1 = 0, s_y0 = 1, s_y1 = 0;   // its box, normalised
static uint32_t s_col = 0;
static lv_point_precise_t* s_pts = nullptr;
static int s_pts_n = 0;
static int32_t s_px0 = 0, s_py0 = 0;
static lv_obj_t* s_line = nullptr;
static bool s_on = false;              // framed: the view below kept to go back to
static double s_prev_cx = 0, s_prev_cy = 0;
static int s_prev_z = 0;
static bool s_prev_follow = false;

static bool begin(uint32_t col) {
  if (!s_x) {
    s_x = psramBuf<float>(MAX);
    s_y = psramBuf<float>(MAX);
    s_pts = psramBuf<lv_point_precise_t>(MAX + 8);
  }
  s_n = s_pts_n = 0;
  s_col = col;
  s_x0 = s_y0 = 1; s_x1 = s_y1 = 0;
  return s_x && s_y && s_pts;
}
static void add(int32_t lat, int32_t lon) {
  if (!s_x || s_n >= MAX) return;
  const double x = normX(lon), y = normY(lat);
  if (!s_n) { s_ox = x; s_oy = y; }
  s_x[s_n] = (float)(x - s_ox);
  s_y[s_n] = (float)(y - s_oy);
  s_n++;
  if (x < s_x0) s_x0 = x;
  if (x > s_x1) s_x1 = x;
  if (y < s_y0) s_y0 = y;
  if (y > s_y1) s_y1 = y;
}
static void layout(double scale) {
  s_pts_n = 0;
  if (!s_line) return;
  lv_obj_invalidate(s_line);
  if (!s_pts || s_n < 2) return;
  lv_area_t a;
  lv_obj_get_coords(s_line, &a);
  s_px0 = a.x1; s_py0 = a.y1;
  s_pts_n = layoutLine(s_x, s_y, s_n, s_ox, s_oy, a, scale, s_pts, MAX + 6);
}
static void onDraw(lv_event_t* e) {
  if (s_pts_n < 2) return;
  mapstyle::followObj(lv_event_get_current_target_obj(e), s_pts, s_pts_n, s_px0, s_py0);
  mapstyle::dashedPolyline(lv_event_get_layer(e), s_pts, s_pts_n, s_col, mapstyle::ROUTE_W, mapstyle::LIGHT_CASE);
}
}  // namespace pv


// The trail object's draw: s_pts in one draw task (the software renderer
// walks it a segment at a time, clipped to the band being drawn).
static void onTrailDraw(lv_event_t* e) {
  if (s_pts_n < 2) return;
  mapstyle::followObj(lv_event_get_current_target_obj(e), s_pts, s_pts_n, s_pts_x0, s_pts_y0);
  mapstyle::polyline(lv_event_get_layer(e), s_pts, s_pts_n, mapstyle::TRAIL, mapstyle::TRAIL_W, mapstyle::LIGHT_CASE);
}

// The line from you to the target: dashed, over a white casing.
static void onTargetLineDraw(lv_event_t* e) {
  lv_obj_t* obj = lv_event_get_current_target_obj(e);
  lv_area_t a;
  lv_obj_get_coords(obj, &a);
  lv_point_precise_t p[2];
  for (int i = 0; i < 2; i++) { p[i].x = s_target_pts[i].x + a.x1; p[i].y = s_target_pts[i].y + a.y1; }
  mapstyle::dashedPolyline(lv_event_get_layer(e), p, 2, s_target_col, 3, mapstyle::LIGHT_CASE);
}


// The turn dial in the target bar: an arrow at the target, the dial's top
// being the way you're heading -- turn until the arrow is straight up. With no
// course (standing still) the top is north instead and the arrow greys out.
// The arrow eases round the short way on each update.
static lv_obj_t* s_dial = nullptr;
static int32_t s_dial_ang = 0;          // shown: degrees clockwise from the dial's top
static bool    s_dial_course = false;   // a course is known: the top is ahead, else north
static bool    s_dial_ahead = false;    // within geo::AHEAD_DEG of straight on
static const int DIAL = 38;
static const uint32_t DIAL_MS = 300;

static void setDialAng(void* o, int32_t v) {
  s_dial_ang = ((v % 360) + 360) % 360;
  lv_obj_invalidate((lv_obj_t*)o);
}

static void onDialDraw(lv_event_t* e) {
  lv_obj_t* o = (lv_obj_t*)lv_event_get_target(e);
  lv_layer_t* layer = lv_event_get_layer(e);
  lv_area_t a;
  lv_obj_get_coords(o, &a);
  // The area's x2 / y2 are inclusive: the middle of the pixels is one more, over two.
  const float cx = (a.x1 + a.x2 + 1) / 2.0f, cy = (a.y1 + a.y2 + 1) / 2.0f, r = DIAL / 2.0f;
  // The top mark: where you're heading; north's red tick when there's no course.
  lv_draw_line_dsc_t ld;
  lv_draw_line_dsc_init(&ld);
  ld.width = 2;
  ld.color = lv_color_hex(s_dial_course ? theme::TEXT_MUTED : theme::FAIL);
  ld.p1.x = cx; ld.p1.y = cy - r + 3;
  ld.p2.x = cx; ld.p2.y = cy - r + 8;
  lv_draw_line(layer, &ld);

  const float ang = s_dial_ang * (float)M_PI / 180.0f;
  auto pt = [&](float off, float len) -> shape::P {   // len along the arrow, off turned from it
    return { cx - 0.5f + len * sinf(ang + off), cy - 0.5f - len * cosf(ang + off) };
  };
  // A navigator's arrowhead: 19 long, +10 at the tip (a gap under the top mark) to -9 at the wings
  // (they trail 11.3 at ~143 degrees): centred on the dial whichever way it turns.
  const shape::P head[4] = { pt(0, r - 9), pt(2.5f, r - 7.7f), pt((float)M_PI, 4), pt(-2.5f, r - 7.7f) };
  shape::fill(layer, head, 4, !s_dial_course ? theme::TEXT_MUTED : s_dial_ahead ? theme::OK : theme::ACCENT);
}

// `deg`: where the target lies, from the top (the course already taken off).
static void setDial(int deg, bool course) {
  if (!s_dial) return;
  deg = ((deg % 360) + 360) % 360;
  const bool snap = course != s_dial_course || lv_obj_is_hidden(s_dial);
  s_dial_course = course;
  s_dial_ahead = course && geo::isAhead(geo::turnDeg(deg, 0));
  lv_obj_set_hidden(s_dial, false);
  lv_obj_set_style_border_color(s_dial, lv_color_hex(s_dial_ahead ? theme::OK : theme::SURFACE_2), 0);
  lv_anim_delete(s_dial, setDialAng);
  if (snap) { setDialAng(s_dial, deg); return; }
  int d = deg - (int)s_dial_ang;
  d = ((d + 540) % 360) - 180;   // the short way round
  if (d == 0) return;
  anim::run(s_dial, setDialAng, s_dial_ang, s_dial_ang + d, DIAL_MS);
}

}  // namespace navmap

static void onNavList(lv_event_t* e)    { (void)e; s_ui->navTargetsPopup(); }
static void onNavMark(lv_event_t* e)    { (void)e; s_ui->navWaypointsPopup(); }
static void onNavAvgCancel(lv_event_t* e) { (void)e; s_ui->navAveragingCancel(); }
static void onNavClear(lv_event_t* e)   { (void)e; s_ui->navPick(navmap::code(navmap::T_CLEAR, 0)); }
static void onNavPick(lv_event_t* e)    { s_ui->navPick((int)(uintptr_t)lv_event_get_user_data(e)); }
static void onNavWpMenu(lv_event_t* e)  { s_ui->navWaypointMenu((int)(uintptr_t)lv_event_get_user_data(e)); }
static void onNavWpAction(lv_event_t* e){ s_ui->navWaypointAction((uint8_t)(uintptr_t)lv_event_get_user_data(e)); }
static void onNavPopupClose(lv_event_t* e) { (void)e; s_ui->navClosePopup(); }
static void onNavRenameKb(lv_event_t* e) { s_ui->navRenameDone(lv_event_get_code(e) == LV_EVENT_READY); }

// ── Layers and controls (built by buildMap in nav mode) ───────────────────────

void UITask::buildNavLayers() {
  buildRouteLayer();   // the planned route, under the trail walked
  lv_obj_t* tr = lv_obj_create(_map_marks);
  lv_obj_remove_style_all(tr);
  lv_obj_set_size(tr, LV_PCT(100), LV_PCT(100));   // clip to the view, whatever the points
  lv_obj_set_clickable(tr, false);
  lv_obj_add_event_cb(tr, navmap::onTrailDraw, LV_EVENT_DRAW_MAIN, nullptr);
  navmap::s_trail = tr;
  navmap::s_pts_n = 0;
  lv_obj_t* pl = lv_obj_create(_map_marks);   // a trail or route looked at from its card: over both
  lv_obj_remove_style_all(pl);
  lv_obj_set_size(pl, LV_PCT(100), LV_PCT(100));
  lv_obj_set_clickable(pl, false);
  lv_obj_add_event_cb(pl, navmap::pv::onDraw, LV_EVENT_DRAW_MAIN, nullptr);
  navmap::pv::s_line = pl;
  navmap::pv::s_pts_n = 0;
#if HAS_SDR
  sondeLayer(_map_marks);
#endif
  navmap::s_target_line = lv_obj_create(_map_marks);
  lv_obj_remove_style_all(navmap::s_target_line);
  lv_obj_set_size(navmap::s_target_line, LV_PCT(100), LV_PCT(100));
  lv_obj_set_clickable(navmap::s_target_line, false);
  lv_obj_add_event_cb(navmap::s_target_line, navmap::onTargetLineDraw, LV_EVENT_DRAW_MAIN, nullptr);
  navmap::s_target_col = theme::ACCENT;
  lv_obj_set_hidden(navmap::s_target_line, true);

  navmap::s_target_ring = lv_obj_create(_map_marks);
  lv_obj_remove_style_all(navmap::s_target_ring);
  mapstyle::styleRing(navmap::s_target_ring, navmap::RING_D, theme::ACCENT, 3);
  lv_obj_set_clickable(navmap::s_target_ring, false);
  lv_obj_set_hidden(navmap::s_target_ring, true);
  // Centre dot, for a target no marker stands on (a map point, a message
  // position, a person whose live share went stale: last known place).
  navmap::s_target_dot = lv_obj_create(navmap::s_target_ring);
  lv_obj_remove_style_all(navmap::s_target_dot);
  mapstyle::styleDot(navmap::s_target_dot, 10, theme::ACCENT, 2);
  lv_obj_set_clickable(navmap::s_target_dot, false);
  lv_obj_center(navmap::s_target_dot);
  navmap::s_segs = 0;
  navmap::s_sync_gen = 0xFFFFFFFF;   // a new map: the whole trail converted again
}

void UITask::buildNavControls(lv_obj_t* body) {
  // The target list opens from the bar; the left column: back, mark the spot, tools.
#if FEAT_KID_MODE
  if (!keysUi() && !kidModeActive()) lv_obj_align(mapButton(body, UI_SYMBOL_FLAG, onNavMark), LV_ALIGN_TOP_LEFT, 6, 52);
#else
  if (!keysUi()) lv_obj_align(mapButton(body, UI_SYMBOL_FLAG, onNavMark), LV_ALIGN_TOP_LEFT, 6, 52);
#endif

  _nav_bar = lv_button_create(body);   // tap: the target list
  lv_obj_set_size(_nav_bar, LV_PCT(100), navmap::BAR_H);
  lv_obj_align(_nav_bar, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_set_style_radius(_nav_bar, 0, 0);
  lv_obj_set_style_shadow_width(_nav_bar, 0, 0);
  lv_obj_set_style_bg_color(_nav_bar, lv_color_hex(theme::BG), 0);
  lv_obj_set_style_bg_opa(_nav_bar, LV_OPA_COVER, 0);   // opaque, as the map buttons
  lv_obj_set_style_bg_color(_nav_bar, lv_color_hex(theme::SURFACE_2), LV_STATE_PRESSED);
  lv_obj_set_style_border_side(_nav_bar, LV_BORDER_SIDE_TOP, 0);
  lv_obj_set_style_border_color(_nav_bar, lv_color_hex(theme::SURFACE_2), 0);
  lv_obj_set_style_border_width(_nav_bar, 1, 0);
  lv_obj_set_style_pad_hor(_nav_bar, theme::PAD, 0);
  lv_obj_set_style_pad_ver(_nav_bar, 2, 0);
  lv_obj_add_event_cb(_nav_bar, onNavList, LV_EVENT_CLICKED, NULL);
  lv_obj_set_hidden(_nav_bar, true);   // until there is a target (refreshNavBar)
  _nav_title = label(_nav_bar, "", THEME_FONT_BODY, theme::ACCENT);
  lv_label_set_long_mode(_nav_title, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_size(_nav_title, 226, lv_font_get_line_height(THEME_FONT_BODY));   // fixed height: LONG_DOT cuts instead of wrapping
  lv_obj_align(_nav_title, LV_ALIGN_TOP_LEFT, 0, 0);
  _nav_info = label(_nav_bar, "", THEME_FONT_SMALL, theme::TEXT);
  lv_label_set_long_mode(_nav_info, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_size(_nav_info, 226, lv_font_get_line_height(THEME_FONT_SMALL));
  lv_obj_align(_nav_info, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  navmap::s_dial = lv_obj_create(_nav_bar);   // which way to turn
  lv_obj_remove_style_all(navmap::s_dial);
  lv_obj_set_clickable(navmap::s_dial, false);   // a tap on it is the bar's: the target list
  lv_obj_set_size(navmap::s_dial, navmap::DIAL, navmap::DIAL);
  lv_obj_align(navmap::s_dial, LV_ALIGN_RIGHT_MID, keysUi() ? 0 : -34, 0);
  lv_obj_set_style_radius(navmap::s_dial, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(navmap::s_dial, lv_color_hex(theme::SURFACE), 0);
  lv_obj_set_style_bg_opa(navmap::s_dial, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(navmap::s_dial, 2, 0);
  lv_obj_set_style_border_color(navmap::s_dial, lv_color_hex(theme::SURFACE_2), 0);
  lv_obj_add_event_cb(navmap::s_dial, navmap::onDialDraw, LV_EVENT_DRAW_MAIN_END, NULL);
  lv_obj_set_hidden(navmap::s_dial, true);   // until there is a bearing
  _nav_clear = lv_button_create(_nav_bar);
  lv_obj_set_size(_nav_clear, 34, 34);
  lv_obj_align(_nav_clear, LV_ALIGN_RIGHT_MID, 4, 0);
  lv_obj_set_style_shadow_width(_nav_clear, 0, 0);
  lv_obj_set_style_radius(_nav_clear, theme::RADIUS, 0);
  lv_obj_set_style_bg_color(_nav_clear, lv_color_hex(theme::SURFACE), 0);
  lv_obj_add_event_cb(_nav_clear, onNavClear, LV_EVENT_CLICKED, NULL);
  lv_obj_center(label(_nav_clear, LV_SYMBOL_CLOSE, THEME_FONT_BODY, theme::TEXT));
  lv_obj_set_hidden(_nav_clear, keysUi());   // it is in the places, without a finger
  _nav_avg_pill = mapPill(body, "");   // tap: cancel averaging
  lv_obj_set_style_text_color(_nav_avg_pill, lv_color_hex(theme::ACCENT), 0);
  lv_obj_set_style_pad_all(_nav_avg_pill, 8, 0);
  lv_obj_align(_nav_avg_pill, LV_ALIGN_CENTER, 0, -30);
  lv_obj_set_clickable(_nav_avg_pill, true);
  lv_obj_add_event_cb(_nav_avg_pill, onNavAvgCancel, LV_EVENT_CLICKED, NULL);
  lv_obj_set_hidden(_nav_avg_pill, true);
  _nav_rec = mapPill(mapview::s_going, "");   // trail recording / live share running, over the download
  lv_label_set_recolor(_nav_rec, true);
  lv_obj_set_style_max_width(_nav_rec, mapview::GOING_W, 0);   // both at once, in Polish: a second line
  lv_obj_set_style_text_align(_nav_rec, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_move_to_index(_nav_rec, 0);
  lv_obj_set_hidden(_nav_rec, true);
  _next_nav_bar.in(0);
  navmap::s_eta.reset();
  refreshNavBar();
}

// ── Markers, trail, target (rebuilt every few seconds, laid out on every pan) ─

void UITask::rebuildNavMarkers() {
  const WaypointModel& wp = _core->waypoints;
#if FEAT_KID_MODE
  for (int i = 0; !kidModeActive() && i < wp.count(); i++) {
#else
  for (int i = 0; i < wp.count(); i++) {
#endif
    const Waypoint& w = wp.at(i);
    char t[WAYPOINT_LABEL_LEN + 8];
    textfit::fmt(t, sizeof(t), UI_SYMBOL_FLAG " %s", w.label[0] ? w.label : "?");
    addMapMark(mapview::MK_WAYPOINT, i, w.lat_1e6, w.lon_1e6, theme::ACCENT, t);
  }
  const LiveTrackStore& lt = _core->live_share.track();
  uint32_t now = rtc_clock.getCurrentTime();
#if FEAT_KID_MODE
  for (int i = 0; !kidModeActive() && i < LiveTrackStore::CAPACITY; i++) {
#else
  for (int i = 0; i < LiveTrackStore::CAPACITY; i++) {
#endif
    if (!lt.isActive(i, now)) continue;
    const LiveTrackStore::Entry& e = lt.slotAt(i);
    char age[8], t[LiveTrackStore::NAME_LEN + 12];
    geo::fmtAgeShort(age, sizeof(age), now, e.ts);
    textfit::fmt(t, sizeof(t), "%s%s%s", e.name, age[0] ? "  " : "", age);
    addMapMark(mapview::MK_LIVE, i, e.lat_1e6, e.lon_1e6, e.sos ? theme::FAIL : theme::OK, t, e.sos);
  }

#if HAS_SDR
  if (!kidModeActive()) sondeMarks();
#endif
#if HAS_AIR
  if (!kidModeActive()) airMarks();
#endif
  navTrailSync();
}

// Trail -> normalised points in segments, for layoutNav(). Only the points
// added since the last call are converted (the trail runs to tens of
// thousands of points); all of them when it was replaced (reset, load) or
// its ring, full, dropped its oldest -- at most every 10 s then.
bool UITask::navTrailSync() {
  using namespace navmap;
#if FEAT_KID_MODE
  if (kidModeActive()) {
    const bool had = s_sync_n != 0;
    s_segs = 0; s_sync_n = 0; s_sync_gen = _core->trail.store().gen() ^ 1u; s_sync_seq = 0;
    return had;
  }
#endif
  TrailStore& ts = _core->trail.store();
  if (!s_pts) {
    s_nx = psramBuf<float>(TrailStore::CAPACITY);
    s_ny = psramBuf<float>(TrailStore::CAPACITY);
    s_cb = psramBuf<float>(4 * CHUNKS);
    s_pts = psramBuf<lv_point_precise_t>(PTS_MAX);
  }
  if (!s_nx || !s_ny || !s_cb || !s_pts) { s_segs = 0; s_sync_n = 0; return false; }
  int n = ts.count();
  if (ts.gen() == s_sync_gen && ts.seq() == s_sync_seq && n == s_sync_n) return false;
  bool all = ts.gen() != s_sync_gen || n < s_sync_n || n - s_sync_n != (int)(ts.seq() - s_sync_seq);
  if (all && ts.gen() == s_sync_gen && n == TrailStore::CAPACITY && millis() - s_sync_full_at < 10000) return false;
  int from = all ? 0 : s_sync_n;
  if (all) { s_segs = 0; s_sync_full_at = millis(); }
  for (int i = from; i < n; i++) {
    const TrailPoint& p = ts.at(i);
    if (i == 0) { s_ox = normX(p.lon_1e6); s_oy = normY(p.lat_1e6); }
    float x = s_nx[i] = (float)(normX(p.lon_1e6) - s_ox);
    float y = s_ny[i] = (float)(normY(p.lat_1e6) - s_oy);
    float* b = &s_cb[4 * (i / CHUNK)];
    if (i % CHUNK == 0) { b[0] = b[2] = x; b[1] = b[3] = y; }
    for (int k = i % CHUNK == 0 && i > 0 ? 2 : 1; k > 0; k--, b -= 4) {   // this chunk; a first point also closes the last
      if (x < b[0]) b[0] = x;
      if (y < b[1]) b[1] = y;
      if (x > b[2]) b[2] = x;
      if (y > b[3]) b[3] = y;
    }
    if (i == 0 || ((p.flags & TRAIL_FLAG_SEG_START) && s_segs < TRAIL_SEGS)) s_seg_first[s_segs++] = i;
  }
  s_sync_gen = ts.gen();
  s_sync_seq = ts.seq();
  s_sync_n = n;
  return true;
}

// The trail's screen points for layoutNav(): only the chunks whose box meets
// the view, and of those only points 2 px or more from the last kept one
// (zoomed out, thousands of points shrink to the few hundred that show). A
// point dropped that way still ends its stretch, so the line reaches it.
static void layoutNavTrail(double scale) {
  using namespace navmap;
  s_pts_n = 0;
  if (!s_trail) return;
  {   // redrawn when the view or the trail changed, not on every map refresh
    static double v_left = NAN, v_top, v_scale, v_turn;
    static int v_n;
    static uint32_t v_gen, v_seq;
    if (v_left != mapview::s_left || v_top != mapview::s_top || v_scale != scale || v_n != s_sync_n || v_gen != s_sync_gen || v_seq != s_sync_seq || v_turn != mapview::turn::s_deg) {
      v_left = mapview::s_left; v_top = mapview::s_top; v_scale = scale; v_turn = mapview::turn::s_deg;
      v_n = s_sync_n; v_gen = s_sync_gen; v_seq = s_sync_seq;
      lv_obj_invalidate(s_trail);
    }
  }
  int n = s_sync_n;
  if (!s_pts || n < 2) return;
  lv_area_t a;
  lv_obj_get_coords(s_trail, &a);
  s_pts_x0 = a.x1; s_pts_y0 = a.y1;
  const double M = 8;   // past the edge: the line's width, rounded caps
  float fs = (float)scale;
  double sx = s_ox * scale - mapview::s_left, sy = s_oy * scale - mapview::s_top;
  mapview::turn::to(sx, sy);
  const float ox = (float)sx + a.x1, oy = (float)sy + a.y1;
  const float fc = fs * mapview::turn::s_c, fn = fs * mapview::turn::s_s;   // heading up: turned (MapTurn.h)
  const mapview::turn::Box vb = mapview::turn::box(lv_area_get_width(&a), lv_area_get_height(&a));
  float vx0 = (float)((mapview::s_left + vb.x0 - M) / scale - s_ox), vx1 = (float)((mapview::s_left + vb.x1 + M) / scale - s_ox);
  float vy0 = (float)((mapview::s_top + vb.y0 - M) / scale - s_oy),  vy1 = (float)((mapview::s_top + vb.y1 + M) / scale - s_oy);

  bool open = false, held = false;   // a stretch is being drawn; a thinned-out point is owed at its end
  lv_point_precise_t hold = {0, 0}, last = {0, 0};
  auto push = [&](lv_value_precise_t x, lv_value_precise_t y) { s_pts[s_pts_n].x = x; s_pts[s_pts_n].y = y; s_pts_n++; };
  auto endRun = [&]() {
    if (held) push(hold.x, hold.y);
    if (open) push(LV_DRAW_LINE_POINT_NONE, LV_DRAW_LINE_POINT_NONE);
    open = held = false;
  };
  auto emit = [&](int i) {
    lv_value_precise_t x = (lv_value_precise_t)lroundf(s_nx[i] * fc + s_ny[i] * fn + ox);
    lv_value_precise_t y = (lv_value_precise_t)lroundf(s_ny[i] * fc - s_nx[i] * fn + oy);
    if (open && fabsf((float)(x - last.x)) < 2 && fabsf((float)(y - last.y)) < 2) { hold.x = x; hold.y = y; held = true; return; }
    push(x, y);
    last.x = x; last.y = y;
    open = true; held = false;
  };
  int seg = 1;   // s_seg_first[0] is the first point
  for (int i0 = 0; i0 < n; i0 += CHUNK) {
    int i1 = i0 + CHUNK < n ? i0 + CHUNK : n;
    const float* b = &s_cb[4 * (i0 / CHUNK)];
    bool starts = seg < s_segs && s_seg_first[seg] == i0;
    if (b[2] < vx0 || b[0] > vx1 || b[3] < vy0 || b[1] > vy1) {   // off the view
      if (open && !starts) emit(i0);   // the last chunk's line to this one's first point
      endRun();
      while (seg < s_segs && s_seg_first[seg] < i1) seg++;
      continue;
    }
    for (int i = i0; i < i1; i++) {
      if (seg < s_segs && s_seg_first[seg] == i) { endRun(); seg++; }
      emit(i);
    }
  }
  endRun();
}

void UITask::layoutNav() {
  if (!navmap::s_target_line) return;
  double scale = (double)(1 << _map_z) * mapview::TILE_PX;
  layoutRoute(scale);
  layoutNavTrail(scale);
  navmap::pv::layout(scale);
#if HAS_SDR
  if (!kidModeActive()) sondeLayout(scale);
#endif

  int32_t tlat, tlon, mlat, mlon;
  char name[8];
  bool person, set;
  bool target = navCurrentTarget(tlat, tlon, name, sizeof(name), person, set);
  if (target) {
    // The route's next bend in the route's colour: it belongs to that line.
    const uint32_t col = _core->guide.active() ? mapstyle::ROUTE : theme::ACCENT;
    if (col != navmap::s_target_col) {
      navmap::s_target_col = col;
      lv_obj_set_style_border_color(navmap::s_target_ring, lv_color_hex(col), 0);
      lv_obj_set_style_bg_color(navmap::s_target_dot, lv_color_hex(col), 0);
      lv_obj_invalidate(navmap::s_target_line);
    }
    double px = navmap::normX(tlon) * scale - mapview::s_left, py = navmap::normY(tlat) * scale - mapview::s_top;
    mapview::turn::to(px, py);
    const int tx = (int)lround(px), ty = (int)lround(py);
    lv_obj_set_pos(navmap::s_target_ring, tx - navmap::RING_D / 2, ty - navmap::RING_D / 2);
    lv_obj_set_hidden(navmap::s_target_ring, false);
    bool marked = false;   // a waypoint / live marker already sits on the target
    for (int k = 0; k < mapview::s_mark_count && !marked; k++) {
      const mapview::Mark& m = mapview::s_marks[k];
      marked = m.vis && abs(m.x - tx) <= 3 && abs(m.y - ty) <= 3;
    }
    if (marked) lv_obj_set_hidden(navmap::s_target_dot, true);
    else lv_obj_set_hidden(navmap::s_target_dot, false);
    if (_core->course.currentLocation(mlat, mlon)) {
      double mx = navmap::normX(mlon) * scale - mapview::s_left, my = navmap::normY(mlat) * scale - mapview::s_top;
      mapview::turn::to(mx, my);
      navmap::s_target_pts[0].x = (lv_value_precise_t)lround(mx);
      navmap::s_target_pts[0].y = (lv_value_precise_t)lround(my);
      navmap::s_target_pts[1].x = tx;
      navmap::s_target_pts[1].y = ty;
      lv_obj_invalidate(navmap::s_target_line);
      lv_obj_set_hidden(navmap::s_target_line, false);
    } else {
      lv_obj_set_hidden(navmap::s_target_line, true);
    }
  } else {
    lv_obj_set_hidden(navmap::s_target_ring, true);
    lv_obj_set_hidden(navmap::s_target_line, true);
  }
}

// Bottom bar: the target, then distance / bearing / own course / ETA.
void UITask::refreshNavBar() {
  if (!_nav_bar) return;
  refreshNavTools();
  {
    // Plain text, the marks coloured (recolor): red for recording, accent
    // for paused and live -- all-red text was hard to read over the map.
    char t[96] = "";
    int o = 0;
    TrailStore& ts = _core->trail.store();
    if (!kidModeActive() && ts.isActive()) {
      char d[12];
      geo::fmtDist(d, sizeof(d), ts.totalDistanceMeters() / 1000.0f, _prefs && _prefs->units_imperial);
      o += textfit::fmt(t + o, sizeof(t) - o, "#%06lX %s# %s %s", (unsigned long)(ts.isPaused() ? theme::ACCENT : theme::FAIL),
                        ts.isPaused() ? LV_SYMBOL_PAUSE : LV_SYMBOL_STOP, ts.isPaused() ? TR("PAUSED") : TR("REC"), d);
    }
#if FEAT_KID_MODE
    if (!kidModeActive() && _prefs && _prefs->loc_share_enabled) {
#else
    if (_prefs && _prefs->loc_share_enabled) {
#endif
      char left[12];
      navmap::fmtDuration(left, sizeof(left), _core->live_share.remainingSecs());
      o += textfit::fmt(t + o, sizeof(t) - o, "%s#%06lX " UI_SYMBOL_PIN "# %s %s", o ? "   " : "", (unsigned long)theme::ACCENT, TR("LIVE"), left);
    }
    setText(_nav_rec, t);
    if (o) lv_obj_set_hidden(_nav_rec, false); else lv_obj_set_hidden(_nav_rec, true);
  }
  int32_t tlat, tlon;
  char name[40];
  bool person = false, set = false;
  bool pos = navCurrentTarget(tlat, tlon, name, sizeof(name), person, set);
  // The bar only while there is a target: the map gets the whole screen
  // otherwise (a target comes from the pin's list or a hold on the map).
  if (set == lv_obj_is_hidden(_nav_bar)) {
    lv_obj_set_hidden(_nav_bar, !set);
    mapPlaceBottom();
    if (navmap::s_ready) layoutMap();   // the names and markers clear of it, or not
  }
  if (!set) return;
  const bool back = _core->guide.trackBack();
  const bool route = _core->guide.active();
  setTextFmt(_nav_title, "%s %s", back ? UI_SYMBOL_BACK : route ? LV_SYMBOL_SHUFFLE : person ? UI_SYMBOL_USERS : UI_SYMBOL_FLAG,
                        name);
  if (!pos) {
    if (navmap::s_dial) lv_obj_set_hidden(navmap::s_dial, true);
    setText(_nav_info, TR("Position unknown (not shared recently)"));
    return;
  }
  int32_t lat, lon;
  if (!_core->course.currentLocation(lat, lon)) {
    if (navmap::s_dial) lv_obj_set_hidden(navmap::s_dial, true);
    setText(_nav_info, _core->gpsEnabled() || !_core->gpsAvailable()
                                 ? TR("Waiting for a GPS fix...") : byInput(TR("GPS is off  -  tap the crosshair to turn it on"), TR("GPS is off  -  OK, then Left turns it on")));
    return;
  }
  bool imperial = _prefs->units_imperial;
  float km = geo::haversineKm(lat, lon, tlat, tlon);
  // On a route the ETA is to its end (the target is only the next bend); none off it.
  const float eta_km = route ? (_core->guide.offRoute() ? -1.0f : _core->guide.remainingM() / 1000.0f) : km;
  if (eta_km >= 0) navmap::s_eta.update(eta_km, millis());
  char dist[12], eta[12], what[32];
  geo::fmtDist(dist, sizeof(dist), km, imperial);
  int to = geo::bearingDeg(lat, lon, tlat, tlon);
  int cog;
  const bool course = _core->course.currentCourse(cog);
  navmap::setDial(course ? to - cog : to, course);
  // Walking: how far to turn (the dial shows it); standing: where the target lies.
  if (course) {
    int turn = geo::turnDeg(to, cog);
    if (navmap::s_dial_ahead) textfit::copy(what, sizeof(what), TR("straight ahead"));
    else textfit::fmt(what, sizeof(what), turn > 0 ? TR("turn right %d\xC2\xB0") : TR("turn left %d\xC2\xB0"), turn > 0 ? turn : -turn);
  } else {
    textfit::fmt(what, sizeof(what), "%d\xC2\xB0 %s", to, geo::bearingCardinal(to));
  }
  if (eta_km >= 0 && navmap::s_eta.eta(eta_km, eta, sizeof(eta)))
    setTextFmt(_nav_info, TR("%s  %s  -  ETA %s"), dist, what, eta);
  else
    setTextFmt(_nav_info, "%s  %s", dist, what);
}

// ── Target selection ──────────────────────────────────────────────────────────

// What the map navigates to: the route followed (Track back's trail too), else
// the Locator target. `set`: there is a target at all; returns
// whether its position is known.
bool UITask::navCurrentTarget(int32_t& lat, int32_t& lon, char* name, int n, bool& person, bool& set) {
  person = false;
#if FEAT_KID_MODE
  if (kidModeActive()) { set = false; return false; }
#endif
  const RouteGuide& g = _core->guide;
  if (g.active()) {   // following a planned route: its next bend, or back to it
    set = true;
    char l[28];
    g.label(l, sizeof(l), _prefs && _prefs->units_imperial);
    snprintf(name, n, "%s", l);
    return g.target(lat, lon);
  }
  set = _prefs && _prefs->locator_has_target;
  if (!set) return false;
  person = _prefs->locator_target_kind != 0;
  textfit::copy(name, n, _prefs->locator_label[0] ? _prefs->locator_label : TR("Target"));
  return _core->locator.activeTargetPos(lat, lon);
}

// Frame own position and the target together (or just centre the target).
void UITask::navFrameTarget() {
  int32_t tlat, tlon, lat, lon;
  char name[8];
  bool person, set;
  if (!navCurrentTarget(tlat, tlon, name, sizeof(name), person, set)) return;
  _map_follow = false;
  int w = _map_area ? lv_obj_get_width(_map_area) : 320;
  int h = (_map_area ? lv_obj_get_height(_map_area) : 218) - navmap::BAR_H;
  double tx = navmap::normX(tlon), ty = navmap::normY(tlat);
  double cx = tx, cy = ty;
  int z = _map_z < 14 ? 14 : _map_z;
  if (_core->course.currentLocation(lat, lon)) {
    double mx = navmap::normX(lon), my = navmap::normY(lat);
    cx = (tx + mx) / 2; cy = (ty + my) / 2;
    z = mapview::fitView(fabs(tx - mx), fabs(ty - my), w - 150, h - 110, mapview::MAX_Z - 1);   // clear of the buttons
  }
  mapShowWorld(cx, cy, z, navmap::BAR_H / 2.0 / mapview::TILE_PX);   // keep it clear of the bar
}

// The map fitted to what Map tools > View takes in (ui-core/MapFrame.h), as
// the L1's Trail map always is; it stops following you.
void UITask::navFitView() {
  const TrailStore& ts = _core->trail.store();
  const WaypointModel& wp = _core->waypoints;
  const LiveTrackStore& lt = _core->live_share.track();
  const uint32_t now = rtc_clock.getCurrentTime();
#if FEAT_KID_MODE
  const bool kid = kidModeActive();
  const mapframe::Fit f = mapframe::fit(_prefs ? _prefs->map_view : 0, !kid && !ts.empty(), !kid && wp.count() > 0, !kid && lt.active(now) > 0);
#else
  const mapframe::Fit f = mapframe::fit(_prefs ? _prefs->map_view : 0, !ts.empty(), wp.count() > 0, lt.active(now) > 0);
#endif
  bool any = false;
  int32_t la0 = 0, la1 = 0, lo0 = 0, lo1 = 0;
  auto fold = [&](int32_t la, int32_t lo) {
    if (!any) { la0 = la1 = la; lo0 = lo1 = lo; any = true; return; }
    la0 = min(la0, la); la1 = max(la1, la); lo0 = min(lo0, lo); lo1 = max(lo1, lo);
  };
  int32_t a, b, c, d;
#if FEAT_KID_MODE
  if (!kid && f.trail && ts.boundingBox(a, b, c, d)) { fold(a, b); fold(c, d); }
  for (int i = 0; !kid && f.waypoints && i < wp.count(); i++) fold(wp.at(i).lat_1e6, wp.at(i).lon_1e6);
  for (int i = 0; !kid && f.people && i < LiveTrackStore::CAPACITY; i++)
    if (lt.isActive(i, now)) fold(lt.slotAt(i).lat_1e6, lt.slotAt(i).lon_1e6);
#else
  if (f.trail && ts.boundingBox(a, b, c, d)) { fold(a, b); fold(c, d); }
  for (int i = 0; f.waypoints && i < wp.count(); i++) fold(wp.at(i).lat_1e6, wp.at(i).lon_1e6);
  for (int i = 0; f.people && i < LiveTrackStore::CAPACITY; i++)
    if (lt.isActive(i, now)) fold(lt.slotAt(i).lat_1e6, lt.slotAt(i).lon_1e6);
#endif
  if (f.route && _core->guide.slot() >= 0) { const RouteInfo& ri = _core->guide.info(); fold(ri.min_lat, ri.min_lon); fold(ri.max_lat, ri.max_lon); }
  int32_t la, lo;
  if (f.target && _core->locator.activeTargetPos(la, lo)) fold(la, lo);
  if (_core->course.currentLocation(la, lo)) fold(la, lo);
#if FEAT_KID_MODE
  else if (!kid && !ts.empty()) fold(ts.last().lat_1e6, ts.last().lon_1e6);
#else
  else if (!ts.empty()) fold(ts.last().lat_1e6, ts.last().lon_1e6);
#endif
  if (!any) { showToast(TR("Nothing to show yet")); return; }
  // At least ~200 m across: you alone, or all in one spot.
  if (la1 - la0 < 2000) { const int32_t mid = (la0 + la1) / 2; la0 = mid - 1000; la1 = mid + 1000; }
  if (lo1 - lo0 < 2000) { const int32_t mid = (lo0 + lo1) / 2; lo0 = mid - 1000; lo1 = mid + 1000; }
  mapFit(la0, la1, lo0, lo1);
}

// Frame the whole trail (after loading one).
void UITask::navFrameTrail() {
  const TrailStore& ts = _core->trail.store();
  if (ts.empty()) return;
  double x0 = 1, x1 = 0, y0 = 1, y1 = 0;
  for (int i = 0; i < ts.count(); i++) {
    double x = navmap::normX(ts.at(i).lon_1e6), y = navmap::normY(ts.at(i).lat_1e6);
    if (x < x0) x0 = x;
    if (x > x1) x1 = x;
    if (y < y0) y0 = y;
    if (y > y1) y1 = y;
  }
  int w = _map_area ? lv_obj_get_width(_map_area) : 320;
  int h = (_map_area ? lv_obj_get_height(_map_area) : 218) - mapBottomH();
  mapShowWorld((x0 + x1) / 2, (y0 + y1) / 2,
               mapview::fitView(x1 - x0, y1 - y0, w - 110, h - 60, mapview::MAX_Z - 1), mapCenterBias());   // clear of the buttons
}

// How much of the map `panel`, just made, covers from below: what lies along
// the bottom goes over the card.
void UITask::mapCardPlace(lv_obj_t* panel) {
  layoutNow(panel);
  navmap::s_card_h = lv_obj_get_height(panel) + 8;   // its inset
  if (navmap::s_card) mapPlaceBottom();
}

// The preview's points (navmap::pv) framed above its card `panel`, the view
// before kept to go back to.
void UITask::mapPreviewShow(lv_obj_t* panel) {
  using namespace navmap;
  if (pv::s_n < 1 || !_map_area) return;
  mapCardPlace(panel);
  if (!pv::s_on) { pv::s_prev_cx = _map_cx; pv::s_prev_cy = _map_cy; pv::s_prev_z = _map_z; pv::s_prev_follow = _map_follow; }
  pv::s_on = true;
  mapPreviewFrame();
}
// The whole of it in view: first, and again after the map was moved (MapKeys.h).
void UITask::mapPreviewFrame() {
  using namespace navmap;
  if (!pv::s_on || !_map_area) return;
  const int w = lv_obj_get_width(_map_area), h = lv_obj_get_height(_map_area), above = LV_MAX(60, h - s_card_h);
  mapShowWorld((pv::s_x0 + pv::s_x1) / 2, (pv::s_y0 + pv::s_y1) / 2,
               mapview::fitZoom(pv::s_x1 - pv::s_x0, pv::s_y1 - pv::s_y0, w - 40, above - 30, mapview::MAX_Z - 1),
               (double)(h - above) / 2 / mapview::TILE_PX);   // centred in the part left showing
}

// The card closed: the preview gone, the map back where it was.
void UITask::mapPreviewEnd() {
  using namespace navmap;
  pv::s_n = pv::s_pts_n = 0;
  if (pv::s_line) lv_obj_invalidate(pv::s_line);
  if (!pv::s_on) return;
  pv::s_on = false;
  _map_cx = pv::s_prev_cx; _map_cy = pv::s_prev_cy; _map_z = pv::s_prev_z; _map_follow = pv::s_prev_follow;
  if (_screen == SCR_MAP && _map_area) layoutMap();
}

void UITask::navSetTarget(uint8_t kind, const uint8_t* key, int32_t lat, int32_t lon, const char* name) {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  _core->guide.stop();   // a chosen target replaces following a route or the trail back
  _core->locator.setTarget(kind, key, lat, lon, name);
  prefsSave();
  navmap::s_eta.reset();
  char t[40];
  textfit::fmt(t, sizeof(t), TR("Navigating to %s"), name);
  showToast(t);
}

void UITask::navPick(int code) {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  uint8_t type = (uint8_t)(code >> 8);
  int idx = code & 0xFF;
  switch (type) {
    case navmap::T_CLEAR:
      if (_core->guide.active()) {
        showToast(_core->guide.trackBack() ? TR("Track back stopped") : TR("Route stopped"));
        _core->guide.stop();
        break;
      }
      _core->locator.clearTarget();
      prefsSave();
      break;
    case navmap::T_WAYPOINT: {
      if (idx >= _core->waypoints.count()) return;
      const Waypoint& w = _core->waypoints.at(idx);
      navSetTarget(0, nullptr, w.lat_1e6, w.lon_1e6, w.label[0] ? w.label : TR("Waypoint"));
      break;
    }
    case navmap::T_TRAILSTART: {
      TrailStore& ts = _core->trail.store();
      if (ts.empty()) return;
      navSetTarget(0, nullptr, ts.first().lat_1e6, ts.first().lon_1e6, TR("Trail start"));
      break;
    }
    case navmap::T_LIVE: {
      const LiveTrackStore& lt = _core->live_share.track();
      if (idx >= LiveTrackStore::CAPACITY || !lt.isActive(idx, rtc_clock.getCurrentTime())) return;
      const LiveTrackStore::Entry& e = lt.slotAt(idx);
      // Followed as the person moves: a verified (DM) share by key, a channel
      // share by sender name.
      navSetTarget(e.verified ? 1 : 2, e.verified ? e.key : nullptr, e.lat_1e6, e.lon_1e6, e.name);
      break;
    }
  }
  navClosePopup();
  if (_screen != SCR_MAP) { openMap(true); }
  navFrameTarget();
  refreshNavBar();
}

// Node detail > Navigate: a contact as the target (followed by key).
void UITask::navToNode(const uint8_t* key, int32_t lat, int32_t lon, const char* name) {
  navSetTarget(1, key, lat, lon, name);
  openMap(true);
  navFrameTarget();
  refreshNavBar();
}

// ── Popups: target list, waypoint menu, rename ────────────────────────────────

lv_obj_t* UITask::navPopupPanel(const char* title, bool full, bool bottom) {
  crashlog::note("pop %.16s", title ? title : "");
  navClosePopup();
  if (bottom && keysUi()) {
    if (_screen != SCR_MAP || !_map_area) openMap(true);   // it is over the map, nowhere else
    return mapPreviewCard(title);
  }
  lv_obj_t* panel = popupOpen(screen(), bottom ? POP_BOTTOM : full ? POP_FULL : POP_FIT, _nav_overlay);
  lv_obj_set_style_pad_row(panel, 6, 0);

  lv_obj_t* hdr = lv_obj_create(panel);
  styleSurface(hdr, theme::BG);
  lv_obj_set_scrollable(hdr, false);
  lv_obj_set_size(hdr, LV_PCT(100), 28);
  lv_obj_t* t = label(hdr, title, THEME_FONT_TITLE, theme::TEXT);
  oneLine(t);
  lv_obj_set_width(t, 230);
  lv_obj_align(t, LV_ALIGN_LEFT_MID, 0, 0);
  headerButton(hdr, LV_SYMBOL_CLOSE, onNavPopupClose, 0, NULL);
  return panel;
}

// With keys: what is shown on the map named along the bottom, the map itself
// still moved by the arrows (MapKeys.h). What can be done with it is among the
// options, brought by OK and put away with Back: as buttons here they'd hide
// half the map.
lv_obj_t* UITask::mapPreviewCard(const char* title) {
  using namespace navmap;
  options::clear();
  textfit::copy(options::s_title, sizeof(options::s_title), title);
  s_card = lv_obj_create(screen());
  styleSurface(s_card, theme::BG);
  lv_obj_set_style_bg_opa(s_card, LV_OPA_COVER, 0);   // the map is under it
  lv_obj_set_clickable(s_card, false);
  lv_obj_set_scrollable(s_card, false);
  lv_obj_set_size(s_card, lv_display_get_horizontal_resolution(NULL) - 16, LV_SIZE_CONTENT);
  lv_obj_align(s_card, LV_ALIGN_BOTTOM_MID, 0, -8 - theme::hintsH());
  lv_obj_set_style_radius(s_card, theme::RADIUS, 0);
  lv_obj_set_style_border_width(s_card, 1, 0);
  lv_obj_set_style_border_color(s_card, lv_color_hex(theme::EDGE), 0);
  lv_obj_set_style_pad_hor(s_card, theme::PAD, 0);
  lv_obj_set_style_pad_ver(s_card, 5, 0);
  lv_obj_set_style_pad_row(s_card, 1, 0);
  lv_obj_set_flex_flow(s_card, LV_FLEX_FLOW_COLUMN);
  lv_obj_add_event_cb(s_card, [](lv_event_t* e) { if (lv_event_get_target_obj(e) == s_card) s_card = nullptr; }, LV_EVENT_DELETE, NULL);
  lv_obj_t* t = label(s_card, title, THEME_FONT_BODY, theme::TEXT);
  oneLine(t);
  lv_obj_set_width(t, lv_display_get_horizontal_resolution(NULL) - 16 - 2 * theme::PAD - 2 - 18);   // beside the credit
  lv_obj_t* c = label(s_card, "\xC2\xA9", THEME_FONT_SMALL, theme::TEXT_MUTED);   // the map data's credit, always on it; the scale would be louder than what is shown
  lv_obj_set_ignore_layout(c, true);
  lv_obj_align(c, LV_ALIGN_TOP_RIGHT, 0, 0);
  if (s_scale_pill) lv_obj_set_hidden(s_scale_pill, true);
  mapCrossPlace();
  return s_card;
}

void UITask::navClosePopup() {
  navmap::s_from_gallery = false;
  if (lv_obj_t* card = navmap::s_card) {
    navmap::s_card = nullptr;
    options::clear();
    mapWheel(false);
    lvport::deleteLater(card);
    if (_screen == SCR_MAP && _map_area) { lv_obj_set_hidden(navmap::s_scale_pill, false); mapPlaceBottom(); }
  }
  areaPreviewEnd();   // a map area's popup: the map goes back where it was
  mapPreviewEnd();    // a trail's or route's, the same
  if (_nav_overlay) lvport::deleteLater(_nav_overlay);   // may be closing from its own button
  _nav_overlay = _nav_ta = _nav_kb = _nav_del_lbl = nullptr;
  _nav_trail_lbl = _nav_trail_btn = _nav_reset_lbl = _nav_share_lbl = _nav_share_btn = _nav_tb_btn = _nav_route_lbl = nullptr;
  navmap::s_tools_list = nullptr;
  scrubMem(_pin_new, sizeof(_pin_new));
  if (!locked()) scrubMem(_pin_entry, sizeof(_pin_entry));
}

lv_obj_t* UITask::navTextEntry(const TextEntry& t) {
  lv_obj_t* panel;
  if (t.bare) {   // a titled popup doesn't fit above 124 px of keys when a row sits under the field
    navClosePopup();
    panel = _nav_overlay = dimOverlay(screen());
    lv_obj_set_style_bg_opa(panel, LV_OPA_80, 0);
    _nav_ta = textField(panel, t.hint);
    lv_obj_set_width(_nav_ta, lv_display_get_horizontal_resolution(NULL) - 16);
    lv_obj_set_pos(_nav_ta, 8, theme::STATUS_H + 4);
  } else if (keysUi()) {   // Return closes it: a line of title, no bar
    navClosePopup();
    panel = popupOpen(screen(), POP_TOP, _nav_overlay);
    aboveLetters(panel);
    oneLine(label(panel, t.title, THEME_FONT_BODY, theme::TEXT));
    _nav_ta = textField(panel, t.hint);
  } else {
    panel = navPopupPanel(t.title, false);
    lv_obj_align(panel, LV_ALIGN_TOP_MID, 0, t.words ? 4 : theme::STATUS_H + 4);   // above the keyboard, taller by the words offered
    _nav_ta = textField(panel, t.hint);
  }
  if (t.password) lv_textarea_set_password_mode(_nav_ta, true);
  if (t.accepted) lv_textarea_set_accepted_chars(_nav_ta, t.accepted);
  if (t.text) lv_textarea_set_text(_nav_ta, t.text);   // before the cap: a longer stored text is shown, not wiped
  if (t.max_bytes) lv_obj_add_event_cb(_nav_ta, onByteCapInsert, LV_EVENT_INSERT, (void*)(uintptr_t)t.max_bytes);
  _nav_kb = kb::create(_nav_overlay, _prefs);
  lv_obj_set_size(_nav_kb, LV_PCT(100), kb::height());
  lv_obj_align(_nav_kb, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_keyboard_set_textarea(_nav_kb, _nav_ta);   // focuses the field: the cursor
  if (t.words) kb::suggestIn(_nav_kb);
  if (t.symbols) kb::apply(_nav_kb, kb::L_SYM);
  lv_obj_add_event_cb(_nav_kb, t.done, LV_EVENT_READY, NULL);
  lv_obj_add_event_cb(_nav_kb, t.done, LV_EVENT_CANCEL, NULL);
  if (t.bare) freeze::now(_nav_overlay);   // typing redraws keys, not the list under the dim
  return panel;
}

static void navRowRight(lv_obj_t* row, const char* text, uint32_t col, int right) {
  lv_obj_t* l = label(row, text, THEME_FONT_SMALL, col);
  lv_obj_align(l, LV_ALIGN_RIGHT_MID, -right, 0);
  rowTextFit(row, right + labelW(l));
}

// A place's coordinates and, with a fix, how far and which way.
void UITask::placeCard(lv_obj_t* parent, int32_t lat, int32_t lon) {
  lv_obj_t* card = infoCard(parent);
  char t[40];
  geo::fmtLatLon(t, sizeof(t), lat, lon, true);
  infoRow(card, TR("Coordinates"), t);
  int32_t mlat, mlon;
  if (!_core->course.currentLocation(mlat, mlon)) return;
  char d[12];
  geo::fmtDist(d, sizeof(d), geo::haversineKm(mlat, mlon, lat, lon), _prefs && _prefs->units_imperial);
  int az = geo::bearingDeg(mlat, mlon, lat, lon);
  snprintf(t, sizeof(t), "%s  %d\xC2\xB0 %s", d, az, geo::bearingCardinal(az));
  infoRow(card, TR("Distance"), t);
}

void UITask::navWaypointMenu(int idx) {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  if (idx < 0 || idx >= _core->waypoints.count()) return;
  const Waypoint& w = _nav_wp = _core->waypoints.at(idx);
  lv_obj_t* panel = navPopupPanel(w.label[0] ? w.label : TR("(unnamed)"), false);
  placeCard(panel, w.lat_1e6, w.lon_1e6);

  lv_obj_t* acts = buttonBar(panel);
  struct { const char* sym; const char* text; uint8_t act; bool accent; } btns[] = {
    { UI_SYMBOL_COMPASS " ", TR("Navigate"), navmap::WP_NAV, true },
    { LV_SYMBOL_EDIT " ", TR("Name"), navmap::WP_RENAME, false },
    { LV_SYMBOL_UPLOAD " ", TR("Share"), navmap::WP_SHARE, false },
    { LV_SYMBOL_TRASH, "", navmap::WP_DELETE, false },
  };
  for (auto& b : btns) {
    lv_obj_t* bt = barButton(acts, i18n::Join(b.sym, b.text), onNavWpAction, b.act, b.accent);
    if (!keysUi()) lv_obj_set_flex_grow(bt, b.accent ? 5 : 4);   // the longest word
    if (b.act == navmap::WP_DELETE) _nav_del_lbl = lv_obj_get_child(bt, 0);
  }
}

void UITask::navWaypointAction(uint8_t act) {
  const int i = _core->waypoints.find(_nav_wp);
  if (i < 0) { navClosePopup(); return; }
  switch (act) {
    case navmap::WP_NAV:
      navPick(navmap::code(navmap::T_WAYPOINT, i));
      break;
    case navmap::WP_RENAME:
      navRenamePopup(i);
      break;
    case navmap::WP_SHARE: {
      char text[80];
      _core->waypoints.shareText(i, text, sizeof(text));
      navClosePopup();
      shareToMessage(text);
      break;
    }
    case navmap::WP_DELETE:
      if (!tapConfirmed(_nav_del_lbl, TR("Delete?"))) break;
      _core->waypoints.remove(i);
      navClosePopup();
      rebuildMapMarkers();
      layoutMap();
      refreshNavBar();
      break;
  }
}

void UITask::navRenamePopup(int idx) {
  _nav_wp = _core->waypoints.at(idx);
  TextEntry t = { TR("Waypoint name"), onNavRenameKb };
  t.text = _core->waypoints.at(idx).label;
  t.max_bytes = WAYPOINT_LABEL_LEN - 1;
  navTextEntry(t);
}

void UITask::navRenameDone(bool ok) {
  const int i = _core->waypoints.find(_nav_wp);
  if (ok && _nav_ta && i >= 0) {
    const Waypoint& w = _core->waypoints.at(i);
    bool was_target = _prefs && _prefs->locator_has_target && _prefs->locator_target_kind == 0 &&
                      _prefs->locator_lat_1e6 == w.lat_1e6 && _prefs->locator_lon_1e6 == w.lon_1e6;
    _core->waypoints.rename(i, lv_textarea_get_text(_nav_ta));
    if (was_target) {   // the bar shows the target's saved label
      textfit::copy(_prefs->locator_label, sizeof(_prefs->locator_label), _core->waypoints.at(i).label);
      prefsSave();
    }
    rebuildMapMarkers();
    layoutMap();
    refreshNavBar();
  }
  navClosePopup();
}

// ── Adding waypoints ──────────────────────────────────────────────────────────

void UITask::navAddWaypoint(int32_t lat, int32_t lon) {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  if (_core->waypoints.full()) { showToast(waypointsFull()); return; }
  if (!_core->waypoints.add(lat, lon, rtc_clock.getCurrentTime(), "")) return;
  int i = _core->waypoints.count() - 1;
  char t[48];
  textfit::fmt(t, sizeof(t), TR("Saved %s"), _core->waypoints.at(i).label);
  showToast(t);
  rebuildMapMarkers();
  layoutMap();
}

void UITask::navMarkHere() {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  int32_t lat, lon;
  if (!ensureGps(GA_FIX) || !_core->course.currentLocation(lat, lon)) return;
  uint16_t secs = NodePrefs::gpsAvgSecs(_prefs ? _prefs->gps_avg_idx : 0);
  if (secs == 0) { navAddWaypoint(lat, lon); return; }
  if (_core->waypoints.full()) { showToast(waypointsFull()); return; }
  navmap::s_avg.start(secs, lat, lon);
  navPollAveraging();
}

void UITask::navAveragingCancel() {
#if FEAT_KID_MODE
  if (kidModeActive()) { navmap::s_avg.cancel(); navAvgPill(false); return; }
#endif
  navmap::s_avg.cancel();
  navAvgPill(false);
  showToast(TR("Mark cancelled"));
}

// The averaging's pill shown or hidden, the map's hint giving way to it.
void UITask::navAvgPill(bool on) {
  if (!_nav_avg_pill || on == !lv_obj_is_hidden(_nav_avg_pill)) return;
  lv_obj_set_hidden(_nav_avg_pill, !on);
  layoutMap();
}

// From mapLoop(): sample, update the pill, mark the mean when the window closes.
void UITask::navPollAveraging() {
#if FEAT_KID_MODE
  if (kidModeActive()) {
    if (navmap::s_avg.active()) { navmap::s_avg.cancel(); navAvgPill(false); }
    return;
  }
#endif
  if (!navmap::s_avg.active()) return;
  int32_t lat = 0, lon = 0, mlat, mlon;
  bool fix = _core->course.currentLocation(lat, lon);
  GpsAverager::Step st = navmap::s_avg.poll(fix, lat, lon, mlat, mlon);
  if (_nav_avg_pill) {
    if (st == GpsAverager::RUNNING) {
      char fmt[96];
      textfit::fmt(fmt, sizeof(fmt), UI_SYMBOL_FLAG "  %s  " LV_SYMBOL_CLOSE, TR("Averaging GPS...  %d s  (%lu fixes)"));
      lv_label_set_text_fmt(_nav_avg_pill, fmt, navmap::s_avg.remainingSecs(), (unsigned long)navmap::s_avg.samples());
      navAvgPill(true);
    } else {
      navAvgPill(false);
    }
  }
  if (st == GpsAverager::DONE) navAddWaypoint(mlat, mlon);
  else if (st == GpsAverager::NO_FIX) showToast(TR("No GPS fix"));
}

// Long-press on the map: what to do with that spot (nothing is added until asked).
void UITask::navDropAt(int x, int y) {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  int32_t lat, lon;
  mapPointToLatLon(x, y, lat, lon);
  navSpotPopup(lat, lon);
}

// ── Share into a conversation ─────────────────────────────────────────────────

// Pick a conversation; the text is waiting in its compose field.
void UITask::shareToMessage(const char* text) {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  textfit::copy(_share_text, sizeof(_share_text), text);
  showChats();
  showToast(TR("Pick a conversation to share it in"));
}

// ── Tools panel: trail recording, live share, arrival alert, each with its
// options (a section of the schema's PG_NAV page); offline maps; layers --
// all of it lives with the map.

namespace navmap {
enum : uint8_t { TL_TRAIL_TOGGLE, TL_TRAIL_SAVE, TL_TRAIL_LOAD, TL_TRAIL_RESET, TL_TRAIL_GPX, TL_TRACKBACK,
                 TL_SHARE_TOGGLE, TL_SHARE_ONCE, TL_AREAS, TL_REGIONS,
                 TL_WP_HERE, TL_WP_COORDS, TL_SPOT_ADD, TL_SPOT_GO,
                 TL_ST_LOAD, TL_ST_GPX, TL_ST_DELETE, TL_ST_PROF, TL_ST_SUMMARY, TL_ST_LIVE_MAP,
                 TL_OPT_TRAIL, TL_OPT_SHARE, TL_OPT_ALERT };
static const uint8_t TL_ROUTE_BASE = 100;   // RouteMap.h's actions from here: Routes, Stop
static const uint8_t TL_VIEW_BASE = 90;     // Map tools > View: All, Trail, People, Waypoints (ui-core/MapFrame.h)

// Live-share targets offered in the dropdown: channels, then favourite contacts.
static const int SHARE_TARGETS = MAX_GROUP_CHANNELS + 16;
static uint8_t s_share_kind[SHARE_TARGETS];               // 0 = channel, 1 = contact
static uint8_t s_share_ch[SHARE_TARGETS];
static PSRAM_BSS uint8_t s_share_key[SHARE_TARGETS][NodePrefs::FAVOURITE_PREFIX_LEN];
static int     s_share_n = 0;

// Print sink over a FILE* for TrailStore's GPX writer (same duck type as
// ui-new's BoundedSerialPrint).
struct FilePrint {
  FILE* f;
  bool  ok;
  explicit FilePrint(FILE* file) : f(file), ok(true) {}
  size_t write(const uint8_t* b, size_t n) {
    if (!ok) return 0;
    size_t w = fwrite(b, 1, n, f);
    if (w != n) ok = false;
    return w;
  }
  size_t print(const char* s) { return write((const uint8_t*)s, strlen(s)); }
  size_t print(const __FlashStringHelper* s) { return print(reinterpret_cast<const char*>(s)); }
};

// FILE* in the shape TrailStore's writeTo / readFrom / exportGpxFromFile use.
struct FileRW {
  FILE* f;
  size_t write(const uint8_t* b, size_t n) { return fwrite(b, 1, n, f); }
  int    read(uint8_t* b, size_t n)        { return (int)fread(b, 1, n, f); }
};

// Saved trails on the card (L2): /sdcard/trails/trail-YYYYMMDD-HHMM.trl, the
// same format as the device's own two (SavedTrails.h), which the
// list also offers -- the low-battery auto-save still goes there.
static const char* const TRAILS_DIR = SD_ROOT "/trails";
static const int ST_MAX = 40;
static PSRAM_BSS char s_st_names[ST_MAX][28];   // newest first
static int  s_st_n = 0;
static const int ST_NONE = -100;
static int  s_st_sel = ST_NONE;       // the one the popup is about; -1, -2: the device's own (SavedTrails slot 0, 1)
static inline int stSlot(int idx) { return -1 - idx; }
static bool s_st_prof = false;        // its card with the profile (centred), not the map preview's
static lv_obj_t* s_st_del_lbl = nullptr;

// "trail-20260926-1405.trl" -> "26 Sep 2026  14:05" (else the name); without
// the year where buttons share the line.
static void trailTitle(const char* name, char* out, size_t n, bool year = true) {
  int y, mo, d, h, mi;
  if (sscanf(name, "trail-%4d%2d%2d-%2d%2d", &y, &mo, &d, &h, &mi) == 5 && mo >= 1 && mo <= 12)
    year ? snprintf(out, n, "%d %s %d  %02d:%02d", d, calmath::monthAbbr(mo - 1), y, h, mi)
         : snprintf(out, n, "%d %s  %02d:%02d", d, calmath::monthAbbr(mo - 1), h, mi);
  else textfit::copy(out, n, name);
}

// A saved trail's recorded time from its file, all of its points into `prof`.
template <typename F>
static bool trailSummary(F& io, uint32_t& secs, trailprofile::Sampler& prof, bool preview) {
  uint16_t cnt = 0;
  uint32_t accum = 0;
  uint8_t ver = 0;
  if (!persist::readHeader(io, TrailStore::SAVE_MAGIC, TrailStore::SAVE_VERSION, cnt, 1, &ver)) return false;
  if (io.read((uint8_t*)&accum, sizeof(accum)) != (int)sizeof(accum)) return false;
  secs = accum / 1000;
  const int every = cnt > pv::MAX ? (cnt + pv::MAX - 2) / (pv::MAX - 1) : 1;   // the preview's points: the last one too
  TrailPoint p;
  for (uint16_t i = 0; i < cnt; i++) {
    if (io.read((uint8_t*)&p, sizeof(p)) != (int)sizeof(p)) break;
    if (ver < 2) p.alt_m = TRAIL_ALT_NONE;   // was padding
    if (preview && (i % every == 0 || i == cnt - 1)) pv::add(p.lat_1e6, p.lon_1e6);
    prof.feed(p);
  }
  return true;
}

static void scanTrails() {
  s_st_n = 0;
  DIR* d = opendir(TRAILS_DIR);
  if (!d) return;
  while (struct dirent* de = readdir(d)) {
    size_t l = strlen(de->d_name);
    if (l < 5 || l >= sizeof(s_st_names[0]) || strcmp(de->d_name + l - 4, ".trl") != 0) continue;
    if (de->d_name[0] == '.') continue;   // the live trail's own copy (.live.trl)
    keepNewest(s_st_names, s_st_n, ST_MAX, de->d_name);
  }
  closedir(d);
  // Newest first: the names carry the date.
  qsort(s_st_names, s_st_n, sizeof(s_st_names[0]), [](const void* a, const void* b) {
    return -strcmp((const char*)a, (const char*)b);
  });
}

}  // namespace navmap

// The device's own saved trails as rows, `cb` given -1, -2.
namespace navmap {
static void deviceTrailRows(lv_obj_t* list, const NodePrefs* p, lv_event_cb_t cb) {
  SavedTrails::Info in;
  for (int k = 0; k < SavedTrails::SLOTS; k++) {
    if (!SavedTrails::info(k, in)) continue;
    char sub[48], pts[24];
    struct tm ti;
    textfit::fmt(pts, sizeof(pts), TR("%ld points"), (long)in.count);
    if (localTime(p, ti, in.first.ts))
      textfit::fmt(sub, sizeof(sub), "%d %s %d  %02d:%02d  -  %s", ti.tm_mday, calmath::monthAbbr(ti.tm_mon), ti.tm_year + 1900,
                   ti.tm_hour, ti.tm_min, pts);
    else textfit::copy(sub, sizeof(sub), pts);
    listRow(list, TR("Saved on the device"), sub, cb, (void*)(intptr_t)(-1 - k));
  }
}
}

static void onSavedTrail(lv_event_t* e) {
  navmap::s_st_prof = false;   // on the map first
  s_ui->savedTrailPopup((int)(intptr_t)lv_event_get_user_data(e));
}

static void onNavTools(lv_event_t* e)       { (void)e; s_ui->navToolsPopup(); }
static void onMapLayer(lv_event_t* e) {   // the map shows it at once: Map tools out of the way
  int i = choiceSelected((lv_obj_t*)lv_event_get_target(e));
  s_ui->navClosePopup();
  s_ui->setMapLayer(i);
}
static void onTrails(lv_event_t* e) {
  s_ui->setTrails(lv_obj_has_state((lv_obj_t*)lv_event_get_target(e), LV_STATE_CHECKED));
}
#ifdef MAP_VECTOR   // its row is only there with the vector map (navToolsPopup)
static void onVectorMap(lv_event_t* e) {
  s_ui->setVectorMap(lv_obj_has_state((lv_obj_t*)lv_event_get_target(e), LV_STATE_CHECKED));
}
#endif
static void onLiveTiles(lv_event_t* e) {
  s_ui->setLiveTiles(lv_obj_has_state((lv_obj_t*)lv_event_get_target(e), LV_STATE_CHECKED));
}
static void onNavTool(lv_event_t* e)        { s_ui->navToolAction((uint8_t)(uintptr_t)lv_event_get_user_data(e)); }
static void onNavShareTarget(lv_event_t* e) {
  s_ui->navSetShareTarget(choiceSelected((lv_obj_t*)lv_event_get_target(e)));
}

// A map tool's button (UITask.cpp's barButton); returns its label.
static lv_obj_t* toolButton(lv_obj_t* bar, const char* text, uint8_t act, bool accent) {
  return lv_obj_get_child(barButton(bar, text, onNavTool, act, accent), 0);
}

void UITask::navToolsPopup(bool back) {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  if (back) s_pop_still = true;   // it never went away, as far as the eye goes
  lv_obj_t* panel = navPopupPanel(TR("Map tools"), true);
  lv_obj_t* list = scrollList(panel);
  navmap::s_tools_list = list;

  if (keysUi() && _core->flow.enabled())   // first: with a finger it's a tap on the map's own pill
    listRow(group(list, nullptr), i18n::Join(LV_SYMBOL_LIST "  ", TR("Recent packets")), nullptr, [](lv_event_t*) { s_ui->flowHistoryPopup(); }, nullptr);
  sectionTitle(list, TR("TRAIL"));
  _nav_trail_lbl = label(list, "", THEME_FONT_SMALL, theme::TEXT);
  lv_obj_t* r = buttonBar(list);
  _nav_trail_btn = toolButton(r, "", navmap::TL_TRAIL_TOGGLE, true);
  toolButton(r, i18n::Join(LV_SYMBOL_SAVE " ", TR("Save")), navmap::TL_TRAIL_SAVE, false);
  toolButton(r, i18n::Join(LV_SYMBOL_DIRECTORY " ", TR("Load")), navmap::TL_TRAIL_LOAD, false);
  r = buttonBar(list);
  _nav_tb_btn = toolButton(r, "", navmap::TL_TRACKBACK, false);
  toolButton(r, i18n::Join(LV_SYMBOL_SD_CARD " ", TR("GPX")), navmap::TL_TRAIL_GPX, false);
  _nav_reset_lbl = toolButton(r, i18n::Join(LV_SYMBOL_TRASH " ", TR("Reset")), navmap::TL_TRAIL_RESET, false);
  lv_obj_t* rb = lv_obj_get_parent(_nav_reset_lbl);   // red: it can't be undone
  lv_obj_set_style_bg_color(rb, lv_color_hex(theme::FAIL), 0);
  lv_obj_set_style_bg_color(rb, lv_color_hex(theme::mix(theme::FAIL, theme::BG, 75)), LV_STATE_PRESSED);
  textUnder(rb, theme::TEXT);
  lv_obj_set_style_bg_color(rb, lv_color_hex(theme::SURFACE), LV_STATE_DISABLED);   // grey: no trail to reset
  lv_obj_set_style_text_opa(rb, LV_OPA_40, LV_STATE_DISABLED);   // the label inherits it
  lv_obj_t* tg = group(list, nullptr);
  if (_core->trail.store().count() >= 2)
    listRow(tg, TR("Summary"), TR("Time in motion, climb, signal"), onNavTool, (void*)(uintptr_t)navmap::TL_ST_SUMMARY);
  listRow(tg, TR("Trail options"), TR("Point spacing, auto-pause, low battery"), onNavTool,
          (void*)(uintptr_t)navmap::TL_OPT_TRAIL);

  sectionTitle(list, TR("ROUTE"));   // a planned route to follow (RouteMap.h)
  _nav_route_lbl = label(list, "", THEME_FONT_SMALL, theme::TEXT);
  r = buttonBar(list);
  toolButton(r, i18n::Join(LV_SYMBOL_LIST " ", TR("Routes")), navmap::TL_ROUTE_BASE, _core->guide.slot() < 0);
  if (_core->guide.slot() >= 0) toolButton(r, i18n::Join(LV_SYMBOL_STOP " ", TR("Stop")), navmap::TL_ROUTE_BASE + 1, false);

  // What the map shows, right under the trail: used more than what follows.
  lv_obj_t* g = group(list, TR("LAYERS"));
  choiceRow(g, TR("Map"), TR("The list: layers.txt on the card"), mapview::layerOpts(), mapview::s_layer, onMapLayer);
  switchRow(g, TR("Heading up"), TR("The map turns with you; else north is up"), mapview::turn::s_want,
            [](lv_event_t* e) { s_ui->setHeadingUp(lv_obj_has_state((lv_obj_t*)lv_event_get_target(e), LV_STATE_CHECKED)); });
  switchRow(g, TR("Hiking trails"), TR("Marked routes in their colours"), lvport::trailsOn(), onTrails);
  schemaRow(g, SETTING(flow_show));
#ifdef MAP_VECTOR   // unfinished (LvglPort.h vectorOn)
  switchRow(g, TR("Vector map (test)"), TR("Drawn on the device: trails, contours"), lvport::vectorOn(), onVectorMap);
  char vr[48];
  int nv = mapview::s_vpacks.count();
  textfit::fmt(vr, sizeof(vr), nv ? TR("%d on the card") : TR("None - packs go in /vmap"), nv);
  listRow(g, TR("Vector regions"), vr, onNavTool, (void*)(uintptr_t)navmap::TL_REGIONS);
#endif

  // What to fit the map to (the L1's Trail map fits to it all the time); kept
  // as the setting map.view.
  sectionTitle(list, TR("VIEW"));
  r = buttonBar(list);
  for (int v = 0; v < mapframe::VIEW_COUNT; v++)
    toolButton(r, i18n::tr(mapframe::viewName(v)), (uint8_t)(navmap::TL_VIEW_BASE + v), _prefs && _prefs->map_view == v);

  sectionTitle(list, TR("LIVE SHARE"));
  _nav_share_lbl = noteLabel(list, "", THEME_FONT_SMALL, theme::TEXT);
  // Target: channels (as named -- "#" marks a hashtag channel), then
  // favourite contacts (starred, so the two stay apart).
  // Worst case: "\n" + a 31-byte name per channel, "\n" + star (3) + space +
  // 31 bytes per favourite. Static: ~1.9 KB is a lot for the loop's stack, and
  // the dropdown copies it.
  static PSRAM_BSS char opts[MAX_GROUP_CHANNELS * 32 + 16 * 36 + 1];
  int o = 0, sel = 0;
  navmap::s_share_n = 0;
  for (int i = 0; i < MAX_GROUP_CHANNELS && navmap::s_share_n < navmap::SHARE_TARGETS; i++) {
    ChannelDetails ch;
    if (!the_mesh.getChannel(i, ch) || !ch.name[0]) continue;
    if (_prefs->loc_share_target_type == 0 && _prefs->loc_share_channel_idx == i) sel = navmap::s_share_n;
    navmap::s_share_kind[navmap::s_share_n] = 0;
    navmap::s_share_ch[navmap::s_share_n++] = (uint8_t)i;
    o += textfit::fmt(opts + o, sizeof(opts) - o, "%s%s", o ? "\n" : "", ch.name);
  }
  int favs = 0;
  for (int i = 0; i < the_mesh.getNumContacts() && favs < 16 && navmap::s_share_n < navmap::SHARE_TARGETS; i++) {
    ContactInfo c;
    if (!the_mesh.getContactByIdx(MAX_ANON_CONTACTS + i, c)) continue;
    if (c.type != ADV_TYPE_CHAT || !contactctl::favourite(c)) continue;
    if (_prefs->loc_share_target_type == 1 &&
        memcmp(_prefs->loc_share_dm_prefix, c.id.pub_key, NodePrefs::FAVOURITE_PREFIX_LEN) == 0) sel = navmap::s_share_n;
    navmap::s_share_kind[navmap::s_share_n] = 1;
    memcpy(navmap::s_share_key[navmap::s_share_n++], c.id.pub_key, NodePrefs::FAVOURITE_PREFIX_LEN);
    o += textfit::fmt(opts + o, sizeof(opts) - o, "%s" UI_SYMBOL_STAR " %s", o ? "\n" : "", c.name);
    favs++;
  }
  choiceRow(group(list, nullptr), TR("Send to"), nullptr, o ? opts : TR("(no channels)"), sel, onNavShareTarget);
  r = buttonBar(list);
  _nav_share_btn = toolButton(r, "", navmap::TL_SHARE_TOGGLE, true);
  toolButton(r, i18n::Join(LV_SYMBOL_UPLOAD " ", TR("Send once")), navmap::TL_SHARE_ONCE, false);

  listRow(group(list, nullptr), TR("Share options"), TR("How often, for how long"), onNavTool, (void*)(uintptr_t)navmap::TL_OPT_SHARE);

  g = group(list, TR("ARRIVAL ALERT"));
  schemaRow(g, SETTING(locator_enabled));
  char al[48], rad[12];
  uint16_t m = NodePrefs::locatorRadiusMeters(_prefs->locator_radius_idx);
  geo::fmtDist(rad, sizeof(rad), m / 1000.0f, _prefs->units_imperial);
  textfit::fmt(al, sizeof(al), TR("%s radius, %s"), rad, i18n::tr(NodePrefs::locatorModeLabel(_prefs->locator_mode)));
  listRow(g, TR("Alert options"), al, onNavTool, (void*)(uintptr_t)navmap::TL_OPT_ALERT);

  g = group(list, TR("OFFLINE MAPS"));
  char ar[48];
  int na = mapview::s_areas.count();
  textfit::fmt(ar, sizeof(ar), na ? TR("%d on the card - new, rename, refresh, delete") : TR("None yet - pick one with a frame"), na);
  listRow(g, TR("Map areas"), ar, onNavTool, (void*)(uintptr_t)navmap::TL_AREAS);
  switchRow(g, TR("Live tiles"), TR("Load missing tiles over WiFi"), lvport::liveTiles(), onLiveTiles);


  refreshNavTools();
  if (back) {   // scrolled where it was left
    layoutNow(panel);
    lv_obj_scroll_to_y(list, navmap::s_tools_y, LV_ANIM_OFF);
  }
}

void UITask::refreshNavTools() {
  if (!_nav_trail_lbl) return;
  TrailStore& ts = _core->trail.store();
  bool imperial = _prefs && _prefs->units_imperial;
  char dist[12], dur[12];
  geo::fmtDist(dist, sizeof(dist), ts.totalDistanceMeters() / 1000.0f, imperial, true);
  navmap::fmtDuration(dur, sizeof(dur), ts.elapsedSeconds());
  const char* state = !ts.isActive() ? (ts.empty() ? TR("Not recording") : TR("Stopped"))
                    : ts.isPaused() ? TR("Paused (standing still)") : TR("Recording");
  if (ts.empty()) setText(_nav_trail_lbl, state);
  else setTextFmt(_nav_trail_lbl, TR("%s  -  %s, %s, %d points"), state, dist, dur, ts.count());
  setText(_nav_trail_btn, ts.isActive() ? i18n::Join(LV_SYMBOL_STOP " ", TR("Stop")) : i18n::Join(LV_SYMBOL_PLAY " ", TR("Record")));
  if (_nav_reset_lbl) {   // nothing to reset: grey, no tap
    lv_obj_t* rb = lv_obj_get_parent(_nav_reset_lbl);
    if (ts.empty()) lv_obj_add_state(rb, LV_STATE_DISABLED); else lv_obj_remove_state(rb, LV_STATE_DISABLED);
  }
  setText(_nav_tb_btn, _core->guide.trackBack() ? i18n::Join(LV_SYMBOL_STOP " ", TR("Stop back")) : i18n::Join(LV_SYMBOL_LOOP " ", TR("Track back")));
  refreshRouteTools();

  if (_prefs->loc_share_enabled) {
    char left[12];
    navmap::fmtDuration(left, sizeof(left), _core->live_share.remainingSecs());
    setTextFmt(_nav_share_lbl, TR("Sharing your position  -  %s left"), left);
  } else {
    setText(_nav_share_lbl, TR("Off. Sends your position while you move, then stops by itself."));
  }
  setText(_nav_share_btn, _prefs->loc_share_enabled ? i18n::Join(LV_SYMBOL_STOP " ", TR("Stop sharing")) : i18n::Join(LV_SYMBOL_PLAY " ", TR("Share live")));
}

void UITask::navSetShareTarget(int sel) {
  if (sel < 0 || sel >= navmap::s_share_n) return;
  _prefs->loc_share_target_type = navmap::s_share_kind[sel];
  if (navmap::s_share_kind[sel] == 0) _prefs->loc_share_channel_idx = navmap::s_share_ch[sel];
  else memcpy(_prefs->loc_share_dm_prefix, navmap::s_share_key[sel], NodePrefs::FAVOURITE_PREFIX_LEN);
  prefsSave();
}

// A new file in /sdcard/trails named by the local time, "trail-YYYYMMDD-HHMM"
// (seconds since boot before the clock is set), with `ext`; a second save in
// the same minute gets "-2", "-3"...
static void trailFilePath(char* path, size_t n, const char* ext, const NodePrefs* p) {
  char stem[56];
  uint32_t now = rtc_clock.getCurrentTime();
  struct tm ti;
  if (localTime(p, ti, now)) {
    snprintf(stem, sizeof(stem), "%s/trail-%04d%02d%02d-%02d%02d", navmap::TRAILS_DIR, ti.tm_year + 1900,
             ti.tm_mon + 1, ti.tm_mday, ti.tm_hour, ti.tm_min);
  } else {
    snprintf(stem, sizeof(stem), "%s/trail-%lu", navmap::TRAILS_DIR, (unsigned long)(millis() / 1000));
  }
  snprintf(path, n, "%s%s", stem, ext);
  struct stat st;
  for (int k = 2; k < 100 && stat(path, &st) == 0; k++) snprintf(path, n, "%s-%d%s", stem, k, ext);
  mapview::makeParents(path);
}

// GPX of the live trail (with the waypoints) to /sdcard/trails/.
bool UITask::exportTrailGpx(char* name_out, size_t n) {
  if (!lvport::mountStorage()) return false;
  char path[64];
  trailFilePath(path, sizeof(path), ".gpx", _prefs);
  FILE* f = fopen(path, "w");
  if (!f) return false;
  navmap::FilePrint out(f);
  _core->trail.store().exportGpx(out, _core->waypoints.store());
  bool ok = out.ok;
  ok = (fclose(f) == 0) && ok;
  snprintf(name_out, n, "%s", strrchr(path, '/') + 1);
  return ok;
}

// The live trail to a new file in /sdcard/trails (named by the local time).
bool UITask::saveTrailToCard(char* name_out, size_t n) {
  char path[64];
  trailFilePath(path, sizeof(path), ".trl", _prefs);
  FILE* f = fopen(path, "wb");
  if (!f) return false;
  navmap::FileRW io{ f };
  bool ok = _core->trail.store().writeTo(io);
  ok = (fclose(f) == 0) && ok;
  if (!ok) remove(path);
  snprintf(name_out, n, "%s", strrchr(path, '/') + 1);
  return ok;
}

// ── The live trail's copy on the card ──
// While there's a trail, /sdcard/trails/.live.trl holds a copy of it: the new
// points appended once a minute and at power-off, so a flat battery, a crash
// or a reboot doesn't lose the route. At boot the copy comes back, recording
// again if it was. A saved trail's format, the header's reserved byte (5)
// saying "recording"; count and time (6, 8) are patched in place. A full
// ring (the oldest points dropping off) is rewritten, at most every 10 min.
namespace navmap {
static const char* const LIVE_TRAIL = SD_ROOT "/trails/.live.trl";
static const long TRAIL_HDR = 12;   // a trail file's header (TrailStore::writeTo): magic, version, flags, count (uint16), time (uint32)
static uint32_t s_j_gen = 0xFFFFFFFF, s_j_seq = 0, s_j_full_at = 0;
static Every s_j_next;
static int s_j_n = 0;
static uint8_t s_j_rec = 0;   // the "recording" byte last written
}

bool UITask::trailJournalTick(bool now) {
  using namespace navmap;
  TrailStore& ts = _core->trail.store();
  if (ts.empty() && s_j_n) now = true;   // reset: its copy goes at once, or a restart within the minute brought it back
  if (now) s_j_next.in(60000);
  else if (!s_j_next.due(60000)) return true;
  int n = ts.count();
  uint8_t rec = ts.isActive() ? 1 : 0;
  bool same = ts.gen() == s_j_gen && ts.seq() == s_j_seq && n == s_j_n;
  if (same && (n == 0 || (!rec && s_j_rec == rec))) return true;   // nothing to write (and no card mount tried)
  if (!lvport::mountStorage()) return false;
  if (n == 0) {   // reset: no copy
    if (s_j_n) remove(LIVE_TRAIL);   // only a copy this run wrote (or restored)
    s_j_gen = ts.gen(); s_j_seq = ts.seq(); s_j_n = 0;
    return true;
  }
  bool all = ts.gen() != s_j_gen || n < s_j_n || n - s_j_n != (int)(ts.seq() - s_j_seq);
  if (all && ts.gen() == s_j_gen && n == TrailStore::CAPACITY && !now && millis() - s_j_full_at < 600000) return true;
  FILE* f = all ? nullptr : fopen(LIVE_TRAIL, "r+b");
  const bool whole = !f;
  bool ok;
  if (whole) {   // the whole trail
    mapview::makeParents(LIVE_TRAIL);
    f = cardfile::begin(LIVE_TRAIL);
    if (!f) return false;
    navmap::FileRW io{ f };
    ok = ts.writeTo(io);
    s_j_full_at = millis();
  } else {    // just what's new: after the points the header counts (more of them can be
              // there, from a try cut short), and on the card before it counts them too
    ok = fseek(f, TRAIL_HDR + (long)s_j_n * (long)sizeof(TrailPoint), SEEK_SET) == 0;
    for (int i = s_j_n; ok && i < n; i++) ok = fwrite(&ts.at(i), sizeof(TrailPoint), 1, f) == 1;
    ok = ok && fflush(f) == 0 && fsync(fileno(f)) == 0;
  }
  uint16_t cnt = (uint16_t)n;
  uint32_t accum = ts.currentAccumulatedMs();
  ok = ok && fseek(f, 5, SEEK_SET) == 0 && fwrite(&rec, 1, 1, f) == 1 && fwrite(&cnt, 2, 1, f) == 1 && fwrite(&accum, 4, 1, f) == 1;
  if (whole) ok = cardfile::finish(f, LIVE_TRAIL, ok);
  else ok = (fclose(f) == 0) && ok;
  if (ok) { s_j_gen = ts.gen(); s_j_seq = ts.seq(); s_j_n = n; s_j_rec = rec; }
  else s_j_gen = 0xFFFFFFFF;   // next time the whole trail again
  return ok;
}

void UITask::trailJournalRestore() {
  using namespace navmap;
  TrailStore& ts = _core->trail.store();
  if (!ts.empty() || !lvport::mountStorage()) return;
  cardfile::recover(LIVE_TRAIL);
  FILE* f = fopen(LIVE_TRAIL, "rb");
  if (!f) return;
  uint8_t rec = 0;
  navmap::FileRW io{ f };
  bool ok = ts.readFrom(io) && fseek(f, 5, SEEK_SET) == 0 && fread(&rec, 1, 1, f) == 1;
  fclose(f);
  if (!ok || ts.empty()) return;
  if ((rec & 1) && !kidModeActive()) ts.setActive(true);   // it was recording: carries on (a gap for the time off)
  s_j_gen = ts.gen(); s_j_seq = ts.seq(); s_j_n = ts.count(); s_j_rec = rec & 1;
}

// Map tools > Load, with a card or two trails on the device: the saved ones,
// newest first, and the device's own (saves without a card, the low-battery auto-save).
void UITask::savedTrailsPopup() {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  lv_obj_t* panel = navPopupPanel(TR("Saved trails"), true);
  lv_obj_t* list = scrollList(panel);
  navmap::scanTrails();
  for (int i = 0; i < navmap::s_st_n; i++) {
    char title[32], sub[48], path[64];
    navmap::trailTitle(navmap::s_st_names[i], title, sizeof(title));
    snprintf(path, sizeof(path), "%s/%s", navmap::TRAILS_DIR, navmap::s_st_names[i]);
    struct stat st;
    long pts = stat(path, &st) == 0 ? ((long)st.st_size - navmap::TRAIL_HDR) / (long)sizeof(TrailPoint) : 0;
    textfit::fmt(sub, sizeof(sub), TR("%ld points"), pts > 0 ? pts : 0);
    listRow(list, title, sub, onSavedTrail, (void*)(intptr_t)i);
  }
  navmap::deviceTrailRows(list, _prefs, onSavedTrail);
  if (navmap::s_st_n == navmap::ST_MAX) noteLabel(list, TR("The newest trails: older ones are on the card, in trails"));
  if (lv_obj_get_child_count(list) == 0) label(list, TR("No saved trails yet - Save one first."), THEME_FONT_BODY, theme::TEXT_MUTED);
}

// What the trail in profileview::s_prof came to, `secs` recorded, the whole
// popup: its numbers and its chart, so its two actions are in the title --
// `act` (Save, Load) and the trail on the map.
void UITask::trailCard(const char* title, const char* act_text, uint8_t act, uint8_t map_act, uint32_t secs) {
  lv_obj_t* panel = navPopupPanel(title, false);
  lv_obj_t* hdr = lv_obj_get_child(panel, 0);
  auto cb = [](lv_event_t* e) { s_ui->navToolAction((uint8_t)(uintptr_t)lv_obj_get_user_data(lv_event_get_current_target_obj(e))); };
  lv_obj_t* map = headerButton(hdr, UI_SYMBOL_MAP, cb, 44, NULL);
  lv_obj_set_user_data(map, (void*)(uintptr_t)map_act);
  lv_obj_t* b = headerButton(hdr, act_text, cb, 88, NULL);
  lv_obj_set_user_data(b, (void*)(uintptr_t)act);
  stylePrimary(b);
  layoutNow(hdr);
  lv_obj_set_size(lv_obj_get_child(hdr, 0), lv_obj_get_width(hdr) - 88 - lv_obj_get_width(b) - theme::GAP,
                  lv_font_get_line_height(THEME_FONT_TITLE));   // the title: what's left
  trailFacts(panel, secs, _prefs && _prefs->units_imperial);
}

// The live trail's: after Stop, and Map tools > Summary.
void UITask::trailSummaryPopup() {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  const TrailStore& ts = _core->trail.store();
  profileview::s_prof = trailprofile::Sampler();
  profileview::s_prof.feedAll(ts);
  trailCard(TR("Trail summary"), i18n::Join(LV_SYMBOL_SAVE " ", TR("Save")), navmap::TL_TRAIL_SAVE, navmap::TL_ST_LIVE_MAP, ts.elapsedSeconds());
}

// One saved trail: what it holds, Load / GPX / Delete.
void UITask::savedTrailPopup(int idx) {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  if (idx >= navmap::s_st_n) return;
  navmap::s_st_sel = idx;
  char title[32];
  if (idx < 0) textfit::copy(title, sizeof(title), navmap::s_st_prof ? TR("Trail summary") : TR("Saved on the device"));
  else navmap::trailTitle(navmap::s_st_names[idx], title, sizeof(title), !navmap::s_st_prof);
  // On the map, framed above a card at the bottom; what it came to and its
  // profile on a card of their own.
  const bool prof_on = navmap::s_st_prof;

  uint32_t secs = 0; bool ok = false;
  lv_obj_t* panel = prof_on ? nullptr : navPopupPanel(title, false, true);   // first: it ends an earlier one's preview
  navmap::pv::begin(mapstyle::TRAIL);
  trailprofile::Sampler& prof = profileview::s_prof;
  prof = trailprofile::Sampler();
  if (idx >= 0) {
    char path[64];
    snprintf(path, sizeof(path), "%s/%s", navmap::TRAILS_DIR, navmap::s_st_names[idx]);
    if (FILE* f = fopen(path, "rb")) { navmap::FileRW io{ f }; ok = navmap::trailSummary(io, secs, prof, !prof_on); fclose(f); }
  } else if (SavedTrails::fs()) {
    File f = SavedTrails::openRead(navmap::stSlot(idx));
    if (f) { ok = navmap::trailSummary(f, secs, prof, !prof_on); f.close(); }
  }
  const bool imperial = _prefs && _prefs->units_imperial;
  if (ok && prof_on) {
    trailCard(title, i18n::Join(LV_SYMBOL_DIRECTORY " ", TR("Load")), navmap::TL_ST_LOAD, navmap::TL_ST_PROF, secs);
    return;
  }
  if (!panel) panel = navPopupPanel(title, false, true);
  char dist[12], dur[12], info[64];
  geo::fmtDist(dist, sizeof(dist), prof.total / 1000.0f, imperial, true);
  navmap::fmtDuration(dur, sizeof(dur), secs);
  if (ok) textfit::fmt(info, sizeof(info), TR("%s  -  %s  -  %d points"), dist, dur, prof.points);
  else textfit::copy(info, sizeof(info), TR("Can't read this file"));
  label(panel, info, THEME_FONT_BODY, theme::TEXT);
  if (!_core->trail.store().empty())
    label(panel, TR("Loading replaces the trail on the map."), THEME_FONT_SMALL, theme::TEXT_MUTED);
  lv_obj_t* r = buttonBar(panel, true);
  lv_obj_t* lb = toolButton(r, i18n::Join(LV_SYMBOL_DIRECTORY " ", TR("Load")), navmap::TL_ST_LOAD, true);
  stylePrimary(lv_obj_get_parent(lb));
  if (idx >= 0) toolButton(r, i18n::Join(LV_SYMBOL_SD_CARD " ", TR("GPX")), navmap::TL_ST_GPX, false);
  if (ok) toolButton(r, i18n::Join(LV_SYMBOL_UP " ", TR("Profile")), navmap::TL_ST_PROF, false);
  navmap::s_st_del_lbl = toolButton(r, i18n::Join(LV_SYMBOL_TRASH " ", TR("Delete")), navmap::TL_ST_DELETE, false);
  if (ok) mapPreviewShow(panel);
}

void UITask::savedTrailAction(uint8_t act) {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  int idx = navmap::s_st_sel;
  if (idx >= navmap::s_st_n || idx < -SavedTrails::SLOTS) return;
  char path[64] = "";
  if (idx >= 0) snprintf(path, sizeof(path), "%s/%s", navmap::TRAILS_DIR, navmap::s_st_names[idx]);
  if (act == navmap::TL_ST_DELETE) {
    if (!tapConfirmed(navmap::s_st_del_lbl, TR("Delete?"))) return;
    bool ok = idx >= 0 ? remove(path) == 0
                       : SavedTrails::remove(navmap::stSlot(idx));
    showToast(ok ? TR("Trail deleted") : TR("Delete failed"));
    savedTrailsPopup();
    return;
  }
  if (act == navmap::TL_ST_GPX && idx >= 0) {
    char gpx[64];
    snprintf(gpx, sizeof(gpx), "%.*s.gpx", (int)(strlen(path) - 4), path);
    FILE* in = fopen(path, "rb");
    FILE* out = in ? fopen(gpx, "w") : nullptr;
    bool ok = false;
    if (in && out) {
      navmap::FileRW io{ in };
      navmap::FilePrint pr(out);
      ok = TrailStore::exportGpxFromFile(io, pr, _core->waypoints.store()) > 0 && pr.ok;
    }
    if (in) fclose(in);
    if (out) ok = (fclose(out) == 0) && ok;
    char t[64];
    if (ok) { textfit::fmt(t, sizeof(t), TR("Saved trails/%s"), strrchr(gpx, '/') + 1); showToast(t, 3500); }
    else showToast(TR("Can't write to the SD card"));
    return;
  }
  // Load: replaces the live trail (recording stops).
  bool ok = false;
  if (idx >= 0) {
    if (FILE* f = fopen(path, "rb")) { navmap::FileRW io{ f }; ok = _core->trail.store().readFrom(io); fclose(f); }
  } else {
    ok = _core->trail.load(navmap::stSlot(idx)) == SavedTrails::OK;
  }
  navClosePopup();
  showToast(ok ? TR("Trail loaded") : TR("Load failed"));
  rebuildMapMarkers();
  layoutMap();
  if (ok) navFrameTrail();
}

void UITask::navToolAction(uint8_t act) {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  crashlog::note("tool %u", (unsigned)act);
  if (act >= navmap::TL_ROUTE_BASE) { routeAction(act); return; }
  if (act >= navmap::TL_VIEW_BASE && act < navmap::TL_VIEW_BASE + mapframe::VIEW_COUNT) {
    if (_prefs && _prefs->map_view != act - navmap::TL_VIEW_BASE) {
      _prefs->map_view = (uint8_t)(act - navmap::TL_VIEW_BASE);
      prefsSave();
    }
    navClosePopup();
    navFitView();
    return;
  }
  TrailEngine& tr = _core->trail;
  switch (act) {
    case navmap::TL_TRAIL_TOGGLE:
      if (!tr.isActive()) {
        if (gpsAsked(GA_TRAIL)) return;   // its popup in place of this one
        tr.setActive(true);
        int32_t lat, lon;
        if (_core->course.currentLocation(lat, lon)) showToast(TR("Recording the trail"));
        else ensureGps(GA_TRAIL);   // says it's waiting
      } else {
        tr.setActive(false);
        if (tr.store().count() >= 2) { trailSummaryPopup(); refreshStatusBar(); return; }
        showToast(TR("Trail stopped"));
      }
      break;
    case navmap::TL_TRAIL_SAVE: {
      if (tr.store().empty()) { showToast(TR("No trail to save")); break; }
      char name[32], t[64];
      if (lvport::mountStorage()) {   // on the card, one file per save
        if (saveTrailToCard(name, sizeof(name))) { textfit::fmt(t, sizeof(t), TR("Saved trails/%s"), name); showToast(t, 3000); }
        else showToast(TR("Can't write to the SD card"));
        break;
      }
      SavedTrails::Result r = tr.save();
      showToast(r == SavedTrails::OK ? TR("Trail saved") : r == SavedTrails::NO_ROOM ? TR("No room on flash") : TR("Save failed"));
      break;
    }
    case navmap::TL_TRAIL_LOAD: {
      if (lvport::mountStorage() || SavedTrails::exists(1)) { savedTrailsPopup(); return; }
      SavedTrails::Result r = tr.load();
      showToast(r == SavedTrails::OK ? TR("Trail loaded") : r == SavedTrails::MISSING ? TR("No saved trail") : TR("Load failed"));
      rebuildMapMarkers();
      layoutMap();
      break;
    }
    case navmap::TL_ST_LOAD:
    case navmap::TL_ST_GPX:
    case navmap::TL_ST_DELETE:
      savedTrailAction(act);
      return;
    case navmap::TL_ST_PROF:   // the profile's card, or back to the map preview's
      navmap::s_st_prof = !navmap::s_st_prof;
      savedTrailPopup(navmap::s_st_sel);
      return;
    case navmap::TL_ST_SUMMARY:
      if (tr.store().count() < 2) { showToast(TR("No trail yet")); break; }   // reset since the row was made
      trailSummaryPopup();
      return;
    case navmap::TL_ST_LIVE_MAP:   // from its summary, which may be over another screen
      navClosePopup();
      if (_screen != SCR_MAP) openMap(true);
      navFrameTrail();
      return;
    case navmap::TL_TRAIL_RESET:
      if (!tapConfirmed(_nav_reset_lbl, TR("Reset?"))) return;
      tr.reset();
      showToast(TR("Trail deleted"));
      rebuildMapMarkers();
      layoutMap();
      break;
    case navmap::TL_TRACKBACK: {
      if (_core->guide.trackBack()) { _core->guide.stop(); showToast(TR("Track back stopped")); break; }
      if (tr.store().count() < 2) { showToast(TR("No trail to walk back")); break; }
      if (gpsAsked(GA_TRACKBACK)) return;   // its popup in place of this one
      int32_t lat = 0, lon = 0;
      bool fix = _core->course.currentLocation(lat, lon);
      if (!_core->startTrackBack()) { showToast(TR("Can't save the trail")); break; }   // replaces a route followed
      navmap::s_eta.reset();
      if (!fix) ensureGps(GA_TRACKBACK);   // says it's waiting
      navClosePopup();
      navFrameTarget();
      refreshNavBar();
      return;
    }
    case navmap::TL_TRAIL_GPX: {
      if (tr.store().empty()) { showToast(TR("No trail to export")); break; }
      char name[40], t[64];
      if (exportTrailGpx(name, sizeof(name))) { textfit::fmt(t, sizeof(t), TR("Saved trails/%s"), name); showToast(t, 3500); }
      else showToast(TR("Can't write to the SD card"));
      break;
    }
    case navmap::TL_SHARE_TOGGLE:
      if (_prefs->loc_share_enabled) {
        _core->live_share.setEnabled(false);
        showToast(TR("Live share stopped"));
      } else {
        if (gpsAsked(GA_SHARE)) return;
        _core->live_share.setEnabled(true);
        int32_t lat, lon;
        if (_core->course.currentLocation(lat, lon)) showToast(TR("Sharing your position"));
        else ensureGps(GA_SHARE);   // says it's waiting
      }
      prefsSave();
      break;
    case navmap::TL_SHARE_ONCE: {
      int32_t lat, lon;
      if (!ensureGps(GA_FIX) || !_core->course.currentLocation(lat, lon)) break;
      // With a session on, straight to its target; otherwise pick a conversation.
      if (_prefs->loc_share_enabled && _core->live_share.send(lat, lon)) { showToast(TR("Position sent")); break; }
      char text[40];
      geo::fmtPositionOnce(text, sizeof(text), lat, lon);
      navClosePopup();
      shareToMessage(text);
      return;
    }
    case navmap::TL_AREAS:
      mapAreasPopup();
      return;
    case navmap::TL_REGIONS:
      mapRegionsPopup();
      return;
    case navmap::TL_OPT_TRAIL:   // one section of the Map options; back returns to the map
    case navmap::TL_OPT_SHARE:
    case navmap::TL_OPT_ALERT:
      if (navmap::s_tools_list) navmap::s_tools_y = lv_obj_get_scroll_y(navmap::s_tools_list);   // back to here
      showMapOptions(act == navmap::TL_OPT_TRAIL ? settings::SEC_TRAIL
                     : act == navmap::TL_OPT_SHARE ? settings::SEC_LIVE_SHARE : settings::SEC_LOCATOR);
      return;
    case navmap::TL_WP_HERE:
      navClosePopup();
      navMarkHere();
      return;
    case navmap::TL_WP_COORDS:
      navCoordsPopup();
      return;
    case navmap::TL_SPOT_ADD:
      navClosePopup();
      navAddWaypoint(_nav_spot_lat, _nav_spot_lon);
      return;
    case navmap::TL_SPOT_GO:
      navClosePopup();
      navSetTarget(0, nullptr, _nav_spot_lat, _nav_spot_lon, TR("Map point"));
      navFrameTarget();
      refreshNavBar();
      return;
  }
  refreshNavTools();
  refreshNavBar();
}

// ── Waypoint list, add by coordinates, long-press spot ────────────────────────

static void onNavCoordsKb(lv_event_t* e) { s_ui->navCoordsDone(lv_event_get_code(e) == LV_EVENT_READY); }

// The places the map knows -- waypoints, the trail start, people sharing
// live -- to navigate to (a tap) or keep (a waypoint added here, by its
// coordinates, or by holding the map). From the pin button and the target bar.
void UITask::navTargetsPopup() {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  const WaypointModel& wp = _core->waypoints;
  lv_obj_t* panel = navPopupPanel(TR("Waypoints"), true);
  lv_obj_t* r = buttonBar(panel);
  toolButton(r, i18n::Join(UI_SYMBOL_FLAG " ", TR("Mark here")), navmap::TL_WP_HERE, true);
  toolButton(r, i18n::Join(LV_SYMBOL_KEYBOARD " ", TR("Coordinates")), navmap::TL_WP_COORDS, false);
  lv_obj_t* list = scrollList(panel);

  int32_t lat = 0, lon = 0;
  bool have_pos = _core->course.currentLocation(lat, lon);
  bool imperial = _prefs && _prefs->units_imperial;
  auto dist = [&](int32_t la, int32_t lo, char* out, size_t n) {
    if (have_pos) geo::fmtDist(out, n, geo::haversineKm(lat, lon, la, lo), imperial);
    else out[0] = '\0';
  };

  if (_prefs && _prefs->locator_has_target) {
    char sub[40];
    textfit::fmt(sub, sizeof(sub), TR("Now: %s"), _prefs->locator_label[0] ? _prefs->locator_label : TR("target"));
    listRow(list, i18n::Join(LV_SYMBOL_CLOSE "  ", TR("Clear target")), sub, onNavPick, (void*)(uintptr_t)navmap::code(navmap::T_CLEAR, 0));
  }

  char sec[32];
  textfit::fmt(sec, sizeof(sec), TR("WAYPOINTS  %d/%d"), wp.count(), WaypointStore::CAPACITY);
  sectionTitle(list, sec);
  for (int i = 0; i < wp.count(); i++) {
    const Waypoint& w = wp.at(i);
    char title[WAYPOINT_LABEL_LEN + 8], sub[40], d[12];
    textfit::fmt(title, sizeof(title), UI_SYMBOL_FLAG "  %s", w.label[0] ? w.label : TR("(unnamed)"));
    geo::fmtLatLon(sub, sizeof(sub), w.lat_1e6, w.lon_1e6, true);
    lv_obj_t* row = listRow(list, title, sub, onNavPick, (void*)(uintptr_t)navmap::code(navmap::T_WAYPOINT, i));
    dist(w.lat_1e6, w.lon_1e6, d, sizeof(d));
    if (d[0]) navRowRight(row, d, theme::TEXT_MUTED, keysUi() ? theme::PAD : 52);
    if (keysUi()) {   // its menu under OK held, not a button to walk to
      lv_obj_add_event_cb(row, [](lv_event_t* e) { lv_indev_wait_release(lv_indev_active()); onNavWpMenu(e); }, LV_EVENT_LONG_PRESSED, (void*)(uintptr_t)i);
      continue;
    }
    lv_obj_t* more = lv_button_create(row);   // the waypoint menu
    lv_obj_set_size(more, 40, 34);
    lv_obj_align(more, LV_ALIGN_RIGHT_MID, -4, 0);
    lv_obj_set_style_shadow_width(more, 0, 0);
    lv_obj_set_style_radius(more, theme::RADIUS, 0);
    lv_obj_set_style_bg_color(more, lv_color_hex(theme::SURFACE_2), 0);
    lv_obj_add_event_cb(more, onNavWpMenu, LV_EVENT_CLICKED, (void*)(uintptr_t)i);
    lv_obj_center(label(more, LV_SYMBOL_EDIT, THEME_FONT_BODY, theme::TEXT));
  }
  if (wp.count() == 0) {
    noteLabel(list, byInput(TR("None yet. Mark where you are, type coordinates, or hold the map on a spot."), TR("None yet. Mark where you are, type coordinates, or hold OK on the map.")));
  }
  TrailStore& ts = _core->trail.store();
  if (!ts.empty()) {
    char d[12], sub[24];
    dist(ts.first().lat_1e6, ts.first().lon_1e6, d, sizeof(d));
    textfit::fmt(sub, sizeof(sub), TR("%d trail points"), ts.count());
    lv_obj_t* row = listRow(list, i18n::Join(LV_SYMBOL_HOME "  ", TR("Trail start")), sub, onNavPick,
                            (void*)(uintptr_t)navmap::code(navmap::T_TRAILSTART, 0));
    if (d[0]) navRowRight(row, d, theme::TEXT_MUTED, theme::PAD);
  }

  const LiveTrackStore& lt = _core->live_share.track();
  uint32_t now = rtc_clock.getCurrentTime();
  sectionTitle(list, TR("SHARING LIVE"));
  int live = 0;
  for (int i = 0; i < LiveTrackStore::CAPACITY; i++) {
    if (!lt.isActive(i, now)) continue;
    const LiveTrackStore::Entry& e = lt.slotAt(i);
    char age[8], sub[40], d[12];
    geo::fmtAgeShort(age, sizeof(age), now, e.ts);
    textfit::fmt(sub, sizeof(sub), TR("%s%s  -  %s ago"), e.sos ? "SOS, " : "", e.verified ? TR("direct") : TR("channel"), age[0] ? age : "0s");
    lv_obj_t* row = listRow(list, e.name, sub, onNavPick, (void*)(uintptr_t)navmap::code(navmap::T_LIVE, i));
    dist(e.lat_1e6, e.lon_1e6, d, sizeof(d));
    if (d[0]) navRowRight(row, d, e.sos ? theme::FAIL : theme::OK, theme::PAD);
    live++;
  }
  if (live == 0) label(list, TR("Nobody is sharing their position."), THEME_FONT_SMALL, theme::TEXT_MUTED);
}

void UITask::navWaypointsPopup() { navTargetsPopup(); }   // one list of places (above)

// "50.06142, 19.93721 Name" (decimal degrees; comma or space between them; the
// name is optional) -> a new waypoint.
void UITask::navCoordsPopup() {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  if (_core->waypoints.full()) { showToast(waypointsFull()); return; }
  TextEntry t = { TR("Add by coordinates"), onNavCoordsKb };
  t.hint = "50.06142, 19.93721 Name";
  t.symbols = true;   // digits first; "abc" gives letters for the name
  navTextEntry(t);
}

void UITask::navCoordsDone(bool ok) {
  if (!ok || !_nav_ta) { navWaypointsPopup(); return; }
  // parseLatLon wants "lat,lon"; accept a space too, and read what follows as
  // the name the way a [WAY] share carries it.
  char buf[80] = WAYPOINT_MSG_TAG;
  size_t o = strlen(buf);
  const char* in = lv_textarea_get_text(_nav_ta);
  while (*in == ' ') in++;
  bool sep = strchr(in, ',') != nullptr;
  for (; *in && o < sizeof(buf) - 1; in++) {
    if (!sep && *in == ' ') { buf[o++] = ','; sep = true; while (in[1] == ' ') in++; continue; }
    buf[o++] = *in;
  }
  buf[o] = '\0';
  int32_t lat, lon;
  char name[WAYPOINT_LABEL_LEN * 2];
  if (!geo::parseLatLon(buf, lat, lon, name, sizeof(name))) {
    showToast(TR("Use decimal degrees, e.g. 50.06142, 19.93721"));
    return;   // keep the field for a fix
  }
  navClosePopup();
  if (!_core->waypoints.add(lat, lon, rtc_clock.getCurrentTime(), name)) { showToast(waypointsFull()); return; }
  const Waypoint& w = _core->waypoints.at(_core->waypoints.count() - 1);
  char t[40];
  textfit::fmt(t, sizeof(t), TR("Saved %s"), w.label);
  showToast(t);
  // Show where it is.
  double n = (double)(1 << _map_z);
  _map_follow = false;
  _map_cx = navmap::normX(lon) * n;
  _map_cy = navmap::normY(lat) * n + mapCenterBias();
  rebuildMapMarkers();
  layoutMap();
}

void UITask::navSpotPopup(int32_t lat, int32_t lon) {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  _nav_spot_lat = lat;
  _nav_spot_lon = lon;
  lv_obj_t* panel = navPopupPanel(TR("This spot"), false);
  placeCard(panel, lat, lon);
  lv_obj_t* r = buttonBar(panel);
  toolButton(r, i18n::Join(UI_SYMBOL_FLAG " ", TR("Add waypoint")), navmap::TL_SPOT_ADD, true);
  toolButton(r, i18n::Join(UI_SYMBOL_COMPASS " ", TR("Navigate here")), navmap::TL_SPOT_GO, false);
}
