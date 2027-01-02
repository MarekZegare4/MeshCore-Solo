#pragma once
// A backup file, the configurator's (meshcore-solo-site configure.js
// "Backup", tools/solo/config.py export / import): one JSON object, format
// "meshcore-solo-config", version 2. Plain, it is the device itself (the parts
// below); with a password, a small object around the sealed one:
//   { format, version, saved, device, name,
//     encrypted: { kdf: { name: "PBKDF2", hash: "SHA-256", iterations, salt },
//                  cipher: { name: "AES-GCM", iv }, data } }
// and only then does it hold the identity key, the WiFi and the room passwords.
//
// Here: the parts' names, a report, a growing buffer for the text, and the
// file's outside -- sealing one, peeking at one, opening a sealed one. The
// parts themselves are MyMesh's (MyMeshBackup.h). Pure; test/test_firmware_backup.

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#ifdef ESP32
#include <esp_heap_caps.h>
#endif
#include "../Features.h"
#include "../i18n/I18n.h"   // TRN: the part names, translated where shown
#include "JsonText.h"
#include "../TextFit.h"
#include "BackupCrypt.h"

namespace bkfile {

static const char FORMAT[] = "meshcore-solo-config";
static const int VERSION = 2;

// The parts, in config.py's order (BACKUP_PARTS): a bit each.
enum Part : uint8_t {
  P_KEY, P_IDENTITY, P_RADIO, P_CHANNELS, P_CONTACTS, P_SCOPES, P_SETTINGS, P_HOME,
  P_MESSAGES, P_MELODIES, P_WAYPOINTS, P_ROUTES, P_WIFI, P_BATTERY, P_ROOMS, P_TRAILS, P_COUNT
};
static const char* const PART_KEY[P_COUNT] = {
  "key", "identity", "radio", "channels", "contacts", "scopes", "settings", "home",
  "messages", "melodies", "waypoints", "routes", "wifi", "battery", "rooms", "trails"
};
// What each part is called (TRN: translated where shown -- the restore popup, "Please wait").
static const char* const PART_LABEL[P_COUNT] = {
  TRN("Identity key"), TRN("Name, PIN, time zone"), TRN("Radio"), TRN("Channels"),
  TRN("Contacts"), TRN("Scopes"), TRN("Settings"), TRN("Home pages"), TRN("Quick messages"),
  TRN("Melodies"), TRN("Waypoints"), TRN("Routes"), TRN("WiFi networks"), TRN("Battery curve"),
  TRN("Room passwords"), TRN("Saved trails")
};
inline uint32_t partBit(Part p) { return 1u << p; }
// What a restore puts back unless asked otherwise: all but the identity key
// and the name / PIN / time zone (config.py's import, the configurator's).
static const uint32_t DEFAULT_PARTS = ((1u << P_COUNT) - 1) & ~((1u << P_KEY) | (1u << P_IDENTITY));

// Settings that are actions, not values: "get" gives nothing back for them
// (the lock PIN is kept only as a hash; a WiFi network is added by name and
// password). Never saved; skipped on a restore, also in a file that has them
// empty -- an empty "set lock.pin" takes the screen lock off. (SettingsCli.h
// XK_PIN, XW_ADD; tools/solo/config.py and the configurator skip the same.)
#if FEAT_KID_MODE
static const char* const WRITE_ONLY[] = { "lock.pin", "lock.kid", "wifi.add" };
#else
static const char* const WRITE_ONLY[] = { "lock.pin", "lock.kid", "lock.kid.channel", "wifi.add" };
#endif
inline bool writeOnly(const char* key) {
  for (const char* k : WRITE_ONLY) if (!strcmp(k, key)) return true;
  return false;
}

// What a save or a restore did, for the screen.
struct Report {
  static const int NOTES = 6;
  int contacts = 0, channels = 0, routes = 0, settings = 0;
  bool key = false;
  int ok = 0, bad = 0;          // a restore's: put back, refused
  bool restart = false;         // the identity key or the radio changed
  char notes[NOTES][72];        // what was left out or refused, the first few
  int n_notes = 0;
  void note(const char* fmt, ...) {
    if (n_notes >= NOTES) { n_notes = NOTES; return; }
    va_list a;
    va_start(a, fmt);
    const int r = vsnprintf(notes[n_notes], sizeof(notes[0]), fmt, a);
    if (r > 0) textfit::dropBroken(notes[n_notes], (size_t)r < sizeof(notes[0]) ? (size_t)r : sizeof(notes[0]) - 1);
    n_notes++;
    va_end(a);
  }
};

// The text, growing as it is written; in PSRAM where there is some.
struct Buf {
  char* p = nullptr;
  size_t n = 0, cap = 0;
  bool failed = false;
  ~Buf() { release(); }
  void release() {
#ifdef ESP32
    if (p) heap_caps_free(p);
#else
    free(p);
#endif
    p = nullptr; n = cap = 0;
  }
  bool reserve(size_t want) {
    if (want <= cap) return true;
    size_t c = cap ? cap : 16384;
    while (c < want) c *= 2;
#ifdef ESP32
    char* q = (char*)heap_caps_realloc(p, c, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!q) q = (char*)heap_caps_realloc(p, c, MALLOC_CAP_8BIT);
#else
    char* q = (char*)realloc(p, c);
#endif
    if (!q) { failed = true; return false; }
    p = q; cap = c;
    return true;
  }
  void add(const char* s, size_t len) {
    if (failed || !reserve(n + len + 1)) return;
    memcpy(p + n, s, len);
    n += len;
    p[n] = '\0';
  }
  static void put(void* ctx, const char* s, size_t len) { ((Buf*)ctx)->add(s, len); }
};

// ── Sealing ──
// The file for an inner text (the device, as MyMesh::backupWrite makes it):
// itself when there is no password, else sealed into the outer object. The
// inner text is sealed in place (no second copy). random(buf, n): the salt and
// IV. step: the key's derivation, a few seconds.
using Random = void (*)(uint8_t* out, size_t n);

struct Outer {
  const char* saved = "";      // ISO time, UTC
  const char* board = "";
  const char* firmware = "";
  const char* name = "";
};

inline bool seal(Buf& inner, const char* password, const Outer& o, jsonw::Put put, void* ctx,
                 Random random, bkcrypt::Step step = nullptr) {
  if (inner.failed || !inner.p) return false;
  if (!password || !*password) { put(ctx, inner.p, inner.n); return true; }
  uint8_t salt[bkcrypt::SALT_LEN], iv[bkcrypt::IV_LEN], key[bkcrypt::KEY_LEN], tag[bkcrypt::TAG_LEN];
  random(salt, sizeof(salt));
  random(iv, sizeof(iv));
  bkcrypt::deriveKey(password, salt, sizeof(salt), bkcrypt::ITERATIONS, key, step);
  bkcrypt::seal(key, iv, (uint8_t*)inner.p, inner.n, tag);
  for (volatile uint8_t* p = key; p < key + sizeof(key); p++) *p = 0;

  jsonw::Writer w(put, ctx);
  char b[64];
  w.obj();
  w.key("format"); w.str(FORMAT);
  w.key("version"); w.num(VERSION);
  w.key("saved"); w.str(o.saved);
  w.key("device"); w.obj();
  w.key("board"); w.str(o.board);
  w.key("firmware"); w.str(o.firmware);
  w.end();
  w.key("name"); w.str(o.name);
  w.key("encrypted"); w.obj();
  w.key("kdf"); w.obj();
  w.key("name"); w.str("PBKDF2");
  w.key("hash"); w.str("SHA-256");
  w.key("iterations"); w.num((long)bkcrypt::ITERATIONS);
  bkcrypt::b64encode(salt, sizeof(salt), b);
  w.key("salt"); w.str(b);
  w.end();
  w.key("cipher"); w.obj();
  w.key("name"); w.str("AES-GCM");
  bkcrypt::b64encode(iv, sizeof(iv), b);
  w.key("iv"); w.str(b);
  w.end();
  // The data: the sealed text and its tag, in base64, a piece at a time.
  w.key("data");
  put(ctx, "\"", 1);
  char chunk[bkcrypt::b64len(48 * 16) + 1];
  size_t at = 0;
  const size_t total = inner.n + sizeof(tag);
  while (at < total) {
    uint8_t raw[48 * 16];
    size_t k = 0;
    while (k < sizeof(raw) && at < total) {
      raw[k++] = at < inner.n ? (uint8_t)inner.p[at] : tag[at - inner.n];
      at++;
    }
    put(ctx, chunk, bkcrypt::b64encode(raw, k, chunk));
  }
  put(ctx, "\"", 1);
  w.end();   // encrypted
  w.end();
  put(ctx, "\n", 1);
  return true;
}

// ── Reading ──
enum Result : uint8_t { OK, NOT_BACKUP, NEED_PASSWORD, WRONG_PASSWORD, DAMAGED };

struct Header {
  bool encrypted = false;
  char name[32] = "";
  char board[40] = "";
  char firmware[20] = "";
  char saved[32] = "";
  uint32_t parts = 0;      // the parts it holds (a sealed one's: known once opened)
};

// A part there and not empty (config.py has_part).
inline bool hasPart(const jsonr::Value& d, const char* k) {
  jsonr::Value v = d[k];
  switch (v.kind()) {
    case jsonr::NONE: case jsonr::NUL: case jsonr::FALSE_: return false;
    case jsonr::OBJECT: case jsonr::ARRAY: return v.size() > 0;
    case jsonr::STRING: return v.textLen() > 0;
    default: return true;
  }
}

inline uint32_t partsOf(const jsonr::Value& d) {
  uint32_t m = 0;
  for (int i = 0; i < P_COUNT; i++) if (hasPart(d, PART_KEY[i])) m |= 1u << i;
  return m;
}

// What the file is, without its password: whose, from when, which parts (a
// plain one's), sealed or not.
inline Result peek(const char* text, size_t len, Header& h) {
  h = Header();
  jsonr::Value d = jsonr::parse(text, len);
  char f[32];
  if (!d.isObject() || d["format"].str(f, sizeof(f)) < 0 || strcmp(f, FORMAT) != 0) return NOT_BACKUP;
  d["saved"].str(h.saved, sizeof(h.saved));
  d["device"]["board"].str(h.board, sizeof(h.board));
  d["device"]["firmware"].str(h.firmware, sizeof(h.firmware));
  jsonr::Value enc = d["encrypted"];
  if (enc.isObject() && enc.size() > 0) {
    h.encrypted = true;
    d["name"].str(h.name, sizeof(h.name));
    return NEED_PASSWORD;
  }
  if (enc.ok() && enc.kind() != jsonr::NUL && enc.kind() != jsonr::FALSE_) return DAMAGED;
  d["identity"]["name"].str(h.name, sizeof(h.name));
  h.parts = partsOf(d);
  return OK;
}

// A sealed file opened in place: the inner text is put where the data was
// (text is changed; inner points into it). A plain one: inner is the text.
inline Result open(char* text, size_t len, const char* password, char*& inner, size_t& inner_len,
                   bkcrypt::Step step = nullptr) {
  jsonr::Value d = jsonr::parse(text, len);
  char f[32];
  if (!d.isObject() || d["format"].str(f, sizeof(f)) < 0 || strcmp(f, FORMAT) != 0) return NOT_BACKUP;
  jsonr::Value enc = d["encrypted"];
  if (!enc.ok() || enc.kind() == jsonr::NUL || enc.kind() == jsonr::FALSE_) { inner = text; inner_len = len; return OK; }
  if (!enc.isObject() || enc.size() == 0) return DAMAGED;
  if (!password || !*password) return NEED_PASSWORD;
  char name[16];
  enc["cipher"]["name"].str(name, sizeof(name));
  if (strcmp(name, "AES-GCM") != 0) return DAMAGED;
  enc["kdf"]["name"].str(name, sizeof(name));
  if (strcmp(name, "PBKDF2") != 0) return DAMAGED;
  enc["kdf"]["hash"].str(name, sizeof(name));
  if (strcmp(name, "SHA-256") != 0) return DAMAGED;
  const long iterations = enc["kdf"]["iterations"].exactInt(0);
  if (iterations < 1 || iterations > 10000000) return DAMAGED;
  uint8_t salt[64], iv[bkcrypt::IV_LEN], key[bkcrypt::KEY_LEN];
  jsonr::Value vs = enc["kdf"]["salt"], vi = enc["cipher"]["iv"], vd = enc["data"];
  if (!vs.isString() || !vi.isString() || !vd.isString()) return DAMAGED;
  const long salt_n = bkcrypt::b64decode(vs.stringStart(), vs.textLen(), salt, sizeof(salt));
  if (salt_n < 1 || bkcrypt::b64decode(vi.stringStart(), vi.textLen(), iv, sizeof(iv)) != (long)sizeof(iv)) return DAMAGED;
  // The data decoded where it lies: its bytes are fewer than its characters.
  char* at = (char*)vd.stringStart();
  const long n = bkcrypt::b64decode(at, vd.textLen(), (uint8_t*)at, vd.textLen());
  if (n < (long)bkcrypt::TAG_LEN) return DAMAGED;
  bkcrypt::deriveKey(password, salt, (size_t)salt_n, (uint32_t)iterations, key, step);
  const size_t body = (size_t)n - bkcrypt::TAG_LEN;
  uint8_t tag[bkcrypt::TAG_LEN];
  memcpy(tag, at + body, sizeof(tag));
  const bool ok = bkcrypt::open(key, iv, (uint8_t*)at, body, tag);
  for (volatile uint8_t* p = key; p < key + sizeof(key); p++) *p = 0;
  if (!ok) return WRONG_PASSWORD;
  inner = at;
  inner_len = body;
  jsonr::Value in = jsonr::parse(inner, inner_len);
  if (!in.isObject()) return DAMAGED;
  return OK;
}

}  // namespace bkfile
