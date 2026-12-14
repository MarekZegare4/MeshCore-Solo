#pragma once

// SH1107 128x128 OLED (Muzi Base superIO): SH110xDisplay (SH110xDisplay.h) on
// Adafruit's SH1107. On turn-on the oscillator goes to its top frequency
// (0xD5 0xF0), and the contrast tops out at 120: the panel flickered at the
// controller's default settings (upstream's SH1107Display did the same).
#include "SH110xDisplay.h"

class SH1107Display : public SH110xDisplay<Adafruit_SH1107, 128> {
protected:
  void panelOn() override {
    uint8_t cmd[] = { 0xD5, 0xF0 };
    display.oled_commandList(cmd, 2);
  }
public:
  SH1107Display() : SH110xDisplay(120) { }
};
