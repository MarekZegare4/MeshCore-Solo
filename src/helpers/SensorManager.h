#pragma once

#include <CayenneLPP.h>
#include "sensors/LocationProvider.h"

#define TELEM_PERM_BASE         0x01   // 'base' permission includes battery
#define TELEM_PERM_LOCATION     0x02
#define TELEM_PERM_ENVIRONMENT  0x04   // permission to access environment sensors

#define TELEM_CHANNEL_SELF   1   // LPP data channel for 'self' device

class SensorManager {
public:
  double node_lat, node_lon;  // modify these, if you want to affect Advert location
  double node_altitude;       // altitude in meters

  SensorManager() { node_lat = 0; node_lon = 0; node_altitude = 0; }
  virtual bool begin() { return false; }
  virtual bool querySensors(uint8_t requester_permissions, CayenneLPP& telemetry) { return false; }
  virtual void loop() { }
  // Metres added to a barometer's altitude, worked out for the standard
  // pressure: what the GPS found it to be off by (ui-core/BaroAltitude.h).
  virtual void setAltitudeOffset(float m) { }
  virtual int getNumSettings() const { return 0; }
  virtual const char* getSettingName(int i) const { return NULL; }
  virtual const char* getSettingValue(int i) const { return NULL; }
  virtual bool setSettingValue(const char* name, const char* value) { return false; }
  virtual LocationProvider* getLocationProvider() { return NULL; }
  // GPS duty-cycle hold: force GPS continuously on regardless of any sleep
  // schedule, because something needs an unbroken stream of fixes right now.
  virtual void setGpsKeepAwake(bool on) { }
  // One-shot: true the first call after GPS transitions sleep->awake, so a
  // caller can re-seed state that a stale reading could otherwise corrupt
  // (e.g. a geofence's crossing state). False the rest of the time.
  virtual bool consumeGpsWakeEvent() { return false; }
  // True while GPS is in the sleep phase of its duty cycle (physically off,
  // waiting for the next scheduled wake) -- purely a UI cue, e.g. to blink
  // the GPS status icon.
  virtual bool isGpsDutySleeping() const { return false; }
  virtual int getAvailableLPPTypes(uint8_t* types, int max_count) const { return 0; }
  virtual bool isGPSDetected() const { return false; }
  // A GPS not heard at the start (a module slow to talk, issue #72): listen
  // for it again for `ms`, without blocking. False when the board can have
  // none (nothing started). While gpsSearching(), loop() listens; after it,
  // isGPSDetected() says whether one answered.
  virtual bool searchGps(uint32_t ms) { return false; }
  virtual bool gpsSearching() const { return false; }
  // "gps diag" (issue #72): how the GPS was found, and the receiver's counters.
  virtual void formatGpsDiag(char* out, int n) { snprintf(out, n, "no GPS support"); }

  // Helper functions to manage setting by keys (useful in many places ...)
  const char* getSettingByKey(const char* key) {
    int num = getNumSettings();
    for (int i = 0; i < num; i++) {
      if (strcmp(getSettingName(i), key) == 0) {
        return getSettingValue(i);
      }
    }
    return NULL;
  }
};
