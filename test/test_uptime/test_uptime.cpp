// uptimeMillis() and the clock kept on it (helpers/Uptime.h, ArduinoHelpers.h):
// time added up across a millis() wrap stays right. On the nRF52 the wrap
// came at 48.5 days and the clock jumped 28 h ahead (upstream #3565); here
// the portable path, millis() wrapping at 2^32, under the mock clock.
#include <gtest/gtest.h>
#include <helpers/ArduinoHelpers.h>

TEST(Uptime, CountsPastTheMillisWrap) {
  g_mock_millis = 0xFFFFF000u;              // 4096 ms before the wrap
  const uint64_t t0 = uptimeMillis();
  g_mock_millis += 4096 + 1000;             // 1 s past it
  EXPECT_EQ(uptimeMillis() - t0, 5096u);
  g_mock_millis += 0x80000000u;             // a long way on, seen once
  EXPECT_EQ(uptimeMillis() - t0, 5096u + 0x80000000ull);
}

TEST(Uptime, ClockAcrossTheWrapKeepsTime) {
  g_mock_millis = 0xFFFFF000u - 30000;
  VolatileRTCClock clock;
  clock.setCurrentTime(1765500000);
  for (int s = 0; s < 120; s++) {            // two minutes, ticked every second as the loop does
    g_mock_millis += 1000;
    clock.tick();
  }
  EXPECT_EQ(clock.getCurrentTime(), 1765500000u + 120);
  g_mock_millis += 3600 * 1000;              // an hour more, untouched in between
  clock.tick();
  EXPECT_EQ(clock.getCurrentTime(), 1765500000u + 120 + 3600);
}

TEST(Uptime, SetAgainStartsFromThen) {
  VolatileRTCClock clock;
  clock.setCurrentTime(1000);
  g_mock_millis += 2500;
  EXPECT_EQ(clock.getCurrentTime(), 1002u);
  clock.setCurrentTime(5000);
  EXPECT_EQ(clock.getCurrentTime(), 5000u);
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
