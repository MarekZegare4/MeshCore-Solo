// littlefs 2's lfs_migrate() (lib_nrf52/Adafruit_LittleFS) on the nRF52 core's
// littlefs 1 InternalFS: every file comes over, and a v1 tail list closed into
// a loop (metadata torn by a power cut, upstream #3401) is refused instead of
// walked forever -- the check lfs.c's lfs1_mount() has and upstream's lacks.
#include <gtest/gtest.h>
#include <string.h>
#include <string>
#include "lfs.h"
#include "lfs1_image.h"
#include "../../lib_nrf52/InternalFileSytem/src/lfs_copy.h"

namespace {

const lfs_size_t BS = 128, BC = 224;   // the core's InternalFS
uint8_t img[BS * BC];

int rd(const lfs_config*, lfs_block_t b, lfs_off_t o, void* buf, lfs_size_t n) {
  memcpy(buf, img + b * BS + o, n);
  return 0;
}
int pr(const lfs_config*, lfs_block_t b, lfs_off_t o, const void* buf, lfs_size_t n) {
  const uint8_t* s = (const uint8_t*)buf;
  for (lfs_size_t i = 0; i < n; i++) img[b * BS + o + i] &= s[i];   // flash: bits only go 1 -> 0
  return 0;
}
int er(const lfs_config*, lfs_block_t b) {
  memset(img + b * BS, 0xFF, BS);
  return 0;
}
int sy(const lfs_config*) { return 0; }

// As lib_nrf52/InternalFileSytem configures the legacy area.
lfs_config config() {
  lfs_config c = {};
  c.read = rd; c.prog = pr; c.erase = er; c.sync = sy;
  c.read_size = 16; c.prog_size = 16;
  c.block_size = BS; c.block_count = BC;
  c.block_cycles = 512; c.cache_size = BS; c.lookahead_size = 32;
  return c;
}

void load() {
  memset(img, 0xFF, sizeof(img));
  memcpy(img, kLfs1Image, kLfs1ImageLen);
}

std::string readAll(lfs_t* lfs, const char* path) {
  lfs_file_t f;
  if (lfs_file_open(lfs, &f, path, LFS_O_RDONLY) < 0) return "<missing>";
  std::string s;
  char buf[64];
  lfs_ssize_t n;
  while ((n = lfs_file_read(lfs, &f, buf, sizeof(buf))) > 0) s.append(buf, n);
  lfs_file_close(lfs, &f);
  return s;
}

// A v1 directory block: rev, size (top bit: continues on its tail), tail
// pair, entries, then a CRC making the whole CRC to zero.
struct V1Dir { uint32_t rev, size, tail[2]; };
V1Dir v1head(lfs_block_t b) { V1Dir d; memcpy(&d, img + b * BS, sizeof(d)); return d; }
bool v1valid(lfs_block_t b) {
  V1Dir d = v1head(b);
  uint32_t size = d.size & 0x7FFFFFFF;
  return size >= sizeof(d) + 4 && size <= BS && lfs_crc(0xFFFFFFFF, img + b * BS, size) == 0;
}
// The current block of a pair: the valid one with the newer revision.
lfs_block_t v1current(const uint32_t pair[2]) {
  bool a = v1valid(pair[0]), b = v1valid(pair[1]);
  if (a && b) return (int32_t)(v1head(pair[0]).rev - v1head(pair[1]).rev) >= 0 ? pair[0] : pair[1];
  return a ? pair[0] : pair[1];
}

// A littlefs 1 filesystem with no files, as MeshCore's flasher's erase tool
// (oltaco/QSPIFlash-Formatter) leaves InternalFS: lfs_format() of the core's
// littlefs 1 on the same geometry, the blocks it wrote.
struct V1Block { lfs_block_t b; uint8_t bytes[64]; lfs_size_t len; };
const V1Block kLfs1Empty[] = {
  { 0, {0x02, 0x00, 0x00, 0x00, 0x34, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x2e,
     0x14, 0x00, 0x08, 0x03, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x80, 0x00, 0x00, 0x00, 0xe0, 0x00, 0x00,
     0x00, 0x01, 0x00, 0x01, 0x00, 0x6c, 0x69, 0x74, 0x74, 0x6c, 0x65, 0x66, 0x73, 0x79, 0x39, 0x0f, 0x05}, 52 },
  { 1, {0x01, 0x00, 0x00, 0x00, 0x34, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x2e,
     0x14, 0x00, 0x08, 0x03, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x80, 0x00, 0x00, 0x00, 0xe0, 0x00, 0x00,
     0x00, 0x01, 0x00, 0x01, 0x00, 0x6c, 0x69, 0x74, 0x74, 0x6c, 0x65, 0x66, 0x73, 0x1d, 0x0c, 0xdd, 0x43}, 52 },
  { 3, {0x01, 0x00, 0x00, 0x00, 0x14, 0x00, 0x00, 0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xcd,
     0xf3, 0x54, 0xf6}, 20 },
};

// The names in the root, "." and ".." left out; "..." after 8 (a walk with no end).
std::string rootNames(lfs_t* lfs) {
  lfs_dir_t d;
  lfs_info info;
  std::string s;
  if (lfs_dir_open(lfs, &d, "/") < 0) return "<not opened>";
  for (int i = 0; lfs_dir_read(lfs, &d, &info) > 0; i++) {
    if (i == 10) { s += "..."; break; }
    if (strcmp(info.name, ".") && strcmp(info.name, "..")) s += std::string("[") + info.name + "]";
  }
  lfs_dir_close(lfs, &d);
  return s;
}

}  // namespace

