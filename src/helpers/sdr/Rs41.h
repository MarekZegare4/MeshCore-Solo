#pragma once
// Vaisala RS41, the weather balloons' radiosonde: from raw I/Q (SdrDsp.h's
// 250 000 pairs a second) to where it is. No hardware in it: the tests
// (test/test_sonde) and the simulator run the same.
//
//   Rs41Rx     finds the frames in the samples
//   Rs41Frame  a frame's 320 (or 518) bytes: corrected, checked, taken apart
//   Rs41Cal    what a sonde says a sixteenth at a time over 51 frames, for the
//              air's temperature
//
// The format, as the public descriptions have it: GFSK at 4800 bits a second,
// the low bit of a byte first, everything XORed with a run of 64 bytes; a frame
// a second: 8 bytes that never change, 48 of Reed-Solomon, a type, then blocks
// of <id> <length> <data> <CRC-16>. Little-endian. The position is the GPS's
// own, x y z from the Earth's middle.
#include "SdrDsp.h"
#include <math.h>
#include <stdint.h>
#include <string.h>

namespace sdr {

// ── Reed-Solomon (255, 231) over GF(256), 0x11D, roots a^0..a^23 ────────────
// Up to 12 wrong bytes of a codeword put right. Byte i goes with x^i.
class Rs255 {
public:
  static const int N = 255, R = 24;
  Rs255() {
    int x = 1;
    for (int i = 0; i < 255; i++) {
      _exp[i] = _exp[i + 255] = (uint8_t)x;
      _log[x] = (uint8_t)i;
      x <<= 1;
      if (x & 0x100) x ^= 0x11D;
    }
    _log[0] = 0;
  }
  uint8_t mul(uint8_t a, uint8_t b) const { return a && b ? _exp[_log[a] + _log[b]] : 0; }
  uint8_t alpha(int i) const { return _exp[i % 255]; }

  int fix(uint8_t* c) const {   // the bytes put right, -1: too many are wrong
    uint8_t s[R];
    bool clean = true;
    for (int j = 0; j < R; j++) {
      uint8_t v = 0;
      for (int i = N - 1; i >= 0; i--) v = mul(v, _exp[j]) ^ c[i];
      s[j] = v;
      if (v) clean = false;
    }
    if (clean) return 0;
    // Berlekamp-Massey: the polynomial whose roots say where.
    uint8_t lam[R + 1] = { 1 }, b[R + 1] = { 1 }, t[R + 1];
    int len = 0, m = 1;
    uint8_t bd = 1;
    for (int n = 0; n < R; n++) {
      uint8_t d = s[n];
      for (int i = 1; i <= len; i++) d ^= mul(lam[i], s[n - i]);
      if (!d) { m++; continue; }
      const uint8_t k = mul(d, _exp[255 - _log[bd]]);
      memcpy(t, lam, sizeof(t));
      for (int i = 0; i + m <= R; i++) lam[i + m] ^= mul(k, b[i]);
      if (2 * len <= n) { len = n + 1 - len; memcpy(b, t, sizeof(b)); bd = d; m = 1; } else m++;
    }
    if (len > R / 2) return -1;
    uint8_t om[R] = {};   // s * lam, its low end
    for (int i = 0; i < R; i++) for (int j = 0; j <= i && j <= len; j++) om[i] ^= mul(lam[j], s[i - j]);
    int found = 0;
    uint8_t at[R / 2], by[R / 2];
    for (int i = 0; i < N; i++) {   // is a^-i a root?
      const int inv = (255 - i) % 255;
      uint8_t v = 0;
      for (int k = len; k >= 0; k--) v = mul(v, _exp[inv]) ^ lam[k];
      if (v) continue;
      if (found == len) return -1;
      uint8_t top = 0, low = 0;     // Forney: x * om(1/x) / lam'(1/x), the first root being a^0
      for (int k = R - 1; k >= 0; k--) top = mul(top, _exp[inv]) ^ om[k];
      for (int k = 1; k <= len; k += 2) low ^= mul(lam[k], _exp[inv * (k - 1) % 255]);
      if (!low) return -1;
      at[found] = (uint8_t)i;
      by[found++] = mul(mul(top, _exp[i]), _exp[255 - _log[low]]);
    }
    if (found != len) return -1;
    for (int i = 0; i < found; i++) c[at[i]] ^= by[i];
    return found;
  }
private:
  uint8_t _exp[510], _log[256];
};

// ── A frame ─────────────────────────────────────────────────────────────────
struct Rs41Fix {
  char serial[9];          // "" till heard
  uint16_t frame;
  float battery;           // V
  bool flying, falling, coded;   // coded: a military one, its position not for us
  bool placed;             // the position is this frame's
  double lat, lon;         // degrees
  float alt;               // m over the ellipsoid
  float east, north, up;   // m/s
  uint8_t sats;
  uint8_t fixed;           // bytes put right
};

class Rs41Frame {
public:
  static const int HEAD = 8, PARITY = 48, SHORT = 320, LONG = 518;

