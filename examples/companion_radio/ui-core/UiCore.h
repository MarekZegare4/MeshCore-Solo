#pragma once
// UI Core: hardware-independent UI state and logic shared by every frontend
// (ui-new on the OLED / e-ink boards, ui-lvgl on the L2). See
// docs/solo/developer/ui-core.md.
//
// The Core is MyMesh's Listener: it files incoming/outgoing messages into the
// history, keeps the unread counters, runs the engines, and tells the frontend
// what happened through `events` (drained from the frontend's loop()). The
// frontend implements UiCoreHost for the few things the Core still asks of it.
//
// The Core is header-only and compiled as part of the frontend's single
// translation unit (its UITask.cpp includes this file), so no platformio.ini
// needs a new source filter or include path. It relies on the same globals the
// frontend does (the_mesh, rtc_clock).

#include <helpers/ClockRange.h>
#include "../TextFit.h"
#include "Every.h"
#include "MessageHistory.h"
#include "../i18n/LangPack.h"   // the language pack, found at begin()
#ifdef HIST_FLASH
#include "ChannelControl.h"   // chanctl::saved()
#include "HistoryLog.h"
#endif
#include "DmUnreadTable.h"
#include "UntilRead.h"
#include "UiEvents.h"
#include "UiCoreHost.h"
#include "ClockEngine.h"
#include "SunMath.h"
#include "Telemetry.h"
#include "NodeStatus.h"
#include "Neighbours.h"
#include "PingEngine.h"
#include "PathEditor.h"
#include "CourseEngine.h"
#include "PacketFlow.h"
#include "SignalMeter.h"
#include "LiveShareEngine.h"
#include "LocatorEngine.h"
#include "TrailEngine.h"
#include "WaypointModel.h"
#include "ChannelControl.h"
#include "AdminSession.h"
#include "RoomSessions.h"
#include "ContactControl.h"
#include "HopRoute.h"   // after ContactControl (hopName)
#include "RadioControl.h"
#include "RepeaterControl.h"
#include "SosEngine.h"
#include "SosAlarm.h"
#include "CoverageRecorder.h"
#include "BattLearn.h"
#if FEAT_ROUTES
#include "RouteGuide.h"
#endif

class UiCore : public MyMesh::Listener {
public:
  void begin(NodePrefs* prefs, SensorManager* sensors, UiCoreHost* host) {
    _host = host;
    _prefs = prefs;
    _sensors = sensors;
#if I18N_PACKS
    i18n::pack::packs().begin();   // the language pack in flash, if there is one
#endif
    if (prefs) i18n::setLanguage(prefs->ui_lang);   // before the first screen is drawn
    clock.begin(prefs, &events);
    ping.begin(prefs);
    route.begin(prefs, &ping);
    course.begin(sensors);
    compass.begin(prefs);
    course.setCompass(&compass);
    flow.begin(prefs, &course, sensors);
    live_share.begin(prefs, &course, &events);
    node_status.begin(&live_share.track());
    locator.begin(prefs, &course, &live_share, &events);
    trail.begin(prefs, &course, &sig_meter);
    sos.begin(prefs);
#if FEAT_ROUTES
    guide.begin(prefs, &course, &events);
#endif
    waypoints.begin(&locator);   // loads /waypoints
#ifdef HIST_FLASH
    history_log.begin(prefs, &history, &dm_unread);
#endif
  }

  // Driven from the frontend's loop(), before it drains `events`.
  void loop() {
#if FEAT_KID_MODE
    const bool kid = kidModeActive();
#else
    const bool kid = false;
#endif
    // Background delivery: resend pending on-device DMs whose ACK timed out,
    // and finalise the ✗ marker; free DM unread slots the ring no longer backs.
    if (!kid) history.tickDmResends();
    // A scan of the DM ring per unread sender (13 ms on a full one in PSRAM):
    // once the ring has changed, and now and then whatever it did.
    const uint32_t ring = (uint32_t)history.dmHistCount() << 16 | (uint16_t)(history.dmHistCount() ? history.dmHistPosNewest(0) : 0);
    if (_next_reconcile.due(ring != _reconciled ? 1000 : 60000)) {
      _reconciled = ring;
      dm_unread.reconcile(history);
    }
#ifdef HIST_FLASH
    history_log.loop();
#endif
    clock.loop();
    if (clock.takeSosAnswered()) sos_alarm.answered(millis());
    if (!clock.isRinging() && until_read.due(millis())) soundUnread();
    compass.loop(millis());
    course.loop();
    compassPlace();
    if (!kid) {
      live_share.loop();
      node_status.loop();
      neighbours.loop();
      locator.loop();
      trail.loop();
#if FEAT_ROUTES
      guide.loop();
#endif
      admin.loop();
      rooms.loop();
      if (!sos.idle()) sosLoop();
      if (coverage.available()) {
        CoverageRecorder::Fix f;
        bool have = coverageFix(f);
        coverage.tick(have, f, rtc_clock.getCurrentTime());
      }
    }
  }

  UiEventQueue events;      // Core → frontend; drained by the frontend's loop()

#if FEAT_ROUTES
  // Track back: the trail written as a route (PlannedRoutes::TRAIL_SLOT) and
  // followed backwards, so it runs as a route does: on any screen, through a
  // restart, with Off route / Back on route. It replaces a route followed. A
  // trail longer than a route holds keeps every k-th point (and its ends).
  // False with no trail to walk back or no room on the flash.
  bool startTrackBack() {
    const TrailStore& s = trail.store();
    const int n = s.count();
    TrailPoint last;   // the newest sample: the candidate (TrailStore::addPoint), else the newest stored point
    int pts = n;       // the stored points before `last`
    if (!s.pendingPoint(last)) {
      if (n < 2) return false;
      last = s.at(n - 1);
      pts = n - 1;
    }
    if (pts < 1) return false;
    guide.stop();
    const int max = PlannedRoutes::MAX_POINTS;
    const int stride = (pts + max - 2) / (max - 1);   // ceil(pts / (max - 1))
    const int m = (pts + stride - 1) / stride + 1;    // 0, stride, 2*stride ... and `last`
    PlannedRoutes up;
    if (!up.begin(PlannedRoutes::TRAIL_SLOT, (uint16_t)m, 0, "Track back")) return false;
    bool ok = true;
    for (int i = 0; ok && i < pts; i += stride) ok = up.add(s.at(i).lat_1e6, s.at(i).lon_1e6, ROUTE_ELE_NONE);
    ok = ok && up.add(last.lat_1e6, last.lon_1e6, ROUTE_ELE_NONE);
    if (!ok) { up.abort(); return false; }
    if (!up.finish()) return false;
    return guide.start(PlannedRoutes::TRAIL_SLOT, true);
  }
#endif

  // The status bar's signal reading, against the spreading factor the radio
  // is on now (a repeater profile's while relaying on it).
  SignalMeter::Reading signalNow() const {
    uint8_t sf = _prefs ? _prefs->sf : 10;
    if (_prefs && the_mesh.repeating() && _prefs->repeater_use_profile && the_mesh.repeaterProfileValid())
      sf = _prefs->repeater_sf;
    return sig_meter.read(millis(), sf);
  }
  // The repeater behind it for Status / Diag: its name (a contact's, else
  // ?hash) and "-4.5 dB 12 min ago" (fits a Diag row); false with "none in 30 min" or "none
  // yet" in name when there is none to show.
  bool signalRepeater(char* name, size_t n, char* snr, size_t m, bool compact = false) const {
    const SignalMeter::Reading r = signalNow();
    if (snr && m) snr[0] = 0;
    if (r.age < SignalMeter::STALE) {
      textfit::copy(name, n, r.age == SignalMeter::NONE ? (compact ? TR("none 30m") : TR("none in 30 min")) : TR("none yet"));
      return false;
    }
    contactctl::hopName((uint8_t)((r.hash_len - 1) << 6 | 1), r.hash, 0, name, n);
    const unsigned mins = (unsigned)(r.ago_ms / 60000);
    if (snr && m) {
      if (compact) snprintf(snr, m, "%.1fdB %um", r.snr_x4 / 4.0f, mins);   // a 128 px row
      else if (mins) textfit::fmt(snr, m, TR("%.1f dB %u min ago"), r.snr_x4 / 4.0f, mins);
      else      textfit::fmt(snr, m, TR("%.1f dB just now"), r.snr_x4 / 4.0f);
    }
    return true;
  }

