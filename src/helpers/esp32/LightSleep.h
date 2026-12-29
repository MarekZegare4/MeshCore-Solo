#pragma once
#include <stdint.h>

// The ESP32's automatic light sleep: between two passes of the loop, every task
// blocked, the CPU and its memories stop until the next timer or one of the pins
// given here. The power manager enters and leaves it (esp_pm_configure(), the
// frontend's: ui-lvgl/LvglPort.h cpuClock()); drivers at work keep it out.
//
// Asleep a pin's edge goes unseen, a level doesn't: each pin waits for its level
// and gets its own edge interrupt back on waking, raised by hand when the pin
// is up -- so a packet that came while asleep reaches the radio's handler.
#if defined(ESP32)
  #include <sdkconfig.h>
#endif

namespace lightsleep {

#if defined(ESP32) && CONFIG_PM_LIGHT_SLEEP_CALLBACKS
constexpr bool BUILT = true;
bool wakeOn(uint8_t pin, bool level);   // the pin's level that ends the sleep; its interrupt is up to its owner
bool wakeLoopOn(uint8_t pin, bool level);   // and one that ends the loop's nap too (LoopNap.h): a button
bool ready();                           // the board has given its pins: it may sleep
void hold(bool on);                     // no sleep while it's on: a peripheral that would lose its input (the GPS's UART)
bool held();
struct Stats { uint32_t sleeps, pin_wakes; uint64_t slept_us; };
Stats stats();                          // since the start
#else
constexpr bool BUILT = false;
inline bool wakeOn(uint8_t, bool) { return false; }
inline bool wakeLoopOn(uint8_t, bool) { return false; }
inline bool ready() { return false; }
inline void hold(bool) { }
inline bool held() { return false; }
#endif

}
