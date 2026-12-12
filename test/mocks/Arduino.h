#pragma once

#include <cstdint>
#include <cstdlib>
#include <cmath>
#include "Stream.h"

inline uint32_t g_mock_millis = 0;

using std::isnan;

inline uint32_t millis() {
  return g_mock_millis;
}

inline void delay(uint32_t ms) {
  g_mock_millis += ms;
}

// Arduino's random API (helpers/ArduinoHelpers.h StdRNG): deterministic here.
inline void randomSeed(long seed) { srand((unsigned)seed); }
inline long random(long lo, long hi) { return hi > lo ? lo + rand() % (hi - lo) : lo; }
