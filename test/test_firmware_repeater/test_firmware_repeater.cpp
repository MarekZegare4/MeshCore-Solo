#include "../firmware/FakeNode.h"

#include "MyMesh.h"

// The device as a repeater (Tools › Repeater, MyMesh::allowPacketForward): what
// it passes on, how it changes it, and what it leaves alone. The scopes it
// passes on are test_firmware_scopes'.

using namespace fw;
extern MyMesh the_mesh;

namespace {

using Bytes = std::vector<uint8_t>;
uint8_t others = 0;   // no two packets alike

mesh::Packet packet(uint8_t type, uint8_t route, const Bytes& path = {}, int hash_size = 1) {
  mesh::Packet p;
  p.header = (type << PH_TYPE_SHIFT) | route;
  p.path_len = (uint8_t)(((hash_size - 1) << 6) | (path.size() / hash_size));
  std::copy(path.begin(), path.end(), p.path);
  memset(p.payload, 0x55, 40);
  p.payload[1] = ++others;
  p.payload_len = 40;
  p.transport_codes[0] = p.transport_codes[1] = 0;
  return p;
}
void onAir(mesh::Packet& p, float snr = 8) {
  uint8_t raw[MAX_TRANS_UNIT + 8];
  hear(Frame(raw, raw + p.writeTo(raw)), snr);
}
// The copies of p the device sends within ms, each as its path; ms_taken: when the first went.
std::vector<Bytes> passed(const mesh::Packet& p, uint32_t ms = 6000, uint32_t* ms_taken = nullptr) {
  std::vector<Bytes> v;
  for (uint32_t t = 0; t < ms; t += 50) {
    pass(50, 50);
    for (const Frame& r : sent()) {
      mesh::Packet q;
      if (!q.readFrom(r.data(), (uint8_t)r.size()) || q.payload_len != p.payload_len || memcmp(q.payload, p.payload, p.payload_len)) continue;
      EXPECT_EQ(q.header, p.header);
      if (v.empty() && ms_taken) *ms_taken = t;
      v.emplace_back(q.path, q.path + q.getPathByteLen());
    }
  }
  return v;
}
std::vector<Bytes> through(mesh::Packet p, float snr = 8) { sent(); onAir(p, snr); return passed(p); }

Bytes self(int n) { const Frame k = devicePub(); return Bytes(k.begin(), k.begin() + n); }
Bytes operator+(Bytes a, const Bytes& b) { a.insert(a.end(), b.begin(), b.end()); return a; }
// A hash no one here has.
uint8_t other(int i) { const uint8_t me = self(1)[0]; uint8_t h = (uint8_t)(0x11 + i); return h == me ? 0xEE : h; }

const uint8_t FLOOD = ROUTE_TYPE_FLOOD, DIRECT = ROUTE_TYPE_DIRECT;
const uint8_t TXT = PAYLOAD_TYPE_TXT_MSG, GRP = PAYLOAD_TYPE_GRP_TXT;

class Repeater : public ::testing::Test {
protected:
  void SetUp() override {   // an empty flash has a radio of its own for it (repeater.network Custom)
    plain();
    ASSERT_EQ(cli("set repeater on"), "OK");
  }
  void TearDown() override {
    plain();
    pass(3000);
    sent();
  }
  static void plain() {
    for (const char* k : { "repeater off", "repeater.skip.adverts off", "repeater.max.hops Off", "repeater.yield Off", "repeater.min.snr Off",
                           "repeater.skip.dups off", "repeater.network Current" })
      EXPECT_EQ(cli(std::string("set ") + k), "OK") << k;
  }
};

}  // namespace

