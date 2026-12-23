#include "IdentityStore.h"
#include "SafeFile.h"

// The id's file, and the one a new one is written to first (SafeFile.h): a
// save cut short, or on a full flash, must not lose the node's key.
struct IdPaths {
  char file[40], tmp[40];
  IdPaths(const char* dir, const char* name) {
    snprintf(file, sizeof(file), "%s/%s.id", dir, name);
    snprintf(tmp, sizeof(tmp), "%s/%s.new", dir, name);
  }
};

bool IdentityStore::load(const char *name, mesh::LocalIdentity& id) {
  bool loaded = false;
  const IdPaths p(_dir, name);
  const char* filename = p.file;
  safefile::recover(_fs, p.tmp, p.file);
  if (_fs->exists(filename)) {
#if defined(RP2040_PLATFORM)
    File file = _fs->open(filename, "r");
#else
    File file = _fs->open(filename);
#endif
    if (file) {
      loaded = id.readFrom(file);
      file.close();
    }
  }
  return loaded;
}

bool IdentityStore::load(const char *name, mesh::LocalIdentity& id, char display_name[], int max_name_sz) {
  bool loaded = false;
  const IdPaths p(_dir, name);
  const char* filename = p.file;
  safefile::recover(_fs, p.tmp, p.file);
  if (_fs->exists(filename)) {
#if defined(RP2040_PLATFORM)
    File file = _fs->open(filename, "r");
#else
    File file = _fs->open(filename);
#endif
    if (file) {
      loaded = id.readFrom(file);

      int n = max_name_sz;   // up to 32 bytes
      if (n > 32) n = 32;
      file.read((uint8_t *) display_name, n);
      display_name[n - 1] = 0;  // ensure null terminator

      file.close();
    }
  }
  return loaded;
}

bool IdentityStore::save(const char *name, const mesh::LocalIdentity& id) {
  const IdPaths p(_dir, name);
  File file = safefile::openWrite(_fs, p.tmp);
  if (file) {
    bool success = id.writeTo(file);
    success = safefile::finish(_fs, file, p.tmp, p.file, success);
    MESH_DEBUG_PRINTLN("IdentityStore::save() write - %s", success ? "OK" : "Err");
    return success;
  }
  MESH_DEBUG_PRINTLN("IdentityStore::save() failed");
  return false;
}

bool IdentityStore::save(const char *name, const mesh::LocalIdentity& id, const char display_name[]) {
  const IdPaths p(_dir, name);
  File file = safefile::openWrite(_fs, p.tmp);
  if (file) {
    bool success = id.writeTo(file);

    uint8_t tmp[32];
    memset(tmp, 0, sizeof(tmp));
    int n = strlen(display_name);
    if (n > sizeof(tmp)-1) n = sizeof(tmp)-1;
    memcpy(tmp, display_name, n);
    success = file.write(tmp, sizeof(tmp)) == sizeof(tmp) && success;
    return safefile::finish(_fs, file, p.tmp, p.file, success);
  }
  return false;
}
