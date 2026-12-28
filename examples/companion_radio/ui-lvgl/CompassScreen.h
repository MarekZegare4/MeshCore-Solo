#pragma once
// Home > Compass -- ui-new's Tools > Compass, from the same state
// (ui-core/CompassView.h): the heading (a calibrated compass's, else the
// course walked) on a dial that turns so it's up under a fixed pointer, the
// degrees and cardinal beside it. Without a heading the dial greys out and a
// hint says why. With somewhere to go (the next bend of a route or Track back,
// else the Locator target) a dot on the ring marks its bearing, a green arc
// runs to it from the pointer -- turn until it's under it -- and a card says
// how far to turn and how far it is. Underneath: where the heading comes from.
//
// With a magnetometer (HAS_COMPASS) the title bar has its calibration
// (CompassCal.h).
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp after DiagScreen.h.

#include "../ui-core/CompassView.h"

namespace compassview {

static lv_obj_t* s_dial = nullptr;
static lv_obj_t* s_deg = nullptr;
static lv_obj_t* s_degsign = nullptr;
static lv_obj_t* s_card = nullptr;
static lv_obj_t* s_goal_box = nullptr;
static lv_obj_t* s_turn = nullptr;
static lv_obj_t* s_dist = nullptr;
static lv_obj_t* s_hint = nullptr;
static int s_heading = 0;
static bool s_have = false;
static int s_turn_deg = 0;
static bool s_goal = false;
static const int DIAL = 176;

}  // namespace compassview

static void onOpenCompass(lv_event_t* e) { (void)e; s_ui->showCompass(); }

// The dial, drawn over its round background: ticks every 10 degrees (longer
// every 30, longest at the cardinals), N / E / S / W and the 30-degree
// numbers, all turned by the heading; the arc to the goal and its dot; the
// fixed pointer at the top.
static void onCompassDraw(lv_event_t* e) {
  using namespace compassview;
  lv_obj_t* o = (lv_obj_t*)lv_event_get_target(e);
  lv_layer_t* layer = lv_event_get_layer(e);
  lv_area_t a;
  lv_obj_get_coords(o, &a);
  float cx = (a.x1 + a.x2) / 2.0f, cy = (a.y1 + a.y2) / 2.0f;
  float r = DIAL / 2.0f - 14;   // the ring; the pointer sits outside it
  const float arc_r = r + 7;    // the arc to the goal, between the ring and the dial's edge
  uint32_t ink = s_have ? theme::TEXT : theme::TEXT_MUTED;
  static const char* LBL[12] = { "N", "30", "60", "E", "120", "150", "S", "210", "240", "W", "300", "330" };

  lv_draw_line_dsc_t ld;
  lv_draw_line_dsc_init(&ld);
  lv_draw_label_dsc_t td;
  lv_draw_label_dsc_init(&td);
  td.align = LV_TEXT_ALIGN_CENTER;
  for (int deg = 0; deg < 360; deg += 10) {
    float ang = (deg - s_heading) * (float)M_PI / 180.0f;
    float sx = sinf(ang), sy = -cosf(ang);
    bool card = deg % 90 == 0, major = deg % 30 == 0;
    float len = card ? 12 : major ? 9 : 5;
    ld.width = card ? 3 : major ? 2 : 1;
    ld.color = lv_color_hex(ink);
    ld.p1.x = cx + sx * r;         ld.p1.y = cy + sy * r;
    ld.p2.x = cx + sx * (r - len); ld.p2.y = cy + sy * (r - len);
    lv_draw_line(layer, &ld);
    if (!major) continue;
    td.text = LBL[deg / 30];
    td.font = card ? THEME_FONT_LARGE : THEME_FONT_SMALL;
    td.color = lv_color_hex(deg == 0 && s_have ? theme::FAIL : card ? ink : theme::TEXT_MUTED);
    float lr = r - (card ? 26 : 22);
    int32_t h = lv_font_get_line_height(td.font);
    int32_t px = (int32_t)(cx + sx * lr), py = (int32_t)(cy + sy * lr);
    lv_area_t la = { px - 20, py - h / 2, px + 20, py + h / 2 };
    lv_draw_label(layer, &td, &la);
  }

  // The goal: an arc from the pointer round to it, a dot at its end.
  if (s_have && s_goal) {
    if (s_turn_deg <= -2 || s_turn_deg >= 2) {
      lv_draw_arc_dsc_t ad;
      lv_draw_arc_dsc_init(&ad);
      ad.color = lv_color_hex(theme::OK);
      ad.width = 4;
      ad.rounded = 1;
      ad.center.x = (int32_t)cx;
      ad.center.y = (int32_t)cy;
      ad.radius = (uint16_t)arc_r;
      ad.start_angle = s_turn_deg > 0 ? 270 : 270 + s_turn_deg;   // LVGL: 0 at three o'clock, clockwise
      ad.end_angle = s_turn_deg > 0 ? 270 + s_turn_deg : 270;
      lv_draw_arc(layer, &ad);
    }
    float ang = s_turn_deg * (float)M_PI / 180.0f;
    int32_t gx = (int32_t)(cx + sinf(ang) * arc_r), gy = (int32_t)(cy - cosf(ang) * arc_r);
    lv_draw_rect_dsc_t rd;
    lv_draw_rect_dsc_init(&rd);
    rd.radius = LV_RADIUS_CIRCLE;
    rd.bg_color = lv_color_hex(theme::OK);
    rd.border_color = lv_color_hex(theme::BG);
    rd.border_width = 2;
    lv_area_t ga = { gx - 8, gy - 8, gx + 8, gy + 8 };
    lv_draw_rect(layer, &rd, &ga);
  }

  // You, in the middle, facing up the dial.
  if (s_have) {
    lv_draw_triangle_dsc_t me;
    lv_draw_triangle_dsc_init(&me);
    me.color = lv_color_hex(theme::ACCENT);
    me.opa = LV_OPA_COVER;
    me.p[0].x = cx;      me.p[0].y = cy - 16;
    me.p[1].x = cx - 11; me.p[1].y = cy + 12;
    me.p[2].x = cx;      me.p[2].y = cy + 5;
    lv_draw_triangle(layer, &me);
    me.p[1].x = cx + 11;
    lv_draw_triangle(layer, &me);
  }

  // Fixed pointer: points down at the ring, the heading always under it.
  lv_draw_triangle_dsc_t tri;
  lv_draw_triangle_dsc_init(&tri);
  tri.color = lv_color_hex(theme::ACCENT);
  tri.opa = LV_OPA_COVER;
  tri.p[0].x = cx - 8; tri.p[0].y = cy - r - 12;
  tri.p[1].x = cx + 8; tri.p[1].y = cy - r - 12;
  tri.p[2].x = cx;     tri.p[2].y = cy - r + 2;
  lv_draw_triangle(layer, &tri);
}

