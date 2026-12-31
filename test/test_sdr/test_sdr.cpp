// The receiver's arithmetic (src/helpers/sdr/SdrDsp.h) on signals made here:
// a tone through each demodulator, a carrier in the spectrum, a station's name
// through its RDS.
#include <gtest/gtest.h>
#include <algorithm>
#include <helpers/sdr/IqPack.h>
#include <helpers/sdr/SdrDsp.h>
#include <helpers/sdr/SweepPlan.h>
#include <helpers/sdr/WideDsp.h>
#include <set>
#include <functional>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>

using namespace sdr;

namespace {

std::mt19937 rng(7);
float noise(float sd) { static std::normal_distribution<float> n; return n(rng) * sd; }

// `seconds` of FM: `f(t)` is the deviation in Hz.
std::vector<int16_t> fm(float seconds, const std::function<double(double)>& f, float amp = 8000, float sd = 60, double offset = 0) {
  const int n = (int)(seconds * RATE);
  std::vector<int16_t> iq(2 * n);
  double ph = 0;
  for (int i = 0; i < n; i++) {
    ph = fmod(ph + 2 * M_PI * (f((double)i / RATE) + offset) / RATE, 2 * M_PI);
    iq[2 * i] = (int16_t)(amp * cos(ph) + noise(sd));
    iq[2 * i + 1] = (int16_t)(amp * sin(ph) + noise(sd));
  }
  return iq;
}
std::vector<int16_t> play(Demod& d, const std::vector<int16_t>& iq, Rds* rds = nullptr) {
  std::vector<int16_t> out;
  int16_t a[64];
  float mpx[256];
  for (size_t i = 0; i + 512 <= iq.size(); i += 512) {
    const int k = d.run(&iq[i], 256, a, mpx);
    EXPECT_LE(k, 256 / 15 + 2);
    out.insert(out.end(), a, a + k);
    if (rds) rds->run(mpx, 256);
  }
  return out;
}
// Amplitude of `hz` in the second half of `a`, full scale 1.
double tone(const std::vector<int16_t>& a, double hz) {
  double re = 0, im = 0;
  const size_t from = a.size() / 2, n = a.size() - from;
  for (size_t i = 0; i < n; i++) { re += a[from + i] * cos(2 * M_PI * hz * i / AUDIO_RATE); im += a[from + i] * sin(2 * M_PI * hz * i / AUDIO_RATE); }
  return 2 * sqrt(re * re + im * im) / n / 32000;
}
double rms(const std::vector<int16_t>& a) { double s = 0; for (size_t i = a.size() / 2; i < a.size(); i++) s += (double)a[i] * a[i]; return sqrt(s / (a.size() - a.size() / 2)) / 32000; }

// A station's RDS, bit by bit: groups as blocks with their check words.
struct RdsMaker {
  std::vector<int> bits;
  void block(uint16_t v, uint16_t off) {
    uint32_t r = (uint32_t)v << 10;
    for (int i = 25; i >= 10; i--) if (r & (1u << i)) r ^= 0x5B9u << (i - 10);
    const uint32_t w = (uint32_t)v << 10 | ((r & 0x3FF) ^ off);
    for (int i = 25; i >= 0; i--) bits.push_back(w >> i & 1);
  }
  void group(uint16_t a, uint16_t b, uint16_t c, uint16_t d) { block(a, 0x0FC); block(b, 0x198); block(c, 0x168); block(d, 0x1B4); }
  void name(uint16_t pi, const char* n) { for (int i = 0; i < 4; i++) group(pi, 0x0000 | i, 0xE0E0, (uint16_t)(n[2 * i] << 8 | (uint8_t)n[2 * i + 1])); }
  void text(uint16_t pi, std::string t) {
    t += '\r';
    while (t.size() % 4) t += ' ';
    for (size_t i = 0; i < t.size(); i += 4) group(pi, (uint16_t)(0x2000 | i / 4), (uint16_t)(t[i] << 8 | (uint8_t)t[i + 1]), (uint16_t)(t[i + 2] << 8 | (uint8_t)t[i + 3]));
  }
  // The signal at pilot phase `ph` (cycles since the start).
  std::vector<int> coded;
  double at(double ph) {
    if (coded.empty()) { int d = 0; for (int b : bits) coded.push_back(d ^= b); }
    const double t = ph / 16;
    const long k = (long)t;
    const double f = t - k;
    const double sym = coded[k % coded.size()] ? 1 : -1;
    return sym * (f < 0.5 ? 1 : -1) * fabs(sin(2 * M_PI * f)) * sin(2 * M_PI * 3 * ph);
  }
};

}  // namespace