TEST(LfsMigrate, Lfs1InternalFsComesOverWhole) {
  load();
  lfs_config c = config();
  lfs_t lfs;
  ASSERT_EQ(lfs_migrate(&lfs, &c), LFS_ERR_OK);
  ASSERT_EQ(lfs_mount(&lfs, &c), LFS_ERR_OK);

  EXPECT_EQ(readAll(&lfs, "/_main.id").size(), 96u);
  EXPECT_EQ(readAll(&lfs, "/adafruit/bond_prph/AABBCCDDEEFF").size(), 110u);
  std::string prefs = readAll(&lfs, "/prefs.json");
  EXPECT_EQ(prefs.size(), 3600u);
  EXPECT_EQ(prefs.rfind("{\"name\":\"test node\",", 0), 0u);
  std::string trail = readAll(&lfs, "/trail");
  ASSERT_EQ(trail.size(), 1900u);
  bool same = true;
  for (size_t i = 0; i < trail.size(); i++) same = same && (uint8_t)trail[i] == (uint8_t)((i * 7) & 255);
  EXPECT_TRUE(same) << "the trail's bytes changed";
  EXPECT_EQ(readAll(&lfs, "/a/b/c/deep"), "deep file");
  lfs_info info;
  ASSERT_EQ(lfs_stat(&lfs, "/adafruit/bond_cntr", &info), LFS_ERR_OK);
  EXPECT_EQ(info.type, LFS_TYPE_DIR);

  // and it is a littlefs 2 one now, files written and read back
  lfs_file_t f;
  ASSERT_EQ(lfs_file_open(&lfs, &f, "/new", LFS_O_WRONLY | LFS_O_CREAT), LFS_ERR_OK);
  ASSERT_EQ(lfs_file_write(&lfs, &f, "abc", 3), 3);
  ASSERT_EQ(lfs_file_close(&lfs, &f), LFS_ERR_OK);
  lfs_unmount(&lfs);
  ASSERT_EQ(lfs_mount(&lfs, &c), LFS_ERR_OK);
  EXPECT_EQ(readAll(&lfs, "/new"), "abc");
  lfs_unmount(&lfs);
}

