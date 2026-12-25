#include "../firmware/FakeNode.h"

#include "MyMesh.h"
#include "SimSerialInterface.h"

// The phone app's frames (MyMesh::handleCmdFrame) on the whole firmware:
// messages out and in, their queue, logins, the radio, signing, statistics --
// and frames cut short, which must change nothing.

using namespace fw;

extern MyMesh the_mesh;

namespace {

const uint8_t ERR_UNSUPPORTED = 1, ERR_NOT_FOUND = 2, ERR_FULL = 3, ERR_STATE = 4, ERR_ARG = 6;
const uint8_t SENT = 6, NO_MORE = 10, PUSH_CONFIRMED = 0x82, PUSH_WAITING = 0x83, PUSH_LOGIN_OK = 0x85;
Frame err(uint8_t code) { return { RESP_ERR, code }; }

void put32(Frame& f, uint32_t v) { for (int i = 0; i < 4; i++) f.push_back((uint8_t)(v >> (8 * i))); }
uint32_t u32(const Frame& f, size_t at) { uint32_t v = 0; if (f.size() >= at + 4) memcpy(&v, &f[at], 4); return v; }

std::vector<Frame> pushed(uint8_t code);

// An app connected while this lives: the device pushes to it.
struct Connected {
  Connected() { SimSerialInterface::connected() = true; }
  ~Connected() { SimSerialInterface::connected() = false; loop(); pushed(0); }
};

// What the device pushed on its own since the last ask, by its code.
std::vector<Frame> pushed(uint8_t code) {
  std::vector<Frame> v;
  static uint8_t out[65536];
  const int n = sim_frame_recv(out, sizeof(out));
  for (int at = 0; at + 2 <= n;) {
    const int len = out[at] | out[at + 1] << 8;
    if (len && out[at + 2] == code) v.emplace_back(out + at + 2, out + at + 2 + len);
    at += 2 + len;
  }
  return v;
}

Frame textTo(const uint8_t* key, const std::string& text, uint8_t type = 0) {
  Frame f{ 2, type, 0 };   // CMD_SEND_TXT_MSG
  put32(f, deviceTime());
  f.insert(f.end(), key, key + 6);
  f.insert(f.end(), text.begin(), text.end());
  return f;
}

Frame query(uint8_t ver) { return ask({ 22, ver }); }   // CMD_DEVICE_QUERY: the app's protocol version

// The messages waiting, each frame as the app gets it.
std::vector<Frame> waiting() {
  std::vector<Frame> v;
  for (int i = 0; i < 1000; i++) {
    const Frame f = ask({ 10 });   // CMD_SYNC_NEXT_MESSAGE
    if (f == Frame{ NO_MORE }) break;
    v.push_back(f);
  }
  return v;
}
std::string after(const Frame& f, size_t at) { return f.size() < at ? "" : std::string(f.begin() + at, f.end()); }

}  // namespace

TEST(App, AMessageOut) {
  FakeNode ann(101, "Ann");
  ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
  const Frame r = ask(textTo(ann.key(), "Cześć Ann"));
  ASSERT_EQ(r.size(), 10u);
  EXPECT_EQ(r[0], SENT);
  EXPECT_EQ(r[1], 1) << "no way to it known: a flood";
  EXPECT_NE(u32(r, 2), 0u);
  EXPECT_GT(u32(r, 6), 0u) << "how long to wait";
  ann.serve();
  EXPECT_EQ(ann.texts, std::vector<std::string>{ "Cześć Ann" });
  ann.remove();
}

TEST(App, AnAckIsToldOnce) {
  FakeNode ann(102, "Ann");
  ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
  ann.acks = true;
  const Frame r = ask(textTo(ann.key(), "hello"));
  ASSERT_EQ(r[0], SENT);
  ann.serve();
  ASSERT_EQ(ann.texts, std::vector<std::string>{ "hello" });
  const std::vector<Frame> ok = pushed(PUSH_CONFIRMED);
  ASSERT_EQ(ok.size(), 1u);
  EXPECT_EQ(u32(ok[0], 1), u32(r, 2)) << "the code the app was given";
  ann.serve();
  EXPECT_TRUE(pushed(PUSH_CONFIRMED).empty());
  ann.remove();
}

TEST(App, AMessageToNobody) {
  EXPECT_EQ(ask(textTo(testKey(0xEE).data(), "hi")), err(ERR_NOT_FOUND));
  ASSERT_EQ(addContact(0x21, "Bob"), RESP_OK);
  EXPECT_EQ(ask(textTo(testKey(0x21).data(), "hi", 9)), err(ERR_UNSUPPORTED)) << "a kind of text there isn't";
  removeContact(0x21);
  EXPECT_EQ(ask({ 3, 0, 39, 1, 2, 3, 4, 'h' }), err(ERR_NOT_FOUND)) << "a channel slot in no use";
  EXPECT_EQ(ask({ 3, 1, 0, 1, 2, 3, 4, 'h' }), err(ERR_UNSUPPORTED));
}

