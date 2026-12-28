#pragma once

#include <stdint.h>

// The Wio-SX1262-1W module: a power amplifier after the SX1262, always on.
// What the SX1262 is set to is not what the antenna gets: Seeed's datasheet
// (Figure 7, and measured in meshcore-dev/MeshCore#4108: 2 gives 20.1 dBm)
// has it 18 dB higher. The datasheet recommends a setting of 12 at most, and
// above 15 "the risk of module damage is extremely high": the 22 an L1 is set
// to destroys it. The antenna must be on whenever it transmits.
namespace wio1w {

static const int GAIN_DB = 18;
static const int MIN_DRIVE = -9;   // the SX1262's lowest
static const int MAX_DRIVE = 2;    // 20 dBm; as upstream, until more is tried on real boards

// The SX1262's setting for `dbm` at the antenna, never past the limits.
inline int8_t driveFor(int dbm) {
  const int d = dbm - GAIN_DB;
  return (int8_t)(d < MIN_DRIVE ? MIN_DRIVE : d > MAX_DRIVE ? MAX_DRIVE : d);
}

}
