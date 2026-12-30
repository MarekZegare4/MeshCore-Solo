#pragma once
// AirTraffic.h the other way round: packets made up for the tests and the
// simulator. Nothing on a device includes it, and nothing sends them.
#include "AirTraffic.h"

namespace air {
namespace pack {

static inline uint32_t expo(uint32_t v, int n) {
  int e = 0;
  while (e < 3 && v >= (1u << (n + e + 1)) - (1u << n)) e++;
  return e << n | ((v + (1u << n)) >> e) - (1u << n);
}
static inline void put(uint8_t* d, int at, int n, uint32_t v) { for (int i = 0; i < n; i++) if (v >> i & 1) d[(at + i) / 8] |= 1 << (at + i) % 8; }

// `table`: whose numbers the address is from; `cat`: ADS-L's own number.
static inline void adsl(const Report& r, int table, int cat, uint8_t halves[Adsl::HALVES], bool clear = false) {
  uint8_t d[20] = {}, b[Adsl::BYTES] = {};
  d[0] = 2;
  put(d, 8, 6, table);
  put(d, 14, 24, r.id);
  uint8_t* t = d + 5;
  put(t, 6, 2, r.ground ? 1 : 2);
  put(t, 8, 5, cat);
  put(t, 13, 3, r.trouble == MEDICAL ? 3 : r.trouble == DISTRESS ? 2 : 1);
  put(t, 16, 24, r.placed ? (uint32_t)lround(r.lat * (93206 / 1e6)) & 0xFFFFFF : 0x800000);
  put(t, 40, 24, r.placed ? (uint32_t)lround(r.lon * (46603 / 1e6)) & 0xFFFFFF : 0);
  put(t, 64, 8, isnan(r.speed) ? 0xFF : expo((uint32_t)lroundf(r.speed * 4), 6));
  put(t, 72, 14, r.alt == NO_ALT ? 0x3FFF : expo(r.alt + 320, 12));
  put(t, 86, 9, isnan(r.climb) ? 0x1FF : expo((uint32_t)lroundf(fabsf(r.climb) * 8), 6) | (r.climb < 0 ? 0x100 : 0));
  put(t, 95, 9, r.track < 0 ? 0 : (uint32_t)(r.track * 512 + 180) / 360 & 511);
  uint32_t w[5];
  memcpy(w, d, 20);
  if (!clear) Adsl::scramble(w, 5);
  b[0] = Adsl::BYTES - 1;
  b[1] = clear ? 0x60 : 0;
  memcpy(b + 2, w, 20);
  const uint32_t c = Adsl::crc(b + 1, 21);
  b[22] = c >> 16; b[23] = c >> 8; b[24] = c;
  memset(halves, 0, Adsl::HALVES);
  for (int i = 0; i < Adsl::BYTES * 8; i++) halves[i / 4] |= (b[i / 8] >> (7 - i % 8) & 1 ? 1 : 2) << (6 - 2 * (i % 4));
}

// ADS-B's: who it is (4), where (11), how it moves (19) or its trouble (28); on the ground, where (7).
static inline void high(uint8_t* m, int at, int n, uint32_t v) { for (int i = 0; i < n; i++) if (v >> (n - 1 - i) & 1) m[(at + i) / 8] |= 0x80 >> (at + i) % 8; }
static inline void seal(uint8_t d[Adsb::BYTES]) {
  d[11] = d[12] = d[13] = 0;
  const uint32_t c = Adsl::crc(d, 11);
  d[11] = c >> 16; d[12] = c >> 8; d[13] = c;
}
static inline void adsb(const Report& r, int what, int cat, bool odd, uint8_t d[Adsb::BYTES]) {
  uint8_t* m = d + 4;
  memset(d, 0, Adsb::BYTES);
  d[0] = 17 << 3 | 5; d[1] = r.id >> 16; d[2] = r.id >> 8; d[3] = r.id;
  high(m, 0, 5, what);
  if (what == 4) {
    high(m, 5, 3, cat);
    for (int i = 0, end = 0; i < 8; i++) { end |= !r.name[i]; high(m, 8 + 6 * i, 6, (uint32_t)(strchr(Adsb::letters(), end ? ' ' : r.name[i]) - Adsb::letters())); }
  } else if (what == 19) {
    const float a = r.track * (float)M_PI / 180, e = r.speed * sinf(a) / Adsb::KNOT, n = r.speed * cosf(a) / Adsb::KNOT, up = r.climb / (64 * 0.3048f / 60);
    high(m, 5, 3, 1);
    high(m, 13, 1, e < 0); high(m, 14, 10, 1 + (uint32_t)lroundf(fabsf(e)));
    high(m, 24, 1, n < 0); high(m, 25, 10, 1 + (uint32_t)lroundf(fabsf(n)));
    high(m, 36, 1, up < 0); high(m, 37, 9, 1 + (uint32_t)lroundf(fabsf(up)));
    if (r.over != NO_ALT) { high(m, 48, 1, r.over < 0); high(m, 49, 7, 1 + (uint32_t)lroundf(fabsf(r.over / 7.62f))); }
  } else if (what == 28) {
    high(m, 5, 3, 1);
    high(m, 8, 3, r.trouble == DISTRESS ? 1 : 0);
  } else {
    if (what == 7) { high(m, 5, 7, 30); if (r.track >= 0) { high(m, 12, 1, 1); high(m, 13, 7, r.track * 128 / 360); } }
    else { const uint32_t a = (uint32_t)lround((r.alt / 0.3048 + 1000) / 25); high(m, 8, 12, a >> 4 << 5 | 0x10 | (a & 15)); }
    const double all = what == 7 ? 90 : 360, lat = r.lat * 1e-6, lon = r.lon * 1e-6, dy = all / (60 - odd);
    const double y = floor(131072 * Cpr::part(lat, dy) / dy + 0.5), at = dy * (y / 131072 + floor(lat / dy));
    const int z = Cpr::zones(at) - odd;
    const double dx = all / (z > 1 ? z : 1), x = floor(131072 * Cpr::part(lon, dx) / dx + 0.5);
    high(m, 21, 1, odd);
    high(m, 22, 17, (uint32_t)y & 131071);
    high(m, 39, 17, (uint32_t)x & 131071);
  }
  seal(d);
}

static inline int fanetHead(uint8_t* p, int type, uint32_t id) { p[0] = type; p[1] = id >> 16; p[2] = id; p[3] = id >> 8; return 4; }
static inline int fanetPlace(uint8_t* p, const Report& r) {
  const uint32_t a = (uint32_t)lround(r.lat * (93206 / 1e6)), o = (uint32_t)lround(r.lon * (46603 / 1e6));
  for (int i = 0; i < 3; i++) { p[i] = a >> 8 * i; p[3 + i] = o >> 8 * i; }
  return 6;
}
static inline uint8_t scaled(int v, int times) { return v >= -64 && v < (times ? 64 : 128) ? v & 0x7F : 0x80 | (v / (times ? times : 5) & 0x7F); }
static inline int fanetFlying(const Report& r, int type, uint8_t* p) {
  int n = fanetHead(p, 1, r.id);
  n += fanetPlace(p + n, r);
  const int a = (r.alt > 2047 ? 0x800 | r.alt / 4 : r.alt) | type << 12 | 0x8000;
  p[n++] = a; p[n++] = a >> 8;
  p[n++] = scaled((int)lroundf(r.speed * 7.2f), 0);
  p[n++] = scaled((int)lroundf(r.climb * 10), 5);
  p[n++] = (uint8_t)(r.track * 256 / 360);
  return n;
}
static inline int fanetName(uint32_t id, const char* name, uint8_t* p) { const int n = fanetHead(p, 2, id); memcpy(p + n, name, strlen(name)); return n + (int)strlen(name); }
static inline int fanetGround(const Report& r, int what, uint8_t* p) { int n = fanetHead(p, 7, r.id); n += fanetPlace(p + n, r); p[n++] = what << 4 | 1; return n; }
static inline int fanetStation(const Report& r, uint8_t* p) {
  int n = fanetHead(p, 4, r.id);
  p[n++] = 0x60;
  n += fanetPlace(p + n, r);
  p[n++] = (uint8_t)(int8_t)lroundf(r.celsius * 2);
  p[n++] = (uint8_t)(r.wind_from * 256 / 360);
  p[n++] = scaled((int)lroundf(r.wind * 18), 0);
  p[n++] = scaled((int)lroundf(r.gust * 18), 0);
  return n;
}

}  // namespace pack
}  // namespace air
