#pragma once

#include <helpers/ui/LGFXLitDisplay.h>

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
};

class LGFX_MeshPagerX2 : public lgfx::LGFX_Device {
  Panel_MeshPagerX2 _panel;
  lgfx::Bus_SPI _bus;
  lgfx::Light_PWM _light;

public:
  LGFX_MeshPagerX2() {
    auto b = _bus.config();
    b.spi_host = SPI2_HOST;
    b.freq_write = 40000000;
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
    p.readable = false;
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
