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

// The row of the open menu that says it: gone down to, past what fits on the
// screen (there, each step brings in one row, the one selected), and entered.
static void pickRow(const std::string& row, const char* title = "Options") {
  int at = -1, seen = 0;
  bool in = false;
  for (const SimText& t : sim_texts_shown()) {
    if (t.s == title) { in = true; continue; }
    if (!in) continue;
    if (t.s == row) at = seen;
    seen++;
  }
  if (at < 0) {
    key("down", seen - 1);
    for (int i = 0; i < 24 && !shows(row); i++) key("down");
    ASSERT_TRUE(shows(row));
  } else {
    key("down", at);
  }
  key("enter");
}

// Messages > Direct / Channels, the row with `name`, its options, Delete, and
// the row of the question that says `what`.
static void deleteInMessages(int list, const std::string& name, const char* what) {
  ASSERT_EQ(cli("open messages"), "OK");
  key("down", list);
  key("enter");
  ASSERT_TRUE(shows(name));
  key("menu");
  key("up", list == 1 ? 1 : 2);   // Delete: the last on a channel, before Find on a contact
  key("enter");
  ASSERT_TRUE(shows("Delete?"));
  for (int i = 0; i < 4 && !shows(what); i++) key("up");
  ASSERT_TRUE(shows(what));
  const int row = !strcmp(what, "Messages only") ? 0 : !strcmp(what, "Both") ? 2 : 1;
  cli("open messages"); pass(200);   // again, now counting from Cancel
  key("down", list);
  key("enter");
  key("menu");
  key("up", list == 1 ? 1 : 2);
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
  key("up", 2);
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
  key("up", 2);
  key("enter");
  ann.remove();
  pass(500);
  key("up", 2);         // Contact only
  key("enter");
  EXPECT_FALSE(known());
  EXPECT_TRUE(contact(zoe.key()).found);
  zoe.remove();
}

// ── Ask status ────────────────────────────────────────────────────────────────

// RepeaterStats as a repeater sends it (examples/simple_repeater/MyMesh.h).
static std::vector<uint8_t> stats(uint16_t mv, int16_t noise, uint32_t up, uint32_t air, int16_t snr_x4) {
  std::vector<uint8_t> v(56);
  const int16_t rssi = -87;
  const uint32_t in = 1234, out = 567;
  memcpy(&v[0], &mv, 2);
  memcpy(&v[4], &noise, 2);
  memcpy(&v[6], &rssi, 2);
  memcpy(&v[8], &in, 4);
  memcpy(&v[12], &out, 4);
  memcpy(&v[16], &air, 4);
  memcpy(&v[20], &up, 4);
  memcpy(&v[42], &snr_x4, 2);
  return v;
}
static const std::vector<uint8_t> VOLTS = { 1, 0x74, 0x01, 0x91 };       // 4.01 V
static const std::vector<uint8_t> WARM  = { 1, 0x67, 0x00, 0xD7 };       // 21.5 C
static const std::vector<uint8_t> DAMP  = { 2, 0x68, 0x50 };             // 40 %, channel 2
static std::vector<uint8_t> place(double lat, double lon) {              // whole degrees * 10^4, big-endian
  const int32_t la = (int32_t)lround(lat * 1e4), lo = (int32_t)lround(lon * 1e4);
  return { 1, 0x88, (uint8_t)(la >> 16), (uint8_t)(la >> 8), (uint8_t)la, (uint8_t)(lo >> 16), (uint8_t)(lo >> 8), (uint8_t)lo, 0, 0, 0 };
}
static std::vector<uint8_t> all(std::initializer_list<std::vector<uint8_t>> parts) {
  std::vector<uint8_t> v;
  for (const auto& p : parts) v.insert(v.end(), p.begin(), p.end());
  return v;
}

// ── Find ──────────────────────────────────────────────────────────────────────

