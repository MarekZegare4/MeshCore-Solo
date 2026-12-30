#pragma once
// From raw I/Q (250 000 pairs a second, 16 bit) to sound and pictures: what
// SdrReceiver.cpp runs on the device, with no hardware in it, so the tests
// (test/test_sdr) and the simulator run the same. Single precision throughout:
// the ESP32-S3 has it in hardware.
//
//   Demod      broadcast FM, narrow FM and AM to 16 kHz mono
//   Spectrum   averaged power spectra
//   Rds        a broadcast station's name and text out of its FM signal
#include <math.h>
#include <stdint.h>
#include <string.h>

namespace sdr {

static const int RATE = 250000;        // pairs a second
static const int AUDIO_RATE = 16000;   // what the player takes (helpers/ui/buzzer.cpp)

// Past MODES, without sound: RS41 weather balloons (Rs41.h); AIR aircraft, by the chip's own modems (helpers/air); RAW the samples as they are, for a computer (IqPack.h).
enum Mode : uint8_t { WFM, NFM, AM, MODES, RS41, AIR, RAW };

struct Cplx { float re, im; };

// 1 / x, x > 0: a guess from its bits put right twice (to 1e-5). The ESP32-S3
// divides in software.
static inline float recip(float x) {
  uint32_t i;
  __builtin_memcpy(&i, &x, 4);   // (the ESP32's builds call memcpy())
  i = 0x7EF311C3u - i;
  float r;
  __builtin_memcpy(&r, &i, 4);
  r *= 2 - x * r;
  r *= 2 - x * r;
  return r;
}
// atan2 to 0.005 rad: the ear can't tell it from the exact one, 6 times as fast.
static inline float fastAtan2(float y, float x) {
  const float ax = fabsf(x), ay = fabsf(y), hi = ax > ay ? ax : ay, lo = ax > ay ? ay : ax;
  if (hi < 1e-12f) return 0;
  const float r = lo * recip(hi), s = r * r;
  float a = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * r + r;
  if (ay > ax) a = 1.57079637f - a;
  if (x < 0) a = 3.14159274f - a;
  return y < 0 ? -a : a;
}

// 10 log10 of a power (over 0), right to 0.0003 dB; log10f() divides in software.
static inline float powerDb(float p) {
  uint32_t u;
  __builtin_memcpy(&u, &p, 4);
  int e = (int)(u >> 23) - 127;
  u = (u & 0x7FFFFF) | 0x3F800000;
  float m;
  __builtin_memcpy(&m, &u, 4);
  if (m > 1.41421356f) { m *= 0.5f; e++; }
  const float t = (m - 1) * recip(m + 1), q = t * t;   // log2 m = 2 atanh t / ln 2
  return 3.01029996f * ((float)e + 2.88539008f * t * (1 + q * (1.0f / 3 + q * 0.2f)));
}
static inline float dbPower(float db) { return expf(db * 0.230258509f); }

// Windowed sinc (Blackman), its sum 1. `cut` in cycles a sample.
static inline void lowpass(float* h, int n, float cut) {
  float sum = 0;
  for (int i = 0; i < n; i++) {
    const float t = i - (n - 1) * 0.5f, w = 0.42f - 0.5f * cosf(2 * (float)M_PI * i / (n - 1)) + 0.08f * cosf(4 * (float)M_PI * i / (n - 1));
    h[i] = (fabsf(t) < 1e-6f ? 2 * cut : sinf(2 * (float)M_PI * cut * t) / ((float)M_PI * t)) * w;
    sum += h[i];
  }
  for (int i = 0; i < n; i++) h[i] /= sum;
}

// Four sums side by side: a multiply-add takes the ESP32-S3's FPU four cycles,
// but it starts one every cycle.
template <int N> static inline float dot(const float* h, const float* x) {
  static_assert(N % 4 == 0, "taps by fours");
  float a = 0, b = 0, c = 0, d = 0;
  for (int i = 0; i < N; i += 4, h += 4, x += 4) { a += h[0] * x[0]; b += h[1] * x[1]; c += h[2] * x[2]; d += h[3] * x[3]; }
  return (a + b) + (c + d);
}

// A decimating low-pass. The history lies twice, so a run of N is always whole.
template <class T, int N>
class Fir {
public:
  void design(float cut, int down) { lowpass(_h, N, cut); _down = down; reset(); }
  void reset() { memset(_x, 0, sizeof(_x)); _at = 0; _k = 0; }
  bool push(T v, T& out) {   // true: an output is due
    put(v);
    if (++_k < _down) return false;
    _k = 0;
    out = now();
    return true;
  }
  void put(T v) { _x[_at] = _x[_at + N] = v; if (++_at == N) _at = 0; }
  T now() const { T s; sum(_x + _at, s); return s; }
private:
  void sum(const float* x, float& s) const { s = dot<N>(_h, x); }
  void sum(const Cplx* x, Cplx& s) const {
    float a = 0, b = 0, c = 0, d = 0;
    const float* h = _h;
    for (int i = 0; i < N; i += 2, h += 2, x += 2) { a += h[0] * x[0].re; b += h[0] * x[0].im; c += h[1] * x[1].re; d += h[1] * x[1].im; }
    s = { a + c, b + d };
  }
  float _h[N];
  T _x[2 * N];
  int _at = 0, _k = 0, _down = 1;
};

// Sound at any rate to AUDIO_RATE: the low-pass worked out at the two input
// samples round each output one, and a line between them. `trim` follows the
// player's clock, which isn't the radio's.
class Resampler {
public:
  void begin(float in_rate, float cut_hz) { _step = in_rate / AUDIO_RATE; _f.design(cut_hz / in_rate, 1); _pos = 0; _last = 0; }
  int push(float v, float* out, float trim) {   // up to 2 out
    _f.put(v);
    _pos -= 1;
    if (_pos > 1) return 0;
    const float now = _f.now();
    int n = 0;
    while (_pos <= 0 && n < 2) { out[n++] = _last + (now - _last) * (_pos + 1); _pos += _step * trim; }
    _last = now;
    return n;
  }
private:
  Fir<float, 48> _f;
  float _step = 1, _pos = 0, _last = 0;
};

class Demod {
public:
  void begin(Mode m) {
    _mode = m;
    _prev = { 1, 0 };
    _dc = _deemph = _carrier = 0;
    _open = m == WFM;
    _settle = 600;
    if (m == WFM) {
      lowpass(_taps, WIDE, 15000.0f / RATE);
      memset(_line, 0, sizeof(_line));
      _due = 0;
      _audio.begin(RATE / 5.0f, 7200);
    } else {
      _chan.design((m == NFM ? 7000.0f : 5000.0f) / RATE, 8);
      _audio.begin(RATE / 8.0f, m == NFM ? 3600 : 4200);
    }
  }
  Mode mode() const { return _mode; }
  // Heard only while true (narrow modes: a carrier over the noise).
  void squelch(bool open) { _open = open; }
  float trim = 1;

