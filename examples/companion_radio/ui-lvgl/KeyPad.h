#pragma once
// Text written with the arrow keys and OK (keysUi(), Board.h) in two presses a
// letter, with nothing to travel over: Settings > Keyboard > Type (padWanted(),
// Keyboard.h); the other type is KeyGrid.h. The
// first picks one of five groups of five, the second one of the five in it; the
// five lie on the screen as the keys do on the device, OK at the left.
//
//   held at the first press   Up: capitals (once, then locked), Down: digits and
//                             symbols, the second script; Left: a word deleted;
//                             Right: the cursor; OK: done
//   held at the second press  the letter's accents, five at a time, the one
//                             picked last under the key that was held
//   digits, held Down again   what the field's owner offers whole (padWord():
//                             {loc}, {time}...), five at a time
//   Return                    the character before the cursor deleted (or back to
//                             the groups); held, closed with the text kept
//
// It hangs on the lv_keyboard its screens made (Keyboard.h's create()), which
// keeps the field, the size and the READY / CANCEL events: they know no
// difference. The letters and their accents are Keyboard.h's.
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp after Widgets.h.

namespace kb {

enum : uint8_t { SLOT_UP, SLOT_LEFT, SLOT_OK, SLOT_RIGHT, SLOT_DOWN, SLOTS5 };
static const uint32_t PAD_HOLD_MS = 450, PAD_REPEAT_MS = 220;

// 25 to a page, by group, then by slot. " " is always OK, OK.
enum : uint8_t { PP_LAT, PP_CYR, PP_GRK, PP_SYM, PP_SYM2, PP_COUNT };   // a script's page is its KB_ALPHABET_*
static const char* const PAD_PAGES[PP_COUNT][25] = {
  { "a","b","c","d","e",  "f","g","h","i","j",  "k","l"," ","m","n",  "o","p","r","s","t",  "u","v","w","y","z" },
  { "а","б","в","г","д",  "е","ж","з","и","к",  "л","м"," ","н","о",  "п","р","с","т","у",  "х","ч","ы","ь","я" },
  { "α","β","γ","δ","ε",  "ζ","η","θ","ι","κ",  "λ","μ"," ","ν","ξ",  "ο","π","ρ","σ","τ",  "υ","φ","χ","ψ","ω" },
  { ".",",","?","!","-",  "1","2","3","4","5",  "(",")"," ",":",";",  "6","7","8","9","0",  "/","@","#","&","+" },
  { "\"","'","*","=","%", "<",">","[","]","\\", "{","}"," ","^","~",  "€","$","£","°","|",  "_","`","§","±","×" },
};
// Letters a page has no room for, behind the one they are nearest to.
static const ::kbd::Variant PAD_MORE[] = {
  { "k", "q" }, { "z", "x" }, { "е", "э" }, { "и", "й" }, { "ч", "шщц" }, { "у", "ю" }, { "п", "ф" },
};

struct Pad {
  lv_obj_t* kbd;                               // the keyboard it hangs on
  lv_obj_t *cell[SLOTS5], *small[SLOTS5][SLOTS5];   // a group's five
  lv_obj_t *big[SLOTS5], *acc[SLOTS5], *space[SLOTS5];   // one letter, the first of its accents; the space bar's mark
  lv_obj_t *note[4][2], *back;
};
static PSRAM_BSS Pad s_pads[4];                // a page's own and a popup's over it
static Pad* s_p = &s_pads[0];                  // the one written with; what follows is its
#define s_pad (s_p->kbd)
static uint8_t s_pad_page = PP_LAT;
static int8_t s_pad_group = -1;                // picked by the first press
static uint8_t s_pad_shift = 0;                // 1: the next letter, 2: locked
static bool s_pad_cursor = false;              // the arrows move the cursor
static char s_pad_acc[24][10];                 // the accents offered, in the order of the slots
static bool s_pad_whole = false;               // ... or the field's words
static int s_pad_acc_n = 0, s_pad_acc_from = 0;
static char s_pad_base[8];

// Words written whole, in place of the buttons a touch keyboard has beside it.
static const char* s_pad_words[16];            // static strings
static int s_pad_words_n = 0;
static lv_obj_t* s_pad_words_ta = nullptr;     // the field they are for
static void padWord(lv_obj_t* ta, const char* word) {
  if (s_pad_words_ta != ta) {
    s_pad_words_ta = ta;
    s_pad_words_n = 0;
    lv_obj_add_event_cb(ta, [](lv_event_t* e) { if (s_pad_words_ta == lv_event_get_current_target_obj(e)) s_pad_words_ta = nullptr; }, LV_EVENT_DELETE, NULL);
  }
  if (s_pad_words_n < 16) s_pad_words[s_pad_words_n++] = word;
}
static bool hasWords(lv_obj_t* kbd) { return s_pad_words_ta && s_pad_words_ta == lv_keyboard_get_textarea(kbd); }
static bool padHasWords() { return hasWords(s_pad); }

static void padText(const char* low, char* out, size_t n) {
  if (s_pad_shift && s_pad_page <= PP_GRK) ::kbd::toUpperUtf8(low, out, n); else snprintf(out, n, "%s", low);
}
// The accents behind a letter: what the page left out, the letters of the
// interface's own language, then the rest of its table.
static void accents(const char* base, char* out, size_t n);
static void padAccents(const char* base, char* out, size_t n) {
  out[0] = '\0';
  if (s_pad_page > PP_GRK) return;
  accents(base, out, n);
}
static void accents(const char* base, char* out, size_t n) {
  out[0] = '\0';
  auto more = [&](const char* list) {
    char one[8];
    for (int i = 0, k = ::kbd::utf8Len(list); i < k; i++) {
      ::kbd::utf8At(list, i, one);
      if (!strstr(out, one) && strlen(out) + strlen(one) < n) strcat(out, one);
    }
  };
  if (padWanted()) for (const ::kbd::Variant& m : PAD_MORE) if (!strcmp(m.base, base)) more(m.variants);
  if (!base[1]) {
    const i18n::Lang* ui = i18n::byId(i18n::activeId());
    const uint8_t own = ::kbd::altResolve(::kbd::ALT_AUTO, ui && ui->id ? ui->code : nullptr);
    char v[24];
    if (own >= ::kbd::ALT_FIRST_LANG) { ::kbd::altLetters(own, base[0], v, sizeof(v)); more(v); }
  }
  if (const char* v = ::kbd::variantsFor(base)) more(v);
}

static void padShow() {
  if (!s_pad) return;
  const bool acc = s_pad_acc_n > 0;
  for (int g = 0; g < SLOTS5; g++) {
    const bool groups = s_pad_group < 0 && !s_pad_cursor && !acc;
    char big[24] = "", side[8] = "";
    if (s_pad_cursor) {
      static const char* const MOVE[SLOTS5] = { "|" LV_SYMBOL_LEFT, LV_SYMBOL_LEFT, LV_SYMBOL_OK, LV_SYMBOL_RIGHT, LV_SYMBOL_RIGHT "|" };
      snprintf(big, sizeof(big), "%s", MOVE[g]);
    } else if (acc) {
      const int i = s_pad_acc_from + g;
      if (i < s_pad_acc_n) { if (s_pad_whole) snprintf(big, sizeof(big), "%s", s_pad_acc[i]); else padText(s_pad_acc[i], big, sizeof(big)); }
    } else if (!groups) {
      const char* l = PAD_PAGES[s_pad_page][s_pad_group * 5 + g];
      padText(l, big, sizeof(big));
      char v[64], one[8];
      padAccents(l, v, sizeof(v));
      const char* recent = recentFor(l);
      if (v[0]) { ::kbd::utf8At(v, 0, one); padText(recent ? recent : one, side, sizeof(side)); }
    }
    for (int k = 0; k < SLOTS5; k++) {
      char t[8] = "";
      if (groups) padText(PAD_PAGES[s_pad_page][g * 5 + k], t, sizeof(t));
      setText(s_p->small[g][k], t[0] == ' ' ? "" : t);
    }
    const bool space = groups ? g == SLOT_OK : big[0] == ' ';
    setText(s_p->big[g], big);
    lv_obj_set_style_text_font(s_p->big[g], s_pad_whole ? THEME_FONT_BODY : THEME_FONT_LARGE, 0);
    setText(s_p->acc[g], side);
    lv_obj_align(s_p->big[g], LV_ALIGN_CENTER, side[0] ? -9 : 0, 0);
    lv_obj_set_hidden(s_p->space[g], !space);
    lv_obj_align(s_p->space[g], LV_ALIGN_CENTER, groups ? -22 : 0, 5);
    lv_obj_set_hidden(s_p->cell[g], !groups && !big[0]);
    lv_obj_set_style_bg_color(s_p->cell[g], lv_color_hex(groups ? theme::SURFACE_2 : theme::mix(theme::ACCENT, theme::SURFACE, 25)), 0);
  }
  const bool first = s_pad_group < 0 && !s_pad_cursor && !acc;
  const char* next = s_pad_page <= PP_GRK ? "123 ?!" : s_pad_page == PP_SYM && !s_pad_whole && padHasWords() ? "{ }" : s_pad_page == PP_SYM ? "#+=" : altScript() == PP_CYR && hasAlt() && s_script == mainScript() ? "абв" : "abc";
  char side[2][32];
  textfit::fmt(side[0], sizeof(side[0]), LV_SYMBOL_LEFT " %s", TR("word"));
  textfit::fmt(side[1], sizeof(side[1]), LV_SYMBOL_RIGHT " %s", TR("cursor"));
  const char* note[4][2] = {
    { TR("hold OK"), TR("done") },
    { LV_SYMBOL_UP, s_pad_shift == 2 ? "abc" : s_pad_shift ? "ABC " LV_SYMBOL_OK : "ABC" },
    { side[0], side[1] },
    { LV_SYMBOL_DOWN, next },
  };
  if (!first) for (int i = 0; i < (s_pad_whole ? 3 : 4); i++) note[i][0] = note[i][1] = "";
  if (!first && !acc && !s_pad_cursor) { note[1][0] = TR("hold"); note[1][1] = TR("accents"); }
  if (acc && s_pad_acc_n > SLOTS5 && s_pad_whole) { note[1][0] = LV_SYMBOL_NEW_LINE; note[1][1] = TR("more"); }
  else if (acc && s_pad_acc_n > SLOTS5) { note[3][0] = LV_SYMBOL_NEW_LINE; note[3][1] = TR("more"); }
  for (int i = 0; i < 4; i++) for (int k = 0; k < 2; k++) setText(s_p->note[i][k], note[i][k]);
  setText(s_p->back, first ? LV_SYMBOL_BACKSPACE : acc && s_pad_acc_n > SLOTS5 ? LV_SYMBOL_RIGHT : LV_SYMBOL_LEFT);
}

static void padReset(uint8_t page) {
  s_pad_page = page;
  s_pad_group = -1;
  s_pad_acc_n = s_pad_acc_from = 0;
  s_pad_cursor = s_pad_whole = false;
  padShow();
}

static void padBuild(lv_obj_t* kbd) {
  // OK at the left end, the arrows, Return at the right: as on the device.
  static const int16_t X[SLOTS5] = { 134, 68, 2, 200, 134 }, Y[SLOTS5] = { 0, 49, 49, 49, 98 };
  static const int8_t DX[SLOTS5] = { 8, -7, -22, 23, 8 }, DY[SLOTS5] = { -14, 0, 0, 0, 13 };   // a group's five the same way
  static const char* const NONE[] = { "" };
  for (Pad& p : s_pads) if (!p.kbd) { s_p = &p; break; }
  *s_p = Pad{};
  s_pad = kbd;
  lv_keyboard_set_popovers(kbd, false);
  lv_buttonmatrix_set_map(kbd, NONE);
  lv_obj_set_style_bg_color(kbd, lv_color_hex(theme::BG), 0);
  lv_obj_set_style_pad_all(kbd, 0, 0);
  lv_obj_set_style_border_width(kbd, 0, 0);
  lv_obj_set_scrollable(kbd, false);
  for (int g = 0; g < SLOTS5; g++) {
    lv_obj_t* c = s_p->cell[g] = lv_obj_create(kbd);
    lv_obj_remove_style_all(c);
    lv_obj_set_clickable(c, false);
    lv_obj_set_scrollable(c, false);
    lv_obj_set_pos(c, X[g], Y[g]);
    lv_obj_set_size(c, 62, 47);
    lv_obj_set_style_radius(c, theme::RADIUS, 0);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
    if (g == SLOT_OK) {
      lv_obj_set_style_border_width(c, 1, 0);
      lv_obj_set_style_border_color(c, lv_color_hex(theme::ACCENT), 0);
    }
    for (int k = 0; k < SLOTS5; k++) {
      s_p->small[g][k] = label(c, "", THEME_FONT_BODY, k == SLOT_OK ? theme::VALUE : theme::TEXT);
      lv_obj_align(s_p->small[g][k], LV_ALIGN_CENTER, DX[k], DY[k]);
    }
    s_p->big[g] = label(c, "", THEME_FONT_LARGE, theme::TEXT);
    s_p->acc[g] = label(c, "", THEME_FONT_BODY, theme::VALUE);
    lv_obj_align(s_p->acc[g], LV_ALIGN_CENTER, 14, 0);
    s_p->space[g] = lv_obj_create(c);
    lv_obj_remove_style_all(s_p->space[g]);
    lv_obj_set_size(s_p->space[g], 12, 2);
    lv_obj_set_style_bg_color(s_p->space[g], lv_color_hex(theme::VALUE), 0);
    lv_obj_set_style_bg_opa(s_p->space[g], LV_OPA_COVER, 0);
  }
  static const int16_t NX[4] = { 2, 200, 2, 200 }, NY[4] = { 2, 2, 100, 100 }, NW[4] = { 128, 118, 128, 118 };
  for (int i = 0; i < 4; i++)
    for (int k = 0; k < 2; k++) {
      lv_obj_t* l = s_p->note[i][k] = label(kbd, "", THEME_FONT_SMALL, k || i == 2 ? theme::TEXT_MUTED : theme::VALUE);
      lv_obj_set_width(l, NW[i]);
      lv_obj_set_pos(l, NX[i], NY[i] + 4 + k * 17);
      lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    }
  s_p->back = label(kbd, "", THEME_FONT_BODY, theme::VALUE);
  lv_obj_set_width(s_p->back, 54);
  lv_obj_set_pos(s_p->back, 264, 63);
  lv_obj_set_style_text_align(s_p->back, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_add_event_cb(kbd, [](lv_event_t* e) { for (Pad& p : s_pads) if (p.kbd == lv_event_get_current_target_obj(e)) p.kbd = nullptr; }, LV_EVENT_DELETE, NULL);
  s_pad_shift = 0;
  padReset(s_script);
}

static void padUse(lv_obj_t* kbd, uint8_t page) {
  for (Pad& p : s_pads) if (p.kbd == kbd) { s_p = &p; s_pad_shift = 0; padReset(page); }
}
// The one up in what the keys work now, `root`: under a popup it waits.
static bool padOn(lv_obj_t* root) {
  for (Pad& p : s_pads) {
    if (!p.kbd || !lv_obj_is_visible(p.kbd)) continue;
    lv_obj_t* o = p.kbd;
    while (o && o != root) o = lv_obj_get_parent(o);
    if (!o) continue;
    if (s_p != &p) padUse(p.kbd, s_script);
    return true;
  }
  return false;
}

static void padSend(lv_event_code_t code) {   // as lv_keyboard's OK and hide keys: may delete the pad
  lv_obj_t* k = s_pad;
  lv_obj_t* ta = lv_keyboard_get_textarea(k);
  padReset(s_script);
  s_pad_shift = 0;
  if (lv_obj_send_event(k, code, NULL) == LV_RESULT_OK && ta) lv_obj_send_event(ta, code, NULL);
}

static void padType(const char* low) {
  lv_obj_t* ta = lv_keyboard_get_textarea(s_pad);
  char t[8];
  padText(low, t, sizeof(t));
  if (ta) { lv_textarea_add_text(ta, t); keepCursor(ta); }
  if (s_pad_shift == 1) s_pad_shift = 0;
  padReset(low[0] == ' ' && s_pad_page > PP_GRK ? s_script : s_pad_page);   // a space after digits: letters again
}

static void padOfferWords() {
  padReset(PP_SYM);
  s_pad_whole = true;
  for (int i = 0; i < s_pad_words_n; i++) snprintf(s_pad_acc[s_pad_acc_n++], sizeof(s_pad_acc[0]), "%s", s_pad_words[i]);
  padShow();
}

// The first press of a pair held.
static void padHeld(int slot) {
  lv_obj_t* ta = lv_keyboard_get_textarea(s_pad);
  switch (slot) {
    case SLOT_UP:    s_pad_shift = (s_pad_shift + 1) % 3; padShow(); break;
    case SLOT_LEFT:  if (ta) { deleteWord(ta); keepCursor(ta); } break;
    case SLOT_RIGHT: s_pad_cursor = true; padShow(); break;
    case SLOT_OK:    padSend(LV_EVENT_READY); break;
    default:
      if (s_pad_page <= PP_GRK) padReset(PP_SYM);
      else if (s_pad_page == PP_SYM && !s_pad_whole && padHasWords()) padOfferWords();
      else if (s_pad_page == PP_SYM) padReset(PP_SYM2);
      else {
        if (hasAlt()) s_script = s_script == mainScript() ? altScript() : mainScript();
        padReset(s_script);
      }
  }
}
// A letter held: its accents, the last one picked where the finger is.
static void padOffer(int slot) {
  const char* base = PAD_PAGES[s_pad_page][s_pad_group * 5 + slot];
  char v[64];
  padAccents(base, v, sizeof(v));
  const int n = ::kbd::utf8Len(v);
  if (!n) { padType(base); return; }
  snprintf(s_pad_base, sizeof(s_pad_base), "%s", base);
  const char* recent = recentFor(base);
  s_pad_acc_n = 0;
  for (int i = 0; i < n && s_pad_acc_n < 24; i++) {
    ::kbd::utf8At(v, i, s_pad_acc[s_pad_acc_n]);
    if (recent && i && !strcmp(s_pad_acc[s_pad_acc_n], recent)) std::swap(s_pad_acc[0], s_pad_acc[s_pad_acc_n]);
    s_pad_acc_n++;
  }
  // The first under the held key; past the end of a short list the rest stay empty.
  while (s_pad_acc_n <= slot) s_pad_acc[s_pad_acc_n++][0] = '\0';
  if (slot) std::swap(s_pad_acc[0], s_pad_acc[slot]);
  s_pad_acc_from = 0;
  padShow();
}
static void padPress(int slot) {
  lv_obj_t* ta = lv_keyboard_get_textarea(s_pad);
  if (s_pad_cursor) {
    if (!ta) return;
    if (slot == SLOT_OK) padReset(s_pad_page);
    else if (slot == SLOT_UP) lv_textarea_set_cursor_pos(ta, 0);
    else if (slot == SLOT_DOWN) lv_textarea_set_cursor_pos(ta, LV_TEXTAREA_CURSOR_LAST);
    else if (slot == SLOT_LEFT) lv_textarea_cursor_left(ta);
    else lv_textarea_cursor_right(ta);
  } else if (s_pad_acc_n) {
    const int i = s_pad_acc_from + slot;
    if (i >= s_pad_acc_n || !s_pad_acc[i][0]) return;
    if (s_pad_whole) {
      if (ta) { lv_textarea_add_text(ta, s_pad_acc[i]); keepCursor(ta); }
      padReset(s_script);
      return;
    }
    recentSet(s_pad_base, s_pad_acc[i]);
    char t[8];
    snprintf(t, sizeof(t), "%s", s_pad_acc[i]);
    padType(t);
  } else if (s_pad_group < 0) {
    s_pad_group = (int8_t)slot;
    padShow();
  } else padType(PAD_PAGES[s_pad_page][s_pad_group * 5 + slot]);
}

// From pollKeys() while the pad is up: the keys held now and as they were.
// `shot`: Return went into a screenshot with the side button, it does nothing here.
static void padKeys(uint8_t held, uint8_t down, uint8_t up, uint32_t now, bool shot) {
  static const uint8_t KEY[SLOTS5] = { PAD_UP, PAD_LEFT, PAD_OK, PAD_RIGHT, PAD_DOWN };
  static uint32_t since = 0;
  static uint8_t key = 0;      // the one followed: the last to go down
  static bool done = false;    // it did what it does held
  if (down) { key = down & (uint8_t)-down; since = now; done = false; }
  if (key == PAD_RETURN && shot) key = 0;
  if (!key) return;
  int slot = -1;
  for (int i = 0; i < SLOTS5; i++) if (KEY[i] == key) slot = i;
  if ((held & key) && now - since >= PAD_HOLD_MS) {
    if (slot >= 0 && s_pad_cursor) { padPress(slot); since = now - PAD_HOLD_MS + 90; done = true; return; }   // along the text
    if (slot == SLOT_LEFT && done && s_pad_group < 0) { padHeld(slot); since = now - PAD_HOLD_MS + PAD_REPEAT_MS; return; }   // word by word
    if (done) return;
    done = true;
    if (key == PAD_RETURN) padSend(LV_EVENT_CANCEL);
    else if (s_pad_whole && slot == SLOT_DOWN) padHeld(slot);
    else if (s_pad_acc_n) padPress(slot);
    else if (s_pad_group < 0) { padHeld(slot); if (s_pad_cursor) key = 0; else if (slot == SLOT_LEFT) since = now; }
    else padOffer(slot);
    return;
  }
  if (!(up & key)) return;
  const uint8_t was = key;
  key = 0;
  if (done) return;
  if (was != PAD_RETURN) { padPress(slot); return; }
  lv_obj_t* ta = lv_keyboard_get_textarea(s_pad);
  if (s_pad_acc_n > SLOTS5 && s_pad_acc_from + SLOTS5 < s_pad_acc_n) { s_pad_acc_from += SLOTS5; padShow(); }   // the next five
  else if (s_pad_whole) padReset(s_script);
  else if (s_pad_group >= 0 || s_pad_cursor) padReset(s_pad_page);
  else if (ta && lv_textarea_get_text(ta)[0]) { lv_textarea_delete_char(ta); keepCursor(ta); }
  else padSend(LV_EVENT_CANCEL);   // nothing left to delete: out
}

#undef s_pad
}  // namespace kb
