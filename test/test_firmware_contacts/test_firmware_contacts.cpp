#include "../firmware/Harness.h"

#include "MyMesh.h"
#include "LongTask.h"
#include <helpers/MultiSerialInterface.h>
#include <SimSerialInterface.h>

// The contacts on the filesystem (DataStore::saveContacts / loadContacts), on
// the whole firmware (test/firmware/Harness.h), its files in .pio/sim_test_data:
// 25 to a file, /contacts3_<k>; only a file whose records changed rewritten;
// a shorter list takes its last files away; a /contacts3 of an older firmware
// read and moved to the files; a contact met twice keeps its newer copy.

using namespace fw;
namespace fsys = std::filesystem;

extern MyMesh the_mesh;
extern MultiSerialInterface interface_manager;

// A list of contacts the DataStore saves from and loads into.
struct Host : DataStoreHost {
  std::vector<ContactInfo> list;
  std::vector<ContactInfo> loaded;
  bool onContactLoaded(const ContactInfo& c) override { loaded.push_back(c); return true; }
  bool getContactForSave(uint32_t idx, ContactInfo& c) override {
    if (idx >= list.size()) return false;
    c = list[idx];
    return true;
  }
  bool onChannelLoaded(uint8_t, const ChannelDetails&) override { return true; }
  bool getChannelForSave(uint8_t, ChannelDetails&) override { return false; }
};

static ContactInfo makeContact(int i) {
  ContactInfo c;
  memset(&c, 0, sizeof(c));
  uint8_t key[32];
  for (int b = 0; b < 32; b++) key[b] = (uint8_t)(i * 7 + b + 1);
  c.id = mesh::Identity(key);
  snprintf(c.name, sizeof(c.name), "contact %d", i);
  c.type = ADV_CHAT;
  c.out_path_len = OUT_PATH_UNKNOWN;
  c.lastmod = 1000 + i;
  c.gps_lat = i * 1000;
  return c;
}

static Host withContacts(int n) {
  Host h;
  for (int i = 0; i < n; i++) h.list.push_back(makeContact(i));
  return h;
}

static std::string file(int k) { return std::string(DATA) + "/contacts3_" + std::to_string(k); }
static std::string legacy() { return std::string(DATA) + "/contacts3"; }
static std::string marker() { return std::string(DATA) + "/contacts3.mv"; }
static void touch(const std::string& p) { std::ofstream(p, std::ios::binary).close(); }
static uintmax_t sizeOf(const std::string& p) { return fsys::exists(p) ? fsys::file_size(p) : 0; }

static void clearFiles() {
  for (int k = 0; k < 64; k++) { fsys::remove(file(k)); fsys::remove(file(k) + ".tmp"); }
  fsys::remove(legacy());
  fsys::remove(legacy() + ".tmp");
  fsys::remove(std::string(DATA) + "/contacts3.mv");
}

static bool sameContact(const ContactInfo& a, const ContactInfo& b) {
  return memcmp(a.id.pub_key, b.id.pub_key, 32) == 0 && !strcmp(a.name, b.name) && a.lastmod == b.lastmod &&
         a.gps_lat == b.gps_lat && a.type == b.type && a.out_path_len == b.out_path_len;
}

static void expectLoads(Host& h, const std::vector<ContactInfo>& want) {
  h.loaded.clear();
  the_mesh.getDataStore()->loadContacts(&h);
  ASSERT_EQ(h.loaded.size(), want.size());
  for (size_t i = 0; i < want.size(); i++) EXPECT_TRUE(sameContact(h.loaded[i], want[i])) << "contact " << i;
}

TEST(Contacts, TwentyFiveToAFile) {
  clearFiles();
  Host h = withContacts(60);
  the_mesh.getDataStore()->saveContacts(&h);
  EXPECT_EQ(sizeOf(file(0)), 25u * 152);
  EXPECT_EQ(sizeOf(file(1)), 25u * 152);
  EXPECT_EQ(sizeOf(file(2)), 10u * 152);
  EXPECT_FALSE(fsys::exists(file(3)));
  EXPECT_FALSE(fsys::exists(legacy()));
  expectLoads(h, h.list);
}

// The ESP32's SPIFFS opens a path that isn't there as an empty folder: the
// files past the last have to be told by exists(), or loading them never ends
// (32cbf28b: every SPIFFS board hung at boot).
TEST(Contacts, OnSpiffsTheListEndsWhereItsFilesDo) {
  clearFiles();
  SimFS::spiffsLike() = true;
  Host h = withContacts(60);
  the_mesh.getDataStore()->saveContacts(&h);
  h.list[30].lastmod += 5;
  the_mesh.getDataStore()->saveContacts(&h);
  expectLoads(h, h.list);
  h.list.resize(20);   // its last files go
  the_mesh.getDataStore()->saveContacts(&h);
  expectLoads(h, h.list);
  SimFS::spiffsLike() = false;
  EXPECT_FALSE(fsys::exists(file(1)));
}