  static const uint8_t* mask() {
    static const uint8_t M[64] = {
      0x96, 0x83, 0x3E, 0x51, 0xB1, 0x49, 0x08, 0x98, 0x32, 0x05, 0x59, 0x0E, 0xF9, 0x44, 0xC6, 0x26,
      0x21, 0x60, 0xC2, 0xEA, 0x79, 0x5D, 0x6D, 0xA1, 0x54, 0x69, 0x47, 0x0C, 0xDC, 0xE8, 0x5C, 0xF1,
      0xF7, 0x76, 0x82, 0x7F, 0x07, 0x99, 0xA2, 0x2C, 0x93, 0x7C, 0x30, 0x63, 0xF5, 0x10, 0x2E, 0x61,
      0xD0, 0xBC, 0xB4, 0xB6, 0x06, 0xAA, 0xF4, 0x23, 0x78, 0x6E, 0x3B, 0xAE, 0xBF, 0x7B, 0x4C, 0xC1 };
    return M;
  }
  static const uint8_t* head() {   // unmasked
    static const uint8_t H[HEAD] = { 0x86, 0x35, 0xF4, 0x40, 0x93, 0xDF, 0x1A, 0x60 };
    return H;
  }
  static uint16_t crc(const uint8_t* p, int n) {
    uint16_t c = 0xFFFF;
    while (n--) { c ^= (uint16_t)(*p++ << 8); for (int i = 0; i < 8; i++) c = c & 0x8000 ? (uint16_t)(c << 1 ^ 0x1021) : (uint16_t)(c << 1); }
    return c;
  }
  // Two codewords, byte by byte in turn, their ends short of 255 taken as 0.
  static int correct(const Rs255& rs, uint8_t* f, int len) {
    int all = 0;
    for (int k = 0; k < 2; k++) {
      uint8_t c[Rs255::N] = {};
      memcpy(c, f + HEAD + k * Rs255::R, Rs255::R);
      for (int i = HEAD + PARITY + k, j = Rs255::R; i < len; i += 2) c[j++] = f[i];
      const int n = rs.fix(c);
      if (n < 0) { all = -1; continue; }
      if (all >= 0) all += n;
      memcpy(f + HEAD + k * Rs255::R, c, Rs255::R);
      for (int i = HEAD + PARITY + k, j = Rs255::R; i < len; i += 2) f[i] = c[j++];
    }
    return all;
  }
  // What the good blocks say. False: none had anything for us.
  static bool parse(const uint8_t* f, int len, Rs41Fix& x, class Rs41Cal* cal = nullptr);

  static int u16(const uint8_t* p) { return p[0] | p[1] << 8; }
  static int s16(const uint8_t* p) { return (int16_t)u16(p); }
  static uint32_t u24(const uint8_t* p) { return p[0] | p[1] << 8 | (uint32_t)p[2] << 16; }
  static int32_t s32(const uint8_t* p) { return (int32_t)(u24(p) | (uint32_t)p[3] << 24); }

