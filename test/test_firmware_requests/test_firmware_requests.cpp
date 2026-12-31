#include "../firmware/FakeNode.h"
#include "../firmware/Routes.h"

#include "SimSerialInterface.h"
#include "MyMesh.h"

// Requests on the air, both ways: what the device tells a contact that asks
// for its telemetry (Settings › Privacy says who gets what), and what the
// app's own requests -- status, telemetry, any other, a path discovery -- give
// it back.

using namespace fw;

namespace {

const uint8_t ERR_NOT_FOUND = 2, SENT = 6;
const uint8_t PUSH_LOGIN_FAIL = 0x86, PUSH_LOGIN_OK = 0x85, PUSH_STATUS = 0x87, PUSH_TELEMETRY = 0x8B, PUSH_BINARY = 0x8C, PUSH_DISCOVERY = 0x8D;
const uint8_t REQ_STATUS = 1, REQ_TELEMETRY = 3;
const uint8_t MAY_BASE = 1 << 1, MAY_LOC = 2 << 1, MAY_ENV = 4 << 1;   // a contact's flags, above the favourite's bit

using Bytes = std::vector<uint8_t>;

uint32_t u32(const Bytes& f, size_t at) { uint32_t v = 0; if (f.size() >= at + 4) memcpy(&v, &f[at], 4); return v; }

std::vector<Frame> pushed() {
  std::vector<Frame> v;
  static uint8_t out[65536];
  const int n = sim_frame_recv(out, sizeof(out));
  for (int at = 0; at + 2 <= n;) {
    const int len = out[at] | out[at + 1] << 8;
    if (len && out[at + 2] != 0x88) v.emplace_back(out + at + 2, out + at + 2 + len);   // 0x88: the packets heard, as they are
    at += 2 + len;
  }
  return v;
}

// What is in a telemetry answer (after its tag): "base", "loc", "env".
std::string kinds(const Bytes& r) {
  std::string s;
  for (size_t i = 4; i + 2 < r.size() && r[i];) {   // CayenneLPP: channel, type, value
    const uint8_t type = r[i + 1];
    const int len = type == 0x74 ? 2 : type == 0x67 ? 2 : type == 0x88 ? 9 : -1;
    if (len < 0) return s + "?";
    s += type == 0x74 ? "base " : type == 0x88 ? "loc " : "env ";
    i += 2 + len;
  }
  return s;
}

// The contact's flags (who may ask for what), set as the app sets them.
void flags(FakeNode& n, uint8_t v) {
  Frame f{ CMD_ADD_UPDATE_CONTACT };
  f.insert(f.end(), n.key(), n.key() + 32);
  f.push_back(ADV_CHAT);
  f.push_back(v);
  f.push_back(0xFF);
  f.insert(f.end(), 64 + 32 + 4, 0);
  pushed();
  ASSERT_EQ(ask(f), Frame{ RESP_OK });
}

class Requests : public ::testing::Test {
protected:
  void SetUp() override { SimSerialInterface::connected() = true; pushed(); }
  void TearDown() override {
    for (const char* k : { "telemetry.base Nobody", "telemetry.loc Nobody", "telemetry.env Nobody" }) EXPECT_EQ(cli(std::string("set ") + k), "OK");
    cli("fakegps off");
    SimSerialInterface::connected() = false;
    loop();
    pushed();
  }
  void may(const char* base, const char* loc, const char* env) {
    ASSERT_EQ(cli(std::string("set telemetry.base ") + base), "OK");
    ASSERT_EQ(cli(std::string("set telemetry.loc ") + loc), "OK");
    ASSERT_EQ(cli(std::string("set telemetry.env ") + env), "OK");
  }
  // What the device tells `n`, asked for all but `not_these` (TELEM_PERM_*).
  std::string told(FakeNode& n, uint8_t not_these = 0) {
    n.responses.clear();
    const uint32_t tag = n.request({ REQ_TELEMETRY, not_these, 0, 0, 0 });
    n.serve();
    if (n.responses.empty()) return "nothing";
    EXPECT_EQ(n.responses.size(), 1u);
    EXPECT_EQ(u32(n.responses[0], 0), tag);
    return kinds(n.responses[0]);
  }
};

}  // namespace

