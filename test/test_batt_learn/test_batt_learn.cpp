#include <gtest/gtest.h>
#include <math.h>

// Learning the battery curve (ui-core/BattLearn.h) from a synthetic cell: a
// known open-circuit curve, a day/night load with the screen on now and then
// (its load pulls the voltage down), ADC noise, the frontends' 8 s smoothed
// reading.
#define BATT_LEARN_TEST
#include "../../examples/companion_radio/ui-core/BattLearn.h"
#include "../../examples/companion_radio/ui-core/Battery.h"

namespace {

const float QT[]  = { 0, .1f, .2f, .3f, .4f, .5f, .6f, .7f, .8f, .9f, 1 };
const float OCV[] = { 3380, 3680, 3715, 3745, 3778, 3815, 3855, 3915, 3985, 4055, 4180 };
float ocv(float q) {
  if (q <= 0) return OCV[0];
  for (int i = 1; i < 11; i++)
    if (q <= QT[i]) return OCV[i - 1] + (OCV[i] - OCV[i - 1]) * (q - QT[i - 1]) / (QT[i] - QT[i - 1]);
  return OCV[10];
}

struct Cell {
  uint32_t seed = 7;
  float rnd() { seed = seed * 1103515245u + 12345u; return ((seed >> 8) & 0xffff) / 65535.0f; }
};

const int LOW = 3400;

// A run from charge q0 down to the shutdown; `usb_at_h` > 0 plugs it in that
// many hours in, for a minute. Returns finish()'s answer.
bool run(battlearn::Learner& L, float q0, const uint16_t* old, uint8_t runs, uint16_t* out,
         float usb_at_h = 0, float stop_h = 0, uint32_t seed = 7) {
  Cell c; c.seed = seed;
  uint32_t t = 0;
  for (int i = 0; i < 10; i++) { L.tick(t, 4200, true, true); t += 8000; }
  float q = q0;
  uint16_t ema = 0;
  bool scr = false;
  uint32_t scr_until = 0;
  while (true) {
    const float h = t / 3.6e6f, hod = fmodf(h + 8, 24);
    const bool day = hod > 8 && hod < 23;
    if (t >= scr_until) { scr = day && c.rnd() < 0.2f; scr_until = t + 60000; }
    const float I = scr ? 70 : (day ? 22 : 15);   // mA
    q -= I * 8 / 3600.0f / 1500;                  // a 1500 mAh cell
    const float v = ocv(q) - I * 0.6f + (c.rnd() - 0.5f) * 30;
    ema = ema ? (uint16_t)((ema * 4 + (uint16_t)v) / 5) : (uint16_t)v;
    const bool usb = usb_at_h > 0 && h >= usb_at_h && h < usb_at_h + 0.02f;
    L.tick(t, ema, usb, scr);
    if (stop_h > 0 && h >= stop_h) return L.finish(t, LOW, old, runs, out);
    if (ema < LOW) return L.finish(t, LOW, old, runs, out);
    t += 8000;
  }
}

// The cell's own curve at the device: 0 % where the shutdown is.
void truth(uint16_t* c) {
  float qc = 0;
  while (ocv(qc) - 11 < LOW) qc += 0.0005f;
  c[0] = LOW;
  for (int k = 1; k < 11; k++) c[k] = (uint16_t)(ocv(qc + (1 - qc) * k / 10.0f) - 11);
}

const uint16_t LIPO[11] = { 3200, 3440, 3560, 3640, 3680, 3720, 3760, 3790, 3910, 4050, 4170 };

TEST(BattLearn, AFullRunGivesTheCellsCurve) {
  battlearn::Learner L;
  battery::useCurve(LIPO);
  uint16_t out[11], want[11];
  ASSERT_TRUE(run(L, 1.0f, LIPO, 0, out));
  truth(want);
  EXPECT_EQ(out[0], LOW);
  // Within ~60 mV: the load isn't even (screen in the day, none at night) but
  // the run is read as if it were, which moves the steep upper points most.
  for (int k = 1; k < 10; k++) EXPECT_NEAR(out[k], want[k], 60) << "point " << k * 10 << " %";
  EXPECT_TRUE(battery::validCurve(out));
  EXPECT_TRUE(L.lastFull());
  EXPECT_EQ(L.state(), battlearn::WAITING);   // ready for the next one
}

TEST(BattLearn, APartialRunKeepsThePointsAboveItsStart) {
  battlearn::Learner L;
  battery::useCurve(LIPO);
  uint16_t out[11];
  ASSERT_TRUE(run(L, 0.85f, LIPO, 0, out));
  EXPECT_FALSE(L.lastFull());
  EXPECT_EQ(out[10], LIPO[10]);
  EXPECT_TRUE(battery::validCurve(out));
}

TEST(BattLearn, TooLowAStartDoesntCount) {
  battlearn::Learner L;
  battery::useCurve(LIPO);
  uint16_t out[11] = {};
  EXPECT_FALSE(run(L, 0.55f, LIPO, 0, out));
  EXPECT_EQ(out[5], 0);
}

TEST(BattLearn, PluggingInOnTheWayBreaksTheRun) {
  battlearn::Learner L;
  battery::useCurve(LIPO);
  uint16_t out[11] = {};
  // Plugged in for a minute 40 h in: what follows is a run of its own,
  // starting far too low.
  EXPECT_FALSE(run(L, 1.0f, LIPO, 0, out, 40));
}

TEST(BattLearn, TooShortARunDoesntCount) {
  battlearn::Learner L;
  battery::useCurve(LIPO);
  uint16_t out[11] = {};
  EXPECT_FALSE(run(L, 1.0f, LIPO, 0, out, 0, 5));   // "shut down" 5 h in
}

TEST(BattLearn, LaterRunsAreAveragedIn) {
  battlearn::Learner L;
  battery::useCurve(LIPO);
  uint16_t first[11], second[11];
  ASSERT_TRUE(run(L, 1.0f, LIPO, 0, first));
  // A second run against an odd old curve: halfway between the two.
  uint16_t odd[11];
  for (int k = 0; k < 11; k++) odd[k] = first[k] + 100;
  odd[0] = LOW;
  battery::useCurve(odd);
  ASSERT_TRUE(run(L, 1.0f, odd, 1, second, 0, 0, 9));
  for (int k = 2; k < 10; k++) EXPECT_NEAR(second[k], first[k] + 50, 30) << "point " << k * 10 << " %";
}

TEST(BattLearn, ATooShortRunIsTold) {
  battlearn::Learner L;
  battery::useCurve(LIPO);
  uint16_t out[11] = {};
  EXPECT_FALSE(run(L, 1.0f, LIPO, 0, out, 0, 5));
  EXPECT_TRUE(L.lastTooShort());
  EXPECT_EQ(L.state(), battlearn::WAITING);
  ASSERT_TRUE(run(L, 1.0f, LIPO, 0, out));
  EXPECT_FALSE(L.lastTooShort());
}

// The same cell step by step, the run kept as a frontend keeps it on flash
// (UiCore::battLearnTick): a record each time one is due.
struct Drain {
  battlearn::Learner* L;
  Cell c;
  uint32_t t = 0;      // the device's millis(), from 0 again after a restart
  uint32_t shift = 0;  // the cell's own time = t + shift (its day goes on)
  float q;
  uint16_t ema = 0;
  bool scr = false;
  uint32_t scr_until = 0;
  battlearn::Learner::Saved rec{};
  int saves = 0;
  Drain(battlearn::Learner& l, float q0) : L(&l), q(q0) {
    for (int i = 0; i < 10; i++) { L->tick(t, 4200, true, true); t += 8000; }
  }
  void step() {
    const float h = (t + shift) / 3.6e6f, hod = fmodf(h + 8, 24);
    const bool day = hod > 8 && hod < 23;
    if (t + shift >= scr_until) { scr = day && c.rnd() < 0.2f; scr_until = t + shift + 60000; }
    const float I = scr ? 70 : (day ? 22 : 15);
    q -= I * 8 / 3600.0f / 1500;
    const float v = ocv(q) - I * 0.6f + (c.rnd() - 0.5f) * 30;
    ema = ema ? (uint16_t)((ema * 4 + (uint16_t)v) / 5) : (uint16_t)v;
    L->tick(t, ema, false, scr);
    if (L->saveDue()) { L->save(t, rec); saves++; }
    t += 8000;
  }
  void until_h(float h) { while (t < h * 3.6e6f) step(); }
  void until_mv(int mv) { while (!ema || ema >= mv) step(); }
};

// Gone dark on its own above the shutdown (the cell's protection, the
// regulator): finished at the next start on USB, its 0 % where it went dark.
TEST(BattLearn, ARunThatWentDarkIsFinishedOnUsb) {
  battery::useCurve(LIPO);
  battlearn::Learner L;
  Drain d(L, 1.0f);
  d.until_mv(3460);   // dark here, the shutdown set lower (3.0 V)
  EXPECT_LT(d.saves, 400);   // the flash's share

  uint16_t want[11], out[11];
  battlearn::Learner ref;
  ASSERT_TRUE(run(ref, 1.0f, LIPO, 0, want));

  battlearn::Learner B;   // the next boot, on USB
  ASSERT_EQ(B.restore(3000, d.rec, 4150, true, LIPO, 0, out), battlearn::Learner::LEARNED_DARK);
  EXPECT_NEAR(out[0], 3460, 40);
  EXPECT_TRUE(battery::validCurve(out));
  for (int k = 3; k < 10; k++) EXPECT_NEAR(out[k], want[k], 40) << "point " << k * 10 << " %";
  EXPECT_EQ(B.state(), battlearn::WAITING);
}

// A restart on battery (a crash, an update): the run goes on from the record.
TEST(BattLearn, ARestartOnBatteryGoesOn) {
  battery::useCurve(LIPO);
  battlearn::Learner L;
  Drain d(L, 1.0f);
  d.until_h(12);

  battlearn::Learner B;
  uint16_t out[11];
  ASSERT_EQ(B.restore(2000, d.rec, d.ema, false, LIPO, 0, out), battlearn::Learner::RESUMED);
  EXPECT_EQ(B.state(), battlearn::RUNNING);
  EXPECT_NEAR(B.runMs(2000) / 3.6e6, 11.5, 0.6);   // 12 h less the settling half hour
  d.L = &B;
  d.shift = d.t - 2000;   // a restart takes seconds: the cell's day goes on
  d.t = 2000;
  d.until_mv(LOW);
  ASSERT_TRUE(B.finish(d.t, LOW, LIPO, 0, out));
  uint16_t want[11];
  truth(want);
  for (int k = 1; k < 10; k++) EXPECT_NEAR(out[k], want[k], 60) << "point " << k * 10 << " %";
}

// Gone dark, then charged switched off, and started on battery: finished as
// on USB, and the next run starts.
TEST(BattLearn, ARunThatWentDarkIsFinishedWhenChargedOff) {
  battery::useCurve(LIPO);
  battlearn::Learner L;
  Drain d(L, 1.0f);
  d.until_mv(3460);
  battlearn::Learner B;
  uint16_t out[11];
  ASSERT_EQ(B.restore(3000, d.rec, 4150, false, LIPO, 0, out), battlearn::Learner::LEARNED_DARK);
  EXPECT_TRUE(battery::validCurve(out));
  B.tick(11000, 4150, false, false);
  EXPECT_EQ(B.state(), battlearn::SETTLING);
}

// Switched off high up and then charged: nothing to learn from.
TEST(BattLearn, ARunEndedHighUpIsDropped) {
  battery::useCurve(LIPO);
  battlearn::Learner L;
  Drain d(L, 1.0f);
  d.until_h(10);
  battlearn::Learner B;
  uint16_t out[11] = {};
  EXPECT_EQ(B.restore(2000, d.rec, 4150, true, LIPO, 0, out), battlearn::Learner::DROPPED);
  EXPECT_EQ(B.state(), battlearn::WAITING);
  EXPECT_EQ(out[5], 0);
}

TEST(BattLearn, ABadRecordIsDropped) {
  battlearn::Learner B;
  battlearn::Learner::Saved r{};
  uint16_t out[11];
  EXPECT_EQ(B.restore(0, r, 4000, true, LIPO, 0, out), battlearn::Learner::DROPPED);
  r.magic = battlearn::Learner::MAGIC; r.n = 200; r.slot_ms = 120000; r.last_mv = 3400;
  EXPECT_EQ(B.restore(0, r, 4000, false, LIPO, 0, out), battlearn::Learner::DROPPED);
  EXPECT_EQ(B.state(), battlearn::WAITING);
}

TEST(BattLearn, SourceAndMarks) {
  struct P { uint16_t batt_curve_mv[11]; uint8_t batt_curve_src, batt_learn_runs; uint32_t batt_learn_date; } p = {};
  EXPECT_EQ(battlearn::source(p.batt_curve_mv, p.batt_curve_src), battlearn::BUILTIN);
  memcpy(p.batt_curve_mv, LIPO, sizeof(LIPO));
  EXPECT_EQ(battlearn::source(p.batt_curve_mv, p.batt_curve_src), battlearn::MANUAL);   // set before 2.4
  p.batt_curve_src = battlearn::LEARNED; p.batt_learn_runs = 3;
  EXPECT_EQ(battlearn::source(p.batt_curve_mv, p.batt_curve_src), battlearn::LEARNED);
  battlearn::markManual(p);
  EXPECT_EQ(battlearn::source(p.batt_curve_mv, p.batt_curve_src), battlearn::MANUAL);
  battlearn::markBuiltin(p);
  EXPECT_EQ(p.batt_learn_runs, 0);
}

// Gating LowWarn and battlearn::Learner::restore() on Smooth::settled() stops
// cold-boot RC ramp samples (1.07 -> 3.22 V) from firing spurious 0% warnings
// or falsely resuming and discarding a completed LEARNED_DARK run.
TEST(BattSmooth, SettledGuardProtectsLowWarnAndBattLearnOnColdBoot) {
  battery::useCurve(LIPO);
  battlearn::Learner prev;
  Drain d(prev, 1.0f);
  d.until_mv(3460);

  const uint16_t ramp[] = { 1070, 3220, 3810, 3980, 4020, 4035, 4040 };
  battery::Smooth smooth;
  battery::LowWarn warn;
  battlearn::Learner next;
  uint16_t out[11] = {};
  bool restored = false;
  battlearn::Learner::Restored res = battlearn::Learner::DROPPED;
  uint32_t now = 1000;
  for (uint16_t raw : ramp) {
    const uint16_t mv = smooth.add(raw);
    if (smooth.settled()) {
      if (!restored) {
        restored = true;
        res = next.restore(now, d.rec, mv, false, LIPO, 0, out);
      }
      const int pct = battery::percent(mv, LOW);
      EXPECT_FALSE(warn.tick(pct, false)) << "spurious low-batt warning at " << mv << " mV";
    }
    now += 8000;
  }
  EXPECT_TRUE(smooth.settled());
  EXPECT_TRUE(restored);
  EXPECT_EQ(res, battlearn::Learner::LEARNED_DARK);
  EXPECT_TRUE(battery::validCurve(out));
  battery::useCurve(nullptr);
}

}  // namespace

