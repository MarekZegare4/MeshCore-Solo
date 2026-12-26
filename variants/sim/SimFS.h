#pragma once

// Native-disk-backed FILESYSTEM/File shim for the sim build's DataStore
// persistence (examples/companion_radio/DataStore.cpp / .h,
// src/helpers/IdentityStore.h/.cpp). Modelled on the ESP32 fs::FS/fs::File
// shape (DataStore.cpp's own "#else" fallback branch already calls
// fs->open(path, "r"/"w", create_bool) -- matching that signature here
// means SIM_PLATFORM falls straight into those existing branches with no
// DataStore.cpp/IdentityStore.cpp edits needed beyond the FILESYSTEM/File
// typedefs in IdentityStore.h), but backed by plain fopen/fread/fwrite
// under a local directory (./sim_data/ by default) so NodePrefs/contacts/
// identity genuinely round-trip across process restarts.

#include <Stream.h>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <string>
#include <sys/stat.h>
#include <sys/types.h>
#include <dirent.h>
#include <unistd.h>

// Adafruit's littlefs names (ui-core/HistoryLog.h): to write is at the end of
// the file as it is.
#define FILE_O_READ  "r"
#define FILE_O_WRITE "a"

// What a test makes the flash do (each as before once reset()).
struct SimFault {
  // No free block, as littlefs shows it: what still fits the file's cache
  // (FULL_CACHE bytes) is taken by write() and only lost at close(), which
  // tells nobody -- a new file is left empty, an updated one as it was.
  // Past that write() returns 0.
  static bool& full() { static bool on = false; return on; }
  static const size_t FULL_CACHE = 256;
  // Room for this many more bytes: they stay, a write past them returns 0
  // (blocks written before the flash filled). -1: no limit.
  static int& room() { static int n = -1; return n; }
  // The power gone after this many more changes to the disk (an open to
  // write, a write, a remove, a rename): later ones do nothing. -1: on.
  static int& powerFor() { static int n = -1; return n; }
  static bool change() {
    int& n = powerFor();
    if (n < 0) return true;
    if (n == 0) return false;
    n--;
    return true;
  }
  static void reset() { full() = false; room() = -1; powerFor() = -1; }
};

class SimFS;
class SimFile : public Stream {
  friend class SimFS;
  FILE* _fp = nullptr;
  DIR* _dir = nullptr;
  bool _is_dir = false;
  bool _phantom = false;  // SPIFFS's answer for a path that isn't there (SimFS::spiffsLike())
  std::string _dirpath;   // full on-disk path, directory mode only
  std::string _name;      // basename
  size_t _size = 0;
  bool _writes = false;       // opened to write
  size_t _written = 0;
  std::string _before;        // SimFault::full: an updated file's contents, back if its close fails

  SimFile(FILE* fp, const std::string& name, size_t size) : _fp(fp), _name(name), _size(size) { }
  SimFile(DIR* dir, const std::string& dirpath, const std::string& name)
    : _dir(dir), _is_dir(true), _dirpath(dirpath), _name(name) { }

public:
  SimFile() { }
  explicit SimFile(SimFS&) { }   // littlefs's "no file"

  operator bool() const { return _fp != nullptr || _dir != nullptr || _phantom; }

  bool isDirectory() { return _is_dir; }
  const char* name() { return _name.c_str(); }
  size_t size() { return _size; }

  // directory iteration; each entry is closed by who asked
  SimFile openNextFile(const char* mode = FILE_O_READ) {
    if (!_dir) return SimFile();
    struct dirent* ent;
    while ((ent = readdir(_dir)) != nullptr) {
      std::string nm = ent->d_name;
      if (nm == "." || nm == "..") continue;
      std::string full = _dirpath + "/" + nm;
      struct stat st;
      if (stat(full.c_str(), &st) != 0) continue;
      if (S_ISDIR(st.st_mode)) return SimFile(opendir(full.c_str()), full, nm);
      return SimFile(fopen(full.c_str(), "rb"), nm, (size_t)st.st_size);   // open, so it reads as true
    }
    return SimFile();
  }

