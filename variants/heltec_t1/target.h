#pragma once

#define RADIOLIB_STATIC_ONLY 1
#include <RadioLib.h>
#include <T1Board.h>
#include <helpers/AutoDiscoverRTCClock.h>
#include <helpers/radiolib/CustomSX1262Wrapper.h>
#include <helpers/radiolib/RadioLibWrappers.h>
#include <helpers/sensors/EnvironmentSensorManager.h>
#include <helpers/sensors/LocationProvider.h>

#ifdef DISPLAY_CLASS
#include <helpers/ui/MomentaryButton.h>
#ifdef ST7735_GFX_DISPLAY
#include <helpers/ui/ST7735GfxDisplay.h>   // the Solo build: the panel at its own 160x80
#else
#include <helpers/ui/ST7735Display.h>
#endif
#else
#include "helpers/ui/NullDisplayDriver.h"
#endif

extern T1Board board;
extern WRAPPER_CLASS radio_driver;
extern AutoDiscoverRTCClock rtc_clock;
extern EnvironmentSensorManager sensors;

#ifdef DISPLAY_CLASS
extern DISPLAY_CLASS display;
extern MomentaryButton user_btn;
#ifdef PIN_BACK_BTN
extern MomentaryButton back_btn;
#endif
#endif

bool radio_init();
mesh::LocalIdentity radio_new_identity();
