#if defined(ESP32) && HAS_WIDE_RX
#include "WideScan.h"
#include "WideRx.h"
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <new>

namespace sdr {
static const int BLOCKS = 4, GRABS = 8;          // spectra a capture, captures a place
static const uint32_t PICTURE_MS = 45;
static const uint8_t GAIN_LEAST = 18;
static const int LOUD = 200;                     // of 512: past it the receiver's own amplifiers smear it over the band

struct WideScan::Work {
  WideRx rx;
  WideDsp dsp;
  Spectrum spec;
  int16_t iq[2 * Spectrum::N];
  float p[Spectrum::N], db[WideDsp::COLS];
};
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

void WideScan::begin(int band) {
  if (_state == ON || _state == STARTING) return;
  end();                                         // one that failed
  _band = band;
  _shown = -1;
  _seq = 0;
  _stats = {};
  _quit = false;
  _state = STARTING;
  // Its handle told before it runs: a task over at once would clear it first, and end() wait for ever.
  if (xTaskCreatePinnedToCore(task, "wide", 4096, this, 1, (TaskHandle_t*)&_task, 0) != pdPASS) _state = NO_MEMORY;
}

void WideScan::end() {
  _quit = true;
  while (_task) delay(2);
  _state = OFF;
}

uint32_t WideScan::picture(float* db, float* busy, int& quietest) {
  uint32_t n = 0;
  portENTER_CRITICAL(&s_mux);
  if (_shown == _band) { memcpy(db, _db, sizeof(_db)); memcpy(busy, _busy, sizeof(_busy)); quietest = _quietest; n = _seq; }
  portEXIT_CRITICAL(&s_mux);
  return n;
}

void WideScan::task(void* arg) {
  WideScan* me = (WideScan*)arg;
  Work* w = new (std::nothrow) Work;
  if (w) me->run(*w); else me->_state = NO_MEMORY;
  delete w;
  me->_task = nullptr;
  vTaskDelete(nullptr);
}

void WideScan::run(Work& w) {
  const WideRx::Error e = w.rx.begin(BLOCKS * Spectrum::N);
  if (e) { _state = e == WideRx::NO_MEMORY ? NO_MEMORY : FAILED; return; }
  int band = -1, failed = 0, clean = 0;
  uint8_t gain = 0;
  while (!_quit) {
    if (_held && _state == ON) { vTaskDelay(pdMS_TO_TICKS(10)); continue; }
    const uint32_t from = millis();
    if (band != _band) { band = _band; gain = WIDE_BANDS[band].gain; w.dsp.begin(WIDE_BANDS[band]); }
    int cut = 0;
    bool ok = true;
    w.rx.gain(gain);
    for (int k = 0; k < 2 && ok; k++) {
      ok = w.rx.tune(WideDsp::placeHz(WIDE_BANDS[band], k));
      for (int i = 0; ok && i < GRABS; i++) {
        const uint32_t* s = w.rx.grab();
        for (int t = 0; !s && t < 6 && !_quit; t++) { vTaskDelay(1); s = w.rx.grab(); }   // the display was being sent to
        if (!s) { _stats.missed++; continue; }
        _stats.grabs++;
        int most = 0;
        for (int b = 0; b < BLOCKS; b++) { const int m = WideDsp::pairs(s + b * Spectrum::N, w.iq); if (m > most) most = m; w.spec.add(w.iq); }
        if (most > LOUD) cut++;
        w.spec.take(w.p);
        w.dsp.add(k, w.p);
      }
    }
    if (!ok) { if (++failed > 5) { _state = FAILED; break; } delay(5); continue; }
    failed = 0;
    w.dsp.take(w.db);
    portENTER_CRITICAL(&s_mux);
    memcpy(_db, w.db, sizeof(_db));
    for (int c = 0; c < WIDE_BANDS[band].count; c++) _busy[c] = w.dsp.busy(c);
    _quietest = w.dsp.quietest();
    _shown = band;
    _seq++;
    portEXIT_CRITICAL(&s_mux);
    _state = ON;
    // A transmitter next to it: less gain at once, back after ten quiet seconds.
    _stats.loud += cut;
    if (cut) { clean = 0; if (gain > GAIN_LEAST) gain -= 4; } else if (++clean > 200 && gain < WIDE_BANDS[band].gain) { clean = 0; gain += 4; }
    _stats.gain = gain;
    const uint32_t took = millis() - from;
    _stats.ms = (uint16_t)took;
    vTaskDelay(pdMS_TO_TICKS(took + 5 < PICTURE_MS ? PICTURE_MS - took : 5));
  }
  w.rx.end();
}
}  // namespace sdr
#endif
