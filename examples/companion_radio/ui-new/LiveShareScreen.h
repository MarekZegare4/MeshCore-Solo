#pragma once
// Live location sharing config tool. Tools › Live Share.
// One place for both directions of position sharing:
//   Track loc  — receive [LOC] shares from others (LiveTrackStore).
//   Auto share — periodically broadcast my own [LOC] to a channel/contact
//                while moving (movement-gated engine in UITask).
// Independent of (and able to run alongside) the 0-hop Auto-Advert. The
// one-shot "Share my pos" lives on the Map screen.
// Included by UITask.cpp after AutoAdvertScreen.h.

#include "../TextFit.h"
#include "InfoKit.h"
#include "../NodePrefs.h"
#include "icons.h"   // drawList (shared scrolling-list helper)
#include "PopupMenu.h"   // "GPS is off" before Auto share starts

class LiveShareScreen : public UIScreen {
  UITask*    _task;
  NodePrefs* _prefs;
  bool       _dirty  = false;
  int        _sel    = 0;
  int        _scroll = 0;
  bool       _picking = false;   // the target's picker is open (Messages)
  PopupMenu  _gps_ask;

  enum Kind : uint8_t { K_TRACK, K_AUTO, K_DURATION, K_TARGET, K_SCOPE, K_MOVE, K_GAP, K_HB };
  struct Row { Kind kind; const char* label; };
  static const int ROW_COUNT = 8;
  static Row rows(int i) {
    static const Row R[ROW_COUNT] = {
      { K_TRACK,  TRN("Track loc") },
      { K_AUTO,   TRN("Auto share") },
      { K_DURATION, TRN("Stop after") },
      { K_TARGET, TRN("To") },
      { K_SCOPE,  TRN("Scope") },
      { K_MOVE,   TRN("Move") },
      { K_GAP,    TRN("Min gap") },
      { K_HB,     TRN("Heartbeat") },
    };
    return R[i];
  }

public:
  LiveShareScreen(UITask* task, NodePrefs* prefs) : _task(task), _prefs(prefs) {}

  void onShow() override {
    if (!_picking) _sel = _scroll = 0;   // back from the target's picker: the same row
    _picking = _dirty = false;
    _gps_ask.active = false;
  }

  // Resolve the configured target's display name (channel name or contact name).
  void currentTargetName(char* buf, int n) {
    if (!_prefs) { textfit::copy(buf, n, TR("none")); return; }
    if (_prefs->loc_share_target_type == 0) {
      ChannelDetails ch;
      if (the_mesh.getChannel(_prefs->loc_share_channel_idx, ch) && ch.name[0])
        textfit::copy(buf, n, ch.name);
      else
        textfit::copy(buf, n, TR("none"));
    } else {
      ContactInfo* c = the_mesh.lookupContactByPubKey(_prefs->loc_share_dm_prefix, NodePrefs::FAVOURITE_PREFIX_LEN);
      if (c) textfit::copy(buf, n, c->name);
      else   textfit::copy(buf, n, TR("(contact?)"));
    }
  }

  void valueLabel(Kind k, char* buf, int n) {
    switch (k) {
      case K_TRACK:
        snprintf(buf, n, "%s", (_prefs && _prefs->track_shared_loc) ? "ON" : "OFF");
        break;
      case K_AUTO:
        snprintf(buf, n, "%s", (_prefs && _prefs->loc_share_enabled) ? "ON" : "OFF");
        break;
      case K_DURATION:
        snprintf(buf, n, "%u h", (unsigned)(NodePrefs::locShareDurationMins(_prefs ? _prefs->loc_share_duration_idx : 0) / 60));
        break;
      case K_TARGET:
        currentTargetName(buf, n);
        break;
      case K_SCOPE: {
        // 0 = follow the target; n>0 = scope-list index n-1 ("*" first).
        uint8_t v = _prefs ? _prefs->loc_share_scope : 0;
        const ScopeList& sl = the_mesh.scopeList();
        if (v == 0 || v > sl.count + 1) textfit::copy(buf, n, TR("Target"));
        else                            textfit::copy(buf, n, sl.name(v - 1));
        break;
      }
      case K_MOVE:
        geo::fmtThreshold(buf, n, NodePrefs::locShareMoveMeters(_prefs ? _prefs->loc_share_move_idx : 1), _prefs && _prefs->units_imperial);
        break;
      case K_GAP: {
        uint16_t s = NodePrefs::locShareIntervalSecs(_prefs ? _prefs->loc_share_interval_idx : 1);
        if (s < 60) snprintf(buf, n, "%u s", (unsigned)s);
        else        textfit::fmt(buf, n, TR("%u min"), (unsigned)(s / 60));
        break;
      }
      case K_HB: {
        uint16_t s = NodePrefs::locShareHeartbeatSecs(_prefs ? _prefs->loc_share_heartbeat_idx : 0);
        if (s == 0) textfit::copy(buf, n, TR("Off"));
        else        textfit::fmt(buf, n, TR("%u min"), (unsigned)(s / 60));
        break;
      }
      default: buf[0] = '\0';
    }
  }

