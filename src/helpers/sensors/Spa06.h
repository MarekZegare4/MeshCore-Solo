#pragma once

#include <Arduino.h>
#include <Wire.h>

// Goertek's SPA06-003 barometer, as in the MeshPager X2. Register-level, no
// library: it measures by itself once a second, 64 readings averaged (about
// 5 cm of height), and read() takes the latest, with the factory's own
// corrections (the datasheet's section 4) applied.
//
// begin() checks the id, so a board without one runs on with ok() false.
class Spa06 {
public:
  // Up to 60 ms: the chip's reset, and its corrections coming out of its memory.
  bool begin(TwoWire& w, uint8_t addr = 0x77) {
    _w = &w;
    _addr = addr;
    _ok = false;
    uint8_t v = 0;
    if (!burst(0x0D, &v, 1) || v != 0x11) return false;   // ID
    write(0x0C, 0x09);                                    // RESET: a soft one
    for (int i = 0; i < 6; i++) {
      delay(10);
      if (burst(0x08, &v, 1) && (v & 0xC0) == 0xC0) break;   // MEAS_CFG: the corrections and the sensor ready
      v = 0;
    }
    uint8_t c[21];
    if (!v || !burst(0x10, c, sizeof(c))) return false;
    _c0  = field(c, 0, 12);  _c1  = field(c, 12, 12);
    _c00 = field(c, 24, 20); _c10 = field(c, 44, 20);
    _c01 = field(c, 64, 16); _c11 = field(c, 80, 16);
    _c20 = field(c, 96, 16); _c21 = field(c, 112, 16); _c30 = field(c, 128, 16);
    _c31 = field(c, 144, 12); _c40 = field(c, 156, 12);
    _ok = write(0x06, 0x06)       // PRS_CFG: one a second, 64 averaged
       && write(0x07, 0x00)       // TMP_CFG: one a second, not averaged
       && write(0x09, 0x04)       // CFG_REG: the pressure's result shifted, as over 8 averaged need
       && write(0x08, 0x07);      // MEAS_CFG: both, over and over
    return _ok;
  }
  bool ok() const { return _ok; }

  // The latest: hPa and deg C. False with no chip, or nothing measured yet.
  bool read(float& hpa, float& celsius) {
    uint8_t r[6];
    if (!_ok || !burst(0x00, r, sizeof(r))) return false;
    const int32_t raw_p = field(r, 0, 24), raw_t = field(r, 24, 24);
    const float p = raw_p / 1040384.0f, t = raw_t / 524288.0f;   // the scales of 64 averaged, and of one
    const float pa = _c00 + p * (_c10 + p * (_c20 + p * (_c30 + p * _c40)))
                   + t * (_c01 + p * (_c11 + p * (_c21 + p * _c31)));
    if (!raw_p || pa < 30000 || pa > 120000) return false;       // what the chip can measure
    hpa = pa / 100;
    celsius = _c0 * 0.5f + _c1 * t;
    return true;
  }

private:
  // `bits` of `b` from bit `at` on, the most significant first, signed.
  static int32_t field(const uint8_t* b, int at, int bits) {
    uint32_t v = 0;
    for (int i = at; i < at + bits; i++) v = v << 1 | ((b[i / 8] >> (7 - i % 8)) & 1);
    return (int32_t)(v << (32 - bits)) >> (32 - bits);
  }
  bool write(uint8_t reg, uint8_t v) {
    _w->beginTransmission(_addr);
    _w->write(reg);
    _w->write(v);
    return _w->endTransmission() == 0;
  }
  bool burst(uint8_t reg, uint8_t* b, int n) {
    _w->beginTransmission(_addr);
    _w->write(reg);
    if (_w->endTransmission(false) != 0 || _w->requestFrom((int)_addr, n) != n) return false;
    for (int i = 0; i < n; i++) b[i] = (uint8_t)_w->read();
    return true;
  }

  TwoWire* _w = nullptr;
  uint8_t  _addr = 0;
  bool     _ok = false;
  float    _c0 = 0, _c1 = 0, _c00 = 0, _c10 = 0, _c01 = 0, _c11 = 0, _c20 = 0, _c21 = 0, _c30 = 0, _c31 = 0, _c40 = 0;
};

// EnvironmentSensorManager's, with ENV_INCLUDE_SPA06.
extern Spa06 spa06;
