#if defined(ESP32) && HAS_SDR
#pragma GCC optimize("O3")   // a quarter of a million samples a second
#include "SdrReceiver.h"
#include <Arduino.h>
#include <driver/gpio.h>
#include <driver/gptimer.h>
#include <driver/spi_master.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <freertos/semphr.h>
#include <new>
#include "SweepPlan.h"

// Two tasks. The reader has to be at the chip's 1 KB FIFO within a
// millisecond, every time. WiFi and Bluetooth outrank everything on core 0 and
// hold it longer than that, so it's on core 1 with its timer and its
// interrupts, over the main loop, and does little: SPI by DMA into a ring in
// PSRAM. What the samples are for is the other's, on core 0 below everything
// that has a deadline. Sweeps and scans have no
// stream to keep up with, and the reader does those alone.
//
// Everything on the chip while the tasks run is the reader's. Its reset is on
// the expander, i.e. on an I2C bus of the main loop's, so begin() does the start.

namespace sdr {

static const int FIFO = 1000;          // its size as set below; from here on samples are lost
static const int BLOCK = 2048;         // pairs a block of the ring: 8 ms
static const int BLOCKS = 32;
static const int CHUNK = 512;          // pairs worked on at a time
static const int AUDIO = 8192;         // samples
static const int CUSHION = 2400;       // kept ahead of the player: 150 ms

enum { RESTART = 1 };                  // pull(): samples were lost

// What the receiver itself does to noise, dB a bin (learnShape()): the chip's own, kept from one start to the next.
static EXT_RAM_BSS_ATTR float s_flat[Spectrum::N];   // what each bin is multiplied with to undo the chip's own filter
static bool s_shaped = false;

struct Balloon {                       // RS41's share, in PSRAM but for the receiver
  Rs255 rs;
  Rs41Cal cal;
  uint8_t frame[Rs41Frame::LONG];
  float keep[Rs41Rx::KEEP];
  Sonde now;
  uint32_t frames;
};

struct Slow {                          // in PSRAM
  uint8_t frame[IqPack::SIZE];         // RAW's
  float bins[Spectrum::N];
  // Results
  float cols[Receiver::COLS];
  uint32_t cols_seq;
  char name[9], text[65];
  Station found[Receiver::STATIONS];
  int found_n;
};

struct Receiver::Work {
  Receiver* r;
  Chip chip;
  lr2021_iq_dev dev;
  spi_device_handle_t spi;
  bool bus_up;
  uint8_t *tx, *rx;                    // DMA
  uint32_t at_us;                      // when the FIFO was looked at last ...
  int left;                            // ... and what was left in it
  gptimer_handle_t timer;               // the reader's own, a microsecond a count
  TaskHandle_t reader, worker;
  SemaphoreHandle_t lock, done;        // `done`: given by each task as it leaves
  volatile bool quit, want_scan;
  volatile uint32_t cfg_seq;
  Config cfg;                          // under the lock, as are the results below

  // The ring: written at head, read at tail.
  int16_t* ring;
  uint32_t gen[BLOCKS];                // the tuning a block is from, 0: a step of a sweep:
  struct Step { int64_t mid; uint32_t span; float width; int ffts, gain; } step[BLOCKS];   // no ffts: the sweep is over
  uint32_t tunings;
  volatile uint32_t head, tail;
  int16_t* audio;
  volatile uint32_t ahead, atail;
  bool playing;

  // The worker's (and the reader's during a scan, when nothing comes)
  Demod* demod;
  Rds* rds;
  Spectrum* fft;
  Rs41Rx* rs41;
  Balloon* balloon;
  int16_t iq[2 * CHUNK];
  float mpx[CHUNK];
  int16_t pcm[CHUNK / 15 + 4];

