// A band gone round for somebody talking (src/helpers/sdr/ChannelScan.h), over
// a made-up receiver: noise, carriers, and a clock.
#include <gtest/gtest.h>
#include <algorithm>
#include <functional>
#include <random>
#include <vector>
#include <helpers/sdr/ChannelScan.h>

using namespace sdr;

namespace {
const ChannelScan::Band PMR = { 446000000, 446200000, 446006250, 12500, NFM };
const ChannelScan::Band AIRBAND = { 118000000, 137000000, 118000000, 25000 / 3.0f, AM };

struct Tx { uint32_t hz; float snr; std::function<bool(uint32_t)> on; float level = 0.2f; };
struct World {
  std::vector<Tx> air;
  ChannelScan scan;
  std::mt19937 rnd{ 5 };
  uint32_t now = 0, tuned = 0, pic_ms = 0;
  Config cfg;
  std::vector<uint32_t> stops;
  void start(const ChannelScan::Band& b) { scan.begin(b, now); }
  void run(uint32_t ms) {
    for (const uint32_t end = now + ms; now < end; now += 50) {
      if (scan.changed()) { cfg = scan.config(); tuned = pic_ms = now; }
      const uint32_t span = cfg.span ? cfg.span : RATE, every = cfg.span ? 20 + span / 200000 * 10 : 50;
      float db[ChannelScan::COLS];
      bool pic = false;
      if (now - pic_ms >= every && now - tuned > 60) {
        pic = true;
        pic_ms = now;
        std::exponential_distribution<float> e(1);
        const float per = (float)span / ChannelScan::COLS, lo = cfg.hz - span / 2.0f;
        for (int i = 0; i < ChannelScan::COLS; i++) {
          float p = 0;                   // mean of a few transforms, or the strongest of the bins a column has
          for (int k = 0; k < 4; k++) p += cfg.span ? 0 : e(rnd) / 4;
          if (cfg.span) p = std::max(e(rnd), e(rnd)) * 0.7f;
          for (const Tx& t : air) if (t.on(now)) {
            const float d = std::max(0.0f, fabsf(lo + (i + 0.5f) * per - t.hz) - per / 2);
            if (d < 4000) p += powf(10, t.snr / 10);
          }
          db[i] = 10 * log10f(p + 1e-9f) - 90;
        }
      }
      bool open = false;
      float level = 0;
      if (!cfg.span && now - tuned > 200)
        for (const Tx& t : air) if (t.on(now) && labs((long)t.hz - (long)cfg.hz) < 3000 && t.snr > cfg.squelch) { open = true; level = t.level; }
      const bool was = scan.heard();
      scan.tick(now, pic ? db : nullptr, open, level);
      if (!was && scan.heard()) stops.push_back(scan.hz());
    }
  }
};
std::function<bool(uint32_t)> between(uint32_t a, uint32_t b) { return [=](uint32_t t) { return t >= a && t < b; }; }
const auto ALWAYS = [](uint32_t) { return true; };
}  // namespace

