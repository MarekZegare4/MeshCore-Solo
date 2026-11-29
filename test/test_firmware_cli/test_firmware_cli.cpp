#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

// The settings console (ui-core/SettingsCli.h) on the whole firmware:
// examples/companion_radio/main.cpp on the sim board, the ui-new frontend,
// spoken to with companion frames as the app, the configurator and
// tools/hwtest.py speak to it (env:native_firmware, variants/sim/platformio.ini).
// The tests share one device, as hwtest's do: each puts back what it changed.

void setup();
void loop();
extern "C" int sim_frame_send(const uint8_t* f, int len);
extern "C" int sim_frame_recv(uint8_t* out, int cap);

static const uint8_t CMD_ADD_UPDATE_CONTACT = 9, CMD_REMOVE_CONTACT = 15, CMD_RUN_CLI = 66;
static const uint8_t RESP_OK = 0, RESP_ERR = 1, RESP_CLI_REPLY = 29;
static const char* DATA = ".pio/sim_test_data";   // SIM_FS_DIR

using Frame = std::vector<uint8_t>;

// One frame to the firmware; every frame it writes until `done` says the
// last has come (or 50 loops have gone by).
template <typename Done>
static std::vector<Frame> roundTrip(const Frame& f, Done done) {
  std::vector<Frame> got;
  if (!sim_frame_send(f.data(), (int)f.size())) return got;
  for (int i = 0; i < 50; i++) {
    loop();
    static uint8_t out[65536];   // SimSerialInterface's
    const int n = sim_frame_recv(out, sizeof(out));
    for (int at = 0; at + 2 <= n;) {
      const int len = out[at] | out[at + 1] << 8;
      got.emplace_back(out + at + 2, out + at + 2 + len);
      at += 2 + len;
      if (done(got.back())) return got;
    }
  }
  return got;
}

static Frame cliFrame(const std::string& cmd) {
  Frame f{ CMD_RUN_CLI };
  f.insert(f.end(), cmd.begin(), cmd.end());
  return f;
}
static std::string text(const Frame& f) { return std::string(f.begin() + 1, f.end()); }

// A console command; its reply, or "(none)".
static std::string cli(const std::string& cmd) {
  if (1 + cmd.size() > 176) return "(longer than a frame)";   // MAX_FRAME_SIZE
  auto got = roundTrip(cliFrame(cmd), [](const Frame& r) { return !r.empty() && r[0] == RESP_CLI_REPLY; });
  return !got.empty() && got.back()[0] == RESP_CLI_REPLY ? text(got.back()) : "(none)";
}
// "get <key>" without its "> ".
static std::string get(const std::string& key) {
  const std::string r = cli("get " + key);
  return r.compare(0, 2, "> ") ? "(" + r + ")" : r.substr(2);
}
static bool startsWith(const std::string& s, const std::string& p) { return !s.compare(0, p.size(), p); }

static std::vector<std::string> split(const std::string& s, char sep) {
  std::vector<std::string> v;
  std::string part;
  std::istringstream in(s);
  while (std::getline(in, part, sep)) v.push_back(part);
  if (!s.empty() && s.back() == sep) v.push_back("");
  return v;
}

// A chat contact (or a room) added as the app adds one; the frame's code back.
static uint8_t addContact(uint8_t key0, const char* name, uint8_t type = 1) {
  Frame f{ CMD_ADD_UPDATE_CONTACT };
  for (int i = 0; i < 32; i++) f.push_back(i ? (uint8_t)(0x40 + i) : key0);
  f.push_back(type);   // ADV_TYPE_CHAT 1, ADV_TYPE_ROOM 3
  f.push_back(0);      // flags
  f.push_back(0xFF);   // no path yet
  f.insert(f.end(), 64, 0);
  char nm[32] = {};
  snprintf(nm, sizeof(nm), "%s", name);
  f.insert(f.end(), nm, nm + 32);
  f.insert(f.end(), 4, 0);   // last advert
  auto got = roundTrip(f, [](const Frame&) { return true; });
  return got.empty() ? 0xFF : got[0][0];
}
static void removeContact(uint8_t key0) {
  Frame f{ CMD_REMOVE_CONTACT };
  for (int i = 0; i < 32; i++) f.push_back(i ? (uint8_t)(0x40 + i) : key0);
  roundTrip(f, [](const Frame&) { return true; });
}

