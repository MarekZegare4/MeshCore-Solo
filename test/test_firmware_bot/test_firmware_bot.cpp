#include "../firmware/FakeNode.h"

#include "MyMesh.h"
#include <helpers/UTF8Helpers.h>

// The bot answering on the air (MyMeshBot.h): in direct messages, on a
// channel and in a room; whom, how often, when not, and which commands.
// (test_bot_commands has the command table alone.)

using namespace fw;

namespace {

const uint32_t GAP = 11000;   // past the 10 s between answers

class Bot : public ::testing::Test {
protected:
  void set(const std::string& what) { ASSERT_EQ(cli("set " + what), "OK") << what; }
  void SetUp() override {
    pass(GAP, 1000);
    was_time = deviceTime();
  }
  void TearDown() override {
    for (const char* k : { "bot.dm off", "bot.dm.commands off", "bot.dm.actions off", "bot.dm.allow All", "bot.dm.position All",
                           "bot.dm.trigger", "bot.dm.reply", "bot.ch1 off", "bot.ch1.commands off", "bot.ch1.trigger", "bot.ch1.reply",
                           "bot.room off", "bot.room.commands off", "bot.room.trigger", "bot.room.reply", "bot.quiet.from 00:00",
                           "bot.quiet.to 00:00", "bot.gap 10 s", "contacts.favourite none", "tz.offset 0" })
      EXPECT_EQ(cli(std::string("set ") + k + (strchr(k, ' ') ? "" : " ")), "OK") << k;
    const std::string all = "ping,batt,temp,time,loc,hops,path,snr,dist,status,help,gps,buzz,advert,gpio1-4";
    EXPECT_EQ(cli("set bot.dm.allowed " + all), "OK");
    sent();
  }
  uint32_t was_time = 0;
};

// What Ann gets back for a message, "" for nothing; the gap waited out first.
std::string answer(FakeNode& n, const std::string& text, uint32_t wait = GAP) {
  pass(wait, 1000);
  sent();
  n.texts.clear();
  n.dm(text);
  n.serve();
  EXPECT_LE(n.texts.size(), 1u);
  return n.texts.empty() ? "" : n.texts[0];
}
std::string answer(FakeChannel& c, const std::string& text, uint32_t wait = GAP, const std::vector<uint8_t>& path = {}) {
  pass(wait, 1000);
  sent();
  c.heard.clear();
  c.say("Bob", text, path);
  c.listen();
  EXPECT_LE(c.heard.size(), 1u);
  const size_t at = c.heard.empty() ? std::string::npos : c.heard[0].find(": ");
  return at == std::string::npos ? "" : c.heard[0].substr(at + 2);
}

}  // namespace

TEST_F(Bot, AnswersATriggerInADirectMessage) {
  FakeNode ann(201, "Ann");
  ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
  set("bot.dm.trigger hej, dzień dobry");
  set("bot.dm.reply Cześć {name}");
  EXPECT_EQ(answer(ann, "hej"), "") << "the bot is off";
  set("bot.dm on");
  EXPECT_EQ(answer(ann, "no HEJ tam"), "Cześć Ann") << "anywhere in it, any case";
  EXPECT_EQ(answer(ann, "dzień dobry"), "Cześć Ann") << "the second phrase";
  EXPECT_EQ(answer(ann, "witam"), "");
  EXPECT_EQ(answer(ann, "hej"), "Cześć Ann");
  EXPECT_EQ(answer(ann, "hej", 1000), "") << "within 10 s of the last";
  set("bot.dm.trigger *");
  EXPECT_EQ(answer(ann, "anything"), "Cześć Ann");
  ann.remove();
}

TEST_F(Bot, FavouritesOnly) {
  FakeNode ann(202, "Ann");
  ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
  set("bot.dm on");
  set("bot.dm.trigger hej");
  set("bot.dm.reply yes");
  set("bot.dm.commands on");
  set("bot.dm.allow Favourites");
  EXPECT_EQ(answer(ann, "hej"), "");
  EXPECT_EQ(answer(ann, "!ping"), "");
  set("contacts.favourite Ann");
  EXPECT_EQ(answer(ann, "hej"), "yes");
  EXPECT_EQ(answer(ann, "!ping"), "pong");
  ann.remove();
}

