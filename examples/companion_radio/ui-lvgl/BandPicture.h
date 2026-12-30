#pragma once
// A piece of the radio band as a picture: a plot, and its last seconds falling
// under it (SdrScreen.h's Spectrum, WideScreen.h's 2.4 GHz).
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp before SdrScreen.h.

#if HAS_SDR || HAS_WIDE_RX
#include <helpers/sdr/SweepPlan.h>   // UNSEEN
namespace bandpic {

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

// Both in one piece of memory, a picture each, there while their screen is.
struct Picture {
  static const int W = 320;
  int plot_h = 0, fall_h = 0;
  uint16_t* px = nullptr;
  float floor = -100, high = 40;       // the noise, and what the plot shows over it, dB
  lv_image_dsc_t plot_dsc, fall_dsc;
  lv_obj_t *plot = nullptr, *fall = nullptr;

  bool make(int plot_px, int fall_px) {
    if (px && plot_px == plot_h && fall_px == fall_h) return true;
    lv_free(px);
    plot_h = plot_px;
    fall_h = fall_px;
    px = (uint16_t*)lv_malloc(W * (plot_h + fall_h) * 2);
    if (!px) return false;
    heatMake();
    clear();
    gallery::dscInit(plot_dsc, px, W, plot_h);
    gallery::dscInit(fall_dsc, px + plot_h * W, W, fall_h);
    return true;
  }
  void showPlot(lv_obj_t* parent) { plot = lv_image_create(parent); lv_image_set_src(plot, &plot_dsc); }
  void showFall(lv_obj_t* parent) { fall = lv_image_create(parent); lv_image_set_src(fall, &fall_dsc); }
  void drop() {
    if (px) { lv_image_cache_drop(&plot_dsc); lv_image_cache_drop(&fall_dsc); }
    lv_free(px);
    px = nullptr;
    plot = fall = nullptr;
  }
  float unit(float db) const { const float v = (db - floor) / high; return v < 0 ? 0 : v > 1 ? 1 : v; }

  // `lit`: from this column to that one is what is heard, or chosen.
  void draw(const float* db, int lit_from, int lit_to, int mark) {
    const uint16_t bg = rgb(theme::BG), grid = rgb(theme::SURFACE), lit = rgb(theme::SURFACE_2), fill = rgb(theme::mix(theme::ACCENT, theme::BG, 28)), edge = rgb(theme::ACCENT), line = rgb(theme::TEXT);
    int last = -1;
    for (int x = 0; x < W; x++) {
      const int y = plot_h - 1 - (int)(unit(db[x]) * (plot_h - 4));
      const bool in = x >= lit_from && x <= lit_to;
      uint16_t* p = px + x;
      for (int r = 0; r < plot_h; r++, p += W) *p = r > y ? fill : in ? lit : r % 18 == 0 ? grid : bg;
      if (last < 0) last = y;
      for (int r = y < last ? y : last; r <= (y < last ? last : y); r++) px[r * W + x] = edge;   // joined up
      last = y;
    }
    if (mark >= 0 && mark < W) for (int r = 0; r < plot_h; r += 3) px[r * W + mark] = line;
    if (plot) lv_obj_invalidate(plot);
  }
  void add(const float* db) {
    uint16_t* f = px + plot_h * W;
    memmove(f + W, f, (fall_h - 1) * W * 2);
    for (int x = 0; x < W; x++) f[x] = s_heat[(int)(unit(db[x]) * 63)];
    if (fall) lv_obj_invalidate(fall);
  }
  void clear() {
    if (!px) return;
    const uint16_t bg = rgb(theme::BG);
    for (int i = plot_h * W; i < (plot_h + fall_h) * W; i++) px[i] = bg;
  }
  // The noise is where a fifth of the columns are under; the plot is 40 dB high,
  // more for a louder one.
  void range(const float* db, bool now) {
    uint16_t hist[160] = {};
    float top = -200;
    int seen = 0;
    for (int x = 0; x < W; x++) {
      if (db[x] <= sdr::UNSEEN) continue;
      seen++;
      hist[LV_CLAMP(0, (int)(db[x] + 150), 159)]++;
      if (db[x] > top) top = db[x];
    }
    if (!seen) return;
    int under = 0, b = 0;
    while (b < 159 && (under += hist[b]) < seen / 5) b++;
    const float lo = b - 150 - 4, most = top + 4 - lo > 40 ? top + 4 - lo : 40;
    floor += (lo - floor) * (now ? 1 : 0.08f);
    high += (most - high) * (now ? 1 : most > high ? 0.3f : 0.08f);
  }
};

}  // namespace bandpic
#endif
