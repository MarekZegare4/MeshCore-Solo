#pragma once
// The sun's day at a place: when it rises and sets, the civil twilight round
// that (light enough to do without a torch), and how high it stands at any
// minute -- worked out on the device from the date and the position, to about
// a minute. Shared by both UIs (UiCore::sunDay()); ui-new draws it in
// SunView.h, ui-lvgl in Clock > Daylight.
//
// Times are minutes of the local day. They may lie outside 0..1440 where the
// time zone set is far from the place's own: clock() brings them back.

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include "CalendarMath.h"

namespace sunmath {

static const float RAD = 0.017453293f;
static const float HORIZON  = -0.833f;   // the upper edge on it, refraction counted in
static const float TWILIGHT = -6.0f;     // civil

// asin, acos and a remainder out of what the rest of the firmware already
// brings in: the library's own took 1.1 KB more on the nRF52. Out of range: the end.
inline float asinRad(float s) { return atan2f(s, s * s < 1 ? sqrtf(1 - s * s) : 0.0f); }
inline float wrap360(float a) { return a - 360.0f * (float)(int)(a / 360.0f); }   // as fmodf(a, 360)

struct Day {
  enum Kind : uint8_t { NORMAL, ALWAYS_UP, ALWAYS_DOWN };
  Kind  kind = ALWAYS_DOWN;
  bool  twilight = false;      // it gets to TWILIGHT and back: dawn and dusk are times
  float noon = 720;            // highest
  float rise = 0, set = 0;     // NORMAL
  float dawn = 0, dusk = 0;    // `twilight`
  float sin_part = 0, cos_part = 0;   // of the elevation: see elevation()
  float top_year = 0;          // the highest it ever gets here, degrees

  // Degrees over the horizon.
  float elevation(float min) const {
    float s = sin_part + cos_part * cosf((min - noon) * 0.25f * RAD);
    return asinRad(s) / RAD;
  }
  // Minutes of sun, of the times as they are shown.
  int length() const { return kind == ALWAYS_UP ? 1440 : kind == ALWAYS_DOWN ? 0 : (int)(lroundf(set) - lroundf(rise)); }
};

// Where the sun is `d` days after 2000-01-01 12:00 UTC: its declination
// (radians) and how far the sundial is ahead of the clock (minutes).
inline void position(float d, float& decl, float& eot) {
  const float g = (357.529f + 0.98560028f * d) * RAD;             // mean anomaly
  const float q = wrap360(280.459f + 0.98564736f * d);      // mean longitude
  const float l = (q + 1.915f * sinf(g) + 0.020f * sinf(2 * g)) * RAD;
  const float e = 23.437f * RAD;
  decl = asinRad(sinf(e) * sinf(l));
  float ra = atan2f(cosf(e) * sinf(l), cosf(l)) / RAD;
  float diff = wrap360(q - ra);
  if (diff > 180) diff -= 360;
  if (diff < -180) diff += 360;
  eot = 4 * diff;
}

// The day whose local noon is `noon_utc` (unix seconds), at lat / lon (1e6
// degrees), on a clock `tz_min` minutes ahead of UTC.
inline Day day(uint32_t noon_utc, int32_t lat_e6, int32_t lon_e6, int tz_min) {
  Day out;
  const float d0 = (float)((int32_t)(noon_utc - 946728000UL)) / 86400.0f;
  const float phi = lat_e6 / 1e6f * RAD, lon = lon_e6 / 1e6f;
  float decl, eot;
  // When it passes `elev`, `side` -1 before noon, 1 after; false if it doesn't.
  // The sun moves on meanwhile: the first answer says for when to look again.
  auto noonAt = [&](float min) {
    position(d0 + (min - 720) / 1440.0f, decl, eot);
    return 720 - 4 * lon - eot + tz_min;
  };
  auto crosses = [&](float elev, int side, float& at) {
    at = out.noon;
    for (int k = 0; k < 3; k++) {
      const float noon = noonAt(at);
      const float c = (sinf(elev * RAD) - sinf(phi) * sinf(decl)) / (cosf(phi) * cosf(decl));
      if (!(c > -1 && c < 1)) return false;
      at = noon + side * (90 - asinRad(c) / RAD) * 4;
    }
    return true;
  };
  out.noon = noonAt(720);
  out.noon = noonAt(out.noon);
  out.sin_part = sinf(phi) * sinf(decl);
  out.cos_part = cosf(phi) * cosf(decl);
  const float a = fabsf(lat_e6 / 1e6f) - 23.437f;
  out.top_year = 90 - (a > 0 ? a : 0);
  if (crosses(HORIZON, -1, out.rise) && crosses(HORIZON, 1, out.set)) out.kind = Day::NORMAL;
  else out.kind = out.elevation(out.noon) > HORIZON ? Day::ALWAYS_UP : Day::ALWAYS_DOWN;
  out.twilight = crosses(TWILIGHT, -1, out.dawn) && crosses(TWILIGHT, 1, out.dusk);
  return out;
}

// A time of Day as the clock shows it: "07:42", "7:42" on a 12-hour one.
inline void clock(char* b, size_t n, float min, bool h12) {
  const int m = (((int)lroundf(min) % 1440) + 1440) % 1440;
  calmath::fmtHM(b, n, m / 60, m % 60, h12);
}

// The day as a curve over 0..1440 minutes, y 0 (top) to 1. The way over the
// horizon gets most of the height, lower in winter than in summer; the night
// is pressed into the rest.
struct Curve {
  const Day& d;
  float horizon, up, down;   // the horizon's y; the elevation at either end
  explicit Curve(const Day& day) : d(day) {
    up = d.elevation(d.noon);
    down = d.elevation(d.noon + 720);
    horizon = d.kind == Day::ALWAYS_UP ? 0.92f : d.kind == Day::ALWAYS_DOWN ? 0.15f : 0.74f;
  }
  float y(float min) const {
    const float e = d.elevation(min) - HORIZON;   // on the line where it rises and sets
    if (d.kind == Day::ALWAYS_UP)   // from its lowest, a little over the line, to the top
      return horizon * (0.75f - (up - down > 0.5f ? 0.75f * (e + HORIZON - down) / (up - down) : 0));
    if (e >= 0) {
      const float top = up - HORIZON;
      return top > 0 ? horizon * (1 - (0.55f + 0.45f * (up > 0 ? up / d.top_year : 0)) * e / top) : horizon;
    }
    const float low = down - HORIZON;
    return low < 0 ? horizon + (1 - horizon) * e / low : horizon;
  }
};

}  // namespace sunmath
