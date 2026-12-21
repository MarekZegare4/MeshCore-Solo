#pragma once

#include <RadioLib.h>
#include "MeshCore.h"

#ifndef SX126X_REGISTER_PATCH
  #define SX126X_REGISTER_PATCH 1
#endif

#ifndef SOLO_TCXO_DELAY_US
  #define SOLO_TCXO_DELAY_US 1600   // the TCXO's start-up allowance on each wake (std_init())
#endif

class CustomSX1262 : public SX1262 {
  uint32_t _preambleMillis = 66;
  uint32_t _maxPayloadMillis = 3934;
  uint32_t _activityAt = 0;
  bool _headerSeen = false;
  bool _tcxo = false;   // std_init() set up a TCXO, waited for on every wake
  uint32_t _tcxo_us = SOLO_TCXO_DELAY_US;

  // The bus std_init() was given, for reinit(): a board's own SPIClass (most
  // ESP32 ones keep one in target.cpp, the Module bound to it), never assumed
  // to be the global SPI -- a hard reset that began that one on the same pins
  // took them from the radio's bus, and its next transfer hung (the loop
  // watchdog's restart).
  #ifdef RP2040_PLATFORM
  SPIClassRP2040* _spi = NULL;
  #else
  SPIClass* _spi = NULL;
  #endif

  public:
    CustomSX1262(Module *mod) : SX1262(mod) { }

    // The chip reset and set up again on the bus it was first set up on.
    bool reinit() { return std_init(_spi); }

  #ifdef RP2040_PLATFORM
    bool std_init(SPIClassRP2040* spi = NULL)
  #else
    bool std_init(SPIClass* spi = NULL)
  #endif
    {
      _spi = spi;
  #ifdef SX126X_DIO3_TCXO_VOLTAGE
      float tcxo = SX126X_DIO3_TCXO_VOLTAGE;
  #else
      float tcxo = 1.6f;
  #endif

  #ifdef LORA_CR
      uint8_t cr = LORA_CR;
  #else
      uint8_t cr = 5;
  #endif

  #ifdef SX126X_USE_REGULATOR_LDO
      constexpr bool useRegulatorLDO = SX126X_USE_REGULATOR_LDO;
  #else
      constexpr bool useRegulatorLDO = false;
  #endif

      MESH_DEBUG_PRINTLN("SX1262 regulator requested: %s", useRegulatorLDO ? "LDO" : "DC-DC");

  #if defined(P_LORA_SCLK)
    #ifdef NRF52_PLATFORM
      if (spi) { spi->setPins(P_LORA_MISO, P_LORA_SCLK, P_LORA_MOSI); spi->begin(); }
    #elif defined(RP2040_PLATFORM)
      if (spi) {
        spi->setMISO(P_LORA_MISO);
        //spi->setCS(P_LORA_NSS); // Setting CS results in freeze
        spi->setSCK(P_LORA_SCLK);
        spi->setMOSI(P_LORA_MOSI);
        spi->begin();
      }
    #else
      if (spi) spi->begin(P_LORA_SCLK, P_LORA_MISO, P_LORA_MOSI);
    #endif
  #endif
  #if defined(NUM_PA_POINTS) && defined(TX_GAIN_LORA)
      // With an external-PA gain curve LORA_TX_POWER is the *radiated* power (it
      // can exceed the SX1262's own 22 dBm ceiling, which makes begin() fail
      // with ERR_INVALID_OUTPUT_POWER), not a chip register value. Init at the
      // lowest register setting; RadioLibWrapper::setTxPower() applies the real
      // one through the curve once the radio is up.
      constexpr int8_t init_power = 0;
  #else
      constexpr int8_t init_power = LORA_TX_POWER;
  #endif
      int status = begin(LORA_FREQ, LORA_BW, LORA_SF, cr, RADIOLIB_SX126X_SYNC_WORD_PRIVATE, init_power, 16, tcxo, useRegulatorLDO);
      // if radio init fails with -707/-706, try again with tcxo voltage set to 0.0f
      if (status == RADIOLIB_ERR_SPI_CMD_FAILED || status == RADIOLIB_ERR_SPI_CMD_INVALID) {
        MESH_DEBUG_PRINTLN("SX1262 init failed with error %d, retrying with TCXO at 0.0V", status);
        tcxo = 0.0f;
        status = begin(LORA_FREQ, LORA_BW, LORA_SF, cr, RADIOLIB_SX126X_SYNC_WORD_PRIVATE, init_power, 16, tcxo, useRegulatorLDO);
      }
      if (status != RADIOLIB_ERR_NONE) {
        Serial.print("ERROR: radio init failed: ");
        Serial.println(status);
        return false;  // fail
      }
      // RadioLib waits 5 ms for the TCXO on every wake (every RX duty-cycle
      // listen, every receive or transmit started from standby). Measured
      // enough by IoTThinks (PowerSaving firmware): 150-400 us on five
      // modules; SOLO_TCXO_DELAY_US keeps 4x the worst. Recalibrated after,
      // as the datasheet wants once the TCXO is set up (13.3.6).
      _tcxo = this->tcxoVoltage > 0.0f;   // begin() may have fallen back to a crystal
      if (_tcxo && setTCXO(this->tcxoVoltage, SOLO_TCXO_DELAY_US) == RADIOLIB_ERR_NONE) {
        calibrate(RADIOLIB_SX126X_CALIBRATE_ALL);
        delay(50);
        calibrateImage(this->freqMHz);   // calibrate(0x7F) leaves the image at 902-928 MHz
        _tcxo_us = SOLO_TCXO_DELAY_US;
      } else {
        _tcxo_us = 5000;   // RadioLib's, as begin() left it
      }
    
      setCRC(1);
  
  #ifdef SX126X_CURRENT_LIMIT
      setCurrentLimit(SX126X_CURRENT_LIMIT);
  #endif
  #ifdef SX126X_DIO2_AS_RF_SWITCH
      setDio2AsRfSwitch(SX126X_DIO2_AS_RF_SWITCH);
  #endif
  #ifdef SX126X_RX_BOOSTED_GAIN
      setRxBoostedGainMode(SX126X_RX_BOOSTED_GAIN);
  #endif
  #if defined(SX126X_RXEN) || defined(SX126X_TXEN)
    #ifndef SX126X_RXEN
      #define SX126X_RXEN RADIOLIB_NC
    #endif
    #ifndef SX126X_TXEN
      #define SX126X_TXEN RADIOLIB_NC
    #endif
      setRfSwitchPins(SX126X_RXEN, SX126X_TXEN);
  #endif 

      applyAgcLockupFix();

      MESH_DEBUG_PRINTLN("SX1262 status=0x%02X device_errors=0x%04X", getStatus(), getDeviceErrors());

      return true;  // success
    }

