#pragma once
// IqPack.h's frames out of the USB port, from whichever task has them.
#include "IqPack.h"
#include <Arduino.h>
#include <helpers/SerialGate.h>

namespace sdr {

struct IqUsb {
  // The whole frame, or false: nobody reads, or not fast enough (part of it may be out: the reader finds the next one).
  static bool write(const uint8_t* b, size_t n) {
    static uint32_t stuck_ms = 0;
    if (!Serial) return false;
    if (stuck_ms && millis() - stuck_ms < 200) return false;   // or every frame would wait, and the loop's with them
    stuck_ms = 0;
    SerialGate::giveWay();
    SerialGate gate;
    const uint32_t since = millis();
    while (n) {
      const int room = Serial.availableForWrite();
      const size_t k = room <= 0 ? 0 : (size_t)room < n ? (size_t)room : n;
      const size_t w = k ? Serial.write(b, k) : 0;
      b += w;
      n -= w;
      if (w || !n) continue;
      if (millis() - since > 60) { stuck_ms = millis() | 1; return false; }
      wait();
    }
    return true;
  }
private:
  // The port's buffer is as good as a packet (64 bytes) unless the framework's
  // libraries were built with a larger one: a packet is gone in 60 us, a tick
  // is a millisecond. So it looks again and again, but sleeps now and then: the
  // idle task's watchdog.
  static void wait() {
#if defined(ESP32)
    static uint32_t slept = 0;
    if (millis() - slept > 25) { vTaskDelay(1); slept = millis(); }
    else delayMicroseconds(15);
#else
    delay(1);
#endif
  }
};

}  // namespace sdr
