#pragma once
#include "../TextFit.h"
// Clock tools (Home > Clock): alarm, countdown timer, stopwatch, this month's
// calendar and the day's sunrise and sunset -- ui-new's Tools > Clock on a touch screen (the calendar
// as ui-new's e-ink has it under the clock). The alarm (NodePrefs alarm_*) and the
// countdown run in the Core's ClockEngine, so they fire on any screen and while
// the display sleeps; the stopwatch is view state here, as in ui-new. Whatever
// fires brings up a full-screen card with Dismiss, and its sound.
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp after NavMap.h.

namespace clockview {

enum : uint8_t { TAB_ALARM, TAB_TIMER, TAB_STOPWATCH, TAB_CALENDAR, TAB_SUN, TAB_COUNT };
enum : uint8_t { ACT_START_STOP, ACT_RESET };

static uint8_t   s_tab = TAB_ALARM;
static uint8_t   s_timer_h = 0, s_timer_m = 5, s_timer_s = 0;   // countdown to start
static bool      s_sw_running = false;
static uint32_t  s_sw_start = 0, s_sw_accum = 0;
static bool      s_shown_running = false;   // timer state the screen was built for
static lv_obj_t* s_big = nullptr;           // timer remaining / stopwatch reading
static lv_obj_t* s_left = nullptr;          // the running timer's bar
static lv_obj_t* s_go_lbl = nullptr;        // Start / Stop
static lv_obj_t* s_ring = nullptr;          // "Timer done" card on the top layer
static lv_obj_t* s_ring_lbl = nullptr;
static lv_obj_t* s_alarm_sw = nullptr;     // follows a time change (setting it arms the alarm)

static struct tm s_cal_tm;    // the day the calendar was drawn for (local)
static uint8_t s_alarm = 0;       // the one the Alarm tab shows
static lv_obj_t* s_alarm_pick = nullptr;   // ... picked by its time
static bool s_snoozed = false;    // the tab was built with one put off
static uint8_t s_alarm_days = 0;  // the days as the Alarm tab found them: "Some days" picked again
static uint32_t s_cal_marks = 0;  // its alarm days, bit (day - 1)
static lv_obj_t* s_cal = nullptr;

// The month as a grid, weeks from Monday: the weekday names, today in an
// accent box, the alarm's days with an accent bar under them, the weekend
// dimmer.
static void onCalendarDraw(lv_event_t* e) {
  lv_obj_t* o = (lv_obj_t*)lv_event_get_target(e);
  lv_layer_t* layer = lv_event_get_layer(e);
  lv_area_t a;
  lv_obj_get_coords(o, &a);
  const struct tm& t = s_cal_tm;
  const int W = a.x2 - a.x1 + 1, cw = W / 7, x0 = a.x1 + (W - 7 * cw) / 2;
  const int head = 16, rows = calmath::weeks(t), ch = (a.y2 - a.y1 + 1 - head) / rows;
  lv_draw_label_dsc_t td;
  lv_draw_label_dsc_init(&td);
  td.align = LV_TEXT_ALIGN_CENTER;
  td.font = THEME_FONT_SMALL;
  for (int c = 0; c < 7; c++) {
    td.color = lv_color_hex(theme::TEXT_MUTED);
    td.text = calmath::colHead(c);
    lv_area_t la = { x0 + c * cw, a.y1, x0 + (c + 1) * cw - 1, a.y1 + head - 1 };
    lv_draw_label(layer, &td, &la);
  }
  td.font = THEME_FONT_BODY;
  const int fh = lv_font_get_line_height(td.font), col0 = calmath::firstCol(t), n = calmath::daysIn(t.tm_year, t.tm_mon);
  char buf[3];
  for (int day = 1; day <= n; day++) {
    const int k = col0 + day - 1, cx = x0 + (k % 7) * cw, cy = a.y1 + head + (k / 7) * ch;
    const bool today = day == t.tm_mday;
    if (today) {
      lv_draw_rect_dsc_t rd;
      lv_draw_rect_dsc_init(&rd);
      rd.radius = theme::RADIUS_SM;
      rd.bg_color = lv_color_hex(theme::ACCENT);
      const int bh = ch - 2 < fh + 2 ? ch - 2 : fh + 2, by = cy + (ch - bh) / 2;
      lv_area_t ra = { cx + 4, by, cx + cw - 5, by + bh - 1 };
      lv_draw_rect(layer, &rd, &ra);
    }
    snprintf(buf, sizeof(buf), "%d", day);
    td.text = buf;
    td.color = lv_color_hex(today ? theme::ON_ACCENT : k % 7 >= 5 ? theme::TEXT_MUTED : theme::TEXT);
    lv_area_t la = { cx, cy + (ch - fh) / 2, cx + cw - 1, cy + (ch + fh) / 2 };
    lv_draw_label(layer, &td, &la);
    if (s_cal_marks & (1UL << (day - 1))) {   // under the number
      lv_draw_rect_dsc_t md;
      lv_draw_rect_dsc_init(&md);
      md.radius = 1;
      md.bg_color = lv_color_hex(today ? theme::ON_ACCENT : theme::ACCENT);
      lv_area_t ma = { cx + cw / 2 - 6, cy + ch - 2, cx + cw / 2 + 6, cy + ch - 1 };
      lv_draw_rect(layer, &md, &ma);
    }
  }
}

// ── Daylight ──
static lv_obj_t* s_sky = nullptr;
static int       s_sun_off = 0;      // days from today
static sunmath::Day s_sun;
static int       s_sun_now = -1;     // the minute the sun is drawn at; -1 on another day
static int       s_sun_mday = 0;     // the day the tab was built on
static UiCore::SunState s_sun_state = UiCore::SUN_OK;

static int nowMin(const struct tm& t) { return t.tm_hour * 60 + t.tm_min; }

// The sun's way over the 24 hours: the day under it filled (what has been of
// it stronger), the night dimmer under the horizon, the sun where it is now.
static void onSkyDraw(lv_event_t* e) {
  lv_layer_t* layer = lv_event_get_layer(e);
  lv_area_t a;
  lv_obj_get_coords(lv_event_get_target_obj(e), &a);
  const int lh = lv_font_get_line_height(THEME_FONT_SMALL);
  const int W = a.x2 - a.x1 + 1, H = a.y2 - a.y1 + 1 - lh - 2;   // the hours under it
  const sunmath::Curve c(s_sun);
  const int hy = a.y1 + (int)(c.horizon * (H - 1));
  auto yAt = [&](int x) { return a.y1 + (int32_t)lroundf(c.y((x + 0.5f) * 1440 / W) * (H - 1)); };
  const int now_x = s_sun_now < 0 ? W : (s_sun_now * W + 720) / 1440;
  lv_draw_rect_dsc_t rd;
  lv_draw_rect_dsc_init(&rd);
  static const int COL = 2;   // px a column
  for (int x = 0; x < W; x += COL) {
    const int y = yAt(x);
    if (y == hy) continue;
    const bool up = y < hy;
    rd.bg_color = lv_color_hex(up ? theme::mix(theme::ACCENT, theme::SURFACE, x <= now_x ? 45 : 18)
                                  : theme::mix(theme::TEXT_MUTED, theme::SURFACE, 14));
    const lv_area_t r = { a.x1 + x, up ? y : hy, a.x1 + x + COL - 1, up ? hy : y };
    lv_draw_rect(layer, &rd, &r);
  }
  lv_draw_line_dsc_t ld;
  lv_draw_line_dsc_init(&ld);
  ld.width = 2;
  ld.round_start = ld.round_end = true;
  static const int STEP = 5;
  for (int x = 0; x + STEP < W; x += STEP) {
    const int y0 = yAt(x), y1 = yAt(x + STEP);
    ld.color = lv_color_hex(y0 + y1 < 2 * hy ? theme::ACCENT : theme::mix(theme::TEXT_MUTED, theme::SURFACE, 55));
    ld.p1.x = a.x1 + x; ld.p1.y = y0; ld.p2.x = a.x1 + x + STEP; ld.p2.y = y1;
    lv_draw_line(layer, &ld);
  }
  rd.bg_color = lv_color_hex(theme::TEXT_MUTED);
  const lv_area_t line = { a.x1, hy, a.x2, hy };
  lv_draw_rect(layer, &rd, &line);
  lv_draw_label_dsc_t td;
  lv_draw_label_dsc_init(&td);
  td.font = THEME_FONT_SMALL;
  td.color = lv_color_hex(theme::TEXT_MUTED);
  td.align = LV_TEXT_ALIGN_CENTER;
  static const char* const HOURS[] = { "6", nullptr, "18" };   // the day's length stands at 12
  for (int k = 0; k < 3; k++) {
    const int x = a.x1 + (k + 1) * W / 4;
    const lv_area_t tick = { x, hy - 2, x, hy + 2 };
    lv_draw_rect(layer, &rd, &tick);
    if (!HOURS[k]) continue;
    td.text = HOURS[k];
    const lv_area_t la = { x - 15, a.y2 - lh + 1, x + 15, a.y2 };
    lv_draw_label(layer, &td, &la);
  }
  if (s_sun_now < 0) return;
  const int sx = a.x1 + (now_x < 7 ? 7 : now_x > W - 8 ? W - 8 : now_x), sy = yAt(now_x < W ? now_x : W - 1);
  const bool up = sy < hy;
  rd.radius = LV_RADIUS_CIRCLE;
  rd.bg_color = lv_color_hex(theme::SURFACE);   // clear of the line
  const lv_area_t halo = { sx - 8, sy - 8, sx + 8, sy + 8 };
  lv_draw_rect(layer, &rd, &halo);
  rd.bg_color = lv_color_hex(up ? theme::ACCENT : theme::TEXT_MUTED);
  const lv_area_t sun = { sx - 6, sy - 6, sx + 6, sy + 6 };
  lv_draw_rect(layer, &rd, &sun);
}

static uint32_t swElapsed() { return s_sw_accum + (s_sw_running ? millis() - s_sw_start : 0); }

// In the big clock's digits: minutes and seconds, from an hour on hours and
// minutes with the seconds small. `tenths`: small ones under an hour.
static void setBig(lv_obj_t* o, uint32_t t, int tenths) {
  char hm[8], sec[4] = "";
  const unsigned h = (unsigned)LV_MIN(t / 3600, 99), m = (unsigned)(t / 60 % 60), s = (unsigned)(t % 60);
  if (h) { snprintf(hm, sizeof(hm), "%u:%02u", h, m); snprintf(sec, sizeof(sec), "%02u", s); }
  else { snprintf(hm, sizeof(hm), "%02u:%02u", m, s); if (tenths >= 0) snprintf(sec, sizeof(sec), "%d", tenths % 10); }
  bigclock::set(o, hm, sec);
}

// A number wheel, 0..n-1 in a loop with the middle row selected: an infinite
// lv_roller's look and touch, drawn by hand. lv_roller measures its whole
// option text (repeated three times) on every style change, layout pass and
// frame: some 40 of the ~100 ms this screen took to open went on that.
struct Wheel {
  uint8_t n;
  int32_t pos;     // the selected row, in 1/256 rows: dragging moves it between rows
  int32_t vel;     // the finger's recent speed, px per input read (smoothed)
  int32_t drag;    // px the finger has moved since it went down
  int32_t to;      // the row it rolls to
  uint8_t base;    // shown as value + base (a day or month from 1)
  bool big;        // the selected number as large as the clocks'
};
static const int32_t WHEEL_LINE = 4;   // between rows
static char s_nums[60][3];             // "00".."59"

static Wheel* wheelOf(lv_obj_t* o) { return (Wheel*)lv_obj_get_user_data(o); }
static const lv_font_t* wheelFont(const Wheel* w) { return w->big ? THEME_FONT_CLOCK : THEME_FONT_LARGE; }
static int32_t wheelBand(const Wheel* w) { return (lv_font_get_line_height(THEME_FONT_TITLE) + lv_font_get_line_height(wheelFont(w))) / 2 + WHEEL_LINE; }
static int32_t wheelPitch(const Wheel* w) { return w->big ? wheelBand(w) : lv_font_get_line_height(THEME_FONT_TITLE) + WHEEL_LINE; }
static int wheelValue(lv_obj_t* o) {
  const Wheel* w = wheelOf(o);
  int32_t r = (w->pos + 128) >> 8;
  return (int)(((r % w->n) + w->n) % w->n);
}

static void wheelAnim(void* o, int32_t v) {
  wheelOf((lv_obj_t*)o)->pos = v;
  lv_obj_invalidate((lv_obj_t*)o);
}
static void wheelAnimDone(lv_anim_t* a) {   // back to the first loop, so pos never grows
  Wheel* w = wheelOf((lv_obj_t*)a->var);
  w->pos = (int32_t)wheelValue((lv_obj_t*)a->var) << 8;
}
// Rolls to row `to` (whole rows from where it is now) and says so.
static void wheelGo(lv_obj_t* o, int32_t to) {
  Wheel* w = wheelOf(o);
  int32_t from = w->pos, end = to * 256;
  lv_anim_delete(o, wheelAnim);
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, o);
  lv_anim_set_exec_cb(&a, wheelAnim);
  lv_anim_set_values(&a, from, end);
  int32_t rows = LV_ABS(end - from) >> 8;
  lv_anim_set_duration(&a, LV_MIN(200 + rows * 20, 600));
  lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
  lv_anim_set_completed_cb(&a, wheelAnimDone);
  w->to = to;
  w->pos = end;   // the value is the target already: read by the event below
  lv_obj_send_event(o, LV_EVENT_VALUE_CHANGED, NULL);
  w->pos = from;
  lv_anim_start(&a);
}

