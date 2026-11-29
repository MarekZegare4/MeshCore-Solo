#include "../firmware/FakeNode.h"

#include <cstring>

// The path editor (ui-core/PathEditor.h) on the whole firmware
// (test/firmware/Harness.h), driven by the test hooks' "path" as the Path
// screen drives it: the list edited, saved and read back as the app reads the
// contact, a stored route loaded, and traces answered by hand -- the TRACE the
// radio sent taken off the air, its SNRs filled in as the repeaters on the way
// would, and heard back; a discovery answered by a node on the air
// (FakeNode.h).
//
// Keys are key0 then 0x41, 0x42 ... (Harness.h), so with 1-byte hashes a
// repeater's hash is its key0.

using namespace fw;

static const uint8_t DEST = 0xD1, R1 = 0x11, R2 = 0x22, R3 = 0x33;
static const uint8_t PAYLOAD_TRACE = 0x09, ROUTE_FLOOD = 0x01, ROUTE_DIRECT = 0x02;
static const uint8_t PINNED = 0x80;   // CONTACT_FLAG_ROUTE_PINNED
enum { IDLE, RUNNING, DONE, TIMEOUT, FAILED, PROBED };   // PathEditor::State

struct Editor {
  int state = -1, fail = -1, hops = -1, to_node = -1, edited = -1, stored = -1, pinned = -1, too_long = -1,
      can_save = -1, width = -1, links = -1, reached = -1;
  std::string names;
};
static std::ostream& operator<<(std::ostream& o, const Editor& e) {
  return o << "state " << e.state << ", fail " << e.fail << ", " << e.hops << " hops [" << e.names << "], to node "
           << e.to_node << ", edited " << e.edited << ", stored " << e.stored << ", pinned " << e.pinned
           << ", too long " << e.too_long << ", can save " << e.can_save << ", width " << e.width << ", links "
           << e.links << ", reached " << e.reached;
}

static Editor editor() {
  const std::string r = hook("path");
  Editor e;
  const size_t bar = r.find('|');
  sscanf(r.c_str(), "%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d", &e.state, &e.fail, &e.hops, &e.to_node, &e.edited,
         &e.stored, &e.pinned, &e.too_long, &e.can_save, &e.width, &e.links, &e.reached);
  if (bar != std::string::npos) e.names = r.substr(bar + 1);
  return e;
}

static std::string hex(uint8_t key0) {
  char b[8];
  snprintf(b, sizeof(b), "%02x4142", key0);
  return b;
}
static std::string path(const std::string& a) { return cli("path " + a); }

// The hash width the device's paths use (path.hash.mode: bytes - 1).
static void hashBytes(int n) { ASSERT_EQ(cli("set path.hash.mode " + std::to_string(n - 1)), "OK"); }

class Path : public ::testing::Test {
protected:
  static void SetUpTestSuite() {
    ASSERT_EQ(addContact(DEST, "Dest"), RESP_OK);
    ASSERT_EQ(addContact(R1, "Hill", ADV_REPEATER), RESP_OK);
    ASSERT_EQ(addContact(R2, "Tower", ADV_REPEATER), RESP_OK);
    ASSERT_EQ(addContact(R3, "Barn", ADV_REPEATER), RESP_OK);
  }
  void SetUp() override {
    ASSERT_EQ(addContact(DEST, "Dest"), RESP_OK);   // no route stored, not pinned, whatever a test before saved
    hashBytes(1);
    sent();   // whatever went out before
  }
  void TearDown() override {
    path("stop");
    path("disc stop");
    hashBytes(1);
  }
};

// ── the list ──────────────────────────────────────────────────────────────────

