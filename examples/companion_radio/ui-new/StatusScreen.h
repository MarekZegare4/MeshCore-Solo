#pragma once
#include "../TextFit.h"
#include <helpers/ui/DisplayDriver.h>
#include <helpers/Uptime.h>
#include <helpers/ui/UIScreen.h>
#include <Arduino.h>
#include <math.h>
#include "icons.h"
#include "InfoKit.h"
#include "PopupMenu.h"
#include "TabBar.h"
#include "../MyMesh.h"
#include "../ui-core/SiteQr.h"
#include "../ui-core/BattLog.h"
#include "../ui-core/SensorLog.h"
#include "QrView.h"
#include "../ui-core/Diagnostics.h"
#include "../ui-core/Battery.h"
#if ENV_INCLUDE_GPS == 1 && defined(GPS_SKYVIEW)
  #include "SkyView.h"
  #define STATUS_HAS_SKY 1
#elif ENV_INCLUDE_GPS == 1
  #include <helpers/sensors/GpsSky.h>   // the type only: no receiver data without GPS_SKYVIEW
#endif

extern MyMesh the_mesh;

// Home › Status (Enter on the Status page): what the device can tell about
// itself, one tab per subject. LEFT/RIGHT switches tabs, UP/DOWN scrolls a
// tab by whole blocks.
//   Radio  -- frequency, SF / BW / CR, TX power, the noise floor with its
//             last half hour, the last packet's signal.
//   GPS    -- on / off (Enter toggles), fix, satellites, position, altitude,
//             speed, precision, time to first fix.
//   Sky    -- the sky plot or the signal bars (SkyView.h); Enter swaps them.
//   Power  -- battery level, voltage, source, its trend.
//   Sensors -- the last day's temperature, pressure (and where it's going) and
//             humidity as lines, then the other readings.
//   Mesh   -- packet counts with a traffic line, nodes heard, contacts.
//             Hold Enter resets the counters.
//   System -- uptime, firmware, device, memory, queue, errors, a font card.
//             Enter shows your contact's QR code, then the Solo site's.
//   Colors -- a colour e-ink's test card (EINK_COLORS=4 builds only).
// Drawn with InfoKit.h.
class StatusScreen : public UIScreen {
public:
  enum Tab : uint8_t { TAB_RADIO, TAB_GPS, TAB_SKY, TAB_POWER, TAB_SENSORS, TAB_MESH, TAB_SYSTEM, TAB_COLORS, TAB_ALL };

private:
  UITask* _task;
  uint8_t _tabs[TAB_ALL];          // the tabs this board has, in order
  const char* _labels[TAB_ALL];
  uint8_t _count = 0;
  uint8_t _cur = 0;                // index into _tabs
  int  _scroll = 0;                // blocks scrolled off the top
  bool _more = false;              // the last frame cut blocks off at the bottom
  bool _signal = false;            // Sky: the bars instead of the plot
  // System: a QR code full screen -- your contact, then (Enter) the manual.
  enum : uint8_t { QR_NONE, QR_CONTACT, QR_MANUAL };
  uint8_t _qr = QR_NONE;
  PopupMenu _reset_menu;           // Mesh, Hold Enter -> confirm
  CayenneLPP _lpp;
  unsigned long _lpp_at = 0;

  // History lines (ui-core/StatusHistory.h), one sample a minute (32 min).
  // E-ink draws them as charts (chartBlock()) over a longer span: a sample
  // every 5 minutes, 8 hours. Its Radio chart also has the SNR of the last
  // 32 packets.
public:
  static const int HIST_N = Features::IS_EINK ? 96 : 32;
private:
  static constexpr const char* HIST_SPAN_EN = Features::IS_EINK ? TRN("8 h ago") : TRN("32 min");
  uicore::StatusHistory<HIST_N, Features::IS_EINK ? 300000UL : 60000UL> _hist;
  // The battery since boot, for Power's Trend and the time left (ui-core/BattLog.h).
  uicore::BattLog<64> _batt;
  uicore::SensorLog _env;          // the Sensors tab's lines (ui-core/SensorLog.h)

  // A chart as a block (e-ink): `title` with the value now on its line, the
  // chart under it.
  template <int N>
  void chartBlock(DisplayDriver& d, info::Flow& f, int rsv, const char* title, const char* now,
                  const info::History<N>& hs, int min_span, bool bars, const char* span,
                  info::ChartAxisFmt axis, int slots = 0) {
    const int lh = d.getLineHeight(), ch = 3 * lh;
    if (!f.place(d.lineStep() + info::chartH(d, ch) + 2)) return;
    info::valueRow(d, f.at, title, now, false, rsv, 1);
    info::chart(d, 1, f.at + d.lineStep(), d.width() - rsv - 3, ch, hs, min_span, bars, span, TR("now"), axis, slots);
  }

