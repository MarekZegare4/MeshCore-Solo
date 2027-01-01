#pragma once
// The receiver's screens (SdrScreen.h, SondeScreen.h, ScanScreen.h, AirScreen.h, UsbRxScreen.h) from the loop: the radio
// borrowed and given back, what they show kept up, and their keys.
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp after UsbRxScreen.h.

#if HAS_SDR
// ── Every pass of the loop ──────────────────────────────────────────────────
bool UITask::sdrPlaying() const { return tuner::audible(); }
bool UITask::sdrOn() const { return tuner::wanted(); }

void UITask::sdrTick() {
  using namespace tuner;
  if (_screen != SCR_MAP && _screen != SCR_SONDE) sondeview::s_map = false;
  const bool balloon = _screen == SCR_SONDE || sondeview::s_map;   // and on its map
  const bool aircraft = _screen == SCR_AIR || (airview::s_map && _screen == SCR_MAP);
  const bool here = _screen == SCR_FM || _screen == SCR_SPECTRUM || _screen == SCR_SCAN || _screen == SCR_USB_RX || balloon || aircraft;
  const uint32_t now = millis();
  if (s_returning) {
    if (s_rx.starting()) return;
    if (!sdrReturn()) { showToast(TR("The radio didn't start: restarting"), 3000); crashlog::gaveUp(); shutdown(true); return; }
  }
  if (s_waits && !_asleep) {   // the screen on again: where it was
    s_waits = false;
    if (_screen == SCR_SPECTRUM) specview::s_seq = 0;
    if (_screen == SCR_SPECTRUM || _screen == SCR_FM) ask(s_cfg);
  }
  if (!wanted()) return;
  if (_screen == SCR_USB_RX && !usbRxAlive()) return;
  const bool sos = !_core->sos.idle();
  const bool timer = SLEEP_MIN[s_sleep] && now - s_key_ms > SLEEP_MIN[s_sleep] * 60000UL;
  const bool unseen = _asleep && !balloon && !aircraft && _screen != SCR_SCAN && _screen != SCR_USB_RX && !audible() && !fmview::s_scanning;
  if (!here || sos || timer || unseen) {   // nobody's listening, or there's something more urgent
    if (_screen == SCR_FM || fmview::s_loaded) { fmview::save(); }
    specview::save();
    sdrStop();
    if (here && !sos && !timer) s_waits = true;   // the screen stays, for when it can be seen
    else if (here && _screen != SCR_MAP) showHome();
    return;
  }
  if (!s_on) {   // asked for: once no packet is on its way
    if (!aircraft) lvport::dmaLend(true);   // on again after the screen was off: sdrRoom() did it otherwise
    if (!aircraft && _screen != SCR_MAP && !s_rx.reserve()) mapview::giveBack();
    if (!s_rx.begin(s_cfg)) {
      if (now - s_ask_ms < 5000 && !s_rx.stats().err) return;
      s_ask_ms = 0;
      s_rx.unreserve();
      lvport::dmaLend(false);
      the_mesh.applyRadioPrefs();
      const int err = s_rx.stats().err;
      showToast(err == sdr::Receiver::NO_MEMORY ? TR("Not enough memory") : err ? TR("The receiver didn't start") : TR("The radio is busy"), 3000);
      if (_screen == SCR_USB_RX) usbrx::show(); else showReceiver();
      return;
    }
    s_on = true;
    s_ask_ms = 0;
    lvport::cpuKeep(true);
    crashlog::note("radio lent");
    s_rx.known(s_st, s_st_n);
    if (_screen == SCR_FM && fmview::s_scanning) s_rx.scan();
  }
#if defined(BUZZER_I2S)
  if (audible()) { if (!_buzzer.isPlaying() && !_core->clock.isRinging()) _buzzer.stream(play); }
  else if (_buzzer.isStreaming()) _buzzer.stop();
#endif
  s_rx.hold((_screen == SCR_SPECTRUM || _screen == SCR_SCAN) && options::covered());
  if (balloon) { sondeTick(); return; }
  if (aircraft) return;   // airLoop()
  if (_screen == SCR_SCAN) {
#ifdef SOLO_TEST_HOOKS
    const uint32_t t = micros();
    scanTick();
    const uint32_t us = micros() - t;
    scanview::s_us += us;
    if (us > scanview::s_us_max) scanview::s_us_max = us;
#else
    scanTick();
#endif
    return;
  }
  if (_screen == SCR_USB_RX) { usbRxTick(); return; }
  if (_screen == SCR_FM) {
    using namespace fmview;
    if (!s_next.due(s_scanning ? 100 : 250)) return;
    static PSRAM_BSS float db[sdr::Receiver::COLS];
    if (s_scanning) s_rx.spectrum(db);   // (the simulator's scan goes on in there)
    if (s_scanning && s_rx.state() == sdr::LISTENING) {
      s_scanning = false;
      s_st_n = s_rx.stations(s_st, sdr::Receiver::STATIONS);
      stationsSave();
      if (s_st_n && !stationAt(s_hz)) {   // the strongest to begin with
        int best = 0;
        for (int i = 1; i < s_st_n; i++) if (s_st[i].snr > s_st[best].snr) best = i;
        tune(s_st[best].hz);
      }
      pickFill();
      if (s_dial) lv_obj_invalidate(s_dial);
    } else if (!s_scanning) {   // a name heard: kept with its station
      char name[9], text[65];
      s_rx.rds(name, text);
      trimmed(name);
      for (int i = 0; name[0] && i < s_st_n; i++) if (s_st[i].hz == s_hz && strcmp(s_st[i].name, name)) { strcpy(s_st[i].name, name); stationsSave(); pickFill(); }
    }
    if (!_asleep && !options::covered()) show();
    return;
  }
  if (_asleep || options::covered() || !specview::s_next_pic.due(50)) return;
  using namespace specview;
  const uint32_t seq = s_rx.spectrum(s_db);
  const bool fresh = seq != s_seq;
  if (fresh || SPANS[s_span]) {   // a sweep shows as it goes
    s_pic.range(s_db, s_seq == 0);
    drawPlot();
  }
  if (fresh) {
    s_seq = seq;
    meanAdd();
    s_pic.add(s_db);
  }
  if (specview::s_next.due(250)) show();
}

