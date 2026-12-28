#include <gtest/gtest.h>
#include <math.h>

// The magnetometer calibration and heading (ui-core/MagCal.h): a synthetic
// cell of known hard / soft iron turned every way, a flat turn that can't be
// fitted, the tracker's real readings against its MATLAB fit, the heading
// with the device tilted.
#include "../../examples/companion_radio/ui-core/Attitude.h"
#include "../../examples/companion_radio/ui-core/MagCal.h"
#include "tracker_acc.h"

using magcal::Vec;

namespace {

struct Rng {
  uint32_t s = 11;
  float u() { s = s * 1103515245u + 12345u; return ((s >> 8) & 0xffff) / 65535.0f; }
  float n() { return (u() + u() + u() + u() - 2) * 1.2f; }   // roughly normal, sd ~1
};

// A field of 50 uT turned every way, seen through soft iron W (symmetric) and
// hard iron h, with noise of `noise` uT.
const float W[3][3] = { { 1.20f, 0.08f, -0.05f }, { 0.08f, 0.85f, 0.04f }, { -0.05f, 0.04f, 1.05f } };
const float H[3] = { -47.0f, 36.5f, -38.9f };   // the tracker's b_mag

Vec distorted(Vec f, Rng& r, float noise) {
  return { W[0][0] * f.x + W[0][1] * f.y + W[0][2] * f.z + H[0] + r.n() * noise,
           W[1][0] * f.x + W[1][1] * f.y + W[1][2] * f.z + H[1] + r.n() * noise,
           W[2][0] * f.x + W[2][1] * f.y + W[2][2] * f.z + H[2] + r.n() * noise };
}

Vec randomDir(Rng& r) {
  while (true) {
    const Vec v = { r.u() * 2 - 1, r.u() * 2 - 1, r.u() * 2 - 1 };
    const float l = sqrtf(v.x * v.x + v.y * v.y + v.z * v.z);
    if (l > 0.1f && l <= 1) return { v.x / l, v.y / l, v.z / l };
  }
}

using magcal::len;

TEST(MagCal, TurnedEveryWayGivesASphere) {
  magcal::Collector c;
  Rng r;
  for (int i = 0; i < 3000 && c.count() < magcal::Collector::N; i++) {
    const Vec d = randomDir(r);
    c.add(distorted({ d.x * 50, d.y * 50, d.z * 50 }, r, 0.3f));
  }
  ASSERT_TRUE(c.ready());
  EXPECT_EQ(magcal::Collector::CELLS, c.coverage());
  magcal::Cal cal;
  float rms = 1;
  ASSERT_TRUE(c.fit(cal, &rms));
  EXPECT_LT(rms, 0.02f);
  for (int i = 0; i < 3; i++) EXPECT_NEAR(H[i], cal.b[i], 0.5f) << "b[" << i << "]";
  // A undoes W up to its scale: A W = k I.
  const float k = 50 / cal.field;
  for (int i = 0; i < 3; i++)
    for (int j = 0; j < 3; j++) {
      float aw = 0;
      for (int l = 0; l < 3; l++) aw += cal.A[i][l] * W[l][j];
      EXPECT_NEAR(i == j ? 1.0f : 0.0f, aw * k, 0.02f) << "AW[" << i << "][" << j << "]";
    }
  // Corrected readings all the field's length.
  for (int i = 0; i < 20; i++) {
    const Vec d = randomDir(r);
    EXPECT_NEAR(cal.field, len(cal.apply(distorted({ d.x * 50, d.y * 50, d.z * 50 }, r, 0))), cal.field * 0.01f);
  }
}

TEST(MagCal, TurnedFlatIsntEnough) {
  magcal::Collector c;
  Rng r;
  for (int i = 0; i < 360; i += 2) {
    const float a = i * 0.0174533f;
    c.add(distorted({ 20 * cosf(a), 20 * sinf(a), 45 }, r, 0.3f));   // on a table, the field dipping
  }
  EXPECT_GT(c.count(), 30);   // plenty, but all round one circle
  EXPECT_LT(c.coverage(), magcal::Collector::MIN_CELLS);
  EXPECT_FALSE(c.ready());
}

// Rocked where it lies, the readings are a patch of the ball: round their own
// middle they fill cells, but there's nothing to fit yet.
TEST(MagCal, RockedInPlaceIsntEnough) {
  magcal::Collector c;
  Rng r;
  for (int i = 0; i < 3000 && c.count() < 200; i++) {
    Vec d = randomDir(r);
    d = { d.x * 0.3f, d.y * 0.3f, 1 + d.z * 0.1f };
    const float l = len(d);
    c.add(distorted({ d.x / l * 50, d.y / l * 50, d.z / l * 50 }, r, 1.5f));
  }
  ASSERT_GE(c.count(), 100);
  EXPECT_FALSE(c.ready()) << c.coverage() << " cells";
  EXPECT_LT(c.percent(), 40);
}

TEST(MagCal, TheMiddleOfEachCellIsInIt) {
  for (int i = 0; i < magcal::Collector::CELLS; i++) EXPECT_EQ(i, magcal::Collector::cellOf(magcal::Collector::middleOf(i)));
}

TEST(MagCal, CloseReadingsAreSkipped) {
  magcal::Collector c;
  Rng r;
  for (int i = 0; i < 100; i++) c.add(distorted({ 50, 0, 0 }, r, 0.05f));   // held still
  EXPECT_LE(c.count(), 2);
}

TEST(MagCal, CellsCoverEachFace) {
  EXPECT_EQ(0 * 9 + 4, magcal::Collector::cellOf({ 1, 0, 0 }));   // +x, the middle
  EXPECT_EQ(1 * 9 + 4, magcal::Collector::cellOf({ -1, 0, 0 }));
  EXPECT_EQ(5 * 9 + 4, magcal::Collector::cellOf({ 0, 0, -1 }));
  EXPECT_EQ(0 * 9 + 8, magcal::Collector::cellOf({ 0.8f, 0.6f, 0.6f }));   // a corner of +x
}

// The tracker's accelerometer readings, against its MATLAB script (the
// constrained Li-Griffiths fit, r = 9.81) run on the same fifth of them. On
// all 1000 it gave the firmware's b_acc (-0.0588, 0.0512, 0.3196), diag A_acc
// (0.9898, 0.9945, 0.9961); this fit on all 1000: (-0.0571, 0.0513, 0.3168),
// (0.9887, 0.9940, 0.9953) -- the difference is the subset, not the method.
TEST(MagCal, TheTrackersReadingsMatchItsMatlabFit) {
  magcal::Collector c;
  c.min_step = 0;
  for (const auto& p : TRACKER_ACC) c.add({ p[0], p[1], p[2] });
  magcal::Cal cal;
  float rms = 1;
  ASSERT_TRUE(c.fit(cal, &rms, true));   // one fit over all, as MATLAB's
  const float b_acc[3] = { -0.0173f, 0.0734f, 0.3066f };
  const float A_acc[3][3] = { { 0.9920f, 0.0036f, 0.0066f }, { 0.0036f, 0.9954f, 0.0017f }, { 0.0066f, 0.0017f, 0.9983f } };
  for (int i = 0; i < 3; i++) EXPECT_NEAR(b_acc[i], cal.b[i], 0.005f) << "b[" << i << "]";
  const float k = 9.81f / cal.field;   // its r, ours the mean radius
  for (int i = 0; i < 3; i++)
    for (int j = 0; j < 3; j++) EXPECT_NEAR(A_acc[i][j], cal.A[i][j] * k, 0.003f) << "A[" << i << "][" << j << "]";
  EXPECT_LT(rms, 0.02f);
}

// North-east-down: the field north and dipping 65 degrees (Poland), gravity down.
TEST(MagHeading, LevelAndTilted) {
  const float dip = 65 * 0.0174533f;
  const Vec m = { 50 * cosf(dip), 0, 50 * sinf(dip) };
  const Vec up = { 0, 0, -9.81f };   // the accelerometer reads up
  EXPECT_NEAR(0, magcal::heading(m, up, { 1, 0, 0 }), 0.1f);
  EXPECT_NEAR(90, magcal::heading(m, up, { 0, 1, 0 }), 0.1f);
  EXPECT_NEAR(270, magcal::heading(m, up, { 0, -1, 0 }), 0.1f);
  EXPECT_NEAR(45, magcal::heading(m, up, { 0.7071f, 0.7071f, 0 }), 0.1f);
  // The device pitched 30 degrees nose up, still facing north: the same heading,
  // where a level-only formula would be thrown by the dip.
  const float t = 30 * 0.0174533f;
  const Vec fwd = { cosf(t), 0, -sinf(t) };
  EXPECT_NEAR(0, magcal::heading(m, up, fwd), 0.1f);
  // Rolled 40 degrees, facing east.
  const float q = 40 * 0.0174533f;
  EXPECT_NEAR(90, magcal::heading(m, up, { 0, cosf(q), sinf(q) }), 0.1f);
  EXPECT_LT(magcal::heading(m, { 0, 0, 0 }, { 1, 0, 0 }), 0);   // no gravity: undefined
}

// A tenth of the readings thrown off (a phone passing by): the second fit,
// without them, finds the field the rest lie on.
// A device in a hand: turned at `rate` (rad/s, its own axes), its gyro read a
// hundred times a second with an error of its own and noise, the accelerometer
// (a hand's jerks in it) and the magnetometer (behind the iron above) every
// 40 ms. The truth is an Attitude too, turned without the errors.
struct Hand {
  magcal::Attitude real, seen;
  Vec bias = { 0.017f, -0.012f, 0.02f };   // 1 deg/s or so
  Vec field = { 20, 0, 45 };
  Rng r;
  Vec acc, mag;
  explicit Hand(Vec up = { 0, 0, -9.81f }) { real.start(up); read(0); seen.start(acc); }
  Vec noise(float k) { return { r.n() * k, r.n() * k, r.n() * k }; }
  void read(float shake) {
    acc = real.toDevice({ 0, 0, -9.81f }) + noise(0.03f + shake);
    mag = distorted(real.toDevice(field), r, 0.3f);
  }
  void step(Vec rate, float shake = 0) {
    for (int i = 0; i < 4; i++) { real.turn(rate, 0.01f); seen.turn(rate + bias + noise(0.0015f), 0.01f); }
    read(shake);
    seen.level(acc, 0.04f);
  }
  // Between where the two put something in the world, degrees.
  float apart(Vec w) const {
    const Vec a = real.toDevice(w), b = seen.toDevice(w);
    return atan2f(len(cross(a, b)), dot(a, b)) * 57.29578f;
  }
};
Vec turning(float t) { return { 1.3f * sinf(t * 0.7f), 1.1f * cosf(t * 0.9f), 0.9f * sinf(t * 0.4f + 1) }; }

TEST(Attitude, StartsAsItLies) {
  Rng r;
  for (int i = 0; i < 200; i++) {
    const Vec up = randomDir(r);
    magcal::Attitude a;
    a.start(up * 9.81f);
    const Vec w = a.toWorld(up);
    EXPECT_NEAR(w.x, 0, 2e-3); EXPECT_NEAR(w.y, 0, 2e-3); EXPECT_NEAR(w.z, -1, 2e-3);
    float h;
    if (fabsf(up.x) < 0.9f) { ASSERT_TRUE(a.heading(h)); EXPECT_NEAR(h, 0, 1e-2); }
  }
}

TEST(Attitude, LyingStillItLearnsTheGyrosError) {
  Hand h;
  for (int i = 0; i < 50; i++) h.step({ 0, 0, 0 });
  EXPECT_LT(len(h.seen.bias() - h.bias), 0.002f);
}

TEST(Attitude, UpStaysUpInAHand) {
  Hand h;
  for (int i = 0; i < 1500; i++) {   // a minute, never still
    h.step(turning(i * 0.04f), 0.6f);
    if (i > 50) ASSERT_LT(h.apart({ 0, 0, -1 }), 4) << i;
  }
}

TEST(Attitude, TurnsItMissedAreCaughtUpWith) {
  Hand h;
  for (int i = 0; i < 50; i++) h.step({ 0, 0, 0 });
  const Vec err = h.seen.bias();
  h.real.turn({ 0.9f, 1.1f, 0 }, 1);   // 80 degrees, and the gyro said nothing
  for (int i = 0; i < 75; i++) h.step({ 0, 0, 0 }, 0.1f);   // 3 s
  EXPECT_LT(h.apart({ 0, 0, -1 }), 10);
  EXPECT_LT(len(h.seen.bias() - err), 0.01f);
}

TEST(Attitude, HeadingFollowsAndIsSteady) {
  Hand h;
  auto along = [&] { return h.real.toDevice(h.field) + h.noise(0.3f); };   // calibrated: the field as it is
  h.seen.north(along(), 0, 0);
  auto err = [&] {
    float a, b;
    h.real.heading(a); h.seen.heading(b);
    return remainderf(b - a, 6.2831853f) * 57.29578f;
  };
  for (int i = 0; i < 100; i++) { h.step({ 0, 0, 0 }, 0.3f); h.seen.north(along(), 0.04f, 1); }
  float lo = 999, hi = -999;
  for (int i = 0; i < 250; i++) {    // held, the hand trembling
    h.step({ 0, 0, 0 }, 0.3f);
    h.seen.north(along(), 0.04f, 1);
    lo = fminf(lo, err()); hi = fmaxf(hi, err());
  }
  EXPECT_LT(hi - lo, 1.0f);
  EXPECT_LT(fabsf(lo + hi) / 2, 1.0f);
  for (int i = 0; i < 25; i++) {     // a quarter turn in a second: no lag
    h.step({ 0, 0, 1.57f }, 0.3f);
    h.seen.north(along(), 0.04f, 1);
    EXPECT_LT(fabsf(err()), 3.0f);
  }
}

// From the first reading the ball lies as the device does, and the reading is
// under the pen; a few tens of degrees on, its middle is known.
TEST(Centre, KnownFromSomeTurns) {
  for (int start = 0; start < 6; start++) {
    Rng r;
    for (int k = 0; k <= start; k++) randomDir(r);
    Hand h(randomDir(r) * 9.81f);
    magcal::Centre c;
    c.start({ 25, 0, 43 });
    c.add(h.seen, h.mag);
    auto pen = [&] {   // between the field as the attitude has it and the newest reading's dot, degrees
      const Vec a = h.seen.toDevice(c.field()), b = h.mag - c.middle();
      return atan2f(len(cross(a, b)), dot(a, b)) * 57.29578f;
    };
    EXPECT_LT(pen(), 0.5f);
    Vec last = h.mag;
    float worst = 0;
    for (int i = 1; i <= 1000; i++) {
      h.step(turning(i * 0.04f + start), 0.3f);
      if (c.known() > 0.5f) h.seen.north(h.mag - c.middle(), 0.04f, 4, atan2f(c.field().y, c.field().x));
      if (len(h.mag - last) < 3) continue;
      last = h.mag;
      c.add(h.seen, h.mag);
      worst = fmaxf(worst, pen());
      const Vec off = c.middle() - Vec{ H[0], H[1], H[2] };
      if (i > 125) ASSERT_LT(len(off), 12) << start << " after " << i;      // 5 s; the ball is 50
      if (i > 500) ASSERT_LT(len(off), 5) << start << " after " << i;
    }
    EXPECT_LT(worst, 20) << start;     // soft iron of a fifth: a dot may stray that far
    EXPECT_GT(c.known(), 0.8f);
  }
}

TEST(MagCal, OutliersAreLeftOut) {
  magcal::Collector c;
  Rng r;
  int i = 0;
  while (c.count() < magcal::Collector::N && i < 4000) {
    const Vec d = randomDir(r);
    Vec v = distorted({ d.x * 50, d.y * 50, d.z * 50 }, r, 0.3f);
    if (i++ % 10 == 0) { v.x += 15; v.y -= 10; }
    c.add(v);
  }
  magcal::Cal once, twice;
  float rms_once, rms_twice;
  ASSERT_TRUE(c.fit(once, &rms_once, true));
  ASSERT_TRUE(c.fit(twice, &rms_twice));
  EXPECT_LT(rms_twice, rms_once / 2);
  EXPECT_LT(rms_twice, 0.02f);
  for (int k = 0; k < 3; k++) EXPECT_NEAR(H[k], twice.b[k], 1.0f) << "b[" << k << "]";
}

}  // namespace

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
