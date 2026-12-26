// The L2's messages on the SD card (ui-lvgl/HistoryStore.h), one file a
// conversation: kept across a restart, a conversation deleted. The card is a
// folder here (SD_ROOT); the mesh and the clock are stand-ins.
#include <gtest/gtest.h>

#include <cstring>
#include <filesystem>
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

namespace {
const uint8_t KEY_A[PUB_KEY_SIZE] = { 0xA1, 0xA2, 0xA3, 0xA4 };
const uint8_t KEY_B[PUB_KEY_SIZE] = { 0xB1, 0xB2, 0xB3, 0xB4 };
const std::string DIR_OF = SD_ROOT "/meshcore/history";

class CardHistory : public ::testing::Test {
protected:
  std::unique_ptr<MessageHistory> h;
  std::unique_ptr<histstore::SdArchive> card;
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
    card->restore(*h);
    h->setArchive(card.get());
  }
  void dm(const uint8_t* key, const char* text) { h->addDMMsg(key, false, text, ++rtc_clock.now); }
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
