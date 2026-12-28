#include "../firmware/FakeNode.h"

// The Nearby list (ui-core/NearbyModel.h) on the whole firmware
// (test/firmware/Harness.h), built by the test hooks' "nearby" as its screen
// builds it, from contacts added as the app adds them, the device's position
// (a fake fix), live [LOC] shares and adverts heard from nodes on the air
// (test/firmware/FakeNode.h): order, favourites, filters, a full list, the
// rank origin, live rows and heard ones.

using namespace fw;

enum { F_ALL, F_FAV, F_COMP, F_RPT, F_ROOM, F_SNSR };   // NearbyModel::Filter
enum { SORT_DIST, SORT_TIME, SORT_NAME, SORT_HOPS };
static const uint8_t ADV_SENSOR = 4;
static const double LAT0 = 49.25, LON0 = 19.95;

struct Row {
  std::string name;
  int type = -1;
  long dist_m = -2;
  int fav = -1, live = -1, verified = -1, sos = -1, contact = -1, has_key = -1, has_prefix = -1;
  int hops = -2;   // its advert's, -1 unknown
  int away = -2;   // as listed: that, or the route's
};
struct List {
  int count = -1;
  std::vector<Row> rows;
  std::vector<std::string> names() const {
    std::vector<std::string> v;
    for (const Row& r : rows) v.push_back(r.name);
    return v;
  }
  // The contacts' rows only: a live share or a heard advert from another test
  // stays on the air for a while (20 min, the heard table).
  List contacts() const {
    List l;
    for (const Row& r : rows) if (r.contact == 1) l.rows.push_back(r);
    l.count = (int)l.rows.size();
    return l;
  }
  const Row* find(const std::string& name) const {
    for (const Row& r : rows) if (r.name == name) return &r;
    return nullptr;
  }
};

// The whole list: one ask a row.
static List nearby(int filter = F_ALL, int sort = SORT_DIST, const char* origin = nullptr) {
  List l;
  for (int i = 0; l.count < 0 || i < l.count; i++) {
    std::string cmd = "nearby " + std::to_string(filter) + " " + std::to_string(sort) + " " + std::to_string(i);
    if (origin) cmd += std::string(" ") + origin;
    const std::string r = hook(cmd);
    const size_t bar = r.find('|');
    if (bar == std::string::npos) break;
    l.count = atoi(r.c_str());
    if (i >= l.count) break;
    const std::vector<std::string> f = split(r.substr(bar + 1), ',');
    if (f.size() < 10) break;
    Row w;
    w.name = f[0];
    w.type = atoi(f[1].c_str());
    w.dist_m = atol(f[2].c_str());
    int* v[] = { &w.fav, &w.live, &w.verified, &w.sos, &w.contact, &w.has_key, &w.has_prefix };
    for (int k = 0; k < 7; k++) *v[k] = atoi(f[3 + k].c_str());
    if (f.size() > 10) w.hops = atoi(f[10].c_str());
    if (f.size() > 11) w.away = atoi(f[11].c_str());
    l.rows.push_back(w);
  }
  return l;
}

static int32_t north(double km) { return (int32_t)lround((LAT0 + km / 111.195) * 1e6); }
static const int32_t LON0_E6 = (int32_t)lround(LON0 * 1e6);

class Nearby : public ::testing::Test {
protected:
  static void SetUpTestSuite() {
    ASSERT_EQ(cli("set autoadd 1"), "OK");   // heard nodes aren't made contacts: they stay "heard"
    ASSERT_EQ(cli("fakegps 49.25,19.95"), "OK");
    pass(2000);
  }
  void TearDown() override {
    for (uint8_t k : keys) removeContact(k);
    keys.clear();
    cli("set contacts.fav.first on");
  }
  // A contact `km` north of here (no position: km < 0), cleaned up after.
  void at(uint8_t key0, const char* name, double km, uint8_t type = ADV_CHAT, uint8_t flags = 0, uint32_t lastmod = 1) {
    ASSERT_EQ(addContactFull(key0, name, type, flags, km < 0 ? 0 : north(km), km < 0 ? 0 : LON0_E6, lastmod), RESP_OK);
    keys.push_back(key0);
  }
  std::vector<uint8_t> keys;
};

