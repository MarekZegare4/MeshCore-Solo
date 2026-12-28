#pragma once

#include <Arduino.h>
#include <Wire.h>

// ST's LSM6DSO (accelerometer + gyro) and Bosch's BMM350 (magnetometer) on
// one I2C bus, as in the MeshPager X2. Register-level, no libraries: the
// accelerometer at 52 Hz +-2 g in its low-power mode, the magnetometer at
// 50 Hz, four readings averaged. The gyro is off until gyroOn(); then its
// readings, 104 a second, wait in the chip's FIFO for gyroRead(), so none is
// missed while the loop draws. read() gives each in the
// chip's own axes (their place on the board is the variant's business).
//
// The BMM350 leaves its corrections to the host: its factory trim (offset,
// gain, their drift with temperature, cross-axis) is read from its OTP once
// and applied to every reading, as in Bosch's BMM350_SensorAPI (BSD-3-Clause),
// whose constants these are. Without it the drift alone, a uT every few
// degrees, would spoil a calibration made in the warm (MagCal.h).
//
// begin() checks both ids, so a board without one runs on with ok() false.
class Lsm6dsoBmm350Imu {
public:
  struct Raw { float ax, ay, az;    // m/s2; at rest it reads up (+9.8 on the axis pointing up)
               float mx, my, mz;    // uT
               float temp; };       // the magnetometer's, deg C

  // About 0.1 s: the magnetometer's start and its magnetic reset.
  bool begin(TwoWire& w, uint8_t acc_addr = 0x6A, uint8_t mag_addr = 0x15) {
    _w = &w;
    _acc = _mag = 0;
    uint8_t v = 0;
    if (burst(acc_addr, 0x0F, &v, 1) && v == 0x6C) {   // WHO_AM_I
      _acc = acc_addr;
      write(_acc, 0x12, 0x44);   // CTRL3_C: BDU, register auto-increment
      write(_acc, 0x15, 0x10);   // CTRL6_C: the accelerometer's high-performance mode off
      write(_acc, 0x10, 0x30);   // CTRL1_XL: 52 Hz, +-2 g
      write(_acc, 0x11, 0x00);   // CTRL2_G: gyro off
    }
    write(mag_addr, 0x7E, 0xB6);   // CMD: soft reset
    delay(24);
    if (magRegs(mag_addr, 0x00, &v, 1) && v == 0x33 && trim(mag_addr)) {   // CHIP_ID
      _mag = mag_addr;
      write(_mag, 0x50, 0x80);     // OTP_CMD: its power off
      command(0x07, 14);           // PMU_CMD: magnetic reset, one way (BR)...
      command(0x05, 18);           // ...and the other (FGR)
      write(_mag, 0x04, 0x25);     // PMU_CMD_AGGR_SET: 50 Hz, 4 averaged
      command(0x02, 1);            // taken
      write(_mag, 0x05, 0x07);     // PMU_CMD_AXIS_EN: x, y, z
      command(0x01, 38);           // continuous
    }
    return ok();
  }
  // On: 0.5 mA, and its first readings within a tenth of a second.
  void gyroOn(bool on) {
    if (!_acc) return;
    write(_acc, 0x0A, 0x00);             // FIFO_CTRL4: emptied, off
    write(_acc, 0x16, 0x80);             // CTRL7_G: the gyro's high-performance mode off
    write(_acc, 0x11, on ? 0x48 : 0x00); // CTRL2_G: 104 Hz, +-1000 deg/s
    _gyro = on;
    if (!on) return;
    int8_t fine = 0;
    burst(_acc, 0x63, (uint8_t*)&fine, 1);              // INTERNAL_FREQ_FINE: this chip's own clock
    _gyro_dt = 64 / (6667.0f * (1 + 0.0015f * fine));
    write(_acc, 0x09, 0x40);             // FIFO_CTRL3: the gyro alone, all of it
    write(_acc, 0x0A, 0x06);             // FIFO_CTRL4: the newest kept
  }
  // The gyro's readings (rad/s, the chip's axes) since the last call, `dt` s
  // each, oldest first; up to `max`.
  template <typename V> int gyroRead(V* out, int max, float& dt) {
    uint8_t st[2];
    if (!_gyro || !burst(_acc, 0x3A, st, 2)) return 0;   // FIFO_STATUS1
    int n = st[0] | (st[1] & 0x03) << 8, k = 0;
    if (n > max) n = max;
    dt = _gyro_dt;
    while (n > 0) {
      uint8_t w[7 * 16];                                 // a tag and three axes each; the address wraps
      const int now = n < 16 ? n : 16;
      if (!burst(_acc, 0x78, w, now * 7)) break;
      for (int i = 0; i < now; i++) {
        const uint8_t* p = w + 7 * i;
        if (p[0] >> 3 != 1) continue;
        const float r = 0.035f * 0.0174533f;             // rad/s per LSB at +-1000 deg/s
        out[k++] = { (int16_t)(p[1] | p[2] << 8) * r, (int16_t)(p[3] | p[4] << 8) * r, (int16_t)(p[5] | p[6] << 8) * r };
      }
      n -= now;
    }
    return k;
  }
  bool ok() const { return _acc && _mag; }
  uint8_t accAddr() const { return _acc; }
  uint8_t magAddr() const { return _mag; }

