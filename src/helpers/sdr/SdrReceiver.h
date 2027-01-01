#pragma once
// The mesh's radio as a receiver: broadcast FM, narrow FM and AM from 85 MHz
// up, spectra. The LR2021 hands out its raw I/Q (lib/lr2021_iq); all else is
// worked out here (SdrDsp.h). It only ever receives.
//
// There's one radio, so the mesh hears nothing meanwhile: begin() borrows the
// chip from its driver (RadioLibWrapper::lend) and end() gives it back, after
// which every radio setting has to be applied again (MyMesh::applyRadioPrefs).
//
// SdrReceiver.cpp is the real one; the simulator has made-up air (SdrFake.h).
#include "SdrDsp.h"
#include "Rs41.h"
#include "IqPack.h"
#include <helpers/air/AirTraffic.h>
#if defined(ESP32)
extern "C" {
#include <lr2021_iq_dev.h>
}
#endif

namespace sdr {

static const uint32_t MIN_HZ = 85000000, MAX_HZ = 960000000;   // the sub-GHz port's
static const uint32_t FM_LO = 87500000, FM_HI = 108000000, FM_STEP = 100000;

// The device's own: its clocks are heard at every 16 MHz (144, 400, 432...),
// on an X2 up to 25 dB over the noise. `within`: Hz to either side.
static inline bool ownCarrier(uint32_t hz, uint32_t within) {
  const uint32_t off = hz % 16000000;
  return off <= within || off >= 16000000 - within;
}

struct Config {
  uint32_t hz = 100000000;
  uint32_t span = 0;       // 0: listening to hz; else this much round it swept, without sound
  Mode mode = WFM;
  uint8_t gain = 0;        // 0: by itself, 1..13
  uint8_t squelch = 0;     // narrow modes: dB over the noise to be heard, 0 always
  air::Proto air = air::ADSB;   // AIR: which of them
};

struct Station {
  uint32_t hz;
  uint8_t snr;             // dB
  char name[9];            // RDS, "" till heard
};

struct Sonde {               // a weather balloon's last frame
  Rs41Fix fix;
  float celsius;           // NAN till its calibration is in
  char model[11];
  uint32_t set_hz;         // what it says it sends on, 0 till heard
  float off_hz;            // where it does, off the middle
  uint32_t ms;             // millis()
};

enum State : uint8_t { OFF, LISTENING, SWEEPING, SCANNING, FAILED };

class Receiver {
public:
  static const int COLS = 320, STATIONS = 48, NO_MEMORY = 3000;   // the last one: an error

  bool reserve();                      // all the memory it runs on (AIR needs none), kept till end() or unreserve(); false: no room
  void unreserve();                    // ... not needed after all; nothing once it's begun
  bool begin(const Config& c);         // false: the radio is busy, or didn't start
  void end();                          // stopped; the chip starts for the mesh's driver, a third of a second, on a task
  bool starting() const { return _starting; }
  bool giveBack();                     // then it's the mesh's again (waits for the start); false: it didn't start there
  void set(const Config& c);
  void scan();                         // broadcast FM, end to end; then listening again
  // A sweep waits: nobody sees it, and its reader goes before the screen on their
  // core, so a menu over it would move in jerks. What is listened to goes on.
  void hold(bool on) { _held = on; }
  bool held() const { return _held; }
  State state() const { return _state; }
  int progress() const { return _progress; }        // a scan's, %

  // Listening: RATE round hz; sweeping: span. dB below full scale, COLS of them,
  // the lowest frequency first. Returns the picture's number.
  uint32_t spectrum(float* db);
  float snr() const { return _snr; }
  bool open() const { return _open; }  // heard: the squelch
  float level() const { return _level; }   // the sound's, 0..1 (RMS), over the last picture
  bool pilot() const { return _pilot; }
  void rds(char name[9], char text[65]);
  uint32_t sonde(Sonde& out);          // mode RS41: how many frames came, and the last one
  bool aircraft(air::Report& out, float& rssi);   // mode AIR: one more packet, on every pass of the loop
  // Mode RAW: where the frames go (IqUsb.h), from the receiver's own task; false: it didn't take one.
  void rawTo(bool (*out)(const uint8_t* frame, size_t n)) { _raw = out; }
  int stations(Station* out, int max); // the last scan's, by frequency
  void known(const Station* s, int n); // ... or one's before this start
  int audio(int16_t* out, int n);      // for the player (genericBuzzer::stream)

  struct Stats { uint32_t lost, late, sent, cut; uint16_t sweep_ms; uint8_t load; int err; };
  Stats stats() const { return _stats; }

  // The tasks' own, and what they report.
  struct Work;
  void markState(State s) { _state = s; }
  void markProgress(int percent) { _progress = percent; }
  void markSignal(float snr, bool pilot) { _snr = snr; _pilot = pilot; }
  void markLevel(float l) { _level = l; }
  void markOpen(bool open) { _open = open; }
  void markLoad(int percent) { _stats.load = percent; }
  void markSweep(uint32_t ms) { _stats.sweep_ms = ms; }
  void markError(int e) { _stats.err = e; }
  void countLost() { _stats.lost++; }
  void countLate() { _stats.late++; }
  // RAW's next block; a gap before it said when any was lost on the way here.
  void raw(const int16_t* iq, uint32_t hz, uint8_t* frame) {
    const uint32_t missing = _stats.lost + _stats.late + _stats.cut;
    IqPack::pack(iq, hz, _number++, missing != _missing, frame);
    if (_raw && _raw(frame, IqPack::SIZE)) { _stats.sent++; _missing = missing; } else _stats.cut++;
  }
private:
  volatile State _state = OFF;
  volatile bool _held = false;
  volatile int _progress = 0;
  volatile float _snr = 0, _level = 0;
  volatile bool _open = true, _pilot = false;
  Stats _stats = {};
  Work* _w = nullptr;
  Work* _kept = nullptr;               // reserve()'s, till begin()
  bool (*_raw)(const uint8_t*, size_t) = nullptr;
  uint16_t _number = 0;
  uint32_t _missing = 0;
  volatile bool _starting = false, _started = false;
  static void startTask(void* arg);
  air::Proto _proto = air::ADSB;
  bool _air = false;                   // begun as AIR, which it can't be turned into or out of
  bool tuneAir(const Config& c);
  void startBack();
};

#if defined(ESP32)
struct Chip {
  int host;                            // spi_host_device_t
  int8_t sck, mosi, miso, cs, busy;
  void (*reset)(bool on);
  lr2021_iq_board setup;
};
#endif

}  // namespace sdr

#if defined(ESP32)
// The variant's: the bus and the chip off the mesh's driver, and back on it.
bool sdr_chip_take(sdr::Chip& chip);
// ... or only lent, the bus and the driver as they are: 868.2 MHz for ADS-L or FANET, 1090 for ADS-B; an error or 0.
bool air_chip_take();
int air_chip_hear(air::Proto p);
int air_chip_read(uint8_t* b, int max, float& rssi);   // a packet's bytes, 0 none
void sdr_chip_reset();       // done with it
bool sdr_chip_start();       // set up by the mesh's driver again; on any task: only waiting and the chip's own bus
void sdr_chip_back();        // ... which has it from here on
#endif