  struct Slow* slow;
  void* room[2];                       // reserve(): where the tasks' stacks will go
};

typedef Receiver::Work Work;

// ── The chip ────────────────────────────────────────────────────────────────
static int busTransfer(void* c, uint8_t* b, size_t n) {
  Work* w = (Work*)c;
  if (n > 1024) return 1;
  memcpy(w->tx, b, n);
  spi_transaction_t t = {};
  t.length = n * 8;
  t.tx_buffer = w->tx;
  t.rx_buffer = w->rx;
  if (spi_device_polling_transmit(w->spi, &t)) return 1;
  memcpy(b, w->rx, n);
  return 0;
}
static int busBusy(void* c) { return gpio_get_level((gpio_num_t)((Work*)c)->chip.busy); }
static int busReset(void* c, bool on) { ((Work*)c)->chip.reset(on); return 0; }
static uint64_t busNow(void*) { return esp_timer_get_time(); }
static void busSleep(void*, unsigned us) { if (us >= 2000) vTaskDelay(pdMS_TO_TICKS(us / 1000) + 1); else delayMicroseconds(us); }

static int put(Work* w, uint16_t op, const uint8_t* a, size_t n) { return w->dev.hal.write(&w->dev, op, a, n); }

static lr2021_iq_rx rxOf(uint32_t hz, uint8_t gain) {
  lr2021_iq_rx r = {};
  r.frequency_hz = hz;
  r.bandwidth_hz = RATE / 4;
  r.gain_step = gain;
  r.boost = 7;
  r.path = LR2021_IQ_PATH_AUTO;
  return r;
}

static int chipOpen(Work* w, uint32_t hz, uint8_t gain) {
  gpio_set_direction((gpio_num_t)w->chip.busy, GPIO_MODE_INPUT);
  spi_bus_config_t c = {};
  c.mosi_io_num = w->chip.mosi;
  c.miso_io_num = w->chip.miso;
  c.sclk_io_num = w->chip.sck;
  c.quadwp_io_num = c.quadhd_io_num = -1;
  c.max_transfer_sz = 1024;
  c.isr_cpu_id = ESP_INTR_CPU_AFFINITY_1;
  if (int e = spi_bus_initialize((spi_host_device_t)w->chip.host, &c, SPI_DMA_CH_AUTO)) return 1000 + e;
  spi_device_interface_config_t d = {};
  d.clock_speed_hz = 16000000;
  d.spics_io_num = w->chip.cs;
  d.queue_size = 1;
  if (int e = spi_bus_add_device((spi_host_device_t)w->chip.host, &d, &w->spi)) {
    spi_bus_free((spi_host_device_t)w->chip.host);
    return 2000 + e;
  }
  w->bus_up = true;
  lr2021_iq_bus b = {};
  b.context = w;
  b.transfer = busTransfer;
  b.busy = busBusy;
  b.reset = busReset;
  b.now_us = busNow;
  b.sleep_us = busSleep;
  const lr2021_iq_rx rx = rxOf(hz, gain);
  return lr2021_iq_dev_open(&w->dev, &b, &w->chip.setup, &rx);
}

// Raw samples into the FIFO, from the modem's second tap, at its full 1 KB.
static int startRaw(Work* w) {
  static const uint8_t ROUTE[] = { 0xFF, 0, 0, 0, 0, 0x0A, 0, 0, 0, 0, 1 }, CLEAR[] = { 0x3F, 0x3F };
  const lr2021_iq_hal& h = w->dev.hal;
  int e = put(w, 0x0290, ROUTE, sizeof(ROUTE));
  if (!e) e = h.write32(&w->dev, 0xF30028, 0x804400);
  if (!e) e = h.write32(&w->dev, 0xF30030, FIFO);
  if (!e) e = put(w, 0x0114, CLEAR, 2);
  if (!e) e = h.receive(&w->dev);
  if (!e) e = h.clear_fifo(&w->dev);
  w->left = 0;
  w->at_us = (uint32_t)esp_timer_get_time();
  return e;
}
static int tune(Work* w, uint32_t hz, uint8_t gain) {
  const lr2021_iq_rx rx = rxOf(hz, gain);
  int e = w->dev.hal.standby(&w->dev);     // or configure() starts it again itself
  if (!e) e = lr2021_iq_dev_configure(&w->dev, &rx);
  return e ? e : startRaw(w);
}
// To a neighbour: the calibration and all else stay.
static int hop(Work* w, uint32_t hz) {
  const lr2021_iq_hal& h = w->dev.hal;
  const uint32_t rom = hz < LR2021_IQ_ROM_MIN_HZ ? LR2021_IQ_ROM_MIN_HZ : hz;
  const uint8_t f[4] = { (uint8_t)(rom >> 24), (uint8_t)(rom >> 16), (uint8_t)(rom >> 8), (uint8_t)rom };
  // Standby with the TCXO running: the driver's own stops it, and every start
  // of it takes 5 ms, waited for on the loop's core.
  const uint8_t xosc = 1;
  int e = put(w, 0x0128, &xosc, 1);
  if (!e) e = put(w, 0x0200, f, 4);
  w->dev.low_word = lr2021_iq_low_word(hz);
  if (!e) e = h.receive(&w->dev);
  w->left = 0;
  w->at_us = (uint32_t)esp_timer_get_time();
  return e ? e : h.clear_fifo(&w->dev);
}

static void sleepUs(Work* w, uint32_t us) {   // finer than a tick
  if (us < 40) { delayMicroseconds(us); return; }
  uint64_t now;
  gptimer_get_raw_count(w->timer, &now);
  gptimer_alarm_config_t a = {};
  a.alarm_count = now + us;
  ulTaskNotifyTake(pdTRUE, 0);
  gptimer_set_alarm_action(w->timer, &a);
  ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(5));
}

// What the FIFO holds, at least `want` bytes, at most `max` (1020): at rx + 2.
// Returns the bytes, 0 when samples were lost, below that an error.
static int pull(Work* w, int want, int max) {
  const uint32_t since = (uint32_t)esp_timer_get_time() - w->at_us;
  if (w->left + (int)since < want) sleepUs(w, want - w->left - since + 8);   // it can't be there yet
  for (int tries = 0; tries < 20; tries++) {
    uint8_t l[2];
    if (int e = w->dev.hal.read(&w->dev, 0x011C, l, 2)) return e < 0 ? e : -e;
    const int level = l[0] << 8 | l[1];
    if (level >= FIFO) return 0;
    w->at_us = (uint32_t)esp_timer_get_time();
    w->left = level;
    if (level < want) { sleepUs(w, want - level + 8); continue; }   // a byte a microsecond
    const int n = (level < max ? level : max) & ~3;
    w->left = level - n;
    memset(w->tx, 0, 4);
    w->tx[1] = 1;
    spi_transaction_t t = {};
    t.length = (n + 2) * 8;
    t.tx_buffer = w->tx;
    t.rx_buffer = w->rx;
    if (spi_device_transmit(w->spi, &t)) return LR2021_IQ_IO;
    return n;
  }
  return LR2021_IQ_TIMEOUT;
}
// `pairs` in a row, after `skip` thrown away. RESTART: some were lost.
static int grab(Work* w, int16_t* out, int pairs, int skip = 0) {
  skip *= 4;
  for (int left = pairs * 4 + skip; left > 0;) {
    const int want = left < 512 ? left : 512;
    const int n = pull(w, want, left < 1020 ? left : 1020);
    if (n < 0) return n;
    if (n == 0) return RESTART;
    const int drop = skip < n ? skip : n;
    skip -= drop;
    if (out) { memcpy(out, w->rx + 2 + drop, n - drop); out += (n - drop) / 2; }
    left -= n;
  }
  return 0;
}

