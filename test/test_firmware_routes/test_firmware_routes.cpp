#include "../firmware/Routes.h"

#include <cstring>

// The route guide (ui-core/RouteGuide.h) and Track back on the whole firmware
// (test/firmware/Harness.h): a route sent as the site sends one, walked with
// fake fixes (the test hooks' "gps"), the clock skipped instead of waited for
// -- tools/hwtest.py's route walks, in milliseconds. Positions are metres north
// and east of LAT0, LON0.

using namespace fw;

enum { OFF_GUIDE = 0, ON = 1, OFF = 2, FINISHED = 3 };


struct Guide {
  int state = -1, slot = -1;
  long left = -1, off = -1;
  std::string label;
};
static std::ostream& operator<<(std::ostream& o, const Guide& g) {
  return o << "state " << g.state << ", slot " << g.slot << ", " << g.left << " m left, " << g.off << " m off, \"" << g.label << "\"";
}

// "guide": "> state,slot,left m,off m,label".
static Guide guide() {
  const std::string r = hook("guide");
  Guide g;
  char label[64] = {};
  if (sscanf(r.c_str(), "%d,%d,%ld,%ld,%63[^\n]", &g.state, &g.slot, &g.left, &g.off, label) >= 4) g.label = label;
  return g;
}

// A walk: the route sent (or none, for Track back), fixes put one after
// another with the clock moving on between, the banners seen on the way.
// Ends as hwtest's does: the guide stopped, the fake fix off, the route gone.
struct Walk {
  int slot = -1;
  std::vector<std::string> alerts;
  unsigned seq = 0;

  explicit Walk(const std::vector<std::pair<double, double>>& legs = {}, const char* name = "test") {
    if (!legs.empty()) slot = sendRoute(legs, name);
    seq = uiSeq();
  }
  ~Walk() {
    cli("follow off");
    cli("fakegps off");
    if (slot >= 0) ask({ CMD_ROUTE, R_DELETE, (uint8_t)slot });
  }
  // "ui": "> screen|alert|locked|display|seq".
  static std::vector<std::string> ui() { return split(hook("ui"), '|'); }
  static unsigned uiSeq() { auto u = ui(); return u.size() > 4 ? (unsigned)std::stoul(u[4]) : 0; }

  void put(double north, double east) {
    double la, lo;
    offset(north, east, la, lo);
    char cmd[64];
    snprintf(cmd, sizeof(cmd), "fakegps %.6f,%.6f", la, lo);
    ASSERT_EQ(cli(cmd), "OK");
  }
  // ms of time going by, a banner noted whenever a new one shows.
  void wait(uint32_t ms) {
    for (uint32_t t = 0; t < ms; t += 100) {
      pass(100);
      auto u = ui();
      if (u.size() > 4 && (unsigned)std::stoul(u[4]) != seq) {
        seq = (unsigned)std::stoul(u[4]);
        if (u[1] != "-") alerts.push_back(u[1]);
      }
    }
  }
  void follow(bool reversed = false) {
    ASSERT_EQ(cli("follow " + std::to_string(slot) + (reversed ? " reversed" : "")), "OK");
  }
  Guide at(double north, double east = 0, uint32_t ms = 1100) {
    put(north, east);
    wait(ms);
    return guide();
  }
  // Straight between (north, east) points, a fix every `step` m; the last state.
  Guide path(const std::vector<std::pair<double, double>>& pts, double step = 40, uint32_t ms = 1100) {
    Guide g;
    for (size_t i = 1; i < pts.size(); i++) {
      const double n0 = pts[i - 1].first, e0 = pts[i - 1].second, n1 = pts[i].first, e1 = pts[i].second;
      const int k = std::max(1, (int)ceil(hypot(n1 - n0, e1 - e0) / step));
      for (int j = 1; j <= k; j++) g = at(n0 + (n1 - n0) * j / k, e0 + (e1 - e0) * j / k, ms);
    }
    return g;
  }
  bool saw(const std::string& a) const {
    for (const auto& x : alerts) if (x.find(a) != std::string::npos) return true;
    return false;
  }
  std::string seen() const {
    std::string s;
    for (const auto& x : alerts) s += (s.empty() ? "" : ", ") + x;
    return s.empty() ? "none" : s;
  }
};

