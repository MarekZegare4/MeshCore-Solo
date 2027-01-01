#pragma once
#include "../TextFit.h"
// LVGL <-> board glue: display flush, pointer input, the storage card (map
// tiles, mounted at /sdcard) and the network: map tiles, updates, coverage, the
// clock (WiFi on the board, the browser in the simulator). One implementation per board;
// the rest of ui-lvgl never touches the hardware directly.
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp only.

#include <helpers/LoopNap.h>
#include <helpers/esp32/LightSleep.h>

#ifdef SOLO_TEST_HOOKS
extern uint32_t g_loop_idle_us;   // main.cpp: tools/hwtest.py's "loops", the time idle() slept
#endif

#ifdef ESP32
  #include <WiFi.h>
  #include <HTTPClient.h>
  #include <WiFiClientSecure.h>
  #include <Preferences.h>
  #include <helpers/esp32/InternalFS.h>
  #include <esp_heap_caps.h>
  #include <esp_system.h>
  #include <esp_core_dump.h>
  #include <helpers/Watchdog.h>
  #if CONFIG_PM_ENABLE
    #include <esp_pm.h>
  #endif
  #include <esp_vfs_fat.h>
  #include <diskio_sdmmc.h>
  #include <driver/sdmmc_host.h>
  #include <sdmmc_cmd.h>
  #if ESP_ARDUINO_VERSION_MAJOR >= 3 && !ARDUINO_USB_MODE && CONFIG_TINYUSB_MSC_ENABLED
    #define LVPORT_USB_DRIVE 1   // the SD card lent to a computer (TinyUSB mass storage)
    #include <USB.h>
    #include <USBMSC.h>
    #include <tusb.h>   // tud_connect()
  #endif
  #include <mbedtls/platform.h>
  #include <esp_sntp.h>
#elif defined(SIM_PLATFORM)
  #ifdef __EMSCRIPTEN__
  #include <emscripten/fetch.h>
  #else
  #include <SimNet.h>
  #ifdef SIM_SERIAL
    #include <fcntl.h>
    #include <spawn.h>
    #include <sys/wait.h>
    extern char** environ;
  #endif
  #endif
  #include <dirent.h>
  #include <sys/stat.h>
#endif

#ifdef UI_FLUSH_SCAN
#include <src/display/lv_display_private.h>   // ScanFlush.h: the areas of a frame about to be drawn
#include "BoxCut.h"
#include "ScanWait.h"
#endif

