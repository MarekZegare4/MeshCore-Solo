
#define RADIOLIB_STATIC_ONLY 1
#include "RadioLibWrappers.h"
#include "../LoopNap.h"
#include <math.h>

#define STATE_IDLE       0
#define STATE_RX         1
#define STATE_TX_WAIT    3
#define STATE_TX_DONE    4
#define STATE_INT_READY 16

#define NUM_NOISE_FLOOR_SAMPLES  64
#define SAMPLING_THRESHOLD  14

#define RXPS_WATCHDOG_THRESHOLD_MS   3000UL   // no BUSY transition for this long => stuck (a cycle is ~0.1 s; a packet ~1 s)
// Looks further apart than this (the loop held by a long job: a backup's key
// derivation, a flash write, an e-ink refresh) saw nothing of the BUSY pin in
// between: the count starts again rather than read the gap as a stuck chip.
// Two such jobs in a row were a false stall, a needless hard reset.
#define RXPS_WATCHDOG_GAP_MS         1000UL
#define NF_CALIB_INTERVAL_MS         60000UL  // recalibrate at least once a minute
#define NF_CALIB_TIMEOUT_MS           5000UL  // give up on the window (busy channel)

static volatile uint8_t state = STATE_IDLE;

// this function is called when a complete packet
// is transmitted by the module
static
#if defined(ESP8266) || defined(ESP32)
  ICACHE_RAM_ATTR
#endif
void setFlag(void) {
  // we sent a packet, set the flag
  state |= STATE_INT_READY;
  loopnap::wakeFromIsr();
}

void RadioLibWrapper::begin() {
  _radio->setPacketReceivedAction(setFlag);  // this is also SentComplete interrupt
  _preamble_sf = getSpreadingFactor();
  _radio->setPreambleLength(preambleLengthForSF(_preamble_sf)); // longer preamble for lower SF improves reliability
  state = STATE_IDLE;

  if (_board->getStartupReason() == BD_STARTUP_RX_PACKET) {  // received a LoRa packet (while in deep sleep)
    setFlag(); // LoRa packet is already received
  }

  _noise_floor = 0;
  _threshold = 0;
  _cad_enabled = false;

  // start average out some samples
  _num_floor_samples = 0;
  _floor_sample_sum = 0;
}

bool RadioLibWrapper::lend() {
  if (_lent) return true;
  if ((state & STATE_INT_READY) || (state & ~STATE_INT_READY) == STATE_TX_WAIT || _pump_count || isReceivingPacket()) return false;
  idle();
  _radio->clearPacketReceivedAction();   // its pin has another meaning now
  _lent = true;
  return true;
}

void RadioLibWrapper::takeBack() {
  if (!_lent) return;
  _lent = false;
  _nf_calib_active = false;
  _noise_floor = 0;       // measured again
  _ps_active = RX_PS_OFF;
  _num_floor_samples = 0;
  _floor_sample_sum = 0;
  state = STATE_IDLE;     // the next recvRaw() starts the receiver
  reattachRecvAction();
}

uint32_t RadioLibWrapper::getRngSeed() {
  return _radio->random(0x7FFFFFFF);
}

void RadioLibWrapper::setTxPower(int8_t dbm) {
  if (_lent) { _tx_dbm = dbm; return; }
#if defined(USE_LR2021)
  idle();
#endif
  _tx_dbm = dbm;   // logical/requested power -- what getTxPower(), the app and the CLI report
#if defined(NUM_PA_POINTS) && defined(TX_GAIN_LORA)
  // Per-board external-PA gain curve (radio_dbm -> measured gain in dB, from
  // the vendor/GAT562-30S data cited in the upstream Meshtastic PR that added
  // it, meshtastic/firmware#11212). The PA is always-on (no enable pin), so
  // the SX1262 register alone decides real output; pick the lowest register
  // setting whose (setting + its measured gain) reaches the requested dBm,
  // clamping to the last entry once the PA saturates.
  static const int8_t pa_gain[NUM_PA_POINTS] = { TX_GAIN_LORA };
  int8_t radio_dbm = NUM_PA_POINTS - 1;
  for (int i = 0; i < NUM_PA_POINTS; i++) {
    if ((i + pa_gain[i]) >= dbm) { radio_dbm = i; break; }
  }
  _radio->setOutputPower(radio_dbm);
#else
  _radio->setOutputPower(dbm);
#endif
}

