#include "../firmware/FakeNode.h"
#include "../firmware/Routes.h"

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

static ::testing::AssertionResult shows(const std::string& text) {
  std::string all;
  for (const SimText& t : sim_texts_shown()) {
    if (t.s.find(text) != std::string::npos) return ::testing::AssertionSuccess();
    all += " | " + t.s;
  }
  return ::testing::AssertionFailure() << "no '" << text << "' in" << all;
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

// ── Trail and its waypoints ───────────────────────────────────────────────────

class TrailScreens : public Screens {
protected:
  void SetUp() override {
    Screens::SetUp();
    cli("trail off");
    cli("trail clear");
    while (hook("wpts")[0] != '0') cli("set wpt.1");
    gpsAt(0, 0);
    pass(300);
  }
  void TearDown() override {
    cli("trail off");
    cli("trail clear");
    while (hook("wpts")[0] != '0') cli("set wpt.1");
    cli("target off");
    cli("fakegps off");
    Screens::TearDown();
  }
  // The Trail screen's menu, `down` rows down it (or up from its first).
  static void menu(int down, const char* row) {
    ASSERT_EQ(cli("open trail"), "OK");
    pass(200);
    key("menu");
    key(down < 0 ? "up" : "down", abs(down));
    ASSERT_TRUE(shows(row)) << row;
    key("enter");
  }
  static void list() { menu(2, "Waypoints..."); ASSERT_TRUE(shows("Waypoints ")); }
};

TEST_F(TrailScreens, AWaypointMarkedTypedInRenamedAndDeleted) {
  list();
  EXPECT_TRUE(shows("+ Mark here"));
  key("enter");                       // the keyboard for its name
  key("down", 4); key("left"); key("enter");   // the submit key, the last of the bottom row
  EXPECT_EQ(hook("wpts"), "1/16");
  EXPECT_TRUE(startsWith(get("wpt.1"), "49.250000,19.950000 "));
  ASSERT_TRUE(shows("Waypoints 1/16")) << "back to the list";

  // By coordinates: 10 degrees N, W.
  key("up");                          // + Add by coords, the last
  key("enter");
  ASSERT_TRUE(shows("Add waypoint"));
  key("enter"); key("up"); key("enter");   // the first digit up
  EXPECT_TRUE(shows("N 10.00000"));
  key("down"); key("right");
  EXPECT_TRUE(shows("W 0.00000"));
  key("down", 2); key("enter");
  EXPECT_EQ(hook("wpts"), "2/16");
  EXPECT_EQ(get("wpt.2"), "10.000000,0.000000 WP2");

  // Navigated to and back, set as the target, deleted.
  list();
  key("down"); key("enter");
  EXPECT_TRUE(shows("WP2"));
  key("cancel");
  ASSERT_TRUE(shows("Waypoints 2/16"));
  key("menu"); key("up"); key("enter");    // Set as target
  EXPECT_EQ(split(hook("compass.view"), ',')[3], "1") << hook("compass.view");
  key("menu"); key("down"); key("enter");
  EXPECT_EQ(hook("wpts"), "1/16");
  EXPECT_TRUE(startsWith(get("wpt.1"), "49.250000"));
}

// The first point of a trail recorded while the list is open puts "Trail
// start" above the waypoints: what was picked stays picked.
TEST_F(TrailScreens, TheTrailStartingMovesNothingUnderTheCursor) {
  ASSERT_EQ(cli("set wpt.1 49.26,19.95 Car"), "OK");
  ASSERT_EQ(cli("set wpt.2 49.27,19.95 Camp"), "OK");
  list();
  key("down");                        // Camp
  key("menu");
  ASSERT_TRUE(shows("Rename"));
  cli("trail on");
  pass(6000);
  ASSERT_NE(hook("trail"), "1,0");
  key("down"); key("enter");          // Delete
  EXPECT_EQ(hook("wpts"), "1/16");
  EXPECT_TRUE(get("wpt.1").find("Car") != std::string::npos) << get("wpt.1");

  // And the one navigated to.
  cli("trail off"); cli("trail clear");
  list();
  key("enter");
  ASSERT_TRUE(shows("Car"));
  cli("trail on");
  pass(6000);
  EXPECT_TRUE(shows("Car")) << "still the way to it, not to the trail's start";
}

// ... and one deleted from the configurator meanwhile.
TEST_F(TrailScreens, AnotherWaypointDeletedMeanwhile) {
  ASSERT_EQ(cli("set wpt.1 49.26,19.95 Car"), "OK");
  ASSERT_EQ(cli("set wpt.2 49.27,19.95 Camp"), "OK");
  ASSERT_EQ(cli("set wpt.3 49.28,19.95 Water"), "OK");
  list();
  key("down");
  key("menu");
  ASSERT_EQ(cli("set wpt.1"), "OK");
  key("down"); key("enter");          // Delete, asked about Camp
  EXPECT_EQ(hook("wpts"), "1/16");
  EXPECT_TRUE(get("wpt.1").find("Water") != std::string::npos) << get("wpt.1");

  ASSERT_EQ(cli("set wpt.2 49.29,19.95 Peak"), "OK");
  list();
  key("down"); key("enter");          // on the way to Peak
  ASSERT_TRUE(shows("Peak"));
  ASSERT_EQ(cli("set wpt.1"), "OK");
  pass(1500);
  EXPECT_TRUE(shows("Peak"));
  ASSERT_EQ(cli("set wpt.1"), "OK");
  pass(1500);
  EXPECT_TRUE(shows("Waypoints 0/")) << "gone itself: the list again";
}

// The map's Manual scale is for this visit, whichever way the screen is left.
TEST_F(TrailScreens, TheMapsScaleIsForgottenOnLeaving) {
  const std::string was = cli("get map.view");
  for (const char* way : { "home", "cancel" }) {
    ASSERT_EQ(cli("open trail"), "OK");
    key("right");
    ASSERT_TRUE(shows("Trail map"));
    key("up");
    key("menu"); ASSERT_TRUE(shows("Manual")) << way; key("cancel");
    key(way);
    ASSERT_EQ(cli("open trail"), "OK");
    key("right");
    key("menu"); EXPECT_FALSE(shows("Manual")) << way; key("cancel");
  }
  EXPECT_EQ(cli("get map.view"), was);
}

// Two letters of a waypoint's name on the map: whole ones.
TEST_F(TrailScreens, TheMapsLabelsAreWholeLetters) {
  ASSERT_EQ(cli("set wpt.1 49.26,19.96 Aśka"), "OK");
  ASSERT_EQ(cli("set wpt.2 49.24,19.94 Żółw"), "OK");
  ASSERT_EQ(cli("open trail"), "OK");
  key("right");
  ASSERT_TRUE(shows("Trail map"));
  EXPECT_TRUE(shows("Aś"));
  EXPECT_TRUE(shows("Żó"));
  for (const SimText& t : sim_texts_shown()) EXPECT_EQ(textfit::wholeChars(t.s.c_str(), t.s.size()), t.s.size()) << t.s;
}

TEST_F(TrailScreens, RecordedLookedAtSavedAndReset) {
  cli("fakegps off");
  menu(0, "Start tracking");
  if (shows("GPS is off")) key("enter");
  EXPECT_TRUE(startsWith(hook("trail"), "1,"));
  for (int i = 0; i < 15; i++) { gpsAt(i * 60, i % 2 * 60); pass(6000, 200); }   // a bend at each
  EXPECT_GE(atoi(hook("trail").c_str() + 2), 12) << hook("trail");
  cli("screen on");
  ASSERT_EQ(cli("open trail"), "OK");
  key("right"); key("left");
  EXPECT_TRUE(shows("tracking"));
  EXPECT_TRUE(shows("Points"));
  menu(0, "Stop tracking");
  EXPECT_TRUE(startsWith(hook("trail"), "0,"));
  key("right");
  EXPECT_TRUE(shows("Trail map"));
  key("up");                          // a Manual scale, closer; and back out
  key("menu");
  EXPECT_TRUE(shows("Manual"));
  key("cancel");
  key("right", 2);
  EXPECT_TRUE(shows("Trail list"));
  EXPECT_TRUE(shows("+"));
  key("down", 3);
  const std::string whole = hook("trail");
  key("menu"); key("up", 2); ASSERT_TRUE(shows("Trail file...")); key("enter");
  ASSERT_TRUE(shows("Save trail"));
  key("enter");
  EXPECT_TRUE(shows("Trail saved"));
  key("menu"); key("up", 2); key("enter");
  key("up"); ASSERT_TRUE(shows("Reset trail")); key("enter");
  ASSERT_TRUE(shows("Reset trail?"));
  key("enter");                       // Cancel is where it stands
  EXPECT_EQ(hook("trail"), whole);
  key("menu"); key("up", 2); key("enter"); key("up"); key("enter"); key("up"); key("enter");
  EXPECT_EQ(hook("trail"), "0,0");
  key("menu"); key("up", 2); key("enter"); ASSERT_TRUE(shows("Load trail")); key("enter");
  EXPECT_EQ(hook("trail"), whole);
}

TEST_F(TrailScreens, ItsSettingsTurnBothWays) {
  menu(-1, "Settings...");
  key("down", 3);
  ASSERT_TRUE(shows("Auto-save"));
  const std::string was = get("trail.lowbatt");
  key("right");
  key("cancel");                      // saved on leaving
  EXPECT_NE(get("trail.lowbatt"), was);
  key("cancel");
  menu(-1, "Settings...");
  key("down", 3);
  key("enter");                       // Enter: on to the next value, round to the first
  EXPECT_EQ(get("trail.lowbatt"), was);
  key("up", 3);
  const std::string before = get("trail.spacing");
  key("right");
  key("left");
  EXPECT_EQ(get("trail.spacing"), before);
}

FIRMWARE_TEST_MAIN()
