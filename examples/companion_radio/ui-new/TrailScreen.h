#pragma once
// GPS trail viewer. Tools › Trail.
// Four views — Summary, Map, Height, List — cyclable with LEFT/RIGHT. Once
// stopped (or loaded), the Summary is what the trail came to: its shape, the
// time in motion, the climb, how much of the way had signal.
// All settings and actions live in the Hold-Enter popup so a short Enter never
// accidentally stops tracking.
// Included by UITask.cpp after Trail store + ToolsScreen.

#include "../TextFit.h"
#include "InfoKit.h"
#include "../Trail.h"
#include "../ui-core/TrailProfile.h"
#include "../ui-core/MapFrame.h"   // what the map fits in, its Manual scales
#include "../GeoUtils.h"
#include "GfxUtils.h"
#include "icons.h"     // scalable mini-icons (map markers, north arrow, grid dots)
#include "NavView.h"
#include "WaypointsView.h"
#include "RoutesView.h"
#include <helpers/StreamUtils.h>
#include <math.h>

// Bounds every Serial write the GPX export makes. A full trail dump is tens
// of KB across hundreds of individual write() calls (one or more per point) —
// without this, a serial monitor that's open but not actively reading (DTR
// asserted, nothing draining the USB-CDC FIFO) would block each one, and the
// main loop with it, indefinitely (see StreamUtils.h). Duck-typed to the
// handful of Print methods Trail.h's GPX writers actually call, so it slots
// into their `S& out` template parameter without any change there.
// __FlashStringHelper content is plain flash on nRF52/ARM (no
// Harvard-architecture PROGMEM split), so it's safe to read like any other
// char*.
//
// The first stalled write gives up for the rest of the export (_gave_up),
// rather than re-arming a fresh timeout on every one of those hundreds of
// calls — a host that's truly stuck would otherwise cost calls × timeout_ms
// in total instead of one bounded stall.
struct BoundedSerialPrint {
  uint32_t timeout_ms;
  bool _gave_up;
  BoundedSerialPrint(uint32_t t) : timeout_ms(t), _gave_up(false) {}
  size_t write(const uint8_t* buf, size_t len) {
    if (_gave_up) return 0;
    size_t sent = streamWriteUntil(Serial, buf, len, millis() + timeout_ms);
    if (sent < len) _gave_up = true;
    return sent;
  }
  size_t print(const char* s) { return write((const uint8_t*)s, strlen(s)); }
  size_t print(const __FlashStringHelper* s) {
    const char* p = reinterpret_cast<const char*>(s);
    return write((const uint8_t*)p, strlen(p));
  }
};

class TrailScreen : public UIScreen {
  UITask*     _task;
  TrailStore* _store;

  enum View { V_SUMMARY = 0, V_MAP = 1, V_PROFILE = 2, V_LIST = 3, V_COUNT };
  uint8_t _view           = V_SUMMARY;
  int     _summary_scroll = 0;
  int     _list_scroll    = 0;
  // Top-of-scroll bound for each view, recomputed every render() from the
  // live display height (mirrors how _scroll itself is reclamped) — lets
  // handleInput() wrap top<->bottom without duplicating the layout math.
  int     _summary_max_scroll = 0;
  int     _list_max_scroll    = 0;
  bool    _cfg_dirty      = false;
  bool    _map_grid       = true;   // show scale grid in map view (Enter to toggle)
  bool    _return_home    = false;  // entered via Home "Map" page → KEY_CANCEL returns to Home
  // Map: a Manual scale (ui-core/MapFrame.h), Up / Down; -1 = fitted to the
  // view in NodePrefs::map_view. Forgotten on leaving the screen.
  int8_t  _map_scale      = -1;
  int     _scale_w        = 0;      // its scale's width on screen, kept clear of labels
  float   _fit_width_m    = 0;      // the map's width last drawn, in metres
  static constexpr float M_PER_1E6 = 0.11132f;   // metres per 1e-6 deg lat

  // Waypoint management UI (list / nav / add / mark / rename / delete / send)
  // lives in its own component; TrailScreen delegates to it while it's active.
  WaypointsView _wp;
#if FEAT_ROUTES
  RoutesView _routes;   // Routes: the planned routes, following one
#endif

  // Action popup (Hold Enter / KEY_CONTEXT_MENU). Carries both settings rows
  // (Min dist, Units — cycled with LEFT/RIGHT while focused) and actions
  // (Start/Stop tracking, Reset). PopupMenu stores label pointers verbatim, so
  // the labels live in member buffers that get refreshed in openActionMenu()
  // and after every LEFT/RIGHT cycle.
  enum ActionId { ACT_MIN_DIST, ACT_UNITS, ACT_GRID, ACT_AUTOPAUSE, ACT_MARK_AVG, ACT_AUTOSAVE, ACT_TOGGLE, ACT_SAVE, ACT_LOAD, ACT_LOAD_OLD, ACT_RESET, ACT_EXPORT, ACT_EXPORT_SAVED, ACT_MARK, ACT_WAYPOINTS, ACT_FILE, ACT_SETTINGS,
                 ACT_SHARE_NOW, ACT_TRACKBACK, ACT_ROUTES, ACT_ROUTE_GUIDE, ACT_VIEW, ACT_ZOOM_IN, ACT_ZOOM_OUT };
  // The action popup is multi-level: a short main menu, plus "Trail file…" and
  // "Settings…" submenus. _menu_level tracks which is open so input is routed
  // correctly (settings rows cycle with LEFT/RIGHT; everything else is Enter).
  // Live-share *config* lives in its own tool (Tools › Live Share); the map only
  // keeps the one-shot "Share my pos" action.
  enum MenuLevel { ML_MAIN, ML_FILE, ML_SETTINGS, ML_CONFIRM_GPS, ML_CONFIRM_GPS_SHARE, ML_CONFIRM_RESET };
  PopupMenu _action_menu;
  uint8_t   _menu_level = ML_MAIN;
  uint8_t   _act_map[16];  // max rows on any one level; pushAction guards the cap
  uint8_t   _act_count = 0;
  char      _act_min_dist_label[24];
  char      _act_units_label[24];
  char      _act_grid_label[16];
  char      _act_view_label[20];
  char      _act_autopause_label[24];
  char      _act_mark_avg_label[24];
  char      _act_autosave_label[24];
  char      _act_toggle_label[20];
  char      _act_load_label[SavedTrails::SLOTS][28];


public:
  TrailScreen(UITask* task, TrailStore* store)
    : _task(task), _store(store), _wp(task, store)
#if FEAT_ROUTES
    , _routes(task)
#endif
    {}

  void onShow() override {
    _view = _task->kidModeActive() ? V_MAP : V_SUMMARY;
    _map_scale = -1;
    _summary_scroll = 0;
    _list_scroll    = 0;
    _cfg_dirty      = false;
    _action_menu.active = false;
    _menu_level     = ML_MAIN;
    _return_home    = false;
    _wp.reset();
#if FEAT_ROUTES
    _routes.reset();
#endif
  }

  // Switch straight into the Map view (used by the Home "Map" page). Layered on
  // top of onShow()'s reset by gotoMapScreen(); remembers we came from Home so
  // KEY_CANCEL returns there, not to Tools.
  void showMapView() { _view = V_MAP; _return_home = true; _map_scale = -1; }

  // Forwarded to UITask's GPS duty-cycle hold — see WaypointsView::needsLiveGps().
  bool wpNeedsLiveGps() const { return _wp.needsLiveGps(); }
  void simWaypointNav(int row) { _wp.simNav(row); }   // sim tests
#if FEAT_ROUTES
  void simRoutes(bool guide) { if (guide) _routes.openGuide(); else _routes.openList(); }   // sim tests
#endif

  int render(DisplayDriver& display) override {
    display.setTextSize(1);
    display.setColor(UIColor::primary_txt);

    // Waypoint management UI owns the screen while active.
    if (_wp.active()) return _wp.render(display);
#if FEAT_ROUTES
    if (_routes.active()) return _routes.render(display);
#endif

    // The title bar carries the view dots so the bottom hint row can be
    // reclaimed for content.
    const bool kid = _task->kidModeActive();
    const char* title = (_view == V_MAP)     ? (_map_grid ? TR("Trail map+") : TR("Trail map"))
                      : (_view == V_PROFILE) ? TR("Trail height")
                      : (_view == V_LIST)    ? TR("Trail list")
                      : finished()           ? TR("Trail summary")
                      :                         TR("Trail");
    drawScreenHeader(display, title, kid ? -1 : (int)_view, kid ? 0 : (int)V_COUNT);

    if      (_view == V_MAP)     renderMap(display);
    else if (_view == V_PROFILE) renderProfileView(display);
    else if (_view == V_LIST)    renderList(display);
    else                          renderSummary(display);

    if (_action_menu.active) _action_menu.render(display);
    return _store->isActive() ? 1000 : 5000;
  }

  // Forward the loop tick to the waypoint UI so GPS averaging (Mark avg) can
  // sample independently of the render cadence (slow on e-ink).
  void poll() override { _wp.poll(); }

  // One button: a click scrolls the view, then on to the next view.
  char stepKey() override     { return stepDir(KEY_DOWN, KEY_RIGHT); }
  char stepBackKey() override { return stepDir(KEY_UP, KEY_LEFT); }
  EditMode editMode() override { return _wp.active() ? _wp.editMode() : EDIT_NONE; }

