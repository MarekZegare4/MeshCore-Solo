#pragma once
// The keys' motion: a list following the thing the keys went to, a page read
// further down, the map under its cross. Where it should be is one thing, where
// it is another, and with each frame it covers the same share of the way left:
// off at once, soft at the end, and presses that come before it arrived only
// move the end on, so a key held is one run and not a row of jumps.
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp before MapKeys.h.

namespace glide {

static const float LIST_MS = 45, MAP_MS = 70;   // a third of the way is left after this
static const uint32_t FOLLOW_MS = 260;          // a note still unfolding (Lit.h) moves the end
static const int EDGE_Y = 22, EDGE_X = 10;      // the next one peeps in

static lv_obj_t* s_to = nullptr;     // followed until it's in view
static bool s_end = false;           // taller than the view: its end, not its beginning (come to from below)
static lv_obj_t* s_page = nullptr;   // or scrolled on by s_left
static float s_left = 0;
static bool s_side = false;          // sideways
static float s_mx = 0, s_my = 0;     // the map: px still to go
static uint32_t s_since = 0, s_ms = 0;
#ifdef SOLO_TEST_HOOKS
static uint32_t s_t_n = 0, s_t_ms = 0, s_t_max = 0;   // frames of motion, their time, the longest ("keys")
#endif
static int s_clock = 0;              // what LVGL's animation runs on

static bool onMapNow() { return s_mx || s_my; }
static bool active() { return s_to || s_page || onMapNow(); }

static void gone(lv_event_t* e) {
  lv_obj_t* o = lv_event_get_target_obj(e);
  if (o == s_to) s_to = nullptr;
  if (o == s_page) s_page = nullptr;
}
static void hold(lv_obj_t*& at, lv_obj_t* o) {
  if (at == o) return;
  if (at) lv_obj_remove_event_cb(at, gone);
  at = o;
  if (o) lv_obj_add_event_cb(o, gone, LV_EVENT_DELETE, NULL);
}

// What a frame covers of `left`: whole pixels, one at least.
static int part(float left, float k) {
  const int px = (int)lroundf(left * k);
  return px ? px : left >= 0.5f ? 1 : left <= -0.5f ? -1 : 0;
}

// How far a box scrolls (its content that way, > 0) for a..b to show in lo..hi.
static int into(int a, int b, int lo, int hi, int edge, int room_back, int room_on) {
  if (b - a + 2 * edge > hi - lo) edge = 0;
  int d = b - a > hi - lo ? (s_end ? b - hi : a - lo) : b + edge > hi ? b + edge - hi : a - edge < lo ? a - edge - lo : 0;
  if (a >= lo && b <= hi && abs(d) < 6) d = 0;   // in view: not a few pixels for the next one's sake
  if (room_back < 0) room_back = 0;
  if (room_on < 0) room_on = 0;
  return LV_CLAMP(-room_back, d, room_on);
}

// Every box round s_to scrolled towards it; true once it's all in view.
static bool follow(float k) {
  int sx = 0, sy = 0;   // what the boxes inside have still to go
  for (lv_obj_t* p = lv_obj_get_parent(s_to); p; p = lv_obj_get_parent(p)) {
    if (!lv_obj_is_scrollable(p)) continue;
    const lv_dir_t dir = lv_obj_get_scroll_dir(p);
    lv_area_t a, c;
    lv_obj_get_coords(s_to, &a);
    lv_obj_get_content_coords(p, &c);
    int dx = 0, dy = 0;
    if (dir & LV_DIR_VER) dy = into(a.y1 - sy, a.y2 - sy, c.y1, c.y2, EDGE_Y, lv_obj_get_scroll_top(p), lv_obj_get_scroll_bottom(p));
    if (dir & LV_DIR_HOR) dx = into(a.x1 - sx, a.x2 - sx, c.x1, c.x2, EDGE_X, lv_obj_get_scroll_left(p), lv_obj_get_scroll_right(p));
    if (!dx && !dy) continue;
    const int mx = part(dx, k), my = part(dy, k);
    lv_obj_scroll_by(p, -mx, -my, LV_ANIM_OFF);
    if (!s_to) return true;   // the scroll built the list again
    sx += dx - mx;
    sy += dy - my;
  }
  return !sx && !sy;
}

static void run(void*, int32_t);
static void go() {
  if (lv_anim_get(&s_clock, run)) return;
  s_ms = millis();
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, &s_clock);
  lv_anim_set_exec_cb(&a, run);
  lv_anim_set_values(&a, 0, 1);
  lv_anim_set_duration(&a, 3600000);   // starting over leaves a frame out
  lv_anim_set_path_cb(&a, [](const lv_anim_t*) -> int32_t { static int32_t n = 0; return n = (n + 1) & 0xFFFF; });   // another value, or it isn't called
  lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
  lv_anim_set_early_apply(&a, false);   // else run() is called inside lv_anim_start(), and with nothing left to go deletes what that still uses
  lv_anim_start(&a);
}
static void stop() {
  hold(s_to, nullptr);
  hold(s_page, nullptr);
  s_mx = s_my = 0;
  lv_anim_delete(&s_clock, run);
}

