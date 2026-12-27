#pragma once
// The GPS trail over the companion protocol: CMD_TRAIL, Solo's (as CMD_ROUTE,
// MyMeshRoutes.h). The one being recorded and the saved ones (SavedTrails.h)
// read point by point, over USB and Bluetooth alike; a saved one put back from
// a backup. Not part of upstream MyMesh.cpp: included at its bottom.
//
// The clients: the configurator's Routes & trail tab and its backup,
// tools/solo/trail.py, tools/solo/config.py. All values little-endian; a reply is
// RESP_CODE_TRAIL with the sub-command echoed, or RESP_CODE_OK / RESP_CODE_ERR.
//
//   0 INFO               -> [sub] [ver] [saved slots] [max_points:4] [per_frame]
//   1 GET   [id]         -> [sub] [id] [gen] [flags] [first:4] [count:4] [secs:4] [t0:4] [t1:4] [length_m:4]
//                           id 0: the live one, 1..: the saved ones, newest first;
//                           flags bit 0: recording. NOT_FOUND: no trail there
//   2 READ  [id] [at:4]  -> [sub] [id] [gen] [at:4] [n] n * point   (n 0: past the end)
//   3 BEGIN [count:4] [secs:4]        -> [sub] [id]    TABLE_FULL: no empty slot, or no room
//   4 DATA  [at:4] [n] n * point      -> OK            in order, else the upload ends
//   5 END                             -> [sub] [id]
//   6 ABORT                           -> OK
//
// A point: [lat_1e6:4] [lon_1e6:4] [utc:4] [alt_m:2] [flags]; alt -32768: not
// known; flags bit 0: a new segment starts here; bit 1: bit 2 tells whether a
// repeater was heard lately on the way here.
//
// The live trail moves while it's read: `at` counts from its very first point,
// and GET's `first` is the oldest still held. A full one that drops points
// answers a READ of a dropped one from the oldest it has. A gen other than
// GET's: the trail was cleared, loaded or saved over; start again.

#include "ReadAhead.h"
#include "SavedTrails.h"
#include <helpers/Watchdog.h>

#define RESP_CODE_TRAIL  0x7B

namespace trail_cmd {
  enum : uint8_t { INFO = 0, GET = 1, READ = 2, BEGIN = 3, DATA = 4, END = 5, ABORT = 6 };
  static const uint8_t PROTO_VER = 1;
  static const int     PT_BYTES = 15;
  static const int     PER_FRAME = (MAX_FRAME_SIZE - 9) / PT_BYTES;

