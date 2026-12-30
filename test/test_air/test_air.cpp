// Who is in the air (src/helpers/air/AirTraffic.h): the protocols as they
// are described by EASA (ADS-L 4 SRD-860), by FANET's authors and, ADS-B, by
// "The 1090 Megahertz Riddle" (J. Sun), whose packets these are; and the table.
#include <gtest/gtest.h>
#include <random>
#include <string>
#include <vector>
#include <helpers/air/AirPack.h>

using namespace air;

namespace {
Report flying() {
  Report r;
  blank(r);
  r.id = 0x3D1A2B;
  r.placed = true;
  r.lat = 49712345; r.lon = 20034567;
  r.alt = 1843; r.speed = 27.5f; r.climb = 2.375f; r.track = 214;
  return r;
}
}

// The specification's own examples.
TEST(Adsl, ExponentsAsInTheSpecification) {
  EXPECT_EQ(Adsl::expo(0x0140, 12), 320u);              // 0 m
  EXPECT_EQ(Adsl::expo(0x0528, 12), 1320u);             // 1000 m
  EXPECT_EQ(Adsl::expo(0xC4, 6) * 0.25f, 120);
  EXPECT_EQ(Adsl::expo(0xFE, 6) * 0.25f, 236);
  EXPECT_EQ(Adsl::expo(0x48, 6) * 0.125f, 10);
  EXPECT_EQ(Adsl::expo(0xFE, 6) * 0.125f, 118);
  EXPECT_EQ(pack::expo(1320, 12), 0x0528u);
  EXPECT_EQ(pack::expo(480, 6), 0xC4u);
  for (uint32_t v = 0; v < 0x4000; v++) ASSERT_EQ(pack::expo(Adsl::expo(v, 12), 12), v);
}

// The check and the scrambling against the specification's sample code.
TEST(Adsl, CheckAndScramblingAsInTheSpecification) {
  struct Spec {
    static uint32_t pass(uint32_t crc, uint8_t in) { crc |= in; for (int b = 0; b < 8; b++) { if (crc & 0x80000000) crc ^= 0xFFFA0480; crc <<= 1; } return crc; }
    static uint32_t crc(const uint8_t* d, size_t n) { uint32_t c = 0; for (size_t i = 0; i < n; i++) c = pass(c, d[i]); for (int i = 0; i < 3; i++) c = pass(c, 0); return c >> 8; }
    static void encrypt(uint32_t* data, uint32_t n, const uint32_t* key, uint32_t round) {
      uint32_t z, y = data[0], sum = 0, e, p, q;
      auto MX = [&]() { return ((z >> 5 ^ y << 2) + (y >> 3 ^ z << 4)) ^ ((sum ^ y) + (key[(p & 3) ^ e] ^ z)); };
      z = data[n - 1];
      q = round;
      while (q-- > 0) {
        sum += 0x9e3779b9;
        e = sum >> 2 & 3;
        for (p = 0; p < n - 1; p++) { y = data[p + 1]; data[p] += MX(); z = data[p]; }
        y = data[0];
        data[n - 1] += MX();
        z = data[n - 1];
      }
    }
  };
  std::mt19937 rnd(1);
  const uint32_t key[4] = {};
  for (int t = 0; t < 200; t++) {
    uint32_t a[5], b[5], c[5];
    for (int i = 0; i < 5; i++) a[i] = b[i] = c[i] = rnd();
    EXPECT_EQ(Adsl::crc((uint8_t*)a, 20), Spec::crc((uint8_t*)a, 20));
    Spec::encrypt(a, 5, key, 6);
    Adsl::scramble(b, 5);
    EXPECT_EQ(0, memcmp(a, b, 20));
    Adsl::unscramble(b, 5);
    EXPECT_EQ(0, memcmp(b, c, 20));
  }
}
TEST(Adsl, SyncIsTheLastOfThePreambleAndTheWordInHalves) {
  const uint8_t w[2] = { 0x72, 0x4B };
  EXPECT_EQ(Adsl::sync()[0], 0x99);
  for (int i = 0; i < 16; i++) EXPECT_EQ(Adsl::sync()[1 + i / 4] >> (6 - 2 * (i % 4)) & 3, w[i / 8] >> (7 - i % 8) & 1 ? 1 : 2);
}

