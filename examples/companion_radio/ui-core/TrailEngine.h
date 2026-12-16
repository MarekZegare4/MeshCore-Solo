#pragma once
// GPS trail: the RAM TrailStore plus its background sampling (runs while the
// trail is active, independent of which screen is shown), auto-pause, the
// pre-shutdown auto-save, and the recording actions both frontends use
// (start/stop, reset, save/load of the one saved trail in /trail).

#include "../Trail.h"
#include "../GeoUtils.h"
#include "CourseEngine.h"

class TrailEngine {
public:
  void begin(NodePrefs* prefs, const CourseEngine* course) { _prefs = prefs; _course = course; }

  // Skips silently if no GPS fix; the min-delta gate inside addPoint() avoids
  // near-stationary spam.
  void loop() {
    if (!_trail.isActive()) _pause_has_ref = false;   // fresh ref on next start
    if (!_trail.isActive() || _prefs == NULL
        || (int32_t)(millis() - _next_sample_ms) < 0) return;
    _next_sample_ms = millis() + (uint32_t)TrailStore::SAMPLING_SECS * 1000UL;
    int32_t la, lo;
    if (!_course->currentLocation(la, lo)) return;
#ifdef TRAIL_FIXED_MIN_DELTA_M   // no point spacing setting: a fixed GPS-jitter gate (the L2)
    uint16_t md = TRAIL_FIXED_MIN_DELTA_M;
#else
    uint16_t md = TrailStore::minDeltaMeters(_prefs->trail_min_delta_idx, _prefs->units_imperial);
#endif
    // Auto-pause: freeze the trail once the device has stayed within
    // TRAIL_AUTOPAUSE_MOVE_M of one spot for the configured delay; resume on
    // the next real move. Its own coarse gate (not the trail min-delta) so
    // GPS jitter while parked doesn't keep the idle timer alive.
    uint16_t ap = NodePrefs::trailAutoPauseSecs(_prefs->trail_autopause_idx);
    if (ap > 0) {
      uint32_t now = millis();
      float moved = _pause_has_ref
          ? geo::haversineKm(_pause_ref_lat, _pause_ref_lon, la, lo) * 1000.0f
          : 1e9f;
      if (!_pause_has_ref || moved >= (float)NodePrefs::TRAIL_AUTOPAUSE_MOVE_M) {
        _pause_ref_lat = la; _pause_ref_lon = lo;
        _pause_has_ref = true;
        _last_move_ms  = now;
        if (_trail.isPaused()) _trail.setPaused(false);
      } else if (!_trail.isPaused() && (now - _last_move_ms) >= (uint32_t)ap * 1000UL) {
        _trail.setPaused(true);
      }
    } else if (_trail.isPaused()) {
      _trail.setPaused(false);   // feature turned off → resume
    }
    int16_t alt = TRAIL_ALT_NONE;
    _course->currentAltitude(alt);
    if (!_trail.isPaused())
      _trail.addPoint(la, lo, (uint32_t)rtc_clock.getCurrentTime(), md, alt);
  }

  // True while a trail is recording and not auto-paused (needs live GPS).
  bool isRecording() const { return _trail.isActive() && !_trail.isPaused(); }

  // Auto-save the live trail before power-off when the user enabled it
  // (Tools › Trail › Settings › Auto-save). This covers the low-battery
  // auto-shutdown, which otherwise loses the whole route. Overwrites /trail
  // (same file as the manual Trail › Save); guarded on count()>0 so an empty
  // trail can't wipe a previously saved one.
  void onShutdown() {
    if (!_prefs || !_prefs->trail_autosave_lowbatt || _trail.count() == 0) return;
    save();
  }

  TrailStore& store() { return _trail; }

  // ── Actions ────────────────────────────────────────────────────────────────
  enum FileResult : uint8_t { FILE_OK, FILE_NO_FS, FILE_MISSING, FILE_FAILED, FILE_NO_ROOM };
  static constexpr const char* TRAIL_FILE = "/trail";
  static constexpr const char* TRAIL_TMP  = "/trail.tmp";

