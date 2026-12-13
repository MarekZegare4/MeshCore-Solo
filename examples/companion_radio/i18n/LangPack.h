#pragma once
// Language packs (docs/solo/developer/i18n.md): one language's table as a
// file, made by `python3 tools/i18n.py pack`, put on the device by the
// configurator (CMD_LANG, MyMeshLang.h) and read where it lies in flash.
//
// The pack (little-endian):
//    0  "SLNG"
//    4  crc32 (IEEE) of bytes 8 .. size
//    8  size: the whole pack, header included
//   12  format (1), language id (i18n/languages.txt), plural rule (PluralRule), 0
//   16  count: texts
//   20  made at (Unix time)
//   24  code, NUL-padded (8)
//   32  name in the language itself, NUL-padded (32)
//   64  hashes[count] (sorted), offsets[count] (into the text), the text
// -- the same table as a built-in one (I18n.h's Lang), so a lookup is the same
// binary search.
//
// Where it lies, read in place -- no RAM, and a text pointer TR() gives
// stays good while anything shows it:
//
// ESP32: the "lang" partition (data, subtype 0x40, 256 KB), memory-mapped.
// It holds two slots. A pack is written to the slot not in use and switched
// to when whole, and the one it replaces is left as it was (marked old by
// clearing its magic, a write that needs no erase): a widget built before the
// switch that keeps a text pointer (LVGL's button matrix) still reads its old
// text, not an erased sector, until its screen is built again. The slot is
// erased only when the next pack goes there.
//
// nRF52 with QSPI flash (the L1s, Watch13, GAT562 30S): a file on the
// flash's LittleFS, /lang.pack, read through the QSPI's XIP window where its
// blocks lie (I18n.h's Pages: no text crosses a block, as tools/i18n.py lays
// the pack out). An upload is written to /lang.new and renamed when whole;
// the pack it replaces is renamed /lang.old and its blocks kept until the
// next upload -- the same as the ESP32's slots. Nothing of the file system
// is set aside: the pack takes what it needs, as any file.
//
// The sim and the tests keep the ESP32's partition in RAM. Boards with
// neither have no packs: English, or a built-in test language.

#include <stdint.h>
#include <string.h>
#include "I18n.h"

#if defined(ESP32)
  #include <esp_idf_version.h>
  #include <esp_partition.h>
  #define I18N_PACKS 1
  #define I18N_PACK_FILES 0
#elif defined(NRF52_PLATFORM) && defined(QSPIFLASH)
  #include <CustomLFS2_QSPIFlash.h>
  #define I18N_PACKS 1
  #define I18N_PACK_FILES 1
#elif defined(SIM_PLATFORM)
  #define I18N_PACKS 1
  #define I18N_PACK_FILES 0
#else
  #define I18N_PACKS 0
  #define I18N_PACK_FILES 0
#endif

