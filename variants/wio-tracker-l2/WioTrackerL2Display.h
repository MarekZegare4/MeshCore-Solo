#pragma once

#include <helpers/ui/LGFXLitDisplay.h>
#include <Wire.h>
#include <esp_intr_alloc.h>
#include <soc/spi_struct.h>

#define LGFX_USE_V1
#include <LovyanGFX.hpp>

// ---------------------------------------------------------------------------
// Wio Tracker L2 Pro display stack:
//   - NV3031B 320x240 panel on quad-SPI (SCLK 42, IO0-3 = 41/40/39/38, CS 46)
//   - GT911 capacitive touch on I2C 0x5D (SDA 47 / SCL 48)
//   - LP5814 4-channel LED driver on I2C 0x2C used as backlight
// Panel power/reset lines are on the TCA9535 expander and are already
// sequenced by WioTrackerL2Board::begin() before this driver initializes.
// ---------------------------------------------------------------------------

// The SPI clock is 80 MHz / an integer: 75 MHz asked gives 40 MHz on the wire.
#ifndef L2_SPI_FREQUENCY
  #define L2_SPI_FREQUENCY 75000000
#endif

#define LP5814_I2C_ADDR 0x2C

// LP5814 used as backlight controller (all 4 channels in parallel)
class WioTrackerL2Backlight : public lgfx::v1::ILight {
  static constexpr uint8_t REG_DEVICE_CONFIG0 = 0x00;
  static constexpr uint8_t REG_MAX_CURRENT = 0x01;
  static constexpr uint8_t REG_ENABLE_CONTROL = 0x02;
  static constexpr uint8_t REG_DIM_MODE = 0x04;
  static constexpr uint8_t REG_ENGINE_MODE = 0x05;
  static constexpr uint8_t REG_UPDATE = 0x0F;
  static constexpr uint8_t REG_LED0_DC = 0x14;
  static constexpr uint8_t REG_LED0_PWM = 0x18;

  uint8_t _brightness = 153;  // 60%
  bool _standby = false;      // chip disabled (the screen is off)

  void writeReg(uint8_t reg, uint8_t value) {
    Wire.beginTransmission(LP5814_I2C_ADDR);
    Wire.write(reg);
    Wire.write(value);
    Wire.endTransmission();
  }

  void configure() {
    writeReg(REG_DEVICE_CONFIG0, 0x01);  // chip enable
    writeReg(REG_MAX_CURRENT, 0x01);     // 51 mA max current
    writeReg(REG_ENABLE_CONTROL, 0x00);  // outputs off while configuring
    writeReg(REG_DIM_MODE, 0x4E);
    writeReg(REG_ENGINE_MODE, 0xF0);
    for (uint8_t i = 0; i < 4; i++) {
      writeReg(REG_LED0_DC + i, 200);
    }
    writeReg(REG_ENABLE_CONTROL, 0x0F);  // enable all 4 channels
    writeReg(REG_UPDATE, 0x55);          // latch (LP5814 requires 0x55)
    delay(5);
  }

public:
  bool init(uint8_t brightness) override {
    Wire.beginTransmission(LP5814_I2C_ADDR);
    if (Wire.endTransmission() != 0) {
      return false;  // LP5814 not found
    }
    configure();
    setBrightness(brightness);
    return true;
  }

  // 0 (LovyanGFX's sleep()) puts the chip in standby; the next level brings it
  // back, set up again.
  void setBrightness(uint8_t brightness) override {
    if (brightness == 0) {
      writeReg(REG_DEVICE_CONFIG0, 0x00);   // chip disable: standby
      _standby = true;
      return;
    }
    if (_standby) { configure(); _standby = false; }
    for (uint8_t i = 0; i < 4; i++) {
      writeReg(REG_LED0_PWM + i, brightness);
    }
    _brightness = brightness;
  }

  uint8_t getBrightness() const { return _brightness; }

  virtual ~WioTrackerL2Backlight() = default;
};

// The panel, plus a write that doesn't wait: an area's pixels (already in the
// panel's byte order, at most 32 KB -- one SPI transaction) go out by DMA
// while the CPU draws the next one; flushWait() ends it. The library's own
// writes wait for the wire every time (the ui-lvgl frame's ~8 ms).
struct Panel_WioTrackerL2 : public lgfx::Panel_NV3031B {
  void flushStart(int x, int y, int w, int h, const uint8_t* data, uint32_t len) {
    setWindow(x, y, x + w - 1, y + h - 1);
    start_qspi();
    _bus->writeBytes(data, len, true, true);
  }
  void flushWait() {
    _bus->wait();
    end_qspi();
  }

