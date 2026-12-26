#pragma once

// How lines and markers are drawn over a map: the main map and Home's mini
// map alike. Over any base layer (Topo's orange roads and blue water, the
// satellite, the dark and light canvases) and in either theme, so nothing
// here takes the theme's BG:
//  - your own navigation (the trail, the route, the line to the target) is a
//    saturated colour over a white casing;
//  - radio traffic (packet flows, a message's route) a bright colour over a
//    dark casing -- the two never read as one;
//  - a marker dot is its colour inside a white ring with a thin dark edge.
namespace mapstyle {

static const uint32_t TRAIL = 0x1E88FF;   // walked: a deeper blue than Topo's water
static const uint32_t ROUTE = 0xE0218A;   // planned: magenta, as a navigator's course line
static const uint32_t LIGHT_CASE = 0xFFFFFF;
static const uint32_t DARK_CASE = 0x111116;
static const lv_opa_t LIGHT_CASE_OPA = LV_OPA_90;
static const lv_opa_t DARK_CASE_OPA = LV_OPA_70;
static const int TRAIL_W = 3, ROUTE_W = 4;
static const int CASE_W = 3;              // a casing is this much wider than its line
static const int DASH = 10, GAP = 7;      // dashed lines (the software renderer dashes only level ones)
static const uint32_t RING = 0xFFFFFF;    // round a marker dot
static const uint32_t EDGE = 0x000000;    // round the ring
static const lv_opa_t EDGE_OPA = LV_OPA_50;

static void lineDsc(lv_draw_line_dsc_t& d, uint32_t col, int w, lv_opa_t opa) {
  lv_draw_line_dsc_init(&d);
  d.color = lv_color_hex(col);
  d.width = w;
  d.opa = opa;
  d.round_start = d.round_end = 1;
}

static lv_opa_t caseOpa(uint32_t casing, lv_opa_t opa) {
  return (lv_opa_t)(opa * (casing == LIGHT_CASE ? LIGHT_CASE_OPA : DARK_CASE_OPA) / 255);
}

// Where a -> a + d (each component; `len` px in all) is inside lo..hi, the
// span from s0 to s1 cut down to it; false when nothing is left.
static bool cutSpan(double a, double d, double lo, double hi, double len, double& s0, double& s1) {
  if (d == 0) return a >= lo && a <= hi;
  double in = (lo - a) * len / d, out = (hi - a) * len / d;
  if (in > out) { const double t = in; in = out; out = t; }
  if (in > s0) s0 = in;
  if (out < s1) s1 = out;
  return s0 <= s1;
}
// The lines of a polyline (LV_DRAW_LINE_POINT_NONE breaks it), each cut down to
// the screen and a margin: LVGL's arithmetic runs out on one some 8000 px long
// (a track zoomed in on), and draws it elsewhere. To the screen, not to the
// layer's clip: a line cut otherwise for each strip wouldn't meet between them.
static void lines(lv_layer_t* layer, const lv_point_precise_t* p, int n, const lv_draw_line_dsc_t& proto) {
  static const int MARGIN = 64, MAX = 128;
  const int32_t lo = -MARGIN, hi_x = lv_display_get_horizontal_resolution(nullptr) + MARGIN,
                hi_y = lv_display_get_vertical_resolution(nullptr) + MARGIN;
  lv_point_precise_t out[MAX];   // LVGL keeps a copy
  int k = 0;
  lv_draw_line_dsc_t d = proto;
  d.points = out;
  auto flush = [&]() {
    d.point_cnt = k;
    if (k > 1) lv_draw_line(layer, &d);
    k = 0;
  };
  bool joined = false;   // the last point out is where the next line starts
  for (int i = 1; i < n; i++) {
    lv_point_precise_t a = p[i - 1], b = p[i];
    if (a.x == LV_DRAW_LINE_POINT_NONE || b.x == LV_DRAW_LINE_POINT_NONE) { joined = false; continue; }
    auto in = [&](const lv_point_precise_t& q) { return q.x >= lo && q.x <= hi_x && q.y >= lo && q.y <= hi_y; };
    const bool a_in = in(a), b_in = in(b);
    if (!a_in || !b_in) {
      const double dx = (double)b.x - a.x, dy = (double)b.y - a.y, len = sqrt(dx * dx + dy * dy);
      double s0 = 0, s1 = len;
      if (!cutSpan(a.x, dx, lo, hi_x, len, s0, s1) || !cutSpan(a.y, dy, lo, hi_y, len, s0, s1)) { joined = false; continue; }
      const lv_point_precise_t from = a;
      if (!a_in) a = { (lv_value_precise_t)lround(from.x + dx * s0 / len), (lv_value_precise_t)lround(from.y + dy * s0 / len) };
      if (!b_in) b = { (lv_value_precise_t)lround(from.x + dx * s1 / len), (lv_value_precise_t)lround(from.y + dy * s1 / len) };
    }
    if (k + 3 > MAX) { flush(); joined = false; }
    if (!joined) {
      if (k) out[k++] = { LV_DRAW_LINE_POINT_NONE, LV_DRAW_LINE_POINT_NONE };
      out[k++] = a;
    }
    out[k++] = b;
    joined = b_in;
  }
  flush();
}

// A polyline over its casing: all of the casing first, then the line, so the
// joints stay clean.
static void polyline(lv_layer_t* layer, const lv_point_precise_t* p, int n, uint32_t col, int w,
                     uint32_t casing, lv_opa_t opa = LV_OPA_COVER) {
  if (n < 2) return;
  lv_draw_line_dsc_t d;
  lineDsc(d, casing, w + CASE_W, caseOpa(casing, opa));
  lines(layer, p, n, d);
  lineDsc(d, col, w, opa);
  lines(layer, p, n, d);
}

// The dashes of a polyline, the pattern carried on across its bends; only
// those in the layer's clip. Counted from the start of each line, not stepped
// along it: a step can come out smaller than a float resolves, and never end;
// and a line reaching far off the screen costs only what's seen of it.
static void dashes(lv_layer_t* layer, const lv_point_precise_t* p, int n, const lv_draw_line_dsc_t& proto) {
  lv_draw_line_dsc_t d = proto;
  d.points = nullptr;
  d.point_cnt = 0;
  const lv_area_t& clip = layer->_clip_area;
  const double pad = d.width;
  double phase = 0;   // how far into the pattern (a dash, then a gap) the line starts
  for (int i = 1; i < n; i++) {
    const lv_point_precise_t a = p[i - 1], b = p[i];
    if (a.x == LV_DRAW_LINE_POINT_NONE || b.x == LV_DRAW_LINE_POINT_NONE) { phase = 0; continue; }
    const double dx = (double)b.x - a.x, dy = (double)b.y - a.y;
    const double len = sqrt(dx * dx + dy * dy);
    if (len < 0.5) continue;
    double s0 = 0, s1 = len;   // the part of it in the clip
    if (cutSpan(a.x, dx, clip.x1 - pad, clip.x2 + pad, len, s0, s1) && cutSpan(a.y, dy, clip.y1 - pad, clip.y2 + pad, len, s0, s1)) {
      const int32_t last = (int32_t)((s1 + phase) / (DASH + GAP));
      for (int32_t k = (int32_t)((s0 + phase) / (DASH + GAP)); k <= last; k++) {
        const double at = (double)k * (DASH + GAP) - phase;
        const double s = at > 0 ? at : 0, e = at + DASH < len ? at + DASH : len;
        if (e <= s) continue;
        d.p1.x = (lv_value_precise_t)lround(a.x + dx * s / len);
        d.p1.y = (lv_value_precise_t)lround(a.y + dy * s / len);
        d.p2.x = (lv_value_precise_t)lround(a.x + dx * e / len);
        d.p2.y = (lv_value_precise_t)lround(a.y + dy * e / len);
        lv_draw_line(layer, &d);
      }
    }
    phase = fmod(phase + len, DASH + GAP);
  }
}

// A dashed polyline, over dashes of its casing (`casing` 0: none).
static void dashedPolyline(lv_layer_t* layer, const lv_point_precise_t* p, int n, uint32_t col, int w,
                           uint32_t casing, lv_opa_t opa = LV_OPA_COVER) {
  if (n < 2) return;
  lv_draw_line_dsc_t d;
  if (casing) {
    lineDsc(d, casing, w + CASE_W, caseOpa(casing, opa));
    dashes(layer, p, n, d);
  }
  lineDsc(d, col, w, opa);
  dashes(layer, p, n, d);
}

// Points laid out for obj at screen origin (x0, y0), moved with it to where
// it is at its draw (a scroll, a slid page) -- the gaps (POINT_NONE) kept.
static void followObj(lv_obj_t* obj, lv_point_precise_t* p, int n, int32_t& x0, int32_t& y0) {
  lv_area_t a;
  lv_obj_get_coords(obj, &a);
  if (a.x1 == x0 && a.y1 == y0) return;
  for (int i = 0; i < n; i++) {
    if (p[i].x == LV_DRAW_LINE_POINT_NONE) continue;
    p[i].x += a.x1 - x0;
    p[i].y += a.y1 - y0;
  }
  x0 = a.x1; y0 = a.y1;
}

// A marker dot's look: the fill (bg_color) is the caller's.
static void dotDsc(lv_draw_rect_dsc_t& d, int ring = 2, lv_opa_t opa = LV_OPA_COVER) {
  lv_draw_rect_dsc_init(&d);
  d.radius = LV_RADIUS_CIRCLE;
  d.bg_opa = opa;
  d.border_color = lv_color_hex(RING);
  d.border_width = ring;
  d.border_opa = opa;
  d.outline_color = lv_color_hex(EDGE);
  d.outline_width = 1;
  d.outline_pad = 0;
  d.outline_opa = (lv_opa_t)(opa * EDGE_OPA / 255);
}

// An object as a marker dot: `fill` inside a white ring, a thin dark edge.
static void styleDot(lv_obj_t* o, int d, uint32_t fill, int ring) {
  lv_obj_set_size(o, d, d);
  lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(o, lv_color_hex(fill), 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_border_color(o, lv_color_hex(RING), 0);
  lv_obj_set_style_border_width(o, ring, 0);
  lv_obj_set_style_outline_color(o, lv_color_hex(EDGE), 0);
  lv_obj_set_style_outline_width(o, 1, 0);
  lv_obj_set_style_outline_pad(o, 0, 0);
  lv_obj_set_style_outline_opa(o, EDGE_OPA, 0);
}

// An object as a target ring: `col`, white round it.
static void styleRing(lv_obj_t* o, int d, uint32_t col, int w) {
  lv_obj_set_size(o, d, d);
  lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_border_color(o, lv_color_hex(col), 0);
  lv_obj_set_style_border_width(o, w, 0);
  lv_obj_set_style_outline_color(o, lv_color_hex(RING), 0);
  lv_obj_set_style_outline_width(o, 2, 0);
  lv_obj_set_style_outline_pad(o, 0, 0);
  lv_obj_set_style_outline_opa(o, LV_OPA_90, 0);
}

}  // namespace mapstyle
