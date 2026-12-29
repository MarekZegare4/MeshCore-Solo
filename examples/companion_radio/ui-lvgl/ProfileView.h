#pragma once
#include "../TextFit.h"
// A trail's height profile (ui-core/TrailProfile.h) as a chart (Chart.h):
// the height over the distance, a strip along its foot showing where there was
// signal; and a trail's summary (trailFacts()), its numbers over that chart. ui-new draws the same on e-ink and the
// OLED (TrailScreen.h).
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp before NavMap.h.

namespace navmap {
static void fmtDuration(char* b, int n, uint32_t secs) {
  if (secs >= 3600) snprintf(b, n, "%luh%02lu", (unsigned long)(secs / 3600), (unsigned long)(secs % 3600 / 60));
  else snprintf(b, n, "%lum", (unsigned long)((secs + 59) / 60));
}
}

namespace profileview {

static PSRAM_BSS trailprofile::Sampler s_prof;   // what the chart on screen shows
static PSRAM_BSS chart::Chart s_chart;
static char s_under[3][12];

static bool s_imp = false;   // feet and miles

static void distText(float m, char* out, size_t n) { geo::fmtDist(out, (int)n, m / 1000.0f, s_imp, true); }
static int height(float m) { return (int)lroundf(s_imp ? m * 3.28084f : m); }
static const char* unit() { return s_imp ? "ft" : "m"; }

// Where there was signal along the way: a track, green there.
static void drawSignal(lv_layer_t* layer, const lv_area_t& a) {
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  d.radius = LV_RADIUS_CIRCLE;
  d.bg_color = lv_color_hex(theme::mix(theme::TEXT_MUTED, theme::SURFACE, 30));
  lv_draw_rect(layer, &d, &a);
  d.bg_color = lv_color_hex(theme::OK);
  const float w = (float)(a.x2 - a.x1), total = s_prof.total > 0 ? s_prof.total : 1.0f;
  for (int i = 0; i < s_prof.runs; i += 2) {
    const float end = i + 1 < s_prof.runs ? s_prof.run[i + 1] : total;
    const lv_area_t r = { a.x1 + (int32_t)(s_prof.run[i] / total * w), a.y1, a.x1 + (int32_t)(end / total * w), a.y2 };
    lv_draw_rect(layer, &d, &r);
  }
}
static const int STRIP = 5;

}  // namespace profileview

// The chart, `h` tall, into `parent`, for what s_prof holds; nothing when
// the trail has no heights. Returns the chart, or null.
// `summary`: the signal told over it and along its foot, not the climb.
static void profileChart(lv_obj_t* parent, int h, bool imperial) {
  using namespace profileview;
  s_imp = imperial;
  const bool heights = s_prof.st.any && s_prof.n > 1, sig = s_prof.looked > 0;
  if (!heights && !sig) return;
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
  if (!heights) h = 12 + lh + 4 + STRIP;   // the signal alone
  lv_obj_set_height(box, h);
  lv_obj_set_style_radius(box, theme::RADIUS_SM, 0);
  lv_obj_set_style_pad_all(box, 6, 0);
  if (sig && heights) { c.strip_h = STRIP + 3; c.strip = drawSignal; }
  lv_obj_t* o = heights ? chart::create(box, c, h - 12) : box;
  if (!heights) {
    lv_obj_t* s = lv_obj_create(box);
    lv_obj_remove_style_all(s);
    lv_obj_set_clickable(s, false);
    lv_obj_set_size(s, LV_PCT(100), STRIP);
    lv_obj_align(s, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    lv_obj_add_event_cb(s, [](lv_event_t* e) {
      lv_area_t a;
      lv_obj_get_coords(lv_event_get_target_obj(e), &a);
      drawSignal(lv_event_get_layer(e), a);
    }, LV_EVENT_DRAW_MAIN_END, NULL);
  }
  char t[64];
  char m[12];
  if (sig) {
    geo::fmtDist(m, sizeof(m), s_prof.signal / 1000.0f, imperial, true);
    textfit::fmt(t, sizeof(t), TR("Signal %s (%d%%)"), m, s_prof.signalPct());
    lv_obj_align(label(o, t, THEME_FONT_SMALL, theme::OK), LV_ALIGN_TOP_LEFT, 0, 0);
  }
  if (heights) {
    textfit::fmt(t, sizeof(t), TR("Highest %d %s"), height(s_prof.st.hi), unit());
    lv_obj_align(label(o, t, THEME_FONT_SMALL, theme::TEXT_MUTED), LV_ALIGN_TOP_RIGHT, 0, 0);
  }
}

// A card of a few numbers side by side, each over its name.
static lv_obj_t* numbersCard(lv_obj_t* parent) {
  lv_obj_t* c = infoCard(parent);
  lv_obj_set_flex_flow(c, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_all(c, 5, 0);
  return c;
}
static void numberCell(lv_obj_t* card, const char* name, const char* value, uint32_t col = theme::TEXT) {
  lv_obj_t* b = flexBox(card, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(b, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_width(b, 1);
  lv_obj_set_flex_grow(b, 1);
  label(b, value, THEME_FONT_BODY, col);
  lv_obj_t* k = label(b, name, THEME_FONT_SMALL, theme::TEXT_MUTED);
  lv_label_set_long_mode(k, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_style_max_width(k, LV_PCT(100), 0);
}

// What the trail in s_prof came to, `secs` recorded: its length, the time and
// how much of it in motion, the climb (the average speed where no heights are
// known), then the chart.
static void trailFacts(lv_obj_t* parent, uint32_t secs, bool imperial) {
  using namespace profileview;
  char t[16];
  lv_obj_t* c = numbersCard(parent);
  geo::fmtDist(t, sizeof(t), s_prof.total / 1000.0f, imperial, true);
  numberCell(c, TR("Distance"), t, theme::VALUE);
  navmap::fmtDuration(t, sizeof(t), secs);
  numberCell(c, TR("Time"), t);
  navmap::fmtDuration(t, sizeof(t), s_prof.moving < secs ? (uint32_t)s_prof.moving : secs);   // a clock set on the way
  numberCell(c, TR("In motion"), t);
  if (s_prof.st.any) {
    geo::fmtHeight(t, sizeof(t), s_prof.st.gain, imperial);
    numberCell(c, TR("Climb"), t);
  } else {
    snprintf(t, sizeof(t), imperial ? "%.1f mph" : "%.1f km/h", s_prof.speed() * (imperial ? 0.621371f : 1.0f));
    numberCell(c, TR("Average"), t);
  }
  // What is left of the popup (POP_FIT), so that nothing of it scrolls.
  layoutNow(parent);
  const int32_t left = lv_obj_get_style_max_height(parent, LV_PART_MAIN) - lv_obj_get_height(parent) - lv_obj_get_style_pad_row(parent, LV_PART_MAIN);
  profileChart(parent, LV_CLAMP(60, left, 101), imperial);
}
