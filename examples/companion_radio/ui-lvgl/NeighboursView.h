#pragma once
#include "../TextFit.h"
// A repeater's neighbours (the UI Core's Neighbours) in a popup, from its node
// page and from Admin > Routing: whom it hears, the signal as bars and dB, how
// long ago and how far; the order picked over them, the next page under them.
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp before NavMap.h.

namespace neighview {

static lv_obj_t* s_list = nullptr;
static int       s_seq = -1;          // the answer the rows show
static uint8_t   s_key[PUB_KEY_SIZE];
static UiCore*   s_core = nullptr;

static int lit(int snr_x4) {   // as ui-new's bars (icons.h)
  const int snr = snr_x4 / 4;
  return snr >= 5 ? 4 : snr >= 0 ? 3 : snr >= -7 ? 2 : snr >= -13 ? 1 : 0;
}
static uint32_t colour(int bars) { return bars >= 3 ? theme::OK : bars >= 1 ? theme::ACCENT : theme::FAIL; }

static void onBarsDraw(lv_event_t* e) {
  lv_obj_t* o = lv_event_get_target_obj(e);
  const int n = (int)(intptr_t)lv_event_get_user_data(e);
  lv_area_t a;
  lv_obj_get_coords(o, &a);
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  d.radius = 1;
  for (int i = 0; i < 4; i++) {
    d.bg_color = lv_color_hex(i < n ? colour(n) : theme::SURFACE_2);
    const lv_area_t r = { a.x1 + i * 5, a.y2 - 4 * (i + 1) + 1, a.x1 + i * 5 + 3, a.y2 };
    lv_draw_rect(lv_event_get_layer(e), &d, &r);
  }
}

static void addRow(lv_obj_t* card, const Neighbours& nb, int i, bool imperial) {
  lv_obj_t* r = infoLine(card);
  lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(r, 10, 0);
  const int snr = nb.at(i).snr_x4;
  lv_obj_t* bars = lv_obj_create(r);
  lv_obj_remove_style_all(bars);
  lv_obj_set_clickable(bars, false);
  lv_obj_set_size(bars, 19, 16);
  lv_obj_add_event_cb(bars, onBarsDraw, LV_EVENT_DRAW_MAIN_END, (void*)(intptr_t)lit(snr));
  char name[40], sub[48], age[8], v[16];
  nb.name(i, name, sizeof(name));
  nb.age(i, age, sizeof(age));
  int o = nb.at(i).mins == Neighbours::UNKNOWN ? textfit::copy(sub, sizeof(sub), age) : textfit::fmt(sub, sizeof(sub), TR("%s ago"), age);
  float km;
  int deg;
  if (nb.where(i, km, deg)) {
    char m[16];
    geo::fmtDist(m, sizeof(m), km, imperial, true);
    snprintf(sub + o, sizeof(sub) - o, "  -  %s %s", m, geo::bearingCardinal(deg));
  }
  lv_obj_t* t = flexBox(r, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_width(t, 1);
  lv_obj_set_flex_grow(t, 1);
  lv_obj_t* n = label(t, name, THEME_FONT_BODY, theme::TEXT);
  oneLine(n);
  lv_obj_set_width(n, LV_PCT(100));
  label(t, sub, THEME_FONT_SMALL, theme::TEXT_MUTED);
  snprintf(v, sizeof(v), "%.1f dB", snr / 4.0f);
  label(r, v, THEME_FONT_BODY, theme::TEXT);
}

// Written again when the answer changes; a page more goes under the others,
// the list staying where it was scrolled.
static void show(bool imperial) {
  Neighbours& nb = s_core->neighbours;
  const int y = lv_obj_get_scroll_y(s_list);
  lv_obj_clean(s_list);
  const Neighbours::State st = nb.state();
  if (nb.count()) {
    lv_obj_t* card = infoCard(s_list);
    for (int i = 0; i < nb.count(); i++) addRow(card, nb, i, imperial);
  }
  char b[96] = "";
  if (st == Neighbours::WAITING) {
    noteLabel(s_list, i18n::Join(LV_SYMBOL_REFRESH "  ", TR("Asking...")), THEME_FONT_BODY, theme::TEXT);
  } else {
    if (st == Neighbours::SEND_FAILED) textfit::copy(b, sizeof(b), TR("Send failed"));
    else if (st == Neighbours::NO_REPLY) textfit::copy(b, sizeof(b), TR("No reply: out of reach, or you aren't logged in to it"));
    else if (!nb.count()) textfit::copy(b, sizeof(b), TR("It hasn't heard any repeater directly since it started."));
    if (b[0]) noteLabel(s_list, b, THEME_FONT_BODY, theme::TEXT_MUTED);
    if (!nb.count()) {
      actionRow(group(s_list, nullptr), i18n::Join(LV_SYMBOL_REFRESH "  ", TR("Ask again")), [](lv_event_t*) { s_core->neighbours.ask(s_key); }, nullptr);
    } else if (nb.hasMore()) {
      textfit::fmt(b, sizeof(b), TR("%d more..."), nb.left());
      actionRow(group(s_list, nullptr), i18n::Join(LV_SYMBOL_DOWN "  ", b), [](lv_event_t*) { s_core->neighbours.more(); }, nullptr);
    }
  }
  lv_obj_update_layout(s_list);
  lv_obj_scroll_to_y(s_list, y, LV_ANIM_OFF);
}

}  // namespace neighview

static void neighboursPoll(UiCore& core, bool imperial) {
  using namespace neighview;
  if (!s_list || core.neighbours.seq() == s_seq || lv_obj_is_scrolling(s_list)) return;
  s_seq = core.neighbours.seq();
  show(imperial);
}

void UITask::neighboursPopup(const uint8_t* pub_key, const char* name) {
  using namespace neighview;
  char t[64];
  textfit::fmt(t, sizeof(t), TR("Heard by %s"), name);
  lv_obj_t* panel = navPopupPanel(t, true);
  s_core = _core;
  memcpy(s_key, pub_key, sizeof(s_key));
  Neighbours& nb = _core->neighbours;
  nb.ask(s_key);
  lv_obj_t* seg = segmented(panel, (const char**)Neighbours::orderNames(), nb.order(), LV_PCT(100), 30, theme::SURFACE);
  lv_obj_add_event_cb(seg, [](lv_event_t* e) {
    s_core->neighbours.setOrder((Neighbours::Order)lv_buttonmatrix_get_selected_button(lv_event_get_target_obj(e)));
    lv_obj_scroll_to_y(s_list, 0, LV_ANIM_OFF);
  }, LV_EVENT_VALUE_CHANGED, nullptr);
  s_list = scrollList(panel);
  lv_obj_add_event_cb(s_list, [](lv_event_t* e) { if (lv_event_get_target_obj(e) == s_list) s_list = nullptr; }, LV_EVENT_DELETE, nullptr);
  s_seq = nb.seq() - 1;
  neighboursPoll(*_core, _prefs && _prefs->units_imperial);
}
