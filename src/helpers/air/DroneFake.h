#pragma once
// Made-up drones for the simulator and the screens' tests, as they'd be heard:
// one by WiFi, all it says in one go; one by Bluetooth, a bit at a time.
#include "DroneRx.h"
#include <Arduino.h>

namespace air {
void DroneRx::tick(uint32_t now, bool bluetooth, Wifi wifi) {
  if (bluetooth && !_ble) _next_ble = now;             // on since
  _ble = bluetooth;
  _wifi = wifi;
}
bool DroneRx::take(uint8_t mac[6], uint8_t* data, int& n, float& rssi) {
  static uint32_t next[2];
  static int says = 0;
  const uint32_t now = millis();
  for (int k = 0; k < 2; k++) {
    if (!(k ? _ble : _wifi != NO_WIFI) || now - _next_ble < 2500 || (int32_t)(now - next[k]) < 0) continue;
    next[k] = now + (k ? 300 : 1000);
    const float t = (now % 100000) / 1000.0f, a = t * 2 * (float)M_PI / (k ? 50 : 25);
    const float r = k ? 150 : 70, dir = fmodf(a * 180 / (float)M_PI + 90, 360);
    const double lat = 50.061430 + (k ? -0.0080 : 0.0055) + r * cosf(a) / 111320, lon = 19.936580 + (k ? 0.0105 : 0.0050) + r * sinf(a) / 71450;
    auto le = [](uint8_t* p, uint32_t v, int b) { for (int i = 0; i < b; i++) p[i] = (uint8_t)(v >> 8 * i); };
    uint8_t m[3][RemoteId::MSG] = {};
    m[0][0] = 0x02;                                    // its name
    m[0][1] = 0x12;
    memcpy(&m[0][2], k ? "NTT7XK00A1204417" : "1581F5FKD229T00B7ABC", k ? 16 : 20);
    m[1][0] = 0x12;                                    // its place
    m[1][1] = 0x20 | (dir >= 180 ? 2 : 0);
    m[1][2] = (uint8_t)((int)dir % 180);
    m[1][3] = (uint8_t)(r * 2 * (float)M_PI / (k ? 50 : 25) * 4);
    m[1][4] = k ? 4 : 0;
    le(&m[1][5], (uint32_t)(int32_t)lround(lat * 1e7), 4);
    le(&m[1][9], (uint32_t)(int32_t)lround(lon * 1e7), 4);
    le(&m[1][15], (uint32_t)((k ? 355 : 318) + 1000) * 2, 2);
    m[2][0] = 0x42;                                    // the pilot's, or where it took off
    m[2][1] = k ? 0 : 1;
    le(&m[2][2], (uint32_t)(int32_t)lround((50.061430 + (k ? -0.0055 : 0.0032)) * 1e7), 4);
    le(&m[2][6], (uint32_t)(int32_t)lround((19.936580 + (k ? 0.0075 : 0.0035)) * 1e7), 4);
    for (int i = 0; i < 6; i++) mac[i] = (uint8_t)(k ? 0x50 + i : 0x20 + i);
    rssi = k ? -84 : -71;
    if (k) { n = RemoteId::MSG; memcpy(data, m[says++ % 3], n); return true; }
    data[0] = 0xF2; data[1] = RemoteId::MSG; data[2] = 3;
    memcpy(data + 3, m, sizeof(m));
    n = 3 + (int)sizeof(m);
    return true;
  }
  return false;
}
DroneRx::Stats DroneRx::stats() const { return {}; }
}  // namespace air
