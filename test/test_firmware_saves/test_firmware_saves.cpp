#include "../firmware/Harness.h"

#include <memory>

#include "MyMesh.h"

// Saves that go wrong, on the whole firmware: the flash full (SimFault::full(),
// littlefs's way of saying so), the power gone at any step of a save
// (SimFault::powerFor()), on a filesystem that renames over a file (littlefs)
// and on one that doesn't (SPIFFS). What was saved before is there after, or
// what was being saved: never neither.

using namespace fw;
namespace fsys = std::filesystem;

extern MyMesh the_mesh;

static DataStore& ds() { return *the_mesh.getDataStore(); }
static std::string disk(const char* p) { return std::string(DATA) + p; }

struct Saves : ::testing::Test {
  void TearDown() override { SimFault::reset(); SimFS::spiffsLike() = false; }
};

static mesh::LocalIdentity identityOf(uint8_t seed) {
  uint8_t raw[96];   // the public key and the private one, as saved
  for (int i = 0; i < 96; i++) raw[i] = (uint8_t)(seed + i);
  mesh::LocalIdentity id;
  id.readFrom(raw, sizeof(raw));
  return id;
}
static ScopeList scopesOf(const char* name) {
  ScopeList l;
  l.count = 1;
  l.default_idx = 1;
  snprintf(l.entries[0].name, sizeof(l.entries[0].name), "%s", name);
  memset(l.entries[0].key, 7, sizeof(l.entries[0].key));
  return l;
}
struct Channels : DataStoreHost {
  std::string name, loaded;
  bool onContactLoaded(const ContactInfo&) override { return true; }
  bool getContactForSave(uint32_t, ContactInfo&) override { return false; }
  bool onChannelLoaded(uint8_t, const ChannelDetails& c) override { loaded = c.name; return true; }
  bool getChannelForSave(uint8_t i, ChannelDetails& c) override {
    if (i) return false;
    memset(&c, 0, sizeof(c));
    snprintf(c.name, sizeof(c.name), "%s", name.c_str());
    c.channel.secret[0] = 1;
    return true;
  }
};
struct Contacts : DataStoreHost {
  std::string name, loaded;
  bool onContactLoaded(const ContactInfo& c) override { loaded = c.name; return true; }
  bool getContactForSave(uint32_t i, ContactInfo& c) override {
    if (i) return false;
    memset(&c, 0, sizeof(c));
    c.type = ADV_CHAT;
    snprintf(c.name, sizeof(c.name), "%s", name.c_str());
    return true;
  }
  bool onChannelLoaded(uint8_t, const ChannelDetails&) override { return true; }
  bool getChannelForSave(uint8_t, ChannelDetails&) override { return false; }
};

// Each kind of file: "a" or "b" saved, and which of them it reads back as
// ("" for neither).
struct Kind {
  const char* what;
  void (*save)(char which);
  std::string (*load)();
};
static const uint8_t ROOM_KEY[32] = { 0xA1, 0xB2, 0xC3, 0xD4 };
static const Kind KINDS[] = {
  { "identity", [](char w) { ds().saveMainIdentity(identityOf(w)); },
    []() -> std::string {
      mesh::LocalIdentity id;
      if (!ds().loadMainIdentity(id)) return "";
      for (char w : { 'a', 'b' }) if (!memcmp(id.pub_key, identityOf(w).pub_key, 32)) return std::string(1, w);
      return "torn";
    } },
  { "room password", [](char w) { the_mesh.saveRoomPassword(ROOM_KEY, std::string(1, w).c_str()); },
    []() -> std::string { char pw[16] = ""; return the_mesh.getRoomPassword(ROOM_KEY, pw, sizeof(pw)) ? pw : ""; } },
  { "scopes", [](char w) { ds().saveScopeList(scopesOf(std::string(1, w).c_str())); },
    []() -> std::string {
      ScopeList l;
      std::unique_ptr<NodePrefs> none(new NodePrefs());
      ds().loadScopeList(l, *none);
      return l.count ? l.entries[0].name : "";
    } },
  { "channels", [](char w) { Channels h; h.name = w; ds().saveChannels(&h); },
    []() -> std::string { Channels h; ds().loadChannels(&h); return h.loaded; } },
  { "contacts", [](char w) { Contacts h; h.name = w; ds().saveContacts(&h); },
    []() -> std::string { Contacts h; ds().loadContacts(&h); return h.loaded; } },
};

TEST_F(Saves, AFullFlashKeepsWhatWasSaved) {
  for (const Kind& k : KINDS) {
    k.save('a');
    ASSERT_EQ(k.load(), "a") << k.what;
    SimFault::full() = true;
    k.save('b');
    SimFault::reset();
    EXPECT_EQ(k.load(), "a") << k.what;
    k.save('b');
    EXPECT_EQ(k.load(), "b") << k.what << " after there was room again";
  }
}

