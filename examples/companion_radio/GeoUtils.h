#pragma once
// Shared geographic helpers used by the navigation features (Nearby Nodes,
// Waypoints, trail course-over-ground). Coordinates are fixed-point degrees
// scaled by 1e6 (the same representation used by the GPS provider and the
// contact/trail records). All functions are pure and header-inline.

#include "TextFit.h"
#include <Arduino.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <mecp_text.h>

#ifndef M_PI
  #define M_PI 3.14159265358979323846
#endif

namespace geo {

// Great-circle distance between two 1e6-scaled lat/lon points, in kilometres.
inline float haversineKm(int32_t lat1, int32_t lon1, int32_t lat2, int32_t lon2) {
  static const float DEG2RAD = (float)M_PI / 180.0f;
  float la1 = lat1 * (1e-6f * DEG2RAD);
  float la2 = lat2 * (1e-6f * DEG2RAD);
  float dla = (lat2 - lat1) * (1e-6f * DEG2RAD);
  float dlo = (lon2 - lon1) * (1e-6f * DEG2RAD);
  float a   = sinf(dla/2)*sinf(dla/2) + cosf(la1)*cosf(la2)*sinf(dlo/2)*sinf(dlo/2);
  return 6371.0f * 2.0f * asinf(sqrtf(a));
}

// Initial bearing from point 1 to point 2, degrees 0..359 (0 = north).
inline int bearingDeg(int32_t lat1, int32_t lon1, int32_t lat2, int32_t lon2) {
  static const float DEG2RAD = (float)M_PI / 180.0f;
  float la1 = lat1 * (1e-6f * DEG2RAD);
  float la2 = lat2 * (1e-6f * DEG2RAD);
  float dla = (lat2 - lat1) * (1e-6f * DEG2RAD);
  float dlo = (lon2 - lon1) * (1e-6f * DEG2RAD);
  // The north part, cos(la1)sin(la2) - sin(la1)cos(la2)cos(dlo), written as
  // sin(dla) + 2 sin(la1)cos(la2)sin²(dlo/2): the same, but without taking two
  // near-equal numbers apart, which in float put a point 5 m off by up to 9°.
  float s   = sinf(dlo / 2);
  float b   = atan2f(sinf(dlo)*cosf(la2),
                     sinf(dla) + 2.0f*sinf(la1)*cosf(la2)*s*s) * (180.0f / (float)M_PI);
  if (b < 0.0f) b += 360.0f;
  return (int)(b + 0.5f) % 360;
}

// 8-point cardinal label for a bearing in degrees.
inline const char* bearingCardinal(int deg) {
  static const char* const dirs[] = { "N","NE","E","SE","S","SW","W","NW" };
  return dirs[((deg + 22) % 360) / 45];
}

// How far to turn from course `cog` to bearing `to` (degrees): -180..179, right
// positive. Within AHEAD_DEG either way the target counts as straight on.
static const int AHEAD_DEG = 12;
inline int turnDeg(int to, int cog) { return (((to - cog) % 360 + 540) % 360) - 180; }
inline bool isAhead(int turn) { return turn <= AHEAD_DEG && turn >= -AHEAD_DEG; }

// "50.06143,19.93658": a coordinate as messages carry it, and parseLatLon reads
// back. `spaced` ("50.06143, 19.93658") to show it, or to edit it.
inline void fmtLatLon(char* buf, int n, int32_t lat_1e6, int32_t lon_1e6, bool spaced = false) {
  snprintf(buf, n, spaced ? "%.5f, %.5f" : "%.5f,%.5f", lat_1e6 / 1e6, lon_1e6 / 1e6);
}

// Human distance string. Metric: "850m" / "2.3km" / "140km". Imperial:
// "850ft" / "2.3mi" / "140mi" (feet below ~1000 ft, then miles). `spaced`
// puts a space before the unit ("850 m"), for value rows with room for it.
inline void fmtDist(char* buf, int n, float km, bool imperial, bool spaced = false) {
  const char* sp = spaced ? " " : "";
  if (imperial) {
    float ft = km * 3280.84f;
    if (ft < 1000.0f) { snprintf(buf, n, "%d%sft", (int)(ft + 0.5f), sp); return; }
    float mi = km * 0.621371f;
    if (mi < 100.0f)  snprintf(buf, n, "%.1f%smi", mi, sp);
    else              snprintf(buf, n, "%d%smi",  (int)(mi + 0.5f), sp);
  } else {
    if      (km < 1.0f)   snprintf(buf, n, "%d%sm",   (int)(km * 1000 + 0.5f), sp);
    else if (km < 100.0f) snprintf(buf, n, "%.1f%skm", km, sp);
    else                  snprintf(buf, n, "%d%skm",  (int)(km + 0.5f), sp);
  }
}

// Compact age tag for a timestamp, e.g. "12s" / "5m" / "3h" / "2d" — sized to
// sit inline after a name (unlike a full "X ago" sentence). Empty string for
// a genuinely unknown (0) timestamp (callers like NearbyScreen::fmtAge() rely
// on this to show "unknown" for a contact never actually heard from, which a
// clamped "0s ago" would misreport as just-seen). A timestamp slightly ahead
// of `now` (sender/receiver clock skew -- e.g. an incoming message whose
// sender's clock runs a little fast, or ours hasn't synced yet) clamps to
// "0s" instead of going blank, since it did just arrive. Takes `now` rather
// than reading the RTC itself, so this stays a pure function like the rest
// of this file. An e-ink build says "<1m" for the first minute: a count of
// seconds would refresh the panel every second.
// A height or a climb, always in the small unit: "1850 m", "6070 ft".
inline void fmtHeight(char* buf, int n, int m, bool imperial) {
  snprintf(buf, n, "%d %s", imperial ? (int)lroundf(m * 3.28084f) : m, imperial ? "ft" : "m");
}
// A setting's threshold in metres, its feet rounded to tens: "250 m", "820 ft".
inline void fmtThreshold(char* buf, int n, int m, bool imperial) {
  snprintf(buf, n, "%d %s", imperial ? (int)lroundf(m * 0.328084f) * 10 : m, imperial ? "ft" : "m");
}

inline void fmtAgeShort(char* buf, int n, uint32_t now, uint32_t lastmod) {
  if (lastmod == 0) { buf[0] = '\0'; return; }
  uint32_t age = (now > lastmod) ? (now - lastmod) : 0;
#if defined(EINK_DISPLAY_MODEL)
  if      (age < 60)    snprintf(buf, n, "<1m");
#else
  if      (age < 60)    snprintf(buf, n, "%us", (unsigned)age);
#endif
  else if (age < 3600)  snprintf(buf, n, "%um", (unsigned)(age / 60));
  else if (age < 86400) snprintf(buf, n, "%uh", (unsigned)(age / 3600));
  else                  snprintf(buf, n, "%ud", (unsigned)(age / 86400));
}

// MECP (lib/mecp, github.com/mecp-org/MECP), read next to Solo's own tags:
// "MECP/<severity 0-3>/<codes> <freetext>", e.g. "MECP/0/B01 P05 50.06,19.93".
// Where one starts in `text`: at its start, or after a channel's "name: ".
inline const char* mecpStart(const char* text) {
  if (!text) return nullptr;
  if (strncmp(text, "MECP/", 5) == 0) return text;
  const char* s = strstr(text, ": ");
  return s && strncmp(s + 2, "MECP/", 5) == 0 ? s + 2 : nullptr;
}

// An MECP message of one code at a position (the GPS coordinates convention:
// "lat,lon" after the codes), for Message::encode().
inline mecp::Message mecpAt(mecp::Severity sev, mecp::Code code, int32_t lat_1e6, int32_t lon_1e6) {
  mecp::Message m;
  m.severity = sev;
  m.codes[m.code_count++] = code;
  m.gps.lat = lat_1e6 / 1e6;
  m.gps.lon = lon_1e6 / 1e6;
  return m;
}

// Tag marking a shared waypoint inside a message: "[WAY]<lat>,<lon> <label>".
// A plain {loc} expansion ("<lat>,<lon>") parses too — the tag just adds intent
// and a label, and keeps the text readable on apps/firmware that don't know it.
#define WAYPOINT_MSG_TAG "[WAY]"

// Scan a message for an embedded "lat,lon" location (decimal degrees, the same
// text {loc} emits). If a WAYPOINT_MSG_TAG precedes it, the trailing text is
// taken as the label; so in an MECP "Rendezvous at" (C08), "MECP/3/C08 lat,lon label". Returns true and fills lat/lon (1e6-scaled) on a valid,
// in-range coordinate; label (optional) gets the trimmed tag suffix or "".
inline bool parseLatLon(const char* text, int32_t& lat_1e6, int32_t& lon_1e6,
                               char* label = nullptr, int label_n = 0) {
  if (label && label_n > 0) label[0] = '\0';
  if (!text) return false;

  const char* tag  = strstr(text, WAYPOINT_MSG_TAG);
  const char* scan = tag ? tag + strlen(WAYPOINT_MSG_TAG) : text;
  if (!tag) {
    const char* s = mecpStart(text);
    mecp::Message m;
    if (s && mecp::decodeTyped(s, m) && m.hasCode({ 'C', 8 })) tag = scan = s;   // the header and codes hold no "x.y,"
  }

  for (const char* p = scan; *p; p++) {
    if (*p != '-' && *p != '+' && *p != '.' && !isdigit((unsigned char)*p)) continue;
    char* end = nullptr;
    double la = strtod(p, &end);
    if (end == p) continue;
    if (!memchr(p, '.', end - p)) continue;           // require a decimal point (skip "5,6")
    const char* q = end;
    while (*q == ' ') q++;
    if (*q != ',') { p = end - 1; continue; }
    q++;
    while (*q == ' ') q++;
    char* end2 = nullptr;
    double lo = strtod(q, &end2);
    if (end2 == q) continue;
    if (!(la >= -90.0 && la <= 90.0 && lo >= -180.0 && lo <= 180.0)) continue;

    lat_1e6 = (int32_t)(la * 1e6 + (la < 0 ? -0.5 : 0.5));   // round in double — float loses ~1m at 1e8
    lon_1e6 = (int32_t)(lo * 1e6 + (lo < 0 ? -0.5 : 0.5));
    if (label && label_n > 0 && tag) {                // label only from a tagged share
      const char* s = end2;
      while (*s == ' ') s++;
      int n = 0;
      n = textfit::copy(label, (size_t)label_n, s);
      while (n > 0 && label[n - 1] == ' ') n--;        // trim trailing spaces
      label[n] = '\0';
    }
    return true;
  }
  return false;
}

// A waypoint for a message, as MECP's "Rendezvous at" (C08), which other apps
// read too: "MECP/3/C08 lat,lon label". ("[WAY]lat,lon label", Solo's own
// before, is still read, and is the fallback for a buffer too small.)
inline void fmtWaypointShare(char* buf, int n, int32_t lat_1e6, int32_t lon_1e6, const char* label) {
  if (n <= 0) return;
  buf[0] = '\0';
  int o = (int)mecpAt(mecp::Severity::Routine, { 'C', 8 }, lat_1e6, lon_1e6).encode(buf, n);
  if (!o) {
    o = snprintf(buf, n, WAYPOINT_MSG_TAG);
    if (o < 0 || o >= n) return;
    fmtLatLon(buf + o, n - o, lat_1e6, lon_1e6);
  }
  if (label && label[0]) { size_t l = strlen(buf); textfit::fmt(buf + l, n - l, " %s", label); }
  for (size_t l = strlen(buf); l > 0 && (buf[l - 1] == ' ' || buf[l - 1] == '\t');) buf[--l] = '\0';   // MECP can't end in a space or tab
}

// Tag marking a live position share inside a message: "[LOC]<lat>,<lon>".
// Distinct from WAYPOINT_MSG_TAG: a waypoint is a static point-of-interest to
// save, whereas this announces the *sender's own* current position so the
// receiver can update its bearing/track on that node. Both reuse parseLatLon
// for the coordinate, and both stay readable on firmware/apps that don't know
// the tag (it just looks like a coordinate).
#define LOCATION_MSG_TAG "[LOC]"

// "[LOC]lat,lon", then `name` when given: a DM has no sender in front of it.
inline void fmtLocShare(char* buf, int n, int32_t lat_1e6, int32_t lon_1e6, const char* name = nullptr) {
  int o = snprintf(buf, n, LOCATION_MSG_TAG);
  if (o < 0 || o >= n) return;
  fmtLatLon(buf + o, n - o, lat_1e6, lon_1e6);
  if (name && name[0]) { size_t l = strlen(buf); textfit::fmt(buf + l, n - l, " %s", name); }
}

// Your position once, to a conversation picked, as MECP's "At GPS
// coordinates" (P05): "MECP/3/P05 lat,lon". A live share stays [LOC]
// (fmtLocShare): sent every few minutes, it would be a message each time in an
// MECP app.
inline void fmtPositionOnce(char* buf, int n, int32_t lat_1e6, int32_t lon_1e6) {
  if (n <= 0) return;
  if (mecpAt(mecp::Severity::Routine, { 'P', 5 }, lat_1e6, lon_1e6).encode(buf, n)) return;
  fmtLocShare(buf, n, lat_1e6, lon_1e6);
}

// Tag starting an SOS: "[SOS] <the sender's own text, built from placeholders>"
// (ui-core/SosEngine.h). Only at the very start of `text` (without the
// sender's name in front), so a message that mentions one isn't taken for it.
#define SOS_MSG_TAG "[SOS]"

// An MECP message that is an SOS: a distress beacon (B01), or a MAYDAY that
// isn't a drill or a test (D01, D02). Never an acknowledgement (B02) or a
// call-off (B03), whatever their severity: another app may send them at 0.
inline bool isMecpSos(const mecp::Message& m) {
  const mecp::Beacon b = m.beacon();
  if (b == mecp::Beacon::Active) return true;
  if (b == mecp::Beacon::Ack || b == mecp::Beacon::Cancel) return false;
  return m.severity == mecp::Severity::Mayday && !m.hasCode({ 'D', 1 }) && !m.hasCode({ 'D', 2 });
}

// An MECP message's position (the decoder's GPS coordinates convention).
inline bool mecpLatLon(const mecp::Message& m, int32_t& lat_1e6, int32_t& lon_1e6) {
  if (!m.hasGPS()) return false;
  lat_1e6 = (int32_t)(m.gps.lat * 1e6 + (m.gps.lat < 0 ? -0.5 : 0.5));
  lon_1e6 = (int32_t)(m.gps.lon * 1e6 + (m.gps.lon < 0 ? -0.5 : 0.5));
  return true;
}

// `text` (without the sender's name in front) an SOS: "[SOS] ..." or an MECP one.
inline bool isSos(const char* text) {
  if (!text) return false;
  if (strncmp(text, SOS_MSG_TAG, strlen(SOS_MSG_TAG)) == 0) return true;
  mecp::Message m;
  return strncmp(text, "MECP/", 5) == 0 && mecp::decodeTyped(text, m) && isMecpSos(m);
}

// An MECP beacon's state in `text` (without the sender's name in front): B02 an
// SOS acknowledged, B03 one called off. Beacon::None for anything else.
inline mecp::Beacon mecpBeacon(const char* text) {
  mecp::Message m;
  if (!text || strncmp(text, "MECP/", 5) != 0 || !mecp::decodeTyped(text, m)) return mecp::Beacon::None;
  return m.beacon();
}

// An SOS with a position: its first coordinate (the sender's {loc}, which goes
// first unless the text puts it elsewhere; MECP: in the freetext).
inline bool parseSos(const char* text, int32_t& lat_1e6, int32_t& lon_1e6) {
  if (!isSos(text)) return false;
  if (text[0] == '[') return parseLatLon(text + strlen(SOS_MSG_TAG), lat_1e6, lon_1e6);
  mecp::Message m;
  mecp::decodeTyped(text, m);
  return mecpLatLon(m, lat_1e6, lon_1e6);
}

// True if `text` carries a LOCATION_MSG_TAG share; fills lat/lon (1e6-scaled)
// from the coordinate that follows it. Returns false for plain text, for a
// bare coordinate, or for a [WAY] share — only an explicit [LOC] tag counts,
// so ordinary messages that happen to contain digits don't move anyone's pin.
// An MECP "at GPS coordinates" (P05) counts too, unless it's an SOS (that one
// goes to parseSos): "MECP/3/P05 50.06143,19.93658".
inline bool parseLocShare(const char* text, int32_t& lat_1e6, int32_t& lon_1e6) {
  if (!text) return false;
  const char* tag = strstr(text, LOCATION_MSG_TAG);
  if (tag) return parseLatLon(tag + strlen(LOCATION_MSG_TAG), lat_1e6, lon_1e6);
  const char* s = mecpStart(text);
  mecp::Message m;
  if (!s || !mecp::decodeTyped(s, m) || !m.hasCode({ 'P', 5 }) || isMecpSos(m)) return false;
  return mecpLatLon(m, lat_1e6, lon_1e6);
}

}  // namespace geo
