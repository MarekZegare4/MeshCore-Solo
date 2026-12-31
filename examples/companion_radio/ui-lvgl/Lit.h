#pragma once
// Where the keys are, on a screen laid out for them (keysUi(), Board.h): the
// thing itself lies on a lighter grey (theme::LIT), with no frame round it and
// its text and icons as they are. The accent stays for values and what is on.
//
//   FULL  a row, a button, a tile, a key of a keyboard; a red button stays red, lighter
//   SOFT  what draws its own content (a chart, a bubble, a wheel not being
//         turned yet): the same grey under it
//   NONE  as big as the page: the line at the bottom says what OK does
//
// A row lit unfolds the note under its title (groupText(), Widgets.h).
//
// The look is a style of a state no widget uses, put on the thing and what is
// in it while it is lit and taken off after, so whatever a screen sets of its
// own stays under it. The state changes while the look isn't on: the theme's
// buttons fade from one state's look to the next, the old place still lit
// behind the new one.
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp before KeyNav.h.

namespace lit {

enum Level : uint8_t { FULL, SOFT, NONE };
static const lv_state_t STATE = LV_STATE_USER_1;     // on the lit thing and what is in it
static const lv_state_t ITEM = LV_STATE_FOCUS_KEY;   // a key of a matrix: the only free state it hands on to one

static lv_obj_t* s_obj = nullptr;
static int s_btn = -1;
static Level s_level = NONE;
static uint32_t s_made_for = 0;    // the grey the styles were made with
static uint32_t s_item_was = 0;    // a segmented()'s own color of the others, given back after
static lv_style_t s_own;           // a button with a colour of its own: more of the same, not the grey
static lv_style_t s_box, s_round, s_soft, s_in, s_track, s_key, s_plain, s_line;

static bool s_slow = false;        // notes fold and unfold in sight (stand(), KeyNav.h)

// A note's height on the way: what is under it moves along instead of jumping.
static const uint32_t FOLD_MS = 130;
static void folding(void* o, int32_t h)   { lv_obj_set_style_max_height((lv_obj_t*)o, h, 0); }
static void unfolding(void* o, int32_t h) { lv_obj_set_style_max_height((lv_obj_t*)o, h, 0); }
static void noteWhole(lv_obj_t* o, bool hidden) {
  lv_anim_delete(o, folding);
  lv_anim_delete(o, unfolding);
  lv_obj_remove_local_style_prop(o, LV_STYLE_MAX_HEIGHT, 0);
  lv_obj_set_hidden(o, hidden);
}
static void noteShow(lv_obj_t* o) {
  const bool back = lv_anim_get(o, folding) != nullptr;
  if (!back && !lv_obj_is_hidden(o)) return;   // there, or on its way
  const int from = back ? lv_obj_get_height(o) : 0;
  int whole = lv_obj_get_height(o);   // hidden, it is laid out as tall as it gets
  noteWhole(o, false);
  if (!s_slow) return;
  if (back) { lv_obj_update_layout(o); whole = lv_obj_get_height(o); }
  anim::run(o, unfolding, from, whole, FOLD_MS, [](lv_anim_t* a) { noteWhole((lv_obj_t*)a->var, false); });
}
static void noteHide(lv_obj_t* o) {
  if (lv_obj_is_hidden(o)) return;
  if (!s_slow) { noteWhole(o, true); return; }
  if (lv_anim_get(o, folding)) return;
  lv_anim_delete(o, unfolding);
  anim::run(o, folding, lv_obj_get_height(o), 0, FOLD_MS, [](lv_anim_t* a) { noteWhole((lv_obj_t*)a->var, true); });
}

static void styles() {
  if (s_made_for == theme::LIT) return;
  if (!s_made_for) for (lv_style_t* s : { &s_box, &s_own, &s_round, &s_soft, &s_in, &s_track, &s_key, &s_plain, &s_line }) lv_style_init(s);
  s_made_for = theme::LIT;
  const lv_color_t lit = lv_color_hex(theme::LIT);
  for (lv_style_t* s : { &s_box, &s_soft, &s_key }) {
    lv_style_set_bg_color(s, lit);
    lv_style_set_bg_opa(s, LV_OPA_COVER);
    lv_style_set_outline_width(s, 0);
  }
  for (lv_style_t* s : { &s_box, &s_soft, &s_in }) lv_style_set_border_opa(s, LV_OPA_TRANSP);   // not its width: that would move what is in it
  lv_style_set_radius(&s_round, theme::RADIUS_SM);   // what has square corners of its own; a button keeps its shape
  lv_style_set_bg_opa(&s_in, LV_OPA_TRANSP);        // a box in it: its own surface would cut a hole
  lv_style_set_bg_color(&s_track, lv_color_hex(theme::BG));   // a slider, a switch, a bar: it would sink in the grey
  lv_style_set_bg_opa(&s_track, LV_OPA_COVER);
  lv_style_set_border_opa(&s_line, LV_OPA_TRANSP);
  lv_style_set_outline_width(&s_plain, 0);          // LVGL's own ring round what has the focus
}

static void put(lv_obj_t* o, lv_style_t* s, lv_part_t part = LV_PART_MAIN) { lv_obj_add_style(o, s, theme::partState(part, STATE)); }

// One of a few side by side in a row: a matrix hands its keys no state of its
// own, so its colors are set and given back.
static void segLit(lv_obj_t* m, bool on) {
  if (on) s_item_was = lv_color_to_u32(lv_obj_get_style_bg_color(m, LV_PART_ITEMS)) & 0xFFFFFF;
  lv_obj_set_style_bg_color(m, lv_color_hex(on ? theme::LIT : s_item_was), LV_PART_ITEMS);
  lv_obj_set_style_bg_color(m, lv_color_hex(theme::SEL_BG), theme::partState(LV_PART_ITEMS, LV_STATE_CHECKED));
}

// A box on the lit thing with a surface of its own, which would cut a hole in
// it. A mark isn't one: a dot in its line's colour, a count, a round badge.
static bool surface(lv_obj_t* o) {
  if (lv_obj_get_style_radius(o, LV_PART_MAIN) == LV_RADIUS_CIRCLE) return false;
  const uint32_t c = lv_color_to_u32(lv_obj_get_style_bg_color(o, LV_PART_MAIN)) & 0xFFFFFF;
  return c == theme::BG || c == theme::SURFACE || c == theme::SURFACE_2;
}

// Its colour, when it has one that says something (red: this one alarms or
// deletes): grey, it was gone.
static bool ownColour(lv_obj_t* o, uint32_t& c) {
  if (lv_obj_get_style_bg_opa(o, LV_PART_MAIN) < LV_OPA_COVER) return false;
  c = lv_color_to_u32(lv_obj_get_style_bg_color(o, LV_PART_MAIN)) & 0xFFFFFF;
  const int r = c >> 16, g = c >> 8 & 255, b = c & 255;
  return LV_MAX3(r, g, b) - LV_MIN3(r, g, b) > 90;
}

static void dress(lv_obj_t* o, bool root) {
  if (!lv_obj_has_state(o, STATE)) {
    lv_obj_add_state(o, STATE);
    if (s_level == SOFT) { if (root) put(o, &s_soft); }
    else if (s_level == FULL) {
      if (lv_obj_check_type(o, &lv_label_class)) { if (root) { put(o, &s_box); put(o, &s_round); } }
      else if (lv_obj_has_class(o, &lv_bar_class) || lv_obj_has_class(o, &lv_slider_class) || lv_obj_has_class(o, &lv_switch_class)) put(o, &s_track);
      else if (lv_obj_check_type(o, &lv_buttonmatrix_class)) segLit(o, true);
      else if (lv_obj_has_class(o, &lv_image_class)) put(o, &s_plain);
      else if (root) { if (!lv_obj_get_style_radius(o, LV_PART_MAIN)) put(o, &s_round);
        uint32_t c;
        const bool own = ownColour(o, c);
        put(o, &s_box);
        if (own) { lv_style_set_bg_color(&s_own, lv_color_hex(theme::mix(theme::TEXT, c, 16))); put(o, &s_own); }
      }
      else if (surface(o)) put(o, &s_in);
    }
  }
  if (s_level == FULL && lv_obj_check_type(o, &lv_label_class) && lv_obj_get_user_flag(o, FLAG_NOTE)) noteShow(o);
  if (s_level != FULL) return;
  for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) dress(lv_obj_get_child(o, i), false);
}
static void undress(lv_obj_t* o) {
  if (lv_obj_has_state(o, STATE)) {
    if (s_level == FULL && lv_obj_check_type(o, &lv_buttonmatrix_class)) segLit(o, false);
    for (lv_style_t* s : { &s_box, &s_own, &s_round, &s_soft, &s_in, &s_track, &s_plain }) lv_obj_remove_style(o, s, LV_PART_ANY | LV_STATE_ANY);
    lv_obj_remove_state(o, STATE);
  }
  if (lv_obj_check_type(o, &lv_label_class) && lv_obj_get_user_flag(o, FLAG_NOTE)) noteHide(o);
  for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) undress(lv_obj_get_child(o, i));
}

