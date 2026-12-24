#pragma once
// Tools › Hardware test: a tester goes through the board's parts one by one
// and gets one line to paste into an issue, e.g.
//   HW v2.5.2 Heltec T1: keys ok light y snd n vib - led y gps 7sat sens - fs ok batt 3912
// Only in a tester's build (-D SOLO_HWTEST), never in a release: no flash
// spent on it there. The CLI's `hwcheck` gives the same line (the parts that
// need a person from the last run here, "?" before one) -- UITask::hwtestCli().
//
// The steps, each skipped where the board has no such part:
//   keys   every button read from its pin, not through the UI's gestures: one
//          never seen pressed is "?", one already pressed when the test began
//          (wrong polarity, or stuck) is "!"; a keyboard's distinct keys counted
//   light  the backlight through its levels (an e-ink front light on / off)
//   snd    a tune on the buzzer
//   vib    the motor
//   led    each LED blinking (a blink shows whichever way round it is wired)
// then by themselves: the GPS (heard, satellites), the sensors on the bus,
// a file written, read back and removed on each filesystem, the battery (mV).
// A question is answered by any key (yes) or by waiting (no), so the test
// runs the same on a one-button board as on a keyboard.
// Included by UITask.cpp.

#ifdef SOLO_HWTEST

#include "../TextFit.h"
#include "../ui-core/HwCheck.h"

class HwTestScreen : public UIScreen {
  UITask* _task;

  enum Step : uint8_t { KEYS, LIGHT, SOUND, VIB, LED, DONE };
  static const uint32_t KEYS_IDLE_MS  = 15000;  // no new key for this long: on to the next step
  static const uint32_t KEYS_DONE_MS  = 1500;   // every key seen: on after this
  static const uint32_t SHOW_MS       = 3000;   // the part shown working
  static const uint32_t ANSWER_MS     = 6000;   // after it, the time to say yes
  static const uint32_t DEAF_MS       = 400;    // a step's first keys are the last step's
  // The buttons' state at rest read this long after the test opens, the key
  // that opened it let go by then: one pressed then is wired the wrong way
  // round or stuck. Presses count from then on.
  static const uint32_t REST_MS       = 1500;

  struct Btn { const char* name; MomentaryButton* b; bool seen; bool held; };
  Btn _btn[8];
  int _nbtn = 0;
  uint8_t _codes[32];     // the keys a keyboard sent: one bit a code
  bool _keyboard = false;

  struct Led { const char* name; int pin; uint8_t on; };
  Led _led[3];
  int _nled = 0;

  Step _step = KEYS;
  uint32_t _step_at = 0, _last_key_at = 0, _tick_at = 0;
  bool _rest_read = false;
  uint8_t _tick = 0;
  bool _front_was = false;
  // hwcheck::YES / NO / NONE (no such part), for light, snd, vib, led
  uint8_t _answer[4];
  char _line[168];   // as long as a CLI reply frame takes (MAX_FRAME_SIZE)

  void addBtn(const char* name, MomentaryButton* b) {
    if (_nbtn < (int)(sizeof(_btn) / sizeof(_btn[0]))) _btn[_nbtn++] = { name, b, false, false };
  }
  void addLed(const char* name, int pin, uint8_t on) {
    if (pin < 0) return;
#ifdef PIN_BUZZER
    if (pin == PIN_BUZZER) on = 0xFF;   // the buzzer's pin too: reported, never driven
#endif
    for (int i = 0; i < _nled; i++) if (_led[i].pin == pin) return;
    if (_nled < (int)(sizeof(_led) / sizeof(_led[0]))) _led[_nled++] = { name, pin, on };
  }

  bool hasPart(Step s) const {
    switch (s) {
      case LIGHT: return FEAT_DISPLAY_LIGHT || (_task->_display && _task->_display->hasFrontlight());
#ifdef PIN_BUZZER
      case SOUND: return true;
#endif
#ifdef PIN_VIBRATION
      case VIB:   return true;
#endif
      case LED:   return _nled > 0;
      default:    return false;
    }
  }

  void stopPart() {
    switch (_step) {
      case LIGHT:
        if (_task->_display && _task->_display->hasFrontlight()) _task->_display->setFrontlight(_front_was);
        _task->applyBrightness();
        break;
#ifdef PIN_VIBRATION
      case VIB: _task->vibration.stop(); break;
#endif
      case LED:
        for (int i = 0; i < _nled; i++)
          if (_led[i].on != 0xFF) digitalWrite(_led[i].pin, _led[i].on ? LOW : HIGH);
        _task->_hwtest_led = false;
        break;
      default: break;
    }
  }