namespace lvport {

// Objects to delete once the code that asked is done with them -- a screen
// replaced from one of its own buttons, a popup closed from its own --
// deleted at the top of the next loop pass, outside any LVGL event. Not
// lv_obj_delete_async(): that waits for lv_timer_handler(), which doesn't
// run while the screen is off, so every screen rebuilt then (a message
// arriving, the lock screen) stayed in PSRAM until the screen came on --
// found with tools/memwatch.py: 39 screens, 1100 objects, 380 KB held.
// A queued object freed some other way meanwhile (its parent cleaned or
// deleted, a screen loaded with auto-delete) takes itself off the queue on its
// LV_EVENT_DELETE: the queue never holds a freed address, which a new object
// could get and then be deleted in its place.
static lv_obj_t* s_dead[32];
static int s_dead_n = 0;
static void deadGone(lv_event_t* e) {
  lv_obj_t* o = lv_event_get_current_target_obj(e);
  for (int i = 0; i < s_dead_n; i++)
    if (s_dead[i] == o) { s_dead[i] = s_dead[--s_dead_n]; return; }
}
static void deleteLater(lv_obj_t* o) {
  if (!o) return;
  for (int i = 0; i < s_dead_n; i++) if (s_dead[i] == o) return;
  if (s_dead_n < (int)(sizeof(s_dead) / sizeof(s_dead[0]))) {
    s_dead[s_dead_n++] = o;
    lv_obj_add_event_cb(o, deadGone, LV_EVENT_DELETE, NULL);
    lv_obj_set_hidden(o, true);   // gone from this frame on, as if deleted
  } else {
    lv_obj_delete_async(o);   // never this many in one pass
  }
}
// From the top of the loop. Taken off the queue before its delete; one
// queued under it goes with it and leaves the queue by deadGone().
static void deleteDue() {
  while (s_dead_n > 0) lv_obj_delete(s_dead[--s_dead_n]);
}

// Screenshot: while s_shot points at a band of the screen (full width,
// rows s_shot_y0 .. + s_shot_h, RGB565), the flush callbacks also copy
// what they send to the panel inside it there.
static uint16_t* s_shot = nullptr;
static int32_t s_shot_y0 = 0, s_shot_h = 0;
// The configurator's live view asks again and again: told "unchanged" when
// nothing reached the panel since the last screenshot but that screenshot's
// own bands (MyMeshScreenshot.h).
static bool s_drawn = true;      // the panel got something a screenshot didn't take
static bool shotWorthIt() { return s_drawn; }
// While the live view asks, a copy of the panel (s_mirror, the whole screen
// in PSRAM, kept up by every flush): its frames read from that, the screen
// not drawn again for them (UITask::shotMirror()).
static uint16_t* s_mirror = nullptr;
static uint16_t* s_sent = nullptr;   // the last frame the host got: the next is what differs (MyMeshScreenshot.h)
static uint16_t* shotBuf() {
  const size_t n = (size_t)lv_display_get_horizontal_resolution(NULL) * lv_display_get_vertical_resolution(NULL) * 2;
#ifdef ESP32
  return (uint16_t*)heap_caps_malloc(n, MALLOC_CAP_SPIRAM);
#else
  return (uint16_t*)malloc(n);
#endif
}
static void shotBufsFree() {
  free(s_mirror); free(s_sent);
  s_mirror = s_sent = nullptr;
}
static uint32_t s_mirror_ms = 0;   // when it was last read
static void shotCopy(const lv_area_t* a, const uint8_t* px) {
  if (!s_shot || a->y1 < s_shot_y0 || a->y2 >= s_shot_y0 + s_shot_h) s_drawn = true;   // past the band: not in the screenshot
  if (!s_shot && !s_mirror) return;
  const int32_t W = lv_display_get_horizontal_resolution(NULL);
  const int32_t w = a->x2 - a->x1 + 1;
  const uint16_t* src = (const uint16_t*)px;
  for (int32_t y = a->y1; y <= a->y2; y++, src += w) {
    uint16_t* to[2] = { s_mirror ? s_mirror + y * W + a->x1 : nullptr,
                        s_shot && y >= s_shot_y0 && y < s_shot_y0 + s_shot_h ? s_shot + (y - s_shot_y0) * W + a->x1 : nullptr };
    for (uint16_t* d : to) {
      if (!d) continue;
      memcpy(d, src, w * 2);
#ifdef UI_FLUSH_DMA   // drawn big-endian for the panel
      lv_draw_rgb565_swap(d, w);
#endif
    }
  }
}

// Saved WiFi networks (Settings > WiFi), most recently saved first. Kept in RAM
// once read; wifiStoreLoad() / wifiStoreWrite() (per board, below) hold them.
static const int WIFI_SAVED_MAX = 8;
struct WifiNet { char ssid[33]; char pass[65]; };
static PSRAM_BSS WifiNet s_nets[WIFI_SAVED_MAX];
static int s_net_count = -1;   // -1: not read yet
static void wifiStoreLoad();
static void wifiStoreWrite();
static int wifiSavedCount() {
  if (s_net_count < 0) wifiStoreLoad();
  return s_net_count;
}
static const WifiNet* wifiSaved(int i) { return i >= 0 && i < wifiSavedCount() ? &s_nets[i] : nullptr; }
static int wifiFind(const char* ssid) {
  for (int i = 0; i < wifiSavedCount(); i++) if (!strcmp(s_nets[i].ssid, ssid)) return i;
  return -1;
}
// The most recently saved network (false: none) -- what "have WiFi?" asks.
static bool loadWifi(char* ssid, size_t ssid_n, char* pass, size_t pass_n) {
  const WifiNet* w = wifiSaved(0);
  snprintf(ssid, ssid_n, "%s", w ? w->ssid : "");
  snprintf(pass, pass_n, "%s", w ? w->pass : "");
  return w != nullptr;
}
// Adds a network or changes its password; either way it moves to the top.
// A ninth one pushes out the oldest.
static void saveWifi(const char* ssid, const char* pass) {
  int n = wifiSavedCount();
  int at = wifiFind(ssid);
  if (at < 0) at = n < WIFI_SAVED_MAX ? n++ : WIFI_SAVED_MAX - 1;
  memmove(&s_nets[1], &s_nets[0], at * sizeof(WifiNet));
  scrubMem(&s_nets[0], sizeof(WifiNet));
  snprintf(s_nets[0].ssid, sizeof(s_nets[0].ssid), "%s", ssid);
  snprintf(s_nets[0].pass, sizeof(s_nets[0].pass), "%s", pass);
  s_net_count = n;
  wifiStoreWrite();
}
// The list as it is now, and back to it: a network tried and turned down
// takes nothing with it, not the password it had nor the one it pushed out.
static PSRAM_BSS WifiNet s_nets_kept[WIFI_SAVED_MAX];
static int s_nets_kept_n = 0;
static bool s_nets_kept_valid = false;
static void wifiClearKept() {
  scrubMem(s_nets_kept, sizeof(s_nets_kept));
  s_nets_kept_n = 0;
  s_nets_kept_valid = false;
}
static void wifiKeep() {
  s_nets_kept_n = wifiSavedCount();
  memcpy(s_nets_kept, s_nets, sizeof(s_nets));
  if (s_nets_kept_n < WIFI_SAVED_MAX)
    scrubMem(&s_nets_kept[s_nets_kept_n], (size_t)(WIFI_SAVED_MAX - s_nets_kept_n) * sizeof(WifiNet));
  s_nets_kept_valid = true;
}
static bool wifiPutBack() {
  if (!s_nets_kept_valid) return false;
  memcpy(s_nets, s_nets_kept, sizeof(s_nets));
  s_net_count = s_nets_kept_n;
  wifiClearKept();
  wifiStoreWrite();
  return true;
}
static void forgetWifi(int i) {
  int n = wifiSavedCount();
  if (i < 0 || i >= n) return;
  memmove(&s_nets[i], &s_nets[i + 1], (n - 1 - i) * sizeof(WifiNet));
  scrubMem(&s_nets[n - 1], sizeof(WifiNet));
  s_net_count = n - 1;
  wifiClearKept();
  wifiStoreWrite();
}

// Network for map downloads: state of the link, and one HTTP GET at a time.
enum NetState { NET_OFF, NET_CONNECTING, NET_UP, NET_FAILED };
static const int WIFI_SCAN_MAX = 20;

// A finger from the console ("tap", "swipe": the configurator's live view,
// tools/hwtest.py): pressed from (x0,y0), sliding to (x1,y1) over `ms`, then lifted.
struct FakeTouch { int16_t x0, y0, x1, y1; uint32_t t0, ms; bool on; };
static FakeTouch s_fake = {};
static void fakeTouch(int x0, int y0, int x1, int y1, uint32_t ms) {
  s_fake = { (int16_t)x0, (int16_t)y0, (int16_t)x1, (int16_t)y1, (uint32_t)millis(), ms ? ms : 1, true };
}
// The same, led point by point ("touch <x> <y>", "touch up"): the live view's
// finger as it moves. Lifted by itself when nothing more comes (the page gone).
static const uint32_t LED_TOUCH_MS = 1500;
struct LedTouch { int16_t x, y; uint32_t t; bool down, seen, lift; };
static LedTouch s_led = {};
static void ledTouch(int x, int y) { s_led = { (int16_t)x, (int16_t)y, (uint32_t)millis(), true, false, false }; }
static void ledTouchUp() { s_led.lift = true; }   // once LVGL has seen its last point
static void ledTouchKeep() { if (s_led.down) s_led.t = millis(); }   // still there, where it was (KeyNav.h)
static void fakeTouchDrop() { if (s_fake.on) s_fake.ms = 0; }        // a swipe let go where it has got to
static bool fakeDown() { return s_fake.on || s_led.down; }
// What of these is on the screen, for LVGL; false: the panel's own finger counts.
static bool fakeFinger(lv_indev_data_t* data) {
  if (s_fake.on) {
    const uint32_t t = millis() - s_fake.t0;
    s_fake.on = t < s_fake.ms;
    data->state = s_fake.on ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    if (!s_fake.on) return true;
    data->point.x = s_fake.x0 + (int32_t)(s_fake.x1 - s_fake.x0) * (int32_t)t / (int32_t)s_fake.ms;
    data->point.y = s_fake.y0 + (int32_t)(s_fake.y1 - s_fake.y0) * (int32_t)t / (int32_t)s_fake.ms;
    return true;
  }
  if (!s_led.down) return false;
  s_led.down = !(s_led.lift && s_led.seen) && millis() - s_led.t <= LED_TOUCH_MS;
  data->state = s_led.down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
  if (!s_led.down) return true;
  s_led.seen = true;
  data->point.x = s_led.x;
  data->point.y = s_led.y;
  return true;
}

#ifdef ESP32
// The board's DISPLAY_CLASS, over LovyanGFX (what it must have: Board.h).

static lgfx::LGFX_Device* s_gfx = nullptr;
static lv_display_t* s_disp = nullptr;
#ifdef UI_PERF_TEST
static uint32_t s_flush_us = 0;  // time spent in flushCb (and waiting for it)
static uint32_t s_copy_us = 0;   // UI_FLUSH_SCAN: putting the picture together, not in s_flush_us
struct PerfAdd { uint32_t& to; uint32_t t = micros(); ~PerfAdd() { to += micros() - t; } };
  #define PERF_ADD(to) PerfAdd perf_add{ to }
#else
  #define PERF_ADD(to)
#endif
#ifdef UI_FLUSH_SCAN
#include "ScanFlush.h"
#endif
#if UI_TOUCH
static bool s_swallow = false;   // ignore the touch that woke the display until it lifts
#endif
static uint32_t s_flush_n = 0, s_flush_px = 0;   // SOLO_TEST_HOOKS `idle`: areas and pixels sent to the panel
// -D UI_FLUSH_DMA: the panel fed by DMA in the background from buffers in
// internal RAM, everything drawn in its byte order.
#ifdef UI_FLUSH_DMA
  #define FLUSH_DMA 1
#else
  #define FLUSH_DMA 0
#endif
static bool s_dma = false;       // the buffers are DMA-able: sent in the background
static bool s_flushing = false;  // a DMA transfer under way

// The CPU clock: full while the screen is in use; 80 MHz (LoRa, BLE and WiFi
// all run at that) with the screen off (powerSave()), and with it on while
// nobody touches it and nothing moves (the loop decides) -- a touch brings
// the full clock back before the frame it causes is drawn. Dozing (cpuDoze(),
// the screen off on battery, nothing on WiFi): 80 MHz while there's work,
// 10 MHz while the core waits for the next interrupt, or light sleep on the
// boards that can be woken from it (LightSleep.h) -- the power manager
// (sdkconfig: PM_ENABLE) switches, raising it on any interrupt and while a
// driver (UART, I2C, the SD card, I2S, WiFi, BLE between its sleeps) holds
// it up. Fixed clocks otherwise: the panel's SPI is timed off the bus clock,
// which falls below 80 MHz with the CPU.
enum CpuClock : uint8_t { CLK_FULL, CLK_SLOW, CLK_DOZE };
static uint32_t s_full_mhz = 0;
static CpuClock s_clock = CLK_FULL;
static bool s_clock_kept = false;
// Off the USB bus while light sleep is allowed: a computer connected to a chip
// that is mostly asleep gets no answers and gives up on it for good. Back on
// waking, or within 2 s of the cable (dozeOk()), it is met as a new device.
static void usbAttached(bool on) {
#if CONFIG_PM_ENABLE && !ARDUINO_USB_MODE
  static bool s_attached = true;
  if (on == s_attached) return;
  s_attached = on;
  if (on) tud_connect();
  else tud_disconnect();
#else
  (void)on;
#endif
}
static void cpuClock(CpuClock c) {
  if (c == s_clock || (s_clock_kept && c != CLK_FULL)) return;
  if (!s_full_mhz) s_full_mhz = getCpuFrequencyMhz();
  s_clock = c;
  const int mhz = c == CLK_FULL ? (int)s_full_mhz : 80;
#if CONFIG_PM_ENABLE
  esp_pm_config_t pm = {};
  pm.max_freq_mhz = mhz;
  pm.min_freq_mhz = c == CLK_DOZE ? 10 : mhz;
  pm.light_sleep_enable = c == CLK_DOZE && lightsleep::ready();
  if (pm.light_sleep_enable) usbAttached(false);
  const bool ok = esp_pm_configure(&pm) == ESP_OK;
  if (!ok || !pm.light_sleep_enable) usbAttached(true);
  if (ok) return;
  if (c == CLK_DOZE) { s_clock = CLK_SLOW; return; }   // not allowed: as it was
#endif
  setCpuFrequencyMhz(mhz);
}
// The panel has all that was drawn: before it goes to sleep.
static void panelSettle() {
#ifdef UI_FLUSH_SCAN
  scanfl::settle();
#endif
}
static void cpuSlow(bool on) { cpuClock(on ? CLK_SLOW : CLK_FULL); }
// The full clock whatever the screen does: sound is being worked out (SdrScreen.h).
static void cpuKeep(bool on) {
  s_clock_kept = on;
  if (on) cpuClock(CLK_FULL);
}
static void cpuDoze(bool on) {
  if (on) cpuClock(CLK_DOZE);
  else if (s_clock == CLK_DOZE) cpuClock(CLK_SLOW);
}

static void flushCb(lv_display_t* disp, const lv_area_t* area, uint8_t* px_map) {
#ifdef UI_PERF_TEST
  uint32_t t = micros();
#endif
  shotCopy(area, px_map);
  int w = area->x2 - area->x1 + 1;
  int h = area->y2 - area->y1 + 1;
  s_flush_n++;
  s_flush_px += (uint32_t)w * h;
#ifdef UI_FLUSH_SCAN
  if (scanfl::on()) { scanfl::take(area, px_map); lv_display_flush_ready(disp); return; }
#endif
#if FLUSH_DMA
  if (s_dma) {
    // Sent by DMA while LVGL draws the next area into the other buffer (drawn
    // in the panel's byte order, RGB565_SWAPPED). flushWait() (below) ends it.
    s_gfx->startWrite();
    display.panel().flushStart(area->x1, area->y1, w, h, px_map, (uint32_t)w * h * 2);
    s_flushing = true;
    return;   // (UI_PERF_TEST: the wait is timed instead)
  }
#endif
  s_gfx->startWrite();
  s_gfx->setAddrWindow(area->x1, area->y1, w, h);
  s_gfx->pushPixels((uint16_t*)px_map, (uint32_t)w * h, !FLUSH_DMA /* LVGL RGB565 is little-endian; _SWAPPED as sent */);
  s_gfx->endWrite();
  lv_display_flush_ready(disp);
#ifdef UI_PERF_TEST
  s_flush_us += micros() - t;
#endif
}

#if FLUSH_DMA
// The area sent last, finished: before LVGL draws into its buffer again, and
// at the end of every frame -- nothing else on the bus meets a transfer.
static void flushWait(lv_display_t* disp) {
  (void)disp;
  if (!s_flushing) return;
#ifdef UI_PERF_TEST
  uint32_t t = micros();
#endif
  display.panel().flushWait();
  s_gfx->endWrite();
  s_flushing = false;
#ifdef UI_PERF_TEST
  s_flush_us += micros() - t;
#endif
}
#endif

// The first finger only. Typing with two thumbs, the second lands before the
// first lifts; when the first goes the point jumps to the second -- to LVGL
// one press sliding from key to key (the first key lost, or a scroll begun).
// A new finger (the panel's track id) is a release, then a press of its own.
#if UI_TOUCH
static int16_t s_touch_id = -1;   // the finger reported, -1 none
#endif
static void touchCb(lv_indev_t* indev, lv_indev_data_t* data) {
  (void)indev;
  if (fakeFinger(data)) {
    if (data->state == LV_INDEV_STATE_PRESSED) cpuSlow(false);
    return;
  }
#if !UI_TOUCH
  data->state = LV_INDEV_STATE_RELEASED;   // no panel: only the keys' and the console's fingers
#else
  lgfx::touch_point_t tp;
  bool down = s_gfx->getTouch(&tp, 1) > 0;
  if (s_swallow) {
    if (!down) s_swallow = false;
    s_touch_id = -1;
    data->state = LV_INDEV_STATE_RELEASED;
    return;
  }
  if (down && s_touch_id >= 0 && tp.id != s_touch_id) {
    s_touch_id = -1;
    data->state = LV_INDEV_STATE_RELEASED;   // at the last point; read again for the new finger
    data->continue_reading = true;
    return;
  }
  if (down) {
    cpuSlow(false);   // the frame this touch causes: at the full clock
    if (s_touch_id < 0) crashlog::note("tap %d,%d", (int)tp.x, (int)tp.y);
    s_touch_id = tp.id;
    data->state = LV_INDEV_STATE_PRESSED;
    data->point.x = tp.x;
    data->point.y = tp.y;
  } else {
    s_touch_id = -1;
    data->state = LV_INDEV_STATE_RELEASED;
  }
#endif
}

// Draw buffers. Sent by DMA (FLUSH_DMA): two of `lines` lines in internal
// RAM. Not PSRAM: LovyanGFX cuts a transfer into 4092-byte DMA descriptors,
// and from the second one on PSRAM isn't 16-byte aligned as the S3's DMA
// needs it there (bands shifted, or of stale pixels). 24 lines (ten passes a
// frame, 2 x 15 KB) were 7-11% faster than 48 in PSRAM; 40 (six passes,
// 2 x 25.6 KB) draw a full frame 20-30% faster again -- each pass walks the
// whole tree and draws what straddles its edge twice. WiFi wants ~42 KB of
// internal RAM to start (~25 later), so 40 only while it's off and
// DMA_KEEP_FREE is left over: back to 24 before it starts (netBegin() &c.),
// 40 again a little after it stops.
// A picture put together first (ScanFlush.h) takes each area as it's drawn,
// so there's nothing to draw into meanwhile: one buffer, twice as tall.
// The receiver (SdrScreen.h) wants some 30 KB of it too: down to 24 lines in
// all while it runs (dmaLend()).
static uint8_t* s_dbuf[2] = {};
static int s_dma_lines = 0;
static uint32_t s_dma_grow_ms = 0;   // when to try 40 lines (0: not to)
static const int DMA_LINES = 40, DMA_LINES_WIFI = 24, DMA_LINES_LENT = 12;
static bool s_dma_lent = false;
static const uint32_t DMA_KEEP_FREE = 52 * 1024;
static void dmaBufsFree() {
  heap_caps_free(s_dbuf[0]); heap_caps_free(s_dbuf[1]);
  s_dbuf[0] = s_dbuf[1] = nullptr;
  s_dma_lines = 0;
}
// New buffers in, the old ones out after; false (nothing changed) if there
// isn't room. Between frames only: the last area's sent by then (REFR_READY).
static bool dmaBufs(int lines) {
#ifdef UI_FLUSH_SCAN
  const bool one = scanfl::on();
#else
  const bool one = false;
#endif
  const uint32_t sz = (uint32_t)s_gfx->width() * lines * 2 * (one ? 2 : 1);
  uint8_t* a = (uint8_t*)heap_caps_malloc(sz, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
  uint8_t* b = a && !one ? (uint8_t*)heap_caps_malloc(sz, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA) : nullptr;
  if (!a || (!b && !one)) { heap_caps_free(a); return false; }
  lv_display_set_buffers(s_disp, a, b, sz, LV_DISPLAY_RENDER_MODE_PARTIAL);
  dmaBufsFree();
  s_dbuf[0] = a; s_dbuf[1] = b; s_dma_lines = lines;
  return true;
}
static bool psramBufs() {
  const uint32_t sz = (uint32_t)s_gfx->width() * 120 * 2;
  uint8_t* a = (uint8_t*)heap_caps_malloc(sz, MALLOC_CAP_SPIRAM);
  uint8_t* b = (uint8_t*)heap_caps_malloc(sz, MALLOC_CAP_SPIRAM);
  if (!a) { heap_caps_free(b); b = nullptr; a = (uint8_t*)heap_caps_malloc(sz, MALLOC_CAP_8BIT); }
  if (!a) return false;
  lv_display_set_buffers(s_disp, a, b, sz, LV_DISPLAY_RENDER_MODE_PARTIAL);
  return true;
}
#if FLUSH_DMA
// To `lines`: new buffers before the old go if they fit beside them, else the
// old freed first (their room joins what's around it), else back to the old
// size; failing even that, PSRAM, sent as drawn.
static void dmaSwap(int lines) {
  if (dmaBufs(lines)) return;
  const int was = s_dma_lines;
  uint8_t* o[2] = { s_dbuf[0], s_dbuf[1] };
  s_dbuf[0] = s_dbuf[1] = nullptr;
  heap_caps_free(o[0]); heap_caps_free(o[1]);
  if (dmaBufs(lines) || dmaBufs(was)) return;
  s_dma = false;
  lv_display_set_flush_wait_cb(s_disp, nullptr);
  psramBufs();
}
// Before WiFi starts: the small buffers.
static void dmaForWifi() {
  s_dma_grow_ms = 0;
  if (s_dma && s_dma_lines > DMA_LINES_WIFI) dmaSwap(DMA_LINES_WIFI);
}
static void dmaAfterWifi() { if (s_dma && !s_dma_lent) s_dma_grow_ms = millis() + 3000; }
// From idle(): 40 lines, when it's time and there's room.
static void dmaGrow() {
  if (!s_dma_grow_ms || (int32_t)(millis() - s_dma_grow_ms) < 0 || s_flushing) return;
  s_dma_grow_ms = 0;
  if (!s_dma || s_dma_lent) return;
  if (s_dma_lines < DMA_LINES_WIFI) dmaSwap(DMA_LINES_WIFI);   // lent until now
  if (!s_dma || s_dma_lines >= DMA_LINES || WiFi.getMode() != WIFI_OFF) return;
  const uint32_t more = (uint32_t)s_gfx->width() * (DMA_LINES - s_dma_lines) * 2 * 2;
  if (heap_caps_get_free_size(MALLOC_CAP_INTERNAL) >= more + DMA_KEEP_FREE) dmaSwap(DMA_LINES);
  if (s_dma && s_dma_lines < DMA_LINES) s_dma_grow_ms = millis() + 10000;   // no room yet (WiFi still letting go, say)
}
// For the receiver: the least that will do. Given back, they grow again.
static void dmaLend(bool on) {
  if (!s_dma || on == s_dma_lent) return;
  s_dma_lent = on;
  if (on) { s_dma_grow_ms = 0; dmaSwap(DMA_LINES_LENT); }
  else s_dma_grow_ms = (millis() + 500) | 1;
}
#else
static void dmaLend(bool) {}
static void dmaForWifi() {}
static void dmaAfterWifi() {}
static void dmaGrow() {}
#endif

static bool begin() {
  s_gfx = display.lgfxDevice();
  s_gfx->setColorDepth(16);
  display.releaseFrameBuffer();

  lv_display_t* disp = lv_display_create(s_gfx->width(), s_gfx->height());
  lv_display_set_flush_cb(disp, flushCb);

  // Sent by DMA (FLUSH_DMA): dmaBufs(), above. Otherwise two half-screen
  // buffers (75 KB each) in PSRAM: two passes instead of six -- measured ~8%
  // faster than 40 lines; internal RAM / -O2 made no difference.
  s_disp = disp;
#if FLUSH_DMA
#ifdef UI_FLUSH_SCAN
  if (scanfl::begin(s_gfx->width(), s_gfx->height())) {
    lv_display_add_event_cb(disp, [](lv_event_t*) { scanfl::frameStart(); }, LV_EVENT_RENDER_START, NULL);
    lv_display_add_event_cb(disp, [](lv_event_t*) { scanfl::frameEnd(); }, LV_EVENT_REFR_READY, NULL);
  }
#endif
  s_dma = dmaBufs(DMA_LINES_WIFI);
  s_dma_grow_ms = millis() + 8000;   // once BLE and the radio have what they take
#endif
  if (!s_dma && !psramBufs()) return false;
#if FLUSH_DMA
  // Drawn big-endian, as the panel takes it: swapping a frame's bytes
  // before sending cost ~6 ms. Pictures are made so too (map tiles, the
  // frozen screen): an RGB565 one is swapped pixel by pixel as it's drawn.
  lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565_SWAPPED);
  if (s_dma) lv_display_set_flush_wait_cb(disp, flushWait);
  lv_display_add_event_cb(disp, [](lv_event_t* e) {   // the frame's last area, done before anything else runs
    if (!s_flushing) return;
    flushWait(nullptr);
    lv_display_flush_ready((lv_display_t*)lv_event_get_current_target(e));
  }, LV_EVENT_REFR_READY, NULL);
#endif

  lv_indev_t* indev = lv_indev_create();
  lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(indev, touchCb);
  // Read every 10 ms, not with each frame (LV_DEF_REFR_PERIOD, 20): a key
  // typed sooner, a quick tap between two reads never missed. The loop
  // wakes this often anyway (UITask::idleMillis), the GT911's read is short.
  for (lv_timer_t* t = lv_timer_get_next(NULL); t; t = lv_timer_get_next(t))
    if (lv_timer_get_user_data(t) == indev) lv_timer_set_period(t, 10);
  return true;
}

#if UI_TOUCH
// Raw panel touch, read while LVGL is paused (display asleep).
static bool touched() {
  lgfx::touch_point_t tp;
  return s_gfx->getTouch(&tp, 1) > 0;
}

static void swallowTouch() { s_swallow = true; }
#else
static bool touched() { return false; }
static void swallowTouch() {}
#endif

// ── Power ────────────────────────────────────────────────────────────────────
// Screen off: the clock down and the touch panel asleep unless a tap is to
// wake the screen. Screen on: back.
static void powerSave(bool on, bool keep_touch) {
  crashlog::note(on ? "screen off" : "screen on");
  cpuSlow(on);
#if UI_TOUCH
  static bool s_touch_asleep = false;
  if (on && !keep_touch) { board.touchSleep(); s_touch_asleep = true; }
  else if (!on && s_touch_asleep) { board.touchWake(); s_touch_asleep = false; }
#else
  (void)keep_touch;
#endif
}
// Nothing due for `ms`: the loop task blocks and the core idles, clock-gated,
// instead of spinning -- woken early by a packet or a frame from the app (LoopNap.h).
static void idle(uint32_t ms) {
  dmaGrow();
  if (!ms) return;
#ifdef SOLO_TEST_HOOKS
  const uint32_t t0 = micros();
  loopnap::nap(ms);
  g_loop_idle_us += micros() - t0;
#else
  loopnap::nap(ms);
#endif
}

// Backlight 1-100 % (the brightness slider).
static void setBacklightPct(uint8_t pct) {
  if (pct > 100) pct = 100;
  display.setBacklight((uint8_t)((pct * 255u + 50) / 100));   // 1 %: as little as can be read by in the dark
}
// After the screen comes on (display.turnOn(), the light still off) and a
// frame is drawn: the backlight fades up to its level.
static void backlightFadeIn() { display.fadeIn(); }

// microSD over SDMMC, 1-bit (PIN_SDMMC_CLK, _CMD, _D0); its power is switched
// on in the board's begin(). Retried until it works --
// at most every 5 s, a failed mount takes a while -- so a card inserted later
// is picked up. Through the IDF's driver, not Arduino's SD_MMC: that one drops
// SDMMC_HOST_FLAG_DEINIT_ARG, so a failed mount (no card) lets go of whichever
// slot number a register happens to hold. Slot 0, never set up, has "pin 0"
// everywhere: GPIO0's input went off and the button on it read as held for good
// (the L2's side button, the X2's Back).
static void sdSlot(sdmmc_host_t& host, sdmmc_slot_config_t& slot) {
  host.flags = SDMMC_HOST_FLAG_1BIT | SDMMC_HOST_FLAG_DEINIT_ARG;
  slot.width = 1;
  slot.clk = (gpio_num_t)PIN_SDMMC_CLK;
  slot.cmd = (gpio_num_t)PIN_SDMMC_CMD;
  slot.d0 = (gpio_num_t)PIN_SDMMC_D0;
  slot.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;
}
static sdmmc_card_t* s_sd_card = nullptr;   // the mounted card
static uint32_t s_sd_last_try = 0;
// Lent to a computer as a USB drive (usbDriveStart()): its driver owns the
// card's host. Mounting it again here as well -- the map, the history and
// Settings > About all ask -- would put two drivers on one card.
static bool s_sd_lent = false;
static bool mountStorage() {
  if (s_sd_lent) return false;
  if (s_sd_card) return true;
  if (s_sd_last_try && millis() - s_sd_last_try < 5000) return false;
  s_sd_last_try = (millis() - 1) | 1;   // never 0, never ahead of millis()
  sdmmc_host_t host = SDMMC_HOST_DEFAULT();
  sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
  sdSlot(host, slot);
  host.max_freq_khz = SDMMC_FREQ_HIGHSPEED;
  esp_vfs_fat_mount_config_t mc = {};
  mc.max_files = 5;
  if (esp_vfs_fat_sdmmc_mount(SD_ROOT, &host, &slot, &mc, &s_sd_card) != ESP_OK) s_sd_card = nullptr;
  return s_sd_card;
}
static void unmountStorage() {
  if (s_sd_card) esp_vfs_fat_sdcard_unmount(SD_ROOT, s_sd_card);   // frees it
  s_sd_card = nullptr;
}
static bool storageMounted() { return s_sd_card; }
// Settings > Storage > Format card: one FAT32 volume over the whole card
// (16 KB clusters -- map tiles are small), readable or not. Blocks for a few
// seconds to tens of seconds (the FATs of a big card). The caller restarts
// afterwards: map, history and tile caches all hold state read off the card.
static bool formatCard() {
  watchdog::Pause hold;   // one call, past the loop watchdog's 30 s on a big card
  unmountStorage();
  sdmmc_host_t host = SDMMC_HOST_DEFAULT();
  sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
  sdSlot(host, slot);
  esp_vfs_fat_mount_config_t mc = {};
  mc.format_if_mount_failed = true;   // an unreadable card: formatted right here
  mc.max_files = 4;
  mc.allocation_unit_size = 16 * 1024;
  sdmmc_card_t* card = nullptr;
  esp_err_t e = esp_vfs_fat_sdmmc_mount(SD_ROOT, &host, &slot, &mc, &card);
  if (e == ESP_OK) {
    e = esp_vfs_fat_sdcard_format(SD_ROOT, card);
    esp_vfs_fat_sdcard_unmount(SD_ROOT, card);
  }
  s_sd_last_try = 0;
  mountStorage();
  return e == ESP_OK;
}
static void restart() { ESP.restart(); }

// ── The card as a USB drive ──────────────────────────────────────────────────
// A computer (not a charger: USB enumerated the device) is offered the card;
// taken, the firmware lets go of it (the filesystem unmounted, the card kept
// initialised) and the computer reads and writes its sectors directly. Given
// back -- ejected on the computer, or the cable out -- the device restarts:
// what it keeps from the card (map index, history, tile caches) is reloaded.
#ifdef LVPORT_USB_DRIVE
static USBMSC s_msc;   // global: its constructor adds the interface before USB starts
static sdmmc_card_t s_msc_card;
static bool s_usb_drive = false;
static volatile bool s_usb_ejected = false;
static int32_t mscRead(uint32_t lba, uint32_t offset, void* buf, uint32_t n) {
  lba += offset / 512;
  return sdmmc_read_sectors(&s_msc_card, buf, lba, n / 512) == ESP_OK ? (int32_t)n : -1;
}
static int32_t mscWrite(uint32_t lba, uint32_t offset, uint8_t* buf, uint32_t n) {
  lba += offset / 512;
  return sdmmc_write_sectors(&s_msc_card, buf, lba, n / 512) == ESP_OK ? (int32_t)n : -1;
}
static bool mscStartStop(uint8_t power, bool start, bool eject) {
  (void)power;
  if (eject && !start) s_usb_ejected = true;
  return true;
}
// A computer on the other end: enumerated and the bus not suspended. On
// battery the chip can't see the cable go (no VBUS sense), but the bus falls
// idle -- a suspend -- within milliseconds; plugged back in, the computer
// resets and enumerates it again. (A computer that sleeps suspends it too.)
static volatile bool s_usb_suspended = false;
static void usbEvent(void*, esp_event_base_t, int32_t id, void*) {
  if (id == ARDUINO_USB_SUSPEND_EVENT) s_usb_suspended = true;
  else if (id == ARDUINO_USB_RESUME_EVENT || id == ARDUINO_USB_STARTED_EVENT) s_usb_suspended = false;
}
static bool usbHost() {
  static bool hooked = false;
  if (!hooked) { hooked = true; USB.onEvent(usbEvent); }
  return (bool)USB && !s_usb_suspended;
}
static bool usbDriveOn() { return s_usb_drive; }
static bool usbDriveStart() {
  if (s_usb_drive) return true;
  unmountStorage();
  s_sd_lent = true;
  sdmmc_host_t host = SDMMC_HOST_DEFAULT();
  sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
  sdSlot(host, slot);
  bool ok = sdmmc_host_init() == ESP_OK;
  if (ok && (sdmmc_host_init_slot(host.slot, &slot) != ESP_OK || sdmmc_card_init(&host, &s_msc_card) != ESP_OK)) {
    sdmmc_host_deinit();
    ok = false;
  }
  if (!ok) { s_sd_lent = false; s_sd_last_try = 0; mountStorage(); return false; }
  s_msc.vendorID("MeshCore");
  s_msc.productID(USB_DRIVE_NAME);
  s_msc.productRevision("1.0");
  s_msc.onRead(mscRead);
  s_msc.onWrite(mscWrite);
  s_msc.onStartStop(mscStartStop);
  s_msc.isWritable(true);
  s_msc.begin(s_msc_card.csd.capacity, s_msc_card.csd.sector_size);
  s_usb_ejected = false;
  s_usb_drive = true;
  s_msc.mediaPresent(true);
  return true;
}
// Ejected on the computer, or the cable out: time to give the card back.
static bool usbDriveDone() { return s_usb_drive && (s_usb_ejected || !usbHost()); }
static void usbDriveStop() {
  if (!s_usb_drive) return;
  s_msc.mediaPresent(false);   // a transfer under way still finishes
  delay(100);
  sdmmc_host_deinit();
  s_usb_drive = false;
  s_sd_lent = false;   // the UI restarts next (restartScreen): the card is mounted afresh
}
#else
static bool usbHost() { return false; }
static bool usbDriveOn() { return false; }
static bool usbDriveStart() { return false; }
static bool usbDriveDone() { return false; }
static void usbDriveStop() {}
#endif

// ── Settings kept in NVS ─────────────────────────────────────────────────────
// Not in NodePrefs (whose on-flash layout stays fixed) and not on the
// removable card. One value per call: the namespace is opened and closed
// around it; a namespace that won't open reads as the default.
namespace nvs {
struct Ns {
  Preferences p;
  bool ok;
  Ns(const char* ns, bool ro) { ok = p.begin(ns, ro); }
  ~Ns() { if (ok) p.end(); }
};
static bool getBool(const char* ns, const char* key, bool def) { Ns n(ns, true); return n.ok ? n.p.getBool(key, def) : def; }
static void putBool(const char* ns, const char* key, bool v) { Ns n(ns, false); if (n.ok) n.p.putBool(key, v); }
static int  getI8(const char* ns, const char* key, int def) { Ns n(ns, true); return n.ok ? n.p.getChar(key, (int8_t)def) : def; }
static void putI8(const char* ns, const char* key, int v) { Ns n(ns, false); if (n.ok) n.p.putChar(key, (int8_t)v); }
static int  getU8(const char* ns, const char* key, int def) { Ns n(ns, true); return n.ok ? n.p.getUChar(key, (uint8_t)def) : def; }
static void putU8(const char* ns, const char* key, int v) { Ns n(ns, false); if (n.ok) n.p.putUChar(key, (uint8_t)v); }
static void getStr(const char* ns, const char* key, char* out, size_t n_out) {
  out[0] = '\0';
  Ns n(ns, true);
  if (n.ok) n.p.getString(key, out, n_out);
}
static void putStr(const char* ns, const char* key, const char* v) { Ns n(ns, false); if (n.ok) n.p.putString(key, v); }
static void remove(const char* ns, const char* key) { Ns n(ns, false); if (n.ok && n.p.isKey(key)) n.p.remove(key); }
}  // namespace nvs

// ── WiFi (station, only while a map download runs) ───────────────────────────
// The saved networks as "s0".."s7" / "p0".."p7"; the single network older
// builds kept ("ssid" / "pass") becomes the first.
static void wifiStoreLoad() {
  char ks[3] = "s0", kp[3] = "p0";
  s_net_count = 0;
  for (int i = 0; i < WIFI_SAVED_MAX; i++) {
    ks[1] = kp[1] = (char)('0' + i);
    nvs::getStr("mc_wifi", ks, s_nets[i].ssid, sizeof(s_nets[i].ssid));
    if (!s_nets[i].ssid[0]) break;
    nvs::getStr("mc_wifi", kp, s_nets[i].pass, sizeof(s_nets[i].pass));
    s_net_count++;
  }
  char old[33];
  nvs::getStr("mc_wifi", "ssid", old, sizeof(old));
  if (old[0]) {
    char pass[65];
    nvs::getStr("mc_wifi", "pass", pass, sizeof(pass));
    nvs::remove("mc_wifi", "ssid");
    nvs::remove("mc_wifi", "pass");
    if (wifiFind(old) < 0) saveWifi(old, pass);
    scrubMem(pass, sizeof(pass));
  }
}
static void wifiStoreWrite() {
  char ks[3] = "s0", kp[3] = "p0";
  for (int i = 0; i < WIFI_SAVED_MAX; i++) {
    ks[1] = kp[1] = (char)('0' + i);
    if (i < s_net_count) {
      nvs::putStr("mc_wifi", ks, s_nets[i].ssid);
      nvs::putStr("mc_wifi", kp, s_nets[i].pass);
    } else {
      nvs::remove("mc_wifi", ks);
      nvs::remove("mc_wifi", kp);
    }
  }
}
// Filesystem size and space in use (Settings > Storage), plus the card's own
// size -- a card whose FAT partition is small (e.g. written by a Raspberry Pi
// imager) shows both. The first free-space count on a big card takes a moment.
// The FatFs drive the card is mounted on ("N:" in f_opendir paths), -1 if
// not mounted.
static int sdDrive() {
  if (!mountStorage()) return -1;
  const uint8_t d = ff_diskio_get_pdrv_card(s_sd_card);
  return d < FF_VOLUMES ? d : -1;
}
static bool sdInfo(uint64_t& total, uint64_t& used, uint64_t& card) {
  if (!mountStorage()) return false;
  card = (uint64_t)s_sd_card->csd.capacity * s_sd_card->csd.sector_size;
  uint64_t fs_free = 0;
  if (esp_vfs_fat_info(SD_ROOT, &total, &fs_free) != ESP_OK) return false;
  used = total - fs_free;
  return total > 0;
}
// Why the device last started (Diagnostics).
static const char* resetReason() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON:   return TR("Power on");
    case ESP_RST_SW:        return TRN("Restart");
    case ESP_RST_PANIC:     return TRN("Crash");
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:       return TRN("Watchdog");
    case ESP_RST_BROWNOUT:  return TRN("Low voltage");
    case ESP_RST_DEEPSLEEP: return TRN("Wake from sleep");
    case ESP_RST_EXT:       return TRN("Reset pin");
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    case ESP_RST_USB:       return "USB";
#endif
    default:                return TRN("Other");
  }
}
// The last crash the core dump partition holds: task and address (decode
// the address with the build's firmware.elf, or read the whole dump over USB).
static bool crashSummary(char* out, size_t n) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  // Read once: checking the dump in flash takes ~45 ms, and it stays the same
  // until the next restart (Diagnostics asks every second).
  static int8_t s_have = -1;
  static char s_sum[24];
  if (s_have < 0) {
    esp_core_dump_summary_t sum;
    s_have = esp_core_dump_image_check() == ESP_OK && esp_core_dump_get_summary(&sum) == ESP_OK;
    if (s_have) textfit::fmt(s_sum, sizeof(s_sum), "%.10s %08lx", sum.exc_task, (unsigned long)sum.exc_pc);
  }
  if (s_have) snprintf(out, n, "%s", s_sum);
  return s_have;
