#include <cstdlib>
#include <random>   // before Arduino.h's macros

#include "../firmware/FakeNode.h"

#include "MyMesh.h"

// Broken input on the whole firmware: the app's frames, console lines and
// packets off the air, whole ones cut, flipped and lengthened. The device must
// go on answering; under native_firmware_sanitize a byte read or written out of
// place ends the test. The same input every run: FUZZ_SEED takes another,
// FUZZ_ROUNDS more of it (each test's rounds).

using namespace fw;

namespace {

uint32_t env(const char* name, uint32_t otherwise) { const char* v = getenv(name); return v ? (uint32_t)atol(v) : otherwise; }

struct Fuzz : ::testing::Test {
  std::mt19937 rng{ env("FUZZ_SEED", 1) };
  uint32_t rounds = env("FUZZ_ROUNDS", 6000);

  uint32_t under(uint32_t n) { return rng() % n; }
  Frame bytes(size_t n) { Frame f(n); for (uint8_t& b : f) b = (uint8_t)rng(); return f; }

  // One to three things done to it: cut, a byte changed, a length-like
  // extreme put in, bytes added.
  Frame broken(Frame f, size_t keep, size_t max) {
    for (int i = 1 + under(3); i > 0; i--) {
      const size_t n = f.size();
      switch (under(4)) {
        case 0: if (n > keep) f.resize(keep + under(n - keep + 1)); break;
        case 1: if (n > keep) f[keep + under(n - keep)] = (uint8_t)rng(); break;
        case 2: { static const uint8_t odd[] = { 0, 1, 0x3F, 0x40, 0x7F, 0x80, 0xFE, 0xFF };
                  if (n > keep) f[keep + under(n - keep)] = odd[under(8)]; break; }
        case 3: { const Frame more = bytes(under(64)); f.insert(f.end(), more.begin(), more.end()); break; }
      }
    }
    if (f.size() > max) f.resize(max);
    return f;
  }
  void alive(uint32_t round) {
    sent();
    ask({ 5 });   // CMD_GET_DEVICE_TIME: takes what was still waiting to be read, too
    ASSERT_NE(cli("ver"), "(none)") << "no answer after round " << round;
  }
};

const uint8_t REBOOT = 19, FACTORY_RESET = 51;   // these end the program, as they should

}  // namespace

// Every command there is, from an almost whole frame down to its first byte.
TEST_F(Fuzz, AppFrames) {
  FakeNode ann(301, "Ann");
  FakeNode hill(302, "Hill");
  ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
  ASSERT_EQ(hill.add(), RESP_OK);
  std::vector<Frame> whole;
  for (uint8_t c = 1; c <= 70; c++) {
    if (c == REBOOT || c == FACTORY_RESET || c == CMD_RUN_CLI) continue;
    whole.push_back({ c });
    for (const FakeNode* n : { &ann, &hill }) {
      Frame f{ c };                                  // <key> <more>
      f.insert(f.end(), n->key(), n->key() + 32);
      f.insert(f.end(), 100, 1);
      whole.push_back(f);
      Frame g{ c, 0, 0, 1, 2, 3, 4 };                // <type> <attempt> <time> <key's start> <text>
      g.insert(g.end(), n->key(), n->key() + 6);
      g.insert(g.end(), 40, 'a');
      whole.push_back(g);
    }
    Frame h{ c, 0 };                                 // <slot> <name> <secret>
    h.insert(h.end(), 48, 'b');
    whole.push_back(h);
  }
  // Routes and language packs (0x7D, 0x7C): <what> <slot> <a start and a count>.
  for (int k = 0; k < 8; k++)
    for (uint8_t c : { 0x7C, 0x7D })
      for (uint8_t what = 0; what < 8; what++) {
        Frame f{ c, what, (uint8_t)under(4), 0, (uint8_t)under(8) };
        const Frame more = bytes(k * 20);
        f.insert(f.end(), more.begin(), more.end());
        whole.push_back(f);
      }
  for (uint32_t i = 0; i < rounds; i++) {
    const Frame& f = whole[under((uint32_t)whole.size())];
    const Frame b = broken(f, 1, MAX_FRAME);
    sim_frame_send(b.data(), (int)b.size());
    for (int k = 0; k < 3; k++) loop();
    if (i % 100 == 99) alive(i);
    if (HasFatalFailure()) return;
  }
}

// Console lines: each command's start with something else after it.
TEST_F(Fuzz, ConsoleLines) {
  const std::vector<std::string> starts = {
    "get ", "set ", "set name ", "set radio ", "set key ", "set msg", "set bot.", "set bot.ch1.cmds ", "set alarm.", "set tile",
    "set locator.", "set home", "set tz ", "time ", "clock", "clock sync", "advert", "region ", "region put ", "scope ", "password ",
    "gps ", "log ", "help", "help ", "ver", "neighbors", "wp ", "waypoint ", "route ", "trail ", "coverage ", "contacts", "channel ",
    "gpio ", "bot ", "msg ", "quick ", "hwcheck", "board", "stats-packets", "stats-radio", "stats-core", "sensor get ", "sensor set ",
  };
  for (uint32_t i = 0; i < rounds; i++) {
    const std::string& s = starts[under((uint32_t)starts.size())];
    Frame f = cliFrame(s);
    const size_t keep = f.size();
    const std::string more[] = { "", "on", "0", "-1", "99999999999999999999", "1,2,3,4,5,6,7,8,9", std::string(170, 'x'), std::string(170, ','),
                                 "%s%s%n", "zażółć gęślą jaźń", "00112233445566778899aabbccddeeff", "a b c d e f g h", "\"'\\" };
    const std::string& m = more[under(13)];
    f.insert(f.end(), m.begin(), m.end());
    f = broken(f, under(4) ? keep : 1, MAX_FRAME);
    const std::string line = text(f);
    // A word that ends the program, as it should.
    if (line.find("reboot") != std::string::npos || line.find("erase") != std::string::npos || line.find("poweroff") != std::string::npos) continue;
    sim_frame_send(f.data(), (int)f.size());
    for (int k = 0; k < 3; k++) loop();
    if (i % 100 == 99) alive(i);
    if (HasFatalFailure()) return;
  }
}

