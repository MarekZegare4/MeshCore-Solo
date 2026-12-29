#pragma once
// The words offered over the keyboard (ui-core/WordSuggest.h): up to three, a
// tap away, or with the arrow keys Up from the top row (KeyGrid.h). Only in the
// fields that hold a message (suggestIn()), never in a password or a number.
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp after Keyboard.h, before
// KeyPad.h.

namespace kb {

struct SugRow { lv_obj_t *kbd, *row; bool shown; };
static PSRAM_BSS SugRow s_sugs[4];             // a page's own and a popup's over it
static PSRAM_BSS suggest::Own::Entry s_own_store[256];
static suggest::Own s_own(s_own_store, 256);
static bool s_own_old = true;                  // a field opened since they were gathered
static PSRAM_BSS suggest::Offer s_offer;       // for the field written in
static const char* s_sug_map[suggest::OFFERED + 1];
static bool s_sug_spaced = false;              // the space before the cursor came with a word

static SugRow* sugOf(lv_obj_t* kbd) {
  for (SugRow& s : s_sugs) if (s.kbd && s.kbd == kbd) return &s;
  return nullptr;
}
static bool sugShown(lv_obj_t* kbd) { SugRow* s = sugOf(kbd); return s && s->shown; }

// Each word as wide a button as it needs; those that wouldn't fit beside the
// likelier ones aren't offered.
static void sugLayOut(lv_obj_t* row) {
  int32_t w[suggest::OFFERED], widest = 1, total = 0;
  int n = 0;
  for (; n < s_offer.n; n++) {
    lv_point_t t;
    lv_text_get_size(&t, s_offer.w[n], THEME_FONT_SMALL, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    w[n] = t.x + 12;
    if (n && total + w[n] > lv_display_get_horizontal_resolution(NULL) - 8) break;
    total += w[n];
    widest = LV_MAX(widest, w[n]);
  }
  s_offer.n = n;
  for (int i = 0; i < n; i++) s_sug_map[i] = s_offer.w[i];
  s_sug_map[n] = "";
  lv_buttonmatrix_set_map(row, s_sug_map);
  for (int i = 0; i < n; i++) lv_buttonmatrix_set_button_width(row, i, (w[i] * 15 + widest - 1) / widest);   // of 15
  lv_obj_invalidate(row);
}

// What the field's text before the cursor brings.
static void sugRefresh(lv_obj_t* kbd) {
  SugRow* s = sugOf(kbd);
  lv_obj_t* ta = s ? lv_keyboard_get_textarea(kbd) : nullptr;
  if (!ta) return;
  if (s_own_old) { s_ui->ownWords(); s_own_old = false; }
  const char* text = lv_textarea_get_text(ta);
  const uint8_t* p = (const uint8_t*)text;
  for (uint32_t i = lv_textarea_get_cursor_pos(ta); i && *p; i--) ::kbd::decode(p);
  // The last word is what counts; one with letters after the cursor is done.
  char before[64];
  const size_t at = (const char*)p - text, from = at < sizeof(before) ? 0 : at - sizeof(before) + 1;
  memcpy(before, text + from, at - from);
  before[at - from] = '\0';
  const char* b = before;
  while (((uint8_t)*b & 0xC0) == 0x80) b++;   // cut inside a letter
  s_offer.n = 0;
  if (!*p || !suggest::isLetter(::kbd::decode(p))) {
    const i18n::Lang* ui = i18n::byId(i18n::activeId());
    suggest::Finder::find(b, suggest::dictFor(s_prefs->keyboard_words, ui && ui->id ? ui->code : "en"), &s_own, s_offer);
  }
  s->shown = s_offer.n > 0;
  if (s->shown) sugLayOut(s->row);
  if (lv_obj_is_hidden(s->row) == s->shown) lv_obj_set_hidden(s->row, !s->shown);
  if (keysUi()) gridPlace(kbd);
}

// Word `i` in place of the one begun, and a space.
static void sugPick(lv_obj_t* kbd, int i) {
  lv_obj_t* ta = lv_keyboard_get_textarea(kbd);
  if (!ta || i < 0 || i >= s_offer.n) return;
  char word[suggest::WORD_MAX + 1], begun[suggest::WORD_MAX * 2] = "";
  snprintf(word, sizeof(word), "%s ", s_offer.w[i]);
  const char* text = lv_textarea_get_text(ta);
  const uint8_t* p = (const uint8_t*)text;
  uint32_t pos = lv_textarea_get_cursor_pos(ta);
  for (uint32_t k = pos; k && *p; k--) ::kbd::decode(p);
  if (*p == ' ') word[strlen(word) - 1] = '\0';   // one is there already
  const int cut = s_offer.cut;
  snprintf(begun, sizeof(begun), "%.*s", cut, (const char*)p - cut);
  for (int k = ::kbd::utf8Len(begun); k > 0; k--) lv_textarea_delete_char(ta);
  const size_t len = strlen(lv_textarea_get_text(ta));
  lv_textarea_add_text(ta, word);
  if (strlen(lv_textarea_get_text(ta)) == len) lv_textarea_add_text(ta, begun);   // no room (the field's limit): as it was
  else s_sug_spaced = word[strlen(word) - 1] == ' ';
  keepCursor(ta);
  releaseShift(kbd);
  sugRefresh(kbd);
}

// Before a key types: a stop or a comma goes to the word, not after its space.
static void sugBeforeKey(lv_obj_t* kbd, const char* key) {
  lv_obj_t* ta = lv_keyboard_get_textarea(kbd);
  if (s_sug_spaced && ta && key[0] && !key[1] && strchr(".,?!:;", key[0]) && beforeCursorIsSpace(ta)) lv_textarea_delete_char(ta);
  s_sug_spaced = false;
}

// The field of `kbd` holds a message: words are offered in it.
static void suggestIn(lv_obj_t* kbd) {
  lv_obj_t* ta = lv_keyboard_get_textarea(kbd);
  if (!ta || !s_prefs || s_prefs->keyboard_words == ::kbd::WORDS_OFF || padWanted()) return;
  SugRow* s = nullptr;
  for (SugRow& x : s_sugs) if (!x.kbd) { s = &x; break; }
  if (!s) return;
  s_own_old = true;
  lv_obj_t* row = lv_buttonmatrix_create(kbd);
  *s = { kbd, row, false };
  const int32_t top = keysUi() ? 20 : 26;
  if (!keysUi()) {   // over the keys, which stay as big
    lv_obj_set_style_pad_top(kbd, top, 0);
    lv_obj_set_height(kbd, height() + top - 2);
  }
  lv_obj_set_size(row, LV_PCT(100), top - 2);
  lv_obj_align(row, LV_ALIGN_TOP_MID, 0, -lv_obj_get_style_pad_top(kbd, LV_PART_MAIN));
  lv_obj_set_style_pad_all(row, 0, 0);
  lv_obj_set_style_pad_column(row, 3, 0);
  lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(row, lv_obj_get_style_bg_color(kbd, LV_PART_MAIN), 0);
  lv_obj_set_style_border_width(row, 0, 0);
  lv_obj_set_style_radius(row, 0, 0);
  lv_obj_set_style_text_font(row, THEME_FONT_SMALL, LV_PART_ITEMS);
  lv_obj_set_style_text_color(row, lv_color_hex(theme::VALUE), LV_PART_ITEMS);
  lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, LV_PART_ITEMS);
  lv_obj_set_style_bg_opa(row, LV_OPA_COVER, theme::partState(LV_PART_ITEMS, LV_STATE_PRESSED));
  lv_obj_set_style_bg_color(row, lv_color_hex(theme::SURFACE_2), theme::partState(LV_PART_ITEMS, LV_STATE_PRESSED));
  lv_obj_set_style_shadow_width(row, 0, LV_PART_ITEMS);
  lv_obj_set_style_radius(row, theme::RADIUS_SM, LV_PART_ITEMS);
  lv_obj_set_hidden(row, true);
  lv_obj_add_event_cb(row, [](lv_event_t* e) {
    const uint32_t id = lv_buttonmatrix_get_selected_button(lv_event_get_target_obj(e));
    if (id != LV_BUTTONMATRIX_BUTTON_NONE) sugPick((lv_obj_t*)lv_event_get_user_data(e), (int)id);
  }, LV_EVENT_VALUE_CHANGED, kbd);
  lv_obj_add_event_cb(row, [](lv_event_t* e) {
    for (SugRow& x : s_sugs) if (x.row == lv_event_get_target_obj(e)) x = {};
  }, LV_EVENT_DELETE, NULL);
  lv_obj_add_event_cb(ta, [](lv_event_t* e) {
    for (SugRow& x : s_sugs) if (x.kbd && lv_keyboard_get_textarea(x.kbd) == lv_event_get_target_obj(e)) sugRefresh(x.kbd);
  }, LV_EVENT_VALUE_CHANGED, NULL);
  if (keysUi()) gridSuggest(row);
  sugRefresh(kbd);
}

}  // namespace kb

void UITask::ownWords() { suggest::gather(kb::s_own, _core->history); }
