#pragma once
// Compass > Calibrate, on a board with a magnetometer (HAS_COMPASS): the ball
// of ui-core/CalBall.h in glass, lit from the upper left, a dot on it for every
// reading as the device is turned, the far side's showing through. A ring in
// the middle is the pen; an arrow at the rim says where the nearest part
// without dots lies when it is round the back. Beside it how much of it has
// dots, then how it went. It ends by itself (Compass::start(true)) and keeps a
// good fit.
//
// Single-TU fragment: included by ui-lvgl/UITask.cpp after GalleryScreen.h
// (px565(), dscInit()), before CompassScreen.h.

#include "../ui-core/CalBall.h"

namespace compasscal {

using magcal::Collector;
static const int BALL = 172;             // px across
static uint16_t* s_px = nullptr;         // its picture, in PSRAM, kept once made (as s_round)
static lv_image_dsc_t s_dsc;
static lv_obj_t* s_img = nullptr;        // up while the page is
static lv_obj_t *s_pct = nullptr, *s_bar = nullptr, *s_note = nullptr;
static uint8_t s_cells[Collector::CELLS];
static calball::View s_view;             // how the ball lies, kept for the result
static bool s_done = false;              // the result is what's shown

// What doesn't change as it turns, worked out once: each pixel's height
// towards you and how lit it is, and the colours by that. The turning itself is
// then a few multiplications a pixel.
static const int LIT = 64;
struct Pixel { uint8_t z, lit, cover; };            // cover: 255 inside, less on the rim, 0 outside
static Pixel* s_round = nullptr;
enum { GLASS, BACK, FRONT, FACES };                 // the ball, a circle on its far side, on its near side
static uint16_t s_col[FACES][LIT];
static magcal::Vec* s_dot = nullptr;                // the readings as directions, kept for the result
static int s_dots = 0;
static const float MID = (BALL - 1) / 2.0f, RIM = MID - 1;

static uint16_t blend(uint32_t v, float k, float a, uint32_t under) {   // `v` lit by k, over `under` by a
  auto one = [&](int sh) {
    float x = ((v >> sh) & 0xFF) * k;
    if (x > 255) x = 255;
    return (uint32_t)(x * a + ((under >> sh) & 0xFF) * (1 - a));
  };
  return gallery::px565(one(16), one(8), one(0));
}
static float lit(int i) { return 0.35f + 0.75f * i / (LIT - 1); }

static bool prepare() {
  if (!s_px) s_px = psramBuf<uint16_t>(BALL * BALL);
  if (!s_dot) s_dot = psramBuf<magcal::Vec>(Collector::N);
  if (!s_round) {
    s_round = psramBuf<Pixel>(BALL * BALL);
    if (!s_round) return false;
    Pixel* q = s_round;
    for (int y = 0; y < BALL; y++)
      for (int x = 0; x < BALL; x++, q++) {
        const float nx = (x - MID) / RIM, ny = (MID - y) / RIM, r2 = nx * nx + ny * ny;
        const float cover = (1 - sqrtf(r2)) * RIM + 0.5f, nz = r2 < 1 ? sqrtf(1 - r2) : 0;
        float light = -0.40f * nx + 0.50f * ny + 0.77f * nz;
        light = light < 0 ? 0 : light > 1 ? 1 : light;
        *q = { (uint8_t)(nz * 255), (uint8_t)(light * (LIT - 1)), (uint8_t)(cover <= 0 ? 0 : cover >= 1 ? 255 : cover * 255) };
      }
  }
  const uint32_t line = theme::TEXT_MUTED;
  for (int i = 0; i < LIT; i++) {
    s_col[GLASS][i] = blend(theme::SURFACE_2, lit(i), 1, 0);
    s_col[BACK][i]  = blend(theme::mix(line, theme::SURFACE_2, 22), lit(i), 1, 0);
    s_col[FRONT][i] = blend(theme::mix(line, theme::SURFACE_2, 75), lit(i), 1, 0);
  }
  return s_px && s_dot;
}

// The ball as it lies now: glass, with the three circles of the device's own
// axes and the readings on it, the far side's showing through.
#if !defined(__clang__)
__attribute__((optimize("O2")))
#endif
static void draw(uint16_t* px, const calball::View& s, const uint8_t* cells, bool live) {
  using namespace calball;
  const Pixel* q = s_round;
  const uint16_t page = blend(theme::BG, 1, 1, 0);
  const float step = 1 / RIM, W = 0.010f;
  auto on = [&](float x, float y, float z) { return fabsf(x) < W || fabsf(y) < W || fabsf(z) < W; };
  uint16_t* out = px;
  for (int y = 0; y < BALL; y++) {
    const float ny = (MID - y) * step;
    for (int x = 0; x < BALL; x++, q++, out++) {
      if (!q->cover) { *out = page; continue; }
      if (q->cover < 255) { *out = blend(theme::SURFACE_2, lit(q->lit), q->cover / 255.0f, theme::BG); continue; }
      const float nx = (x - MID) * step, nz = q->z * (1.0f / 255);
      const Vec flat = { s.u.x * nx + s.v.x * ny, s.u.y * nx + s.v.y * ny, s.u.z * nx + s.v.z * ny };
      const Vec up = { s.w.x * nz, s.w.y * nz, s.w.z * nz };
      const int f = on(flat.x + up.x, flat.y + up.y, flat.z + up.z) ? FRONT : on(flat.x - up.x, flat.y - up.y, flat.z - up.z) ? BACK : GLASS;
      *out = s_col[f][q->lit];
    }
  }

  // The readings, the far side's first: nearer is bigger and brighter.
  for (int front = 0; front < 2; front++)
    for (int i = 0; i < s_dots; i++) {
      const float z = dot(s_dot[i], s.w);
      if ((z > 0) != (front != 0)) continue;
      const float cx = MID + dot(s_dot[i], s.u) * RIM, cy = MID - dot(s_dot[i], s.v) * RIM;
      const bool last = live && i == s_dots - 1;
      const float r = last ? 3.4f : front ? 1.9f + 0.9f * z : 1.3f;
      const uint32_t colour = last ? theme::TEXT : theme::ACCENT;
      const float bright = last ? 1 : front ? 0.62f + 0.38f * z : 0.34f;
      const uint16_t ink = blend(colour, 1, bright, theme::SURFACE_2), soft = blend(colour, 1, bright * 0.45f, theme::SURFACE_2);
      const int x0 = (int)(cx - r), x1 = (int)(cx + r) + 1, y0 = (int)(cy - r), y1 = (int)(cy + r) + 1;
      const float in = (r - 0.4f) * (r - 0.4f), out2 = (r + 0.4f) * (r + 0.4f);
      for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
          const float d2 = (x - cx) * (x - cx) + (y - cy) * (y - cy);
          if (x >= 0 && y >= 0 && x < BALL && y < BALL && d2 <= out2) px[y * BALL + x] = d2 <= in ? ink : soft;
        }
    }
  if (!live) return;

