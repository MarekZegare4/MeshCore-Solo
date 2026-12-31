#pragma once

#include <helpers/ui/DisplayDriver.h>
#include <Arduino.h>
#include "PopupMenu.h"
#include "icons.h"   // mini-icons for the special-key row (⇧ ⌫ ⎵ ✓)
#include "../NodePrefs.h"
#include "../TextFit.h"
#include "../ui-core/KeyLayouts.h"     // a physical keyboard's Cyrillic and Greek
#include "../ui-core/KeyboardData.h"   // shared long-press variants + case table

// Layout constants shared by all keyboard users.
// Two pages: letters (page 0) and symbols (page 1), toggled by the "#@"/"abc"
// special key. Space lives only on the ⎵ special key now, so the freed grid
// slot on page 0 holds the comma; punctuation is grouped as . , ! ?
static const int KB_PAGES      = 2;
static const char KB_CHARS[KB_PAGES][4][10] = {
  { // page 0 — letters + digits
    {'a','b','c','d','e','f','g','h','i','j'},
    {'k','l','m','n','o','p','q','r','s','t'},
    {'u','v','w','x','y','z','.',',','!','?'},
    {'1','2','3','4','5','6','7','8','9','0'},
  },
  { // page 1 — symbols + digits (ASCII only — one byte per key)
    {'@','#','&','*','(',')','-','_','+','='},
    {'/','\\',':',';','\'','"','<','>','[',']'},
    {'{','}','|','~','^','$','%','`',',','.'},
    {'1','2','3','4','5','6','7','8','9','0'},
  },
};
static const int KB_ROWS_CHAR  = 4;
static const int KB_COLS_CHAR  = 10;
static const int KB_SPECIAL    = 6;   // ⇧ ⎵ ⌫ {} #@/abc ✓

// T9 multi-tap layout (Settings › Keyboard). A classic phone keypad: 9 cells (keys
// 1-9) laid out 3x3, each holding a handful of letters/symbols. Repeated Enter
// presses on the same cell within KB_T9_TIMEOUT_MS cycle through the group, ending
// on the cell's own digit (computed as '1'+cell, not stored here) before wrapping.
// Keys 0/*/# aren't part of the grid — space/backspace/etc. already live on the
// special row below, shared with the ABC layout.
static const int KB_T9_ROWS = 3;
static const int KB_T9_COLS = 3;
static const uint32_t KB_T9_TIMEOUT_MS = 800;
static const char* const KB_T9_GROUPS[KB_PAGES][9] = {
  { ".,!?'-", "abc", "def", "ghi", "jkl", "mno", "pqrs", "tuv", "wxyz" },   // page 0 — letters
  { "@#&", "*()", "-_+", "=/\\", ":;'\"", "<>[]", "{}|~", "^$%`", ",." },  // page 1 — symbols
};

// PIN input layout: Classic number pad
static const int KB_PIN_ROWS     = 4;
static const int KB_PIN_COLS     = 3;
static const int KB_PIN_SPECIAL  = 3;   // backspace, abc kb switch & submit
static const char KB_PIN_DIGITS[KB_PIN_ROWS][KB_PIN_COLS] = {
  {'1','2','3'},
  {'4','5','6'},
  {'7','8','9'},
  {' ','0',' '},
};

// Non-Latin keyboard scripts. NodePrefs::keyboard_main_alphabet/
// keyboard_alt_alphabet (Settings > Keyboard's Main/Additional rows) pick
// which script occupies page 0 (the keyboard's default/opening page) and
// which joins it as page 1 -- either can be Latin, Cyrillic, or Greek; the
// same value in both collapses to a single-script + Symbols cycle (see
// hasAltAlphabet()). Every alphabet here must fall inside the misc-fixed
// font's U+0020-04FF range (src/helpers/ui/MiscFixedFont.h) since that's what
// actually draws these glyphs on-screen.
//
// Unlike KB_CHARS (single ASCII byte per cell), these hold UTF-8 strings —
// Cyrillic is 2 bytes/codepoint — so cells are `const char*`, not `char`.
// KeyboardWidget's insertion/backspace/T9-cycle logic works in codepoints via
// the kbUtf8*() helpers below, not raw bytes, to stay correct for either.

// Cyrillic ABC grid: rows 0-2 hold the 30 letters that fit alphabetically
// (а-э); row 3 holds the remaining 3 (ё, ю, я) plus basic punctuation. No
// digit row on this page (digits are already reachable via the Symbols page,
// same as the Latin page's own row 3 duplicates them there).
static const char* const KB_CYRILLIC_CHARS[4][10] = {
  { "а","б","в","г","д","е","ж","з","и","й" },
  { "к","л","м","н","о","п","р","с","т","у" },
  { "ф","х","ц","ч","ш","щ","ъ","ы","ь","э" },
  { "ю","я","ё",".",",","!","?","-","'","\"" },
};
// Cyrillic T9 groups: the classic Russian phone-keypad distribution. Cell 0
// (digit '1') is punctuation, matching KB_T9_GROUPS' page-0 convention;
// cells 1-8 (digits '2'-'9') hold the 33 letters, 3-5 per key.
static const char* const KB_T9_GROUPS_CYRILLIC[9] = {
  ".,!?'-", "абвг", "деёжз", "ийкл", "мноп", "рсту", "фхцч", "шщъыь", "эюя"
};

// Greek ABC grid: the 24-letter modern alphabet plus final sigma (ς, used
// only at the end of a word — σ is the regular form) = 25 letters, fitting
// rows 0-2 with 5 basic punctuation marks to spare; row 3 keeps the digit row
// (unlike Cyrillic or most of the Latin-diacritic alphabets below, Greek has
// room left over in its own letter rows).
// NOTE: monotonic Modern Greek normally marks stress with a tonos accent
// (ά έ ή ί ό ύ ώ) — omitted here to keep this a single, simple page. Fine for
// informal/transliteration-style typing; flag if proper accented Greek
// composition turns out to matter and we can add a second Greek page for them.
static const char* const KB_GREEK_CHARS[4][10] = {
  { "α","β","γ","δ","ε","ζ","η","θ","ι","κ" },
  { "λ","μ","ν","ξ","ο","π","ρ","σ","ς","τ" },
  { "υ","φ","χ","ψ","ω",".",",","!","?","'" },
  { "1","2","3","4","5","6","7","8","9","0" },
};
// Greek T9 groups: cell 0 (digit '1') is punctuation; cells 1-8 (digits
// '2'-'9') split the 25 letters roughly evenly, final sigma grouped with the
// regular sigma it's a variant of.
static const char* const KB_T9_GROUPS_GREEK[9] = {
  ".,!?'-", "αβγ", "δεζ", "ηθι", "κλμ", "νξο", "πρσς", "τυφ", "χψω"
};

// Buffer cap for typed text, in bytes. Matches MeshCore's MAX_TEXT_LEN
// (10*CIPHER_BLOCK_SIZE = 160) so a full-length message can be composed; each
// field passes its own smaller max to begin() where its store is smaller.
static const int KB_MAX_LEN    = 160;
static const int KB_COUNT_FROM = 40;    // a message's bytes left show from here on (the L2's too)

// Longest preview line we render per row, in CHARACTERS. Caps the per-line
// stack buffers so a very wide display (small font → many chars per line)
// can't overrun them.
static const int KB_PREVIEW_CAP = 46;
// The same cap in BYTES. Every alphabet this keyboard can produce fits the
// misc-fixed font's U+0020-04FF range, i.e. at most 2 UTF-8 bytes per
// codepoint -- so a full line of Cyrillic/Greek/accented text is twice as
// many bytes as it is characters.
static const int KB_PREVIEW_BYTES = KB_PREVIEW_CAP * 2;

// ── UTF-8 helpers for the alt-alphabet pages ─────────────────────────────────
// KB_CHARS/KB_T9_GROUPS content is ASCII (1 byte/char); KB_CYRILLIC_CHARS and
// KB_T9_GROUPS_CYRILLIC are UTF-8 (2 bytes/char in this range). These helpers
// let insertion, backspace and T9 cycling work in codepoints for either,
// instead of assuming 1 byte == 1 character.

// Apply Shift/caps to every codepoint in a UTF-8 string, writing the result
// (same codepoint count, each independently shifted) into `out`. Every script
// here pairs lower/uppercase differently, so each gets its own rule:
//  - ASCII a-z and Cyrillic а-я: flat -0x20 codepoint offset. ё/Ё (U+0451/
//    U+0401) break the Cyrillic pattern by 0x50 and are special-cased.
//  - Latin-1 Supplement à-þ (U+00E0-00FE, used by every Latin-diacritic
//    alphabet below — ö/ü/é/á/etc.): also a flat -0x20 offset, same as ASCII —
//    the block was designed as parallel case pairs. U+00F7 (÷, division sign)
//    sits in that numeric range but isn't a letter; excluded. ß (U+00DF) has
//    no simple uppercase in this range (its uppercase ẞ is U+1E9E, outside
//    Lemon's U+0020-04FF) — left as-is. ÿ (U+00FF, French) is the one letter
//    in this block whose uppercase Ÿ (U+0178) falls outside it entirely —
//    special-cased before the range rule.
//  - Latin Extended-A (ą/č/ĺ/œ/etc., U+0100-017F): NOT a flat offset like
//    Latin-1 — this block alternates even=uppercase/odd=lowercase in adjacent
//    pairs, so lowercase - 1 = uppercase. But the parity flips around the
//    unpaired codepoints ĸ (U+0138), ŉ (U+0149) and Ÿ (U+0178), so a single
//    "odd=lower" rule is wrong for U+0139-0148 and U+0179-017E (ł ń ź ż
//    among others) — see the four sub-ranges below; ı and ſ are the
//    only remaining exceptions and appear in no keyboard table here.
//  - Greek α-ω (U+03B1-03C9): flat -0x20 offset, same shape as Cyrillic/ASCII.
//    Final sigma ς (U+03C2) is the one exception — it has no uppercase of its
//    own; -0x20 would land on U+03A2, which is unassigned. It capitalizes to
//    regular Σ (U+03A3) instead, same as σ, and is special-cased before the
//    general range rule (03C2 falls inside 03B1-03C9, so order matters here).
// Used both for a single cell (one codepoint) and a whole T9 group label/string.
static void kbApplyCapsUtf8(const char* in, bool caps, char* out, size_t out_size) {
  size_t o = 0;
  const uint8_t* p = (const uint8_t*)in;
  while (*p) {
    uint32_t cp = DisplayDriver::decodeCodepoint(p);
    // Shared case table (ui-core/KeyboardData.h). ß stays ß here: its
    // uppercase ẞ (U+1E9E) is outside the misc-fixed font's U+0020-04FF.
    if (caps && cp != 0x00DF) cp = kbd::toUpper(cp);
    // Copied only if it fits with the NUL: a grid cell's buffer holds just one
    // 2-byte letter, which a flat "4 bytes free" check left empty.
    char enc[4];
    size_t n = kbd::encode(cp, enc);
    if (o + n >= out_size) break;
    memcpy(out + o, enc, n);
    o += n;
  }
  out[o] = '\0';
}

