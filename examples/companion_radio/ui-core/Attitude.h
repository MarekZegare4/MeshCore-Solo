#pragma once
// How the device is held, from its gyro, kept true by the accelerometer (which
// way is up) and the magnetometer (which way is north): the gyro gives every
// turn at once and without a tremble, the other two only pull its slow drift
// back. And, while the magnetometer isn't calibrated yet, where the middle of
// its readings lies (Centre), worked out from the turns as they come.
//
// Vectors are in the device's frame, as Compass.h has it: x to the top of the
// screen, y to its right, z into it; the accelerometer reads up at rest. The
// world's is north, east, down.
//
// Standalone header: no MeshCore or display dependencies.

#include <math.h>
#include "MagCal.h"

namespace magcal {

static inline Vec operator+(Vec a, Vec b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
static inline Vec operator-(Vec a, Vec b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
static inline Vec operator*(Vec a, float k) { return { a.x * k, a.y * k, a.z * k }; }
static inline float dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline Vec cross(Vec a, Vec b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
static inline float len(Vec a) { return sqrtf(dot(a, a)); }

class Attitude {
public:
  // From the accelerometer alone, the top of the screen north until north() says.
  void start(Vec acc) {
    const float l = len(acc);
    if (l < 1) return;
    const Vec up = acc * (1 / l);
    // The shortest turn that takes `up` to the world's up, (0, 0, -1).
    const Vec c = cross(up, { 0, 0, -1 });
    const float w = 1 - up.z;
    if (w < 1e-6f) { _w = 0; _v = { 1, 0, 0 }; }   // face down: over its own x
    else { _w = w; _v = c; }
    norm();
    yawBy(-yaw());
    _on = true;
  }
  void stop() { _on = false; _still_n = 0; }
  bool on() const { return _on; }

  // One reading of the gyro (rad/s, right-handed about the frame's axes), `dt` s.
  void turn(Vec rate, float dt) {
    settle(rate, dt);
    const Vec r = (rate - _bias) * dt;
    const float a = len(r);
    spin(r, a);
  }

  // The accelerometer, `dt` s after the last: tilts the world's up towards it,
  // little while a hand is throwing the device about.
  void level(Vec acc, float dt) {
    const float l = len(acc);
    const float off = fabsf(l - 9.81f) / 2.0f;
    if (l < 1 || off >= 1) return;
    const Vec up = acc * (1 / l), seen = toDevice({ 0, 0, -1 }), e = cross(up, seen);
    const float k = (1 - off) * dt;
    const bool lost = dot(up, seen) < FAR;      // turns missed: caught up with, not blamed on the gyro
    if (!lost) _bias = clampBias(_bias - e * (0.03f * k));
    const Vec r = e * ((lost ? 4 : 0.5f) * k);
    spin(r, len(r));
  }

  // The field (uT, its middle taken off): turns the world till it lies `dir`
  // (radians from north) along the ground, over `tau` s; at once with tau 0.
  void north(Vec field, float dt, float tau, float dir = 0) {
    const Vec m = toWorld(field);
    if (m.x * m.x + m.y * m.y < 9) return;   // under 3 uT along the ground: says nothing
    float e = atan2f(m.y, m.x) - dir;
    while (e > PI_F) e -= 2 * PI_F;
    while (e < -PI_F) e += 2 * PI_F;
    if (cosf(e) < FAR) tau /= 4;
    const float k = tau > 0 ? fminf(1, dt / tau) : 1;
    yawBy(-e * k);
  }

  Vec toWorld(Vec d) const { return rotate(_w, _v, d); }
  Vec toDevice(Vec w) const { return rotate(_w, _v * -1, w); }

  // Where the top of the screen points, radians from the world's north; false
  // when it points (almost) straight up or down.
  bool heading(float& rad) const {
    const Vec f = toWorld({ 1, 0, 0 });
    if (f.x * f.x + f.y * f.y < 0.01f) return false;
    rad = atan2f(f.y, f.x);
    return true;
  }
  Vec bias() const { return _bias; }

private:
  static constexpr float PI_F = 3.14159265f;
  static constexpr float MAX_BIAS = 0.09f;      // 5 deg/s: a gyro's own at rest is under that
  static constexpr float FAR = 0.94f;           // the cosine of 20 deg
  static constexpr float STILL = 0.012f;        // rad/s between a still one's lowest and highest
  static constexpr float STILL_S = 0.5f;
  float _w = 1;
  Vec _v = { 0, 0, 0 };                         // the turn from the device's frame to the world's
  Vec _bias = { 0, 0, 0 };
  Vec _lo, _hi, _sum;
  float _still_s = 0;
  int _still_n = 0;
  bool _on = false;

  float yaw() const { float h; return heading(h) ? h : 0; }
  void yawBy(float by) {                     // the world turned about down
    const float s = sinf(by / 2), c = cosf(by / 2), w = _w;
    const Vec v = _v;
    _w = c * w - s * v.z;
    _v = { c * v.x - s * v.y, c * v.y + s * v.x, c * v.z + s * w };
    norm();
  }
  void spin(Vec r, float a) {                   // the device, by |r| = a radians about its own r
    const float k = a > 1e-4f ? sinf(a / 2) / a : 0.5f, c = cosf(a / 2), w = _w;
    const Vec d = r * k, v = _v;
    _w = w * c - dot(v, d);
    _v = d * w + v * c + cross(v, d);
    norm();
  }
  void norm() {
    const float l = 1 / sqrtf(_w * _w + dot(_v, _v));
    _w *= l;
    _v = _v * l;
  }
  static Vec rotate(float w, Vec q, Vec d) {
    const Vec t = cross(q, d) * 2;
    return d + t * w + cross(q, t);
  }
  static Vec clampBias(Vec b) {
    auto c = [](float x) { return x > MAX_BIAS ? MAX_BIAS : x < -MAX_BIAS ? -MAX_BIAS : x; };
    return { c(b.x), c(b.y), c(b.z) };
  }
  // Lying still, what the gyro reads is its own error.
  void settle(Vec r, float dt) {
    if (!_still_n) { _lo = _hi = r; _sum = { 0, 0, 0 }; _still_s = 0; }
    _lo = { fminf(_lo.x, r.x), fminf(_lo.y, r.y), fminf(_lo.z, r.z) };
    _hi = { fmaxf(_hi.x, r.x), fmaxf(_hi.y, r.y), fmaxf(_hi.z, r.z) };
    _sum = _sum + r;
    _still_n++;
    _still_s += dt;
    const Vec w = _hi - _lo;
    if (w.x > STILL || w.y > STILL || w.z > STILL) { _still_n = 0; return; }
    if (_still_s < STILL_S) return;
    const Vec mean = _sum * (1.0f / _still_n);
    if (len(mean) < MAX_BIAS) _bias = mean;
    _still_n = 0;
  }
};

// The middle of an uncalibrated magnetometer's readings, and the field, from
// how the device was held at each: a reading is  middle + the field turned into
// the device's frame,  linear in both, so a turn of some tens of degrees already
// tells them apart -- where the readings alone need the whole ball. What isn't
// known yet leans on the guess it starts with.
class Centre {
public:
  // The field as guessed, in the world (uT); the middle is then where it puts
  // the first reading's.
  void start(Vec field) {
    _n = 0;
    _f0 = _f = field;
    _b = _m = _rm = { 0, 0, 0 };
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) _s[i][j] = 0;
  }
  void add(const Attitude& a, Vec m) {
    const Vec col[3] = { a.toDevice({ 1, 0, 0 }), a.toDevice({ 0, 1, 0 }), a.toDevice({ 0, 0, 1 }) };
    for (int j = 0; j < 3; j++) { _s[0][j] += col[j].x; _s[1][j] += col[j].y; _s[2][j] += col[j].z; }
    _m = _m + m;
    _rm = _rm + a.toWorld(m);
    _n++;
    solve();
  }
  int count() const { return _n; }
  Vec middle() const { return _b; }
  Vec field() const { return _f; }              // in the world
  // How much the turns have told, 0 (nothing: held one way) to 1 (every way).
  float known() const { return _n ? _known : 0; }

private:
  static constexpr float LEAN = 1;              // the guess weighs as much as this many readings
  int _n = 0;
  float _s[3][3];                               // the sum of the world-to-device turns
  Vec _m, _rm, _f0, _f = { 0, 0, 0 }, _b = { 0, 0, 0 };
  float _known = 0;

  void solve() {
    // (n + LEAN - S'S / n) F = sum(R m) - S' sum(m) / n + LEAN F0
    float a[3][3];
    const float n = (float)_n;
    float spread = 0;
    for (int i = 0; i < 3; i++)
      for (int j = 0; j < 3; j++) {
        float ss = 0;
        for (int k = 0; k < 3; k++) ss += _s[k][i] * _s[k][j];
        a[i][j] = (i == j ? n + LEAN : 0) - ss / n;
        if (i == j) spread += ss / n;
      }
    _known = 1 - spread / (3 * n);
    auto col = [&](int j, Vec v) { return (_s[0][j] * v.x + _s[1][j] * v.y + _s[2][j] * v.z) / n; };
    const Vec r = { _rm.x - col(0, _m) + LEAN * _f0.x, _rm.y - col(1, _m) + LEAN * _f0.y, _rm.z - col(2, _m) + LEAN * _f0.z };
    const Vec c0 = { a[0][0], a[1][0], a[2][0] }, c1 = { a[0][1], a[1][1], a[2][1] }, c2 = { a[0][2], a[1][2], a[2][2] };
    const float det = dot(c0, cross(c1, c2));   // positive: LEAN is on its diagonal
    if (det < 1e-6f) return;
    _f = { dot(r, cross(c1, c2)) / det, dot(c0, cross(r, c2)) / det, dot(c0, cross(c1, r)) / det };
    const Vec sf = { _s[0][0] * _f.x + _s[0][1] * _f.y + _s[0][2] * _f.z,
                     _s[1][0] * _f.x + _s[1][1] * _f.y + _s[1][2] * _f.z,
                     _s[2][0] * _f.x + _s[2][1] * _f.y + _s[2][2] * _f.z };
    _b = (_m - sf) * (1 / n);
  }
};

}  // namespace magcal