// ── Listening: the worker ───────────────────────────────────────────────────
// Spectrum::N bins to COLS columns, the power that falls to each.
static void columns(const float* bins, float* cols) {
  const float per = (float)Spectrum::N / Receiver::COLS;
  for (int c = 0; c < Receiver::COLS; c++) {   // to dB
    const float from = c * per, to = from + per;
    float p = 0;
    for (int b = (int)from; b < to && b < Spectrum::N; b++) {
      const float lo = b > from ? b : from, hi = b + 1 < to ? b + 1 : to;
      p += bins[b] * (hi - lo);
    }
    cols[c] = powerDb(p / per);
  }
}
static int halfWidth(Mode m) { return m == WFM ? 75000 : m == NFM ? 6000 : m == RS41 ? 3000 : 4500; }

// A balloon's frame came: put right, taken apart.
static void sondeFrame(Work* w, int len) {
  Balloon& b = *w->balloon;
  Sonde s = b.now;
  const int fixed = Rs41Frame::correct(b.rs, b.frame, len);
  if (!Rs41Frame::parse(b.frame, len, s.fix, &b.cal)) return;
  s.fix.fixed = (uint8_t)(fixed < 0 ? 255 : fixed);
  if (!b.cal.celsius(s.celsius)) s.celsius = NAN;
  memcpy(s.model, b.cal.model(), b.cal.model()[0] ? 10 : 1);
  s.model[10] = '\0';
  s.set_hz = b.cal.hz();
  s.off_hz = w->rs41->offset();
  s.ms = millis();
  xSemaphoreTake(w->lock, portMAX_DELAY);
  b.now = s;
  b.frames++;
  xSemaphoreGive(w->lock);
}

// The gain is chosen here, the highest step at which nothing clips, and taken off
// again in the spectrum. The chip's own choice keeps what the last place needed:
// a strong station come to the middle was overdriven, 10 dB more noise in it, and
// at rest it goes 3 to 11 dB too low for a strong one's sound. Below step 12 the
// receiver's noise drowns in the 16 bits'. (dB as measured on an X2.)
static const struct { uint8_t step; float db; } GAINS[] = { { 13, 0 }, { 12, -6.5f }, { 11, -17 }, { 10, -22.7f }, { 8, -28.1f }, { 6, -38.2f }, { 4, -49.2f }, { 2, -60.8f } };
static const int GAIN_N = sizeof(GAINS) / sizeof(GAINS[0]), CLIPS = 24000;

// A gathered piece's powers, its gain taken off, to slow->bins.
static void transform(Work* w, const int16_t* from, int ffts, int gain) {
  w->fft->clear();
  for (int i = 0; i < ffts; i++) { memcpy(w->iq, from + i * 2 * Spectrum::N, sizeof(w->iq)); w->fft->add(w->iq); }
  w->fft->take(w->slow->bins);
  if (gain >= 0) { const float k = dbPower(-GAINS[gain].db); for (float& b : w->slow->bins) b *= k; }
}
// A sweep's step to its columns.
static void stepDone(Work* w, const int16_t* from, const Work::Step& s) {
  if (!s.ffts) {
    xSemaphoreTake(w->lock, portMAX_DELAY);
    w->slow->cols_seq++;
    xSemaphoreGive(w->lock);
    return;
  }
  transform(w, from, s.ffts, s.gain);
  const float* bins = w->slow->bins;
  xSemaphoreTake(w->lock, portMAX_DELAY);
  if (w->cfg.span != s.span) { xSemaphoreGive(w->lock); return; }
  const float per = (float)s.span / Receiver::COLS, mid = (float)(s.mid - ((int64_t)w->cfg.hz - s.span / 2));   // tuned on meanwhile: where it is now
  for (int k = (int)floorf((mid - s.width / 2) / per); k < Receiver::COLS && k * per < mid + s.width / 2; k++) {
    if (k < 0) continue;
    // The strongest bin a column covers: a narrow carrier has to show.
    const float f0 = (k * per - mid) * Spectrum::N / RATE + Spectrum::N / 2, f1 = f0 + per * Spectrum::N / RATE;
    float top = 1e-20f;
    for (int b = (int)f0; b <= (int)f1; b++) if (b >= 0 && b < Spectrum::N && bins[b] * s_flat[b] > top) top = bins[b] * s_flat[b];
    w->slow->cols[k] = powerDb(top);
  }
  xSemaphoreGive(w->lock);
}

