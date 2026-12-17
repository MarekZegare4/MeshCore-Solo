#include "../firmware/Harness.h"

#include "MyMesh.h"
#include <fstream>

// The advert blobs (DataStore::putBlobByKey / getBlobByKey) on the whole
// firmware (test/firmware/Harness.h), its files in .pio/sim_test_data: a ring
// of MAX_BLOBRECS (20 in the sim) kept 10 to a file, /adv_blobs_<k> (RecordFiles.h);
// a key's record replaced in place, the oldest taken once the ring is full;
// an older firmware's /adv_blobs (one file of them all) moved to the files.

using namespace fw;
namespace fsys = std::filesystem;

extern MyMesh the_mesh;

// DataStore.cpp's record, as the files hold it
struct BlobRec {
  uint32_t timestamp;
  uint8_t  key[7];
  uint8_t  len;
  uint8_t  data[2 + 32 + PUB_KEY_SIZE + 4 + SIGNATURE_SIZE + MAX_ADVERT_DATA_SIZE];
};
static const int RING = 20, PER_FILE = 10;

static std::string file(int k) { return std::string(DATA) + "/adv_blobs_" + std::to_string(k); }
static std::string legacy() { return std::string(DATA) + "/adv_blobs"; }
static uintmax_t sizeOf(const std::string& p) { return fsys::exists(p) ? fsys::file_size(p) : 0; }

static void clearBlobs() {
  for (int k = 0; k < 16; k++) { fsys::remove(file(k)); fsys::remove(file(k) + ".tmp"); }
  fsys::remove(legacy());
  fsys::remove(legacy() + ".tmp");
  fsys::remove(legacy() + ".mv");
  the_mesh.getDataStore()->forgetBlobIndex();   // its files went behind its back
}

static void keyOf(int i, uint8_t* key) {
  for (int b = 0; b < PUB_KEY_SIZE; b++) key[b] = (uint8_t)(i * 13 + b + 1);
}
static int packetOf(int i, uint8_t* p, int extra = 0) {
  const int len = PUB_KEY_SIZE + 4 + SIGNATURE_SIZE + (i % 20);
  for (int b = 0; b < len; b++) p[b] = (uint8_t)(i + b + extra);
  return len;
}

static bool put(int i, int extra = 0) {
  uint8_t key[PUB_KEY_SIZE], p[255];
  keyOf(i, key);
  const int len = packetOf(i, p, extra);
  return the_mesh.getDataStore()->putBlobByKey(key, PUB_KEY_SIZE, p, (uint8_t)len);
}
// The blob of contact i: as put (with `extra`), or not there.
static bool has(int i, int extra = 0) {
  uint8_t key[PUB_KEY_SIZE], want[255], got[255];
  keyOf(i, key);
  const int len = packetOf(i, want, extra);
  const int n = the_mesh.getDataStore()->getBlobByKey(key, PUB_KEY_SIZE, got);
  return n == len && memcmp(got, want, len) == 0;
}

TEST(Blobs, TenToAFile) {
  clearBlobs();
  for (int i = 0; i < 15; i++) ASSERT_TRUE(put(i));
  EXPECT_EQ(sizeOf(file(0)), 10u * sizeof(BlobRec));
  EXPECT_EQ(sizeOf(file(1)), 5u * sizeof(BlobRec));
  EXPECT_FALSE(fsys::exists(file(2)));
  EXPECT_FALSE(fsys::exists(legacy()));
  for (int i = 0; i < 15; i++) EXPECT_TRUE(has(i)) << i;
  EXPECT_FALSE(has(99));
}

TEST(Blobs, AKeysRecordIsReplaced) {
  clearBlobs();
  for (int i = 0; i < 12; i++) ASSERT_TRUE(put(i));
  ASSERT_TRUE(put(3, 7));
  EXPECT_TRUE(has(3, 7));
  EXPECT_FALSE(has(3));
  EXPECT_EQ(sizeOf(file(0)) + sizeOf(file(1)), 12u * sizeof(BlobRec));
}

TEST(Blobs, AFullRingTakesTheOldest) {
  clearBlobs();
  for (int i = 0; i < RING; i++) { ASSERT_TRUE(put(i)); pass(1100, 1100); }
  for (int i = RING; i < RING + 3; i++) { ASSERT_TRUE(put(i)); pass(1100, 1100); }
  EXPECT_EQ(sizeOf(file(0)) + sizeOf(file(1)), (uintmax_t)RING * sizeof(BlobRec));
  EXPECT_FALSE(fsys::exists(file(2)));
  for (int i = 0; i < 3; i++) EXPECT_FALSE(has(i)) << "the oldest, " << i;
  for (int i = 3; i < RING + 3; i++) EXPECT_TRUE(has(i)) << i;
}

