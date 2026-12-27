#pragma once
// What a keyboard with Latin keycaps types in another script: the CardKB
// (ui-new/CardKB.h) and the Cardputer ADV's own keyboard. The script is the
// on-screen keyboard's letters page (KeyboardWidget::typedScript()), Fn+Space
// goes on to the other one. Pure data and lookups, tested on the host
// (test/test_key_layouts).
//
// The CardKB has 26 letter keys, a comma and a period: the letters that lie to
// the right of them on a PC keyboard are typed with Fn. The Cardputer has those
// keys, and types them as a PC does.
#include "KeyboardData.h"

namespace kbd {

// NodePrefs::keyboard_cyrillic, stored: append, never reorder.
enum : uint8_t { CYR_RUSSIAN = 0, CYR_UKRAINIAN = 1, CYR_PHONETIC = 2, CYR_LAYOUT_COUNT = 3 };

struct KeyLayout {
  const char* letters;   // what the keys a to z type, in that order
  const char* fn;        // Fn + key: "<key><its letters> ...", as in ALT_LANGS; a key not here has variantsFor()
  const char* marks;     // the keys that aren't letters, on a full keyboard only (the Cardputer): "<char><what it types> ..."
};

// The marks of a Russian PC keyboard: the digits' row gives with Shift what the letters took the place of.
#define KBD_PC_MARKS ";ж ,б .ю /. [х :Ж <Б >Ю ?, (Х &? ^: $; @\" {( }) "

static const KeyLayout CYRILLIC_LAYOUTS[CYR_LAYOUT_COUNT] = {
  { "фисвуапршолдьтщзйкыегмцчня", "pх lж kэљ ,б .ю tёє hһҳ zѕ xћҷҗ jөђ",     KBD_PC_MARKS "'э ]ъ `ё \"Э )Ъ ~Ё" },
  { "фисвуапршолдьтщзйкіегмцчня", "pх lж kєэљ ,б .ю sїы tёє hһҳ zѕ xћҷҗ jөђ", KBD_PC_MARKS "'є ]ї `' \"Є )Ї" },
  { "абцдефгхийклмнопярстужвьыз", "cчћҷџ sш wщ uюўұүӯ eэёє oёө xъ",      "[ш ]щ \\э =ч `ю (Ш )Щ |Э +Ч ~Ю {( })" },
};
#undef KBD_PC_MARKS

// A Greek PC keyboard.
static const KeyLayout GREEK_LAYOUT = { "αβψδεφγηιξκλμνοπ;ρστθωςχυζ", "", "" };

// The letters of one key in a "<key><letters> ..." list, "" when it isn't there.
static inline void keyListed(const char* list, char key, char* out, size_t out_size) {
  out[0] = '\0';
  for (const char* p = list; *p; ) {
    const char* end = strchr(p, ' ');
    if (!end) end = p + strlen(p);
    if (*p == key) {
      size_t n = (size_t)(end - p - 1);
      if (n >= out_size) n = out_size - 1;
      memcpy(out, p + 1, n);
      out[n] = '\0';
      return;
    }
    p = *end ? end + 1 : end;
  }
}

// What the key that types `c` in Latin types in this layout, a capital for a capital.
// full: a keyboard with a PC's keys for the marks.
static inline void layoutKey(const KeyLayout& l, char c, bool full, char* out /* >= 5 bytes */) {
  const bool upper = c >= 'A' && c <= 'Z';
  if (upper || (c >= 'a' && c <= 'z')) {
    char low[5];
    utf8At(l.letters, (upper ? c - 'A' : c - 'a'), low);
    if (upper) toUpperUtf8(low, out, 5);
    else       strcpy(out, low);
    return;
  }
  if (full) keyListed(l.marks, c, out, 5);
  if (!full || !out[0]) { out[0] = c; out[1] = '\0'; }
}

// What Fn + a key types, its letters in the order the same key again gives them.
static inline void layoutFn(const KeyLayout& l, char key, char* out, size_t out_size) {
  keyListed(l.fn, key, out, out_size);
  if (out[0] || key < 'a' || key > 'z') return;
  char base[5];
  layoutKey(l, key, false, base);
  const char* v = base[1] ? variantsFor(base) : nullptr;
  if (v) { strncpy(out, v, out_size - 1); out[out_size - 1] = '\0'; }
}

}  // namespace kbd