static void work(void* arg) {
  Work* w = (Work*)arg;
  uint32_t gen = 0;
  int chunk = 0, squelch = 0, gain = -1;
  bool balloon = false, raw = false;
  uint32_t hz = 0;
  float power = 0;                       // the sound's, since the last picture
  int sounds = 0;
  uint32_t busy_us = 0, since = micros();
  float cols[Receiver::COLS];
  while (!w->quit) {
    if (w->tail == w->head) { ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(50)); continue; }
    const uint32_t t0 = micros();
    const int at = w->tail % BLOCKS;
    if (!w->gen[at]) { stepDone(w, w->ring + at * BLOCK * 2, w->step[at]); w->tail = w->tail + 1; continue; }
    if (w->step[at].gain != gain) {      // a picture is of one gain
      gain = w->step[at].gain;
      w->fft->clear();
      chunk = 0;
    }
    if (w->gen[at] != gen) {
      gen = w->gen[at];
      xSemaphoreTake(w->lock, portMAX_DELAY);
      const Config c = w->cfg;
      w->slow->name[0] = w->slow->text[0] = '\0';
      memset(&w->balloon->now, 0, sizeof(Sonde));
      w->balloon->frames = 0;
      xSemaphoreGive(w->lock);
      balloon = c.mode == RS41;
      raw = c.mode == RAW;
      hz = c.hz;
      if (raw) {}
      else if (balloon) w->rs41->begin(w->balloon->keep);
      else w->demod->begin(c.mode);
      squelch = c.mode == NFM || c.mode == AM ? c.squelch : 0;
      w->demod->squelch(squelch == 0);
      w->r->markOpen(squelch == 0);
      w->rds->reset();
      w->fft->clear();
      chunk = 0;
    }
    const int16_t* src = w->ring + at * BLOCK * 2;
    for (int i = 0; i < BLOCK; i += CHUNK) {
      memcpy(w->iq, src + i * 2, sizeof(w->iq));
      const bool wide = !balloon && !raw && w->demod->mode() == WFM;
      if (raw) w->r->raw(w->iq, hz, w->slow->frame);
      else if (balloon) { if (const int len = w->rs41->run(w->iq, CHUNK, w->balloon->frame)) sondeFrame(w, len); }
      else {
        const int fill = (int)(w->ahead - w->atail);
        float t = (fill - CUSHION) / (float)CUSHION;
        w->demod->trim = 1 + 0.003f * (t > 1 ? 1 : t < -1 ? -1 : t);
        const int n = w->demod->run(w->iq, CHUNK, w->pcm, wide ? w->mpx : nullptr);
        for (int k = 0; k < n; k++) power += (float)w->pcm[k] * w->pcm[k];
        sounds += n;
        for (int k = 0; k < n && (int)(w->ahead - w->atail) < AUDIO; k++) { w->audio[w->ahead % AUDIO] = w->pcm[k]; w->ahead = w->ahead + 1; }
        if (wide) w->rds->run(w->mpx, CHUNK);
      }
      // ~20 pictures a second. RAW: 5, as many as its screen draws -- the blocks
      // go out by this task's hand, 488 a second of the 600 the port can take.
      const int slower = raw ? 4 : 1;
      if (chunk % (3 * slower) == 0) w->fft->add(w->iq);
      if (++chunk < 24 * slower) continue;
      chunk = 0;
      w->r->markLevel(sounds ? sqrtf(power / sounds) / 32768 : 0);
      power = sounds = 0;
      w->fft->take(w->slow->bins);
      const float by = gain >= 0 ? dbPower(-GAINS[gain].db) : 1;
      for (int b = 0; b < Spectrum::N; b++) w->slow->bins[b] *= s_flat[b] * by;   // or noise alone would be 13 dB "over the noise"
      columns(w->slow->bins, cols);
      const float snr = snrDb(w->slow->bins, halfWidth(raw ? RAW : balloon ? RS41 : w->demod->mode()));
      if (squelch) {
        const bool open = snr > (w->r->open() ? squelch - 2 : squelch);
        w->demod->squelch(open);
        w->r->markOpen(open);
      }
      xSemaphoreTake(w->lock, portMAX_DELAY);
      if (w->cfg.hz == hz && !w->cfg.span) {   // or it's of where it was tuned to before
        memcpy(w->slow->cols, cols, sizeof(cols));
        w->slow->cols_seq++;
      }
      if (wide) {
        strcpy(w->slow->name, w->rds->name());
        strcpy(w->slow->text, w->rds->text());
        if (w->slow->name[0]) for (int k = 0; k < w->slow->found_n; k++) if (w->slow->found[k].hz == w->cfg.hz) strcpy(w->slow->found[k].name, w->slow->name);
      }
      xSemaphoreGive(w->lock);
      w->r->markSignal(snr, wide && w->rds->pilot());
    }
    w->tail = w->tail + 1;
    const uint32_t now = micros();
    busy_us += now - t0;
    if (now - since > 1000000) { w->r->markLoad((uint64_t)busy_us * 100 / (now - since)); busy_us = 0; since = now; }
  }
  xSemaphoreGive(w->done);
  vTaskDelete(nullptr);
}

// ── The reader ──────────────────────────────────────────────────────────────
static const int SETTLE = 192;           // pairs thrown away after a hop
static const int FAR = 20000000;         // hopped this far at most without the calibration done again
// Down at once, up when half a second's loudest would still fit.
struct Gain {
  int at;                                // in GAINS; -1: somebody's own choice
  int top = 0, pairs = 0, wait = 0;
  explicit Gain(const Config& c) : at(c.gain ? -1 : 0) {}
  uint8_t step(const Config& c) const { return at < 0 ? c.gain : GAINS[at].step; }
  bool hear(const int16_t* iq, int n) {  // true: another step
    if (at < 0) return false;
    if (wait > 0) { wait -= n; return false; }   // from before the last one
    for (int i = 0; i < 2 * n; i++) { const int v = abs(iq[i]); if (v > top) top = v; }
    pairs += n;
    if (top > CLIPS && at < GAIN_N - 1) at += top > 32000 && at < GAIN_N - 2 ? 2 : 1;
    else if (pairs < RATE / 2) return false;
    else {
      const bool up = at > 0 && top * powf(10, (GAINS[at - 1].db - GAINS[at].db) / 20) < CLIPS * 0.6f;
      top = pairs = 0;
      if (!up) return false;
      at--;
    }
    top = pairs = 0;
    wait = SETTLE + FIFO / 4;
    return true;
  }
};

static int listen(Work* w, Config c, uint32_t seq) {
  Gain gain(c);
  if (int e = tune(w, c.hz, gain.step(c))) return e;
  const uint32_t start = c.hz;
  w->tunings++;
  int have = 0;                          // bytes in the block at head
  while (!w->quit && !w->want_scan) {
    if (w->cfg_seq != seq) {
      xSemaphoreTake(w->lock, portMAX_DELAY);
      const Config n = w->cfg;
      const uint32_t s = w->cfg_seq;
      xSemaphoreGive(w->lock);
      if (n.span || llabs((int64_t)n.hz - start) > FAR) return 0;
      const bool moved = n.hz != c.hz, other = moved || n.mode != c.mode || n.squelch != c.squelch;
      if (moved || n.gain != c.gain) {   // the gain alone: without a break in the sound
        gain = Gain(n);
        const uint8_t g = gain.step(n);
        if (int e = put(w, 0x021A, &g, 1)) return e;
      }
      if (moved) if (int e = hop(w, n.hz)) return e;   // near: a millisecond, and a picture between two steps of a held key
      if (other) { w->tunings++; have = 0; }
      c = n;
      seq = s;
    }
    const int n = pull(w, 400, 1020);
    if (n < 0) return n;
    if (n == 0) {                        // too late: anew, whole pairs again
      w->r->countLost();
      have = 0;
      if (int e = hop(w, c.hz)) return e;
      continue;
    }
    for (int off = 0; off < n;) {
      const int k = n - off < BLOCK * 4 - have ? n - off : BLOCK * 4 - have;
      if (!have) w->step[w->head % BLOCKS].gain = gain.at;
      memcpy((uint8_t*)(w->ring + (w->head % BLOCKS) * BLOCK * 2) + have, w->rx + 2 + off, k);
      off += k;
      have += k;
      if (have < BLOCK * 4) break;
      have = 0;
      w->gen[w->head % BLOCKS] = w->tunings;
      if (w->head - w->tail < BLOCKS - 1) { w->head = w->head + 1; xTaskNotifyGive(w->worker); } else w->r->countLate();
    }
    if (gain.hear((const int16_t*)(w->rx + 2), n / 4)) {
      const uint8_t g = gain.step(c);
      if (int e = put(w, 0x021A, &g, 1)) return e;
    }
  }
  return 0;
}

