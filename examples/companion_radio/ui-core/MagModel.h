#pragma once
// The magnetic declination: how far east of true north a compass points, from
// the World Magnetic Model 2025 (NOAA NCEI and the British Geological Survey,
// public domain; made for 2025-2030, a few years more do it no harm). The
// field is a sum of spherical harmonics up to degree 12; the coefficients are
// kept to 1 nT, which moves the answer by hundredths of a degree.
#include <math.h>
#include <stdint.h>

namespace magmodel {

struct Coef { int16_t g, h, gt, ht; };   // nT, and 0.1 nT a year; degree 1 order 0, 1, degree 2 order 0, 1, 2...
static const Coef WMM2025[90] = {
  {-29352,0,120,0}, {-1411,4545,97,-215}, {-2557,0,-116,0}, {2951,-3134,-52,-277}, {1649,-815,-80,-121}, {1361,0,-13,0},
  {-2404,-57,-42,40}, {1244,238,4,-3}, {454,-550,-156,-41}, {895,0,-16,0}, {800,279,-24,-11}, {56,-134,-60,41},
  {-281,212,56,16}, {12,-376,-70,-44}, {-233,0,6,0}, {369,45,14,-5}, {187,220,0,22}, {-139,-123,6,4},
  {-142,43,22,17}, {21,106,9,19}, {64,0,-2,0}, {64,-18,-4,3}, {77,17,9,-16}, {-116,49,12,-4},
  {-41,-60,-9,9}, {15,11,3,7}, {-61,73,9,9}, {80,0,0,0}, {-77,-49,-1,6}, {-9,-14,-1,5},
  {59,-1,5,-8}, {16,23,-1,0}, {2,-7,-8,-10}, {-11,-25,-8,6}, {14,-2,8,-2}, {23,0,-1,0},
  {11,7,2,-2}, {-18,-13,0,5}, {2,11,5,-4}, {-22,-10,-1,4}, {17,13,3,-5}, {15,1,2,-6},
  {-17,-5,0,3}, {1,4,2,2}, {5,0,0,0}, {8,-25,-1,-3}, {3,12,1,3}, {0,8,3,-3},
  {-2,-3,-3,3}, {-13,-5,0,2}, {2,7,3,-1}, {9,-1,-1,-2}, {-9,1,1,4}, {-13,10,-1,1},
  {-1,0,1,0}, {-6,3,0,0}, {0,0,1,0}, {2,2,1,-2}, {-1,5,0,1}, {-1,-9,-3,-1},
  {-1,0,0,1}, {2,-4,-1,0}, {1,-4,-1,-1}, {-3,1,0,2}, {-4,-9,0,0}, {3,0,0,0},
  {-2,0,0,0}, {-2,3,0,1}, {2,-1,0,0}, {-1,0,0,1}, {0,0,-1,0}, {-1,0,0,0},
  {0,-1,0,1}, {1,-2,-1,0}, {-1,-3,-1,0}, {0,-2,-1,0}, {3,-2,-1,0}, {-2,0,0,0},
  {0,-1,0,0}, {0,1,0,0}, {1,1,0,-1}, {-1,-1,0,1}, {1,0,0,0}, {1,1,1,0},
  {0,0,0,0}, {0,1,0,0}, {0,0,0,0}, {0,-1,-1,0}, {-1,0,0,0}, {-1,0,-1,-1},
};
static const int DEGREE = 12;

// Degrees, east positive, at `lat`, `lon` (degrees), `km` above the sea.
static float declination(float lat, float lon, float year, float km = 0) {
  const float D = 0.01745329252f;
  if (lat > 89.9f) lat = 89.9f;       // at a pole every way is south
  if (lat < -89.9f) lat = -89.9f;
  // The Earth is flattened: the latitude and the distance as seen from its middle.
  const float A = 6378.137f, B = 6356.7523f, R = 6371.2f;
  const float sl = sinf(lat * D), cl = cosf(lat * D);
  const float q = sqrtf(A * A * cl * cl + B * B * sl * sl);
  const float px = (A * A / q + km) * cl, pz = (B * B / q + km) * sl, r = sqrtf(px * px + pz * pz);
  const float ct = pz / r, st = px / r;              // cos, sin of the angle from the pole
  const float t = year - 2025;

  // Schmidt's functions of that angle and their slopes, order by order: each
  // from the two of the degrees below it.
  float north = 0, east = 0, up = 0, top = 1;        // `top`: of degree m, order m
  for (int m = 0; m <= DEGREE; m++) {
    float dtop = 0;
    if (m) {
      static float below, dbelow;
      if (m == 1) { below = 1; dbelow = 0; }
      const float k = m == 1 ? 1 : sqrtf(1 - 0.5f / m);
      top = k * st * below;
      dtop = k * (st * dbelow + ct * below);
      below = top; dbelow = dtop;
    }
    const float cm = cosf(m * lon * D), sm = sinf(m * lon * D);
    float p2 = 0, d2 = 0, p1 = top, d1 = dtop;
    for (int n = m; n <= DEGREE; n++) {
      if (n > m) {
        const float a = sqrtf((float)(n * n - m * m)), b = sqrtf((float)((n - 1) * (n - 1) - m * m));
        const float p = ((2 * n - 1) * ct * p1 - b * p2) / a, d = ((2 * n - 1) * (ct * d1 - st * p1) - b * d2) / a;
        p2 = p1; d2 = d1; p1 = p; d1 = d;
      }
      if (!n) continue;
      const Coef& c = WMM2025[n * (n + 1) / 2 - 1 + m];
      const float g = c.g + c.gt * 0.1f * t, h = c.h + c.ht * 0.1f * t;
      const float f = powf(R / r, (float)(n + 2));
      north += f * (g * cm + h * sm) * d1;
      east += f * m * (g * sm - h * cm) * p1 / st;
      up += f * (n + 1) * (g * cm + h * sm) * p1;
    }
  }
  // From the Earth's middle's idea of level to the ground's.
  const float tilt = lat * D - asinf(ct);
  return atan2f(east, north * cosf(tilt) - up * sinf(tilt)) / D;
}

}  // namespace magmodel
