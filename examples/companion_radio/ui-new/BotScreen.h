#pragma once
// Custom screen — not part of upstream UITask.cpp
// Included by UITask.cpp after KeyboardWidget.h is defined.

#include "../TextFit.h"
#include "InfoKit.h"
#include "TabBar.h"
#include "../ui-core/BotConfig.h"

class BotScreen : public UIScreen {
  UITask*    _task;
  NodePrefs* _prefs;

  // Categories are a circular tab bar in the header (shared geometry with
  // NearbyScreen's filter tabs and AdminScreen's category tabs — see
  // TabBar.h). LEFT/RIGHT switches tabs; UP/DOWN moves within the active
  // tab's rows; every value is edited via Enter. The rows and their NodePrefs
  // fields are the UI Core's table (ui-core/BotConfig.h, shared with ui-lvgl).
  typedef botcfg::Kind Kind;
  typedef botcfg::Row Row;
  static const Row& tabRow(int tab, int idx) { return botcfg::row(tab, idx); }

  uint8_t _tab;    // persists across visits, like NearbyScreen's _filter
  int  _sel;       // selected row index within the active tab
  int  _scroll;    // index of first visible row (managed by drawList in render)
  bool _dirty;

  // keyboard state (reused for trigger and reply fields)
  int             _kb_row;   // -1=off, else the row index (within the active tab) being edited
  KeyboardWidget* _kb;

  // Quiet-hours stepper: Enter on Quiet from/to enters this sub-mode (LEFT/
  // RIGHT is unavailable for +/- now that it switches tabs), where UP/DOWN
  // steps the hour and Enter/Cancel exits back to normal row browsing.
  int _stepper_row;  // -1=off, else the row index being stepped

  // Allowed rows: the commands list instead of the rows, over this target's mask.
  uint16_t* _cmd_off;
  int _cmd_sel, _cmd_scroll, _cmd_count;

  // channel/room counts (refreshed on enter) — just gate whether Enter opens
  // the (possibly empty) picker; the picker itself browses the real list, so
  // no local index cache is needed now that there's no LEFT/RIGHT quick-cycle.
  int _num_channels;
  int _num_rooms;

  void refreshChannels() {
    _num_channels = 0;
    ChannelDetails ch;
    for (int i = 0; i < MAX_GROUP_CHANNELS; i++)
      if (the_mesh.getChannel(i, ch) && ch.name[0] != '\0') _num_channels++;
  }

  void refreshRooms() {
    _num_rooms = 0;
    ContactInfo ci;
    int total = the_mesh.getNumContacts();
    // +MAX_ANON_CONTACTS: getContactByIdx() indexes the raw contacts[] table,
    // whose first MAX_ANON_CONTACTS slots are reserved anon-request entries
    // that getNumContacts() already excludes from its count (see
    // NearbyScreen.h's own contact scan, and MessagesScreen.h's
    // buildContactList(), for the same offset) -- without it this underrode
    // real room-server contacts by up to MAX_ANON_CONTACTS.
    for (int i = 0; i < total; i++)
      if (the_mesh.getContactByIdx(MAX_ANON_CONTACTS + i, ci) && ci.type == ADV_TYPE_ROOM) _num_rooms++;
  }

  // Header as a circular tab bar (shared geometry — see TabBar.h). `right_reserve`
  // keeps the reply counter (drawn after this call) clear of the rightmost tab.
  void drawTabBar(DisplayDriver& display, int right_reserve) {
    tabbar::draw(display, botcfg::TAB_LABELS, botcfg::TAB_COUNT, _tab, right_reserve);
  }

  int renderCommands(DisplayDriver& display) {
    drawScreenHeader(display, TR("Bot commands"));
    drawList(display, _cmd_count, _cmd_sel, _cmd_scroll, [&](int i, int y, bool sel, int reserve) {
      drawRowSelection(display, y, sel, reserve);
      info::listRow(display, y, botcmd::CMDS[i].label, (*_cmd_off & botcmd::flag(i)) ? "OFF" : "ON", sel, reserve);
      display.setColor(UIColor::primary_txt);
    });
    return 2000;
  }