TEST_F(Bot, Commands) {
  FakeNode ann(203, "Ann");
  ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
  EXPECT_EQ(answer(ann, "!ping"), "") << "commands are off";
  set("bot.dm.commands on");
  EXPECT_EQ(answer(ann, "!ping"), "pong") << "without the auto-reply on";
  EXPECT_EQ(answer(ann, "@[Me] !PING"), "pong") << "a reply to us, any case";
  EXPECT_EQ(answer(ann, "try !ping"), "") << "only at the start";
  EXPECT_EQ(answer(ann, "!nonsense"), "");
  EXPECT_EQ(answer(ann, "!ping !hops"), "pong | known route");
  EXPECT_EQ(answer(ann, "!buzz 5"), "") << "an action, and they are off";
  set("bot.dm.actions on");
  EXPECT_EQ(answer(ann, "!buzz 5"), "Buzzing 5 s");
  set("bot.dm.allowed batt,help");
  EXPECT_EQ(answer(ann, "!ping"), "") << "not among the allowed";
  EXPECT_NE(answer(ann, "!batt"), "");
  EXPECT_EQ(answer(ann, "!buzz 5"), "");
  ann.remove();
}

// The position leaves only when allowed: !loc off hides it in !status and
// "Position: Favourites" from the others.
TEST_F(Bot, PositionOnlyWhenAllowed) {
  FakeNode ann(204, "Ann");
  ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
  Frame pos{ 14 };   // CMD_SET_ADVERT_LATLON
  for (const int32_t v : { 50061000, 19937000 }) for (int k = 0; k < 4; k++) pos.push_back((uint8_t)((uint32_t)v >> (8 * k)));
  ASSERT_EQ(ask(pos), Frame{ RESP_OK });
  set("bot.dm.commands on");
  EXPECT_NE(answer(ann, "!loc").find("50.061"), std::string::npos);
  EXPECT_NE(answer(ann, "!status").find("50.061"), std::string::npos);
  set("bot.dm.position Favourites");
  EXPECT_EQ(answer(ann, "!loc"), "");
  EXPECT_EQ(answer(ann, "!status").find("50.0"), std::string::npos);
  set("contacts.favourite Ann");
  EXPECT_NE(answer(ann, "!loc").find("50.061"), std::string::npos);
  set("bot.dm.allowed status,dist,gps");
  EXPECT_EQ(answer(ann, "!loc"), "");
  const std::string s = answer(ann, "!status");
  EXPECT_NE(s, "");
  EXPECT_EQ(s.find("50.0"), std::string::npos) << s;
  std::fill(pos.begin() + 1, pos.end(), 0);
  ask(pos);
  ann.remove();
}

TEST_F(Bot, OnItsChannel) {
  FakeChannel ch(3, "#bots", 0x44), other(4, "#other", 0x45);
  ch.setUp();
  other.setUp();
  set("bot.ch1.channel #bots");
  set("bot.ch1.trigger hej");
  set("bot.ch1.reply Cześć {name}, {hops}");
  EXPECT_EQ(answer(ch, "hej"), "") << "off";
  set("bot.ch1 on");
  EXPECT_NE(answer(ch, "hej").find("Cześć Bob"), std::string::npos);
  EXPECT_EQ(answer(other, "hej"), "") << "another channel";
  EXPECT_EQ(answer(ch, "!ping"), "");
  set("bot.ch1.commands on");
  EXPECT_EQ(answer(ch, "!ping"), "pong");
  EXPECT_EQ(answer(ch, "!ping", 1000), "") << "one gap for the channel";
  EXPECT_EQ(answer(ch, "!path", GAP, { 0xA1, 0xB2 }), "a1:b2");
  set("bot.gap 1 min");
  EXPECT_EQ(answer(ch, "hej"), "");
  EXPECT_NE(answer(ch, "hej", 61000), "");

  // Another bot with the same words doesn't set off an endless exchange.
  set("bot.gap 10 s");
  set("bot.ch1.trigger *");
  set("bot.ch1.reply same");
  EXPECT_EQ(answer(ch, "same"), "");
  EXPECT_EQ(answer(ch, "other"), "same");
  ch.remove();
  other.remove();
}

