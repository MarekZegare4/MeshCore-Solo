#include <cstdlib>
#include <map>
#include <random>   // before Arduino.h's macros
#include <set>
#include <vector>

#include "../firmware/Walks.h"

#include "SimDisplayDriver.h"
#include "SimMainBoard.h"
#include <lvgl.h>
#include <src/widgets/buttonmatrix/lv_buttonmatrix_private.h>
#include <src/misc/lv_text_private.h>   // lv_text_encoded_next
#include "TextFit.h"
#include "Theme.h"
#include "MapStyle.h"

// Every ui-lvgl screen (the Wio Tracker L2) under a random finger, on a device
// full of long names, with things coming in meanwhile: taps on what can be
// pressed and beside it, holds, swipes, the two buttons. The device must go on
// answering, nothing may be read or written out of place (env:native_lvgl is
// built with the sanitizers), no LVGL object may be left behind, and no text
// may be cut off by its screen, end in half a letter or lack a glyph.
//
// As test_firmware_walk (the button frontends): each walk is a device of its
// own on the files the one before left, the same every run; WALK_SEED, WALKS,
// WALK_KEYS and WALK_LOG=1 as there. WALK_SHOTS=<folder> keeps a picture of
// every text found at fault.

using namespace fw;

extern "C" void sim_open(const char* name);
extern "C" int  sim_scroll(int dy);
extern "C" void sim_keys_ui(int on);
extern "C" void sim_lcd_button();
extern "C" void sim_lcd_button_hold();
extern "C" void sim_wake_button();

extern DISPLAY_CLASS display;