  // `label` marked with TRN(): the bar translates it as it draws, so a language
  // picked later shows at once.
  void addTab(uint8_t t, const char* label) { _tabs[_count] = t; _labels[_count] = label; _count++; }
  uint8_t tab() const { return _tabs[_cur]; }

public:
  static uint32_t totalRx() {
    uint32_t n = 0;
    for (uint8_t t = 0; t < 16; t++) n += the_mesh.getNumRecvByType(t);
    return n;
  }
  static uint32_t totalTx() {
    uint32_t n = 0;
    for (uint8_t t = 0; t < 16; t++) n += the_mesh.getNumSentByType(t);
    return n;
  }
private:

  int battMv() const { return _task->displayBattMilliVolts(); }
  int battPct(int mv) const {
    NodePrefs* p = the_mesh.getNodePrefs();
    return battery::percent(mv, p ? (int)p->low_batt_mv : 0);
  }
  bool imperial() const {
    NodePrefs* p = the_mesh.getNodePrefs();
    return p && p->units_imperial;
  }

  // One label/value row as a block.
  // A long value takes the line under its label (no cursor here to scroll it).
  void row(DisplayDriver& d, info::Flow& f, int reserve, const char* label, const char* value) {
    if (f.place(info::rowH(d, label, value, reserve))) info::rowWrapped(d, f.at, label, value, reserve);
  }
  void section(DisplayDriver& d, info::Flow& f, int reserve, const char* label) {
    if (f.place(d.lineStep())) info::section(d, f.at, label, reserve);
  }