static std::vector<std::pair<double, double>> straight() {   // 800 m north
  std::vector<std::pair<double, double>> v;
  for (int i = 0; i <= 8; i++) v.push_back({ 100.0 * i, 0 });
  return v;
}

// ── Routes ──────────────────────────────────────────────────────────────────

// A route sent, listed with its length and name, deleted.
TEST(Routes, SentListedDeleted) {
  const RouteInfo before = routeInfo();
  ASSERT_GT(before.slots, 0);
  int slot;
  {
    Walk w(straight(), "Dolina");
    slot = w.slot;
    ASSERT_GE(slot, 0);
    const RouteInfo info = routeInfo();
    EXPECT_EQ(info.used, before.used | (1u << slot));
    const Frame g = ask({ CMD_ROUTE, R_GET, (uint8_t)slot });
    ASSERT_GE(g.size(), 10u);
    uint16_t count;
    uint32_t length;
    memcpy(&count, &g[3], 2);
    memcpy(&length, &g[5], 4);
    EXPECT_EQ(count, 9);
    EXPECT_NEAR(length, 800, 2);
    EXPECT_EQ(std::string(g.begin() + 10, g.end()), "Dolina");
  }
  EXPECT_EQ(routeInfo().used, before.used);
}

// A route read back point by point (a backup): what was sent, frame by
// frame from any start, nothing past its end.
TEST(Routes, ReadBack) {
  std::vector<std::pair<double, double>> legs;
  for (int k = 0; k < 41; k++) legs.push_back({ k * 20.0, (k % 3) * 5.0 });
  const int slot = sendRoute(legs, "Back");
  ASSERT_GE(slot, 0);
  int at = 0;
  while (true) {
    const Frame r = ask({ CMD_ROUTE, R_READ, (uint8_t)slot, (uint8_t)at, (uint8_t)(at >> 8) });
    ASSERT_GE(r.size(), 6u);
    ASSERT_EQ(r[0], CMD_ROUTE);
    EXPECT_EQ(r[1], R_READ);
    EXPECT_EQ(r[3] | r[4] << 8, at);
    const int n = r[5];
    ASSERT_EQ(r.size(), 6u + n * 10u);
    if (!n) break;
    for (int k = 0; k < n; k++) {
      double la, lo;
      offset(legs[at + k].first, legs[at + k].second, la, lo);
      int32_t lat, lon; int16_t ele;
      memcpy(&lat, &r[6 + k * 10], 4); memcpy(&lon, &r[10 + k * 10], 4); memcpy(&ele, &r[14 + k * 10], 2);
      EXPECT_EQ(lat, (int32_t)lround(la * 1e6));
      EXPECT_EQ(lon, (int32_t)lround(lo * 1e6));
      EXPECT_EQ(ele, ELE_NONE);
    }
    at += n;
  }
  EXPECT_EQ(at, 41);
  EXPECT_EQ(ask({ CMD_ROUTE, R_READ, (uint8_t)slot, 0 }), (Frame{ RESP_ERR, 2 }));   // no start: too short
  EXPECT_EQ(ask({ CMD_ROUTE, R_DELETE, (uint8_t)slot }), Frame{ RESP_OK });
  EXPECT_EQ(ask({ CMD_ROUTE, R_READ, (uint8_t)slot, 0, 0 }), (Frame{ RESP_ERR, 2 }));   // gone
}