// ── The low battery warnings (battery::LowWarn) ─────────────────────────────


// displayMv() hides unsettled 0% (at-or-below-cutoff) readings as 0 ("--")
// without delaying instant full readings on boards without an RC ramp.
TEST(BattSmooth, DisplayMvHidesUnsettledZeroPctOnly) {
  battery::useCurve(nullptr);

  EXPECT_EQ(battery::displayMv(0, false, 3400), 0);
  EXPECT_EQ(battery::displayMv(0, true, 3400), 0);

  // Default low_mv == 0 ("Off" -> BATT_MIN_MILLIVOLTS).
  EXPECT_EQ(battery::displayMv(1070, false, 0), 0);
  EXPECT_EQ(battery::displayMv(4040, false, 0), 4040);

  // Normal board with instant full voltage shows immediately on sample 1.
  battery::Smooth instant;
  uint16_t v = instant.add(4040);
  EXPECT_FALSE(instant.settled());
  EXPECT_EQ(battery::displayMv(v, instant.settled(), 3400), 4040);

  // Cold-boot RC ramp hides 0% readings (1.07 V, 3.22 V) until above cutoff.
  battery::Smooth ramp;
  v = ramp.add(1070);
  EXPECT_FALSE(ramp.settled());
  EXPECT_EQ(battery::displayMv(v, ramp.settled(), 3400), 0);
  v = ramp.add(3220);
  EXPECT_FALSE(ramp.settled());
  EXPECT_EQ(battery::displayMv(v, ramp.settled(), 3400), 0);
  v = ramp.add(3810);   // median(1070, 3220, 3810) == 3220 (still 0%)
  EXPECT_FALSE(ramp.settled());
  EXPECT_EQ(battery::displayMv(v, ramp.settled(), 3400), 0);
  v = ramp.add(4000);   // median(3220, 3810, 4000) == 3810 (above cutoff)
  EXPECT_FALSE(ramp.settled());
  EXPECT_EQ(battery::displayMv(v, ramp.settled(), 3400), 3810);
  v = ramp.add(4040);   // median(3810, 4000, 4040) == 4000
  v = ramp.add(4040);   // settled at 4040
  EXPECT_TRUE(ramp.settled());
  EXPECT_EQ(v, 4040);
  EXPECT_EQ(battery::displayMv(v, ramp.settled(), 3400), 4040);

  // Truly dead cell hides 0% while unsettled, then exposes it once settled.
  battery::Smooth dead;
  v = dead.add(3350);
  EXPECT_EQ(battery::displayMv(v, dead.settled(), 3400), 0);
  v = dead.add(3350);
  EXPECT_EQ(battery::displayMv(v, dead.settled(), 3400), 0);
  v = dead.add(3350);
  EXPECT_TRUE(dead.settled());
  EXPECT_EQ(battery::displayMv(v, dead.settled(), 3400), 3350);

  // Custom low_mv cutoff (3600 mV) and custom cell curve are respected.
  EXPECT_EQ(battery::displayMv(3500, false, 3600), 0);
  EXPECT_EQ(battery::displayMv(3650, false, 3600), 3650);
  EXPECT_EQ(battery::displayMv(3500, true, 3600), 3500);

  battery::useCurve(LIPO);
  EXPECT_EQ(battery::displayMv(3300, false, 3400), 0);
  EXPECT_EQ(battery::displayMv(3900, false, 3400), 3900);
  battery::useCurve(nullptr);
}

