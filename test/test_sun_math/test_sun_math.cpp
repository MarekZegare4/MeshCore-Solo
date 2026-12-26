#include <gtest/gtest.h>

// The sun's day at a place (ui-core/SunMath.h), against published almanac times.
#include "../../examples/companion_radio/ui-core/SunMath.h"

using sunmath::Day;

namespace {
uint32_t noonUtc(int y, int m, int d, int tz_min) {   // noon on a clock tz_min ahead
  struct tm t = {};
  t.tm_year = y - 1900; t.tm_mon = m - 1; t.tm_mday = d; t.tm_hour = 12;
  return (uint32_t)timegm(&t) - tz_min * 60;
}
Day at(int y, int m, int d, double lat, double lon, int tz_min) {
  return sunmath::day(noonUtc(y, m, d, tz_min), (int32_t)(lat * 1e6), (int32_t)(lon * 1e6), tz_min);
}
int hm(int h, int m) { return h * 60 + m; }
}  // namespace

TEST(SunMath, AgreesWithTheAlmanac) {
  struct { int y, m, d; double lat, lon; int tz, rise, set; } K[] = {
    { 2026,  6, 21,  51.507,  -0.128,   60, hm(4, 43), hm(21, 21) },   // London
    { 2026, 12, 21,  51.507,  -0.128,    0, hm(8, 4),  hm(15, 53) },
    { 2026,  3, 20,  40.713, -74.006, -240, hm(6, 59), hm(19, 8) },    // New York, the equinox
    { 2026, 12, 21, -33.869, 151.209,  660, hm(5, 41), hm(20, 5) },    // Sydney, midsummer
    { 2026,  6, 21,  52.230,  21.012,  120, hm(4, 14), hm(21, 1) },    // Warsaw
    { 2026, 12, 22,  52.230,  21.012,   60, hm(7, 43), hm(15, 25) },
  };
  for (const auto& k : K) {
    const Day s = at(k.y, k.m, k.d, k.lat, k.lon, k.tz);
    ASSERT_EQ(s.kind, Day::NORMAL);
    EXPECT_NEAR(s.rise, k.rise, 1.5) << k.lat << " " << k.m;
    EXPECT_NEAR(s.set, k.set, 1.5) << k.lat << " " << k.m;
    EXPECT_TRUE(s.twilight);
    EXPECT_LT(s.dawn, s.rise);
    EXPECT_GT(s.dusk, s.set);
  }
}

TEST(SunMath, TheFarNorth) {
  EXPECT_EQ(at(2026, 6, 21, 69.65, 18.96, 120).kind, Day::ALWAYS_UP);     // Tromso
  EXPECT_FALSE(at(2026, 6, 21, 69.65, 18.96, 120).twilight);
  const Day w = at(2026, 12, 21, 69.65, 18.96, 60);
  EXPECT_EQ(w.kind, Day::ALWAYS_DOWN);
  EXPECT_TRUE(w.twilight);                                                // a few grey hours
  EXPECT_EQ(w.length(), 0);
  EXPECT_FALSE(at(2026, 12, 21, 80, 18.96, 60).twilight);
  const Day h = at(2026, 6, 21, 60.17, 24.94, 180);                       // Helsinki: it sets, and stays light
  EXPECT_EQ(h.kind, Day::NORMAL);
  EXPECT_EQ(at(2026, 6, 21, 65.0, 25.5, 180).twilight, false);            // Oulu: no dark at all
  for (double lat : { 90.0, -90.0 }) {
    const Day p = at(2026, 6, 21, lat, 0, 0);
    EXPECT_EQ(p.kind, lat > 0 ? Day::ALWAYS_UP : Day::ALWAYS_DOWN);
    EXPECT_FALSE(isnan(p.elevation(0)));
  }
}

// Every day of a year at every latitude: times in order, the curve on the screen.
TEST(SunMath, HoldsEverywhere) {
  for (int lat = -90; lat <= 90; lat += 5)
    for (int lon = -180; lon <= 180; lon += 60)
      for (int d = 0; d < 366; d += 3) {
        const int tz = lon * 4;
        const Day s = sunmath::day(noonUtc(2028, 1, 1, tz) + d * 86400u, lat * 1000000, lon * 1000000, tz);
        ASSERT_NEAR(s.noon, 720, 18);
        if (s.kind == Day::NORMAL) {
          ASSERT_LT(s.rise, s.noon); ASSERT_GT(s.set, s.noon);
          ASSERT_GE(s.length(), 0); ASSERT_LE(s.length(), 1440);
          if (abs(lat) <= 65) { ASSERT_NEAR(s.elevation(s.rise), sunmath::HORIZON, 0.4) << lat << " " << d; }
        }
        const sunmath::Curve c(s);
        for (int m = 0; m <= 1440; m += 60) { ASSERT_GE(c.y(m), -0.001f) << lat << " " << d; ASSERT_LE(c.y(m), 1.001f) << lat << " " << d; }
      }
}

TEST(SunMath, TheClock) {
  char b[8];
  sunmath::clock(b, sizeof(b), 462.4f, false); EXPECT_STREQ(b, "07:42");
  sunmath::clock(b, sizeof(b), 925, true);     EXPECT_STREQ(b, "3:25");
  sunmath::clock(b, sizeof(b), -30, false);    EXPECT_STREQ(b, "23:30");   // a zone far from the place's
  sunmath::clock(b, sizeof(b), 1439.8f, false); EXPECT_STREQ(b, "00:00");
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