  // For ui-lvgl/ScanFlush.h. The line it is showing now, of SCAN_LINES (from
  // panel_height on: between two pictures); a picture takes it SCAN_US. Four
  // data lines at 40 MHz.
  static const int SCAN_LINES = 325, SCAN_US = 15080, WRITE_HZ = 160000000, PIECE_US = 55;
  static const bool SCAN_LEFT = true;      // as held, from the right edge to the left one
  int scanLine() {
    const uint32_t v = readReg(0x03, 0x45, 0, 16);
    return (v & 0xFF) << 8 | (v >> 8 & 0xFF);
  }
  // As flushWait(), the task asleep meanwhile: the DMA's end wakes it.
  void flushSleep() {
    if (!_told) {
      _told = xTaskGetCurrentTaskHandle();
      esp_intr_alloc(ETS_SPI3_INTR_SOURCE, ESP_INTR_FLAG_SHARED | ESP_INTR_FLAG_LOWMED, sent, this, &_intr);
    }
    while (GPSPI3.cmd.usr) {
      GPSPI3.dma_int_clr.trans_done = 1;
      GPSPI3.dma_int_ena.trans_done = 1;
      if (!GPSPI3.cmd.usr) break;
      ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(2));
    }
    flushWait();
  }
  // What is written next lies as the panel's own lines run (240 wide, 320 of
  // them), or landscape again. The panel's side only.
  void ownLines(bool on) {
    if (!on) { update_madctl(); return; }
    cs_control(false);
    write_cmd(CMD_MADCTL);
    _bus->writeCommand(_cfg.rgb_order ? CMD_MADCTL_RGB : CMD_MADCTL_BGR, 8);
    _bus->wait();
    cs_control(true);
  }
  // A register, framed like write_cmd() with the read opcode `op` (0x03, 0x0B),
  // the answer on IO1 after `dummy` clocks.
  uint32_t readReg(uint8_t op, uint8_t cmd, uint8_t dummy, uint8_t bits) {
    startWrite();
    cs_control(false);
    _bus->writeCommand(op, 8);
    _bus->writeCommand(0x00, 8);
    _bus->writeCommand(cmd, 8);
    _bus->writeCommand(0x00, 8);
    _bus->wait();
    _bus->beginRead(dummy);
    uint32_t v = _bus->readData(bits);
    _bus->endRead();
    cs_control(true);
    endWrite();
    return v;
  }

private:
  TaskHandle_t _told = nullptr;
  intr_handle_t _intr = nullptr;
  static void sent(void* self) {
    if (!GPSPI3.dma_int_st.trans_done) return;
    GPSPI3.dma_int_ena.trans_done = 0;
    GPSPI3.dma_int_clr.trans_done = 1;
    BaseType_t woken = pdFALSE;
    vTaskNotifyGiveFromISR(((Panel_WioTrackerL2*)self)->_told, &woken);
    portYIELD_FROM_ISR(woken);
  }
};

class LGFX_WioTrackerL2 : public lgfx::LGFX_Device {
  Panel_WioTrackerL2 _panel_instance;
  lgfx::Bus_SPI _bus_instance;
  lgfx::Touch_GT911 _touch_instance;
  WioTrackerL2Backlight _light_instance;

public:
  Panel_WioTrackerL2& panelL2() { return _panel_instance; }
  bool init_impl(bool use_reset, bool use_clear) override {
    // Bring up the backlight controller while the I2C bus is still clean -- but
    // dark: the panel's memory holds noise until it's initialised and cleared
    // (a white bar across the screen), and a chip left lit by a restart would
    // show it too. begin() switches the light on after the clear.
    _light_instance.init(0);

    bool result = LGFX_Device::init_impl(use_reset, use_clear);

    // GT911 probe can leave the ESP32 I2C peripheral with a stuck BUSY flag;
    // cycling Wire resets it so later LP5814/sensor traffic doesn't time out
    Wire.end();
    Wire.begin(47, 48);

    return result;
  }

  LGFX_WioTrackerL2(void) {
    {
      auto cfg = _bus_instance.config();
      cfg.spi_host = SPI3_HOST;
      cfg.spi_mode = 3;
      cfg.freq_write = L2_SPI_FREQUENCY;
      cfg.freq_read = 16000000;
      cfg.pin_sclk = 42;
      // quad SPI data pins
      cfg.pin_io0 = 41;
      cfg.pin_io1 = 40;
      cfg.pin_io2 = 39;
      cfg.pin_io3 = 38;
      _bus_instance.config(cfg);
      _panel_instance.setBus(&_bus_instance);
    }

    {
      auto cfg = _panel_instance.config();
      cfg.pin_cs = 46;
      cfg.pin_rst = -1;   // reset is on the IO expander, done in board init
      cfg.pin_busy = -1;
      cfg.panel_width = 240;   // native portrait orientation
      cfg.panel_height = 320;
      cfg.memory_width = 240;
      cfg.memory_height = 320;
      cfg.offset_x = 0;
      cfg.offset_y = 0;
      cfg.offset_rotation = 1;  // panel mounted landscape (320x240)
      cfg.invert = true;
      cfg.rgb_order = true;
      cfg.dlen_16bit = false;
      cfg.bus_shared = false;
      _panel_instance.config(cfg);
    }

    {
      auto cfg = _touch_instance.config();
      cfg.pin_cs = -1;
      cfg.x_min = 0;
      cfg.x_max = 239;
      cfg.y_min = 0;
      cfg.y_max = 319;
      cfg.pin_int = -1;   // INT is on the IO expander
      cfg.offset_rotation = 2;
      cfg.i2c_port = 0;
      cfg.i2c_addr = 0x5D;
      cfg.pin_sda = 47;
      cfg.pin_scl = 48;
      cfg.bus_shared = false;
      cfg.freq = 400000;
      _touch_instance.config(cfg);
      _panel_instance.setTouch(&_touch_instance);
    }

    _panel_instance.setLight(&_light_instance);
    setPanel(&_panel_instance);
  }
};

class WioTrackerL2Display : public LGFXLitDisplay<LGFX_WioTrackerL2, 0> {   // offset_rotation has it in landscape
public:
  Panel_WioTrackerL2& panel() { return disp.panelL2(); }
};