static const int HOP = 200000;           // of RATE, the flat middle


// ffts * Spectrum::N pairs from there, at the most gain nothing clips at: `gain`,
// a place in GAINS, is where to begin and what it was; -1: as it is.
static int gather(Work* w, uint32_t hz, int16_t* out, int ffts, int& gain) {
  for (int tries = 0; tries < 4 + GAIN_N; tries++) {
    int e = gain >= 0 ? put(w, 0x021A, &GAINS[gain].step, 1) : 0;
    if (!e) e = hop(w, hz);
    if (!e) e = grab(w, out, ffts * Spectrum::N, SETTLE);   // all of it first: the FIFO doesn't wait for a transform
    if (e == RESTART) continue;
    if (e) return e;
    if (gain >= 0 && gain < GAIN_N - 1) {
      int top = 0;
      for (int i = 0; i < ffts * Spectrum::N * 2; i++) { const int v = abs(out[i]); if (v > top) top = v; }
      if (top > CLIPS) { gain += top > 32000 ? 2 : 1; if (gain >= GAIN_N) gain = GAIN_N - 1; continue; }
    }
    return 0;
  }
  return LR2021_IQ_TIMEOUT;
}
// Its powers in slow->bins, worked out here: the worker has nothing to do meanwhile.
static int spectrumAt(Work* w, uint32_t hz, int ffts, int gain) {
  const int e = gather(w, hz, w->ring, ffts, gain);
  if (!e) transform(w, w->ring, ffts, gain);
  return e;
}

// The receiver's filter rounds every hop off, and its own offset stands in the
// middle: both are the chip's, so they're learnt once from noise and taken off.
// 24 places in a quiet band, the median of each bin over them.
static int learnShape(Work* w) {
  static const int SPOTS = 24, N = Spectrum::N;
  static const uint32_t FROM = 300000000, STEP = 1370000;
  if (int e = tune(w, FROM, GAINS[0].step)) return e;
  float* all = (float*)(w->ring + 8 * N * 2);          // past what spectrumAt() uses
  for (int s = 0; s < SPOTS; s++) {
    if (w->quit) return 0;
    if (int e = spectrumAt(w, FROM + s * STEP, 3, 0)) return e;
    memcpy(all + s * N, w->slow->bins, sizeof(w->slow->bins));
  }
  float* mid = all + SPOTS * N;
  for (int b = 0; b < N; b++) {
    float v[SPOTS];
    for (int s = 0; s < SPOTS; s++) {                  // sorted in
      float x = all[s * N + b];
      int k = s;
      for (; k > 0 && v[k - 1] > x; k--) v[k] = v[k - 1];
      v[k] = x;
    }
    mid[b] = (v[SPOTS / 2 - 1] + v[SPOTS / 2]) * 0.5f;
  }
  float mean = 0;
  for (int b = 0; b < N; b++) {
    float s = 0;
    int n = 0;
    const int by = abs(b - N / 2) < 6 ? 0 : 3;         // the offset is a few bins wide: as it is
    for (int k = b - by; k <= b + by; k++) if (k >= 0 && k < N) { s += mid[k]; n++; }
    s_flat[b] = n / s;
    if (b >= N / 4 && b < 3 * N / 4) mean += s / n / (N / 2);
  }
  for (float& v : s_flat) v *= mean;
  s_shaped = true;
  return 0;
}

// One of a sweep's steps, its pairs at the ring's head, to the worker on the other core.
static void hand(Work* w, const Work::Step& s) {
  w->step[w->head % BLOCKS] = s;
  w->gen[w->head % BLOCKS] = 0;
  w->head = w->head + 1;
  xTaskNotifyGive(w->worker);
  while (w->head - w->tail >= BLOCKS - 1 && !w->quit) vTaskDelay(1);
}
static int sweep(Work* w, Config c, uint32_t seq) {
  if (!s_shaped) if (int e = learnShape(w)) return e;
  if (int e = tune(w, c.hz, c.gain ? c.gain : GAINS[0].step)) return e;
  const uint32_t start = c.hz;
  const int hops = (c.span + HOP - 1) / HOP, ffts = c.span > 2000000 ? 1 : 2;
  SweepPlan plan;
  plan.begin(c.hz, c.span, hops);
  uint32_t t0 = millis();
  while (!w->quit && !w->want_scan) {
    if (w->cfg_seq != seq) {             // tuned along: on it goes
      xSemaphoreTake(w->lock, portMAX_DELAY);
      const Config n = w->cfg;
      seq = w->cfg_seq;
      xSemaphoreGive(w->lock);
      if (n.span != c.span || n.gain != c.gain || llabs((int64_t)n.hz - start) > FAR) return 0;
      c = n;
      plan.move(c.hz);
    }
    if (w->r->held()) { vTaskDelay(pdMS_TO_TICKS(10)); continue; }
    const int64_t hz = plan.next();
    if (hz >= MIN_HZ && hz <= MAX_HZ) {
      int gain = c.gain ? -1 : 0;
      if (int e = gather(w, (uint32_t)hz, w->ring + (w->head % BLOCKS) * BLOCK * 2, ffts, gain)) return e;
      hand(w, { hz, c.span, (float)c.span / hops, ffts, gain });
    }
    if (!plan.round()) continue;
    hand(w, {});
    w->r->markSweep(millis() - t0);
    vTaskDelay(1);
    t0 = millis();
  }
  return 0;
}

