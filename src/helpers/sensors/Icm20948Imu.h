#pragma once

#include <Arduino.h>
#include <Wire.h>
#include <initializer_list>   // begin()'s loop over the two addresses

// TDK's ICM-20948 on I2C (the MuziWorks Super IO's IMU): an accelerometer and
// gyro, with an AK09916 magnetometer inside behind its own I2C master.
// Register-level, no libraries. The ICM's bypass puts the AK09916 straight on
// the bus (0x0C), so both are read the same way. The accelerometer runs
// duty-cycled at about 100 Hz, +-2 g; the magnetometer at 20 Hz; the gyro is off.
//
// read() gives both in the ACCELEROMETER's axes: the AK09916's own are its x,
// -y, -z (datasheet, "Orientation of axes"), turned here. Their place on the
// board is the variant's business.
//
// begin() probes both addresses (AD0 low or high) and checks WHO_AM_I, so a
// board without one runs on with ok() false.
class Icm20948Imu {
public:
  struct Raw { float ax, ay, az;    // m/s2; at rest it reads up (+9.8 on the axis pointing up)
               float mx, my, mz; }; // uT

  bool begin(TwoWire& w = Wire) {
    _w = &w;
    _acc = _mag = 0;
    for (uint8_t a : { (uint8_t)0x68, (uint8_t)0x69 }) {
      uint8_t v = 0;
      if (bank(a, 0) && readReg(a, 0x00, v) && v == 0xEA) { _acc = a; break; }   // WHO_AM_I
    }
    if (!_acc) return false;
    write(_acc, 0x06, 0x80);   // PWR_MGMT_1: reset
    delay(10);
    write(_acc, 0x06, 0x21);   // PWR_MGMT_1: awake, low power, best clock
    delay(5);
    write(_acc, 0x07, 0x07);   // PWR_MGMT_2: accelerometer on, gyro off
    write(_acc, 0x05, 0x20);   // LP_CONFIG: the accelerometer duty-cycled
    write(_acc, 0x03, 0x00);   // USER_CTRL: its I2C master off...
    write(_acc, 0x0F, 0x02);   // INT_PIN_CFG: ...and bypass on: the AK09916 on our bus
    bank(_acc, 2);
    write(_acc, 0x10, 0x00);   // ACCEL_SMPLRT_DIV_1
    write(_acc, 0x11, 10);     // ACCEL_SMPLRT_DIV_2: 1125 / (1 + 10) = 102 Hz
    write(_acc, 0x14, 0x19);   // ACCEL_CONFIG: +-2 g, low-pass filter on (DLPFCFG 3, ~50 Hz)
    bank(_acc, 0);

    uint8_t v = 0;
    if (readReg(0x0C, 0x01, v) && v == 0x09) {   // AK09916 WIA2
      _mag = 0x0C;
      write(_mag, 0x32, 0x01);   // CNTL3: reset
      delay(2);
      write(_mag, 0x31, 0x04);   // CNTL2: continuous, 20 Hz
    }
    return ok();
  }
  bool ok() const { return _acc && _mag; }
  uint8_t accAddr() const { return _acc; }
  uint8_t magAddr() const { return _mag; }

  bool read(Raw& r) {
    if (!ok()) return false;
    uint8_t a[6], m[8];
    if (!burst(_acc, 0x2D, a, 6)) return false;   // ACCEL_XOUT_H..ZOUT_L, big-endian
    // HXL..HZH, TMPS, ST2: ST2 must be read for the next sample to come.
    if (!burst(_mag, 0x11, m, 8)) return false;
    if (m[7] & 0x08) return false;                // HOFL: the field overflowed the sensor
    const float ga = 9.80665f / 16384.0f;          // m/s2 per LSB at +-2 g
    const float gm = 0.15f;                         // uT per LSB
    r.ax = (int16_t)((a[0] << 8) | a[1]) * ga;
    r.ay = (int16_t)((a[2] << 8) | a[3]) * ga;
    r.az = (int16_t)((a[4] << 8) | a[5]) * ga;
    const int16_t mx = (int16_t)(m[0] | (m[1] << 8)), my = (int16_t)(m[2] | (m[3] << 8)),
                  mz = (int16_t)(m[4] | (m[5] << 8));
    r.mx = mx * gm; r.my = -my * gm; r.mz = -mz * gm;   // into the accelerometer's axes
    return true;
  }

  // Both asleep (the board powering off): a few uA left.
  void sleep() {
    if (_mag) write(_mag, 0x31, 0x00);   // CNTL2: power down
    if (_acc) write(_acc, 0x06, 0x41);   // PWR_MGMT_1: sleep
  }

private:
  TwoWire* _w = nullptr;
  uint8_t _acc = 0, _mag = 0;

  bool bank(uint8_t a, uint8_t b) {   // REG_BANK_SEL
    _w->beginTransmission(a);
    _w->write(0x7F);
    _w->write((uint8_t)(b << 4));
    return _w->endTransmission() == 0;
  }
  bool readReg(uint8_t a, uint8_t reg, uint8_t& v) { return burst(a, reg, &v, 1); }
  void write(uint8_t a, uint8_t reg, uint8_t v) {
    _w->beginTransmission(a);
    _w->write(reg);
    _w->write(v);
    _w->endTransmission();
  }
  bool burst(uint8_t a, uint8_t reg, uint8_t* out, uint8_t n) {
    _w->beginTransmission(a);
    _w->write(reg);
    if (_w->endTransmission(false) != 0) return false;
    if (_w->requestFrom(a, n) != n) return false;
    for (uint8_t i = 0; i < n; i++) out[i] = _w->read();
    return true;
  }
};
