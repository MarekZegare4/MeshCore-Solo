#pragma once
// Receiver > SDR over USB: the mesh's LR2021 as a computer's receiver. Its raw
// samples, 250 000 pairs a second, go out of the USB port (helpers/sdr/IqPack.h)
// to Solo's program (tools/solo/radio.py), which has a radio of its own and is an
// rtl_tcp server for SDR++ and the like. The computer tunes; here is what it does.
//
// The console's "iq", over USB only:
//   iq on <Hz> [gain 0..13]   the samples come; again: tuned elsewhere
//   iq                        "> <on>,<Hz>,<gain>,<state>,<blocks sent>,<lost>,<late>,<cut>,<error>", and that somebody is there
//   iq off                    no more
//   iq test                   two seconds of made-up blocks, as fast as they go: "> <blocks>,<cut>,<ms>"
// Nothing asked for ALIVE_MS: the program went, and the mesh gets its radio back.
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp after AirScreen.h.

#if HAS_SDR
#include <algorithm>
#include <helpers/sdr/IqUsb.h>

namespace usbrx {

static const uint32_t ALIVE_MS = 10000;
static uint32_t s_alive_ms = 0;
static PSRAM_BSS float s_db[sdr::Receiver::COLS];
static bool s_strip = false;
static uint32_t s_seq = 0;
static Every s_next, s_next_show;
static lv_obj_t *s_box = nullptr, *s_big = nullptr, *s_side = nullptr, *s_plot = nullptr, *s_say = nullptr, *s_state = nullptr, *s_paused = nullptr;

#if defined(SIM_PLATFORM) && !defined(SIM_SERIAL)
static bool out(const uint8_t*, size_t) { return true; }   // no port there
#else
static bool out(const uint8_t* b, size_t n) { return sdr::IqUsb::write(b, n); }
#endif

static void show() {
  if (!s_big) return;
  char a[24], t[48];
  const bool on = tuner::wanted();
  setText(s_big, on ? tuner::fmtMhz(a, sizeof(a), tuner::s_cfg.hz, 3) : LV_SYMBOL_USB);
  lv_obj_set_style_text_font(s_big, on ? THEME_FONT_CLOCK : THEME_FONT_TILE, 0);
  setTextColor(s_big, on ? theme::TEXT : theme::TEXT_MUTED);
  setText(s_side, on ? "MHz" : "");
  if (lv_obj_is_hidden(s_plot) == on) { lv_obj_set_hidden(s_plot, !on); lv_obj_set_hidden(s_say, on); }
  lv_obj_set_hidden(s_paused, !on);
  const sdr::Receiver::Stats st = tuner::s_rx.stats();
  const uint32_t missing = st.lost + st.late + st.cut;
  if (!on) setText(s_state, TR("Waiting for the computer"));
  else if (tuner::s_rx.state() == sdr::FAILED) setText(s_state, TR("The receiver doesn't answer"));
  else if (missing) { textfit::fmt(t, sizeof(t), TR("250 kHz, gaps: %u"), (unsigned)missing); setText(s_state, t); }
  else setText(s_state, "250 kHz");
  setTextColor(s_state, on ? theme::ACCENT : theme::TEXT_MUTED);
}

}  // namespace usbrx

static void onOpenUsbRx(lv_event_t*) { s_ui->showUsbRx(); }

