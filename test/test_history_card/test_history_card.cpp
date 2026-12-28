// The L2's messages on the SD card (ui-lvgl/HistoryStore.h), one file a
// conversation: kept across a restart, a conversation deleted. The card is a
// folder here (SD_ROOT); the mesh and the clock are stand-ins.
#include <gtest/gtest.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#define SD_ROOT ".pio/history_card_test"
#define MAX_GROUP_CHANNELS 8
#define HIST_ARCHIVE
#include <helpers/BaseChatMesh.h>   // MAX_TEXT_LEN, ContactInfo, ChannelDetails

// ContactInfo holds a mesh::Identity; its constructor is in src/Identity.cpp,
// which needs the Ed25519 library the native build hasn't got. The same body.
mesh::Identity::Identity() { memset(pub_key, 0, sizeof(pub_key)); }

namespace {
struct FakeClock {
  uint32_t now = 1800000000;
  uint32_t getCurrentTime() const { return now; }
};
struct FakeMesh {
  struct { uint8_t pub_key[PUB_KEY_SIZE]; } self_id{};
  ChannelDetails channels[MAX_GROUP_CHANNELS]{};
  bool getChannel(int idx, ChannelDetails& out) {
    if (idx < 0 || idx >= MAX_GROUP_CHANNELS) return false;
    out = channels[idx];
    return true;
  }
  int getNumContacts() const { return 0; }
  bool getContactByIdx(uint32_t, ContactInfo&) { return false; }
  bool resetContactPath(const uint8_t*) { return false; }
  int sendMessage(const ContactInfo&, uint32_t, uint8_t, const char*, uint32_t&, uint32_t&) { return 0; }
};
bool g_card = true;
}  // namespace
static FakeClock rtc_clock;
static FakeMesh the_mesh;
namespace lvport { static bool mountStorage() { return g_card; } }

#include "../../examples/companion_radio/ui-core/MessageHistory.h"
#include "../../examples/companion_radio/ui-lvgl/CardFile.h"
#include "../../examples/companion_radio/ui-lvgl/HistoryStore.h"

using histstore::SdArchive;

namespace {
const uint8_t KEY_A[PUB_KEY_SIZE] = { 0xA1, 0xA2, 0xA3, 0xA4 };
const uint8_t KEY_B[PUB_KEY_SIZE] = { 0xB1, 0xB2, 0xB3, 0xB4 };
const std::string DIR_OF = SD_ROOT "/meshcore/history";

class CardHistory : public ::testing::Test {
protected:
  std::unique_ptr<MessageHistory> h;
  std::unique_ptr<histstore::SdArchive> card;
  std::unique_ptr<DmUnreadTable> unread;
  void SetUp() override {
    std::filesystem::remove_all(SD_ROOT);
    std::filesystem::create_directories(SD_ROOT);
    g_card = true;
    the_mesh = FakeMesh();
    channel(0, "Public", 0x11);
    channel(1, "#hike", 0x22);
    start();
  }
  void TearDown() override { std::filesystem::remove_all(SD_ROOT); }
  static void channel(int i, const char* name, uint8_t secret) {
    strcpy(the_mesh.channels[i].name, name);
    memset(the_mesh.channels[i].channel.secret, secret, sizeof(the_mesh.channels[i].channel.secret));
  }
  void start() {
    h.reset(new MessageHistory());
    card.reset(new histstore::SdArchive());
    unread.reset(new DmUnreadTable());
    card->restore(*h, *unread);
    h->setArchive(card.get());
  }
  void dm(const uint8_t* key, const char* text) { h->addDMMsg(key, false, text, ++rtc_clock.now); }
  // The conversation as the card has it, oldest first.
  std::vector<std::string> dms(const uint8_t* key) {
    std::vector<DmHistEntry> e(200);
    char path[64];
    int total = 0;
    SdArchive::dmPath(key, path, sizeof(path));
    const int n = card->window(path, 0, 200, e.data(), &total);
    std::vector<std::string> out;
    for (int i = 0; i < n; i++) out.push_back(e[i].text);
    return out;
  }
  // `ms` on, then passes of the loop: whether anything went from the card.
  bool sweep(uint32_t days, uint32_t ms = SdArchive::SWEEP_EVERY_MS, int passes = 20) {
    bool any = card->loop(*h, days);   // the setting seen
    g_mock_millis += ms;
    for (int i = 0; i < passes; i++) if (card->loop(*h, days)) any = true;
    return any;
  }
  static bool holds(const std::string& text) {
    for (const auto& e : std::filesystem::directory_iterator(DIR_OF)) {
      std::ifstream f(e.path(), std::ios::binary);
      const std::string all((std::istreambuf_iterator<char>(f)), {});
      if (all.find(text) != std::string::npos) return true;
    }
    return false;
  }
  static int files() {
    int n = 0;
    for (const auto& e : std::filesystem::directory_iterator(DIR_OF)) { (void)e; n++; }
    return n;
  }
};
}  // namespace

