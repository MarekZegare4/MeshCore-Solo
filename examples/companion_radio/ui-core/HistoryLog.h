#pragma once
// Message history on flash, for a board without an SD card (HIST_FLASH):
// Settings > Messages > Keep messages, NodePrefs::msg_keep. On an nRF52 the
// QSPI flash (DataStore's secondary FS: the L1s, Watch13) -- never the 28 KB
// internal one, which the contacts need. On an ESP32 the "spiffs" partition. Two
// append-only logs, channels and direct messages (a busy channel must not push
// the DMs out), each a run of SEGMENTS segments of which the oldest is dropped
// whole. The limit is a total: 2/3 of it for channels, 1/3 for DMs and rooms.
//
// Shaped by LittleFS 1.x, unlike the SD card's HistoryStore.h (SPIFFS has no
// directories: the same paths are flat names there, see the file helpers):
// - Changing a file in the middle rewrites everything after that point, so
//   records are only ever appended.
// - Every file commit erases one of its directory's two blocks, and those stay
//   put: nothing moves them to spread the wear. So a segment gets a directory
//   of its own, and dropping it lets a later one land on other blocks. A commit
//   here is one batch (and the unread counts beside it), so the two blocks see a
//   few times the segment's record count at most.
// - A commit happens only on close, so a power cut mid-batch (the L1's switch
//   gives no warning) leaves the log as it was before the batch.
//
// A batch is written SAVE_DELAY_MS after the first change not yet saved -- not
// after the last, or a busy channel would never get there -- at shutdown(), and
// after SAVE_BURST new messages: a room's backlog can arrive faster than the
// delay, and what leaves the ring unsaved is gone.
// A record is written once, so a message waits for its final delivery state;
// until then the entries behind it wait too, to keep the log in order.
//
// A record: Rec, the path, the text, then its own total length as one byte, so
// the log can be walked from the end. restore() fills the RAM rings from there.
// A channel's messages carry channelKey(), so they follow the channel, not the
// slot; those of a channel since deleted aren't restored. A channel with Save
// off (chanctl::saved()) stays out of the log from then on; what it has there
// stays until it ages out.
//
// Older messages, past what the rings hold, are read a page at a time
// (pageBegin*(), pageOlder(), pageNewer()): the messages screen measures its
// whole list every frame, so it gets a short one, MessageHistory::older, never
// the log. A page is found by walking the log, as a conversation's records lie
// among all the others; a place in it (Spot) stays good as the log grows.
// The screen shows the ring and the first page as one list, and a page turned
// keeps the messages on screen (keep), so the list moves on one at a time;
// olderCount*() is how many there are past the ring, for its scrollbar.
//
// One conversation deleted (forgetKey()): each segment holding any of it is
// written anew without it, beside itself (ROOT/<kind><n>/t), and that copy put
// in its place once read back whole. A cut before that is settled at the next
// start (settleRewrite()).
//
// What's unread (UnreadKeep.h) is a small file, ROOT/<kind><n>/u, in the
// newest segment of each log: written with a batch when the counts changed,
// so its commits wear that segment's blocks, not one place for good.
//
// Settings > Messages > Delete after hides what's older in the log at once;
// the ring's go within the hour, and the flash is freed a whole segment at a
// time, once the newest record in it is that old.

#include "Every.h"
#include "UnreadKeep.h"
#include "../LongTask.h"

class HistoryLog : public HistArchive {
public:
  static const uint8_t  SEGMENTS = 8;
  static const uint32_t SAVE_DELAY_MS = 60000;
  static const uint32_t SETTLE_SECS = 60;   // an own channel post no repeater has echoed yet
  static const uint8_t  SAVE_BURST = 12;
  static const uint32_t PRUNE_EVERY_MS = 3600000;
  static const int      PAGE = 12;

  void begin(NodePrefs* prefs, MessageHistory* history, DmUnreadTable* dm_unread) {
    _prefs = prefs;
    _history = history;
    _dm_unread = dm_unread;
    DataStore* ds = the_mesh.getDataStore();
#if defined(ESP32)
    _fs = ds ? ds->getPrimaryFS() : nullptr;
#else
    _fs = ds ? ds->getSecondaryFS() : nullptr;
#endif
    _on = _fs && prefs && prefs->msg_keep;
    if (_fs && offMarked()) {
      // Keep messages turned off since the last start (loop()). Only that
      // deletes the log: Keep off read from settings that were lost (a
      // formatted internal FS starts from the defaults, where it is off)
      // must not take the messages on the other flash with them.
      forget();
      setOffMark(false);
    }
    if (_on) {
      scan();
      restore();
      restoreUnread();
    } else if (_fs && hasLog()) {
      scan();   // kept as it is; turned on again, new messages go after it
    }
    _next_prune.in(SAVE_DELAY_MS);
    history->setArchive(this);
  }

  // ── HistArchive ────────────────────────────────────────────────────────────
  // arc_id orders the entries of this run; a restored one keeps 0, already saved.
  void chAppend(ChHistEntry& e) override {
    if (!chanctl::saved(_prefs, e.ch_idx)) { e.arc_id = NOT_SAVED; return; }
    e.arc_id = ++_seq;
    appended();
  }
  void chUpdate(const ChHistEntry& e) override { if (e.arc_id != NOT_SAVED) touch(); }
  void dmAppend(DmHistEntry& e) override { e.arc_id = ++_seq; appended(); }
  void dmUpdate(const DmHistEntry&) override { touch(); }

  bool chForget(int ch_idx) override {
    uint32_t key;
    return !chKey(ch_idx, key) || forgetKey(_ch, key);
  }
  bool dmForget(const uint8_t* prefix) override {
    uint32_t key;
    memcpy(&key, prefix, 4);
    return forgetKey(_dm, key);
  }

  void loop() {
    bool on = _fs && _prefs && _prefs->msg_keep;
    if (on != _on) {
      _on = on;
      // Off only stops the saving and marks the log; begin() deletes it, so a
      // value stepped past on the way to another costs nothing, and the wait
      // comes at a start.
      if (on) touch(); else _dirty = false;
      setOffMark(!on);
    }
    noteRead();
    if (_dirty && (int32_t)(millis() - _due) >= 0) flush(false);
    if (_on && _next_prune.due(PRUNE_EVERY_MS)) {
      if (const uint32_t cut = cutoff()) _history->expire(cut);   // the ring's too: they'd be gone after a restart
      prune(_ch);
      prune(_dm);
    }
  }

