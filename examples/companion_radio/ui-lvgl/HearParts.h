#pragma once
// What the screens that listen share (SdrScreen.h, SondeScreen.h, ScanScreen.h, AirScreen.h).
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp before SdrScreen.h.

#if HAS_AIR
#include <helpers/sensors/GpsSky.h>
namespace gpsview { static GpsSky* sky(); }   // GpsScreen.h

// Out of sight, for the screen's options (Options.h) alone.
static lv_obj_t* sdrOption(lv_obj_t* body, const char* opts, int sel, const char* name, lv_event_cb_t cb) {
  lv_obj_t* c = choiceCreate(body, opts, sel, name);
  lv_obj_set_ignore_layout(c, true);
  lv_obj_add_event_cb(c, cb, LV_EVENT_VALUE_CHANGED, NULL);
  toOptions(c, true, name);
  return c;
}

// What the GPS says the sea's level is over the ellipsoid here (some 40 m in
// Poland), kept for when it's off: others tell their height from the latter.
static float geoidM() {
  static int kept = -1;
  if (kept < 0) kept = lvport::nvs::getU8("mc_sdr", "geoid", 110);
  const GpsSky* g = gpsview::sky();
  if (g && g->geoid_m != 0) {
    const int v = LV_CLAMP(1, (int)lroundf(g->geoid_m) + 110, 250);
    if (abs(v - kept) > 1) { kept = v; lvport::nvs::putU8("mc_sdr", "geoid", v); }
  }
  return kept - 110;
}

// Where you are, or else where the node was said to be.
bool UITask::sondeFrom(int32_t& lat, int32_t& lon) const {
  if (_core->course.currentLocation(lat, lon)) return true;
  if (!_sensors || (_sensors->node_lat == 0 && _sensors->node_lon == 0)) return false;
  lat = (int32_t)lround(_sensors->node_lat * 1e6);
  lon = (int32_t)lround(_sensors->node_lon * 1e6);
  return true;
}
#endif  // HAS_AIR