  bool commandsInput(char c) {
    if (c == KEY_CANCEL) { _cmd_off = nullptr; return true; }
    if (c == KEY_UP)   { _cmd_sel = (_cmd_sel + _cmd_count - 1) % _cmd_count; return true; }
    if (c == KEY_DOWN) { _cmd_sel = (_cmd_sel + 1) % _cmd_count; return true; }
    if (c == KEY_ENTER || keyIsPrev(c) || keyIsNext(c)) {
      *_cmd_off ^= botcmd::flag(_cmd_sel);
      _dirty = true;
    }
    return true;
  }

public:
  BotScreen(UITask* task, NodePrefs* prefs, KeyboardWidget* kb)
    : _task(task), _prefs(prefs), _tab(botcfg::TAB_CHANNEL), _kb(kb) {}

  void onShow() override {
    // _tab persists across visits (like NearbyScreen's _filter) — only reset
    // the in-tab cursor and any open sub-mode.
    _sel        = 0;
    _scroll     = 0;
    _kb_row     = -1;
    _stepper_row = -1;
    _cmd_off    = nullptr;
    _dirty      = false;
    refreshChannels();
    refreshRooms();
  }

  int render(DisplayDriver& display) override {
    display.setTextSize(1);
    display.setColor(UIColor::primary_txt);

    if (_kb_row >= 0) {
      return _kb->render(display);
    }
    if (_cmd_off) return renderCommands(display);

    // Reply counter, right-aligned in the header — reserve its width from the
    // tab bar before drawing so a right-side tab can't run under it.
    uint16_t sent = the_mesh.botReplyCount();
    char cbuf[12];
    int  cw = 0;
    if (sent > 0) {
      snprintf(cbuf, sizeof(cbuf), "%u", (unsigned)sent);
      cw = display.getTextWidth(cbuf);
    }
    drawTabBar(display, sent > 0 ? cw + 2 : 0);
    if (sent > 0) {
      display.setCursor(display.width() - cw - 1, 0);
      display.print(cbuf);
      display.setColor(UIColor::primary_txt);
    }

    if (botcfg::isLog(_tab)) return renderLog(display);

    int n = botcfg::rowCount(_tab);
    int mq_delay = 0;
    drawList(display, n, _sel, _scroll, [&](int i, int y, bool sel, int reserve) {
      Row r = tabRow(_tab, i);
      drawRowSelection(display, y, sel, reserve);

      int cap;
      const char* txt = botcfg::text(_prefs, r.kind, cap);
      const uint8_t* fl = botcfg::flag(_prefs, r.kind);
      char name[32];
      const char* shown = "";
      if (fl) {
        shown = botcfg::isScope(r.kind) ? (*fl ? TR("Fav") : TR("All")) : (*fl ? "ON" : "OFF");
      } else if (txt) {
        shown = botcfg::shownText(txt, botcfg::isTrigger(r.kind));
      } else if (const uint16_t* off = botcfg::cmdOff(_prefs, r.kind)) {
        botcmd::shown(*off, botcfg::actionsOn(_prefs, r.kind), name, sizeof(name));
        shown = name;
      } else if (r.kind == botcfg::GAP) {
        shown = botcfg::GAP_LABELS[_prefs->bot_gap_idx];
      } else if (r.kind == botcfg::CH_SLOT) {
        shown = i18n::tr(botcfg::CH_SLOT_LABELS[botcfg::s_ch_slot]);
      } else if (r.kind == botcfg::CHANNEL || r.kind == botcfg::ROOM) {
        bool any = r.kind == botcfg::CHANNEL ? _num_channels > 0 : _num_rooms > 0;
        bool ok = r.kind == botcfg::CHANNEL ? botcfg::channelName(_prefs, name, sizeof(name))
                                            : botcfg::roomName(_prefs, name, sizeof(name));
        shown = !any ? TR("(none)") : !ok ? "?" : name;
      } else if (botcfg::isHour(r.kind)) {
        char hb[10];
        if (botcfg::quietOff(_prefs)) textfit::copy(hb, sizeof(hb), TR("Off"));
        else snprintf(hb, sizeof(hb), "%02d:00", botcfg::hour(_prefs, r.kind));
        // Bracket the value while the stepper sub-mode is open on this row,
        // as a visual cue that UP/DOWN now steps it instead of moving rows.
        if (_stepper_row == i) snprintf(name, sizeof(name), "[%s]", hb);
        else                   snprintf(name, sizeof(name), "%s", hb);
        shown = name;
      }
      int mqr = info::listRow(display, y, i18n::tr(r.label), shown, sel, reserve);
      if (mqr > 0) mq_delay = mqr;
      display.setColor(UIColor::primary_txt);
    });
    return mq_delay > 0 ? mq_delay : 2000;
  }

