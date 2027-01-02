#pragma once
// Tools › Compass: which way you're heading and, with somewhere to go, where it
// lies -- the state ui-core/CompassView.h works out (the compass's heading on a
// board with one calibrated, else the course walked; the goal: the next bend
// of a route followed or of Track back, else the Locator target), drawn two
// ways by the screen's height:
//
//  - a tape (OLED 128x64, e-ink 250x122, narrow portrait screens): the heading
//    in an inverted box over a tape that slides under it, ticks every 10
//    degrees, N/E/S/W (and on a wide one the 30s); the goal a flag over the
//    tape at its bearing, or at the edge it lies past; underneath, the turn to
//    it and how far.
//  - a dial (400x240 and up: Sharp, the big e-inks): the rose turns so the
//    heading is up under a fixed mark, N on an inverted disc, the goal a
//    diamond on the ring; beside it the degrees large, the cardinal, the turn,
//    the distance and where the heading comes from.
//
// A circular dial on 64 rows leaves a few-pixel needle; a tape there reads
// better. On a board with a magnetometer (HAS_COMPASS) Enter calibrates it
// (CompassCalView.h).

#include "../TextFit.h"
#include "../GeoUtils.h"
#include "../ui-core/CompassView.h"
#include "GfxUtils.h"
#include "InfoKit.h"   // info::lettering(): the big degrees in the clock's lettering
#include "icons.h"     // miniIconScale(), fillTriangleRows(), drawOwnMarker()
#if HAS_COMPASS
  #include "CompassCalView.h"
#endif

class CompassScreen : public UIScreen {
  UITask* _task;
#if HAS_COMPASS
  CompassCalView _cal;
  bool _calibrating = false;
  static void savePrefs() { the_mesh.savePrefs(); }
  Compass& compass() { return _task->core().compass; }
#endif

  // The dial where there's room for it beside its readout.
  static bool dial(DisplayDriver& d) { return d.width() >= 300 && d.height() >= 200; }

  static const char* cardinalLetter(int deg) {
    switch (deg) { case 0: return "N"; case 90: return "E"; case 180: return "S"; case 270: return "W"; }
    return "";
  }