// A flood goes on once, this node's hash after the others'.
TEST_F(Repeater, AFlood) {
  const Bytes by = { other(0), other(1) };
  mesh::Packet p = packet(GRP, FLOOD, by);
  EXPECT_EQ(through(p), std::vector<Bytes>{ by + self(1) });
  EXPECT_TRUE(through(p).empty()) << "heard again";
  EXPECT_EQ(through(packet(TXT, FLOOD)), std::vector<Bytes>{ self(1) }) << "someone's message to someone";
  const Bytes two = { other(0), 1, other(1), 2 };
  EXPECT_EQ(through(packet(GRP, FLOOD, two, 2)), std::vector<Bytes>{ two + self(2) }) << "two-byte hashes";
  ASSERT_EQ(cli("set repeater off"), "OK");
  EXPECT_TRUE(through(packet(GRP, FLOOD)).empty());
}

// Direct: only when it's the next hop named, its hash taken off.
TEST_F(Repeater, ADirectOne) {
  const Bytes rest = { other(0), other(1) };
  EXPECT_EQ(through(packet(TXT, DIRECT, self(1) + rest)), std::vector<Bytes>{ rest });
  EXPECT_EQ(through(packet(TXT, DIRECT, self(1))), std::vector<Bytes>{ Bytes{} }) << "the last hop";
  EXPECT_TRUE(through(packet(TXT, DIRECT, rest + self(1))).empty()) << "not its turn";
  EXPECT_TRUE(through(packet(TXT, DIRECT)).empty()) << "heard straight";
  const Bytes two = { other(0), 1 };
  EXPECT_EQ(through(packet(TXT, DIRECT, self(2) + two, 2)), std::vector<Bytes>{ two });
  // The flood's limits don't cut a route that names this node.
  ASSERT_EQ(cli("set repeater.min.snr 5"), "OK");
  ASSERT_EQ(cli("set repeater.max.hops 1"), "OK");
  EXPECT_EQ(through(packet(TXT, DIRECT, self(1) + rest), -10), std::vector<Bytes>{ rest });
  ASSERT_EQ(cli("set repeater off"), "OK");
  EXPECT_TRUE(through(packet(TXT, DIRECT, self(1) + rest)).empty());
}

// An ACK on its way back: passed on as itself, once.
TEST_F(Repeater, AnAck) {
  mesh::Packet p = packet(PAYLOAD_TYPE_ACK, DIRECT, self(1) + Bytes{ other(0) });
  p.payload_len = 4;
  p.payload[0] = ++others;
  EXPECT_EQ(through(p), std::vector<Bytes>{ Bytes{ other(0) } });
  EXPECT_TRUE(through(p).empty());
  mesh::Packet q = packet(PAYLOAD_TYPE_ACK, DIRECT, Bytes{ other(0) } + self(1));
  q.payload_len = 4;
  q.payload[0] = ++others;
  EXPECT_TRUE(through(q).empty());
}

// What is for the device itself stops here.
TEST_F(Repeater, ItsOwn) {
  FakeNode ann(301, "Ann");
  ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
  const Bytes by = { other(0) };
  sent();
  ann.request({ 0x7F, 1 }, &by);
  pass(6000);
  for (const Frame& r : sent()) {
    mesh::Packet q;
    ASSERT_TRUE(q.readFrom(r.data(), (uint8_t)r.size()));
    EXPECT_NE(q.getPayloadType(), PAYLOAD_TYPE_REQ) << "passed on";
  }
  ann.remove();
}

TEST_F(Repeater, WeakOnes) {
  ASSERT_EQ(cli("set repeater.min.snr -5"), "OK");
  EXPECT_EQ(through(packet(GRP, FLOOD), -5).size(), 1u);
  EXPECT_TRUE(through(packet(GRP, FLOOD), -6).empty());
  ASSERT_EQ(cli("set repeater.min.snr Off"), "OK");
  EXPECT_EQ(through(packet(GRP, FLOOD), -20).size(), 1u);
}

