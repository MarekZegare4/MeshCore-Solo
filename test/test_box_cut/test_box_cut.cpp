#include <gtest/gtest.h>
#include <random>
#include <vector>
#include "../../examples/companion_radio/ui-lvgl/BoxCut.h"
#include "../../examples/companion_radio/ui-lvgl/ScanWait.h"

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


// ScanWait.h against the panel itself, line by line: each round it shows whole
// pictures, never the top of one and the rest of another.
static bool tears(int at, int a, int b, float run, int lines) {
  const float per = run / (b - a + 1);           // the panel's lines a sent one takes
  int seen[3] = { 0, 0, 0 };                     // of each round: 1 an old line, 2 a new one, 3 both
  for (int t = 0; t < 2 * lines; t++) {
    const int line = (at + t) % lines, round = (at + t) / lines;
    if (line < a || line > b) continue;
    seen[round] |= t > (line - a + 1) * per ? 2 : 1;
  }
  return seen[0] == 3 || seen[1] == 3 || seen[2] == 3;
}
TEST(ScanWait, NothingItLetsThroughTears) {
  struct P { int lines; float whole, piece; } panels[] = { { 325, 165.5f, 0.65f }, { 334, 306, 1.1f } };   // the L2's, the X2's: the lines a whole picture takes, and may take more a piece
  for (const P& p : panels)
    for (int a = 0; a < 320; a += 13)
      for (int b = a; b < 320; b += 9)
        for (int w : { 20, 120, 240 }) {
          const float least = p.whole * (b - a + 1) / 320 * w / 240, most = least + ((b - a) / 12 + 1) * p.piece + 1.2f;
          int open = 0;
          for (int at = 0; at < p.lines; at++) {
            if (!scanwait::clearOf(at, a, b, (int)least, (int)most + 1, p.lines)) continue;
            open++;
            for (float run : { least, (least + most) / 2, most })
              for (int late : { 0, 5 })
                ASSERT_FALSE(tears((at + late) % p.lines, a, b, run, p.lines)) << a << "-" << b << " from " << at << " in " << run << " of " << p.lines << ", late by " << late;
          }
          EXPECT_GT(open, 0) << a << "-" << b << " never sent";
        }
}
TEST(ScanWait, WaitsNoLongerThanItHasTo) {
  const int from = scanwait::from(0, 319, 165);
  EXPECT_TRUE(scanwait::clearOf(from, 0, 319, 165, 185, 325));
  EXPECT_FALSE(scanwait::clearOf(from - 1, 0, 319, 165, 185, 325));
  int open = 0;
  for (int at = 0; at < 325; at++) open += scanwait::clearOf(at, 0, 319, 165, 185, 325);
  EXPECT_GT(open, 325 * 2 / 5);
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
