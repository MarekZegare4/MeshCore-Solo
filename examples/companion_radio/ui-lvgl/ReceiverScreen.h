#pragma once
// Home > Receiver: everything the LR2021 can listen to besides the mesh
// (SdrScreen.h, ScanScreen.h, SondeScreen.h, AirScreen.h, UsbRxScreen.h) under one app, as
// tiles like Home's own. Back from any of them comes here, onto its tile.
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp after HomeScreen.h.

#if HAS_SDR

static void onOpenReceiver(lv_event_t*) { s_ui->showReceiver(); }

void UITask::showReceiver() {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  _screen = SCR_RECEIVER;
  lv_obj_t* body = newScreen(TR("Receiver"), true);
  lv_obj_set_scrollable(body, false);
  lv_obj_set_flex_flow(body, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_flex_align(body, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  lv_obj_set_style_pad_column(body, homeGap(), 0);
  lv_obj_set_style_pad_row(body, homeGap(), 0);
  const int32_t h = (lv_obj_get_style_height(body, LV_PART_MAIN) - 2 * theme::PAD - homeGap()) / 2;   // two rows fill it
  static const struct { const char* icon; const char* text; lv_event_cb_t cb; } TILES[] = {
    { LV_SYMBOL_AUDIO, TRN("FM radio"),         onOpenFm },
    { UI_SYMBOL_AREA,  TRN("Spectrum"),         onOpenSpectrum },
    { UI_SYMBOL_DISH,  TRN("Scanner"),          onOpenScan },
    { UI_SYMBOL_CHUTE, TRN("Weather balloons"), onOpenSonde },
    { UI_SYMBOL_PLANE, TRN("Air traffic"),      onOpenAir },
    { LV_SYMBOL_USB,   TRN("SDR over USB"),     onOpenUsbRx },
#if HAS_WIDE_RX
    { UI_SYMBOL_WAVES, TRN("2.4 GHz"),          onOpenWide },
#endif
  };
  const int cols = (sizeof(TILES) / sizeof(TILES[0]) + 1) / 2;
  for (const auto& t : TILES) lv_obj_set_height(homeTile(body, t.icon, i18n::tr(t.text), t.cb, 0, cols), h);
}

#endif  // HAS_SDR
