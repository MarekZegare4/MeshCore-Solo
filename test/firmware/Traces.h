#pragma once
// A trace (PAYLOAD_TYPE_TRACE) answered by hand: taken off the air, its SNRs
// filled in as the repeaters on the way would, and heard back.

#include "Harness.h"

namespace fw {

static const uint8_t PAYLOAD_TRACE = 0x09, ROUTE_DIRECT = 0x02;

// The TRACE the radio sent next (the dispatcher's delays run through): its
// hashes, and the packet.
inline bool traceSent(Frame& pkt, Frame& hashes, int& width) {
  for (int t = 0; t < 100; t++) {
    pass(50, 50);
    for (const Frame& p : sent()) {
      if (p.size() < 11 || (p[0] >> 2 & 0x0F) != PAYLOAD_TRACE) continue;
      EXPECT_EQ(p[0] & 3, ROUTE_DIRECT);
      EXPECT_EQ(p[1], 0) << "no SNRs yet";
      pkt = p;
      width = 1 << (p[10] & 3);   // payload: tag 4, auth 4, flags
      hashes.assign(p.begin() + 11, p.end());
      return true;
    }
  }
  return false;
}

// The trace back here, as the last repeater sends it: the SNRs each node
// heard it at in its path, and heard by us at `snr`.
inline void answer(const Frame& pkt, const std::vector<int8_t>& snrs_x4, float snr) {
  Frame r{ pkt[0], (uint8_t)snrs_x4.size() };
  for (int8_t s : snrs_x4) r.push_back((uint8_t)s);
  r.insert(r.end(), pkt.begin() + 2, pkt.end());
  hear(r, snr);
}

}  // namespace fw
