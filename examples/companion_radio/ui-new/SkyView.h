#pragma once
// What the GPS receiver sees (-D GPS_SKYVIEW), drawn by Status › Sky in two
// views swapped with Enter:
//   Sky    -- a polar plot (the rim is the horizon, the centre straight up,
//             north at the top): a filled dot is a satellite the fix uses, a
//             hollow one is tracked but unused, a single pixel is in view with
//             no signal. Beside it (under it, on a tall or square screen):
//             fix, used / in view, HDOP, PDOP and the time to first fix (or
//             how long it's been looking), and with room left a signal bar a
//             satellite under them.
//   Signal -- a bar per satellite, its height the signal (C/N0, 50 dB-Hz =
//             full), filled when used; a dotted line marks 30 dB-Hz (good).
//             The top line counts used / in view per constellation.
//
// The data is helpers/sensors/GpsSky.h, fed the board's NMEA by
// MicroNMEALocationProvider (a made-up sky in the simulator: GpsSkySim.h).
// The GPS is kept awake while the Sky tab is open (UITask's keep-awake list).

#include "../TextFit.h"
#include <math.h>
#include <helpers/sensors/GpsSky.h>
#ifdef SIM_PLATFORM
  #include <helpers/sensors/GpsSkySim.h>
#else
  #include <helpers/sensors/MicroNMEALocationProvider.h>
#endif
#include "icons.h"   // miniIconScale()
#include "InfoKit.h" // info::circle()

namespace skyview {

  // The board's location provider is a MicroNMEALocationProvider wherever
  // GPS_SKYVIEW is set (the flag's contract, as on the L2).
  inline GpsSky* sky() {
#ifdef SIM_PLATFORM
    return gpsSkySim();
#else
    LocationProvider* p = sensors.getLocationProvider();
  #ifdef SOLO_TEST_HOOKS
    p = testhooks::real(p);   // the test build's fake fix stands in front of it
  #endif
    return p ? &((MicroNMEALocationProvider*)p)->sky() : nullptr;
#endif
  }

  inline void dot(DisplayDriver& d, int x, int y) { d.fillRect(x, y, 1, 1); }

  inline int usedCount(const GpsSky& g) {
    int n = 0;
    for (int i = 0; i < g.count; i++) if (g.used(g.sats[i])) n++;
    return n;
  }

  inline void signalRows(DisplayDriver& d, GpsSky& g, int x0, int y, int x1);

