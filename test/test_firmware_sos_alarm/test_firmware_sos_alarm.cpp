#include "../firmware/FakeNode.h"

#include "MyMesh.h"

#include "UITask.h"
#include "../../examples/companion_radio/ui-core/UiCore.h"

// Someone else's SOS heard here: it rings (the clock alarm's ring: screen on,
// over a mute and the quiet hours, until a key), for whom SOS > Receive says,
// and not again and again for one already answered with a key.

using namespace fw;

extern UITask ui_task;

namespace {

const char* const SOS = "MECP/0/B01 P05 50.06143,19.93658 @1432";
const char* const SOS_OVER = "MECP/3/B03";

class SosAlarmTest : public ::testing::Test {
protected:
  UiCore& core = ui_task.core();
  void SetUp() override {
    ASSERT_EQ(cli("set sos.receive Known"), "OK");
    ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
  }
  void TearDown() override {
    if (ringing()) ui_task.dismissRing();
    pass(31 * 60000, 5000);   // past what a key keeps quiet
    ann.remove();
    cli("set sos.receive Known");
    cli("set quiet off");
    cli("set contacts.muted none");
  }
  bool ringing() const { return core.clock.isRinging(); }
  bool rings(const char* text = SOS) { ann.dm(text); pass(500, 50); return ringing(); }
  FakeNode ann{ 211, "Ann" };
};

}  // namespace

TEST_F(SosAlarmTest, RingsForAContactThroughAMuteAndTheQuietHours) {
  ASSERT_EQ(cli("set quiet on"), "OK");
  ASSERT_EQ(cli("set quiet.from 00:00"), "OK");
  ASSERT_EQ(cli("set quiet.until 23:00"), "OK");
  ASSERT_EQ(cli("set contacts.muted Ann"), "OK");
  EXPECT_FALSE(rings("all fine here")) << "an ordinary message";
  EXPECT_TRUE(rings());
}

TEST_F(SosAlarmTest, RingsWithoutAPositionAndForTheOldTag) {
  EXPECT_TRUE(rings("MECP/0/B01 no GPS"));
  ui_task.dismissRing();
  pass(31 * 60000, 5000);
  EXPECT_TRUE(rings("[SOS] 50.1,19.9 help"));
}

TEST_F(SosAlarmTest, OffItIsAnOrdinaryMessage) {
  ASSERT_EQ(cli("set sos.receive Off"), "OK");
  core.live_share.track().clear();
  EXPECT_FALSE(rings());
  EXPECT_EQ(core.live_share.track().active(deviceTime()), 0) << "no pin on the map either";
}

TEST_F(SosAlarmTest, AKeyKeepsItsRepeatsQuietNotSomeoneElses) {
  FakeNode bob(212, "Bob");
  ASSERT_EQ(bob.add(ADV_CHAT), RESP_OK);
  ASSERT_TRUE(rings());
  ui_task.dismissRing();
  EXPECT_FALSE(ringing());
  pass(60000, 1000);
  EXPECT_FALSE(rings()) << "the repeat a minute later";
  bob.dm(SOS);
  pass(500, 50);
  EXPECT_TRUE(ringing()) << "someone else in need";
  bob.remove();
}

TEST_F(SosAlarmTest, UnansweredItRingsAgainAtTheNextRepeat) {
  ASSERT_TRUE(rings());
  pass(ClockEngine::RING_MS + 2000, 500);
  EXPECT_FALSE(ringing()) << "a minute is up";
  EXPECT_TRUE(rings());
}

TEST_F(SosAlarmTest, StopsWhenItIsOverAndRingsForANewOne) {
  ASSERT_TRUE(rings());
  EXPECT_FALSE(rings(SOS_OVER));
  EXPECT_TRUE(rings()) << "a new SOS, not a repeat";
}

TEST_F(SosAlarmTest, OnAnOpenChannelOnlyForEveryone) {
  FakeChannel open(3, "#hiking", 0x31), own(4, "Family", 0x32);
  open.setUp();
  own.setUp();
  open.say("Zed", SOS);
  pass(500, 50);
  EXPECT_FALSE(ringing()) << "anyone can write there, under any name";
  own.say("Eve", SOS);
  pass(500, 50);
  EXPECT_TRUE(ringing());
  ui_task.dismissRing();
  ASSERT_EQ(cli("set sos.receive Everyone"), "OK");
  open.say("Zed", SOS);
  pass(500, 50);
  EXPECT_TRUE(ringing());
  open.remove();
  own.remove();
}

TEST_F(SosAlarmTest, NotForAnOldPostOfARoom) {
  FakeNode room(213, "Room");
  ASSERT_EQ(room.add(ADV_ROOM), RESP_OK);
  room.post(ann.key(), SOS, deviceTime() - 2 * 3600);
  pass(500, 50);
  EXPECT_FALSE(ringing()) << "posted two hours ago, synced now";
  room.post(ann.key(), SOS, deviceTime());
  pass(500, 50);
  EXPECT_TRUE(ringing());
  room.remove();
}

FIRMWARE_TEST_MAIN()
