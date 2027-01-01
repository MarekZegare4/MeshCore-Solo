#include "../firmware/Harness.h"
#include "../firmware/FakeNode.h"

#include <fstream>
#include <map>
#include <memory>
#include <set>

#include "MyMesh.h"

#include "UITask.h"
#include "../../examples/companion_radio/ui-core/UiCore.h"
#include "../../examples/companion_radio/ui-core/SoundControl.h"
#include "../../examples/companion_radio/i18n/I18n.h"   // the screen's language beside the console's
#include <helpers/MultiSerialInterface.h>

// The settings console (ui-core/SettingsCli.h) on the whole firmware
// (test/firmware/Harness.h): what the configurator and hwtest ask of it.

using namespace fw;

extern MyMesh the_mesh;
extern UITask ui_task;
extern MultiSerialInterface interface_manager;

static std::string prefsFile() { return readFile("/prefs.json"); }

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

// docs/solo/settings-keys.md: a row for every key here, with the label the
// Settings screen shows and, for a choice, exactly the values "opts" gives.
// tools/check.py checks the rows against the key table, other boards' too.
TEST(SettingsCli, KeysAreInTheDocs) {
  std::ifstream f("docs/solo/settings-keys.md");
  ASSERT_TRUE(f) << "run from the repository's root";
  std::map<std::string, std::vector<std::string>> rows;   // key -> its cells
  for (std::string line; std::getline(f, line);) {
    if (line.compare(0, 3, "| `")) continue;
    std::vector<std::string> c = split(line, '|');
    ASSERT_GE(c.size(), 5u) << line;
    for (std::string& s : c) {
      const size_t from = s.find_first_not_of(' ');
      s = from == std::string::npos ? "" : s.substr(from, s.find_last_not_of(' ') - from + 1);
    }
    rows[c[1].substr(1, c[1].size() - 2)] = c;
  }
  int choices = 0;
  for (int at = 0;; at++) {
    const std::string r = cli("optsat " + std::to_string(at));
    if (r == "No more keys") break;
    if (r[0] != '@') continue;   // not on this board
    const std::string key = r.substr(1, r.find(' ') - 1);
    const std::vector<std::string> o = split(r.substr(r.find("> ") + 2), '|');
    ASSERT_TRUE(rows.count(key)) << key << " has no row";
    const std::vector<std::string>& row = rows[key];
    if (o[2][0] == '#') {   // a text, a list or a name
      if (key == "sound") EXPECT_EQ(row[3], "`On`, `Off`, `Auto`");
      continue;
    }
    EXPECT_EQ(row[2], o[1]) << key;
    std::string want;
    if (o.size() == 5 && o[3] == "on" && o[4] == "off") want = "on / off";
    else for (size_t i = 3; i < o.size(); i++) want += (i > 3 ? ", `" : "`") + o[i] + "`";
    if (row[3].find("` to `") != std::string::npos || row[3].compare(0, 3, "as ") == 0 || o.back() == "...") continue;   // told shorter
    EXPECT_EQ(row[3], want) << key;
    choices++;
  }
  EXPECT_GT(choices, 80);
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

// Thresholds kept in metres, shown in feet with the imperial units on.
TEST(SettingsCli, ThresholdsFollowTheUnits) {
  EXPECT_NE(cli("opts share.move").find("250 m"), std::string::npos) << cli("opts share.move");
  ASSERT_EQ(cli("set units.imperial 1").substr(0, 2), "OK");
  const std::string r = cli("opts share.move");
  cli("set units.imperial 0");
  EXPECT_NE(r.find("820 ft"), std::string::npos) << r;
  EXPECT_EQ(r.find("0 m"), std::string::npos) << r;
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

// A Bluetooth link as the ESP32's: 4 frames wait, one goes a pass, a write
// with no room is refused. `held`: nothing goes at all.
struct NarrowLink : BaseSerialInterface {
  std::vector<Frame> waiting, sent;
  Frame in;
  int refused = 0;
  bool held = false;
  void enable() override { }
  void disable() override { }
  bool isEnabled() const override { return true; }
  bool isConnected() const override { return true; }
  bool isWriteBusy() const override { return !waiting.empty(); }
  bool canWriteFrame() const override { return waiting.size() < 4; }
  size_t writeFrame(const uint8_t src[], size_t len) override {
    if (!canWriteFrame()) { refused++; return 0; }
    waiting.emplace_back(src, src + len);
    return len;
  }
  size_t checkRecvFrame(uint8_t dest[]) override {
    if (!waiting.empty() && !held) { sent.push_back(waiting[0]); waiting.erase(waiting.begin()); }
    const size_t n = in.size();
    std::copy(in.begin(), in.end(), dest);
    in.clear();
    return n;
  }
};

static std::vector<std::string> optsAllOf(const std::vector<Frame>& frames) {
  std::vector<std::string> v;
  for (const Frame& f : frames) if (!f.empty() && f[0] == RESP_CLI_REPLY) v.push_back(text(f));
  return v;
}

// Bluetooth holds a few frames: "optsall" goes out as it takes them. Written
// all at once it ended after the first 4 (nRF52: 12), with no "end".
TEST(SettingsCli, OptsAllComesWholeOverBluetooth) {
  auto done = [](const Frame& r) { return r[0] == RESP_CLI_REPLY && startsWith(text(r), "> end "); };
  const auto usb = optsAllOf(roundTrip(cliFrame("optsall"), done));
  ASSERT_GT(usb.size(), 100u);

  NarrowLink ble;
  ASSERT_TRUE(interface_manager.addInterface(InterfaceType::Bluetooth, &ble));
  ble.in = cliFrame("optsall");
  for (int i = 0; i < 3; i++) loop();
  // USB asks for the same meanwhile: each link gets its own, whole.
  const auto beside = optsAllOf(roundTrip(cliFrame("optsall"), done));
  for (int i = 0; i < 1000 && (ble.sent.empty() || !done(ble.sent.back())); i++) loop();
  EXPECT_EQ(ble.refused, 0);
  EXPECT_EQ(optsAllOf(ble.sent), usb);
  EXPECT_EQ(beside, usb);

  // Asked with a tag: on every frame.
  ble.sent.clear();
  ble.in = cliFrame("k7|optsall");
  for (int i = 0; i < 1000 && (ble.sent.empty() || !startsWith(text(ble.sent.back()), "k7|> end ")); i++) loop();
  ASSERT_EQ(ble.sent.size(), usb.size());
  for (size_t i = 0; i < usb.size(); i++) {
    const std::string got = text(ble.sent[i]);
    if (got.size() > 4 && got.compare(got.size() - 4, 4, "|...") == 0)   // the tag's room: a choice fewer may fit
      EXPECT_EQ(got.substr(3, got.size() - 6), usb[i].substr(0, got.size() - 6));
    else EXPECT_EQ(got, "k7|" + usb[i]);
  }

  // The link gone half-way: the rest doesn't go to another.
  ble.sent.clear();
  ble.in = cliFrame("optsall");
  for (int i = 0; i < 5; i++) loop();
  interface_manager.removeInterface(&ble);
  static uint8_t out[65536];
  sim_frame_recv(out, sizeof(out));
  for (int i = 0; i < 50; i++) loop();
  EXPECT_EQ(sim_frame_recv(out, sizeof(out)), 0);
  EXPECT_FALSE(the_mesh.appFramesPending());
}

// Asked again before it ended (the page gave up and tried anew): from the
// start, after what the link still held of the first.
TEST(SettingsCli, OptsAllAskedAgainStartsOver) {
  NarrowLink ble;
  ASSERT_TRUE(interface_manager.addInterface(InterfaceType::Bluetooth, &ble));
  ble.in = cliFrame("optsall");
  for (int i = 0; i < 20; i++) loop();
  ASSERT_FALSE(startsWith(text(ble.sent.back()), "> end "));
  ble.sent.clear();
  ble.in = cliFrame("optsall");
  for (int i = 0; i < 1000 && (ble.sent.empty() || !startsWith(text(ble.sent.back()), "> end ")); i++) loop();
  interface_manager.removeInterface(&ble);
  const std::string first = cli("optsat 0");
  size_t at = 0;
  while (at < ble.sent.size() && text(ble.sent[at]) != first) at++;
  EXPECT_LE(at, 5u) << "the first run went on";
  int keys = 0;
  for (; at < ble.sent.size(); at++) keys += text(ble.sent[at])[0] == '@';
  EXPECT_EQ(text(ble.sent.back()), "> end " + std::to_string(keys));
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

// "Direct" until 2.7: as backups and people's scripts still have it.
TEST(SettingsCli, ZeroHopsByItsOldName) {
  for (const char* k : { "autoadd.max.hops", "advert.sound" }) {
    const std::string was = get(k);
    EXPECT_EQ(cli(std::string("set ") + k + " Direct").substr(0, 2), "OK") << k;
    EXPECT_EQ(get(k), "0 hops") << k;
    cli(std::string("set ") + k + " " + was);
  }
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

// A list longer than a reply (favourites the app marked; a set is one
// frame too): whole names only and "..." last, and that value set back is
// refused, since it would turn the rest off.
TEST(SettingsCli, LongListCutWholeAndNotSetBack) {
  for (int i = 0; i < 12; i++) {
    char nm[32];
    snprintf(nm, sizeof(nm), "Contact number %02d long", i);
    ASSERT_EQ(addContactFull((uint8_t)(0x10 + i), nm, ADV_CHAT, 1, 0, 0, 0), RESP_OK);
  }
  const std::string v = get("contacts.favourite");
  EXPECT_TRUE(v.size() > 4 && !v.compare(v.size() - 4, 4, ",...")) << v;
  const std::vector<std::string> names = split(v.substr(0, v.size() - 4), ',');
  EXPECT_LT(names.size(), 12u);
  for (size_t i = 0; i < names.size(); i++) {   // each whole, in order
    char nm[32];
    snprintf(nm, sizeof(nm), "Contact number %02d long", (int)i);
    EXPECT_EQ(names[i], nm);
  }
  const std::string back = names[0] + ", " + names[1] + ", ...";   // a name taken out, sent back
  EXPECT_TRUE(startsWith(cli("set contacts.favourite " + back), "Error, a list read cut short")) << cli("set contacts.favourite " + back);
  EXPECT_EQ(get("contacts.favourite"), v);   // all 12 still on

  // Read whole in parts: from = the names so far, till one ends without "...".
  std::vector<std::string> all;
  for (int part = 0; part < 12; part++) {
    const std::string r = get("contacts.favourite " + std::to_string(all.size()));
    const bool more = r.size() > 3 && !r.compare(r.size() - 3, 3, "...");
    for (const std::string& nm : split(more ? r.substr(0, r.size() - 3) : r, ',')) if (!nm.empty()) all.push_back(nm);
    if (!more) break;
  }
  ASSERT_EQ(all.size(), 12u);
  for (int i = 0; i < 12; i++) {
    char nm[32];
    snprintf(nm, sizeof(nm), "Contact number %02d long", i);
    EXPECT_EQ(all[i], nm);
  }
  EXPECT_EQ(get("contacts.favourite 12"), "none");   // past the end
  EXPECT_TRUE(startsWith(cli("get contacts.favourite x"), "Error, get <list> <from>"));
  EXPECT_TRUE(startsWith(cli("get clock.12h 1"), "Error, get <key>"));   // only a list has parts

  // Set in parts: "-" takes some off, "+" puts them back, the rest kept.
  EXPECT_EQ(cli("set contacts.favourite -" + all[0] + "," + all[11]), "OK");
  std::string r = get("contacts.favourite");
  EXPECT_TRUE(startsWith(r, all[1] + ",")) << r;
  EXPECT_EQ(get("contacts.favourite 10"), "none");   // 10 left
  EXPECT_EQ(get("contacts.favourite 9"), all[10]);
  EXPECT_EQ(cli("set contacts.favourite +" + all[11] + ", " + all[0]), "OK");
  EXPECT_EQ(get("contacts.favourite"), v);
  EXPECT_TRUE(startsWith(cli("set contacts.favourite +Nobody"), "Error, no contact Nobody"));
  EXPECT_EQ(get("contacts.favourite"), v);   // nothing changed

  EXPECT_EQ(cli("set contacts.favourite none"), "OK");
  for (int i = 0; i < 12; i++) removeContact((uint8_t)(0x10 + i));
}

// A list of channels or days takes "+" and "-" too.
TEST(SettingsCli, ListAddAndRemove) {
  const std::string was = get("alarm.days");
  EXPECT_EQ(cli("set alarm.days mon,fri"), "OK");
  EXPECT_EQ(cli("set alarm.days +sun, wed"), "OK");
  EXPECT_EQ(get("alarm.days"), "sun,mon,wed,fri");
  EXPECT_EQ(cli("set alarm.days -mon,sun"), "OK");
  EXPECT_EQ(get("alarm.days"), "wed,fri");
  EXPECT_EQ(get("alarm.days 1"), "fri");
  EXPECT_EQ(cli("set alarm.days " + was), "OK");
}

// The identity key out and in over USB (the sim's link), the screen's PIN
// after the frame's bytes when one is set.
TEST(CompanionCli, IdentityKeyBackupWithLockPin) {
  const Frame key = ask({ 23 });   // CMD_EXPORT_PRIVATE_KEY
  ASSERT_EQ(key.size(), 65u);
  EXPECT_EQ(key[0], 14);   // RESP_CODE_PRIVATE_KEY
  Frame in{ 24 };          // CMD_IMPORT_PRIVATE_KEY: the same key back
  in.insert(in.end(), key.begin() + 1, key.end());
  EXPECT_EQ(ask(in), Frame{ RESP_OK });

  ASSERT_EQ(cli("set lock.pin 4321"), "OK");
  EXPECT_EQ(ask({ 23 }), (Frame{ RESP_ERR, 4 }));   // no PIN: BAD_STATE
  EXPECT_EQ(ask({ 23, '1', '2', '3', '4' }), (Frame{ RESP_ERR, 4 }));
  EXPECT_EQ(ask({ 23, '4', '3', '2', '1' }), key);
  EXPECT_EQ(ask(in), (Frame{ RESP_ERR, 4 }));
  Frame in_pin = in;
  for (char c : std::string("4321")) in_pin.push_back((uint8_t)c);
  EXPECT_EQ(ask(in_pin), Frame{ RESP_OK });
  EXPECT_EQ(ask({ 23 })[0], RESP_ERR);
  EXPECT_EQ(cli("set lock.pin "), "OK");
  EXPECT_EQ(ask({ 23 }), key);   // the same identity all along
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
  // "none", as get reads a pick on an empty slot, goes back in (a backup's
  // value): an empty slot picked, the channel left alone.
  EXPECT_EQ(cli("set bot.ch1.channel none"), "OK");
  EXPECT_EQ(get("bot.ch1.channel"), "none");
  EXPECT_EQ(cli("set bot.ch1.channel none"), "OK");
  const std::string to = get("share.to");
  EXPECT_EQ(cli("set share.to none"), "OK");
  EXPECT_EQ(get("share.to"), "none");
  EXPECT_EQ(cli("set share.to " + to), "OK");
  EXPECT_EQ(get("share.to"), to);
  cli("set bot.ch1.channel " + ch);
  EXPECT_EQ(get("bot.ch1.channel"), ch);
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

// A comma in a name is "\\," in a list (ui-core/NameList.h), so a list read
// goes back in whole; a backslash is itself but before a comma or at the end.
TEST(SettingsCli, NamesWithCommas) {
  ASSERT_EQ(addContact(0xA1, "Doe, Jane"), RESP_OK);
  ASSERT_EQ(addContact(0xB2, "a\\b\\"), RESP_OK);
  ASSERT_EQ(addContact(0xC3, " Bob "), RESP_OK);
  EXPECT_EQ(cli("set contacts.favourite none"), "OK");
  EXPECT_EQ(cli("set contacts.favourite doe\\, jane,Bob, a\\b\\\\"), "OK");
  const std::string v = get("contacts.favourite");
  EXPECT_EQ(v, "Doe\\, Jane,a\\b\\\\, Bob ");
  EXPECT_EQ(cli("set contacts.favourite " + v), "OK");
  EXPECT_EQ(get("contacts.favourite"), v);
  EXPECT_EQ(get("contacts.favourite 1"), "a\\b\\\\, Bob ");
  EXPECT_EQ(cli("set contacts.favourite -Doe\\, Jane"), "OK");
  EXPECT_EQ(get("contacts.favourite"), "a\\b\\\\, Bob ");
  EXPECT_TRUE(startsWith(cli("set contacts.favourite Doe, Jane"), "Error, no contact Doe"));
  EXPECT_EQ(cli("set contacts.favourite none"), "OK");
  removeContact(0xA1);
  removeContact(0xB2);
  removeContact(0xC3);

  EXPECT_EQ(cli("set radio.preset2 Home, sweet,869.525,250,11,5"), "OK");
  EXPECT_EQ(get("radio.preset2"), "Home, sweet,869.525,250,11,5");
  EXPECT_EQ(cli("set radio.preset2 none"), "OK");
}

// Every channel slot taken: "none" is still none, and a wrong name's reply
// lists whole names only.
TEST(SettingsCli, ChannelPickNoneWithAllSlotsTaken) {
  const std::string was = get("bot.ch1.channel");
  std::vector<int> mine;
  for (int i = 0; i < MAX_GROUP_CHANNELS; i++) {
    ChannelDetails ch;
    if (!the_mesh.getChannel(i, ch) || ch.name[0]) continue;
    snprintf(ch.name, sizeof(ch.name), "A channel with a long name %02d", i);
    memset(ch.channel.secret, i + 1, sizeof(ch.channel.secret));
    ASSERT_TRUE(the_mesh.setChannel(i, ch));
    mine.push_back(i);
  }
  ASSERT_FALSE(mine.empty());
  EXPECT_EQ(cli("set bot.ch1.channel none"), "OK");
  EXPECT_EQ(get("bot.ch1.channel"), "none");
  for (const char* k : { "bot.ch1.channel", "share.to", "channels.favourite" }) {   // whole names, "..." last
    const std::string r = cli(std::string("set ") + k + " nowhere at all");
    EXPECT_TRUE(startsWith(r, "Error, ")) << r;
    EXPECT_EQ(r.substr(r.size() - 5), ", ...") << r;
    EXPECT_EQ(r.substr(r.size() - 10, 3), "me ") << r;
  }
  for (int i : mine) {
    ChannelDetails ch;
    memset(&ch, 0, sizeof(ch));
    EXPECT_TRUE(the_mesh.setChannel(i, ch));
  }
  EXPECT_EQ(cli("set bot.ch1.channel " + was), "OK");
}

// A channel picked and then removed: none, on or off, so what's put in its
// slot next isn't picked in its place.
TEST(SettingsCli, ARemovedChannelIsNoLongerPicked) {
  const std::string was = get("bot.ch1.channel"), to = get("share.to");
  int slot = -1;
  ChannelDetails ch, empty;
  memset(&empty, 0, sizeof(empty));
  for (int i = 0; i < MAX_GROUP_CHANNELS && slot < 0; i++) if (the_mesh.getChannel(i, ch) && !ch.name[0]) slot = i;
  ASSERT_GE(slot, 0);
  auto put = [&](const char* name) {   // as the app does (CMD_SET_CHANNEL)
    Frame f(2 + 32 + 16, 0);
    f[0] = 32;
    f[1] = (uint8_t)slot;
    snprintf((char*)&f[2], 32, "%s", name);
    if (*name) memset(&f[34], 7, 16);
    return ask(f)[0];
  };
  ASSERT_EQ(put("Old"), RESP_OK);
  EXPECT_EQ(cli("set bot.ch1 off"), "OK");
  EXPECT_EQ(cli("set bot.ch1.channel Old"), "OK");
  EXPECT_EQ(cli("set share.to Old"), "OK");
  ASSERT_EQ(put(""), RESP_OK);
  ASSERT_EQ(put("New"), RESP_OK);
  EXPECT_EQ(get("bot.ch1.channel"), "none");
  EXPECT_EQ(get("share.to"), "none");
  ASSERT_EQ(put(""), RESP_OK);
  EXPECT_EQ(cli("set bot.ch1.channel " + was), "OK");
  EXPECT_EQ(cli("set share.to " + to), "OK");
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
  EXPECT_EQ(cli("set lock.pin 90817263"), "OK");
  EXPECT_EQ(get("lock.pin"), "");
  EXPECT_EQ(prefsFile().find("90817263"), std::string::npos);   // a hash, not the digits (four could be in one by chance)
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
  // A room server's conversation is "rm": its own group on the Chats tab.
  ASSERT_EQ(addContact(0xB2, "Club", ADV_ROOM), RESP_OK);
  EXPECT_TRUE(startsWith(cli("time " + std::to_string(later + 60)), "> "));
  EXPECT_EQ(cli("send rm b2414243 Hello club"), "OK");
  l = cli("hist list 0");
  ASSERT_TRUE(startsWith(l, "> rm|b2414243|Club|1|0|")) << l;
  EXPECT_EQ(split(cli("hist rm b2414243 0"), '|')[4], "Hello club");
  EXPECT_EQ(cli("hist read rm b2414243"), "OK");
  EXPECT_TRUE(startsWith(cli("hist list 1"), "> dm|a1414243|Alice|"));
  EXPECT_EQ(cli("hist list 3"), "> end");
  removeContact(0xB2);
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
  EXPECT_EQ(cli("set repeater.scopes hills"), "Error, of: none here");
  EXPECT_EQ(cli("set repeater.scopes none"), "OK");
  EXPECT_EQ(get("repeater.scopes"), "none");
}

// The scope list for a backup: the names, the default, a channel's own pick;
// a scope taken out sends its channel back to Default.
TEST(SettingsCli, ScopeList) {
  EXPECT_EQ(get("scopes"), "none");
  EXPECT_EQ(get("scope.default"), "*");
  EXPECT_EQ(cli("set scopes hills, city"), "OK");
  EXPECT_EQ(get("scopes"), "hills,city");
  EXPECT_EQ(cli("set scopes +lake"), "OK");
  EXPECT_EQ(get("scopes"), "hills,city,lake");
  EXPECT_EQ(get("scopes 1"), "city,lake");
  EXPECT_EQ(cli("set scope.default city"), "OK");
  EXPECT_EQ(get("scope.default"), "city");
  EXPECT_EQ(get("scope.ch.0"), "Default");
  EXPECT_EQ(cli("set scope.ch.0 lake"), "OK");
  EXPECT_EQ(get("scope.ch.0"), "lake");
  EXPECT_EQ(cli("set scope.ch.1 *"), "OK");
  EXPECT_EQ(get("scope.ch.1"), "*");
  EXPECT_EQ(cli("set scope.ch.0 nowhere"), "Error, scopes: *, hills, city, lake");
  EXPECT_EQ(cli("set repeater.scopes lake"), "OK");

  EXPECT_EQ(cli("set scopes -hills"), "OK");   // the others move down, their picks with them
  EXPECT_EQ(get("scopes"), "city,lake");
  EXPECT_EQ(get("scope.default"), "city");
  EXPECT_EQ(get("scope.ch.0"), "lake");
  EXPECT_EQ(get("repeater.scopes"), "lake");
  EXPECT_EQ(cli("set scopes city"), "OK");     // lake out: its channel to Default
  EXPECT_EQ(get("scope.ch.0"), "Default");
  EXPECT_EQ(get("repeater.scopes"), "none");
  EXPECT_EQ(cli("set scopes +a,b,c,d,e,f,g,h"), "Error, at most 8 scopes");
  EXPECT_EQ(get("scopes"), "city");            // nothing changed
  EXPECT_EQ(cli("set scopes -nowhere"), "Error, scopes: *, city");
  EXPECT_EQ(cli("set scope.ch.99 *"), "Error, scope.ch.<0-" + std::to_string(std::min(MAX_GROUP_CHANNELS, 64) - 1) + ">");

  // Long names: a wrong pick's reply names whole ones, and the repeater's own
  // list is read in parts, as any list.
  std::string all;
  for (int i = 0; i < 8; i++) all += (i ? "," : "") + std::string("a scope w/ long name ") + (char)('0' + i);
  EXPECT_EQ(cli("set scopes " + all.substr(0, 4 * 23 - 1)), "OK");
  EXPECT_EQ(cli("set scopes +" + all.substr(4 * 23)), "OK");
  for (const char* c : { "set share.scope none", "set repeater.scopes nowhere", "set scope.ch.0 nowhere" }) {
    const std::string r = cli(c);
    EXPECT_TRUE(startsWith(r, "Error, ") && !r.compare(r.size() - 5, 5, ", ...")) << r;
    EXPECT_LT(r.size(), 176u);
  }
  EXPECT_EQ(cli("set repeater.scopes " + all.substr(0, 4 * 23 - 1)), "OK");
  EXPECT_EQ(cli("set repeater.scopes +" + all.substr(4 * 23)), "OK");
  std::string got = get("repeater.scopes");
  EXPECT_EQ(got.substr(got.size() - 4), ",...");
  const int k = (int)split(got, ',').size() - 1;
  EXPECT_EQ(got.substr(0, got.size() - 4) + "," + get("repeater.scopes " + std::to_string(k)), all);
  EXPECT_TRUE(startsWith(cli("set repeater.scopes " + all.substr(0, 22) + ",..."), "Error, a list read cut short"));
  EXPECT_TRUE(startsWith(cli("opts repeater.scopes"), "> Repeater/"));
  EXPECT_EQ(cli("set repeater.scopes none"), "OK");

  EXPECT_EQ(cli("set scope.ch.1 default"), "OK");
  EXPECT_EQ(cli("set scope.default *"), "OK");
  EXPECT_EQ(cli("set scopes none"), "OK");
  EXPECT_EQ(get("scopes"), "none");
}

// The clock set back: a contact heard while it ran ahead mustn't keep that
// time (the next start takes the clock from the newest contact), and the last
// ones in the table are looked at as well.
TEST(CompanionCli, ClockSetBackTakesTheContactsWithIt) {
  const uint32_t now = the_mesh.getRTCClock()->getCurrentTime();
  ASSERT_TRUE(startsWith(cli("time " + std::to_string(now + 86400 * 30)), "> "));
  ASSERT_EQ(addContact(0xA1, "Alice"), RESP_OK);
  ContactInfo* c = the_mesh.lookupContactByPubKey(testKey(0xA1).data(), PUB_KEY_SIZE);
  ASSERT_NE(c, nullptr);
  c->lastmod = now + 86400 * 30;
  ASSERT_TRUE(startsWith(cli("time " + std::to_string(now)), "> "));
  EXPECT_EQ(c->lastmod, now);
  removeContact(0xA1);
}

// An SOS has the GPS on and the repeater at rest for as long as it runs; the
// user's switches aren't touched, so a save meanwhile (or a restart in the
// middle of it) keeps them.
TEST(CompanionCli, AnSosLeavesTheSwitchesAlone) {
  UiCore& core = ui_task.core();
  ASSERT_TRUE(core.gpsAvailable());
  EXPECT_EQ(cli("set gps off"), "OK");
  EXPECT_EQ(cli("set repeater on"), "OK");
  EXPECT_TRUE(the_mesh.repeating());
  core.startSos();
  EXPECT_TRUE(core.gpsEnabled());
  EXPECT_FALSE(the_mesh.repeating());
  EXPECT_EQ(get("gps"), "off");
  EXPECT_EQ(get("repeater"), "on");
  core.stopSos();
  EXPECT_FALSE(core.gpsEnabled());
  EXPECT_TRUE(the_mesh.repeating());

  // Switched on by the user meanwhile: on it stays, whichever ends first.
  core.startSos();
  core.holdGps(UiCore::GPS_FOR_FIX, true);
  core.stopSos();
  EXPECT_TRUE(core.gpsEnabled());   // the !gps fix still waits
  EXPECT_EQ(cli("set gps on"), "OK");
  core.holdGps(UiCore::GPS_FOR_FIX, false);
  EXPECT_TRUE(core.gpsEnabled());
  // Switched off: off, though one of them held it.
  core.holdGps(UiCore::GPS_FOR_FIX, true);
  EXPECT_EQ(cli("set gps off"), "OK");
  EXPECT_FALSE(core.gpsEnabled());
  core.holdGps(UiCore::GPS_FOR_FIX, false);
  EXPECT_FALSE(core.gpsEnabled());
  EXPECT_EQ(cli("set repeater off"), "OK");
}

// The unlock PIN is typed on the same keyboard as a message: what stood there
// half written comes back when the prompt closes.
TEST(CompanionCli, TheUnlockPromptGivesTheKeyboardBack) {
  ASSERT_EQ(cli("set lock.pin 4321"), "OK");
  KeyboardWidget& kb = ui_task.keyboard();
  kb.begin("Half a mess", 40);
  kb.prompt = "Reply";
  ui_task.toggleLock();   // locked
  ui_task.toggleLock();   // the prompt
  EXPECT_STREQ(kb.buf, "");
  EXPECT_TRUE(kb.pin_mode);
  ui_task.toggleLock();   // given up
  EXPECT_STREQ(kb.buf, "Half a mess");
  EXPECT_FALSE(kb.pin_mode);
  EXPECT_EQ(kb.max_len, 40);
  EXPECT_STREQ(kb.prompt, "Reply");
  EXPECT_EQ(cli("set lock.pin "), "OK");
  ui_task.toggleLock();   // no PIN: unlocked
  kb.begin("");
}

// ── Saved ───────────────────────────────────────────────────────────────────

// What's set is in the settings file at once, not at the next save.
// What the Locator points at: a place, a contact by its key, a live share by its name.
TEST(SettingsCli, LocatorTarget) {
  EXPECT_NE(cli("opts alert.target").find("|Target|#text:55"), std::string::npos);
  EXPECT_EQ(cli("set alert.target 50.0614301,-19.9365805 Dom nad rzeką"), "OK");
  EXPECT_EQ(get("alert.target"), "50.061430,-19.936581 Dom nad rze");
  ASSERT_EQ(addContact(0x61, "Ala"), RESP_OK);
  char hex[13];
  for (int i = 0; i < 6; i++) snprintf(hex + 2 * i, 3, "%02x", testKey(0x61)[i]);
  const std::string key = hex;
  EXPECT_EQ(cli("set alert.target contact " + key), "OK");
  EXPECT_EQ(get("alert.target"), "contact " + key + " 0.000000,0.000000 Ala");
  const std::string was = "contact " + key + " 50.100000,19.900000 Ala";
  EXPECT_EQ(cli("set alert.target " + was), "OK");
  EXPECT_EQ(get("alert.target"), was);
  EXPECT_EQ(cli("set alert.target share 1.5,2.5 Ola"), "OK");
  EXPECT_EQ(get("alert.target"), "share 1.500000,2.500000 Ola");
  for (const char* bad : { "Dom", "50", "50,", "91,0 x", "0,181 x", "nan,1 x", "50,19x", "contact", "contact 12", "contact zzzzzzzzzzzz",
                           "contact 010203040506", "share", "share 1,2" })
    EXPECT_EQ(cli(std::string("set alert.target ") + bad).rfind("Error", 0), 0u) << bad;
  EXPECT_EQ(cli("set alert.target contact " + key + "7 1,2 x").rfind("Error", 0), 0u);
  EXPECT_EQ(get("alert.target"), "share 1.500000,2.500000 Ola");
  removeContact(0x61);
  EXPECT_EQ(cli("set alert.target none"), "OK");
  EXPECT_EQ(get("alert.target"), "none");
}

// Upstream's radio commands and Solo's keys for the same: set by one, read by
// the other, each in its own words; a value the menu hasn't goes back as shown.
TEST(SettingsCli, UpstreamsRadioOptionsAreKeysToo) {
  static const char* const T[][4] = {   // upstream's command, its value, the key, what it shows
    { "path.hash.mode", "1", "radio.hash.size", "2 bytes" }, { "multi.acks", "1", "radio.double.ack", "on" },
    { "cad", "on", "radio.lbt", "on" }, { "int.thresh", "14", "radio.interference", "14 dB" },
    { "int.thresh", "25", "radio.interference", "25 dB" }, { "rxdelay", "5", "radio.rx.delay", "5" },
    { "rxdelay", "2.5", "radio.rx.delay", "2.50" }, { "af", "2", "radio.airtime", "2.0 x" }, { "af", "1.25", "radio.airtime", "1.25 x" },
  };
  for (const auto& t : T) {
    const std::string was = get(t[2]);
    EXPECT_EQ(cli(std::string("set ") + t[0] + " " + t[1]), "OK") << t[0];
    const std::string shown = get(t[2]), up = get(t[0]);
    EXPECT_EQ(shown, t[3]) << t[2];
    EXPECT_EQ(cli(std::string("set ") + t[2] + " " + was), "OK") << t[2] << " " << was;
    EXPECT_EQ(cli(std::string("set ") + t[2] + " " + shown), "OK") << t[2] << " " << shown;
    EXPECT_EQ(get(t[0]), up) << t[0];
    EXPECT_EQ(get(t[2]), shown);
    cli(std::string("set ") + t[2] + " " + was);
  }
  EXPECT_EQ(cli("set radio.auto.power on"), "OK");
  EXPECT_TRUE(the_mesh.apcActive());
  EXPECT_EQ(cli("set radio.auto.power off"), "OK");
  EXPECT_FALSE(the_mesh.apcActive());
}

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

// ── Upstream's companion commands (MeshCore 1.19) ───────────────────────────

// "gps period": the pause between acquisitions, in the prefs as "int" and
// upstream's "period"; setting one turns the GPS on, as upstream's does.
TEST(CompanionCli, GpsPeriod) {
  EXPECT_EQ(cli("gps period 5m"), "OK");
  EXPECT_EQ(cli("gps period"), "> 300");
  EXPECT_NE(prefsFile().find("period:300"), std::string::npos) << prefsFile();
  EXPECT_NE(prefsFile().find("en:1"), std::string::npos) << prefsFile();
  EXPECT_EQ(cli("gps period 2x"), "Error, invalid gps period");
  const int tx = the_mesh.getNodePrefs()->tx_power_dbm;
  const std::string af = get("radio.airtime");
  EXPECT_EQ(cli("set tx 10 "), "OK");     // the space a phone's keyboard adds
  EXPECT_EQ(cli("set af 1.5  "), "OK");
  EXPECT_EQ(cli("set tx 10 x").rfind("Error", 0), 0u);
  EXPECT_EQ(cli("set tx " + std::to_string(tx)), "OK");
  EXPECT_EQ(cli("set radio.airtime " + af), "OK");   // an off-menu value is one more choice in the lists
  EXPECT_EQ(cli("gps period 2d"), "Error, invalid gps period");   // more than a day
  EXPECT_EQ(cli("gps period"), "> 300");
  EXPECT_EQ(cli("gps period 0"), "OK");
  EXPECT_EQ(cli("gps period"), "> 0 (continuous)");
  EXPECT_EQ(cli("gps off"), "OK");
  EXPECT_NE(prefsFile().find("en:0"), std::string::npos) << prefsFile();
  EXPECT_EQ(get("gps"), "off");
}

// A period none of the menu's steps has ("gps period 2m") reads back as it is,
// as one more choice in its place, not as the nearest step ("1 min").
TEST(CompanionCli, GpsPeriodOffTheMenuShowsAsItIs) {
  EXPECT_EQ(cli("gps period 2m"), "OK");
  EXPECT_EQ(get("gps.interval"), "2 min");
  std::vector<std::string> f = split(cli("opts gps.interval"), '|');
  ASSERT_EQ(f.size(), 10u) << cli("opts gps.interval");   // page, label, value, 6 steps + 2 min
  EXPECT_EQ(f[2], "2 min");
  EXPECT_EQ(f[4], "1 min");
  EXPECT_EQ(f[5], "2 min");
  EXPECT_EQ(f[6], "5 min");
  EXPECT_EQ(cli("set gps.interval 2 min"), "OK");   // chosen again: stays
  EXPECT_EQ(cli("gps period"), "> 120");
  EXPECT_EQ(cli("gps period 90"), "OK");
  EXPECT_EQ(get("gps.interval"), "90 s");
  EXPECT_EQ(cli("set gps.interval 5 min"), "OK");   // a step: the extra choice goes
  EXPECT_EQ(cli("gps period"), "> 300");
  EXPECT_EQ(split(cli("opts gps.interval"), '|').size(), 9u);
  // What one device shows, another takes (a backup's way back).
  EXPECT_EQ(cli("set gps.interval 2 min"), "OK");
  EXPECT_EQ(cli("gps period"), "> 120");
  EXPECT_EQ(cli("set gps.interval 2 h"), "OK");
  EXPECT_EQ(cli("gps period"), "> 7200");
  EXPECT_EQ(cli("set gps.interval 90 s"), "OK");
  EXPECT_EQ(cli("gps period"), "> 90");
  const std::string err = "Error, one of: Always on, 1 min, 90 s, 5 min, 15 min, 30 min, 1 h";
  for (const char* bad : { "2 days", "25 h", "-1 min", "120 s", "min", "2" }) EXPECT_EQ(cli(std::string("set gps.interval ") + bad), err) << bad;
  EXPECT_EQ(cli("gps period 0"), "OK");
  EXPECT_EQ(cli("gps off"), "OK");
}

// And it is still that after a restart.
TEST(CompanionCli, GpsPeriodOffTheMenuOutlastsARestart) {
  EXPECT_EQ(cli("gps period 2m"), "OK");
  std::unique_ptr<NodePrefs> p(new NodePrefs());
  double lat = 0, lon = 0;
  the_mesh.getDataStore()->loadPrefs(*p, lat, lon);
  EXPECT_EQ(p->gps_interval, 120u);
  EXPECT_EQ(cli("gps period 0"), "OK");
  EXPECT_EQ(cli("gps off"), "OK");
}

// "gps on" / "gps off" are the device's own GPS switch (Settings), not the
// test build's fake fix ("fakegps").
TEST(CompanionCli, GpsOnOffIsTheSwitch) {
  EXPECT_EQ(cli("gps on"), "OK");
  EXPECT_EQ(get("gps"), "on");
  EXPECT_EQ(cli("gps off"), "OK");
  EXPECT_EQ(get("gps"), "off");
}

// What the app sends is held to the same limits as at the next start; a
// contact's frame cut short, or with a route longer than one can be, is refused.
TEST(Companion, FramesOutOfRange) {
  Frame f{ 21 };   // CMD_SET_TUNING_PARAMS: rx delay, airtime factor, in thousandths
  for (uint32_t v : { 50000u, 4000000000u }) for (int k = 0; k < 4; k++) f.push_back((uint8_t)(v >> (8 * k)));
  EXPECT_EQ(ask(f)[0], RESP_OK);
  EXPECT_FLOAT_EQ(the_mesh.getNodePrefs()->rx_delay_base, 20.0f);
  EXPECT_FLOAT_EQ(the_mesh.getNodePrefs()->airtime_factor, 9.0f);
  the_mesh.getNodePrefs()->rx_delay_base = 0;
  the_mesh.getNodePrefs()->airtime_factor = 1;

  Frame c{ CMD_ADD_UPDATE_CONTACT };
  const Frame key = testKey(0xC7);
  c.insert(c.end(), key.begin(), key.end());
  c.insert(c.end(), { ADV_CHAT, 0, 0xFF });
  EXPECT_EQ(ask(c)[0], RESP_ERR);
  c.insert(c.end(), 64 + 32 + 4, 0);
  c[1 + 32 + 2] = 0x7F;   // 63 hops of 2 bytes
  EXPECT_EQ(ask(c)[0], RESP_ERR);
  EXPECT_FALSE(startsWith(cli("hist dm c7414243 0"), "> 0|x"));
  c[1 + 32 + 2] = 0xFF;
  EXPECT_EQ(ask(c)[0], RESP_OK);
  removeContact(0xC7);
}

TEST(CompanionCli, BleName) {
  EXPECT_EQ(cli("set ble.name Szlak"), "> BLE name is now Szlak (reboot to apply)");
  EXPECT_EQ(cli("get ble.name"), "> Szlak");
  EXPECT_NE(prefsFile().find("ble_name:\"Szlak\""), std::string::npos) << prefsFile();
  EXPECT_EQ(cli("set ble.name a:b"), "Error, bad chars");
  EXPECT_TRUE(startsWith(cli("set ble.name"), "> BLE name reset to "));
  EXPECT_EQ(cli("get ble.name").find("Szlak"), std::string::npos);
}

// The sim's board has no battery ADC to scale.
TEST(CompanionCli, AdcMultiplierUnsupported) {
  EXPECT_EQ(cli("get adc.multiplier"), "Error: unsupported");
  EXPECT_EQ(cli("set adc.multiplier 1.5"), "Error: unsupported");
  EXPECT_EQ(cli("set adc.multiplier 11"), "Error, must be from 0 to 10");
}

// Hours as upstream takes and gives them (5.5, 5.75) or a clock's 5:30;
// quarter hours only. Saved as hours.
TEST(CompanionCli, TimeZoneQuarterHours) {
  EXPECT_EQ(cli("set tz.offset 5.5"), "OK");
  EXPECT_EQ(cli("get tz.offset"), "> 5.5");
  EXPECT_NE(prefsFile().find("tz_offset:5.5000"), std::string::npos) << prefsFile();
  EXPECT_EQ(cli("set tz.offset -3:30"), "OK");
  EXPECT_EQ(cli("get tz.offset"), "> -3.5");
  EXPECT_EQ(cli("set tz.offset 5.75"), "OK");
  const std::string err = "Error, must be from -12 to +14 in quarter hours (5.5 or 5:30)";
  EXPECT_EQ(cli("set tz.offset 5.3"), err);
  EXPECT_EQ(cli("set tz.offset 15"), err);
  EXPECT_EQ(cli("set tz.offset abc"), err);
  EXPECT_EQ(cli("get tz.offset"), "> 5.75");
  EXPECT_EQ(cli("set tz.offset 2"), "OK");
  EXPECT_EQ(cli("get tz.offset"), "> 2");
  EXPECT_EQ(cli("set tz.offset 0"), "OK");
}

// Upstream's "buzzer": the sound switch ("sound"), its replies lower case.
TEST(CompanionCli, BuzzerIsTheSoundSwitch) {
  EXPECT_EQ(cli("set buzzer off"), "OK");
  EXPECT_EQ(cli("get buzzer"), "> off");
  EXPECT_EQ(get("sound"), "Off");
  EXPECT_NE(prefsFile().find("buzz_q:1"), std::string::npos) << prefsFile();
  EXPECT_EQ(cli("set sound Auto"), "OK");
  EXPECT_EQ(cli("get buzzer"), "> auto");
  EXPECT_EQ(cli("set buzzer loud"), "Error: state must be on or off");
  EXPECT_EQ(cli("set buzzer on"), "OK");
  EXPECT_EQ(cli("get buzzer"), "> on");
  EXPECT_EQ(get("sound"), "On");
  EXPECT_NE(prefsFile().find("buzz_q:0"), std::string::npos) << prefsFile();
}

// "clock" in local time, the month and the day as a person says them.
TEST(CompanionCli, ClockInWords) {
  const std::string tz = get("tz.offset");
  const uint32_t now = deviceTime();
  ASSERT_EQ(cli("set tz.offset 2"), "OK");
  EXPECT_TRUE(startsWith(cli("time 2027-01-31 23:30"), "> 2027-01-31 23:30:0")) << cli("clock");
  pass(31 * 60000, 1000);
  EXPECT_TRUE(startsWith(cli("clock"), "> 2027-02-01 00:01")) << cli("clock");
  ASSERT_EQ(cli("set tz.offset 0"), "OK");
  EXPECT_TRUE(startsWith(cli("clock"), "> 2027-01-31 22:01")) << cli("clock");
  cli("set tz.offset " + tz);
  cli("time " + std::to_string(now + 31 * 60));
}

// Quiet hours: silent in them, a switch by hand in them stands until they end.
TEST(Sound, QuietHours) {
  std::unique_ptr<NodePrefs> p(new NodePrefs());
  genericBuzzer b;
  p->quiet_hours = 1;
  p->quiet_from = 22;
  p->quiet_to = 7;
  p->tz_offset_min = 0;
  const uint32_t day = 1800000000u / 86400 * 86400;
  auto at = [&](int h) { soundctl::tick(p.get(), b, false, day + h * 3600); return b.isQuiet(); };
  EXPECT_FALSE(at(21));
  EXPECT_TRUE(at(22));
  EXPECT_TRUE(at(24 + 6));
  EXPECT_FALSE(at(24 + 7));
  EXPECT_FALSE(at(24 + 12));
  EXPECT_TRUE(at(24 + 23));
  soundctl::setMode(p.get(), b, soundctl::MODE_ON, false);   // by hand, at night
  EXPECT_FALSE(b.isQuiet());
  EXPECT_FALSE(at(48 + 5)) << "stands";
  EXPECT_FALSE(at(48 + 8));
  EXPECT_TRUE(at(48 + 22)) << "the next night is quiet again";
  p->quiet_hours = 0;
  EXPECT_FALSE(at(48 + 23));
  soundctl::setMode(p.get(), b, soundctl::MODE_AUTO, false);
  EXPECT_FALSE(b.isQuiet());
  EXPECT_TRUE(soundctl::tick(p.get(), b, true, day)) << "an app connected: it tells";
  EXPECT_TRUE(b.isQuiet());
  EXPECT_FALSE(soundctl::tick(p.get(), b, true, day)) << "nothing changed";
}

// The quick switch (the quick panel's tile, the button's hold) out of Auto and
// back to it, an app connected or not, by day and in quiet hours.
TEST(Sound, AQuickMuteGoesBackToAuto) {
  std::unique_ptr<NodePrefs> p(new NodePrefs());
  genericBuzzer b;
  const uint32_t day = 1800000000u / 86400 * 86400;
  soundctl::applyMode(p.get(), b, false, day);
  for (const bool app : { false, true }) {
    soundctl::setMode(p.get(), b, soundctl::MODE_AUTO, app);
    EXPECT_EQ(b.isQuiet(), app);
    soundctl::toggle(p.get(), b, app);
    EXPECT_EQ(soundctl::mode(p.get()), app ? soundctl::MODE_ON : soundctl::MODE_OFF);
    EXPECT_EQ(b.isQuiet(), !app);
    soundctl::toggle(p.get(), b, app);
    EXPECT_EQ(soundctl::mode(p.get()), soundctl::MODE_AUTO);
    EXPECT_EQ(b.isQuiet(), app);
  }
  soundctl::setMode(p.get(), b, soundctl::MODE_ON, false);   // without Auto: on and off, as before
  soundctl::toggle(p.get(), b, false);
  EXPECT_EQ(soundctl::mode(p.get()), soundctl::MODE_OFF);
  soundctl::toggle(p.get(), b, false);
  EXPECT_EQ(soundctl::mode(p.get()), soundctl::MODE_ON);
  soundctl::setMode(p.get(), b, soundctl::MODE_AUTO, false);   // chosen by hand meanwhile: Auto is forgotten
  soundctl::toggle(p.get(), b, false);
  soundctl::setMode(p.get(), b, soundctl::MODE_ON, false);
  soundctl::toggle(p.get(), b, false);
  soundctl::toggle(p.get(), b, false);
  EXPECT_EQ(soundctl::mode(p.get()), soundctl::MODE_ON);

  p->quiet_hours = 1; p->quiet_from = 22; p->quiet_to = 7;
  soundctl::setMode(p.get(), b, soundctl::MODE_AUTO, false);
  soundctl::tick(p.get(), b, false, day + 23 * 3600);
  ASSERT_TRUE(b.isQuiet());
  soundctl::toggle(p.get(), b, false);
  EXPECT_FALSE(b.isQuiet());
  soundctl::toggle(p.get(), b, false);
  EXPECT_TRUE(b.isQuiet()) << "quiet hours again";
}

// Remote LoRa CLI from a peer with Remote CLI permission must not disclose
// secrets (even while USB is connected) or change BLE/WiFi/lock settings.
TEST(CompanionCli, RemoteLoraCliBlocksSecretsAndSensitiveSettings) {
  struct SeededRng : mesh::RNG {
    uint32_t s = 919u;
    void random(uint8_t* d, size_t n) override {
      for (size_t i = 0; i < n; i++) { s = s * 1103515245u + 12345u; d[i] = (uint8_t)(s >> 16); }
    }
  } rng;
  mesh::LocalIdentity peer(&rng);
  const Frame dev_pub = devicePub();
  ASSERT_EQ(dev_pub.size(), (size_t)PUB_KEY_SIZE);
  uint8_t secret[PUB_KEY_SIZE];
  peer.calcSharedSecret(secret, dev_pub.data());

  // Add peer as a contact with flags = 0x10 (isRemoteCLIAllowed) and add a room contact.
  Frame add_peer{ CMD_ADD_UPDATE_CONTACT };
  add_peer.insert(add_peer.end(), peer.pub_key, peer.pub_key + PUB_KEY_SIZE);
  add_peer.push_back(ADV_CHAT);
  add_peer.push_back(0x10);   // isRemoteCLIAllowed()
  add_peer.push_back(0xFF);
  add_peer.insert(add_peer.end(), 64, 0);
  char nm[32] = "RemotePeer";
  add_peer.insert(add_peer.end(), nm, nm + 32);
  add_peer.insert(add_peer.end(), 4, 0);
  ASSERT_EQ(ask(add_peer), Frame{ RESP_OK });

  FakeNode room(42, "SecretRoom");
  ASSERT_EQ(room.add(ADV_ROOM), RESP_OK);
  const std::string room_hex = room.hex(4);

  // Local USB setup: BLE PIN, room password, screen lock + PIN.
  ASSERT_EQ(cli("set pin 654321"), "> pin is now 654321");
  ASSERT_EQ(cli("get pin"), "> 654321");
  ASSERT_EQ(cli("set room.pw " + room_hex + ",topsecret"), "OK");
  ASSERT_EQ(cli("get room.pw.1"), "> " + room_hex + ",topsecret");
  ASSERT_EQ(cli("set lock.pin 4321"), "OK");
  ASSERT_EQ(cli("set lock on"), "OK");
  const std::string lclk_was = get("lock.clock");

  uint32_t ts = deviceTime() + 10;
  auto remoteCli = [&](const std::string& cmd) -> std::string {
    sent();   // drain any prior TX
    std::vector<uint8_t> plain(5);
    ts += 2;
    memcpy(plain.data(), &ts, 4);
    plain[4] = TXT_TYPE_CLI_COMMAND << 2;
    plain.insert(plain.end(), cmd.begin(), cmd.end());

    mesh::Packet pkt;
    pkt.header = (PAYLOAD_TYPE_TXT_MSG << PH_TYPE_SHIFT) | ROUTE_TYPE_DIRECT;
    pkt.path_len = 0;
    pkt.payload[0] = dev_pub[0];
    pkt.payload[1] = peer.pub_key[0];
    pkt.payload_len = 2 + mesh::Utils::encryptThenMAC(secret, &pkt.payload[2], plain.data(), (int)plain.size());
    uint8_t raw[MAX_TRANS_UNIT + 8];
    const int n = pkt.writeTo(raw);
    hear(Frame(raw, raw + n));

    for (int i = 0; i < 40; i++) {
      pass(50, 50);
      for (const Frame& tx : sent()) {
        mesh::Packet rp;
        if (!rp.readFrom(tx.data(), (uint8_t)tx.size())) continue;
        if (rp.getPayloadType() != PAYLOAD_TYPE_TXT_MSG) continue;
        if (rp.payload_len < 2 + CIPHER_MAC_SIZE || rp.payload[0] != peer.pub_key[0] || rp.payload[1] != dev_pub[0]) continue;
        uint8_t dec[MAX_PACKET_PAYLOAD + 1] = {};
        const int dn = mesh::Utils::MACThenDecrypt(secret, dec, &rp.payload[2], rp.payload_len - 2);
        if (dn >= 5 && (dec[4] >> 2) == TXT_TYPE_CLI_DATA) {
          return std::string((const char*)&dec[5], strnlen((const char*)&dec[5], dn - 5));
        }
      }
    }
    return "";
  };

  // Sanity: non-sensitive remote CLI works over the encrypted LoRa channel.
  EXPECT_TRUE(startsWith(remoteCli("get name"), "> "));

  // Sensitive secrets and settings must be rejected remotely, even with USB connected.
  EXPECT_EQ(remoteCli("get pin"), "Error, only over USB or Bluetooth");
  EXPECT_EQ(remoteCli("ab|get pin"), "ab|Error, only over USB or Bluetooth");
  EXPECT_EQ(remoteCli("set pin 111111"), "Error, only over USB or Bluetooth");
  EXPECT_EQ(cli("get pin"), "> 654321");

  EXPECT_EQ(remoteCli("get room.pw.1"), "Error, only over USB or Bluetooth");
  EXPECT_EQ(remoteCli("ab|get room.pw.1"), "ab|Error, only over USB or Bluetooth");   // nor with a prefix
  EXPECT_EQ(remoteCli("  get pin"), "Error, only over USB or Bluetooth");
  const std::string ble_was = cli("get ble.name");
  EXPECT_EQ(remoteCli("set ble.name EvilNode"), "Error, only over USB or Bluetooth");
  EXPECT_EQ(remoteCli("set ble.name"), "Error, only over USB or Bluetooth");
  EXPECT_EQ(cli("get ble.name"), ble_was);

  EXPECT_EQ(remoteCli("set room.pw " + room_hex + ",pwned"), "Error, only over USB or Bluetooth");
  EXPECT_EQ(cli("get room.pw.1"), "> " + room_hex + ",topsecret");

  // Physical USB serial rescue CLI must remain trusted even when no binary USB
  // interface target is active (e.g., WiFi/BLE-only builds using Serial rescue CLI).
  {
    const int prev_target = interface_manager.replyTarget();
    interface_manager.setReplyTarget(-1);
    ASSERT_FALSE(the_mesh.commandOverUsb());
    ASSERT_FALSE(the_mesh.commandTrusted());
    char rescue_reply[160] = {};
    ASSERT_TRUE(the_mesh.handleRescueCommand("get room.pw.1", rescue_reply));
    EXPECT_EQ(std::string(rescue_reply), "> " + room_hex + ",topsecret");
    EXPECT_FALSE(the_mesh.commandTrusted());
    EXPECT_FALSE(the_mesh.commandOverUsb());
    interface_manager.setReplyTarget(prev_target);
  }

  const std::string off_was = get("display.off");
  ASSERT_EQ(cli("set display.off 1 min"), "OK");
  EXPECT_EQ(remoteCli("set lock.pin 9999"), "Error, only over USB or Bluetooth");
  EXPECT_EQ(remoteCli("set lock.pin "), "Error, only over USB or Bluetooth");
  EXPECT_EQ(remoteCli("set lock.pin"), "Error, only over USB or Bluetooth");
  // Verify the screen PIN stayed 4321 (wrong PIN rejected, 4321 accepted).
  const Frame bad_pin_r = ask({ 23, '9', '9', '9', '9' });
  ASSERT_FALSE(bad_pin_r.empty());
  EXPECT_NE(bad_pin_r[0], 14);
  const Frame ok_pin_r = ask({ 23, '4', '3', '2', '1' });
  ASSERT_FALSE(ok_pin_r.empty());
  EXPECT_EQ(ok_pin_r[0], 14);
  EXPECT_EQ(remoteCli("set lock off"), "Error, only over USB or Bluetooth");
  EXPECT_EQ(get("lock"), "on");
  EXPECT_EQ(remoteCli("set display.off Never"), "Error, only over USB or Bluetooth");
  EXPECT_EQ(get("display.off"), "1 min");
  const std::string lclk_other = (lclk_was == "Big") ? "Compact" : "Big";
  EXPECT_EQ(remoteCli("set lock.clock " + lclk_other), "Error, only over USB or Bluetooth");
  EXPECT_EQ(get("lock.clock"), lclk_was);

  // Synthetic UI input and test hooks must never execute over remote LoRa CLI.
  EXPECT_EQ(remoteCli("input"), "Error, only over USB or Bluetooth");
  EXPECT_EQ(remoteCli("key enter"), "Error, only over USB or Bluetooth");
  EXPECT_EQ(remoteCli("btn click"), "Error, only over USB or Bluetooth");
  ASSERT_TRUE(startsWith(cli("ui"), "> "));
  EXPECT_EQ(remoteCli("ui"), "Unknown command");
  ASSERT_TRUE(startsWith(cli("slow"), "> "));
  EXPECT_EQ(remoteCli("slow"), "Unknown command");

  // Clean up test state.
  EXPECT_EQ(cli("set display.off " + off_was), "OK");
  EXPECT_EQ(cli("set lock.pin "), "OK");
  EXPECT_EQ(cli("set lock off"), "OK");
  EXPECT_EQ(cli("set pin 0"), "> pin is now random each start");
  room.remove();
  Frame rem_peer{ CMD_REMOVE_CONTACT };
  rem_peer.insert(rem_peer.end(), peer.pub_key, peer.pub_key + PUB_KEY_SIZE);
  ask(rem_peer);
}

FIRMWARE_TEST_MAIN()
