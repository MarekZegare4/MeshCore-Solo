#include <gtest/gtest.h>
#include <random>

// The altitude from a barometer put right by the GPS (ui-core/BaroAltitude.h).
#include "../../examples/companion_radio/ui-core/BaroAltitude.h"

namespace {

// The pressure `m` up when the sea's is `sea`.
float hpaAt(float m, float sea) { return sea * powf(1 - m / 44330.0f, 1 / 0.1903f); }

struct Walk {
  BaroAltitude b;
  uint32_t ms = 1000;
  float sea = 1003, hpa = 0;
  std::mt19937 rnd{ 7 };
  float drift = 0;   // the GPS's error wanders slowly
  void second(float m, float gps_err = 0) { hpa = hpaAt(m, sea); b.fix(m + gps_err, hpa, ms); ms += 1000; }
  float noise() {
    drift = 0.98f * drift + std::normal_distribution<float>(0, 1.6f)(rnd);   // about 8 m either way
    return drift;
  }
  float now() { float m = NAN; b.altitude(hpa, m); return m; }
};

TEST(BaroAltitude, NothingUntilSettled) {
  Walk w;
  for (uint32_t i = 0; i < BaroAltitude::SETTLED - 1; i++) w.second(200);
  EXPECT_FALSE(w.b.settled());
  EXPECT_EQ(w.b.offset(), 0);
  EXPECT_TRUE(std::isnan(w.now()));
  w.second(200);
  EXPECT_NEAR(w.now(), 200, 0.5f);
}

TEST(BaroAltitude, SteadierThanTheGpsOnAClimb) {
  Walk w;
  float m = 850, worst = 0, step = 0, last = NAN;
  for (int i = 0; i < 2 * 3600; i++) {
    if (i > 900) m += 500 / 3600.0f;   // 500 m an hour
    w.second(m, w.noise());
    if (i < 900) continue;
    worst = fmaxf(worst, fabsf(w.now() - m));
    if (!std::isnan(last)) step = fmaxf(step, fabsf(w.now() - last));
    last = w.now();
  }
  EXPECT_LT(worst, 6);
  EXPECT_LT(step, 0.4f) << "metre by metre, no jumps";
}

TEST(BaroAltitude, TheWeatherDoesNotMoveIt) {
  Walk w;
  for (int i = 0; i < 6 * 3600; i++) {
    w.sea -= 1.0f / 3600;   // a hectopascal an hour, 8 m
    w.second(120);
  }
  EXPECT_NEAR(w.now(), 120, 3);
}

TEST(BaroAltitude, ABadFixIsLeftOutALastingOneIsNot) {
  Walk w;
  for (int i = 0; i < 600; i++) w.second(300);
  for (int i = 0; i < 40; i++) w.second(300, 400);
  EXPECT_NEAR(w.now(), 300, 1);
  for (int i = 0; i < 600; i++) w.second(300);
  for (int i = 0; i < 120; i++) w.second(300, 400);
  EXPECT_NEAR(w.now(), 700, 1);
}

TEST(BaroAltitude, PutRightQuicklyAfterAPause) {
  Walk w;
  for (int i = 0; i < 1000; i++) w.second(300);
  w.ms += 5 * 3600 * 1000;
  w.sea += 3;   // 25 m by the weather
  w.second(300);
  EXPECT_NEAR(w.now(), 300, 30) << "still the old, better than none";
  for (int i = 0; i < 180; i++) w.second(300);
  EXPECT_NEAR(w.now(), 300, 6);
}

TEST(BaroAltitude, TheClockTurnsRound) {
  Walk w;
  w.ms = UINT32_MAX - 20000;
  for (int i = 0; i < 60; i++) w.second(50);
  EXPECT_NEAR(w.now(), 50, 0.5f);
}

}  // namespace

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
