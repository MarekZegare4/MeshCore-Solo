// The weather balloons' decoder (src/helpers/sdr/Rs41.h) on frames made here:
// their Reed-Solomon, blocks, position and temperature, and the samples of a
// sonde that is weak, off frequency or the wrong way round.
#include <gtest/gtest.h>
#include <algorithm>
#include <helpers/sdr/SondeHunt.h>
#include <memory>
#include <random>
#include <vector>

using namespace sdr;

namespace {

std::mt19937 rng(11);
float noise(float sd) { static std::normal_distribution<float> n; return n(rng) * sd; }
const Rs255 RS;

// The parity that makes a codeword: c(x) = data(x) x^24 + its remainder.
void parity(uint8_t* c) {
  uint8_t g[25] = { 1 };
  for (int j = 0; j < 24; j++) for (int i = j + 1; i >= 0; i--) g[i] = (i ? g[i - 1] : 0) ^ RS.mul(g[i], RS.alpha(j));
  uint8_t r[24] = {};
  for (int i = 254; i >= 24; i--) {
    const uint8_t k = c[i] ^ r[23];
    for (int j = 23; j > 0; j--) r[j] = r[j - 1] ^ RS.mul(k, g[j]);
    r[0] = RS.mul(k, g[0]);
  }
  memcpy(c, r, 24);
}
void put(uint8_t* p, uint32_t v, int n) { while (n--) { *p++ = (uint8_t)v; v >>= 8; } }
void block(std::vector<uint8_t>& f, uint8_t id, const std::vector<uint8_t>& d) {
  f.push_back(id);
  f.push_back((uint8_t)d.size());
  f.insert(f.end(), d.begin(), d.end());
  const uint16_t c = Rs41Frame::crc(d.data(), (int)d.size());
  f.push_back((uint8_t)c);
  f.push_back((uint8_t)(c >> 8));
}
struct Made { int n = 1; double lat = 50.0, lon = 20.0, alt = 12000; float east = 10, north = 5, up = 5; uint8_t part = 0; std::vector<uint8_t> cal = std::vector<uint8_t>(16); bool xdata = false; };

std::vector<uint8_t> frame(const Made& m) {
  std::vector<uint8_t> f(Rs41Frame::head(), Rs41Frame::head() + 8);
  f.resize(56);
  f.push_back(m.xdata ? 0xF0 : 0x0F);
  std::vector<uint8_t> st(0x28);
  put(&st[0], m.n, 2);
  memcpy(&st[2], "T1234567", 8);
  st[10] = 27;
  st[13] = m.up < 0 ? 3 : 1;
  st[22] = 50;
  st[23] = m.part;
  std::copy(m.cal.begin(), m.cal.end(), &st[24]);
  block(f, 0x79, st);
  std::vector<uint8_t> me(0x2A);
  put(&me[0], 150000, 3); put(&me[3], 131000, 3); put(&me[6], 190000, 3);
  block(f, 0x7A, me);
  block(f, 0x7C, std::vector<uint8_t>(0x1E, 1));
  block(f, 0x7D, std::vector<uint8_t>(0x59, 2));
  const double la = m.lat * M_PI / 180, lo = m.lon * M_PI / 180, a = 6378137, e2 = 0.00669437999014, n = a / sqrt(1 - e2 * sin(la) * sin(la));
  std::vector<uint8_t> po(0x15);
  put(&po[0], (uint32_t)(int32_t)lround((n + m.alt) * cos(la) * cos(lo) * 100), 4);
  put(&po[4], (uint32_t)(int32_t)lround((n + m.alt) * cos(la) * sin(lo) * 100), 4);
  put(&po[8], (uint32_t)(int32_t)lround((n * (1 - e2) + m.alt) * sin(la) * 100), 4);
  put(&po[12], (uint32_t)lround((-m.east * sin(lo) - m.north * sin(la) * cos(lo) + m.up * cos(la) * cos(lo)) * 100), 2);
  put(&po[14], (uint32_t)lround((m.east * cos(lo) - m.north * sin(la) * sin(lo) + m.up * cos(la) * sin(lo)) * 100), 2);
  put(&po[16], (uint32_t)lround((m.north * cos(la) + m.up * sin(la)) * 100), 2);
  po[18] = 9;
  block(f, 0x7B, po);
  const int len = m.xdata ? 518 : 320;
  block(f, 0x76, std::vector<uint8_t>(len - f.size() - 4));
  EXPECT_EQ((int)f.size(), len);
  for (int k = 0; k < 2; k++) {
    uint8_t c[255] = {};
    for (int i = 56 + k, j = 24; i < len; i += 2) c[j++] = f[i];
    parity(c);
    memcpy(&f[8 + k * 24], c, 24);
  }
  return f;
}

// On the air: a preamble, the frame, quiet between; deviation 2.4 kHz, the edges rounded.
void send(std::vector<int16_t>& iq, const std::vector<uint8_t>& f, float amp, float sd, double off, bool flip = false) {
  static double ph = 0;
  std::vector<int> bits;
  for (int i = 0; i < 320; i++) bits.push_back(i & 1);
  for (size_t i = 0; i < f.size(); i++) for (int k = 0; k < 8; k++) bits.push_back((f[i] ^ Rs41Frame::mask()[i % 64]) >> k & 1);
  const double per = RATE / 4800.0 * (1 + 15e-6);
  const int n = (int)(bits.size() * per);
  auto level = [&](double t) { const int i = (int)(t / per); return i < 0 || i >= (int)bits.size() ? 0.0 : bits[i] ? 1.0 : -1.0; };
  for (int i = 0; i < n; i++) {
    double v = 0;
    for (int k = -4; k <= 4; k++) v += level(i + k * per / 12) * exp(-k * k / 6.0);
    v /= 4.34;
    ph = fmod(ph + 2 * M_PI * ((flip ? -v : v) * 2400 + off) / RATE, 2 * M_PI);
    iq.push_back((int16_t)lround(amp * cos(ph) + noise(sd)));
    iq.push_back((int16_t)lround(amp * sin(ph) + noise(sd)));
  }
}
void quiet(std::vector<int16_t>& iq, float seconds, float sd) { for (int i = 0; i < (int)(seconds * RATE) * 2; i++) iq.push_back((int16_t)lround(noise(sd))); }

std::vector<Rs41Fix> listen(const std::vector<int16_t>& iq, float* off = nullptr) {
  auto rx = std::make_unique<Rs41Rx>();
  std::vector<float> keep(Rs41Rx::KEEP);
  rx->begin(keep.data());
  std::vector<Rs41Fix> got;
  uint8_t f[Rs41Frame::LONG];
  for (size_t i = 0; i + 1024 <= iq.size(); i += 1024) {
    const int n = rx->run(&iq[i], 512, f);
    if (!n) continue;
    Rs41Fix x = {};
    const int fixed = Rs41Frame::correct(RS, f, n);
    if (Rs41Frame::parse(f, n, x)) { x.fixed = (uint8_t)(fixed < 0 ? 255 : fixed); got.push_back(x); }
  }
  if (off) *off = rx->offset();
  return got;
}
int heard(float snr, double off, int frames = 12) {   // dB in the 4800 Hz a bit takes
  const float amp = 1500, sd = amp * sqrtf(RATE / 4800.0f / 2) / powf(10, snr / 20);
  std::vector<int16_t> iq;
  quiet(iq, 0.4f, sd);
  for (int i = 0; i < frames; i++) { Made m; m.n = i; send(iq, frame(m), amp, sd, off); quiet(iq, 0.4f, sd); }
  int ok = 0;
  for (const Rs41Fix& x : listen(iq)) if (x.placed) { ok++; EXPECT_NEAR(x.lat, 50, 1e-5); }
  return ok;
}

}  // namespace

