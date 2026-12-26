#include "../firmware/FakeNode.h"

#include "SimDisplayDriver.h"
#include "SimMainBoard.h"
#include "MyMesh.h"
#include "UITask.h"
#include "../../examples/companion_radio/ui-core/UiCore.h"

// The ui-new screens driven by keys on the whole firmware
// (test/firmware/Harness.h): "open" puts one up, "key" presses, "ui" says
// which one shows.

using namespace fw;

extern UITask ui_task;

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

static bool shows(const std::string& text) {
  for (const SimText& t : sim_texts_shown()) if (t.s.find(text) != std::string::npos) return true;
  return false;
}

// Messages > Direct / Channels, the row with `name`, its options, Delete, and
// the row of the question that says `what`.
static void deleteInMessages(int list, const std::string& name, const char* what) {
  ASSERT_EQ(cli("open messages"), "OK");
  key("down", list);
  key("enter");
  ASSERT_TRUE(shows(name));
  key("menu");
  key("up");            // Delete is the last
  key("enter");
  ASSERT_TRUE(shows("Delete?"));
  for (int i = 0; i < 4 && !shows(what); i++) key("up");
  ASSERT_TRUE(shows(what));
  const int row = !strcmp(what, "Messages only") ? 0 : !strcmp(what, "Both") ? 2 : 1;
  cli("open messages"); pass(200);   // again, now counting from Cancel
  key("down", list);
  key("enter");
  key("menu");
  key("up");
  key("enter");
  key("up", 3 - row);
  key("enter");
}

class Deleting : public Screens {
protected:
  UiCore& core = ui_task.core();
  FakeNode ann{ 221, "Ann" };
  FakeChannel chan{ 3, "#hike", 0x33 };
  void SetUp() override {
    Screens::SetUp();
    ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
    cli("set contacts.favourite Ann");
    chan.setUp();
    ann.dm("a secret");
    chan.say("Bob", "a secret too");
    pass(500);
  }
  void TearDown() override {
    core.deleteMessages(ann.key());
    ann.remove();
    chan.remove();
    Screens::TearDown();
  }
  static bool ann_first() {   // in the list shown
    for (const SimText& t : sim_texts_shown()) if (t.s == "Ann" || t.s == "Zoe") return t.s == "Ann";
    return false;
  }
  bool known() const { return contact(ann.key()).found; }
  int dms() const { return core.history.dmHistCountForContact(ann.key()); }
};

TEST_F(Deleting, AContactsMessagesOnly) {
  ASSERT_EQ(dms(), 1);
  deleteInMessages(0, "Ann", "Messages only");
  EXPECT_EQ(dms(), 0);
  EXPECT_EQ(core.dmUnread(ann.key()), 0);
  EXPECT_TRUE(known());
  EXPECT_TRUE(shows("Messages deleted"));
  EXPECT_EQ(core.history.histCountForChannel(3), 1);
}

TEST_F(Deleting, AContactOnlyAndWithItsMessages) {
  deleteInMessages(0, "Ann", "Contact only");
  EXPECT_FALSE(known());
  EXPECT_EQ(dms(), 1);
  ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
  cli("set contacts.favourite Ann");
  deleteInMessages(0, "Ann", "Both");
  EXPECT_FALSE(known());
  EXPECT_EQ(dms(), 0);
}

TEST_F(Deleting, CancelIsWhereItStands) {
  cli("open messages"); pass(200);
  key("enter");
  key("menu");
  key("up");
  key("enter");
  key("enter");
  EXPECT_EQ(dms(), 1);
  EXPECT_TRUE(known());
}

// The contact asked about goes meanwhile (deleted from the app), and another
// takes its place in the table: that one isn't deleted for it.
TEST_F(Deleting, TheQuestionStaysWithItsContact) {
  FakeNode zoe(223, "Zoe");
  ASSERT_EQ(zoe.add(ADV_CHAT), RESP_OK);
  cli("set contacts.favourite Ann,Zoe");
  cli("open messages"); pass(200);
  key("enter");
  if (!ann_first()) key("down");
  key("menu");
  key("up");
  key("enter");
  ann.remove();
  pass(500);
  key("up", 2);         // Contact only
  key("enter");
  EXPECT_FALSE(known());
  EXPECT_TRUE(contact(zoe.key()).found);
  zoe.remove();
}

// Down the battery: a warning at 15 % and at 5 %, said once.
TEST_F(Screens, ALowBatteryIsToldInTime) {
  auto at = [](int mv) { SimMainBoard::setBattMilliVolts((uint16_t)mv); pass(1000, 50); };
  at(4000);
  EXPECT_FALSE(shows("Battery low"));
  at(3560);
  EXPECT_TRUE(shows("Battery low"));
  pass(6000);
  EXPECT_FALSE(shows("Battery low"));
  at(3555);
  EXPECT_FALSE(shows("Battery low"));
  at(3430);
  EXPECT_TRUE(shows("Battery low"));
  at(4000);
  pass(6000);
}

FIRMWARE_TEST_MAIN()
