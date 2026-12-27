#pragma once
#include <stdint.h>

// The loop task's sleep between two passes: blocked, so the idle task halts
// the core (an nRF52 stops the tick too), until the time is up or something
// wakes it -- the radio's interrupt (RadioLibWrappers.cpp), a frame from the
// app over Bluetooth. A wake while the loop is busy isn't lost: the next nap
// returns at once.
namespace loopnap {

#if defined(ESP32) || defined(NRF52_PLATFORM)
void nap(uint32_t ms);     // the loop task only
void wake();               // from another task
void wakeFromIsr();        // from an interrupt
#else   // no tasks: the simulator, the tests
inline void nap(uint32_t) { }
inline void wake() { }
inline void wakeFromIsr() { }
#endif

}
