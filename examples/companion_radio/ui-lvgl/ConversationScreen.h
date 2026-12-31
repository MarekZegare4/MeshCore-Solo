#pragma once
#include "../TextFit.h"
// Conversations beyond plain sending -- ui-new's Messages extras:
//  - room servers: opening one logs in first (the saved password silently, else
//    a password popup), then the thread shows each post under its author;
//  - conversation options (hold a DM / room row, or the ⚙ in its thread):
//    alerts and favourite for a contact; favourite, log in again / log out
//    for a room;
//  - message actions (hold a bubble): reply ("@[name] " in the compose field),
//    the path it came by / the repeaters that relayed it, set as target;
//  - the favourites-only filters of the Chats sections and the contact picker.
// Logic in the UI Core: RoomSessions (logins), contactctl (prefs, reply
// prefix, room post author, path hops), shared with ui-new.
//
// Single-TU fragment: included at the end of ui-lvgl/UITask.cpp (uses the
// thread's s_msg_meta).

namespace convview {

enum : uint8_t { A_FAV, A_READ, A_LOGIN, A_LOGOUT, A_PIN, A_DELETE };
enum : uint8_t { M_REPLY, M_TARGET, M_ROUTE, M_RESEND, M_EDIT };

static uint8_t s_key[PUB_KEY_SIZE];     // the conversation the popup is about
static uint8_t s_login_key[PUB_KEY_SIZE];
static bool s_login_wait = false;       // open the room once this login answers
static lv_obj_t* s_fav_btn = nullptr;
static int s_del_ch = -1;               // the Delete popup's channel, -1: the contact s_del_key
static uint8_t s_del_key[PUB_KEY_SIZE];
static int s_msg = -1;                  // s_msg_meta index the message popup is about
static uint32_t s_msg_key = 0;          // ...and its key: a message coming in moves the rows under an open popup
// The message popup kept up to date (messagePopupTick): its overlay while
// open, the message (by time), its "when" line and what else it shows.
static lv_obj_t* s_msg_overlay = nullptr;
static lv_obj_t* s_msg_when = nullptr;
static uint32_t s_msg_state = 0;

// "14:05  -  12s ago  -  2 hops": when it came and, incoming, how far.
static void whenText(char* when, size_t n, uint32_t ts, uint8_t packed, bool own, const NodePrefs* prefs) {
  char age[16];
  uint32_t now = rtc_clock.getCurrentTime();
  geo::fmtAgeShort(age, sizeof(age), now, ts ? ts : now);
  struct tm ti;
  if (localTime(prefs, ti, ts)) {
    char clk[12];
    fmtClock(clk, sizeof(clk), ti, prefs, true);
    if (clockBehind(now, ts)) {   // the clock isn't set yet: the date instead of an age
      char date[32];
      fmtDate(date, sizeof(date), ti);
      snprintf(when, n, "%s  %s", date, clk);
    } else textfit::fmt(when, n, TR("%s  -  %s ago"), clk, age);
  } else {
    textfit::fmt(when, n, TR("%s ago"), age);
  }
  if (!own) {   // incoming: how far it came, on the same line
    uint8_t hops = contactctl::hopCount(packed);
    size_t o = strlen(when);
    if (hops > 0) textfit::fmt(when + o, n - o, TRP("  -  %u hop", "  -  %u hops", hops), hops);
    else textfit::copy(when + o, n - o, TR("  -  0 hops"));
  }
}


}  // namespace convview

static void onConvAction(lv_event_t* e) { s_ui->conversationAction((uint8_t)(uintptr_t)lv_event_get_user_data(e)); }
static void onConvMelody(lv_event_t* e) {
  s_ui->conversationMelody(choiceSelected((lv_obj_t*)lv_event_get_target(e)));
}
static void onConvNotif(lv_event_t* e) {
  s_ui->conversationNotif(choiceSelected((lv_obj_t*)lv_event_get_target(e)));
}
static void onMsgAction(lv_event_t* e) {
  s_ui->messageAction((uint8_t)(uintptr_t)lv_event_get_user_data(e), lv_obj_get_child((lv_obj_t*)lv_event_get_current_target(e), 0));
}
static void onRoomLoginKb(lv_event_t* e) { s_ui->roomLoginDone(lv_event_get_code(e) == LV_EVENT_READY); }