TEST_F(Nearby, NearestFirstNoPositionLast) {
  at(0x61, "Two", 2);
  at(0x62, "Half", 0.5);
  at(0x63, "Nowhere", -1);
  at(0x64, "Five", 5);
  const List l = nearby().contacts();
  EXPECT_EQ(l.names(), (std::vector<std::string>{ "Half", "Two", "Five", "Nowhere" }));
  ASSERT_EQ(l.rows.size(), 4u);
  EXPECT_NEAR(l.rows[0].dist_m, 500, 5);
  EXPECT_NEAR(l.rows[2].dist_m, 5000, 10);
  EXPECT_EQ(l.rows[3].dist_m, -1);
  EXPECT_EQ(l.rows[0].contact, 1);
  EXPECT_EQ(l.rows[0].has_key, 1);
}

TEST_F(Nearby, FavouritesFirstUnlessTurnedOff) {
  at(0x61, "Near", 1);
  at(0x62, "Far fav", 9, ADV_CHAT, 0x01);
  EXPECT_EQ(nearby().contacts().names(), (std::vector<std::string>{ "Far fav", "Near" }));
  EXPECT_EQ(nearby().contacts().rows[0].fav, 1);
  ASSERT_EQ(cli("set contacts.fav.first off"), "OK");
  EXPECT_EQ(nearby().contacts().names(), (std::vector<std::string>{ "Near", "Far fav" }));
}

// By time: the latest first; no time, or one past now (a clock not set), last.
TEST_F(Nearby, ByTime) {
  const uint32_t now = deviceTime();
  at(0x61, "Hour ago", 1, ADV_CHAT, 0, now - 3600);
  at(0x62, "Minute ago", 2, ADV_CHAT, 0, now - 60);
  at(0x63, "Never", 3, ADV_CHAT, 0, 0);
  at(0x64, "Tomorrow", 4, ADV_CHAT, 0, now + 86400);
  at(0x65, "Day ago", 5, ADV_CHAT, 0, now - 86400);
  const List l = nearby(F_ALL, SORT_TIME).contacts();
  ASSERT_EQ(l.rows.size(), 5u);
  const std::vector<std::string> names = l.names();
  EXPECT_EQ(std::vector<std::string>(names.begin(), names.begin() + 3),
            (std::vector<std::string>{ "Minute ago", "Hour ago", "Day ago" }));
}

// Starring a contact on the device leaves when it was last heard: a repeater
// starred an hour after its advert isn't "seen 0s", nor the latest by time.
TEST_F(Nearby, ByName) {
  at(0x61, "zed", 1);
  at(0x62, "\xF0\x9F\x8F\xA0 Beta", 2);   // a house before it
  at(0x63, "\xC5\x81\xC3\xB3" "d\xC5\xBA", 3);   // Łódź
  at(0x64, "alfa", -1);
  at(0x65, "Mike", 4, ADV_CHAT, 1);
  cli("set contacts.fav.first off");
  EXPECT_EQ(nearby(F_ALL, SORT_NAME).contacts().names(),
            (std::vector<std::string>{ "alfa", "\xF0\x9F\x8F\xA0 Beta", "\xC5\x81\xC3\xB3" "d\xC5\xBA", "Mike", "zed" }));
  cli("set contacts.fav.first on");
  EXPECT_EQ(nearby(F_ALL, SORT_NAME).contacts().names().front(), "Mike");
}

// By its last advert's hops, or with none heard since the start, the route's.
TEST_F(Nearby, ByHops) {
  ASSERT_EQ(addContact(0x61, "Three", ADV_REPEATER, 3, { 1, 2, 3 }), RESP_OK);
  ASSERT_EQ(addContact(0x62, "Unknown", ADV_REPEATER), RESP_OK);
  ASSERT_EQ(addContact(0x63, "Direct", ADV_REPEATER, 0), RESP_OK);
  ASSERT_EQ(addContact(0x64, "B one", ADV_REPEATER, 1, { 1 }), RESP_OK);
  ASSERT_EQ(addContact(0x65, "A one", ADV_REPEATER, 1, { 2 }), RESP_OK);
  keys = { 0x61, 0x62, 0x63, 0x64, 0x65 };
  const List l = nearby(F_RPT, SORT_HOPS).contacts();
  EXPECT_EQ(l.names(), (std::vector<std::string>{ "Direct", "A one", "B one", "Three", "Unknown" }));
  ASSERT_EQ(l.rows.size(), 5u);
  EXPECT_EQ(l.rows[0].away, 0);
  EXPECT_EQ(l.rows[3].away, 3);
  EXPECT_EQ(l.rows[3].hops, -1);
  EXPECT_EQ(l.rows[4].away, -1);
}