TEST_F(Path, OpenAddMoveRemove) {
  ASSERT_EQ(path("open " + hex(DEST)), "OK");
  Editor e = editor();
  EXPECT_EQ(e.hops, 0);
  EXPECT_EQ(e.stored, 0);
  EXPECT_EQ(e.edited, 0);
  EXPECT_EQ(e.to_node, 1) << "with no repeaters the trace goes straight to the node";

  EXPECT_EQ(path("add " + hex(R1)), "OK");
  EXPECT_EQ(path("add " + hex(R2)), "OK");
  EXPECT_NE(path("add " + hex(R2)), "OK") << "a hop twice in a row can't be heard";
  EXPECT_NE(path("add " + hex(DEST)), "OK") << "not a repeater";
  EXPECT_NE(path("add 99"), "OK") << "no such contact";
  EXPECT_EQ(path("add " + hex(R3)), "OK");
  e = editor();
  EXPECT_EQ(e.names, "Hill;Tower;Barn");
  EXPECT_EQ(e.edited, 1);
  EXPECT_EQ(e.to_node, 0) << "a chat node doesn't retransmit: the trace turns at the last repeater";

  EXPECT_EQ(path("up 2"), "OK");
  EXPECT_EQ(editor().names, "Hill;Barn;Tower");
  EXPECT_NE(path("up 0"), "OK");
  EXPECT_NE(path("down 2"), "OK");
  EXPECT_EQ(path("down 0"), "OK");
  EXPECT_EQ(editor().names, "Barn;Hill;Tower");
  path("rm 1");
  EXPECT_EQ(editor().names, "Barn;Tower");
  path("clear");
  EXPECT_EQ(editor().hops, 0);
}

TEST_F(Path, SevenHopsAtMost) {
  ASSERT_EQ(path("open " + hex(DEST)), "OK");
  for (int i = 0; i < 7; i++) ASSERT_EQ(path("add " + hex(i % 2 ? R2 : R1)), "OK") << "hop " << i;
  EXPECT_NE(path("add " + hex(R3)), "OK") << "out and back over 8 would pass the trace's 16 SNRs";
  EXPECT_EQ(editor().hops, 7);
}

// ── save ──────────────────────────────────────────────────────────────────────

TEST_F(Path, SavedAsTheAppReadsIt) {
  ASSERT_EQ(path("open " + hex(DEST)), "OK");
  path("add " + hex(R1));
  path("add " + hex(R2));
  ASSERT_EQ(path("save"), "OK");
  Contact c = contact(DEST);
  ASSERT_TRUE(c.found);
  EXPECT_EQ(c.path_len, 0x02) << "2 hops of 1 byte";
  EXPECT_EQ(c.path, (Frame{ R1, R2 }));
  EXPECT_EQ(c.flags & PINNED, 0);
  EXPECT_EQ(editor().edited, 0);

  hashBytes(2);
  ASSERT_EQ(path("open " + hex(DEST)), "OK");
  EXPECT_EQ(editor().names, "Hill;Tower") << "the 1-byte hashes found their repeaters";
  ASSERT_EQ(path("save"), "OK");
  c = contact(DEST);
  EXPECT_EQ(c.path_len, 0x42) << "2 hops of 2 bytes";
  EXPECT_EQ(c.path, (Frame{ R1, 0x41, R2, 0x41 }));

  EXPECT_EQ(path("pin 1"), "> 1") << "a stored route is kept at once";
  EXPECT_EQ(contact(DEST).flags & PINNED, PINNED);
  EXPECT_EQ(path("pin 0"), "> 1");
  EXPECT_EQ(contact(DEST).flags & PINNED, 0);

  path("clear");
  ASSERT_EQ(path("save"), "OK");
  c = contact(DEST);
  EXPECT_EQ(c.path_len & 63, 0) << "an empty list is \"direct\", not \"unknown\"";
  EXPECT_NE(c.path_len, 0xFF);
}

TEST_F(Path, PinnedBeforeTheFirstSave) {
  ASSERT_EQ(addContact(0xD3, "Fresh"), RESP_OK);
  ASSERT_EQ(path("open " + hex(0xD3)), "OK");
  path("add " + hex(R3));
  EXPECT_EQ(path("pin 1"), "> 0") << "nothing stored yet: it takes effect with the save";
  EXPECT_EQ(contact(0xD3).flags & PINNED, 0);
  ASSERT_EQ(path("save"), "OK");
  EXPECT_EQ(contact(0xD3).flags & PINNED, PINNED);
  removeContact(0xD3);
}

