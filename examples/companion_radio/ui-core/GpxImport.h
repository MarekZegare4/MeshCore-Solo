#pragma once
// A GPX file into a planned route (../PlannedRoute.h), on the device: the L2
// reads them off its SD card. The same result as the site's Route card and
// tools/solo/route.py: every track segment joined in order (else the route's
// points), repeats dropped, then simplified to PlannedRoutes::MAX_POINTS with
// Douglas-Peucker by rank -- the bends stay, the straight stretches go.
//
// The file is read a block at a time and only the tags that matter are looked
// at (<trkpt>, <rtept>, their <ele>, the first <name> of a <trk> / <rte>), so a
// file of any size passes; the points it holds are kept in PSRAM, up to
// MAX_IN. Needs stdio (FILE*): the L2's card, the sim's disk.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <algorithm>
#include "../PlannedRoute.h"
#include "../TextFit.h"
#include "JsonText.h"   // putUtf8
#include "../i18n/I18n.h"

namespace gpximport {

static const int MAX_IN = 200000;   // points read from one file; past that, the rest is left

enum Result : uint8_t { OK, NO_FILE, NO_POINTS, NO_MEMORY, NO_SLOT, WRITE_FAILED };

inline const char* message(Result r) {
  switch (r) {
    case OK:           return TR("Route imported");
    case NO_FILE:      return TR("Can't read the file");
    case NO_POINTS:    return TR("No track or route in it");
    case NO_MEMORY:    return TR("Too big to import");
    case NO_SLOT:      return TR("Route slots full: delete one");
    default:           return TR("Can't write the route");
  }
}

template <class T> static T* bigAlloc(size_t n) {
#if defined(ESP32)
  if (void* p = heap_caps_malloc(n * sizeof(T), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)) return (T*)p;
#endif
  return (T*)malloc(n * sizeof(T));
}

struct Pt { int32_t lat, lon; int16_t ele; uint8_t rte; };

// The value of attribute `name` in a tag's text (`tag`, up to `end`), as a
// number; false when it isn't there.
static bool attr(const char* tag, const char* end, const char* name, double& out) {
  const size_t nl = strlen(name);
  for (const char* p = tag; p + nl + 2 < end; p++) {
    if (memcmp(p, name, nl) != 0 || (p > tag && p[-1] != ' ' && p[-1] != '\t' && p[-1] != '\n' && p[-1] != '\r')) continue;
    const char* q = p + nl;
    while (q < end && (*q == ' ' || *q == '=')) q++;
    if (q >= end || (*q != '"' && *q != '\'')) continue;
    out = strtod(q + 1, nullptr);
    return true;
  }
  return false;
}

// XML text into n bytes: &amp; and its kind, &#322; and &#x142; as the letters
// they stand for, blanks off both ends, cut on a whole character.
static void xmlText(char* out, size_t n, const char* s, size_t len) {
  static const struct { const char* name; char c; } ENT[] = { { "amp;", '&' }, { "lt;", '<' }, { "gt;", '>' }, { "quot;", '"' }, { "apos;", '\'' } };
  auto blank = [](char c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t'; };
  while (len && blank(*s)) { s++; len--; }
  while (len && blank(s[len - 1])) len--;
  char t[160];
  size_t o = 0;
  for (size_t i = 0; i < len && o < sizeof(t) - 5;) {
    const char* p = s + i;
    if (*p == '&') {
      size_t l = 1;
      while (i + l < len && l < 12 && p[l] != ';') l++;
      if (i + l < len && p[l] == ';') {
        uint32_t cp = 0;
        if (p[1] == '#') cp = p[2] == 'x' ? strtoul(p + 3, nullptr, 16) : strtoul(p + 2, nullptr, 10);
        else for (const auto& e : ENT) if (strlen(e.name) == l && !strncmp(p + 1, e.name, l)) cp = (uint8_t)e.c;
        if (cp && cp < 0x110000) { jsonr::putUtf8(cp, t, sizeof(t), o); i += l + 1; continue; }
      }
    }
    t[o++] = *p;
    i++;
  }
  textfit::copyN(out, n, t, textfit::wholeChars(t, o));
}

// Reads the GPX into a PSRAM array; *n points, *name the track's name (if any).
static Result readGpx(FILE* f, Pt*& pts, int& n, char* name, size_t name_n) {
  n = 0;
  name[0] = '\0';
  pts = bigAlloc<Pt>(MAX_IN);
  if (!pts) return NO_MEMORY;
  static const size_t BUF = 4096;
  char* buf = (char*)malloc(BUF + 1);
  if (!buf) { free(pts); pts = nullptr; return NO_MEMORY; }
  size_t have = 0;
  bool in_pt = false, in_ele = false, in_trk = false, want_name = false;
  int ntrk = 0, nrte = 0;
  for (;;) {
    size_t got = fread(buf + have, 1, BUF - have, f);
    have += got;
    buf[have] = '\0';
    size_t i = 0;
    while (i < have) {
      char* lt = (char*)memchr(buf + i, '<', have - i);
      if (!lt) { if (!in_ele && !want_name) i = have; break; }   // a value running past the block: kept
      // Text before a tag: an <ele> or <name> value being read.
      if (in_ele && n > 0) {
        char* e = buf + i;
        if (lt > e) { double v = strtod(e, nullptr); pts[n - 1].ele = (int16_t)(v > 32767 ? 32767 : v < -32767 ? -32767 : lround(v)); }
        in_ele = false;
      }
      if (want_name) {
        static const char CDATA[] = "<![CDATA[";
        const size_t left = buf + have - lt, cd = sizeof(CDATA) - 1;
        if (!strncmp(lt, CDATA, left < cd ? left : cd)) {   // the name as it is, up to "]]>"
          char* end = left > cd ? strstr(lt + cd, "]]>") : nullptr;
          if (!end) { i = lt - buf; break; }   // past the block: next read
          textfit::copyN(name, name_n, lt + cd, end - lt - cd);
          want_name = false;
          i = end + 3 - buf;
          continue;
        }
        xmlText(name, name_n, buf + i, lt - (buf + i));
        want_name = false;
      }
      char* gt = (char*)memchr(lt, '>', buf + have - lt);
      if (!gt) { i = lt - buf; break; }   // the tag runs past the block: next read
      // Tag name, past an optional namespace prefix ("gpx:trkpt").
      const char* t = lt + 1;
      const bool closing = *t == '/';
      if (closing) t++;
      const char* tn = t;
      while (tn < gt && *tn != ' ' && *tn != '/' && *tn != '>' && *tn != ':') tn++;
      if (*tn == ':') t = tn + 1;
      auto is = [&](const char* s) { size_t l = strlen(s); return strncmp(t, s, l) == 0 && (t[l] == ' ' || t[l] == '>' || t[l] == '/' || t[l] == '\t' || t[l] == '\n' || t[l] == '\r'); };
      if (!closing && (is("trkpt") || is("rtept"))) {
        double la, lo;
        const bool rte = t[0] == 'r';
        if (attr(t, gt, "lat", la) && attr(t, gt, "lon", lo) && n < MAX_IN && fabs(la) <= 90 && fabs(lo) <= 180) {
          Pt& p = pts[n++];
          p.lat = (int32_t)lround(la * 1e6);
          p.lon = (int32_t)lround(lo * 1e6);
          p.ele = ROUTE_ELE_NONE;
          p.rte = rte;
          if (rte) nrte++; else ntrk++;
          in_pt = gt[-1] != '/';
        }
      } else if (closing && (is("trkpt") || is("rtept"))) {
        in_pt = false;
      } else if (!closing && is("ele") && in_pt) {
        in_ele = true;
      } else if (!closing && (is("trk") || is("rte"))) {
        in_trk = true;
      } else if (!closing && is("name") && in_trk && !name[0] && n == 0) {
        want_name = true;
      } else if (!closing && (is("trkseg"))) {
        in_trk = false;   // a track's name comes before its segments
      }
      i = gt + 1 - buf;
    }
    if (i < have) memmove(buf, buf + i, have - i);
    have -= i;
    if (have >= BUF) have = 0;   // one tag longer than the buffer: dropped
    if (got == 0) break;
  }
  free(buf);
  // Tracks win; the route's points only when there is no track.
  int k = 0;
  const bool want_rte = ntrk == 0;
  for (int j = 0; j < n; j++) {
    if ((pts[j].rte != 0) != want_rte) continue;
    if (k > 0 && pts[j].lat == pts[k - 1].lat && pts[j].lon == pts[k - 1].lon) continue;   // repeats
    pts[k++] = pts[j];
  }
  n = k;
  (void)nrte;
  if (n < 2) { free(pts); pts = nullptr; return NO_POINTS; }
  return OK;
}

// Douglas-Peucker ranks (metres, the ends +inf), into `rank`, and into `seq`
// when each point was ranked: the ends first, a point always after the one
// that split its span (its parent), so sorting by rank and then by seq keeps
// the parent first where a child, capped, ranks the same. As the site's and
// tools/solo/route.py.
static bool rankPoints(const Pt* pts, int n, float* rank, int* seq) {
  struct Span { int a, b; float cap; };
  Span* stack = bigAlloc<Span>(n + 2);
  if (!stack) return false;
  const float kx = cosf(pts[0].lat * 1e-6f * (float)M_PI / 180.0f) * 0.11132f, ky = 0.110574f;
  for (int i = 0; i < n; i++) rank[i] = 0;
  rank[0] = rank[n - 1] = INFINITY;
  int ranked = 0;
  seq[0] = ranked++;
  seq[n - 1] = ranked++;
  int sp = 0;
  stack[sp++] = { 0, n - 1, INFINITY };
  while (sp) {
    Span s = stack[--sp];
    if (s.b - s.a < 2) continue;
    const float ax = 0, ay = 0;
    const float bx = (pts[s.b].lon - pts[s.a].lon) * kx, by = (pts[s.b].lat - pts[s.a].lat) * ky;
    const float l2 = bx * bx + by * by;
    float best = -1;
    int bi = s.a + 1;
    for (int i = s.a + 1; i < s.b; i++) {
      const float px = (pts[i].lon - pts[s.a].lon) * kx, py = (pts[i].lat - pts[s.a].lat) * ky;
      float t = l2 > 0 ? (px * bx + py * by) / l2 : 0;
      if (t < 0) t = 0; else if (t > 1) t = 1;
      const float ex = ax + t * bx - px, ey = ay + t * by - py;
      const float d = ex * ex + ey * ey;
      if (d > best) { best = d; bi = i; }
    }
    float d = sqrtf(best);
    if (d > s.cap) d = s.cap;   // never above its parent: kept in order
    rank[bi] = d;
    seq[bi] = ranked++;   // every point between the ends splits one span
    stack[sp++] = { s.a, bi, d };   // at most one more span than taken: n + 2 holds them
    stack[sp++] = { bi, s.b, d };
  }
  free(stack);
  return true;
}

// A file read and simplified, not yet written: the slow part (the card, the
// ranking), which may run off the main loop; then write() puts it in a slot.
struct Prepared {
  Pt* pts = nullptr;   // the points kept, in order (PSRAM)
  int count = 0;
  bool ele = false;
  float dev_m = 0;     // how far the simplified line strays from the file's at most
  char name[ROUTE_NAME_LEN] = "";
  void release() { free(pts); pts = nullptr; count = 0; }
};

// `path` read and cut down to `max_points` (0: the device's limit).
static Result prepare(const char* path, const char* fallback_name, int max_points, Prepared& out) {
  out.release();
  out.ele = false; out.dev_m = 0; out.name[0] = '\0';
  FILE* f = fopen(path, "rb");
  if (!f) return NO_FILE;
  Pt* pts = nullptr;
  int n = 0;
  Result r = readGpx(f, pts, n, out.name, sizeof(out.name));
  fclose(f);
  if (r != OK) return r;
  if (!out.name[0] && fallback_name) {
    textfit::copy(out.name, sizeof(out.name), fallback_name);
    char* dot = strrchr(out.name, '.');
    if (dot) *dot = '\0';
  }
  int want = max_points > 0 && max_points < PlannedRoutes::MAX_POINTS ? max_points : PlannedRoutes::MAX_POINTS;
  if (want < 2) want = 2;
  // Which points stay: all, or the `want` best ranked.
  uint8_t* keep = bigAlloc<uint8_t>(n);
  if (!keep) { free(pts); return NO_MEMORY; }
  if (n <= want) {
    memset(keep, 1, n);
  } else {
    float* rank = bigAlloc<float>(n);
    int* order = bigAlloc<int>(n);
    int* seq = bigAlloc<int>(n);
    if (!rank || !order || !seq || !rankPoints(pts, n, rank, seq)) {
      free(rank); free(order); free(seq); free(keep); free(pts);
      return NO_MEMORY;
    }
    for (int i = 0; i < n; i++) order[i] = i;
    std::sort(order, order + n, [&](int a, int b) { return rank[a] != rank[b] ? rank[a] > rank[b] : seq[a] < seq[b]; });
    free(seq);
    memset(keep, 0, n);
    for (int i = 0; i < want; i++) keep[order[i]] = 1;
    out.dev_m = rank[order[want]];
    free(rank); free(order);
  }
  int count = 0;   // the kept ones moved to the front, in order
  for (int i = 0; i < n; i++) if (keep[i]) { if (pts[i].ele != ROUTE_ELE_NONE) out.ele = true; pts[count++] = pts[i]; }
  free(keep);
  out.pts = pts;
  out.count = count;
  return OK;
}

// A prepared route into the first free slot; `p` is released either way.
static Result write(Prepared& p, int& slot_out) {
  slot_out = -1;
  const int slot = PlannedRoutes::freeSlot();
  if (slot < 0) { p.release(); return NO_SLOT; }
  PlannedRoutes w;
  bool ok = w.begin(slot, (uint16_t)p.count, p.ele ? PlannedRoutes::FLAG_ELE : 0, p.name[0] ? p.name : "Route", true);
  for (int i = 0; ok && i < p.count; i++) ok = w.add(p.pts[i].lat, p.pts[i].lon, p.pts[i].ele);
  ok = ok && w.finish();
  p.release();
  if (!ok) { w.abort(); return WRITE_FAILED; }
  slot_out = slot;
  return OK;
}

}  // namespace gpximport