TEST_F(Nearby, StarringKeepsTheTimeHeard) {
  const uint32_t now = deviceTime();
  at(0x61, "Hour ago", 1, ADV_CHAT, 0, now - 3600);
  at(0x62, "Minute ago", 2, ADV_CHAT, 0, now - 60);
  ASSERT_EQ(cli("set contacts.fav.first off"), "OK");
  ASSERT_EQ(cli("set contacts.favourite Hour ago"), "OK");
  const List l = nearby(F_ALL, SORT_TIME).contacts();
  EXPECT_EQ(l.names(), (std::vector<std::string>{ "Minute ago", "Hour ago" }));
  ASSERT_NE(l.find("Hour ago"), nullptr);
  EXPECT_EQ(l.find("Hour ago")->fav, 1);
  cli("set contacts.favourite none");
}

TEST_F(Nearby, Filters) {
  at(0x61, "Chat", 1, ADV_CHAT);
  at(0x62, "Rpt", 2, ADV_REPEATER);
  at(0x63, "Room", 3, ADV_ROOM);
  at(0x64, "Sensor", 4, ADV_SENSOR);
  at(0x65, "Fav rpt", 5, ADV_REPEATER, 0x01);
  EXPECT_EQ(nearby(F_COMP).contacts().names(), (std::vector<std::string>{ "Chat" }));
  EXPECT_EQ(nearby(F_RPT).names(), (std::vector<std::string>{ "Fav rpt", "Rpt" }));
  EXPECT_EQ(nearby(F_ROOM).names(), (std::vector<std::string>{ "Room" }));
  EXPECT_EQ(nearby(F_SNSR).names(), (std::vector<std::string>{ "Sensor" }));
  EXPECT_EQ(nearby(F_FAV).names(), (std::vector<std::string>{ "Fav rpt" }));
  EXPECT_EQ(nearby(F_ALL).contacts().count, 5);
}

// More contacts than rows: the nearest make the list, not the table's first
// (the contacts made at home, on a trip). Repeaters, listed under Rpt: no
// live or heard row (typed companions) to share the list with.
TEST_F(Nearby, FullListKeepsTheNearest) {
  for (int k = 40; k >= 1; k--) {
    char name[16];
    snprintf(name, sizeof(name), "N%02d", k);
    at((uint8_t)(0x80 + k), name, k, ADV_REPEATER);   // the farthest added first
  }
  const List l = nearby(F_RPT);
  ASSERT_EQ(l.count, 32);
  EXPECT_EQ(l.rows.front().name, "N01");
  EXPECT_EQ(l.rows.back().name, "N32");

  // Around another point (the L2's map moved north): the rows nearest it,
  // still in order of distance from here.
  const List m = nearby(F_RPT, SORT_DIST, "49.61,19.95");   // 40 km north
  ASSERT_EQ(m.count, 32);
  EXPECT_EQ(m.rows.front().name, "N09");
  EXPECT_EQ(m.rows.back().name, "N40");
}

// A [LOC] share from a contact puts it where it says it is now.
TEST_F(Nearby, LiveShareFromAContact) {
  ASSERT_EQ(cli("set share.others on"), "OK");
  FakeNode n(201, "Walker");
  ASSERT_EQ(n.add(ADV_CHAT), RESP_OK);
  at(0x61, "Half", 0.5);
  List l = nearby();
  ASSERT_NE(l.find("Walker"), nullptr);
  EXPECT_EQ(l.find("Walker")->dist_m, -1);
  EXPECT_EQ(l.find("Walker")->live, 0);

  n.dm("[LOC] 49.26,19.95");
  pass(500);
  l = nearby();
  const Row* w = l.find("Walker");
  ASSERT_NE(w, nullptr);
  EXPECT_EQ(w->live, 1);
  EXPECT_EQ(w->verified, 1) << "a DM: by its key";
  EXPECT_NEAR(w->dist_m, 1112, 5);
  EXPECT_EQ(l.contacts().names(), (std::vector<std::string>{ "Half", "Walker" }));
  EXPECT_EQ(l.contacts().find("Walker")->live, 1) << "the contact's own row, not one more";
  int walkers = 0;
  for (const Row& r : l.rows) walkers += r.name == "Walker";
  EXPECT_EQ(walkers, 1);

  // No longer a contact: the share still shows, by the key prefix it came
  // with -- and a full list makes room for it.
  n.remove();
  for (int k = 1; k <= 35; k++) at((uint8_t)(0x80 + k), "Close", k * 0.01);
  l = nearby();
  EXPECT_EQ(l.count, 32);
  w = l.find("Walker");
  ASSERT_NE(w, nullptr) << "a live row is never the one given up";
  EXPECT_EQ(w->contact, 0);
  EXPECT_EQ(w->live, 1);
  EXPECT_EQ(w->verified, 1);
  EXPECT_EQ(w->has_key, 0);
  EXPECT_EQ(w->has_prefix, 1);
  for (const Row& r : l.contacts().rows) EXPECT_LT(r.dist_m, w->dist_m) << "kept though farther than every contact";
  ASSERT_EQ(cli("set share.others off"), "OK");
}