static void onDMRowHold(lv_event_t* e) {
  intptr_t r = vlist::arg(e);
  if (r < 0 || !s_dm_known[r]) return;   // no options for who isn't a contact
  lv_indev_wait_release(lv_indev_active());   // the hold isn't also a tap that opens it
  s_ui->conversationMenu(s_dm_rows[r]);
}
static void onRoomRow(lv_event_t* e) {
  intptr_t r = vlist::arg(e);
  if (r >= 0) s_ui->openRoom(s_room_rows[r]);
}
static void onRoomRowHold(lv_event_t* e) {
  intptr_t r = vlist::arg(e);
  if (r < 0) return;
  lv_indev_wait_release(lv_indev_active());
  s_ui->conversationMenu(s_room_rows[r]);
}
static void onConvThreadMenu(lv_event_t* e) { (void)e; s_ui->conversationMenu(nullptr); }
static void onMsgHold(lv_event_t* e) {
  lv_indev_wait_release(lv_indev_active());
  s_ui->messageMenu(threadRowOf((lv_obj_t*)lv_event_get_current_target(e)));
}
static void onChatFilter(lv_event_t* e) {   // (chatFilterChoice) the other one picked: flipped
  const uintptr_t u = (uintptr_t)lv_event_get_user_data(e);
  if ((choiceSelected((lv_obj_t*)lv_event_get_target(e)) == 1) != ((u & 0x100) != 0)) s_ui->toggleChatFilter((uint8_t)(u & 0xFF));
}

// ── Rooms ─────────────────────────────────────────────────────────────────────

void UITask::openRoom(const uint8_t* pub_key) {
  using namespace convview;
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  ContactInfo ci;
  if (!MessageHistory::contactByPrefix(pub_key, ci)) return;
  switch (_core->rooms.open(ci)) {
    case RoomSessions::OPEN_NOW:
      _core->clearRoomUnread();
      openDM(ci.id.pub_key);
      break;
    case RoomSessions::LOGGING_IN:   // saved password: opens when the room answers
      memcpy(s_login_key, ci.id.pub_key, PUB_KEY_SIZE);
      s_login_wait = true;
      showToast(i18n::Join(LV_SYMBOL_REFRESH "  ", TR("Logging in...")), 8000);
      break;
    case RoomSessions::NEED_PASSWORD:
      roomLoginPopup(ci.id.pub_key);
      break;
    default:
      showToast(TR("Login failed - not sent"));
      break;
  }
}

void UITask::roomLoginPopup(const uint8_t* pub_key) {
  using namespace convview;
  ContactInfo ci;
  if (!MessageHistory::contactByPrefix(pub_key, ci)) return;
  memcpy(s_login_key, ci.id.pub_key, PUB_KEY_SIZE);
  TextEntry t = { ci.name, onRoomLoginKb };
  t.hint = TR("Room password (may be empty)");
  t.password = true;
  t.max_bytes = 15;
  navTextEntry(t);
}

void UITask::roomLoginDone(bool ok) {
  using namespace convview;
  ContactInfo ci;
  if (!ok || !_nav_ta || !MessageHistory::contactByPrefix(s_login_key, ci)) { navClosePopup(); return; }
  bool sent = _core->rooms.login(ci, lv_textarea_get_text(_nav_ta));
  navClosePopup();
  s_login_wait = sent;
  showToast(sent ? i18n::Join(LV_SYMBOL_REFRESH "  ", TR("Logging in...")) : TR("Login failed - not sent"), sent ? 8000 : 2500);
}

// From loop(), on any screen: a login answer (or its timeout).
void UITask::roomPoll() {
  using namespace convview;
#if FEAT_KID_MODE
  if (kidModeActive()) { s_login_wait = false; return; }
#endif
  uint8_t key[4];
  RoomSessions::Outcome o = _core->rooms.take(key);
  if (o == RoomSessions::NONE) return;
  bool mine = s_login_wait && memcmp(key, s_login_key, 4) == 0;
  if (mine) s_login_wait = false;
  bool picking = (_screen == SCR_CHATS || _screen == SCR_HOME) && !_nav_overlay && !locked();   // where it was tapped
  if (o == RoomSessions::LOGGED_IN) {
    showToast(TR("Logged in"), 1200);
    if (mine && picking) { _core->clearRoomUnread(); openDM(s_login_key); }
    else if (_screen == SCR_CHATS && !_nav_overlay) refreshChats();
  } else if (o == RoomSessions::LOGIN_FAILED) {
    showToast(TR("Login failed - wrong password?"), 3000);
    if (mine && picking) roomLoginPopup(s_login_key);
  } else {
    showToast(TR("No answer from the room"), 3000);
  }
}

