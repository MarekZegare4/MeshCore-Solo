#pragma once
#include "../TextFit.h"
// Home > Diagnostics -- ui-new's Home > Status. Tabs Live / History /
// System / Font / Noise; the rows come from ui-core/Diagnostics.h. Live
// refreshes every second and its header button resets the counters (after a
// confirm). History charts the last 8 hours (ui-core/StatusHistory.h, as on
// e-ink): the battery, the noise floor, the SNR of the last packets, traffic;
// the sensors' last day (ui-core/SensorLog.h: temperature, pressure, humidity);
// and PSRAM since boot (what LVGL, the tiles and the big buffers live in:
// a slow leak or fragmentation shows there long before "Out of memory").
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp after DeviceScreen.h.

#ifndef SIM_PLATFORM
extern RADIO_CLASS radio;   // the variant's target.cpp (the noise sweep retunes it)
#endif

namespace diagview {

enum : uint8_t { TAB_LIVE, TAB_HISTORY, TAB_SYSTEM, TAB_FONT, TAB_NOISE, TAB_COUNT };
static uint8_t s_tab = TAB_LIVE;   // kept across visits
static lv_obj_t* s_list = nullptr;
static const int EXTRA = 9;   // GPS, power, last reset, last crash (L2 only), PSRAM x3, best repeater x2
// A Live row's value labels: `in` / `out` for a packet count ("12/3" from
// ui-core), else `val` alone.
struct LiveVal { lv_obj_t* val; lv_obj_t* in; lv_obj_t* out; };
static LiveVal s_vals[diag::MAX_ROWS + EXTRA];
static int s_rows = 0;

// The history, a sample every 5 minutes from boot (UITask::sampleHistory()).
static PSRAM_BSS uicore::StatusHistory<96, 300000UL> s_hist;
static uint32_t s_hist_shown = 0;   // the history's version the charts show
// The battery since boot (ui-core/BattLog.h): the Battery chart, the whole
// time in 64..128 samples, and the time left at the drain on battery.
static PSRAM_BSS uicore::BattLog<chart::MAX> s_batt;
static uint32_t s_batt_shown = 0;
static lv_obj_t* s_batt_est = nullptr;   // "About 8 h left (5.0 %/h)"
static char s_batt_under[4][12];         // the span along the bottom, as it grows
// PSRAM since boot, halved like the battery log: free and the largest free
// block, in KB. Read through lv_mem_monitor(): on the L2 LVGL's heap is
// PSRAM's (lv_mem_psram.h); in the sim, LVGL's own pool.
struct MemLog {
  static const int N = chart::MAX;
  uicore::History<N> free_kb, big_kb;
  unsigned long interval_ms = 60000UL;
  uint32_t version = 0;
  uint32_t low_kb = 0;   // the heap's lowest free since boot
  bool due(unsigned long now) const { return !_next || (long)(now - _next) >= 0; }
  void tick(unsigned long now) {
    lv_mem_monitor_t m;
    lv_mem_monitor(&m);
    low_kb = (m.total_size - m.max_used) / 1024;
    crashlog::memSample(m.free_biggest_size, m.total_size - m.max_used);
    if (free_kb.n == N) compact();
    free_kb.push(clampKb(m.free_size));
    big_kb.push(clampKb(m.free_biggest_size));
    _next = now + interval_ms;
    version++;
  }
  uint32_t spanMinutes() const { return free_kb.n > 1 ? (uint32_t)(free_kb.n - 1) * (interval_ms / 60000UL) : 0; }
  uint32_t agoMinutes(int i) const { return (uint32_t)(free_kb.n - 1 - i) * (interval_ms / 60000UL); }
private:
  unsigned long _next = 0;
  static int16_t clampKb(size_t b) { b /= 1024; return (int16_t)(b > 32767 ? 32767 : b); }
  void compact() {   // neighbours averaged in pairs, the interval doubled (BattLog's way)
    int16_t f[N / 2], g[N / 2];
    for (int i = 0; i < N / 2; i++) {
      f[i] = (int16_t)((free_kb.at(2 * i) + free_kb.at(2 * i + 1)) / 2);
      g[i] = (int16_t)((big_kb.at(2 * i) + big_kb.at(2 * i + 1)) / 2);
    }
    free_kb.n = free_kb.head = big_kb.n = big_kb.head = 0;
    for (int i = 0; i < N / 2; i++) { free_kb.push(f[i]); big_kb.push(g[i]); }
    interval_ms *= 2;
  }
};
static PSRAM_BSS MemLog s_mem;
static uint32_t s_mem_shown = 0;
static lv_obj_t* s_mem_note = nullptr;   // "Largest block 1980 KB, lowest free 2900 KB"
static char s_mem_under[4][12];

// The sensors' last day: a chart for each one there is.
static PSRAM_BSS uicore::SensorLog s_env;
static uint32_t s_env_shown = 0;
static uint8_t  s_env_cards = 0;         // SensorLog::present() as the cards were built
static bool     s_env_first = false;     // open History at them (the home page's Sensors popup)
static lv_obj_t* s_env_trend = nullptr;  // "Trend over 3 h: falling, -2.4 hPa"
static char s_env_under[uicore::SensorLog::SERIES][4][12];

enum { CH_ENV = 5, CHARTS = CH_ENV + uicore::SensorLog::SERIES };
static lv_obj_t* s_ch_obj[CHARTS];       // History's charts and their values now
static lv_obj_t* s_ch_now[CHARTS];

static uint32_t totalRecv() {
  uint32_t n = 0;
  for (uint8_t t = 0; t < 16; t++) n += the_mesh.getNumRecvByType(t);
  return n;
}

// One chart's samples as drawn: a copy, so the draw callback needn't know
// which ring (of which size) they came from. What the axis and the pill
// say is set once (setupCharts()).
static PSRAM_BSS chart::Chart s_charts[CHARTS];
template <int N>
static void chartOf(int k, const uicore::History<N>& h) {
  chart::Chart& c = s_charts[k];
  c.n = h.n; c.cap = N;
  for (int i = 0; i < h.n; i++) c.v[i] = h.at(i);
}

// Under a chart as wide as it goes back: its span in quarters, then "now".
static void spanUnder(chart::Chart& c, uint32_t span, char (*text)[12]) {
  for (int j = 0; j < 4; j++) {
    uicore::spanText(span * (4 - j) / 4, text[j], sizeof(text[j]));
    c.under[j] = span ? text[j] : nullptr;
  }
  c.under[4] = TR("now");
}

// The battery log as the chart: as wide as it goes back (since boot).
static void battChart() {
  chart::Chart& c = s_charts[0];
  c.n = s_batt.mv.n; c.cap = c.n > 1 ? c.n : 2;
  for (int i = 0; i < c.n; i++) c.v[i] = s_batt.mv.at(i);
  spanUnder(c, s_batt.spanMinutes(), s_batt_under);
}

// PSRAM free since boot, as wide as it goes back (battChart()'s way).
static void memChart() {
  chart::Chart& c = s_charts[4];
  c.n = s_mem.free_kb.n; c.cap = c.n > 1 ? c.n : 2;
  for (int i = 0; i < c.n; i++) c.v[i] = s_mem.free_kb.at(i);
  spanUnder(c, s_mem.spanMinutes(), s_mem_under);
}

// The last day of sensor series e, in the units shown.
static bool imperial() { const NodePrefs* p = the_mesh.getNodePrefs(); return p && p->units_imperial; }
static void envChart(int e) {
  chart::Chart& c = s_charts[CH_ENV + e];
  c.n = s_env.h[e].n; c.cap = c.n > 1 ? c.n : 2;
  for (int i = 0; i < c.n; i++) c.v[i] = (int16_t)s_env.shown(e, i, imperial());
  spanUnder(c, s_env.spanMinutes(e), s_env_under[e]);
}
static void envValue(int e, int v, char* o, size_t n) {
  char t[12];
  uicore::SensorLog::valueText(e, v, t, sizeof(t));
  snprintf(o, n, e == uicore::SensorLog::HUM ? "%s%s" : "%s %s", t, uicore::SensorLog::unit(e, imperial()));
}

// A sample's age: the charts sample every 5 minutes, SNR every packet.
static void whenAgo(const chart::Chart& c, int i, char* out, size_t n) {
  chart::ago((uint32_t)(c.n - 1 - i) * (s_hist.INTERVAL_MS / 60000UL), out, n);
}
static void setupCharts() {
  using chart::Chart;
  static const char* const HOURS[5] = { "8 h", "6 h", "4 h", "2 h", TRN("now") };
  for (int k = 0; k < CHARTS; k++) {
    Chart& c = s_charts[k];
    c.where = whenAgo;
    for (int j = 0; j < 5; j++) c.under[j] = i18n::tr(HOURS[j]);
  }
  Chart& b = s_charts[0];   // mV, in steps of 10 mV and up; since boot (battChart())
  b.min_span = 100; b.unit = 10;
  b.where = [](const Chart& c, int i, char* o, size_t n) { (void)c; chart::ago(s_batt.agoMinutes(i), o, n); };
  b.axis = [](int v, int step, char* o, size_t n) {
    if (step % 100 == 0) snprintf(o, n, "%d.%d V", v / 1000, v % 1000 / 100);
    else snprintf(o, n, "%d.%02d", v / 1000, v % 1000 / 10);
  };
  b.value = [](const Chart& c, int i, char* o, size_t n) { snprintf(o, n, "%.2f V", c.v[i] / 1000.0f); };
  Chart& f = s_charts[1];   // dBm
  f.min_span = 6;
  f.axis = [](int v, int, char* o, size_t n) { snprintf(o, n, "%d", v); };
  f.value = [](const Chart& c, int i, char* o, size_t n) { snprintf(o, n, "%d dBm", c.v[i]); };
  Chart& r = s_charts[2];   // dB x4, a sample a packet
  r.min_span = 20; r.unit = 4;
  r.axis = [](int v, int, char* o, size_t n) { snprintf(o, n, "%d", v / 4); };
  r.value = [](const Chart& c, int i, char* o, size_t n) { snprintf(o, n, "%.1f dB", c.v[i] / 4.0f); };
  r.where = [](const Chart& c, int i, char* o, size_t n) {
    const int k = c.n - 1 - i;
    if (!k) textfit::copy(o, n, TR("last packet")); else textfit::fmt(o, n, TRP("%d packet back", "%d packets back", k), k);
  };
  static const char* const PKTS[3] = { TRN("32 back"), "16", TRN("last") };
  for (int j = 0; j < 5; j++) r.under[j] = j < 3 ? i18n::tr(PKTS[j]) : nullptr;
  Chart& t = s_charts[3];   // packets per interval
  t.bars = true; t.min_span = 4;
  t.axis = [](int v, int, char* o, size_t n) { snprintf(o, n, "%d", v); };
  t.value = [](const Chart& c, int i, char* o, size_t n) { textfit::fmt(o, n, TRP("%d packet", "%d packets", c.v[i]), c.v[i]); };
  Chart& m = s_charts[4];   // KB free; since boot (memChart())
  m.min_span = 100; m.unit = 10;
  m.where = [](const Chart& c, int i, char* o, size_t n) { (void)c; chart::ago(s_mem.agoMinutes(i), o, n); };
  m.axis = [](int v, int, char* o, size_t n) { snprintf(o, n, "%d", v); };
  m.value = [](const Chart& c, int i, char* o, size_t n) { textfit::fmt(o, n, TR("%d KB, block %d"), c.v[i], s_mem.big_kb.at(i)); };
  for (int e = 0; e < uicore::SensorLog::SERIES; e++) {   // x10
    Chart& w = s_charts[CH_ENV + e];
    w.min_span = uicore::SensorLog::minSpan(e);
    w.unit = e == uicore::SensorLog::TEMP ? 1 : 10;
    w.axis = [](int v, int step, char* o, size_t n) { snprintf(o, n, "%.*f", step % 10 ? 1 : 0, v / 10.0f); };
    w.value = [](const Chart& c, int i, char* o, size_t n) { envValue((int)(&c - s_charts) - CH_ENV, c.v[i], o, n); };
    w.where = [](const Chart& c, int i, char* o, size_t n) { chart::ago((uint32_t)(c.n - 1 - i) * uicore::SensorLog::STEP_MIN, o, n); };
  }
}

// A chart card: the title and the value now over the chart.
static void chartCard(lv_obj_t* parent, int k, const char* title) {
  lv_obj_t* card = infoCard(parent);
  lv_obj_set_style_pad_ver(card, 6, 0);
  lv_obj_set_style_pad_row(card, 4, 0);
  lv_obj_t* r = lv_obj_create(card);
  lv_obj_remove_style_all(r);
  fillWidth(r);
  lv_obj_set_height(r, LV_SIZE_CONTENT);
  lv_obj_align(label(r, title, THEME_FONT_SMALL, theme::TEXT_MUTED), LV_ALIGN_LEFT_MID, 0, 0);
  s_ch_now[k] = label(r, "", THEME_FONT_BODY, theme::TEXT);
  lv_obj_align(s_ch_now[k], LV_ALIGN_RIGHT_MID, 0, 0);
  const bool note = k == 0 || k == CH_ENV + uicore::SensorLog::PRES || k == 4;
  s_ch_obj[k] = chart::create(card, s_charts[k], underTabs() - 45 - (note ? lv_font_get_line_height(THEME_FONT_SMALL) + 4 : 0));   // a card a screenful
  if (k == 0) s_batt_est = label(card, "", THEME_FONT_SMALL, theme::TEXT_MUTED);
  if (k == CH_ENV + uicore::SensorLog::PRES) s_env_trend = label(card, "", THEME_FONT_SMALL, theme::TEXT_MUTED);
  if (k == 4) s_mem_note = label(card, "", THEME_FONT_SMALL, theme::TEXT_MUTED);
}

static void extraRow(diag::Row* rows, int& n, const char* lbl, const char* fmt, ...) {
  rows[n].label = lbl;
  va_list ap; va_start(ap, fmt);
  vsnprintf(rows[n].value, sizeof(rows[n].value), fmt, ap);
  va_end(ap);
  n++;
}

// ui-core's live rows plus the receiver's state and why the device last
// started -- what to look at when GPS gets no fix or the device restarted.
static int allRows(diag::Row* rows, bool gps_on, const UiCore& core) {
  int n = diag::liveRows(rows);
  char rn[20], rs[20];
  if (!core.signalRepeater(rn, sizeof(rn), rs, sizeof(rs))) strcpy(rs, "-");   // the same rows either way
  extraRow(rows, n, "Best rpt", "%s", rn);
  extraRow(rows, n, "Best rpt SNR", "%s", rs);
#ifdef ESP32
  static uint32_t s_chars = 0, s_moved_ms = 0;
  uint32_t c = gps.rxChars();
  if (c != s_chars) { s_chars = c; s_moved_ms = millis(); }
  bool data = c > 0 && millis() - s_moved_ms < 3000;
  if (!gps_on) extraRow(rows, n, "GPS", "%s", TR("off"));
  else if (!data) extraRow(rows, n, "GPS", TR("no data (%lu B)"), (unsigned long)c);
  else extraRow(rows, n, "GPS", TR("%s, %ld sats"), gps.isValid() ? TR("fix") : TR("no fix"), gps.satellitesCount());
  extraRow(rows, n, "Power", "%s", !board.isExternalPowered() ? TR("battery") : !board.hasChargerState() ? "USB" : board.isChargerActive() ? TR("USB, charging") : TR("USB, charged"));
#else
  (void)gps_on;
#endif
  extraRow(rows, n, "Last start", "%s", i18n::tr(lvport::resetReason()));
  char crash[32];
  if (lvport::crashSummary(crash, sizeof(crash))) extraRow(rows, n, "Last crash", "%s", crash);
  lv_mem_monitor_t m;   // walks the heap: once a second, only while Live is shown
  lv_mem_monitor(&m);
  extraRow(rows, n, "PSRAM free", TR("%lu of %lu KB"), (unsigned long)(m.free_size / 1024), (unsigned long)(m.total_size / 1024));
  extraRow(rows, n, "PSRAM block", "%lu KB", (unsigned long)(m.free_biggest_size / 1024));
  extraRow(rows, n, "PSRAM lowest", "%lu KB", (unsigned long)((m.total_size - m.max_used) / 1024));
  return n;
}

// ui-core's labels are cut for a 128 px OLED; here each gets a section and a
// full name. Packet rows are "received/sent" pairs, shown in two columns.
enum : uint8_t { SEC_DEVICE, SEC_PACKETS, SEC_RADIO, SEC_MEMORY, SEC_COUNT };
static const char* const SEC_TITLE[SEC_COUNT] = { TRN("DEVICE"), TRN("PACKETS"), TRN("RADIO"), TRN("MEMORY") };
struct Name { const char* core; uint8_t sec; const char* text; bool pair; };
static const Name NAMES[] = {
  { "Uptime", SEC_DEVICE, TRN("Uptime"), false },          { "Last start", SEC_DEVICE, TRN("Last start"), false },
  { "Last crash", SEC_DEVICE, TRN("Last crash"), false },  { "Power", SEC_DEVICE, TRN("Power"), false },
  { "GPS", SEC_DEVICE, TRN("GPS"), false },
  { "Total rx/tx", SEC_PACKETS, TRN("All"), true },         { "Msg", SEC_PACKETS, TRN("Messages"), true },
  { "Advert", SEC_PACKETS, TRN("Adverts"), true },          { "Ack/Path", SEC_PACKETS, TRN("Acks & paths"), true },
  { "Other", SEC_PACKETS, TRN("Other"), true },             { "Forwarded", SEC_PACKETS, TRN("Forwarded"), false },
  { "Noise floor", SEC_RADIO, TRN("Noise floor"), false },  { "RSSI/SNR", SEC_RADIO, TRN("Last packet"), false },
  { "Queue", SEC_RADIO, TRN("Send queue"), false },         { "Errors", SEC_RADIO, TRN("Errors"), false },
  { "RXPS wd s/h", SEC_RADIO, TRN("RX watchdog soft / hard"), false },
  { "Best rpt", SEC_RADIO, TRN("Best repeater (30 min)"), false }, { "Best rpt SNR", SEC_RADIO, TRN("Its SNR"), false },
  { "Heap free", SEC_MEMORY, TRN("Heap free"), false },     { "Stack free", SEC_MEMORY, TRN("UI stack free (lowest)"), false },
  { "Pool free", SEC_MEMORY, TRN("Packet pool free"), false },
  { "PSRAM free", SEC_MEMORY, TRN("PSRAM free"), false },  { "PSRAM block", SEC_MEMORY, TRN("PSRAM largest free block"), false },
  { "PSRAM lowest", SEC_MEMORY, TRN("PSRAM lowest free"), false },
};
static const Name* nameOf(const char* core) {
  for (const Name& n : NAMES) if (!strcmp(n.core, core)) return &n;
  return nullptr;
}

// A value as shown: "-60/40.0" -> "-60 dBm, SNR 40.0"; "12/456KB" -> "12 of 456 KB".
static void showValue(const char* core, const char* v, char* out, size_t n) {
  const char* slash = strchr(v, '/');
  if (!strcmp(core, "RSSI/SNR") && slash) snprintf(out, n, "%.*s dBm, SNR %s", (int)(slash - v), v, slash + 1);
  else if (!strcmp(core, "Heap free") && slash) textfit::fmt(out, n, TR("%.*s of %s"), (int)(slash - v), v, slash + 1);
  else snprintf(out, n, "%s", v);
  size_t l = strlen(out);   // "KB" / "B" units get their space
  if (l > 2 && !strcmp(out + l - 2, "KB") && out[l - 3] != ' ') snprintf(out + l - 2, n - (l - 2), " KB");
  else if (l > 1 && out[l - 1] == 'B' && out[l - 2] >= '0' && out[l - 2] <= '9') snprintf(out + l - 1, n - (l - 1), " B");
}

static void setLive(int i, const diag::Row& r) {
  LiveVal& lv = s_vals[i];
  if (!lv.in && !lv.val) return;   // its section isn't built yet (fill)
  if (lv.in) {
    const char* slash = strchr(r.value, '/');
    char a[12];
    snprintf(a, sizeof(a), "%.*s", slash ? (int)(slash - r.value) : (int)strlen(r.value), r.value);
    setText(lv.in, a);
    setText(lv.out, slash ? slash + 1 : "");
    return;
  }
  char v[40];
  showValue(r.label, r.value, v, sizeof(v));
  setText(lv.val, v);
  if (!strcmp(r.label, "Errors")) setTextColor(lv.val, strcmp(r.value, "OK") ? theme::FAIL : theme::OK);
}

// A packets row: the name, then received and sent in fixed columns.
static const int COL_W = 64;
static lv_obj_t* pairLine(lv_obj_t* card, const char* name, lv_obj_t** in, lv_obj_t** out, bool head) {
  lv_obj_t* r = infoLine(card);
  lv_obj_t* k = label(r, name, THEME_FONT_SMALL, theme::TEXT_MUTED);
  lv_obj_align(k, LV_ALIGN_LEFT_MID, 0, 0);
  const lv_font_t* f = head ? THEME_FONT_SMALL : THEME_FONT_BODY;
  uint32_t col = head ? theme::TEXT_MUTED : theme::TEXT;
  *out = label(r, head ? TR("Sent") : "", f, col);
  lv_obj_set_width(*out, COL_W);
  lv_obj_set_style_text_align(*out, LV_TEXT_ALIGN_RIGHT, 0);
  lv_obj_align(*out, LV_ALIGN_RIGHT_MID, 0, 0);
  *in = label(r, head ? TR("Received") : "", f, col);
  lv_obj_set_width(*in, COL_W + 16);
  lv_obj_set_style_text_align(*in, LV_TEXT_ALIGN_RIGHT, 0);
  lv_obj_align(*in, LV_ALIGN_RIGHT_MID, -COL_W, 0);
  return r;
}

// Noise tab: how much the radio hears with nothing on air, on any board --
// the floor on the mesh's frequency now (the median of 5 s of readings, and
// the 10th percentile, which a packet can't lift), then a sweep of +-1.1 MHz
// round it. A floor well above ~-115 dBm, flat across the sweep, is broadband
// noise (a power supply, a charger); a spike is some clock's harmonic landing
// there. Blocking, ~12 s. (The L2's noise was found this way: its I2S clock,
// now stopped between sounds.)
struct Sweep { float f0, step; int n; int16_t v[96]; };
static Sweep s_near = { 0, 0.025f, 91, {} };
static int16_t s_floor_med = 0, s_floor_lo = 0;
static bool s_noise_have = false;
static bool s_noise_usb = false;
static lv_obj_t* s_noise_status = nullptr;

static void onNoiseRun(lv_event_t* e) { (void)e; s_ui->diagNoiseRun(); }

// A sweep as bars (Chart.h), the step nearest the mesh's frequency in the
// accent, then its quietest / loudest values.
static PSRAM_BSS chart::Chart s_sweep_chart;
static char s_sweep_under[3][12];
static void plotSweep(lv_obj_t* list, const char* title, const Sweep& sw, float mesh_f) {
  sectionTitle(list, title);
  int lo = 0, hi = 0;
  for (int i = 1; i < sw.n; i++) {
    if (sw.v[i] < sw.v[lo]) lo = i;
    if (sw.v[i] > sw.v[hi]) hi = i;
  }
  chart::Chart& c = s_sweep_chart;
  c = chart::Chart();
  c.n = c.cap = sw.n;
  for (int i = 0; i < sw.n; i++) c.v[i] = sw.v[i];
  c.bars = true;
  c.bar = theme::TEXT_MUTED;
  c.mark = (int16_t)lroundf((mesh_f - sw.f0) / sw.step);
  c.min_span = 10;
  c.axis = [](int v, int, char* o, size_t n) { snprintf(o, n, "%d", v); };
  c.value = [](const chart::Chart& ch, int i, char* o, size_t n) { snprintf(o, n, "%d dBm", ch.v[i]); };
  c.where = [](const chart::Chart&, int i, char* o, size_t n) { snprintf(o, n, "%.3f MHz", s_near.f0 + s_near.step * i); };
  snprintf(s_sweep_under[0], sizeof(s_sweep_under[0]), "%.2f", sw.f0);
  snprintf(s_sweep_under[1], sizeof(s_sweep_under[1]), "%.3f", mesh_f);
  snprintf(s_sweep_under[2], sizeof(s_sweep_under[2]), "%.2f MHz", sw.f0 + sw.step * (sw.n - 1));
  for (int j = 0; j < 3; j++) c.under[j] = s_sweep_under[j];
  lv_obj_t* box = infoCard(list);
  lv_obj_set_style_pad_ver(box, 6, 0);
  chart::create(box, c, 120);
  lv_obj_t* card = infoCard(list);
  char v[40];
  snprintf(v, sizeof(v), "%.3f MHz: %d dBm", sw.f0 + sw.step * lo, sw.v[lo]);
  infoRow(card, TR("Quietest"), v);
  snprintf(v, sizeof(v), "%.3f MHz: %d dBm", sw.f0 + sw.step * hi, sw.v[hi]);
  infoRow(card, TR("Loudest"), v);
}

#ifndef SIM_PLATFORM
// 250 instantaneous RSSI readings over 5 s: the median, and the 10th
// percentile (a packet on air only lifts the top).
static void noiseSample(int16_t& med, int16_t& lo) {
  static const int N = 250;
  float v[N];
  for (int i = 0; i < N; i++) { v[i] = radio_driver.getCurrentRSSI(); delay(20); }
  std::sort(v, v + N);
  med = (int16_t)lroundf(v[N / 2]);
  lo = (int16_t)lroundf(v[N / 10]);
}

// The radio retuned step by step (the median of 20 readings each), then put
// back on the mesh's settings and receiving again.
static void noiseSweep(Sweep& sw, const NodePrefs* p) {
  static const int K = 20;
  float v[K];
  for (int i = 0; i < sw.n; i++) {
    radio.standby();
    radio.setFrequency(sw.f0 + sw.step * i);
    radio.startReceive();
    delay(10);
    for (int k = 0; k < K; k++) { v[k] = radio.getRSSI(false); delay(3); }
    std::sort(v, v + K);
    sw.v[i] = (int16_t)lroundf(v[K / 2]);
  }
  radio.standby();
  // Back to what the mesh uses: the repeater's own profile while relaying on
  // one, not always the chat settings.
  if (p) the_mesh.applyRepeaterRadio();
  radio.startReceive();
}
#endif

}  // namespace diagview