// 800 m north: on it, 100 m off to the east, back on, to the end.
TEST(Routes, WalkOffAndBackOn) {
  Walk w(straight());
  ASSERT_GE(w.slot, 0);
  w.put(0, 0);
  w.wait(1200);
  w.follow();
  Guide g = w.at(0, 0, 2200);
  EXPECT_EQ(g.state, ON) << g;
  EXPECT_NEAR(g.left, 800, 30) << g;
  g = w.path({ { 0, 0 }, { 320, 0 } });
  EXPECT_EQ(g.state, ON) << g;
  EXPECT_NEAR(g.left, 480, 40) << g;
  w.path({ { 320, 0 }, { 320, 100 } }, 25);
  g = w.at(320, 100, 2200);
  EXPECT_EQ(g.state, OFF) << g;
  EXPECT_NEAR(g.off, 100, 15) << g;
  w.path({ { 320, 100 }, { 320, 0 } });
  g = w.at(320, 0, 2200);
  EXPECT_EQ(g.state, ON) << g;
  w.path({ { 320, 0 }, { 800, 0 } });
  g = w.at(800, 0, 2200);
  EXPECT_EQ(g.state, FINISHED) << g;
  EXPECT_TRUE(w.saw("Off route")) << w.seen();
  EXPECT_TRUE(w.saw("Back on route")) << w.seen();
  EXPECT_TRUE(w.saw("Route finished")) << w.seen();
}

// The same 800 m followed reversed: from its north end down to the south.
TEST(Routes, Reversed) {
  Walk w(straight());
  w.put(800, 0);
  w.wait(1200);
  w.follow(true);
  Guide g = w.at(800, 0, 2200);
  EXPECT_EQ(g.state, ON) << g;
  EXPECT_NEAR(g.left, 800, 30) << g;
  g = w.path({ { 800, 0 }, { 400, 0 } });
  EXPECT_EQ(g.state, ON) << g;
  EXPECT_NEAR(g.left, 400, 40) << g;
  w.path({ { 400, 0 }, { 0, 0 } });
  g = w.at(0, 0, 2200);
  EXPECT_EQ(g.state, FINISHED) << g;
  EXPECT_TRUE(w.saw("Route finished")) << w.seen();
}

// A loop (a 200 m square, start = end): followed from the start it doesn't
// finish at once, and does once walked round.
TEST(Routes, LoopFinishesOnlyRoundIt) {
  Walk w({ { 0, 0 }, { 100, 0 }, { 200, 0 }, { 200, 100 }, { 200, 200 }, { 100, 200 }, { 0, 200 }, { 0, 100 }, { 0, 0 } });
  w.put(0, 0);
  w.wait(1200);
  w.follow();
  Guide g = w.at(0, 0, 3200);
  EXPECT_EQ(g.state, ON) << g;
  EXPECT_NEAR(g.left, 800, 40) << g;
  g = w.path({ { 0, 0 }, { 200, 0 } });
  EXPECT_EQ(g.state, ON) << g;
  w.path({ { 200, 0 }, { 200, 200 }, { 0, 200 }, { 0, 0 } });
  g = w.at(0, 0, 2200);
  EXPECT_EQ(g.state, FINISHED) << g;
  EXPECT_TRUE(w.saw("Route finished")) << w.seen();
}

// Started 300 m east of the route: off it, with no "Off route" for that; on
// reaching it "On route", not "Back on route".
TEST(Routes, FarStart) {
  Walk w(straight());
  w.put(200, 300);
  w.wait(1200);
  w.follow();
  Guide g = w.at(200, 300, 2200);
  EXPECT_EQ(g.state, OFF) << g;
  w.path({ { 200, 300 }, { 200, 0 } });
  g = w.at(200, 0, 2200);
  EXPECT_EQ(g.state, ON) << g;
  EXPECT_TRUE(w.saw("On route")) << w.seen();
  EXPECT_FALSE(w.saw("Off route")) << w.seen();
  EXPECT_FALSE(w.saw("Back on route")) << w.seen();
}