  // x y z (cm) and their speeds (cm/s) to latitude, longitude, height; east, north, up.
  static bool place(const int32_t p[3], const int v[3], Rs41Fix& x) {
    const double a = 6378137.0, b = 6356752.31424518, e2 = 1 - b * b / (a * a), ep2 = a * a / (b * b) - 1;
    const double X = p[0] / 100.0, Y = p[1] / 100.0, Z = p[2] / 100.0, r = sqrt(X * X + Y * Y);
    const double far = sqrt(r * r + Z * Z);
    if (far < 6300000 || far > 6460000) return false;   // no fix yet
    const double t = atan2(Z * a, r * b), st = sin(t), ct = cos(t);   // Bowring
    const double lat = atan2(Z + ep2 * b * st * st * st, r - e2 * a * ct * ct * ct), lon = atan2(Y, X);
    const double sl = sin(lat), cl = cos(lat), so = sin(lon), co = cos(lon);
    const double n = a / sqrt(1 - e2 * sl * sl);
    x.lat = lat * 180 / M_PI;
    x.lon = lon * 180 / M_PI;
    x.alt = (float)(cl > 0.1 ? r / cl - n : fabs(Z) / fabs(sl) - n * (1 - e2));
    x.north = (float)((-v[0] * sl * co - v[1] * sl * so + v[2] * cl) / 100);
    x.east = (float)((-v[0] * so + v[1] * co) / 100);
    x.up = (float)((v[0] * cl * co + v[1] * cl * so + v[2] * sl) / 100);
    return true;
  }
};

// The calibration a sonde sends round and round, 16 bytes a frame, 51 frames.
class Rs41Cal {
public:
  void reset() { memset(this, 0, sizeof(*this)); }
  void of(const char* serial) { if (strcmp(serial, _serial)) { reset(); strcpy(_serial, serial); } }
  void take(int i, const uint8_t* p) {
    if (i < 0 || i >= PARTS) return;
    memcpy(_d + i * 16, p, 16);
    _got[i] = 1;
  }
  bool has(int from, int n) const { for (int i = from / 16; i <= (from + n - 1) / 16; i++) if (!_got[i]) return false; return true; }
  uint32_t hz() const {   // what it was set to send on, 0 till known
    if (!has(2, 2)) return 0;
    return 400000000u + (_d[3] * 40000u) + (uint32_t)(_d[2] >> 6) * 10000u;
  }
  const char* model() const { return has(0x218, 10) ? (const char*)_d + 0x218 : ""; }   // 10 characters, padded
  // The air's temperature from the three counts of the platinum wire: it and two known resistors.
  void counts(const uint8_t* m) { _m = Rs41Frame::u24(m); _lo = Rs41Frame::u24(m + 3); _hi = Rs41Frame::u24(m + 6); }
  bool celsius(float& t) const {
    if (!has(0x3D, 0x65 - 0x3D) || _hi <= _lo) return false;
    const float r1 = f32(0x3D), r2 = f32(0x41), per = (r2 - r1) / (float)(_hi - _lo);
    const float r = (r1 + ((float)_m - (float)_lo) * per) * f32(0x59);
    t = (f32(0x4D) + f32(0x51) * r + f32(0x55) * r * r + f32(0x5D)) * (1 + f32(0x61));
    return t > -120 && t < 80;
  }
private:
  static const int PARTS = 51;
  float f32(int at) const { float v; memcpy(&v, _d + at, 4); return v; }
  char _serial[9];
  uint8_t _d[PARTS * 16], _got[PARTS];
  uint32_t _m, _lo, _hi;
};

inline bool Rs41Frame::parse(const uint8_t* f, int len, Rs41Fix& x, Rs41Cal* cal) {
  bool any = false;
  x.placed = false;
  const uint8_t* meas = nullptr;
  for (int at = HEAD + PARITY + 1; at + 4 <= len;) {
    const uint8_t id = f[at], n = f[at + 1], *d = f + at + 2;
    if (at + 4 + n > len) break;
    if (crc(d, n) == u16(d + n)) {
      if (id == 0x79 && n >= 0x28) {
        bool ok = true;
        for (int i = 0; i < 8; i++) if (d[2 + i] < 0x20 || d[2 + i] > 0x7E) ok = false;
        if (ok) {
          x.frame = (uint16_t)u16(d);
          memcpy(x.serial, d + 2, 8);
          x.serial[8] = '\0';
          x.battery = d[10] / 10.0f;
          x.flying = d[13] & 1;
          x.falling = d[13] & 2;
          x.coded = d[15] == 3 || d[15] == 4;
          if (cal) { cal->of(x.serial); cal->take(d[23], d + 24); }
          any = true;
        }
      } else if (id == 0x7B && n >= 0x15) {
        const int32_t p[3] = { s32(d), s32(d + 4), s32(d + 8) };
        const int v[3] = { s16(d + 12), s16(d + 14), s16(d + 16) };
        x.sats = d[18];
        x.placed = place(p, v, x);
        any = true;
      } else if ((id == 0x7A || id == 0x7F) && n >= 9) meas = d;
    } else if (id != 0x79 && id != 0x7A && id != 0x7B && id != 0x7C && id != 0x7D && id != 0x7F && id != 0x80 && id != 0x76 && id != 0x7E) break;   // lost our place
    at += 4 + n;
  }
  if (meas && cal) cal->counts(meas);
  return any;
}

// ── From the samples to frames ──────────────────────────────────────────────
// The channel cut out and moved to the middle, its frequency against time, then
// for every sample how well the last 64 bits look like a frame's start. From a
// good one on, the bits lie where the clock says: half a second is too short
// for the two clocks to part.
class Rs41Rx {
public:
  static constexpr float FS = RATE / 8.0f, BIT = FS / 4800;   // 6.51 samples a bit
  static const int KEEP = 32768;                               // more than the longest frame's
  static const int BLOCK = 512;

