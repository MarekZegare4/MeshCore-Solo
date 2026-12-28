#pragma once

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// The times a clock can really be at: from the day this firmware was built to
// ten years on. A time out of it, from wherever it came (a contact, a file, a
// clock chip, the GPS, the app), is a mistake, and must not become the clock's:
// the clock is saved, and goes back only by hand.
namespace clockrange {

// The day of the build (__DATE__, "Mmm dd yyyy"), 00:00 UTC.
inline uint32_t buildDay() {
  static const char M[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
  const char* d = __DATE__;
  int m = 1;
  while (m <= 12 && strncmp(M + 3 * (m - 1), d, 3) != 0) m++;
  int day = atoi(d + 4), y = atoi(d + 7);
  y -= m <= 2;   // days from 1970-01-01 (H. Hinnant's days_from_civil)
  int era = y / 400, yoe = y - era * 400;
  int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return (uint32_t)(era * 146097 + doe - 719468) * 86400UL;
}

inline bool tooLate(uint32_t t) { return t > buildDay() + 3653UL * 86400UL; }

// What the clock should be at a start, from what it says and the time last
// saved (0: none): the later, and no earlier than the build.
inline uint32_t atStart(uint32_t clock, uint32_t saved) {
  uint32_t t = buildDay();
  if (saved > t && !tooLate(saved)) t = saved;
  if (clock > t && !tooLate(clock)) t = clock;
  return t;
}

}