  void onShutdown() { noteRead(); if (_dirty && _prefs->msg_keep) flush(true); }

  // Settings > Messages > Delete history: the log and the rings.
  void erase() {
    pageEnd();
    _counted.l = nullptr;   // a new log could come back to the same segment numbers
    if (_fs) forget();
    _history->clearAll();
  }

  // ── Older messages ─────────────────────────────────────────────────────────
  // Start reading a conversation from just past what the ring holds of it.
  // False when the log has nothing more; true: a page is in MessageHistory::older.
  bool pageBeginCh(int slot) {
    uint32_t key;
    if (!chKey(slot, key)) return false;
    return pageBegin(&_ch, key, (uint8_t)slot, inRingCh(slot));
  }
  bool pageBeginDm(const uint8_t* prefix) {
    uint32_t key;
    memcpy(&key, prefix, 4);
    return pageBegin(&_dm, key, 0, inRingDm(prefix));
  }
  // How many of the conversation's messages the log has past the ring: what
  // the pages can reach. One walk of the log, kept until the log or the ring
  // changes (any message saved does), so opening a conversation again is free.
  int olderCountCh(int slot) {
    uint32_t key;
    return chKey(slot, key) ? countOlder(_ch, key, inRingCh(slot)) : 0;
  }
  int olderCountDm(const uint8_t* prefix) {
    uint32_t key;
    memcpy(&key, prefix, 4);
    return countOlder(_dm, key, inRingDm(prefix));
  }
  int pageCount() const { return _pg_n; }
  // The page's place: how many of the log's messages past the ring are newer
  // than its first (0: it follows the ring), and how many there are in all.
  int pageIndex() const { return _pg_idx; }
  int pageTotal() const { return _pg_total; }
  void pageEnd() {
    free(_history->older);
    _history->older = nullptr;
    _pg = nullptr;
    _pg_n = _pg_idx = 0;
  }

  // The next page back, its newest `keep` the oldest of the page before (the
  // messages on screen, so the list moves on without a jump); false, and the
  // page as it was, at the end of the log.
  bool pageOlder(int keep = 0) {
    if (!_pg) return false;
    if (keep > _pg_n - 1) keep = _pg_n - 1;
    if (keep < 0) keep = 0;
    // Anything past the page at all, before a slot is written over.
    if (!back(*_pg, _pg_key, _lo, [](File&, uint32_t, uint32_t, const Rec&) { return false; }).seg) {
      _pg_total = _pg_idx + _pg_n;   // the count was out (Delete after moved on)
      return false;
    }
    const int was = _pg_n;
    int got = 0;
    Spot start = keep ? _spot[was - 1 - keep] : _lo;
    Spot end = back(*_pg, _pg_key, start, [&](File& f, uint32_t seg, uint32_t pos, const Rec& r) {
      uint8_t buf[REC_MAX];
      if (readBody(f, pos, r, buf)) { _spot[got] = { seg, pos }; fill(got++, r, buf); }
      return got < PAGE;
    });
    if (!got) return false;
    _pg_idx += was - keep;
    _pg_n = got;
    _hi = start;
    _lo = end;
    if (_pg_total < _pg_idx + _pg_n) _pg_total = _pg_idx + _pg_n;
    return true;
  }

  // The next page forward, up to where the ring takes over, its oldest `keep`
  // the newest of the page before; false at that point.
  bool pageNewer(int keep = 0) {
    if (!_pg || _pg_idx <= 0) return false;
    if (keep > _pg_n) keep = _pg_n;
    if (keep < 0) keep = 0;
    int got = 0;
    Spot first = { 0, 0 }, past = keep ? _spot[keep - 1] : _hi;
    char p[24];
    const Spot from = past;
    for (uint32_t seg = from.seg; seg && seg <= _pg->last && seg <= _ceil.seg && got < PAGE; seg++) {
      filePath(*_pg, seg, p, sizeof(p));
      File f = openRead(p);
      if (!f) continue;
      uint32_t size = logEnd(f), pos = seg == from.seg ? from.pos : 0;
      uint32_t stop = seg == _ceil.seg && _ceil.pos < size ? _ceil.pos : size;
      while (pos < stop && got < PAGE) {
        uint8_t buf[REC_MAX];
        Rec r;
        if (!f.seek(pos) || f.read((uint8_t*)&r, sizeof(r)) != (int)sizeof(r) || !readBody(f, pos, r, buf)) break;
        uint32_t next = pos + sizeof(r) + pathBytes(r.path_len) + r.text_len + 1;
        if (mine(r, _pg_key, cutoff())) {
          if (!got) first = { seg, pos };
          _spot[got] = { seg, pos };
          fill(got++, r, buf);
          past = { seg, next };
        }
        pos = next;
      }
      f.close();
    }
    if (!got) return false;
    for (int i = 0, j = got - 1; i < j; i++, j--) {   // index 0 is the newest
      OlderSlot t = _history->older[i];
      _history->older[i] = _history->older[j];
      _history->older[j] = t;
      Spot u = _spot[i]; _spot[i] = _spot[j]; _spot[j] = u;
    }
    _pg_idx += keep - got;
    if (_pg_idx < 0) _pg_idx = 0;
    _pg_n = got;
    _lo = first;
    _hi = past;
    return true;
  }

private:
  static constexpr const char* ROOT = "/h";
  // Keep messages turned off by the user, beside ROOT on the same flash.
  static constexpr const char* OFF_MARK = "/h.off";
  // arc_id of a message that stays in the ring: a channel with Save off. Above
  // any _ch_done, so it never counts as in the log (pageBeginCh).
  static const uint32_t NOT_SAVED = 0xFFFFFFFFUL;

  struct __attribute__((packed)) Rec {
    uint32_t key;         // channelKey(), or a DM's 4-byte public key prefix
    uint32_t timestamp;
    uint32_t msg_ts;      // DM: the sender's timestamp, for dropping a replayed copy
    uint8_t  flags;       // AckState, | OUTGOING
    uint8_t  path_len;    // packed, as mesh::Packet::path_len
    uint8_t  text_len;
  };
  static const uint8_t OUTGOING = 0x80, STATUS_MASK = 0x03;
  static const int REC_MAX = sizeof(Rec) + MAX_HIST_PATH_BYTES + MSG_TEXT_BUF + 1;

