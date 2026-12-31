#pragma once
// Companion CLI (CMD_RUN_CLI_COMMAND) -- not part of upstream MyMesh.cpp.
// Included at the bottom of MyMesh.cpp after all class definitions.
//
// The commands upstream's companion CLI has (meshcore-dev MyMesh::handleCommand
// and CommonRadioPrefs::handleCommand), with the same names and replies, so
// the phone app's console works as it does on upstream firmware. What isn't
// one of those goes to the listener: the frontend's settings keys
// (ui-core/SettingsCli.h), the same rows its Settings screen shows.
// No factory reset or key export here: those stay on the device.

// Nothing after a number but the space a phone's keyboard puts after a word.
static bool cliEnds(const char* p) { return p[strspn(p, " ")] == 0; }

static bool cliOnOff(const char* v) { return strncmp(v, "on", 2) == 0 || strcmp(v, "1") == 0; }

// What a contact with remote access may not do over the mesh: learn a password,
// or change who gets in (the PIN, the lock) and over what (Bluetooth, WiFi),
// or press the keys and touch the screen in the owner's place.
// These are the beginnings of the commands. Reading and writing messages is
// refused where it is done (ui-core/SettingsCli.h's chatHistory()).
static bool ownerOnly(const char* command) {
  static const char* const ONLY[] = {
    "get pin", "set pin", "get room.pw.", "set room.pw", "set lock", "set bluetooth",
    "get wifi.pwd", "get wifi.ssid", "get wifi.ip", "get wifi.net", "opts wifi.networks", "set wifi",
    "set ble.name", "set display.off", "set storage.usb.ask",
    "input", "key ", "btn ", "touch ", "tap ", "swipe ",
  };
  for (const char* begins : ONLY)
    if (strncmp(command, begins, strlen(begins)) == 0) return true;
  return false;
}

// A command whose save the flash didn't take (full) answers with an error,
// whatever it had to say: the change is in RAM only.
bool MyMesh::handleCliCommand(const char* command, char* reply, int n) {
  _save_failed = false;
  if (!cliCommand(command, reply, n)) return false;
  if (_save_failed) {
    while (*command == ' ') command++;
    const int tag = strlen(command) > 4 && command[2] == '|' ? 3 : 0;
    snprintf(reply + tag, n - tag, "Error, not saved (storage full?)");
  }
  return true;
}