    // Prevent AGC lockup under strong off-channel interference (upstream #3824:
    // without it a strong signal a few MHz off channel can leave the AGC stuck
    // at low gain, the node deaf until receive restarts; measured on the Wio
    // Tracker L1 among others). Build with -D SX126X_REGISTER_PATCH=0 to disable.
    // Also put on the chip's sleep retention list: the power-save RX duty cycle
    // sleeps the chip between listens. Call again after setRxBoostedGainMode(),
    // which rewrites that list with its own register alone.
    void applyAgcLockupFix() {
    #if SX126X_REGISTER_PATCH
      uint8_t r_data = 0;
      readRegister(0x8B5, &r_data, 1);
      r_data |= 0x01;
      writeRegister(0x8B5, &r_data, 1);
      retainRegister(0x8B5);
    #endif
    }

    // Adds a register to the list the SX126x restores on waking from warm
    // sleep (datasheet 9.6: count at 0x029F, then up to 4 big-endian addresses).
    void retainRegister(uint16_t reg) {
      uint8_t list[9] = { 0 };
      if (readRegister(RADIOLIB_SX126X_REG_RX_GAIN_RETENTION_0, list, sizeof(list)) != RADIOLIB_ERR_NONE) return;
      uint8_t n = list[0] > 4 ? 0 : list[0];
      for (uint8_t i = 0; i < n; i++)
        if (((uint16_t)list[1 + 2 * i] << 8 | list[2 + 2 * i]) == reg) return;
      if (n == 4) return;
      list[1 + 2 * n] = reg >> 8;
      list[2 + 2 * n] = reg & 0xFF;
      list[0] = n + 1;
      writeRegister(RADIOLIB_SX126X_REG_RX_GAIN_RETENTION_0, list, sizeof(list));
    }