  int render(DisplayDriver& display) override {
    display.setTextSize(1);
    display.setColor(UIColor::primary_txt);
    drawScreenHeader(display, TR("Live share"));

    int mq_delay = 0;
    drawList(display, ROW_COUNT, _sel, _scroll, [&](int i, int y, bool sel, int reserve) {
      Row r = rows(i);
      drawRowSelection(display, y, sel, reserve);
      char val[24];
      valueLabel(r.kind, val, sizeof(val));
      int mqr = info::listRow(display, y, i18n::tr(r.label), val, sel, reserve);
      if (mqr > 0) mq_delay = mqr;
    });
    if (_gps_ask.active) _gps_ask.render(display);
    return (mq_delay > 0 && mq_delay < 500) ? mq_delay : 500;
  }

  void moveSel(int dir) { _sel = (_sel + dir + ROW_COUNT) % ROW_COUNT; }

  // Cycle/act on the selected row. `enter` opens the target picker (vs LEFT/RIGHT
  // value cycling).
  void activate(int dir, bool enter) {
    if (!_prefs) return;
    switch (rows(_sel).kind) {
      case K_TRACK: _prefs->track_shared_loc ^= 1; _dirty = true; break;
      case K_AUTO:
        // With the GPS off nothing would go out: asked first, as Trail does.
        if (!_prefs->loc_share_enabled && _task->hasGPS() && !_task->getGPSState()) {
          _gps_ask.begin(TR("GPS is off"), 2);   // the action first, as Trail's: nothing is lost
          _gps_ask.addItem(TR("Turn on GPS & share"));
          _gps_ask.addItem(TR("Cancel"));
          return;
        }
        _task->core().live_share.setEnabled(!_prefs->loc_share_enabled);
        _dirty = true; break;
      case K_DURATION:
        _prefs->loc_share_duration_idx = (uint8_t)((_prefs->loc_share_duration_idx + (dir >= 0 ? 1 : NodePrefs::LOC_SHARE_DURATION_COUNT - 1)) % NodePrefs::LOC_SHARE_DURATION_COUNT);
        _task->restartLocShareClock();   // a new length starts the clock over (no extra [LOC] send)
        _dirty = true; break;
      case K_TARGET:
        if (enter) {   // full chooser
          _task->savePrefsIfDirty(_dirty);
          _picking = true;
          _task->pickLocShareTarget();
          return;
        }
        cycleTarget(dir); _dirty = true;                     // L/R quick cycle
        break;
      case K_SCOPE: {
        // Target, then every list entry ("*" included): count + 2 stops, wrapping.
        int total = the_mesh.scopeList().count + 2;
        int v = _prefs->loc_share_scope;
        if (v >= total) v = 0;
        v = (v + (dir >= 0 ? 1 : total - 1)) % total;
        _prefs->loc_share_scope = (uint8_t)v;
        _dirty = true; break;
      }
      case K_MOVE:
        _prefs->loc_share_move_idx = (uint8_t)((_prefs->loc_share_move_idx + (dir >= 0 ? 1 : NodePrefs::LOC_SHARE_MOVE_COUNT - 1)) % NodePrefs::LOC_SHARE_MOVE_COUNT);
        _dirty = true; break;
      case K_GAP:
        _prefs->loc_share_interval_idx = (uint8_t)((_prefs->loc_share_interval_idx + (dir >= 0 ? 1 : NodePrefs::LOC_SHARE_INTERVAL_COUNT - 1)) % NodePrefs::LOC_SHARE_INTERVAL_COUNT);
        _dirty = true; break;
      case K_HB:
        _prefs->loc_share_heartbeat_idx = (uint8_t)((_prefs->loc_share_heartbeat_idx + (dir >= 0 ? 1 : NodePrefs::LOC_SHARE_HEARTBEAT_COUNT - 1)) % NodePrefs::LOC_SHARE_HEARTBEAT_COUNT);
        _dirty = true; break;
    }
  }