bool MyMesh::cliCommand(const char* command, char* reply, int n) {
  FlagScope in_cli(_in_cli);
  while (*command == ' ') command++;
  if (strlen(command) > 4 && command[2] == '|') {   // optional "xx|" prefix, reflected back
    memcpy(reply, command, 3);
    reply += 3;
    n -= 3;
    *reply = 0;
    command += 3;
  }
  if (cliIsRemote() && ownerOnly(command)) { snprintf(reply, n, "Error, only over USB or Bluetooth"); return true; }
  if (_cli_batch) _batch_until = futureMillis(CLI_BATCH_IDLE_MS);
  // "batch on": the sets that follow are saved once, at "batch off" (or
  // CLI_BATCH_IDLE_MS after the last command). For a configurator's backup.
  if (strcmp(command, "batch on") == 0) {
    _cli_batch = true;
    _batch_until = futureMillis(CLI_BATCH_IDLE_MS);
    snprintf(reply, n, "OK");
    return true;
  }
  if (strcmp(command, "batch off") == 0) {
    _in_cli = false;   // the save is this command's point
    endCliBatch();
    snprintf(reply, n, "OK");
    return true;
  }
  if (cliRadioCommand(command, reply, n)) return true;
  if (n >= 64 && board.handleCommand(command, 0, reply)) {   // the board's own (radio.fem.*); short replies
    if (_prefs.isDirty()) savePrefs();
    return true;
  }

  if (strcmp(command, "reboot") == 0 || strcmp(command, "poweroff") == 0 || strcmp(command, "shutdown") == 0) {
    bool restart = command[0] == 'r';
    _in_cli = false;
    if (_cli_batch) endCliBatch();   // what a batch held back, written before it goes down
    if (!(_listener && _listener->requestShutdown(restart))) {
      flushDirtyContacts();
      savePrefs();
      if (restart) board.reboot(); else board.powerOff();
    }
    return true;
  }
  if (strncmp(command, "set name ", 9) == 0) {
    if (command[9] && strlen(&command[9]) < sizeof(_prefs.node_name)) {
      textfit::copy(_prefs.node_name, sizeof(_prefs.node_name), &command[9]);
      savePrefs();
      snprintf(reply, n, "OK");
    } else {
      snprintf(reply, n, "Error, bad name");
    }
    return true;
  }
  if (strcmp(command, "get name") == 0) { snprintf(reply, n, "> %s", _prefs.node_name); return true; }
  // "clock": the local time; "time <epoch>" (UTC, upstream's) or "time
  // 2026-11-14 12:30[:05]" (local) sets it, back too: whoever types it means it.
  if (strcmp(command, "clock") == 0 || strcmp(command, "time") == 0 || strncmp(command, "time ", 5) == 0) {
    uint32_t now = getRTCClock()->getCurrentTime();
    if (command[0] == 't' && command[4]) {
      const char* a = &command[5];
      int v[6] = { 0, 0, 0, 0, 0, 0 };   // y, mo, d, h, mi, s
      uint32_t t = 0;
      if (calmath::scanInts(a, "-- ::", v, 6) >= 5) t = utcFromLocal(_prefs, v[0], v[1], v[2], v[3], v[4], v[5]);
      else if (strspn(a, "0123456789") == strlen(a) && *a) t = (uint32_t)strtoul(a, nullptr, 10);
      if (t < 1700000000UL || clockrange::tooLate(t)) {
        snprintf(reply, n, "Error, give YYYY-MM-DD HH:MM (local time) or seconds since 1970 (UTC)");
        return true;
      }
      setClock(t);
      now = t;
    }
    struct tm lt;
    const int16_t tz = tzMinAt(_prefs, now);
    if (!localTm(now, tz, lt)) { snprintf(reply, n, "> not set"); return true; }
    char zone[12];
    tzLabel(tz, zone, sizeof(zone));
    snprintf(reply, n, "> %04d-%02d-%02d %02d:%02d:%02d %s%s", lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday,
             lt.tm_hour, lt.tm_min, lt.tm_sec, zone, _prefs.gps_time_off ? "" : ", set by the GPS too");
    return true;
  }
  if (strncmp(command, "set pin ", 8) == 0) {
    char* end;
    const unsigned long raw = (command[8] >= '0' && command[8] <= '9') ? strtoul(&command[8], &end, 10) : 1000000UL;
    if (raw > 999999UL || end == &command[8] || !cliEnds(end) || (raw != 0 && raw < 100000UL)) {
      snprintf(reply, n, "Error, 6 digits or 0");
      return true;
    }
    const uint32_t pin = (uint32_t)raw;
    _prefs.ble_pin = pin;
    savePrefs();
    if (pin) snprintf(reply, n, "> pin is now %06lu", (unsigned long)pin);
    else snprintf(reply, n, "> pin is now random each start");
    return true;
  }
  if (strcmp(command, "get pin") == 0) {
    if (_prefs.ble_pin) snprintf(reply, n, "> %06lu", (unsigned long)_prefs.ble_pin);
    else snprintf(reply, n, "> 0 (random each start)");
    return true;
  }
  if (strcmp(command, "board") == 0) { snprintf(reply, n, "%s", board.getManufacturerName()); return true; }
#ifdef BOARD_CLI
  if (board_cli(command, reply, n)) return true;   // the variant's own commands (target.h)
#endif
  if (strcmp(command, "ver") == 0) {
#if defined(SOLO_TEST_HOOKS)
    snprintf(reply, n, "%s+test (Build: %s)", FIRMWARE_VERSION, FIRMWARE_BUILD_DATE);   // ui-core/TestHooks.h
#elif defined(SOLO_HWTEST)
    snprintf(reply, n, "%s+hwtest (Build: %s)", FIRMWARE_VERSION, FIRMWARE_BUILD_DATE);   // ui-new/HwTestScreen.h
#else
    snprintf(reply, n, "%s (Build: %s)", FIRMWARE_VERSION, FIRMWARE_BUILD_DATE);
#endif
    return true;
  }
  // Hours, as upstream's: 2, -3.5, 5.75 (or 5:45). Quarter hours only, which
  // every time zone in use is.
  if (strcmp(command, "get tz.offset") == 0) {
    char h[8];
    tzHoursText(_prefs.tz_offset_min, h, sizeof(h));
    snprintf(reply, n, "> %s", h);
    return true;
  }
  if (strncmp(command, "set tz.offset ", 14) == 0) {
    int16_t tz;
    if (!tzParse(&command[14], tz)) snprintf(reply, n, "Error, must be from -12 to +14 in quarter hours (5.5 or 5:30)");
    else { _prefs.tz_offset_min = tz; savePrefs(); snprintf(reply, n, "OK"); }
    return true;
  }
#ifdef ENABLE_WIFI_INTERFACE
  // The app over WiFi (upstream's commands; applied at the next start).
  if (strncmp(command, "set wifi.ssid ", 14) == 0) {
    StrHelper::strncpy(_prefs.wifi_ssid, &command[14], sizeof(_prefs.wifi_ssid));
    savePrefs();
    snprintf(reply, n, "> wifi.ssid is now %s (set wifi.pwd too, then reboot)", _prefs.wifi_ssid);
    return true;
  }
  if (strncmp(command, "set wifi.pwd ", 13) == 0) {
    StrHelper::strncpy(_prefs.wifi_pwd, &command[13], sizeof(_prefs.wifi_pwd));
    savePrefs();
    snprintf(reply, n, "> wifi.pwd updated (reboot to apply)");
    return true;
  }
  if (strcmp(command, "get wifi.pwd") == 0) {
    if (!commandTrusted()) { snprintf(reply, n, "Error, over USB only"); return true; }
    snprintf(reply, n, "> %s", _prefs.wifi_pwd);
    return true;
  }
  if (strcmp(command, "set wifi.clear") == 0) {
    _prefs.wifi_ssid[0] = 0;
    _prefs.wifi_pwd[0] = 0;
    savePrefs();
    snprintf(reply, n, "> wifi config cleared (reboot to apply)");
    return true;
  }
  if (strcmp(command, "get wifi.ssid") == 0) {
    snprintf(reply, n, "> %s", _prefs.getWifiSSID()[0] ? _prefs.getWifiSSID() : "(not set)");
    return true;
  }
  if (strncmp(command, "set wifi.enabled ", 17) == 0) {
    _prefs.wifi_enabled = atoi(&command[17]) ? 1 : 0;
    savePrefs();
    snprintf(reply, n, "> wifi.enabled is now %d (reboot to apply)", _prefs.wifi_enabled);
    return true;
  }
  if (strcmp(command, "get wifi.enabled") == 0) { snprintf(reply, n, "> %d", _prefs.wifi_enabled); return true; }
  if (strcmp(command, "get wifi.status") == 0) {
    snprintf(reply, n, WiFi.status() == WL_CONNECTED ? "> connected" : "> disconnected");
    return true;
  }
  if (strcmp(command, "get wifi.ip") == 0) {
    if (WiFi.status() == WL_CONNECTED) snprintf(reply, n, "> %s", WiFi.localIP().toString().c_str());
    else snprintf(reply, n, "> (not connected)");
    return true;
  }
#endif
  // The passwords kept for rooms and repeaters (RoomSessions.h, AdminSession.h):
  // "get room.pw" how many, "get room.pw.<n>" the n-th as "<first 4 bytes of its
  // key>,password", which "set room.pw" takes back. For a backup.
  if (strcmp(command, "get room.pw") == 0 || strncmp(command, "get room.pw.", 12) == 0) {
    if (command[11] && !commandTrusted()) { snprintf(reply, n, "Error, over USB only"); return true; }
    uint8_t key[4];
    char pw[16];
    const int i = command[11] ? atoi(&command[12]) : 0;
    const int count = roomPasswordAt(i - 1, key, pw, sizeof(pw));
    if (!command[11]) snprintf(reply, n, "> %d", count);
    else if (i < 1 || i > count) snprintf(reply, n, "Error, room.pw.<1-%d>", count);
    else snprintf(reply, n, "> %02x%02x%02x%02x,%s", key[0], key[1], key[2], key[3], pw);
    for (volatile char* p = pw; p < pw + sizeof(pw); p++) *p = 0;
    return true;
  }
  if (strncmp(command, "set room.pw ", 12) == 0) {
    uint8_t key[4];
    char hex[9];
    snprintf(hex, sizeof(hex), "%s", &command[12]);
    const char* pw = &command[12 + strlen(hex)];
    if (strspn(hex, "0123456789abcdefABCDEF") != 8 || !mesh::Utils::fromHex(key, sizeof(key), hex) || *pw != ',' || strlen(pw + 1) > 15)
      snprintf(reply, n, "Error, <8 hex digits of its key>,password (up to 15)");
    else if (!lookupContactByPubKey(key, sizeof(key))) snprintf(reply, n, "Error, no such contact");
    else snprintf(reply, n, saveRoomPassword(key, pw + 1) ? "OK" : "Error, not saved (storage full?)");
    return true;
  }
  // The position adverts carry while the GPS is off (Settings > Privacy > Position).
  if (strcmp(command, "get lat") == 0) { snprintf(reply, n, "> %.6f", sensors.node_lat); return true; }
  if (strcmp(command, "get lon") == 0) { snprintf(reply, n, "> %.6f", sensors.node_lon); return true; }
  if (strncmp(command, "set lat ", 8) == 0 || strncmp(command, "set lon ", 8) == 0) {
    char* end;
    double v = strtod(&command[8], &end);
    bool lat = command[6] == 't';
    if (end == &command[8] || *end || !(lat ? (v >= -90 && v <= 90) : (v >= -180 && v <= 180))) { snprintf(reply, n, "Error, bad coordinate"); return true; }
    (lat ? sensors.node_lat : sensors.node_lon) = v;
    savePrefs();
    snprintf(reply, n, "OK");
    return true;
  }

  return _listener && _listener->onCliCommand(command, reply, n);
}