static std::string prefsFile() {
  std::ifstream in(std::string(DATA) + "/prefs.json");
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}

// ── The key list ────────────────────────────────────────────────────────────

// "keys" pages through every key once; a page past the last says so.
TEST(SettingsCli, KeysPageThroughEveryKeyOnce) {
  std::set<std::string> seen;
  int page = 1;
  for (;; page++) {
    std::string r = cli("keys " + std::to_string(page));
    ASSERT_LT(page, 30) << "keys never ends";
    if (r == "No more keys") break;
    const size_t more = r.find(" (more: keys ");
    ASSERT_LE(r.size(), 175u) << "page " << page << " doesn't fit a frame";
    if (more != std::string::npos) {
      EXPECT_EQ(r.substr(more), " (more: keys " + std::to_string(page + 1) + ")");
      r = r.substr(0, more);
    }
    for (const std::string& k : split(r, ' ')) EXPECT_TRUE(seen.insert(k).second) << k << " twice";
    if (more == std::string::npos) { EXPECT_EQ(cli("keys " + std::to_string(page + 1)), "No more keys"); break; }
  }
  EXPECT_EQ(cli("keys"), cli("keys 1"));
  EXPECT_EQ(cli("keys 0"), "No more keys");
  EXPECT_GT(seen.size(), 100u);
  EXPECT_TRUE(seen.count("clock.12h"));
  EXPECT_TRUE(seen.count("bot.dm.trigger"));
}

// The keys this board hasn't (no card to record coverage on, no WiFi, no
// frontend setting): not listed, and "not on this device" when named.
TEST(SettingsCli, KeysNotOnThisBoard) {
  const std::string all = cli("keys 1") + " " + cli("keys 2") + " " + cli("keys 3") + " ";
  for (const char* k : { "coverage", "wifi.networks", "wifi.add" }) {
    EXPECT_EQ(all.find(std::string(" ") + k + " "), std::string::npos) << k;
    EXPECT_EQ(cli(std::string("get ") + k), "Error, not on this device") << k;
    EXPECT_EQ(cli(std::string("opts ") + k), "Error, not on this device") << k;
  }
}

// "optsall": a frame a key, each "@key <opts>" as "optsat" gives it, the
// value after a "=key" frame where it's too long for the first, then "end N".
TEST(SettingsCli, OptsAllStreamsEveryKey) {
  auto got = roundTrip(cliFrame("optsall"), [](const Frame& r) { return r[0] == RESP_CLI_REPLY && startsWith(text(r), "> end "); });
  ASSERT_FALSE(got.empty());
  int keys = 0, at = 0;
  for (const Frame& f : got) {
    ASSERT_EQ(f[0], RESP_CLI_REPLY);
    const std::string t = text(f);
    if (t[0] == '@') {
      keys++;
      // The same as asking for it alone.
      for (;; at++) {
        const std::string one = cli("optsat " + std::to_string(at));
        ASSERT_NE(one, "No more keys") << t;
        if (one == "-") continue;
        EXPECT_EQ(one, t);
        at++;
        break;
      }
    } else if (t[0] == '=') {
      const size_t sp = t.find(' ');
      EXPECT_EQ(t.substr(sp + 1), get(t.substr(1, sp - 1)));
    }
  }
  EXPECT_EQ(text(got.back()), "> end " + std::to_string(keys));
  for (;; at++) {   // none left out at the end
    const std::string one = cli("optsat " + std::to_string(at));
    if (one == "No more keys") break;
    EXPECT_EQ(one, "-") << at;
  }
}

// ── Schema keys ─────────────────────────────────────────────────────────────

