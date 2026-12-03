#include "../firmware/Routes.h"

// Tools › Compass's state (ui-core/CompassView.h) on the whole firmware: the
// heading from the course walked (the sim has no magnetometer), the goal --
// the next bend of a route followed, else the Locator's target -- and where it
// lies from the heading, as every frontend's compass shows them. Fixes are
// fake (the test hooks' "gps"), the clock skipped.

using namespace fw;

enum { OK, NO_FIX, GPS_OFF, MOVE, NOT_CALIBRATED };   // compassview::Status

struct Compass {
  int status = -1, heading = -1, from_compass = -1, goal = -1, goal_deg = -1, turn = 0;
  long goal_m = -1;
  std::string turn_text, source;
};
static std::ostream& operator<<(std::ostream& o, const Compass& c) {
  return o << "status " << c.status << ", heading " << c.heading << (c.from_compass ? " (compass)" : "") << ", goal "
           << c.goal << " at " << c.goal_deg << " deg " << c.goal_m << " m, turn " << c.turn << " \"" << c.turn_text
           << "\", " << c.source;
}

static Compass compass() {
  Compass c;
  const auto parts = split(hook("compass.view"), '|');
  if (parts.size() < 3) return c;
  sscanf(parts[0].c_str(), "%d,%d,%d,%d,%d,%ld,%d", &c.status, &c.heading, &c.from_compass, &c.goal, &c.goal_deg,
         &c.goal_m, &c.turn);
  c.turn_text = parts[1];
  c.source = parts[2];
  return c;
}

// Walked from (n0, e0) to (n1, e1), a fix a second, 5 m apart.
static void walk(double n0, double e0, double n1, double e1) {
  const int k = std::max(1, (int)ceil(hypot(n1 - n0, e1 - e0) / 5));
  for (int j = 0; j <= k; j++) {
    ASSERT_EQ(gpsAt(n0 + (n1 - n0) * j / k, e0 + (e1 - e0) * j / k), "OK");
    pass(1000);
  }
}

class CompassTest : public ::testing::Test {
protected:
  int slot = -1;
  void TearDown() override {
    cli("follow off");
    cli("target off");
    cli("fakegps off");
    if (slot >= 0) ask({ CMD_ROUTE, R_DELETE, (uint8_t)slot });
    pass(1100);
  }
};

TEST_F(CompassTest, NoFixNoHeading) {
  // A heading walked and a target set, then the fix lost: the course walked
  // is no heading without one, and the target nothing to measure from.
  walk(0, 0, 60, 0);
  double la, lo;
  offset(1000, 0, la, lo);
  char cmd[64];
  snprintf(cmd, sizeof(cmd), "target %.6f,%.6f", la, lo);
  ASSERT_EQ(cli(cmd), "OK");
  ASSERT_EQ(compass().status, OK);
  cli("fakegps off");
  pass(1100);
  const Compass c = compass();
  EXPECT_TRUE(c.status == NO_FIX || c.status == GPS_OFF) << c;
  EXPECT_EQ(c.goal, 0) << c;
}

TEST_F(CompassTest, HeadingFromTheWalk) {
  walk(0, 0, 60, 0);
  Compass c = compass();
  ASSERT_EQ(c.status, OK) << c;
  EXPECT_EQ(c.heading, 0) << "walked north";
  EXPECT_EQ(c.from_compass, 0);
  EXPECT_EQ(c.source, "GPS course");
  EXPECT_EQ(c.goal, 0);

  walk(60, 0, 60, 60);
  c = compass();
  ASSERT_EQ(c.status, OK) << c;
  EXPECT_EQ(c.heading, 90) << "then east";

  pass(5000);
  c = compass();
  EXPECT_EQ(c.status, OK) << "standing still: the last heading held";
  EXPECT_EQ(c.heading, 90);
}

