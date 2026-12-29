#pragma once
// How high above the sea, from a barometer (HAS_BAROMETER) put right by the
// GPS. A barometer feels every metre up and down but not where zero is: the
// weather moves that by tens of metres. The GPS knows the height on average and
// wanders by ten or twenty metres while standing still. So the barometer's
// height for the standard pressure is followed as it is, and its distance from
// the GPS's is averaged over the last quarter of an hour, which the weather
// takes far longer to change.
#include <stdint.h>
#include <math.h>
#include <helpers/sensors/PressureAltitude.h>

#ifndef HAS_BAROMETER
  #define HAS_BAROMETER 0
#endif
#if HAS_BAROMETER
// The air's pressure now, hPa. False: none.
bool board_pressure(float& hpa);
#endif

class BaroAltitude {
public:
  static const uint32_t SETTLED = 30;     // seconds with a fix before it is trusted
  static const uint32_t SPAN = 900;       // averaged over
  static const uint32_t STALE_S = 600;    // this long without a fix: put right anew, faster
  static constexpr float WILD_M = 50;     // a GPS height this far off is a bad fix...
  static const uint32_t WILD_S = 60;      // ...unless it stays there

  // Once a second while there's a fix: the GPS's height and the pressure.
  void fix(float gps_m, float hpa, uint32_t now_ms) {
    const float d = gps_m - pressureAltitude(hpa);
    if (_n > SETTLED && (uint32_t)(now_ms - _at) > STALE_S * 1000UL) _n = SETTLED;
    _at = now_ms;
    if (settled() && fabsf(d - _off) > WILD_M) {
      if (++_wild < WILD_S) return;
      _n = 0;   // the GPS means it: the weather turned while it was off, or a pressurised cabin
    }
    _wild = 0;
    if (_n < SPAN) _n++;
    _off = _n == 1 ? d : _off + (d - _off) / _n;
  }

  bool settled() const { return _n >= SETTLED; }
  // What to add to the height for the standard pressure; 0 until settled.
  float offset() const { return settled() ? _off : 0; }
  bool altitude(float hpa, float& m) const {
    if (!settled()) return false;
    m = pressureAltitude(hpa) + _off;
    return true;
  }

private:
  float    _off = 0;
  uint32_t _n = 0, _wild = 0, _at = 0;
};
