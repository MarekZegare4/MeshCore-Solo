#pragma once
// Routes for the native firmware tests (Harness.h): positions as metres north
// and east of LAT0, LON0, and a route sent as the site sends one
// (CMD_ROUTE: begin, its points in frames, end).

#include "Harness.h"

#include <cmath>
#include <cstring>
#include <utility>
#include <vector>

namespace fw {

static const uint8_t CMD_ROUTE = 0x7D;
enum { R_INFO, R_GET, R_BEGIN, R_DATA, R_END, R_DELETE, R_ABORT, R_READ };
static const int16_t ELE_NONE = -32768;
static const double LAT0 = 49.25, LON0 = 19.95, M_LAT = 1 / 111320.0;

struct RouteInfo { int slots = 0, max_points = 0, per_frame = 16; uint32_t used = 0; };
inline RouteInfo routeInfo() {
  const Frame f = ask({ CMD_ROUTE, R_INFO });
  RouteInfo i;
  if (f.size() < 11 || f[0] != CMD_ROUTE) return i;
  i.slots = f[3];
  i.max_points = f[4] | f[5] << 8;
  memcpy(&i.used, &f[6], 4);
  i.per_frame = f[10] ? f[10] : 16;
  return i;
}

inline void offset(double north, double east, double& lat, double& lon) {
  lat = LAT0 + north * M_LAT;
  lon = LON0 + east * M_LAT / cos(LAT0 * M_PI / 180);
}

// A route of (north, east) points sent as the site sends one; its slot, or -1.
inline int sendRoute(const std::vector<std::pair<double, double>>& legs, const char* name) {
  const RouteInfo info = routeInfo();
  Frame b{ CMD_ROUTE, R_BEGIN, 0xFF, (uint8_t)legs.size(), (uint8_t)(legs.size() >> 8), 0 };
  b.insert(b.end(), name, name + strlen(name));
  const Frame r = ask(b);
  if (r.size() < 3 || r[0] != CMD_ROUTE) return -1;
  const int slot = r[2];
  for (size_t i = 0; i < legs.size(); i += info.per_frame) {
    const size_t n = std::min(legs.size() - i, (size_t)info.per_frame);
    Frame d{ CMD_ROUTE, R_DATA, (uint8_t)i, (uint8_t)(i >> 8), (uint8_t)n };
    for (size_t k = i; k < i + n; k++) {
      double la, lo;
      offset(legs[k].first, legs[k].second, la, lo);
      const int32_t lat = (int32_t)lround(la * 1e6), lon = (int32_t)lround(lo * 1e6);
      const int16_t ele = ELE_NONE;
      d.insert(d.end(), (const uint8_t*)&lat, (const uint8_t*)&lat + 4);
      d.insert(d.end(), (const uint8_t*)&lon, (const uint8_t*)&lon + 4);
      d.insert(d.end(), (const uint8_t*)&ele, (const uint8_t*)&ele + 2);
    }
    if (ask(d).empty()) return -1;
  }
  const Frame e = ask({ CMD_ROUTE, R_END });
  return !e.empty() && e[0] == CMD_ROUTE ? slot : -1;
}

// A fake fix (the test hooks' "gps") this far north and east of LAT0, LON0.
inline std::string gpsAt(double north, double east) {
  double la, lo;
  offset(north, east, la, lo);
  char cmd[64];
  snprintf(cmd, sizeof(cmd), "fakegps %.6f,%.6f", la, lo);
  return cli(cmd);
}

}  // namespace fw