TEST(LfsMigrate, Lfs1TailListThatLoopsIsRefused) {
  load();
  // Walk the tail list from the superblock's pair to its last directory.
  uint32_t pair[2] = {0, 1}, root[2] = {0, 0};
  lfs_block_t last = 0;
  int hops = 0;
  for (;;) {
    last = v1current(pair);
    ASSERT_TRUE(v1valid(last)) << "fixture's tail list broken";
    V1Dir d = v1head(last);
    if (hops++ == 1) { root[0] = pair[0]; root[1] = pair[1]; }
    if (d.tail[0] == 0xFFFFFFFF && d.tail[1] == 0xFFFFFFFF) break;
    pair[0] = d.tail[0]; pair[1] = d.tail[1];
    ASSERT_LT(hops, 100);
  }
  ASSERT_GE(hops, 3) << "fixture needs a few directories";

  // The last directory's tail back at the root's pair, its CRC made good: a
  // loop that every v1 walk would follow forever.
  V1Dir d = v1head(last);
  uint32_t size = d.size & 0x7FFFFFFF;
  memcpy(img + last * BS + 8, root, sizeof(root));
  uint32_t crc = lfs_crc(0xFFFFFFFF, img + last * BS, size - 4);
  memcpy(img + last * BS + size - 4, &crc, 4);
  ASSERT_TRUE(v1valid(last));

  lfs_config c = config();
  lfs_t lfs;
  EXPECT_EQ(lfs_migrate(&lfs, &c), LFS_ERR_CORRUPT);
}

// Issue #85: the root of a migrated filesystem that had no files held a
// directory "/", itself: InternalFS's move (copy_tree()) went down it until
// the stack ran out, and the device restarted at every boot.
TEST(LfsMigrate, EmptyLfs1HasAnEmptyRoot) {
  memset(img, 0xFF, sizeof(img));
  for (const V1Block& v : kLfs1Empty) memcpy(img + v.b * BS, v.bytes, v.len);
  lfs_config c = config();
  lfs_t lfs;
  ASSERT_EQ(lfs_migrate(&lfs, &c), LFS_ERR_OK);
  ASSERT_EQ(lfs_mount(&lfs, &c), LFS_ERR_OK);
  EXPECT_EQ(rootNames(&lfs), "");

  lfs_dir_t d;   // lfs_dir_seek() walks the same way: nothing past "." and ".."
  ASSERT_EQ(lfs_dir_open(&lfs, &d, "/"), LFS_ERR_OK);
  EXPECT_EQ(lfs_dir_seek(&lfs, &d, 2), LFS_ERR_OK);
  EXPECT_EQ(lfs_dir_seek(&lfs, &d, 3), LFS_ERR_INVAL);
  lfs_dir_close(&lfs, &d);

  lfs_file_t f;
  ASSERT_EQ(lfs_file_open(&lfs, &f, "/new", LFS_O_WRONLY | LFS_O_CREAT), LFS_ERR_OK);
  ASSERT_EQ(lfs_file_write(&lfs, &f, "abc", 3), 3);
  ASSERT_EQ(lfs_file_close(&lfs, &f), LFS_ERR_OK);
  EXPECT_EQ(rootNames(&lfs), "[new]");
  ASSERT_EQ(lfs_remove(&lfs, "/new"), LFS_ERR_OK);   // and empty again
  EXPECT_EQ(rootNames(&lfs), "");
  lfs_unmount(&lfs);
}

