#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

// UI translations (examples/companion_radio/i18n/I18n.h): the lookup, plural
// forms, the CLI's English scope, and that the compiler's key hashes match
// the ones tools/i18n.py sorted the tables by.
#define SOLO_LANG_PL   // Polish built in, as a test build has it (the firmware's come as packs)
#include "../../examples/companion_radio/i18n/I18n.h"
#include "../../examples/companion_radio/i18n/LangPack.h"

namespace {
struct Lang {   // each test starts in English and leaves it so
  explicit Lang(uint8_t id) { i18n::setLanguage(id); }
  ~Lang() { i18n::setLanguage(0); }
};
const uint8_t PL = 1;   // i18n/languages.txt
}

TEST(I18n, HashMatchesTool) {
  // FNV-1a 32 known answers; tools/i18n.py's fnv1a() gives the same.
  EXPECT_EQ(i18n::fnv1a(""), 2166136261u);
  EXPECT_EQ(i18n::fnv1a("a"), 0xE40C292Cu);
  EXPECT_EQ(i18n::fnv1aRt("Melody 1 saved"), i18n::fnv1a("Melody 1 saved"));
  EXPECT_EQ(i18n::fnv1aRt("ść"), i18n::fnv1a("ść"));   // bytes, not chars
}

TEST(I18n, EnglishHasNoTable) {
  EXPECT_STREQ(TR("Sound"), "Sound");
  EXPECT_STREQ(i18n::tr("Sound"), "Sound");
  EXPECT_EQ(i18n::activeId(), 0);
}

TEST(I18n, Polish) {
  Lang pl(PL);
  ASSERT_EQ(i18n::activeId(), PL);
  EXPECT_STREQ(TR("Sound"), "Dźwięk");
  EXPECT_STREQ(i18n::tr("Sound"), "Dźwięk");          // a run-time string finds the same row
  EXPECT_STREQ(TR("Melodies  %d/%d"), "Melodie  %d/%d");
  EXPECT_STREQ(TR("no such text in any table"), "no such text in any table");
  EXPECT_EQ(i18n::tr(nullptr), nullptr);
  EXPECT_STREQ(i18n::tr(""), "");
}

TEST(I18n, Plurals) {
  EXPECT_STREQ(TRP("%ld hop", "%ld hops", 1), "%ld hop");
  EXPECT_STREQ(TRP("%ld hop", "%ld hops", 2), "%ld hops");
  Lang pl(PL);
  EXPECT_STREQ(TRP("%ld hop", "%ld hops", 1), "%ld przeskok");
  EXPECT_STREQ(TRP("%ld hop", "%ld hops", 3), "%ld przeskoki");
  EXPECT_STREQ(TRP("%ld hop", "%ld hops", 5), "%ld przeskoków");
  EXPECT_STREQ(TRP("%ld hop", "%ld hops", 12), "%ld przeskoków");
  EXPECT_STREQ(TRP("%ld hop", "%ld hops", 22), "%ld przeskoki");
}

TEST(I18n, PluralRules) {
  using namespace i18n;
  EXPECT_EQ(pluralForm(PL_ONE, 0), 1);
  EXPECT_EQ(pluralForm(PL_ONE01, 0), 0);
  const unsigned long n[] = { 1, 2, 4, 5, 11, 12, 14, 21, 22, 25, 101, 111, 112 };
  const int slavic[]      = { 0, 1, 1, 2, 2,  2,  2,  2,  1,  2,  2,   2,   2 };
  const int east[]        = { 0, 1, 1, 2, 2,  2,  2,  0,  1,  2,  0,   2,   2 };
  const int czech[]       = { 0, 1, 1, 2, 2,  2,  2,  2,  2,  2,  2,   2,   2 };
  for (size_t i = 0; i < sizeof(n) / sizeof(n[0]); i++) {
    EXPECT_EQ(pluralForm(PL_SLAVIC, n[i]), slavic[i]) << n[i];
    EXPECT_EQ(pluralForm(PL_EAST, n[i]), east[i]) << n[i];
    EXPECT_EQ(pluralForm(PL_CZECH, n[i]), czech[i]) << n[i];
  }
}

TEST(I18n, EnglishScope) {   // the CLI's labels while the screen is in Polish
  Lang pl(PL);
  {
    i18n::English en;
    EXPECT_STREQ(TR("Sound"), "Sound");
    EXPECT_STREQ(TRP("%ld hop", "%ld hops", 5), "%ld hops");
  }
  EXPECT_STREQ(TR("Sound"), "Dźwięk");
}