  bool handleInput(char c) override {
    // Waypoint management UI consumes all input while active.
    if (_wp.active()) return _wp.handleInput(c);
#if FEAT_ROUTES
    if (_routes.active()) return _routes.handleInput(c);
#endif

    // Action popup overrides everything else.
    if (_action_menu.active) {
      // LEFT/RIGHT cycles the focused value — only meaningful in the Settings
      // submenu; the popup stays open so the user can keep tapping.
      if (keyIsPrev(c) || keyIsNext(c)) {
        int dir = keyIsNext(c) ? 1 : -1;
        int idx = _action_menu.selectedIndex();
        if (idx >= 0 && idx < _act_count && _menu_level == ML_SETTINGS)
          cycleSetting((ActionId)_act_map[idx], dir);
        return true;  // swallow elsewhere
      }
      auto res = _action_menu.handleInput(c);
      if (res == PopupMenu::VALUE_NEXT) {
        int idx = _action_menu.selectedIndex();
        if (idx >= 0 && idx < _act_count) cycleSetting((ActionId)_act_map[idx], 1);
        return true;
      }
      if (res == PopupMenu::SELECTED) {
        // GPS-off confirmation popup: rows aren't ActionIds, route by level.
        if (_menu_level == ML_CONFIRM_GPS) {
          if (_action_menu.selectedIndex() == 0) {   // "Turn on GPS & start"
            _task->toggleGPS();                       // off → on (persists, shows GPS alert)
            _store->setActive(true);
            _task->showAlert(TR("GPS on, recording the trail"), 1200);
          }
          _menu_level = ML_MAIN;   // popup already closed by handleInput()
          return true;
        }
        if (_menu_level == ML_CONFIRM_GPS_SHARE) {   // "Turn on GPS": a fix takes a while, so no send yet
          if (_action_menu.selectedIndex() == 0) { _task->toggleGPS(false); _task->showAlert(TR("GPS on, share once it has a fix"), 1500); }
          _menu_level = ML_MAIN;
          return true;
        }
        // Reset confirmation popup: same shape, but defaults to Cancel (row 1)
        // since unlike the GPS prompt above, this one is destructive.
        if (_menu_level == ML_CONFIRM_RESET) {
          if (_action_menu.selectedIndex() == 0) handleReset();   // "Reset"
          _menu_level = ML_MAIN;
          return true;
        }
        int sel = _action_menu.selectedIndex();
        ActionId act = (sel >= 0 && sel < _act_count) ? (ActionId)_act_map[sel] : ACT_TOGGLE;
        switch (act) {
          case ACT_FILE:      buildFileMenu();     return true;   // descend into submenu
          case ACT_SETTINGS:  buildSettingsMenu(); return true;
          // Value rows -- Enter reaches them as VALUE_NEXT above, never here.
          case ACT_MIN_DIST:
          case ACT_UNITS:
          case ACT_GRID:
          case ACT_VIEW:
          case ACT_MARK_AVG:
          case ACT_AUTOSAVE:
          case ACT_AUTOPAUSE: return true;
          case ACT_SHARE_NOW:
            if (_task->hasGPS() && !_task->getGPSState()) { buildGpsConfirmMenu(true); return true; }   // its last fix may be stale
            shareMyLocationNow();
            break;
          case ACT_TOGGLE:
            // Starting a trail with GPS switched off logs nothing and just
            // sits on "Waiting for GPS fix" forever -- prompt to enable it
            // first (only on boards that actually have a toggleable GPS).
            if (!_store->isActive() && _task->hasGPS() && !_task->getGPSState()) {
              buildGpsConfirmMenu(false);
              return true;
            }
            handleToggle();
            break;
          case ACT_MARK:          _wp.markHere();      break;
          case ACT_ZOOM_IN:       mapZoom(true);       break;
          case ACT_ZOOM_OUT:      mapZoom(false);      break;
          case ACT_WAYPOINTS:     _wp.openList();      break;
#if FEAT_ROUTES
          case ACT_TRACKBACK:
            if (_task->core().guide.trackBack()) { _task->core().guide.stop(); _task->showAlert(TR("Track back stopped"), 1000); }
            else _routes.followTrail();
            break;
#else
          case ACT_TRACKBACK:     _wp.startTrackBack(); break;
#endif
#if FEAT_ROUTES
          case ACT_ROUTES:        _routes.openList();  break;
          case ACT_ROUTE_GUIDE:   _routes.openGuide(); break;
#else
          case ACT_ROUTES:
          case ACT_ROUTE_GUIDE:   break;
#endif
          case ACT_SAVE:          handleSave();        break;
          case ACT_LOAD:          handleLoad(0);       break;
          case ACT_LOAD_OLD:      handleLoad(1);       break;
          case ACT_RESET:         buildResetConfirmMenu(); return true;
          case ACT_EXPORT:        handleExport();      break;
          case ACT_EXPORT_SAVED:  handleExportSaved(); break;
        }
        _task->savePrefsIfDirty(_cfg_dirty);
      } else if (res == PopupMenu::CANCELLED) {
        _task->savePrefsIfDirty(_cfg_dirty);
        if (_menu_level != ML_MAIN) buildMainMenu();   // Cancel backs out of a submenu
      }
      return true;
    }

    if (c == KEY_CANCEL) {
      _map_scale = -1;
      _task->savePrefsIfDirty(_cfg_dirty);
      if (_return_home) _task->gotoHomeScreen();
      else              _task->leaveTool();
      return true;
    }
    const bool kid = _task->kidModeActive();
    if (c == KEY_CONTEXT_MENU && !kid) { openActionMenu(); return true; }

    if (!kid) {
      if (keyIsPrev(c)) { _view = (uint8_t)((_view + V_COUNT - 1) % V_COUNT); return true; }
      if (keyIsNext(c)) { _view = (uint8_t)((_view + 1) % V_COUNT);          return true; }
    }
    if (_view == V_SUMMARY && c == KEY_UP) {
      _summary_scroll = (_summary_scroll > 0) ? _summary_scroll - 1 : _summary_max_scroll;
      return true;
    }
    if (_view == V_SUMMARY && c == KEY_DOWN) {
      _summary_scroll = (_summary_scroll < _summary_max_scroll) ? _summary_scroll + 1 : 0;
      return true;
    }
    if (_view == V_MAP && (c == KEY_UP || c == KEY_DOWN)) { mapZoom(c == KEY_UP); return true; }
    if (_view == V_LIST && c == KEY_UP) {
      _list_scroll = (_list_scroll > 0) ? _list_scroll - 1 : _list_max_scroll;
      return true;
    }
    if (_view == V_LIST && c == KEY_DOWN) {
      _list_scroll = (_list_scroll < _list_max_scroll) ? _list_scroll + 1 : 0;
      return true;
    }
    if (c == KEY_ENTER) {
      // Short Enter intentionally does nothing destructive — both start and
      // stop go through the Hold-Enter popup so a stray tap can't change the
      // tracking state. In Kid Mode the popup is disabled, so Enter zooms in
      // (pairing with Click=zoom out on 1-button boards).
      if (kid) { mapZoom(true); return true; }
      _task->showAlert(_task->oneButtonUi() ? TR("Hold 2 s for menu") : TR("Hold Enter for menu"), 1000);
      return true;
    }
    return false;
  }

  // True when there's a usable GPS fix (same source as ownPos).
  bool gpsHasFix() const { int32_t lat, lon; return ownPos(lat, lon); }

private:
  __attribute__((noinline)) char stepDir(char vert, char horiz) const {
    if (_wp.active()
#if FEAT_ROUTES
        || _routes.active()
#endif
        || _action_menu.active) return vert;
    if (_view == V_SUMMARY) return (vert == KEY_DOWN ? _summary_scroll < _summary_max_scroll : _summary_scroll > 0) ? vert : horiz;
    if (_view == V_LIST)    return (vert == KEY_DOWN ? _list_scroll < _list_max_scroll : _list_scroll > 0) ? vert : horiz;
    return _task->kidModeActive() ? vert : horiz;
  }

  void handleToggle() {
    bool was = _store->isActive();
    _store->setActive(!was);
    if (was && finished()) {   // the summary says it
      _view = V_SUMMARY;
      _summary_scroll = 0;
      return;
    }
    _task->showAlert(was ? TR("Trail stopped")
                         : (gpsHasFix() ? TR("Recording the trail") : TR("Waiting for GPS fix")),
                      was ? 800 : 1000);
  }
  void handleReset() {
    _task->core().trail.reset();
  }
  void handleSave() {
    SavedTrails::Result r = _task->core().trail.save();
    _task->showAlert(r == SavedTrails::OK ? TR("Trail saved") : r == SavedTrails::NO_FS ? TR("FS unavailable")
                     : r == SavedTrails::NO_ROOM ? TR("No room on flash") : TR("Save failed"), 800);
  }
  void handleLoad(int slot) {
    SavedTrails::Result r = _task->core().trail.load(slot);
    if (r == SavedTrails::OK) { _view = V_SUMMARY; _summary_scroll = 0; }
    _task->showAlert(r == SavedTrails::OK ? TR("Trail loaded") : r == SavedTrails::NO_FS ? TR("FS unavailable")
                     : r == SavedTrails::MISSING ? TR("No saved trail") : TR("Load failed"), 800);
  }
  void handleExport() {
    if (!Serial) { _task->showAlert(TR("No USB. The configurator gets it over Bluetooth too"), 3000); return; }
    BoundedSerialPrint out{300};
    size_t n = _store->exportGpx(out, _task->waypoints());
    showExportAlert(n);
  }

