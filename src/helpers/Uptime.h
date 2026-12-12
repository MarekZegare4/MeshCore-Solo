#pragma once

#include <Arduino.h>
#include <stdint.h>
#if defined(ESP32)
  #include <esp_timer.h>
#endif

// Milliseconds since boot, 64 bits: never wraps, on every platform.
//
// millis() is 32 bits, and on the Adafruit nRF52 core it doesn't even wrap at
// 2^32: it is tick2ms(xTaskGetTickCount()), a 32-bit FreeRTOS tick at 1024 Hz
// scaled by 1000/1024, so it wraps at 2^32 * 1000 / 1024 = 4,194,304,000 ms
// (48.5 days). A difference taken across that wrap gains 2^32 - 4,194,304,000
// = 100,663,296 ms (27 h 58 min). Fine for a timeout (it fires once early),
// wrong for anything that adds time up: the clock kept by VolatileRTCClock
// jumped 28 h ahead every 48.5 days (upstream #3565), and the uptimes shown
// went back to 0.
//
// So whatever adds time up takes it from here. On nRF52 the raw tick, which
// does wrap at 2^32, is counted into 64 bits; ESP32 has a 64-bit timer; the
// rest wrap millis() at 2^32. A wrap is seen if this is called at least once
// per wrap (48.5 days): the RTC clock's tick() calls it every loop.
inline uint64_t uptimeMillis() {
#if defined(NRF52_PLATFORM)
  static uint32_t wraps = 0, last = 0;
  taskENTER_CRITICAL();
  const uint32_t t = xTaskGetTickCount();
  if (t < last) wraps++;
  last = t;
  const uint64_t ticks = ((uint64_t)wraps << 32) | t;
  taskEXIT_CRITICAL();
  return ticks * 1000 / configTICK_RATE_HZ;
#elif defined(ESP32)
  return (uint64_t)(esp_timer_get_time() / 1000);
#else
  static uint32_t wraps = 0, last = 0;
  const uint32_t t = millis();
  if (t < last) wraps++;
  last = t;
  return ((uint64_t)wraps << 32) | t;
#endif
}
