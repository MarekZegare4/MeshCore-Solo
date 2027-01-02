#pragma once
// Battery level shared by the frontends' status bars (and ui-new's dashboard
// Batt% field), so both report the same number for the same voltage, the
// user's battery curve, and the Settings > Battery display choice
// (NodePrefs::batt_display_mode).

#include <stdint.h>

#ifndef BATT_MIN_MILLIVOLTS
  #define BATT_MIN_MILLIVOLTS 3200
#endif

namespace battery {

enum Mode : uint8_t { ICON, PERCENT, VOLTAGE, MODE_COUNT };   // NodePrefs::batt_display_mode

// The cell voltage at 0, 10, ... 100 % can be set by the user (Settings >
// Battery curve, NodePrefs::batt_curve_mv); all zeros means the built-in
// LiPo curve below. Each frontend points useCurve() at the prefs array once.
static const int CURVE_PTS = 11;
static const int CURVE_MIN_MV = 2500, CURVE_MAX_MV = 4500;

// The user's curve, or nullptr. A function-local static in an inline
// function, so every translation unit shares the one pointer.
inline const uint16_t*& curvePtr() { static const uint16_t* p = nullptr; return p; }
inline void useCurve(const uint16_t* mv) { curvePtr() = mv; }

// Set (not all zeros), in range and rising point to point.
inline bool validCurve(const uint16_t* mv) {
  if (!mv || mv[0] == 0) return false;
  for (int i = 0; i < CURVE_PTS; i++) {
    if (mv[i] < CURVE_MIN_MV || mv[i] > CURVE_MAX_MV) return false;
    if (i > 0 && mv[i] <= mv[i - 1]) return false;
  }
  return true;
}

// Built-in LiPo discharge curve: voltage (mV) -> raw capacity (%).
struct CurvePt { uint16_t mv; uint8_t pct; };
static const CurvePt BUILTIN[] = {
  {3200,  0}, {3300,  3}, {3400,  8}, {3500, 15},
  {3600, 25}, {3650, 33}, {3700, 45}, {3750, 58},
  {3800, 68}, {3900, 77}, {4000, 86}, {4100, 93}, {4170, 100}
};
static const int BUILTIN_LEN = sizeof(BUILTIN) / sizeof(BUILTIN[0]);

// A board can bring its own cell's curve instead (platformio.ini:
// -D BATT_CURVE_DEFAULT=3400,3690,... -- 0, 10, ... 100 %, as the user's).
#ifdef BATT_CURVE_DEFAULT
static const uint16_t BOARD_CURVE[CURVE_PTS] = { BATT_CURVE_DEFAULT };
#endif

// The built-in curve's voltage at point i (i * 10 %): where the editor starts.
inline int builtinMvAt(int i) {
#ifdef BATT_CURVE_DEFAULT
  return BOARD_CURVE[i];
#endif
  const int pct = i * 10;
  if (pct <= BUILTIN[0].pct) return BUILTIN[0].mv;
  for (int k = 1; k < BUILTIN_LEN; k++)
    if (pct <= BUILTIN[k].pct)
      return BUILTIN[k-1].mv + (pct - BUILTIN[k-1].pct) * (BUILTIN[k].mv - BUILTIN[k-1].mv) /
                               (BUILTIN[k].pct - BUILTIN[k-1].pct);
  return BUILTIN[BUILTIN_LEN-1].mv;
}

// Voltage at point i of the curve in use.
inline int curveMvAt(int i) {
  const uint16_t* c = curvePtr();
  return validCurve(c) ? c[i] : builtinMvAt(i);
}

// Voltage (mV) -> raw capacity (%) on the curve in use.
inline int rawPercent(int v) {
  const uint16_t* c = curvePtr();
#ifdef BATT_CURVE_DEFAULT
  if (!validCurve(c)) c = BOARD_CURVE;
#endif
  if (validCurve(c)) {
    if (v <= c[0]) return 0;
    if (v >= c[CURVE_PTS-1]) return 100;
    for (int i = 1; i < CURVE_PTS; i++)
      if (v <= c[i]) return (i - 1) * 10 + (v - c[i-1]) * 10 / (c[i] - c[i-1]);
    return 100;
  }
  if (v <= (int)BUILTIN[0].mv) return BUILTIN[0].pct;
  if (v >= (int)BUILTIN[BUILTIN_LEN-1].mv) return BUILTIN[BUILTIN_LEN-1].pct;
  for (int i = 1; i < BUILTIN_LEN; i++) {
    if (v <= (int)BUILTIN[i].mv) {
      int span_mv  = BUILTIN[i].mv  - BUILTIN[i-1].mv;
      int span_pct = BUILTIN[i].pct - BUILTIN[i-1].pct;
      return BUILTIN[i-1].pct + (v - (int)BUILTIN[i-1].mv) * span_pct / span_mv;
    }
  }
  return 100;
}

// The percentage shown: low_mv (typically NodePrefs.low_batt_mv, the
// user-configurable auto-shutdown threshold in Settings) is rescaled to 0%
// so the bar empties at the cutoff the user actually cares about.
inline int percent(int mv, int low_mv) {
  if (low_mv <= 0) low_mv = BATT_MIN_MILLIVOLTS;
  int raw_pct = rawPercent(mv);
  int low_pct = rawPercent(low_mv);
  int pct = (low_pct >= 100) ? 0 : (raw_pct - low_pct) * 100 / (100 - low_pct);
  if (pct < 0)   pct = 0;
  if (pct > 100) pct = 100;
  return pct;
}

// Value shown in the UI: hides an unsettled 0% (at-or-below-cutoff) reading
// during a cold-boot RC divider ramp so displays render "--" instead of a
// false 0% / 1.07 V, while boards with instant full readings show immediately.
inline uint16_t displayMv(uint16_t mv, bool settled, int low_mv) {
  if (!mv) return 0;
  if (!settled && percent((int)mv, low_mv) == 0) return 0;
  return mv;
}

// The voltage as shown and acted on, a reading every few seconds. The middle
// one of the last three, then smoothed (an ADC jitters under load): one reading
// that went wrong, far off, never gets in -- it would switch a full device off.
class Smooth {
public:
  uint16_t add(uint16_t raw) {
    if (!raw) return _mv;            // not read
    const uint16_t s0 = _last[(_n + 1) % 3], s1 = _last[(_n + 2) % 3];
    _last[_n % 3] = raw;
    if (++_n == 6) _n = 3;
    const uint16_t a = _last[0], b = _last[1], c = _last[2];
    const uint16_t v = _n == 1 ? a : _n == 2 ? (a > b ? a : b) : a > b ? (b > c ? b : a < c ? a : c) : (a > c ? a : b < c ? b : c);
    // Hold off settled() while an RC-filtered voltage divider is still charging
    // up after cold power-on (e.g. tau ~ 6 s: 1.07 -> 3.22 -> 3.81 -> 4.04 V),
    // and track the rising median directly until settled so stale cold-boot
    // samples do not pin the 4/5 EMA below the shutdown threshold.
    const bool was_settled = _settled;
    if (!_settled && _n >= 3 && s1 <= (uint32_t)s0 + RISE_MV && raw <= (uint32_t)s0 + RISE_MV) {
      _settled = true;
    }
    return _mv = !_mv || _n < 3 || (!was_settled && v > _mv) ? v : (uint16_t)((_mv * 4u + v) / 5u);
  }
  bool settled() const { return _settled; }   // enough steady readings to switch off by
private:
  static constexpr uint16_t RISE_MV = 50;
  uint16_t _last[3] = {}, _mv = 0;
  uint8_t _n = 0;                    // readings taken; 3..5 once there were three
  bool _settled = false;
};

// The warnings before the low-battery shutdown: one at each level passed on
// the way down. Told again only after charging, or once the reading is back
// well above it (a load gone, the curve changed), so one that sways doesn't
// repeat it.
class LowWarn {
public:
  static const int LEVELS = 2;
  static int level(int i) { return i == 0 ? 15 : 5; }   // %, from the top
  // True when it's time to say it.
  bool tick(int pct, bool external) {
    if (external) { _told = 0; return false; }
    int passed = 0;
    while (passed < LEVELS && pct <= level(passed)) passed++;
    if (passed > _told) { _told = (uint8_t)passed; return true; }
    while (_told > passed && pct >= level(_told - 1) + 10) _told--;
    return false;
  }
private:
  uint8_t _told = 0;   // levels already said
};

inline Mode mode(uint8_t pref) { return pref < MODE_COUNT ? (Mode)pref : ICON; }

}  // namespace battery