  void handleExportSaved() {
    if (!Serial) { _task->showAlert(TR("No USB. The configurator gets it over Bluetooth too"), 3000); return; }
    if (!SavedTrails::fs()) { _task->showAlert(TR("FS unavailable"), 800); return; }
    File f = SavedTrails::openRead(0);
    if (!f) { _task->showAlert(TR("No saved trail"), 800); return; }
    BoundedSerialPrint out{300};
    size_t n = TrailStore::exportGpxFromFile(f, out, _task->waypoints());
    f.close();
    if (n == 0) { _task->showAlert(TR("Bad saved file"), 1000); return; }
    showExportAlert(n);
  }

  void showExportAlert(size_t n) {
    // The companion app multiplexes BLE + USB on the same frame protocol.
    // When BLE is connected, USB-receive is ignored and the dump can't
    // collide. Without a BLE link the app might be on USB itself, so warn
    // the user — they may need to reconnect their app afterwards.
    char alert[28];
    if (_task->hasConnection()) textfit::fmt(alert, sizeof(alert), TR("GPX %u B (USB)"),       (unsigned)n);
    else                         textfit::fmt(alert, sizeof(alert), TR("GPX %u B - disc. app"), (unsigned)n);
    _task->showAlert(alert, 1500);
  }

  // Refresh the three settings/action labels in-place. Pointer identity is
  // preserved, so PopupMenu picks up the new text on the next render.
  void refreshActionLabels() {
    NodePrefs* p = _task->getNodePrefs();
    textfit::fmt(_act_min_dist_label, sizeof(_act_min_dist_label),
              TR("Min dist: %s"), TrailStore::minDeltaLabel(p ? p->trail_min_delta_idx : 0,
                                                        p && p->units_imperial));
    // Unit system (km/mi) is the global Settings choice; here we only toggle
    // what the Summary readout shows — speed or pace.
    textfit::fmt(_act_units_label, sizeof(_act_units_label),
              TR("Readout: %s"),  (p && p->trail_show_pace) ? TR("Pace") : TR("Speed"));
    textfit::fmt(_act_grid_label,   sizeof(_act_grid_label),
              TR("Grid: %s"),      _map_grid ? TR("ON") : TR("OFF"));
    textfit::fmt(_act_view_label,   sizeof(_act_view_label),
              TR("View: %s"),      _map_scale >= 0 ? TR("Manual") : i18n::tr(mapframe::viewName(p ? p->map_view : 0)));
    textfit::fmt(_act_autopause_label, sizeof(_act_autopause_label),
              TR("Auto-pause: %s"), NodePrefs::trailAutoPauseLabel(p ? p->trail_autopause_idx : 0));
    textfit::fmt(_act_mark_avg_label, sizeof(_act_mark_avg_label),
              TR("Mark avg: %s"), NodePrefs::gpsAvgLabel(p ? p->gps_avg_idx : 0));
    textfit::fmt(_act_autosave_label, sizeof(_act_autosave_label),
              TR("Auto-save: %s"), (p && p->trail_autosave_lowbatt) ? TR("ON") : TR("OFF"));
    textfit::fmt(_act_toggle_label, sizeof(_act_toggle_label),
              TR("%s recording"),  _store->isActive() ? TR("Stop") : TR("Start"));
  }

  // Append an action row, guarding both the id map and the popup capacity so
  // adding a new action can never silently overrun _act_map / PopupMenu.
  void pushAction(ActionId id, const char* label) {
    if (_act_count >= (int)sizeof(_act_map)) return;
    _act_map[_act_count++] = (uint8_t)id;
    _action_menu.addItem(label);
  }

  // A settings row: its label carries a value, so Enter advances it and leaves
  // the popup open (PopupMenu reports VALUE_NEXT) instead of picking the row.
  void pushSetting(ActionId id, const char* label) {
    if (_act_count >= (int)sizeof(_act_map)) return;
    _act_map[_act_count++] = (uint8_t)id;
    _action_menu.addValueItem(label);
  }

  bool fileMenuHasItems() const { return !_store->empty() || SavedTrails::exists(0); }

  // Hold-Enter entry point — always opens the short main menu.
  void openActionMenu() { buildMainMenu(); }

  void buildMainMenu() {
    refreshActionLabels();
    _menu_level = ML_MAIN;
    _act_count  = 0;
    _action_menu.begin(TR("Trail"), 4);
#if FEAT_ROUTES
    // Following a route: its guide first, the way back to it from anywhere.
    const bool tb = _task->core().guide.trackBack();
    if (_task->core().guide.slot() >= 0) pushAction(ACT_ROUTE_GUIDE, TR("Show guide"));
#else
    const bool tb = false;
#endif
    pushAction(ACT_TOGGLE,    _act_toggle_label);
    if (_view == V_MAP) {   // what it fits in; one button has no Up / Down for the scale
      pushSetting(ACT_VIEW, _act_view_label);
      if (_task->oneButtonUi()) { pushAction(ACT_ZOOM_IN, TR("Zoom in")); pushAction(ACT_ZOOM_OUT, TR("Zoom out")); }
    }
    pushAction(ACT_MARK,      TR("Mark here"));
    // "Waypoints" opens the nav list — always available; it hosts the list,
    // backtrack (Trail-start row) and the "+ Add by coords" entry.
    pushAction(ACT_WAYPOINTS, TR("Waypoints..."));
    // Track back retraces the recorded route to its start; needs ≥2 points.
    if (tb) pushAction(ACT_TRACKBACK, TR("Stop track back"));
    else if (_store->count() >= 2) pushAction(ACT_TRACKBACK, TR("Track back"));
#if FEAT_ROUTES
    pushAction(ACT_ROUTES,    TR("Routes..."));
#endif
    pushAction(ACT_SHARE_NOW,  TR("Share my pos"));
    if (fileMenuHasItems()) pushAction(ACT_FILE, TR("Trail file..."));
    pushAction(ACT_SETTINGS,  TR("Settings..."));
  }

  // Confirmation shown when "Start tracking" or "Share my pos" is chosen with
  // GPS off. Rows are plain (not ActionIds); handled by _menu_level in the
  // SELECTED branch.
  void buildGpsConfirmMenu(bool share) {
    _menu_level = share ? ML_CONFIRM_GPS_SHARE : ML_CONFIRM_GPS;
    _act_count  = 0;
    _action_menu.begin(TR("GPS is off"), 2);
    _action_menu.addItem(share ? TR("Turn on GPS") : TR("Turn on GPS & start"));
    _action_menu.addItem(TR("Cancel"));
  }

  // Confirmation shown when "Reset trail" is chosen -- wipes the whole
  // recorded route with no way back short of a prior manual Save, unlike the
  // GPS prompt above this defaults to Cancel (row 1), same idiom as
  // NearbyScreen's contact-delete confirm.
  void buildResetConfirmMenu() {
    _menu_level = ML_CONFIRM_RESET;
    _act_count  = 0;
    _action_menu.beginConfirm(TR("Reset trail?"), TR("Reset"));
  }

  // Trail-file submenu — only the operations that make sense right now.
  void buildFileMenu() {
    _menu_level = ML_FILE;
    _act_count  = 0;
    _action_menu.begin(TR("Trail file"), 4);
    const bool saved = SavedTrails::exists(0), older = SavedTrails::exists(1);
    if (older) for (int k = 0; k < SavedTrails::SLOTS; k++) loadLabel(_act_load_label[k], k);
    if (!_store->empty()) pushAction(ACT_SAVE,         TR("Save trail"));
    if (saved)            pushAction(ACT_LOAD,         older ? _act_load_label[0] : TR("Load trail"));
    if (older)            pushAction(ACT_LOAD_OLD,     _act_load_label[1]);
    if (!_store->empty()) pushAction(ACT_EXPORT,       TR("Export (live)"));
    if (saved)            pushAction(ACT_EXPORT_SAVED, TR("Export (saved)"));
    if (!_store->empty()) pushAction(ACT_RESET,        TR("Reset trail"));
  }

  // Settings submenu — values cycled with LEFT/RIGHT (or Enter). View-aware:
  // Grid only matters on the Map, Readout only on the Summary.
  void buildSettingsMenu() {
    refreshActionLabels();
    _menu_level = ML_SETTINGS;
    _act_count  = 0;
    _action_menu.begin(TR("Settings"), 4);
    pushSetting(ACT_MIN_DIST,  _act_min_dist_label);
    pushSetting(ACT_AUTOPAUSE, _act_autopause_label);
    pushSetting(ACT_MARK_AVG,  _act_mark_avg_label);
    pushSetting(ACT_AUTOSAVE,  _act_autosave_label);
    if (_view == V_SUMMARY) pushSetting(ACT_UNITS, _act_units_label);
    if (_view == V_MAP)     pushSetting(ACT_GRID,  _act_grid_label);
  }