  inline void renderSky(DisplayDriver& d, GpsSky& g, int top) {
    const int lh = d.getLineHeight();
    const int cw = d.getCharWidth();
    const int step = lh + 1;
    // The numbers beside the plot (a wide screen), under it a line each (a
    // tall one), or under it two to a line (a square one): whichever leaves
    // the plot largest.
    auto least = [](int a, int b) { return a < b ? a : b; };
    auto under = [&](int lines) { return least((d.width() - 1) / 2 - 1, (d.height() - top - lh - 2 - lines * step) / 2 - 1); };
    const int beside = least((d.height() - 1 - top) / 2 - 1, (d.width() - 12 * cw - 6) / 2);   // "Satel. 10/15"
    const bool stacked = under(3) > beside, pairs = stacked && under(5) < under(3);
    const int r = !stacked ? beside : under(pairs ? 3 : 5);
    const int cx = stacked ? d.width() / 2 : r + 1;
    const int cy = top + (stacked ? lh / 2 : 0) + r + 1;
    // The marks grow with the plot, so a big one (the 4.2") doesn't lose them.
    const int s = miniIconScale(d) > r / 40 ? miniIconScale(d) : r / 40;

    info::circle(d, cx, cy, r);         // the horizon
    info::circle(d, cx, cy, r / 2, 2);  // 45 degrees up, dotted
    dot(d, cx, cy);                  // straight up
    const int ny = cy - r - lh / 2 > top ? cy - r - lh / 2 : top;   // not up into the tab bar
    d.setColor(UIColor::window_bkg);   // north, on a gap in the rim
    d.fillRect(cx - cw / 2 - 1, ny, cw + 2, lh);
    d.setColor(UIColor::primary_txt);
    d.setCursor(cx - cw / 2, ny);
    d.print("N");

    for (int pass = 0; pass < 2; pass++) {   // the used ones last, on top
      for (int i = 0; i < g.count; i++) {
        const GpsSky::Sat& sat = g.sats[i];
        bool used = g.used(sat);
        if (sat.elev < 0 || sat.azim < 0 || used != (pass == 1)) continue;
        float rr = r * (90 - sat.elev) / 90.0f;
        float a = sat.azim * (float)M_PI / 180.0f;
        int x = cx + (int)lroundf(rr * sinf(a)), y = cy - (int)lroundf(rr * cosf(a));
        if (used) {
          d.fillRect(x - s, y - s, 2 * s + 1, 2 * s + 1);
        } else if (sat.snr >= 0) {
          d.setColor(UIColor::window_bkg);   // clear inside, over a ring
          d.fillRect(x - s, y - s, 2 * s + 1, 2 * s + 1);
          d.setColor(UIColor::primary_txt);
          d.drawRect(x - s, y - s, 2 * s + 1, 2 * s + 1);
        } else if (s > 1) {   // in view, no signal: a small point
          d.fillRect(x - 1, y - 1, 3, 3);
        } else {
          dot(d, x, y);
        }
      }
    }

    // The numbers, right of the plot (or under it).
    const int x0 = stacked ? 1 : 2 * r + 6;
    int y = stacked ? cy + r + lh / 2 + 2 : top;
    char buf[24];
    // The next one: on a line of its own, or a pair's second at the right edge.
    auto put = [&](const char* s, bool second) {
      if (second && pairs) y -= step;
      d.setCursor(second && pairs ? d.width() - 1 - d.getTextWidth(s) : x0, y);
      d.print(s);
      y += step;
    };
    put(g.fix_mode == 3 ? TR("3D fix") : g.hasFix() ? TR("2D fix") : TR("No fix"), false);
    if (pairs) snprintf(buf, sizeof(buf), "%d/%d", usedCount(g), g.count);   // the word doesn't fit too
    else textfit::fmt(buf, sizeof(buf), TR("Sats %d/%d"), usedCount(g), g.count);
    put(buf, true);
    if (g.hdop > 0 && g.hdop < 99) snprintf(buf, sizeof(buf), "HDOP %.1f", g.hdop);
    else snprintf(buf, sizeof(buf), "HDOP -");
    put(buf, false);
    if (g.pdop > 0 && g.pdop < 99) snprintf(buf, sizeof(buf), "PDOP %.1f", g.pdop);
    else snprintf(buf, sizeof(buf), "PDOP -");
    put(buf, true);
    if (g.ttff_ms) snprintf(buf, sizeof(buf), "TTFF %lus", (unsigned long)(g.ttff_ms / 1000));
    else if (g.start_ms) {
      const unsigned long secs = (millis() - g.start_ms) / 1000;
      if (!d.isEink())    textfit::fmt(buf, sizeof(buf), TR("Wait %lus"), secs);
      else if (secs < 60) textfit::copy(buf, sizeof(buf), TR("Wait <1m"));   // in minutes, as the panel refreshes
      else                textfit::fmt(buf, sizeof(buf), TR("Wait %lum"), secs / 60);
    }
    else buf[0] = 0;
    put(buf, false);
    // With room left (the portrait and the 4.2" e-ink) the strongest are
    // listed under the numbers as well, a bar each.
    y += lh / 2;
    if ((stacked || d.width() >= 40 * cw) && d.height() - y >= 4 * lh)
      signalRows(d, g, x0, y, d.width() - 2);
  }

  // Satellites in order: used first, then the strongest. Returns the count.
  inline int sorted(const GpsSky& g, int* idx) {
    int n = g.count;
    for (int i = 0; i < n; i++) idx[i] = i;
    auto key = [&](int i) { return (g.used(g.sats[i]) ? 100 : 0) + g.sats[i].snr; };
    for (int i = 1; i < n; i++) {   // insertion sort, <= 64
      int v = idx[i], j = i - 1;
      while (j >= 0 && key(idx[j]) < key(v)) { idx[j + 1] = idx[j]; j--; }
      idx[j + 1] = v;
    }
    return n;
  }