// Codepoint count of a UTF-8 string (byte length overcounts once a 2-byte
// alphabet is involved — this is what T9 cycling needs instead of strlen()).
static int kbUtf8Len(const char* s) {
  int n = 0;
  const uint8_t* p = (const uint8_t*)s;
  while (*p) { DisplayDriver::decodeCodepoint(p); n++; }
  return n;
}

// Extract the idx-th codepoint of a UTF-8 string as its own NUL-terminated
// UTF-8 bytes in `out` (>= 5 bytes). Empty string if idx is out of range.
static void kbUtf8CharAt(const char* s, int idx, char* out) {
  const uint8_t* p = (const uint8_t*)s;
  for (int i = 0; *p; i++) {
    const uint8_t* start = p;
    DisplayDriver::decodeCodepoint(p);
    if (i == idx) {
      int n = (int)(p - start);
      memcpy(out, start, n);
      out[n] = '\0';
      return;
    }
  }
  out[0] = '\0';
}

// Byte width of the LAST codepoint in buf[0..len) — for backspace and the T9
// in-place replace, which must remove/overwrite a whole codepoint, not one
// byte (a lone trailing continuation byte would otherwise corrupt a 2-byte
// character). Capped at 4 (UTF-8's max), though this codebase's alphabets are
// all <= 2 bytes today.
static int kbUtf8LastCharBytes(const char* buf, int len) {
  if (len <= 0) return 0;
  int n = 1;
  while (n < len && n < 4 && ((uint8_t)buf[len - n] & 0xC0) == 0x80) n++;
  return n;
}

// Byte width of the codepoint STARTING at buf[pos] (pos in [0,len)) — the
// forward counterpart to kbUtf8LastCharBytes, for moving the edit cursor
// right by one whole codepoint instead of one byte.
static int kbUtf8CharBytesAt(const char* buf, int pos, int len) {
  if (pos >= len) return 0;
  uint8_t c = (uint8_t)buf[pos];
  int n = 1;
  if ((c & 0xE0) == 0xC0)      n = 2;
  else if ((c & 0xF0) == 0xE0) n = 3;
  else if ((c & 0xF8) == 0xF0) n = 4;
  if (pos + n > len) n = len - pos;   // truncated/corrupt sequence: don't overrun
  return n;
}

// The variants of a letter, reachable by Hold-Enter on that letter's cell on
// an ABC page of any script (see handleInput's KEY_CONTEXT_MENU
// block and the accent_active state machine): one popup for the accented
// letters of all the languages, as a phone's long-press picker. Each
// entry is one UTF-8 string of
// concatenated variants (like KB_T9_GROUPS_* group strings), read with the
// same kbUtf8Len()/kbUtf8CharAt() helpers used there.
// Ligature/non-diacritic letters are filed under their conventional key, same
// as a phone keyboard's long-press: ß (German) -> s, œ (French) -> o. ĺ/ŕ
// (Slovak) are l/r with an acute, not i/e variants, so they're filed there.
// The tables themselves are shared with every frontend (kbd::variantsFor(),
// ui-core/KeyboardData.h).

// A full keyboard built into the device (the Cardputer ADV) types every key
// itself and has no joystick, so a text field never shows the on-screen grid:
// always the CardKB's Compact layout, whatever Settings say (the setting is
// the CardKB's only).
#if defined(CARDPUTER_ADV)
  #define KB_BUILTIN_KEYBOARD 1
#else
  #define KB_BUILTIN_KEYBOARD 0
#endif

// The keyboard driver's Alt+<letter> codes (KEY_ALT_LETTER, helpers/ui/
// UIScreen.h) are kbd::ALT_KEYS' keys.
static_assert(sizeof(kbd::ALT_KEYS) == sizeof(KEY_ALT_LETTERS) && sizeof(kbd::ALT_KEYS) == KEY_ALT_COUNT + 1,
              "KEY_ALT_LETTERS must be kbd::ALT_KEYS");
#if UI_EXT_KEYBOARD
// Fn+<key> as the CardKB sends it: 0x80 + the key's index in its key map
// (M5Stack's unit_CardKB.cpp), apart from every other key code. Its Fn+Esc
// (0x80) and Fn+Enter (0xA3) never get this far (UITask::handleCardKBByte()).
static const char CARDKB_FN_KEYS[48] = {
  0,0,0,0,0,0,0,0,0,0,0,0,0,                                     // esc,1-0,bs,tab
  'q','w','e','r','t','y','u','i','o','p', 0, 0,0,                // q-p, (unused), LEFT,UP
  'a','s','d','f','g','h','j','k','l', 0, 0,0,                    // a-l, enter, DOWN,RIGHT
  'z','x','c','v','b','n','m', ',','.', 0,                        // z-m, comma,period,space
};
static const char CARDKB_FN_UP    = (char)0x99;
static const char CARDKB_FN_SPACE = (char)0xAF;
static inline bool keyIsFn(char c) { return (uint8_t)c >= 0x80 && (uint8_t)c <= 0xAF; }
#else
static inline bool keyIsFn(char) { return false; }
#endif


static const int KB_PH_MAX     = 20;  // max placeholders in list (PopupMenu::PM_MAX_ITEMS=24 is the hard ceiling)
static const int KB_PH_LEN     = 30;  // max placeholder string length incl. null -- sized for the longest
                                       // CLI-command candidate (AdminScreen), not just the short {x} tokens
static const int KB_PH_VISIBLE = 3;   // items shown at once in overlay

struct KeyboardWidget;
// Optional hook: if set, called right before the placeholder picker opens so
// the caller can repopulate the list contextually (e.g. AdminScreen's CLI
// command autocomplete, filtered by what's already typed). When set, picking
// an entry also replaces the in-progress word (the text since the last
// space) instead of appending it -- true completion, not insertion. Fields
// that don't set this (the common case -- {loc}/{time} etc.) keep the
// original static-list, append-only behaviour untouched.
typedef void (*PlaceholderRefreshFn)(KeyboardWidget& kb, void* ctx);

struct KeyboardWidget {
  char buf[KB_MAX_LEN + 1];
  int  len;
  int  max_len;
  int  cursor_pos;    // insertion point into buf, in bytes; defaults to len (append)
  bool cursor_mode;   // true while UP-from-row-0 has parked the grid to reposition cursor_pos
  bool accent_active = false;   // true while the Hold-Enter accent popup is open
  const char* accent_letters = "";   // the held cell's, or Fn's key's (kbd::variantsFor())
  int  accent_sel    = 0;       // selected variant within that group
  bool pin_kb_mask_enabled = false; // Whether pin keyboard should mask input
  // The number pad (beginPin) instead of the user's ABC / T9 layout; its ABC
  // key drops back to that layout for a password with letters.
  bool pin_mode = false;
  // What is being typed ("New PIN", "Password", a channel name...), shown at
  // the right of the preview; set it after begin(), which clears it. Kept past
  // the PIN pad's ABC switch.
  const char* prompt = nullptr;
  // What the message may take once sent (a channel's "Name: " comes out of it,
  // a {loc} grows): sent_limit 0 = max_len as typed. sent_len measures `buf`
  // as it will go out; both are set by the owner after begin(). Input stops
  // there, and the bytes left show near it (see render()).
  int sent_limit = 0;
  int (*sent_len)(const char* buf, void* ctx) = nullptr;
  void* sent_ctx = nullptr;
  static const int PIN_MAX_LEN = 16;
  // One-button boards (ui-new/OneButton.h): the strip instead of the grid --
  // see stripKey(). Set by UITask every loop.
  bool one_button = false;
  int8_t strip_sel = 0;     // the item under the cursor
  int8_t strip_group = -1;  // a letter group open (its letters on the strip), or -1
  // A turn of the ring glides (OLED), as Home's page turn: +1 on, -1 back, 0 at rest.
  static const unsigned long STRIP_SLIDE_MS = 180;
  int8_t strip_dir = 0;
  unsigned long strip_t0 = 0;
  int  row, col;
  int  page;        // see totalPages()/scriptAt()/pageIsSymbols() below
  bool caps;
  // Shift is one-shot by default (like a phone keyboard: capitalises just the
  // next letter, then reverts) — Hold-Enter on Shift toggles caps_lock, which
  // keeps it on for a whole run of capitals instead.
  bool caps_lock = false;
  bool _physical_t9_input = false;
  const char* input_mode_hint = nullptr;
  bool hide_keyboard_grid = false;
#if defined(GAT562_T9)
  bool hw_t9 = false;     // the board's own 12-key pad is answering
  int  _hw_key = -1;      // the pad key being typed (0..11), -1: none
#endif
  // Set by render() every time it's actually called; UITask clears it before
  // curr->render() each frame (beginFrame()) so it reflects only "was the
  // keyboard the thing on screen this frame" -- lets the alert overlay (new
  // message toast) skip drawing over a full-screen keyboard, regardless of
  // which screen (Messages/Bot/Settings/Admin/...) currently owns it.
  bool _visible = false;
  void beginFrame() { _visible = false; }
  bool isVisible() const { return _visible; }

  // True while the plain letter/symbol grid is the active input surface --
  // showing, no placeholder/accent popup open, not mid cursor-reposition.
  // Used by CardKB's Compact-mode handling (UITask::pollCardKB()) to tell
  // "grid navigation" apart from every other state arrows/Enter already mean
  // something else in (those all render their own visible feedback, so they
  // don't need Compact's special-casing).
  bool inPlainGridState() const { return isVisible() && !_ph_menu.active && !cursor_mode && !accent_active; }

  char _ph_buf[KB_PH_MAX][KB_PH_LEN];
  int  _ph_count;
  PopupMenu _ph_menu;
  PlaceholderRefreshFn _ph_refresh = nullptr;
  void* _ph_refresh_ctx = nullptr;
  const char* _ph_title = TRN("Placeholder:");   // popup title -- overridable so e.g. AdminScreen can say "Commands:"
  void setPlaceholderRefresh(PlaceholderRefreshFn fn, void* ctx, const char* title = TRN("Placeholder:")) {
    _ph_refresh = fn; _ph_refresh_ctx = ctx; _ph_title = title;
  }

  // Live setting lookup — set once by UITask::begin(). NULL only in tests/tools
  // that construct a KeyboardWidget standalone, in which case isT9() defaults
  // to ABC and mainScript()/altScript() default to Latin-only.
  NodePrefs* prefs = nullptr;
  bool isT9() const { return _physical_t9_input || (prefs && prefs->keyboard_type == 1); }
  bool isPin() const { return pin_mode; }
  // Which script occupies page 0 (the keyboard's default/opening page) and
  // which occupies page 1 (reached by the #@/abc cycle key) -- Settings >
  // Keyboard's Main/Additional rows. Additional equal to Main collapses to no
  // second page at all (see hasAltAlphabet).
  uint8_t mainScript() const { return prefs ? prefs->keyboard_main_alphabet : NodePrefs::KB_ALPHABET_LATIN_ONLY; }
  uint8_t altScript()  const { return prefs ? prefs->keyboard_alt_alphabet  : NodePrefs::KB_ALPHABET_LATIN_ONLY; }
  bool hasAltAlphabet() const { return altScript() != mainScript(); }