TEST_F(Requests, OnlyWhoMayIsTold) {
  FakeNode ann(201, "Ann"), bob(202, "Bob"), eve(203, "Eve");
  ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
  ASSERT_EQ(bob.add(ADV_CHAT), RESP_OK);
  ASSERT_EQ(gpsAt(0, 0), "OK");
  pass(2000);

  EXPECT_EQ(told(ann), "nothing") << "nobody, as it comes";
  may("Everyone", "Nobody", "Nobody");
  EXPECT_EQ(told(ann), "base ");
  EXPECT_EQ(ann.responses[0][4 + 2] << 8 | ann.responses[0][4 + 3], 400) << "4.00 V";
  EXPECT_EQ(told(eve), "nothing") << "not a contact";
  may("Everyone", "Everyone", "Everyone");
  EXPECT_EQ(told(ann), "base loc env ");
  const Bytes& r = ann.responses[0];   // after the battery: 0.0001 degrees, big-endian
  EXPECT_NEAR(r[4 + 4 + 2] << 16 | r[4 + 4 + 3] << 8 | r[4 + 4 + 4], LAT0 * 1e4, 2);
  EXPECT_EQ(told(ann, 2 | 4), "base ") << "only the battery asked for";
  EXPECT_EQ(told(ann, 1), "nothing") << "without the base, nothing";
  may("Nobody", "Everyone", "Everyone");
  EXPECT_EQ(told(ann), "nothing") << "the other two need the base";

  may("Allowed", "Allowed", "Allowed");
  flags(ann, 1);   // a favourite, no more than that
  EXPECT_EQ(told(ann), "nothing");
  flags(ann, MAY_BASE);
  EXPECT_EQ(told(ann), "base ");
  flags(ann, MAY_BASE | MAY_LOC);
  EXPECT_EQ(told(ann), "base loc ");
  flags(ann, 1 | MAY_BASE | MAY_ENV);
  EXPECT_EQ(told(ann), "base env ");
  flags(ann, MAY_LOC | MAY_ENV);
  EXPECT_EQ(told(ann), "nothing");
  EXPECT_EQ(told(bob), "nothing") << "Ann's leave is not Bob's";
  may("Everyone", "Allowed", "Nobody");
  flags(ann, MAY_LOC | MAY_ENV);
  EXPECT_EQ(told(ann), "base loc ");
  EXPECT_EQ(told(bob), "base ");
  ann.remove();
  bob.remove();
}

// Asked by a flood: the answer goes with the way it came, for the next one.
TEST_F(Requests, AFloodedOneGetsTheWayBack) {
  FakeNode ann(204, "Ann");
  ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
  may("Everyone", "Nobody", "Nobody");
  const Bytes by = { 0x31, 0x32, 0x33 };
  const uint32_t tag = ann.request({ REQ_TELEMETRY, 0, 0, 0, 0 }, &by);
  ann.serve();
  ASSERT_EQ(ann.responses.size(), 1u);
  EXPECT_EQ(u32(ann.responses[0], 0), tag);
  EXPECT_EQ(kinds(ann.responses[0]), "base ");
  EXPECT_EQ(ann.returned, by);
  // Something it doesn't know: silence.
  ann.responses.clear();
  ann.request({ 0x7F, 1, 2, 3 });
  ann.serve();
  EXPECT_TRUE(ann.responses.empty());
  ann.remove();
}