void UITask::diagNoiseRun() {
  using namespace diagview;
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
#ifndef SIM_PLATFORM
  if (!_prefs) return;
  auto status = [&](const char* t) {
    if (!s_noise_status) return;
    lv_label_set_text(s_noise_status, t);
    lv_refr_now(NULL);
  };
  s_noise_usb = board.isExternalPowered();
  status(TR("Listening on the mesh frequency..."));
  noiseSample(s_floor_med, s_floor_lo);
  status(TR("Sweeping round it..."));
  s_near.f0 = the_mesh.radioFreq() - s_near.step * (s_near.n / 2);
  noiseSweep(s_near, _prefs);
  s_noise_have = true;
  buildDiag();
#else
  showToast(TR("Only on the device"));
#endif
}

static void onOpenDiag(lv_event_t* e) { (void)e; s_ui->showDiag(); }
static void onDiagTab(lv_event_t* e) {
  s_ui->diagTab((int)lv_buttonmatrix_get_selected_button((lv_obj_t*)lv_event_get_target(e)));
}
static void onDiagReset(lv_event_t* e)   { (void)e; s_ui->diagResetPopup(); }
static void onDiagResetGo(lv_event_t* e) { (void)e; s_ui->diagReset(); }

void UITask::showDiagTab(int tab) {
#if FEAT_KID_MODE
  if (kidModeActive() && tab == diagview::TAB_NOISE) tab = diagview::TAB_LIVE;
#endif
  if (tab >= 0 && tab < diagview::TAB_COUNT) diagview::s_tab = (uint8_t)tab;
  showDiag();
}