static void onDeleted(lv_event_t*) { s_obj = nullptr; }

// The hairline between it and the row below is the row below's: out of sight
// while it's lit, or it shows under the round corners.
static const lv_state_t UNDER = LV_STATE_USER_2;
static lv_obj_t* s_under = nullptr;
static void onUnderDeleted(lv_event_t*) { s_under = nullptr; }
static lv_obj_t* below(lv_obj_t* o) {
  if (s_btn >= 0 || s_level != FULL) return nullptr;
  for (int i = 1; lv_obj_t* n = lv_obj_get_sibling(o, i); i++)
    if (!lv_obj_is_hidden(n)) return lv_obj_get_style_border_side(n, LV_PART_MAIN) == LV_BORDER_SIDE_TOP ? n : nullptr;
  return nullptr;
}
static void under(lv_obj_t* n) {
  if (n == s_under) return;
  if (s_under) {
    lv_obj_remove_event_cb(s_under, onUnderDeleted);
    lv_obj_remove_style(s_under, &s_line, theme::partState(LV_PART_MAIN, UNDER));
    lv_obj_remove_state(s_under, UNDER);
  }
  s_under = n;
  if (!n) return;
  lv_obj_add_state(n, UNDER);
  lv_obj_add_style(n, &s_line, theme::partState(LV_PART_MAIN, UNDER));
  lv_obj_add_event_cb(n, onUnderDeleted, LV_EVENT_DELETE, NULL);
}