  // A log: segments first..last (0 = none yet), in_last records in the newest.
  struct Log {
    char     kind;
    uint32_t first, last;
    uint16_t in_last;
    uint32_t unread_seg;    // the segment whose u is the newest (0: none), and what it says
    uint32_t unread_hash;
  };
  struct Spot { uint32_t seg, pos; };   // a place in a log; seg 0: before its start

  void touch() {
    if (!_on || _dirty) return;
    _dirty = true;
    _due = millis() + SAVE_DELAY_MS;
  }
  void appended() {
    touch();
    if (_on && ++_unsaved >= SAVE_BURST) _due = millis();
  }

  static void dirPath(const Log& l, uint32_t seg, char* out, size_t n) {
    snprintf(out, n, "%s/%c%lu", ROOT, l.kind, (unsigned long)seg);
  }
  static void filePath(const Log& l, uint32_t seg, char* out, size_t n) {
    snprintf(out, n, "%s/%c%lu/l", ROOT, l.kind, (unsigned long)seg);
  }
  static void tempPath(const Log& l, uint32_t seg, char* out, size_t n) {
    snprintf(out, n, "%s/%c%lu/t", ROOT, l.kind, (unsigned long)seg);
  }
  uint16_t segRecords(const Log& l) const {
    uint32_t total = NodePrefs::msgKeepTotal(_prefs->msg_keep);
    return (uint16_t)((l.kind == 'c' ? total * 2 / 3 : total / 3) / SEGMENTS);
  }
  static int pathBytes(uint8_t path_len) {
    int n = ((path_len >> 6) + 1) * (path_len & 63);
    return n < MAX_HIST_PATH_BYTES ? n : MAX_HIST_PATH_BYTES;
  }
  static bool sane(const Rec& r, int len) {
    return r.text_len < MSG_TEXT_BUF && len == (int)sizeof(Rec) + pathBytes(r.path_len) + r.text_len + 1;
  }

  // Timestamps older than this are past Settings > Messages > Delete after (0:
  // keep all). Never with a clock not set, or behind the log's newest message:
  // a wrong clock must not cost messages.
  uint32_t cutoff() const {
    uint32_t days = NodePrefs::contactExpiryDays(_prefs->msg_expire), now = rtc_clock.getCurrentTime();
    return days && now >= 1000000000UL && now >= _newest ? now - days * 86400UL : 0;
  }

  // ── Writing ────────────────────────────────────────────────────────────────
  void flush(bool all) {
#if MESH_DEBUG && ARDUINO
    uint32_t t0 = millis();   // for the debug line below
#endif
    _dirty = false;
    _unsaved = 0;
    bool more = flushCh(all);
    if (flushDm(all)) more = true;
    if (!saveUnread(_ch) || !saveUnread(_dm)) more = true;
    MESH_DEBUG_PRINTLN("HistoryLog: flush %lu ms", (unsigned long)(millis() - t0));
    if (more) touch();
  }

  // ── What's unread ──────────────────────────────────────────────────────────
  static void unreadPath(const Log& l, uint32_t seg, char* out, size_t n) {
    snprintf(out, n, "%s/%c%lu/u", ROOT, l.kind, (unsigned long)seg);
  }
  // False: it couldn't be written (the flash full); tried with the next flush.
  bool saveUnread(Log& l) {
    if (!l.last) return true;   // nothing kept: nothing to count
    UnreadRows u;
    // Those still waiting to be saved aren't the log's to count.
    if (l.kind == 'c') {
      u.fromChannels(*_history, [this](int slot) {
        int n = 0;
        for (int j = 0; j < _history->chHistCount(); j++) {
          const ChHistEntry& e = _history->chAtPos(_history->chHistPosNewest(j));
          if (e.ch_idx == slot && e.arc_id > _ch_done && strncmp(e.text, "Me: ", 4) != 0) n++;
        }
        return n;
      });
    } else {
      u.fromDms(*_history, *_dm_unread, [this](const uint8_t* prefix) {
        int n = 0;
        for (int j = 0; j < _history->dmHistCount(); j++) {
          const DmHistEntry& e = _history->dmAtPos(_history->dmHistPosNewest(j));
          if (memcmp(e.prefix, prefix, 4) == 0 && e.arc_id > _dm_done && !e.outgoing) n++;
        }
        return n;
      });
    }
    const uint32_t hash = u.hash();
    if (l.unread_seg ? hash == l.unread_hash && (l.unread_seg == l.last || !u.n) : !u.n) return true;
    char p[24];
    if (u.n) {
      if (!haveRoom(2 * blockSize())) return false;
      unreadPath(l, l.last, p, sizeof(p));
      if (l.unread_seg == l.last) _fs->remove(p);   // the nRF52's opens at the end
      File f = openAppend(p);
      const bool ok = f && f.write((const uint8_t*)&u, u.size()) == (size_t)u.size();
      if (f) f.close();
      if (!ok) { _fs->remove(p); l.unread_seg = 0; return false; }
    }
    if (l.unread_seg && (!u.n || l.unread_seg != l.last)) {   // the one before: gone, or all read
      unreadPath(l, l.unread_seg, p, sizeof(p));
      _fs->remove(p);
      freed();
    }
    l.unread_seg = u.n ? l.last : 0;
    l.unread_hash = hash;
    return true;
  }
  // Something read since the last look: the counts are saved too.
  void noteRead() {
    if (!_on) return;
    const uint16_t read = _history->unreadChanges() + _dm_unread->changes();
    if (read != _read) { _read = read; touch(); }
  }
  void restoreUnread() {
    for (Log* l : { &_ch, &_dm }) {
      for (uint32_t seg = l->last; seg && seg >= l->first; seg--) {
        char p[24];
        unreadPath(*l, seg, p, sizeof(p));
        if (!_fs->exists(p)) continue;
        if (l->unread_seg) { _fs->remove(p); freed(); continue; }   // a cut kept the older one too
        UnreadRows u;
        File f = openRead(p);
        const int got = f ? (int)f.read((uint8_t*)&u, sizeof(u)) : 0;
        if (f) f.close();
        l->unread_seg = seg;
        if (!u.ok(got)) { l->unread_hash = 0; continue; }
        l->unread_hash = u.hash();
        if (l == &_ch) u.toChannels(*_history); else u.toDms(*_dm_unread);
      }
    }
    _read = _history->unreadChanges() + _dm_unread->changes();
  }