TEST(App, MessagesWaitForTheApp) {
  FakeNode ann(103, "Ann");
  FakeChannel ch(2, "#talk", 0x33);
  ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
  ch.setUp();
  waiting();
  for (const uint8_t ver : { (uint8_t)3, (uint8_t)1 }) {   // the newer frames, and an old app's
    ASSERT_EQ(query(ver)[0], 13);
    pass(2000);   // the same words in the same second would be one message heard twice
    ann.dm("first");
    ch.say("Bob", "second", { 0xA1, 0xA2 });
    ann.dm("third");
    const std::vector<Frame> m = waiting();
    ASSERT_EQ(m.size(), 3u) << (int)ver;
    const size_t h = ver >= 3 ? 4 : 1;   // code, then SNR and two reserved from version 3
    EXPECT_EQ(m[0][0], ver >= 3 ? 16 : 7);
    EXPECT_EQ(m[1][0], ver >= 3 ? 17 : 8);
    if (ver >= 3) EXPECT_EQ((int8_t)m[0][1], 8 * 4) << "the SNR, in quarters";
    EXPECT_TRUE(!memcmp(&m[0][h], ann.key(), 6));
    EXPECT_EQ(m[0][h + 6], 0xFF) << "came direct";
    EXPECT_EQ(after(m[0], h + 6 + 1 + 1 + 4), "first");
    EXPECT_EQ(m[1][h], 2) << "the channel's slot";
    EXPECT_EQ(m[1][h + 1], 2) << "two hops";
    EXPECT_EQ(after(m[1], h + 1 + 1 + 1 + 4), "Bob: second");
    EXPECT_EQ(after(m[2], h + 6 + 1 + 1 + 4), "third");
    EXPECT_EQ(ask({ 10 }), Frame{ NO_MORE });
  }
  {
    Connected app;
    pushed(0);
    ann.dm("fourth");
    EXPECT_EQ(pushed(PUSH_WAITING).size(), 1u);
  }
  EXPECT_EQ(waiting().size(), 1u);
  query(3);
  ch.remove();
  ann.remove();
}

// More than the queue holds: the oldest channel message makes room, a direct
// one never does.
TEST(App, AFullQueueKeepsTheDirectOnes) {
  FakeNode ann(104, "Ann");
  FakeChannel ch(2, "#talk", 0x33);
  ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
  ch.setUp();
  query(3);
  waiting();
  ann.dm("keep me");
  for (int i = 0; i < OFFLINE_QUEUE_SIZE + 5; i++) ch.say("Bob", "n" + std::to_string(i));
  const std::vector<Frame> m = waiting();
  ASSERT_EQ(m.size(), (size_t)OFFLINE_QUEUE_SIZE);
  EXPECT_EQ(after(m[0], 4 + 6 + 1 + 1 + 4), "keep me");
  EXPECT_EQ(after(m[1], 4 + 1 + 1 + 1 + 4), "Bob: n6") << "the oldest six went";
  EXPECT_EQ(after(m.back(), 4 + 1 + 1 + 1 + 4), "Bob: n" + std::to_string(OFFLINE_QUEUE_SIZE + 4));
  ch.remove();
  ann.remove();
}

TEST(App, Login) {
  FakeNode hill(105, "Hill");
  ASSERT_EQ(hill.add(), RESP_OK);
  hill.password = "secret";
  auto login = [&](const std::string& pw) {
    Frame f{ 26 };   // CMD_SEND_LOGIN
    f.insert(f.end(), hill.key(), hill.key() + 32);
    f.insert(f.end(), pw.begin(), pw.end());
    const Frame r = ask(f);
    EXPECT_EQ(r[0], SENT);
    hill.serve();
    return pushed(PUSH_LOGIN_OK);
  };
  EXPECT_TRUE(login("wrong").empty());
  const std::vector<Frame> ok = login("secret");
  ASSERT_EQ(ok.size(), 1u);
  EXPECT_EQ(ok[0][1], 1) << "admin";
  EXPECT_TRUE(!memcmp(&ok[0][2], hill.key(), 6));
  EXPECT_EQ(hill.logins, (std::vector<std::string>{ "wrong", "secret" }));
  Frame nobody{ 26 };
  const Frame k = testKey(0xEE);
  nobody.insert(nobody.end(), k.begin(), k.end());
  EXPECT_EQ(ask(nobody), err(ERR_NOT_FOUND));
  hill.remove();
}

TEST(App, Stats) {
  EXPECT_EQ(ask({ 56, 0 }).size(), 2u + 2 + 4 + 2 + 1);     // core
  EXPECT_EQ(ask({ 56, 1 }).size(), 2u + 2 + 1 + 1 + 4 + 4);  // radio
  FakeChannel ch(2, "#talk", 0x33);
  ch.setUp();
  const Frame was = ask({ 56, 2 });   // packets
  ASSERT_EQ(was.size(), 2u + 7 * 4);
  ch.say("Bob", "one more");
  const Frame now = ask({ 56, 2 });
  EXPECT_EQ(u32(now, 2 + 16), u32(was, 2 + 16) + 1) << "one more flood heard";
  EXPECT_EQ(ask({ 56, 9 }), err(ERR_ARG));
  ch.remove();
}

