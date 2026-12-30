#pragma once

#include <RadioLib.h>
#include "MeshCore.h"

class CustomLR2021 : public LR2021 {
  uint32_t _preambleMillis = 66;
  uint32_t _maxPayloadMillis = 3934;
  uint32_t _activityAt = 0;
  bool _headerSeen = false;
  // hearPulses(): what it was told, and what is read already
  uint8_t _pulse_bytes = 14, _pulses_left = 0;
  float _pulse_dbm = 0, _pulse_mhz = 0;
  int _pulse_gate = 0;
  bool _pulses = false;
  uint32_t _pulse_reg = 0;
  // last applied gain level per RX path, mirroring RadioLib's gainModeLf/gainModeHf defaults
  uint8_t _rx_gain_lf = RADIOLIB_LR2021_RX_BOOST_LF;
  uint8_t _rx_gain_hf = RADIOLIB_LR2021_RX_BOOST_HF;

  public:
    CustomLR2021(Module *mod) : LR2021(mod) { irqDioNum = LR2021_IRQ_DIO; }

    bool std_init(SPIClass* spi = NULL)
    {
      
  #ifdef LR2021_TCXO_VOLTAGE
      float tcxo = LR2021_TCXO_VOLTAGE;
  #else
      float tcxo = 1.6f;
  #endif

  #ifdef LORA_CR
      uint8_t cr = LORA_CR;
  #else
      uint8_t cr = 5;
  #endif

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
      int status = begin(LORA_FREQ, LORA_BW, LORA_SF, cr, RADIOLIB_LR2021_LORA_SYNC_WORD_PRIVATE, LORA_TX_POWER, 16, tcxo);
      // if radio init fails with -707/-706, try again with tcxo voltage set to 0.0f
      if (status == RADIOLIB_ERR_SPI_CMD_FAILED || status == RADIOLIB_ERR_SPI_CMD_INVALID) {
        tcxo = 0.0f;
        status = begin(LORA_FREQ, LORA_BW, LORA_SF, cr, RADIOLIB_LR2021_LORA_SYNC_WORD_PRIVATE, LORA_TX_POWER, 16, tcxo);
      }
      if (status != RADIOLIB_ERR_NONE) {
        Serial.print("ERROR: radio init failed: ");
        Serial.println(status);
        return false;  // fail
      }
    
      setCRC(2);
      explicitHeader();

      
    #ifdef LR2021_RX_BOOSTED_GAIN
      setRxBoostedGainMode(LR2021_RX_BOOSTED_GAIN);
    #endif

      return true;  // success
    }
    
    float getFreqMHz() const { return freqMHz; }

    bool isHighFreqPath() const { return freqMHz > RADIOLIB_LR2021_LF_CUTOFF_FREQ; }

    int16_t setRxBoostedGainMode(uint8_t level) {
      uint8_t& applied = isHighFreqPath() ? _rx_gain_hf : _rx_gain_lf;
      int16_t status = LR2021::setRxBoostedGainMode(level);
      if (status == RADIOLIB_ERR_NONE) {
        applied = level;
      } else {
        // RadioLib caches the level before sending it; restore it so the next startReceive keeps the old gain
        LR2021::setRxBoostedGainMode(applied);
      }
      return status;
    }

    bool getRxBoostedGainMode() const { return (isHighFreqPath() ? _rx_gain_hf : _rx_gain_lf) != 0; }

    // Out of sleep(): NSS held low for 100 us (datasheet 4.4.1). The two-byte
    // NOP of RadioLib's standby() is over too soon to count on. After upstream PR #4200.
    int16_t wakeFromSleep() {
      mod->hal->digitalWrite(P_LORA_NSS, mod->hal->GpioLevelLow);
      mod->hal->delayMicroseconds(100);
      mod->hal->digitalWrite(P_LORA_NSS, mod->hal->GpioLevelHigh);
      return LR2021::standby(RADIOLIB_LR2021_STANDBY_RC, false);   // waits for BUSY
    }

