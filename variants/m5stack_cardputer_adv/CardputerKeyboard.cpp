#ifdef CARDPUTER_ADV

#include <Arduino.h>
#include <Wire.h>
#include <helpers/ui/UIScreen.h>   // KEY_PREV / KEY_NEXT / KEY_ENTER / KEY_CANCEL

// --- TCA8418 registers ---
#define TCA8418_ADDR            0x34
#define TCA8418_REG_CFG         0x01
#define TCA8418_REG_INT_STAT    0x02
#define TCA8418_REG_KEY_LCK_EC  0x03
#define TCA8418_REG_KEY_EVENT_A 0x04
#define TCA8418_REG_KP_GPIO1    0x1D
#define TCA8418_REG_KP_GPIO2    0x1E
#define TCA8418_REG_KP_GPIO3    0x1F
#define TCA8418_REG_GPI_EM1     0x20
#define TCA8418_REG_GPI_EM2     0x21
#define TCA8418_REG_GPI_EM3     0x22
#define TCA8418_REG_DEBOUNCE    0x29

// --- modifier key event-kódok (nyers TCA8418 "code", key_index előtti érték) ---
#define TCA_CODE_TAB    2   // a key of its own: Tab (key_index 1)
#define TCA_CODE_FN     3
#define TCA_CODE_CTRL   4   // egyelőre nincs funkció
#define TCA_CODE_SHIFT  7
#define TCA_CODE_OPT    8   // egyelőre nincs funkció
#define TCA_CODE_ALT    14  // Alt+<letter>: a letter of the keyboard's language (KEY_ALT_LETTER)

// --- modifier állapot flag-ek ---
static bool mod_fn    = false;
static bool mod_ctrl  = false;
static bool mod_shift = false;
static bool mod_opt   = false;
static bool mod_alt   = false;

static void tca_write(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(TCA8418_ADDR);
  Wire.write(reg);
  Wire.write(val);
  Wire.endTransmission();
}

static uint8_t tca_read(uint8_t reg) {
  Wire.beginTransmission(TCA8418_ADDR);
  Wire.write(reg);
  Wire.endTransmission();
  Wire.requestFrom((uint8_t)TCA8418_ADDR, (uint8_t)1);
  return Wire.available() ? Wire.read() : 0;
}

// Map a TCA8418 key-event number to a UI value: Esc (`), Enter, Backspace,
// Tab (the Hold-Enter menu), printable ASCII, and for Fn: the arrows
// (; . , /), Fn+Enter (0xA3), Fn+Space (0xAF, the other script), Fn+Backspace to lock or unlock (0x80) and
// Fn+<letter> for its accent popup (0x80 + CardKB's key index, see
// fnLetter()); Alt+<letter> gives KEY_ALT_LETTER + the key (see
// altLetter()), which the keyboard turns into a letter of its language. The bytes are the CardKB's where it has the key, but the
// keyboard has handling of its own (UITask::handleCardputerKey()): a text
// field is always typed into directly, never through the on-screen grid, so
// plain Enter sends; outside a text field the plain arrow keys and
// Esc / Backspace are directions and Back, since the arrows are printed on
// them.
// normal
static const unsigned char keymap[7*8] = {
  '`', '\t', 0, 0,
  '1', 'q', 0, 0,
  '2', 'w', 'a', 0,
  '3', 'e', 's', 'z',
  '4', 'r', 'd', 'x',
  '5', 't', 'f', 'c',
  '6', 'y', 'g', 'v',
  '7', 'u', 'h', 'b',
  '8', 'i', 'j', 'n',
  '9', 'o', 'k', 'm',
  '0', 'p', 'l', ',',
  '_', '[', ';', '.',
  '=', ']', '\'', '/',
  '\b', '\\', KEY_ENTER, ' '
};
// Fn pressed (letters: fnLetter())
static const unsigned char keymapFN[7*8] = {
  KEY_CANCEL, '\t', 0, 0,
  '1', 'q', 0, 0,
  '2', 'w', 'a', 0,
  '3', 'e', 's', 'z',
  '4', 'r', 'd', 'x',
  '5', 't', 'f', 'c',
  '6', 'y', 'g', 'v',
  '7', 'u', 'h', 'b',
  '8', 'i', 'j', 'n',
  '9', 'o', 'k', 'm',
  '0', 'p', 'l', KEY_LEFT,
  '_', '[', KEY_UP, KEY_DOWN,
  '=', ']', '\'', KEY_RIGHT,
  0x80, '\\', 0xA3, 0xAF
};
// Shift pressed
static const unsigned char keymapSH[7*8] = {
  '~', '\t', 0, 0,
  '!', 'Q', 0, 0,
  '@', 'W', 'A', 0,
  '#', 'E', 'S', 'Z',
  '$', 'R', 'D', 'X',
  '%', 'T', 'F', 'C',
  '^', 'Y', 'G', 'V',
  '&', 'U', 'H', 'B',
  '*', 'I', 'J', 'N',
  '{', 'O', 'K', 'M',
  '}', 'P', 'L', '<',
  '-', '(', ':', '>',
  '+', ')', '"', '?',
  '\b', '|', KEY_SELECT, ' '
};