TEST_F(Bot, InItsRoom) {
  FakeNode room(205, "Room"), another(206, "Another");
  ASSERT_EQ(room.add(ADV_ROOM), RESP_OK);
  ASSERT_EQ(another.add(ADV_ROOM), RESP_OK);
  ASSERT_EQ(addContact(0x41, "Bob"), RESP_OK);
  const Frame bob = testKey(0x41);
  auto reply = [&](FakeNode& r, const std::string& text, uint32_t age = 0) {
    pass(GAP, 1000);
    sent();
    r.texts.clear();
    r.post(bob.data(), text, age ? deviceTime() - age : 0);
    r.serve();
    return r.texts.empty() ? std::string() : r.texts[0];
  };
  set("bot.room.room Room");
  set("bot.room.trigger hej");
  set("bot.room.reply Cześć {name}");
  EXPECT_EQ(reply(room, "hej"), "");
  set("bot.room on");
  EXPECT_EQ(reply(room, "hej"), "Cześć Bob") << "the author's name, not the room's";
  EXPECT_EQ(reply(another, "hej"), "") << "another room";
  EXPECT_EQ(reply(room, "hej", 3600), "") << "an old post replayed after a login";
  set("bot.room.commands on");
  EXPECT_EQ(reply(room, "!ping"), "pong");
  removeContact(0x41);
  another.remove();
  room.remove();
}

// Quiet hours: no auto-reply anywhere, no commands in public; a command in a
// direct message is asked for and still answered.
TEST_F(Bot, QuietHours) {
  FakeNode ann(207, "Ann");
  FakeChannel ch(3, "#bots", 0x44);
  ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
  ch.setUp();
  for (const char* k : { "bot.dm on", "bot.dm.trigger hej", "bot.dm.reply yes", "bot.dm.commands on", "bot.ch1 on",
                         "bot.ch1.channel #bots", "bot.ch1.trigger hej", "bot.ch1.reply yes", "bot.ch1.commands on" }) set(k);
  const int h = atoi(cli("clock").substr(13, 2).c_str());
  char hours[2][32];
  snprintf(hours[0], 32, "bot.quiet.from %02d:00", (h + 23) % 24);
  snprintf(hours[1], 32, "bot.quiet.to %02d:00", (h + 3) % 24);
  set(hours[0]);
  set(hours[1]);
  EXPECT_EQ(answer(ann, "hej"), "");
  EXPECT_EQ(answer(ch, "hej"), "");
  EXPECT_EQ(answer(ch, "!ping"), "");
  EXPECT_EQ(answer(ann, "!ping"), "pong");
  snprintf(hours[0], 32, "bot.quiet.from %02d:00", (h + 3) % 24);
  snprintf(hours[1], 32, "bot.quiet.to %02d:00", (h + 6) % 24);
  set(hours[1]);
  set(hours[0]);
  EXPECT_EQ(answer(ann, "hej"), "yes");
  EXPECT_EQ(answer(ch, "!ping"), "pong");
  ch.remove();
  ann.remove();
}

