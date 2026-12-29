#pragma once
#include "../TextFit.h"
#include "../ui-core/NameSearch.h"
// Included into UITask.cpp only, where it stands (it uses what is defined above it).
// Find on the lists of names (Nodes, New message): a magnifier in the list's
// top row asks for a part of the name; while the list is filtered by it, a
// cross stands there and ends it, as Back does.

namespace namefind {
static char s_nodes[namesearch::TEXT_MAX + 1] = "";      // on Nodes, kept behind a node's card and the map
static char s_contacts[namesearch::TEXT_MAX + 1] = "";   // on New message

static void onDraw(lv_event_t* e) {   // the fonts have no magnifier
  lv_obj_t* o = (lv_obj_t*)lv_event_get_target(e);
  lv_area_t a;
  lv_obj_get_coords(o, &a);
  const int cx = (a.x1 + a.x2) / 2 - 2, cy = (a.y1 + a.y2) / 2 - 2;
  lv_draw_arc_dsc_t ring;
  lv_draw_arc_dsc_init(&ring);
  ring.center.x = cx; ring.center.y = cy;
  ring.radius = 6; ring.width = 2;
  ring.start_angle = 0; ring.end_angle = 360;
  ring.color = lv_color_hex(theme::TEXT);
  lv_draw_arc(lv_event_get_layer(e), &ring);
  lv_draw_line_dsc_t grip;
  lv_draw_line_dsc_init(&grip);
  grip.color = ring.color;
  grip.width = 3;
  grip.round_end = 1;
  grip.p1.x = cx + 5; grip.p1.y = cy + 5;
  grip.p2.x = cx + 8; grip.p2.y = cy + 8;
  lv_draw_line(lv_event_get_layer(e), &grip);
}

static void onTap(lv_event_t* e) { (void)e; s_ui->nameFind(); }
static void onKb(lv_event_t* e)  { s_ui->nameFindDone(lv_event_get_code(e) == LV_EVENT_READY); }

// `on`: the list is filtered, the button ends it.
static lv_obj_t* button(lv_obj_t* row, bool on) {
  lv_obj_t* b = lv_button_create(row);
  lv_obj_set_size(b, 40, 30);
  lv_obj_set_style_pad_all(b, 0, 0);
  lv_obj_set_style_bg_color(b, lv_color_hex(theme::SURFACE), 0);
  lv_obj_set_style_bg_color(b, lv_color_hex(theme::SURFACE_2), LV_STATE_PRESSED);
  lv_obj_set_style_shadow_width(b, 0, 0);
  lv_obj_add_event_cb(b, onTap, LV_EVENT_CLICKED, NULL);
  if (on) lv_obj_center(label(b, LV_SYMBOL_CLOSE, THEME_FONT_SMALL, theme::TEXT));
  else    lv_obj_add_event_cb(b, onDraw, LV_EVENT_DRAW_MAIN_END, NULL);
  if (keysUi()) {
    if (!on) label(b, "", THEME_FONT_SMALL, theme::TEXT);   // the options' text is its name
    toOptions(b, false, on ? TR("End the search") : TR("Find by name"));
  }
  return b;
}
// Nodes searches every type; its filter waits for the end.
static uint8_t s_filter = NearbyModel::F_ALL;
static void startNodes(NearbyModel& m) { s_filter = m.filter(); m.setFilter(NearbyModel::F_ALL); }
static void endNodes(NearbyModel& m) {
  if (!s_nodes[0]) return;
  s_nodes[0] = '\0';
  m.setFilter(s_filter);
}
// The search of the list on screen.
static char* textOf(bool contacts) { return contacts ? s_contacts : s_nodes; }
}  // namespace namefind

bool UITask::nameFindOn() const { return namefind::textOf(_screen == SCR_CONTACTS)[0] != '\0'; }

void UITask::nameFind() {
  char* text = namefind::textOf(_screen == SCR_CONTACTS);
  if (text[0]) {
    if (_screen == SCR_CONTACTS) { text[0] = '\0'; buildContacts(); }
    else                         { namefind::endNodes(*_nearby); buildNearby(); }
    return;
  }
  TextEntry t = { TR("Find"), namefind::onKb };
  t.hint = TR("Part of the name");
  t.max_bytes = namesearch::TEXT_MAX;
  navTextEntry(t);
}

void UITask::nameFindDone(bool ok) {
  char* text = namefind::textOf(_screen == SCR_CONTACTS);
  if (ok && _nav_ta) namesearch::clean(text, sizeof(namefind::s_nodes), lv_textarea_get_text(_nav_ta));
  navClosePopup();
  if (!text[0]) return;
  if (_screen == SCR_CONTACTS) buildContacts();
  else { namefind::startNodes(*_nearby); buildNearby(); }
}
