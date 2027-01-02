#pragma once
// A phone's power button (-D UI_POWER_BUTTON, ui-core/PowerButton.h): a short
// press turns the screen off and locks it, or on. Held, it calls SOS, with
// nothing else to press: a bar fills, and the countdown starts, which any button
// ends. Held together with back it brings the menu below: switch off, restart,
// SOS; held on, the device goes off. With SOS off (or sent to nobody) the menu
// comes without back. All of it over whatever is there, the lock screen and a
// PIN too. Back and a short press: a screenshot.
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp after SosScreen.h.

#if UI_POWER_BUTTON || defined(SIM_PLATFORM)

#include "../ui-core/PowerButton.h"

namespace powermenu {
static const uint32_t MENU_MS = 15000;   // stays this long untouched
static PowerButton s_button;
static const uint32_t SOS_MS = 3000;     // held this long, alone: SOS
static bool s_return = false;            // Return is down and its own thing to come (KeyNav.h); taken here, nothing does
static bool s_return_down = false;       // Return is down, whatever for
static bool s_for_sos = false;           // s_menu is the bar on its way to SOS
static lv_obj_t* s_menu = nullptr;
static lv_obj_t* s_bar = nullptr;
enum Tile : uint8_t { T_OFF, T_RESTART, T_SOS, T_CANCEL };

#if UI_POWER_BUTTON
static bool down() { return board.readPowerButton(); }
#else
static bool s_sim_down = false;
static bool down() { return s_sim_down; }
#endif
}  // namespace powermenu
#ifdef SIM_PLATFORM
extern "C" EMSCRIPTEN_KEEPALIVE void sim_power_button(int down) { powermenu::s_sim_down = down != 0; }
#endif

static void onPowerTile(lv_event_t* e) { s_ui->powerMenuPick((int)(uintptr_t)lv_event_get_user_data(e)); }

