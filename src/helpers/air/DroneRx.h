#pragma once
// Drones' Remote ID heard by the ESP32-S3's own radio: Bluetooth's advertising
// channels, listened to beside a phone's connection, and WiFi's management
// frames. Only listens. What it says is read by RemoteId.h.
//
// WiFi has to be on already (its driver started, joined to nothing or to a
// network): somebody else's business (LvglPort.h, netHear()).
#include "RemoteId.h"

namespace air {
class DroneRx {
public:
  enum Wifi : uint8_t { NO_WIFI, STAY, HOP };          // HOP: over the channels, mostly on 6; STAY: the network's own
  // On every pass of the loop. The last of them with false, NO_WIFI lets go of all.
  void tick(uint32_t now, bool bluetooth, Wifi wifi);
  void end() { tick(0, false, NO_WIFI); }
  // One more message, or false. `mac`: whose; `data`: RemoteId::PACK bytes.
  bool take(uint8_t mac[6], uint8_t* data, int& n, float& rssi);

  struct Stats { uint32_t adverts, frames, ble, wifi, lost; uint8_t channel; bool scanning; int error; };   // all that was heard; of drones
  Stats stats() const;
private:
  Wifi _wifi = NO_WIFI;
  bool _ble = false;
  uint32_t _next_ble = 0, _hop_ms = 0;
  uint8_t _hop = 0;
};
}  // namespace air