  void cycleTarget(int dir) {
    // Every channel and every dial favourite: a cap under MAX_GROUP_CHANNELS
    // (40) left the favourites, listed last, out of reach.
    static const int LIST_MAX = MAX_GROUP_CHANNELS + NodePrefs::FAVOURITES_COUNT;
    struct T { uint8_t type, ch; uint8_t prefix[NodePrefs::FAVOURITE_PREFIX_LEN]; } list[LIST_MAX];
    int n = 0;
    ChannelDetails ch;
    for (int i = 0; i < MAX_GROUP_CHANNELS && n < LIST_MAX; i++) {
      if (!the_mesh.getChannel(i, ch) || ch.name[0] == '\0') continue;
      list[n].type = 0; list[n].ch = (uint8_t)i; n++;
    }
    for (int i = 0; i < NodePrefs::FAVOURITES_COUNT && n < LIST_MAX; i++) {
      const uint8_t* pre = _prefs->favourite_contacts[i];
      bool empty = true;
      for (int b = 0; b < NodePrefs::FAVOURITE_PREFIX_LEN; b++) if (pre[b]) { empty = false; break; }
      ContactInfo* fc = the_mesh.lookupContactByPubKey(pre, NodePrefs::FAVOURITE_PREFIX_LEN);
      // Skip room servers: a [LOC] DM to a room server isn't reposted to the
      // room's members, so it can't serve as a live-share broadcast target.
      if (empty || !fc || fc->type == ADV_TYPE_ROOM) continue;
      list[n].type = 1; list[n].ch = 0;
      memcpy(list[n].prefix, pre, NodePrefs::FAVOURITE_PREFIX_LEN); n++;
    }
    if (n == 0) { _task->showAlert(TR("No channels/favs"), 1200); return; }
    int cur = -1;
    for (int i = 0; i < n; i++) {
      if (list[i].type != _prefs->loc_share_target_type) continue;
      if (list[i].type == 0) { if (list[i].ch == _prefs->loc_share_channel_idx) { cur = i; break; } }
      else if (memcmp(list[i].prefix, _prefs->loc_share_dm_prefix, NodePrefs::FAVOURITE_PREFIX_LEN) == 0) { cur = i; break; }
    }
    int nx = (cur < 0) ? 0 : ((cur + (dir >= 0 ? 1 : n - 1)) % n);
    _prefs->loc_share_target_type = list[nx].type;
    if (list[nx].type == 0) _prefs->loc_share_channel_idx = list[nx].ch;
    else memcpy(_prefs->loc_share_dm_prefix, list[nx].prefix, NodePrefs::FAVOURITE_PREFIX_LEN);
  }

  bool handleInput(char c) override {
    if (_gps_ask.active) {
      if (_gps_ask.handleInput(c) == PopupMenu::SELECTED && _gps_ask.selectedIndex() == 0) {
        _task->toggleGPS(false);
        _task->core().live_share.setEnabled(true);
        _dirty = true;
        _task->showAlert(TR("GPS on, sharing"), 1200);
      }
      return true;
    }
    if (c == KEY_CANCEL) {
      _task->savePrefsIfDirty(_dirty);
      _task->leaveTool();
      return true;
    }
    if (c == KEY_UP)   { moveSel(-1); return true; }
    if (c == KEY_DOWN) { moveSel(+1); return true; }
    if (keyIsPrev(c))  { activate(-1, false); return true; }
    if (keyIsNext(c))  { activate(+1, false); return true; }
    if (c == KEY_ENTER) { activate(+1, true); return true; }
    return false;
  }
};