  // A write that fails (the flash full) is tried again with the next flush:
  // done stays at what is on the flash (endWrite), and the entries after it wait.
  bool flushCh(bool all) {
    Writer w(noFile(), _ch, _ch_done);
    bool more = false;
    uint32_t now = rtc_clock.getCurrentTime();
    for (int j = _history->chHistCount() - 1; j >= 0; j--) {
      const ChHistEntry& e = _history->chAtPos(_history->chHistPosNewest(j));
      if (e.arc_id <= _ch_done || e.arc_id == NOT_SAVED) continue;
      if (!all && e.relay_status == ACK_PENDING && now - e.timestamp < SETTLE_SECS) { more = true; break; }
      ChannelDetails ch;
      if (the_mesh.getChannel(e.ch_idx, ch) && ch.name[0] &&
          !put(w, e.arc_id, channelKey(ch), e.timestamp, 0, e.relay_status, e.path_len, e.path, e.text)) {
        more = true;
        break;
      }
      w.done = e.arc_id;
    }
    if (!endWrite(w)) more = true;
    _ch_done = w.done;
    return more;
  }

  bool flushDm(bool all) {
    Writer w(noFile(), _dm, _dm_done);
    bool more = false;
    for (int j = _history->dmHistCount() - 1; j >= 0; j--) {
      const DmHistEntry& e = _history->dmAtPos(_history->dmHistPosNewest(j));
      if (e.arc_id <= _dm_done) continue;
      if (!all && e.ack_status == ACK_PENDING) { more = true; break; }
      uint32_t key;
      memcpy(&key, e.prefix, 4);
      if (!put(w, e.arc_id, key, e.timestamp, e.msg_ts, e.ack_status | (e.outgoing ? OUTGOING : 0),
               e.path_len, e.path, e.text)) {
        more = true;
        break;
      }
      w.done = e.arc_id;
    }
    if (!endWrite(w)) more = true;
    _dm_done = w.done;
    return more;
  }

  // One flush's appending to a segment. LittleFS commits a file on close: all
  // that was written, or -- a write failed -- none of it; SPIFFS may keep a
  // record cut short. So an entry counts as saved (done) only once its file
  // is closed and read back holding the whole record (endWrite).
  static const int WRITE_MAX = MessageHistory::CH_HIST_MAX > MessageHistory::DM_HIST_MAX
                             ? MessageHistory::CH_HIST_MAX : MessageHistory::DM_HIST_MAX;
  struct Writer {
    Writer(File none, Log& log, uint32_t done_mark) : f(none), l(log), done(done_mark) {}
    File     f;
    Log&     l;
    uint32_t done;          // the last entry dealt with (written, or nothing to write)
    uint32_t done0 = 0;     // done when the file was opened
    uint32_t start = 0;     // the file's size then
    uint16_t in_last0 = 0;  // l.in_last then
    int      n = 0;         // records written since
    uint32_t arc[WRITE_MAX];   // their entries' arc_id
  };

  bool put(Writer& w, uint32_t arc_id, uint32_t key, uint32_t ts, uint32_t msg_ts, uint8_t flags,
           uint8_t path_len, const uint8_t* path, const char* text) {
    Log& l = w.l;
    if (w.f && (l.in_last >= segRecords(l) || w.n == WRITE_MAX) && !endWrite(w)) return false;
    const int text_len = (int)strnlen(text, MSG_TEXT_BUF - 1);
    const uint32_t bytes = sizeof(Rec) + pathBytes(path_len) + text_len + 1;
    const bool new_seg = !w.f && (!l.last || l.in_last >= segRecords(l));
    if (!haveRoom(bytes + (new_seg ? 3 * blockSize() : 0))) return false;   // a segment: its directory and file
    if (!w.f) {
      if (!l.last || l.in_last >= segRecords(l)) nextSegment(l);
      char p[24];
      filePath(l, l.last, p, sizeof(p));
      w.f = openAppend(p);
      if (!w.f) return false;
      w.done0 = w.done;
      w.start = w.f.size();
      w.in_last0 = l.in_last;
      w.n = 0;
    }
    uint8_t buf[REC_MAX];
    Rec r = { key, ts, msg_ts, flags, path_len, (uint8_t)text_len };
    int pn = pathBytes(path_len), n = 0;
    memcpy(buf, &r, sizeof(r));                  n += sizeof(r);
    memcpy(buf + n, path, pn);                   n += pn;
    memcpy(buf + n, text, r.text_len);           n += r.text_len;
    buf[n] = (uint8_t)(n + 1);                   n++;
    if ((int)w.f.write(buf, n) != n) return false;   // endWrite finds what of it is there
    w.arc[w.n++] = arc_id;
    l.in_last++;
    if (ts > _newest) _newest = ts;
    return true;
  }

  // Closes the file and reads back what reached the flash: done and in_last
  // go back to the records that did. A record cut short ends its segment (the
  // next write starts another): records after it couldn't be walked back to.
  // False when not all that was written is there.
  bool endWrite(Writer& w) {
    if (!w.f) return true;
    w.f.close();
    char p[24];
    filePath(w.l, w.l.last, p, sizeof(p));
    w.f = openRead(p);   // the same File: one is ~260 B (its name) on a 4 KB loop stack
    uint32_t size = 0, end = w.start;
    int k = 0;
    if (w.f) {
      size = w.f.size();
      end = wholeRecords(w.f, w.start, size, &k);
      w.f.close();   // closed reads false: the next put opens again
    }
    const bool all = k == w.n;
    if (!all) w.done = k ? w.arc[k - 1] : w.done0;
    w.l.in_last = end < size ? segRecords(w.l) : (uint16_t)(w.in_last0 + k);
    w.n = 0;
    return all;
  }