    uint32_t tcxoDelayUs() const { return _tcxo ? _tcxo_us : 0; }

    // Same IRQs as startReceive() (the preamble one for isReceiving()).
    int16_t startReceiveDutyCycle(uint32_t rxPeriod, uint32_t sleepPeriod) {
      int16_t e = SX1262::startReceiveDutyCycle(rxPeriod, sleepPeriod,
          RADIOLIB_IRQ_RX_DEFAULT_FLAGS | (1UL << RADIOLIB_IRQ_PREAMBLE_DETECTED), RADIOLIB_IRQ_RX_DEFAULT_MASK);
      // RadioLib stages RX through standby, which leaves a host-driven RXEN
      // switch idle: back to RX for the whole cycle.
      if (e == RADIOLIB_ERR_NONE) this->mod->setRfSwitchState(Module::MODE_RX);
      return e;
    }

    int16_t startReceive() override {
      // include the PREAMBLE_DETECTED irq bit in reported flags
      return SX1262::startReceive(RADIOLIB_SX126X_RX_TIMEOUT_INF, RADIOLIB_IRQ_RX_DEFAULT_FLAGS | (1UL << RADIOLIB_IRQ_PREAMBLE_DETECTED), RADIOLIB_IRQ_RX_DEFAULT_MASK, 0);
    }

    bool isReceiving() {
      uint32_t irq = getIrqFlags();
      bool preamble = irq & RADIOLIB_SX126X_IRQ_PREAMBLE_DETECTED; // bit 2
      bool header   = irq & RADIOLIB_SX126X_IRQ_HEADER_VALID;      // bit 4
      bool hdrErr   = irq & RADIOLIB_SX126X_IRQ_HEADER_ERR;        // bit 5
      uint32_t now  = millis();
      if (hdrErr) {
        clearIrqFlags(RADIOLIB_SX126X_IRQ_PREAMBLE_DETECTED | RADIOLIB_SX126X_IRQ_HEADER_VALID | RADIOLIB_SX126X_IRQ_HEADER_ERR | RADIOLIB_SX126X_IRQ_SYNC_WORD_VALID);
        _activityAt = 0;
        _headerSeen = false;
        return false;
      }
      if (!header && _headerSeen) {
        // something cleared the header flag, reset our state.
        _activityAt = 0; _headerSeen = false;
        return false;
      }

      if (header) {
        if (!_headerSeen) { _headerSeen = true; _activityAt = now; };
        if (now - _activityAt > _maxPayloadMillis) {
          MESH_DEBUG_PRINTLN("Clearing header IRQ after %ums", _maxPayloadMillis);
          clearIrqFlags(RADIOLIB_SX126X_IRQ_PREAMBLE_DETECTED | RADIOLIB_SX126X_IRQ_HEADER_VALID | RADIOLIB_SX126X_IRQ_HEADER_ERR | RADIOLIB_SX126X_IRQ_SYNC_WORD_VALID);
          _activityAt = 0; _headerSeen = false;
          return false;
        }
        return true;
      }
      if (preamble) {
        if (_activityAt == 0) _activityAt = now;
        if (now - _activityAt > _preambleMillis) {
          clearIrqFlags(RADIOLIB_SX126X_IRQ_PREAMBLE_DETECTED);
          _activityAt = 0;
          MESH_DEBUG_PRINTLN("Clearing preamble IRQ after %ums", _preambleMillis);

          return false;
        }
        return true;
      }
      _activityAt = 0; _headerSeen = false;
      return false;
    }

    void setPreambleMillis(uint32_t preambleMillis) {
      _preambleMillis = preambleMillis;
      MESH_DEBUG_PRINTLN("Set _preambleMillis=%u", _preambleMillis);
    }
    void setMaxPayloadMillis(uint32_t payloadMillis) {
      _maxPayloadMillis = payloadMillis;
      MESH_DEBUG_PRINTLN("Set _maxPayloadMillis=%u", _maxPayloadMillis);
    }

    bool getRxBoostedGainMode() {
      uint8_t rxGain = 0;
      readRegister(RADIOLIB_SX126X_REG_RX_GAIN, &rxGain, 1);
      return (rxGain == RADIOLIB_SX126X_RX_GAIN_BOOSTED);
    }
};