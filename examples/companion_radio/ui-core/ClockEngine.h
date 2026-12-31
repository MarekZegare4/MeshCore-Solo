#pragma once
// Clock tools engine: the alarms (wall-clock, persisted in NodePrefs), the
// countdown timer and the ring window that follows either firing. Runs from
// UiCore::loop() every frontend loop so it fires regardless of the current
// screen. The stopwatch is pure view state and stays in the frontend.
//
// Each alarm is scheduled as an ABSOLUTE wall instant, recomputed from the stored
// time-of-day, so it survives RTC re-syncs (mesh/app/GPS/CLI all jump the
// clock) -- small corrections still fire on time, a jump over the target still
// fires (late). Timer + ring are millis-based.
//
// Output: UiEventType::ClockAlert when something fires, ClockRingEnded when the
// ring window lapses undismissed. While isRinging() the frontend keeps the
// melody going (it owns the buzzer). Someone else's SOS rings the same way
// (ringSos()): the screen on, over a mute and the quiet hours, until a key.
//
// Snooze (NodePrefs::alarm_snooze_idx) is for the alarms alone: put off with a
// key, one rings again after so long, each time it's put off; left to ring out,
// UNANSWERED_MAX times more. One at a time: the next alarm to ring takes its
// place. In millis and not kept across a restart.

#include "../TextFit.h"
#include "UiEvents.h"
#include "../i18n/I18n.h"
#include "CalendarMath.h"

class ClockEngine {
public:
  static const uint32_t RING_MS            = 60000;
  static const uint32_t ALARM_CATCHUP_SECS = 6 * 3600;  // fire late up to 6 h, else reschedule

  static const uint8_t UNANSWERED_MAX = 3;

  void begin(NodePrefs* prefs, UiEventQueue* events) { _prefs = prefs; _events = events; }

  void loop() {
    uint32_t now_ms = millis();
    // Ring window. Signed-difference compares (like the trail/loc-share timers)
    // so deadlines landing past the millis() rollover don't read as elapsed.
    if (_ringing && (int32_t)(now_ms - _ring_until_ms) >= 0) {
      if (snoozeMins() && _ring == ALARM && _unanswered < UNANSWERED_MAX) { _unanswered++; putOff(snoozeMins() * 60000UL); }
      endRing();
    }
    // One at a time: what comes due while something rings waits for it to end.
    if (_ringing) return;
    if (_snoozed && snoozeStale()) _snoozed = false;
    if (_snoozed && (int32_t)(now_ms - _snooze_at_ms) >= 0) {
      fire(_snooze_label, ALARM);
      return;
    }
    // Countdown timer (millis -- sync-immune).
    if (_timer_running && (int32_t)(now_ms - _timer_deadline_ms) >= 0) {
      _timer_running = false;
      fire(TR("Timer done"), TIMER);
      return;
    }
    // Alarms (wall clock -- absolute schedule for sync robustness).
    evaluateAlarms();
  }

  // ── Alarm ──────────────────────────────────────────────────────────────────
  void onAlarmChanged() { memset(_next_fire, 0, sizeof(_next_fire)); }   // re-schedule after an alarm edit
  // One is still to ring, by its time or put off: the bell in the status bar.
  bool armed() const {
    if (_snoozed) return true;
    for (int i = 0; _prefs && i < NodePrefs::ALARM_COUNT; i++) if (_prefs->alarms[i].on) return true;
    return false;
  }
  // The next to ring by its time, -1 for none. The first one on while the clock isn't set.
  int nextAlarm() const {
    int next = -1;
    for (int i = 0; _prefs && i < NodePrefs::ALARM_COUNT; i++)
      if (_prefs->alarms[i].on && (next < 0 || (_next_fire[i] && _next_fire[i] < _next_fire[next]))) next = i;
    return next;
  }
  // The days left in this month any of them rings on, bit 0 for the 1st.
  uint32_t alarmDays(const struct tm& now) const {
    uint32_t days = 0;
    if (_prefs) for (const NodePrefs::Alarm& a : _prefs->alarms) days |= calmath::alarmDays(now, a.on, a.days, a.hour, a.min);
    return days;
  }

