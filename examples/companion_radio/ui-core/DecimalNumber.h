#pragma once
#include <stdint.h>

// Decimal numbers read the way strtod() reads them: spaces, a sign, digits, a
// point, an exponent. Left out against the C library's: hexadecimal floats,
// "nan", "inf" and errno. SmallStrtod.cpp puts it in the library's place.
//
// The result is the nearest double for up to 15 digits with an exponent within
// +-22 (every coordinate, frequency and voltage there is); beyond that it may be
// a few units off in the last place.
namespace decimal {

inline double power(int n) {   // 10^n, 0..22: all exact as doubles
  static const double P[] = { 1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,  1e8,  1e9,  1e10, 1e11,
                              1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22 };
  return P[n];
}

// `end` (may be null) gets the first character not read, `s` itself if no number is there.
inline double parse(const char* s, char** end) {
  const char* p = s;
  while (*p == ' ' || (*p >= '\t' && *p <= '\r')) p++;
  const bool neg = *p == '-';
  if (*p == '-' || *p == '+') p++;

  uint64_t m = 0;       // the digits, as many as fit
  int32_t ex = 0;       // times ten to this
  bool any = false, point = false;
  for (;; p++) {
    if (*p == '.' && !point) { point = true; continue; }
    if (*p < '0' || *p > '9') break;
    any = true;
    if (m < 1000000000000000000ULL) { m = m * 10 + (uint64_t)(*p - '0'); if (point) ex--; }
    else if (!point) ex++;
  }
  if (!any) { if (end) *end = const_cast<char*>(s); return 0; }

  if (*p == 'e' || *p == 'E') {
    const char* q = p + 1;
    const bool eneg = *q == '-';
    if (*q == '-' || *q == '+') q++;
    if (*q >= '0' && *q <= '9') {
      int32_t e = 0;
      for (; *q >= '0' && *q <= '9'; q++) if (e < 100000) e = e * 10 + (*q - '0');
      ex += eneg ? -e : e;
      p = q;
    }
  }
  if (end) *end = const_cast<char*>(p);

  double v = (double)m;
  if (m) {
    for (int32_t n; ex > 0 && v <= 1.7976931348623157e308; ex -= n) { n = ex > 22 ? 22 : ex; v *= power(n); }
    for (int32_t n; ex < 0 && v > 0; ex += n) { n = ex < -22 ? 22 : -ex; v /= power(n); }
  }
  return neg ? -v : v;
}

}  // namespace decimal
