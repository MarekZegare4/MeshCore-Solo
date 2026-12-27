#pragma once

// Minimal native Arduino-core shim for the SIM_PLATFORM (variants/sim)
// build: only what the sources the sim compiles use, and the app logic
// uses almost none of the real API:
// PROGMEM/pgm_read, no digitalWrite/pinMode/analogRead/Wire/SPI reachable
// (all gated behind board-specific PIN_* defines this build never sets),
// and Serial. only in main.cpp's Serial.begin() plus MyMesh.cpp's
// CLI-rescue debug command handler.
//
// Deliberately NOT defining the ARDUINO preprocessor macro: a couple of
// vendored third-party libs (CayenneLPP.cpp, ArduinoJson) branch on
// `#ifdef ARDUINO` to choose between Arduino String/Stream and plain
// std::string/std::ostream -- leaving ARDUINO undefined routes them onto
// their portable std:: path, which is exactly what we want and needs no
// Arduino String implementation at all.

#include <cstdint>
#include <ctime>
#include <cstdlib>
#include <cmath>
#include <chrono>
#include <thread>
#include <algorithm>
#include <type_traits>

#include "Stream.h"

using std::isnan;
using std::isinf;

// --- timing -----------------------------------------------------------

inline uint32_t _sim_millis_start_epoch_ms() {
  static const uint32_t t0 = (uint32_t)std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::steady_clock::now().time_since_epoch()).count();
  return t0;
}

// Time a test has skipped ahead (sim_skip_ms() in main.cpp): on top of the
// real clock in millis(), micros() and the wall clock (_sim_time()), so a
// native test (test/test_firmware_*) passes minutes at once while code that
// waits on millis() still sees it move.
inline uint64_t& _sim_skipped_ms() { static uint64_t ms = 0; return ms; }

// A held clock (sim_hold_clock() in main.cpp): it starts at that wall-clock
// time and moves only by skips, delay() and a microsecond each time it is
// asked, and the random numbers start from the same seed -- so a random test
// does the same thing every time it is run with the same seed. 0: the real clock.
inline time_t& _sim_held_from() { static time_t t = 0; return t; }
inline uint64_t _sim_held_us() { static uint64_t asked = 0; return _sim_skipped_ms() * 1000 + ++asked; }

inline unsigned long millis() {
  if (_sim_held_from()) return (unsigned long)(uint32_t)(_sim_held_us() / 1000);
  // The start before now: the first call sets it, and a millisecond ticking over
  // between the two would give -1, a time 49 days ahead for whoever keeps it.
  const uint32_t start = _sim_millis_start_epoch_ms();
  uint32_t now = (uint32_t)std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::steady_clock::now().time_since_epoch()).count();
  return (unsigned long)(now - start + (uint32_t)_sim_skipped_ms());
}

// 32 bits, as a board's: differences from a uint32_t kept earlier come out right past its end.
inline uint32_t micros() {
  if (_sim_held_from()) return (uint32_t)_sim_held_us();
  uint64_t now = (uint64_t)std::chrono::duration_cast<std::chrono::microseconds>(
      std::chrono::steady_clock::now().time_since_epoch()).count();
  return (uint32_t)(now + _sim_skipped_ms() * 1000);
}

// The wall clock in seconds (the RTC, a GPS fix's time), skips included.
inline time_t _sim_time() { return (_sim_held_from() ? _sim_held_from() : time(NULL)) + (time_t)(_sim_skipped_ms() / 1000); }