TEST_F(CardHistory, ADeletedConversationTakesItsFile) {
  dm(KEY_A, "a");
  dm(KEY_B, "b");
  h->addChannelMsg(0, "pub", true, rtc_clock.now);
  h->addChannelMsg(1, "hike", true, rtc_clock.now);
  start();
  ASSERT_EQ(4, files());
  // One set aside as unreadable goes with it.
  std::filesystem::copy_file(DIR_OF + "/d_a1a2a3a4.bin", DIR_OF + "/d_a1a2a3a4.bin.bad");
  EXPECT_TRUE(h->deleteDms(KEY_A));
  EXPECT_TRUE(h->deleteChannelMsgs(1));
  EXPECT_EQ(2, files());
  start();
  EXPECT_EQ(0, h->dmHistCountForContact(KEY_A));
  EXPECT_EQ(1, h->dmHistCountForContact(KEY_B));
  EXPECT_EQ(1, h->histCountForChannel(0));
  EXPECT_EQ(0, h->histCountForChannel(1));
  EXPECT_TRUE(h->deleteDms(KEY_A)) << "nothing there: done";
  dm(KEY_A, "again");
  start();
  EXPECT_EQ(1, h->dmHistCountForContact(KEY_A));
}

// ── Delete after ───────────────────────────────────────────────────────────

TEST_F(CardHistory, OldMessagesGoFromTheCardAndTheRing) {
  dm(KEY_A, "old 1");
  dm(KEY_A, "old 2");
  dm(KEY_B, "all old");
  h->addChannelMsg(0, "old post", true, rtc_clock.now);
  rtc_clock.now += 8 * 86400;
  dm(KEY_A, "new");
  h->addChannelMsg(1, "new post", true, rtc_clock.now);
  ASSERT_EQ(4, files());

  EXPECT_FALSE(sweep(0));                       // Never
  EXPECT_EQ(2 + 1, h->chHistCount() + h->dmHistCountForContact(KEY_B));
  EXPECT_FALSE(sweep(7, SdArchive::SWEEP_DELAY_MS - 1));   // just set: not at once
  EXPECT_EQ(3, h->dmHistCountForContact(KEY_A));
  EXPECT_TRUE(sweep(7));
  EXPECT_EQ(2, files());                        // a file goes with its last message
  EXPECT_EQ((std::vector<std::string>{"new"}), dms(KEY_A));
  EXPECT_EQ(1, h->dmHistCount());
  EXPECT_EQ(1, h->chHistCount());
  EXPECT_FALSE(holds("old"));                   // the text too, not only the count
  EXPECT_TRUE(holds("new post"));

  // Going on in the same file, and what comes back after a restart.
  dm(KEY_A, "newer");
  start();
  EXPECT_EQ((std::vector<std::string>{"new", "newer"}), dms(KEY_A));
  EXPECT_EQ(2, h->dmHistCount());
  EXPECT_EQ(1, h->chHistCount());
}