namespace i18n {
namespace pack {

static const uint32_t HEADER = 64;
static const uint8_t  FORMAT = 1;
static const uint32_t PART_SIZE = 256 * 1024;      // the "lang" partition
static const uint32_t SLOT_SIZE = PART_SIZE / 2;   // the largest pack, on any board
static const uint8_t  PART_SUBTYPE = 0x40;         // data, custom

inline uint32_t rd32(const uint8_t* p) { return p[0] | (p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
inline void wr32(uint8_t* p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }

inline uint32_t crc32(const uint8_t* p, size_t n, uint32_t crc = 0) {
  crc = ~crc;
  while (n--) {
    crc ^= *p++;
    for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1)));
  }
  return ~crc;
}

// A Lang over the pack in P's blocks, at most avail bytes; false when it is
// not a whole, sound pack. The Lang points into the blocks, and to P when
// there is more than one.
inline bool parse(Pages& P, uint32_t avail, Lang& L, uint32_t* stamp = nullptr) {
  const uint8_t* p = P.n ? P.block[0] : nullptr;
  if (!p || avail < HEADER || P.size < HEADER || memcmp(p, "SLNG", 4) != 0) return false;
  const uint32_t size = rd32(p + 8), count = rd32(p + 16);
  if (size < HEADER || size > avail || p[12] != FORMAT || p[13] == 0 || p[14] > PL_NONE) return false;
  if (count > (size - HEADER) / 8) return false;
  if (p[24 + 7] != 0 || p[32 + 31] != 0) return false;   // code and name end in the header
  uint32_t crc = 0, room;
  for (uint32_t pos = 8; pos < size;) {
    const uint8_t* q = at(P, pos, &room);
    if (!q) return false;   // past the blocks there are
    const uint32_t n = room < size - pos ? room : size - pos;
    crc = crc32(q, n, crc);
    pos += n;
  }
  if (crc != rd32(p + 4)) return false;
  P.hashes = HEADER;
  P.offsets = HEADER + 4 * count;
  P.text = HEADER + 8 * count;
  const uint32_t text_len = size - P.text;
  if (count && (text_len == 0 || *at(P, size - 1) != 0)) return false;   // the last text ends in the pack
  for (uint32_t i = 0; i < count; i++) {
    if (word(P, P.offsets + 4 * i) >= text_len) return false;
    if (i && word(P, P.offsets + 4 * i) <= word(P, P.offsets + 4 * (i - 1))) return false;   // rows in order: one ends where the next starts
    if (i && word(P, P.hashes + 4 * i) <= word(P, P.hashes + 4 * (i - 1))) return false;   // sorted, as the search needs
  }
  // In blocks: every text ends in its own (the last byte of each is a NUL)
  for (uint32_t pos = P.text; P.n > 1;) {
    const uint8_t* q = at(P, pos, &room);
    if (pos + room >= size) break;
    if (q[room - 1] != 0) return false;
    pos += room;
  }
  L.id = p[13];
  L.plural = p[14];
  L.code = (const char*)(p + 24);
  L.name = (const char*)(p + 32);
  L.count = count;
  L.text_len = text_len;
  if (P.n == 1) {   // one piece: read as a built-in table
    L.hashes = (const uint32_t*)(p + P.hashes);
    L.offsets = (const uint32_t*)(p + P.offsets);
    L.text = (const char*)(p + P.text);
    L.pages = nullptr;
  } else {
    L.hashes = L.offsets = nullptr;
    L.text = nullptr;
    L.pages = &P;
  }
  if (stamp) *stamp = rd32(p + 20);
  return true;
}
// The blocks of a LittleFS file (its head: its last block; size bytes), the
// device's blocks at base, as littlefs 1.7 links them: from the last back by
// each block's first pointer. False when they cannot be the file's.
inline bool pagesOf(Pages& P, const uint8_t* base, uint32_t block_size, uint32_t block_count,
                    uint32_t head, uint32_t size) {
  P.n = 0;
  if (!size || block_size < HEADER) return false;
  P.size = block_size;
  uint32_t last = size - 1;
  const uint32_t n = blockOf(block_size, last) + 1;
  if (n > (uint32_t)Pages::MAX) return false;
  uint32_t b = head;
  for (int i = (int)n - 1; i >= 0; i--) {
    if (b >= block_count) return false;
    P.block[i] = base + b * block_size;
    if (i) b = rd32(P.block[i]);   // the block before it
  }
  P.n = (uint8_t)n;
  return true;
}

// The pack at p, in one piece.
inline bool parse(const uint8_t* p, uint32_t avail, Lang& L, uint32_t* stamp = nullptr) {
  Pages P;
  P.block[0] = p;
  P.size = 0x80000000u;   // one block: nothing past it
  P.n = 1;
  return parse(P, avail, L, stamp);
}

#if I18N_PACKS && !I18N_PACK_FILES
// The partition: mapped for reading, erased and written a slot at a time.
class Store {
 public:
  bool begin() {
    if (_base) return true;   // mapped once
#if defined(ESP32)
    _part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, (esp_partition_subtype_t)PART_SUBTYPE, "lang");
    if (!_part || _part->size < PART_SIZE) { _part = nullptr; return false; }
    const void* map = nullptr;
  #if ESP_IDF_VERSION_MAJOR >= 5
    const esp_partition_mmap_memory_t mem = ESP_PARTITION_MMAP_DATA;
  #else
    const spi_flash_mmap_memory_t mem = SPI_FLASH_MMAP_DATA;
  #endif
    if (esp_partition_mmap(_part, 0, PART_SIZE, mem, &map, &_handle) != ESP_OK) { _part = nullptr; return false; }
    _base = (const uint8_t*)map;
#else
    static uint8_t ram[PART_SIZE];
    static bool fresh = true;
    if (fresh) { memset(ram, 0xFF, sizeof(ram)); fresh = false; }
    _ram = ram;
    _base = ram;
#endif
    return true;
  }
  bool ok() const { return _base != nullptr; }
  const uint8_t* slot(int s) const { return _base + s * SLOT_SIZE; }
  bool erase(int s) {
#if defined(ESP32)
    return esp_partition_erase_range(_part, s * SLOT_SIZE, SLOT_SIZE) == ESP_OK;
#else
    memset(_ram + s * SLOT_SIZE, 0xFF, SLOT_SIZE);
    return true;
#endif
  }
  // Flash only clears bits: the bytes written must still be 0xFF there, or
  // be the magic being cleared.
  bool write(int s, uint32_t off, const uint8_t* data, uint32_t n) {
    if (off > SLOT_SIZE || n > SLOT_SIZE - off) return false;
#if defined(ESP32)
    return esp_partition_write(_part, s * SLOT_SIZE + off, data, n) == ESP_OK;
#else
    for (uint32_t i = 0; i < n; i++) _ram[s * SLOT_SIZE + off + i] &= data[i];
    return true;
#endif
  }