#else
  (void)out; (void)n;
  return false;
#endif
}
// The internal flash file system (contacts, channels, settings, trail...).
#ifdef ESP32_LITTLEFS
static const char* const FLASH_ROOT = "/littlefs";
#else
static const char* const FLASH_ROOT = "/spiffs";
#endif
// How full it is takes a walk over all of it: on a task, flashInfo() has the
// answer once it's there.
static volatile size_t s_flash_used = 0;
static volatile bool s_flash_asking = false;
static void flashWalk(void* task) {
  esp32FsTotal();
  s_flash_used = ESP32_FS.usedBytes();
  s_flash_asking = false;
  if (task) vTaskDelete(nullptr);
}
static void flashAsk() {
  if (s_flash_asking) return;
  s_flash_asking = true;
  if (xTaskCreatePinnedToCore(flashWalk, "flash_size", 3072, (void*)1, 1, nullptr, 0) != pdPASS) flashWalk(nullptr);
}
static bool flashInfo(uint64_t& total, uint64_t& used) {
  if (s_flash_asking) return false;
  total = esp32FsTotal();
  used = s_flash_used;
  return true;
}

// Joins the strongest saved network in range: with more than one saved, a
// scan first (a few seconds, inside the callers' connect timeouts). The given
// network is joined when none of them shows up -- a hidden one, say -- and
// straight away when it's the only one.
static bool s_net_scanning = false;
static char s_fb_ssid[33], s_fb_pass[65];
static void ntpAskDhcp();
static void netTick();