  // ── Engines ───────────────────────────────────────────────────────────────
  ClockEngine clock;        // alarm / countdown / ring
  NodeStatus  node_status;  // another node's battery, uptime, sensors, asked for
  Neighbours  neighbours;   // whom a repeater hears, asked for
  PingEngine  ping;         // single in-flight ping / trace + last result
  PathEditor  route;        // route to a node: edit, trace out and back, save
  Compass     compass;      // which way the device faces, on a board with a magnetometer
  CourseEngine course;      // GPS position + course-over-ground ring
  PacketFlow  flow;         // packets heard, as lines between nodes for the map
  SignalMeter sig_meter;    // how well repeaters were heard lately (status bar bars)
  HopRoute    hop_route;    // a route written in a message ({path}), placed for the map
  LiveShareEngine live_share; // [LOC] auto-share session + peers' shared positions
  LocatorEngine locator;    // active target, geofence crossings, proximity beeper
  TrailEngine  trail;       // GPS trail store, sampling, auto-pause, shutdown save
  AdminSession admin;       // remote repeater / room admin: login + CLI round trips
  RoomSessions rooms;       // room server logins for posting (messages screens)
  SosEngine    sos;         // countdown, repeats, the ACK word
  SosAlarm     sos_alarm;   // someone else's: who has been answered with a key
  CoverageRecorder coverage; // MatterMap recording, opt-in; begun only by a frontend that can upload (ui-lvgl)
#if FEAT_ROUTES
  RouteGuide   guide;       // following a planned route (Tools > Trail > Routes)
#endif
#if BATT_LEARN
  battlearn::Learner batt_learn; // the cell's curve from a run down to the shutdown (Battery curve)

  // Learning: switched on, and the curve not one set by hand.
  bool battLearning() const {
    return _prefs && _prefs->batt_learn &&
           battlearn::source(_prefs->batt_curve_mv, _prefs->batt_curve_src) != battlearn::MANUAL;
  }
  // Every few seconds from the frontend's battery check, for tick(): the run
  // kept on flash as it goes, and at the first reading a run found there
  // taken up again or finished (BattLearn.h).
  void battLearnTick(uint32_t now, int mv, bool external, bool screen_on) {
    if (mv <= 0) return;
    if (!_bl_restored) { _bl_restored = true; battLearnRestore(now, mv, external); }
    const bool was = batt_learn.state() == battlearn::RUNNING;
    batt_learn.tick(now, mv, external, screen_on);
    if (batt_learn.state() != battlearn::RUNNING) { if (was) battLearnForget(); return; }
    if (batt_learn.saveDue() && battLearning()) battLearnSave(now);
  }
#endif
  // The battery reading, every few seconds from the frontend's check of it:
  // once on the way down past each of battery::LowWarn's levels.
  void batteryTick(int mv, bool external) {
    if (mv < battery::CURVE_MIN_MV) return;   // no cell on it
    const int pct = battery::percent(mv, _prefs ? _prefs->low_batt_mv : 0);
    if (!_low_warn.tick(pct, external)) return;
    char text[24];
    textfit::fmt(text, sizeof(text), TR("Battery low: %d%%"), pct);
    events.push(UiEventType::BatteryLow, text);
  }
#if BATT_LEARN
  // At the low-battery shutdown, before the prefs are saved: the run's curve
  // into them, when the run counts.
  bool battLearnOnShutdown() {
    if (!battLearning()) return false;
    uint16_t old[battery::CURVE_PTS], out[battery::CURVE_PTS];
    const uint8_t runs = battLearnOld(old);
    const bool ok = batt_learn.finish(millis(), _prefs->low_batt_mv, old, runs, out);
    battLearnForget();
    if (ok) battLearnApply(out, runs);
    else if (batt_learn.lastTooShort()) _prefs->batt_learn_note = battlearn::NOTE_SHORT;
    return ok;
  }
  // Switched off by hand: the run ends (a restart keeps it, to go on).
  void battLearnOnPowerOff() { battLearnForget(); }
  // NodePrefs::batt_learn_note's message, shown at the next battery check.
  static const char* battLearnNoteText(uint8_t note) {
    return note == battlearn::NOTE_SHORT ? TR("Battery run under 6 h: not learned") : TR("Battery curve learned");
  }
#endif

  // Where you're headed, if anywhere: the next bend of the route followed (or
  // of Track back), else the Locator target. Both compasses point at it.
  bool goalPos(int32_t& lat, int32_t& lon) const {
#if FEAT_ROUTES
    if (guide.active() && guide.target(lat, lon)) return true;
#endif
    return locator.activeTargetPos(lat, lon);
  }

  // ── Models ────────────────────────────────────────────────────────────────
  MessageHistory history;   // channel + DM rings, delivery state, channel unread
#ifdef HIST_FLASH
  HistoryLog     history_log; // the same messages on flash, across a power-off
#endif
  DmUnreadTable  dm_unread; // per-contact DM unread counters
  UntilRead      until_read;   // Alerts > Until read
  WaypointModel  waypoints; // saved places, persisted to /waypoints

