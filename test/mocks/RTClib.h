#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// The part of RTClib's DateTime the GPS provider and its guard use.
class DateTime {
  uint32_t _t = 0;
  static uint32_t days(int y, int m, int d) {   // since 1970-01-01
    y -= m <= 2;
    const int era = y / 400, yoe = y - era * 400;
    const int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return (uint32_t)(era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468);
  }
public:
  DateTime(uint32_t t = 0) : _t(t) { }
  DateTime(uint16_t y, uint8_t mo, uint8_t d, uint8_t h = 0, uint8_t mi = 0, uint8_t s = 0)
    : _t(days(y, mo, d) * 86400u + h * 3600u + mi * 60u + s) { }
  DateTime(const char* date, const char* time) {   // __DATE__, __TIME__
    char mon[4] = { 0 };
    int d = 1, y = 1970, h = 0, mi = 0, s = 0;
    sscanf(date, "%3s %d %d", mon, &d, &y);
    sscanf(time, "%d:%d:%d", &h, &mi, &s);
    const char* names = "JanFebMarAprMayJunJulAugSepOctNovDec";
    const char* at = strstr(names, mon);
    _t = days(y, at ? (int)(at - names) / 3 + 1 : 1, d) * 86400u + h * 3600u + mi * 60u + s;
  }
  uint32_t unixtime() const { return _t; }
};
