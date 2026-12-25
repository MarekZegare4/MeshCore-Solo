#include "../firmware/Harness.h"

#include <Packet.h>
#include <helpers/TransportKeyStore.h>

#include "MyMesh.h"

// The scope list on the air: a channel message goes out under its channel's
// scope, and a repeater set to its scopes only passes those on -- also after a
// scope was taken out of the list and the others moved down.

using namespace fw;

static TransportKey keyOf(const char* name) {
  TransportKeyStore s;
  TransportKey k;
  s.getAutoKeyFor(0, (std::string("#") + name).c_str(), k);
  return k;
}

// The scope of a message sent in channel 0: one of `names`, "*" for none.
static std::string sentUnder(const std::vector<std::string>& names) {
  sent();
  static uint8_t n = 0;
  Frame f{ 3, 0, 0, 1, 2, 3, 4, 'h', 'i', ++n };   // CMD_SEND_CHANNEL_TXT_MSG
  if (ask(f) != Frame{ RESP_OK }) return "not sent";
  for (int i = 0; i < 100; i++) {
    pass(100);
    for (const Frame& raw : sent()) {
      mesh::Packet p;
      if (!p.readFrom(raw.data(), (uint8_t)raw.size()) || p.getPayloadType() != PAYLOAD_TYPE_GRP_TXT) continue;
      if (!p.hasTransportCodes()) return "*";
      for (const std::string& s : names) if (keyOf(s.c_str()).calcTransportCode(&p) == p.transport_codes[0]) return s;
      return "another";
    }
  }
  return "nothing sent";
}

// Whether the repeater passes on a flood sent under that scope ("" none),
// heard after `hops` others.
static bool passedOn(const char* scope, int hops = 0) {
  sent();
  static uint8_t n = 0;
  mesh::Packet p;
  p.header = (PAYLOAD_TYPE_GRP_TXT << PH_TYPE_SHIFT) | (*scope ? ROUTE_TYPE_TRANSPORT_FLOOD : ROUTE_TYPE_FLOOD);
  p.path_len = (uint8_t)hops;
  for (int i = 0; i < hops; i++) p.path[i] = (uint8_t)(0xA0 + i);
  memset(p.payload, 0x55, 40);
  p.payload[1] = ++n;   // no two alike
  p.payload_len = 40;
  p.transport_codes[0] = p.transport_codes[1] = 0;
  if (*scope) p.transport_codes[0] = keyOf(scope).calcTransportCode(&p);
  uint8_t raw[MAX_TRANS_UNIT + 8];
  hear(Frame(raw, raw + p.writeTo(raw)));
  for (int i = 0; i < 60; i++) {
    pass(100);
    for (const Frame& r : sent()) {
      mesh::Packet q;
      if (q.readFrom(r.data(), (uint8_t)r.size()) && q.payload_len == 40 && q.payload[1] == p.payload[1]) return true;
    }
  }
  return false;
}

class Scopes : public ::testing::Test {
protected:
  void TearDown() override {
    for (const char* k : { "repeater off", "repeater.scope.only off", "scope.ch.0 Default", "scope.default *", "scopes none" })
      EXPECT_EQ(cli(std::string("set ") + k), "OK") << k;
  }
};

TEST_F(Scopes, AChannelsMessageGoesUnderItsScope) {
  const std::vector<std::string> all = { "hills", "city", "lake" };
  EXPECT_EQ(sentUnder(all), "*");
  ASSERT_EQ(cli("set scopes hills,city,lake"), "OK");
  EXPECT_EQ(sentUnder(all), "*") << "a list alone changes nothing";
  ASSERT_EQ(cli("set scope.default hills"), "OK");
  EXPECT_EQ(sentUnder(all), "hills") << "Default follows the default";
  ASSERT_EQ(cli("set scope.ch.0 lake"), "OK");
  EXPECT_EQ(sentUnder(all), "lake");
  ASSERT_EQ(cli("set scopes -city"), "OK");
  EXPECT_EQ(sentUnder(all), "lake") << "still its own after the list moved";
  ASSERT_EQ(cli("set scopes -hills"), "OK");
  EXPECT_EQ(sentUnder(all), "lake");
  EXPECT_EQ(get("scope.default"), "*") << "the default was taken out";
  ASSERT_EQ(cli("set scope.ch.0 *"), "OK");
  EXPECT_EQ(sentUnder(all), "*");
}

