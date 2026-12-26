#pragma once
// Nodes > a contact > Ask status: what the node said about itself (the UI
// Core's NodeStatus), as Status shows this device's own. Enter asks again,
// Up / Down scroll. Included by NearbyScreen.h, which draws it over the detail.

#include "InfoKit.h"
#include "../TextFit.h"

class NodeStatusView {
  UITask* _task = nullptr;
  bool    _active = false, _more = false;
  int     _scroll = 0;
  uint8_t _key[PUB_KEY_SIZE];
  char    _name[32];

  NodeStatus& S() { return _task->core().node_status; }

  void layout(DisplayDriver& d, info::Flow& f, int rsv) {
    char label[28], value[32];
    for (int i = 0; S().row(i, L1_INFO, _task->useImperial(), label, sizeof(label), value, sizeof(value)); i++)
      if (f.place(info::rowH(d, label, value, rsv))) info::rowWrapped(d, f.at, label, value, rsv);
    if (S().state() == NodeStatus::WAITING) {   // its sensors still to come
      if (f.place(d.lineStep())) { d.setCursor(1, f.at); d.print(TR("Asking...")); }
      return;
    }
    char age[8];
    geo::fmtAgeShort(age, sizeof(age), S().ageSecs() + 1, 1);
    if (f.place(info::rowH(d, TR("Answered"), age, rsv))) info::rowWrapped(d, f.at, TR("Answered"), age, rsv);
  }

public:
  bool active() const { return _active; }
  void open(UITask* task, const uint8_t* pub_key, const char* name) {
    _task = task;
    memcpy(_key, pub_key, sizeof(_key));
    textfit::copy(_name, sizeof(_name), name);
    _scroll = 0;
    _active = true;
    S().ask(_key);
  }
  void close() { _active = false; }

  int render(DisplayDriver& d) {
    drawScreenHeader(d, _name);
    const int cx = d.width() / 2, mid = d.height() / 2;
    _more = false;
    if (!S().hasAnswer()) {
      if (S().state() == NodeStatus::WAITING) {
        d.drawTextCentered(cx, mid - d.lineStep() / 2, TR("Asking..."));
        return drawLoadingDots(d, cx, mid + d.lineStep() + 2);
      }
      const bool sent = S().state() != NodeStatus::SEND_FAILED;
      int y = d.listStart() + d.lineStep() / 2;
      d.drawTextCentered(cx, y, sent ? TR("No reply") : TR("Send failed"));
      if (sent) d.drawTextCentered(cx, y + d.lineStep(), S().server() ? TR("Too far, or no login") : TR("Too far or refused"));
      d.drawTextCentered(cx, y + 2 * d.lineStep(), _task->oneButtonUi() ? TR("Hold: ask again") : TR("Enter: ask again"));
      return 2000;
    }
    const int top = d.listStart(), view = d.height() - top;
    info::Flow m = info::Flow::measure();
    layout(d, m, 0);
    const int rsv = m.total_px > view ? scrollIndicatorColWidth(d) : 0;
    info::Flow f(top, d.height(), _scroll);
    layout(d, f, rsv);
    _more = f.more;
    if (rsv) drawScrollIndicatorPx(d, top, view, f.total_px, view, f.skipped_px);
    return S().state() == NodeStatus::WAITING ? 250 : 2000;
  }

  bool handleInput(char c) {
    if (c == KEY_CANCEL) close();
    else if (c == KEY_UP)   { if (_scroll > 0) _scroll--; }
    else if (c == KEY_DOWN) { if (_more) _scroll++; }
    else if (c == KEY_ENTER) { _scroll = 0; S().ask(_key); }
    return true;
  }
};