  // ── Snooze ─────────────────────────────────────────────────────────────────
  uint8_t snoozeMins() const { return _prefs ? NodePrefs::alarmSnoozeMins(_prefs->alarm_snooze_idx) : 0; }
  bool canSnooze() const { return _ringing && _ring == ALARM && snoozeMins(); }
  void snooze() {
    if (!canSnooze()) return;
    _ringing = false;
    _unanswered = 0;
    putOff(snoozeMins() * 60000UL);
  }
  bool snoozed() const { return _snoozed; }
  void cancelSnooze() { _snoozed = false; }
  int  snoozeLeftMins() const {   // rounded up
    const int32_t left = (int32_t)(_snooze_at_ms - millis());
    return !_snoozed || left <= 0 ? 0 : (int)((left + 59999) / 60000);
  }

  // ── Countdown ──────────────────────────────────────────────────────────────
  void startTimer(uint32_t duration_ms) { _timer_running = true; _timer_ms = duration_ms; _timer_deadline_ms = millis() + duration_ms; }
  uint32_t timerTotalMs() const { return _timer_ms; }   // of the one started last
  void stopTimer() { _timer_running = false; }
  bool isTimerRunning() const { return _timer_running; }
  uint32_t timerRemainingMs() const {
    if (!_timer_running) return 0;
    uint32_t now = millis();
    if ((int32_t)(now - _timer_deadline_ms) >= 0) return 0;
    return _timer_deadline_ms - now;
  }

  // ── Ring ───────────────────────────────────────────────────────────────────
  bool isRinging() const { return _ringing; }
  void dismissRing() {
    if (_ringing && _ring == SOS) _sos_answered = true;
    _ringing = false;
  }
  void ringSos(const char* label) {
    if (_ringing && _ring == ALARM) putOff(RING_MS);   // the alarm after it
    fire(label, SOS);
  }
  bool isSosRinging() const { return _ringing && _ring == SOS; }
#if FEAT_KID_MODE
  bool isTimerRinging() const { return _ringing && _ring == TIMER; }
#endif
  // An SOS's ring was dismissed with a key (told once), not run out.
  bool takeSosAnswered() { const bool a = _sos_answered; _sos_answered = false; return a; }
  // Nothing to ring for any more.
  void endRing() {
    if (!_ringing) return;
    _ringing = false;
    _events->push(UiEventType::ClockRingEnded);
  }

private:
  enum Ring : uint8_t { ALARM, TIMER, SOS };
  void fire(const char* label, Ring what) {
    _ringing = true;
    _ring = what;
    if (what == ALARM) {
      if (label != _snooze_label) textfit::copy(_snooze_label, sizeof(_snooze_label), label);
      _snoozed = false;
    }
    _ring_until_ms = millis() + RING_MS;
    _events->push(UiEventType::ClockAlert, label);
  }

  // The alarm that rings, once more in `ms`.
  void putOff(uint32_t ms) { _snoozed = true; _snooze_at_ms = millis() + ms; }
  // Put off, and switched off since. (One that rings once is off as soon as it has.)
  bool snoozeStale() const { return _snooze_repeats && !_prefs->alarms[_snooze_idx].on; }

  // The UTC instant a local wall time first happens. Summer time starting
  // skips an hour: a time inside it comes as long after the jump as it was
  // meant to be after its start (02:30 rings at 03:30). Summer time ending
  // repeats one: the first of the two counts.
  int64_t wallToUtc(int64_t local) const {
    const int16_t tz = _prefs->tz_offset_min;
    for (int16_t m = tz + 60; m >= tz; m -= 60) {   // the summer offset gives the earlier instant
      int64_t u = local - (int64_t)m * 60;
      if (tzMinAt(_prefs, (uint32_t)u) == m) return u;
    }
    return local - (int64_t)tz * 60;            // skipped
  }

