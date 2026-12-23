#pragma once
// A small file replaced whole or not at all: written beside the old one
// (openWrite() of a temp file), then put in its place (finish()).
//
// finish() looks at what is on the flash, not at what write() answered: a
// flash with no free block takes the last bytes into littlefs's cache and
// loses them at close(), which returns nothing to tell. A temp file that came
// out short never replaces the good one.
//
// littlefs renames over a file in one step. SPIFFS doesn't, so there the old
// file goes first, and a restart in between leaves the temp file alone, whole:
// whoever reads the file calls recover() before.
#include "IdentityStore.h"   // FILESYSTEM, File

namespace safefile {

inline File openRead(FILESYSTEM* fs, const char* path) {
#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
  return fs->open(path, FILE_O_READ);
#elif defined(RP2040_PLATFORM)
  return fs->open(path, "r");
#else
  return fs->open(path, "r", false);
#endif
}

inline File openWrite(FILESYSTEM* fs, const char* path) {
#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
  fs->remove(path);
  return fs->open(path, FILE_O_WRITE);
#elif defined(RP2040_PLATFORM)
  return fs->open(path, "w");
#else
  return fs->open(path, "w", true);
#endif
}

// tmp in path's place. False: the old file is still there.
inline bool replace(FILESYSTEM* fs, const char* tmp, const char* path) {
#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
  return fs->rename(tmp, path);
#else
  if (fs->rename(tmp, path)) return true;   // littlefs
  fs->remove(path);
  return fs->rename(tmp, path);
#endif
}

// f, the temp file just written from its start, closed and put in path's
// place. False when ok was (a write failed) or not all of it is on the flash:
// the temp file is removed, the old file stays.
inline bool finish(FILESYSTEM* fs, File& f, const char* tmp, const char* path, bool ok) {
  const uint32_t want = (uint32_t)f.position();
  f.close();
  if (ok) {
    File r = openRead(fs, tmp);
    ok = r && (uint32_t)r.size() == want;
    if (r) r.close();
  }
  if (ok && replace(fs, tmp, path)) return true;
  if (fs->exists(tmp) && (!ok || fs->exists(path))) fs->remove(tmp);
  return false;
}

// Before path is read. (Only a file's very first save, cut short, leaves a
// temp file alone that isn't whole: the readers stop at a short record.)
inline void recover(FILESYSTEM* fs, const char* tmp, const char* path) {
  if (!fs->exists(path) && fs->exists(tmp)) fs->rename(tmp, path);
}

}  // namespace safefile