  static const int BLOCK = 512;   // the most pairs run() takes at once

  // `mpx`, when given, gets broadcast FM's whole demodulated signal for Rds.
  // Returns the samples written, at most n / 15 + 2.
  int run(const int16_t* iq, int n, int16_t* out, float* mpx = nullptr) {
    return _mode == WFM ? wide(iq, n, out, mpx) : narrow(iq, n, out);
  }

private:
  static const int WIDE = 40, DOWN = 5;

  // Every sample counts here: the whole block through one step, then the next.
  int wide(const int16_t* iq, int n, int16_t* out, float* mpx) {
    float* const x = _line + WIDE;                   // behind it the last of the block before
    float pr = _prev.re, pi = _prev.im;
    for (int i = 0; i < n; i++) {
      const float re = iq[2 * i], im = iq[2 * i + 1];
      x[i] = fastAtan2(im * pr - re * pi, re * pr + im * pi);
      pr = re;
      pi = im;
    }
    _prev = { pr, pi };
    if (mpx) memcpy(mpx, x, n * sizeof(float));
    int got = 0;
    for (; _due < n; _due += DOWN) {
      const float v = dot<WIDE>(_taps, x + _due - WIDE + 1);
      _deemph += 0.3297f * (v - _deemph);            // 50 us at 50 kHz
      got = sound(_deemph * 0.45f, out, got);        // 75 kHz of deviation: 1.88 rad a sample
    }
    _due -= n;
    memmove(_line, _line + n, WIDE * sizeof(float));
    return got;
  }
  int narrow(const int16_t* iq, int n, int16_t* out) {
    int got = 0;
    for (int i = 0; i < n; i++) {
      Cplx c;
      if (!_chan.push({ (float)iq[2 * i], (float)iq[2 * i + 1] }, c)) continue;
      float v;
      if (_mode == NFM) v = discriminate(c) * 0.55f;   // 5 kHz of deviation at 31 250: 1 rad
      else {
        const float m = sqrtf(c.re * c.re + c.im * c.im);
        if (_settle) { _settle--; _carrier += (m - _carrier) * 0.02f; } else _carrier += 0.0006f * (m - _carrier);   // quick at first
        v = _carrier > 0 ? (m / _carrier - 1) * 0.7f : 0;
      }
      got = sound(v, out, got);
    }
    return got;
  }
  int sound(float v, int16_t* out, int got) {
    float a[2];
    _dc += 0.0005f * (v - _dc);
    const int k = _audio.push(_open ? v - _dc : 0, a, trim);
    for (int j = 0; j < k; j++) out[got++] = (int16_t)(clip(a[j]) * 32000);
    return got;
  }
  float discriminate(Cplx x) {
    const float re = x.re * _prev.re + x.im * _prev.im, im = x.im * _prev.re - x.re * _prev.im;
    _prev = x;
    return fastAtan2(im, re);
  }
  static float clip(float v) { return v > 1 ? 1 : v < -1 ? -1 : v; }