  // Log tab: the bot's replies, newest first, one line each (the selected
  // one scrolls to show the rest).
  int renderLog(DisplayDriver& display) {
    const BotLog& log = the_mesh.botLog();
    if (log.count() == 0) {
      display.drawTextCentered(display.width() / 2, display.height() / 2, TR("No replies yet"));
      return 2000;
    }
    int mq_delay = 0;
    drawList(display, log.count(), _sel, _scroll, [&](int i, int y, bool sel, int reserve) {
      drawRowSelection(display, y, sel, reserve);
      char line[200];
      botcfg::logLine(log.at(i), tzMinAt(_prefs, log.at(i).ts), line, sizeof(line));
      char filt[200];
      display.translateUTF8ToBlocks(filt, line, sizeof(filt));
      int r = display.drawTextEllipsized(2, y, display.width() - 2 - reserve, filt, sel);
      if (sel && r > 0) mq_delay = r;
      display.setColor(UIColor::primary_txt);
    });
    return mq_delay > 0 ? mq_delay : 2000;
  }

  // One button: a click walks the tab's rows, then on to the next tab.
  char stepKey() override {
    if (_kb_row >= 0 || _cmd_off || _stepper_row >= 0) return KEY_DOWN;
    const int n = botcfg::isLog(_tab) ? the_mesh.botLog().count() : botcfg::rowCount(_tab);
    return _sel + 1 < n ? KEY_DOWN : KEY_RIGHT;
  }
  char stepBackKey() override {
    if (_kb_row >= 0 || _cmd_off || _stepper_row >= 0) return KEY_UP;
    return _sel > 0 ? KEY_UP : KEY_LEFT;
  }
  EditMode editMode() override { return _stepper_row >= 0 && _kb_row < 0 ? EDIT_VALUE : EDIT_NONE; }

