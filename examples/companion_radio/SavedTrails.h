#pragma once
// The saved trails (Trail file > Save, the auto-save at power-off): two, the
// newest in /trail, the one before it in /trail.1. The format is
// TrailStore::writeTo()'s: a header, the recorded time, the points.
//
// A save of the recording already in /trail, gone on since, takes its place;
// a new one pushes /trail to /trail.1. "The same" by its last point being
// among the points saved, so a clock never set doesn't matter, nor a trail
// loaded and carried on.
//
// Bulk files (StorageMap.h): on DataStore::getBulkFS(), where the routes and
// the kept messages are, and only when there's room beside what's held for the
// contacts and settings. Until 2.5.1 there was one, on the primary filesystem
// (the ExtraFS boards' 28 KB, where a full one, its temp copy and the settings
// at their largest didn't fit): found there it is read from there, and moved
// by the next save.
//
// Included after MyMesh.h (the_mesh, File), as PlannedRoute.h.

#include "Trail.h"
#include "DataStore.h"
#include "StorageMap.h"
#include <helpers/SafeFile.h>

class SavedTrails {
public:
  static const int SLOTS = 2;   // 0: the newest
  static const uint32_t HEADER = 12;   // before the points: persist::writeHeader(), the recorded ms
  enum Result : uint8_t { OK, NO_FS, MISSING, FAILED, NO_ROOM, FULL };

  struct Info {
    uint32_t count = 0;
    uint32_t ms = 0;       // recorded time
    uint8_t  version = 0;
    TrailPoint first, last;
  };

  static FILESYSTEM* fs() {
    DataStore* ds = the_mesh.getDataStore();
    return ds ? ds->getBulkFS() : nullptr;
  }

  // Bumped on every change to the files: whoever reads one in parts
  // (MyMeshTrail.h) sees that it isn't the same any more.
  static uint16_t& generation() { static uint16_t g = 0; return g; }

  // A slot's file from its start, closed by the caller. Only with the
  // DataStore there (fs() checked first: a File can't be made without one).
  static File openRead(int slot) {
    DataStore* ds = the_mesh.getDataStore();
    if (slot != 0) return DataStore::openRead(fs(), OLD);
    // A power cut between /trail's move and the temp file's leaves that one
    // alone, whole; not one being written now.
    if (!uploading().open()) safefile::recover(fs(), TMP, NEW);
    File f = DataStore::openRead(fs(), NEW);
    if (!f && fs() != ds->getPrimaryFS()) f = ds->openRead(NEW);
    return f;
  }

  // False when the slot is empty, or not a trail.
  static bool info(int slot, Info& out) {
    if (!fs() || slot < 0 || slot >= SLOTS) return false;
    File f = openRead(slot);
    if (!f) return false;
    const bool ok = readInfo(f, out);
    f.close();
    return ok;
  }
  static bool exists(int slot) {
    if (!fs()) return false;
    File f = openRead(slot);
    const bool ok = (bool)f;
    if (f) f.close();
    return ok;
  }
  static bool readInfo(File& f, Info& out) {
    uint16_t n = 0;
    if (!persist::readHeader(f, TrailStore::SAVE_MAGIC, TrailStore::SAVE_VERSION, n, 1, &out.version)) return false;
    if (f.read((uint8_t*)&out.ms, sizeof(out.ms)) != (int)sizeof(out.ms)) return false;
    const uint32_t size = f.size(), there = size > HEADER ? (size - HEADER) / sizeof(TrailPoint) : 0;
    out.count = n < there ? n : there;
    return out.count && readPoints(f, out.version, 0, 1, &out.first) == 1
        && readPoints(f, out.version, out.count - 1, 1, &out.last) == 1;
  }
  // Points [at, at + n) of an open file; how many were read.
  static int readPoints(File& f, uint8_t version, uint32_t at, int n, TrailPoint* out) {
    if (n <= 0 || !f.seek(HEADER + at * sizeof(TrailPoint))) return 0;
    int got = f.read((uint8_t*)out, (size_t)n * sizeof(TrailPoint));
    got = got > 0 ? got / (int)sizeof(TrailPoint) : 0;
    if (version < 2) for (int i = 0; i < got; i++) out[i].alt_m = TRAIL_ALT_NONE;   // was padding
    return got;
  }
  // fn(const TrailPoint&, uint32_t index) for every point, a block at a time.
  template <class Fn>
  static bool forEach(int slot, Fn fn) {
    if (!fs()) return false;
    File f = openRead(slot);
    if (!f) return false;
    Info in;
    bool ok = readInfo(f, in);
    TrailPoint buf[16];
    for (uint32_t i = 0; ok && i < in.count; ) {
      const int n = readPoints(f, in.version, i, in.count - i < 16 ? (int)(in.count - i) : 16, buf);
      ok = n > 0;
      for (int k = 0; k < n; k++) fn(buf[k], i + k);
      i += n;
    }
    f.close();
    return ok;
  }

  static bool same(const TrailPoint& a, const TrailPoint& b) {
    return a.lat_1e6 == b.lat_1e6 && a.lon_1e6 == b.lon_1e6 && a.ts == b.ts;
  }

