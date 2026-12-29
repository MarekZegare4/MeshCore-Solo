#pragma once
// The compass, on a board with a magnetometer and an accelerometer
// (HAS_COMPASS): which way the device faces, tilt compensated, from the
// magnetometer corrected by its calibration (MagCal.h). CourseEngine prefers
// it to the GPS course, so the compass, the nav arrow and the maps follow
// where the device points, standing still too.
//
// The board gives its readings with board_compass_read(), already in the
// device's frame: x towards the top of the screen, y to its right, z into the
// screen (down when it lies face up). The accelerometer reads up at rest.
//
// With a gyro too (HAS_GYRO: board_gyro_on(), board_gyro_read()) how the device
// is held is followed by it, and only kept true by the other two (Attitude.h):
// the heading turns with the hand at once and stands still when it does. It
// runs while the screen is lit (inUse()) and something asks for the heading:
// reading it takes some 3 ms of a frame. Without one the heading is averaged.
//
// Calibration: start() collects the readings (4.8 KB, only meanwhile) while
// the device is turned every way; finish() fits them and, when the fit is good,
// keeps it in the prefs (NodePrefs::compass_cal). The declination
// turns magnetic north into true, as the maps are: from the world's magnetic
// model where the device is (place(), MagModel.h), or as set by hand
// (compass_decl_x10, 0: from the model).

#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "Attitude.h"
#include "MagCal.h"
#include "MagModel.h"

#ifndef HAS_COMPASS
  #define HAS_COMPASS 0
#endif
#ifndef HAS_GYRO
  #define HAS_GYRO 0
#endif

#if HAS_COMPASS
// The board's readings, in the device's frame (see above). False: none now.
bool board_compass_read(magcal::Vec& acc, magcal::Vec& mag);
#endif
#if HAS_GYRO
void board_gyro_on(bool on);
// The turns since the last call, in the same frame (rad/s, right-handed), `dt`
// s each, oldest first; how many, 0 when there are none.
int board_gyro_read(magcal::Vec* rate, int max, float& dt);
#endif

class Compass {
public:
  static const uint32_t PERIOD_MS = 100;
  static const uint32_t CAL_PERIOD_MS = 40;   // while calibrating: the screen's ball follows the hand
  static constexpr float MAX_RMS = 0.08f;   // a fit straying more from the sphere isn't kept

  template <typename P> void begin(P* prefs) {
    _cal_f = prefs->compass_cal;
    _decl_x10 = &prefs->compass_decl_x10;
    load();
  }

  // The screen is lit: the gyro may run, the heading follows the hand. Not
  // lit, nothing is read but for who still asks.
  void inUse(bool yes) { _in_use = yes; }

  // Every pass of the loop; reads the board every PERIOD_MS.
  void loop(uint32_t now) {
#if HAS_COMPASS
    if (_asked && now - _asked_ms > ASKED_MS) _asked = false;
    if (_present && !_in_use && !_asked && !_col && !gyroRuns()) return;   // the screen off: nobody looks
    const uint32_t since = now - _last_ms;
    if (since < (_col ? CAL_PERIOD_MS : _att.on() ? GYRO_PERIOD_MS : PERIOD_MS)) return;
    _last_ms = now;
    magcal::Vec a, m;
    if (!board_compass_read(a, m)) return;
    _present = true;
    _acc = a;
    _raw = m;
    // Steadied, for the ball without a gyro: slowly at rest, quickly in a turn.
    _slow_acc = follow(_slow_acc, a, 2);
    _slow_raw = follow(_slow_raw, m, 8);
    hold(a, m, since * 0.001f);
    if (_col && now - _add_ms >= PERIOD_MS) {
      _add_ms = now;
      if (_col->add(m)) {
        if (_att.on()) {
          _mid.add(_att, m);
          _col->middleAt(_mid.middle());
        }
        const int k = _col->percent();
        if (k > _pct) { _pct = k; _pct_ms = now; }
      }
      if (_auto && autoDone(now)) {
        float rms;
        _auto_result = finish(rms);
        _auto_rms = rms;
        if (_auto_result == SAVED && _saved) _saved();
        if (_col) cancel();   // a poor fit isn't left collecting
      }
    }
    if (!calibrated()) return;
    _mag = _cal.apply(m);
    float r;
    if (_att.on() && !_col) {
      if (_att.heading(r)) { _sx = cosf(r); _sy = sinf(r); }
      _head_ms = now;
      return;
    }
    const float h = magcal::heading(_mag, a, { 1, 0, 0 });
    if (h < 0) return;
    // A circular mean, so 359 and 1 average to 0, not 180; quick enough to
    // follow a turn, slow enough to steady the last degree or two.
    r = h * 0.0174533f;
    if (now - _head_ms > 1000) { _sx = cosf(r); _sy = sinf(r); }
    else { _sx += 0.3f * (cosf(r) - _sx); _sy += 0.3f * (sinf(r) - _sy); }
    _head_ms = now;
#else
    (void)now;
#endif
  }

