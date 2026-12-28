#pragma once
// Tools > Compass > Calibrate (a board with a magnetometer: HAS_COMPASS).
//
// The readings collected (ui-core/Compass.h, MagCal.h) as dots on a sphere
// that turns with the device: where the Earth's field points, seen from the
// device, is the pen -- always the middle of the ball, facing you -- and
// turning the device rolls the ball under it, so new dots are painted where
// it hasn't been yet. Dots on the near side solid, the far side single pixels;
// three great circles of the device's own axes give the ball its turn (far
// halves dotted). Beside it how far it has got, and the result: kept when the
// fit is good, Enter to try again otherwise.
//
// How the ball lies: ui-core/CalBall.h.

#include "../TextFit.h"
#include <math.h>
#include "GfxUtils.h"
#include "../ui-core/CalBall.h"

class CompassCalView {
public:
  // Starts collecting; ends by itself (Compass::start(true)).
  void begin(Compass& c, void (*saved)()) {
    _c = &c;
    _c->start(true, saved);
  }
  void end() { if (_c && _c->calibrating()) _c->cancel(); }
  bool done() const { return _c && !_c->calibrating(); }
  void restart(void (*saved)()) { if (_c) _c->start(true, saved); }

  // Returns the next refresh in ms.
  int render(DisplayDriver& d) {
    using namespace calball;
    const int top = d.listStart();
    const int h = d.height() - top;
    const int lh = d.getLineHeight();
    const int s = d.sepH();
    const int R = (h - 8 * s) / 2;
    const int cx = R + 6 * s, cy = top + h / 2;

    // The view: the field towards you (w), east to the right (u), v up.
    const magcal::Collector* col = _c->collector();
    const calball::View ball = calball::view(*_c);
    const Vec c0 = ball.centre, u = ball.u, v = ball.v, w = ball.w;

    auto project = [&](Vec p, int& x, int& y) {    // a unit vector in the device's frame
      x = cx + (int)lroundf(R * dot(p, u));
      y = cy - (int)lroundf(R * dot(p, v));
      return dot(p, w);                             // > 0: the near side
    };

    gfx::drawCircle(d, cx, cy, R);
    // The device's own axes as three great circles.
    static const gfx::Dash DOTS = { 0x1, 3 };
    for (int plane = 0; plane < 3; plane++) {
      int px = 0, py = 0;
      float pz = 0;
      for (int k = 0; k <= 48; k++) {
        const float t = k * (6.2831853f / 48);
        const float c = cosf(t), sn = sinf(t);
        const Vec p = plane == 0 ? Vec{ c, sn, 0 } : plane == 1 ? Vec{ c, 0, sn } : Vec{ 0, c, sn };
        int x, y;
        const float z = project(p, x, y);
        if (k) gfx::drawLine(d, px, py, x, y, (z + pz) > 0 ? gfx::DASH_SOLID : DOTS);
        px = x; py = y; pz = z;
      }
    }
    // The device's forward axis, a short tick where it comes out of the ball.
    {
      int x, y;
      if (project({ 1, 0, 0 }, x, y) > 0) d.fillRect(x - 2 * s, y - 2 * s, 4 * s, 4 * s);
    }

    // The readings.
    int n = 0, pct = 0;
    if (col) {
      n = col->count();
      pct = col->percent();
      for (int i = 0; _c->middleKnown() && i < n; i++) {
        int x, y;
        const float z = project(norm(col->point(i) - c0), x, y);
        if (z > 0) d.fillRect(x - s, y - s, 3 * s, 3 * s);
        else d.fillRect(x, y, s, s);
      }
    }
    // The pen: where the next reading lands.
    d.drawRect(cx - 4 * s, cy - 4 * s, 9 * s, 9 * s);

    // Beside it.
    const int tx = cx + R + 10 * s, tw = d.width() - tx - 4 * s;
    int y = top + 4 * s;
    char t[40];
    const Compass::Result res = _c->autoResult();
    if (!done()) {
      d.setCursor(tx, y); d.print(TR("Turn it every way:")); y += lh;
      d.setCursor(tx, y); d.print(TR("over, round, on its")); y += lh;
      d.setCursor(tx, y); d.print(TR("edges, slowly.")); y += lh * 3 / 2;
      d.setCursor(tx, y); d.print(TR("Away from metal,")); y += lh;
      d.setCursor(tx, y); d.print(TR("phones, speakers.")); y += lh * 2;
      textfit::fmt(t, sizeof(t), TR("Covered %d %%"), pct);
      d.setCursor(tx, y); d.print(t); y += lh + 2 * s;
      d.drawRect(tx, y, tw, 6 * s);
      d.fillRect(tx, y, tw * pct / 100, 6 * s);
      y += 6 * s + lh / 2;
      textfit::fmt(t, sizeof(t), TRP("%d reading", "%d readings", n), n);
      d.setCursor(tx, y); d.print(t);
      return 40;   // the ball follows the hand; only its rows go to the panel
    }
    if (res == Compass::SAVED) {
      d.setCursor(tx, y); d.print(TR("Calibrated.")); y += lh * 3 / 2;
      textfit::fmt(t, sizeof(t), TR("%.1f %% off the sphere"), _c->autoRms() * 100);
      d.setCursor(tx, y); d.print(t); y += lh;
      textfit::fmt(t, sizeof(t), TR("Field %.0f uT"), _c->cal().field);
      d.setCursor(tx, y); d.print(t); y += lh * 2;
      d.setCursor(tx, y); d.print(TR("Enter: again")); y += lh;
      d.setCursor(tx, y); d.print(TR("Back: done"));
    } else {
      d.setCursor(tx, y); d.print(res == Compass::POOR ? TR("A poor fit") : TR("No fit")); y += lh;
      if (_c->autoRms() >= 0) {
        textfit::fmt(t, sizeof(t), TR("(%.1f %% off the sphere)."), _c->autoRms() * 100);
        d.setCursor(tx, y); d.print(t); y += lh;
      }
      y += lh / 2;
      d.setCursor(tx, y); d.print(TR("Something moved near")); y += lh;
      d.setCursor(tx, y); d.print(TR("it, or metal is close.")); y += lh * 2;
      d.setCursor(tx, y); d.print(TR("Enter: again")); y += lh;
      d.setCursor(tx, y); d.print(TR("Back: leave as it was"));
    }
    return 1000;
  }

private:
  Compass* _c = nullptr;
};
