#pragma once
// Who is in the air, from what they say of themselves. No hardware in it (the
// board's target.cpp has that): test/test_air.
//
//   adsb()      ADS-B on 1090 MHz: airliners and most other aircraft
//   adsl()      ADS-L 4 SRD-860 (EASA), 868.2 MHz: gliders, ultralights, drones
//   fanet()     FANET, 868.2 MHz: paragliders and hang gliders, their names, people on
//               the ground, weather stations at take-offs
//   RemoteId    drones, by WiFi and Bluetooth (RemoteId.h)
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
enum Proto : uint8_t { FANET, ADSL, ADSB, PROTOS };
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
  // ADS-B says one thing at a time, and its place takes another to read (Cpr):
  bool adsb;
  bool mended;                  // a bit of it was: only of somebody known already
  bool tells;                   // `trouble` is in this one
  bool baro;                    // `alt` by the air pressure, on a standard day
  int16_t over;                 // the ellipsoid's height less that one, m, NO_ALT
  uint8_t cpr;                  // 0 no place in it, 1 the even kind, 2 the odd
  uint32_t cpr_lat, cpr_lon;    // 17 bits
  // Remote ID (RemoteId.h):
  bool remote;
  bool takeoff;                 // the pilot's place is where it took off
  int32_t pilot_lat, pilot_lon; // degrees * 1e6, NOWHERE
};

