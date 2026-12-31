#pragma once
// Following a planned route (../PlannedRoute.h), in either direction. Runs in
// the background, whatever screen is up: the frontends show its target as a
// navigate view and the route on their maps.
//
// Each second, with a fix: where on the route you are, as the nearest point of
// the segments around the last place (a few behind, WIN_AHEAD ahead, so a route
// that crosses itself or comes back the same way doesn't throw you to the
// other leg). Where it passes more than once about as near (out and back by one
// way: rounding would choose), the pass closest to the furthest you've been,
// the way back counted twice (nearestPass()): on the way out that's the way
// out, and soon after the turn the way back. Nothing near enough there: the
// whole route is searched, and a place further on, within a little of the
// nearest, wins (a shortcut taken).
// On the first fix, or when the nearest is a jump ahead, passes within
// SNAP_SLACK_M of the nearest count: a loop's end lies beside its start, and
// GPS noise mustn't put you at the end.
// Then the target: the first point at least LOOKAHEAD_M further along, so the
// arrow leads round the bends; off the route, the nearest point on it.
//
// Progress is saved every SAVE_M along, and not more often than SAVE_MIN_MS
// (NodePrefs::route_seg, in /prefs.json: a second's write on the L1): after a
// restart the first fix is looked for around there before the whole route.
//
// Off route past OFF_ENTER_M, back on under OFF_LEAVE_M (no flicker at the
// edge); the end within ARRIVE_M: finished. Each pushes a RouteAlert event.

#include "../TextFit.h"
#include "Every.h"
#include "../PlannedRoute.h"
#include "../GeoUtils.h"
#include "CourseEngine.h"
#include "UiEvents.h"
#include "../i18n/I18n.h"

class RouteGuide {
public:
  static const int OFF_ENTER_M = 50;
  static const int OFF_LEAVE_M = 30;
  static const int ARRIVE_M    = 25;
  static const int LOOKAHEAD_M = 25;
  static const int WIN_BACK    = 2;
  static const int WIN_AHEAD   = 40;
  static const int SHORTCUT_SLACK_M = 20;
  static const int SNAP_SLACK_M = 30;
  static const int PASS_SLACK_M = 10;
  static const int JUMP_M = 100;
  static const int SAVE_M = 250;
  static const uint32_t SAVE_MIN_MS = 120000;
  static const uint32_t POLL_MS = 1000;
  static const uint32_t FULL_SEARCH_MS = 10000;   // off route: the whole route at most this often

  enum State : uint8_t { OFF, ON_ROUTE, OFF_ROUTE, FINISHED };

  // Picks up the route followed before a restart (NodePrefs::route_follow).
  void begin(NodePrefs* prefs, const CourseEngine* course, UiEventQueue* events) {
    _prefs = prefs; _course = course; _events = events;
    if (_prefs && _prefs->route_follow
        && !start((_prefs->route_follow & 0x7F) - 1, _prefs->route_follow & 0x80, _prefs->route_seg))
      remember(-1, false);   // gone since
  }

  // `resume`: the segment it was at before a restart (NodePrefs::route_seg).
  bool start(int slot, bool reversed, int resume = 0) {
    RouteInfo ri;
    if (!PlannedRoutes::info(slot, ri)) return false;
    if (resume < 0 || resume >= ri.count - 1) resume = 0;
    remember(slot, reversed, resume);
    _info = ri;
    _slot = slot;
    buildOverview();
    _rev = reversed;
    _gen = PlannedRoutes::generation();
    _seg = 0;
    _along = _peak = 0;
    _off_m = 0;
    _snap = true;
    _have_target = false;
    _joined = false;
    _resume = resume > 0 ? resume : -1;
    _saved_along = 0;
    _saved_ms = millis();
    _next_full.now();
    _next_poll.now();
    _state = ON_ROUTE;
    return true;
  }
  void stop() { _state = OFF; _have_target = false; remember(-1, false); }
  // The test hook `guidesave`: a route walked by fake fixes in seconds saves too.
  void saveEvery(uint32_t ms) { _save_min_ms = ms; }

