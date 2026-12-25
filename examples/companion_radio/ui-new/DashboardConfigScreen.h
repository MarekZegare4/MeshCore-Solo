#pragma once
// Configures which data fields appear on the clock home page.
// Included by UITask.cpp after BotScreen.h.

// The fields and their names: ui-core/Telemetry.h.

class DashboardConfigScreen : public UIScreen {
  UITask*    _task;
  NodePrefs* _prefs;

  static const int FIELD_SLOTS = 3;

  int  _sel;
  bool _dirty;

  void cycle(int slot, int dir) {
    uint8_t& f = _prefs->dashboard_fields[slot];
    f = (uint8_t)((f + telemetry::COUNT + dir) % telemetry::COUNT);
    _dirty = true;
  }

public:
  DashboardConfigScreen(UITask* task, NodePrefs* prefs) : _task(task), _prefs(prefs) {}

  void onShow() override { _sel = 0; _dirty = false; }

  int render(DisplayDriver& display) override {
    display.setTextSize(1);
    display.setColor(UIColor::primary_txt);
    int item_h  = display.lineStep();
    int start_y = display.listStart();
    int next    = 500;

    drawScreenHeader(display, TR("Clock fields"));

    static const char* labels[] = { TRN("Field 1"), TRN("Field 2"), TRN("Field 3") };
    for (int i = 0; i < FIELD_SLOTS; i++) {
      int y = start_y + i * item_h;
      bool sel = (i == _sel);
      display.drawSelectionRow(0, y - 1, display.width(), item_h, sel);
      uint8_t f = _prefs->dashboard_fields[i];
      const int q = info::valueRow(display, y, i18n::tr(labels[i]),
                                   i18n::tr(telemetry::COMPACT[f < telemetry::COUNT ? f : uint8_t(telemetry::NONE)]), sel, 0);
      if (q > 0 && q < next) next = q;
      display.setColor(UIColor::primary_txt);
    }
    return next;
  }

  bool handleInput(char c) override {
    if (c == KEY_CANCEL) {
      _task->savePrefsIfDirty(_dirty);
      _task->gotoHomeScreen();
      return true;
    }
    if (c == KEY_UP)   { _sel = (_sel > 0) ? _sel - 1 : FIELD_SLOTS - 1; return true; }
    if (c == KEY_DOWN) { _sel = (_sel < FIELD_SLOTS - 1) ? _sel + 1 : 0; return true; }
    if (keyIsPrev(c))  { cycle(_sel, -1); return true; }
    if (keyIsNext(c))  { cycle(_sel,  1); return true; }
    if (c == KEY_ENTER)                   { cycle(_sel,  1); return true; }
    return false;
  }
};

