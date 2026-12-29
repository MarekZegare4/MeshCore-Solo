#pragma once
// Rectangles taken out of a rectangle: what the panel's picture must bring over
// from the last frame, and not what the new one draws anyway (ScanFlush.h).
// Corners included on both sides. Plain C++: test/test_box_cut.

namespace boxcut {

struct Box { int16_t x1, y1, x2, y2; };

// `each` gets the parts of b outside all n of `cut`; they don't overlap.
template <class F>
void outside(const Box& b, const Box* cut, int n, F& each) {
  for (; n > 0; cut++, n--) {
    const Box& c = *cut;
    if (c.x1 > b.x2 || c.x2 < b.x1 || c.y1 > b.y2 || c.y2 < b.y1) continue;
    const int16_t top = c.y1 > b.y1 ? c.y1 : b.y1, bottom = c.y2 < b.y2 ? c.y2 : b.y2;
    if (top > b.y1)    outside(Box{ b.x1, b.y1, b.x2, (int16_t)(top - 1) }, cut + 1, n - 1, each);
    if (bottom < b.y2) outside(Box{ b.x1, (int16_t)(bottom + 1), b.x2, b.y2 }, cut + 1, n - 1, each);
    if (c.x1 > b.x1)   outside(Box{ b.x1, top, (int16_t)(c.x1 - 1), bottom }, cut + 1, n - 1, each);
    if (c.x2 < b.x2)   outside(Box{ (int16_t)(c.x2 + 1), top, b.x2, bottom }, cut + 1, n - 1, each);
    return;
  }
  each(b);
}

}  // namespace boxcut
