#pragma once
// What's unread, across a restart: a row for each conversation with something
// unread, kept beside the kept messages (the L1s' log, HistoryLog.h; the L2's
// card, ui-lvgl/HistoryStore.h) and put back after them. Counts only: which
// messages they are follows from the order (MessageHistory::firstUnread*()),
// and what the rings no longer hold isn't counted.
//
// Header-only; include after MessageHistory.h.

#include "DmUnreadTable.h"

struct UnreadRows {
  struct __attribute__((packed)) Row {
    char     kind;  // 'c'hannel, 'd'M, 'r': one count for all the rooms
    uint32_t key;   // channelKey(), a contact's 4-byte prefix, 0
    uint8_t  n;     // how many, | MORE: some more left the ring unread
  };
  static const uint8_t  MORE = 0x80, VERSION = 1;
  static const int      MAX = MAX_GROUP_CHANNELS + DmUnreadTable::SIZE + 1;   // the card's file has them all
  static const int      BYTES = 2 + MAX * sizeof(Row);

  // As in the file: the version, how many rows, the rows.
  uint8_t ver = VERSION, n = 0;
  Row     row[MAX];

  void add(char kind, uint32_t key, int count, bool more) {
    if (count > 0 && n < MAX) row[n++] = { kind, key, (uint8_t)((count < 99 ? count : 99) | (more ? MORE : 0)) };
  }
  int  size() const { return 2 + n * (int)sizeof(Row); }
  // Read from a file of `got` bytes.
  bool ok(int got) const { return got >= 2 && ver == VERSION && n <= MAX && got == size(); }
  uint32_t hash() const {
    uint32_t h = 2166136261u;
    const uint8_t* p = (const uint8_t*)row;
    for (int i = 0; i < n * (int)sizeof(Row); i++) h = (h ^ p[i]) * 16777619u;
    return h;
  }

  // unkept(slot): how many of the channel's received messages in the ring are
  // not in the kept copy (yet), so not to be counted there; dms: by prefix.
  template <class F> void fromChannels(const MessageHistory& h, F unkept) {
    for (int i = 0; i < MAX_GROUP_CHANNELS; i++) {
      const int u = h.chUnread(i);
      ChannelDetails ch;
      if (u && the_mesh.getChannel(i, ch) && ch.name[0]) add('c', channelKey(ch), u - unkept(i), h.chUnreadOverflow(i));
    }
  }
  template <class F> void fromDms(const MessageHistory& h, const DmUnreadTable& t, F unkept) {
    t.each([&](const uint8_t* prefix) {
      uint32_t key;
      memcpy(&key, prefix, 4);
      add('d', key, t.get(h, prefix) - unkept(prefix), t.overflow(prefix));
    });
    add('r', 0, t.rooms(), false);
  }

  void toChannels(MessageHistory& h) const {
    for (int i = 0; i < MAX_GROUP_CHANNELS; i++) {
      ChannelDetails ch;
      if (!the_mesh.getChannel(i, ch) || !ch.name[0]) continue;
      const uint32_t key = channelKey(ch);
      for (int j = 0; j < n; j++)
        if (row[j].kind == 'c' && row[j].key == key) h.restoreChUnread(i, row[j].n & ~MORE, row[j].n & MORE);
    }
  }
  void toDms(DmUnreadTable& t) const {
    for (int j = 0; j < n; j++) {
      if (row[j].kind == 'r') t.restoreRooms(row[j].n & ~MORE);
      if (row[j].kind != 'd') continue;
      uint8_t prefix[4];
      memcpy(prefix, &row[j].key, 4);
      t.restore(prefix, row[j].n & ~MORE, row[j].n & MORE);
    }
  }
};
static_assert(sizeof(UnreadRows) == UnreadRows::BYTES, "UnreadRows is what the file holds");
