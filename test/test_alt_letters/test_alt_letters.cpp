// Alt+<letter> on a keyboard with an Alt key of its own: the letters each
// language's key types (ui-core/KeyboardData.h, kbd::altLetters()), and how
// Auto follows the UI language.
#include <gtest/gtest.h>
#include <string>
#include <helpers/ui/UIScreen.h>
#include "../../examples/companion_radio/ui-core/KeyboardData.h"

namespace {

std::string letters(uint8_t resolved, char key) {
  char out[48];
  kbd::altLetters(resolved, key, out, sizeof(out));
  return out;
}

uint8_t lang(const char* code) { return kbd::altResolve(kbd::ALT_AUTO, code); }

TEST(AltLetters, TheDriversKeysAreTheTables) {
  EXPECT_STREQ(kbd::ALT_KEYS, KEY_ALT_LETTERS);
  EXPECT_EQ((int)strlen(kbd::ALT_KEYS), KEY_ALT_COUNT);
  for (int i = 0; kbd::LATIN_BASES[i]; i++)
    EXPECT_NE(strchr(kbd::ALT_KEYS, kbd::LATIN_BASES[i]), nullptr) << kbd::LATIN_BASES[i];
}

// Every language's keys are Alt keys, each once, each with a letter, and
// every letter has a capital.
TEST(AltLetters, EveryLanguageIsWellFormed) {
  for (int l = 0; l < kbd::ALT_LANG_COUNT; l++) {
    const kbd::AltLang& L = kbd::ALT_LANGS[l];
    std::string seen;
    for (const char* p = L.keys; *p; ) {
      ASSERT_NE(strchr(kbd::ALT_KEYS, *p), nullptr) << L.code << ": " << *p;
      EXPECT_EQ(seen.find(*p), std::string::npos) << L.code << ": " << *p << " twice";
      seen += *p;
      std::string v = letters((uint8_t)(kbd::ALT_FIRST_LANG + l), *p);
      EXPECT_FALSE(v.empty()) << L.code << ": " << *p;
      const uint8_t* q = (const uint8_t*)v.c_str();
      while (*q) {
        uint32_t cp = kbd::decode(q);
        EXPECT_TRUE(kbd::toUpper(cp) != cp || cp == 0x00DF) << L.code << ": U+" << std::hex << cp;
      }
      const char* sp = strchr(p, ' ');
      p = sp ? sp + 1 : p + strlen(p);
    }
  }
}

TEST(AltLetters, PolishIsThePcLayout) {
  const uint8_t pl = lang("pl");
  EXPECT_EQ(letters(pl, 'a'), "ą");
  EXPECT_EQ(letters(pl, 'z'), "żź");
  EXPECT_EQ(letters(pl, 'x'), "ź");
  EXPECT_EQ(letters(pl, 'u'), "");
}

TEST(AltLetters, OtherLanguages) {
  EXPECT_EQ(letters(lang("de"), 's'), "ß");
  EXPECT_EQ(letters(lang("cs"), 'u'), "úů");
  EXPECT_EQ(letters(lang("fr"), 'e'), "éèêë");
  EXPECT_EQ(letters(lang("de"), 'z'), "");
}

TEST(AltLetters, AutoFollowsTheUiLanguage) {
  EXPECT_EQ(lang("pl"), kbd::ALT_FIRST_LANG);
  EXPECT_EQ(lang(nullptr), kbd::ALT_ALL);   // English: every accent
  EXPECT_EQ(lang("xx"), kbd::ALT_ALL);      // a language without a table
  EXPECT_EQ(kbd::altResolve(kbd::ALT_OFF, "pl"), kbd::ALT_OFF);
  EXPECT_EQ(kbd::altResolve(kbd::ALT_FIRST_LANG + 3, "pl"), kbd::ALT_FIRST_LANG + 3);
  EXPECT_EQ(kbd::altResolve(200, "pl"), kbd::ALT_ALL);   // out of range
  EXPECT_EQ(letters(kbd::ALT_ALL, 'a'), kbd::LATIN_VARIANTS[0]);
  EXPECT_EQ(letters(kbd::ALT_OFF, 'a'), "");
}

// Capitals: every small letter of the ranges the keyboard and the fonts have,
// their first and last ones, and the pairs that break the rule.
TEST(Capitals, EveryAlphabetWhole) {
  auto up = [](const std::string& s) {
    char out[256];
    kbd::toUpperUtf8(s.c_str(), out, sizeof(out));
    return std::string(out);
  };
  EXPECT_EQ(up("abcxyz 019"), "ABCXYZ 019");
  EXPECT_EQ(up("àáâãäåæçèéêëìíîïðñòóôõöøùúûüýþÿß"), "ÀÁÂÃÄÅÆÇÈÉÊËÌÍÎÏÐÑÒÓÔÕÖØÙÚÛÜÝÞŸẞ");
  EXPECT_EQ(up("÷×"), "÷×");   // no letters
  EXPECT_EQ(up("āăąćĉċčďđēĕėęěĝğġģĥħĩīĭįĳĵķ"), "ĀĂĄĆĈĊČĎĐĒĔĖĘĚĜĞĠĢĤĦĨĪĬĮĲĴĶ");
  EXPECT_EQ(up("ĺļľŀłńņňŋōŏőœŕŗřśŝşšţťŧũūŭůűųŵŷźżž"), "ĹĻĽĿŁŃŅŇŊŌŎŐŒŔŖŘŚŜŞŠŢŤŦŨŪŬŮŰŲŴŶŹŻŽ");
  EXPECT_EQ(up("șț"), "ȘȚ");
  EXPECT_EQ(up("абвгдежзийклмнопрстуфхцчшщъыьэюя"), "АБВГДЕЖЗИЙКЛМНОПРСТУФХЦЧШЩЪЫЬЭЮЯ");
  EXPECT_EQ(up("ѐёђѓєѕіїјљњћќѝўџґ"), "ЀЁЂЃЄЅІЇЈЉЊЋЌЍЎЏҐ");
  EXPECT_EQ(up("αβγδεζηθικλμνξοπρσςτυφχψω"), "ΑΒΓΔΕΖΗΘΙΚΛΜΝΞΟΠΡΣΣΤΥΦΧΨΩ");
  EXPECT_EQ(up("άέήίόύώϊϋ"), "ΆΈΉΊΌΎΏΪΫ");
  for (const char* same : { "ZAŻÓŁĆ ĄĘ", "ЯЪ", "ΩΆ", "ĀĶĹŇŊŶŸŽ", "→☀" }) EXPECT_EQ(up(same), same);
}

}  // namespace

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