TEST_F(CardHistory, AFullRingFileLosesItsOldestAcrossTheWrap) {
  card->setKeep(100);
  for (int i = 0; i < 130; i++) {
    dm(KEY_A, ("m" + std::to_string(i)).c_str());
    rtc_clock.now += 3600;
  }
  // 100 kept, m30..m129, an hour apart: the last 72 are within 3 days.
  EXPECT_TRUE(sweep(3));
  const auto left = dms(KEY_A);
  ASSERT_EQ(71u, left.size());   // each came a second after the hour
  EXPECT_EQ("m59", left.front());
  EXPECT_EQ("m129", left.back());
  // A delivery mark still finds its record.
  uint8_t key[PUB_KEY_SIZE] = { 0xA1, 0xA2, 0xA3, 0xA4 };
  h->storeDMMsg(key, true, "sent", 77, 60000, rtc_clock.now);
  h->markDmDelivered(77);
  std::vector<DmHistEntry> e(100);
  int total = 0;
  char path[64];
  SdArchive::dmPath(KEY_A, path, sizeof(path));
  ASSERT_EQ(1, card->window(path, 0, 1, e.data(), &total));
  EXPECT_EQ(72, total);
  EXPECT_EQ(ACK_OK, e[0].ack_status);
}

TEST_F(CardHistory, AWrongClockDeletesNothing) {
  dm(KEY_A, "kept");
  const uint32_t was = rtc_clock.now;
  rtc_clock.now = 1000;   // not set
  EXPECT_FALSE(sweep(7));
  rtc_clock.now = was - 100;   // behind the newest message
  EXPECT_FALSE(sweep(7));
  EXPECT_EQ((std::vector<std::string>{"kept"}), dms(KEY_A));
  EXPECT_EQ(1, h->dmHistCount());
}

TEST_F(CardHistory, ACardTakenOutOnTheWayIsLeftAlone) {
  dm(KEY_A, "old");
  dm(KEY_B, "old");
  rtc_clock.now += 30 * 86400;
  sweep(7, SdArchive::SWEEP_DELAY_MS, 2);   // the list made, one file done
  std::filesystem::remove_all(DIR_OF);
  EXPECT_FALSE(sweep(7, 0));
  EXPECT_EQ(0, h->dmHistCount());
}

TEST_F(CardHistory, WithoutACardTheRingsAreAllThereIs) {
  g_card = false;
  start();
  dm(KEY_A, "a");
  EXPECT_TRUE(h->deleteDms(KEY_A));
  EXPECT_EQ(0, h->dmHistCountForContact(KEY_A));
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}

// ── What's unread (UnreadKeep.h) ───────────────────────────────────────────

TEST_F(CardHistory, StaysUnreadAcrossARestart) {
  h->addChannelMsg(1, "a: 1", false, ++rtc_clock.now);
  h->addChannelMsg(1, "a: 2", false, ++rtc_clock.now);
  unread->onIncoming(KEY_A);
  dm(KEY_A, "x");
  unread->onRoomPost(1);
  g_mock_millis += SdArchive::UNREAD_DELAY_MS;
  card->saveUnread(*h, *unread);
  start();   // the power cut
  EXPECT_EQ(2, h->chUnread(1));
  EXPECT_EQ(1, unread->get(*h, KEY_A));
  EXPECT_EQ(1, unread->rooms());

  h->setChUnread(1, 0);
  unread->clear(KEY_A);
  unread->clearRooms();
  card->saveUnread(*h, *unread, true);   // a shutdown doesn't wait
  start();
  EXPECT_EQ(0, h->chUnread(1));
  EXPECT_EQ(0, unread->get(*h, KEY_A));
  EXPECT_EQ(0, unread->rooms());
}

TEST_F(CardHistory, EveryConversationsCountFits) {
  for (int i = 0; i < MAX_GROUP_CHANNELS; i++) {
    channel(i, "ch", 0x20 + i);
    h->addChannelMsg(i, "a: 1", false, ++rtc_clock.now);
  }
  uint8_t key[PUB_KEY_SIZE] = {};
  for (int i = 0; i < DmUnreadTable::SIZE; i++) {
    key[0] = i + 1;
    unread->onIncoming(key);
    dm(key, "x");
  }
  unread->onRoomPost(1);
  card->saveUnread(*h, *unread, true);
  start();
  EXPECT_EQ(MAX_GROUP_CHANNELS, h->getTotalChannelUnread());
  EXPECT_EQ(+DmUnreadTable::SIZE, unread->total(*h));
  EXPECT_EQ(1, unread->rooms());
}

TEST_F(CardHistory, TheHistoryDeletedTakesTheCounts) {
  h->addChannelMsg(0, "a: 1", false, ++rtc_clock.now);
  card->saveUnread(*h, *unread, true);
  ASSERT_EQ(2, files());
  card->clearAll();
  EXPECT_EQ(0, files());
}