static void powerTile(lv_obj_t* row, const char* icon, const char* text, uint32_t bg, uint32_t col, powermenu::Tile t) {
  lv_obj_t* cell = lv_obj_create(row);
  lv_obj_remove_style_all(cell);
  lv_obj_set_size(cell, 92, LV_SIZE_CONTENT);
  lv_obj_set_scrollable(cell, false);
  lv_obj_add_event_cb(cell, onPowerTile, LV_EVENT_CLICKED, (void*)(uintptr_t)t);   // its name too, not just the circle
  lv_obj_set_flex_flow(cell, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(cell, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(cell, 8, 0);
  lv_obj_t* b = lv_obj_create(cell);
  lv_obj_remove_style_all(b);
  lv_obj_set_clickable(b, false);
  lv_obj_set_size(b, 64, 64);
  lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(b, lv_color_hex(bg), 0);
  lv_obj_center(label(b, icon, THEME_FONT_TITLE, col));
  lv_obj_t* l = label(cell, text, THEME_FONT_BODY, 0xFFFFFF);   // on the dimmed screen, in either theme
  lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
  lv_obj_set_width(l, LV_PCT(100));
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
}

bool UITask::powerMenuOpen() const { return powermenu::s_menu != nullptr; }

void UITask::powerMenuClose() {
  using namespace powermenu;
  if (s_menu) lvport::deleteLater(s_menu);   // may be closing from its own button
  s_menu = s_bar = nullptr;
  s_for_sos = false;
}

// The hold on its way: to SOS, or in the menu to switching off.
static void powerBar(lv_obj_t* parent, const char* text, const char* note = nullptr) {
  using namespace powermenu;
  lv_obj_t* foot = lv_obj_create(parent);
  lv_obj_remove_style_all(foot);
  lv_obj_set_size(foot, 220, LV_SIZE_CONTENT);
  lv_obj_set_clickable(foot, false);
  lv_obj_set_flex_flow(foot, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(foot, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(foot, 8, 0);
  label(foot, text, THEME_FONT_SMALL, 0xBBBBBB);
  s_bar = lv_bar_create(foot);
  lv_obj_set_size(s_bar, LV_PCT(100), 6);
  lv_obj_set_style_bg_color(s_bar, lv_color_hex(0x444444), 0);
  lv_obj_set_style_bg_opa(s_bar, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(s_bar, lv_color_hex(theme::FAIL), LV_PART_INDICATOR);
  if (note) lv_obj_set_style_margin_top(label(foot, note, THEME_FONT_SMALL, 0xBBBBBB), 14, 0);
}

// The button held alone: let go now, nothing has happened.
void UITask::powerSos() {
  using namespace powermenu;
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  if (_asleep) wake();
  lv_display_trigger_activity(NULL);
  s_menu = dimOverlay(lv_layer_top());
  s_for_sos = true;
  lv_obj_set_style_bg_opa(s_menu, LV_OPA_COVER, 0);   // what is under it ran into the texts
  lv_obj_set_flex_flow(s_menu, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(s_menu, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(s_menu, 18, 0);
  label(s_menu, "SOS", THEME_FONT_LARGE, theme::FAIL);
  powerBar(s_menu, TR("Keep holding to send SOS"), TR("To switch off, press back too"));
}

void UITask::powerMenu() {
  using namespace powermenu;
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  if (s_menu) return;
  if (_asleep) wake();
  lv_display_trigger_activity(NULL);
  flashlightClose();
  quickPanelClose(false);
  s_menu = dimOverlay(lv_layer_top());
  lv_obj_set_style_bg_opa(s_menu, LV_OPA_COVER, 0);   // what is under it ran into the texts
  lv_obj_add_event_cb(s_menu, onPowerTile, LV_EVENT_CLICKED, (void*)(uintptr_t)T_CANCEL);   // beside the buttons
  lv_obj_set_flex_flow(s_menu, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(s_menu, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(s_menu, 22, 0);
  const bool sos = (_prefs && _prefs->sos_enabled) || !_core->sos.idle();
  if (keysUi()) {
    lv_obj_t* bar = buttonBar(s_menu);
    lv_obj_set_width(bar, 220);
    barButton(bar, LV_SYMBOL_POWER, onPowerTile, T_OFF, false, TR("Power off"));
    barButton(bar, LV_SYMBOL_REFRESH, onPowerTile, T_RESTART, false, TR("Restart"));
    if (sos) barButton(bar, LV_SYMBOL_WARNING, onPowerTile, T_SOS, false, "SOS");
  } else {
    lv_obj_t* row = lv_obj_create(s_menu);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_clickable(row, false);
    lv_obj_set_scrollable(row, false);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_column(row, 10, 0);
    powerTile(row, LV_SYMBOL_POWER, TR("Power off"), theme::FAIL, 0xFFFFFF, T_OFF);
    powerTile(row, LV_SYMBOL_REFRESH, TR("Restart"), theme::SURFACE_2, theme::TEXT, T_RESTART);
    if (sos) powerTile(row, LV_SYMBOL_WARNING, "SOS", theme::SURFACE_2, theme::FAIL, T_SOS);
  }

  if (_prefs && _prefs->sos_enabled && !SosEngine::hasTargets(_prefs)) label(s_menu, TR("SOS has nobody to go to yet"), THEME_FONT_BODY, 0xFFFFFF);   // why it isn't SOS that came
  powerBar(s_menu, TR("Keep holding to switch off"));   // the hold that brought it, going on
}

void UITask::powerMenuPick(int tile) {
  using namespace powermenu;
  powerMenuClose();
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  switch (tile) {
    case T_OFF:     shutdown(false); break;
    case T_RESTART: shutdown(true); break;
    case T_SOS:
      if (!SosEngine::hasTargets(_prefs) && !locked()) showSos();   // to choose them
      else sosSheet();
      break;
  }
}

void UITask::pollPowerButton() {
  using namespace powermenu;
  static bool used = false;   // this press did something as it went down: letting go does nothing more
  static bool both = false;   // Return was down with it
  static bool to_off = false; // held on, it switches off
  const uint32_t now = millis();
  const PowerButton::Event ev = s_button.update(down(), now);
  if (ev == PowerButton::PRESS) both = to_off = false;
  if (s_button.held() && s_return_down) {
    both = true;
    s_return = false;         // neither Back nor Home
    if (s_for_sos) { powerMenuClose(); powerMenu(); to_off = true; }
  }
  switch (ev) {
    case PowerButton::PRESS:
      used = true;
      userInput();
      if (_core->clock.isRinging()) ringKey();
      else if (_asleep) wake();
      else used = false;
      break;
    case PowerButton::SHORT:
      if (used) break;
      if (both) {
#if FEAT_KID_MODE
        if (!kidModeActive()) takeScreenshot();
#else
        takeScreenshot();
#endif
      }
      else if (powerMenuOpen()) powerMenuClose();
      else if (sosViewOpen()) sosButton();
      else {
        sleep();
        lockScreen();   // whatever Lock screen says: that's what the button is for
      }
      break;
    case PowerButton::MENU:
#if FEAT_KID_MODE
      if (kidModeActive()) break;
#endif
      if (both || powerMenuOpen() || (_core->sos.idle() && !(_prefs && _prefs->sos_enabled && SosEngine::hasTargets(_prefs)))) { powerMenu(); to_off = true; }
      else if (!_core->sos.idle() && !_core->sos.trial()) sosOpen();   // back to it
      else powerSos();
      playMelody(soundctl::MEL_TICK);   // felt
      break;
    case PowerButton::OFF:
#if FEAT_KID_MODE
      if (kidModeActive()) break;
#endif
      if (to_off) shutdown(false);
      break;
    default: break;
  }
  if (!s_menu) return;
  if (s_for_sos) {
    const uint32_t ms = s_button.heldMs(now);
    if (!ms) powerMenuClose();
    else if (ms >= SOS_MS) { powerMenuClose(); sosStart(); }
    else lv_bar_set_value(s_bar, (int)((ms - PowerButton::MENU_MS) * 100 / (SOS_MS - PowerButton::MENU_MS)), LV_ANIM_OFF);
    return;
  }
  lv_bar_set_value(s_bar, s_button.offPercent(now), LV_ANIM_OFF);
  lv_obj_set_hidden(lv_obj_get_parent(s_bar), !s_button.held());
  if (lv_display_get_inactive_time(NULL) > MENU_MS) powerMenuClose();
}
uint32_t UITask::powerButtonNap(uint32_t ms) const { return powermenu::s_button.nap(millis(), ms); }
#else

void UITask::pollPowerButton() {}
uint32_t UITask::powerButtonNap(uint32_t ms) const { return ms; }
bool UITask::powerMenuOpen() const { return false; }
void UITask::powerMenuClose() {}
#endif