// The move into the 4 KB area (InternalFileSystem.cpp's _moveFromLegacy()): a
// file with no room, or unreadable, is left out, and the others are there.
namespace {
const lfs_size_t BS4 = 4096, BC4 = 32;
uint8_t img4[BS4 * BC4];
int rd4(const lfs_config*, lfs_block_t b, lfs_off_t o, void* buf, lfs_size_t n) { memcpy(buf, img4 + b * BS4 + o, n); return 0; }
int pr4(const lfs_config*, lfs_block_t b, lfs_off_t o, const void* buf, lfs_size_t n) { memcpy(img4 + b * BS4 + o, buf, n); return 0; }
int er4(const lfs_config*, lfs_block_t b) { memset(img4 + b * BS4, 0xFF, BS4); return 0; }
lfs_config config4(lfs_size_t blocks) {
  lfs_config c = config();
  c.read = rd4; c.prog = pr4; c.erase = er4;
  c.block_size = BS4; c.block_count = blocks;
  c.cache_size = 256; c.lookahead_size = 8;
  return c;
}
int g_bad_block = -1;
int rdBad(const lfs_config* c, lfs_block_t b, lfs_off_t o, void* buf, lfs_size_t n) {
  return (int)b == g_bad_block ? LFS_ERR_IO : rd(c, b, o, buf, n);
}

struct Move {
  lfs_config from = config(), to;
  lfs_t a, b;
  explicit Move(lfs_size_t blocks) : to(config4(blocks)) {
    load();
    from.read = rdBad;
    g_bad_block = -1;
    memset(img4, 0xFF, sizeof(img4));
    EXPECT_EQ(lfs_migrate(&a, &from), LFS_ERR_OK);
    EXPECT_EQ(lfs_mount(&a, &from), LFS_ERR_OK);
    EXPECT_EQ(lfs_format(&b, &to), LFS_ERR_OK);
    EXPECT_EQ(lfs_mount(&b, &to), LFS_ERR_OK);
  }
  ~Move() { lfs_unmount(&a); lfs_unmount(&b); }
  int run() {
    char path[128] = "/";
    lfs_info info;
    const bool key = lfs_copy_file(&a, &b, "/_main.id");
    return lfs_copy_tree(&a, &b, path, sizeof(path), &info, key ? "/_main.id" : nullptr);
  }
};
}  // namespace

TEST(LfsCopy, EverythingComesOver) {
  Move m(BC4);
  EXPECT_EQ(m.run(), 0);
  for (const char* p : { "/_main.id", "/prefs.json", "/trail", "/a/b/c/deep", "/adafruit/bond_prph/AABBCCDDEEFF" }) {
    EXPECT_NE(readAll(&m.b, p), "<missing>") << p;
    EXPECT_EQ(readAll(&m.b, p), readAll(&m.a, p)) << p;
  }
}

TEST(LfsCopy, NoRoomForAllKeepsTheKeyAndWhatFits) {
  for (lfs_size_t blocks = 3; blocks < 14; blocks++) {
    Move m(blocks);
    const int lost = m.run();
    EXPECT_EQ(readAll(&m.b, "/_main.id"), readAll(&m.a, "/_main.id")) << blocks;
    int torn = 0, missing = 0;
    for (const char* p : { "/prefs.json", "/trail" }) {
      const std::string got = readAll(&m.b, p);
      if (got == "<missing>") missing++;
      else if (got != readAll(&m.a, p)) torn++;
    }
    EXPECT_EQ(torn, 0) << blocks;
    EXPECT_LE(missing, lost) << blocks;
    if (blocks == 3) EXPECT_GT(lost, 0);
    EXPECT_EQ(lfs_fs_grow(&m.b, BC4), LFS_ERR_OK) << blocks;
  }
}

TEST(LfsCopy, AnUnreadableFileDoesNotTakeTheOthers) {
  Move m(BC4);
  uint8_t want[32];
  for (int i = 0; i < 32; i++) want[i] = (uint8_t)((i * 7) & 255);
  for (lfs_size_t b = 0; b < BC; b++)
    if (!memcmp(img + b * BS, want, sizeof(want))) g_bad_block = (int)b;
  ASSERT_GE(g_bad_block, 0) << "the trail's first block not found";
  EXPECT_GE(m.run(), 1);
  g_bad_block = -1;
  EXPECT_EQ(readAll(&m.b, "/trail"), "<missing>");
  for (const char* p : { "/_main.id", "/prefs.json", "/a/b/c/deep" }) EXPECT_EQ(readAll(&m.b, p), readAll(&m.a, p)) << p;
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
