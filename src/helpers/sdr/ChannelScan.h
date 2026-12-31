#pragma once
// A band gone round for somebody talking: which way the receiver
// (SdrReceiver.h) is pointed. No hardware in it: test/test_scan.
//
//   SWEEP   the whole band at once, till something stands out of it
//   LOOK    just where it is, on the band's channels
//   HEAR    listened to while it lasts and a little after, then on
//
// Or parked on one channel, by hand: it stays there, heard while the squelch is
// open.
//
// A carrier with nothing on it (the device has its own) is passed over for a
// while; the device's own clocks and what never() was said of for good.
#include <string.h>
#include <algorithm>
#include "SdrReceiver.h"

namespace sdr {

class ChannelScan {
public:
  static const int COLS = Receiver::COLS, SKIPS = 24;
  enum Phase : uint8_t { SWEEP, LOOK, HEAR };
  struct Band {
    uint32_t lo, hi;         // swept
    uint32_t first;          // a channel's middle...
    float step;              // ... and from one to the next; 0: anywhere
    Mode mode;
  };
  struct Skip { uint32_t hz, until; bool forever; };

  void begin(const Band& b, uint32_t now) {
    _b = b;
    _hold = _parked = false;
    int n = 0;
    for (int i = 0; i < _skip_n; i++) if (_skip[i].forever) _skip[n++] = _skip[i];
    _skip_n = n;
    sweep(now);
  }
  // What a signal has to be over the noise, dB.
  void threshold(uint8_t db) { _over = db; if (_phase == HEAR) _changed = true; }

  // Tuned by hand: no going round until begin().
  void park(const Band& b, uint32_t hz, uint32_t now) {
    _b = b;
    _hz = hz;
    _phase = HEAR;
    _hold = _parked = true;
    _opened = _spoke = false;
    _last = now;
    fresh(now);
  }
  bool parked() const { return _parked; }
  // Channel k's middle. A step is whole Hz or thirds of it (8.33 kHz), which a
  // float has not quite: a thousand of them were a Hz short.
  static uint32_t channelAt(const Band& b, int k) { return (uint32_t)(b.first + ((int64_t)k * lround(b.step * 3) + 1) / 3); }
  // The band's channel `by` away from hz, round the band's ends.
  static uint32_t channel(const Band& b, uint32_t hz, int by) {
    const int n = (int)(((float)(b.hi - b.first)) / b.step + 0.01f) + 1;
    const int k = (int)lround(((double)hz - b.first) / b.step) + by;
    return channelAt(b, ((k % n) + n) % n);
  }

  // The channel nearest to `by` Hz away, another one at least, the band's ends at most.
  static uint32_t away(const Band& b, uint32_t hz, int32_t by) {
    const int n = (int)(((float)(b.hi - b.first)) / b.step + 0.01f) + 1;
    const int was = (int)lround(((double)hz - b.first) / b.step);
    int k = (int)lround(((double)hz + by - b.first) / b.step);
    if (k == was) k += by > 0 ? 1 : -1;
    k = k < 0 ? 0 : k >= n ? n - 1 : k;
    return channelAt(b, k);
  }

  Phase phase() const { return _phase; }
  uint32_t hz() const { return _phase == SWEEP ? 0 : _hz; }
  bool heard() const { return _phase == HEAR && _opened; }
  bool holding() const { return _hold; }
  void hold(bool on, uint32_t now) { _hold = on && _phase == HEAR; _last = now; }
  const Band& band() const { return _b; }

  // On from here: it isn't come back to while it goes on.
  void next(uint32_t now) { if (_phase != SWEEP) pass(_hz, now + 15000, false); sweep(now); }
  // Never here again.
  bool never(uint32_t hz) { return pass(hz, 0, true); }
  void forget() { _skip_n = 0; }
  int skipped() const { int n = 0; for (int i = 0; i < _skip_n; i++) n += _skip[i].forever; return n; }
  uint32_t skippedAt(int k) const { for (int i = 0; i < _skip_n; i++) if (_skip[i].forever && k-- == 0) return _skip[i].hz; return 0; }

  Config config() const {
    Config c;
    c.mode = _b.mode;
    if (_phase == SWEEP) { c.hz = _b.lo + (_b.hi - _b.lo) / 2; c.span = _b.hi - _b.lo; }
    else { c.hz = _hz; c.squelch = _over > 4 ? _over - 2 : _over; }
    return c;
  }
  bool changed() { const bool c = _changed; _changed = false; return c; }
  void picture(float* db) const { flat(_db, per(), db); }   // the sweep, dB over what is round it
  // Each column over the median of what is round it: 40 of them, 50 kHz at the
  // least. The sorted ones are kept from column to column, one out and one in.
  static void flat(const float* in, float per, float* out) {
    int H = (int)(25000 / per);
    H = H < 20 ? 20 : H > 40 ? 40 : H;
    float v[81];
    memcpy(v, in, (2 * H + 1) * sizeof(float));
    std::sort(v, v + 2 * H + 1);
    for (int i = 0; i < COLS; i++) {
      if (i > H && i + H < COLS) {
        const float old = in[i - H - 1], x = in[i + H];
        int k = 0;
        while (k < 2 * H && v[k] != old) k++;
        for (; k < 2 * H && v[k + 1] < x; k++) v[k] = v[k + 1];
        for (; k > 0 && v[k - 1] > x; k--) v[k] = v[k - 1];
        v[k] = x;
      }
      out[i] = in[i] - v[H];
    }
  }

