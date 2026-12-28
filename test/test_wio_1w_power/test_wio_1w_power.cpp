#include <gtest/gtest.h>
#include <RadioLib.h>
#include <map>
#include <vector>
#include "../../variants/wio-tracker-l1-1w/WioTrackerL1Radio.h"

// The 1W module breaks when its SX1262 is set above 15 (datasheet, section 4.2;
// 12 at most is recommended). Whatever power is asked for, that can't happen.
TEST(Wio1W, NeverOverdriven) {
  for (int dbm = -128; dbm <= 127; dbm++) {
    const int d = wio1w::driveFor(dbm);
    EXPECT_LE(d, 2) << dbm;
    EXPECT_GE(d, -9) << dbm;
  }
}

TEST(Wio1W, PowerAtTheAntenna) {
  EXPECT_EQ(wio1w::driveFor(20), 2);
  EXPECT_EQ(wio1w::driveFor(18), 0);
  EXPECT_EQ(wio1w::driveFor(14), -4);
  EXPECT_EQ(wio1w::driveFor(9), -9);
  EXPECT_EQ(wio1w::driveFor(22), 2) << "an L1's setting, brought over in a backup";
  EXPECT_EQ(wio1w::driveFor(30), 2);
}

namespace {

// A chip that says it is an SX1262 and is never busy; what it was told is kept.
struct Wire1W : public RadioLibHal {
  std::vector<std::vector<uint8_t>> told;
  Wire1W() : RadioLibHal(0, 1, 0, 1, 0, 1) {
    for (int i = 0; i < 6; i++) _regs[RADIOLIB_SX126X_REG_VERSION_STRING + i] = "SX1261"[i];   // what an SX1262 says
  }
  void pinMode(uint32_t, uint32_t) override { }
  void digitalWrite(uint32_t, uint32_t) override { }
  uint32_t digitalRead(uint32_t) override { return 0; }
  void attachInterrupt(uint32_t, void (*)(void), uint32_t) override { }
  void detachInterrupt(uint32_t) override { }
  void delay(RadioLibTime_t) override { }
  void delayMicroseconds(RadioLibTime_t) override { }
  RadioLibTime_t millis() override { return ++_t; }
  RadioLibTime_t micros() override { return ++_t; }
  long pulseIn(uint32_t, uint32_t, RadioLibTime_t) override { return 0; }
  void spiBegin() override { }
  void spiBeginTransaction() override { }
  void spiTransfer(uint8_t* out, size_t len, uint8_t* in) override {
    told.emplace_back(out, out + len);
    memset(in, 0, len);
    if (len > 1) in[1] = 0x22;   // its status: in standby, no error
    if (len > 2 && out[0] == RADIOLIB_SX126X_CMD_GET_PACKET_TYPE) in[2] = RADIOLIB_SX126X_PACKET_TYPE_LORA;
    // Its registers (0x0D writes, 0x1D reads), as RadioLib checks what it wrote.
    const bool write = out[0] == RADIOLIB_SX126X_CMD_WRITE_REGISTER, read = out[0] == RADIOLIB_SX126X_CMD_READ_REGISTER;
    if (!(write || read) || len < 3) return;
    const uint16_t reg = out[1] << 8 | out[2];
    for (size_t i = write ? 3 : 4; i < len; i++) {
      if (write) _regs[reg + i - 3] = out[i]; else in[i] = _regs[reg + i - 4];
    }
  }
  void spiEndTransaction() override { }
  void spiEnd() override { }
  // The powers it was set to (SetTxParams), in order.
  std::vector<int> powers() const {
    std::vector<int> v;
    for (const auto& t : told) if (t.size() >= 2 && t[0] == RADIOLIB_SX126X_CMD_SET_TX_PARAMS) v.push_back((int8_t)t[1]);
    return v;
  }
private:
  RadioLibTime_t _t = 0;
  std::map<uint16_t, uint8_t> _regs;
};

}  // namespace

// What the chip is really told, through RadioLib: at the start, set to the
// board's 20 or by mistake to an L1's 22, and for every power asked for after.
TEST(Wio1W, WhatTheChipIsTold) {
  for (int at_start : { 20, 22 }) {
    Wire1W wire;
    Module mod(&wire, 1, 2, 3, 4);
    Wio1WRadio<SX1262> radio(&mod);
    ASSERT_EQ(radio.begin(869.618, 62.5, 8, 8, RADIOLIB_SX126X_SYNC_WORD_PRIVATE, at_start, 16, 1.8, false), RADIOLIB_ERR_NONE);
    ASSERT_EQ(wire.powers(), std::vector<int>{ 2 });
    PhysicalLayer& p = radio;   // as RadioLibWrapper::setTxPower() has it
    for (int dbm = -9; dbm <= 30; dbm++) {
      EXPECT_EQ(p.setOutputPower(dbm), RADIOLIB_ERR_NONE) << dbm;
      EXPECT_EQ(wire.powers().back(), wio1w::driveFor(dbm)) << dbm;
    }
    for (int set : wire.powers()) EXPECT_LE(set, 2);
  }
}

int main(int argc, char** argv) { ::testing::InitGoogleTest(&argc, argv); return RUN_ALL_TESTS(); }
