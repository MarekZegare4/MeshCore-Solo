#pragma once
// Solo's screen for the GDFU proxy (helpers/gdfu/GdfuProxy.h, -D GDFU_PROXY):
// Settings > System > GDFU proxy restarts into it, and the proxy's loop draws it
// (every second, an e-ink every 5 s). The usual title bar, one line saying what
// is happening, a bar while an image goes out, and how to leave at the bottom.
//
// English only: the proxy takes over in setup() before the settings, the
// language among them, are read.

#include <helpers/gdfu/GdfuProxy.h>
#include "icons.h"

namespace gdfuscreen {

inline const char* failReason(uint8_t err) {
  switch (err) {
    case GDFU_E_RETRY:     return "no reply";
    case GDFU_E_RADIO:     return "radio fault";
    case GDFU_E_TARGET:    return "wrong node";
    case GDFU_E_SESSION:   return "session lost";
    case GDFU_E_MALFORMED: return "bad data";
    case GDFU_E_TXP_RANGE: return "power range";
    default:               return nullptr;
  }
}

inline void draw(DisplayDriver& d, const GdfuProxyStatus& s) {
  d.startFrame();
  d.setTextSize(1);
  drawScreenHeader(d, "GDFU proxy");
  d.setColor(UIColor::primary_txt);

  const int w = d.width(), mid = w / 2, lh = d.getLineHeight(), step = d.lineStep();
  int y = d.listStart();
  char line[48];

  // What is happening
  switch (s.state) {
    case GdfuProxyStatus::SENDING:
      if (s.total) snprintf(line, sizeof(line), "Sending %lu%%", (unsigned long)((uint64_t)s.done * 100 / s.total));
      else snprintf(line, sizeof(line), "Sending");
      break;
    case GdfuProxyStatus::BUSY:   snprintf(line, sizeof(line), "Working..."); break;
    case GdfuProxyStatus::DONE:   snprintf(line, sizeof(line), "Update done"); break;
    case GdfuProxyStatus::FAILED: {
      const char* why = failReason(s.err);
      if (why) snprintf(line, sizeof(line), "Failed: %s", why);
      else snprintf(line, sizeof(line), "Failed (%u)", s.err);
      break;
    }
    default: snprintf(line, sizeof(line), s.app ? "App connected" : "Waiting for the app"); break;
  }
  d.drawTextCentered(mid, y, line);
  y += step;

  // The bar while an image goes out, else the radio
  const bool bar = s.total && (s.state == GdfuProxyStatus::SENDING || s.state == GdfuProxyStatus::BUSY);
  char radio[32];
  snprintf(radio, sizeof(radio), "%lu.%03lu MHz  %d dBm", (unsigned long)(s.freq_hz / 1000000UL),
           (unsigned long)(s.freq_hz / 1000UL % 1000UL), s.tx_dbm);
  if (bar) {
    const int bw = w * 4 / 5, bh = lh - 2 > 4 ? lh - 2 : 4, bx = (w - bw) / 2, by = y + 1;
    d.drawSoftRect(bx, by, bw, bh);
    const int fill = (int)((int64_t)(bw - 4) * s.done / s.total);
    if (fill > 0) d.fillRect(bx + 2, by + 2, fill, bh - 4);
  } else {
    d.drawTextCentered(mid, y, radio);
  }
  y += step;

  // The node
  if (s.target) snprintf(line, sizeof(line), "Node %08lX", (unsigned long)s.target);
  else if (s.targets) snprintf(line, sizeof(line), "Nodes heard: %u", s.targets);
  else snprintf(line, sizeof(line), "No nodes heard yet");
  d.drawTextCentered(mid, y, line);
  y += step;

  // What went wrong last, the radio under the bar, or when it gives up
  if (s.state == GdfuProxyStatus::FAILED && s.last_event[0]) {
    d.drawTextEllipsized(2, y, w - 4, s.last_event);
  } else if (bar) {
    d.drawTextCentered(mid, y, radio);
  } else if (s.idle_left_s && !s.app) {
    snprintf(line, sizeof(line), "Leaves in %lu min", (unsigned long)((s.idle_left_s + 59) / 60));
    d.drawTextCentered(mid, y, line);
  }

  // How to leave, on the last line
  const int fy = d.height() - lh;
  if (fy >= y) d.drawTextCentered(mid, fy, "Reset to leave");

  d.endFrame();
}

}  // namespace gdfuscreen