// ── Conversation options ──────────────────────────────────────────────────────

void UITask::conversationMenu(const uint8_t* pub_key) {
  using namespace convview;
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  ContactInfo ci;
  if (!MessageHistory::contactByPrefix(pub_key ? pub_key : _thread_key, ci)) return;
  memcpy(s_key, ci.id.pub_key, PUB_KEY_SIZE);
  lv_obj_t* panel = navPopupPanel(ci.name, false);
  bool room = ci.type == ADV_TYPE_ROOM;

  if (!room) {
    lv_obj_t* g = group(panel, nullptr);
    choiceRow(g, TR("Alerts"), nullptr, TR("Default\nMuted\nAlways\nUntil read"), contactctl::notif(_prefs, ci.id.pub_key), onConvNotif);
    choiceRow(g, TR("Sound"), nullptr, TR("Default\nMelody 1\nMelody 2"), contactctl::melody(_prefs, ci.id.pub_key), onConvMelody);
  } else {
    bool in = _core->rooms.isLoggedIn(ci.id.pub_key);
    lv_obj_t* st = label(panel, in ? i18n::Join(LV_SYMBOL_OK "  ", TR("Logged in: you can post"))
                                   : TR("Not logged in this session"), THEME_FONT_SMALL, in ? theme::OK : theme::TEXT_MUTED);
    lv_obj_set_width(st, LV_PCT(100));
  }

  lv_obj_t* acts = buttonBar(panel);
  s_fav_btn = barButton(acts, i18n::Join(UI_SYMBOL_STAR " ", TR("Fav")), onConvAction, A_FAV);
  styleSelected(s_fav_btn, contactctl::favourite(ci));
  if (!room && _core->dmUnread(ci.id.pub_key) > 0) barButton(acts, i18n::Join(LV_SYMBOL_OK " ", TR("Read")), onConvAction, A_READ, false);
  barButton(acts, UI_SYMBOL_TACK, onConvAction, A_PIN, favslots::findContact(_prefs, ci.id.pub_key) >= 0, TR("Pin to Home"));
  if (room) {
    barButton(acts, i18n::Join(UI_SYMBOL_KEY " ", TR("Login")), onConvAction, A_LOGIN, false);
    if (_core->rooms.isLoggedIn(ci.id.pub_key)) barButton(acts, i18n::Join(LV_SYMBOL_CLOSE " ", TR("Logout")), onConvAction, A_LOGOUT, false);
  }
  barButton(acts, LV_SYMBOL_TRASH, onConvAction, A_DELETE, false, TR("Delete"));
}

// Delete on a channel (ch >= 0), a contact or a room: which goes, itself or
// its messages (UiCore::DeleteWhat, a button each).
static void onDeleteWhat(lv_event_t* e) { s_ui->deletePicked((uint8_t)(uintptr_t)lv_event_get_user_data(e)); }
void UITask::deletePopup(int ch, const uint8_t* pub_key) {
  using namespace convview;
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  char title[48], name[33] = "";
  if (ch >= 0) {
    ChannelDetails cd;
    if (!the_mesh.getChannel(ch, cd)) return;
    textfit::copy(name, sizeof(name), cd.name);
  } else {
    memcpy(s_del_key, pub_key, PUB_KEY_SIZE);
    contactName(s_del_key, name, sizeof(name));
  }
  s_del_ch = ch;
  textfit::fmt(title, sizeof(title), TR("Delete: %s"), name);
  lv_obj_t* panel = navPopupPanel(title, false);
  confirmBody(panel, TR("Deleted messages can't be brought back."), TR("Messages only"), onDeleteWhat, UiCore::DEL_MESSAGES);
  dangerButton(panel, ch >= 0 ? TR("Channel only") : TR("Contact only"), onDeleteWhat, UiCore::DEL_ONLY);
  dangerButton(panel, TR("Both"), onDeleteWhat, UiCore::DEL_BOTH);
}
void UITask::deletePicked(uint8_t what) {
  using namespace convview;
  const bool ok = s_del_ch >= 0 ? _core->deleteChannel(s_del_ch, what) : _core->deleteContact(s_del_key, what);
  navClosePopup();
  if (!ok) {
    showToast(TR("Not deleted"), 3000);
  } else if (what == UiCore::DEL_MESSAGES) {
    showToast(TR("Messages deleted"), 1500);
    if (_screen == SCR_CHATS) refreshChats();
    else if (_screen == SCR_THREAD) {   // empty now
      if (_thread_is_channel) openChannel(_thread_channel);
      else { uint8_t key[PUB_KEY_SIZE]; memcpy(key, _thread_key, sizeof(key)); openDM(key); }
    }
  } else if (_screen == SCR_NODE) {
    _screen = SCR_NEARBY;
    buildNearby();
  } else {
    showChats();
  }
}