namespace {

const char* const SCREENS[] = {
  "home", "chats", "contacts", "settings", "nearby", "wifi", "clock", "radio", "scopes", "repeater", "bot", "storage", "diag", "compass",
  "gallery", "quick", "sos", "ota", "admin", "battery", "backup", "map", "nodesmap", "gps", "channel@1", "channel@2", "chanedit", "dm",
  "homeedit", "maptools", "clockset", "routes", "areas", "regions", "advert", "page0", "page1", "page2", "page3", "page4", "page5",
  "page6", "page7", "page8", "page9", "page10", "page11", "page12", "histdemo",
  "trail", "trackback", "routefollow@0", "flowdemo", "routegpx", "trailsave", "gallery@1", "gallery@2" };

const std::string AT_FAULT = "/at_fault.txt";

std::string screen() { return split(hook("ui"), '|')[0]; }

lv_area_t area(const lv_obj_t* o) { lv_area_t a; lv_obj_get_coords(o, &a); return a; }
std::string at(const lv_area_t& a) {
  return "(" + std::to_string(a.x1) + "," + std::to_string(a.y1) + " " + std::to_string(a.x2 - a.x1 + 1) + "x" + std::to_string(a.y2 - a.y1 + 1) + ")";
}

// Whether what is past o's edge can be scrolled to.
bool scrolls(const lv_obj_t* o, bool across) {
  return lv_obj_has_flag(o, LV_OBJ_FLAG_SCROLLABLE) && (lv_obj_get_scroll_dir(o) & (across ? LV_DIR_HOR : LV_DIR_VER));
}

// What is wrong with a label in view, "" when nothing is.
std::string wrong(lv_obj_t* l) {
  const std::string s = lv_label_get_text(l);
  if (s.find_first_not_of(" \n") == std::string::npos) return "";
  if (textfit::wholeChars(s.c_str(), s.size()) != s.size()) return "half a letter";
  const lv_font_t* f = lv_obj_get_style_text_font(l, LV_PART_MAIN);
  const int line = lv_font_get_line_height(f);
  int over = line, under = line;   // the empty top and bottom of a line of its own (a count's digits, a key's letter)
  for (uint32_t i = 0; s[i];) {
    const uint32_t cp = lv_text_encoded_next(s.c_str(), &i);
    lv_font_glyph_dsc_t g = {};
    if (cp >= 0x20 && cp != 0xFE0F && cp != 0x200D && (!lv_font_get_glyph_dsc(f, &g, cp, 0) || g.is_placeholder)) {
      char b[40];
      snprintf(b, sizeof(b), "no glyph U+%04X", (unsigned)cp);
      return b;
    }
    if (cp <= 0x20 || !g.box_h) continue;
    over = std::min(over, line - f->base_line - g.ofs_y - (int)g.box_h);
    under = std::min(under, f->base_line + g.ofs_y);
  }
  // (A button may be cut down to its icon on purpose: collapseLabel().)
  uint32_t first = 0;
  const uint32_t icon = lv_text_encoded_next(s.c_str(), &first);
  if (icon >= 0xF000 && icon <= 0xF8FF && lv_label_get_long_mode(l) == LV_LABEL_LONG_MODE_CLIP) return "";
  const lv_area_t a = area(l);
  if (lv_area_get_height(&a) != line) over = under = 0;
  bool across = false, down = false;   // cut by an ancestor that can't be scrolled to it
  for (lv_obj_t* p = lv_obj_get_parent(l); p; p = lv_obj_get_parent(p)) {
    if (scrolls(p, true)) across = true;
    if (scrolls(p, false)) down = true;
    if (lv_obj_has_flag(p, LV_OBJ_FLAG_OVERFLOW_VISIBLE) && lv_obj_get_parent(p)) continue;
    const lv_area_t v = area(p);
    if (!across && (a.x1 < v.x1 || a.x2 > v.x2)) return "cut across by " + at(v);
    if (!down && (a.y1 + over < v.y1 || a.y2 - under > v.y2)) return "cut down by " + at(v);
    if (across && down) break;
  }
  // The label narrower or lower than its text, without the dots or the scrolling that says so.
  const lv_label_long_mode_t m = lv_label_get_long_mode(l);
  if (m == LV_LABEL_LONG_MODE_CLIP || m == LV_LABEL_LONG_MODE_WRAP) {
    lv_point_t t;
    lv_text_get_size(&t, s.c_str(), f, lv_obj_get_style_text_letter_space(l, LV_PART_MAIN), lv_obj_get_style_text_line_space(l, LV_PART_MAIN),
                     m == LV_LABEL_LONG_MODE_CLIP ? LV_COORD_MAX : lv_obj_get_content_width(l), lv_label_get_recolor(l) ? LV_TEXT_FLAG_RECOLOR : LV_TEXT_FLAG_NONE);
    if (t.x > lv_obj_get_content_width(l) + 1) return "wider (" + std::to_string(t.x) + ") than its label";
    // (A PIN's dots sit in the middle of a line made lower on purpose.)
    if (t.y > lv_obj_get_content_height(l) + 2 && s.compare(0, 3, "\xE2\x80\xA2")) return "taller (" + std::to_string(t.y) + ") than its label";
  }
  return "";
}

// A row of choices (Widgets.h segmented()) with a text wider than its button.
void tooNarrow(lv_obj_t* m, std::map<std::string, std::string>& out) {
  const lv_buttonmatrix_t* bm = (const lv_buttonmatrix_t*)m;
  for (uint32_t i = 0; i < bm->btn_cnt; i++) {
    const char* t = lv_buttonmatrix_get_button_text(m, i);
    lv_point_t sz;
    lv_text_get_size(&sz, t, lv_obj_get_style_text_font(m, LV_PART_ITEMS), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    const int32_t w = lv_area_get_width(&bm->button_areas[i]);
    if (sz.x > w) out["'" + std::string(t) + "' " + at(area(m))] = "wider (" + std::to_string(sz.x) + ") than its button (" + std::to_string(w) + ")";
  }
}

// What can be pulled up or down by a few pixels only: its content is a little too
// tall for it, and moves under a finger or as the keys go over it. A one-line
// field never moves up or down at all. (A popup is as long as what is in it: past
// the screen by a little now and then, so only the small boxes count.)
std::string slack(const lv_obj_t* o) {
  if (!scrolls(o, false) || !lv_obj_is_visible(o)) return "";
  const int by = LV_MAX(0, lv_obj_get_scroll_top(o)) + LV_MAX(0, lv_obj_get_scroll_bottom(o));
  const bool line = lv_obj_check_type(o, &lv_textarea_class) && lv_textarea_get_one_line(o);
  return by > 0 && (line || (by < 6 && lv_obj_get_height(o) < 80)) ? "moves by " + std::to_string(by) : "";
}

void collect(lv_obj_t* root, std::map<std::string, std::string>& out) {
  lv_obj_tree_walk(root, [](lv_obj_t* o, void* u) -> lv_obj_tree_walk_res_t {
    if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN) || lv_obj_get_style_opa(o, LV_PART_MAIN) < LV_OPA_10) return LV_OBJ_TREE_WALK_SKIP_CHILDREN;
    if (lv_obj_check_type(o, &lv_buttonmatrix_class) && lv_obj_is_visible(o)) tooNarrow(o, *(std::map<std::string, std::string>*)u);
    if (const std::string by = slack(o); !by.empty()) (*(std::map<std::string, std::string>*)u)["a box " + at(area(o))] = by;
    if (!lv_obj_check_type(o, &lv_label_class) || !lv_obj_is_visible(o)) return LV_OBJ_TREE_WALK_NEXT;
    std::string w = wrong(o);
    // Over another text of the same row or card.
    lv_obj_t* p = lv_obj_get_parent(o);
    for (uint32_t i = lv_obj_get_index(o) + 1; w.empty() && i < lv_obj_get_child_count(p); i++) {
      lv_obj_t* c = lv_obj_get_child(p, i);
      if (!lv_obj_check_type(c, &lv_label_class) || !lv_obj_is_visible(c) || !*lv_label_get_text(c) || !*lv_label_get_text(o)) continue;
      const lv_area_t a = area(o), b = area(c);
      if (LV_MIN(a.x2, b.x2) - LV_MAX(a.x1, b.x1) > 1 && LV_MIN(a.y2, b.y2) - LV_MAX(a.y1, b.y1) > 5) w = std::string("over '") + lv_label_get_text(c) + "' " + at(b);
    }
    if (!w.empty()) (*(std::map<std::string, std::string>*)u)["'" + std::string(lv_label_get_text(o)) + "' " + at(area(o))] = w;
    return LV_OBJ_TREE_WALK_NEXT;
  }, &out);
}
std::map<std::string, std::string> faults() {
  std::map<std::string, std::string> m;
  if (!display.isOn()) return m;   // asleep: nothing is laid out or drawn
  lv_obj_update_layout(lv_layer_top());
  lv_obj_update_layout(lv_screen_active());
  collect(lv_layer_top(), m);
  collect(lv_screen_active(), m);
  return m;
}