TEST(LowWarn, OnceAtEachLevelOnTheWayDown) {
  battery::LowWarn w;
  int told = 0;
  for (int pct = 100; pct >= 0; pct--) {
    const bool t = w.tick(pct, false);
    EXPECT_EQ(pct == 15 || pct == 5, t) << pct;
    told += t;
    EXPECT_FALSE(w.tick(pct + 3, false)) << "a reading that sways";
    EXPECT_FALSE(w.tick(pct, false));
  }
  EXPECT_EQ(2, told);
}

TEST(LowWarn, StartedLowItIsToldOnceNotForEachLevel) {
  battery::LowWarn w;
  EXPECT_TRUE(w.tick(3, false));
  EXPECT_FALSE(w.tick(2, false));
}

TEST(LowWarn, NotWhileChargingAndAnewAfterIt) {
  battery::LowWarn w;
  EXPECT_FALSE(w.tick(10, true));
  EXPECT_TRUE(w.tick(10, false));
  EXPECT_FALSE(w.tick(12, true));
  EXPECT_TRUE(w.tick(12, false));
  EXPECT_FALSE(w.tick(60, false));   // charged where the board can't tell
  EXPECT_TRUE(w.tick(15, false));
}

// One reading gone wrong isn't an empty battery.
TEST(BattSmooth, OneBadReading) {
  for (int at = 0; at < 8; at++) for (uint16_t bad : { 1, 900, 4900 }) {
    battery::Smooth b;
    for (int i = 0; i < 12; i++) {
      const uint16_t v = b.add(i == at ? bad : 4000);
      if (b.settled()) EXPECT_NEAR(v, 4000, bad > 4000 && at < 2 ? 900 : 1) << at << " " << bad << " " << i;
    }
  }
}
TEST(BattSmooth, FollowsARealFall) {
  battery::Smooth b;
  EXPECT_EQ(b.add(0), 0);
  EXPECT_EQ(b.add(3900), 3900);
  EXPECT_FALSE(b.settled());
  b.add(3900); b.add(3900);
  EXPECT_TRUE(b.settled());
  EXPECT_EQ(b.add(0), 3900);
  uint16_t v = 0;
  for (int i = 0; i < 25; i++) v = b.add(3300);
  EXPECT_LT(v, 3310);
}