class Finding : public Screens {
protected:
  FakeNode ann{ 241, "Ann" }, joanna{ 242, "Joanna" }, hill{ 243, "Hill" }, annex{ 244, "Annex" };
  void SetUp() override {
    Screens::SetUp();
    ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
    ASSERT_EQ(joanna.add(ADV_CHAT), RESP_OK);
    ASSERT_EQ(hill.add(), RESP_OK);
    ASSERT_EQ(annex.add(), RESP_OK);
    cli("set contacts.favourite Ann");
  }
  void TearDown() override {
    cli("set contacts.favourite none");
    for (FakeNode* n : { &ann, &joanna, &hill, &annex }) n->remove();
    Screens::TearDown();
  }
  static void type(const char* text) {
    for (const char* p = text; *p; p++) { ASSERT_EQ(cli(std::string("type ") + *p), "OK"); pass(200); }
  }
  static void submit() { ASSERT_EQ(cli("type"), "OK"); pass(300); }
  static void nodes() { cli("open home"); pass(200); ASSERT_EQ(cli("open nearby"), "OK"); pass(200); }
  static void contacts() { cli("open home"); pass(200); ASSERT_EQ(cli("open messages"), "OK"); pass(200); key("enter"); }
};

TEST_F(Finding, OnNodesByTheOptionsOfEveryType) {
  nodes();
  key("right", 3);                 // the repeaters' tab
  ASSERT_TRUE(shows("Hill"));
  ASSERT_FALSE(shows("Joanna"));
  key("menu"); key("up", 2);       // Find, before the scan
  ASSERT_TRUE(shows("Find..."));
  key("enter");
  type("ANN ");
  submit();
  EXPECT_TRUE(shows("Find \"ANN\" (3)"));
  EXPECT_TRUE(shows("Joanna"));
  EXPECT_FALSE(shows("Hill"));
  key("right");                    // no tabs to turn
  EXPECT_TRUE(shows("(3)"));
  // One of them opened: back to the search, then to the tab it began on.
  key("enter");
  key("cancel");
  EXPECT_TRUE(shows("(3)"));
  key("cancel");
  EXPECT_TRUE(shows("Hill"));
  EXPECT_FALSE(shows("Joanna"));
  EXPECT_FALSE(shows("(3)"));
  key("left", 3);
  EXPECT_TRUE(shows("Joanna"));
}

class Order : public Finding {
protected:
  void TearDown() override { removeContact(0xE5); removeContact(0xE6); Finding::TearDown(); }
};
TEST_F(Order, FromTheOptions) {
  ASSERT_EQ(addContact(0xE5, "Beta", ADV_CHAT, 2, { 1, 2 }), RESP_OK);
  ASSERT_EQ(addContact(0xE6, "Alfa", ADV_CHAT, 0), RESP_OK);
  cli("set contacts.favourite none");
  nodes();
  key("menu"); key("up", 3);       // Sort, before Find
  ASSERT_TRUE(shows("Dist"));
  key("right");
  EXPECT_TRUE(shows("Recent"));
  key("right");
  EXPECT_TRUE(shows("Name"));
  key("right");
  EXPECT_TRUE(shows("Hops"));
  key("cancel");
  EXPECT_TRUE(shows("2 hops"));
  EXPECT_TRUE(shows("0 hops"));
  key("menu"); key("up", 3);
  key("right");
  EXPECT_TRUE(shows("Dist"));
  key("left", 2);
  EXPECT_TRUE(shows("Name"));
  key("left", 2);                  // as it was, for the tests after
  key("cancel");
}

TEST_F(Finding, ALetterTypedOnTheListStartsIt) {
  nodes();
  type("jo");
  submit();
  EXPECT_TRUE(shows("Find \"jo\" (1)"));
  EXPECT_TRUE(shows("Joanna"));
  // Another over it, with nothing found; left for home, it's gone.
  type("xyz");
  submit();
  EXPECT_TRUE(shows("No such name"));
  key("enter");                    // not the scan an empty list starts
  EXPECT_TRUE(shows("No such name"));
  nodes();
  EXPECT_TRUE(shows("Ann"));
  EXPECT_TRUE(shows("Hill"));
  // Given up on the keyboard: the list as it was.
  type("h");
  key("cancel");
  EXPECT_TRUE(shows("Ann"));
}

