#pragma once
// What a trail comes to, shared by both UIs: its length, the time in motion,
// how much of the way had signal (Totals), and its height profile -- the lowest
// and highest altitude, the climb (rises past 3 m of GPS jitter), a walk over
// the points that carry an altitude with the distance covered to each. Duck-typed
// over any store with count() / at(i) whose points have lat_1e6, lon_1e6,
// flags and alt_m (TrailStore, a saved trail).

#include "../Trail.h"

namespace trailprofile {

struct Stats {
  bool any = false;   // some point has an altitude
  int lo = 0, hi = 0; // metres
  int gain = 0;       // the climb, metres
  // One altitude more, in order.
  void add(int a) {
    if (!any) { lo = hi = a; any = true; }
    if (a < lo) lo = a;
    if (a > hi) hi = a;
    if (_last == TRAIL_ALT_NONE || a < _last) _last = a;
    else if (a - _last >= 3) { gain += a - _last; _last = a; }
  }
private:
  int _last = TRAIL_ALT_NONE;
};

// Fed point by point, in order.
struct Totals {
  Stats st;            // the heights
  float total = 0;     // the trail's length, metres
  float moving = 0;    // time in motion, seconds (TrailStore::movingSecs())
  float signal = 0;    // metres on which a repeater had been heard lately...
  float looked = 0;    // ...of those on which that was looked at

  // The metres from the point before (0: a new segment, a gap in the recording).
  float feed(const TrailPoint& p) {
    float m = 0;
    if (_have && !(p.flags & TRAIL_FLAG_SEG_START)) {
      m = TrailStore::haversineMeters(_prev.lat_1e6, _prev.lon_1e6, p.lat_1e6, p.lon_1e6);
      total += m;
      moving += TrailStore::movingSecs(_prev, p, m);
      if (p.flags & TRAIL_FLAG_SIGNAL_KNOWN) looked += m;
      if (p.flags & TRAIL_FLAG_SIGNAL) signal += m;
    }
    _have = true; _prev = p;
    if (p.alt_m != TRAIL_ALT_NONE) st.add(p.alt_m);
    return m;
  }
  // km/h while in motion.
  float speed() const { return moving >= 1 ? total / moving * 3.6f : 0; }
  int signalPct() const { return looked > 0 ? (int)(signal * 100 / looked + 0.5f) : 0; }
private:
  bool _have = false;
  TrailPoint _prev;
};

// The recorded trail's, up to where it is now.
inline Totals totals(const TrailStore& s) {
  Totals t;
  for (int i = 0; i < (int)s.countNow(); i++) t.feed(s.pointNow(i));
  return t;
}

// Its heights alone: no distances to work out.
inline Stats heights(const TrailStore& s) {
  Stats st;
  for (int i = 0; i < s.count(); i++) if (s.at(i).alt_m != TRAIL_ALT_NONE) st.add(s.at(i).alt_m);
  return st;
}

// fn(metres from the start, altitude) for each point with an altitude, in
// order. A segment start adds no distance (a gap in the recording).
template <class Store, class Fn>
void walk(const Store& s, Fn fn) {
  float cum = 0;
  for (int i = 0; i < s.count(); i++) {
    const auto& p = s.at(i);
    if (i > 0 && !(p.flags & TRAIL_FLAG_SEG_START))
      cum += TrailStore::haversineMeters(s.at(i - 1).lat_1e6, s.at(i - 1).lon_1e6, p.lat_1e6, p.lon_1e6);
    if (p.alt_m != TRAIL_ALT_NONE) fn(cum, (int)p.alt_m);
  }
}

// The profile of a trail too long to keep (a file read point by point): at
// most K samples, the stats of all of them. Fed point by point; when full,
// every other sample goes and only every second one after is kept, so the
// samples stay spread over the whole trail.
struct Sampler : Totals {
  static const int K = 128;
  float dist[K];      // metres from the start
  int16_t alt[K];
  int n = 0;
  int points = 0;     // all it was fed
  static const int RUNS = 32;
  float run[RUNS];    // where the signal came, went, came...: metres from the start
  int runs = 0;

  void feed(const TrailPoint& p) {
    const float m = Totals::feed(p);
    points++;
    const bool sig = p.flags & TRAIL_FLAG_SIGNAL;
    if (m > 0 && sig != (bool)(runs & 1)) {
      if (runs == RUNS) {   // full: the shortest stretch goes in with its neighbours
        int k = 1;
        for (int i = 2; i < runs; i++) if (run[i] - run[i - 1] < run[k] - run[k - 1]) k = i;
        for (int i = k + 1; i < runs; i++) run[i - 2] = run[i];
        runs -= 2;
      }
      run[runs++] = total - m;
    }
    if (p.alt_m == TRAIL_ALT_NONE) return;
    if (_skip++ % _stride) return;
    if (n == K) {   // full: keep every other, take every second from now on
      for (int i = 0; i < K / 2; i++) { dist[i] = dist[2 * i]; alt[i] = alt[2 * i]; }
      n = K / 2;
      _stride *= 2;
      _skip = 1;
    }
    dist[n] = total; alt[n] = p.alt_m; n++;
  }
  template <class Store>
  void feedAll(const Store& s) { for (int i = 0; i < s.count(); i++) feed(s.at(i)); }

private:
  int _stride = 1, _skip = 0;
};

}  // namespace trailprofile
