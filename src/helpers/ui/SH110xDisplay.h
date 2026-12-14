#pragma once

// The SH110x OLEDs (SH1106 128x64, SH1107 128x128) behind one driver: the
// misc-fixed 6x9 font with UTF-8, frames sent in changed 32-column blocks only,
// slide transitions, brightness, inversion and screenshots. The two panels
// differ only in their height and a few commands; SH1106Display.h and
// SH1107Display.h name them. The member definitions are in SH110xDisplayImpl.h,
// instantiated in SH1106Display.cpp / SH1107Display.cpp, so the font tables land
// in one translation unit.

#include "DisplayDriver.h"
#include <Wire.h>
#include <Adafruit_GFX.h>
#define SH110X_NO_SPLASH
#include <Adafruit_SH110X.h>

#ifndef PIN_OLED_RESET
#define PIN_OLED_RESET -1
#endif

#ifndef DISPLAY_ADDRESS
#define DISPLAY_ADDRESS 0x3C
#endif

// Adafruit's display() always sends whole pages from the first dirty one down,
// and startFrame() clears the whole buffer, so every frame went out in full
// (1 KB on 128x64, ~31 ms at 400 kHz). This adds a sender for single
// 32-column blocks; both panels address the same way (page, column).
template <class Panel>
class SH110xPaged : public Panel {
public:
  using Panel::Panel;
  bool canSendBlocks() const { return this->i2c_dev != nullptr; }
  void sendBlock(uint8_t page, uint8_t col, uint8_t len);
};

template <class Panel, int H>
class SH110xDisplay : public DisplayDriver
{
protected:
  SH110xPaged<Panel> display;
  bool _isOn;
  bool _inv_want = false, _inv_shown = false;   // invertFrame(): this frame's, and the panel's
  uint8_t _color;
  uint8_t _contrast;
  uint8_t _contrast_max;   // the panel's top contrast (Settings > Brightness scales up to it)
  uint8_t _precharge;
  bool _single_font = true;   // OLED is single-font (misc-fixed 6x9); the Lemon/default switch is retired here
  int  _text_sz;
  // Frame-skip: endFrame() hashes each 32-column block of each 8-px page
  // (FNV-1a, no external dep) and sends only the blocks whose hash changed: a
  // clock tick or a moved selection is a few blocks, not the whole screen, and
  // an unchanged frame sends nothing. No frame copy needed. _force_redraw
  // guarantees the first frame and the frame after turnOn()/clear() go out whole.
  static const uint8_t BLOCK_W = 32;
  static const uint8_t BLOCKS = (128 / BLOCK_W) * (H / 8);
  uint32_t _block_hash[BLOCKS] = {};
  bool     _force_redraw = true;
  // slideBegin()'s copy of the frame on screen (only rows >= _slide_y0 are used).
  uint8_t  _slide_old[128 * H / 8];
  int      _slide_y0 = 0;

  bool i2c_probe(TwoWire &wire, uint8_t addr);
  // Thin wrapper over the shared misc-fixed renderer (MiscFixedRenderer.h), kept
  // out of this header so the font tables land in one translation unit only.
  uint8_t glyphXAdvance(uint32_t cp);
  // Panel-specific commands after DISPLAYON (the SH1107's oscillator).
  virtual void panelOn() { }

public:
  explicit SH110xDisplay(uint8_t contrast_max = 255)
    : DisplayDriver(128, H), display(128, H, &Wire, PIN_OLED_RESET) {
    _isOn = false; _contrast_max = contrast_max; _contrast = contrast_max; _precharge = 0x1F; _text_sz = 1;
  }
  bool begin();

  bool isOn() override { return _isOn; }
  bool invertFrame() override { _inv_want = true; return true; }
  void turnOn() override;
  void turnOff() override;
  void clear() override;
  void startFrame(ColorVal bkg = UIColor::window_bkg) override;
  bool slideBegin(int y0) override;
  void slideCompose(int dx) override;
  void setTextSize(int sz) override;
  void setColor(ColorVal c) override;
  void setCursor(int x, int y) override;
  void print(const char *str) override;
  void fillRect(int x, int y, int w, int h) override;
  void drawRect(int x, int y, int w, int h) override;
  void drawXbm(int x, int y, const uint8_t *bits, int w, int h) override;
  uint16_t getTextWidth(const char *str) override;
  uint16_t getCodepointWidth(uint32_t cp) override {
    if (_single_font) return glyphXAdvance(cp);
    return 6 * _text_sz;  // built-in 5x7 font: 6 px advance per glyph
  }
  int getCharWidth() const override { return 6 * _text_sz; }   // misc-fixed 6x9 is 6px wide
  int getLineHeight() const override { return (_single_font ? 9 : 8) * _text_sz; }  // misc-fixed 6x9 box height
  // Only the built-in classic font pads every measured string by one trailing
  // advance column (see DisplayDriver::textWidthTrailingGap()); a
  // misc-fixed string ends at its last cell (no padding).
  int textWidthTrailingGap() const override { return _single_font ? 0 : 1; }
  void setSingleFont(bool) override { }   // single-font: ignore toggles, stay misc-fixed 6x9
  bool isSingleFont() const override { return _single_font; }
  void translateUTF8ToBlocks(char* dest, const char* src, size_t dest_size) override;
  void setBrightness(uint8_t level) override;
  void endFrame() override;

#ifdef ENABLE_SCREENSHOT
  const uint8_t* getBuffer() override { return display.getBuffer(); }
  uint16_t getBufferSize() override { return (uint16_t)((width() * height()) / 8); }
  uint8_t getDisplayType() override { return 0; }
#endif
};