// A stored route whose hops aren't all contacts keeps their bytes: traced and
// saved no wider than it knows.
TEST_F(Path, StoredRouteWithAStranger) {
  ASSERT_EQ(addContact(0xD2, "Far", ADV_CHAT, 0x03, { R2, 0x99, R1 }), RESP_OK);
  hashBytes(2);
  ASSERT_EQ(path("open " + hex(0xD2)), "OK");
  Editor e = editor();
  EXPECT_EQ(e.stored, 1);
  EXPECT_EQ(e.names, "Tower;?99;Hill");
  EXPECT_EQ(e.width, 1) << "?99 has one byte";
  ASSERT_EQ(path("save"), "OK");
  EXPECT_EQ(contact(0xD2).path_len, 0x03) << "saved at 1 byte though the mode is 2";

  path("rm 1");
  EXPECT_EQ(editor().width, 2);
  ASSERT_EQ(path("save"), "OK");
  EXPECT_EQ(contact(0xD2).path, (Frame{ R2, 0x41, R1, 0x41 }));
  removeContact(0xD2);
}

TEST_F(Path, TooLongToSave) {
  Frame eight;
  for (int i = 0; i < 8; i++) eight.push_back(i % 2 ? R2 : R1);
  ASSERT_EQ(addContact(0xD4, "Remote", ADV_CHAT, 0x08, eight), RESP_OK);
  ASSERT_EQ(path("open " + hex(0xD4)), "OK");
  Editor e = editor();
  EXPECT_EQ(e.hops, 7) << "the first 7 of 8";
  EXPECT_EQ(e.too_long, 1);
  EXPECT_EQ(e.can_save, 0);
  EXPECT_NE(path("save"), "OK") << "saving would cut the route short";
  EXPECT_EQ(contact(0xD4).path_len, 0x08);
  path("rm 0");
  EXPECT_NE(path("save"), "OK") << "still the stored route, a hop less";
  path("clear");
  path("add " + hex(R3));
  e = editor();
  EXPECT_EQ(e.too_long, 0) << "emptied: the list is the user's own";
  ASSERT_EQ(path("save"), "OK");
  EXPECT_EQ(contact(0xD4).path, (Frame{ R3 }));
  removeContact(0xD4);
}

// ── trace ─────────────────────────────────────────────────────────────────────

// The TRACE the radio sent next (the dispatcher's delays run through): its
// hashes, and the packet.
static bool traceSent(Frame& pkt, Frame& hashes, int& width) {
  for (int t = 0; t < 100; t++) {
    pass(50, 50);
    for (const Frame& p : sent()) {
      if (p.size() < 11 || (p[0] >> 2 & 0x0F) != PAYLOAD_TRACE) continue;
      EXPECT_EQ(p[0] & 3, ROUTE_DIRECT);
      EXPECT_EQ(p[1], 0) << "no SNRs yet";
      pkt = p;
      width = 1 << (p[10] & 3);   // payload: tag 4, auth 4, flags
      hashes.assign(p.begin() + 11, p.end());
      return true;
    }
  }
  return false;
}

// The trace back here, as the last repeater sends it: the SNRs each node
// heard it at in its path, and heard by us at `snr`.
static void answer(const Frame& pkt, const std::vector<int8_t>& snrs_x4, float snr) {
  Frame r{ pkt[0], (uint8_t)snrs_x4.size() };
  for (int8_t s : snrs_x4) r.push_back((uint8_t)s);
  r.insert(r.end(), pkt.begin() + 2, pkt.end());
  hear(r, snr);
}

static std::pair<int, int> link(int k) {
  int out = -999, back = -999;
  sscanf(hook("path link " + std::to_string(k)).c_str(), "%d,%d", &out, &back);
  return { out, back };
}

TEST_F(Path, TracedOutAndBack) {
  ASSERT_EQ(path("open " + hex(DEST)), "OK");
  path("add " + hex(R1));
  path("add " + hex(R2));
  ASSERT_EQ(path("trace"), "OK");
  EXPECT_EQ(editor().state, RUNNING);
  Frame pkt, hashes;
  int width = 0;
  ASSERT_TRUE(traceSent(pkt, hashes, width));
  EXPECT_EQ(width, 1);
  EXPECT_EQ(hashes, (Frame{ R1, R2, R1 })) << "to the last repeater and back: Dest doesn't retransmit";

  // Hill heard us at 10 dB, Tower Hill at 5, Hill Tower at -2.5; we hear Hill at 6.
  answer(pkt, { 40, 20, -10 }, 6);
  const Editor e = editor();
  EXPECT_EQ(e.state, DONE) << e;
  ASSERT_EQ(e.links, 2);
  EXPECT_EQ(link(1), std::make_pair(40, 24)) << "Hill heard us; we heard Hill";
  EXPECT_EQ(link(2), std::make_pair(20, -10)) << "Tower heard Hill; Hill heard Tower";
  EXPECT_NE(path("link 3"), "OK");
}