  // A row a satellite from x0 / y to x1, as many as fit above the bottom:
  // its system letter and number, then a bar as long as its signal (50
  // dB-Hz = full), filled when the fix uses it.
  inline void signalRows(DisplayDriver& d, GpsSky& g, int x0, int y, int x1) {
    const int lh = d.getLineHeight(), step = lh + 1;
    int idx[GpsSky::MAX_SATS];
    const int n = sorted(g, idx);
    const int bx = x0 + d.getTextWidth("G000") + 4, bw = x1 - bx, bh = lh - 6;
    char buf[8];
    for (int k = 0; k < n && y + lh <= d.height(); k++, y += step) {
      const GpsSky::Sat& sat = g.sats[idx[k]];
      snprintf(buf, sizeof(buf), "%c%d", GpsSky::sysLetter(sat.sys), sat.prn);
      d.setCursor(x0, y); d.print(buf);
      const int by = y + 3, snr = sat.snr > 50 ? 50 : sat.snr;
      const int len = snr <= 0 ? 0 : (bw * snr / 50 > 2 ? bw * snr / 50 : 2);
      if (!len)              dot(d, bx, by + bh / 2);
      else if (g.used(sat))  d.fillRect(bx, by, len, bh);
      else                   d.drawRect(bx, by, len, bh);
    }
  }

  inline void renderSignal(DisplayDriver& d, GpsSky& g, int top) {
    const int lh = d.getLineHeight();
    const int W = d.width();

    // Used / in view per constellation, the ones with any in view.
    char line[40];
    int o = 0;
    for (uint8_t sys = 0; sys < GpsSky::SYS_COUNT && o < (int)sizeof(line) - 8; sys++) {
      int seen = 0, used = 0;
      for (int i = 0; i < g.count; i++) {
        if (g.sats[i].sys != sys) continue;
        seen++;
        if (g.used(g.sats[i])) used++;
      }
      if (seen) o += snprintf(line + o, sizeof(line) - o, "%s%c%d/%d", o ? " " : "", GpsSky::sysLetter(sys), used, seen);
    }
    d.drawTextEllipsized(0, top, W, o ? line : TR("None in view"));

    // Used first, then the strongest.
    int idx[GpsSky::MAX_SATS];
    int n = sorted(g, idx);
    int fit = (W + 1) / 3;   // bars at least 2 px wide, 1 px apart
    if (n > fit) n = fit;
    if (!n) return;
    int bw = (W + 1) / n - 1;
    const int cap = W >= 40 * d.getCharWidth() ? W / 16 : 8;   // wider on the 4.2"
    if (bw > cap) bw = cap;

    const int y0 = top + lh + 3, y1 = d.height() - 1, H = y1 - y0;
    for (int x = 0; x < W; x += 3) dot(d, x, y1 - H * 30 / 50);   // 30 dB-Hz
    for (int k = 0; k < n; k++) {
      const GpsSky::Sat& sat = g.sats[idx[k]];
      int x = k * (bw + 1);
      int snr = sat.snr > 50 ? 50 : sat.snr;
      int h = snr < 0 ? 1 : (H * snr / 50 > 2 ? H * snr / 50 : 2);
      if (g.used(sat) || h <= 2) d.fillRect(x, y1 - h + 1, bw, h);
      else {
        d.setColor(UIColor::window_bkg);   // over the dotted line
        d.fillRect(x, y1 - h + 1, bw, h);
        d.setColor(UIColor::primary_txt);
        d.drawRect(x, y1 - h + 1, bw, h);
      }
    }
  }

  // The sky (or, with `signal`, the bars) under `top`, or why there's none.
  // Returns the ms until the next redraw.
  inline int render(DisplayDriver& d, int top, bool signal, bool gps_on) {
    const int cx = d.width() / 2, lh = d.getLineHeight();
    GpsSky* g = sky();
    if (!g) {
      d.drawTextCentered(cx, top + lh, TR("No GPS data"));
      return 1000;
    }
    g->expire();
    if (!g->sentences || millis() - g->last_ms > 5000) {
      d.drawTextCentered(cx, top + lh, gps_on ? TR("Waiting for GPS") : TR("GPS is off"));
      if (!gps_on) { d.drawTextCentered(cx, top + 2 * lh + 2, TR("Enter on GPS tab")); return 1000; }
      return drawLoadingDots(d, cx, top + 3 * lh + 4);
    }
    if (signal) renderSignal(d, *g, top);
    else renderSky(d, *g, top);
    return d.isEink() ? 15000 : 1000;   // the sky shifts slowly; each e-ink redraw is a refresh
  }

}  // namespace skyview