TEST(Contacts, OnlyTheChangedFileIsWritten) {
  clearFiles();
  Host h = withContacts(60);
  the_mesh.getDataStore()->saveContacts(&h);
  const auto old = fsys::file_time_type::clock::now() - std::chrono::hours(1);
  for (int k = 0; k < 3; k++) fsys::last_write_time(file(k), old);
  h.list[30].lastmod += 5;   // in the second file
  the_mesh.getDataStore()->saveContacts(&h);
  EXPECT_EQ(fsys::last_write_time(file(0)), old);
  EXPECT_NE(fsys::last_write_time(file(1)), old);
  EXPECT_EQ(fsys::last_write_time(file(2)), old);
  expectLoads(h, h.list);
}

TEST(Contacts, AShorterListTakesItsLastFilesAway) {
  clearFiles();
  Host h = withContacts(60);
  the_mesh.getDataStore()->saveContacts(&h);
  h.list.erase(h.list.begin() + 5, h.list.begin() + 35);   // 30 removed: the rest moves down
  the_mesh.getDataStore()->saveContacts(&h);
  EXPECT_EQ(sizeOf(file(0)), 25u * 152);
  EXPECT_EQ(sizeOf(file(1)), 5u * 152);
  EXPECT_FALSE(fsys::exists(file(2)));
  expectLoads(h, h.list);

  h.list.resize(25);   // exactly one file
  the_mesh.getDataStore()->saveContacts(&h);
  EXPECT_EQ(sizeOf(file(0)), 25u * 152);
  EXPECT_FALSE(fsys::exists(file(1)));
  expectLoads(h, h.list);

  h.list.clear();
  the_mesh.getDataStore()->saveContacts(&h);
  EXPECT_FALSE(fsys::exists(file(0)));
  expectLoads(h, h.list);
}

TEST(Contacts, FilteredOutAreNotSaved) {
  clearFiles();
  Host h = withContacts(30);
  for (int i = 0; i < 30; i += 3) h.list[i].type = ADV_TYPE_NONE;
  the_mesh.getDataStore()->saveContacts(&h, [](const ContactInfo& c) { return c.type != ADV_TYPE_NONE; });
  std::vector<ContactInfo> kept;
  for (auto& c : h.list) if (c.type != ADV_TYPE_NONE) kept.push_back(c);
  EXPECT_EQ(sizeOf(file(0)), 20u * 152);
  expectLoads(h, kept);
}

// /contacts3 as an older firmware left it: the files' records one after another.
static void writeLegacy(Host& h) {
  clearFiles();
  the_mesh.getDataStore()->saveContacts(&h);
  std::ofstream out(legacy(), std::ios::binary);
  for (int k = 0; fsys::exists(file(k)); k++) {
    std::ifstream in(file(k), std::ios::binary);
    out << in.rdbuf();
  }
  out.close();
  for (int k = 0; k < 64; k++) fsys::remove(file(k));
}

TEST(Contacts, AnOlderFirmwaresFileIsReadAndMoved) {
  Host h = withContacts(163);
  writeLegacy(h);
  EXPECT_EQ(sizeOf(legacy()), 163u * 152);
  expectLoads(h, h.list);   // moved to the files as it loads
  EXPECT_FALSE(fsys::exists(legacy()));
  the_mesh.getDataStore()->saveContacts(&h);
  EXPECT_FALSE(fsys::exists(legacy()));
  for (int k = 0; k < 6; k++) EXPECT_EQ(sizeOf(file(k)), 25u * 152) << k;
  EXPECT_EQ(sizeOf(file(6)), 13u * 152);
  expectLoads(h, h.list);
}

// The move tells how far it is (main.cpp's "Please wait" bar): from 0 of
// the files, one by one, to all of them.
static std::vector<std::pair<uint32_t, uint32_t>> s_steps;
TEST(Contacts, TheMoveSaysHowFarItIs) {
  Host h = withContacts(163);
  writeLegacy(h);
  s_steps.clear();
  longtask::hook() = [](uint32_t done, uint32_t total) { s_steps.push_back({done, total}); };
  expectLoads(h, h.list);
  longtask::hook() = nullptr;
  ASSERT_EQ(s_steps.size(), 8u);   // the start and each of the 7 files
  for (size_t i = 0; i < s_steps.size(); i++) {
    EXPECT_EQ(s_steps[i].first, i) << i;
    EXPECT_EQ(s_steps[i].second, 7u) << i;
  }
  s_steps.clear();
  longtask::hook() = [](uint32_t done, uint32_t total) { s_steps.push_back({done, total}); };
  expectLoads(h, h.list);   // moved: nothing more to tell
  longtask::hook() = nullptr;
  EXPECT_TRUE(s_steps.empty());
}

