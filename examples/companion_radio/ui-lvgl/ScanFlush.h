#pragma once
// A picture that never tears (-D UI_FLUSH_SCAN), on a panel that says which of
// its lines it is showing. Held sideways, such a panel is shown from left to
// right (or right to left, SCAN_LEFT), while LVGL draws in strips from the top: sent as drawn, every strip
// crosses the line being shown, half of it old. So a frame is put together
// here, turned as the panel's memory lies, and sent in one go in the panel's
// own order, right behind the line it shows (or well ahead of it).
//
// Two pictures: a task on the other core sends one while the next frame goes
// into the other, so sending costs the loop nothing. What the last frame
// changed is brought over first, but for what the new one draws anyway.
//
// The board's panel has SCAN_LINES, SCAN_US, SCAN_LEFT, WRITE_HZ (bits a second),
// PIECE_US (what each STEP lines may take besides),
// scanLine(), ownLines(), flushStart() and flushSleep()
// (variants/meshpager-x2/MeshPagerX2Display.h, wio-tracker-l2/WioTrackerL2Display.h).
//
// Single-TU fragment: included by LvglPort.h, in namespace lvport.

namespace scanfl {

static const int STEP = 12;                      // lines sent at once
static uint16_t* s_pic[2] = {};                  // the panel's memory, line by line
static uint8_t* s_out[2] = {};                   // what the DMA reads
static int s_draw = 0;                           // the picture being drawn
static int s_w = 0, s_h = 0;                     // the screen as held: s_w lines of s_h px
using boxcut::Box;                               // as held
struct Boxes {
  Box b[12];
  int n = 0;
  void add(const lv_area_t* a) {
    if (n && b[n - 1].x1 == a->x1 && b[n - 1].x2 == a->x2 && b[n - 1].y2 + 1 == a->y1) { b[n - 1].y2 = a->y2; return; }   // the next strip
    const Box c = { (int16_t)a->x1, (int16_t)a->y1, (int16_t)a->x2, (int16_t)a->y2 };
    if (n < 12) { b[n++] = c; return; }
    Box& l = b[n - 1];
    l = { LV_MIN(l.x1, c.x1), LV_MIN(l.y1, c.y1), LV_MAX(l.x2, c.x2), LV_MAX(l.y2, c.y2) };
  }
};
static Boxes s_new;                              // drawn in this frame
static Boxes s_going;                            // the one handed over: read only once it is
static TaskHandle_t s_task = nullptr;
static SemaphoreHandle_t s_free = nullptr;       // nothing is being sent

static bool on() { return s_task != nullptr; }

// The panel's lines a box covers and where it begins on them. Its first line is
// the screen's left edge read from the bottom up, or with SCAN_LEFT the right
// edge from the top down.
static const bool LEFT = std::remove_reference<decltype(display.panel())>::type::SCAN_LEFT;
static int firstLine(const Box& b) { return LEFT ? s_w - 1 - b.x2 : b.x1; }
static int lastLine(const Box& b) { return LEFT ? s_w - 1 - b.x1 : b.x2; }
static int along(const Box& b) { return LEFT ? b.y1 : s_h - 1 - b.y2; }

#ifdef SOLO_TEST_HOOKS
static uint32_t s_sent = 0, s_torn = 0, s_send_us = 0, s_over_us = 0;   // "panel" (TestCommands.h)
#endif
static void sendBox(const Box& b, const uint16_t* pic) {
  auto& p = display.panel();
  const int LINES = p.SCAN_LINES, line_us = p.SCAN_US / LINES;
  const int w = b.y2 - b.y1 + 1, x = along(b), n = b.x2 - b.x1 + 1, l1 = firstLine(b), l2 = lastLine(b);
  const int wire_us = (int)((uint64_t)w * n * 16000000 / p.WRITE_HZ), slow_us = wire_us + (n + STEP - 1) / STEP * p.PIECE_US + 60;
  const int fast = wire_us / line_us, slow = slow_us / line_us + 1;
  const uint32_t t0 = millis();
  for (int at; !scanwait::clearOf(at = p.scanLine(), l1, l2, fast, slow, LINES) && millis() - t0 < 25; ) {
    const int us = ((scanwait::from(l1, l2, fast) - at + LINES) % LINES) * line_us;
    if (us > 2200) vTaskDelay(pdMS_TO_TICKS(us / 1000 - 1)); else delayMicroseconds(LV_MIN(us + 20, 300));
  }
#ifdef SOLO_TEST_HOOKS
  const int at0 = p.scanLine();
  const uint32_t u0 = micros();
#endif
  s_gfx->startWrite();
  p.ownLines(true);
  for (int y = l1, k = 0; y <= l2; y += STEP, k ^= 1) {
    const int m = LV_MIN(STEP, l2 - y + 1);
    if (w == s_h) memcpy(s_out[k], pic + y * s_h, (size_t)m * w * 2);
    else for (int j = 0; j < m; j++) memcpy(s_out[k] + j * w * 2, pic + (y + j) * s_h + x, w * 2);
    p.flushSleep();
    p.flushStart(x, y, w, m, s_out[k], (uint32_t)m * w * 2);
  }
  p.flushSleep();
  p.ownLines(false);
  s_gfx->endWrite();
#ifdef SOLO_TEST_HOOKS
  const uint32_t us = micros() - u0;
  const int took = (int)(us / line_us);
  s_sent++;
  s_send_us += us;
  if ((int)us > slow_us + (int)s_over_us) s_over_us = us - slow_us;
  // As it went, not as reckoned: did the panel's line meet what was being sent?
  s_torn += at0 >= l1 && at0 <= l2 ? at0 + took < l2 : took - scanwait::until(at0, l1, LINES) > n;
#endif
}
static void task(void*) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    if (uxSemaphoreGetCount(s_free)) continue;   // a DMA's end told late
    // In one go, with what lies between: each on its own would wait for the
    // panel's line again, up to a whole picture (16 ms) for every one of them.
    Box all = s_going.b[0];
    for (int i = 1; i < s_going.n; i++) {
      const Box& b = s_going.b[i];
      all = { LV_MIN(all.x1, b.x1), LV_MIN(all.y1, b.y1), LV_MAX(all.x2, b.x2), LV_MAX(all.y2, b.y2) };
    }
    sendBox(all, s_pic[!s_draw]);
    xSemaphoreGive(s_free);
  }
}

