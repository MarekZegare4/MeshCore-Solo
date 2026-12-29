#pragma once
// Who is in the air, from what they say of themselves on 868.2 MHz. No
// hardware in it (AirRadio.h has that): test/test_air.
//
//   adsl()      ADS-L 4 SRD-860 (EASA): gliders, ultralights, drones
//   fanet()     FANET: paragliders and hang gliders, their names, people on
//               the ground, weather stations at take-offs
//   Table       everyone heard, one entry each
//
// FLARM's own protocol is encrypted, and not read.
#include <math.h>
#include <stdint.h>
#include <string.h>

namespace air {

enum Kind : uint8_t {
  UNKNOWN, PLANE, HEAVY, HELI, GLIDER, BALLOON, ULTRALIGHT, HANG, PARA, CHUTE, DRONE, MODEL, PARAMOTOR,
  PERSON,                       // on the ground, or a vehicle
  STATION                       // the weather at a place
};
enum Trouble : uint8_t { FINE, TECHNICAL, MEDICAL, DISTRESS };

static const int32_t NOWHERE = INT32_MIN;
static const int16_t NO_ALT = INT16_MIN;

struct Report {                 // one packet's
  uint32_t id;                  // 24 bits
  bool random;                  // made up for this flight: nobody else's by the same number
  bool adsl;
  Kind kind;
  Trouble trouble;
  bool ground;                  // standing
  bool placed;
  char name[21];                // "": none in this one
  int32_t lat, lon;             // degrees * 1e6
  int32_t alt;                  // m, NO_ALT; ADS-L's is over the ellipsoid
  float speed, climb;           // m/s, NAN
  int16_t track;                // degrees, -1
  int16_t wind_from;            // a station's, degrees, -1
  float wind, gust, celsius;    // m/s, NAN
};

static inline void blank(Report& r) {
  memset(&r, 0, sizeof(r));
  r.alt = NO_ALT;
  r.track = r.wind_from = -1;
  r.speed = r.climb = r.wind = r.gust = r.celsius = NAN;
}
static inline int32_t sign24(uint32_t v) { return (int32_t)(v << 8) >> 8; }
// Both protocols count alike: a step is 1/93206 and 1/46603 of a degree.
static inline void place(Report& r, uint32_t lat, uint32_t lon) {
  r.lat = (int32_t)lround(sign24(lat) * (1e6 / 93206));
  r.lon = (int32_t)lround(sign24(lon) * (1e6 / 46603));
  r.placed = r.lat >= -90000000 && r.lat <= 90000000 && r.lon >= -180000000 && r.lon <= 180000000 && (r.lat || r.lon);
}

// ── ADS-L ───────────────────────────────────────────────────────────────────
struct Adsl {
  // On the air each bit is two halves, 1 as 01 and 0 as 10. The radio looks for
  // the end of the preamble and the sync word in halves, and hands over what
  // follows it: the length, a header, five words, three bytes of check.
  static const int BYTES = 25, HALVES = 2 * BYTES;
  static const uint8_t* sync() { static const uint8_t S[5] = { 0x99, 0x95, 0xA6, 0x9A, 0x65 }; return S; }

  static uint32_t crc(const uint8_t* d, int n) {   // Mode S's
    uint32_t c = 0;
    while (n--) {
      c ^= (uint32_t)*d++ << 16;
      for (int i = 0; i < 8; i++) c = c & 0x800000 ? (c << 1 ^ 0xFFF409) & 0xFFFFFF : c << 1 & 0xFFFFFF;
    }
    return c;
  }
  // XXTEA with a key of zeros, 6 rounds: scrambling, not a secret.
  static uint32_t mix(uint32_t z, uint32_t y, uint32_t sum) { return ((z >> 5 ^ y << 2) + (y >> 3 ^ z << 4)) ^ ((sum ^ y) + z); }
  static void unscramble(uint32_t* v, int n) {
    for (uint32_t sum = 6 * 0x9E3779B9u; sum; sum -= 0x9E3779B9u)
      for (int p = n - 1; p >= 0; p--) v[p] -= mix(v[(p + n - 1) % n], v[(p + 1) % n], sum);
  }
  static void scramble(uint32_t* v, int n) {
    uint32_t sum = 0;
    for (int q = 0; q < 6; q++) {
      sum += 0x9E3779B9u;
      for (int p = 0; p < n; p++) v[p] += mix(v[(p + n - 1) % n], v[(p + 1) % n], sum);
    }
  }
  static uint32_t bits(const uint8_t* d, int at, int n) {
    uint32_t v = 0;
    for (int i = 0; i < n; i++) v |= (uint32_t)(d[(at + i) / 8] >> ((at + i) % 8) & 1) << i;
    return v;
  }
  // Two bits of exponent, n of base.
  static uint32_t expo(uint32_t v, int n) { return ((1u << n) + (v & ((1u << n) - 1))) * (1u << (v >> n)) - (1u << n); }

