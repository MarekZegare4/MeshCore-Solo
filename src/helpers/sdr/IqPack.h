#pragma once
// The receiver's samples for a computer (the console's "iq", tools/solo/radio.py):
// a frame like the companion protocol's, only longer, of one block of them:
//
//   '>' len(2) | CODE | GAP + shift | number(2) | Hz(4) | PAIRS x (I, Q), 8 bit
//
// little-endian. A sample is its byte << shift, the shift each block's own: as
// small as its largest sample lets it be, so a quiet band keeps what 8 bits can
// hold of it. 250 000 pairs a second are 505 KB; at 16 bits USB's full speed
// wouldn't take them.
#include <stdint.h>
#include <string.h>

namespace sdr {

struct IqPack {
  static const int PAIRS = 512, HEAD = 11, SIZE = HEAD + 2 * PAIRS;
  enum : uint8_t { CODE = 0x7A, GAP = 0x80 };   // GAP: samples are missing before this block

  static void pack(const int16_t* iq, uint32_t hz, uint16_t number, bool gap, uint8_t* out) {
    int top = 0;
    for (int i = 0; i < 2 * PAIRS; i++) { const int v = iq[i] < 0 ? -(iq[i] + 1) : iq[i]; top |= v; }   // its highest bit is all that counts
    int shift = 0;
    while (top >> shift > 127) shift++;
    const uint8_t head[HEAD] = { '>', (uint8_t)((SIZE - 3) & 0xFF), (uint8_t)((SIZE - 3) >> 8), CODE, (uint8_t)((gap ? GAP : 0) | shift),
                                 (uint8_t)number, (uint8_t)(number >> 8), (uint8_t)hz, (uint8_t)(hz >> 8), (uint8_t)(hz >> 16), (uint8_t)(hz >> 24) };
    memcpy(out, head, HEAD);
    const int half = shift ? 1 << (shift - 1) : 0;
    for (int i = 0; i < 2 * PAIRS; i++) {
      const int v = (iq[i] + half) >> shift;
      out[HEAD + i] = (uint8_t)(int8_t)(v > 127 ? 127 : v);
    }
  }
};

}  // namespace sdr
