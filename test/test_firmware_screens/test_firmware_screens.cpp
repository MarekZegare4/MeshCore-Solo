#include "../firmware/Harness.h"

// The ui-new screens driven by keys on the whole firmware
// (test/firmware/Harness.h): "open" puts one up, "key" presses, "ui" says
// which one shows.

using namespace fw;

static void key(const char* name, int times = 1) {
  while (times--) {
    ASSERT_EQ(cli(std::string("key ") + name), "OK");
    pass(200);
  }
}
static std::string screen() { return split(hook("ui"), '|')[0]; }

// Home's pages in the order they turn, from the clock round to it again.
static std::string homePages() {
  cli("open home");
  pass(200);
  for (int i = 0; i < 15 && screen() != "home/clock"; i++) key("right");
  std::string all, last;
  for (int i = 0; i < 20; i++) {
    if (screen() != last) all += screen().substr(5) + " ";   // the dial's own cursor takes a key at times
    last = screen();
    key("right");
    if (screen() == "home/clock") break;
  }
  return all;
}

class Screens : public ::testing::Test {
protected:
  void SetUp() override { ASSERT_EQ(cli("screen on"), "OK"); pass(500); }
  void TearDown() override { cli("open home"); pass(200); }
};

static void openHomePagesSetting() {
  ASSERT_EQ(cli("open settings"), "OK");
  key("down", 2);     // Display, Sound, Home Pages
  key("enter");
  key("down");        // the first page: the clock
}
TEST_F(Screens, AMovedHomePageKeepsTheCursor) {
  const std::string before = homePages();
  const auto was = split(before, ' ');
  ASSERT_GE(was.size(), 5u) << before;
  openHomePagesSetting();
  key("right", 2);    // two rows down, the cursor with it: not down and back
  key("cancel");
  const auto now = split(homePages(), ' ');
  EXPECT_EQ(now[1], was[3]);   // two pages are before the clock now
  EXPECT_EQ(now[now.size() - 3], was[1]);
  EXPECT_EQ(now[now.size() - 2], was[2]);
  openHomePagesSetting();
  key("down", 2);     // the clock's row now
  key("left", 2);
  key("cancel");
  EXPECT_EQ(homePages(), before);
}

TEST_F(Screens, LiveSharesTargetPickerGoesBackAndKeepsTheChange) {
  ASSERT_EQ(cli("open live-share"), "OK");
  const std::string before = get("share.stop");
  key("down", 2);     // Track, Auto, Stop after
  key("right");
  key("down");        // To
  key("enter");
  ASSERT_EQ(screen(), "messages");
  key("cancel");
  EXPECT_EQ(screen(), "live-share");
  EXPECT_NE(get("share.stop"), before);
  key("up");          // the cursor stayed on To
  key("left");
  key("cancel");
  EXPECT_EQ(get("share.stop"), before);
}

FIRMWARE_TEST_MAIN()
