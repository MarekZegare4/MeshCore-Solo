#pragma once

#include <Arduino.h>
#include <Utils.h>
#include <cstdlib>
#include <ctime>
#include "SimInstance.h"

// mesh::RNG implementation for the sim build. Not cryptographically strong
// (rand() underneath) -- fine for a demo. The time and `this` alone can repeat:
// two browser tabs opened in the same second have both the same. The instance's
// tag tells two instances on a page apart, sim_instance_entropy() (random bytes
// from the host page) two visitors. See SimInstance.h.
class SimRNG : public mesh::RNG {
public:
  SimRNG() { }
  void begin() {
    if (_sim_held_from()) { srand((unsigned)_sim_held_from()); return; }
    unsigned seed = (unsigned)time(NULL) ^ (unsigned)(uintptr_t)this ^ sim_instance_salt() ^ sim_instance_entropy();
    srand(seed);
  }
  void random(uint8_t* dest, size_t sz) override {
    for (size_t i = 0; i < sz; i++) dest[i] = (uint8_t)rand();
  }
};