  void begin(float* keep) {   // KEEP floats
    _keep = keep;
    memset(_keep, 0, KEEP * sizeof(float));
    _chan.design(9000.0f / RATE, 8);
    _narrow.design(4800.0f / FS, 1);
    memset(_last, 0, sizeof(_last));
    memset(_bits, 0, sizeof(_bits));
    _n = 0;
    _prev = { 1, 0 };
    _nco = { 1, 0 };
    _off = _sum = 0;
    _count = 0;
    _c1 = _c2 = 0;
    _pending = false;
    float mean = 0;
    for (int i = 0; i < 64; i++) {
      const uint8_t b = Rs41Frame::head()[i / 8] ^ Rs41Frame::mask()[i / 8];
      _pat[i] = b >> (i % 8) & 1 ? 1.0f : -1.0f;
      mean += _pat[i] / 64;
    }
    _lean = mean;
    _pat2 = 0;
    for (float& p : _pat) { p -= mean; _pat2 += p * p; }
    for (int i = 0; i < 64; i++) _back[i] = (int)((63 - i) * BIT + 0.5f);
    turn();
  }
  // How far off the middle it sends, Hz.
  float offset() const { return _off; }
  float match() const { return _seen; }   // the last frame's start: 1 is without a flaw

  // Returns the length of a frame that came whole (at most one a block), 0 none.
  int run(const int16_t* iq, int n, uint8_t out[Rs41Frame::LONG]) {
    int got = 0;
    for (int i = 0; i < n; i++) {
      Cplx c;
      if (!_chan.push({ (float)iq[2 * i], (float)iq[2 * i + 1] }, c)) continue;
      _narrow.put({ c.re * _nco.re - c.im * _nco.im, c.re * _nco.im + c.im * _nco.re });
      _nco = { _nco.re * _step.re - _nco.im * _step.im, _nco.re * _step.im + _nco.im * _step.re };
      const Cplx x = _narrow.now();
      const float v = fastAtan2(x.im * _prev.re - x.re * _prev.im, x.re * _prev.re + x.im * _prev.im);
      _prev = x;
      sample(v);
      if (_pending && _n - _start >= _need) { const int k = frame(out); if (k) got = k; }
    }
    return got;
  }

private:
  static const int NEAR = 512;   // a power of 2, over 64 bits

  void turn() { const float w = -2 * (float)M_PI * _off / FS; _step = { cosf(w), sinf(w) }; }

