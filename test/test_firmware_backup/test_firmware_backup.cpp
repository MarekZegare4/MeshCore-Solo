#include "../firmware/Harness.h"

#include "MyMesh.h"
#include "SavedTrails.h"
#include "ui-core/BackupFile.h"

// A backup of the whole device made on the device (MyMeshBackup.h, the L2's
// Settings > Backup) in the configurator's file (ui-core/BackupFile.h): the
// encryption against RFC 7914's vectors and a file tools/solo/config.py sealed,
// the JSON reader, and the whole firmware saved, changed and put back.

using namespace fw;

extern MyMesh the_mesh;

namespace {

std::string hexOf(const uint8_t* p, size_t n) {
  static const char H[] = "0123456789abcdef";
  std::string s;
  for (size_t i = 0; i < n; i++) { s += H[p[i] >> 4]; s += H[p[i] & 15]; }
  return s;
}

std::string pbkdf2(const std::string& pw, const std::string& salt, uint32_t iters) {
  uint8_t key[32];
  bkcrypt::deriveKey(pw.c_str(), pw.size(), (const uint8_t*)salt.data(), salt.size(), iters, key);
  return hexOf(key, sizeof(key));
}

void testRandom(uint8_t* out, size_t n) {
  static uint32_t s = 12345;
  for (size_t i = 0; i < n; i++) { s = s * 1103515245u + 12345u; out[i] = (uint8_t)(s >> 16); }
}

// The device's backup, plain or sealed with a password, as the file's text.
std::string save(const char* password = nullptr, bkfile::Report* out = nullptr) {
  bkfile::Buf inner;
  jsonw::Writer w(bkfile::Buf::put, &inner);
  bkfile::Report rep;
  EXPECT_TRUE(the_mesh.backupWrite(w, password != nullptr, rep));
  if (out) *out = rep;
  std::string file;
  bkfile::Outer o;
  o.saved = "2026-12-21T10:00:00.000Z";
  o.board = "Sim";
  o.firmware = "test";
  o.name = "Sim";
  EXPECT_TRUE(bkfile::seal(inner, password, o, [](void* c, const char* s, size_t n) { ((std::string*)c)->append(s, n); },
                           &file, testRandom));
  return file;
}

bkfile::Report restore(std::string file, uint32_t parts = bkfile::DEFAULT_PARTS, const char* password = nullptr) {
  char* inner = nullptr;
  size_t len = 0;
  bkfile::Report rep;
  EXPECT_EQ(bkfile::open(&file[0], file.size(), password, inner, len), bkfile::OK);
  if (!inner) return rep;
  the_mesh.backupRestore(jsonr::parse(inner, len), parts, rep);
  for (int i = 0; i < rep.n_notes; i++) printf("  note: %s\n", rep.notes[i]);
  return rep;
}

// How many waypoints ("wpts": "> count/capacity").
int waypoints() {
  const std::string r = cli("wpts");
  return r.size() > 2 ? atoi(r.c_str() + 2) : -1;
}

// A setting that is a switch, and its value ("on" / "off").
std::string aSwitch(std::string& value) {
  for (const std::string& k : split(text(ask(cliFrame("keys"))), ' ')) {
    const std::string o = cli("opts " + k);
    const auto f = split(o, '|');
    if (f.size() >= 3 && (f[2] == "on" || f[2] == "off")) { value = f[2]; return k; }
  }
  return "";
}

}  // namespace

// ── Encryption ──

TEST(BackupCrypt, Pbkdf2IsRfc7914s) {
  EXPECT_EQ(pbkdf2("passwd", "salt", 1), "55ac046e56e3089fec1691c22544b605f94185216dde0465e68b9d57c20dacbc");
  EXPECT_EQ(pbkdf2("Password", "NaCl", 80000), "4ddcd8f60b98be21830cee5ef22701f9641a4418d04c0414aeff08876b34ab56");
  // A password longer than SHA-256's block is hashed first (Python's hashlib).
  EXPECT_EQ(pbkdf2(std::string(100, 'x'), "long-password-salt", 3), "d64e5fa20ad708f81c384bf015451aab9a4af6a678dd40c30a26b7f4b7b47576");
}

TEST(BackupCrypt, Base64BothWays) {
  const char* plain[] = { "", "f", "fo", "foo", "foob", "fooba", "foobar" };
  const char* coded[] = { "", "Zg==", "Zm8=", "Zm9v", "Zm9vYg==", "Zm9vYmE=", "Zm9vYmFy" };
  for (int i = 0; i < 7; i++) {
    char b[16];
    bkcrypt::b64encode((const uint8_t*)plain[i], strlen(plain[i]), b);
    EXPECT_STREQ(b, coded[i]);
    uint8_t back[16];
    const long n = bkcrypt::b64decode(coded[i], strlen(coded[i]), back, sizeof(back));
    EXPECT_EQ(std::string((char*)back, n), plain[i]);
  }
  uint8_t small[2];
  EXPECT_EQ(bkcrypt::b64decode("Zm9v", 4, small, sizeof(small)), -1);   // past the room
  EXPECT_EQ(bkcrypt::b64decode("Zm9*", 4, small, sizeof(small)), -1);   // not base64
}

// A file tools/solo/config.py sealed (seal(), 1000 rounds so the test is quick):
// opened here, the inner JSON as it went in.
TEST(BackupFile, OpensAFileTheConfiguratorSealed) {
  std::string f = R"({"format": "meshcore-solo-config", "version": 2, "saved": "2026-12-21T10:00:00.000Z", "device": {"board": "Test", "firmware": "t"}, "name": "Zażółć", "encrypted": {"kdf": {"name": "PBKDF2", "hash": "SHA-256", "iterations": 1000, "salt": "kQ51MPH8sEex0aeWK5wFHQ=="}, "cipher": {"name": "AES-GCM", "iv": "TG0rEgRq6yti8LEJ"}, "data": "HjI79ffGmDDJq/4gjQFO18+N2TJOjk0mf/52xlK1BOI42fS0mxJLPVMQbtZbMalohiL8ZQeoPJ4N64uzFl7iN+lD+Xan1e7bY0joGJrnf2aCDPK+EY76yxdgJEo5g5V5txEczWhVum1WU2I+YS0o+fJ9F49/p0xNxEzdh2tRqdWC6AAb7i6Fj287Wrf1FO45IH6s3kUhOJxAZizDh56H68XZ0uiEQueWmLr4Uxgay01Nb0om9TqlPd8DiyGmXVLDar0992c="}})";
  bkfile::Header h;
  EXPECT_EQ(bkfile::peek(f.data(), f.size(), h), bkfile::NEED_PASSWORD);
  EXPECT_TRUE(h.encrypted);
  EXPECT_STREQ(h.name, "Zażółć");
  EXPECT_STREQ(h.board, "Test");

  std::string wrong = f;
  char* inner = nullptr;
  size_t len = 0;
  EXPECT_EQ(bkfile::open(&wrong[0], wrong.size(), "haslo-1", inner, len), bkfile::WRONG_PASSWORD);
  EXPECT_EQ(bkfile::open(&f[0], f.size(), nullptr, inner, len), bkfile::NEED_PASSWORD);
  ASSERT_EQ(bkfile::open(&f[0], f.size(), "hasło-1", inner, len), bkfile::OK);
  EXPECT_EQ(std::string(inner, len), R"({"format": "meshcore-solo-config", "version": 2, "identity": {"name": "Zażółć \"Ł\""}, "channels": [{"idx": 0, "name": "Public", "secret": "8b3387e9c5cdea6ac9e5edbaa115cd72"}]})");
  jsonr::Value d = jsonr::parse(inner, len);
  char name[32];
  d["identity"]["name"].str(name, sizeof(name));
  EXPECT_STREQ(name, "Zażółć \"Ł\"");
  EXPECT_EQ(bkfile::partsOf(d), bkfile::partBit(bkfile::P_IDENTITY) | bkfile::partBit(bkfile::P_CHANNELS));
}

