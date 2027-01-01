#pragma once
// Made-up air for the simulator and the screens' tests: SdrReceiver.h's
// receiver with a dozen stations and a few talkers, no sound.
#include "SdrReceiver.h"
#include <helpers/air/AirPack.h>
#include <Arduino.h>

namespace sdr {

namespace fake {
struct Tx { uint32_t hz; uint32_t width; uint8_t snr; const char* name; const char* text; };
static const Tx ON_AIR[] = {
  { 88300000, 150000, 24, "DWOJKA", "" }, { 91000000, 150000, 21, "", "" },
  { 95200000, 150000, 34, "RADIO 4", "News at the top of the hour" },
  { 100300000, 150000, 35, "ZLOTE", "Golden hits all day long, news on the hour, weather after that" }, { 102300000, 150000, 38, "ESKA", "Summer in the city - Hot 20" },
  { 104900000, 150000, 18, "", "" }, { 106700000, 150000, 36, "RADIO ZET", "Now playing: The Mesh Players - Long Way Home" },
  { 121500000, 6000, 20, nullptr, nullptr }, { 145500000, 11000, 26, nullptr, nullptr }, { 145600000, 11000, 18, nullptr, nullptr },
  { 401100000, 9000, 17, nullptr, nullptr }, { 402500000, 6000, 26, nullptr, nullptr }, { 404300000, 6000, 15, nullptr, nullptr },   // the last two are balloons, below
  { 433920000, 30000, 30, nullptr, nullptr }, { 446018750, 9000, 28, nullptr, nullptr }, { 446056250, 9000, 17, nullptr, nullptr },
  { 868300000, 125000, 22, nullptr, nullptr }, { 869618000, 62500, 27, nullptr, nullptr },
};
static uint32_t s_rand = 1;
static float noise() { s_rand = s_rand * 1103515245u + 12345u; return (float)((s_rand >> 16) & 0x7FFF) / 32768.0f; }
static Config s_cfg;
static uint32_t s_since = 0, s_scan_ms = 0, s_air_ms = 0;
static Station s_found[Receiver::STATIONS];
static int s_n = 0;
static const uint32_t SCAN_MS = 1500;
static bool s_full = false;   // no memory for it, in a test

// One on its way up, the other on its way down, a frame a second.
static uint32_t balloon(Sonde& out) {
  const uint32_t now = millis();
  const bool one = labs((long)s_cfg.hz - 402500000) < 3000, two = labs((long)s_cfg.hz - 404300000) < 3000;
  memset(&out, 0, sizeof(out));
  if (s_cfg.mode != RS41 || s_cfg.span || !(one || two) || now - s_since < 1500) return 0;
  const uint32_t n = (now - s_since - 500) / 1000;
  const float t = now / 1000.0f, h = one ? 12340 + 5.1f * t : 9120 - 11 * t > 200 ? 9120 - 11 * t : 200;
  Rs41Fix& x = out.fix;
  strcpy(x.serial, one ? "S1234567" : "T7654321");
  x.frame = (uint16_t)n;
  x.battery = 2.9f;
  x.flying = true;
  x.falling = two;
  x.placed = true;
  x.alt = h;
  x.up = one ? 5.1f : h > 200 ? -11 : 0;
  x.east = one ? 14 : -6;
  x.north = one ? 5 : 9;
  x.lat = (one ? 50.21 : 49.93) + x.north * t / 111320;
  x.lon = (one ? 19.71 : 20.24) + x.east * t / 71500;
  x.sats = 10;
  out.celsius = one ? -48.3f : -21.5f;
  strcpy(out.model, "RS41-SG");
  out.set_hz = one ? 402500000 : 404300000;
  out.ms = now;
  return n;
}

// In the air round 50.061 N 19.937 E: two circling, one passing by, a drone, two airliners and
// a take-off's weather; from the third minute somebody down on the ground.
static bool aircraft(air::Report& out, float& rssi) {
  using namespace air;
  struct Who { uint32_t id; const char* name; air::Proto by; int kind; float north, east, turn, drift_n, drift_e, alt, climb, every; };   // km, m/s
  static const Who WHO[] = {
    { 0x3D1A2B, "", ADSL, 4, 2.1f, 1.7f, 160, 0, 0, 1450, 2.4f, 2 }, { 0x4891C3, "", ADSL, 1, 5.2f, -7, 0, 6, 46, 940, 0, 2 },
    { 0xA0B1C2, "", ADSL, 11, -0.35f, 0.2f, 40, 0, 0, 290, 0, 2 },
    { 0x110234, "Ola K", FANET, 1, -0.7f, -0.9f, 90, 0, 0, 780, 1.3f, 5 }, { 0x11077A, "Marek", FANET, 1, 1.2f, -2.4f, 0, -7, 5, 1120, -1.1f, 5 },
    { 0x011F03, "Che\xC5\x82m", FANET, 90, -3.1f, 1.4f, 0, 0, 0, 0, 0, 20 }, { 0x1105EE, "Tomek", FANET, 91, 1.9f, 2.6f, 0, 0, 0, 0, 0, 10 },
    { 0x489A01, "LOT3KT", ADSB, 3, -14, 9, 0, 150, -170, 10360, 0, 0.5f }, { 0x3C65B2, "DLH4WX", ADSB, 3, 21, -17, 0, -40, 120, 3240, -7.5f, 0.5f },
  };
  static uint32_t next[9], named[9], said[9];
  const uint32_t now = millis();
  if (s_cfg.mode != AIR || now - s_since < 150 || now - s_air_ms < 1500) return false;
  for (int i = 0; i < 9; i++) {
    const Who& w = WHO[i];
    if (w.by != s_cfg.air || (int32_t)(now - next[i]) < 0 || (w.kind == 91 && now - s_air_ms < 120000)) continue;
    next[i] = now + (uint32_t)(w.every * 1000);
    const float t = fmodf((now - s_air_ms) / 1000.0f, 280), a = t * 12 / (w.turn ? w.turn : 1);
    Report r;
    blank(r);
    r.id = w.id;
    r.placed = true;
    const float n = w.north * 1000 + (w.turn ? w.turn * cosf(a) : w.drift_n * t), e = w.east * 1000 + (w.turn ? w.turn * sinf(a) : w.drift_e * t);
    r.lat = (int32_t)lround(50061430 + n / 111320.0 * 1e6);
    r.lon = (int32_t)lround(19936580 + e / 71450.0 * 1e6);
    r.alt = (int32_t)(w.alt + w.climb * t);
    r.climb = w.climb;
    r.speed = w.turn ? 12 : hypotf(w.drift_n, w.drift_e);
    r.track = (int16_t)fmodf((w.turn ? a + (float)M_PI / 2 : atan2f(w.drift_e, w.drift_n)) * 180 / (float)M_PI + 360, 360);
    rssi = -88 - i * 4;
    uint8_t b[Adsl::HALVES];
    if (w.by == ADSB) {                          // its place, how it moves, its name, in turn
      static const uint8_t SAYS[] = { 4, 11, 19, 11 };
      const uint32_t k = said[i]++;
      snprintf(r.name, sizeof(r.name), "%s", w.name);
      r.over = 30;
      pack::adsb(r, SAYS[k % 4], w.kind, k & 2, b);
      return Adsb::read(b, Adsb::BYTES, out);
    }
    if (w.by == ADSL) { pack::adsl(r, 6, w.kind, b); return Adsl::read(b, sizeof(b), out); }
    if (named[i] != s_air_ms) { named[i] = s_air_ms; next[i] = now; return Fanet::read(b, pack::fanetName(w.id, w.name, b), out); }
    r.celsius = 4.5f; r.wind = 4.2f; r.gust = 7.5f; r.wind_from = 290;
    return Fanet::read(b, w.kind == 90 ? pack::fanetStation(r, b) : w.kind == 91 ? pack::fanetGround(r, 14, b) : pack::fanetFlying(r, w.kind, b), out);
  }
  return false;
}

// On PMR446 and in the 2 m band somebody talks now and then; the rest is always there.
static bool on(const Tx& t) {
  const uint32_t s = millis() / 1000 % 24;
  if (t.hz == 446018750) return s >= 4 && s < 9;
  if (t.hz == 446056250) return s >= 14 && s < 18;
  return true;
}
static float at(uint32_t lo, float per, int c) {   // dB over the noise in a column
  const float f = lo + per * (c + 0.5f);
  float top = 0;
  for (const Tx& t : ON_AIR) {
    if (!on(t)) continue;
    float d = fabsf(f - t.hz) - per * 0.5f;
    if (d < 0) d = 0;
    const float x = d / (t.width * 0.5f), v = t.snr * (1 - x * x * x) - 2;
    if (v > top) top = v;
  }
  return top;
}

// RAW: the samples themselves. A station plays a slow run of notes, a talker
// hums, the amateur one's carrier is bare; the noise is everywhere.
static float sine(float turns) {
  static float t[1024];
  if (t[256] == 0) for (int i = 0; i < 1024; i++) t[i] = sinf(2 * (float)M_PI * i / 1024);
  return t[(int)((turns - floorf(turns)) * 1024) & 1023];
}
static void samples(int16_t* iq, int n) {
  static const float NOTES[] = { 262, 330, 392, 523, 392, 330 };
  static uint64_t at = 0;                // since the start, in samples
  struct Voice { float turns, sound; };
  static Voice v[sizeof(ON_AIR) / sizeof(ON_AIR[0])];
  static float x[2 * IqPack::PAIRS];
  for (int i = 0; i < 2 * n; i++) x[i] = 40 * (noise() + noise() + noise() - 1.5f);
  for (size_t k = 0; k < sizeof(ON_AIR) / sizeof(ON_AIR[0]); k++) {
    const Tx& t = ON_AIR[k];
    const float off = ((float)t.hz - (float)s_cfg.hz) / RATE;
    if (fabsf(off) > 0.5f || !on(t)) continue;
    const float loud = 6 * powf(10, t.snr / 20.0f), pitch = (t.name ? NOTES[(at / (RATE / 3) + k) % 6] : 180 + 40 * k) / RATE;
    const float swing = t.hz == 145600000 ? 0 : (t.name ? 50000.0f : t.width >= 30000 ? 10000.0f : 2200.0f) / RATE;
    const bool am = t.hz == 121500000;
    for (int i = 0; i < n; i++) {
      v[k].sound += pitch;
      const float s = sine(v[k].sound), a = am ? loud * (1 + 0.6f * s) : loud;
      v[k].turns += off + (am ? 0 : swing * s);
      x[2 * i] += a * sine(v[k].turns + 0.25f);
      x[2 * i + 1] += a * sine(v[k].turns);
    }
    v[k].turns -= floorf(v[k].turns);
    v[k].sound -= floorf(v[k].sound);
  }
  at += n;
  for (int i = 0; i < 2 * n; i++) iq[i] = (int16_t)(x[i] > 32767 ? 32767 : x[i] < -32768 ? -32768 : x[i]);
}
}  // namespace fake

struct Receiver::Work {};

inline bool Receiver::reserve() { return !fake::s_full; }
inline void Receiver::unreserve() {}
inline bool Receiver::begin(const Config& c) { static Work w; _w = &w; fake::s_air_ms = millis() | 1; set(c); return true; }
inline void Receiver::end() { _w = nullptr; _state = OFF; }
inline bool Receiver::giveBack() { return true; }
inline void Receiver::set(const Config& c) {
  fake::s_cfg = c;
  fake::s_since = millis();
  _state = c.span ? SWEEPING : LISTENING;
}
inline void Receiver::scan() { fake::s_scan_ms = millis() | 1; _state = SCANNING; }
inline uint32_t Receiver::spectrum(float* db) {
  using namespace fake;
  const uint32_t now = millis();
  if (s_cfg.mode == RAW && _state == LISTENING) {   // what the receiver's task does on a board: all that is due
    static uint32_t from = 0;
    static uint64_t given = 0;
    if (from != s_air_ms) { from = s_air_ms; given = 0; }
    uint64_t due = (int32_t)(now - from) < 0 ? 0 : (uint64_t)(now - from) * (RATE / 1000);   // (s_air_ms is odd: it may be a millisecond ahead)
    if (due > given + RATE / 4) { given = due - RATE / 4; _stats.late++; }
    for (; given + IqPack::PAIRS <= due; given += IqPack::PAIRS) {
      static int16_t iq[2 * IqPack::PAIRS];
      static uint8_t frame[IqPack::SIZE];
      samples(iq, IqPack::PAIRS);
      raw(iq, s_cfg.hz, frame);
    }
  }
  if (_state == SCANNING) {
    _progress = (int)((now - s_scan_ms) * 100 / SCAN_MS);
    if (now - s_scan_ms >= SCAN_MS) {
      s_n = 0;
      for (const Tx& t : ON_AIR) if (t.name) { s_found[s_n] = { t.hz, t.snr, "" }; snprintf(s_found[s_n].name, 9, "%s", t.name); s_n++; }
      _state = LISTENING;
    }
  }
  static uint32_t last = 0;
  if (_held && s_cfg.span) return last;
  const uint32_t span = s_cfg.span ? s_cfg.span : RATE;
  for (int c = 0; c < COLS; c++) db[c] = -96 + at(s_cfg.hz - span / 2, (float)span / COLS, c) + 4 * noise();
  _snr = at(s_cfg.hz - 500, 1000, 0);
  _open = s_cfg.mode == WFM || !s_cfg.squelch || _snr > s_cfg.squelch;
  _level = _open && s_cfg.hz != 145600000 ? 0.2f : 0;   // one carrier has nothing on it
  _pilot = s_cfg.mode == WFM && _snr > 15;
  return last = now / 50;
}
inline void Receiver::rds(char name[9], char text[65]) {
  name[0] = text[0] = '\0';
  _snr = fake::at(fake::s_cfg.hz - 500, 1000, 0);
  if (millis() - fake::s_since < 300) return;
  for (const fake::Tx& t : fake::ON_AIR) if (t.name && t.hz == fake::s_cfg.hz) { snprintf(name, 9, "%s", t.name); snprintf(text, 65, "%s", t.text); }
}
inline void Receiver::known(const Station* s, int n) { memcpy(fake::s_found, s, n * sizeof(Station)); fake::s_n = n; }
inline int Receiver::stations(Station* out, int max) {
  const int n = fake::s_n < max ? fake::s_n : max;
  memcpy(out, fake::s_found, n * sizeof(Station));
  return n;
}
inline uint32_t Receiver::sonde(Sonde& out) { return fake::balloon(out); }
inline bool Receiver::aircraft(air::Report& out, float& rssi) { return fake::aircraft(out, rssi); }
inline int Receiver::audio(int16_t*, int) { return 0; }

}  // namespace sdr