TEST(I18n, UnknownLanguageIsEnglish) {
  i18n::setLanguage(200);
  EXPECT_EQ(i18n::activeId(), 0);
  EXPECT_EQ(i18n::byId(200), nullptr);
  EXPECT_STREQ(TR("Sound"), "Sound");
}

TEST(I18n, TablesSorted) {   // the binary search needs them so
  int n;
  const i18n::Lang* const* L = i18n::languages(&n);
  ASSERT_GE(n, 1);
  EXPECT_EQ(L[0]->id, 0);
  for (int k = 1; k < n; k++)
    for (int i = 1; i < L[k]->count; i++) EXPECT_LT(L[k]->hashes[i - 1], L[k]->hashes[i]) << L[k]->code;
}

TEST(I18n, Join) {
  Lang pl(PL);
  EXPECT_STREQ((const char*)i18n::Join("> ", TR("Play")), "> Odtwórz");
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}

// A pack (i18n/LangPack.h) read back as the table it was made from; anything
// not a whole, sound pack refused.
namespace {
std::vector<uint8_t> tinyPack() {
  // two rows, sorted by hash: "Sound" -> "Ton", "Yes" -> "Ja"
  struct Row { uint32_t h; const char* t; } r[2] = { { i18n::fnv1a("Sound"), "Ton" }, { i18n::fnv1a("Yes"), "Ja" } };
  if (r[0].h > r[1].h) std::swap(r[0], r[1]);
  std::string text = std::string(r[0].t) + '\0' + r[1].t + '\0';
  const uint32_t size = 64 + 16 + (uint32_t)text.size();
  std::vector<uint8_t> p(size, 0);
  memcpy(&p[0], "SLNG", 4);
  i18n::pack::wr32(&p[8], size);
  p[12] = 1; p[13] = 7; p[14] = i18n::PL_ONE;
  i18n::pack::wr32(&p[16], 2);
  memcpy(&p[24], "de", 2);
  memcpy(&p[32], "Deutsch", 7);
  i18n::pack::wr32(&p[64], r[0].h); i18n::pack::wr32(&p[68], r[1].h);
  i18n::pack::wr32(&p[72], 0); i18n::pack::wr32(&p[76], (uint32_t)strlen(r[0].t) + 1);
  memcpy(&p[80], text.data(), text.size());
  i18n::pack::wr32(&p[4], i18n::pack::crc32(&p[8], size - 8));
  return p;
}
}

TEST(I18nPack, ReadBack) {
  std::vector<uint8_t> p = tinyPack();
  i18n::Lang L = {};
  ASSERT_TRUE(i18n::pack::parse(p.data(), (uint32_t)p.size(), L));
  EXPECT_EQ(L.id, 7);
  EXPECT_STREQ(L.code, "de");
  EXPECT_STREQ(L.name, "Deutsch");
  EXPECT_EQ(L.count, 2u);
  i18n::activeRef() = &L;
  EXPECT_STREQ(TR("Sound"), "Ton");
  EXPECT_STREQ(TR("Yes"), "Ja");
  EXPECT_STREQ(TR("No"), "No");
  i18n::activeRef() = nullptr;
}

TEST(I18nPack, CrcMatchesZlib) {   // tools/i18n.py writes zlib.crc32
  EXPECT_EQ(i18n::pack::crc32((const uint8_t*)"123456789", 9), 0xCBF43926u);
}

TEST(I18nPack, Refused) {
  i18n::Lang L = {};
  std::vector<uint8_t> p = tinyPack();
  EXPECT_FALSE(i18n::pack::parse(p.data(), (uint32_t)p.size() - 1, L));   // cut short
  p[p.size() - 2] ^= 1;
  EXPECT_FALSE(i18n::pack::parse(p.data(), (uint32_t)p.size(), L));       // crc
  p = tinyPack(); p[12] = 2;                                               // a later format
  i18n::pack::wr32(&p[4], i18n::pack::crc32(&p[8], (uint32_t)p.size() - 8));
  EXPECT_FALSE(i18n::pack::parse(p.data(), (uint32_t)p.size(), L));
  p = tinyPack(); i18n::pack::wr32(&p[76], 99);                            // an offset past the text
  i18n::pack::wr32(&p[4], i18n::pack::crc32(&p[8], (uint32_t)p.size() - 8));
  EXPECT_FALSE(i18n::pack::parse(p.data(), (uint32_t)p.size(), L));
  p = tinyPack(); memcpy(&p[0], "\0\0\0\0", 4);                           // marked old
  EXPECT_FALSE(i18n::pack::parse(p.data(), (uint32_t)p.size(), L));
}