// Every switch and list: set to each of its choices by label, read back,
// and put back -- what the Settings screens show and what the console says
// are the same strings. Like hwtest's "settings", but every choice.
TEST(SettingsCli, EverySchemaKeyTakesEachOfItsChoices) {
  // Left alone: what moves the device's own state beyond the setting.
  const std::set<std::string> skip = { "advert.interval", "batt.shutdown" };
  int keys = 0, choices = 0;
  for (int i = 0;; i++) {
    const std::string r = cli("optsat " + std::to_string(i));
    if (r == "No more keys") break;
    if (r == "-") continue;
    const size_t sp = r.find(' ');
    const std::string key = r.substr(1, sp - 1);
    const std::vector<std::string> f = split(r.substr(sp + 1), '|');   // page/SECTION, label, value, choices...
    ASSERT_GE(f.size(), 3u) << r;
    if (f[2][0] == '#') continue;   // a text, list or pick ("#text:N", "#list|..."): below
    if (skip.count(key) || f.back() == "...") continue;
    const std::string was = get(key);
    EXPECT_EQ(was, f[2]) << key;
    keys++;
    for (size_t c = 3; c < f.size(); c++) {
      EXPECT_EQ(cli("set " + key + " " + f[c]), "OK") << key << " " << f[c];
      EXPECT_EQ(get(key), f[c]) << key;
      // Read back the same in the key's opts.
      const std::string again = cli("opts " + key);
      EXPECT_EQ(split(again, '|')[2], f[c]) << key;
      choices++;
    }
    EXPECT_EQ(cli("set " + key + " " + was), "OK") << key;
    EXPECT_EQ(get(key), was) << key;
  }
  EXPECT_GT(keys, 80);
  EXPECT_GT(choices, 300);
}

TEST(SettingsCli, SwitchTakesOnOffAndDigitsInAnyCase) {
  const std::string was = get("clock.12h");
  for (const char* v : { "ON", "1", "On" }) {
    EXPECT_EQ(cli(std::string("set clock.12h ") + v), "OK") << v;
    EXPECT_EQ(get("clock.12h"), "on") << v;
  }
  for (const char* v : { "OFF", "0", "oFf" }) {
    EXPECT_EQ(cli(std::string("set clock.12h ") + v), "OK") << v;
    EXPECT_EQ(get("clock.12h"), "off") << v;
  }
  EXPECT_EQ(cli("set clock.12h yes"), "Error, one of: on, off");
  EXPECT_EQ(cli("set clock.12h 2"), "Error, one of: on, off");
  cli("set clock.12h " + was);
}

// A list takes its index as well as its label; past the end, a fraction or
// junk after a number is none of them, and the error lists the labels.
TEST(SettingsCli, ListTakesItsIndex) {
  const std::vector<std::string> f = split(cli("opts alert.on"), '|');
  ASSERT_GE(f.size(), 5u);
  const std::string was = f[2];
  EXPECT_EQ(cli("set alert.on 1"), "OK");
  EXPECT_EQ(get("alert.on"), f[4]);
  std::string labels;
  for (size_t c = 3; c < f.size(); c++) labels += (c > 3 ? ", " : "") + f[c];
  for (const char* bad : { "99", "-1", "0.5", "1x", "" , "bogus" })
    EXPECT_EQ(cli(std::string("set alert.on ") + bad), "Error, one of: " + labels) << bad;
  cli("set alert.on " + was);
}

// A table (seconds, ...) takes one of its stored values, not one between.
TEST(SettingsCli, TableTakesItsStoredValues) {
  const std::string was = get("display.off");
  EXPECT_EQ(cli("set display.off 0"), "OK");   // Never
  const std::string never = get("display.off");
  EXPECT_EQ(cli("set display.off 60"), "OK");
  EXPECT_NE(get("display.off"), never);
  EXPECT_TRUE(startsWith(cli("set display.off 61"), "Error, one of: "));
  cli("set display.off " + was);
}

TEST(SettingsCli, ErrorsForNoKeyOrNoValue) {
  EXPECT_EQ(cli("get no.such.key"), "Unknown command");
  EXPECT_EQ(cli("set no.such.key 1"), "Unknown command");
  EXPECT_EQ(cli("opts no.such.key"), "Error, no key no.such.key (see keys)");
  EXPECT_EQ(cli("set clock.12h"), "Error, no value");
  // A key's name is the whole word: a prefix of one is no key.
  EXPECT_EQ(cli("get clock"), "Unknown command");
  EXPECT_EQ(cli("get clock.12hx"), "Unknown command");
}

// ── Texts, lists, picks ─────────────────────────────────────────────────────

