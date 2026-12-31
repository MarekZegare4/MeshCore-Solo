#pragma once
// Declarative settings (docs/solo/developer/ui-core.md): one table of
// NodePrefs options with their labels, value lists and side effects, so every
// frontend renders the same settings without its own per-item code. ui-lvgl
// draws it as switches and dropdowns, one page per Page below; ui-new puts the
// rows into its own sections (SCHEMA_* in SettingsScreen.h).
//
// Each entry picks one of `count` values. By default the NodePrefs field is a
// uint8_t holding that index; with a `values` table the field (1, 2 or 4 bytes,
// `size`) holds values[index] instead -- seconds, millivolts, a time zone's minutes,
// or {1, 0} for a switch whose field is stored inverted. count == 2 with no
// option labeller is an on/off switch. A `bit` mask makes it a switch over that
// one bit of a uint8_t field; size FLOAT_X100 is a float field with values in
// hundredths.

#include "../TextFit.h"
#include <stddef.h>
#include "../NodePrefs.h"
#include "../Features.h"   // FEAT_*: which boards have the screen rows below
#include "../Trail.h"
#include "../GeoUtils.h"
#include "SoundControl.h"
#include "Telemetry.h"   // the dashboard's fields
#include "MapFrame.h"    // Map view
#include "BattLearn.h"   // BATT_LEARN: Learn battery
#include "CalendarMath.h"   // the 12-hour clock
#include <helpers/sensors/LocationProvider.h>   // Time from GPS
#include "KeyLayouts.h"     // Cyrillic keys
#include "KeyboardData.h"   // KB_HAS_ALT_KEY, Alt letters
#include "../i18n/I18n.h"   // labels in the UI's language; the CLI's stay English (SettingsCli)
#include "../i18n/LangPack.h"   // I18N_PACKS: the Language row on a board that takes packs