TEST_F(CompassTest, GoalToTheRight) {
  // North 400 m, then east 400 m: walking north, the bend is ahead; past it,
  // the next point lies east, a right turn.
  slot = sendRoute({ { 0, 0 }, { 400, 0 }, { 400, 400 } }, "compass");
  ASSERT_GE(slot, 0);
  ASSERT_EQ(cli("follow " + std::to_string(slot)), "OK");
  walk(0, 0, 100, 0);
  Compass c = compass();
  ASSERT_EQ(c.status, OK) << c;
  ASSERT_EQ(c.goal, 1) << c;
  EXPECT_EQ(c.goal_deg, 0) << c;
  EXPECT_NEAR(c.goal_m, 300, 15) << c;
  EXPECT_EQ(c.turn_text, "ahead") << c;

  walk(100, 0, 400, 0);
  walk(400, 0, 400, 5);   // round the bend, still mostly facing north
  walk(400, 5, 420, 5);   // a few steps north past it: the next point now to the right
  c = compass();
  ASSERT_EQ(c.status, OK) << c;
  ASSERT_EQ(c.goal, 1) << c;
  EXPECT_EQ(c.heading, 0) << c;
  EXPECT_GT(c.turn, 60) << c;
  EXPECT_LT(c.turn, 120) << c;
  char want[24];
  snprintf(want, sizeof(want), "%d\xC2\xB0 right", c.turn);
  EXPECT_EQ(c.turn_text, want);
}

TEST_F(CompassTest, GoalBehindToTheLeft) {
  slot = sendRoute({ { 0, 0 }, { 0, -300 } }, "west");
  ASSERT_GE(slot, 0);
  ASSERT_EQ(cli("follow " + std::to_string(slot)), "OK");
  walk(-60, 0, 0, 0);   // walked north up to the start; the route goes west
  const Compass c = compass();
  ASSERT_EQ(c.status, OK) << c;
  ASSERT_EQ(c.goal, 1) << c;
  EXPECT_EQ(c.goal_deg, 270) << c;
  EXPECT_EQ(c.turn, -90) << c;
  EXPECT_EQ(c.turn_text, "90\xC2\xB0 left") << c;
}

TEST_F(CompassTest, LocatorTarget) {
  walk(0, 0, 0, 60);   // east
  double la, lo;
  offset(1000, 60, la, lo);   // 1 km north of here
  char cmd[64];
  snprintf(cmd, sizeof(cmd), "target %.6f,%.6f", la, lo);
  ASSERT_EQ(cli(cmd), "OK");
  const Compass c = compass();
  ASSERT_EQ(c.status, OK) << c;
  EXPECT_EQ(c.heading, 90) << c;
  ASSERT_EQ(c.goal, 1) << c;
  EXPECT_EQ(c.goal_deg, 0) << c;
  EXPECT_NEAR(c.goal_m, 1000, 10) << c;
  EXPECT_EQ(c.turn, -90) << c;
  EXPECT_EQ(c.turn_text, "90\xC2\xB0 left") << c;
}

TEST_F(CompassTest, RouteBeforeTarget) {
  // Both: the route's bend is where to go, not the Locator's target.
  slot = sendRoute({ { 0, 0 }, { 0, 300 } }, "east");
  ASSERT_GE(slot, 0);
  ASSERT_EQ(cli("follow " + std::to_string(slot)), "OK");
  double la, lo;
  offset(-1000, 0, la, lo);   // the target south
  char cmd[64];
  snprintf(cmd, sizeof(cmd), "target %.6f,%.6f", la, lo);
  ASSERT_EQ(cli(cmd), "OK");
  walk(-40, 0, 0, 0);
  const Compass c = compass();
  ASSERT_EQ(c.goal, 1) << c;
  EXPECT_EQ(c.goal_deg, 90) << c;
}

TEST_F(CompassTest, AheadWithinTenDegrees) {
  walk(0, 0, 60, 0);   // north
  double la, lo;
  offset(1060, 150, la, lo);   // ~8.5 degrees right of north, 1 km on
  char cmd[64];
  snprintf(cmd, sizeof(cmd), "target %.6f,%.6f", la, lo);
  ASSERT_EQ(cli(cmd), "OK");
  Compass c = compass();
  ASSERT_EQ(c.status, OK) << c;
  EXPECT_GT(c.turn, 5) << c;
  EXPECT_LT(c.turn, 10) << c;
  EXPECT_EQ(c.turn_text, "ahead") << c;
  offset(1060, 200, la, lo);   // ~11 degrees: no longer ahead
  snprintf(cmd, sizeof(cmd), "target %.6f,%.6f", la, lo);
  ASSERT_EQ(cli(cmd), "OK");
  c = compass();
  EXPECT_GE(c.turn, 10) << c;
  EXPECT_NE(c.turn_text, "ahead") << c;
}

FIRMWARE_TEST_MAIN()
