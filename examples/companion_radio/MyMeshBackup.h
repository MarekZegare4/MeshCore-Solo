#pragma once
// MyMesh: the whole device as the configurator's backup, on the device
// itself (the L2's Settings > Backup, to and from its SD card). The same
// parts in the same JSON as meshcore-solo-site configure.js "Backup" and
// tools/solo/config.py export / import, so a file goes either way; the file's
// outside (the password, sealing, the header) is ui-core/BackupFile.h's.
//
// Read as those tools read them: the settings, lists, scopes, Home pages,
// quick messages, melodies, waypoints, WiFi networks, battery curve and room
// passwords through the console's own commands (handleCliCommand, a frame's worth a reply, as a
// tool gets over USB); contacts, channels, the identity key and the routes
// from their tables, in the bytes the app's frames carry them in.
// A restore does what config.py's import does, and each step can be run
// twice without harm: contacts and channels go by key and slot, lists are
// put right with "+" / "-", a route already there is left.
//
// Included at the bottom of MyMesh.cpp, after MyMeshCli.h.

#if FEAT_SD_BACKUP

#include "ui-core/BackupFile.h"
#include "ui-core/NameList.h"
#include "LongTask.h"
#include "TextFit.h"
#include <helpers/Watchdog.h>
#include <math.h>
#include <stdarg.h>
#include <stdlib.h>
#include <time.h>

namespace {
static const int BK_REPLY = MAX_FRAME_SIZE - 1;   // what a tool's CMD_RUN_CLI_COMMAND reply holds
static const size_t BK_LIST = 2048;               // one list's names (scopes, a bot's commands, WiFi networks)

void bkScrub(void* p, size_t n) {
  for (volatile uint8_t* q = (volatile uint8_t*)p; n--; ) *q++ = 0;
}

#if defined(__GNUC__) || defined(__clang__)
__attribute__((format(printf, 3, 4)))
#endif
bool bkFmt(char* out, size_t cap, const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  const int n = vsnprintf(out, cap, fmt, ap);
  va_end(ap);
  return n >= 0 && n < (int)cap;
}

// A hex string into out; the bytes, -1 if it isn't hex or longer than cap.
long bkUnhex(const jsonr::Value& v, uint8_t* out, size_t cap) {
  if (!v.isString()) return -1;
  const char* s = v.stringStart();
  const size_t n = v.textLen();
  if (n % 2 || n / 2 > cap) return -1;
  for (size_t i = 0; i < n; i += 2) {
    int b = 0;
    for (int k = 0; k < 2; k++) {
      const char c = s[i + k];
      b <<= 4;
      if (c >= '0' && c <= '9') b |= c - '0';
      else if (c >= 'a' && c <= 'f') b |= c - 'a' + 10;
      else if (c >= 'A' && c <= 'F') b |= c - 'A' + 10;
      else return -1;
    }
    out[i / 2] = (uint8_t)b;
  }
  return (long)(n / 2);
}

// A number of the console's, put in the JSON as it came (validated).
bool bkNumber(const char* s, size_t n, char* out, size_t cap) {
  if (!n || n >= cap) return false;
  memcpy(out, s, n);
  out[n] = '\0';
  char* end;
  strtod(out, &end);
  if (*end) return false;
  if (out[0] == '+') memmove(out, out + 1, n);   // JSON has no plus
  return true;
}

// The radio's console-only values: the name in the file, the command's.
const char* const RADIO_REST[][2] = {
  { "txdelay", "txdelay" }, { "direct_txdelay", "direct.txdelay" }, { "agc_reset", "agc.reset.interval" }
};

// The next of a NUL-separated list ("a\0b\0" count names).
const char* bkNextName(const char* p) { return p + strlen(p) + 1; }

bool bkValidSettingKey(const char* s) {
  if (!s || !*s) return false;
  for (; *s; s++) {
    const char c = *s;
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_')) return false;
  }
  return true;
}

bool bkCleanLine(const char* s) {
  return s && !strchr(s, '\r') && !strchr(s, '\n');
}

bool bkIsLegacyMarker(const char* s) {
  if (!s || s[0] != '#') return false;
  if (strncmp(s, "#text", 5) && strncmp(s, "#list", 5) && strncmp(s, "#pick", 5)) return false;
  if (s[5] == '\0') return true;
  return s[5] == ':' && s[6] != '\0' && strspn(s + 6, "0123456789") == strlen(s + 6);
}

bool bkOptsIsList(const char* r) {
  if (!r || strncmp(r, "> ", 2) != 0) return false;
  const char* f = r + 2;
  for (int i = 0; i < 2 && f; i++) { f = strchr(f, '|'); if (f) f++; }
  return f && strncmp(f, "#list", 5) == 0 && (f[5] == '\0' || f[5] == '|' || f[5] == ':');
}

#if FEAT_ROUTES
bool bkParseRoutePt(const jsonr::Value& v, int32_t& lat, int32_t& lon, int16_t& ele) {
  if (!v.isArray()) return false;
  long la = 0, lo = 0, el = ROUTE_ELE_NONE;
  jsonr::Iter it(v);
  if (!it.next() || !it.value.tryExactInt(la) || la < -90000000L || la > 90000000L) return false;
  if (!it.next() || !it.value.tryExactInt(lo) || lo < -180000000L || lo > 180000000L) return false;
  if (it.next() && (!it.value.tryExactInt(el) || el < -32768L || el > 32767L)) return false;
  lat = (int32_t)la;
  lon = (int32_t)lo;
  ele = (int16_t)el;
  return true;
}
#endif

bool bkParseTrailPt(const jsonr::Value& v, TrailPoint& out) {
  if (!v.isArray()) return false;
  long la = 0, lo = 0, alt = TRAIL_ALT_NONE, fl = 0;
  uint32_t ts = 0;
  jsonr::Iter it(v);
  if (!it.next() || !it.value.tryExactInt(la) || la < -90000000L || la > 90000000L) return false;
  if (!it.next() || !it.value.tryExactInt(lo) || lo < -180000000L || lo > 180000000L) return false;
  if (it.next()) {
    if (!it.value.tryExactU32(ts)) return false;
    if (it.next()) {
      if (!it.value.tryExactInt(alt) || alt < -32768L || alt > 32767L) return false;
      if (it.next() && (!it.value.tryExactInt(fl) || fl < 0 || fl > 255)) return false;
    }
  }
  memset(&out, 0, sizeof(out));
  out.lat_1e6 = (int32_t)la;
  out.lon_1e6 = (int32_t)lo;
  out.ts = ts;
  out.alt_m = (int16_t)alt;
  out.flags = (uint8_t)(fl & TRAIL_FLAGS);
  return true;
}

}  // namespace

// The lists' room for a save or a restore, held only while one runs (in PSRAM
// where there is some): not the internal RAM's for good.
struct MyMesh::BkScratch {
  char have[BK_LIST], wanted[BK_LIST], list[BK_LIST];
  int32_t lat[64], lon[64];   // waypoints already there
  static BkScratch* make() {
#ifdef ESP32
    void* p = heap_caps_malloc(sizeof(BkScratch), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!p) p = heap_caps_malloc(sizeof(BkScratch), MALLOC_CAP_8BIT);
#else
    void* p = malloc(sizeof(BkScratch));
#endif
    return (BkScratch*)p;
  }
  static void drop(BkScratch*& p) {
#ifdef ESP32
    heap_caps_free(p);
#else
    free(p);
#endif
    p = nullptr;
  }
};