  // Every so often. `db`: a new picture, or null; `open`: the squelch, once
  // the receiver is where it was last sent; `level`: the sound's, 0..1.
  void tick(uint32_t now, const float* db, bool open, float level) {
    switch (_phase) {
      case SWEEP: {
        if (!db) return;
        // Quick sweeps: noise alone reaches high now and then, twice running seldom.
        const bool quick = _pics && now - _pic_ms < 250;
        for (int i = 0; i < COLS; i++) { _db[i] = quick && db[i] > _was[i] ? _was[i] : db[i]; _was[i] = db[i]; }
        const bool wait = !_pics || (_quick && !quick);
        _quick = quick;
        _pic_ms = now;
        _pics++;
        if (wait && now - _from < 700) return;
        const int c = pick(now);
        if (c < 0) return;
        _hz = _b.lo + (uint32_t)((c + 0.5f) * per());
        _phase = LOOK;
        fresh(now);
        return;
      }
      case LOOK:
        if (db) { for (int i = 0; i < COLS; i++) _was[i] = _pics ? _was[i] + db[i] : db[i]; _pics++; }
        if (_pics < 3) { if (now - _from > 1500) sweep(now); return; }
        for (int i = 0; i < COLS; i++) _was[i] /= _pics;
        if (!place() || skips(_hz, now)) { pass(_hz, now + 2000, false); sweep(now); return; }
        _phase = HEAR;
        _opened = _spoke = false;
        _last = now;
        fresh(now);
        return;
      case HEAR:
        if (open) {
          if (!_opened) { _opened = true; _quiet = now; }
          _last = now;
          if (level > 0.02f) { _spoke = true; _quiet = now; }
        } else if (_parked && now - _last > 500) _opened = false;
        if (_hold) return;
        if (!_opened && now - _from > 900) { pass(_hz, now + 5000, false); sweep(now); }
        else if (_opened && !_spoke && now - _quiet > BARE_MS) { pass(_hz, now + 120000, false); sweep(now); }
        else if (_opened && now - _last > LINGER_MS) sweep(now);
        return;
    }
  }

  static const uint32_t LINGER_MS = 2500, BARE_MS = 5000;

private:
  float per() const { return (float)(_b.hi - _b.lo) / COLS; }
  void sweep(uint32_t now) { _phase = SWEEP; _hold = _opened = false; _quick = false; fresh(now); }
  void fresh(uint32_t now) { _pics = 0; _from = now; _changed = true; }
  float reach() const { const float s = _b.step > 0 ? _b.step * 0.6f : 6000; return s > 9000 ? 9000 : s; }
  bool skips(uint32_t hz, uint32_t now) {
    const float half = per() * 0.5f;
    if (ownCarrier(hz, _phase == SWEEP && half > 8000 ? (uint32_t)half : 8000)) return true;
    for (int i = 0; i < _skip_n;) {
      if (!_skip[i].forever && (int32_t)(now - _skip[i].until) >= 0) { _skip[i] = _skip[--_skip_n]; continue; }
      const float d = fabsf((float)((int32_t)(hz - _skip[i].hz)));
      if (d < reach() || (_phase == SWEEP && d < per() * 0.75f)) return true;
      i++;
    }
    return false;
  }
  bool pass(uint32_t hz, uint32_t until, bool forever) {
    for (int i = 0; i < _skip_n; i++) if (_skip[i].hz == hz) { _skip[i].until = until; _skip[i].forever |= forever; return true; }
    int k = _skip_n;
    if (k == SKIPS) { for (k = 0; k < SKIPS && _skip[k].forever; k++) {} if (k == SKIPS) return false; } else _skip_n++;
    _skip[k] = { hz, until, forever };
    return true;
  }
  int pick(uint32_t now) {   // the strongest that isn't passed over, -1: none
    float over[COLS], top = _over;
    picture(over);
    int best = -1;
    for (int i = 0; i < COLS; i++) {
      if (over[i] < top || skips(_b.lo + (uint32_t)((i + 0.5f) * per()), now)) continue;
      top = over[i];
      best = i;
    }
    return best;
  }
  // Where in the picture round _hz it is; false: gone, or nothing was there.
  bool place() {
    const float per = (float)RATE / COLS;
    const int mid = COLS / 2;
    int half = (int)((this->per() * 0.5f + 8000) / per);
    if (half > mid - 1) half = mid - 1;
    int best = mid;
    for (int i = mid - half; i <= mid + half; i++) if (_was[i] > _was[best]) best = i;
    float lows[COLS / 8];
    int m = 0;
    for (int i = 4; i < COLS && m < COLS / 8; i += 8) { const float x = _was[i]; int k = m++; for (; k > 0 && lows[k - 1] > x; k--) lows[k] = lows[k - 1]; lows[k] = x; }
    if (_was[best] < lows[m / 2] + _over - 4) return false;
    const int w = (int)(7000 / per);
    double p = 0, s = 0;
    for (int i = best - w; i <= best + w; i++) {
      if (i < 0 || i >= COLS || _was[i] < _was[best] - 12) continue;
      const double e = pow(10, _was[i] * 0.1);
      p += e;
      s += e * (i + 0.5 - mid);
    }
    const double f = _hz + s / p * per;
    if (_b.step > 0) _hz = channelAt(_b, (int)lround((f - _b.first) / _b.step));
    else _hz = (uint32_t)lround(f / 1000) * 1000;
    return true;
  }

  Band _b = {};
  Phase _phase = SWEEP;
  uint32_t _hz = 0, _from = 0, _last = 0, _quiet = 0, _pic_ms = 0;
  Skip _skip[SKIPS] = {};
  int _skip_n = 0, _pics = 0;
  uint8_t _over = 12;
  float _db[COLS] = {}, _was[COLS] = {};
  bool _changed = false, _quick = false, _opened = false, _spoke = false, _hold = false, _parked = false;
};

}  // namespace sdr