 private:
  const uint8_t* _base = nullptr;
#if defined(ESP32)
  const esp_partition_t* _part = nullptr;
  #if ESP_IDF_VERSION_MAJOR >= 5
  esp_partition_mmap_handle_t _handle = 0;
  #else
  spi_flash_mmap_handle_t _handle = 0;
  #endif
#else
  uint8_t* _ram = nullptr;
#endif
};

// The pack in use and the upload of the next one.
class Packs {
 public:
  // At boot, before the prefs pick the language: the slot with a sound pack.
  void begin() {
    if (!_store.begin()) return;
    for (int s = 0; s < 2; s++) {
      if (!pack::parse(_store.slot(s), SLOT_SIZE, _lang[s], &_stamp[s])) continue;
      if (_active < 0 || _stamp[s] > _stamp[_active]) _active = s;
    }
    if (_active >= 0) packRef() = &_lang[_active];
    _last = _active;
  }
  bool available() const { return _store.ok(); }
  const Lang* active() const { return _active >= 0 ? &_lang[_active] : nullptr; }
  uint32_t activeStamp() const { return _active >= 0 ? _stamp[_active] : 0; }
  uint32_t activeSize() const { return _active >= 0 ? rd32(_store.slot(_active) + 8) : 0; }

  // An upload: size bytes with this crc (of bytes 8 .. size, as in the header)
  // into the slot not in use, erased first.
  enum Result : uint8_t { OK = 0, NO_STORE, TOO_BIG, ERASE_FAILED, NOT_BEGUN, OUT_OF_ORDER, WRITE_FAILED, BAD_PACK };
  Result beginUpload(uint32_t size) {
    _up = -1;
    if (!_store.ok()) return NO_STORE;
    if (size < HEADER || size > SLOT_SIZE) return TOO_BIG;
    const int s = _last == 0 ? 1 : 0;   // never the slot shown last: it may still be read
    if (!_store.erase(s)) return ERASE_FAILED;
    _up = s;
    _up_size = size;
    _up_at = 0;
    return OK;
  }
  // In order: offset is the bytes written so far.
  Result data(uint32_t offset, const uint8_t* d, uint32_t n) {
    if (_up < 0) return NOT_BEGUN;
    if (offset != _up_at || n > _up_size - _up_at) { _up = -1; return OUT_OF_ORDER; }
    if (!_store.write(_up, offset, d, n)) { _up = -1; return WRITE_FAILED; }
    _up_at += n;
    return OK;
  }
  // The whole pack checked, then in use; the one it replaces marked old.
  Result end() {
    if (_up < 0) return NOT_BEGUN;
    const int s = _up;
    _up = -1;
    if (_up_at != _up_size || !pack::parse(_store.slot(s), _up_size, _lang[s], &_stamp[s])) return BAD_PACK;
    const int old = _active;
    _active = _last = s;
    packRef() = &_lang[s];
    if (old >= 0) retire(old);
    return OK;
  }
  void abort() { _up = -1; }
  bool uploading() const { return _up >= 0; }
  uint32_t uploaded() const { return _up_at; }

  // No pack: English. The slot is only marked old, as on a switch.
  bool remove() {
    if (_active < 0) return false;
    const int s = _active;
    _active = -1;
    packRef() = nullptr;
    retire(s);
    return true;
  }

 private:
  void retire(int s) {
    static const uint8_t zero[4] = { 0, 0, 0, 0 };
    _store.write(s, 0, zero, 4);
  }

  Store _store;
  Lang _lang[2] = {};
  uint32_t _stamp[2] = { 0, 0 };
  int _active = -1;
  int _last = -1;   // the slot in use, or the one last in use: an upload goes to the other
  int _up = -1;
  uint32_t _up_size = 0, _up_at = 0;
};

#endif  // the partition's slots

#if I18N_PACK_FILES
// The pack in use and the upload of the next one: files on the QSPI flash's
// LittleFS (littlefs 1.7, as the Adafruit core has it), read through XIP.
class Packs {
 public:
  static constexpr const char* PACK = "/lang.pack";
  static constexpr const char* NEW = "/lang.new";
  static constexpr const char* OLD = "/lang.old";

