#include "RecordFiles.h"
#include "LongTask.h"
#include <helpers/Watchdog.h>
#include <helpers/SafeFile.h>

static const int MAX_REC = 192;   // the largest record a RecordFiles takes

// The record buffers, off the stack: a save runs deep in the loop's 4 KB on
// the nRF52 (littlefs's commit under it), and two of these in saveFile() and
// one more in patchFile() under it overran it from the CLI (contactsbench:
// its high-water mark at 0, the chip faulted). RecordFiles runs on the loop
// alone, and no two of its calls that use one are under each other while it
// is in use: saveFile() is done with both before patchFile() takes rec_a.
static uint8_t rec_a[MAX_REC], rec_b[MAX_REC];

void RecordFiles::path(char* buf, int k, bool tmp) const {
  snprintf(buf, PATH_LEN, tmp ? "%s_%d.tmp" : "%s_%d", _base, k);
}

// Only what's there removed or opened: an ESP32 logs an error for a missing
// file, and the marker, a temp file or the file past the last often isn't.
static void removeIf(FILESYSTEM* fs, const char* p) {
  if (fs->exists(p)) fs->remove(p);
}
static File openIf(FILESYSTEM* fs, const char* p) {
#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
  if (!fs->exists(p)) return File(*fs);
#else
  if (!fs->exists(p)) return File();
#endif
  return DataStore::openRead(fs, p);
}

using safefile::recover;

uint32_t RecordFiles::recordsIn(const char* p) {
  File f = openIf(_fs, p);
  if (!f) return 0;
  const uint32_t n = f.size() / _rec;
  f.close();
  return n;
}

uint32_t RecordFiles::count() {
  char p[PATH_LEN], t[PATH_LEN];
  uint32_t n = 0;
  for (int k = 0; ; k++) {
    path(p, k, false);
    path(t, k, true);
    recover(_fs, t, p);
    if (!_fs->exists(p)) break;
    n += recordsIn(p);
  }
  return n;
}

// Records [k*per, (k+1)*per) of the legacy file into file k.
bool RecordFiles::copyLegacyFile(int k, uint32_t legacy_records) {
  watchdog::feed();
  char p[PATH_LEN], t[PATH_LEN];
  path(p, k, false);
  path(t, k, true);
  File in = DataStore::openRead(_fs, _legacy);
  if (!in) return false;
  File out = DataStore::openWrite(_fs, t);
  if (!out) { in.close(); return false; }
  uint8_t* const r = rec_a;
  const uint32_t first = (uint32_t)k * _per;
  bool ok = in.seek(first * _rec);
  for (uint32_t i = first; ok && i < legacy_records && i < first + _per; i++)
    ok = in.read(r, _rec) == _rec && out.write(r, _rec) == _rec;
  in.close();
  return safefile::finish(_fs, out, t, p, ok);
}

// The move's marker: there while a move is under way. Without it, files beside
// the legacy one are left from before an older firmware took over again (a
// downgrade, then this one again): the legacy file is the list, they go.
bool RecordFiles::migrateLegacy() {
  if (!_legacy) return true;
  char lt[PATH_LEN], mark[PATH_LEN];
  snprintf(lt, sizeof(lt), "%s.tmp", _legacy);
  snprintf(mark, sizeof(mark), "%s.mv", _base);
  recover(_fs, lt, _legacy);
  if (!_fs->exists(_legacy)) { removeIf(_fs, mark); return true; }
  if (!_fs->exists(mark)) {
    removeFrom(0);
    File m = DataStore::openWrite(_fs, mark);
    if (!m) return false;
    m.close();
  }
  uint32_t total = recordsIn(_legacy);
  const int files = (int)((total + _per - 1) / _per);
  longtask::Job job(files);   // tens of seconds on a full list (an ExtraFS board)
#if defined(NRF52_PLATFORM)
  for (int k = files - 1; k >= 0; k--) {
    if (!copyLegacyFile(k, total)) return false;   // the legacy file still has the rest
    File legacy = _fs->open(_legacy, FILE_O_WRITE);
    if (!legacy) return false;
    const uint32_t keep = (uint32_t)k * _per * _rec;
    const bool cut = legacy.size() <= keep || legacy.truncate(keep);
    legacy.close();
    if (!cut) return false;
    total = (uint32_t)k * _per;
    longtask::progress(files - k, files);
  }
#else
  for (int k = 0; k < files; k++) {
    if (!copyLegacyFile(k, total)) return false;   // the legacy file still whole
    longtask::progress(k + 1, files);
  }
#endif
  removeIf(_fs, _legacy);
  removeIf(_fs, lt);
  removeIf(_fs, mark);
  return true;
}

