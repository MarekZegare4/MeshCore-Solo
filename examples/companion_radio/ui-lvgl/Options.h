#pragma once
// A screen's options, where it is worked with keys (keysUi(), Board.h). What a
// touch screen spreads round its title bar and over its list -- buttons, a
// filter, an order, a search -- would there be things to walk through on the
// way to the list. They stay where they are made, out of sight, and come
// together in the one panel pulled down from the top of any screen: the quick
// panel's switches in a row and the brightness (QuickPanel.h), always the same, and under them, by
// the screen's name, its options. Up at the top of the screen brings
// it, or OK held, which starts on the options (KeyNav.h). The options' rows are
// theirs: a button is pressed from here, a choice changed with Left and Right
// or from its list.
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp after Widgets.h.

namespace qpanel { static void strip(lv_obj_t* panel); }   // QuickPanel.h

namespace options {

struct Item { lv_obj_t* o; bool choice; char name[32]; };
static const int MAX = 8;
static Item s_item[MAX];
static int s_n = 0;
static lv_obj_t* s_sheet = nullptr;
static char s_title[40] = "";      // whose they are, where it isn't the screen's (a picture, a trail on the map); empty: the screen's
static lv_obj_t* s_start = nullptr;  // where the keys begin in the sheet
static lv_obj_t* s_row[MAX];        // a button's text in the sheet: it may ask before it does something

static void onGone(lv_event_t* e) {
  for (int i = 0; i < s_n; i++) if (s_item[i].o == lv_event_get_target_obj(e)) {
    for (int k = i + 1; k < s_n; k++) s_item[k - 1] = s_item[k];
    s_n--;
    return;
  }
}
// `name`: what a button with an icon alone does, or what a choice is of.
static void add(lv_obj_t* o, bool choice, const char* name) {
  lv_obj_set_hidden(o, true);
  if (s_n >= MAX) return;
  Item& it = s_item[s_n++];
  it.o = o;
  it.choice = choice;
  textfit::copy(it.name, sizeof(it.name), name ? name : "");
  lv_obj_add_event_cb(o, onGone, LV_EVENT_DELETE, NULL);
}
// Another screen: its own, from here on.
static void clear() {
  for (int i = 0; i < s_n; i++) lv_obj_remove_event_cb(s_item[i].o, onGone);
  s_n = 0;
  s_title[0] = '\0';
}
static bool any() {
#if FEAT_KID_MODE
  if (s_ui && s_ui->kidModeActive()) return false;
#endif
  for (int i = 0; i < s_n; i++) if (!lv_obj_has_state(s_item[i].o, LV_STATE_DISABLED)) return true;
  return false;
}
static bool isOpen() { return s_sheet != nullptr; }
// This or the quick panel over the screen: what draws many times a second waits
// under it, or the panel, drawn again each time, moves in jerks.
static bool covered() { return s_sheet || s_ui->quickPanelOpen(); }
static void close() {
  if (!s_sheet) return;
  lvport::deleteLater(s_sheet);   // may be closing from its own row
  s_sheet = nullptr;
  s_sb_panel = false;
  s_ui->statusBarSync();
}

// A button's text in the sheet: its icon in the column every row has, then
// its own words, or the name it was given.
static const char* textOf(const Item& it, char* buf, size_t n) {
  const char* t = lv_label_get_text(lv_obj_get_child(it.o, 0));
  char icon[4] = "";
  if ((uint8_t)t[0] == 0xEF && t[1] && t[2]) { memcpy(icon, t, 3); icon[3] = '\0'; t += 3; }
  while (*t == ' ') t++;
  textfit::fmt(buf, n, "%s%s%s", icon, icon[0] ? "  " : "", *t ? t : it.name);
  return buf;
}

static void onButton(lv_event_t* e) {
  const int i = (int)(uintptr_t)lv_event_get_user_data(e);
  if (i >= s_n) { close(); return; }
  lv_obj_t* o = s_item[i].o;
  lv_obj_t* l = lv_obj_get_child(o, 0);
  lv_obj_t* row = s_row[i];
  lv_obj_send_event(o, LV_EVENT_CLICKED, NULL);   // the screen may be another after this
  if (s_ask_lbl && s_ask_lbl == l && s_sheet) lv_label_set_text(row, lv_label_get_text(l));   // it asks first: OK once more
  else close();
}
static void onChoice(lv_event_t* e) {
  const int i = (int)(uintptr_t)lv_event_get_user_data(e);
  if (i >= s_n || !s_item[i].choice) return;
  lv_obj_t* o = s_item[i].o;
  choiceSetSelected(o, choiceSelected(lv_event_get_target_obj(e)));
  const bool listed = s_picked;
  lv_obj_send_event(o, LV_EVENT_VALUE_CHANGED, NULL);   // it may build its screen again: the same options, in the same order
  if (listed) close();                                  // picked from the list: back to what it changed
}

static void open(bool at_options = true) {
#if FEAT_KID_MODE
  if (s_ui && s_ui->kidModeActive()) return;
#endif
  if (s_sheet) return;
  s_start = nullptr;
  s_sb_panel = true;   // the full status bar over it, a title bar or not: in the same place on every screen
  s_ui->statusBarSync();
  const int32_t w = lv_display_get_horizontal_resolution(NULL);
  lv_obj_t* panel = popupOpen(lv_layer_top(), POP_TOP, s_sheet, 0);
  lv_obj_set_width(panel, w);
  lv_obj_align(panel, LV_ALIGN_TOP_MID, 0, belowStatusBar() - theme::RADIUS);   // out of its rounded top corners
  lv_obj_set_style_pad_top(panel, theme::RADIUS + theme::GAP, 0);
  lv_obj_set_style_pad_bottom(panel, theme::GAP, 0);
  lv_obj_set_style_border_side(panel, LV_BORDER_SIDE_BOTTOM, 0);
  // More of them than fit: they scroll, down to the key hints.
  lv_obj_set_style_max_height(panel, lv_display_get_vertical_resolution(NULL) - theme::hintsH() - belowStatusBar() + theme::RADIUS, 0);
  lv_obj_set_scrollable(panel, true);
  lv_obj_set_scroll_dir(panel, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(panel, LV_SCROLLBAR_MODE_ACTIVE);
  qpanel::strip(panel);
  lv_obj_t* card = any() ? group(panel, s_title[0] ? s_title : s_ui->onHome() ? TR("Home screen") : s_ui->shownTitle()) : nullptr;   // whose they are
  if (!card) at_options = false;
  if (card) styleSurface(card, theme::BG);
  for (int i = 0; i < s_n; i++) {
    const Item& it = s_item[i];
    s_row[i] = nullptr;
    if (lv_obj_has_state(it.o, LV_STATE_DISABLED)) continue;
    if (it.choice) {
      lv_obj_t* c = choiceRow(card, it.name, nullptr, choiceOf(it.o)->opts, choiceSelected(it.o), onChoice, (void*)(uintptr_t)i);
      textfit::copy(choiceOf(c)->title, sizeof(choiceOf(c)->title), it.name);
    } else {
      char t[64];
      s_row[i] = actionRow(card, textOf(it, t, sizeof(t)), onButton, (void*)(uintptr_t)i);
    }
    if (at_options && !s_start) s_start = lv_obj_get_child(card, 0);
  }
  if (!s_start) s_start = lv_obj_get_child(lv_obj_get_child(panel, 0), 0);   // the first switch
  lv_obj_move_foreground(s_status_bar);
  layoutNow(panel);
  lv_anim_delete(panel, NULL);
  lv_obj_set_style_opa(panel, LV_OPA_COVER, 0);
  anim::run(panel, anim::setTy, -lv_obj_get_height(panel), 0, anim::POP_MS);
}

}  // namespace options