#if ENV_INCLUDE_GPS == 1
// "<n>[s|m|h|d]", seconds by default (as upstream's `gps period`).
static bool cliDuration(const char* text, uint32_t& seconds) {
  char* end;
  unsigned long v = strtoul(text, &end, 10);
  unsigned long mult = *end == 'm' ? 60 : *end == 'h' ? 3600 : *end == 'd' ? 86400 : 1;
  if (mult > 1 || *end == 's') end++;
  if (end == text || *end || v > 86400UL / mult) return false;
  seconds = (uint32_t)(v * mult);
  return true;
}

// Upstream's GPS commands (CommonGpsPrefs::handleCommand). On/off and the
// period go through the sensor manager's settings, as the device's own
// Settings do -- it keeps a live consumer's hold on the GPS (trail, live
// share), which setting the provider directly would break. The rest
// (status, fix, once, firstfix, guard, fence, sync) is upstream's own.
bool MyMesh::cliGpsCommand(const char* command, char* reply, int n) {
  if (strncmp(command, "gps", 3) != 0 || (command[3] != 0 && command[3] != ' ')) return false;
  const bool have = sensors.getLocationProvider() != nullptr;
  const bool on = strcmp(command, "gps on") == 0, off = strcmp(command, "gps off") == 0;
  if (on || off) {
    if (!have) { snprintf(reply, n, "Error, gps toggle not found"); return true; }
    _prefs.gps_enabled = on ? 1 : 0;
    applyGpsPrefs();
    savePrefs();
    snprintf(reply, n, "OK");
    return true;
  }
  if (strncmp(command, "gps period ", 11) == 0) {
    uint32_t sec;
    if (!cliDuration(&command[11], sec)) snprintf(reply, n, "Error, invalid gps period");
    else if (!have) snprintf(reply, n, "Error, gps provider not found");
    else {
      _prefs.gps_interval = sec;
      _prefs.gps_enabled = 1;   // as upstream: setting a period turns the GPS on
      applyGpsPrefs();
      savePrefs();
      snprintf(reply, n, "OK");
    }
    return true;
  }
  char buf[160];   // upstream's replies are up to 160 bytes
  buf[0] = 0;
  if (!_prefs.getGpsPrefs()->handleCommand(command, sensors, buf)) return false;
  snprintf(reply, n, "%s", buf);
  if (_prefs.isDirty()) savePrefs();
  return true;
}
#endif