void UITask::showUsbRx() {
  using namespace usbrx;
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  _screen = SCR_USB_RX;
  s_big = nullptr;
  s_strip = false;
  lv_obj_t* body = newScreen(TR("SDR over USB"), true);
  lv_obj_set_scrollable(body, false);
  lv_obj_set_flex_align(body, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  auto line = [&]() {
    lv_obj_t* r = flexBox(body, LV_FLEX_FLOW_ROW);
    lv_obj_set_width(r, LV_PCT(100));
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    return r;
  };
  lv_obj_t* r = line();
  s_big = label(r, "", THEME_FONT_CLOCK, theme::TEXT);
  s_side = label(r, "", THEME_FONT_SMALL, theme::TEXT_MUTED);
  s_say = flexBox(body, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_width(s_say, LV_PCT(100));
  lv_obj_set_style_pad_row(s_say, 8, 0);
  lv_obj_t* say = label(s_say, TR("A radio in the computer's browser, also for SDR++ and the like. Start it there with:"), THEME_FONT_BODY, theme::TEXT);
  lv_label_set_long_mode(say, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(say, LV_PCT(100));
  label(s_say, "uv run solo.py radio", THEME_FONT_BODY, theme::ACCENT);
  s_plot = lv_obj_create(body);
  lv_obj_remove_style_all(s_plot);
  lv_obj_set_clickable(s_plot, false);
  lv_obj_set_width(s_plot, LV_PCT(100));
  lv_obj_set_flex_grow(s_plot, 1);
  lv_obj_set_hidden(s_plot, true);
  lv_obj_add_event_cb(s_plot, [](lv_event_t* e) {
    const uint32_t hz = tuner::s_cfg.hz;
    sdrStrip(e, s_strip ? s_db : nullptr, hz - sdr::RATE / 2, hz + sdr::RATE / 2, hz);
  }, LV_EVENT_DRAW_MAIN, NULL);
  r = line();
  s_state = label(r, "", THEME_FONT_SMALL, theme::TEXT_MUTED);
  s_paused = sdrPaused(r);
  s_box = body;
  lv_obj_add_event_cb(body, [](lv_event_t* e) {
    if (lv_event_get_target_obj(e) != s_box) return;   // the one before it, deleted once this is up
    s_box = s_big = s_side = s_plot = s_say = s_state = s_paused = nullptr;
  }, LV_EVENT_DELETE, NULL);
  show();
}

// Every pass while the screen is up; false: nobody asks for them any more.
bool UITask::usbRxAlive() {
  if (millis() - usbrx::s_alive_ms < usbrx::ALIVE_MS) return true;
  sdrStop();
  usbrx::show();
  return false;
}

void UITask::usbRxTick() {
  using namespace usbrx;
  tuner::s_hush = true;   // the computer's speaker plays, not this one
  if (!s_next.due(50)) return;
  static PSRAM_BSS float db[sdr::Receiver::COLS], low[sdr::Receiver::COLS];
  const uint32_t seq = tuner::s_rx.spectrum(db);
  if (_asleep || seq == s_seq || !s_next_show.due(200)) return;
  s_seq = seq;
  memcpy(low, db, sizeof(low));
  std::nth_element(low, low + sdr::Receiver::COLS / 3, low + sdr::Receiver::COLS);
  for (int i = 0; i < sdr::Receiver::COLS; i++) s_db[i] = db[i] - low[sdr::Receiver::COLS / 3] - 2;   // over the noise
  s_strip = true;
  if (s_plot) lv_obj_invalidate(s_plot);
  show();
}

bool UITask::iqCommand(const char* command, char* reply, int n) {
  using namespace usbrx;
  if (!hasSdr() || strncmp(command, "iq", 2) || (command[2] && command[2] != ' ')) return false;
  const char* what = command[2] ? command + 3 : "";
  if (!the_mesh.commandOverUsb()) { snprintf(reply, n, "Error: over USB only"); return true; }
  s_alive_ms = tuner::s_key_ms = millis();
  if (!*what) {
    const sdr::Receiver::Stats st = tuner::s_rx.stats();
    snprintf(reply, n, "> %d,%lu,%u,%d,%lu,%lu,%lu,%lu,%d", tuner::wanted() && _screen == SCR_USB_RX, (unsigned long)tuner::s_cfg.hz, tuner::s_cfg.gain, tuner::s_rx.state(),
             (unsigned long)st.sent, (unsigned long)st.lost, (unsigned long)st.late, (unsigned long)st.cut, st.err);
    return true;
  }
  if (!strcmp(what, "off")) {
    if (_screen == SCR_USB_RX) { sdrStop(); show(); }
    snprintf(reply, n, "OK");
    return true;
  }
#if FEAT_KID_MODE
  if (kidModeActive()) { snprintf(reply, n, "Error: kid mode is on"); return true; }
#endif
  if (!strcmp(what, "test")) {
    if (tuner::wanted()) { snprintf(reply, n, "Error: iq off first"); return true; }
    static PSRAM_BSS int16_t ramp[2 * sdr::IqPack::PAIRS];
    static PSRAM_BSS uint8_t frame[sdr::IqPack::SIZE];
    for (int i = 0; i < 2 * sdr::IqPack::PAIRS; i++) ramp[i] = (int16_t)(i % 256 - 128);
    uint32_t sent = 0, cut = 0;
    const uint32_t since = millis();
    while (millis() - since < 2000 && cut < 5) {
      sdr::IqPack::pack(ramp, 0, (uint16_t)(sent + cut), false, frame);
      if (out(frame, sizeof(frame))) sent++; else { cut++; delay(1); }
    }
    snprintf(reply, n, "> %lu,%lu,%lu", (unsigned long)sent, (unsigned long)cut, (unsigned long)(millis() - since));
    return true;
  }
  unsigned long hz = 0;
  unsigned gain = tuner::s_cfg.mode == sdr::RAW ? tuner::s_cfg.gain : 0;
  if (sscanf(what, "on %lu %u", &hz, &gain) < 1) { snprintf(reply, n, "Error: iq, iq on Hz [gain], iq off, iq test"); return true; }
  if (hz < sdr::MIN_HZ || hz > sdr::MAX_HZ || gain > 13) { snprintf(reply, n, "Error: %lu to %lu Hz, gain 0 to 13", (unsigned long)sdr::MIN_HZ, (unsigned long)sdr::MAX_HZ); return true; }
  if (!_core->sos.idle()) { snprintf(reply, n, "Error: SOS is on"); return true; }
  if (_screen != SCR_USB_RX) { sdrStop(); showUsbRx(); }
  if (!sdrRoom()) { snprintf(reply, n, "Error: not enough memory"); return true; }
  sdr::Config c;
  c.hz = hz;
  c.mode = sdr::RAW;
  c.gain = (uint8_t)gain;
  tuner::s_rx.rawTo(out);
  tuner::ask(c);
  tuner::s_hush = true;
  show();
  snprintf(reply, n, "> %lu,%d", hz, sdr::RATE);
  return true;
}
#endif  // HAS_SDR
