#pragma once
#include <stdint.h>

// A phone's power button: a short press turns the screen off (and locks it)
// or on, held for a second it is MENU, held on it is OFF. What a hold brings,
// SOS or the power menu, is the screen's business (ui-lvgl/PowerMenu.h).
//
// The press that started the device isn't one of these: nothing counts until
// the button has been up once.
class PowerButton {
public:
  enum Event : uint8_t { NONE, PRESS /* down just now */, SHORT /* let go, no hold */, MENU, OFF };
  static const uint32_t MENU_MS = 1000;
  static const uint32_t OFF_MS = 5000;

  // `down` as read now; at most one event a call.
  Event update(bool down, uint32_t now) {
    if (down != _raw) { _raw = down; _raw_ms = now; }
    if (_raw != _down && now - _raw_ms >= DEBOUNCE_MS) {
      _down = _raw;
      if (_down) {
        if (!_armed) return NONE;
        _since = _raw_ms;
        _said = PRESS;
        return PRESS;
      }
      const bool was_short = _armed && _said == PRESS;
      _armed = true;
      _said = NONE;
      return was_short ? SHORT : NONE;
    }
    if (!_down && !_armed && now - _raw_ms >= DEBOUNCE_MS) _armed = true;
    if (!_down || !_armed) return NONE;
    if (_said == PRESS && now - _since >= MENU_MS) return _said = MENU;
    if (_said == MENU && now - _since >= OFF_MS) return _said = OFF;
    return NONE;
  }

  // How long the loop may sleep, `most` ms: while the button has just moved, no
  // longer than till it counts. With the screen off the loop looks four times a
  // second, and a quick press would be over by the next look.
  uint32_t nap(uint32_t now, uint32_t most) const {
    if (_raw == _down) return most;
    const uint32_t t = now - _raw_ms, left = t >= DEBOUNCE_MS ? 1 : DEBOUNCE_MS - t;
    return left < most ? left : most;
  }

  bool held() const { return _down && _armed; }
  uint32_t heldMs(uint32_t now) const { return held() ? now - _since : 0; }
  // How far a hold past the menu is on its way to OFF, 0-100.
  int offPercent(uint32_t now) const {
    if (!held() || now - _since < MENU_MS) return 0;
    const uint32_t t = now - _since - MENU_MS, all = OFF_MS - MENU_MS;
    return t >= all ? 100 : (int)(t * 100 / all);
  }

private:
  static const uint32_t DEBOUNCE_MS = 30;
  bool _raw = false, _down = false, _armed = false;
  Event _said = NONE;        // the last thing this press has said
  uint32_t _raw_ms = 0, _since = 0;
};