  const uint16_t ink = blend(theme::TEXT, 1, 1, 0);
  auto fill = [&](int x0, int y0, int x1, int y1, auto in) {
    for (int y = y0; y <= y1; y++)
      for (int x = x0; x <= x1; x++)
        if (x >= 0 && y >= 0 && x < BALL && y < BALL && in(x - MID, MID - y)) px[y * BALL + x] = ink;
  };
  const int m = BALL / 2;
  fill(m - 11, m - 11, m + 11, m + 11, [](float x, float y) { const float d = x * x + y * y; return d > 49 && d < 100; });   // the pen

  // Towards the nearest part without any: an arrow at the rim, with none of it in sight.
  int nearest = -1;
  float best = -2;
  for (int i = 0; i < Collector::CELLS; i++) {
    const float d = cells[i] ? -2 : dot(Collector::middleOf(i), s.w);
    if (d > best) { best = d; nearest = i; }
  }
  if (nearest < 0 || best >= 0.35f) return;
  const Vec to = Collector::middleOf(nearest);
  float ax = dot(to, s.u), ay = dot(to, s.v);
  const float al = sqrtf(ax * ax + ay * ay);
  if (al > 1e-3f) { ax /= al; ay /= al; } else ay = 1;
  const int hx = (int)(MID + ax * RIM * 0.87f), hy = (int)(MID - ay * RIM * 0.87f);
  fill(hx - 14, hy - 14, hx + 14, hy + 14, [&](float x, float y) {
    const float along = (x * ax + y * ay) / RIM, off = fabsf(x * ay - y * ax) / RIM;
    return along > 0.80f && along < 0.95f && off < (0.95f - along) * 0.75f;
  });
}

static void onDeleted(lv_event_t*) {   // left, whichever way: it doesn't go on collecting
  s_img = s_pct = s_bar = s_note = nullptr;
  Compass& c = s_ui->core().compass;
  if (c.calibrating()) c.cancel();
}