TEST(SettingsCli, TextUpToItsSize) {
  const std::vector<std::string> f = split(cli("opts bot.dm.trigger"), '|');
  ASSERT_EQ(f.size(), 3u);
  ASSERT_TRUE(startsWith(f[2], "#text:"));
  const int max = std::stoi(f[2].substr(6));
  const std::string was = get("bot.dm.trigger");
  EXPECT_EQ(cli("set bot.dm.trigger Cześć, 你好"), "OK");   // UTF-8, kept as bytes
  EXPECT_EQ(get("bot.dm.trigger"), "Cześć, 你好");
  EXPECT_EQ(cli("set bot.dm.trigger " + std::string(max, 'x')), "OK");
  EXPECT_EQ(get("bot.dm.trigger"), std::string(max, 'x'));
  EXPECT_EQ(cli("set bot.dm.trigger " + std::string(max + 1, 'y')), "Error, at most " + std::to_string(max) + " bytes");
  EXPECT_EQ(get("bot.dm.trigger"), std::string(max, 'x'));   // unchanged
  EXPECT_EQ(cli("set bot.dm.trigger "), "OK");   // empty
  EXPECT_EQ(get("bot.dm.trigger"), "");
  cli("set bot.dm.trigger " + was);
  EXPECT_EQ(get("bot.dm.trigger"), was);
}

// A list: the names that are on, in the list's order whatever order they
// came in, any case, spaces round the commas; "none" clears it.
TEST(SettingsCli, ListOfNames) {
  const std::string was = get("alarm.days");
  EXPECT_EQ(cli("set alarm.days FRI, mon ,,sun"), "OK");
  EXPECT_EQ(get("alarm.days"), "sun,mon,fri");
  EXPECT_EQ(cli("set alarm.days none"), "OK");
  EXPECT_EQ(get("alarm.days"), "none");
  EXPECT_EQ(cli("set alarm.days mon,funday"), "Error, of: sun, mon, tue, wed, thu, fri, sat");
  EXPECT_EQ(get("alarm.days"), "none");   // unchanged
  EXPECT_EQ(cli("set alarm.days " + was), "OK");
  EXPECT_EQ(get("alarm.days"), was);
}

// The bot's commands: on by default, a list of what's allowed.
TEST(SettingsCli, BotAllowedCommands) {
  const std::vector<std::string> f = split(cli("opts bot.dm.allowed"), '|');
  ASSERT_GE(f.size(), 5u);
  EXPECT_EQ(f[2], "#list");
  const std::string was = get("bot.dm.allowed");
  EXPECT_EQ(cli("set bot.dm.allowed " + f[4] + "," + f[3]), "OK");
  EXPECT_EQ(get("bot.dm.allowed"), f[3] + "," + f[4]);
  EXPECT_EQ(cli("set bot.dm.allowed " + was), "OK");
  EXPECT_EQ(get("bot.dm.allowed"), was);
}

// The channels by name: a list (favourites) and a pick (the bot's channel).
TEST(SettingsCli, ChannelsByName) {
  const std::string fav = get("channels.favourite");
  EXPECT_EQ(cli("set channels.favourite public"), "OK");
  EXPECT_EQ(get("channels.favourite"), "Public");
  EXPECT_EQ(cli("set channels.favourite none"), "OK");
  EXPECT_EQ(get("channels.favourite"), "none");
  cli("set channels.favourite " + fav);

  const std::string ch = get("bot.ch1.channel");
  EXPECT_EQ(cli("set bot.ch1.channel PUBLIC"), "OK");
  EXPECT_EQ(get("bot.ch1.channel"), "Public");
  EXPECT_TRUE(startsWith(cli("set bot.ch1.channel #nowhere"), "Error, one of: Public")) << cli("set bot.ch1.channel #nowhere");
  cli("set bot.ch1.channel " + ch);
}