// The radio itself goes on and off on a task of its own: the driver takes a
// quarter of a second to start and 0.4 s to stop, which held the loop, the
// screen and the mesh with it. The loop says what it wants (the last word
// counts), netTick() starts it once the one before is done; till then the
// network is neither up nor failed. Nothing else touches WiFi meanwhile.
enum NetWant : uint8_t { NW_NOTHING, NW_OFF, NW_JOIN, NW_PICK, NW_SCAN, NW_HEAR };   // PICK: the strongest saved one, by a scan; HEAR: the radio alone
static NetWant s_net_want = NW_NOTHING, s_net_job = NW_NOTHING;   // job: the task's, the loop's again once `done`
static volatile bool s_net_done = false;
static bool s_net_hearing = false;   // on for netHear() alone
static char s_job_ssid[33], s_job_pass[65];
static bool netSwitching() { return s_net_want != NW_NOTHING || s_net_job != NW_NOTHING; }
static void netWork() {
  if (s_net_job == NW_OFF) {
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
    scrubMem(s_job_pass, sizeof(s_job_pass));
    return;
  }
  WiFi.mode(WIFI_STA);
  if (s_net_job == NW_HEAR) { scrubMem(s_job_pass, sizeof(s_job_pass)); return; }
  if (s_net_job == NW_SCAN) { WiFi.scanNetworks(true /* async */); scrubMem(s_job_pass, sizeof(s_job_pass)); return; }
  ntpAskDhcp();
  if (s_net_job == NW_PICK) s_net_scanning = WiFi.scanNetworks(true /* async */) == WIFI_SCAN_RUNNING;
  if (!s_net_scanning) WiFi.begin(s_job_ssid, s_job_pass);
  scrubMem(s_job_pass, sizeof(s_job_pass));
}
static void netTask(void*) {
  netWork();
  s_net_done = true;
  loopnap::wake();
  vTaskDelete(nullptr);
}