  // ── Unread ────────────────────────────────────────────────────────────────
  // Messages waiting in the companion-app offline queue (0 = the app synced).
  int     msgCount() const {
#if FEAT_KID_MODE
    if (kidModeActive()) return kidUnreadTotal();
#endif
    return _queue_len;
  }
#if FEAT_KID_MODE
  bool    kidModeActive() const { return the_mesh.kidModeActive(); }
  int     kidUnreadTotal() const {
    return history.chUnread(the_mesh.kidAllowedChannel());
  }
  __attribute__((noinline)) void refreshKidChannel() {
    until_read.stop();
    events.purgeKidUnsafe(false);
    if (_host) _host->onKidModeChanged(true);
  }
  // Canonical Kid Mode transition (UI + CLI). Enforces PIN + valid channel on
  // enable and performs full background/session teardown.
  kidmode::EnableErr setKidMode(bool on) {
    if (!_prefs) return kidmode::ENABLE_NO_PIN;
    if (on) {
      const kidmode::EnableErr err = kidmode::checkEnable(_prefs, the_mesh.kidChannelValid());
      if (err != kidmode::ENABLE_OK) return err;
      // Stand down any active real SOS before flipping kid_mode so MECP B03 cancel can transmit.
      stopSos();
      _prefs->kid_mode = 1;
      const bool stop_ring = clock.isSosRinging() || clock.isTimerRinging();
      events.purgeKidUnsafe(stop_ring || !clock.isRinging());
      if (stop_ring) clock.endRing();
      clock.stopTimer();
      until_read.stop();
      the_mesh.kidTeardown();
      history.cancelPendingDmResends();
      live_share.restartSession();
      live_share.track().clear();
      locator.reset();
      trail.setActive(false);
#if defined(ESP32) || defined(SIM_PLATFORM)
      coverage.finishNow();
#endif
      hop_route.close();
#if HAS_COMPASS
      compass.cancel();
#endif
      rooms.clear();
      admin.clear();
      ping.resetState();
      route.cancelAsync();
      node_status.resetState();
      neighbours.resetState();
      flow.clear();
    } else {
      if (!_prefs->kid_mode) return kidmode::ENABLE_OK;
      _prefs->kid_mode = 0;
      _queue_len = the_mesh.offlineQueueLen();
    }
    the_mesh.savePrefs();
    the_mesh.applyRadioPrefs();
    if (_host) _host->onKidModeChanged(on);
    return kidmode::ENABLE_OK;
  }
#endif
  int     roomUnread() const {
#if FEAT_KID_MODE
    if (kidModeActive()) return 0;
#endif
    return dm_unread.rooms();
  }
  void    clearRoomUnread()                       { dm_unread.clearRooms(); }
  // DM unread, clamped to what the DM ring still holds.
  int     dmUnreadTotal() const {
#if FEAT_KID_MODE
    if (kidModeActive()) return 0;
#endif
    return dm_unread.total(history);
  }
  uint8_t dmUnread(const uint8_t* pub_key) const  { return dm_unread.get(history, pub_key); }
  bool    dmUnreadOverflow(const uint8_t* pub_key) const { return dm_unread.overflow(pub_key); }
  bool    anyDMUnreadOverflow() const {
#if FEAT_KID_MODE
    if (kidModeActive()) return false;
#endif
    return dm_unread.anyOverflow();
  }
  void    clearDMUnread(const uint8_t* pub_key)   { dm_unread.clear(pub_key); }
  void    clearAllDMUnread()                      { dm_unread.clearAll(); }
  // Every conversation read: direct, channels, rooms.
  // A key or a touch: someone is there. True when a sound that repeats until
  // read was on: what plays of it is the frontend's to stop.
  bool    userInput() { return until_read.input(millis()); }
  void    markAllRead() { until_read.stop(); dm_unread.clearRooms(); dm_unread.clearAll(); history.clearAllChannelUnread(); }
  // One conversation deleted, kept copies too. False: not all of it could be
  // (MessageHistory::deleteDms).
  bool    deleteMessages(const uint8_t* pub_key) { clearDMUnread(pub_key); return history.deleteDms(pub_key); }
  // What "Delete" on a contact, a room or a channel takes: the rows of the
  // frontends' question, in this order.
  enum DeleteWhat : uint8_t { DEL_MESSAGES, DEL_ONLY, DEL_BOTH, DEL_WHAT_COUNT };
  // False: the messages couldn't all go (the flash full), and the contact or
  // channel is still there, so that they can be tried again.
  bool    deleteContact(const uint8_t* pub_key, uint8_t what) {
#if FEAT_KID_MODE
    if (kidModeActive()) return false;
#endif
    if (what != DEL_ONLY && !deleteMessages(pub_key)) return false;
    return what == DEL_MESSAGES || the_mesh.deleteContactByKey(pub_key);
  }
  bool    deleteChannel(int ch, uint8_t what) {
#if FEAT_KID_MODE
    if (kidModeActive()) return false;
#endif
    if (what != DEL_ONLY && !history.deleteChannelMsgs(ch)) return false;
    return what == DEL_MESSAGES || chanctl::remove(ch);
  }
#ifdef HIST_FLASH
  void    deleteHistory() { history_log.erase(); markAllRead(); }   // Settings > Messages > Delete history
#endif

  // ── Actions ───────────────────────────────────────────────────────────────
  // Send a DM composed on the device and file it (with end-to-end ACK tracking
  // and auto-resend) into the history. False if it couldn't be sent.
  bool sendDirectText(const ContactInfo& to, const char* text
#if FEAT_KID_MODE
                      , bool allow_kid = false
#endif
  ) {
#if FEAT_KID_MODE
    const bool kid = kidModeActive();
    if (kid && !allow_kid) return false;
#endif
    uint32_t send_ts = rtc_clock.getCurrentTime();
    uint32_t expected_ack = 0, est_timeout = 0;
    if (the_mesh.sendMessage(to, send_ts, 0, text, expected_ack, est_timeout) <= 0) return false;
#if FEAT_KID_MODE
    // Local CLI sends while Kid Mode is active transmit without polluting
    // on-device history or queuing ACK_PENDING resends (matches CMD_SEND_TXT_MSG).
    if (kid) return true;
#endif
    uint32_t tag = 0, deadline = 0;
    if (expected_ack) {
      tag = expected_ack;
      // Generous margin over the base estimate so a slow multi-hop ACK isn't
      // prematurely shown as failed.
      deadline = millis() + est_timeout + 4000;
    }
    history.storeDMMsg(to.id.pub_key, true, text, tag, deadline, tag ? send_ts : 0,
                       _prefs ? _prefs->dm_resend_count : 0);
    return true;
  }

  // Send a channel post composed on the device, file it as "Me: …" with the
  // relay marker armed, and treat the channel as read. False if not sent.
  bool sendChannelText(uint8_t channel_idx, const char* text
#if FEAT_KID_MODE
                       , bool allow_kid = false
#endif
  ) {
#if FEAT_KID_MODE
    const bool skip_hist = !the_mesh.kidChannelAllowed(channel_idx);
    if (skip_hist && !allow_kid) return false;
#endif
    ChannelDetails ch;
    if (!the_mesh.getChannel(channel_idx, ch)) return false;
    if (!the_mesh.sendGroupMessage(rtc_clock.getCurrentTime(), ch.channel,
                                   the_mesh.getNodeName(), text, strlen(text))) return false;
#if FEAT_KID_MODE
    if (skip_hist) return true;
#endif
    char entry[MSG_TEXT_BUF];
    textfit::fmt(entry, sizeof(entry), "Me: %s", text);
    int pos = addChannelMsg(channel_idx, entry, 0, nullptr, 0, true);
    if (pos >= 0) history.armChannelRelay(pos, the_mesh.lastChannelRelaySeq());
    history.setChUnread(channel_idx, 0);
    return true;
  }

  // SOS: the GPS on for the fix (back off afterwards if it was off), the repeater
  // at rest (maybe on a profile of its own, and the message goes to the user's own
  // network), then SosEngine's countdown. All of it ends with stopSos().
  // trial: see SosEngine.h. A real one doesn't wait for a trial to end.
  void startSos(bool trial = false) {
#if FEAT_KID_MODE
    if (kidModeActive()) return;
#endif
    if (sos.trial() && !trial) sos.stop();
    if (!sos.idle()) return;
    holdGps(GPS_FOR_SOS, true);
    rptctl::rest(_prefs, true);
    the_mesh.holdAutoAdvert(true);   // the beacon is the advert now, at full precision
    sos.start(millis(), trial);
    _host->onSosRunning(true);
  }
  void stopSos() {
    if (sos.idle()) return;
    if (sos.sent() && !sos.trial()) {   // they were told: now that it's over (MECP B03)
      char text[16];
      SosEngine::endText(text, sizeof(text));
      sosSendAll(text);
    }
    sos.stop();
    holdGps(GPS_FOR_SOS, false);
    rptctl::rest(_prefs, false);
    the_mesh.holdAutoAdvert(false);
    _host->onSosRunning(false);
  }

