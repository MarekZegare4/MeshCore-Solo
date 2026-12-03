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
// Where it lies: the "lang" partition (ESP32: data, subtype 0x40, 256 KB),
// memory-mapped, so it takes no RAM and a text pointer TR() gives stays good.
// The partition holds two slots. A pack is written to the slot not in use and
// switched to when whole, and the one it replaces is left as it was (marked
// old by clearing its magic, a write that needs no erase): a widget built
// before the switch that keeps a text pointer (LVGL's button matrix) still
// reads its old text, not an erased sector, until its screen is built again.
// The slot is erased only when the next pack goes there.
//
// The sim and the tests keep the partition in RAM. Boards without one (nRF52
// for now) have no packs: English, or a built-in test language.

#include <stdint.h>
#include <string.h>
#include "I18n.h"

#if defined(ESP32)
  #include <esp_idf_version.h>
  #include <esp_partition.h>
  #define I18N_PACKS 1
#elif defined(SIM_PLATFORM)
  #define I18N_PACKS 1
#else
  #define I18N_PACKS 0
#endif

namespace i18n {
namespace pack {

static const uint32_t HEADER = 64;
static const uint8_t  FORMAT = 1;
static const uint32_t PART_SIZE = 256 * 1024;      // the "lang" partition
static const uint32_t SLOT_SIZE = PART_SIZE / 2;   // the largest pack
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

// A Lang over the pack at p, at most avail bytes there; false when it is not
// a whole, sound pack. The Lang points into p.
inline bool parse(const uint8_t* p, uint32_t avail, Lang& L, uint32_t* stamp = nullptr) {
  if (avail < HEADER || memcmp(p, "SLNG", 4) != 0) return false;
  const uint32_t size = rd32(p + 8), count = rd32(p + 16);
  if (size < HEADER || size > avail || p[12] != FORMAT || p[13] == 0 || p[14] > PL_NONE) return false;
  if (count > (size - HEADER) / 8) return false;
  if (p[24 + 7] != 0 || p[32 + 31] != 0) return false;   // code and name end in the header
  if (crc32(p + 8, size - 8) != rd32(p + 4)) return false;
  const uint32_t text_at = HEADER + 8 * count, text_len = size - text_at;
  const uint32_t* offs = (const uint32_t*)(p + HEADER + 4 * count);
  const uint32_t* hashes = (const uint32_t*)(p + HEADER);
  if (count && (text_len == 0 || p[size - 1] != 0)) return false;   // the last text ends in the pack
  for (uint32_t i = 0; i < count; i++) {
    if (offs[i] >= text_len) return false;
    if (i && hashes[i] <= hashes[i - 1]) return false;   // sorted, as the search needs
  }
  L.id = p[13];
  L.plural = p[14];
  L.code = (const char*)(p + 24);
  L.name = (const char*)(p + 32);
  L.count = count;
  L.hashes = hashes;
  L.offsets = offs;
  L.text = (const char*)(p + text_at);
  if (stamp) *stamp = rd32(p + 20);
  return true;
}

#if I18N_PACKS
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

inline Packs& packs() { static Packs P; return P; }
#endif  // I18N_PACKS

}  // namespace pack
}  // namespace i18n