  // False: damaged beyond help, or nothing in it about anybody.
  static bool read(const uint8_t* halves, int n, Report& r) {
    if (n < HALVES) return false;
    // Two halves alike are a bit lost, and which it was is found by the check.
    static const int LOST = 8;
    uint8_t d[BYTES] = {};
    int lost[LOST], k = 0;
    for (int i = 0; i < BYTES * 8; i++) {
      const int h = halves[i / 4] >> (6 - 2 * (i % 4)) & 3;
      if (h == 1) d[i / 8] |= 0x80 >> i % 8;
      else if (h != 2 && i >= 8) { if (k == LOST) return false; lost[k++] = i; }   // the length: it's always the same
    }
    bool good = false;
    for (int c = 0; c < 1 << k && !good; c++) {
      for (int i = 0; i < k; i++) { const uint8_t m = 0x80 >> lost[i] % 8; if (c >> i & 1) d[lost[i] / 8] |= m; else d[lost[i] / 8] &= ~m; }
      good = crc(d + 1, BYTES - 1) == 0;             // its own check included
    }
    return good && open(d + 1, r);
  }

  // `p`: the header and its 20 bytes.
  static bool open(const uint8_t* p, Report& r) {
    const int key = p[0] >> 5 & 3;
    if ((p[0] & 15) > 1 || p[0] >> 7 || key == 1 || key == 2) return false;
    uint32_t w[5];
    memcpy(w, p + 1, 20);
    if (!key) unscramble(w, 5);
    uint8_t d[20];
    memcpy(d, w, 20);
    if (d[0] != 2) return false;                      // only where they are
    blank(r);
    r.adsl = true;
    r.random = bits(d, 8, 6) == 0;
    r.id = bits(d, 14, 24);
    const uint8_t* t = d + 5;
    r.ground = bits(t, 6, 2) == 1;
    static const Kind KINDS[] = { UNKNOWN, PLANE, HEAVY, HELI, GLIDER, BALLOON, ULTRALIGHT, PARA, CHUTE, HELI, HELI, DRONE, DRONE, DRONE, MODEL, HELI, HANG, PARAMOTOR };
    const uint32_t cat = bits(t, 8, 5), help = bits(t, 13, 3);
    r.kind = cat < sizeof(KINDS) ? KINDS[cat] : UNKNOWN;
    r.trouble = help == 3 ? MEDICAL : help == 2 || help == 5 || help == 6 ? DISTRESS : help == 4 ? TECHNICAL : FINE;
    if (bits(t, 16, 24) != 0x800000) place(r, bits(t, 16, 24), bits(t, 40, 24));
    const uint32_t v = bits(t, 64, 8), h = bits(t, 72, 14), c = bits(t, 86, 9);
    if (v != 0xFF) r.speed = expo(v, 6) * 0.25f;
    if (h != 0x3FFF) r.alt = (int32_t)expo(h, 12) - 320;
    if (c != 0x1FF) r.climb = expo(c & 0xFF, 6) * (c & 0x100 ? -0.125f : 0.125f);
    if (v && v != 0xFF) r.track = (int16_t)(bits(t, 95, 9) * 360 / 512);
    return true;
  }
};

// ── FANET ───────────────────────────────────────────────────────────────────
struct Fanet {
  static uint32_t u24(const uint8_t* p) { return p[0] | p[1] << 8 | (uint32_t)p[2] << 16; }
  // Seven bits and one that makes them `times` as much.
  static int scaled(uint8_t b, int times, bool sign) {
    const int v = sign ? (int8_t)(b << 1) >> 1 : b & 0x7F;
    return b & 0x80 ? v * times : v;
  }
  static bool read(const uint8_t* p, int n, Report& r) {
    if (n < 4) return false;
    blank(r);
    const int type = p[0] & 0x3F;
    r.id = (uint32_t)p[1] << 16 | p[2] | p[3] << 8;
    if (p[1] == 0 || p[1] >= 0xFE) return false;
    int at = 4;
    if (p[0] & 0x80) {
      if (n < 5) return false;
      const uint8_t e = p[4];
      at = 5 + (e & 0x20 ? 3 : 0) + (e & 0x10 ? 4 : 0);
    }
    const uint8_t* d = p + at;
    n -= at;
    switch (type) {
      case 1: {                                       // flying
        if (n < 11) return false;
        static const Kind KINDS[] = { UNKNOWN, PARA, HANG, BALLOON, GLIDER, PLANE, HELI, DRONE };
        place(r, u24(d), u24(d + 3));
        const int a = d[6] | d[7] << 8;
        r.kind = KINDS[a >> 12 & 7];
        r.alt = (a & 0x7FF) * (a & 0x800 ? 4 : 1);
        r.speed = scaled(d[8], 5, false) * (0.5f / 3.6f);
        r.climb = scaled(d[9], 5, true) * 0.1f;
        r.track = (int16_t)(d[10] * 360 / 256);
        return r.placed;
      }
      case 2:
        if (n < 1) return false;
        text(r.name, d, n);
        return r.name[0];
      case 4: return station(d, n, r);
      case 7: {
        if (n < 7) return false;
        place(r, u24(d), u24(d + 3));
        const int what = d[6] >> 4;
        r.kind = PERSON;
        r.ground = true;
        r.trouble = what == 12 ? TECHNICAL : what == 13 ? MEDICAL : what >= 14 ? DISTRESS : FINE;
        return r.placed;
      }
    }
    return false;
  }
private:
  static bool station(const uint8_t* d, int n, Report& r) {
    const uint8_t has = n > 0 ? d[0] : 0;
    int at = has & 1 ? 2 : 1;
    if (!(has & 0x7A) || n < at + 6) return false;    // a gateway without the weather is nobody to look at
    place(r, u24(d + at), u24(d + at + 3));
    at += 6;
    r.kind = STATION;
    r.ground = true;
    if (has & 0x40) { if (n < at + 1) return false; r.celsius = (int8_t)d[at] * 0.5f; at++; }
    if (has & 0x20) {
      if (n < at + 3) return false;
      r.wind_from = (int16_t)(d[at] * 360 / 256);
      r.wind = scaled(d[at + 1], 5, false) * (0.2f / 3.6f);
      r.gust = scaled(d[at + 2], 5, false) * (0.2f / 3.6f);
    }
    return r.placed;
  }
  // Whole UTF-8 characters, no control ones.
  static void text(char out[21], const uint8_t* s, int n) {
    int k = 0;
    for (int i = 0; i < n && s[i];) {
      const uint8_t c = s[i];
      const int len = c < 0x80 ? 1 : c >= 0xC2 && c < 0xE0 ? 2 : c >= 0xE0 && c < 0xF0 ? 3 : c >= 0xF0 && c < 0xF5 ? 4 : 0;
      bool whole = len && i + len <= n && !(c < 0x20 || c == 0x7F);
      for (int j = 1; whole && j < len; j++) if ((s[i + j] & 0xC0) != 0x80) whole = false;
      if (!whole) { i++; continue; }
      if (k + len > 20) break;
      memcpy(out + k, s + i, len);
      k += len;
      i += len;
    }
    while (k && out[k - 1] == ' ') k--;
    out[k] = '\0';
  }
};

// ── Everyone heard ──────────────────────────────────────────────────────────
struct Craft {
  Report is;                    // the last of each thing said
  uint32_t ms, placed_ms;       // heard, and its place
  float rssi;
  static const int WAY = 6;
  int32_t was[WAY][2];          // where it was, the last first
  uint32_t was_ms;
  uint8_t ways;
};

class Table {
public:
  static const int MAX = 40;
  static const uint32_t GONE_MS = 180000, STATION_GONE_MS = 900000, OLD_MS = 30000, WAY_MS = 8000;