// A legacy file still there (its move failed: the flash full): its records
// first, then the files from the one where it ends -- the move writes the last
// file first, so a file it overlaps holds records met again (the sink keeps the
// first, or the newer: DataStore's).
void RecordFiles::load(Sink& sink) {
  uint8_t* const r = rec_a;
  uint32_t i = 0;
  int k0 = 0;
  if (_legacy && _fs->exists(_legacy)) {
    const uint32_t n = recordsIn(_legacy);
    File f = DataStore::openRead(_fs, _legacy);
    for (uint32_t j = 0; f && j < n; j++) {
      if (f.read(r, _rec) != _rec) break;
      if (!sink.take(i++, r)) { f.close(); return; }
    }
    if (f) f.close();
    k0 = (int)(n / _per);
  }
  char p[PATH_LEN], t[PATH_LEN];
  for (int k = k0; ; k++) {
    path(p, k, false);
    path(t, k, true);
    recover(_fs, t, p);
    File f = openIf(_fs, p);   // past the last: none
    if (!f) break;
    for (int j = 0; j < _per && f.read(r, _rec) == _rec; j++)
      if (!sink.take(i++, r)) { f.close(); return; }
    f.close();
  }
}

// File k's records: the next per the source keeps, from *idx. Written only
// if they differ from what the file holds; *idx moves past them, *n is how
// many there were.
bool RecordFiles::saveFile(int k, Source& src, uint32_t* idx, int* n) {
  watchdog::feed();
  char p[PATH_LEN], t[PATH_LEN];
  path(p, k, false);
  path(t, k, true);
  uint8_t* const r = rec_a;
  uint8_t* const old = rec_b;
  File f = openIf(_fs, p);   // a new last file: none yet
  const bool there = (bool)f;
  int differ = there ? -1 : 0;   // the first record the file doesn't hold as it is
  uint32_t i = *idx, size = 0;
  int kept = 0;
  for (int got; kept < _per && (got = src.get(i, r)) >= 0; i++) {
    if (got == 0) continue;
    if (differ < 0 && !(f.read(old, _rec) == _rec && memcmp(old, r, _rec) == 0)) differ = kept;
    kept++;
  }
  if (f) {
    size = (uint32_t)f.size();
    f.close();
  }
  if (differ < 0 && size != (uint32_t)kept * _rec) differ = kept;   // only shorter
  const uint32_t first = *idx;
  *idx = i;
  *n = kept;
  if (differ < 0 || kept == 0) return true;
#if defined(NRF52_PLATFORM) || defined(SIM_PLATFORM)
  if (there) {
    removeIf(_fs, t);   // a save's cut short: the file is the one kept
    return patchFile(p, src, first, i, differ, kept);
  }
#endif

  File out = DataStore::openWrite(_fs, t);
  if (!out) return false;
  bool ok = true;
  for (uint32_t j = first; j < i && ok; j++) {
    const int got = src.get(j, r);
    if (got < 0) break;
    if (got == 0) continue;
    ok = out.write(r, _rec) == _rec;   // short once the flash is full
  }
  return safefile::finish(_fs, out, t, p, ok);   // else the file's previous contents stay
}

#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM) || defined(SIM_PLATFORM)
// Whether p holds r as its record at, and is records long (0: as long as it
// is). littlefs puts a file's changes in it at close, all of them or, with no
// block free, none -- and close() doesn't say which.
static bool holds(FILESYSTEM* fs, const char* p, uint32_t at, uint16_t rec, const uint8_t* r, uint32_t records) {
  File f = openIf(fs, p);
  if (!f) return false;
  bool ok = (!records || f.size() == records * rec) && f.seek(at * rec);
  uint8_t b[32];
  for (uint16_t i = 0; ok && i < rec; i += sizeof(b)) {
    const uint16_t n = rec - i < (int)sizeof(b) ? rec - i : sizeof(b);
    ok = f.read(b, n) == n && memcmp(b, r + i, n) == 0;
  }
  f.close();
  return ok;
}
#endif

#if defined(NRF52_PLATFORM) || defined(SIM_PLATFORM)
// File p's records from the source, [first, end), into the file as it is:
// the ones from the first that differs on written, the file cut back to
// them. littlefs makes it all the file's at close, whole or not at all (a
// write that fails leaves the file as it was), as write() does: only the
// blocks from that record to the end written, and one commit, where a copy
// through the temp file wrote the whole file and committed three times.
bool RecordFiles::patchFile(const char* p, Source& src, uint32_t first, uint32_t end, int differ, int kept) {
#if defined(SIM_PLATFORM)
  File f = _fs->open(p, "r+");
#else
  File f = _fs->open(p, FILE_O_WRITE);
#endif
  if (!f) return false;
  uint8_t* const r = rec_a;
  bool ok = f.seek((uint32_t)differ * _rec);
  int at = 0;
  uint32_t src_at = end;   // the source's index of the first record written
  for (uint32_t j = first; j < end && ok; j++) {
    const int got = src.get(j, r);
    if (got < 0) break;
    if (got == 0) continue;
    if (at == differ) src_at = j;
    if (at++ >= differ) ok = f.write(r, _rec) == _rec;   // short once the flash is full
  }
  if (ok && f.size() > (uint32_t)kept * _rec) ok = f.truncate((uint32_t)kept * _rec);
  f.close();
  if (!ok) return false;
  if (src_at == end) {   // only cut shorter
    f = openIf(_fs, p);
    ok = f && f.size() == (uint32_t)kept * _rec;
    if (f) f.close();
    return ok;
  }
  return src.get(src_at, r) > 0 && holds(_fs, p, (uint32_t)differ, _rec, r, (uint32_t)kept);
}
#endif