  bool  active() const    { const State s = state(); return s == ON_ROUTE || s == OFF_ROUTE; }
  State state() const     {
#if FEAT_KID_MODE
    if (the_mesh.kidModeActive()) return OFF;
#endif
    return _state;
  }
  bool  offRoute() const  { return state() == OFF_ROUTE; }
  int   slot() const      { return state() == OFF ? -1 : _slot; }
  bool  reversed() const  { return _rev; }
  // Track back: the trail's copy, followed backwards (UiCore::startTrackBack).
  bool  trackBack() const { return active() && _slot == PlannedRoutes::TRAIL_SLOT; }
  const char* name() const { return _info.name; }
  const RouteInfo& info() const { return _info; }
  uint32_t remainingM() const { return _along >= _info.length_m ? 0 : (uint32_t)(_info.length_m - _along); }
  uint32_t offM() const       { return (uint32_t)_off_m; }
  // A place on the route found yet (the first fix after start()).
  bool placed() const { return !_snap; }
  bool target(int32_t& lat, int32_t& lon) const {
    if (!active() || !_have_target) return false;
    lat = _t_lat; lon = _t_lon;
    return true;
  }

  // The route for a map, from RAM: at most OVERVIEW points spread evenly along
  // it (the ends always), so drawing it never reads the flash. A map shows the
  // whole route, so that's as fine as its pixels; in file order.
  int overviewCount() const { return state() == OFF ? 0 : _ov_n; }
  void overviewPoint(int i, int32_t& lat, int32_t& lon) const {
    lat = _info.min_lat + (int32_t)((int64_t)_ov[i].la * ((int64_t)_info.max_lat - _info.min_lat) / 65535);
    lon = _info.min_lon + (int32_t)((int64_t)_ov[i].lo * ((int64_t)_info.max_lon - _info.min_lon) / 65535);
  }

  // "4.2 km left", "Off route 80 m", "Finished": a header for the navigate view.
  void label(char* out, int n, bool imperial) const {
    char d[12];
    if (_state == FINISHED) { snprintf(out, n, "%s", finishedText()); return; }
    if (_snap) { textfit::copy(out, n, _slot == PlannedRoutes::TRAIL_SLOT ? TR("Track back: no fix") : TR("Route: no fix")); return; }
    if (_state == OFF_ROUTE) {
      geo::fmtDist(d, sizeof(d), _off_m / 1000.0f, imperial);
      textfit::fmt(out, n, TR("Off route %s"), d);
      return;
    }
    geo::fmtDist(d, sizeof(d), remainingM() / 1000.0f, imperial);
    textfit::fmt(out, n, _slot == PlannedRoutes::TRAIL_SLOT ? TR("%s to start") : TR("%s left"), d);
  }