// Cold-boot RC-filtered divider ramp (e.g. Muzi Base P0.31, tau ~ 6.2 s):
// readings climb 1.07 -> 3.22 -> 3.81 -> 3.98 -> 4.02 -> 4.04 V. Smooth must
// not report settled() while climbing, and must not trip a 3.40 V cutoff.
TEST(BattSmooth, ColdBootRcRampDoesNotFalseShutdown) {
  battery::Smooth b;
  const uint16_t ramp[] = { 1070, 3220, 3810, 3980, 4020, 4035, 4040 };
  uint16_t mv = 0;
  for (uint16_t raw : ramp) {
    mv = b.add(raw);
    if (b.settled()) EXPECT_GE(mv, 3900);
  }
  EXPECT_TRUE(b.settled());
  EXPECT_GE(mv, 4000);
}

// Slow ramp (tau ~ 10 s) and tight headroom (3.45 V cell vs 3.40 V cutoff)
// must also settle above cutoff without false shutdown.
TEST(BattSmooth, SlowAndNearCutoffRcRamps) {
  {
    battery::Smooth b;
    for (uint16_t raw : { 700, 2540, 3370, 3740, 3910, 3980, 4015, 4030 }) {
      const uint16_t mv = b.add(raw);
      if (b.settled()) EXPECT_GE(mv, 3900);
    }
    EXPECT_TRUE(b.settled());
  }
  {
    battery::Smooth b;
    for (uint16_t raw : { 910, 2750, 3255, 3395, 3435, 3446, 3449 }) {
      const uint16_t mv = b.add(raw);
      if (b.settled()) EXPECT_GE(mv, 3400);
    }
    EXPECT_TRUE(b.settled());
  }
}

