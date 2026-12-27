#pragma once

#include <helpers/ui/DisplayDriver.h>
#include <cstdio>
#include <cstring>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

// Height of the OLED: 64, or 128 for a square SH1107 (build_wasm.sh
// SIM_OLED=square, env:native_screen_square).
#ifndef SIM_OLED_H
  #define SIM_OLED_H 64
#endif

#ifndef __EMSCRIPTEN__
#include <string>
#include <vector>
// The native builds: the texts of the frame being drawn, and of the last
// whole one, each where it was put and how big (the native tests' eyes).
struct SimText { int x, y, w, h; std::string s; };
inline std::vector<SimText>& sim_texts() { static std::vector<SimText> v; return v; }
inline std::vector<SimText>& sim_texts_shown() { static std::vector<SimText> v; return v; }

// DisplayDriver for the native sim build: an in-memory framebuffer printed to
// stdout as ASCII/block-art on endFrame(), so the real UITask/menu system's draw
// calls are visible in a terminal.
//
// 128 x SIM_OLED_H with the misc-fixed font's real widths, so layout math in the
// real screens behaves exactly as on an OLED board built with
// OLED_MISC_FIXED_FONT=1. For terminal rendering it's downsampled onto a
// coarser CELL_W x CELL_H-pixel grid:
//   - fillRect()/drawRect()/drawXbm() mark the cells they cover as "filled"
//     (drawXbm -- icons -- has no real bitmap to rasterize in ASCII, so it's
//     approximated as a solid block, same as a fillRect over that area).
//   - print() does NOT rasterize a bitmap font -- it places the real
//     characters of the real string into the grid at the (approximate)
//     cursor cell, which is what actually makes the output legible. Real
//     text always wins over a "filled" block in the same cell.
class SimDisplayDriver : public DisplayDriver {
  static const int CELL_W = 2;   // pixels per terminal column
  static const int CELL_H = 2;   // pixels per terminal row
  static const int COLS = 128 / CELL_W;   // 64
  static const int ROWS = SIM_OLED_H / CELL_H;

  bool _on = false;
  int _cursor_x = 0, _cursor_y = 0;
  ColorVal _color = UIColor::primary_txt;
  bool _filled[ROWS][COLS];
  char _text[ROWS][COLS];     // 0 = no character placed
  uint8_t _px[128 * SIM_OLED_H / 8];   // the picture itself, in an SH1106's pages (screenshots)
  int _text_sz = 1;
  int _frame_no = 0;

  void cellOf(int px, int py, int& cx, int& cy) const {
    cx = px / CELL_W; cy = py / CELL_H;
  }

public:
  SimDisplayDriver() : DisplayDriver(128, SIM_OLED_H) { clearBuffers(); }

  bool begin() { _on = true; return true; }

  void clearBuffers() {
    memset(_filled, 0, sizeof(_filled));
    memset(_text, 0, sizeof(_text));
    memset(_px, 0, sizeof(_px));
  }
  void pixel(int x, int y, bool lit) {
    if (x < 0 || y < 0 || x >= 128 || y >= SIM_OLED_H) return;
    uint8_t& b = _px[y / 8 * 128 + x];
    b = lit ? b | 1 << (y & 7) : b & ~(1 << (y & 7));
  }
  bool lit(int x, int y) const { return _px[y / 8 * 128 + x] >> (y & 7) & 1; }   // for the tests' pictures
#ifdef ENABLE_SCREENSHOT
  const uint8_t* getBuffer() override { return _px; }
  uint16_t getBufferSize() override { return sizeof(_px); }
#endif

  bool isOn() override { return _on; }
  void turnOn() override { _on = true; }
  void turnOff() override { _on = false; }
  void clear() override { clearBuffers(); }

  void startFrame(ColorVal bkg = UIColor::window_bkg) override {
    clearBuffers();
    sim_texts().clear();
    _color = UIColor::primary_txt;
    _text_sz = 1;
  }

  void setTextSize(int sz) override { _text_sz = sz; }   // measured, though one size in ASCII output
  int getCharWidth() const override { return 6 * _text_sz; }
  int getLineHeight() const override { return 9 * _text_sz; }
  bool isSingleFont() const override { return true; }
  void translateUTF8ToBlocks(char* dest, const char* src, size_t dest_size) override {   // as SimDisplayDriverCanvas's
    snprintf(dest, dest_size, "%s", src);
  }

  void setColor(ColorVal c) override { _color = c; }

  void setCursor(int x, int y) override { _cursor_x = x; _cursor_y = y; }