  // Room (StorageMap.h): the log shares its filesystem with the contacts,
  // channels and settings, whose most is held for them. Short of room for
  // what's next and a margin, the oldest segments of the longer log go --
  // never a log's newest (the one written to) -- till the margin is there
  // again: the room is counted again only once that much has been written
  // (DataStore::bulkRoom()). Nothing left to give and short of what's next:
  // false, the record waits (as with the flash full).
  uint32_t blockSize() {
    DataStore* ds = the_mesh.getDataStore();
    return ds ? ds->blockSize(_fs) : 4096;
  }
  void freed() {
    DataStore* ds = the_mesh.getDataStore();
    if (ds) ds->bulkFreed(_fs);
  }
  bool haveRoom(uint32_t need) {
    DataStore* ds = the_mesh.getDataStore();
    if (!ds) return true;
    need += blockSize();   // a block more as it crosses into the next
    const uint32_t want = need + ds->bulkMargin(_fs);
    uint32_t room;
    while ((room = ds->bulkRoom(_fs)) < want) {
      Log* a = &_ch;
      Log* b = &_dm;
      if (b->last - b->first > a->last - a->first) { Log* t = a; a = b; b = t; }
      Log* l = a->first && a->first < a->last ? a : b->first && b->first < b->last ? b : nullptr;
      if (!l) break;
      dropSegment(*l, l->first++);
    }
    if (room < need) return false;
    ds->bulkSpent(_fs, need - blockSize());
    return true;
  }

  void nextSegment(Log& l) {
    l.last++;
    if (!l.first) l.first = l.last;
    l.in_last = 0;
    makeSegment(l, l.last);
    while (l.last - l.first >= SEGMENTS) dropSegment(l, l.first++);
  }

  // Drops the segments that have gone past Delete after, never the newest.
  void prune(Log& l) {
    uint32_t cut = cutoff();
    while (cut && l.first && l.first < l.last) {
      Rec r;
      if (lastRec(l, l.first, r) && r.timestamp >= cut) break;
      dropSegment(l, l.first++);
    }
  }

  // One conversation's records out of the log. False when a segment couldn't
  // be written anew (the flash full): that one stays as it was. What the ring
  // held unsaved is the ring's to drop.
  bool forgetKey(Log& l, uint32_t key) {
    if (!_fs || !l.last) return true;
    pageEnd();
    _counted.l = nullptr;
    longtask::Job job(l.last - l.first + 1);
    bool ok = true;
    for (uint32_t seg = l.first; seg <= l.last; seg++) {
      if (!rewriteWithout(l, seg, key)) ok = false;
      longtask::progress(seg - l.first + 1, l.last - l.first + 1);
    }
    while (l.first < l.last && !haveSegment(l, l.first)) l.first++;   // those that held nothing else
    freed();
    return ok;
  }

  bool haveSegment(const Log& l, uint32_t seg) {
    char p[24];
    filePath(l, seg, p, sizeof(p));
    return _fs->exists(p);
  }

  bool rewriteWithout(Log& l, uint32_t seg, uint32_t key) {
    char p[24], t[24];
    filePath(l, seg, p, sizeof(p));
    tempPath(l, seg, t, sizeof(t));
    File f = openRead(p);
    if (!f) return true;
    const uint32_t size = logEnd(f);
    int keep = 0, gone = 0;
    uint32_t keep_bytes = 0, len;
    Rec r;
    uint32_t at = 0;
    for (; at < size && recordAt(f, at, r, len); at += len) {
      if (r.key == key) gone++;
      else { keep++; keep_bytes += len; }
    }
    if (at != size) { f.close(); return false; }   // damaged inside: what's past that can't be told apart
    if (!gone) { f.close(); return true; }
    if (!keep) {
      f.close();
      if (seg != l.last) { dropSegment(l, seg); return true; }
      if (!_fs->remove(p)) return false;   // the newest: its directory stays, for the next batch
      l.in_last = 0;
      return true;
    }
    // Copied through the heap: the loop's stack is 4 KB on the nRF52.
    static const uint32_t CHUNK = 1024;
    uint8_t* buf = (uint8_t*)malloc(CHUNK);
    if (!buf) { f.close(); return false; }
    _fs->remove(t);
    bool ok = false;
    {
      File o = openAppend(t);
      ok = (bool)o;
      uint32_t n = 0;
      for (uint32_t pos = 0; ok && pos < size && recordAt(f, pos, r, len); pos += len) {
        if (r.key == key) continue;
        if (n + len > CHUNK) { ok = o.write(buf, n) == n; n = 0; }
        if (ok) ok = f.seek(pos) && f.read(buf + n, len) == (int)len;
        n += len;
      }
      if (ok && n) ok = o.write(buf, n) == n;
      if (o) o.close();
    }
    f.close();
    free(buf);
    if (ok) {   // what reached the flash, not what was written
      f = openRead(t);
      int n = 0;
      ok = f && f.size() == keep_bytes && wholeRecords(f, 0, keep_bytes, &n) == keep_bytes && n == keep;
      if (f) f.close();
    }
    if (ok) ok = putInPlace(t, p);
    if (!ok) {
      if (_fs->exists(p)) _fs->remove(t);   // else it's all there is (SPIFFS, not renamed): settleRewrite()'s
      return false;
    }
    if (seg == l.last) l.in_last = (uint16_t)keep;
    return true;
  }

  // The record at pos: read, and its length; false when there's no whole one.
  static bool recordAt(File& f, uint32_t pos, Rec& r, uint32_t& len) {
    if (!f.seek(pos) || f.read((uint8_t*)&r, sizeof(r)) != (int)sizeof(r) || r.text_len >= MSG_TEXT_BUF) return false;
    len = sizeof(r) + pathBytes(r.path_len) + r.text_len + 1;
    return true;
  }

  // A rewrite the power went in the middle of: the copy dropped, or, with the
  // segment already removed for it (SPIFFS), put in its place.
  void settleRewrite(const Log& l) {
    char p[24], t[24];
    for (uint32_t seg = l.first; seg && seg <= l.last; seg++) {
      tempPath(l, seg, t, sizeof(t));
      if (!_fs->exists(t)) continue;
      filePath(l, seg, p, sizeof(p));
      if (_fs->exists(p)) _fs->remove(t);
      else _fs->rename(t, p);
    }
  }

  void forget() {
    dropAll();
    _dirty = false;
    _newest = 0;
    _ch = { 'c', 0, 0, 0 };
    _dm = { 'd', 0, 0, 0 };
    _ch_done = _dm_done = 0;   // on again: what the rings hold goes back in
  }