TEST(Adsl, Traffic) {
  for (const bool clear : { false, true }) for (const int s : { 1, -1 }) {
    Report x = flying(), r;
    x.climb *= s; x.lat *= s; x.lon *= s;
    uint8_t h[Adsl::HALVES];
    pack::adsl(x, 6, 4, h, clear);
    ASSERT_TRUE(Adsl::read(h, sizeof(h), r));
    EXPECT_EQ(r.id, x.id);
    EXPECT_FALSE(r.random);
    EXPECT_EQ(r.kind, GLIDER);
    EXPECT_EQ(r.trouble, FINE);
    EXPECT_NEAR(r.lat, x.lat, 6);
    EXPECT_NEAR(r.lon, x.lon, 11);
    EXPECT_EQ(r.alt, 1843);
    EXPECT_NEAR(r.speed, 27.5f, 0.26f);
    EXPECT_NEAR(r.climb, x.climb, 0.01f);
    EXPECT_NEAR(r.track, 214, 1);
    EXPECT_FALSE(r.ground);
  }
}
TEST(Adsl, WhatItDoesntKnow) {
  Report x = flying(), r;
  x.placed = false;
  x.alt = NO_ALT; x.speed = x.climb = NAN;
  uint8_t h[Adsl::HALVES];
  pack::adsl(x, 0, 31, h);
  ASSERT_TRUE(Adsl::read(h, sizeof(h), r));
  EXPECT_TRUE(r.random);
  EXPECT_FALSE(r.placed);
  EXPECT_EQ(r.alt, NO_ALT);
  EXPECT_TRUE(isnan(r.speed));
  EXPECT_TRUE(isnan(r.climb));
  EXPECT_EQ(r.track, -1);
  EXPECT_EQ(r.kind, UNKNOWN);
}
// A half gone wrong is found and put right; a bit turned over whole is refused.
TEST(Adsl, Damage) {
  std::mt19937 rnd(2);
  Report x = flying(), r;
  uint8_t h[Adsl::HALVES], b[Adsl::HALVES];
  pack::adsl(x, 6, 4, h);
  for (int n = 1; n <= 8; n++) for (int t = 0; t < 20; t++) {
    memcpy(b, h, sizeof(b));
    bool hit[200] = {};
    for (int i = 0; i < n;) { const int k = rnd() % 200; if (hit[k]) continue; hit[k] = true; i++; b[k / 4] ^= 1 << (6 - 2 * (k % 4) + rnd() % 2); }
    ASSERT_TRUE(Adsl::read(b, sizeof(b), r)) << n;
    ASSERT_EQ(r.id, x.id);
  }
  for (int k = 8; k < 200; k++) { memcpy(b, h, sizeof(b)); b[k / 4] ^= 3 << (6 - 2 * (k % 4)); EXPECT_FALSE(Adsl::read(b, sizeof(b), r)); }
  int heard = 0;
  for (int t = 0; t < 20000; t++) { for (uint8_t& v : b) v = rnd(); heard += Adsl::read(b, sizeof(b), r); }
  EXPECT_EQ(heard, 0);
  EXPECT_FALSE(Adsl::read(h, sizeof(h) - 1, r));
}