  bool handleInput(char c) override {
    bool up    = (c == KEY_UP);
    bool down  = (c == KEY_DOWN);
    bool enter = (c == KEY_ENTER);
    bool cancel = (c == KEY_CANCEL);

    if (_kb_row >= 0) {
      auto res = _kb->handleInput(c);
      if (res == KeyboardWidget::DONE) {
        Kind  k   = tabRow(_tab, _kb_row).kind;
        int   cap = 0;
        char* dst = botcfg::text(_prefs, k, cap);
        if (dst) { textfit::copy(dst, cap, _kb->buf); }
        _dirty  = true;
        _kb_row = -1;
      } else if (res == KeyboardWidget::CANCELLED) {
        _kb_row = -1;
      }
      return true;
    }

    if (_cmd_off) return commandsInput(c);

    if (_stepper_row >= 0) {
      uint8_t& h = botcfg::hour(_prefs, tabRow(_tab, _stepper_row).kind);
      if (up || keyIsNext(c))   { h = (h + 1) % 24;  _dirty = true; return true; }   // left/right: one button's edit
      if (down || keyIsPrev(c)) { h = (h + 23) % 24; _dirty = true; return true; }
      if (enter || cancel) { _stepper_row = -1; return true; }
      return true;  // swallow LEFT/RIGHT etc. while stepping
    }

    if (cancel) {
      _task->savePrefsIfDirty(_dirty);
      _task->leaveTool();
      return true;
    }
    if (keyIsPrev(c)) { tabbar::turn(_task->getDisplay(), botcfg::TAB_LABELS, _tab, -1); _tab = (_tab + botcfg::TAB_COUNT - 1) % botcfg::TAB_COUNT; _sel = _scroll = 0; return true; }
    if (keyIsNext(c)) { tabbar::turn(_task->getDisplay(), botcfg::TAB_LABELS, _tab, +1); _tab = (_tab + 1) % botcfg::TAB_COUNT;             _sel = _scroll = 0; return true; }

    int n = botcfg::isLog(_tab) ? the_mesh.botLog().count() : botcfg::rowCount(_tab);
    if (n == 0) return up || down || enter;
    // drawList() reclamps _scroll from _sel every render.
    if (up)   { _sel = (_sel > 0) ? _sel - 1 : n - 1; return true; }
    if (down) { _sel = (_sel < n - 1) ? _sel + 1 : 0; return true; }

    if (!enter) return false;
    if (botcfg::isLog(_tab)) return true;   // only read
    Kind k = tabRow(_tab, _sel).kind;

    if (uint8_t* fl = botcfg::flag(_prefs, k)) { *fl ^= 1; _dirty = true; return true; }
    if (uint16_t* off = botcfg::cmdOff(_prefs, k)) {
      _cmd_off = off;
      _cmd_count = botcmd::count(botcfg::actionsOn(_prefs, k));
      _cmd_sel = _cmd_scroll = 0;
      return true;
    }
    int cap = 0;
    if (char* txt = botcfg::text(_prefs, k, cap)) {
      _kb_row = _sel;
      _kb->begin(txt, cap - 1);
      _kb->prompt = botcfg::isTrigger(k) ? TR("Trigger") : TR("Reply");
      if (botcfg::isTrigger(k)) {
        _kb->clearPlaceholders();  // trigger is literal — placeholders never match
      } else {
        kbAddSensorPlaceholders(*_kb, &sensors);
        // Only meaningful in a bot reply (there's an actual triggering
        // sender/hop-count to fill them with) — not offered on the general
        // compose keyboard's own placeholder list.
        _kb->addPlaceholder("{name}");
        _kb->addPlaceholder("{hops}");
        _kb->addPlaceholder("{path}");
        _kb->addPlaceholder("{snr}");
        _kb->addPlaceholder("{dist}");
        _kb->addPlaceholder("{rssi}");
      }
      return true;
    }
    switch (k) {
      case botcfg::CHANNEL:
        // Full browsable channel picker (same experience as Live Share's "To"
        // row); which channel is *active* is the separate Enable row.
        if (_num_channels == 0) return false;
        _task->savePrefsIfDirty(_dirty);
        _task->pickBotChannelTarget();
        return true;
      case botcfg::ROOM:
        if (_num_rooms == 0) return false;
        _task->savePrefsIfDirty(_dirty);
        _task->pickBotRoomTarget();
        return true;
      case botcfg::QUIET_FROM:
      case botcfg::QUIET_TO:
        _stepper_row = _sel;
        return true;
      case botcfg::GAP:
        _prefs->bot_gap_idx = (_prefs->bot_gap_idx + 1) % NodePrefs::BOT_GAP_COUNT;
        _dirty = true;
        return true;
      case botcfg::CH_SLOT:   // the other channel bot: the rows below are its
        botcfg::s_ch_slot = (botcfg::s_ch_slot + 1) % NodePrefs::BOT_CH_SLOTS;
        return true;
      default: return false;
    }
  }
};
