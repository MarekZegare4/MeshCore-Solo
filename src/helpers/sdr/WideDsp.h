#pragma once
// A look at 100 MHz of the 2.4 GHz neighbourhood, put together from short
// captures at two places 34 MHz apart (WideRx.h): a column's strongest over a
// picture, and how much of the time each channel is in use. No Arduino, no
// allocation (test/test_sdr).
#include "SdrDsp.h"
#include "SweepPlan.h"
#include <initializer_list>

namespace sdr {

struct WideBand {
  uint16_t mid;          // MHz: the picture's middle
  float first;           // MHz: the first channel's, 5 MHz apart
  uint8_t count, width;  // how many, how wide each is
  bool wifi;             // numbered from 1
  uint8_t gain;          // the receiver's: more, and the networks next door overload it
};
static const WideBand WIDE_BANDS[] = {
  { 2445, 2412, 13, 20, true, 34 },
  { 2350, 2302.5f, 20, 5, false, 50 },
  { 2655, 2622.5f, 14, 5, false, 50 },   // LTE's band 7, the towers' half
};
static const int WIDE_BANDS_N = sizeof(WIDE_BANDS) / sizeof(WIDE_BANDS[0]);

class WideDsp {
public:
  static const int COLS = 320, SPAN = 100, CHANNELS = 20, N = Spectrum::N;
  static const int OFF = 17;           // MHz from the middle to each of the two places
  static const int RATE_MHZ = 80;

  static uint32_t placeHz(const WideBand& b, int k) { return (uint32_t)(b.mid + (k ? OFF : -OFF)) * 1000000u; }

  // The dump's words (Q << 10 | I, ten bits each with a sign) as Spectrum takes
  // pairs. The band comes the wrong way round: I and Q change places. Returns
  // the largest of them, 512 at the converter's end.
  static int pairs(const uint32_t* w, int16_t* iq) {
    int most = 0;
    for (int i = 0; i < N; i++) {
      const int re = (int)((w[i] & 1023) ^ 512) - 512, im = (int)((w[i] >> 10 & 1023) ^ 512) - 512;
      const int a = re < 0 ? -re : re, b = im < 0 ? -im : im;
      if (a > most) most = a;
      if (b > most) most = b;
      iq[2 * i] = (int16_t)(im * 64);
      iq[2 * i + 1] = (int16_t)(re * 64);
    }
    return most;
  }

  void begin(const WideBand& b) {
    _b = b;
    memset(_top, 0, sizeof(_top));
    memset(_busy, 0, sizeof(_busy));
    memset(_seen, 0, sizeof(_seen));
    memset(_used, 0, sizeof(_used));
    memset(_load, 0, sizeof(_load));
    memset(_over, 0, sizeof(_over));
    _noise[0] = _noise[1] = 0;
    _pictures = 0;
    for (int x = 0; x < COLS; x++) {
      const float f = (x + 0.5f) * SPAN / COLS - SPAN / 2;   // from the middle
      _from[x] = f >= 0;
      const float bin = N / 2 + (f - (_from[x] ? OFF : -OFF)) * N / RATE_MHZ;
      const int a = (int)floorf(bin - 0.5f * SPAN * N / RATE_MHZ / COLS + 0.5f);
      _bin[x] = (uint16_t)(a < 0 ? 0 : a > N - 2 ? N - 2 : a);
    }
  }

  // One capture's spectrum (Spectrum::take()), from place `k`. The receiver's own
  // line in the middle of it is drawn over from both sides.
  void add(int k, float* p) {
    const float a = p[N / 2 - LINE], b = p[N / 2 + LINE];
    for (int i = 1 - LINE; i < LINE; i++) p[N / 2 + i] = a + (b - a) * (i + LINE) / (2 * LINE);
    for (int x = 0; x < COLS; x++) {
      if (_from[x] != k) continue;
      const float v = p[_bin[x]] > p[_bin[x] + 1] ? p[_bin[x]] : p[_bin[x] + 1];
      if (v > _top[x]) _top[x] = v;
    }
    float ch[CHANNELS], least = 1e9f;
    for (int c = 0; c < _b.count; c++) {
      ch[c] = -1;
      const float f = _b.first + 5 * c - _b.mid;
      if ((f >= 0) != (k == 1)) continue;
      // Its middle 80%.
      const float at = N / 2 + (f - (k ? OFF : -OFF)) * N / RATE_MHZ, half = 0.4f * _b.width * N / RATE_MHZ;
      float s = 0;
      int n = 0;
      for (int i = (int)(at - half); i <= (int)(at + half); i++) if (i >= 0 && i < N) { s += p[i]; n++; }
      ch[c] = n ? s / n : 0;
      if (ch[c] < least) least = ch[c];
    }
    // The noise: where the quietest channel mostly is. Each place has its own.
    float& noise = _noise[k];
    if (least < 1e8f) noise = noise <= 0 ? least : least < noise ? noise + (least - noise) * 0.1f : noise * 1.003f;
    for (int c = 0; c < _b.count; c++) {
      if (ch[c] < 0) continue;
      _seen[c]++;
      if (ch[c] > 8 * noise) { _used[c]++; _over[c] += powerDb(ch[c]) - powerDb(noise); }
    }
  }

  // The picture: dB below full scale; then the next one begins.
  void take(float* db) {
    for (int x = 0; x < COLS; x++) { db[x] = _top[x] > 0 ? powerDb(_top[x]) : UNSEEN; _top[x] = 0; }
    if (_pictures < 60) _pictures++;
    for (int c = 0; c < _b.count; c++) {   // over the last three seconds or so
      if (_seen[c]) {
        _busy[c] += ((float)_used[c] / _seen[c] - _busy[c]) / _pictures;
        _load[c] += (_over[c] / _seen[c] - _load[c]) / _pictures;
      }
      _seen[c] = _used[c] = 0;
      _over[c] = 0;
    }
  }
  float busy(int c) const { return _busy[c]; }   // 0..1 of the time
  // Of the WiFi channels 1, 6 and 11, which don't lie over one another, the best
  // to take: how long and how strong the others are on it.
  int quietest() const {
    int best = 0;
    for (int c : { 5, 10 }) if (_load[c] < _load[best]) best = c;
    return best + 1;
  }
  const WideBand& band() const { return _b; }

private:
  static const int LINE = 4;           // bins to each side
  WideBand _b = WIDE_BANDS[0];
  uint8_t _from[COLS];
  uint16_t _bin[COLS];
  float _top[COLS], _busy[CHANNELS], _load[CHANNELS], _over[CHANNELS], _noise[2] = {};
  uint16_t _seen[CHANNELS], _used[CHANNELS];
  int _pictures = 0;
};

}  // namespace sdr
