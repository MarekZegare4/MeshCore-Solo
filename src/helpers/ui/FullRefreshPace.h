#pragma once
#include <stdint.h>

// When a panel that only refreshes in full (seconds, the whole of it flashing)
// takes a changed frame. The frame waits until it has stayed the same a moment:
// a slide, a toast coming in or a run of key presses is one refresh, at its
// end. What a key brings goes at once: its frame, and what follows from it (a
// toast gone again, an answer that came in), up to AFTER_KEY refreshes. Changes
// nobody asked for (a clock, the battery) wait for the gap.
class FullRefreshPace {
public:
  enum : uint8_t { AFTER_KEY = 3 };

  FullRefreshPace(uint32_t settle_ms, uint32_t gap_ms) : _settle(settle_ms), _gap(gap_ms) {}

  // A key: the frame held until now is the one from before it, so it settles anew.
  void key(uint32_t now) { _prompt = AFTER_KEY; _since = now; }
  // Each frame drawn: whether it differs from the panel's, and which it is.
  void frame(bool differs, uint32_t hash, uint32_t now) {
    if (differs && (!_pending || hash != _hash)) { _hash = hash; _since = now; }
    _pending = differs;
  }
  bool due(uint32_t now) const {
    return _pending && now - _since >= _settle && (_prompt || now - _shown_at >= _gap);
  }
  // Before the refresh: a key pressed during it counts for the next ones.
  void starting() { if (_prompt) _prompt--; }
  void shown(uint32_t now) { _pending = false; _shown_at = now; }

private:
  const uint32_t _settle, _gap;
  bool _pending = false;          // a frame the panel doesn't show yet
  uint8_t _prompt = AFTER_KEY;    // refreshes left that needn't wait for the gap (at boot too)
  uint32_t _hash = 0, _since = 0, _shown_at = 0;
};