// Real delay(). The one-shot pauses before a reboot/shutdown (MyMesh, UITask)
// have a SIM_PLATFORM branch that skips it.
inline void delay(unsigned long ms) {
  if (_sim_held_from()) { _sim_skipped_ms() += ms; return; }
  std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

// --- randomSeed()/random() (Arduino's global RNG, used by StdRNG in
//     src/helpers/ArduinoHelpers.h -- NOT the same thing as mesh::RNG) ----
inline void randomSeed(unsigned long seed) { if (seed != 0) ::srand((unsigned)seed); }
inline long random(long howbig) {
  if (howbig <= 0) return 0;
  return (long)(::rand() % howbig);
}
inline long random(long howsmall, long howbig) {
  if (howsmall >= howbig) return howsmall;
  return howsmall + (long)(::rand() % (howbig - howsmall));
}

// --- misc Arduino macros/helpers ---------------------------------------

#ifndef PROGMEM
#define PROGMEM
#endif
// Real pgm_read_*() on a native host is just a plain dereference -- there's
// no separate flash address space to special-case. Needed once Adafruit_GFX
// + MiscFixedFont.h (variants/sim/thirdparty/gfx/, src/helpers/ui/) entered
// the sim build; nothing before that read PROGMEM data at all (see this
// file's own header comment).
#ifndef pgm_read_byte
#define pgm_read_byte(addr) (*(const uint8_t*)(addr))
#endif
#ifndef pgm_read_word
#define pgm_read_word(addr) (*(const uint16_t*)(addr))
#endif
#ifndef pgm_read_dword
#define pgm_read_dword(addr) (*(const uint32_t*)(addr))
#endif
#ifndef F
#define F(x) (x)
#endif
#ifndef PSTR
#define PSTR(x) (x)
#endif

// Real Arduino cores define min()/max()/constrain() as untyped macros, which
// works but is notorious for silently corrupting any <algorithm>/<vector>/etc
// internals that use those same names if such a header is ever included
// afterwards (this codebase's CayenneLPPPolyline.h uses std::vector/std::map,
// and SimFS.h/etc use std::string) -- so these are real (mixed-argument-type)
// templates instead, deducing a common value type via std::common_type
// rather than decltype(a<b?a:b) (which can deduce a *reference* type when
// both arguments are same-typed lvalues, and then fail to bind that
// reference to the temporary a cast/mixed-type branch produces).
#ifndef min
template <typename T, typename U>
typename std::common_type<T, U>::type min(T a, U b) { return a < b ? a : b; }
#endif
#ifndef max
template <typename T, typename U>
typename std::common_type<T, U>::type max(T a, U b) { return a > b ? a : b; }
#endif
#ifndef constrain
template <typename T, typename U, typename V>
typename std::common_type<T, U, V>::type constrain(T amt, U lo, V hi) {
  return amt < lo ? lo : (amt > hi ? hi : amt);
}
#endif
#ifndef abs
#define abs(x) ((x) > 0 ? (x) : -(x))
#endif

// Arduino global itoa/ltoa/utoa/ultoa (AVR-libc-style, not in standard C++);
// src/helpers/TxtDataHelpers.cpp's float-formatting code calls ltoa()
// directly. glibc/libc++ don't provide these, so implement via snprintf's
// base-10/16/8/2 support for 10, else a manual digit loop for other bases.
inline char* ltoa(long value, char* result, int base) {
  if (base == 10) { snprintf(result, 32, "%ld", value); return result; }
  if (value == 0) { result[0] = '0'; result[1] = 0; return result; }
  bool neg = value < 0;
  unsigned long v = neg ? (unsigned long)(-value) : (unsigned long)value;
  char tmp[34]; int i = 0;
  while (v > 0) { int d = v % base; tmp[i++] = d < 10 ? ('0' + d) : ('a' + d - 10); v /= base; }
  int j = 0;
  if (neg) result[j++] = '-';
  while (i > 0) result[j++] = tmp[--i];
  result[j] = 0;
  return result;
}
inline char* itoa(int value, char* result, int base) { return ltoa((long)value, result, base); }

// Cooperative-multitasking yield point (ESP32/RP2040 cores feed this to their
// scheduler/watchdog between blocking waits; a plain native process has none
// of that, so it's a no-op). src/helpers/StreamUtils.h calls it directly.
inline void yield() { }

// Opaque incomplete type used only for PROGMEM-string pointer typing on real
// Arduino cores (F("...") normally returns a `const __FlashStringHelper*`).
// Since F(x) is defined as a plain passthrough above (no real PROGMEM on a
// native build), nothing ever actually constructs one of these -- it only
// needs to exist as a type so a `print(const __FlashStringHelper*)` overload
// (e.g. examples/companion_radio/ui-new/TrailScreen.h's BoundedSerialPrint)
// declares cleanly, exactly like on a real board.
class __FlashStringHelper;

// Adafruit_GFX.h declares a getTextBounds(const String&, ...) overload
// (variants/sim/thirdparty/gfx/) -- MeshCore's own app code never
// constructs or passes a real Arduino String anywhere (this file's own
// header comment), so this exists purely to satisfy that one declaration's
// compile, not to be a real String replacement.
#include <string>
class String {
  std::string _s;
public:
  String(const char* s = "") : _s(s ? s : "") {}
  const char* c_str() const { return _s.c_str(); }
  size_t length() const { return _s.length(); }
};

// Real Arduino cores define these; Adafruit_GFX.cpp's drawArc() uses
// radians(). Same DEG_TO_RAD/RAD_TO_DEG constants as the real macros.
#ifndef radians
#define radians(deg) ((deg) * 0.017453292519943295)
#endif
#ifndef degrees
#define degrees(rad) ((rad) * 57.29577951308232)
#endif

// --- Serial -------------------------------------------------------------
// Output only, to stdout (the GPX export, the CLI rescue's prints), unless
// the program is a device on a serial line (sim_main.cpp, env:sim_device):
// wire() then names the line's two ends, read and written as a USB port is.
#ifdef SIM_SERIAL
  #include <poll.h>
  #include <unistd.h>
#endif
class SimSerialClass : public Stream {
  int _in = -1, _out = -1;
public:
  void begin(unsigned long baud) { }
  void wire(int in, int out) { _in = in; _out = out; }
  // "A host holds the port open": always, here.
  explicit operator bool() const { return true; }
  int peek() override { return -1; }
#ifdef SIM_SERIAL
  int available() override {
    struct pollfd p = { _in, POLLIN, 0 };
    return poll(&p, 1, 0) > 0 && (p.revents & (POLLIN | POLLHUP)) ? 1 : 0;
  }
  // The other end gone: the device unplugged.
  int read() override { uint8_t b; if (::read(_in, &b, 1) != 1) exit(0); return b; }
  size_t write(const uint8_t *buffer, size_t size) override { const ssize_t n = ::write(_out, buffer, size); return n < 0 ? 0 : (size_t)n; }
#else
  int available() override { return 0; }
  int read() override { return -1; }
  size_t write(const uint8_t *buffer, size_t size) override { return fwrite(buffer, 1, size, stdout); }
#endif
  size_t write(uint8_t b) override { return write(&b, 1); }
  int availableForWrite() override { return 1024; }
  void flush() override { fflush(stdout); }
};

extern SimSerialClass Serial;