// The screen as a picture (PPM), for WALK_SHOTS.
void picture(const std::string& path) {
  std::ofstream f(path, std::ios::binary);
  f << "P6 " << SimLcdDisplay::W << " " << SimLcdDisplay::H << " 255\n";
  for (const uint16_t c : display.px) { f.put((char)(c >> 11 << 3)); f.put((char)((c >> 5 & 63) << 2)); f.put((char)((c & 31) << 3)); }
}

// In a file, since a walk may end in a restart. Only what is still there a
// while later: a screen or a popup slides in from past the edge.
void lookAtTexts(const std::string& keys) {
  static std::set<std::string> told;
  static int shots = 0;
  auto now = faults();
  for (auto it = now.begin(); it != now.end();) it = told.count(screen() + it->first.substr(0, it->first.rfind('('))) ? now.erase(it) : std::next(it);
  if (now.empty()) return;
  pass(700, 20);
  const auto later = faults();
  for (const auto& [t, w] : now) {
    const auto l = later.find(t);
    if (l == later.end() || !told.insert(screen() + t.substr(0, t.rfind('('))).second) continue;
    std::ofstream(std::string(DATA) + AT_FAULT, std::ios::app) << screen() << ": " << t << " " << l->second << "  after " << keys << "\n";
    if (const char* d = getenv("WALK_SHOTS")) picture(std::string(d) + "/" + std::to_string(getpid()) + "-" + std::to_string(shots++) + ".ppm");
  }
}

struct Things { int objs, timers; };
Things things() { const auto v = split(hook("psram"), ','); return { atoi(v[8].c_str()), atoi(v[10].c_str()) }; }

struct Walk {
  std::mt19937 rng;
  std::string keys;
  explicit Walk(uint32_t seed) : rng(seed) { }
  uint32_t under(uint32_t n) { return rng() % n; }