  void print(const char* str) override {
    if (!str) return;
    sim_texts().push_back({ _cursor_x, _cursor_y, getTextWidth(str), getLineHeight(), str });
    printPixels(str);
    int cx, cy;
    cellOf(_cursor_x, _cursor_y, cx, cy);
    int col = cx;
    for (const char* p = str; *p; p++) {
      if (*p == '\n') { cy++; col = cx; continue; }
      if (col >= 0 && col < COLS && cy >= 0 && cy < ROWS) {
        _text[cy][col] = (*p >= 32 && *p < 127) ? *p : '?';
      }
      col++;
    }
    // advance cursor horizontally by the printed width, like a real display
    _cursor_x += getTextWidth(str);
  }

  void fillRect(int x, int y, int w, int h) override { markRect(x, y, w, h); }
  void drawRect(int x, int y, int w, int h) override {
    markRect(x, y, w, 1);
    markRect(x, y + h - 1, w, 1);
    markRect(x, y, 1, h);
    markRect(x + w - 1, y, 1, h);
  }
  void drawXbm(int x, int y, const uint8_t* bits, int w, int h) override {
    markCells(x, y, w, h);   // icon placeholder: solid block (see class comment)
    for (int r = 0; r < h; r++)
      for (int c = 0; c < w; c++)
        if (bits[r * ((w + 7) / 8) + c / 8] & (0x80 >> (c & 7))) pixel(x + c, y + r, _color != UIColor::window_bkg);
  }

  uint16_t getTextWidth(const char* str) override;       // target.cpp, as SimDisplayDriverCanvas's
  uint16_t getCodepointWidth(uint32_t cp) override;

  void endFrame() override {
    sim_texts_shown() = sim_texts();
#ifdef SIM_DISPLAY_QUIET
    return;   // the native tests (test/test_firmware_*): no frames in their output
#endif
    printf("\n===== SimDisplayDriver frame #%d =====\n", _frame_no++);
    printf("+");
    for (int c = 0; c < COLS; c++) printf("-");
    printf("+\n");
    for (int r = 0; r < ROWS; r++) {
      printf("|");
      for (int c = 0; c < COLS; c++) {
        char ch = _text[r][c];
        if (ch) putchar(ch);
        else if (_filled[r][c]) putchar('#');
        else putchar(' ');
      }
      printf("|\n");
    }
    printf("+");
    for (int c = 0; c < COLS; c++) printf("-");
    printf("+\n");
    fflush(stdout);
  }

private:
  void printPixels(const char* str);   // target.cpp: the real font
  void markRect(int x, int y, int w, int h) {
    markCells(x, y, w, h);
    for (int r = y; r < y + h; r++)
      for (int c = x; c < x + w; c++) pixel(c, r, _color != UIColor::window_bkg);
  }
  void markCells(int x, int y, int w, int h) {
    bool lit = (_color != UIColor::window_bkg);
    int cx0, cy0, cx1, cy1;
    cellOf(x, y, cx0, cy0);
    cellOf(x + w - 1, y + h - 1, cx1, cy1);
    for (int r = cy0; r <= cy1; r++) {
      if (r < 0 || r >= ROWS) continue;
      for (int c = cx0; c <= cx1; c++) {
        if (c < 0 || c >= COLS) continue;
        _filled[r][c] = lit;
      }
    }
  }
};

// The Wio Tracker L2's LCD (ui-lvgl): LVGL's picture kept in memory, its size
// and turnOn()/turnOff() as SimLcdDisplay has them in the browser below.
class SimLcdDisplay : public DisplayDriver {
  bool _on = false;
public:
  static const int W = 320, H = 240;
  uint16_t px[W * H] = {};   // RGB565
  SimLcdDisplay() : DisplayDriver(W, H) { }

  struct Touch { int x, y; bool down; };
  static Touch& touchState() { static Touch t = {0, 0, false}; return t; }