void RadioLibWrapper::idle() {
  _radio->standby();
  state = STATE_IDLE;   // need another startReceive()
}

void RadioLibWrapper::triggerNoiseFloorCalibrate(int threshold) {
  _threshold = threshold;
  if (_num_floor_samples >= NUM_NOISE_FLOOR_SAMPLES) {  // ignore trigger if currently sampling
    _num_floor_samples = 0;
    _floor_sample_sum = 0;
  }
}

void RadioLibWrapper::doResetAGC() {
  _radio->sleep();  // warm sleep to reset analog frontend
}

void RadioLibWrapper::resetAGC() {
  // make sure we're not mid-receive of packet!
  if ((state & STATE_INT_READY) != 0 || isReceivingPacket()) return;

  doResetAGC();
  state = STATE_IDLE;   // trigger a startReceive()

  // Reset noise floor sampling so it reconverges from scratch.
  // Without this, a stuck _noise_floor of -120 makes the sampling threshold
  // too low (-106) to accept normal samples (~-105), self-reinforcing the
  // stuck value even after the receiver has recovered.
  _noise_floor = 0;
  _num_floor_samples = 0;
  _floor_sample_sum = 0;
}

// Detects a stuck RX duty-cycle sequencer: a healthy chip shows the hardware
// BUSY pin toggling as it moves through its own RX<->sleep cycle. If that
// stops for too long, first try a cheap soft re-arm; if it's still stuck next
// time, escalate to a full chip reset (radioHardReset()).
void RadioLibWrapper::rxPsWatchdogCheck() {
  // Don't interfere mid-transmit, or with a completed-but-unread packet — a
  // pending DIO1 event is itself proof the radio is alive, and recvRaw()
  // will consume it and re-arm (re-basing the watchdog) on its own.
  if ((state & STATE_INT_READY) != 0 || (state & ~STATE_INT_READY) == STATE_TX_WAIT) return;

  uint32_t now = millis();
  bool busy = isChipBusy();
  const bool looked = now - _wd_last_check_ms <= RXPS_WATCHDOG_GAP_MS;
  _wd_last_check_ms = now;
  if (!looked) {   // not watched meanwhile: observe afresh
    _wd_last_busy = busy;
    _wd_last_transition_ms = now;
    return;
  }
  if (busy != _wd_last_busy) {
    _wd_last_busy = busy;
    _wd_last_transition_ms = now;
    _wd_stage = 0;   // proof of life -- any prior stall is over
    return;
  }

  if (now - _wd_last_transition_ms <= RXPS_WATCHDOG_THRESHOLD_MS) return;

  _wd_last_transition_ms = now;   // grace period before the next escalation
  if (!busy && isReceivingPacket()) return;   // awake on a long packet (BUSY low: may ask)

  if (_wd_stage == 0) {
    _wd_stage = 1;
    _wd_soft_count++;
    MESH_DEBUG_PRINTLN("RadioLibWrapper: RX duty-cycle watchdog: stuck, soft re-arm");
    state = STATE_IDLE;   // next recvRaw()/loop() re-arms via armRecv()
  } else {
    _wd_hard_count++;
    MESH_DEBUG_PRINTLN("RadioLibWrapper: RX duty-cycle watchdog: still stuck, hard reset");
    radioHardReset();
    _wd_stage = 0;   // chip is freshly (re)initialized either way -- observe again from scratch
    state = STATE_IDLE;
  }
}