// A genuinely empty cell on an RC-filtered divider (3.25 V) still settles
// below 3.40 V once its ramp levels off, and an oscillating noisy dead cell
// still settles promptly rather than deferring shutdown indefinitely.
TEST(BattSmooth, EmptyCellOnRcDividerStillShutsDown) {
  {
    battery::Smooth b;
    uint16_t mv = 0;
    for (uint16_t raw : { 860, 2590, 3070, 3200, 3235, 3245, 3250 }) {
      mv = b.add(raw);
    }
    EXPECT_TRUE(b.settled());
    EXPECT_LT(mv, 3400);
    EXPECT_GT(mv, 3150);
  }
  {
    battery::Smooth b;
    uint16_t mv = 0;
    for (uint16_t raw : { 3150, 3250, 3150, 3250 }) {
      mv = b.add(raw);
    }
    EXPECT_TRUE(b.settled());
    EXPECT_LT(mv, 3400);
  }
  {
    // Period-3 sawtooth dead cell must also settle and stay below cutoff.
    battery::Smooth b;
    uint16_t mv = 0;
    for (uint16_t raw : { 3150, 3250, 3350, 3150, 3250, 3350 }) {
      mv = b.add(raw);
    }
    EXPECT_TRUE(b.settled());
    EXPECT_LT(mv, 3400);
  }
}

