#pragma once
// Weather balloons looked for and followed: which way the receiver
// (SdrReceiver.h) is pointed, and where one comes down. No hardware in it:
// test/test_sonde.
//
//   SondeHunt    400-406 MHz swept, whatever stands out listened to in turn,
//                the first that is a sonde kept while it's heard
//   SondeFall    the wind on its way up, its speed on the way down: the place
#include "SdrReceiver.h"
#include "Rs41.h"

namespace sdr {

class SondeHunt {
public:
  static const uint32_t LO = 400000000, HI = 406000000;
  static const int COLS = Receiver::COLS, TRIES = 8;
  enum Phase : uint8_t { SWEEP, LOOK, LISTEN, FOLLOW };

  void begin(uint32_t now) { _skip_n = 0; sweep(now); }
  // Straight to one: its place known, or picked by hand.
  void go(uint32_t hz, uint32_t now, uint32_t patience_ms) { _hz = hz; _phase = FOLLOW; _heard = now; _patience = patience_ms; _changed = true; }
  // Leave this one be and look for others.
  void next(uint32_t now) { if (_phase == FOLLOW && _skip_n < TRIES) _skip[_skip_n++] = _hz; sweep(now); }

  Phase phase() const { return _phase; }
  uint32_t hz() const { return _phase == SWEEP ? 0 : _hz; }
  int candidates() const { return _n; }
  int trying() const { return _i; }
  int rounds() const { return _rounds; }          // sweeps gone by with nothing
  void picture(float* db) const { for (int i = 0; i < COLS; i++) db[i] = _max[i] - around(i); }   // the sweep's strongest, dB over what is round it

  Config config() const {
    Config c;
    c.mode = RS41;
    if (_phase == SWEEP) { c.hz = (LO + HI) / 2; c.span = HI - LO; } else c.hz = _hz;
    return c;
  }
  bool changed() { const bool c = _changed; _changed = false; return c; }

  // Every so often. `db`: a new picture, or null; `frames`: how many came since the tuning.
  void tick(uint32_t now, const float* db, bool frame) {
    if (frame && _phase == LOOK && _pics) centre();
    if (frame && _phase != SWEEP) { _phase = FOLLOW; _heard = now; _patience = LOST_MS; _rounds = 0; }
    switch (_phase) {
      case SWEEP:
        if (!db) return;
        if (!_pics) _from = now;                  // the receiver takes a while to start
        hold(db);
        if (now - _from < SWEEP_MS || _pics < 6) return;
        pick();
        if (!_n) { _rounds++; _skip_n = 0; sweep(now); return; }
        _i = -1;
        another(now);
        return;
      case LOOK:                                   // just where in its 19 kHz it is
        if (db) hold(db);
        if (now - _from < LOOK_MS || !_pics) return;
        if (!centre()) { another(now); return; }
        _phase = LISTEN;
        _from = now;
        return;
      case LISTEN:
        if (now - _from > LISTEN_MS) another(now);
        return;
      case FOLLOW:
        if (now - _heard > _patience) sweep(now);
        return;
    }
  }

private:
  static const uint32_t SWEEP_MS = 3500, LOOK_MS = 1200, LISTEN_MS = 3200, LOST_MS = 45000;

  void sweep(uint32_t now) { _phase = SWEEP; _n = _i = 0; fresh(now); }
  void fresh(uint32_t now) { _pics = 0; _from = now; _changed = true; }
  void hold(const float* db) {
    for (int i = 0; i < COLS; i++) if (!_pics || db[i] > _max[i]) _max[i] = db[i];
    if (++_pics > 1000) _pics = 1000;
    _floor = middle(_max);
  }
  static float middle(const float* db) {   // the median, to a quarter of a dB
    uint16_t h[640] = {};
    for (int i = 0; i < COLS; i++) { const int b = (int)((db[i] + 150) * 4); h[b < 0 ? 0 : b > 639 ? 639 : b]++; }
    int n = 0, b = 0;
    while (b < 639 && (n += h[b]) < COLS / 2) b++;
    return b / 4.0f - 150;
  }
  float around(int i) const {                // the median of 750 kHz of the sweep
    const int H = 20, lo = i - H < 0 ? 0 : i + H >= COLS ? COLS - 2 * H - 1 : i - H;
    float v[2 * H + 1];
    for (int n = 0; n <= 2 * H; n++) {
      const float x = _max[lo + n];
      int k = n;
      for (; k > 0 && v[k - 1] > x; k--) v[k] = v[k - 1];
      v[k] = x;
    }
    return v[H];
  }
  static uint32_t at(int col) { return LO + (uint32_t)((HI - LO) / COLS * (col + 0.5f)); }
  void pick() {
    float used[COLS];                        // dB over what is round it: the noise isn't the same all along
    picture(used);
    for (_n = 0; _n < TRIES;) {
      int best = 0;
      for (int i = 1; i < COLS; i++) if (used[i] > used[best]) best = i;
      if (used[best] < 5) return;
      const uint32_t f = at(best);
      for (int i = best - 2; i <= best + 2; i++) if (i >= 0 && i < COLS) used[i] = -200;
      bool skip = ownCarrier(f, 12000);
      for (int k = 0; k < _skip_n; k++) if (f + 25000 > _skip[k] && f < _skip[k] + 25000) skip = true;
      if (!skip) _try[_n++] = f;
    }
  }
  void another(uint32_t now) {
    if (++_i >= _n) { _rounds++; _skip_n = 0; sweep(now); return; }
    _hz = _try[_i];
    _phase = LOOK;
    fresh(now);
  }
  // The middle of what stands out within a sweep's column and a half; false:
  // nothing does, or a bare carrier (the device's own are many), or something wide.
  bool centre() {
    const float per = (float)RATE / COLS;
    const int half = (int)(28000 / per);
    double w = 0, s = 0;
    int wide = 0;
    float top = -200;
    for (int i = COLS / 2 - half; i <= COLS / 2 + half; i++) if (_max[i] > top) top = _max[i];
    if (top < _floor + 6) return false;
    for (int i = COLS / 2 - half; i <= COLS / 2 + half; i++) {
      if (_max[i] < top - 8 || _max[i] < _floor + 4) continue;
      const double p = pow(10, _max[i] * 0.1);
      w += p;
      wide++;
      s += p * (i - COLS / 2);
    }
    if (wide < (int)(2500 / per) || wide > (int)(16000 / per)) return false;
    const int32_t off = (int32_t)(s / w * per);
    if (off > 1500 || off < -1500) { _hz += off; _changed = true; }
    return true;
  }

