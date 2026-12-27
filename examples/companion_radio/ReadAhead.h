#pragma once
// A route or a saved trail read out over the companion protocol goes a frame
// at a time, a dozen points or so. On SPIFFS (ESP32) opening the file takes
// some 70 ms, and each frame opened it twice: 25 s for a route of 3000 points.
// So a block of points is read at a time and the next frames are served from
// it. One block, for whichever is being read; its memory is given back with
// the last point. The key says of what it is, its generation included, so
// nothing is served of a file changed since.

#include <stdint.h>
#include <stdlib.h>

class ReadAhead {
public:
  enum : uint8_t { ROUTE = 1, TRAIL = 2 };
#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
  static const int BYTES = 512;    // LittleFS opens a file in a millisecond or two; memory is what's short
#else
  static const int BYTES = 4096;
#endif

  static ReadAhead& block() { static ReadAhead b; return b; }
  static uint32_t key(uint8_t what, uint8_t slot, uint16_t generation) {
    return (uint32_t)what << 24 | (uint32_t)slot << 16 | generation;
  }

  // The points from `at` on that it holds of `key`, n of them at most (n: how
  // many there are); nullptr: none, to be read.
  template <class T> const T* get(uint32_t key, uint32_t at, int& n) const {
    if (!_buf || key != _key || at < _at || at >= _at + _n) return nullptr;
    if ((uint32_t)n > _at + _n - at) n = (int)(_at + _n - at);
    return (const T*)_buf + (at - _at);
  }

  // Points `at` on of a file of `count`, by read(T* out, int n) -> how many it
  // read; whole frames of per_frame. False: no memory, or the file didn't read.
  template <class T, class Fn> bool fill(uint32_t key, uint32_t at, uint32_t count, int per_frame, Fn read) {
    static_assert(alignof(T) <= 8, "malloc's own alignment");
    drop();
    if (at >= count) return false;
    int most = BYTES / (int)sizeof(T) / per_frame * per_frame;
    if (most < per_frame) most = per_frame;
    uint32_t n = count - at < (uint32_t)most ? count - at : (uint32_t)most;
    _buf = (uint8_t*)malloc(n * sizeof(T));
    if (!_buf && n > (uint32_t)per_frame) _buf = (uint8_t*)malloc((n = per_frame) * sizeof(T));
    if (!_buf) return false;
    if (read((T*)_buf, (int)n) != (int)n) { drop(); return false; }
    _key = key; _at = at; _n = n;
    _last = at + n == count;
    return true;
  }

  // Up to `end` has gone out: with the file's last point, the block isn't needed any more.
  void sent(uint32_t end) { if (_last && end >= _at + _n) drop(); }
  void drop() { free(_buf); _buf = nullptr; _n = 0; _last = false; }

private:
  uint8_t* _buf = nullptr;
  uint32_t _key = 0, _at = 0, _n = 0;
  bool _last = false;
};