TEST(Sonde, TwelveWrongBytesPutRight) {
  for (int wrong = 0; wrong <= 12; wrong++) {
    uint8_t c[255], w[255];
    for (int i = 24; i < 255; i++) c[i] = (uint8_t)rng();
    parity(c);
    memcpy(w, c, 255);
    std::vector<int> at(255);
    for (int i = 0; i < 255; i++) at[i] = i;
    std::shuffle(at.begin(), at.end(), rng);
    for (int i = 0; i < wrong; i++) w[at[i]] ^= (uint8_t)(1 + rng() % 255);
    EXPECT_EQ(RS.fix(w), wrong);
    EXPECT_EQ(memcmp(w, c, 255), 0) << wrong;
  }
}

TEST(Sonde, TooManyWrongIsSaid) {
  int said = 0;
  for (int k = 0; k < 200; k++) {
    uint8_t c[255] = {};
    for (int i = 0; i < 20; i++) c[(i * 12 + k) % 255] = (uint8_t)(1 + rng() % 255);
    if (RS.fix(c) < 0) said++;
  }
  EXPECT_GE(said, 198);
}

TEST(Sonde, AFrameTakenApart) {
  Made m;
  m.n = 4321;
  m.up = -12;
  std::vector<uint8_t> f = frame(m);
  Rs41Fix x = {};
  EXPECT_EQ(Rs41Frame::correct(RS, f.data(), (int)f.size()), 0);
  ASSERT_TRUE(Rs41Frame::parse(f.data(), (int)f.size(), x));
  EXPECT_STREQ(x.serial, "T1234567");
  EXPECT_EQ(x.frame, 4321);
  EXPECT_NEAR(x.battery, 2.7, 0.01);
  EXPECT_TRUE(x.flying && x.falling && !x.coded && x.placed);
  EXPECT_NEAR(x.lat, 50, 1e-6);
  EXPECT_NEAR(x.lon, 20, 1e-6);
  EXPECT_NEAR(x.alt, 12000, 0.1);
  EXPECT_NEAR(x.east, 10, 0.03);
  EXPECT_NEAR(x.north, 5, 0.03);
  EXPECT_NEAR(x.up, -12, 0.03);
  EXPECT_EQ(x.sats, 9);
}

