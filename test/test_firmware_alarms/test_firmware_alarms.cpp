#include "../firmware/FakeNode.h"

#include "SimDisplayDriver.h"
#include "MyMesh.h"

#include "UITask.h"
#include "../../examples/companion_radio/ui-core/UiCore.h"

// The alarms (ui-core/ClockEngine.h): three of them, once or on some days, and
// Snooze -- the times they ring at, and the keys that stop one or put it off.

using namespace fw;

extern UITask ui_task;

namespace {

class Alarms : public ::testing::Test {
protected:
  UiCore& core = ui_task.core();
  NodePrefs* p = the_mesh.getNodePrefs();
  void SetUp() override { clear(); ASSERT_EQ(cli("screen on"), "OK"); }
  void TearDown() override { clear(); cli("open home"); pass(200); }
  void clear() {
    if (ringing()) ui_task.dismissRing();
    core.clock.cancelSnooze();
    core.clock.stopTimer();
    for (const char* a : { "alarm", "alarm2", "alarm3" }) {
      cli(std::string("set ") + a + " off");
      cli(std::string("set ") + a + ".days none");
    }
    cli("set alarm.snooze Off");
    pass(1000);
  }
  // `key` rings this many minutes from now, on the minute.
  void set(const char* key, int mins, const char* days = "none") {
    const uint32_t t = deviceTime() + mins * 60;
    struct tm ti;
    ASSERT_TRUE(localTm(t, tzMinAt(p, t), ti));
    char hm[8];
    snprintf(hm, sizeof(hm), "%02d:%02d", ti.tm_hour, ti.tm_min);
    ASSERT_EQ(cli(std::string("set ") + key + ".time " + hm), "OK");
    ASSERT_EQ(cli(std::string("set ") + key + ".days " + days), "OK");
    ASSERT_EQ(cli(std::string("set ") + key + " on"), "OK");
  }
  bool ringing() const { return core.clock.isRinging(); }
  // Minutes until something rings, -1 for not within `max`.
  int ringsIn(int max) {
    for (int s = 0; s <= max * 60; s++) { if (ringing()) return (s + 59) / 60; pass(1000, 500); }
    return -1;
  }
  void ringOut() { for (int i = 0; i < 70 && ringing(); i++) pass(1000, 500); }
  static void key(const char* k) { ASSERT_EQ(cli(std::string("key ") + k), "OK"); pass(300); }
  static ::testing::AssertionResult shows(const std::string& text) {
    std::string all;
    for (const SimText& t : sim_texts_shown()) {
      if (t.s.find(text) != std::string::npos) return ::testing::AssertionSuccess();
      all += " | " + t.s;
    }
    return ::testing::AssertionFailure() << "no '" << text << "' in" << all;
  }
};

}  // namespace

TEST_F(Alarms, EachRingsAtItsTimeOnceAndIsOff) {
  set("alarm", 3);
  set("alarm2", 6);
  set("alarm3", 9);
  EXPECT_TRUE(core.clock.armed());
  for (const char* a : { "alarm", "alarm2", "alarm3" }) {
    const int in = ringsIn(4);
    EXPECT_GE(in, 1) << a;
    EXPECT_EQ(get(a), "off") << "once";
    key("enter");
    EXPECT_FALSE(ringing()) << "any key, with no Snooze";
  }
  EXPECT_FALSE(core.clock.armed());
  EXPECT_EQ(ringsIn(20), -1);
}

TEST_F(Alarms, TwoAtTheSameTimeRingOnce) {
  set("alarm", 2);
  set("alarm3", 2);
  EXPECT_GE(ringsIn(3), 1);
  key("cancel");
  EXPECT_EQ(ringsIn(5), -1);
  EXPECT_EQ(get("alarm"), "off");
  EXPECT_EQ(get("alarm3"), "off");
}

TEST_F(Alarms, ARepeatingOneComesBackTheNextDay) {
  set("alarm2", 2, "sun,mon,tue,wed,thu,fri,sat");
  EXPECT_GE(ringsIn(3), 1);
  key("cancel");
  EXPECT_EQ(get("alarm2"), "on");
  EXPECT_EQ(ringsIn(30), -1);
  for (int i = 0; i < 23 * 60 + 20; i++) pass(60000, 20000);
  const int in = ringsIn(20);
  EXPECT_GE(in, 1);
}

