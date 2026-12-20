#pragma once

// A 160x80 ST7735 LCD (the Heltec T1's 0.96") for the Solo UI, drawn at its
// own resolution: the UI paints a one-bit canvas through EinkGfxDisplay (the
// misc-fixed font, icons and layout the e-ink and sim builds share), and
// endFrame() sends the rows that changed, ink as white on black like the
// OLEDs. The stock ST7735Display stretches the OLED's 128x64 by 1.25, which
// the Solo screens (pixel-placed text, icons, charts) don't survive, and keeps
// a 25 KB 16-bit canvas this one doesn't need (1.6 KB).

#include "EinkGfxDisplay.h"
#include <SPI.h>
#include <Adafruit_ST7735.h>
#include <helpers/RefCountedDigitalPin.h>

#ifndef DISPLAY_ROTATION
  #define DISPLAY_ROTATION 1
#endif
#ifndef PIN_TFT_LEDA_CTL_ACTIVE
  #define PIN_TFT_LEDA_CTL_ACTIVE HIGH
#endif

// The canvas and the panel, as a base so they're built before EinkGfxDisplay
// takes the canvas.
struct ST7735GfxPanel {
  static const int W = 160, H = 80;
  GFXcanvas1 _canvas;
  Adafruit_ST7735 _tft;
  ST7735GfxPanel() : _canvas(W, H), _tft(&SPI1, PIN_TFT_CS, PIN_TFT_DC, PIN_TFT_RST) {}
};

class ST7735GfxDisplay : private ST7735GfxPanel, public EinkGfxDisplay {
  RefCountedDigitalPin* _power;
  bool _isOn = false;
  uint8_t _level = 2;   // Settings > Brightness (0-4, NodePrefs default 2)
  void backlight(bool on);   // the LEDA line, at _level when on
  uint8_t _rotation = DISPLAY_ROTATION | 1;
  uint32_t _row_hash[H] = {};
  bool _resend = true;        // the next frame goes out whole (after init, clear)

  void initPanel();
  void sendRows(int y0, int n);

public:
  explicit ST7735GfxDisplay(RefCountedDigitalPin* power = nullptr)
    : EinkGfxDisplay(W, H, _canvas), _power(power) {}

  bool begin();
  bool isOn() override { return _isOn; }
  bool isEink() override { return false; }   // a fast panel: animations, live ticks
  void turnOn() override;
  void turnOff() override;
  void setBrightness(uint8_t level) override;
  void clear() override;
  void setDisplayRotation(uint8_t rot) override;
  void endFrame() override;

#ifdef ENABLE_SCREENSHOT
  // The canvas, row-major, one bit a pixel, 1 = lit: what the e-ink type reads.
  const uint8_t* getBuffer() override { return _canvas.getBuffer(); }
  uint16_t getBufferSize() override { return W * H / 8; }
  uint8_t getDisplayType() override { return 1; }
  int screenshotWidth() override { return W; }
  int screenshotHeight() override { return H; }
#endif
};