  static void fillDisc(DisplayDriver& d, int cx, int cy, int r) {
    for (int dy = -r; dy <= r; dy++) {
      const int half = (int)sqrtf((float)(r * r - dy * dy));
      d.fillRect(cx - half, cy + dy, 2 * half + 1, 1);
    }
  }
  // A line `t` px thick: Bresenham with a t x t brush.
  static void thickLine(DisplayDriver& d, float fx0, float fy0, float fx1, float fy1, int t) {
    int x0 = (int)lroundf(fx0), y0 = (int)lroundf(fy0);
    const int x1 = (int)lroundf(fx1), y1 = (int)lroundf(fy1);
    const int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1, dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
      d.fillRect(x0 - t / 2, y0 - t / 2, t, t);
      if (x0 == x1 && y0 == y1) break;
      const int e2 = 2 * err;
      if (e2 >= dy) { err += dy; x0 += sx; }
      if (e2 <= dx) { err += dx; y0 += sy; }
    }
  }

  // The turn to the goal as an arrow `h` px tall at x, y (its top left): bent
  // right or left, straight up when it's ahead. Its width back.
  static int turnArrow(DisplayDriver& d, int x, int y, int h, int turn) {
    const int t = d.sepH() > 1 ? 2 : 1;
    const int head = h / 3 > 2 ? h / 3 : 2;
    if (turn > -compassview::AHEAD_DEG && turn < compassview::AHEAD_DEG) {
      const int w = 2 * head + 1, cx = x + head;
      d.fillRect(cx - t / 2, y + head, t, h - head);
      fillTriangleRows(d, cx - head, y + head + 0.5f, cx + head + 1, y + head + 0.5f, cx + 0.5f, y);
      return w;
    }
    const bool right = turn > 0;
    const int w = h;
    const int stem_x = right ? x + 1 : x + w - 1 - t;
    const int bar_y = y + head;
    d.fillRect(stem_x, bar_y, t, h - head);   // up from the bottom
    if (right) {
      d.fillRect(stem_x, bar_y, w - head - (stem_x - x), t);   // then across
      fillTriangleRows(d, x + w - head, bar_y - head + 0.5f, x + w - head, bar_y + head + t - 0.5f, x + w, bar_y + t / 2.0f);
    } else {
      d.fillRect(x + head, bar_y, stem_x - x - head + t, t);
      fillTriangleRows(d, x + head, bar_y - head + 0.5f, x + head, bar_y + head + t - 0.5f, x, bar_y + t / 2.0f);
    }
    return w;
  }

  // Text centred on cx, wrapped at spaces to `max_w`, its lines centred
  // round mid. At most 4 lines.
  static void wrapCentered(DisplayDriver& d, int cx, int mid, int max_w, const char* text) {
    char lines[4][40];
    int n = 0;
    const char* p = text;
    while (*p && n < 4) {
      char line[40] = "";
      const char* q = p;
      while (*q) {
        const char* w = q;
        while (*w && *w != ' ') w++;
        char trial[40];
        textfit::fmt(trial, sizeof(trial), "%s%s%.*s", line, line[0] ? " " : "", (int)(w - q), q);
        if (line[0] && d.getTextWidth(trial) > max_w) break;
        textfit::copy(line, sizeof(line), trial);
        q = *w ? w + 1 : w;
      }
      textfit::copy(lines[n], sizeof(lines[0]), line); n++;
      p = q;
    }
    const int ch = d.getLineHeight();
    int y = mid - n * ch / 2;
    for (int i = 0; i < n; i++, y += ch) d.drawTextCentered(cx, y, lines[i]);
  }

  // Why there's no heading, centred round mid in `max_w`.
  void drawNoHeading(DisplayDriver& d, const compassview::State& st, int cx, int mid, int max_w) {
    char t[64];
    const char* more = _task->kidModeActive() ? ""
                     : st.status == compassview::NOT_CALIBRATED ? TR(": Enter to calibrate")
                     : st.status == compassview::GPS_OFF        ? TR(", turn it on in Status > GPS") : "";
    textfit::fmt(t, sizeof(t), "%s%s", compassview::statusText(st.status), more);
    wrapCentered(d, cx, mid, max_w, t);
  }

  // "Target 84° E 1.2 km": where the goal lies with no heading to turn from.
  void goalLine(char* out, size_t n, const compassview::State& st) const {
    char dist[12];
    geo::fmtDist(dist, sizeof(dist), st.goal_km, _task->useImperial(), true);
    textfit::fmt(out, n, TR("Target %d\xC2\xB0 %s %s"), st.goal_deg, geo::bearingCardinal(st.goal_deg), dist);
  }

  // ── tape ────────────────────────────────────────────────────────────────────
  void renderTape(DisplayDriver& d, const compassview::State& st) {
    const int W = d.width(), cx = W / 2;
    const int ch = d.getLineHeight(), cw = d.getCharWidth();
    const int s = miniIconScale(d), sh = d.sepH();
    const int top = d.listStart();
    const bool roomy = d.height() >= 100;           // e-ink 250x122 and up: a rule over the bottom row
    const int bottom_y = d.height() - ch - (roomy ? 2 : 0);
    if (roomy) d.fillRect(0, bottom_y - 2 - sh, W, sh);

    // The bottom row: the turn and how far, else where the heading comes from.
    if (st.status == compassview::OK) {
      if (st.goal) {
        char t[24], dist[12];
        compassview::turnText(t, sizeof(t), st);
        geo::fmtDist(dist, sizeof(dist), st.goal_km, _task->useImperial(), true);
        const int aw = turnArrow(d, 1, bottom_y, ch - 1, st.turn);
        d.setCursor(1 + aw + cw / 2, bottom_y);
        d.print(t);
        d.drawTextRightAlign(W - 1, bottom_y, dist);
      } else {
        d.setCursor(1, bottom_y);
        d.print(compassview::sourceText(st));
      }
    } else if (st.goal) {
      char g[32];
      goalLine(g, sizeof(g), st);
      d.drawTextCentered(cx, bottom_y, g);
    }
    if (st.status != compassview::OK) {
      drawNoHeading(d, st, cx, (top + bottom_y) / 2, W - 4);
      return;
    }

    // The heading box: "044" inverted, the cardinal beside it.
    char deg[8];
    snprintf(deg, sizeof(deg), "%03d", st.heading);
    d.setTextSize(2);
    const int bw = d.getTextWidth(deg), bh = d.getLineHeight();
    d.setTextSize(1);
    const int pad = 2 * s;
    const int box_w = bw + 2 * pad, box_h = bh + pad;
    const int pointerH = 4 * s;
    const int tickMinor = 2 * s, tickMid = 4 * s, tickMajor = 7 * s;
    const bool big_letters = d.height() >= 100;
    const int lh = big_letters ? ch * 2 : ch;
    const int blockH = box_h + pointerH + sh + tickMajor + 2 + lh;
    int box_y = top + ((bottom_y - 3 - top) - blockH) / 2;
    if (box_y < top) box_y = top;
    const int box_x = cx - box_w / 2;
    d.fillRect(box_x, box_y, box_w, box_h);
    d.setColor(UIColor::window_bkg);
    d.setTextSize(2);
    d.setCursor(box_x + pad, box_y + pad / 2 + 1);
    d.print(deg);
    d.setTextSize(1);
    d.setColor(UIColor::primary_txt);
    d.setCursor(box_x + box_w + cw / 2, box_y + box_h - ch);
    d.print(geo::bearingCardinal(st.heading));

    // The pointer under the box, its tip on the tape's line.
    const int line_y = box_y + box_h + pointerH;
    fillTriangleRows(d, cx - pointerH, box_y + box_h, cx + pointerH + 1, box_y + box_h, cx + 0.5f, line_y);

    // The tape: HALF_SPAN degrees each side of the heading.
    const int x_lo = 2, x_hi = W - 3;
    const float HALF_SPAN = 80.0f;
    const float ppd = ((x_hi - x_lo) / 2.0f) / HALF_SPAN;
    const bool numbers = W >= 200;   // the 30s labelled too, where they fit
    const int label_y = line_y + sh + tickMajor + 2;
    for (int dg = 0; dg < 360; dg += 10) {
      const int x = cx + (int)lroundf(geo::turnDeg(dg, st.heading) * ppd);
      if (x < x_lo || x > x_hi) continue;
      const bool card = dg % 90 == 0, mid = dg % 30 == 0;
      const int tw = card ? 2 * s : s;
      d.fillRect(x - tw / 2, line_y, tw, card ? tickMajor : mid ? tickMid : tickMinor);
      if (card) {
        d.setTextSize(big_letters ? 2 : 1);
        d.drawTextCentered(x, label_y, cardinalLetter(dg));
        d.setTextSize(1);
      } else if (mid && numbers) {
        char n[5];
        snprintf(n, sizeof(n), "%d", dg);
        const int nw = d.getTextWidth(n);
        if (x - nw / 2 < 0 || x + (nw + 1) / 2 > W) continue;   // cut by the edge: left out
        d.drawTextCentered(x, label_y + (big_letters ? ch / 2 : 0), n);
      }
    }

    // The goal's flag over the tape at its bearing, at the edge it lies past.
    if (st.goal) {
      const int fh = 3 * s;
      int x = cx + (int)lroundf(st.turn * ppd);
      if (x < x_lo + fh) x = x_lo + fh;
      if (x > x_hi - fh) x = x_hi - fh;
      if (x < box_x - fh || x > box_x + box_w + fh)   // not under the box
        fillTriangleRows(d, x - fh, line_y - fh - 1, x + fh + 1, line_y - fh - 1, x + 0.5f, line_y - 1);
      else
        d.fillRect(x - s, line_y - 2 * s, 2 * s, 2 * s);   // under the box: a block at the pointer's side
    }
  }

  // ── dial ────────────────────────────────────────────────────────────────────
  void renderDial(DisplayDriver& d, const compassview::State& st) {
    const int W = d.width(), H = d.height();
    const int ch = d.getLineHeight();
    const int s = miniIconScale(d), sh = d.sepH();
    const int top = d.listStart();
    // Sizes follow the dial's radius: alike on 400x240 and 800x480.
    int R = (H - top - 6 * s) * 46 / 100;
    if (R > W * 27 / 100) R = W * 27 / 100;
    const int markH = R * 9 / 100 > 6 * s ? R * 9 / 100 : 6 * s;
    R = (H - top - markH - 4 * s) / 2 < R ? (H - top - markH - 4 * s) / 2 : R;
    const int ringT = R / 80 > sh ? R / 80 : sh;
    const int fineT = R / 90 > sh ? R / 90 : sh, cardT = R / 32 > 3 ? R / 32 : 3;
    const int dcx = 4 * s + R + markH / 2, dcy = top + markH + 2 * s + R;
    const bool have = st.status == compassview::OK;
    const int heading = have ? st.heading : 0;

    // The ring and, with a heading, the rose turned so it's up.
    for (int i = 0; i < (ringT > 1 ? ringT : 2); i++) gfx::drawCircle(d, dcx, dcy, R - i);
    if (have) {
      d.setTextSize(R >= 80 ? 2 : 1);
      const int lch = d.getLineHeight();
      for (int dg = 0; dg < 360; dg += 10) {
        const float a = (dg - heading) * 0.0174533f, sx = sinf(a), sy = -cosf(a);
        const bool card = dg % 90 == 0, mid = dg % 30 == 0;
        const float len = R * (card ? 0.13f : mid ? 0.09f : 0.06f);
        thickLine(d, dcx + sx * R, dcy + sy * R, dcx + sx * (R - len), dcy + sy * (R - len), card ? cardT : fineT);
        if (!card) continue;
        const float lr = R - len - lch;
        const int lx = (int)lroundf(dcx + sx * lr), ly = (int)lroundf(dcy + sy * lr);
        if (dg == 0) {   // N on an inverted disc
          fillDisc(d, lx, ly, lch * 3 / 4 + s);
          d.setColor(UIColor::window_bkg);
          d.drawTextCentered(lx, ly - lch / 2 + 1, "N");
          d.setColor(UIColor::primary_txt);
        } else {
          d.drawTextCentered(lx, ly - lch / 2 + 1, cardinalLetter(dg));
        }
      }
      d.setTextSize(1);
      // The goal: a diamond on the ring at its bearing.
      if (st.goal) {
        const float a = st.turn * 0.0174533f;
        const float gx = dcx + sinf(a) * R, gy = dcy - cosf(a) * R;
        const float k = R * 0.06f > 5.0f * s ? R * 0.06f : 5.0f * s;
        fillTriangleRows(d, gx - k, gy, gx + k, gy, gx, gy - k);
        fillTriangleRows(d, gx - k, gy, gx + k, gy, gx, gy + k);
      }
      drawOwnMarker(d, dcx, dcy, 0);   // you, facing up the dial
    }
    // The fixed mark at the top: the heading is under it.
    fillTriangleRows(d, dcx - markH * 0.7f, dcy - R - markH - s, dcx + markH * 0.7f + 1, dcy - R - markH - s,
                     dcx + 0.5f, dcy - R - s + 1);

    // The column beside it.
    const int col_x = dcx + R + markH, col_w = W - col_x - 2 * s, ccx = col_x + col_w / 2;
    if (!have) {
      drawNoHeading(d, st, ccx, (top + H) / 2, col_w);
      if (st.goal) {
        char g[32];
        goalLine(g, sizeof(g), st);
        wrapCentered(d, ccx, H - 2 * ch, col_w, g);
      }
      return;
    }
    char deg[8];
    snprintf(deg, sizeof(deg), "%03d", st.heading);
    const int gap = s;
    int sc = 1;
    while (info::letteringW(deg, sc + 1, gap) + 3 * (sc + 1) <= col_w * 9 / 10 && ::lettering::LOGO_H * (sc + 1) <= H / 4) sc++;
    const int big_h = ::lettering::LOGO_H * sc, big_w = info::letteringW(deg, sc, gap);
    d.setTextSize(2);
    const int ch2 = d.getLineHeight();
    d.setTextSize(1);
    const int lines = st.goal ? 3 : 1;
    const int blockH = big_h + sc * 2 + ch2 + 3 * s + lines * (ch + s);
    int y = top + (H - top - blockH) / 2;
    const int bx = ccx - (big_w + 3 * sc) / 2;
    info::lettering(d, bx, y, deg, sc, gap);
    gfx::drawCircle(d, bx + big_w + 2 * sc, y + sc + 1, sc + 1);   // the degree sign
    y += big_h + sc * 2;
    d.setTextSize(2);
    d.drawTextCentered(ccx, y, geo::bearingCardinal(st.heading));
    d.setTextSize(1);
    y += ch2 + 3 * s;
    if (st.goal) {
      char t[24], dist[12];
      compassview::turnText(t, sizeof(t), st);
      geo::fmtDist(dist, sizeof(dist), st.goal_km, _task->useImperial(), true);
      d.drawTextCentered(ccx, y, t);
      y += ch + s;
      d.drawTextCentered(ccx, y, dist);
      y += ch + s;
    }
    d.drawTextCentered(ccx, y, compassview::sourceText(st));
  }

