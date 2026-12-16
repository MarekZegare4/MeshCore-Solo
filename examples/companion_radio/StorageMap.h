#pragma once
// The storage map: what the companion keeps on its flash filesystems, the
// most each kind can take, and which of it gets room kept for it.
//
// Two kinds of files share a filesystem:
// - Kept ones: the contacts, the channels, the advert blobs (on the contacts'
//   filesystem: the QSPI flash, the ExtraFS, or the only one), and the
//   settings and the small files beside them (on the primary filesystem).
//   Each has a most it can take (Limits: MAX_CONTACTS and the like), and that
//   much, plus the largest temp copy one save makes, is held for them.
// - Bulk ones: the kept messages (ui-core/HistoryLog.h), the planned routes
//   (PlannedRoute.h) and the saved trail (ui-core/TrailEngine.h), on
//   DataStore::getBulkFS(). They take what is left (DataStore::bulkRoom()): a
//   message log drops its oldest segment for a new one, a route or a trail
//   that doesn't fit is refused. (The trail was kept on the primary
//   filesystem until 2.5.1: on the ExtraFS boards' 28 KB, a full trail and its
//   temp copy beside the settings at their largest didn't fit.)
// So a full message log can't stop a contact being saved. Before (2.5.0) it
// could: on the Heltec T1 the log and the routes were on the same 100 KB
// ExtraFS as 350 contacts, with nothing to stop them filling it.
//
// test/test_storage_budget runs these numbers on littlefs itself, with each
// geometry's blocks: the kept files at their worst, the bulk ones filling
// what bulkRoom() leaves, then every save the kept ones make. DataStore.cpp
// checks its records against the sizes here, and the ExtraFS builds' limits
// against those the test covers.
//
// No firmware headers: the test includes this on its own.

#include <stdint.h>