TEST(BackupFile, NotABackup) {
  bkfile::Header h;
  const std::string a = R"({"format": "something-else"})", b = "[1,2", c = "";
  EXPECT_EQ(bkfile::peek(a.data(), a.size(), h), bkfile::NOT_BACKUP);
  EXPECT_EQ(bkfile::peek(b.data(), b.size(), h), bkfile::NOT_BACKUP);
  EXPECT_EQ(bkfile::peek(c.data(), c.size(), h), bkfile::NOT_BACKUP);
  std::string damaged = R"({"format":"meshcore-solo-config","encrypted":{"kdf":{"name":"PBKDF2","hash":"SHA-256","iterations":10,"salt":"AAAA"},"cipher":{"name":"AES-GCM","iv":"AAAAAAAAAAAAAAAA"},"data":"AAAA"}})";
  char* inner;
  size_t len;
  EXPECT_EQ(bkfile::open(&damaged[0], damaged.size(), "x", inner, len), bkfile::DAMAGED);   // shorter than a tag
}

// ── JSON ──

TEST(JsonText, ReadsWhatToolsWrite) {
  const std::string t = R"( { "a" : [1, -2.5e1, true, false, null, "x\u00e9\ud83d\ude00\n\"\\/"], "b": {"c": {}, "d": []}, "e": "" } )";
  jsonr::Value v = jsonr::parse(t.data(), t.size());
  ASSERT_TRUE(v.isObject());
  EXPECT_EQ(v.size(), 3);
  EXPECT_EQ(v["a"].size(), 6);
  EXPECT_EQ(v["a"].at(0).i32(), 1);
  EXPECT_DOUBLE_EQ(v["a"].at(1).num(), -25.0);
  EXPECT_TRUE(v["a"].at(2).boolean());
  EXPECT_EQ(v["a"].at(4).kind(), jsonr::NUL);
  char s[32];
  EXPECT_EQ(v["a"].at(5).str(s, sizeof(s)), 11);
  EXPECT_STREQ(s, "x\xc3\xa9\xf0\x9f\x98\x80\n\"\\/");
  EXPECT_TRUE(v["b"]["c"].isObject());
  EXPECT_EQ(v["b"]["d"].size(), 0);
  EXPECT_FALSE(v["missing"].ok());
  EXPECT_FALSE(v["a"]["x"].ok());
  EXPECT_FALSE(v["a"].at(9).ok());
  EXPECT_EQ(v["e"].str(s, sizeof(s)), 0);
  EXPECT_EQ(v["a"].at(5).str(s, 4), 11);   // cut, NUL-terminated
  EXPECT_EQ(strlen(s), 3u);
  const char* bad[] = { "{", "[1,", "{\"a\" 1}", "\"abc", "{\"a\":}", "tru" };
  for (const char* b : bad) EXPECT_FALSE(jsonr::parse(b, strlen(b)).ok()) << b;
}

TEST(JsonText, WritesWhatItReads) {
  std::string out;
  jsonw::Writer w([](void* c, const char* s, size_t n) { ((std::string*)c)->append(s, n); }, &out);
  w.obj();
  w.key("s"); w.str("a\"b\\c\n\x01");
  w.key("n"); w.num(-12);
  w.key("l"); w.arr(); w.boolean(true); w.raw("1.5"); w.obj(); w.end(); w.end();
  w.key("h"); w.hex((const uint8_t*)"\x01\xab", 2);
  w.end();
  EXPECT_EQ(out, R"({"s":"a\"b\\c\n\u0001","n":-12,"l":[true,1.5,{}],"h":"01ab"})");
  jsonr::Value v = jsonr::parse(out.data(), out.size());
  char s[16];
  v["s"].str(s, sizeof(s));
  EXPECT_STREQ(s, "a\"b\\c\n\x01");
}

TEST(JsonText, FindsAStringInAnAnswer) {
  const char* a = "{\"id\":\"ab12\",\"n\":3,\"url\":\"https://x/y\",\"cut\":\"no end";
  char s[16];
  EXPECT_TRUE(jsonr::findStr(a, "id", s, sizeof(s)));
  EXPECT_STREQ("ab12", s);
  EXPECT_TRUE(jsonr::findStr(a, "url", s, sizeof(s)));
  EXPECT_STREQ("https://x/y", s);
  EXPECT_FALSE(jsonr::findStr(a, "n", s, sizeof(s)));       // not a string
  EXPECT_FALSE(jsonr::findStr(a, "cut", s, sizeof(s)));     // the answer cut short
  char small[4];
  EXPECT_FALSE(jsonr::findStr(a, "url", small, sizeof(small)));   // longer than there's room for
}

// ── The whole device ──

TEST(Backup, SavedChangedAndPutBack) {
  ASSERT_EQ(addContact(0x51, "Alice"), RESP_OK);
  ASSERT_EQ(addContact(0x52, "Relay", ADV_REPEATER), RESP_OK);
  ASSERT_EQ(cli("set msg.3 hello backup"), "OK");
  std::string was;
  const std::string sw = aSwitch(was);
  ASSERT_FALSE(sw.empty());
  const int wpts0 = waypoints();
  ASSERT_GE(wpts0, 0);
  ASSERT_EQ(cli("set wpt." + std::to_string(wpts0 + 1) + " 50.061000,19.937000 Rynek"), "OK");

  bkfile::Report saved;
  std::string file = save(nullptr, &saved);
  EXPECT_GE(saved.contacts, 2);
  EXPECT_GT(saved.settings, 20);
  EXPECT_FALSE(saved.key);   // no password: no key
  bkfile::Header h;
  ASSERT_EQ(bkfile::peek(file.data(), file.size(), h), bkfile::OK);
  EXPECT_FALSE(h.encrypted);
  for (bkfile::Part p : { bkfile::P_IDENTITY, bkfile::P_RADIO, bkfile::P_CHANNELS, bkfile::P_CONTACTS,
                          bkfile::P_SETTINGS, bkfile::P_MESSAGES, bkfile::P_MELODIES, bkfile::P_WAYPOINTS })
    EXPECT_TRUE(h.parts & bkfile::partBit(p)) << bkfile::PART_KEY[p];
  EXPECT_FALSE(h.parts & bkfile::partBit(bkfile::P_KEY));
  EXPECT_NE(file.find("\"identity key (no password)\""), std::string::npos);

  // Changed after the save.
  removeContact(0x51);
  ASSERT_FALSE(contact(0x51).found);
  ASSERT_EQ(cli("set msg.3 something else"), "OK");
  ASSERT_EQ(cli("set " + sw + (was == "on" ? " off" : " on")), "OK");
  ASSERT_EQ(cli("set wpt." + std::to_string(wpts0 + 1)), "OK");   // deleted

  bkfile::Report r = restore(file);
  EXPECT_GT(r.ok, 20);
  EXPECT_EQ(r.bad, 0);
  EXPECT_TRUE(contact(0x51).found);
  EXPECT_EQ(contact(0x52).type, ADV_REPEATER);
  EXPECT_EQ(get("msg.3"), "hello backup");
  EXPECT_EQ(get(sw), was);
  EXPECT_EQ(waypoints(), wpts0 + 1);
  EXPECT_EQ(get("wpt." + std::to_string(wpts0 + 1)), "50.061000,19.937000 Rynek");

  // Again: nothing doubled (a restore cut short is run again).
  restore(file);
  EXPECT_EQ(waypoints(), wpts0 + 1);

  removeContact(0x51);
  removeContact(0x52);
  cli("set wpt." + std::to_string(wpts0 + 1));
}

