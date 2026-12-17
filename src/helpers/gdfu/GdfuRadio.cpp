/*
 * GDFU GFSK radio driver for the proxy side. Port of the GDFU Bootloader SX1262 HAL
 * (MIT License, Copyright (c) 2026 Joao Brazio; see LICENSE-GDFU-MIT.txt and GdfuRadio.h).
 */
#ifdef GDFU_PROXY   // built only with -D GDFU_PROXY (helpers/gdfu/GdfuProxy.h)
#include "GdfuRadio.h"

#define SX_SET_STANDBY              0x80
#define SX_SET_TX                   0x83
#define SX_SET_RX                   0x82
#define SX_SET_RF_FREQUENCY         0x86
#define SX_CALIBRATE                0x89
#define SX_CALIBRATE_IMAGE          0x98
#define SX_SET_PACKET_TYPE          0x8A
#define SX_SET_TX_PARAMS            0x8E
#define SX_SET_MODULATION_PARAMS    0x8B
#define SX_SET_PACKET_PARAMS        0x8C
#define SX_SET_BUFFER_BASE_ADDRESS  0x8F
#define SX_SET_DIO_IRQ_PARAMS       0x08
#define SX_CLEAR_IRQ_STATUS         0x02
#define SX_SET_DIO2_AS_RF_SWITCH    0x9D
#define SX_SET_DIO3_AS_TCXO         0x97
#define SX_SET_PA_CONFIG            0x95
#define SX_WRITE_BUFFER             0x0E
#define SX_READ_BUFFER              0x1E
#define SX_WRITE_REGISTER           0x0D
#define SX_READ_REGISTER            0x1D
#define SX_GET_RX_BUFFER_STATUS     0x13
#define SX_GET_PACKET_STATUS        0x14

// Same GFSK settings as the GDFU bootloader (all profiles): 80 kbit/s, +-28 kHz, BT 0.5,
// RX BW 187.2 kHz, 32-bit preamble, 16-bit detector, sync 0x13 0x37, variable length,
// 2-byte CRC, whitening on.
#define GDFU_BITRATE_BPS   80000u
#define GDFU_DEVIATION_HZ  28000u

static const SPISettings kSpi(8000000, MSBFIRST, SPI_MODE0);

uint32_t GdfuRadio::profileFrequency(uint8_t profile) {
  switch (profile) {
    case 2: return 864100000u;
    case 3: return 915000000u;
    default: return 433175000u;
  }
}

bool GdfuRadio::waitBusy(uint32_t timeout_us) {
  while (digitalRead(_p.busy)) {
    if (timeout_us == 0) return false;
    delayMicroseconds(1);
    timeout_us--;
  }
  return true;
}

bool GdfuRadio::cmdWrite(const uint8_t* cmd, size_t len) {
  if (!waitBusy(10000)) return false;
  _spi.beginTransaction(kSpi);
  digitalWrite(_p.cs, LOW);
  for (size_t i = 0; i < len; i++) _spi.transfer(cmd[i]);
  digitalWrite(_p.cs, HIGH);
  _spi.endTransaction();
  return true;
}

// SX126x read: opcode (+ params), then the status byte, then data. rbuf[0] is the status.
bool GdfuRadio::cmdRead(const uint8_t* wbuf, size_t wlen, uint8_t* rbuf, size_t rlen) {
  if (!waitBusy(10000)) return false;
  _spi.beginTransaction(kSpi);
  digitalWrite(_p.cs, LOW);
  for (size_t i = 0; i < wlen; i++) _spi.transfer(wbuf[i]);
  for (size_t i = 0; i < rlen; i++) rbuf[i] = _spi.transfer(0x00);
  digitalWrite(_p.cs, HIGH);
  _spi.endTransaction();
  return true;
}

void GdfuRadio::frontEndRx(bool on) {
  if (_p.rxen >= 0) digitalWrite(_p.rxen, on ? HIGH : LOW);
}

