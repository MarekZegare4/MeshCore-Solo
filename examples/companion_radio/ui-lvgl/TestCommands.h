#pragma once
// The test builds' own CLI commands on the L2 (-D SOLO_TEST_HOOKS: tools/hwtest.py,
// tools/memwatch.py, the sim), ahead of ui-core/TestHooks.h's. A single-TU fragment,
// included by UITask.cpp; cliCommand() (SettingsPages.h) asks it first.

#ifdef SOLO_TEST_HOOKS
#include "SdBench.h"   // sdbench, tilebench
#include <helpers/Uptime.h>

bool UITask::testCommand(const char* command, char* reply, int n) {
#if FEAT_SD_BACKUP
  if (backupTestCommand(command, reply, n)) return true;   // BackupScreen.h
#endif
  // tools/hwtest.py: ui-core/TestHooks.h's, and "ui" as ui-new's (the screen,
  // the toast showing, locked, display); no keys on a touch screen.
  if (!strcmp(command, "ui")) {
    static const char* const NAMES[] = { "home", "chats", "contacts", "thread", "settings", "nearby", "node", "map",
      "wifi", "settings-page", "clock", "radio", "channel", "admin", "bot", "diag", "compass", "scopes", "repeater",
      "melody", "quick", "admin-pick", "ota", "storage", "gps", "battery", "route", "route-pick", "gallery", "sos", "backup", "compass-cal", "fm", "spectrum", "sonde", "scan", "air", "usbrx", "receiver", "wide" };
    static_assert(sizeof(NAMES) / sizeof(NAMES[0]) == SCR_WIDE + 1, "a name for each Screen");
    const char* toast = _toast && !lv_obj_is_hidden(_toast) ? lv_label_get_text(lv_obj_get_child(_toast, 0)) : "-";
    snprintf(reply, n, "> %s|%s|%d|%s|%u", _screen < sizeof(NAMES) / sizeof(NAMES[0]) ? NAMES[_screen] : "?", toast,
             locked() ? 1 : 0, _display && _display->isOn() ? "on" : "off", (unsigned)_toast_seq);
    return true;
  }
  // "shape": the least and the most a small arrow covers over all its angles, in hundredths of a pixel.
  if (!strcmp(command, "shape")) {
    static PSRAM_BSS uint8_t mask[shape::SIDE * shape::SIDE];
    int least = INT_MAX, most = 0;
    for (int deg = 0; deg < 360; deg++) {
      const float d = deg * (float)M_PI / 180, si = sinf(d), co = cosf(d);
      const shape::P at[3] = { { 18 + 6 * si, 18 - 6 * co }, { 18 - 5 * si + 4 * co, 18 + 5 * co + 4 * si }, { 18 - 5 * si - 4 * co, 18 + 5 * co - 4 * si } };
      shape::make(mask, at, 3);
      int sum = 0;
      for (uint8_t v : mask) sum += v;
      sum = sum * 100 / 255;
      least = LV_MIN(least, sum);
      most = LV_MAX(most, sum);
    }
    snprintf(reply, n, "> %d,%d", least, most);
    return true;
  }
#ifdef ESP32
  // "nocard": ten mounts tried with no card in, then "> <mounted>,<GPIO0's input still on>": a
  // failed one must not take the button on that pin along (lvport::sdSlot()).
  if (!strcmp(command, "nocard")) {
    for (int i = 0; i < 10 && !lvport::storageMounted(); i++) {
      lvport::s_sd_last_try = 0;
      lvport::mountStorage();
    }
    snprintf(reply, n, "> %d,%d", lvport::storageMounted(), (int)((REG_READ(GPIO_PIN_MUX_REG[0]) & FUN_IE) != 0));
    return true;
  }
#endif
#ifdef BUZZER_I2S
  // "loud on|off": a test build's speaker stays off, whatever plays; this lets it be heard, from the next sound on.
  if (!strcmp(command, "loud on") || !strcmp(command, "loud off")) {
    extern bool g_test_loud;   // buzzer.cpp
    g_test_loud = command[6] == 'n';
    snprintf(reply, n, "OK");
    return true;
  }
#endif
#if HAS_DRONE_RX && !defined(SIM_PLATFORM)
  // "drones": "> <read>,<adverts>,<WiFi frames>,<drones' by Bluetooth>,<by WiFi>,<lost>,<channel>,<scanning>,<WiFi>,<Bluetooth's error>".
  if (!strcmp(command, "drones")) {
    const air::DroneRx::Stats s = airview::s_drones.stats();
    snprintf(reply, n, "> %lu,%lu,%lu,%lu,%lu,%lu,%d,%d,%d,%d", (unsigned long)airview::s_rid_n, (unsigned long)s.adverts, (unsigned long)s.frames, (unsigned long)s.ble,
             (unsigned long)s.wifi, (unsigned long)s.lost, s.channel, s.scanning, lvport::s_net_hearing, s.error);
    return true;
  }
#endif
#if HAS_WIDE_RX
  // "wide band <n>": another band, on its screen.
  if (!strncmp(command, "wide band ", 10)) { wideview::setBand(atoi(command + 10)); snprintf(reply, n, "OK"); return true; }
  // "wide": "> <state>,<pictures>,<captures>,<missed>,<too loud>,<ms a picture>,<gain>,<band>,<channel>,<held>|<use of each channel, %>".
  if (!strcmp(command, "wide")) {
    using namespace wideview;
    const auto st = s_scan.stats();
    int k = snprintf(reply, n, "> %d,%lu,%lu,%lu,%lu,%u,%u,%d,%d,%d|", wideOn() ? s_scan.state() : 0, (unsigned long)s_seq, (unsigned long)st.grabs, (unsigned long)st.missed, (unsigned long)st.loud, st.ms, st.gain, s_band, s_ch[s_band] + 1, s_held);
    for (int c = 0; c < band().count && k < n - 5; c++) k += snprintf(reply + k, n - k, "%s%d", c ? "," : "", (int)(s_busy[c] * 100 + 0.5f));
    return true;
  }
#endif
#if HAS_SDR
  // The receiver (SdrScreen.h): "> <state>,<Hz>,<snr dB>,<pilot>,<load %>,<breaks>,<blocks late>,<sweep ms>,<error>,<stations>|<name>|<text>".
  // "sdr scan": the FM radio looks for stations.
  if (!strcmp(command, "sdr scan")) { fmview::onScan(nullptr); snprintf(reply, n, tuner::on() ? "OK" : "Error, not on"); return true; }
  // "sdr at <kHz> <span 0..5> <mode 0..2>": the Spectrum screen there; "sdr st": the stations as "<100 kHz>:<snr>".
  if (!strncmp(command, "sdr at ", 7)) {
    unsigned khz = 0, span = 0, mode = 0;
    if (_screen != SCR_SPECTRUM || sscanf(command + 7, "%u %u %u", &khz, &span, &mode) != 3 || span >= specview::SPAN_N || mode >= sdr::MODES) { snprintf(reply, n, "Error"); return true; }
    specview::s_hz = LV_CLAMP(sdr::MIN_HZ, khz * 1000, sdr::MAX_HZ);
    specview::s_span = span;
    specview::s_mode = mode;
    specview::retune(true);
    snprintf(reply, n, "OK");
    return true;
  }
  // "sdr band": the picture as it is, its 16 parts' mean in dB; "sdr sonde": "> <phase>,<Hz>,<to try>,<rounds>,<frames>,<heard>|<serial>...".
  if (!strcmp(command, "sdr band")) {
    static PSRAM_BSS float db[sdr::Receiver::COLS];
    int k = snprintf(reply, n, "> %lu:", (unsigned long)tuner::s_rx.spectrum(db));
    for (int i = 0; i < 16; i++) { float m = 0; for (int c = 0; c < 20; c++) m += db[i * 20 + c] / 20; k += snprintf(reply + k, n - k, " %.0f", m); }
    return true;
  }
  // "sdr see <kHz>": how the Spectrum screen shows that place: "> <Hz tuned to>,<noise dB>,<plot's height dB>,<% of the height>,<columns not seen yet>".
  unsigned khz_seen = 0;
  if (sscanf(command, "sdr see %u", &khz_seen) == 1) {
    using namespace specview;
    const int c = W / 2 + (int)(((int64_t)khz_seen * 1000 - s_hz) * W / (int64_t)span()), wide = LV_MAX(1, (int)(50000 * (int64_t)W / span()));
    float top = 0;
    int unseen = 0;
    for (int x = 0; x < W; x++) { if (abs(x - c) <= wide && s_pic.unit(s_db[x]) > top) top = s_pic.unit(s_db[x]); unseen += s_db[x] <= sdr::UNSEEN; }
    snprintf(reply, n, "> %lu,%.0f,%.0f,%.0f,%d", (unsigned long)s_hz, s_pic.floor, s_pic.high, top * 100, unseen);
    return true;
  }
  // "sdr scan at <lo kHz> <hi kHz>": the scanner there; "sdr hear": "> <phase>,<Hz>,<heard>,<sound's level>,<snr>|<Hz heard before>...".
  unsigned lo = 0, hi = 0;
  if (sscanf(command, "sdr scan at %u %u", &lo, &hi) == 2) {
    if (_screen != SCR_SCAN || hi <= lo || hi - lo > 20000 || lo * 1000 < sdr::MIN_HZ || hi * 1000 > sdr::MAX_HZ) { snprintf(reply, n, "Error"); return true; }
    scanview::s_scan.begin({ lo * 1000, hi * 1000, lo * 1000, 100000, lo < 108000 ? sdr::WFM : sdr::NFM }, millis());
    snprintf(reply, n, "OK");
    return true;
  }
  if (!strcmp(command, "sdr hear")) {
    using namespace scanview;
    int k = snprintf(reply, n, "> %d,%lu,%d,%.3f,%.0f", s_scan.phase(), (unsigned long)s_scan.hz(), s_scan.heard() ? 1 : 0, tuner::s_rx.level(), tuner::s_rx.snr());
    for (int i = 0; i < s_hit_n && k < n - 12; i++) k += snprintf(reply + k, n - k, "|%lu", (unsigned long)s_hit[i].hz);
    return true;
  }
  // "sdr cost": "> <what the scanner takes of the loop, in thousandths>,<its longest turn, us>" since the last ask.
  if (!strcmp(command, "sdr cost")) {
    using namespace scanview;
    const uint32_t now = millis();
    snprintf(reply, n, "> %lu,%lu", (unsigned long)(s_us / LV_MAX(now - s_us_from, 1u)), (unsigned long)s_us_max);
    s_us = s_us_max = 0;
    s_us_from = now;
    return true;
  }
  // "sdr air": "> <now: 0 FANET, 1 ADS-L, 2 ADS-B>,<ADS-L read>,<FANET read>,<packets>,<error>,<ADS-B read>,<listens to: 0 all in turn>|<id>:<kind>...".
  if (!strcmp(command, "sdr air")) {
    using namespace airview;
    int k = snprintf(reply, n, "> %d,%lu,%lu,%lu,%d,%lu,%d", s_turns.proto(), (unsigned long)s_packets[air::ADSL], (unsigned long)s_packets[air::FANET], (unsigned long)tuner::s_rx.stats().late, tuner::s_rx.stats().err, (unsigned long)s_packets[air::ADSB], s_set);
    for (int i = 0; i < s_t.count() && k < n - 14; i++) k += snprintf(reply + k, n - k, "|%06lX:%d", (unsigned long)s_t.at(i).is.id, s_t.at(i).is.kind);
    return true;
  }
  if (!strcmp(command, "sdr sonde")) {
    using namespace sondeview;
    sdr::Sonde x;
    int k = snprintf(reply, n, "> %d,%lu,%d,%d,%lu,%d", s_hunt.phase(), (unsigned long)s_hunt.hz(), s_hunt.candidates(), s_hunt.rounds(), (unsigned long)tuner::s_rx.sonde(x), s_n);
    for (int i = 0; i < s_n && k < n - 12; i++) k += snprintf(reply + k, n - k, "|%s", s_h[i].last.fix.serial);
    return true;
  }
  if (!strcmp(command, "sdr st")) {
    int k = snprintf(reply, n, "> ");
    for (int i = 0; i < tuner::s_st_n && k < n - 12; i++) k += snprintf(reply + k, n - k, "%lu:%u ", (unsigned long)(tuner::s_st[i].hz / 100000), tuner::s_st[i].snr);
    return true;
  }
  if (!strcmp(command, "sdr")) {
    const sdr::Receiver::Stats st = tuner::s_rx.stats();
    char name[9], text[65];
    tuner::s_rx.rds(name, text);
    snprintf(reply, n, "> %d,%lu,%.1f,%d,%u,%lu,%lu,%u,%d,%d|%s|%s", tuner::s_rx.state(), (unsigned long)tuner::s_cfg.hz, tuner::s_rx.snr(), tuner::s_rx.pilot() ? 1 : 0,
             st.load, (unsigned long)st.lost, (unsigned long)st.late, st.sweep_ms, st.err, tuner::s_st_n, name, text);
    return true;
  }
#endif
#ifdef UI_FLUSH_SCAN
  // "panel": the panel's own lines (ScanFlush.h), since the last ask: "> <pictures sent>,<torn>,<us each>,<the most over its reckoned time, us>|<highest line>,<us a picture takes it>".
  if (!strcmp(command, "panel")) {
    using namespace lvport::scanfl;
    settle();
    auto& p = display.panel();
    int most = 0, was = p.scanLine(), turns = 0;
    uint32_t t0 = 0, t1 = 0;
    for (const uint32_t t = millis(); millis() - t < 200; ) {
      const int at = p.scanLine();
      if (at > most) most = at;
      if (at + 100 < was) { t1 = micros(); if (turns++ == 0) t0 = t1; }
      was = at;
    }
    snprintf(reply, n, "> %lu,%lu,%lu,%lu|%d,%lu", (unsigned long)s_sent, (unsigned long)s_torn, (unsigned long)(s_sent ? s_send_us / s_sent : 0), (unsigned long)s_over_us, most, (unsigned long)(turns > 1 ? (t1 - t0) / (turns - 1) : 0));
    s_sent = s_torn = s_send_us = s_over_us = 0;
    return true;
  }
#endif
#if UI_WAKE_BUTTON && UI_TOUCH && !defined(SIM_PLATFORM)
  // The I2C bus the top button and the touch share: "i2c" asks the expander and the
  // panel 20 times each, "> <button's failures>,<touch's>"; "i2c touch <n>" and
  // "i2c wire <n>": n reads of a chip that isn't there first, by the one's driver
  // or the other's.
  if (!strncmp(command, "i2c", 3)) {
    int k = 0;
    if (sscanf(command, "i2c touch %d", &k) == 1) { uint8_t b; for (; k > 0; k--) lgfx::i2c::transactionRead(0, 0x33, &b, 1, 400000); }
    else if (sscanf(command, "i2c wire %d", &k) == 1) for (; k > 0; k--) Wire.requestFrom(0x33, 1);
    int bad = 0, touch = 0;
    for (int i = 0; i < 20; i++) {
      Wire.beginTransmission(0x21);
      Wire.write((uint8_t)0);
      bad += Wire.endTransmission(false) != 0 || Wire.requestFrom(0x21, 1) != 1;
      uint8_t reg[2] = { 0x81, 0x40 }, b;
      touch += !lgfx::i2c::transactionWriteRead(0, 0x5D, reg, 2, &b, 1, 400000).has_value();
    }
    snprintf(reply, n, "> %d,%d", bad, touch);
    return true;
  }
#endif
#if UI_KEYS || defined(SIM_PLATFORM)
  // "keys <mask> <ms>": these keys held so long (Board.h's KeyBit); "glides":
  // Glide.h's since the last ask, "> <frames>,<ms>,<longest ms>". ("keys"
  // alone and "keys <page>" are the settings', a backup reads them.)
  if (!strncmp(command, "keys ", 5)) {
    unsigned mask = 0, ms = 0;
    if (sscanf(command + 5, "%u %u", &mask, &ms) != 2) return false;
    if (mask > 63 || ms > 20000) { snprintf(reply, n, "Error, keys <mask> <ms>"); return true; }
    keynav::s_test_keys = (uint8_t)mask;
    keynav::s_test_from = millis();
    keynav::s_test_ms = ms;
    snprintf(reply, n, "OK");
    return true;
  }
  if (!strcmp(command, "glides")) {
    snprintf(reply, n, "> %lu,%lu,%lu", (unsigned long)glide::s_t_n, (unsigned long)glide::s_t_ms, (unsigned long)glide::s_t_max);
    glide::s_t_n = glide::s_t_ms = glide::s_t_max = 0;
    return true;
  }
#endif
#ifdef SIM_PLATFORM
  if (!strncmp(command, "usb ", 4)) { lvport::s_sim_usb = command[4] == '1'; snprintf(reply, n, "OK"); return true; }   // a computer on the cable, or not
#endif
  // "net live": the map's live tiles, "> <state: 2 the WiFi up, 3 the same but pausing>,<queued>,<failed in a row>,<came>,<failed>|<why
  // the last one failed>".
  if (!strcmp(command, "net live")) { mapview::s_dl.liveStats(reply, n); return true; }
  // "map turn <deg> [rough]": the map (opened if need be) with that up, held there until
  // the next heading; "> <layout us>,<redraw us>". Alone: what is up now.
  if (!strncmp(command, "map turn ", 9)) {
    if (_screen != SCR_MAP) openMap(true);
    styleBatchEnd();
    mapview::turn::set((float)atof(command + 9));
    mapview::turn::s_rough = strstr(command, " rough") != nullptr;
    const uint32_t t0 = micros();
    layoutMap();
    lv_obj_invalidate(_map_area);
    const uint32_t t1 = micros();
    lv_refr_now(NULL);
    snprintf(reply, n, "> %lu,%lu", (unsigned long)(t1 - t0), (unsigned long)(micros() - t1));
    return true;
  }
  if (!strcmp(command, "map turn")) {   // what is up, degrees from north
    snprintf(reply, n, "> %.1f", mapview::turn::s_deg);
    return true;
  }
  // "map tiles": how many are decoded, in memory.
  if (!strcmp(command, "map tiles")) { snprintf(reply, n, "> %d", mapview::s_cache.held()); return true; }
  // "map": where it looks and how close, "> <z>,<x>,<y>" (tiles).
  if (!strcmp(command, "map")) {
    snprintf(reply, n, "> %d,%.4f,%.4f", _map_z, _map_cx, _map_cy);
    return true;
  }
  // tools/memwatch.py. "psram": "> <PSRAM free>,<total>,<lowest free>,<largest block>,<blocks in
  // use>,<free blocks>,<internal free>,<internal largest>,<LVGL objects>,<screens>,<timers>,
  // <animations>,<uptime s>" (bytes; in the sim the PSRAM figures are LVGL's pool). Objects,
  // timers or blocks that only ever grow while the same screens come and go are a leak.
  if (!strcmp(command, "psram")) {
    lv_mem_monitor_t m;
    lv_mem_monitor(&m);
    unsigned long in_free = 0, in_big = 0;
#ifdef ESP32
    in_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    in_big = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
#endif
    struct Cnt { uint32_t objs, screens; } c = { 0, 0 };
    auto walk = [](lv_obj_t* o, void* u) -> lv_obj_tree_walk_res_t {
      Cnt* k = (Cnt*)u;
      k->objs++;
      if (!lv_obj_get_parent(o)) k->screens++;
      return LV_OBJ_TREE_WALK_NEXT;
    };
    lv_obj_tree_walk(NULL, walk, &c);   // every screen, loaded or not
    lv_obj_tree_walk(lv_layer_top(), walk, &c);
    lv_obj_tree_walk(lv_layer_sys(), walk, &c);
    lv_obj_tree_walk(lv_layer_bottom(), walk, &c);
    uint32_t timers = 0;
    for (lv_timer_t* t = lv_timer_get_next(NULL); t; t = lv_timer_get_next(t)) timers++;
    snprintf(reply, n, "> %lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%u,%lu", (unsigned long)m.free_size,
             (unsigned long)m.total_size, (unsigned long)(m.total_size - m.max_used), (unsigned long)m.free_biggest_size,
             (unsigned long)m.used_cnt, (unsigned long)m.free_cnt, in_free, in_big, (unsigned long)c.objs,
             (unsigned long)c.screens, (unsigned long)timers, (unsigned)lv_anim_count_running(), (unsigned long)(uptimeMillis() / 1000));
    return true;
  }
#ifdef ESP32
  // "hog psram|internal <KB>": takes memory until no free block of it is larger; "hog off" gives it back.
  if (!strncmp(command, "hog ", 4)) {
    static void* held[64];
    static int held_n = 0;
    char which[10];
    unsigned kb = 0;
    if (!strcmp(command + 4, "off")) { while (held_n) heap_caps_free(held[--held_n]); snprintf(reply, n, "OK"); return true; }
    if (sscanf(command + 4, "%9s %u", which, &kb) != 2 || !kb) { snprintf(reply, n, "Error"); return true; }
    const uint32_t caps = *which == 'p' ? MALLOC_CAP_SPIRAM : MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    while (held_n < 64) {
      const size_t big = heap_caps_get_largest_free_block(caps);
      if (big <= kb * 1024) break;
      void* p = heap_caps_malloc(LV_MAX(big - kb * 1024, (size_t)1024), caps);
      if (!p) break;
      held[held_n++] = p;
    }
    snprintf(reply, n, "> %u,%u", (unsigned)heap_caps_get_free_size(caps), (unsigned)heap_caps_get_largest_free_block(caps));
    return true;
  }
  // "blocks": what the internal RAM's heap holds, "> <bytes>,<blocks>,<of them under 512 bytes>,<their
  // blocks>"; "blocks <from>": the largest of them as found then, four at a time, "<address> <bytes>
  // <task whose stack it is, or the first word in it>" (addresses in hex).
  if (!strcmp(command, "blocks") || !strncmp(command, "blocks ", 7)) {
    struct Found { uint32_t at, size, word; };
    struct All { Found top[96]; int n; uint32_t bytes, count, small, smalls; };
    static PSRAM_BSS All all;
    if (!command[6]) {
      all.n = 0;
      all.bytes = all.count = all.small = all.smalls = 0;
      heap_caps_walk(MALLOC_CAP_INTERNAL, [](walker_heap_into_t, walker_block_info_t b, void* u) -> bool {   // nothing here may allocate
        All* a = (All*)u;
        if (!b.used) return true;
        a->bytes += b.size; a->count++;
        if (b.size < 512) { a->small += b.size; a->smalls++; return true; }
        int i = a->n < 96 ? a->n++ : 96;
        if (i == 96) { if (a->top[95].size >= b.size) return true; i = 95; }
        for (; i > 0 && a->top[i - 1].size < b.size; i--) a->top[i] = a->top[i - 1];
        const uint32_t* w = (const uint32_t*)b.ptr;
        a->top[i] = { (uint32_t)b.ptr, (uint32_t)b.size, w[0] == 0xABBA1234 ? w[2] : w[0] };   // the heap's own mark and the length before it
        return true;
      }, &all);
      snprintf(reply, n, "> %lu,%lu,%lu,%lu", (unsigned long)all.bytes, (unsigned long)all.count, (unsigned long)all.small, (unsigned long)all.smalls);
      return true;
    }
    static PSRAM_BSS TaskStatus_t tasks[40];
    const UBaseType_t tn = uxTaskGetSystemState(tasks, 40, NULL);
    int o = snprintf(reply, n, ">");
    for (int i = atoi(command + 7), end = i + 4; i >= 0 && i < end && i < all.n && o < (int)n; i++) {
      const Found& f = all.top[i];
      const char* who = nullptr;
      for (UBaseType_t t = 0; t < tn; t++) {
        const uint32_t base = (uint32_t)tasks[t].pxStackBase;
        if (base >= f.at && base < f.at + f.size) who = tasks[t].pcTaskName;
      }
      char word[12];
      snprintf(word, sizeof(word), "%lx", (unsigned long)f.word);
      o += snprintf(reply + o, n - o, "%s%lx %lu %s", i % 4 ? "," : " ", (unsigned long)f.at, (unsigned long)f.size, who ? who : word);
    }
    return true;
  }
#endif
  // "thread": the open conversation's window (ThreadView.h): "> <skip>,<built>,<total>,<scroll
  // top>,<scroll bottom>,<bar shown>,<bar y>,<bar h>|<oldest built>|<the one at the view's top>|
  // <newest built>" (channel texts as filed, "Sender: body").
  // "chat <slot>": that channel's conversation, as the Chats list opens it.
  if (!strncmp(command, "chat ", 5)) {
    ChannelDetails ch;
    const int slot = atoi(command + 5);
    if (slot < 0 || slot >= MAX_GROUP_CHANNELS || !the_mesh.getChannel(slot, ch) || !ch.name[0]) {
      snprintf(reply, n, "Error, no channel %d", slot);
      return true;
    }
    usbTap(false);
    openChannel((uint8_t)slot);
    snprintf(reply, n, "OK");
    return true;
  }
  if (!strcmp(command, "thread")) {
    if (_screen != SCR_THREAD || !_thread_list) { snprintf(reply, n, "Error, no conversation open"); return true; }
    layoutNow(_thread_list);
    auto text = [&](int i) -> const char* { return i < 0 || i >= s_th_rows_n ? "" : _thread_is_channel ? s_th_ch[i].text : s_th_dm[i].text; };
    int top = -1;
    lv_area_t lc;
    lv_obj_get_coords(_thread_list, &lc);
    for (int r = 0; r < s_th_rows_n && top < 0; r++) {
      lv_area_t rc;
      lv_obj_get_coords(s_th_rows[r].row, &rc);
      if (rc.y1 >= lc.y1) top = r;   // the first wholly from the top down
    }
    const bool bar = s_th_bar && !lv_obj_is_hidden(s_th_bar);
    snprintf(reply, n, "> %d,%d,%d,%d,%d,%d,%d,%d|%s|%s|%s", _thread_skip, s_th_rows_n, s_th_total,
             (int)lv_obj_get_scroll_top(_thread_list), (int)lv_obj_get_scroll_bottom(_thread_list), bar ? 1 : 0,
             s_th_bar ? (int)lv_obj_get_y(s_th_bar) : 0, s_th_bar ? (int)lv_obj_get_height(s_th_bar) : 0,
             text(0), text(top), text(s_th_rows_n - 1));
    return true;
  }
  // "find <text>": "> <x>,<y>" of the middle of the topmost label in view with
  // that text in it (popups before the screen under them), for "tap".
  if (!strncmp(command, "find ", 5) && command[5]) {
    struct Seek { const char* t; lv_obj_t* at; } sk = { command + 5, nullptr };
    auto walk = [](lv_obj_t* o, void* u) -> lv_obj_tree_walk_res_t {
      Seek* k = (Seek*)u;
      if (lv_obj_is_hidden(o)) return LV_OBJ_TREE_WALK_SKIP_CHILDREN;
      if (lv_obj_check_type(o, &lv_label_class) && strstr(lv_label_get_text(o), k->t) && lv_obj_is_visible(o)) k->at = o;   // the last drawn is on top
      return LV_OBJ_TREE_WALK_NEXT;
    };
    lv_obj_tree_walk(lv_layer_top(), walk, &sk);
    if (!sk.at) lv_obj_tree_walk(lv_screen_active(), walk, &sk);
    if (!sk.at) { snprintf(reply, n, "> none"); return true; }
    lv_area_t a;
    lv_obj_get_coords(sk.at, &a);
    snprintf(reply, n, "> %d,%d", (int)(a.x1 + a.x2) / 2, (int)(a.y1 + a.y2) / 2);
    return true;
  }
  // "compose": what's typed in the open conversation's field; "compose <text>" puts it there.
  if (!strcmp(command, "compose") || !strncmp(command, "compose ", 8)) {
    if (_screen != SCR_THREAD || !_compose_ta) { snprintf(reply, n, "Error, no field open"); return true; }
    if (command[7]) lv_textarea_set_text(_compose_ta, command + 8);
    snprintf(reply, n, "> %s", lv_textarea_get_text(_compose_ta));
    return true;
  }
  // "words": those offered over the keyboard, "> <one>|<two>|<three>".
  if (!strcmp(command, "words")) {
    size_t at = snprintf(reply, n, "> ");
    for (int i = 0; i < kb::s_offer.n && at < n; i++) at += snprintf(reply + at, n - at, "%s%s", i ? "|" : "", kb::s_offer.w[i]);
    return true;
  }
  // "shot": a screenshot to the card, as the quick panel's; "> <the toast it left>".
  if (!strcmp(command, "shot")) {
    takeScreenshot();
    snprintf(reply, n, "> %s", _toast ? lv_label_get_text(lv_obj_get_child(_toast, 0)) : "");
    return true;
  }
  if (!strcmp(command, "screen on")) { wake(); snprintf(reply, n, "OK"); return true; }
  if (!strcmp(command, "screen off")) { sleep(); snprintf(reply, n, "OK"); return true; }
  // flowdemo [n]: n packet flows (zigzags) over the open map, spread over the
  // last 6 s (dots running, trails fading) -- the load of its repaint, with
  // `loops` and `flowdemo stat`. Opens the map first if it isn't (then ask
  // again), and closes the USB drive question.
  if (!strcmp(command, "flowdemo stat")) {   // since the last ask: repaint ticks, rectangles, pixels; ms ticking, drawing
    using namespace mapview;
    snprintf(reply, n, "> %lu,%lu,%lu,%lu,%lu", (unsigned long)g_flow_ticks, (unsigned long)g_flow_rects, (unsigned long)g_flow_px,
             (unsigned long)(g_flow_tick_us / 1000), (unsigned long)(g_flow_draw_us / 1000));
    g_flow_ticks = g_flow_rects = g_flow_px = g_flow_tick_us = g_flow_draw_us = 0;
    return true;
  }
  if (!strncmp(command, "flowdemo", 8)) {
    usbTap(false);   // the USB drive question off the map (as PerfTest.h)
    if (_screen != SCR_MAP) { showMap(false); snprintf(reply, n, "OK, map opened: again"); return true; }
    const int cnt = command[8] ? atoi(command + 9) : 8;
    if (_prefs) _prefs->flow_show = 1;
    const uint32_t now = millis();
    for (int i = 0; i < cnt && i < PacketFlow::MAX_FLOWS; i++) {
      PacketFlow::Flow f = {};
      f.t_ms = now - (uint32_t)(i * 6000 / (cnt ? cnt : 1));
      f.id = 0x71000000u + (now & 0xFFFF) * 64 + i;
      f.kind = (uint8_t)(i % 5);
      f.origin = true;
      f.n = (uint8_t)(2 + i % 4);
      for (int k = 0; k < f.n; k++) {
        mapPointToLatLon(30 + (i * 97 + k * 113) % 260, 20 + (i * 61 + k * 89 + (k & 1) * 60) % 170, f.lat[k], f.lon[k]);
        f.node[k] = -1;
      }
      _core->flow.simPush(f);
    }
    snprintf(reply, n, "OK");
    return true;
  }
#ifdef ESP32
  // idle <screen>: opens it (the USB question closed); idle: "> areas,pixels"
  // sent to the panel since the last ask -- what a screen left alone redraws.
  if (!strncmp(command, "idle", 4)) {
    const char* w = command[4] == ' ' ? command + 5 : "";
    if (!*w) {
      snprintf(reply, n, "> %lu,%lu", (unsigned long)lvport::s_flush_n, (unsigned long)lvport::s_flush_px);
      lvport::s_flush_n = lvport::s_flush_px = 0;
      return true;
    }
    usbTap(false);
    if (showScreenNamed(w)) {}
    else if (!strcmp(w, "map")) showMap(false);
#if HAS_AIR
    else if (!strcmp(w, "airmap")) { airview::s_map = true; openMap(true); }   // with nobody heard, too
#endif
    else if (!strcmp(w, "gps")) showGps(true);
    else if (!strcmp(w, "routes")) showRoutePick();   // the sim's "routes" is the popup
    else if (!strncmp(w, "page ", 5)) showSchemaSettings(atoi(w + 5));
    else { snprintf(reply, n, "Error: screen?"); return true; }
    snprintf(reply, n, "OK");
    return true;
  }
  // "boot": "> why it last started,the last crash" (as Diagnostics shows);
  // "hang" is ui-core/TestHooks.h's.
  if (!strcmp(command, "boot")) {
    char c[24] = "";
    lvport::crashSummary(c, sizeof(c));
    snprintf(reply, n, "> %s,%s", lvport::resetReason(), c);
    return true;
  }
  // "crash": the report written at this start (CrashLog.h), "> <file>,<things
  // noted in it>,<backtrace 0/1>,<the last thing noted>" ("> " alone: none);
  // "crash rm" deletes it; "crash line <n>": its line n (from 0), "> " past the end.
  if (!strncmp(command, "crash pick ", 11)) {   // the <n>th newest on the card, for "crash line"
    char got[8][32] = {};
    DIR* d = opendir(SD_ROOT "/meshcore/crash");
    if (!d) { snprintf(reply, n, "Error, no reports"); return true; }
    while (struct dirent* e = readdir(d)) {
      if (e->d_name[0] != '2') continue;   // dated ones
      int k = 8;
      while (k > 0 && strcmp(e->d_name, got[k - 1]) > 0) { k--; if (k < 7) strcpy(got[k + 1], got[k]); }
      if (k < 8) snprintf(got[k], sizeof(got[k]), "%.31s", e->d_name);
    }
    closedir(d);
    const int k = atoi(command + 11);
    if (k < 0 || k >= 8 || !got[k][0]) { snprintf(reply, n, "> "); return true; }
    snprintf(s_crash_file, sizeof(s_crash_file), "%s", got[k]);
    snprintf(reply, n, "> %s", s_crash_file);
    return true;
  }
  if (!strncmp(command, "crash line ", 11)) {
    if (!s_crash_file[0]) { snprintf(reply, n, "Error, no report"); return true; }
    char path[72];
    snprintf(path, sizeof(path), SD_ROOT "/meshcore/crash/%s", s_crash_file);
    FILE* f = fopen(path, "r");
    if (!f) { snprintf(reply, n, "Error, %s not readable", s_crash_file); return true; }
    const int want = atoi(command + 11);
    char line[160];
    snprintf(reply, n, "> ");
    for (int i = 0; fgets(line, sizeof(line), f); i++) {
      if (i != want) continue;
      line[strcspn(line, "\r\n")] = '\0';
      snprintf(reply, n, "> %s", line);
      break;
    }
    fclose(f);
    return true;
  }
  if (!strcmp(command, "crash") || !strcmp(command, "crash rm")) {
    if (!s_crash_file[0]) { snprintf(reply, n, "> "); return true; }
    char path[72];
    snprintf(path, sizeof(path), SD_ROOT "/meshcore/crash/%s", s_crash_file);
    if (command[5]) { snprintf(reply, n, remove(path) == 0 ? "OK" : "Error, can't delete"); s_crash_file[0] = '\0'; return true; }
    FILE* f = fopen(path, "r");
    if (!f) { snprintf(reply, n, "Error, %s not readable", s_crash_file); return true; }
    char line[96], last[64] = "";
    int ev = 0, bt = 0;
    while (fgets(line, sizeof(line), f)) {
      if (!strncmp(line, "Backtrace", 9) && strstr(line, "0x")) bt = 1;
      if (!strncmp(line, "  ", 2)) {
        ev++;
        // "  <s> s  <time>  <heap> KB  <PSRAM> KB  <what>" (CrashLog.h's dump): past both columns
        const char* w = line;
        for (int col = 0; col < 2 && w; col++) {
          w = strstr(w, " KB  ");
          if (w) w += 5;
        }
        snprintf(last, sizeof(last), "%s", w ? w : line);
        last[strcspn(last, "\r\n")] = '\0';
      }
    }
    fclose(f);
    snprintf(reply, n, "> %s,%d,%d,%s", s_crash_file, ev, bt, last);
    return true;
  }
  // The map layers (map/MapLayers.h): "> <from the card 0/1>,<count>,<shown>,<name|name|...>".
  if (!strncmp(command, "layers ", 7)) { setMapLayer(atoi(command + 7)); snprintf(reply, n, "OK"); return true; }   // that one, kept
  if (!strcmp(command, "layers")) {
    const int k = mapview::layerCount();
    int o = snprintf(reply, n, "> %d,%d,%d,", mapview::s_layers_read ? 1 : 0, k, (int)mapview::s_layer);
    for (int i = 0; i < k && o < n; i++) o += snprintf(reply + o, n - o, "%s%s", i ? "|" : "", mapview::layer(i).name);
    return true;
  }
  // The map's own fetcher and the WiFi under it: "net on" (joins the saved network), "net get
  // <url>", "net off"; "net": "> <radio on>,<connected>,<a fetch: 0 in flight, 1 done, -n failed;
  // idle: 0>,<bytes of the last one>,<connections open>".
  if (!strncmp(command, "net", 3) && (!command[3] || command[3] == ' ')) {
    const char* a = command[3] ? command + 4 : "";
    if (!strcmp(a, "on")) {
      char ssid[33], pass[65];
      if (!lvport::wifiAllowed() || !lvport::loadWifi(ssid, sizeof(ssid), pass, sizeof(pass))) { snprintf(reply, n, "Error, no WiFi saved or WiFi off"); return true; }
      lvport::netBegin(ssid, pass);
      snprintf(reply, n, "OK");
    } else if (!strcmp(a, "off")) {
      lvport::netEnd();
      snprintf(reply, n, "OK");
    } else if (!strncmp(a, "get ", 4)) {
      snprintf(reply, n, lvport::fetchStart(a + 4) == 1 ? "OK" : "Error, busy");
    } else {
      size_t len = 0;
      const int got = lvport::fetchPoll();
      if (got == 1) lvport::fetchData(len);
      snprintf(reply, n, "> %d,%d,%d,%u,%d", WiFi.getMode() != WIFI_OFF, lvport::netState() == lvport::NET_UP, got, (unsigned)len, (int)lvport::s_net_users);
      if (got) lvport::fetchRelease();
    }
    return true;
  }
  if (!strcmp(command, "sdbench")) { sdbench::run(reply, n); return true; }   // SdBench.h
  if (!strncmp(command, "tilebench", 9)) { sdbench::tiles(reply, n, atoi(command + 9)); return true; }   // [zoom]
#endif
  return testhooks::handle(*_core, command, reply, n);
}
#endif
