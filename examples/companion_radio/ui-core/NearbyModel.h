#pragma once
// Nearby-nodes list model, shared by every frontend's Nearby screen: builds one
// list of entries from two sources and applies the type filter and sort.
//   SRC_STORED -- contacts, with live [LOC] shares overlaid (fresher position,
//                 plus senders who aren't contacts) and the adverts heard
//                 lately from nodes not added (auto-add off, the hop limit, a
//                 full table): whole key, type and position, so Add works
//   SRC_SCAN   -- NODE_DISCOVER_REQ results (RSSI / SNR), strongest first
// Selection, scrolling and actions stay in the frontend. Each screen owns its
// model (ui-new inherits it, so the entry array lives with the screen as
// before) and binds it to the Core for own position and live shares.
//
// Header-only; include after UiCore.h (needs the_mesh, rtc_clock, geo::).

#include "../TextFit.h"
#include "../GeoUtils.h"
#include "NameSearch.h"
#include <algorithm>
#ifndef PSRAM_BSS   // ui-lvgl/UITask.h
#define PSRAM_BSS
#endif

class NearbyModel {
public:
  enum Filter : uint8_t { F_ALL, F_FAV, F_COMP, F_RPT, F_ROOM, F_SNSR, F_COUNT };
  enum Sort : uint8_t { SORT_DIST, SORT_TIME, SORT_NAME, SORT_HOPS, SORT_COUNT };
  enum Source : uint8_t { SRC_STORED, SRC_SCAN };

  struct Entry {
    char     name[32];
    uint8_t  type;
    uint8_t  pub_key[PUB_KEY_SIZE];
    // has_key: the full 32-byte pubkey is present -- what Ping and the base64
    // key view need. has_prefix: at least the leading FAVOURITE_PREFIX_LEN
    // bytes are, which is all an identity-keyed reference needs (a Locator
    // person target). Every has_key row also has_prefix; the reverse doesn't
    // hold -- a [LOC] share and a heard advert carry a prefix and nothing more.
    bool     has_key;
    bool     has_prefix;
    // stored-source fields
    int32_t  lat_e6, lon_e6;
    float    dist_km;        // -1 = unknown (no own fix or no node position)
    float    rank_km;        // from the rank origin (setRankOrigin), else dist_km: who makes a full list
    uint32_t lastmod;
    int      contact_idx;    // raw contact-table index, -1 = not a contact
    // scan-source fields
    int8_t   rssi, snr_x4, remote_snr_x4;
    bool     is_known;
    // live-track ([LOC] share) overlay: this row's position/age came from a
    // shared-location message. live_verified: a DM (pubkey) share, not a
    // channel (name, best-effort) one.
    bool     is_live;
    bool     live_verified;
    bool     is_sos;         // the live position came with an SOS (LiveTrackStore::Entry::sos)
    // Favourite (ContactInfo::flags bit 0) -- only a contact carries it.
    bool     fav;
    // The hops its last advert came over (MyMesh::advertHops(), heard since
    // the start), -1 unknown. Not the route we send by (out_path_len).
    int8_t   hops;
    // How far it is in hops, for the list: its advert's, or with none heard,
    // the route we have to it; -1 unknown.
    int8_t   away;
  };

#ifndef NEARBY_MAX
#define NEARBY_MAX 32   // the L2 has room for every contact (-D NEARBY_MAX=400)
#endif
  static const int MAX_NEARBY = NEARBY_MAX;

  static const char* const* filterLabels() {
    static const char* const L[F_COUNT] = { TRN("All"), TRN("Fav"), TRN("Comp"), TRN("Rpt"), TRN("Room"), TRN("Snsr") };
    return L;
  }
  static const char* filterLabel(uint8_t f) { return f < F_COUNT ? filterLabels()[f] : ""; }