// For a computer: 8 bits a sample and a shift for the block, within half a step of what they were.
TEST(Sdr, PackedForAComputer) {
  int16_t iq[2 * IqPack::PAIRS];
  uint8_t f[IqPack::SIZE];
  for (int top : { 0, 1, 90, 127, 128, 1000, 20000, 32767 }) {
    for (int i = 0; i < 2 * IqPack::PAIRS; i++) iq[i] = (int16_t)lround(top * sin(i * 0.37));
    iq[5] = (int16_t)-top;
    iq[6] = (int16_t)(top == 32767 ? -32768 : top);
    IqPack::pack(iq, 100300000, 0xABCD, top == 90, f);
    ASSERT_EQ(f[0], '>');
    ASSERT_EQ(f[1] | f[2] << 8, IqPack::SIZE - 3);
    ASSERT_EQ(f[3], (int)IqPack::CODE);
    EXPECT_EQ(f[4] & IqPack::GAP, top == 90 ? 0x80 : 0);
    EXPECT_EQ(f[5] | f[6] << 8, 0xABCD);
    EXPECT_EQ(f[7] | f[8] << 8 | f[9] << 16 | f[10] << 24, 100300000);
    const int shift = f[4] & 15;
    EXPECT_EQ(shift, top <= 127 ? 0 : top == 128 ? 1 : top == 1000 ? 3 : 8) << top;
    for (int i = 0; i < 2 * IqPack::PAIRS; i++) ASSERT_LE(abs((int8_t)f[IqPack::HEAD + i] * (1 << shift) - iq[i]), shift ? 1 << shift : 0) << top << " at " << i;
  }
}

TEST(Sdr, BroadcastFm) {
  Demod d;
  d.begin(WFM);
  const auto a = play(d, fm(1, [](double t) { return 50000 * sin(2 * M_PI * 1000 * t) + 6750 * sin(2 * M_PI * 19000 * t); }));
  EXPECT_NEAR((double)a.size(), AUDIO_RATE, 40);
  const double v = tone(a, 1000);
  EXPECT_GT(v, 0.35);
  EXPECT_LT(v, 0.7);
  EXPECT_LT(rms(a) - v / sqrt(2), 0.01) << "nothing beside the tone";
  EXPECT_LT(tone(a, 3000), 0.01) << "no pilot folded down (19 - 16 kHz)";
}

TEST(Sdr, NarrowFmAndSquelch) {
  Demod d;
  d.begin(NFM);
  const auto iq = fm(1, [](double t) { return 2500 * sin(2 * M_PI * 1000 * t); });
  EXPECT_EQ(rms(play(d, iq)), 0) << "shut until a carrier is found";
  d.squelch(true);
  const auto a = play(d, iq);
  EXPECT_GT(tone(a, 1000), 0.15);
  EXPECT_LT(rms(a) - tone(a, 1000) / sqrt(2), 0.02);
  // A neighbour 25 kHz off is out of the channel.
  d.begin(NFM);
  d.squelch(true);
  EXPECT_LT(tone(play(d, fm(1, [](double t) { return 2500 * sin(2 * M_PI * 1000 * t); }, 8000, 60, 25000)), 1000), 0.02);
}

TEST(Sdr, Am) {
  Demod d;
  d.begin(AM);
  d.squelch(true);
  std::vector<int16_t> iq(2 * RATE);
  for (int i = 0; i < RATE; i++) {
    const double m = 3000 * (1 + 0.5 * sin(2 * M_PI * 800.0 * i / RATE)), ph = 2 * M_PI * 1200.0 * i / RATE;
    iq[2 * i] = (int16_t)(m * cos(ph) + noise(20));
    iq[2 * i + 1] = (int16_t)(m * sin(ph) + noise(20));
  }
  const auto a = play(d, iq);
  EXPECT_NEAR(tone(a, 800), 0.35, 0.07);
}

// The player's clock runs its own way: the number of samples follows `trim`.
TEST(Sdr, TrimmedRate) {
  Demod d;
  d.begin(WFM);
  d.trim = 1.01f;
  EXPECT_NEAR((double)play(d, fm(1, [](double) { return 0; })).size(), AUDIO_RATE / 1.01, 40);
}

