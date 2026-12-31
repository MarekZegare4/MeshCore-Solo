#if defined(ESP32) && HAS_DRONE_RX
#include "DroneRx.h"
#include <Arduino.h>
#include "../LoopNap.h"
#include <esp_wifi.h>
#include <host/ble_gap.h>
#include <host/ble_hs.h>
#ifdef min               // NimBLE's own, in the way of others' min()
#undef min
#undef max
#endif

namespace air {
namespace {
struct Heard { uint8_t mac[6]; int8_t rssi; uint8_t n; uint8_t data[RemoteId::PACK]; };
const int ROOM = 8;
EXT_RAM_BSS_ATTR Heard s_q[ROOM];
volatile uint8_t s_in = 0, s_out = 0;
portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
DroneRx::Stats s_stats = {};
volatile bool s_scanning = false;

void put(const uint8_t* mac, bool turned, int rssi, const uint8_t* p, int n) {   // Bluetooth's task or WiFi's
  if (n < RemoteId::MSG || n > RemoteId::PACK) return;
  portENTER_CRITICAL(&s_mux);
  const uint8_t next = (s_in + 1) % ROOM;
  if (next == s_out) s_stats.lost++;
  else {
    Heard& h = s_q[s_in];
    for (int i = 0; i < 6; i++) h.mac[i] = mac[turned ? 5 - i : i];
    h.rssi = (int8_t)rssi;
    h.n = (uint8_t)n;
    memcpy(h.data, p, n);
    s_in = next;
  }
  portEXIT_CRITICAL(&s_mux);
  loopnap::wake();
}
void onFrame(void* buf, wifi_promiscuous_pkt_type_t type) {
  if (type != WIFI_PKT_MGMT) return;
  const wifi_promiscuous_pkt_t* k = (const wifi_promiscuous_pkt_t*)buf;
  s_stats.frames++;
  int n = 0;
  const uint8_t* p = RemoteId::inFrame(k->payload, (int)k->rx_ctrl.sig_len - 4, n);   // less its check
  if (p) { s_stats.wifi++; put(k->payload + 10, false, k->rx_ctrl.rssi, p, n); }
}
int onAdvert(struct ble_gap_event* e, void*) {
  if (e->type == BLE_GAP_EVENT_DISC_COMPLETE) { s_scanning = false; return 0; }
  if (e->type != BLE_GAP_EVENT_DISC) return 0;
  s_stats.adverts++;
  int n = 0;
  const uint8_t* p = RemoteId::inAdvert(e->disc.data, e->disc.length_data, n);
  if (p) { s_stats.ble++; put(e->disc.addr.val, true, e->disc.rssi, p, n); }
  return 0;
}
}  // namespace

void DroneRx::tick(uint32_t now, bool bluetooth, Wifi wifi) {
  if (bluetooth && (!_ble || !s_scanning) && (int32_t)(now - _next_ble) >= 0) {
    _next_ble = now + 2000;                            // the host was started again, or isn't up yet
    uint8_t own;
    ble_gap_disc_params p = {};
    p.passive = 1;
    p.itvl = 160;                                      // of 100 ms, 50: the rest is WiFi's
    p.window = 80;
    if (ble_hs_synced() && !ble_hs_id_infer_auto(0, &own)) {
      const int e = ble_gap_disc(own, BLE_HS_FOREVER, &p, onAdvert, nullptr);
      s_stats.error = e;
      s_scanning = !e || e == BLE_HS_EALREADY;
      _ble |= s_scanning;
    }
  } else if (!bluetooth && _ble) {
    if (s_scanning) ble_gap_disc_cancel();
    s_scanning = _ble = false;
    _next_ble = 0;
  }
  if (wifi != _wifi) {
    if (wifi == NO_WIFI) {
      esp_wifi_set_promiscuous(false);
      esp_wifi_set_promiscuous_rx_cb(nullptr);
    } else if (_wifi == NO_WIFI) {
      const wifi_promiscuous_filter_t f = { WIFI_PROMIS_FILTER_MASK_MGMT };
      esp_wifi_set_promiscuous_filter(&f);
      esp_wifi_set_promiscuous_rx_cb(onFrame);
      if (esp_wifi_set_promiscuous(true) != ESP_OK) return;   // the next time
    }
    _wifi = wifi;
    _hop_ms = 0;
    s_stats.channel = 0;
  }
  // They are told to be on 6; many are where their own link is. One of the
  // others in turn, so each comes round in some nine seconds.
  if (_wifi == HOP && (!_hop_ms || (int32_t)(now - _hop_ms) >= 0)) {
    static const uint8_t OTHERS[] = { 1, 11, 3, 9, 13, 5, 7, 2, 10, 4, 12, 8 };
    const bool six = _hop % 2 == 0;
    s_stats.channel = six ? 6 : OTHERS[_hop / 2 % sizeof(OTHERS)];
    esp_wifi_set_channel(s_stats.channel, WIFI_SECOND_CHAN_NONE);
    _hop = (_hop + 1) % (2 * sizeof(OTHERS));
    _hop_ms = (now + (six ? 450 : 250)) | 1;
  }
}

bool DroneRx::take(uint8_t mac[6], uint8_t* data, int& n, float& rssi) {
  bool got = false;
  portENTER_CRITICAL(&s_mux);
  if (s_out != s_in) {
    const Heard& h = s_q[s_out];
    memcpy(mac, h.mac, 6);
    memcpy(data, h.data, h.n);
    n = h.n;
    rssi = h.rssi;
    s_out = (s_out + 1) % ROOM;
    got = true;
  }
  portEXIT_CRITICAL(&s_mux);
  return got;
}
DroneRx::Stats DroneRx::stats() const { Stats s = s_stats; s.scanning = s_scanning; return s; }
}  // namespace air
#endif
