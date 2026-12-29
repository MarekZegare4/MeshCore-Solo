#pragma once
#include <Arduino.h>

// GAT562 30S T9 V1.3: TCA8418 keypad at 0x34 (Wire), IRQ P0.20, reset P0.19,
// and a separate DEL button on P0.21. Polled; the IRQ line is not needed.
enum : int8_t {
  T9_EV_NONE = -1,
  // 0..8 = keys 1..9, 9 = *, 10 = 0, 11 = #
  T9_EV_DEL = 12,
  T9_EV_DEL_LONG = 13,
};

class T9Keypad {
  bool _ready = false;
  uint32_t _next_try = 0, _del_since = 0;
  bool _del_down = false, _del_long_sent = false;
  bool write(uint8_t reg, uint8_t val);
  int read(uint8_t reg);
  bool setup();
public:
  void begin();
  bool ready() const { return _ready; }
  int8_t poll();
};