TEST(Fanet, Flying) {
  Report x = flying(), r;
  uint8_t p[40];
  x.id = 0x110234;
  const int n = pack::fanetFlying(x, 1, p);
  ASSERT_TRUE(Fanet::read(p, n, r));
  EXPECT_EQ(r.id, 0x110234u);
  EXPECT_EQ(r.kind, PARA);
  EXPECT_NEAR(r.lat, x.lat, 6);
  EXPECT_NEAR(r.lon, x.lon, 11);
  EXPECT_EQ(r.alt, 1843);
  EXPECT_NEAR(r.speed, 27.5f, 0.7f);   // by five half km/h
  EXPECT_NEAR(r.climb, 2.4f, 0.01f);
  EXPECT_NEAR(r.track, 214, 2);
  x.alt = 3172; x.climb = -8.5f;
  ASSERT_TRUE(Fanet::read(p, pack::fanetFlying(x, 2, p), r));
  EXPECT_EQ(r.alt, 3172);
  EXPECT_NEAR(r.climb, -8.5f, 0.01f);
  EXPECT_EQ(r.kind, HANG);
}
// By hand, off the description: no encoder of ours in it.
TEST(Fanet, ByHand) {
  // 45.5 N 7.25 W, a glider at 4 * 700 m, 5 * 40 half km/h, -1.2 m/s, east; an address to somebody and a signature before it.
  const int32_t la = lround(45.5 * 93206), lo = lround(-7.25 * 46603);
  const uint8_t p[] = { 0x80 | 1, 0x0A, 0x34, 0x12, 0x30, 1, 2, 3, 9, 9, 9, 9, (uint8_t)la, (uint8_t)(la >> 8), (uint8_t)(la >> 16), (uint8_t)lo, (uint8_t)(lo >> 8), (uint8_t)(lo >> 16),
                        0xBC, 0xCA, 0xA8, 0x74, 64 };
  Report r;
  ASSERT_TRUE(Fanet::read(p, sizeof(p), r));
  EXPECT_EQ(r.id, 0x0A1234u);
  EXPECT_EQ(r.kind, GLIDER);
  EXPECT_EQ(r.alt, 2800);
  EXPECT_NEAR(r.lat, 45500000, 6);
  EXPECT_NEAR(r.lon, -7250000, 11);
  EXPECT_NEAR(r.speed * 3.6f, 100, 0.1f);
  EXPECT_NEAR(r.climb, -1.2f, 0.01f);
  EXPECT_EQ(r.track, 90);
  for (int n = 0; n < (int)sizeof(p); n++) EXPECT_FALSE(Fanet::read(p, n, r)) << n;
}
TEST(Fanet, NamesPeopleAndStations) {
  Report x = flying(), r;
  uint8_t p[60];
  ASSERT_TRUE(Fanet::read(p, pack::fanetName(0x110234, "Za\xC5\xBC\xC3\xB3\xC5\x82\xC4\x87 g\xC4\x99\xC5\x9Bl\xC4\x85 ja\xC5\xBA\xC5\x84", p), r));
  EXPECT_STREQ(r.name, "Za\xC5\xBC\xC3\xB3\xC5\x82\xC4\x87 g\xC4\x99\xC5\x9Bl\xC4\x85");
  EXPECT_FALSE(r.placed);
  EXPECT_FALSE(Fanet::read(p, pack::fanetName(0x110234, "\x01\xFF\xC3", p), r));
  ASSERT_TRUE(Fanet::read(p, pack::fanetGround(x, 14, p), r));
  EXPECT_EQ(r.kind, PERSON);
  EXPECT_EQ(r.trouble, DISTRESS);
  x.celsius = -3.5f; x.wind_from = 270; x.wind = 4; x.gust = 9.5f;
  ASSERT_TRUE(Fanet::read(p, pack::fanetStation(x, p), r));
  EXPECT_EQ(r.kind, STATION);
  EXPECT_EQ(r.wind_from, 270);
  EXPECT_NEAR(r.wind, 4, 0.06f);
  EXPECT_NEAR(r.gust, 9.5f, 0.3f);
  EXPECT_NEAR(r.celsius, -3.5f, 0.01f);
}
TEST(Fanet, Anything) {   // never past the end of it (the sanitizer looks)
  std::mt19937 rnd(3);
  for (int t = 0; t < 50000; t++) {
    const int n = rnd() % 30;
    std::vector<uint8_t> p(n);
    for (uint8_t& b : p) b = rnd();
    if (n) p[0] = p[0] & 0x80 | rnd() % 11;
    Report r;
    if (Fanet::read(p.data(), n, r)) EXPECT_TRUE(r.placed || r.name[0]);
  }
}

