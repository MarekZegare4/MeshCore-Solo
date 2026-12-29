#pragma once
// Included into UITask.cpp only, right after ChatList.h.
// Messages laid out for the keys: tabs All / Channels / Direct /
// Rooms / New, a conversation a row -- what it is, its newest message, when, how many unread.
// All and New are in the order of the newest message.

namespace chattabs {
enum Tab : uint8_t { ALL, CHANNELS, DIRECTS, ROOMS, FRESH, TABS };
static int s_tab = ALL;
static lv_obj_t *s_tabs = nullptr, *s_list = nullptr;   // the screen's, while it is Messages
static char s_new[24];                                  // the last tab's text, with the count

// What a row is: a channel (its slot), a contact or a room with messages
// (s_dm_rows), a room from the contacts (s_room_rows).
enum Kind : uint8_t { CHANNEL, DIRECT, ROOM };
static intptr_t argOf(Kind k, int i) { return ((intptr_t)k << 16) | i; }
static Kind kindOf(intptr_t a) { return (Kind)(a >> 16); }
static int indexOf(intptr_t a) { return (int)(a & 0xFFFF); }

static PSRAM_BSS bool s_dm_room[MessageHistory::DM_HIST_MAX];      // s_dm_rows[r] is a room
static PSRAM_BSS uint8_t s_dm_unread[MessageHistory::DM_HIST_MAX];

static void onTab(lv_event_t* e) {
  s_tab = LV_CLAMP(0, (int)lv_buttonmatrix_get_selected_button((lv_obj_t*)lv_event_get_target(e)), TABS - 1);
  s_ui->chatTab();
}
static void onOpen(lv_event_t* e) {
  const intptr_t a = vlist::arg(e);
  if (a < 0) return;
  const int i = indexOf(a);
  if (kindOf(a) == CHANNEL) s_ui->openChannel((uint8_t)i);
  else if (kindOf(a) == ROOM) s_ui->openRoom(s_room_rows[i]);
  else if (s_dm_room[i]) s_ui->openRoom(s_dm_rows[i]);
  else s_ui->openDM(s_dm_rows[i]);
}
static void onHold(lv_event_t* e) {
  const intptr_t a = vlist::arg(e);
  if (a < 0) return;
  const int i = indexOf(a);
  if (kindOf(a) == DIRECT && !s_dm_known[i]) return;   // no options for who isn't a contact
  lv_indev_wait_release(lv_indev_active());            // the hold isn't also a tap that opens it
  if (kindOf(a) == CHANNEL) s_ui->channelMenu(i);
  else s_ui->conversationMenu(kindOf(a) == ROOM ? s_room_rows[i] : s_dm_rows[i]);
}

// When: the time today, the day before that.
static void fmtWhen(char* b, size_t n, uint32_t ts, const NodePrefs* p) {
  struct tm then, now;
  b[0] = '\0';
  if (ts < 1000000000UL || !localTime(p, then, ts)) return;
  if (localTime(p, now) && now.tm_year == then.tm_year && now.tm_yday == then.tm_yday) fmtClock(b, n, then, p, true);
  else textfit::fmt(b, n, "%d %s", then.tm_mday, calmath::monthAbbr(then.tm_mon));
}

// The row: the title and the text (listRow()'s), the time, what it is, the badge.
enum { C_TITLE, C_SUB, C_WHEN, C_ICON, C_BADGE };
static const int TEXT_X = 38, ROW_H = 46, GAP = 4;   // three whole ones on 240 px
static lv_obj_t* make(lv_obj_t* list) {
  lv_obj_t* row = vRow(list, onOpen, onHold);
  lv_obj_set_height(row, ROW_H);
  lv_obj_set_x(lv_obj_get_child(row, C_TITLE), TEXT_X);
  lv_obj_set_x(lv_obj_get_child(row, C_SUB), TEXT_X);
  lv_obj_align(label(row, "", THEME_FONT_SMALL, theme::TEXT_MUTED), LV_ALIGN_TOP_RIGHT, -theme::PAD, 4);
  lv_obj_t* icon = label(row, "", THEME_FONT_BODY, theme::ACCENT);
  lv_obj_set_width(icon, TEXT_X - 4);
  lv_obj_set_style_text_align(icon, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(icon, LV_ALIGN_LEFT_MID, 2, 0);
  return row;
}
static void set(lv_obj_t* row, const char* icon, const char* title, const char* sub, uint32_t ts, int unread, bool more) {
  rowSet(row, title, sub);
  setText(lv_obj_get_child(row, C_ICON), icon);
  char when[16];
  fmtWhen(when, sizeof(when), ts, s_prefs);
  lv_obj_t* w = lv_obj_get_child(row, C_WHEN);
  setText(w, when);
  rowBadge(row, unread, more, C_BADGE);
  const int32_t wide = innerW(row);
  if (wide < 0) return;
  lv_obj_t* b = lv_obj_get_child(row, C_BADGE);
  if (b && lv_obj_get_style_align(b, LV_PART_MAIN) != LV_ALIGN_BOTTOM_RIGHT) {   // just made: beside the text, clear of the time over it
    lv_obj_set_height(b, 16);
    lv_obj_set_style_pad_hor(b, 6, 0);
    lv_obj_align(b, LV_ALIGN_BOTTOM_RIGHT, -theme::PAD, -4);
  }
  auto fit = [&](int child, int32_t taken) {
    const int32_t room = wide - TEXT_X - theme::PAD - taken;
    lv_obj_t* o = lv_obj_get_child(row, child);
    if (lv_obj_get_style_width(o, LV_PART_MAIN) != room) lv_obj_set_width(o, room);
  };
  fit(C_TITLE, when[0] ? labelW(w) + 8 : 0);
  fit(C_SUB, unread > 0 ? 44 : 0);
}

static void bind(lv_obj_t* row, intptr_t a) { s_ui->chatRow(row, a); }
static const vlist::Kind ROW = { ROW_H, make, bind };
}  // namespace chattabs

static void chatTabsFresh() { chattabs::s_tab = chattabs::ALL; }   // opened anew, not come back to
lv_obj_t* UITask::chatRows() const { return keysUi() ? chattabs::s_list : _body; }

void UITask::chatRow(lv_obj_t* row, intptr_t a) {
  using namespace chattabs;
  const MessageHistory& h = _core->history;
  const int i = indexOf(a);
  char title[64], sub[64] = "";
  if (kindOf(a) == CHANNEL) {
    ChannelDetails ch;
    if (!the_mesh.getChannel(i, ch)) ch.name[0] = '\0';
    textfit::fmt(title, sizeof(title), "%s%s%s", chanctl::favourite(_prefs, i) ? UI_SYMBOL_STAR " " : "", ch.name,
                 chanctl::notif(_prefs, i) == chanctl::NOTIF_MUTED ? "  " UI_SYMBOL_MUTE : "");
    uint32_t ts = 0;
    if (h.histCountForChannel(i) > 0) {
      const ChHistEntry& e = h.chAtPos(h.histEntryForChannel(i, 0));
      textfit::copy(sub, sizeof(sub), e.text);
      plainMentions(sub);
      ts = e.timestamp;
    }
    set(row, UI_SYMBOL_USERS, title, sub[0] ? sub : nullptr, ts, h.chUnread(i), h.chUnreadOverflow(i));
    return;
  }
  const uint8_t* key = kindOf(a) == ROOM ? s_room_rows[i] : s_dm_rows[i];
  const bool room = kindOf(a) == ROOM || s_dm_room[i];
  ContactInfo c;
  const bool known = MessageHistory::contactByPrefix(key, c);
  char name[48];
  contactName(key, name, sizeof(name));
  textfit::fmt(title, sizeof(title), "%s%s%s", known && contactctl::favourite(c) ? UI_SYMBOL_STAR " " : "", name,
               known && contactctl::notif(_prefs, c.id.pub_key) == contactctl::NOTIF_MUTED ? "  " UI_SYMBOL_MUTE : "");
  int pos = kindOf(a) == DIRECT ? s_dm_pos[i] : h.dmHistCountForContact(key) > 0 ? h.dmHistEntryForContact(key, 0) : -1;
  uint32_t ts = 0;
  if (pos >= 0) {
    const DmHistEntry& e = h.dmAtPos(pos);
    textfit::fmt(sub, sizeof(sub), "%s%s", e.outgoing ? TR("Me: ") : "", e.text);
    plainMentions(sub);
    ts = e.timestamp;
  } else {
    textfit::copy(sub, sizeof(sub), _core->rooms.isLoggedIn(key) ? TR("Logged in") : TR("Press to log in"));
  }
  int unread = 0;
  if (!room) unread = _core->dmUnread(key);
  else for (int r = 0; r < MessageHistory::DM_HIST_MAX; r++)
    if (s_dm_room[r] && !memcmp(s_dm_rows[r], key, 4)) { unread = s_dm_unread[r]; break; }
  set(row, room ? LV_SYMBOL_HOME : LV_SYMBOL_ENVELOPE, title, sub, ts, unread, !room && _core->dmUnreadOverflow(key));
}

// The tabs and the list of this screen (buildChats()).
void UITask::chatTabs(lv_obj_t* body) {
  using namespace chattabs;
  lv_obj_set_style_pad_row(body, 4, 0);
  const char* map[] = { TRC("chat tabs", "All"), TRC("chat tabs", "Channels"), TRC("chat tabs", "Direct"), TRC("chat tabs", "Rooms"), TRC("chat tabs", "New"), "" };   // copied by segmented()
  s_tabs = segmented(body, map, s_tab, LV_PCT(100), theme::TAB_H, theme::SURFACE);
  ((const char**)lv_buttonmatrix_get_map(s_tabs))[FRESH] = s_new;   // its text changes as messages come
  s_new[0] = '\0';
  lv_obj_add_event_cb(s_tabs, onTab, LV_EVENT_VALUE_CHANGED, NULL);
  s_list = scrollList(body);
  lv_obj_set_style_pad_row(s_list, GAP, 0);
  vlist::attach(s_list);
  const bool fav = _prefs && (s_tab == CHANNELS ? _prefs->ch_fav_only : _prefs->room_fav_only);
  if (_header && (s_tab == CHANNELS || s_tab == ROOMS)) {   // among the options
    const int which = s_tab == CHANNELS ? CF_CHANNELS : CF_ROOMS;
    lv_obj_t* c = choiceCreate(_header, TR("All\nFavourites"), fav ? 1 : 0, which == CF_CHANNELS ? TR("Channels") : TR("Rooms"));
    toOptions(c, true, which == CF_CHANNELS ? TR("Channels") : TR("Rooms"));
    lv_obj_add_event_cb(c, onChatFilter, LV_EVENT_VALUE_CHANGED, (void*)(uintptr_t)(which | (fav ? 0x100 : 0)));
  }
}

void UITask::chatTab() { buildChats(); }

void UITask::fillChatTabs() {
  using namespace chattabs;
  const MessageHistory& h = _core->history;
  char t[sizeof(s_new)];
  const int fresh = unreadTotal();
  if (fresh > 0) textfit::fmt(t, sizeof(t), "%s %d%s", TRC("chat tabs", "New"), LV_MIN(fresh, 99), fresh > 99 ? "+" : "");
  else textfit::copy(t, sizeof(t), TRC("chat tabs", "New"));
  if (strcmp(t, s_new)) {
    strcpy(s_new, t);
    tabsLook(s_tabs);
    lv_obj_invalidate(s_tabs);
  }

  // Who there are messages with, the newest first; the rooms' unread are the
  // newest posts among all of them (one count for the lot, DmUnreadTable.h).
  int rows = 0, posts = _core->roomUnread();
  memset(s_dm_room, 0, sizeof(s_dm_room));
  for (int j = 0; j < h.dmHistCount(); j++) {
    const int pos = h.dmHistPosNewest(j);
    const DmHistEntry& e = h.dmAtPos(pos);
    int r = 0;
    while (r < rows && memcmp(s_dm_rows[r], e.prefix, 4)) r++;
    if (r == rows) {
      if (rows == MessageHistory::DM_HIST_MAX) break;
      ContactInfo c;
      s_dm_known[r] = MessageHistory::contactByPrefix(e.prefix, c);
      s_dm_room[r] = s_dm_known[r] && c.type == ADV_TYPE_ROOM;
      memcpy(s_dm_rows[r], e.prefix, 4);
      s_dm_pos[r] = (uint16_t)pos;
      s_dm_unread[r] = s_dm_room[r] ? 0 : _core->dmUnread(e.prefix);
      rows++;
    }
    if (s_dm_room[r] && !e.outgoing && posts > 0) { posts--; s_dm_unread[r]++; }
  }

  vlist::begin(s_list);
  auto note = [&](const char* text) { vlist::own(s_list, noteLabel(s_list, text)); };
  const bool rooms_fav = _prefs && _prefs->room_fav_only;
  uint8_t order[MAX_GROUP_CHANNELS];
  int n = 0;
  if (s_tab == ALL || s_tab == FRESH) {
    struct Conv { uint32_t ts; intptr_t arg; };
    static PSRAM_BSS Conv conv[MAX_GROUP_CHANNELS + MessageHistory::DM_HIST_MAX];
    auto put = [&](uint32_t ts, intptr_t arg) {   // the newest first
      int at = n++;
      for (; at > 0 && conv[at - 1].ts < ts; at--) conv[at] = conv[at - 1];
      conv[at] = { ts, arg };
    };
    const int chans = chanctl::order(_prefs, h, order, s_tab == ALL && _prefs && _prefs->ch_fav_only);
    for (int k = 0; k < chans; k++) {
      const int i = order[k];
      if (s_tab == FRESH ? !h.chUnread(i) : !h.histCountForChannel(i)) continue;
      put(h.histCountForChannel(i) ? h.chAtPos(h.histEntryForChannel(i, 0)).timestamp : 0, argOf(CHANNEL, i));
    }
    for (int r = 0; r < rows; r++) {
      ContactInfo c;
      if (s_tab == FRESH ? !s_dm_unread[r] : s_dm_room[r] && rooms_fav && MessageHistory::contactByPrefix(s_dm_rows[r], c) && !contactctl::favourite(c)) continue;
      put(h.dmAtPos(s_dm_pos[r]).timestamp, argOf(DIRECT, r));
    }
    for (int k = 0; k < n; k++) vlist::add(s_list, &ROW, conv[k].arg);
    if (s_tab == ALL)   // the channels nothing was said on
      for (int k = 0; k < chans; k++) if (!h.histCountForChannel(order[k])) { vlist::add(s_list, &ROW, argOf(CHANNEL, order[k])); n++; }
    if (!n) note(s_tab == FRESH ? TR("No new messages") : TR("None yet. Start one from the options."));
  } else if (s_tab == CHANNELS) {
    n = chanctl::order(_prefs, h, order, _prefs && _prefs->ch_fav_only);
    for (int k = 0; k < n; k++) vlist::add(s_list, &ROW, argOf(CHANNEL, order[k]));
    if (!n) note(_prefs && _prefs->ch_fav_only ? TR("No favourite channels") : TR("None yet. Start one from the options."));
  } else if (s_tab == DIRECTS) {
    for (int r = 0; r < rows; r++) if (!s_dm_room[r]) { vlist::add(s_list, &ROW, argOf(DIRECT, r)); n++; }
    if (!n) note(TR("None yet. Start one from the options."));
  } else {
    const bool fav_first = !_prefs || _prefs->fav_sort;
    int nrooms = 0;
    for (int pass = fav_first ? 0 : 1; pass < 2; pass++) {
      for (int i = 0, total = the_mesh.getNumContacts(); i < total && nrooms < ROOM_ROWS_MAX; i++) {
        ContactInfo c;
        if (!the_mesh.getContactByIdx(MAX_ANON_CONTACTS + i, c) || c.type != ADV_TYPE_ROOM) continue;
        const bool fav = contactctl::favourite(c);
        if ((rooms_fav && !fav) || (fav_first && fav != (pass == 0))) continue;
        memcpy(s_room_rows[nrooms], c.id.pub_key, PUB_KEY_SIZE);
        vlist::add(s_list, &ROW, argOf(ROOM, nrooms++));
      }
    }
    if (!nrooms) note(rooms_fav ? TR("No favourite rooms") : TR("No room servers known"));
  }
  vlist::end(s_list);
}