  size_t read(uint8_t* buf, size_t len) {
    if (!_fp) return 0;
    return fread(buf, 1, len, _fp);
  }
  int read() override {
    if (!_fp) return -1;
    int c = fgetc(_fp);
    return c;
  }
  int peek() override {
    if (!_fp) return -1;
    int c = fgetc(_fp);
    if (c != EOF) ungetc(c, _fp);
    return c;
  }
  int available() override {
    if (!_fp) return 0;
    long cur = ftell(_fp);
    if (cur < 0) return 0;
    return (int)((long)_size - cur);
  }

  size_t write(uint8_t b) override { return write(&b, 1); }
  size_t write(const uint8_t* buf, size_t len) override {
    if (!_fp || !_writes) return 0;
    if (SimFault::full() && _written + len > SimFault::FULL_CACHE) return 0;
    if (SimFault::room() >= 0) {
      if (len > (size_t)SimFault::room()) return 0;
      SimFault::room() -= (int)len;
    }
    if (!SimFault::change()) return len;   // the power is gone: nobody sees the answer
    const size_t n = fwrite(buf, 1, len, _fp);
    _written += n;
    if (position() > _size) _size = position();
    return n;
  }
  size_t position() { return _fp ? (size_t)ftell(_fp) : 0; }

  // as littlefs's: the file cut back to pos bytes
  bool truncate(uint32_t pos) {
    if (!_fp || fflush(_fp) != 0 || ftruncate(fileno(_fp), (off_t)pos) != 0) return false;
    _size = pos;
    return true;
  }

  bool seek(uint32_t pos) {
    if (!_fp) return false;
    return fseek(_fp, (long)pos, SEEK_SET) == 0;
  }

  void close() {
    if (_fp && _writes && _written && SimFault::full() && fflush(_fp) == 0 && ftruncate(fileno(_fp), 0) == 0) {
      rewind(_fp);
      fwrite(_before.data(), 1, _before.size(), _fp);
    }
    if (_fp) { fclose(_fp); _fp = nullptr; }
    if (_dir) { closedir(_dir); _dir = nullptr; }
    _phantom = false;
  }
};

typedef SimFile File;

class SimFS {
  std::string _root;

  // Creates every path component of `path`, whether it's absolute ("/a/b")
  // or -- as SimFS's own root ("./sim_data") and every path built from it
  // always are -- relative ("./a/b", "a/b"). A relative path must accumulate
  // starting from "." (not ""), otherwise the first component gets
  // mkdir()'d as if it were rooted at the real filesystem's "/" (a real bug
  // this had: "./sim_data" was being split into a leading "." component and
  // then prefixed with "/", trying -- and silently failing, permission
  // denied -- to mkdir "/./sim_data" instead of "./sim_data").
  static void mkdirsRecursive(const std::string& path) {
    if (path.empty() || path == "/" || path == ".") return;
    bool absolute = (path[0] == '/');
    std::string cur = absolute ? "" : ".";
    size_t pos = absolute ? 1 : 0;
    while (pos <= path.size()) {
      size_t slash = path.find('/', pos);
      std::string part = (slash == std::string::npos) ? path.substr(pos) : path.substr(pos, slash - pos);
      if (!part.empty() && part != ".") {
        cur += "/" + part;
        ::mkdir(cur.c_str(), 0755);
      }
      if (slash == std::string::npos) break;
      pos = slash + 1;
    }
  }

  std::string fullPath(const char* path) const {
    if (path && path[0] == '/') return _root + path;
    return _root + "/" + (path ? path : "");
  }

  static std::string basenameOf(const char* path) {
    if (!path) return "";
    const char* slash = strrchr(path, '/');
    return slash ? std::string(slash + 1) : std::string(path);
  }

