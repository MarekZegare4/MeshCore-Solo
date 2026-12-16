/*
 * GDFU proxy mode for MeshCore companions (nRF52 / Bluefruit, ESP32 / Bluedroid).
 *
 * The companion acts as a GDFU proxy: the GDFU app connects over Bluetooth, and the
 * companion forwards the firmware over its own LoRa module in GFSK mode to a repeater
 * running the GDFU bootloader. It implements the published GDFU contracts:
 *   - BLE (app <-> proxy):  gdfu-proxy docs/PROTOCOL_BLE.md
 *   - RF  (proxy <-> target): gdfu-bootloader docs/PROTOCOL_DFU_GFSK.md
 * Written from those protocol documents (not derived from the GPL proxy firmware).
 *
 * The mode owns the board until reset: no mesh, no companion BLE. Enter it at boot
 * (see gdfuProxyRequested()), leave it with RESET.
 */
#pragma once

#include <Arduino.h>

class DisplayDriver;

struct GdfuProxyBoardConfig {
  int8_t cs, reset, busy, dio1, rxen;
  uint16_t reset_delay_ms;
  uint8_t profile_mask;     // bit0 = profile 1 (433), bit1 = 2 (868), bit2 = 3 (915)
  uint8_t default_profile;
  int8_t pa_gain_db;        // external PA gain, only for the on-screen output power
  int8_t led;               // status LED, -1 if none
  const char* release;      // RELEASE_VERSION string
  int8_t sck, miso, mosi;   // SPI pins; leave 0 (omit) to use the board's default SPI pins
};

// Never returns: runs the proxy until reset. disp may be NULL.
void gdfuProxyRun(const GdfuProxyBoardConfig& cfg, DisplayDriver* disp);

#if defined(NRF52_PLATFORM)
// Boot request across a reset, in GPREGRET2 (kept over a soft reset, cleared at power-up).
// MeshCore's power management captures and clears that register early in boot
// (g_nrf52_shutdown_reason), so the check reads the captured value when it is built in.
#define GDFU_PROXY_BOOT_MARK 0x47   // 'G'

// Arms the request; the caller then reboots (e.g. through its normal shutdown path).
void gdfuProxyRequestBoot();
// True once per armed request; clears it. Call before BLE is started.
bool gdfuProxyBootRequested();
#endif
