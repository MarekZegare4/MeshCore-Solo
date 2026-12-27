#include "../firmware/Harness.h"

#include "MyMesh.h"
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

FIRMWARE_TEST_MAIN()
