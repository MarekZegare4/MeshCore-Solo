#pragma once
// Small filled shapes with their corners where they are, not on whole pixels:
// LVGL's triangle rounds each of them, so an arrow eight pixels long had
// another shape at every angle. A mask with exact edges is made here, and
// LVGL colours it as it does a letter.
//
// The masks are kept: a shape at the same angle isn't made again.
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp after Theme.h.

namespace shape {

struct P { float x, y; };
static const int SIDE = 36, SLOTS = 96, CORNERS = 5;   // the largest, px; more than any screen shows at once

struct Mask {
  uint32_t key, used;
  lv_image_dsc_t img;
  uint8_t a[SIDE * SIDE];
};
static PSRAM_BSS Mask s_masks[SLOTS];
static uint32_t s_uses = 0;

// How much of each pixel is inside: eight lines to a pixel, on each the exact
// part of it.
static void make(uint8_t* out, const P* p, int n) {
  const int LINES = 8;
  for (int y = 0; y < SIDE; y++) {
    float sum[SIDE] = {};
    for (int k = 0; k < LINES; k++) {
      const float at = y + (k + 0.5f) / LINES;
      float x[CORNERS + 1];
      int m = 0;
      for (int i = 0; i < n; i++) {
        const P &a = p[i], &b = p[(i + 1) % n];
        if ((a.y <= at) != (b.y <= at)) {
          const float v = a.x + (at - a.y) * (b.x - a.x) / (b.y - a.y);
          int j = m++;
          for (; j > 0 && x[j - 1] > v; j--) x[j] = x[j - 1];
          x[j] = v;
        }
      }
      for (int i = 0; i + 1 < m; i += 2) {
        const float l = LV_MAX(x[i], 0), r = LV_MIN(x[i + 1], SIDE);
        for (int c = (int)l; c < r; c++) sum[c] += LV_MIN(r, c + 1) - LV_MAX(l, c);
      }
    }
    for (int c = 0; c < SIDE; c++) out[y * SIDE + c] = (uint8_t)LV_MIN(255, (int)(sum[c] * (255.0f / LINES) + 0.5f));
  }
}

// `p`: up to CORNERS of them, in order round it; a pixel's middle is at a whole number.
static void fill(lv_layer_t* layer, const P* p, int n, uint32_t col, lv_opa_t opa = LV_OPA_COVER) {
  float x0 = p[0].x, y0 = p[0].y, x1 = x0, y1 = y0;
  for (int i = 1; i < n; i++) { x0 = LV_MIN(x0, p[i].x); x1 = LV_MAX(x1, p[i].x); y0 = LV_MIN(y0, p[i].y); y1 = LV_MAX(y1, p[i].y); }
  if (n > CORNERS || x1 - x0 > SIDE - 2 || y1 - y0 > SIDE - 2) { LV_ASSERT_MSG(false, "shape too large"); return; }
  const int left = (int)floorf(x0 + 0.5f), top = (int)floorf(y0 + 0.5f);
  P q[CORNERS];
  uint32_t key = 2166136261u;
  for (int i = 0; i < n; i++) {   // to an eighth of a pixel: the eye can't tell, and they come round again
    const int x = (int)lroundf((p[i].x + 0.5f - left) * 8), y = (int)lroundf((p[i].y + 0.5f - top) * 8);
    q[i] = { x / 8.0f, y / 8.0f };
    key = (key ^ (uint32_t)(x + 64)) * 16777619u;
    key = (key ^ (uint32_t)(y + 64)) * 16777619u;
  }
  key |= 1;
  Mask* m = &s_masks[0];
  for (Mask& k : s_masks) {
    if (k.key == key) { m = &k; break; }
    if (k.used < m->used) m = &k;
  }
  if (m->key != key) {
    m->key = key;
    m->img.header.magic = LV_IMAGE_HEADER_MAGIC;
    m->img.header.cf = LV_COLOR_FORMAT_A8;
    m->img.header.w = m->img.header.h = m->img.header.stride = SIDE;
    m->img.data = m->a;
    m->img.data_size = sizeof(m->a);
    make(m->a, q, n);
  }
  m->used = ++s_uses;
  lv_draw_image_dsc_t d;
  lv_draw_image_dsc_init(&d);
  d.src = &m->img;
  d.recolor = lv_color_hex(col);
  d.recolor_opa = LV_OPA_COVER;
  d.opa = opa;
  const lv_area_t a = { left, top, left + SIDE - 1, top + SIDE - 1 };
  lv_draw_image(layer, &d, &a);
}

// An arrowhead round (x, y), pointing `deg` from up: `len` to its tip, `back`
// to its foot, `half` to each side.
static void arrow(lv_layer_t* layer, float x, float y, float deg, float len, float back, float half, uint32_t col, lv_opa_t opa = LV_OPA_COVER) {
  const float s = sinf(deg * (float)M_PI / 180), c = cosf(deg * (float)M_PI / 180);
  const P p[3] = { { x + s * len, y - c * len }, { x - s * back + c * half, y + c * back + s * half }, { x - s * back - c * half, y + c * back - s * half } };
  fill(layer, p, 3, col, opa);
}

}  // namespace shape
