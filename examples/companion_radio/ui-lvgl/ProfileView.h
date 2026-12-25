#pragma once
#include "../TextFit.h"
// A trail's height profile (ui-core/TrailProfile.h) as a chart (Chart.h):
// the height over the distance, the climb and the highest and lowest points
// over it. In the live trail's Map tools section and
// a saved trail's popup. ui-new draws the same on e-ink and the OLED
// (TrailScreen.h).
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp before NavMap.h.

namespace profileview {

static PSRAM_BSS trailprofile::Sampler s_prof;   // what the chart on screen shows
static PSRAM_BSS chart::Chart s_chart;
static char s_under[3][12];

static bool s_imp = false;   // feet and miles

static void distText(float m, char* out, size_t n) { geo::fmtDist(out, (int)n, m / 1000.0f, s_imp, true); }
static int height(float m) { return (int)lroundf(s_imp ? m * 3.28084f : m); }
static const char* unit() { return s_imp ? "ft" : "m"; }

}  // namespace profileview

// The chart, `h` tall, into `parent`, for what s_prof holds; nothing when
// the trail has no heights. Returns the chart, or null.
static lv_obj_t* profileChart(lv_obj_t* parent, int h, bool imperial) {
  using namespace profileview;
  s_imp = imperial;
  if (!s_prof.st.any || s_prof.n < 2) return nullptr;
  chart::Chart& c = s_chart;
  c = chart::Chart();
  const float total = s_prof.total > 0 ? s_prof.total : 1.0f;
  c.n = s_prof.n;
  c.spaced = true;
  for (int i = 0; i < c.n; i++) {
    c.v[i] = (int16_t)height(s_prof.alt[i]);
    c.x[i] = (uint16_t)lroundf(s_prof.dist[i] / total * 10000);
  }
  c.min_span = height(20);
  c.axis = [](int v, int, char* o, size_t n) { snprintf(o, n, "%d %s", v, unit()); };
  c.value = [](const chart::Chart& ch, int i, char* o, size_t n) { snprintf(o, n, "%d %s", ch.v[i], unit()); };
  c.where = [](const chart::Chart&, int i, char* o, size_t n) { distText(s_prof.dist[i], o, n); };
  distText(0, s_under[0], sizeof(s_under[0]));
  distText(total / 2, s_under[1], sizeof(s_under[1]));
  distText(total, s_under[2], sizeof(s_under[2]));
  for (int j = 0; j < 3; j++) c.under[j] = s_under[j];
  const int lh = lv_font_get_line_height(THEME_FONT_SMALL);
  c.top = lh + 2;   // the caption
  lv_obj_t* box = lv_obj_create(parent);
  styleSurface(box, theme::SURFACE);
  lv_obj_set_scrollable(box, false);
  lv_obj_set_clickable(box, false);
  fillWidth(box);
  lv_obj_set_height(box, h);
  lv_obj_set_style_radius(box, theme::RADIUS_SM, 0);
  lv_obj_set_style_pad_all(box, 6, 0);
  lv_obj_t* o = chart::create(box, c, h - 12);
  char t[96];
  textfit::fmt(t, sizeof(t), TR("Climb %d %s  -  highest %d %s  -  lowest %d %s"), height(s_prof.st.gain), unit(), height(s_prof.st.hi), unit(),
           height(s_prof.st.lo), unit());
  lv_obj_t* cap = label(o, t, THEME_FONT_SMALL, theme::TEXT_MUTED);
  lv_label_set_long_mode(cap, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_size(cap, LV_PCT(100), lh);
  lv_obj_align(cap, LV_ALIGN_TOP_LEFT, 0, 0);
  return box;
}