  static const char* typeName(uint8_t t) {
    switch (t) {
      case ADV_TYPE_CHAT:     return TRN("Companion");
      case ADV_TYPE_REPEATER: return TRN("Repeater");
      case ADV_TYPE_ROOM:     return TRN("Room");
      case ADV_TYPE_SENSOR:   return TRN("Sensor");
      default:                return TRN("Unknown");
    }
  }

  void bindModel(UiCore* core, NodePrefs* prefs) { _core = core; _prefs = prefs; }

  int          count() const          { return _count; }
  const Entry& at(int i) const        { return _entries[i]; }
  Source       source() const         { return _source; }
  uint8_t      filter() const         { return _filter; }
  uint8_t      sortMode() const       { return _sort; }
  bool         ownPosition(int32_t& lat, int32_t& lon) const { lat = _own_lat; lon = _own_lon; return _own_gps; }
  void setSource(Source s)            { _source = s; }
  void setFilter(uint8_t f)           { _filter = f < F_COUNT ? f : uint8_t(F_ALL); }
  void setSortMode(uint8_t s)         { _sort = s < SORT_COUNT ? s : uint8_t(SORT_DIST); }
  // Fewer rows than there's room for (the L2's map: its dots).
  void setLimit(int n)                { _limit = n < MAX_NEARBY ? n : MAX_NEARBY; }
  // Only the names with this in them (NameSearch.h; the caller's own buffer,
  // read at each refresh), nullptr or "": all. Not for a scan's answers.
  void setSearch(const char* text)    { _search = text; }
  // A full list keeps the rows nearest this point instead (the L2's map: the
  // middle of the view, wherever it was moved to); cleared, it's the list's order.
  void setRankOrigin(int32_t lat_e6, int32_t lon_e6) { _rank_set = true; _rank_lat = lat_e6; _rank_lon = lon_e6; }
  void clearRankOrigin()              { _rank_set = false; }

  bool typeMatchesFilter(uint8_t type, uint8_t flags, bool have_flags) const {
    switch (_filter) {
      case F_FAV:  return have_flags && (flags & 0x01);
      case F_COMP: return type == ADV_TYPE_CHAT;
      case F_RPT:  return type == ADV_TYPE_REPEATER;
      case F_ROOM: return type == ADV_TYPE_ROOM;
      case F_SNSR: return type == ADV_TYPE_SENSOR;
      case F_ALL:
      default:     return true;
    }
  }

  // ── data refresh ──────────────────────────────────────────────────────────
  void refreshStored() {
    _count = 0;
    _own_lat = _own_lon = 0;
    _own_gps = _core && _core->course.currentLocation(_own_lat, _own_lon);

    int nc = the_mesh.getNumContacts();
    // More contacts than rows: the rows go to the best by the list's own order
    // (favourites, then the nearest, the latest ...), not the first in the table.
    // Taking the first, a trip to another town showed none of its nodes: the
    // table's head was the contacts made at home.
    for (int i = 0; i < nc; i++) {
      ContactInfo ci;
      // getContactByIdx() indexes the RAW contact table, whose first
      // MAX_ANON_CONTACTS slots are reserved for anon-request bookkeeping
      // (see BaseChatMesh::resetContacts()/ContactsIterator) -- getNumContacts()
      // already excludes them from the count, so real contact 0 lives at raw
      // index MAX_ANON_CONTACTS, not 0. Reading from 0 pulled those reserved
      // (blank, type=ADV_TYPE_NONE) slots into the list as bogus "Unknown"
      // rows, and silently dropped the same number of real contacts off the end.
      if (!the_mesh.getContactByIdx(i + MAX_ANON_CONTACTS, ci)) continue;
      if (!typeMatchesFilter(ci.type, ci.flags, true) || !namesearch::matches(ci.name, _search)) continue;

      Entry c;
      c.fav = (ci.flags & 0x01) != 0;
      c.lastmod = ci.lastmod;
      c.dist_km = (_own_gps && (ci.gps_lat != 0 || ci.gps_lon != 0))
                    ? geo::haversineKm(_own_lat, _own_lon, ci.gps_lat, ci.gps_lon) : -1.0f;
      c.rank_km = rankKm(ci.gps_lat, ci.gps_lon, c.dist_km);
      c.hops = (int8_t)the_mesh.advertHops(ci.id.pub_key);
      c.away = awayOf(c.hops, ci);
      textfit::copy(c.name, sizeof(c.name), ci.name);
      Entry* slot = slotFor(c, false);
      if (!slot) continue;
      Entry& e = *slot;
      memcpy(e.name, c.name, sizeof(e.name));
      memcpy(e.pub_key, ci.id.pub_key, PUB_KEY_SIZE);
      e.has_key = true;
      e.has_prefix = true;
      e.lat_e6  = ci.gps_lat;
      e.lon_e6  = ci.gps_lon;
      e.dist_km = c.dist_km;
      e.rank_km = c.rank_km;
      e.type        = ci.type;
      e.fav         = c.fav;
      e.contact_idx = i + MAX_ANON_CONTACTS;   // raw index -- other lookups re-key off this directly
      e.lastmod     = ci.lastmod;
      e.is_known    = true;
      e.is_live     = false;
      e.live_verified = false;
      e.is_sos      = false;
      e.hops        = c.hops;
      e.away        = c.away;
    }

    mergeLiveTrack();
    mergeRecentlyHeard();
    sortStored();
  }