void UITask::conversationNotif(int v) {
  if (!_prefs || v < 0 || v > 2) return;
  contactctl::setNotif(_prefs, convview::s_key, (uint8_t)v);
  prefsSave();
}

void UITask::conversationAction(uint8_t act) {
  using namespace convview;
  ContactInfo ci;
  if (!MessageHistory::contactByPrefix(s_key, ci)) { navClosePopup(); return; }
  switch (act) {
    case A_FAV: {
      bool on = !contactctl::favourite(ci);
      if (!contactctl::setFavourite(ci.id.pub_key, on)) break;
      if (s_fav_btn) styleSelected(s_fav_btn, on);
      showToast(on ? TR("Added to favourites") : TR("Removed from favourites"), 1200);
      if (_screen == SCR_CHATS) {   // star / filter
        refreshChats();
        if (!_nav_overlay) conversationMenu(s_key);   // built anew: the menu with it
      }
      break;
    }
    case A_READ:
      _core->clearDMUnread(ci.id.pub_key);
      navClosePopup();
      if (_screen == SCR_CHATS) refreshChats();
      break;
    case A_LOGIN:
      roomLoginPopup(ci.id.pub_key);
      break;
    case A_PIN:
      pinPopup(false, 0, ci.id.pub_key);   // DeviceScreen.h
      break;
    case A_DELETE:
      deletePopup(-1, ci.id.pub_key);
      break;
    case A_LOGOUT:
      _core->rooms.logout(ci.id.pub_key);
      navClosePopup();
      showToast(TR("Logged out - password forgotten"), 2000);
      if (_screen == SCR_THREAD) showChats();
      else if (_screen == SCR_CHATS) buildChats();
      break;
  }
}

// ── Message actions ───────────────────────────────────────────────────────────

// One stop on the path diagram: a dot on a vertical line (the line runs on to
// the next stop unless `last`), the name beside it, what it is on the right.
static void pathStop(lv_obj_t* parent, const char* name, const char* role, bool first, bool last,
                     uint32_t col, bool end) {
  lv_obj_t* row = lv_obj_create(parent);
  lv_obj_remove_style_all(row);
  lv_obj_set_clickable(row, false);
  const int32_t h = LV_MAX(22, lv_font_get_line_height(THEME_FONT_BODY));
  lv_obj_set_size(row, LV_PCT(100), h);
  lv_obj_set_scrollable(row, false);
  if (!first || !last) {
    lv_obj_t* line = lv_obj_create(row);
    lv_obj_remove_style_all(line);
    lv_obj_set_style_bg_color(line, lv_color_hex(theme::TEXT_MUTED), 0);
    lv_obj_set_style_bg_opa(line, LV_OPA_50, 0);
    lv_obj_set_size(line, 2, first || last ? h / 2 : h);
    lv_obj_set_pos(line, 6, first ? h / 2 : 0);
  }
  lv_obj_t* dot = lv_obj_create(row);
  lv_obj_remove_style_all(dot);
  lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(dot, lv_color_hex(end ? col : theme::SURFACE), 0);
  lv_obj_set_style_border_color(dot, lv_color_hex(col), 0);
  lv_obj_set_style_border_width(dot, end ? 0 : 2, 0);
  lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_size(dot, end ? 10 : 8, end ? 10 : 8);
  lv_obj_align(dot, LV_ALIGN_LEFT_MID, end ? 2 : 3, 0);
  lv_obj_t* t = label(row, name, end ? THEME_FONT_BODY : THEME_FONT_SMALL, theme::TEXT);
  oneLine(t);
  lv_obj_set_width(t, 190);
  lv_obj_align(t, LV_ALIGN_LEFT_MID, 22, 0);
  if (role && role[0]) lv_obj_align(label(row, role, THEME_FONT_SMALL, theme::TEXT_MUTED), LV_ALIGN_RIGHT_MID, 0, 0);
}

