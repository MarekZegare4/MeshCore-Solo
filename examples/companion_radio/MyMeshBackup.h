#pragma once
// MyMesh: the whole device as the configurator's backup, on the device
// itself (the L2's Settings > Backup, to and from its SD card). The same
// parts in the same JSON as meshcore-solo-site configure.js "Backup" and
// tools/config.py export / import, so a file goes either way; the file's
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
#include <stdlib.h>
#include <time.h>

namespace {
static const int BK_REPLY = MAX_FRAME_SIZE - 1;   // what a tool's CMD_RUN_CLI_COMMAND reply holds
static const size_t BK_LIST = 2048;               // one list's names (scopes, a bot's commands, WiFi networks)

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
  char* have = _bk->have;
  char* wanted = _bk->wanted;
  int nw = 0;
  size_t o = 0;
  for (jsonr::Iter it(want); it.next(); ) {
    char name[64];
    if (it.value.str(name, sizeof(name)) <= 0) continue;
    if (!strcmp(name, "...")) { rep.bad++; rep.note("%.24s: cut short in the file", key); return; }
    const size_t l = strlen(name);
    if (o + l + 1 > BK_LIST) break;
    memcpy(wanted + o, name, l + 1);
    o += l + 1;
    nw++;
  }
  const int nh = bkList(key, have, BK_LIST);
  if (nh < 0) { rep.bad++; rep.note("%.24s: not on this device", key); return; }
  auto in = [](const char* name, const char* list, int n) {
    for (const char* p = list; n-- > 0; p = bkNextName(p)) if (!strcasecmp(p, name)) return true;
    return false;
  };
  bool all = true;
  for (int pass = 0; pass < 2; pass++) {   // the extra ones off, then the missing ones on
    const char* p = pass ? wanted : have;
    const int count = pass ? nw : nh;
    char cmd[256];
    const int head = snprintf(cmd, sizeof(cmd), "set %s %c", key, pass ? '+' : '-');
    int at = head;
    auto send = [&]() {
      if (at == head) return;
      char r[BK_REPLY + 1];
      bkRun(cmd, r);
      if (strncmp(r, "OK", 2) && strncmp(r, "> ", 2)) { all = false; rep.note("%.24s: %.44s", key, r); }
      at = head;
    };
    for (int i = 0; i < count; i++, p = bkNextName(p)) {
      if (pass ? in(p, have, nh) : in(p, wanted, nw)) continue;
      char esc[namelist::MAX_ESCAPED];
      const int el = namelist::escape(esc, sizeof(esc), p);
      if (at > head && at + 1 + el > head + 120) send();
      at += snprintf(cmd + at, sizeof(cmd) - at, "%s%s", at > head ? "," : "", esc);
    }
    send();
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
  for (int pg = 1; pg < 20; pg++) {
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
    memset(key, 0, sizeof(key));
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
    bool any = ch.name[0] != '\0';
    for (size_t k = 0; !any && k < 16; k++) any = ch.channel.secret[k] != 0;
    if (!any) continue;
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
    memset(pw, 0, sizeof(pw));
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
                 (int)p.alt_m, p.flags & TRAIL_FLAG_SEG_START);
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
    memset(key, 0, sizeof(key));
    next();
  }

  if (want(P_IDENTITY)) {
    say(P_IDENTITY);
    jsonr::Value id = d["identity"];
    if (id["name"].str(a, sizeof(a)) > 0) { snprintf(cmd, sizeof(cmd), "set name %s", a); bkPut(cmd, "name", rep); }
    if (id["pin"].str(a, sizeof(a)) > 0) { snprintf(cmd, sizeof(cmd), "set pin %s", a); bkPut(cmd, "set pin", rep); }
    jsonr::Value tz = id["tz"];
    if (tz.isNumber()) {
      snprintf(cmd, sizeof(cmd), "set tz.offset %.*s", (int)tz.textLen(), tz.text());
      bkPut(cmd, nullptr, rep);
    }
    if (id["ble"].isString()) { id["ble"].str(a, sizeof(a)); snprintf(cmd, sizeof(cmd), a[0] ? "set ble.name %s" : "set ble.name", a); bkPut(cmd, "Bluetooth name", rep); }
    for (const char* k : { "lat", "lon" })
      if (id[k].isNumber()) { snprintf(cmd, sizeof(cmd), "set %s %.*s", k, (int)id[k].textLen(), id[k].text()); bkPut(cmd, nullptr, rep); }
    // The battery reading's scale is the board's: not onto another kind.
    d["device"]["board"].str(b, sizeof(b));
    if (id["adc"].isNumber() && !strcmp(b, board.getManufacturerName()) && bkGet("get adc.multiplier", r, sizeof(r)) &&
        fabs(atof(r) - id["adc"].num(0)) > 0.0005) {
      snprintf(cmd, sizeof(cmd), "set adc.multiplier %.*s", (int)id["adc"].textLen(), id["adc"].text());
      bkPut(cmd, nullptr, rep);
    }
    next();
  }