// A name with a comma in a list, and the repeater's own radio and scopes.
TEST(Backup, NamesWithCommasAndTheRepeatersOwn) {
  ASSERT_EQ(addContact(0x53, "Doe, Jane"), RESP_OK);
  ASSERT_EQ(cli("set contacts.favourite Doe\\, Jane"), "OK");
  ASSERT_EQ(cli("set scopes hills,city"), "OK");
  ASSERT_EQ(cli("set repeater.scopes city"), "OK");
  ASSERT_EQ(cli("set repeater.radio 868.1,125,9,6"), "OK");
  const std::string radio = get("repeater.radio");
  const std::string file = save();

  ASSERT_EQ(cli("set contacts.favourite none"), "OK");
  ASSERT_EQ(cli("set repeater.radio 869.525,250,11,5"), "OK");
  ASSERT_EQ(cli("set scopes none"), "OK");
  EXPECT_EQ(restore(file).bad, 0);
  EXPECT_EQ(get("contacts.favourite"), "Doe\\, Jane");
  EXPECT_EQ(get("scopes"), "hills,city");
  EXPECT_EQ(get("repeater.scopes"), "city");
  EXPECT_EQ(get("repeater.radio"), radio);

  ASSERT_EQ(cli("set scopes none"), "OK");
  removeContact(0x53);
}

// What only the console sets, or a screen of its own (2.5.2's file had none of it).
TEST(Backup, TheNodesOwnAndTheRadiosRest) {
  ASSERT_EQ(addContact(0x54, "Room, one", ADV_ROOM), RESP_OK);
  ASSERT_EQ(cli("set ble.name Moje L1").rfind("> ", 0), 0u);
  ASSERT_EQ(cli("set lat 50.123456"), "OK");
  ASSERT_EQ(cli("set lon -19.5"), "OK");
  ASSERT_EQ(cli("set txdelay 1.5"), "OK");
  ASSERT_EQ(cli("set direct.txdelay 0.7"), "OK");
  ASSERT_EQ(cli("set agc.reset.interval 40").rfind("OK", 0), 0u);
  ASSERT_EQ(cli("set alert.target 50.1,19.9 Dom"), "OK");
  const std::string key = hexOf(testKey(0x54).data(), 4);
  ASSERT_EQ(cli("set room.pw " + key + ",a,b c"), "OK");
  const std::string plain = save(), sealed = save("pw");
  EXPECT_EQ(plain.find("a,b c"), std::string::npos);
  EXPECT_NE(plain.find("room passwords (no password)"), std::string::npos);

  cli("set ble.name");
  cli("set lat 0"); cli("set lon 0");
  cli("set txdelay 0.5"); cli("set direct.txdelay 0.2"); cli("set agc.reset.interval 0");
  ASSERT_EQ(cli("set alert.target none"), "OK");
  removeContact(0x54);   // its password with it
  char pw[16];
  EXPECT_FALSE(the_mesh.getRoomPassword(testKey(0x54).data(), pw, sizeof(pw)));

  // Without the name's part: the node's own stays.
  EXPECT_EQ(restore(sealed, bkfile::DEFAULT_PARTS, "pw").bad, 0);
  EXPECT_NE(get("ble.name"), "Moje L1");
  EXPECT_EQ(get("lat"), "0.000000");
  EXPECT_EQ(get("txdelay"), "1.5");
  EXPECT_EQ(get("direct.txdelay"), "0.7");
  EXPECT_EQ(get("agc.reset.interval"), "40");
  EXPECT_EQ(get("alert.target"), "50.100000,19.900000 Dom");
  EXPECT_EQ(get("room.pw"), "1");
  EXPECT_EQ(get("room.pw.1"), key + ",a,b c");
  ASSERT_TRUE(the_mesh.getRoomPassword(testKey(0x54).data(), pw, sizeof(pw)));
  EXPECT_STREQ(pw, "a,b c");

  EXPECT_EQ(restore(sealed, bkfile::partBit(bkfile::P_IDENTITY), "pw").bad, 0);
  EXPECT_EQ(get("ble.name"), "Moje L1");
  EXPECT_EQ(get("lat"), "50.123456");
  EXPECT_EQ(get("lon"), "-19.500000");

  removeContact(0x54);
  EXPECT_EQ(get("room.pw"), "0");
  cli("set ble.name"); cli("set lat 0"); cli("set lon 0"); cli("set alert.target none");
}

TEST(Backup, SealedHoldsTheKeyAndOpensWithItsPassword) {
  bkfile::Report saved;
  std::string file = save("zaq1@WSX", &saved);
  EXPECT_TRUE(saved.key);
  bkfile::Header h;
  EXPECT_EQ(bkfile::peek(file.data(), file.size(), h), bkfile::NEED_PASSWORD);
  EXPECT_STREQ(h.name, "Sim");
  EXPECT_EQ(file.find("\"contacts\""), std::string::npos);   // nothing in the clear
  std::ofstream(std::string(DATA) + "/sealed-backup.json") << file;   // for tools/solo/config.py to open (by hand)

  std::string wrong = file;
  char* inner;
  size_t len;
  EXPECT_EQ(bkfile::open(&wrong[0], wrong.size(), "zaq1@WSx", inner, len), bkfile::WRONG_PASSWORD);
  ASSERT_EQ(bkfile::open(&file[0], file.size(), "zaq1@WSX", inner, len), bkfile::OK);
  jsonr::Value d = jsonr::parse(inner, len);
  EXPECT_TRUE(d["key"].isString());
  EXPECT_EQ(d["key"].textLen(), 128u);
  const Frame k = ask({ 23 });   // CMD_EXPORT_PRIVATE_KEY: the same key
  ASSERT_EQ(k.size(), 65u);
  EXPECT_EQ(std::string(d["key"].stringStart(), 128), hexOf(k.data() + 1, 64));

  // The key put back is the device's own: nothing changes, it is taken.
  bkfile::Report r;
  the_mesh.backupRestore(d, bkfile::partBit(bkfile::P_KEY), r);
  EXPECT_EQ(r.ok, 1);
  EXPECT_TRUE(r.restart);
  EXPECT_EQ(ask({ 23 }), k);
}

// The lock PIN is kept as a hash: "get lock.pin" gives nothing, and a 2.5.1
// configurator's backup holds "lock.pin": "". Put back, that would take the
// screen lock off; it is never saved, and skipped from such a file.
TEST(Backup, AnEmptyLockPinInAFileLeavesTheLockOn) {
  ASSERT_EQ(cli("set lock.pin 4321"), "OK");
  ASSERT_EQ(ask({ 23 })[0], RESP_ERR);   // the key wants the PIN now
  EXPECT_EQ(save().find("lock.pin"), std::string::npos);
  EXPECT_EQ(save().find("wifi.add"), std::string::npos);
  bkfile::Report r = restore(R"({"format":"meshcore-solo-config","version":2,"settings":{"lock.pin":"","wifi.add":""}})");
  EXPECT_EQ(r.bad, 0);
  EXPECT_EQ(ask({ 23 })[0], RESP_ERR);   // still locked
  Frame k{ 23 };
  for (char c : std::string("4321")) k.push_back((uint8_t)c);
  EXPECT_EQ(ask(k).size(), 65u);
  ASSERT_EQ(cli("set lock.pin"), "OK");
}

// A channel past the last slot is refused, not wrapped onto one in use (256 -> 0).
TEST(Backup, AChannelPastTheLastSlotIsRefused) {
  ChannelDetails was, now;
  ASSERT_TRUE(the_mesh.getChannel(0, was));
  bkfile::Report r = restore(R"({"format":"meshcore-solo-config","version":2,"channels":[)"
                             R"({"idx":256,"name":"Elsewhere","secret":"00112233445566778899aabbccddeeff"}]})");
  EXPECT_EQ(r.ok, 0);
  EXPECT_EQ(r.bad, 1);
  ASSERT_TRUE(the_mesh.getChannel(0, now));
  EXPECT_STREQ(now.name, was.name);
}