void UITask::showDiag() {
  _screen = SCR_DIAG;
  buildDiag();
}

void UITask::diagTab(int tab) {
#if FEAT_KID_MODE
  if (kidModeActive() && tab == diagview::TAB_NOISE) return;
#endif
  if (tab < 0 || tab >= diagview::TAB_COUNT) return;
  diagview::s_tab = (uint8_t)tab;
  buildDiag();
}

void UITask::buildDiag() {
  using namespace diagview;
#if FEAT_KID_MODE
  const bool kid = kidModeActive();
  if (kid && s_tab == TAB_NOISE) s_tab = TAB_LIVE;
#endif
  lv_obj_t* body = newScreen(TR("Diagnostics"), true);
  lv_obj_set_style_pad_row(body, 4, 0);
  if (s_tab == TAB_LIVE && _header) {
#if FEAT_KID_MODE
    if (!kid)
#endif
    headerButton(_header, i18n::Join(LV_SYMBOL_REFRESH " ", TR("Reset")), onDiagReset, 4, NULL);
  }

#if FEAT_KID_MODE
  static const char* TABS_KID[] = { TRN("Live"), TRN("History"), TRN("System"), TRN("Font"), "" };
  static const char* TABS[] = { TRN("Live"), TRN("History"), TRN("System"), TRN("Font"), TRN("Noise"), "" };
  pageTabs(body, kid ? TABS_KID : TABS, s_tab, onDiagTab);
#else
  static const char* TABS[] = { TRN("Live"), TRN("History"), TRN("System"), TRN("Font"), TRN("Noise"), "" };
  pageTabs(body, TABS, s_tab, onDiagTab);
#endif

  s_list = scrollList(body);
  lv_obj_set_style_pad_row(s_list, 4, 0);
  s_rows = 0;

  if (s_tab == TAB_LIVE) {
    // Section by section, the first at once, the others as the loop goes (fill).
    diag::Row rows[diag::MAX_ROWS + EXTRA];
    s_rows = allRows(rows, _core->gpsEnabled(), *_core);
    for (int i = 0; i < s_rows; i++) s_vals[i] = { nullptr, nullptr, nullptr };
    fillStart(SEC_COUNT, 1, &UITask::diagSection);
    return;
  }

  s_noise_status = nullptr;
  if (s_tab == TAB_HISTORY) {
    setupCharts();
    for (int k = 0; k < CHARTS; k++) s_ch_obj[k] = s_ch_now[k] = nullptr;
    chartCard(s_list, 0, TR("Battery since boot"));
    static const uint8_t FIELD[uicore::SensorLog::SERIES] = { telemetry::TEMP, telemetry::PRES, telemetry::HUM };
    s_env_cards = s_env.present();
    s_env_trend = nullptr;
    lv_obj_t* first = nullptr;
    for (int e = 0; e < uicore::SensorLog::SERIES; e++) {
      if (!s_env.has(e)) continue;
      chartCard(s_list, CH_ENV + e, i18n::tr(telemetry::NAME[FIELD[e]]));
      if (!first) first = lv_obj_get_parent(s_ch_obj[CH_ENV + e]);
    }
    chartCard(s_list, 1, TR("Noise floor (dBm)"));
    chartCard(s_list, 2, TR("SNR of the last packets (dB)"));
    chartCard(s_list, 3, TR("Packets heard, per 5 min"));
    chartCard(s_list, 4, TR("PSRAM free since boot (KB)"));
    fillHistory();
    if (s_env_first && first) {
      lv_obj_update_layout(s_list);
      lv_obj_scroll_to_y(s_list, lv_obj_get_y(first), LV_ANIM_OFF);
    }
    s_env_first = false;
    return;
  }
  if (s_tab == TAB_NOISE) {
    noteLabel(s_list, TR("What the radio hears with nothing on air, on the mesh frequency and 1.1 MHz "
                      "either side. Takes about 12 seconds."));
    lv_obj_t* b = primaryButton(s_list, s_noise_have ? i18n::Join(LV_SYMBOL_REFRESH "  ", TR("Measure again")) : i18n::Join(LV_SYMBOL_PLAY "  ", TR("Measure")), onNoiseRun);
    s_noise_status = lv_obj_get_child(b, 0);
    if (s_noise_have) {
      float mesh_f = s_near.f0 + s_near.step * (s_near.n / 2);   // where it was measured
      lv_obj_t* card = infoCard(s_list);
      char v[40];
      textfit::fmt(v, sizeof(v), TR("%d dBm (low %d)"), s_floor_med, s_floor_lo);
      infoRow(card, TR("Noise floor"), v, s_floor_med <= -110 ? theme::OK : theme::TEXT);
      snprintf(v, sizeof(v), "%.3f MHz", mesh_f);
      infoRow(card, TR("Mesh frequency"), v);
      infoRow(card, TR("Powered from"), s_noise_usb ? TR("USB (a charger can add noise)") : TR("battery"));
      plotSweep(s_list, "+- 1.1 MHz", s_near, mesh_f);
    }
    sectionTitle(s_list, TR("READING IT"));   // lower is better
    lv_obj_t* key = infoCard(s_list);
    infoRow(key, TR("About -115 dBm"), TR("quiet receiver"));
    infoRow(key, TR("Raised, flat"), TR("charger / power supply"));
    infoRow(key, TR("One spike"), TR("a clock nearby"));
    return;
  }
  lv_obj_t* card = infoCard(s_list);
  if (s_tab == TAB_FONT) {   // "Latin ABCabc": the script, then its sample
    diag::Line lines[diag::MAX_LINES];
    int n = diag::fontLines(lines);
    for (int i = 0; i < n; i++) {
      char* sp = strchr(lines[i], ' ');
      if (sp) *sp = '\0';
      infoRow(card, lines[i], sp ? sp + 1 : "", theme::TEXT, THEME_FONT_TITLE);
    }
    // Colour emoji (Twemoji images the text fonts fall back to) and a flag,
    // two regional indicator letters swapped for one glyph. L2 only: the L1
    // font has none, so this isn't in the shared list.
    infoRow(card, TR("Emoji"), TR("\xF0\x9F\x98\x80 \xF0\x9F\x91\x8D \xE2\x9D\xA4 \xF0\x9F\x94\xA5 "
                           "\xF0\x9F\x93\xA1 \xE2\x9B\xB0 \xF0\x9F\x87\xB5\xF0\x9F\x87\xB1"),
            theme::TEXT, THEME_FONT_TITLE);   // grin, thumbs up, heart, fire, antenna, mountain, PL
    return;
  }
  // System: this build and the radio settings.
  char v[48];
  lettering::soloVersion(v, sizeof(v));
  infoRow(card, TR("Firmware"), v);
  infoRow(card, TR("Built"), FIRMWARE_BUILD_DATE);
#ifdef MESHCORE_VERSION
  infoRow(card, TR("MeshCore"), MESHCORE_VERSION);
#endif
  infoRow(card, TR("Device"), board.getManufacturerName());
  infoRow(card, TR("Node name"), the_mesh.getNodeName());
  if (NodePrefs* p = the_mesh.getNodePrefs()) {
    sectionTitle(s_list, TR("RADIO"));
    card = infoCard(s_list);
    snprintf(v, sizeof(v), "%.3f MHz", p->freq);
    infoRow(card, TR("Frequency"), v);
    snprintf(v, sizeof(v), "%.1f kHz", p->bw);
    if (strstr(v, ".0 ")) snprintf(v, sizeof(v), "%.0f kHz", p->bw);
    infoRow(card, TR("Bandwidth"), v);
    snprintf(v, sizeof(v), "%u", (unsigned)p->sf);
    infoRow(card, TR("Spreading factor"), v);
    snprintf(v, sizeof(v), "4/%u", (unsigned)p->cr);
    infoRow(card, TR("Coding rate"), v);
    snprintf(v, sizeof(v), "%d dBm", (int)p->tx_power_dbm);
    infoRow(card, TR("TX power"), v);
    textfit::fmt(v, sizeof(v), TRP("%u byte", "%u bytes", p->path_hash_mode + 1u), p->path_hash_mode + 1u);
    infoRow(card, TR("Path hash"), v);   // bytes per repeater in a path we send
  }
}