// The CardKB's Latin keys in the script of the keyboard's page.
class CardKb : public Finding {
protected:
  void TearDown() override {
    for (const char* s : { "alphabet", "additional", "cyrillic", "cardkb", "alt" }) cli(std::string("set keyboard.") + s + " 0");
    Finding::TearDown();
  }
  static void set(const char* what, const char* to) { ASSERT_TRUE(startsWith(cli(std::string("set keyboard.") + what + " " + to), "OK")) << what; }
  static void raw(const char* hex) { ASSERT_EQ(cli(std::string("cardkb ") + hex), "OK"); pass(200); }
};

TEST_F(CardKb, TypesCyrillicAndSwitches) {
  set("alphabet", "Cyrillic"); set("additional", "Latin"); set("cardkb", "Compact");
  nodes();
  type("Ghbdtn");
  EXPECT_TRUE(shows("Привет"));
  EXPECT_TRUE(shows("Cyrillic (Fn+Space)"));
  raw("af"); type(" OK");              // Fn+Space
  EXPECT_TRUE(shows("Привет OK"));
  EXPECT_TRUE(shows("Latin (Fn+Space)"));
  key("cancel");
  nodes();
  type("ce"); raw("adad"); type("jnf");     // Fn+comma twice: a double letter
  EXPECT_TRUE(shows("суббота"));
  type(" "); raw("a299"); type("le");       // Fn+l, Fn+Up: a capital
  EXPECT_TRUE(shows("суббота Жду"));
  raw("8baf0808");                     // the digit row's Fn does nothing
  key("cancel");
}

TEST_F(CardKb, FnAgainGivesTheNextLetter) {
  set("alphabet", "Cyrillic"); set("cyrillic", "Ukrainian");
  nodes();
  type("rb"); raw("9b"); type("d");         // Ки, Fn+s: ї
  EXPECT_TRUE(shows("київ"));
  raw("9b9b");
  EXPECT_TRUE(shows("київы"));
  raw("9b");
  EXPECT_TRUE(shows("київї"));
  set("cyrillic", "Phonetic");
  type("xb"); raw("9b");
  EXPECT_TRUE(shows("ьбш"));
  key("cancel");
}

TEST_F(CardKb, GreekAndLatinAsBefore) {
  set("alphabet", "Greek"); set("additional", "Greek");
  nodes();
  type("Kal"); raw("94"); type("mera");      // Fn+i: ί
  EXPECT_TRUE(shows("Καλίμερα"));
  raw("af");                            // one script: nowhere to go
  type("a");
  EXPECT_TRUE(shows("Καλίμεραα"));
  set("alphabet", "Latin"); set("additional", "Latin");
  type(" a"); raw("9a"); key("enter");       // the accents' popup
  EXPECT_TRUE(shows("Καλίμεραα aá")) << "typed in Latin again";
  key("cancel");
}

// With a language picked Fn types its letters, any other key's from the popup.
TEST_F(CardKb, FnTypesTheLanguagesLetters) {
  set("alt", "Polski"); set("cardkb", "Compact");
  nodes();
  type("a"); raw("9a26"); type("a");         // Fn+a
  EXPECT_TRUE(shows("aą&a"));
  EXPECT_TRUE(shows("Fn: aą cć eę lł nń oó"));
  raw("a6a6"); type("d");                   // Fn+z twice: ź
  EXPECT_TRUE(shows("aą&aźd"));
  raw("a699");                              // a capital
  EXPECT_TRUE(shows("aą&aźdŻ"));
  raw("93");                                // u has none in Polish: the popup
  key("enter");
  EXPECT_TRUE(shows("aą&aźdŻú"));
  key("cancel");
  set("alt", "Off");
  nodes();
  type("x"); raw("9a"); type("y");
  EXPECT_TRUE(shows("xy"));
  key("cancel");
}