TEST_F(Requests, TheAppsOwn) {
  FakeNode hill(205, "Hill");
  ASSERT_EQ(hill.add(), RESP_OK);
  Bytes body;
  hill.asked = [&](const Bytes& d) { body = d; return Bytes{ 0xA1, 0xA2, 0xA3, 0xA4, 0xA5 }; };
  auto to = [&](Frame head, const Bytes& data = {}) {   // the request; what it said, then what came of it
    head.insert(head.end(), hill.key(), hill.key() + 32);
    head.insert(head.end(), data.begin(), data.end());
    pushed();
    std::vector<Frame> got{ ask(head) };
    hill.serve();
    for (const Frame& f : pushed()) if (f[0] >= PUSH_LOGIN_OK) got.push_back(f);
    return got;
  };
  auto data = [](const Frame& f, size_t at) { return Bytes(f.begin() + at, f.begin() + std::min(f.size(), at + 5)); };
  const Bytes sent{ 0xA1, 0xA2, 0xA3, 0xA4, 0xA5 };

  auto got = to({ 27 });   // CMD_SEND_STATUS_REQ
  ASSERT_EQ(got.size(), 2u);
  EXPECT_EQ(got[0][0], SENT);
  EXPECT_EQ(body[0], REQ_STATUS);
  EXPECT_EQ(got[1][0], PUSH_STATUS);
  EXPECT_TRUE(!memcmp(&got[1][2], hill.key(), 6));
  EXPECT_EQ(data(got[1], 8), sent);

  got = to({ 39, 0, 0, 0 });   // CMD_SEND_TELEMETRY_REQ
  ASSERT_EQ(got.size(), 2u);
  EXPECT_EQ(body[0], REQ_TELEMETRY);
  EXPECT_EQ(got[1][0], PUSH_TELEMETRY);
  EXPECT_TRUE(!memcmp(&got[1][2], hill.key(), 6));
  EXPECT_EQ(data(got[1], 8), sent);

  got = to({ 50 }, { 0x05, 0x77, 0x78 });   // CMD_SEND_BINARY_REQ: any other, as the app made it
  ASSERT_EQ(got.size(), 2u);
  EXPECT_EQ(Bytes(body.begin(), body.begin() + 3), (Bytes{ 0x05, 0x77, 0x78 }));
  EXPECT_EQ(got[1][0], PUSH_BINARY);
  EXPECT_EQ(u32(got[1], 2), u32(got[0], 2)) << "the tag it was sent under";
  EXPECT_EQ(data(got[1], 6), sent);

  // Another's tag: not the telemetry asked for, but the app is told of it.
  hill.answer_tag = 0x12345678;
  got = to({ 39, 0, 0, 0 });
  ASSERT_EQ(got.size(), 2u);
  EXPECT_EQ(got[1][0], PUSH_BINARY);
  EXPECT_EQ(u32(got[1], 2), 0x12345678u);
  hill.answer_tag = 0;

  // Answered once: the same one again is no longer the status.
  hill.answer = false;
  EXPECT_EQ(to({ 27 }).size(), 1u);
  hill.respond(1, sent);
  auto late = pushed();
  ASSERT_EQ(late.size(), 1u);
  EXPECT_EQ(late[0][0], PUSH_STATUS);
  hill.respond(2, sent);
  late = pushed();
  ASSERT_EQ(late.size(), 1u);
  EXPECT_EQ(late[0][0], PUSH_BINARY);
  hill.remove();
  for (const Frame& head : { Frame{ 27 }, Frame{ 39, 0, 0, 0 }, Frame{ 50 }, Frame{ 52, 0 } })
    EXPECT_EQ(to(head, { 1 })[0], (Frame{ RESP_ERR, ERR_NOT_FOUND })) << (int)head[0];
}

// The device's own question of a node the app is asking, or logging in to, at
// the same time: each gets its own answer.
TEST_F(Requests, TheDevicesOwnIsNotTheApps) {
  FakeNode hill(208, "Hill");
  ASSERT_EQ(hill.add(ADV_CHAT), RESP_OK);
  hill.answer = false;
  hill.asked = [](const Bytes&) { return Bytes{ 1, 0x74, 1, 0x91 }; };
  static Bytes got;
  got.clear();
  auto to = [&](uint8_t cmd, const char* tail = "") {
    Frame f{ cmd };
    f.insert(f.end(), hill.key(), hill.key() + 32);
    f.insert(f.end(), tail, tail + strlen(tail));
    pushed();
    EXPECT_EQ(ask(f)[0], SENT);
    hill.serve(500);
  };
  for (uint8_t cmd : { 27, 26 }) {   // its status, a login
    to(cmd, cmd == 26 ? "pw" : "");
    got.clear();
    hill.answer = true;
    ASSERT_TRUE(the_mesh.sendUiRequest(hill.key(), REQ_TELEMETRY, [](const uint8_t* d, uint8_t n) { got.assign(d, d + n); }, nullptr));
    hill.serve();
    ASSERT_GE(got.size(), 4u) << (int)cmd;
    EXPECT_EQ(Bytes(got.begin(), got.begin() + 4), (Bytes{ 1, 0x74, 1, 0x91 }));
    for (const Frame& f : pushed()) EXPECT_LT(f[0], PUSH_LOGIN_OK) << "nothing of it to the app";
    hill.answer = false;
    hill.respond(deviceTime() + 99, { 1, 0, 0, 0, 5 });   // now the app's
    bool told = false;
    for (const Frame& f : pushed()) told |= f[0] == (cmd == 27 ? PUSH_STATUS : PUSH_LOGIN_FAIL);
    EXPECT_TRUE(told) << (int)cmd;
  }
  hill.remove();
  EXPECT_FALSE(the_mesh.sendUiRequest(hill.key(), REQ_TELEMETRY, nullptr, nullptr)) << "not a contact";
}

