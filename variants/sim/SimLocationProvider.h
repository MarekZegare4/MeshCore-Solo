#pragma once

#include <helpers/sensors/LocationProvider.h>
#include <helpers/SensorManager.h>
#include <cmath>
#include <ctime>

// LocationProvider for the sim build: "no fix" until sim_location_set() (at
// the bottom of this file) gives a position, per instance.
//
// The advertised location does not come from a LocationProvider: companion_radio
// reads `sensors.node_lat`/`node_lon` (MyMesh.cpp, createSelfAdvert()), so
// sim_location_set() writes both.
class SimLocationProvider : public LocationProvider {
  long _lat_e6 = 0, _lon_e6 = 0, _alt_mm = 0;
  bool _valid = false;

public:
  long getLatitude() override { return _lat_e6; }
  long getLongitude() override { return _lon_e6; }
  long getAltitude() override { return _alt_mm; }
  long satellitesCount() override { return _valid ? 8 : 0; }
  bool isValid() override { return _valid; }
  long getTimestamp() override { return _valid ? (long)_sim_time() : 0; }
  void reset() override { _valid = false; }
  void begin() override { }
  void stop() override { }
  void loop() override { }
  bool isActive() override { return _valid; }
  void sendSentence(const char* sentence) override { }

  void set(double lat_deg, double lon_deg, float alt_m = 0.0f) {
    _lat_e6 = lround(lat_deg * 1e6);
    _lon_e6 = lround(lon_deg * 1e6);
    _alt_mm = (long)(alt_m * 1000.0f);
    _valid = true;
  }
};

// Single instance, mirroring the pattern of every other Sim* global
// (board/radio_driver/rtc_clock/sensors) declared in target.h/target.cpp.
// Typed as SimSensorManager, not the SensorManager base, because C++
// requires every declaration of the same global variable to agree on its
// exact type -- target.cpp's actual `SimSensorManager sensors;` definition
// would otherwise conflict with a base-typed extern here. This only
// compiles because target.h includes SimSensorManager.h (which declares
// the class) before this file -- see target.h's own comment on that
// ordering.
extern SimSensorManager sensors;   // defined in variants/sim/target.cpp
inline SimLocationProvider& sim_location_provider() {
  static SimLocationProvider instance;
  return instance;
}

inline void sim_location_apply(double lat_deg, double lon_deg, float alt_m = 0.0f) {
  sim_location_provider().set(lat_deg, lon_deg, alt_m);
  sensors.node_lat = lat_deg;
  sensors.node_lon = lon_deg;
  sensors.node_altitude = alt_m;
}

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
// C linkage (no default args, unlike sim_location_apply() above) so JS's
// ccall('sim_location_set', ...) can find it by its exact, unmangled name.
extern "C" inline EMSCRIPTEN_KEEPALIVE void sim_location_set(float lat_deg, float lon_deg, float alt_m) {
  sim_location_apply(lat_deg, lon_deg, alt_m);
}
#endif
