#include "ST7735GfxDisplay.h"
#include "EinkGfxDisplayImpl.h"

// One bit a pixel: 0 is the background, anything else lit.
ColorVal UIColor::window_bkg = 0;
ColorVal UIColor::title_bkg = 0;
ColorVal UIColor::title_txt = 1;
ColorVal UIColor::primary_txt = 1;
ColorVal UIColor::secondary_txt = 1;
ColorVal UIColor::warning_txt = 1;
ColorVal UIColor::popup_bkg = 0;
ColorVal UIColor::popup_txt = 1;
ColorVal UIColor::corp_blue = 1;

static const uint16_t LIT = ST77XX_WHITE, DARK = ST77XX_BLACK;

// The init the stock T1 build runs (ST7735Display.cpp: 7735R, 160x80 at
// column 24), from the Adafruit library, which knows this panel as the mini
// 160x80.
void ST7735GfxDisplay::initPanel() {
  _tft.initR(INITR_MINI160x80);
  _tft.setSPISpeed(8000000);
  _tft.setRotation(_rotation);
  _resend = true;
}

// The backlight dims by PWM on the LEDA line; dark and full are a plain level
// with the pin given back by the PWM module, so an unlit screen (and a full
// one) keeps no PWM, and its clock, running while the board sleeps.
void ST7735GfxDisplay::backlight(bool on) {
  static const uint8_t duty[] = { 12, 40, 90, 160, 255 };   // levels 0-4
  uint8_t d = on ? duty[_level] : 0;
  if (d == 0 || d == 255) {
#ifdef NRF52_PLATFORM
    for (int i = 0; i < HWPWM_MODULE_NUM; i++) {
      if (!HwPWMx[i]->checkPin(PIN_TFT_LEDA_CTL)) continue;
      HwPWMx[i]->removePin(PIN_TFT_LEDA_CTL);
      if (HwPWMx[i]->usedChannelCount() == 0) HwPWMx[i]->stop();
    }
#endif
    pinMode(PIN_TFT_LEDA_CTL, OUTPUT);
    digitalWrite(PIN_TFT_LEDA_CTL, d ? PIN_TFT_LEDA_CTL_ACTIVE : !PIN_TFT_LEDA_CTL_ACTIVE);
    return;
  }
  analogWrite(PIN_TFT_LEDA_CTL, PIN_TFT_LEDA_CTL_ACTIVE == HIGH ? d : 255 - d);
}

void ST7735GfxDisplay::setBrightness(uint8_t level) {
  _level = level < 5 ? level : 4;
  if (_isOn) backlight(true);
}

bool ST7735GfxDisplay::begin() {
  if (!_isOn) {
    if (_power) _power->claim();
    _isOn = true;
  }
  backlight(false);   // dark until the first frame is in
  delay(20);   // the panel's supply, just switched on
  initPanel();
  _canvas.fillScreen(0);
  forceRedraw();
  sendRows(0, H);
  backlight(true);
  return true;
}

void ST7735GfxDisplay::turnOn() {
  if (_isOn) return;
  // The supply may have been cut (shared with the GPS, so not always): the
  // panel comes back from a full init either way.
  begin();
}

void ST7735GfxDisplay::turnOff() {
  if (!_isOn) return;
  backlight(false);
  _tft.enableDisplay(false);
  _tft.enableSleep(true);
  if (_power) _power->release();
  _isOn = false;
}

void ST7735GfxDisplay::clear() {
  _canvas.fillScreen(0);
  forceRedraw();
  _resend = true;
}

void ST7735GfxDisplay::setDisplayRotation(uint8_t rot) {
  // The panel is landscape whichever way up: 1 or 3, turned in the panel.
  _rotation = (rot & 3) | 1;
  if (_isOn) _tft.setRotation(_rotation);
  forceRedraw();
  _resend = true;
}

// Rows y0 .. y0+n-1 of the canvas, one bit a pixel, out as RGB565.
void ST7735GfxDisplay::sendRows(int y0, int n) {
  static uint16_t line[W];
  const uint8_t* buf = _canvas.getBuffer();
  const int stride = (W + 7) / 8;
  _tft.startWrite();
  _tft.setAddrWindow(0, y0, W, n);
  for (int y = y0; y < y0 + n; y++) {
    const uint8_t* row = buf + y * stride;
    for (int x = 0; x < W; x++) {
      const uint16_t c = (row[x >> 3] & (0x80 >> (x & 7))) ? LIT : DARK;
      line[x] = (uint16_t)((c << 8) | (c >> 8));   // big-endian, as the panel takes it
    }
    _tft.writePixels(line, W, true, true);
  }
  _tft.endWrite();
}

// Only the rows that changed since the last frame, neighbours in one window.
void ST7735GfxDisplay::endFrame() {
  if (!_isOn || !frameChanged()) return;
  const uint8_t* buf = _canvas.getBuffer();
  const int stride = (W + 7) / 8;
  bool dirty[H];
  for (int y = 0; y < H; y++) {
    uint32_t h = 2166136261u;
    for (int i = 0; i < stride; i++) { h ^= buf[y * stride + i]; h *= 16777619u; }
    dirty[y] = _resend || h != _row_hash[y];
    _row_hash[y] = h;
  }
  _resend = false;
  for (int y = 0; y < H; ) {
    if (!dirty[y]) { y++; continue; }
    int e = y;
    while (e + 1 < H && dirty[e + 1]) e++;
    sendRows(y, e - y + 1);
    y = e + 1;
  }
}