  // Cycle a settings value. Returns true if `act` was a settings row.
  bool cycleSetting(ActionId act, int dir) {
    NodePrefs* p = _task->getNodePrefs();
    if (act == ACT_MIN_DIST && p) { cycleMinDelta(p, dir); _cfg_dirty = true; refreshActionLabels(); return true; }
    if (act == ACT_UNITS    && p) { cycleUnits(p, dir);    _cfg_dirty = true; refreshActionLabels(); return true; }
    if (act == ACT_GRID)          { _map_grid = !_map_grid;                    refreshActionLabels(); return true; }
    if (act == ACT_VIEW && p) {
      if (_map_scale >= 0) _map_scale = -1;   // Manual: back to the view
      else { p->map_view = (uint8_t)((p->map_view + mapframe::VIEW_COUNT + dir) % mapframe::VIEW_COUNT); _cfg_dirty = true; }
      refreshActionLabels();
      return true;
    }
    if (act == ACT_AUTOPAUSE && p){ cycleAutoPause(p, dir); _cfg_dirty = true; refreshActionLabels(); return true; }
    if (act == ACT_MARK_AVG  && p){ cycleMarkAvg(p, dir);   _cfg_dirty = true; refreshActionLabels(); return true; }
    if (act == ACT_AUTOSAVE  && p){ p->trail_autosave_lowbatt = !p->trail_autosave_lowbatt; _cfg_dirty = true; refreshActionLabels(); return true; }
    return false;
  }

  // "Load 26 Dec 14:05": when that saved trail began.
  void loadLabel(char (&out)[28], int slot) const {
    SavedTrails::Info in;
    struct tm t;
    const uint32_t ts = SavedTrails::info(slot, in) ? in.first.ts : 0;
    if (ts < 1000000000UL || !localTm(ts, tzMinAt(_task->getNodePrefs(), ts), t)) {   // the clock wasn't set
      textfit::fmt(out, sizeof(out), TR("Load trail %d"), slot + 1);
      return;
    }
    char when[20];
    snprintf(when, sizeof(when), "%d %s %02d:%02d", t.tm_mday, calmath::monthAbbr(t.tm_mon), t.tm_hour, t.tm_min);
    textfit::fmt(out, sizeof(out), TR("Load %s"), when);
  }

  // Up / Down on the map (or Zoom in / out): the next Manual scale, starting
  // from the one nearest the fitted map; Down past the widest fits it again.
  void mapZoom(bool in) {
    const bool imp = useImperial();
    if (_map_scale >= 0) _map_scale = (int8_t)(in ? mapframe::zoomIn(_map_scale) : mapframe::zoomOut(_map_scale));
    else if (_fit_width_m > 0) _map_scale = (int8_t)(in ? mapframe::zoomInFrom(_fit_width_m, imp) : mapframe::zoomOutFrom(_fit_width_m, imp));
    else if (in) _map_scale = 2;
    // The scale shows bottom left; a fitted map again says to what.
    if (_map_scale < 0) {
      uint8_t mv = _task->getNodePrefs() ? _task->getNodePrefs()->map_view : 0;
#if FEAT_KID_MODE
      if (_task->kidModeActive()) mv = mapframe::ALL;
#endif
      _task->showAlert(i18n::tr(mapframe::viewName(mv)), 600);
    }
  }

  // GPS / unit helpers shared by the trail views and the map. (Waypoint list /
  // navigation / add / mark / rename / delete / send moved to WaypointsView.)
  bool ownPos(int32_t& lat, int32_t& lon) const { return _task->currentLocation(lat, lon); }
  bool useImperial() const { return _task && _task->useImperial(); }

  void cycleMinDelta(NodePrefs* p, int dir) {
    uint8_t idx = p->trail_min_delta_idx;
    if (idx >= TrailStore::MIN_DELTA_COUNT) idx = 0;
    idx = (dir > 0) ? (idx + 1) % TrailStore::MIN_DELTA_COUNT
                    : (idx + TrailStore::MIN_DELTA_COUNT - 1) % TrailStore::MIN_DELTA_COUNT;
    p->trail_min_delta_idx = idx;
  }
  // The trail "Readout" row toggles speed vs pace; the metric/imperial unit
  // comes from the global Settings preference, so this is a plain on/off flip.
  void cycleUnits(NodePrefs* p, int /*dir*/) { p->trail_show_pace ^= 1; }
  void cycleAutoPause(NodePrefs* p, int dir) {
    uint8_t idx = p->trail_autopause_idx;
    if (idx >= NodePrefs::TRAIL_AUTOPAUSE_COUNT) idx = 0;
    idx = (dir > 0) ? (idx + 1) % NodePrefs::TRAIL_AUTOPAUSE_COUNT
                    : (idx + NodePrefs::TRAIL_AUTOPAUSE_COUNT - 1) % NodePrefs::TRAIL_AUTOPAUSE_COUNT;
    p->trail_autopause_idx = idx;
  }
  void cycleMarkAvg(NodePrefs* p, int dir) {
    uint8_t idx = p->gps_avg_idx;
    if (idx >= NodePrefs::GPS_AVG_COUNT) idx = 0;
    idx = (dir > 0) ? (idx + 1) % NodePrefs::GPS_AVG_COUNT
                    : (idx + NodePrefs::GPS_AVG_COUNT - 1) % NodePrefs::GPS_AVG_COUNT;
    p->gps_avg_idx = idx;
  }

  // One-shot manual share, as the home Map page's: UITask::quickShareMyLocation.
  void shareMyLocationNow() { _task->quickShareMyLocation(); }

  // The average speed (or pace) while in motion, in the globally-selected units.
  void formatAvgPaceOrSpeed(char* buf, size_t n, NodePrefs* p, const trailprofile::Totals& t) const {
    bool imperial = p && p->units_imperial;
    bool pace     = p && p->trail_show_pace;
    const float kmh = t.speed();
    if (!pace) {
      if (imperial) textfit::fmt(buf, n, TR("Avg: %u mph"), (unsigned)(kmh * 0.621371f + 0.5f));
      else          textfit::fmt(buf, n, TR("Avg: %u km/h"), (unsigned)(kmh + 0.5f));
      return;
    }
    const float d_m = t.total, es_s = t.moving;
    const char* unit = imperial ? "/mi" : "/km";
    float dist_unit  = imperial ? (d_m / 1609.344f) : (d_m / 1000.0f);
    if (es_s < 1 || dist_unit <= 0) {
      textfit::fmt(buf, n, TR("Pace: --:-- %s"), unit);
      return;
    }
    float pace_min = (es_s / 60.0f) / dist_unit;
    unsigned pm = (unsigned)pace_min;
    unsigned ps = (unsigned)((pace_min - pm) * 60.0f);
    textfit::fmt(buf, n, TR("Pace: %u:%02u %s"), pm, ps, unit);
  }

  // The summary: the distance large with the time and state beside it, the
  // points stored as a meter, then the average speed (or pace).
  void summaryBlocks(DisplayDriver& d, info::Flow& f, int rsv) {
    const int lh = d.getLineHeight(), right = d.width() - rsv - 2;
    char a[28];
    if (f.place(info::bigH(d) + 3)) {
      bigDistance(d, f.at);
      fmtTime(a, _store->elapsedSeconds());
      d.drawTextRightAlign(right, f.at, a);
      const char* st = !_store->isActive() ? TR("stopped") : _store->isPaused() ? TR("paused")
                     : _store->empty() ? TR("waiting fix") : TR("recording");
      d.drawTextRightAlign(right, f.at + lh + 1, st);
    }
    if (f.place(d.lineStep())) {
      snprintf(a, sizeof(a), "%d", _store->count());
      info::valueRow(d, f.at, TR("Points"), a, false, rsv, 1);
      const int x0 = 1 + d.getTextWidth(TR("Points")) + 6, x1 = right - d.getTextWidth("000") - 6;
      if (x1 - x0 > 10) info::meter(d, x0, f.at, x1 - x0, lh - 1, (float)_store->count() / TrailStore::CAPACITY);
    }
    if (f.place(d.lineStep())) avgRow(d, f.at, rsv, trailprofile::totals(*_store));
  }

  // The trail's length at twice the text size; its width.
  int bigDistance(DisplayDriver& d, int y) const {
    char a[16], unit[4];
    geo::fmtDist(a, sizeof(a), _store->totalDistanceMeters() / 1000.0f, useImperial());
    char* u = a;                                    // "2.4km" -> "2.4" + "km"
    while (*u && (isdigit((unsigned char)*u) || *u == '.')) u++;
    snprintf(unit, sizeof(unit), "%s", u);
    *u = 0;
    return info::big(d, 1, y, a, unit);
  }
  // Unit-suffixed so "1h 05m" can't be misread as "1m 05s".
  static void fmtTime(char (&a)[28], uint32_t s) {
    if (s < 3600) textfit::fmt(a, sizeof(a), TR("%lum %02lus"), (unsigned long)(s / 60), (unsigned long)(s % 60));
    else          textfit::fmt(a, sizeof(a), TR("%luh %02lum"), (unsigned long)(s / 3600), (unsigned long)((s % 3600) / 60));
  }
  void avgRow(DisplayDriver& d, int y, int rsv, const trailprofile::Totals& t) {
    char a[28];
    formatAvgPaceOrSpeed(a, sizeof(a), _task->getNodePrefs(), t);
    char* c = strstr(a, ": ");                      // "Avg: 5 km/h" -> label + value
    if (c) *c = 0;
    info::valueRow(d, y, a, c ? c + 2 : nullptr, false, rsv, 1);
  }