// A single low ADC outlier on sample 3 or 4 of a cold-boot RC ramp must not
// prematurely latch settled() below cutoff (extending OneBadReading to ramps).
TEST(BattSmooth, LowOutlierDuringColdBootRcRampDoesNotFalseShutdown) {
  const uint16_t s3_low[] = { 1070, 3220, 900, 3810, 3980, 4020, 4035, 4040 };
  const uint16_t s3_mid[] = { 1070, 3220, 1100, 3810, 3980, 4020, 4035, 4040 };
  const uint16_t s4_low[] = { 1070, 3220, 3810, 900, 3980, 4020, 4035, 4040 };
  for (const auto* seq : { s3_low, s3_mid, s4_low }) {
    battery::Smooth b;
    uint16_t mv = 0;
    for (int i = 0; i < 8; i++) {
      mv = b.add(seq[i]);
      if (b.settled()) EXPECT_GE(mv, 3900);
    }
    EXPECT_TRUE(b.settled());
    EXPECT_GE(mv, 4000);
  }
}

// Unplugging USB mid-ramp and slow discharge from 3.45 V across the 3.40 V
// cutoff both settle cleanly without false boot shutdown and still trip once
// the cell genuinely drops below cutoff.
TEST(BattSmooth, UsbUnplugMidRampAndSlowDrainToCutoff) {
  {
    battery::Smooth b;
    for (uint16_t raw : { 1070, 4180, 4040, 4035, 4030 }) {
      const uint16_t mv = b.add(raw);
      if (b.settled()) EXPECT_GE(mv, 4000);
    }
    EXPECT_TRUE(b.settled());
  }
  {
    battery::Smooth b;
    uint16_t mv = 0;
    for (uint16_t raw : { 910, 2750, 3255, 3395, 3435, 3446, 3449 }) {
      mv = b.add(raw);
      if (b.settled()) EXPECT_GE(mv, 3400);
    }
    ASSERT_TRUE(b.settled());
    for (uint16_t raw : { 3420, 3400, 3380, 3360, 3350, 3340, 3330 }) {
      mv = b.add(raw);
    }
    EXPECT_LT(mv, 3400);
  }
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