// After IoTThinks' PowerSaving firmware for MeshCore
// (https://github.com/IoTThinks/MeshCore/tree/PowerSaving-v18,
// RXPowerSaving.cpp, its guarded "balanced" level), measured there on SX1262s:
//  - the sleep leaves 10 symbols of the shortest preamble for the next window
//    (latching takes ~6), less a fifth of a symbol that keeps the register
//    pairs off ones that latch a preamble and then lose the header;
//  - on a preamble the chip re-times itself to 2 x listen + sleep, which must
//    cover the preamble, the sync word and the header (the datasheet's
//    condition; + a symbol of slack) -- that sets the listen window;
//  - a sleep within ~250 us of the transition arms and then hears nothing.
bool RadioLibWrapper::rxPsGeometry(uint8_t sf, float bw, uint8_t preamble, uint32_t transition_us,
                                   uint32_t& rx_us, uint32_t& sleep_us) {
  if (sf < 7 || sf > 12 || bw <= 0) return false;
  const float sym_us = 1000.0f * (float)(1UL << sf) / bw;
  const float CATCH = 10.0f, PAD = 0.2f, TICK = 15.625f;
  float sleep = ((float)preamble - CATCH - PAD) * sym_us;
  if (sleep < (float)(transition_us + 250) || sleep < 2.0f * sym_us) return false;
  // whole register ticks past the transition, as the driver programs it
  const uint32_t ticks = (uint32_t)((sleep - (float)transition_us) / TICK);
  sleep_us = transition_us + (uint32_t)ceilf((float)ticks * TICK);
  const float need = ((float)preamble + 4.25f + 8.0f + 1.0f) * sym_us;
  float rx = (need - (float)ticks * TICK) / 2.0f;
  if (rx < sym_us) rx = sym_us;
  rx_us = (uint32_t)(ceilf(rx / TICK) * TICK + 0.5f);
  return true;
}

void RadioLibWrapper::reattachRecvAction() {
  _radio->setPacketReceivedAction(setFlag);
}

// Checks whether a periodic noise-floor recalibration window is due while RX
// duty-cycle power-save is active (see the field comments in the header).
// Only starts one when it's safe to interrupt: not mid-transmit, no unread
// packet waiting, and no reception currently in progress.
void RadioLibWrapper::noiseFloorCalibCheck() {
  // The interval first: isReceivingPacket() talks to the chip, every pass.
  uint32_t now = millis();
  if (_nf_last_calib_ms != 0 && now - _nf_last_calib_ms < NF_CALIB_INTERVAL_MS) return;
  if ((state & STATE_INT_READY) != 0 || (state & ~STATE_INT_READY) == STATE_TX_WAIT) return;
  if (isReceivingPacket()) return;

  _nf_calib_active = true;
  _nf_calib_deadline_ms = now + NF_CALIB_TIMEOUT_MS;
  _num_floor_samples = 0;   // start a fresh batch for this window
  _floor_sample_sum = 0;
  state = STATE_IDLE;       // next loop() re-arms into continuous RX (see armRecv())
}