// One console command, from the device itself.
void MyMesh::bkRun(const char* cmd, char* reply) {
  FlagScope local(_cli_local);
  reply[0] = '\0';
  if (!handleCliCommand(cmd, reply, BK_REPLY)) {
    const size_t at = strlen(reply);
    snprintf(reply + at, BK_REPLY - at, "Unknown command");
  }
}

// "> value": true, the value in out.
bool MyMesh::bkGet(const char* cmd, char* out, size_t n) {
  char r[BK_REPLY + 1];
  bkRun(cmd, r);
  if (strncmp(r, "> ", 2) != 0) { if (n) out[0] = '\0'; return false; }
  snprintf(out, n, "%s", r + 2);
  return true;
}

// A set: "OK" (or a "> " answer) put back, else refused (in rep, with label).
bool MyMesh::bkPut(const char* cmd, const char* label, bkfile::Report& rep) {
  if (!bkCleanLine(cmd)) {
    rep.bad++;
    rep.note("%.24s: invalid value", label ? label : "command");
    return false;
  }
  char r[BK_REPLY + 1];
  bkRun(cmd, r);
  if (!strncmp(r, "OK", 2) || !strncmp(r, "> ", 2)) { rep.ok++; return true; }
  rep.bad++;
  rep.note("%.24s: %.44s", label ? label : cmd, r[0] ? r : "no answer");
  return false;
}

// A list read whole: "get <key>", then "get <key> <from>" while a part ends
// in "..." (config.py get_list). Its names NUL-separated into out; how many,
// -1 if the key can't be read (or the names don't fit).
int MyMesh::bkList(const char* key, char* out, size_t cap) {
  int count = 0;
  size_t o = 0;
  char cmd[64], r[BK_REPLY + 1];
  for (int part = 0; part < 64; part++) {
    if (count) snprintf(cmd, sizeof(cmd), "get %s %d", key, count);
    else snprintf(cmd, sizeof(cmd), "get %s", key);
    if (!bkGet(cmd, r, sizeof(r))) return count ? count : -1;
    bool more = false;   // the last name is "..."
    for (const char *at = r, *t; *at;) {
      const int tl = namelist::next(at, t);
      if (tl == 3 && !*at && !strncmp(t, "...", 3)) { more = true; r[t - r] = '\0'; break; }
    }
    int got = 0;
    for (const char *at = r, *t; *at;) {   // "none" alone is an empty list
      const int tl = namelist::next(at, t);
      if (!tl || !strcmp(r, "none")) continue;
      const int n = namelist::plain(out + o, cap - o, t, tl);
      if (n < 0) return -1;
      o += n + 1;
      count++;
      got++;
    }
    if (!more || !got) return count;
  }
  return count;
}

// A list put right by what's on it now (config.py set_list): the names
// missing added, the extra ones taken off, a few a command; never cleared
// first, so a restore cut short leaves no list empty.
void MyMesh::bkSetList(const char* key, const jsonr::Value& want, bkfile::Report& rep) {
  if (!want.isArray()) { rep.bad++; rep.note("%.24s: invalid value", key); return; }
  const bool is_scopes = !strcmp(key, "scopes");
  const bool cap_limited = is_scopes || !strncmp(key, "contacts.", 9);
  char* have = _bk->have;
  char* wanted = _bk->wanted;
  int nw = 0;
  size_t o = 0;
  auto in = [](const char* name, const char* list, int n) {
    for (const char* p = list; n-- > 0; p = bkNextName(p)) if (!strcasecmp(p, name)) return true;
    return false;
  };
  for (jsonr::Iter it(want); it.next(); ) {
    char raw[64];
    const long nlen = it.value.strClean(raw, sizeof(raw));
    if (nlen <= 0 || (size_t)nlen >= sizeof(raw) || !bkCleanLine(raw)) {
      rep.bad++; rep.note("%.24s: invalid value", key); return;
    }
    const char* s = raw;
    while (*s == ' ' || *s == '\t') s++;
    size_t l = strlen(s);
    while (l > 0 && (s[l - 1] == ' ' || s[l - 1] == '\t')) l--;
    if (l == 0 || l > 40) { rep.bad++; rep.note("%.24s: invalid value", key); return; }
    char name[41];
    memcpy(name, s, l);
    name[l] = '\0';
    if (!strcmp(name, "...")) { rep.bad++; rep.note("%.24s: cut short in the file", key); return; }
    if (!strcasecmp(name, "none")) { rep.bad++; rep.note("%.24s: invalid value", key); return; }
    if (is_scopes && (!strcmp(name, "*") || l >= sizeof(ScopeEntry::name))) {
      rep.bad++; rep.note("%.24s: invalid value", key); return;
    }
    if (in(name, wanted, nw)) continue;
    if (is_scopes && nw >= ScopeList::MAX_SCOPE_ENTRIES) {
      rep.bad++; rep.note("%.24s: too many scopes", key); return;
    }
    if (o + l + 1 > BK_LIST) { rep.bad++; rep.note("%.24s: too long", key); return; }
    memcpy(wanted + o, name, l + 1);
    o += l + 1;
    nw++;
  }
  const int nh = bkList(key, have, BK_LIST);
  if (nh < 0) { rep.bad++; rep.note("%.24s: not on this device", key); return; }
  bool all = true;
  // Capacity-limited lists (scopes, contacts.*) remove extras before adding so
  // replacements fit under the slot cap; bitmask lists add first so a refused
  // item never wipes existing entries before failing.
  const int order[2] = { cap_limited ? 0 : 1, cap_limited ? 1 : 0 };
  for (int step = 0; step < 2 && all; step++) {
    const bool add = order[step] == 1;
    const char* p = add ? wanted : have;
    const int count = add ? nw : nh;
    char cmd[256];
    const int head = snprintf(cmd, sizeof(cmd), "set %s %c", key, add ? '+' : '-');
    if (head < 0 || head >= (int)sizeof(cmd)) { all = false; break; }
    int at = head;
    auto send = [&]() {
      if (at == head) return;
      char r[BK_REPLY + 1];
      bkRun(cmd, r);
      if (strncmp(r, "OK", 2) && strncmp(r, "> ", 2)) { all = false; rep.note("%.24s: %.44s", key, r); }
      at = head;
    };
    for (int i = 0; i < count && all; i++, p = bkNextName(p)) {
      if (add ? in(p, have, nh) : in(p, wanted, nw)) continue;
      char esc[namelist::MAX_ESCAPED];
      const int el = namelist::escape(esc, sizeof(esc), p);
      if (at > head && (at + 1 + el > head + 120 || at + 1 + el >= (int)sizeof(cmd))) send();
      if (!all) break;
      if (at + (at > head ? 1 : 0) + el >= (int)sizeof(cmd)) { all = false; rep.note("%.24s: invalid value", key); break; }
      at += snprintf(cmd + at, sizeof(cmd) - at, "%s%s", at > head ? "," : "", esc);
    }
    if (all) send();
  }
  if (all) rep.ok++;
  else rep.bad++;
}

// ── Save ──