  void loop() {
    if (!active() || !_course) return;
    if (!_next_poll.due(POLL_MS)) return;

    if (_gen != PlannedRoutes::generation()) {   // replaced or deleted under us
      RouteInfo ri;
      if (!PlannedRoutes::info(_slot, ri) || ri.count != _info.count || ri.length_m != _info.length_m) {
        stop();
        if (_events) _events->push(UiEventType::RouteAlert, TR("Route removed"), false);
        return;
      }
      _gen = PlannedRoutes::generation();
    }

    int32_t lat, lon;
    if (!_course->currentLocation(lat, lon)) return;
    _lat0 = lat; _lon0 = lon;
    _kx = cosf(lat * 1e-6f * (float)M_PI / 180.0f) * 0.11132f;   // metres per 1e-6 degree of longitude here
    _ky = 0.11132f;

    // Far from the whole route (started away from it, or wandered off): the
    // overview is near enough, and the flash isn't searched end to end each time.
    // (Not before a restart's place is taken up: that's near the segment saved.)
    const bool resuming = _snap && _resume >= 0;
    if (!resuming && (_snap || _state == OFF_ROUTE) && farFromRoute()) return;

    char path[8];
    PlannedRoutes::slotPath(_slot, path, sizeof(path));
    File f = PlannedRoutes::openRead(path);
    if (!f) return;

    Cand best, ahead;
    const int nseg = _info.count - 1;
    if (resuming) {   // after a restart: the progress where it was
      const int s0 = _resume - WIN_BACK < 0 ? 0 : _resume - WIN_BACK;
      const int s1 = _resume + WIN_AHEAD > nseg - 1 ? nseg - 1 : _resume + WIN_AHEAD;
      Cand near, unused;
      scan(f, s0, s1, near, unused);
      const int from = _resume;
      _resume = -1;
      if (near.seg >= 0) {
        const bool there = near.d <= OFF_ENTER_M;
        if (there) nearestPass(f, s0, s1, near, SNAP_SLACK_M, load(f, from, 1) ? _buf[0].cum_m : 0);
        _snap = false;
        _joined = true;
        _off_m = near.d;
        _seg = near.seg; _along = _peak = _saved_along = near.along;
        if (there) {
          findTarget(f);
        } else {
          // Restarted away from it (a detour): off the route with no alarm, the
          // progress kept -- not found afresh, which on a loop is its start.
          _state = OFF_ROUTE;
          _t_lat = near.lat; _t_lon = near.lon;
          _have_target = true;
        }
        f.close();
        if (!there) farFromRoute();   // past FAR_M: the nearest point of the whole route the target
        return;
      }
    }
    if (!_snap) {
      int s0 = _seg - WIN_BACK, s1 = _seg + WIN_AHEAD;
      if (s0 < 0) s0 = 0;
      if (s1 > nseg - 1) s1 = nseg - 1;
      scan(f, s0, s1, best, ahead);
      if (best.seg >= 0) nearestPass(f, s0, s1, best, best.along - _along > JUMP_M ? SNAP_SLACK_M : PASS_SLACK_M, _peak);
    }
    bool found_afresh = _snap;
    if (_snap || best.d > OFF_ENTER_M) {
      if (_snap || !_next_full.waiting()) {
        _next_full.in(FULL_SEARCH_MS);
        Cand all, all_ahead;
        scan(f, 0, nseg - 1, all, all_ahead);
        // The nearest (the earliest of equals: a loop's start, not its end), unless
        // a place further on is nearly as near -- a shortcut, but never past half
        // the route, and not before you've been on it: where you join is the start
        // (also after a start more than FAR_M away, which isn't the first fix).
        const bool shortcut = _joined && all_ahead.seg >= 0 && all_ahead.d <= all.d + SHORTCUT_SLACK_M
                              && all_ahead.along - _along < _info.length_m / 2.0f;
        Cand pick = shortcut ? all_ahead : all;
        if (!_joined && all.seg >= 0) { nearestPass(f, 0, nseg - 1, all, SNAP_SLACK_M, 0); pick = all; }
        if (pick.seg >= 0 && (best.seg < 0 || pick.d < best.d)) { best = pick; found_afresh = true; }
      }
    }
    if (best.seg < 0) { f.close(); return; }

    _off_m = best.d;
    const bool was_snap = _snap;
    _snap = false;
    if (_state == ON_ROUTE && best.d > OFF_ENTER_M && !was_snap) {
      _state = OFF_ROUTE;
      if (_events) _events->push(UiEventType::RouteAlert, TR("Off route"), false);
    } else if (_state == OFF_ROUTE && best.d < OFF_LEAVE_M) {
      _state = ON_ROUTE;
      if (_events) _events->push(UiEventType::RouteAlert, _joined ? TR("Back on route") : TR("On route"), true);
    } else if (was_snap && best.d > OFF_ENTER_M) {
      _state = OFF_ROUTE;   // started away from it: no alarm, the view says so
    }
    if (_state == ON_ROUTE) _joined = true;

    // Progress moves only while on the route: off it, the place it left stays.
    if (_state == ON_ROUTE) {
      _seg = best.seg;
      _along = best.along;
      if (found_afresh || _along > _peak) _peak = _along;
      if (fabsf(_along - _saved_along) >= SAVE_M && millis() - _saved_ms >= _save_min_ms) {
        _saved_along = _along;
        _saved_ms = millis();
        saveSeg(_seg);
      }
    }

    if (_state == OFF_ROUTE) {
      _t_lat = best.lat; _t_lon = best.lon;   // back to the nearest point of it
      _have_target = true;
    } else {
      findTarget(f);
    }
    f.close();

    if (_state == ON_ROUTE && remainingM() <= (uint32_t)ARRIVE_M) {
      _state = FINISHED;
      _have_target = false;
      remember(-1, false);   // done: a restart doesn't start it over
      if (_events) _events->push(UiEventType::RouteAlert, finishedText(), true);
    }
  }

private:
  const char* finishedText() const { return _slot == PlannedRoutes::TRAIL_SLOT ? TR("Back at the start") : TR("Route finished"); }