  // ── tabs ──────────────────────────────────────────────────────────────
  void tabRadio(DisplayDriver& d, info::Flow& f, int rsv) {
    NodePrefs* p = the_mesh.getNodePrefs();
    char a[24], b[24];
    const int lh = d.getLineHeight();
    if (f.place(info::bigH(d) + 2)) {
      snprintf(a, sizeof(a), "%.3f", p ? p->freq : 0.0f);
      info::big(d, 1, f.at, a, TR("MHz"));
    }
    if (f.place(lh + 5)) {
      int x = 1;
      snprintf(a, sizeof(a), "SF%u", p ? (unsigned)p->sf : 0);      x = info::chip(d, x, f.at, a);
      snprintf(a, sizeof(a), "BW%g", p ? p->bw : 0.0f);              x = info::chip(d, x, f.at, a);
      snprintf(a, sizeof(a), "CR%u", p ? (unsigned)p->cr : 0);       info::chip(d, x, f.at, a);
    }
    snprintf(a, sizeof(a), "%d dBm", (int)radio_driver.getTxPower());
    row(d, f, rsv, TR("TX power"), a);
    // Bytes per repeater in a path we send (Settings > Radio > Advanced).
    const unsigned hb = p ? p->path_hash_mode + 1u : 1u;
    textfit::fmt(a, sizeof(a), TRP("%u byte", "%u bytes", hb), hb);
    row(d, f, rsv, TR("Path hash"), a);
    const int nf = (int)radio_driver.getNoiseFloor();
    if (nf) snprintf(a, sizeof(a), "%d dBm", nf); else strcpy(a, "-");
    if (Features::IS_EINK) {
      chartBlock(d, f, rsv, TR("Noise"), a, _hist.noise, 6, false, i18n::tr(HIST_SPAN_EN), info::axisPlain);
    } else if (f.place(d.lineStep())) {   // label, the last half hour, the value now
      info::valueRow(d, f.at, TR("Noise"), a, false, rsv, 1);
      const int x0 = 1 + d.getTextWidth(TR("Noise")) + 6;
      const int x1 = d.width() - rsv - 2 - d.getTextWidth(a) - 6;
      if (x1 - x0 > 12) info::spark(d, x0, f.at, x1 - x0, lh - 1, _hist.noise);
    }
    if (f.place(d.lineStep())) {
      const float snr = radio_driver.getLastSNR();
      snprintf(b, sizeof(b), "%d dBm", (int)radio_driver.getLastRSSI());
      info::valueRow(d, f.at, TR("Last RX"), b, false, rsv, 1);
      drawSignalBars(d, d.width() - rsv - 2 - d.getTextWidth(b) - 5, f.at, (int)(snr * 4));
    }
    snprintf(b, sizeof(b), "%.1f dB", radio_driver.getLastSNR());
    if (Features::IS_EINK) chartBlock(d, f, rsv, TR("SNR"), b, _hist.snr, 20, false, TR("32 pkts"), info::axisQuarterDb);
    else row(d, f, rsv, TR("Last SNR"), b);
    // The repeater behind the status bar's bars (#60), and how it was heard.
    char rs[24];
    const bool rpt = _task->core().signalRepeater(b, sizeof(b), rs, sizeof(rs), true);
    row(d, f, rsv, TR("Best rpt"), b);
    if (rpt) row(d, f, rsv, TR("Rpt SNR"), rs);
  }

#if ENV_INCLUDE_GPS == 1
  void tabGps(DisplayDriver& d, info::Flow& f, int rsv) {
    char a[24];
    const int lh = d.getLineHeight();
    const bool on = _task->getGPSState();
    if (f.place(d.lineStep())) {
      info::valueRow(d, f.at, TR("GPS"), nullptr, false, rsv, 1);
      info::toggle(d, d.width() - rsv - 2, f.at, on);
    }
    LocationProvider* loc = sensors.getLocationProvider();
#ifdef STATUS_HAS_SKY
    GpsSky* g = skyview::sky();
#else
    GpsSky* g = nullptr;
#endif
    if (!loc) { row(d, f, rsv, TR("Receiver"), TR("none")); return; }
    const bool fix = loc->isValid();
    const bool sleeping = sensors.isGpsDutySleeping();
    if (f.place(lh + 5)) {   // the fix as a chip, satellites used / in view
      const char* st = !on ? TR("OFF") : sleeping ? TR("SLEEP") : !fix ? TR("NO FIX") : (g && g->fix_mode == 2) ? TR("2D FIX") : TR("3D FIX");
      info::chip(d, 1, f.at, st, on && fix && !sleeping);
#ifdef STATUS_HAS_SKY
      if (g) textfit::fmt(a, sizeof(a), TR("%d/%d sats"), skyview::usedCount(*g), g->count);
      else
#endif
      textfit::fmt(a, sizeof(a), TR("%ld sats"), loc->satellitesCount());
      d.drawTextRightAlign(d.width() - rsv - 2, f.at + 1, a);
    }
    const long lat = fix ? loc->getLatitude() : lround(sensors.node_lat * 1000000.0);
    const long lon = fix ? loc->getLongitude() : lround(sensors.node_lon * 1000000.0);
    // The driver reports 999 deg before a first fix (0,0 in the simulator).
    const bool known = labs(lat) <= 90000000L && (lat || lon);
    if (known) snprintf(a, sizeof(a), "%.5f\xc2\xb0%c", labs(lat) / 1e6, lat < 0 ? 'S' : 'N'); else strcpy(a, "-");
    row(d, f, rsv, fix ? TR("Lat") : TR("Lat (last)"), a);
    if (known) snprintf(a, sizeof(a), "%.5f\xc2\xb0%c", labs(lon) / 1e6, lon < 0 ? 'W' : 'E'); else strcpy(a, "-");
    row(d, f, rsv, fix ? TR("Lon") : TR("Lon (last)"), a);
    if (fix || (sensors.node_lat != 0.0 || sensors.node_lon != 0.0)) {
      const double altitude = fix ? loc->getAltitude() / 1000.0 : sensors.node_altitude;
      telemetry::altText(altitude, imperial(), L1_INFO, a, sizeof(a));
      row(d, f, rsv, TR("Altitude"), a);
    }
    if (g && fix) {
      if (imperial()) snprintf(a, sizeof(a), "%.0f mph", g->speed_kmh * 0.621371f);
      else            snprintf(a, sizeof(a), "%.0f km/h", g->speed_kmh);
      row(d, f, rsv, TR("Speed"), a);
    }
    if (g) {
      if (g->hdop > 0 && g->hdop < 99) snprintf(a, sizeof(a), "%.1f", g->hdop); else strcpy(a, "-");
      row(d, f, rsv, TR("HDOP"), a);
      if (g->ttff_ms)       snprintf(a, sizeof(a), "%lu s", (unsigned long)(g->ttff_ms / 1000));
      else if (on && g->start_ms) {
        const unsigned long s = (millis() - g->start_ms) / 1000;
        if (!Features::IS_EINK) snprintf(a, sizeof(a), "%lu s", s);
        else if (s < 60)        textfit::copy(a, sizeof(a), TR("<1 min"));   // seconds would refresh the panel every second
        else                    textfit::fmt(a, sizeof(a), TR("%lu min"), s / 60);
      }
      else                  strcpy(a, "-");
      row(d, f, rsv, g->ttff_ms ? TR("First fix") : TR("Searching"), a);
    }
  }
#endif