// The flash fills part of the way: what was written stays on it, whole blocks
// of it, so only the refused write tells that the file is short.
TEST_F(Saves, AFlashFullHalfWayKeepsWhatWasSaved) {
  for (const Kind& k : KINDS) {
    for (int room : { 0, 1, 40, 100 }) {
      k.save('a');
      ASSERT_EQ(k.load(), "a") << k.what;
      SimFault::room() = room;
      k.save('b');
      const bool all = SimFault::room() > 0;   // it needed less than that
      SimFault::reset();
      const std::string got = k.load();
      EXPECT_TRUE(got == "a" || (all && got == "b")) << k.what << " with room for " << room << ": \"" << got << "\"";
    }
  }
  ASSERT_EQ(cli("set tx 10"), "OK");
  const std::string was = readFile("/prefs.json");
  for (int room : { 0, 256, 1024, (int)was.size() - 1 }) {
    SimFault::room() = room;
    EXPECT_TRUE(startsWith(cli("set tx 12"), "Error")) << room;
    SimFault::reset();
    EXPECT_EQ(readFile("/prefs.json"), was) << room;
  }
  EXPECT_EQ(cli("set tx 10"), "OK");
}

TEST_F(Saves, APowerCutLeavesTheOldOrTheNew) {
  for (bool spiffs : { false, true }) {
    SimFS::spiffsLike() = spiffs;
    for (const Kind& k : KINDS) {
      for (int step = 0; step < 12; step++) {
        k.save('a');
        ASSERT_EQ(k.load(), "a") << k.what;
        SimFault::powerFor() = step;
        k.save('b');
        SimFault::reset();
        const std::string got = k.load();
        EXPECT_TRUE(got == "a" || got == "b") << k.what << ", power gone after step " << step
                                              << (spiffs ? ", SPIFFS" : ", littlefs") << ": \"" << got << "\"";
      }
    }
  }
}

TEST_F(Saves, WaypointsOnAFullFlash) {
  ASSERT_EQ(cli("set wpt.1 50.061,19.937 Camp"), "OK");
  const std::string was = readFile("/waypoints");
  ASSERT_FALSE(was.empty());
  SimFault::full() = true;
  cli("set wpt.1 50.061,19.937 Tent");
  SimFault::reset();
  EXPECT_EQ(readFile("/waypoints"), was);
  cli("set wpt.1");
}

// A save the flash had no room for: the console says so, and it's tried again.
TEST_F(Saves, ASettingNotSavedIsSaidAndTriedAgain) {
  ASSERT_EQ(cli("set tx 10"), "OK");
  const std::string was = readFile("/prefs.json");
  SimFault::full() = true;
  EXPECT_TRUE(startsWith(cli("set tx 11"), "Error"));
  cli("batch on");
  cli("set tx 12");
  EXPECT_TRUE(startsWith(cli("batch off"), "Error"));
  EXPECT_EQ(readFile("/prefs.json"), was);
  SimFault::reset();
  pass(120000, 1000);
  EXPECT_NE(readFile("/prefs.json"), was) << "never tried again";
}

TEST_F(Saves, ContactsNotSavedAreTriedAgain) {
  ASSERT_EQ(addContact(0x77, "First"), RESP_OK);
  pass(60000, 1000);
  const std::string was = readFile("/contacts3_0");
  SimFault::full() = true;
  ASSERT_EQ(addContact(0x78, "Second"), RESP_OK);
  pass(60000, 1000);
  SimFault::reset();
  EXPECT_EQ(readFile("/contacts3_0"), was);
  pass(180000, 1000);
  EXPECT_NE(readFile("/contacts3_0").find("Second"), std::string::npos) << "never tried again";
  removeContact(0x77);
  removeContact(0x78);
  pass(60000, 1000);
}

// A key put in while a contact's change still waits to be saved.
TEST_F(Saves, ANewKeyKeepsContactsNotYetSaved) {
  ASSERT_EQ(addContact(0x79, "Fresh"), RESP_OK);
  Frame f{ 24 };   // CMD_IMPORT_PRIVATE_KEY
  uint8_t prv[96];
  the_mesh.self_id.writeTo(prv, 64);
  f.insert(f.end(), prv, prv + 64);
  ASSERT_EQ(readFile("/contacts3_0").find("Fresh"), std::string::npos) << "saved already, nothing to lose";
  ASSERT_EQ(ask(f).at(0), RESP_OK);
  EXPECT_TRUE(contact(0x79).found);
  removeContact(0x79);
}

// An older firmware's settings stay until the new file is written.
TEST_F(Saves, OldSettingsStayTillTheNewOnesAreSaved) {
  const std::string now = readFile("/prefs.json");
  fsys::remove(disk("/prefs.json"));
  std::ofstream(disk("/new_prefs"), std::ios::binary) << std::string(600, '\0');
  std::unique_ptr<NodePrefs> p(new NodePrefs());
  double lat = 0, lon = 0;
  SimFault::full() = true;
  ds().loadPrefs(*p, lat, lon);
  EXPECT_TRUE(fsys::exists(disk("/new_prefs")));
  SimFault::reset();
  ds().loadPrefs(*p, lat, lon);
  EXPECT_FALSE(fsys::exists(disk("/new_prefs")));
  EXPECT_TRUE(fsys::exists(disk("/prefs.json")));
  std::ofstream(disk("/prefs.json"), std::ios::binary) << now;
}

