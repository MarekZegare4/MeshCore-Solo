#include <gtest/gtest.h>

// The sensors' last day and the pressure's trend (ui-core/SensorLog.h).
#include "../../examples/companion_radio/ui-core/SensorLog.h"

namespace {

using Log = uicore::SensorLog;

struct Day {
  Log log;
  unsigned long now = Log::FIRST_MS;
  void add(float t, float p = NAN, float h = NAN) { log.tick(now, t, p, h); now += Log::INTERVAL_MS; }
  std::string trend() const { char b[40]; log.trendText(b, sizeof(b)); return b; }
};

TEST(SensorLog, ASampleEveryQuarterOfAnHourForADay) {
  Log log;
  EXPECT_FALSE(log.due(0)) << "the sensors are only starting";
  log.tick(0, 20, 1000, 50);
  EXPECT_EQ(log.present(), 0);
  Day r;
  for (int i = 0; i < 100; i++) {
    r.add(i, 1000, 50);
    EXPECT_FALSE(r.log.due(r.now - 1));
    EXPECT_TRUE(r.log.due(r.now));
  }
  EXPECT_EQ(r.log.h[Log::TEMP].n, (int)Log::N);
  EXPECT_EQ(r.log.h[Log::TEMP].at(0), 40);        // the first 4 gone
  EXPECT_EQ(r.log.spanMinutes(Log::TEMP), 95u * 15);
}

TEST(SensorLog, OnlyWhatThereIsASensorFor) {
  Day r;
  r.add(21.34f);
  EXPECT_EQ(r.log.present(), 1);
  EXPECT_EQ(r.log.h[Log::TEMP].at(0), 213);
  EXPECT_EQ(r.trend(), "after 3 h");
}

TEST(SensorLog, AMissedReadingIsBridgedAGoneSensorIsNot) {
  Day r;
  r.add(20, 1000);
  r.add(20, NAN);
  EXPECT_EQ(r.log.h[Log::PRES].n, 2);
  r.add(20, 1001);
  r.add(20, NAN);
  EXPECT_EQ(r.log.h[Log::PRES].n, 4) << "once at a time";
  r.add(20, NAN);
  EXPECT_EQ(r.log.present(), 1);
  r.add(20, 1002);
  EXPECT_EQ(r.log.h[Log::PRES].n, 1) << "from the start";
}

TEST(SensorLog, TheTrendOverThreeHours) {
  const struct { float per_3h; const char* text; } T[] = {
    { 0, "steady, +0.0 hPa" }, { -0.9f, "steady, -0.9 hPa" }, { -1.2f, "falling, -1.2 hPa" }, { -6, "falling fast, -6.0 hPa" },
    { 2.4f, "rising, +2.4 hPa" }, { 4.8f, "rising fast, +4.8 hPa" },
  };
  for (const auto& t : T) {
    Day r;
    for (int i = 0; i < 12; i++) r.add(20, 1010 + t.per_3h * i / 12);
    EXPECT_EQ(r.trend(), "after 3 h");
    r.add(20, 1010 + t.per_3h);
    EXPECT_EQ(r.trend(), t.text);
  }
}

// 100 m up in a quarter of an hour is 12 hPa: no storm.
TEST(SensorLog, AHillIsNoWeather) {
  Day r;
  for (int i = 0; i < 20; i++) r.add(20, 1010);
  r.add(20, 998);
  EXPECT_EQ(r.trend(), "height changed");
  for (int i = 0; i < 11; i++) r.add(20, 998);
  EXPECT_EQ(r.trend(), "height changed");
  r.add(20, 998);
  EXPECT_EQ(r.trend(), "steady, +0.0 hPa");
}

TEST(SensorLog, InTheUnitsShown) {
  Day r;
  r.add(-10, 1013.2f, 41);
  r.add(25, 1008, 60);
  int lo, hi;
  r.log.range(Log::TEMP, false, lo, hi);
  EXPECT_EQ(lo, -100); EXPECT_EQ(hi, 250);
  r.log.range(Log::TEMP, true, lo, hi);
  EXPECT_EQ(lo, 140); EXPECT_EQ(hi, 770);
  r.log.range(Log::PRES, true, lo, hi);
  EXPECT_EQ(lo, 10080); EXPECT_EQ(hi, 10132);
  char v[12];
  Log::valueText(Log::TEMP, -100, v, sizeof(v)); EXPECT_STREQ(v, "-10.0");
  Log::valueText(Log::PRES, 10132, v, sizeof(v)); EXPECT_STREQ(v, "1013");
}

}  // namespace

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
