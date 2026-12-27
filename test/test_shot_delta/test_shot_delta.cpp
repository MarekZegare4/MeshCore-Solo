#include <gtest/gtest.h>
#include <random>
#include <vector>
#include "../../examples/companion_radio/ShotDelta.h"

// The live view's delta frames (ShotDelta.h): what the site's serial.js and
// tools/companion.py do with one gives the new picture back from the old.

using Px = std::vector<uint16_t>;

static std::vector<uint8_t> code(const Px& now, Px& was, int w) {
  ShotDelta c{};
  std::vector<uint8_t> out, q(ShotDelta::rowMax(w) + 4, 0xEE);
  for (size_t at = 0; at < now.size(); at += w) {
    const int len = c.row(&now[at], &was[at], w, q.data());
    EXPECT_LE(len, ShotDelta::rowMax(w));
    out.insert(out.end(), q.begin(), q.begin() + len);
  }
  return out;
}
static Px decode(const std::vector<uint8_t>& d, Px px) {
  size_t o = 0;
  for (size_t i = 0; i < d.size();) {
    const uint8_t c = d[i++];
    auto pixel = [&] { const uint16_t v = d.at(i) | d.at(i + 1) << 8; i += 2; return v; };
    if (c < 0x80) for (int k = 0; k <= c; k++) px.at(o++) = pixel();
    else if (c < 0xC0) { const uint16_t v = pixel(); for (int k = 0; k < c - 0x7E; k++) px.at(o++) = v; }
    else if (c < 0xFF) o += c - 0xBF;
    else o += pixel();
  }
  EXPECT_LE(o, px.size());
  return px;
}
static size_t check(const Px& was, const Px& now, int w) {
  Px kept = was;
  const auto d = code(now, kept, w);
  EXPECT_EQ(kept, now) << "the kept copy is the new frame";
  EXPECT_EQ(decode(d, was), now);
  return d.size();
}

TEST(ShotDelta, NothingChangedIsNothing) {
  const Px a(320 * 240, 0x1234);
  EXPECT_EQ(check(a, a, 320), 0u);
}

TEST(ShotDelta, OnlyTheLastPixel) {   // past more than one skip of 65535
  Px a(320 * 240, 7), b = a;
  b.back() = 9;
  EXPECT_LE(check(a, b, 320), 10u);
}

TEST(ShotDelta, AFewPixelsCostAFewBytes) {
  Px a(320 * 240), b;
  for (size_t i = 0; i < a.size(); i++) a[i] = i * 31;   // no runs in it
  b = a;
  for (int y = 100; y < 110; y++) for (int x = 50; x < 60; x++) b[y * 320 + x] = 0xFFFF;
  EXPECT_LT(check(a, b, 320), 100u);
}

TEST(ShotDelta, AnyPictureComesBack) {
  std::mt19937 r(1);
  for (int round = 0; round < 400; round++) {
    const int w = 1 + r() % 480, h = 1 + r() % 12, colours = 1 + r() % 4, change = r() % 101;
    Px a(w * h), b;
    for (auto& p : a) p = r() % colours * 0x1111;
    b = a;
    for (auto& p : b) if ((int)(r() % 100) < change) p = r() % 8 ? r() % colours * 0x1111 : r();
    check(a, b, w);
  }
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
