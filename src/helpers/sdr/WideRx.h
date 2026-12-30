#pragma once
// The ESP32-S3's own 2.4 GHz radio as a receiver of whatever is there: short
// captures of raw samples, 80 MHz at a time. WiFi and Bluetooth have to be off.
// What it does to the chip isn't documented by its maker: after eSpDR by
// h0m3us3r (0BSD), docs/RADIO.md. WideScan.h makes pictures of it.
#include <stdint.h>

namespace sdr {
class WideRx {
public:
  static const uint32_t LO_MIN = 2210000000, LO_MAX = 2790000000;
  enum Error : uint8_t { OK, WIFI_ON, BLE_ON, NO_MEMORY };
  Error begin(int pairs);                          // `pairs` a capture, at 80 MS/s
  bool tune(uint32_t hz);                          // 25 ms the first time at a place, then a few
  void gain(uint8_t g) { _gain = g; }              // with the next tune(): about a dB a step
  // Each word: Q << 10 | I, ten bits each with a sign; the band is the wrong way
  // round (WideDsp::pairs()). Null: missed, a transfer was under way.
  const uint32_t* grab();
  void end();
private:
  static const int EDGE = 512;                     // pairs left on both sides
  struct Place { uint32_t hz; int16_t cap; };      // the oscillator's capacitors, found once
  Place _places[4] = {};
  int _place = 0;
  uint32_t* _buf = nullptr;
  int _pairs = 0;
  uint8_t _gain = 50;
  bool _on = false;
};
}
