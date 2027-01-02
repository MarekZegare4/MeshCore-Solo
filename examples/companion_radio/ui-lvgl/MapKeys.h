#pragma once
// The map worked with keys (keysUi(), Board.h): the arrows move it under a
// cross in its middle, and OK opens a wheel laid out as the arrows are, where a
// touch map has its buttons:
//
//   Up / Down   closer / further out (the wheel stays)
//   Left        to where you are; there already: heading up / north up
//   Right       Map tools; with a bar along the bottom (a route being picked,
//               an area to download) the frame goes to the bar's buttons
//   OK          what the cross stands on, else the list of places
//
// OK held on the map: that spot, as a finger held on it. While a route is
// picked OK alone takes the repeater under the cross. While the corners of an
// area are, OK alone is the corner under it, and held it opens the wheel.
//
// A saved trail, a route or an area shown on the map (mapPreviewCard()): Right is
// the whole of it again, OK in the wheel or held on the map what can be done
// with it (Options.h).
//
// The wheel is alone on the map: the pills, the hint and the bar would stick
// out from under it, so they are away while it is open.
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp before KeyNav.h.

namespace mapkeys {

static const int D = 156;                 // the wheel, px
static const uint32_t HOLD_MS = 500, ZOOM_AGAIN_MS = 350;
static lv_obj_t* s_wheel = nullptr;       // deleted with the map
static lv_obj_t* s_cross = nullptr;
static lv_obj_t* s_spot_icon = nullptr;   // the wheel's middle
static bool s_on_bar = false;             // the frame is on the bar's buttons

static void gone(lv_event_t* e) {
  lv_obj_t* o = lv_event_get_target_obj(e);
  if (o == s_wheel) s_wheel = s_spot_icon = nullptr;
  if (o == s_cross) s_cross = nullptr;
}
static void crossDraw(lv_event_t* e) {
  lv_area_t a;
  lv_obj_get_coords(lv_event_get_target_obj(e), &a);
  const int x = (a.x1 + a.x2) / 2, y = (a.y1 + a.y2) / 2, r = lv_area_get_width(&a) / 2;
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  for (int pass = 0; pass < 2; pass++) {   // an edge round it, then the cross
    const int w = pass ? 0 : 1;
    d.bg_color = lv_color_hex(pass ? theme::ACCENT : theme::BG);
    const lv_area_t arms[4] = { { x - r + 1 - w, y - w, x - 5 + w, y + 1 + w }, { x + 6 - w, y - w, x + r - 1 + w, y + 1 + w },
                                { x - w, y - r + 1 - w, x + 1 + w, y - 5 + w }, { x - w, y + 6 - w, x + 1 + w, y + r - 1 + w } };
    for (const lv_area_t& arm : arms) lv_draw_rect(lv_event_get_layer(e), &d, &arm);
  }
}

// The bar along the bottom with buttons of its own, if there is one now.
static lv_obj_t* bar() { return areas::s_sel ? (areas::s_step == areas::SET ? areas::s_bar : nullptr) : s_ui->mapRouteBar(); }
static bool corners() { return areas::s_sel && areas::s_step != areas::SET; }   // of an area, being picked
static void spotIcon(int x, int y) {
  setText(s_spot_icon, navmap::s_card ? LV_SYMBOL_BARS : corners() ? LV_SYMBOL_OK : mapview::hitMark(x, y) >= 0 ? LV_SYMBOL_EYE_OPEN : UI_SYMBOL_FLAG);
}

static void slot(const char* icon, const char* text, lv_align_t at, int dx, int dy) {
  lv_obj_t* c = lv_obj_create(s_wheel);
  lv_obj_remove_style_all(c);
  lv_obj_set_clickable(c, false);
  lv_obj_set_size(c, 62, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(c, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  label(c, icon, THEME_FONT_BODY, theme::ACCENT);
  label(c, text, THEME_FONT_SMALL, theme::TEXT);
  lv_obj_align(c, at, dx, dy);
}

}  // namespace mapkeys

lv_obj_t* UITask::mapRouteBar() const { return _route_pick || _route_show ? _route_bar : nullptr; }

// Is the map what the keys work, with nothing over it?
bool UITask::mapKeysOn(lv_obj_t* root) {
  using namespace mapkeys;
  if (!keysUi() || _screen != SCR_MAP || !_map_area || root != lv_screen_active()) return false;
  if (!bar()) s_on_bar = false;
  return !s_on_bar;
}

// The cross in the middle of what shows of the map, and where that is on it.
void UITask::mapCross(int& x, int& y) const {
  x = lv_obj_get_width(_map_area) / 2;
  y = (lv_obj_get_height(_map_area) - mapBottomH()) / 2;
}
void UITask::mapCrossPlace() {
  using namespace mapkeys;
  if (!keysUi() || !_map_area) return;
  if (s_cross && lv_obj_get_parent(s_cross) != _map_area) s_cross = nullptr;
  if (s_wheel && lv_obj_get_parent(s_wheel) != _map_area) s_wheel = s_spot_icon = nullptr;
  if (!s_cross) {   // a map just built
    s_on_bar = false;
    s_cross = lv_obj_create(_map_area);
    lv_obj_remove_style_all(s_cross);
    lv_obj_set_clickable(s_cross, false);
    lv_obj_set_size(s_cross, 27, 27);
    lv_obj_add_event_cb(s_cross, crossDraw, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_add_event_cb(s_cross, gone, LV_EVENT_DELETE, NULL);
  }
  int x, y;
  mapCross(x, y);
  lv_obj_set_pos(s_cross, x - 13, y - 13);
  lv_obj_set_hidden(s_cross, navmap::s_card || (areas::s_sel && !mapkeys::corners()) || s_wheel);   // a whole area has its frame
}
// Back from what is shown on the map: to the Gallery it was picked in, else the map.
bool UITask::mapCardBack() {
  if (!navmap::s_card) return false;
  const bool gallery = navmap::s_from_gallery;
  navClosePopup();
  if (gallery) { _screen = SCR_GALLERY; buildGallery(); }
  return true;
}
void UITask::mapKeysToBar() { mapkeys::s_on_bar = true; }

// What lies on the map besides the wheel, away while it is open.
void UITask::mapWheelAlone(bool on) {
  for (lv_obj_t* o : { mapview::s_going, navmap::s_card ? navmap::s_card : navmap::s_scale_pill, mapkeys::bar() ? mapkeys::bar() : mapkeys::corners() ? areas::s_bar : nullptr })
    if (o) lv_obj_set_hidden(o, on);
  if (on) lv_obj_set_hidden(mapview::s_north, true);
}

bool UITask::mapWheelOpen() const { return mapkeys::s_wheel != nullptr; }
void UITask::mapWheel(bool open) {
  using namespace mapkeys;
  if (!open) {
    if (!s_wheel) return;
    lv_obj_delete(s_wheel);
    mapWheelAlone(false);
    layoutMap();
    mapCrossPlace();
    return;
  }
  if (s_wheel) return;
  int x, y;
  mapCross(x, y);
  s_wheel = lv_obj_create(_map_area);
  lv_obj_remove_style_all(s_wheel);
  lv_obj_set_clickable(s_wheel, false);
  lv_obj_set_scrollable(s_wheel, false);
  lv_obj_set_size(s_wheel, D, D);
  lv_obj_set_pos(s_wheel, x - D / 2, LV_CLAMP(1, y - D / 2, lv_obj_get_height(_map_area) - D - 1));   // whole, over a tall bar too
  lv_obj_set_style_radius(s_wheel, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(s_wheel, lv_color_hex(theme::BG), 0);
  lv_obj_set_style_bg_opa(s_wheel, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(s_wheel, 1, 0);
  lv_obj_set_style_border_color(s_wheel, lv_color_hex(theme::ACCENT), 0);
  lv_obj_add_event_cb(s_wheel, gone, LV_EVENT_DELETE, NULL);
  slot(LV_SYMBOL_PLUS, TR("closer"), LV_ALIGN_TOP_MID, 0, 7);
  slot(LV_SYMBOL_MINUS, TR("further"), LV_ALIGN_BOTTOM_MID, 0, -7);
#if FEAT_KID_MODE
  if (kidModeActive()) {
    slot(LV_SYMBOL_GPS, TR("me"), LV_ALIGN_LEFT_MID, -2, 0);
    mapWheelAlone(true);
    mapCrossPlace();
    return;
  }
#endif
  const bool card = navmap::s_card;
  if (_map_follow && !corners() && !card) slot(LV_SYMBOL_REFRESH, mapview::turn::s_want ? TR("north up") : TR("heading"), LV_ALIGN_LEFT_MID, -2, 0);
  else             slot(LV_SYMBOL_GPS, TR("me"), LV_ALIGN_LEFT_MID, -2, 0);
  if (card) slot(UI_SYMBOL_ROUTE, TR("whole"), LV_ALIGN_RIGHT_MID, 2, 0);
  else if (corners()) slot(LV_SYMBOL_CLOSE, TR("cancel"), LV_ALIGN_RIGHT_MID, 2, 0);
  else if (bar()) slot(LV_SYMBOL_DOWN, TR("bar"), LV_ALIGN_RIGHT_MID, 2, 0);
  else       slot(LV_SYMBOL_BARS, TR("tools"), LV_ALIGN_RIGHT_MID, 2, 0);
  lv_obj_t* mid = lv_obj_create(s_wheel);
  lv_obj_remove_style_all(mid);
  lv_obj_set_clickable(mid, false);
  lv_obj_set_scrollable(mid, false);
  lv_obj_set_size(mid, 48, 48);
  lv_obj_center(mid);
  lv_obj_set_style_radius(mid, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(mid, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(mid, lv_color_hex(theme::ACCENT), 0);
  lv_obj_align(label(mid, "OK", THEME_FONT_SMALL, theme::ON_ACCENT), LV_ALIGN_TOP_MID, 0, 6);
  s_spot_icon = label(mid, "", THEME_FONT_BODY, theme::ON_ACCENT);
  lv_obj_align(s_spot_icon, LV_ALIGN_BOTTOM_MID, 0, -5);
  spotIcon(x, y);
  mapWheelAlone(true);
  mapCrossPlace();
}

// The name under the cross, nullptr when there is none: for the line of hints.
const char* UITask::mapCrossName() const {
  int x, y;
  mapCross(x, y);
  const int k = mapview::hitMark(x, y);
  return k >= 0 && mapview::s_marks[k].name[0] ? mapview::s_marks[k].name : nullptr;
}

void UITask::mapKeys(uint8_t held, uint8_t down, uint8_t up, uint32_t now) {
  using namespace mapkeys;
  static uint32_t ok_ms = 0, move_ms = 0, since = 0;
  static bool ok = false;
  static uint8_t spent = 0;   // pressed in the wheel and it closed: no step of the map until let go
  const bool card = navmap::s_card;
  spent &= held;
  int x, y;
  mapCross(x, y);
  if (down & PAD_OK) { ok = true; ok_ms = now; glide::mapStop(); }   // what is under the cross now
  if (ok && !s_wheel && (held & PAD_OK) && now - ok_ms >= HOLD_MS && (!areas::s_sel || corners())) {
    ok = false;
#if FEAT_KID_MODE
    if (kidModeActive()) return;
#endif
    if (corners()) { mapWheel(true); return; }
    if (card) { options::open(); return; }
    mapLongPress(x, y);
    return;
  }
  if ((up & PAD_OK) && ok) {
    ok = false;
    if (corners()) { mapWheel(false); areaCorner(); return; }
    if (card) { if (s_wheel) { mapWheel(false); options::open(); } else mapWheel(true); return; }
    const int k = areas::s_sel ? -1 : mapview::hitMark(x, y);
    if (s_wheel) {
      mapWheel(false);
#if FEAT_KID_MODE
      if (kidModeActive()) return;
#endif
      if (k >= 0) mapOpenMarker(k);
      else if (bar()) s_on_bar = true;
      else navWaypointsPopup();
    } else if (_route_pick && k >= 0) mapOpenMarker(k);
    else mapWheel(true);
    return;
  }
  const uint8_t a = held & (PAD_UP | PAD_DOWN | PAD_LEFT | PAD_RIGHT) & ~spent;
  if (!a || (held & PAD_OK)) return;
  if (s_wheel) {
    if (a & (PAD_UP | PAD_DOWN)) {
      if (!(down & a) && now - move_ms < ZOOM_AGAIN_MS) return;
      move_ms = now;
      mapZoom(a & PAD_UP ? 1 : -1);
      lv_obj_move_foreground(s_wheel);
      if (s_spot_icon) spotIcon(x, y);
    } else if (down & PAD_LEFT) {
      spent = a;
      mapWheel(false);
#if FEAT_KID_MODE
      if (kidModeActive()) { mapCenterOnMe(); return; }
#endif
      if (_map_follow && !corners() && !card) setHeadingUp(!mapview::turn::s_want); else mapCenterOnMe();
    } else if (down & PAD_RIGHT) {
#if FEAT_KID_MODE
      if (kidModeActive()) return;
#endif
      spent = a;
      mapWheel(false);
      if (card) { if (areas::s_preview) areaPreviewFrame(); else mapPreviewFrame(); }
      else if (corners()) areaSelectEnd();
      else if (bar()) s_on_bar = true;
      else navToolsPopup();
    }
    return;
  }
  // A press is a step, finer than what the cross reaches (hitMark()); held, it
  // runs on, faster by and by. The map glides after (Glide.h).
  float step = 20;
  if (down & a) since = now;
  else {
    const uint32_t ran = now - since;
    if (ran < 200) { move_ms = now; return; }
    const float dt = (now - move_ms > 100 ? 100 : now - move_ms) / 1000.0f;
    step = (ran > 1700 ? 340 : 120 + (ran - 200) * 220 / 1500.0f) * dt;   // px a second
  }
  move_ms = now;
  glide::map((a & PAD_LEFT ? step : 0) - (a & PAD_RIGHT ? step : 0), (a & PAD_UP ? step : 0) - (a & PAD_DOWN ? step : 0));
}