  // A board with one that has answered.
  bool present() const { return _present; }
  bool calibrated() const { return _cal.field > 0; }

  // Which way the device faces, degrees from true north; false when there's
  // no heading (not calibrated, no reading lately).
  bool heading(int& deg) const {
    _asked_ms = millis();
    _asked = true;
    if (!calibrated() || !_head_ms || millis() - _head_ms > 1000) return false;
    float h = atan2f(_sy, _sx) * 57.2957795f + declination();
    while (h < 0) h += 360;
    while (h >= 360) h -= 360;
    deg = (int)(h + 0.5f) % 360;
    return true;
  }

  // Degrees added to magnetic north, east positive.
  bool declinationSet() const { return _decl_x10 && *_decl_x10; }
  float declination() const { return declinationSet() ? *_decl_x10 / 10.0f : _model_decl; }
  // Where the device is, for the model: worked out again once it has moved some
  // 20 km (a few ms). `unix`: any clock before the model's day is taken as that.
  void place(int32_t lat, int32_t lon, uint32_t unix) {
    if (_placed && labs((long)lat - _place_lat) < 200000 && labs((long)lon - _place_lon) < 200000) return;
    _placed = true;
    _place_lat = lat; _place_lon = lon;
    const float year = 1970 + unix / 31556952.0f;
    _model_decl = magmodel::declination(lat / 1e6f, lon / 1e6f, year < 2025 ? 2025 : year > 2035 ? 2035 : year);
  }

  // The latest readings: raw field, corrected field (uT), acceleration.
  magcal::Vec raw() const { return _raw; }
  magcal::Vec field() const { return _mag; }
  magcal::Vec accel() const { return _acc; }
  // The gyro following how it's held, and its own error as learnt (rad/s).
  bool gyro(magcal::Vec& bias) const { bias = _att.bias(); return _att.on(); }
  // For the calibration's ball (CalBall.h), seen from the device: which way is
  // down, the field, and the middle of the readings as far as it's known.
  magcal::Vec down() const {
    using namespace magcal;
    return _att.on() ? _att.toDevice({ 0, 0, 1 }) : _slow_acc * -1;
  }
  magcal::Vec middle() const { return _col && _col->count() ? _col->centre() : magcal::Vec{ _cal.b[0], _cal.b[1], _cal.b[2] }; }
  magcal::Vec fieldSeen() const {
    using namespace magcal;
    return _col && _att.on() ? _att.toDevice(_mid.field()) : _slow_raw - middle();
  }
  // Whether that middle is worth showing the readings round: a gyro tells it
  // from the first, the readings alone once they lie some way round the ball.
  bool middleKnown() const { return !_col || _att.on() || _col->width() >= 0.6f; }
  const magcal::Cal& cal() const { return _cal; }

  // ── Calibration ─────────────────────────────────────────────────────────
  bool calibrating() const { return _col != nullptr; }
  const magcal::Collector* collector() const { return _col; }
  // `automatic`: it ends by itself (fit, and kept when good) once the sphere
  // is covered, or the coverage has stopped growing for a while past the
  // minimum -- for a device turned off its USB cable, or a screen that just
  // shows how far it's got. `saved` (optional) then stores the prefs.
  bool start(bool automatic = false, void (*saved)() = nullptr) {
    // nothrow: built without exceptions a plain new aborts (a restart) when
    // the 4.8 KB isn't there, instead of the caller's "no memory".
    if (!_col) _col = new (std::nothrow) magcal::Collector();
    if (!_col) return false;
    _col->reset();
    _guessed = false;
    if (_att.on()) guess();   // the ball lies right from its first picture
    _pct = 0;
    _pct_ms = millis();
    _auto = automatic;
    _saved = saved;
    _auto_result = NONE;
    return true;
  }
  void cancel() { delete _col; _col = nullptr; _auto = false; _north = false; }
  // The fit of what was collected; kept (and the collecting ended) when it's
  // good. `rms`: how far it strays from the sphere (0.02: 2 %), -1 when no fit.
  enum Result { NONE, NOT_ENOUGH, NO_FIT, POOR, SAVED };
  // How an automatic one ended (NONE: still going, or none run), and its fit.
  Result autoResult() const { return _auto_result; }
  float autoRms() const { return _auto_rms; }
  Result finish(float& rms) {
    rms = -1;
    if (!_col) return NOT_ENOUGH;
    if (!_col->ready()) return NOT_ENOUGH;
    magcal::Cal c;
    if (!_col->fit(c, &rms)) return NO_FIT;
    if (rms > MAX_RMS) return POOR;
    _cal = c;
    save();
    _head_ms = 0;
    cancel();
    return SAVED;
  }
  void forget() { _cal = magcal::Cal(); _cal.field = 0; save(); _head_ms = 0; }

private:
  float* _cal_f = nullptr;
  int16_t* _decl_x10 = nullptr;
  float _model_decl = 0;
  bool _placed = false;
  int32_t _place_lat = 0, _place_lon = 0;
  magcal::Cal _cal;
  magcal::Collector* _col = nullptr;
  magcal::Vec _raw = { 0, 0, 0 }, _mag = { 0, 0, 0 }, _acc = { 0, 0, 0 };
  uint32_t _last_ms = 0, _head_ms = 0, _add_ms = 0;
  float _sx = 1, _sy = 0;
  bool _present = false;
  bool _auto = false;
  void (*_saved)() = nullptr;
  int _pct = 0;             // how far it has got
  uint32_t _pct_ms = 0;
  Result _auto_result = NONE;
  float _auto_rms = -1;