bool GdfuRadio::begin(uint8_t profile, uint8_t tx_dbm) {
  _profile = (profile >= 1 && profile <= 3) ? profile : 1;

  if (_p.rxen >= 0) { pinMode(_p.rxen, OUTPUT); digitalWrite(_p.rxen, LOW); }
  pinMode(_p.cs, OUTPUT);    digitalWrite(_p.cs, HIGH);
  if (_p.reset >= 0) { pinMode(_p.reset, OUTPUT); digitalWrite(_p.reset, HIGH); }
  pinMode(_p.busy, INPUT);
  pinMode(_p.dio1, INPUT);
#if defined(ESP32)
  if (_p.sck || _p.miso || _p.mosi) _spi.begin(_p.sck, _p.miso, _p.mosi);
  else _spi.begin();
#else
  if (_p.sck || _p.miso || _p.mosi) _spi.setPins(_p.miso, _p.sck, _p.mosi);   // e.g. RAK4631
  _spi.begin();
#endif

  if (_p.reset >= 0) {
    digitalWrite(_p.reset, LOW);
    delay(2);
    digitalWrite(_p.reset, HIGH);
  }
  delay(_p.reset_delay_ms);

  const uint8_t standby[2] = { SX_SET_STANDBY, 0x00 };
  if (!cmdWrite(standby, sizeof(standby))) return false;

  const uint8_t tcxo[5] = { SX_SET_DIO3_AS_TCXO, 0x02, 0x00, 0x01, 0x40 };  // 1.8 V, 5 ms
  if (!cmdWrite(tcxo, sizeof(tcxo))) return false;

  const uint8_t rfsw[2] = { SX_SET_DIO2_AS_RF_SWITCH, 0x01 };
  if (!cmdWrite(rfsw, sizeof(rfsw))) return false;

  const uint8_t cal[2] = { SX_CALIBRATE, 0x7F };
  cmdWrite(cal, sizeof(cal));
  delay(5);

  uint32_t const freq = profileFrequency(_profile);
  uint8_t cimg[3] = { SX_CALIBRATE_IMAGE, 0x6B, 0x6F };                 // 430-440 MHz
  if (freq > 900000000u)      { cimg[1] = 0xE1; cimg[2] = 0xE9; }       // 902-928 MHz
  else if (freq > 800000000u) { cimg[1] = 0xD7; cimg[2] = 0xDB; }       // 863-870 MHz
  cmdWrite(cimg, sizeof(cimg));
  delay(5);

  const uint8_t pkt_type[2] = { SX_SET_PACKET_TYPE, 0x00 };             // GFSK
  if (!cmdWrite(pkt_type, sizeof(pkt_type))) return false;

  uint32_t const rf = (uint32_t)(((uint64_t)freq << 25) / 32000000ULL);
  const uint8_t freq_cmd[5] = { SX_SET_RF_FREQUENCY, (uint8_t)(rf >> 24), (uint8_t)(rf >> 16),
                                (uint8_t)(rf >> 8), (uint8_t)rf };
  if (!cmdWrite(freq_cmd, sizeof(freq_cmd))) return false;

  const uint8_t pa[5] = { SX_SET_PA_CONFIG, 0x04, 0x07, 0x00, 0x01 };
  if (!cmdWrite(pa, sizeof(pa))) return false;

  if (!setTxPower(tx_dbm)) return false;

  uint32_t const br = (32u * 32000000u) / GDFU_BITRATE_BPS;
  uint32_t const fdev = (uint32_t)(((uint64_t)GDFU_DEVIATION_HZ << 25) / 32000000u);
  const uint8_t mod[9] = { SX_SET_MODULATION_PARAMS,
                           (uint8_t)(br >> 16), (uint8_t)(br >> 8), (uint8_t)br,
                           0x09,   // Gaussian BT 0.5
                           0x12,   // RX BW 187.2 kHz
                           (uint8_t)(fdev >> 16), (uint8_t)(fdev >> 8), (uint8_t)fdev };
  if (!cmdWrite(mod, sizeof(mod))) return false;

  const uint8_t pkt[10] = { SX_SET_PACKET_PARAMS, 0x00, 0x20, 0x05, 0x10, 0x00, 0x01, 0xFF, 0x02, 0x01 };
  if (!cmdWrite(pkt, sizeof(pkt))) return false;

  const uint8_t sync[6] = { SX_WRITE_REGISTER, 0x06, 0xC0, 0x13, 0x37, 0x00 };
  if (!cmdWrite(sync, sizeof(sync))) return false;

  {  // Semtech errata: GFSK TX modulation fix, set bit 2 of 0x0889
    const uint8_t rd[3] = { SX_READ_REGISTER, 0x08, 0x89 };
    uint8_t rsp[2] = { 0 };
    cmdRead(rd, sizeof(rd), rsp, sizeof(rsp));
    const uint8_t wr[4] = { SX_WRITE_REGISTER, 0x08, 0x89, (uint8_t)(rsp[1] | 0x04) };
    cmdWrite(wr, sizeof(wr));
  }
  {  // RX boosted gain
    const uint8_t wr[4] = { SX_WRITE_REGISTER, 0x08, 0xAC, 0x96 };
    cmdWrite(wr, sizeof(wr));
  }

  const uint8_t base[3] = { SX_SET_BUFFER_BASE_ADDRESS, 0x00, 0x00 };
  if (!cmdWrite(base, sizeof(base))) return false;

  // TxDone | RxDone | CrcErr | Timeout on DIO1
  const uint8_t irq[9] = { SX_SET_DIO_IRQ_PARAMS, 0x02, 0x43, 0x02, 0x43, 0x00, 0x00, 0x00, 0x00 };
  return cmdWrite(irq, sizeof(irq));
}