// Anything at all off the air, and whole packets broken.
TEST_F(Fuzz, Packets) {
  FakeNode ann(303, "Ann");
  ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
  cli("advert");
  pass(3000);
  std::vector<Frame> whole = sent();
  for (uint8_t type = 0; type < 16; type++)
    for (uint8_t route = 0; route < 4; route++) {
      Frame f{ (uint8_t)(type << 2 | route) };
      if (route == 0 || route == 3) f.insert(f.end(), 4, 9);   // transport codes
      f.insert(f.end(), { 3, 0x11, 0x22, 0x33 });
      f.insert(f.end(), { devicePub()[0], ann.key()[0] });
      f.insert(f.end(), 60, 7);
      whole.push_back(f);
    }
  for (uint32_t i = 0; i < rounds; i++) {
    const Frame f = under(4) ? broken(whole[under((uint32_t)whole.size())], 0, MAX_TRANS_UNIT) : bytes(1 + under(MAX_TRANS_UNIT));
    if (!f.empty()) hear(f, (int)under(40) - 20);
    if (i % 10 == 9) pass(500, 250);
    if (i % 100 == 99) alive(i);
    if (HasFatalFailure()) return;
  }
  ann.remove();
}

// Encrypted as they should be, by a contact, a room, a repeater and a channel
// the device knows -- with anything inside.
TEST_F(Fuzz, WhatIsInside) {
  FakeNode ann(304, "Ann"), room(305, "Room"), hill(306, "Hill");
  FakeChannel ch(3, "#bots", 0x44);
  ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
  ASSERT_EQ(room.add(ADV_ROOM), RESP_OK);
  ASSERT_EQ(hill.add(), RESP_OK);
  ch.setUp();
  for (const char* k : { "bot.dm on", "bot.dm.trigger *", "bot.dm.reply {name} {hops}", "bot.dm.commands on", "bot.dm.actions on",
                         "bot.ch1 on", "bot.ch1.channel #bots", "bot.ch1.commands on", "bot.ch1.trigger *", "bot.ch1.reply {name}",
                         "bot.room.room Room", "bot.room on", "bot.room.commands on", "bot.room.trigger *", "bot.room.reply {name}" })
    ASSERT_EQ(cli(std::string("set ") + k).compare(0, 2, "OK"), 0) << k;
  const std::string texts[] = { "!ping", "!help !status !path", "!gps fix 120", "[SOS] help {loc}", "MECP/0/M01 50.06143,19.93658", "@[Ann] hi",
                                "[LOC] 50.1,19.9", "[WAY] Hut 50.1,19.9", "Ann: hello", "zażółć", "+ @[Bob]", "", ": ", "geo:50.1,19.9" };
  const uint8_t types[] = { PAYLOAD_TYPE_REQ, PAYLOAD_TYPE_RESPONSE, PAYLOAD_TYPE_TXT_MSG, PAYLOAD_TYPE_PATH };
  for (uint32_t i = 0; i < rounds; i++) {
    Frame d;
    const uint32_t ts = deviceTime() + i;
    for (int b = 0; b < 4; b++) d.push_back((uint8_t)(ts >> (8 * b)));
    static const uint8_t kinds[] = { 0, 4, 8, 1, 3 };   // plain, command, signed; an attempt
    d.push_back(under(8) ? kinds[under(5)] : (uint8_t)rng());
    const std::string& t = texts[under(14)];
    d.insert(d.end(), t.begin(), t.end());
    if (under(3)) d = broken(d, under(2) ? 5 : 0, 165);
    if (under(6) == 0) d = bytes(1 + under(165));
    if (d.empty()) d.push_back(0);
    FakeNode* from[] = { &ann, &room, &hill };
    if (under(4) == 0) ch.payload(under(3) ? PAYLOAD_TYPE_GRP_TXT : PAYLOAD_TYPE_GRP_DATA, d, bytes(under(8)));
    else from[under(3)]->payload(types[under(4)], d);
    if (i % 5 == 4) pass(3000, 500);
    if (i % 100 == 99) alive(i);
    if (HasFatalFailure()) return;
  }
}

// Found by Packets: a trace shorter than its own header, or ending inside a
// hash, was looked up past its end.
TEST_F(Fuzz, ATraceCutShort) {
  const uint8_t direct = PAYLOAD_TYPE_TRACE << PH_TYPE_SHIFT | ROUTE_TYPE_DIRECT;
  for (uint8_t size = 0; size < 4; size++)
    for (uint8_t hops = 0; hops < 64; hops++)
      for (int len : { 1, 4, 8, 9, 10, 100, 183, 184 }) {
        Frame f{ direct, hops };
        f.insert(f.end(), hops, 1);
        Frame body(184, 0);
        body[8] = size;
        Frame before{ direct, 0 };   // the packet the buffer held before: its flags stay there
        before.insert(before.end(), body.begin(), body.end());
        for (int i = 0; i < 4; i++) hear(before);
        f.insert(f.end(), body.begin(), body.begin() + len);
        hear(f);
      }
  alive(0);
}

FIRMWARE_TEST_MAIN()
