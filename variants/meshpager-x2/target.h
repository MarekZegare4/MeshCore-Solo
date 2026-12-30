#pragma once

#define RADIOLIB_STATIC_ONLY 1
#include <RadioLib.h>
#include <helpers/radiolib/RadioLibWrappers.h>
#include <helpers/radiolib/CustomLR2021Wrapper.h>
#include "MeshPagerX2Board.h"
#include <helpers/AutoDiscoverRTCClock.h>
#include <helpers/SensorManager.h>
#include <helpers/sensors/EnvironmentSensorManager.h>
#include <helpers/sensors/MicroNMEALocationProvider.h>
#include <helpers/sensors/Lsm6dsoBmm350Imu.h>
#ifdef DISPLAY_CLASS
  #include "MeshPagerX2Display.h"
#endif

// The AG3335's power is on the expander, out of the NMEA driver's reach. Off
// keeps its backup supply (GNSS_VRTC), so the next start is a warm one.
class X2GpsDriver : public NmeaGpsDriver {
  static const uint8_t ASKS = 10;
  bool _on = false;        // asked for; the power follows once the module has been off long enough
  bool _uart_on = false;
  uint8_t _asked = 0, _acks = 0, _ack_at = 0;   // the satellites' sentences: asked for, answered
  uint32_t _ask_ms = 0;
  void powerUp();
  void askSentences(const uint8_t* buf, int n);
public:
  X2GpsDriver() : NmeaGpsDriver(Serial1, -1, -1, -1, -1) { }
  void begin() override;
  void stop() override;
  void reset() override { }
  bool isActive() const override { return _on; }
  bool detect(uint32_t timeout_ms) override;
  int readChunk(uint8_t* buf, int max) override;   // the UART's run in one read
};

extern MeshPagerX2Board board;
extern WRAPPER_CLASS radio_driver;
extern AutoDiscoverRTCClock rtc_clock;
extern EnvironmentSensorManager sensors;
extern MicroNMEALocationProvider gps;
extern Lsm6dsoBmm350Imu imu;

#ifdef DISPLAY_CLASS
  extern DISPLAY_CLASS display;
#endif

bool radio_init();
#define BOARD_CLI 1
bool board_cli(const char* cmd, char* reply, int n);   // "imu", "baro"
mesh::LocalIdentity radio_new_identity();
