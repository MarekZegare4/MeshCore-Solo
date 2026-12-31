#include <gtest/gtest.h>
#include "helpers/ui/FullRefreshPace.h"

namespace {
const uint32_t SETTLE = 300, GAP = 60000, TAKES = 2000;

// The panel as the display's loop drives it: the frame drawn, then a refresh when due.
struct Panel {
  FullRefreshPace pace{SETTLE, GAP};
  uint32_t now = 1000, drawn = 0, on_glass = 0;
  int refreshes = 0;
  void run(uint32_t ms) {
    for (const uint32_t end = now + ms; now < end; now += 20) {
      pace.frame(drawn != on_glass, drawn, now);
      if (!pace.due(now)) continue;
      pace.starting();
      now += TAKES;
      on_glass = drawn;
      pace.shown(now);
      refreshes++;
    }
  }
  void quiet() { for (int i = 0; i < 10; i++) { drawn++; run(GAP + 1000); } refreshes = 0; }   // no key for long
};
}  // namespace

TEST(FullRefreshPace, WhatFollowsAKeyDoesNotWaitForTheGap) {
  Panel p;
  p.quiet();
  p.pace.key(p.now);
  p.drawn = 100;   // the key's frame, with a toast
  p.run(500);
  EXPECT_EQ(p.on_glass, 100u);
  p.drawn = 101;   // the toast gone
  p.run(500);
  EXPECT_EQ(p.on_glass, 101u);
}

TEST(FullRefreshPace, AKeyDoesNotSpendItsRefreshOnTheFrameBeforeIt) {
  Panel p;
  p.quiet();
  p.drawn = 100;   // the clock: waits
  p.run(5000);
  EXPECT_EQ(p.refreshes, 0);
  p.pace.key(p.now);
  EXPECT_FALSE(p.pace.due(p.now));
  p.run(100);
  p.drawn = 101;
  p.run(500);
  EXPECT_EQ(p.on_glass, 101u);
  EXPECT_EQ(p.refreshes, 1);
}

TEST(FullRefreshPace, ARunOfKeysIsOneRefresh) {
  Panel p;
  p.quiet();
  for (int i = 0; i < 5; i++) { p.pace.key(p.now); p.drawn = 200 + i; p.run(150); }
  p.run(500);
  EXPECT_EQ(p.refreshes, 1);
  EXPECT_EQ(p.on_glass, 204u);
}

TEST(FullRefreshPace, AScreenThatKeepsChangingSlowsDown) {
  Panel p;
  p.quiet();
  p.pace.key(p.now);
  for (int s = 0; s < 50; s++) { p.drawn = 300 + s; p.run(1000); }
  EXPECT_EQ(p.refreshes, (int)FullRefreshPace::AFTER_KEY);
}

TEST(FullRefreshPace, AKeyDuringARefreshCounts) {
  Panel p;
  p.quiet();
  p.pace.key(p.now);
  p.pace.starting();
  p.pace.key(p.now + 1000);
  p.pace.shown(p.now += TAKES);
  for (int i = 0; i < FullRefreshPace::AFTER_KEY; i++) { p.drawn = 400 + i; p.run(500); }
  EXPECT_EQ(p.refreshes, (int)FullRefreshPace::AFTER_KEY);
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