  bool isActive() const { return _trail.isActive(); }
  void setActive(bool on) { _trail.setActive(on); }
  void reset() { _trail.setActive(false); _trail.clear(); }

  // The saved trail is a bulk file (StorageMap.h): on DataStore::getBulkFS(),
  // where the routes and the kept messages are, and only when there's room
  // beside what's held for the contacts and settings. Until 2.5.1 it was on
  // the primary filesystem, the ExtraFS boards' 28 KB, where a full one, its
  // temp copy and the settings at their largest didn't fit: one found there is
  // read from there, and moved by the next save.
  static FILESYSTEM* fs() {
    DataStore* ds = the_mesh.getDataStore();
    return ds ? ds->getBulkFS() : nullptr;
  }
  // The saved trail to read, wherever it is; closed by the caller. Only with
  // the DataStore there (callers check it: a File can't be made without one).
  static File openSaved() {
    DataStore* ds = the_mesh.getDataStore();
    File f = DataStore::openRead(fs(), TRAIL_FILE);
    if (!f && fs() != ds->getPrimaryFS()) f = ds->openRead(TRAIL_FILE);
    return f;
  }

  FileResult save() {
    DataStore* ds = the_mesh.getDataStore();
    FILESYSTEM* f = fs();
    if (!ds || !f) return FILE_NO_FS;
    // Its temp copy and the old file are there together until the rename.
    const uint32_t bytes = 12 + (uint32_t)_trail.count() * sizeof(TrailPoint);
    if (ds->bulkRoom(f) < bytes + 4 * ds->blockSize(f)) return FILE_NO_ROOM;
    // Through a temp file: a write cut short (flash full, power lost mid-save)
    // keeps the previous saved trail instead of leaving a torn /trail.
    File out = DataStore::openWrite(f, TRAIL_TMP);
    if (!out) return FILE_FAILED;
    bool ok = _trail.writeTo(out);
    out.close();
    if (ok) ok = DataStore::commitFile(f, TRAIL_TMP, TRAIL_FILE);
    else f->remove(TRAIL_TMP);
    if (ok && f != ds->getPrimaryFS()) ds->removeFile(TRAIL_FILE);   // an older firmware's, now replaced
    ds->bulkFreed(f);   // the old one replaced: counted again when next asked
    return ok ? FILE_OK : FILE_FAILED;
  }
  FileResult load() {
    if (!the_mesh.getDataStore()) return FILE_NO_FS;
    File f = openSaved();
    if (!f) return FILE_MISSING;
    bool ok = _trail.readFrom(f);
    f.close();
    return ok ? FILE_OK : FILE_FAILED;
  }
  // The saved trail deleted, wherever it is.
  static bool removeSaved() {
    DataStore* ds = the_mesh.getDataStore();
    if (!ds) return false;
    bool gone = ds->removeFile(fs(), TRAIL_FILE);
    if (fs() != ds->getPrimaryFS() && ds->removeFile(TRAIL_FILE)) gone = true;
    return gone;
  }
  static bool savedExists() {
    if (!the_mesh.getDataStore()) return false;
    File f = openSaved();
    bool ok = (bool)f;
    if (f) f.close();
    return ok;
  }

private:
  NodePrefs*          _prefs  = nullptr;
  const CourseEngine* _course = nullptr;
  TrailStore _trail;
  uint32_t _next_sample_ms = 0;
  // Auto-pause: _pause_ref is the last position the device was considered
  // "at"; if it doesn't move beyond TRAIL_AUTOPAUSE_MOVE_M for the configured
  // delay, the trail is auto-paused.
  int32_t  _pause_ref_lat = 0, _pause_ref_lon = 0;
  bool     _pause_has_ref = false;
  uint32_t _last_move_ms = 0;
};