public:
  CompassScreen(UITask* task) : _task(task) {}
  void onShow() override {
#if HAS_COMPASS && FEAT_KID_MODE
    if (_calibrating && (_task->kidModeActive() || !_task->core().compass.calibrating())) {
      _cal.end();
      _calibrating = false;
    }
#endif
  }

  int render(DisplayDriver& display) override {
    display.setTextSize(1);
    display.setColor(UIColor::primary_txt);
#if HAS_COMPASS
    if (_calibrating) {
      drawScreenHeader(display, TR("Calibrate compass"));
      return _cal.render(display);
    }
#endif
    drawScreenHeader(display, TR("Compass"));
    const compassview::State st = compassview::read(_task->core());
    if (dial(display)) renderDial(display, st);
    else renderTape(display, st);
    return st.from_compass ? 150 : 1000;   // a compass turns with the hand
  }

  bool handleInput(char c) override {
#if HAS_COMPASS
    if (_calibrating) {
      if (c == KEY_CANCEL) { _cal.end(); _calibrating = false; return true; }
      if (c == KEY_ENTER && _cal.done()) { _cal.restart(savePrefs); return true; }
      return true;
    }
    if (c == KEY_ENTER && compass().present() && !_task->kidModeActive()) {
      _cal.begin(compass(), savePrefs);
      _calibrating = true;
      return true;
    }
#endif
    if (c == KEY_CANCEL) { _task->leaveTool(); return true; }
    return true;
  }
};
