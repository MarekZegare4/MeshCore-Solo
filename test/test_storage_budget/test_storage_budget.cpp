// The storage map (examples/companion_radio/StorageMap.h) on littlefs itself,
// with each nRF52 geometry's blocks and configuration: the kept files at their
// worst, the bulk ones (the kept messages, the routes) filling the room
// bulkRoom() leaves them, then every save the kept ones make -- each must go
// through. Two orders: the bulk files first, then the kept ones growing to
// their worst (a log filled before the contacts did); and the kept ones at
// their worst first, the bulk ones after.
//
// The ESP32's SPIFFS isn't littlefs and isn't run here; its partitions are
// some MB, ten times what the kept files can take.
#include <gtest/gtest.h>
#include <string.h>
#include <string>
#include <vector>
#include "lfs.h"
#include "../../examples/companion_radio/StorageMap.h"

using namespace storage;

namespace {

struct Geometry {
  const char* name;
  uint32_t block, count;
  uint32_t rw, cache, lookahead;
  bool contacts, primary, bulk;   // which kept files it holds; whether bulk ones go there too
  Limits limits;
};

// The nRF52 boards' filesystems, configured as lib_nrf52 configures them.
const Geometry GEOMETRIES[] = {
  // ExtraFS (CustomLFS2, 0xD4000, 100 KB): GAT562 30S/Pro, Heltec T1, ProMicro,
  // Simpson, T-Echo Lite. The T1 (HIST_FLASH) keeps its messages and routes there.
  { "ExtraFS 100 KB", 128, 0x19000 / 128, 64, 128, 32, true, false, true, { 350, 40, 100, 10, 16 } },
  // Their internal filesystem: the core's 28 KB area, littlefs 2 in 128-byte blocks.
  { "InternalFS 28 KB", 128, 224, 16, 128, 32, false, true, false, { 350, 40, 100, 10, 16 } },
  // The QSPI boards' internal filesystem: its own 100 KB area in 4 KB blocks.
  { "InternalFS 100 KB, 4 KB blocks", 4096, 25, 16, 256, 8, false, true, false, { 350, 40, 100, 10, 16 } },
  // Their QSPI flash (2 MB: the L1's): contacts, messages, routes.
  { "QSPI 2 MB", 4096, 512, 256, 256, 32, true, false, true, { 350, 40, 100, 10, 16 } },
};

std::vector<uint8_t> img;
uint32_t BS;

int rd(const lfs_config*, lfs_block_t b, lfs_off_t o, void* buf, lfs_size_t n) {
  memcpy(buf, &img[b * BS + o], n);
  return 0;
}
int pr(const lfs_config*, lfs_block_t b, lfs_off_t o, const void* buf, lfs_size_t n) {
  const uint8_t* s = (const uint8_t*)buf;
  for (lfs_size_t i = 0; i < n; i++) img[b * BS + o + i] &= s[i];
  return 0;
}
int er(const lfs_config*, lfs_block_t b) {
  memset(&img[b * BS], 0xFF, BS);
  return 0;
}
int sy(const lfs_config*) { return 0; }

struct Fs {
  lfs_t lfs;
  lfs_config c = {};
  const Geometry& g;
  explicit Fs(const Geometry& geo) : g(geo) {
    BS = g.block;
    img.assign((size_t)g.block * g.count, 0xFF);
    c.read = rd; c.prog = pr; c.erase = er; c.sync = sy;
    c.read_size = g.rw; c.prog_size = g.rw;
    c.block_size = g.block; c.block_count = g.count;
    c.block_cycles = 512; c.cache_size = g.cache; c.lookahead_size = g.lookahead;
    EXPECT_EQ(lfs_format(&lfs, &c), 0);
    EXPECT_EQ(lfs_mount(&lfs, &c), 0);
  }
  ~Fs() { lfs_unmount(&lfs); }

  uint32_t used() { return (uint32_t)lfs_fs_size(&lfs) * g.block; }
  uint32_t total() const { return g.block * g.count; }

