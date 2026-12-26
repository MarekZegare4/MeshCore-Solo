#pragma once
// A repeater's neighbours (the UI Core's Neighbours) as a list: who it hears,
// the signal as bars and dB or, on the other tab, how long ago. Left / Right
// the order, Enter one in full, at the end the next page. Drawn over Nodes'
// detail and over Admin.

#include "InfoKit.h"
#include "TabBar.h"
#include "../TextFit.h"

class NeighboursView {
  UITask* _task = nullptr;
  bool    _active = false, _full = false;
  int     _sel = 0, _scroll = 0;
  uint8_t _key[PUB_KEY_SIZE];

  Neighbours& N() { return _task->core().neighbours; }
  bool moreRow() { return N().hasMore() || N().state() == Neighbours::WAITING; }
  int  rowCount() { return N().count() + (moreRow() ? 1 : 0); }

  int renderFull(DisplayDriver& d) {
    char t[32], v[32];
    N().name(_sel, t, sizeof(t));
    drawScreenHeader(d, t);
    int y = d.listStart();
    auto row = [&](const char* label) {
      info::rowWrapped(d, y, label, v);
      y += info::rowH(d, label, v);
    };
    const Neighbours::Entry& e = N().at(_sel);
    snprintf(v, sizeof(v), "%.1f dB", e.snr_x4 / 4.0f);
    row(TR("Signal"));
    char a[8];
    N().age(_sel, a, sizeof(a));
    if (e.mins == Neighbours::UNKNOWN) textfit::copy(v, sizeof(v), a);
    else textfit::fmt(v, sizeof(v), TR("%s ago"), a);
    row(TR("Heard"));
    float km;
    int deg;
    if (N().where(_sel, km, deg)) {   // from the repeater
      char m[12];
      geo::fmtDist(m, sizeof(m), km, _task->useImperial());
      snprintf(v, sizeof(v), "%s %s", m, geo::bearingCardinal(deg));
      row(TR("Distance"));
    }
    snprintf(v, sizeof(v), "%02X%02X%02X%02X", e.key[0], e.key[1], e.key[2], e.key[3]);
    row(TR("ID"));
    return 2000;
  }

public:
  bool active() const { return _active; }
  void open(UITask* task, const uint8_t* pub_key) {
    _task = task;
    memcpy(_key, pub_key, sizeof(_key));
    _sel = _scroll = 0;
    _full = false;
    _active = true;
    N().ask(_key);
  }
  void close() { _active = false; }

  int render(DisplayDriver& d) {
    const int n = rowCount();
    if (_sel >= n) _sel = n ? n - 1 : 0;
    if (_full && _sel < N().count()) return renderFull(d);
    _full = false;
    const Neighbours::State st = N().state();
    tabbar::draw(d, Neighbours::orderNames(), Neighbours::ORDERS, N().order());
    const int cx = d.width() / 2, mid = d.height() / 2;
    if (!N().count()) {
      if (st == Neighbours::WAITING) {
        d.drawTextCentered(cx, mid - d.lineStep() / 2, TR("Asking..."));
        return drawLoadingDots(d, cx, mid + d.lineStep() + 2);
      }
      int y = d.listStart() + d.lineStep() / 2;
      d.drawTextCentered(cx, y, st == Neighbours::DONE ? TR("It hears no repeaters") : st == Neighbours::SEND_FAILED ? TR("Send failed") : TR("No reply"));
      if (st == Neighbours::NO_REPLY) d.drawTextCentered(cx, y + d.lineStep(), TR("Too far, or no login"));
      d.drawTextCentered(cx, y + 2 * d.lineStep(), _task->oneButtonUi() ? TR("Hold: ask again") : TR("Enter: ask again"));
      return 2000;
    }
    const bool roomy = d.width() >= 36 * d.getCharWidth();   // the dB and the age both
    int mq_delay = 0;
    drawList(d, n, _sel, _scroll, [&](int i, int y, bool sel, int reserve) {
      drawRowSelection(d, y, sel, reserve);
      if (i >= N().count()) {
        char b[32];
        if (st == Neighbours::WAITING) textfit::copy(b, sizeof(b), TR("Asking..."));
        else textfit::fmt(b, sizeof(b), TR("%d more..."), N().left());
        d.setCursor(2, y);
        d.print(b);
        return;
      }
      const int bars = signalBarsWidth(d);
      drawSignalBars(d, 2 + bars, y, N().at(i).snr_x4);
      char name[32], a[8], v[20];
      N().name(i, name, sizeof(name));
      N().age(i, a, sizeof(a));
      if (roomy) snprintf(v, sizeof(v), "%5.1f dB %4s", N().at(i).snr_x4 / 4.0f, a);
      else if (N().order() == Neighbours::LATEST) textfit::copy(v, sizeof(v), a);
      else snprintf(v, sizeof(v), "%.1fdB", N().at(i).snr_x4 / 4.0f);
      // The figure whole, the name what's left (valueRow() would halve them).
      const int x0 = 2 + bars + 3, right = d.width() - reserve - 2;
      d.drawTextRightAlign(right, y, v);
      const int mq = d.drawTextEllipsized(x0, y, right - d.getTextWidth(v) - d.getCharWidth() - x0, name, sel);
      if (mq > 0) mq_delay = mq;
    });
    if (st == Neighbours::WAITING) return 250;
    return mq_delay > 0 && mq_delay < 2000 ? mq_delay : 2000;
  }

  // One button: a click walks the rows, then on to the other order.
  char stepKey()     { return !_full && _sel + 1 >= rowCount() ? KEY_RIGHT : KEY_DOWN; }
  char stepBackKey() { return !_full && _sel == 0 ? KEY_LEFT : KEY_UP; }

  bool handleInput(char c) {
    const int n = rowCount();
    if (_full) {   // Up / Down: the next one's
      if (c == KEY_CANCEL || c == KEY_ENTER) _full = false;
      else if (c == KEY_UP)   { if (_sel > 0) _sel--; }
      else if (c == KEY_DOWN) { if (_sel + 1 < N().count()) _sel++; }
      return true;
    }
    if (c == KEY_CANCEL) close();
    else if (keyIsPrev(c) || keyIsNext(c)) {
      tabbar::turn(_task->getDisplay(), Neighbours::orderNames(), N().order(), keyIsNext(c) ? 1 : -1);
      _sel = _scroll = 0;
      N().setOrder(N().order() == Neighbours::STRONGEST ? Neighbours::LATEST : Neighbours::STRONGEST);
    }
    else if (c == KEY_UP)   { if (n) _sel = _sel > 0 ? _sel - 1 : n - 1; }
    else if (c == KEY_DOWN) { if (n) _sel = _sel + 1 < n ? _sel + 1 : 0; }
    else if (c == KEY_ENTER) {
      if (!N().count()) N().ask(_key);
      else if (_sel >= N().count()) N().more();
      else _full = true;
    }
    return true;
  }
};
