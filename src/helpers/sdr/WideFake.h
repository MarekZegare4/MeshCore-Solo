#pragma once
// Made-up air for the simulator and the screens' tests: WideScan.h's band with
// a few networks, a Bluetooth link hopping about, two towers.
#include "WideScan.h"
#include <Arduino.h>

namespace sdr {
struct WideScan::Work {};
void WideScan::begin(int band) { _band = band; _shown = -1; _seq = 0; _state = STARTING; _stats = {}; }
void WideScan::end() { _state = OFF; }
uint32_t WideScan::picture(float* db, float* busy, int& quietest) {
  if (_state != STARTING && _state != ON) return 0;
  if (_held && _state == ON) return _shown == _band ? _seq : 0;
  static uint32_t rnd = 9;
  auto noise = [] { rnd = rnd * 1103515245u + 12345u; return (float)((rnd >> 16) & 0x7FFF) / 32768.0f; };
  const WideBand& b = WIDE_BANDS[_band];
  if (_shown != _band) { _shown = _band; _seq = 0; }
  struct Tx { float mhz, width, db, duty; };
  static const Tx ON_AIR[] = {
    { 2412, 17, 38, 0.35f }, { 2437, 17, 52, 0.7f }, { 2462, 17, 24, 0.12f }, { 2402, 1.5f, 30, 0.3f }, { 2426, 1.5f, 30, 0.3f }, { 2480, 1.5f, 30, 0.3f },
    { 2629.7f, 18, 27, 1 }, { 2662.5f, 13.5f, 19, 1 },
  };
  for (int x = 0; x < WideDsp::COLS; x++) db[x] = -62 + 4 * noise();
  for (const Tx& t : ON_AIR) {
    if (noise() > 0.25f + t.duty) continue;
    for (int x = 0; x < WideDsp::COLS; x++) {
      const float f = b.mid - 50 + (x + 0.5f) * WideDsp::SPAN / WideDsp::COLS, off = fabsf(f - t.mhz) - t.width / 2;
      const float v = -62 + t.db + 5 * noise() - (off > 0 ? 9 * off : 0);
      if (v > db[x]) db[x] = v;
    }
  }
  for (int c = 0; c < b.count; c++) {
    busy[c] = 0.01f;
    for (const Tx& t : ON_AIR) if (fabsf(b.first + 5 * c - t.mhz) < (b.width + t.width) / 2 - 3 && t.width > 2 && t.duty > busy[c]) busy[c] = t.duty;
  }
  quietest = 11;
  _state = ON;
  return ++_seq;
}
}  // namespace sdr
