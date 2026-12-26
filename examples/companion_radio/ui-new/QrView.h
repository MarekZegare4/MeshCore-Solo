#pragma once
// A QR code as large as the screen allows, dark modules on light (LIGHT is
// the ink on e-ink, the lit pixel elsewhere), with its caption beside it or
// under it. Shown by Status > System (you, the manual) and a channel's options.
#include "../ui-core/SiteQr.h"
#include "../ui-core/LinkQr.h"

namespace qrview {

// Pixels a module, for a code of n.
static int scale(DisplayDriver& d, int n) {
  const int s = (d.height() >= d.width() ? d.width() : d.height()) / (n + 2 * siteqr::QUIET);
  return s > 0 ? s : 1;
}
static int captionWidth(DisplayDriver& d, int n) {
  return d.height() >= d.width() ? d.width() : d.width() - (n + 2 * siteqr::QUIET) * scale(d, n) - 2;
}

// Caption: up to three lines, `wide` when every line fits beside / under
// the code, else `narrow` (lines cut to fit). A square panel has room for
// it only under the code, and for as many lines as are left there.
template <class Dark>
static void render(DisplayDriver& d, int n, Dark dark, const char* const* wide, const char* const* narrow) {
  const int W = d.width(), H = d.height(), lh = d.getLineHeight();
  const bool tall = H >= W;
  const int s = scale(d, n), px = (n + 2 * siteqr::QUIET) * s;
  const int tw = captionWidth(d, n), tx = W - tw;
  const char* const* cap = wide;
  for (int i = 0; i < 3 && wide[i]; i++) if (d.getTextWidth(wide[i]) > tw) cap = narrow;
  int lines = 0;
  while (lines < 3 && cap[lines]) lines++;
  if (tall && lines > (H - px) / lh) lines = (H - px) / lh;
  const int gap = tall && H - px - lines * lh >= lh / 2 ? lh / 2 : 0;
  // Portrait: the code and the text under it, centred together.
  const int x0 = tall ? (W - px) / 2 : 0;
  const int y0 = tall ? (H - px - gap - lines * lh) / 2 : (H - px) / 2;
  const bool eink = d.isEink();
  if (!eink) { d.setColor(UIColor::primary_txt); d.fillRect(x0, y0, px, px); }
  d.setColor(eink ? UIColor::primary_txt : UIColor::window_bkg);
  const int q = x0 + siteqr::QUIET * s, r = y0 + siteqr::QUIET * s;
  for (int y = 0; y < n; y++)
    for (int x = 0; x < n; x++)
      if (dark(x, y)) d.fillRect(q + x * s, r + y * s, s, s);
  d.setColor(UIColor::primary_txt);
  int ty = tall ? y0 + px + gap : (H - lines * lh) / 2;
  for (int i = 0; i < lines; i++) {
    int w = d.getTextWidth(cap[i]);
    d.drawTextEllipsized(w < tw ? tx + (tw - w) / 2 : tx, ty, tw, cap[i]);
    ty += lh;
  }
}

// The link made last (ui-core/LinkQr.h), its name under `what`.
static void renderLink(DisplayDriver& d, const char* what, const char* name) {
  const bool fits = d.getTextWidth(what) <= captionWidth(d, linkqr::s_code.n);
  const char* const cap[] = { fits ? what : TR("QR code"), name, nullptr };
  render(d, linkqr::s_code.n, [](int x, int y) { return linkqr::s_code.dark(x, y); }, cap, cap);
}

}  // namespace qrview