// The next row, a key's step: from where it is going while it still rolls.
static void wheelStep(lv_obj_t* o, int dir) {
  const Wheel* w = wheelOf(o);
  wheelGo(o, (lv_anim_get(o, wheelAnim) ? w->to : (w->pos + 128) >> 8) + dir);
}

static void wheelDraw(lv_event_t* e) {
  lv_obj_t* o = lv_event_get_current_target_obj(e);
  const Wheel* w = wheelOf(o);
  lv_layer_t* layer = lv_event_get_layer(e);
  lv_area_t a;
  lv_obj_get_coords(o, &a);
  int32_t pitch = wheelPitch(w), mid = (a.y1 + a.y2 + 1) / 2;
  int32_t h_main = lv_font_get_line_height(THEME_FONT_TITLE), h_sel = lv_font_get_line_height(wheelFont(w));
  int32_t band_h = wheelBand(w);
  lv_area_t band = { a.x1, mid - band_h / 2, a.x2, mid - band_h / 2 + band_h - 1 };

  lv_draw_rect_dsc_t rd;
  lv_draw_rect_dsc_init(&rd);
  rd.bg_color = lv_color_hex(theme::SURFACE_2);
  lv_draw_rect(layer, &rd, &band);

  // Above the band, the band, below it: the band's rows in the larger font.
  const lv_area_t clips[3] = { { a.x1, a.y1, a.x2, band.y1 - 1 }, band, { a.x1, band.y2 + 1, a.x2, a.y2 } };
  const lv_area_t clip_ori = layer->_clip_area;
  int32_t base = w->pos >> 8, frac = w->pos & 255;
  int32_t span = lv_area_get_height(&a) / 2 / pitch + 2;
  for (int c = 0; c < 3; c++) {
    if (!lv_area_intersect(&layer->_clip_area, &clip_ori, &clips[c])) continue;
    bool sel = c == 1;
    lv_draw_label_dsc_t td;
    lv_draw_label_dsc_init(&td);
    td.font = sel ? wheelFont(w) : THEME_FONT_TITLE;
    td.color = lv_color_hex(sel ? theme::ACCENT : theme::TEXT_MUTED);
    td.align = LV_TEXT_ALIGN_CENTER;
    int32_t fh = sel ? h_sel : h_main;
    for (int32_t k = -span; k <= span; k++) {
      int32_t y = mid + (k * 256 - frac) * pitch / 256;   // the row's middle
      if (y + fh < layer->_clip_area.y1 || y - fh > layer->_clip_area.y2) continue;
      if (w->big && (y < a.y1 || y > a.y2)) continue;   // a sliver of the next one
      td.text = s_nums[(((base + k) % w->n) + w->n) % w->n + w->base];
      lv_area_t ta = { a.x1, y - fh / 2, a.x2, y - fh / 2 + fh - 1 };
      lv_draw_label(layer, &td, &ta);
    }
  }
  layer->_clip_area = clip_ori;
}