// Every setting's value (config.py read_settings): opts' third field, or
// get's for a text, list or pick ("#text:<max>", "#list", "#pick" there).
void MyMesh::bkSettings(jsonw::Writer& w, bkfile::Report& rep) {
  char* list = _bk->list;
  w.key("settings");
  w.obj();
  char page[BK_REPLY + 1], cmd[64], r[BK_REPLY + 1];
  for (int pg = 1; pg < 64; pg++) {
    if (pg == 1) snprintf(cmd, sizeof(cmd), "keys");
    else snprintf(cmd, sizeof(cmd), "keys %d", pg);
    bkRun(cmd, page);
    if (!strncmp(page, "No more", 7) || !strncmp(page, "Error", 5) || !strncmp(page, "Unknown", 7)) break;
    char* more = strstr(page, " (more:");
    if (more) *more = '\0';
    char* save = nullptr;
    for (char* k = strtok_r(page, " ", &save); k; k = strtok_r(nullptr, " ", &save)) {
      if (bkfile::writeOnly(k)) continue;
      snprintf(cmd, sizeof(cmd), "opts %s", k);
      bkRun(cmd, r);
      if (strncmp(r, "> ", 2)) continue;
      char* f = r + 2;
      for (int i = 0; i < 2 && f; i++) { f = strchr(f, '|'); if (f) f++; }
      if (!f) continue;
      if (char* bar = strchr(f, '|')) *bar = '\0';
      if (!strncmp(f, "#list", 5)) {
        const int n = bkList(k, list, BK_LIST);
        if (n < 0) continue;
        w.key(k);
        w.arr();
        const char* p = list;
        for (int i = 0; i < n; i++, p = bkNextName(p)) w.str(p);
        w.end();
      } else if (!strncmp(f, "#text", 5) || !strncmp(f, "#pick", 5)) {
        char v[BK_REPLY + 1];
        snprintf(cmd, sizeof(cmd), "get %s", k);
        if (!bkGet(cmd, v, sizeof(v))) continue;
        w.key(k);
        w.str(v);
      } else {
        w.key(k);
        w.str(f);
      }
      rep.settings++;
    }
    if (!more) break;
  }
  w.end();
}

bool MyMesh::backupWrite(jsonw::Writer& w, bool secrets, bkfile::Report& rep) {
  rep = bkfile::Report();
  _bk = BkScratch::make();
  if (!_bk) return false;
  const bool ok = bkWrite(w, secrets, rep);
  BkScratch::drop(_bk);
  return ok;
}