  bool begin() { _on = true; return true; }
  void blit(int x, int y, int w, int h, const uint16_t* from) {
    if (!_on || x < 0 || y < 0 || x + w > W || y + h > H) return;
    for (int i = 0; i < h; i++) memcpy(px + (y + i) * W + x, from + i * w, w * sizeof(uint16_t));
  }
  bool isOn() override { return _on; }
  void turnOn() override { _on = true; }
  void turnOff() override { _on = false; }
  void clear() override { }
  void startFrame(ColorVal bkg = UIColor::window_bkg) override { (void)bkg; }
  void setTextSize(int sz) override { (void)sz; }
  void setColor(ColorVal c) override { (void)c; }
  void setCursor(int x, int y) override { (void)x; (void)y; }
  void print(const char* str) override { (void)str; }
  void fillRect(int x, int y, int w, int h) override { (void)x; (void)y; (void)w; (void)h; }
  void drawRect(int x, int y, int w, int h) override { (void)x; (void)y; (void)w; (void)h; }
  void drawXbm(int x, int y, const uint8_t* bits, int w, int h) override { (void)x; (void)y; (void)bits; (void)w; (void)h; }
  uint16_t getTextWidth(const char* str) override { return str ? strlen(str) * 6 : 0; }
  void endFrame() override { }
};

#else // __EMSCRIPTEN__
// ---------------------------------------------------------------------
// DisplayDriver backend that draws to an HTML5 <canvas>, selected by
// DISPLAY_CLASS=SimDisplayDriverCanvas (build_wasm.sh). The native build uses
// SimDisplayDriver above.
//
// Every draw call goes straight through the canvas 2D API (EM_ASM, on the main
// thread). All draws of a frame happen within one JS tick, so the browser never
// paints a partial frame and no buffer in C++ is needed.
//
// The context is cached on Module.__simCtx, not on `window`: `window` is one
// object shared by every instance on the page, Module is one per instance.
// The element is "sim-canvas", or "sim-canvas-<tag>" for an instance with
// Module['simInstanceTag'], so two instances never share a <canvas>.
class SimDisplayDriverCanvas : public DisplayDriver {
  bool _on = false;
  int _cursor_x = 0, _cursor_y = 0;
  ColorVal _color = UIColor::primary_txt;
  int _text_sz = 1;

public:
  SimDisplayDriverCanvas() : DisplayDriver(128, SIM_OLED_H) { }

  bool begin() {
    _on = true;
    EM_ASM({
      var tag = (typeof Module !== 'undefined' && Module['simInstanceTag']) ? Module['simInstanceTag'] : '';
      var id = tag ? ('sim-canvas-' + tag) : 'sim-canvas';
      var c = document.getElementById(id);
      if (!c) { console.error('[sim] #' + id + ' not found in the host page'); return; }
      // The page's canvas is the 128x64 one; a taller panel (SIM_OLED=square:
      // the Muzi Base's 128x128 SH1107) resizes it, CSS scale kept.
      if (c.height !== $0) {
        var scale = c.clientWidth ? c.clientWidth / c.width : 4;
        c.height = $0;
        c.style.height = Math.round($0 * scale) + 'px';
      }
      Module.__simCtx = c.getContext('2d');
      Module.__simCtx.imageSmoothingEnabled = false;
    }, SIM_OLED_H);
    return true;
  }

  bool isOn() override { return _on; }
  void turnOn() override { _on = true; }
  void turnOff() override {
    _on = false;
    EM_ASM({
      if (!Module.__simCtx) return;
      Module.__simCtx.fillStyle = '#000';
      Module.__simCtx.fillRect(0, 0, 128, $0);
    }, SIM_OLED_H);
  }
  void clear() override { turnOff(); _on = true; }

  void startFrame(ColorVal bkg = UIColor::window_bkg) override {
    _color = UIColor::primary_txt;
    EM_ASM({
      if (!Module.__simCtx) return;
      Module.__simCtx.fillStyle = '#000';
      Module.__simCtx.fillRect(0, 0, 128, $0);
    }, SIM_OLED_H);
  }

  void setTextSize(int sz) override { _text_sz = sz; }
  void setColor(ColorVal c) override { _color = c; }
  void setCursor(int x, int y) override { _cursor_x = x; _cursor_y = y; }

  // MiscFixed's real metrics (6px advance, 9px row height -- see
  // src/helpers/ui/MiscFixedFont.h), scaled by the current text size, same
  // as a real board's SSD1306Display::getCharWidth()/getLineHeight() do.
  // DisplayDriver.h's own defaults (6/8, unscaled) would make the Clock
  // screen's setTextSize(2)/(4) big-digit layout math (drawBig()'s width
  // centring, line spacing) come out wrong -- half-size digits crowded on
  // top of each other -- even though print() itself renders them at the
  // right size once _text_sz reaches it (see target.cpp).
  int getCharWidth() const override { return 6 * _text_sz; }
  int getLineHeight() const override { return 9 * _text_sz; }