// ── The keys (KeyNav.h) ─────────────────────────────────────────────────────
bool UITask::sdrKeysOn(lv_obj_t* root) const { return (_screen == SCR_FM || _screen == SCR_SPECTRUM || _screen == SCR_SONDE || _screen == SCR_SCAN || _screen == SCR_AIR) && root == lv_screen_active(); }

void UITask::sdrKeys(uint8_t held, uint8_t down, uint8_t up, uint32_t now) {
  using namespace tuner;
  static uint32_t ok_ms = 0, since = 0, step_ms = 0;
  static bool ok = false;
  const bool fm = _screen == SCR_FM, balloon = _screen == SCR_SONDE, scan = _screen == SCR_SCAN, aircraft = _screen == SCR_AIR;
  if (down) s_key_ms = now;
  if (down & PAD_OK) { ok = true; ok_ms = now; }
  if (ok && (held & PAD_OK) && now - ok_ms >= 500) { ok = false; options::open(); return; }
  if ((up & PAD_OK) && ok) {
    ok = false;
    if (balloon) { if (sondeview::shown()) sondeMap(); else options::open(); return; }
    if (scan) { scanKey(PAD_OK); return; }
    if (aircraft) { if (airview::picked()) airMap(); else options::open(); return; }
    if (!fm && specview::SPANS[specview::s_span]) { s_muted = false; specview::setSpan(0); }
    else s_muted = !s_muted;
    if (fm) fmview::show(); else specview::show();
    return;
  }
  if (balloon) {
    if (down & PAD_UP) options::open();
    else if (down & (PAD_LEFT | PAD_RIGHT)) sondeStep(down & PAD_RIGHT ? 1 : -1);
    return;
  }
  if (aircraft) { if (const uint8_t k = down & (PAD_UP | PAD_DOWN | PAD_LEFT | PAD_RIGHT)) airKey(k); return; }
  const uint8_t a = held & (PAD_UP | PAD_DOWN | PAD_LEFT | PAD_RIGHT);
  if (!a || (held & PAD_OK) || (a & (a - 1))) return;
  if (scan && !scanview::s_hand && (a & (PAD_LEFT | PAD_RIGHT))) { if (down & a) scanKey(a); return; }
  const bool side = a & (PAD_LEFT | PAD_RIGHT), first = down & a;
  const bool digits = scan && scanview::s_digit >= 0;
  if (digits && side) { if (first) scanview::digit(a & PAD_RIGHT ? 1 : -1); return; }
  if (first) since = step_ms = now;
  else {
    if (now - since < 400) return;
    const uint32_t again = !side ? (fm || scan ? 150 : 600) : fm && s_st_n ? 800 : 70;
    if (now - step_ms < again) return;
    step_ms = now;
  }
  if (side) {
    const int dir = a & PAD_RIGHT ? 1 : -1;
    if (scan) scanview::step(now - since > 2500 ? dir * 5 : dir);
    else if (!fm) specview::tune(specview::s_hz + dir * (int32_t)specview::stepHz());
    else if (fmview::s_scanning) return;
    else if (first || !s_st_n) fmview::tune(fmview::s_hz + dir * (int32_t)fmview::STEP);
    else fmview::station(dir);
    return;
  }
  const int dir = a & PAD_UP ? 1 : -1;
  if (digits) { scanview::more(dir); return; }
  if (!fm && !scan) { specview::setSpan(specview::s_span - dir); return; }
  s_vol = (uint8_t)LV_CLAMP(0, s_vol + dir, VOL_MAX);
  s_muted = false;
  lvport::nvs::putU8("mc_sdr", "vol", s_vol);
  if (scan) scanview::show(); else fmview::show();
}
#endif  // HAS_SDR
