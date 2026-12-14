#pragma once

// SH1106 128x64 OLED: SH110xDisplay (SH110xDisplay.h) on Adafruit's SH1106G.
#include "SH110xDisplay.h"

class SH1106Display : public SH110xDisplay<Adafruit_SH1106G, 64> {
public:
  SH1106Display() : SH110xDisplay(255) { }
};