  void startPart() {
    _tick = 0;
    _tick_at = millis();
    switch (_step) {
      case LIGHT:
        if (_task->_display) _front_was = _task->_display->frontlight();
        break;
#ifdef PIN_BUZZER
      case SOUND: _task->buzzer.playForced("hwtest:d=8,o=6,b=180:c,e,g,c7,4p,c,e,g,c7"); break;
#endif
#ifdef PIN_VIBRATION
      case VIB: _task->vibration.trigger(); break;
#endif
      case LED:
        _task->_hwtest_led = true;   // UITask's own blink keeps off it
        for (int i = 0; i < _nled; i++) if (_led[i].on != 0xFF) pinMode(_led[i].pin, OUTPUT);
        break;
      default: break;
    }
  }

  // The part working, a tick each ~half second while it is shown.
  void tickPart() {
    switch (_step) {
      case LIGHT:
        if (!_task->_display) break;
        if (FEAT_DISPLAY_LIGHT) _task->_display->setBrightness((uint8_t)(_tick % 5));
        else _task->_display->setFrontlight(_tick & 1);
        break;
      case LED:
        for (int i = 0; i < _nled; i++)
          if (_led[i].on != 0xFF) digitalWrite(_led[i].pin, (_tick & 1) ? (_led[i].on ? HIGH : LOW) : (_led[i].on ? LOW : HIGH));
        break;
      default: break;
    }
  }

  void next() {
    stopPart();
    do { _step = (Step)(_step + 1); } while (_step < DONE && !hasPart(_step));
    _step_at = millis();
    if (_step < DONE) startPart();
    else finish();
  }

  void finish() {
    char keys[48];
    keysResult(keys, sizeof(keys));
    char manual[80];
    snprintf(manual, sizeof(manual), "keys %s light %c snd %c vib %c led %c", keys,
             hwcheck::mark(_answer[0]), hwcheck::mark(_answer[1]), hwcheck::mark(_answer[2]), hwcheck::mark(_answer[3]));
    hwcheck::setManual(manual);
    _task->hwtestLine(_line, sizeof(_line));
  }

  // "ok", or the keys never seen ("Back?") and those pressed from the start
  // ("Back!"); "+kbd N" with a keyboard's distinct keys.
  void keysResult(char* out, int n) {
    int o = 0;
    out[0] = '\0';
    for (int i = 0; i < _nbtn && o < n - 1; i++) {
      if (_btn[i].held)       o += textfit::fmt(out + o, n - o, "%s%s!", o ? "," : "", _btn[i].name);
      else if (!_btn[i].seen) o += textfit::fmt(out + o, n - o, "%s%s?", o ? "," : "", _btn[i].name);
    }
    if (o == 0 && o < n) o += snprintf(out, n, _nbtn ? "ok" : "-");
    if (_keyboard && o < n) snprintf(out + o, n - o, " kbd %d", codesSeen());
  }

  int codesSeen() const {
    int c = 0;
    for (uint8_t b : _codes) for (; b; b &= b - 1) c++;
    return c;
  }

public:
  HwTestScreen(UITask* task) : _task(task) {
#if defined(PIN_USER_BTN)
    addBtn(UI_ONE_BUTTON ? TRN("Button") : TRN("Enter"), &user_btn);
#endif
#if UI_HAS_JOYSTICK
  #if !UI_FOUR_BUTTONS
    addBtn(TRN("Left"), &joystick_left);
    addBtn(TRN("Right"), &joystick_right);
  #endif
  #if UI_HAS_JOYSTICK_UPDOWN || UI_FOUR_BUTTONS
    addBtn(TRN("Up"), &joystick_up);
    addBtn(TRN("Down"), &joystick_down);
  #endif
    addBtn(TRN("Back"), &back_btn);
#elif UI_ONE_BUTTON && defined(PIN_BACK_BTN)
    addBtn(TRN("Back"), &back_btn);
#endif
#if defined(PIN_USER_BTN_ANA)
    addBtn(TRN("Analog"), &analog_btn);
#endif
#ifdef PIN_STATUS_LED
    addLed("status", PIN_STATUS_LED, LED_STATE_ON ? 1 : 0);
#endif
#ifdef P_LORA_TX_LED
    addLed("tx", P_LORA_TX_LED, 1);   // ESP32Board lights it HIGH
#endif
#ifdef LED_PIN
    addLed("led", LED_PIN, LED_STATE_ON ? 1 : 0);
#endif
  }

  void onShow() override {
#if defined(CARDPUTER_ADV) || defined(SIMPSON) || defined(ENV_USE_TCA8418)
    _keyboard = true;
#else
    _keyboard = _task->hasCardKB();
#endif
    memset(_codes, 0, sizeof(_codes));
    for (int i = 0; i < _nbtn; i++) _btn[i].seen = _btn[i].held = false;
    _rest_read = false;
    for (int i = 0; i < 4; i++) _answer[i] = hasPart((Step)(LIGHT + i)) ? hwcheck::NO : hwcheck::NONE;
    _line[0] = '\0';
    _step = KEYS;
    _step_at = _last_key_at = millis();
  }