// Broadcast FM: the power on every channel, the gain taken off so they compare; the
// ones that stand out, then, are listened to for a stereo pilot.
static const int SCAN_GAIN = 2;            // in GAINS: more, and a strong station shows up where there's none
static int scanFm(Work* w) {
  static const int CH = (FM_HI - FM_LO) / FM_STEP + 1;
  static EXT_RAM_BSS_ATTR float p[CH];
  if (int e = tune(w, FM_LO, GAINS[SCAN_GAIN].step)) return e;
  for (int i = 0; i < CH && !w->quit; i++) {
    if (int e = spectrumAt(w, FM_LO + i * FM_STEP, 3, SCAN_GAIN)) return e;
    float s = 0;
    const int h = 50000LL * Spectrum::N / RATE;
    for (int b = Spectrum::N / 2 - h; b <= Spectrum::N / 2 + h; b++) s += w->slow->bins[b];
    p[i] = powerDb(s / (2 * h + 1));
    w->r->markProgress(i * 60 / CH);
    if (i % 16 == 15) vTaskDelay(1);
  }
  // The noise: a level a fifth of the channels are under.
  float floor = 0;
  { int best = 1 << 30; for (int i = 0; i < CH; i++) { int under = 0; for (int k = 0; k < CH; k++) if (p[k] < p[i]) under++; const int off = abs(under - CH / 5); if (off < best) { best = off; floor = p[i]; } } }
  static EXT_RAM_BSS_ATTR Station found[Receiver::STATIONS];   // not on the stack: a quarter of it
  int n = 0, seen = 0, total = 0;
  // A strong one's skirts reach the channels next to it: only the best of five.
  auto peak = [&](int i) {
    if (p[i] <= floor + 7) return false;
    for (int k = 1; k <= 2; k++) if ((i >= k && p[i] < p[i - k]) || (i + k < CH && p[i] <= p[i + k])) return false;
    return true;
  };
  static const int LOOK = 32 * CHUNK;              // 65 ms
  static EXT_RAM_BSS_ATTR PilotLook pilot;
  for (int i = 0; i < CH; i++) if (peak(i)) total++;
  for (int i = 0; i < CH && !w->quit && n < Receiver::STATIONS; i++) {
    if (!peak(i)) continue;
    const uint32_t hz = FM_LO + i * FM_STEP;
    int e = hop(w, hz);
    pilot.begin();
    w->demod->begin(WFM);
    for (int tries = 0; !e && tries < 4; tries++) {
      e = grab(w, nullptr, 2500);
      if (!e) e = grab(w, w->ring, LOOK);
      if (e != RESTART) break;
      e = hop(w, hz);
    }
    if (e < 0) return e;
    for (int k = 0; k < LOOK / CHUNK; k++) {
      memcpy(w->iq, w->ring + k * CHUNK * 2, sizeof(w->iq));
      w->demod->run(w->iq, CHUNK, w->pcm, w->mpx);
      pilot.run(w->mpx, CHUNK);
    }
    if (pilot.there() || p[i] > floor + 22) { found[n] = { hz, (uint8_t)(p[i] - floor), "" }; n++; }
    w->r->markProgress(60 + ++seen * 40 / (total ? total : 1));
    vTaskDelay(1);
  }
  if (w->quit) return 0;
  xSemaphoreTake(w->lock, portMAX_DELAY);
  for (int i = 0; i < n; i++) for (int k = 0; k < w->slow->found_n; k++) if (w->slow->found[k].hz == found[i].hz) strcpy(found[i].name, w->slow->found[k].name);
  memcpy(w->slow->found, found, n * sizeof(Station));
  w->slow->found_n = n;
  xSemaphoreGive(w->lock);
  return 0;
}

static bool wake(gptimer_handle_t, const gptimer_alarm_event_data_t*, void* task) {
  BaseType_t woken = pdFALSE;
  vTaskNotifyGiveFromISR((TaskHandle_t)task, &woken);
  return woken == pdTRUE;
}
static bool timerStart(Work* w) {   // from the reader: the interrupt comes to the core it's made on
  gptimer_config_t c = {};
  c.clk_src = GPTIMER_CLK_SRC_DEFAULT;
  c.direction = GPTIMER_COUNT_UP;
  c.resolution_hz = 1000000;
  if (gptimer_new_timer(&c, &w->timer)) { w->timer = nullptr; return false; }
  gptimer_event_callbacks_t cb = {};
  cb.on_alarm = wake;
  if (!gptimer_register_event_callbacks(w->timer, &cb, xTaskGetCurrentTaskHandle()) && !gptimer_enable(w->timer)) {
    if (!gptimer_start(w->timer)) return true;
    gptimer_disable(w->timer);
  }
  gptimer_del_timer(w->timer);
  w->timer = nullptr;
  return false;
}
static void timerStop(Work* w) {
  if (!w->timer) return;
  gptimer_stop(w->timer);
  gptimer_disable(w->timer);
  gptimer_del_timer(w->timer);
}

