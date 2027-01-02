#include <gtest/gtest.h>

// The battery since boot (ui-core/BattLog.h): the log keeps the whole time
// in N slots by merging pairs, and the estimate only reads the time on
// battery since the last unplug.
#include "../../examples/companion_radio/ui-core/BattLog.h"

namespace {

using Log = uicore::BattLog<8, 60000UL>;

TEST(BattLog, FillsThenMergesPairsAndDoublesTheInterval) {
  Log log;
  unsigned long now = 1000;
  for (int i = 0; i < 8; i++) { log.tick(now, 4000 - i * 10, false); now += 60000; }
  EXPECT_EQ(log.mv.n, 8);
  EXPECT_EQ(log.interval_ms, 60000UL);
  EXPECT_EQ(log.spanMinutes(), 7u);
  log.tick(now, 3900, false);
  EXPECT_EQ(log.mv.n, 5);                  // 4 merged + the new one
  EXPECT_EQ(log.interval_ms, 120000UL);
  EXPECT_EQ(log.mv.at(0), (4000 + 3990) / 2);
  EXPECT_EQ(log.mv.at(4), 3900);
}

TEST(BattLog, WaitsForTheInterval) {
  Log log;
  log.tick(1000, 4000, false);
  log.tick(2000, 3990, false);   // too soon
  EXPECT_EQ(log.mv.n, 1);
  log.tick(61000, 3990, false);
  EXPECT_EQ(log.mv.n, 2);
}

TEST(BattLog, MergedPairOnPowerIfEitherWas) {
  Log log;
  unsigned long now = 0;
  for (int i = 0; i < 8; i++) { log.tick(now, 4000, i == 1); now += 60000; }
  log.tick(now, 4000, false);
  EXPECT_TRUE(log.ext[0]);
  EXPECT_FALSE(log.ext[1]);
}

TEST(BattLog, NoEstimateOnPowerOrTooSoon) {
  uicore::BattLog<64> log;
  unsigned long now = 0;
  for (int i = 0; i < 10; i++) { log.tick(now, 4000, true); now += log.interval_ms; }
  EXPECT_TRUE(log.estimate(0).charging);
  for (int i = 0; i < 10; i++) { log.tick(now, 3990 - i, false); now += log.interval_ms; }
  auto e = log.estimate(0);
  EXPECT_FALSE(e.charging);
  EXPECT_FALSE(e.ok);   // 9 minutes on battery
}

TEST(BattLog, EstimateFromTheDrainSinceUnplugged) {
  uicore::BattLog<64> log;
  unsigned long now = 0;
  for (int m = 0; m < 20; m++) { log.tick(now, 4150, true); now += 60000; }   // charging: left out
  // Two hours on battery, 50 % -> 40 % on the built-in curve, a reading a
  // minute (the log takes what its interval asks for).
  for (int m = 0; m <= 120; m++) {
    const int pct = 50 - 10 * m / 120;
    int mv = 3000;
    while (battery::percent(mv, 0) < pct) mv++;
    log.tick(now, mv, false);
    now += 60000;
  }
  auto e = log.estimate(0);
  ASSERT_TRUE(e.ok);
  EXPECT_NEAR(e.pct_per_h_x10 / 10.0, 5.0, 1.0);    // ~5 %/h
  EXPECT_NEAR(e.minutes_left / 60.0, 8.0, 1.5);     // ~40 % left at 5 %/h
}

// A level rising on battery (it recovers after an unplug) is a negative rate,
// rounded to the nearest tenth like a falling one -- not cut towards zero.
TEST(BattLog, RisingLevelIsANegativeRate) {
  uicore::BattLog<64> log;
  unsigned long now = 0;
  for (int m = 0; m <= 120; m++) {
    const int pct = 40 + 10 * m / 120;
    int mv = 3000;
    while (battery::percent(mv, 0) < pct) mv++;
    log.tick(now, mv, false);
    now += 60000;
  }
  auto e = log.estimate(0);
  ASSERT_TRUE(e.ok);
  EXPECT_NEAR(e.pct_per_h_x10 / 10.0, -5.0, 1.0);
  EXPECT_EQ(e.minutes_left, 0u);   // no drain, no time left to give
}

TEST(StatusHistory, SkipsUnreadyBatteryWithoutBlockingOtherSeries) {
  uicore::StatusHistory<8, 60000UL> h;
  h.tick(1000, -110, 0, 5, 4.0f);
  EXPECT_EQ(h.batt.n, 0);
  EXPECT_EQ(h.noise.n, 1);
  EXPECT_EQ(h.traffic.n, 1);
  EXPECT_EQ(h.snr.n, 1);

  h.tick(61000, -111, -1, 7, 3.5f);
  EXPECT_EQ(h.batt.n, 0);
  EXPECT_EQ(h.noise.n, 2);
  EXPECT_EQ(h.traffic.n, 2);
  EXPECT_EQ(h.snr.n, 2);

  // As soon as the battery settles mid-interval, due(..., true) triggers a
  // single seed push without disturbing noise/traffic or the next interval.
  EXPECT_FALSE(h.due(90000, 7, false));
  EXPECT_TRUE(h.due(90000, 7, true));
  h.tick(90000, -109, 4035, 7, 5.0f);
  EXPECT_EQ(h.noise.n, 2);
  EXPECT_EQ(h.batt.n, 1);
  EXPECT_EQ(h.batt.at(0), 4035);
  EXPECT_FALSE(h.due(91000, 7, true));

  h.tick(121000, -109, 4040, 8, 5.0f);
  ASSERT_EQ(h.batt.n, 2);
  EXPECT_EQ(h.batt.at(1), 4040);
}

TEST(BattLog, SettledGuardSkipsColdBootRcRamp) {
  battery::Smooth smooth;
  uicore::BattLog<64, 60000UL> log;
  const uint16_t ramp[] = { 1070, 3220, 3810, 3980, 4020, 4035, 4040 };
  unsigned long now = 1000;
  for (uint16_t raw : ramp) {
    const uint16_t mv = smooth.add(raw);
    if (smooth.settled() && log.due(now)) log.tick(now, mv, false);
    now += 8000;
  }
  ASSERT_EQ(log.mv.n, 1);
  EXPECT_GE(log.mv.at(0), 4000);
}

TEST(BattLog, SpanText) {
  char b[16];
  uicore::spanText(45, b, sizeof(b)); EXPECT_STREQ(b, "45 min");
  uicore::spanText(13 * 60 + 10, b, sizeof(b)); EXPECT_STREQ(b, "13 h");
  uicore::spanText(2 * 1440 + 4 * 60, b, sizeof(b)); EXPECT_STREQ(b, "2 d 4 h");
}

}  // namespace

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
