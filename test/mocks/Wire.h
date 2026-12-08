#pragma once
// A TwoWire for host tests: a test sets onRead (what a register read
// returns) and sees each register written through onWrite. One register
// address per transaction, as the I2C keypad drivers use it.
#include <stdint.h>
#include <functional>

class TwoWire {
  uint8_t _reg = 0, _n = 0, _pending = 0;
  bool _have = false;
public:
  std::function<uint8_t(uint8_t reg)> onRead;
  std::function<void(uint8_t reg, uint8_t val)> onWrite;

  void beginTransmission(uint8_t) { _n = 0; }
  size_t write(uint8_t b) {
    if (_n++ == 0) _reg = b;
    else if (onWrite) onWrite(_reg, b);
    return 1;
  }
  uint8_t endTransmission() { return 0; }
  uint8_t requestFrom(uint8_t, uint8_t) {
    _pending = onRead ? onRead(_reg) : 0;
    _have = true;
    return 1;
  }
  int available() { return _have ? 1 : 0; }
  int read() { _have = false; return _pending; }
};

inline TwoWire Wire;