  void refreshScan() {
    static PSRAM_BSS DiscoverResult dr[DISCOVER_RESULTS_MAX];  // scratch -- refresh isn't reentrant
    int n = the_mesh.getDiscoverResults(dr, DISCOVER_RESULTS_MAX);
    _count = 0;
    for (int i = 0; i < n && _count < MAX_NEARBY; i++) {
      if (!typeMatchesFilter(dr[i].type, 0, false)) continue;
      Entry& e = _entries[_count++];
      textfit::copy(e.name, sizeof(e.name), dr[i].name);
      e.type          = dr[i].type;
      memcpy(e.pub_key, dr[i].pub_key, PUB_KEY_SIZE);
      e.has_key       = true;
      e.has_prefix    = true;
      e.rssi          = dr[i].rssi;
      e.snr_x4        = dr[i].snr_x4;
      e.remote_snr_x4 = dr[i].remote_snr_x4;
      e.is_known      = dr[i].is_known;
      e.fav           = false;
      e.lat_e6 = e.lon_e6 = 0;
      e.dist_km = -1.0f;
      e.lastmod = 0;
      e.contact_idx = -1;
      e.is_live = false;
      e.live_verified = false;
      e.is_sos = false;
      e.hops = e.away = e.has_key ? (int8_t)the_mesh.advertHops(e.pub_key) : (int8_t)-1;
    }
    // strongest first
    for (int i = 0; i < _count - 1; i++) {
      int best = i;
      for (int j = i + 1; j < _count; j++)
        if (_entries[j].rssi > _entries[best].rssi) best = j;
      if (best != i) { Entry tmp = _entries[i]; _entries[i] = _entries[best]; _entries[best] = tmp; }
    }
  }

  void refreshModel() { if (_source == SRC_SCAN) refreshScan(); else refreshStored(); }

  // Index of the contact row with this public key, or of the non-contact live
  // row named `name` -- how a screen keeps its selection across a rebuild. By
  // key, not by contact index: deleting a contact shifts the table down.
  int findContact(const uint8_t* pub_key) const {
    for (int i = 0; i < _count; i++)
      if (_entries[i].contact_idx >= 0 && memcmp(_entries[i].pub_key, pub_key, PUB_KEY_SIZE) == 0) return i;
    return -1;
  }
  int findLiveByName(const char* name) const {
    for (int i = 0; i < _count; i++)
      if (_entries[i].is_live && strncmp(_entries[i].name, name, sizeof(_entries[i].name) - 1) == 0) return i;
    return -1;
  }

protected:
  UiCore*    _core = nullptr;
  NodePrefs* _prefs = nullptr;