TEST(Contacts, AMoveCutOffPicksUpAgain) {
  // A restart in the move: its marker there, /contacts3 still whole, the
  // first file already copied from it.
  Host h = withContacts(60);
  writeLegacy(h);
  {
    std::ifstream in(legacy(), std::ios::binary);
    std::vector<char> first(25 * 152);
    in.read(first.data(), first.size());
    std::ofstream(file(0), std::ios::binary).write(first.data(), first.size());
  }
  touch(marker());
  expectLoads(h, h.list);
  EXPECT_FALSE(fsys::exists(legacy()));
  EXPECT_FALSE(fsys::exists(marker()));
  EXPECT_EQ(sizeOf(file(0)), 25u * 152);
  EXPECT_EQ(sizeOf(file(2)), 10u * 152);
  clearFiles();
}

TEST(Contacts, FilesLeftFromBeforeADowngradeGo) {
  // Files of this firmware, then an older one wrote /contacts3 afresh: with
  // no move under way, the files are older than it and go.
  Host before = withContacts(90);
  clearFiles();
  the_mesh.getDataStore()->saveContacts(&before);   // files 0..3
  Host h = withContacts(30);
  writeLegacy(h);                                    // takes them away...
  for (int k = 0; k < 4; k++) touch(file(k));        // ...as a downgrade wouldn't
  {
    std::ofstream f(file(3), std::ios::binary);
    uint8_t r[152] = { 1 };
    f.write((const char*)r, sizeof(r));
  }
  expectLoads(h, h.list);
  EXPECT_FALSE(fsys::exists(file(2)));
  EXPECT_FALSE(fsys::exists(file(3)));
  clearFiles();
}

TEST(Contacts, MetTwiceTheNewerStays) {
  DataStoreHost& host = the_mesh;
  ContactInfo c = makeContact(200);
  c.lastmod = 5000;
  ASSERT_TRUE(host.onContactLoaded(c));
  ContactInfo older = c;
  older.lastmod = 4000;
  snprintf(older.name, sizeof(older.name), "older");
  ASSERT_TRUE(host.onContactLoaded(older));
  ContactInfo* had = the_mesh.lookupContactByPubKey(c.id.pub_key, PUB_KEY_SIZE);
  ASSERT_NE(had, nullptr);
  EXPECT_STREQ(had->name, c.name);
  ContactInfo newer = c;
  newer.lastmod = 6000;
  snprintf(newer.name, sizeof(newer.name), "newer");
  ASSERT_TRUE(host.onContactLoaded(newer));
  EXPECT_STREQ(the_mesh.lookupContactByPubKey(c.id.pub_key, PUB_KEY_SIZE)->name, "newer");
  int copies = 0;
  ContactInfo x;
  for (uint32_t i = 0; the_mesh.getContactByIdx(i, x); i++)
    if (!memcmp(x.id.pub_key, c.id.pub_key, 32)) copies++;
  EXPECT_EQ(copies, 1);
  the_mesh.removeContact(*the_mesh.lookupContactByPubKey(c.id.pub_key, PUB_KEY_SIZE));
}

// The frames a link got: how many contacts, and whether the list ended.
struct Listing { int contacts = 0, starts = 0, ends = 0, errors = 0; };
static void tally(const uint8_t* out, int n, Listing& l) {
  for (int at = 0; at + 2 <= n;) {
    const int len = out[at] | out[at + 1] << 8;
    const uint8_t code = len ? out[at + 2] : 0xFF;
    if (code == 2) l.starts++;               // RESP_CODE_CONTACTS_START
    else if (code == RESP_CONTACT) l.contacts++;
    else if (code == RESP_END_OF_CONTACTS) l.ends++;
    else if (code == RESP_ERR) l.errors++;
    at += 2 + len;
  }
}

