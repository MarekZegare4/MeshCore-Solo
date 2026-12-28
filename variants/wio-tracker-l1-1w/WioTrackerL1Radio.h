#pragma once

#include "ModulePower.h"

// The 1W module's SX1262 (SX: RadioLib's, or a class over it). Its power is
// given at the antenna; every way to set it (the start, a reset, the app, the
// CLI) ends in setOutputPower(), so none can overdrive the amplifier.
template <class SX>
class Wio1WRadio : public SX {
public:
  using SX::SX;

  // `false`: the amplifier configuration the datasheet's and the measured
  // figures are for, not RadioLib's own choice by power.
  int16_t setOutputPower(int8_t dbm) override { return SX::setOutputPower(wio1w::driveFor(dbm), false); }
  int16_t setOutputPower(int8_t drive, bool optimize) = delete;   // around the limit
};