bool MyMesh::cliRadioCommand(const char* command, char* reply, int n) {
  if (strcmp(command, "get radio") == 0) {
    char freq[16], bw[16];
    strcpy(freq, StrHelper::ftoa(_prefs.freq));
    strcpy(bw, StrHelper::ftoa3(_prefs.bw));
    snprintf(reply, n, "> %s,%s,%d,%d", freq, bw, (int)_prefs.sf, (int)_prefs.cr);
    return true;
  }
  if (strncmp(command, "set radio ", 10) == 0) {
    char* p = (char*)&command[10];   // "freq,bw,sf,cr" (strtof: no float scanf on every libc)
    float freq = strtof(p, &p);
    float bw = *p == ',' ? strtof(p + 1, &p) : 0;
    long sf = *p == ',' ? strtol(p + 1, &p, 10) : 0;
    long cr = *p == ',' ? strtol(p + 1, &p, 10) : 0;
    if (cliEnds(p) && freq >= 150.0f && freq <= 2500.0f && sf >= 5 && sf <= 12 && cr >= 5 && cr <= 8 && bw >= 7.0f && bw <= 500.0f) {
      _prefs.freq = freq; _prefs.bw = bw; _prefs.sf = (uint8_t)sf; _prefs.cr = (uint8_t)cr;
      savePrefs();
      applyRepeaterRadio();   // at once, as CMD_SET_RADIO_PARAMS does
      snprintf(reply, n, "OK");
    } else {
      snprintf(reply, n, "Error, invalid radio params");
    }
    return true;
  }
  // The repeater's own radio profile (Relay on: Custom), "freq,bw,sf,cr" as
  // for radio; applied at once while relaying on it.
  if (strcmp(command, "get repeater.radio") == 0) {
    char freq[16], bw[16];
    strcpy(freq, StrHelper::ftoa3(_prefs.repeater_freq));   // 869.525, not float's 869.5250244
    strcpy(bw, StrHelper::ftoa3(_prefs.repeater_bw));
    snprintf(reply, n, "> %s,%s,%d,%d", freq, bw, (int)_prefs.repeater_sf, (int)_prefs.repeater_cr);
    return true;
  }
  if (strncmp(command, "set repeater.radio ", 19) == 0) {
    char* p = (char*)&command[19];
    float freq = strtof(p, &p);
    float bw = *p == ',' ? strtof(p + 1, &p) : 0;
    long sf = *p == ',' ? strtol(p + 1, &p, 10) : 0;
    long cr = *p == ',' ? strtol(p + 1, &p, 10) : 0;
    if (cliEnds(p) && freq >= 150.0f && freq <= 2500.0f && sf >= 5 && sf <= 12 && cr >= 5 && cr <= 8 && bw >= 7.0f && bw <= 500.0f) {
      _prefs.repeater_freq = freq; _prefs.repeater_bw = bw; _prefs.repeater_sf = (uint8_t)sf; _prefs.repeater_cr = (uint8_t)cr;
      savePrefs();
      applyRepeaterRadio();
      snprintf(reply, n, "OK");
    } else {
      snprintf(reply, n, "Error, invalid radio params");
    }
    return true;
  }
  if (strcmp(command, "get freq") == 0) { snprintf(reply, n, "> %s", StrHelper::ftoa(_prefs.freq)); return true; }

  if (strcmp(command, "get af") == 0) { snprintf(reply, n, "> %s", StrHelper::ftoa(_prefs.airtime_factor)); return true; }
  if (strncmp(command, "set af ", 7) == 0) {
    char* end;
    float af = strtof(&command[7], &end);
    if (end == &command[7] || !cliEnds(end) || !(af >= 0 && af <= 9)) snprintf(reply, n, "ERROR: af must be 0-9");
    else { _prefs.airtime_factor = af; savePrefs(); snprintf(reply, n, "OK"); }
    return true;
  }
  // The language pack (i18n/LangPack.h; put on by the configurator, CMD_LANG):
  // "lang" says which, "lang delete" takes it off (English; display.language kept).
  if (strcmp(command, "lang") == 0 || strcmp(command, "lang delete") == 0) {
#if I18N_PACKS
    i18n::pack::Packs& P = i18n::pack::packs();
    const i18n::Lang* L = P.active();
#if I18N_PACK_FILES
    if (!P.available()) snprintf(reply, n, "> No flash for a language pack");
#else
    if (!P.available()) snprintf(reply, n, "> No language pack partition: flash the full image over USB once");
#endif
    else if (command[4]) {
      if (!P.remove()) snprintf(reply, n, "Error, no language pack");
      else {
#if I18N_PACK_FILES
        _store->bulkFreed(_store->getBulkFS());
#endif
        if (_listener) _listener->onLanguagePack();
        snprintf(reply, n, "OK");
      }
    } else if (!L) snprintf(reply, n, "> No language pack: English");
    else {
      time_t t = (time_t)P.activeStamp();
      struct tm tm;
      gmtime_r(&t, &tm);
      snprintf(reply, n, "> %s (%s), %lu texts, %lu bytes, made %04d-%02d-%02d", L->name, L->code,
               (unsigned long)L->count, (unsigned long)P.activeSize(), tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
    }
#else
    snprintf(reply, n, "> English only: this board takes no language packs");
#endif
    return true;
  }
  if (strcmp(command, "gps diag") == 0) {   // issue #72: how and when the GPS answered
    sensors.formatGpsDiag(reply, n);
    return true;
  }
#if ENV_INCLUDE_GPS == 1
  if (cliGpsCommand(command, reply, n)) return true;
#endif
  if (strcmp(command, "get ble.name") == 0) {
    if (_prefs.ble_name[0]) snprintf(reply, n, "> %s", _prefs.ble_name);
    else snprintf(reply, n, "> %s%s", BLE_NAME_PREFIX, _prefs.node_name);
    return true;
  }
  if (strcmp(command, "set ble.name") == 0 || strncmp(command, "set ble.name ", 13) == 0) {
    const char* name = command[12] ? &command[13] : "";   // empty: back to the default
    if (*name && !AdvertDataParser::isValidName(name)) { snprintf(reply, n, "Error, bad chars"); return true; }
    textfit::copy(_prefs.ble_name, sizeof(_prefs.ble_name), name);
    savePrefs();
    if (*name) snprintf(reply, n, "> BLE name is now %s (reboot to apply)", _prefs.ble_name);
    else snprintf(reply, n, "> BLE name reset to %s%s (reboot to apply)", BLE_NAME_PREFIX, _prefs.node_name);
    return true;
  }
  if (strncmp(command, "set adc.multiplier ", 19) == 0) {
    char* end;
    float mult = strtof(&command[19], &end);
    if (end == &command[19] || !cliEnds(end) || !(mult >= 0.0f && mult <= 10.0f)) snprintf(reply, n, "Error, must be from 0 to 10");
    else if (!board.setAdcMultiplier(mult)) snprintf(reply, n, "Error: unsupported");
    else {
      _prefs.adc_multiplier = mult;
      savePrefs();
      if (mult == 0.0f) snprintf(reply, n, "OK - using default board multiplier");
      else snprintf(reply, n, "OK - multiplier set to %s", StrHelper::ftoa3(mult));
    }
    return true;
  }
  if (strcmp(command, "get adc.multiplier") == 0) {
    float mult = board.getAdcMultiplier();
    if (mult == 0.0f) snprintf(reply, n, "Error: unsupported");
    else snprintf(reply, n, "> %s", StrHelper::ftoa3(mult));
    return true;
  }
  if (strcmp(command, "get dutycycle") == 0) {
    float dc = 100.0f / (_prefs.airtime_factor + 1.0f);
    snprintf(reply, n, "> %d.%d%%", (int)dc, (int)((dc - (int)dc) * 10.0f + 0.5f));
    return true;
  }
  if (strncmp(command, "set dutycycle ", 14) == 0) {
    char* end;
    float dc = strtof(&command[14], &end);
    if (end == &command[14] || !cliEnds(end) || !(dc >= 1 && dc <= 100)) {   // written so "nan" fails too
      snprintf(reply, n, "ERROR: dutycycle must be 1-100");
      return true;
    }
    _prefs.airtime_factor = 100.0f / dc - 1.0f;
    savePrefs();
    float a = 100.0f / (_prefs.airtime_factor + 1.0f);
    snprintf(reply, n, "OK - %d.%d%%", (int)a, (int)((a - (int)a) * 10.0f + 0.5f));
    return true;
  }
  if (strcmp(command, "get int.thresh") == 0) { snprintf(reply, n, "> %d", (int)_prefs.interference_threshold); return true; }
  if (strncmp(command, "set int.thresh ", 15) == 0) {
    char* end;
    long v = strtol(&command[15], &end, 10);
    if (end == &command[15] || !cliEnds(end) || v < 0 || v > 255) { snprintf(reply, n, "Error, must be 0-255"); return true; }
    _prefs.interference_threshold = (uint8_t)v;
    savePrefs();
    snprintf(reply, n, "OK");
    return true;
  }
  if (strcmp(command, "get cad") == 0) { snprintf(reply, n, "> %s", _prefs.cad_enabled ? "on" : "off"); return true; }
  if (strncmp(command, "set cad ", 8) == 0) {
    _prefs.cad_enabled = cliOnOff(&command[8]) ? 1 : 0;
    savePrefs();
    snprintf(reply, n, "OK");
    return true;
  }
  if (strcmp(command, "get radio.rxgain") == 0) { snprintf(reply, n, "> %s", _prefs.rx_boosted_gain ? "on" : "off"); return true; }
  if (strncmp(command, "set radio.rxgain ", 17) == 0) {
#if defined(USE_SX1262) || defined(USE_SX1268) || defined(USE_LR2021)
    _prefs.rx_boosted_gain = cliOnOff(&command[17]) ? 1 : 0;
    savePrefs();
    snprintf(reply, n, radio_driver.setRxBoostedGainMode(_prefs.rx_boosted_gain) ? "OK" : "Error: unsupported");
#else
    snprintf(reply, n, "Error: unsupported");
#endif
    return true;
  }
  if (strncmp(command, "get tx", 6) == 0 && (command[6] == 0 || command[6] == ' ')) {
    snprintf(reply, n, "> %d", (int)_prefs.tx_power_dbm);
    return true;
  }
  if (strncmp(command, "set tx ", 7) == 0) {
    char* end;
    long p = strtol(&command[7], &end, 10);
    if (end == &command[7] || !cliEnds(end) || p < MIN_LORA_TX_POWER || p > MAX_LORA_TX_POWER) { snprintf(reply, n, "Error, must be %d to %d", MIN_LORA_TX_POWER, MAX_LORA_TX_POWER); return true; }
    radio_driver.setTxPower((int)p);
    _prefs.tx_power_dbm = radio_driver.getTxPower();   // what the radio applied (see CMD_SET_RADIO_TX_POWER)
    if (_prefs.tx_apc) applyApc();                       // the new APC ceiling
    savePrefs();
    snprintf(reply, n, "OK");
    return true;
  }
  if (strcmp(command, "get rxdelay") == 0) { snprintf(reply, n, "> %s", StrHelper::ftoa(_prefs.rx_delay_base)); return true; }
  if (strncmp(command, "set rxdelay ", 12) == 0) {
    char* end;
    float d = strtof(&command[12], &end);
    if (end == &command[12] || !cliEnds(end) || !(d >= 0 && d <= 20.0f)) snprintf(reply, n, "Error, must be 0-20");
    else { _prefs.rx_delay_base = d; savePrefs(); snprintf(reply, n, "OK"); }
    return true;
  }
  if (strcmp(command, "get txdelay") == 0) { snprintf(reply, n, "> %s", StrHelper::ftoa3(_prefs.tx_delay_factor)); return true; }
  if (strcmp(command, "get direct.txdelay") == 0) { snprintf(reply, n, "> %s", StrHelper::ftoa3(_prefs.direct_tx_delay_factor)); return true; }
  if (strncmp(command, "set txdelay ", 12) == 0 || strncmp(command, "set direct.txdelay ", 19) == 0) {
    const bool direct = command[4] == 'd';
    const char* arg = &command[direct ? 19 : 12];
    char* end;
    float f = strtof(arg, &end);
    if (end == arg || !cliEnds(end) || !(f >= 0 && f <= 2.0f)) { snprintf(reply, n, "Error, must be 0-2"); return true; }
    (direct ? _prefs.direct_tx_delay_factor : _prefs.tx_delay_factor) = f;
    savePrefs();
    snprintf(reply, n, "OK");
    return true;
  }
  if (strcmp(command, "get agc.reset.interval") == 0) { snprintf(reply, n, "> %d", _prefs.agc_reset_interval * 4); return true; }
  if (strncmp(command, "set agc.reset.interval ", 23) == 0) {
    char* end;
    long v = strtol(&command[23], &end, 10);
    if (end == &command[23] || !cliEnds(end) || v < 0 || v > 255 * 4) { snprintf(reply, n, "Error, must be 0-%d", 255 * 4); return true; }
    _prefs.agc_reset_interval = (uint8_t)(v / 4);
    savePrefs();
    snprintf(reply, n, "OK - interval rounded to %d", _prefs.agc_reset_interval * 4);
    return true;
  }
  if (strcmp(command, "get path.hash.mode") == 0) { snprintf(reply, n, "> %d", (int)_prefs.path_hash_mode); return true; }
  if (strncmp(command, "set path.hash.mode ", 19) == 0) {
    char* end;
    long m = strtol(&command[19], &end, 10);
    if (end == &command[19] || !cliEnds(end) || m < 0 || m > 2) snprintf(reply, n, "Error, must be 0,1, or 2");
    else { _prefs.path_hash_mode = (uint8_t)m; savePrefs(); snprintf(reply, n, "OK"); }
    return true;
  }
  if (strcmp(command, "get multi.acks") == 0) { snprintf(reply, n, "> %d", (int)_prefs.multi_acks); return true; }
  if (strncmp(command, "set multi.acks ", 15) == 0) {
    char* end;
    long v = strtol(&command[15], &end, 10);
    if (end == &command[15] || !cliEnds(end) || v < 0 || v > 1) { snprintf(reply, n, "Error, must be 0 or 1"); return true; }
    _prefs.multi_acks = (uint8_t)v;
    savePrefs();
    snprintf(reply, n, "OK");
    return true;
  }
  return false;
}

// "optsall" (the configurator, Solo 2.4): every setting as "opts" gives it,
// a frame each -- "@key > page/SECTION|label|value|choices" -- and after a
// text's, list's or pick's ("#text", "#list", "#pick" as its value) its value
// as "get" gives it: "=key value". Then "> end <keys>". The configurator's
// whole Settings in one ask, not two hundred. The frames go out over loop()
// passes, as the link has room (optsPump): Bluetooth queues only a few. One
// that still doesn't go (the host not reading) ends it with no "end": the
// host asks key by key. A tag ("xx|optsall") comes back before each frame, as
// with any command.
void MyMesh::cliStreamOpts(const char* tag) {
  const int target = _serial->replyTarget();
  OptsStream* s = nullptr;
  for (OptsStream& o : _opts_streams)   // this link's own (asked again: from the start), else a free one
    if (o.active && o.target == target) s = &o;
  for (OptsStream& o : _opts_streams)
    if (!s && !o.active) s = &o;
  if (!s) return;   // one a link: can't be
  *s = OptsStream();
  s->active = true;
  s->target = target;
  if (tag) memcpy(s->tag, tag, 3);
  optsPump();   // the first ones now
}

// From loop(): what the links take now of the settings asked for.
void MyMesh::optsPump() {
  for (OptsStream& s : _opts_streams) {
    if (!s.active) continue;
    if (s.target >= 0 && !_serial->isTargetUsable(s.target)) { s.active = false; continue; }   // its link turned off
    const int prev_target = _serial->replyTarget();
    _serial->setReplyTarget(s.target);
    for (int n = 0; s.active && n < OPTS_FRAMES_PER_LOOP && _serial->canWriteFrame(); n++)
      if (!optsNextFrame(s)) s.active = false;
    _serial->setReplyTarget(prev_target);
  }
}

// The stream's next frame, out. False: that was the last, or it didn't go.
bool MyMesh::optsNextFrame(OptsStream& s) {
  const int t = strlen(s.tag);
  char* reply = (char*)&out_frame[1];
  char* body = reply + t;   // after the tag
  const int n = MAX_FRAME_SIZE - 1;
  out_frame[0] = RESP_CODE_CLI_REPLY;
  auto send = [&]() { return _serial->writeFrame(out_frame, 1 + strlen(reply)) > 0; };
  char cmd[48];
  if (s.value_of[0]) {   // the value of the key just sent
    snprintf(cmd, sizeof(cmd), "get %s", s.value_of);
    memcpy(reply, s.tag, t);
    const int o = snprintf(body, n - t, "=%s ", s.value_of);
    s.value_of[0] = 0;
    char* at = body + o;
    at[0] = 0;
    handleCliCommand(cmd, at, n - t - o);
    if (at[0] == '>' && at[1] == ' ') memmove(at, at + 2, strlen(at + 2) + 1);
    return send();
  }
  for (;;) {
    snprintf(cmd, sizeof(cmd), "%soptsat %d", s.tag, s.next++);
    reply[0] = 0;
    if (!handleCliCommand(cmd, reply, n)) {   // no settings keys here (no UI)
      snprintf(body, n - t, "Unknown command");
      send();
      return false;
    }
    if (body[0] == '-') continue;   // not on this board
    if (body[0] != '@') break;      // "No more keys"
    s.keys++;
    // The key, and whether its value (the third field) is one "get" gives.
    const char* sp = strchr(body, ' ');
    if (!sp || sp - body - 1 >= (int)sizeof(s.value_of)) continue;
    const char* v = strchr(sp, '|');
    if (v) v = strchr(v + 1, '|');
    if (v && v[1] == '#') {
      memcpy(s.value_of, body + 1, sp - body - 1);
      s.value_of[sp - body - 1] = 0;
    }
    return send();
  }
  snprintf(body, n - t, "> end %d", s.keys);
  send();
  return false;
}