// The contacts and channels moved to the second flash (a board that got one):
// what doesn't get there whole stays where it was.
TEST_F(Saves, AMoveToTheSecondFlashLosesNothing) {
  const std::string root = std::string(DATA) + "_two";
  fsys::remove_all(root);
  fsys::create_directories(root + "/a");
  fsys::create_directories(root + "/b");
  const std::string was(3000, 'c');
  std::ofstream(root + "/a/contacts3", std::ios::binary) << was;
  SimFS a((root + "/a").c_str()), b((root + "/b").c_str());
  auto kept = [&] {
    for (const char* d : { "/a", "/b" })
      for (const auto& e : fsys::directory_iterator(root + d)) {
        std::ifstream f(e.path(), std::ios::binary);
        if (std::string(std::istreambuf_iterator<char>(f), {}) == was) return true;
      }
    return false;
  };
  for (int step = 0; step < 8; step++) {
    SimFault::powerFor() = step;
    { DataStore two(a, b, rtc_clock); two.migrateToSecondaryFS(); }
    SimFault::reset();
    EXPECT_TRUE(kept()) << "power gone after step " << step;
  }
  SimFault::full() = true;
  { DataStore two(a, b, rtc_clock); two.migrateToSecondaryFS(); }
  SimFault::reset();
  EXPECT_TRUE(kept()) << "the second flash full";
}

// The channels of a firmware from before /channels3: in their order, the
// empty ones left out, and written the new way.
TEST_F(Saves, ChannelsOfTheOldLayoutAreRead) {
  const std::string now = readFile("/channels3");
  fsys::remove(disk("/channels3"));
  std::string old;
  for (const char* name : { "One", "", "Two" }) {
    std::string rec(4 + 32 + 32, '\0');
    rec.replace(4, strlen(name), name);
    if (*name) rec[36] = 9;
    old += rec;
  }
  std::ofstream(disk("/channels2"), std::ios::binary) << old << "cut";
  struct Host : DataStoreHost {
    std::vector<ChannelDetails> got;
    bool onContactLoaded(const ContactInfo&) override { return true; }
    bool getContactForSave(uint32_t, ContactInfo&) override { return false; }
    bool onChannelLoaded(uint8_t i, const ChannelDetails& c) override {
      if (got.size() <= i) got.resize(i + 1);
      got[i] = c;
      return true;
    }
    bool getChannelForSave(uint8_t i, ChannelDetails& c) override { if (i >= got.size()) return false; c = got[i]; return true; }
  } host, again;
  EXPECT_TRUE(ds().loadChannels(&host));
  fsys::remove(disk("/channels2"));
  EXPECT_TRUE(ds().loadChannels(&again));   // from /channels3 now
  for (const Host* h : { &host, &again }) {
    ASSERT_EQ(h->got.size(), 2u);
    EXPECT_STREQ(h->got[0].name, "One");
    EXPECT_STREQ(h->got[1].name, "Two");
  }
  std::ofstream(disk("/channels3"), std::ios::binary) << now;
}

// The one scope of a firmware from before the list: its first entry, the
// default, with the key as it was. A damaged list: what of it is whole.
TEST_F(Saves, TheOneScopeBecomesTheListsFirst) {
  const std::string now = readFile("/scopes1");
  fsys::remove(disk("/scopes1"));
  std::unique_ptr<NodePrefs> p(new NodePrefs());
  ScopeList l;
  EXPECT_FALSE(ds().loadScopeList(l, *p)) << "none set: nothing to take over";
  EXPECT_EQ(l.count, 0);
  fsys::remove(disk("/scopes1"));
  strcpy(p->default_scope_name, "hills");
  memset(p->default_scope_key, 0x42, sizeof(p->default_scope_key));
  EXPECT_TRUE(ds().loadScopeList(l, *p));
  for (int pass = 0; pass < 2; pass++) {   // then read back from the file
    ASSERT_EQ(l.count, 1);
    EXPECT_EQ(l.default_idx, 1);
    EXPECT_STREQ(l.entries[0].name, "hills");
    EXPECT_EQ(memcmp(l.entries[0].key, p->default_scope_key, 16), 0);
    l = ScopeList();
    EXPECT_FALSE(ds().loadScopeList(l, *p)) << "taken over once";
  }

  std::string two = readFile("/scopes1");
  two[0] = 2; two[1] = 2;   // the default is the second, which isn't there whole
  std::ofstream(disk("/scopes1"), std::ios::binary) << two << "city";
  ds().loadScopeList(l, *p);
  EXPECT_EQ(l.count, 1);
  EXPECT_EQ(l.default_idx, 0);
  two[1] = (char)200;       // more than the list holds
  std::ofstream(disk("/scopes1"), std::ios::binary) << two;
  ds().loadScopeList(l, *p);
  EXPECT_EQ(l.count, 0);
  std::ofstream(disk("/scopes1"), std::ios::binary) << now;
}

FIRMWARE_TEST_MAIN()