void UITask::showCompass() {
  _screen = SCR_COMPASS;
  buildCompass();
}

void UITask::buildCompass() {
  using namespace compassview;
  lv_obj_t* body = newScreen(TR("Compass"), true);
#if HAS_COMPASS
  if (_header && _core->compass.present()) headerButton(_header, i18n::Join(LV_SYMBOL_REFRESH " ", TR("Calibrate")), compasscal::onStart, 0, NULL);
#endif
  lv_obj_set_flex_flow(body, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(body, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_scrollable(body, false);

  s_dial = lv_obj_create(body);
  styleSurface(s_dial, theme::SURFACE);
  lv_obj_set_scrollable(s_dial, false);
  lv_obj_set_size(s_dial, DIAL, DIAL);
  lv_obj_set_style_radius(s_dial, LV_RADIUS_CIRCLE, 0);
  lv_obj_add_event_cb(s_dial, onCompassDraw, LV_EVENT_DRAW_MAIN_END, NULL);

  lv_obj_t* col = lv_obj_create(body);
  lv_obj_remove_style_all(col);
  lv_obj_set_size(col, 120, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(col, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(col, 2, 0);
  lv_obj_t* num = lv_obj_create(col);   // "044" + a raised degree sign (ui_font_40 is digits only)
  lv_obj_remove_style_all(num);
  lv_obj_set_size(num, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(num, LV_FLEX_FLOW_ROW);
  s_deg = label(num, "", THEME_FONT_CLOCK, theme::TEXT);
  s_degsign = label(num, "", THEME_FONT_LARGE, theme::TEXT);
  s_card = label(col, "", THEME_FONT_LARGE, theme::ACCENT);

  // The goal's card: the turn, then how far.
  s_goal_box = lv_obj_create(col);
  styleSurface(s_goal_box, theme::SURFACE);
  lv_obj_set_style_radius(s_goal_box, 10, 0);
  lv_obj_set_style_pad_ver(s_goal_box, 6, 0);
  lv_obj_set_style_pad_hor(s_goal_box, 4, 0);
  lv_obj_set_style_margin_top(s_goal_box, 6, 0);
  lv_obj_set_size(s_goal_box, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_scrollable(s_goal_box, false);
  lv_obj_set_flex_flow(s_goal_box, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(s_goal_box, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(s_goal_box, 2, 0);
  s_turn = label(s_goal_box, "", THEME_FONT_TITLE, theme::OK);
  s_dist = label(s_goal_box, "", THEME_FONT_SMALL, theme::TEXT_MUTED);

  s_hint = noteLabel(col, "");
  lv_obj_set_style_text_align(s_hint, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_margin_top(s_hint, 4, 0);
  refreshCompass();
}

// From pollScreen(): once a second, with a magnetometer ten times.
void UITask::refreshCompass() {
  using namespace compassview;
  if (_screen != SCR_COMPASS || !s_dial) return;
  const State st = read(*_core);
  const bool have = st.status == compassview::OK;
  if (have != s_have || (have && st.heading != s_heading) || st.goal != s_goal || st.turn != s_turn_deg) {
    s_have = have;
    s_goal = st.goal;
    s_turn_deg = st.turn;
    if (have) s_heading = st.heading;
    lv_obj_invalidate(s_dial);
  }
  char dist[12] = "";
  if (st.goal) geo::fmtDist(dist, sizeof(dist), st.goal_km, _prefs->units_imperial, true);
  if (have) {
    setTextFmt(s_deg, "%03d", st.heading);
    setText(s_degsign, "\xC2\xB0");
    setText(s_card, geo::bearingCardinal(st.heading));
    setText(s_hint, sourceText(st));
    if (st.goal) {
      char t[24];
      turnText(t, sizeof(t), st);
      setText(s_turn, t);
      setTextFmt(s_dist, TR("Target  %s"), dist);
    }
  } else {
    setText(s_deg, "");
    setText(s_degsign, "");
    setText(s_card, "--");
    setText(s_hint, st.status == compassview::GPS_OFF ? TR("GPS is off - turn it on in Settings") : statusText(st.status));
    if (st.goal) {   // standing still: where it lies
      setTextFmt(s_turn, "%d\xC2\xB0 %s", st.goal_deg, geo::bearingCardinal(st.goal_deg));
      setTextFmt(s_dist, TR("Target  %s"), dist);
    }
  }
  if (st.goal) lv_obj_remove_flag(s_goal_box, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(s_goal_box, LV_OBJ_FLAG_HIDDEN);
}
