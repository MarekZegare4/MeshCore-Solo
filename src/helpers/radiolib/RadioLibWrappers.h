#pragma once

#include <Mesh.h>
#include <RadioLib.h>

#ifdef USE_CC310_HW_CRYPTO
#include <Adafruit_nRFCrypto.h>
#endif
struct PacketMillis {
  uint32_t preambleMillis;  // preamble-detect -> header-valid deadline
  uint32_t payloadMillis;   // header-valid   -> rx-done deadline
};

class RadioLibWrapper : public mesh::Radio {
protected:
  PhysicalLayer* _radio;
  mesh::MainBoard* _board;
  uint32_t n_recv, n_sent, n_recv_errors;
  int16_t _noise_floor, _threshold;
  bool _cad_enabled;
  uint16_t _num_floor_samples;
  int32_t _floor_sample_sum;
  uint8_t _preamble_sf;

  // Periodic noise-floor recalibration while RX duty-cycle power-save is
  // active: the frontend is off for most of a duty cycle, so samples taken
  // there aren't meaningful and loop() skips them entirely (see loop()) —
  // meaning _noise_floor would otherwise freeze at whatever it was when
  // power-save turned on, silently breaking int.thresh interference
  // detection. Instead, drop to plain continuous RX for one window every
  // NF_CALIB_INTERVAL_MS, run the normal sampling loop, then re-arm the
  // duty-cycle once a fresh average is published.
  bool     _nf_calib_active = false;
  uint32_t _nf_last_calib_ms = 0;
  uint32_t _nf_calib_deadline_ms = 0;   // abort the window if it can't complete (busy channel)
  void noiseFloorCalibCheck();

  void idle();
  void startRecv();
  float packetScoreInt(float snr, int sf, int packet_len);
  virtual bool isReceivingPacket() =0;
  virtual bool lastRxHadCRC() { return true; }
  virtual void doResetAGC();

  // Power-save RX: hardware SX126x RX duty-cycle (SetRxDutyCycle). Instead of a
  // continuous receive the chip itself cycles RX<->sleep, latches a preamble, then
  // stays in RX to receive the packet (RX_DONE on DIO1) -- no MCU state machine.
  // Driven from armRecv()/loop(); falls back to continuous RX if the modem
  // doesn't support it.
  //
  // The sleep is sized off the shortest preamble the senders may use: one that
  // starts the instant a listen window closes must still have enough of itself
  // left for the next window to latch (rxPsGeometry()). RX_PS_ALL assumes 16
  // symbols, what every MeshCore sends at SF9+ and what firmware before
  // companion v1.16 sends at any SF; RX_PS_RECENT assumes the 32 that v1.16 and
  // later send at SF8 and below -- a longer sleep that misses older nodes.
  //
  // Nothing may talk to the chip over SPI while it sleeps: that wakes it into
  // standby, deaf until re-armed. Hence isReceivingPacket() looking at BUSY
  // first, the SNR/RSSI of a packet read as it's taken off the chip, and the
  // watchdog re-arming a chip that stopped cycling.
  uint8_t _power_save = 0;       // RX_PS_*
  uint8_t _ps_active = 0;        // the RX_PS_* the radio is armed in (0: continuous RX)
  bool _ps_unfit = false;        // no duty cycle fits these radio settings: continuous RX until they change
  bool _lent = false;            // see lend()
  int8_t _tx_dbm = 0;            // last TX power applied (tracks APC's live value)
  void armRecv();                // arm RX: duty-cycle in power-save, else continuous
  // Arm the hardware RX duty-cycle for senders' preambles of `preamble`
  // symbols. Base returns UNSUPPORTED -> armRecv() falls back to continuous
  // RX; SX126x overrides.
  virtual int16_t startPowerSaveRecv(uint8_t preamble) { (void)preamble; return RADIOLIB_ERR_UNSUPPORTED; }