  Mode _mode = WFM;
  bool _open = true;
  int _settle = 0;
  Cplx _prev = { 1, 0 };
  float _dc = 0, _deemph = 0, _carrier = 0;
  float _taps[WIDE], _line[WIDE + BLOCK];
  int _due = 0;
  Fir<Cplx, 64> _chan;
  Resampler _audio;
};

// ── Spectrum ─────────────────────────────────────────────────────────────────
class Spectrum {
public:
  static const int N = 512;
  Spectrum() {
    for (int i = 0; i < N; i++) _win[i] = 0.5f - 0.5f * cosf(2 * (float)M_PI * i / N);
    for (int i = 0; i < N / 2; i++) _tw[i] = { cosf(2 * (float)M_PI * i / N), -sinf(2 * (float)M_PI * i / N) };
    clear();
  }
  void clear() { memset(_sum, 0, sizeof(_sum)); _n = 0; }
  int count() const { return _n; }
  void add(const int16_t* iq) {   // N pairs
    int j = 0;
    for (int i = 0; i < N; i++) {   // bit-reversed in
      _x[j] = { iq[2 * i] * _win[i], iq[2 * i + 1] * _win[i] };
      int b = N >> 1;
      while (j & b) { j ^= b; b >>= 1; }
      j |= b;
    }
    for (int len = 2; len <= N; len <<= 1) {
      const int h = len / 2, s = N / len;
      for (int i = 0; i < N; i += len)
        for (int k = 0; k < h; k++) {
          const Cplx w = _tw[k * s], a = _x[i + k], b = _x[i + k + h];
          const Cplx t = { b.re * w.re - b.im * w.im, b.re * w.im + b.im * w.re };
          _x[i + k] = { a.re + t.re, a.im + t.im };
          _x[i + k + h] = { a.re - t.re, a.im - t.im };
        }
    }
    for (int i = 0; i < N; i++) _sum[i] += _x[i].re * _x[i].re + _x[i].im * _x[i].im;
    _n++;
  }
  // The mean power, 1 at full scale, lowest frequency first; clears.
  void take(float* p) {
    // Full scale: a tone of 32768, the window's gain a half.
    const float full = 32768.0f * N * 0.5f, k = 1.0f / (full * full * (_n ? _n : 1));
    for (int i = 0; i < N; i++) p[i] = _sum[(i + N / 2) % N] * k + 1e-17f;
    p[N / 2] = (p[N / 2 - 1] + p[N / 2 + 1]) * 0.5f;   // the receiver's own DC
    clear();
  }
private:
  float _win[N], _sum[N];
  Cplx _tw[N / 2], _x[N];
  int _n = 0;
};

// How far a station stands over the noise round it, from a spectrum: the mean
// power within `half` Hz of the middle against the quiet end of the rest.
static inline float snrDb(const float* p, int half_hz) {
  const int N = Spectrum::N, h = half_hz * (long long)N / RATE < 2 ? 2 : (int)(half_hz * (long long)N / RATE);
  float in = 0;
  for (int i = N / 2 - h; i <= N / 2 + h; i++) in += p[i];
  in /= 2 * h + 1;
  float lo = 1e9f;   // the quietest sixteenth outside
  for (int b = 1; b < 15; b++) {
    const int from = b * N / 16;
    if (from + N / 16 > N / 2 - h && from < N / 2 + h) continue;
    float s = 0;
    for (int i = 0; i < N / 16; i++) s += p[from + i];
    s /= N / 16;
    if (s < lo) lo = s;
  }
  return lo < 1e8f ? powerDb(in + 1e-20f) - powerDb(lo + 1e-20f) : 0;
}

// Is there a stereo pilot in a station's demodulated signal: 19 kHz against
// four places round it where nothing is sent. (Goertzel's sums. 65 ms are enough.)
class PilotLook {
public:
  void begin() { memset(_s, 0, sizeof(_s)); for (int k = 0; k < 5; k++) _c[k] = 2 * cosf(2 * (float)M_PI * TONE[k] / RATE); }
  void run(const float* x, int n) {
    for (int k = 0; k < 5; k++) {
      float a = _s[k][0], b = _s[k][1];
      const float c = _c[k];
      for (int i = 0; i < n; i++) { const float v = x[i] + c * a - b; b = a; a = v; }
      _s[k][0] = a; _s[k][1] = b;
    }
  }
  bool there() const {
    float rest = 0;
    for (int k = 1; k < 5; k++) rest += power(k) * 0.25f;
    return power(0) > 20 * rest;   // 13 dB: noise alone gets there once in 1300
  }
private:
  static constexpr float TONE[5] = { 19000, 17300, 18200, 19900, 20800 };
  float power(int k) const { return _s[k][0] * _s[k][0] + _s[k][1] * _s[k][1] - _c[k] * _s[k][0] * _s[k][1]; }
  float _s[5][2], _c[5];
};

// ── RDS ──────────────────────────────────────────────────────────────────────
// EN 50067: 1187.5 bits a second, differential biphase on 57 kHz, the third
// harmonic of the stereo pilot; the bit clock is a sixteenth of the pilot. So a
// loop locked to the pilot gives both carrier and clock, but for where in the
// 16 cycles a bit starts and which way round the carrier is: the first is found
// by the energy, the second doesn't matter to a differential code.
class Rds {
public:
  void reset() { *this = Rds(); }
  bool pilot() const { return _lock > 0.35f; }
  uint16_t pi() const { return _pi; }
  const char* name() const { return _name; }      // 8 characters, "" until whole
  const char* text() const { return _text; }      // the radio text as far as heard
  uint32_t groups() const { return _groups; }