  // The middle of something in view that can be pressed; false when nothing can.
  bool pressable(int& x, int& y) {
    struct Find { std::vector<lv_obj_t*> v; } f;
    auto walk = [](lv_obj_t* o, void* u) -> lv_obj_tree_walk_res_t {
      if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return LV_OBJ_TREE_WALK_SKIP_CHILDREN;
      if (lv_obj_has_flag(o, LV_OBJ_FLAG_CLICKABLE) && lv_obj_get_parent(o) && lv_obj_is_visible(o)) ((Find*)u)->v.push_back(o);
      return LV_OBJ_TREE_WALK_NEXT;
    };
    lv_obj_tree_walk(lv_layer_top(), walk, &f);
    if (f.v.empty() || under(4) == 0) lv_obj_tree_walk(lv_screen_active(), walk, &f);
    if (f.v.empty()) return false;
    const lv_area_t a = area(f.v[under(f.v.size())]);
    x = LV_CLAMP(0, (a.x1 + a.x2) / 2, SimLcdDisplay::W - 1);
    y = LV_CLAMP(0, (a.y1 + a.y2) / 2, SimLcdDisplay::H - 1);
    return true;
  }

  void touch() {
    int x = under(SimLcdDisplay::W), y = under(SimLcdDisplay::H);
    uint32_t ms = 80;
    std::string cmd;
    const uint32_t k = under(40);
    if (k == 0) { keys += " side"; sim_lcd_button(); }
    else if (k == 1) { keys += " sidehold"; sim_lcd_button_hold(); }
    else if (k == 2) { keys += " top"; sim_wake_button(); }
    else if (k < 10) {
      const bool down = under(2);
      ms = 100 + under(300);
      // Drawn one by one: in one expression each compiler takes them in its own order, and walks elsewhere.
      const int to_x = down ? x : (int)under(SimLcdDisplay::W), to_y = under(SimLcdDisplay::H);
      cmd = "swipe " + std::to_string(x) + " " + std::to_string(y) + " " + std::to_string(to_x) + " " + std::to_string(to_y) + " " + std::to_string(ms);
    } else {
      if (k < 37) pressable(x, y);   // the rest: anywhere
      if (under(8) == 0) ms = 700;   // a hold
      cmd = "tap " + std::to_string(x) + " " + std::to_string(y) + " " + std::to_string(ms);
    }
    if (!cmd.empty()) { keys += " " + cmd; }
    if (keys.size() > 300) keys.erase(0, keys.size() - 300);
    if (getenv("WALK_LOG")) fprintf(stderr, "%s|%s\n", screen().c_str(), cmd.empty() ? "button" : cmd.c_str());
    if (!cmd.empty()) ASSERT_EQ(cli(cmd), "OK") << keys;
    pass(ms + 60, 20);
  }

  void go(uint32_t touches) {
    FakeNode ann(401 + under(3), "Świętosława Ćwierćnuta");
    ann.add(under(2) ? ADV_CHAT : ADV_REPEATER);
    for (uint32_t i = 0; i < touches; i++) {
      if (i % 25 == 0) {
        const std::string s = SCREENS[under(sizeof(SCREENS) / sizeof(SCREENS[0]))];
        cli("screen on");
        sim_open(s.c_str());
        keys = s + ":";
        pass(400, 20);
        lookAtTexts(keys);
      }
      touch();
      if (::testing::Test::HasFatalFailure()) return;
      if (under(20) == 0) pass(4000, 50);
      if (under(30) == 0) ann.dm(SAY[under(8)], deviceTime() + i);
      if (under(60) == 0) cli("fakegps 50.0" + std::to_string(10000 + under(80000)) + ",19.93");
      if (under(150) == 0) cli("fakegps off");
      lookAtTexts(keys);
    }
    ASSERT_NE(cli("ver"), "(none)") << "no answer after" << keys;
  }
};

}  // namespace

TEST(LvglWalk, EveryScreenUnderARandomFinger) {
  std::filesystem::remove_all(DATA);
  std::filesystem::remove_all(SD_ROOT);
  const uint32_t seed = env("WALK_SEED", 1), walks = env("WALKS", 12), touches = env("WALK_KEYS", 400);
  for (uint32_t w = 0; w < walks; w++) {
    sim_hold_clock(HELD_FROM + (seed + w) * 7919);   // the same walk every run
    device(("walk " + std::to_string(seed + w)).c_str(), [&] {
      pass(9000);   // past the splash
      inPolish(w % 2);
      sim_keys_ui((seed + w) % 4 >= 2);   // laid out for keys (the MeshPager X2) as well
      fill();
      Walk(seed + w).go(touches);
    });
    if (HasFatalFailure()) return;
  }
  EXPECT_EQ(readFile(AT_FAULT), "");
}

