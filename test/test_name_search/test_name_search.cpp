// Finding a node by a part of its name (ui-core/NameSearch.h).
#include <gtest/gtest.h>
#include <string>
#include "../../examples/companion_radio/ui-core/NameSearch.h"

using namesearch::matches;

TEST(NameSearch, APartOfTheNameInAnyCase) {
  EXPECT_TRUE(matches("Hill Repeater", "hill"));
  EXPECT_TRUE(matches("Hill Repeater", "REPEAT"));
  EXPECT_TRUE(matches("Hill Repeater", "l r"));
  EXPECT_TRUE(matches("aab", "ab")) << "a false start first";
  EXPECT_FALSE(matches("Hill", "hills"));
  EXPECT_FALSE(matches("Hill", "x"));
  EXPECT_FALSE(matches("", "a"));
}

TEST(NameSearch, NothingAskedIsEveryName) {
  EXPECT_TRUE(matches("Hill", ""));
  EXPECT_TRUE(matches("Hill", nullptr));
  EXPECT_TRUE(matches("", ""));
}

TEST(NameSearch, WithOrWithoutAccents) {
  EXPECT_TRUE(matches("Żółw Łódź", "zolw lodz"));
  EXPECT_TRUE(matches("Zolw", "żółw"));
  EXPECT_TRUE(matches("Müller Straße", "MULLER"));
  EXPECT_TRUE(matches("Ёлка", "елк"));
  EXPECT_TRUE(matches("ПОВТОРИТЕЛЬ", "повтор"));
  EXPECT_TRUE(matches("Αθήνα", "αθηνα"));
  EXPECT_FALSE(matches("Żółw", "zolc"));
}

// Every accented letter the keyboards give is found by the key it's on.
TEST(NameSearch, EveryLetterOfTheKeyboards) {
  for (int g = 0; g < kbd::LATIN_COUNT; g++) {
    const char base[2] = { kbd::LATIN_BASES[g], 0 };
    char one[5], up[8];
    for (int i = 0; i < kbd::utf8Len(kbd::LATIN_VARIANTS[g]); i++) {
      kbd::utf8At(kbd::LATIN_VARIANTS[g], i, one);
      kbd::toUpperUtf8(one, up, sizeof(up));
      if (!strcmp(one, "·")) { EXPECT_FALSE(matches(one, base)) << "a sign, no letter"; continue; }
      EXPECT_TRUE(matches(one, base)) << one;
      EXPECT_TRUE(matches(up, base)) << up;
    }
  }
}

// A name cut in the middle of a letter, an emoji: no reading past the end.
TEST(NameSearch, BrokenTextEnds) {
  EXPECT_FALSE(matches("ab\xC5", "z"));
  EXPECT_FALSE(matches("ab\xE2\x82", "z"));
  EXPECT_TRUE(matches("\xF0\x9F\x8F\x94 Hill", "hill"));
  std::string longest(200, 'x');
  EXPECT_TRUE(matches(longest.c_str(), longest.c_str()));
}

TEST(NameSearch, OrderOfNames) {
  using namesearch::compare;
  EXPECT_LT(compare("alfa", "Beta"), 0);
  EXPECT_LT(compare("Lodz", "\xC5\x81ukasz"), 0) << "Ł among the Ls";
  EXPECT_LT(compare("\xC5\x81ukasz", "Mike"), 0);
  EXPECT_LT(compare("\xF0\x9F\x8F\x94 Alfa", "Beta"), 0) << "the emoji doesn't count";
  EXPECT_LT(compare("Ann", "Anna"), 0);
  EXPECT_GT(compare("Anna", "Ann"), 0);
  EXPECT_LT(compare("2nd", "Ann"), 0);
  EXPECT_EQ(compare("Ann", "Ann"), 0);
  EXPECT_NE(compare("Ann", "ann"), 0) << "one order for any two";
  EXPECT_EQ(compare("ann", "Ann") < 0, compare("Ann", "ann") > 0);
  EXPECT_NE(compare("\xF0\x9F\x8F\x94", ""), 0);
  EXPECT_LT(compare("", "a"), 0);
}

TEST(NameSearch, SpacesAroundDropped) {
  char t[namesearch::TEXT_MAX + 1];
  namesearch::clean(t, sizeof(t), "  ann b ");
  EXPECT_STREQ(t, "ann b");
  namesearch::clean(t, sizeof(t), "   ");
  EXPECT_STREQ(t, "");
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