  void sample(float v) {
    _keep[_n % KEEP] = v;
    // The last bit's worth, summed: 6 samples and half of one more.
    _last[_n % 8] = v;
    float b = 0.51f * _last[(_n - 6) % 8];
    for (int i = 0; i < 6; i++) b += _last[(_n - i) % 8];
    _bits[_n % NEAR] = b;
    _n++;
    _sum += v;
    if (++_count == 8192) {   // follow it: a quarter of a second's mean
      const float hz = _sum / _count * FS / (2 * (float)M_PI);
      _off += 0.3f * (hz > 2000 ? 2000 : hz < -2000 ? -2000 : hz);
      if (_off > 8000) _off = 8000; else if (_off < -8000) _off = -8000;
      const float g = 1.5f - 0.5f * (_nco.re * _nco.re + _nco.im * _nco.im);
      _nco = { _nco.re * g, _nco.im * g };
      turn();
      _sum = 0;
      _count = 0;
    }
    if (_n < NEAR) return;
    float dot = 0, s = 0, s2 = 0;
    for (int i = 0; i < 64; i++) {
      const float y = _bits[(_n - 1 - _back[i]) % NEAR];
      dot += _pat[i] * y;
      s += y;
      s2 += y * y;
    }
    const float var = s2 - s * s / 64;
    const float c = var > 1e-9f ? dot / sqrtf(var * _pat2) : 0;
    // The top of a peak: the two either side of it say where between samples.
    const float a = fabsf(_c1);
    if (a > GOOD && a >= fabsf(_c2) && a > fabsf(c) && (!_pending || a > _seen + 0.05f)) {
      const float l = fabsf(_c2), r = fabsf(c), bend = l - 2 * a + r;
      _frac = bend < -1e-6f ? 0.5f * (l - r) / bend : 0;
      _start = _n - 1;                       // the sample after the start's last bit
      _pending = true;
      _need = (uint32_t)((Rs41Frame::SHORT - 8) * 8 * BIT) + 16;
      _seen = a;
      _sign = _c1 > 0 ? 1.0f : -1.0f;
      _mid = _m1;
    }
    _c2 = _c1;
    _c1 = c;
    _m1 = s / 64 - dot / _pat2 * _lean;   // the middle between the two: a start has more of one than of the other
  }

  // A bit's samples summed, from t (samples after _start) on; its ends by halves.
  float bt(float t) const {
    const float e = t + BIT;
    const int i = (int)floorf(t), j = (int)floorf(e);
    float s = keep(i) * (i + 1 - t) + keep(j) * (e - j);
    for (int k = i + 1; k < j; k++) s += keep(k);
    return s;
  }
  float keep(int k) const { return _keep[(_start + k) % KEEP]; }

  int frame(uint8_t* out) {
    const uint8_t* m = Rs41Frame::mask();
    const bool more = _need > (uint32_t)(Rs41Frame::SHORT * 8 * BIT);
    const int len = more ? Rs41Frame::LONG : Rs41Frame::SHORT;
    memcpy(out, Rs41Frame::head(), 8);
    float mid = _mid * _sign;
    for (int i = 8; i < len; i++) {
      uint8_t b = 0;
      for (int k = 0; k < 8; k++) {
        const float v = bt(_frac + ((i - 8) * 8 + k) * BIT) * _sign;
        if (v > mid) b |= 1 << k;
      }
      out[i] = b ^ m[i % 64];
    }
    if (!more && out[56] == 0xF0) {   // a long one, with something hung on: the rest of it first
      _need = (uint32_t)((Rs41Frame::LONG - 8) * 8 * BIT) + 16;
      return 0;
    }
    _pending = false;
    return len;
  }

  static constexpr float GOOD = 0.72f;
  Fir<Cplx, 64> _chan;
  Fir<Cplx, 32> _narrow;
  float* _keep = nullptr;
  float _last[8], _bits[NEAR], _pat[64], _pat2 = 1, _lean = 0;
  int _back[64];
  uint32_t _n = 0, _start = 0, _need = 0;
  Cplx _prev, _nco, _step;
  float _off = 0, _sum = 0;
  int _count = 0;
  float _c1 = 0, _c2 = 0, _m1 = 0, _frac = 0, _seen = 0, _sign = 1, _mid = 0;
  bool _pending = false;
};

}  // namespace sdr