TEST(Contacts, EachLinkGetsItsWholeList) {
  for (int i = 0; i < 30; i++) {
    char nm[16];
    snprintf(nm, sizeof(nm), "list %d", i);
    ASSERT_EQ(addContact((uint8_t)(0x60 + i), nm), RESP_OK);
  }
  // the list leaves out the anonymous slots at the start
  ContactInfo x;
  int all = 0;
  for (uint32_t i = MAX_ANON_CONTACTS; the_mesh.getContactByIdx(i, x); i++) all++;

  SimSerialInterface phone;   // a second link, as Bluetooth beside USB
  ASSERT_TRUE(interface_manager.addInterface(InterfaceType::Bluetooth, &phone));
  static uint8_t out[65536];
  Listing usb, ble;
  const uint8_t get[] = { 4 };   // CMD_GET_CONTACTS
  ASSERT_TRUE(sim_frame_send(get, 1));
  for (int i = 0; i < 6; i++) { loop(); tally(out, sim_frame_recv(out, sizeof(out)), usb); }
  ASSERT_GT(usb.contacts, 0);
  ASSERT_EQ(usb.ends, 0) << "the USB list should still be on its way";

  // the phone connects: CMD_APP_START, then its own list
  const uint8_t start[] = { CMD_APP_START, 0, 0, 0, 0, 0, 0, 0, 'p', 'h', 'o', 'n', 'e' };
  ASSERT_TRUE(phone.queueIn(start, sizeof(start)));
  for (int i = 0; i < 3; i++) {
    loop();
    tally(out, sim_frame_recv(out, sizeof(out)), usb);
    phone.takeOut(out, sizeof(out));   // its self info
  }
  ASSERT_TRUE(phone.queueIn(get, 1));
  for (int i = 0; i < 400 && (usb.ends == 0 || ble.ends == 0); i++) {
    loop();
    tally(out, sim_frame_recv(out, sizeof(out)), usb);
    tally(out, (int)phone.takeOut(out, sizeof(out)), ble);
  }
  interface_manager.removeInterface(&phone);
  EXPECT_EQ(usb.starts, 1);
  EXPECT_EQ(usb.contacts, all) << "USB's list";
  EXPECT_EQ(usb.ends, 1) << "USB's list never ended";
  EXPECT_EQ(ble.starts, 1);
  EXPECT_EQ(ble.contacts, all) << "the phone's list";
  EXPECT_EQ(ble.ends, 1);
  EXPECT_EQ(usb.errors + ble.errors, 0);
  for (int i = 0; i < 30; i++) removeContact((uint8_t)(0x60 + i));
}

TEST(Contacts, AListWhoseLinkWentAwayStops) {
  for (int i = 0; i < 30; i++) {
    char nm[16];
    snprintf(nm, sizeof(nm), "gone %d", i);
    ASSERT_EQ(addContact((uint8_t)(0x90 + i), nm), RESP_OK);
  }
  SimSerialInterface phone;
  ASSERT_TRUE(interface_manager.addInterface(InterfaceType::Bluetooth, &phone));
  static uint8_t out[65536];
  Listing usb, ble;
  const uint8_t get[] = { 4 };
  ASSERT_TRUE(phone.queueIn(get, 1));
  for (int i = 0; i < 4; i++) { loop(); tally(out, (int)phone.takeOut(out, sizeof(out)), ble); tally(out, sim_frame_recv(out, sizeof(out)), usb); }
  ASSERT_GT(ble.contacts, 0);
  ASSERT_EQ(ble.ends, 0) << "the phone's list should still be on its way";
  interface_manager.removeInterface(&phone);   // Bluetooth turned off mid-list
  for (int i = 0; i < 200; i++) { loop(); tally(out, sim_frame_recv(out, sizeof(out)), usb); }
  EXPECT_EQ(usb.starts + usb.contacts + usb.ends, 0) << "the phone's list went out on USB";
  // and USB's own list still works
  ASSERT_TRUE(sim_frame_send(get, 1));
  for (int i = 0; i < 400 && usb.ends == 0; i++) { loop(); tally(out, sim_frame_recv(out, sizeof(out)), usb); }
  EXPECT_EQ(usb.ends, 1);
  EXPECT_EQ(usb.errors, 0);
  for (int i = 0; i < 30; i++) removeContact((uint8_t)(0x90 + i));
}

TEST(Contacts, AskedAgainWhileOnItsWayIsBusy) {
  ASSERT_EQ(addContact(0x5A, "busy one"), RESP_OK);
  ASSERT_EQ(addContact(0x5B, "busy two"), RESP_OK);
  static uint8_t out[65536];
  Listing usb;
  const uint8_t get[] = { 4 };
  ASSERT_TRUE(sim_frame_send(get, 1));
  loop();
  tally(out, sim_frame_recv(out, sizeof(out)), usb);
  ASSERT_TRUE(sim_frame_send(get, 1));   // the same link again, before its list ended
  for (int i = 0; i < 400 && usb.ends == 0; i++) { loop(); tally(out, sim_frame_recv(out, sizeof(out)), usb); }
  EXPECT_EQ(usb.starts, 1);
  EXPECT_EQ(usb.errors, 1) << "ERR_CODE_BAD_STATE for the second ask";
  EXPECT_EQ(usb.ends, 1);
  removeContact(0x5A);
  removeContact(0x5B);
}

FIRMWARE_TEST_MAIN()