static bool begin(int w, int h) {
  s_w = w; s_h = h;
  for (uint16_t*& p : s_pic) p = (uint16_t*)heap_caps_aligned_calloc(64, 1, w * h * 2, MALLOC_CAP_SPIRAM);
  for (uint8_t*& o : s_out) o = (uint8_t*)heap_caps_malloc(STEP * h * 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
  s_free = xSemaphoreCreateBinary();
  if (s_pic[0] && s_pic[1] && s_out[0] && s_out[1] && s_free && xTaskCreatePinnedToCore(task, "panel", 3072, nullptr, 5, &s_task, 0) == pdPASS) {
    xSemaphoreGive(s_free);
    return true;
  }
  s_task = nullptr;                              // no room: sent as drawn
  for (uint16_t* p : s_pic) heap_caps_free(p);
  for (uint8_t* o : s_out) heap_caps_free(o);
  return false;
}

// What was drawn, turned into the picture: two px at a time where they lie so.
__attribute__((optimize("O2"))) static void take(const lv_area_t* a, const uint8_t* px) {
  PERF_ADD(s_copy_us);
  const int w = a->x2 - a->x1 + 1, h = a->y2 - a->y1 + 1;
  const Box b = { (int16_t)a->x1, (int16_t)a->y1, (int16_t)a->x2, (int16_t)a->y2 };
  const uint16_t* src = (const uint16_t*)px + (LEFT ? 0 : (h - 1) * w);
  const int down = LEFT ? w : -w;                // the next px of a line, in what was drawn
  uint16_t* line = s_pic[s_draw] + (LEFT ? lastLine(b) : firstLine(b)) * s_h + along(b);
  for (int x = 0; x < w; x++, line += LEFT ? -s_h : s_h) {
    const uint16_t* s = src + x;
    uint16_t *d = line, *end = line + h;
    if ((uintptr_t)d & 2) { *d++ = *s; s += down; }
    for (; d + 1 < end; d += 2, s += 2 * down) *(uint32_t*)d = *s | (uint32_t)s[down] << 16;
    if (d < end) *d = *s;
  }
  s_new.add(a);
}

// A frame is about to be drawn: into the picture sent last but one.
static void frameStart() {
  PERF_ADD(s_copy_us);
  Box drawn[LV_INV_BUF_SIZE];
  int n = 0;
  for (uint32_t k = 0; k < s_disp->inv_p; k++) {
    const lv_area_t& a = s_disp->inv_areas[k];
    if (!s_disp->inv_area_joined[k]) drawn[n++] = { (int16_t)a.x1, (int16_t)a.y1, (int16_t)a.x2, (int16_t)a.y2 };
  }
  auto bring = [](const Box& b) {
    const int x = along(b), w = b.y2 - b.y1 + 1, l1 = firstLine(b), l2 = lastLine(b);
    if (w == s_h) memcpy(s_pic[s_draw] + l1 * s_h, s_pic[!s_draw] + l1 * s_h, (size_t)(l2 - l1 + 1) * w * 2);
    else for (int y = l1; y <= l2; y++) memcpy(s_pic[s_draw] + y * s_h + x, s_pic[!s_draw] + y * s_h + x, w * 2);
  };
  for (int i = 0; i < s_going.n; i++) boxcut::outside(s_going.b[i], drawn, n, bring);
}
// Drawn: handed over, once the one before has gone.
static void frameEnd() {
  if (!s_new.n) return;
  PERF_ADD(s_flush_us);
  xSemaphoreTake(s_free, portMAX_DELAY);
  s_going = s_new;
  s_new.n = 0;
  s_draw = !s_draw;
  xTaskNotifyGive(s_task);
}
// Nothing on its way to the panel: it can be put to sleep.
static void settle() {
  if (!on()) return;
  xSemaphoreTake(s_free, portMAX_DELAY);
  xSemaphoreGive(s_free);
}

}  // namespace scanfl
