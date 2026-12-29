#pragma once
// The map turned so that the way you face is up ("heading up"). The view is
// still laid out north up -- s_left / s_top are its top-left as ever -- and
// then turned about the middle of what shows of it: to() takes a point of the
// layout to where it is on the screen, from() a point of the screen back.
// Dots, names and lines are placed through to(), so names stay upright; the
// tiles are sampled straight into the draw buffer (draw()): the nearest pixel
// while the map moves, between the four nearest once it rests (mapTurnTick()).
//
// Single-TU fragment: included by ui-lvgl/MapScreen.h, after TileCache.h.

namespace mapview {
namespace turn {

static float s_deg = 0;             // what is up, degrees from north; 0: north
static float s_c = 1, s_s = 0;      // its cosine and sine
static float s_px = 0, s_py = 0;    // the middle it turns about, view px
static bool  s_want = false;        // Map tools > Heading up (kept: lvport::headingUp())
static bool  s_moving = false;      // turning now
static bool  s_rough = false;       // drawn for speed: the map moves
static uint32_t s_ms = 0;           // when it last turned (UITask::cpuNeeded())

static bool on() { return s_deg != 0; }
static void set(float deg) {
  s_deg = deg;
  s_c = deg ? cosf(deg * (float)M_PI / 180) : 1;
  s_s = deg ? sinf(deg * (float)M_PI / 180) : 0;
}
template <typename T> static void to(T& x, T& y) {
  if (!on()) return;
  const T dx = x - s_px, dy = y - s_py;
  x = s_px + dx * s_c + dy * s_s;
  y = s_py - dx * s_s + dy * s_c;
}
// A way on the screen as one on the layout; from(): a point.
template <typename T> static void back(T& dx, T& dy) {
  const T x = dx, y = dy;
  dx = x * s_c - y * s_s;
  dy = x * s_s + y * s_c;
}
template <typename T> static void from(T& x, T& y) {
  if (!on()) return;
  x -= s_px; y -= s_py;
  back(x, y);
  x += s_px; y += s_py;
}

// The part of the layout a w x h view shows: its box, layout px.
struct Box { double x0, y0, x1, y1; };
static Box box(int w, int h) {
  if (!on()) return { 0, 0, (double)w, (double)h };
  Box b = { 1e9, 1e9, -1e9, -1e9 };
  for (int i = 0; i < 4; i++) {
    double x = i & 1 ? w : 0, y = i & 2 ? h : 0;
    from(x, y);
    b.x0 = fmin(b.x0, x); b.x1 = fmax(b.x1, x);
    b.y0 = fmin(b.y0, y); b.y1 = fmax(b.y1, y);
  }
  return b;
}
// The tiles that box touches, first and last.
struct Span { int x0, y0, x1, y1; };
static Span span(double left, double top, const Box& b) {
  return { (int)floor((left + b.x0) / TILE_PX), (int)floor((top + b.y0) / TILE_PX),
           (int)ceil((left + b.x1) / TILE_PX) - 1, (int)ceil((top + b.y1) / TILE_PX) - 1 };
}
// Does any of the tile laid out at (px, py) show?
static bool shows(double px, double py, int w, int h) {
  const Box b = box(w, h);
  if (px >= b.x1 || py >= b.y1 || px + TILE_PX <= b.x0 || py + TILE_PX <= b.y0) return false;
  if (!on()) return true;
  double x = px + TILE_PX / 2, y = py + TILE_PX / 2;
  to(x, y);
  const double r = TILE_PX / 2 * (fabsf(s_c) + fabsf(s_s));
  return x + r > 0 && y + r > 0 && x - r < w && y - r < h;
}

// ── The tiles ──

static const int SIDE = 4;   // tiles across at most: the view's diagonal is under 2 of them
struct Tile { const TileCache::Slot* s; uint8_t k, mx, my; };   // k levels coarser: part (mx, my) of it
static Tile s_tiles[SIDE * SIDE];
static double s_u0 = 0, s_v0 = 0;   // the first one's place, layout px
static lv_obj_t* s_obj = nullptr;

__attribute__((always_inline)) static inline uint32_t spread(uint16_t v, bool swapped) {
  const uint32_t c = swapped ? __builtin_bswap16(v) : v;
  return (c | (c << 16)) & 0x07E0F81F;
}
__attribute__((always_inline)) static inline uint32_t mix(uint32_t a, uint32_t b, uint32_t f) {   // f: 0..31
  return (a + (((b - a) * f) >> 5)) & 0x07E0F81F;
}

// `n` pixels of one tile from (u, v), 16.16 in pixels of the map's zoom: the
// tile's own are 2^k of them.
__attribute__((optimize("O2"))) static void run(uint16_t* d, int n, const uint16_t* px, int32_t u, int32_t v, int32_t du, int32_t dv, int k, bool swapped) {
  for (; n > 0; n--, u += du, v += dv) {
    const int32_t tu = u >> k, tv = v >> k;
    const int x = tu >> 16, y = tv >> 16;
    const uint16_t* p = px + y * TILE_PX + x;
    const int r = x < TILE_PX - 1 ? 1 : 0, b = y < TILE_PX - 1 ? TILE_PX : 0;   // the edge's own pixel past it
    const uint32_t fx = (tu >> 11) & 31, fy = (tv >> 11) & 31;
    const uint32_t c = mix(mix(spread(p[0], swapped), spread(p[r], swapped), fx),
                           mix(spread(p[b], swapped), spread(p[b + r], swapped), fx), fy);
    const uint16_t o = (uint16_t)(c | (c >> 16));
    *d++ = swapped ? __builtin_bswap16(o) : o;
  }
}

// The same, the nearest pixel: about a quarter of the time.
__attribute__((optimize("O2"))) static void runRough(uint16_t* d, int n, const uint16_t* px, int32_t u, int32_t v, int32_t du, int32_t dv, int k) {
  const int sh = 16 + k;
  static_assert(TILE_PX == 256, "a row is << 8");
  for (; n > 0; n--, u += du, v += dv) *d++ = px[((v >> sh) << 8) + (u >> sh)];
}

// LV_EVENT_DRAW_MAIN of the tiles' object. Along a row of the screen the place
// on the map moves by the same step; where the row leaves one tile for the next
// is worked out, not looked for pixel by pixel.
__attribute__((optimize("O2"))) static void draw(lv_event_t* e) {
  if (!on()) return;
  fastline::Target t;
  if (!fastline::begin(lv_event_get_layer(e), t)) return;
  lv_area_t a;
  lv_obj_get_coords(lv_event_get_target_obj(e), &a);
  lv_area_t c;
  if (!lv_area_intersect(&c, &a, &t.clip)) return;
  const int32_t du = (int32_t)lroundf(s_c * 65536), dv = (int32_t)lroundf(s_s * 65536);
  static const int32_t ONE = TILE_PX << 16, ALL = SIDE * ONE;
  const double mid = s_rough ? 0 : 0.5;   // between pixels: from their middles
  double x0 = 0.5, y0 = 0.5;
  from(x0, y0);
  const int32_t u0 = (int32_t)((x0 - mid - s_u0) * 65536), v0 = (int32_t)((y0 - mid - s_v0) * 65536);
  // In columns: near a quarter turn a row of the screen walks down the tile, a
  // line of the PSRAM's cache a pixel, and all of it at once is more than the
  // cache keeps for the next row.
  static const int32_t COL = 32;
  for (int32_t cx = c.x1; cx <= c.x2; cx += COL) {
    const int32_t wide = LV_MIN(COL, c.x2 - cx + 1);
    for (int32_t y = c.y1; y <= c.y2; y++) {
      const int32_t X = cx - a.x1, Y = y - a.y1;
      int32_t u = u0 + X * du - Y * dv, v = v0 + X * dv + Y * du;
      uint16_t* d = (uint16_t*)(t.data + (y - t.buf.y1) * t.stride) + (cx - t.buf.x1);
      for (int32_t left = wide; left > 0; ) {
        // How far this tile goes on: to the nearer of the two edges ahead.
        const int32_t tu = u & (ONE - 1), tv = v & (ONE - 1);
        const int32_t eu = tu + du * left, ev = tv + dv * left;
        int32_t n = left;
        if (eu < 0 || ev < 0 || eu >= ONE || ev >= ONE) {
          if (du > 0) n = LV_MIN(n, (ONE - 1 - tu) / du + 1); else if (du < 0) n = LV_MIN(n, tu / -du + 1);
          if (dv > 0) n = LV_MIN(n, (ONE - 1 - tv) / dv + 1); else if (dv < 0) n = LV_MIN(n, tv / -dv + 1);
        }
        if (u >= 0 && v >= 0 && u < ALL && v < ALL) {
          const Tile& tl = s_tiles[(v / ONE) * SIDE + u / ONE];
          if (tl.s && tl.s->px && s_rough) runRough(d, n, tl.s->px, tl.mx * ONE + tu, tl.my * ONE + tv, du, dv, tl.k);
          else if (tl.s && tl.s->px) run(d, n, tl.s->px, tl.mx * ONE + tu, tl.my * ONE + tv, du, dv, tl.k, t.swapped);
        }
        d += n; left -= n; u += du * n; v += dv * n;
      }
    }
  }
}

}  // namespace turn

// What stands along the map's edges, for the names to keep clear of (view px;
// `bottom`: a bar's height there). Returns how many.
struct Edge { int16_t x1, y1, x2, y2; };
static int edges(Edge* e, int w, int h, int bottom) {
  const int16_t W = (int16_t)w, H = (int16_t)(h - bottom);
  int n = 0;
  if (keysUi()) {
    if (turn::s_want) e[n++] = { (int16_t)(W - 44), 0, W, 44 };         // north
  } else {
    e[n++] = { 0, 0, 50, 144 };                                         // button columns
    e[n++] = { (int16_t)(W - 50), 0, W, 144 };
    e[n++] = { (int16_t)(W - 50), (int16_t)(H - 50), W, (int16_t)h };   // centre button
  }
  e[n++] = { 0, 0, W, 36 };                                             // the going pills
  e[n++] = { 0, (int16_t)(H - 34), 180, (int16_t)h };                   // credit / scale
  if (bottom) e[n++] = { 0, H, W, (int16_t)h };
  return n;
}
}  // namespace mapview
