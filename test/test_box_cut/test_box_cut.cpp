#include <gtest/gtest.h>
#include <random>
#include <vector>
#include "../../examples/companion_radio/ui-lvgl/BoxCut.h"

// What the X2's next picture brings over from the last one (ScanFlush.h):
// every pixel the new frame doesn't draw, each once, and none that it does.

using boxcut::Box;

static std::vector<Box> cutOut(const Box& b, const std::vector<Box>& cut) {
  std::vector<Box> out;
  auto each = [&](const Box& p) { out.push_back(p); };
  boxcut::outside(b, cut.data(), (int)cut.size(), each);
  return out;
}

TEST(BoxCut, NothingDrawnKeepsAllAllDrawnKeepsNothing) {
  EXPECT_EQ(cutOut({ 0, 0, 9, 9 }, {}).size(), 1u);
  EXPECT_EQ(cutOut({ 0, 0, 9, 9 }, { { 20, 20, 30, 30 } }).size(), 1u);
  EXPECT_TRUE(cutOut({ 0, 0, 9, 9 }, { { 0, 0, 9, 9 } }).empty());
  EXPECT_TRUE(cutOut({ 0, 0, 9, 9 }, { { 0, 0, 9, 4 }, { -3, 5, 20, 20 } }).empty());   // two together
}

TEST(BoxCut, AScreenMovingInLeavesOnlyTheStripItUncovered) {
  const auto out = cutOut({ 0, 24, 319, 211 }, { { 0, 25, 319, 211 } });
  ASSERT_EQ(out.size(), 1u);
  EXPECT_EQ(out[0].y1, 24);
  EXPECT_EQ(out[0].y2, 24);
}

TEST(BoxCut, EveryPixelOnceAndNoneDrawnAnyway) {
  std::mt19937 rnd(7);
  auto box = [&] {
    int16_t a = rnd() % 40, b = rnd() % 40, c = rnd() % 30, d = rnd() % 30;
    return Box{ std::min(a, b), std::min(c, d), std::max(a, b), std::max(c, d) };
  };
  auto in = [](const Box& b, int x, int y) { return x >= b.x1 && x <= b.x2 && y >= b.y1 && y <= b.y2; };
  for (int turn = 0; turn < 2000; turn++) {
    const Box b = box();
    std::vector<Box> cut(rnd() % 6);
    for (Box& c : cut) c = box();
    const auto out = cutOut(b, cut);
    for (int y = 0; y < 30; y++) for (int x = 0; x < 40; x++) {
      bool want = in(b, x, y);
      for (const Box& c : cut) want = want && !in(c, x, y);
      int got = 0;
      for (const Box& p : out) got += in(p, x, y);
      ASSERT_EQ(got, want ? 1 : 0) << turn << " " << x << "," << y;
    }
  }
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