  Entry   _entries[MAX_NEARBY];
  int     _count = 0, _limit = MAX_NEARBY;
  int32_t _own_lat = 0, _own_lon = 0;
  bool    _own_gps = false;

  Source  _source = SRC_STORED;
  uint8_t _filter = F_ALL;
  uint8_t _sort = SORT_DIST;
  const char* _search = nullptr;
  bool    _rank_set = false;
  int32_t _rank_lat = 0, _rank_lon = 0;

  // Overlay live [LOC] shares onto the stored list: refresh a matching contact
  // with the fresher shared position, and append senders who aren't contacts so
  // a group sharing on a channel still shows up. DM shares match by pubkey
  // prefix (verified); channel shares match by name (best-effort).
  void mergeLiveTrack() {
    if (!_core) return;
    LiveTrackStore& lt = _core->live_share.track();
    uint32_t now = rtc_clock.getCurrentTime();
    for (int i = 0; i < LiveTrackStore::CAPACITY; i++) {
      if (!lt.isActive(i, now)) continue;
      const LiveTrackStore::Entry& s = lt.slotAt(i);

      int m = -1;
      for (int j = 0; j < _count; j++) {
        if (s.verified && _entries[j].has_key
            && memcmp(_entries[j].pub_key, s.key, LiveTrackStore::KEY_LEN) == 0) { m = j; break; }
        if (!s.verified && strncmp(_entries[j].name, s.name, sizeof(_entries[j].name) - 1) == 0) { m = j; break; }
      }

      if (m >= 0) {
        Entry& e = _entries[m];
        // A [LOC] share is an explicit "here I am now", so it defines the pin and
        // the distance (used for proximity sorting). Recency for the time sort is
        // the most recent of the advert and the share.
        e.lat_e6  = s.lat_1e6;
        e.lon_e6  = s.lon_1e6;
        e.dist_km = _own_gps ? geo::haversineKm(_own_lat, _own_lon, s.lat_1e6, s.lon_1e6) : -1.0f;
        e.rank_km = rankKm(s.lat_1e6, s.lon_1e6, e.dist_km);
        if (s.ts > e.lastmod) e.lastmod = s.ts;
        e.is_live       = true;
        e.live_verified = s.verified;
        e.is_sos        = s.sos;
        continue;
      }
      // Not in the list: a contact a full list left out, or no contact at all
      // (treated as a companion, the only node type that shares position, so
      // the type filter still applies). Always listed: a full list gives up
      // its last row that isn't live.
      ContactInfo ci;
      const int idx = contactOf(s, ci);
      if (!namesearch::matches(s.name, _search)) continue;
      if (typeMatchesFilter(idx >= 0 ? ci.type : ADV_TYPE_CHAT, idx >= 0 ? ci.flags : 0, idx >= 0)) {
        Entry* slot = slotFor(Entry(), true);
        if (!slot) continue;
        Entry& e = *slot;
        memset(&e, 0, sizeof(e));
        textfit::copy(e.name, sizeof(e.name), s.name);
        // Only a key *prefix* is kept for shares, so Ping and the key view stay
        // unavailable for a non-contact live entry; Navigate / waypoint work off
        // lat/lon. A DM share's prefix is real (a Locator person target); a
        // channel share is matched by name and carries no identity at all.
        e.has_key       = false;
        e.has_prefix    = s.verified;
        if (s.verified) memcpy(e.pub_key, s.key, LiveTrackStore::KEY_LEN);
        e.type          = ADV_TYPE_CHAT;
        e.lat_e6        = s.lat_1e6;
        e.lon_e6        = s.lon_1e6;
        e.dist_km       = _own_gps ? geo::haversineKm(_own_lat, _own_lon, s.lat_1e6, s.lon_1e6) : -1.0f;
        e.rank_km       = rankKm(s.lat_1e6, s.lon_1e6, e.dist_km);
        e.lastmod       = s.ts;
        e.hops          = e.away = -1;
        e.contact_idx   = -1;
        e.is_known      = false;
        e.is_live       = true;
        e.live_verified = s.verified;
        e.is_sos        = s.sos;
        if (idx >= 0) {
          memcpy(e.pub_key, ci.id.pub_key, PUB_KEY_SIZE);
          e.has_key     = e.has_prefix = true;
          e.type        = ci.type;
          e.fav         = (ci.flags & 0x01) != 0;
          if (ci.lastmod > e.lastmod) e.lastmod = ci.lastmod;
          e.hops        = (int8_t)the_mesh.advertHops(ci.id.pub_key);
          e.away        = awayOf(e.hops, ci);
          e.contact_idx = idx;
          e.is_known    = true;
        }
      }
    }
  }

