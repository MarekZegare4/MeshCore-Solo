#include "../firmware/Harness.h"

#include <cstring>

// The route guide (ui-core/RouteGuide.h) and Track back on the whole firmware
// (test/firmware/Harness.h): a route sent as the site sends one, walked with
// fake fixes (the test hooks' "gps"), the clock skipped instead of waited for
// -- tools/hwtest.py's route walks, in milliseconds. Positions are metres north
// and east of LAT0, LON0.

using namespace fw;

static const uint8_t CMD_ROUTE = 0x7D;
enum { R_INFO, R_GET, R_BEGIN, R_DATA, R_END, R_DELETE, R_ABORT };
static const int16_t ELE_NONE = -32768;
enum { OFF_GUIDE = 0, ON = 1, OFF = 2, FINISHED = 3 };

static const double LAT0 = 49.25, LON0 = 19.95, M_LAT = 1 / 111320.0;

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

struct RouteInfo { int slots = 0, max_points = 0, per_frame = 16; uint32_t used = 0; };
static RouteInfo routeInfo() {
  const Frame f = ask({ CMD_ROUTE, R_INFO });
  RouteInfo i;
  if (f.size() < 11 || f[0] != CMD_ROUTE) return i;
  i.slots = f[3];
  i.max_points = f[4] | f[5] << 8;
  memcpy(&i.used, &f[6], 4);
  i.per_frame = f[10] ? f[10] : 16;
  return i;
}

static void offset(double north, double east, double& lat, double& lon) {
  lat = LAT0 + north * M_LAT;
  lon = LON0 + east * M_LAT / cos(LAT0 * M_PI / 180);
}

// A route of (north, east) points sent as the site sends one; its slot, or -1.
static int sendRoute(const std::vector<std::pair<double, double>>& legs, const char* name) {
  const RouteInfo info = routeInfo();
  Frame b{ CMD_ROUTE, R_BEGIN, 0xFF, (uint8_t)legs.size(), (uint8_t)(legs.size() >> 8), 0 };
  b.insert(b.end(), name, name + strlen(name));
  const Frame r = ask(b);
  if (r.size() < 3 || r[0] != CMD_ROUTE) return -1;
  const int slot = r[2];
  for (size_t i = 0; i < legs.size(); i += info.per_frame) {
    const size_t n = std::min(legs.size() - i, (size_t)info.per_frame);
    Frame d{ CMD_ROUTE, R_DATA, (uint8_t)i, (uint8_t)(i >> 8), (uint8_t)n };
    for (size_t k = i; k < i + n; k++) {
      double la, lo;
      offset(legs[k].first, legs[k].second, la, lo);
      const int32_t lat = (int32_t)lround(la * 1e6), lon = (int32_t)lround(lo * 1e6);
      const int16_t ele = ELE_NONE;
      d.insert(d.end(), (const uint8_t*)&lat, (const uint8_t*)&lat + 4);
      d.insert(d.end(), (const uint8_t*)&lon, (const uint8_t*)&lon + 4);
      d.insert(d.end(), (const uint8_t*)&ele, (const uint8_t*)&ele + 2);
    }
    if (ask(d).empty()) return -1;
  }
  const Frame e = ask({ CMD_ROUTE, R_END });
  return !e.empty() && e[0] == CMD_ROUTE ? slot : -1;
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
    cli("gps off");
    if (slot >= 0) ask({ CMD_ROUTE, R_DELETE, (uint8_t)slot });
  }
  // "ui": "> screen|alert|locked|display|seq".
  static std::vector<std::string> ui() { return split(hook("ui"), '|'); }
  static unsigned uiSeq() { auto u = ui(); return u.size() > 4 ? (unsigned)std::stoul(u[4]) : 0; }

  void put(double north, double east) {
    double la, lo;
    offset(north, east, la, lo);
    char cmd[64];
    snprintf(cmd, sizeof(cmd), "gps %.6f,%.6f", la, lo);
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

TEST(Routes, FollowErrors) {
  EXPECT_EQ(cli("follow 7"), "Error, no route there");
  EXPECT_EQ(cli("follow x"), "Error, follow <slot> [reversed] or follow off");
  EXPECT_EQ(cli("follow 0 backwards"), "Error, follow <slot> [reversed] or follow off");
  EXPECT_EQ(cli("follow off"), "OK");
  EXPECT_EQ(guide().state, OFF_GUIDE);
}

TEST(Routes, FakeFixRefusesBadPositions) {
  EXPECT_EQ(cli("gps 91,0"), "Error, out of range");
  EXPECT_EQ(cli("gps 0,181"), "Error, out of range");
  EXPECT_EQ(cli("gps nowhere"), "Error, gps <lat>,<lon>[,<alt m>] or gps off");
  EXPECT_EQ(cli("gps 49.2,19.9x"), "Error, gps <lat>,<lon>[,<alt m>] or gps off");
  EXPECT_EQ(cli("gps 49.2319,19.9817,1500"), "OK");
  EXPECT_EQ(cli("gps off"), "OK");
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

FIRMWARE_TEST_MAIN()