  // T9 multi-tap state: which grid cell is mid-cycle (-1 = none), its cycle
  // position, and when the last Enter landed on it (for the timeout).
  int      t9_cell = -1;
  int      t9_cycle = 0;
  // Alt+<letter> cycling (kbd::altLetters()): the last Alt code typed (-1 =
  // none), which of its letters that was, and the cursor right after it.
  // The same code again, the cursor not moved, replaces it with the next one.
  int      alt_code = -1;
  int      alt_step = 0;
  int      alt_end = 0;
  uint8_t  letters_page = 0;   // the page of letters last shown (typedScript())
  uint32_t t9_last_ms = 0;
  // Caps state the *first* tap of the current T9 cycle applied -- reused by every
  // later cycling tap on the same cell, since one-shot Shift is consumed (see
  // below) right after that first tap, before the user has settled on a letter.
  // Without this, cycling to the 2nd/3rd/... candidate would always render
  // lowercase regardless of Shift.
  bool     t9_caps = false;

  int gridRows() const { return isPin() ? KB_PIN_ROWS : (isT9() ? KB_T9_ROWS : KB_ROWS_CHAR); }
  int gridCols() const { return isPin() ? KB_PIN_COLS : (isT9() ? KB_T9_COLS : KB_COLS_CHAR); }

  // ── Page model ────────────────────────────────────────────────────────────
  // Logical page order: 0 = mainScript(), [1 = altScript(), if it differs],
  // last = symbols. Without a distinct additional script this is exactly the
  // original 2-page cycle; a distinct one inserts its page in the middle, so
  // the #@/abc key's existing cycle (case 4 below) reaches it for free.
  int totalPages() const { return hasAltAlphabet() ? 3 : 2; }
  bool pageIsSymbols(int pg) const { return pg == totalPages() - 1; }
  void openSymbolsPage() {
    if (!_visible || isPin() || _ph_menu.active || cursor_mode || accent_active) return;
    page = totalPages() - 1;
    t9_cell = -1;
  }

  void backspaceTyped() {
    if (_visible) handleInput(0x08);
  }

  // Which script (Latin/Cyrillic/Greek) the given non-symbols page shows.
  uint8_t scriptAt(int pg) const { return pg == 0 ? mainScript() : altScript(); }

  // One script's ABC-grid cell content as a NUL-terminated UTF-8 string (1
  // codepoint). Latin comes back through a small scratch buffer since
  // KB_CHARS stores single ASCII bytes, not strings; Cyrillic/Greek cells are
  // literal string-table entries, returned directly.
  const char* scriptCellStr(uint8_t script, int r, int c) const {
    switch (script) {
      case NodePrefs::KB_ALPHABET_CYRILLIC: return KB_CYRILLIC_CHARS[r][c];
      case NodePrefs::KB_ALPHABET_GREEK:    return KB_GREEK_CHARS[r][c];
      default: {
        static char single[2];
        single[0] = KB_CHARS[0][r][c];
        single[1] = '\0';
        return single;
      }
    }
  }
  const char* cellStr(int r, int c) const {
    if (pageIsSymbols(page)) {
      static char single[2];
      single[0] = KB_CHARS[1][r][c];
      single[1] = '\0';
      return single;
    }
    return scriptCellStr(scriptAt(page), r, c);
  }

  // One script's T9 group string (UTF-8) for the given cell (0-8).
  const char* scriptT9GroupStr(uint8_t script, int cell) const {
    switch (script) {
      case NodePrefs::KB_ALPHABET_CYRILLIC: return KB_T9_GROUPS_CYRILLIC[cell];
      case NodePrefs::KB_ALPHABET_GREEK:    return KB_T9_GROUPS_GREEK[cell];
      default:                              return KB_T9_GROUPS[0][cell];
    }
  }
  const char* t9GroupStr(int cell) const {
    if (pageIsSymbols(page)) return KB_T9_GROUPS[1][cell];
    return scriptT9GroupStr(scriptAt(page), cell);
  }

  // Compact ASCII hint for the #@/abc key when it's about to switch to
  // `script`'s page. Deliberately ASCII (not the script's own glyphs): it's
  // two characters wide in a one-sixth-of-the-screen cell, and "CY"/"GR" name
  // the destination more legibly at that size than a sample glyph would.
  static const char* scriptHint(uint8_t script) {
    switch (script) {
      case NodePrefs::KB_ALPHABET_CYRILLIC: return "CY";
      case NodePrefs::KB_ALPHABET_GREEK:    return "GR";
      default:                              return "abc";
    }
  }

  enum Result { NONE, DONE, CANCELLED };

  void begin(const char* initial = "", int max = KB_MAX_LEN) {
    max_len = (max > KB_MAX_LEN) ? KB_MAX_LEN : max;
    textfit::copy(buf, (size_t)max_len + 1, initial);   // a longer initial text cut on a whole letter
    len = strlen(buf);
    cursor_pos = len;
    cursor_mode = false;
    accent_active = false;
    accent_letters = "";
    accent_sel = 0;
    row = col = 0;
    page = letters_page = 0;
    caps = false;
    caps_lock = false;
    pin_kb_mask_enabled = false;
    pin_mode = false;
    strip_sel = 0;
    strip_group = -1;
    strip_dir = 0;
    prompt = nullptr;
    sent_limit = 0;
    sent_len = nullptr;
    sent_ctx = nullptr;
    t9_cell = -1;
    t9_cycle = 0;
    alt_code = -1;
    _ph_menu.active = false;
    _ph_refresh = nullptr;      // opt-in per session -- the owning screen re-sets it if it wants
    _ph_refresh_ctx = nullptr;  // contextual autocomplete right after this begin()
    _ph_title = TRN("Placeholder:");
    // default placeholders — always available
    _ph_count = 0;
    addPlaceholder("{loc}");
    addPlaceholder("{time}");
  }

  // Open keyboard in PIN mode
  void beginPin(const char* initial = "", int max = PIN_MAX_LEN, bool mask = false, const char* label = nullptr) {
    begin(initial, max);
    pin_mode = true;
    prompt = label;
    pin_kb_mask_enabled = mask; // Mask input of number field
  }

  // Insert one UTF-8 codepoint (a grid cell's own glyph, or a picked accent
  // variant) at cursor_pos, applying Shift/caps-lock the same way every cell
  // commit does. Shared by the plain-Latin-cell commit below and the accent
  // popup's Enter commit, so the two paths can't drift apart.
  // False when it doesn't fit (nothing inserted).
  bool insertGlyph(const char* one, bool use_caps) {
    char shown[5];
    kbApplyCapsUtf8(one, use_caps, shown, sizeof(shown));
    int n = (int)strlen(shown);
    if (len + n > max_len) return false;
    memmove(buf + cursor_pos + n, buf + cursor_pos, len - cursor_pos);
    memcpy(buf + cursor_pos, shown, n);
    len += n;
    cursor_pos += n;
    buf[len] = '\0';
    return true;
  }

  // Insert one character typed on a physical keyboard. The CardKB and the
  // Cardputer have Latin keycaps: on a Cyrillic or Greek page a key types that
  // script's letter instead (ui-core/KeyLayouts.h), so what the page shows is
  // what the keys give; Fn+Space (toggleScript()) goes to the other script. The
  // source sends the case, so no Shift/caps-lock is applied. The keypads
  // (KeyShield, Simpson) send finished letters, taken as they are.
  void insertTyped(char c) {
    t9_cell = -1;   // otherwise a same-cell T9 tap within KB_T9_TIMEOUT_MS would
                    // overwrite this character instead of inserting a new one
    char one[5] = { c, '\0' };
#if UI_EXT_KEYBOARD
    if (const kbd::KeyLayout* l = typedLayout()) kbd::layoutKey(*l, c, KB_BUILTIN_KEYBOARD, one);
#endif
    insertGlyph(one, false);
  }

#if UI_EXT_KEYBOARD
  // The script the physical keys type: the letters page last shown (the
  // symbols page has none).
  uint8_t typedScript() {
    if (!pageIsSymbols(page)) letters_page = (uint8_t)page;
    return scriptAt(letters_page);
  }
  // Its layout, nullptr for Latin (the keycaps' own letters) and in a PIN.
  const kbd::KeyLayout* typedLayout() {
    if (isPin()) return nullptr;
    const uint8_t s = typedScript();
    if (s == NodePrefs::KB_ALPHABET_GREEK) return &kbd::GREEK_LAYOUT;
    if (s != NodePrefs::KB_ALPHABET_CYRILLIC) return nullptr;
    const uint8_t v = prefs ? prefs->keyboard_cyrillic : 0;
    return &kbd::CYRILLIC_LAYOUTS[v < kbd::CYR_LAYOUT_COUNT ? v : 0];
  }

  // Fn+Space: on to the other script, if Settings have two.
  void toggleScript() {
    if (isPin() || !hasAltAlphabet()) return;
    typedScript();
    page = letters_page ? 0 : 1;
    t9_cell = -1;
  }

  // Fn+<key>: in Latin the letters of the language Settings have (Fn letters),
  // the accent popup without one; in another script the letters beside
  // the key or its variants, typed at once, the same key again right after
  // giving the next one.
  void typeFn(uint8_t fn) {
    if (_ph_menu.active || cursor_mode || accent_active) return;
    const char key = CARDKB_FN_KEYS[fn & 0x3F];
    const kbd::KeyLayout* l = typedLayout();
    if (!l) {
      if (key < 'a') return;
#if !KB_HAS_ALT_KEY   // its own Alt types the language's, Fn every accent
      const uint8_t lang = altLanguage();
      if (lang == kbd::ALT_OFF) return;
      if (lang != kbd::ALT_ALL) {
        char own[24];
        kbd::altLetters(lang, key, own, sizeof(own));
        if (own[0]) { typeFnLetters(fn, own); return; }
      }
#endif
      openAccentFor(key);   // no language picked, or none of its letters there
      return;
    }
    char letters[24];
    kbd::layoutFn(*l, key, letters, sizeof(letters));
    typeFnLetters(fn, letters);
  }
  void typeFnLetters(uint8_t fn, const char* letters) {
    typeCycled(fn, letters, caps);
    if (caps && !caps_lock) caps = false;
  }

  // The letters Fn gives, as many as fit: "Fn: pх lж kэ". list: as
  // kbd::ALT_LANGS' keys.
  void fnHint(DisplayDriver& d, const char* list, char* out, size_t out_size) {
    strcpy(out, "Fn:");
    size_t n = 3;
    for (const char* p = list; *p; ) {
      char one[5];
      kbUtf8CharAt(p + 1, 0, one);
      if (n + 2 + strlen(one) >= out_size) break;
      const size_t was = n;
      n += (size_t)snprintf(out + n, out_size - n, " %c%s", *p, one);
      if (d.getTextWidth(out) > d.width()) { out[was] = '\0'; break; }
      p = strchr(p, ' ');
      if (!p) break;
      p++;
    }
    if (n == 3) textfit::copy(out, out_size, TR("Fn+letter: accent"));
  }

