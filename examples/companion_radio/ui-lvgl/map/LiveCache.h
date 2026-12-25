#pragma once
// Live map tiles (fetched while browsing online) live apart from downloaded
// maps, under LIVE_ROOT/{z}/{x}/{y}.png (another base layer: a folder of
// its own in it, MapLayers.h), and only up to a size limit
// (Settings > Storage): an index remembers the order they came in, and the
// oldest are deleted once the tiles add up to more than the limit. Maps
// downloaded on purpose (TileDownloader jobs, the PC tool) are never touched.
//
// Index: LIVE_ROOT/index.bin, a header and a ring of RING records. Eviction
// runs a few files per loop (service()), so lowering the limit or clearing
// thousands of tiles never blocks the UI.
// The index lost or damaged: the tiles it knew are set aside in LIVE_OLD and
// deleted, a few per loop too; nothing else would ever count or delete them.
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp only (after LvglPort.h).

#include "../SdRoot.h"
#include "../../TextFit.h"
#include <stdio.h>
#include <string.h>
#include <dirent.h>
#include <unistd.h>
#include <sys/stat.h>

namespace mapview {

static const char* const LIVE_ROOT = SD_ROOT "/maps-live";
static const char* const LIVE_OLD  = SD_ROOT "/maps-live.old";

// Settings > Storage > Live map tiles: "Keep up to".
static const uint32_t LIVE_CAP_MB[] = { 16, 64, 256, 1024 };
static const int LIVE_CAP_COUNT = sizeof(LIVE_CAP_MB) / sizeof(LIVE_CAP_MB[0]);
static const int LIVE_CAP_DEFAULT = 1;
static const char* const LIVE_CAP_OPTS = "16 MB\n64 MB\n256 MB\n1 GB";

class LiveCache {
public:
  static const uint32_t RING = 16384;   // tiles; ~400 MB of typical tiles, 256 KB of index

  void setLimit(uint64_t bytes) { _limit = bytes; }
  uint64_t limit() const { return _limit; }
  uint64_t bytes() { load(); return _h.bytes; }
  uint32_t count() { load(); return _h.count; }
  bool clearing() const { return _clearing; }

  // A tile was written to `layer`'s live folder: remember it (eviction follows in service()).
  void add(int z, int x, int y, uint32_t size, uint8_t layer) {
    if (!load()) return;
    if (_h.count >= RING) evictOne();   // the ring is full: make room right away
    Rec r = { (int32_t)z | (int32_t)layer << 8, x, y, size };   // (records from before layers: 0, Topo)
    uint32_t slot = (_h.head + _h.count) % RING;
    _h.count++;
    _h.bytes += size;
    writeRec(slot, r);
    writeHdr();
  }

  // Delete every live tile (a few per service() call).
  void clearAll() { if (load()) _clearing = true; }

  // Evicts while over the limit (or clearing), for up to `budget_ms`.
  void service(uint32_t budget_ms) {
    if (!_loaded) return;   // nothing written or asked for yet
    uint32_t t0 = millis();
    while (_purge && millis() - t0 < budget_ms) _purge = dropOneOld();
    bool changed = false;
    while (_h.count > 0 && (_clearing || _h.bytes > _limit) && millis() - t0 < budget_ms) {
      evictOne(false);
      changed = true;
    }
    if (changed) writeHdr();
    if (_h.count == 0 && (_clearing || _h.bytes)) { _clearing = false; _h.bytes = 0; writeHdr(); }
  }

  static void tilePath(char* out, size_t n, int z, int x, int y, uint8_t layer) {
    snprintf(out, n, "%s/%d/%d/%d.png", mapview::layer(layer).live, z, x, y);
  }

private:
  struct Hdr { uint32_t magic, ring, head, count; uint64_t bytes; };
  struct Rec { int32_t z, x, y; uint32_t size; };
  static const uint32_t MAGIC = 0x3143544C;   // "LTC1"