  // ── Files ──────────────────────────────────────────────────────────────────
  // A segment is ROOT/<kind><n>/l. LittleFS (Adafruit's on the nRF52) has a
  // directory per segment; SPIFFS has no directories, so there the path is
  // just the file's name, and dropping a segment is removing that file.
#if defined(ESP32)
  static File noFile() { return File(); }
  File openRead(const char* p) { return _fs->open(p, "r"); }
#ifdef ESP32_LITTLEFS
  File openAppend(const char* p) { return _fs->open(p, "a", true); }   // create: makes the directory
  void rmdir(const char* p) { _fs->rmdir(p); }
#else
  File openAppend(const char* p) { return _fs->open(p, "a"); }
  void rmdir(const char*) {}   // SPIFFS has none (and logs an error for trying)
#endif
  bool offMarked() { return _fs->exists(OFF_MARK); }
  void setOffMark(bool on) {
    if (!on) { if (offMarked()) _fs->remove(OFF_MARK); return; }
    File f = _fs->open(OFF_MARK, "w");
    if (f) f.close();
  }
  void makeSegment(const Log&, uint32_t) {}
#ifdef ESP32_LITTLEFS
  bool putInPlace(const char* t, const char* p) { return _fs->rename(t, p); }
#else
  bool putInPlace(const char* t, const char* p) { return _fs->remove(p) && _fs->rename(t, p); }   // SPIFFS doesn't replace
#endif
  void dropSegment(const Log& l, uint32_t seg) {
    char p[24];
    tempPath(l, seg, p, sizeof(p));
    if (_fs->exists(p)) _fs->remove(p);
    unreadPath(l, seg, p, sizeof(p));
    if (_fs->exists(p)) _fs->remove(p);
    filePath(l, seg, p, sizeof(p));
    _fs->remove(p);
    dirPath(l, seg, p, sizeof(p));
    rmdir(p);
    freed();
  }
  // fn(kind, seg) for each segment file (or a rewrite's copy of one, so a
  // segment may come twice), by its full path: SPIFFS lists every
  // file under "/" flat, LittleFS a level at a time.
  template <class F> void eachSegment(F fn) {
    File dir = _fs->open("/");
    if (dir) walk(dir, fn, 0);
  }
  template <class F> void walk(File& dir, F fn, int depth) {
    for (File e = dir.openNextFile(); e; e = dir.openNextFile()) {
      const char* path = e.path();
      if (e.isDirectory()) {
        if (depth < 2 && underRoot(path, true)) walk(e, fn, depth + 1);
      } else if (underRoot(path, false)) {
        const char* s = path + (path[0] == '/') + strlen(ROOT);   // "c12/l"
        char* end = nullptr;
        uint32_t seg = strtoul(s + 1, &end, 10);
        if (seg && end && (strcmp(end, "/l") == 0 || strcmp(end, "/t") == 0)) fn(s[0], seg);
      }
      e.close();
    }
  }
  // path is ROOT itself or below it ("/h", "/h/c1", "/h/c1/l"; "h/..." too).
  static bool underRoot(const char* path, bool dir_ok) {
    if (path[0] == '/') path++;
    const size_t n = strlen(ROOT) - 1;   // "h"
    if (strncmp(path, ROOT + 1, n) != 0) return false;
    return path[n] == '/' || (dir_ok && path[n] == '\0');
  }
  bool hasLog() {
    bool any = false;
    eachSegment([&](char, uint32_t) { any = true; });
    return any;
  }
  void dropAll() {
    struct Seg { char kind; uint32_t seg; } segs[2 * SEGMENTS + 8];
    int n = 0;
    eachSegment([&](char kind, uint32_t seg) {
      if (n < (int)(sizeof(segs) / sizeof(segs[0])) && (kind == 'c' || kind == 'd')) segs[n++] = { kind, seg };
    });
    for (int i = 0; i < n; i++) dropSegment(segs[i].kind == 'c' ? _ch : _dm, segs[i].seg);
    rmdir(ROOT);
  }
#else
  File noFile() { return File(*_fs); }
  File openRead(const char* p) { return _fs->open(p, FILE_O_READ); }
  File openAppend(const char* p) { return _fs->open(p, FILE_O_WRITE); }   // at the end of the file
  bool offMarked() { return _fs->exists(OFF_MARK); }
  void setOffMark(bool on) {
    if (!on) { if (offMarked()) _fs->remove(OFF_MARK); return; }
    File f = _fs->open(OFF_MARK, FILE_O_WRITE);
    if (f) f.close();
  }
  bool putInPlace(const char* t, const char* p) { return _fs->rename(t, p); }
  void makeSegment(const Log& l, uint32_t seg) {
    char p[24];
    _fs->mkdir(ROOT);
    dirPath(l, seg, p, sizeof(p));
    _fs->mkdir(p);
  }
  void dropSegment(const Log& l, uint32_t seg) {
    char p[24];
    dirPath(l, seg, p, sizeof(p));
    _fs->rmdir_r(p);
    freed();
  }
  template <class F> void eachSegment(F fn) {
    File dir = _fs->open(ROOT, FILE_O_READ);
    if (!dir) return;
    for (File e = dir.openNextFile(FILE_O_READ); e; e = dir.openNextFile(FILE_O_READ)) {
      const char* name = e.name();
      uint32_t seg = strtoul(name + 1, nullptr, 10);
      if (seg) fn(name[0], seg);
      e.close();
    }
    dir.close();
  }
  bool hasLog() { return _fs->exists(ROOT); }
  void dropAll() { _fs->rmdir_r(ROOT); freed(); }
#endif

  // ── Reading ────────────────────────────────────────────────────────────────
  // Finds each log's segments in ROOT.
  void scan() {
    eachSegment([&](char kind, uint32_t seg) {
      Log* l = kind == 'c' ? &_ch : kind == 'd' ? &_dm : nullptr;
      if (!l) return;
      if (!l->first || seg < l->first) l->first = seg;
      if (seg > l->last) l->last = seg;
    });
    settleRewrite(_ch);
    settleRewrite(_dm);
    _ch.in_last = countLast(_ch);
    _dm.in_last = countLast(_dm);
  }

  uint16_t countLast(const Log& l) {
    if (!l.last) return 0;
    char p[24];
    filePath(l, l.last, p, sizeof(p));
    File f = openRead(p);
    if (!f) return 0;
    uint16_t n = 0;
    uint8_t len;
    const uint32_t end = logEnd(f);
    for (uint32_t pos = end; pos > 0 && stepBack(f, pos, len); pos -= len) n++;
    const bool cut = end < f.size();   // ends in a record cut short: takes no more
    f.close();
    Rec r;
    if (n && lastRec(l, l.last, r) && r.timestamp > _newest) _newest = r.timestamp;
    return cut ? segRecords(l) : n;
  }