// One Live section, in ui-core's order within it.
void UITask::diagSection(int sec) {
  using namespace diagview;
  diag::Row rows[diag::MAX_ROWS + EXTRA];
  int n = allRows(rows, _core->gpsEnabled(), *_core);
  if (n != s_rows) return;   // changed meanwhile: refreshDiag() builds it again
  lv_obj_t* card = nullptr;
  for (int i = 0; i < n; i++) {
    const Name* nm = nameOf(rows[i].label);
    if ((nm ? nm->sec : uint8_t(SEC_DEVICE)) != sec) continue;
    if (!card) {
      sectionTitle(s_list, i18n::tr(SEC_TITLE[sec]));
      card = infoCard(s_list);
      if (sec == SEC_PACKETS) { lv_obj_t *a, *b; pairLine(card, "", &a, &b, true); }
    }
    if (nm && nm->pair) pairLine(card, i18n::tr(nm->text), &s_vals[i].in, &s_vals[i].out, false);
    else s_vals[i].val = infoRow(card, i18n::tr(nm ? nm->text : rows[i].label), "");
    setLive(i, rows[i]);
  }
}

// History's charts and values from the history as it is now.
void UITask::fillHistory() {
  using namespace diagview;
  s_hist_shown = s_hist.version;
  s_batt_shown = s_batt.version;
  s_mem_shown = s_mem.version;
  s_env_shown = s_env.version;
  battChart();
  memChart();
  chartOf(1, s_hist.noise);
  chartOf(2, s_hist.snr);
  chartOf(3, s_hist.traffic);
  for (int e = 0; e < uicore::SensorLog::SERIES; e++) {
    if (!s_ch_obj[CH_ENV + e] || !s_env.has(e)) continue;
    envChart(e);
    char v[20];
    envValue(e, s_charts[CH_ENV + e].v[s_env.h[e].n - 1], v, sizeof(v));
    setText(s_ch_now[CH_ENV + e], v);
  }
  if (s_env_trend) {
    char t[40];
    s_env.trendText(t, sizeof(t));
    setTextFmt(s_env_trend, TR("Trend over 3 h: %s"), t);
  }
  for (int k = 0; k < CHARTS; k++) if (s_ch_obj[k]) lv_obj_invalidate(s_ch_obj[k]);
  const int batt_mv = _batt_mv ? _batt_mv : getBattMilliVolts();
  if (batt_mv) setTextFmt(s_ch_now[0], "%.2f V", batt_mv / 1000.0f); else setText(s_ch_now[0], "-");
  const auto est = s_batt.estimate(_prefs ? _prefs->low_batt_mv : 0);
  char left[16];
  uicore::spanText(est.minutes_left, left, sizeof(left));
  if (est.charging) setText(s_batt_est, TR("On USB power: no estimate while charging"));
  else if (!est.ok) setText(s_batt_est, TR("Time left: after 30 min on battery"));
  else if (!est.minutes_left) setText(s_batt_est, TR("Time left: no drain to measure"));
  else setTextFmt(s_batt_est, TR("About %s left, at %d.%d %% an hour"), left, est.pct_per_h_x10 / 10, est.pct_per_h_x10 % 10);
  const int nf = (int)radio_driver.getNoiseFloor();
  if (nf) setTextFmt(s_ch_now[1], TR("%d dBm"), nf); else setText(s_ch_now[1], "-");
  if (s_hist.snr.n) setTextFmt(s_ch_now[2], TR("%.1f dB"), s_hist.snr.at(s_hist.snr.n - 1) / 4.0f); else setText(s_ch_now[2], "-");
  setTextFmt(s_ch_now[3], "%d", s_hist.traffic.n ? s_hist.traffic.at(s_hist.traffic.n - 1) : 0);
  if (const int k = s_mem.free_kb.n) {
    setTextFmt(s_ch_now[4], TR("%d KB"), s_mem.free_kb.at(k - 1));
    setTextFmt(s_mem_note, TR("Largest block %d KB, lowest free %lu KB"), s_mem.big_kb.at(k - 1), (unsigned long)s_mem.low_kb);
  } else {
    setText(s_ch_now[4], "-");
    setText(s_mem_note, "");
  }
}