  void tabPower(DisplayDriver& d, info::Flow& f, int rsv) {
    char a[24];
    const int mv = battMv();
    const int pct = mv > 0 ? battPct(mv) : 0;
    if (f.place(info::bigH(d) + 2)) {
      if (mv > 0) snprintf(a, sizeof(a), "%d", pct);
      else snprintf(a, sizeof(a), "--");
      const int w = info::big(d, 1, f.at, a, mv > 0 ? "%" : "");
      const int mx = 1 + w + 8, mh = d.getLineHeight() + 2;
      if (mv > 0) info::meter(d, mx, f.at + info::bigH(d) - mh - 1, d.width() - rsv - 2 - mx, mh, pct / 100.0f);
    }
    if (mv > 0) snprintf(a, sizeof(a), "%d.%02d V", mv / 1000, (mv % 1000) / 10);
    else snprintf(a, sizeof(a), "--");
    row(d, f, rsv, TR("Battery"), a);
    row(d, f, rsv, TR("Source"), board.isExternalPowered() ? TR("USB") : TR("Battery"));
    // The time left at the drain since unplugged (BattLog::estimate()).
    const NodePrefs* np = the_mesh.getNodePrefs();
    const auto est = _batt.estimate(np ? (int)np->low_batt_mv : 0);
    if (est.charging || board.isExternalPowered()) textfit::copy(a, sizeof(a), TR("charging"));
    else if (!est.ok) textfit::copy(a, sizeof(a), TR("after 30 min"));
    else if (!est.minutes_left) textfit::copy(a, sizeof(a), TR("no drain"));
    else { a[0] = '~'; uicore::spanText(est.minutes_left, a + 1, sizeof(a) - 1); }
    row(d, f, rsv, TR("Time left"), a);
    // Trend: since boot, the whole width.
    const int slots = _batt.mv.n;
    if (Features::IS_EINK) {
      char span[24];
      if (_batt.spanMinutes()) { char t[16]; uicore::spanText(_batt.spanMinutes(), t, sizeof(t)); textfit::fmt(span, sizeof(span), TR("%s ago"), t); }
      else textfit::copy(span, sizeof(span), TR("since boot"));
      if (f.place(d.lineStep() + info::chartH(d, 3 * d.getLineHeight()) + 2)) {
        info::valueRow(d, f.at, TR("Trend"), nullptr, false, rsv, 1);
        info::chart(d, 1, f.at + d.lineStep(), d.width() - rsv - 3, 3 * d.getLineHeight(), _batt.mv, 20, false,
                    span, TR("now"), info::axisVolts, slots);
      }
    } else if (f.place(d.lineStep())) {
      d.setCursor(1, f.at);
      d.print(TR("Trend"));
      const int x0 = 1 + d.getTextWidth(TR("Trend")) + 6;
      info::spark(d, x0, f.at, d.width() - rsv - 2 - x0, d.getLineHeight() - 1, _batt.mv, 20, slots);
    }
  }

  void readSensors() {
    _lpp.reset();
    { CardKBBusLock bus_lock; queryLocalSensors(sensors, board.getMCUTemperature(), _lpp); }   // shares the CardKB's bus
    _lpp_at = (millis() - 1) | 1;   // never 0, never ahead of millis()
  }

  // Every reading but the battery (Power) and the position (GPS): those with a
  // line of the last day first.
  void tabSensors(DisplayDriver& d, info::Flow& f, int rsv) {
    using Log = uicore::SensorLog;
    static const uint8_t TYPE[Log::SERIES] = { LPP_TEMPERATURE, LPP_BAROMETRIC_PRESSURE, LPP_RELATIVE_HUMIDITY };
    if (!_lpp_at || millis() - _lpp_at > 5000) readSensors();   // both passes (measure, draw) read one query
    char a[32];
    int rows = 0;
    for (int k = 0; k < Log::SERIES; k++) {
      LPPReader r(_lpp.getBuffer(), _lpp.getSize());
      uint8_t ch, type;
      bool first = true;
      while (r.readHeader(ch, type)) {
        if (type != TYPE[k]) { r.skipData(type); continue; }
        telemetry::lppText(r, type, imperial(), L1_INFO, a, sizeof(a));
        if (first) sensorLine(d, f, rsv, k, a);
        else row(d, f, rsv, i18n::tr(telemetry::typeName(type)), a);
        first = false;
        rows++;
      }
    }
    LPPReader r(_lpp.getBuffer(), _lpp.getSize());
    uint8_t ch, type;
    while (r.readHeader(ch, type)) {
      const char* name = type == LPP_VOLTAGE || type == LPP_GPS || type == TYPE[0] || type == TYPE[1] || type == TYPE[2]
                         ? nullptr : telemetry::typeName(type);
      if (!name) { r.skipData(type); continue; }
      telemetry::lppText(r, type, imperial(), L1_INFO, a, sizeof(a));
      row(d, f, rsv, i18n::tr(name), a);
      rows++;
    }
    if (!rows) row(d, f, rsv, TR("Sensors"), TR("none"));
  }