  int count() const { return _n; }
  Craft& at(int i) { return _c[i]; }
  const Craft& at(int i) const { return _c[i]; }
  void clear() { _n = 0; }
  int find(uint32_t id, bool random) const {
    for (int i = 0; i < _n; i++) if (_c[i].is.id == id && _c[i].is.random == random) return i;
    return -1;
  }

  // `geoid`: how far the sea lies over the ellipsoid here, m. Returns whose it
  // was, -1: somebody without a place yet and no room.
  int add(const Report& r, uint32_t now, float rssi, float geoid) {
    int i = find(r.id, r.random);
    if (i < 0) {
      if (_n < MAX) i = _n++;
      else { i = 0; for (int k = 1; k < _n; k++) if (now - _c[k].ms > now - _c[i].ms) i = k; }
      memset(&_c[i], 0, sizeof(Craft));
      blank(_c[i].is);
      _c[i].is.id = r.id;
      _c[i].is.random = r.random;
    }
    Craft& c = _c[i];
    Report& s = c.is;
    c.ms = now;
    c.rssi = rssi;
    if (r.name[0]) strcpy(s.name, r.name);
    if (!r.placed) return i;
    if (s.placed && !s.ground && (!c.ways || now - c.was_ms >= WAY_MS)) {
      memmove(c.was[1], c.was[0], sizeof(c.was[0]) * (Craft::WAY - 1));
      c.was[0][0] = s.lat;
      c.was[0][1] = s.lon;
      c.was_ms = now;
      if (c.ways < Craft::WAY) c.ways++;
    }
    char name[21];
    strcpy(name, s.name);
    const Kind kind = r.kind == UNKNOWN ? s.kind : r.kind;
    s = r;
    strcpy(s.name, name);
    s.kind = kind;
    if (r.adsl && r.alt != NO_ALT) s.alt = r.alt - (int32_t)lroundf(geoid);
    c.placed_ms = now;
    return i;
  }
  static bool old(const Craft& c, uint32_t now) { return now - c.ms > (c.is.kind == STATION ? STATION_GONE_MS / 3 : OLD_MS); }
  // Those not heard for long; true: somebody went.
  bool expire(uint32_t now) {
    int k = 0;
    for (int i = 0; i < _n; i++) {
      if (now - _c[i].ms > (_c[i].is.kind == STATION ? STATION_GONE_MS : GONE_MS)) continue;
      if (k != i) _c[k] = _c[i];
      k++;
    }
    const bool went = k != _n;
    _n = k;
    return went;
  }
private:
  Craft _c[MAX];
  int _n = 0;
};

// ── Which of the two is listened to ─────────────────────────────────────────
// ADS-L comes every second, FANET every five or more.
class Turns {
public:
  enum Set : uint8_t { BOTH, ONLY_ADSL, ONLY_FANET };
  static const uint32_t ADSL_MS = 4200, FANET_MS = 8200;
  void begin(Set s, uint32_t now) { _set = s; _adsl = s != ONLY_FANET; _from = now; }
  bool adsl() const { return _adsl; }
  bool tick(uint32_t now) {   // true: the other one now
    if (_set != BOTH || now - _from < (_adsl ? ADSL_MS : FANET_MS)) return false;
    _adsl = !_adsl;
    _from = now;
    return true;
  }
private:
  Set _set = BOTH;
  bool _adsl = true;
  uint32_t _from = 0;
};

}  // namespace air
