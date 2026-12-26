#include <gtest/gtest.h>
#include "../../examples/companion_radio/ui-core/DecimalNumber.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>

// DecimalNumber.h against the C library's strtod(): the same value and the same
// place to go on reading from.

static void same(const char* s) {
  char *a, *b;
  const double want = strtod(s, &a), got = decimal::parse(s, &b);
  EXPECT_EQ(got, want) << '"' << s << '"';
  EXPECT_EQ(std::signbit(got), std::signbit(want)) << '"' << s << '"';
  EXPECT_EQ(b - s, a - s) << '"' << s << '"';
}

TEST(DecimalNumber, WhatPeopleAndFilesWrite) {
  for (const char* s : { "0", "-0", "+7", "50.061430", "-122.4194155", "869.525", "0.1", ".5", "5.", "-.25",
                         "007.50", "  12.5", "\t\n3", "12.5km", "1,2", "1.2.3", "1e3", "1E-3", "2.5e+2", "1e", "1e+",
                         "1ex", "3-4", "0.000001", "0e5", "123456789012345", "9007199254740993", "", " ", "-", "+",
                         ".", "-.", "e5", "abc", "--1", "+-1" })
    same(s);
}

TEST(DecimalNumber, EndMayBeNull) { EXPECT_EQ(decimal::parse("1.5", nullptr), 1.5); }

TEST(DecimalNumber, NoHexNanOrInf) {
  char* e;
  EXPECT_EQ(decimal::parse("0x10", &e), 0); EXPECT_STREQ(e, "x10");
  EXPECT_EQ(decimal::parse("nan", &e), 0);  EXPECT_STREQ(e, "nan");
  EXPECT_EQ(decimal::parse("-inf", &e), 0); EXPECT_STREQ(e, "-inf");
}

TEST(DecimalNumber, CoordinatesAndSettingsExactly) {
  std::mt19937 rnd(7);
  char b[64];
  for (int n = 0; n < 200000; n++) {
    const double v = ((int64_t)(((uint64_t)rnd() << 32) | rnd()) >> 12) / 1e9;   // up to +-2.2 million
    snprintf(b, sizeof(b), "%.*f", (int)(rnd() % 9), v);
    same(b);
    if (HasFailure()) return;
  }
}

TEST(DecimalNumber, WideOnesWithinAFewUnits) {
  std::mt19937 rnd(8);
  char b[64];
  for (int n = 0; n < 100000; n++) {
    const double m = 1 + rnd() / 4294967296.0;
    snprintf(b, sizeof(b), "%.17ge%d", m, (int)(rnd() % 580) - 290);
    const double want = strtod(b, nullptr), got = decimal::parse(b, nullptr);
    ASSERT_LE(std::fabs(got - want), std::fabs(want) * 4e-15) << b;
  }
}

TEST(DecimalNumber, FarOutOfRange) {
  EXPECT_TRUE(std::isinf(decimal::parse("1e999", nullptr)));
  EXPECT_TRUE(std::isinf(decimal::parse("-1e99999999999", nullptr)));
  EXPECT_EQ(decimal::parse("1e-999", nullptr), 0);
  EXPECT_EQ(decimal::parse("0e999", nullptr), 0);
  const std::string longest = "0." + std::string(400, '0') + "1";
  EXPECT_EQ(decimal::parse(longest.c_str(), nullptr), 0);
  EXPECT_NEAR(decimal::parse(("1" + std::string(30, '0')).c_str(), nullptr), 1e30, 1e15);
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
