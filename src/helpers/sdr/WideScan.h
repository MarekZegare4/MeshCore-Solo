#pragma once
// Pictures of a 100 MHz band, some twenty a second, on a task of their own
// (WideRx.h, WideDsp.h). WiFi and Bluetooth off first, and off while it's on.
#include "WideDsp.h"

namespace sdr {
class WideScan {
public:
  enum State : uint8_t { OFF, STARTING, ON, FAILED, NO_MEMORY };
  void begin(int band);                // WIDE_BANDS'
  void band(int i) { _band = i; }
  void end();                          // waits for the last picture: 0.1 s at most
  void hold(bool on) { _held = on; }   // no pictures meanwhile: something else is on the screen
  State state() const { return _state; }
  // dB below full scale, WideDsp::COLS of them; how much each channel is in
  // use, 0..1; the best WiFi channel. Returns the picture's number, 0: none of
  // this band yet.
  uint32_t picture(float* db, float* busy, int& quietest);

  struct Stats { uint32_t grabs, missed, loud; uint16_t ms; uint8_t gain; };
  Stats stats() const { return _stats; }
private:
  struct Work;
  static void task(void* arg);
  void run(Work& w);
  volatile State _state = OFF;
  volatile bool _quit = false, _held = false;
  volatile int _band = 0;
  void* volatile _task = nullptr;
  int _shown = -1;                     // the band the picture is of
  uint32_t _seq = 0;
  int _quietest = 1;
  float _db[WideDsp::COLS], _busy[WideDsp::CHANNELS];
  Stats _stats = {};
};
}
