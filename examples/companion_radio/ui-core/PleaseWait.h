#pragma once
// "Please wait" and a bar while a long job holds the loop (../LongTask.h),
// drawn straight to the display: the UI doesn't run meanwhile. main.cpp hooks
// it in for setup(), ui-new's UITask for the rest (ui-lvgl has a popup of its own).
//
// Shown once a job with a count has run 1 s (a short one never flickers),
// one without a count at once (a single call that can't be counted: a factory
// reset's erase); redrawn at most every 250 ms. An e-ink is drawn once,
// without the bar: a refresh takes longer than the steps.
// After the job, redrawn() is true once: the screen is the UI's to draw again.

#include <Arduino.h>
#include <helpers/ui/DisplayDriver.h>
#include <helpers/Watchdog.h>
#include "../LongTask.h"

namespace pleasewait {

struct State {
  DisplayDriver* disp = nullptr;
  const char* (*text)() = nullptr;   // the words, if not "Please wait" (the UI's translation)
  uint32_t from = 0, drawn = 0;
  bool shown = false, dirty = false;
};
inline State& state() { static State s; return s; }

inline void draw(DisplayDriver& d, const char* text, uint32_t done, uint32_t total) {
  d.startFrame();
  d.setTextSize(d.width() >= 240 ? 2 : 1);
  d.setColor(UIColor::primary_txt);
  const int lh = d.getLineHeight(), w = d.width(), h = d.height();
  const bool bar = total && !d.isEink();
  const int y = h / 2 - (bar ? lh : lh / 2);
  d.drawTextCentered(w / 2, y, text);
  if (bar) {
    const int bw = w * 3 / 5, bh = lh / 2 < 4 ? 4 : lh / 2, bx = (w - bw) / 2, by = y + lh + lh / 2;
    d.drawRect(bx, by, bw, bh);
    const uint32_t part = done > total ? total : done;
    if (bw > 2) d.fillRect(bx + 1, by + 1, (int)((bw - 2) * (uint64_t)part / total), bh - 2);
  }
  d.endFrame();
  d.setTextSize(1);
}

// The longtask hook.
inline void report(longtask::Event e, uint32_t done, uint32_t total) {
  watchdog::feed();
  State& s = state();
  if (!s.disp) return;
  const uint32_t now = millis();
  if (e == longtask::END) {
    if (s.shown) s.dirty = true;
    s.shown = false;
    return;
  }
  if (e == longtask::START) {
    s.from = now ? now : 1;
    s.shown = false;
    if (total) return;   // counted: wait for the steps
  } else if (now - s.from < 1000) {
    return;
  }
  if (s.shown && (s.disp->isEink() || (now - s.drawn < 250 && done < total))) return;
  s.shown = true;
  s.drawn = now;
  draw(*s.disp, s.text ? s.text() : "Please wait", done, total);
}

// True once after a job that was shown: draw the screen again.
inline bool redrawn() {
  State& s = state();
  const bool d = s.dirty;
  s.dirty = false;
  return d;
}

}  // namespace pleasewait