  // Fn+Up: the letter before the cursor to a capital and back. The CardKB has
  // no Shift together with Fn, so it's how a letter typed with Fn gets one.
  void flipCase() {
    if (cursor_pos <= 0 || _ph_menu.active || accent_active) return;
    const int n = kbUtf8LastCharBytes(buf, cursor_pos);
    char was[5], now[5];
    memcpy(was, buf + cursor_pos - n, n);
    was[n] = '\0';
    kbd::toUpperUtf8(was, now, sizeof(now));
    if (strcmp(was, now) == 0) kbd::toLowerUtf8(was, now, sizeof(now));
    if ((int)strlen(now) != n) return;   // no other case, or of another length (ß)
    memcpy(buf + cursor_pos - n, now, n);
  }
#endif

#if UI_EXT_KEYBOARD || KB_HAS_ALT_KEY
  // The first of `letters`; the same key (code) again right after, the next
  // one in its place.
  void typeCycled(int code, const char* letters, bool cap) {
    const int n = kbUtf8Len(letters);
    if (n == 0) { alt_code = -1; return; }
    t9_cell = -1;
    if (code == alt_code && cursor_pos == alt_end && n > 1) {
      deleteBeforeCursor();
      alt_step = (alt_step + 1) % n;
    } else {
      alt_step = 0;
    }
    char one[5];
    kbUtf8CharAt(letters, alt_step, one);
    if (!insertGlyph(one, cap)) { alt_code = -1; return; }
    alt_code = code;
    alt_end = cursor_pos;
  }
#endif

#if UI_EXT_KEYBOARD
  // The Alt letters setting with Auto resolved (kbd::altResolve()).
  uint8_t altLanguage() const {
    const i18n::Lang* ui = i18n::byId(i18n::activeId());
    return kbd::altResolve(prefs ? prefs->keyboard_alt_letters : kbd::ALT_AUTO,
                           ui && ui->id ? ui->code : nullptr);
  }

#endif
#if KB_HAS_ALT_KEY
  // Alt+<letter>: idx is the key's place in KEY_ALT_LETTERS, + KEY_ALT_COUNT
  // with Shift (the capital). Again right after, the same key cycles to its
  // next letter, in place of the last one.
  void typeAltLetter(int idx) {
    const bool shift = idx >= KEY_ALT_COUNT;
    char letters[48];
    kbd::altLetters(altLanguage(), kbd::ALT_KEYS[idx % KEY_ALT_COUNT], letters, sizeof(letters));
    typeCycled(idx, letters, shift);
  }
#endif

#if defined(SIMPSON)
  void typePhysicalT9Cell(int cell, bool uppercase) {
    if (!_visible || isPin() || cell < 0 || cell >= KB_T9_ROWS * KB_T9_COLS ||
        _ph_menu.active || cursor_mode || accent_active) return;

    const int saved_row = row;
    const int saved_col = col;
    const int saved_page = page;
    const bool saved_caps = caps;
    row = cell / KB_T9_COLS;
    col = cell % KB_T9_COLS;
    page = 0;
    caps = uppercase;
    _physical_t9_input = true;
    handleInput(KEY_ENTER);
    _physical_t9_input = false;
    row = saved_row;
    col = saved_col;
    page = saved_page;
    caps = saved_caps;
  }
#endif

#if defined(GAT562_T9)
  // Same key layout as the ZephCore port of this pad.
  const char* hwT9Group(int key) const {
    static const char* const plain[12] = {
      ",.!?<>1", "abcABC2", "defDEF3", "ghiGHI4", "jklJKL5", "mnoMNO6",
      "pqrsPQRS7", "tuvTUV8", "wxyzWXYZ9", "*+", " 0", "#^" };
    static const char* const polish[12] = {
      ",.!?<>1", "abcąćABCĄĆ2", "defęDEFĘ3", "ghiGHI4", "jklłJKLŁ5", "mnońóMNOŃÓ6",
      "pqrsśPQRSŚ7", "tuvTUV8", "wxyzźżWXYZŹŻ9", "*+", " 0", "#^" };
    const i18n::Lang* ui = i18n::byId(i18n::activeId());
    return (ui && ui->code && strcmp(ui->code, "pl") == 0) ? polish[key] : plain[key];
  }

  void typeHwT9(int key) {
    if (!_visible || isPin() || key < 0 || key > 11 ||
        _ph_menu.active || cursor_mode || accent_active) return;
    const int saved_row = row, saved_col = col, saved_page = page;
    const bool saved_caps = caps;
    row = 0; col = 0; page = 0; caps = false;
    _hw_key = key;
    _physical_t9_input = true;
    handleInput(KEY_ENTER);
    _physical_t9_input = false;
    _hw_key = -1;
    row = saved_row; col = saved_col; page = saved_page; caps = saved_caps;
  }
#endif

  void clearPlaceholders() { _ph_count = 0; }

  void addPlaceholder(const char* ph) {   // once each: a sensor may offer one the caller adds too
    for (int i = 0; i < _ph_count; i++) if (strcmp(_ph_buf[i], ph) == 0) return;
    if (_ph_count < KB_PH_MAX) {
      strncpy(_ph_buf[_ph_count], ph, KB_PH_LEN - 1);
      _ph_buf[_ph_count][KB_PH_LEN - 1] = '\0';
      _ph_count++;
    }
  }

  // Opens the placeholder picker directly -- same as navigating the grid to
  // the special row's {} cell and pressing Enter (see handleInput's KEY_ENTER
  // special-row case 3, which now calls this too). Used by CardKB's Compact
  // mode (UITask::pollCardKB(), plain Tab) so a placeholder is reachable
  // without ever seeing or navigating the grid.
  void openPlaceholders() {
    t9_cell = -1;   // finalize any pending multi-tap cycle -- the pick below moves the
                    // cursor, so a later same-cell tap must not "continue" onto it
    if (_ph_refresh) _ph_refresh(*this, _ph_refresh_ctx);   // contextual repopulate, if wired up
    _ph_menu.begin(i18n::tr(_ph_title), KB_PH_VISIBLE);
    for (int i = 0; i < _ph_count; i++) _ph_menu.addItem(_ph_buf[i]);
  }

  // Moves the text cursor directly (LEFT/RIGHT one codepoint, UP/DOWN to
  // start/end) without engaging cursor_mode's grid-boundary wrap (continuing
  // into the special row / row 0 once already at an end) -- that wrap exists
  // so a physical-button user can see where they land back on the grid, which
  // doesn't apply here: CardKB's Compact mode never navigates the grid at
  // all, so there's no grid position to wrap into. See pollCardKB().
  void moveCursorDirect(char key) {
    t9_cell = -1;   // same invariant every other cursor-moving path keeps: a pending
                    // multi-tap cycle must not resume against a moved cursor and
                    // overwrite an unrelated character. (cursor_mode gets this for
                    // free -- its KEY_UP entry point already clears t9_cell.)
    if (key == KEY_LEFT)       { if (cursor_pos > 0)   cursor_pos -= kbUtf8LastCharBytes(buf, cursor_pos); }
    else if (key == KEY_RIGHT) { if (cursor_pos < len) cursor_pos += kbUtf8CharBytesAt(buf, cursor_pos, len); }
    // Up / down: a word back / on, as in cursor mode.
    else if (key == KEY_UP)    { cursor_pos = wordStartBefore(cursor_pos); }
    else if (key == KEY_DOWN)  { cursor_pos = wordEndAfter(cursor_pos); }
  }

  // Word steps for cursor mode: back to the start of the word before the
  // cursor, on to the end of the one after it. Spaces are ASCII, so every stop
  // is a codepoint boundary.
  int wordStartBefore(int p) const {
    while (p > 0 && buf[p - 1] == ' ') p--;
    while (p > 0 && buf[p - 1] != ' ') p--;
    return p;
  }
  int wordEndAfter(int p) const {
    while (p < len && buf[p] == ' ') p++;
    while (p < len && buf[p] != ' ') p++;
    return p;
  }

  // Backspace: the codepoint before the cursor.
  void deleteBeforeCursor() {
    t9_cell = -1;
    if (cursor_pos <= 0) return;
    int n = kbUtf8LastCharBytes(buf, cursor_pos);
    memmove(buf + cursor_pos - n, buf + cursor_pos, len - cursor_pos);
    len -= n; cursor_pos -= n;
    buf[len] = '\0';
  }

  // PIN preview: what it's for, centred, and the digits below it spaced out
  // (filled soft squares when masked), with an underline on the next slot.
  void renderPinPreview(DisplayDriver& display, int sep_y) {
    const int lh = display.getLineHeight(), cw = display.getCharWidth();
    const int pitch = cw + 3;
    const int y = sep_y - lh;              // digits on the last preview line
    int title_y = y - lh - 1;
    if (title_y < 0) title_y = 0;
    if (prompt && title_y + lh <= y) display.drawTextCentered(display.width() / 2, title_y, prompt);
    const int slots = len + (len < max_len ? 1 : 0);
    int x = display.width() / 2 - (slots * pitch - 3) / 2;
    for (int i = 0; i < slots; i++, x += pitch) {
      if (i == len) { display.fillRect(x, y + lh - 2, cw, display.sepH()); continue; }   // next digit goes here
      if (pin_kb_mask_enabled) {
        display.fillSoftRect(x, y + 1, cw, lh - 3);
      } else {
        char d[2] = { buf[i], 0 };
        display.setCursor(x, y);
        display.print(d);
      }
    }
  }