bool GdfuRadio::setTxPower(uint8_t dbm) {
  if (dbm < 10 || dbm > 22) return false;
  const uint8_t tx[3] = { SX_SET_TX_PARAMS, dbm, 0x04 };
  return cmdWrite(tx, sizeof(tx));
}

void GdfuRadio::standby() {
  frontEndRx(false);
  const uint8_t standby[2] = { SX_SET_STANDBY, 0x00 };
  cmdWrite(standby, sizeof(standby));
}

bool GdfuRadio::send(const uint8_t* buf, size_t len, uint32_t timeout_ms) {
  if (len > 255) return false;
  const uint8_t standby[2] = { SX_SET_STANDBY, 0x00 };
  cmdWrite(standby, sizeof(standby));

  const uint8_t pkt[10] = { SX_SET_PACKET_PARAMS, 0x00, 0x20, 0x05, 0x10, 0x00, 0x01, (uint8_t)len, 0x02, 0x01 };
  cmdWrite(pkt, sizeof(pkt));

  const uint8_t clr[3] = { SX_CLEAR_IRQ_STATUS, 0xFF, 0xFF };
  cmdWrite(clr, sizeof(clr));

  uint8_t* const tx_buf = _tx_buf;
  tx_buf[0] = SX_WRITE_BUFFER;
  tx_buf[1] = 0x00;
  memcpy(&tx_buf[2], buf, len);
  if (!cmdWrite(tx_buf, len + 2)) return false;

  frontEndRx(false);
  const uint8_t tx_cmd[4] = { SX_SET_TX, 0x00, 0x00, 0x00 };
  if (!cmdWrite(tx_cmd, sizeof(tx_cmd))) return false;

  uint32_t const t0 = millis();
  while (millis() - t0 < timeout_ms) {
    if (digitalRead(_p.dio1)) {
      cmdWrite(clr, sizeof(clr));
      cmdWrite(standby, sizeof(standby));
      return true;
    }
    delay(1);
  }
  cmdWrite(standby, sizeof(standby));
  return false;
}

bool GdfuRadio::recv(uint8_t* buf, size_t cap, size_t* out_len, int8_t* rssi, uint32_t timeout_ms) {
  const uint8_t standby[2] = { SX_SET_STANDBY, 0x00 };
  cmdWrite(standby, sizeof(standby));

  const uint8_t pkt[10] = { SX_SET_PACKET_PARAMS, 0x00, 0x20, 0x05, 0x10, 0x00, 0x01, 0xFF, 0x02, 0x01 };
  cmdWrite(pkt, sizeof(pkt));

  const uint8_t clr[3] = { SX_CLEAR_IRQ_STATUS, 0xFF, 0xFF };
  cmdWrite(clr, sizeof(clr));

  frontEndRx(true);
  const uint8_t rx_cmd[4] = { SX_SET_RX, 0xFF, 0xFF, 0xFF };   // continuous RX
  if (!cmdWrite(rx_cmd, sizeof(rx_cmd))) return false;

  uint32_t const t0 = millis();
  while (millis() - t0 < timeout_ms) {
    if (digitalRead(_p.dio1)) {
      cmdWrite(clr, sizeof(clr));

      const uint8_t st_cmd[1] = { SX_GET_RX_BUFFER_STATUS };
      uint8_t st[3] = { 0 };
      if (!cmdRead(st_cmd, sizeof(st_cmd), st, sizeof(st))) break;
      uint8_t const plen = st[1];
      uint8_t const off = st[2];
      if (plen == 0 || plen > cap) break;

      if (rssi) {
        const uint8_t ps_cmd[1] = { SX_GET_PACKET_STATUS };
        uint8_t ps[4] = { 0 };   // status, RxStatus, RssiSync, RssiAvg
        cmdRead(ps_cmd, sizeof(ps_cmd), ps, sizeof(ps));
        *rssi = (int8_t)(-(int)ps[2] / 2);
      }

      uint8_t* const rx_raw = _rx_raw;
      const uint8_t rb_cmd[2] = { SX_READ_BUFFER, off };
      if (!cmdRead(rb_cmd, sizeof(rb_cmd), rx_raw, (size_t)plen + 1)) break;
      memcpy(buf, &rx_raw[1], plen);
      *out_len = plen;
      frontEndRx(false);
      cmdWrite(standby, sizeof(standby));
      return true;
    }
    delay(1);
  }
  frontEndRx(false);
  cmdWrite(standby, sizeof(standby));
  return false;
}

#endif  // GDFU_PROXY