// A pack as nRF52 keeps it: a file on the QSPI flash's LittleFS, read where
// its blocks lie (I18n.h's Pages). The file is laid out here as littlefs 1.7
// writes one: block i > 0 begins with ctz(i) + 1 pointers, to blocks i - 1,
// i - 2, i - 4 ...; the blocks anywhere on the device.
namespace {
const uint32_t BS = 4096, DEVICE_BLOCKS = 64;

struct Row { uint32_t h; std::string en, text; };
std::vector<Row> manyRows(int n) {
  std::vector<Row> r;
  for (int i = 0; i < n; i++) {
    Row w;
    w.en = "Row number " + std::to_string(i);
    w.text = "Wiersz numer " + std::to_string(i) + std::string(i % 23, '.');
    w.h = i18n::fnv1aRt(w.en.c_str());
    w.text += '\0';
    r.push_back(w);
  }
  Row pl;   // a plural: its three forms one after another
  pl.en = "%d node";
  pl.text = std::string("%d w\xC4\x99ze\xC5\x82") + '\0' + "%d w\xC4\x99z\xC5\x82y" + '\0' + "%d w\xC4\x99z\xC5\x82\xC3\xB3w" + '\0';
  pl.h = i18n::fnv1a("%d node");
  r.push_back(pl);
  std::sort(r.begin(), r.end(), [](const Row& a, const Row& b) { return a.h < b.h; });
  return r;
}

// As tools/i18n.py's paged_pool(): a text that would cross a block of the
// file starts the next one (padded = false: as it comes, across blocks).
std::vector<uint8_t> blockPack(const std::vector<Row>& rows, bool padded) {
  const uint32_t count = (uint32_t)rows.size(), base = 64 + 8 * count;
  std::vector<uint32_t> starts = { 0 };
  for (uint32_t at = BS, i = 1; at < base + 256 * 1024; i++) { starts.push_back(at); at += BS - 4 * (__builtin_ctz(i) + 1); }
  std::string pool;
  std::vector<uint32_t> offs;
  size_t k = 0;
  for (const Row& r : rows) {
    const uint32_t pos = base + (uint32_t)pool.size();
    while (k < starts.size() && starts[k] <= pos) k++;
    if (padded && pos + r.text.size() > starts[k]) pool.append(starts[k] - pos, '\0');
    offs.push_back((uint32_t)pool.size());
    pool += r.text;
  }
  const uint32_t size = base + (uint32_t)pool.size();
  std::vector<uint8_t> p(size, 0);
  memcpy(&p[0], "SLNG", 4);
  i18n::pack::wr32(&p[8], size);
  p[12] = 1; p[13] = 1; p[14] = i18n::PL_SLAVIC;
  i18n::pack::wr32(&p[16], count);
  memcpy(&p[24], "pl", 2);
  memcpy(&p[32], "Polski", 6);
  for (uint32_t i = 0; i < count; i++) {
    i18n::pack::wr32(&p[64 + 4 * i], rows[i].h);
    i18n::pack::wr32(&p[64 + 4 * count + 4 * i], offs[i]);
  }
  memcpy(&p[base], pool.data(), pool.size());
  i18n::pack::wr32(&p[4], i18n::pack::crc32(&p[8], size - 8));
  return p;
}

// The file written as littlefs does, into blocks spread over the device;
// returns its head (the block of its last byte).
uint32_t writeFile(std::vector<uint8_t>& dev, const std::vector<uint8_t>& file) {
  dev.assign(BS * DEVICE_BLOCKS, 0xFF);
  std::vector<uint32_t> phys;
  uint32_t pos = 0;
  for (uint32_t i = 0; pos < file.size(); i++) {
    const uint32_t b = 2 + (i * 37) % (DEVICE_BLOCKS - 2);   // not in order; 0 and 1 are the superblock's
    phys.push_back(b);
    uint8_t* blk = &dev[b * BS];
    uint32_t off = 0;
    if (i) for (uint32_t k = 0; k <= (uint32_t)__builtin_ctz(i); k++, off += 4) i18n::pack::wr32(blk + off, phys[i - (1u << k)]);
    const uint32_t n = std::min<uint32_t>(BS - off, (uint32_t)file.size() - pos);
    memcpy(blk + off, &file[pos], n);
    pos += n;
  }
  return phys.back();
}
}