static bool pageStep(float k) {
  const int on = s_side ? lv_obj_get_scroll_right(s_page) : lv_obj_get_scroll_bottom(s_page);
  const int back = s_side ? lv_obj_get_scroll_left(s_page) : lv_obj_get_scroll_top(s_page);
  const int room = s_left > 0 ? on : -back;
  if (s_left > 0 ? s_left > room : s_left < room) s_left = room;
  const int m = part(s_left, k);
  s_left -= m;
  if (m) lv_obj_scroll_by(s_page, s_side ? -m : 0, s_side ? 0 : -m, LV_ANIM_OFF);
  return fabsf(s_left) < 0.5f;
}

static void run(void*, int32_t) {
  const uint32_t now = millis();
  uint32_t dt = now - s_ms;
  if (!dt) return;
#ifdef SOLO_TEST_HOOKS
  s_t_n++; s_t_ms += dt;
  if (dt > s_t_max) s_t_max = dt;
#endif
  if (dt > 60) dt = 60;   // a slow frame: a little behind rather than a jump
  s_ms = now;
  if (onMapNow()) {
    const float k = 1 - expf(-(float)dt / MAP_MS);
    if (!s_ui->onMap()) s_mx = s_my = 0;
    else {
      const int dx = part(s_mx, k), dy = part(s_my, k);
      s_mx = fabsf(s_mx) < 0.5f ? 0 : s_mx - dx;
      s_my = fabsf(s_my) < 0.5f ? 0 : s_my - dy;
      if (dx || dy) { mapview::s_last_pan_ms = now; s_ui->mapPan(dx, dy); }
    }
  }
  const float k = 1 - expf(-(float)dt / LIST_MS);
  if (s_page && pageStep(k)) hold(s_page, nullptr);
  if (s_to && follow(k) && now - s_since > FOLLOW_MS) hold(s_to, nullptr);
  if (!active()) lv_anim_delete(&s_clock, run);
}

// There at once: a screen just opened, or OK on a thing still on its way.
static void finish() {
  if (s_page) { pageStep(1); hold(s_page, nullptr); }
  for (int i = 0; i < 3 && s_to; i++) {   // a list that makes its rows as they come knows its length better the second time
    if (follow(1)) break;
    if (s_to) lv_obj_update_layout(s_to);
  }
  stop();
}

static void to(lv_obj_t* o, bool end = false) {
  hold(s_page, nullptr);
  hold(s_to, o);
  s_end = end;
  s_since = millis();
  go();
}
// Down (> 0) or up by `px` more, `side`: right or left; `cap`: no further ahead of itself than this.
static void page(lv_obj_t* o, int px, int cap, bool side = false) {
  hold(s_to, nullptr);
  if (s_page != o || s_side != side || (s_left > 0) != (px > 0)) s_left = 0;
  hold(s_page, o);
  s_side = side;
  s_left = LV_CLAMP(-(float)cap, s_left + px, (float)cap);
  go();
}
// Something taller than its box read on by an arrow, before the next thing is
// gone to. False: its end is in view, or it all is.
static bool readOn(lv_obj_t* o, lv_obj_t* box, bool down) {
  lv_area_t a, c;
  lv_obj_get_coords(o, &a);
  lv_obj_get_content_coords(box, &c);
  if (lv_area_get_height(&a) <= lv_area_get_height(&c)) return false;
  int coming = 0;   // still on its way: to where it stops first
  if (s_to == o) coming = down ? a.y1 - c.y1 : c.y2 - a.y2;
  else if (s_page == box && (s_left > 0) == down) coming = (int)fabsf(s_left);
  if (coming < 0) coming = 0;
  const int left = (down ? a.y2 - c.y2 : c.y1 - a.y1) - coming;
  if (left <= 0) return false;
  int px = left < 80 ? left : 60;   // no last few pixels on their own
  if (s_to == o) px += coming;
  page(box, down ? px : -px, coming + 80);
  return true;
}
static void map(float dx, float dy) { s_mx += dx; s_my += dy; go(); }
static void mapStop() { s_mx = s_my = 0; }

}  // namespace glide