static inline void blank(Report& r) {
  memset(&r, 0, sizeof(r));
  r.alt = NO_ALT;
  r.over = NO_ALT;
  r.track = r.wind_from = -1;
  r.pilot_lat = r.pilot_lon = NOWHERE;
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

// ── ADS-B ───────────────────────────────────────────────────────────────────
// Where an aircraft is, from 17 bits each way: which of the many places they fit
// is told by one near by, or by an even and an odd one together.
struct Cpr {
  static double part(double a, double b) { return a - b * floor(a / b); }
  static int zones(double lat) {                      // of longitude, at a latitude
    lat = fabs(lat);
    if (lat >= 87) return lat > 87 ? 1 : 2;
    const double c = cos(lat * M_PI / 180);
    return (int)floor(2 * M_PI / acos(1 - (1 - cos(M_PI / 30)) / (c * c)));
  }
  static bool put(double lat, double lon, int32_t& la, int32_t& lo) {
    if (lon >= 180) lon -= 360; else if (lon < -180) lon += 360;
    if (lat < -90 || lat > 90) return false;
    la = (int32_t)lround(lat * 1e6);
    lo = (int32_t)lround(lon * 1e6);
    return true;
  }
  // `ref`: within some 330 km of it, 80 for one on the ground.
  static bool near(const Report& r, const int32_t ref[2], int32_t& la, int32_t& lo) {
    const int odd = r.cpr == 2;
    const double all = r.ground ? 90 : 360, y = r.cpr_lat / 131072.0, x = r.cpr_lon / 131072.0, a = ref[0] * 1e-6, o = ref[1] * 1e-6;
    const double dy = all / (60 - odd), lat = dy * (floor(a / dy) + floor(0.5 + part(a, dy) / dy - y) + y);
    const int n = zones(lat) - odd;
    const double dx = all / (n > 1 ? n : 1), lon = dx * (floor(o / dx) + floor(0.5 + part(o, dx) / dx - x) + x);
    return put(lat, lon, la, lo);
  }
  // Both kinds, ten seconds apart at most, of one in the air; the place is the last one's.
  static bool pair(const uint32_t even[2], const uint32_t odd[2], bool last_odd, int32_t& la, int32_t& lo) {
    const double y0 = even[0] / 131072.0, y1 = odd[0] / 131072.0, x0 = even[1] / 131072.0, x1 = odd[1] / 131072.0;
    const double j = floor(59 * y0 - 60 * y1 + 0.5);
    double lat0 = 6 * (part(j, 60) + y0), lat1 = 360.0 / 59 * (part(j, 59) + y1);
    if (lat0 >= 270) lat0 -= 360;
    if (lat1 >= 270) lat1 -= 360;
    const int n = zones(lat0);
    if (n != zones(lat1)) return false;               // passed from one to the next between them
    const double m = floor(x0 * (n - 1) - x1 * n + 0.5);
    const int k = n - last_odd > 1 ? n - last_odd : 1;
    return put(last_odd ? lat1 : lat0, 360.0 / k * (part(m, k) + (last_odd ? x1 : x0)), la, lo);
  }
};
struct Adsb {
  // The radio finds the four pulses in front, puts the halves together and hands
  // over the bytes after them.
  static const int BYTES = 14;

  static bool read(const uint8_t* p, int n, Report& r) {
    if (n < BYTES || !whose(p[0])) return false;
    uint8_t d[BYTES];
    memcpy(d, p, BYTES);
    const uint32_t c = Adsl::crc(d, BYTES);
    if (!c) return open(d, r);
    // One bit the other way round leaves a check of its own.
    uint32_t e = 0xFFF409;                            // the last bit's
    for (int i = BYTES * 8 - 1; i >= 0; i--) {
      if (e == c) {
        d[i / 8] ^= 0x80 >> i % 8;
        if (!whose(d[0]) || !open(d, r)) return false;
        r.mended = true;
        return true;
      }
      e = e & 0x800000 ? (e << 1 ^ 0xFFF409) & 0xFFFFFF : e << 1;
    }
    return false;
  }
  static bool whose(uint8_t b) { return b >> 3 == 17 || (b >> 3 == 18 && (b & 7) < 2); }

  // False: nothing in it to show.
  static bool open(const uint8_t* d, Report& r) {
    blank(r);
    r.adsb = true;
    r.id = (uint32_t)d[1] << 16 | d[2] << 8 | d[3];
    r.random = (d[0] >> 3) == 18 && (d[0] & 7) == 1;   // not a number of its own
    const uint8_t* m = d + 4;
    const int type = m[0] >> 3, sub = m[0] & 7;
    if (type >= 1 && type <= 4) { r.kind = kind(type, sub); name(r.name, m); return r.name[0] || r.kind != UNKNOWN; }
    if (type >= 5 && type <= 8) {                     // on the ground
      r.ground = true;
      const int v = bits(m, 5, 7);
      r.speed = taxi(v);
      if (bits(m, 12, 1)) r.track = (int16_t)(bits(m, 13, 7) * 360 / 128);
      return cpr(m, r);
    }
    if ((type >= 9 && type <= 18) || (type >= 20 && type <= 22)) {
      const int a = bits(m, 8, 12);
      r.baro = type <= 18;
      if (a & 0x10) r.alt = feet(((a >> 5 << 4) | (a & 15)) * 25 - 1000);   // by hundreds: only old ones, not read
      return cpr(m, r);
    }
    if (type == 19 && sub >= 1 && sub <= 4) {
      const int a = bits(m, 14, 10), b = bits(m, 25, 10), times = sub & 1 ? 1 : 4, up = bits(m, 37, 9), o = bits(m, 49, 7);
      if (sub <= 2 && a && b) {                       // over the ground
        const float e = (a - 1) * (bits(m, 13, 1) ? -1 : 1), n = (b - 1) * (bits(m, 24, 1) ? -1 : 1);
        r.speed = hypotf(e, n) * times * KNOT;
        if (e || n) r.track = (int16_t)(((int)lroundf(atan2f(e, n) * 180 / (float)M_PI) + 360) % 360);
      } else if (sub > 2) {                           // through the air, better than nothing
        if (bits(m, 13, 1)) r.track = (int16_t)(a * 360 / 1024);
        if (b) r.speed = (b - 1) * times * KNOT;
      }
      if (up) r.climb = (up - 1) * (bits(m, 36, 1) ? -1 : 1) * (64 * 0.3048f / 60);
      if (o) r.over = (int16_t)feet((o - 1) * (bits(m, 48, 1) ? -25 : 25));
      return true;
    }
    if (type == 28 && sub == 1) {
      const int e = bits(m, 8, 3);                    // 2 is an air ambulance at work
      r.tells = true;
      r.trouble = e == 1 || e == 5 || e == 6 ? DISTRESS : e == 3 || e == 4 ? TECHNICAL : FINE;
      return true;
    }
    return false;
  }
  static uint32_t bits(const uint8_t* m, int at, int n) {   // the highest first
    uint32_t v = 0;
    for (int i = at; i < at + n; i++) v = v << 1 | (m[i / 8] >> (7 - i % 8) & 1);
    return v;
  }
  static constexpr float KNOT = 0.514444f;
  static const char* letters() { return "#ABCDEFGHIJKLMNOPQRSTUVWXYZ##### ###############0123456789######"; }
private:
  static int32_t feet(int32_t v) { return (int32_t)lround(v * 0.3048); }
  static bool cpr(const uint8_t* m, Report& r) {
    r.cpr = 1 + bits(m, 21, 1);
    r.cpr_lat = bits(m, 22, 17);
    r.cpr_lon = bits(m, 39, 17);
    return r.cpr_lat || r.cpr_lon;
  }
  static Kind kind(int type, int sub) {
    static const Kind AIR[] = { UNKNOWN, PLANE, PLANE, HEAVY, HEAVY, HEAVY, PLANE, HELI }, LIGHT[] = { UNKNOWN, GLIDER, BALLOON, CHUTE, ULTRALIGHT, UNKNOWN, DRONE, UNKNOWN };
    return type == 4 ? AIR[sub] : type == 3 ? LIGHT[sub] : type == 2 && (sub == 1 || sub == 3) ? PERSON : UNKNOWN;
  }
  static void name(char out[21], const uint8_t* m) {
    int k = 0;
    for (int i = 0; i < 8; i++) { const char c = letters()[bits(m, 8 + 6 * i, 6)]; if (c != '#') out[k++] = c; }
    while (k && out[k - 1] == ' ') k--;
    out[k] = '\0';
  }
  static float taxi(int v) {                          // in steps that grow
    if (v < 1 || v > 124) return NAN;
    if (v == 1) return 0;
    const float kt = v < 9 ? 0.125f * (v - 1) : v < 13 ? 1 + 0.25f * (v - 9) : v < 39 ? 2 + 0.5f * (v - 13) : v < 94 ? 15 + (v - 39) : v < 109 ? 70 + 2 * (v - 94) : v < 124 ? 100 + 5 * (v - 109) : 175;
    return kt * KNOT;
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
  uint32_t half[2][2], half_ms[2];   // ADS-B: the last even and odd place, not read alone
  uint32_t trouble_ms;
};

class Table {
public:
  static const int MAX = 60;
  static const uint32_t GONE_MS = 180000, STATION_GONE_MS = 900000, OLD_MS = 30000, WAY_MS = 8000, PAIR_MS = 10000, TROUBLE_MS = 60000;

  int count() const { return _n; }
  Craft& at(int i) { return _c[i]; }
  const Craft& at(int i) const { return _c[i]; }
  void clear() { _n = 0; }
  int find(uint32_t id, bool random) const {
    for (int i = 0; i < _n; i++) if (_c[i].is.id == id && _c[i].is.random == random) return i;
    return -1;
  }

  // `geoid`: how far the sea lies over the ellipsoid here, m. `me`: where you
  // are, which ADS-B's places are told by at first; or null. Returns whose it
  // was, -1: not to be trusted.
  int add(const Report& said, uint32_t now, float rssi, float geoid, const int32_t* me = nullptr) {
    Report r = said;
    int i = find(r.id, r.random);
    if (i < 0 && r.mended) return -1;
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
    if (r.adsb) gather(c, r, now, geoid, me);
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
  // ADS-B: `r` made whole with what the craft said before.
  static void gather(Craft& c, Report& r, uint32_t now, float geoid, const int32_t* me) {
    Report& s = c.is;
    if (r.kind != UNKNOWN) s.kind = r.kind;
    if (!isnan(r.speed)) s.speed = r.speed;
    if (!isnan(r.climb)) s.climb = r.climb;
    if (r.track >= 0) s.track = r.track;
    if (r.over != NO_ALT) s.over = r.over;
    if (r.tells) { s.trouble = r.trouble; c.trouble_ms = now; }
    else if (s.trouble && now - c.trouble_ms > TROUBLE_MS) s.trouble = FINE;
    if (!r.cpr || !where(c, r, now, me, r.lat, r.lon)) return;
    r.placed = true;
    r.speed = s.speed; r.climb = r.ground ? NAN : s.climb; r.track = s.track;
    r.trouble = s.trouble;
    r.over = s.over;
    if (r.alt == NO_ALT) r.alt = r.ground ? NO_ALT : s.alt;
    else if (!r.baro) r.alt -= (int32_t)lroundf(geoid);
    else if (r.over != NO_ALT) r.alt += r.over - (int32_t)lroundf(geoid);
  }
  static bool where(Craft& c, const Report& r, uint32_t now, const int32_t* me, int32_t& la, int32_t& lo) {
    const int k = r.cpr - 1;
    c.half[k][0] = r.cpr_lat;
    c.half[k][1] = r.cpr_lon;
    c.half_ms[k] = r.ground ? 0 : now | 1;
    const bool both = c.half_ms[0] && c.half_ms[1] && now - c.half_ms[!k] <= PAIR_MS;
    if (both && Cpr::pair(c.half[0], c.half[1], k, la, lo)) return true;
    const int32_t last[2] = { c.is.lat, c.is.lon };
    if (c.is.placed && now - c.placed_ms < GONE_MS) return Cpr::near(r, last, la, lo);
    return me && Cpr::near(r, me, la, lo);
  }
  Craft _c[MAX];
  int _n = 0;
};

// ── Which of them is listened to ────────────────────────────────────────────
// ADS-B and ADS-L come every second or more often, FANET every five or more.
class Turns {
public:
  enum Set : uint8_t { ALL, ONLY_ADSL, ONLY_FANET, ONLY_ADSB, SETS };   // as they are kept in the settings
  static uint32_t lasts(Proto p) { return p == FANET ? 8200 : p == ADSL ? 4200 : 6200; }
  void begin(Set s, uint32_t now) { _set = s; _now = s == ONLY_FANET ? FANET : s == ONLY_ADSL ? ADSL : ADSB; _from = now; }
  Proto proto() const { return _now; }
  bool tick(uint32_t now) {   // true: another one now
    if (_set != ALL || now - _from < lasts(_now)) return false;
    _now = _now == ADSB ? ADSL : _now == ADSL ? FANET : ADSB;
    _from = now;
    return true;
  }
private:
  Set _set = ALL;
  Proto _now = ADSB;
  uint32_t _from = 0;
};

// How strong ADS-B's pulses have to be, dBm: as little as lets a few packets of
// noise through each second, wherever the device is.
class Gate {
public:
  static const int LEAST = -102, MOST = -70, FROM = -95;
  int dbm() const { return _dbm; }
  void begin(uint32_t now) { _from = now; _n = 0; }
  // `n` more came, readable or not. True: dbm() is another one.
  bool tick(int n, uint32_t now) {
    _n += n;
    if (now - _from < 500 && _n < 60) return false;
    const uint32_t ms = now - _from + 1, each = _n * 1000 / ms;
    begin(now);
    const int d = each > 200 ? 3 : each > 40 ? 1 : each < 10 ? -1 : 0, was = _dbm;
    _dbm = _dbm + d < LEAST ? LEAST : _dbm + d > MOST ? MOST : _dbm + d;
    return _dbm != was;
  }
private:
  int _dbm = FROM;
  uint32_t _from = 0, _n = 0;
};

}  // namespace air