TEST_F(Path, TracedOnToTheNodeAtTwoBytes) {
  hashBytes(2);
  ASSERT_EQ(path("open " + hex(DEST)), "OK");
  path("add " + hex(R1));
  path("tonode 1");
  ASSERT_EQ(path("trace"), "OK");
  Frame pkt, hashes;
  int width = 0;
  ASSERT_TRUE(traceSent(pkt, hashes, width));
  EXPECT_EQ(width, 2);
  EXPECT_EQ(hashes, (Frame{ R1, 0x41, DEST, 0x41, R1, 0x41 }));
  answer(pkt, { 12, -4, 8 }, 3);
  EXPECT_EQ(editor().links, 2);
  EXPECT_EQ(link(1), std::make_pair(12, 12));
  EXPECT_EQ(link(2), std::make_pair(-4, 8)) << "Dest heard Hill; Hill heard Dest";
}

// A reply that went another way (another trace's tag) isn't this one's.
TEST_F(Path, SomeoneElsesTraceIgnored) {
  ASSERT_EQ(path("open " + hex(DEST)), "OK");
  path("add " + hex(R1));
  ASSERT_EQ(path("trace"), "OK");
  Frame pkt, hashes;
  int width = 0;
  ASSERT_TRUE(traceSent(pkt, hashes, width));
  Frame other = pkt;
  other[2] ^= 0xFF;   // the tag
  answer(other, { 40 }, 6);
  EXPECT_EQ(editor().state, RUNNING);
  answer(pkt, { 40 }, 6);
  EXPECT_EQ(editor().state, DONE);
}

// No reply: a probe traces to the 1st repeater, then the 2nd ..., and stops
// where one doesn't answer.
TEST_F(Path, ProbeFindsTheBrokenLink) {
  ASSERT_EQ(path("open " + hex(DEST)), "OK");
  path("add " + hex(R1));
  path("add " + hex(R2));
  path("add " + hex(R3));
  ASSERT_EQ(path("trace"), "OK");
  Frame pkt, hashes;
  int width = 0;
  ASSERT_TRUE(traceSent(pkt, hashes, width));
  for (int t = 0; t < 60 && editor().state == RUNNING; t++) pass(500);
  Editor e = editor();
  ASSERT_EQ(e.state, TIMEOUT) << e;
  EXPECT_EQ(e.links, 0);

  ASSERT_EQ(path("probe"), "OK");
  ASSERT_TRUE(traceSent(pkt, hashes, width));
  EXPECT_EQ(hashes, (Frame{ R1 }));
  answer(pkt, { 30 }, 7);
  editor();   // the screen's pass: Hill answered, on to Tower
  ASSERT_TRUE(traceSent(pkt, hashes, width));
  EXPECT_EQ(hashes, (Frame{ R1, R2, R1 }));
  answer(pkt, { 30, 16, 14 }, 7);
  editor();
  ASSERT_TRUE(traceSent(pkt, hashes, width));
  EXPECT_EQ(hashes, (Frame{ R1, R2, R3, R2, R1 }));
  for (int t = 0; t < 60 && editor().state == RUNNING; t++) pass(500);   // Barn is silent
  e = editor();
  EXPECT_EQ(e.state, PROBED) << e;
  EXPECT_EQ(e.reached, 2) << "Hill and Tower answered";
  EXPECT_EQ(e.links, 2);
  EXPECT_EQ(link(2), std::make_pair(16, 14));
}

// An edit while a trace runs drops it: the result would be for another list.
TEST_F(Path, EditStopsTheTrace) {
  ASSERT_EQ(path("open " + hex(DEST)), "OK");
  path("add " + hex(R1));
  ASSERT_EQ(path("trace"), "OK");
  Frame pkt, hashes;
  int width = 0;
  ASSERT_TRUE(traceSent(pkt, hashes, width));
  path("add " + hex(R2));
  EXPECT_EQ(editor().state, IDLE);
  answer(pkt, { 40 }, 6);
  const Editor e = editor();
  EXPECT_EQ(e.state, IDLE);
  EXPECT_EQ(e.links, 0);
}