// 20 MHz in 100 pieces: the whole of it a round, from the lowest up.
TEST(Sdr, SweepGoesRoundTheSpan) {
  SweepPlan p;
  p.begin(98000000, 20000000, 100);
  for (int round = 0; round < 3; round++)
    for (int i = 0; i < 100; i++) {
      EXPECT_EQ(p.next(), 88100000 + i * 200000);
      EXPECT_EQ(p.round(), i == 99);
    }
}
// A key held on: 500 kHz further every 19 pieces. The middle is swept as often
// as ever, and what came into sight comes first.
TEST(Sdr, SweepGoesOnWhileTuned) {
  for (int dir : { 1, -1 }) {
    SweepPlan p;
    uint32_t hz = 300000000;
    p.begin(hz, 20000000, 100);
    for (int i = 0; i < 100; i++) p.next();
    std::map<int64_t, int> last;   // 200 kHz of the air: when it was seen
    int worst = 0;
    for (int i = 0; i < 1900; i++) {
      if (i % 19 == 0) {
        hz += dir * 500000;
        p.move(hz);
        EXPECT_NEAR(p.next(), (int64_t)hz + dir * 9900000, 600000) << "the new end first";
      }
      last[p.next() / 200000] = i;
      if (i < 400) continue;
      const int64_t mid = hz / 200000;
      int seen = 0;
      for (int64_t k = mid - 3; k <= mid + 3; k++) if (last.count(k)) seen = std::max(seen, last[k]);
      worst = std::max(worst, i - seen);
    }
    EXPECT_LT(worst, 160) << dir;
  }
}
TEST(Sdr, SweepStartsAnewFarAway) {
  SweepPlan p;
  p.begin(98000000, 1000000, 5);
  for (int i = 0; i < 3; i++) p.next();
  p.move(145000000);
  std::set<int64_t> got;
  for (int i = 0; i < 5; i++) { got.insert(p.next()); EXPECT_EQ(p.round(), i == 4); }
  EXPECT_EQ(got.size(), 5u);
  EXPECT_EQ(*got.begin(), 144600000);
  EXPECT_EQ(*got.rbegin(), 145400000);
}
TEST(Sdr, PictureMovesAlong) {
  float v[320];
  for (int i = 0; i < 320; i++) v[i] = i;
  moveColumns(v, 320, 98000000, 98500000, 20000000, UNSEEN);
  EXPECT_EQ(v[0], 8);
  EXPECT_EQ(v[311], 319);
  EXPECT_EQ(v[312], UNSEEN);
  moveColumns(v, 320, 98500000, 98000000, 20000000, UNSEEN);
  EXPECT_EQ(v[7], UNSEEN);
  EXPECT_EQ(v[8], 8);
  uint32_t hz = 446000000;             // 6.4 columns a step: 100 of them are 640
  int64_t sum = 0;
  for (int i = 0; i < 100; i++, hz += 5000) sum += columnAt(hz + 5000, RATE, 320) - columnAt(hz, RATE, 320);
  EXPECT_EQ(sum, 640);
  moveColumns(v, 320, 98000000, 400000000, 20000000, UNSEEN);
  for (float x : v) EXPECT_EQ(x, UNSEEN);
}
TEST(Sdr, MiddleOfAStation) {
  float db[320];
  for (float& x : db) x = -90;
  for (int i = 157; i <= 161; i++) db[i] = -50;
  db[161] = -45;                       // its carrier was there most of the time
  EXPECT_NEAR(middleOf(db, 320, 161, 6), 159.5f, 0.6f);
  EXPECT_NEAR(middleOf(db, 320, 0, 2), 1, 0.1f);
}

TEST(Sdr, SpectrumFindsACarrier) {
  auto s = std::make_unique<Spectrum>();
  const auto iq = fm(0.1, [](double) { return 0; }, 3276.8f, 10, 50000);
  for (int i = 0; i < 8; i++) s->add(&iq[i * 2 * Spectrum::N]);
  EXPECT_EQ(s->count(), 8);
  float db[Spectrum::N];
  s->take(db);
  for (float& v : db) v = powerDb(v);
  EXPECT_EQ(s->count(), 0);
  int top = 0;
  for (int i = 0; i < Spectrum::N; i++) if (db[i] > db[top]) top = i;
  EXPECT_NEAR(top, Spectrum::N / 2 + 50000.0 * Spectrum::N / RATE, 1);
  EXPECT_NEAR(db[top], -20, 2) << "a tenth of full scale";
  EXPECT_LT(db[40], -70);
}

