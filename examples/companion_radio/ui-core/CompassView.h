#pragma once
// Tools › Compass, the same on every frontend (ui-new's tape or dial,
// ui-lvgl's dial): which way you're heading and from what, and where the goal
// lies from there -- so the screens only draw it, and say it alike.
//
// The heading: the compass's (Compass.h) where the board has one calibrated,
// standing still too; else the course walked (CourseEngine), which needs a
// fix. The goal: the next bend of a route followed or of Track back, else the
// Locator target (UiCore::goalPos()), measured from the fix.

#include "../TextFit.h"
#include <stdint.h>
#include <stdio.h>
#include "../GeoUtils.h"
#include "../i18n/I18n.h"

namespace compassview {

enum Status : uint8_t {
  OK,               // a heading
  NO_FIX,           // no heading: waiting for a GPS fix
  GPS_OFF,          // no heading: the GPS turned off in the settings
  MOVE,             // no heading: a fix, but standing still (a course needs walking)
  NOT_CALIBRATED,   // no heading: the compass is there, not calibrated, and no course either
};

struct State {
  Status status = NO_FIX;
  int heading = 0;             // degrees from true north (OK)
  bool from_compass = false;   // the compass's, else the course walked (OK)
  bool goal = false;           // somewhere to go, and a fix to measure from
  int goal_deg = 0;            // its bearing from here (goal)
  float goal_km = 0;           // and how far (goal)
  int turn = 0;                // where it lies from the heading, -179..180, + right (OK and goal)
};

static const int AHEAD_DEG = 10;   // the goal within this either side: "ahead"

template <typename Core>
State read(const Core& core) {
  State s;
  int32_t lat = 0, lon = 0, gla = 0, glo = 0;
  const bool here = core.course.currentLocation(lat, lon);
  if (here && core.goalPos(gla, glo)) {
    s.goal = true;
    s.goal_deg = geo::bearingDeg(lat, lon, gla, glo);
    s.goal_km = geo::haversineKm(lat, lon, gla, glo);
  }
  int h;
  if (core.compass.heading(h)) {
    s.status = OK;
    s.heading = h;
    s.from_compass = true;
  } else if (here && core.course.currentCourse(h)) {
    s.status = OK;
    s.heading = h;
  } else if (core.compass.present() && !core.compass.calibrated()) {
    s.status = NOT_CALIBRATED;
  } else if (!here) {
    s.status = core.gpsAvailable() && !core.gpsEnabled() ? GPS_OFF : NO_FIX;
  } else {
    s.status = MOVE;
  }
  if (s.status == OK && s.goal) s.turn = geo::turnDeg(s.goal_deg, s.heading);
  return s;
}

// The goal from the heading: "ahead", "40° right", "40° left".
static inline void turnText(char* out, size_t n, const State& s) {
  const int t = s.turn < 0 ? -s.turn : s.turn;
  if (t < AHEAD_DEG) textfit::copy(out, n, TR("ahead"));
  else textfit::fmt(out, n, "%d\xC2\xB0 %s", t, s.turn > 0 ? TR("right") : TR("left"));
}

// Where the heading comes from.
static inline const char* sourceText(const State& s) { return s.from_compass ? TR("Compass") : TR("GPS course"); }

// Why there's no heading, in a few words.
static inline const char* statusText(Status st) {
  switch (st) {
    case NO_FIX:         return TR("Waiting for a GPS fix");
    case GPS_OFF:        return TR("GPS is off");
    case MOVE:           return TR("Move to set the heading");
    case NOT_CALIBRATED: return TR("Not calibrated");
    default:             return "";
  }
}

}  // namespace compassview
