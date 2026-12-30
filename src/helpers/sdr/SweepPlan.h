#pragma once
// Where a sweep goes next. Tuning along moves the stretch it covers; what has
// been seen of it stays seen, so the part that came into sight is swept first
// and the round goes on, instead of from the lowest frequency again at every
// step (with a key held on, nothing but the left end would ever be new).
#include <math.h>
#include <stdint.h>

namespace sdr {

static const float UNSEEN = -200;        // a column nothing was measured for yet, dB

// Whole columns from 0 Hz up, so that steps tuned one after another add up.
static inline int64_t columnAt(uint32_t hz, uint32_t span, int cols) { return ((int64_t)hz * cols + span / 2) / span; }

// A picture tuned along: from round `was` to round `now`.
template <class T> static inline void moveColumns(T* v, int cols, uint32_t was, uint32_t now, uint32_t span, T unseen) {
  const int64_t by = columnAt(now, span, cols) - columnAt(was, span, cols);
  if (!by) return;
  if (by > 0) for (int i = 0; i < cols; i++) v[i] = i + by < cols ? v[i + by] : unseen;
  else for (int i = cols - 1; i >= 0; i--) v[i] = i + by >= 0 ? v[i + by] : unseen;
}

class SweepPlan {
public:
  // `span` Hz round hz, `hops` pieces of it.
  void begin(uint32_t hz, uint32_t span, int hops) {
    _lo = (int64_t)hz - span / 2;
    _span = span;
    _hops = hops;
    _next = _done = 0;
    _from = _to = _lo;
  }
  void move(uint32_t hz) {
    _lo = (int64_t)hz - _span / 2;
    if (_from < _lo) _from = _lo;
    if (_to > _lo + _span) _to = _lo + _span;
    if (_to <= _from) { _from = _to = _lo; _done = 0; }   // somewhere else altogether
  }
  // The middle of the next piece, Hz (which may be out of the receiver's reach).
  int64_t next() {
    const int64_t end = _lo + _span;
    int k;
    if (_from > _lo) { k = piece(_from - 1); _from = edge(k); }
    else if (_to < end) { k = piece(_to); _to = edge(k + 1); }
    else { k = _next; _next = (_next + 1) % _hops; }
    _done++;
    return _lo + (int64_t)_span * (2 * k + 1) / (2 * _hops);
  }
  bool round() { if (_done < _hops) return false; _done = 0; return true; }   // as many as the whole takes: a picture
private:
  int64_t _lo = 0, _from = 0, _to = 0;   // seen: [_from, _to)
  uint32_t _span = 1;
  int _hops = 1, _next = 0, _done = 0;
  int64_t edge(int k) const { return _lo + ((int64_t)_span * k + _hops - 1) / _hops; }
  int piece(int64_t hz) const { const int k = (int)((hz - _lo) * _hops / _span); return k < 0 ? 0 : k >= _hops ? _hops - 1 : k; }
};

// Where a broadcast station's middle is, near the strongest column `best`: its
// carrier swings 75 kHz to either side, so one look finds it anywhere there. The
// middle of the power within `reach` columns, in columns.
static inline float middleOf(const float* db, int cols, int best, int reach) {
  float s = 0, m = 0;
  for (int i = best - reach < 0 ? 0 : best - reach; i <= best + reach && i < cols; i++) {
    const float p = powf(10, (db[i] - db[best]) / 10);
    s += p;
    m += p * i;
  }
  return s > 0 ? m / s : best;
}

}  // namespace sdr