  void run(const float* mpx, int n) {
    for (int i = 0; i < n; i++) step(mpx[i]);
  }

private:
  static const int SLOTS = 16;     // the bit split by pilot cycles

  void step(float x) {
    // The pilot loop: 19 kHz +- a few Hz. The phase is a vector turned a sample
    // at a time (a cosf() each would take a quarter of a core).
    const float c = _p.re, s = _p.im;            // locked: x goes with s
    _pi_i += 0.0006f * (x * s - _pi_i);
    _pi_q += 0.0006f * (x * c - _pi_q);
    // 57 kHz: 3 x the pilot, both phases (which one carries it is the station's choice).
    const float c2 = c * c, s2 = s * s;
    _acc.re += x * c * (4 * c2 - 3);
    _acc.im += x * s * (3 - 4 * s2);
    Cplx q = { c * _turn.re - s * _turn.im, s * _turn.re + c * _turn.im };
    if (++_n == 16) {   // steered, and the vector's length put right
      _n = 0;
      const float mag = fabsf(_pi_i) + fabsf(_pi_q) + 1e-6f, err = _pi_q / mag;
      _freq += 1.9e-8f * err;
      if (_freq > 2e-4f) _freq = 2e-4f; else if (_freq < -2e-4f) _freq = -2e-4f;
      _lock += 0.0003f * ((_pi_i > 0 ? _pi_i / mag : 0) - _lock);
      const float w = W + _freq + 4e-5f * err;
      _turn = { cosf(w), sinf(w) };
      const float g = 1.5f - 0.5f * (q.re * q.re + q.im * q.im);
      q = { q.re * g, q.im * g };
    }
    const bool over = _p.im < 0 && q.im >= 0;
    _p = q;
    if (over) slot();
  }

