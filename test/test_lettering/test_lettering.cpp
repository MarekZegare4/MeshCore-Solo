#include <gtest/gtest.h>

// The splash's version and build date (ui-core/Lettering.h).
#define FIRMWARE_VERSION "v2.4.0-abc1234"
#define FIRMWARE_BUILD_DATE "28-Nov-2026"
#include "../../examples/companion_radio/ui-core/Lettering.h"

static std::string digits(const char* d) {
  char b[24];
  lettering::dateDigits(d, b, sizeof(b));
  return b;
}

TEST(Lettering, DateDigits) {
  EXPECT_EQ(digits("26-Sep-2026"), "2026-09-26");   // build.sh
  EXPECT_EQ(digits("Sep 26 2026"), "2026-09-26");   // __DATE__
  EXPECT_EQ(digits("Nov  8 2026"), "2026-11-08");   // __DATE__, a one-digit day
  EXPECT_EQ(digits("1-Jan-2027"), "2027-01-01");
  EXPECT_EQ(digits("Dec 31 2026"), "2026-12-31");
}

TEST(Lettering, DateDigitsPassThrough) {
  EXPECT_EQ(digits("2026-11-28"), "2026-11-28");    // not a month: as it is
  EXPECT_EQ(digits("26-Foo-2026"), "26-Foo-2026");
  EXPECT_EQ(digits("26-anM-2026"), "26-anM-2026");  // across two month names
  EXPECT_EQ(digits("Sep 26"), "Sep 26");             // no year
  EXPECT_EQ(digits("unknown"), "unknown");
  EXPECT_EQ(digits(""), "");
}

TEST(Lettering, BuildAndVersion) {
  char b[24];
  lettering::buildDate(b, sizeof(b));
  EXPECT_STREQ(b, "2026-11-28");
  lettering::soloVersion(b, sizeof(b));
  EXPECT_STREQ(b, "v2.4.0");
}

// A stroke's edge, as drawn (SLANT added), doesn't step out for one row and
// back: the v's left stroke did on the row before the slant's last step. The
// 1's flag is the one shape that does it on purpose (its tip, then the stem).
TEST(Lettering, NoOneRowJog) {
  using namespace lettering;
  for (const PixGlyph& g : GLYPHS) {
    for (int side = 0; side < 2; side++) {
      int e[LOGO_H];
      for (int i = 0; i < LOGO_H; i++) {
        const char* r = g.rows[i];
        const char* first = strchr(r, '#');
        const char* last = strrchr(r, '#');
        e[i] = first ? (int)((side ? last : first) - r) + SLANT[i] : -1;
      }
      for (int i = 1; i + 1 < LOGO_H; i++) {
        if (e[i - 1] < 0 || e[i] < 0 || e[i + 1] < 0) continue;
        if (g.c == '1' && side == 0 && i == 2) continue;
        EXPECT_FALSE(e[i - 1] == e[i + 1] && e[i] != e[i - 1])
            << "'" << g.c << "' " << (side ? "right" : "left") << " edge, row " << i << ": " << e[i - 1] << ", "
            << e[i] << ", " << e[i + 1];
      }
    }
  }
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