// What the walks found first, each on its own.

// A screen going while a finger is on its tabs: LVGL lets go of the touch
// after the tabs' own delete, and read their texts, freed by then.
TEST(LvglWalk, TabsDeletedUnderAFinger) {
  sim_hold_clock(HELD_FROM);
  device("tabs", [&] {
    pass(9000);
    for (const char* s : { "gps", "clock", "diag", "bot", "gallery" }) {
      sim_open(s);
      pass(500, 20);
      ASSERT_EQ(cli("tap 100 50 2000"), "OK");
      pass(200, 20);
      sim_open("home");
      pass(2500, 20);
      EXPECT_EQ(screen(), "home") << s;
    }
  });
}

// A screen left with a popup open on it: the popup is gone, and Back on the
// next screen is Back, not that popup's.
TEST(LvglWalk, ScreenLeftWithAPopupOpen) {
  sim_hold_clock(HELD_FROM);
  device("popup", [&] {
    pass(9000);
    sim_open("radio");
    pass(500, 20);
    const auto at = split(hook("find MHz"), ',');
    ASSERT_EQ(at.size(), 2u);
    ASSERT_EQ(cli("tap " + at[0] + " " + at[1]), "OK");
    pass(600, 20);
    ASSERT_NE(hook("find MHz ("), "none") << "the popup is open";
    sim_open("clock");
    pass(1000, 20);
    ASSERT_EQ(cli("tap 23 19"), "OK");
    pass(600, 20);
    EXPECT_EQ(screen(), "home");
  });
}

// Delete on a conversation: a tap on the trash in its options asks what goes.
TEST(LvglWalk, AConversationDeleted) {
  std::filesystem::remove_all(DATA);
  std::filesystem::remove_all(SD_ROOT);
  sim_hold_clock(HELD_FROM);
  device("deleting", [&] {
    pass(9000);
    FakeNode ann(431, "Ann");
    ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
    FakeChannel hike(3, "#hike", 0x33);
    hike.setUp();
    ann.dm("a secret");
    hike.say("Bob", "a secret too");
    pass(6000, 50);
    auto tap = [&](const std::string& what) {
      const auto at = split(hook("find " + what), ',');
      ASSERT_EQ(at.size(), 2u) << what;
      ASSERT_EQ(cli("tap " + at[0] + " " + at[1]), "OK");
      pass(800, 20);
    };
    auto there = [&](const std::string& what) { return hook("find " + what) != "none"; };
    const auto files = [] {
      int n = 0;
      std::error_code ec;
      for (const auto& e : std::filesystem::directory_iterator(SD_ROOT "/meshcore/history", ec)) { (void)e; n++; }
      return n;
    };
    const int kept = files();
    auto open = [&](const std::string& name) {
      sim_open("chats");
      pass(600, 20);
      for (int i = 0; i < 10 && !there(name); i++) { sim_scroll(60); pass(100, 20); }
      tap(name);
      ASSERT_TRUE(there("a secret"));
      tap(LV_SYMBOL_SETTINGS);
      tap(LV_SYMBOL_TRASH);
      ASSERT_TRUE(there("Messages only"));
      if (const char* d = getenv("WALK_SHOTS")) picture(std::string(d) + "/delete-" + name.substr(name[0] == '#') + ".ppm");
    };
    open("Ann");
    tap("Messages only");
    EXPECT_FALSE(there("a secret"));
    EXPECT_TRUE(there("Messages deleted"));
    EXPECT_TRUE(contact(ann.key()).found);
    EXPECT_EQ(files(), kept - 1);
    open("#hike");
    tap("Both");
    EXPECT_EQ(files(), kept - 2);
    EXPECT_FALSE(there("#hike"));
    ann.remove();
  });
}