  void ensureParentDir(const std::string& fullFilePath) const {
    size_t slash = fullFilePath.find_last_of('/');
    if (slash == std::string::npos) return;
    std::string dir = fullFilePath.substr(0, slash);
    mkdirsRecursive(dir);
  }

  static bool rmrf(const std::string& path) {
    DIR* d = opendir(path.c_str());
    if (!d) { return ::remove(path.c_str()) == 0; }
    struct dirent* ent;
    bool ok = true;
    while ((ent = readdir(d)) != nullptr) {
      std::string nm = ent->d_name;
      if (nm == "." || nm == "..") continue;
      ok = rmrf(path + "/" + nm) && ok;
    }
    closedir(d);
    ok = (::rmdir(path.c_str()) == 0) && ok;
    return ok;
  }

  // Bytes the files under path take, each in whole BLOCKs (a directory a block).
  static uint64_t usedUnder(const std::string& path) {
    DIR* d = opendir(path.c_str());
    if (!d) return 0;
    uint64_t n = BLOCK;
    struct dirent* ent;
    while ((ent = readdir(d)) != nullptr) {
      std::string nm = ent->d_name;
      if (nm == "." || nm == "..") continue;
      std::string p = path + "/" + nm;
      struct stat st;
      if (stat(p.c_str(), &st) != 0) continue;
      if (S_ISDIR(st.st_mode)) n += usedUnder(p);
      else n += st.st_size ? (st.st_size + BLOCK - 1) / BLOCK * BLOCK : BLOCK;
    }
    closedir(d);
    return n;
  }

public:
  explicit SimFS(const std::string& root) : _root(root) { mkdirsRecursive(root); }

  // As a flash filesystem's: its size (capacity(), 16 MB unless a test makes
  // it smaller, to see a full one) and what its files take (DataStore::bulkRoom()).
  static const uint32_t BLOCK = 4096;
  static uint32_t& capacity() { static uint32_t c = 16u << 20; return c; }
  uint32_t totalBytes() const { return capacity(); }
  uint32_t usedBytes() const { return (uint32_t)usedUnder(_root); }

  bool mkdir(const char* path) {
    mkdirsRecursive(fullPath(path));
    return true;
  }

  bool exists(const char* path) {
    struct stat st;
    return stat(fullPath(path).c_str(), &st) == 0;
  }

  bool remove(const char* path) {
    if (!SimFault::change()) return true;
    return ::remove(fullPath(path).c_str()) == 0;
  }

  // Onto a file that's there: replaced, as littlefs does; refused on SPIFFS.
  bool rename(const char* oldPath, const char* newPath) {
    if (spiffsLike() && exists(newPath)) return false;
    if (!SimFault::change()) return true;
    return ::rename(fullPath(oldPath).c_str(), fullPath(newPath).c_str()) == 0;
  }

  bool rmdir_r(const char* path) { return !SimFault::change() || rmrf(fullPath(path)); }

  bool format() {
    // Wipe the sim device's whole data directory and recreate it empty --
    // mirrors a real LittleFS/SPIFFS format().
    rmrf(_root);
    mkdirsRecursive(_root);
    return true;
  }

  // Matches the ESP32 fs::FS::open(path, mode, create) shape that
  // DataStore.cpp/IdentityStore.cpp's platform-agnostic "#else" fallback
  // branches already call.
  // As the ESP32's SPIFFS answers: a path that isn't there opens for reading
  // as an empty folder (SPIFFS has none, so any path may be one), true as a
  // File, nothing to read. Code that opens files till one fails never stops
  // there: it has to ask exists() (32cbf28b hung every SPIFFS board at boot).
  // Nor does it rename a file over another one (rename() above).
  static bool& spiffsLike() { static bool on = false; return on; }