// The ring's index (DataStore.cpp's BlobIndex) is read off the files at its
// first use and kept by the puts: a restart (the index read again) finds the
// same ring, and takes the same oldest next.
TEST(Blobs, TheIndexKeepsToTheFiles) {
  clearBlobs();
  for (int i = 0; i < RING; i++) { ASSERT_TRUE(put(i)); pass(1100, 1100); }
  ASSERT_TRUE(put(4, 9));   // replaced: now the newest
  pass(1100, 1100);
  the_mesh.getDataStore()->forgetBlobIndex();   // as a restart
  for (int i = 0; i < RING; i++) EXPECT_TRUE(i == 4 ? has(4, 9) : has(i)) << i;
  ASSERT_TRUE(put(RING));   // takes the oldest, 0
  pass(1100, 1100);
  ASSERT_TRUE(put(RING + 1));   // then 1 (4 is newer now)
  the_mesh.getDataStore()->forgetBlobIndex();
  EXPECT_FALSE(has(0));
  EXPECT_FALSE(has(1));
  EXPECT_TRUE(has(4, 9));
  EXPECT_TRUE(has(RING));
  EXPECT_TRUE(has(RING + 1));
  for (int i = 2; i < RING; i++) if (i != 4) EXPECT_TRUE(has(i)) << i;
  EXPECT_EQ(sizeOf(file(0)) + sizeOf(file(1)), (uintmax_t)RING * sizeof(BlobRec));
}

TEST(Blobs, AnOlderFirmwaresFileIsMoved) {
  clearBlobs();
  // /adv_blobs as an older firmware left it: the ring pre-allocated, zeroes
  // past the blobs it held
  {
    std::ofstream out(legacy(), std::ios::binary);
    for (int i = 0; i < RING; i++) {
      BlobRec r;
      memset(&r, 0, sizeof(r));
      if (i < 13) {
        uint8_t key[PUB_KEY_SIZE];
        keyOf(i, key);
        memcpy(r.key, key, sizeof(r.key));
        r.len = (uint8_t)packetOf(i, r.data);
        r.timestamp = 1000 + i;
      }
      out.write((const char*)&r, sizeof(r));
    }
  }
  for (int i = 0; i < 13; i++) EXPECT_TRUE(has(i)) << "read from /adv_blobs, " << i;
  ASSERT_TRUE(put(50));   // moves it first
  EXPECT_FALSE(fsys::exists(legacy()));
  EXPECT_FALSE(fsys::exists(legacy() + ".mv"));
  EXPECT_EQ(sizeOf(file(0)) + sizeOf(file(1)), (uintmax_t)RING * sizeof(BlobRec));
  for (int i = 0; i < 13; i++) EXPECT_TRUE(has(i)) << i;
  EXPECT_TRUE(has(50));
  clearBlobs();
}

FIRMWARE_TEST_MAIN()

// A record goes into its file as the file is (RecordFiles::write on
// littlefs): the others kept, and a temp file a save's cut left beside it
// removed, the file being the one kept.
TEST(Blobs, ARecordIsWrittenIntoItsFile) {
  clearBlobs();
  for (int i = 0; i < 15; i++) ASSERT_TRUE(put(i));
  { std::ofstream t(file(0) + ".tmp", std::ios::binary); t << "cut short"; }
  ASSERT_TRUE(put(4, 9));
  EXPECT_FALSE(fsys::exists(file(0) + ".tmp"));
  EXPECT_EQ(sizeOf(file(0)), 10u * sizeof(BlobRec));
  EXPECT_TRUE(has(4, 9));
  for (int i = 0; i < 15; i++) if (i != 4) EXPECT_TRUE(has(i)) << i;
  ASSERT_TRUE(put(15));   // file 1 grows by one
  EXPECT_EQ(sizeOf(file(1)), 6u * sizeof(BlobRec));
  the_mesh.getDataStore()->forgetBlobIndex();   // read back from the files
  EXPECT_TRUE(has(4, 9));
  EXPECT_TRUE(has(15));
}