static void wheelEvent(lv_event_t* e) {
  lv_obj_t* o = lv_event_get_current_target_obj(e);
  Wheel* w = wheelOf(o);
  lv_indev_t* indev = lv_indev_active();
  switch (lv_event_get_code(e)) {
    case LV_EVENT_PRESSED:
      lv_anim_delete(o, wheelAnim);
      w->vel = w->drag = 0;
      break;
    case LV_EVENT_PRESSING: {
      lv_point_t v = { 0, 0 };
      if (indev) lv_indev_get_vect(indev, &v);
      w->vel = (w->vel + v.y) / 2;
      w->drag += LV_ABS(v.y);
      if (v.y) {
        w->pos -= v.y * 256 / wheelPitch(w);
        lv_obj_invalidate(o);
      }
      break;
    }
    case LV_EVENT_RELEASED:
    case LV_EVENT_PRESS_LOST: {
      int32_t pitch = wheelPitch(w), to;
      if (w->drag > 4) {   // a throw carries on for ~10 reads' worth (as lv_roller's), then the nearest row
        to = (w->pos - w->vel * 10 * 256 / pitch + 128) >> 8;
      } else {             // a tap: that row to the middle
        lv_point_t p = { 0, 0 };
        if (indev) lv_indev_get_point(indev, &p);
        lv_area_t a;
        lv_obj_get_coords(o, &a);
        int32_t dy = p.y - (a.y1 + a.y2 + 1) / 2;
        to = ((w->pos + 128) >> 8) + (dy + (dy < 0 ? -pitch / 2 : pitch / 2)) / pitch;
      }
      wheelGo(o, to);
      break;
    }
    case LV_EVENT_KEY: {   // KeyNav.h; sideways is on to the next wheel
      const uint32_t k = lv_event_get_key(e);
      if (k != LV_KEY_UP && k != LV_KEY_DOWN) break;
      wheelStep(o, k == LV_KEY_DOWN ? 1 : -1);
      keyTaken();
      break;
    }
    case LV_EVENT_DELETE:
      lv_anim_delete(o, wheelAnim);
      lv_free(w);
      break;
    default: break;
  }
}