  void poll() override {
    const uint32_t now = millis();
    if (_step == KEYS) {
      if (!_rest_read) {
        if (now - _step_at < REST_MS) return;
        for (int i = 0; i < _nbtn; i++) _btn[i].held = _btn[i].b->isPressed();
        _rest_read = true;
        _last_key_at = now;
      }
      bool all = _nbtn > 0;
      for (int i = 0; i < _nbtn; i++) {
        Btn& b = _btn[i];
        if (!b.held && !b.seen && b.b->isPressed()) { b.seen = true; _last_key_at = now; }
        all = all && (b.seen || b.held);
      }
      if ((all && !_keyboard && now - _last_key_at > KEYS_DONE_MS) || now - _last_key_at > KEYS_IDLE_MS) next();
      return;
    }
    if (_step == DONE) return;
    if (now - _step_at < SHOW_MS && now - _tick_at >= 500) { _tick++; _tick_at = now; tickPart(); }
    if (now - _step_at >= SHOW_MS + ANSWER_MS) next();
  }

  int render(DisplayDriver& display) override {
    display.setTextSize(1);
    display.setColor(UIColor::primary_txt);
    drawScreenHeader(display, TR("Hardware test"));
    const int lh = display.getLineHeight();
    int y = lh + display.sepH() + 1;
    const int w = display.width() - 2;
    const uint32_t now = millis();
    char buf[96];

    if (_step == KEYS) {
      display.setCursor(1, y);
      display.print(TR("Press each key, short"));
      y += lh;
      int o = 0;
      buf[0] = '\0';
      for (int i = 0; i < _nbtn && o < (int)sizeof(buf) - 1; i++)
        o += textfit::fmt(buf + o, sizeof(buf) - o, "%s%s%s", i ? "  " : "", i18n::tr(_btn[i].name),
                      _btn[i].held ? "!" : _btn[i].seen ? "+" : "?");
      display.setCursor(1, y);
      display.printWordWrap(buf, w);
      y = display.height() - 2 * lh;
      if (_keyboard) {
        textfit::fmt(buf, sizeof(buf), TR("Keyboard: %d keys"), codesSeen());
        display.setCursor(1, y);
        display.print(buf);
      }
      const uint32_t left = KEYS_IDLE_MS - (now - _last_key_at);
      textfit::fmt(buf, sizeof(buf), TR("Next in %lu s"), (unsigned long)((left + 999) / 1000));
      display.setCursor(1, display.height() - lh);
      display.print(buf);
      return 250;
    }

    if (_step == DONE) {
      display.setCursor(1, y);
      display.printWordWrap(_line, w);
      display.setCursor(1, display.height() - lh);
      display.print(TR("Also: CLI hwcheck"));
      return 1000;
    }

    static const char* const TITLE[] = { TRN("Brightness"), TRN("Sound"), TRN("Vibration"), TRN("LED") };
    static const char* const ASK[] = { TRN("Did the light change?"), TRN("Did you hear it?"),
                                       TRN("Did it vibrate?"), TRN("Did it blink?") };
    const int s = _step - LIGHT;
    display.setCursor(1, y);
    display.print(i18n::tr(TITLE[s]));
    y += lh;
    display.setCursor(1, y);
    display.printWordWrap(i18n::tr(ASK[s]), w);
    if (_step == LED) {
      int o = 0;
      for (int i = 0; i < _nled && o < (int)sizeof(buf) - 1; i++)
        o += textfit::fmt(buf + o, sizeof(buf) - o, "%s%s %d%s", i ? ", " : "", _led[i].name, _led[i].pin,
                      _led[i].on == 0xFF ? TR(" (the buzzer's pin)") : "");
      display.setCursor(1, display.height() - 3 * lh);
      display.print(buf);
    }
    display.setCursor(1, display.height() - 2 * lh);
    display.print(TR("Any key: yes"));
    const uint32_t gone = now - _step_at;
    const uint32_t left = SHOW_MS + ANSWER_MS > gone ? SHOW_MS + ANSWER_MS - gone : 0;
    textfit::fmt(buf, sizeof(buf), TR("No key: no (%lu s)"), (unsigned long)((left + 999) / 1000));
    display.setCursor(1, display.height() - lh);
    display.print(buf);
    return 250;
  }

  bool handleInput(char c) override {
    const uint32_t now = millis();
    if (_step == KEYS) {   // the buttons are read in poll(); a keyboard's keys counted here
      const uint8_t k = (uint8_t)c;
      if (_keyboard && _rest_read && !(_codes[k >> 3] & (1 << (k & 7)))) { _codes[k >> 3] |= (uint8_t)(1 << (k & 7)); _last_key_at = now; }
      return true;
    }
    if (now - _step_at < DEAF_MS) return true;
    if (_step == DONE) { _task->leaveTool(); return true; }
    _answer[_step - LIGHT] = hwcheck::YES;
    next();
    return true;
  }
};

#endif  // SOLO_HWTEST