// Live rows are never given up for a contact, nor for each other.
TEST_F(Nearby, LiveRowsKeptInAFullList) {
  ASSERT_EQ(cli("set share.others on"), "OK");
  FakeNode a(205, "Runner A"), b(206, "Runner B");
  a.add(ADV_CHAT);
  b.add(ADV_CHAT);
  a.dm("[LOC] 49.30,19.95");
  b.dm("[LOC] 49.31,19.95");
  pass(500);
  a.remove();
  b.remove();
  for (int k = 1; k <= 35; k++) at((uint8_t)(0x80 + k), "Close", k * 0.01);
  const List l = nearby();
  EXPECT_EQ(l.count, 32);
  EXPECT_NE(l.find("Runner A"), nullptr);
  EXPECT_NE(l.find("Runner B"), nullptr);
  ASSERT_EQ(cli("set share.others off"), "OK");
}

// A contact too far for a full list, sharing its position: its own row, not
// one of somebody unknown (offered to be added).
TEST_F(Nearby, ALiveContactPastAFullListIsStillAContact) {
  ASSERT_EQ(cli("set share.others on"), "OK");
  FakeNode n(207, "Far walker");
  ASSERT_EQ(n.add(ADV_CHAT), RESP_OK);
  for (int k = 1; k <= 35; k++) at((uint8_t)(0x80 + k), "Close", k * 0.01);
  n.dm("[LOC] 49.40,19.95");
  pass(500);
  const List l = nearby();
  EXPECT_EQ(l.count, 32);
  const Row* w = l.find("Far walker");
  ASSERT_NE(w, nullptr);
  EXPECT_EQ(w->live, 1);
  EXPECT_EQ(w->contact, 1);
  EXPECT_EQ(w->has_key, 1);
  EXPECT_EQ(nearby(F_FAV).find("Far walker"), nullptr) << "not a favourite";
  n.remove();
  ASSERT_EQ(cli("set share.others off"), "OK");
}

TEST_F(Nearby, SharesIgnoredUnlessTracked) {
  ASSERT_EQ(cli("set share.others off"), "OK");
  FakeNode n(202, "Stroller");
  ASSERT_EQ(n.add(ADV_CHAT), RESP_OK);
  n.dm("[LOC] 49.26,19.95");
  pass(500);
  const List l = nearby();
  const Row* w = l.find("Stroller");
  ASSERT_NE(w, nullptr);
  EXPECT_EQ(w->live, 0);
  EXPECT_EQ(w->dist_m, -1);
  n.remove();
}

// An advert heard from a node that isn't a contact (auto-add off): a row
// with its whole key (so Add works), its type and position, under the type
// filter, once; a contact heard gets its advert's hops.
TEST_F(Nearby, HeardNotAContact) {
  FakeNode h(203, "Passer-by"), c(204, "Known one");
  ASSERT_EQ(c.add(ADV_CHAT), RESP_OK);
  h.advert(ADV_CHAT, 49.3, 19.95);
  c.advert(ADV_CHAT, 49.3, 19.95);
  pass(1000);
  const List l = nearby();
  const Row* r = l.find("Passer-by");
  ASSERT_NE(r, nullptr) << "heard";
  EXPECT_EQ(r->contact, 0);
  EXPECT_EQ(r->has_key, 1);
  EXPECT_EQ(r->has_prefix, 1);
  EXPECT_EQ(r->type, ADV_CHAT);
  EXPECT_NEAR(r->dist_m, 5560, 60) << "placed by its advert's position";
  EXPECT_EQ(r->hops, 0) << "heard direct";
  int known = 0;
  for (const Row& w : l.rows) known += w.name == "Known one";
  EXPECT_EQ(known, 1) << "a contact heard isn't listed twice";
  const Row* k = l.find("Known one");
  ASSERT_NE(k, nullptr);
  EXPECT_EQ(k->hops, 0) << "a contact's advert hops";
  EXPECT_NE(nearby(F_COMP).find("Passer-by"), nullptr) << "a companion, under Comp";
  EXPECT_EQ(nearby(F_RPT).find("Passer-by"), nullptr) << "not under Rpt";
  EXPECT_EQ(nearby(F_FAV).find("Passer-by"), nullptr) << "not a favourite";
  c.remove();
}

FIRMWARE_TEST_MAIN()