// From loop(): the history's readings (it keeps its own pace).
void UITask::sampleHistory() {
  using namespace diagview;
  // Every loop pass: nothing read (the SNR is an SPI read on the radio, the
  // USB power an I2C one) unless a sample is due or a packet came in.
  const unsigned long now = millis();
  const uint32_t rx = totalRecv();
  if (s_mem.due(now)) s_mem.tick(now);   // a heap walk, once a minute at first, then rarer
  if (_sensors && s_env.due(now)) {
    float t, p, h;
    home::readSensors(*_sensors);
    weatherReadings(home::s_lpp, t, p, h);
    s_env.tick(now, t, p, h);
  }
  const bool hist = s_hist.due(now, rx), batt = s_batt.due(now);
  if (!hist && !batt) return;
  const int mv = _batt_mv ? _batt_mv : getBattMilliVolts();
  if (hist) s_hist.tick(now, (int)radio_driver.getNoiseFloor(), mv, rx, radio_driver.getLastSNR());
  if (batt) s_batt.tick(now, mv, board.isExternalPowered());
}

// From loop(), once a second: the Live values in place.
void UITask::refreshDiag() {
  using namespace diagview;
  if (_screen == SCR_DIAG && s_tab == TAB_HISTORY && !_nav_overlay && (s_hist.version != s_hist_shown || s_batt.version != s_batt_shown || s_mem.version != s_mem_shown || s_env.version != s_env_shown)) {
    if (s_env.present() != s_env_cards) { buildDiag(); return; }   // a sensor came or went
    fillHistory();   // a new sample: the charts in place, the list stays where it was scrolled
    return;
  }
  if (_screen != SCR_DIAG || s_tab != TAB_LIVE || _nav_overlay) return;
  diag::Row rows[diag::MAX_ROWS + EXTRA];
  int n = allRows(rows, _core->gpsEnabled(), *_core);
  if (n != s_rows) { buildDiag(); return; }
  for (int i = 0; i < n; i++) setLive(i, rows[i]);   // unchanged text isn't redrawn (UITask.cpp)
}