  inline void put32(uint8_t* p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }
  inline uint32_t get32(const uint8_t* p) { return p[0] | (p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
  inline void putPoint(uint8_t* p, const TrailPoint& t) {
    put32(p, (uint32_t)t.lat_1e6); put32(p + 4, (uint32_t)t.lon_1e6); put32(p + 8, t.ts);
    p[12] = (uint8_t)t.alt_m; p[13] = (uint8_t)((uint16_t)t.alt_m >> 8);
    p[14] = t.flags & TRAIL_FLAGS;
  }
  inline TrailPoint getPoint(const uint8_t* p) {
    TrailPoint t;
    memset(&t, 0, sizeof(t));
    t.lat_1e6 = (int32_t)get32(p); t.lon_1e6 = (int32_t)get32(p + 4); t.ts = get32(p + 8);
    t.alt_m = (int16_t)(p[12] | (p[13] << 8));
    t.flags = p[14] & TRAIL_FLAGS;
    return t;
  }
}

void MyMesh::handleTrailCommand(const uint8_t* frame, size_t len) {
  using namespace trail_cmd;
  if (len < 2) { writeErrFrame(ERR_CODE_ILLEGAL_ARG); return; }
  const uint8_t sub = frame[1];
  const TrailStore* live = _listener ? _listener->liveTrail() : nullptr;
  SavedTrails::Upload& up = SavedTrails::uploading();
  int i = 0;
  out_frame[i++] = RESP_CODE_TRAIL;
  out_frame[i++] = sub;

  if (sub == INFO) {
    out_frame[i++] = PROTO_VER;
    out_frame[i++] = SavedTrails::fs() ? SavedTrails::SLOTS : 0;
    put32(&out_frame[i], TrailStore::CAPACITY); i += 4;
    out_frame[i++] = PER_FRAME;
    _serial->writeFrame(out_frame, i);

  } else if (sub == GET || sub == READ) {
    if (len < (sub == GET ? 3u : 7u)) { writeErrFrame(ERR_CODE_ILLEGAL_ARG); return; }
    const uint8_t id = frame[2];
    out_frame[i++] = id;
    uint32_t first = 0, count = 0, ms = 0;
    SavedTrails::Info in;
    ReadAhead& ahead = ReadAhead::block();
    const uint32_t key = ReadAhead::key(ReadAhead::TRAIL, id, SavedTrails::generation());
    int held = PER_FRAME;
    if (id && sub == READ) {   // of a block read before: the file not opened again
      const uint32_t at = get32(&frame[3]);
      if (const TrailPoint* p = ahead.get<TrailPoint>(key, at, held)) {
        out_frame[i++] = (uint8_t)SavedTrails::generation();
        put32(&out_frame[i], at); i += 4;
        out_frame[i++] = (uint8_t)held;
        for (int k = 0; k < held; k++, i += PT_BYTES) putPoint(&out_frame[i], p[k]);
        ahead.sent(at + held);
        _serial->writeFrame(out_frame, i);
        return;
      }
    }
    if (id == 0) {
      if (live) { first = live->dropped(); count = live->countNow(); ms = live->currentAccumulatedMs(); }
    } else if (SavedTrails::info(id - 1, in)) {
      count = in.count; ms = in.ms;
    }
    if (!count) { writeErrFrame(ERR_CODE_NOT_FOUND); return; }
    out_frame[i++] = id ? (uint8_t)SavedTrails::generation() : (uint8_t)live->gen();

    if (sub == GET) {
      uint32_t t0 = in.first.ts, t1 = in.last.ts, meters = 0;
      if (id == 0) {
        t0 = live->pointNow(0).ts; t1 = live->pointNow(count - 1).ts;
        meters = live->totalDistanceMeters();
      } else {
        float m = 0;
        TrailPoint was = in.first;
        SavedTrails::forEach(id - 1, [&](const TrailPoint& p, uint32_t k) {
          if (k && !(p.flags & TRAIL_FLAG_SEG_START)) m += TrailStore::haversineMeters(was.lat_1e6, was.lon_1e6, p.lat_1e6, p.lon_1e6);
          was = p;
          if ((k & 1023) == 1023) watchdog::feed();
        });
        meters = (uint32_t)m;
      }
      out_frame[i++] = id == 0 && live->isActive() ? 1 : 0;
      for (uint32_t v : { first, count, ms / 1000, t0, t1, meters }) { put32(&out_frame[i], v); i += 4; }
      _serial->writeFrame(out_frame, i);
      return;
    }

    static_assert(9 + PER_FRAME * PT_BYTES <= MAX_FRAME_SIZE, "a READ reply is one frame");
    uint32_t at = get32(&frame[3]);
    if (at < first) at = first;
    const uint32_t k0 = at - first;
    int n = k0 >= count ? 0 : count - k0 < (uint32_t)PER_FRAME ? (int)(count - k0) : PER_FRAME;
    TrailPoint now[PER_FRAME];
    const TrailPoint* pts = now;
    if (id == 0) {
      for (int k = 0; k < n; k++) now[k] = live->pointNow((int)k0 + k);
    } else if (n) {
      File f = SavedTrails::openRead(id - 1);
      const bool read = f && ahead.fill<TrailPoint>(key, k0, count, PER_FRAME,
          [&](TrailPoint* out, int m) { return SavedTrails::readPoints(f, in.version, k0, m, out); });
      if (f) f.close();
      pts = read ? ahead.get<TrailPoint>(key, k0, n) : nullptr;
      if (!pts) { writeErrFrame(ERR_CODE_FILE_IO_ERROR); return; }
    }
    put32(&out_frame[i], at); i += 4;
    out_frame[i++] = (uint8_t)n;
    for (int k = 0; k < n; k++, i += PT_BYTES) putPoint(&out_frame[i], pts[k]);
    if (id) ahead.sent(k0 + n);
    _serial->writeFrame(out_frame, i);

  } else if (sub == BEGIN) {
    if (len < 10) { writeErrFrame(ERR_CODE_ILLEGAL_ARG); return; }
    const SavedTrails::Result r = up.begin(get32(&frame[2]), get32(&frame[6]) * 1000UL);
    if (r != SavedTrails::OK) {
      writeErrFrame(r == SavedTrails::FULL || r == SavedTrails::NO_ROOM ? ERR_CODE_TABLE_FULL
                    : r == SavedTrails::NO_FS ? ERR_CODE_UNSUPPORTED_CMD : ERR_CODE_ILLEGAL_ARG);
      return;
    }
    out_frame[i++] = (uint8_t)(up.slot() + 1);
    _serial->writeFrame(out_frame, i);

  } else if (sub == DATA) {
    if (!up.open()) { writeErrFrame(ERR_CODE_BAD_STATE); return; }
    const int n = len < 7 ? 0 : frame[6];
    if (!n || get32(&frame[2]) != up.written() || len < (size_t)(7 + n * PT_BYTES)) {
      up.abort(); writeErrFrame(ERR_CODE_ILLEGAL_ARG); return;
    }
    for (int k = 0; k < n; k++)
      if (!up.add(getPoint(&frame[7 + k * PT_BYTES]))) { up.abort(); writeErrFrame(ERR_CODE_FILE_IO_ERROR); return; }
    writeOKFrame();

  } else if (sub == END) {
    if (!up.open()) { writeErrFrame(ERR_CODE_BAD_STATE); return; }
    const int slot = up.slot();
    if (!up.finish()) { writeErrFrame(ERR_CODE_FILE_IO_ERROR); return; }
    out_frame[i++] = (uint8_t)(slot + 1);
    _serial->writeFrame(out_frame, i);

  } else if (sub == ABORT) {
    up.abort();
    writeOKFrame();

  } else {
    writeErrFrame(ERR_CODE_UNSUPPORTED_CMD);
  }
}