// `base`: the rows read base..base+n-1 (n + base at most 60); the value is still 0..n-1.
// `h`: its height, for one in large numbers.
static lv_obj_t* wheel(lv_obj_t* parent, uint8_t n, int sel, lv_event_cb_t cb, uintptr_t which, uint8_t base = 0, int32_t h = 0) {
  if (!s_nums[0][0]) for (int i = 0; i < 60; i++) snprintf(s_nums[i], sizeof(s_nums[i]), "%02d", i);
  Wheel* w = (Wheel*)lv_malloc(sizeof(Wheel));
  LV_ASSERT_MALLOC(w);   // as LVGL's own widgets (LV_USE_ASSERT_MALLOC)
  *w = { n, (int32_t)(sel % n) * 256, 0, 0, 0, base, h != 0 };
  lv_obj_t* o = lv_obj_create(parent);
  styleSurface(o, theme::SURFACE);
  lv_obj_set_style_radius(o, theme::RADIUS, 0);
  lv_obj_set_scrollable(o, false); lv_obj_set_scroll_chain(o, false);
  lv_obj_set_user_flag(o, FLAG_KEYS, true);
  if (h) lv_obj_set_size(o, 84, h);
  else lv_obj_set_size(o, 60, keysUi() ? 72 : 84);   // three rows; leaves room for the button below
  lv_obj_set_user_data(o, w);
  lv_obj_add_event_cb(o, wheelDraw, LV_EVENT_DRAW_MAIN, NULL);
  lv_obj_add_event_cb(o, wheelEvent, LV_EVENT_ALL, NULL);
  lv_obj_add_event_cb(o, cb, LV_EVENT_VALUE_CHANGED, (void*)which);
  return o;
}

static lv_obj_t* colon(lv_obj_t* parent) { return label(parent, ":", THEME_FONT_LARGE, theme::TEXT_MUTED); }

}  // namespace clockview

static void onOpenClock(lv_event_t* e)   { (void)e; s_ui->showClock(); }
static void onSunStep(lv_event_t* e) { s_ui->sunStep((int)(intptr_t)lv_event_get_user_data(e)); }
static void onClockTab(lv_event_t* e) {
  int idx = (int)lv_buttonmatrix_get_selected_button((lv_obj_t*)lv_event_get_target(e));
#if FEAT_KID_MODE
  if (s_ui->kidModeActive()) idx += clockview::TAB_STOPWATCH;
#endif
  s_ui->clockTab(idx);
}
static void onClockAct(lv_event_t* e)    { s_ui->clockAction((uint8_t)(uintptr_t)lv_event_get_user_data(e)); }
static void onRingDismiss(lv_event_t* e) { (void)e; s_ui->dismissRing(); }

// Alarm: hour / minute wheels, on switch, repeat. Saved on every change.
static void onAlarmWheel(lv_event_t* e) {
  s_ui->setAlarm((int)(uintptr_t)lv_event_get_user_data(e), clockview::wheelValue((lv_obj_t*)lv_event_get_target(e)));
}
static void onAlarmSwitch(lv_event_t* e) {
  s_ui->setAlarm(2, lv_obj_has_state((lv_obj_t*)lv_event_get_target(e), LV_STATE_CHECKED) ? 1 : 0);
}
static void onAlarmRepeat(lv_event_t* e) {
  s_ui->setAlarm(3, choiceSelected((lv_obj_t*)lv_event_get_target(e)));
}
// The alarms by their times. segmented()'s copy of the texts is the matrix's
// own, and a time is always as long as the "00:00" it was made with.
static void alarmPickTimes(lv_obj_t* m, const NodePrefs* p) {
  for (int i = 0; i < NodePrefs::ALARM_COUNT; i++)
    snprintf((char*)lv_buttonmatrix_get_button_text(m, i), 6, "%02u:%02u", (unsigned)(p->alarms[i].hour % 24), (unsigned)(p->alarms[i].min % 60));
  lv_obj_invalidate(m);
}
// One that is off, dimmer.
static void onAlarmPickDraw(lv_event_t* e) {
  lv_draw_task_t* t = lv_event_get_draw_task(e);
  const lv_draw_dsc_base_t* b = (const lv_draw_dsc_base_t*)lv_draw_task_get_draw_dsc(t);
  if (!b || b->part != LV_PART_ITEMS || b->id1 >= NodePrefs::ALARM_COUNT || b->id1 == clockview::s_alarm) return;
  lv_draw_label_dsc_t* l = lv_draw_task_get_label_dsc(t);
  if (l && !the_mesh.getNodePrefs()->alarms[b->id1].on) l->color = lv_color_hex(theme::TEXT_MUTED);
}
static void onAlarmPick(lv_event_t* e) { s_ui->pickAlarm((int)lv_buttonmatrix_get_selected_button((lv_obj_t*)lv_event_get_target(e))); }
static void onSnoozePick(lv_event_t* e) { s_ui->setAlarm(4, choiceSelected((lv_obj_t*)lv_event_get_target(e))); }
static void onSnoozeStop(lv_event_t* e) { (void)e; s_ui->stopSnooze(); }
static void onRingSnooze(lv_event_t* e) { (void)e; s_ui->snoozeRing(); }
static void onTimerWheel(lv_event_t* e) {
  int v = clockview::wheelValue((lv_obj_t*)lv_event_get_target(e));
  switch ((uintptr_t)lv_event_get_user_data(e)) {
    case 0: clockview::s_timer_h = (uint8_t)v; break;
    case 1: clockview::s_timer_m = (uint8_t)v; break;
    default: clockview::s_timer_s = (uint8_t)v; break;
  }
}

void UITask::showClock() {
  _screen = SCR_CLOCK;
  buildClock();
}

void UITask::clockTab(int tab) {
#if FEAT_KID_MODE
  if (kidModeActive() && tab < clockview::TAB_STOPWATCH) return;
#endif
  if (tab < 0 || tab >= clockview::TAB_COUNT) return;
  clockview::s_tab = (uint8_t)tab;
  clockview::s_sun_off = 0;
  buildClock();
}