// Contacts by name: an SOS contact (chat contacts only, "none" clears it)
// and the favourite contacts' list -- the names the app gave them.
TEST(SettingsCli, ContactsByName) {
  EXPECT_EQ(cli("set sos.contact1 Alice"), "Error, one of: none here");
  ASSERT_EQ(addContact(0xA1, "Alice"), RESP_OK);
  ASSERT_EQ(addContact(0xB2, "Bob"), RESP_OK);
  ASSERT_EQ(addContact(0xC3, "Room 1", 3), RESP_OK);

  EXPECT_EQ(cli("set sos.contact1 alice"), "OK");
  EXPECT_EQ(get("sos.contact1"), "Alice");
  EXPECT_EQ(cli("set sos.contact1 Room 1"), "Error, one of: Alice, Bob");   // a room is no SOS contact
  EXPECT_EQ(cli("set sos.contact1 none"), "OK");
  EXPECT_EQ(get("sos.contact1"), "none");

  EXPECT_EQ(cli("set bot.room.room room 1"), "OK");
  EXPECT_EQ(get("bot.room.room"), "Room 1");
  EXPECT_EQ(cli("set bot.room.room none"), "OK");

  EXPECT_EQ(get("contacts.favourite"), "none");
  EXPECT_EQ(cli("set contacts.favourite Bob,Room 1"), "OK");
  EXPECT_EQ(get("contacts.favourite"), "Bob,Room 1");
  EXPECT_EQ(cli("set contacts.favourite none"), "OK");
  EXPECT_EQ(get("contacts.favourite"), "none");

  removeContact(0xA1);
  removeContact(0xB2);
  removeContact(0xC3);
  EXPECT_EQ(cli("set sos.contact1 Alice"), "Error, one of: none here");
}

// Home's favourites: a channel, a contact, or none -- a slot pinned twice
// moves.
TEST(SettingsCli, HomeFavourites) {
  const std::string f1 = get("home.fav1"), f2 = get("home.fav2");
  EXPECT_EQ(cli("set home.fav1 Public"), "OK");
  EXPECT_EQ(get("home.fav1"), "Public");
  EXPECT_EQ(cli("set home.fav2 public"), "OK");
  EXPECT_EQ(get("home.fav2"), "Public");
  EXPECT_EQ(get("home.fav1"), "none");   // moved, not twice
  EXPECT_EQ(cli("set home.fav2 none"), "OK");
  EXPECT_EQ(get("home.fav2"), "none");
  cli("set home.fav1 " + f1);
  cli("set home.fav2 " + f2);
}

TEST(SettingsCli, AlarmTime) {
  const std::string was = get("alarm.time");
  EXPECT_EQ(cli("set alarm.time 7:05"), "OK");
  EXPECT_EQ(get("alarm.time"), "07:05");
  EXPECT_EQ(cli("set alarm.time 23:59"), "OK");
  EXPECT_EQ(get("alarm.time"), "23:59");
  for (const char* bad : { "24:00", "7:60", "7", "7:5x", "-1:00", "" })
    EXPECT_EQ(cli(std::string("set alarm.time ") + bad), "Error, a time as HH:MM") << bad;
  EXPECT_EQ(get("alarm.time"), "23:59");
  cli("set alarm.time " + was);
}

// A radio preset: "name,freq,bw,sf,cr", numbers as the console shows them.
TEST(SettingsCli, RadioPreset) {
  EXPECT_EQ(get("radio.preset1"), "");
  EXPECT_EQ(cli("set radio.preset1 Hills,869.4625,62.50,8,5"), "OK");
  EXPECT_EQ(get("radio.preset1"), "Hills,869.4625,62.5,8,5");
  const std::string err = cli("set radio.preset1 x");
  EXPECT_TRUE(startsWith(err, "Error, name,freq,bw,sf,cr")) << err;
  for (const char* bad : { ",869.5,250,11,5", "A,50,250,11,5", "A,869.5,0,11,5", "A,869.5,250,4,5",
                           "A,869.5,250,11,9", "A,869.5,250,11", "A,869.5,250,11,5,1" })
    EXPECT_EQ(cli(std::string("set radio.preset1 ") + bad), err) << bad;
  EXPECT_EQ(get("radio.preset1"), "Hills,869.4625,62.5,8,5");
  EXPECT_EQ(cli("set radio.preset1 none"), "OK");
  EXPECT_EQ(get("radio.preset1"), "");
}

// The screen PIN is only ever set: "get" gives nothing back.
TEST(SettingsCli, LockPin) {
  for (const char* bad : { "123", "123456789", "12a4" })
    EXPECT_EQ(cli(std::string("set lock.pin ") + bad), "Error, 4 to 8 digits, or nothing for none") << bad;
  EXPECT_EQ(cli("set lock.pin 4321"), "OK");
  EXPECT_EQ(get("lock.pin"), "");
  EXPECT_EQ(prefsFile().find("4321"), std::string::npos);   // a hash, not the digits
  EXPECT_EQ(cli("set lock.pin "), "OK");
}

