#include <gtest/gtest.h>

#include <vector>

// One-button gestures (examples/companion_radio/ui-new/OneButton.h): timed
// live, and replayed from edges caught while the loop stood still (an e-ink
// refresh), where each edge comes late but with the time it happened.
#include "../../examples/companion_radio/ui-new/OneButton.h"

namespace {
using G = OneButton::Gesture;

struct Rig {
  OneButton b;
  std::vector<G> got;
  void edge(bool pressed, uint32_t at) { b.feedEdge(pressed, at, [this](G g) { got.push_back(g); }); }
  void tick(uint32_t now) { G g = b.update(b.level(), now); if (g != OneButton::NONE) got.push_back(g); }
};
}

TEST(OneButton, LiveClickWaitsForTheDoubleWindow) {
  OneButton b;
  EXPECT_EQ(b.update(true, 1000), OneButton::NONE);
  EXPECT_EQ(b.update(false, 1100), OneButton::NONE);
  EXPECT_EQ(b.update(false, 1100 + OneButton::CLICK_GAP_MS - 1), OneButton::NONE);
  EXPECT_EQ(b.update(false, 1100 + OneButton::CLICK_GAP_MS), OneButton::CLICK);
}

TEST(OneButton, LiveDoubleAndLong) {
  OneButton b;
  b.update(true, 1000); b.update(false, 1080);
  b.update(true, 1200); b.update(false, 1280);
  EXPECT_EQ(b.update(false, 1280 + OneButton::CLICK_GAP_MS), OneButton::DOUBLE);
  b.update(true, 3000);
  EXPECT_EQ(b.update(false, 3000 + OneButton::LONG_MS), OneButton::LONG);
}

// Two clicks 500 ms apart, both inside one blocking refresh and replayed
// together afterwards: two clicks, not one double.
TEST(OneButton, ReplayedClicksKeepTheirGap) {
  Rig r;
  r.edge(true, 1000); r.edge(false, 1080);
  r.edge(true, 1500); r.edge(false, 1580);
  r.tick(2500);
  EXPECT_EQ(r.got, (std::vector<G>{ OneButton::CLICK, OneButton::CLICK }));
}

TEST(OneButton, ReplayedDoubleStaysADouble) {
  Rig r;
  r.edge(true, 1000); r.edge(false, 1080);
  r.edge(true, 1200); r.edge(false, 1280);
  r.tick(2500);
  EXPECT_EQ(r.got, (std::vector<G>{ OneButton::DOUBLE }));
}

// A hold that began and ended during a refresh: as long as it was, not as long
// as the loop saw it.
TEST(OneButton, ReplayedHoldIsLong) {
  Rig r;
  r.edge(true, 1000); r.edge(false, 1000 + OneButton::LONG_MS + 100);
  r.tick(5000);
  EXPECT_EQ(r.got, (std::vector<G>{ OneButton::LONG }));
}

TEST(OneButton, ReplayedShortPressIsNotLong) {
  Rig r;
  r.edge(true, 1000);
  r.tick(1900);   // the loop was away 900 ms: the press itself was 100 ms
  r.edge(false, 1100);
  r.tick(1900 + OneButton::CLICK_GAP_MS);
  EXPECT_EQ(r.got, (std::vector<G>{ OneButton::CLICK }));
}

// The SOS hold still fires on a held button, between edges.
TEST(OneButton, HeldThroughToSos) {
  Rig r;
  r.edge(true, 1000);
  r.tick(1000 + OneButton::VERY_LONG_MS);
  r.tick(1000 + OneButton::HOLD_SOS_MS);
  r.edge(false, 1000 + OneButton::HOLD_SOS_MS + 500);
  r.tick(9000);
  EXPECT_EQ(r.got, (std::vector<G>{ OneButton::VERY_LONG, OneButton::HOLD_SOS }));
}

// A release the debounce dropped (a tap shorter than DEBOUNCE_MS) is taken
// from level() once the loop comes round, not left as a stuck press.
TEST(OneButton, DroppedReleaseIsTakenLater) {
  Rig r;
  r.edge(true, 1000);
  r.edge(false, 1010);   // inside the debounce: not taken now
  r.tick(1040);          // the level has held: the release
  r.tick(1040 + OneButton::CLICK_GAP_MS);
  EXPECT_EQ(r.got, (std::vector<G>{ OneButton::CLICK }));
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