  // One reading with its last day: on e-ink a chart, else its range and a line
  // beside it; the pressure's trend under it.
  void sensorLine(DisplayDriver& d, info::Flow& f, int rsv, int s, const char* now) {
    using Log = uicore::SensorLog;
    static const uint8_t FIELD[Log::SERIES] = { telemetry::TEMP, telemetry::PRES, telemetry::HUM };
    static const info::ChartAxisFmt AXIS[Log::SERIES] = { info::axisTenths, info::axisTens, info::axisTens };
    const char* name = i18n::tr(telemetry::NAME[FIELD[s]]);
    const int n = _env.h[s].n;
    if (n < 2) {   // nothing to draw for the first quarter of an hour
      row(d, f, rsv, name, now);
    } else {
      uicore::History<Log::N> h;
      _env.copy(s, imperial(), h);
      int lo, hi;
      char a[12], b[12], range[28];
      _env.range(s, imperial(), lo, hi);
      Log::valueText(s, lo, a, sizeof(a));
      Log::valueText(s, hi, b, sizeof(b));
      snprintf(range, sizeof(range), "%s..%s", a, b);
      if (Features::IS_EINK) {
        char t[16], span[24];
        uicore::spanText(_env.spanMinutes(s), t, sizeof(t));
        textfit::fmt(span, sizeof(span), TR("%s ago"), t);
        chartBlock(d, f, rsv, name, now, h, Log::minSpan(s), false, span, AXIS[s], n);
        if (!info::chartAxisFits(d, d.width() - rsv - 3, 3 * d.getLineHeight())) row(d, f, rsv, TRC("chart", "Range"), range);
      } else {
        row(d, f, rsv, name, now);
        if (f.place(d.lineStep())) {
          d.setCursor(1, f.at);
          d.print(range);
          const int x0 = 1 + d.getTextWidth(range) + 6;
          info::spark(d, x0, f.at, d.width() - rsv - 2 - x0, d.getLineHeight() - 1, h, Log::minSpan(s), n);
        }
      }
    }
    if (s != Log::PRES) return;
    char t[40];
    _env.trendText(t, sizeof(t));
    row(d, f, rsv, TR("Trend"), t);
  }

  void tabMesh(DisplayDriver& d, info::Flow& f, int rsv) {
    char a[24];
    const int lh = d.getLineHeight();
    if (f.place(d.lineStep())) {
      snprintf(a, sizeof(a), "RX %lu", (unsigned long)totalRx());
      d.setCursor(1, f.at); d.print(a);
      snprintf(a, sizeof(a), "TX %lu", (unsigned long)totalTx());
      d.drawTextRightAlign(d.width() - rsv - 2, f.at, a);
    }
    if (Features::IS_EINK) {   // packets per 5 minutes, as bars
      const int ch = 3 * lh;
      if (f.place(info::chartH(d, ch) + 2))
        info::chart(d, 1, f.at, d.width() - rsv - 3, ch, _hist.traffic, 4, true, i18n::tr(HIST_SPAN_EN), TR("now"), info::axisPlain);
    } else if (f.place(lh + 6)) {
      info::spark(d, 1, f.at, d.width() - rsv - 3, lh + 3, _hist.traffic, 4);
    }

    static const uint8_t MSG[]    = { PAYLOAD_TYPE_TXT_MSG, PAYLOAD_TYPE_GRP_TXT };
    static const uint8_t ADVERT[] = { PAYLOAD_TYPE_ADVERT };
    static const uint8_t ROUTE[]  = { PAYLOAD_TYPE_ACK, PAYLOAD_TYPE_PATH, PAYLOAD_TYPE_TRACE };
    snprintf(a, sizeof(a), "%lu / %lu", (unsigned long)diag::sumByTypes(true, MSG, 2), (unsigned long)diag::sumByTypes(false, MSG, 2));
    row(d, f, rsv, TR("Messages"), a);
    snprintf(a, sizeof(a), "%lu / %lu", (unsigned long)diag::sumByTypes(true, ADVERT, 1), (unsigned long)diag::sumByTypes(false, ADVERT, 1));
    row(d, f, rsv, TR("Adverts"), a);
    snprintf(a, sizeof(a), "%lu / %lu", (unsigned long)diag::sumByTypes(true, ROUTE, 3), (unsigned long)diag::sumByTypes(false, ROUTE, 3));
    row(d, f, rsv, TR("Acks, paths"), a);
    textfit::fmt(a, sizeof(a), TR("%lu"), (unsigned long)the_mesh.getNumForwarded());
    row(d, f, rsv, TR("Forwarded"), a);
    snprintf(a, sizeof(a), "%d", heardLastHour());
    row(d, f, rsv, TR("Heard in 1 h"), a);
    snprintf(a, sizeof(a), "%d", the_mesh.getNumContacts());
    row(d, f, rsv, TR("Contacts"), a);
  }

