#pragma once

#include <MeshCore.h>
#include <helpers/ui/DisplayDriver.h>
#include <helpers/ui/UIScreen.h>
#include <helpers/SensorManager.h>
#include <helpers/MultiSerialInterface.h>
#include <helpers/BaseChatMesh.h>   // MAX_TEXT_LEN
#include <helpers/TxtDataHelpers.h>  // TXT_TYPE_*
#include <Arduino.h>

#ifdef PIN_BUZZER
  #include <helpers/ui/buzzer.h>
#endif

#include "NodePrefs.h"
#include "MyMesh.h"

enum class UIEventType {
    none,
    contactMessage,
    channelMessage,
    roomMessage,
    advertReceivedFlood,
    advertReceivedZeroHop,
    ack
};

// What both on-device UIs (ui-new, ui-lvgl) offer main.cpp and
// MyMesh: lifecycle, the companion-link state, board/serial helpers, and the
// object MyMesh should talk to (meshListener()).
class UITaskBase {
protected:
  mesh::MainBoard* _board;
  MultiSerialInterface* _serial;   // the interface manager (main.cpp)
  bool _connected;

  UITaskBase(mesh::MainBoard* board, MultiSerialInterface* serial) : _board(board), _serial(serial) {
    _connected = false;
  }

  // hasConnection() means "a BLE companion app is connected". Not isConnected()
  // (true whenever the build has a USB serial port). Drives the BT
  // status indicator, pairing PIN, and the GPX-export collision warning — all
  // BLE-specific. The Auto buzzer mute / message-wake use isClientConnected()
  // (BLE *or* an open USB port) directly instead. Each UI calls this at the top
  // of its loop().
  void pollConnection() { setHasConnection(_serial->isBLEConnected()); }

  // ── The parts of shutdown() and the low-battery check every UI shares ──
  // Before the goodbye sound: whatever a screen not yet left still holds in
  // NodePrefs (they save on exit), the clock, the contacts' lazy write.
  static void saveBeforeShutdown() {
    the_mesh.savePrefs();
    the_mesh.saveRTCTime();
    the_mesh.flushDirtyContacts();
  }
  // After it: reboot, or the display, radio and GPS off and the board down.
  // The GPS goes through its provider: pins keep their state in nRF52
  // SYSTEMOFF, so the module would go on draining the battery.
  void powerDown(bool restart, DisplayDriver* display, SensorManager* sensors) {
    if (restart) { _board->reboot(); return; }
    if (display) {
      display->showPoweredOff();
      display->turnOff();
    }
    radio_driver.powerOff();
    if (sensors) {
      LocationProvider* loc = sensors->getLocationProvider();
      if (loc) loc->stop();
    }
    _board->powerOff();
  }
  // Settings > Power > Battery shutdown: `mv` smoothed with battEma() every
  // 8 s, under the threshold and not on USB power (charging would loop).
  static uint16_t battEma(uint16_t prev, uint16_t raw) {
    return prev == 0 ? raw : (uint16_t)((prev * 4u + raw) / 5u);   // alpha 0.2: the ADC jitters under load
  }
  bool lowBatteryShutdownDue(uint16_t mv, const NodePrefs* prefs) const {
    uint16_t low = prefs ? prefs->low_batt_mv : 0;
    return low > 0 && mv > 0 && mv < low && !_board->isExternalPowered();
  }

public:
  void setHasConnection(bool connected) {
    bool prev = _connected;
    _connected = connected;
    if (prev && !connected) onBLEDisconnected();
  }
  bool hasConnection() const { return _connected; }
  virtual void onBLEDisconnected() {}
  // True only when a BLE central is actually bonded/connected, right now
  // (hasConnection() is the same, as of the last pollConnection()). For
  // BLE-specific UI like the pairing-PIN prompt.
  bool isBLEConnected() const { return _serial->isBLEConnected(); }
  // True when a companion app is connected over any transport (BLE bonded or an
  // open USB-CDC port). For app-connected behaviour like Auto buzzer mute.
  bool isClientConnected() const { return _serial->isClientConnected(); }
  uint16_t getBattMilliVolts() const { return _board->getBattMilliVolts(); }
  // Bluetooth alone (USB and the rest stay on), remembered over a restart.
  bool isBluetoothEnabled() const { return _serial->isBluetoothEnabled(); }
  void enableBluetooth() { _serial->enableBluetooth(); the_mesh.rememberBle(true); }
  void disableBluetooth() { _serial->disableBluetooth(); the_mesh.rememberBle(false); }
  virtual void notify(UIEventType t = UIEventType::none) = 0;
  // Single choke point for every controlled power-down (low-battery auto-off,
  // long-press power-off, and every board.reboot() caller too): flush
  // prefs/RTC/contacts/trail before the board actually goes down or restarts,
  // so no exit path can silently skip a pending write. restart=true reboots,
  // false powers off.
  virtual void shutdown(bool restart = false) = 0;
  virtual void loop() = 0;

  // What main.cpp hands to MyMesh::setListener(): the UI Core.
  virtual MyMesh::Listener* meshListener() = 0;
};