  // Entry::away of a contact whose advert came over `hops`.
  static int8_t awayOf(int8_t hops, const ContactInfo& ci) {
    if (hops >= 0) return hops;
    return ci.out_path_len == OUT_PATH_UNKNOWN ? (int8_t)-1 : (int8_t)(ci.out_path_len & 63);
  }

  // The contact a live share is from, by its key or (a channel's) by name: its
  // raw index, or -1.
  static int contactOf(const LiveTrackStore::Entry& s, ContactInfo& ci) {
    for (int i = MAX_ANON_CONTACTS; the_mesh.getContactByIdx(i, ci); i++) {
      if (s.verified ? memcmp(ci.id.pub_key, s.key, LiveTrackStore::KEY_LEN) == 0
                     : strncmp(ci.name, s.name, sizeof(Entry::name) - 1) == 0) return i;
    }
    return -1;
  }

  // The adverts heard lately from nodes that aren't contacts (MyMesh's
  // table: auto-add off for the type, past the hop limit, the contacts full),
  // each with its whole key, type and position: a row like a contact's, under
  // the type filter, that Add makes a contact. A [LOC] share already listed
  // for the same node gets the key instead of a second row.
  void mergeRecentlyHeard() {
    int n = 0;
    const AdvertPath* heard = the_mesh.recentlyHeard(n);
    for (int i = 0; i < n; i++) {
      const AdvertPath& a = heard[i];
      if (a.name[0] == 0 || the_mesh.lookupContactByPubKey(a.pub_key, PUB_KEY_SIZE)) continue;
      if (!typeMatchesFilter(a.type, 0, false) || !namesearch::matches(a.name, _search)) continue;
      int m = -1;
      for (int j = 0; j < _count; j++) {
        const Entry& x = _entries[j];
        if ((x.has_key || x.has_prefix) && memcmp(x.pub_key, a.pub_key, x.has_key ? PUB_KEY_SIZE : LiveTrackStore::KEY_LEN) == 0) { m = j; break; }
      }
      if (m >= 0) {   // a live share's row: now with the key, Add and Ping work on it
        Entry& e = _entries[m];
        if (!e.has_key) { memcpy(e.pub_key, a.pub_key, PUB_KEY_SIZE); e.has_key = e.has_prefix = true; e.type = a.type; }
        if (e.hops < 0) e.hops = e.away = (int8_t)a.hops();
        continue;
      }
      const bool pos = a.lat_e6 != 0 || a.lon_e6 != 0;
      Entry c;
      c.fav = false;
      c.lastmod = a.recv_timestamp;
      c.dist_km = (_own_gps && pos) ? geo::haversineKm(_own_lat, _own_lon, a.lat_e6, a.lon_e6) : -1.0f;
      c.rank_km = rankKm(a.lat_e6, a.lon_e6, c.dist_km);
      c.hops = c.away = (int8_t)a.hops();
      textfit::copy(c.name, sizeof(c.name), a.name);
      Entry* slot = slotFor(c, false);
      if (!slot) continue;
      Entry& e = *slot;
      memset(&e, 0, sizeof(e));
      textfit::copy(e.name, sizeof(e.name), a.name);
      memcpy(e.pub_key, a.pub_key, PUB_KEY_SIZE);
      e.has_key     = true;
      e.has_prefix  = true;
      e.type        = a.type;
      e.lat_e6      = a.lat_e6;
      e.lon_e6      = a.lon_e6;
      e.dist_km     = c.dist_km;
      e.rank_km     = c.rank_km;
      e.lastmod     = a.recv_timestamp;
      e.contact_idx = -1;
      e.hops        = e.away = (int8_t)a.hops();
    }
  }