void RadioLibWrapper::loop() {
  // Power-save vs the currently-armed RX mode (toggled by the user, or by a
  // noise-floor recalibration window borrowing continuous RX for a moment):
  // re-arm into the wanted mode once the radio is idle (don't interrupt an
  // in-flight TX or an unread RX-done).
  uint8_t want_duty_cycle = _nf_calib_active || _ps_unfit ? RX_PS_OFF : _power_save;
  if (want_duty_cycle != _ps_active) {
    if (state != STATE_TX_WAIT && !(state & STATE_INT_READY) && !isReceivingPacket()) armRecv();
    return;
  }

  if (want_duty_cycle) {
    // Steady-state duty-cycle: the chip cycles RX<->sleep on its own, nothing
    // to poll here. Just watch for a stuck sequencer and check whether a
    // recalibration window is due (noiseFloorCalibCheck() flips
    // _nf_calib_active, which the branch above then re-arms out of).
    if (supportsRxPsWatchdog()) rxPsWatchdogCheck();
    noiseFloorCalibCheck();
    return;
  }

  if (_nf_calib_active && !isReceivingPacket() && (int32_t)(millis() - _nf_calib_deadline_ms) >= 0) {
    // Batch couldn't complete in time (busy channel) -- give up, keep the
    // previous floor, and let the branch above re-arm the duty-cycle.
    _nf_calib_active = false;
    _nf_last_calib_ms = millis();
    state = STATE_IDLE;
    return;
  }

  if (state == STATE_RX && _num_floor_samples < NUM_NOISE_FLOOR_SAMPLES) {
    if (!isReceivingPacket()) {
      int rssi = getCurrentRSSI();
      if (rssi < _noise_floor + SAMPLING_THRESHOLD) {  // only consider samples below current floor + sampling THRESHOLD
        _num_floor_samples++;
        _floor_sample_sum += rssi;
      }
    }
  } else if (_num_floor_samples >= NUM_NOISE_FLOOR_SAMPLES && _floor_sample_sum != 0) {
    _noise_floor = _floor_sample_sum / NUM_NOISE_FLOOR_SAMPLES;
    if (_noise_floor < -120) {
      _noise_floor = -120;    // clamp to lower bound of -120dBi
    }
    _floor_sample_sum = 0;

    #ifdef MESH_DEBUG_NOISE_FLOOR
    MESH_DEBUG_PRINTLN("RadioLibWrapper: noise_floor = %d", (int)_noise_floor);
    #endif

    if (_nf_calib_active) {
      _nf_calib_active = false;   // fresh floor published -- back to duty-cycle
      _nf_last_calib_ms = millis();
    }
  }
}

void RadioLibWrapper::startRecv() {
  armRecv();
}

// Arm the receiver. In power-save mode (and outside a noise-floor
// recalibration window, which needs a moment of plain continuous RX -- see
// noiseFloorCalibCheck()) this starts the SX126x hardware RX duty-cycle (the
// chip cycles RX↔sleep and latches a preamble on its own); otherwise a
// continuous RX. Falls back to continuous RX if the modem doesn't support
// duty-cycle (base startPowerSaveRecv() returns UNSUPPORTED).
void RadioLibWrapper::armRecv() {
  if (_power_save && !_nf_calib_active && !_ps_unfit) {
    int16_t e = startPowerSaveRecv(rxPsPreamble(_power_save));
    if (e == RADIOLIB_ERR_NONE) {
      state = STATE_RX;
      _ps_active = _power_save;
      _wd_last_transition_ms = millis();   // watch the new cycle from now
      return;
    }
    MESH_DEBUG_PRINTLN("RadioLibWrapper: no RX duty-cycle here (%d) — continuous RX", (int)e);
    _ps_unfit = true;   // till the settings change (the user's choice stays)
  }
  _ps_active = RX_PS_OFF;
  #if defined(USE_LR2021)
  _radio->standby(); // without this LR2021 can throw -706 when calling startReceive after hardware CAD when side detectors are enabled
  #endif
  int err = _radio->startReceive();
  if (err == RADIOLIB_ERR_NONE) {
    state = STATE_RX;
  } else {
    MESH_DEBUG_PRINTLN("RadioLibWrapper: error: startReceive(%d)", err);
  }
}

bool RadioLibWrapper::isInRecvMode() const {
  return (state & ~STATE_INT_READY) == STATE_RX;
}