TEST(Sdr, SnrTellsAStationFromNoise) {
  auto s = std::make_unique<Spectrum>();
  float db[Spectrum::N];
  auto look = [&](const std::vector<int16_t>& iq) { for (int i = 0; i < 16; i++) s->add(&iq[i * 2 * Spectrum::N]); s->take(db); };
  look(fm(0.1, [](double t) { return 2500 * sin(2 * M_PI * 1000 * t); }, 1000, 100));
  EXPECT_GT(snrDb(db, 6000), 20);
  look(fm(0.1, [](double) { return 0; }, 0, 100));
  EXPECT_LT(fabs(snrDb(db, 6000)), 3);
}

TEST(Sdr, DecibelsLikeLog10) {
  for (float p = 1e-20f; p < 1e18f; p *= 1.0137f) {
    ASSERT_NEAR(powerDb(p), 10 * log10(p), 5e-4) << p;
    ASSERT_NEAR(dbPower(powerDb(p)) / p, 1, 1e-3) << p;
  }
}

TEST(Sdr, PilotLook) {
  std::vector<float> x(16384);
  auto look = [&](float pilot, double hz) {
    for (size_t i = 0; i < x.size(); i++) x[i] = noise(0.3f) + (float)(pilot * sin(2 * M_PI * hz * i / RATE) + sin(2 * M_PI * 3000 * i / RATE));
    auto p = std::make_unique<PilotLook>();
    p->begin();
    for (size_t i = 0; i < x.size(); i += 512) p->run(&x[i], 512);
    return p->there();
  };
  EXPECT_TRUE(look(0.17f, 19000));    // 6.75 kHz of deviation
  EXPECT_TRUE(look(0.05f, 19003));
  int wrong = 0;
  for (int i = 0; i < 40; i++) wrong += look(0, 0);
  EXPECT_LE(wrong, 1);
}

TEST(Sdr, StationNameAndText) {
  for (const double off : { 0.0, 1.5, -2.0 }) {   // the station's pilot, not quite 19 kHz by our clock
    RdsMaker m;
    for (int i = 0; i < 6; i++) { m.name(0x3233, "RADIO KR"); m.text(0x3233, "Teraz: Kwartet Jorgi - Bubamara"); }
    Demod d;
    d.begin(WFM);
    auto r = std::make_unique<Rds>();
    const double pilot = 19000 + off;
    play(d, fm(6, [&](double t) {
      return 30000 * sin(2 * M_PI * 700 * t) + 6750 * sin(2 * M_PI * pilot * t) + 15000 * sin(2 * M_PI * 2 * pilot * t) * sin(2 * M_PI * 1100 * t) + 3000 * m.at(pilot * t + 3.3);
    }, 8000, 400), r.get());
    EXPECT_TRUE(r->pilot());
    EXPECT_STREQ(r->name(), "RADIO KR") << off;
    EXPECT_STREQ(r->text(), "Teraz: Kwartet Jorgi - Bubamara") << off;
    EXPECT_EQ(r->pi(), 0x3233);
    EXPECT_GT(r->groups(), 30u);
  }
}

TEST(Sdr, NoNameOutOfNoise) {
  auto r = std::make_unique<Rds>();
  Demod d;
  d.begin(WFM);
  play(d, fm(5, [](double) { return 0; }, 0, 500), r.get());
  EXPECT_FALSE(r->pilot());
  EXPECT_STREQ(r->name(), "");
  EXPECT_STREQ(r->text(), "");
}