namespace {
std::vector<uint8_t> bytes(const char* hex) {
  std::vector<uint8_t> h;
  for (; hex[0]; hex += 2) h.push_back((uint8_t)std::stoi(std::string(hex, 2), nullptr, 16));
  return h;
}
bool heard(const char* hex, Report& r) { const std::vector<uint8_t> h = bytes(hex); return Adsb::read(h.data(), (int)h.size(), r); }
}

TEST(Adsb, WhoItIs) {
  Report r;
  ASSERT_TRUE(heard("8D4840D6202CC371C32CE0576098", r));
  EXPECT_EQ(r.id, 0x4840D6u);
  EXPECT_STREQ(r.name, "KLM1023");
  EXPECT_TRUE(r.adsb);
  EXPECT_FALSE(r.placed);
}
TEST(Adsb, WhereByTwo) {
  Table t;
  Report r;
  ASSERT_TRUE(heard("8D40621D58C386435CC412692AD6", r));
  EXPECT_EQ(r.cpr, 2);
  EXPECT_EQ(t.add(r, 1000, -90, 0), 0);
  EXPECT_FALSE(t.at(0).is.placed);          // not by one alone
  ASSERT_TRUE(heard("8D40621D58C382D690C8AC2863A7", r));
  t.add(r, 5000, -90, 0);
  ASSERT_TRUE(t.at(0).is.placed);
  EXPECT_NEAR(t.at(0).is.lat, 52257202, 3);
  EXPECT_NEAR(t.at(0).is.lon, 3919373, 3);
  EXPECT_EQ(t.at(0).is.alt, 11582);         // 38000 ft
  Table late;
  ASSERT_TRUE(heard("8D40621D58C386435CC412692AD6", r));
  late.add(r, 1000, -90, 0);
  ASSERT_TRUE(heard("8D40621D58C382D690C8AC2863A7", r));
  late.add(r, 1001 + Table::PAIR_MS + 1, -90, 0);
  EXPECT_FALSE(late.at(0).is.placed);
}
TEST(Adsb, WhereByYou) {
  Report r;
  const int32_t me[2] = { 52258000, 3918000 };
  Table t;
  ASSERT_TRUE(heard("8D40621D58C382D690C8AC2863A7", r));
  t.add(r, 1000, -90, 0, me);
  EXPECT_NEAR(t.at(0).is.lat, 52257202, 3);
  EXPECT_NEAR(t.at(0).is.lon, 3919373, 3);
  // on the ground
  const int32_t field[2] = { 51990000, 4375000 };
  ASSERT_TRUE(heard("8C4841753A9A153237AEF0F275BE", r));
  EXPECT_TRUE(r.ground);
  EXPECT_NEAR(r.speed, 17 * Adsb::KNOT, 0.01);
  EXPECT_EQ(r.track, 92);
  t.add(r, 1000, -90, 0, field);
  EXPECT_NEAR(t.at(1).is.lat, 52320561, 3);
  EXPECT_NEAR(t.at(1).is.lon, 4735735, 3);
}
TEST(Adsb, HowItMoves) {
  Report r;
  ASSERT_TRUE(heard("8D485020994409940838175B284F", r));
  EXPECT_NEAR(r.speed, 159.2f * Adsb::KNOT, 0.05);
  EXPECT_EQ(r.track, 183);
  EXPECT_NEAR(r.climb, -832 * 0.3048f / 60, 0.01);
  EXPECT_EQ(r.over, 168);                   // 550 ft
  ASSERT_TRUE(heard("8DA05F219B06B6AF189400CBC33F", r));   // through the air
  EXPECT_NEAR(r.speed, 375 * Adsb::KNOT, 0.05);
  EXPECT_EQ(r.track, 243);
  EXPECT_NEAR(r.climb, -2304 * 0.3048f / 60, 0.01);
}
// All of the world, there and back; and put together from what it says in turn.
TEST(Adsb, ThereAndBack) {
  std::mt19937 rng(5);
  for (int i = 0; i < 20000; i++) {
    Report r, a;
    blank(r);
    r.id = 0x480000 + i;
    r.lat = (int32_t)(rng() % 170000001) - 85000000;
    r.lon = (int32_t)(rng() % 359000001) - 179500000;
    r.alt = rng() % 12000; r.over = -60; r.speed = 230; r.track = rng() % 360; r.climb = -7.5f;
    strcpy(r.name, "LOT3KT");
    r.kind = HEAVY;
    uint8_t h[Adsb::BYTES];
    Table t;
    int at = -1;
    const int first = rng() & 1;
    for (int what : { 4, 19 }) { pack::adsb(r, what, 3, false, h); ASSERT_TRUE(Adsb::read(h, sizeof(h), a)); at = t.add(a, 1000, -90, 40); }
    for (int k = 0; k < 2; k++) { pack::adsb(r, 11, 3, k ^ first, h); ASSERT_TRUE(Adsb::read(h, sizeof(h), a)); t.add(a, 2000 + k, -90, 40); }
    const Report& s = t.at(at).is;
    if (!s.placed) continue;                // passed from zone to zone: the next two tell
    EXPECT_NEAR(s.lat, r.lat, 60) << i;
    EXPECT_NEAR(s.lon, r.lon, 60 / cos(r.lat * M_PI / 180e6)) << i;
    EXPECT_NEAR(s.alt, r.alt - 60 - 40, 9);
    EXPECT_NEAR(s.climb, r.climb, 0.2);
    EXPECT_NEAR(s.speed, 230, 1);
    EXPECT_STREQ(s.name, "LOT3KT");
    EXPECT_EQ(s.kind, HEAVY);
    pack::adsb(r, 7, 3, first, h);          // landed
    ASSERT_TRUE(Adsb::read(h, sizeof(h), a));
    t.add(a, 3000, -90, 40);
    EXPECT_TRUE(t.at(at).is.ground);
    EXPECT_NEAR(t.at(at).is.lat, r.lat, 60) << i;
  }
}
TEST(Adsb, Trouble) {
  Table t;
  Report r, a;
  blank(r);
  r.id = 5; r.lat = 50061430; r.lon = 19936580; r.alt = 900; r.trouble = DISTRESS;
  const int32_t me[2] = { 50000000, 20000000 };
  uint8_t h[Adsb::BYTES];
  pack::adsb(r, 28, 0, false, h);
  ASSERT_TRUE(Adsb::read(h, sizeof(h), a));
  t.add(a, 1000, -90, 0, me);
  pack::adsb(r, 11, 0, false, h);
  ASSERT_TRUE(Adsb::read(h, sizeof(h), a));
  t.add(a, 2000, -90, 0, me);
  EXPECT_EQ(t.at(0).is.trouble, DISTRESS);  // a place doesn't end it
  t.add(a, 2000 + Table::TROUBLE_MS, -90, 0, me);
  EXPECT_EQ(t.at(0).is.trouble, FINE);
}
TEST(Adsb, Damage) {
  const std::vector<uint8_t> h = bytes("8D4840D6202CC371C32CE0576098");
  Report r;
  for (int i = 5; i < 112; i++) {
    std::vector<uint8_t> d = h;
    d[i / 8] ^= 0x80 >> i % 8;
    ASSERT_TRUE(Adsb::read(d.data(), 14, r)) << i;
    EXPECT_TRUE(r.mended);
    EXPECT_STREQ(r.name, "KLM1023");
    Table t;
    EXPECT_EQ(t.add(r, 1000, -90, 0), -1);  // a stranger: noise can look so
    ASSERT_TRUE(Adsb::read(h.data(), 14, r));
    EXPECT_FALSE(r.mended);
    EXPECT_EQ(t.add(r, 1000, -90, 0), 0);
    ASSERT_TRUE(Adsb::read(d.data(), 14, r));
    EXPECT_EQ(t.add(r, 1000, -90, 0), 0);
    d[(i / 8 + 3) % 14] ^= 0x11;
    EXPECT_FALSE(Adsb::read(d.data(), 14, r) && !r.mended) << i;
  }
  EXPECT_FALSE(Adsb::read(h.data(), 13, r));
  std::mt19937 rng(9);
  std::vector<uint8_t> d(14);
  for (int i = 0; i < 1000000; i++) { for (uint8_t& b : d) b = rng(); EXPECT_FALSE(Adsb::read(d.data(), 14, r) && !r.mended); }
}
TEST(Adsb, Gate) {   // finds the noise, and stays by it
  Gate g;
  g.begin(0);
  std::mt19937 rng(2);
  for (int noise : { -98, -84, -99 }) {
    for (uint32_t i = 0; i < 6000; i++) {
      static uint32_t now = 0;
      now += 10;
      const double each = 30 * pow(2.2, noise + 3 - g.dbm());   // a second
      g.tick((int)(each / 100) + (rng() % 1000 < fmod(each / 100, 1) * 1000), now);
    }
    EXPECT_NEAR(g.dbm(), noise + 3, 2) << noise;
  }
}