int RadioLibWrapper::recvRaw(uint8_t* bytes, int sz) {
  if (_pump_count > 0) {
    // pumpRecvDuringBlockingWait() already pulled this off the chip while
    // the main loop was stuck (e-ink refresh) -- hand over the staged copy.
    // Any packet that has landed since stays flagged and is read live once
    // the queue is empty.
    uint8_t slot = _pump_head;
    int len = _pump_len[slot];
    if (len > sz) len = sz;
    memcpy(bytes, _pump_data[slot], len);
    _pumped_pop_snr = _pump_snr[slot];
    _pumped_pop_rssi = _pump_rssi[slot];
    _last_recv_was_pumped = true;
    _pump_head = (_pump_head + 1) % PUMP_QUEUE_SIZE;
    _pump_count--;
    return len;
  }

  int len = 0;
  if (state & STATE_INT_READY) {
    len = _radio->getPacketLength();
    if (len > 0) {
      if (len > sz) { len = sz; }
      int err = _radio->readData(bytes, len);
      if (err == RADIOLIB_ERR_NONE && !lastRxHadCRC()) {
        err = RADIOLIB_ERR_LORA_HEADER_DAMAGED;  // header says no CRC, so the payload was never checked
      }
      if (err != RADIOLIB_ERR_NONE) {
        MESH_DEBUG_PRINTLN("RadioLibWrapper: error: readData(%d)", err);
        len = 0;
        n_recv_errors++;
      } else {
      //  Serial.print("  readData() -> "); Serial.println(len);
        n_recv++;
      }
    }
    // Read now, before the receiver is re-armed: asking later could find a
    // duty-cycling chip asleep, and wake it deaf (see _power_save).
    _pumped_pop_snr = readLiveSNR();
    _pumped_pop_rssi = readLiveRSSI();
    _last_recv_was_pumped = true;
    #if defined(USE_LR2021)
    state = STATE_RX;     // LR2021 stays in Rx after readData, calling startReceive while still in Rx throws -706 errors
    #else
    state = STATE_IDLE;   // need another startReceive()
    #endif
  }

  if (state != STATE_RX) {
    armRecv();   // continuous RX, or re-arm the duty-cycle in power-save mode
  }
  return len;
}

// See the class comment in RadioLibWrappers.h. STATE_INT_READY is shared by
// the TX-done and RX-done interrupts, so the base state disambiguates them;
// anything else (mid-TX, idle) is left alone.
void RadioLibWrapper::pumpRecvDuringBlockingWait() {
  if (state == (uint8_t)(STATE_TX_WAIT | STATE_INT_READY)) {
    // After TX_DONE the chip falls back to standby: deaf until the main loop
    // reaches isSendComplete()/onSendFinished(). Do the radio side of
    // onSendFinished() now and go straight back to RX; those two then only
    // report it (see _tx_done_early).
    _radio->finishTransmit();
    _board->onAfterTransmit();
    _board->notifyTxComplete(millis());
    n_sent++;
    _tx_done_early = true;
    state = STATE_IDLE;
    armRecv();
    return;
  }
  if (state != (uint8_t)(STATE_RX | STATE_INT_READY)) return;
  if (_pump_count >= PUMP_QUEUE_SIZE) return;   // staging full -- let the main loop drain it via recvRaw() first

  uint8_t slot = (_pump_head + _pump_count) % PUMP_QUEUE_SIZE;
  int len = _radio->getPacketLength();
  if (len > 0) {
    if (len > MAX_TRANS_UNIT) len = MAX_TRANS_UNIT;
    int err = _radio->readData(_pump_data[slot], len);
    if (err == RADIOLIB_ERR_NONE) {
      _pump_len[slot] = (uint8_t)len;
      _pump_snr[slot] = readLiveSNR();
      _pump_rssi[slot] = readLiveRSSI();
      _pump_count++;
      n_recv++;
    } else {
      n_recv_errors++;
    }
  }
  #if defined(USE_LR2021)
  state = STATE_RX;
  #else
  state = STATE_IDLE;
  #endif
  armRecv();
}

uint32_t RadioLibWrapper::getEstAirtimeFor(int len_bytes) {
  return _radio->getTimeOnAir(len_bytes) / 1000;
}

bool RadioLibWrapper::startSendRaw(const uint8_t* bytes, int len) {
  _board->onBeforeTransmit();
  _board->notifyTxStart();
  int err = _radio->startTransmit((uint8_t *) bytes, len);
  if (err == RADIOLIB_ERR_NONE) {
    state = STATE_TX_WAIT;
    return true;
  }
  MESH_DEBUG_PRINTLN("RadioLibWrapper: error: startTransmit(%d)", err);
  idle();   // trigger another startRecv()
  _board->onAfterTransmit();
  _board->notifyTxComplete(millis());
  return false;
}