namespace settings {

// Pages (one screen each) and the sections on them, in display order.
// PG_NAV is the Map's options (its trail / live share / target tools),
// PG_ADVERT sits in Nearby's advert popup; the rest are Settings pages.
// PG_PRIVACY and PG_RADIO (Radio's advanced options) are Settings pages too.
// PG_REPEATER, PG_BOT, PG_SOS and PG_TOOLS are for the console and the configurator
// (issue #62): the frontends have their own screens for them. Their texts,
// targets and lists (the bot's reply, the SOS channels ...) are SettingsCli's.
// PG_MORE is for them too: settings the frontends keep in rows of their own
// (L1's screen, keyboard and list filters, the Radio screen's power save).
enum Page : uint8_t { PG_NAV, PG_ADVERT, PG_DEVICE, PG_MESSAGES, PG_SOUND, PG_PRIVACY, PG_RADIO, PG_REPEATER, PG_BOT, PG_SOS, PG_TOOLS,
                      PG_MORE, PG_COUNT };
enum Section : uint8_t { SEC_TRAIL, SEC_LIVE_SHARE, SEC_LOCATOR, SEC_MAP_VIEW, SEC_ADVERT,
                         SEC_DISPLAY, SEC_POWER, SEC_TIME, SEC_UNITS,
                         SEC_MESSAGES, SEC_CONTACTS, SEC_AUTO_ADD,
                         SEC_SOUND, SEC_SOUND_FOR, SEC_QUIET,
                         SEC_PRIVACY, SEC_TELEMETRY, SEC_RADIO_ADV,
                         SEC_RPT, SEC_RPT_RELAYS,
                         SEC_BOT_CH1, SEC_BOT_CH2, SEC_BOT_ROOM, SEC_BOT_DM, SEC_BOT_OTHER,
                         SEC_SOS_START, SEC_SOS_TO, SEC_SOS_RUN, SEC_SOS_RX,
                         SEC_ALARM, SEC_COVERAGE, SEC_GPIO,
                         SEC_SCREEN, SEC_KEYBOARD, SEC_CHATS, SEC_RX, SEC_FEATURES, SEC_HOME, SEC_WIFI, SEC_CARD, SEC_COUNT };

static const char* pageTitle(uint8_t p) {
  static const char* T[PG_COUNT] = { TRN("Map options"), TRN("Advert"), TRN("Display & power"), TRN("Messages & contacts"), TRN("Sound"),
                                     TRN("Privacy"), TRN("Advanced radio"), TRN("Repeater"), TRN("Bot"), TRN("SOS"), TRN("Tools"),
                                     TRN("More") };
  return p < PG_COUNT ? i18n::tr(T[p]) : "";
}
static const char* sectionTitle(uint8_t s) {
  static const char* T[SEC_COUNT] = { TRN("TRAIL"), TRN("LIVE SHARE"), TRN("ARRIVAL ALERT"), TRN("ON THE MAP"), TRN("AUTOMATIC"),
                                      TRN("DISPLAY"), TRN("POWER"), TRN("TIME"), TRN("UNITS"),
                                      TRN("MESSAGES"), TRN("CONTACTS"), TRN("ADDING CONTACTS"),
                                      TRN("SOUND"), TRN("PLAYS FOR"), TRN("QUIET HOURS"),
                                      TRN("ADVERTS"), TRN("WHO CAN ASK FOR"), TRN("ADVANCED"),
                                      TRN("REPEATER"), TRN("WHAT IT RELAYS"),
                                      TRN("CHANNEL BOT 1"), TRN("CHANNEL BOT 2"), TRN("ROOM"), TRN("DIRECT MESSAGES"), TRN("OTHER"),
                                      TRN("START"), TRN("SENT TO"), TRN("WHILE IT RUNS"), TRN("OTHERS' SOS"),
                                      TRN("ALARM"), TRN("COVERAGE"), TRN("GPIO"),
                                      TRN("SCREEN"), TRN("KEYBOARD"), TRN("IN THE CHAT LIST"), TRN("RADIO"), TRN("ON / OFF"), TRN("HOME"), TRN("WIFI"), TRN("SD CARD") };
  return s < SEC_COUNT ? i18n::tr(T[s]) : "";
}
static uint8_t sectionPage(uint8_t s) {
  static const Page P[SEC_COUNT] = { PG_NAV, PG_NAV, PG_NAV, PG_NAV, PG_ADVERT,
                                        PG_DEVICE, PG_DEVICE, PG_DEVICE, PG_DEVICE,
                                        PG_MESSAGES, PG_MESSAGES, PG_MESSAGES,
                                        PG_SOUND, PG_SOUND, PG_SOUND,
                                        PG_PRIVACY, PG_PRIVACY, PG_RADIO,
                                        PG_REPEATER, PG_REPEATER,
                                        PG_BOT, PG_BOT, PG_BOT, PG_BOT, PG_BOT,
                                        PG_SOS, PG_SOS, PG_SOS, PG_SOS,
                                        PG_TOOLS, PG_TOOLS, PG_TOOLS,
                                        PG_MORE, PG_MORE, PG_MORE, PG_MORE, PG_MORE, PG_MORE, PG_MORE, PG_MORE };
  return s < SEC_COUNT ? P[s] : PG_DEVICE;
}

struct Setting {
  const char* label;
  const char* hint;       // one short line under the label, or nullptr
  uint8_t     section;
  uint16_t    offset;     // offsetof(NodePrefsFields, field)
  uint8_t     count;      // number of values
  // Label for value v (nullptr: an on/off switch).
  void (*option)(uint8_t v, char* buf, int n, const NodePrefs& p);
  // Side effect after a change (nullptr: none). The caller saves the prefs.
  void (*changed)(UiCore& core);
  const int32_t* values;  // stored value per index; nullptr: the index itself
  uint8_t     size;       // field bytes (1, 2, 4), or FLOAT_X100
  uint8_t     bit;        // nonzero: a switch over this bit of a uint8_t field
  uint8_t     any;        // a table of steps over a value that may hold others: see extraAt()
};
static const uint8_t FLOAT_X100 = 0x84;   // size: a float, values in hundredths
// size: a language id (one byte); the choices are the languages on the device
// now (i18n::languages(): English, and a pack once one is put on), so their
// number is not the row's count.
static const uint8_t LANG_LIST = 0x41;

// A table setting (any = 1) whose field holds a value none of its steps has --
// set from the console or the app ("gps period 2m", an auto-off time) -- shows
// that value as one more choice, in its place among the others, instead of as
// the nearest step. option(CURRENT) labels it: at() gives the labeller the
// value, which option() below puts in s_raw just before the call.
static const uint8_t CURRENT = 0xFF;
static int32_t s_raw = 0;
static int32_t at(const int32_t* table, uint8_t v) { return v == CURRENT ? s_raw : table[v]; }

// ── Value labels ──────────────────────────────────────────────────────────────
#ifndef TRAIL_FIXED_MIN_DELTA_M
static void optMinDelta(uint8_t v, char* b, int n, const NodePrefs& p) {
  textfit::copy(b, n, i18n::tr(TrailStore::minDeltaLabel(v, p.units_imperial)));
}
#endif
static void optAutoPause(uint8_t v, char* b, int n, const NodePrefs&) {
  uint16_t s = NodePrefs::trailAutoPauseSecs(v);
  if (s == 0) textfit::copy(b, n, TR("Off")); else textfit::fmt(b, n, TR("%u min"), (unsigned)(s / 60));
}
static void optGpsAvg(uint8_t v, char* b, int n, const NodePrefs&) {
  uint16_t s = NodePrefs::gpsAvgSecs(v);
  if (s == 0) textfit::copy(b, n, TR("Off")); else textfit::fmt(b, n, TR("%u s"), (unsigned)s);
}
static void optDuration(uint8_t v, char* b, int n, const NodePrefs&) {
  textfit::fmt(b, n, TR("%u h"), (unsigned)(NodePrefs::locShareDurationMins(v) / 60));
}
static void optMove(uint8_t v, char* b, int n, const NodePrefs& p) {
  geo::fmtThreshold(b, n, NodePrefs::locShareMoveMeters(v), p.units_imperial);
}
static void optGap(uint8_t v, char* b, int n, const NodePrefs&) {
  uint16_t s = NodePrefs::locShareIntervalSecs(v);
  if (s < 60) textfit::fmt(b, n, TR("%u s"), (unsigned)s); else textfit::fmt(b, n, TR("%u min"), (unsigned)(s / 60));
}
static void optHeartbeat(uint8_t v, char* b, int n, const NodePrefs&) {
  uint16_t s = NodePrefs::locShareHeartbeatSecs(v);
  if (s == 0) textfit::copy(b, n, TR("Off")); else textfit::fmt(b, n, TR("%u min"), (unsigned)(s / 60));
}
static void optRadius(uint8_t v, char* b, int n, const NodePrefs&) {
  uint16_t m = NodePrefs::locatorRadiusMeters(v);
  if (m < 1000) snprintf(b, n, "%u m", (unsigned)m); else snprintf(b, n, "%u km", (unsigned)(m / 1000));
}
static void optLocMode(uint8_t v, char* b, int n, const NodePrefs&) {
  textfit::copy(b, n, i18n::tr(NodePrefs::locatorModeLabel(v)));
}
static void optBrightness(uint8_t v, char* b, int n, const NodePrefs&) {
  static const char* L[5] = { TRN("Lowest"), TRN("Low"), TRN("Medium"), TRN("High"), TRN("Max") };
  textfit::copy(b, n, i18n::tr(L[v < 5 ? v : 2]));
}
// Seconds -> "30 s" / "2 min" / "1 h", in the largest unit that holds it
// whole ("90 s", "90 min"); 0 reads as `zero`.
static void fmtSecs(char* b, int n, int32_t s, const char* zero) {
  if (s == 0) textfit::copy(b, n, i18n::tr(zero));
  else if (s < 60 || s % 60) textfit::fmt(b, n, TR("%ld s"), (long)s);
  else if (s < 3600 || s % 3600) textfit::fmt(b, n, TR("%ld min"), (long)(s / 60));
  else textfit::fmt(b, n, TR("%ld h"), (long)(s / 3600));
}
static const int32_t AUTO_OFF[] = { 5, 15, 30, 60, 120, 300, 0 };
static void optAutoOff(uint8_t v, char* b, int n, const NodePrefs&) { fmtSecs(b, n, at(AUTO_OFF, v), TRN("Never")); }
static const int32_t GPS_DUTY[] = { 0, 60, 300, 900, 1800, 3600 };
static void optGpsDuty(uint8_t v, char* b, int n, const NodePrefs&) { fmtSecs(b, n, at(GPS_DUTY, v), TRN("Always on")); }
static const int32_t LOW_BATT[] = { 0, 3000, 3100, 3200, 3300, 3400, 3500 };
static void optLowBatt(uint8_t v, char* b, int n, const NodePrefs&) {
  const int32_t mv = at(LOW_BATT, v);
  if (mv == 0) textfit::copy(b, n, TR("Off"));
  else if (mv % 100) snprintf(b, n, "%ld.%02ld V", (long)(mv / 1000), (long)(mv % 1000 / 10));
  else snprintf(b, n, "%ld.%ld V", (long)(mv / 1000), (long)(mv % 1000 / 100));
}
// Minutes from UTC: every offset in use (the half and quarter hours: Marquesas,
// Newfoundland, Iran, Afghanistan, India, Nepal, Myanmar, Eucla, South
// Australia, Lord Howe, Chatham). Another quarter hour, set from the console,
// shows as one more choice.
static const int32_t TZ[] = { -720, -660, -600, -570, -540, -480, -420, -360, -300, -240, -210, -180,
                              -120, -60, 0, 60, 120, 180, 210, 240, 270, 300, 330, 345, 360, 390,
                              420, 480, 525, 540, 570, 600, 630, 660, 720, 765, 780, 840 };
static void optTz(uint8_t v, char* b, int n, const NodePrefs&) { tzLabel((int16_t)at(TZ, v), b, n); }
// The same steps as ui-new's Tools > Auto-Advert.
static const int32_t AUTO_ADVERT[] = { 0, 30, 60, 120, 300, 600, 1800, 3600 };
static void optAutoAdvert(uint8_t v, char* b, int n, const NodePrefs&) { fmtSecs(b, n, at(AUTO_ADVERT, v), TRN("Off")); }
static const int32_t INVERTED[] = { 1, 0 };   // switch over a field stored as "off" flag
static void optResend(uint8_t v, char* b, int n, const NodePrefs&) {
  if (v == 0) textfit::copy(b, n, TR("Off")); else textfit::fmt(b, n, TR("%u more"), (unsigned)v);
}
#ifdef HIST_FLASH
static void optMsgKeep(uint8_t v, char* b, int n, const NodePrefs&) {
  if (v == 0) textfit::copy(b, n, TR("Off")); else snprintf(b, n, "%u", (unsigned)NodePrefs::msgKeepTotal(v));
}
#endif
#ifdef HIST_ARCHIVE
static void optMsgExpire(uint8_t v, char* b, int n, const NodePrefs&) {
  if (v == 0) textfit::copy(b, n, TR("Never"));
  else { unsigned d = NodePrefs::contactExpiryDays(v); textfit::fmt(b, n, TRP("%u day", "%u days", d), d); }
}
#endif
static void optBattDisplay(uint8_t v, char* b, int n, const NodePrefs&) {
  static const char* L[] = { TRN("Icon"), TRN("Percent"), TRN("Voltage") };
  textfit::copy(b, n, i18n::tr(L[v < 3 ? v : 0]));
}
static void optMsgAlert(uint8_t v, char* b, int n, const NodePrefs&) {
  static const char* const L[] = { TRN("Normal"), TRN("Compact"), TRN("Off") };
  textfit::copy(b, n, i18n::tr(L[v < 3 ? v : 0]));
}
#ifdef EINK_FONT_SCALE
static const int32_t TEXT_SCALE[] = { 1, 2, 3, 4, 5 };
static void optTextScale(uint8_t v, char* b, int n, const NodePrefs&) { snprintf(b, n, "%ldx", (long)at(TEXT_SCALE, v)); }
#endif
#ifdef STATUS_ICON_SCALE
static void optIconScale(uint8_t v, char* b, int n, const NodePrefs&) {
  if (v == 0) textfit::copy(b, n, TR("Auto")); else snprintf(b, n, "%ux", (unsigned)v);
}
#endif
static void optLockLook(uint8_t v, char* b, int n, const NodePrefs&) { textfit::copy(b, n, v ? TR("Compact") : TR("Big")); }
static void optExpiry(uint8_t v, char* b, int n, const NodePrefs&) {
  textfit::copy(b, n, i18n::tr(NodePrefs::contactExpiryLabel(v)));
}
static void optDst(uint8_t v, char* b, int n, const NodePrefs&) {
  static const char* L[NodePrefs::DST_COUNT] = { TRN("Off"), TRN("Europe"), TRN("North America"), TRN("Australia"), TRN("New Zealand") };
  textfit::copy(b, n, i18n::tr(L[v < NodePrefs::DST_COUNT ? v : 0]));
}
static void optChSort(uint8_t v, char* b, int n, const NodePrefs&) {
  static const char* L[NodePrefs::CH_SORT_COUNT] = { TRN("Slots"), TRN("Newest"), TRN("Name") };
  textfit::copy(b, n, i18n::tr(L[v < NodePrefs::CH_SORT_COUNT ? v : 0]));
}
static void optMapView(uint8_t v, char* b, int n, const NodePrefs&) { textfit::copy(b, n, i18n::tr(mapframe::viewName(v))); }
static void optVolume(uint8_t v, char* b, int n, const NodePrefs&) {
  static const char* L[5] = { TRN("Quietest"), TRN("Quiet"), TRN("Medium"), TRN("Loud"), TRN("Loudest") };
  textfit::copy(b, n, i18n::tr(L[v < 5 ? v : 4]));
}
static void optHour(uint8_t v, char* b, int n, const NodePrefs& p) {   // "22:00", or "10 PM" with the 12-hour clock
  if (!p.clock_12h) snprintf(b, n, "%02u:00", (unsigned)v);
  else textfit::fmt(b, n, "%d %s", calmath::hour12(v), v < 12 ? TR("AM") : TR("PM"));
}
static void optSound(uint8_t v, char* b, int n, const NodePrefs&) { textfit::copy(b, n, i18n::tr(soundctl::soundLabel(v))); }
static void optAdvertScope(uint8_t v, char* b, int n, const NodePrefs&) {
  textfit::copy(b, n, v == ADVERT_SOUND_SCOPE_ZERO_HOP ? TR("0 hops") : TRC("adverts", "All"));
}

static void optLocPrec(uint8_t v, char* b, int n, const NodePrefs&) {
  static const char* const L[NodePrefs::ADV_LOC_PREC_COUNT] = { TRN("Exact"), TRN("~100 m"), TRN("~500 m"), TRN("~1 km") };
  textfit::copy(b, n, i18n::tr(L[v < NodePrefs::ADV_LOC_PREC_COUNT ? v : 0]));
}
static void optTelemetry(uint8_t v, char* b, int n, const NodePrefs&) {
  static const char* const L[] = { TRN("Nobody"), TRN("Allowed"), TRN("Everyone") };   // TELEM_MODE_*
  textfit::copy(b, n, i18n::tr(L[v < 3 ? v : 0]));
}
static void optAutoAdd(uint8_t v, char* b, int n, const NodePrefs&) { textfit::copy(b, n, v ? TR("By type") : TRC("nodes", "All")); }
// autoadd_max_hops: 0 = any, 1 = direct only, N = up to N-1 hops.
static const int32_t MAX_HOPS[] = { 0, 1, 2, 3, 4, 6, 9 };
static void optMaxHops(uint8_t v, char* b, int n, const NodePrefs&) {
  int32_t h = at(MAX_HOPS, v);
  if (h == 0) textfit::copy(b, n, TR("Any"));
  else if (h == 1) textfit::copy(b, n, TR("0 hops"));
  else textfit::fmt(b, n, TRP("%ld hop", "%ld hops", h - 1), (long)(h - 1));
}
static void optHashSize(uint8_t v, char* b, int n, const NodePrefs&) { textfit::fmt(b, n, TRP("%d byte", "%d bytes", v + 1), v + 1); }
static const int32_t INT_THRESH[] = { 0, 8, 10, 12, 14, 16, 20 };
static void optIntThresh(uint8_t v, char* b, int n, const NodePrefs&) {
  const int32_t db = at(INT_THRESH, v);
  if (db == 0) textfit::copy(b, n, TR("Off")); else snprintf(b, n, "%ld dB", (long)db);
}
static const int32_t RX_DELAY[] = { 0, 200, 500, 1000, 2000 };   // rx_delay_base, x100
static void optRxDelay(uint8_t v, char* b, int n, const NodePrefs&) {
  const int32_t d = at(RX_DELAY, v);
  if (d == 0) textfit::copy(b, n, TR("Off"));
  else if (d % 100) snprintf(b, n, "%ld.%02ld", (long)(d / 100), (long)(d % 100));
  else snprintf(b, n, "%ld", (long)(d / 100));
}
static const int32_t AIRTIME[] = { 0, 50, 100, 200, 300, 500, 900 };   // airtime_factor, x100
static void optAirtime(uint8_t v, char* b, int n, const NodePrefs&) {
  const int32_t a = at(AIRTIME, v);
  if (a % 10) snprintf(b, n, "%ld.%02ld x", (long)(a / 100), (long)(a % 100));
  else snprintf(b, n, "%ld.%ld x", (long)(a / 100), (long)(a % 100 / 10));
}

// The repeater's filters, as its screens show them (RepeaterControl.h).
static void optRptHops(uint8_t v, char* b, int n, const NodePrefs&) { rptctl::fmtHops(b, n, v); }
static void optRptYield(uint8_t v, char* b, int n, const NodePrefs&) { rptctl::fmtYield(b, n, v); }
// Off, then -20 .. 10 dB: bare numbers, so the 32 of them fit an "opts" reply.
static const int32_t RPT_SNR[] = { NodePrefs::REPEAT_SNR_DISABLED, -20, -19, -18, -17, -16, -15, -14, -13, -12, -11,
                                   -10, -9, -8, -7, -6, -5, -4, -3, -2, -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 };
static void optRptSnr(uint8_t v, char* b, int n, const NodePrefs&) {
  const int32_t db = at(RPT_SNR, v);
  if (db == NodePrefs::REPEAT_SNR_DISABLED) textfit::copy(b, n, TR("Off")); else snprintf(b, n, "%ld", (long)db);
}
static void optRptNet(uint8_t v, char* b, int n, const NodePrefs&) { textfit::copy(b, n, v ? TR("Custom") : TR("Current")); }

// The bot's: who (a favourites-only flag), and the reply gap.
static void optAllFav(uint8_t v, char* b, int n, const NodePrefs&) { textfit::copy(b, n, v ? TR("Favourites") : TRC("people", "All")); }
static void optBotGap(uint8_t v, char* b, int n, const NodePrefs&) { fmtSecs(b, n, NodePrefs::botGapSecs(v), TRN("Off")); }

// The SOS's, as its screen shows them.
static void optSosCountdown(uint8_t v, char* b, int n, const NodePrefs&) { fmtSecs(b, n, NodePrefs::sosCountdownSecs(v), TRN("Off")); }
static void optSosRepeat(uint8_t v, char* b, int n, const NodePrefs&) { fmtSecs(b, n, NodePrefs::sosRepeatMins(v) * 60, TRN("Off")); }
static void optSosBeep(uint8_t v, char* b, int n, const NodePrefs&) { fmtSecs(b, n, NodePrefs::sosBeepSecs(v), TRN("Off")); }
static void optSosAdvert(uint8_t v, char* b, int n, const NodePrefs&) { textfit::copy(b, n, i18n::tr(NodePrefs::sosAdvertLabel(v))); }
static void optSnooze(uint8_t v, char* b, int n, const NodePrefs&) { fmtSecs(b, n, NodePrefs::alarmSnoozeMins(v) * 60, TRN("Off")); }
static void optSosReceive(uint8_t v, char* b, int n, const NodePrefs&) { textfit::copy(b, n, i18n::tr(NodePrefs::sosReceiveLabel(v))); }

// The tools': coverage's home radius, the GPIO pins' modes.
static void optCovHome(uint8_t v, char* b, int n, const NodePrefs& p) {
  if (v == 0) textfit::copy(b, n, TR("Off")); else geo::fmtThreshold(b, n, (int)NodePrefs::covHomeRadiusM(v), p.units_imperial);
}
static void optGpio(uint8_t v, char* b, int n, const NodePrefs&) {
  static const char* const L[] = { TRN("Off"), TRN("Input"), TRN("Output low"), TRN("Output high"), TRN("Analog") };
  textfit::copy(b, n, i18n::tr(L[v < 5 ? v : 0]));
}

// PG_MORE's: the screen, the keyboard, the radio's power save.
#if FEAT_DISPLAY_ROTATION_SETTING && defined(DISPLAY_ROTATION)
#if DISPLAY_ROTATION_QUARTERS
// A square panel: every quarter turn, counted from the build's own.
static const int32_t ROTATION[] = { DISPLAY_ROTATION & 3, (DISPLAY_ROTATION + 1) & 3,
                                    (DISPLAY_ROTATION + 2) & 3, (DISPLAY_ROTATION + 3) & 3 };
static void optRotation(uint8_t v, char* b, int n, const NodePrefs&) { textfit::fmt(b, n, TR("%u deg"), (unsigned)(v & 3) * 90); }
#else
// Each build turns its own shape upside down only (ui-new UITask::applyRotation).
static const int32_t ROTATION[] = { DISPLAY_ROTATION & 3, (DISPLAY_ROTATION ^ 2) & 3 };
static void optRotation(uint8_t v, char* b, int n, const NodePrefs&) { textfit::copy(b, n, v ? TR("Upside down") : TR("Normal")); }
#endif
#endif
#if FEAT_JOYSTICK_ROTATION_SETTING
static void optJoystick(uint8_t v, char* b, int n, const NodePrefs&) { textfit::fmt(b, n, TR("%u deg"), (unsigned)(v & 3) * 90); }
#endif
#if FEAT_FULL_REFRESH_SETTING
static void optFullRefresh(uint8_t v, char* b, int n, const NodePrefs&) {
  static const char* const L[] = { TRN("Off"), TRN("Every 5"), TRN("Every 10"), TRN("Every 20"), TRN("Every 30") };   // ui-new UITask::applyFullRefreshInterval
  textfit::copy(b, n, i18n::tr(L[v < 5 ? v : 0]));
}
#endif
static void optDashField(uint8_t v, char* b, int n, const NodePrefs&) {
  textfit::copy(b, n, i18n::tr(telemetry::NAME[v < telemetry::COUNT ? v : 0]));
}
#if defined(UI_KEYS) && UI_KEYS   // ui-lvgl with arrow keys: KeyGrid.h, KeyPad.h
static void optKbType(uint8_t v, char* b, int n, const NodePrefs&) { textfit::copy(b, n, v ? TR("Two presses") : "QWERTY"); }
#else
static void optKbType(uint8_t v, char* b, int n, const NodePrefs&) { snprintf(b, n, "%s", v ? "T9" : "ABC"); }
#endif
#if defined(LV_CONF_INCLUDE_SIMPLE)
static void optWords(uint8_t v, char* b, int n, const NodePrefs&) {
  static const char* const L[kbd::WORDS_SETTINGS] = { TRN("Auto"), TRN("Off"), "English", "Polski" };
  textfit::copy(b, n, i18n::tr(L[v < kbd::WORDS_SETTINGS ? v : 0]));
}
#endif
static void optAlphabet(uint8_t v, char* b, int n, const NodePrefs&) { textfit::copy(b, n, i18n::tr(NodePrefs::keyboardAlphabetLabel(v))); }
#if defined(CARDKB_I2C)   // the CardKB only: a built-in keyboard is always Compact (KB_BUILTIN_KEYBOARD)
static void optCardKb(uint8_t v, char* b, int n, const NodePrefs&) { textfit::copy(b, n, v ? TR("Compact") : TR("Full")); }
#endif
#if defined(CARDKB_I2C) || defined(CARDPUTER_ADV)   // a keyboard with Latin keycaps (UI_EXT_KEYBOARD)
static void optCyrillicKeys(uint8_t v, char* b, int n, const NodePrefs&) {
  static const char* const L[kbd::CYR_LAYOUT_COUNT] = { TRN("Russian"), TRN("Ukrainian"), TRN("Phonetic") };
  textfit::copy(b, n, i18n::tr(L[v < kbd::CYR_LAYOUT_COUNT ? v : 0]));
}
#endif
#if defined(CARDKB_I2C) || defined(CARDPUTER_ADV)
static void optAltLetters(uint8_t v, char* b, int n, const NodePrefs&) {
  if (v >= kbd::ALT_FIRST_LANG && v < kbd::ALT_SETTING_COUNT) textfit::copy(b, n, kbd::ALT_LANGS[v - kbd::ALT_FIRST_LANG].name);
  else textfit::copy(b, n, v == kbd::ALT_AUTO ? TR("Auto") : v == kbd::ALT_OFF ? TR("Off") : TR("Accents"));
}
#endif
#if FEAT_RX_POWERSAVE
static void optPowerSave(uint8_t v, char* b, int n, const NodePrefs&) {
  static const char* const L[] = { TRN("Off"), TRN("On"), TRN("Max") };
  textfit::copy(b, n, i18n::tr(L[v < 3 ? v : 0]));
}
#endif

// The languages on the device, each in its own name.
static void optLanguage(uint8_t v, char* b, int n, const NodePrefs&) {
  int k;
  const i18n::Lang* const* L = i18n::languages(&k);
  textfit::copy(b, n, v < k ? L[v]->name : "English");
}

// ── Side effects ──────────────────────────────────────────────────────────────
static void applyLanguage(UiCore& c)     { if (c.prefs()) i18n::setLanguage(c.prefs()->ui_lang); c.host()->applyLanguage(); }
static void rearmLocator(UiCore& c)      { c.locator.reset(); }
static void restartShareClock(UiCore& c) { c.live_share.restartClock(); }   // a new length starts over
static void applyDisplay(UiCore& c)      { c.host()->applyDisplayPrefs(); }
static void applyGpsDuty(UiCore& c)      { c.applyGpsInterval(); }
static void applySound(UiCore& c)        { c.host()->applySoundPrefs(); }
static void applyGpsTime(UiCore& c)     { if (c.prefs()) LocationProvider::timeFromGps() = !c.prefs()->gps_time_off; }
#ifdef LV_CONF_INCLUDE_SIMPLE
// ui-lvgl keeps a percentage beside the level (its slider) and lights by it:
// a level set here (the console) becomes the percentage too.
static void applyBrightness(UiCore& c) {
  if (NodePrefs* p = c.prefs()) p->display_brightness_pct = p->display_brightness ? p->display_brightness * 25 : 5;
  c.host()->applyDisplayPrefs();
}
#else
static void applyBrightness(UiCore& c)   { c.host()->applyDisplayPrefs(); }
#endif
// The field is written already: the GPS powered to match, sharing begun or ended.
static void applyGps(UiCore& c)          { if (c.prefs()) c.setGpsEnabled(c.prefs()->gps_enabled, false); }
static void applyShare(UiCore& c)        { if (c.prefs()) c.live_share.setEnabled(c.prefs()->loc_share_enabled); }
#if FEAT_RX_POWERSAVE
static void applyPowerSave(UiCore& c)    { if (c.prefs()) rptctl::applyPowerSave(c.prefs()); }   // stays off while repeating
#endif
static void applyAutoPower(UiCore& c)    { radioctl::applyApc(); }
static void applyRxGain(UiCore& c)       { if (c.prefs()) radio_driver.setRxBoostedGainMode(c.prefs()->rx_boosted_gain); }
// The repeater's switch and network: the radio, RX power save and auto power follow.
static void applyRepeater(UiCore& c)     { if (c.prefs()) rptctl::setEnabled(c.prefs(), c.prefs()->client_repeat); }
static void applyAlarm(UiCore& c)        { c.clock.onAlarmChanged(); }
#if defined(ESP32) || defined(SIM_PLATFORM)
static void applyCoverage(UiCore& c)     { c.coverage.apply(); }
#endif
#if defined(PIN_GPIO1)
// The field is written already; the host applies it to the pin (and saves).
static void applyGpio1(UiCore& c) { c.host()->setGpioMode(1, c.prefs()->gpio1_mode); }
static void applyGpio2(UiCore& c) { c.host()->setGpioMode(2, c.prefs()->gpio2_mode); }
static void applyGpio3(UiCore& c) { c.host()->setGpioMode(3, c.prefs()->gpio3_mode); }
static void applyGpio4(UiCore& c) { c.host()->setGpioMode(4, c.prefs()->gpio4_mode); }
#endif
static void applyRptNetwork(UiCore& c)   { if (c.prefs()) rptctl::setUseProfile(c.prefs(), c.prefs()->repeater_use_profile); }

#define NP_OFF(f)  (uint16_t)offsetof(NodePrefsFields, f)
#define NP_SIZE(f) (uint8_t)sizeof(((NodePrefs*)0)->f)
#define COUNT_OF(a) (uint8_t)(sizeof(a) / sizeof(a[0]))
// Index fields (uint8_t index), switches, and fields holding values[index].
// MAP: steps over a value that may hold others (shown as they are, see
// extraAt); MAPB: a fixed set (a flag stored inverted, a rotation, a language).
#define IDX(label, hint, sec, f, count, opt, chg) { label, hint, sec, NP_OFF(f), count, opt, chg, nullptr, 1, 0, 0 }
#define SW(label, hint, sec, f, chg)             { label, hint, sec, NP_OFF(f), 2, nullptr, chg, nullptr, 1, 0, 0 }
#define MAP(label, hint, sec, f, vals, opt, chg) { label, hint, sec, NP_OFF(f), COUNT_OF(vals), opt, chg, vals, NP_SIZE(f), 0, 1 }
#define MAPB(label, hint, sec, f, vals, opt, chg) { label, hint, sec, NP_OFF(f), COUNT_OF(vals), opt, chg, vals, NP_SIZE(f), 0, 0 }
#define MAPF(label, hint, sec, f, vals, opt)     { label, hint, sec, NP_OFF(f), COUNT_OF(vals), opt, nullptr, vals, FLOAT_X100, 0, 1 }
#define FLAGBIT(label, hint, sec, f, mask)       { label, hint, sec, NP_OFF(f), 2, nullptr, nullptr, nullptr, 1, mask, 0 }
static const Setting ALL[] = {
#ifndef TRAIL_FIXED_MIN_DELTA_M   // else every sample past a fixed jitter gate is kept
  IDX("Point spacing", "Between trail points", SEC_TRAIL, trail_min_delta_idx,
      TrailStore::MIN_DELTA_COUNT, optMinDelta, nullptr),
#endif
  IDX("Auto-pause", "Pause when standing still", SEC_TRAIL, trail_autopause_idx,
      NodePrefs::TRAIL_AUTOPAUSE_COUNT, optAutoPause, nullptr),
  SW("Save on low battery", "The trail, before the battery runs out", SEC_TRAIL, trail_autosave_lowbatt, nullptr),
  IDX("Waypoint averaging", "Average fixes when marking", SEC_TRAIL, gps_avg_idx,
      NodePrefs::GPS_AVG_COUNT, optGpsAvg, nullptr),

  SW("Show others' positions", "Shared positions on the map", SEC_LIVE_SHARE, track_shared_loc, nullptr),
  IDX("Stop sharing after", nullptr, SEC_LIVE_SHARE, loc_share_duration_idx,
      NodePrefs::LOC_SHARE_DURATION_COUNT, optDuration, restartShareClock),
  IDX("Send after moving", nullptr, SEC_LIVE_SHARE, loc_share_move_idx,
      NodePrefs::LOC_SHARE_MOVE_COUNT, optMove, nullptr),
  IDX("At most every", nullptr, SEC_LIVE_SHARE, loc_share_interval_idx,
      NodePrefs::LOC_SHARE_INTERVAL_COUNT, optGap, nullptr),
  IDX("Heartbeat", "Resend while standing still", SEC_LIVE_SHARE, loc_share_heartbeat_idx,
      NodePrefs::LOC_SHARE_HEARTBEAT_COUNT, optHeartbeat, nullptr),

  SW("Arrival alert", "When you reach the target", SEC_LOCATOR, locator_enabled, rearmLocator),
  IDX("Radius", nullptr, SEC_LOCATOR, locator_radius_idx,
      NodePrefs::LOCATOR_RADIUS_COUNT, optRadius, rearmLocator),
  IDX("Alert on", nullptr, SEC_LOCATOR, locator_mode,
      NodePrefs::LOCATOR_MODE_COUNT, optLocMode, rearmLocator),
  SW("Proximity beeper", "Ticks faster when closer", SEC_LOCATOR, locator_beeper, nullptr),

  IDX("Map view", "What the map fits in", SEC_MAP_VIEW, map_view, mapframe::VIEW_COUNT, optMapView, nullptr),
  SW("Packet flow", "What the radio hears, node to node", SEC_MAP_VIEW, flow_show, nullptr),

  MAP("Auto-advert", "Your advert, on a timer", SEC_ADVERT, advert_auto_interval_sec, AUTO_ADVERT,
      optAutoAdvert, nullptr),

  // A row a board has no use for is left out here, so no frontend, console
  // or configurator offers it.
#if I18N_HAS_LANGS || I18N_PACKS   // a language besides English, built in or as a pack
  { "Language", nullptr, SEC_DISPLAY, NP_OFF(ui_lang), 0, optLanguage, applyLanguage, nullptr, LANG_LIST, 0, 0 },
#endif
#if FEAT_BRIGHTNESS_SETTING
  IDX("Brightness", nullptr, SEC_DISPLAY, display_brightness, 5, optBrightness, applyBrightness),
#endif
#if !defined(AUTO_OFF_MILLIS) || AUTO_OFF_MILLIS != 0   // 0: the screen never goes off by itself
  MAP("Screen off after", "When not in use", SEC_DISPLAY, auto_off_secs, AUTO_OFF, optAutoOff, nullptr),
#endif
  SW("Wake on message", "Screen on for new messages", SEC_DISPLAY, msg_wake, nullptr),
  IDX("Message alert", "Banner, corner envelope or none", SEC_DISPLAY, msg_alert, 3, optMsgAlert, nullptr),
#if UI_POWER_BUTTON
  SW("Lock screen", "Also when it goes off by itself; the side button always locks", SEC_DISPLAY, auto_lock, nullptr),
#else
  SW("Lock screen", "Slide to unlock after sleep", SEC_DISPLAY, auto_lock, nullptr),
#endif
#ifndef LV_CONF_INCLUDE_SIMPLE   // ui-new's lock screen; ui-lvgl's slide card has its own
  IDX("Lock clock", "Big, or compact with the clock fields", SEC_DISPLAY, lock_compact, 2, optLockLook, nullptr),
#endif
  IDX("Battery display", "In the status bar", SEC_DISPLAY, batt_display_mode, 3, optBattDisplay, nullptr),
  SW("Signal bars", "How well repeaters were heard lately", SEC_DISPLAY, signal_show, nullptr),
  // Only the builds that ask for them (big e-ink panels): each screen elsewhere
  // is laid out for one cell size.
#ifdef EINK_FONT_SCALE
  MAP("Text size", "Bigger letters on a big panel", SEC_DISPLAY, ui_text_scale, TEXT_SCALE, optTextScale, applyDisplay),
#endif
#ifdef STATUS_ICON_SCALE
  IDX("Icon size", "Home's status icons", SEC_DISPLAY, ui_icon_scale, NodePrefs::UI_ICON_SCALE_MAX + 1,
      optIconScale, applyDisplay),
#endif

  MAP("Battery shutdown", "Power off below this voltage", SEC_POWER, low_batt_mv, LOW_BATT, optLowBatt, nullptr),
#if BATT_LEARN
  SW("Learn battery", "Curve from a run to shutdown", SEC_POWER, batt_learn, nullptr),
#endif
#if ENV_INCLUDE_GPS == 1
  MAP("GPS power saving", "Sleep between fixes", SEC_POWER, gps_interval, GPS_DUTY, optGpsDuty, applyGpsDuty),
#endif

  MAP("Time zone", "Winter time: the clock and alarm", SEC_TIME, tz_offset_min, TZ, optTz, nullptr),
  IDX("Summer time", "An hour ahead, changed by itself", SEC_TIME, dst_rule, NodePrefs::DST_COUNT, optDst, nullptr),
  SW("12-hour clock", "AM / PM instead of 24 h", SEC_TIME, clock_12h, nullptr),
#if FEAT_CLOCK_SECONDS_SETTING   // not on e-ink: no redraw every second
  MAPB("Clock seconds", "On the home clock", SEC_TIME, clock_hide_seconds, INVERTED, nullptr, nullptr),
#endif
  MAPB("Time from GPS", "Off: a fix leaves the clock as it is", SEC_TIME, gps_time_off, INVERTED, nullptr, applyGpsTime),

  SW("Imperial units", "Miles and feet", SEC_UNITS, units_imperial, nullptr),

  IDX("Resend direct messages", "Retries without a tick", SEC_MESSAGES, dm_resend_count, 6,
      optResend, nullptr),
#ifdef HIST_FLASH
  IDX("Keep messages", "On flash, after a power-off too", SEC_MESSAGES, msg_keep, NodePrefs::MSG_KEEP_COUNT,
      optMsgKeep, nullptr),
#endif
#ifdef HIST_ARCHIVE   // the flash log, the L2's card
  IDX("Delete after", "Messages older than this", SEC_MESSAGES, msg_expire, NodePrefs::CONTACT_EXPIRY_COUNT,
      optMsgExpire, nullptr),
#endif

  IDX("Contact expiry", "Remove after inactivity", SEC_CONTACTS, contact_expiry_idx,
      NodePrefs::CONTACT_EXPIRY_COUNT, optExpiry, nullptr),
  SW("Favourites first", "In contact and node lists", SEC_CONTACTS, fav_sort, nullptr),
  IDX("Channel order", "Slots, newest message or name", SEC_CONTACTS, ch_sort,
      NodePrefs::CH_SORT_COUNT, optChSort, nullptr),

  // manual_add_contacts bit 0: 0 adds every node heard, 1 only the types below.
  IDX("Add heard nodes", "Every node, or only these types", SEC_AUTO_ADD, manual_add_contacts, 2, optAutoAdd, nullptr),
  FLAGBIT("Companions", nullptr, SEC_AUTO_ADD, autoadd_config, 0x02),
  FLAGBIT("Repeaters", nullptr, SEC_AUTO_ADD, autoadd_config, 0x04),
  FLAGBIT("Rooms", nullptr, SEC_AUTO_ADD, autoadd_config, 0x08),
  FLAGBIT("Sensors", nullptr, SEC_AUTO_ADD, autoadd_config, 0x10),
  MAP("Up to", "How far away a node may be", SEC_AUTO_ADD, autoadd_max_hops, MAX_HOPS, optMaxHops, nullptr),
  FLAGBIT("Replace oldest", "When the list is full; not favourites", SEC_AUTO_ADD, autoadd_config, 0x01),

  // On / Off / Auto spans two fields (soundctl::setMode): the frontend's own row.
#ifdef PIN_BUZZER   // quiet hours stay: the screen goes dark in them too
  IDX("Volume", nullptr, SEC_SOUND, buzzer_volume, 5, optVolume, applySound),
#endif
  SW("Quiet hours", "Muted, screen dark; alarms ring", SEC_QUIET, quiet_hours, nullptr),
  IDX("From", nullptr, SEC_QUIET, quiet_from, 24, optHour, nullptr),
  IDX("Until", nullptr, SEC_QUIET, quiet_to, 24, optHour, nullptr),

#ifdef PIN_BUZZER
  IDX("Direct messages", nullptr, SEC_SOUND_FOR, notif_melody_dm, soundctl::SOUND_COUNT, optSound, nullptr),
  IDX("Channels", nullptr, SEC_SOUND_FOR, notif_melody_ch, soundctl::SOUND_COUNT, optSound, nullptr),
  IDX("Adverts", "A node announcing itself", SEC_SOUND_FOR, notif_melody_ad, soundctl::SOUND_COUNT, optSound, nullptr),
  IDX("Advert sound for", "0 hops: no repeaters", SEC_SOUND_FOR, advert_sound_scope, 2, optAdvertScope, nullptr),
#endif

  SW("Position in adverts", "Your adverts carry your location", SEC_PRIVACY, advert_loc_policy, nullptr),
  IDX("Precision", "Rounded so it can't be pinpointed", SEC_PRIVACY, advert_loc_prec,
      NodePrefs::ADV_LOC_PREC_COUNT, optLocPrec, nullptr),
  // TELEM_MODE_*: "Allowed" is the contacts given that permission.
  IDX("Status", "Battery; the two below need it", SEC_TELEMETRY, telemetry_mode_base, 3, optTelemetry, nullptr),
  IDX("Location", nullptr, SEC_TELEMETRY, telemetry_mode_loc, 3, optTelemetry, nullptr),
  IDX("Sensors", nullptr, SEC_TELEMETRY, telemetry_mode_env, 3, optTelemetry, nullptr),

  IDX("Path hash size", "Bytes per repeater in a path", SEC_RADIO_ADV, path_hash_mode, 3, optHashSize, nullptr),
  SW("Double ACK", "Send each acknowledgement twice", SEC_RADIO_ADV, multi_acks, nullptr),
  SW("Listen before talk", "Wait for a quiet channel (CAD)", SEC_RADIO_ADV, cad_enabled, nullptr),
  MAP("Interference", "Busy above the noise floor by", SEC_RADIO_ADV, interference_threshold, INT_THRESH,
      optIntThresh, nullptr),
#if defined(USE_SX1262) || defined(USE_SX1268) || defined(USE_LR2021)
  SW("Boosted RX gain", "Hears more, uses a little more power", SEC_RADIO_ADV, rx_boosted_gain, applyRxGain),
#endif
  MAPF("RX delay", "Repeaters wait to pick the best path", SEC_RADIO_ADV, rx_delay_base, RX_DELAY, optRxDelay),
  MAPF("Airtime factor", "Pause after sending, times airtime", SEC_RADIO_ADV, airtime_factor, AIRTIME, optAirtime),

  SW("Repeater", "Relay others' messages", SEC_RPT, client_repeat, applyRepeater),
  IDX("Relay on", "Your chat frequency, or its own", SEC_RPT, repeater_use_profile, 2,
      optRptNet, applyRptNetwork),
  SW("Skip adverts", "Relay messages, not adverts", SEC_RPT_RELAYS, repeat_skip_adverts, nullptr),
  IDX("Max hops", "Hop limit for floods", SEC_RPT_RELAYS, repeat_max_hops, rptctl::MAX_HOPS + 1, optRptHops, nullptr),
  IDX("Yield", "Let fixed repeaters go first", SEC_RPT_RELAYS, repeat_delay_boost, rptctl::MAX_YIELD + 1, optRptYield, nullptr),
  MAP("Min SNR (dB)", "Ignore weaker packets", SEC_RPT_RELAYS, repeat_min_snr, RPT_SNR, optRptSnr, nullptr),
  SW("Skip duplicates", "Skip if already relayed", SEC_RPT_RELAYS, repeat_suppress_dup, nullptr),
  SW("Scope only", "Only floods in your scopes", SEC_RPT_RELAYS, repeat_scope_only, nullptr),

  SW("Enable", "Answer on its channel", SEC_BOT_CH1, bot_channel_enabled, nullptr),
  SW("Commands", "!ping, !help, ...", SEC_BOT_CH1, bot_commands_ch, nullptr),
  SW("Actions", "!gps, !gpio (this device)", SEC_BOT_CH1, bot_actions_ch, nullptr),
  SW("Enable", "Answer on its channel", SEC_BOT_CH2, bot_ch2_enabled, nullptr),
  SW("Commands", "!ping, !help, ...", SEC_BOT_CH2, bot_commands_ch2, nullptr),
  SW("Actions", "!gps, !gpio (this device)", SEC_BOT_CH2, bot_actions_ch2, nullptr),
  SW("Enable", "Answer in one room", SEC_BOT_ROOM, bot_room_enabled, nullptr),
  SW("Commands", "!ping, !help, ...", SEC_BOT_ROOM, bot_commands_room, nullptr),
  SW("Actions", "!gps, !gpio (this device)", SEC_BOT_ROOM, bot_actions_room, nullptr),
  SW("Enable", "Answer direct messages", SEC_BOT_DM, bot_enabled, nullptr),
  IDX("DM allow", "Everyone, or favourites only", SEC_BOT_DM, bot_dm_scope, 2, optAllFav, nullptr),
  IDX("Position", "Favourites: only they get it", SEC_BOT_DM, bot_pos_scope, 2, optAllFav, nullptr),
  SW("Commands", "!ping, !help, ...", SEC_BOT_DM, bot_commands_enabled, nullptr),
  SW("Actions", "!gps, !gpio (this device)", SEC_BOT_DM, bot_actions_dm, nullptr),
  IDX("Quiet from", "No replies in these hours", SEC_BOT_OTHER, bot_quiet_start, 24, optHour, nullptr),
  IDX("Quiet to", "Same hour = always on", SEC_BOT_OTHER, bot_quiet_end, 24, optHour, nullptr),
  IDX("Actions by", "Favourites only: a channel name can be faked", SEC_BOT_OTHER, bot_actions_scope, 2, optAllFav, nullptr),
  IDX("Reply gap", "On the channel and in the room", SEC_BOT_OTHER, bot_gap_idx, NodePrefs::BOT_GAP_COUNT, optBotGap, nullptr),

#ifdef MESHPAGER_X2
  SW("Side button", "Hold 3 s to send SOS", SEC_SOS_START, sos_enabled, nullptr),
#else
  SW("Top button", "Hold 5 s for the SOS slider", SEC_SOS_START, sos_enabled, nullptr),
#endif
  IDX("Countdown", nullptr, SEC_SOS_START, sos_countdown_idx, NodePrefs::SOS_COUNTDOWN_COUNT, optSosCountdown, nullptr),
  IDX("Repeat", nullptr, SEC_SOS_RUN, sos_repeat_idx, NodePrefs::SOS_REPEAT_COUNT, optSosRepeat, nullptr),
  IDX("Advert", "With each send", SEC_SOS_RUN, sos_advert, NodePrefs::SOS_ADVERT_COUNT, optSosAdvert, nullptr),
  IDX("Beep", "To be found by", SEC_SOS_RUN, sos_beep_idx, NodePrefs::SOS_BEEP_COUNT, optSosBeep, nullptr),
  IDX("Receive", "Known: contacts, rooms, private channels", SEC_SOS_RX, sos_receive, NodePrefs::SOS_RX_COUNT, optSosReceive, nullptr),

  SW("Alarm", "Rings at its time (alarm.time)", SEC_ALARM, alarms[0].on, applyAlarm),
  SW("Alarm 2", nullptr, SEC_ALARM, alarms[1].on, applyAlarm),
  SW("Alarm 3", nullptr, SEC_ALARM, alarms[2].on, applyAlarm),
  IDX("Snooze", "Rings again after this long", SEC_ALARM, alarm_snooze_idx, NodePrefs::ALARM_SNOOZE_COUNT, optSnooze, nullptr),
#if defined(ESP32) || defined(SIM_PLATFORM)   // only where a frontend begins the recorder (SettingsCli: coverageKey)
  SW("Record coverage", "Off: nothing is recorded or sent", SEC_COVERAGE, cov_on, applyCoverage),
  IDX("Home radius", "Nothing recorded this close to home", SEC_COVERAGE, cov_home_r,
      NodePrefs::COV_HOME_COUNT, optCovHome, nullptr),
  SW("Upload automatically", "Over the saved WiFi, joined for it", SEC_COVERAGE, cov_auto, nullptr),
#endif
#if defined(PIN_GPIO1)   // gpio1 and 2 can read volts (Analog), 3 and 4 can't
  IDX("GPIO 1", nullptr, SEC_GPIO, gpio1_mode, 5, optGpio, applyGpio1),
  IDX("GPIO 2", nullptr, SEC_GPIO, gpio2_mode, 5, optGpio, applyGpio2),
  IDX("GPIO 3", nullptr, SEC_GPIO, gpio3_mode, 4, optGpio, applyGpio3),
  IDX("GPIO 4", nullptr, SEC_GPIO, gpio4_mode, 4, optGpio, applyGpio4),
#endif

  // PG_MORE: rows the frontends draw themselves, here for the console.
#if FEAT_DISPLAY_ROTATION_SETTING && defined(DISPLAY_ROTATION)
  MAPB("Rotation", "The screen turned round", SEC_SCREEN, display_rotation, ROTATION, optRotation, applyDisplay),
#endif
#if FEAT_JOYSTICK_ROTATION_SETTING
  IDX("Joystick", "Its directions turned by", SEC_SCREEN, joystick_rotation, 4, optJoystick, nullptr),
#endif
#ifndef LV_CONF_INCLUDE_SIMPLE   // ui-new's trail screen
  SW("Pace on the trail", "Min per km beside the speed", SEC_SCREEN, trail_show_pace, nullptr),
#endif
#if FEAT_FULL_REFRESH_SETTING
  IDX("Full refresh", "Clears the ghosting of partial ones", SEC_SCREEN, eink_full_refresh_every, 5,
      optFullRefresh, applyDisplay),
  SW("Panel sleep", "Panel off between refreshes", SEC_SCREEN, eink_panel_sleep, applyDisplay),
#endif
#if defined(UI_KEYS) && UI_KEYS
  IDX("Type", "Every letter, or a group and a letter in it", SEC_KEYBOARD, keyboard_type, 2, optKbType, nullptr),
#elif !defined(LV_CONF_INCLUDE_SIMPLE)   // a touch keyboard has no T9
  IDX("Type", "Letters in a row, or T9", SEC_KEYBOARD, keyboard_type, 2, optKbType, nullptr),
#endif
#if defined(LV_CONF_INCLUDE_SIMPLE)
  IDX("Suggestions", "Words offered as you write a message; Auto: in the menus' language", SEC_KEYBOARD, keyboard_words, kbd::WORDS_SETTINGS, optWords, nullptr),
#endif
  IDX("Alphabet", nullptr, SEC_KEYBOARD, keyboard_main_alphabet, NodePrefs::KB_ALPHABET_COUNT, optAlphabet, nullptr),
  IDX("Additional", "The same as Alphabet: none", SEC_KEYBOARD, keyboard_alt_alphabet, NodePrefs::KB_ALPHABET_COUNT,
      optAlphabet, nullptr),
#if defined(CARDKB_I2C)   // the CardKB only: a built-in keyboard is always Compact (KB_BUILTIN_KEYBOARD)
  IDX("CardKB", "The external keyboard's layout", SEC_KEYBOARD, keyboard_cardkb_compact, 2, optCardKb, nullptr),
#endif
#if defined(CARDKB_I2C) || defined(CARDPUTER_ADV)
  IDX("Cyrillic keys", "What the Latin keys type in Cyrillic", SEC_KEYBOARD, keyboard_cyrillic, kbd::CYR_LAYOUT_COUNT,
      optCyrillicKeys, nullptr),
#if KB_HAS_ALT_KEY
  IDX("Alt letters", nullptr, SEC_KEYBOARD, keyboard_alt_letters, kbd::ALT_SETTING_COUNT, optAltLetters, nullptr),
#else
  IDX("Fn letters", "What the CardKB types with Fn held", SEC_KEYBOARD, keyboard_alt_letters, kbd::ALT_SETTING_COUNT,
      optAltLetters, nullptr),
#endif
#endif
  MAPB("Direct messages", nullptr, SEC_CHATS, dm_show_all, INVERTED, optAllFav, nullptr),
  IDX("Channels", nullptr, SEC_CHATS, ch_fav_only, 2, optAllFav, nullptr),
  IDX("Rooms", nullptr, SEC_CHATS, room_fav_only, 2, optAllFav, nullptr),
  // The clock's three fields (L2: Home; L1: the clock page and lock screen).
  IDX("Field 1", "Beside the clock", SEC_HOME, dashboard_fields[0], telemetry::COUNT, optDashField, nullptr),
  IDX("Field 2", nullptr, SEC_HOME, dashboard_fields[1], telemetry::COUNT, optDashField, nullptr),
  IDX("Field 3", nullptr, SEC_HOME, dashboard_fields[2], telemetry::COUNT, optDashField, nullptr),
  // Bluetooth, the sound's On / Off / Auto: SettingsCli's, through the frontend.
  SW("GPS", "Off: the fixed position in adverts", SEC_FEATURES, gps_enabled, applyGps),
  SW("Live share", "Your position, sent while you move", SEC_FEATURES, loc_share_enabled, applyShare),
#if FEAT_RX_POWERSAVE
  IDX("RX power save", "Off while repeating; Max misses nodes before v1.16", SEC_RX, rx_powersave, 3,
      optPowerSave, applyPowerSave),
#endif
  SW("Auto power", "Lowers power on good links", SEC_RX, tx_apc, applyAutoPower),
#if defined(LV_CONF_INCLUDE_SIMPLE)
  SW("Ask when plugged in", "Lend a computer the card?", SEC_CARD, usb_ask, nullptr),
#endif
};
static const int COUNT = (int)(sizeof(ALL) / sizeof(ALL[0]));

// The label on a small screen (ui-new: about ten characters beside an
// eight-character value); a setting not listed uses its own.
static const struct { uint16_t offset; const char* text; } SHORT_LABELS[] = {
  { NP_OFF(display_brightness), TRN("Bright") },      { NP_OFF(auto_off_secs), TRN("Auto off") },
  { NP_OFF(msg_wake), TRN("Msg wake") },              { NP_OFF(auto_lock), TRN("Auto lock") },
  { NP_OFF(msg_alert), TRN("Msg alert") },
  { NP_OFF(batt_display_mode), TRN("Batt disp") },    { NP_OFF(signal_show), TRN("Signal") },    { NP_OFF(low_batt_mv), TRN("Low batt") },
#if BATT_LEARN
  { NP_OFF(batt_learn), TRN("Learn batt") },
#endif
 
  { NP_OFF(gps_interval), TRN("GPS pwr") },           { NP_OFF(clock_12h), TRN("12h clock") },
  { NP_OFF(clock_hide_seconds), TRN("Seconds") },     { NP_OFF(gps_time_off), TRN("GPS time") },     { NP_OFF(units_imperial), TRN("Imperial") },
  { NP_OFF(dm_resend_count), TRN("Resend") },         { NP_OFF(contact_expiry_idx), TRN("Expire") },
  { NP_OFF(fav_sort), TRN("Favs top") },              { NP_OFF(ch_sort), TRN("Ch order") },
  { NP_OFF(quiet_hours), TRN("Quiet hrs") },          { NP_OFF(quiet_from), TRN(" from") },
  { NP_OFF(quiet_to), TRN(" until") },                { NP_OFF(notif_melody_dm), TRN("DM sound") },
  { NP_OFF(notif_melody_ch), TRN("Ch sound") },       { NP_OFF(notif_melody_ad), TRN("AD sound") },
  { NP_OFF(advert_sound_scope), TRN("AD scope") },
  { NP_OFF(manual_add_contacts), TRN("Auto-add") },   { NP_OFF(autoadd_max_hops), TRN(" up to") },
  { NP_OFF(advert_loc_policy), TRN("Advert pos") },   { NP_OFF(advert_loc_prec), TRN(" precision") },   { NP_OFF(telemetry_mode_base), TRN("Ask status") },
  { NP_OFF(telemetry_mode_loc), TRN("Ask loc") },     { NP_OFF(telemetry_mode_env), TRN("Ask sens") },
  { NP_OFF(path_hash_mode), TRN("Hash size") },       { NP_OFF(multi_acks), TRN("Double ACK") },
  { NP_OFF(cad_enabled), TRN("LBT (CAD)") },          { NP_OFF(interference_threshold), TRN("Interf.") },
  { NP_OFF(rx_boosted_gain), TRN("RX boost") },       { NP_OFF(rx_delay_base), TRN("RX delay") },
  { NP_OFF(airtime_factor), TRN("Airtime") },
};
static const char* shortLabel(const Setting& s) {
  if (s.bit) {   // the auto-add types share one field
    static const char* const B[] = { TRN("Replace old"), TRN(" companions"), TRN(" repeaters"), TRN(" rooms"), TRN(" sensors") };
    for (int i = 0; i < 5; i++) if (s.bit == (1 << i)) return i18n::tr(B[i]);
  }
  for (auto& l : SHORT_LABELS) if (l.offset == s.offset) return i18n::tr(l.text);
  return i18n::tr(s.label);
}
// A row's label and hint in the UI's language (the table holds the English).
static const char* label(const Setting& s) { return i18n::tr(s.label); }
static const char* hint(const Setting& s)  { return i18n::tr(s.hint); }
// The index of the setting over NodePrefs field `offset`; -1 if none.
static int indexOf(uint16_t offset) {
  for (int i = 0; i < COUNT; i++) if (ALL[i].offset == offset) return i;
  return -1;
}
#undef IDX
#undef SW
#undef MAP
#undef MAPB
#undef MAPF
#undef FLAGBIT
#undef COUNT_OF
#undef NP_SIZE
#undef NP_OFF

// A setting's offset is into the plain fields (NodePrefsFields: standard
// layout, so offsetof is defined there), not the whole NodePrefs, which has
// the serializer's vtable as well and puts the fields where its ABI likes.
static int32_t readRaw(const NodePrefs& p, const Setting& s) {
  const uint8_t* f = (const uint8_t*)static_cast<const NodePrefsFields*>(&p) + s.offset;
  if (s.bit) return (f[0] & s.bit) ? 1 : 0;
  if (s.size == FLOAT_X100) { float v; memcpy(&v, f, 4); return (int32_t)(v * 100 + (v < 0 ? -0.5f : 0.5f)); }
  bool sgn = false;   // a table with negative values is over a signed field
  for (uint8_t i = 0; s.values && i < s.count; i++) if (s.values[i] < 0) sgn = true;
  if (s.size == 2) { uint16_t v; memcpy(&v, f, 2); return sgn ? (int32_t)(int16_t)v : (int32_t)v; }
  if (s.size == 4) { uint32_t v; memcpy(&v, f, 4); return (int32_t)v; }
  return sgn ? (int32_t)(int8_t)f[0] : (int32_t)f[0];
}
static void writeRaw(NodePrefs& p, const Setting& s, int32_t v) {
  uint8_t* f = (uint8_t*)static_cast<NodePrefsFields*>(&p) + s.offset;
  if (s.bit) { f[0] = v ? (f[0] | s.bit) : (f[0] & ~s.bit); return; }
  if (s.size == FLOAT_X100) { float w = v / 100.0f; memcpy(f, &w, 4); return; }
  if (s.size == 2) { uint16_t w = (uint16_t)v; memcpy(f, &w, 2); }
  else if (s.size == 4) { uint32_t w = (uint32_t)v; memcpy(f, &w, 4); }
  else f[0] = (uint8_t)v;
}

// Where the field's value goes among the choices when it is none of the
// table's steps (any = 1): after the steps below it. -1: it is one of them,
// or the setting shows no other values.
static int extraAt(const NodePrefs& p, const Setting& s) {
  if (!s.values || !s.any) return -1;
  const int32_t raw = readRaw(p, s);
  int below = 0;
  for (uint8_t i = 0; i < s.count; i++) {
    if (s.values[i] == raw) return -1;
    if (s.values[i] < raw) below++;
  }
  return below;
}
// How many choices there are now: the steps, and the field's own value when
// it is none of them.
static uint8_t choices(const NodePrefs& p, const Setting& s) {
  if (s.size == LANG_LIST) { int k; i18n::languages(&k); return (uint8_t)k; }
  return (uint8_t)(s.count + (extraAt(p, s) >= 0 ? 1 : 0));
}
// Whether the row is offered now: Language once there is a language to pick.
static bool shown(const Setting& s) {
  if (s.size == LANG_LIST) { int k; i18n::languages(&k); return k > 1; }
  return true;
}
// Choice k as the step it is (an index into values), or CURRENT.
static uint8_t entry(const NodePrefs& p, const Setting& s, uint8_t k) {
  const int x = extraAt(p, s);
  if (x < 0 || k < x) return k;
  return k == x ? CURRENT : (uint8_t)(k - 1);
}
// Step i (an index into values) as a choice.
static uint8_t choiceOf(const NodePrefs& p, const Setting& s, uint8_t i) {
  const int x = extraAt(p, s);
  return (uint8_t)(x >= 0 && i >= x ? i + 1 : i);
}
// Choice k's label.
static const char* option(const NodePrefs& p, const Setting& s, uint8_t k, char* buf, int n) {
  const uint8_t e = entry(p, s, k);
  if (e == CURRENT) s_raw = readRaw(p, s);
  s.option(e, buf, n, p);
  return buf;
}

// The current choice. A value no step has is its own choice (any = 1), or
// reads as the nearest step (a fixed set, a list index out of range).
static uint8_t get(const NodePrefs& p, const Setting& s) {
  int32_t raw = readRaw(p, s);
  if (!s.values && s.count == 2 && !s.option) return raw != 0;   // a switch: any non-zero is on (advert_loc_policy 2 from the app)
  if (s.size == LANG_LIST) {   // one not on the device reads as English, as it shows
    int k;
    const i18n::Lang* const* L = i18n::languages(&k);
    for (int i = 0; i < k; i++) if (L[i]->id == raw) return (uint8_t)i;
    return 0;
  }
  if (!s.values) return raw >= 0 && raw < s.count ? (uint8_t)raw : 0;
  const int x = extraAt(p, s);
  if (x >= 0) return (uint8_t)x;
  uint8_t best = 0;
  int32_t best_d = INT32_MAX;
  for (uint8_t i = 0; i < s.count; i++) {
    int32_t d = s.values[i] > raw ? s.values[i] - raw : raw - s.values[i];
    if (d < best_d) { best_d = d; best = i; }
  }
  return choiceOf(p, s, best);
}
// Choice v; the field's own value, chosen, stays as it is.
static void set(NodePrefs& p, const Setting& s, uint8_t v) {
  if (v >= choices(p, s)) return;
  if (s.size == LANG_LIST) { writeRaw(p, s, i18n::languages(nullptr)[v]->id); return; }
  const uint8_t e = entry(p, s, v);
  if (e == CURRENT) return;
  writeRaw(p, s, s.values ? s.values[e] : e);
}
// The current value as text ("UTC+2", "3.4 V"); a switch as `on` / `off`.
static const char* text(const NodePrefs& p, const Setting& s, char* buf, int n,
                        const char* on = nullptr, const char* off = nullptr) {
  uint8_t v = get(p, s);
  if (s.option) option(p, s, v, buf, n);
  else textfit::copy(buf, n, v ? (on ? on : TR("On")) : (off ? off : TR("Off")));
  return buf;
}
// One step along the choices, wrapping; then the setting's side effect.
static void step(NodePrefs& p, const Setting& s, int dir, UiCore& core) {
  const uint8_t n = choices(p, s);
  set(p, s, (uint8_t)((get(p, s) + n + dir) % n));
  if (s.changed) s.changed(core);
}

}  // namespace settings
