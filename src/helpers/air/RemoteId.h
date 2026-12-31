#pragma once
// Drones' Remote ID (ASTM F3411, in Europe EN 4709-002): who they are, where
// they fly and where their pilot stands, told in the clear on Bluetooth's
// advertising channels and in WiFi's beacons. No hardware in it (DroneRx.h has
// that): test/test_air.
//
// It comes as messages of 25 bytes. Over Bluetooth one at a time, over WiFi all
// of them in a pack; so what a sender said before is kept, by its address.
#include "AirTraffic.h"

namespace air {

class RemoteId {
public:
  static const int MSG = 25;                         // bytes
  static const int PACK = 3 + 9 * MSG;               // the most there is in one go
  static const int SENDERS = 24;
  static const uint32_t FORGET_MS = 180000, NAME_MS = 6000;

  // The messages in a Bluetooth advertisement; null: none.
  static const uint8_t* inAdvert(const uint8_t* p, int n, int& len) {
    for (int i = 0; i + 1 < n && p[i] && i + 1 + p[i] <= n; i += 1 + p[i])
      if (p[i + 1] == 0x16 && p[i] > 5 && p[i + 2] == 0xFA && p[i + 3] == 0xFF && p[i + 4] == 0x0D) { len = p[i] - 5; return p + i + 6; }
    return nullptr;
  }
  // In a WiFi management frame: a beacon, or the "neighbour awareness" kind.
  static const uint8_t* inFrame(const uint8_t* f, int n, int& len) {
    if (n < 40) return nullptr;
    if (f[0] == 0x80)
      for (int i = 36; i + 2 <= n && i + 2 + f[i + 1] <= n; i += 2 + f[i + 1])
        if (f[i] == 221 && f[i + 1] > 5 && f[i + 2] == 0xFA && f[i + 3] == 0x0B && f[i + 4] == 0xBC && f[i + 5] == 0x0D) { len = f[i + 1] - 5; return f + i + 7; }
    static const uint8_t NAN_FRAME[6] = { 0x04, 0x09, 0x50, 0x6F, 0x9A, 0x13 }, SERVICE[6] = { 0x88, 0x69, 0x19, 0x9D, 0x92, 0x09 };
    if (f[0] != 0xD0 || memcmp(f + 24, NAN_FRAME, 6)) return nullptr;
    for (int i = 30; i + 3 <= n;) {
      const int m = f[i + 1] | f[i + 2] << 8;
      const uint8_t* a = f + i + 3;
      if (i + 3 + m > n) return nullptr;
      if (f[i] == 3 && m > 10 && !memcmp(a, SERVICE, 6) && a[8] & 0x10) {
        int k = 9 + (a[8] & 0x40 ? 2 : 0);
        for (int bit = 4; bit <= 8; bit += 4) if (a[8] & bit) { if (k >= m) return nullptr; k += 1 + a[k]; }
        if (k + 2 > m || k + 1 + a[k] > m || a[k] < 2) return nullptr;
        len = a[k] - 1;
        return a + k + 2;
      }
      i += 3 + m;
    }
    return nullptr;
  }

  // `p`: a message, or a pack of them. True: `r` is where the drone is now.
  bool read(const uint8_t mac[6], const uint8_t* p, int n, uint32_t now, Report& r) {
    int count = 1;
    if (n >= 3 && p[0] >> 4 == 0xF) {
      count = p[2];
      if (p[1] != MSG || count > 9 || n < 3 + count * MSG) return false;
      p += 3;
    } else if (n < MSG) return false;
    int k = find(mac);
    const uint8_t* where = nullptr;
    Sender got = k >= 0 ? _s[k] : fresh(mac, now);
    bool told = false;
    for (int i = 0; i < count; i++) {
      const uint8_t* m = p + i * MSG;
      const int type = m[0] >> 4;
      if (type == 0) told |= basic(m, got);
      else if (type == 1) { where = m; told = true; }
      else if (type == 4) told |= pilot(m, got);
    }
    if (!told) return false;                         // nothing of use: not to be remembered for it
    if (k < 0) k = room(now);
    got.ms = now;
    _s[k] = got;
    Sender& s = _s[k];
    // A number by its name, the same by WiFi and Bluetooth, once it has said it.
    if (!where) return false;
    if (!s.id) {
      if (!s.name[0] && now - s.first_ms < NAME_MS && !s.nameless) return false;
      s.id = s.name[0] ? hash((const uint8_t*)s.name, (int)strlen(s.name)) : hash(mac, 6);
    }
    return location(where, s, r);
  }
  void clear() { memset(_s, 0, sizeof(_s)); }
  static uint32_t hash(const uint8_t* p, int n) {    // 24 bits, never 0
    uint32_t h = 2166136261u;
    while (n--) h = (h ^ *p++) * 16777619u;
    h = (h >> 24 ^ h) & 0xFFFFFF;
    return h ? h : 1;
  }

private:
  struct Sender {
    uint8_t mac[6];
    bool nameless, takeoff;
    Kind kind;
    char name[21];
    uint32_t id, first_ms, ms;
    int32_t lat, lon;                                // the pilot's
  };
  Sender _s[SENDERS] = {};