  // The last record of a segment.
  bool lastRec(const Log& l, uint32_t seg, Rec& r) {
    char p[24];
    filePath(l, seg, p, sizeof(p));
    File f = openRead(p);
    if (!f) return false;
    uint32_t pos = logEnd(f);
    uint8_t len;
    bool ok = pos > 0 && stepBack(f, pos, len) && f.seek(pos - len) &&
              f.read((uint8_t*)&r, sizeof(r)) == (int)sizeof(r) && sane(r, len);
    f.close();
    return ok;
  }

  // The record ending at pos: its length, false when that makes no sense.
  static bool stepBack(File& f, uint32_t pos, uint8_t& len) {
    return f.seek(pos - 1) && f.read(&len, 1) == 1 && len > sizeof(Rec) && len <= pos;
  }

  // Whole records from pos on, up to size: where they end; count: how many.
  static uint32_t wholeRecords(File& f, uint32_t pos, uint32_t size, int* count) {
    int n = 0;
    while (pos < size) {
      Rec r;
      if (!f.seek(pos) || f.read((uint8_t*)&r, sizeof(r)) != (int)sizeof(r) || r.text_len >= MSG_TEXT_BUF) break;
      const uint32_t len = sizeof(r) + pathBytes(r.path_len) + r.text_len + 1;
      uint8_t tail;
      if (pos + len > size || !f.seek(pos + len - 1) || f.read(&tail, 1) != 1 || tail != (uint8_t)len) break;
      pos += len;
      n++;
    }
    if (count) *count = n;
    return pos;
  }

  // Where a segment's records end: its size, or -- a write cut short left a
  // part of one there (SPIFFS with the flash full; endWrite starts another
  // segment after it) -- the end of the last whole one.
  static uint32_t logEnd(File& f) {
    const uint32_t size = f.size();
    uint8_t len;
    Rec r;
    if (!size || (stepBack(f, size, len) && f.seek(size - len) &&
                  f.read((uint8_t*)&r, sizeof(r)) == (int)sizeof(r) && sane(r, len))) return size;
    return wholeRecords(f, 0, size, nullptr);
  }

  void restore() {
    uint32_t keys[MAX_GROUP_CHANNELS];
    for (int i = 0; i < MAX_GROUP_CHANNELS; i++) {
      ChannelDetails ch;
      keys[i] = the_mesh.getChannel(i, ch) && ch.name[0] ? channelKey(ch) : 0;
    }
    restoreLog(_ch, MessageHistory::CH_HIST_MAX, keys);
    restoreLog(_dm, MessageHistory::DM_HIST_MAX, nullptr);
  }

  static int chSlot(const uint32_t* keys, uint32_t key) {
    for (int i = 0; key && i < MAX_GROUP_CHANNELS; i++) if (keys[i] == key) return i;
    return -1;
  }

  // The newest `want` usable records into the ring, oldest first: back from
  // the end to where they start, then forward from there.
  void restoreLog(const Log& l, int want, const uint32_t* keys) {
    if (!l.last) return;
    char p[24];
    uint32_t seg0 = l.last, off0 = 0, cut = cutoff();
    int got = 0;
    for (uint32_t seg = l.last; seg >= l.first && got < want; seg--) {
      filePath(l, seg, p, sizeof(p));
      File f = openRead(p);
      if (!f) continue;
      uint32_t pos = logEnd(f);
      uint8_t len;
      while (pos > 0 && got < want && stepBack(f, pos, len)) {
        pos -= len;
        Rec r;
        if (!f.seek(pos) || f.read((uint8_t*)&r, sizeof(r)) != (int)sizeof(r) || !sane(r, len)) { pos += len; break; }
        if ((!keys || chSlot(keys, r.key) >= 0) && r.timestamp >= cut) got++;
      }
      seg0 = seg;
      off0 = pos;
      f.close();
    }
    for (uint32_t seg = seg0; seg <= l.last; seg++) {
      filePath(l, seg, p, sizeof(p));
      File f = openRead(p);
      if (!f) continue;
      uint32_t size = logEnd(f);
      for (uint32_t pos = seg == seg0 ? off0 : 0; pos < size; ) {
        uint8_t buf[REC_MAX];
        Rec r;
        if (!f.seek(pos) || f.read((uint8_t*)&r, sizeof(r)) != (int)sizeof(r)) break;
        int rest = pathBytes(r.path_len) + r.text_len + 1;
        if (r.text_len >= MSG_TEXT_BUF || f.read(buf, rest) != rest) break;
        if (buf[rest - 1] != (uint8_t)(sizeof(r) + rest)) break;
        if (r.timestamp >= cut) restoreRec(r, buf, keys);
        pos += sizeof(r) + rest;
      }
      f.close();
    }
  }

  void restoreRec(const Rec& r, const uint8_t* buf, const uint32_t* keys) {
    if (keys) {
      int slot = chSlot(keys, r.key);
      if (slot < 0) return;
      ChHistEntry e;
      fillCh(e, r, buf, (uint8_t)slot);
      _history->restoreCh(e);
    } else {
      DmHistEntry e;
      fillDm(e, r, buf);
      _history->restoreDm(e);
    }
  }

  static void fillCh(ChHistEntry& e, const Rec& r, const uint8_t* buf, uint8_t slot) {
    int pn = pathBytes(r.path_len);
    memset(&e, 0, sizeof(e));
    e.ch_idx = slot;
    e.timestamp = r.timestamp;
    e.relay_status = r.flags & STATUS_MASK;
    e.path_len = r.path_len;
    memcpy(e.path, buf, pn);
    memcpy(e.text, buf + pn, r.text_len);
  }
  static void fillDm(DmHistEntry& e, const Rec& r, const uint8_t* buf) {
    int pn = pathBytes(r.path_len);
    memset(&e, 0, sizeof(e));
    memcpy(e.prefix, &r.key, 4);
    e.outgoing = (r.flags & OUTGOING) ? 1 : 0;
    e.timestamp = r.timestamp;
    e.msg_ts = r.msg_ts;
    e.ack_status = r.flags & STATUS_MASK;
    e.path_len = r.path_len;
    memcpy(e.path, buf, pn);
    memcpy(e.text, buf + pn, r.text_len);
  }

