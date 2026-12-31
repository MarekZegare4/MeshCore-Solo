#pragma once
// Receiver > Scanner: a band gone round by the mesh's LR2021, stopping where
// somebody talks (helpers/sdr/ChannelScan.h). The mesh waits meanwhile, as
// with the FM radio. The band as it is on the air, what is heard over it, and
// who was heard last under it.
//
// Nothing heard: Left and Right are the bands. Somebody heard: they leave him
// for the next, OK stays there till pressed again. Up and Down are the volume,
// OK held the rest. It goes on with the screen off, up to the sleep timer.
//
// Tuning by hand (an option): it stays on one channel, heard when somebody talks
// there. Left and Right are the channels, and the picture is what is round it. OK
// takes the frequency by its digits: Left and Right which one, Up and Down more
// or less of it, OK or Return done.
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp after SondeScreen.h.

#if HAS_SDR
#include <helpers/sdr/ChannelScan.h>

namespace scanview {

struct Known { const char* name; sdr::ChannelScan::Band band; };
static const Known BANDS[] = {
  { TRN("PMR446"),        { 446000000, 446200000, 446006250, 12500, sdr::NFM } },
  { TRN("2 m amateur"),   { 144000000, 146000000, 144000000, 12500, sdr::NFM } },
  { TRN("70 cm amateur"), { 430000000, 440000000, 430000000, 12500, sdr::NFM } },
  { TRN("Marine"),        { 156000000, 162050000, 156000000, 25000, sdr::NFM } },
  { TRN("Airband"),       { 118000000, 137000000, 118000000, 25000 / 3.0f, sdr::AM } },
  { TRN("LPD433"),        { 433050000, 434800000, 433075000, 25000, sdr::NFM } },
};
static const int BAND_N = sizeof(BANDS) / sizeof(BANDS[0]);
static const uint8_t OVER[] = { 8, 12, 18 };

struct Hit { uint32_t hz, ms; };
static const int HITS = 24, ROWS = 3;
static PSRAM_BSS Hit s_hit[HITS];        // the last first, each frequency once
static int s_hit_n = 0;
static PSRAM_BSS sdr::ChannelScan s_scan;
static PSRAM_BSS float s_strip[sdr::Receiver::COLS];
static bool s_hand = false, s_hand_new = false;   // tuned by hand; the channel not kept yet
static uint32_t s_hand_hz = 0;
static int8_t s_digit = -1;              // the one being changed, of DIGIT; -1: none
static const uint32_t DIGIT[] = { 10000000, 1000000, 100000, 10000 };
static bool s_strip_on = false, s_loaded = false, s_begun = false;
static uint8_t s_band = 0, s_over = 1, s_gain = 0;
static uint32_t s_seq = 0;
#ifdef SOLO_TEST_HOOKS
static uint32_t s_us = 0, s_us_max = 0, s_us_from = 0;   // scanTick()'s time in the loop ("sdr cost")
#endif
static int s_skip = 0;                   // pictures still from before the last tuning
static Every s_next, s_next_show, s_next_draw;
static lv_obj_t *s_box = nullptr, *s_big = nullptr, *s_what = nullptr, *s_sig = nullptr, *s_plot = nullptr, *s_state = nullptr, *s_vol = nullptr, *s_row[ROWS][2] = {};

static const sdr::ChannelScan::Band& band() { return BANDS[s_band].band; }
static sdr::Config config() {
  sdr::Config c = s_scan.config();
  c.gain = s_gain;
  return c;
}
static void retune() {
  tuner::s_cfg = config();
  if (tuner::s_on) tuner::s_rx.set(tuner::s_cfg);
  s_skip = s_scan.phase() == sdr::ChannelScan::SWEEP ? 1 : 2;
}
// The digits worth changing on this band: a narrow one has the same MHz all over.
static int firstDigit() {
  const uint32_t w = BANDS[s_band].band.hi - BANDS[s_band].band.lo;
  return w > 10000000 ? 0 : w > 1000000 ? 1 : 2;
}
static void restart() {
  s_strip_on = false;
  if (s_hand) {
    const auto& b = band();
    s_hand_hz = s_hand_hz < b.lo || s_hand_hz > b.hi ? b.first : sdr::ChannelScan::channel(b, s_hand_hz, 0);
    s_scan.park(b, s_hand_hz, millis());
  } else s_scan.begin(band(), millis());
  s_scan.changed();
  retune();
}

// "band,sensitivity,Hz,Hz...": the last ones never stopped at.
static void load() {
  if (s_loaded) return;
  s_loaded = true;
  char t[300];
  lvport::nvs::getStr("mc_sdr", "scan", t, sizeof(t));
  char* p = t;
  if (*p) {
    s_band = (uint8_t)LV_CLAMP(0, (int)strtol(p, &p, 10), BAND_N - 1);
    if (*p == ',') s_over = (uint8_t)LV_CLAMP(0, (int)strtol(p + 1, &p, 10), 2);
    while (*p == ',') { const unsigned long hz = strtoul(p + 1, &p, 10); if (hz) s_scan.never(hz); }
  }
  s_scan.threshold(OVER[s_over]);
  lvport::nvs::getStr("mc_sdr", "hand", t, sizeof(t));   // "0 or 1,Hz"
  s_hand = t[0] == '1';
  if (t[0] && t[1] == ',') s_hand_hz = strtoul(t + 2, nullptr, 10);
}
static void saveHand() {
  char t[20];
  snprintf(t, sizeof(t), "%d,%lu", s_hand, (unsigned long)s_hand_hz);
  lvport::nvs::putStr("mc_sdr", "hand", t);
  s_hand_new = false;
}
static void save() {
  char t[300];
  int k = snprintf(t, sizeof(t), "%d,%d", s_band, s_over);
  for (int i = 0; i < s_scan.skipped() && k < (int)sizeof(t) - 12; i++) k += snprintf(t + k, sizeof(t) - k, ",%lu", (unsigned long)s_scan.skippedAt(i));
  lvport::nvs::putStr("mc_sdr", "scan", t);
}

// "Channel 3", where the band's channels have numbers; else "".
static const char* channel(char* b, size_t n, uint32_t hz) {
  int k = 0;
  if (hz >= 446000000 && hz < 446200000) k = (hz - 446000000) / 12500 + 1;
  else if (hz >= 156050000 && hz <= 157425000 && hz % 50000 == 0) k = (hz - 156050000) / 50000 + 1;
  else if (hz >= 156025000 && hz <= 157425000 && (hz - 156025000) % 50000 == 0) k = (hz - 156025000) / 50000 + 60;
  if (k) textfit::fmt(b, n, TR("Channel %d"), k); else b[0] = '\0';
  return b;
}

static void hit(uint32_t hz, uint32_t now) {
  int k = 0;
  while (k < s_hit_n && s_hit[k].hz != hz) k++;
  if (k == s_hit_n) { if (s_hit_n < HITS) s_hit_n++; else k--; }
  for (; k > 0; k--) s_hit[k] = s_hit[k - 1];
  s_hit[0] = { hz, now };
}

static void show() {
  if (!s_big) return;
  char a[24], b[24];
  const uint32_t now = millis();
  const bool heard = s_scan.heard(), one = heard || s_hand;
  tuner::fmtMhz(a, sizeof(a), s_scan.hz(), 3);
  const char* dot = strchr(a, '.');
  if (s_hand && s_digit >= 0 && dot) {
    static const int8_t FROM_DOT[] = { -2, -1, 1, 2 };
    const int at = (int)(dot - a) + FROM_DOT[s_digit];
    char t[48];
    snprintf(t, sizeof(t), "%.*s#%06lX %c#%s", at, a, (unsigned long)theme::ACCENT, a[at], a + at + 1);
    setText(s_big, t);
  } else if (one) setText(s_big, a);
  else { const auto& d = s_scan.band(); setTextFmt(s_big, "%s-%s", tuner::fmtMhz(a, sizeof(a), d.lo, -1), tuner::fmtMhz(b, sizeof(b), d.hi, -1)); }
  setTextColor(s_big, one ? theme::TEXT : theme::TEXT_MUTED);
  setText(s_what, one ? channel(a, sizeof(a), s_scan.hz()) : "");
  if (one) setTextFmt(s_sig, "%d dB", (int)(tuner::s_rx.snr() + 0.5f)); else setText(s_sig, "");
  if (tuner::on() && tuner::s_rx.state() == sdr::FAILED) setText(s_state, TR("The receiver doesn't answer"));
  else setText(s_state, !tuner::on() ? "" : !heard ? TR("Listening") : s_scan.holding() && !s_hand ? TR("Staying here") : TR("Somebody talks"));
  setTextColor(s_state, heard ? theme::ACCENT : theme::TEXT_MUTED);
  if (tuner::s_muted || !tuner::s_vol) setText(s_vol, UI_SYMBOL_MUTE);
  else setTextFmt(s_vol, LV_SYMBOL_VOLUME_MAX " %d", tuner::s_vol);
  for (int i = 0; i < ROWS; i++) {
    if (i >= s_hit_n) { setText(s_row[i][0], i ? "" : TR("Nobody so far")); setText(s_row[i][1], ""); continue; }
    char ch[24], t[64];
    channel(ch, sizeof(ch), s_hit[i].hz);
    textfit::fmt(t, sizeof(t), "%s MHz%s%s", tuner::fmtMhz(a, sizeof(a), s_hit[i].hz, 3), ch[0] ? "   " : "", ch);
    setText(s_row[i][0], t);
    chart::ago((now - s_hit[i].ms) / 60000, b, sizeof(b));
    setText(s_row[i][1], b);
  }
}

static void setBand(int i) {
  s_band = (uint8_t)((i + BAND_N) % BAND_N);
  tuner::s_key_ms = millis();
  s_digit = -1;
  save();
  restart();
  s_ui->showScan();
}
static void onBand(lv_event_t* e) { setBand(choiceSelected(lv_event_get_target_obj(e))); }
static void onTuning(lv_event_t* e) {
  s_hand = choiceSelected(lv_event_get_target_obj(e)) == 1;
  s_digit = -1;
  if (s_hand) {   // where somebody is or was heard
    const auto& b = band();
    if (s_scan.heard()) s_hand_hz = s_scan.hz();
    else if (s_hit_n && s_hit[0].hz >= b.lo && s_hit[0].hz <= b.hi) s_hand_hz = s_hit[0].hz;
  }
  saveHand();
  restart();
  s_ui->showScan();
}
static void handTo(uint32_t hz) {
  if (hz == s_hand_hz) return;   // the band's end
  s_hand_hz = hz;
  s_hand_new = true;
  restart();
  if (s_plot) lv_obj_invalidate(s_plot);
  show();
}
static void step(int by) { handTo(sdr::ChannelScan::channel(band(), s_hand_hz, by)); }
static void more(int dir) { handTo(sdr::ChannelScan::away(band(), s_hand_hz, dir * (int32_t)DIGIT[s_digit])); }
static void digit(int dir) { s_digit = (int8_t)LV_CLAMP(firstDigit(), s_digit + dir, 3); show(); }
static bool digitDone() {
  if (s_digit < 0) return false;
  s_digit = -1;
  show();
  return true;
}
static void onOver(lv_event_t* e) {
  s_over = (uint8_t)LV_CLAMP(0, choiceSelected(lv_event_get_target_obj(e)), 2);
  s_scan.threshold(OVER[s_over]);
  save();
  if (s_scan.changed()) retune();
}
static void onGain(lv_event_t* e) { s_gain = (uint8_t)(choiceSelected(lv_event_get_target_obj(e)) * 3); retune(); }
// The one heard, or the last that was.
static void onNever(lv_event_t*) {
  const uint32_t hz = s_scan.heard() ? s_scan.hz() : s_hit_n ? s_hit[0].hz : 0;
  if (!hz) { s_ui->showToast(TR("Nobody so far")); return; }
  if (!s_scan.never(hz)) { s_ui->showToast(TR("The list is full")); return; }
  save();
  char a[16], t[64];
  textfit::fmt(t, sizeof(t), TR("%s MHz is left out"), tuner::fmtMhz(a, sizeof(a), hz, 3));
  s_ui->showToast(t);
  if (s_scan.heard()) { s_scan.next(millis()); s_scan.changed(); retune(); }
  show();
}
static void onForget(lv_event_t*) {
  s_scan.forget();
  save();
  s_ui->showToast(TR("Nothing is left out now"));
}

}  // namespace scanview

