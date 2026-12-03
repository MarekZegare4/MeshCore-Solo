#pragma once

#define RADIOLIB_STATIC_ONLY 1
#include <RadioLib.h>
#include <helpers/radiolib/RadioLibWrappers.h>
#include <helpers/radiolib/CustomSX1262Wrapper.h>
#include "WioTrackerL2Board.h"
#include <helpers/AutoDiscoverRTCClock.h>
#include <helpers/SensorManager.h>
#include <helpers/sensors/EnvironmentSensorManager.h>
#include <helpers/sensors/MicroNMEALocationProvider.h>
#ifdef DISPLAY_CLASS
  #include "WioTrackerL2Display.h"
  #include <helpers/ui/MomentaryButton.h>
#endif

// The L76K's power and reset lines are on the IO expander, out of the NMEA
// driver's reach: begin() / stop() / reset() drive them here, so GPS off
// (Settings, the periodic acquisitions) really powers the receiver down.
// begin() on a running receiver does nothing: a reset there (the app setting
// "gps" again) threw away the acquisition in progress.
class L2GpsDriver : public NmeaGpsDriver {
  bool _uart_on = false;
  bool _cfg_pending = false;   // constellations to set once the module talks
  uint32_t _cfg_rx = 0;        // bytes heard since the power-up
public:
  L2GpsDriver() : NmeaGpsDriver(Serial1, -1, -1, -1, -1) { }
  void begin() override;
  void stop() override;
  void reset() override { }    // begin() did the power-up reset; another would restart it
  bool isActive() const override;
  int readChunk(uint8_t* buf, int max) override;   // the UART's run in one read
};

extern WioTrackerL2Board board;
extern WRAPPER_CLASS radio_driver;
extern AutoDiscoverRTCClock rtc_clock;
extern EnvironmentSensorManager sensors;
extern MicroNMEALocationProvider gps;

#ifdef DISPLAY_CLASS
  extern DISPLAY_CLASS display;
  extern MomentaryButton user_btn;
#endif

bool radio_init();
mesh::LocalIdentity radio_new_identity();