// {dist} in a reply: from here to the sender, as !dist says it (#94).
TEST_F(Bot, DistanceToTheSenderInAReply) {
  auto here = [](int32_t lat, int32_t lon) {
    Frame pos{ 14 };   // CMD_SET_ADVERT_LATLON
    for (const int32_t v : { lat, lon }) for (int k = 0; k < 4; k++) pos.push_back((uint8_t)((uint32_t)v >> (8 * k)));
    ASSERT_EQ(ask(pos), Frame{ RESP_OK });
  };
  FakeNode ann(210, "Ann"), bob(211, "Bob"), eve(212, "Eve");
  FakeChannel ch(3, "#bots", 0x44);
  ASSERT_EQ(ann.add(ADV_CHAT, 50061000, 20077000), RESP_OK);   // 10 km east of here
  ASSERT_EQ(bob.add(ADV_CHAT, 50151000, 19937000), RESP_OK);   // 10 km north
  ASSERT_EQ(eve.add(ADV_CHAT), RESP_OK);                       // her position unknown
  ch.setUp();
  for (const char* k : { "bot.dm on", "bot.dm.trigger range", "bot.dm.reply {name}: {dist}", "bot.dm.commands on",
                         "bot.ch1 on", "bot.ch1.channel #bots", "bot.ch1.trigger range", "bot.ch1.reply {dist} {hops}" }) set(k);
  here(50061000, 19937000);
  const std::string east = answer(ann, "!dist");
  EXPECT_NE(east.find("km E"), std::string::npos) << east;
  EXPECT_EQ(answer(ann, "range"), "Ann: " + east);
  const std::string north = answer(ch, "range");
  EXPECT_NE(north.find("km N direct"), std::string::npos) << north;
  EXPECT_EQ(answer(eve, "range"), "Eve: no position");
  EXPECT_EQ(answer(eve, "!dist"), "dist: no position for you");
  here(0, 0);
  EXPECT_EQ(answer(ann, "range"), "Ann: no position");
  EXPECT_EQ(answer(ann, "!dist"), "dist: no position here");
  ch.remove();
  for (FakeNode* n : { &ann, &bob, &eve }) n->remove();
}

// An answer longer than a message holds goes out cut, not lost, and never in
// the middle of a letter.
TEST_F(Bot, ALongAnswerIsCutNotLost) {
  FakeNode ann(208, "Ann With A Rather Long Name Too");
  FakeChannel ch(3, "#bots", 0x44);
  ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
  ch.setUp();
  std::string words = "{name} {name} {name} ";
  while (words.size() + 2 <= 139) words += "ż";
  for (const std::string& k : { std::string("bot.dm on"), std::string("bot.dm.trigger hej"), "bot.dm.reply " + words, std::string("bot.dm.commands on"),
                                std::string("bot.dm.actions on"), std::string("bot.ch1 on"), std::string("bot.ch1.channel #bots"),
                                std::string("bot.ch1.trigger hej"), "bot.ch1.reply " + words }) set(k);
  for (const std::string& a : { answer(ann, "hej"), answer(ch, "hej") }) {
    EXPECT_GT(a.size(), 120u) << a;
    EXPECT_TRUE(mesh::validUtf8PrefixLength(a.c_str(), a.size()) == a.size()) << a;
    EXPECT_EQ(a.substr(a.size() - 2), "ż") << a;
  }
  const std::string all = answer(ann, "!help !status !snr !path !time !batt !dist");
  EXPECT_GT(all.size(), 120u) << "'" << all << "'";
  ch.remove();
  ann.remove();
}

// Three days of a question every ten minutes with nobody reading the queue (#82).
TEST_F(Bot, StillAnswersAfterDays) {
  FakeNode ann(209, "Ann");
  FakeChannel ch(3, "#bots", 0x44);
  ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
  ch.setUp();
  set("bot.dm.commands on");
  set("bot.ch1 on");
  set("bot.ch1.channel #bots");
  set("bot.ch1.commands on");
  for (int i = 0; i < 3 * 24 * 6; i++) {
    pass(580000, 10000);
    ASSERT_EQ(answer(ann, "!ping"), "pong") << "after " << i / 6 << " h";
    ASSERT_EQ(answer(ch, "!ping"), "pong") << "after " << i / 6 << " h";
  }
  ch.remove();
  ann.remove();
}

FIRMWARE_TEST_MAIN()