// ── discover ──────────────────────────────────────────────────────────────────

struct Disc { int discovering = -1, waiting = -1, at = -1, done = -1, answered = -1, failed = -1, next_s = -1, found = -1; };
static Disc disc() {
  Disc d;
  sscanf(hook("path disc").c_str(), "%d,%d,%d,%d,%d,%d,%d,%d", &d.discovering, &d.waiting, &d.at, &d.done,
         &d.answered, &d.failed, &d.next_s, &d.found);
  return d;
}

// Floods asked out, one at a time with a pause between; none answered.
static int floodsSent() {
  int n = 0;
  for (const Frame& p : sent()) n += (p[0] & 3) == ROUTE_FLOOD || (p[0] & 3) == 0;
  return n;
}

TEST_F(Path, DiscoverTriesThenGivesUp) {
  ASSERT_EQ(path("open " + hex(DEST)), "OK");
  ASSERT_EQ(path("disc 2"), "OK");
  Disc d = disc();
  EXPECT_EQ(d.discovering, 1);
  EXPECT_EQ(d.waiting, 1);
  EXPECT_EQ(d.at, 1);
  pass(2000);
  EXPECT_GE(floodsSent(), 1) << "the first try went out by flood";

  for (int t = 0; t < 60 && disc().waiting; t++) { pass(500); editor(); }
  d = disc();
  EXPECT_EQ(d.waiting, 0);
  EXPECT_EQ(d.done, 1);
  EXPECT_EQ(d.answered, 0);
  EXPECT_GT(d.next_s, 15) << "a pause before the next try, so floods don't meet";
  EXPECT_LE(d.next_s, 20);
  sent();
  pass(10000);
  editor();
  EXPECT_EQ(floodsSent(), 0) << "nothing during the pause";

  for (int t = 0; t < 60 && !disc().waiting; t++) { pass(500); editor(); }
  EXPECT_EQ(disc().at, 2);
  for (int t = 0; t < 60 && disc().waiting; t++) { pass(500); editor(); }
  d = disc();
  EXPECT_EQ(d.discovering, 0);
  EXPECT_EQ(d.done, 2);
  EXPECT_EQ(d.found, 0);
  EXPECT_NE(path("use 0"), "OK");
}

// A node on the air for discovery (a real key: its reply is decrypted).
static FakeNode& far() {
  static FakeNode n(21, "Far");
  static bool added = n.add(ADV_CHAT) == RESP_OK;
  EXPECT_TRUE(added);
  return n;
}

struct Found { int times = -1, out = -1, back = -1; std::string out_text, back_text; };
static Found found(int i) {
  Found f;
  const std::string r = hook("path found " + std::to_string(i));
  sscanf(r.c_str(), "%d,%d,%d", &f.times, &f.out, &f.back);
  const size_t a = r.find('|'), b = r.find('|', a + 1);
  if (b != std::string::npos) { f.out_text = r.substr(a + 1, b - a - 1); f.back_text = r.substr(b + 1); }
  return f;
}

// Runs the discovery out, its floods answered by `far()`; `between` called
// before each one it gets after the first.
static void discoverAll(const std::function<void(int)>& between = nullptr) {
  FakeNode& n = far();
  int seen = n.discoveries;
  for (int t = 0; t < 400 && disc().discovering; t++) {
    n.serve(250);
    editor();
    if (n.discoveries != seen && between) between(n.discoveries);
    seen = n.discoveries;
  }
}

TEST_F(Path, DiscoverFindsTheWay) {
  FakeNode& n = far();
  n.answer = true;
  n.route = { R1, R2 };
  n.back = { R2, R1 };
  const int asked = n.discoveries;
  ASSERT_EQ(path("open " + n.hex()), "OK");
  ASSERT_EQ(path("disc 1"), "OK");
  discoverAll();
  EXPECT_EQ(n.discoveries, asked + 1) << "one flood for one try";
  Disc d = disc();
  EXPECT_EQ(d.discovering, 0);
  EXPECT_EQ(d.done, 1);
  EXPECT_EQ(d.answered, 1);
  ASSERT_EQ(d.found, 1);
  Found f = found(0);
  EXPECT_EQ(f.times, 1);
  EXPECT_EQ(f.out, 2);
  EXPECT_EQ(f.back, 2);
  EXPECT_EQ(f.out_text, "Hill > Tower");
  EXPECT_EQ(f.back_text, "Hill > Tower") << "the way back turned round: the same way";
  EXPECT_EQ(contact(n.key()).path_len, 0xFF) << "not taken as the route: the user picks";

  ASSERT_EQ(path("use 0"), "OK");
  Editor e = editor();
  EXPECT_EQ(e.names, "Hill;Tower");
  EXPECT_EQ(e.edited, 1);
  ASSERT_EQ(path("save"), "OK");
  Contact c = contact(n.key());
  EXPECT_EQ(c.path_len, 0x02);
  EXPECT_EQ(c.path, (Frame{ R1, R2 }));
  n.add(ADV_CHAT);   // no route again
}