  static int32_t i32(const uint8_t* p) { return (int32_t)(p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24); }
  static bool place(const uint8_t* p, int32_t& lat, int32_t& lon) {   // degrees * 1e7
    const int32_t a = i32(p), o = i32(p + 4);
    if ((!a && !o) || a < -900000000 || a > 900000000 || o < -1800000000 || o > 1800000000) return false;
    lat = (int32_t)lround(a / 10.0);
    lon = (int32_t)lround(o / 10.0);
    return true;
  }
  int find(const uint8_t mac[6]) const {
    for (int i = 0; i < SENDERS; i++) if (_s[i].ms && !memcmp(_s[i].mac, mac, 6)) return i;
    return -1;
  }
  static Sender fresh(const uint8_t mac[6], uint32_t now) {
    Sender s;
    memset(&s, 0, sizeof(s));
    memcpy(s.mac, mac, 6);
    s.kind = DRONE;
    s.first_ms = now;
    s.lat = s.lon = NOWHERE;
    return s;
  }
  int room(uint32_t now) const {
    int k = 0;
    for (int i = 0; i < SENDERS; i++) {
      if (!_s[i].ms || now - _s[i].ms > FORGET_MS) return i;
      if (now - _s[i].ms > now - _s[k].ms) k = i;
    }
    return k;
  }
  static bool basic(const uint8_t* m, Sender& s) {
    const int what = m[1] >> 4, type = m[1] & 15;
    s.kind = type == 8 || type == 9 ? BALLOON : DRONE;
    if (what != 1 && what != 2) { s.nameless = true; return true; }   // a session's number: nothing to read
    char t[21];
    int k = 0;
    for (int i = 0; i < 20 && m[2 + i]; i++) if (m[2 + i] > ' ' && m[2 + i] < 0x7F) t[k++] = (char)m[2 + i];
    t[k] = '\0';
    if (!k) s.nameless = true;
    else if (what == 1 || !s.name[0]) strcpy(s.name, t);   // the maker's over the owner's
    return true;
  }
  static bool pilot(const uint8_t* m, Sender& s) {
    int32_t la, lo;
    if (!place(m + 2, la, lo)) return false;
    s.lat = la;
    s.lon = lo;
    s.takeoff = (m[1] & 3) == 0;
    return true;
  }
  static bool location(const uint8_t* m, const Sender& s, Report& r) {
    blank(r);
    if (!air::RemoteId::place(m + 5, r.lat, r.lon)) return false;
    r.placed = true;
    r.id = s.id;
    r.random = r.remote = true;
    r.kind = s.kind;
    strcpy(r.name, s.name);
    r.pilot_lat = s.lat;
    r.pilot_lon = s.lon;
    r.takeoff = s.takeoff;
    const int status = m[1] >> 4, dir = m[2] + (m[1] & 2 ? 180 : 0);
    r.ground = status == 1;
    r.trouble = status == 3 ? TECHNICAL : FINE;
    if (dir < 360) r.track = (int16_t)dir;
    if (m[3] != 255) r.speed = m[1] & 1 ? m[3] * 0.75f + 63.75f : m[3] * 0.25f;
    if ((int8_t)m[4] < 125) r.climb = (int8_t)m[4] * 0.5f;
    const int baro = m[13] | m[14] << 8, geo = m[15] | m[16] << 8;
    if (geo) { r.alt = (int32_t)lround(geo * 0.5 - 1000); r.adsl = true; }   // over the ellipsoid, as ADS-L's
    else if (baro) r.alt = (int32_t)lround(baro * 0.5 - 1000);
    return true;
  }
};

}  // namespace air
