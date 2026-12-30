#pragma once

#include <helpers/ui/LGFXLitDisplay.h>
#include <esp_intr_alloc.h>
#include <soc/spi_struct.h>

// ST7789 240 x 320 on SPI (SCK 12, MOSI 11, CS 10, DC 13), backlight PWM on
// 46. Power and reset are on the expander: MeshPagerX2Board::begin() has done
// both before this starts. No touch.

// LovyanGFX's own writes wait for the wire; these two send an area (in the
// panel's byte order, at most 32 KB) by DMA while the next one is drawn.
struct Panel_MeshPagerX2 : public lgfx::Panel_ST7789 {
  void flushStart(int x, int y, int w, int h, const uint8_t* data, uint32_t len) {
    setWindow(x, y, x + w - 1, y + h - 1);
    _bus->writeBytes(data, len, true, true);
  }
  void flushWait() { _bus->wait(); }

  // For ui-lvgl/ScanFlush.h. The line it is showing now, of SCAN_LINES (from
  // panel_height on: between two pictures), read over its data line; a picture
  // takes it SCAN_US.
  static const int SCAN_LINES = 334, SCAN_US = 16760, WRITE_HZ = 80000000;
  static const int PIECE_US = 55;
  static const bool SCAN_LEFT = false;     // as held, from the left edge to the right one
  int scanLine() {
    readCommand(CMD_GETSCANLINE, 0, 2);   // it answers with the line it showed when last asked
    const uint32_t v = readCommand(CMD_GETSCANLINE, 0, 2);
    return (v & 0xFF) << 8 | (v >> 8 & 0xFF);
  }
  // As flushWait(), the task asleep meanwhile: the DMA's end wakes it.
  void flushSleep() {
    if (!_told) {
      _told = xTaskGetCurrentTaskHandle();
      esp_intr_alloc(ETS_SPI2_INTR_SOURCE, ESP_INTR_FLAG_SHARED | ESP_INTR_FLAG_LOWMED, sent, this, &_intr);
    }
    while (GPSPI2.cmd.usr) {
      GPSPI2.dma_int_clr.trans_done = 1;
      GPSPI2.dma_int_ena.trans_done = 1;
      if (!GPSPI2.cmd.usr) break;
      ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(2));
    }
    _bus->wait();
  }
  // What is written next lies as the panel's own lines run (240 wide, 320 of
  // them), or landscape again. The panel's side only: the library's idea of the
  // size stays, which the other core may be asking for.
  void ownLines(bool on) {
    writeCommand(CMD_MADCTL, 1);
    writeData(getMadCtl(on ? 0 : _rotation) | (_cfg.rgb_order ? MAD_RGB : MAD_BGR), 1);
  }

private:
  TaskHandle_t _told = nullptr;
  intr_handle_t _intr = nullptr;
  static void sent(void* self) {
    if (!GPSPI2.dma_int_st.trans_done) return;
    GPSPI2.dma_int_ena.trans_done = 0;
    GPSPI2.dma_int_clr.trans_done = 1;
    BaseType_t woken = pdFALSE;
    vTaskNotifyGiveFromISR(((Panel_MeshPagerX2*)self)->_told, &woken);
    portYIELD_FROM_ISR(woken);
  }
};

class LGFX_MeshPagerX2 : public lgfx::LGFX_Device {
  Panel_MeshPagerX2 _panel;
  lgfx::Bus_SPI _bus;
  lgfx::Light_PWM _light;

public:
  LGFX_MeshPagerX2() {
    auto b = _bus.config();
    b.spi_host = SPI2_HOST;
    b.freq_write = Panel_MeshPagerX2::WRITE_HZ;   // the pins are SPI2's own; read back, every pixel was right
    b.freq_read = 8000000;
    b.spi_3wire = true;       // the panel answers on the data line
    b.pin_sclk = 12;
    b.pin_mosi = 11;
    b.pin_miso = -1;
    b.pin_dc = 13;
    b.dma_channel = SPI_DMA_CH_AUTO;
    _bus.config(b);
    _panel.setBus(&_bus);

    auto p = _panel.config();
    p.pin_cs = 10;
    p.pin_rst = -1;
    p.pin_busy = -1;
    p.panel_width = 240;
    p.panel_height = 320;
    p.invert = true;
    p.readable = true;
    p.bus_shared = false;
    _panel.config(p);

    auto l = _light.config();
    l.pin_bl = 46;
    l.freq = 5000;
    l.pwm_channel = 7;
    _light.config(l);
    _panel.setLight(&_light);
    setPanel(&_panel);
  }
  // Dark until the first frame, as on every screen of this kind: not the
  // library's half light over a panel still holding noise.
  bool init_impl(bool use_reset, bool use_clear) override {
    const bool ok = LGFX_Device::init_impl(use_reset, use_clear);
    _panel.setBrightness(0);
    return ok;
  }
  Panel_MeshPagerX2& panelX2() { return _panel; }
};

class MeshPagerX2Display : public LGFXLitDisplay<LGFX_MeshPagerX2, 1> {
public:
  Panel_MeshPagerX2& panel() { return disp.panelX2(); }
};
