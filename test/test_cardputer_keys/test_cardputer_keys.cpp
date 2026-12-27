// The Cardputer ADV keyboard driver (variants/m5stack_cardputer_adv/
// CardputerKeyboard.cpp) over a scripted TCA8418: which byte each key, alone
// or with Fn / Shift, hands the UI. Those bytes are the CardKB's
// (ui-new/CardKB.h, UITask::handleCardKBByte()), so the two keyboards share
// one key handler.
#include <gtest/gtest.h>
#include <deque>
#include <Arduino.h>
#include <Wire.h>

#define CARDPUTER_ADV
#include "../../variants/m5stack_cardputer_adv/CardputerKeyboard.cpp"

namespace {

std::deque<uint8_t> g_events;   // the TCA8418's key-event FIFO

void setUpWire() {
  Wire.onRead = [](uint8_t reg) -> uint8_t {
    if (reg == TCA8418_REG_KEY_LCK_EC) return (uint8_t)g_events.size();
    if (reg == TCA8418_REG_KEY_EVENT_A) {
      if (g_events.empty()) return 0;
      uint8_t e = g_events.front(); g_events.pop_front(); return e;
    }
    return 0;
  };
}

// The TCA8418's event number of the key in matrix row r, column c.
uint8_t code(int r, int c) { return (uint8_t)(r * 10 + c + 1); }

// Each key by its key_index in the driver's maps (row * 8 + column).
uint8_t codeOf(int key_index) { return code(key_index / 8, key_index % 8); }

const int K_ESC = 0, K_TAB = 1, K_Q = 5, K_A = 10, K_Z = 15, K_SEMI = 46, K_DOT = 47,
          K_COMMA = 43, K_SLASH = 51, K_BKSP = 52, K_ENTER = 54, K_SPACE = 55;
const uint8_t FN = TCA_CODE_FN, SHIFT = TCA_CODE_SHIFT;

// Press and release `key` (holding `mod`, if any); the bytes the driver gives.
std::vector<uint8_t> press(int key, uint8_t mod = 0) {
  if (mod) g_events.push_back(0x80 | mod);
  g_events.push_back(0x80 | codeOf(key));
  g_events.push_back(codeOf(key));
  if (mod) g_events.push_back(mod);
  std::vector<uint8_t> out;
  while (!g_events.empty()) {
    char k = tca8418_keypad_read();
    if (k) out.push_back((uint8_t)k);
  }
  return out;
}

class CardputerKeys : public ::testing::Test {
protected:
  void SetUp() override {
    setUpWire();
    g_events.clear();
    tca8418_keypad_read();   // the first read sets the chip up (and empties its FIFO)
  }
};

TEST_F(CardputerKeys, PlainKeysAreTheirCharacters) {
  EXPECT_EQ(press(K_Q), std::vector<uint8_t>{'q'});
  EXPECT_EQ(press(K_SEMI), std::vector<uint8_t>{';'});
  EXPECT_EQ(press(K_DOT), std::vector<uint8_t>{'.'});
  EXPECT_EQ(press(K_COMMA), std::vector<uint8_t>{','});
  EXPECT_EQ(press(K_SLASH), std::vector<uint8_t>{'/'});
  EXPECT_EQ(press(K_ENTER), std::vector<uint8_t>{KEY_ENTER});
  EXPECT_EQ(press(K_BKSP), std::vector<uint8_t>{0x08});
}

TEST_F(CardputerKeys, EscKeyTypesABacktickAndFnMakesItEsc) {
  EXPECT_EQ(press(K_ESC), std::vector<uint8_t>{'`'});
  EXPECT_EQ(press(K_ESC, FN), std::vector<uint8_t>{KEY_CANCEL});
  EXPECT_EQ(press(K_ESC, SHIFT), std::vector<uint8_t>{'~'});
}

TEST_F(CardputerKeys, TabIsTheCardKBsTab) {
  EXPECT_EQ(press(K_TAB), std::vector<uint8_t>{0x09});
  EXPECT_EQ(press(K_TAB, FN), std::vector<uint8_t>{0x09});
}

TEST_F(CardputerKeys, FnGivesTheArrows) {
  EXPECT_EQ(press(K_SEMI, FN), std::vector<uint8_t>{KEY_UP});
  EXPECT_EQ(press(K_DOT, FN), std::vector<uint8_t>{KEY_DOWN});
  EXPECT_EQ(press(K_COMMA, FN), std::vector<uint8_t>{KEY_LEFT});
  EXPECT_EQ(press(K_SLASH, FN), std::vector<uint8_t>{KEY_RIGHT});
}

TEST_F(CardputerKeys, FnEnterSubmitsAndFnBackspaceLocks) {
  EXPECT_EQ(press(K_ENTER, FN), std::vector<uint8_t>{0xA3});   // CardKB's Fn+Enter
  EXPECT_EQ(press(K_BKSP, FN), std::vector<uint8_t>{0x80});    // CardKB's Fn+Esc: lock
  EXPECT_EQ(press(K_SPACE, FN), std::vector<uint8_t>{0xAF});   // the other script
  EXPECT_EQ(press(K_SPACE), std::vector<uint8_t>{' '});
}

// Fn+<letter> is 0x80 + the letter's index in the CardKB's key map, which
// CARDKB_FN_KEYS (ui-new/KeyboardWidget.h) turns back into the letter.
TEST_F(CardputerKeys, FnLetterIsTheCardKBsAccentKey) {
  EXPECT_EQ(press(K_Q, FN), std::vector<uint8_t>{0x80 + 13});
  EXPECT_EQ(press(K_A, FN), std::vector<uint8_t>{0x80 + 26});
  EXPECT_EQ(press(K_Z, FN), std::vector<uint8_t>{0x80 + 38});
  EXPECT_EQ(fnLetter('p'), 0x80 + 22);
  EXPECT_EQ(fnLetter('l'), 0x80 + 34);
  EXPECT_EQ(fnLetter('m'), 0x80 + 44);
  EXPECT_EQ(fnLetter('1'), 0);
}

TEST_F(CardputerKeys, ShiftGivesCapitals) {
  EXPECT_EQ(press(K_Q, SHIFT), std::vector<uint8_t>{'Q'});
  EXPECT_EQ(press(K_ENTER, SHIFT), std::vector<uint8_t>{KEY_SELECT});
}

// Alt+<letter>: KEY_ALT_LETTER + the key's place in KEY_ALT_LETTERS (+
// KEY_ALT_COUNT with Shift), for every key a language has a letter on;
// which letter is the keyboard's (KeyboardWidget) choice.
TEST_F(CardputerKeys, AltLetterIsTheKeysCode) {
  const uint8_t ALT = TCA_CODE_ALT;
  EXPECT_EQ(press(K_A, ALT), std::vector<uint8_t>{KEY_ALT_LETTER + 0});
  EXPECT_EQ(press(K_Z, ALT), std::vector<uint8_t>{KEY_ALT_LETTER + 15});
  EXPECT_EQ(altLetter('x', false), KEY_ALT_LETTER + 16);
  EXPECT_EQ(altLetter('a', true), KEY_ALT_LETTER + KEY_ALT_COUNT);
  EXPECT_EQ(altLetter('q', false), 0);   // no language has a letter there
  EXPECT_EQ(press(K_Q, ALT), std::vector<uint8_t>{});
  EXPECT_TRUE(keyIsAltLetter((char)(KEY_ALT_LETTER + 2 * KEY_ALT_COUNT - 1)));
  EXPECT_FALSE(keyIsAltLetter((char)(KEY_ALT_LETTER + 2 * KEY_ALT_COUNT)));
  EXPECT_LT(KEY_ALT_LETTER + 2 * KEY_ALT_COUNT, KEY_HOME);
}

}  // namespace

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