static void read(void* arg) {
  Work* w = (Work*)arg;
  spi_device_acquire_bus(w->spi, portMAX_DELAY);
  int failed = 0;
  if (!timerStart(w)) { w->r->markError(Receiver::NO_MEMORY); w->r->markState(FAILED); while (!w->quit) vTaskDelay(pdMS_TO_TICKS(20)); }
  while (!w->quit) {
    xSemaphoreTake(w->lock, portMAX_DELAY);
    const Config c = w->cfg;
    const uint32_t seq = w->cfg_seq;
    xSemaphoreGive(w->lock);
    int e;
    if (w->want_scan) {
      while (w->tail != w->head && !w->quit) vTaskDelay(1);   // the worker's done with what they share
      w->r->markState(SCANNING);
      e = scanFm(w);
      w->want_scan = false;
    } else if (c.span) {
      while (w->tail != w->head && !w->quit) vTaskDelay(1);
      w->r->markState(SWEEPING);
      e = sweep(w, c, seq);
    } else {
      e = 0;
      if (!s_shaped) {
        while (w->tail != w->head && !w->quit) vTaskDelay(1);
        e = learnShape(w);
      }
      w->r->markState(LISTENING);
      if (!e) e = listen(w, c, seq);
    }
    if (!e) { failed = 0; continue; }
    w->r->markError(e);
    if (++failed < 5) { vTaskDelay(pdMS_TO_TICKS(20)); continue; }
    w->r->markState(FAILED);
    while (!w->quit) vTaskDelay(pdMS_TO_TICKS(20));
  }
  timerStop(w);
  w->dev.hal.standby(&w->dev);
  spi_device_release_bus(w->spi);
  xSemaphoreGive(w->done);
  vTaskDelete(nullptr);
}

// Measured, FM with RDS and the spectrum: 2.8 KB used of the worker's, 1.8 KB of the reader's.
static const uint32_t WORK_STACK = 4608, READ_STACK = 3072;

// ── From the main loop ──────────────────────────────────────────────────────
// In pieces: the internal RAM is in pieces too. What's worked on all the time
// is there if it fits and leaves KEEP_FREE to the rest of the firmware (the
// player's DMA, Bluetooth), in PSRAM if not.
static const size_t KEEP_FREE = 12 * 1024;
template <class T> static T* make() {
  void* m = nullptr;
  if (heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) >= sizeof(T) + KEEP_FREE)
    m = heap_caps_malloc(sizeof(T), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (!m) m = heap_caps_malloc(sizeof(T), MALLOC_CAP_SPIRAM);
  return m ? new (m) T() : nullptr;
}

static void release(Work* w) {
  if (w->bus_up) {
    spi_bus_remove_device(w->spi);
    spi_bus_free((spi_host_device_t)w->chip.host);
  }
  if (w->lock) vSemaphoreDelete(w->lock);
  if (w->done) vSemaphoreDelete(w->done);
  heap_caps_free(w->tx);
  heap_caps_free(w->rx);
  heap_caps_free(w->ring);
  heap_caps_free(w->audio);
  heap_caps_free(w->demod);            // nothing in them to destruct
  heap_caps_free(w->rds);
  heap_caps_free(w->fft);
  heap_caps_free(w->rs41);
  heap_caps_free(w->balloon);
  heap_caps_free(w->slow);
  for (void* p : w->room) heap_caps_free(p);
  heap_caps_free(w);
}

