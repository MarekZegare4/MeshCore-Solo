#pragma once

#include <helpers/ui/LGFXDisplay.h>

// An LCD over LovyanGFX as the color UI wants it (ui-lvgl/Board.h): the light
// under the firmware's control, so that nothing but a finished frame is ever
// seen. LGFX: the board's device, its panel and backlight set up; ROTATION: what
// brings it to landscape.
template <class LGFX, int ROTATION>
class LGFXLitDisplay : public LGFXDisplay {
protected:
  LGFX disp;

private:
  // The backlight from one PWM level to another over ~80 ms, on a square
  // curve (the eye sees the low end's steps). Blocks; 0 ends in standby.
  void fade(uint8_t from, uint8_t to) {
    const int STEPS = 8;
    for (int i = 1; i <= STEPS; i++) {
      const int t = i * 256 / STEPS;   // 0..256
      const int k = from < to ? t * t / 256 : 256 - (256 - t) * (256 - t) / 256;
      const int v = from + ((int)to - from) * k / 256;
      display->panel()->setBrightness((uint8_t)(i == STEPS ? to : (v < 1 ? 1 : v)));
      delay(8);
    }
  }

  bool _lit = false;     // the light has come on with the first frame
  uint8_t _level = 153;  // the backlight PWM wanted: lit only while the screen is on

public:
  LGFXLitDisplay() : LGFXDisplay(320, 240, disp) {}

  // NodePrefs::display_brightness level 0-4 -> backlight PWM
  void setBrightness(uint8_t level) override {
    static const uint8_t PWM[5] = { 20, 60, 120, 190, 255 };
    setBacklight(PWM[level > 4 ? 4 : level]);
  }
  // The backlight PWM (1-255), the one way it is set: kept, and lit only while
  // the screen is on and has drawn -- a level set with the screen off (a
  // setting from the app or a restored backup) came on over a sleeping, black
  // panel. fadeIn() brings the light up to it.
  void setBacklight(uint8_t pwm) {
    _level = pwm ? pwm : 1;
    if (_isOn && _lit) display->setBrightness(_level);
  }

  // Screen off: the backlight fades out, then the panel sleeps. Screen on: the
  // panel wakes with the light still off -- the caller draws a fresh frame
  // first (the panel shows what's left in its memory for a moment, a white
  // flash) -- and fadeIn() brings the light up.
  void turnOff() override {
    if (_isOn) {
      fade(display->getBrightness(), 0);
      display->sleep();
    }
    _isOn = false;
  }
  void turnOn() override {
    if (!_isOn) {
      display->panel()->setSleep(false);
      delay(10);   // the panel takes no pixels just out of sleep
    }
    _isOn = true;
  }
  void fadeIn() { fade(0, _level); }

  // The first frame goes out with the light still off, then the light comes on:
  // lit any sooner, the panel shows what it holds in memory for as long as the
  // frame takes.
  void endFrame() override {
    LGFXDisplay::endFrame();
    if (!_lit) { _lit = true; if (_isOn) display->setBrightness(_level); }
  }

  // direct access to the LGFX device (LVGL flush/touch glue)
  lgfx::LGFX_Device* lgfxDevice() { return &disp; }
  // LVGL draws straight to the panel: the frame sprite (76 KB of PSRAM) only
  // carried the boot "Loading..." -- given back once LVGL takes over.
  void releaseFrameBuffer() { buffer.deleteSprite(); }

  // shadows LGFXDisplay::begin() (non-virtual, called on the concrete type in
  // main.cpp)
  bool begin() {
    turnOn();
    display->init();
    display->setRotation(ROTATION);
    display->setColorDepth(8);
    // The zoomed sprite blit stops a pixel short of the panel edge, so those
    // pixels keep whatever the panel powered up with (they showed as coloured
    // lines down the right side and along the bottom). Clear the panel once.
    display->fillScreen(TFT_BLACK);
    display->setTextColor(TFT_WHITE);   // the light comes on with the first frame (endFrame())

    buffer.setColorDepth(8);
    buffer.setPsram(true);
    buffer.createSprite(width(), height());

    return true;
  }
};