  // a before b in the list: favourites first (Settings), then the most recent,
  // the nearest, the fewest hops -- an unknown time, distance or count goes
  // last -- or the first by name, as those the same go too.
  bool ranksAbove(const Entry& a, const Entry& b, uint32_t now_ts, bool fav_first) const {
    if (fav_first && a.fav != b.fav) return a.fav;
    if (_sort == SORT_TIME) {
      // lastmod=0 or lastmod>now (RTC not synced) → "unknown" → sort to bottom.
      uint32_t ta = (a.lastmod > 0 && now_ts >= a.lastmod) ? a.lastmod : 0;
      uint32_t tb = (b.lastmod > 0 && now_ts >= b.lastmod) ? b.lastmod : 0;
      if (ta != tb) return ta > tb;
    } else if (_sort == SORT_HOPS) {
      if (a.away != b.away) return a.away >= 0 && (b.away < 0 || a.away < b.away);
    } else if (_sort == SORT_DIST) {
      const float da = a.dist_km < 0.0f ? -1.0f : a.dist_km, db = b.dist_km < 0.0f ? -1.0f : b.dist_km;
      if (da != db) return da >= 0.0f && (db < 0.0f || da < db);
    }
    return namesearch::compare(a.name, b.name) < 0;
  }

  // Kept before b when the list is full: with a rank origin, the nearer it
  // (a map shows what's around where it looks); else the list's own order.
  bool keepsAbove(const Entry& a, const Entry& b, uint32_t now_ts, bool fav_first) const {
    if (_rank_set) return a.rank_km >= 0.0f && (b.rank_km < 0.0f || a.rank_km < b.rank_km);
    return ranksAbove(a, b, now_ts, fav_first);
  }
  float rankKm(int32_t lat, int32_t lon, float dist_km) const {
    if (!_rank_set) return dist_km;
    return (lat != 0 || lon != 0) ? geo::haversineKm(_rank_lat, _rank_lon, lat, lon) : -1.0f;
  }

  // Where a new row goes: the next one, or with the list full, the last-kept
  // row (never a live one) if `c` keeps above it -- or `live`, whatever it is.
  // nullptr: it doesn't make the list.
  Entry* slotFor(const Entry& c, bool live) {
    if (_count < _limit) return &_entries[_count++];
    uint32_t now_ts = rtc_clock.getCurrentTime();
    const bool fav_first = (!_prefs || _prefs->fav_sort);
    int worst = -1;
    for (int j = 0; j < _count; j++) {
      if (_entries[j].is_live) continue;
      if (worst < 0 || keepsAbove(_entries[worst], _entries[j], now_ts, fav_first)) worst = j;
    }
    if (worst < 0) return nullptr;
    if (!live && !keepsAbove(c, _entries[worst], now_ts, fav_first)) return nullptr;
    return &_entries[worst];
  }

  void sortStored() {
    uint32_t now_ts = rtc_clock.getCurrentTime();
    const bool fav_first = (!_prefs || _prefs->fav_sort);
    std::sort(_entries, _entries + _count,
              [&](const Entry& a, const Entry& b) { return ranksAbove(a, b, now_ts, fav_first); });
  }
};