  if (want(P_RADIO)) {
    say(P_RADIO);
    jsonr::Value rv = d["radio"];
    jsonr::Value f = rv["freq"], bw = rv["bw"];
    if (f.isNumber() && bw.isNumber()) {
      snprintf(cmd, sizeof(cmd), "set radio %.*s,%.*s,%ld,%ld", (int)f.textLen(), f.text(), (int)bw.textLen(), bw.text(),
               rv["sf"].i32(), rv["cr"].i32());
      bkPut(cmd, "radio", rep);
    }
    if (rv["tx"].isNumber()) { snprintf(cmd, sizeof(cmd), "set tx %ld", rv["tx"].i32()); bkPut(cmd, nullptr, rep); }
    for (const auto& x : RADIO_REST)
      if (rv[x[0]].isNumber()) { snprintf(cmd, sizeof(cmd), "set %s %.*s", x[1], (int)rv[x[0]].textLen(), rv[x[0]].text()); bkPut(cmd, nullptr, rep); }
    next();
  }

  if (want(P_CHANNELS)) {
    say(P_CHANNELS);
    for (jsonr::Iter it(d["channels"]); it.next(); ) {
      const long idx = it.value["idx"].i32(-1);
      ChannelDetails ch;
      memset(&ch, 0, sizeof(ch));
      it.value["name"].str(ch.name, sizeof(ch.name));
      if (idx < 0 || bkUnhex(it.value["secret"], ch.channel.secret, 16) < 0) { rep.bad++; rep.note("channel: damaged in the file"); continue; }
      if (idx < MAX_GROUP_CHANNELS && setChannelLocal((uint8_t)idx, ch)) rep.ok++;
      else { rep.bad++; rep.note("channel %ld %.20s: no such slot here", idx + 1, ch.name); }
    }
    next();
  }

  if (want(P_CONTACTS)) {
    say(P_CONTACTS);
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
    next();
  }

  if (want(P_SCOPES)) {
    say(P_SCOPES);
    jsonr::Value sc = d["scopes"];
    bkSetList("scopes", sc["list"], rep);
    if (sc["default"].str(a, sizeof(a)) > 0) { snprintf(cmd, sizeof(cmd), "set scope.default %s", a); bkPut(cmd, nullptr, rep); }
    for (jsonr::Iter it(sc["channels"]); it.next(); ) {
      if (it.key.str(a, sizeof(a)) <= 0 || it.value.str(b, sizeof(b)) < 0) continue;
      snprintf(cmd, sizeof(cmd), "set scope.ch.%s %s", a, b);
      bkPut(cmd, nullptr, rep);
    }
    next();
  }

  if (want(P_SETTINGS)) {
    say(P_SETTINGS);
    int i = 0;
    for (jsonr::Iter it(d["settings"]); it.next(); i++) {
      if (it.key.str(a, sizeof(a)) <= 0 || !strcmp(a, "wifi.networks")) continue;   // the networks come with their passwords
      if (writeOnly(a)) continue;   // an older file's empty lock.pin would take the screen lock off
      if (it.value.isArray()) { bkSetList(a, it.value, rep); continue; }
      if (it.value.isString()) {
        it.value.str(b, sizeof(b));
        if (b[0] == '#' && (!strncmp(b, "#text", 5) || !strncmp(b, "#list", 5) || !strncmp(b, "#pick", 5))) continue;   // an older config.py's marker
      } else {
        snprintf(b, sizeof(b), "%.*s", (int)it.value.textLen(), it.value.text());
      }
      snprintf(cmd, sizeof(cmd), "set %s %s", a, b);
      bkPut(cmd, nullptr, rep);
      if ((i & 15) == 15) watchdog::feed();
    }
    next();
  }