TEST_F(Path, DiscoverCountsEachWay) {
  FakeNode& n = far();
  n.answer = true;
  n.route = { R1, R2 };
  n.back = { R2, R1 };
  const int asked = n.discoveries;
  ASSERT_EQ(path("open " + n.hex()), "OK");
  ASSERT_EQ(path("disc 3"), "OK");
  discoverAll([&](int got) {
    if (got == asked + 2) { n.route = { R3 }; n.back = { R2, R1 }; }   // the third try another way
  });
  EXPECT_EQ(n.discoveries, asked + 3);
  Disc d = disc();
  EXPECT_EQ(d.done, 3);
  EXPECT_EQ(d.answered, 3);
  ASSERT_EQ(d.found, 2) << "the same way twice is one route";
  Found f = found(0);
  EXPECT_EQ(f.times, 2);
  EXPECT_EQ(f.out_text, "Hill > Tower");
  f = found(1);
  EXPECT_EQ(f.times, 1);
  EXPECT_EQ(f.out, 1);
  EXPECT_EQ(f.back, 2);
  EXPECT_EQ(f.out_text, "Barn");
  EXPECT_EQ(f.back_text, "Hill > Tower") << "back by another way, turned round as a route from here";

  ASSERT_EQ(path("use 1 back"), "OK");
  EXPECT_EQ(editor().names, "Hill;Tower") << "the way back as the list";
  ASSERT_EQ(path("use 1"), "OK");
  EXPECT_EQ(editor().names, "Barn");
}

TEST_F(Path, DiscoverDropsALateReply) {
  FakeNode& n = far();
  n.answer = true;
  n.route = { R1 };
  n.back = { R1 };
  ASSERT_EQ(path("open " + n.hex()), "OK");
  ASSERT_EQ(path("disc 1"), "OK");
  std::vector<Frame> held;
  for (int t = 0; t < 400 && disc().waiting; t++) {
    pass(250);
    for (const Frame& f : sent()) held.push_back(f);
    editor();
  }
  ASSERT_EQ(disc().waiting, 0) << "timed out";
  ASSERT_FALSE(held.empty());
  const int asked = n.discoveries;
  for (const Frame& f : held) n.take(f);   // answered only now
  EXPECT_EQ(n.discoveries, asked + 1);
  pass(2000);
  editor();
  Disc d = disc();
  EXPECT_EQ(d.answered, 0);
  EXPECT_EQ(d.found, 0) << "a reply after the try ended is dropped";
}

TEST_F(Path, DiscoveredHopNotAContact) {
  FakeNode& n = far();
  n.answer = true;
  n.route = { R1, 0x5A };
  n.back = { 0x5A, R1 };
  hashBytes(2);
  n.hash_size = 1;   // a mesh on 1-byte hashes, whatever this device sends
  ASSERT_EQ(path("open " + n.hex()), "OK");
  ASSERT_EQ(path("disc 1"), "OK");
  discoverAll();
  ASSERT_EQ(disc().found, 1);
  EXPECT_EQ(found(0).out_text, "Hill > ?5A");
  ASSERT_EQ(path("use 0"), "OK");
  Editor e = editor();
  EXPECT_EQ(e.names, "Hill;?5A");
  EXPECT_EQ(e.can_save, 1);
  ASSERT_EQ(path("save"), "OK");
  Contact c = contact(n.key());
  EXPECT_EQ(c.path_len, 0x02) << "1-byte hashes: all the unknown hop has";
  EXPECT_EQ(c.path, (Frame{ R1, 0x5A }));
  n.add(ADV_CHAT);
}

FIRMWARE_TEST_MAIN()