  // Recorded and over (or loaded): the summary is what it came to.
  bool finished() const { return !_store->isActive() && _store->count() >= 2 && _store->totalDistanceMeters() > 0; }

  // What a finished trail came to. The length large, the time and the climb
  // under it and the trail's shape beside them (`shape`; a tall screen has the
  // map below instead: the two then go to the right of the length), the time
  // in motion, the way with signal, the average speed; the height profile
  // where the screen has no room of its own for it. On one too small for a row
  // under the first of them (`view` high) each of the three is a page.
  void finishedBlocks(DisplayDriver& d, info::Flow& f, int rsv, const trailprofile::Totals& t, bool shape, int view) {
    const int lh = d.getLineHeight(), step = d.lineStep(), right = d.width() - rsv - 2;
    const int s = miniIconScale(d);
    char a[28], climb[16] = "";
    if (t.st.any) { geo::fmtHeight(climb, sizeof(climb), t.st.gain, useImperial()); }
    const int iw = ICON_ARROW_NE.w * s + 2, cw = d.getTextWidth(climb) + iw;
    int hero = info::bigH(d) + 1 + (shape ? 2 * step : 0);
    const bool pages = shape && hero + 3 + step > view;
    if (pages) hero = view - 3;
    if (f.place(hero + 3)) {
      const int bw = bigDistance(d, f.at);
      fmtTime(a, _store->elapsedSeconds());
      int y = f.at + info::bigH(d) + 1, x = 1;
      if (!shape) { y = f.at; x = right - d.getTextWidth(a); }
      d.setCursor(x, y);
      d.print(a);
      y += shape ? step : lh + 1;
      if (!shape) x = right - cw;
      if (climb[0]) {
        miniIconDraw(d, x, y + (lh - ICON_ARROW_NE.h * s) / 2, ICON_ARROW_NE);
        d.setCursor(x + iw, y);
        d.print(climb);
      }
      if (shape) {
        int left = bw;
        if ((int)d.getTextWidth(a) > left) left = d.getTextWidth(a);
        if (climb[0] && cw > left) left = cw;
        left += d.getCharWidth() + 1;
        if (right - left >= 2 * lh) drawShape(d, left, f.at, right - left, hero);
      }
    }
    int at = 0;
    bool there = pages && f.place((t.looked > 0 ? 3 : 2) * step);   // the rows as one block
    if (there) at = f.at;
    auto row = [&]() {
      if (!pages) { there = f.place(step); at = f.at; return there; }
      at += step;
      return there;
    };
    if (pages) at -= step;
    if (row()) {
      const uint32_t es = _store->elapsedSeconds();
      fmtTime(a, t.moving < es ? (uint32_t)t.moving : es);   // a clock set on the way
      info::valueRow(d, at, TR("In motion"), a, false, rsv, 1);
    }
    if (t.looked > 0 && row()) {
      geo::fmtDist(a, sizeof(a), t.signal / 1000.0f, useImperial());
      info::valueRow(d, at, TR("Signal"), a, false, rsv, 1);
      const int x0 = 1 + d.getTextWidth(TR("Signal")) + d.getCharWidth(), x1 = right - d.getTextWidth("00.0km") - d.getCharWidth();
      if (x1 - x0 > 2 * lh) signalStrip(d, x0, at, x1 - x0, lh - 1, t.total);
    }
    if (row()) avgRow(d, at, rsv, t);
    if (shape && t.st.any) {
      const int ph = 4 * lh + 2;
      if (f.place(ph + 2)) renderProfile(d, 1, f.at + 2, right - 1, ph, true);
    }
  }

  // The trail's shape in a box, north up: where it began a ring, where it
  // ended a dot.
  void drawShape(DisplayDriver& d, int x, int y, int w, int h) {
    int32_t la0, lo0, la1, lo1;
    if (!_store->boundingBox(la0, lo0, la1, lo1)) return;
    const int in = 2 * miniIconScale(d) + 1;   // room for the marks
    const int iw = w - 1 - 2 * in, ih = h - 1 - 2 * in;
    float k = cosf((la0 + la1) / 2.0e6f * (float)M_PI / 180.0f);
    if (k < 0.05f) k = 0.05f;
    const float gw = (float)(lo1 - lo0) * k, gh = (float)(la1 - la0);
    float sc = gw > 0 ? iw / gw : 1e9f;
    if (gh > 0 && ih / gh < sc) sc = ih / gh;
    const int ox = x + in + (iw - (int)(gw * sc)) / 2, oy = y + in + (ih - (int)(gh * sc)) / 2;
    auto at = [&](int32_t la, int32_t lo, int& px, int& py) {
      px = ox + (int)((float)(lo - lo0) * k * sc + 0.5f);
      py = oy + (int)((float)(la1 - la) * sc + 0.5f);
    };
    gfx::drawTrail(d, *_store, at, [](int, int, int, int) {});
    int px, py;
    const int r = miniIconScale(d);
    at(_store->first().lat_1e6, _store->first().lon_1e6, px, py);
    d.setColor(UIColor::window_bkg);
    d.fillRect(px - r, py - r, 2 * r + 1, 2 * r + 1);
    d.setColor(UIColor::primary_txt);
    info::circle(d, px, py, 2 * r);
    at(_store->last().lat_1e6, _store->last().lon_1e6, px, py);
    d.fillSoftRect(px - 2 * r, py - 2 * r, 4 * r + 1, 4 * r + 1);
  }

  // A meter of the way, start to end, filled where there was signal.
  void signalStrip(DisplayDriver& d, int x, int y, int w, int h, float total) {
    d.drawSoftRect(x, y, w, h);
    const int in = d.sepH() + 1, iw = w - 2 * in;
    float cum = 0;
    for (int i = 1; i < _store->count(); i++) {
      const TrailPoint& a = _store->at(i - 1), &b = _store->at(i);
      if (b.flags & TRAIL_FLAG_SEG_START) continue;
      const int x0 = (int)(cum / total * iw);
      cum += TrailStore::haversineMeters(a.lat_1e6, a.lon_1e6, b.lat_1e6, b.lon_1e6);
      int x1 = (int)(cum / total * iw + 0.5f);
      if (x1 > iw) x1 = iw;
      if ((b.flags & TRAIL_FLAG_SIGNAL) && x1 > x0) d.fillRect(x + in + x0, y + in, x1 - x0, h - 2 * in);
    }
  }

  void renderSummary(DisplayDriver& display) {
    const int top = display.listStart(), bottom = display.height();
    const bool done = finished();
    const trailprofile::Totals t = done ? trailprofile::totals(*_store) : trailprofile::Totals();
    const long view = bottom - top;
    bool shape = false;
    auto blocks = [&](info::Flow& f, int rsv) {
      if (done) finishedBlocks(display, f, rsv, t, shape, (int)view);
      else      summaryBlocks(display, f, rsv);
    };
    info::Flow m = info::Flow::measure();
    blocks(m, 0);
    if (done && view - m.total_px < 6 * display.lineStep()) {   // no room for the map below
      shape = true;
      m = info::Flow::measure();
      blocks(m, 0);
    }
    const int rsv = m.total_px > view ? scrollIndicatorColWidth(display) : 0;
    info::Flow f(top, bottom, _summary_scroll);
    blocks(f, rsv);
    _summary_max_scroll = f.more ? _summary_scroll + 1 : _summary_scroll;
    if (rsv) drawScrollIndicatorPx(display, top, view, f.total_px, view, f.skipped_px);
    // A tall screen (portrait e-ink) has room left under the numbers: the map
    // goes there, below a dotted rule, and the height profile under it when
    // the points carry altitude.
    else if (!shape && bottom - f.y >= 6 * display.lineStep()) {
      info::rule(display, 1, f.y + 2, display.width() - 2);
      const int ph = hasAltitude() ? 4 * display.getLineHeight() : 0;
      renderMap(display, f.y + 4, bottom - 2 - ph);
      if (ph) renderProfile(display, 1, bottom - ph, display.width() - 2, ph, done);
    }
  }

  bool hasAltitude() const { return trailprofile::heights(*_store).any; }

  // The profile as its own view, the whole space under the header.
  void renderProfileView(DisplayDriver& d) {
    const int top = d.listStart();
    if (!hasAltitude()) {
      d.drawTextCentered(d.width() / 2, (top + d.height()) / 2 - d.getLineHeight() / 2, TR("No altitude yet"));
      return;
    }
    renderProfile(d, 1, top, d.width() - 2, d.height() - 1 - top);
  }