  // Misc-fixed 6x9 is this backend's one and only font, exactly like a real
  // SSD1306Display/SH1106Display built with OLED_MISC_FIXED_FONT=1 (both
  // return true here too). UITask's status-bar indicator height keys off
  // this (`ind_h = display.isSingleFont() ? lh - 2 : lh`, UITask.cpp) -- left
  // at the base class's false, the sim drew that row 2px taller than the
  // real board it's mirroring.
  bool isSingleFont() const override { return true; }

  // White-on-black palette (matches a real monochrome SSD1306/SH1106 OLED):
  // the sim's UIColor palette (target.cpp) is 0 for background, 1 for ink.
  static const char* jsColor(ColorVal c) { return c == 0 ? "#000" : "#fff"; }

  // Real bitmap-font rendering (byte-identical glyphs to a real MeshCore-Solo
  // board with OLED_MISC_FIXED_FONT=1 -- see solo/heltec_v3/platformio.ini),
  // not the browser's own system font -- defined out-of-line in target.cpp,
  // the one Emscripten-only translation unit allowed to pull in
  // MiscFixedRenderer.h (its own header comment: including it from more than
  // one .cpp would duplicate the font's static const tables in each).
  void print(const char* str) override;

  // Real MiscFixedFont covers the full glyph set print() draws above, so
  // unlike DisplayDriver's base assumption ("no extended glyphs -- fall back
  // to transliterateCodepoint()'s ASCII substitution"), this driver never
  // needs that. Matches a real board's SH1106Display/SSD1306Display, whose
  // own translateUTF8ToBlocks() override (gated on _single_font) does the
  // same plain passthrough once OLED_MISC_FIXED_FONT is enabled. Without
  // this override here, anything routed through translateUTF8ToBlocks()
  // (KeyboardWidget's live-typing preview line, screen titles, ...) would
  // inherit the base class's ASCII transliteration and silently strip every
  // accented character down to its plain-Latin base -- e.g. typing "ó" via
  // the accent-picker popup would show "o" in the text-entry preview even
  // though the popup itself (which prints its own variants directly, not
  // through this path) and the underlying buffer both had it right.
  void translateUTF8ToBlocks(char* dest, const char* src, size_t dest_size) override {
    size_t n = strlen(src);
    if (n >= dest_size) n = dest_size - 1;
    memcpy(dest, src, n);
    dest[n] = '\0';
  }

  void fillRect(int x, int y, int w, int h) override {
    EM_ASM({
      if (!Module.__simCtx) return;
      Module.__simCtx.fillStyle = UTF8ToString($4) === 'L' ? '#fff' : '#000';
      Module.__simCtx.fillRect($0, $1, $2, $3);
    }, x, y, w, h, (_color != UIColor::window_bkg) ? "L" : "D");
  }

  void drawRect(int x, int y, int w, int h) override {
    EM_ASM({
      if (!Module.__simCtx) return;
      var ctx = Module.__simCtx;
      ctx.strokeStyle = UTF8ToString($4) === 'L' ? '#fff' : '#000';
      ctx.lineWidth = 1;
      ctx.strokeRect($0 + 0.5, $1 + 0.5, $2 - 1, $3 - 1);
    }, x, y, w, h, (_color != UIColor::window_bkg) ? "L" : "D");
  }

  // Real XBM bit-unpacking (row-major, MSB-first, rows padded to whole
  // bytes) -- same convention every real DisplayDriver's drawXbm() already
  // assumes (see e.g. src/helpers/ui/ST7789Display.cpp's own drawXbm(),
  // `0x80 >> (bx & 7)` against `widthInBytes = (w+7)/8`). A canvas can
  // afford to rasterize the real icon pixels cheaply, unlike the native
  // ASCII backend's solid-block placeholder (no ASCII resolution for that).
  // `bits` is a pointer into wasm linear memory; EM_ASM passes it through as
  // a plain integer and the JS side indexes HEAPU8 with it directly.
  void drawXbm(int x, int y, const uint8_t* bits, int w, int h) override {
    EM_ASM({
      if (!Module.__simCtx) return;
      var ctx = Module.__simCtx;
      var x0 = $0;
      var y0 = $1;
      var w = $2;
      var h = $3;
      var bits = $4;
      var lit = UTF8ToString($5) === 'L';
      var widthInBytes = (w + 7) >> 3;
      ctx.fillStyle = lit ? '#fff' : '#000';
      for (var ry = 0; ry < h; ry++) {
        for (var rx = 0; rx < w; rx++) {
          var byteOff = bits + ry * widthInBytes + (rx >> 3);
          var mask = 0x80 >> (rx & 7);
          if (HEAPU8[byteOff] & mask) ctx.fillRect(x0 + rx, y0 + ry, 1, 1);
        }
      }
    }, x, y, w, h, bits, (_color != UIColor::window_bkg) ? "L" : "D");
  }