TEST_F(Alarms, SnoozePutsItOffUntilBackIsPressed) {
  ASSERT_EQ(cli("set alarm.snooze 5 min"), "OK");
  set("alarm", 2);
  ASSERT_GE(ringsIn(3), 1);
  pass(500);
  EXPECT_TRUE(shows("Any key: snooze"));
  EXPECT_TRUE(shows("Back: stop"));
  for (int i = 0; i < 5; i++) {   // as often as it's put off
    key("enter");
    EXPECT_FALSE(ringing());
    EXPECT_TRUE(core.clock.armed()) << "the bell stays";
    EXPECT_TRUE(shows("Snoozed: 5 min"));
    const int in = ringsIn(7);
    EXPECT_GE(in, 4);
    EXPECT_LE(in, 5);
    pass(300);
  }
  key("cancel");
  EXPECT_FALSE(ringing());
  EXPECT_FALSE(core.clock.armed());
  EXPECT_EQ(ringsIn(20), -1);
}

TEST_F(Alarms, LeftToRingItComesBackThreeTimes) {
  ASSERT_EQ(cli("set alarm.snooze 5 min"), "OK");
  set("alarm", 2);
  int rings = 0;
  while (rings < 9 && ringsIn(8) >= 0) { rings++; ringOut(); }
  EXPECT_EQ(rings, 1 + ClockEngine::UNANSWERED_MAX);
}

TEST_F(Alarms, WithoutSnoozeOneLeftToRingIsOver) {
  set("alarm", 2);
  ASSERT_GE(ringsIn(3), 1);
  ringOut();
  EXPECT_EQ(ringsIn(20), -1);
}

TEST_F(Alarms, SnoozeIsNotForTheTimer) {
  ASSERT_EQ(cli("set alarm.snooze 5 min"), "OK");
  core.clock.startTimer(3000);
  pass(4000);
  ASSERT_TRUE(ringing());
  key("enter");
  EXPECT_FALSE(ringing());
  EXPECT_EQ(ringsIn(8), -1);
}

TEST_F(Alarms, TheTimerWaitsForTheAlarmToEnd) {
  set("alarm", 2);
  ASSERT_GE(ringsIn(3), 1);
  core.clock.startTimer(1000);
  pass(3000);
  key("cancel");
  pass(500);
  EXPECT_TRUE(ringing()) << "the timer, its own ring";
  EXPECT_TRUE(shows("Timer done"));
}

TEST_F(Alarms, ARepeatingOneSwitchedOffWhilePutOffStaysQuiet) {
  ASSERT_EQ(cli("set alarm.snooze 5 min"), "OK");
  set("alarm", 2, "sun,mon,tue,wed,thu,fri,sat");
  ASSERT_GE(ringsIn(3), 1);
  key("enter");
  ASSERT_TRUE(core.clock.snoozed());
  ASSERT_EQ(cli("set alarm off"), "OK");
  EXPECT_EQ(ringsIn(8), -1);
  EXPECT_FALSE(core.clock.armed());
}

TEST_F(Alarms, AnAlarmAnSosRangOverIsNotLost) {
  FakeNode ann(251, "Ann");
  ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
  set("alarm", 2);
  ASSERT_GE(ringsIn(3), 1);
  ann.dm("MECP/0/B01 no GPS");
  pass(500);
  ASSERT_TRUE(core.clock.isSosRinging());
  key("enter");
  EXPECT_FALSE(ringing());
  EXPECT_GE(ringsIn(3), 0);
  EXPECT_FALSE(core.clock.isSosRinging());
  ann.remove();
  core.live_share.track().clear();
}

// Clock tools > Alarm: the list, one alarm, Snooze, one put off given up.
TEST_F(Alarms, SetOnTheScreen) {
  cli("set alarm2.time 06:00");
  ASSERT_EQ(cli("open clock"), "OK");
  pass(300);
  key("enter");
  EXPECT_TRUE(shows("06:00"));
  key("down");
  key("right");
  EXPECT_EQ(get("alarm2"), "on");
  key("enter");
  EXPECT_TRUE(shows("Alarm 2"));
  key("enter");            // the time, digit by digit
  key("right");
  key("up");
  key("enter");
  EXPECT_EQ(get("alarm2.time"), "07:00");
  EXPECT_EQ(core.clock.nextAlarm(), 1);
  key("down");
  key("right");
  EXPECT_NE(get("alarm2.days"), "none");
  key("cancel");
  EXPECT_TRUE(shows("07:00 Daily"));
  for (int i = 0; i < 2; i++) key("down");
  key("right");
  EXPECT_EQ(get("alarm.snooze"), "5 min");
  set("alarm", 2);
  ASSERT_GE(ringsIn(3), 1);
  key("down");             // puts it off, and moves nothing
  ASSERT_TRUE(core.clock.snoozed());
  pass(3000);
  key("down");
  EXPECT_TRUE(shows("Rings in"));
  key("enter");
  EXPECT_FALSE(core.clock.snoozed());
}

FIRMWARE_TEST_MAIN()