// The battery on its way down: said once at 15 % and once at 5 %, before the
// shutdown.
TEST(LvglWalk, ALowBatteryIsToldInTime) {
  sim_hold_clock(HELD_FROM);
  device("battery", [&] {
    pass(9000);
    auto told = [](int mv) {   // how many times the toast comes up in two minutes at mv
      SimMainBoard::setBattMilliVolts((uint16_t)mv);
      int n = 0;
      bool was = false;
      for (int t = 0; t < 120000; t += 500) {
        cli("screen on");
        pass(500, 50);
        const bool is = hook("find Battery low") != "none";
        n += is && !was;
        was = is;
      }
      return n;
    };
    EXPECT_EQ(told(3900), 0);
    EXPECT_EQ(told(3560), 1);
    EXPECT_EQ(told(3560), 0);
    EXPECT_EQ(told(3425), 1);
  });
}

// The way back over the map is dashes: the length left of one came out smaller
// than a float resolves at that distance along the line, and the drawing never
// ended. Lines of every length, in view and far past it.
TEST(LvglWalk, DashesOfAnyLengthEnd) {
  sim_hold_clock(HELD_FROM);
  device("dashes", [&] {
    pass(9000);
    static uint8_t px[LV_CANVAS_BUF_SIZE(320, 240, 16, 4)];
    lv_obj_t* c = lv_canvas_create(lv_layer_top());
    lv_canvas_set_buffer(c, px, 320, 240, LV_COLOR_FORMAT_RGB565);
    std::mt19937 rng(7);
    for (int i = 0; i < 300; i++) {
      const int far = i % 3 == 0 ? 300 : i % 3 == 1 ? 5000 : 3000000;
      lv_point_precise_t p[20];
      for (auto& q : p) { q.x = (int)(rng() % (2 * far)) - far; q.y = (int)(rng() % (2 * far)) - far; }
      lv_canvas_fill_bg(c, lv_color_hex(0), LV_OPA_COVER);
      lv_layer_t layer;
      lv_canvas_init_layer(c, &layer);
      mapstyle::dashedPolyline(&layer, p, 20, 0xFFFFFF, 3, 0);
      lv_canvas_finish_layer(c, &layer);
    }
    // And they are dashes: 10 px on, 7 off, carried on over the bend.
    lv_canvas_fill_bg(c, lv_color_hex(0), LV_OPA_COVER);
    const lv_point_precise_t L[] = { { 10, 100 }, { 110, 100 }, { 300, 100 } };
    lv_layer_t layer;
    lv_canvas_init_layer(c, &layer);
    mapstyle::dashedPolyline(&layer, L, 3, 0xFFFFFF, 1, 0);
    lv_canvas_finish_layer(c, &layer);
    const uint16_t* row = (const uint16_t*)(px + 100 * lv_draw_buf_width_to_stride(320, LV_COLOR_FORMAT_RGB565));
    for (int x = 12; x < 298; x++) {
      const int at = (x - 10) % 17;
      if (at >= 2 && at <= 8) EXPECT_NE(row[x], 0) << x;
      if (at >= 12 && at <= 15) EXPECT_EQ(row[x], 0) << x;
    }
    lv_obj_delete(c);
  });
}

