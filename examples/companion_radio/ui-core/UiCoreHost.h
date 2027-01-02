#pragma once
#include "../Features.h"
// What the UI Core needs from the frontend that hosts it. The Core is MyMesh's
// Listener; everything it can decide on its own (history, unread, engines) it
// does, and reports to the frontend through UiEventQueue. This interface is the
// remainder -- calls that must stay synchronous with mesh processing, or that
// only the frontend can carry out (docs/solo/developer/ui-core.md). None of these may draw or block.

class UiCoreHost {
public:
  virtual ~UiCoreHost() {}

  // ── View state consulted while filing an incoming message ────────────────
  // "Viewing" = that conversation is open on screen, so the message isn't
  // counted unread. After a message is filed into a conversation being viewed,
  // onViewedHistoryGrew() lets the view keep its selection on the same entry
  // (ring entries are numbered newest-first).
  virtual bool isViewingChannel(uint8_t channel_idx) { (void)channel_idx; return false; }
  virtual bool isViewingDM(const uint8_t* pub_key) { (void)pub_key; return false; }
  virtual void onViewedHistoryGrew(bool channel) { (void)channel; }

  // A room server login the admin session wasn't waiting for (the frontend's
  // room screen sent it).
  virtual void onRoomLoginResult(const uint8_t* pub_key, bool success, uint8_t permissions) {}
  // The admin session (UiCore::admin) got an answer: poll admin.take() soon
  // (redraw now rather than at the next scheduled refresh).
  virtual void onAdminStateChanged() {}

  // ── The device, and what a frontend keeps by contact or channel ──
  virtual void onContactRemoved(const uint8_t* pub_key) {}
  virtual void onChannelRemoved(uint8_t channel_idx) {}
  virtual void botSetGPS(bool on) {}
  // An SOS began or ended (the UI's own startSos() / stopSos() calls): what only
  // the frontend can rest or raise. May touch the status bar.
  virtual void onSosRunning(bool running) {}
  // The battery as the status bar shows it, for an SOS's {batt}; -1 unknown.
  virtual int battPercent() { return -1; }
  virtual void botBuzz(int seconds) {}
  virtual bool botSetGPIO(int idx, bool on) { return false; }
  // A user GPIO pin's mode (0 Off, 1 Input, 2 Output low, 3 Output high, 4 Analog): applied and saved.
  virtual void setGpioMode(int idx, uint8_t mode) {}
  virtual bool botGetGPIO(int idx, bool& is_output, bool& value) { return false; }
  virtual bool botGetGPIOAnalog(int idx, int& millivolts) { return false; }

  // Settings a frontend keeps or applies itself, for the console's keys
  // (SettingsCli): a value is an index into its choices; -1 when this
  // frontend has no such setting.
  enum FrontKey : uint8_t { FK_BLUETOOTH, FK_SOUND, FK_TAP_WAKE, FK_THEME, FK_ACCENT, FK_WIFI, FK_COUNT };
  virtual int frontValue(uint8_t k) { return -1; }
  // A choice's label (nullptr past the last) where it is the frontend's own:
  // the accent colours. On/Off, the sound's modes, Dark/Light: SettingsCli.
  virtual const char* frontChoice(uint8_t k, int i) { return nullptr; }
  virtual void setFrontValue(uint8_t k, int v) {}
  // The WiFi networks a frontend keeps (ui-lvgl: map downloads, updates, the
  // clock): -1 when it keeps none.
  virtual int savedWifiCount() { return -1; }
  virtual const char* savedWifiName(int i) { return nullptr; }
  virtual const char* savedWifiPass(int i) { return nullptr; }   // for a backup over USB only (SettingsCli)
  virtual void forgetSavedWifi(int i) {}
  virtual void addSavedWifi(const char* ssid, const char* pass) {}

  // Text is typed on a keyboard that Settings > Keyboard sets up (false:
  // one button's strip, Latin only, with no CardKB plugged in).
  virtual bool hasKeyboard() const { return true; }

  // A display pref changed through the settings schema (brightness, ...):
  // push it to the panel.
  virtual void applyDisplayPrefs() {}
  // NodePrefs::ui_lang changed (i18n::setLanguage done): redraw the texts.
  virtual void applyLanguage() {}
  // A language pack came or went (UiCore::onLanguagePack): show it everywhere,
  // the screen open now included.
  virtual void languagePackChanged() { applyLanguage(); }
  // A sound pref changed through the schema (the volume): push it to the
  // speaker / buzzer.
  virtual void applySoundPrefs() {}
  // A companion CLI command MyMesh left over (its settings keys).
  virtual bool cliCommand(const char* command, char* reply, int n) { return false; }
#if FEAT_KID_MODE
  // Kid Mode entered or left (UiCore::setKidMode() or kid channel changed while
  // active): stop non-alarm audio, tear down overlays/downloads/SDR, rebuild
  // word suggestions, and snap to Home Clock when entering.
  virtual void onKidModeChanged(bool on) { (void)on; }
#endif

  // Controlled power-down / restart (flush state first). See
  // UITaskBase::shutdown().
  virtual void shutdown(bool restart) = 0;
};
