#pragma once
// The sensors' last day, shared by both UIs: temperature, pressure and
// humidity, a sample every 15 minutes (24 h in 96 of them, in memory only),
// and which way the pressure goes -- the weather's sign a barometer gives.
//
// Values are kept x10 (21.3 C = 213, 1013.2 hPa = 10132, 41 % = 410).
//
// Standalone header (no MeshCore / display dependencies).

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "../i18n/I18n.h"
#include "../TextFit.h"
#include "StatusHistory.h"

namespace uicore {

struct SensorLog {
  static const int N = 96;
  static const unsigned long INTERVAL_MS = 900000UL;
  static const int STEP_MIN = INTERVAL_MS / 60000UL;
  static const unsigned long FIRST_MS = 10000UL;   // after boot: the sensors have a reading by then
  enum Series : uint8_t { TEMP, PRES, HUM, SERIES };

  History<N> h[SERIES];
  uint32_t version = 0;   // counts every sample, for a view to see one

  bool due(unsigned long now) const { return (long)(now - _next) >= 0; }

  // The readings now, NaN for one there is no sensor for. A reading missed
  // once keeps the last value (the samples are in step with the clock); missed
  // twice, the sensor is gone and its line with it.
  void tick(unsigned long now, float temp_c, float hpa, float hum_pct) {
    if (!due(now)) return;
    _next = now + INTERVAL_MS;
    const float x[SERIES] = { temp_c, hpa, hum_pct };
    for (int s = 0; s < SERIES; s++) {
      if (!isnan(x[s])) { h[s].push((int16_t)lroundf(x[s] * 10)); _missed[s] = false; }
      else if (h[s].n && !_missed[s]) { h[s].push(h[s].at(h[s].n - 1)); _missed[s] = true; }
      else h[s].n = h[s].head = 0;
    }
    version++;
  }

  bool has(int s) const { return h[s].n > 0; }
  uint8_t present() const { return (has(TEMP) ? 1 : 0) | (has(PRES) ? 2 : 0) | (has(HUM) ? 4 : 0); }
  uint32_t spanMinutes(int s) const { return h[s].n > 1 ? (uint32_t)(h[s].n - 1) * STEP_MIN : 0; }

  // Series s as shown: the temperature in F with imperial units.
  int shown(int s, int i, bool imperial) const {
    const int v = h[s].at(i);
    return s == TEMP && imperial ? (int)lroundf(v * 1.8f) + 320 : v;
  }
  void copy(int s, bool imperial, History<N>& out) const {
    out.n = out.head = 0;
    for (int i = 0; i < h[s].n; i++) out.push((int16_t)shown(s, i, imperial));
  }
  void range(int s, bool imperial, int& lo, int& hi) const {
    lo = hi = shown(s, 0, imperial);
    for (int i = 1; i < h[s].n; i++) { const int v = shown(s, i, imperial); if (v < lo) lo = v; if (v > hi) hi = v; }
  }
  // Lines flatter than this stay flat: 2 degrees, 4 hPa, 10 %.
  static int minSpan(int s) { return s == TEMP ? 20 : s == PRES ? 40 : 100; }
  // One value's text without its unit: tenths for the temperature only.
  static void valueText(int s, int v, char* out, int n) { snprintf(out, n, "%.*f", s == TEMP ? 1 : 0, v / 10.0f); }
  static const char* unit(int s, bool imperial) { return s == TEMP ? (imperial ? "\xC2\xB0""F" : "\xC2\xB0""C") : s == PRES ? "hPa" : "%"; }

  // The pressure over the last 3 hours, as a barometer's tendency. Carried up
  // or down a hill it changes far quicker than any weather (1 hPa every 8 m):
  // then it says nothing of the weather until 3 hours after.
  // (no RISING / FALLING: Arduino's macros)
  enum Trend : uint8_t { TOO_SOON, MOVED, DOWN_FAST, DOWN, STEADY, UP, UP_FAST };
  static const int BACK = 180 / STEP_MIN;
  Trend trend(int* change_x10 = nullptr) const {
    const History<N>& p = h[PRES];
    if (p.n <= BACK) return TOO_SOON;
    for (int i = p.n - BACK; i < p.n; i++)
      if (abs(p.at(i) - p.at(i - 1)) > 10) return MOVED;
    const int d = p.at(p.n - 1) - p.at(p.n - 1 - BACK);
    if (change_x10) *change_x10 = d;
    return d <= -35 ? DOWN_FAST : d <= -10 ? DOWN : d < 10 ? STEADY : d < 35 ? UP : UP_FAST;
  }
  // "falling"; what it waits for when it can't say.
  static const char* trendName(Trend t) {
    static const char* const NAME[] = { TRN("after 3 h"), TRN("height changed"), TRN("falling fast"), TRN("falling"),
                                        TRN("steady"), TRN("rising"), TRN("rising fast") };
    return i18n::tr(NAME[t]);
  }
  // "falling, -2.4 hPa"
  void trendText(char* out, int n) const {
    int d = 0;
    const Trend t = trend(&d);
    if (t <= MOVED) textfit::copy(out, n, trendName(t));
    else textfit::fmt(out, n, "%s, %+.1f hPa", trendName(t), d / 10.0f);
  }

private:
  unsigned long _next = FIRST_MS;
  bool _missed[SERIES] = {};
};

}  // namespace uicore