// A solid line reaching far off the screen (a track zoomed in on) goes where it
// should: LVGL's own arithmetic runs out past some 8000 px.
TEST(LvglWalk, LinesFromFarOff) {
  sim_hold_clock(HELD_FROM);
  device("lines", [&] {
    pass(9000);
    static uint8_t px[LV_CANVAS_BUF_SIZE(320, 240, 16, 4)];
    lv_obj_t* c = lv_canvas_create(lv_layer_top());
    lv_canvas_set_buffer(c, px, 320, 240, LV_COLOR_FORMAT_RGB565);
    auto draw = [&](const lv_point_precise_t* p, int n) {
      lv_canvas_fill_bg(c, lv_color_hex(0), LV_OPA_COVER);
      lv_layer_t layer;
      lv_canvas_init_layer(c, &layer);
      mapstyle::polyline(&layer, p, n, 0xFFFFFF, 3, mapstyle::DARK_CASE);
      lv_canvas_finish_layer(c, &layer);
    };
    auto lit = [&](int x, int y) {
      return ((const uint16_t*)(px + y * lv_draw_buf_width_to_stride(320, LV_COLOR_FORMAT_RGB565)))[x] == 0xFFFF;
    };
    // Through the middle, a steeper one and a flatter one each time.
    for (const int far : { 100, 1000, 20000, 1000000 })
      for (const int part : { 1, 3, 12 }) {
        const lv_point_precise_t flat[] = { { 160 - far, 120 - far / part }, { 160 + far, 120 + far / part } };
        draw(flat, 2);
        for (const int dx : { -84, 0, 84 }) EXPECT_TRUE(lit(160 + dx, 120 + dx / part)) << far << " 1/" << part << " " << dx;
        EXPECT_FALSE(lit(160, 100)) << far << " 1/" << part;
        const lv_point_precise_t steep[] = { { 160 + far / part, 120 - far }, { 160 - far / part, 120 + far } };
        draw(steep, 2);
        for (const int dy : { -84, 0, 84 }) EXPECT_TRUE(lit(160 - dy / part, 120 + dy)) << far << " " << part << "/1 " << dy;
        EXPECT_FALSE(lit(130, 120)) << far << " " << part << "/1";
      }
    // More of them than one go takes, with a gap: every bend of it there.
    std::vector<lv_point_precise_t> z;
    for (int i = 0; i < 1500; i++) z.push_back({ 10 + i % 300, i % 2 ? 60 : 50 });
    z.push_back({ LV_DRAW_LINE_POINT_NONE, LV_DRAW_LINE_POINT_NONE });
    z.push_back({ 10, 200 });
    z.push_back({ 5000, 200 });
    draw(z.data(), (int)z.size());
    for (int x = 12; x < 308; x++) EXPECT_TRUE(lit(x, 55)) << x;
    for (int x = 12; x < 320; x++) EXPECT_TRUE(lit(x, 200)) << x;
    for (int x = 0; x < 320; x++) EXPECT_FALSE(lit(x, 130)) << x;
    // Any at all: nothing out of its range (the sanitizers).
    std::mt19937 rng(7);
    for (int i = 0; i < 300; i++) {
      const int far = i % 3 == 0 ? 300 : i % 3 == 1 ? 5000 : 3000000;
      lv_point_precise_t p[20];
      for (auto& q : p) { q.x = (int)(rng() % (2 * far)) - far; q.y = (int)(rng() % (2 * far)) - far; }
      draw(p, 20);
    }
    lv_obj_delete(c);
  });
}

// Every screen opened, scrolled to its end and left again, over and over: as
// many LVGL objects and timers on Home after it as before.
TEST(LvglWalk, NoObjectLeftBehind) {
  sim_hold_clock(HELD_FROM);
  device("objects", [&] {
    pass(9000);
    fill();
    auto round = [] {
      for (const char* s : SCREENS) {
        cli("screen on");
        sim_open(s);
        pass(400, 20);
        if (const char* d = getenv("WALK_SCREENS")) picture(std::string(d) + "/" + s + ".ppm");
        for (int i = 0; i < 20 && sim_scroll(180) > 0; i++) pass(60, 20);
      }
      sim_open("home");
      pass(6000, 50);   // the toasts too
      return things();
    };
    const Things first = round();   // some are made the first time and kept
    for (int i = 0; i < 2; i++) {
      const Things t = round();
      EXPECT_EQ(t.objs, first.objs);
      EXPECT_EQ(t.timers, first.timers);
    }
  });
}

TEST(LvglWalk, NothingMovesByAFewPixels) {
  std::filesystem::remove_all(DATA);
  std::filesystem::remove_all(SD_ROOT);
  sim_hold_clock(HELD_FROM);
  device("slack", [&] {
    pass(9000);
    fill();
    for (const int keys : { 0, 1 }) for (const bool pl : { false, true }) {
      sim_keys_ui(keys);
      inPolish(pl);
      std::set<std::string> found;
      auto look = [&] { for (const auto& [t, w] : faults()) if (w.compare(0, 5, "moves") == 0) found.insert(screen() + ": " + t + " " + w); };
      for (const char* s : SCREENS) {
        cli("screen on");
        sim_open("home");
        pass(200, 20);
        sim_open(s);
        pass(600, 20);
        look();
        for (int i = 0; i < 20 && sim_scroll(180) > 0; i++) { pass(60, 20); look(); }
      }
      for (const std::string& f : found) ADD_FAILURE() << (keys ? "keys, " : "touch, ") << (pl ? "pl, " : "en, ") << f;
    }
    sim_keys_ui(0);
  });
}

FIRMWARE_TEST_MAIN_NO_DEVICE()
