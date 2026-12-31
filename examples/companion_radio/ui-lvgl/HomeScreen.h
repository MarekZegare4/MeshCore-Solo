#pragma once
// Home, laid out like a phone's: pages side by side, swiped between, dots
// underneath. From the left:
//   favourites   -- the 3x2 card of favourite chats (DeviceScreen.h)
//   clock        -- where Home opens and the side button returns: the time
//                   (tap: Clock), the date, and three telemetry fields the
//                   user picks (hold one), as on L1 (NodePrefs::dashboard_fields);
//                   a tap on one opens where its value comes from
//   map          -- a minimap round your position, framing anyone sharing
//                   theirs and the target; tap for the Navigation map
//   apps         -- the tools, 3x2 to a page, in the user's order with some
//                   maybe hidden (hold an app)
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp after NavMap.h (the
// minimap draws with the map's tile cache).

#include "../TextFit.h"
#include <helpers/sensors/LPPDataHelpers.h>

namespace home {

enum : int { FAVS, CLOCK, MAP, APPS };   // pages; APPS and after: the apps, PER_PAGE each

// Each app has a letter of its own, so the saved order survives apps being
// added or moved in this list (a new one joins at the end, shown).
struct App { char id; const char* icon; const char* text; lv_event_cb_t cb; bool unread; };
static const App APP_LIST[] = {
  { 'M', LV_SYMBOL_ENVELOPE, TRN("Messages"),    onOpenChats,     true  },
  { 'N', UI_SYMBOL_USERS,    TRN("Nodes"),       onOpenNearby,    false },
  { 'S', LV_SYMBOL_SETTINGS, TRN("Settings"),    onOpenSettings,  false },
  { 'C', UI_SYMBOL_COMPASS,  TRN("Compass"),     onOpenCompass,   false },
  { 'K', UI_SYMBOL_CLOCK,    TRN("Clock"),       onOpenClock,     false },
  { 'G', LV_SYMBOL_GPS,      TRN("GPS"),         onOpenGps,       false },
  { 'B', UI_SYMBOL_ROBOT,    TRN("Bot"),         onOpenBot,       false },
  { 'R', LV_SYMBOL_LOOP,     TRN("Repeater"),    onOpenRepeater,  false },
  { 'A', UI_SYMBOL_KEY,      TRN("Admin"),       onOpenAdminPick, false },
  { 'D', UI_SYMBOL_CHART,    TRN("Diagnostics"), onOpenDiag,      false },
  { 'L', UI_SYMBOL_BULB,     TRN("Flashlight"),  onOpenFlashlight, false },
  { 'P', LV_SYMBOL_IMAGE,    TRN("Gallery"),     onOpenGallery,   false },
#if HAS_SDR
  { 'V', UI_SYMBOL_PHONES,   TRN("Receiver"),    onOpenReceiver,  false },
#endif
#if HAS_WIDE_RX && (!HAS_SDR || defined(SIM_PLATFORM))   // else one of the Receiver's
  { 'W', UI_SYMBOL_WAVES,    TRN("2.4 GHz"),     onOpenWide,      false },
#endif
#if HAS_DRONE_RX && (!HAS_SDR || defined(SIM_PLATFORM))   // else among the Receiver's Air traffic
  { 'Y', UI_SYMBOL_HELI,     TRN("Drones"),      onOpenAir,       false },
#endif
  { 'O', LV_SYMBOL_WARNING,  TRN("SOS"),         onOpenSos,       false },
};
static const int APPS_ALL = sizeof(APP_LIST) / sizeof(APP_LIST[0]);
#if HAS_SDR && defined(SIM_PLATFORM)   // the simulator's boards don't all have the receiver
#define APP_COUNT (APPS_ALL - (hasSdr() ? 2 : 1))   // the Receiver, or 2.4 GHz and Drones
#else
static const int APP_COUNT = APPS_ALL;
#endif
static const int COLS = 3, ROWS = 2, PER_PAGE = COLS * ROWS;
static const char ALWAYS = 'S';   // Settings can't be hidden: it's the way back

// ── The user's order ──
// The letters in order, a hidden app's in lower case. Arranged on Home itself
// (hold an app); saved on Done or on leaving Home,
// not per change.
static char s_order[APPS_ALL + 1];
static bool s_order_loaded = false, s_order_dirty = false;
static bool s_edit = false;   // Home's apps being arranged (every app shown, hidden ones dimmed)

static int appById(char c) {
  c = toupper((unsigned char)c);
#if HAS_SDR
  if (hasSdr() ? c == 'W' || c == 'Y' : c == 'V') return -1;
#endif
  for (int i = 0; i < APPS_ALL; i++) if (APP_LIST[i].id == c) return i;
  return -1;
}
static bool orderShown(int pos) { return isupper((unsigned char)s_order[pos]); }
static int orderApp(int pos) { return appById(s_order[pos]); }

static void loadOrder() {
  if (s_order_loaded) return;
  s_order_loaded = true;
  char saved[32];
  lvport::loadHomeApps(saved, sizeof(saved));
  int n = 0;
  for (const char* p = saved; *p && n < APP_COUNT; p++) {
    int i = appById(*p);
    if (i < 0 || memchr(s_order, APP_LIST[i].id, n) || memchr(s_order, tolower(APP_LIST[i].id), n)) continue;
    s_order[n++] = APP_LIST[i].id == ALWAYS ? ALWAYS : *p;
  }
  for (int i = 0; i < APPS_ALL; i++)
    if (appById(APP_LIST[i].id) >= 0 && !memchr(s_order, APP_LIST[i].id, n) && !memchr(s_order, tolower(APP_LIST[i].id), n)) s_order[n++] = APP_LIST[i].id;
  s_order[n] = '\0';
}
static void flushOrder() {
  if (!s_order_dirty) return;
  s_order_dirty = false;
  lvport::saveHomeApps(s_order);
}

#if FEAT_KID_MODE
static bool kidAppAllowed(char id) {
  switch (id) {
    case 'M': case 'S': case 'C': case 'K': case 'G': case 'D': return true;
    default: return false;
  }
}
#endif

static int shownCount() {
  loadOrder();
#if FEAT_KID_MODE
  const bool kid = s_ui && s_ui->kidModeActive();
#endif
  int n = 0;
  for (int p = 0; p < APP_COUNT; p++) {
    if (!orderShown(p)) continue;
#if FEAT_KID_MODE
    if (kid && !kidAppAllowed(toupper((unsigned char)s_order[p]))) continue;
#endif
    n++;
  }
  return n;
}
// The k-th app shown on Home; -1 past the last.
static int shownApp(int k) {
  loadOrder();
#if FEAT_KID_MODE
  const bool kid = s_ui && s_ui->kidModeActive();
#endif
  for (int p = 0; p < APP_COUNT; p++) {
    if (!orderShown(p)) continue;
#if FEAT_KID_MODE
    if (kid && !kidAppAllowed(toupper((unsigned char)s_order[p]))) continue;
#endif
    if (k-- == 0) return orderApp(p);
  }
  return -1;
}
static int pageCount() { return APPS + ((s_edit ? APP_COUNT : shownCount()) + PER_PAGE - 1) / PER_PAGE; }

static lv_obj_t* s_page_box = nullptr;   // the current page's content
static lv_obj_t* s_dots = nullptr;
static int s_page = CLOCK;   // kept across rebuilds (the home screen is rebuilt on return)
static uint32_t s_shows = 0;   // what the page was drawn with (UITask::homeShows)

// A horizontal swipe anywhere on Home turns the page, tracked from the touch
// itself: LVGL's gesture detector drops a slow swipe (its sum resets on every
// read without movement). Tapping a dot also goes to that page.
static bool     s_touching = false, s_swiped = false;
static lv_point_t s_start;
static const int SWIPE_PX = 40;
static void onDot(lv_event_t* e) { s_ui->setHomePage((int)(uintptr_t)lv_event_get_user_data(e)); }
// Holding an app starts arranging them (after the event: the page is rebuilt).
static void editOn(void*) { s_ui->homeEdit(true); }
static void onAppHold(lv_event_t* e) {
  (void)e;
  lv_indev_wait_release(lv_indev_active());   // the hold isn't also a tap
  lv_async_call(editOn, nullptr);
}

// ── Telemetry fields ──
// NodePrefs::dashboard_fields, shared with L1: ui-core/Telemetry.h.
static const int FIELDS = 3;
static lv_obj_t* s_field_val[FIELDS];
static bool s_news_new = false;           // just put there: the frame goes to it
static lv_obj_t* s_news_row = nullptr;   // with keys: the newest unread conversation, in the fields' place
static lv_obj_t* s_field_pick[FIELDS];   // hidden choices: holding a field opens its picker
static CayenneLPP s_lpp(160);
static uint32_t s_lpp_ms = 0;
static void readSensors(SensorManager& sm) {
  s_lpp.reset();
  queryLocalSensors(sm, board.getMCUTemperature(), s_lpp);
  s_lpp_ms = (millis() - 1) | 1;   // never 0, never ahead of millis()
}

static void onFieldHold(lv_event_t* e) {
  lv_indev_wait_release(lv_indev_active());   // the hold isn't also a tap
  pickerOpen(s_field_pick[(int)(uintptr_t)lv_event_get_user_data(e)]);
}
static void onFieldTap(lv_event_t* e) { s_ui->homeFieldOpen((int)(uintptr_t)lv_event_get_user_data(e)); }
static void onFieldPicked(lv_event_t* e) {
  s_ui->homeFieldSet((int)(uintptr_t)lv_event_get_user_data(e), choiceSelected((lv_obj_t*)lv_event_get_target(e)));
}
static void onClockTap(lv_event_t* e) {
  (void)e;
#if FEAT_KID_MODE
  if (s_ui && s_ui->kidModeActive()) return;
#endif
  s_ui->showClock();
}

// ── Minimap ──
// The map's tiles (its cache, one decode per loop pass) in a small view:
// centred on you, zoomed out until whoever shares a position and the target
// fit too. Re-framed every few seconds while the page is up.
namespace mini {
static const int COLS = 3, ROWS = 2;   // 256 px tiles over a ~300 x 170 view at any offset
static const int MAX_Z = 16, SOLO_Z = 15, MARGIN = 24;
static lv_obj_t* s_area = nullptr;
static lv_obj_t* s_cells[COLS * ROWS];
static lv_obj_t* s_imgs[COLS * ROWS];
static lv_obj_t* s_hint = nullptr;
static lv_obj_t* s_caption = nullptr;
static const int MAX_PTS = LiveTrackStore::CAPACITY + 2;
enum : uint8_t { P_ME, P_LAST, P_TARGET, P_LIVE, P_SOS, P_NEXT };   // how a point's dot looks
struct Pt { int32_t lat, lon; uint8_t kind; lv_obj_t* obj; };
static PSRAM_BSS Pt s_pts[MAX_PTS];   // [0] you, then the target, then live shares
static int s_npts = 0;
static bool s_fitted = false;   // homeMapFit() ran for this map
static int s_z = mapview::DEFAULT_Z;
static double s_cx = 0, s_cy = 0;   // centre, in tiles at s_z
static bool s_pending = false;
static Every s_next_fit;
static mapview::Grid s_grid;   // under the tiles, as on the map

// The trail and the followed route (or Track back), over the tiles and under
// the dots: the map's own points (navmap / routemap), cut to 2 px steps for
// this view. One buffer, the trail's points first. Drawn as on the map: the
// route under the trail, but Track back's dashed over it.
static const int LP_MAX = 3000;
static lv_obj_t* s_lines = nullptr;
static lv_point_precise_t* s_lp = nullptr;
static int s_lp_trail = 0, s_lp_n = 0;
static bool s_lp_dashed = false;
static int32_t s_lp_x0 = 0, s_lp_y0 = 0;   // the object's screen origin s_lp was made for

// The corners rounded over the tiles, a page-coloured rim round the map drawn
// inside it: cut out of the tiles instead (clip_corner), they went through a
// layer, a third of what the page cost to draw.
static void onCornersDraw(lv_event_t* e) {
  static const int W = theme::RADIUS / 2;   // the corner's tip is 0.42 of the radius from its arc
  lv_layer_t* layer = lv_event_get_layer(e);
  lv_area_t a;
  lv_obj_get_coords((lv_obj_t*)lv_event_get_target(e), &a);
  const lv_area_t was = layer->_clip_area;
  if (lv_area_intersect(&layer->_clip_area, &was, &a)) {
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_opa = LV_OPA_TRANSP;
    d.border_color = lv_color_hex(theme::BG);
    d.border_width = W;
    d.radius = theme::RADIUS + W;
    lv_area_increase(&a, W, W);
    lv_draw_rect(layer, &d, &a);
  }
  layer->_clip_area = was;
}

static void onLinesDraw(lv_event_t* e) {
  if (s_lp_n < 2) return;
  mapstyle::followObj(lv_event_get_current_target_obj(e), s_lp, s_lp_n, s_lp_x0, s_lp_y0);
  using namespace mapstyle;
  lv_layer_t* layer = lv_event_get_layer(e);
  const int rn = s_lp_n - s_lp_trail;
  if (!s_lp_dashed) polyline(layer, s_lp + s_lp_trail, rn, ROUTE, ROUTE_W, LIGHT_CASE);
  polyline(layer, s_lp, s_lp_trail, TRAIL, TRAIL_W, LIGHT_CASE);
  if (s_lp_dashed) dashedPolyline(layer, s_lp + s_lp_trail, rn, ROUTE, TRAIL_W, 0);
}

// `n` normalised points (offsets from ox, oy) into s_lp, 2 px apart at least,
// the last one always; `scale` px per world, `left` / `top` the view's corner.
static void addLine(const float* nx, const float* ny, int n, double ox, double oy, double scale, double left, double top) {
  if (!nx || !ny || n < 2) return;
  const float fs = (float)scale;
  const float bx = (float)(ox * scale - left) + s_lp_x0, by = (float)(oy * scale - top) + s_lp_y0;
  float lx = 0, ly = 0;
  for (int i = 0; i < n && s_lp_n < LP_MAX; i++) {
    const float x = nx[i] * fs + bx, y = ny[i] * fs + by;
    if (i > 0 && i < n - 1 && fabsf(x - lx) < 2 && fabsf(y - ly) < 2) continue;
    s_lp[s_lp_n].x = (lv_value_precise_t)lroundf(x);
    s_lp[s_lp_n].y = (lv_value_precise_t)lroundf(y);
    s_lp_n++;
    lx = x; ly = y;
  }
}

static void onTap(lv_event_t* e) { (void)e; s_ui->openMap(true); }

static lv_obj_t* dot(uint8_t kind) {
  // As on the map (MapStyle.h). The accent is read here: it can change after
  // the first dot (Settings > Display).
  lv_obj_t* o = lv_obj_create(s_area);
  lv_obj_remove_style_all(o);
  switch (kind) {
    case P_ME:     mapstyle::styleDot(o, 14, theme::ACCENT, 2); break;
    case P_LAST:   // no fix: the last position, hollow
      mapstyle::styleDot(o, 14, mapstyle::RING, 3);
      lv_obj_set_style_border_color(o, lv_color_hex(theme::ACCENT), 0);
      break;
    case P_TARGET: mapstyle::styleRing(o, 16, theme::ACCENT, 3); break;
    case P_NEXT:   mapstyle::styleDot(o, 12, mapstyle::ROUTE, 2); break;   // the route's next bend
    case P_LIVE:   mapstyle::styleDot(o, 12, theme::OK, 2); break;
    default:       mapstyle::styleDot(o, 12, theme::FAIL, 2); break;      // someone's SOS, pulsing
  }
  lv_obj_set_clickable(o, false);
  if (kind == P_SOS) mapview::sosPulse(o);
  return o;
}
}  // namespace mini

}  // namespace home
#if HAS_SDR && defined(SIM_PLATFORM)
extern "C" void sim_sdr(int on) { s_has_sdr = on != 0; sdr::fake::s_full = on == 2; home::s_order_loaded = false; }   // 2: no memory for it
#endif

// What a Home tile (`w` wide) shows: the icon over the name, centred. A name
// longer than a line has two, with the icon up to make room; past them it's cut.
static void tileFace(lv_obj_t* b, int32_t w, const char* icon, uint32_t icon_col, const char* text, uint32_t col) {
  const int32_t line = lv_font_get_line_height(THEME_FONT_SMALL);
  lv_point_t sz;
  const int32_t tw = w - (keysUi() ? 4 : 10);
  lv_text_get_size(&sz, text, THEME_FONT_SMALL, 0, 0, tw, LV_TEXT_FLAG_NONE);
  bool two = sz.y > line;
  bool tight = false;   // a word a letter too long: closer set, never split
  for (const char* p = text; two && p && *p; p = strchr(p, ' '), p = p ? p + 1 : p) {
    char word[24];
    textfit::copy(word, LV_MIN(sizeof(word), strcspn(p, " ") + 1), p);
    if (chart::textW(word) > tw) tight = true;
  }
  if (tight && !strchr(text, ' ')) two = false;
  lv_obj_align(label(b, icon, THEME_FONT_TILE, icon_col), LV_ALIGN_CENTER, 0, (two ? -22 : -11) - (keysUi() ? 3 : 0));
  lv_obj_t* n = label(b, text, THEME_FONT_SMALL, col);
  lv_label_set_long_mode(n, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_style_text_align(n, LV_TEXT_ALIGN_CENTER, 0);
  if (tight) lv_obj_set_style_text_letter_space(n, -1, 0);
  lv_obj_set_size(n, tw, two ? 2 * line : line);
  lv_obj_align(n, LV_ALIGN_CENTER, 0, keysUi() ? 20 : 14);
}

// Home tile: an app or a favourite, icon over name, a badge for unread.
static lv_obj_t* homeTile(lv_obj_t* parent, const char* icon, const char* text, lv_event_cb_t cb, int badge_n, int c = home::COLS) {
  int w = (lv_display_get_horizontal_resolution(NULL) - 2 * theme::PAD - (c - 1) * homeGap()) / c;
  lv_obj_t* b = lv_button_create(parent);
  lv_obj_set_size(b, w, homeTileH(home::ROWS));   // they fill the page
  lv_obj_set_style_pad_all(b, keysUi() ? 0 : 4, 0);
  lv_obj_set_style_radius(b, theme::RADIUS, 0);
  lv_obj_set_style_shadow_width(b, 0, 0);
  lv_obj_set_style_bg_color(b, lv_color_hex(theme::SURFACE), 0);
  lv_obj_set_style_bg_color(b, lv_color_hex(theme::SURFACE_2), LV_STATE_PRESSED);
  if (keysUi()) lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);   // nothing to hit: the icon and its name
  if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
  tileFace(b, w, icon, theme::ACCENT, text, theme::TEXT);
  tileBadge(b, badge_n);
  return b;
}

// ── Arranging the apps ──
// Every app is on the pages, a hidden one dimmed with a "+" (the others a
// "-"). A tap hides / shows it; a drag lifts a copy of the tile on the top
// layer (the tile dims in place) and drops the app into the slot under the
// finger. While it's dragged the page already shows where it would land: the
// dimmed tile takes that slot and the tiles it pushes glide, names and all, to
// theirs. Held at a screen edge, it goes to that side's page. Done, or the
// side button, ends it.
namespace home {
static lv_obj_t* s_ghost = nullptr;
static int s_carry = -1;             // with keys: the app in hand (its order position), moved by the arrows
static int s_drag_pos = -1;          // order position of the tile under the finger
static bool s_dragged = false;       // past the slop: the release is a drop, not a tap
static lv_point_t s_drag_start, s_ghost_org;
static uint32_t s_edge_since = 0;
static const int DRAG_SLOP = 8, EDGE_PX = 20;
static const uint32_t EDGE_MS = 600, GLIDE_MS = 160;
static lv_point_t s_slot_c[PER_PAGE];   // the slots' centres as the page was laid out
static int s_slots = 0;
static int s_preview = -1;              // the slot the dragged tile shows in now

static void dragEnd() {
  if (s_ghost) { lv_obj_delete(s_ghost); s_ghost = nullptr; }
  s_drag_pos = -1;
  s_edge_since = 0;
  s_slots = 0;
  s_preview = -1;
}
// Leaving Home: arranging ends and the order is saved (UITask::newScreen).
static void leave() {
  dragEnd();
  s_edit = false;
  flushOrder();
}

// Where the slots are, taken once when a drag starts: the tiles then move
// about under the finger, the slots don't.
static void captureSlots() {
  s_slots = 0;
  for (int i = 0; i < (int)lv_obj_get_child_count(s_page_box) && i < PER_PAGE; i++) {
    lv_area_t a;
    lv_obj_get_coords(lv_obj_get_child(s_page_box, i), &a);
    s_slot_c[s_slots++] = { (a.x1 + a.x2) / 2, (a.y1 + a.y2) / 2 };
  }
}

// The slot on this page nearest the point, 0..PER_PAGE-1.
static int slotAt(lv_point_t p) {
  int best = 0;
  int32_t bd = INT32_MAX;
  for (int i = 0; i < s_slots; i++) {
    int32_t dx = p.x - s_slot_c[i].x, dy = p.y - s_slot_c[i].y;
    if (dx * dx + dy * dy < bd) { bd = dx * dx + dy * dy; best = i; }
  }
  return best;
}

// The dragged tile `t` into `slot`, the others closing up round it: each
// tile is laid out at its new place, then glides there from where it showed.
static void previewSlot(lv_obj_t* t, int slot) {
  if (slot == s_preview) return;
  s_preview = slot;
  const int n = (int)lv_obj_get_child_count(s_page_box);
  lv_obj_t* objs[PER_PAGE];
  lv_point_t was[PER_PAGE];
  for (int i = 0; i < n && i < PER_PAGE; i++) {
    objs[i] = lv_obj_get_child(s_page_box, i);
    lv_area_t a;
    lv_obj_get_coords(objs[i], &a);   // where it shows, mid-glide included
    was[i] = { a.x1, a.y1 };
    lv_anim_delete(objs[i], anim::setTx);
    lv_anim_delete(objs[i], anim::setTy);
    lv_obj_set_style_translate_x(objs[i], 0, 0);
    lv_obj_set_style_translate_y(objs[i], 0, 0);
  }
  lv_obj_move_to_index(t, slot);
  lv_obj_update_layout(s_page_box);
  for (int i = 0; i < n && i < PER_PAGE; i++) {
    lv_area_t a;
    lv_obj_get_coords(objs[i], &a);
    if (was[i].x != a.x1) anim::run(objs[i], anim::setTx, was[i].x - a.x1, 0, GLIDE_MS);
    if (was[i].y != a.y1) anim::run(objs[i], anim::setTy, was[i].y - a.y1, 0, GLIDE_MS);
  }
}

// The page is rebuilt after the event that changed it, not inside it.
static int s_pending_from, s_pending_to, s_pending_page;
static void applyDrop(void*) {
  if (!s_edit || !s_ui || s_ui->kidModeActive()) return;
  s_ui->homeAppDrop(s_pending_from, s_pending_to);
  if (s_pending_page >= 0) s_ui->setHomePage(s_pending_page);
}
static void applyToggle(void*) {
  if (!s_edit || !s_ui || s_ui->kidModeActive()) return;
  s_ui->homeAppToggle(s_pending_from);
}
static void later(int from, int to, int page, bool toggle) {
  s_pending_from = from; s_pending_to = to; s_pending_page = page;
  lv_async_call(toggle ? applyToggle : applyDrop, nullptr);
}

static void onEditTile(lv_event_t* e) {
  lv_event_code_t code = lv_event_get_code(e);
  if (code != LV_EVENT_PRESSED && code != LV_EVENT_PRESSING && code != LV_EVENT_RELEASED && code != LV_EVENT_PRESS_LOST) return;
  lv_obj_t* t = (lv_obj_t*)lv_event_get_current_target(e);
  int pos = (int)(uintptr_t)lv_event_get_user_data(e);
  lv_indev_t* in = lv_indev_active();
  lv_point_t p = { 0, 0 };
  if (in) lv_indev_get_point(in, &p);
  if (code == LV_EVENT_PRESSED) {
    dragEnd();
    s_drag_pos = pos;
    s_dragged = false;
    s_drag_start = p;
    return;
  }
  if (s_drag_pos != pos) return;
  if (code == LV_EVENT_PRESSING) {
    if (!s_dragged) {
      if (abs(p.x - s_drag_start.x) < DRAG_SLOP && abs(p.y - s_drag_start.y) < DRAG_SLOP) return;
      s_dragged = true;
      s_swiped = true;   // this touch is a drag, not a page swipe, to its end
      const App& a = APP_LIST[orderApp(pos)];
      s_ghost = homeTile(lv_layer_top(), a.icon, i18n::tr(a.text), nullptr, 0);
      lv_obj_set_clickable(s_ghost, false);
      lv_obj_set_style_border_width(s_ghost, 2, 0);
      lv_obj_set_style_border_color(s_ghost, lv_color_hex(theme::ACCENT), 0);
      lv_area_t c;
      lv_obj_get_coords(t, &c);
      s_ghost_org = { c.x1, c.y1 };
      lv_obj_set_style_opa(t, LV_OPA_20, 0);
      captureSlots();
      s_preview = lv_obj_get_index(t);
    }
    lv_obj_set_pos(s_ghost, s_ghost_org.x + p.x - s_drag_start.x, s_ghost_org.y + p.y - s_drag_start.y);
    int w = lv_display_get_horizontal_resolution(NULL);
    int side = p.x < EDGE_PX ? -1 : p.x >= w - EDGE_PX ? 1 : 0;
    if (!side) previewSlot(t, slotAt(p));
    int page = s_page + side;
    if (!side || page < APPS || page >= pageCount()) { s_edge_since = 0; return; }
    if (!s_edge_since) { s_edge_since = (millis() - 1) | 1; return; }   // never 0, never ahead of millis()
    if (millis() - s_edge_since < EDGE_MS) return;
    // Onto that page's nearest slot; the finger lifts to drag it on from there.
    int to = side > 0 ? (page - APPS) * PER_PAGE : (page - APPS) * PER_PAGE + PER_PAGE - 1;
    dragEnd();
    lv_indev_wait_release(in);
    later(pos, to < APP_COUNT ? to : APP_COUNT - 1, page, false);
    return;
  }
  bool dropped = s_dragged && s_ghost;
  int slot = s_preview >= 0 ? s_preview : slotAt(p);   // where the page already shows it
  dragEnd();
  if (code == LV_EVENT_PRESS_LOST) { later(pos, pos, -1, false); return; }   // rebuilt as it was
  if (!dropped) { later(pos, 0, -1, true); return; }   // a tap
  int to = (s_page - APPS) * PER_PAGE + slot;
  later(pos, to < APP_COUNT ? to : APP_COUNT - 1, -1, false);
}

// The order position of a tile being arranged, -1 for anything else.
static int editPos(lv_obj_t* o) {
  if (!s_edit || !o || lv_obj_get_parent(o) != s_page_box) return -1;
  const int pos = (s_page - APPS) * PER_PAGE + lv_obj_get_index(o);
  return pos < APP_COUNT ? pos : -1;
}

static void editDone(void*) { if (!s_edit || !s_ui) return; s_ui->homeEdit(false); }
static void onEditDone(lv_event_t* e) { (void)e; lv_async_call(editDone, nullptr); }

// A tile being arranged: dimmed if hidden, a round "+" / "-" in its corner.
static void editTile(lv_obj_t* box, int pos) {
  const App& a = APP_LIST[orderApp(pos)];
  bool on = orderShown(pos);
  lv_obj_t* t = homeTile(box, a.icon, i18n::tr(a.text), nullptr, 0);
  lv_obj_set_press_lock(t, true);   // still its press when the finger leaves it
  lv_obj_add_event_cb(t, onEditTile, LV_EVENT_ALL, (void*)(uintptr_t)pos);
  if (!on) {
    lv_obj_set_style_bg_color(t, lv_color_hex(theme::BG), 0);
    lv_obj_set_style_border_color(t, lv_color_hex(theme::SURFACE_2), 0);
    lv_obj_set_style_border_width(t, 1, 0);
    for (int i = 0; i < 2; i++) lv_obj_set_style_text_opa(lv_obj_get_child(t, i), LV_OPA_40, 0);
  }
  if (a.id == ALWAYS) return;
  lv_obj_t* b = lv_obj_create(t);
  lv_obj_remove_style_all(b);
  lv_obj_set_clickable(b, false);
  lv_obj_set_size(b, 20, 20);
  lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(b, lv_color_hex(on ? theme::SURFACE_2 : theme::ACCENT), 0);
  lv_obj_align(b, LV_ALIGN_TOP_RIGHT, 2, -2);
  lv_obj_center(label(b, on ? LV_SYMBOL_MINUS : LV_SYMBOL_PLUS, THEME_FONT_SMALL, on ? theme::TEXT : theme::ON_ACCENT));
}
}  // namespace home

void UITask::homeEdit(bool on) {
  using namespace home;
#if FEAT_KID_MODE
  if (on && kidModeActive()) return;
#endif
  dragEnd();
  s_edit = on;
  s_carry = -1;
  if (on) {
    loadOrder();
    if (s_page < APPS) s_page = APPS;
  } else {
    flushOrder();
    if (s_page >= pageCount()) s_page = pageCount() - 1;
  }
  if (_screen == SCR_HOME) buildHome();   // in place
  else showHome();
  if (on) { if (!keysUi()) showToast(TR("Drag to move, tap to hide or show")); }   // with keys the line at the bottom says it
}

void UITask::homeAppDrop(int from, int to) {
  using namespace home;
  if (!s_edit || kidModeActive()) return;
  if (from == to || from < 0 || to < 0 || from >= APP_COUNT || to >= APP_COUNT) { setHomePage(s_page); return; }
  char c = s_order[from];
  if (from < to) memmove(s_order + from, s_order + from + 1, to - from);
  else memmove(s_order + to + 1, s_order + to, from - to);
  s_order[to] = c;
  s_order_dirty = true;
  setHomePage(s_page);
}

void UITask::homeAppToggle(int pos) {
  using namespace home;
  if (!s_edit || kidModeActive()) return;
  if (pos < 0 || pos >= APP_COUNT || APP_LIST[orderApp(pos)].id == ALWAYS) return;
  s_order[pos] = orderShown(pos) ? tolower((unsigned char)s_order[pos]) : toupper((unsigned char)s_order[pos]);
  s_order_dirty = true;
  setHomePage(s_page);
}

void UITask::showHome() {
  _screen = SCR_HOME;
  _share_text[0] = '\0';   // a share not sent to anyone
  buildHome();
  refreshHome();
}

// The side button: back to the clock page, from wherever.
void UITask::goHome() {
  if (_nav_overlay) navClosePopup();
  pickerClose();
  int was = home::s_page;
  home::s_page = home::CLOCK;
  if (_screen == SCR_HOME && home::s_edit) {   // arranging ends; the page dots change with it
    home::leave();
    buildHome();
    return;
  }
  if (_screen == SCR_HOME) {   // another page: the clock fades up in its place
    if (was == home::CLOCK) return;
    setHomePage(home::CLOCK);
    if (home::s_page_box) anim::fadeIn(home::s_page_box);
    return;
  }
  showHome();
}

void UITask::buildHome() {
  lv_obj_t* body = newScreen(NULL, false);
  lv_obj_set_scrollable(body, false);   // a drag is a page swipe, not a scroll
  lv_obj_set_height(body, lv_display_get_vertical_resolution(NULL) - theme::STATUS_H - theme::hintsH());
  lv_obj_set_style_pad_bottom(body, homeDotsH(), 0);  // the dots
  home::s_page_box = lv_obj_create(body);
  styleSurface(home::s_page_box, theme::BG);
  lv_obj_set_scrollable(home::s_page_box, false);
  lv_obj_set_width(home::s_page_box, LV_PCT(100));
  lv_obj_set_flex_grow(home::s_page_box, 1);

  home::s_dots = lv_obj_create(body);
  lv_obj_remove_style_all(home::s_dots);
  lv_obj_set_ignore_layout(home::s_dots, true);
  const int dots_h = homeDotsH() - (keysUi() ? 2 : 4);
  lv_obj_set_size(home::s_dots, LV_SIZE_CONTENT, dots_h);
  lv_obj_align(home::s_dots, LV_ALIGN_BOTTOM_MID, 0, dots_h);
  lv_obj_set_flex_flow(home::s_dots, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(home::s_dots, LV_FLEX_ALIGN_CENTER, keysUi() ? LV_FLEX_ALIGN_END : LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);   // clear of the page over them
  lv_obj_set_style_pad_column(home::s_dots, 12, 0);
  int pages = home::pageCount();
#if FEAT_KID_MODE
  const int first_page = kidModeActive() ? home::CLOCK : 0;
  if (home::s_page < first_page) home::s_page = first_page;
#else
  const int first_page = 0;
#endif
  if (home::s_page >= pages) home::s_page = pages - 1;   // apps hidden since
  for (int p = first_page; p < pages; p++) {
    lv_obj_t* d = lv_obj_create(home::s_dots);
    lv_obj_remove_style_all(d);
    const int dot = keysUi() ? 6 : 8;
    lv_obj_set_size(d, dot, dot);
    lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
    lv_obj_set_ext_click_area(d, 8);
    lv_obj_set_clickable(d, true);
    lv_obj_add_event_cb(d, home::onDot, LV_EVENT_CLICKED, (void*)(uintptr_t)p);
  }
  if (home::s_edit && !keysUi()) {   // Done, right of the dots (Return, with keys)
    lv_obj_t* b = lv_button_create(body);
    lv_obj_set_ignore_layout(b, true);
    lv_obj_set_size(b, LV_SIZE_CONTENT, 26);
    lv_obj_set_style_pad_hor(b, 14, 0);
    lv_obj_set_style_radius(b, theme::RADIUS, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(theme::ACCENT), 0);
    lv_obj_align(b, LV_ALIGN_BOTTOM_RIGHT, 0, 24);
    lv_obj_add_event_cb(b, home::onEditDone, LV_EVENT_CLICKED, NULL);
    lv_obj_center(label(b, TR("Done"), THEME_FONT_SMALL, theme::ON_ACCENT));
  }
  setHomePage(home::s_page);
}

// From loop() on Home: turn the page once a press has moved SWIPE_PX sideways.
void UITask::homeSwipePoll() {
  lv_indev_t* in = lv_indev_get_next(NULL);
  if (!in) return;
  bool down = lv_indev_get_state(in) == LV_INDEV_STATE_PRESSED;
  lv_point_t p;
  lv_indev_get_point(in, &p);
  if (!down) { home::s_touching = false; return; }
  if (!home::s_touching) {
    home::s_touching = true;
    home::s_start = p;
    // A touch on the top layer (the status bar), or anywhere while the quick
    // panel is out (it's on the screen then, QuickPanel.h: its slider), isn't
    // Home's: a sideways drag there would end it and turn the page under it.
    home::s_swiped = quickPanelOpen() || lv_indev_search_obj(lv_layer_top(), &p) != nullptr;
    return;
  }
  if (home::s_swiped || home::s_drag_pos >= 0) return;   // a tile being dragged isn't a swipe
  int dx = p.x - home::s_start.x, dy = p.y - home::s_start.y;
  if (abs(dx) < home::SWIPE_PX || abs(dx) < 2 * abs(dy)) return;
  home::s_swiped = true;
  lv_indev_wait_release(in);   // the swipe isn't also a tap on the tile it started on
  setHomePage(home::s_page + (dx < 0 ? 1 : -1));
}

void UITask::setHomePage(int page) {
  using namespace home;
  if (_screen != SCR_HOME || !s_page_box) return;   // s_page_box went with an older screen
#if FEAT_KID_MODE
  const int first_dot = kidModeActive() ? CLOCK : 0;
  if (page < (s_edit ? APPS : first_dot) || page >= pageCount()) return;
#else
  const int first_dot = 0;
  if (page < (s_edit ? APPS : 0) || page >= pageCount()) return;
#endif
  int from = s_page;
  s_page = page;
  lv_obj_clean(s_page_box);
  _home_clock = _home_date = _home_unread = nullptr;
  for (lv_obj_t*& v : s_field_val) v = nullptr;
  s_news_row = nullptr;
  mini::s_area = nullptr;
  mini::s_lines = nullptr;
  s_shows = homeShows();
  lv_obj_set_layout(s_page_box, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(s_page_box, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_flex_align(s_page_box, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  lv_obj_set_style_pad_column(s_page_box, homeGap(), 0);
  lv_obj_set_style_pad_row(s_page_box, homeGap(), 0);

  if (page == FAVS) favGrid(s_page_box);   // DeviceScreen.h
  else if (page == CLOCK) buildHomeClock(s_page_box);
  else if (page == MAP) buildHomeMap(s_page_box);
  else {
    lv_obj_set_flex_align(s_page_box, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
    int first = (page - APPS) * PER_PAGE;
    if (s_edit) for (int pos = first; pos < first + PER_PAGE && pos < APP_COUNT; pos++) editTile(s_page_box, pos);
    else for (int k = first, i; k < first + PER_PAGE && (i = shownApp(k)) >= 0; k++) {
      const App& a = APP_LIST[i];
      lv_obj_t* t = homeTile(s_page_box, a.icon, i18n::tr(a.text), a.cb, a.unread ? unreadTotal() : 0);
#if FEAT_KID_MODE
      if (!kidModeActive()) lv_obj_add_event_cb(t, onAppHold, LV_EVENT_LONG_PRESSED, NULL);
#else
      lv_obj_add_event_cb(t, onAppHold, LV_EVENT_LONG_PRESSED, NULL);
#endif
    }
  }
  for (int i = 0; s_dots && i < (int)lv_obj_get_child_count(s_dots); i++)
    lv_obj_set_style_bg_color(lv_obj_get_child(s_dots, i), lv_color_hex(first_dot + i == page ? theme::ACCENT : theme::SURFACE_2), 0);
  if (page != from) anim::slideIn(s_page_box, page > from ? 48 : -48);
  refreshHome();
}

// The conversations with something unread, the latest first: up to `max`.
int UITask::homeNewest(home::News* out, int max) const {
  const MessageHistory& h = _core->history;
  int n = 0;
  auto put = [&](const home::News& w) {
    int at = n;
    while (at > 0 && (int32_t)(w.ts - out[at - 1].ts) > 0) at--;
    if (at >= max) return;
    for (int i = (n < max ? n : max - 1); i > at; i--) out[i] = out[i - 1];
    out[at] = w;
    if (n < max) n++;
  };
  for (int i = 0; i < MAX_GROUP_CHANNELS; i++) {
#if FEAT_KID_MODE
    if (kidModeActive() && !the_mesh.kidChannelAllowed(i)) continue;
#endif
    home::News w = {};
    w.unread = h.chUnread(i);
    if (!w.unread || !h.histCountForChannel(i)) continue;
    w.channel = i;
    w.pos = h.histEntryForChannel(i, 0);
    w.ts = h.chAtPos(w.pos).timestamp;
    put(w);
  }
#if FEAT_KID_MODE
  if (kidModeActive()) return n;
#endif
  for (int j = 0; j < h.dmHistCount(); j++) {
    home::News w = {};
    w.channel = -1;
    w.pos = h.dmHistPosNewest(j);
    const DmHistEntry& e = h.dmAtPos(w.pos);
    if (e.outgoing) continue;
    memcpy(w.key, e.prefix, sizeof(w.key));
    bool seen = false;   // an older one of a conversation already in
    for (int i = 0; i < n; i++) seen |= out[i].channel < 0 && !memcmp(out[i].key, w.key, sizeof(w.key));
    if (seen || !(w.unread = _core->dmUnread(e.prefix))) continue;
    w.ts = e.timestamp;
    put(w);
  }
  return n;
}

// Two of them under the clock, as rows to open. False: nothing new.
bool UITask::homeNews(lv_obj_t* box) {
  using namespace home;
  static News w[2];   // the rows' events point here
  const int n = homeNewest(w, 2);
  for (int i = 0; i < n; i++) {
    char title[48], sub[64];
    if (w[i].channel >= 0) {
      ChannelDetails ch;
      if (!the_mesh.getChannel(w[i].channel, ch)) ch.name[0] = '\0';
      textfit::copy(title, sizeof(title), ch.name);
      textfit::copy(sub, sizeof(sub), _core->history.chAtPos(w[i].pos).text);
    } else {
      contactName(w[i].key, title, sizeof(title));
      textfit::copy(sub, sizeof(sub), _core->history.dmAtPos(w[i].pos).text);
    }
    plainMentions(sub);
    lv_obj_t* row = listRow(box, title, sub, [](lv_event_t* e) {
      const News* w = (const News*)lv_event_get_user_data(e);
      if (w->channel >= 0) s_ui->openChannel((uint8_t)w->channel); else s_ui->openDM(w->key);
    }, &w[i]);
    lv_obj_set_style_margin_top(row, i ? 4 : 6, 0);
    rowBadge(row, w[i].unread, false);
    if (!i) { s_news_row = row; s_news_new = true; }
  }
  if (n > 1) for (int i = 1; i <= 2; i++) {   // as tall as what the clock leaves them
    lv_obj_t* row = lv_obj_get_child(box, i);
    lv_obj_set_style_max_height(row, theme::rowH(), 0);
    lv_obj_set_flex_grow(row, 1);
    lv_obj_set_style_margin_top(row, 0, 0);   // LVGL shares out the room without counting it: the gap is the box's
    lv_obj_set_style_pad_row(box, 4, 0);
    lv_obj_set_y(lv_obj_get_child(row, 0), 1);    // the title, and the text under it, closer to the edges
    lv_obj_set_y(lv_obj_get_child(row, 1), -1);
  }
  return n > 0;
}

// The clock page: time (a tap opens Clock), date, name, the three fields.
void UITask::buildHomeClock(lv_obj_t* box) {
  using namespace home;
  lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(box, 0, 0);
  lv_obj_t* clk = flexBox(box, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(clk, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
#if FEAT_KID_MODE
  const bool kid = kidModeActive();
  if (!kid) {
    lv_obj_set_clickable(clk, true);
    lv_obj_set_style_opa(clk, LV_OPA_70, LV_STATE_PRESSED);
    lv_obj_add_event_cb(clk, onClockTap, LV_EVENT_CLICKED, NULL);
  }
#else
  lv_obj_set_clickable(clk, true);
  lv_obj_set_style_opa(clk, LV_OPA_70, LV_STATE_PRESSED);
  lv_obj_add_event_cb(clk, onClockTap, LV_EVENT_CLICKED, NULL);
#endif
  _home_clock = clockFace(clk, nullptr, THEME_FONT_TITLE);
  _home_date = label(clk, "", THEME_FONT_BODY, theme::TEXT_MUTED);
  lv_obj_t* name = label(clk, the_mesh.getNodeName(), THEME_FONT_BODY, theme::ACCENT);

  if (keysUi()) {   // what's new first, the fields once it is read
    home::News two[2];
    const int news = homeNewest(two, 2);
    lv_obj_set_hidden(name, news > 1);   // two of them take its line
    lv_obj_set_width(clk, LV_PCT(100));   // lit, it has room round it
    lv_obj_set_style_pad_ver(clk, news > 1 ? 0 : news ? 4 : 7, 0);
    if (homeNews(box)) return;
    for (int i = 0; _prefs && i < FIELDS; i++) if (_prefs->dashboard_fields[i]) lv_obj_set_style_pad_ver(clk, 2, 0);   // the fields take the room
  }
  lv_obj_t* row = flexBox(box, LV_FLEX_FLOW_ROW);
  lv_obj_set_width(row, LV_PCT(100));
  lv_obj_set_style_pad_column(row, theme::GAP, 0);
  lv_obj_set_style_pad_top(row, keysUi() ? 5 : 12, 0);
  char opts[320];
  int o = 0;
  for (int k = 0; k < telemetry::COUNT && o < (int)sizeof(opts) - 24; k++)
    o += textfit::fmt(opts + o, sizeof(opts) - o, "%s%s", k ? "\n" : "", i18n::tr(telemetry::NAME[k]));
  for (int i = 0; i < FIELDS; i++) {
    uint8_t f = _prefs ? _prefs->dashboard_fields[i] : uint8_t(telemetry::NONE);
    if (f >= telemetry::COUNT) f = telemetry::NONE;
    lv_obj_t* c = lv_obj_create(row);
    styleSurface(c, f ? theme::SURFACE : theme::BG);
    lv_obj_set_scrollable(c, false);
    lv_obj_set_height(c, 52);
    lv_obj_set_flex_grow(c, 1);
    lv_obj_set_style_radius(c, theme::RADIUS, 0);
    lv_obj_set_style_bg_color(c, lv_color_hex(theme::SURFACE_2), LV_STATE_PRESSED);
    if (!f) {   // empty: an outline to fill
      lv_obj_set_style_border_color(c, lv_color_hex(theme::SURFACE_2), 0);
      lv_obj_set_style_border_width(c, 1, 0);
    }
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(c, 2, 0);
    s_field_pick[i] = choiceCreate(c, opts, f, TR("Field on the clock page"));
    lv_obj_set_hidden(s_field_pick[i], true);
    lv_obj_add_event_cb(s_field_pick[i], onFieldPicked, LV_EVENT_VALUE_CHANGED, (void*)(uintptr_t)i);
#if FEAT_KID_MODE
    if (kid) {
      lv_obj_set_clickable(c, false);
      if (!f) { lv_obj_set_hidden(c, true); continue; }
      label(c, i18n::tr(telemetry::NAME[f]), THEME_FONT_SMALL, theme::TEXT_MUTED);
      s_field_val[i] = label(c, "--", THEME_FONT_TITLE, theme::TEXT);
      continue;
    }
#endif
    if (keysUi()) {
      static const char* const NAMES[FIELDS] = { TRN("Field 1"), TRN("Field 2"), TRN("Field 3") };
      toOptions(s_field_pick[i], true, i18n::tr(NAMES[i]));
      if (!f) { lv_obj_set_hidden(c, true); continue; }   // nothing there: nothing to see
    }
    if (f) {
      lv_obj_add_event_cb(c, onFieldHold, LV_EVENT_LONG_PRESSED, (void*)(uintptr_t)i);
      lv_obj_add_event_cb(c, onFieldTap, LV_EVENT_CLICKED, (void*)(uintptr_t)i);
      label(c, i18n::tr(telemetry::NAME[f]), THEME_FONT_SMALL, theme::TEXT_MUTED);
      s_field_val[i] = label(c, "--", THEME_FONT_TITLE, theme::TEXT);
    } else {   // a tap is enough on an empty one
      lv_obj_add_event_cb(c, onFieldHold, LV_EVENT_CLICKED, (void*)(uintptr_t)i);
      label(c, LV_SYMBOL_PLUS, THEME_FONT_BODY, theme::TEXT_MUTED);
    }
  }
}

void UITask::homeFieldSet(int slot, int f) {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  if (!_prefs || slot < 0 || slot >= home::FIELDS || f < 0 || f >= telemetry::COUNT) return;
  _prefs->dashboard_fields[slot] = (uint8_t)f;
  prefsSave();
  setHomePage(home::CLOCK);
}

// A tap on a filled field: to where its value is shown in full.
void UITask::homeFieldOpen(int slot) {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  if (!_prefs || slot < 0 || slot >= home::FIELDS) return;
  switch (_prefs->dashboard_fields[slot]) {
    case telemetry::BATT_V: case telemetry::BATT_PCT: showDiagTab(1); return;   // Diagnostics > History
    case telemetry::GPS: case telemetry::SATS: case telemetry::ALT_GPS: showGps(false); return;
    case telemetry::NODES: showNearby(); return;
    case telemetry::SUNRISE: case telemetry::SUNSET: showSun(); return;
    case telemetry::MSGS: showChats(); return;   // unread at the top, with their counts
    default: if (telemetry::isSensor(_prefs->dashboard_fields[slot])) homeSensorsPopup(); return;
  }
}

// One field's value, as short as fits its card.
void UITask::homeFieldText(uint8_t f, char* v, int n) {
  using namespace home;
  if (_core->sunField(f, v, n)) return;
  static const telemetry::Style STYLE = { "\xC2\xB0", true, false, 3 };   // UTF-8 degree
  telemetry::Inputs in;
  in.batt_mv = _batt_mv ? _batt_mv : getBattMilliVolts();
  in.low_batt_mv = _prefs ? _prefs->low_batt_mv : 0;
  in.nodes = the_mesh.getNumContacts();
  in.unread = unreadTotal();
  in.imperial = _prefs && _prefs->units_imperial;
  in.loc = _sensors ? _sensors->getLocationProvider() : nullptr;
  in.gps_on = _core->gpsEnabled();
  if (telemetry::isSensor(f)) {   // the sensors on the bus: read every few seconds, not per field
    if (_sensors && (s_lpp_ms == 0 || millis() - s_lpp_ms > 5000)) {
      readSensors(*_sensors);
    }
    in.lpp = s_lpp.getBuffer();
    in.lpp_len = s_lpp.getSize();
  }
  telemetry::text(f, in, STYLE, v, n);
}

// ── Minimap page ──

void UITask::buildHomeMap(lv_obj_t* box) {
  using namespace home::mini;
  lv_obj_set_layout(box, LV_LAYOUT_NONE);
  s_area = lv_obj_create(box);
  styleSurface(s_area, theme::SURFACE);   // unloaded / missing tiles
  lv_obj_set_size(s_area, LV_PCT(100), LV_PCT(100));
  lv_obj_set_style_radius(s_area, theme::RADIUS, 0);
  lv_obj_add_event_cb(s_area, onCornersDraw, LV_EVENT_DRAW_POST_END, nullptr);
  lv_obj_set_scrollable(s_area, false);
  lv_obj_set_style_bg_color(s_area, lv_color_hex(theme::SURFACE_2), LV_STATE_PRESSED);
  lv_obj_add_event_cb(s_area, onTap, LV_EVENT_CLICKED, NULL);
  lv_obj_add_event_cb(s_area, mapview::drawGrid, LV_EVENT_DRAW_MAIN_END, &s_grid);
  for (int i = 0; i < COLS * ROWS; i++) {
    lv_obj_t* cell = lv_obj_create(s_area);
    lv_obj_remove_style_all(cell);
    lv_obj_set_size(cell, mapview::TILE_PX, mapview::TILE_PX);
    lv_obj_set_clickable(cell, false);
    lv_obj_set_scrollable(cell, false);
    lv_obj_set_hidden(cell, true);
    s_cells[i] = cell;
    s_imgs[i] = lv_image_create(cell);
    lv_image_set_pivot(s_imgs[i], 0, 0);
  }
  s_lines = lv_obj_create(s_area);   // over the tiles; the dots come after it
  lv_obj_remove_style_all(s_lines);
  lv_obj_set_size(s_lines, LV_PCT(100), LV_PCT(100));
  lv_obj_set_clickable(s_lines, false);
  lv_obj_add_event_cb(s_lines, onLinesDraw, LV_EVENT_DRAW_MAIN, nullptr);
  if (!s_lp) s_lp = psramBuf<lv_point_precise_t>(LP_MAX);
  s_lp_n = s_lp_trail = 0;
  routemap::s_slot = -2;   // the route's points read again for this page
  s_npts = 0;
  s_fitted = false;
  s_hint = label(s_area, "", THEME_FONT_SMALL, theme::TEXT);
  lv_obj_set_style_bg_color(s_hint, lv_color_hex(theme::BG), 0);
  lv_obj_set_style_bg_opa(s_hint, LV_OPA_COVER, 0);   // opaque over the tiles, as the map's pills
  lv_obj_set_style_radius(s_hint, theme::RADIUS_SM, 0);
  lv_obj_set_style_pad_hor(s_hint, 8, 0);
  lv_obj_set_style_pad_ver(s_hint, 4, 0);
  lv_obj_set_style_text_align(s_hint, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_center(s_hint);
  lv_obj_set_hidden(s_hint, true);
  s_caption = label(s_area, "", THEME_FONT_SMALL, theme::TEXT);   // who's on it
  lv_obj_set_style_bg_color(s_caption, lv_color_hex(theme::BG), 0);
  lv_obj_set_style_bg_opa(s_caption, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(s_caption, theme::RADIUS_SM, 0);
  lv_obj_set_style_pad_hor(s_caption, 6, 0);
  lv_obj_set_style_pad_ver(s_caption, 2, 0);
  lv_obj_align(s_caption, LV_ALIGN_BOTTOM_LEFT, 6, -6);
  mapview::applySettings();
  mapview::s_available = lvport::mountStorage() && mapview::s_provider->available();
  layoutNow(s_area);
  homeMapFit();
  homeMapLayout();
}

// Picks the points, the centre and the zoom that fits them. False when
// nothing changed since the last call (no re-layout, no redraw): the dots
// stay, moved or restyled only when their points did.
bool UITask::homeMapFit() {
  using namespace home::mini;
  if (!s_area) return false;
  Pt pts[MAX_PTS];
  int np = 0;
  int32_t lat, lon;
  bool me = _core->course.currentLocation(lat, lon);
  int live = 0;
  bool target = false;
  bool last = false;   // no fix: the saved / app-set position, hollow
  if (me) pts[np++] = { lat, lon, P_ME, nullptr };
  else if (_sensors && (_sensors->node_lat != 0 || _sensors->node_lon != 0)) {
    last = true;
    pts[np++] = { (int32_t)lround(_sensors->node_lat * 1e6), (int32_t)lround(_sensors->node_lon * 1e6), P_LAST, nullptr };
  }
  const RouteGuide& g = _core->guide;
  const bool guided = g.active();
  if (guided && g.target(lat, lon)) pts[np++] = { lat, lon, P_NEXT, nullptr };   // the next bend, or back to the route
  int32_t tlat = 0, tlon = 0;
  if (_core->locator.activeTargetPos(tlat, tlon)) {
    target = true;
    pts[np++] = { tlat, tlon, P_TARGET, nullptr };
  }
  const LiveTrackStore& lt = _core->live_share.track();
  uint32_t now = rtc_clock.getCurrentTime();
#if FEAT_KID_MODE
  for (int i = 0; !kidModeActive() && i < LiveTrackStore::CAPACITY && np < MAX_PTS; i++) {
#else
  for (int i = 0; i < LiveTrackStore::CAPACITY && np < MAX_PTS; i++) {
#endif
    if (!lt.isActive(i, now)) continue;
    const LiveTrackStore::Entry& e = lt.slotAt(i);
    pts[np++] = { e.lat_1e6, e.lon_1e6, e.sos ? P_SOS : P_LIVE, nullptr };
    live++;
  }
  bool same = np == s_npts;
  for (int i = 0; i < np && same; i++)
    same = pts[i].kind == s_pts[i].kind && pts[i].lat == s_pts[i].lat && pts[i].lon == s_pts[i].lon && s_pts[i].obj;
  // The trail and the route are redrawn when they change, even with the dots still.
  const bool lines = navTrailSync() | routemap::sync(g);
  char cap[64];
  int o = textfit::fmt(cap, sizeof(cap), "%s", me ? TR("You") : last ? TR("Last position") : TR("No position yet"));
  if (guided) {
    char l[28];
    g.label(l, sizeof(l), _prefs && _prefs->units_imperial);
    o += textfit::fmt(cap + o, sizeof(cap) - o, "  %s", l);
  } else if (target && np > 0 && pts[0].kind != P_TARGET) {
    char d[12];
    geo::fmtDist(d, sizeof(d), geo::haversineKm(pts[0].lat, pts[0].lon, tlat, tlon), _prefs && _prefs->units_imperial);
    o += textfit::fmt(cap + o, sizeof(cap) - o, "  " UI_SYMBOL_FLAG " %s", d);
  }
  if (live) snprintf(cap + o, sizeof(cap) - o, "  " UI_SYMBOL_PIN " %d", live);
  setText(s_caption, cap);   // the distances move with the dots still
  if (same && s_fitted && !lines) return false;
  s_fitted = true;
  bool made = false;
  for (int i = 0; i < np; i++) {   // the same dot where the kind matches
    lv_obj_t* obj = i < s_npts && s_pts[i].kind == pts[i].kind ? s_pts[i].obj : nullptr;
    if (!obj) {
      if (i < s_npts && s_pts[i].obj) lv_obj_delete(s_pts[i].obj);
      obj = dot(pts[i].kind);
      made = true;
    }
    pts[i].obj = obj;
  }
  for (int i = np; i < s_npts; i++) if (s_pts[i].obj) lv_obj_delete(s_pts[i].obj);
  memcpy(s_pts, pts, np * sizeof(Pt));
  s_npts = np;
  if (made) {
  lv_obj_move_foreground(s_hint);
  lv_obj_move_foreground(s_caption);
  }

  if (s_npts == 0) {   // nothing to show: where the map was left, else the default view
    if (_map_z) {
      s_z = _map_z;
      s_cx = _map_cx;
      s_cy = _map_cy;
    } else {
      s_z = mapview::DEFAULT_Z;
      s_cx = mapview::lonToTileX(mapview::DEFAULT_LON, s_z);
      s_cy = mapview::latToTileY(mapview::DEFAULT_LAT, s_z);
    }
    return true;
  }
  // Bounds in world units (tiles at z 0), then the deepest zoom they fit at.
  double x0 = 1e9, x1 = -1e9, y0 = 1e9, y1 = -1e9;
  for (int i = 0; i < s_npts; i++) {
    double x = mapview::lonToTileX(s_pts[i].lon / 1e6, 0), y = mapview::latToTileY(s_pts[i].lat / 1e6, 0);
    x0 = fmin(x0, x); x1 = fmax(x1, x); y0 = fmin(y0, y); y1 = fmax(y1, y);
  }
  if (guided) {   // the whole route followed, as on L1's Map page
    const RouteInfo& ri = g.info();
    x0 = fmin(x0, mapview::lonToTileX(ri.min_lon / 1e6, 0)); x1 = fmax(x1, mapview::lonToTileX(ri.max_lon / 1e6, 0));
    y0 = fmin(y0, mapview::latToTileY(ri.max_lat / 1e6, 0)); y1 = fmax(y1, mapview::latToTileY(ri.min_lat / 1e6, 0));
  }
  const bool several = s_npts > 1 || guided;
  int w = lv_obj_get_width(s_area) - 2 * MARGIN, h = lv_obj_get_height(s_area) - 2 * MARGIN - 20;
  s_z = several ? mapview::fitZoom(x1 - x0, y1 - y0, w, h, MAX_Z) : SOLO_Z;
  s_cx = (x0 + x1) / 2 * (1 << s_z);
  s_cy = (y0 + y1) / 2 * (1 << s_z);
  return true;
}

// Places tiles and points; notes whether a tile still has to be decoded.
void UITask::homeMapLayout() {
  using namespace home::mini;
  if (!s_area) return;
  int w = lv_obj_get_width(s_area), h = lv_obj_get_height(s_area);
  double left = s_cx * mapview::TILE_PX - w / 2.0, top = s_cy * mapview::TILE_PX - h / 2.0;
  int tx0 = (int)floor(left / mapview::TILE_PX), ty0 = (int)floor(top / mapview::TILE_PX);
  int n = 1 << s_z;
  s_pending = false;
  int shown = 0;
  char sl[16];
  double lat = atan(sinh(M_PI * (1 - 2 * s_cy / (double)n))) * 180.0 / M_PI;
  mapview::setGrid(s_area, s_grid, left, top, mapview::gridStep(s_z, lat, _prefs && _prefs->units_imperial, 48, sl, sizeof(sl)));
  bool tiled = true;
  for (int j = 0; j < ROWS; j++) {
    for (int i = 0; i < COLS; i++) {
      lv_obj_t* cell = s_cells[j * COLS + i];
      lv_obj_t* img = s_imgs[j * COLS + i];
      int tx = tx0 + i, ty = ty0 + j, wx = ((tx % n) + n) % n;
      int px = (int)lround(tx * (double)mapview::TILE_PX - left), py = (int)lround(ty * (double)mapview::TILE_PX - top);
      mapview::TileCache::Slot* show = nullptr;
      int k = 0;
      if (mapview::s_available && ty >= 0 && ty < n && px < w && py < h) {
        mapview::TileCache::Slot* s = mapview::s_cache.find(s_z, wx, ty);
        if (s && s->present) show = s;
        else if (s) {   // none at this zoom: a coarser one, magnified
          int wz, ax, ay;
          show = mapview::ancestorFor(s_z, wx, ty, k, wz, ax, ay);
          if (!show && wz >= 0) s_pending = true;
        } else {
          s_pending = true;
          show = mapview::cachedAncestor(s_z, wx, ty, k);
        }
      }
      if (!show) {
        lv_obj_set_hidden(cell, true);
        if (px < w && py < h) tiled = false;
        continue;
      }
      if (lv_image_get_src(img) != &show->dsc) lv_image_set_src(img, &show->dsc);
      lv_image_set_scale(img, LV_SCALE_NONE << k);
      int m = (1 << k) - 1;
      lv_obj_set_pos(img, -(wx & m) * mapview::TILE_PX, -(ty & m) * mapview::TILE_PX);
      lv_obj_set_pos(cell, px, py);
      lv_obj_set_hidden(cell, false);
      shown++;
    }
  }
  mapview::showTiled(s_area, s_grid, tiled);
  s_lp_n = s_lp_trail = 0;
  if (s_lines && s_lp) {
    lv_area_t a;
    lv_obj_get_coords(s_lines, &a);
    s_lp_x0 = a.x1; s_lp_y0 = a.y1;
    const double scale = (double)mapview::TILE_PX * n;
#if FEAT_KID_MODE
    if (!kidModeActive()) addLine(navmap::s_nx, navmap::s_ny, navmap::s_sync_n, navmap::s_ox, navmap::s_oy, scale, left, top);
#else
    addLine(navmap::s_nx, navmap::s_ny, navmap::s_sync_n, navmap::s_ox, navmap::s_oy, scale, left, top);
#endif
    s_lp_trail = s_lp_n;
    s_lp_dashed = _core->guide.trackBack();
#if FEAT_KID_MODE
    if (!kidModeActive() && _core->guide.active()) addLine(routemap::s_nx, routemap::s_ny, routemap::s_n, routemap::s_ox, routemap::s_oy, scale, left, top);
#else
    if (_core->guide.active()) addLine(routemap::s_nx, routemap::s_ny, routemap::s_n, routemap::s_ox, routemap::s_oy, scale, left, top);
#endif
    lv_obj_invalidate(s_lines);
  }
  for (int i = 0; i < s_npts; i++) {
    double x = mapview::lonToTileX(s_pts[i].lon / 1e6, s_z) * mapview::TILE_PX - left;
    double y = mapview::latToTileY(s_pts[i].lat / 1e6, s_z) * mapview::TILE_PX - top;
    int d = lv_obj_get_width(s_pts[i].obj);
    lv_obj_set_pos(s_pts[i].obj, (int)lround(x) - d / 2, (int)lround(y) - d / 2);
  }
  const char* hint = !mapview::s_available ? TR("No map on the SD card")
                   : !shown && !s_pending ? TR("No map tiles for this area") : nullptr;
  if (hint) { setText(s_hint, hint); lv_obj_set_hidden(s_hint, false); }
  else lv_obj_set_hidden(s_hint, true);
}

// From loop() while the map page is up: tiles one at a time (decoded on the
// other core, placed here), a re-frame every few seconds.
void UITask::homeMapLoop() {
  using namespace home::mini;
  if (!s_area || home::s_touching) return;
  if (s_next_fit.due(5000)) {
    const bool found = mapview::availableNow() || mapview::s_cache.unreadDue();
    if (homeMapFit() || found) homeMapLayout();
  }
  if (mapview::pollTiles()) homeMapLayout();
  if (!s_pending || mapview::s_cache.busy()) return;
  int w = lv_obj_get_width(s_area), h = lv_obj_get_height(s_area);
  double left = s_cx * mapview::TILE_PX - w / 2.0, top = s_cy * mapview::TILE_PX - h / 2.0;
  int tx0 = (int)floor(left / mapview::TILE_PX), ty0 = (int)floor(top / mapview::TILE_PX);
  int n = 1 << s_z;
  for (int j = 0; j < ROWS; j++) {
    for (int i = 0; i < COLS; i++) {
      int tx = tx0 + i, ty = ty0 + j, wx = ((tx % n) + n) % n;
      int px = (int)lround(tx * (double)mapview::TILE_PX - left), py = (int)lround(ty * (double)mapview::TILE_PX - top);
      if (ty < 0 || ty >= n || px >= w || py >= h) continue;
      mapview::TileCache::Slot* s = mapview::s_cache.find(s_z, wx, ty);
      if (!s) { mapview::loadTile(s_z, wx, ty); return; }
      if (s->present) continue;
      int k, wz, ax, ay;
      if (!mapview::ancestorFor(s_z, wx, ty, k, wz, ax, ay) && wz >= 0) {
        mapview::loadTile(wz, ax, ay);
        return;
      }
    }
  }
  homeMapLayout();   // everything looked up
}

int UITask::unreadTotal() {
#if FEAT_KID_MODE
  if (kidModeActive()) return _core->kidUnreadTotal();
#endif
  return _core->dmUnreadTotal() + _core->history.getTotalChannelUnread() + _core->roomUnread();
}

// A sum of what the open page is built from: the unread count (its badges), and
// what a computer or the phone can change with Home open.
uint32_t UITask::homeShows() {
  using namespace home;
  uint32_t h = 2166136261u;   // FNV-1a
  auto add = [&h](const void* d, size_t n) { for (size_t i = 0; i < n; i++) h = (h ^ ((const uint8_t*)d)[i]) * 16777619u; };
  if (s_page == CLOCK) {
    const char* name = the_mesh.getNodeName();
    add(name, strlen(name));
    if (_prefs) add(_prefs->dashboard_fields, sizeof(_prefs->dashboard_fields));
    if (keysUi()) {   // the conversations with something new
      News w[2];
      const int n = homeNewest(w, 2);
      for (int i = 0; i < n; i++) { add(&w[i].channel, sizeof(w[i].channel)); add(w[i].key, sizeof(w[i].key)); add(&w[i].ts, sizeof(w[i].ts)); add(&w[i].unread, sizeof(w[i].unread)); }
    }
  } else if (s_page != MAP) {
    const int unread = unreadTotal();
    add(&unread, sizeof(unread));
    if (s_page == FAVS && _prefs) {
      add(_prefs->favourite_contacts, sizeof(_prefs->favourite_contacts));
      add(_prefs->favourite_kinds, sizeof(_prefs->favourite_kinds));
    }
  }
  return h;
}

// Once a second on Home: the clock, the fields; the page built again when
// what it shows has changed.
void UITask::refreshHome() {
  using namespace home;
  if (!s_edit && s_page_box && homeShows() != s_shows) {
    setHomePage(s_page);
    return;
  }
  if (!_home_clock) return;
  struct tm ti;
  bool known = localTime(_prefs, ti);
  clockFaceSet(_home_clock, known ? &ti : nullptr, _prefs);
  if (known) {
    char date[48];
    fmtDate(date, sizeof(date), ti);
    setText(_home_date, date);
  } else {
    setText(_home_date, TR("time not synced"));
  }
  lv_obj_update_layout(s_page_box);   // a page just built has no widths yet
  for (int i = 0; i < FIELDS; i++) {
    if (!s_field_val[i] || !_prefs) continue;
    char v[24];
    homeFieldText(_prefs->dashboard_fields[i], v, sizeof(v));
    lv_point_t sz;   // a position with three decimals is wider than its card in the title font
    lv_text_get_size(&sz, v, THEME_FONT_TITLE, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    const lv_font_t* f = sz.x > lv_obj_get_content_width(lv_obj_get_parent(s_field_val[i])) ? THEME_FONT_BODY : THEME_FONT_TITLE;
    if (lv_obj_get_style_text_font(s_field_val[i], LV_PART_MAIN) != f) lv_obj_set_style_text_font(s_field_val[i], f, 0);
    setText(s_field_val[i], v);
  }
}