  Phase _phase = SWEEP;
  uint32_t _hz = 0, _from = 0, _heard = 0, _patience = LOST_MS;
  uint32_t _try[TRIES], _skip[TRIES];
  int _n = 0, _i = 0, _skip_n = 0, _pics = 0, _rounds = 0;
  float _max[COLS] = {}, _floor = -100;
  bool _changed = false;
};

// Where it lands: up to where they burst (from their usual 30 km) if it's still
// rising, then down through the winds met on the way up, or the last known.
class SondeFall {
public:
  void reset() { *this = SondeFall(); }
  void add(const Rs41Fix& x) {
    if (!x.placed) return;
    const int l = layer(x.alt);
    if (!_n[l]) { _e[l] = x.east; _no[l] = x.north; } else { _e[l] += 0.2f * (x.east - _e[l]); _no[l] += 0.2f * (x.north - _no[l]); }
    _n[l] = 1;
    if (x.alt > _top) _top = x.alt;
    if (x.up < -1.5f) {
      const float v = -x.up * sqrtf(thin(x.alt));      // as it would be at sea level
      _down = _falls ? _down + 0.05f * (v - _down) : v;
      if (++_falls > 10000) _falls = 10000;
    } else if (x.up > 1) _up = _ups++ ? _up + 0.05f * (x.up - _up) : x.up;
  }
  bool falling() const { return _falls > 3 && _falling; }
  float top() const { return _top; }

  // False: on the ground already, or nothing to go by.
  bool land(const Rs41Fix& x, float ground, double& lat, double& lon, float& seconds) {
    if (!x.placed) return false;
    _falling = x.up < -1.5f;
    float h = x.alt;
    if (h < ground + 50 && fabsf(x.up) < 1) return false;
    double e = 0, n = 0;
    float t = 0;
    if (!_falling && x.up > 1) {
      const float burst = h < BURST - 1000 ? BURST : h + 1000;
      for (; h < burst; h += STEP) drift(h, STEP / (_up > 1 ? _up : 5), e, n, t);
    }
    const float v0 = _falls > 5 && _down > 1 ? _down : 5.5f;
    for (; h > ground; h -= STEP) drift(h, (h - ground < STEP ? h - ground : STEP) / (v0 / sqrtf(thin(h))), e, n, t);
    lat = x.lat + n / 111320.0;
    lon = x.lon + e / (111320.0 * cos(x.lat * M_PI / 180));
    seconds = t;
    return true;
  }
private:
  static const int LAYERS = 90;
  static constexpr float DEEP = 500, STEP = 100, BURST = 30000;
  static int layer(float h) { const int l = (int)(h / DEEP); return l < 0 ? 0 : l >= LAYERS ? LAYERS - 1 : l; }
  static float thin(float h) { return h > 0 ? expf(-h / 7600) : 1; }   // the air's density, sea level 1
  void drift(float h, float s, double& e, double& n, float& t) const {
    const int l = layer(h);
    int k = -1;
    for (int d = 0; d < LAYERS && k < 0; d++) { if (l - d >= 0 && _n[l - d]) k = l - d; else if (l + d < LAYERS && _n[l + d]) k = l + d; }
    if (k >= 0) { e += _e[k] * s; n += _no[k] * s; }
    t += s;
  }
  float _e[LAYERS] = {}, _no[LAYERS] = {};
  uint8_t _n[LAYERS] = {};
  float _top = 0, _up = 0, _down = 0;
  int _ups = 0, _falls = 0;
  bool _falling = false;
};

}  // namespace sdr