// A U (400 m north, 100 m east, 400 m south) with a long tail east: cut
// across the U, the guide takes up the far side instead of calling you off.
TEST(Routes, Shortcut) {
  Walk w({ { 0, 0 }, { 200, 0 }, { 400, 0 }, { 400, 100 }, { 200, 100 }, { 0, 100 }, { 0, 600 }, { 0, 1100 } });
  w.put(0, 0);
  w.wait(1200);
  w.follow();
  w.path({ { 0, 0 }, { 200, 0 } });
  w.path({ { 200, 0 }, { 200, 100 } }, 25);
  Guide g;
  for (int i = 0; i < 12; i++) {   // off the route a full search runs at most every 10 s
    g = w.at(200, 100, 1000);
    if (g.state == ON) break;
  }
  EXPECT_EQ(g.state, ON) << g;
  // 1900 m in all; across the U is 700 m along it (400 up, 100 over, 200 down).
  EXPECT_NEAR(g.left, 1200, 60) << g;
}

// Out and back by the same way: both legs are equally near, so on the way back
// it's the turn that tells which one. Any direction (the rounding differs),
// points far apart and close, the turn a little short of the route's end.
TEST(Routes, OutAndBack) {
  for (double deg : { 0.0, 33.0, 77.0, 145.0, 250.0 })
    for (int spacing : { 10, 100 })
      for (double step : { 7.0, 40.0 })
        for (double shy : { 0.0, 12.0 }) {
          const double c = cos(deg * M_PI / 180), s = sin(deg * M_PI / 180);
          std::vector<std::pair<double, double>> legs;
          for (int m = 0; m <= 400; m += spacing) legs.push_back({ m * c, m * s });
          for (int m = 400 - spacing; m >= 0; m -= spacing) legs.push_back({ m * c, m * s });
          Walk w(legs);
          ASSERT_GE(w.slot, 0);
          const std::string at = std::to_string((int)deg) + " deg, points " + std::to_string(spacing) + " m, fixes " + std::to_string((int)step) + " m, " + std::to_string((int)shy) + " m short";
          w.put(200 * c, 200 * s);
          w.follow();
          w.wait(1200);
          const double top = 400 - shy;
          Guide g = w.path({ { 200 * c, 200 * s }, { top * c, top * s } }, step);
          EXPECT_NEAR(g.left, 400 + shy, 15) << "at the turn, " << at;
          g = w.path({ { top * c, top * s }, { 200 * c, 200 * s } }, step);
          EXPECT_NEAR(g.left, 200, 15) << "on the way back, " << at;
          g = w.path({ { 200 * c, 200 * s }, { 0, 0 } }, step);
          EXPECT_EQ(g.state, FINISHED) << at << ": " << g;
        }
}

// Hairpins 15 m apart, walked with fixes a few metres off either way and now
// and then a step back: never on to the next bend before its time.
TEST(Routes, HairpinsInOrder) {
  std::vector<std::pair<double, double>> legs;
  for (int k = 0; k < 6; k++) for (int m = 0; m <= 200; m += 20) legs.push_back({ k * 15.0, k % 2 ? 200.0 - m : m });
  Walk w(legs);
  ASSERT_GE(w.slot, 0);
  w.put(0, 0);
  w.follow();
  w.wait(1200);
  static const int OFF_N[] = { 0, 4, -4, 2, 5, -3, -5, 3 };
  static const int BACK[] = { 0, 0, 8, 0, 3, 0, 0, 12 };
  for (int k = 0, i = 0; k < 6; k++)
    for (int m = 0; m <= 200; m += 8, i++) {
      const int e = std::max(0, m - BACK[i % 8]);
      const Guide g = w.at(k * 15.0 + OFF_N[i % 8], k % 2 ? 200 - e : e);
      if (g.state == FINISHED) { EXPECT_GE(k, 5); return; }
      EXPECT_NEAR(g.left, 5 * 215 + 200 - (k * 215 + e), 30) << "bend " << k << ", " << e << " m along: " << g;
    }
}

