#pragma once
#include <stdint.h>
#include <string.h>

// A colour screen's frame as what changed since the last one sent (the live
// view, MyMeshScreenshot.h type 5): pixels from the top left, row after row,
// a byte c first:
//   c < 0x80   c + 1 pixels as they are (2 bytes each, little-endian)
//   c < 0xC0   one pixel, c - 0x7E times (2 to 65)
//   c < 0xFF   c - 0xBF pixels as they were (1 to 63)
//   0xFF       a uint16 follows: that many as they were
// What the frame ends before is as it was.
class ShotDelta {
  uint32_t _skip;   // as they were, not written yet; 0 at a frame's start (ShotDelta c{})

  static uint16_t same(const uint16_t* a, const uint16_t* b, int n) {
    int i = 0;
    while (i < n && a[i] == b[i]) i++;
    return i;
  }
  uint16_t putSkip(uint8_t* q) {
    uint16_t len = 0;
    while (_skip) {
      if (_skip < 64) { q[len++] = 0xBF + _skip; _skip = 0; break; }
      const uint16_t k = _skip > 0xFFFF ? 0xFFFF : _skip;
      q[len++] = 0xFF; q[len++] = k & 0xFF; q[len++] = k >> 8;
      _skip -= k;
    }
    return len;
  }

public:
  // The most a row of n pixels takes.
  static constexpr int rowMax(int n) { return 2 * n + n / 128 + 8; }

  // One row into q, its length; `was` (the row the host has) made the same.
  uint16_t row(const uint16_t* px, uint16_t* was, int n, uint8_t* q) {
    if (!memcmp(px, was, n * 2)) { _skip += n; return 0; }
    uint16_t len = 0;
    for (int i = 0; i < n; ) {
      const int s = same(px + i, was + i, n - i);
      if (s >= 2 || i + s == n || (s && _skip)) { _skip += s; i += s; continue; }
      len += putSkip(q + len);
      int r = 1;
      while (i + r < n && r < 65 && px[i + r] == px[i]) r++;
      if (r >= 2) {
        q[len++] = 0x7E + r;
        memcpy(&q[len], &px[i], 2); len += 2;
        i += r;
        continue;
      }
      int k = i + 1;   // as they are, up to the next run or what hasn't changed
      while (k < n && k - i < 128 && !(k + 1 < n && (px[k + 1] == px[k] || (px[k] == was[k] && px[k + 1] == was[k + 1])))) k++;
      q[len++] = k - i - 1;
      memcpy(&q[len], &px[i], (size_t)(k - i) * 2); len += (k - i) * 2;
      i = k;
    }
    memcpy(was, px, n * 2);
    return len;
  }
};