  // The live trail, newest from now on.
  static Result save(TrailStore& t) {
    DataStore* ds = the_mesh.getDataStore();
    FILESYSTEM* f = fs();
    if (!ds || !f) return NO_FS;
    uploading().abort();   // through the same temp file
    t.settle();            // the latest position with it
    const int n = t.count();
    Info had;
    bool go_on = false;    // /trail holds this recording, as it was
    if (info(0, had)) for (int i = n - 1; i >= 0 && !go_on; i--) go_on = same(t.at(i), had.last);
    // The temp copy is there beside the old files until they give way.
    const uint32_t need = HEADER + (uint32_t)n * sizeof(TrailPoint) + 4 * ds->blockSize(f);
    if (ds->bulkRoom(f) < need && !go_on && f->exists(OLD)) {   // the one to go anyway, when its place is enough
      File o = DataStore::openRead(f, OLD);
      const uint32_t frees = o ? storage::fileBytes(o.size(), ds->blockSize(f)) : 0;
      if (o) o.close();
      if (ds->bulkRoom(f) + frees < need) return NO_ROOM;
      ds->removeFile(f, OLD);
    }
    if (ds->bulkRoom(f) < need) return NO_ROOM;
    File out = DataStore::openWrite(f, TMP);
    if (!out) return FAILED;
    const bool ok = t.writeTo(out);
    const uint32_t want = (uint32_t)out.position();
    out.close();
    if (!ok || !whole(f, TMP, want)) { ds->removeFile(f, TMP); return FAILED; }
    if (!go_on) keepOld(ds, f);
    const bool done = safefile::replace(f, TMP, NEW);
    if (done && f != ds->getPrimaryFS()) ds->removeFile(NEW);   // an older firmware's, now replaced
    ds->bulkFreed(f);
    generation()++;
    return done ? OK : FAILED;
  }

  static bool remove(int slot) {
    DataStore* ds = the_mesh.getDataStore();
    FILESYSTEM* f = fs();
    if (!ds || !f) return false;
    uploading().abort();
    generation()++;
    if (slot != 0) return ds->removeFile(f, OLD);
    if (f->exists(TMP)) ds->removeFile(f, TMP);   // a save cut short mustn't come back in its place
    bool gone = f->exists(NEW) && ds->removeFile(f, NEW);
    if (f != ds->getPrimaryFS() && ds->removeFile(NEW)) gone = true;
    if (f->exists(OLD)) f->rename(OLD, NEW);
    return gone;
  }

  // A trail put back from a backup, in parts: begin() -> add() count times ->
  // finish(). Into an empty slot only (FULL): what the device saved stays.
  class Upload {
  public:
    bool     open() const    { return _file != nullptr; }
    uint32_t written() const { return _written; }
    int      slot() const    { return _slot; }
    Result begin(uint32_t count, uint32_t ms) {
      abort();
      DataStore* ds = the_mesh.getDataStore();
      FILESYSTEM* f = fs();
      if (!ds || !f) return NO_FS;
      if (!count || count > (uint32_t)TrailStore::CAPACITY) return FAILED;   // more than it could load
      _slot = !exists(0) ? 0 : !exists(1) ? 1 : -1;
      if (_slot < 0) return FULL;
      const uint32_t bytes = HEADER + count * sizeof(TrailPoint);
      if (ds->bulkRoom(f) < bytes + 4 * ds->blockSize(f)) return NO_ROOM;
      _file = new File(DataStore::openWrite(f, TMP));
      if (!*_file) { delete _file; _file = nullptr; return FAILED; }
      ds->bulkSpent(f, bytes + ds->blockSize(f));
      _count = count;
      _written = 0;
      if (persist::writeHeader(*_file, TrailStore::SAVE_MAGIC, TrailStore::SAVE_VERSION, (uint16_t)count)
          && _file->write((uint8_t*)&ms, sizeof(ms)) == sizeof(ms)) return OK;
      abort();
      return FAILED;
    }
    bool add(const TrailPoint& p) {
      if (!open() || _written >= _count) return false;
      if (p.lat_1e6 < -90000000 || p.lat_1e6 > 90000000 || p.lon_1e6 < -180000000 || p.lon_1e6 > 180000000) return false;
      if (_file->write((uint8_t*)&p, sizeof(p)) != sizeof(p)) return false;
      _written++;
      return true;
    }
    bool finish() {
      if (!open() || _written != _count) { abort(); return false; }
      const bool ok = DataStore::finishWrite(fs(), *_file, TMP, _slot ? OLD : NEW, true);
      delete _file;
      _file = nullptr;
      the_mesh.getDataStore()->bulkFreed(fs());
      generation()++;
      return ok;
    }
    void abort() {
      if (!open()) return;
      _file->close();
      delete _file;
      _file = nullptr;
      the_mesh.getDataStore()->removeFile(fs(), TMP);
    }
  private:
    File*    _file = nullptr;
    uint32_t _count = 0, _written = 0;
    int      _slot = -1;
  };
  static Upload& uploading() { static Upload u; return u; }   // one at a time

private:
  static constexpr const char* NEW = "/trail";
  static constexpr const char* OLD = "/trail.1";
  static constexpr const char* TMP = "/trail.tmp";

  static bool whole(FILESYSTEM* fs, const char* path, uint32_t want) {
    File r = DataStore::openRead(fs, path);
    if (!r) return false;
    const bool ok = (uint32_t)r.size() == want;
    r.close();
    return ok;
  }
  // /trail to /trail.1; an older firmware's, on the other filesystem, copied.
  static void keepOld(DataStore* ds, FILESYSTEM* f) {
    if (f->exists(NEW)) {
      if (f->exists(OLD)) f->remove(OLD);
      f->rename(NEW, OLD);
      return;
    }
    if (f == ds->getPrimaryFS()) return;
    File in = ds->openRead(NEW);
    if (!in) return;
    const uint32_t size = in.size();
    if (ds->bulkRoom(f) >= size + 4 * ds->blockSize(f)) {
      File out = DataStore::openWrite(f, OLD);
      uint8_t buf[64];
      int n;
      while (out && (n = in.read(buf, sizeof(buf))) > 0 && out.write(buf, n) == (size_t)n) { }
      if (out) out.close();
      if (!whole(f, OLD, size)) f->remove(OLD);
    }
    in.close();
  }
};