TEST(Sonde, ABadBlockIsNotBelieved) {
  std::vector<uint8_t> f = frame({});
  f[60] ^= 1;   // the status
  Rs41Fix x = {};
  ASSERT_TRUE(Rs41Frame::parse(f.data(), (int)f.size(), x));
  EXPECT_STREQ(x.serial, "");
  EXPECT_TRUE(x.placed);
}

TEST(Sonde, NoFixIsNoPlace) {
  Rs41Fix x = {};
  const int32_t p[3] = { 0, 0, 0 };
  const int v[3] = { 0, 0, 0 };
  EXPECT_FALSE(Rs41Frame::place(p, v, x));
}

TEST(Sonde, TheTemperatureOnceItsNumbersAreIn) {
  auto cal = std::make_unique<Rs41Cal>();
  cal->reset();
  std::vector<uint8_t> all(51 * 16);
  auto f32 = [&](int at, float v) { memcpy(&all[at], &v, 4); };
  f32(0x3D, 750); f32(0x41, 1100); f32(0x4D, -243.9108f); f32(0x51, 0.187654f); f32(0x55, 8.2e-6f);
  f32(0x59, 1.28f); f32(0x5D, -0.064f); f32(0x61, 0.0038f);
  all[2] = 0x80; all[3] = 132;   // 405.300 MHz
  float t;
  for (int i = 0; i < 51; i++) {
    Made m;
    m.part = (uint8_t)i;
    m.cal.assign(all.begin() + i * 16, all.begin() + i * 16 + 16);
    std::vector<uint8_t> f = frame(m);
    Rs41Fix x = {};
    EXPECT_FALSE(i < 6 && cal->celsius(t));
    ASSERT_TRUE(Rs41Frame::parse(f.data(), (int)f.size(), x, cal.get()));
  }
  ASSERT_TRUE(cal->celsius(t));
  EXPECT_NEAR(t, -26.86, 0.02);   // 862.7 ohm x 1.28
  EXPECT_EQ(cal->hz(), 405300000u);
  cal->of("OTHER");
  EXPECT_FALSE(cal->celsius(t));
}

TEST(Sonde, HeardOnAndOffItsFrequency) {
  EXPECT_GE(heard(20, 0), 12);
  EXPECT_GE(heard(20, 2500), 11);
  EXPECT_GE(heard(20, -4000), 10);
}

TEST(Sonde, HeardWhenWeak) {
  const int a = heard(11, 800), b = heard(9, 800), c = heard(7, 800);
  printf("11 dB %d of 12, 9 dB %d, 7 dB %d\n", a, b, c);
  EXPECT_GE(a, 11);
  EXPECT_GE(b, 6);
}

TEST(Sonde, NoiseIsNoSonde) {
  std::vector<int16_t> iq;
  quiet(iq, 20, 500);
  EXPECT_EQ(listen(iq).size(), 0u);
}