  // The height over the distance walked, in x, y, w, h: a framed area, a
  // solid line over a dithered glow, then the climb so far and the highest
  // point under it -- or the lowest and the highest, where the climb is told
  // already.
  void renderProfile(DisplayDriver& d, int x, int y, int w, int h, bool climb_told = false) {
    const int lh = d.getLineHeight(), fh = h - lh - 2;   // the frame; the caption under it
    const trailprofile::Stats st = trailprofile::heights(*_store);
    int lo = st.lo, hi = st.hi;
    if (hi - lo < 20) { const int mid = (hi + lo) / 2; lo = mid - 10; hi = mid + 10; }
    const float total = _store->totalDistanceMeters() > 0 ? (float)_store->totalDistanceMeters() : 1.0f;
    d.drawSoftRect(x, y, w, fh);
    const int ix = x + 2, iy = y + 2, iw = w - 4, ih = fh - 4;
    int px = -1, py = 0;
    trailprofile::walk(*_store, [&](float cum, int alt) {
      int cx = ix + (int)(cum / total * (iw - 1));
      if (cx > ix + iw - 1) cx = ix + iw - 1;
      const int cy = iy + ih - 1 - (alt - lo) * (ih - 1) / (hi - lo);
      if (px >= 0) {
        for (int c = px + 1; c <= cx; c++) {   // each column: the line, the fill under it
          const int ly = py + (cy - py) * (c - px) / (cx - px);
          d.fillRect(c, ly, 1, 1);
          info::fadeColumn(d, c, ly + 2, iy + ih);
        }
      }
      px = cx; py = cy;
    });
    char a[12], b[24];
    const bool imp = _task->useImperial();
    geo::fmtHeight(a, sizeof(a), climb_told ? st.lo : st.gain, imp);
    char hi_t[12];
    geo::fmtHeight(hi_t, sizeof(hi_t), st.hi, imp);
    const int cy = y + fh + 2;
    const MiniIcon& ic = climb_told ? ICON_ARROW_S : ICON_ARROW_NE;
    miniIconDraw(d, x, cy, ic);
    d.setCursor(x + ic.w * miniIconScale(d) + 2, cy);
    d.print(a);
    if (climb_told) {
      const int hx = x + w - d.getTextWidth(hi_t);
      miniIconDraw(d, hx - ICON_ARROW_N.w * miniIconScale(d) - 2, cy, ICON_ARROW_N);
      d.setCursor(hx, cy);
      d.print(hi_t);
      return;
    }
    textfit::fmt(b, sizeof(b), TR("max %s"), hi_t);
    d.drawTextRightAlign(x + w, cy, b);
  }

  void renderList(DisplayDriver& display) {
    const int top    = display.listStart();
    const int step   = display.lineStep();
    const int avail  = display.height() - top - 2;

    if (_store->empty()) {
      display.drawTextCentered(display.width() / 2, top + avail / 2, TR("No trail yet"));
      _list_max_scroll = 0;
      return;
    }

    int visible = avail / step;
    if (visible < 1) visible = 1;
    const int total = _store->count();
    if (visible > total) visible = total;

    int max_scroll = total - visible;
    if (_list_scroll > max_scroll) _list_scroll = max_scroll;
    if (_list_scroll < 0)          _list_scroll = 0;
    _list_max_scroll = max_scroll;

    NodePrefs* p = _task->getNodePrefs();

    for (int i = 0; i < visible; i++) {
      int idx = total - 1 - (_list_scroll + i);
      if (idx < 0) break;
      const TrailPoint& pt = _store->at(idx);

      time_t lt = (time_t)((int32_t)pt.ts + (int32_t)tzMinAt(p, pt.ts) * 60);
      struct tm* ti = gmtime(&lt);

      char dist[12];
      if (idx == 0 || (pt.flags & TRAIL_FLAG_SEG_START)) {
        textfit::copy(dist, sizeof(dist), TR("start"));
      } else {
        const TrailPoint& prev = _store->at(idx - 1);
        float d = TrailStore::haversineMeters(prev.lat_1e6, prev.lon_1e6,
                                                pt.lat_1e6,    pt.lon_1e6);
        char ds[10];
        geo::fmtDist(ds, sizeof(ds), d / 1000.0f, useImperial());
        snprintf(dist, sizeof(dist), "+%s", ds);
      }

      char row[28];
      snprintf(row, sizeof(row), "%02d:%02d  %s",
                ti->tm_hour, ti->tm_min, dist);
      display.setCursor(2, top + i * step);
      display.print(row);
    }

    drawScrollIndicator(display, top, visible * step, total, visible, _list_scroll);
  }

  // Shared map projection: geographic (1e-6 deg) → screen pixels. The scale is
  // isotropic (cos(lat) folded into lon), so a metre maps to the same pixel
  // count on both axes. Built once in renderMap and handed to renderGrid and
  // the marker drawing so the projection equation lives in exactly one place.
  struct MapProjection {
    int32_t min_lat, max_lat, min_lon;
    float   lon_scale_geo, scale;
    int     off_x, off_y, area_x, area_y, area_w, area_h;
    void project(int32_t lat, int32_t lon, int& px, int& py) const {
      px = off_x + (int)((float)(lon - min_lon) * lon_scale_geo * scale);
      py = off_y + (int)((float)(max_lat - lat) * scale);
    }
  };

  // Fold what the map's view takes in (ui-core/MapFrame.h: the trail, the
  // waypoints, people sharing, the route, the target; you always) into a
  // bounding box. What's left out and off the frame is clamped to its edge
  // when drawn. Returns false if empty.
  bool computeBounds(bool have_trail, bool have_gps, int32_t my_lat, int32_t my_lon,
                     int32_t& min_lat, int32_t& min_lon,
                     int32_t& max_lat, int32_t& max_lon, bool kid) const {
    const NodePrefs* np = _task->getNodePrefs();
    const mapframe::Fit f = mapframe::fit(np ? np->map_view : 0, have_trail, !kid && _task->waypoints().count() > 0,
                                          !kid && _task->liveTrack().active(rtc_clock.getCurrentTime()) > 0);
    bool init = false;
    auto fold = [&](int32_t lat, int32_t lon) {
      if (!init) { min_lat = max_lat = lat; min_lon = max_lon = lon; init = true; }
      else {
        if (lat < min_lat) min_lat = lat;
        if (lat > max_lat) max_lat = lat;
        if (lon < min_lon) min_lon = lon;
        if (lon > max_lon) max_lon = lon;
      }
    };
    int32_t a, b, c, d;
    if (have_trail && f.trail && _store->boundingBox(a, b, c, d)) { fold(a, b); fold(c, d); }
    if (f.waypoints && !kid) {
      WaypointStore& wp = _task->waypoints();
      for (int i = 0; i < wp.count(); i++) fold(wp.at(i).lat_1e6, wp.at(i).lon_1e6);
    }
    if (have_gps) fold(my_lat, my_lon);
    else if (have_trail) fold(_store->last().lat_1e6, _store->last().lon_1e6);   // where you were last
    // Live-tracked contacts ([LOC] shares).
    if (f.people) {
      LiveTrackStore& lt = _task->liveTrack();
      uint32_t now = rtc_clock.getCurrentTime();
      for (int i = 0; i < LiveTrackStore::CAPACITY; i++)
        if (lt.isActive(i, now)) fold(lt.slotAt(i).lat_1e6, lt.slotAt(i).lon_1e6);
    }
#if FEAT_ROUTES
    if (f.route && _task->core().guide.slot() >= 0) {   // the route followed, whole
      const RouteInfo& ri = _task->core().guide.info();
      fold(ri.min_lat, ri.min_lon); fold(ri.max_lat, ri.max_lon);
    }
#endif
    // The active target, so a destination you set doesn't sit off-frame.
    if (f.target) { int32_t tla, tlo; if (_task->activeTargetPos(tla, tlo)) fold(tla, tlo); }
    return init;
  }

  // Draw the saved waypoints (label's first two chars beside each, clamped to the
  // frame) and the current-position marker (live GPS, else last trail point).
  void drawMarkers(DisplayDriver& display, const MapProjection& proj,
                   bool have_gps, int32_t my_lat, int32_t my_lon, bool have_trail, int nwp) {
    const int area_x = proj.area_x, area_y = proj.area_y;
    const int area_w = proj.area_w, area_h = proj.area_h;
    WaypointStore& wp = _task->waypoints();
    const int wp_x_max = area_x + area_w - 1, wp_y_max = area_y + area_h - 1;
    // Reserved rectangles of labels already placed this frame, so a dense
    // cluster of points doesn't smear their labels on top of one another.
    // Live-tracked contacts are labelled FIRST so a moving person's name wins a
    // slot over a nearby static waypoint (on a live map the person matters most).
    LblRect occ[40]; int nocc = 0;
    const int lh = display.getLineHeight(), base = area_y + area_h - lh;
    occ[nocc++] = { area_x, base, _scale_w, lh };                              // the scale, bottom left
    if (const char* tag = viewTag()) {                                         // the view's name, bottom right
      const int w = display.getTextWidth(tag);
      occ[nocc++] = { area_x + area_w - w, base, w, lh };
    }
    {
      LiveTrackStore& lt = _task->liveTrack();
      uint32_t now = rtc_clock.getCurrentTime();
      for (int i = 0; i < LiveTrackStore::CAPACITY; i++) {
        if (!lt.isActive(i, now)) continue;
        const LiveTrackStore::Entry& s = lt.slotAt(i);
        int cx, cy; proj.project(s.lat_1e6, s.lon_1e6, cx, cy);
        if (cx < area_x) cx = area_x;  else if (cx > wp_x_max) cx = wp_x_max;
        if (cy < area_y) cy = area_y;  else if (cy > wp_y_max) cy = wp_y_max;
        drawContactMarker(display, cx, cy);
        char s2[LABEL_BYTES];
        drawLabelAvoiding(display, twoLetters(display, s2, s.name), cx, cy, area_x, area_y, area_w, area_h, occ, nocc, 40);
      }
    }
    for (int i = 0; i < nwp; i++) {
      const Waypoint& w = wp.at(i);
      int wx, wy; proj.project(w.lat_1e6, w.lon_1e6, wx, wy);
      if (wx < area_x) wx = area_x;  else if (wx > wp_x_max) wx = wp_x_max;
      if (wy < area_y) wy = area_y;  else if (wy > wp_y_max) wy = wp_y_max;
      drawWaypointMarker(display, wx, wy);
      char s[LABEL_BYTES];
      drawLabelAvoiding(display, twoLetters(display, s, w.label), wx, wy, area_x, area_y, area_w, area_h, occ, nocc, 40);
    }

    if (have_gps) {
      int mx, my; proj.project(my_lat, my_lon, mx, my);
      drawOwnMarker(display, mx, my, _task->ownHeading());
    } else if (have_trail) {
      int ex, ey; proj.project(_store->last().lat_1e6, _store->last().lon_1e6, ex, ey);
      drawCurrentMarker(display, ex, ey);
    }

    // Active target flag, last so it stays legible atop any waypoint/contact it
    // coincides with. Clamped to the frame like the other off-edge markers.
    int32_t tla, tlo;
    if (_task->activeTargetPos(tla, tlo)) {
      int tx, ty; proj.project(tla, tlo, tx, ty);
      if (tx < area_x) tx = area_x;  else if (tx > wp_x_max) tx = wp_x_max;
      if (ty < area_y) ty = area_y;  else if (ty > wp_y_max) ty = wp_y_max;
      drawTargetMarker(display, tx, ty);
    }
  }

