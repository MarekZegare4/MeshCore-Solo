#include <gtest/gtest.h>

#include <vector>

#include "../../examples/companion_radio/ui-core/PowerButton.h"

// The side button of a board that has a phone's (examples/companion_radio/ui-core/PowerButton.h).

namespace {
using B = PowerButton;
using Events = std::vector<B::Event>;

struct Rig {
  B b;
  uint32_t t;
  explicit Rig(uint32_t from = 1000) : t(from) {}
  // The button so for `ms`, read every 10 ms; what it said.
  Events hold(bool down, uint32_t ms) {
    Events got;
    for (const uint32_t end = t + ms; t != end; t += 10) {
      const B::Event e = b.update(down, t);
      if (e != B::NONE) got.push_back(e);
    }
    return got;
  }
};
}  // namespace

TEST(PowerButton, ShortPress) {
  Rig r;
  r.hold(false, 100);
  EXPECT_EQ(r.hold(true, 300), Events{ B::PRESS });
  EXPECT_EQ(r.hold(false, 100), Events{ B::SHORT });
}

TEST(PowerButton, HeldForTheMenu) {
  Rig r;
  r.hold(false, 100);
  EXPECT_EQ(r.hold(true, 2000), (Events{ B::PRESS, B::MENU }));
  EXPECT_EQ(r.hold(false, 500), Events{}) << "letting go isn't a press as well";
}

TEST(PowerButton, HeldOnSwitchesOffOnce) {
  Rig r;
  r.hold(false, 100);
  EXPECT_EQ(r.hold(true, 60000), (Events{ B::PRESS, B::MENU, B::OFF }));
  EXPECT_EQ(r.hold(false, 500), Events{});
}

TEST(PowerButton, TheOffBarFills) {
  Rig r;
  r.hold(false, 100);
  r.hold(true, 900);
  EXPECT_EQ(r.b.offPercent(r.t), 0);
  r.hold(true, 2100);
  EXPECT_NEAR(r.b.offPercent(r.t), 50, 2);
  r.hold(true, 3000);
  EXPECT_EQ(r.b.offPercent(r.t), 100);
  r.hold(false, 100);
  EXPECT_EQ(r.b.offPercent(r.t), 0);
}

// Switched on with it, and kept down for as long as the board takes to start.
TEST(PowerButton, ThePressThatStartedTheDeviceSaysNothing) {
  Rig r;
  EXPECT_EQ(r.hold(true, 8000), Events{});
  EXPECT_EQ(r.hold(false, 200), Events{});
  EXPECT_EQ(r.hold(true, 200), Events{ B::PRESS });
  EXPECT_EQ(r.hold(false, 200), Events{ B::SHORT });
}

TEST(PowerButton, BouncesAreOnePress) {
  Rig r;
  r.hold(false, 100);
  Events got;
  for (const int ms : { 10, 10, 20, 10 }) {
    for (const B::Event e : r.hold(true, ms)) got.push_back(e);
    for (const B::Event e : r.hold(false, 10)) got.push_back(e);
  }
  EXPECT_EQ(got, Events{});
  EXPECT_EQ(r.hold(true, 200), Events{ B::PRESS });
  EXPECT_EQ(r.hold(false, 10), Events{});
  EXPECT_EQ(r.hold(true, 200), Events{});
  EXPECT_EQ(r.hold(false, 100), Events{ B::SHORT });
}

// The screen off: the loop sleeps 250 ms at a time, and the pin's edge wakes it once.
TEST(PowerButton, AQuickPressWithTheScreenOff) {
  B b;
  b.update(false, 0);
  b.update(false, 100);
  EXPECT_EQ(b.nap(100, 250), 250u) << "nothing going on: as long as it likes";
  const uint32_t down = 1000, up = 1060;
  Events got;
  for (uint32_t t = down; t < up + 400;) {
    const B::Event e = b.update(t < up, t);
    if (e != B::NONE) got.push_back(e);
    t += b.nap(t, 250);
  }
  EXPECT_EQ(got[0], B::PRESS);
}

// The loop away for a while (a map tile, a save) between two looks.
TEST(PowerButton, AHoldOverASlowLoop) {
  B b;
  b.update(false, 0);
  b.update(false, 100);
  b.update(true, 200);
  EXPECT_EQ(b.update(true, 1500), B::PRESS);
  EXPECT_EQ(b.update(true, 1510), B::MENU);
}

TEST(PowerButton, AcrossTheClockGoingRound) {
  Rig r(0xFFFFFF00u);
  r.hold(false, 100);
  EXPECT_EQ(r.hold(true, 1500), (Events{ B::PRESS, B::MENU }));
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
