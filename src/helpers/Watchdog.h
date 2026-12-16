#pragma once

// The nRF52's hardware watchdog (30 s, started at the end of setup(); see
// examples/companion_radio/main.cpp). loop() feeds it each pass; a long job made
// of bounded steps (setup()'s, a contacts save of many files) feeds it between
// them, so only a step that really hangs lets it reset the chip. It outlives a
// soft reset, so setup() runs on its clock too. Ignored while it isn't running,
// and nothing on the other platforms.
#ifdef NRF52_PLATFORM
  #include <nrf.h>
#endif

inline void feedWatchdog() {
#ifdef NRF52_PLATFORM
  NRF_WDT->RR[0] = 0x6E524635UL;
#endif
}
