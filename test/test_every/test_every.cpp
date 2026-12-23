// "Every so often" (ui-core/Every.h): work left alone for weeks is due, not
// asleep for another 24.9 days (U14), and a millis() wrap changes nothing.
#include <gtest/gtest.h>
#include <helpers/ArduinoHelpers.h>
#include "../../examples/companion_radio/ui-core/Every.h"

TEST(Every, DueOnceAPeriod) {
  g_mock_millis = 5000;
  Every e;
  EXPECT_TRUE(e.due(1000));   // the first time at once
  EXPECT_FALSE(e.due(1000));
  g_mock_millis += 999;
  EXPECT_FALSE(e.due(1000));
  g_mock_millis += 1;
  EXPECT_TRUE(e.due(1000));
  e.now();
  EXPECT_TRUE(e.due(1000));
}

TEST(Every, NeverUsedIsDueWheneverAsked) {
  for (uint32_t up : { 0u, 1u, 0x7FFFFFFFu, 0x80000001u, 0xFFFFFFFFu }) {
    g_mock_millis = up;
    Every e;
    EXPECT_FALSE(e.waiting()) << up;
  }
}

TEST(Every, LeftAloneForWeeks) {
  g_mock_millis = 1000;
  Every e;
  e.due(1000);
  g_mock_millis += 0x80000000u + 5000;   // 24.9 days: where (int32_t)(millis() - next) turned round
  EXPECT_TRUE(e.due(1000));
}

TEST(Every, OverTheWrap) {
  g_mock_millis = 0xFFFFFF00u;
  Every e;
  e.in(1000);
  g_mock_millis += 999;
  EXPECT_TRUE(e.waiting());
  g_mock_millis += 1;
  EXPECT_FALSE(e.waiting());
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
