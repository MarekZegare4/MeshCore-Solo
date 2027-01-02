#pragma once
// The screens worked with arrow keys, OK and Return (-D UI_KEYS), as they are:
// nothing in them knows. A frame stands on one of the things a finger could
// press; an arrow moves it to the nearest one that way, OK is a finger on its
// middle for as long as the key is down (so a hold is a hold), Return is the
// title bar's back.
//
// What can be pressed is read off the screen at each key: the widgets that take
// presses, a key of a keyboard or a choice in a row each on its own. A screen
// built anew under the frame gets it back on whatever is in the same place.
//
// On a screen laid out for the keys (keysUi(), Board.h) there's no frame: the
// thing is lit itself (Lit.h), a row whole. A
// value is changed with Left and Right on its row, the screen's tabs with the
// same where nothing else takes them, and the line at the bottom says what
// each key does here (hints()).
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp after QuickPanel.h.

#if UI_KEYS || defined(SIM_PLATFORM)

#include <src/misc/lv_event_private.h>

namespace splash { static bool up(); static void dismiss(); }   // Splash.h

namespace keynav {

static const uint32_t REPEAT_AFTER_MS = 400, REPEAT_MS = 110;
static const uint32_t SLIDE_MS = 900;    // OK held this long takes a "slide to ..." to its end
static const int EDGE = 3;               // the frame stands this far outside the thing

struct Spot {
  lv_obj_t* obj;
  int btn;          // a button of a matrix; -1: the object itself
  lv_area_t at;     // what the frame goes round
  int16_t x, y;     // where the finger goes
};
static const int SPOTS = 160;
static PSRAM_BSS Spot s_spots[SPOTS];
static int s_n = 0;

static Spot s_cur = { nullptr, -1, {}, 0, 0 };
static bool s_on_tabs = false;           // the arrows stand on them
static lv_obj_t* s_tabs = nullptr;       // the screen's tabs, as collect() found them
static lv_obj_t* s_root = nullptr;       // what the frame moves in: a popup, else the screen
static lv_obj_t* s_frame = nullptr;
static bool s_shown = false;             // from the first key until a real finger
static bool s_given = false;             // the arrows are the thing's own (FLAG_KEYS, Widgets.h), until OK or Return
static uint8_t s_keys = 0;
static uint32_t s_repeat_ms = 0;
static bool s_pressing = false;          // OK is a finger on the panel now

#ifdef SOLO_TEST_HOOKS
static uint8_t s_test_keys = 0;          // "keys <mask> <ms>" (TestCommands.h)
static uint32_t s_test_from = 0, s_test_ms = 0;
static uint8_t testKeys() { return millis() - s_test_from < s_test_ms ? s_test_keys : 0; }
#else
static uint8_t testKeys() { return 0; }
#endif
#if UI_KEYS
static uint8_t keys() { return board.readKeys() | testKeys(); }
#else
static uint8_t s_sim_keys = 0;
static uint8_t keys() { return s_sim_keys | testKeys(); }
#endif

static int midX(const lv_area_t& a) { return (a.x1 + a.x2) / 2; }
static int midY(const lv_area_t& a) { return (a.y1 + a.y2) / 2; }

// Does a press here do anything? Every lv_obj is "clickable" to LVGL unless
// told otherwise, so it's the kind of widget, or somebody listening, that says.
static bool pressable(lv_obj_t* o) {
  if (lv_obj_has_state(o, LV_STATE_DISABLED)) return false;
  if (lv_obj_check_type(o, &lv_slider_class)) return true;   // slideBar() too, which isn't clickable
  if (!lv_obj_is_clickable(o)) return false;
  if (lv_obj_check_type(o, &lv_obj_class) && lv_obj_get_user_flag(o, FLAG_KEYS)) return true;
  if (lv_obj_has_class(o, &lv_button_class) || lv_obj_has_class(o, &lv_switch_class) || lv_obj_has_class(o, &lv_checkbox_class) ||
      lv_obj_has_class(o, &lv_dropdown_class) || lv_obj_has_class(o, &lv_textarea_class) || lv_obj_has_class(o, &lv_roller_class)) return true;
  for (uint32_t i = 0; i < lv_obj_get_event_count(o); i++)
    switch ((int)lv_obj_get_event_dsc(o, i)->filter & ~LV_EVENT_PREPROCESS) {
      case LV_EVENT_CLICKED: case LV_EVENT_SHORT_CLICKED: case LV_EVENT_LONG_PRESSED: return true;
    }
  return false;
}

static bool takesArrows(lv_obj_t* o) { return o && lv_obj_check_type(o, &lv_obj_class) && lv_obj_get_user_flag(o, FLAG_KEYS); }
// More to its sides than shows and nothing in it to go to (the GPS's bars): Left and Right scroll it.
static bool sideways(lv_obj_t* o) {
  if (!o || !lv_obj_check_type(o, &lv_obj_class) || lv_obj_get_scroll_dir(o) != LV_DIR_HOR || !lv_obj_is_scrollable(o)) return false;
  if (lv_obj_get_scroll_left(o) + lv_obj_get_scroll_right(o) <= 0) return false;
  bool holds = false;
  lv_obj_tree_walk(o, [](lv_obj_t* c, void* u) -> lv_obj_tree_walk_res_t {
    if (!pressable(c) && !lv_obj_has_class(c, &lv_buttonmatrix_class)) return LV_OBJ_TREE_WALK_NEXT;
    *(bool*)u = true;
    return LV_OBJ_TREE_WALK_END;
  }, &holds);
  return !holds;
}
static bool isChoice(lv_obj_t* o) { return lv_obj_check_type(o, &lv_obj_class) && lv_obj_get_user_flag(o, FLAG_CHOICE); }
// One of a few side by side, in a settings row: a value as a choice is.
static bool isPick(lv_obj_t* o) {
  return lv_obj_check_type(o, &lv_buttonmatrix_class) && lv_obj_get_user_flag(o, FLAG_SEGMENTED) && !lv_obj_get_user_flag(o, FLAG_TABS) &&
         ((const lv_buttonmatrix_t*)o)->row_cnt == 1 && isGroup(lv_obj_get_parent(lv_obj_get_parent(o)));
}
static lv_obj_t* rowOf(lv_obj_t* o);
static bool isValue(lv_obj_t* o) { return lv_obj_has_class(o, &lv_switch_class) || isChoice(o) || isPick(o); }

// Is `o` the only thing in `row` to press?
static bool alone(lv_obj_t* row, lv_obj_t* o) {
  struct Look { lv_obj_t *row, *o; bool other; } l = { row, o, false };
  lv_obj_tree_walk(row, [](lv_obj_t* c, void* u) -> lv_obj_tree_walk_res_t {
    Look* l = (Look*)u;
    if (c == l->o || lv_obj_is_hidden(c)) return LV_OBJ_TREE_WALK_SKIP_CHILDREN;
    if (c == l->row || !(pressable(c) || lv_obj_has_class(c, &lv_buttonmatrix_class))) return LV_OBJ_TREE_WALK_NEXT;
    l->other = true;
    return LV_OBJ_TREE_WALK_END;
  }, &l);
  return !l.other;
}
// A switch or a slider by its row, name and all, when the row does nothing of
// its own (else both can be stood on, the row first).
static lv_obj_t* rowOf(lv_obj_t* o) {
  if (keysUi()) {   // a value pressed to change it (rowValue())
    lv_obj_t* row = lv_obj_get_parent(o);
    if (row && isGroup(lv_obj_get_parent(row)) && !pressable(row) && alone(row, o)) return row;
  }
  if (keysUi() && (isChoice(o) || isPick(o)) && isGroup(lv_obj_get_parent(lv_obj_get_parent(o)))) return lv_obj_get_parent(o);
  if (!lv_obj_has_class(o, &lv_switch_class) && !lv_obj_check_type(o, &lv_slider_class)) return o;
  for (lv_obj_t* p = lv_obj_get_parent(o); p && lv_obj_get_height(p) < 80; p = lv_obj_get_parent(p)) {
    if (pressable(p)) return o;
    if (lv_obj_get_width(p) > 200) return alone(p, o) ? p : o;
  }
  return o;
}
static void add(lv_obj_t* o, int btn, const lv_area_t& a) {
  if (s_n >= SPOTS || a.x2 <= a.x1 || a.y2 <= a.y1) return;
  Spot& s = s_spots[s_n++];
  s = { o, btn, a, (int16_t)midX(a), (int16_t)midY(a) };
  if (btn < 0) lv_obj_get_coords(rowOf(o), &s.at);
}
static lv_obj_tree_walk_res_t collectOne(lv_obj_t* o, void* root) {
  if (lv_obj_is_hidden(o)) return LV_OBJ_TREE_WALK_SKIP_CHILDREN;
  lv_area_t a;
  lv_obj_get_coords(o, &a);
  if (keysUi()) {
    if (lv_obj_check_type(o, &lv_buttonmatrix_class) && lv_obj_get_user_flag(o, FLAG_TABS)) { s_tabs = o; add(o, -1, a); return LV_OBJ_TREE_WALK_SKIP_CHILDREN; }
    if (isPick(o)) { if (!lv_obj_has_state(o, LV_STATE_DISABLED)) add(o, -1, a); return LV_OBJ_TREE_WALK_SKIP_CHILDREN; }
    if (lv_obj_has_class(o, &lv_switch_class) && pressable(lv_obj_get_parent(o))) return LV_OBJ_TREE_WALK_SKIP_CHILDREN;   // Left and Right on its row
  }
  if (lv_obj_has_class(o, &lv_buttonmatrix_class)) {
    const lv_buttonmatrix_t* m = (const lv_buttonmatrix_t*)o;
    for (uint32_t i = 0; i < m->btn_cnt; i++) {
      if (lv_buttonmatrix_has_button_ctrl(o, i, LV_BUTTONMATRIX_CTRL_HIDDEN) || lv_buttonmatrix_has_button_ctrl(o, i, LV_BUTTONMATRIX_CTRL_DISABLED)) continue;
      lv_area_t b = m->button_areas[i];
      lv_area_move(&b, a.x1, a.y1);
      add(o, (int)i, b);
    }
    return LV_OBJ_TREE_WALK_SKIP_CHILDREN;
  }
  // As big as the screen it's a backdrop: a tap beside a popup, which Return is.
  const bool backdrop = o == (lv_obj_t*)root ||
    lv_area_get_width(&a) * lv_area_get_height(&a) > lv_display_get_horizontal_resolution(NULL) * lv_display_get_vertical_resolution(NULL) * 7 / 10;
  const bool dot = lv_area_get_width(&a) < 16 && lv_area_get_height(&a) < 16;   // Home's page dots: Left and Right turn the pages
  if (!backdrop && !dot && (pressable(o) || sideways(o))) add(o, -1, a);
  return LV_OBJ_TREE_WALK_NEXT;
}

// The topmost thing that takes the touches: an overlay of the top layer or of
// the screen, else the screen.
static bool covers(lv_obj_t* o) {
  if (lv_obj_is_hidden(o) || !lv_obj_is_clickable(o)) return false;
  return lv_obj_get_width(o) >= lv_display_get_horizontal_resolution(NULL) &&
         lv_obj_get_height(o) >= lv_display_get_vertical_resolution(NULL) - theme::STATUS_H;
}
static lv_obj_t* findRoot() {
  lv_obj_t* top = lv_layer_top();
  for (int i = (int)lv_obj_get_child_count(top) - 1; i >= 0; i--) if (covers(lv_obj_get_child(top, i))) return lv_obj_get_child(top, i);
  lv_obj_t* scr = lv_screen_active();
  if (gallery::s_view) return gallery::s_view;
  if (mapkeys::s_on_bar && s_ui->onMap()) { if (lv_obj_t* b = mapkeys::bar()) return b; }
  if (s_ui->quickPanelOpen()) return qpanel::s_panel;
  for (int i = (int)lv_obj_get_child_count(scr) - 1; i > 0; i--) {
    lv_obj_t* o = lv_obj_get_child(scr, i);
    if (covers(o) && lv_obj_get_style_bg_opa(o, LV_PART_MAIN) < LV_OPA_COVER) return o;   // a popup's dimmed layer, not the page
  }
  return scr;
}
static void collect() {
  s_n = 0;
  s_tabs = nullptr;
  lv_obj_update_layout(s_root);
  lv_obj_tree_walk(s_root, collectOne, s_root);
}

static bool inView(const lv_area_t& a) {
  return midY(a) >= 0 && midY(a) < lv_display_get_vertical_resolution(NULL) && midX(a) >= 0 && midX(a) < lv_display_get_horizontal_resolution(NULL);
}
// A long message is there as long as any of it is.
static bool shows(const lv_area_t& a) {
  const int H = lv_display_get_vertical_resolution(NULL);
  return inView(a) || (lv_area_get_height(&a) > H / 2 && a.y1 < H && a.y2 > theme::STATUS_H);
}

// Where the frame stands when a screen opens: the first thing under its title
// bar, the title bar's own buttons if there's nothing else.
// A conversation's field: that's what one is there for.
// Home's clock rests: nothing is lit until an arrow asks (`asked`), but for the
// newest message. So does what Left and Right scroll: they turn the tabs first.
static const Spot* first(bool asked = false) {
  if (!asked && keysUi() && s_ui->onHome() && s_root == lv_screen_active() && home::s_page == home::CLOCK && !home::s_news_row) return nullptr;
  const Spot* best = nullptr;
  bool best_bar = true;
  for (int i = 0; i < s_n; i++) {
    const Spot& s = s_spots[i];
    if (options::isOpen() && (s.obj == options::s_start || lv_obj_get_parent(s.obj) == options::s_start)) return &s;   // a button, or a row's value; on its way down yet
    if (!inView(s.at) || s.obj == s_tabs) continue;   // up from the first row
    if (!asked && s.btn < 0 && sideways(s.obj)) continue;
    if (s.btn < 0 && lv_obj_has_class(s.obj, &lv_textarea_class)) return &s;
    if (s.obj == home::s_news_row) return &s;   // Home, the newest message
    if (s_root == s_pick_overlay && lv_obj_get_child_count(s.obj)) return &s;   // the option in use, by its tick
    // A popup's close button is a title bar's too: a small one at the right end of its first line.
    const bool bar = s.at.y2 < theme::appbarH() || (s_root != lv_screen_active() && lv_obj_get_child_count(s.obj) == 1 &&
                     lv_obj_check_type(lv_obj_get_child(s.obj, 0), &lv_label_class) && !strcmp(lv_label_get_text(lv_obj_get_child(s.obj, 0)), LV_SYMBOL_CLOSE));
    if (!best || (best_bar && !bar) ||
        (bar == best_bar && (s.at.y1 < best->at.y1 - 4 || (s.at.y1 <= best->at.y1 + 4 && s.at.x1 < best->at.x1)))) { best = &s; best_bar = bar; }
  }
  return best;
}
// The same thing as before, or what is where it was.
static const Spot* again() {
  const Spot* best = nullptr;
  const bool tabs = s_on_tabs;   // they are built again with the page they brought
  int best_d = 0;
  for (int i = 0; i < s_n; i++) {
    const Spot& s = s_spots[i];
    if (s.obj == s_cur.obj && s.btn == s_cur.btn) return &s;
    if ((s.obj == s_tabs) != tabs) continue;
    if (!s_cur.obj && s.btn < 0 && sideways(s.obj)) continue;   // as in first()
    const int d = abs(midX(s.at) - midX(s_cur.at)) + 2 * abs(midY(s.at) - midY(s_cur.at));
    if (!best || d < best_d) { best = &s; best_d = d; }
  }
  return best;
}

// What o lies in that can still scroll that way (up or down), or nothing.
static lv_obj_t* scrollsOn(lv_obj_t* o, uint8_t key) {
  for (; o; o = lv_obj_get_parent(o))
    if (lv_obj_is_scrollable(o) && (key == PAD_DOWN ? lv_obj_get_scroll_bottom(o) : lv_obj_get_scroll_top(o)) > 0) return o;
  return nullptr;
}
static bool liesIn(lv_obj_t* o, lv_obj_t* box) {
  while (o && o != box) o = lv_obj_get_parent(o);
  return o != nullptr;
}

// The nearest one that way. In line with it counts for more than near: down a
// column stays in the column. A list is gone through to its end before what
// stands beside it: a conversation's next message may be out of sight, further
// than the field under them all.
static const Spot* towards(uint8_t key) {
  const Spot* best = nullptr;
  int best_d = 0;
  bool best_in = false;
  lv_obj_t* list = key == PAD_UP || key == PAD_DOWN ? scrollsOn(lv_obj_get_parent(s_cur.obj), key) : nullptr;
  const lv_area_t& c = s_cur.at;
  for (int i = 0; i < s_n; i++) {
    const Spot& s = s_spots[i];
    if (s.obj == s_cur.obj && s.btn == s_cur.btn) continue;
    const lv_area_t& a = s.at;
    int along, off;   // the gap that way; how far out of line
    if (key == PAD_UP || key == PAD_DOWN) {
      along = key == PAD_DOWN ? a.y1 - c.y2 : c.y1 - a.y2;
      if (key == PAD_DOWN ? midY(a) <= midY(c) : midY(a) >= midY(c)) continue;
      off = a.x1 > c.x2 ? a.x1 - c.x2 : a.x2 < c.x1 ? c.x1 - a.x2 : 0;
      if (off) off = off + 30 < 90 ? off + 30 : 90;   // from the back button, the first row whatever it holds
      off += abs(midX(a) - midX(c)) / 8;
    } else {
      along = key == PAD_RIGHT ? a.x1 - c.x2 : c.x1 - a.x2;
      if (key == PAD_RIGHT ? midX(a) <= midX(c) : midX(a) >= midX(c)) continue;
      if (a.y1 > c.y2 || a.y2 < c.y1) continue;   // sideways only along the same line
      off = abs(midY(a) - midY(c)) / 4;
      if (along < 0 && ((a.x1 >= c.x1 && a.x2 <= c.x2) || (c.x1 >= a.x1 && c.x2 <= a.x2))) along = 0;   // a row and the switch in it
    }
    if (along < -8) continue;   // one inside the other
    const int d = (along < 0 ? 0 : along) + off;
    const bool in = list && liesIn(s.obj, list);
    if (!best || in > best_in || (in == best_in && d < best_d)) { best = &s; best_d = d; best_in = in; }
  }
  // Up or down to a line with a field in it: the field, not the button beside it.
  if (best && !lv_obj_has_class(best->obj, &lv_textarea_class) && (key == PAD_UP || key == PAD_DOWN))
    for (int i = 0; i < s_n; i++) {
      const Spot& s = s_spots[i];
      if (lv_obj_has_class(s.obj, &lv_textarea_class) && s.obj != s_cur.obj && lv_obj_get_parent(s.obj) == lv_obj_get_parent(best->obj) &&
          s.at.y1 <= midY(best->at) && s.at.y2 >= midY(best->at)) return &s;
    }
  return best;
}

// Called every pass of the loop, and LVGL draws again whatever is set, the same
// value too: only what changes is set.
static void show(lv_obj_t* o, bool on) { if (lv_obj_is_hidden(o) == on) lv_obj_set_hidden(o, !on); }
static bool slides(const Spot& s) { return s.obj && lv_obj_check_type(s.obj, &lv_slider_class); }
static bool slideBarSpot(const Spot& s) { return slides(s) && !lv_obj_is_clickable(s.obj); }

// Laid out for the keys, the thing itself is lit (Lit.h) ...
static bool plainBox(lv_obj_t* o) {   // text and controls only, nothing that draws itself
  if (lv_obj_has_class(o, &lv_spangroup_class) || lv_obj_has_class(o, &lv_line_class)) return false;
  for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) if (!plainBox(lv_obj_get_child(o, i))) return false;
  return true;
}
static bool s_looked = false;   // the thing was found in this pass of the loop, and nothing done since that may build the screen again: it's there
static void light() {
  if (!s_looked || !s_cur.obj) return;
  lv_obj_t* o = s_cur.btn < 0 ? rowOf(s_cur.obj) : s_cur.obj;
  const int w = lv_area_get_width(&s_cur.at), h = lv_area_get_height(&s_cur.at);
  const int W = lv_display_get_horizontal_resolution(NULL), H = lv_display_get_vertical_resolution(NULL);
  const bool among = w < W * 9 / 10 && (scrollsOn(lv_obj_get_parent(o), PAD_DOWN) || scrollsOn(lv_obj_get_parent(o), PAD_UP));   // a long message, not the page itself
  const bool page = w * h > W * H / 2 && !among;
  const bool own = takesArrows(s_cur.obj) || sideways(s_cur.obj);   // a wheel, a chart: the accent once it has the arrows
  lit::at(o, s_cur.btn, (page && !own) || slideBarSpot(s_cur) ? lit::NONE : o == s_tabs ? lit::SOFT : own ? (s_given && w < 120 ? lit::FULL : lit::SOFT) : s_cur.btn >= 0 || plainBox(o) ? lit::FULL : lit::SOFT);
}
// ... else a frame stands round it.
static void frameHide() { if (s_frame) show(s_frame, false); lit::off(); }
static uint32_t s_look = 0;   // the accent it was last drawn in
static void framePlace() {
  if (keysUi()) { light(); return; }
  if (!s_frame) {
    s_frame = lv_obj_create(lv_layer_sys());
    lv_obj_remove_style_all(s_frame);
    lv_obj_set_clickable(s_frame, false);
    lv_obj_set_style_radius(s_frame, theme::RADIUS + EDGE, 0);
    lv_obj_set_style_border_width(s_frame, 2, 0);
    s_look = 0;
  }
  if (s_look != (theme::ACCENT | 1u << 24)) {
    s_look = theme::ACCENT | 1u << 24;
    lv_obj_set_style_border_color(s_frame, lv_color_hex(theme::ACCENT), 0);
  }
  const int W = lv_display_get_horizontal_resolution(NULL), H = lv_display_get_vertical_resolution(NULL);
  lv_area_t a = s_cur.at;
  lv_area_increase(&a, EDGE, EDGE);
  if (a.x1 < 0) a.x1 = 0;
  if (a.y1 < 0) a.y1 = 0;
  if (a.x2 >= W) a.x2 = W - 1;
  if (a.y2 >= H) a.y2 = H - 1;
  if (a.y2 <= a.y1 || a.x2 <= a.x1) { frameHide(); return; }
  if (lv_obj_get_x(s_frame) != a.x1 || lv_obj_get_y(s_frame) != a.y1 || lv_obj_get_width(s_frame) != lv_area_get_width(&a) || lv_obj_get_height(s_frame) != lv_area_get_height(&a)) {
    lv_obj_set_pos(s_frame, a.x1, a.y1);
    lv_obj_set_size(s_frame, lv_area_get_width(&a), lv_area_get_height(&a));
  }
  show(s_frame, true);
}

