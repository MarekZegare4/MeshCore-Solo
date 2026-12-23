#pragma once
// "Every so often", for work that may not come round for weeks (a screen not
// opened, a feature switched off): counted from the last time, never against a
// time to come. A stored "next at" compared as (int32_t)(millis() - next) turns
// round once it is 24.9 days old, and the work then waits up to 24.9 more; here
// the worst is one more period.
#include <Arduino.h>

class Every {
public:
  // True when it's time, and the next one is `period_ms` from now.
  bool due(uint32_t period_ms) {
    if (waiting()) return false;
    in(period_ms);
    return true;
  }
  bool waiting() const { return (uint32_t)(millis() - _from) < _wait; }
  void in(uint32_t ms) { _from = millis(); _wait = ms; }   // not before this
  void now() { _wait = 0; }

private:
  uint32_t _from = 0, _wait = 0;
};
