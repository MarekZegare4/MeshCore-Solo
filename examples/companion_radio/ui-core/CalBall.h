#pragma once
// The ball a compass is calibrated on (Compass.h, MagCal.h), the same on every
// frontend: where the Earth's field points, seen from the device, is a pen
// that always stands in the middle, facing you; turning the device rolls the
// ball under it, and every reading leaves a dot where it stands
// (ui-new's CompassCalView.h, ui-lvgl's CompassCal.h).

#include "Compass.h"

namespace calball {

using magcal::Vec;
static inline Vec sub(Vec a, Vec b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
static inline float dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline Vec cross(Vec a, Vec b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
static inline float len(Vec a) { return sqrtf(dot(a, a)); }
static inline Vec norm(Vec a) { const float l = len(a); return l > 1e-6f ? Vec{ a.x / l, a.y / l, a.z / l } : Vec{ 1, 0, 0 }; }

// How the ball lies, in the device's frame: w towards you (the field), u to the
// right (east), v up. From the latest readings, the field taken from the
// middle of what's been collected (its hard iron, roughly), as nothing is
// calibrated yet.
struct View {
  Vec centre, u, v, w;
};
static View view(const Compass& c) {
  const magcal::Collector* col = c.collector();
  View s;
  s.centre = col && col->count() ? col->roughCentre() : Vec{ 0, 0, 0 };
  const Vec m = sub(c.raw(), s.centre), a = c.accel();
  s.w = norm(m);
  const Vec east = cross(norm({ -a.x, -a.y, -a.z }), m);
  if (len(east) < 1) {   // uT: the first readings, or the field straight up: any way round will do
    if (len(m) < 1) s.w = { 0, 0, 1 };
    s.u = norm(cross(fabsf(s.w.x) < 0.9f ? Vec{ 1, 0, 0 } : Vec{ 0, 1, 0 }, s.w));
  } else s.u = norm(east);
  s.v = cross(s.w, s.u);
  return s;
}

}  // namespace calball
