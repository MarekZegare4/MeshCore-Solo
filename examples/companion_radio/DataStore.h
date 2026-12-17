#pragma once

#include <helpers/IdentityStore.h>
#include <helpers/ContactInfo.h>
#include <helpers/ChannelDetails.h>
#include "NodePrefs.h"
#include "ScopeList.h"

class DataStoreHost {
public:
  virtual bool onContactLoaded(const ContactInfo& contact) =0;
  virtual bool getContactForSave(uint32_t idx, ContactInfo& contact) =0;
  virtual bool onChannelLoaded(uint8_t channel_idx, const ChannelDetails& ch) =0;
  virtual bool getChannelForSave(uint8_t channel_idx, ChannelDetails& ch) =0;
};

struct BlobIndex;   // DataStore.cpp: the advert ring's keys and ages, in RAM

#ifdef SOLO_TEST_HOOKS
// Test builds: what the store wrote since the start (TestHooks.h "storestat"):
// how often a board keeping these on a 128-byte ExtraFS would rewrite pages.
struct StoreStats { uint32_t blob_puts, contact_saves, record_files, channel_saves, prefs_saves; };
extern StoreStats g_store_stats;
#define STORE_STAT(f) (g_store_stats.f++)
#else
#define STORE_STAT(f) ((void)0)
#endif

class DataStore {
  FILESYSTEM* _fs;
  FILESYSTEM* _fsExtra;
  mesh::RTCClock* _clock;
  IdentityStore identity_store;
  BlobIndex* _blobs = nullptr;   // read at the first advert blob asked for or put

public:
  DataStore(FILESYSTEM& fs, mesh::RTCClock& clock);
  DataStore(FILESYSTEM& fs, FILESYSTEM& fsExtra, mesh::RTCClock& clock);
  ~DataStore();
  DataStore(const DataStore&) = delete;
  DataStore& operator=(const DataStore&) = delete;
  // The advert ring's index read again at its next use: its files changed
  // behind it (a format; a test's files removed).
  void forgetBlobIndex();
  void begin();
  bool formatFileSystem();
  FILESYSTEM* getPrimaryFS() const { return _fs; }
  FILESYSTEM* getSecondaryFS() const { return _fsExtra; }
  FILESYSTEM* getContactsFS() const { return _getContactsChannelsFS(); }
  // Where bulk files go (planned routes): the QSPI flash where there is one,
  // else the board's own FS (an ESP32's spiffs partition, the sim's disk).
  FILESYSTEM* getBulkFS() const { return _fsExtra ? _fsExtra : _fs; }
  bool loadMainIdentity(mesh::LocalIdentity &identity);
  bool saveMainIdentity(const mesh::LocalIdentity &identity);
  void loadPrefs(NodePrefs& prefs, double& node_lat, double& node_lon);
  void savePrefs(NodePrefs& prefs, double node_lat, double node_lon);
  void loadContacts(DataStoreHost* host);
  void saveContacts(DataStoreHost* host, bool (*filter)(const ContactInfo& c) = NULL);
  // Returns true if a channels file (current or legacy) existed and was
  // loaded -- false only on a genuinely fresh device with neither file, so
  // the caller knows whether it's safe to seed default channels (see
  // MyMesh::begin()'s addChannel("Public", ...) -- seeding unconditionally
  // would resurrect a channel the user had deliberately deleted, since a
  // deleted slot is simply absent from the file, not written as empty).
  bool loadChannels(DataStoreHost* host);
  void saveChannels(DataStoreHost* host);
  // /scopes1: the shared named-scope list (see ScopeList.h). `prefs` is only
  // read, for a one-time migration of a pre-existing single
  // default_scope_name/key into list entry 1 -- the file is authoritative
  // once it exists.
  //
  // Returns true ONLY when that legacy migration just ran, i.e. this boot is
  // the first on a device that had a Scope configured the old way. The caller
  // uses that to seed the channels that already exist with the migrated entry
  // (see MyMesh::begin) -- channels carry their own scope now, so without the
  // seed an upgrader's channel traffic would silently drop to unscoped even
  // though their DMs kept the old scope. Returns false when /scopes1 was
  // already there, and on a genuinely fresh device with nothing to migrate
  // (list left empty, default_idx 0 == "*").
  bool loadScopeList(ScopeList& list, const NodePrefs& prefs);
  void saveScopeList(const ScopeList& list);
  void migrateToSecondaryFS();
  uint8_t getBlobByKey(const uint8_t key[], int key_len, uint8_t dest_buf[]);
  bool putBlobByKey(const uint8_t key[], int key_len, const uint8_t src_buf[], uint8_t len);
  bool deleteBlobByKey(const uint8_t key[], int key_len);
  File openRead(const char* filename);
  static File openRead(FILESYSTEM* fs, const char* filename);   // uses no state
  File openWrite(const char* filename);
  // Atomically replace final_path with a fully-written temp file (see
  // openWrite()). Use for small custom records that want the same crash-safety
  // as contacts/channels: write everything to a .tmp, then commit. Returns
  // false if the swap fails (the previous good file is left untouched).
  bool commitFile(const char* tmp_path, const char* final_path);
  static File openWrite(FILESYSTEM* fs, const char* filename);   // uses no state
  static bool commitFile(FILESYSTEM* fs, const char* tmp_path, const char* final_path);
  bool removeFile(const char* filename);
  bool removeFile(FILESYSTEM* fs, const char* filename);
  // Room for bulk files (StorageMap.h): what the kept messages, the routes
  // and the saved trail may still take on fs, the most the contacts, channels,
  // blobs and settings there may yet need held back. MyMesh gives the limits
  // it keeps them to (setKeptLimits()). No limit known: UINT32_MAX.
  //
  // Counting it walks the filesystem (littlefs has no free count), seconds
  // on a full QSPI flash: it's counted once and then kept. Whoever writes a
  // bulk file says so (bulkSpent(), counted before the write), whoever
  // removes one too (bulkFreed(): counted again when next asked). The kept
  // files' own writes change nothing: their room is held whether used or not.
  // Below bulkMargin() it's counted each time it's asked: near full, what the
  // writers said may be short of what littlefs took.
  void setKeptLimits(uint32_t max_contacts, uint32_t max_channels) {
    _max_contacts = max_contacts; _max_channels = max_channels;
    _rooms[0].fs = _rooms[1].fs = nullptr;
  }
  uint32_t bulkRoom(FILESYSTEM* fs);
  void bulkSpent(FILESYSTEM* fs, uint32_t bytes);
  void bulkFreed(FILESYSTEM* fs);
  uint32_t bulkMargin(FILESYSTEM* fs);
  uint32_t blockSize(FILESYSTEM* fs);   // a file's least: what a new file or directory costs
  uint32_t getStorageUsedKb() const;
  uint32_t getStorageTotalKb() const;
  void saveRTCTime();
  void restoreRTCTime();

private:
  uint32_t _max_contacts = 0, _max_channels = 0;
  struct RoomCount { FILESYSTEM* fs = nullptr; uint32_t room = 0; };   // fs null: not counted
  RoomCount _rooms[2];   // the primary filesystem's, the extra one's
  RoomCount* roomCount(FILESYSTEM* fs) { return fs == _fs ? &_rooms[0] : &_rooms[1]; }
  uint32_t countRoom(FILESYSTEM* fs);
  uint32_t keptUsed(FILESYSTEM* fs, uint32_t block);
  FILESYSTEM* _getContactsChannelsFS() const { if (_fsExtra) return _fsExtra; return _fs;};
};
