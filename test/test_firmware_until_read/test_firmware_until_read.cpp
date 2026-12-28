#include "../firmware/FakeNode.h"

#include "MyMesh.h"

#include "UITask.h"
#include "../../examples/companion_radio/ui-core/UiCore.h"

// Notif > Until read (ui-core/UntilRead.h): a conversation so set sounds again
// and again until it is read or someone presses a key.

using namespace fw;

extern UITask ui_task;

namespace {

class UntilReadTest : public ::testing::Test {
protected:
  UiCore& core = ui_task.core();
  FakeNode ann{ 221, "Ann" };
  FakeChannel family{ 4, "Family", 0x32 };
  void SetUp() override {
    ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
    family.setUp();
    ASSERT_EQ(cli("set contacts.untilread Ann"), "OK");
    pass(3000, 50);
  }
  void TearDown() override {
    cli("key cancel");
    cli("key cancel");
    cli("hist read dm " + ann.hex());
    cli("hist read ch 4");
    ann.remove();
    family.remove();
    cli("set quiet off");
    pass(3000, 50);
  }
  // How many times something started to sound in the next `ms`.
  int sounds(uint32_t ms) {
    int n = 0;
    bool was = false;   // the first may have begun with the message
    for (uint32_t t = 0; t < ms; t += 50) {
      pass(50, 50);
      const bool now = ui_task.isMelodyPlaying();
      n += now && !was;
      was = now;
    }
    return n;
  }
};

}  // namespace

TEST_F(UntilReadTest, SoundsUntilItIsRead) {
  ann.dm("are you there?");
  EXPECT_EQ(sounds(1000), 1);
  EXPECT_EQ(sounds(20000), 4) << "every 5 seconds";
  ASSERT_EQ(cli("hist read dm " + ann.hex()), "OK");
  pass(1500, 50);
  EXPECT_EQ(sounds(20000), 0);
  ann.dm("and now?");
  EXPECT_EQ(sounds(11000), 3) << "a new one starts it over";
}

TEST_F(UntilReadTest, AKeyStopsItAndLeavesTheMessageUnread) {
  ann.dm("are you there?");
  EXPECT_EQ(sounds(11000), 3);
  cli("key down");
  EXPECT_FALSE(ui_task.isMelodyPlaying());
  EXPECT_EQ(sounds(20000), 0);
  EXPECT_EQ(core.dmUnread(ann.key()), 1);
}

TEST_F(UntilReadTest, OnlyWhereItIsSet) {
  ASSERT_EQ(cli("set contacts.always Ann"), "OK");
  EXPECT_EQ(cli("get contacts.untilread"), "> none") << "one choice a contact";
  ann.dm("once is enough");
  EXPECT_EQ(sounds(20000), 1);
  family.say("Eve", "once here too");
  EXPECT_EQ(sounds(20000), 1);
}

TEST_F(UntilReadTest, AChannelToo) {
  ASSERT_EQ(cli("set channels.untilread Family"), "OK");
  EXPECT_EQ(cli("get channels.always"), "> none");
  family.say("Eve", "dinner");
  EXPECT_EQ(sounds(11000), 3);
  family.remove();
  pass(1500, 50);
  EXPECT_EQ(sounds(11000), 0) << "the channel is gone";
  family.setUp();
  EXPECT_EQ(cli("get channels.untilread"), "> none") << "a new one in its place starts afresh";
}

TEST_F(UntilReadTest, ThroughAMuteAndTheQuietHours) {
  ASSERT_EQ(cli("set quiet on"), "OK");
  ASSERT_EQ(cli("set quiet.from 00:00"), "OK");
  ASSERT_EQ(cli("set quiet.until 23:00"), "OK");
  ASSERT_EQ(cli("set melody.dm None"), "OK");
  ann.dm("are you there?");
  EXPECT_EQ(sounds(11000), 3) << "Melody None isn't for what mustn't be missed";
  cli("set melody.dm Built-in");
}

TEST_F(UntilReadTest, OnceAMinuteAfterFive) {
  ann.dm("are you there?");
  EXPECT_NEAR(sounds(5 * 60000), 60, 2);
  EXPECT_NEAR(sounds(10 * 60000), 10, 1);
}

// The conversation left open and the screen gone dark: nobody has read it.
TEST_F(UntilReadTest, TheOpenConversationOnADarkScreen) {
  ASSERT_EQ(cli("set channels.untilread Family"), "OK");
  cli("screen on");
  ASSERT_EQ(cli("chat 4"), "OK");
  pass(1500, 50);
  family.say("Eve", "on screen, read as it comes");
  EXPECT_EQ(sounds(11000), 1);
  cli("screen off");
  pass(1500, 50);
  family.say("Eve", "in the dark");
  cli("screen off");   // it wakes for a message
  EXPECT_EQ(sounds(11000), 3);
  cli("open home");
}

// Unread from before a restart (UnreadKeep.h): the app never got those, so
// its taking every message that waits for it doesn't mark them read; what came
// since it does.
TEST_F(UntilReadTest, TheAppReadsOnlyWhatItWasGiven) {
  uint8_t prefix[4];
  memcpy(prefix, ann.key(), 4);
  ann.dm("before the restart");
  family.say("Bob", "here too");
  ASSERT_EQ(core.dmUnread(prefix), 1);
  ASSERT_EQ(core.history.chUnread(4), 1);
  core.dm_unread.clear(prefix);
  core.dm_unread.restore(prefix, 1, false);
  core.history.setChUnread(4, 0);
  core.history.restoreChUnread(4, 1, false);
  core.onQueueSizeChanged(0);
  EXPECT_EQ(core.dmUnread(prefix), 1);
  EXPECT_EQ(core.history.chUnread(4), 1);
  ann.dm("and now");
  family.say("Bob", "and now");
  core.onQueueSizeChanged(0);
  EXPECT_EQ(core.dmUnread(prefix), 0);
  EXPECT_EQ(core.history.chUnread(4), 0);
}

FIRMWARE_TEST_MAIN()