  SimFile open(const char* path, const char* mode = "r", bool create = false) {
    std::string full = fullPath(path);
    struct stat st;
    bool file_exists = (stat(full.c_str(), &st) == 0);

    if (file_exists && S_ISDIR(st.st_mode)) {
      DIR* d = opendir(full.c_str());
      if (!d) return SimFile();
      return SimFile(d, full, basenameOf(path));
    }

    if (mode && mode[0] == 'a') {
      ensureParentDir(full);
      FILE* fp = fopen(SimFault::change() ? full.c_str() : "/dev/null", "ab+");
      if (!fp) return SimFile();
      fseek(fp, 0, SEEK_END);   // position() is there, as littlefs's
      SimFile f(fp, basenameOf(path), file_exists ? (size_t)st.st_size : 0);
      f._writes = true;
      return f;
    }

    bool want_write = (mode && mode[0] == 'w');
    if (want_write) {
      ensureParentDir(full);
      // Without power, a file nobody will find.
      FILE* fp = fopen(SimFault::change() ? full.c_str() : "/dev/null", "wb");
      if (!fp) return SimFile();
      SimFile f(fp, basenameOf(path), 0);
      f._writes = true;
      return f;
    }

    if (!file_exists) {
      SimFile f;
      if (spiffsLike()) { f._phantom = true; f._is_dir = true; f._name = basenameOf(path); }
      return f;
    }
    // "r+": as littlefs opens a file to write (FILE_O_WRITE): kept as it is,
    // written where seek() puts it
    const bool update = mode && mode[0] == 'r' && mode[1] == '+';
    FILE* fp = fopen(full.c_str(), update ? "r+b" : "rb");
    if (!fp) return SimFile();
    SimFile f(fp, basenameOf(path), (size_t)st.st_size);
    f._writes = update;
    if (update && SimFault::full()) {
      f._before.resize((size_t)st.st_size);
      f._before.resize(fread(&f._before[0], 1, f._before.size(), fp));
      rewind(fp);
    }
    return f;
  }
};

#ifdef __EMSCRIPTEN__
#include <emscripten.h>

// IDBFS: makes the browser build's files survive a page reload.
//
// SimFile/SimFS above work unchanged under Emscripten (its libc runs on an
// in-memory filesystem, MEMFS). IDBFS mirrors a MEMFS directory to IndexedDB:
//
//   1. FS.mount(IDBFS, {autoPersist: true}, root): every file close() after a
//      write queues one debounced push to IndexedDB, so a half-written state
//      is not persisted and idle time costs nothing.
//   2. FS.syncfs(true, cb): the one-time pull from IndexedDB. It has to finish
//      before the app reads a file, so setup() runs from its callback
//      (sim_idbfs_ready(), sim_main.cpp).
//
// root is an absolute path ("/sim_data"). SimFS's constructor (a global in
// main.cpp) has already made it as "./sim_data", the same node since the cwd is
// "/". JS's FS.mkdir() throws when the directory exists, hence the try/catch.
//
// Several instances on one page mount the same path, and IDBFS names its
// database after the mount path, so they would share it. With
// Module['simInstanceTag'] set, IDBFS.getDB is wrapped (in this instance's own
// copy of IDBFS) to append the tag to the database name; the path stays.
inline void sim_fs_mount_idbfs(const char* root) {
  EM_ASM({
    var root = UTF8ToString($0);
    var tag = (typeof Module !== 'undefined' && Module['simInstanceTag']) ? Module['simInstanceTag'] : '';
    if (tag) {
      var origGetDB = IDBFS.getDB;
      IDBFS.getDB = function(name, callback) {
        return origGetDB.call(IDBFS, name + '#' + tag, callback);
      };
    }
    try { FS.mkdir(root); } catch (e) { /* already exists -- see comment above */ }
    FS.mount(IDBFS, { autoPersist: true }, root);
    FS.syncfs(true, function(err) {
      if (err) console.error('[sim] IDBFS initial syncfs(true) failed:', err);
      else console.log('[sim] IDBFS pull from IndexedDB complete, booting app...' + (tag ? (' (instance ' + tag + ')') : ''));
      _sim_idbfs_ready();
    });
  }, root);
}
#endif // __EMSCRIPTEN__