TEST(Sonde, UpsideDownAndLong) {
  std::vector<int16_t> iq;
  Made m;
  quiet(iq, 0.3f, 30);
  send(iq, frame(m), 3000, 30, 0, true);
  quiet(iq, 0.4f, 30);
  m.xdata = true;
  m.n = 2;
  send(iq, frame(m), 3000, 30, 0);
  quiet(iq, 0.3f, 30);
  const auto got = listen(iq);
  ASSERT_EQ(got.size(), 2u);
  EXPECT_EQ(got[0].fixed, 0);
  EXPECT_EQ(got[1].frame, 2);
  EXPECT_EQ(got[1].fixed, 0);
}
// ── Looking for them ──
namespace {
// The receiver's pictures of an air with `tx` on it.
struct Air {
  struct Tx { uint32_t hz; float snr; bool sonde; };
  std::vector<Tx> tx;
  void picture(const Config& c, float* db) {
    const float span = c.span ? c.span : RATE, per = span / Receiver::COLS;
    for (int i = 0; i < Receiver::COLS; i++) {
      const float f = c.hz - span / 2 + (i + 0.5f) * per;
      db[i] = -95 + noise(1.3f);
      for (const Tx& t : tx) if (fabsf(f - t.hz) < 3000 + per / 2 && rng() % 10 < 6) db[i] = -95 + t.snr + noise(1.5f);
    }
  }
  bool frame(const Config& c) { for (const Tx& t : tx) if (!c.span && t.sonde && llabs((int64_t)t.hz - c.hz) < 3500) return true; return false; }
};
uint32_t hunt(SondeHunt& h, Air& air, uint32_t& now, uint32_t until, int only = -1) {
  uint32_t tuned = now, last = 0;
  Config c = h.config();
  for (const uint32_t end = now + until; now < end; now += 50) {
    if (h.changed()) { c = h.config(); tuned = now; }
    float db[Receiver::COLS];
    const bool pic = now - tuned > 100 && now % (c.span ? 400 : 50) == 0;
    if (pic) air.picture(c, db);
    const bool f = now - tuned > 900 && now - last >= 1000 && air.frame(c);
    if (f) last = now;
    h.tick(now, pic ? db : nullptr, f);
    if (h.phase() == SondeHunt::FOLLOW && only < 0 && f) return h.hz();
  }
  return 0;
}
}  // namespace

TEST(Sonde, FoundAmongTheRest) {
  Air air{ { { 401300000, 25, false }, { 403012000, 14, true }, { 405700000, 30, false } } };
  SondeHunt h;
  uint32_t now = 1000;
  h.begin(now);
  const uint32_t hz = hunt(h, air, now, 60000);
  EXPECT_NEAR((double)hz, 403012000, 1500);
  EXPECT_LT(now, 25000u);
}
TEST(Sonde, TheNextOneAndBack) {
  Air air{ { { 402500000, 25, true }, { 405100000, 20, true } } };
  SondeHunt h;
  uint32_t now = 1000;
  h.begin(now);
  EXPECT_NEAR((double)hunt(h, air, now, 60000), 402500000, 1500);
  h.next(now);
  EXPECT_NEAR((double)hunt(h, air, now, 60000), 405100000, 1500);
  air.tx.pop_back();   // gone behind the hills
  hunt(h, air, now, 50000, 0);
  EXPECT_NEAR((double)hunt(h, air, now, 60000), 402500000, 1500);
}
TEST(Sonde, NothingUpKeepsLooking) {
  Air air;
  SondeHunt h;
  uint32_t now = 1000;
  h.begin(now);
  EXPECT_EQ(hunt(h, air, now, 60000), 0u);
  EXPECT_GE(h.rounds(), 3);
}

TEST(Sonde, WhereItLands) {
  // Up at 5 m/s to 25 km in a wind that grows with the height, down again.
  SondeFall fall;
  Rs41Fix x = {};
  x.placed = true;
  double lat = 50, lon = 20;
  float h = 200;
  auto wind = [](float h) { return 5 + h / 1000; };
  auto go = [&](float up) { h += up; lon += wind(h) / (111320 * cos(lat * M_PI / 180)); x.lat = lat; x.lon = lon; x.alt = h; x.east = wind(h); x.north = 0; x.up = up; fall.add(x); };
  while (h < 25000) go(5);
  double la, lo;
  float s;
  ASSERT_TRUE(fall.land(x, 200, la, lo, s));
  EXPECT_GT(lo, lon);                 // still going up: further on
  double at15 = 0, at15lon = 0;
  while (h > 200) {
    go(-6 / sqrtf(expf(-h / 7600)));
    if (!at15 && h < 15000) { ASSERT_TRUE(fall.land(x, 200, la, lo, s)); at15 = lo; at15lon = lon; }
  }
  EXPECT_NEAR(at15, lon, (lon - at15lon) * 0.05);   // within a twentieth of the way it still went
  x.up = 0;
  EXPECT_FALSE(fall.land(x, 200, la, lo, s));
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