static void onStart(lv_event_t*)  { s_ui->showCompassCal(); }
static void onLeave(lv_event_t*)  { s_ui->back(); }

}  // namespace compasscal

void UITask::showCompassCal() {
  using namespace compasscal;
#if FEAT_KID_MODE
  if (kidModeActive()) return;
#endif
  _screen = SCR_COMPASS_CAL;
  lv_obj_t* body = newScreen(TR("Calibrate compass"), true);
  if (!prepare() || !_core->compass.start(true, [] { the_mesh.savePrefs(); })) {
    showToast(TR("Not enough memory"));
    showCompass();
    return;
  }
  s_done = false;
  s_dots = 0;
  memset(s_cells, 0, sizeof(s_cells));
  lv_obj_set_scrollable(body, false);
  lv_obj_set_flex_flow(body, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(body, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(body, 10, 0);
  gallery::dscInit(s_dsc, s_px, BALL, BALL);
  s_img = lv_image_create(body);
  lv_obj_add_event_cb(s_img, onDeleted, LV_EVENT_DELETE, NULL);

  lv_obj_t* col = lv_obj_create(body);
  lv_obj_remove_style_all(col);
  lv_obj_set_flex_grow(col, 1);
  lv_obj_set_height(col, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(col, 6, 0);
  s_pct = noteLabel(col, "", THEME_FONT_LARGE, theme::TEXT);
  s_bar = lv_bar_create(col);
  lv_obj_set_size(s_bar, LV_PCT(100), 6);
  lv_bar_set_range(s_bar, 0, 100);
  lv_obj_set_style_bg_color(s_bar, lv_color_hex(theme::SURFACE_2), LV_PART_MAIN);
  lv_obj_set_style_bg_color(s_bar, lv_color_hex(theme::ACCENT), LV_PART_INDICATOR);
  s_note = noteLabel(col, TR("Turn it slowly every way: over, round, on its edges. Away from metal, phones and speakers."));
  pollCompassCal();
  lv_image_set_src(s_img, &s_dsc);
}

// From pollScreen(), at the pace of the readings.
void UITask::pollCompassCal() {
  using namespace compasscal;
  if (_screen != SCR_COMPASS_CAL || !s_img || s_done) return;
  Compass& c = _core->compass;
  lv_display_trigger_activity(NULL);   // both hands turn it: the screen stays on
  if (const Collector* col = c.collector()) {
    col->coverage(s_cells);
    const int n = col->percent();
    char t[8];
    snprintf(t, sizeof(t), "%d%%", n);
    setText(s_pct, t);
    lv_bar_set_value(s_bar, n, LV_ANIM_OFF);
    const calball::View v = s_view = calball::view(c);
    s_dots = c.middleKnown() ? col->count() : 0;
    for (int i = 0; i < s_dots; i++) s_dot[i] = calball::norm(col->point(i) - v.centre);
    draw(s_px, v, s_cells, true);
    lv_obj_invalidate(s_img);
    return;
  }

  // Ended by itself.
  s_done = true;
  const bool good = c.autoResult() == Compass::SAVED;
  draw(s_px, s_view, s_cells, false);
  lv_obj_invalidate(s_img);
  setText(s_pct, good ? TR("Calibrated.") : c.autoResult() == Compass::POOR ? TR("A poor fit") : TR("No fit"));
  lv_obj_set_style_text_font(s_pct, THEME_FONT_TITLE, 0);
  setTextColor(s_pct, good ? theme::OK : theme::FAIL);
  lv_obj_set_hidden(s_bar, true);
  char t[160] = "";
  if (good) {
    char fit[48], field[32];
    textfit::fmt(fit, sizeof(fit), TR("%.1f %% off the sphere"), c.autoRms() * 100);
    textfit::fmt(field, sizeof(field), TR("Field %.0f uT"), c.cal().field);
    textfit::fmt(t, sizeof(t), "%s\n%s", fit, field);
  } else textfit::copy(t, sizeof(t), TR("Something moved near it, or metal is close. The old calibration stays."));
  setText(s_note, t);
  lv_obj_t* col = lv_obj_get_parent(s_note);
  if (good) {
    primaryButton(col, TR("Done"), onLeave);
    primaryButton(col, TR("Again"), onStart);
    styleSelected(lv_obj_get_child(col, -1), false);
  } else primaryButton(col, TR("Again"), onStart);
}
