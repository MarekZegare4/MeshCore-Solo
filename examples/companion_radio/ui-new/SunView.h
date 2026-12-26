#pragma once
// The sun's day drawn (Clock tools > Daylight): its way across the sky over
// the 24 hours, the horizon, where it stands now, and the day's times as rows.
// The numbers are ui-core/SunMath.h's.

#include <helpers/ui/DisplayDriver.h>
#include "InfoKit.h"
#include "../ui-core/SunMath.h"

namespace sunview {

using sunmath::Day;

static const int ROWS = 6;
inline int rowsH(DisplayDriver& d) { return ROWS * d.lineStep(); }
inline bool roomForBoth(DisplayDriver& d, int h) { return h >= rowsH(d) + 5 * d.getLineHeight(); }

// "7h47m"
inline void span(char* b, size_t n, int min) { textfit::fmt(b, n, TR("%dh%02dm"), min / 60, min % 60); }

// Up, or (hollow) under the horizon.
inline int discR(DisplayDriver& d) { return 3 * miniIconScale(d) * (MINI_ICONS_LARGE ? 2 : 1); }
inline void disc(DisplayDriver& d, int cx, int cy, bool up) {
  const int r = discR(d), s = r / 3;
  d.setColor(UIColor::window_bkg);   // clear of the line
  for (int y = -r - s; y <= r + s; y++) {
    const int w = (int)sqrtf((float)((r + s) * (r + s) - y * y));
    d.fillRect(cx - w, cy + y, 2 * w + 1, 1);
  }
  d.setColor(UIColor::primary_txt);
  if (!up) { info::circle(d, cx, cy, r); return; }
  for (int y = -r; y <= r; y++) {
    const int w = (int)(sqrtf((float)(r * r - y * y)) + 0.5f);
    d.fillRect(cx - w, cy + y, 2 * w + 1, 1);
  }
}

// The curve in x, y, w, h; `now` in minutes, -1 for another day. The part of
// the day that has been is filled darker. `times`: a line under it with
// sunrise, the day's length and sunset.
inline void sky(DisplayDriver& d, int x, int y, int w, int h, const Day& s, float now, bool h12, bool times) {
  const int lh = d.getLineHeight(), t = d.sepH();
  if (times) h -= lh + 1;
  const sunmath::Curve c(s);
  const int hy = y + (int)(c.horizon * (h - t));
  int py = -1, sx = 0, sy = 0;
  for (int i = 0; i < w; i++) {
    const float m = (i + 0.5f) * 1440 / w;
    const int cy = y + (int)(c.y(m) * (h - t) + 0.5f);
    const bool up = cy < hy;
    if (up) {   // the day under it
      const int level = now >= 0 && m > now ? 2 : 7;
      for (int yy = cy + t; yy < hy; yy++) if (info::bayer(x + i, yy, level)) d.fillRect(x + i, yy, 1, 1);
    }
    if (up || (i / t) % 4 < 2) {   // joined to the column before
      const int from = py < 0 || !up ? cy : py < cy ? py : cy, to = py < 0 || !up ? cy : py < cy ? cy : py;
      d.fillRect(x + i, from, 1, to - from + t);
    }
    py = cy;
    if (now >= 0 && m <= now + 720.0f / w) { sx = x + i; sy = cy; }
  }
  d.fillRect(x, hy, w, t);
  for (int k = 1; k < 4; k++) d.fillRect(x + k * w / 4 - t / 2, hy - t, t, 3 * t);   // 6, 12, 18 h
  if (now >= 0) {   // whole, and off the line of times
    const int r = discR(d);
    const bool up = sy < hy;
    sx = sx < x + r ? x + r : sx > x + w - 1 - r ? x + w - 1 - r : sx;
    sy = sy < y + r ? y + r : sy > y + h - 1 - r - r / 3 ? y + h - 1 - r - r / 3 : sy;
    disc(d, sx, sy, up);
  }
  if (!times) return;
  const int ty = y + h + 1;
  char b[24];
  if (s.kind != Day::NORMAL) {
    d.drawTextCentered(x + w / 2, ty, s.kind == Day::ALWAYS_UP ? TR("The sun doesn't set") : TR("The sun doesn't rise"));
    return;
  }
  const int iw = ICON_ARROW_N.w * miniIconScale(d) + 1;
  sunmath::clock(b, sizeof(b), s.rise, h12);
  miniIconDraw(d, x, ty, ICON_ARROW_N);
  d.setCursor(x + iw, ty);
  d.print(b);
  sunmath::clock(b, sizeof(b), s.set, h12);
  d.drawTextRightAlign(x + w - 1, ty, b);
  miniIconDraw(d, x + w - 1 - d.getTextWidth(b) - iw, ty, ICON_ARROW_S);
  span(b, sizeof(b), s.length());
  d.drawTextCentered(x + w / 2, ty, b);
}

// First light, sunrise, the sun at its highest, sunset, last light, the length
// of the day and what it gained since `before`. Not `all`: without the two
// sky() tells.
inline void rows(DisplayDriver& d, int y, const Day& s, const Day& before, bool h12, bool all) {
  char b[24], len[12];
  auto row = [&](const char* label, bool there, float at) {
    if (there) sunmath::clock(b, sizeof(b), at, h12);
    else snprintf(b, sizeof(b), "--");
    info::valueRow(d, y, label, b, false, 0, 1);
    y += d.lineStep();
  };
  const bool n = s.kind == Day::NORMAL;
  row(TR("First light"), s.twilight, s.dawn);
  if (all) row(TR("Sunrise"), n, s.rise);
  sunmath::clock(len, sizeof(len), s.noon, h12);
  snprintf(b, sizeof(b), "%s %.0f%s", len, s.elevation(s.noon), L1_TELEMETRY.deg);
  info::valueRow(d, y, TR("Highest"), b, false, 0, 1);
  y += d.lineStep();
  if (all) row(TR("Sunset"), n, s.set);
  row(TR("Last light"), s.twilight, s.dusk);
  span(len, sizeof(len), s.length());
  textfit::fmt(b, sizeof(b), "%s (%+d)", len, s.length() - before.length());
  info::valueRow(d, y, TR("Day"), b, false, 0, 1);
}

}  // namespace sunview
