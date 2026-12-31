#pragma once
// What the color interface asks of a board, so that nothing else in ui-lvgl
// names one. A board that differs from the defaults below says so with -D in
// its platformio.ini.
//
// The build: [solo_color] of the root platformio.ini (-D SOLO_COLOR): an
// ESP32-S3 with PSRAM and a 320 x 240 screen, landscape.
//
// From the variant, besides what every companion build has (the simulator's
// own stand-ins: LvglPort.h):
//   DISPLAY_CLASS  over LovyanGFX: lgfxDevice(), releaseFrameBuffer(),
//                  setBacklight(1-255); turnOn() leaves the light off and
//                  fadeIn() brings it up, the first endFrame() lights it. With
//                  UI_FLUSH_DMA also panel() with flushStart(), flushWait().
//   board          isExternalPowered(); with UI_TOUCH touchSleep(), touchWake();
//                  with UI_WAKE_BUTTON readWakeButton(); with UI_POWER_BUTTON
//                  readPowerButton(); with UI_KEYS readKeys(), a KeyBit for
//                  every key held.
//   gps            a MicroNMEALocationProvider (rxChars(), sky()).
//   user_btn       the side button, with PIN_USER_BTN.
//   PIN_SDMMC_CLK, PIN_SDMMC_CMD, PIN_SDMMC_D0   the card's wiring.

// A touch panel: a finger drives the screens, one from the console too.
#ifndef UI_TOUCH
#define UI_TOUCH 1
#endif

// A second button, board.readWakeButton(): the screen on and off, SOS when
// held, a screenshot together with the side button.
#ifndef UI_WAKE_BUTTON
#define UI_WAKE_BUTTON 0
#endif

// A phone's power button, board.readPowerButton(): short, the screen off and
// locked, or on; held, the power menu; held on, off (PowerMenu.h).
#ifndef UI_POWER_BUTTON
#define UI_POWER_BUTTON 0
#endif

// Arrow keys, OK and Return, board.readKeys(): a frame moves from one thing to
// the next, OK is a finger on it (KeyNav.h).
#ifndef UI_KEYS
#define UI_KEYS 0
#endif
// Laid out for them (no touch panel): a low title bar without a back button,
// the row the keys are on lit, Left and Right on its value or the screen's
// tabs, what the keys do in a line at the bottom. The simulator has both.
#ifdef SIM_PLATFORM
inline bool s_keys_ui = false;
inline bool keysUi() { return s_keys_ui; }
#else
constexpr bool keysUi() { return UI_KEYS && !UI_TOUCH; }
#endif
// The radio as a receiver of other things than the mesh (SdrScreen.h): an
// LR2021 (helpers/sdr). The simulator's is made up, and there when asked for.
#ifndef HAS_SDR
#define HAS_SDR 0
#endif
#if HAS_SDR && defined(SIM_PLATFORM)
inline bool s_has_sdr = false;
inline bool hasSdr() { return s_has_sdr; }
#else
constexpr bool hasSdr() { return HAS_SDR; }
#endif

// The ESP32-S3's own radio as a receiver of the 2.4 GHz band (WideScreen.h).
#ifndef HAS_WIDE_RX
#define HAS_WIDE_RX 0
#endif

// Drones' Remote ID by its WiFi and Bluetooth (AirScreen.h, helpers/air/DroneRx.h).
#ifndef HAS_DRONE_RX
#define HAS_DRONE_RX 0
#endif
#define HAS_AIR (HAS_SDR || HAS_DRONE_RX)   // its screen: the drones alone without the LR2021

enum KeyBit : uint8_t { PAD_UP = 1, PAD_DOWN = 2, PAD_LEFT = 4, PAD_RIGHT = 8, PAD_OK = 16, PAD_RETURN = 32 };

// The device as crash reports and coverage uploads name it.
#ifndef SOLO_BOARD_ID
#define SOLO_BOARD_ID "sim"
#endif

// The card lent to a computer, as the computer names it (16 characters at most).
#ifndef USB_DRIVE_NAME
#define USB_DRIVE_NAME "Solo SD card"
#endif