// `far`: gone there by an arrow, so the page glides to it (Glide.h); `up`: from
// below, so what is taller than the page shows its end.
static bool s_stood = false;   // somewhere else: what the keys do there is said at once (pollKeys())
static void stand(const Spot* s, bool far = false, bool up = false) {
  s_stood = true;
  if (!s) { s_cur = { nullptr, -1, {}, 0, 0 }; frameHide(); return; }
  s_cur = *s;
  if (keysUi()) {   // lit first: its note unfolds, the one left folds up
    lit::s_slow = far;
    framePlace();
    lit::s_slow = false;
    if (!far) lv_obj_update_layout(s_root);   // glided to, it is followed as the frames lay it out
  }
  lv_obj_t* row = rowOf(s->obj);
  if (lv_obj_get_user_flag(s->obj, FLAG_KEYS)) {   // a chart: with its title and note
    lv_obj_t *card = lv_obj_get_parent(s->obj), *page = lv_obj_get_parent(card);
    if (page && lv_obj_get_height(card) <= lv_obj_get_content_height(page)) row = card;
  }
  if (s->btn >= 0) return;
  glide::to(row, up);
  if (!far) glide::finish();
}

// What the frame moves in, and where in it the frame is, as they are now. Back
// on a screen (Return, a popup closed) it is where it was left there.
static const int SCREENS = 40;
static lv_area_t s_left[SCREENS];        // by UITask::Screen; all 0: not yet
static lv_obj_t* s_last_screen = nullptr;
static void look(int screen) {
  lv_obj_t* root = findRoot();
  const bool changed = root != s_root;
  const bool fresh = changed || !s_cur.obj, plain = root == lv_screen_active();
  s_root = root;
  s_looked = true;
  collect();
  static int tabs_of = -1;   // the screen whose tabs they stood on
  if (fresh && plain && s_on_tabs && tabs_of == screen && s_tabs) {   // the page another tab brought: still on the tabs
    s_cur = { nullptr, -1, {}, 0, 0 };
    stand(again());
  } else if (fresh) {
#if FEAT_KID_MODE
    const bool kept = (!s_ui->kidModeActive() || changed) && plain && screen < SCREENS && s_left[screen].x2 && !s_on_tabs && (s_back || root == s_last_screen || s_ui->onHome());
#else
    const bool kept = plain && screen < SCREENS && s_left[screen].x2 && !s_on_tabs && (s_back || root == s_last_screen || s_ui->onHome());   // Home is built again in place
#endif
    s_cur = { nullptr, -1, kept ? s_left[screen] : lv_area_t{}, 0, 0 };
    stand(kept ? again() : first());
    if (plain) s_back = false;
  } else {
    const Spot* s = again();
    if (s) s_cur = *s; else stand(nullptr);
  }
  s_on_tabs = s_tabs && s_cur.obj == s_tabs;
  if (s_on_tabs) tabs_of = screen;
  if (!takesArrows(s_cur.obj)) s_given = false;
  if (plain) {
    s_last_screen = root;
    if (screen < SCREENS && s_cur.obj) s_left[screen] = s_cur.at;
  }
}