  // GPS power: the sensor manager's "gps" setting, persisted as
  // NodePrefs::gps_enabled (MyMesh::applyGpsPrefs() restores it at boot).
  bool gpsAvailable() const { return gpsSettingIndex() >= 0; }
  // A GPS not found at the start, looked for again (issue #72): false when
  // the board can have none; then gpsSearching() while it listens.
  bool searchGps(uint32_t ms) { return _sensors && _sensors->searchGps(ms); }
  bool gpsSearching() const { return _sensors && _sensors->gpsSearching(); }
  bool gpsEnabled() const {
    int i = gpsSettingIndex();
    return i >= 0 && strcmp(_sensors->getSettingValue(i), "1") == 0;
  }
  // The user's switch. Off is off, whatever held it on (holdGps).
  // False when the board has no GPS.
  // save = false: the caller has the prefs written later (the L2 on leaving
  // the screen -- a flash write mid-tap stalls the switch's animation).
  bool setGpsEnabled(bool on, bool save = true) {
    if (gpsSettingIndex() < 0) return false;
    _sensors->setSettingValue("gps", on ? "1" : "0");
    if (_prefs) _prefs->gps_enabled = on ? 1 : 0;
    if (!on) _gps_holds = 0;
    if (save) the_mesh.savePrefs();
    return true;
  }
  // The GPS on for a while for an SOS or a !gps fix, the switch as the user
  // left it (so a save meanwhile keeps their choice): back to it when the
  // last one lets go.
  enum GpsHold : uint8_t { GPS_FOR_SOS = 1, GPS_FOR_FIX = 2 };
  void holdGps(GpsHold who, bool on) {
    if (!gpsAvailable()) { _gps_holds = 0; return; }
    if (on) _gps_holds |= who; else _gps_holds &= ~who;
    const bool want = _gps_holds || (_prefs && _prefs->gps_enabled);
    if (want != gpsEnabled()) _sensors->setSettingValue("gps", want ? "1" : "0");
  }

  // The fixed position (L2: GPS > Options): where adverts say you are while the
  // GPS is off -- the sensor manager's node_lat / node_lon, saved with the prefs
  // as the app's CMD_SET_ADVERT_LATLON does. With the GPS on, each fix overwrites it.
  bool fixedPosition(int32_t& lat, int32_t& lon) const {
    lat = (int32_t)lround(_sensors->node_lat * 1e6);
    lon = (int32_t)lround(_sensors->node_lon * 1e6);
    return lat != 0 || lon != 0;
  }
  void setFixedPosition(int32_t lat, int32_t lon) {   // 0, 0: none
    _sensors->node_lat = lat / 1e6;
    _sensors->node_lon = lon / 1e6;
    the_mesh.savePrefs();
  }

  // The sun `off` days from today where the device is: by the GPS, else the last
  // fix, else the position saved (a hundred km off is a few minutes). `date`:
  // that day, local, at noon.
  enum SunState : uint8_t { SUN_OK, SUN_NO_TIME, SUN_NO_PLACE };
  SunState sunDay(int off, sunmath::Day& out, struct tm& date) const {
    const uint32_t now = rtc_clock.getCurrentTime();
    int16_t tz = tzMinAt(_prefs, now);
    if (!localTm(now, tz, date) || date.tm_year < 120) return SUN_NO_TIME;
    uint32_t noon = now + 43200 - (date.tm_hour * 3600UL + date.tm_min * 60UL + date.tm_sec) + off * 86400L;
    const int16_t then = tzMinAt(_prefs, noon);   // summer time may begin or end in between
    noon -= (then - tz) * 60L;
    if (!localTm(noon, then, date)) return SUN_NO_TIME;
    int32_t lat, lon;
    uint32_t age;
    if (!course.currentLocation(lat, lon) && !course.lastFix(lat, lon, age) && !fixedPosition(lat, lon)) return SUN_NO_PLACE;
    out = sunmath::day(noon, lat, lon, then);
    return SUN_OK;
  }
  // The clock page's Sunrise and Sunset; false for another field.
  bool sunField(uint8_t f, char* v, size_t n) const {
    if (f != telemetry::SUNRISE && f != telemetry::SUNSET) return false;
    sunmath::Day d;
    struct tm t;
    const SunState st = sunDay(0, d, t);
    if (st == SUN_NO_PLACE) textfit::copy(v, n, TR("no fix"));
    else if (st == SUN_OK && d.kind == sunmath::Day::NORMAL)
      sunmath::clock(v, n, f == telemetry::SUNRISE ? d.rise : d.set, _prefs && _prefs->clock_12h);
    else snprintf(v, n, "--");
    return true;
  }

  // The Bluetooth PIN (L2: a tap on Settings > Bluetooth): NodePrefs::ble_pin,
  // six digits, or 0 for a new random one each start (shown on screen). Used
  // from the next start, like the app's CMD_SET_DEVICE_PIN.
  static bool validBlePin(uint32_t pin) { return pin == 0 || (pin >= 100000 && pin <= 999999); }
  bool setBlePin(uint32_t pin) {
    if (!_prefs || !validBlePin(pin)) return false;
    _prefs->ble_pin = pin;
    the_mesh.savePrefs();
    return true;
  }

  // Settings > Clock, set by hand. Going back costs something: others keep
  // the newest timestamp they had from us, so our adverts (a new name or
  // position) and our logins to repeaters and rooms look old to them until
  // the clock is past it again. More than CLOCK_ASK_BACK back is asked first.
  static const uint32_t CLOCK_ASK_BACK = 300;
  static uint32_t clockBackBy(uint32_t utc) {
    uint32_t now = rtc_clock.getCurrentTime();
    return now > 1000000000UL && utc < now ? now - utc : 0;
  }
  // How far back, "20 min" / "3 h" / "5 days".
  static void clockBackSpan(char* b, int n, uint32_t back) {
    if (back < 5400) snprintf(b, n, "%lu min", (unsigned long)((back + 59) / 60));
    else if (back < 172800UL) snprintf(b, n, "%lu h", (unsigned long)((back + 1800) / 3600));
    else { const unsigned long d = (back + 43200) / 86400; textfit::fmt(b, n, TRP("%lu day", "%lu days", d), d); }
  }
  // "Adverts, logins wait 20 min" for a clock set `back` seconds back.
  static void clockBackCost(char* b, int n, uint32_t back) {
    char span[16];
    clockBackSpan(span, sizeof(span), back);
    textfit::fmt(b, n, TR("Adverts, logins wait %s"), span);
  }
  void setClock(uint32_t utc) { the_mesh.setClock(utc); }
  // The local date and time now, the clock's own fields; false while it isn't set.
  bool localNow(struct tm& t) const {
    uint32_t now = rtc_clock.getCurrentTime();
    return localTm(now, tzMinAt(_prefs, now), t);
  }

  // Settings > System > Factory reset: everything erased, then a restart
  // straight away -- no shutdown flush, which would write the prefs back.
  // Returns only when the erase failed.
  void factoryReset() {
    if (the_mesh.factoryReset()) board.reboot();
  }

  // GPS duty cycle (NodePrefs::gps_interval, seconds; 0 = always on) to the sensor layer.
  void applyGpsInterval() {
    if (!_sensors || !_prefs) return;
    char buf[12];
    snprintf(buf, sizeof(buf), "%lu", (unsigned long)_prefs->gps_interval);
    _sensors->setSettingValue("gps_interval", buf);
  }

  UiCoreHost* host() { return _host; }
  NodePrefs*  prefs() { return _prefs; }

  // ════ MyMesh::Listener ════════════════════════════════════════════════════

  void onQueueSizeChanged(int msgcount) override {
    _queue_len = msgcount;
    if (msgcount == 0) {   // the app drained the queue: read there
      until_read.stop();
      dm_unread.appRead();
      history.appReadChannels();
    }
  }