// Hold Enter on the grid: a Cyrillic letter's variants, as on a Latin one.
TEST_F(CardKb, CyrillicVariantsOnTheGrid) {
  set("alphabet", "Cyrillic");
  nodes();
  type("r");                                // к
  key("right", 3); key("menu");              // г
  EXPECT_TRUE(shows("ґ"));
  key("right", 2); key("enter");
  EXPECT_TRUE(shows("кғ"));
  key("cancel");
}

// Fn anywhere else is no key of the screen's.
TEST_F(CardKb, FnOutsideATextField) {
  nodes();
  ASSERT_TRUE(shows("Ann"));
  raw("9baf99a2");
  EXPECT_TRUE(shows("Ann"));
  EXPECT_EQ(screen(), "nearby");
}

// A repeater for a path: a search of its own, and the one before it back.
TEST_F(Finding, InARepeaterPick) {
  nodes();
  type("joanna"); submit();
  key("enter");
  key("menu");
  pickRow("Path and trace");
  for (int i = 0; i < 16 && !shows("+ Add repeater"); i++) key("down");
  key("down");                     // the node, then Add
  key("enter");
  ASSERT_TRUE(shows("Hill"));
  EXPECT_TRUE(shows("Annex"));
  key("menu");                     // no options here: Find itself
  type("hil"); submit();
  EXPECT_TRUE(shows("(1)"));
  EXPECT_FALSE(shows("Annex"));
  key("enter");
  EXPECT_TRUE(shows("1 Hill"));
  EXPECT_EQ(ui_task.core().route.count(), 1);
  key("cancel"); key("cancel");    // the path, the node
  EXPECT_TRUE(shows("Find \"joanna\" (1)"));
}

TEST_F(Finding, InTheContactsPastTheFavourites) {
  const std::string was = get("chats.dm");
  ASSERT_EQ(cli("set chats.dm Favourites"), "OK");
  contacts();
  EXPECT_TRUE(shows("Ann"));
  EXPECT_FALSE(shows("Joanna"));   // favourites only
  key("menu"); key("up");
  ASSERT_TRUE(shows("Find..."));
  key("enter");
  type("nna"); submit();
  EXPECT_TRUE(shows("Find \"nna\" (1)"));
  key("enter");                    // the conversation
  EXPECT_TRUE(shows("Joanna"));
  EXPECT_FALSE(shows("nna\""));
  contacts();
  EXPECT_TRUE(shows("Ann"));
  // No favourites at all: Find without a menu.
  cli("set contacts.favourite none");
  contacts();
  EXPECT_TRUE(shows("No favourites"));
  key("menu");
  type("hill"); submit();
  EXPECT_TRUE(shows("No such name")) << "a repeater isn't written to";
  key("cancel");
  EXPECT_TRUE(shows("No favourites"));
  EXPECT_EQ(cli("set chats.dm " + was), "OK");
}

class AskStatus : public Screens {
protected:
  UiCore& core = ui_task.core();
  void TearDown() override { core.live_share.track().clear(); Screens::TearDown(); }
  // Nodes, the first node's options, Ask status: down to its row from the top.
  static void askFirst() {
    ASSERT_EQ(cli("screen on"), "OK");
    cli("open home"); pass(200);
    ASSERT_EQ(cli("open nearby"), "OK");
    pass(200);
    key("menu");
    int row = -1, at = -1;
    for (const SimText& t : sim_texts_shown()) {
      if (t.s == "Options") at = 0;
      else if (at >= 0 && row < 0) { if (t.s == "Ask its status") row = at; at++; }
    }
    ASSERT_GE(row, 0) << shows("Ask its status").message();
    key("down", row);
    key("enter");
  }
  // Long enough for the time to be up, the screen kept on.
  static void timeUp() { for (int i = 0; i < 6; i++) { pass(10000); cli("screen on"); } pass(300); }
  // A line of the answer, scrolled to.
  static ::testing::AssertionResult tells(const std::string& what) {
    key("up", 15);
    for (int i = 0; i < 15; i++) { if (shows(what)) return ::testing::AssertionSuccess(); key("down"); }
    return shows(what);
  }
};