bool MyMesh::bkWrite(jsonw::Writer& w, bool secrets, bkfile::Report& rep) {
  char* list = _bk->list;
  char r[BK_REPLY + 1], cmd[64], num[24];
  longtask::Job job(16);
  uint32_t step = 0;
  auto next = [&]() { watchdog::feed(); longtask::progress(++step, 16); };
  auto say = [](bkfile::Part p) { longtask::say(bkfile::PART_LABEL[p]); };   // under "Please wait"

  w.obj();
  w.key("format"); w.str(bkfile::FORMAT);
  w.key("version"); w.num(bkfile::VERSION);
  {
    const time_t now = (time_t)getRTCClock()->getCurrentTime();
    struct tm t;
    gmtime_r(&now, &t);
    char iso[32];
    snprintf(iso, sizeof(iso), "%04d-%02d-%02dT%02d:%02d:%02d.000Z", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday,
             t.tm_hour, t.tm_min, t.tm_sec);
    w.key("saved"); w.str(iso);
  }
  w.key("device"); w.obj();
  w.key("board"); w.str(board.getManufacturerName());
  w.key("firmware"); w.str(FIRMWARE_VERSION);
  w.end();

  say(bkfile::P_IDENTITY);
  // Name, time zone, Bluetooth PIN; the radio.
  w.key("identity"); w.obj();
  w.key("name"); w.str(_prefs.node_name);
  if (bkGet("get tz.offset", r, sizeof(r)) && bkNumber(r, strlen(r), num, sizeof(num))) { w.key("tz"); w.raw(num); }
  if (bkGet("get pin", r, sizeof(r)) && strlen(r) == 6 && strspn(r, "0123456789") == 6) { w.key("pin"); w.str(r); }
  w.key("ble"); w.str(_prefs.ble_name);   // "": from the name
  if (sensors.node_lat != 0 || sensors.node_lon != 0) {
    snprintf(num, sizeof(num), "%.6f", sensors.node_lat); w.key("lat"); w.raw(num);
    snprintf(num, sizeof(num), "%.6f", sensors.node_lon); w.key("lon"); w.raw(num);
  }
  if (bkGet("get adc.multiplier", r, sizeof(r)) && bkNumber(r, strlen(r), num, sizeof(num))) { w.key("adc"); w.raw(num); }
  w.end();
  if (bkGet("get radio", r, sizeof(r))) {
    static const char* const F[] = { "freq", "bw", "sf", "cr" };
    char* save = nullptr;
    int i = 0;
    w.key("radio"); w.obj();
    for (char* t = strtok_r(r, ",", &save); t && i < 4; t = strtok_r(nullptr, ",", &save), i++)
      if (bkNumber(t, strlen(t), num, sizeof(num))) { w.key(F[i]); w.raw(num); }
    if (bkGet("get tx", r, sizeof(r)) && bkNumber(r, strlen(r), num, sizeof(num))) { w.key("tx"); w.raw(num); }
    for (const auto& x : RADIO_REST) {
      snprintf(cmd, sizeof(cmd), "get %s", x[1]);
      if (bkGet(cmd, r, sizeof(r)) && bkNumber(r, strlen(r), num, sizeof(num))) { w.key(x[0]); w.raw(num); }
    }
    w.end();
  }
  next();

  say(bkfile::P_KEY);
  // The identity key: only into a sealed file.
#if defined(ENABLE_PRIVATE_KEY_EXPORT) && ENABLE_PRIVATE_KEY_EXPORT
  if (secrets) {
    uint8_t key[64];
    self_id.writeTo(key, sizeof(key));
    w.key("key"); w.hex(key, sizeof(key));
    bkScrub(key, sizeof(key));
    rep.key = true;
  } else {
    rep.note("identity key (no password)");
  }
#else
  rep.note("identity key (this firmware doesn't give it out)");
#endif
  next();

  say(bkfile::P_CHANNELS);
  w.key("channels"); w.arr();
  for (int i = 0; i < MAX_GROUP_CHANNELS; i++) {
    ChannelDetails ch;
    if (!getChannel(i, ch)) break;
    if (!ch.name[0] || isAllZero(ch.channel.secret, 16)) continue;   // a free slot, as the screens see it
    w.obj();
    w.key("idx"); w.num(i);
    w.key("name"); w.str(ch.name);
    w.key("secret"); w.hex(ch.channel.secret, 16);
    w.end();
    rep.channels++;
  }
  w.end();
  next();

  say(bkfile::P_CONTACTS);
  w.key("contacts"); w.arr();
  {
    ContactsIterator it = startContactsIterator();
    ContactInfo c;
    uint8_t body[MAX_FRAME_SIZE];
    while (it.hasNext(this, c)) {
      w.hex(body, contactFrameBody(body, c));
      if (++rep.contacts % 32 == 0) watchdog::feed();
    }
  }
  w.end();
  next();

  say(bkfile::P_SCOPES);
  // Scopes: the list, the default and each channel's own.
  {
    const int n = bkList("scopes", list, BK_LIST);
    if (n >= 0) {
      w.key("scopes"); w.obj();
      w.key("list"); w.arr();
      const char* p = list;
      for (int i = 0; i < n; i++, p = bkNextName(p)) w.str(p);
      w.end();
      if (bkGet("get scope.default", r, sizeof(r))) { w.key("default"); w.str(r); }
      w.key("channels"); w.obj();
      for (int i = 0; i < MAX_GROUP_CHANNELS; i++) {
        ChannelDetails ch;
        if (!getChannel(i, ch)) break;
        snprintf(cmd, sizeof(cmd), "get scope.ch.%d", i);
        if (!bkGet(cmd, r, sizeof(r)) || !strcmp(r, "Default")) continue;
        char idx[8];
        snprintf(idx, sizeof(idx), "%d", i);
        w.key(idx); w.str(r);
      }
      w.end();
      w.end();
    }
  }
  next();

  say(bkfile::P_SETTINGS);
  bkSettings(w, rep);
  next();

  say(bkfile::P_HOME);
  // Home's pages (a monochrome screen's; a colour one arranges Home itself).
  if (bkGet("pages", r, sizeof(r))) {
    if (char* hidden = strstr(r, "| hidden:")) *hidden = '\0';
    w.key("home"); w.obj();
    w.key("pages"); w.arr();
    char* save = nullptr;
    for (char* t = strtok_r(r, ",", &save); t; t = strtok_r(nullptr, ",", &save)) {
      while (*t == ' ') t++;
      size_t l = strlen(t);
      while (l && t[l - 1] == ' ') t[--l] = '\0';
      if (l) w.str(t);
    }
    w.end();
    w.end();
  }
  next();

  say(bkfile::P_MESSAGES);
  if (bkGet("get msg.1", r, sizeof(r))) {
    w.key("messages"); w.arr();
    w.str(r);
    for (int i = 2; i <= 10; i++) {
      snprintf(cmd, sizeof(cmd), "get msg.%d", i);
      bkGet(cmd, r, sizeof(r));
      w.str(r);
    }
    w.end();
  }
  next();

  say(bkfile::P_MELODIES);
  {
    char m1[BK_REPLY + 1], m2[BK_REPLY + 1];
    if (bkGet("get melody.1", m1, sizeof(m1)) && bkGet("get melody.2", m2, sizeof(m2))) {
      w.key("melodies"); w.obj();
      const char* m[2] = { m1, m2 };
      for (int i = 0; i < 2; i++) {
        const char* sp = strchr(m[i], ' ');
        w.key(i ? "2" : "1"); w.obj();
        w.key("bpm"); w.num(atol(m[i]));
        w.key("notes"); w.str(sp ? sp + 1 : "");
        w.end();
      }
      w.end();
    }
  }
  next();

  say(bkfile::P_WAYPOINTS);
  {
    int count = 0, cap = 0;
    if (bkGet("wpts", r, sizeof(r)) && sscanf(r, "%d/%d", &count, &cap) == 2 && count > 0) {
      w.key("waypoints"); w.arr();
      for (int i = 1; i <= count; i++) {
        snprintf(cmd, sizeof(cmd), "get wpt.%d", i);
        if (!bkGet(cmd, r, sizeof(r))) continue;
        char* comma = strchr(r, ',');
        char* sp = comma ? strchr(comma, ' ') : nullptr;
        char lat[24], lon[24];
        if (!comma || !bkNumber(r, comma - r, lat, sizeof(lat)) ||
            !bkNumber(comma + 1, (sp ? sp : comma + strlen(comma)) - comma - 1, lon, sizeof(lon))) continue;
        w.obj();
        w.key("lat"); w.raw(lat);
        w.key("lon"); w.raw(lon);
        w.key("name"); w.str(sp ? sp + 1 : "");
        w.end();
      }
      w.end();
    }
  }
  next();

  say(bkfile::P_ROUTES);
#if FEAT_ROUTES
  {
    bool any = false;
    for (int sl = 0; sl < PlannedRoutes::SLOTS; sl++) {
      RouteInfo ri;
      if (!PlannedRoutes::info(sl, ri)) continue;
      if (!any) { w.key("routes"); w.arr(); any = true; }
      w.obj();
      w.key("name"); w.str(ri.name);
      w.key("flags"); w.num(ri.flags);
      w.key("points"); w.arr();
      PlannedRoutes::forEach(sl, [&](const RoutePoint& p, int i) {
        char b[48];
        snprintf(b, sizeof(b), "[%ld,%ld,%d]", (long)p.lat_1e6, (long)p.lon_1e6, (int)p.ele_m);
        w.raw(b);
        if ((i & 255) == 255) watchdog::feed();
      });
      w.end();
      w.end();
      rep.routes++;
    }
    if (any) w.end();
  }
#endif
  next();

  say(bkfile::P_WIFI);
  // WiFi networks with their passwords: only into a sealed file.
  {
    const int n = bkList("wifi.networks", list, BK_LIST);
    if (n > 0 && !secrets) {
      rep.note("WiFi passwords (no password)");
    } else if (n > 0) {
      w.key("wifi"); w.arr();
      for (int i = 1; i <= n; i++) {
        snprintf(cmd, sizeof(cmd), "get wifi.net.%d", i);
        if (!bkGet(cmd, r, sizeof(r))) { rep.note("WiFi passwords (%.40s)", r); break; }
        const char* comma = namelist::end(r);
        char ssid[33];
        if (namelist::plain(ssid, sizeof(ssid), r, (int)(comma - r)) < 0) continue;
        w.obj();
        w.key("ssid"); w.str(ssid);
        w.key("pass"); w.str(*comma ? comma + 1 : "");
        w.end();
      }
      w.end();
      bkScrub(r, sizeof(r));
    }
  }
  next();

  say(bkfile::P_BATTERY);
  {
    char src[32];
    if (bkGet("get batt.curve.src", src, sizeof(src)) && strcmp(src, "builtin") && bkGet("get batt.curve", r, sizeof(r))) {
      w.key("battery"); w.obj();
      w.key("curve"); w.str(r);
      w.key("src"); w.str(src);
      w.end();
    }
  }
  next();

  say(bkfile::P_ROOMS);
  // The passwords of rooms and repeaters logged in to: only into a sealed file.
  {
    uint8_t key[4];
    char pw[16];
    const int n = roomPasswordAt(-1, key, pw, sizeof(pw));
    if (n > 0 && !secrets) {
      rep.note("room passwords (no password)");
    } else if (n > 0) {
      w.key("rooms"); w.arr();
      for (int i = 0; i < n; i++) {
        if (roomPasswordAt(i, key, pw, sizeof(pw)) <= i) break;
        w.obj();
        w.key("key"); w.hex(key, sizeof(key));
        w.key("pass"); w.str(pw);
        w.end();
      }
      w.end();
    }
    bkScrub(pw, sizeof(pw));
  }
  next();

  say(bkfile::P_TRAILS);
  {
    // A longer one than this would be megabytes of text beside the rest in memory.
    static const uint32_t TRAIL_MOST = 8000;
    bool any = false;
    SavedTrails::Info in;
    for (int sl = 0; sl < SavedTrails::SLOTS; sl++) {
      if (!SavedTrails::info(sl, in)) continue;
      if (in.count > TRAIL_MOST) { rep.note("a saved trail (%lu points: too long)", (unsigned long)in.count); continue; }
      if (!any) { w.key("trails"); w.arr(); any = true; }
      w.obj();
      w.key("secs"); w.num(in.ms / 1000);
      w.key("points"); w.arr();
      SavedTrails::forEach(sl, [&](const TrailPoint& p, uint32_t i) {
        char b[64];
        snprintf(b, sizeof(b), "[%ld,%ld,%lu,%d,%d]", (long)p.lat_1e6, (long)p.lon_1e6, (unsigned long)p.ts,
                 (int)p.alt_m, p.flags & TRAIL_FLAGS);
        w.raw(b);
        if ((i & 255) == 255) watchdog::feed();
      });
      w.end();
      w.end();
    }
    if (any) w.end();
  }
  next();

  w.key("skipped"); w.arr();
  for (int i = 0; i < rep.n_notes; i++) w.str(rep.notes[i]);
  w.end();
  w.end();
  bkScrub(r, sizeof(r));
  next();
  return true;
}

