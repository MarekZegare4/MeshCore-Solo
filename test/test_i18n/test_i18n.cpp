#include <gtest/gtest.h>

#include <cstring>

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
  EXPECT_STREQ((const char*)i18n::Join("> ", TR("Play")), "> Graj");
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