TEST_F(AskStatus, ACompanionTellsItsBatterySensorsAndPosition) {
  FakeNode ann(231, "Ann");
  ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
  std::vector<uint8_t> body;
  ann.asked = [&](const std::vector<uint8_t>& d) { body = d; return all({ VOLTS, WARM, DAMP, place(49.3, 19.9) }); };
  askFirst();
  EXPECT_TRUE(shows("Asking..."));
  ann.serve();
  ASSERT_FALSE(body.empty());
  EXPECT_EQ(body[0], 3) << "telemetry";
  EXPECT_EQ(body[1], 0) << "all of it";
  EXPECT_TRUE(tells("4.01 V"));
  EXPECT_TRUE(tells("21.5 °C"));
  EXPECT_TRUE(tells("Humidity 2"));
  EXPECT_TRUE(tells("40%"));
  EXPECT_TRUE(tells("49.3000 19.9000"));
  EXPECT_TRUE(tells("Answered"));
  // Where it is, for the list, the map and Navigate.
  const LiveTrackStore::Entry* e = core.live_share.track().activeByKey(ann.key(), deviceTime());
  EXPECT_NE(e, nullptr);
  if (e) {
    EXPECT_NEAR(e->lat_1e6, 49300000, 10);
    EXPECT_STREQ(e->name, "Ann");
  }
  key("cancel");
  EXPECT_FALSE(shows("Answered"));   // back on the node
  EXPECT_TRUE(shows("Ann"));
  ann.remove();
}

TEST_F(AskStatus, ARepeaterTellsItsCountersThenItsSensors) {
  FakeNode hill(232, "Hill");
  ASSERT_EQ(hill.add(), RESP_OK);
  std::vector<uint8_t> asked;
  hill.asked = [&](const std::vector<uint8_t>& d) {
    asked.push_back(d[0]);
    return d[0] == 1 ? stats(3912, -112, 3 * 86400 + 4 * 3600, 2736, -14) : all({ VOLTS, WARM });
  };
  askFirst();
  hill.serve(5000);
  EXPECT_EQ(asked, (std::vector<uint8_t>{ 1, 3 }));
  for (const char* t : { "3.91 V", "3d 4h", "-112 dBm", "-87 dBm, -3.5 dB", "1234", "567", "1.0%", "21.5 °C" }) EXPECT_TRUE(tells(t));
  EXPECT_FALSE(tells("4.01 V")) << "the battery once";
  // Its sensors never come: what it did say stays.
  hill.asked = [&](const std::vector<uint8_t>& d) { hill.answer = d[0] == 1; return stats(3900, -110, 60, 0, 8); };
  key("enter");
  hill.serve();
  timeUp();
  EXPECT_TRUE(tells("3.90 V"));
  EXPECT_TRUE(tells("Answered"));
  hill.remove();
}

TEST_F(AskStatus, NoAnswerSaysWhyAndALateOneCounts) {
  FakeNode hill(233, "Hill"), ann(234, "Ann");
  ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
  uint32_t asked = 0;
  ann.asked = [&](const std::vector<uint8_t>&) { asked++; return VOLTS; };
  ann.answer = false;
  askFirst();
  ann.serve(1000);
  EXPECT_EQ(asked, 1u);
  key("enter");                      // waiting: not sent twice
  ann.serve(1000);
  EXPECT_EQ(asked, 1u);
  timeUp();
  EXPECT_TRUE(shows("No reply"));
  EXPECT_TRUE(shows("Too far or refused"));
  ann.answer = true;
  key("enter");
  EXPECT_TRUE(shows("Asking..."));
  ann.serve();
  EXPECT_EQ(asked, 2u);
  EXPECT_TRUE(tells("4.01 V"));
  ann.remove();
  ASSERT_EQ(hill.add(), RESP_OK);
  askFirst();
  EXPECT_FALSE(shows("4.01 V")) << "Ann's, not Hill's";
  timeUp();
  EXPECT_TRUE(shows("Too far, or no login"));
  hill.remove();
}