// ── Quick messages and melodies ─────────────────────────────────────────────

TEST(SettingsCli, QuickMessages) {
  const std::string was = get("msg.1");
  EXPECT_EQ(cli("set msg.1 Jestem w schronisku, wszystko OK"), "OK");
  EXPECT_EQ(get("msg.1"), "Jestem w schronisku, wszystko OK");
  // "msgs" shows the first 24 bytes, never half a character.
  EXPECT_EQ(cli("set msg.1 xąąąąąąąąąąąąąąąąąąą"), "OK");   // 2 bytes each after the x: byte 24 is inside one
  const std::string list = cli("msgs");
  EXPECT_NE(list.find("1: xąąąąąąąąąąą..."), std::string::npos) << list;
  EXPECT_EQ(cli("get msg.0"), cli("get msg.99"));
  EXPECT_TRUE(startsWith(cli("get msg.0"), "Error, msg.1 to msg."));
  EXPECT_EQ(cli("get msg.x"), "Unknown command");
  EXPECT_EQ(cli("set msg.1 " + std::string(139, 'z')), "OK");   // custom_msgs: 140 bytes
  EXPECT_EQ(get("msg.1"), std::string(139, 'z'));
  EXPECT_EQ(cli("set msg.1 " + std::string(140, 'z')), "Error, at most 139 bytes");
  EXPECT_EQ(cli("set msg.1"), "OK");   // emptied
  EXPECT_EQ(get("msg.1"), "");
  cli("set msg.1 " + was);
}

TEST(SettingsCli, Melodies) {
  const std::string was = get("melody.1");
  EXPECT_EQ(cli("set melody.1 150 29314a00"), "OK");
  EXPECT_EQ(get("melody.1"), "150 29314a00");
  EXPECT_EQ(cli("set melody.1 120"), "OK");   // no notes
  EXPECT_EQ(get("melody.1"), "120 ");
  EXPECT_EQ(cli("set melody.1 100 29"), "Error, set melody.N <bpm 60/90/120/150/180> <hex notes>");
  for (const char* bad : { "120 2", "120 zz", "120 80" })
    EXPECT_EQ(cli(std::string("set melody.1 ") + bad), "Error, notes are hex bytes 00-7f") << bad;
  EXPECT_EQ(cli("set melody.1 120 " + std::string(64, '1')), "OK");   // MAX_NOTES 32
  EXPECT_EQ(get("melody.1"), "120 " + std::string(64, '1'));
  EXPECT_EQ(cli("set melody.1 120 " + std::string(66, '1')), "Error, at most 32 notes");
  EXPECT_EQ(get("melody.1"), "120 " + std::string(64, '1'));
  // melody.dm is a key, not a melody.
  EXPECT_TRUE(startsWith(cli("get melody.dm"), "> "));
  cli("set melody.1 " + was);
  EXPECT_EQ(get("melody.1"), was);
}

// ── Waypoints, chats, battery curve, repeater scopes ───────────────────────