    // The packet is out, or a new receive starts: isReceiving() times the next
    // one from its own start. With the last one's it would give up on an intact
    // packet right behind, and clear its header (upstream PR #3956; here at
    // readData() too, the receiver going on without a startReceive()).
    int16_t readData(uint8_t* data, size_t len) override {
      _activityAt = 0; _headerSeen = false;
      return LR2021::readData(data, len);
    }

    int16_t startReceive() override {
      _activityAt = 0; _headerSeen = false;
      // include the PREAMBLE_DETECTED irq bit in reported flags
      return LR2021::startReceive(RADIOLIB_LR2021_RX_TIMEOUT_INF, RADIOLIB_IRQ_RX_DEFAULT_FLAGS | (1UL << RADIOLIB_IRQ_PREAMBLE_DETECTED), RADIOLIB_IRQ_RX_DEFAULT_MASK, 0);
    }

    bool isReceiving() {
      uint32_t irq = getIrqStatus();
      bool preamble = irq & RADIOLIB_LR2021_IRQ_PREAMBLE_DETECTED;  // bit 5
      bool header   = irq & RADIOLIB_LR2021_IRQ_LORA_HEADER_VALID;  // bit 6
      bool hdrErr   = irq & RADIOLIB_LR2021_IRQ_LORA_HDR_CRC_ERROR; // bit 9
      uint32_t now  = millis();
      if (hdrErr) {
        clearIrqFlags(RADIOLIB_LR2021_IRQ_PREAMBLE_DETECTED | RADIOLIB_LR2021_IRQ_LORA_HEADER_VALID | RADIOLIB_LR2021_IRQ_LORA_HDR_CRC_ERROR);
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
          clearIrqFlags(RADIOLIB_LR2021_IRQ_PREAMBLE_DETECTED | RADIOLIB_LR2021_IRQ_LORA_HEADER_VALID | RADIOLIB_LR2021_IRQ_LORA_HDR_CRC_ERROR);
          _activityAt = 0; _headerSeen = false;
          return false;
        }
        return true;
      }
      if (preamble) {
        if (_activityAt == 0) _activityAt = now;
        if (now - _activityAt > _preambleMillis) {
          clearIrqFlags(RADIOLIB_LR2021_IRQ_PREAMBLE_DETECTED);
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


    uint8_t getSpreadingFactor() const { return spreadingFactor; }

    // To listen to others than the mesh, without the reset begin() makes. Back
    // to it: begin() again. A FSK packet is always `bytes` long, unchecked.
    int16_t hearFsk(float mhz, uint32_t bps, uint32_t dev_hz, const uint8_t* sync, uint8_t sync_len, uint8_t bytes) {
      int16_t e = standby();
      if (!e) e = donePulses();
      if (!e) e = setPacketType(RADIOLIB_LR2021_PACKET_TYPE_GFSK);
      if (!e) e = setFrequency(mhz);
      bitRate = bps;
      frequencyDev = dev_hz;
      pulseShape = RADIOLIB_LR2021_GFSK_BPSK_FLRC_OOK_SHAPING_GAUSS_BT_0_5;
      rxBandwidth = RADIOLIB_LR2021_GFSK_OOK_RX_BW_238_1;
      if (!e) e = setGfskModulationParams(bitRate, pulseShape, rxBandwidth, frequencyDev);
      preambleLengthGFSK = 16;
      preambleDetLength = 8;
      addrComp = 0;
      packetType = RADIOLIB_LR2021_GFSK_OOK_PACKET_FORMAT_FIXED;
      implicitLen = bytes;
      crcTypeGFSK = RADIOLIB_LR2021_GFSK_OOK_CRC_OFF;
      whitening = 0;
      if (!e) e = setGfskSyncword(sync, sync_len, true);
      return e ? e : startReceive();   // which sends the packet's shape
    }
    // ADS-B at 1090 MHz, over what the datasheet promises (960) but heard:
    // pulses of half a microsecond, packets of `bytes`, unchecked. The settings
    // are those of RadioLib's ADSB example and of SkyBlip's receiver (both MIT).
    // Read by readPulses().
    int16_t hearPulses(float mhz, int dbm, uint8_t bytes) {
      int16_t e = standby();
      if (!e) e = setPacketType(RADIOLIB_LR2021_PACKET_TYPE_OOK);
      if (!e) e = setFrequency(mhz);
      if (!e) e = setOokModulationParams(2000000, RADIOLIB_LR2021_GFSK_BPSK_FLRC_OOK_SHAPING_NONE, RADIOLIB_LR2021_GFSK_OOK_RX_BW_3076, 0);
      preambleLengthGFSK = 16;
      addrComp = 0;
      packetType = RADIOLIB_LR2021_GFSK_OOK_PACKET_FORMAT_FIXED;
      implicitLen = bytes;
      crcTypeGFSK = RADIOLIB_LR2021_GFSK_OOK_CRC_OFF;
      whitening = RADIOLIB_LR2021_OOK_MANCHESTER_ON_INV;            // there it goes for OOK
      const uint8_t none[4] = {};
      if (!e) e = setOokSyncword(none, 0, true);
      if (!e) e = setOokDetector(0x0285, 15, 0, false, false, 0);   // the four pulses in front
      if (!e) e = clearRxFifo();
      if (!e) e = setGain(13);   // the most, and always the same: it can't settle within a packet
      if (!e && !_pulses) e = readRegMem32(0xF30150, &_pulse_reg, 1);
      _pulses = true;
      if (!e) e = writeRegMemMask32(0xF30150, 0xFF, 0x18);          // a quarter more are read
      if (!e) e = setOokDetectionThreshold(dbm);
      _pulse_mhz = mhz;
      _pulse_gate = dbm;
      _pulse_bytes = bytes;
      _pulses_left = 0;
      gainModeLf = 7;
      if (!e) e = startReceive();   // which sends the packet's shape, and that
      gainModeLf = _rx_gain_lf;
      return e;
    }
    int16_t donePulses() {          // the gain by itself again, for the others
      if (!_pulses) return 0;
      _pulses = false;
      const int16_t e = setGain(0);
      return e ? e : writeRegMemMask32(0xF30150, 0xFF, _pulse_reg);
    }
    // The next packet out of the chip's 256 bytes, where they queue up while it
    // goes on listening. 0: none.
    int readPulses(uint8_t* b, float& rssi) {
      if (!_pulses_left) {
        uint16_t level = 0;
        clearIrqState(RADIOLIB_LR2021_IRQ_ALL);
        if (getRxFifoLevel(&level)) return 0;
        if (level > 256 - _pulse_bytes) { hearPulses(_pulse_mhz, _pulse_gate, _pulse_bytes); return 0; }   // ran over: where one ends isn't known
        _pulses_left = level / _pulse_bytes;
        if (!_pulses_left) return 0;
        getOokPacketStatus(nullptr, nullptr, &_pulse_dbm, nullptr, nullptr, nullptr);
      }
      _pulses_left--;
      rssi = _pulse_dbm;
      return readRadioRxFifo(b, _pulse_bytes) ? 0 : _pulse_bytes;
    }
    int16_t pulseGate(int dbm) { _pulse_gate = dbm; return setOokDetectionThreshold(dbm); }
    bool pulsesLeft() const { return _pulses_left > 0; }
    int16_t hearLora(float mhz, float khz, uint8_t sf, uint8_t sync) {
      int16_t e = standby();
      if (!e) e = donePulses();
      if (!e) e = setPacketType(RADIOLIB_LR2021_PACKET_TYPE_LORA);
      if (!e) e = setFrequency(mhz);
      if (!e) e = setBandwidth(khz);
      if (!e) e = setSpreadingFactor(sf);
      if (!e) e = setCodingRate(5);
      if (!e) e = setSyncWord(sync);
      if (!e) e = setPreambleLength(8);
      if (!e) e = setCRC(2);
      return e ? e : startReceive();
    }
};