bool RadioLibWrapper::isSendComplete() {
  // Already finished by pumpRecvDuringBlockingWait(): state now belongs to
  // the re-armed RX (and may flag a newly received packet), so don't touch it.
  if (_tx_done_early) return true;
  if (state & STATE_INT_READY) {
    state = STATE_IDLE;
    n_sent++;
    return true;
  }
  return false;
}

void RadioLibWrapper::onSendFinished() {
  if (_tx_done_early) {
    _tx_done_early = false;
    return;
  }
  _radio->finishTransmit();
  _board->onAfterTransmit();
  _board->notifyTxComplete(millis());
  state = STATE_IDLE;
}

int16_t RadioLibWrapper::performChannelScan() {
  return _radio->scanChannel();
}

bool RadioLibWrapper::isChannelActive() {
  // int.thresh: RSSI-based interference detection (relative to noise floor)
  if (_threshold != 0 && getCurrentRSSI() > _noise_floor + _threshold) return true;

  // cad: hardware channel activity detection
  if (_cad_enabled) {
    int16_t result = performChannelScan();
    // scanChannel() triggers DIO interrupt (CAD done) which sets STATE_INT_READY
    // via setFlag() ISR. Clear it before restarting RX so recvRaw() doesn't
    // try to read a non-existent packet and count a spurious recv error.
    state = STATE_IDLE;
    startRecv();
    if (result != RADIOLIB_CHANNEL_FREE) return true;
  }

  return false;
}

float RadioLibWrapper::getLastRSSI() const {
  // A packet handed back via the pump-queue path (recvRaw()) needs the
  // reading captured when it was pulled off the chip, not whatever's newest
  // in the registers now -- see the field comments in RadioLibWrappers.h.
  return _last_recv_was_pumped ? _pumped_pop_rssi : readLiveRSSI();
}
float RadioLibWrapper::getLastSNR() const {
  return _last_recv_was_pumped ? _pumped_pop_snr : readLiveSNR();
}

float RadioLibWrapper::packetScoreInt(float snr, int sf, int packet_len) {
  if (sf < 7) return 0.0f;

  float floor = snrFloorForSF(sf);                 // min SNR for a chance of success
  if (snr < floor) return 0.0f;                    // below the demod floor → no chance

  auto success_rate_based_on_snr = (snr - floor) / 10.0;
  auto collision_penalty = 1 - (packet_len / 256.0);   // Assuming max packet of 256 bytes

  return max(0.0, min(1.0, success_rate_based_on_snr * collision_penalty));
}

PacketMillis RadioLibWrapper::calcMaxPacketMillis(uint8_t sf, float bw, uint8_t cr, uint8_t preambleSymbols) {
  // based on RadioLib's calculateTimeOnAir()
  uint32_t tsym_us = ((uint32_t)10000 << sf) / (bw * 10);
  uint32_t sfCoeff1_x4 = (sf == 5 || sf == 6) ? 25 : 17; // 6.25 : 4.25, semtech magic numbers to account for sync word + sfd

  // preamble + syncword + sfd + header
  uint32_t preamble_us = (((preambleSymbols + 8) * 4 + sfCoeff1_x4) * tsym_us) / 4;

  // airtime for max packet at current radio settings
  uint32_t total_us   = _radio->getTimeOnAir(MAX_TRANS_UNIT);
  // airtime for payload only (no preamble, header or SOF)
  uint32_t payload_us = total_us > preamble_us ? total_us - preamble_us : 4000 - preamble_us; // fallback to 4 secs at worst case
  // rescale payload_us for max possible CR
  if (cr >= 5 && cr < 8) { payload_us = (payload_us * 8) / cr; }

  return PacketMillis {(preamble_us + 999) / 1000, (payload_us + 999) / 1000};
}
