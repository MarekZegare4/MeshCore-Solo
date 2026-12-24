#pragma once
// A month's calendar, shared by both UIs: its length, the column (0 = Monday)
// its 1st falls in, how many weeks it spans, and the days left in it the
// alarm goes off on. ui-new draws it on e-ink (CalendarView.h), ui-lvgl in
// Clock > Calendar.

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "../i18n/I18n.h"

namespace calmath {

// The ints of a date or time typed as "2026-11-14 12:30:05": what
// sscanf(s, "%d-%d-%d %d:%d:%d") reads, for one-character separators (`seps`,
// one after each int but the last; ' ' takes any blank, as in a scanf format),
// without the scanf family in the build (~1.7 KB on the nRF52). The count read.
inline int scanInts(const char* s, const char* seps, int* out, int max) {
  int n = 0;
  while (n < max) {
    char* e;
    const long v = strtol(s, &e, 10);   // skips leading blanks, as %d
    if (e == s) break;
    out[n++] = (int)v;
    s = e;
    const char sep = seps[n - 1];
    if (n == max || !sep) break;
    if (sep != ' ') {
      if (*s != sep) break;
      s++;
    }
  }
  return n;
}

// Names, in the UI's language.
inline const char* monthAbbr(int mon) {   // 0 = January, as tm_mon
  static const char* const M[] = { TRN("Jan"), TRN("Feb"), TRN("Mar"), TRN("Apr"), TRN("May"), TRN("Jun"),
                                   TRN("Jul"), TRN("Aug"), TRN("Sep"), TRN("Oct"), TRN("Nov"), TRN("Dec") };
  return i18n::tr(M[((mon % 12) + 12) % 12]);
}
inline const char* wdayAbbr(int wday) {   // 0 = Sunday, as tm_wday
  static const char* const W[] = { TRN("Sun"), TRN("Mon"), TRN("Tue"), TRN("Wed"), TRN("Thu"), TRN("Fri"), TRN("Sat") };
  return i18n::tr(W[((wday % 7) + 7) % 7]);
}
inline const char* colHead(int col) {     // a calendar's column, 0 = Monday
  static const char* const C[] = { TRN("Mo"), TRN("Tu"), TRN("We"), TRN("Th"), TRN("Fr"), TRN("Sa"), TRN("Su") };
  return i18n::tr(C[((col % 7) + 7) % 7]);
}

// The hour on a 12-hour clock: 0 and 12 are 12. AM before noon.
inline int hour12(int h) { h %= 12; return h ? h : 12; }
// "14:05", or "2:05" on a 12-hour clock (where AM/PM goes is the caller's).
inline int fmtHM(char* b, size_t n, int hour, int min, bool h12) {
  return h12 ? snprintf(b, n, "%d:%02d", hour12(hour), min) : snprintf(b, n, "%02d:%02d", hour, min);
}

inline int daysIn(int year, int mon) {   // mon 0..11, year as in tm (since 1900)
  static const uint8_t D[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
  const int y = year + 1900;
  const bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
  return D[mon] + (mon == 1 && leap ? 1 : 0);
}
// The column (0 = Monday) the 1st falls in.
inline int firstCol(const struct tm& t) {
  const int wday1 = ((t.tm_wday - (t.tm_mday - 1)) % 7 + 7) % 7;   // 0 = Sunday
  return (wday1 + 6) % 7;
}
inline int weeks(const struct tm& t) { return (firstCol(t) + daysIn(t.tm_year, t.tm_mon) + 6) / 7; }

// The days left this month the alarm goes off on, bit (day - 1) each: the
// repeat days (`mask`: bit per tm_wday), or a one-shot's next (today or
// tomorrow). `t` is the local time now.
inline uint32_t alarmDays(const struct tm& t, bool on, uint8_t mask, int hour, int min) {
  if (!on) return 0;
  const int n = daysIn(t.tm_year, t.tm_mon);
  const bool passed = t.tm_hour * 60 + t.tm_min >= hour * 60 + min;
  uint32_t days = 0;
  for (int day = t.tm_mday; day <= n; day++) {
    if (day == t.tm_mday && passed) continue;
    const int wday = (t.tm_wday + day - t.tm_mday) % 7;
    if (mask ? (mask & (1 << wday)) : true) {
      days |= 1UL << (day - 1);
      if (!mask) break;   // one-shot: only the next
    }
  }
  return days;
}

}  // namespace calmath