  void remember(int slot, bool reversed, int seg = 0) {
    if (!_prefs) return;
    const uint8_t v = slot < 0 ? 0 : (uint8_t)((slot + 1) | (reversed ? 0x80 : 0));
    if (_prefs->route_follow == v && _prefs->route_seg == (uint16_t)seg) return;
    _prefs->route_follow = v;
    _prefs->route_seg = (uint16_t)seg;
    the_mesh.savePrefs();
  }
  void saveSeg(int seg) {
    if (!_prefs || _prefs->route_seg == (uint16_t)seg) return;
    _prefs->route_seg = (uint16_t)seg;
    the_mesh.savePrefs();
  }

  NodePrefs* _prefs = nullptr;
  static const int OVERVIEW = 256;
  struct OvPoint { uint16_t la, lo; };   // 0..65535 across the route's bounding box

  static const int FAR_M = 1000;

  // The nearest overview point; past FAR_M away, that's the target and the
  // state is off route (an alarm only if it was on it).
  bool farFromRoute() {
    float best = 1e30f;
    int32_t blat = 0, blon = 0;
    for (int i = 0; i < _ov_n; i++) {
      int32_t la, lo;
      overviewPoint(i, la, lo);
      const float x = (float)(lo - _lon0) * _kx, y = (float)(la - _lat0) * _ky;
      const float d = x * x + y * y;
      if (d < best) { best = d; blat = la; blon = lo; }
    }
    if (_ov_n == 0 || best <= (float)FAR_M * FAR_M) return false;
    _off_m = sqrtf(best);
    const bool was_snap = _snap;
    _snap = false;
    if (_state == ON_ROUTE) {
      _state = OFF_ROUTE;
      if (_events && !was_snap) _events->push(UiEventType::RouteAlert, TR("Off route"), false);   // not for a start away from it
    }
    _t_lat = blat; _t_lon = blon;
    _have_target = true;
    return true;
  }

  void buildOverview() {
    _ov_n = 0;
    const int64_t sla = (int64_t)_info.max_lat - _info.min_lat, slo = (int64_t)_info.max_lon - _info.min_lon;
    const float step = _info.count > OVERVIEW ? _info.length_m / (float)(OVERVIEW - 1) : 0;
    float next = 0;
    const int last = _info.count - 1;
    PlannedRoutes::forEach(_slot, [&](const RoutePoint& p, int i) {
      if (i != last && (p.cum_m < next || _ov_n >= OVERVIEW - 1)) return;
      next = p.cum_m + step;
      OvPoint& o = _ov[_ov_n++];
      o.la = sla > 0 ? (uint16_t)(((int64_t)p.lat_1e6 - _info.min_lat) * 65535 / sla) : 0;
      o.lo = slo > 0 ? (uint16_t)(((int64_t)p.lon_1e6 - _info.min_lon) * 65535 / slo) : 0;
    });
  }

  OvPoint _ov[OVERVIEW];
  int     _ov_n = 0;

  struct Cand {
    int     seg = -1;
    float   d = 1e30f;
    float   along = 0;
    int32_t lat = 0, lon = 0;
  };

  // Logical points (in the direction followed) [k, k + n) into _buf.
  int load(File& f, int k, int n) {
    const int count = _info.count;
    if (k < 0) k = 0;
    if (k + n > count) n = count - k;
    if (n <= 0) return 0;
    const int phys = _rev ? count - k - n : k;
    int got = PlannedRoutes::readPoints(f, phys, n, _buf);
    if (got != n) return 0;
    if (_rev) {
      for (int a = 0, b = n - 1; a < b; a++, b--) { RoutePoint t = _buf[a]; _buf[a] = _buf[b]; _buf[b] = t; }
      for (int j = 0; j < n; j++) _buf[j].cum_m = _info.length_m - _buf[j].cum_m;
    }
    _buf_k = k;
    _buf_n = n;
    return n;
  }

  void toXY(const RoutePoint& p, float& x, float& y) const {
    x = (float)(p.lon_1e6 - _lon0) * _kx;
    y = (float)(p.lat_1e6 - _lat0) * _ky;
  }