  // At boot, the file system mounted (main.cpp), before the prefs pick the
  // language. An upload cut off between its renames is finished here; one
  // cut off before its end is thrown away.
  void begin() {
    if (_ready || !QSPIFlash.isReady()) return;
    _ready = true;
    if (!QSPIFlash.exists(PACK) && QSPIFlash.exists(NEW)) QSPIFlash.rename(NEW, PACK);
    else QSPIFlash.remove(NEW);
    if (!QSPIFlash.exists(PACK)) return;
    if (map(PACK, 0)) { _active = _last = 0; packRef() = &_lang[0]; }
    else QSPIFlash.remove(PACK);   // not a sound pack
  }
  bool available() const { return _ready; }
  const Lang* active() const { return _active >= 0 ? &_lang[_active] : nullptr; }
  uint32_t activeStamp() const { return _active >= 0 ? _stamp[_active] : 0; }
  uint32_t activeSize() const { return _active >= 0 ? rd32(_pages[_active].block[0] + 8) : 0; }

  enum Result : uint8_t { OK = 0, NO_STORE, TOO_BIG, ERASE_FAILED, NOT_BEGUN, OUT_OF_ORDER, WRITE_FAILED, BAD_PACK };
  // The pack two uploads back goes now: its blocks are the new one's room.
  Result beginUpload(uint32_t size) {
    abort();
    if (!_ready) return NO_STORE;
    if (size < HEADER || size > SLOT_SIZE) return TOO_BIG;
    QSPIFlash.remove(OLD);
    QSPIFlash.remove(NEW);   // the core's write mode appends
    if (!_file.open(NEW, Adafruit_LittleFS_Namespace::FILE_O_WRITE)) return ERASE_FAILED;
    _up = true;
    _up_size = size;
    _up_at = 0;
    return OK;
  }
  Result data(uint32_t offset, const uint8_t* d, uint32_t n) {
    if (!_up) return NOT_BEGUN;
    if (offset != _up_at || n > _up_size - _up_at) { abort(); return OUT_OF_ORDER; }
    if (_file.write(d, n) != n) { abort(); return WRITE_FAILED; }   // the flash full
    _up_at += n;
    return OK;
  }
  Result end() {
    if (!_up) return NOT_BEGUN;
    _file.close();
    _up = false;
    const int s = _last == 0 ? 1 : 0;   // the Lang not shown last
    if (_up_at != _up_size || !map(NEW, s)) { QSPIFlash.remove(NEW); return BAD_PACK; }
    if (QSPIFlash.exists(PACK)) QSPIFlash.rename(PACK, OLD);
    QSPIFlash.rename(NEW, PACK);   // a rename moves no block: the pointers hold
    _active = _last = s;
    packRef() = &_lang[s];
    return OK;
  }
  void abort() {
    if (!_up) return;
    _file.close();
    _up = false;
    QSPIFlash.remove(NEW);
  }
  bool uploading() const { return _up; }
  uint32_t uploaded() const { return _up_at; }

  // No pack: English. The file is kept as the old one, as on a switch.
  bool remove() {
    if (_active < 0) return false;
    _active = -1;
    packRef() = nullptr;
    QSPIFlash.remove(OLD);
    QSPIFlash.rename(PACK, OLD);
    return true;
  }

 private:
  // The file's blocks, from its last (its head) back by each block's first
  // pointer, as memory in the XIP window; then the pack in them.
  bool map(const char* path, int s) {
    lfs_t* fs = QSPIFlash._getFS();
    lfs_file_t f;
    QSPIFlash._lockFS();
    const bool opened = lfs_file_open(fs, &f, path, LFS_O_RDONLY) >= 0;
    // An inline file (one up to cache_size, kept in its directory's metadata)
    // has no blocks of its own; no pack is that small.
    const bool inl = opened && (f.flags & LFS_F_INLINE);
    const lfs_block_t head = opened ? f.ctz.head : 0;
    const lfs_size_t size = opened ? f.ctz.size : 0;
    if (opened) lfs_file_close(fs, &f);
    QSPIFlash._unlockFS();
    if (!opened || inl || size < HEADER || size > SLOT_SIZE) return false;
    const uint8_t* xip = (const uint8_t*)XIP_BASE - NRF_QSPI->XIPOFFSET;
    Pages& P = _pages[s];
    if (!pagesOf(P, xip, fs->cfg->block_size, fs->cfg->block_count, head, size)) return false;
    return parse(P, size, _lang[s], &_stamp[s]);
  }

  static const uint32_t XIP_BASE = 0x12000000;   // nRF52840: the QSPI flash, read as memory
  bool _ready = false;
  Adafruit_LittleFS_Namespace::File _file{ QSPIFlash };
  Pages _pages[2] = {};
  Lang _lang[2] = {};
  uint32_t _stamp[2] = { 0, 0 };
  int _active = -1;
  int _last = -1;   // the Lang in use, or last in use: a new pack goes in the other
  bool _up = false;
  uint32_t _up_size = 0, _up_at = 0;
};
#endif  // I18N_PACK_FILES

#if I18N_PACKS
inline Packs& packs() { static Packs P; return P; }
#endif  // I18N_PACKS

}  // namespace pack
}  // namespace i18n