  // Measured with the real MiscFixed font, per CODEPOINT -- not
  // strlen() * 6, which counts UTF-8 BYTES. Since translateUTF8ToBlocks()
  // above stopped transliterating accents away, strings reaching here really
  // do carry multi-byte sequences, and a byte count made every accented
  // character measure double: mis-centred titles, text ellipsized/marquee'd
  // far too early, right-aligned badges pushed off. Same implementation the
  // real single-font OLED drivers use (SH1106Display::getTextWidth() ->
  // miscFixedTextWidth()). Defined out-of-line in target.cpp for the same
  // reason print() is -- only that TU may include MiscFixedRenderer.h.
  uint16_t getTextWidth(const char* str) override;
  // O(1) single-glyph advance, mirroring SSD1306Display::getCodepointWidth()
  // -> glyphXAdvance(). The base class would otherwise re-encode the
  // codepoint and call getTextWidth() on it.
  uint16_t getCodepointWidth(uint32_t cp) override;

  // The canvas is the frame (128 x SIM_OLED_H native, CSS-scaled), so the slide reads
  // it back: the kept rows now, the new ones at compose time.
  bool slideBegin(int y0) override {
    EM_ASM({
      if (!Module.__simCtx) return;
      Module.__simSlideY = $0;
      Module.__simSlide = Module.__simCtx.getImageData(0, $0, 128, $1 - $0);
    }, y0, SIM_OLED_H);
    return true;
  }
  void slideCompose(int dx) override {
    EM_ASM({
      var c = Module.__simCtx;
      var old = Module.__simSlide;
      if (!c || !old) return;
      var y = Module.__simSlideY;
      var fresh = c.getImageData(0, y, 128, $1 - y);
      c.putImageData(old, -$0, y);
      c.putImageData(fresh, $0 >= 0 ? 128 - $0 : -128 - $0, y);
    }, dx, SIM_OLED_H);
  }

  // Every draw call above already lands directly on the visible canvas
  // (see the class comment) -- nothing left to flush.
  void endFrame() override { }
};

// 320x240 colour touch LCD for the ui-lvgl frontend (Wio Tracker L2 shape).
// LVGL renders everything itself; this driver only owns the canvas and power
// state. blit() takes an RGB565 area straight from LVGL's flush callback
// (ui-lvgl/LvglPort.h) and putImageData()s it. The DisplayDriver text/shape
// API is a no-op -- only main.cpp's "Loading..." splash calls it.
//
// Touch comes from the host page: sim_lcd_touch(x, y, down) on mouse/pointer
// events, read back by LvglPort.h through touchState().
class SimLcdDisplay : public DisplayDriver {
  bool _on = false;
public:
  static const int W = 320, H = 240;
  SimLcdDisplay() : DisplayDriver(W, H) { }

  struct Touch { int x, y; bool down; };
  static Touch& touchState() { static Touch t = {0, 0, false}; return t; }

  bool begin() {
    _on = true;
    EM_ASM({
      var tag = (typeof Module !== 'undefined' && Module['simInstanceTag']) ? Module['simInstanceTag'] : '';
      var id = tag ? ('sim-canvas-' + tag) : 'sim-canvas';
      var c = document.getElementById(id);
      if (!c) { console.error('[sim] #' + id + ' not found in the host page'); return; }
      Module.__simCtx = c.getContext('2d');
      Module.__simCtx.fillStyle = '#000';
      Module.__simCtx.fillRect(0, 0, $0, $1);
    }, W, H);
    return true;
  }

  // RGB565 (little-endian, as LVGL renders it) -> RGBA -> canvas.
  void blit(int x, int y, int w, int h, const uint16_t* px) {
    if (!_on) return;
    EM_ASM({
      if (!Module.__simCtx) return;
      // (no bare commas: EM_ASM is a macro)
      var src = $4 >> 1;
      var n = $2 * $3;
      var img = Module.__simCtx.createImageData($2, $3);
      var d = img.data;
      for (var i = 0; i < n; i++) {
        var c = HEAPU16[src + i];
        var r = (c >> 11) & 0x1F;
        var g = (c >> 5) & 0x3F;
        var b = c & 0x1F;
        var o = i * 4;
        d[o] = (r << 3) | (r >> 2);
        d[o + 1] = (g << 2) | (g >> 4);
        d[o + 2] = (b << 3) | (b >> 2);
        d[o + 3] = 255;
      }
      Module.__simCtx.putImageData(img, $0, $1);
    }, x, y, w, h, px);
  }