  // RX duty-cycle watchdog: the chip's own sequencer cycles RX<->sleep with no
  // MCU polling, so if it desyncs (a known SX126x failure mode) nothing else
  // would notice. Healthy operation shows up as the hardware BUSY pin
  // toggling as the chip moves through its cycle; if that stops for too long,
  // first try a cheap soft re-arm, then a full chip reset.
  bool     _wd_last_busy = false;
  uint32_t _wd_last_transition_ms = 0;
  uint32_t _wd_last_check_ms = 0;   // the last look: a long gap since is no evidence of a stall
  uint8_t  _wd_stage = 0;         // 0 = healthy / not yet tried, 1 = soft re-arm already attempted this stall
  uint32_t _wd_soft_count = 0, _wd_hard_count = 0;
  void rxPsWatchdogCheck();
  // Re-attach the packet-received/duty-cycle-done interrupt action. Exposed so
  // radioHardReset() overrides (a different translation unit) can redo this
  // binding after a fresh begin(), without duplicating the static ISR here.
  void reattachRecvAction();

  // Overridden by radios that support the watchdog (SX126x only today, since
  // it's the only one with a working startPowerSaveRecv()). Default false so
  // the watchdog never runs where isChipBusy()/radioHardReset() aren't real.
  virtual bool supportsRxPsWatchdog() const { return false; }
  // True while the chip can't service SPI (duty-cycle sleep window, or
  // briefly mid-command) — radios expose this via the hardware BUSY pin.
  virtual bool isChipBusy() { return false; }
  // Full chip reset + re-init after a stuck duty-cycle a soft re-arm didn't
  // clear. Returns false if unsupported (base default: no-op). Implementations
  // must reapply any runtime radio state a fresh init would reset to compiled
  // firmware defaults (frequency/bandwidth/SF/CR/TX power/preamble/gain).
  virtual bool radioHardReset() { return false; }

  // --- Busy-wait packet pump (see pumpRecvDuringBlockingWait() below) ---
  // A display driver's e-ink busy-wait can block the main loop for over a
  // second per refresh (GxEPD2 setBusyCallback()). The radio stays in
  // continuous RX meanwhile, but only the latest packet is readable: the
  // chip reports a single length/offset, so if a second packet completes
  // before the loop gets back to recvRaw(), the first is lost -- and IRQ
  // flags are sticky, so a later CRC-failed packet makes readData() reject
  // a good one still waiting. pumpRecvDuringBlockingWait() pulls each packet
  // into this small staging queue as it lands, deliberately WITHOUT touching
  // packet parsing/dispatch (Dispatcher::checkRecv() does that later, back
  // on the main loop) -- reaching into routing/UI from here would reenter
  // the very display code that's blocked calling us.
  // A TX finishing mid-refresh is worse: after TX_DONE the chip falls back to
  // standby and hears nothing at all until re-armed -- so the pump also
  // finishes the TX and resumes RX right away.
  static const uint8_t PUMP_QUEUE_SIZE = 2;
  uint8_t _pump_data[PUMP_QUEUE_SIZE][MAX_TRANS_UNIT];
  uint8_t _pump_len[PUMP_QUEUE_SIZE];
  float   _pump_snr[PUMP_QUEUE_SIZE];
  float   _pump_rssi[PUMP_QUEUE_SIZE];
  uint8_t _pump_count = 0, _pump_head = 0;
  // Set whenever recvRaw() hands back a packet that pumpRecvDuringBlockingWait()
  // already pulled off the chip, so getLastRSSI()/getLastSNR() (below) report
  // the reading captured at THAT read -- not whatever's newest in the chip's
  // registers if another packet has landed (live or pumped) since.
  bool  _last_recv_was_pumped = false;
  float _pumped_pop_snr = 0, _pumped_pop_rssi = 0;
  // The pump already did onSendFinished()'s radio work and re-armed RX, so
  // isSendComplete() reports done and onSendFinished() skips the radio part
  // (it would drop the chip back to standby and clobber a pending RX flag).
  // A subclass onSendFinished() extension then runs with RX already armed.
  bool  _tx_done_early = false;