  void tabSystem(DisplayDriver& d, info::Flow& f, int rsv) {
    char a[32];
    uint32_t up = (uint32_t)(uptimeMillis() / 1000);
    unsigned long dd = up / 86400, h = (up % 86400) / 3600, m = (up % 3600) / 60;
    if (dd) textfit::fmt(a, sizeof(a), TR("%lud %luh %lum"), dd, h, m);
    else    textfit::fmt(a, sizeof(a), TR("%luh %lum"), h, m);
    row(d, f, rsv, TR("Uptime"), a);
    lettering::soloVersion(a, sizeof(a));
    row(d, f, rsv, TR("Firmware"), a);
    row(d, f, rsv, TR("Built"), FIRMWARE_BUILD_DATE);
    row(d, f, rsv, TR("Device"), board.getManufacturerName());
    row(d, f, rsv, TR("QR codes"), _task->oneButtonUi() ? TR("Hold: you, manual") : TR("Enter: you, manual"));
    uint32_t heap_free, heap_total;
    DeviceDiag::getHeapStats(heap_free, heap_total);
    if (heap_total) textfit::fmt(a, sizeof(a), TR("%lu of %lu KB"), (unsigned long)(heap_free / 1024), (unsigned long)(heap_total / 1024));
    else            strcpy(a, "-");
    row(d, f, rsv, TR("Free heap"), a);
    snprintf(a, sizeof(a), "%lu B", (unsigned long)DeviceDiag::getStackFreeBytes());
    row(d, f, rsv, TR("Free stack"), a);
    snprintf(a, sizeof(a), "%d", the_mesh.getPoolFreeCount());
    row(d, f, rsv, TR("Packet pool"), a);
    snprintf(a, sizeof(a), "%d", the_mesh.getOutboundQueueLen());
    row(d, f, rsv, TR("Send queue"), a);
    const uint16_t err = the_mesh.getErrFlags();
    if (!err) textfit::copy(a, sizeof(a), TR("none"));
    else snprintf(a, sizeof(a), "%s%s%s", (err & ERR_EVENT_FULL) ? "full " : "",
                  (err & ERR_EVENT_CAD_TIMEOUT) ? "CAD " : "", (err & ERR_EVENT_STARTRX_TIMEOUT) ? "RX" : "");
    row(d, f, rsv, TR("Errors"), a);
    section(d, f, rsv, TR("Font"));
    diag::Line lines[diag::MAX_LINES];
    const int n = diag::fontLines(lines);
    for (int i = 0; i < n; i++)
      if (f.place(d.lineStep())) d.drawTextEllipsized(1, f.at, d.width() - rsv - 3, lines[i]);
  }