  // A pilot cycle over: a sixteenth of a bit.
  void slot() {
    _hist[_h] = _acc;
    _acc = { 0, 0 };
    _h = (_h + 1) % SLOTS;
    // A biphase bit: the first half less the second, over the 16 slots ending here.
    Cplx b = { 0, 0 };
    for (int k = 0; k < SLOTS; k++) {
      const Cplx& v = _hist[(_h + k) % SLOTS];
      const float w = k < SLOTS / 2 ? 1.0f : -1.0f;
      b.re += w * v.re;
      b.im += w * v.im;
    }
    _e[_h] += 0.02f * (b.re * b.re + b.im * b.im - _e[_h]);
    if (++_since >= 512) {   // now and then: does a bit start somewhere else?
      _since = 0;
      int best = _start;
      for (int k = 0; k < SLOTS; k++) if (_e[k] > _e[best] * 1.15f) best = k;
      if (best != _start) { _start = best; _synced = false; }
    }
    if (_h != _start) return;
    // Differential: the same way round as the last bit, or turned.
    const bool turned = b.re * _was.re + b.im * _was.im < 0;
    _was = b;
    takeBit(turned);
  }

  // 26 bits a block: 16 of data, 10 to check them, with an offset word by the
  // block's place in its group.
  static uint16_t syndrome(uint32_t v) {
    uint32_t r = v & 0x3FFFFFF;
    for (int i = 25; i >= 10; i--) if (r & (1u << i)) r ^= (uint32_t)0x5B9 << (i - 10);
    return r & 0x3FF;
  }
  static int place(uint16_t syn) {   // A B C D, C' as C
    static const uint16_t OFF[5] = { 0x0FC, 0x198, 0x168, 0x1B4, 0x350 };
    for (int i = 0; i < 5; i++) if (syn == OFF[i]) return i == 4 ? 2 : i;
    return -1;
  }
  void takeBit(bool b) {
    _sr = _sr << 1 | (b ? 1 : 0);
    _bits++;
    if (!_synced) {   // two good blocks the right way apart
      const int p = place(syndrome(_sr));
      if (p < 0) return;
      const uint32_t gap = _bits - _seen_at;
      if (_seen >= 0 && gap % 26 == 0 && gap <= 26 * 8 && (int)((_seen + gap / 26) % 4) == p) { _synced = true; _bad = 0; _next = p; _bits = 26; }
      else { _seen = p; _seen_at = _bits; return; }
    }
    if (_bits < 26) return;
    _bits = 0;
    const bool ok = place(syndrome(_sr)) == _next;
    _ok = _next == 0 ? ok : (uint8_t)(_ok << 1 | (ok ? 1 : 0));
    _blk[_next] = (uint16_t)(_sr >> 10);
    if (ok) { if (_bad) _bad--; } else if (++_bad > 12) { _synced = false; _seen = -1; return; }
    if (_next == 3) group();
    _next = (_next + 1) % 4;
  }