// Fn+<letter> as the CardKB sends it: 0x80 + the key's index in its key map
// (the rows q-p, a-l, z-m start at 13, 26 and 38; CARDKB_FN_KEYS in
// ui-new/KeyboardWidget.h turns it back into the letter). 0: not a letter.
static unsigned char fnLetter(unsigned char c) {
  static const char* const ROWS[3] = { "qwertyuiop", "asdfghjkl", "zxcvbnm" };
  static const uint8_t START[3] = { 13, 26, 38 };
  for (int r = 0; r < 3; r++)
    for (int i = 0; ROWS[r][i]; i++)
      if (ROWS[r][i] == c) return (unsigned char)(0x80 + START[r] + i);
  return 0;
}

// Alt+<letter> (Shift for the capital): KEY_ALT_LETTER + its place in
// KEY_ALT_LETTERS (helpers/ui/UIScreen.h). 0: no language has a letter there.
static unsigned char altLetter(unsigned char c, bool shift) {
  const char* hit = c ? strchr(KEY_ALT_LETTERS, c) : nullptr;
  if (!hit) return 0;
  return (unsigned char)(KEY_ALT_LETTER + (hit - KEY_ALT_LETTERS) + (shift ? KEY_ALT_COUNT : 0));
}

static void keypad_init() {
  tca_write(TCA8418_REG_CFG, 0x00);                 // scanner off
  for (int i = 0; i < 16; i++) {
    if ((tca_read(TCA8418_REG_KEY_LCK_EC) & 0x0F) == 0) break;
    tca_read(TCA8418_REG_KEY_EVENT_A);
  }
  tca_write(TCA8418_REG_INT_STAT, 0x1F);            // clear all int flags
  tca_write(TCA8418_REG_GPI_EM1, 0x00);
  tca_write(TCA8418_REG_GPI_EM2, 0x00);
  tca_write(TCA8418_REG_GPI_EM3, 0x00);
  tca_write(TCA8418_REG_KP_GPIO1, 0x7F);            // ROW0-ROW6 in keypad matrix 0b01111111
  tca_write(TCA8418_REG_KP_GPIO2, 0xFF);            // COL0-COL7 in keypad matrix 0b11111111
  tca_write(TCA8418_REG_KP_GPIO3, 0x00);            // COL8, COL9 
  tca_write(TCA8418_REG_DEBOUNCE, 0x03);            //
  tca_write(TCA8418_REG_INT_STAT, 0x1F);
  tca_write(TCA8418_REG_CFG, 0x11);                 // KE_IEN + INT_CFG, scanner on
  delay(5);
  for (int i = 0; i < 16; i++) {
    if ((tca_read(TCA8418_REG_KEY_LCK_EC) & 0x0F) == 0) break;
    tca_read(TCA8418_REG_KEY_EVENT_A);
  }
  tca_write(TCA8418_REG_INT_STAT, 0x1F);
}

char tca8418_keypad_read() {
  static bool inited = false;
  if (!inited) { keypad_init(); inited = true; }

  if ((tca_read(TCA8418_REG_KEY_LCK_EC) & 0x0F) == 0) return 0;  // FIFO empty

  uint8_t ev = tca_read(TCA8418_REG_KEY_EVENT_A);
  tca_write(TCA8418_REG_INT_STAT, 0x1F);            // clear int

  bool    pressed = (ev & 0x80) != 0;
  uint8_t code    = ev & 0x7F;

  // --- modifier kezelés: press ÉS release is számít, sosem küld karaktert ---
  switch (code) {
    case TCA_CODE_FN:    mod_fn    = pressed; return 0;
    case TCA_CODE_CTRL:  mod_ctrl  = pressed; return 0;
    case TCA_CODE_SHIFT: mod_shift = pressed; return 0;
    case TCA_CODE_OPT:   mod_opt   = pressed; return 0;
    case TCA_CODE_ALT:   mod_alt   = pressed; return 0;
    default: break;
  }

  if (!pressed) return 0;   // sima gomb release -> ignore

  uint8_t row = (code - 1) / 10;
  uint8_t col = (code - 1) % 10;
  uint8_t key_index = row * 8 + col;
  if (key_index >= 7*8) return 0;   // védelem, ha valamiért kilógna

  // Fn, then Alt, then Shift; Ctrl / Opt have no map of their own
  if (mod_alt && !mod_fn) return (char)altLetter(keymap[key_index], mod_shift);
  if (mod_fn) {
    unsigned char l = fnLetter(keymap[key_index]);
    return (char)(l ? l : keymapFN[key_index]);
  }
  return (char)(mod_shift ? keymapSH[key_index] : keymap[key_index]);
}

#endif