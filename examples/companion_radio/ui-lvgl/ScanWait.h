#pragma once
// When lines of a panel can be sent without the picture tearing: no hardware in
// it, test/test_box_cut. The panel shows its lines one after another, `lines` of
// them a round (the last few between two pictures); the sender goes over a..b in
// the same order, in the time the panel takes for `fast` to `slow` of them.
namespace scanwait {

static const int MARGIN = 7;             // a third of a millisecond, for what interrupts take

// How long till the panel comes to line a from `at`.
static inline int until(int at, int a, int lines) { return at < a ? a - at : a + lines - at; }

// Begun with the panel at line `at`: one whole picture shown, the old or the new.
static inline bool clearOf(int at, int a, int b, int fast, int slow, int lines) {
  // It is among them: it keeps ahead to the end, showing the old picture (and
  // doesn't come round to catch up, where sending takes as long as showing) ...
  if (at >= a && at <= b) return at >= a + MARGIN && at + fast >= b + MARGIN && a + lines - at + (b - a + 1) >= slow + MARGIN;
  // ... or it comes after, and doesn't catch up before the end: the new one.
  const int gap = until(at, a, lines);
  return gap >= MARGIN && gap + (b - a + 1) >= slow + MARGIN;
}

// The first line from which that is so, once the panel is among a..b.
static inline int from(int a, int b, int fast) { return b - fast > a ? b - fast + MARGIN : a + MARGIN; }

}  // namespace scanwait