static void onOpenScan(lv_event_t*) { s_ui->showScan(); }

void UITask::showScan() {
  using namespace scanview;
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  if (!sdrRoom()) return;
  tuner::stationsLoad();   // the volume
  load();
  _screen = SCR_SCAN;
  if (!tuner::wanted()) {
    s_begun = false;
    restart();
    tuner::s_muted = false;
    tuner::ask(config());
  }
  s_big = nullptr;
  s_digit = -1;
  lv_obj_t* body = newScreen(i18n::tr(BANDS[s_band].name), true);
  lv_obj_set_scrollable(body, false);
  lv_obj_set_flex_align(body, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(body, 0, 0);
  lv_obj_set_style_pad_ver(body, 3, 0);
  static PSRAM_BSS char bands[200];
  int k = 0;
  for (int i = 0; i < BAND_N; i++) { textfit::fmt(bands + k, sizeof(bands) - k, "%s%s", i ? "\n" : "", i18n::tr(BANDS[i].name)); k = (int)strlen(bands); }
  sdrOption(body, bands, s_band, TR("Band"), onBand);
  static PSRAM_BSS char tuning[64];
  textfit::fmt(tuning, sizeof(tuning), "%s\n%s", TR("Automatic"), TR("By hand"));
  sdrOption(body, tuning, s_hand, TR("Tuning"), onTuning);
  if (!s_hand) headerButton(_header, i18n::Join(LV_SYMBOL_CLOSE " ", TR("Never stop on this one")), onNever, 0, NULL);
  if (!s_hand && s_scan.skipped()) {
    char t[48];
    textfit::fmt(t, sizeof(t), TR("Forget those left out (%d)"), s_scan.skipped());
    headerButton(_header, i18n::Join(LV_SYMBOL_REFRESH " ", t), onForget, 0, NULL);
  }
  sdrOption(body, "8 dB\n12 dB\n18 dB", s_over, TR("Squelch"), onOver);
  sdrOption(body, sdrGainOpts(), s_gain / 3, TR("Gain"), onGain);
  sdrSleepOption(body);

  auto line = [&]() {
    lv_obj_t* r = flexBox(body, LV_FLEX_FLOW_ROW);
    lv_obj_set_width(r, LV_PCT(100));
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    return r;
  };
  lv_obj_t* r = line();
  s_big = label(r, "", THEME_FONT_CLOCK, theme::TEXT);
  lv_label_set_recolor(s_big, true);   // the digit being changed
  lv_obj_t* side = flexBox(r, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(side, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(side, 0, 0);
  s_what = label(side, "", THEME_FONT_SMALL, theme::TEXT);
  s_sig = label(side, "", THEME_FONT_SMALL, theme::TEXT_MUTED);
  s_plot = lv_obj_create(body);
  lv_obj_remove_style_all(s_plot);
  lv_obj_set_clickable(s_plot, false);
  lv_obj_set_width(s_plot, LV_PCT(100));
  lv_obj_set_flex_grow(s_plot, 1);
  lv_obj_add_event_cb(s_plot, [](lv_event_t* e) {
    uint32_t lo = s_scan.band().lo, hi = s_scan.band().hi;
    if (s_hand) { lo = s_scan.hz() - sdr::RATE / 2; hi = lo + sdr::RATE; }
    sdrStrip(e, s_strip_on ? s_strip : nullptr, lo, hi, s_scan.hz());
  }, LV_EVENT_DRAW_MAIN, NULL);
  for (auto& w : s_row) {
    r = line();
    w[0] = label(r, "", THEME_FONT_SMALL, theme::TEXT);
    w[1] = label(r, "", THEME_FONT_SMALL, theme::TEXT_MUTED);
  }
  r = line();
  lv_obj_set_style_pad_top(r, 4, 0);
  s_state = label(r, "", THEME_FONT_SMALL, theme::TEXT_MUTED);
  sdrPaused(r);
  s_vol = label(r, "", THEME_FONT_SMALL, theme::TEXT);
  s_box = body;
  lv_obj_add_event_cb(body, [](lv_event_t* e) {
    if (lv_event_get_target_obj(e) != s_box) return;   // the one before it, deleted once this is up
    s_box = s_big = s_what = s_sig = s_plot = s_state = s_vol = nullptr;
  }, LV_EVENT_DELETE, NULL);
  show();
}

void UITask::scanTick() {
  using namespace scanview;
  if (!s_next.due(50)) return;
  const uint32_t now = millis();
  if (!s_begun) { s_begun = true; s_seq = 0; restart(); }
  const sdr::ChannelScan::Phase was = s_scan.phase();
  const bool unseen = _asleep || options::covered();
  static PSRAM_BSS float db[sdr::Receiver::COLS];
  const uint32_t seq = tuner::s_rx.spectrum(db);
  const float* pic = nullptr;
  if (seq != s_seq) { s_seq = seq; if (s_skip) s_skip--; else pic = db; }
  const bool heard = s_scan.heard();
  s_scan.tick(now, pic, !s_skip && tuner::s_rx.open(), tuner::s_rx.level());
  if (s_scan.heard()) { if (!heard) hit(s_scan.hz(), now); else if (tuner::s_rx.open()) s_hit[0].ms = now; }
  if (s_hand_new && now - tuner::s_key_ms > 3000) saveHand();
  if (pic && s_hand) {
    static bool caught = false;   // him, once: drawing is heard, as noise
    if (!s_scan.heard()) caught = false;
    if (!unseen && !caught && s_next_draw.due(600)) {
      sdr::ChannelScan::flat(db, (float)sdr::RATE / sdr::Receiver::COLS, s_strip);
      s_strip_on = true;
      caught = s_scan.heard();
      if (s_plot) lv_obj_invalidate(s_plot);
    }
  } else if (pic && was == sdr::ChannelScan::SWEEP) {
    // Seldom: drawing is heard, as noise. And the one it stops at.
    if (s_scan.phase() != was || (!unseen && s_next_draw.due(600))) {
      s_scan.picture(s_strip);
      s_strip_on = true;
      if (s_plot && !unseen) lv_obj_invalidate(s_plot);
    }
  }
  tuner::s_hush = !s_hand && !s_scan.heard();   // by hand the squelch does it
  if (s_scan.changed()) retune();
  static bool was_unseen = false;
  const bool back = was_unseen && !unseen;
  was_unseen = unseen;
  if (unseen) return;
  if (back || heard != s_scan.heard()) { if (s_plot) lv_obj_invalidate(s_plot); show(); }
  else if (s_next_show.due(500)) show();
}

void UITask::scanKey(uint8_t key) {   // an arrow, or OK let go
  using namespace scanview;
  const uint32_t now = millis();
  const bool heard = s_scan.heard();
  if (s_hand) { if (!digitDone()) { s_digit = (int8_t)LV_MAX(firstDigit(), 1); show(); } return; }   // the arrows: SdrTick.h
  if (key & (PAD_LEFT | PAD_RIGHT)) {
    if (!heard) { setBand(s_band + (key & PAD_RIGHT ? 1 : -1)); return; }
    s_scan.next(now);
    s_scan.changed();
    retune();
  } else if (heard) s_scan.hold(!s_scan.holding(), now);
  else { options::open(); return; }
  show();
}
#endif  // HAS_SDR