  // ── Older messages ─────────────────────────────────────────────────────────
  bool chKey(int slot, uint32_t& key) const {
    ChannelDetails ch;
    if (!the_mesh.getChannel(slot, ch) || !ch.name[0]) return false;
    key = channelKey(ch);
    return true;
  }
  // The conversation's messages the ring holds that the log has too (those
  // not saved yet are its newest): where the log's part past the ring starts.
  int inRingCh(int slot) const {
    int in_ring = 0;
    for (int j = 0; j < _history->chHistCount(); j++) {
      const ChHistEntry& e = _history->chAtPos(_history->chHistPosNewest(j));
      if (e.ch_idx == slot && e.arc_id <= _ch_done) in_ring++;
    }
    return in_ring;
  }
  int inRingDm(const uint8_t* prefix) const {
    int in_ring = 0;
    for (int j = 0; j < _history->dmHistCount(); j++) {
      const DmHistEntry& e = _history->dmAtPos(_history->dmHistPosNewest(j));
      if (memcmp(e.prefix, prefix, 4) == 0 && e.arc_id <= _dm_done) in_ring++;
    }
    return in_ring;
  }
  // Just past the ring's oldest in the log, for a walk back from there.
  Spot pastRing(const Log& l, uint32_t key, int in_ring) {
    Spot from = { l.last, 0xFFFFFFFFUL };
    int skip = in_ring;
    if (skip > 0) from = back(l, key, from, [&](File&, uint32_t, uint32_t, const Rec&) { return --skip > 0; });
    return from;
  }
  int countOlder(const Log& l, uint32_t key, int in_ring) {
    if (!_on || !l.last) return 0;
    Counted c = { &l, key, in_ring, l.first, l.last, l.in_last, cutoff() / 3600, 0 };
    if (_counted.same(c)) return _counted.n;
    Spot from = pastRing(l, key, in_ring);
    if (from.seg) back(l, key, from, [&](File&, uint32_t, uint32_t, const Rec&) { c.n++; return true; });
    _counted = c;
    return c.n;
  }

  bool pageBegin(Log* l, uint32_t key, uint8_t slot, int in_ring) {
    pageEnd();
    if (!_on || !l->last) return false;
    const int total = countOlder(*l, key, in_ring);
    if (!total) return false;
    _history->older = (OlderSlot*)malloc(PAGE * sizeof(OlderSlot));
    if (!_history->older) return false;
    _pg = l;
    _pg_key = key;
    _pg_slot = slot;
    _pg_total = total;
    _ceil = _lo = _hi = pastRing(*l, key, in_ring);
    if (pageOlder()) return true;
    pageEnd();
    return false;
  }

  bool mine(const Rec& r, uint32_t key, uint32_t cut) const { return r.key == key && r.timestamp >= cut; }

  // Walks the conversation's records back from `from` until fn says stop:
  // where it stopped, or the log's start. fn(file, seg, pos, record).
  template <class F> Spot back(const Log& l, uint32_t key, Spot from, F fn) {
    uint32_t cut = cutoff();
    char p[24];
    for (uint32_t seg = from.seg; seg && seg >= l.first; seg--) {
      filePath(l, seg, p, sizeof(p));
      File f = openRead(p);
      if (!f) continue;
      uint32_t pos = logEnd(f);
      if (seg == from.seg && from.pos < pos) pos = from.pos;
      uint8_t len;
      while (pos > 0 && stepBack(f, pos, len)) {
        pos -= len;
        Rec r;
        if (!f.seek(pos) || f.read((uint8_t*)&r, sizeof(r)) != (int)sizeof(r) || !sane(r, len)) break;
        if (mine(r, key, cut) && !fn(f, seg, pos, r)) {
          f.close();
          return { seg, pos };
        }
      }
      f.close();
    }
    return { 0, 0 };
  }

  static bool readBody(File& f, uint32_t pos, const Rec& r, uint8_t* buf) {
    int rest = pathBytes(r.path_len) + r.text_len + 1;
    return r.text_len < MSG_TEXT_BUF && f.seek(pos + sizeof(r)) && f.read(buf, rest) == rest &&
           buf[rest - 1] == (uint8_t)(sizeof(r) + rest);
  }

  void fill(int i, const Rec& r, const uint8_t* buf) {
    OlderSlot& o = _history->older[i];
    if (_pg == &_ch) {
      fillCh(o.ch, r, buf, _pg_slot);
      if (o.ch.relay_status == ACK_PENDING) o.ch.relay_status = ACK_NONE;
    } else {
      fillDm(o.dm, r, buf);
      if (o.dm.ack_status == ACK_PENDING) o.dm.ack_status = ACK_NONE;
    }
  }

  NodePrefs*      _prefs = nullptr;
  MessageHistory* _history = nullptr;
  DmUnreadTable*  _dm_unread = nullptr;
  FILESYSTEM*     _fs = nullptr;
  bool     _on = false, _dirty = false;
  uint32_t _due = 0;
  Every _next_prune;
  uint8_t  _unsaved = 0;
  uint16_t _read = 0;   // the counts' changes() last seen
  uint32_t _newest = 0;   // the newest timestamp in the log
  uint32_t _seq = 0, _ch_done = 0, _dm_done = 0;   // arc_id: the last given, the last saved
  Log      _ch = { 'c', 0, 0, 0 };
  Log      _dm = { 'd', 0, 0, 0 };
  // The page being read: its log and conversation, where it starts and where
  // the one after it does, and where the ring takes over from the log.
  Log*     _pg = nullptr;
  uint32_t _pg_key = 0;
  uint8_t  _pg_slot = 0;
  int      _pg_n = 0;
  int      _pg_idx = 0, _pg_total = 0;   // pageIndex(), pageTotal()
  Spot     _lo = { 0, 0 }, _hi = { 0, 0 }, _ceil = { 0, 0 };
  Spot     _spot[PAGE];                  // each page slot's record, for a turn that keeps some
  // The last countOlder(), with what it depends on: the log as it was (any
  // record added or dropped moves first / last / in_last), the ring's share,
  // Delete after to the hour.
  struct Counted {
    const Log* l; uint32_t key; int in_ring; uint32_t first, last; uint16_t in_last; uint32_t cut_h; int n;
    bool same(const Counted& o) const {
      return l == o.l && key == o.key && in_ring == o.in_ring && first == o.first && last == o.last &&
             in_last == o.in_last && cut_h == o.cut_h;
    }
  };
  Counted  _counted = { nullptr, 0, 0, 0, 0, 0, 0, 0 };
};