TEST(I18nPack, ReadInBlocks) {
  const std::vector<Row> rows = manyRows(1500);
  const std::vector<uint8_t> file = blockPack(rows, true);
  ASSERT_GT(file.size(), 8 * BS);   // a pack of many blocks, its tables across them too
  std::vector<uint8_t> dev;
  const uint32_t head = writeFile(dev, file);
  i18n::Pages P;
  ASSERT_TRUE(i18n::pack::pagesOf(P, dev.data(), BS, DEVICE_BLOCKS, head, (uint32_t)file.size()));
  EXPECT_GT(P.n, 8);
  for (uint32_t pos = 0; pos < file.size(); pos += 97) EXPECT_EQ(*i18n::at(P, pos), file[pos]) << pos;
  i18n::Lang L = {};
  uint32_t stamp = 1;
  ASSERT_TRUE(i18n::pack::parse(P, (uint32_t)file.size(), L, &stamp));
  EXPECT_EQ(L.pages, &P);
  EXPECT_EQ(L.count, rows.size());
  EXPECT_STREQ(L.name, "Polski");
  EXPECT_EQ(stamp, 0u);
  i18n::activeRef() = &L;
  for (const Row& r : rows) EXPECT_STREQ(i18n::tr(r.en.c_str()), r.text.c_str()) << r.en;
  EXPECT_STREQ(TRP("%d node", "%d nodes", 1), "%d w\xC4\x99ze\xC5\x82");
  EXPECT_STREQ(TRP("%d node", "%d nodes", 3), "%d w\xC4\x99z\xC5\x82y");
  EXPECT_STREQ(TRP("%d node", "%d nodes", 5), "%d w\xC4\x99z\xC5\x82\xC3\xB3w");
  EXPECT_STREQ(TR("not in the pack"), "not in the pack");
  i18n::activeRef() = nullptr;
}

TEST(I18nPack, BlocksRefused) {
  const std::vector<Row> rows = manyRows(1500);
  std::vector<uint8_t> dev;
  i18n::Pages P;
  i18n::Lang L = {};
  // a text across a block: as ESP32 reads it, sound; in blocks, refused
  const std::vector<uint8_t> loose = blockPack(rows, false);
  ASSERT_TRUE(i18n::pack::parse(loose.data(), (uint32_t)loose.size(), L));
  uint32_t head = writeFile(dev, loose);
  ASSERT_TRUE(i18n::pack::pagesOf(P, dev.data(), BS, DEVICE_BLOCKS, head, (uint32_t)loose.size()));
  EXPECT_FALSE(i18n::pack::parse(P, (uint32_t)loose.size(), L));
  // a block pointer off the device, and a file bigger than the blocks a Pages holds
  const std::vector<uint8_t> file = blockPack(rows, true);
  head = writeFile(dev, file);
  EXPECT_FALSE(i18n::pack::pagesOf(P, dev.data(), BS, DEVICE_BLOCKS, DEVICE_BLOCKS, (uint32_t)file.size()));
  EXPECT_FALSE(i18n::pack::pagesOf(P, dev.data(), BS, DEVICE_BLOCKS, head, 200 * 1024));
  // a byte changed in a later block: the crc, read across the blocks, sees it
  ASSERT_TRUE(i18n::pack::pagesOf(P, dev.data(), BS, DEVICE_BLOCKS, head, (uint32_t)file.size()));
  ASSERT_TRUE(i18n::pack::parse(P, (uint32_t)file.size(), L));
  const_cast<uint8_t*>(i18n::at(P, (uint32_t)file.size() - 100))[0] ^= 1;
  EXPECT_FALSE(i18n::pack::parse(P, (uint32_t)file.size(), L));
}

// A plural in the firmware whose row in the pack has one text (the pack made
// when it was no plural): English, never the next row or past the pack.
TEST(I18nPack, FewerFormsIsEnglish) {
  const std::vector<Row> rows = manyRows(1500);
  for (bool blocks : { false, true }) {
    const std::vector<uint8_t> file = blockPack(rows, true);
    std::vector<uint8_t> dev;
    i18n::Pages P;
    i18n::Lang L = {};
    if (blocks) {
      const uint32_t head = writeFile(dev, file);
      ASSERT_TRUE(i18n::pack::pagesOf(P, dev.data(), BS, DEVICE_BLOCKS, head, (uint32_t)file.size()));
      ASSERT_TRUE(i18n::pack::parse(P, (uint32_t)file.size(), L));
    } else {
      ASSERT_TRUE(i18n::pack::parse(file.data(), (uint32_t)file.size(), L));
    }
    i18n::activeRef() = &L;
    for (const Row& r : rows) {
      if (r.en == "%d node") continue;
      EXPECT_STREQ(i18n::trp(r.en.c_str(), "many", 1), r.text.c_str());
      EXPECT_STREQ(i18n::trp(r.en.c_str(), "many", 2), "many") << r.en;   // the last row too
      EXPECT_STREQ(i18n::trp(r.en.c_str(), "many", 5), "many") << r.en;
    }
    EXPECT_STREQ(TRP("%d node", "%d nodes", 5), "%d w\xC4\x99z\xC5\x82\xC3\xB3w");
    i18n::activeRef() = nullptr;
  }
}