  // Your contact, or the site's manual.
  void renderQr(DisplayDriver& d) {
    const char* const MANUAL[] = { TR("Solo manual"), siteqr::URL, nullptr };
    const char* const MANUAL_NARROW[] = { TR("Scan for"), TR("the Solo"), TR("manual") };
    if (_qr == QR_CONTACT) {
      qrview::renderLink(d, TR("Scan to add"), the_mesh.getNodeName());
    } else {
      qrview::render(d, siteqr::N, siteqr::dark, MANUAL, MANUAL_NARROW);
    }
  }

#if defined(EINK_COLORS) && EINK_COLORS == 4
  // Colors (a black / white / yellow / red e-ink): a test card, one row an
  // ink. The left half filled with it and named in an ink that reads on it;
  // then "Aa" in it on white, and on black.
  void renderColors(DisplayDriver& d, int top) {
    // Black and white as the UI's own ink and paper (the sim's canvas has
    // other values for them); red and yellow as GxEPD2 names them.
    const ColorVal K = UIColor::primary_txt, W = UIColor::window_bkg;
    const struct { ColorVal ink, on; const char* name; } INK[] = {
      { K, W, TRN("Black") },       { W, K, TRN("White") },
      { 0xF800, W, TRN("Red") },    { 0xFFE0, K, TRN("Yellow") },
    };
    const int n = 4, lh = d.getLineHeight(), w = d.width(), h = d.height() - top;
    const int half = w / 2, q = w / 4;
    for (int i = 0; i < n; i++) {
      const int y = top + i * h / n, rh = top + (i + 1) * h / n - y, ty = y + (rh - lh) / 2;
      d.setColor(INK[i].ink);
      d.fillRect(0, y, half, rh);
      d.setColor(INK[i].on);
      d.drawTextCentered(half / 2, ty, i18n::tr(INK[i].name));
      // On white (white on white: the cell's outline), then on black.
      d.setColor(K);
      if (INK[i].ink == W) d.drawRect(half + 2, y + 1, q - 4, rh - 2);
      d.fillRect(half + q, y, w - half - q, rh);
      d.setColor(INK[i].ink);
      if (INK[i].ink != W) d.drawTextCentered(half + q / 2, ty, "Aa");
      if (INK[i].ink != K) d.drawTextCentered(half + q + (w - half - q) / 2, ty, "Aa");
    }
    d.setColor(UIColor::primary_txt);
  }
#endif

  // All of a tab's blocks, drawn (or, through a measuring Flow, only counted).
  void layout(DisplayDriver& d, info::Flow& f, int rsv) {
    switch (tab()) {
      case TAB_RADIO:  tabRadio(d, f, rsv);  break;
#if ENV_INCLUDE_GPS == 1
      case TAB_GPS:    tabGps(d, f, rsv);    break;
#endif
      case TAB_POWER:  tabPower(d, f, rsv);  break;
      case TAB_SENSORS: tabSensors(d, f, rsv); break;
      case TAB_MESH:   tabMesh(d, f, rsv);   break;
      case TAB_SYSTEM: tabSystem(d, f, rsv); break;
      default: break;
    }
  }

public:
  StatusScreen(UITask* task) : _task(task), _lpp(160) {
    addTab(TAB_RADIO, TRN("Radio"));
#if ENV_INCLUDE_GPS == 1
    addTab(TAB_GPS, TRN("GPS"));
#endif
#ifdef STATUS_HAS_SKY
    addTab(TAB_SKY, TRN("Sky"));
#endif
    addTab(TAB_POWER, TRN("Power"));
    addTab(TAB_SENSORS, TRN("Sensors"));
    addTab(TAB_MESH, TRN("Mesh"));
    addTab(TAB_SYSTEM, TRN("System"));
#if defined(EINK_COLORS) && EINK_COLORS == 4
    addTab(TAB_COLORS, TRN("Colors"));
#endif
  }

  // Open on a given tab (Status page: Radio; the GPS shortcuts: GPS / Sky).
  void showTab(uint8_t t) {
    _qr = QR_NONE;
    for (uint8_t i = 0; i < _count; i++) if (_tabs[i] == t) { _cur = i; _scroll = 0; }
  }
  // GPS stays awake while its live tabs are on screen.
  bool wantsLiveGps() const { return tab() == TAB_GPS || tab() == TAB_SKY; }

  // Called from the UI loop on every pass; the history keeps its own pace --
  // and nothing is read (the SNR is an SPI read on the radio) unless a sample
  // is due or a packet came in.
  void sample() {
    const unsigned long now = millis();
    const uint32_t rx = totalRx();
    const int mv = _task->battSettled() ? _task->getBattMilliVolts() : 0;
    const bool hist = _hist.due(now, rx, mv > 0), batt = mv > 0 && _batt.due(now);
    if (hist) _hist.tick(now, (int)radio_driver.getNoiseFloor(), mv, rx, radio_driver.getLastSNR());
    if (batt) _batt.tick(now, mv, board.isExternalPowered());
    if (_env.due(now)) {
      float t, p, h;
      readSensors();
      weatherReadings(_lpp, t, p, h);
      _env.tick(now, t, p, h);
    }
  }

