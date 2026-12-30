#pragma once
// Text written with the arrow keys and OK (keysUi(), Board.h) on the keyboard
// everyone knows: the arrows walk over its keys, OK types the one they are on.
// Settings > Keyboard > Type chooses between it and KeyPad.h's two presses.
//
//   arrows        a key on, held on and on; past an end it comes in at the other
//                 (from the top letters Up is the shortest way to the space bar)
//   OK, held      a letter's accents: Left and Right along them, OK types
//   Return        the character before the cursor deleted; held, closed with the
//                 text kept
//
// It is Keyboard.h's keyboard with its rows made as wide as each other, so Up
// and Down go straight: shift, the symbol pages, the globe and what a key does
// are that file's, the key pressed for it by its own event.
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp after KeyPad.h.

namespace kb {

static const char* const K_WORDS = "{ }";
static const char* const GRID_ROWS[L_COUNT][3] = {   // the letters' ends filled up with what a message needs
  { "", "?", ",." }, { "", "?", ",." }, { "", "", "." }, { "", "", "." }, { "?", "!", ",." }, { "?", "!", ",." }, { "", "", "" }, { "", "", "" },
};
static const char* const GRID_SYM3[2][10] = { { ".",",","?","!","'","#","%","+","=","_" }, { "*","…","«","»","–",".",",","?","!","'" } };
static const int GRID_HINT_H = 20;             // over the keys: what they do (KeyNav.h), or the words offered (Suggest.h)
static const uint32_t GRID_HOLD_MS = 450, GRID_REPEAT_AFTER_MS = 320, GRID_REPEAT_MS = 85;

struct Grid { lv_obj_t *kbd, *space, *lock; };   // the last two: a line on the space bar, one under shift while it is locked
static PSRAM_BSS Grid s_grids[4];              // a page's own and a popup's over it
static Grid* s_g = &s_grids[0];
static int s_grid_row = 1, s_grid_x = 9;       // where the arrows are: the row, the middle of the key in half columns
static const int GRID_SUGGEST = -1;            // ... the row over the keys: the words offered (Suggest.h)
static int s_grid_from_row = 1, s_grid_from_x = 9;   // the key they came there from
static lv_obj_t* s_grid_pop = nullptr;         // the accents, or the field's words
static bool s_grid_words = false;
static int s_grid_pop_n = 0, s_grid_pop_cols = 0, s_grid_pop_at = 0;

struct GridKey { int row, id, from, width; };  // in columns
// The key of `row` over the half column `x`, or by its number; false: none.
static bool gridKey(int row, int x, int id, GridKey& out) {
  int r = 0, col = 0, k = 0;
  for (const char* const* p = s_maps[s_layout]; **p; p++) {
    if (!strcmp(*p, "\n")) { r++; col = 0; continue; }
    const int w = s_ctrl[s_layout][k] & 0x000F;
    if (id >= 0 ? k == id : r == row && x < 2 * (col + w)) { out = { r, k, col, w }; return true; }
    col += w;
    k++;
  }
  return false;
}
static int gridRows() { int r = 1; for (const char* const* p = s_maps[s_layout]; **p; p++) r += !strcmp(*p, "\n"); return r; }

static void gridMap(uint8_t l) {
  const char** m = s_maps[l];
  int n = 0, k = 0, cols = 0, col = 0;
  auto put = [&](const char* t, int w = 1) {
    const bool plain = !isSpecial(t) && strcmp(t, LV_SYMBOL_LEFT) && strcmp(t, LV_SYMBOL_RIGHT) && strcmp(t, K_WORDS);
    s_ctrl[l][k++] = (lv_buttonmatrix_ctrl_t)(w | LV_BUTTONMATRIX_CTRL_NO_REPEAT | (plain ? 0 : LV_BUTTONMATRIX_CTRL_CHECKED));
    m[n++] = t;
    col += w;
  };
  auto end = [&] { m[n++] = "\n"; if (col > cols) cols = col; col = 0; };
  int row = 0;
  static const char* const ENDS[] = { "?", "!", ",", "." };
  for (const char* const* p = ROWS[l]; *p && row < 3; p++) {
    if (l >= L_SYM && row == 2) { for (const char* t : GRID_SYM3[l - L_SYM]) put(t); end(); row++; break; }
    if (!strcmp(*p, KB_BS)) continue;          // Return is that key
    if (strcmp(*p, "\n")) { put(*p); continue; }
    for (const char* e = GRID_ROWS[l][row]; *e; e++) for (const char* t : ENDS) if (*t == *e) put(t);
    end();
    row++;
  }
  const bool sym = l >= L_SYM, words = sym && s_g->kbd && hasWords(s_g->kbd), globe = !sym && hasAlt();
  put(sym ? K_BACK : K_SYM, 2);
  if (sym) put(l == L_SYM ? K_SYM2 : K_SYM1);
  if (globe) put(K_GLOBE);
  if (words) put(K_WORDS);
  put(" ", cols - 6 - (sym || globe) - words);
  put(LV_SYMBOL_LEFT);
  put(LV_SYMBOL_RIGHT);
  put(KB_OK, 2);
  m[n] = "";
}

// The word offered under the arrows.
static int gridWord() { return LV_CLAMP(0, s_grid_x * s_offer.n / 20, s_offer.n - 1); }

// The key the arrows are on lit.
static void gridPlace(lv_obj_t* kbd) {
  GridKey k;
  const bool offered = sugShown(kbd);
  if (s_grid_row == GRID_SUGGEST && !offered) { s_grid_row = s_grid_from_row; s_grid_x = s_grid_from_x; }
  if (offered) {
    const bool there = s_grid_row == GRID_SUGGEST;
    lv_buttonmatrix_set_selected_button(sugOf(kbd)->row, there ? gridWord() : LV_BUTTONMATRIX_BUTTON_NONE);
    lv_obj_set_hidden(sugOf(kbd)->row, s_grid_pop != nullptr);   // the accents say how to leave them
    if (there) { lv_buttonmatrix_set_selected_button(kbd, LV_BUTTONMATRIX_BUTTON_NONE); return; }
  }
  if (!gridKey(s_grid_row, s_grid_x, -1, k) && !gridKey(s_grid_row, 1, -1, k)) return;
  lv_buttonmatrix_set_selected_button(kbd, k.id);
  if (!s_g->space || s_g->kbd != kbd) return;
  // A line `part` of the key wide, on it.
  auto line_on = [&](lv_obj_t* o, int id, int part, int down) {
    GridKey g, end;
    if (id < 0 || !gridKey(0, 0, id, g)) { lv_obj_set_hidden(o, true); return; }
    int cols = 0;
    for (int i = 0; gridKey(0, 0, i, end); i++) if (end.row == g.row) cols = end.from + end.width;
    const int w = 320 * g.width / cols * part / 100, row_h = (height() - GRID_HINT_H) / gridRows();
    lv_obj_set_hidden(o, false);
    lv_obj_set_width(o, w);
    lv_obj_set_pos(o, (2 * g.from + g.width) * 160 / cols - w / 2, g.row * row_h + down);
  };
  int space = 0;
  while (*keyText(s_layout, space) && strcmp(keyText(s_layout, space), " ")) space++;
  line_on(s_g->space, space, 50, 19);
  line_on(s_g->lock, s_caps ? s_shift_id : -1, 50, 25);
}

static void gridPopClose() {
  if (s_grid_pop) lv_obj_delete(s_grid_pop);
  s_grid_pop = nullptr;
}

static void gridLook(lv_obj_t* m) {
  const uint32_t AT = theme::partState(LV_PART_ITEMS, LV_STATE_FOCUS_KEY);
  lv_obj_set_style_bg_color(m, lv_color_hex(theme::LIT), AT);
  lv_obj_set_style_bg_opa(m, LV_OPA_COVER, AT);
  lv_obj_set_style_outline_width(m, 0, AT);
  lv_obj_set_style_outline_width(m, 0, theme::partState(LV_PART_MAIN, LV_STATE_FOCUS_KEY));
  lv_obj_set_style_radius(m, theme::RADIUS_SM, LV_PART_ITEMS);
  lv_obj_set_style_shadow_width(m, 0, LV_PART_ITEMS);
  lv_obj_add_state(m, LV_STATE_FOCUS_KEY);
}

static void gridSuggest(lv_obj_t* row) {
  gridLook(row);
  lv_obj_set_style_bg_color(row, lv_color_hex(theme::mix(theme::TEXT, theme::SURFACE_2, 32)), theme::partState(LV_PART_ITEMS, LV_STATE_FOCUS_KEY));
}

static void onLitDraw(lv_event_t* e) {
  lv_obj_t* kbd = lv_event_get_target_obj(e);
  if (!s_lit.held || s_lit.kbd != kbd || s_lit.id != (int)lv_buttonmatrix_get_selected_button(kbd)) return;
  lv_draw_label_dsc_t d;
  lv_draw_label_dsc_init(&d);
  d.font = s_lit.font;
  d.text = lv_buttonmatrix_get_button_text(kbd, s_lit.id);
  drawHeld(lv_event_get_layer(e), s_lit.at, s_lit.held, theme::ACCENT, lv_obj_get_style_radius(kbd, LV_PART_ITEMS), d, s_lit.word_at);
}

static void gridBuild(lv_obj_t* kbd) {
  for (Grid& g : s_grids) if (!g.kbd) { s_g = &g; break; }
  *s_g = Grid{};
  s_g->kbd = kbd;
  gridLook(kbd);
  lv_keyboard_set_popovers(kbd, false);
  lv_obj_set_scrollable(kbd, false);
  lv_obj_add_event_cb(kbd, onLitDraw, LV_EVENT_DRAW_POST, NULL);
  lv_obj_set_style_pad_all(kbd, 0, 0);
  lv_obj_set_style_pad_hor(kbd, 2, 0);
  lv_obj_set_style_pad_bottom(kbd, 2, 0);
  lv_obj_set_style_pad_top(kbd, GRID_HINT_H, 0);
  lv_obj_set_style_pad_gap(kbd, 3, 0);
  lv_obj_set_style_border_width(kbd, 0, 0);
  lv_obj_set_style_bg_color(kbd, lv_color_hex(theme::BG), 0);
  // Every key a key; what isn't a letter a shade darker.
  lv_obj_set_style_bg_opa(kbd, LV_OPA_COVER, LV_PART_ITEMS);
  lv_obj_set_style_bg_color(kbd, lv_color_hex(theme::SURFACE_2), LV_PART_ITEMS);
  lv_obj_set_style_text_font(kbd, THEME_FONT_LARGE, LV_PART_ITEMS);
  const uint32_t SPECIAL = theme::partState(LV_PART_ITEMS, LV_STATE_CHECKED);
  lv_obj_set_style_bg_opa(kbd, LV_OPA_COVER, SPECIAL);
  lv_obj_set_style_bg_color(kbd, lv_color_hex(theme::SURFACE), SPECIAL);
  lv_obj_set_style_text_font(kbd, THEME_FONT_SMALL, SPECIAL);
  lv_obj_set_style_text_color(kbd, lv_color_hex(theme::TEXT), SPECIAL);   // the accent: a capital on its way, and OK (Keyboard.h onDrawTask)
  const uint32_t BOTH = theme::partState(LV_PART_ITEMS, (lv_state_t)(LV_STATE_CHECKED | LV_STATE_FOCUS_KEY));
  lv_obj_set_style_bg_opa(kbd, LV_OPA_COVER, BOTH);
  // Among keys with a grey of their own, a lighter one than elsewhere.
  for (uint32_t at : { BOTH, theme::partState(LV_PART_ITEMS, LV_STATE_FOCUS_KEY) })
  {
    lv_obj_set_style_bg_color(kbd, lv_color_hex(theme::mix(theme::TEXT, theme::SURFACE_2, 32)), at);
    lv_obj_set_style_text_color(kbd, lv_color_hex(theme::TEXT), at);   // only the grey changes
  }
  for (lv_obj_t** l : { &s_g->space, &s_g->lock }) {
    *l = lv_obj_create(kbd);
    lv_obj_remove_style_all(*l);
    lv_obj_set_height(*l, 2);
    lv_obj_set_style_bg_opa(*l, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(*l, lv_color_hex(l == &s_g->space ? theme::TEXT_MUTED : theme::ACCENT), 0);
  }
  lv_obj_add_event_cb(kbd, [](lv_event_t* e) {
    for (Grid& g : s_grids) if (g.kbd == lv_event_get_current_target_obj(e)) { if (s_g == &g) s_grid_pop = nullptr; g.kbd = nullptr; }
  }, LV_EVENT_DELETE, NULL);
  s_grid_row = 1;
  s_grid_x = 9;   // the middle: g
  apply(kbd, s_script * 2);
}

static bool gridOn(lv_obj_t* root) {
  for (Grid& g : s_grids) {
    if (!g.kbd || !lv_obj_is_visible(g.kbd)) continue;
    lv_obj_t* o = g.kbd;
    while (o && o != root) o = lv_obj_get_parent(o);
    if (!o) continue;
    if (s_g != &g) { gridPopClose(); s_g = &g; apply(g.kbd, s_script * 2); }
    return true;
  }
  return false;
}

// What `n` of s_var_txt, or the field's words, a row of them over the key they are for.
static void gridPop(bool words) {
  gridPopClose();
  s_grid_words = words;
  static const char* map[24];
  int m = 0, len = 0;
  s_grid_pop_n = words ? s_pad_words_n : s_var_n;
  s_grid_pop_cols = words ? 4 : 10;
  for (int i = 0; i < s_grid_pop_n; i++) {
    if (i && i % s_grid_pop_cols == 0) map[m++] = "\n";
    map[m++] = words ? s_pad_words[i] : s_var_txt[i];
    len = LV_MAX(len, i % s_grid_pop_cols + 1);
  }
  map[m] = "";
  const int rows = (s_grid_pop_n + s_grid_pop_cols - 1) / s_grid_pop_cols;
  // Letters lie on whole rows of keys, none of them cut in half.
  const int gap = lv_obj_get_style_pad_row(s_g->kbd, LV_PART_MAIN), area = lv_obj_get_content_height(s_g->kbd), row_h = (area + gap) / gridRows();
  const int w = words ? 312 : len * 30 + 6, h = words ? rows * 32 + 6 : rows * row_h - gap;
  lv_obj_t* p = s_grid_pop = lv_buttonmatrix_create(s_g->kbd);
  lv_buttonmatrix_set_map(p, map);
  lv_obj_set_size(p, w, h);
  lv_obj_set_style_pad_hor(p, 3, 0);
  lv_obj_set_style_pad_ver(p, words ? 3 : 1, 0);
  lv_obj_set_style_pad_gap(p, 2, 0);
  lv_obj_set_style_bg_color(p, lv_color_hex(theme::SURFACE_2), 0);
  lv_obj_set_style_bg_opa(p, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(p, 0, 0);
  lv_obj_set_style_radius(p, theme::RADIUS, 0);
  lv_obj_set_style_bg_opa(p, LV_OPA_TRANSP, LV_PART_ITEMS);
  lv_obj_set_style_text_font(p, words ? THEME_FONT_SMALL : THEME_FONT_LARGE, LV_PART_ITEMS);
  gridLook(p);
  for (lv_style_selector_t at : { (lv_style_selector_t)0, theme::partState(LV_PART_MAIN, LV_STATE_FOCUS_KEY) }) {   // apart from the keys under it
    lv_obj_set_style_outline_width(p, gap, at);
    lv_obj_set_style_outline_pad(p, 0, at);
    lv_obj_set_style_outline_color(p, lv_color_hex(theme::BG), at);
    lv_obj_set_style_outline_opa(p, LV_OPA_COVER, at);
  }
  lv_obj_set_style_bg_color(p, lv_color_hex(theme::mix(theme::TEXT, theme::SURFACE_2, 22)), theme::partState(LV_PART_ITEMS, LV_STATE_FOCUS_KEY));
  // Over the key, under it for the top row's; within the keyboard.
  int x = words ? 4 : s_grid_x * lv_obj_get_width(s_g->kbd) / 20 - 18, y = s_grid_row ? (s_grid_row - rows) * row_h : row_h;
  if (words) y = (area - h) / 2;
  lv_obj_set_pos(p, LV_CLAMP(4, x, 316 - w), LV_CLAMP(0, y, area - h));
  s_grid_pop_at = 0;
  lv_buttonmatrix_set_selected_button(p, 0);
  gridPlace(s_g->kbd);
}

// OK held on a letter; false: it has no accents.
static bool gridOffer(const GridKey& k) {
  const bool upper = isUpper(s_layout);
  const char* base = keyText(upper ? s_layout ^ 1 : s_layout, k.id);
  char v[64];
  accents(base, v, sizeof(v));
  const int n = ::kbd::utf8Len(v);
  if (!n) return false;
  snprintf(s_var_base, sizeof(s_var_base), "%s", base);
  const char* recent = recentFor(base);
  s_var_n = 0;
  if (recent) snprintf(s_var_low[s_var_n++], sizeof(s_var_low[0]), "%s", recent);
  for (int i = 0; i < n && s_var_n < 12; i++) {
    char one[8];
    ::kbd::utf8At(v, i, one);
    if (!recent || strcmp(one, recent)) memcpy(s_var_low[s_var_n++], one, sizeof(one));
  }
  for (int i = 0; i < s_var_n; i++) if (upper) ::kbd::toUpperUtf8(s_var_low[i], s_var_txt[i], sizeof(s_var_txt[i])); else memcpy(s_var_txt[i], s_var_low[i], sizeof(s_var_txt[i]));
  gridPop(false);
  return true;
}

static void gridPopPick() {
  lv_obj_t* k = s_g->kbd;
  lv_obj_t* ta = lv_keyboard_get_textarea(k);
  const int i = s_grid_pop_at;
  if (ta) { lv_textarea_add_text(ta, s_grid_words ? s_pad_words[i] : s_var_txt[i]); keepCursor(ta); }
  if (!s_grid_words) recentSet(s_var_base, s_var_low[i]);
  gridPopClose();
  if (s_grid_words) apply(k, s_script * 2); else releaseShift(k);
  gridPlace(k);
}

static void gridMove(uint8_t key) {
  if (s_grid_pop) {
    const int n = s_grid_pop_n, by = key == PAD_LEFT ? -1 : key == PAD_RIGHT ? 1 : key == PAD_UP ? -s_grid_pop_cols : s_grid_pop_cols;
    const int to = s_grid_pop_at + by;
    if (key & (PAD_LEFT | PAD_RIGHT)) s_grid_pop_at = (to + n) % n;
    else if (to >= 0 && to < n) s_grid_pop_at = to;
    lv_buttonmatrix_set_selected_button(s_grid_pop, s_grid_pop_at);
    return;
  }
  const int rows = gridRows();
  if (s_grid_row == GRID_SUGGEST) {
    if (key & (PAD_LEFT | PAD_RIGHT)) {
      const int i = (gridWord() + (key == PAD_LEFT ? s_offer.n - 1 : 1)) % s_offer.n;
      s_grid_x = (2 * i + 1) * 10 / s_offer.n;
    } else s_grid_row = key == PAD_UP ? rows - 1 : 0;
    gridPlace(s_g->kbd);
    return;
  }
  GridKey k;
  if (!gridKey(s_grid_row, s_grid_x, -1, k)) return;
  if (key & (PAD_LEFT | PAD_RIGHT)) {
    GridKey to;
    const int id = key == PAD_LEFT ? k.id - 1 : k.id + 1;
    if (!gridKey(0, 0, id < 0 ? 999 : id, to) || to.row != k.row) {   // round the row
      int last = k.id;
      while (gridKey(0, 0, last + 1, to) && to.row == k.row) last++;
      int first = k.id;
      while (first > 0 && gridKey(0, 0, first - 1, to) && to.row == k.row) first--;
      gridKey(0, 0, key == PAD_LEFT ? last : first, to);
    }
    s_grid_x = 2 * to.from + to.width;
  } else if (sugShown(s_g->kbd) && s_grid_row == (key == PAD_UP ? 0 : rows - 1)) {
    s_grid_from_row = s_grid_row;
    s_grid_from_x = s_grid_x;
    s_grid_row = GRID_SUGGEST;
    s_grid_x = 0;   // the likeliest
  } else s_grid_row = (s_grid_row + (key == PAD_UP ? rows - 1 : 1)) % rows;   // the column stays, through a wide key too
  gridPlace(s_g->kbd);
}

static void gridPress(const GridKey& k) {
  lv_obj_t* kbd = s_g->kbd;
  const char* t = keyText(s_layout, k.id);
  if (!strcmp(t, K_WORDS)) { gridPop(true); return; }
  const bool space = !strcmp(t, " ");
  lv_buttonmatrix_set_selected_button(kbd, k.id);
  if (lv_obj_send_event(kbd, LV_EVENT_VALUE_CHANGED, NULL) != LV_RESULT_OK || s_g->kbd != kbd) return;   // OK took the page away
  if (space && s_layout > L_PAIRED_END) apply(kbd, s_script * 2);   // after a number: letters again
  gridPlace(kbd);
}

// What the keys do now, for the line over them (KeyNav.h); the words offered take its place.
struct GridSay { const char *ok, *hold, *back, *back_hold; };
static bool gridSays() { return s_grid_pop || !sugShown(s_g->kbd); }
static GridSay gridSay() {
  static char v[64], accented[48];
  lv_obj_t* ta = lv_keyboard_get_textarea(s_g->kbd);
  const bool text = ta && lv_textarea_get_text(ta)[0];
  if (s_grid_pop) return { TR("type"), nullptr, TR("back"), nullptr };
  GridSay say = { TR("type"), nullptr, text ? TR("delete") : TR("close"), text ? TR("close") : nullptr };
  GridKey k;
  if (!gridKey(s_grid_row, s_grid_x, -1, k)) return say;
  const char* t = keyText(s_layout, k.id);
  if (!strcmp(t, KB_SH)) { say.ok = isUpper(s_layout) ? TR("small letters") : TR("capital"); say.hold = s_caps ? nullptr : TR("all capitals"); }
  else if (!strcmp(t, KB_OK)) say.ok = TR("done");
  else if (!strcmp(t, LV_SYMBOL_LEFT) || !strcmp(t, LV_SYMBOL_RIGHT)) say.ok = TR("cursor");
  else if (!strcmp(t, K_SYM) || !strcmp(t, K_SYM1) || !strcmp(t, K_SYM2)) say.ok = TR("signs");
  else if (!strcmp(t, K_BACK) || !strcmp(t, K_GLOBE)) say.ok = TR("letters");
  else if (!strcmp(t, K_WORDS)) say.ok = TR("list");
  else if (!strcmp(t, " ")) say.ok = TR("space");
  else {   // held: its accents
    accents(keyText(isUpper(s_layout) ? s_layout ^ 1 : s_layout, k.id), v, sizeof(v));
    size_t at = 0;
    for (int i = 0, n = ::kbd::utf8Len(v); i < n && i < 5; i++) {
      char one[8], up[8];
      ::kbd::utf8At(v, i, one);
      if (isUpper(s_layout)) ::kbd::toUpperUtf8(one, up, sizeof(up)); else memcpy(up, one, sizeof(up));
      at += snprintf(accented + at, sizeof(accented) - at, i ? " %s" : "%s", up);
    }
    if (at) say.hold = accented;
  }
  return say;
}

static uint32_t s_key_ms = 0;
static uint8_t s_key = 0;      // the one followed: the last to go down
static bool s_key_done = false;    // it did what it does held

// OK held where that does something else: the key fills till then.
static void gridHeld(uint32_t now) {
  int v = 0;
  const uint32_t ms = now - s_key_ms;
  if (s_g->kbd && s_key == PAD_OK && !s_key_done && !s_grid_pop && s_grid_row != GRID_SUGGEST && ms >= 150 && ms < GRID_HOLD_MS && gridSay().hold) v = ms * 100 / GRID_HOLD_MS;
  if (v == s_lit.held) return;
  s_lit.held = v;
  if (s_g->kbd && s_lit.kbd == s_g->kbd) lv_obj_invalidate_area(s_g->kbd, &s_lit.at);
}

static void gridKeys(uint8_t held, uint8_t down, uint8_t up, uint32_t now, bool shot) {
  lv_obj_t* kbd = s_g->kbd;
  lv_obj_t* ta = lv_keyboard_get_textarea(kbd);
  if (down) {
    s_key = down & (uint8_t)-down;
    s_key_ms = now;
    s_key_done = false;
    if (s_key & (PAD_UP | PAD_DOWN | PAD_LEFT | PAD_RIGHT)) { gridMove(s_key); s_key_ms = now + GRID_REPEAT_AFTER_MS; return; }
  }
  if (s_key == PAD_RETURN && shot) s_key = 0;
  if (!s_key) return;
  if (s_key & (PAD_UP | PAD_DOWN | PAD_LEFT | PAD_RIGHT)) {
    if (!(held & s_key)) s_key = 0;
    else if ((int32_t)(now - s_key_ms) >= 0) { gridMove(s_key); s_key_ms = now + GRID_REPEAT_MS; }
    return;
  }
  GridKey k;
  const bool on = !s_grid_pop && gridKey(s_grid_row, s_grid_x, -1, k);
  if ((held & s_key) && !s_key_done && now - s_key_ms >= GRID_HOLD_MS) {
    s_key_done = true;
    if (s_key == PAD_RETURN) {
      gridPopClose();
      if (lv_obj_send_event(kbd, LV_EVENT_CANCEL, NULL) == LV_RESULT_OK && ta) lv_obj_send_event(ta, LV_EVENT_CANCEL, NULL);
      s_key = 0;
      return;
    }
    if (s_grid_pop || s_grid_row == GRID_SUGGEST) { s_key_done = s_grid_pop; return; }   // a word is typed when let go of
    const char* t = on ? keyText(s_layout, k.id) : "";
    if (!strcmp(t, KB_SH)) { if (!isUpper(s_layout)) apply(kbd, s_layout ^ 1); s_caps = true; gridPlace(kbd); }
    else if (on && !gridOffer(k)) {
      gridPress(k);
      if (!strcmp(t, LV_SYMBOL_LEFT) || !strcmp(t, LV_SYMBOL_RIGHT)) { s_key_done = false; s_key_ms = now - GRID_HOLD_MS + GRID_REPEAT_MS; }   // along the text
    }
    return;
  }
  if (!(up & s_key)) return;
  const uint8_t was = s_key;
  s_key = 0;
  if (s_key_done) return;
  if (was == PAD_OK && !s_grid_pop && s_grid_row == GRID_SUGGEST) { sugPick(kbd, gridWord()); return; }
  if (was == PAD_OK) {
    if (s_grid_pop) gridPopPick();
    else if (on) gridPress(k);
  } else if (s_grid_pop) { gridPopClose(); gridPlace(kbd); }
  else if (ta && lv_textarea_get_text(ta)[0]) { lv_textarea_delete_char(ta); keepCursor(ta); }
  else if (lv_obj_send_event(kbd, LV_EVENT_CANCEL, NULL) == LV_RESULT_OK && ta) lv_obj_send_event(ta, LV_EVENT_CANCEL, NULL);   // nothing left to delete: out
}

// Whichever of the two is up in what the keys work now, `root`.
static bool s_on_grid = false;
static bool writing(lv_obj_t* root) { return (s_on_grid = gridOn(root)) || padOn(root); }
static void keys(uint8_t held, uint8_t down, uint8_t up, uint32_t now, bool shot) {
  if (s_on_grid) { gridKeys(held, down, up, now, shot); gridHeld(now); } else padKeys(held, down, up, now, shot);
}

}  // namespace kb
