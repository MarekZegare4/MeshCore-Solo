#pragma once

#include <Mesh.h>
#include <Arduino.h>
#include "Uptime.h"

// The time as set, plus the time since (uptimeMillis(): millis() differences
// gained 28 h at the nRF52's 48.5-day millis wrap, upstream #3565).
class VolatileRTCClock : public mesh::RTCClock {
  uint32_t base_time;
  uint64_t base_ms;
public:
  VolatileRTCClock() { base_time = 1715770351; base_ms = uptimeMillis(); }   // 15 May 2024, 8:50pm
  uint32_t getCurrentTime() override { return base_time + (uint32_t)((uptimeMillis() - base_ms) / 1000); }
  void setCurrentTime(uint32_t time) override { base_time = time; base_ms = uptimeMillis(); }

  void tick() override { uptimeMillis(); }   // every loop: no tick wrap goes unseen
};

class ArduinoMillis : public mesh::MillisecondClock {
public:
  unsigned long getMillis() override { return millis(); }
};

class StdRNG : public mesh::RNG {
public:
  void begin(long seed) { randomSeed(seed); }
  void random(uint8_t* dest, size_t sz) override {
    for (int i = 0; i < sz; i++) {
      dest[i] = (::random(0, 256) & 0xFF);
    }
  }
};