  int render(DisplayDriver& display) {
    _visible = true;
    if (one_button) return renderStrip(display);
    // A stale mid-cycle T9 press (no further input since) finalizes on its own —
    // the character is already committed to buf, this just stops a later Enter
    // on the same cell from being treated as a continued cycle.
    if (t9_cell >= 0 && millis() - t9_last_ms > KB_T9_TIMEOUT_MS) t9_cell = -1;

    // Single UI font (misc-fixed 5x7) covers Latin/Greek/Cyrillic — the keyboard
    // renders in it directly, no per-render font switching or headroom padding.
    display.setTextSize(1);
    display.setColor(UIColor::primary_txt);

    const int rows = gridRows();
    const int cols = gridCols();
    const int lh      = display.getLineHeight();
    const int cw      = display.getCharWidth();
    const int cell_w  = display.width() / cols;
    bool compact_ui = KB_BUILTIN_KEYBOARD || (prefs && prefs->keyboard_cardkb_compact);
    // compact: don't stretch cells beyond lh; freed vertical space goes to preview lines.
    // Compact mode only ever draws 2 short hint lines (no grid, no status line
    // -- see below), but reserves at least as much height as the smallest real
    // grid (T9's 3 rows) would need, rather than shrinking to just those 2
    // lines, so the preview keeps the same height whichever mode is on.
    // A tall screen (the 4.2" panel: 20 lines) gives the keys half a line more each.
    const int key_lh    = display.height() >= 18 * lh ? lh * 3 / 2 : lh;
    const bool hide_grid = hide_keyboard_grid && !isPin();
    const int kb_h      = hide_grid ? lh : (compact_ui ? (KB_T9_ROWS + 1) * lh : (rows + 1) * key_lh);
    const int preview_h = display.height() - kb_h - display.sepH();
    const int prev_lines = (preview_h / lh) > 1 ? (preview_h / lh) : 1;
    const int sep_y   = prev_lines * lh;
    const int chars_y = sep_y + display.sepH();
    const int cell_h  = (display.height() - chars_y) / (rows + 1);
    const int spec_y  = chars_y + rows * cell_h;
    const int spec_w  = display.width() / KB_SPECIAL;
    const int key_ty  = key_lh > lh ? (cell_h - lh) / 2 : 0;   // a key's text, centred in a tall cell
    // A special key's icon top: by the text line as ever, by its own height in a tall cell.
    auto iconY = [&](const MiniIcon& ic) {
      return spec_y + (key_lh > lh ? (cell_h - ic.h * miniIconScale(display)) / 2 : (cell_h - lh) / 2);
    };

    // Multi-line text preview: the view follows cursor_pos (normally the end;
    // elsewhere once cursor mode has moved it).
    // Line breaks are counted in CODEPOINTS, not bytes: cpl is how many
    // characters physically fit, so dividing byte offsets by it would count a
    // 2-byte Cyrillic/Greek/accented character as two -- halving the usable
    // line width and, worse, letting a break land inside a codepoint, which
    // reaches print() as a truncated sequence and draws as garbage (both
    // display drivers are permanently single-font, so translateUTF8ToBlocks()
    // passes UTF-8 straight through). Everything else in this widget already
    // works in codepoints via the kbUtf8*() helpers; this was the last
    // byte-based holdout.
    int cpl = display.width() / cw;  // chars per preview line
    if (cpl > KB_PREVIEW_CAP) cpl = KB_PREVIEW_CAP;  // never overrun linebuf below
    // A message near its end: the bytes left at the right of the preview's last
    // line, the text wrapped short of it so the count is always there.
    char count[8];
    count[0] = '\0';
    if (!isPin() && sent_limit > 0) {
      const int n = sent_limit - sentNow();
      if (n <= KB_COUNT_FROM) {
        snprintf(count, sizeof(count), "%d", n);
        cpl -= (int)strlen(count) + 2;   // its digits, the cursor, a space
      }
    }
    if (cpl < 1) cpl = 1;
    // Which preview line the cursor sits on = how many whole codepoints precede it.
    int cursor_chars = 0;
    for (int p = 0; p < cursor_pos; ) { p += kbUtf8CharBytesAt(buf, p, len); cursor_chars++; }
    int cursor_line = cursor_chars / cpl;
    int first_line  = (cursor_line >= prev_lines) ? (cursor_line - prev_lines + 1) : 0;
    // ...and the byte offset that line starts at.
    int ps = 0;
    for (int n = first_line * cpl; n > 0 && ps < len; n--) ps += kbUtf8CharBytesAt(buf, ps, len);
    if (isPin()) {
      renderPinPreview(display, sep_y);
    } else
    for (int pl = 0; pl < prev_lines; pl++) {
      int pe = ps;   // byte offset cpl codepoints further along (or end of text)
      for (int k = 0; k < cpl && pe < len; k++) pe += kbUtf8CharBytesAt(buf, pe, len);
      // Which row the cursor is on is already decided above, by the same
      // cursor_chars / cpl the scroll window uses -- just ask it. Deriving it a
      // second time from byte offsets here is what put the cursor in the wrong
      // place: "cursor_pos >= ps and this is the bottom row" stranded it on the
      // last blank row whenever the text was shorter than the preview area,
      // and "text ends here" instead pinned it to the end of a full line
      // (drawing the '_' one character past the display width) at every
      // wrap boundary, where cursor_line has already moved to the next row.
      bool cursor_here = (first_line + pl == cursor_line);
      int line_end = (len < pe) ? len : pe;
      char linebuf[KB_PREVIEW_BYTES + 2];
      if (len > ps) {
        snprintf(linebuf, sizeof(linebuf), "%.*s", line_end - ps, buf + ps);
      } else {
        linebuf[0] = '\0';
      }
      // Mask input when pin_kb_mask is enabled
      if (pin_kb_mask_enabled) {
        char masked[KB_PREVIEW_BYTES + 2];
        int mi = 0;
        int blen = (int)strlen(linebuf);
        for (int bi = 0; bi < blen; ) {
          masked[mi++] = '*';
          bi += kbUtf8CharBytesAt(linebuf, bi, blen);
        }
        masked[mi] = '\0';
        strncpy(linebuf, masked, sizeof(linebuf));
      }
      char linebuf_t[KB_PREVIEW_BYTES + 2];
      display.translateUTF8ToBlocks(linebuf_t, linebuf, sizeof(linebuf_t));
      display.setCursor(0, pl * lh);
      display.print(linebuf_t);
      // The cursor marks the character it stands before, so the text never
      // shifts around it: underlined while typing, inverted while moving it.
      if (cursor_here) {
        int at = 0;
        for (int p = ps; p < cursor_pos; ) { p += kbUtf8CharBytesAt(buf, p, len); at++; }
        const int bx = at * cw, by = pl * lh;
        if (cursor_mode) {
          display.fillRect(bx, by, cw, lh);
          if (cursor_pos < len && !pin_kb_mask_enabled) {
            char one[5], one_t[8];
            kbUtf8CharAt(buf + cursor_pos, 0, one);
            display.translateUTF8ToBlocks(one_t, one, sizeof(one_t));
            display.setColor(UIColor::window_bkg);
            display.setCursor(bx, by);
            display.print(one_t);
            display.setColor(UIColor::primary_txt);
          }
        } else {
          display.fillRect(bx, by + lh - display.sepH(), cw - display.sepH(), display.sepH());
        }
      }
      ps = pe;
    }
    if (count[0]) {
      const int tw = display.getTextWidth(count), y = (prev_lines - 1) * lh;
      if (count[0] == '-') {   // over (a placeholder grew): inverted
        display.fillRect(display.width() - tw - 2, y, tw + 2, lh);
        display.setColor(UIColor::window_bkg);
      }
      display.setCursor(display.width() - tw - (count[0] == '-' ? 1 : 0), y);
      display.print(count);
      display.setColor(UIColor::primary_txt);
    } else if (!isPin()) {
      // Bottom-right of the preview: what the field is, or near the limit how
      // much room is left. Only when it clears the text on that line.
      char left[20];
      const char* tag = prompt;
      if (sent_limit <= 0 && max_len > 0 && len * 4 >= max_len * 3) { textfit::fmt(left, sizeof(left), TR("%d left"), max_len - len); tag = left; }
      if (tag) {
        int tw = display.getTextWidth(tag);
        // Codepoints on the last preview line, plus the cursor if it's there.
        int total_chars = 0;
        for (int p = 0; p < len; ) { p += kbUtf8CharBytesAt(buf, p, len); total_chars++; }
        const int last_line = first_line + prev_lines - 1;
        int last_chars = total_chars - last_line * cpl;
        if (last_chars < 0) last_chars = 0;
        if (last_chars > cpl) last_chars = cpl;
        if (cursor_line == last_line) last_chars++;
        if (last_chars * cw + tw + cw <= display.width()) {
          display.setCursor(display.width() - tw, (prev_lines - 1) * lh);
          display.print(tag);
        }
      }
    }
    display.fillRect(0, sep_y, display.width(), display.sepH());

    // PIN mode
    if (isPin()) {
      const int s = miniIconScale(display);
      for (int r = 0; r < rows; r++) {
        int y = chars_y + r * cell_h;
        for (int c = 0; c < cols; c++) {
          bool sel = (row == r && col == c);
          int cx = c * cell_w;
          display.drawSelectionRow(cx, y - 1, cell_w - 1, cell_h, sel);
          char ch = KB_PIN_DIGITS[r][c];
          if (ch == ' ') continue;   // blank cells beside 0
          char ch_buf[2];
          ch_buf[0] = ch;
          ch_buf[1] = '\0';
          int tw = display.getTextWidth(ch_buf);
          display.setCursor(cx + (cell_w - tw) / 2, y + key_ty);
          display.print(ch_buf);
        }
      }
      // special row with backspace, abc kb switch & submit
      const int psw = display.width() / KB_PIN_SPECIAL;
      for (int i = 0; i < KB_PIN_SPECIAL; i++) {
        bool sel = (row == rows && col == i);
        int sx = i * psw;
        display.drawSelectionRow(sx, spec_y - 1, psw - 1, cell_h, sel);
        const MiniIcon& ic = (i == 0) ? ICON_BACKSPACE
                           : (i == 1) ? ICON_KEYBOARD
                                      : ICON_CHECK;
        int ix = sx + (psw - ic.w * s) / 2;
        miniIconDraw(display, ix, iconY(ic), ic);
      }
      return 50;
    }

    // Compact mode (Settings > Keyboard's "Ext. KB" row): an external-keyboard
    // typist never looks at the letter grid or special-row icons, so skip
    // drawing them entirely: just the shortcuts (arrows/Enter are
    // self-explanatory -- cursor movement and submit -- so they get no hint of
    // their own) and, with two scripts, which one the keys type. Physical buttons (if used
    // instead of/alongside CardKB) still drive row/col/page as normal; it
    // just won't be visible on this screen which cell is selected.
    if (compact_ui || hide_grid) {
      if (!hide_grid) {
        display.setColor(UIColor::primary_txt);
        if (cursor_mode) {
          display.drawTextCentered(display.width() / 2, chars_y, TR("<> char  ^v word"));
        } else {
          display.drawTextCentered(display.width() / 2, chars_y, TR("Tab: placeholders"));
#if UI_EXT_KEYBOARD
          // Which script the keys type and the key to the other one.
          if (hasAltAlphabet()) {
            char script[48];
            textfit::fmt(script, sizeof(script), TR("%s (Fn+Space)"), i18n::tr(NodePrefs::keyboardAlphabetLabel(typedScript())));
            display.drawTextCentered(display.width() / 2, chars_y + 2 * lh, script);
          }
          if (const kbd::KeyLayout* l = typedLayout()) {
            char keys[48];
            // On the Cardputer only the phonetic layout needs them, the others have a PC's keys.
            const bool pc = KB_BUILTIN_KEYBOARD && l != &kbd::CYRILLIC_LAYOUTS[kbd::CYR_PHONETIC];
            fnHint(display, pc ? "" : l->fn, keys, sizeof(keys));
            display.drawTextCentered(display.width() / 2, chars_y + lh, keys);
          } else {
#else
          {
#endif
#if KB_HAS_ALT_KEY
          char hint[40];
          const uint8_t alt = altLanguage();
          if (alt == kbd::ALT_OFF)      textfit::copy(hint, sizeof(hint), TR("Fn+letter: accent"));
          else if (alt == kbd::ALT_ALL) textfit::copy(hint, sizeof(hint), TR("Alt, Fn+letter: accent"));
          else textfit::fmt(hint, sizeof(hint), TR("Alt: %s  Fn: accent"), kbd::ALT_LANGS[alt - kbd::ALT_FIRST_LANG].name);
          display.drawTextCentered(display.width() / 2, chars_y + lh, hint);
#elif UI_EXT_KEYBOARD
          char keys[48];
          const uint8_t lang = altLanguage();
          fnHint(display, lang >= kbd::ALT_FIRST_LANG ? kbd::ALT_LANGS[lang - kbd::ALT_FIRST_LANG].keys : "", keys, sizeof(keys));
          if (lang != kbd::ALT_OFF) display.drawTextCentered(display.width() / 2, chars_y + lh, keys);
#else
          display.drawTextCentered(display.width() / 2, chars_y + lh, TR("Fn+letter: accent"));
#endif
          }
        }
      } else if (input_mode_hint) {
        char hint[40];
        textfit::fmt(hint, sizeof(hint), TR("FN: %s"), input_mode_hint);
        display.setColor(UIColor::primary_txt);
        display.setCursor(display.width() - display.getTextWidth(hint) - 2, display.height() - lh);
        display.print(hint);
      }
    } else {
      // character grid
      if (isT9()) {
        for (int r = 0; r < rows; r++) {
          int y = chars_y + r * cell_h;
          for (int c = 0; c < cols; c++) {
            bool sel = !cursor_mode && row == r && col == c;
            int cell = r * cols + c;
            // Label the cell "<digit><group>" so it reads like a phone keypad. The
            // digit is what the multi-tap cycle lands on after the letters (see
            // handleInput: '1'+cell). No separator space — the widest group
            // (Cyrillic "деёжз"/"шщъыь", 5 letters x up to 2 UTF-8 bytes) + digit
            // still fits with room to spare.
            char group_shown[12];
            kbApplyCapsUtf8(t9GroupStr(cell), caps, group_shown, sizeof(group_shown));
            char label[14];
            snprintf(label, sizeof(label), "%c%s", (char)('1' + cell), group_shown);
            int cx = c * cell_w;
            display.drawSelectionRow(cx, y - 1, cell_w - 1, cell_h, sel);
            int tw = display.getTextWidth(label);
            display.setCursor(tw < cell_w ? cx + (cell_w - tw) / 2 : cx, y + key_ty);   // "1.,!?'-" is wider on a portrait e-ink
            display.print(label);
          }
        }
      } else {
        for (int r = 0; r < rows; r++) {
          int y = chars_y + r * cell_h;
          for (int c = 0; c < cols; c++) {
            bool sel = !cursor_mode && row == r && col == c;
            char ch_buf[3];
            kbApplyCapsUtf8(cellStr(r, c), caps, ch_buf, sizeof(ch_buf));
            if (ch_buf[0] == ' ' && ch_buf[1] == '\0') ch_buf[0] = '_';
            int cx = c * cell_w;
            display.drawSelectionRow(cx, y - 1, cell_w - 1, cell_h, sel);
            int tw = display.getTextWidth(ch_buf);
            display.setCursor(cx + (cell_w - tw) / 2, y + key_ty);
            display.print(ch_buf);
          }
        }
      }

      // Cursor mode: the arrows drive the text cursor (see handleKey), so the
      // grid stays as it was, unselected, and the special row gives way to
      // what the keys do now.
      if (cursor_mode) {
        display.drawTextCentered(display.width() / 2, spec_y + key_ty, TR("<> char  ^v word"));
      } else {
      // special row: caps ⇧ · space ⎵ · delete ⌫ · placeholders {} (text) · OK ✓
      const int s   = miniIconScale(display);
      for (int i = 0; i < KB_SPECIAL; i++) {
        bool sel    = (row == rows && col == i);
        bool active = (i == 0 && caps);
        int sx = i * spec_w;
        display.drawSelectionRow(sx, spec_y - 1, spec_w - 1, cell_h, sel || active);
        if (i == 3 || i == 4) {               // text keys: {} picker, page toggle
          // Shows what pressing it lands on next, same "reads as the
          // destination" convention as the original 2-page abc<->#@ toggle,
          // generalized to however many pages are in the cycle right now.
          const char* lbl;
          if (i == 3) {
            lbl = "{}";
          } else {
            int next = (page + 1) % totalPages();
            lbl = pageIsSymbols(next) ? "#@" : scriptHint(scriptAt(next));
          }
          int tw = display.getTextWidth(lbl);
          display.setCursor(sx + (spec_w - tw) / 2, spec_y + key_ty);
          display.print(lbl);
        } else if (i == 1) {                  // space ⎵ — two halves side by side
          int icw = (ICON_SPACE_L.w + ICON_SPACE_R.w) * s;
          int ix  = sx + (spec_w - icw) / 2;
          miniIconDraw(display, ix, iconY(ICON_SPACE_L), ICON_SPACE_L);
          miniIconDraw(display, ix + ICON_SPACE_L.w * s, iconY(ICON_SPACE_R), ICON_SPACE_R);
        } else {
          const MiniIcon& ic = (i == 0) ? ICON_SHIFT
                             : (i == 2) ? ICON_BACKSPACE
                                        : ICON_CHECK;   // i == 5 → OK
          int ix = sx + (spec_w - ic.w * s) / 2;
          miniIconDraw(display, ix, iconY(ic), ic);
          // Underline the ⇧ icon while caps_lock is held. Without it the two
          // Shift states are indistinguishable -- caps_lock sets caps too, so
          // the highlight above is identical -- even though they behave
          // completely differently (one letter vs. every following letter).
          // caps_lock implies the cell is filled, so the current (inverted)
          // ink colour is the one that shows against it.
          if (i == 0 && caps_lock) display.fillRect(sx + 2, spec_y + cell_h - 3, spec_w - 5, display.sepH());
        }
        display.setColor(UIColor::primary_txt);
      }
      }
    }

    // Accent popup: floats over the still-visible grid (same idea as the
    // placeholder overlay just below), anchored on the held letter's own row
    // so it reads as "popping out of" that key instead of taking over the
    // whole keyboard. LEFT/RIGHT picks, Enter commits, Cancel dismisses.
    // In Compact there's no grid drawn and `row` was never deliberately
    // navigated to, so anchoring on it would just park the popup at an
    // arbitrary height (and possibly over a hint line) -- it gets a fixed slot
    // under the two hints instead.
    if (accent_active) {
      const char* group = accent_letters;
      int n = kbUtf8Len(group);
      const int pad = 3;
      int seg_w = cw * 2 + pad;
      int bw = n * seg_w;
      int max_bw = display.width() - 4;
      if (bw > max_bw) { bw = max_bw; seg_w = bw / n; }
      int bx = (display.width() - bw) / 2;
      int by = compact_ui ? (chars_y + 2 * lh + 2) : (chars_y + row * cell_h - 1);
      int bh = compact_ui ? (lh + 2) : (cell_h + 1);
      display.drawPanel(bx, by, bw, bh);
      for (int i = 0; i < n; i++) {
        char one[5]; kbUtf8CharAt(group, i, one);
        char shown[5]; kbApplyCapsUtf8(one, caps, shown, sizeof(shown));
        int x = bx + i * seg_w;
        if (i == accent_sel) {
          display.setColor(UIColor::primary_txt);
          display.fillSoftRect(x + 1, by + 1, seg_w - 1, bh - 2);
          display.setColor(UIColor::window_bkg);
        } else {
          display.setColor(UIColor::primary_txt);
        }
        int tw = display.getTextWidth(shown);
        display.setCursor(x + (seg_w - tw) / 2, by + 1);
        display.print(shown);
      }
      display.setColor(UIColor::primary_txt);
    }

    // placeholder picker overlay (drawn on top of keyboard)
    if (_ph_menu.active) _ph_menu.render(display);
    return 50;
  }

  // CardKB's Fn+letter ("alt") gesture, see UITask::pollCardKB(): open the
  // accent popup for this base Latin letter directly, skipping the
  // arrow-hunt to find its cell first. `base` always comes from CardKB's own
  // physical QWERTY layout -- CardKB is a Latin keyboard, so it always types
  // plain ASCII regardless of the on-screen grid's current page/script/T9
  // setting (those only govern what the *grid* shows for physical-button
  // navigation, a completely separate input path with its own copy of this
  // same gate at the Hold-Enter-on-a-letter-cell site in handleInput()).
  // Gating this one on the grid's page/script/T9 state would make Fn+letter
  // silently stop working whenever Main alphabet is set to Cyrillic/Greek or
  // keyboard_type to T9, even though CardKB is still typing plain Latin text
  // just fine -- so this only checks that no other exclusive input mode
  // (popup/cursor-move) is already in progress, same as inPlainGridState().
  bool openAccentFor(char base) {
    if (!isVisible() || isPin() || _ph_menu.active || cursor_mode || accent_active) return false;
    const int g = kbd::latinGroup(base);
    if (g < 0) return false;
    openAccents(kbd::LATIN_VARIANTS[g]);
    return true;
  }
  void openAccents(const char* letters) {
    accent_active = true;
    accent_letters = letters;
    accent_sel = 0;
    t9_cell = -1;
  }

  // What buf takes once sent (sent_len set), or as typed.
  int sentNow() { return sent_len ? sent_len(buf, sent_ctx) : len; }

  // A message never grows past what it may send (sent_limit, its placeholders
  // as they expand): a key that would take it there is undone. Shortening is
  // always let through, even while over (a {loc} that grew since).
  Result handleInput(char c) {
#if defined(GAT562_T9)
    // No on-screen grid with the pad: the joystick moves the text cursor,
    // a short OK ends the multi-tap cycle, a long OK sends.
    if (hw_t9 && !isPin() && !_ph_menu.active && !cursor_mode && !accent_active && !_physical_t9_input) {
      if (c == KEY_LEFT || c == KEY_RIGHT || c == KEY_UP || c == KEY_DOWN) { moveCursorDirect(c); return NONE; }
      if (c == KEY_ENTER) { t9_cell = -1; return NONE; }
      if (c == KEY_CONTEXT_MENU) c = KEY_KB_ENTER;
    }
#endif
    if (sent_limit <= 0 || isPin()) return handleKey(c);
    char was[KB_MAX_LEN + 1];
    memcpy(was, buf, len + 1);
    const int was_len = len, was_cur = cursor_pos, before = sentNow();
    Result r = handleKey(c);
    const int after = sentNow();
    if (after > sent_limit && after > before) {
      memcpy(buf, was, was_len + 1);
      len = was_len;
      cursor_pos = was_cur;
      t9_cell = -1;   // a T9 cycle would otherwise go on replacing the char before it
    }
    return r;
  }

  // ── One button: the strip ──────────────────────────────────────────────────
  // One line of items, a click on to the next (a double back), a hold picks.
  // A PIN is a combination lock: 0-9, then del and OK. Text goes in two steps:
  // a hold on a letter group opens its letters, a hold on one types it and
  // closes the group again; 2 s back from a group, or out (cancelled). Keys as
  // UITask sends them for UIScreen::EDIT_DIGITS: UP next, DOWN back, KEY_NEXT
  // pick, KEY_CANCEL.
  enum StripAct : uint8_t { S_CHAR, S_GROUP, S_SPACE, S_SHIFT, S_DEL, S_OK };
  struct StripItem { const char* label; uint8_t act; };
  static const StripItem* stripItems(bool pin, int& n) {
    static const StripItem PIN[] = {
      {"0", S_CHAR}, {"1", S_CHAR}, {"2", S_CHAR}, {"3", S_CHAR}, {"4", S_CHAR},
      {"5", S_CHAR}, {"6", S_CHAR}, {"7", S_CHAR}, {"8", S_CHAR}, {"9", S_CHAR},
      {"del", S_DEL}, {"OK", S_OK} };
    static const StripItem TEXT[] = {
      {"abc", S_GROUP}, {"def", S_GROUP}, {"ghi", S_GROUP}, {"jkl", S_GROUP}, {"mno", S_GROUP},
      {"pqrs", S_GROUP}, {"tuv", S_GROUP}, {"wxyz", S_GROUP}, {"spc", S_SPACE}, {".,?!'-", S_GROUP},
      {"0-9", S_GROUP}, {"Aa", S_SHIFT}, {"del", S_DEL}, {"OK", S_OK} };
    n = pin ? (int)(sizeof(PIN) / sizeof(PIN[0])) : (int)(sizeof(TEXT) / sizeof(TEXT[0]));
    return pin ? PIN : TEXT;
  }
  // A group's letters: its label, but "0-9" the ten digits.
  static const char* groupChars(const char* label) { return strcmp(label, "0-9") ? label : "0123456789"; }
  int stripCount() const {
    int n;
    const StripItem* it = stripItems(isPin(), n);
    return strip_group >= 0 ? (int)strlen(groupChars(it[strip_group].label)) : n;
  }

  Result stripKey(char c) {
    const int n = stripCount();
    if (c == KEY_UP || c == KEY_DOWN) {   // on, or back, round the ring
      strip_sel = (int8_t)((strip_sel + (c == KEY_UP ? 1 : n - 1)) % n);
      strip_dir = c == KEY_UP ? 1 : -1;
      strip_t0 = millis();
      return NONE;
    }
    strip_dir = 0;   // the ring changes (a group opens or closes): no glide
    if (c == KEY_CANCEL) {
      if (strip_group >= 0) { strip_sel = strip_group; strip_group = -1; return NONE; }
      return CANCELLED;
    }
    if (c != KEY_NEXT && c != KEY_ENTER) return NONE;
    int cnt;
    const StripItem* it = stripItems(isPin(), cnt);
    char one[2] = { 0, 0 };
    if (strip_group >= 0) {   // a letter of the open group
      one[0] = groupChars(it[strip_group].label)[strip_sel];
      strip_sel = strip_group;
      strip_group = -1;
    } else {
      const StripItem& sel = it[strip_sel];
      switch (sel.act) {
        case S_GROUP: strip_group = strip_sel; strip_sel = 0; return NONE;
        case S_SHIFT: caps = !caps; caps_lock = false; return NONE;
        case S_OK:    return DONE;
        case S_DEL:
          if (cursor_pos > 0) {
            int w = kbUtf8LastCharBytes(buf, cursor_pos);
            memmove(buf + cursor_pos - w, buf + cursor_pos, len - cursor_pos + 1);
            len -= w;
            cursor_pos -= w;
          }
          return NONE;
        case S_SPACE: one[0] = ' '; break;
        default:      one[0] = sel.label[0]; break;
      }
    }
    insertGlyph(one, caps && one[0] >= 'a' && one[0] <= 'z');
    if (caps && !caps_lock && one[0] >= 'a' && one[0] <= 'z') caps = false;   // one-shot, as Shift
    return NONE;
  }

  int renderStrip(DisplayDriver& d) {
    d.setTextSize(1);
    d.setColor(UIColor::primary_txt);
    const int W = d.width(), H = d.height(), lh = d.getLineHeight();
    // The prompt, then the text so far (its end, as much as fits), a cursor bar after it.
    int y = 0;
    if (prompt) { d.drawTextCentered(W / 2, y, prompt); y += lh + 2; }
    char shown[KB_MAX_LEN + 2];
    int sl = 0;
    if (isPin() && pin_kb_mask_enabled) { for (int i = 0; i < len && sl < KB_MAX_LEN; i++) shown[sl++] = '*'; shown[sl] = 0; }
    else { memcpy(shown, buf, len + 1); sl = len; }
    const char* from = shown;
    while (*from && (int)d.getTextWidth(from) > W - 6) {   // drop whole letters from the front
      from++;
      while ((*from & 0xC0) == 0x80) from++;
    }
    d.setCursor(2, y);
    d.print(from);
    const int cur_x = 2 + d.getTextWidth(from) + 1;
    d.fillRect(cur_x, y, 2, lh);
    // The strip: the item under the cursor boxed in the middle, its neighbours either side.
    int cnt;
    const StripItem* it = stripItems(isPin(), cnt);
    const int n = stripCount();
    auto label = [&](int i, char* b) -> const char* {
      if (strip_group >= 0) {
        char ch = groupChars(it[strip_group].label)[i];
        if (caps && ch >= 'a' && ch <= 'z') ch -= 32;
        b[0] = ch; b[1] = 0;
        return b;
      }
      if (it[i].act == S_SHIFT) return caps ? "AA" : "Aa";
      return it[i].label;
    };
    const int sy = H - 2 * lh - 6, gap = d.getCharWidth();
    char b0[2];
    auto wOf = [&](int i) { return (int)d.getTextWidth(label(i, b0)); };
    // A ring turn: the items glide under the box (ease-out, quick start and a
    // soft landing), the box's width easing from the old item's to the new one's.
    float p = -1;
    if (strip_dir && !d.isEink()) {
      const unsigned long el = millis() - strip_t0;
      if (el < STRIP_SLIDE_MS) { const float t = 1.0f - (float)el / STRIP_SLIDE_MS; p = 1.0f - t * t * t; }
    }
    if (p < 0) strip_dir = 0;
    auto pitch = [&](int a, int b) { return (wOf(a) + wOf(b)) / 2 + gap + 2; };   // centre to centre
    const int cur_w = wOf(strip_sel);
    int shift = 0, cw = cur_w + 4;
    if (p >= 0) {   // the item left sits where it was, the new one comes in from its side
      const int old = (strip_sel - strip_dir + n) % n;
      shift = (int)(strip_dir * pitch(old, strip_sel) * (1.0f - p) + (strip_dir > 0 ? 0.5f : -0.5f));
      const int ow = wOf(old);
      cw = ow + 4 + (int)((cur_w - ow) * p + 0.5f);
    }
    const int box_x = W / 2 - cw / 2;
    d.fillSoftRect(box_x, sy - 1, cw, lh + 2);
    // One item, a character at a time (the strip's labels are ASCII): one whose
    // middle is in the box is knocked out of it, the rest plain -- so an item
    // half under the box's edge is cut there, as is one gliding in at the
    // screen's edge. At rest only whole items show: a cut one reads as another.
    auto item = [&](int i, int cx) {
      const char* s = label(i, b0);
      int x = cx - (int)d.getTextWidth(s) / 2;
      if (p < 0 && (x < 0 || x + (int)d.getTextWidth(s) > W)) return;
      for (const char* c = s; *c; c++) {
        const char one[2] = { *c, 0 };
        const int w = d.getTextWidth(one);
        if (x >= 0 && x + w <= W) {
          const int mid = x + w / 2;
          d.setColor(mid >= box_x && mid < box_x + cw ? UIColor::window_bkg : UIColor::primary_txt);
          d.setCursor(x, sy);
          d.print(one);
        }
        x += w;
      }
    };
    const int left_n = (n - 1) / 2, right_n = n - 1 - left_n;   // each item once round the ring
    item(strip_sel, W / 2 + shift);
    for (int k = 1, cx = W / 2 + shift; k <= right_n; k++) {
      const int i = (strip_sel + k) % n;
      cx += pitch((i - 1 + n) % n, i);
      if (cx - wOf(i) / 2 > W) break;
      item(i, cx);
    }
    for (int k = 1, cx = W / 2 + shift; k <= left_n; k++) {
      const int i = (strip_sel - k + n) % n;
      cx -= pitch(i, (i + 1) % n);
      if (cx + wOf(i) / 2 < 0) break;
      item(i, cx);
    }
    d.setColor(UIColor::primary_txt);
    d.drawTextCentered(W / 2, H - lh, strip_group >= 0 ? TR("Hold:type 2s:back") : TR("Hold:pick 2s:cancel"));
    return strip_dir ? 15 : 1000;
  }

  Result handleKey(char c) {
    if (one_button) return stripKey(c);
    if (!keyIsAltLetter(c) && !keyIsFn(c)) alt_code = -1;   // any other key ends an Alt (or Fn) cycle
    // placeholder overlay consumes all input
    if (_ph_menu.active) {
      auto res = _ph_menu.handleInput(c);
      if (res == PopupMenu::SELECTED) {
        int idx = _ph_menu.selectedIndex();
        const char* ph = _ph_buf[idx];
        int ph_len = strlen(ph);
        // Contextual (refresh-hook) fields complete the in-progress word --
        // the text since the last space, up to the cursor -- instead of
        // appending after it, so picking a match doesn't duplicate what's
        // already been typed. Anything after the cursor (if it's not at the
        // end) shifts along with the insertion, same as a normal keystroke.
        int base_len = cursor_pos;
        if (_ph_refresh) {
          while (base_len > 0 && buf[base_len - 1] != ' ') base_len--;
        }
        int tail_len = len - cursor_pos;
        if (base_len + ph_len + tail_len <= max_len) {
          memmove(buf + base_len + ph_len, buf + cursor_pos, tail_len);
          memcpy(buf + base_len, ph, ph_len);
          len = base_len + ph_len + tail_len;
          cursor_pos = base_len + ph_len;
          buf[len] = '\0';
        }
      }
      return NONE;
    }

    // Cursor-positioning sub-mode (see the KEY_UP block below): the grid
    // selection is parked while LEFT/RIGHT walk cursor_pos one codepoint at a
    // time and UP/DOWN a word back / on. Once already at that end, UP and
    // DOWN continue the wrap the entry trigger interrupted: UP again lands on
    // the special row, DOWN again back on the letter grid's row 0 (so DOWN
    // right after entering, the cursor still at the end, is the way back).
    // Hold-Enter deletes before the cursor without leaving; Enter/Cancel
    // leave the mode from anywhere, typing resuming at the cursor.
    if (cursor_mode) {
      if (c == KEY_LEFT)  { if (cursor_pos > 0)   cursor_pos -= kbUtf8LastCharBytes(buf, cursor_pos); return NONE; }
      if (c == KEY_RIGHT) { if (cursor_pos < len) cursor_pos += kbUtf8CharBytesAt(buf, cursor_pos, len); return NONE; }
      if (c == KEY_UP) {
        if (cursor_pos > 0) { cursor_pos = wordStartBefore(cursor_pos); return NONE; }
        cursor_mode = false;
        row = gridRows();
        col = col * KB_SPECIAL / gridCols();
        return NONE;
      }
      if (c == KEY_DOWN) {
        if (cursor_pos < len) { cursor_pos = wordEndAfter(cursor_pos); return NONE; }
        cursor_mode = false;
        row = 0;
        return NONE;
      }
      if (c == KEY_CONTEXT_MENU || c == 0x08) { deleteBeforeCursor(); return NONE; }
      // KEY_KB_ENTER (external keyboard's Fn+Enter) leaves the mode too rather
      // than being silently eaten -- it's the one key an external-keyboard
      // typist would reach for here, and cursor mode is only ever entered from
      // a physical button, so without this it looks like a dead key.
      if (c == KEY_ENTER || c == KEY_CANCEL || c == KEY_KB_ENTER) { cursor_mode = false; return NONE; }
      return NONE;
    }

    if (accent_active) {
      const char* group = accent_letters;
      int n = kbUtf8Len(group);
      if (keyIsPrev(c)) { accent_sel = (accent_sel > 0) ? accent_sel - 1 : n - 1; return NONE; }
      if (keyIsNext(c)) { accent_sel = (accent_sel < n - 1) ? accent_sel + 1 : 0; return NONE; }
      if (c == KEY_ENTER) {
        char one[5]; kbUtf8CharAt(group, accent_sel, one);
        insertGlyph(one, caps);
        if (caps && !caps_lock) caps = false;
        accent_active = false;
        return NONE;
      }
      if (c == KEY_CANCEL) { accent_active = false; return NONE; }
      return NONE;
    }

    if (c == KEY_CANCEL) return CANCELLED;

    // Direct-typing passthrough (CardKB or similar literal-ASCII input
    // source, see UITask::pollCardKB()). Printable characters insert
    // straight at the cursor, bypassing the on-screen grid entirely -- no
    // caps re-application, the source already sends the correct case.
    // Backspace deletes the previous character. KEY_KB_ENTER submits the
    // field directly -- pollCardKB() emits it for Fn+Enter always, and for
    // plain Enter too when Compact mode's plain grid state applies (there's
    // no grid cell to commit there). Every other plain Enter (Full mode, or
    // Compact but mid popup/cursor-move) arrives here as ordinary KEY_ENTER
    // and falls through to the grid dispatch below instead, so there's still
    // no ambiguity to resolve at this layer -- pollCardKB() already decided.
    if (c == KEY_KB_ENTER) return DONE;
    if (c == 0x08) {
      deleteBeforeCursor();   // also ends any pending T9 cycle -- see the grid paths below
      return NONE;
    }
    if (c >= 0x20 && c <= 0x7E) {
      insertTyped(c);
      return NONE;
    }
#if UI_EXT_KEYBOARD
    if (keyIsFn(c)) {
      if (c == CARDKB_FN_SPACE)   toggleScript();
      else if (c == CARDKB_FN_UP) flipCase();
      else if (!isPin())          typeFn((uint8_t)c);
      return NONE;
    }
#endif
#if KB_HAS_ALT_KEY
    if (keyIsAltLetter(c)) {   // a keyboard's own Alt+<letter>: a letter of its language
      if (!isPin()) typeAltLetter((uint8_t)c - KEY_ALT_LETTER);
      return NONE;
    }
#endif

    // PIN mode: a dedicated numeric keypad
    if (isPin()) {
      const int rows = gridRows();
      const int cols = gridCols();
      if (c == KEY_CONTEXT_MENU) {
        if (row == rows && col == 0) {          // Backspace
          len = 0; buf[0] = '\0';
          cursor_pos = 0;
          t9_cell = -1;
        }
        return NONE;
      }
      // The blank cells either side of 0 are never a stop: moving up/down
      // onto one lands on 0, moving sideways steps over it.
      auto blank = [&]() { return row < rows && KB_PIN_DIGITS[row][col] == ' '; };
      if (c == KEY_UP)   {                      // Navigation
        row = (row > 0) ? row - 1 : rows;
        if (blank()) col = 1;
        return NONE;
      }
      if (c == KEY_DOWN) {
        row = (row < rows) ? row + 1 : 0;
        if (blank()) col = 1;
        return NONE;
      }
      if (c == KEY_LEFT) {
        int max_col = (row == rows) ? KB_PIN_SPECIAL - 1 : cols - 1;
        do { col = (col > 0) ? col - 1 : max_col; } while (blank());
        return NONE;
      }
      if (c == KEY_RIGHT) {
        int max_col = (row == rows) ? KB_PIN_SPECIAL - 1 : cols - 1;
        do { col = (col < max_col) ? col + 1 : 0; } while (blank());
        return NONE;
      }
      if (c == KEY_ENTER) {
        if (row < rows) {
          char d = KB_PIN_DIGITS[row][col];
          if (d == ' ') return NONE;          // ignore blanks
          if (len < max_len) {                // Digit
            memmove(buf + cursor_pos + 1, buf + cursor_pos, len - cursor_pos);
            buf[cursor_pos] = d;
            len++; cursor_pos++;
            buf[len] = '\0';
          }
          return NONE;
        }
        // special row
        if (col == 0) {
          deleteBeforeCursor();
        } else if (col == 1) {
          pin_mode = false;   // ABC switch: the user's own layout
          row = col = 0;
          page = 0;
          t9_cell = -1;
        } else {
          return DONE;                           // Submit
        }
        return NONE;
      }
      return NONE;
    }

    const int rows = gridRows();
    const int cols = gridCols();

    // Hold-Enter has a distinct meaning on three cells -- Shift -> toggle a
    // persistent caps-lock (a plain tap is one-shot -- see the commit sites
    // below); Backspace -> clear the whole field in one action instead of
    // holding it down; a letter cell with variants ->
    // open the accent popup (see accent_active above) -- and is a silent
    // no-op everywhere else (any other special-row cell, a plain letter with
    // no accents, or any T9/symbols cell), matching the "only
    // Back closes it" rule every other screen's popups/menus follow. Cursor
    // mode itself moved off Hold-Enter entirely -- see the KEY_UP block
    // below, where UP from row 0 now enters it instead.
    if (c == KEY_CONTEXT_MENU) {
      if (row == rows && col == 0) {          // Shift
        caps_lock = !caps_lock;
        caps = caps_lock;
        return NONE;
      }
      if (row == rows && col == 2) {          // Backspace
        len = 0; buf[0] = '\0';
        cursor_pos = 0;
        t9_cell = -1;
        return NONE;
      }
      if (row < rows) {
        const char* letter = cellStr(row, col);
        if (!isT9() && !pageIsSymbols(page) && letter[0] != '.')   // the marks have cells of their own
          if (const char* v = kbd::variantsFor(letter)) openAccents(v);
        return NONE;   // or no variants for this cell, or T9/symbols page
      }
      return NONE;   // any other special-row cell (Space, OK/Done, placeholder)
    }

    if (c == KEY_UP) {
      if (row > 0) {
        row--;
        if (row == rows - 1)  // leaving special row upward
          col = col * cols / KB_SPECIAL;
      } else {
        // row 0: enter cursor mode instead of wrapping to the special row --
        // row/col are deliberately left as-is so the cursor-mode UP/DOWN
        // continuation above can still reach the special row proportionally.
        cursor_mode = true;
        t9_cell = -1;
        return NONE;
      }
      t9_cell = -1;   // navigating away finalizes any pending multi-tap cycle
      return NONE;
    }
    if (c == KEY_DOWN) {
      if (row < rows) {
        row++;
        if (row == rows)  // entering special row
          col = col * KB_SPECIAL / cols;
      } else {
        row = 0;                        // wrap down onto the first char row
        col = col * cols / KB_SPECIAL;
      }
      t9_cell = -1;
      return NONE;
    }
    if (c == KEY_LEFT) {
      int max_col = (row == rows) ? KB_SPECIAL - 1 : cols - 1;
      col = (col > 0) ? col - 1 : max_col;
      t9_cell = -1;
      return NONE;
    }
    if (c == KEY_RIGHT) {
      int max_col = (row == rows) ? KB_SPECIAL - 1 : cols - 1;
      col = (col < max_col) ? col + 1 : 0;
      t9_cell = -1;
      return NONE;
    }
    if (c == KEY_ENTER) {
      // By the time a plain KEY_ENTER reaches here, it's a real grid
      // interaction -- repeat a letter, cycle T9, switch page/script, reach
      // the special row's DONE cell -- same as a physical button. CardKB's
      // own Enter is only ever KEY_ENTER when that's true (see pollCardKB()'s
      // KEY_KB_ENTER cases just above), so there's no ambiguity here.
      if (row < rows && isT9()) {
#if defined(GAT562_T9)
        const bool hw = _hw_key >= 0;
        int cell = hw ? _hw_key : row * cols + col;
        const char* group = hw ? hwT9Group(cell) : t9GroupStr(cell);
        int glen = kbUtf8Len(group);
        int total = hw ? glen : glen + 1;   // the pad's groups carry their digit
#else
        int cell = row * cols + col;
        const char* group = t9GroupStr(cell);
        int glen = kbUtf8Len(group);       // codepoint count, not byte length
        int total = glen + 1;   // + the cell's own digit, at the end of the cycle
#endif
        bool cycling = (t9_cell == cell) && (millis() - t9_last_ms < KB_T9_TIMEOUT_MS);
        if (cycling) {
          t9_cycle = (t9_cycle + 1) % total;
          if (cursor_pos > 0) {
            char one[5];
            if (t9_cycle < glen) kbUtf8CharAt(group, t9_cycle, one);
            else { one[0] = (char)('1' + cell); one[1] = '\0'; }
            char shown[5];
            kbApplyCapsUtf8(one, t9_caps, shown, sizeof(shown));
            // Replace the codepoint just before the cursor (what the previous
            // tap inserted), preserving anything after the cursor too.
            int old_n = kbUtf8LastCharBytes(buf, cursor_pos);
            int new_pos = cursor_pos - old_n;
            int tail_len = len - cursor_pos;
            int n = (int)strlen(shown);
            if (new_pos + n + tail_len <= max_len) {
              memmove(buf + new_pos + n, buf + cursor_pos, tail_len);
              memcpy(buf + new_pos, shown, n);
              len = new_pos + n + tail_len;
              cursor_pos = new_pos + n;
              buf[len] = '\0';
            }
          }
        } else if (len < max_len) {
          char one[5]; kbUtf8CharAt(group, 0, one);
          if (insertGlyph(one, caps)) {
            t9_cell = cell;
            t9_cycle = 0;
            t9_caps = caps;   // remember it for every later cycling tap on this cell
            if (caps && !caps_lock) caps = false;   // one-shot: only this first tap gets capitalised
          }
        }
        t9_last_ms = millis();
      } else if (row < rows) {
        insertGlyph(cellStr(row, col), caps);
        if (caps && !caps_lock) caps = false;   // one-shot: revert after the letter it capitalised
      } else {
        t9_cell = -1;   // any special-row action finalizes a pending multi-tap cycle
        switch (col) {
          // Tap toggles one-shot caps on/off; while caps_lock is held (Hold-Enter
          // on this key, see handleInput's top), a tap cancels the lock instead.
          case 0: if (caps_lock) { caps = false; caps_lock = false; } else { caps = !caps; } break;
          case 1:
            if (len < max_len) {
              memmove(buf + cursor_pos + 1, buf + cursor_pos, len - cursor_pos);
              buf[cursor_pos] = ' ';
              len++; cursor_pos++;
              buf[len] = '\0';
            }
            break;
          case 2: deleteBeforeCursor(); break;
          case 3:
            openPlaceholders();
            break;
          case 4:
            page = (page + 1) % totalPages();   // cycle letters -> [alt alphabet] -> symbols
            break;
          case 5:
            return DONE;
        }
      }
    }
    return NONE;
  }
};