  // Next absolute wall instant matching the alarm's time in local time,
  // strictly after now_wall (an alarm set to the current minute waits a day).
  // With no days that's just the next occurrence (one-shot).
  // With a repeat mask set, scan today..+7 days for the next weekday whose bit
  // is set (struct tm's tm_wday convention, same as the mask). Each day's time
  // is turned into UTC with that day's offset, so summer time starting or
  // ending in between doesn't move it.
  uint32_t computeNextFire(const NodePrefs::Alarm& a, uint32_t now_wall) const {
    int64_t now_local = (int64_t)now_wall + (int64_t)tzMinAt(_prefs, now_wall) * 60;
    time_t t = (time_t)now_local;
    struct tm* ti = gmtime(&t);
    int64_t sod = ti->tm_hour * 3600 + ti->tm_min * 60 + ti->tm_sec;  // secs since local midnight
    int64_t midnight = now_local - sod;
    int64_t time_of_day = (int64_t)a.hour * 3600 + (int64_t)a.min * 60;
    const int wday = ti->tm_wday;
    uint8_t mask = a.days;
    // A mask with no weekday bit (shouldn't happen -- the UI only offers
    // non-empty presets) falls back to one-shot so it still fires.
    if ((mask & 0x7F) == 0) mask = 0x7F;
    for (int d = 0; d <= 7; d++) {
      if (!(mask & (1 << ((wday + d) % 7)))) continue;
      int64_t u = wallToUtc(midnight + (int64_t)d * 86400 + time_of_day);
      if (u > (int64_t)now_wall) return (uint32_t)u;
    }
    return (uint32_t)wallToUtc(midnight + 86400 + time_of_day);   // not reached
  }

  void evaluateAlarms() {
    if (!_prefs) return;
    uint32_t now_ms = millis();
    if (now_ms - _alarm_check_ms < 500) return;   // ~2 Hz is plenty for a minute alarm
    _alarm_check_ms = now_ms;
    uint32_t now_wall = rtc_clock.getCurrentTime();
    if (now_wall < 1000000000UL) return;           // need a real time sync first
    // A time zone change (Settings, CLI tz.offset, the app) or summer time
    // starting / ending moves the local alarm time: reschedule here rather
    // than trusting every caller to say so.
    const int16_t tz = tzMinAt(_prefs, now_wall);
    if (_alarm_tz != tz) { _alarm_tz = tz; onAlarmChanged(); }
    int due = -1;
    bool save = false;
    for (int i = 0; i < NodePrefs::ALARM_COUNT; i++) {
      NodePrefs::Alarm& a = _prefs->alarms[i];
      if (!a.on) continue;
      if (_next_fire[i] == 0) _next_fire[i] = computeNextFire(a, now_wall);
      if (now_wall < _next_fire[i]) continue;
      // Late by more than the catch-up: the clock jumped implausibly far, so
      // the next one, rather than ringing absurdly late.
      if (now_wall - _next_fire[i] < ALARM_CATCHUP_SECS) {
        if (due < 0 || _next_fire[i] > _next_fire[due]) due = i;   // two at once ring once, the later
        if (a.days == 0) { a.on = 0; save = true; }                // one-shot
      }
    }
    for (int i = 0; i < NodePrefs::ALARM_COUNT; i++) if (now_wall >= _next_fire[i]) _next_fire[i] = 0;
    if (save) the_mesh.savePrefs();
    if (due < 0) return;
    const NodePrefs::Alarm& a = _prefs->alarms[due];
    char lbl[sizeof(_snooze_label)];
    textfit::fmt(lbl, sizeof(lbl), TR("Alarm %02d:%02d"), a.hour, a.min);
    _snooze_idx = (uint8_t)due;
    _snooze_repeats = a.days != 0;
    _unanswered = 0;
    fire(lbl, ALARM);
  }

  NodePrefs*    _prefs  = nullptr;
  UiEventQueue* _events = nullptr;
  uint32_t _next_fire[NodePrefs::ALARM_COUNT] = {};   // unix; 0 = (re)compute lazily once time is valid
  int16_t  _alarm_tz = 0;          // the offset (tzMinAt) _next_fire was computed with
  uint32_t _alarm_check_ms  = 0;   // throttle the wall-clock read to ~2 Hz
  bool     _timer_running = false;
  uint32_t _timer_deadline_ms = 0;
  uint32_t _timer_ms = 0;
  bool     _ringing = false;
  Ring     _ring = ALARM;           // what rings
  bool     _snoozed = false;        // the last alarm rings again at _snooze_at_ms
  uint32_t _snooze_at_ms = 0;
  uint8_t  _snooze_idx = 0;         // which alarm it is
  bool     _snooze_repeats = false; // ... and that it repeats
  uint8_t  _unanswered = 0;         // times it rang out since a key
  char     _snooze_label[20] = "";
  bool     _sos_answered = false;
  uint32_t _ring_until_ms = 0;
};