// The 2.4 GHz screen has the radio to itself (WideScreen.h): nobody joins.
static bool s_net_barred = false;
static void netWanted(NetWant w, const char* ssid = "", const char* pass = "") {
  if (s_net_barred && w != NW_OFF) return;
  if (ssid != s_fb_ssid) snprintf(s_fb_ssid, sizeof(s_fb_ssid), "%s", ssid);
  if (pass != s_fb_pass) {
    scrubMem(s_fb_pass, sizeof(s_fb_pass));
    snprintf(s_fb_pass, sizeof(s_fb_pass), "%s", pass);
  }
  s_net_want = w;
  netTick();
}
static void netBegin(const char* ssid, const char* pass) {
  crashlog::note("wifi on");
  netWanted(wifiSavedCount() <= 1 ? NW_JOIN : NW_PICK, ssid, pass);
}
// Just this network, no scan (Settings > WiFi checking a password it saved).
static void netJoin(const char* ssid, const char* pass) { netWanted(NW_JOIN, ssid, pass); }
// After NET_FAILED / a timeout: true when the network wasn't there at all
// (else it answered and turned us away: the password, most likely).
static bool netNotFound() { return !netSwitching() && WiFi.status() == WL_NO_SSID_AVAIL; }
static int netState() {
  if (s_net_barred) return NET_FAILED;
  if (netSwitching()) return NET_CONNECTING;
  if (s_net_scanning) {
    int n = WiFi.scanComplete();
    if (n == WIFI_SCAN_RUNNING) return NET_CONNECTING;
    s_net_scanning = false;
    const WifiNet* best = nullptr;
    int best_rssi = -1000;
    for (int i = 0; i < n; i++) {
      int k = wifiFind(WiFi.SSID(i).c_str());
      if (k >= 0 && WiFi.RSSI(i) > best_rssi) { best = &s_nets[k]; best_rssi = WiFi.RSSI(i); }
    }
    WiFi.scanDelete();
    if (best) WiFi.begin(best->ssid, best->pass);
    else WiFi.begin(s_fb_ssid, s_fb_pass);
    scrubMem(s_fb_pass, sizeof(s_fb_pass));
    return NET_CONNECTING;
  }
  switch (WiFi.status()) {
    case WL_CONNECTED:      return NET_UP;
    case WL_CONNECT_FAILED:
    case WL_NO_SSID_AVAIL:  return NET_FAILED;
    case WL_IDLE_STATUS:
    case WL_DISCONNECTED:   return NET_CONNECTING;
    default:                return NET_CONNECTING;
  }
}
// The clock over WiFi (SNTP), while connected: the router's own NTP server
// when its DHCP lease names one (option 42 -- asked for before joining, the
// lease is where it comes from), then public pools. SNTP sets the system time
// itself; ntpTake() hands the time on to rtc_clock (a hardware RTC, if any).
static volatile uint32_t s_ntp_secs = 0;
static char s_ntp_dhcp[16];
// Slot 0 emptied first: it keeps the address it last used (pool.ntp.org's,
// or the last network's router), which ntpStart() would take for this one's.
static void ntpAskDhcp() { esp_sntp_setserver(0, nullptr); esp_sntp_servermode_dhcp(true); }
static void ntpSynced(struct timeval* tv) { s_ntp_secs = (uint32_t)tv->tv_sec; }   // the lwIP task
static void ntpStart() {
  if (esp_sntp_enabled()) esp_sntp_stop();
  esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
  const ip_addr_t* a = esp_sntp_getserver(0);
  const bool router = a && !ip_addr_isany(a);
  if (router) snprintf(s_ntp_dhcp, sizeof(s_ntp_dhcp), "%s", ipaddr_ntoa(a));
  esp_sntp_setservername(0, router ? s_ntp_dhcp : "pool.ntp.org");
  esp_sntp_setservername(1, router ? "pool.ntp.org" : "time.google.com");
  esp_sntp_setservername(2, "time.cloudflare.com");
  sntp_set_time_sync_notification_cb(ntpSynced);
  esp_sntp_init();
}
static void ntpStop() { if (esp_sntp_enabled()) esp_sntp_stop(); }
static uint32_t ntpTake() { uint32_t t = s_ntp_secs; s_ntp_secs = 0; return t; }