  void onACKRecv(uint32_t ack_crc) override { history.markDmDelivered(ack_crc); }
  void onAdvertHeard(bool was_flood) override {
#if FEAT_KID_MODE
    if (kidModeActive()) return;
#endif
    events.push(UiEventType::AdvertHeard, nullptr, was_flood);
  }
  void onAdvertPosition(const uint8_t* pub_key, const char* name, int32_t lat_1e6, int32_t lon_1e6) override {
#if FEAT_KID_MODE
    if (kidModeActive()) return;
#endif
    live_share.onAdvertPosition(pub_key, name, lat_1e6, lon_1e6);
  }
  void onPacketHeard(const mesh::Packet* pkt) override {
    sig_meter.onHeard(pkt, millis());
#if FEAT_KID_MODE
    if (kidModeActive()) return;
#endif
    flow.onHeard(pkt);
    if (coverage.available() && _prefs && _prefs->cov_on) {
      CoverageRecorder::Fix f;
      bool have = coverageFix(f);
      coverage.onPacket(pkt, pkt->getSNR(), radio_driver.getLastRSSI(), have, f, rtc_clock.getCurrentTime());
    }
  }
  // The fix for a coverage row: the last one and its age; accuracy HDOP x 5 m
  // (MatterMesh OS's estimate), -1 when the GPS doesn't say.
  bool coverageFix(CoverageRecorder::Fix& f) const {
    if (!course.lastFix(f.lat, f.lon, f.age)) return false;
    LocationProvider* loc = _sensors ? _sensors->getLocationProvider() : nullptr;
    long hdop10 = loc ? loc->getHDOP() : -1;
    f.acc = hdop10 >= 0 ? (int)((hdop10 + 1) / 2) : -1;
    return true;
  }
  void onPacketSent(const mesh::Packet* pkt) override {
#if FEAT_KID_MODE
    if (kidModeActive()) return;
#endif
    flow.onSent(pkt);
  }
  bool requestShutdown(bool restart) override { _host->shutdown(restart); return true; }

  void onMessageRecv(mesh::Packet *pkt, const ContactInfo &from, uint8_t txt_type, uint32_t sender_timestamp,
                     const char* text) override {
    onMessageRecvEx(pkt, from, txt_type, sender_timestamp, nullptr, 0, text);
  }
  void onMessageRecvEx(mesh::Packet *pkt, const ContactInfo &from, uint8_t txt_type, uint32_t sender_timestamp,
                       const uint8_t* extra, int extra_len, const char* text) override {
    // we only want to show text messages on display, not cli data
    if (!(txt_type == TXT_TYPE_PLAIN || txt_type == TXT_TYPE_SIGNED_PLAIN)) return;
    // Only chats and rooms have a conversation on the device: text from a
    // repeater or sensor would ring with nothing to open (the app still gets it).
    if (from.type != ADV_TYPE_CHAT && from.type != ADV_TYPE_ROOM) return;
    if (from.type == ADV_TYPE_ROOM) dm_unread.onRoomPost(_queue_len);
    if (from.type == ADV_TYPE_CHAT) dm_unread.onIncoming(from.id.pub_key);   // before the ring insert below
    UiEvent& ev = pushMessageArrived(from.type == ADV_TYPE_ROOM ? UIEventType::roomMessage : UIEventType::contactMessage,
                                     from.name, -1);
    if (from.type == ADV_TYPE_CHAT) {
      memcpy(ev.key, from.id.pub_key, 4); ev.flag = true;
      if (contactctl::notif(_prefs, from.id.pub_key) == contactctl::NOTIF_UNTIL_READ)
        until_read.arrived(millis(), _host->isViewingDM(from.id.pub_key), from.id.pub_key, -1);
    }
    // Into the on-device history, room posts too (see fileIncomingDM).
    fileIncomingDM(pkt, from, sender_timestamp, extra, extra_len, text);
    if (from.type == ADV_TYPE_CHAT) sosReply(from.name, text);
  }

  // Upstream-shaped entry point without the channel slot: MyMesh itself always
  // calls the Ex variant below, so this only serves a caller that doesn't know
  // the slot -- notify, but there's no history ring to file it under.
  void onChannelMessageRecv(mesh::Packet *pkt, ChannelDetails& channel_details, const char* text) override {
    pushMessageArrived(UIEventType::channelMessage, channel_details.name, -1);
  }
  void onChannelMessageRecvEx(mesh::Packet *pkt, uint8_t channel_idx, ChannelDetails& channel_details,
                              uint32_t timestamp, const char* text) override {
    // Our own posts are filed as "Me: ..." and every view reads that prefix as
    // "ours". Someone else named "Me" gets quotes, so theirs stays theirs (a
    // bubble on the left, counted unread).
    char quoted[MSG_TEXT_BUF];
    if (strncmp(text, "Me: ", 4) == 0) { textfit::fmt(quoted, sizeof(quoted), "\"Me\"%s", text + 2); text = quoted; }
    addChannelMsg(channel_idx, text, timestamp, pkt->path, (uint8_t)pkt->path_len);
    pushMessageArrived(UIEventType::channelMessage, channel_details.name, channel_idx);
    if (chanctl::notif(_prefs, channel_idx) == chanctl::NOTIF_UNTIL_READ)
      until_read.arrived(millis(), _host->isViewingChannel(channel_idx), nullptr, channel_idx);
    if (_prefs && (_prefs->sos_ch_mask & (1ULL << channel_idx))) {   // only where the SOS went
      char from[32];
      const char* body = contactctl::splitRoomPost(text, from, sizeof(from));   // the same "Name: text"
      sosReply(from[0] ? from : channel_details.name, body);
    }
  }

  // Also the entry point for our own sends mirrored from the app / the bot
  // (own_message) and for on-device composes. Returns the ring position.
  int addChannelMsg(uint8_t channel_idx, const char* text, uint32_t timestamp = 0,
                    const uint8_t* path = nullptr, uint8_t path_len = 0,
                    bool own_message = false) override {
    bool viewing = _host->isViewingChannel(channel_idx);
    int pos = history.addChannelMsg(channel_idx, text, viewing, timestamp, path, path_len, own_message);
    if (viewing && pos >= 0) _host->onViewedHistoryGrew(true);
    return pos;
  }
#ifdef SIM_PLATFORM
  // Sim tests: channel 0 and the first chat contact get 12 read messages, then 5 new.
  void simUnreadDemo() {
    uint32_t now = rtc_clock.getCurrentTime();
    static const char* const W[] = { "Alice", "Bob", "Me", "Carol" };
    const uint8_t* dm = nullptr;
    ContactInfo c;
    for (int i = 0; i < the_mesh.getNumContacts() && !dm; i++)
      if (the_mesh.getContactByIdx(MAX_ANON_CONTACTS + i, c) && c.type == ADV_TYPE_CHAT) dm = c.id.pub_key;
    for (int i = 0; i < 17; i++) {
      char t[48];
      snprintf(t, sizeof(t), "%s: message %d", i < 12 ? W[i % 4] : W[i % 2], i + 1);
      addChannelMsg(0, t, now - (17 - i) * 120);
      if (dm) {
        bool out = i < 12 && i % 3 == 2;
        if (!out) dm_unread.onIncoming(dm);
        addDMMsg(dm, out, strstr(t, ": ") + 2, now - (17 - i) * 120);
      }
      if (i == 11) { history.setChUnread(0, 0); if (dm) clearDMUnread(dm); }
    }
  }
#endif
  void armChannelRelay(int pos, uint32_t seq) override { history.armChannelRelay(pos, seq); }
  void onChannelRelayed(uint32_t seq, const uint8_t* repeater_hash = nullptr, uint8_t hash_size = 0) override {
    history.markChannelRelayed(seq, repeater_hash, hash_size);
  }