// Every reading is found past the ones before it, whatever their size: the
// clock page's pressure comes after a BME280's humidity.
TEST_F(AskStatus, AReadingAfterAnotherIsFound) {
  CayenneLPP lpp(64);
  lpp.addTemperature(1, 21.5f);
  lpp.addRelativeHumidity(1, 40);
  lpp.addBarometricPressure(1, 1013.2f);
  lpp.addAltitude(1, 219);
  lpp.addPercentage(1, 55);
  lpp.addDistance(1, 1.5f);
  lpp.addConcentration(1, 600);
  telemetry::Inputs in;
  in.lpp = lpp.getBuffer();
  in.lpp_len = lpp.getSize();
  char v[24];
  const telemetry::Style st = { "", false, false, 3 };
  const std::pair<uint8_t, const char*> want[] = { { telemetry::HUM, "40%" }, { telemetry::PRES, "1013hPa" }, { telemetry::ALT, "219m" }, { telemetry::CO2, "600ppm" } };
  for (const auto& w : want) {
    telemetry::text(w.first, in, st, v, sizeof(v));
    EXPECT_STREQ(v, w.second);
  }
}

// Answers made badly: a position cut short or nowhere on Earth, counters too few.
TEST_F(AskStatus, ABadAnswerDoesNoHarm) {
  FakeNode ann(235, "Ann");
  ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
  std::vector<uint8_t> say = place(600, 19.9);
  ann.asked = [&](const std::vector<uint8_t>&) { return say; };
  askFirst();
  ann.serve();
  EXPECT_EQ(core.live_share.track().active(deviceTime()), 0);
  say = std::vector<uint8_t>(172, 0);   // full to the packet's end with readings, the last a position cut off
  for (int i = 0; i < 168; i += 4) { say[i] = 1; say[i + 1] = 0x67; say[i + 3] = 100; }
  say[168] = 1; say[169] = 0x88; say[170] = 7; say[171] = 7;
  key("enter");
  ann.serve();
  EXPECT_TRUE(tells("10.0 °C"));
  EXPECT_EQ(core.live_share.track().active(deviceTime()), 0);
  ann.remove();
  FakeNode hill(236, "Hill");
  ASSERT_EQ(hill.add(), RESP_OK);
  hill.asked = [](const std::vector<uint8_t>&) { return std::vector<uint8_t>{ 1, 2, 3 }; };
  askFirst();
  hill.serve();
  EXPECT_TRUE(shows("No reply"));
  hill.remove();
}

// Down the battery: a warning at 15 % and at 5 %, said once.
// Tools > SOS > Test SOS: to the same people, marked as a test.
class SosTrial : public Screens {
protected:
  UiCore& core = ui_task.core();
  FakeNode ann{ 241, "Ann" };
  void SetUp() override {
    Screens::SetUp();
    ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
    ann.acks = true;
    ASSERT_EQ(cli("set sos.contact1 Ann"), "OK");
    ann.serve(1000);   // what the test before left in the air
    ann.texts.clear();
  }
  void TearDown() override {
    core.stopSos();
    if (core.clock.isRinging()) ui_task.dismissRing();
    cli("set sos off");
    cli("set sos.contact1 none");
    ann.remove();
    core.live_share.track().clear();
    pass(31 * 60000, 5000);
    Screens::TearDown();
  }
  void begin() {
    ASSERT_EQ(cli("screen on"), "OK");
    cli("open sos");
    key("cancel");   // the row it was left on forgotten
    ASSERT_EQ(cli("open sos"), "OK");
    pass(200);
    key("up", 2);   // past Send SOS, the last
    ASSERT_TRUE(shows("Test SOS"));
    key("enter");
    ASSERT_TRUE(core.sos.trial());
    EXPECT_TRUE(shows("SOS test in"));
  }
  void goesOut() {
    for (int i = 0; i < 60 && ann.texts.empty(); i++) ann.serve(200);
    ASSERT_FALSE(ann.texts.empty());
    ASSERT_FALSE(core.sos.counting());
    pass(300);
  }
};