// Back along a one-way route: the distance left grows, as it should.
TEST(Routes, TurnedBack) {
  Walk w(straight());
  w.put(0, 0);
  w.follow();
  w.wait(1200);
  EXPECT_NEAR(w.path({ { 0, 0 }, { 500, 0 } }).left, 300, 15);
  EXPECT_NEAR(w.path({ { 500, 0 }, { 300, 0 } }).left, 500, 15);
  EXPECT_NEAR(w.path({ { 300, 0 }, { 600, 0 } }).left, 200, 15);
}

TEST(Routes, FollowErrors) {
  EXPECT_EQ(cli("follow 7"), "Error, no route there");
  EXPECT_EQ(cli("follow x"), "Error, follow <slot> [reversed] or follow off");
  EXPECT_EQ(cli("follow 0 backwards"), "Error, follow <slot> [reversed] or follow off");
  EXPECT_EQ(cli("follow off"), "OK");
  EXPECT_EQ(guide().state, OFF_GUIDE);
}

TEST(Routes, FakeFixRefusesBadPositions) {
  EXPECT_EQ(cli("fakegps 91,0"), "Error, out of range");
  EXPECT_EQ(cli("fakegps 0,181"), "Error, out of range");
  EXPECT_EQ(cli("fakegps nowhere"), "Error, fakegps <lat>,<lon>[,<alt m>] or fakegps off");
  EXPECT_EQ(cli("fakegps 49.2,19.9x"), "Error, fakegps <lat>,<lon>[,<alt m>] or fakegps off");
  EXPECT_EQ(cli("fakegps 49.2319,19.9817,1500"), "OK");
  EXPECT_EQ(cli("fakegps off"), "OK");
}

// ── Track back ──────────────────────────────────────────────────────────────

struct Trail {
  Trail() { EXPECT_EQ(hook("trail"), "0,0") << "a trail left from before"; }
  ~Trail() { cli("trail off"); cli("trail clear"); }
  static int points() { return std::stoi(split(hook("trail"), ',')[1]); }
};

// A trail recorded on an L (400 m north, 200 m east), then Track back:
// "to start", walked back to "Back at the start".
TEST(TrackBack, WalkedBackToTheStart) {
  Trail t;
  Walk w;
  w.put(0, 0);
  w.wait(1200);
  ASSERT_EQ(cli("trail on"), "OK");
  w.path({ { 0, 0 }, { 400, 0 }, { 400, 200 } }, 30);
  w.wait(1500);
  EXPECT_GE(Trail::points(), 2);
  ASSERT_EQ(cli("trackback"), "OK");
  Guide g = w.at(400, 200, 2200);
  EXPECT_EQ(g.state, ON) << g;
  EXPECT_NE(g.label.find("to start"), std::string::npos) << g;
  EXPECT_NEAR(g.left, 600, 60) << g;
  w.path({ { 400, 200 }, { 400, 0 }, { 0, 0 } });
  g = w.at(0, 0, 2200);
  EXPECT_EQ(g.state, FINISHED) << g;
  EXPECT_TRUE(w.saw("Back at the start")) << w.seen();
}

TEST(TrackBack, NoTrailNoTrackBack) {
  Trail t;
  EXPECT_EQ(cli("trackback"), "Error, no trail to walk back");
}