  bool isOn() override { return _on; }
  void turnOn() override { _on = true; }
  void turnOff() override {
    _on = false;
    EM_ASM({
      if (!Module.__simCtx) return;
      Module.__simCtx.fillStyle = '#000';
      Module.__simCtx.fillRect(0, 0, $0, $1);
    }, W, H);
  }
  void clear() override { }
  void startFrame(ColorVal bkg = UIColor::window_bkg) override { (void)bkg; }
  void setTextSize(int sz) override { (void)sz; }
  void setColor(ColorVal c) override { (void)c; }
  void setCursor(int x, int y) override { (void)x; (void)y; }
  void print(const char* str) override { (void)str; }
  void fillRect(int x, int y, int w, int h) override { (void)x; (void)y; (void)w; (void)h; }
  void drawRect(int x, int y, int w, int h) override { (void)x; (void)y; (void)w; (void)h; }
  void drawXbm(int x, int y, const uint8_t* bits, int w, int h) override { (void)x; (void)y; (void)bits; (void)w; (void)h; }
  uint16_t getTextWidth(const char* str) override { return str ? strlen(str) * 6 : 0; }
  void endFrame() override { }
};

extern "C" EMSCRIPTEN_KEEPALIVE inline void sim_lcd_touch(int x, int y, int down) {
  SimLcdDisplay::Touch& t = SimLcdDisplay::touchState();
  t.x = x; t.y = y; t.down = down != 0;
}
#endif // __EMSCRIPTEN__

#ifdef SIM_EINK_PANEL_W
// An e-ink panel (the Wio Tracker L1 E-ink's 2.13", 122x250 before rotation, or a 4.2" 400x300):
// EinkGfxDisplay draws, exactly as GxEPDDisplay does on the board, into a 1-bit
// canvas, and a frame that changed is put on the page in paper and ink. The
// host page counts refreshes from Module.__einkRefreshes. Bodies in target.cpp,
// the one TU that pulls in the font tables.
#include <helpers/ui/EinkGfxDisplay.h>
#ifndef DISPLAY_ROTATION
  #define DISPLAY_ROTATION 0
#endif
class SimEinkDisplay : public EinkGfxDisplay {
  bool _on = false;
  static Adafruit_GFX& canvas();
public:
  static const int PANEL_W = SIM_EINK_PANEL_W, PANEL_H = SIM_EINK_PANEL_H;
  SimEinkDisplay();
  bool begin();
  bool isOn() override { return _on; }
  void turnOn() override { _on = true; }
  void turnOff() override { _on = false; }
  void clear() override;
  void setDisplayRotation(uint8_t rot) override;
  void endFrame() override;
#ifndef __EMSCRIPTEN__
  void startFrame(ColorVal bkg = UIColor::window_bkg) override { sim_texts().clear(); EinkGfxDisplay::startFrame(bkg); }
  void setCursor(int x, int y) override { _tx = x; _ty = y; EinkGfxDisplay::setCursor(x, y); }
  void print(const char* str) override {
    if (str) sim_texts().push_back({ _tx, _ty, getTextWidth(str), getLineHeight(), str });
    EinkGfxDisplay::print(str);
  }
  bool lit(int x, int y) const;   // for the tests' pictures: ink there
#if defined(ENABLE_SCREENSHOT) && !(defined(EINK_COLORS) && EINK_COLORS == 4)
  // The panel's last picture as GxEPD2's buffer has it (GxEPDDisplay.h): its
  // own way up, 1 = paper. SIM_EINK_LIT: an LCD drawn the same way
  // (ST7735GfxDisplay), 1 = lit.
  const uint8_t* getBuffer() override { return _shot; }
  uint16_t getBufferSize() override { return sizeof(_shot); }
  uint8_t getDisplayType() override { return 1; }
  uint8_t screenshotRotation() override;
#endif
private:
  int _tx = 0, _ty = 0;
  uint8_t _shot[(PANEL_W + 7) / 8 * PANEL_H] = {};
#endif
};
#endif

#ifndef __EMSCRIPTEN__
  #ifdef SIM_EINK_PANEL_W
    typedef SimEinkDisplay SimPanel;
  #else
    typedef SimDisplayDriver SimPanel;
  #endif
#endif
