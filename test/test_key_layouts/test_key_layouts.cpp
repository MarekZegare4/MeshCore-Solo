// What a keyboard with Latin keycaps types in Cyrillic and Greek
// (ui-core/KeyLayouts.h).
#include <gtest/gtest.h>
#include <set>
#include <string>
#include "../../examples/companion_radio/ui-core/KeyLayouts.h"

namespace {

using namespace kbd;

std::string key(const KeyLayout& l, char c, bool full = false) { char o[5]; layoutKey(l, c, full, o); return o; }
std::string fn(const KeyLayout& l, char c) { char o[24]; layoutFn(l, c, o, sizeof(o)); return o; }

std::set<std::string> letters(const std::string& s) {
  std::set<std::string> out;
  for (int i = 0; i < utf8Len(s.c_str()); i++) { char one[5]; utf8At(s.c_str(), i, one); out.insert(one); }
  return out;
}
std::set<std::string> reach(const KeyLayout& l, bool full) {
  std::set<std::string> all;
  for (char c = ' '; c < 127; c++) {
    if (c >= 'A' && c <= 'Z') continue;
    all.insert(key(l, c, full));
    for (const auto& s : letters(fn(l, c))) all.insert(s);
  }
  return all;
}

const char RUSSIAN[]   = "абвгдеёжзийклмнопрстуфхцчшщъыьэюя";
const char UKRAINIAN[] = "абвгґдеєжзиіїйклмнопрстуфхцчшщьюя";
const char BELARUSIAN[] = "абвгдеёжзійклмнопрстуўфхцчшыьэюя";
const char OTHERS[]     = "ђјљњћџѓѕќ" "әғқңөұүһі" "җң" "ғӣқӯҳҷ";   // Serbian, Macedonian; Kazakh, Kyrgyz, Mongolian; Tatar; Tajik
const char GREEK[]     = "αβγδεζηθικλμνξοπρσςτυφχψωάέήίόύώϊϋΐΰ";

TEST(KeyLayouts, EveryLetterHasAKey) {
  for (int v = 0; v < CYR_LAYOUT_COUNT; v++) {
    EXPECT_EQ(utf8Len(CYRILLIC_LAYOUTS[v].letters), 26) << v;
    for (bool full : { false, true }) {
      const auto have = reach(CYRILLIC_LAYOUTS[v], full);
      for (const char* abc : { RUSSIAN, UKRAINIAN, BELARUSIAN, OTHERS })
        for (const auto& l : letters(abc)) EXPECT_TRUE(have.count(l)) << "layout " << v << ": " << l;
    }
  }
  // Without a physical keyboard: under the key they're a variant of.
  std::set<std::string> held;
  for (const auto& v : CYRILLIC_VARIANTS) for (const auto& s : letters(v.variants)) held.insert(s);
  for (const char* abc : { OTHERS, "іїєґў" })
    for (const auto& l : letters(abc)) EXPECT_TRUE(held.count(l)) << l;
  EXPECT_EQ(utf8Len(GREEK_LAYOUT.letters), 26);
  const auto have = reach(GREEK_LAYOUT, false);
  for (const auto& l : letters(GREEK)) EXPECT_TRUE(have.count(l)) << l;
}

// The CardKB's marks and digits stay reachable whatever the script.
TEST(KeyLayouts, MarksStayOnTheCardKB) {
  for (const KeyLayout& l : CYRILLIC_LAYOUTS)
    for (char c = ' '; c < 127; c++)
      if (!isalpha(c)) EXPECT_EQ(key(l, c), std::string(1, c));
}

// On a full keyboard the marks a sentence needs have a key still, as a Russian PC's.
TEST(KeyLayouts, MarksMoveOnAFullKeyboard) {
  for (const KeyLayout& l : CYRILLIC_LAYOUTS) {
    const auto have = reach(l, true);
    for (const char* m : { ".", ",", "?", "!", ":", ";", "(", ")", "-", "\"" }) EXPECT_TRUE(have.count(m)) << m;
  }
  EXPECT_EQ(key(CYRILLIC_LAYOUTS[CYR_RUSSIAN], ',', true), "б");
  EXPECT_EQ(key(CYRILLIC_LAYOUTS[CYR_RUSSIAN], '/', true), ".");
  EXPECT_EQ(key(CYRILLIC_LAYOUTS[CYR_UKRAINIAN], ']', true), "ї");
}

TEST(KeyLayouts, CapitalsForCapitals) {
  EXPECT_EQ(key(CYRILLIC_LAYOUTS[CYR_RUSSIAN], 'g'), "п");
  EXPECT_EQ(key(CYRILLIC_LAYOUTS[CYR_RUSSIAN], 'G'), "П");
  EXPECT_EQ(key(CYRILLIC_LAYOUTS[CYR_UKRAINIAN], 'S'), "І");
  EXPECT_EQ(key(GREEK_LAYOUT, 'W'), "Σ");
  // On a full keyboard every letter has its capital, on Shift of the same key or not.
  for (const KeyLayout& l : CYRILLIC_LAYOUTS)
    for (const char* p = l.marks; *p; p = strchr(p, ' ') + 1) {
      const std::string s = key(l, *p, true);
      const uint8_t* q = (const uint8_t*)s.c_str();
      const uint32_t cp = decode(q);
      if (cp > 127 && toUpper(cp) != cp) {
        char up[5]; toUpperUtf8(s.c_str(), up, sizeof(up));
        EXPECT_TRUE(reach(l, true).count(up)) << s;
      }
      if (!strchr(p, ' ')) break;
    }
}

TEST(KeyLayouts, FnGivesTheOnesBesideThenTheVariants) {
  const KeyLayout& ru = CYRILLIC_LAYOUTS[CYR_RUSSIAN];
  EXPECT_EQ(fn(ru, 'p'), "х");
  EXPECT_EQ(fn(ru, ','), "б");
  EXPECT_EQ(fn(ru, 'b'), "іїӣ");
  EXPECT_EQ(fn(ru, 'm'), "ъ");
  EXPECT_EQ(fn(ru, 'q'), "ј");
  EXPECT_EQ(fn(ru, 'a'), "");
  EXPECT_EQ(fn(CYRILLIC_LAYOUTS[CYR_PHONETIC], 's'), "ш");
  EXPECT_EQ(fn(GREEK_LAYOUT, 'q'), "") << "; has none, not the period's";
}

TEST(KeyLayouts, LowerUndoesUpper) {
  for (const char* abc : { RUSSIAN, UKRAINIAN, BELARUSIAN, OTHERS, "αβγδσωάέώ", "ąćęłńóśźżäöüßÿő" })
    for (const auto& l : letters(abc)) {
      char up[8], low[8];
      toUpperUtf8(l.c_str(), up, sizeof(up));
      toLowerUtf8(up, low, sizeof(low));
      EXPECT_EQ(l, low);
    }
  EXPECT_EQ(toLower('1'), (uint32_t)'1');
  EXPECT_EQ(toLower('a'), (uint32_t)'a');
}

}  // namespace

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