// Track back started while a route is followed takes its place, and a route
// followed during Track back takes Track back's: one guide at a time.
TEST(TrackBack, OneGuideAtATime) {
  Trail t;
  Walk w(straight());
  const int trail_slot = routeInfo().slots;   // PlannedRoutes::TRAIL_SLOT = ROUTE_SLOTS
  w.put(0, 0);
  w.wait(1200);
  ASSERT_EQ(cli("trail on"), "OK");
  w.follow();
  Guide g = w.path({ { 0, 0 }, { 300, 0 } }, 30);
  EXPECT_EQ(g.state, ON) << g;
  EXPECT_EQ(g.slot, w.slot) << g;
  w.wait(1500);
  ASSERT_EQ(cli("trackback"), "OK");
  g = w.at(300, 0, 2200);
  EXPECT_EQ(g.slot, trail_slot) << g;
  EXPECT_NE(g.label.find("to start"), std::string::npos) << g;
  EXPECT_NEAR(g.left, 300, 50) << g;
  w.follow();
  g = w.at(300, 0, 2200);
  EXPECT_EQ(g.slot, w.slot) << g;
  EXPECT_EQ(g.state, ON) << g;
  EXPECT_EQ(g.label.find("to start"), std::string::npos) << g;
  EXPECT_NEAR(g.left, 500, 50) << g;
}

// A route read back (CMD_ROUTE READ, a backup's): in the order it went, from
// anywhere, and never a point of the route that was in its place before
// (ReadAhead.h keeps a block between the frames).
static std::vector<int32_t> readBack(int slot, int from = 0) {
  std::vector<int32_t> lats;
  for (int at = from;;) {
    const Frame f = ask({ CMD_ROUTE, R_READ, (uint8_t)slot, (uint8_t)at, (uint8_t)(at >> 8) });
    if (f.size() < 6 || f[0] != CMD_ROUTE) { ADD_FAILURE() << "no answer at " << at; return lats; }
    EXPECT_EQ(f[3] | f[4] << 8, at);
    EXPECT_EQ(f.size(), 6u + f[5] * 10u);
    if (!f[5]) return lats;
    for (int k = 0; k < f[5]; k++) { int32_t v; memcpy(&v, &f[6 + 10 * k], 4); lats.push_back(v); }
    at += f[5];
  }
}
static std::vector<int32_t> latsOf(const std::vector<std::pair<double, double>>& legs) {
  std::vector<int32_t> v;
  for (auto& l : legs) { double la, lo; offset(l.first, l.second, la, lo); v.push_back((int32_t)lround(la * 1e6)); }
  return v;
}

TEST(RouteReadBack, WholeAndNeverTheOneBefore) {
  std::vector<std::pair<double, double>> a, b;
  for (int i = 0; i < 1200; i++) { a.push_back({ i * 10.0, 0 }); b.push_back({ -i * 7.0, 50 }); }
  const int slot = sendRoute(a, "a");
  ASSERT_GE(slot, 0);
  EXPECT_EQ(readBack(slot), latsOf(a));
  const auto la = latsOf(a);
  EXPECT_EQ(readBack(slot, 1190), std::vector<int32_t>(la.begin() + 1190, la.end()));
  EXPECT_TRUE(readBack(slot, 1200).empty());
  // Two read in turns, as two links would.
  const int other = sendRoute({ { 0, 0 }, { 500, 0 } }, "c");
  Frame f = ask({ CMD_ROUTE, R_READ, (uint8_t)slot, 0, 0 });
  EXPECT_EQ(readBack(other), latsOf({ { 0, 0 }, { 500, 0 } }));
  // Left half read, then another in its place.
  f = ask({ CMD_ROUTE, R_READ, (uint8_t)slot, 0, 0 });
  ASSERT_GT(f[5], 0);
  ask({ CMD_ROUTE, R_DELETE, (uint8_t)slot });
  EXPECT_EQ(ask({ CMD_ROUTE, R_READ, (uint8_t)slot, f[5], 0 }).size(), 2u);   // not there
  ASSERT_EQ(sendRoute(b, "b"), slot);
  EXPECT_EQ(readBack(slot), latsOf(b));
  ask({ CMD_ROUTE, R_DELETE, (uint8_t)slot });
  ask({ CMD_ROUTE, R_DELETE, (uint8_t)other });
}

FIRMWARE_TEST_MAIN()