TEST(App, RadioParams) {
  const std::string was = get("radio");
  auto set = [](uint32_t khz, uint32_t bw_hz, uint8_t sf, uint8_t cr) {
    Frame f{ 11 };   // CMD_SET_RADIO_PARAMS
    put32(f, khz);
    put32(f, bw_hz);
    f.push_back(sf);
    f.push_back(cr);
    return ask(f);
  };
  EXPECT_EQ(set(868500, 125000, 9, 6), Frame{ RESP_OK });
  EXPECT_EQ(get("radio"), "868.5,125,9,6");
  EXPECT_EQ(set(100, 125000, 9, 6), err(ERR_ARG));
  EXPECT_EQ(set(868500, 1000, 9, 6), err(ERR_ARG));
  EXPECT_EQ(set(868500, 125000, 4, 6), err(ERR_ARG));
  EXPECT_EQ(set(868500, 125000, 13, 6), err(ERR_ARG));
  EXPECT_EQ(set(868500, 125000, 9, 9), err(ERR_ARG));
  EXPECT_EQ(get("radio"), "868.5,125,9,6") << "unchanged by a wrong one";
  EXPECT_EQ(cli("set radio " + was).substr(0, 2), "OK");
}

TEST(App, SignedByTheDevicesKey) {
  EXPECT_EQ(ask({ 34, 1, 2 }), err(ERR_STATE)) << "not started";
  EXPECT_EQ(ask({ 35 }), err(ERR_STATE));
  const Frame start = ask({ 33 });
  ASSERT_EQ(start.size(), 6u);
  const uint32_t room = u32(start, 2);
  std::vector<uint8_t> data;
  Frame part{ 34 };
  for (int i = 0; i < 170; i++) part.push_back((uint8_t)(i * 7));
  while (data.size() + 170 <= room) {
    ASSERT_EQ(ask(part), Frame{ RESP_OK });
    data.insert(data.end(), part.begin() + 1, part.end());
  }
  EXPECT_EQ(ask(part), err(ERR_FULL)) << "more than it said it takes";
  const Frame sig = ask({ 35 });
  ASSERT_EQ(sig.size(), 65u);
  const Frame pub = devicePub();
  EXPECT_TRUE(mesh::Identity(pub.data()).verify(&sig[1], data.data(), (int)data.size()));
  EXPECT_EQ(ask({ 35 }), err(ERR_STATE)) << "finished: gone";
}

// A name longer than the device keeps: cut on a whole letter, as the console
// cuts it.
TEST(App, ALongName) {
  const std::string was = get("name");
  std::string name = "a";
  for (int i = 0; i < 20; i++) name += "ż";
  Frame f{ 8 };   // CMD_SET_ADVERT_NAME
  f.insert(f.end(), name.begin(), name.end());
  EXPECT_EQ(ask(f), Frame{ RESP_OK });
  EXPECT_EQ(get("name"), name.substr(0, 31));
  name = "b" + name;
  f.insert(f.begin() + 1, 'b');
  EXPECT_EQ(ask(f), Frame{ RESP_OK });
  EXPECT_EQ(get("name"), name.substr(0, 30));
  cli("set name " + was);
}

// A frame cut short is refused: what it lacks isn't taken from the frame before.
TEST(App, AFrameCutShortChangesNothing) {
  ASSERT_EQ(addContact(0x31, "Stays"), RESP_OK);
  Frame get_key{ 30 };   // CMD_GET_CONTACT_BY_KEY
  const Frame k = testKey(0x31);
  get_key.insert(get_key.end(), k.begin(), k.end());
  for (const uint8_t code : { 15, 16, 30 }) {   // remove, share, get by key
    ASSERT_EQ(ask(get_key)[0], RESP_CONTACT);   // its key is in the buffer now
    EXPECT_EQ(ask({ code })[0], RESP_ERR) << (int)code;
    EXPECT_TRUE(contact(0x31).found) << (int)code;
  }
  removeContact(0x31);

  struct { uint8_t code; const char* what; } sets[] = { { 11, "radio" }, { 12, "tx" }, { 21, "tuning" }, { 38, "other" }, { 58, "autoadd" } };
  auto state = [] { return get("radio") + " " + get("tx") + " " + after(ask({ 43 }), 0) + after(ask({ 59 }), 0) + get("telemetry.base") + get("advert.loc"); };
  const std::string was = state();
  for (const auto& s : sets) {
    Frame full(170, 0x05);   // what the buffer held: no command of ours
    full[0] = 0xF0;
    ask(full);
    EXPECT_EQ(ask({ s.code })[0], RESP_ERR) << s.what;
    EXPECT_EQ(state(), was) << s.what;
  }
}

FIRMWARE_TEST_MAIN()
