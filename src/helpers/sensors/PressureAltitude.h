#pragma once

#include <math.h>

// The barometric altitude from a pressure already read (the BMP180 datasheet's
// formula, as the Adafruit readAltitude()s): theirs read the pressure a second
// time and work in double, which links the soft double pow (~3.4 KB on the
// nRF52) for a value sent as a float.
static inline __attribute__((unused)) float pressureAltitude(float hpa, float sea_hpa = 1013.25f) {
  return 44330.0f * (1.0f - powf(hpa / sea_hpa, 0.1903f));
}