  // What the map is fitted to, when that's not All; null at a Manual scale.
  const char* viewTag() const {
    const NodePrefs* np = _task->getNodePrefs();
    if (_map_scale >= 0 || !np || !np->map_view) return nullptr;
#if FEAT_KID_MODE
    if (_task->kidModeActive()) return nullptr;
#endif
    return i18n::tr(mapframe::viewName(np->map_view));
  }

  // The map between top and bottom (default: the whole view under the header).
  void renderMap(DisplayDriver& display, int top = -1, int bottom = -1) {
    if (top < 0)    top = display.listStart();
    if (bottom < 0) bottom = display.height() - 2;

    WaypointStore& wp = _task->waypoints();
    const bool kid = _task->kidModeActive();
    const int nwp = kid ? 0 : wp.count();
    const bool have_trail = !kid && !_store->empty();

    // Live GPS position — lets the map double as a "you + waypoints" view even
    // when no trail is being recorded.
    int32_t my_lat, my_lon;
    const bool have_gps = ownPos(my_lat, my_lon);
    const bool have_live = _task->liveTrack().active(rtc_clock.getCurrentTime()) > 0;
    int32_t tgt_lat, tgt_lon;
    const bool have_tgt = _task->activeTargetPos(tgt_lat, tgt_lon);

#if FEAT_ROUTES
    const RouteGuide& guide = _task->core().guide;
    const bool have_route = guide.slot() >= 0;
#else
    const bool have_route = false;
#endif
    if (!have_trail && nwp == 0 && !have_gps && !have_live && !have_tgt && !have_route) {
      display.drawTextCentered(display.width() / 2, (top + bottom) / 2, TR("No GPS / no trail"));
      return;
    }

    const int area_x = 2;
    const int area_y = top + 1;
    const int area_w = display.width() - 4;
    const int area_h = bottom - top - 2;
    if (area_w < 6 || area_h < 6) return;

    // The box the view takes in (computeBounds), fitted to the area; or, at a
    // Manual scale, the area that many metres wide centred on you. A box of
    // one point (just you) gets the 500 m scale.
    int32_t min_lat = 0, min_lon = 0, max_lat = 0, max_lon = 0;
    computeBounds(have_trail, have_gps, my_lat, my_lon, min_lat, min_lon, max_lat, max_lon, kid);

    float avg_lat_rad = ((min_lat + max_lat) / 2.0e6f) * (float)M_PI / 180.0f;
    float lon_scale_geo = cosf(avg_lat_rad);
    if (lon_scale_geo < 0.05f) lon_scale_geo = 0.05f;

    float lat_span = (float)(max_lat - min_lat);
    float lon_span = (float)(max_lon - min_lon) * lon_scale_geo;

    MapProjection proj;
    proj.lon_scale_geo = lon_scale_geo;
    proj.area_x = area_x;  proj.area_y = area_y;
    proj.area_w = area_w;  proj.area_h = area_h;
    const bool point = lat_span <= 0 && lon_span <= 0;
    if (_map_scale >= 0 || point) {
      const float width_m = mapframe::scaleM(_map_scale >= 0 ? _map_scale : 2, useImperial());
      proj.scale = (float)area_w * M_PER_1E6 / width_m;
      int32_t cla = (min_lat + max_lat) / 2, clo = (min_lon + max_lon) / 2;
      if (_map_scale >= 0) {   // on you, else where the trail ends
        if (have_gps) { cla = my_lat; clo = my_lon; }
        else if (have_trail) { cla = _store->last().lat_1e6; clo = _store->last().lon_1e6; }
      }
      proj.min_lat = proj.max_lat = cla;  proj.min_lon = clo;
      proj.off_x = area_x + area_w / 2;
      proj.off_y = area_y + area_h / 2;
    } else {
      float scale_lat = (float)area_h / (lat_span > 0 ? lat_span : 1.0f);
      float scale_lon = (float)area_w / (lon_span > 0 ? lon_span : 1.0f);
      proj.scale = (scale_lat < scale_lon) ? scale_lat : scale_lon;
      proj.min_lat = min_lat;  proj.max_lat = max_lat;  proj.min_lon = min_lon;
      proj.off_x = area_x + (area_w - (int)(lon_span * proj.scale)) / 2;
      proj.off_y = area_y + (area_h - (int)(lat_span * proj.scale)) / 2;
    }
    _fit_width_m = (float)area_w * M_PER_1E6 / proj.scale;   // where Up / Down step from
    const int clip[4] = { area_x, area_y, area_w, area_h };
    auto inside = [&](int x, int y) { return x >= area_x && y >= area_y && x < area_x + area_w && y < area_y + area_h; };

    renderGrid(display, proj, _map_grid);   // its scale always, the dots with Grid on

#if FEAT_ROUTES
    // The route being followed, dashed under the trail walked; its end marked.
    int ex, ey;
    if (have_route && gfx::drawRoute(display, guide, [&](int32_t la, int32_t lo, int& x, int& y) { proj.project(la, lo, x, y); }, ex, ey, clip)
        && inside(ex, ey))
      drawTargetMarker(display, ex, ey);
#endif

    if (have_trail) {
      int x0, y0;
      proj.project(_store->at(0).lat_1e6, _store->at(0).lon_1e6, x0, y0);
      if (inside(x0, y0)) miniIconDrawCentered(display, x0, y0, ICON_MAP_DOT);
      gfx::drawTrail(display, *_store,
        [&](int32_t la, int32_t lo, int& x, int& y) { proj.project(la, lo, x, y); },
        [&](int xa, int ya, int xb, int yb) {
          if (inside(xa, ya)) drawFilledDot(display, xa, ya);
          if (inside(xb, yb)) drawOpenDot(display, xb, yb);
        }, clip);
      int sx, sy;
      proj.project(_store->first().lat_1e6, _store->first().lon_1e6, sx, sy);
      if (inside(sx, sy)) drawStartMarker(display, sx, sy);
    }

    drawMarkers(display, proj, have_gps, my_lat, my_lon, have_trail, nwp);

    int nx, ny;
    northIconPos(display, area_x, area_w, area_y, nx, ny);
    miniIconDrawTop(display, nx, ny, ICON_MAP_NORTH);

    // Bottom right: the view, when fitted to one that's not All (the scale is
    // bottom left, renderGrid's).
    if (const char* tag = viewTag()) {
      display.setCursor(area_x + area_w - (int)display.getTextWidth(tag), area_y + area_h - display.getLineHeight());
      display.print(tag);
    }
  }

  // Top-left placement of the north marker — flush to the top-right corner of
  // the map area with a small buffer. Shared with renderGrid so its exclusion
  // box always matches exactly where the icon is actually drawn.
  static void northIconPos(DisplayDriver& d, int area_x, int area_w, int area_y,
                           int& nx, int& ny) {
    const int s = miniIconScale(d);
    nx = area_x + area_w - ICON_MAP_NORTH.w * s - 1;
    ny = area_y + 1;
  }