// Tasks with a connection of their own (the tile fetch, an update, a coverage
// upload), counted from before it opens until it's closed. Received data still
// waiting in a socket belongs to the WiFi interface: switched off under an
// open connection, that data is freed through an interface that's gone -- a
// crash at the connection's next read or close. So the network is left at
// once, and the radio goes off when the last connection has closed (netTick()).
static volatile int s_net_users = 0;
static void netHold()  { __atomic_add_fetch(&s_net_users, 1, __ATOMIC_SEQ_CST); }
static void netLetGo() { __atomic_sub_fetch(&s_net_users, 1, __ATOMIC_SEQ_CST); loopnap::wake(); }

static void fetchFreeBuffer();
static void fetchClose();
static void netTick() {   // from the loop, asleep or not
  if (s_net_job != NW_NOTHING) {
    if (!s_net_done) return;
    if (s_net_job == NW_OFF) { fetchFreeBuffer(); dmaAfterWifi(); }
    if (s_net_job == NW_PICK && !s_net_scanning && s_net_want == NW_NOTHING)
      scrubMem(s_fb_pass, sizeof(s_fb_pass));
    s_net_hearing = s_net_job == NW_HEAR;
    s_net_job = NW_NOTHING;
  }
  if (s_net_want == NW_NOTHING || (s_net_want == NW_OFF && s_net_users > 0)) return;
  if (s_net_want == NW_OFF && WiFi.getMode() == WIFI_OFF) { s_net_want = NW_NOTHING; dmaAfterWifi(); return; }
  s_net_job = s_net_want;
  s_net_want = NW_NOTHING;
  s_net_done = false;
  if (s_net_job == NW_OFF) crashlog::note("wifi off");
  else dmaForWifi();
  s_net_scanning = false;
  s_net_hearing = false;
  snprintf(s_job_ssid, sizeof(s_job_ssid), "%s", s_fb_ssid);
  scrubMem(s_job_pass, sizeof(s_job_pass));
  snprintf(s_job_pass, sizeof(s_job_pass), "%s", s_fb_pass);
  if (s_net_job != NW_PICK) scrubMem(s_fb_pass, sizeof(s_fb_pass));
  // An internal stack: the driver reads its calibration from the flash. 2.7 KB of it used.
  if (xTaskCreatePinnedToCore(netTask, "net", 4096, nullptr, 1, nullptr, 0) != pdPASS) { netWork(); s_net_done = true; }
}
static void netEnd() {
  if (s_net_job == NW_NOTHING) {   // else the task has it: off once it's done
    if (s_net_scanning) { s_net_scanning = false; WiFi.scanDelete(); }
    if (s_net_users > 0) WiFi.disconnect(false, false, 0);
  }
  fetchClose();
  netWanted(NW_OFF);
}
static void netBar(bool on) {
  if (on == s_net_barred) return;
  if (on) netEnd();
  s_net_barred = on;
}
static bool netQuiet() { return !netSwitching() && WiFi.getMode() == WIFI_OFF; }   // the radio is off, all of it
static bool netStopping() { return s_net_want == NW_OFF || (s_net_want == NW_NOTHING && s_net_job == NW_OFF); }
// The radio on with no network, for DroneRx: whoever wants a network takes it.
// To be asked on every pass of the loop. 0: it's off or in somebody's hands,
// 1: joined to a network, 2: free to go over the channels.
static int netHear(bool on) {
  if (!on) { if (s_net_hearing || s_net_want == NW_HEAR || s_net_job == NW_HEAR) netEnd(); return 0; }
  if (netSwitching()) return 0;
  if (s_net_hearing) return 2;
  if (netQuiet()) netWanted(NW_HEAR);
  return WiFi.getMode() != WIFI_OFF && WiFi.status() == WL_CONNECTED ? 1 : 0;
}
// The network joined (Settings > WiFi marks it), "" when not connected.
static void netSsid(char* out, size_t n) {
  snprintf(out, n, "%s", !netSwitching() && WiFi.getMode() != WIFI_OFF && WiFi.status() == WL_CONNECTED ? WiFi.SSID().c_str() : "");
}
// For the status bar: NET_UP once connected, else NET_OFF (radio off, a scan,
// still connecting).
static int netRadio() { return !netSwitching() && WiFi.getMode() != WIFI_OFF && WiFi.status() == WL_CONNECTED ? NET_UP : NET_OFF; }
// Async scan: scanStart(), then scanResults() returns -1 while running, else
// the count, filling `names` (strongest first, as the driver reports them).
static void scanStart() { netWanted(NW_SCAN); }
static int scanResults(char names[][33], int max) {
  if (netSwitching()) return -1;
  int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) return -1;
  if (n < 0) return 0;
  int k = 0;
  for (int i = 0; i < n && k < max; i++) {
    String s = WiFi.SSID(i);
    if (!s.length()) continue;
    bool dup = false;
    for (int j = 0; j < k; j++) if (strcmp(names[j], s.c_str()) == 0) { dup = true; break; }
    if (dup) continue;
    snprintf(names[k++], 33, "%s", s.c_str());
  }
  WiFi.scanDelete();
  return k;
}

// ── One HTTP GET at a time, on a worker task (core 0) ────────────────────────
// TLS handshakes and slow servers would stall the mesh loop, so the request
// runs on its own task; the UI loop polls. The HTTP connection is reused
// between tiles (keep-alive). Tiles are public pictures, so the TLS peer
// isn't verified (no CA bundle in flash for this). The task runs at the idle
// priority: HTTPClient's read loop only yields with delay(0), which never lets
// a lower-priority task in, so at priority 1 a slow transfer starved IDLE0
// until the task watchdog reset the device.
enum { F_IDLE, F_REQUESTED, F_BUSY, F_DONE, F_FAILED };
static volatile int s_fstate = F_IDLE;
static volatile int s_fcode = 0;
static char     s_furl[320];
static uint8_t* s_fbuf = nullptr;
static size_t   s_fcap = 0;
static volatile size_t s_flen = 0;
static volatile bool s_fabandoned = false;
static volatile bool s_fclose = false;     // the kept connection is to be closed (fetchClose())
static portMUX_TYPE s_fmux = portMUX_INITIALIZER_UNLOCKED;
static TaskHandle_t s_ftask = nullptr;
static uint32_t s_fstart_ms = 0;
static const uint32_t FETCH_MAX_MS = 30000;   // a body still trickling in after this is cut off

// Stream sink for HTTPClient::writeToStream() (which also undoes chunking).
class FetchSink : public Stream {
public:
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t* d, size_t n) override {
    // A stalled server can keep a body trickling in for minutes, each read
    // inside HTTPClient's timeout; cut off, the tile is retried later.
    if (millis() - s_fstart_ms > FETCH_MAX_MS || s_fclose) return 0;
    if (s_flen + n > s_fcap) {
      size_t cap = s_fcap ? s_fcap : 32 * 1024;
      while (cap < s_flen + n) cap *= 2;
      if (cap > 512 * 1024) return 0;
      uint8_t* nb = (uint8_t*)heap_caps_realloc(s_fbuf, cap, MALLOC_CAP_SPIRAM);
      if (!nb) return 0;
      s_fbuf = nb; s_fcap = cap;
    }
    memcpy(s_fbuf + s_flen, d, n);
    s_flen += n;
    return n;
  }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  void flush() override {}
};

static char s_ferr[64] = "";   // why the last request failed (HTTP / TLS), for the popup

// The framework builds mbedTLS with internal-RAM-only buffers (~40 KB per
// session), which Bluedroid + WiFi + LVGL leave too little of: put them in
// PSRAM, falling back to internal RAM.
static void* tlsCalloc(size_t n, size_t size) {
  return heap_caps_calloc_prefer(n, size, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT, MALLOC_CAP_DEFAULT);
}

static void fetchTask(void*) {
  mbedtls_platform_set_calloc_free(tlsCalloc, heap_caps_free);
  WiFiClientSecure tls;
  tls.setInsecure();
  tls.setHandshakeTimeout(20);   // seconds (default 120)
  WiFiClient plain;
  HTTPClient http;
  http.setReuse(true);
  http.setConnectTimeout(10000);
  http.setTimeout(15000);
  http.setUserAgent("MeshCore-Solo/1.0 (LoRa handheld; offline map download)");
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);   // a server of layers.txt that moved its tiles
  bool held = false;   // counted in s_net_users: a connection may be open
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    if (s_fclose) {
      s_fclose = false;
      tls.stop();
      plain.stop();
      if (held) { held = false; netLetGo(); }
    }
    if (s_fstate != F_REQUESTED) continue;
    if (!held) { held = true; netHold(); }
    s_fstate = F_BUSY;
    s_flen = 0;
    s_fstart_ms = millis();
    bool https = strncmp(s_furl, "https:", 6) == 0;
    int code = -1;
    s_ferr[0] = '\0';
    if (https ? http.begin(tls, s_furl) : http.begin(plain, s_furl)) {
      code = http.GET();
      if (code == 200) {
        FetchSink sink;
        if (http.writeToStream(&sink) < 0) {
          code = -1;
          textfit::copy(s_ferr, sizeof(s_ferr), millis() - s_fstart_ms > FETCH_MAX_MS ? TR("too slow (30 s)") : TR("read failed / out of memory"));
        }
      } else if (code < 0) {
        char tls_err[40] = "";
        if (https && tls.lastError(tls_err, sizeof(tls_err)) != 0 && tls_err[0])
          snprintf(s_ferr, sizeof(s_ferr), "TLS: %s", tls_err);
        else
          snprintf(s_ferr, sizeof(s_ferr), "%s", HTTPClient::errorToString(code).c_str());
      } else {
        snprintf(s_ferr, sizeof(s_ferr), "HTTP %d", code);
      }
      http.end();
    } else {
      textfit::copy(s_ferr, sizeof(s_ferr), TR("bad URL"));
    }
    s_fcode = code;
    portENTER_CRITICAL(&s_fmux);   // against fetchAbandon() on the UI core: test and set as one
    if (s_fabandoned) { s_fabandoned = false; s_fstate = F_IDLE; }   // nobody wants it any more
    else s_fstate = code == 200 ? F_DONE : F_FAILED;
    portEXIT_CRITICAL(&s_fmux);
  }
}

