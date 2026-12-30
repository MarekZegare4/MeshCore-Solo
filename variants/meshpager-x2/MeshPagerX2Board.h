#pragma once

#include <Arduino.h>
#include <Wire.h>
#include "helpers/ESP32Board.h"

// ---------------------------------------------------------------------------
// Seeed MeshPager X2: ESP32-S3 (32 MB flash, 8 MB PSRAM) + Wio-LR2021
//
// A TCA6424A expander (I2C 0x22 on Wire) carries the keys, the power rails and
// the resets, and the board's own power: on battery it stays on only while
// PWR_HOLD is high. begin() raises that first of all; the side button feeds
// the board until then, and powerOff() lets it go.
//
// The second bus (Wire1) has the sensors and the audio codecs.
// Pin map: Seeed's wiki and schematic V1.0, checked on a unit (2026-12-28).
// ---------------------------------------------------------------------------

#define TCA6424_ADDR 0x22

// Expander pins: port * 8 + bit
#define EXP_PIN_KEY_UP        0   // inputs, low while pressed
#define EXP_PIN_KEY_DOWN      1
#define EXP_PIN_KEY_LEFT      2
#define EXP_PIN_KEY_RIGHT     3
#define EXP_PIN_KEY_OK        4
#define EXP_PIN_CHARGE_STAT   6   // input, low while charging
#define EXP_PIN_SD_DETECT     7   // input
#define EXP_PIN_SENSOR_EN    12   // sensors and audio codecs
#define EXP_PIN_TF_EN        13   // microSD
#define EXP_PIN_LCD_EN       14
#define EXP_PIN_GNSS_VRTC    15   // the receiver's backup supply: a warm start next time
#define EXP_PIN_GNSS_EN      16
#define EXP_PIN_BAT_ADC_EN   17   // battery divider
#define EXP_PIN_PA_EN        18   // speaker amplifier
#define EXP_PIN_USB_IN       19   // input, high on USB power
#define EXP_PIN_PWR_HOLD     20
#define EXP_PIN_LCD_RST      21
#define EXP_PIN_LORA_RST     22
#define EXP_PIN_GNSS_RST     23

class MeshPagerX2Board : public ESP32Board {
public:
  void begin();
  uint16_t getBattMilliVolts() override;
  const char* getManufacturerName() const override { return "Seeed MeshPager X2"; }
  bool isExternalPowered() override;
  bool hasChargerState() const override { return true; }
  bool isChargerActive() override;
  void powerOff() override;
  void onBootComplete() override;

  uint8_t readKeys();   // a bit for every key held: up, down, left, right, OK, Return (ui-lvgl/Board.h)
  bool readPowerButton() const { return digitalRead(PIN_POWER_BTN) == HIGH; }

  void setSpeakerAmp(bool on) { expWrite(EXP_PIN_PA_EN, on); }
  void holdRadioReset(bool on) { expWrite(EXP_PIN_LORA_RST, !on); }
  // Off for a moment only, the GPS module doesn't start again: it stays silent
  // until its next real power-up. 0.1 s is enough on a unit; gnssRested() says
  // when it has been off for longer than that.
  void setGnssPower(bool on);
  bool gnssRested() const { return millis() - _gnss_off_ms >= 300; }

private:
  uint8_t _out[3] = { 0, 0, 0 };            // the output registers as written
  uint8_t _cfg[3] = { 0xFF, 0xFF, 0xFF };   // 1: input
  uint8_t _in[3] = { 0xFF, 0xFF, 0 };       // the inputs last read
  bool _expander_ok = false;
  uint32_t _in_ms = 0;
  bool _gnss_on = true;                     // a restart may have left it on
  uint32_t _gnss_off_ms = 0;
  uint16_t _batt_mv = 0;                    // the last reading, used again for a while
  uint32_t _batt_ms = 0;

  bool expReg(uint8_t reg, uint8_t val);
  bool expWrite(uint8_t pin, bool level);   // makes it an output too
  void expRead();                           // the inputs, when they have changed
};
