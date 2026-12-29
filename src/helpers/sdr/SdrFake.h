#pragma once
// Made-up air for the simulator and the screens' tests: SdrReceiver.h's
// receiver with a dozen stations and a few talkers, no sound.
#include "SdrReceiver.h"
#include <Arduino.h>

namespace sdr {

namespace fake {
struct Tx { uint32_t hz; uint32_t width; uint8_t snr; const char* name; const char* text; };
static const Tx AIR[] = {
  { 88300000, 150000, 24, "DWOJKA", "" }, { 91000000, 150000, 21, "", "" },
  { 95200000, 150000, 34, "RADIO 4", "News at the top of the hour" },
  { 100300000, 150000, 35, "ZLOTE", "Golden hits all day long" }, { 102300000, 150000, 38, "ESKA", "Summer in the city - Hot 20" },
  { 104900000, 150000, 18, "", "" }, { 106700000, 150000, 36, "RADIO ZET", "Now playing: The Mesh Players - Long Way Home" },
  { 121500000, 6000, 20, nullptr, nullptr }, { 145500000, 11000, 26, nullptr, nullptr }, { 145600000, 11000, 18, nullptr, nullptr },
  { 433920000, 30000, 30, nullptr, nullptr }, { 446018750, 9000, 28, nullptr, nullptr }, { 446056250, 9000, 17, nullptr, nullptr },
  { 868300000, 125000, 22, nullptr, nullptr }, { 869618000, 62500, 27, nullptr, nullptr },
};
static uint32_t s_rand = 1;
static float noise() { s_rand = s_rand * 1103515245u + 12345u; return (float)((s_rand >> 16) & 0x7FFF) / 32768.0f; }
static Config s_cfg;
static uint32_t s_since = 0, s_scan_ms = 0;
static Station s_found[Receiver::STATIONS];
static int s_n = 0;
static const uint32_t SCAN_MS = 1500;

static float at(uint32_t lo, float per, int c) {   // dB over the noise in a column
  const float f = lo + per * (c + 0.5f);
  float top = 0;
  for (const Tx& t : AIR) {
    float d = fabsf(f - t.hz) - per * 0.5f;
    if (d < 0) d = 0;
    const float x = d / (t.width * 0.5f), v = t.snr * (1 - x * x * x) - 2;
    if (v > top) top = v;
  }
  return top;
}
}  // namespace fake

struct Receiver::Work {};

inline bool Receiver::begin(const Config& c) { static Work w; _w = &w; set(c); return true; }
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
  if (_state == SCANNING) {
    _progress = (int)((now - s_scan_ms) * 100 / SCAN_MS);
    if (now - s_scan_ms >= SCAN_MS) {
      s_n = 0;
      for (const Tx& t : AIR) if (t.name) { s_found[s_n] = { t.hz, t.snr, "" }; snprintf(s_found[s_n].name, 9, "%s", t.name); s_n++; }
      _state = LISTENING;
    }
  }
  const uint32_t span = s_cfg.span ? s_cfg.span : RATE;
  for (int c = 0; c < COLS; c++) db[c] = -96 + at(s_cfg.hz - span / 2, (float)span / COLS, c) + 4 * noise();
  _snr = at(s_cfg.hz - 500, 1000, 0);
  _open = s_cfg.mode == WFM || !s_cfg.squelch || _snr > s_cfg.squelch;
  _pilot = s_cfg.mode == WFM && _snr > 15;
  return now / 50;
}
inline void Receiver::rds(char name[9], char text[65]) {
  name[0] = text[0] = '\0';
  _snr = fake::at(fake::s_cfg.hz - 500, 1000, 0);
  if (millis() - fake::s_since < 300) return;
  for (const fake::Tx& t : fake::AIR) if (t.name && t.hz == fake::s_cfg.hz) { snprintf(name, 9, "%s", t.name); snprintf(text, 65, "%s", t.text); }
}
inline void Receiver::known(const Station* s, int n) { memcpy(fake::s_found, s, n * sizeof(Station)); fake::s_n = n; }
inline int Receiver::stations(Station* out, int max) {
  const int n = fake::s_n < max ? fake::s_n : max;
  memcpy(out, fake::s_found, n * sizeof(Station));
  return n;
}
inline int Receiver::audio(int16_t*, int) { return 0; }

}  // namespace sdr