void UITask::diagResetPopup() {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  confirmBody(navPopupPanel(TR("Reset counters?"), false), TR("Zeroes packet and error counts."), i18n::Join(LV_SYMBOL_REFRESH "  ", TR("Reset")),
              onDiagResetGo, 0);
}

void UITask::diagReset() {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  diag::resetCounters();
  diagview::s_hist.countersReset();
  navClosePopup();
  refreshDiag();
}

static void onOpenLastDay(lv_event_t* e) {
  (void)e;
  diagview::s_env_first = true;
  s_ui->navClosePopup();
  s_ui->showDiagTab(diagview::TAB_HISTORY);
}
// Every sensor on the bus that reads something, label and value,
// and the way to their last day (History's charts). Home's popup, here for those.
void UITask::homeSensorsPopup() {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  lv_obj_t* panel = navPopupPanel(TR("Sensors"), false);
  lv_obj_t* card = infoCard(panel);
  int rows = 0;
  for (uint8_t f = 0; f < telemetry::COUNT; f++) {
    if (!telemetry::isSensor(f)) continue;
    char v[48];
    homeFieldText(f, v, sizeof(v));
    if (!strcmp(v, "--")) continue;
    if (f == telemetry::PRES && diagview::s_env.trend() > uicore::SensorLog::MOVED) {   // "1009 hPa, falling"
      const size_t k = strlen(v);
      textfit::fmt(v + k, sizeof(v) - k, ", %s", uicore::SensorLog::trendName(diagview::s_env.trend()));
    }
    infoRow(card, i18n::tr(telemetry::NAME[f]), v);
    rows++;
  }
  if (!rows) infoRow(card, TR("On the bus"), TR("none reading"), theme::TEXT_MUTED);
  using namespace diagview;
  if (!s_env.present()) return;
  barButton(buttonBar(panel), i18n::Join(LV_SYMBOL_RIGHT " ", TR("The last day")), onOpenLastDay, 0, true);
}