TEST_F(Requests, AboutItself) {
  const Frame r = ask({ 39, 0, 0, 0 });
  ASSERT_GE(r.size(), 12u);
  EXPECT_EQ(r[0], PUSH_TELEMETRY);
  const Frame me = devicePub();
  EXPECT_TRUE(!memcmp(&r[2], me.data(), 6));
  EXPECT_EQ(r[8 + 1], 0x74) << "the battery";
  EXPECT_EQ(r[8 + 2] << 8 | r[8 + 3], 400);
}

TEST_F(Requests, ThePathThereAndBack) {
  FakeNode hill(206, "Hill");
  ASSERT_EQ(hill.add(), RESP_OK);
  hill.route = { 0x21, 0x22 };
  hill.back = { 0x23 };
  Frame f{ 52, 0 };   // CMD_SEND_PATH_DISCOVERY_REQ
  f.insert(f.end(), hill.key(), hill.key() + 32);
  EXPECT_EQ(ask(f)[0], SENT);
  hill.serve();
  EXPECT_EQ(hill.discoveries, 1);
  Frame got;
  for (const Frame& p : pushed()) if (p[0] == PUSH_DISCOVERY) got = p;
  Frame want{ PUSH_DISCOVERY, 0 };
  want.insert(want.end(), hill.key(), hill.key() + 6);
  for (uint8_t b : { 2, 0x21, 0x22, 1, 0x23 }) want.push_back(b);
  EXPECT_EQ(got, want);
  EXPECT_EQ(contact(hill.key()).path_len, 0xFF) << "told, not taken";
  hill.remove();
}

// A room turning the login down says so; its saved password goes.
TEST_F(Requests, ALoginTurnedDown) {
  FakeNode club(207, "Club");
  ASSERT_EQ(club.add(ADV_ROOM), RESP_OK);
  club.password = "secret";
  auto login = [&](const char* pw) {
    Frame f{ 26 };   // CMD_SEND_LOGIN
    f.insert(f.end(), club.key(), club.key() + 32);
    f.insert(f.end(), pw, pw + strlen(pw));
    pushed();
    EXPECT_EQ(ask(f)[0], SENT);
  };
  login("secret");
  club.serve();
  auto got = pushed();
  ASSERT_FALSE(got.empty());
  EXPECT_EQ(got.back()[0], PUSH_LOGIN_OK);
  EXPECT_NE(readFile("/room_pw").find("secret"), std::string::npos);
  club.answer = false;
  login("other");
  club.serve(500);
  club.respond(1, { 0x01, 0, 0, 0 });   // anything but "OK" and RESP_SERVER_LOGIN_OK
  got = pushed();
  ASSERT_FALSE(got.empty());
  EXPECT_EQ(got.back()[0], PUSH_LOGIN_FAIL);
  EXPECT_TRUE(!memcmp(&got.back()[2], club.key(), 6));
  EXPECT_EQ(readFile("/room_pw").find("secret"), std::string::npos);
  club.remove();
}

// Logged out of, whichever place in the table it was kept in before.
TEST_F(Requests, ALogoutEndsTheConnection) {
  FakeNode a(209, "RoomA"), b(210, "RoomB");
  auto of = [&](uint8_t cmd, FakeNode& n) {
    Frame f{ cmd };
    f.insert(f.end(), n.key(), n.key() + 32);
    return f;
  };
  auto has = [&](FakeNode& n) { return ask(of(28, n))[0] == RESP_OK; };   // CMD_HAS_CONNECTION
  auto logout = [&](FakeNode& n) { EXPECT_EQ(ask(of(29, n))[0], RESP_OK); };
  auto login = [&](FakeNode& n) {
    Frame f = of(26, n);
    f.insert(f.end(), { 'p', 'w' });
    pushed();
    EXPECT_EQ(ask(f)[0], SENT);
    n.serve();
    const auto got = pushed();
    ASSERT_FALSE(got.empty());
    EXPECT_EQ(got.back()[0], PUSH_LOGIN_OK);
  };
  for (FakeNode* n : { &a, &b }) {
    ASSERT_EQ(n->add(ADV_ROOM), RESP_OK);
    n->password = "pw";
    n->keep_alive = 8;
    login(*n);
    EXPECT_TRUE(has(*n)) << (n == &a ? "A" : "B");
  }
  logout(a);
  EXPECT_FALSE(has(a));
  EXPECT_TRUE(has(b)) << "the other stays";
  logout(b);
  login(b);   // now in A's old place, its own old one still bearing its key
  EXPECT_TRUE(has(b));
  logout(b);
  EXPECT_FALSE(has(b));
  a.remove();
  b.remove();
}

FIRMWARE_TEST_MAIN()