// "wpts", "get/set wpt.N": added one past the last, replaced, deleted (those
// after move up), up to the store's capacity.
TEST(SettingsCli, Waypoints) {
  ASSERT_TRUE(startsWith(cli("wpts"), "> 0/")) << cli("wpts");
  const int cap = std::stoi(cli("wpts").substr(4));
  EXPECT_EQ(cli("get wpt.1"), "Error, no waypoints");
  EXPECT_EQ(cli("set wpt.2 50.1,19.9 X"), "Error, wpt.1 to wpt.1");
  EXPECT_EQ(cli("set wpt.1 50.06143,19.93658 Schronisko"), "OK");
  EXPECT_EQ(cli("get wpt.1"), "> 50.061430,19.936580 Schronisko");
  EXPECT_EQ(cli("set wpt.2 -33.856784,151.215297 Opera"), "OK");
  EXPECT_EQ(cli("wpts"), "> 2/" + std::to_string(cap));
  EXPECT_EQ(cli("get wpt.2"), "> -33.856784,151.215297 Opera");
  EXPECT_EQ(cli("get wpt.3"), "Error, wpt.1 to wpt.2");
  EXPECT_EQ(cli("set wpt.1 nowhere"), "Error, set wpt.N <lat>,<lon> <label>");
  // Degrees with a decimal point, as a shared position carries them (the
  // same parser skips "5,6" in a message's text).
  EXPECT_EQ(cli("set wpt.1 50,19 X"), "Error, set wpt.N <lat>,<lon> <label>");
  EXPECT_EQ(cli("set wpt.1 49.2,20.0 Szczyt"), "OK");   // replaced in place
  EXPECT_EQ(cli("get wpt.1"), "> 49.200000,20.000000 Szczyt");
  EXPECT_EQ(cli("set wpt.1"), "OK");   // deleted: Opera moves up
  EXPECT_EQ(cli("get wpt.1"), "> -33.856784,151.215297 Opera");
  EXPECT_EQ(cli("set wpt.2"), "Error, no wpt.2");
  EXPECT_EQ(cli("get wpt.x"), "Unknown command");
  for (int i = 2; i <= cap; i++) ASSERT_EQ(cli("set wpt." + std::to_string(i) + " 50.0," + std::to_string(i) + ".0 P" + std::to_string(i)), "OK") << i;
  EXPECT_EQ(cli("set wpt." + std::to_string(cap + 1) + " 50.0,1.0 more"), "Error, full (" + std::to_string(cap) + ")");
  while (cli("wpts") != "> 0/" + std::to_string(cap)) ASSERT_EQ(cli("set wpt.1"), "OK");
}

// The configurator's Chats tab: "send" as from the keyboard, "hist list"
// the conversations newest first, "hist <conv> <j> [<off>]" a message (its
// text from a byte on), "hist read" its unread to 0.
TEST(SettingsCli, ChatHistory) {
  EXPECT_EQ(cli("hist list 0"), "> end");
  EXPECT_EQ(cli("send ch 0"), "Error, no text");
  EXPECT_EQ(cli("send ch 0 Cześć wszystkim"), "OK");
  std::string l = cli("hist list 0");
  ASSERT_TRUE(startsWith(l, "> ch|0|Public|1|0|")) << l;
  std::string m = cli("hist ch 0 0");
  std::vector<std::string> f = split(m, '|');   // > count, ts, o<ack>, bytes, text
  ASSERT_EQ(f.size(), 5u) << m;
  EXPECT_EQ(f[0], "> 1");
  EXPECT_EQ(f[1], l.substr(l.rfind('|') + 1));   // the conversation's last ts
  EXPECT_EQ(f[2][0], 'o');
  EXPECT_EQ(f[4], "Me: Cześć wszystkim");
  EXPECT_EQ(std::stoi(f[3]), (int)f[4].size());
  // From byte 4 on; from the middle of "ś" the text starts at what's there.
  EXPECT_EQ(split(cli("hist ch 0 0 4"), '|')[4], "Cześć wszystkim");
  EXPECT_EQ(cli("hist ch 0 1"), "> 1|none");
  EXPECT_EQ(cli("hist ch 1 0"), "> 0|none");

  ASSERT_EQ(addContact(0xA1, "Alice"), RESP_OK);
  const unsigned long later = std::stoul(l.substr(l.rfind('|') + 1)) + 60;   // a minute on: newer than the channel's
  EXPECT_TRUE(startsWith(cli("time " + std::to_string(later)), "> "));   // the clock as now set
  EXPECT_EQ(cli("send dm a1414243 Hej Alice"), "OK");
  l = cli("hist list 0");   // the newest conversation first
  ASSERT_TRUE(startsWith(l, "> dm|a1414243|Alice|1|0|")) << l;
  EXPECT_TRUE(startsWith(cli("hist list 1"), "> ch|0|Public|"));
  EXPECT_EQ(cli("hist list 2"), "> end");
  m = cli("hist dm a1414243 0");
  EXPECT_EQ(split(m, '|')[4], "Hej Alice") << m;
  EXPECT_EQ(cli("hist read dm a1414243"), "OK");
  EXPECT_EQ(cli("hist read ch 0"), "OK");
  EXPECT_EQ(cli("hist read dm 00000000"), "Error, no such contact");
  EXPECT_EQ(cli("send dm 00000000 x"), "Error, no such contact");
  EXPECT_EQ(cli("hist read xx"), "Error, hist read ch <idx> | dm <key hex8>");
  EXPECT_EQ(cli("hist dm a14142zz 0"), "Error, hist ch <idx> | dm <key hex8> <n> [<from byte>]");
  EXPECT_EQ(cli("hist ch 999 0"), "Error, hist ch <idx> | dm <key hex8> <n> [<from byte>]");
  EXPECT_EQ(cli("hist ch 0 x"), "Error, hist <conv> <n> [<from byte>]");
  removeContact(0xA1);
}