  if (want(P_HOME)) {
    say(P_HOME);
    int o = snprintf(cmd, sizeof(cmd), "set pages ");
    const int head = o;
    for (jsonr::Iter it(d["home"]["pages"]); it.next(); )
      if (it.value.str(a, sizeof(a)) > 0 && o < (int)sizeof(cmd) - 2)
        o += snprintf(cmd + o, sizeof(cmd) - o, "%s%s", o > head ? ", " : "", a);
    if (o > head) bkPut(cmd, "Home pages", rep);
    next();
  }

  if (want(P_MESSAGES)) {
    say(P_MESSAGES);
    int i = 1;
    for (jsonr::Iter it(d["messages"]); it.next() && i <= 10; i++) {
      it.value.str(a, sizeof(a));
      if (a[0]) snprintf(cmd, sizeof(cmd), "set msg.%d %s", i, a);
      else snprintf(cmd, sizeof(cmd), "set msg.%d", i);
      char label[12];
      snprintf(label, sizeof(label), "set msg.%d", i);
      bkPut(cmd, label, rep);
    }
    next();
  }

  if (want(P_MELODIES)) {
    say(P_MELODIES);
    for (int sl = 1; sl <= 2; sl++) {
      jsonr::Value m = d["melodies"][sl == 1 ? "1" : "2"];
      if (!m.isObject()) continue;
      m["notes"].str(a, sizeof(a));
      snprintf(cmd, sizeof(cmd), a[0] ? "set melody.%d %ld %s" : "set melody.%d %ld", sl, m["bpm"].i32(120), a);
      char label[16];
      snprintf(label, sizeof(label), "set melody.%d", sl);
      bkPut(cmd, label, rep);
    }
    next();
  }

  if (want(P_WAYPOINTS)) {
    say(P_WAYPOINTS);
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
      const double la = it.value["lat"].num(999), lo = it.value["lon"].num(999);
      if (la > 90 || la < -90 || lo > 180 || lo < -180) continue;
      const int32_t ila = (int32_t)lround(la * 1e6), ilo = (int32_t)lround(lo * 1e6);
      bool there = false;
      for (int i = 0; i < nh && !there; i++) there = labs(have_lat[i] - ila) <= 10 && labs(have_lon[i] - ilo) <= 10;
      if (there) continue;
      if (count >= cap) { full++; continue; }
      it.value["name"].str(a, sizeof(a));
      for (char* c = a; *c; c++) if (*c == '\n' || *c == '\r' || *c == '\t') *c = ' ';
      a[textfit::cutAt(a, strlen(a), 11)] = '\0';   // WAYPOINT_LABEL's bytes (config.py fit_label)
      if (!a[0]) snprintf(a, sizeof(a), "WP%d", count + 1);
      snprintf(cmd, sizeof(cmd), "set wpt.%d %.6f,%.6f %s", count + 1, la, lo, a);
      if (bkPut(cmd, "waypoint", rep)) {
        count++;
        if (nh < 64) { have_lat[nh] = ila; have_lon[nh] = ilo; nh++; }
      }
    }
    if (full) { rep.bad++; rep.note("waypoints: %d didn't fit (the device holds %d)", full, cap); }
    next();
  }