  // Chip-specific SNR/RSSI register reads. Implemented per radio type
  // (renamed from what used to be each subclass's getLastRSSI()/getLastSNR()
  // override) so the base class can route getLastRSSI()/getLastSNR() through
  // the pumped-packet cache above instead of every subclass needing to know
  // about it.
  virtual float readLiveRSSI() const = 0;
  virtual float readLiveSNR() const = 0;

public:
  RadioLibWrapper(PhysicalLayer& radio, mesh::MainBoard& board)
    : _radio(&radio), _board(&board), _preamble_sf(0) {
    n_recv = n_sent = n_recv_errors = 0;
  }

  void begin() override;
  // Hardware duty-cycle RX (RX_PS_*; see _power_save). Takes effect on the
  // next RX re-arm (loop() re-arms once the live mode differs from this).
  enum { RX_PS_OFF = 0, RX_PS_ALL = 1, RX_PS_RECENT = 2 };
  void setPowerSaving(uint8_t mode) { _power_save = mode <= RX_PS_RECENT ? mode : RX_PS_OFF; _ps_unfit = false; }
  uint8_t getPowerSaving() const { return _power_save; }
  uint8_t getPowerSavingActive() const { return _ps_active; }
  // The shortest preamble `mode` expects of senders (see _power_save).
  uint8_t rxPsPreamble(uint8_t mode) const { return mode == RX_PS_RECENT ? preambleLengthForSF(_preamble_sf) : 16; }
  // How much of the time the radio would sleep in `mode` at the current
  // settings, in per cent; -1: it can't (no duty cycle fits, or no support).
  virtual int rxPsSleepPercent(uint8_t mode) { (void)mode; return -1; }
  // The listen and sleep periods of a duty cycle at `sf`/`bw` that catches
  // every preamble of `preamble` symbols; false where none fits (the sleep
  // would be too short to be worth it, or below what the chip can do).
  // `transition_us`: the chip's sleep-to-RX time, which the driver takes off
  // the sleep it programs.
  static bool rxPsGeometry(uint8_t sf, float bw, uint8_t preamble, uint32_t transition_us,
                           uint32_t& rx_us, uint32_t& sleep_us);
#ifdef SOLO_TEST_HOOKS
  // Test builds: send with `n` symbols of preamble (an older node's 16) until
  // the next setParams().
  void forceTxPreamble(uint16_t n) { _radio->setPreambleLength(n); }
  // Per mille of `ms` the chip spent with BUSY high (asleep, duty-cycling).
  uint16_t sampleAsleepPermille(uint32_t ms) {
    uint32_t hi = 0, all = 0;
    for (uint32_t t0 = millis(); millis() - t0 < ms; all++) { if (isChipBusy()) hi++; delayMicroseconds(100); }
    return all ? (uint16_t)(hi * 1000 / all) : 0;
  }
  uint32_t getRecvCount() const { return n_recv; }
#endif
  virtual void powerOff() { if (!_lent) _radio->sleep(); }

  // The chip given to helpers/sdr for a while. False while a packet is going
  // out or has just come in: ask again in a moment. Whatever is set meanwhile
  // only reaches the settings, so after takeBack(), which expects the chip
  // freshly set up (the variant's radio_return()), all of them are applied again.
  bool lend();
  void takeBack();
  bool isLent() const override { return _lent; }
  int recvRaw(uint8_t* bytes, int sz) override;
  uint32_t getEstAirtimeFor(int len_bytes) override;
  bool startSendRaw(const uint8_t* bytes, int len) override;
  bool isSendComplete() override;
  void onSendFinished() override;
  bool isInRecvMode() const override;
  bool isChannelActive();

  bool isReceiving() override {
    if (isReceivingPacket()) return true;

    return isChannelActive();
  }

