#pragma once
#include <epd/GxEPD2_213_B74.h>

// Good Display GDEM0213B74WT: the 2.13" 250x122 panel for -25 to 50 C. The
// controller (SSD1680), the glass and the wiring are the GDEM0213B74's, so is
// the driver: the waveform is the panel's own, picked by the controller's
// thermometer. The maker names a full refresh only (2 s at 25 C), hence
// EINK_FULL_REFRESH_ONLY with it (GxEPDDisplay.h).
class GxEPD2_213_GDEM0213B74WT : public GxEPD2_213_B74 {
public:
  static const uint16_t full_refresh_time = 2000; // ms, the maker's figure at 25 C
  GxEPD2_213_GDEM0213B74WT(int16_t cs, int16_t dc, int16_t rst, int16_t busy) : GxEPD2_213_B74(cs, dc, rst, busy) {
    // us. How long a refresh takes at -25 C isn't published; the stock 10 s
    // would write the next picture into one still being drawn.
    _busy_timeout = 50000000;
  }
};