TEST(Heard, OneEntryEach) {
  Table t;
  Report x = flying();
  x.adsl = true;
  EXPECT_EQ(t.add(x, 1000, -90, 40), 0);
  EXPECT_EQ(t.at(0).is.alt, 1803);       // over the sea
  x.adsl = false;                        // on the other one: the same
  EXPECT_EQ(t.add(x, 2000, -90, 40), 0);
  EXPECT_EQ(t.at(0).is.alt, 1843);
  Report n;
  blank(n);
  n.id = x.id;
  strcpy(n.name, "Ewa");
  EXPECT_EQ(t.add(n, 3000, -80, 40), 0);
  EXPECT_TRUE(t.at(0).is.placed);
  x.kind = UNKNOWN;
  t.add(x, 12000, -80, 40);
  EXPECT_STREQ(t.at(0).is.name, "Ewa");
  EXPECT_EQ(t.at(0).ways, 2);
  x.random = true;
  EXPECT_EQ(t.add(x, 13000, -80, 40), 1);
  EXPECT_FALSE(t.expire(100000));
  EXPECT_TRUE(t.expire(12000 + Table::GONE_MS + 1));
  EXPECT_EQ(t.count(), 1);
  EXPECT_TRUE(t.at(0).is.random);
}
TEST(Heard, FullTheQuietestGoes) {
  Table t;
  Report x = flying();
  for (int i = 0; i < Table::MAX; i++) { x.id = i + 1; t.add(x, 1000 + i, -90, 0); }
  x.id = 1;
  t.add(x, 5000, -90, 0);
  x.id = 999;
  t.add(x, 6000, -90, 0);
  EXPECT_EQ(t.count(), (int)Table::MAX);
  EXPECT_EQ(t.find(2, false), -1);
  EXPECT_GE(t.find(1, false), 0);
}
TEST(Heard, Turns) {
  Turns t;
  t.begin(Turns::ALL, 0);
  uint32_t each[PROTOS] = {};
  for (uint32_t now = 0; now < 186000; now += 10) { t.tick(now); each[t.proto()] += 10; }
  for (int p = 0; p < PROTOS; p++) EXPECT_NEAR(each[p], 10 * Turns::lasts((Proto)p), 300) << p;
  t.begin(Turns::ONLY_FANET, 0);
  EXPECT_FALSE(t.tick(1000000));
  EXPECT_EQ(t.proto(), FANET);
  t.begin(Turns::ONLY_ADSB, 0);
  EXPECT_FALSE(t.tick(1000000));
  EXPECT_EQ(t.proto(), ADSB);
}

int main(int argc, char** argv) { ::testing::InitGoogleTest(&argc, argv); return RUN_ALL_TESTS(); }