  void addDMMsg(const uint8_t* pub_key, bool outgoing, const char* text, uint32_t sender_timestamp = 0,
                uint32_t ack_tag = 0, uint32_t ack_deadline_ms = 0, uint8_t resends = 0,
                const uint8_t* path = nullptr, uint8_t path_len = 0) override {
    bool viewing = _host->isViewingDM(pub_key);
    history.addDMMsg(pub_key, outgoing, text, sender_timestamp, ack_tag, ack_deadline_ms, resends, path, path_len);
    if (viewing) _host->onViewedHistoryGrew(false);
    dm_unread.afterInsert(history);
  }

  void onSharedLocation(const uint8_t* pub_key, const char* name, int32_t lat_1e6, int32_t lon_1e6,
                        uint32_t ts, bool verified) override {
#if FEAT_KID_MODE
    if (kidModeActive()) return;
#endif
    live_share.onSharedLocation(pub_key, name, lat_1e6, lon_1e6, ts, verified);
  }

  void onSosPosition(const uint8_t* pub_key, const char* name, int32_t lat_1e6, int32_t lon_1e6,
                     bool verified, bool ring) override {
    live_share.onSos(pub_key, name, lat_1e6, lon_1e6, verified);
    sosHeard(name, ring);
  }
  void onSosNoPosition(const char* name, bool ring) override { sosHeard(name, ring); }
  void onSosEnded(const uint8_t* pub_key, const char* name, bool verified) override {
    live_share.onSosEnded(pub_key, name, verified);
    sos_alarm.ended(name);
    if (clock.isSosRinging() && sos_alarm.isFor(name)) clock.endRing();
    events.push(UiEventType::SosEnded, name);
  }

  // Login answers go to the admin session when it's the one waiting, else to
  // the room sessions (logins from the messages screen), then the frontend.
  void onRoomLoginResult(const uint8_t* pub_key, bool success, uint8_t permissions) override {
    if (!admin.onLoginResult(pub_key, success, permissions)) {
      rooms.onLoginResult(pub_key, success);
      _host->onRoomLoginResult(pub_key, success, permissions);
    }
    _host->onAdminStateChanged();
  }
  // The companion CLI's settings keys: the frontend answers them from the
  // schema (ui-core/SettingsCli.h, included where the schema is).
  bool onCliCommand(const char* command, char* reply, int n) override {
#if HAS_COMPASS
    if (compassCli(command, reply, n)) return true;
#endif
    return _host->cliCommand(command, reply, n);
  }
  // The place the declination is for: the fix, else the position saved.
  void compassPlace() {
#if HAS_COMPASS
    if (!_next_place.due(5000)) return;
    int32_t lat = _sensors ? (int32_t)(_sensors->node_lat * 1e6) : 0, lon = _sensors ? (int32_t)(_sensors->node_lon * 1e6) : 0;
    if (course.currentLocation(lat, lon) || lat || lon) compass.place(lat, lon, rtc_clock.getCurrentTime());
#endif
  }
#if HAS_COMPASS
  // The compass's console (until its screen; ui-core/Compass.h):
  //   compass                 heading, calibration, the latest readings
  //   compass.cal start       collect: turn the device every way
  //   compass.cal             how far it's got (readings, cells of the sphere)
  //   compass.cal done        fit, and keep it when it's good
  //   compass.cal cancel | forget
  //   get / set compass.decl  the declination, degrees east, or "auto": from the position
  //   compass.align <deg>     the device points this way now: the correction
  //                           (compass.decl) set to make it so
  bool compassCli(const char* c, char* r, int n) {
    if (!strcmp(c, "compass")) {
      int h;
      const bool hv = compass.heading(h);
      const magcal::Vec m = compass.raw(), f = compass.field(), a = compass.accel();
      int o = snprintf(r, n, "%s, heading %s", !compass.present() ? "no IMU" : compass.calibrated() ? "calibrated" : "not calibrated",
                       hv ? "" : "-");
      if (hv && o < n) o += snprintf(r + o, n - o, "%d", h);
      if (o < n) o += snprintf(r + o, n - o, ", raw %.1f %.1f %.1f", m.x, m.y, m.z);
      if (compass.calibrated() && o < n)
        o += snprintf(r + o, n - o, ", field %.1f %.1f %.1f |%.1f| of %.1f uT", f.x, f.y, f.z,
                      sqrtf(f.x * f.x + f.y * f.y + f.z * f.z), compass.cal().field);
      if (o < n) o += snprintf(r + o, n - o, ", acc %.2f %.2f %.2f", a.x, a.y, a.z);
      magcal::Vec g;
      if (compass.gyro(g) && o < n) snprintf(r + o, n - o, ", gyro off by %.2f %.2f %.2f deg/s", g.x * 57.3f, g.y * 57.3f, g.z * 57.3f);
      return true;
    }
    if (!strcmp(c, "compass.cal start") || !strcmp(c, "compass.cal auto")) {
      const bool a = c[12] == 'a';
      snprintf(r, n, compass.start(a, [] { the_mesh.savePrefs(); }) ? (a ? "OK, turn it every way; it ends by itself"
                                                                        : "OK, turn it every way, then compass.cal done")
                                                                  : "Error, no memory");
      return true;
    }
    if (!strcmp(c, "compass.cal")) {
      const magcal::Collector* col = compass.collector();
      if (!col) {
        static const char* const R[] = { "", "not enough", "no fit", "poor fit", "saved" };
        if (compass.autoResult() != Compass::NONE)
          snprintf(r, n, "Done by itself: %s (%.1f %%)", R[compass.autoResult()], compass.autoRms() * 100);
        else snprintf(r, n, "Not collecting: compass.cal start | auto");
        return true;
      }
      snprintf(r, n, "%d readings, %d/%d cells%s", col->count(), col->coverage(), magcal::Collector::CELLS,
               col->ready() ? ", ready" : "");
      return true;
    }
    if (!strcmp(c, "compass.cal done")) {
      float rms;
      switch (compass.finish(rms)) {
        case Compass::NONE:
        case Compass::NOT_ENOUGH: snprintf(r, n, "Error, not enough yet (compass.cal)"); break;
        case Compass::NO_FIT:     snprintf(r, n, "Error, no fit: turn it more ways"); break;
        case Compass::POOR:       snprintf(r, n, "Error, poor fit (%.1f %%): again, away from metal", rms * 100); break;
        case Compass::SAVED: {
          const magcal::Cal& k = compass.cal();
          snprintf(r, n, "OK, %.1f %% off the sphere, field %.1f uT, b %.1f %.1f %.1f", rms * 100, k.field, k.b[0], k.b[1], k.b[2]);
          the_mesh.savePrefs();
          break;
        }
      }
      return true;
    }
    if (!strcmp(c, "compass.cal cancel")) { compass.cancel(); snprintf(r, n, "OK"); return true; }
    if (!strcmp(c, "compass.cal forget")) { compass.forget(); the_mesh.savePrefs(); snprintf(r, n, "OK"); return true; }
    if (!strncmp(c, "compass.align ", 14)) {   // the device points this way (degrees from true north): the rest follows
      int h;
      if (!compass.heading(h)) { snprintf(r, n, "Error, no heading (calibrated?)"); return true; }
      int d = (int)lroundf(compass.declination() * 10) + (atoi(c + 14) - h) * 10;
      while (d > 1800) d -= 3600;
      while (d < -1800) d += 3600;
      _prefs->compass_decl_x10 = (int16_t)(d ? d : 1);   // 0 is "auto"
      the_mesh.savePrefs();
      snprintf(r, n, "OK, correction now %.1f", d / 10.0f);
      return true;
    }
    if (!strcmp(c, "get compass.decl")) { snprintf(r, n, compass.declinationSet() ? "> %.1f" : "> auto (%.1f)", compass.declination()); return true; }
    if (!strncmp(c, "set compass.decl ", 17)) {
      const float d = strcmp(c + 17, "auto") ? atof(c + 17) : 0;
      if (d < -180 || d > 180) { snprintf(r, n, "Error, -180 to 180"); return true; }
      _prefs->compass_decl_x10 = (int16_t)lroundf(d * 10);
      the_mesh.savePrefs();
      snprintf(r, n, "OK");
      return true;
    }
    return false;
  }
#endif
  void onAdminReply(const uint8_t* pub_key, const char* text) override {
    admin.onReply(pub_key, text);
    _host->onAdminStateChanged();
  }
  // A language pack put on (or taken off) the device: the language picked
  // anew from the prefs (MyMeshLang.h set them), and the screen built again
  // so nothing keeps showing the texts of the pack it replaced.
  void onLanguagePack() override {
    if (_prefs) i18n::setLanguage(_prefs->ui_lang);
    if (_host) _host->languagePackChanged();
  }