void UITask::buildClock() {
  using namespace clockview;
#if FEAT_KID_MODE
  const bool kid = kidModeActive();
  if (kid && s_tab < TAB_STOPWATCH) s_tab = TAB_STOPWATCH;
#endif
  lv_obj_t* body = newScreen(TR("Clock"), true);
  lv_obj_set_style_pad_row(body, 6, 0);
  lv_obj_set_scrollable(body, false);
  s_big = s_left = s_go_lbl = s_alarm_sw = s_alarm_pick = s_cal = s_sky = nullptr;

  // Tabs
#if FEAT_KID_MODE
  static const char* TABS_KID[] = { TRN("Stopwatch"), TRN("Calendar"), TRN("Daylight"), "" };
  static const char* TABS[TAB_COUNT + 1] = { TRN("Alarm"), TRN("Timer"), TRN("Stopwatch"), TRN("Calendar"), TRN("Daylight"), "" };
  const char** tmap = kid ? TABS_KID : TABS;
  const int tcnt = kid ? (TAB_COUNT - TAB_STOPWATCH) : TAB_COUNT;
  lv_obj_t* tabs = pageTabs(body, tmap, kid ? (s_tab - TAB_STOPWATCH) : s_tab, onClockTab);
  for (int i = 0; i < tcnt && !keysUi(); i++) {   // five in the width: each as wide as its word
    lv_point_t sz;
    lv_text_get_size(&sz, i18n::tr(tmap[i]), THEME_FONT_SMALL, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    lv_buttonmatrix_set_button_width(tabs, i, 1 + (sz.x + 12) / 10);
  }
#else
  static const char* TABS[TAB_COUNT + 1] = { TRN("Alarm"), TRN("Timer"), TRN("Stopwatch"), TRN("Calendar"), TRN("Daylight"), "" };
  lv_obj_t* tabs = pageTabs(body, TABS, s_tab, onClockTab);
  for (int i = 0; i < TAB_COUNT && !keysUi(); i++) {   // five in the width: each as wide as its word
    lv_point_t sz;
    lv_text_get_size(&sz, i18n::tr(TABS[i]), THEME_FONT_SMALL, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    lv_buttonmatrix_set_button_width(tabs, i, 1 + (sz.x + 12) / 10);
  }
#endif

  if (s_tab == TAB_ALARM) {
    const NodePrefs::Alarm& a = _prefs->alarms[s_alarm];
    static const char* PICKS[NodePrefs::ALARM_COUNT + 1] = { "00:00", "00:00", "00:00", "" };
    lv_obj_set_style_pad_row(body, 4, 0);   // four rows, just in
    s_alarm_pick = segmented(body, PICKS, s_alarm, LV_PCT(100), 28);
    alarmPickTimes(s_alarm_pick, _prefs);
    lv_obj_add_event_cb(s_alarm_pick, onAlarmPick, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(s_alarm_pick, onAlarmPickDraw, LV_EVENT_DRAW_TASK_ADDED, NULL);
    lv_obj_set_send_draw_task_events(s_alarm_pick, true);
    char repeat[96], mins[64];
    int o = 0;
    const uint8_t now = NodePrefs::alarmRepeatIdxForMask(a.days);
    s_alarm_days = a.days;
    const uint8_t n = NodePrefs::ALARM_REPEAT_COUNT + (now == NodePrefs::ALARM_REPEAT_OTHER);   // "Some days" only when it is so
    for (uint8_t i = 0; i < n; i++)
      o += textfit::fmt(repeat + o, sizeof(repeat) - o, "%s%s", i ? "\n" : "", i18n::tr(NodePrefs::alarmRepeatLabel(i)));
    o = 0;
    for (uint8_t i = 0; i < NodePrefs::ALARM_SNOOZE_COUNT; i++) {
      const int m = NodePrefs::alarmSnoozeMins(i);
      if (i) o += textfit::fmt(mins + o, sizeof(mins) - o, "\n");
      if (m) o += textfit::fmt(mins + o, sizeof(mins) - o, TR("%u min"), (unsigned)m);
      else   o += textfit::fmt(mins + o, sizeof(mins) - o, "%s", TR("Off"));
    }
    s_snoozed = _core->clock.snoozed();
    const bool set = rtc_clock.getCurrentTime() > 1000000000UL;
    lv_obj_t* r = centerRow(body);
    const int32_t wheel_h = keysUi() ? 86 : 0;
    wheel(r, 24, a.hour % 24, onAlarmWheel, 0, 0, wheel_h);
    colon(r);
    wheel(r, 60, a.min % 60, onAlarmWheel, 1, 0, wheel_h);
    if (keysUi()) {   // the rest as any settings', under the time
      lv_obj_set_scrollable(body, true);
      lv_obj_t* g = group(body, nullptr);
      if (s_snoozed) {
        s_big = actionRow(g, "", onSnoozeStop, nullptr, theme::ACCENT);
        refreshClock();
      }
      s_alarm_sw = switchRow(g, TR("Alarm on"), nullptr, nullptr);
      if (a.on) lv_obj_add_state(s_alarm_sw, LV_STATE_CHECKED);
      lv_obj_add_event_cb(s_alarm_sw, onAlarmSwitch, LV_EVENT_VALUE_CHANGED, NULL);
      choiceRow(g, TR("Repeat"), nullptr, repeat, now, onAlarmRepeat);
      choiceRow(g, TR("Snooze"), nullptr, mins, _prefs->alarm_snooze_idx, onSnoozePick);
      if (!set) noteLabel(body, TR("The clock isn't set: alarms wait for a time sync."));
      return;
    }
    lv_obj_t* col = lv_obj_create(r);
    styleSurface(col, theme::BG);
    lv_obj_set_scrollable(col, false);
    lv_obj_set_size(col, 120, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(col, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(col, 4, 0);
    lv_obj_set_style_pad_left(col, 8, 0);
    lv_obj_t* on = flexBox(col, LV_FLEX_FLOW_ROW);   // the switch and its label: one line
    lv_obj_set_flex_align(on, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(on, 8, 0);
    lv_obj_set_style_pad_bottom(on, 4, 0);
    lv_obj_t* sw = s_alarm_sw = switchCreate(on, a.on, nullptr, nullptr);
    label(on, TR("Alarm on"), THEME_FONT_SMALL, theme::TEXT_MUTED);
    lv_obj_add_event_cb(sw, onAlarmSwitch, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_t* dd = choiceCreate(col, repeat, now, TR("Repeat"));
    lv_obj_set_width(dd, 112);
    lv_obj_add_event_cb(dd, onAlarmRepeat, LV_EVENT_VALUE_CHANGED, NULL);
    // Below: one put off and the way to give it up, or what Snooze is set to.
    if (!set) {
      label(body, TR("The clock isn't set: alarms wait for a time sync."), THEME_FONT_SMALL, theme::TEXT_MUTED);
      return;
    }
    lv_obj_t* foot = centerRow(body);
    if (s_snoozed) {
      s_big = label(foot, "", THEME_FONT_BODY, theme::ACCENT);
      lv_obj_t* stop = lv_button_create(foot);
      lv_obj_set_size(stop, LV_SIZE_CONTENT, 28);
      lv_obj_set_style_shadow_width(stop, 0, 0);
      lv_obj_set_style_radius(stop, theme::RADIUS, 0);
      lv_obj_set_style_bg_color(stop, lv_color_hex(theme::SURFACE_2), 0);
      lv_obj_add_event_cb(stop, onSnoozeStop, LV_EVENT_CLICKED, NULL);
      lv_obj_center(label(stop, TR("Stop"), THEME_FONT_BODY, theme::TEXT));
      refreshClock();
    } else {
      label(foot, TR("Snooze"), THEME_FONT_BODY, theme::TEXT);
      lv_obj_t* pick = choiceCreate(foot, mins, _prefs->alarm_snooze_idx, TR("Snooze"));
      lv_obj_set_style_pad_ver(pick, 4, 0);
      lv_obj_add_event_cb(pick, onSnoozePick, LV_EVENT_VALUE_CHANGED, NULL);
    }
    return;
  }

  if (s_tab == TAB_CALENDAR) {
    struct tm t;
    bool synced = localTime(_prefs, t);
    if (!synced) {
      label(body, TR("The clock isn't set yet: no date to show."), THEME_FONT_BODY, theme::TEXT_MUTED);
      return;
    }
    static const char* const LONG_MONTHS[] = { TRN("January"), TRN("February"), TRN("March"), TRN("April"), TRN("May"), TRN("June"), TRN("July"),
                                               TRN("August"), TRN("September"), TRN("October"), TRN("November"), TRN("December") };
    char title[24];   // the month on the header's right: the grid gets the height
    textfit::fmt(title, sizeof(title), "%s %d", i18n::tr(LONG_MONTHS[t.tm_mon]), t.tm_year + 1900);
    if (_header) lv_obj_align(label(_header, title, THEME_FONT_TITLE, theme::TEXT_MUTED), LV_ALIGN_RIGHT_MID, -theme::PAD, 0);
    s_cal_tm = t;
    s_cal_marks = _core->clock.alarmDays(t);
    s_cal = lv_obj_create(body);
    lv_obj_remove_style_all(s_cal);
    lv_obj_set_clickable(s_cal, false);
    fillWidth(s_cal);
    lv_obj_set_flex_grow(s_cal, 1);
    lv_obj_add_event_cb(s_cal, onCalendarDraw, LV_EVENT_DRAW_MAIN_END, NULL);
    return;
  }

  if (s_tab == TAB_SUN) { buildSun(body); return; }

  // The time has all the height there is, what to do with it stands under it.
  lv_obj_t* r = centerRow(body);
  lv_obj_set_flex_grow(r, 1);
  s_shown_running = s_tab == TAB_TIMER && _core->clock.isTimerRunning();
  if (s_tab == TAB_TIMER && !s_shown_running) {
    wheel(r, 24, s_timer_h, onTimerWheel, 0, 0, LV_PCT(100));
    colon(r);
    wheel(r, 60, s_timer_m, onTimerWheel, 1, 0, LV_PCT(100));
    colon(r);
    wheel(r, 60, s_timer_s, onTimerWheel, 2, 0, LV_PCT(100));
  } else s_big = bigclock::create(r);
  if (s_shown_running) {   // how much of it is left
    s_left = lv_bar_create(body);
    lv_obj_set_size(s_left, LV_PCT(100), 6);
    lv_bar_set_range(s_left, 0, 1000);
    lv_obj_set_style_bg_color(s_left, lv_color_hex(theme::SURFACE_2), 0);
    lv_obj_set_style_bg_opa(s_left, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(s_left, lv_color_hex(theme::ACCENT), LV_PART_INDICATOR);
  }

  lv_obj_t* acts = centerRow(body);
  auto button = [&](uint8_t act) {
    lv_obj_t* b = lv_button_create(acts);
    lv_obj_set_height(b, keysUi() ? 34 : 40);
    lv_obj_set_flex_grow(b, 1);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_radius(b, theme::RADIUS, 0);
    lv_obj_add_event_cb(b, onClockAct, LV_EVENT_CLICKED, (void*)(uintptr_t)act);
    return b;
  };
  lv_obj_t* go = button(ACT_START_STOP);
  s_go_lbl = label(go, "", THEME_FONT_BODY, theme::TEXT);
  lv_obj_center(s_go_lbl);
  stylePrimary(go);
  if (s_tab == TAB_STOPWATCH) {
    lv_obj_t* rs = button(ACT_RESET);
    lv_obj_set_style_bg_color(rs, lv_color_hex(theme::SURFACE), 0);
    lv_obj_center(label(rs, i18n::Join(LV_SYMBOL_REFRESH " ", TR("Reset")), THEME_FONT_BODY, theme::TEXT));
  }
  refreshClock();
}

// Daylight: the day on the header's right, the sky with an arrow either side
// (a day back, a day on; a tap between them: today), then the times.
void UITask::buildSun(lv_obj_t* body) {
  using namespace clockview;
  struct tm day, t;
  s_sun_state = _core->sunDay(s_sun_off, s_sun, day);
  s_sun_now = -1;
  if (localTime(_prefs, t)) {
    s_sun_mday = t.tm_mday;
    if (!s_sun_off) s_sun_now = nowMin(t);
  }
  if (s_sun_state != UiCore::SUN_OK) {
    label(body, s_sun_state == UiCore::SUN_NO_TIME ? TR("The clock isn't set yet: no date to show.")
                                                   : TR("Position unknown: turn the GPS on, or set a fixed position in GPS > Options."),
          THEME_FONT_BODY, theme::TEXT_MUTED);
    lv_obj_t* l = lv_obj_get_child(body, -1);
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_width(l, LV_PCT(100));
    return;
  }
  sunmath::Day before;
  struct tm yday;
  _core->sunDay(s_sun_off - 1, before, yday);

  lv_obj_t* card = lv_obj_create(body);
  styleSurface(card, theme::SURFACE);
  lv_obj_set_scrollable(card, false);
  fillWidth(card);
  lv_obj_set_flex_grow(card, 1);
  lv_obj_set_style_radius(card, theme::RADIUS, 0);
  lv_obj_set_style_pad_all(card, 6, 0);
  if (!keysUi()) for (int dir = -1; dir <= 1; dir += 2) {
    lv_obj_t* b = lv_button_create(card);
    lv_obj_set_size(b, 44, 30);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_radius(b, theme::RADIUS_SM, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(theme::SURFACE_2), 0);
    lv_obj_align(b, dir < 0 ? LV_ALIGN_TOP_LEFT : LV_ALIGN_TOP_RIGHT, 0, 0);
    lv_obj_add_event_cb(b, onSunStep, LV_EVENT_CLICKED, (void*)(intptr_t)dir);
    lv_obj_center(label(b, dir < 0 ? LV_SYMBOL_LEFT : LV_SYMBOL_RIGHT, THEME_FONT_BODY, theme::TEXT));
  }
  char b[64], len[16];
  snprintf(b, sizeof(b), "%s %d %s", calmath::wdayAbbr(day.tm_wday), day.tm_mday, calmath::monthAbbr(day.tm_mon));
  if (_header) {   // as the calendar's month
    lv_obj_t* l = label(_header, b, THEME_FONT_TITLE, s_sun_off ? theme::ACCENT : theme::TEXT_MUTED);
    lv_obj_align(l, LV_ALIGN_RIGHT_MID, -theme::PAD, 0);
    lv_obj_set_clickable(l, true);
    lv_obj_add_event_cb(l, onSunStep, LV_EVENT_CLICKED, (void*)(intptr_t)0);
  }
  if (s_sun.kind == sunmath::Day::NORMAL) {
    const int m = s_sun.length();
    textfit::fmt(len, sizeof(len), TR("%dh%02dm"), m / 60, m % 60);
    textfit::fmt(b, sizeof(b), TR("%s (%+d min)"), len, m - before.length());
  } else textfit::copy(b, sizeof(b), s_sun.kind == sunmath::Day::ALWAYS_UP ? TR("The sun doesn't set") : TR("The sun doesn't rise"));
  lv_obj_align(label(card, b, THEME_FONT_SMALL, theme::TEXT), LV_ALIGN_BOTTOM_MID, 0, 0);

  s_sky = lv_obj_create(card);
  lv_obj_remove_style_all(s_sky);
  lv_obj_set_size(s_sky, LV_PCT(100), LV_PCT(100));
  if (keysUi()) {   // the day before and after with the arrows, OK pressed on it
    lv_obj_set_clickable(s_sky, true);
    lv_obj_set_user_flag(s_sky, FLAG_KEYS, true);
    lv_obj_add_event_cb(s_sky, [](lv_event_t* e) {
      const uint32_t k = *(uint32_t*)lv_event_get_param(e);
      if (k != LV_KEY_LEFT && k != LV_KEY_RIGHT) return;
      keyTaken();
      s_ui->sunStep(k == LV_KEY_LEFT ? -1 : 1);
    }, LV_EVENT_KEY, NULL);
  } else lv_obj_add_event_cb(s_sky, onSunStep, LV_EVENT_CLICKED, (void*)(intptr_t)0);
  lv_obj_add_event_cb(s_sky, onSkyDraw, LV_EVENT_DRAW_MAIN_END, NULL);
  lv_obj_move_to_index(s_sky, 0);   // under the arrows

  lv_obj_t* nums = numbersCard(body);
  const bool h12 = _prefs && _prefs->clock_12h, n = s_sun.kind == sunmath::Day::NORMAL;
  auto cell = [&](const char* name, bool there, float at, uint32_t col) {
    char v[12] = "--";
    if (there) sunmath::clock(v, sizeof(v), at, h12);
    numberCell(nums, name, v, col);
  };
  cell(TR("First light"), s_sun.twilight, s_sun.dawn, theme::TEXT);
  cell(TR("Sunrise"), n, s_sun.rise, theme::VALUE);
  cell(TR("Sunset"), n, s_sun.set, theme::VALUE);
  cell(TR("Last light"), s_sun.twilight, s_sun.dusk, theme::TEXT);
}

void UITask::sunStep(int dir) {
  using namespace clockview;
  if (!dir && !s_sun_off) return;
  s_sun_off = dir ? s_sun_off + dir : 0;
  if (s_sun_off > 366) s_sun_off = 366;
  if (s_sun_off < -366) s_sun_off = -366;
  buildClock();
}

void UITask::showSun() {
  _screen = SCR_CLOCK;
  clockTab(clockview::TAB_SUN);
}

// From loop() while SCR_CLOCK is shown: the running readouts.
void UITask::refreshClock() {
  using namespace clockview;
  if (s_tab == TAB_ALARM) {
    if (_core->clock.snoozed() != s_snoozed) { buildClock(); return; }
    if (s_snoozed && s_big) {
      char b[40];
      textfit::fmt(b, sizeof(b), TR("Rings again in %d min"), _core->clock.snoozeLeftMins());
      setText(s_big, b);
    }
    return;
  }
  if (s_tab == TAB_CALENDAR) {   // past midnight, or the alarm changed: a new day to box or mark
    struct tm t;
    if (s_cal && localTime(_prefs, t)
        && (t.tm_mday != s_cal_tm.tm_mday || t.tm_mon != s_cal_tm.tm_mon
            || _core->clock.alarmDays(t) != s_cal_marks))
      buildClock();
    return;
  }
  if (s_tab == TAB_SUN) {   // the sun moves on; another day; the clock or a position at last
    struct tm t, day;
    if (s_sun_state != UiCore::SUN_OK) {
      sunmath::Day d;
      if (_core->sunDay(s_sun_off, d, day) != s_sun_state) buildClock();
    } else if (localTime(_prefs, t)) {
      if (t.tm_mday != s_sun_mday) { buildClock(); return; }
      if (s_sky && !s_sun_off && nowMin(t) != s_sun_now) { s_sun_now = nowMin(t); lv_obj_invalidate(s_sky); }
    }
    return;
  }
  if (s_tab == TAB_TIMER) {
    bool running = _core->clock.isTimerRunning();
    if (running != s_shown_running) { buildClock(); return; }   // started elsewhere / just fired
    if (s_big) {
      const uint32_t left = _core->clock.timerRemainingMs(), all = _core->clock.timerTotalMs();
      setBig(s_big, (left + 999) / 1000, -1);   // rounded up: 00:01 until it rings
      if (s_left && all) lv_bar_set_value(s_left, (int32_t)((uint64_t)left * 1000 / all), LV_ANIM_OFF);
    }
    if (s_go_lbl) setText(s_go_lbl, running ? i18n::Join(LV_SYMBOL_STOP "  ", TR("Stop")) : i18n::Join(LV_SYMBOL_PLAY "  ", TR("Start")));
  } else if (s_tab == TAB_STOPWATCH) {
    if (s_big) {
      const uint32_t ms = swElapsed();
      setBig(s_big, ms / 1000, (int)(ms / 100 % 10));
    }
    if (s_go_lbl) setText(s_go_lbl, s_sw_running ? i18n::Join(LV_SYMBOL_PAUSE "  ", TR("Stop")) : i18n::Join(LV_SYMBOL_PLAY "  ", TR("Start")));
  }
}

void UITask::clockAction(uint8_t act) {
  using namespace clockview;
  if (s_tab == TAB_TIMER) {
#if FEAT_KID_MODE
    if (kidModeActive()) return;
#endif
    if (_core->clock.isTimerRunning()) _core->clock.stopTimer();
    else {
      uint32_t ms = ((uint32_t)s_timer_h * 3600 + s_timer_m * 60 + s_timer_s) * 1000UL;
      if (ms == 0) { showToast(TR("Set a time first")); return; }
      _core->clock.startTimer(ms);
    }
    buildClock();
  } else if (s_tab == TAB_STOPWATCH) {
    if (act == ACT_RESET) { s_sw_accum = 0; s_sw_start = millis(); }
    else if (s_sw_running) { s_sw_accum += millis() - s_sw_start; s_sw_running = false; }
    else { s_sw_start = millis(); s_sw_running = true; }
    refreshClock();
  }
}

void UITask::pickAlarm(int i) {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  if (i < 0 || i >= NodePrefs::ALARM_COUNT) return;
  clockview::s_alarm = (uint8_t)i;
  buildClock();
}
void UITask::stopSnooze() {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  _core->clock.cancelSnooze();
  showToast(TR("Alarm stopped"));
  buildClock();
}

// which: 0 hour, 1 minute, 2 on/off, 3 repeat preset, of the alarm shown; 4 Snooze.
void UITask::setAlarm(int which, int v) {
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  if (!_prefs) return;
  NodePrefs::Alarm& a = _prefs->alarms[clockview::s_alarm];
  switch (which) {
    case 0: a.hour = (uint8_t)v; a.on = 1; break;   // setting a time arms it
    case 1: a.min = (uint8_t)v;  a.on = 1; break;
    case 2: a.on = (uint8_t)v; break;
    case 3:
      a.days = v == NodePrefs::ALARM_REPEAT_OTHER ? clockview::s_alarm_days : NodePrefs::alarmRepeatMaskForIdx((uint8_t)v);
      break;
    case 4: _prefs->alarm_snooze_idx = (uint8_t)v; prefsSave(); return;
  }
  _core->clock.onAlarmChanged();
  prefsSave();
  if (which < 2 && clockview::s_alarm_sw) lv_obj_add_state(clockview::s_alarm_sw, LV_STATE_CHECKED);
  if (clockview::s_alarm_pick) alarmPickTimes(clockview::s_alarm_pick, _prefs);
}

// ── Ring card (any screen) ────────────────────────────────────────────────────

static lv_obj_t* ringButton(const char* text, int32_t w, int32_t h, lv_event_cb_t cb) {
  lv_obj_t* b = lv_button_create(clockview::s_ring);
  lv_obj_set_size(b, w, h);
  lv_obj_set_style_shadow_width(b, 0, 0);
  lv_obj_set_style_radius(b, theme::RADIUS, 0);
  lv_obj_set_style_bg_color(b, lv_color_hex(theme::SURFACE_2), 0);
  lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
  lv_obj_center(label(b, text, THEME_FONT_LARGE, theme::TEXT));
  return b;
}

void UITask::showRing(const char* text) {
  using namespace clockview;
  wake();
  if (s_ring) lv_obj_delete(s_ring);   // built anew: the language and the accent as they are now
  s_ring = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(s_ring);
  lv_obj_set_size(s_ring, LV_PCT(100), LV_PCT(100));
  lv_obj_set_style_bg_color(s_ring, lv_color_hex(theme::BG), 0);
  lv_obj_set_style_bg_opa(s_ring, LV_OPA_COVER, 0);
  lv_obj_set_clickable(s_ring, true);
  lv_obj_set_flex_flow(s_ring, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(s_ring, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(s_ring, 14, 0);
  const bool sos = _core->clock.isSosRinging();
  label(s_ring, sos ? LV_SYMBOL_WARNING : LV_SYMBOL_BELL, THEME_FONT_LARGE, sos ? theme::FAIL : theme::ACCENT);
  s_ring_lbl = label(s_ring, "", THEME_FONT_LARGE, theme::TEXT);
  // Snooze, the larger, first: it's what a hand half asleep should find.
  const bool snooze = _core->clock.canSnooze();
  if (snooze) {
    char t[32];
    textfit::fmt(t, sizeof(t), TR("Snooze %d min"), (int)_core->clock.snoozeMins());
    stylePrimary(ringButton(t, 240, 64, onRingSnooze));
  }
  lv_obj_t* b = ringButton(snooze ? TR("Stop") : TR("Dismiss"), snooze ? 240 : 200, snooze ? 44 : 56, onRingDismiss);
  if (!snooze) stylePrimary(b);
  lv_label_set_text(s_ring_lbl, text);
  lv_obj_set_hidden(s_ring, false);
  lv_obj_move_foreground(s_ring);   // over the lock screen too
}

void UITask::dismissRing() {
  stopMelody();
  _core->clock.dismissRing();
  hideRing();
}

void UITask::snoozeRing() {
  stopMelody();
  _core->clock.snooze();
  hideRing();
  char t[32];
  textfit::fmt(t, sizeof(t), TR("Snoozed: %d min"), (int)_core->clock.snoozeMins());
  showToast(t);
}
// A physical button while something rings.
void UITask::ringKey() {
  if (_core->clock.canSnooze()) snoozeRing(); else dismissRing();
}

void UITask::hideRing() {
  if (clockview::s_ring) lv_obj_set_hidden(clockview::s_ring, true);
  if (_screen == SCR_CLOCK) buildClock();   // e.g. the timer's Start again
}