  virtual void setParams(float freq, float bw, uint8_t sf, uint8_t cr) = 0;
  // RadioLib's own setFrequency() silently rejects values outside the chip's
  // validated range and leaves the radio retuned to its previous frequency —
  // setParams() above doesn't check that return code, so the UI clamps to this
  // instead of letting NodePrefs drift out of sync with the actual radio.
  // Default is the generic sanity bound the app's CMD_SET_RADIO_PARAMS already
  // uses; chips with a narrower RadioLib-validated range override it.
  virtual void getFreqBounds(float& min_mhz, float& max_mhz) const { min_mhz = 150.0f; max_mhz = 2500.0f; }
  uint32_t getRngSeed();
  void setTxPower(int8_t dbm);
  int8_t getTxPower() const { return _tx_dbm; }   // actual current power (reflects APC)

  virtual float getCurrentRSSI() =0;
  virtual uint8_t getSpreadingFactor() const { return LORA_SF; }
  static uint16_t preambleLengthForSF(uint8_t sf) { return sf <= 8 ? 32 : 16; }
  // Approx SNR demod floor per SF (Semtech): SF7 -7.5 dB … SF12 -20 dB, -2.5 dB/SF.
  // Single source for both packetScore() and the APC link-margin target.
  static float snrFloorForSF(uint8_t sf) {
    if (sf < 7) sf = 7; else if (sf > 12) sf = 12;
    return -7.5f - 2.5f * (float)(sf - 7);
  }
  void updatePreamble(uint8_t sf) { _preamble_sf = sf; _radio->setPreambleLength(preambleLengthForSF(sf)); _ps_unfit = false; }
  PacketMillis calcMaxPacketMillis(uint8_t sf, float bw, uint8_t cr, uint8_t preambleSymbols);
  virtual int16_t performChannelScan();

  int getNoiseFloor() const override { return _noise_floor; }
  void triggerNoiseFloorCalibrate(int threshold) override;
  void setCADEnabled(bool enable) override { _cad_enabled = enable; }
  void resetAGC() override;

  void loop() override;

  // Called only from a display driver's busy-wait callback (see
  // DisplayDriver::setBusyPumpFn()) while the main loop is blocked -- see
  // the class comment above. Never call this from anywhere that could end
  // up back inside display/UI code.
  void pumpRecvDuringBlockingWait();

  uint32_t getPacketsRecv() const { return n_recv; }
  uint32_t getPacketsRecvErrors() const { return n_recv_errors; }
  uint32_t getPacketsSent() const { return n_sent; }
  uint32_t getRxPsWatchdogSoftCount() const { return _wd_soft_count; }
  uint32_t getRxPsWatchdogHardCount() const { return _wd_hard_count; }
  void resetStats() { n_recv = n_sent = n_recv_errors = 0; _wd_soft_count = _wd_hard_count = 0; }

  virtual float getLastRSSI() const override;
  virtual float getLastSNR() const override;

  float packetScore(float snr, int packet_len) override { return packetScoreInt(snr, 10, packet_len); }  // assume sf=10

  virtual bool supportsRxBoostedGain() const { return false; }
  virtual bool setRxBoostedGainMode(bool) { return false; }
  virtual bool getRxBoostedGainMode() const { return false; }
  
  virtual bool configSideDetectors(const uint8_t sideDetSFs[], uint8_t num, float bw) { return false; }
};

/**
 * \brief  an RNG impl using the noise from the LoRa radio as entropy.
 *         NOTE: this is VERY SLOW!  Use only for things like creating new LocalIdentity
*/
class RadioNoiseListener : public mesh::RNG {
  PhysicalLayer* _radio;
public:
  RadioNoiseListener(PhysicalLayer& radio): _radio(&radio) { }

  void random(uint8_t* dest, size_t sz) override {
#ifdef USE_CC310_HW_CRYPTO
    nRFCrypto.Random.generate(dest, (uint16_t)sz);
    for (int i = 0; i < sz; i++) {
      dest[i] ^= _radio->randomByte() ^ (::random(0, 256) & 0xFF); // combine with Radio's entropy
    }
#else
    for (int i = 0; i < sz; i++) {
      dest[i] = _radio->randomByte() ^ (::random(0, 256) & 0xFF);
    }
#endif
  }
};
