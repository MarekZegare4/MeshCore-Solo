#pragma once
#include "../TextFit.h"
// Home > Gallery. Three tabs:
//   Screenshots -- the card's screenshots/ (takeScreenshot(): side + top
//                  button), newest first, as a grid of thumbnails PAGE at a
//                  time; built one per loop pass while nothing is touched,
//                  so the grid shows at once and fills in. A tap shows one on the whole screen: swipe
//                  for the next / previous, tap for its name, Delete and close.
//   Trails      -- the saved trails, the list Map tools > Load shows; a tap
//                  opens the map with that trail's Load / GPX / Delete.
//   Routes      -- the planned routes on the device (RouteMap.h), then the
//                  .gpx files on the card; a tap opens the map with the
//                  route's Follow / Delete, or imports the file first.
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp after NavMap.h.

namespace gallery {

static const char* const SHOTS_DIR = SD_ROOT "/screenshots";
static const int SHOTS_MAX = 300;          // names kept, newest first
static const int PAGE = 30;                // thumbnails on the grid at a time
static const int TW = 96, TH = 72;         // a thumbnail: 3 to a row
static const int TW_KEYS = 92, TH_KEYS = 69, MAT = 4;   // with keys, and the edge round it that shows where they are
static int tw() { return keysUi() ? TW_KEYS : TW; }
static int th() { return keysUi() ? TH_KEYS : TH; }
static const uint32_t BAR_MS = 3000;       // with keys: a picture's name and the line of hints, after each key
static const int SW = 320, SH = 240;       // the full view (what takeScreenshot() writes)
static const int BMP_MAX_W = 640;          // wider files aren't ours: not shown

enum : uint8_t { T_SHOTS, T_TRAILS, T_ROUTES };
enum : uint8_t { V_DELETE, V_CLOSE };

static PSRAM_BSS char s_names[SHOTS_MAX][16];
static int s_n = 0;
static int s_page = 0;                      // the grid's page, from the newest
static uint8_t s_tab = T_SHOTS;
static bool s_listed = false;               // s_names read since the gallery opened (pages, tabs reuse it)

// The grid's thumbnails: one buffer per grid, freed with it (a rebuild makes
// the new grid before the old one goes, so each frees only its own).
static uint16_t* s_thumbs = nullptr;
static PSRAM_BSS lv_image_dsc_t s_tdsc[PAGE];
static lv_obj_t* s_cell[PAGE];
static uint32_t s_bar_ms = 0;
static int s_cells = 0, s_next = 0;         // cells on the grid / the next to build

// The full view, over the whole screen.
static uint16_t* s_full = nullptr;
static lv_image_dsc_t s_fdsc;
static lv_obj_t* s_view = nullptr;
static lv_obj_t* s_view_img = nullptr;
static lv_obj_t* s_view_bar = nullptr;
static lv_obj_t* s_view_title = nullptr;
static lv_obj_t* s_del_lbl = nullptr;
static int s_cur = 0;
static bool s_changed = false;              // a delete from the view: the grid is rebuilt on closing it
static lv_point_t s_press;
static const int SWIPE_PX = 40;

// The thumbnail of the picture shown last, if the grid has it.
static lv_obj_t* lastCell() { const int k = s_cur - s_page * PAGE; return s_thumbs && k >= 0 && k < s_cells ? s_cell[k] : nullptr; }
static bool isCell(lv_obj_t* o) { for (int i = 0; i < s_cells; i++) if (s_cell[i] == o) return true; return false; }

static void scan() {
  s_n = 0;
  s_listed = true;
  DIR* d = opendir(SHOTS_DIR);
  if (!d) return;
  while (struct dirent* de = readdir(d)) {
    size_t l = strlen(de->d_name);
    if (de->d_name[0] == '.' || l < 5 || l >= sizeof(s_names[0]) || strcasecmp(de->d_name + l - 4, ".bmp") != 0) continue;
    if (s_n < SHOTS_MAX) { textfit::copy(s_names[s_n++], sizeof(s_names[0]), de->d_name); continue; }
    // Full: the newest SHOTS_MAX stay, whatever order the folder lists them in.
    int lo = 0;
    for (int k = 1; k < s_n; k++) if (strcmp(s_names[k], s_names[lo]) < 0) lo = k;
    if (strcmp(de->d_name, s_names[lo]) > 0) textfit::copy(s_names[lo], sizeof(s_names[0]), de->d_name);
  }
  closedir(d);
  // Newest first: scr_NNNN numbers count up.
  qsort(s_names, s_n, sizeof(s_names[0]), [](const void* a, const void* b) {
    return -strcmp((const char*)a, (const char*)b);
  });
}

// A picture buffer of n pixels, in PSRAM. Short of it (the map's decoded
// tiles keep 3 MB once it's been panned round): the tiles go -- the map
// decodes them again when next open -- and it's asked for again. Never
// internal RAM, which is what WiFi and BLE need.
static uint16_t* bigBuf(size_t n) {
#if defined(ESP32)
  if (void* p = heap_caps_calloc(n, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)) return (uint16_t*)p;
  if (!mapview::giveBack()) return nullptr;
  return (uint16_t*)heap_caps_calloc(n, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
  return (uint16_t*)calloc(n, 2);
#endif
}

static void path(int i, char* out, size_t n) { snprintf(out, n, "%s/%s", SHOTS_DIR, s_names[i]); }

// In the display's byte order, as the map tiles are (UI_FLUSH_DMA: big-endian).
static inline uint16_t px565(uint32_t r, uint32_t g, uint32_t b) {
  uint16_t c = (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
#ifdef UI_FLUSH_DMA
  return __builtin_bswap16(c);
#else
  return c;
#endif
}
static void dscInit(lv_image_dsc_t& d, uint16_t* px, int w, int h) {
  memset(&d, 0, sizeof(d));
  d.header.magic = LV_IMAGE_HEADER_MAGIC;
#ifdef UI_FLUSH_DMA
  d.header.cf = LV_COLOR_FORMAT_RGB565_SWAPPED;
#else
  d.header.cf = LV_COLOR_FORMAT_RGB565;
#endif
  d.header.w = w;
  d.header.h = h;
  d.header.stride = w * 2;
  d.data_size = w * h * 2;
  d.data = (const uint8_t*)px;
}

static const int CHUNK_ROWS = 16;          // rows read at once for the full view

// An uncompressed 24-bit BMP, read several rows at a time (top row = 0) in
// the file's order, so a seek only goes forward and each read is long.
struct Bmp {
  FILE* f = nullptr;
  int32_t w = 0, h = 0;
  uint32_t off = 0, stride = 0;
  bool bottom_up = true;
  uint8_t* buf = nullptr;                   // CHUNK_ROWS rows
  int ch = 1, c0 = 0, cn = 0;               // rows read at a time; rows c0..c0+cn-1 in buf
  bool open(const char* p) {
    f = fopen(p, "rb");
    uint8_t hdr[54];
    if (!f || fread(hdr, 1, 54, f) != 54 || hdr[0] != 'B' || hdr[1] != 'M') return false;
    auto get32 = [&](int at) { return (uint32_t)hdr[at] | (uint32_t)hdr[at + 1] << 8 | (uint32_t)hdr[at + 2] << 16 | (uint32_t)hdr[at + 3] << 24; };
    off = get32(10);
    w = (int32_t)get32(18);
    h = (int32_t)get32(22);
    bottom_up = h > 0;
    if (h < 0) h = -h;
    const uint16_t bpp = hdr[28] | hdr[29] << 8;
    if (bpp != 24 || get32(30) != 0 || w <= 0 || w > BMP_MAX_W || h <= 0 || h > BMP_MAX_W) return false;
    stride = ((uint32_t)w * 3 + 3) & ~3u;
    return true;
  }
  // Rows lo..hi in buf (hi - lo < ch), with the next ones in the file's
  // order: a bottom-up file is read from its end, upwards on the screen.
  bool load(int lo, int hi) {
    if (lo >= c0 && hi < c0 + cn) return true;
    int a, z;
    if (bottom_up) { z = hi; a = hi - ch + 1 < 0 ? 0 : hi - ch + 1; }
    else           { a = lo; z = lo + ch - 1 >= h ? h - 1 : lo + ch - 1; }
    cn = 0;
    if (fseek(f, (long)(off + (uint32_t)(bottom_up ? h - 1 - z : a) * stride), SEEK_SET) != 0) return false;
    const size_t n = (size_t)(z - a + 1) * stride;
    if (mapview::readFastN(f, buf, n) < n - (stride - (uint32_t)w * 3)) return false;   // the last row's padding may be missing
    c0 = a; cn = z - a + 1;
    return true;
  }
  const uint8_t* row(int y) const {   // BGR, after load()
    return buf + (size_t)(bottom_up ? c0 + cn - 1 - y : y - c0) * stride;
  }
  ~Bmp() { if (f) fclose(f); }
};
static PSRAM_BSS uint8_t s_rows[CHUNK_ROWS * ((BMP_MAX_W * 3 + 3) & ~3)];

// File `i` scaled into w x h: each pixel the mean of the 2x2 under its
// spot (a thumbnail), or the one pixel there (the full view). In steps, so a
// thumbnail's 72 card reads don't hold the loop up in one go: a tap begun and
// ended inside one was never seen (the touch is polled), and the tabs stayed
// deaf until every thumbnail was in.
struct Decode {
  Bmp b;
  uint16_t* out = nullptr;
  int w = 0, h = 0, k = 0;
  bool smooth = false;
  bool begin(int i, uint16_t* o, int ow, int oh, bool sm) {
    end();
    char p[48];
    path(i, p, sizeof(p));
    if (!b.open(p)) { end(); return false; }
    b.buf = s_rows;
    b.ch = sm ? 2 : CHUNK_ROWS;   // a thumbnail skips rows: just the pair it means
    out = o; w = ow; h = oh; k = 0; smooth = sm;
    return true;
  }
  void end() { if (b.f) fclose(b.f); b = Bmp(); out = nullptr; }
  bool active() const { return out != nullptr; }
  // Rows until `ms` have gone by (0: all of them). 1 done, 0 more to do, -1 failed.
  int step(uint32_t ms) {
    const uint32_t t0 = millis();
    for (; k < h; k++) {
      if (ms && millis() - t0 >= ms) return 0;
      const int ty = b.bottom_up ? h - 1 - k : k;
      const int sy = ty * b.h / h, sy2 = smooth && sy + 1 < b.h ? sy + 1 : sy;
      if (!b.load(sy, sy2)) { end(); return -1; }
      const uint8_t* r1 = b.row(sy);
      const uint8_t* r2 = b.row(sy2);
      for (int tx = 0; tx < w; tx++) {
        const int sx = tx * b.w / w, sx2 = smooth && sx + 1 < b.w ? sx + 1 : sx;
        const uint8_t* a = r1 + sx * 3; const uint8_t* c = r1 + sx2 * 3;
        const uint8_t* d = r2 + sx * 3; const uint8_t* e = r2 + sx2 * 3;
        out[ty * w + tx] = px565((a[2] + c[2] + d[2] + e[2]) / 4, (a[1] + c[1] + d[1] + e[1]) / 4,
                                 (a[0] + c[0] + d[0] + e[0]) / 4);
      }
    }
    end();
    return 1;
  }
};
static Decode s_dec;   // the grid's thumbnail under way

static bool decode(int i, uint16_t* out, int w, int h, bool smooth) {
  Decode d;
  return d.begin(i, out, w, h, smooth) && d.step(0) == 1;
}

static void detachGrid() {
  s_dec.end();
  for (int i = 0; i < s_cells; i++) lv_image_cache_drop(&s_tdsc[i]);
  s_thumbs = nullptr;
  s_cells = s_next = 0;
}
static void detachView() {
  if (s_view_img) lv_image_set_src(s_view_img, NULL);
  lv_image_cache_drop(&s_fdsc);
  s_view = s_view_img = s_view_bar = s_view_title = s_del_lbl = nullptr;
  s_full = nullptr;
}
static void detach() {
  detachGrid();
  detachView();
}

static void onGridDeleted(lv_event_t* e) {
  uint16_t* px = (uint16_t*)lv_event_get_user_data(e);
  if (px != s_thumbs) { free(px); return; }   // an older grid's
  detachGrid();
  free(px);
}
static void onViewDeleted(lv_event_t* e) {
  uint16_t* px = (uint16_t*)lv_event_get_user_data(e);
  if (lv_event_get_current_target_obj(e) != s_view) { free(px); return; }
  lv_image_cache_drop(&s_fdsc);
  s_view = s_view_img = s_view_bar = s_view_title = s_del_lbl = nullptr;
  s_full = nullptr;
  free(px);
}

}  // namespace gallery

static void onOpenGallery(lv_event_t* e) { (void)e; s_ui->showGallery(); }
static void onGalleryTab(lv_event_t* e) {
  s_ui->galleryTab((int)lv_buttonmatrix_get_selected_button((lv_obj_t*)lv_event_get_target(e)));
}
static void onGalleryShot(lv_event_t* e) { s_ui->galleryOpen((int)(intptr_t)lv_event_get_user_data(e)); }
static void onGalleryPage(lv_event_t* e) { s_ui->galleryPage((int)(intptr_t)lv_event_get_user_data(e)); }
static void onGalleryTrail(lv_event_t* e) { s_ui->galleryTrail((int)(intptr_t)lv_event_get_user_data(e)); }
static void onGalleryRoute(lv_event_t* e) { s_ui->galleryRoute((int)(intptr_t)lv_event_get_user_data(e)); }
static void onGalleryGpx(lv_event_t* e)   { s_ui->galleryGpx((int)(intptr_t)lv_event_get_user_data(e)); }
static void onGalleryViewBtn(lv_event_t* e) {
  if (lv_obj_get_parent(lv_event_get_current_target_obj(e)) != gallery::s_view_bar) return;
  s_ui->galleryViewAction((uint8_t)(uintptr_t)lv_event_get_user_data(e));
}
// The full view: a swipe steps, a tap shows / hides the bar.
static void onGalleryViewTouch(lv_event_t* e) {
  using namespace gallery;
  if (lv_event_get_current_target_obj(e) != s_view) return;
  lv_point_t p;
  lv_indev_get_point(lv_indev_active(), &p);
  if (lv_event_get_code(e) == LV_EVENT_PRESSED) { s_press = p; return; }
  const int dx = p.x - s_press.x, dy = p.y - s_press.y;
  if (abs(dx) > SWIPE_PX && abs(dx) > abs(dy)) s_ui->galleryStep(dx < 0 ? 1 : -1);
  else if (abs(dx) < 10 && abs(dy) < 10 && s_view_bar) {
    if (lv_obj_is_hidden(s_view_bar)) lv_obj_set_hidden(s_view_bar, false);
    else lv_obj_set_hidden(s_view_bar, true);
  }
}

void UITask::showGallery() {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  _screen = SCR_GALLERY;
  gallery::s_page = 0;
  gallery::s_listed = false;
  buildGallery();
}

void UITask::galleryTab(int tab) {
  if (tab != gallery::T_SHOTS && tab != gallery::T_TRAILS && tab != gallery::T_ROUTES) return;
  gallery::s_tab = (uint8_t)tab;
  buildGallery();
}

void UITask::galleryPage(int page) {
  gallery::s_page = page;
  buildGallery();
}

void UITask::buildGallery() {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  using namespace gallery;
  lv_obj_t* body = newScreen(TR("Gallery"), true);
  lv_obj_set_style_pad_row(body, 4, 0);
  static const char* TABS[] = { TRN("Screenshots"), TRN("Trails"), TRN("Routes"), "" };
  pageTabs(body, TABS, s_tab, onGalleryTab);
  lv_obj_t* list = scrollList(body);
  const bool card = lvport::mountStorage();

  if (s_tab == T_ROUTES) {
    const bool imperial = _prefs && _prefs->units_imperial;
    const int followed = _core->guide.slot();
    RouteInfo ri;
    for (int s = 0; s < PlannedRoutes::SLOTS; s++) {
      if (!PlannedRoutes::info(s, ri)) continue;
      char title[ROUTE_NAME_LEN + 8], sub[48], d[12];
      textfit::fmt(title, sizeof(title), "%s%s", s == followed ? LV_SYMBOL_PLAY " " : "", ri.name[0] ? ri.name : TR("Route"));
      geo::fmtDist(d, sizeof(d), ri.length_m / 1000.0f, imperial);
      textfit::fmt(sub, sizeof(sub), TR("%s  -  %u points%s"), d, (unsigned)ri.count, s == followed ? TR("  -  following") : "");
      listRow(list, title, sub, onGalleryRoute, (void*)(intptr_t)s);
    }
    if (lv_obj_get_child_count(list) == 0)
      noteLabel(list, TR("No routes yet. Put a .gpx in /routes on the card, or send one from the configurator."), THEME_FONT_BODY);
    if (card) {
      routemap::scanGpx();
      if (routemap::s_gpx_n) {
        lv_obj_t* g = group(list, TR("GPX ON THE CARD - TAP TO IMPORT"));
        for (int i = 0; i < routemap::s_gpx_n; i++) {
          const char* p = routemap::s_gpx[i];
          struct stat st;
          char sub[32];
          textfit::fmt(sub, sizeof(sub), "%s  -  %ld KB", strncmp(p, SD_ROOT "/routes/", sizeof(SD_ROOT "/routes/") - 1) == 0 ? TR("routes") : TR("card"),
                   stat(p, &st) == 0 ? (long)(st.st_size + 1023) / 1024 : 0L);
          listRow(g, strrchr(p, '/') + 1, sub, onGalleryGpx, (void*)(intptr_t)i);
        }
      }
    }
    return;
  }

  if (s_tab == T_TRAILS) {
    if (card) {
      navmap::scanTrails();
      for (int i = 0; i < navmap::s_st_n; i++) {
        char title[32], sub[48], p[64];
        navmap::trailTitle(navmap::s_st_names[i], title, sizeof(title));
        snprintf(p, sizeof(p), "%s/%s", navmap::TRAILS_DIR, navmap::s_st_names[i]);
        struct stat st;
        long pts = stat(p, &st) == 0 ? ((long)st.st_size - navmap::TRAIL_HDR) / (long)sizeof(TrailPoint) : 0;
        textfit::fmt(sub, sizeof(sub), TR("%ld points"), pts > 0 ? pts : 0);
        listRow(list, title, sub, onGalleryTrail, (void*)(intptr_t)i);
      }
    }
    navmap::deviceTrailRows(list, _prefs, onGalleryTrail);
    if (lv_obj_get_child_count(list) == 0)
      noteLabel(list, TR("No saved trails yet - Map tools > Save keeps the one on the map."), THEME_FONT_BODY);
    return;
  }

  if (!card) { noteLabel(list, TR("No SD card - screenshots are saved on it."), THEME_FONT_BODY); return; }
  if (!s_listed) scan();
  if (s_n == 0) {
    noteLabel(list, byInput(TR("No screenshots yet. Hold the side button and press the top one to take one."), TR("No screenshots yet. Hold back and press the side button to take one.")), THEME_FONT_BODY);
    return;
  }
  if (_header) {
    lv_obj_t* c = label(_header, "", THEME_FONT_SMALL, theme::TEXT_MUTED);
    lv_label_set_text_fmt(c, "%d", s_n);
    lv_obj_align(c, LV_ALIGN_RIGHT_MID, -theme::PAD, 0);
  }
  const int pages = (s_n + PAGE - 1) / PAGE;
  if (s_page >= pages) s_page = pages - 1;
  if (s_page < 0) s_page = 0;
  const int first = s_page * PAGE;
  const int cells = s_n - first < PAGE ? s_n - first : PAGE;

  uint16_t* px = bigBuf((size_t)cells * tw() * th());
  if (!px) { noteLabel(list, TR("Out of memory"), THEME_FONT_BODY); return; }
  s_thumbs = px;
  s_cells = cells;
  s_next = 0;
  lv_obj_t* grid = lv_obj_create(list);
  lv_obj_remove_style_all(grid);
  fillWidth(grid);
  lv_obj_set_height(grid, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
  // Edge to edge with the tabs above, the gap between thumbnails the same
  // both ways and under the tabs: evenly spread, they all but touched.
  lv_obj_set_flex_align(grid, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  lv_obj_set_style_pad_row(grid, keysUi() ? 2 : 8, 0);
  lv_obj_set_style_pad_top(grid, 4, 0);   // + the body's 4 under the tabs
  lv_obj_add_event_cb(grid, gallery::onGridDeleted, LV_EVENT_DELETE, px);
  for (int i = 0; i < cells; i++) {
    lv_obj_t* c = lv_obj_create(grid);
    styleSurface(c, theme::SURFACE);
    lv_obj_set_scrollable(c, false);
    lv_obj_set_clickable(c, true);
    lv_obj_set_size(c, keysUi() ? tw() + 2 * MAT : TW, keysUi() ? th() + 2 * MAT : TH);
    if (keysUi()) lv_obj_set_style_bg_opa(c, LV_OPA_TRANSP, 0);   // lit, its edge is the grey (Lit.h)
    lv_obj_set_style_pad_all(c, 0, 0);
    lv_obj_add_event_cb(c, onGalleryShot, LV_EVENT_CLICKED, (void*)(intptr_t)(first + i));
    s_cell[i] = c;
  }
  if (pages > 1) {
    lv_obj_t* bar = buttonBar(list);
    lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    if (s_page > 0) barButton(bar, i18n::Join(LV_SYMBOL_LEFT " ", TR("Newer")), onGalleryPage, s_page - 1);
    lv_obj_t* n = label(bar, "", THEME_FONT_SMALL, theme::TEXT_MUTED);
    lv_label_set_text_fmt(n, TR("%d-%d of %d"), first + 1, first + cells, s_n);
    if (s_page + 1 < pages) barButton(bar, i18n::Join(TR("Older"), " " LV_SYMBOL_RIGHT), onGalleryPage, s_page + 1);
  }
}

// From loop() on the gallery: the next thumbnail, only with the screen let
// go and still. A decode holds the loop up, and LVGL, missing the finger's
// moves meanwhile, took a scroll for a tap on the picture under it.
void UITask::galleryTick() {
  using namespace gallery;
  if (keysUi() && s_view && !lv_obj_is_hidden(s_view_bar) && millis() - s_bar_ms > BAR_MS) lv_obj_set_hidden(s_view_bar, true);
  if (!s_thumbs || s_next >= s_cells || s_view) return;
  lv_indev_t* in = lv_indev_get_next(NULL);
  if (in && lv_indev_get_state(in) == LV_INDEV_STATE_PRESSED) return;
  if (lv_display_get_inactive_time(NULL) < 300 || lv_anim_count_running() > 0) return;   // a scroll coasting
  const int i = s_next;
  uint16_t* px = s_thumbs + (size_t)i * tw() * th();
  int r = s_dec.active() ? 0 : s_dec.begin(s_page * PAGE + i, px, tw(), th(), true) ? 0 : -1;
  if (r == 0) r = s_dec.step(8);   // a few rows a pass: the touch read in between
  if (r == 0) return;
  s_next++;
  if (r < 0) {
    lv_obj_center(label(s_cell[i], "?", THEME_FONT_LARGE, theme::TEXT_MUTED));
    return;
  }
  dscInit(s_tdsc[i], px, tw(), th());
  lv_obj_t* img = lv_image_create(s_cell[i]);
  lv_obj_set_clickable(img, false);
  lv_image_set_src(img, &s_tdsc[i]);
  lv_obj_center(img);
}

void UITask::galleryTrail(int idx) {
  openMap(true);
  navmap::s_st_prof = false;   // on the map first
  savedTrailPopup(idx);
  navmap::s_from_gallery = true;
}

void UITask::galleryRoute(int slot) {
  openMap(true);
  routePopup(slot);
  navmap::s_from_gallery = true;
}

void UITask::galleryGpx(int idx) {
  openMap(true);
  routeImport(idx);   // the list routemap::scanGpx() made for the tab; then the route's card
}

// Screenshot `i` on the whole screen.
bool UITask::galleryOpen(int i) {
  using namespace gallery;
  if (i < 0 || i >= s_n) return false;
  s_dec.end();   // the view reads into the same rows: that thumbnail starts again after
  if (!s_full) s_full = bigBuf((size_t)SW * SH);
  if (!s_full) { showToast(TR("Out of memory")); return false; }
  if (s_view_img) lv_image_cache_drop(&s_fdsc);
  if (!decode(i, s_full, SW, SH, false)) {
    // The picture shown (if any) was half overwritten: back to it whole.
    if (s_view && s_cur >= 0 && s_cur < s_n) decode(s_cur, s_full, SW, SH, false);
    else if (!s_view) { free(s_full); s_full = nullptr; }
    showToast(TR("Can't read this file"));
    return false;
  }
  if (s_view && i != s_cur) askReset();   // "Delete?" was about the one before
  s_cur = i;
  dscInit(s_fdsc, s_full, SW, SH);
  if (!s_view) {
    s_changed = false;
    s_view = lv_obj_create(_scr);
    lv_obj_remove_style_all(s_view);
    lv_obj_set_ignore_layout(s_view, true);
    lv_obj_set_pos(s_view, 0, 0);
    lv_obj_set_size(s_view, SW, SH);
    lv_obj_set_style_bg_color(s_view, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_view, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(s_view, false);
    lv_obj_set_clickable(s_view, true);
    lv_obj_add_event_cb(s_view, onGalleryViewTouch, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(s_view, onGalleryViewTouch, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(s_view, gallery::onViewDeleted, LV_EVENT_DELETE, s_full);
    s_view_img = lv_image_create(s_view);
    lv_obj_set_clickable(s_view_img, false);
    lv_obj_set_pos(s_view_img, 0, 0);

    s_view_bar = lv_obj_create(s_view);
    styleSurface(s_view_bar, theme::SURFACE);
    lv_obj_set_style_bg_opa(s_view_bar, LV_OPA_90, 0);
    lv_obj_set_scrollable(s_view_bar, false);
    lv_obj_set_size(s_view_bar, SW, 40);
    lv_obj_set_pos(s_view_bar, 0, 0);
    lv_obj_set_style_pad_hor(s_view_bar, theme::PAD, 0);
    lv_obj_set_flex_flow(s_view_bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_view_bar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(s_view_bar, 6, 0);
    s_view_title = label(s_view_bar, "", THEME_FONT_BODY, theme::TEXT);
    lv_obj_set_flex_grow(s_view_title, 1);
    lv_obj_t* del = pillButton(s_view_bar, i18n::Join(LV_SYMBOL_TRASH " ", TR("Delete")), theme::SURFACE_2, onGalleryViewBtn, V_DELETE);
    lv_obj_set_height(del, 32);
    s_del_lbl = lv_obj_get_child(del, 0);
    if (keysUi()) {   // the name alone, for a while; OK brings what can be done
      lv_obj_set_height(s_view_bar, 30);
      options::clear();
      toOptions(del, false, nullptr);
    } else {
      lv_obj_set_height(pillButton(s_view_bar, LV_SYMBOL_CLOSE, theme::SURFACE_2, onGalleryViewBtn, V_CLOSE), 32);
      lv_obj_set_hidden(s_view_bar, true);   // a tap brings it
    }
  }
  lv_image_set_src(s_view_img, &s_fdsc);
  lv_obj_invalidate(s_view_img);
  lv_label_set_text_fmt(s_view_title, "%.*s  %d / %d", (int)(strlen(s_names[i]) - 4), s_names[i], i + 1, s_n);
  if (keysUi()) {
    textfit::fmt(options::s_title, sizeof(options::s_title), "%.*s", (int)(strlen(s_names[i]) - 4), s_names[i]);
    lv_obj_set_hidden(s_view_bar, false);
    s_bar_ms = millis();
  }
  return true;
}

void UITask::galleryStep(int d) {
  const int i = gallery::s_cur + d;
  if (i >= 0 && i < gallery::s_n) galleryOpen(i);
}

void UITask::galleryCloseView() {
  using namespace gallery;
  if (!s_view) return;
  lv_obj_t* v = s_view;
  if (keysUi()) options::clear();   // its own
  detachView();
  lvport::deleteLater(v);   // may be closing from its own button; onViewDeleted frees the picture
  // Back on the page the one looked at last is on.
  if (s_changed || s_cur / PAGE != s_page) { s_page = s_cur / PAGE; if (!kidModeActive()) buildGallery(); }
}

void UITask::galleryBack() {
  if (gallery::s_view) galleryCloseView();
  else showHome();
}

void UITask::galleryViewAction(uint8_t act) {
  using namespace gallery;
  if (act == V_CLOSE) { galleryCloseView(); return; }
  if (!tapConfirmed(s_del_lbl, TR("Delete?"))) return;
  char p[48];
  path(s_cur, p, sizeof(p));
  if (remove(p) != 0) { showToast(TR("Delete failed")); return; }
  s_changed = true;
  scan();
  if (s_n == 0) { s_cur = 0; galleryCloseView(); return; }
  if (!galleryOpen(s_cur < s_n ? s_cur : s_n - 1)) galleryCloseView();
}
