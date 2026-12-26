#pragma once
// The touch screen (env:native_lvgl) used as a person does: what is on it by
// its text, taps on that, typing on its keyboard, the slider. On top of the
// "tap" / "swipe" / "find" commands (ui-lvgl/TestCommands.h).

#include "Harness.h"

#include "SimDisplayDriver.h"
#include <lvgl.h>
#include <src/widgets/buttonmatrix/lv_buttonmatrix_private.h>

extern "C" void sim_open(const char* name);
extern "C" int  sim_scroll(int dy);

extern DISPLAY_CLASS display;

namespace fw {

inline std::string screen() { return split(hook("ui"), '|')[0]; }

// The screen as a picture (PPM).
inline void picture(const std::string& path) {
  std::ofstream f(path, std::ios::binary);
  f << "P6 " << SimLcdDisplay::W << " " << SimLcdDisplay::H << " 255\n";
  for (const uint16_t c : display.px) { f.put((char)(c >> 11 << 3)); f.put((char)((c >> 5 & 63) << 2)); f.put((char)((c & 31) << 3)); }
}
// ... under this name in WALK_SHOTS=<folder>, to look at.
inline void shot(const std::string& name) {
  if (const char* d = getenv("WALK_SHOTS")) picture(std::string(d) + "/" + name + ".ppm");
}

// A label in view with this in its text, or a button of a row of choices, a
// keyboard, that says just this (the topmost): its middle.
inline bool where(const std::string& what, int& x, int& y, bool key = false) {   // key: only such a button
  struct Seek { const std::string& t; bool key; int x = -1, y = -1; } k{ what, key };
  auto walk = [](lv_obj_t* o, void* u) -> lv_obj_tree_walk_res_t {
    Seek* s = (Seek*)u;
    if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return LV_OBJ_TREE_WALK_SKIP_CHILDREN;
    if (!lv_obj_is_visible(o)) return LV_OBJ_TREE_WALK_NEXT;
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    if (!s->key && lv_obj_check_type(o, &lv_label_class) && strstr(lv_label_get_text(o), s->t.c_str())) {
      s->x = (a.x1 + a.x2) / 2;
      s->y = (a.y1 + a.y2) / 2;
    }
    if (lv_obj_has_class(o, &lv_buttonmatrix_class)) {
      const lv_buttonmatrix_t* m = (const lv_buttonmatrix_t*)o;
      for (uint32_t i = 0; i < m->btn_cnt; i++) {
        const char* t = lv_buttonmatrix_get_button_text(o, i);
        if (!t || s->t != t) continue;
        s->x = a.x1 + (m->button_areas[i].x1 + m->button_areas[i].x2) / 2;
        s->y = a.y1 + (m->button_areas[i].y1 + m->button_areas[i].y2) / 2;
      }
    }
    return LV_OBJ_TREE_WALK_NEXT;
  };
  lv_obj_update_layout(lv_layer_top());
  lv_obj_update_layout(lv_screen_active());
  lv_obj_tree_walk(lv_layer_top(), walk, &k);
  if (k.x < 0) lv_obj_tree_walk(lv_screen_active(), walk, &k);
  x = k.x;
  y = k.y;
  return k.x >= 0;
}
inline bool there(const std::string& what) { int x, y; return where(what, x, y); }

inline void tapAt(int x, int y, int ms = 80) {
  ASSERT_EQ(cli("tap " + std::to_string(x) + " " + std::to_string(y) + " " + std::to_string(ms)), "OK");
  pass(ms + 600, 20);   // the popup or the screen is in
}
// A tap on it, scrolled to first when it's further down (or up).
inline void tap(const std::string& what, int ms = 80) {
  int x, y;
  for (int i = 0; i < 30 && !where(what, x, y) && sim_scroll(80) > 0; i++) pass(60, 20);
  for (int i = 0; i < 30 && !where(what, x, y) && sim_scroll(-80) > 0; i++) pass(60, 20);
  ASSERT_TRUE(where(what, x, y)) << "no '" << what << "' on " << screen();
  // Clear of the bottom edge, where its middle can be past the end of the list.
  if (y > 230 && sim_scroll(80) > 0) { pass(60, 20); ASSERT_TRUE(where(what, x, y)) << what; }
  tapAt(x, y, ms);
}
inline void swipe(int x0, int y0, int x1, int y1, int ms = 300) {
  char c[64];
  snprintf(c, sizeof(c), "swipe %d %d %d %d %d", x0, y0, x1, y1, ms);
  ASSERT_EQ(cli(c), "OK");
  pass(ms + 600, 20);
}
// A slider (slideBar) by its text, all the way.
inline void slide(const std::string& what) {
  int x, y;
  ASSERT_TRUE(where(what, x, y)) << what;
  swipe(50, y, 300, y, 600);
}

// Letters and digits on the keyboard that is up, the field emptied first.
inline void tapKey(const std::string& k) {
  int x, y;
  ASSERT_TRUE(where(k, x, y, true)) << "no key " << k;
  ASSERT_EQ(cli("tap " + std::to_string(x) + " " + std::to_string(y)), "OK");
  pass(160, 20);
}
inline void type(const std::string& text) {
  auto has = [](const std::string& k) { int x, y; return where(k, x, y, true); };
  for (int i = 0; i < 32; i++) tapKey(LV_SYMBOL_BACKSPACE);
  for (const char c : text) {
    const bool digit = isdigit((unsigned char)c) || c == '.';
    if (digit && !has("1")) tapKey("1#");
    if (!digit && has("abc")) tapKey("abc");
    const std::string k(1, c);
    if (!has(k)) tapKey(LV_SYMBOL_UP);   // shift
    tapKey(k);
  }
  tapKey(LV_SYMBOL_OK);
  pass(600, 20);
}

inline void openScreen(const char* name) {
  cli("screen on");
  sim_open(name);
  pass(700, 20);
}

// A device of its own on an empty flash and card.
inline void cleanDevice() {
  std::filesystem::remove_all(DATA);
  std::filesystem::remove_all(SD_ROOT);
}
// Files in a folder of the card, the hidden ones (the live trail's copy) aside.
inline int filesIn(const std::string& dir) {
  int n = 0;
  std::error_code ec;
  for (const auto& e : std::filesystem::directory_iterator(std::string(SD_ROOT) + dir, ec)) n += e.path().filename().string()[0] != '.';
  return n;
}

}  // namespace fw