  void renderGrid(DisplayDriver& display, const MapProjection& proj, bool dots = true) {
    const int area_x = proj.area_x, area_y = proj.area_y;
    const int area_w = proj.area_w, area_h = proj.area_h;
    float ppm = proj.scale / M_PER_1E6;            // pixels per metre (isotropic)
    if (ppm <= 0.0f) return;

    // Round scale steps with matching labels. Imperial steps are stored as their
    // metre equivalents but labelled with their exact round ft/mi value. Both
    // tables are parallel (step ↔ label).
    static const float METRIC_STEPS[] = {
      1, 2, 5, 10, 20, 50, 100, 200, 500,
      1000, 2000, 5000, 10000, 20000, 50000, 100000
    };
    static const char* METRIC_LABELS[] = {
      "1m", "2m", "5m", "10m", "20m", "50m", "100m", "200m", "500m",
      "1km", "2km", "5km", "10km", "20km", "50km", "100km"
    };
    static const float IMPERIAL_STEPS[] = {  // 10..2000 ft, then 1..100 mi (metres)
      3.048f, 7.62f, 15.24f, 30.48f, 76.2f, 152.4f, 304.8f, 609.6f,
      1609.344f, 3218.69f, 8046.72f, 16093.44f, 32186.88f, 80467.2f, 160934.4f
    };
    static const char* IMPERIAL_LABELS[] = {
      "10ft", "25ft", "50ft", "100ft", "250ft", "500ft", "1000ft", "2000ft",
      "1mi", "2mi", "5mi", "10mi", "20mi", "50mi", "100mi"
    };
    const bool imp = useImperial();
    const float* STEPS        = imp ? IMPERIAL_STEPS  : METRIC_STEPS;
    const char* const* LABELS = imp ? IMPERIAL_LABELS : METRIC_LABELS;
    const int N_STEPS = imp ? (int)(sizeof(IMPERIAL_STEPS)/sizeof(IMPERIAL_STEPS[0]))
                            : (int)(sizeof(METRIC_STEPS)/sizeof(METRIC_STEPS[0]));

    // Pick the round step nearest ~1/3 of the shorter side, then keep it sparse
    // enough to read on an OLED (≥ MIN_GRID_PX between intersections).
    static const float MIN_GRID_PX = 22.0f;
    int shorter_px = area_w < area_h ? area_w : area_h;
    float target_m = (shorter_px / ppm) / 3.0f;
    int sel = 0;
    for (int si = N_STEPS - 1; si >= 0; si--) { if (STEPS[si] <= target_m) { sel = si; break; } }
    while (sel < N_STEPS - 1 && STEPS[sel] * ppm < MIN_GRID_PX) sel++;

    // Square cells, snapped to the shorter side: divide the shorter dimension
    // into a whole number of equal cells (so the grid touches that pair of
    // borders), use that exact size as the square cell, and centre the whole
    // number of cells that fit along the longer dimension. Result: square grid,
    // reaches the frame top↔bottom (landscape), symmetric left↔right — no
    // one-sided drift, no rectangular cells. Cap so spacing stays ≥ MIN_GRID_PX.
    float step_px   = STEPS[sel] * ppm;
    bool  h_shorter = (area_h <= area_w);
    int   short_px  = h_shorter ? area_h : area_w;
    int   long_px   = h_shorter ? area_w : area_h;
    int   max_short = (int)(short_px / MIN_GRID_PX); if (max_short < 1) max_short = 1;
    int   n_short   = (int)((float)short_px / step_px + 0.5f);
    if (n_short < 1) n_short = 1;
    if (n_short > max_short) n_short = max_short;
    float cell      = (float)short_px / (float)n_short;          // exact square size
    int   n_long    = (int)((float)long_px / cell);              // whole cells that fit
    if (n_long < 1) n_long = 1;
    int   off_long  = (int)(((float)long_px - (float)n_long * cell) / 2.0f + 0.5f);

    // Map the short/long axes back to screen x/y.
    int x0 = h_shorter ? area_x + off_long : area_x;
    int y0 = h_shorter ? area_y            : area_y + off_long;
    int cx = h_shorter ? n_long : n_short;   // cell count along x
    int cy = h_shorter ? n_short : n_long;   // cell count along y

    const char* lbl = LABELS[sel];
    int lh = display.getLineHeight();
    int cw = display.getCharWidth();
    int x_max = area_x + area_w - 1, y_max = area_y + area_h - 1;

    // Exclusion boxes so grid dots don't smear the scale label (bottom-left) or
    // the north marker (top-right) — northIconPos() is the single source of
    // truth for where that icon actually lands, so this box can't drift out of
    // sync with it as the mini-icon scale changes.
    const int s = miniIconScale(display);
    int lbl_x2 = area_x + (int)strlen(lbl) * cw + 1;
    int lbl_y1 = area_y + area_h - lh - 1;
    int nx, ny;
    northIconPos(display, area_x, area_w, area_y, nx, ny);
    int arr_x1 = nx - 1;
    int arr_y2 = ny + ICON_MAP_NORTH.h * s + 1;

    // Grid dots are drawn at mini-icon scale too, so they stay visible instead
    // of shrinking to a single pixel on large-font (e-ink) layouts.
    auto fillSafe = [&](int x, int y) {
      if (x < area_x || x > x_max || y < area_y || y > y_max) return;
      if (x <= lbl_x2 && y >= lbl_y1) return;   // under the scale label
      if (x >= arr_x1 && y <= arr_y2) return;   // under the north arrow
      display.fillRect(x - s / 2, y - s / 2, s, s);
    };

    // A single dot per intersection — cleaner and more legible on an OLED than
    // a 5-pixel cross (whose arms also clipped at the frame edges).
    for (int i = 0; dots && i <= cx; i++) {
      int px = x0 + (int)((float)i * cell + 0.5f);
      if (px > x_max) px = x_max;
      for (int j = 0; j <= cy; j++) {
        int py = y0 + (int)((float)j * cell + 0.5f);
        if (py > y_max) py = y_max;
        fillSafe(px, py);
      }
    }

    display.setCursor(area_x, area_y + area_h - lh);
    display.print(lbl);
    _scale_w = display.getTextWidth(lbl);
  }

  // Map label collision avoidance. Each placed label reserves a rectangle; a new
  // label tries up to four offsets around its marker (upper-right, upper-left,
  // lower-right, lower-left) and is skipped — the marker still shows — if none
  // fit on-frame without overlapping an already-placed one. On a dense map this
  // drops a few labels instead of smearing them into an unreadable blob.
  struct LblRect { int x, y, w, h; };
  // A map label: the name's first two letters, as the display's font has them.
  static const int LABEL_BYTES = 9;
  static const char* twoLetters(DisplayDriver& d, char (&out)[LABEL_BYTES], const char* name) {
    size_t n = 0;
    for (int k = 0; k < 2 && name[n]; k++)
      do n++; while (((uint8_t)name[n] & 0xC0) == 0x80);
    char two[LABEL_BYTES];
    if (n >= sizeof(two)) n = sizeof(two) - 1;
    memcpy(two, name, n);
    two[n] = '\0';
    d.translateUTF8ToBlocks(out, two, sizeof(out));
    return out;
  }
  static bool rectsOverlap(int ax, int ay, int aw, int ah, int bx, int by, int bw, int bh) {
    return ax < bx + bw && bx < ax + aw && ay < by + bh && by < ay + ah;
  }
  static void drawLabelAvoiding(DisplayDriver& d, const char* s, int wx, int wy,
                                int ax, int ay, int aw, int ah,
                                LblRect* occ, int& nocc, int occ_max) {
    if (!s[0]) return;
    int tw = (int)d.getTextWidth(s);
    int ch = d.getLineHeight();
    const int cand[4][2] = { { wx + 4, wy - 3 }, { wx - 4 - tw, wy - 3 },
                             { wx + 4, wy + 3 }, { wx - 4 - tw, wy + 3 } };
    for (int c = 0; c < 4; c++) {
      int lx = cand[c][0], ly = cand[c][1];
      if (ly + ch > ay + ah) ly = ay + ah - ch;   // a marker at the bottom edge: beside it
      if (ly < ay) ly = ay;
      if (lx < ax || lx + tw > ax + aw) continue;
      bool clash = false;
      for (int k = 0; k < nocc; k++)
        if (rectsOverlap(lx, ly, tw, ch, occ[k].x, occ[k].y, occ[k].w, occ[k].h)) { clash = true; break; }
      if (clash) continue;
      d.setCursor(lx, ly);
      d.print(s);
      if (nocc < occ_max) occ[nocc++] = { lx, ly, tw, ch };
      return;
    }
    // No free slot — skip the label; the marker alone still conveys the point.
  }

  static void drawFilledDot(DisplayDriver& d, int cx, int cy) {
    miniIconDrawCentered(d, cx, cy, ICON_MAP_DOT);
  }
  // Hollow diamond — distinct from the trail's dots (○●), start (+) and
  // current (✕) markers.
  static void drawWaypointMarker(DisplayDriver& d, int cx, int cy) {
    miniIconDrawCentered(d, cx, cy, ICON_MAP_WAYPOINT);
  }
  static void drawOpenDot(DisplayDriver& d, int cx, int cy) {
    miniIconDrawCentered(d, cx, cy, ICON_MAP_RING);
  }
  static void drawStartMarker(DisplayDriver& d, int cx, int cy) {
    miniIconDrawCentered(d, cx, cy, ICON_MAP_START);
  }
  static void drawCurrentMarker(DisplayDriver& d, int cx, int cy) {
    miniIconDrawCentered(d, cx, cy, ICON_MAP_CURRENT);
  }
  // Filled diamond — a contact whose position arrived via a [LOC] share.
  static void drawContactMarker(DisplayDriver& d, int cx, int cy) {
    miniIconDrawCentered(d, cx, cy, ICON_MAP_CONTACT);
  }
  // Flag — the active Locator/Nav target. Drawn last (on top) so it stays
  // legible even when it lands on the same spot as a waypoint or contact.
  static void drawTargetMarker(DisplayDriver& d, int cx, int cy) {
    miniIconDrawCentered(d, cx, cy, ICON_MAP_TARGET);
  }
};