TEST_F(Repeater, Adverts) {
  FakeNode hill(302, "Hill");
  auto adverts = [&](int hops) {
    sent();
    Bytes by;
    for (int i = 0; i < hops; i++) by.push_back(other(i));
    hill.advert(ADV_REPEATER, 0, 0, by);
    int n = 0;
    for (int t = 0; t < 60; t++) {
      pass(100);
      for (const Frame& r : sent()) {
        mesh::Packet q;
        n += q.readFrom(r.data(), (uint8_t)r.size()) && q.getPayloadType() == PAYLOAD_TYPE_ADVERT && !memcmp(q.payload, hill.key(), 32);
      }
    }
    return n;
  };
  EXPECT_EQ(adverts(0), 1);
  EXPECT_EQ(adverts(7), 1);
  EXPECT_EQ(adverts(8), 0) << "from far enough";
  EXPECT_EQ(through(packet(GRP, FLOOD, { other(0), other(1), other(2), other(3), other(4), other(5), other(6), other(7) })).size(), 1u);
  ASSERT_EQ(cli("set repeater.skip.adverts on"), "OK");
  EXPECT_EQ(adverts(0), 0);
  EXPECT_EQ(through(packet(GRP, FLOOD)).size(), 1u) << "only the adverts";
  hill.remove();
}

// Its own hash in the path already: a loop, at two of one byte (one byte is
// often another's), at one of more.
TEST_F(Repeater, Loops) {
  const Bytes a = { other(0) };
  EXPECT_EQ(through(packet(GRP, FLOOD, self(1) + a)).size(), 1u);
  EXPECT_TRUE(through(packet(GRP, FLOOD, self(1) + a + self(1) + a)).empty());
  const Bytes b = { other(0), 1 };
  EXPECT_TRUE(through(packet(GRP, FLOOD, self(2) + b, 2)).empty());
  EXPECT_TRUE(through(packet(GRP, FLOOD, self(3) + Bytes{ other(0), 1, 2 }, 3)).empty());
  EXPECT_EQ(through(packet(GRP, FLOOD, b + b, 2)).size(), 1u);
}

// Skip duplicates: another repeater heard passing it on first, this one leaves it.
TEST_F(Repeater, AnotherWasFirst) {
  ASSERT_EQ(cli("set repeater.yield x9"), "OK");   // waits long enough to hear it
  auto heardTwice = [] {
    mesh::Packet p = packet(GRP, FLOOD);
    sent();
    onAir(p);
    mesh::Packet q = p;
    q.path[0] = other(0);
    q.path_len = 1;
    onAir(q);
    return passed(p, 20000).size();
  };
  size_t n = 0;
  for (int i = 0; i < 5; i++) n += heardTwice();
  EXPECT_EQ(n, 5u);
  ASSERT_EQ(cli("set repeater.skip.dups on"), "OK");
  n = 0;
  for (int i = 0; i < 5; i++) n += heardTwice();
  EXPECT_LE(n, 1u) << "it may draw no wait at all";
}

// Yield: the wait before passing one on is so many times as long.
TEST_F(Repeater, Yields) {
  auto wait = [] {
    uint32_t sum = 0;
    for (int i = 0; i < 30; i++) {
      uint32_t t = 0;
      mesh::Packet p = packet(GRP, FLOOD);
      sent();
      onAir(p);
      EXPECT_EQ(passed(p, 8000, &t).size(), 1u);
      sum += t;
    }
    return sum / 30;
  };
  const uint32_t was = wait();
  ASSERT_EQ(cli("set repeater.yield x9"), "OK");
  EXPECT_GT(wait(), was * 4);
}

// Relaying on a radio of its own: on it only while it repeats, the chat's kept.
TEST_F(Repeater, ItsOwnRadio) {
  const float chat = the_mesh.radioFreq();
  ASSERT_EQ(cli("set repeater.radio 868.1,125,9,6"), "OK");
  EXPECT_FLOAT_EQ(the_mesh.radioFreq(), chat);
  ASSERT_EQ(cli("set repeater.network Custom"), "OK");
  EXPECT_FLOAT_EQ(the_mesh.radioFreq(), 868.1f);
  ASSERT_EQ(cli("set repeater off"), "OK");
  EXPECT_FLOAT_EQ(the_mesh.radioFreq(), chat);
}

FIRMWARE_TEST_MAIN()