  // The gyro's part (Attitude.h); without one _att stays off.
  static const uint32_t GYRO_PERIOD_MS = 50;
  magcal::Attitude _att;
  magcal::Centre _mid;
  magcal::Vec _slow_acc = { 0, 0, 0 }, _slow_raw = { 0, 0, 0 };
  bool _in_use = true;
  static const uint32_t ASKED_MS = 3000;   // the gyro runs on this long after the last ask
  mutable uint32_t _asked_ms = 0;
  mutable bool _asked = false;
#if HAS_GYRO
  bool _gyro = false;       // running
  bool gyroRuns() const { return _gyro; }
#else
  bool gyroRuns() const { return false; }
#endif
  bool _north = false;      // the attitude knows north (it's calibrated, and has been turned to it)
  bool _guessed = false;    // the field guessed, for this calibration

  static magcal::Vec follow(magcal::Vec s, magcal::Vec v, float quick) {
    using namespace magcal;
    const float d = len(v - s) / quick;
    return s + (v - s) * (d >= 1 ? 0.9f : 0.12f + 0.78f * d);
  }

  // The field to start a calibration's ball with: the old calibration's, or one
  // as in the middle latitudes.
  void guess() {
    using namespace magcal;
    const Vec f = calibrated() ? _att.toWorld(_cal.apply(_raw)) : Vec{ 0, 0, 0 };
    _mid.start(len(f) > 20 && len(f) < 80 ? f : Vec{ 25, 0, 43 });
    _guessed = true;
  }

  // How the device is held, after another reading.
  void hold(magcal::Vec a, magcal::Vec m, float dt) {
#if HAS_GYRO
    using namespace magcal;
    const bool want = (_in_use && _asked) || _col;
    if (want != _gyro) {
      board_gyro_on(want);
      _gyro = want;
      _att.stop();
      _north = false;
      return;
    }
    if (!want) return;
    Vec w[16];
    float each = 0;
    int got = 0, k;
    while (got < 512 && (k = board_gyro_read(w, 16, each)) > 0) {
      if (_att.on()) for (int i = 0; i < k; i++) _att.turn(w[i], each);
      got += k;
    }
    if (!got) {                       // silent: the other two carry on alone
      if (dt > 0.2f) _att.stop();
      return;
    }
    if (!_att.on() || dt > 2) {       // first, or after a long stop: from how it lies now
      _att.start(a);
      _north = false;
    } else _att.level(a, dt);

    if (_col) {
      if (!_guessed) guess();
      else if (_mid.known() > 0.5f) {   // turned enough: the gyro's drift about the vertical held too
        const Vec f = _mid.field();
        _att.north(m - _mid.middle(), dt, 4, atan2f(f.y, f.x));
      }
    } else if (calibrated()) {
      _att.north(_cal.apply(m), dt, _north ? 1.0f : 0);
      _north = true;
    }
#else
    (void)a; (void)m; (void)dt;
#endif
  }

  static const uint32_t STALL_MS = 15000;   // no further this long past the minimum: done
  bool autoDone(uint32_t now) const {
    if (!_col->ready()) return false;
    return _pct >= 96 || _col->count() >= magcal::Collector::N ||
           now - _pct_ms >= STALL_MS;
  }

  void load() {
    if (!_cal_f) return;
    memcpy(&_cal.A[0][0], _cal_f, 9 * sizeof(float));
    memcpy(_cal.b, _cal_f + 9, 3 * sizeof(float));
    _cal.field = _cal_f[12];
    if (!(_cal.field > 0 && _cal.field < 1000)) _cal = magcal::Cal(), _cal.field = 0;   // unset or not a number
  }
  void save() {
    if (!_cal_f) return;
    memcpy(_cal_f, &_cal.A[0][0], 9 * sizeof(float));
    memcpy(_cal_f + 9, _cal.b, 3 * sizeof(float));
    _cal_f[12] = _cal.field;
  }
};
