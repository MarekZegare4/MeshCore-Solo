#pragma once
// A list of fixed-size records kept a few to a file: <base>_0, <base>_1, ...
// (DataStore: the contacts, 25 of 152 bytes; the advert blobs, 10 a file).
//
// Why not one file: littlefs keeps a file's old blocks until it is closed, so
// any change to a file -- rewritten through a temp file, or in place -- needs
// room for a second copy of it. One file of all the contacts needed a second
// copy of them all, which the 100 KB ExtraFS of the nRF52 boards without QSPI
// flash didn't have past ~240 (upstream keeps 350). Here a change costs one
// file's room, and only the files whose records changed are written.
//
// A save writes a file through <base>_<k>.tmp, renamed over the file once
// whole (DataStore's commit); a restart in between finds the old file or the
// new one, and load() takes a temp file left alone for the file it was to
// replace. One record written (write()) on littlefs goes into its file as it
// is: littlefs makes the change the file's at close, whole or not at all.
//
// An older firmware's one file (`legacy`, usually <base> itself, the same
// records one after another) is moved into the files by migrateLegacy(): on
// the nRF52 the last file first, the old file cut back after each, so the move
// needs one file's room too; elsewhere (no truncate) all of them, then the old
// file removed. A restart mid-move finds the records in one or the other and
// the move picks up again.
//
// A file is a bounded step (~2 s on the 128-byte ExtraFS at worst): the
// watchdog is fed before each (helpers/Watchdog.h).

#include <Arduino.h>
#include "DataStore.h"

class RecordFiles {
public:
  // What a save takes its records from: record i into r, 1; i not to be saved
  // (filtered out), 0; past the last, -1.
  struct Source { virtual int get(uint32_t i, uint8_t* r) = 0; };
  // What a load gives its records to, in order: false to stop.
  struct Sink { virtual bool take(uint32_t i, const uint8_t* r) = 0; };

  RecordFiles(FILESYSTEM* fs, const char* base, uint16_t rec, uint16_t per_file, const char* legacy = nullptr)
      : _fs(fs), _base(base), _legacy(legacy), _rec(rec), _per(per_file) { }

  // The older firmware's file moved over, if there is one: true once it's gone.
  bool migrateLegacy();
  // Every record, in order (a temp file left alone taken first).
  void load(Sink& sink);
  // The whole list, from source: the files whose records differ written, the
  // files past its end removed. False when a file couldn't be written; the
  // files from there on are as they were.
  bool save(Source& src);
  // One record: false past the end.
  bool read(uint32_t i, uint8_t* r);
  // One record written: in its file on littlefs, elsewhere the file rewritten.
  // Past the end, the file is padded with zeroes up to it (a file is never left
  // with a gap of missing records).
  bool write(uint32_t i, const uint8_t* r);
  // Records in the files.
  uint32_t count();

  static const int PATH_LEN = 32;
  void path(char* buf, int k, bool tmp) const;

private:
  FILESYSTEM* _fs;
  const char* _base;
  const char* _legacy;
  uint16_t _rec, _per;

  uint32_t recordsIn(const char* p);
  bool saveFile(int k, Source& src, uint32_t* idx, int* n);
  bool writeFile(int k, const uint8_t* recs, int n);
  bool patchFile(const char* p, Source& src, uint32_t first, uint32_t end, int differ, int kept);
  bool copyLegacyFile(int k, uint32_t legacy_records);
  void removeFrom(int k);
};