  const info::History<HIST_N>& battHistory() const { return _hist.batt; }
  const info::History<HIST_N>& noiseHistory() const { return _hist.noise; }
  const info::History<HIST_N>& trafficHistory() const { return _hist.traffic; }

  // Contacts heard from in the last hour (cached for 10 s: it walks them all).
  static int heardLastHour() {
    static unsigned long at = 0;
    static int n = 0;
    if (at && millis() - at < 10000) return n;
    at = (millis() - 1) | 1;   // never 0, never ahead of millis()
    n = 0;
    const uint32_t now = rtc_clock.getCurrentTime();
    const int nc = the_mesh.getNumContacts();
    for (int i = 0; i < nc; i++) {
      ContactInfo ci;
      if (!the_mesh.getContactByIdx(i + MAX_ANON_CONTACTS, ci)) continue;
      if (ci.lastmod && ci.lastmod + 3600 >= now) n++;
    }
    return n;
  }

  int render(DisplayDriver& display) override {
    display.setTextSize(1);
    display.setColor(UIColor::primary_txt);
    if (_qr) { renderQr(display); return 1000; }
    tabbar::draw(display, _labels, _count, _cur);
    const int top = display.listStart(), bottom = display.height();
    int next = 1000;

#ifdef STATUS_HAS_SKY
    if (tab() == TAB_SKY) {
      next = skyview::render(display, top, _signal, _task->getGPSState());
    } else
#endif
#if defined(EINK_COLORS) && EINK_COLORS == 4
    if (tab() == TAB_COLORS) {
      renderColors(display, top);
      next = 60000;
    } else
#endif
    {
      // Measure first, so a tab taller than the screen gets its scroll column.
      info::Flow m = info::Flow::measure();
      layout(display, m, 0);
      const long view = bottom - top;
      const int rsv = m.total_px > view ? scrollIndicatorColWidth(display) : 0;
      info::Flow f(top, bottom, _scroll);
      layout(display, f, rsv);
      _more = f.more;
      if (rsv) drawScrollIndicatorPx(display, top, view, f.total_px, view, f.skipped_px);
    }

    display.setColor(UIColor::primary_txt);
    if (_reset_menu.active) { _reset_menu.render(display); return 50; }
    return next;
  }

  // One button: a click scrolls the tab, then on to the next tab.
  char stepKey() override { return _reset_menu.active || _qr || _more ? KEY_DOWN : KEY_RIGHT; }
  char stepBackKey() override { return _reset_menu.active || _qr || _scroll > 0 ? KEY_UP : KEY_LEFT; }

  bool handleInput(char c) override {
    if (_reset_menu.active) {
      auto res = _reset_menu.handleInput(c);
      if (res == PopupMenu::SELECTED && _reset_menu.selectedIndex() == 0) {
        diag::resetCounters();
        _hist.countersReset();
      }
      return true;
    }
    if (_qr) {   // Enter: the other code; anything else closes
      _qr = c == KEY_ENTER && _qr == QR_CONTACT ? QR_MANUAL : c == KEY_ENTER && _qr == QR_MANUAL ? QR_CONTACT : QR_NONE;
      return true;
    }
    if (keyIsPrev(c)) { tabbar::turn(_task->getDisplay(), _labels, _cur, -1); _cur = (_cur + _count - 1) % _count; _scroll = 0; return true; }
    if (keyIsNext(c)) { tabbar::turn(_task->getDisplay(), _labels, _cur, +1); _cur = (_cur + 1) % _count;          _scroll = 0; return true; }
    if (c == KEY_UP)   { if (_scroll > 0) _scroll--; return true; }
    if (c == KEY_DOWN) { if (_more) _scroll++; return true; }
#if ENV_INCLUDE_GPS == 1
    if (c == KEY_ENTER && tab() == TAB_GPS) { _task->toggleGPS(); return true; }
#endif
    if (c == KEY_ENTER && tab() == TAB_SKY) { _signal = !_signal; return true; }
    if (c == KEY_ENTER && tab() == TAB_SYSTEM) {
      _qr = linkqr::contact() ? QR_CONTACT : QR_MANUAL;
      return true;
    }
    if (c == KEY_CONTEXT_MENU && tab() == TAB_MESH) {
      _reset_menu.beginConfirm(TR("Reset counters?"), TR("Reset"));
      return true;
    }
    if (c == KEY_CANCEL) { _task->gotoHomeScreen(); return true; }
    return false;
  }
};
