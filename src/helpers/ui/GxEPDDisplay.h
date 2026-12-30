#pragma once

#include <SPI.h>
#include <Wire.h>

#define ENABLE_GxEPD2_GFX 0

// Always use the patched copy of GxEPD2_BW.h from lib/GxEPD2-patch/src/: it
// adds writeInverseForRedrive() (needed by every e-ink build, see endFrame())
// and, under ENABLE_SCREENSHOT, getBuffer()/getBufferSize().  Both need the
// class's private framebuffer, so they have to live in the header itself.  The
// include guard (_GxEPD2_BW_H_) prevents the installed library version from
// being compiled as well; the copy tracks the 1.6.2 pin every e-ink variant's
// lib_deps uses.
#include "../../../lib/GxEPD2-patch/src/GxEPD2_BW.h"
#include <GxEPD2_3C.h>
#include <GxEPD2_4C.h>
#include <GxEPD2_7C.h>

#include "EinkGfxDisplay.h"
#include "GxEPD2_FastWrite.h"
#include "GxEPD2_GDEM0213B74WT.h"

// EINK_FAST_WRITES=1: drive the panel through its <model>_Fast subclass
// (GxEPD2_FastWrite.h) -- the same bytes, sent a row at a time in bulk instead
// of one SPI call per byte. Only for panels that have one.
#define EINK_CAT_(a, b) a##b
#define EINK_CAT(a, b) EINK_CAT_(a, b)
#if defined(EINK_DISPLAY_MODEL) && defined(EINK_FAST_WRITES) && EINK_FAST_WRITES
  #define EINK_PANEL_TYPE EINK_CAT(EINK_DISPLAY_MODEL, _Fast)
#elif defined(EINK_DISPLAY_MODEL)
  #define EINK_PANEL_TYPE EINK_DISPLAY_MODEL
#endif

// This driver calls callBusyPump() during its BUSY-pin waits; app code keys
// its setBusyPumpFn() wiring off this so it isn't compiled for displays (or
// the sim, whose radio isn't a RadioLibWrapper) that never would.
#define DISPLAY_HAS_BUSY_PUMP 1

#ifndef DISPLAY_ROTATION
  #define DISPLAY_ROTATION 0
#endif

// Panel native dimensions before rotation. Derived from the model class when
// EINK_DISPLAY_MODEL is set (its visible width: some controllers carry a few
// columns more than the glass shows); override with EINK_PANEL_W/H for other
// panels.
#if defined(EINK_DISPLAY_MODEL)
  #ifndef EINK_PANEL_W
    #define EINK_PANEL_W EINK_DISPLAY_MODEL::WIDTH_VISIBLE
  #endif
  #ifndef EINK_PANEL_H
    #define EINK_PANEL_H EINK_DISPLAY_MODEL::HEIGHT
  #endif
#else
  #ifndef EINK_PANEL_W
    #define EINK_PANEL_W 200
    #define EINK_PANEL_H 200
  #endif
#endif

// The panel's light: with the screen (a ThinkNode), on the board's own touch
// button (the stock T-Echo, BACKLIGHT_BTN), or by hand (EINK_FRONTLIGHT_BY_HAND,
// the Solo T-Echo, whose touch button is the UI's Back).
#if (defined(DISP_BACKLIGHT) || defined(EXP_PIN_BACKLIGHT)) && !defined(BACKLIGHT_BTN) && defined(EINK_FRONTLIGHT_BY_HAND)
  #define GXEPD_FRONTLIGHT_BY_HAND 1
#else
  #define GXEPD_FRONTLIGHT_BY_HAND 0
#endif

// Odd rotations (1, 3) swap width and height.
#define EINK_DISP_W ((DISPLAY_ROTATION & 1) ? EINK_PANEL_H : EINK_PANEL_W)
#define EINK_DISP_H ((DISPLAY_ROTATION & 1) ? EINK_PANEL_W : EINK_PANEL_H)

// EINK_COLORS=4: a black / white / yellow / red panel (GxEPD2_4C, 2 bits a
// pixel). Every refresh is a full one: these panels have no fast partial
// update, and the picture keeps without voltage. The UI draws in black and
// white as on any e-ink; Status > Colors shows the four inks.
#if defined(EINK_COLORS) && EINK_COLORS == 4
  #define GXEPD_4C 1
#else
  #define GXEPD_4C 0
#endif

// EINK_FULL_REFRESH_ONLY=1: a black-and-white panel without a partial update
// worth having (the wide-temperature 2.13"), as the colour one always is. A
// changed frame waits for refreshIfDue(), so a run of key presses is one refresh.
#if GXEPD_4C || (defined(EINK_FULL_REFRESH_ONLY) && EINK_FULL_REFRESH_ONLY)
  #define GXEPD_FULL_ONLY 1
#else
  #define GXEPD_FULL_ONLY 0
#endif

#if defined(EINK_DISPLAY_MODEL) && GXEPD_4C
// The colour 2.13" (GDEY0213F51) has 128 columns in its controller and 122
// under the glass, the glass on columns 0..121. The rotations that count
// columns down from the far end (1 and 2) would put the frame's first rows on
// the 6 hidden columns -- the top of the tab bar cut off -- so they draw that
// many pixels further in.
template <class Panel>
class GxEPD2_4C_Glass : public GxEPD2_4C<Panel, Panel::HEIGHT> {
  typedef GxEPD2_4C<Panel, Panel::HEIGHT> Base;
public:
  explicit GxEPD2_4C_Glass(Panel epd) : Base(epd) {}
  void drawPixel(int16_t x, int16_t y, uint16_t color) override {
    const int16_t hidden = Panel::WIDTH - Panel::WIDTH_VISIBLE;
    switch (this->getRotation()) {
      case 1: y += hidden; break;
      case 2: x += hidden; break;
    }
    Base::drawPixel(x, y, color);
  }
};
#endif