// The stops of a path, in a box that scrolls once there are many (up to 64 hops).
static lv_obj_t* pathDiagram(lv_obj_t* panel) {
  lv_obj_t* diag = lv_obj_create(panel);
  lv_obj_remove_style_all(diag);
  lv_obj_set_size(diag, LV_PCT(100), LV_SIZE_CONTENT);
  lv_obj_set_style_max_height(diag, 5 * 22, 0);
  lv_obj_set_style_pad_right(diag, 6, 0);   // the roles clear this box's own scrollbar
  lv_obj_set_flex_flow(diag, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_scroll_dir(diag, LV_DIR_VER);
  return diag;
}

void UITask::messageMenu(int idx) {
  using namespace convview;
  if (idx < 0 || idx >= s_msg_meta_n) return;
  const MsgMeta& m = s_msg_meta[idx];
  s_msg = idx;
  s_msg_key = s_th_rows[idx].key;
  lv_obj_t* panel = navPopupPanel(m.own ? TR("My message") : (m.from[0] ? m.from : TR("Message")), false);

  const MessageHistory& h = _core->history;
  uint8_t packed = 0; const uint8_t* path = nullptr; bool relay = false;
  uint32_t ts = 0; const char* body = "";
  AckState dm_st = ACK_NONE;
  if (m.pos >= 0) {
    if (m.channel) {
      const ChHistEntry& e = s_th_ch[m.pos];
      packed = e.path_len; path = e.path; relay = m.own; ts = e.timestamp;
      const char* sep = strstr(e.text, ": ");
      body = sep ? sep + 2 : e.text;
    } else {
      const DmHistEntry& e = s_th_dm[m.pos];
      packed = e.path_len; path = e.path; ts = e.timestamp; body = e.text;
      if (e.outgoing) dm_st = h.dmEffectiveStatus(e);
      else {
        ContactInfo tc;   // a room post is filed "Author: text"
        if (MessageHistory::contactByPrefix(_thread_key, tc) && tc.type == ADV_TYPE_ROOM) {
          const char* sep = strstr(e.text, ": ");
          if (sep) body = sep + 2;
        }
      }
    }
  }

  // The message itself, quoted short, and when.
  char quote[MAX_TEXT_LEN + 1];
  snprintf(quote, sizeof(quote), "%s", body);
  plainMentions(quote);
  lv_obj_t* q = label(panel, quote, THEME_FONT_SMALL, theme::TEXT);
  lv_label_set_long_mode(q, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_width(q, LV_PCT(100));
  lv_obj_set_style_max_height(q, 34, 0);   // two lines
  lv_obj_set_style_border_side(q, LV_BORDER_SIDE_LEFT, 0);
  lv_obj_set_style_border_width(q, 2, 0);
  lv_obj_set_style_border_color(q, lv_color_hex(m.own ? theme::ACCENT : theme::SURFACE_2), 0);
  lv_obj_set_style_pad_left(q, 8, 0);
  char when[64];
  whenText(when, sizeof(when), ts, packed, m.own, _prefs);
  uint8_t hops = contactctl::hopCount(packed);
  s_msg_when = label(panel, when, THEME_FONT_SMALL, theme::TEXT_MUTED);
  s_msg_overlay = _nav_overlay;
  lv_obj_add_event_cb(s_msg_overlay, [](lv_event_t* e) {   // a later popup may get the same address
    if (lv_event_get_target(e) == s_msg_overlay) s_msg_overlay = s_msg_when = nullptr;
  }, LV_EVENT_DELETE, NULL);
  s_msg_state = packed | (uint32_t)dm_st << 8;

  if (m.own && !m.channel) {   // a DM we sent: its end-to-end delivery, in words
    const char* sym = ""; const char* st = TR("Sent"); uint32_t col = theme::TEXT_MUTED;
    switch (dm_st) {
      case ACK_OK:      sym = LV_SYMBOL_OK " "; st = TR("Delivered"); col = theme::OK; break;
      case ACK_FAIL:    sym = LV_SYMBOL_CLOSE " "; st = TR("Not delivered"); col = theme::FAIL; break;
      case ACK_PENDING: st = TR("Sending..."); break;
      default: break;
    }
    label(panel, i18n::Join(sym, st), THEME_FONT_BODY, col);
  } else if (relay) {   // our channel post: the repeaters heard passing it on
    char hd[48];
    if (hops > 0) textfit::fmt(hd, sizeof(hd), TRP("Heard %u repeater pass it on", "Heard %u repeaters pass it on", hops), hops);
    else textfit::copy(hd, sizeof(hd), TR("No repeater heard passing it on yet"));
    label(panel, hd, THEME_FONT_BODY, hops > 0 ? theme::OK : theme::TEXT_MUTED);
    if (hops > 0) {   // each one an echo of ours: a fan out from us, not a chain
      lv_obj_t* diag = pathDiagram(panel);
      pathStop(diag, the_mesh.getNodeName(), TR("you"), true, false, theme::ACCENT, true);
      for (uint8_t i = 0; i < hops; i++) {
        char nm[33];
        contactctl::hopName(packed, path, i, nm, sizeof(nm));
        pathStop(diag, nm, LV_SYMBOL_LOOP, false, i == hops - 1, theme::OK, false);
      }
    }
  } else {   // incoming: sender, each hop, then us
    lv_obj_t* diag = pathDiagram(panel);
    pathStop(diag, m.from[0] ? m.from : TR("Sender"), TR("sender"), true, false, theme::ACCENT, true);
    for (uint8_t i = 0; i < hops; i++) {
      char nm[33], role[24];
      contactctl::hopName(packed, path, i, nm, sizeof(nm));
      textfit::fmt(role, sizeof(role), TR("hop %u"), (unsigned)(i + 1));
      pathStop(diag, nm, role, false, false, theme::TEXT_MUTED, false);
    }
    pathStop(diag, the_mesh.getNodeName(), TR("you"), false, true, theme::OK, true);
  }

  bool can_reply = !m.own && m.from[0] && _compose_ta;
  // Ours: sent again as it went, or into the field to change first (a long
  // text that didn't get through needn't be typed again).
  const bool again = m.own && m.pos >= 0 && _compose_ta;
#if FEAT_KID_MODE
  const bool kid = kidModeActive();
  const bool route = !kid && HopRoute::has(body);   // a bot's {path} reply: the route on the map
  const bool can_target = !kid && m.loc >= 0;
#else
  const bool route = HopRoute::has(body);   // a bot's {path} reply: the route on the map
  const bool can_target = m.loc >= 0;
#endif
  if (!can_reply && !again && !can_target && !route) return;
  lv_obj_t* acts = buttonBar(panel);
  if (can_reply) barButton(acts, i18n::Join(LV_SYMBOL_EDIT " ", TR("Reply")), onMsgAction, M_REPLY, false);
  if (again) {
    barButton(acts, i18n::Join(LV_SYMBOL_REFRESH " ", TR("Send again")), onMsgAction, M_RESEND, false);
    barButton(acts, i18n::Join(LV_SYMBOL_EDIT " ", TR("Edit")), onMsgAction, M_EDIT, false);
  }
  if (can_target) barButton(acts, i18n::Join(UI_SYMBOL_COMPASS " ", TR("Set as target")), onMsgAction, M_TARGET, false);
  if (route) barButton(acts, i18n::Join(UI_SYMBOL_MAP " ", TR("Path")), onMsgAction, M_ROUTE, false);
}

// The row the popup's message is in now, by its key: with the page full, a
// message coming in drops the oldest off the top and every row moves up one.
// -1: gone from the page.
static int msgRow() {
  using namespace convview;
  for (int r = 0; r < s_th_rows_n && r < s_msg_meta_n; r++)
    if (s_th_rows[r].key == s_msg_key) return r;
  return -1;
}

// The open message popup, every half second on a conversation: the age in
// its "when" line, and opened anew when the repeaters heard passing it on or
// its delivery change.
void UITask::messagePopupTick() {
  using namespace convview;
  if (!s_msg_overlay || _nav_overlay != s_msg_overlay) return;
  const MessageHistory& h = _core->history;
  const int i = msgRow();
  if (i >= 0 && s_msg_meta[i].pos >= 0) {
    const MsgMeta& m = s_msg_meta[i];
    uint32_t ts, state;
    uint8_t packed;
    if (m.channel) {
      const ChHistEntry& e = s_th_ch[m.pos];
      ts = e.timestamp; packed = e.path_len; state = packed | (uint32_t)ACK_NONE << 8;
    } else {
      const DmHistEntry& e = s_th_dm[m.pos];
      ts = e.timestamp; packed = e.path_len;
      state = packed | (uint32_t)(e.outgoing ? h.dmEffectiveStatus(e) : ACK_NONE) << 8;
    }
    if (state != s_msg_state) { messageMenu(i); return; }
    char when[64];
    whenText(when, sizeof(when), ts, packed, m.own, _prefs);
    setText(s_msg_when, when);
  }
}

// `lbl`: the tapped button's label.
void UITask::messageAction(uint8_t act, lv_obj_t* lbl) {
  using namespace convview;
  s_msg = msgRow();
  if (s_msg < 0) { navClosePopup(); return; }
  const MsgMeta& m = s_msg_meta[s_msg];
  // The text as it went: a channel post is filed "Me: ...", a DM as sent.
  char text[MSG_TEXT_BUF] = "";
  if ((act == M_RESEND || act == M_EDIT) && m.pos >= 0) {
    const char* t = m.channel ? s_th_ch[m.pos].text : s_th_dm[m.pos].text;
    if (m.channel && strncmp(t, "Me: ", 4) == 0) t += 4;
    snprintf(text, sizeof(text), "%s", t);
  }
  // Something else already typed: Edit takes its place only on a second tap.
  if (act == M_EDIT && _compose_ta) {
    const char* typed = lv_textarea_get_text(_compose_ta);
    if (typed[0] && strcmp(typed, text) != 0 && !tapConfirmed(lbl, TR("Replace?"))) return;
  }
  navClosePopup();
  if (act == M_REPLY && _compose_ta) {
    char pre[40];
    contactctl::replyPrefix(m.from, pre, sizeof(pre));
    // Before what's typed already, which stays.
    if (strncmp(lv_textarea_get_text(_compose_ta), pre, strlen(pre)) != 0) {
      lv_textarea_set_cursor_pos(_compose_ta, 0);
      lv_textarea_add_text(_compose_ta, pre);
      if (strncmp(lv_textarea_get_text(_compose_ta), pre, strlen(pre)) != 0) showToast(TR("No room for the name"));   // onComposeInsert
    }
    lv_textarea_set_cursor_pos(_compose_ta, LV_TEXTAREA_CURSOR_LAST);
    setKeyboardVisible(true);
  } else if (act == M_TARGET && m.loc >= 0 && m.loc < s_msg_loc_n) {
#if FEAT_KID_MODE
    if (kidModeActive()) return;
#endif
    const MsgLoc& l = s_msg_locs[m.loc];
    navSetTarget(0, nullptr, l.lat, l.lon, l.label);   // a place snapshotted from the text
    char msg[48];
    textfit::fmt(msg, sizeof(msg), TR("Target: %s"), l.label);
    showToast(msg);
  } else if ((act == M_RESEND || act == M_EDIT) && m.own && m.pos >= 0 && _compose_ta) {
    if (act == M_RESEND) {
      if (sendThreadText(text)) refreshThread();
    } else {
      lv_textarea_set_text(_compose_ta, text);
      setKeyboardVisible(true);
    }
  } else if (act == M_ROUTE && m.pos >= 0) {
#if FEAT_KID_MODE
    if (kidModeActive()) return;
#endif
    // The way our message went to whoever wrote this: from here, to them.
    const char* reply = m.channel ? s_th_ch[m.pos].text : s_th_dm[m.pos].text;
    int32_t lat = 0, lon = 0;
    const bool own = !m.channel && (_core->course.currentLocation(lat, lon) || _core->fixedPosition(lat, lon));   // a channel's: someone else's way
    if (!_core->hop_route.show(reply, own, lat, lon, m.channel ? nullptr : _thread_key, m.from)) return;
    if (_core->hop_route.points() == 0) { showToast(TR("None of its hops has a position")); _core->hop_route.close(); return; }
    _map_nodes = true;   // the nodes map (openMap(false)), with the route's bar
    _route_show = true;
    showMap(false);
    routeMapFrame();
  }
}

// ── Filters ───────────────────────────────────────────────────────────────────

void UITask::toggleChatFilter(uint8_t which) {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  if (!_prefs) return;
  switch (which) {
    case CF_CHANNELS: _prefs->ch_fav_only ^= 1; break;
    case CF_ROOMS:    _prefs->room_fav_only ^= 1; break;
    case CF_CONTACTS: _prefs->dm_show_all ^= 1; break;
  }
  prefsSave();
  if (_screen == SCR_CONTACTS) buildContacts(); else if (keysUi()) buildChats(); else refreshChats();
}