// Everything it runs on at once, so a screen opens only with a receiver to go
// with it, and nothing's left to find half way through a start.
bool Receiver::reserve() {
  if (_kept) return true;
  void* mem = heap_caps_calloc(1, sizeof(Work), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (!mem) return false;
  Work* w = new (mem) Work();
  w->slow = (Slow*)heap_caps_calloc(1, sizeof(Slow), MALLOC_CAP_SPIRAM);
  w->r = this;
  w->tx = (uint8_t*)heap_caps_calloc(1, 1024, MALLOC_CAP_DMA);
  w->rx = (uint8_t*)heap_caps_calloc(1, 1024, MALLOC_CAP_DMA);
  w->ring = (int16_t*)heap_caps_malloc(BLOCKS * BLOCK * 4, MALLOC_CAP_SPIRAM);
  w->audio = (int16_t*)heap_caps_malloc(AUDIO * 2, MALLOC_CAP_SPIRAM);
  w->lock = xSemaphoreCreateMutex();
  w->done = xSemaphoreCreateCounting(2, 0);
  // The tasks' stacks can only be internal: their room is held while the rest
  // takes what it would like.
  for (int i = 0; i < 2; i++) w->room[i] = heap_caps_malloc((i ? READ_STACK : WORK_STACK) + 64, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  w->demod = make<Demod>();
  w->rds = make<Rds>();
  w->fft = make<Spectrum>();
  w->rs41 = make<Rs41Rx>();
  void* b = heap_caps_calloc(1, sizeof(Balloon), MALLOC_CAP_SPIRAM);
  w->balloon = b ? new (b) Balloon() : nullptr;
  if (!w->room[0] || !w->room[1] || !w->demod || !w->rds || !w->fft || !w->rs41 || !w->balloon || !w->slow || !w->tx || !w->rx || !w->ring || !w->audio || !w->lock || !w->done) {
    release(w);
    return false;
  }
  _kept = w;
  return true;
}
void Receiver::unreserve() {
  if (_kept) release(_kept);
  _kept = nullptr;
}

bool Receiver::begin(const Config& c) {
  if (_w || _air) { set(c); return true; }
  if (_starting) return false;
  _stats = {};
  if (c.mode == AIR) {
    unreserve();
    if (!air_chip_take()) return false;
    _air = true;
    _proto = c.air;
    if (tuneAir(c)) return true;
    end();
    giveBack();
    return false;
  }
  if (!reserve()) { _stats.err = NO_MEMORY; return false; }
  Work* w = _kept;
  if (!sdr_chip_take(w->chip)) return false;   // a packet on its way: asked again in a moment
  _kept = nullptr;
  w->cfg = c;
  for (float& v : w->slow->cols) v = UNSEEN;
  _snr = 0;
  _pilot = false;
  _progress = 0;
  _stats.err = chipOpen(w, c.hz, c.gain);
  int tasks = 0;
  for (void*& p : w->room) { heap_caps_free(p); p = nullptr; }   // the stacks go there
  if (!_stats.err && xTaskCreatePinnedToCore(work, "sdr_work", WORK_STACK, w, 3, &w->worker, 0) == pdPASS) {
    tasks++;
    if (xTaskCreatePinnedToCore(read, "sdr_read", READ_STACK, w, 19, &w->reader, 1) == pdPASS) tasks++;
  }
  if (tasks == 2) { _w = w; return true; }
  if (!_stats.err) _stats.err = NO_MEMORY;   // for a stack
  w->quit = true;
  while (tasks--) xSemaphoreTake(w->done, portMAX_DELAY);
  release(w);
  sdr_chip_reset();
  _started = false;
  giveBack();
  _state = OFF;
  return false;
}

void Receiver::end() {
  if (_air) { _air = false; startBack(); return; }
  Work* w = _w;
  if (!w) return;
  _w = nullptr;                        // audio() is out within a buffer: the player was stopped first
  w->quit = true;
  xSemaphoreTake(w->done, portMAX_DELAY);
  xSemaphoreTake(w->done, portMAX_DELAY);
  vTaskDelay(pdMS_TO_TICKS(20));
  release(w);
  startBack();
}
void Receiver::startBack() {
  _state = OFF;
  sdr_chip_reset();
  _started = false;
  _starting = true;
  if (xTaskCreatePinnedToCore(startTask, "sdr_back", 4096, this, 1, nullptr, 0) != pdPASS) _starting = false;   // giveBack() does it
}
void Receiver::startTask(void* arg) {
  Receiver* r = (Receiver*)arg;
  r->_started = sdr_chip_start();
  r->_starting = false;
  vTaskDelete(nullptr);
}
bool Receiver::giveBack() {
  while (_starting) vTaskDelay(pdMS_TO_TICKS(5));
  if (!_started) _started = sdr_chip_start();
  for (int i = 0; i < 2 && !_started; i++) {
    sdr_chip_reset();
    _started = sdr_chip_start();
  }
  sdr_chip_back();
  return _started;
}

// The chip's own modems: no tasks, the loop asks for what came (aircraft()).
bool Receiver::tuneAir(const Config& c) {
  _stats.err = air_chip_hear(c.air);
  _state = _stats.err ? FAILED : LISTENING;
  return !_stats.err;
}
bool Receiver::aircraft(air::Report& out, float& rssi) {
  if (!_air || _state != LISTENING) return false;
  uint8_t b[256];
  for (int i = 0; i < 9; i++) {        // ADS-B: a few of noise may stand before it
    const int n = air_chip_read(b, sizeof(b), rssi);
    if (n <= 0) return false;
    _stats.late++;                     // came at all, readable or not
    if (_proto != air::ADSB) return _proto == air::ADSL ? air::Adsl::read(b, n, out) : air::Fanet::read(b, n, out);
    if (air::Adsb::read(b, n, out)) return true;
  }
  return false;
}

void Receiver::set(const Config& c) {
  if (_air) { _proto = c.air; tuneAir(c); return; }
  if (!_w) return;
  xSemaphoreTake(_w->lock, portMAX_DELAY);
  Slow& s = *_w->slow;
  if (c.span != _w->cfg.span) for (float& v : s.cols) v = UNSEEN;
  else moveColumns(s.cols, COLS, _w->cfg.hz, c.hz, c.span ? c.span : (uint32_t)RATE, UNSEEN);
  _w->cfg = c;
  _w->cfg_seq = _w->cfg_seq + 1;
  xSemaphoreGive(_w->lock);
}
void Receiver::scan() { if (_w && !_w->want_scan) { _progress = 0; _state = SCANNING; _w->want_scan = true; } }

uint32_t Receiver::spectrum(float* db) {
  if (!_w) return 0;
  xSemaphoreTake(_w->lock, portMAX_DELAY);
  memcpy(db, _w->slow->cols, sizeof(_w->slow->cols));
  const uint32_t seq = _w->slow->cols_seq;
  xSemaphoreGive(_w->lock);
  return seq;
}
void Receiver::rds(char name[9], char text[65]) {
  name[0] = text[0] = '\0';
  if (!_w) return;
  xSemaphoreTake(_w->lock, portMAX_DELAY);
  strcpy(name, _w->slow->name);
  strcpy(text, _w->slow->text);
  xSemaphoreGive(_w->lock);
}
uint32_t Receiver::sonde(Sonde& out) {
  if (!_w) return 0;
  xSemaphoreTake(_w->lock, portMAX_DELAY);
  out = _w->balloon->now;
  const uint32_t n = _w->balloon->frames;
  xSemaphoreGive(_w->lock);
  return n;
}
void Receiver::known(const Station* s, int n) {
  if (!_w) return;
  xSemaphoreTake(_w->lock, portMAX_DELAY);
  _w->slow->found_n = n < STATIONS ? n : STATIONS;
  memcpy(_w->slow->found, s, _w->slow->found_n * sizeof(Station));
  xSemaphoreGive(_w->lock);
}
int Receiver::stations(Station* out, int max) {
  if (!_w) return 0;
  xSemaphoreTake(_w->lock, portMAX_DELAY);
  const int n = _w->slow->found_n < max ? _w->slow->found_n : max;
  memcpy(out, _w->slow->found, n * sizeof(Station));
  xSemaphoreGive(_w->lock);
  return n;
}
int Receiver::audio(int16_t* out, int n) {
  Work* w = _w;
  if (!w) return 0;
  const int fill = (int)(w->ahead - w->atail);
  if (!w->playing) { if (fill < CUSHION) return 0; w->playing = true; }
  if (fill < n) { w->playing = false; n = fill; }
  for (int i = 0; i < n; i++) out[i] = w->audio[(w->atail + i) % AUDIO];
  w->atail = w->atail + n;
  return n;
}

}  // namespace sdr
#endif