namespace storage {

// ── Records (DataStore.cpp static_asserts its own against these) ──────────
static const uint32_t CONTACT_REC = 152, CONTACTS_PER_FILE = 25;   // /contacts3_<k>
static const uint32_t BLOB_REC = 180, BLOBS_PER_FILE = 10;         // /adv_blobs_<k>
static const uint32_t CHANNEL_REC = 68;                            // /channels3, one file

// ── The primary filesystem's files, at their largest ──────────────────────
// /prefs.json: 3.6 KB with every text empty (2.5.1); its texts hold 2524
// characters in all (NodePrefs.h's char arrays), each written twice at worst
// (a quote or a backslash escaped).
static const uint32_t PREFS_MAX = 9216;
static const uint32_t IDENTITY_MAX = 256;   // /identity/_main.id or /_main.id (+ its directory)
static const uint32_t SMALL_MAX = 1536;     // /rtc_save, /scopes1, /room_pw, /battlearn, /h.off
static const uint32_t BONDS_MAX = 2048;     // nRF52: Bluefruit's bonds (/adafruit/bond_*)
static const uint32_t WAYPOINT_REC = 24;    // Waypoint.h
static const uint32_t PREFS_FILES = 8;      // the files above, counted for their directory entries

struct Limits {
  uint32_t contacts;    // MAX_CONTACTS
  uint32_t channels;    // MAX_GROUP_CHANNELS
  uint32_t blobs;       // advert blobs: MAX_BLOBRECS, or one a contact (a file per key)
  uint32_t blob_files;  // the files they take: a file per key (ESP32, RP2040), or 10 a file
  uint32_t waypoints;   // WAYPOINT_CAPACITY
};

// What a kind of file takes, and what to keep for it.
struct Use {
  uint32_t bytes = 0;       // its files at their largest, in whole blocks
  uint32_t transient = 0;   // the largest temp copy a save of it makes beside them
  uint32_t files = 0;       // how many files (each an entry in a directory)
};

// Bytes a file of `size` bytes takes on a filesystem of `block`-byte blocks
// (littlefs; SPIFFS's 256-byte pages near enough): whole blocks, each past the
// first giving up to 8 bytes to the skip-list pointers, and at least one (a
// small file can be inline, but not counting on it is safe).
constexpr uint32_t fileBytes(uint32_t size, uint32_t block) {
  return size <= block ? block : (1 + (size - block + (block - 8) - 1) / (block - 8)) * block;
}
// A directory's metadata: littlefs keeps it in pairs of blocks, a commit (a
// file made, renamed, closed) padded to the program size; measured on littlefs
// 2.11 with the nRF52's configurations (test/test_storage_budget), a file costs
// ~235 bytes of it in 128-byte blocks with 64-byte programs. Counted here as
// two of its commits a file, the pairs those fill, the root's pair, and one
// pair more for a compaction to move into.
static const uint32_t ENTRY_BYTES = 64;   // what a file's entry adds to what it takes (kept files' use, bulkRoom())
constexpr uint32_t commitBytes(uint32_t prog) { return prog < 64 ? 128 : 2 * prog; }
constexpr uint32_t metaBytes(uint32_t files, uint32_t block, uint32_t prog) {
  return 2 * block * (2 + (files * commitBytes(prog) + block - 1) / block);
}

inline uint32_t maxOf(uint32_t a, uint32_t b) { return a > b ? a : b; }

// The contacts' filesystem's kept files.
inline Use contactsUse(const Limits& l, uint32_t block) {
  Use u;
  const uint32_t cfiles = (l.contacts + CONTACTS_PER_FILE - 1) / CONTACTS_PER_FILE;
  u.bytes += (l.contacts / CONTACTS_PER_FILE) * fileBytes(CONTACTS_PER_FILE * CONTACT_REC, block);
  if (l.contacts % CONTACTS_PER_FILE) u.bytes += fileBytes((l.contacts % CONTACTS_PER_FILE) * CONTACT_REC, block);
  u.transient = fileBytes(CONTACTS_PER_FILE * CONTACT_REC, block);
  u.files += cfiles + 1;   // and its temp file
  const uint32_t per = l.blob_files ? (l.blobs + l.blob_files - 1) / l.blob_files : 0;
  if (per) {
    u.bytes += l.blob_files * fileBytes(per * BLOB_REC, block);
    u.transient = maxOf(u.transient, fileBytes(per * BLOB_REC, block));
    u.files += l.blob_files + 1;
  }
  u.bytes += fileBytes(l.channels * CHANNEL_REC, block);
  u.transient = maxOf(u.transient, fileBytes(l.channels * CHANNEL_REC, block));
  u.files += 2;
  return u;
}

// The primary filesystem's kept files.
inline Use primaryUse(const Limits& l, uint32_t block) {
  Use u;
  const uint32_t wpts = 8 + l.waypoints * WAYPOINT_REC;
  u.bytes = fileBytes(PREFS_MAX, block) + fileBytes(IDENTITY_MAX, block) + 5 * fileBytes(SMALL_MAX / 5, block) +
            fileBytes(BONDS_MAX, block) + fileBytes(wpts, block);
  u.transient = fileBytes(PREFS_MAX, block);
  u.files = PREFS_FILES + 2;
  return u;
}

inline Use operator+(const Use& a, const Use& b) {
  Use u;
  u.bytes = a.bytes + b.bytes;
  u.transient = maxOf(a.transient, b.transient);
  u.files = a.files + b.files;
  return u;
}

// All that is kept for them: their files, the one temp copy, the directory.
inline uint32_t reserveBytes(const Use& u, uint32_t block, uint32_t prog) {
  return u.bytes + u.transient + metaBytes(u.files, block, prog);
}

// What bulk files may still take: the free bytes, less what the kept files
// may yet grow by (kept: reserveBytes(); kept_used: what theirs take now, by
// fileBytes() of their sizes).
inline uint32_t bulkRoom(uint32_t total, uint32_t used, uint32_t kept, uint32_t kept_used) {
  const uint32_t free = total > used ? total - used : 0;
  const uint32_t grow = kept > kept_used ? kept - kept_used : 0;
  return free > grow ? free - grow : 0;
}

}  // namespace storage
