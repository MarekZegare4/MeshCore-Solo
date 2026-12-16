#pragma once

// The loop's watchdog, one for every board: stuck for 30 s, the device starts
// again instead of staying frozen until someone resets it.
//
//   watchdog::start()  first thing in setup() (examples/companion_radio/main.cpp)
//   watchdog::feed()   between the bounded steps of a long job (setup()'s, a
//                      contacts save of many files, a colour e-ink's refresh);
//                      loop() feeds it each pass
//   watchdog::Pause    in scope around one call that can't be broken up
//
// nRF52: the hardware watchdog (WDT). It can't be stopped, and it outlives a
// soft reset (a reboot from the menu, the 1200 baud touch). A Pause there
// only feeds it, before and after: a call past 30 s has to be
// broken into steps.
//
// ESP32: the task watchdog on the loop task (the Arduino core feeds it after
// each loop()), 30 s, then a panic: the core dump keeps where it was stuck
// (the L2's Diagnostics, "Last crash"). feed() and Pause do nothing off the
// loop task: another task isn't watched.
//
// Elsewhere (the sim, STM32, RP2040): nothing.

#if defined(NRF52_PLATFORM)
  #include <nrf.h>
#elif defined(ESP32)
  #include <Arduino.h>
  #include <esp_task_wdt.h>
  extern TaskHandle_t loopTaskHandle;   // the Arduino core's (cores/esp32/main.cpp)
  extern bool loopTaskWDTEnabled;
#endif

namespace watchdog {

static const uint32_t TIMEOUT_S = 30;

#if defined(NRF52_PLATFORM)

inline void start() {
  NRF_WDT->CONFIG      = 0x01;                 // run during sleep; pause during debug halt
  NRF_WDT->CRV         = 32768 * TIMEOUT_S - 1;
  NRF_WDT->RREN        = 0x01;                 // reload register 0
  NRF_WDT->TASKS_START = 1;
}
inline void feed() { NRF_WDT->RR[0] = 0x6E524635UL; }   // ignored while it isn't running
struct Pause {
  Pause() { feed(); }
  ~Pause() { feed(); }
};

#elif defined(ESP32)

inline bool watched() { return loopTaskWDTEnabled && xTaskGetCurrentTaskHandle() == loopTaskHandle; }
inline void start() {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  esp_task_wdt_config_t c = {};
  c.timeout_ms = TIMEOUT_S * 1000;
  c.idle_core_mask = 1 << 0;   // as sdkconfig: core 0's idle task
  c.trigger_panic = true;
  esp_task_wdt_reconfigure(&c);
#else
  esp_task_wdt_init(TIMEOUT_S, true);   // IDF 4.4: already running from sdkconfig, so reconfigured
#endif
  enableLoopWDT();
}
inline void feed() { if (watched()) esp_task_wdt_reset(); }
struct Pause {
  bool was;
  Pause() : was(watched()) { if (was) disableLoopWDT(); }
  ~Pause() { if (was) enableLoopWDT(); }
};

#else

inline void start() {}
inline void feed() {}
struct Pause { Pause() {} };

#endif

}  // namespace watchdog
