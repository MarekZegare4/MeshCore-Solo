#pragma once
// The ball a compass is calibrated on (Compass.h, MagCal.h), the same on every
// frontend: where the Earth's field points, seen from the device, is a pen
// that always stands in the middle, facing you; turning the device rolls the
// ball under it, and every reading leaves a dot where it stands
// (ui-new's CompassCalView.h, ui-lvgl's CompassCal.h).

#include "Compass.h"

namespace calball {

using namespace magcal;
static inline Vec norm(Vec a) { const float l = len(a); return l > 1e-6f ? Vec{ a.x / l, a.y / l, a.z / l } : Vec{ 1, 0, 0 }; }

// How the ball lies, in the device's frame: w towards you (the field), u to the
// right (east), v up; `centre`: where the readings are seen from.
struct View {
  Vec centre, u, v, w;
};
static View view(const Compass& c) {
  View s;
  s.centre = c.middle();
  const Vec m = c.fieldSeen(), east = cross(norm(c.down()), m);
  s.w = norm(m);
  if (len(east) < 1) {   // uT: no readings yet, or the field straight down: any way round will do
    if (len(m) < 1) s.w = { 0, 0, 1 };
    s.u = norm(cross(fabsf(s.w.x) < 0.9f ? Vec{ 1, 0, 0 } : Vec{ 0, 1, 0 }, s.w));
  } else s.u = norm(east);
  s.v = cross(s.w, s.u);
  return s;
}

}  // namespace calball