  const TrailStore* liveTrail() override { return &trail.store(); }

  void onSaveFailed() override { events.push(UiEventType::SaveFailed); }

  // A contact / channel went away (deleted here, from the app, or evicted):
  // drop every pref keyed on it, then let the frontend refresh.
  void onContactRemoved(const uint8_t* pub_key) override {
    if (pub_key) {
      clearDMUnread(pub_key);
      if (cleanupContactPrefs(pub_key)) the_mesh.savePrefs();
    }
    _host->onContactRemoved(pub_key);
  }
  void onChannelRemoved(uint8_t channel_idx) override {
#if FEAT_KID_MODE
    const bool was_kid = _prefs && _prefs->kid_channel_idx == channel_idx;
#endif
    history.forgetChannel(channel_idx);   // a channel put in its slot starts empty
    if (chanctl::onRemoved(_prefs, channel_idx)) the_mesh.savePrefs();
#if FEAT_KID_MODE
    if (was_kid && kidModeActive()) {
      refreshKidChannel();
      return;
    }
#endif
    if (_host) _host->onChannelRemoved(channel_idx);
  }
#if FEAT_KID_MODE
  void onChannelReplaced(uint8_t channel_idx, bool secret_changed, bool kid_invalidated) override {
    if (secret_changed) history.forgetChannel(channel_idx);
    if (kid_invalidated && kidModeActive()) refreshKidChannel();
  }
#endif
  void botSetGPS(bool on) override { _host->botSetGPS(on); }
  void botHoldGPS(bool on) override { holdGps(GPS_FOR_FIX, on); }
  bool botGpsHeld() override { return !sos.idle(); }
  void botBuzz(int seconds) override { _host->botBuzz(seconds); }
  bool botSetGPIO(int idx, bool on) override { return _host->botSetGPIO(idx, on); }
  bool botGetGPIO(int idx, bool& is_output, bool& value) override { return _host->botGetGPIO(idx, is_output, value); }
  bool botGetGPIOAnalog(int idx, int& millivolts) override { return _host->botGetGPIOAnalog(idx, millivolts); }

private:
  battery::LowWarn _low_warn;
#if BATT_LEARN
  static constexpr const char* BATT_LEARN_FILE = "/battlearn";
  static constexpr const char* BATT_LEARN_TMP  = "/battlearn.tmp";
  bool _bl_restored = false;
  // The curve in use and the runs learned into it before (0: not learned).
  uint8_t battLearnOld(uint16_t* old) const {
    for (int k = 0; k < battery::CURVE_PTS; k++) old[k] = (uint16_t)battery::curveMvAt(k);
    const bool learned = battlearn::source(_prefs->batt_curve_mv, _prefs->batt_curve_src) == battlearn::LEARNED;
    return learned ? _prefs->batt_learn_runs : 0;
  }
  void battLearnApply(const uint16_t* out, uint8_t runs) {
    memcpy(_prefs->batt_curve_mv, out, sizeof(_prefs->batt_curve_mv));
    _prefs->batt_curve_src = battlearn::LEARNED;
    _prefs->batt_learn_runs = runs < 250 ? runs + 1 : runs;
    _prefs->batt_learn_date = rtc_clock.getCurrentTime();
    _prefs->batt_learn_note = battlearn::NOTE_LEARNED;
  }
  static battlearn::Learner::Saved& battLearnRec() {
    static battlearn::Learner::Saved r;   // ~400 B: off the loop stack
    return r;
  }
  void battLearnSave(uint32_t now) {
    battlearn::Learner::Saved& r = battLearnRec();
    batt_learn.save(now, r);
    DataStore* ds = the_mesh.getDataStore();
    if (!ds) return;
    File f = DataStore::openWrite(ds->getPrimaryFS(), BATT_LEARN_TMP);
    if (!f) return;
    const bool ok = f.write((const uint8_t*)&r, sizeof(r)) == sizeof(r);
    DataStore::finishWrite(ds->getPrimaryFS(), f, BATT_LEARN_TMP, BATT_LEARN_FILE, ok);
  }
  void battLearnForget() {
    DataStore* ds = the_mesh.getDataStore();
    if (ds) ds->removeFile(BATT_LEARN_FILE);
  }
  void battLearnRestore(uint32_t now, int mv, bool external) {
    DataStore* ds = the_mesh.getDataStore();
    if (!ds) return;
    File f = DataStore::openSaved(ds->getPrimaryFS(), BATT_LEARN_FILE, BATT_LEARN_TMP);
    if (!f) return;
    battlearn::Learner::Saved& r = battLearnRec();
    const bool read = f.read((uint8_t*)&r, sizeof(r)) == sizeof(r);
    f.close();
    if (read && battLearning()) {
      uint16_t old[battery::CURVE_PTS], out[battery::CURVE_PTS];
      const uint8_t runs = battLearnOld(old);
      switch (batt_learn.restore(now, r, mv, external, old, runs, out)) {
        case battlearn::Learner::RESUMED: return;   // the record stays, the run goes on
        case battlearn::Learner::LEARNED_DARK: battLearnApply(out, runs); break;
        case battlearn::Learner::NOT_COUNTED:
          if (batt_learn.lastTooShort()) _prefs->batt_learn_note = battlearn::NOTE_SHORT;
          break;
        default: break;
      }
    }
    battLearnForget();
  }
#endif

  Every _next_place;       // compassPlace()
  Every _next_reconcile;   // loop(): dm_unread against the ring
  uint32_t _reconciled = 0;   // the ring as it was then: how many, the newest where
  void sosLoop() {
    if (sos.trialOver(millis())) {
      if (!sos.acked()) events.push(UiEventType::SosTrialOver);
      stopSos();
      return;
    }
    int32_t lat, lon;
    if (sos.loop(millis(), course.currentLocation(lat, lon))) sendSos();
    else if (sos.beaconDue(millis())) {
      int age_min;
      const SosEngine::Where where = sosWhere(lat, lon, age_min);
      sosBeacon(where, lat, lon);
    }
  }

  // Someone else's: it rings, or only says so -- one not to ring for (MyMesh::
  // noteSos()), a repeat already answered, or while our own runs (the answers
  // to it have the sound). A trial of ours gives way to it.
  void sosHeard(const char* name, bool ring) {
    if (!ring || (!sos.idle() && !sos.trial()) || !sos_alarm.shouldRing(name, millis())) {
      events.push(UiEventType::SosHeard, name);
      return;
    }
    if (sos.trial()) stopSos();
    if (clock.takeSosAnswered()) sos_alarm.answered(millis());   // the ring before, not this one
    sos_alarm.rang(name);
    char label[sizeof(UiEvent::text)];
    textfit::fmt(label, sizeof(label), TR("SOS: %s"), name);
    clock.ringSos(label);
  }
  // After the message's own event, so the answer's sound is the one that plays.
  void sosReply(const char* from, const char* text) {
    const bool first = !sos.acked();
    if (sos.onReply(from, text, millis())) events.push(UiEventType::SosAcked, from, first);
  }