  int32_t size(const std::string& p) {
    struct lfs_info info;
    return lfs_stat(&lfs, p.c_str(), &info) < 0 ? -1 : (int32_t)info.size;
  }
  // A file written as the firmware writes them: to <p>.tmp, then renamed over.
  bool save(const std::string& p, uint32_t n, int chunk = 64) {
    const std::string t = p + ".tmp";
    lfs_file_t f;
    if (lfs_file_open(&lfs, &f, t.c_str(), LFS_O_WRONLY | LFS_O_CREAT | LFS_O_TRUNC) < 0) return false;
    uint8_t buf[256];
    bool ok = true;
    for (uint32_t i = 0; i < n && ok; i += chunk) {
      const uint32_t k = n - i < (uint32_t)chunk ? n - i : chunk;
      memset(buf, (int)(i / chunk + n), k);
      ok = lfs_file_write(&lfs, &f, buf, k) == (lfs_ssize_t)k;
    }
    if (lfs_file_close(&lfs, &f) < 0) ok = false;
    if (ok) ok = lfs_rename(&lfs, t.c_str(), p.c_str()) >= 0;
    if (!ok) lfs_remove(&lfs, t.c_str());
    return ok;
  }
  // Appended to, as a message log's segment.
  bool append(const std::string& p, uint32_t n) {
    lfs_file_t f;
    if (lfs_file_open(&lfs, &f, p.c_str(), LFS_O_WRONLY | LFS_O_CREAT | LFS_O_APPEND) < 0) return false;
    uint8_t buf[256];
    memset(buf, 0x3C, sizeof(buf));
    bool ok = lfs_file_write(&lfs, &f, buf, n) == (lfs_ssize_t)n;
    if (lfs_file_close(&lfs, &f) < 0) ok = false;
    return ok;
  }
};

// The kept files of a geometry, each at its largest: path, size.
std::vector<std::pair<std::string, uint32_t>> keptFiles(const Geometry& g) {
  std::vector<std::pair<std::string, uint32_t>> v;
  const Limits& l = g.limits;
  if (g.contacts) {
    for (uint32_t k = 0; k * CONTACTS_PER_FILE < l.contacts; k++) {
      const uint32_t n = l.contacts - k * CONTACTS_PER_FILE;
      v.push_back({ "/contacts3_" + std::to_string(k), (n < CONTACTS_PER_FILE ? n : CONTACTS_PER_FILE) * CONTACT_REC });
    }
    const uint32_t per = (l.blobs + l.blob_files - 1) / l.blob_files;
    for (uint32_t k = 0; k < l.blob_files; k++) v.push_back({ "/adv_blobs_" + std::to_string(k), per * BLOB_REC });
    v.push_back({ "/channels3", l.channels * CHANNEL_REC });
  }
  if (g.primary) {
    v.push_back({ "/prefs.json", PREFS_MAX });
    v.push_back({ "/_main.id", IDENTITY_MAX });
    for (int i = 0; i < 5; i++) v.push_back({ "/small" + std::to_string(i), SMALL_MAX / 5 });
    v.push_back({ "/bonds", BONDS_MAX });
    v.push_back({ "/waypoints", 8 + l.waypoints * WAYPOINT_REC });
  }
  return v;
}

uint32_t keptReserve(const Geometry& g) {
  Use u;
  if (g.contacts) u = u + contactsUse(g.limits, g.block);
  if (g.primary) u = u + primaryUse(g.limits, g.block);
  return reserveBytes(u, g.block, g.rw);
}

// What the kept files take now, as DataStore::bulkRoom() counts it.
uint32_t keptUsed(Fs& fs, const Geometry& g) {
  uint32_t n = 0;
  for (auto& f : keptFiles(g)) {
    const int32_t s = fs.size(f.first);
    if (s >= 0) n += fileBytes((uint32_t)s, g.block) + ENTRY_BYTES;
  }
  return n;
}

// The bulk files: a saved trail (512 points) when it fits, then segments of a
// message log (a directory each, as HistoryLog.h's), records appended while
// bulkRoom() has room for them and a new segment's directory. Returns the
// bytes written.
uint32_t fillBulk(Fs& fs, const Geometry& g, uint32_t kept) {
  if (!g.bulk) return 0;
  uint32_t written = 0;
  const uint32_t trail = 12 + 512 * 16;
  if (bulkRoom(fs.total(), fs.used(), kept, keptUsed(fs, g)) >= fileBytes(trail, g.block) * 2 + 2 * g.block &&
      fs.save("/trail", trail))
    written += trail;
  lfs_mkdir(&fs.lfs, "/h");
  for (int seg = 0; seg < 400; seg++) {
    const std::string dir = "/h/c" + std::to_string(seg);
    if (bulkRoom(fs.total(), fs.used(), kept, keptUsed(fs, g)) < 4 * g.block + 200) break;
    if (lfs_mkdir(&fs.lfs, dir.c_str()) < 0) break;
    for (int r = 0; r < 60; r++) {
      if (bulkRoom(fs.total(), fs.used(), kept, keptUsed(fs, g)) < 2 * g.block + 200) return written;
      if (!fs.append(dir + "/l", 120 + (r * 37) % 80)) return written;
      written += 120 + (r * 37) % 80;
    }
  }
  return written;
}

// Every kept file saved twice more: each must go through.
void saveAllKept(Fs& fs, const Geometry& g, const char* when) {
  for (int round = 0; round < 2; round++)
    for (auto& f : keptFiles(g))
      ASSERT_TRUE(fs.save(f.first, f.second)) << g.name << ", " << when << ": " << f.first << " (" << f.second
                                               << " B) not saved, " << fs.used() << "/" << fs.total() << " B used";
}

}  // namespace