void RecordFiles::removeFrom(int k) {
  char p[PATH_LEN];
  for (;; k++) {
    path(p, k, true);
    removeIf(_fs, p);
    path(p, k, false);
    if (!_fs->exists(p)) break;
    removeIf(_fs, p);
  }
}

// In order, the first file first: a record that moved (the contacts: the last
// one into a removed one's place, BaseChatMesh::removeContact()) is written
// into its earlier file before it leaves its later one; cut off in between, a
// restart finds it twice, never not at all.
bool RecordFiles::save(Source& src) {
  if (!migrateLegacy()) return false;
  uint8_t* const r = rec_a;
  uint32_t all = 0;   // for the bar: a file each _per of them (fewer once filtered)
  while (src.get(all, r) >= 0) all++;
  const uint32_t files = (all + _per - 1) / _per;
  longtask::Job job(files);   // most of them after a prune: seconds on an ExtraFS
  uint32_t idx = 0;
  int n = 0, k = 0;
  for (;; k++) {
    longtask::progress((uint32_t)k, files);
    if (!saveFile(k, src, &idx, &n)) return false;   // the rest as it was
    if (n < _per) break;
  }
  longtask::progress(files, files);
  removeFrom(n ? k + 1 : k);   // the list got shorter
  return true;
}

bool RecordFiles::read(uint32_t i, uint8_t* r) {
  char p[PATH_LEN];
  path(p, (int)(i / _per), false);
  File f = openIf(_fs, p);
  if (!f) return false;
  const bool ok = f.seek((i % _per) * _rec) && f.read(r, _rec) == _rec;
  f.close();
  return ok;
}

#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM) || defined(SIM_PLATFORM)
// One record written into its file as the file is (padded with zeroes up to
// it), on littlefs: the change goes to new blocks and becomes the file's at
// close, whole or not at all (a write that fails leaves the file as it was),
// so no temp file. Only the blocks from the record to the file's end are
// written, and one commit: on the 128-byte ExtraFS (hwtest contacts-bench) an
// advert blob took at most 4 page rewrites, 0.9 s, where the copy through the
// temp file and its rename took 9, 2 s.
static bool patchRecord(FILESYSTEM* fs, const char* p, uint32_t at, uint16_t rec, const uint8_t* r) {
#if defined(SIM_PLATFORM)
  File f = fs->open(p, "r+");
#else
  File f = fs->open(p, FILE_O_WRITE);
#endif
  if (!f) return false;
  const uint32_t had = (uint32_t)(f.size() / rec);
  bool ok = f.seek((had < at ? had : at) * rec);
  static const uint8_t zero[MAX_REC] = { 0 };
  for (uint32_t j = had; ok && j < at; j++) ok = f.write(zero, rec) == rec;
  ok = ok && f.write(r, rec) == rec;
  f.close();
  return ok && holds(fs, p, at, rec, r, 0);
}
#endif

bool RecordFiles::write(uint32_t i, const uint8_t* r) {
  watchdog::feed();
  const int k = (int)(i / _per), at = (int)(i % _per);
  char p[PATH_LEN], t[PATH_LEN];
  path(p, k, false);
  path(t, k, true);
  recover(_fs, t, p);
#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM) || defined(SIM_PLATFORM)
  if (_fs->exists(p)) {
    removeIf(_fs, t);   // a save's cut short: the file is the one kept
    return patchRecord(_fs, p, (uint32_t)at, _rec, r);
  }
#endif
  File in = openIf(_fs, p);
  const int had = in ? (int)(in.size() / _rec) : 0;
  File out = DataStore::openWrite(_fs, t);
  if (!out) { if (in) in.close(); return false; }
  uint8_t* const b = rec_a;
  bool ok = true;
  const int n = had > at + 1 ? had : at + 1;
  for (int j = 0; j < n && ok; j++) {
    bool got = j < had && in.read(b, _rec) == _rec;
    if (j < had && !got) ok = false;
    if (j == at) ok = ok && out.write(r, _rec) == _rec;
    else {
      if (!got) memset(b, 0, _rec);
      ok = ok && out.write(b, _rec) == _rec;
    }
  }
  if (in) in.close();
  return safefile::finish(_fs, out, t, p, ok);
}