  // `best` the nearest of s0..s1: of the passes of the route within `slack` of
  // as near, the nearest place of the one closest along it to `from` instead,
  // one before it counted twice as far.
  void nearestPass(File& f, int s0, int s1, Cand& best, float slack, float from) {
    Cand pass, unused1, unused2;
    scan(f, s0, s1, unused1, unused2, best.d + slack, &pass, from);
    if (pass.seg >= 0) best = pass;
  }

  // Segments s0..s1 (segment s joins points s and s+1): the nearest of all, and
  // the nearest of those ending past where you were (a step ahead of _along);
  // with `pass`, nearestPass()'s: a pass ends where the route leaves `pass_max`.
  void scan(File& f, int s0, int s1, Cand& best, Cand& ahead, float pass_max = 0, Cand* pass = nullptr, float from = 0) {
    Cand run;
    float pass_cost = 1e30f;
    auto passOver = [&] {
      if (run.seg < 0) return;
      const float gone = run.along - from, cost = gone < 0 ? -2 * gone : gone;
      if (cost < pass_cost) { pass_cost = cost; *pass = run; }
      run = Cand();
    };
    for (int s = s0; s <= s1; ) {
      int n = load(f, s, BUF);
      if (n < 2) break;
      for (int j = 0; j + 1 < n && s + j <= s1; j++) {
        const RoutePoint& a = _buf[j];
        const RoutePoint& b = _buf[j + 1];
        float ax, ay, bx, by;
        toXY(a, ax, ay); toXY(b, bx, by);
        const float dx = bx - ax, dy = by - ay;
        const float l2 = dx * dx + dy * dy;
        float t = l2 > 0 ? -(ax * dx + ay * dy) / l2 : 0;   // the point is the origin
        if (t < 0) t = 0; else if (t > 1) t = 1;
        const float px = ax + t * dx, py = ay + t * dy;
        const float d = sqrtf(px * px + py * py);
        Cand c;
        c.seg = s + j;
        c.d = d;
        c.along = a.cum_m + t * ((float)b.cum_m - (float)a.cum_m);
        c.lat = a.lat_1e6 + (int32_t)lroundf(t * (float)(b.lat_1e6 - a.lat_1e6));
        c.lon = a.lon_1e6 + (int32_t)lroundf(t * (float)(b.lon_1e6 - a.lon_1e6));
        if (d < best.d) best = c;
        if (pass) {
          if (d > pass_max) passOver();
          else {
            if (d < run.d) run = c;
            if (bx * bx + by * by > pass_max * pass_max) passOver();   // left it by its end
          }
        }
        if (c.along > _along + LOOKAHEAD_M && d < ahead.d) ahead = c;
      }
      s += n - 1;   // the last point read starts the next block's first segment
    }
    if (pass) passOver();
  }

  // The first point LOOKAHEAD_M or more past _along; else the route's end.
  void findTarget(File& f) {
    for (int k = _seg + 1; k < _info.count; ) {
      int n = load(f, k, BUF);
      if (n <= 0) break;
      for (int j = 0; j < n; j++) {
        if ((float)_buf[j].cum_m - _along >= LOOKAHEAD_M || k + j == _info.count - 1) {
          _t_lat = _buf[j].lat_1e6; _t_lon = _buf[j].lon_1e6;
          _have_target = true;
          return;
        }
      }
      k += n;
    }
  }

  static const int BUF = 32;
  RoutePoint _buf[BUF];
  int _buf_k = 0, _buf_n = 0;

  const CourseEngine* _course = nullptr;
  UiEventQueue* _events = nullptr;
  RouteInfo _info = {};
  int      _slot = -1;
  bool     _rev = false;
  uint16_t _gen = 0;
  State    _state = OFF;
  bool     _snap = true;
  int      _seg = 0;
  float    _along = 0;
  float    _peak = 0;          // the furthest _along since the place was found
  float    _off_m = 0;
  bool     _have_target = false;
  bool     _joined = false;    // been on the route since start(): "Back on route", not "On route"
  int      _resume = -1;       // the segment saved before a restart, for the first fix
  float    _saved_along = 0;   // _along when route_seg was last saved (every SAVE_M)
  uint32_t _saved_ms = 0;      // and when
  uint32_t _save_min_ms = SAVE_MIN_MS;
  int32_t  _t_lat = 0, _t_lon = 0;
  int32_t  _lat0 = 0, _lon0 = 0;
  float    _kx = 0.11132f, _ky = 0.11132f;
  Every _next_poll, _next_full;
};