// Nothing further that way: the page behind it goes on instead, by a few lines.
static bool scrollOn(uint8_t key) {
#if FEAT_KID_MODE
  lv_obj_t* o = s_cur.obj ? (s_ui->kidModeActive() ? scrollsOn(lv_obj_get_parent(s_cur.obj), key) : lv_obj_get_parent(s_cur.obj)) : nullptr;
#else
  lv_obj_t* o = s_cur.obj ? lv_obj_get_parent(s_cur.obj) : nullptr;
#endif
  if (!o) {   // nothing to press on it: the tallest thing that scrolls
    struct Tall { lv_obj_t* o; } t = { nullptr };
    lv_obj_tree_walk(s_root, [](lv_obj_t* c, void* u) -> lv_obj_tree_walk_res_t {
      if (lv_obj_is_hidden(c)) return LV_OBJ_TREE_WALK_SKIP_CHILDREN;
      Tall* t = (Tall*)u;
      if (lv_obj_is_scrollable(c) && lv_obj_get_scroll_top(c) + lv_obj_get_scroll_bottom(c) > 0 && (!t->o || lv_obj_get_height(c) > lv_obj_get_height(t->o))) t->o = c;
      return LV_OBJ_TREE_WALK_NEXT;
    }, &t);
    o = t.o;
  }
  o = scrollsOn(o, key);
  if (o) glide::page(o, key == PAD_DOWN ? 60 : -60, 120);
  return o != nullptr;
}

