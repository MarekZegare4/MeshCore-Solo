#ifdef GAT562_T9
#include "T9Keypad.h"
#include <Wire.h>

static const uint8_t ADDR = 0x34;
static const uint8_t PIN_T9_RESET = 19, PIN_T9_DEL = 21;
static const uint32_t DEL_DEBOUNCE_MS = 30, DEL_LONG_MS = 2000;

bool T9Keypad::write(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(ADDR);
  Wire.write(reg);
  Wire.write(val);
  return Wire.endTransmission() == 0;
}

int T9Keypad::read(uint8_t reg) {
  Wire.beginTransmission(ADDR);
  Wire.write(reg);
  if (Wire.endTransmission() != 0) return -1;
  if (Wire.requestFrom(ADDR, (uint8_t)1) != 1) return -1;
  return Wire.read();
}

bool T9Keypad::setup() {
  digitalWrite(PIN_T9_RESET, LOW);
  delay(5);
  digitalWrite(PIN_T9_RESET, HIGH);
  delay(20);
  return write(0x1D, 0x1F)      // ROW0-4
      && write(0x1E, 0x07)      // COL0-2
      && write(0x1F, 0x00)
      && write(0x02, 0x1F)      // clear interrupt flags
      && write(0x01, 0x11);     // key events + INT re-assert
}

void T9Keypad::begin() {
  pinMode(PIN_T9_RESET, OUTPUT);
  pinMode(PIN_T9_DEL, INPUT_PULLUP);
  _ready = setup();
}

int8_t T9Keypad::poll() {
  const uint32_t now = millis();
  if (!_ready) {
    if ((int32_t)(now - _next_try) < 0) return T9_EV_NONE;
    _next_try = now + 3000;
    _ready = setup();
    return T9_EV_NONE;
  }

  const bool down = digitalRead(PIN_T9_DEL) == LOW;
  if (down && !_del_down) {
    _del_down = true;
    _del_long_sent = false;
    _del_since = now;
  } else if (down && !_del_long_sent && now - _del_since >= DEL_LONG_MS) {
    _del_long_sent = true;
    return T9_EV_DEL_LONG;
  } else if (!down && _del_down) {
    _del_down = false;
    if (!_del_long_sent && now - _del_since >= DEL_DEBOUNCE_MS) return T9_EV_DEL;
  }

  const int count = read(0x03);
  if (count < 0) { _ready = false; return T9_EV_NONE; }
  if ((count & 0x0F) == 0) return T9_EV_NONE;
  const int ev = read(0x04);
  write(0x02, 0x09);
  if (ev <= 0 || !(ev & 0x80)) return T9_EV_NONE;   // act on press only
  const int key = (ev & 0x7F) - 1;
  const int row = key / 10, col = key % 10;
  if (row < 0 || row > 4 || col > 2) return T9_EV_NONE;
  if (row < 3) return row * 3 + col;
  if (row == 4) return 9 + col;                       // * 0 #
  return T9_EV_NONE;                                  // row 3 has no keys
}
#endif