TEST_F(SosTrial, GoesOutAsATestAndIsAnswered) {
  begin();
  goesOut();
  EXPECT_EQ(ann.texts[0].find("MECP/3/D02 "), 0u) << ann.texts[0];
  EXPECT_NE(ann.texts[0].find("SOS test"), std::string::npos) << ann.texts[0];
  EXPECT_TRUE(shows("Waiting for answer"));
  ann.dm("ACK");
  pass(500);
  EXPECT_TRUE(shows("Answered"));
  EXPECT_TRUE(shows("Ann"));
  key("menu");
  EXPECT_TRUE(core.sos.idle());
  EXPECT_TRUE(shows("SOS test ended"));
  ann.serve(20000);
  EXPECT_EQ(ann.texts.size(), 1u) << "nothing said at its end";
}

TEST_F(SosTrial, EndsByItselfAndSaysNobodyAnswered) {
  begin();
  goesOut();
  key("cancel");
  EXPECT_TRUE(shows("SOS test goes on"));
  pass(4000);
  EXPECT_TRUE(shows("TEST"));
  bool told = false;
  for (int i = 0; i < 610 && !told; i++) { pass(1000); cli("screen on"); told = (bool)shows("SOS test: no answer"); }
  EXPECT_TRUE(told);
  EXPECT_TRUE(core.sos.idle());
}

// Back held is a real one, a trial running or not; with Hold Back off it only shows the trial.
TEST_F(SosTrial, ARealOneTakesItsPlace) {
  begin();
  goesOut();
  ui_task.onBackHeld();
  EXPECT_TRUE(core.sos.trial());
  ASSERT_EQ(cli("set sos on"), "OK");
  ui_task.onBackHeld();
  EXPECT_FALSE(core.sos.trial());
  EXPECT_TRUE(core.sos.counting());
  pass(300);
  EXPECT_TRUE(shows("SOS in"));
  ann.texts.clear();
  for (int i = 0; i < 200 && ann.texts.empty(); i++) ann.serve(200);
  ASSERT_FALSE(ann.texts.empty());
  EXPECT_EQ(ann.texts[0].find("MECP/0/B01"), 0u) << ann.texts[0];
}

TEST_F(SosTrial, GivesWayToSomeoneElsesSos) {
  begin();
  goesOut();
  ann.dm("MECP/0/B01 no GPS");
  pass(500);
  EXPECT_TRUE(core.clock.isRinging());
  EXPECT_TRUE(core.sos.idle());
  EXPECT_TRUE(shows("SOS: Ann"));
}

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
  menu(0, "Start recording");
  if (shows("GPS is off")) key("enter");
  EXPECT_TRUE(startsWith(hook("trail"), "1,"));
  for (int i = 0; i < 15; i++) { gpsAt(i * 60, i % 2 * 60); pass(6000, 200); }   // a bend at each
  EXPECT_GE(atoi(hook("trail").c_str() + 2), 12) << hook("trail");
  cli("screen on");
  ASSERT_EQ(cli("open trail"), "OK");
  key("right"); key("left");
  EXPECT_TRUE(shows("recording"));
  EXPECT_TRUE(shows("Points"));
  menu(0, "Stop recording");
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