// A field tapped brings its keyboard: the frame goes there, to the middle.
static bool toKeyboard() {
  collect();
  const Spot* best = nullptr;
  for (int i = 0; i < s_n; i++) {
    const Spot& s = s_spots[i];
    if (s.btn < 0 || !lv_obj_has_class(s.obj, &lv_keyboard_class) || !inView(s.at)) continue;
    lv_area_t k;
    lv_obj_get_coords(s.obj, &k);
    if (!best || abs(s.x - midX(k)) + abs(s.y - midY(k)) < abs(best->x - midX(k)) + abs(best->y - midY(k))) best = &s;
  }
  if (best) stand(best);
  return best != nullptr;
}

// The value a row holds: itself, or what's in it.
static lv_obj_t* valueIn(lv_obj_t* o) {
  if (!o || lv_obj_has_state(o, LV_STATE_DISABLED)) return nullptr;
  if (isValue(o) && (!isChoice(o) || rowOf(o) != o)) return o;   // a toolbar's choice stands beside others: its list only
  if (lv_obj_get_width(o) <= 200 || lv_obj_get_height(o) >= 90) return nullptr;
  for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) {
    lv_obj_t* c = lv_obj_get_child(o, i);
    if (isValue(c) && !lv_obj_has_state(c, LV_STATE_DISABLED)) return c;
  }
  return nullptr;
}
static int pickAt(lv_obj_t* m) {
  for (uint32_t i = 0; i < ((lv_buttonmatrix_t*)m)->btn_cnt; i++) if (lv_buttonmatrix_has_button_ctrl(m, i, LV_BUTTONMATRIX_CTRL_CHECKED)) return (int)i;
  return -1;
}
// The next one of a row of buttons, as a finger on it would; `round`: from the last to the first.
static void pickStep(lv_obj_t* m, int dir, bool round) {
  if (lv_obj_has_state(m, LV_STATE_DISABLED)) return;
  const int n = (int)((lv_buttonmatrix_t*)m)->btn_cnt;
  int i = pickAt(m) + dir;
  if (round) i = (i + n) % n;
  if (i < 0 || i >= n) return;
  lv_buttonmatrix_set_button_ctrl(m, i, LV_BUTTONMATRIX_CTRL_CHECKED);
  lv_buttonmatrix_set_selected_button(m, i);
  if (lv_obj_get_user_flag(m, FLAG_TABS)) lv_refr_now(NULL);   // its name lights up with the key, not once its page is built
  lv_obj_send_event(m, LV_EVENT_VALUE_CHANGED, NULL);   // may rebuild the screen: m is gone after this
}
// Left / Right on a row with a value. False: there's none.
static bool valueStep(lv_obj_t* o, int dir) {
  o = valueIn(o);
  if (!o || lv_obj_has_state(o, LV_STATE_DISABLED)) return false;
  if (isPick(o)) { pickStep(o, dir, false); return true; }
  if (isChoice(o)) {
    const int i = choiceSelected(o) + dir;
    if (i < 0 || i >= choiceOf(o)->count) return true;
    choiceSetSelected(o, i);
  } else {
    if (lv_obj_has_state(o, LV_STATE_CHECKED) == (dir > 0)) return true;
    lv_obj_set_state(o, LV_STATE_CHECKED, dir > 0);
  }
  lv_obj_send_event(o, LV_EVENT_VALUE_CHANGED, NULL);
  return true;
}

// OK on something that takes the arrows: they are its own from here, or no more.
static void give(bool on) {
  if (on == s_given) return;
  s_given = on;
  if (!takesArrows(s_cur.obj)) return;
  uint32_t k = on ? LV_KEY_ENTER : LV_KEY_ESC;
  lv_obj_send_event(s_cur.obj, LV_EVENT_KEY, &k);
}


static bool holds(lv_obj_t* o) {
  for (uint32_t i = 0; i < lv_obj_get_event_count(o); i++)
    if (((int)lv_obj_get_event_dsc(o, i)->filter & ~LV_EVENT_PREPROCESS) == LV_EVENT_LONG_PRESSED) return true;
  return false;
}
static bool taps(lv_obj_t* o) {   // OK let go does something
  for (uint32_t i = 0; i < lv_obj_get_event_count(o); i++) {
    const int f = (int)lv_obj_get_event_dsc(o, i)->filter & ~LV_EVENT_PREPROCESS;
    if (f == LV_EVENT_CLICKED || f == LV_EVENT_SHORT_CLICKED || f == LV_EVENT_VALUE_CHANGED || f == LV_EVENT_ALL) return true;
  }
  return false;
}
// What the keys do here, in the order they lie on the device: OK at the left
// end, the arrows in the middle of the screen, Return at the right. Each a
// small key with the word beside it, on one line with the key's own. A key that
// does more when held has a line of the accent under it; held, it fills, as the
// lock screen's field does: how long is left, and the word is by then what
// holding it does.
static lv_obj_t* s_hints = nullptr;
static bool s_hints_over = false;  // over a keyboard's keys
struct Hint { lv_obj_t *cell, *cap, *key, *what, *mark; int held; };   // `held`: %
static Hint s_hint[3];
// Said first, shown together: a hint said twice in a pass isn't drawn twice.
static struct { const char *key, *what, *hold; } s_hint_say[3];
static int s_hint_down = -1;       // the one whose key is down ...
static uint32_t s_hint_ms = 0;     // ... since
static const uint32_t OK_HOLD_MS = 500, RETURN_HOLD_MS = 800, HOLD_SAYS_MS = 150;
static uint32_t s_hint_hold_ms = 0;   // the keyboard's own, shorter; 0: these
static void hintSet(int i, const char* key, const char* what, const char* hold = nullptr) { s_hint_say[i] = { key, what, hold }; }