TEST(Backup, HostileRestoreValidationAndJsonBounds) {
  Frame ch{ 32, 1 };   // CMD_SET_CHANNEL slot 1 = "Family"
  const std::string cname = "Family";
  ch.insert(ch.end(), cname.begin(), cname.end());
  ch.resize(2 + 32, 0);
  ch.insert(ch.end(), 16, 0x55);
  ASSERT_EQ(ask(ch), Frame{ RESP_OK });
  ASSERT_EQ(cli("set bot.ch1.channel Family"), "OK");

  // A channel entry with an empty, truncated or all-zero secret, or without
  // a name, is refused: such a slot is free here, so our own backups leave it out.
  bkfile::Report r = restore(R"({"format":"meshcore-solo-config","version":2,"channels":[{"idx":2,"name":"Bad","secret":""}]})");
  EXPECT_EQ(r.bad, 1);
  r = restore(R"({"format":"meshcore-solo-config","version":2,"channels":[{"idx":1,"name":"Zero","secret":"00000000000000000000000000000000"}]})");
  EXPECT_EQ(r.bad, 1);
  EXPECT_EQ(get("bot.ch1.channel"), "Family");
  r = restore(R"({"format":"meshcore-solo-config","version":2,"channels":[{"idx":1,"secret":"55555555555555555555555555555555"}]})");
  EXPECT_EQ(r.bad, 1);
  EXPECT_EQ(get("bot.ch1.channel"), "Family");
  r = restore(R"({"format":"meshcore-solo-config","version":2,"channels":[{"idx":1,"name":"","secret":"55555555555555555555555555555555"}]})");
  EXPECT_EQ(r.bad, 1);
  EXPECT_EQ(get("bot.ch1.channel"), "Family");
  ChannelDetails unnamed;
  memset(&unnamed, 0, sizeof(unnamed));
  memset(unnamed.channel.secret, 0x66, 16);
  ASSERT_TRUE(the_mesh.setChannelLocal(4, unnamed));
  EXPECT_EQ(save().find("66666666666666666666666666666666"), std::string::npos);
  memset(unnamed.channel.secret, 0, sizeof(unnamed.channel.secret));
  ASSERT_TRUE(the_mesh.setChannelLocal(4, unnamed));

  // Crafted backup injection attempts: whitespace key-split, NUL-byte key,
  // non-SettingsCli keys inside "settings", fractional/overflow channel idx,
  // and embedded-NUL channel name.
  const std::string saved_name = get("name");
  r = restore(R"({"format":"meshcore-solo-config","version":2,)"
              R"("channels":[)"
              R"({"idx":2,"name":"Open Chat","secret":"22222222222222222222222222222222"},)"
              R"({"idx":-0.4,"name":"FracPwn","secret":"33333333333333333333333333333333"},)"
              R"({"idx":2147483648,"name":"BigIdx","secret":"33333333333333333333333333333333"},)"
              R"({"idx":1e30,"name":"HugeIdx","secret":"33333333333333333333333333333333"},)"
              R"({"idx":3,"name":"A\u0000B","secret":"33333333333333333333333333333333"}],)"
              R"("settings":{)"
              R"("lock.pin\u0000":"",)"
              R"("bot.ch1.channel Open":"Chat",)"
              R"("wifi.add Evil,my":"pass",)"
              R"("pin":"999999",)"
              R"("name":"Spoofed"}})");
  EXPECT_GE(r.bad, 9);
  EXPECT_EQ(get("bot.ch1.channel"), "Family");
  EXPECT_EQ(get("name"), saved_name);
  ChannelDetails pub_ch;
  ASSERT_TRUE(the_mesh.getChannel(0, pub_ch));
  EXPECT_STREQ(pub_ch.name, "Public");
  ChannelDetails ch3;
  EXPECT_FALSE(the_mesh.getChannel(3, ch3) && ch3.name[0]);
  Frame clear_ch2(2 + 32 + 16, 0);
  clear_ch2[0] = 32; clear_ch2[1] = 2;
  ASSERT_EQ(ask(clear_ch2), Frame{ RESP_OK });

  // Overflow KDF iterations in encrypted backup header is rejected cleanly as DAMAGED.
  std::string bad_kdf = R"({"format":"meshcore-solo-config","version":2,"encrypted":{)"
                        R"("cipher":{"name":"AES-GCM","iv":"AAAAAAAAAAAAAAAA"},)"
                        R"("kdf":{"name":"PBKDF2","hash":"SHA-256","iterations":1e30,"salt":"AAAAAAAAAAAAAAAA"},)"
                        R"("data":"AAAAAAAAAAAAAAAAAAAAAAAA"}})";
  char* inner_ptr = nullptr;
  size_t inner_len = 0;
  EXPECT_EQ(bkfile::open(&bad_kdf[0], bad_kdf.size(), "pw", inner_ptr, inner_len), bkfile::DAMAGED);

  // Malformed list entries and non-array/wrong-kind list values reject cleanly.
  ASSERT_EQ(cli("set scopes hills"), "OK");
  r = restore(R"({"format":"meshcore-solo-config","version":2,"scopes":{"list":["bad\u0000scope"]}})");
  EXPECT_EQ(r.bad, 1);
  EXPECT_EQ(get("scopes"), "hills");
  r = restore(R"({"format":"meshcore-solo-config","version":2,"scopes":{"list":["bad\nscope"]}})");
  EXPECT_EQ(r.bad, 1);
  EXPECT_EQ(get("scopes"), "hills");
  r = restore(R"({"format":"meshcore-solo-config","version":2,"scopes":{"default":"hills"}})");
  EXPECT_GE(r.bad, 1);
  EXPECT_EQ(get("scopes"), "hills");
  r = restore(R"({"format":"meshcore-solo-config","version":2,"scopes":{"list":"hills"}})");
  EXPECT_GE(r.bad, 1);
  EXPECT_EQ(get("scopes"), "hills");
  r = restore(R"({"format":"meshcore-solo-config","version":2,"scopes":{"list":{"a":"evil"}}})");
  EXPECT_GE(r.bad, 1);
  EXPECT_EQ(get("scopes"), "hills");
  const std::string allowed_before = get("bot.ch1.allowed");
  ASSERT_FALSE(allowed_before.empty());
  ASSERT_NE(allowed_before, "none");
  r = restore(R"({"format":"meshcore-solo-config","version":2,"settings":{"bot.ch1.allowed":["bad\u0000cmd"]}})");
  EXPECT_EQ(r.bad, 1);
  EXPECT_EQ(get("bot.ch1.allowed"), allowed_before);
  r = restore(R"({"format":"meshcore-solo-config","version":2,"settings":{"bot.ch1.allowed":["bad\ncmd"]}})");
  EXPECT_EQ(r.bad, 1);
  EXPECT_EQ(get("bot.ch1.allowed"), allowed_before);
  const std::string trigger_before = get("bot.dm.trigger");
  ASSERT_EQ(cli("set bot.dm.trigger !orig"), "OK");
  r = restore(R"({"format":"meshcore-solo-config","version":2,"settings":{"bot.dm.trigger":["!hi"]}})");
  EXPECT_EQ(r.bad, 1);
  EXPECT_EQ(get("bot.dm.trigger"), "!orig");
  ASSERT_EQ(cli(trigger_before.empty() ? "set bot.dm.trigger" : ("set bot.dm.trigger " + trigger_before).c_str()), "OK");
  ASSERT_EQ(cli("set scopes none"), "OK");

  // Truncated trailing backslash inside JSON string must fail without pointer-overflow UB.
  EXPECT_FALSE(jsonr::parse("\"abc\\", 5).ok());

  // Unsigned 32-bit clamping (u32) and P_TRAILS extreme timestamps/durations must not trigger float-cast-overflow UB.
  {
    const char* ujson = R"({"neg":-1,"ok":42,"max":4294967295,"big":1e30,"inf":1e400})";
    jsonr::Value uv = jsonr::parse(ujson, strlen(ujson));
    ASSERT_TRUE(uv.isObject());
    EXPECT_EQ(uv["neg"].u32(7), 0u);
    EXPECT_EQ(uv["ok"].u32(7), 42u);
    EXPECT_EQ(uv["max"].u32(7), 0xFFFFFFFFu);
    EXPECT_EQ(uv["big"].u32(7), 0xFFFFFFFFu);
    EXPECT_EQ(uv["inf"].u32(7), 7u);
    r = restore(R"({"format":"meshcore-solo-config","version":2,"trails":[{"secs":1e30,"points":[[50000000,20000000,0,200,1],[50000010,20000010,4294967295,200,1]]}]})");
    EXPECT_EQ(r.bad, 0);
    EXPECT_EQ(r.ok, 1);
    int found_slot = -1;
    SavedTrails::Info ti;
    for (int sl = 0; sl < SavedTrails::SLOTS; sl++) {
      if (SavedTrails::info(sl, ti) && ti.count == 2 && ti.first.lat_1e6 == 50000000 && ti.first.lon_1e6 == 20000000) {
        found_slot = sl;
        break;
      }
    }
    ASSERT_GE(found_slot, 0);
    EXPECT_EQ(ti.ms, 0xFFFFFFFFu);
    EXPECT_EQ(ti.first.ts, 0u);
    EXPECT_TRUE(SavedTrails::remove(found_slot));
  }

  // Remaining restore parts reject embedded NUL / CR / LF and non-string melody notes.
  ASSERT_EQ(cli("set ble.name KeepBle"), "> BLE name is now KeepBle (reboot to apply)");
  ASSERT_EQ(cli("set msg.1 KeepMsg"), "OK");
  ASSERT_EQ(cli("set melody.1 120 212223"), "OK");
  r = restore(R"({"format":"meshcore-solo-config","version":2,"identity":{"ble":"\u0000Keep"}})",
              bkfile::partBit(bkfile::P_IDENTITY));
  EXPECT_EQ(r.bad, 1);
  EXPECT_EQ(get("ble.name"), "KeepBle");
  r = restore(R"({"format":"meshcore-solo-config","version":2,"messages":["\u0000x","bad\nmsg"]})");
  EXPECT_EQ(r.bad, 2);
  EXPECT_EQ(get("msg.1"), "KeepMsg");
  r = restore(R"({"format":"meshcore-solo-config","version":2,"melodies":{"1":{"bpm":120,"notes":123}}})");
  EXPECT_EQ(r.bad, 1);
  EXPECT_NE(get("melody.1").find("212223"), std::string::npos);
  ASSERT_TRUE(cli("set ble.name").rfind("> BLE name reset to ", 0) == 0);
  ASSERT_EQ(cli("set msg.1"), "OK");
  ASSERT_EQ(cli("set melody.1 120"), "OK");

  // Raw CMD_RUN_CLI_COMMAND frame carrying an embedded NUL byte is rejected before parsing.
  {
    Frame f{ CMD_RUN_CLI };
    const char raw[] = "set lock.pin\0 ";
    f.insert(f.end(), raw, raw + sizeof(raw) - 1);
    const Frame rep_f = ask(f);
    ASSERT_GE(rep_f.size(), 2u);
    EXPECT_EQ(rep_f[0], 29 /* RESP_CODE_CLI_REPLY */);
    EXPECT_NE(std::string((const char*)rep_f.data() + 1, rep_f.size() - 1).find("Error"), std::string::npos);
  }

  // The end of a client's string or line is not one in the middle of it.
  {
    Frame f{ CMD_RUN_CLI };
    const char raw[] = "get lock\r\n";
    f.insert(f.end(), raw, raw + sizeof(raw));
    const Frame rep_f = ask(f);
    ASSERT_GE(rep_f.size(), 2u);
    EXPECT_EQ(std::string((const char*)rep_f.data() + 1, rep_f.size() - 1).find("Error"), std::string::npos);
  }

  // Non-scalar settings values, space-padded/empty/"none" list items, and
  // wrong-type containers across all 16 backup parts reject cleanly.
  {
    ASSERT_EQ(cli("set scopes hills"), "OK");
    ASSERT_EQ(cli("set bot.dm.trigger !orig"), "OK");
    ASSERT_EQ(cli("set msg.1 KeepMsg"), "OK");
    ASSERT_EQ(cli("set melody.1 120 212223"), "OK");
    ASSERT_EQ(cli("set ble.name KeepBle"), "> BLE name is now KeepBle (reboot to apply)");
    const std::string allowed_keep = get("bot.ch1.allowed");
    const std::string imp_keep = get("units.imperial");
    const uint32_t all_parts = ~0u;

    for (const char* doc : {
           R"({"format":"meshcore-solo-config","version":2,"settings":"bad"})",
           R"({"format":"meshcore-solo-config","version":2,"settings":123})",
           R"({"format":"meshcore-solo-config","version":2,"settings":{"bot.dm.trigger":null,"bot.ch1.allowed":null,"units.imperial":true,"bot.ch1.channel":null}})",
           R"({"format":"meshcore-solo-config","version":2,"settings":{"bot.dm.trigger":false,"bot.ch1.allowed":{"a":1},"units.imperial":{"x":1}}})",
           R"({"format":"meshcore-solo-config","version":2,"scopes":{"list":[" ... "]}})",
           R"({"format":"meshcore-solo-config","version":2,"scopes":{"list":["   "]}})",
           R"({"format":"meshcore-solo-config","version":2,"scopes":{"list":["\t"]}})",
           R"({"format":"meshcore-solo-config","version":2,"scopes":{"list":["none"]}})",
           R"({"format":"meshcore-solo-config","version":2,"scopes":{"list":[" NONE "]}})",
           R"({"format":"meshcore-solo-config","version":2,"settings":{"bot.ch1.allowed":[" ... "]}})",
           R"({"format":"meshcore-solo-config","version":2,"settings":{"bot.ch1.allowed":["   "]}})",
           R"({"format":"meshcore-solo-config","version":2,"settings":{"bot.ch1.allowed":["\t"]}})",
           R"({"format":"meshcore-solo-config","version":2,"settings":{"bot.ch1.allowed":["none"]}})",
           R"({"format":"meshcore-solo-config","version":2,"settings":{"bot.ch1.allowed":[" NONE "]}})",
         }) {
      r = restore(doc, all_parts);
      EXPECT_GE(r.bad, 1) << doc;
      EXPECT_EQ(get("scopes"), "hills") << doc;
      EXPECT_EQ(get("bot.dm.trigger"), "!orig") << doc;
      EXPECT_EQ(get("bot.ch1.allowed"), allowed_keep) << doc;
      EXPECT_EQ(get("units.imperial"), imp_keep) << doc;
      EXPECT_EQ(get("bot.ch1.channel"), "Family") << doc;
    }

    for (const char* doc : {
           R"({"format":"meshcore-solo-config","version":2,"key":123})",
           R"({"format":"meshcore-solo-config","version":2,"identity":[1]})",
           R"({"format":"meshcore-solo-config","version":2,"radio":[1]})",
           R"({"format":"meshcore-solo-config","version":2,"radio":{"sf":"bad"}})",
           R"({"format":"meshcore-solo-config","version":2,"channels":{"a":1}})",
           R"({"format":"meshcore-solo-config","version":2,"contacts":{"a":1}})",
           R"({"format":"meshcore-solo-config","version":2,"scopes":[1]})",
           R"({"format":"meshcore-solo-config","version":2,"home":[1]})",
           R"({"format":"meshcore-solo-config","version":2,"messages":{"a":1}})",
           R"({"format":"meshcore-solo-config","version":2,"melodies":[1]})",
           R"({"format":"meshcore-solo-config","version":2,"waypoints":{"a":1}})",
           R"({"format":"meshcore-solo-config","version":2,"routes":{"a":1}})",
           R"({"format":"meshcore-solo-config","version":2,"trails":{"a":1}})",
           R"({"format":"meshcore-solo-config","version":2,"wifi":{"a":1}})",
           R"({"format":"meshcore-solo-config","version":2,"battery":[1]})",
           R"({"format":"meshcore-solo-config","version":2,"rooms":{"a":1}})",
           R"({"format":"meshcore-solo-config","version":2,"home":{"pages":[null,123,""]}})",
           R"({"format":"meshcore-solo-config","version":2,"messages":[null,true,123]})",
           R"({"format":"meshcore-solo-config","version":2,"melodies":{"1":{"bpm":"bad","notes":"21"}}})",
           R"({"format":"meshcore-solo-config","version":2,"waypoints":[{"lat":"bad","lon":20,"name":"x"},{"lat":50,"lon":20,"name":null}]})",
           R"({"format":"meshcore-solo-config","version":2,"routes":[{"name":null,"points":[[50000000,20000000,100],[50000100,20000100,100]]}]})",
           R"({"format":"meshcore-solo-config","version":2,"routes":[{"name":"BadFlags","flags":true,"points":[[50000000,20000000,100],[50000100,20000100,100]]}]})",
           R"({"format":"meshcore-solo-config","version":2,"routes":[{"name":"BadPt","points":[["x",20000000,100],[50000100,20000100,100]]}]})",
           R"({"format":"meshcore-solo-config","version":2,"trails":[{"secs":"bad","points":[[50000000,20000000,1,100,1]]}]})",
           R"({"format":"meshcore-solo-config","version":2,"trails":[{"secs":10,"points":[["x",20000000,1,100,1]]}]})",
           R"({"format":"meshcore-solo-config","version":2,"wifi":[{"ssid":"S","pass":null}]})",
           R"({"format":"meshcore-solo-config","version":2,"battery":{"curve":["bad"]}})",
           R"({"format":"meshcore-solo-config","version":2,"rooms":[{"key":"03414243","pass":null}]})",
         }) {
      r = restore(doc, all_parts);
      EXPECT_GE(r.bad, 1) << doc;
      EXPECT_EQ(get("msg.1"), "KeepMsg") << doc;
      EXPECT_NE(get("melody.1").find("212223"), std::string::npos) << doc;
      EXPECT_EQ(get("ble.name"), "KeepBle") << doc;
      EXPECT_EQ(get("bot.ch1.channel"), "Family") << doc;
    }

    ASSERT_TRUE(cli("set ble.name").rfind("> BLE name reset to ", 0) == 0);
    ASSERT_EQ(cli("set msg.1"), "OK");
    ASSERT_EQ(cli("set melody.1 120"), "OK");
    ASSERT_EQ(cli(trigger_before.empty() ? "set bot.dm.trigger" : ("set bot.dm.trigger " + trigger_before).c_str()), "OK");
    ASSERT_EQ(cli("set scopes none"), "OK");

    // Hashtag channel names starting with #text/#list/#pick restore cleanly
    // (only exact legacy markers like #text:31 / #list / #pick are skipped), and malformed
    // JSON number tokens like "-" fail cleanly in Value::num() / waypoints.
    {
      Frame hch(2 + 32 + 16, 0);
      hch[0] = 32; hch[1] = 2;
      strcpy((char*)&hch[2], "#texting");
      memset(&hch[34], 0x77, 16);
      ASSERT_EQ(ask(hch), Frame{ RESP_OK });
      ASSERT_EQ(cli("set bot.dm.trigger !orig2"), "OK");
      r = restore(R"({"format":"meshcore-solo-config","version":2,"settings":{"bot.ch1.channel":"#texting","bot.dm.trigger":"#text me"}})");
      EXPECT_EQ(r.bad, 0);
      EXPECT_EQ(get("bot.ch1.channel"), "#texting");
      EXPECT_EQ(get("bot.dm.trigger"), "#text me");
      r = restore(R"({"format":"meshcore-solo-config","version":2,"settings":{"bot.ch1.channel":"#pick","bot.dm.trigger":"#text:31"}})");
      EXPECT_EQ(r.bad, 0);
      EXPECT_EQ(get("bot.ch1.channel"), "#texting");
      EXPECT_EQ(get("bot.dm.trigger"), "#text me");
      const char* bad_num = R"({"v":-})";
      EXPECT_DOUBLE_EQ(jsonr::parse(bad_num, strlen(bad_num))["v"].num(999.0), 999.0);
      r = restore(R"({"format":"meshcore-solo-config","version":2,"waypoints":[{"lat":-,"lon":20,"name":"BadNum"}]})");
      EXPECT_GE(r.bad, 1);

      // SettingsCli / MyMeshCli / MyMeshBackup reject NaN, Inf, overflow,
      // non-integer, and malformed numeric tokens without float-cast-overflow UB.
      const std::string saved_batt = get("batt.shutdown");
      const std::string saved_off = get("display.off");
      const std::string saved_tx = get("tx");
      const std::string saved_agc = get("agc.reset.interval");
      const std::string saved_txd = get("txdelay");
      const std::string saved_dtxd = get("direct.txdelay");
      const std::string saved_lat = get("lat");
      const std::string saved_lon = get("lon");
      ASSERT_EQ(cli("set tx 14"), "OK");
      ASSERT_EQ(cli("set agc.reset.interval 40").rfind("OK", 0), 0u);
      ASSERT_EQ(cli("set txdelay 1.5"), "OK");
      ASSERT_EQ(cli("set direct.txdelay 0.75"), "OK");
      ASSERT_EQ(cli("set melody.1 90 21"), "OK");
      for (const char* bad_cmd : {
             "set batt.shutdown nan",
             "set batt.shutdown inf",
             "set display.off 1e30",
             "set display.off nan s",
             "set map.view nan",
             "set lat nan",
             "set lon inf",
             "set radio.preset1 Bad,nan,250,11,5",
             "set tx 14junk",
             "set txdelay -",
             "set direct.txdelay nan",
             "set agc.reset.interval 1e400",
             "set agc.reset.interval 9999",
             "set rxdelay nan",
             "set dutycycle 10junk",
             "set int.thresh -5",
             "set int.thresh 999",
             "set int.thresh 999999999999999999999",
             "set path.hash.mode 1x",
             "set multi.acks 9",
           }) {
        EXPECT_NE(cli(bad_cmd).rfind("OK", 0), 0u) << bad_cmd;
      }
      EXPECT_EQ(get("batt.shutdown"), saved_batt);
      EXPECT_EQ(get("display.off"), saved_off);
      EXPECT_EQ(get("tx"), "14");
      EXPECT_EQ(get("agc.reset.interval"), "40");
      EXPECT_EQ(get("txdelay"), "1.5");
      EXPECT_EQ(get("direct.txdelay"), "0.75");
      EXPECT_EQ(get("lat"), saved_lat);
      EXPECT_EQ(get("lon"), saved_lon);

      for (const char* bad_num_doc : {
             R"({"format":"meshcore-solo-config","version":2,"settings":{"display.off":1e30,"batt.shutdown":"nan","map.view":"nan"}})",
             R"({"format":"meshcore-solo-config","version":2,"settings":{"bot.dm.trigger":1e400}})",
             R"({"format":"meshcore-solo-config","version":2,"radio":{"tx":1e400,"agc_reset":1e400,"txdelay":-,"direct_txdelay":-}})",
             R"({"format":"meshcore-solo-config","version":2,"radio":{"tx":14.6,"freq":868.5,"bw":125,"sf":10.6,"cr":5.4}})",
             R"({"format":"meshcore-solo-config","version":2,"melodies":{"1":{"bpm":1e400,"notes":"22"}}})",
             R"({"format":"meshcore-solo-config","version":2,"melodies":{"1":{"bpm":120.4,"notes":"22"}}})",
             R"({"format":"meshcore-solo-config","version":2,"routes":[{"name":"BadFlags","flags":1e400,"points":[[50000000,20000000,100],[50000100,20000100,100]]}]})",
             R"({"format":"meshcore-solo-config","version":2,"routes":[{"name":"BadEle","flags":0,"points":[[50000000,20000000,100000],[50000100,20000100,100]]}]})",
             R"({"format":"meshcore-solo-config","version":2,"routes":[{"name":"InfEle","flags":0,"points":[[50000000,20000000,100],[50000100,20000100,1e400]]}]})",
             R"({"format":"meshcore-solo-config","version":2,"trails":[{"secs":1e400,"points":[[50000000,20000000,1,200,1]]}]})",
             R"({"format":"meshcore-solo-config","version":2,"trails":[{"secs":-10,"points":[[50000000,20000000,1,200,1]]}]})",
             R"({"format":"meshcore-solo-config","version":2,"trails":[{"secs":10,"points":[[50000000,20000000,1,100000,1]]}]})",
             R"({"format":"meshcore-solo-config","version":2,"trails":[{"secs":10,"points":[[50000000,20000000,-1,200,1]]}]})",
             R"({"format":"meshcore-solo-config","version":2,"trails":[{"secs":10,"points":[[50000000,20000000,1700000000.6,200,1]]}]})",
             R"({"format":"meshcore-solo-config","version":2,"trails":[{"secs":10,"points":[[50000000,20000000,5000000000,200,1]]}]})",
             R"({"format":"meshcore-solo-config","version":2,"trails":[{"secs":10,"points":[[50000000,20000000,1,200,256]]}]})",
             R"({"format":"meshcore-solo-config","version":2,"routes":[{"name":"Line1\nLine2","flags":0,"points":[[50000000,20000000,100],[50000100,20000100,100]]}]})",
             R"({"format":"meshcore-solo-config","version":2,"channels":[{"idx":3,"name":"Fam\nFake","secret":"11111111111111111111111111111111"}]})",
             R"({"format":"meshcore-solo-config","version":2,"channels":[{"idx":3,"name":"Fam\rFake","secret":"11111111111111111111111111111111"}]})",
             R"({"format":"meshcore-solo-config","version":2,"home":{"pages":["Messages","Messages","Messages","Messages","Messages","Messages","Messages","Messages","Messages","Messages","Messages","Messages","Messages","Messages","Messages","Messages","Messages","Messages","Messages","Messages","Messages"]}})",
             R"({"format":"meshcore-solo-config","version":2,"scopes":{"list":[],"channels":{"000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"}}})",
             R"({"format":"meshcore-solo-config","version":2,"channels":[{"idx":3,"name":"\uD800bad","secret":"11111111111111111111111111111111"}]})",
             R"({"format":"meshcore-solo-config","version":2,"settings":{"bot.dm.trigger":"\uDFFFbad"}})",
           }) {
        r = restore(bad_num_doc);
        EXPECT_GE(r.bad, 1) << bad_num_doc;
        EXPECT_EQ(get("batt.shutdown"), saved_batt) << bad_num_doc;
        EXPECT_EQ(get("display.off"), saved_off) << bad_num_doc;
        EXPECT_EQ(get("tx"), "14") << bad_num_doc;
        EXPECT_EQ(get("agc.reset.interval"), "40") << bad_num_doc;
        EXPECT_EQ(get("txdelay"), "1.5") << bad_num_doc;
        EXPECT_EQ(get("direct.txdelay"), "0.75") << bad_num_doc;
        EXPECT_EQ(get("bot.dm.trigger"), "#text me") << bad_num_doc;
        EXPECT_EQ(get("melody.1").rfind("90 ", 0), 0u) << bad_num_doc;
      }

      // Overlong multi-byte UTF-8 channel name (16 x 2B = 32B) must truncate on whole UTF-8 char (30B), never orphan lead byte.
      {
        const char* utf8_ch_doc =
            "{\"format\":\"meshcore-solo-config\",\"version\":2,\"channels\":[{\"idx\":3,\"name\":"
            "\"\xC4\x85\xC4\x85\xC4\x85\xC4\x85\xC4\x85\xC4\x85\xC4\x85\xC4\x85"
            "\xC4\x85\xC4\x85\xC4\x85\xC4\x85\xC4\x85\xC4\x85\xC4\x85\xC4\x85\","
            "\"secret\":\"22222222222222222222222222222222\"}]}";
        r = restore(utf8_ch_doc);
        EXPECT_EQ(r.bad, 0);
        ChannelDetails ch3_u;
        ASSERT_TRUE(the_mesh.getChannel(3, ch3_u));
        EXPECT_EQ(strlen(ch3_u.name), 30u);
        EXPECT_EQ((uint8_t)ch3_u.name[28], 0xC4u);
        EXPECT_EQ((uint8_t)ch3_u.name[29], 0x85u);
        Frame clr3(2 + 32 + 16, 0);
        clr3[0] = 32; clr3[1] = 3;
        ASSERT_EQ(ask(clr3), Frame{ RESP_OK });
      }

      // Sibling CLI numeric guards, CR/LF wire-frame guard, JsonText strictness,
      // route/trail geo bounds, waypoint whitespace/ordering, atomic list updates,
      // WiFi/room-key/snprintf validation, and non-object encrypted headers.
      {
        const std::string saved_pin = get("pin");
        const std::string saved_alarm = get("alarm.time");
        ASSERT_EQ(cli("set pin 654321"), "> pin is now 654321");
        ASSERT_EQ(cli("set alarm.time 07:30"), "OK");
        const int wpts_before = waypoints();
        ASSERT_GE(wpts_before, 0);
        for (const char* bad_cli : {
               "set pin 4294967296",
               "set pin 4295090752",
               "set pin -1",
               "set pin +123456",
               "set pin  123456",
               "set alarm.time :30",
               "set alarm.time 7:",
               "set alarm.time :",
               "set alarm.time +7:30",
               "set alarm.time 7: 30",
               "set wpt.1 50.1,nan Boom",
               "set wpt.1 nan,20.0 Boom",
               "set wpt.1 50.1,inf Boom",
               "set melody.1 120ab",
               "set melody.1 120 +1",
               "set melody.1 120 -0",
               "set melody.1 120  1",
             }) {
          const std::string rep_s = cli(bad_cli);
          EXPECT_NE(rep_s.rfind("OK", 0), 0u) << bad_cli << " -> " << rep_s;
          EXPECT_NE(rep_s.rfind("> ", 0), 0u) << bad_cli << " -> " << rep_s;
        }
        EXPECT_EQ(get("pin"), "654321");
        EXPECT_EQ(get("alarm.time"), "07:30");
        EXPECT_EQ(waypoints(), wpts_before);
        EXPECT_EQ(get("melody.1").rfind("90 ", 0), 0u);
        ASSERT_EQ(cli(saved_pin.rfind("0 ", 0) == 0 ? "set pin 0" : ("set pin " + saved_pin).c_str()).rfind("> ", 0), 0u);
        ASSERT_EQ(cli(("set alarm.time " + saved_alarm).c_str()), "OK");

        // Raw CMD_RUN_CLI_COMMAND rejects embedded CR and LF in addition to NUL.
        for (const char bad_ch : { '\r', '\n' }) {
          Frame f{ CMD_RUN_CLI };
          std::string payload = std::string("set name a") + bad_ch + "b";
          f.insert(f.end(), payload.begin(), payload.end());
          const Frame rep_f = ask(f);
          ASSERT_GE(rep_f.size(), 2u);
          EXPECT_EQ(rep_f[0], 29 /* RESP_CODE_CLI_REPLY */);
          EXPECT_NE(std::string((const char*)rep_f.data() + 1, rep_f.size() - 1).find("Error"), std::string::npos);
        }

        // JsonText strictness: overflow num() returns fallback (not +inf),
        // malformed \u escapes fail strClean(), and non-string object keys fail parse().
        const char* inf_doc = R"({"v":1e400})";
        EXPECT_DOUBLE_EQ(jsonr::parse(inf_doc, strlen(inf_doc))["v"].num(999.0), 999.0);
        for (const char* bad_u : { R"({"s":"\uZZZZ"})", R"({"s":"\u00"})", R"({"s":"\u"})" }) {
          char out_s[32];
          jsonr::Value v = jsonr::parse(bad_u, strlen(bad_u));
          ASSERT_TRUE(v.isObject()) << bad_u;
          EXPECT_EQ(v["s"].strClean(out_s, sizeof(out_s)), -1) << bad_u;
        }
        EXPECT_FALSE(jsonr::parse("{1:2}", 5).ok());

        // Non-object or empty-object "encrypted" field is rejected as DAMAGED (matches config.py).
        for (const char* bad_enc : {
               R"({"format":"meshcore-solo-config","version":2,"encrypted":true})",
               R"({"format":"meshcore-solo-config","version":2,"encrypted":"oops"})",
               R"({"format":"meshcore-solo-config","version":2,"encrypted":{}})",
               R"({"format":"meshcore-solo-config","version":2,"encrypted":0})",
             }) {
          bkfile::Header hdr;
          EXPECT_EQ(bkfile::peek(bad_enc, strlen(bad_enc), hdr), bkfile::DAMAGED) << bad_enc;
          std::string copy_null(bad_enc);
          char* ip = nullptr;
          size_t il = 0;
          EXPECT_EQ(bkfile::open(&copy_null[0], copy_null.size(), nullptr, ip, il), bkfile::DAMAGED) << bad_enc;
          std::string copy(bad_enc);
          EXPECT_EQ(bkfile::open(&copy[0], copy.size(), "pw", ip, il), bkfile::DAMAGED) << bad_enc;
        }

        // Out-of-bounds geographic coordinates in routes and trails are rejected.
        for (const char* geo_doc : {
               R"({"format":"meshcore-solo-config","version":2,"routes":[{"name":"BadGeo","flags":0,"points":[[95000000,20000000,100],[50000100,20000100,100]]}]})",
               R"({"format":"meshcore-solo-config","version":2,"routes":[{"name":"BadLon","flags":0,"points":[[50000000,-181000000,100],[50000100,20000100,100]]}]})",
               R"({"format":"meshcore-solo-config","version":2,"trails":[{"secs":10,"points":[[91000000,20000000,1,100,1]]}]})",
               R"({"format":"meshcore-solo-config","version":2,"trails":[{"secs":10,"points":[[50000000,185000000,1,100,1]]}]})",
             }) {
          r = restore(geo_doc);
          EXPECT_GE(r.bad, 1) << geo_doc;
        }

        // Waypoints: corrupt name is rejected even when coords already exist;
        // whitespace-only name falls back to WP<n>.
        const int wp_n = waypoints();
        ASSERT_EQ(cli("set wpt." + std::to_string(wp_n + 1) + " 50.250000,19.750000 KeepWP"), "OK");
        r = restore(R"({"format":"meshcore-solo-config","version":2,"waypoints":[{"lat":50.25,"lon":19.75,"name":null}]})");
        EXPECT_EQ(r.bad, 1);
        r = restore(R"({"format":"meshcore-solo-config","version":2,"waypoints":[{"lat":50.26,"lon":19.76,"name":"  \t\n  "}]})");
        EXPECT_EQ(r.bad, 0);
        EXPECT_EQ(get("wpt." + std::to_string(wp_n + 2)), "50.260000,19.760000 WP" + std::to_string(wp_n + 2));
        ASSERT_EQ(cli("set wpt." + std::to_string(wp_n + 2)), "OK");
        ASSERT_EQ(cli("set wpt." + std::to_string(wp_n + 1)), "OK");

        // Scopes pre-validation (* / >23B / >8 entries) and bitmask list add-before-remove
        // preserve existing entries when any wanted entry is invalid.
        ASSERT_EQ(cli("set scopes hills"), "OK");
        const std::string allowed_keep2 = get("bot.ch1.allowed");
        for (const char* bad_list_doc : {
               R"({"format":"meshcore-solo-config","version":2,"scopes":{"list":["*"]}})",
               R"({"format":"meshcore-solo-config","version":2,"scopes":{"list":["123456789012345678901234"]}})",
               R"({"format":"meshcore-solo-config","version":2,"scopes":{"list":["s1","s2","s3","s4","s5","s6","s7","s8","s9"]}})",
             }) {
          r = restore(bad_list_doc);
          EXPECT_GE(r.bad, 1) << bad_list_doc;
          EXPECT_EQ(get("scopes"), "hills") << bad_list_doc;
        }
        r = restore(R"({"format":"meshcore-solo-config","version":2,"settings":{"bot.ch1.allowed":["not_a_real_cmd"]}})");
        EXPECT_GE(r.bad, 1);
        EXPECT_EQ(get("bot.ch1.allowed"), allowed_keep2);
        ASSERT_EQ(cli("set scopes none"), "OK");

        // WiFi overlong SSID/pass, room key trailing non-hex, and >200B command truncation.
        r = restore(R"({"format":"meshcore-solo-config","version":2,)"
                    R"("wifi":[{"ssid":"123456789012345678901234567890123","pass":"ok"},)"
                    R"({"ssid":"ok","pass":"12345678901234567890123456789012345678901234567890123456789012345"}],)"
                    R"("rooms":[{"key":"03414243GARBAGE","pass":"pw"}],)"
                    R"("messages":["aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"]})");
        EXPECT_GE(r.bad, 4);
      }

      ASSERT_EQ(cli(("set tx " + saved_tx).c_str()), "OK");
      ASSERT_EQ(cli(("set agc.reset.interval " + saved_agc).c_str()).rfind("OK", 0), 0u);
      ASSERT_EQ(cli(("set txdelay " + saved_txd).c_str()), "OK");
      ASSERT_EQ(cli(("set direct.txdelay " + saved_dtxd).c_str()), "OK");
      ASSERT_EQ(cli("set melody.1 120"), "OK");
      ASSERT_EQ(cli(trigger_before.empty() ? "set bot.dm.trigger" : ("set bot.dm.trigger " + trigger_before).c_str()), "OK");
      Frame clr2(2 + 32 + 16, 0);
      clr2[0] = 32; clr2[1] = 2;
      ASSERT_EQ(ask(clr2), Frame{ RESP_OK });
    }
  }

  ASSERT_EQ(cli("set bot.ch1.channel none"), "OK");
  Frame clear_ch(2 + 32 + 16, 0);
  clear_ch[0] = 32; clear_ch[1] = 1;
  ASSERT_EQ(ask(clear_ch), Frame{ RESP_OK });
}

FIRMWARE_TEST_MAIN()
