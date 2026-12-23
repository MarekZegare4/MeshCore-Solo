// What the L2 keeps on its SD card, through power cuts and lost indexes: a
// file written over whole (CardFile.h), the live tiles' index (LiveCache.h),
// the list of downloaded areas and their deletion (AreaStore.h). The card is
// a folder here: every /sdcard path goes there.
#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <dirent.h>
#include <filesystem>
#include <fstream>
#include <cstring>
#include <string>
#include <vector>
#include <sys/stat.h>
#include <unistd.h>

namespace fs = std::filesystem;

static const std::string CARD = (fs::temp_directory_path() / "solo_card_test").string();
struct OnCard {
  std::string s;
  OnCard(const char* p) : s(strncmp(p, "/sdcard", 7) ? p : CARD + (p + 7)) {}
  operator const char*() const { return s.c_str(); }
};
static FILE* cardOpen(const char* p, const char* m) { return fopen(OnCard(p), m); }
static int cardRename(const char* a, const char* b) {
  if (access(OnCard(b), F_OK) == 0) return -1;   // FAT's doesn't replace
  return rename(OnCard(a), OnCard(b));
}
static int cardRemove(const char* p) { return remove(OnCard(p)); }
static int cardRmdir(const char* p) { return rmdir(OnCard(p)); }
static int cardMkdir(const char* p, mode_t m) { return mkdir(OnCard(p), m); }
static DIR* cardOpendir(const char* p) { return opendir(OnCard(p)); }
static int cardStat(const char* p, struct stat* st) { return stat(OnCard(p), st); }

static uint32_t millis() {
  using namespace std::chrono;
  return (uint32_t)duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}
static bool g_card = true;
namespace lvport { static bool mountStorage() { return g_card; } }

// The two of MapLayers.h, and TileDownloader.h's, that these headers use.
namespace mapview {
struct MapLayer { char root[48]; char live[56]; };
static const int MAX_LAYERS = 12;
static const char* const TRAILS_ROOT = "/sdcard/maps-trails";
static MapLayer LAYERS[] = { { "/sdcard/maps", "/sdcard/maps-live" }, { "/sdcard/maps-sat", "/sdcard/maps-live/sat" } };
static int layerCount() { return 2; }
static const MapLayer& layer(int i) { return LAYERS[i]; }
struct TileArea { double lon0, lat0, lon1, lat1; int zmin, zmax; };
static void tileRange(const TileArea& a, int z, int& x0, int& y0, int& x1, int& y1) {   // a square world: enough here
  const int n = 1 << z;
  auto t = [n](double v, double span) { int i = (int)floor(v / span * n); return i < 0 ? 0 : i >= n ? n - 1 : i; };
  x0 = t(a.lon0 + 180, 360); x1 = t(a.lon1 + 180, 360);
  y0 = t(90 - a.lat1, 180);  y1 = t(90 - a.lat0, 180);
}
static void makeParents(const char* path) { fs::create_directories(fs::path((const char*)OnCard(path)).parent_path()); }
}  // namespace mapview

// Object macros: AreaStore's own remove() and rename() become cardRemove() and
// cardRename() with the rest.
#define fopen cardOpen
#define rename cardRename
#define remove cardRemove
#define mkdir cardMkdir
#define rmdir cardRmdir
#define opendir cardOpendir
#define stat(p, st) cardStat(p, st)
#include "../../examples/companion_radio/ui-lvgl/CardFile.h"
#include "../../examples/companion_radio/ui-lvgl/map/LiveCache.h"
#include "../../examples/companion_radio/ui-lvgl/map/AreaStore.h"
#undef fopen
#undef rename
#undef remove
#undef mkdir
#undef rmdir
#undef opendir
#undef stat

using namespace mapview;

static std::string at(const char* p) { return OnCard(p).s; }
static void put(const std::string& p, const std::string& what) {
  fs::create_directories(fs::path(at(p.c_str())).parent_path());
  std::ofstream(at(p.c_str()), std::ios::binary) << what;
}
static std::string get(const char* p) {
  std::ifstream f(at(p), std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(f), {});
}
static bool there(const std::string& p) { return fs::exists(at(p.c_str())); }