// The kept files at their worst, on an empty filesystem: what littlefs takes
// for them is no more than the map counts (their blocks and the directory's).
TEST(StorageBudget, TheMapCoversWhatLittlefsTakes) {
  for (const Geometry& g : GEOMETRIES) {
    Fs fs(g);
    for (auto& f : keptFiles(g)) ASSERT_TRUE(fs.save(f.first, f.second)) << g.name << ": " << f.first;
    Use u;
    if (g.contacts) u = u + contactsUse(g.limits, g.block);
    if (g.primary) u = u + primaryUse(g.limits, g.block);
    EXPECT_GE(u.bytes + metaBytes(u.files, g.block, g.rw), fs.used())
        << g.name << ": the map counts " << u.bytes << " B of blocks and " << metaBytes(u.files, g.block, g.rw)
        << " of directory, littlefs took " << fs.used();
  }
}

TEST(StorageBudget, KeptFilesFitTheirFilesystem) {
  for (const Geometry& g : GEOMETRIES) {
    const uint32_t kept = keptReserve(g);
    EXPECT_LE(kept, g.block * g.count) << g.name << ": " << kept << " B kept, the filesystem has " << g.block * g.count;
  }
}

TEST(StorageBudget, BulkFirstThenKeptGrow) {
  for (const Geometry& g : GEOMETRIES) {
    Fs fs(g);
    const uint32_t kept = keptReserve(g);
    const uint32_t bulk = fillBulk(fs, g, kept);
    for (auto& f : keptFiles(g))
      ASSERT_TRUE(fs.save(f.first, f.second)) << g.name << ": " << f.first << " couldn't grow to " << f.second
                                               << " B after " << bulk << " B of bulk files";
    saveAllKept(fs, g, "after the bulk files");
    if (g.bulk) EXPECT_GT(bulk, 0u) << g.name << ": no room at all for messages";
    printf("  %-32s kept %6u B, bulk got %7u B, %u/%u B used\n", g.name, kept, bulk, fs.used(), fs.total());
  }
}

TEST(StorageBudget, KeptFirstThenBulk) {
  for (const Geometry& g : GEOMETRIES) {
    Fs fs(g);
    const uint32_t kept = keptReserve(g);
    for (auto& f : keptFiles(g)) ASSERT_TRUE(fs.save(f.first, f.second)) << g.name << ": " << f.first;
    const uint32_t bulk = fillBulk(fs, g, kept);
    saveAllKept(fs, g, "with the bulk files full");
    printf("  %-32s kept %6u B, bulk got %7u B, %u/%u B used\n", g.name, kept, bulk, fs.used(), fs.total());
  }
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