TEST(Scan, NoiseIsNobody) {
  for (const auto& b : { PMR, AIRBAND }) { World w; w.start(b); w.run(120000); EXPECT_TRUE(w.stops.empty()) << b.lo; }
}
TEST(Scan, StopsWhileSomebodyTalksThenGoesOn) {
  World w;
  w.air = { { 446043750, 22, between(5000, 9000) }, { 446106250, 18, between(20000, 24000) } };
  w.start(PMR);
  w.run(6500);
  ASSERT_TRUE(w.scan.heard());
  EXPECT_EQ(w.scan.hz(), 446043750u);
  w.run(4000);                           // 10.5 s: over, but maybe an answer
  EXPECT_TRUE(w.scan.heard());
  w.run(2000);
  EXPECT_FALSE(w.scan.heard());
  w.run(15000);
  EXPECT_EQ(w.stops, (std::vector<uint32_t>{ 446043750, 446106250 }));
}
TEST(Scan, OnTheAirbandsChannels) {
  World w;
  w.air = { { 121508333, 25, between(3000, 12000) } };
  w.start(AIRBAND);
  w.run(8000);
  ASSERT_TRUE(w.scan.heard());
  EXPECT_NEAR(w.scan.hz(), 121508333, 2);
}
TEST(Scan, ABareCarrierIsPassedOver) {
  World w;
  w.air = { { 446018750, 30, ALWAYS, 0 }, { 446093750, 15, between(30000, 36000) } };
  w.start(PMR);
  w.run(36000);
  EXPECT_EQ(w.stops, (std::vector<uint32_t>{ 446018750, 446093750 }));
}
TEST(Scan, TheDevicesOwnClocksAreNobody) {
  World w;
  w.air = { { 432000000, 25, ALWAYS }, { 433500000, 18, between(5000, 9000) } };
  w.start({ 430000000, 440000000, 430000000, 12500, NFM });
  w.run(15000);
  EXPECT_EQ(w.stops, (std::vector<uint32_t>{ 433500000 }));
}
TEST(Scan, NextHoldAndNever) {
  World w;
  w.air = { { 446018750, 30, ALWAYS }, { 446093750, 20, ALWAYS } };
  w.start(PMR);
  w.run(2000);
  ASSERT_EQ(w.scan.hz(), 446018750u) << "the strongest";
  w.scan.next(w.now);
  w.run(2000);
  ASSERT_EQ(w.scan.hz(), 446093750u);
  w.air.clear();
  w.scan.hold(true, w.now);
  w.run(20000);
  EXPECT_EQ(w.scan.hz(), 446093750u) << "held";
  w.scan.hold(false, w.now);
  w.run(4000);
  EXPECT_EQ(w.scan.phase(), ChannelScan::SWEEP);
  w.air = { { 446018750, 30, ALWAYS } };
  EXPECT_TRUE(w.scan.never(446018750));
  w.start(PMR);
  w.run(10000);
  EXPECT_FALSE(w.scan.heard()) << "never there";
  EXPECT_EQ(w.scan.skipped(), 1);
  EXPECT_EQ(w.scan.skippedAt(0), 446018750u);
  w.scan.forget();
  w.run(2000);
  EXPECT_TRUE(w.scan.heard());
}
TEST(Scan, ParkedOnAChannel) {
  World w;
  w.air = { { 446043750, 22, between(5000, 9000) }, { 446106250, 30, ALWAYS } };
  w.scan.park(PMR, 446043750, 0);
  w.run(4000);
  EXPECT_FALSE(w.scan.heard()) << "nobody there; the other channel is another's";
  w.run(3000);
  EXPECT_TRUE(w.scan.heard());
  w.run(3000);
  EXPECT_FALSE(w.scan.heard());
  w.run(20000);
  EXPECT_EQ(w.scan.hz(), 446043750u) << "it stays";
  w.start(PMR);
  w.run(3000);
  EXPECT_EQ(w.scan.hz(), 446106250u) << "round the band again";
}
TEST(Scan, ChannelsOfABand) {
  EXPECT_EQ(ChannelScan::channel(PMR, 446006250, 1), 446018750u);
  EXPECT_EQ(ChannelScan::channel(PMR, 446006250, -1), 446193750u) << "16, round the end";
  EXPECT_EQ(ChannelScan::channel(PMR, 446193750, 1), 446006250u);
  uint32_t hz = AIRBAND.first;
  for (int i = 0; i < 2280; i++) { hz = ChannelScan::channel(AIRBAND, hz, 1); ASSERT_LE(hz, AIRBAND.hi); }
  EXPECT_EQ(hz, AIRBAND.hi) << "no rounding adds up";
}
TEST(Scan, ADigitAtATime) {
  const ChannelScan::Band sea = { 156000000, 162050000, 156000000, 25000, NFM };
  EXPECT_EQ(ChannelScan::away(sea, 156800000, 1000000), 157800000u);
  EXPECT_EQ(ChannelScan::away(sea, 156800000, -100000), 156700000u);
  EXPECT_EQ(ChannelScan::away(sea, 156800000, 10000), 156825000u) << "less than a channel is the next one";
  EXPECT_EQ(ChannelScan::away(sea, 156800000, -10000), 156775000u);
  EXPECT_EQ(ChannelScan::away(sea, 156800000, -1000000), 156000000u) << "the end at most";
  EXPECT_EQ(ChannelScan::away(sea, 161500000, 1000000), 162050000u);
  uint32_t hz = AIRBAND.first;
  for (int d : { 1, 1, 1, 1, 1, 1 }) hz = ChannelScan::away(AIRBAND, hz, d * 1000000);
  for (int i = 0; i < 3; i++) hz = ChannelScan::away(AIRBAND, hz, 100000);
  for (int i = 0; i < 5; i++) hz = ChannelScan::away(AIRBAND, hz, 10000);
  EXPECT_EQ(hz, 124341667u);
}
TEST(Scan, OverTheMedianRoundIt) {
  std::mt19937 rnd{ 3 };
  std::uniform_int_distribution<int> d(-120, -80);   // whole ones: many alike
  for (const float per : { 781.0f, 976.0f, 74000.0f }) {
    const int C = ChannelScan::COLS, H = per < 1000 ? (int)(25000 / per) : 20;
    float in[ChannelScan::COLS], out[ChannelScan::COLS];
    for (float& v : in) v = (float)d(rnd);
    ChannelScan::flat(in, per, out);
    for (int i = 0; i < C; i++) {
      const int lo = std::max(0, std::min(i - H, C - 2 * H - 1));
      std::vector<float> v(in + lo, in + lo + 2 * H + 1);
      std::nth_element(v.begin(), v.begin() + H, v.end());
      ASSERT_EQ(out[i], in[i] - v[H]) << per << " " << i;
    }
  }
}
TEST(Scan, FullOfSkips) {
  ChannelScan s;
  for (int i = 0; i < ChannelScan::SKIPS; i++) EXPECT_TRUE(s.never(446000000 + i * 12500));
  EXPECT_FALSE(s.never(400000000));
  EXPECT_TRUE(s.never(446000000)) << "there already";
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