#if FEAT_ROUTES
  if (want(P_ROUTES)) {
    say(P_ROUTES);
    for (jsonr::Iter it(d["routes"]); it.next(); ) {
      it.value["name"].str(a, sizeof(a));
      jsonr::Value pts = it.value["points"];
      const int n = pts.size();
      bool there = false;
      for (int sl = 0; sl < PlannedRoutes::SLOTS && !there; sl++) {
        RouteInfo ri;
        there = PlannedRoutes::info(sl, ri) && ri.count == n && !strncmp(ri.name, a, ROUTE_NAME_LEN - 1);
      }
      if (there) continue;   // a restore before this one put it there
      const int slot = PlannedRoutes::freeSlot();
      PlannedRoutes up;
      if (n < 2 || slot < 0 || !up.begin(slot, (uint16_t)n, (uint8_t)(it.value["flags"].i32(0) & 1), a)) {
        rep.bad++; rep.note("route %.20s: no room or no free slot", a);
        continue;
      }
      bool ok = true;
      int i = 0;
      for (jsonr::Iter p(pts); ok && p.next(); i++) {
        ok = up.add((int32_t)p.value.at(0).i32(), (int32_t)p.value.at(1).i32(), (int16_t)p.value.at(2).i32(ROUTE_ELE_NONE));
        if ((i & 255) == 255) watchdog::feed();
      }
      if (ok && up.finish()) { rep.ok++; rep.routes++; }
      else { up.abort(); rep.bad++; rep.note("route %.20s: couldn't be written", a); }
    }
    next();
  }
#endif

  if (want(P_TRAILS)) {
    say(P_TRAILS);
    for (jsonr::Iter it(d["trails"]); it.next(); ) {
      jsonr::Value pts = it.value["points"];
      const uint32_t n = (uint32_t)pts.size();
      if (!n) continue;
      auto point = [](const jsonr::Value& v) {
        TrailPoint p;
        memset(&p, 0, sizeof(p));
        p.lat_1e6 = (int32_t)v.at(0).i32(); p.lon_1e6 = (int32_t)v.at(1).i32(); p.ts = (uint32_t)v.at(2).num();
        p.alt_m = (int16_t)v.at(3).i32(TRAIL_ALT_NONE);
        p.flags = (uint8_t)(v.at(4).i32(0) & TRAIL_FLAG_SEG_START);
        return p;
      };
      const TrailPoint first = point(pts.at(0));
      bool there = false;   // a restore before this one put it there
      SavedTrails::Info in;
      for (int sl = 0; sl < SavedTrails::SLOTS && !there; sl++)
        there = SavedTrails::info(sl, in) && in.count == n && SavedTrails::same(in.first, first);
      if (there) continue;
      SavedTrails::Upload& up = SavedTrails::uploading();
      const SavedTrails::Result res = up.begin(n, (uint32_t)it.value["secs"].num() * 1000UL);
      if (res != SavedTrails::OK) {
        rep.bad++;
        rep.note(res == SavedTrails::FULL ? "a trail: the device holds two already" : "a trail: no room or too long");
        continue;
      }
      bool ok = true;
      uint32_t i = 0;
      for (jsonr::Iter p(pts); ok && p.next(); i++) {
        ok = up.add(point(p.value));
        if ((i & 255) == 255) watchdog::feed();
      }
      if (ok && up.finish()) rep.ok++;
      else { up.abort(); rep.bad++; rep.note("a trail: couldn't be written"); }
    }
    next();
  }

  if (want(P_WIFI)) {
    say(P_WIFI);
    for (jsonr::Iter it(d["wifi"]); it.next(); ) {
      it.value["ssid"].str(a, sizeof(a));
      it.value["pass"].str(b, sizeof(b));
      char ssid[namelist::MAX_ESCAPED];
      namelist::escape(ssid, sizeof(ssid), a);
      snprintf(cmd, sizeof(cmd), "set wifi.add %s,%s", ssid, b);
      char label[48];
      textfit::fmt(label, sizeof(label), "WiFi %.36s", a);
      bkPut(cmd, label, rep);
    }
    next();
  }

  if (want(P_BATTERY)) {
    say(P_BATTERY);
    d["battery"]["curve"].str(a, sizeof(a));
    snprintf(cmd, sizeof(cmd), "set batt.curve %s", a);
    bkPut(cmd, "battery curve", rep);
    next();
  }

  if (want(P_ROOMS)) {
    say(P_ROOMS);
    for (jsonr::Iter it(d["rooms"]); it.next(); ) {
      it.value["key"].str(a, sizeof(a));
      it.value["pass"].str(b, sizeof(b));
      snprintf(cmd, sizeof(cmd), "set room.pw %.8s,%s", a, b);
      bkPut(cmd, "room password", rep);
    }
    next();
  }

  longtask::say(TRN("Saving"));
  bkRun("batch off", r);
  next();
}

#endif  // FEAT_SD_BACKUP