// The held key's way to what holding it does, in %; 0 when it is not on one.
static int hintHeld(int i, uint32_t now) {
  if (i != s_hint_down || !s_hint_say[i].what || !s_hint_say[i].hold) return 0;
  const uint32_t ms = now - s_hint_ms, whole = s_hint_hold_ms ? s_hint_hold_ms : i == 2 ? RETURN_HOLD_MS : OK_HOLD_MS;
  return ms < HOLD_SAYS_MS || ms >= whole ? 0 : (int)(ms * 100 / whole);
}
static bool hintText(lv_obj_t* l, const char* t) {
  if (labelShows(l, t)) return false;
  lv_label_set_text(l, t);
  return true;
}
// The ends keep their places, the middle one the middle of the screen, unless
// a neighbour's words reach that far.
static void hintsPlace() {
  static const int GAP = 10;
  lv_obj_update_layout(s_hints);
  const int all = lv_obj_get_content_width(s_hints), w = lv_obj_get_width(s_hint[1].cell);
  const int from = lv_obj_is_hidden(s_hint[0].cell) ? 0 : lv_obj_get_width(s_hint[0].cell) + GAP;
  const int to = all - (lv_obj_is_hidden(s_hint[2].cell) ? 0 : lv_obj_get_width(s_hint[2].cell) + GAP) - w;
  int x = (all - w) / 2;
  if (x > to) x = to;
  if (x < from) x = from;
  lv_obj_align(s_hint[1].cell, LV_ALIGN_LEFT_MID, x, 0);
}
static void hintsShow() {
  if (!s_hints || lv_obj_is_hidden(s_hints)) return;
  const uint32_t now = millis();
  bool moved = false;
  for (int i = 0; i < 3; i++) {
    const Hint& h = s_hint[i];
    const auto& say = s_hint_say[i];
    const int held = hintHeld(i, now);
    if (lv_obj_is_hidden(h.cell) == (say.what != nullptr)) { lv_obj_set_hidden(h.cell, !say.what); moved = true; }
    if (!say.what) continue;
    if (hintText(h.key, say.key)) {
      moved = true;
      lv_obj_set_style_text_letter_space(h.key, (uint8_t)say.key[0] >= 0x80 ? 3 : 0, 0);   // arrows apart
    }
    if (hintText(h.what, held ? say.hold : say.what)) moved = true;
    setBgColor(h.cap, i == s_hint_down ? theme::LIT : theme::SURFACE_2);
    show(h.mark, say.hold && i == 0 && !s_hints_over);   // Return's (Home, from anywhere) shows only as it is held
    const int fills = s_hints_over ? 0 : held;
    if (h.held != fills) { s_hint[i].held = fills; lv_obj_invalidate(h.cap); }
  }
  if (moved) hintsPlace();
}
static void onCapDraw(lv_event_t* e) {
  const Hint* h = (const Hint*)lv_event_get_user_data(e);
  drawHeld(lv_event_get_layer(e), h->cap, h->held, theme::ACCENT, 4);
}
// Which key is down, every pass: its cap lights up at once.
static void hintsPress(uint8_t held, uint32_t now) {
  const int i = held & PAD_OK ? 0 : held & PAD_RETURN ? 2 : held ? 1 : -1;
  const bool same = i == s_hint_down;
  if (!same) { s_hint_down = i; s_hint_ms = now; }
  if (!same || (i >= 0 && s_hint_say[i].hold && now - s_hint_ms < RETURN_HOLD_MS + 100)) hintsShow();
}
// Along the bottom of the screen, or over the keys of the keyboard `kbd`: there
// words only, as small keys would be lost among those, and the key held fills.
static void hints(bool on, lv_obj_t* kbd = nullptr) {
  if (!keysUi()) on = false;
  s_hint_hold_ms = 0;
  if (!s_hints) {
    if (!on) return;
    s_hints = lv_obj_create(lv_layer_sys());
    lv_obj_remove_style_all(s_hints);
    lv_obj_set_clickable(s_hints, false);
    lv_obj_set_scrollable(s_hints, false);
    lv_obj_set_size(s_hints, LV_PCT(100), theme::hintsH());
    lv_obj_set_style_bg_opa(s_hints, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(s_hints, 4, 0);
    for (int i = 0; i < 3; i++) {
      Hint& h = s_hint[i];
      h.cell = lv_obj_create(s_hints);
      lv_obj_remove_style_all(h.cell);
      lv_obj_set_clickable(h.cell, false);
      lv_obj_set_size(h.cell, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
      lv_obj_set_flex_flow(h.cell, LV_FLEX_FLOW_ROW);
      lv_obj_set_flex_align(h.cell, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
      lv_obj_set_style_pad_column(h.cell, 5, 0);
      lv_obj_align(h.cell, i == 0 ? LV_ALIGN_LEFT_MID : i == 1 ? LV_ALIGN_CENTER : LV_ALIGN_RIGHT_MID, 0, 0);
      h.cap = lv_obj_create(h.cell);
      lv_obj_remove_style_all(h.cap);
      lv_obj_set_clickable(h.cap, false);
      lv_obj_set_scrollable(h.cap, false);
      lv_obj_set_size(h.cap, LV_SIZE_CONTENT, theme::hintsH() - 2);
      lv_obj_set_style_radius(h.cap, 4, 0);
      lv_obj_set_style_pad_hor(h.cap, 5, 0);
      lv_obj_set_style_bg_opa(h.cap, LV_OPA_COVER, 0);
      lv_obj_set_style_bg_color(h.cap, lv_color_hex(theme::SURFACE_2), 0);
      lv_obj_add_event_cb(h.cap, onCapDraw, LV_EVENT_DRAW_POST, (void*)&h);
      h.key = label(h.cap, "", &ui_font_12, theme::TEXT);
      lv_obj_align(h.key, LV_ALIGN_LEFT_MID, 0, -1);
      h.mark = lv_obj_create(h.cap);
      lv_obj_remove_style_all(h.mark);
      lv_obj_set_clickable(h.mark, false);
      lv_obj_set_ignore_layout(h.mark, true);
      lv_obj_set_size(h.mark, LV_PCT(100), 2);   // as wide as the word on it
      lv_obj_set_style_radius(h.mark, 1, 0);
      lv_obj_set_style_bg_opa(h.mark, LV_OPA_COVER, 0);
      lv_obj_set_style_bg_color(h.mark, lv_color_hex(theme::ACCENT), 0);
      lv_obj_align(h.mark, LV_ALIGN_BOTTOM_MID, 0, -1);
      h.what = label(h.cell, "", THEME_FONT_SMALL, theme::TEXT_MUTED);
      lv_obj_set_style_translate_y(h.what, -2, 0);   // on the line of the key's own
      lv_obj_set_hidden(h.cell, true);
    }
  }
  show(s_hints, on);
  if (!on) return;
  lv_area_t k;
  if (kbd) lv_obj_get_coords(kbd, &k);
  lv_obj_set_y(s_hints, kbd ? k.y1 : lv_display_get_vertical_resolution(NULL) - theme::hintsH());
  if (s_hints_over != (kbd != nullptr)) {
    s_hints_over = kbd != nullptr;
    for (Hint& h : s_hint) {
      lv_obj_set_style_bg_opa(h.cap, kbd ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
      lv_obj_set_style_pad_hor(h.cap, kbd ? 2 : 5, 0);
    }
  }
  setBgColor(s_hints, kbd ? theme::BG : theme::SURFACE);
  for (Hint& h : s_hint) if (!lv_color_eq(lv_obj_get_style_bg_color(h.mark, LV_PART_MAIN), lv_color_hex(theme::ACCENT))) setBgColor(h.mark, theme::ACCENT);
  if (gallery::s_view && s_root == gallery::s_view) {
    hintSet(0, "OK", TR("options"));
    hintSet(1, LV_SYMBOL_LEFT LV_SYMBOL_RIGHT, gallery::s_n > 1 ? TR("browse") : nullptr);
    hintSet(2, LV_SYMBOL_NEW_LINE, TR("back"), TR("home"));
    return;
  }
#if FEAT_KID_MODE
  lv_obj_t* o = s_cur.obj && (!s_ui->kidModeActive() || inView(s_cur.at) || glide::s_to) ? s_cur.obj : nullptr;
#else
  lv_obj_t* o = s_cur.obj;
#endif
  lv_obj_t* v = valueIn(o);
  const bool wide = o && lv_area_get_width(&s_cur.at) > 200;
  const bool more = s_root == lv_screen_active() && options::any();   // Up at the top, or OK held where nothing else is
  if (s_hdr_grip) {
    const lv_color_t c = lv_color_hex(more ? theme::ACCENT : theme::LIT);
    if (!lv_color_eq(lv_obj_get_style_bg_color(s_hdr_grip, LV_PART_MAIN), c)) lv_obj_set_style_bg_color(s_hdr_grip, c, 0);
#if FEAT_KID_MODE
    show(s_hdr_grip, s_root == lv_screen_active() && !s_ui->kidModeActive());
#else
    show(s_hdr_grip, s_root == lv_screen_active());
#endif
  }
  const char *ok = nullptr, *hold = nullptr;
  const bool sw = qpanel::stripAt(o);
  const bool rolls = sideways(o);
  if (o && (slides(s_cur) || rolls)) ok = nullptr;
  else if (o && o == s_tabs) ok = nullptr;
  else if (takesArrows(o)) ok = s_given ? TR("done") : TR("change");
  else if (o && lv_obj_has_class(o, &lv_textarea_class)) ok = TR("write");
  else if (o && v == o) ok = isChoice(o) ? TR("list") : isPick(o) ? TR("next") : TR("on / off");
  else if (sw) ok = TR("switch"), hold = TR("settings");
  else if (o) ok = wide || gallery::isCell(o) ? TR("open") : TR("select");
  else if (more) ok = TR("options");
  if (o && ok && !hold && !takesArrows(o) && !(v == o && isPick(o)) && ((holds(o) && taps(o)) || (more && (s_cur.btn >= 0 || !holds(o))))) hold = TR("options");   // as pollKeys() has it
  hintSet(0, "OK", ok, hold);
  if (s_given) hintSet(1, LV_SYMBOL_LEFT LV_SYMBOL_UP LV_SYMBOL_DOWN LV_SYMBOL_RIGHT, TR("change"));
  else if (rolls) hintSet(1, LV_SYMBOL_LEFT LV_SYMBOL_RIGHT, TR("scroll"));
  else hintSet(1, LV_SYMBOL_LEFT LV_SYMBOL_RIGHT, v || (o && slides(s_cur)) ? TR("change") : s_tabs && (!o || o == s_tabs || !towards(PAD_LEFT) || !towards(PAD_RIGHT)) ? TR("tabs") : nullptr);
  if (more && o && !s_given && !v && !rolls && !(o && slides(s_cur)) && !s_tabs) hintSet(1, LV_SYMBOL_UP, TR("options"));
  if (s_ui->onHome() && s_root == lv_screen_active()) {
    if (home::s_edit) {
      hintSet(0, "OK", home::s_carry >= 0 ? TR("put down") : ok && home::editPos(o) >= 0 ? TR("show / hide") : ok, home::s_carry < 0 && ok && home::editPos(o) >= 0 ? TR("move") : nullptr);
      hintSet(1, "", nullptr);
      hintSet(2, LV_SYMBOL_NEW_LINE, TR("done"));
      return;
    }
    if (home::s_page == home::CLOCK && !o) hintSet(0, "OK", TR("apps"), s_ui->kidModeActive() ? nullptr : TR("options"));
    hintSet(1, LV_SYMBOL_LEFT LV_SYMBOL_RIGHT, TR("pages"));
    if (!s_ui->kidModeActive() && home::s_page == home::CLOCK && !o && millis() / 3000 & 1) hintSet(2, LV_SYMBOL_DOWN, TR("clock"));   // room for one at a time
    else if (home::s_page == home::CLOCK) hintSet(2, LV_SYMBOL_UP, s_ui->kidModeActive() ? nullptr : TR("switches"));
    else hintSet(2, LV_SYMBOL_NEW_LINE, TR("clock"));
    return;
  }
  if (s_ui->usbPanelUp() && lvport::usbDriveOn()) { hintSet(2, "", nullptr); return; }   // till the computer gives the card back
  hintSet(2, LV_SYMBOL_NEW_LINE, s_given ? TR("done") : s_root == lv_screen_active() || areas::s_sel ? TR("back") : TR("close"), TR("home"));
}

// Writing (KeyGrid.h).
static void gridHints() {
  hints(kb::gridSays(), kb::s_g->kbd);
  if (!kb::gridSays()) return;
  s_hint_hold_ms = kb::GRID_HOLD_MS;
  const kb::GridSay say = kb::gridSay();
  hintSet(0, "OK", say.ok, say.hold);
  hintSet(1, "", nullptr);
  hintSet(2, LV_SYMBOL_NEW_LINE, say.back, say.back_hold);
  hintsShow();
}

// On the map (MapKeys.h).
static void mapHints() {
  static uint32_t at = 0;
  const uint32_t now = millis();
  const bool wheel = mapkeys::s_wheel != nullptr, card = navmap::s_card;
  if (s_hints && !lv_obj_is_hidden(s_hints) && now - at < 120) return;
  at = now;
  s_root = lv_screen_active();
  hints(true);
  const char* name = areas::s_sel ? nullptr : s_ui->mapCrossName();
#if FEAT_KID_MODE
  if (s_ui->kidModeActive()) {
    hintSet(0, "OK", wheel ? nullptr : TR("zoom"), nullptr);
    if (wheel) hintSet(1, "", nullptr); else hintSet(1, LV_SYMBOL_LEFT LV_SYMBOL_UP LV_SYMBOL_DOWN LV_SYMBOL_RIGHT, TR("move"));
    hintSet(2, LV_SYMBOL_NEW_LINE, wheel ? TR("close") : TR("back"), TR("home"));
    hintsShow();
    return;
  }
#endif
  if (card) hintSet(0, "OK", wheel ? TR("options") : TR("zoom"), wheel ? nullptr : TR("options"));
  else hintSet(0, "OK", mapkeys::corners() ? TR("corner") : wheel ? name ? name : mapkeys::bar() ? TR("bar") : TR("waypoints") : s_ui->mapPicksRoute() && name ? name : TR("zoom, tools"), wheel || s_ui->mapPicksRoute() ? nullptr : mapkeys::corners() ? TR("zoom") : TR("waypoint"));
  if (wheel) hintSet(1, "", nullptr); else hintSet(1, LV_SYMBOL_LEFT LV_SYMBOL_UP LV_SYMBOL_DOWN LV_SYMBOL_RIGHT, TR("move"));
  hintSet(2, LV_SYMBOL_NEW_LINE, wheel ? TR("close") : TR("back"), TR("home"));
  hintsShow();
}

#if HAS_SDR
// On the FM radio, the spectrum (SdrScreen.h) the balloons (SondeScreen.h) and the scanner (ScanScreen.h).
static void sdrHints(bool fm, bool balloon, bool scan, bool aircraft) {
  static uint32_t at = 0;
  const uint32_t now = millis();
  if (s_hints && !lv_obj_is_hidden(s_hints) && now - at < 120) return;
  at = now;
  s_root = lv_screen_active();
  hints(true);
  if (scan) {
    const bool heard = scanview::s_scan.heard();
    const bool hand = scanview::s_hand, digits = scanview::s_digit >= 0;
    hintSet(0, "OK", digits ? TR("done") : hand ? TR("set MHz") : !heard ? TR("options") : scanview::s_scan.holding() ? TR("go on") : TR("stay"), heard || hand ? TR("options") : nullptr);
    if (now / 3000 & 1) hintSet(1, LV_SYMBOL_UP LV_SYMBOL_DOWN, digits ? TR("change") : TR("volume"));
    else hintSet(1, LV_SYMBOL_LEFT LV_SYMBOL_RIGHT, digits ? TR("digit") : hand ? TR("channel") : heard ? TR("next one") : TR("band"));
    hintSet(2, LV_SYMBOL_NEW_LINE, TR("back"), TR("home"));
    hintsShow();
    return;
  }
  if (aircraft) {
    hintSet(0, "OK", airview::picked() ? TR("map") : TR("options"), airview::picked() ? TR("options") : nullptr);
    if (now / 3000 & 1) hintSet(1, LV_SYMBOL_UP LV_SYMBOL_DOWN, TR("zoom"));
    else hintSet(1, LV_SYMBOL_LEFT LV_SYMBOL_RIGHT, TR("others"));
    hintSet(2, LV_SYMBOL_NEW_LINE, TR("back"), TR("home"));
    hintsShow();
    return;
  }
  if (balloon) {
    hintSet(0, "OK", sondeview::shown() ? TR("map") : TR("options"), sondeview::shown() ? TR("options") : nullptr);
    if (sondeview::s_n) hintSet(1, LV_SYMBOL_LEFT LV_SYMBOL_RIGHT, TR("others")); else hintSet(1, "", nullptr);
    hintSet(2, LV_SYMBOL_NEW_LINE, TR("back"), TR("home"));
    hintsShow();
    return;
  }
  const bool sweep = !fm && specview::SPANS[specview::s_span];
  hintSet(0, "OK", sweep ? TR("listen") : tuner::s_muted ? TR("sound on") : TR("mute"), TR("options"));
  if (now / 3000 & 1) hintSet(1, LV_SYMBOL_UP LV_SYMBOL_DOWN, fm ? TR("volume") : TR("zoom"));   // room for one pair at a time
  else hintSet(1, LV_SYMBOL_LEFT LV_SYMBOL_RIGHT, TR("tune"));
  hintSet(2, LV_SYMBOL_NEW_LINE, TR("back"), TR("home"));
  hintsShow();
}
#endif

#if HAS_WIDE_RX
static void wideHints() {   // WideScreen.h
  static uint32_t at = 0;
  const uint32_t now = millis();
  if (s_hints && !lv_obj_is_hidden(s_hints) && now - at < 120) return;
  at = now;
  s_root = lv_screen_active();
  hints(true);
  hintSet(0, "OK", wideview::s_held ? TR("go on") : TR("stop"), TR("options"));
  if (now / 3000 & 1) hintSet(1, LV_SYMBOL_UP LV_SYMBOL_DOWN, TR("band"));
  else hintSet(1, LV_SYMBOL_LEFT LV_SYMBOL_RIGHT, TR("channel"));
  hintSet(2, LV_SYMBOL_NEW_LINE, TR("back"), TR("home"));
  hintsShow();
}
#endif

}  // namespace keynav
#ifdef SIM_PLATFORM
extern "C" EMSCRIPTEN_KEEPALIVE void sim_keys_ui(int on) {   // the screens laid out for them, from the next one on
  if (s_keys_ui == (on != 0)) return;
  if (!lv_display_get_default()) { s_keys_ui = on != 0; return; }   // before setup(): from the first one
  keynav::frameHide();
  s_keys_ui = on != 0;
  theme::setAccent(theme::s_accent);
  theme::install(lv_display_get_default());
}
extern "C" EMSCRIPTEN_KEEPALIVE void sim_keys(int held) { keynav::s_sim_keys = (uint8_t)held; }
#endif

void UITask::keyArrow(uint8_t key, bool fresh) {
  using namespace keynav;
  // A slider with a value: sideways changes it.
  if ((key == PAD_LEFT || key == PAD_RIGHT) && slides(s_cur) && !slideBarSpot(s_cur)) {
    const int32_t lo = lv_slider_get_min_value(s_cur.obj), hi = lv_slider_get_max_value(s_cur.obj);
    const int32_t v = lv_slider_get_value(s_cur.obj), big = (hi - lo) / 20;
    const int32_t step = big < 2 || v - lo < 2 * big + (key != PAD_RIGHT) ? 1 : big;   // finer at the low end: there each one shows
    lv_slider_set_value(s_cur.obj, v + (key == PAD_RIGHT ? step : -step), LV_ANIM_OFF);
    lv_obj_t* o = s_cur.obj;
    bool gone = false;   // the value may build the screen again
    auto note = [](lv_event_t* e) { *(bool*)lv_event_get_user_data(e) = true; };
    lv_obj_add_event_cb(o, note, LV_EVENT_DELETE, &gone);
    lv_obj_send_event(o, LV_EVENT_VALUE_CHANGED, NULL);
    if (!gone) { lv_obj_remove_event_cb_with_user_data(o, note, &gone); lv_obj_send_event(o, LV_EVENT_RELEASED, NULL); }
    return;
  }
  const bool side = key == PAD_LEFT || key == PAD_RIGHT;
  if (side && gallery::s_view && (keysUi() || lv_obj_is_hidden(gallery::s_view_bar))) { galleryStep(key == PAD_RIGHT ? 1 : -1); return; }   // a picture, whole
  if (s_given) {
    uint32_t k = key == PAD_UP ? LV_KEY_UP : key == PAD_DOWN ? LV_KEY_DOWN : key == PAD_LEFT ? LV_KEY_LEFT : LV_KEY_RIGHT;
    s_key_taken = false;
    lv_obj_send_event(s_cur.obj, LV_EVENT_KEY, &k);
    if (s_key_taken) return;
  }
  if (side && s_cur.btn < 0 && sideways(s_cur.obj)) {   // at its end it stays: the tabs are up from it
    const int step = lv_obj_get_content_width(s_cur.obj) / 3;
    glide::page(s_cur.obj, key == PAD_RIGHT ? step : -step, 2 * step, true);
    return;
  }
  if (keysUi() && side && s_cur.obj && s_cur.btn < 0 && valueStep(s_cur.obj, key == PAD_RIGHT ? 1 : -1)) return;
  if (home::s_edit && _screen == SCR_HOME && home::s_carry >= 0) { homeCarry(key == PAD_UP ? -home::COLS : key == PAD_DOWN ? home::COLS : key == PAD_LEFT ? -1 : 1); return; }
  if (!s_cur.obj && key == PAD_DOWN) {
    if (const Spot* f = first(true)) { stand(f, true); return; }
  }
  if (!side && !s_given && s_cur.obj && s_cur.btn < 0) {   // a message longer than the page: to its end first
    lv_obj_t *row = rowOf(s_cur.obj), *box = scrollsOn(lv_obj_get_parent(row), key);
    if (box && glide::readOn(row, box, key == PAD_DOWN)) return;
  }
  const Spot* s = s_cur.obj ? towards(key) : nullptr;
  if (side && !s && s_tabs) { pickStep(s_tabs, key == PAD_RIGHT ? 1 : -1, false); return; }
  if ((key == PAD_UP || key == PAD_DOWN) && s && !inView(s->at) && lv_obj_get_screen(s->obj) != lv_screen_active() && s_root == lv_screen_active()) s = nullptr;
  if (s_given) {   // from the hours on to the minutes; from one alone it goes nowhere
    if (!s || !takesArrows(s->obj)) return;
    give(false);
    stand(s, true);
    give(true);
    return;
  }
  if (s) { stand(s, true, key == PAD_UP); return; }
  const bool plain = s_root == lv_screen_active();
  if (key == PAD_UP || key == PAD_DOWN) {
    if (scrollOn(key)) return;
    if (key != PAD_UP || !plain || !fresh) return;   // held all the way up, it stops at the top
    if (keysUi()) { if (_header || _screen == SCR_HOME) options::open(false); }
    else if (_screen == SCR_HOME && !kidModeActive()) lvport::fakeTouch(160, 4, 160, 190, 220);   // the quick panel
  } else if (plain && _screen == SCR_HOME) {
    s_cur.obj = nullptr;   // another page: its first thing
    s_left[SCR_HOME] = {};
    setHomePage(home::s_page + (key == PAD_RIGHT ? 1 : -1));
  }
}

// The app in hand moved by `by` places, the frame with it.
void UITask::homeCarry(int by) {
  using namespace home;
  const int to = LV_CLAMP(0, s_carry + by, APP_COUNT - 1);
  if (to == s_carry) return;
  homeAppDrop(s_carry, to);
  s_carry = to;
  if (APPS + to / PER_PAGE != s_page) setHomePage(APPS + to / PER_PAGE);
  keynav::collect();
  for (int i = 0; i < keynav::s_n; i++) if (editPos(keynav::s_spots[i].obj) == to) keynav::stand(&keynav::s_spots[i]);
}

void UITask::keyReturn() {
  if (usbPanelUp()) { if (!lvport::usbDriveOn()) usbTap(false); }   // over every screen; lent, it stays till the card is back
  else if (keynav::s_given) { keynav::look(_screen); keynav::give(false); }
  else if (gallery::s_view && keysUi()) {   // to the thumbnail of the one looked at last
    if (options::isOpen()) { options::close(); return; }
    galleryCloseView();
    if (lv_obj_t* c = gallery::lastCell()) { lv_obj_update_layout(c); lv_obj_get_coords(c, &keynav::s_left[SCR_GALLERY]); keynav::s_on_tabs = false; }
  }
  else if (gallery::s_view && gallery::s_view_bar && !lv_obj_is_hidden(gallery::s_view_bar)) lv_obj_set_hidden(gallery::s_view_bar, true);
  else if (mapWheelOpen()) mapWheel(false);
  else if (mapkeys::s_on_bar && mapkeys::bar() && !areaSelecting()) mapkeys::s_on_bar = false;
  else if (powerMenuOpen()) powerMenuClose();
  else if (sosViewOpen()) sosButton();
  else if (pinReturn() || locked()) return;
#if HAS_SDR
  else if (_screen == SCR_SCAN && !quickPanelOpen() && scanview::digitDone()) return;
#endif
  else if (flashlightOn()) flashlightClose();
  else if (_screen == SCR_HOME && home::s_edit && !quickPanelOpen()) homeEdit(false);
  else if (_screen == SCR_HOME && !_nav_overlay && !quickPanelOpen() && !options::isOpen() && !s_pick_overlay) {
    keynav::s_cur.obj = nullptr;   // the clock at rest
    keynav::s_left[SCR_HOME] = {};
    goHome();
  }
  else if (_screen == SCR_MAP && !_nav_overlay && !quickPanelOpen() && !options::isOpen() && !s_pick_overlay && areaStepBack()) return;
  else back();
}

bool UITask::hintsWanted() {
  return (_header || _screen == SCR_MAP || _screen == SCR_HOME) && !(gallery::s_view && lv_obj_is_hidden(gallery::s_view_bar)) && !locked() && !powerMenuOpen() &&
         !sosViewOpen() && !flashlightOn() && !quickPanelOpen() && !(_header && lv_obj_is_hidden(_header)) && !splash::up();
}

// What pollKeys() does now and then, for a screen's first frame (firstFrame()).
void UITask::keysFirstLook() {
  using namespace keynav;
  if (!keysUi() || !s_shown || s_pressing) return;
  lv_obj_t* root = findRoot();
  if (kb::writing(root) || mapKeysOn(root)) return;
#if HAS_SDR
  if (sdrKeysOn(root)) return;
#endif
#if HAS_WIDE_RX
  if (wideKeysOn(root)) return;
#endif
  look(_screen);
  hints(hintsWanted());
  hintsShow();
  if (s_cur.obj && inView(s_cur.at)) framePlace(); else frameHide();
}

void UITask::pollKeys() {
  using namespace keynav;
  static bool swallow = false;       // held since the screen was off
  static uint32_t return_ms = 0;     // when it went down
  static bool returning = false;
  static uint32_t to_kb = 0;         // a field was pressed: its keyboard is on its way
  static uint32_t edit_ms = 0;       // OK went down on an app being arranged
  static bool editing = false;
  static bool on_field = false;      // OK is down on one
  static uint32_t ok_ms = 0;         // when it went down ...
  static bool on_clock = false;      // OK is down on Home's clock
  static bool to_options = false;    // ... where holding it brings the screen's options
  const uint32_t now = millis();
  s_looked = false;
  const uint8_t held = keys(), down = held & ~s_keys, up = s_keys & ~held;
  s_keys = held;
  powermenu::s_return_down = held & PAD_RETURN;
  if (_asleep || swallow) hintsPress(0, now);
  else hintsPress(held, now);
  if (_asleep) { hints(false); swallow = held != 0; if (s_pressing) { s_pressing = false; lvport::ledTouchUp(); } return; }   // a pocket's: only the power button wakes it
  if (swallow) { swallow = held != 0; return; }
  if (splash::up() && (down & (uint8_t)~PAD_RETURN)) { splash::dismiss(); swallow = true; return; }   // as a tap; Return may be the CLI rescue's
  if (keysUi() && !s_shown) { s_shown = true; s_cur.obj = nullptr; }   // there's no finger to wait for

  if (down & (PAD_OK | PAD_RETURN)) glide::finish();   // it presses where the thing is
  if (down) {
    lv_display_trigger_activity(NULL);
    lvport::cpuSlow(false);
    userInput();
    if (_core->clock.isRinging()) { ringKey(); swallow = true; return; }
    if (!s_shown) {   // the first one only brings the frame, but for OK and Return
      s_shown = true;
      s_cur.obj = nullptr;
      s_repeat_ms = now + REPEAT_AFTER_MS;
      look(_screen);
      if (down & (PAD_UP | PAD_DOWN | PAD_LEFT | PAD_RIGHT)) { framePlace(); return; }
    }
  }
#if UI_TOUCH
  // A real finger: the frame isn't needed.
  lv_indev_t* in = lv_indev_get_next(NULL);
  if (s_shown && !s_pressing && in && lv_indev_get_state(in) == LV_INDEV_STATE_PRESSED && !lvport::fakeDown()) { s_shown = false; glide::stop(); frameHide(); return; }
#endif
  if (!s_shown) return;
  if (kb::writing(findRoot())) {   // writing: the keys are its own (KeyGrid.h, KeyPad.h)
    frameHide();
    s_cur.obj = nullptr;
    if (down & PAD_RETURN) powermenu::s_return = true;
    kb::keys(held, down, up, now, !powermenu::s_return);
    if (up & PAD_RETURN) powermenu::s_return = false;
    if (kb::writing(findRoot()) && kb::s_on_grid) gridHints(); else hints(false);   // KeyPad.h has its own round its keys
    return;
  }

  // Drawn where the thing is now: the page scrolls, rows come and go.
  // Now and then only while nobody presses anything, but for another screen.
  static uint32_t key_ms = 0;
  static lv_obj_t* scr = nullptr;
  if (held) key_ms = now;
  if (scr != lv_screen_active()) { scr = lv_screen_active(); key_ms = now; }
  const bool map = mapKeysOn(findRoot());
#if HAS_SDR
  bool sdr = sdrKeysOn(findRoot());
#else
  bool sdr = false;
#endif
#if HAS_WIDE_RX
  const bool wide = wideKeysOn(findRoot());
  sdr |= wide;
#endif
  if (map || sdr) s_given = false;
  if (map || sdr || (glide::active() && !down) ? false : down || _next_frame.due(now - key_ms < 1500 ? 60 : 300)) {   // a key held looks for itself, below
    if (home::s_news_new && _screen == SCR_HOME && (now - key_ms > 3000 || !s_cur.obj)) {   // nobody at the keys: OK opens it
      s_cur.obj = nullptr;
      s_left[SCR_HOME] = {};
      home::s_news_new = false;
    }
    look(_screen);
    hints(hintsWanted());
    hintsShow();
  }

  if (to_kb && (toKeyboard() || now - to_kb > 600)) to_kb = 0;
  if (down & PAD_RETURN) { return_ms = now; returning = powermenu::s_return = true; }
  if (!powermenu::s_return) returning = false;   // it went into a screenshot
  if ((held & PAD_RETURN) && returning && now - return_ms >= 800) {   // held: Home, from anywhere
    returning = powermenu::s_return = false;
    if (now - _ui_started_ms < 8000) {   // in the first seconds: CLI rescue, as the other boards' button
#if FEAT_KID_MODE
      if (!kidModeActive()) {
        the_mesh.enterCLIRescue();
        showToast(TR("CLI rescue on the USB serial"), 4000);
      }
#else
      the_mesh.enterCLIRescue();
      showToast(TR("CLI rescue on the USB serial"), 4000);
#endif
    } else if (!locked()) { powerMenuClose(); goHome(); s_looked = false; }
  }
  if ((up & PAD_RETURN) && returning) { returning = powermenu::s_return = false; s_back = true; keyReturn(); s_looked = false; }

  if (map) {
    s_cur.obj = nullptr;
    mapHints();
    frameHide();
    mapKeys(held, down, up, now);
    swallow = held && !mapKeysOn(findRoot());   // the key that opened a popup isn't one in it
    return;
  }
#if HAS_WIDE_RX
  if (wide) {
    s_cur.obj = nullptr;
    keynav::wideHints();
    frameHide();
    wideKeys(held, down, up, now);
    swallow = held && !wideKeysOn(findRoot());
    return;
  }
#endif
#if HAS_SDR
  if (sdr) {
    s_cur.obj = nullptr;
    keynav::sdrHints(_screen == SCR_FM, _screen == SCR_SONDE, _screen == SCR_SCAN, _screen == SCR_AIR);
    frameHide();
    sdrKeys(held, down, up, now);
    swallow = held && !sdrKeysOn(findRoot());
    return;
  }
#endif
  if (editing && _screen == SCR_HOME && home::s_edit) {
    const int pos = home::editPos(s_cur.obj);
    const bool hold = (held & PAD_OK) && now - edit_ms >= 500;
    if (!hold && !(up & PAD_OK)) return;
    editing = false;
    if (home::s_carry >= 0) home::s_carry = -1;
    else if (hold) home::s_carry = pos;
    else if (pos >= 0) homeAppToggle(pos);
    return;
  }
  editing = false;
  if ((down & PAD_OK) && !s_cur.obj && keysUi() && _screen == SCR_HOME && home::s_page == home::CLOCK && s_root == lv_screen_active()) {
    ok_ms = now;   // let go: the apps; held: what the page shows
    on_clock = true;
    return;
  }
  if (on_clock) {
    const bool held_on = (held & PAD_OK) && now - ok_ms >= 500;
    if (!held_on && !(up & PAD_OK)) return;
    on_clock = false;
    if (held_on) {
#if FEAT_KID_MODE
      if (!kidModeActive()) { swallow = true; options::open(); }
#else
      swallow = true; options::open();
#endif
    }
    else setHomePage(home::APPS);
    return;
  }
  if ((down & PAD_OK) && gallery::s_view && s_root == gallery::s_view && keysUi()) { swallow = true; options::open(); return; }
  if ((down & PAD_OK) && !s_cur.obj && gallery::s_view) { lv_obj_set_hidden(gallery::s_view_bar, false); return; }   // its bar
  if ((down & PAD_OK) && !s_cur.obj && keysUi() && s_root == lv_screen_active() && options::any()) {   // nothing to press but those
    swallow = true;
    options::open();
    return;
  }
  if ((down & PAD_OK) && s_cur.obj && inView(s_cur.at)) {
    if (s_cur.obj == s_tabs) { keyArrow(PAD_DOWN, true); return; }   // into the page
    if (takesArrows(s_cur.obj)) { give(!s_given); framePlace(); return; }
    if (keysUi() && s_cur.btn < 0 && isPick(s_cur.obj)) {
      pickStep(s_cur.obj, 1, true);
      return;
    }
    if (home::s_edit && _screen == SCR_HOME && home::editPos(s_cur.obj) >= 0) {   // arranging: no finger to drag with
      edit_ms = now;
      editing = true;
      return;
    }
    if (slideBarSpot(s_cur)) {
      const int h = lv_area_get_height(&s_cur.at);
      lvport::fakeTouch(s_cur.at.x1 + h / 2, s_cur.y, s_cur.at.x2, s_cur.y, SLIDE_MS);
    } else {
      lvport::ledTouch(s_cur.x, s_cur.y);
    }
    if (keysUi() && s_cur.btn < 0 && holds(s_cur.obj) && !taps(s_cur.obj)) {   // all it has is its menu: no need to hold
      swallow = true;
      lvport::ledTouchUp();
      lv_obj_send_event(s_cur.obj, LV_EVENT_LONG_PRESSED, NULL);
      return;
    }
    s_pressing = true;
    ok_ms = now;
    to_options = s_root == lv_screen_active() && options::any() && !(s_cur.btn < 0 && holds(s_cur.obj));
    on_field = s_cur.btn < 0 && lv_obj_has_class(s_cur.obj, &lv_textarea_class);
  } else if (s_pressing && (held & PAD_OK)) {
    if (to_options && now - ok_ms >= 500) {   // the screen's options, wherever in it
      s_pressing = to_options = false;
      swallow = true;
      if (lv_indev_t* dev = lv_indev_get_next(NULL)) { lv_indev_reset(dev, NULL); lv_indev_wait_release(dev); }   // not a press as well
      lvport::ledTouchUp();
      options::open();
      return;
    }
    lvport::ledTouchKeep();
  }
  if (s_pressing && !(held & PAD_OK)) {
    s_pressing = false;
    lvport::ledTouchUp();
    lvport::fakeTouchDrop();   // a slide let go halfway springs back
    to_kb = on_field ? now : 0;   // not s_cur.obj: the screen may be another by now
  }

  const uint8_t arrow = held & (PAD_UP | PAD_DOWN | PAD_LEFT | PAD_RIGHT);
  if (arrow && !(arrow & (arrow - 1)) && !(held & PAD_OK)) {   // one of them
    s_stood = false;
    if (down & arrow) { keyArrow(arrow, true); s_repeat_ms = now + REPEAT_AFTER_MS; }
    else if ((int32_t)(now - s_repeat_ms) >= 0) { look(_screen); keyArrow(arrow, false); s_repeat_ms = now + REPEAT_MS; }
    s_looked = false;
    if (s_stood && findRoot() == s_root) { s_on_tabs = s_tabs && s_cur.obj == s_tabs; hints(hintsWanted()); hintsShow(); }   // not once the page has come to rest
  }
  if (glide::s_to && s_cur.obj) { if (!keysUi()) { lv_obj_get_coords(glide::s_to, &s_cur.at); framePlace(); } return; }   // on its way into view
  if (s_shown && s_cur.obj && shows(s_cur.at)) framePlace(); else frameHide();
}
#else

void UITask::pollKeys() {}
void UITask::keysFirstLook() {}
#endif
