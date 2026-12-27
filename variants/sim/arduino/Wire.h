#pragma once
// An I2C bus with nothing on it: the sim's CardKB is the "cardkb" command
// (UITask::testCli()).
#include <stddef.h>
#include <stdint.h>

class TwoWire {
public:
  void beginTransmission(uint8_t) {}
  uint8_t endTransmission() { return 2; }   // no answer
  size_t requestFrom(uint8_t, size_t) { return 0; }
  int available() { return 0; }
  int read() { return -1; }
};
static TwoWire Wire;