TEST_F(Scopes, ARepeaterPassesOnlyItsScopesOn) {
  EXPECT_FALSE(passedOn("")) << "no repeater";
  ASSERT_EQ(cli("set repeater on"), "OK");
  EXPECT_TRUE(passedOn(""));
  ASSERT_EQ(cli("set scopes hills,city,lake,sea"), "OK");
  ASSERT_EQ(cli("set repeater.scope.only on"), "OK");
  EXPECT_TRUE(passedOn("")) << "no scope of its own: nothing to filter by";

  ASSERT_EQ(cli("set scope.default hills"), "OK");
  ASSERT_EQ(cli("set repeater.scopes lake"), "OK");
  EXPECT_FALSE(passedOn(""));
  EXPECT_TRUE(passedOn("hills")) << "the default";
  EXPECT_FALSE(passedOn("city"));
  EXPECT_TRUE(passedOn("lake"));
  EXPECT_FALSE(passedOn("sea"));
  EXPECT_FALSE(passedOn("nowhere"));

  ASSERT_EQ(cli("set scopes -city"), "OK");   // lake and sea move down
  EXPECT_EQ(get("repeater.scopes"), "lake");
  EXPECT_TRUE(passedOn("lake"));
  EXPECT_FALSE(passedOn("sea"));
  EXPECT_TRUE(passedOn("hills"));
  ASSERT_EQ(cli("set scopes -lake"), "OK");
  EXPECT_EQ(get("repeater.scopes"), "none");
  EXPECT_FALSE(passedOn("lake"));
  EXPECT_FALSE(passedOn("sea")) << "sea took lake's place in the list, not its pick";
}

TEST_F(Scopes, ARepeatersOtherLimits) {
  ASSERT_EQ(cli("set repeater on"), "OK");
  EXPECT_TRUE(passedOn("", 3));
  ASSERT_EQ(cli("set repeater.max.hops 3"), "OK");
  EXPECT_TRUE(passedOn("", 2));
  EXPECT_FALSE(passedOn("", 3));
  ASSERT_EQ(cli("set repeater.max.hops Off"), "OK");
  EXPECT_TRUE(passedOn("", 3));
}

TEST(ScopeListTable, AddAndRemove) {
  const int MOST = ScopeList::MAX_SCOPE_ENTRIES;
  ScopeList l;
  EXPECT_EQ(l.add(""), 0);
  EXPECT_EQ(l.add(nullptr), 0);
  EXPECT_EQ(l.count, 0);
  for (int i = 1; i <= MOST; i++) EXPECT_EQ(l.add(("s" + std::to_string(i)).c_str()), i);
  EXPECT_EQ(l.add("more"), 0);
  EXPECT_EQ(l.count, MOST);
  EXPECT_STREQ(l.name(0), "*");
  EXPECT_TRUE(l.key(0).isNull());
  EXPECT_STREQ(l.name(3), "s3");
  EXPECT_EQ(memcmp(l.key(3).key, keyOf("s3").key, 16), 0);
  EXPECT_STREQ(l.name(200), "*") << "an index gone stale";
  EXPECT_TRUE(l.key(200).isNull());
  l.default_idx = 3;
  l.remove(1);
  EXPECT_EQ(l.default_idx, 2);
  EXPECT_STREQ(l.name(l.default_idx), "s3");
  l.remove(3);
  EXPECT_EQ(l.default_idx, 2);
  l.remove(2);
  EXPECT_EQ(l.default_idx, 0) << "taken out: unscoped";
  l.remove(0);
  l.remove(200);
  EXPECT_EQ(l.count, MOST - 3);
}

FIRMWARE_TEST_MAIN()