struct Card : ::testing::Test {
  void SetUp() override { fs::remove_all(CARD); fs::create_directories(CARD); g_card = true; }
  void TearDown() override { fs::remove_all(CARD); }
};

// ── CardFile.h ──
static bool save(const char* p, const char* text) {
  FILE* f = cardfile::begin(p);
  return f && cardfile::finish(f, p, fputs(text, f) >= 0);
}
TEST_F(Card, SavedOverWhole) {
  ASSERT_TRUE(save("/sdcard/a.txt", "old"));
  ASSERT_TRUE(save("/sdcard/a.txt", "new"));
  EXPECT_EQ(get("/sdcard/a.txt"), "new");
  EXPECT_FALSE(there("/sdcard/a.txt.tmp"));
  EXPECT_FALSE(there("/sdcard/a.txt.new"));
}
TEST_F(Card, AFailedSaveKeepsTheOldOne) {
  put("/sdcard/a.txt", "old");
  FILE* f = cardfile::begin("/sdcard/a.txt");
  fputs("ne", f);
  EXPECT_FALSE(cardfile::finish(f, "/sdcard/a.txt", false));
  EXPECT_EQ(get("/sdcard/a.txt"), "old");
  EXPECT_FALSE(there("/sdcard/a.txt.tmp"));
}
TEST_F(Card, APowerCutAtEachPoint) {
  put("/sdcard/a.txt", "old");                      // while it was being written
  put("/sdcard/a.txt.tmp", "ne");
  cardfile::recoverAll("/sdcard");
  EXPECT_EQ(get("/sdcard/a.txt"), "old");
  put("/sdcard/a.txt.new", "new");                  // whole, the old one still there
  cardfile::recoverAll("/sdcard");
  EXPECT_EQ(get("/sdcard/a.txt"), "new");
  fs::rename(at("/sdcard/a.txt"), at("/sdcard/a.txt.new"));   // the old one gone, the new not yet in place
  cardfile::recoverAll("/sdcard");
  EXPECT_EQ(get("/sdcard/a.txt"), "new");
}

// ── LiveCache.h ──
static std::string tile(int i) { return "/sdcard/maps-live/10/5/" + std::to_string(i) + ".png"; }
static void addTiles(LiveCache& c, int from, int n, uint32_t size) {
  for (int i = from; i < from + n; i++) { put(tile(i), "t"); c.add(10, 5, i, size, 0); }
}
TEST_F(Card, LiveTilesOldestGoFirst) {
  LiveCache c;
  c.setLimit(1000);
  c.bytes();   // read before there's a tile
  addTiles(c, 0, 20, 100);
  for (int i = 0; i < 50; i++) c.service(5);
  EXPECT_EQ(c.count(), 10u);
  EXPECT_FALSE(there(tile(9)));
  EXPECT_TRUE(there(tile(10)));
}
TEST_F(Card, LiveTilesOfALostIndexAreDeleted) {
  { LiveCache c; c.bytes(); addTiles(c, 0, 20, 100); }
  for (const char* broken : { "", "junk" }) {
    if (*broken) put("/sdcard/maps-live/index.bin", broken);
    else fs::remove(at("/sdcard/maps-live/index.bin"));
    put(tile(3), "t");
    LiveCache c;
    EXPECT_EQ(c.count(), 0u);
    addTiles(c, 100, 2, 100);
    for (int i = 0; i < 50; i++) c.service(5);
    EXPECT_FALSE(there(tile(3))) << broken;
    EXPECT_FALSE(there("/sdcard/maps-live.old")) << broken;
    EXPECT_TRUE(there(tile(101))) << broken << ": a new one went too";
    EXPECT_EQ(c.count(), 2u);
  }
}
TEST_F(Card, LiveIndexCutShortComesToRest) {
  {
    LiveCache c;
    c.setLimit(1000);
    c.bytes();
    addTiles(c, 0, 20, 100);
  }
  fs::resize_file(at("/sdcard/maps-live/index.bin"), 60);   // the records unreadable
  LiveCache c;
  c.setLimit(1000);
  for (int i = 0; i < 50; i++) { c.bytes(); c.service(5); }
  EXPECT_LE(c.bytes(), 1000u);
  EXPECT_GT(c.count(), 0u) << "all of them dropped for a few unreadable records";
}
TEST_F(Card, NoCardIsNotAnEmptyIndex) {
  { LiveCache c; c.bytes(); addTiles(c, 0, 5, 100); }
  g_card = false;
  LiveCache c;
  EXPECT_EQ(c.count(), 0u);
  g_card = true;
  EXPECT_EQ(c.count(), 5u);
}