// ── Restore ──

void MyMesh::backupRestore(const jsonr::Value& d, uint32_t parts, bkfile::Report& rep) {
  rep = bkfile::Report();
  _bk = BkScratch::make();
  if (!_bk) { rep.bad++; rep.note("no memory for it"); return; }
  bkRestore(d, parts, rep);
  BkScratch::drop(_bk);
}

void MyMesh::bkRestore(const jsonr::Value& d, uint32_t parts, bkfile::Report& rep) {
  using namespace bkfile;
#if !FEAT_ROUTES
  if ((parts & partBit(P_ROUTES)) && hasPart(d, PART_KEY[P_ROUTES])) rep.note("routes: this device keeps none");
  parts &= ~partBit(P_ROUTES);
#endif
  char cmd[200], r[BK_REPLY + 1], a[BK_REPLY], b[BK_REPLY];
  auto want = [&](Part p) { return (parts & partBit(p)) && hasPart(d, PART_KEY[p]); };
  uint32_t steps = 0;
  for (int p = 0; p < P_COUNT; p++) if (want((Part)p)) steps++;
  longtask::Job job(steps + 1);
  uint32_t step = 0;
  auto next = [&]() { watchdog::feed(); longtask::progress(++step, steps + 1); };
  auto say = [](Part p) { longtask::say(PART_LABEL[p]); };   // under "Please wait"
  auto fail = [&](const char* label) {
    bkScrub(cmd, sizeof(cmd));
    rep.bad++;
    rep.note("%.24s: invalid value", label ? label : "command");
  };
  auto putCmd = [&](const char* label) {
    const bool ok = bkPut(cmd, label, rep);
    bkScrub(cmd, sizeof(cmd));
    return ok;
  };

  // One save at the end, not one a setting.
  bkRun("batch on", r);

  if (want(P_KEY)) {
    say(P_KEY);
    uint8_t key[64];
    if (bkUnhex(d["key"], key, sizeof(key)) != 64) {
      rep.bad++; rep.note("identity key: damaged in the file");
    } else {
      const uint8_t err = importIdentityKey(key);
      if (err) { rep.bad++; rep.note("identity key: refused (%d)", err); }
      else { rep.ok++; rep.restart = true; }
    }
    bkScrub(key, sizeof(key));
    next();
  }

  if (want(P_IDENTITY)) {
    say(P_IDENTITY);
    jsonr::Value id = d["identity"];
    if (!id.isObject()) {
      rep.bad++; rep.note("identity: invalid value");
    } else {
      if (id["name"].ok()) {
        const long l = id["name"].strClean(a, sizeof(a));
        if (l < 0 || (size_t)l >= sizeof(a)) fail("name");
        else if (l > 0) { if (!bkFmt(cmd, sizeof(cmd), "set name %s", a)) fail("name"); else putCmd("name"); }
      }
      if (id["pin"].ok()) {
        const long l = id["pin"].strClean(a, sizeof(a));
        if (l < 0 || (size_t)l >= sizeof(a)) fail("set pin");
        else if (l > 0) { if (!bkFmt(cmd, sizeof(cmd), "set pin %s", a)) fail("set pin"); else putCmd("set pin"); }
        bkScrub(a, sizeof(a));
      }
      jsonr::Value tz = id["tz"];
      if (tz.ok()) {
        if (!tz.isFiniteNumber()) fail("tz.offset");
        else if (!bkFmt(cmd, sizeof(cmd), "set tz.offset %.*s", (int)tz.textLen(), tz.text())) fail("tz.offset");
        else putCmd(nullptr);
      }
      if (id["ble"].ok()) {
        const long l = id["ble"].strClean(a, sizeof(a));
        if (l < 0 || (size_t)l >= sizeof(a)) fail("Bluetooth name");
        else if (!bkFmt(cmd, sizeof(cmd), l > 0 ? "set ble.name %s" : "set ble.name", a)) fail("Bluetooth name");
        else putCmd("Bluetooth name");
      }
      for (const char* k : { "lat", "lon" })
        if (id[k].ok()) {
          if (!id[k].isFiniteNumber()) fail(k);
          else if (!bkFmt(cmd, sizeof(cmd), "set %s %.*s", k, (int)id[k].textLen(), id[k].text())) fail(k);
          else putCmd(nullptr);
        }
      // The battery reading's scale is the board's: not onto another kind.
      d["device"]["board"].strClean(b, sizeof(b));
      if (id["adc"].ok()) {
        if (!id["adc"].isFiniteNumber()) fail("adc.multiplier");
        else if (!strcmp(b, board.getManufacturerName()) && bkGet("get adc.multiplier", r, sizeof(r)) &&
                 fabs(atof(r) - id["adc"].num(0)) > 0.0005) {
          if (!bkFmt(cmd, sizeof(cmd), "set adc.multiplier %.*s", (int)id["adc"].textLen(), id["adc"].text())) fail("adc.multiplier");
          else putCmd(nullptr);
        }
      }
    }
    next();
  }

  if (want(P_RADIO)) {
    say(P_RADIO);
    jsonr::Value rv = d["radio"];
    if (!rv.isObject()) {
      rep.bad++; rep.note("radio: invalid value");
    } else {
      jsonr::Value f = rv["freq"], bw = rv["bw"];
      if (f.ok() || bw.ok() || rv["sf"].ok() || rv["cr"].ok()) {
        long sf = 0, cr = 0;
        if (f.isFiniteNumber() && bw.isFiniteNumber() && rv["sf"].tryExactInt(sf) && rv["cr"].tryExactInt(cr)) {
          if (!bkFmt(cmd, sizeof(cmd), "set radio %.*s,%.*s,%ld,%ld", (int)f.textLen(), f.text(), (int)bw.textLen(), bw.text(),
                     sf, cr)) fail("radio");
          else putCmd("radio");
        } else {
          fail("radio");
        }
      }
      if (rv["tx"].ok()) {
        long tx = 0;
        if (!rv["tx"].tryExactInt(tx)) fail("tx");
        else if (!bkFmt(cmd, sizeof(cmd), "set tx %ld", tx)) fail("tx");
        else putCmd(nullptr);
      }
      for (const auto& x : RADIO_REST)
        if (rv[x[0]].ok()) {
          if (!strcmp(x[0], "agc_reset")) {
            long iv = 0;
            if (!rv[x[0]].tryExactInt(iv)) fail(x[1]);
            else if (!bkFmt(cmd, sizeof(cmd), "set %s %ld", x[1], iv)) fail(x[1]);
            else putCmd(nullptr);
          } else if (!rv[x[0]].isFiniteNumber()) {
            fail(x[1]);
          } else if (!bkFmt(cmd, sizeof(cmd), "set %s %.*s", x[1], (int)rv[x[0]].textLen(), rv[x[0]].text())) {
            fail(x[1]);
          } else {
            putCmd(nullptr);
          }
        }
    }
    next();
  }

  if (want(P_CHANNELS)) {
    say(P_CHANNELS);
    if (!d["channels"].isArray()) {
      rep.bad++; rep.note("channels: invalid value");
    } else {
      for (jsonr::Iter it(d["channels"]); it.next(); ) {
        if (!it.value.isObject()) { rep.bad++; rep.note("channel: damaged in the file"); continue; }
        const long idx = it.value["idx"].exactInt(-1);
        ChannelDetails ch;
        memset(&ch, 0, sizeof(ch));
        const long nlen = it.value["name"].strClean(a, sizeof(a));
        if (idx < 0 || nlen <= 0 || (size_t)nlen >= sizeof(a) || !bkCleanLine(a) ||
            bkUnhex(it.value["secret"], ch.channel.secret, 16) != 16 ||
            isAllZero(ch.channel.secret, 16)) { bkScrub(&ch, sizeof(ch)); rep.bad++; rep.note("channel: damaged in the file"); continue; }
        textfit::copy(ch.name, sizeof(ch.name), a);
        if (!ch.name[0]) { bkScrub(&ch, sizeof(ch)); rep.bad++; rep.note("channel: damaged in the file"); continue; }
        if (idx < MAX_GROUP_CHANNELS && setChannelLocal((uint8_t)idx, ch)) rep.ok++;
        else { rep.bad++; rep.note("channel %lu %.20s: no such slot here", (unsigned long)idx + 1UL, ch.name); }
        bkScrub(&ch, sizeof(ch));
      }
    }
    next();
  }

  if (want(P_CONTACTS)) {
    say(P_CONTACTS);
    if (!d["contacts"].isArray()) {
      rep.bad++; rep.note("contacts: invalid value");
    } else {
      // Favourites first: when the device holds fewer, they're the ones kept.
      bool full = false;
      int left = 0;
      for (int pass = 0; pass < 2; pass++) {
        for (jsonr::Iter it(d["contacts"]); it.next(); ) {
          uint8_t frame[MAX_FRAME_SIZE];
          const long n = bkUnhex(it.value, frame + 1, sizeof(frame) - 1);
          if (n < PUB_KEY_SIZE + 3) { if (!pass) { rep.bad++; rep.note("a contact: damaged in the file"); } continue; }
          const bool fav = frame[1 + PUB_KEY_SIZE + 1] & 1;
          if (fav != (pass == 0)) continue;
          if (full) { left++; continue; }
          frame[0] = CMD_ADD_UPDATE_CONTACT;
          const uint8_t err = addUpdateContact(frame, (int)n + 1);
          if (err == ERR_CODE_TABLE_FULL) { full = true; left++; continue; }
          if (err) rep.bad++;
          else rep.ok++;
          if (++rep.contacts % 32 == 0) watchdog::feed();
        }
      }
      if (full) { rep.bad++; rep.note("contacts: the device is full, %d left out", left); }
      flushDirtyContacts();
    }
    next();
  }

  if (want(P_SCOPES)) {
    say(P_SCOPES);
    jsonr::Value sc = d["scopes"];
    if (!sc.isObject()) {
      rep.bad++; rep.note("scopes: invalid value");
    } else {
      bkSetList("scopes", sc["list"], rep);
      if (sc["default"].ok()) {
        const long dlen = sc["default"].strClean(a, sizeof(a));
        if (dlen > 0 && (size_t)dlen < sizeof(a) && bkCleanLine(a)) {
          if (!bkFmt(cmd, sizeof(cmd), "set scope.default %s", a)) fail("scope.default");
          else putCmd(nullptr);
        } else if (dlen != 0) {
          fail("scope.default");
        }
      }
      if (sc["channels"].ok() && !sc["channels"].isObject()) {
        rep.bad++; rep.note("scope.ch: invalid value");
      } else {
        for (jsonr::Iter it(sc["channels"]); it.next(); ) {
          const long klen = it.key.strClean(a, sizeof(a));
          const long vlen = it.value.strClean(b, sizeof(b));
          if (klen <= 0 || (size_t)klen >= sizeof(a) || strspn(a, "0123456789") != (size_t)klen ||
              vlen < 0 || (size_t)vlen >= sizeof(b) || !bkCleanLine(b)) {
            fail("scope.ch");
            continue;
          }
          if (!bkFmt(cmd, sizeof(cmd), "set scope.ch.%s %s", a, b)) {
            fail("scope.ch");
            continue;
          }
          putCmd(nullptr);
        }
      }
    }
    next();
  }

  if (want(P_SETTINGS)) {
    say(P_SETTINGS);
    if (!d["settings"].isObject()) {
      rep.bad++; rep.note("settings: invalid value");
    } else {
      int i = 0;
      for (jsonr::Iter it(d["settings"]); it.next(); i++) {
        if ((i & 15) == 15) watchdog::feed();
        const long klen = it.key.strClean(a, sizeof(a));
        if (klen <= 0 || (size_t)klen >= sizeof(a) || !bkValidSettingKey(a)) {
          rep.bad++; rep.note("setting: invalid key"); continue;
        }
        if (!strcmp(a, "wifi.networks")) continue;   // the networks come with their passwords
        if (bkfile::writeOnly(a)) continue;   // write-only actions (such as lock.pin) are never restored
#if FEAT_KID_MODE
        if (!strcmp(a, "lock.kid.channel") && kidModeActive()) continue;
#endif
        // Allowlist: settings restore may only touch keys registered in SettingsCli on this device.
        if (!bkFmt(cmd, sizeof(cmd), "opts %s", a)) { fail(a); continue; }
        bkRun(cmd, r);
        if (strncmp(r, "> ", 2) != 0) { rep.bad++; rep.note("%.24s: %.44s", a, r); continue; }
        if (it.value.isArray()) {
          if (!bkOptsIsList(r)) { fail(a); continue; }
          bkSetList(a, it.value, rep);
          continue;
        }
        if (it.value.isString()) {
          const long vlen = it.value.strClean(b, sizeof(b));
          if (vlen < 0 || (size_t)vlen >= sizeof(b) || !bkCleanLine(b)) {
            fail(a); continue;
          }
          if (bkIsLegacyMarker(b)) continue;   // an older config.py's marker
        } else if (it.value.isFiniteNumber()) {
          const size_t tlen = it.value.textLen();
          if (tlen >= sizeof(b) || memchr(it.value.text(), 0, tlen) != nullptr) {
            fail(a); continue;
          }
          snprintf(b, sizeof(b), "%.*s", (int)tlen, it.value.text());
          if (!bkCleanLine(b)) { fail(a); continue; }
        } else {
          fail(a); continue;
        }
        if (!bkFmt(cmd, sizeof(cmd), "set %s %s", a, b)) fail(a);
        else putCmd(nullptr);
      }
    }
    next();
  }

  if (want(P_HOME)) {
    say(P_HOME);
    if (!d["home"].isObject() || !d["home"]["pages"].isArray()) {
      rep.bad++; rep.note("Home pages: invalid value");
    } else {
      int o = snprintf(cmd, sizeof(cmd), "set pages ");
      const int head = o;
      bool bad = false;
      for (jsonr::Iter it(d["home"]["pages"]); it.next(); ) {
        const long l = it.value.strClean(a, sizeof(a));
        if (l <= 0 || (size_t)l >= sizeof(a) || !bkCleanLine(a)) { bad = true; break; }
        const int add = (o > head ? 2 : 0) + (int)l;
        if (o + add >= (int)sizeof(cmd)) { bad = true; break; }
        o += snprintf(cmd + o, sizeof(cmd) - o, "%s%s", o > head ? ", " : "", a);
      }
      if (bad) fail("Home pages");
      else if (o > head) putCmd("Home pages");
    }
    next();
  }

  if (want(P_MESSAGES)) {
    say(P_MESSAGES);
    if (!d["messages"].isArray()) {
      rep.bad++; rep.note("messages: invalid value");
    } else {
      int i = 1;
      for (jsonr::Iter it(d["messages"]); it.next() && i <= 10; i++) {
        char label[12];
        snprintf(label, sizeof(label), "set msg.%d", i);
        const long l = it.value.strClean(a, sizeof(a));
        if (l < 0 || (size_t)l >= sizeof(a) || !bkCleanLine(a)) {
          fail(label);
          continue;
        }
        const bool fit = l > 0 ? bkFmt(cmd, sizeof(cmd), "set msg.%d %s", i, a)
                               : bkFmt(cmd, sizeof(cmd), "set msg.%d", i);
        if (!fit) fail(label);
        else putCmd(label);
      }
    }
    next();
  }

  if (want(P_MELODIES)) {
    say(P_MELODIES);
    if (!d["melodies"].isObject()) {
      rep.bad++; rep.note("melodies: invalid value");
    } else {
      for (int sl = 1; sl <= 2; sl++) {
        jsonr::Value m = d["melodies"][sl == 1 ? "1" : "2"];
        if (!m.ok()) continue;
        char label[16];
        snprintf(label, sizeof(label), "set melody.%d", sl);
        long bpm = 120;
        if (!m.isObject() || (m["bpm"].ok() && !m["bpm"].tryExactInt(bpm))) {
          fail(label);
          continue;
        }
        a[0] = '\0';
        if (m["notes"].ok()) {
          const long l = m["notes"].strClean(a, sizeof(a));
          if (l < 0 || (size_t)l >= sizeof(a) || !bkCleanLine(a)) {
            fail(label);
            continue;
          }
        }
        const bool fit = a[0] ? bkFmt(cmd, sizeof(cmd), "set melody.%d %ld %s", sl, bpm, a)
                              : bkFmt(cmd, sizeof(cmd), "set melody.%d %ld", sl, bpm);
        if (!fit) fail(label);
        else putCmd(label);
      }
    }
    next();
  }

  if (want(P_WAYPOINTS)) {
    say(P_WAYPOINTS);
    if (!d["waypoints"].isArray()) {
      rep.bad++; rep.note("waypoints: invalid value");
    } else {
      // Those not on the device yet (the same place, to a metre), after the last.
      int count = 0, cap = 0;
      if (bkGet("wpts", r, sizeof(r))) sscanf(r, "%d/%d", &count, &cap);
      int32_t* have_lat = _bk->lat;
      int32_t* have_lon = _bk->lon;
      int nh = 0;
      for (int i = 1; i <= count && nh < 64; i++) {
        snprintf(cmd, sizeof(cmd), "get wpt.%d", i);
        double la, lo;
        if (bkGet(cmd, r, sizeof(r)) && sscanf(r, "%lf,%lf", &la, &lo) == 2) {
          have_lat[nh] = (int32_t)lround(la * 1e6); have_lon[nh] = (int32_t)lround(lo * 1e6); nh++;
        }
      }
      int full = 0;
      for (jsonr::Iter it(d["waypoints"]); it.next(); ) {
        if (!it.value.isObject()) { rep.bad++; rep.note("waypoint: invalid value"); continue; }
        const double la = it.value["lat"].num(999), lo = it.value["lon"].num(999);
        if (!(la >= -90 && la <= 90 && lo >= -180 && lo <= 180)) { rep.bad++; rep.note("waypoint: invalid value"); continue; }
        if (it.value["name"].ok()) {
          if (it.value["name"].strClean(a, sizeof(a)) < 0) { rep.bad++; rep.note("waypoint: invalid name"); continue; }
        } else {
          a[0] = '\0';
        }
        const int32_t ila = (int32_t)lround(la * 1e6), ilo = (int32_t)lround(lo * 1e6);
        bool there = false;
        for (int i = 0; i < nh && !there; i++) there = labs(have_lat[i] - ila) <= 10 && labs(have_lon[i] - ilo) <= 10;
        if (there) continue;
        if (count >= cap) { full++; continue; }
        // Collapse ASCII whitespace and trim ends (matching config.py fit_label).
        size_t o = 0;
        bool sp = false;
        for (const char* c = a; *c; c++) {
          if (*c == ' ' || *c == '\n' || *c == '\r' || *c == '\t') { sp = o > 0; continue; }
          if (sp && o + 1 < sizeof(a)) a[o++] = ' ';
          sp = false;
          if (o + 1 < sizeof(a)) a[o++] = *c;
        }
        a[o] = '\0';
        size_t cut = textfit::cutAt(a, o, 11);   // WAYPOINT_LABEL's bytes (config.py fit_label)
        while (cut > 0 && a[cut - 1] == ' ') cut--;
        a[cut] = '\0';
        if (!a[0]) snprintf(a, sizeof(a), "WP%d", count + 1);
        if (!bkFmt(cmd, sizeof(cmd), "set wpt.%d %.6f,%.6f %s", count + 1, la, lo, a)) {
          fail("waypoint");
        } else if (putCmd("waypoint")) {
          count++;
          if (nh < 64) { have_lat[nh] = ila; have_lon[nh] = ilo; nh++; }
        }
      }
      if (full) { rep.bad++; rep.note("waypoints: %d didn't fit (the device holds %d)", full, cap); }
    }
    next();
  }

#if FEAT_ROUTES
  if (want(P_ROUTES)) {
    say(P_ROUTES);
    if (!d["routes"].isArray()) {
      rep.bad++; rep.note("routes: invalid value");
    } else {
      for (jsonr::Iter it(d["routes"]); it.next(); ) {
        if (!it.value.isObject()) { rep.bad++; rep.note("route: invalid value"); continue; }
        if (it.value["name"].ok()) {
          const long nl = it.value["name"].strClean(a, sizeof(a));
          if (nl < 0 || (size_t)nl >= sizeof(a) || !bkCleanLine(a)) { rep.bad++; rep.note("route: invalid name"); continue; }
        } else {
          a[0] = '\0';
        }
        long rflags = 0;
        if (it.value["flags"].ok() && !it.value["flags"].tryExactInt(rflags)) { rep.bad++; rep.note("route: invalid flags"); continue; }
        jsonr::Value pts = it.value["points"];
        if (!pts.isArray()) { rep.bad++; rep.note("route: invalid points"); continue; }
        const int n = pts.size();
        bool pts_ok = n >= 2 && n <= 65535;
        int vi = 0;
        for (jsonr::Iter p(pts); pts_ok && p.next(); vi++) {
          int32_t la = 0, lo = 0;
          int16_t ele = ROUTE_ELE_NONE;
          if (!bkParseRoutePt(p.value, la, lo, ele)) pts_ok = false;
          if ((vi & 255) == 255) watchdog::feed();
        }
        if (!pts_ok) { rep.bad++; rep.note("route: invalid points"); continue; }
        bool there = false;
        for (int sl = 0; sl < PlannedRoutes::SLOTS && !there; sl++) {
          RouteInfo ri;
          there = PlannedRoutes::info(sl, ri) && ri.count == n && !strncmp(ri.name, a, ROUTE_NAME_LEN - 1);
        }
        if (there) continue;   // a restore before this one put it there
        const int slot = PlannedRoutes::freeSlot();
        PlannedRoutes up;
        if (slot < 0 || !up.begin(slot, (uint16_t)n, (uint8_t)(rflags & 1), a)) {
          rep.bad++; rep.note("route %.20s: no room or no free slot", a);
          continue;
        }
        bool ok = true;
        int i = 0;
        for (jsonr::Iter p(pts); ok && p.next(); i++) {
          int32_t la = 0, lo = 0;
          int16_t ele = ROUTE_ELE_NONE;
          bkParseRoutePt(p.value, la, lo, ele);
          ok = up.add(la, lo, ele);
          if ((i & 255) == 255) watchdog::feed();
        }
        if (ok && up.finish()) { rep.ok++; rep.routes++; }
        else { up.abort(); rep.bad++; rep.note("route %.20s: couldn't be written", a); }
      }
    }
    next();
  }
#endif

  if (want(P_TRAILS)) {
    say(P_TRAILS);
    if (!d["trails"].isArray()) {
      rep.bad++; rep.note("trails: invalid value");
    } else {
      for (jsonr::Iter it(d["trails"]); it.next(); ) {
        if (!it.value.isObject() || !it.value["points"].isArray() ||
            (it.value["secs"].ok() && (!it.value["secs"].isFiniteNumber() || it.value["secs"].num(-1) < 0))) {
          rep.bad++; rep.note("trail: invalid value"); continue;
        }
        jsonr::Value pts = it.value["points"];
        const uint32_t n = (uint32_t)pts.size();
        if (!n) continue;
        bool pts_ok = true;
        TrailPoint first;
        memset(&first, 0, sizeof(first));
        uint32_t vi = 0;
        for (jsonr::Iter p(pts); pts_ok && p.next(); vi++) {
          TrailPoint tp;
          if (!bkParseTrailPt(p.value, tp)) pts_ok = false;
          else if (vi == 0) first = tp;
          if ((vi & 255) == 255) watchdog::feed();
        }
        if (!pts_ok) { rep.bad++; rep.note("trail: invalid points"); continue; }
        bool there = false;   // a restore before this one put it there
        SavedTrails::Info in;
        for (int sl = 0; sl < SavedTrails::SLOTS && !there; sl++)
          there = SavedTrails::info(sl, in) && in.count == n && SavedTrails::same(in.first, first);
        if (there) continue;
        SavedTrails::Upload& up = SavedTrails::uploading();
        const uint32_t secs = it.value["secs"].u32();
        const uint32_t dur_ms = secs > (0xFFFFFFFFUL / 1000UL) ? 0xFFFFFFFFUL : secs * 1000UL;
        const SavedTrails::Result res = up.begin(n, dur_ms);
        if (res != SavedTrails::OK) {
          rep.bad++;
          rep.note(res == SavedTrails::FULL ? "a trail: the device holds two already" : "a trail: no room or too long");
          continue;
        }
        bool ok = true;
        uint32_t i = 0;
        for (jsonr::Iter p(pts); ok && p.next(); i++) {
          TrailPoint tp;
          bkParseTrailPt(p.value, tp);
          ok = up.add(tp);
          if ((i & 255) == 255) watchdog::feed();
        }
        if (ok && up.finish()) rep.ok++;
        else { up.abort(); rep.bad++; rep.note("a trail: couldn't be written"); }
      }
    }
    next();
  }

  if (want(P_WIFI)) {
    say(P_WIFI);
    if (!d["wifi"].isArray()) {
      rep.bad++; rep.note("WiFi: invalid value");
    } else {
      for (jsonr::Iter it(d["wifi"]); it.next(); ) {
        if (!it.value.isObject()) { rep.bad++; rep.note("WiFi: invalid value"); continue; }
        const long sl = it.value["ssid"].strClean(a, sizeof(a));
        long pl = 0;
        b[0] = '\0';
        if (it.value["pass"].ok()) pl = it.value["pass"].strClean(b, sizeof(b));
        if (sl <= 0 || sl > 32 || (size_t)sl >= sizeof(a) || pl < 0 || pl > 64 || (size_t)pl >= sizeof(b) || !bkCleanLine(a) || !bkCleanLine(b)) {
          bkScrub(b, sizeof(b));
          rep.bad++; rep.note("WiFi: invalid value");
          continue;
        }
        char ssid[namelist::MAX_ESCAPED];
        namelist::escape(ssid, sizeof(ssid), a);
        char label[48];
        textfit::fmt(label, sizeof(label), "WiFi %.36s", a);
        if (!bkFmt(cmd, sizeof(cmd), "set wifi.add %s,%s", ssid, b)) fail(label);
        else putCmd(label);
        bkScrub(b, sizeof(b));
      }
    }
    next();
  }

  if (want(P_BATTERY)) {
    say(P_BATTERY);
    if (!d["battery"].isObject()) {
      rep.bad++; rep.note("battery curve: invalid value");
    } else {
      const long l = d["battery"]["curve"].strClean(a, sizeof(a));
      if (l <= 0 || (size_t)l >= sizeof(a) || !bkCleanLine(a)) {
        fail("battery curve");
      } else if (!bkFmt(cmd, sizeof(cmd), "set batt.curve %s", a)) {
        fail("battery curve");
      } else {
        putCmd("battery curve");
      }
    }
    next();
  }

  if (want(P_ROOMS)) {
    say(P_ROOMS);
    if (!d["rooms"].isArray()) {
      rep.bad++; rep.note("room password: invalid value");
    } else {
      for (jsonr::Iter it(d["rooms"]); it.next(); ) {
        if (!it.value.isObject()) { rep.bad++; rep.note("room password: invalid value"); continue; }
        const long kl = it.value["key"].strClean(a, sizeof(a));
        const long pl = it.value["pass"].strClean(b, sizeof(b));
        if (kl < 8 || kl > 64 || (kl & 1) || (size_t)kl >= sizeof(a) ||
            strspn(a, "0123456789abcdefABCDEF") != (size_t)kl ||
            pl < 0 || (size_t)pl >= sizeof(b) || !bkCleanLine(a) || !bkCleanLine(b)) {
          bkScrub(b, sizeof(b));
          rep.bad++; rep.note("room password: invalid value");
          continue;
        }
        if (!bkFmt(cmd, sizeof(cmd), "set room.pw %.8s,%s", a, b)) fail("room password");
        else putCmd("room password");
        bkScrub(b, sizeof(b));
      }
    }
    next();
  }

  longtask::say(TRN("Saving"));
  bkRun("batch off", r);
  bkScrub(cmd, sizeof(cmd));
  bkScrub(r, sizeof(r));
  bkScrub(a, sizeof(a));
  bkScrub(b, sizeof(b));
  next();
}

#endif  // FEAT_SD_BACKUP