  Hdr  _h = { MAGIC, RING, 0, 0, 0 };
  bool _loaded = false, _clearing = false, _purge = false;
  uint64_t _limit = 64ULL << 20;

  static void indexPath(char* out, size_t n) { snprintf(out, n, "%s/index.bin", LIVE_ROOT); }

  bool load() {   // false: no card
    if (_loaded) return true;
    if (!lvport::mountStorage()) return false;
    _loaded = true;
    char p[128];
    indexPath(p, sizeof(p));
    FILE* f = fopen(p, "rb");
    Hdr h;
    if (f && fread(&h, sizeof(h), 1, f) == 1 && h.magic == MAGIC && h.ring == RING && h.count <= RING && h.head < RING) _h = h;
    else _h = { MAGIC, RING, 0, 0, 0 };
    if (f) fclose(f);
    struct stat st;
    if (_h.count == 0 && stat(LIVE_ROOT, &st) == 0) {   // no index, or an empty one: whatever is there goes
      if (rename(LIVE_ROOT, LIVE_OLD) != 0) {           // some of an earlier one still there: into it
        char in[64];
        for (int i = 0; i < 100; i++) {
          snprintf(in, sizeof(in), "%s/%d-old", LIVE_OLD, i);
          if (stat(in, &st) != 0) { rename(LIVE_ROOT, in); break; }
        }
      }
    }
    _purge = stat(LIVE_OLD, &st) == 0;
    return true;
  }

  // One file or empty folder of LIVE_OLD, whichever a walk down it meets
  // first, deleted; false when nothing of it is left (or it can't be deleted).
  static bool dropOneOld() {
    char p[128];
    snprintf(p, sizeof(p), "%s", LIVE_OLD);
    for (;;) {
      DIR* d = opendir(p);
      if (!d) return remove(p) == 0;   // a file
      char name[40] = "";
      while (struct dirent* e = readdir(d)) {
        if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) { textfit::copy(name, sizeof(name), e->d_name); break; }
      }
      closedir(d);
      if (!name[0]) return rmdir(p) == 0 && strcmp(p, LIVE_OLD) != 0;
      const size_t l = strlen(p);
      snprintf(p + l, sizeof(p) - l, "/%s", name);
    }
  }

  FILE* openIndex() {
    char p[128];
    indexPath(p, sizeof(p));
    FILE* f = fopen(p, "r+b");
    if (!f) {
      mkdir(LIVE_ROOT, 0777);
      f = fopen(p, "w+b");
    }
    return f;
  }
  void writeHdr() {
    if (FILE* f = openIndex()) { fwrite(&_h, sizeof(_h), 1, f); fclose(f); }
  }
  void writeRec(uint32_t slot, const Rec& r) {
    if (FILE* f = openIndex()) {
      if (fseek(f, (long)(sizeof(Hdr) + slot * sizeof(Rec)), SEEK_SET) == 0) fwrite(&r, sizeof(r), 1, f);
      fclose(f);
    }
  }
  bool readRec(uint32_t slot, Rec& r) {
    char p[128];
    indexPath(p, sizeof(p));
    FILE* f = fopen(p, "rb");
    if (!f) return false;
    bool ok = fseek(f, (long)(sizeof(Hdr) + slot * sizeof(Rec)), SEEK_SET) == 0 && fread(&r, sizeof(r), 1, f) == 1;
    fclose(f);
    return ok;
  }

  void evictOne(bool save = true) {
    if (_h.count == 0) return;
    Rec r;
    if (readRec(_h.head, r)) {
      char path[128];
      tilePath(path, sizeof(path), r.z & 0xFF, r.x, r.y, (uint8_t)(r.z >> 8));
      remove(path);
    } else {
      r.size = (uint32_t)(_h.bytes / _h.count);   // can't be read: an average tile's
    }
    _h.bytes = _h.bytes > r.size ? _h.bytes - r.size : 0;
    _h.head = (_h.head + 1) % RING;
    _h.count--;
    if (save) writeHdr();
  }
};

static LiveCache s_live_cache;

}  // namespace mapview