// 1 = started, 0 = busy (an abandoned request is still finishing), -1 = no
// memory for the worker task.
static int fetchStart(const char* url) {
  if (s_fstate != F_IDLE) return 0;
  // The stack in PSRAM, as the tile decoder's (TileCache.h): WiFi needs the internal RAM.
  if (!s_ftask && xTaskCreatePinnedToCoreWithCaps(fetchTask, "tilefetch", 10240, nullptr, tskIDLE_PRIORITY, &s_ftask, 0,
                                                  MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
    s_ftask = nullptr;
    return -1;
  }
  snprintf(s_furl, sizeof(s_furl), "%s", url);
  s_fstate = F_REQUESTED;
  xTaskNotifyGive(s_ftask);
  return 1;
}
// 0 = in flight, 1 = done (fetchData valid until fetchRelease), <0 = failed (-HTTP status)
static int fetchPoll() {
  int st = s_fstate;
  if (st == F_DONE) return 1;
  if (st == F_FAILED) return s_fcode > 0 ? -s_fcode : -1;
  return 0;
}
static const uint8_t* fetchData(size_t& len) { len = s_flen; return s_fbuf; }
static void fetchRelease() { if (s_fstate == F_DONE || s_fstate == F_FAILED) s_fstate = F_IDLE; }
// Stop caring about the request in flight; it completes (or fails) on its own.
static void fetchAbandon() {
  // Locked with the task's finish: a request ending between the test and the
  // set would otherwise stay DONE with nobody to release it (fetchStart() busy
  // for good) and leave the flag to drop the next request's answer.
  portENTER_CRITICAL(&s_fmux);
  if (s_fstate == F_REQUESTED || s_fstate == F_BUSY) s_fabandoned = true;
  else if (s_fstate == F_DONE || s_fstate == F_FAILED) s_fstate = F_IDLE;
  portEXIT_CRITICAL(&s_fmux);
}
static const char* fetchError() { return s_ferr; }
// The connection kept for the next request closed, by the task that owns it;
// a request in flight is cut short first.
static void fetchClose() {
  if (!s_ftask) return;
  s_fclose = true;
  xTaskNotifyGive(s_ftask);
}
// WiFi off: the response buffer (grown to the biggest tile or update chunk,
// up to 512 KB of PSRAM) given back, unless a request is still finishing.
static void fetchFreeBuffer() {
  if (s_fstate != F_IDLE) return;
  heap_caps_free(s_fbuf);
  s_fbuf = nullptr;
  s_fcap = 0;
  s_flen = 0;
}

#elif defined(SIM_PLATFORM)
// The simulator: in the browser (variants/sim/build_wasm.sh, SIM_UI=lvgl)
// SimLcdDisplay blits to a <canvas> and the host page feeds the mouse in as
// touch; in the native tests it is a picture in memory, touched by `tap` and
// `swipe` (fakeTouch()).

// The device's NVS (Preferences) as a table for the session: the UI settings
// below read and write it by the same names. A simulated device (SIM_SERIAL)
// keeps it in a file: a line each, tabs between.
namespace nvs {
struct Kv { char ns[10]; char key[10]; char val[600]; };
static Kv s_kv[32];
static int s_kv_n = 0;
#ifdef SIM_SERIAL
static const char* const KEPT = SIM_FS_DIR "/nvs.txt";
static void load() {
  static bool done = false;
  if (done) return;
  done = true;
  FILE* f = fopen(KEPT, "r");
  if (!f) return;
  char line[640];
  while (s_kv_n < (int)(sizeof(s_kv) / sizeof(s_kv[0])) && fgets(line, sizeof(line), f)) {
    line[strcspn(line, "\n")] = 0;
    char* key = strchr(line, '\t');
    char* val = key ? strchr(key + 1, '\t') : nullptr;
    if (!val) continue;
    *key++ = 0;
    *val++ = 0;
    Kv& k = s_kv[s_kv_n++];
    snprintf(k.ns, sizeof(k.ns), "%s", line);
    snprintf(k.key, sizeof(k.key), "%s", key);
    snprintf(k.val, sizeof(k.val), "%s", val);
  }
  fclose(f);
}
static void save() {
  FILE* f = fopen(KEPT, "w");
  if (!f) return;
  for (int i = 0; i < s_kv_n; i++) fprintf(f, "%s\t%s\t%s\n", s_kv[i].ns, s_kv[i].key, s_kv[i].val);
  fclose(f);
}
#else
static void load() {}
static void save() {}
#endif
static Kv* find(const char* ns, const char* key, bool add) {
  load();
  for (int i = 0; i < s_kv_n; i++) if (!strcmp(s_kv[i].ns, ns) && !strcmp(s_kv[i].key, key)) return &s_kv[i];
  if (!add || s_kv_n >= (int)(sizeof(s_kv) / sizeof(s_kv[0]))) return nullptr;
  Kv* k = &s_kv[s_kv_n++];
  snprintf(k->ns, sizeof(k->ns), "%s", ns);
  snprintf(k->key, sizeof(k->key), "%s", key);
  return k;
}
static int getInt(const char* ns, const char* key, int def) { Kv* k = find(ns, key, false); return k ? atoi(k->val) : def; }
static void putInt(const char* ns, const char* key, int v) { if (Kv* k = find(ns, key, true)) { snprintf(k->val, sizeof(k->val), "%d", v); save(); } }
static bool getBool(const char* ns, const char* key, bool def) { return getInt(ns, key, def) != 0; }
static void putBool(const char* ns, const char* key, bool v) { putInt(ns, key, v); }
static int  getI8(const char* ns, const char* key, int def) { return getInt(ns, key, def); }
static void putI8(const char* ns, const char* key, int v) { putInt(ns, key, v); }
static int  getU8(const char* ns, const char* key, int def) { return getInt(ns, key, def); }
static void putU8(const char* ns, const char* key, int v) { putInt(ns, key, v); }
static void getStr(const char* ns, const char* key, char* out, size_t n) { Kv* k = find(ns, key, false); snprintf(out, n, "%s", k ? k->val : ""); }
static void putStr(const char* ns, const char* key, const char* v) { if (Kv* k = find(ns, key, true)) { snprintf(k->val, sizeof(k->val), "%s", v); save(); } }
}  // namespace nvs

static bool s_swallow = false;

static void flushCb(lv_display_t* disp, const lv_area_t* area, uint8_t* px_map) {
  shotCopy(area, px_map);
  display.blit(area->x1, area->y1, area->x2 - area->x1 + 1, area->y2 - area->y1 + 1,
               (const uint16_t*)px_map);
  lv_display_flush_ready(disp);
}

static void touchCb(lv_indev_t* indev, lv_indev_data_t* data) {
  (void)indev;
  if (fakeFinger(data)) return;
  const SimLcdDisplay::Touch& t = SimLcdDisplay::touchState();
  if (s_swallow) {
    if (!t.down) s_swallow = false;
    data->state = LV_INDEV_STATE_RELEASED;
    return;
  }
  data->state = t.down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
  data->point.x = t.x;
  data->point.y = t.y;
}

static bool begin() {
  lv_display_t* disp = lv_display_create(SimLcdDisplay::W, SimLcdDisplay::H);
  lv_display_set_flush_cb(disp, flushCb);
  static uint8_t buf[SimLcdDisplay::W * 40 * 2];   // 40 lines (the board: two half screens)
  lv_display_set_buffers(disp, buf, nullptr, sizeof(buf), LV_DISPLAY_RENDER_MODE_PARTIAL);

  lv_indev_t* indev = lv_indev_create();
  lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(indev, touchCb);
  return true;
}

static bool touched() { return SimLcdDisplay::touchState().down; }
static void swallowTouch() { s_swallow = true; }
static void powerSave(bool, bool) {}   // the browser's page loop runs the sim
static void cpuSlow(bool) {}
static void panelSettle() {}
static void dmaLend(bool) {}
static void cpuKeep(bool) {}
static void cpuDoze(bool) {}
static void idle(uint32_t) {}
static void setBacklightPct(uint8_t pct) { (void)pct; }   // the browser canvas has no backlight
static void backlightFadeIn() {}

// The host page preloads map tiles into the in-memory FS under /sdcard/maps.
static bool storageMounted() { return true; }
static bool mountStorage() { return true; }
static void rmTree(const char* path) {
  if (DIR* d = opendir(path)) {
    while (struct dirent* de = readdir(d)) {
      if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
      char p[256];
      snprintf(p, sizeof(p), "%s/%s", path, de->d_name);
      struct stat st;
      if (stat(p, &st) == 0 && S_ISDIR(st.st_mode)) { rmTree(p); rmdir(p); }
      else remove(p);
    }
    closedir(d);
  }
}
static bool formatCard() { rmTree(SD_ROOT); return true; }   // the MEMFS card: emptied
static bool s_sim_usb = false;   // `usb 1`: a computer on the cable (TestCommands.h)
static bool usbHost() { return s_sim_usb; }
static bool s_sim_lent = false;
static bool usbDriveOn() { return s_sim_lent; }
static bool usbDriveStart() { return s_sim_lent = true; }
static bool usbDriveDone() { return s_sim_lent && !s_sim_usb; }
static void usbDriveStop() { s_sim_lent = false; }
#ifdef SIM_SERIAL
static void restart() { board.reboot(); }
#else
static void restart() {}   // the page's Reset does that
#endif

// The browser is always online; saved WiFi networks only live for the session.
#ifdef SIM_SERIAL   // a simulated device: on the computer's own network from the start
static void wifiStoreLoad() { s_nets[0] = { "This computer", "" }; s_net_count = 1; }
#else
static void wifiStoreLoad() { s_net_count = 0; }
#endif
static void wifiStoreWrite() {}
// The browser has no card: a nominal 32 GB, used = what the files add up to
// (the storage screen counts them anyway; it passes that in).
static bool sdInfo(uint64_t& total, uint64_t& used, uint64_t& card) { total = card = 32ULL << 30; used = 0; return true; }
#ifdef SIM_FS_DIR
static const char* const FLASH_ROOT = SIM_FS_DIR;
#else
static const char* const FLASH_ROOT = "/sim_data";
#endif
static const char* resetReason() { return TRN("Power on"); }
static bool crashSummary(char*, size_t) { return false; }
static void flashAsk() {}
static bool flashInfo(uint64_t& total, uint64_t& used) { total = 1536ULL << 10; used = 0; return true; }
static bool s_net_on = false;
static void netBegin(const char*, const char*) { s_net_on = true; }
static void netJoin(const char*, const char*) { s_net_on = true; }
static bool netNotFound() { return false; }
static int  netState() { return NET_UP; }
static void netEnd() { s_net_on = false; }
static void netBar(bool) {}
static bool netQuiet() { return !s_net_on; }
static bool netStopping() { return false; }
static int netHear(bool on) { return on ? 2 : 0; }
static void netTick() {}
static int  netRadio() { return s_net_on ? NET_UP : NET_OFF; }
static void ntpStart() {}   // the browser's clock is the computer's already
static void ntpStop() {}
static uint32_t ntpTake() { return 0; }
static void netSsid(char* out, size_t n) { const WifiNet* w = wifiSaved(0); snprintf(out, n, "%s", s_net_on && w ? w->ssid : ""); }
static uint32_t s_scan_at = 0;
static void scanStart() { s_scan_at = millis(); }
static int scanResults(char names[][33], int max) {   // a pretend scan, for the UI
  if (millis() - s_scan_at < 800) return -1;
  static const char* const FAKE[] = { "Sim-Home", "Sim-Office", "Cafe Guest" };
  int n = 0;
  for (; n < 3 && n < max; n++) snprintf(names[n], 33, "%s", FAKE[n]);
  return n;
}

// fetch() through emscripten's Fetch API (the tile server must allow CORS,
// which OpenTopoMap does).
enum { F_IDLE, F_BUSY, F_DONE, F_FAILED };
static int      s_fstate = F_IDLE;
static int      s_fcode = 0;
static uint8_t* s_fbuf = nullptr;
static size_t   s_flen = 0;
static bool     s_fabandoned = false;

#ifdef __EMSCRIPTEN__
static void fetchDone(emscripten_fetch_t* f) {
  if (!s_fabandoned) {
    s_fcode = f->status;
    free(s_fbuf);
    s_fbuf = nullptr;
    s_flen = 0;
    if (f->status == 200 && f->numBytes > 0 && (s_fbuf = (uint8_t*)malloc(f->numBytes))) {
      memcpy(s_fbuf, f->data, f->numBytes);
      s_flen = f->numBytes;
      s_fstate = F_DONE;
    } else {
      s_fstate = F_FAILED;
    }
  } else {
    s_fstate = F_IDLE;
  }
  s_fabandoned = false;
  emscripten_fetch_close(f);
}

#endif

#ifdef SIM_SERIAL
// A simulated device: curl beside it, its answer (the body, then the HTTP code's
// three digits) read as it comes, never waited for.
static pid_t s_curl = 0;
static int s_curl_out = -1;
static std::vector<uint8_t> s_curl_got;
static bool curlStart(const char* url) {
  int p[2];
  if (pipe(p)) return false;
  fcntl(p[0], F_SETFD, FD_CLOEXEC);
  posix_spawn_file_actions_t a;
  posix_spawn_file_actions_init(&a);
  posix_spawn_file_actions_adddup2(&a, p[1], STDOUT_FILENO);
  posix_spawn_file_actions_addclose(&a, p[1]);
  const char* const argv[] = { "curl", "-s", "-L", "--proto", "=http,https", "--max-time", "20", "-w", "%{http_code}",
                               "-A", "MeshCore-Solo/1.0 (LoRa handheld; simulated)", "--", url, nullptr };
  const int e = posix_spawnp(&s_curl, "curl", &a, nullptr, (char* const*)argv, environ);
  posix_spawn_file_actions_destroy(&a);
  close(p[1]);
  if (e) { close(p[0]); s_curl = 0; return false; }
  fcntl(p[0], F_SETFL, O_NONBLOCK);
  s_curl_out = p[0];
  s_curl_got.clear();
  return true;
}
static void curlPoll() {
  if (!s_curl) return;
  uint8_t b[8192];
  ssize_t n;
  while ((n = read(s_curl_out, b, sizeof(b))) > 0) s_curl_got.insert(s_curl_got.end(), b, b + n);
  if (n < 0) return;   // more to come
  close(s_curl_out);
  waitpid(s_curl, nullptr, 0);   // its end is closed: it's gone, or going
  s_curl = 0;
  const size_t all = s_curl_got.size();
  s_fcode = 0;
  for (size_t i = all < 3 ? all : all - 3; i < all; i++) s_fcode = s_fcode * 10 + (s_curl_got[i] - '0');
  if (s_fabandoned) { s_fabandoned = false; s_fstate = F_IDLE; return; }
  free(s_fbuf);
  s_fbuf = nullptr;
  s_flen = 0;
  s_fstate = F_FAILED;
  if (s_fcode == 200 && all > 3 && (s_fbuf = (uint8_t*)malloc(all - 3))) {
    memcpy(s_fbuf, s_curl_got.data(), s_flen = all - 3);
    s_fstate = F_DONE;
  }
}
#endif

static int fetchStart(const char* url) {   // 1 started, 0 busy
#ifdef SIM_SERIAL
  curlPoll();   // one given up on, over since?
#endif
  if (s_fstate != F_IDLE) return 0;
#ifdef __EMSCRIPTEN__
  emscripten_fetch_attr_t a;
  emscripten_fetch_attr_init(&a);
  strcpy(a.requestMethod, "GET");
  a.attributes = EMSCRIPTEN_FETCH_LOAD_TO_MEMORY;
  a.onsuccess = fetchDone;
  a.onerror = fetchDone;
  s_fstate = F_BUSY;
  emscripten_fetch(&a, url);
#elif defined(SIM_SERIAL)   // the computer's curl, as the board asks (its HTTPClient, above)
  if (!curlStart(url)) { s_fcode = 0; s_fstate = F_FAILED; return 1; }
  s_fstate = F_BUSY;
#else
  std::vector<uint8_t> body;   // the native tests: no network but the server one gives
  s_fcode = sim_server() ? sim_server()(url, body) : 0;
  s_fstate = F_FAILED;
  free(s_fbuf);
  s_fbuf = nullptr;
  s_flen = 0;
  if (s_fcode == 200 && !body.empty() && (s_fbuf = (uint8_t*)malloc(body.size()))) {
    memcpy(s_fbuf, body.data(), s_flen = body.size());
    s_fstate = F_DONE;
  }
#endif
  return 1;
}
static int fetchPoll() {
#ifdef SIM_SERIAL
  curlPoll();
#endif
  if (s_fstate == F_DONE) return 1;
  if (s_fstate == F_FAILED) return s_fcode > 0 ? -s_fcode : -1;
  return 0;
}
static const uint8_t* fetchData(size_t& len) { len = s_flen; return s_fbuf; }
static void fetchRelease() { if (s_fstate == F_DONE || s_fstate == F_FAILED) s_fstate = F_IDLE; }
static void fetchAbandon() { if (s_fstate == F_BUSY) s_fabandoned = true; else fetchRelease(); }
static const char* fetchError() { return s_fcode > 0 && s_fcode != 200 ? TR("HTTP error") : s_fcode == 0 ? TR("network / CORS") : ""; }

#else
  #error "ui-lvgl: no LVGL port for this board (see LvglPort.h)"
#endif

// ── UI settings kept outside NodePrefs (nvs:: above: NVS, or the session) ──
// Settings > WiFi's switch: off keeps the radio off for everything (scan, map
// download). Kept with the credentials.
static int8_t s_wifi_allowed = -1;   // read once (the status bar asks every second)
static bool wifiAllowed() {
  if (s_wifi_allowed < 0) s_wifi_allowed = nvs::getBool("mc_wifi", "on", true);
  return s_wifi_allowed;
}
static void setWifiAllowed(bool on) { s_wifi_allowed = on; nvs::putBool("mc_wifi", "on", on); }
// Map tools > Live tiles: missing tiles fetched over WiFi while the map is open.
static bool liveTiles() { return nvs::getBool("mc_wifi", "live", true); }
static void setLiveTiles(bool on) { nvs::putBool("mc_wifi", "live", on); }
// Map tools > Hiking trails: the Waymarked Trails overlay over the map.
static bool trailsOn() { return nvs::getBool("mc_ui", "trails", false); }
static void setTrailsOn(bool on) { nvs::putBool("mc_ui", "trails", on); }
// Map tools > Heading up: the map turned so that the way you face is up.
static bool headingUp() { return nvs::getBool("mc_ui", "turn", false); }
static void setHeadingUp(bool on) { nvs::putBool("mc_ui", "turn", on); }
// Map tools > Map: the base layer (map/MapLayers.h).
static int  mapLayer() { return nvs::getU8("mc_ui", "layer", 0); }
static void setMapLayer(int i) { nvs::putU8("mc_ui", "layer", i); }
// Map tools > Vector map (test). Unfinished: on only in a -D MAP_VECTOR build,
// off (and its switch gone) otherwise, whatever was saved.
#ifdef MAP_VECTOR
static bool vectorOn() { return nvs::getBool("mc_ui", "vector", false); }
#else
static bool vectorOn() { return false; }
#endif
static void setVectorOn(bool on) { nvs::putBool("mc_ui", "vector", on); }

// Accent colour (Settings > Display): an index into theme::ACCENTS.
static int loadAccent() { return nvs::getU8("mc_ui", "accent", 0); }
static void saveAccent(int idx) { nvs::putU8("mc_ui", "accent", idx); }
// Settings > Display > Theme: light (else dark), applied at start.
static bool loadLight() { return nvs::getU8("mc_ui", "light", 0) != 0; }
static void saveLight(bool on) { nvs::putU8("mc_ui", "light", on ? 1 : 0); }
// Settings > Storage > Kept per conversation (an index into histstore::KEEP).
static int loadHistKeep() { return nvs::getI8("mc_ui", "hkeep", -1); }
static void saveHistKeep(int idx) { nvs::putI8("mc_ui", "hkeep", idx); }
// Settings > Storage > Live map tiles: index into mapview::LIVE_CAP_MB, -1 = default.
static int loadLiveCap() { return nvs::getI8("mc_ui", "ltcap", -1); }
static void saveLiveCap(int idx) { nvs::putI8("mc_ui", "ltcap", idx); }
// Settings > Display > Tap to wake: a touch turns the dark screen on
// (off: only the top button does).
static bool loadTapWake() { return nvs::getBool("mc_ui", "tapwake", true); }
static void saveTapWake(bool on) { nvs::putBool("mc_ui", "tapwake", on); }
// Messages: which sections are folded (bit per section).
static int loadChatFold() { return nvs::getU8("mc_ui", "chfold", 0); }
static void saveChatFold(int bits) { nvs::putU8("mc_ui", "chfold", bits); }
// Home's apps: their letters in the user's order, a hidden one in lower case.
static void loadHomeApps(char* out, size_t n) { nvs::getStr("mc_ui", "apps", out, n); }
static void saveHomeApps(const char* v) { nvs::putStr("mc_ui", "apps", v); }

}  // namespace lvport
