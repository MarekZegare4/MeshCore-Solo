/*
 * GDFU GFSK radio driver for the proxy side (SX126x, Arduino SPI; nRF52 and ESP32).
 *
 * Port of the GDFU Bootloader SX1262 HAL (https://github.com/jbrazio/gdfu-bootloader,
 * src/radio/gdfu_radio_hal.c, MIT License, Copyright (c) 2026 Joao Brazio; see
 * LICENSE-GDFU-MIT.txt). Same command sequence and RF settings as the target bootloader,
 * so both ends of the link are configured identically. Changes: Arduino SPI/GPIO instead of
 * nrfx, runtime pins/profile, optional RESET pin, packet RSSI read-out.
 */
#pragma once

#include <Arduino.h>
#include <SPI.h>

struct GdfuRadioPins {
  int8_t cs, reset, busy, dio1, rxen;   // rxen = -1 if the module has no RXEN line
  uint16_t reset_delay_ms;              // time after RESET release (boost / LDO / POR)
  int8_t sck, miso, mosi;               // LoRa SPI pins; all 0 = the board's default SPI pins
};

class GdfuRadio {
public:
  GdfuRadio(SPIClass& spi, const GdfuRadioPins& pins) : _spi(spi), _p(pins) {}

  // profile: 1 = 433.175 MHz, 2 = 864.1 MHz, 3 = 915 MHz. TX power in dBm at the chip (10..22).
  bool begin(uint8_t profile, uint8_t tx_dbm);
  bool setTxPower(uint8_t dbm);
  bool send(const uint8_t* buf, size_t len, uint32_t timeout_ms);
  // Returns true when a packet arrived; *rssi is the packet RSSI in dBm.
  bool recv(uint8_t* buf, size_t cap, size_t* out_len, int8_t* rssi, uint32_t timeout_ms);
  void standby();

  static uint32_t profileFrequency(uint8_t profile);

private:
  uint8_t _tx_buf[258];   // WriteBuffer command + payload
  uint8_t _rx_raw[256];   // ReadBuffer status + payload
  SPIClass& _spi;
  GdfuRadioPins _p;
  uint8_t _profile = 1;

  bool waitBusy(uint32_t timeout_us);
  bool cmdWrite(const uint8_t* cmd, size_t len);
  bool cmdRead(const uint8_t* wbuf, size_t wlen, uint8_t* rbuf, size_t rlen);
  void frontEndRx(bool on);
};
