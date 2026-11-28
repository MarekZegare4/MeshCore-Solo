#include <gtest/gtest.h>

#include <cstring>

// Calendar and clock text shared by both UIs (ui-core/CalendarMath.h).
#include "../../examples/companion_radio/ui-core/CalendarMath.h"

TEST(CalendarMath, Hour12) {
  EXPECT_EQ(calmath::hour12(0), 12);    // midnight
  EXPECT_EQ(calmath::hour12(1), 1);
  EXPECT_EQ(calmath::hour12(11), 11);
  EXPECT_EQ(calmath::hour12(12), 12);   // noon
  EXPECT_EQ(calmath::hour12(13), 1);
  EXPECT_EQ(calmath::hour12(23), 11);
}

TEST(CalendarMath, FmtHM) {
  char b[8];
  calmath::fmtHM(b, sizeof(b), 9, 5, false);  EXPECT_STREQ(b, "09:05");
  calmath::fmtHM(b, sizeof(b), 14, 5, false); EXPECT_STREQ(b, "14:05");
  calmath::fmtHM(b, sizeof(b), 14, 5, true);  EXPECT_STREQ(b, "2:05");
  calmath::fmtHM(b, sizeof(b), 0, 30, true);  EXPECT_STREQ(b, "12:30");
}

TEST(CalendarMath, Names) {
  EXPECT_STREQ(calmath::monthAbbr(0), "Jan");
  EXPECT_STREQ(calmath::monthAbbr(11), "Dec");
  EXPECT_STREQ(calmath::wdayAbbr(0), "Sun");   // tm_wday
  EXPECT_STREQ(calmath::wdayAbbr(6), "Sat");
  EXPECT_STREQ(calmath::colHead(0), "Mo");     // a calendar starts on Monday
  EXPECT_STREQ(calmath::colHead(6), "Su");
}

TEST(CalendarMath, DaysIn) {
  EXPECT_EQ(calmath::daysIn(2024 - 1900, 1), 29);   // leap
  EXPECT_EQ(calmath::daysIn(2026 - 1900, 1), 28);
  EXPECT_EQ(calmath::daysIn(2000 - 1900, 1), 29);   // by 400
  EXPECT_EQ(calmath::daysIn(2100 - 1900, 1), 28);   // by 100
  EXPECT_EQ(calmath::daysIn(2026 - 1900, 3), 30);
}

// scanInts reads what sscanf(s, "%d-%d-%d %d:%d:%d") read for the CLI's "time".
TEST(CalendarMath, ScanInts) {
  int v[6] = {};
  EXPECT_EQ(calmath::scanInts("2026-11-14 12:30:05", "-- ::", v, 6), 6);
  EXPECT_EQ(v[0], 2026); EXPECT_EQ(v[1], 11); EXPECT_EQ(v[2], 14);
  EXPECT_EQ(v[3], 12); EXPECT_EQ(v[4], 30); EXPECT_EQ(v[5], 5);
  int w[6] = {};
  EXPECT_EQ(calmath::scanInts("2026-11-14 12:30", "-- ::", w, 6), 5);
  EXPECT_EQ(w[4], 30); EXPECT_EQ(w[5], 0);
  EXPECT_EQ(calmath::scanInts("2026-11-14  12:30", "-- ::", w, 6), 5);   // any blank
  EXPECT_EQ(calmath::scanInts("2026-11-14\t12:30", "-- ::", w, 6), 5);  // a tab is a blank too
  EXPECT_EQ(calmath::scanInts("2026-11-1412:30", "-- ::", w, 6), 3);     // "1412" one int, as sscanf reads it
  EXPECT_EQ(calmath::scanInts("2026/11/14", "-- ::", w, 6), 1);          // a wrong separator stops it
  EXPECT_EQ(calmath::scanInts("soon", "-- ::", w, 6), 0);
  EXPECT_EQ(calmath::scanInts("", "-- ::", w, 6), 0);
  EXPECT_EQ(calmath::scanInts(" -5-+3", "-", w, 2), 2);                  // signs and a leading blank, as %d
  EXPECT_EQ(w[0], -5); EXPECT_EQ(w[1], 3);
  EXPECT_EQ(calmath::scanInts("1-2-3", "--", w, 2), 2);                  // stops at max
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