// ── AreaStore.h ──
static const TileArea BOX = { 10, 40, 20, 50, 4, 6 };
static std::vector<std::string> tilesOf(const char* root, const TileArea& a) {
  std::vector<std::string> v;
  for (int z = a.zmin; z <= a.zmax; z++) {
    int x0, y0, x1, y1;
    tileRange(a, z, x0, y0, x1, y1);
    for (int x = x0; x <= x1; x++) for (int y = y0; y <= y1; y++)
      v.push_back(std::string(root) + "/" + std::to_string(z) + "/" + std::to_string(x) + "/" + std::to_string(y) + ".png");
  }
  return v;
}
static int present(const std::vector<std::string>& v) { int n = 0; for (auto& p : v) n += there(p); return n; }
static void finishDeleting(AreaStore& s) { for (int i = 0; i < 1000 && s.deleting(); i++) s.service(5); }

TEST_F(Card, TrailsAnotherLayerCoversStay) {
  const auto trails = tilesOf(TRAILS_ROOT, BOX), base = tilesOf("/sdcard/maps", BOX);
  for (auto& p : trails) put(p, "t");
  for (auto& p : base) put(p, "t");
  AreaStore topo("/sdcard/maps"), sat("/sdcard/maps-sat");
  ASSERT_EQ(topo.add(BOX, true, 1), 0);
  ASSERT_EQ(sat.add(BOX, true, 1), 0);
  topo.cardRemove(0, true, true);
  finishDeleting(topo);
  EXPECT_EQ(present(base), 0);
  EXPECT_EQ(present(trails), (int)trails.size()) << "the satellite area's trails";
  sat.cardRemove(0, true, true);
  finishDeleting(sat);
  EXPECT_EQ(present(trails), 0);
}
TEST_F(Card, ADeletionCutShortGoesOn) {
  const auto base = tilesOf("/sdcard/maps", BOX);
  for (auto& p : base) put(p, "t");
  {
    AreaStore s("/sdcard/maps");
    s.add(BOX, false, 1);
    s.cardRemove(0, true, true);
  }   // the power gone
  AreaStore s("/sdcard/maps");
  EXPECT_EQ(s.count(), 0);
  EXPECT_TRUE(s.deleting());
  finishDeleting(s);
  EXPECT_EQ(present(base), 0);
  AreaStore again("/sdcard/maps");
  again.count();
  EXPECT_FALSE(again.deleting());
}
TEST_F(Card, AFullListDropsNoArea) {
  AreaStore s("/sdcard/maps");
  for (int i = 0; i < AreaStore::MAX; i++) ASSERT_EQ(s.add(BOX, false, i), i);
  EXPECT_TRUE(s.full());
  EXPECT_EQ(s.add(BOX, false, 99), -1);
  AreaStore again("/sdcard/maps");
  EXPECT_EQ(again.count(), (int)AreaStore::MAX);
  EXPECT_STREQ(again.at(0).name, "Area 1");
}
TEST_F(Card, NoCardIsNotAnEmptyList) {
  { AreaStore s("/sdcard/maps"); s.add(BOX, false, 1); }
  g_card = false;
  AreaStore s("/sdcard/maps");
  EXPECT_EQ(s.count(), 0);
  g_card = true;
  EXPECT_EQ(s.count(), 1);
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