// The panel object, as a base so it's built before EinkGfxDisplay draws on it.
struct GxEPDPanel {
#if defined(EINK_DISPLAY_MODEL) && GXEPD_4C
  GxEPD2_4C_Glass<EINK_PANEL_TYPE> display;
  GxEPDPanel() : display(EINK_PANEL_TYPE(PIN_DISPLAY_CS, PIN_DISPLAY_DC, PIN_DISPLAY_RST, PIN_DISPLAY_BUSY)) {}
#elif defined(EINK_DISPLAY_MODEL)
  GxEPD2_BW<EINK_PANEL_TYPE, EINK_PANEL_TYPE::HEIGHT> display;
  GxEPDPanel() : display(EINK_PANEL_TYPE(PIN_DISPLAY_CS, PIN_DISPLAY_DC, PIN_DISPLAY_RST, PIN_DISPLAY_BUSY)) {}
#else
  GxEPD2_BW<GxEPD2_150_BN, 200> display;
  GxEPDPanel() : display(GxEPD2_150_BN(DISP_CS, DISP_DC, DISP_RST, DISP_BUSY)) {}
#endif
};

class GxEPDDisplay : private GxEPDPanel, public EinkGfxDisplay {
  bool _init = false;
  bool _isOn = false;
#if GXEPD_FRONTLIGHT_BY_HAND
  bool _light = false;              // lit by hand (setFrontlight()), until the screen goes off
#endif
  void writeLight(bool on);
  uint8_t _full_refresh_interval = 0;
  uint8_t _partial_count = 0;
  bool _panel_sleep = false;        // Settings > Display > Panel sleep
#if GXEPD_FULL_ONLY
  // Every refresh takes seconds (colour: ~20) with the whole panel flashing, so a changed
  // frame waits: until it has stayed the same a moment (a slide or a toast
  // coming in is one refresh, at its end), and, when no key was pressed since
  // the last refresh, until a while has passed (a clock, the battery).
  // The settling lets a run of key presses (five steps left to a
  // tab) end in one refresh; presses made during a refresh are kept by the
  // buttons' edge capture and replayed after it.
#if GXEPD_4C
  static const unsigned long SETTLE_MS = 1000;
  static const unsigned long BACKGROUND_GAP_MS = 3UL * 60 * 1000;
#else
  static const unsigned long SETTLE_MS = 300;
  static const unsigned long BACKGROUND_GAP_MS = 60UL * 1000;
#endif
  bool _pending = false;            // the buffer holds a frame the panel doesn't show yet
  uint32_t _pending_hash = 0;
  unsigned long _pending_since = 0;
  bool _input = true;               // a key since the last refresh (and at boot)
  uint32_t _refresh_ms = EINK_PANEL_TYPE::full_refresh_time;   // how long the last full refresh took (the driver's figure until one is timed)
  void refreshIfDue();
#endif
  bool _awake = false;              // controller out of deep sleep: a refresh since the last idle() sleep
  unsigned long _refreshed_at = 0;

  // GxEPD2_EPD::setBusyCallback() wants a plain function pointer with a
  // void* param, not a member function -- this trampolines back into the
  // instance so callBusyPump() (DisplayDriver.h) can reach whatever board
  // setup registered via setBusyPumpFn(). _waitWhileBusy() calls the callback
  // *instead of* its own delay(1), so keep that delay here: without it the
  // wait becomes a hard spin that starves the RTOS idle task (no CPU sleep)
  // and equal-priority tasks for the whole refresh.
  static void busyCallbackTrampoline(const void* param) {
    ((GxEPDDisplay*)param)->callBusyPump();
    delay(1);
  }

public:
  GxEPDDisplay() : EinkGfxDisplay(EINK_DISP_W, EINK_DISP_H, display) {}

// The screenshot sends a 1-bit frame: none from a colour panel (yet).
#if defined(ENABLE_SCREENSHOT) && !GXEPD_4C
  const uint8_t* getBuffer() override { return display.getBuffer(); }
  uint16_t getBufferSize() override { return display.getBufferSize(); }
  uint8_t getDisplayType() override { return 1; }  // 1 = e-ink
  // GxEPD2's own dimensions after rotation, of the visible area.
  int screenshotWidth()         override { return (int)display.width(); }
  int screenshotHeight()        override { return (int)display.height(); }
  uint8_t screenshotRotation()  override { return (uint8_t)display.getRotation(); }
#endif

  bool begin();

  bool isOn() override { return _isOn; }
#if GXEPD_FRONTLIGHT_BY_HAND
  bool hasFrontlight() const override { return true; }
  bool frontlight() const override { return _light; }
  void setFrontlight(bool on) override;
#endif
  void turnOn() override;
  void turnOff() override;
  void showPoweredOff() override;
  void clear() override;
  void setDisplayRotation(uint8_t rot) override;
  void setFullRefreshInterval(uint8_t n) override { _full_refresh_interval = n; _partial_count = 0; }
  void setPanelSleep(bool on) override { _panel_sleep = on; }
  void endFrame() override;
  void idle() override;
#if GXEPD_FULL_ONLY
  void noteInput() override { _input = true; }
  // A key's frame settles, then takes a whole refresh: longer in the cold.
  uint32_t frameLagMs() const override { return SETTLE_MS + _refresh_ms; }
#endif
};