static void off() {
  under(nullptr);
  if (!s_obj) return;
  lv_obj_t* o = s_obj;
  s_obj = nullptr;
  lv_obj_remove_event_cb(o, onDeleted);
  if (s_btn >= 0) {
    lv_obj_remove_style(o, &s_key, theme::partState(LV_PART_ITEMS, ITEM));
    lv_obj_remove_style(o, &s_plain, theme::partState(LV_PART_MAIN, ITEM));
    lv_obj_remove_state(o, ITEM);
  } else undress(o);
}

// Lit from now on, or still: what was put in it since is dressed too.
static void at(lv_obj_t* o, int btn, Level level) {
  styles();
  if (o != s_obj || level != s_level || (btn < 0) != (s_btn < 0)) {
    off();
    s_obj = o;
    s_level = level;
    s_btn = btn;
    lv_obj_add_event_cb(o, onDeleted, LV_EVENT_DELETE, NULL);
    if (btn >= 0) {
      lv_obj_add_state(o, ITEM);
      lv_obj_add_style(o, &s_key, theme::partState(LV_PART_ITEMS, ITEM));
      lv_obj_add_style(o, &s_plain, theme::partState(LV_PART_MAIN, ITEM));
    }
  }
  s_btn = btn;
  under(below(o));
  if (btn < 0) dress(o, true);
  else if (lv_buttonmatrix_get_selected_button(o) != (uint32_t)btn && !lv_obj_has_state(o, LV_STATE_PRESSED)) lv_buttonmatrix_set_selected_button(o, btn);
}

}  // namespace lit