// "batt.curve": eleven rising mV values or builtin; one set by hand is the
// curve's source from then on.
TEST(SettingsCli, BatteryCurve) {
  const std::string was = get("batt.curve");
  EXPECT_EQ(get("batt.curve.src"), was == "builtin" ? "builtin" : get("batt.curve.src"));
  const std::string c = "3000,3300,3500,3600,3680,3740,3800,3870,3950,4060,4180";
  EXPECT_EQ(cli("set batt.curve " + c), "OK");
  EXPECT_EQ(get("batt.curve"), c);
  EXPECT_EQ(get("batt.curve.src"), "manual");
  EXPECT_EQ(cli("set batt.curve 3000, 3300 ,3500,3600,3680,3740,3800,3870,3950,4060,4190"), "OK");   // spaces round commas
  EXPECT_EQ(get("batt.curve"), "3000,3300,3500,3600,3680,3740,3800,3870,3950,4060,4190");
  const std::string err = cli("set batt.curve 1");
  EXPECT_TRUE(startsWith(err, "Error, set batt.curve <11 mV values")) << err;
  for (const char* bad : { "3000,3300,3500,3600,3680,3740,3800,3870,3950,4060",          // ten
                           "3000,3300,3500,3600,3680,3740,3800,3870,3950,4060,4180,4200", // twelve
                           "3000,3300,3200,3600,3680,3740,3800,3870,3950,4060,4180",      // falls
                           "1000,3300,3500,3600,3680,3740,3800,3870,3950,4060,4180",      // below the range
                           "3000,3300,3500,3600,3680,3740,3800,3870,3950,4060,4180x" })
    EXPECT_EQ(cli(std::string("set batt.curve ") + bad), err) << bad;
  EXPECT_EQ(get("batt.curve"), "3000,3300,3500,3600,3680,3740,3800,3870,3950,4060,4190");
  EXPECT_EQ(cli("set batt.curve builtin"), "OK");
  EXPECT_EQ(get("batt.curve"), "builtin");
  EXPECT_EQ(get("batt.curve.src"), "builtin");
  EXPECT_EQ(cli("get batt.curvex"), "Unknown command");
  if (was != "builtin") cli("set batt.curve " + was);
}

// With no scopes set up (Settings > Radio), there's nothing to pick.
TEST(SettingsCli, RepeaterScopesNoneSetUp) {
  EXPECT_EQ(get("repeater.scopes"), "none");
  EXPECT_EQ(cli("set repeater.scopes hills"), "Error, scopes: none set up (Settings > Radio)");
  EXPECT_EQ(cli("set repeater.scopes none"), "OK");
  EXPECT_EQ(get("repeater.scopes"), "none");
}

// ── Saved ───────────────────────────────────────────────────────────────────

// What's set is in the settings file at once, not at the next save.
TEST(SettingsCli, SetIsSaved) {
  const std::string was = get("msg.4");
  EXPECT_EQ(cli("set msg.4 zapisane-od-razu"), "OK");
  EXPECT_NE(prefsFile().find("zapisane-od-razu"), std::string::npos);
  EXPECT_EQ(cli("set bot.dm.reply odpowiedz-zapisana"), "OK");
  EXPECT_NE(prefsFile().find("odpowiedz-zapisana"), std::string::npos);
  cli("set bot.dm.reply ");
  cli("set msg.4 " + was);
  EXPECT_EQ(prefsFile().find("zapisane-od-razu"), std::string::npos);
}

int main(int argc, char** argv) {
  std::filesystem::remove_all(DATA);   // a first boot each run
  setup();
  for (int i = 0; i < 20; i++) loop();
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