// ── The 2.4 GHz band (WideDsp.h) ────────────────────────────────────────────
// What the ESP32-S3 dumps at `lo` MHz: noise, its own line in the middle, and
// carriers; ten bits a side, the band the wrong way round.
std::vector<uint32_t> dump(float lo, std::vector<std::pair<float, float>> tones, float noise = 4, float dc = 30) {
  std::normal_distribution<float> g(0, noise);
  std::vector<uint32_t> w(Spectrum::N);
  for (int i = 0; i < Spectrum::N; i++) {
    double re = g(rng) + dc, im = g(rng) + dc;
    for (auto& [mhz, a] : tones) {
      if (fabsf(mhz - lo) > 39) continue;   // the filters
      const double ph = 2 * M_PI * (lo - mhz) * i / WideDsp::RATE_MHZ;
      re += a * cos(ph); im += a * sin(ph);
    }
    auto ten = [](double v) { return (uint32_t)(int)lround(std::max(-512.0, std::min(511.0, v))) & 1023; };
    w[i] = ten(im) << 10 | ten(re);
  }
  return w;
}
void look(WideDsp& d, const std::vector<std::pair<float, float>>& tones, float duty = 1, int captures = 40) {
  static Spectrum s;
  int16_t iq[2 * Spectrum::N];
  float p[Spectrum::N];
  std::uniform_real_distribution<float> u(0, 1);
  for (int i = 0; i < captures; i++) for (int k = 0; k < 2; k++) {
    const auto w = dump(WideDsp::placeHz(d.band(), k) / 1e6f, u(rng) < duty ? tones : decltype(tones){});
    WideDsp::pairs(w.data(), iq);
    s.clear();
    s.add(iq);
    s.take(p);
    d.add(k, p);
  }
}

TEST(Wide, EachColumnIsWhereItSays) {
  auto d = std::make_unique<WideDsp>();
  float db[WideDsp::COLS];
  for (const WideBand& b : WIDE_BANDS)
    for (float mhz = b.mid - 49.3f; mhz < b.mid + 49.8f; mhz += 3.1f) {
      d->begin(b);
      look(*d, { { mhz, 60.0f } }, 1, 3);
      d->take(db);
      const int at = (int)(std::max_element(db, db + WideDsp::COLS) - db), want = (int)((mhz - (b.mid - 50)) * WideDsp::COLS / 100);
      EXPECT_NEAR(at, want, 1) << mhz;
      EXPECT_GT(db[at], -40) << mhz;
    }
}

TEST(Wide, TheReceiversOwnLineIsNotShown) {
  auto d = std::make_unique<WideDsp>();
  float db[WideDsp::COLS];
  d->begin(WIDE_BANDS[0]);
  look(*d, {});
  d->take(db);
  const float most = *std::max_element(db, db + WideDsp::COLS), least = *std::min_element(db, db + WideDsp::COLS);
  EXPECT_LT(most - least, 12);
  EXPECT_GT(least, UNSEEN);
}

TEST(Wide, HowMuchAChannelIsUsed) {
  auto d = std::make_unique<WideDsp>();
  float db[WideDsp::COLS], busy[13];
  d->begin(WIDE_BANDS[0]);
  std::vector<std::pair<float, float>> six;   // channel 6, as wide as WiFi is
  for (float f = 2429; f <= 2445; f += 0.7f) six.push_back({ f, 9 });
  for (int i = 0; i < 25; i++) { look(*d, six, 0.3f, 16); d->take(db); }
  for (int c = 0; c < 13; c++) busy[c] = d->busy(c);
  EXPECT_NEAR(busy[5], 0.3f, 0.08f);
  EXPECT_LT(busy[0], 0.02f);
  EXPECT_LT(busy[10], 0.02f);
  EXPECT_NE(d->quietest(), 6);
}

// A network next door that says little is worse than something faint more often.
TEST(Wide, TheQuietestChannelIsNotWhereAStrongOneIs) {
  auto d = std::make_unique<WideDsp>();
  float db[WideDsp::COLS];
  d->begin(WIDE_BANDS[0]);
  auto net = [](float mid, float level) {
    std::vector<std::pair<float, float>> v;
    for (float f = mid - 8; f <= mid + 8; f += 0.7f) v.push_back({ f, level });
    return v;
  };
  const auto six = net(2437, 20), eleven = net(2462, 15), one = net(2412, 2.5f);
  for (int i = 0; i < 40; i++) {
    look(*d, {}, 1, 13); look(*d, one, 1, 3); look(*d, six, 1, 2); look(*d, eleven, 1, 2);
    d->take(db);
  }
  EXPECT_GT(d->busy(0), d->busy(5));
  EXPECT_GT(d->busy(0), d->busy(10));
  EXPECT_EQ(d->quietest(), 1);
}

TEST(Wide, TheConverterAtItsEnd) {
  int16_t iq[2 * Spectrum::N];
  EXPECT_NEAR(WideDsp::pairs(dump(2428, { { 2440, 200 } }).data(), iq), 240, 15);
  EXPECT_EQ(WideDsp::pairs(dump(2428, { { 2440, 900 } }).data(), iq), 512);
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