  bool read(Raw& r) {
    if (!ok()) return false;
    uint8_t a[6], m[12];
    if (!burst(_acc, 0x28, a, 6) || !magRegs(_mag, 0x31, m, 12)) return false;   // OUTX_L_A, MAG_X_XLSB
    const float ga = 0.061e-3f * 9.80665f;   // m/s2 per LSB at +-2 g
    r.ax = (int16_t)(a[0] | (a[1] << 8)) * ga;
    r.ay = (int16_t)(a[2] | (a[3] << 8)) * ga;
    r.az = (int16_t)(a[4] | (a[5] << 8)) * ga;

    float v[3];
    const float t = (1 + _t_sens) * (s24(m + 9) * 0.000981282f - 25.49f) + _t_off;
    for (int i = 0; i < 3; i++) {
      v[i] = s24(m + 3 * i) * (i < 2 ? 0.007069979f : 0.007174964f);   // uT
      v[i] = (v[i] * (1 + _sens[i]) + _off[i] + _tco[i] * (t - _t0)) / (1 + _tcs[i] * (t - _t0));
    }
    const float k = 1 - _yx * _xy;
    r.mx = (v[0] - _xy * v[1]) / k;
    r.my = (v[1] - _yx * v[0]) / k;
    r.mz = v[2] + (v[0] * (_yx * _zy - _zx) - v[1] * (_zy - _xy * _zx)) / k;
    r.temp = t;
    return true;
  }

private:
  TwoWire* _w = nullptr;
  uint8_t _acc = 0, _mag = 0;
  bool _gyro = false;
  float _gyro_dt = 0.0096f;
  float _off[3] = {}, _sens[3] = {}, _tco[3] = {}, _tcs[3] = {}, _t_off = 0, _t_sens = 0, _t0 = 23;
  float _xy = 0, _yx = 0, _zx = 0, _zy = 0;   // cross-axis

  static int32_t s24(const uint8_t* p) { return (int32_t)((uint32_t)p[0] << 8 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 24) >> 8; }
  static int s8(uint16_t v) { return (int8_t)(v & 0xFF); }
  static int s12(uint16_t v) { return (int16_t)(v << 4) >> 4; }

  bool trim(uint8_t addr) {
    uint16_t o[0x19] = {};
    for (uint8_t i = 0x0D; i <= 0x18; i++) if (!otpWord(addr, i, o[i])) return false;
    _t_off = s8(o[0x0D]) / 5.0f;
    _t_sens = s8(o[0x0D] >> 8) / 512.0f;
    _off[0] = s12(o[0x0E]);
    _off[1] = s12(((o[0x0E] & 0xF000) >> 4) | (o[0x0F] & 0xFF));
    _off[2] = s12((o[0x0F] & 0x0F00) | (o[0x10] & 0xFF));
    _sens[0] = s8(o[0x10] >> 8) / 256.0f;
    _sens[1] = s8(o[0x11]) / 256.0f;
    _sens[2] = s8(o[0x11] >> 8) / 256.0f;
    for (int i = 0; i < 3; i++) {
      _tco[i] = s8(o[0x12 + i]) / 32.0f;
      _tcs[i] = s8(o[0x12 + i] >> 8) / 16384.0f;
    }
    _xy = s8(o[0x15]) / 800.0f;
    _yx = s8(o[0x15] >> 8) / 800.0f;
    _zx = s8(o[0x16]) / 800.0f;
    _zy = s8(o[0x16] >> 8) / 800.0f;
    _t0 = (int16_t)o[0x18] / 512.0f + 23.0f;
    return true;
  }
  bool otpWord(uint8_t addr, uint8_t word, uint16_t& out) {
    write(addr, 0x50, 0x20 | word);   // OTP_CMD: read this word
    for (int i = 0; i < 10; i++) {
      delayMicroseconds(300);
      uint8_t st = 0, hi = 0, lo = 0;
      if (!magRegs(addr, 0x55, &st, 1) || (st & 0xE0)) return false;   // OTP_STATUS: an error
      if (!(st & 0x01)) continue;                                      // not done
      if (!magRegs(addr, 0x52, &hi, 1) || !magRegs(addr, 0x53, &lo, 1)) return false;
      out = (uint16_t)(hi << 8 | lo);
      return true;
    }
    return false;
  }
  void command(uint8_t c, uint32_t ms) { write(_mag, 0x06, c); delay(ms); }

  void write(uint8_t a, uint8_t reg, uint8_t v) {
    _w->beginTransmission(a);
    _w->write(reg);
    _w->write(v);
    _w->endTransmission();
  }
  bool burst(uint8_t a, uint8_t reg, uint8_t* out, uint8_t n, uint8_t skip = 0) {
    _w->beginTransmission(a);
    _w->write(reg);
    if (_w->endTransmission(false) != 0) return false;
    if (_w->requestFrom(a, (uint8_t)(n + skip)) != n + skip) return false;
    for (uint8_t i = 0; i < skip; i++) _w->read();
    for (uint8_t i = 0; i < n; i++) out[i] = _w->read();
    return true;
  }
  bool magRegs(uint8_t a, uint8_t reg, uint8_t* out, uint8_t n) { return burst(a, reg, out, n, 2); }   // the BMM350 sends two bytes of nothing first
};
