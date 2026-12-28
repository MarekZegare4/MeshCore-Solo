#pragma once

#include <MeshCore.h>
#include <Arduino.h>
#include <SPI.h>
#include <helpers/NRF52Board.h>

class WioTrackerL1Board : public NRF52BoardDCDC {
protected:
  uint8_t btn_prev_state;

public:
  WioTrackerL1Board() : NRF52Board("WioTrackerL1_OTA") {}
  void begin();

#if defined(P_LORA_TX_LED)
  void onBeforeTransmit() override {
    digitalWrite(P_LORA_TX_LED, HIGH);   // turn TX LED on
  }
  void onAfterTransmit() override {
    digitalWrite(P_LORA_TX_LED, LOW);   // turn TX LED off
  }
#endif

  uint16_t getBattMilliVolts() override {
    // VBAT_ENABLE is held HIGH (initVariant()): the divider is settled already.
    analogReadResolution(12);
    analogReference(AR_INTERNAL);
    int adcvalue = analogRead(PIN_VBAT_READ);
    return (adcvalue * ADC_MULTIPLIER * AREF_VOLTAGE) / 4.096;
  }

  const char* getManufacturerName() const override {
    return "Seeed Wio Tracker L1 1W";
  }

  // The radio's rail goes last: the base still talks to the chip.
  void shutdownPeripherals() override {
    NRF52BoardDCDC::shutdownPeripherals();
    // Its lines low with it: one left high feeds the chip that has no supply.
    SPI.end();
    static const uint8_t LINES[] = { P_LORA_NSS, P_LORA_RESET, P_LORA_SCLK, P_LORA_MOSI };
    for (uint8_t pin : LINES) {
      digitalWrite(pin, LOW);
      pinMode(pin, OUTPUT);
    }
    digitalWrite(SX126X_POWER_EN, LOW);
  }
};