  // Where to say we are, as of now. A position nobody can tell the age of
  // could be anywhere, and is worse than none: only a recent fix, with its
  // age. Where there's no GPS at all, the position set by hand is the one the
  // owner chose to give.
  // age_min: how old a last fix is, -1 for a current one or one set by hand.
  SosEngine::Where sosWhere(int32_t& lat, int32_t& lon, int& age_min) {
    lat = lon = 0;
    age_min = -1;
    uint32_t age = 0;
    if (course.currentLocation(lat, lon)) return SosEngine::FIX;
    if (course.lastFix(lat, lon, age) && age <= SosEngine::LAST_MAX_SECS) { age_min = (int)(age / 60); return SosEngine::LAST_KNOWN; }
    if (!gpsAvailable() && fixedPosition(lat, lon)) return SosEngine::LAST_KNOWN;
    return SosEngine::NOWHERE;
  }

  // The beacon: an advert, zero-hop by default (whoever is in range, the mesh
  // not flooded), or flood, or none (SOS > Advert). With the position anyone
  // who hears it sees it on their map, in any app; without one it still says
  // the node is there, for whoever homes in on its signal.
  void sosBeacon(SosEngine::Where where, int32_t lat, int32_t lon) {
    if (sos.advertMode() == NodePrefs::SOS_ADVERT_OFF) return;
    the_mesh.advertSos(where != SosEngine::NOWHERE, lat, lon, sos.advertMode() == NodePrefs::SOS_ADVERT_FLOOD);
    sos.markBeacon(millis());
  }

  // `text` to every SOS target, its channels and contacts; true when one went.
  bool sosSendAll(const char* text) {
    bool ok = false;
    for (int i = 0; i < MAX_GROUP_CHANNELS; i++)
      if ((_prefs->sos_ch_mask & (1ULL << i)) && sendChannelText((uint8_t)i, text)) ok = true;
    for (int i = 0; i < NodePrefs::SOS_DM_MAX; i++) {
      if (!SosEngine::hasDm(_prefs, i)) continue;
      ContactInfo* c = the_mesh.lookupContactByPubKey(_prefs->sos_dm[i], NodePrefs::FAVOURITE_PREFIX_LEN);
      if (c && sendDirectText(*c, text)) ok = true;
    }
    return ok;
  }

  // One round: every target, with the position as of now, and the beacon.
  void sendSos() {
    const uint32_t now = rtc_clock.getCurrentTime();
    int32_t lat, lon;
    int age_min;
    const SosEngine::Where where = sosWhere(lat, lon, age_min);
    const bool fix = where == SosEngine::FIX;
    int16_t alt = 0;
    const bool has_alt = fix && course.currentAltitude(alt);
    char hhmm[8] = "";
    struct tm ti;
    if (localTm(now, tzMinAt(_prefs, now), ti)) snprintf(hhmm, sizeof(hhmm), "%02d:%02d", ti.tm_hour, ti.tm_min);
    char text[MAX_TEXT_LEN + 1];
    SosEngine::compose(text, sizeof(text), _prefs->sos_msg, where, lat, lon, has_alt ? &alt : nullptr,
                       age_min, hhmm, _host->battPercent(), sos.trial());

    const bool ok = sosSendAll(text);
    const bool first = ok && sos.sent() == 0;
    sos.markSent(millis(), fix, ok);
    sosBeacon(where, lat, lon);
    events.push(UiEventType::SosSent, nullptr, first);
  }

  UiEvent& pushMessageArrived(UIEventType kind, const char* name, int channel_idx) {
    UiEvent& ev = events.push(UiEventType::MessageArrived, name);
    ev.kind = kind;
    ev.idx  = (int16_t)channel_idx;
    return ev;
  }

  // The conversation set to Until read sounds again, while it's so set (a
  // channel or contact gone isn't).
  void soundUnread() {
    const int ch = until_read.channel();
#if FEAT_KID_MODE
    if (!the_mesh.kidChannelAllowed(ch)) { until_read.stop(); return; }
#endif
    const bool on = ch >= 0 ? chanctl::notif(_prefs, (uint8_t)ch) == chanctl::NOTIF_UNTIL_READ
                            : contactctl::notif(_prefs, until_read.key()) == contactctl::NOTIF_UNTIL_READ;
    if (!on) { until_read.stop(); return; }
    UiEvent& ev = events.push(UiEventType::MessageStillUnread, nullptr, ch < 0);
    ev.kind = ch >= 0 ? UIEventType::channelMessage : UIEventType::contactMessage;
    ev.idx = (int16_t)ch;
    memcpy(ev.key, until_read.key(), sizeof(ev.key));
  }

  int gpsSettingIndex() const {
    if (!_sensors) return -1;
    for (int i = 0; i < _sensors->getNumSettings(); i++)
      if (strcmp(_sensors->getSettingName(i), "gps") == 0) return i;
    return -1;
  }

  // CONTRACT: every NodePrefs field keyed on a contact pubkey / prefix is
  // cleared here (adding one: clear it below, mark it in NodePrefs.h). Runs
  // for explicit removal and silent eviction (CMD_REMOVE_CONTACT /
  // onContactOverwrite). Covers the favourite dial slot, locator
  // target, live share / room bot targets (fail closed: turned off rather than
  // inherited by a re-added contact), and the 16-slot notif / melody override
  // tables, where an orphan would eventually starve live contacts. dm_notif /
  // dm_melody key on 4 bytes, the others on FAVOURITE_PREFIX_LEN.
  bool cleanupContactPrefs(const uint8_t* pub_key) {
    NodePrefs* p = _prefs;
    if (!p) return false;
    bool changed = false;
    int slot = favslots::findContact(p, pub_key);
    if (slot >= 0) { favslots::clear(p, slot); changed = true; }
    if (locator.onContactRemoved(pub_key)) changed = true;
    if (p->loc_share_target_type == 1 &&
        memcmp(p->loc_share_dm_prefix, pub_key, NodePrefs::FAVOURITE_PREFIX_LEN) == 0) {
      p->loc_share_enabled = 0;
      changed = true;
    }
    for (int i = 0; i < NodePrefs::SOS_DM_MAX; i++)
      if (memcmp(p->sos_dm[i], pub_key, NodePrefs::FAVOURITE_PREFIX_LEN) == 0) {
        memset(p->sos_dm[i], 0, NodePrefs::FAVOURITE_PREFIX_LEN);
        changed = true;
      }
    if (p->bot_room_enabled && memcmp(p->bot_room_prefix, pub_key, NodePrefs::FAVOURITE_PREFIX_LEN) == 0) {
      p->bot_room_enabled = 0;
      changed = true;
    }
    for (int i = 0; i < NodePrefs::DM_NOTIF_TABLE_MAX; i++)
      if (p->dm_notif[i].state && memcmp(p->dm_notif[i].prefix, pub_key, 4) == 0) {
        memset(&p->dm_notif[i], 0, sizeof(p->dm_notif[i]));
        changed = true;
      }
    for (int i = 0; i < NodePrefs::DM_MELODY_TABLE_MAX; i++)
      if (p->dm_melody[i].slot && memcmp(p->dm_melody[i].prefix, pub_key, 4) == 0) {
        memset(&p->dm_melody[i], 0, sizeof(p->dm_melody[i]));
        changed = true;
      }
    return changed;
  }

  UiCoreHost* _host = nullptr;
  NodePrefs*  _prefs = nullptr;
  SensorManager* _sensors = nullptr;
  int _queue_len = 0;     // last onQueueSizeChanged()
  uint8_t _gps_holds = 0;   // GpsHold bits
};