  void group() {
    if (!(_ok & 8) || !(_ok & 4)) return;   // A and B
    _groups++;
    if (_blk[0] == _pi_new) { if (_pi != _pi_new) { _pi = _pi_new; memset(_name, 0, sizeof(_name)); memset(_text, 0, sizeof(_text)); memset(_got, 0, sizeof(_got)); } }
    else _pi_new = _blk[0];
    const int type = _blk[1] >> 12, ver = _blk[1] >> 11 & 1;
    if (type == 0 && (_ok & 1)) {   // the name, two letters at a time
      const int at = (_blk[1] & 3) * 2;
      const char a = ascii(_blk[3] >> 8), b = ascii(_blk[3] & 0xFF);
      // The name is taken once each pair came twice the same: noise passes the check too.
      if (_cand[at] == a && _cand[at + 1] == b) _got[at / 2] = 1; else { _got[at / 2] = 0; _cand[at] = a; _cand[at + 1] = b; }
      if (_got[0] && _got[1] && _got[2] && _got[3]) memcpy(_name, _cand, 8);
    } else if (type == 2 && ver == 0 && (_ok & 3) == 3) {   // radio text, four at a time
      const int ab = _blk[1] >> 4 & 1, at = (_blk[1] & 15) * 4;
      if (ab != _ab) { memset(_text, 0, sizeof(_text)); _ab = ab; }
      const uint8_t c[4] = { (uint8_t)(_blk[2] >> 8), (uint8_t)_blk[2], (uint8_t)(_blk[3] >> 8), (uint8_t)_blk[3] };
      for (int i = 0; i < 4; i++) {
        if (c[i] == '\r') { _text[at + i] = '\0'; break; }
        _text[at + i] = ascii(c[i]);
      }
      for (int i = 0; i < at; i++) if (!_text[i]) _text[i] = ' ';   // not heard yet
    }
  }
  static char ascii(uint8_t c) { return c >= 0x20 && c < 0x7F ? (char)c : ' '; }

  static constexpr float W = 2 * 3.14159265f * 19000.0f / RATE;
  Cplx _p = { 1, 0 }, _turn = { 0.888136f, 0.459580f };   // the pilot; a sample of it
  int _n = 0;
  float _freq = 0, _pi_i = 0, _pi_q = 0, _lock = 0;
  Cplx _acc = { 0, 0 }, _hist[SLOTS] = {}, _was = { 0, 0 };
  float _e[SLOTS] = {};
  int _h = 0, _start = 0, _since = 0;
  uint32_t _sr = 0, _bits = 0, _seen_at = 0, _groups = 0;
  int _seen = -1, _next = 0, _bad = 0;
  bool _synced = false;
  uint8_t _ok = 0, _got[4] = {};
  int _ab = -1;
  uint16_t _blk[4] = {}, _pi = 0, _pi_new = 0;
  char _cand[9] = {}, _name[9] = {}, _text[65] = {};
};

}  // namespace sdr
