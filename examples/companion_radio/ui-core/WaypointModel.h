#pragma once
// Saved waypoints: the ../Waypoint.h table plus its persistence (/waypoints on
// the node's DataStore, loaded at boot, rewritten on every change) and the one
// rule that ties it to the Locator: deleting the waypoint that is the active
// target clears the target.

#include "../TextFit.h"
#include "../Waypoint.h"
#include "LocatorEngine.h"

class WaypointModel {
public:
  void begin(LocatorEngine* locator) {
    _locator = locator;
    DataStore* ds = the_mesh.getDataStore();
    if (!ds) return;
    File f = DataStore::openSaved(ds->getPrimaryFS(), "/waypoints", "/waypoints.tmp");
    if (f) { _store.readFrom(f); f.close(); }
  }

  WaypointStore&       store()       { return _store; }
  const WaypointStore& store() const { return _store; }
  int  count() const { return _store.count(); }
  bool full() const  { return _store.full(); }
  const Waypoint& at(int i) const { return _store.at(i); }
  int  find(const Waypoint& w) const { return _store.find(w); }

  void save() {
    DataStore* ds = the_mesh.getDataStore();
    if (!ds) return;
    File f = DataStore::openWrite(ds->getPrimaryFS(), "/waypoints.tmp");
    bool ok = f && _store.writeTo(f);
    if (f) ok = DataStore::finishWrite(ds->getPrimaryFS(), f, "/waypoints.tmp", "/waypoints", ok);
    if (!ok) the_mesh.noteSaveFailed();
  }

  // Add and persist. An empty label becomes "WP<n>". False when the table is full.
  bool add(int32_t lat, int32_t lon, uint32_t ts, const char* label) {
    char lbl[WAYPOINT_LABEL_LEN];
    textfit::copy(lbl, sizeof(lbl), label);   // cut on a whole letter
    if (!lbl[0]) snprintf(lbl, sizeof(lbl), "WP%d", _store.count() + 1);
    if (!_store.add(lat, lon, ts, lbl)) return false;
    save();
    return true;
  }

  void rename(int i, const char* label) {
    if (i < 0 || i >= _store.count()) return;
    char lbl[WAYPOINT_LABEL_LEN];
    textfit::copy(lbl, sizeof(lbl), label);
    _store.rename(i, lbl);
    save();
  }

  // Moved and renamed in place (the configurator). A target on it follows;
  // one written back unchanged (a backup restored) leaves it as it was.
  void replace(int i, int32_t lat, int32_t lon, const char* label) {
    if (i < 0 || i >= _store.count()) return;
    const Waypoint& w = _store.at(i);
    const bool target = _locator && _locator->targetsWaypoint(w.lat_1e6, w.lon_1e6);
    char lbl[WAYPOINT_LABEL_LEN];
    textfit::copy(lbl, sizeof(lbl), label);
    if (!lbl[0]) snprintf(lbl, sizeof(lbl), "WP%d", i + 1);
    const bool changed = w.lat_1e6 != lat || w.lon_1e6 != lon || strcmp(w.label, lbl) != 0;
    _store.move(i, lat, lon);
    _store.rename(i, lbl);
    save();
    if (target && changed) {
      _locator->setTarget(0, nullptr, lat, lon, lbl);
      the_mesh.savePrefs();
    }
  }

  void remove(int i) {
    if (i < 0 || i >= _store.count()) return;
    const Waypoint& w = _store.at(i);
    if (_locator) _locator->clearTargetIfWaypoint(w.lat_1e6, w.lon_1e6);
    _store.remove(i);
    save();
  }

  // "MECP/3/C08 lat,lon label" -- the message form other nodes turn back into a
  // waypoint (geo::fmtWaypointShare).
  void shareText(int i, char* out, size_t n) const {
    if (i < 0 || i >= _store.count()) { out[0] = '\0'; return; }
    const Waypoint& w = _store.at(i);
    geo::fmtWaypointShare(out, (int)n, w.lat_1e6, w.lon_1e6, w.label);
  }

private:
  WaypointStore  _store;
  LocatorEngine* _locator = nullptr;
};
