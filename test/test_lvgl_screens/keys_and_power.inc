// The phone-like side button and the keys (UI_POWER_BUTTON, UI_KEYS: the MeshPager
// X2), on the simulator's screen. Included by test_lvgl_screens.cpp.

extern "C" void sim_power_button(int down);
extern "C" void sim_keys(int held);
extern "C" void sim_keys_ui(int on);

namespace {
enum { UP = 1, DOWN = 2, LEFT = 4, RIGHT = 8, OK = 16, RETURN = 32 };   // ui-lvgl/Board.h's KeyBit
void key(int k, int ms = 60) {
  sim_keys(k);
  pass(ms, 20);
  sim_keys(0);
  pass(500, 20);
}
void power(int ms) {
  sim_power_button(1);
  pass(ms, 20);
  sim_power_button(0);
  pass(500, 20);
}
bool isLocked() { return split(hook("ui"), '|')[2] == "1"; }
bool lit() { return split(hook("ui"), '|')[3] == "on"; }

// Where the keys are: the frame, or laid out for them the thing lit (Lit.h).
lv_obj_t* litIn(lv_obj_t* o) {
  if (lv_obj_is_hidden(o)) return nullptr;
  if (lv_obj_has_state(o, LV_STATE_USER_1) || (lv_obj_check_type(o, &lv_buttonmatrix_class) && lv_obj_has_state(o, LV_STATE_FOCUS_KEY))) return o;
  if (lv_obj_check_type(o, &lv_keyboard_class) && lv_obj_has_state(o, LV_STATE_FOCUS_KEY)) return o;
  for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) if (lv_obj_t* f = litIn(lv_obj_get_child(o, i))) return f;
  return nullptr;
}
bool frameArea(lv_area_t& a) {
  lv_obj_t* sys = lv_layer_sys();
  for (uint32_t i = 0; i < lv_obj_get_child_count(sys); i++) {
    lv_obj_t* o = lv_obj_get_child(sys, i);
    if (lv_obj_get_style_border_width(o, LV_PART_MAIN) >= 2 && !lv_obj_is_hidden(o)) { lv_obj_get_coords(o, &a); return true; }
  }
  lv_obj_t* o = litIn(lv_layer_top());
  if (!o) o = litIn(lv_screen_active());
  if (!o) return false;
  lv_obj_get_coords(o, &a);
  if (lv_obj_has_state(o, LV_STATE_USER_1)) return true;
  const uint32_t b = lv_buttonmatrix_get_selected_button(o);   // a key of a keyboard
  if (b == LV_BUTTONMATRIX_BUTTON_NONE) return false;
  const lv_area_t k = ((const lv_buttonmatrix_t*)o)->button_areas[b];
  a = { a.x1 + k.x1, a.y1 + k.y1, a.x1 + k.x2, a.y1 + k.y2 };
  return true;
}
// The value of the slider the keys are on, -1 without one.
int sliderAt() {
  lv_obj_t* o = litIn(lv_layer_top());
  if (!o) o = litIn(lv_screen_active());
  if (!o) return -1;
  if (lv_obj_check_type(o, &lv_slider_class)) return lv_slider_get_value(o);
  for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++)
    if (lv_obj_check_type(lv_obj_get_child(o, i), &lv_slider_class)) return lv_slider_get_value(lv_obj_get_child(o, i));
  return -1;
}
bool frame() { lv_area_t a; return frameArea(a); }
bool on(const std::string& what) {
  int x, y;
  lv_area_t a;
  if (!frameArea(a) || !where(what, x, y)) return false;
  return x >= a.x1 && x <= a.x2 && y >= a.y1 && y <= a.y2;
}
// What the line of keys (at the bottom, or over the keyboard's) says they do.
bool hinted(lv_obj_t* o, const char* what) {
  if (lv_obj_is_hidden(o)) return false;
  if (lv_obj_check_type(o, &lv_label_class) && !strcmp(lv_label_get_text(o), what)) return true;
  for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) if (hinted(lv_obj_get_child(o, i), what)) return true;
  return false;
}
bool hinted(const char* what) { return hinted(lv_layer_sys(), what); }
// The key `k` of the keyboard filled from its left end: OK is held on it.
bool filled(const char* k) {
  int x, y;
  if (!where(k, x, y, true)) return false;
  const uint16_t c = display.px[y * SimLcdDisplay::W + x - 11];   // 565: the accent
  return c >> 11 > 25 && (c >> 5 & 63) > 30 && (c & 31) < 10;
}
// The frame led to it: towards it while it's in view, else on down the page.
// `matrix`: a key of a keyboard, not a label.
void goTo(const std::string& what, bool matrix = false) {
  for (int i = 0; i < 60; i++) {
    int x, y;
    lv_area_t a;
    ASSERT_TRUE(frameArea(a)) << "nothing lit on " << screen();
    if (!where(what, x, y, matrix)) { key(DOWN); continue; }
    if (x >= a.x1 && x <= a.x2 && y >= a.y1 && y <= a.y2) return;
    key(y > a.y2 ? DOWN : y < a.y1 ? UP : x > a.x2 ? RIGHT : LEFT);
  }
  FAIL() << "the frame doesn't reach '" << what << "' on " << screen();
}
void goToKey(const std::string& k) { goTo(k, true); }
// The same on a page whose first rows only say something: down to one to be on.
void goDownTo(const std::string& what) {
  for (int i = 0; i < 10 && !frame(); i++) key(DOWN);
  goTo(what);
}
}  // namespace

TEST(LvglKeys, PowerButtonLocksAndWakes) {
  with("power short", [] {
    power(200);
    EXPECT_FALSE(lit());
    EXPECT_TRUE(isLocked());
    key(OK);   // a pocket
    EXPECT_FALSE(lit());
    power(200);
    EXPECT_TRUE(lit());
    EXPECT_TRUE(isLocked());
    shot("x2-lock");
    // OK let go too soon leaves it locked; held, it opens.
    key(OK, 300);
    EXPECT_TRUE(isLocked());
    key(OK, 1300);
    EXPECT_FALSE(isLocked());
  });
}

TEST(LvglKeys, PowerMenu) {
  with("power menu", [] {
    power(1500);
    EXPECT_TRUE(there("Power off"));
    EXPECT_TRUE(there("Restart"));
    shot("x2-power-menu");
    pass(1000, 20);
    EXPECT_TRUE(there("Power off")) << "stays once the button is let go";
    power(200);
    EXPECT_FALSE(there("Power off")) << "a short press puts it away";
    EXPECT_TRUE(lit());
    power(1500);
    key(RETURN);
    EXPECT_FALSE(there("Power off"));
    // From the dark, locked: it comes up all the same.
    power(200);
    EXPECT_FALSE(lit());
    power(1500);
    EXPECT_TRUE(lit());
    EXPECT_TRUE(there("Power off"));
    pass(16000, 50);
    EXPECT_FALSE(there("Power off")) << "goes by itself";
  });
}

TEST(LvglKeys, SettingsWithKeysOnly) {
  with("keys settings", [] {
    openScreen("home");
    key(DOWN);
    ASSERT_TRUE(frame()) << "the first key brings the frame";
    shot("x2-home");
    openScreen("settings");
    goTo("Display");
    shot("x2-settings");
    key(OK);
    ASSERT_EQ(screen(), "settings-page");
    EXPECT_TRUE(on("Brightness")) << "a slider by its row";
    shot("x2-display");
    goTo("Lock screen");
    shot("x2-switch");
    key(RETURN);
    ASSERT_EQ(screen(), "settings");
    EXPECT_TRUE(on("Display")) << "back where it was left";
    key(RETURN, 1000);
    EXPECT_EQ(screen(), "home");
  });
}

// A message written and sent, letter by letter.
TEST(LvglKeys, AMessageWithKeysOnly) {
  with("keys message", [] {
    FakeNode ann(431, "Ann");
    ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
    openScreen("home");
    key(DOWN);
    open(ann, "Ann");
    shot("x2-node");
    openScreen("chats");
    key(DOWN);
    shot("x2-chats");
    openScreen("map");
    key(DOWN);
    shot("x2-map");
    openScreen("contacts");
    goTo("Ann");
    key(OK);
    ASSERT_EQ(screen(), "thread");
    pass(300, 20);
    shot("x2-thread");
    key(OK);   // the field: its keyboard, the frame on it
    pass(300, 20);
    shot("x2-keyboard");
    goToKey("o");
    key(OK);
    goToKey("k");
    shot("x2-typing");
    key(OK);
    EXPECT_EQ(cli("compose"), "> ok");
    goToKey(LV_SYMBOL_OK);
    key(OK);
    EXPECT_TRUE(there("ok")) << "sent";
    shot("x2-sent");
  });
}

// Down a conversation every message is stood on, then the field: the line with
// "New" pushed the one under it out of sight, and the field came sooner.
TEST(LvglKeysUi, EveryMessageInAConversation) {
  for (int unread = 0; unread <= 3; unread++) {
    with(("keys ui thread " + std::to_string(unread)).c_str(), [&] {
      sim_keys_ui(1);
      FakeNode ann(431, "Ann");
      ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
      const int N = 9;
      auto text = [](int i) { return "msg" + std::to_string(i) + (i % 3 == 1 ? " a longer one, to the second line of its bubble and on to the third, as they come" : ""); };
      auto say = [&](int i) { ann.dm(text(i).c_str(), deviceTime() + i); pass(1500, 50); };
      auto enter = [&] {
        pass(7000, 50);   // the banner gone
        hook("screen on");
        openScreen("chats");
        pass(300, 20);
        goTo("Ann");
        key(OK);
        ASSERT_EQ(screen(), "thread");
        pass(400, 20);
      };
      for (int i = 0; i < N - unread; i++) say(i);
      enter();
      openScreen("home");
      for (int i = N - unread; i < N; i++) say(i);
      enter();
      if (unread) EXPECT_TRUE(there("New"));
      auto at = [&] { for (int i = 0; i < N; i++) if (on(text(i))) return i; return -1; };
      for (int i = 0; i < 40 && at() != 0; i++) key(UP);
      ASSERT_EQ(at(), 0) << "up to the first";
      for (int i = 1; i < N; i++) {
        key(DOWN);
        if (i == N - 1) shot(("k-thread-last-" + std::to_string(unread)).c_str());
        EXPECT_EQ(at(), i) << unread << " unread";
      }
      key(DOWN);
      lv_obj_t* f = litIn(lv_screen_active());
      EXPECT_TRUE(f && lv_obj_check_type(f, &lv_textarea_class)) << "the field";
      for (int i = N - 1; i >= 0; i--) {
        key(UP);
        EXPECT_EQ(at(), i) << unread << " unread, back up";
      }
    });
  }
}

// One longer than the page is read to its end, then the next one; back up, from
// its end to its beginning.
TEST(LvglKeysUi, AMessageLongerThanThePage) {
  with("keys ui long message", [] {
    sim_keys_ui(1);
    FakeNode ann(431, "Ann");
    ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
    std::string tall = "tall";
    for (int i = 0; i < 26; i++) tall += "\n" + std::to_string(i);
    ann.dm("before", deviceTime());
    pass(1500, 50);
    ann.dm(tall, deviceTime() + 1);
    pass(1500, 50);
    ann.dm("after", deviceTime() + 2);
    pass(9000, 50);
    hook("screen on");
    openScreen("chats");
    pass(300, 20);
    goTo("Ann");
    key(OK);
    ASSERT_EQ(screen(), "thread");
    pass(400, 20);
    lv_area_t a, c;
    auto see = [&] {   // the thing lit, and the page it lies on
      ASSERT_TRUE(frameArea(a));
      lv_obj_t* o = litIn(lv_screen_active());
      while ((o = lv_obj_get_parent(o)) && !(lv_obj_is_scrollable(o) && lv_obj_get_scroll_top(o) + lv_obj_get_scroll_bottom(o) > 0)) {}
      ASSERT_NE(o, nullptr);
      lv_obj_get_content_coords(o, &c);
    };
    for (int i = 0; i < 40 && !on("before"); i++) key(UP);
    ASSERT_TRUE(on("before"));
    key(DOWN);
    see();
    ASSERT_GT(lv_area_get_height(&a), 2 * lv_area_get_height(&c));
    EXPECT_NEAR(a.y1, c.y1, 2) << "its beginning";
    shot("k-thread-tall-top");
    int end = a.y2, presses = 0;
    while (a.y2 > c.y2 && presses < 30) {
      key(DOWN);
      see();
      EXPECT_LT(a.y2, end) << "on, by every press";
      EXPECT_GT(a.y2, end - lv_area_get_height(&c)) << "nothing passed over";
      end = a.y2;
      presses++;
    }
    shot("k-thread-tall-end");
    EXPECT_GT(presses, 3);
    key(DOWN);
    EXPECT_TRUE(on("after"));
    key(UP);
    see();
    EXPECT_NEAR(a.y2, c.y2, 2) << "back on it, at its end";
    int back = 0;
    while (a.y1 < c.y1 && back++ < 30) { key(UP); see(); }
    EXPECT_EQ(back, presses);
    key(UP);
    EXPECT_TRUE(on("before"));
    sim_keys(DOWN);   // held: through it all, to the field
    pass(5000, 20);
    sim_keys(0);
    pass(500, 20);
    lv_obj_t* o = litIn(lv_screen_active());
    EXPECT_TRUE(o && lv_obj_check_type(o, &lv_textarea_class)) << "the field";
  });
}

TEST(LvglKeys, HomePagesAndQuickPanel) {
  with("keys home", [] {
    openScreen("home");
    key(DOWN);
    for (int i = 0; i < 6 && !there("Settings"); i++) key(RIGHT);
    shot("x2-apps");
    goTo("Settings");
    key(OK);
    EXPECT_EQ(screen(), "settings");
    key(RETURN);
    EXPECT_EQ(screen(), "home");
    EXPECT_TRUE(on("Settings"));
    for (int i = 0; i < 6 && !there("Bluetooth"); i++) key(UP);
    for (int i = 0; i < 8 && !there("Lock"); i++) key(RIGHT);
    EXPECT_TRUE(there("Lock"));
    shot("x2-quick");
    key(RETURN);
    EXPECT_FALSE(there("Lock"));
  });
}

// One panel from the top of every screen: the switches, the screen's options, the brightness.
TEST(LvglKeysUi, OnePanelFromTheTop) {
  with("one panel", [] {
    sim_keys_ui(1);
    for (int pl = 0; pl < 2; pl++) {
      inPolish(pl);
      const std::string to = pl ? "-pl" : "-en";
      for (const char* s : { "home", "chats", "nearby", "settings", "gps", "clock", "diag" }) {
        openScreen("home");
        openScreen(s);
        pass(600, 20);
        const auto name = [] { return hinted("switch") || hinted("przełącz"); };   // what OK does there
        for (int i = 0; i < 8 && !name(); i++) key(UP);
        EXPECT_TRUE(name()) << s << ": on the first switch";
        pass(400, 20);
        whole();
        shot("panel-" + std::string(s) + to);
        key(RETURN);
        EXPECT_FALSE(name()) << s;
        EXPECT_EQ(screen(), s);
      }
      // OK held: on the first option.
      openScreen("settings");
      key(OK, 700);
      openScreen("nearby");
      pass(600, 20);
      key(OK, 700);
      pass(400, 20);
      EXPECT_FALSE(there("Bluetooth"));
      shot("panel-held" + to);
      key(UP);
      shot("panel-up" + to);
      key(RETURN);
    }
    // Down from the switches: the brightness, changed where it is.
    inPolish(0);
    openScreen("gps");
    for (int i = 0; i < 8 && !there("Bluetooth"); i++) key(UP);
    const std::string bright = cli("get display.brightness");
    key(DOWN);
    shot("panel-bright");
    for (int i = 0; i < 12; i++) key(LEFT);
    EXPECT_NE(cli("get display.brightness"), bright);
    key(LEFT, 9000);
    EXPECT_EQ(sliderAt(), 1) << "as dark as it goes";
    shot("panel-bright-min");
    key(RIGHT, 9000);
    EXPECT_EQ(sliderAt(), 100);
    shot("panel-bright-max");
    key(LEFT, 9000);
    key(RIGHT);
    EXPECT_EQ(sliderAt(), 2) << "a little at a time there";
    EXPECT_EQ(screen(), "gps");
    key(RETURN);
    // A switch switches, and stays in place; held, it opens its settings.
    openScreen("gps");
    for (int i = 0; i < 8 && !there("Bluetooth"); i++) key(UP);
    key(RIGHT);
    EXPECT_TRUE(there("WiFi"));
    key(RIGHT);
    const std::string was = cli("get gps");
    key(OK);
    pass(500, 20);
    EXPECT_NE(cli("get gps"), was);
    EXPECT_EQ(screen(), "gps");
    key(LEFT);
    key(OK, 900);
    pass(500, 20);
    EXPECT_EQ(screen(), "wifi");
  });
}

// Return with the side button: a screenshot, and neither does its own thing.
TEST(LvglKeys, Screenshot) {
  with("keys shot", [] {
    openScreen("settings");
    key(DOWN);
    sim_keys(RETURN);
    pass(100, 20);
    power(200);
    sim_keys(0);
    pass(300, 20);
    EXPECT_TRUE(lit());
    EXPECT_EQ(screen(), "settings");
    EXPECT_EQ(filesIn("/screenshots"), 1);
  });
}

// The side button held calls SOS with nothing else to press; with Return it is
// the way to switch off.
// The swatches of the accent: a colour a little lighter said nothing, so the
// grey is round the one the keys are on, and the colour stays as it is.
TEST(LvglKeysUi, AccentSwatches) {
  with("accent swatches", [] {
    sim_keys_ui(1);
    openScreen("settings");
    goTo("Display");
    key(OK);
    lv_obj_t* b = nullptr;
    auto swatch = [&] {   // the lit thing, when it is a cell with a round colour on it
      b = litIn(lv_screen_active());
      lv_obj_t* s = b && lv_obj_get_child_count(b) == 1 ? lv_obj_get_child(b, 0) : nullptr;
      return s && lv_obj_get_width(s) == 32 && lv_obj_get_style_radius(s, LV_PART_MAIN) == LV_RADIUS_CIRCLE ? s : nullptr;
    };
    for (int i = 0; i < 25 && !swatch(); i++) key(DOWN);
    ASSERT_NE(swatch(), nullptr);
    whole();
    shot("x2-accent-first");
    lv_obj_t* left = b;
    sim_keys(RIGHT);
    for (int i = 0; i < 5 && b == left; i++) { pass(20, 20); swatch(); }
    ASSERT_NE(b, left);
    EXPECT_EQ(lv_obj_get_style_bg_opa(left, LV_PART_MAIN), LV_OPA_TRANSP) << "gone at once, not fading behind it";
    EXPECT_EQ(lv_obj_get_style_bg_opa(b, LV_PART_MAIN), LV_OPA_COVER);
    pass(40, 20);
    EXPECT_EQ(lv_obj_get_style_bg_opa(left, LV_PART_MAIN), LV_OPA_TRANSP);
    sim_keys(0);
    pass(500, 20);
    key(RIGHT);
    lv_obj_t* s = swatch();
    ASSERT_NE(s, nullptr);
    EXPECT_GT(lv_obj_get_width(b), 38);
    const lv_color_t round = lv_obj_get_style_bg_color(b, LV_PART_MAIN), c = lv_obj_get_style_bg_color(s, LV_PART_MAIN);
    EXPECT_EQ(lv_obj_get_style_bg_opa(b, LV_PART_MAIN), LV_OPA_COVER);
    EXPECT_LT(abs(round.red - round.blue), 20) << "grey round it";
    EXPECT_GT(LV_MAX3(c.red, c.green, c.blue), LV_MIN3(c.red, c.green, c.blue) + 60) << "its own colour";
    shot("x2-accent-third");
    key(OK);
    whole();
    shot("x2-accent-taken");
    s = swatch();
    ASSERT_NE(s, nullptr) << "still there after the page is built again";
    EXPECT_EQ(lv_obj_get_child_count(s), 1u) << "on the one taken, with its tick";
  });
}

TEST(LvglKeysUi, SosByTheSideButton) {
  for (bool polish : { false, true }) {
    const std::string pre = polish ? "x2-pl" : "x2";
    const char* off = "Restart";   // of the power menu; the other view names Power off too
    const char* keep = polish ? "Trzymaj dalej, by wysłać SOS" : "Keep holding to send SOS";
    const char* in = polish ? "SOS za" : "SOS in";
    with(polish ? "side sos pl" : "side sos", [&] {
      inPolish(polish);
      sim_keys_ui(1);
      EXPECT_EQ(cli("set sos on"), "OK");
      // Sent to nobody yet: the power menu.
      sim_power_button(1);
      pass(1300, 20);
      EXPECT_TRUE(there(off));
      EXPECT_FALSE(there(keep));
      sim_power_button(0);
      pass(300, 20);
      EXPECT_TRUE(there(polish ? "SOS nie ma jeszcze odbiorcy" : "SOS has nobody to go to yet")) << "why";
      whole();
      shot((pre + "-side-nobody").c_str());
      key(DOWN); key(DOWN); key(OK);
      EXPECT_EQ(screen(), "sos") << "to choose them";
      ASSERT_EQ(cli("set sos.channels Public"), "OK");

      openScreen("settings");
      sim_power_button(1);
      pass(2200, 20);
      EXPECT_TRUE(there(keep));
      EXPECT_FALSE(there(off));
      whole();
      shot((pre + "-side-hold").c_str());
      sim_power_button(0);
      pass(500, 20);
      EXPECT_FALSE(there(keep)) << "let go in time";
      EXPECT_FALSE(there(in));
      EXPECT_TRUE(lit());

      power(3300);
      EXPECT_TRUE(there(in)) << "nothing else to press";
      shot((pre + "-side-count").c_str());
      power(200);
      EXPECT_FALSE(there(in)) << "a press ends it";
      EXPECT_EQ(screen(), "settings");

      // Return with it, and the screen off or locked.
      power(200);
      EXPECT_FALSE(lit());
      power(3300);
      EXPECT_TRUE(there(in));
      key(RETURN);
      EXPECT_FALSE(there(in));
      key(OK, 1600);
      EXPECT_FALSE(isLocked());
      openScreen("settings");
      for (bool first : { true, false }) {   // whichever goes down first
        if (first) sim_keys(RETURN); else sim_power_button(1);
        pass(first ? 100 : 1500, 20);
        if (first) sim_power_button(1); else sim_keys(RETURN);
        pass(1500, 20);
        EXPECT_TRUE(there(off));
        EXPECT_FALSE(there(keep));
        if (first) { whole(); shot((pre + "-side-off").c_str()); }
        sim_keys(0);
        pass(100, 20);
        sim_power_button(0);
        pass(1000, 20);
        EXPECT_TRUE(there(off)) << "it stays to be picked from";
        EXPECT_FALSE(there(in));
        key(RETURN);
        EXPECT_FALSE(there(off));
      }
      EXPECT_EQ(filesIn("/screenshots"), 0);

      // The red button of its settings, with the keys on it.
      openScreen("sos");
      shot((pre + "-sos-page").c_str());
      goDownTo(polish ? "Wyślij SOS" : "Send SOS");
      shot((pre + "-sos-page2").c_str());
      lv_obj_t* b = litIn(lv_screen_active());
      ASSERT_NE(b, nullptr);
      const lv_color_t c = lv_obj_get_style_bg_color(b, LV_PART_MAIN);
      EXPECT_GT(c.red, c.blue + 60) << "red, not grey";
      shot((pre + "-sos-red").c_str());
      key(UP);
      shot((pre + "-sos-red-not").c_str());
    });
  }
}

// The PIN set or taken off from a computer while the screen is locked: the
// card on it changes with it (a keypad for a PIN that is gone opened to nothing).
TEST(LvglLock, PinChangedWhileLocked) {
  with("pin while locked", [] {
    power(200);
    power(200);
    EXPECT_FALSE(there("Enter PIN"));
    cli("set lock.pin 4826");
    pass(2500, 20);
    EXPECT_TRUE(there("Enter PIN"));
    EXPECT_TRUE(isLocked());
    cli("set lock.pin ");
    pass(2500, 20);
    EXPECT_FALSE(there("Enter PIN"));
    EXPECT_TRUE(isLocked());
    key(OK);          // brings the frame, to the slide
    key(OK, 1300);
    EXPECT_FALSE(isLocked());
  });
}

// Laid out for the keys, as on a board with no touch panel (keysUi()): every
// screen's look, in both languages, and a value changed on its row.
TEST(LvglKeysUi, Screens) {
  for (bool polish : { false, true }) {
    with(polish ? "keys ui pl" : "keys ui", [&] {
      const std::string pre = polish ? "k-pl-" : "k-";
      inPolish(polish);
      sim_keys_ui(1);
      FakeNode ann(431, "Ann");
      ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
      openScreen("home");
      pass(500, 20);
      EXPECT_FALSE(frame()) << "the clock rests: nothing lit";
      shot((pre + "home").c_str());
      for (const char* s : { "chats", "nearby", "contacts", "settings", "gps", "clock", "diag", "bot", "gallery", "sos", "compass", "map" }) {
        openScreen(s);
        pass(600, 20);
        if (strcmp(s, "settings")) key(DOWN);
        shot((pre + s).c_str());
      }
    });
  }
}

TEST(LvglKeysUi, ValuesAndTabs) {
  with("keys ui values", [] {
    sim_keys_ui(1);
    openScreen("home");
    openScreen("settings");
    pass(300, 20);
    goTo("Display");
    key(OK);
    ASSERT_EQ(screen(), "settings-page");
    goTo("Screen off after");
    shot("k-display");
    const std::string was = cli("get display.off");
    key(RIGHT);
    EXPECT_NE(cli("get display.off"), was) << "Right: the next value, no list";
    key(LEFT);
    EXPECT_EQ(cli("get display.off"), was);
    goTo("Wake on message");
    key(LEFT);
    shot("k-switch-off");
    key(RIGHT);
    shot("k-switch-on");
    goTo("Screen off after");
    key(OK);
    shot("k-list");
    key(RETURN);
    openScreen("clock");
    pass(300, 20);
    shot("k-tab-0");
    key(RIGHT);
    shot("k-tab-1");
  });
}

// Two presses a letter (ui-lvgl/KeyPad.h): the group, then the letter in it.
TEST(LvglKeysUi, Writing) {
  for (bool polish : { false, true }) {
    with(polish ? "keys ui write pl" : "keys ui write", [&] {
      const std::string pre = polish ? "k-pl-" : "k-";
      inPolish(polish);
      sim_keys_ui(1);
      the_mesh.getNodePrefs()->keyboard_type = 1;
      FakeNode ann(431, "Ann");
      ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
      openScreen("home");
      openScreen("contacts");
      goTo("Ann");
      key(OK);
      ASSERT_EQ(screen(), "thread");
      pass(300, 20);
      shot((pre + "thread").c_str());
      key(OK);
      pass(300, 20);
      auto is = [](const char* t) { EXPECT_EQ(cli("compose"), std::string("> ") + t); };
      shot((pre + "pad").c_str());
      key(UP, 700);                   // a capital
      shot((pre + "pad-shift").c_str());
      key(OK); shot((pre + "pad-group").c_str()); key(UP);
      is("K");
      key(RIGHT); key(UP);            // and small again
      is("Ko");
      key(DOWN); key(DOWN, 700);      // z held: its accents
      shot((pre + "pad-accents").c_str());
      key(LEFT);
      is(polish ? "Koż" : "Koź");
      key(RETURN);
      is("Ko");
      key(OK); key(OK);               // a space
      key(UP); key(LEFT);
      is("Ko b");
      key(LEFT, 700);                 // the word
      is("Ko ");
      key(DOWN, 700);                 // digits
      shot((pre + "pad-digits").c_str());
      key(LEFT); key(UP);
      is("Ko 1");
      key(DOWN, 700); shot((pre + "pad-words").c_str());   // {loc}, {time}...
      key(DOWN, 700); shot((pre + "pad-symbols").c_str()); key(DOWN, 700);
      key(RIGHT, 700);                // the cursor, before the 1
      shot((pre + "pad-cursor").c_str());
      key(LEFT); key(OK);
      key(UP); key(UP);
      is("Ko a1");
      key(UP); key(RETURN);           // back to the groups, nothing deleted
      is("Ko a1");
      key(OK, 700);
      EXPECT_TRUE(there("Ko a1")) << "sent";
      is("");
      shot((pre + "pad-sent").c_str());
      key(OK);
      pass(300, 20);
      key(RETURN);                    // nothing to delete: put away
      pass(300, 20);
      ASSERT_TRUE(frame());
      EXPECT_EQ(screen(), "thread");
      shot((pre + "pad-away").c_str());
    });
  }
}

// The same on the keyboard everyone knows (ui-lvgl/KeyGrid.h), the one there
// unless the other is chosen: the arrows walk over its keys.
TEST(LvglKeysUi, WritingQwerty) {
  for (bool polish : { false, true }) {
    with(polish ? "keys ui grid pl" : "keys ui grid", [&] {
      const std::string pre = polish ? "k-pl-" : "k-";
      inPolish(polish);
      sim_keys_ui(1);
      FakeNode ann(431, "Ann");
      ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
      openScreen("home");
      openScreen("contacts");
      goTo("Ann");
      key(OK);
      ASSERT_EQ(screen(), "thread");
      pass(300, 20);
      key(OK);
      pass(300, 20);
      auto is = [](const char* t) { EXPECT_EQ(cli("compose"), std::string("> ") + t); };
      goToKey(LV_SYMBOL_UP);
      key(OK);                        // a capital
      shot((pre + "grid-shift").c_str());
      goToKey("K"); key(OK);
      goToKey("o"); key(OK);          // and small again
      is("Ko");
      goToKey("z");
      EXPECT_EQ(hinted("type"), !polish);   // the words offered (Polish has some for it) are in its place
      EXPECT_EQ(hinted("delete"), !polish);
      EXPECT_FALSE(hinted("wpisz"));
      sim_keys(OK);                   // its accents, said while it is held
      pass(300, 20);
      EXPECT_EQ(hinted("ź ż ž"), !polish);
      EXPECT_TRUE(filled("z")) << "the key fills on the way there";
      shot((pre + "grid-holding").c_str());
      sim_keys(0);
      pass(100, 20);
      key(RETURN);                    // (let go too soon: a z)
      key(OK, 700);
      EXPECT_TRUE(hinted(polish ? "wstecz" : "back"));
      EXPECT_FALSE(filled("z"));
      shot((pre + "grid-accents").c_str());
      key(OK);
      is(polish ? "Koż" : "Koź");
      key(RETURN);
      is("Ko");
      goToKey("1#"); key(OK);         // digits and signs
      shot((pre + "grid-digits").c_str());
      goToKey("7"); key(OK);
      is("Ko7");
      for (int i = 0; i < 4; i++) key(DOWN);
      goToKey(LV_SYMBOL_OK);
      shot((pre + "grid-ok").c_str());
      key(OK);
      EXPECT_TRUE(there("Ko7")) << "sent";
      is("");
      key(OK);
      pass(300, 20);
      key(RETURN, 700);               // held: put away
      pass(300, 20);
      ASSERT_TRUE(frame());
      EXPECT_EQ(screen(), "thread");
    });
  }
}

// The arrows move the map, a wheel under OK has what the buttons did.
TEST(LvglKeysUi, Map) {
  for (bool polish : { false, true }) {
    with(polish ? "keys ui map pl" : "keys ui map", [&] {
      const std::string pre = polish ? "k-pl-" : "k-";
      inPolish(polish);
      sim_keys_ui(1);
      openScreen("home");
      openScreen("map");
      pass(500, 20);
      EXPECT_FALSE(there(LV_SYMBOL_BARS)) << "no buttons on it";
      const std::string at = hook("map");
      key(RIGHT);
      EXPECT_NE(hook("map"), at);
      key(LEFT);
      EXPECT_EQ(hook("map"), at);
      shot((pre + "map-pan").c_str());
      key(OK);
      shot((pre + "map-wheel").c_str());
      EXPECT_TRUE(there(LV_SYMBOL_BARS));
      EXPECT_FALSE(there(polish ? "Brak mapy" : "No map on the SD card")) << "nothing sticks out from under it";
      key(UP);
      EXPECT_NE(hook("map"), at) << "closer";
      key(DOWN);
      EXPECT_EQ(hook("map"), at);
      key(RETURN);
      EXPECT_FALSE(there(LV_SYMBOL_BARS));
      EXPECT_EQ(screen(), "map");
      key(OK, 800);                   // that spot
      shot((pre + "map-spot").c_str());
      EXPECT_TRUE(there(polish ? "To miejsce" : "This spot"));
      key(RETURN);
      key(OK); key(RIGHT);
      EXPECT_TRUE(there(polish ? "Narzędzia mapy" : "Map tools"));
      shot((pre + "map-tools").c_str());
      key(RETURN);
      key(OK); key(OK);
      EXPECT_TRUE(there(polish ? "Punkty" : "Waypoints"));
      shot((pre + "map-places").c_str());
      key(RETURN);
      key(RETURN);
      EXPECT_NE(screen(), "map");
    });
  }
}

// A number wheel: OK, then Up and Down; sideways to the next one.
TEST(LvglKeysUi, ClockWheels) {
  with("keys ui clock", [] {
    sim_keys_ui(1);
    openScreen("clock");
    pass(300, 20);
    shot("k-wheel-0");
    key(DOWN);
    shot("k-wheel-1");
    key(OK);
    key(DOWN); key(DOWN);
    shot("k-wheel-2");
    key(RIGHT); key(UP);
    shot("k-wheel-3");
    pass(700, 20);
    EXPECT_TRUE(cli("get alarm.time").find("02:59") != std::string::npos) << cli("get alarm.time");
    key(OK);
    key(DOWN);
    shot("k-wheel-4");
  });
}

// Home: what's new under the clock, the apps arranged without a finger.
TEST(LvglKeysUi, Home) {
  for (bool polish : { false, true }) {
    with(polish ? "keys ui home pl" : "keys ui home", [&] {
      const std::string pre = polish ? "k-pl-" : "k-";
      inPolish(polish);
      sim_keys_ui(1);
      FakeNode ann(431, "Ann");
      ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
      openScreen("home");
      pass(300, 20);
      ann.dm("By the hut, waiting for you");
      pass(8000, 50);
      shot((pre + "home-news").c_str());
      ASSERT_TRUE(there("By the hut, waiting for you"));
      EXPECT_TRUE(on("Ann")) << "the newest first";
      FakeNode bob(432, "Bob");
      ASSERT_EQ(bob.add(ADV_CHAT), RESP_OK);
      bob.dm("On my way");
      pass(8000, 50);
      shot((pre + "home-news-two").c_str());
      whole();
      bob.remove();
      ann.dm("By the hut, waiting for you");
      pass(8000, 50);
      goTo("Ann");
      key(OK);
      EXPECT_EQ(screen(), "thread");
      key(RETURN);
      EXPECT_EQ(screen(), "home") << "opened from Home: not through Messages";
      key(RETURN);
      pass(1500, 50);
      EXPECT_FALSE(there("By the hut, waiting for you")) << "read: the fields again";
      for (int i = 0; i < 6 && !there(polish ? "Ustawienia" : "Settings"); i++) key(RIGHT);
      shot((pre + "home-apps").c_str());
      whole();
      goTo(polish ? "Ustawienia" : "Settings");
      key(OK, 900);                   // arranging
      pass(300, 20);
      shot((pre + "home-edit").c_str());

      const std::string icon = polish ? "Ustawienia" : "Settings";
      EXPECT_TRUE(on(icon));
      key(OK, 700);                   // in hand
      key(RIGHT); key(DOWN); key(LEFT);
      shot((pre + "home-carry").c_str());
      EXPECT_TRUE(on(icon)) << "the frame goes with it";
      key(OK);                        // put down
      key(LEFT);
      key(OK);                        // hidden
      shot((pre + "home-hidden").c_str());
      key(RETURN);
      pass(400, 20);
      EXPECT_EQ(screen(), "home");
      shot((pre + "home-arranged").c_str());
    });
  }
}

// What draws something of its own takes the arrows after OK: the battery's
// curve, a chart. And a map area to download, picked corner by corner.
TEST(LvglKeysUi, CurveChartAndArea) {
  for (bool polish : { false, true }) {
    with(polish ? "keys ui own pl" : "keys ui own", [&] {
      const std::string pre = polish ? "k-pl-" : "k-";
      inPolish(polish);
      sim_keys_ui(1);
      openScreen("battery");
      pass(500, 20);
      const std::string was = cli("get batt.curve");
      key(OK);
      EXPECT_TRUE(frame());
      key(RIGHT);
      key(UP); key(UP);
      shot((pre + "curve").c_str());
      key(RETURN);
      EXPECT_EQ(screen(), "battery") << "Return gives the arrows back first";
      EXPECT_NE(cli("get batt.curve"), was) << was;
      key(RETURN);
      EXPECT_NE(screen(), "battery");
      openScreen("diag");
      pass(500, 20);
      key(RIGHT);
      pass(500, 20);
      key(DOWN);
      key(OK);
      key(LEFT);
      shot((pre + "chart").c_str());
      key(RETURN);
      openScreen("map");
      pass(500, 20);
      key(OK); key(RIGHT);
      goTo(polish ? "Obszary map" : "Map areas");
      key(OK);
      goTo(polish ? "Nowy obszar" : "New area");
      key(OK);
      pass(300, 20);
      // One corner under the cross, then the opposite one.
      const char* first = polish ? "Ustaw krzyżyk na jednym rogu" : "Put the cross on one corner";
      const char* second = polish ? "Teraz przeciwległy róg" : "Now on the opposite corner";
      EXPECT_TRUE(there(first));
      shot((pre + "area-1").c_str());
      key(OK, 800);                   // held: closer
      EXPECT_TRUE(there(polish ? "bliżej" : "closer"));
      EXPECT_FALSE(there(first)) << "the wheel alone on the map";
      shot((pre + "area-wheel").c_str());
      key(UP);
      key(RETURN);
      EXPECT_TRUE(there(first));
      key(OK);
      EXPECT_TRUE(there(second));
      key(OK);
      EXPECT_TRUE(there(second)) << "nothing framed yet";
      key(RIGHT, 700); key(DOWN, 500);
      pass(500, 20);
      shot((pre + "area-2").c_str());
      key(LEFT, 1500);                // past the first corner: the frame turns over
      pass(500, 20);
      shot((pre + "area-2-left").c_str());
      const std::string at = hook("map");
      key(OK);
      pass(400, 20);
      ASSERT_TRUE(frame()) << "on its buttons";
      whole();
      shot((pre + "area-bar").c_str());
      key(RETURN);                    // the second corner again, where it was
      EXPECT_TRUE(there(second));
      EXPECT_EQ(hook("map"), at);
      EXPECT_FALSE(frame());
      key(RETURN);
      EXPECT_TRUE(there(first));
      key(RETURN);                    // put away before the map is left
      EXPECT_FALSE(there(first));
      EXPECT_EQ(screen(), "map");
      key(RETURN);
      EXPECT_NE(screen(), "map");
    });
  }
}

// Each place that asks for text: the field in view above the letters.
TEST(LvglKeysUi, FieldsAboveTheLetters) {
  for (bool pad : { false, true }) with(pad ? "keys ui fields pad" : "keys ui fields", [pad] {
    sim_keys_ui(1);
    the_mesh.getNodePrefs()->keyboard_type = pad;
    auto clear = [pad](const char* name) {
      pass(400, 20);
      shot((std::string(name) + (pad ? "-pad" : "")).c_str());
      struct Seen { lv_obj_t *field, *pad; } s = {};
      for (lv_obj_t* root : { lv_screen_active(), lv_layer_top() })
        lv_obj_tree_walk(root, [](lv_obj_t* o, void* u) -> lv_obj_tree_walk_res_t {
          Seen* s = (Seen*)u;
          if (!lv_obj_is_visible(o)) return LV_OBJ_TREE_WALK_SKIP_CHILDREN;
          if (lv_obj_check_type(o, &lv_keyboard_class)) { s->pad = o; s->field = lv_keyboard_get_textarea(o); return LV_OBJ_TREE_WALK_SKIP_CHILDREN; }
          return LV_OBJ_TREE_WALK_NEXT;
        }, &s);
      ASSERT_NE(s.pad, nullptr) << name << ": no letters on " << screen();
      lv_area_t f, p;
      lv_obj_get_coords(s.field, &f);
      lv_obj_get_coords(s.pad, &p);
      EXPECT_LE(f.y2, p.y1) << name;
      EXPECT_GE(f.y1, 16) << name;
      whole();
    };
    openScreen("settings");
    pass(300, 20);
    key(OK);
    clear("k-f-name");
    openScreen("map");
    pass(300, 20);
    key(OK); key(OK); goTo("Coordinates"); key(OK);
    clear("k-f-coords");
    openScreen("radio");
    pass(300, 20);
    goTo("Frequency"); pass(300, 20); shot("k-f-radio0"); key(OK);
    clear("k-f-freq");
    openScreen("wifi");
    pass(600, 20);
    shot("k-f-wifi0");
    openScreen("quick");
    pass(300, 20);
    key(OK);
    pass(300, 20);
    clear("k-f-quick");
    if (pad) {
      key(DOWN, 600); key(DOWN, 600);
      pass(200, 20);
      shot("k-f-words");
      key(RIGHT);
      pass(100, 20);
      shot("k-f-words2");
      EXPECT_TRUE(there("OK{temp}"));
    }
    key(RETURN, 700);
    openScreen("bot");
    pass(300, 20);
    goTo("Reply"); key(OK);
    clear("k-f-bot");
    key(RETURN, 700);
    openScreen("chats");
    pass(300, 20);
    for (int i = 0; i < 4 && !there("Add channel"); i++) key(UP);   // in the options
    goTo("Add channel"); key(OK);
    pass(300, 20);
    shot("k-f-chan0");
    key(OK);
    clear("k-f-channel");
  });
}

// The words offered over the keys (ui-lvgl/Suggest.h): Up from the top row to
// them, OK puts one in with a space.
TEST(LvglKeysUi, WordsOffered) {
  for (bool polish : { false, true }) {
    with(polish ? "keys ui words pl" : "keys ui words", [&] {
      const std::string pre = polish ? "k-pl-" : "k-";
      inPolish(polish);
      sim_keys_ui(1);
      FakeNode ann(431, "Grzegorz");
      ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
      openScreen("contacts");
      goTo("Grzegorz");
      key(OK);
      ASSERT_EQ(screen(), "thread");
      pass(300, 20);
      key(OK);
      pass(300, 20);
      auto is = [](const std::string& t) { EXPECT_EQ(cli("compose"), "> " + t); };
      auto type = [](const char* letters) { for (const char* c = letters; *c; c++) { goToKey(std::string(1, *c).c_str()); key(OK); } };
      type(polish ? "bard" : "wai");
      pass(200, 20);
      shot((pre + "words").c_str());
      const std::string first = polish ? "bardzo" : "waiting";
      EXPECT_EQ(split(hook("words"), '|')[0], first);
      key(UP);
      if (polish) key(UP);                      // from the second row
      key(RIGHT); key(LEFT);
      shot((pre + "words-on").c_str());
      key(OK);
      is(polish ? "bardzo " : "waiting ");
      goToKey(".");
      key(OK);
      is(polish ? "bardzo." : "waiting.");      // the space goes where it belongs
      EXPECT_EQ(hook("words"), "");
      cli("compose ");
      type("grz");                              // a name, with its capital
      pass(200, 20);
      EXPECT_NE(hook("words").find("Grzegorz"), std::string::npos) << hook("words");
      shot((pre + "words-name").c_str());
      cli(polish ? "compose dzien" : "compose the wea");
      pass(200, 20);
      shot((pre + "words-more").c_str());
      goToKey("n"); key(OK, 700);               // the accents, over the words
      shot((pre + "words-accents").c_str());
      key(RETURN);
      cli("set keyboard.words Off");
    });
  }
}

// Messages in tabs (ui-lvgl/ChatTabs.h): the newest first, what is new apart.
TEST(LvglKeysUi, MessageTabs) {
  for (bool polish : { false, true }) {
    with(polish ? "keys ui chats pl" : "keys ui chats", [&] {
      const std::string pre = polish ? "k-pl-" : "k-";
      inPolish(polish);
      sim_keys_ui(1);
      FakeNode ann(431, "Ann"), bob(432, "Bob");
      ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
      ASSERT_EQ(bob.add(ADV_CHAT), RESP_OK);
      ann.dm("By the hut, waiting for you");
      pass(3000, 50);
      bob.dm("ok, going by the ridge, some twenty minutes from here");
      pass(3000, 50);
      ann.dm("Are you there?");
      pass(8000, 50);
      openScreen("chats");
      pass(300, 20);
      shot((pre + "chats-all").c_str());
      EXPECT_TRUE(on("Ann")) << "the newest first";
      EXPECT_TRUE(there("Public")) << "nothing said there yet, and still in reach";
      key(RIGHT);
      pass(300, 20);
      shot((pre + "chats-channels").c_str());
      EXPECT_TRUE(there("Public"));
      EXPECT_FALSE(there("Ann"));
      key(RIGHT);
      pass(300, 20);
      shot((pre + "chats-direct").c_str());
      EXPECT_TRUE(there("Bob"));
      EXPECT_FALSE(there("Public"));
      key(RIGHT);
      pass(300, 20);
      shot((pre + "chats-rooms-none").c_str());
      EXPECT_FALSE(there("Bob"));
      key(RIGHT);
      pass(300, 20);
      shot((pre + "chats-new").c_str());
      goTo("Bob");
      key(OK);
      ASSERT_EQ(screen(), "thread");
      key(RETURN);
      pass(300, 20);
      ASSERT_EQ(screen(), "chats");
      EXPECT_TRUE(there("Ann")) << "back on the same tab";
      EXPECT_FALSE(there("Bob")) << "read";
      EXPECT_FALSE(there("Public"));
      bob.dm("One more thing");   // while it's looked at
      pass(8000, 50);
      EXPECT_TRUE(there("Bob"));
      for (const char* who : { "Ann", "Bob" }) { goTo(who); key(OK); ASSERT_EQ(screen(), "thread"); key(RETURN); pass(300, 20); }
      EXPECT_FALSE(there("Ann"));
      shot((pre + "chats-none").c_str());
      key(RIGHT);                 // the last one: stays; an empty page's tabs still turn
      EXPECT_TRUE(there(polish ? "Nie ma nowych" : "No new messages"));
      key(LEFT);
      key(LEFT);
      pass(300, 20);
      EXPECT_TRUE(there("Ann"));
      openScreen("home");
      openScreen("chats");
      pass(300, 20);
      EXPECT_TRUE(there("Ann")) << "opened anew: All";
      shot((pre + "chats-read").c_str());
      // A long name, a channel and two rooms: each room's own posts are counted.
      FakeNode far(433, "Grzegorz Brzeczyszczykiewicz"), inn(434, "Hut"), club(435, "Club");
      ASSERT_EQ(far.add(ADV_CHAT), RESP_OK);
      ASSERT_EQ(inn.add(ADV_ROOM), RESP_OK);
      ASSERT_EQ(club.add(ADV_ROOM), RESP_OK);
      far.dm("See you at the pass tomorrow morning, before eight if the weather holds");
      pass(3000, 50);
      FakeChannel talk(2, "#talk", 0x33);
      talk.setUp();
      talk.say("Marek", "anyone hearing this from the ridge?");
      pass(3000, 50);
      inn.post(far.key(), "Soup is on");
      pass(1500, 50);
      inn.post(far.key(), "And the stove");
      pass(1500, 50);
      club.post(far.key(), "Meeting on Friday");
      pass(8000, 50);
      openScreen("home");
      openScreen("chats");
      pass(300, 20);
      shot((pre + "chats-many").c_str());
      EXPECT_TRUE(on("Club"));
      for (int i = 0; i < 4; i++) { key(RIGHT); pass(300, 20); }
      EXPECT_FALSE(there("Bob")) << "read";
      EXPECT_FALSE(there("Public"));
      shot((pre + "chats-many-new").c_str());
      goTo("#talk");
      shot((pre + "chats-many-new2").c_str());
      key(LEFT);
      pass(300, 20);
      EXPECT_FALSE(there("#talk"));
      goTo("Hut");
      shot((pre + "chats-many-rooms").c_str());
      for (int i = 0; i < 8 && !there(polish ? "Nowa wiadomość" : "New message"); i++) key(UP);
      pass(300, 20);
      shot((pre + "chats-options").c_str());
      for (int i = 0; i < 4; i++) key(DOWN);   // past the switches and the first options: the tab behind is called that too
      goTo(polish ? "Pokoje" : "Rooms");
      key(OK);
      pass(300, 20);
      goTo(polish ? "Ulubione" : "Favourites");
      key(OK);
      pass(500, 20);
      EXPECT_FALSE(there("Hut")) << "not a favourite";
      shot((pre + "chats-favourites").c_str());
    });
  }
}

// The radio lent to something else (ui-lvgl/SdrScreen.h), on made-up air
// (helpers/sdr/SdrFake.h).
extern "C" void sim_sdr(int on);
TEST(LvglKeysUi, FmAndSpectrum) {
  for (bool polish : { false, true }) {
    with(polish ? "keys ui sdr pl" : "keys ui sdr", [&] {
      const std::string pre = polish ? "k-pl-" : "k-";
      auto sdr = [](int k) { return split(hook("sdr"), ',')[k]; };   // TestCommands.h
      inPolish(polish);
      sim_keys_ui(1);
      openScreen("home");
      EXPECT_FALSE(there("FM")) << "not without the receiver";
      sim_sdr(1);
      openScreen("fm");
      pass(300, 20);
      shot((pre + "fm-scan").c_str());
      whole();
      pass(3000, 20);
      EXPECT_EQ(sdr(9).substr(0, 1), "7") << "the first time it looks for the stations: " << hook("sdr");
      EXPECT_TRUE(there("102.3")) << "the strongest";
      EXPECT_TRUE(there("ESKA"));
      whole();
      shot((pre + "fm").c_str());
      key(RIGHT);
      EXPECT_EQ(sdr(1), "102400000") << "a step";
      key(RIGHT, 600);
      EXPECT_EQ(sdr(1), "102500000") << "held, not yet";
      key(RIGHT, 1300);
      EXPECT_EQ(sdr(1), "104900000") << "held: the next station";
      key(UP);
      EXPECT_TRUE(there("7"));
      key(OK);
      shot((pre + "fm-muted").c_str());
      key(OK, 700);
      shot((pre + "fm-options").c_str());
      whole();
      key(RETURN);
      EXPECT_EQ(screen(), "fm");
      key(RETURN);
      EXPECT_EQ(sdr(0), "0") << "left: the mesh has its radio back";
      EXPECT_EQ(screen(), "receiver") << "the list it's opened from";
      openScreen("spectrum");
      pass(3000, 20);
      shot((pre + "spectrum").c_str());
      whole();
      EXPECT_EQ(sdr(0), "2") << "swept";
      key(OK);
      EXPECT_EQ(sdr(0), "1") << "listened to";
      pass(2000, 20);
      shot((pre + "spectrum-near").c_str());
      whole();
      key(OK, 700);
      shot((pre + "spectrum-options").c_str());
      whole();
      key(RETURN);
      power(200);                     // the screen off: nothing to look at
      EXPECT_EQ(sdr(0), "1") << "but it can be heard";
      power(200);
      key(OK, 1300);
      key(OK);                        // muted
      power(200);
      EXPECT_EQ(sdr(0), "0");
      auto wakes = [&] {              // it left for Home, as if it had started again
        pass(3000, 20);
        EXPECT_EQ(sdr(0), "0") << "the mesh has its radio while nobody looks";
        power(200);
        key(OK, 1300);
        pass(1500, 20);
        EXPECT_EQ(screen(), "spectrum") << "where it was";
      };
      wakes();
      EXPECT_EQ(sdr(0), "1");
      hook("sdr at 98000 2 0");
      pass(1000, 20);
      EXPECT_EQ(sdr(0), "2");
      power(200);
      EXPECT_EQ(sdr(0), "0") << "a sweep is only to be seen";
      wakes();
      EXPECT_EQ(sdr(0), "2") << "swept on";
      whole();
      power(200);
      pass(500, 20);
      openScreen("home");
      pass(500, 20);
      EXPECT_EQ(sdr(0), "0") << "left meanwhile, it stays stopped";
      sim_sdr(0);
    });
  }
}

// The ESP32-S3's own radio looking at 2.4 GHz (ui-lvgl/WideScreen.h), on made-up
// air (helpers/sdr/WideFake.h): among the Receiver's tiles, or an app of its own.
TEST(LvglKeysUi, WideBand) {
  for (bool polish : { false, true }) for (bool keyed : { true, false }) {
    with((std::string("keys ui wide") + (polish ? " pl" : "") + (keyed ? "" : " touch")).c_str(), [&] {
      const std::string pre = std::string(keyed ? "w-k-" : "w-t-") + (polish ? "pl-" : "");
      auto wide = [](int k) { return split(split(hook("wide"), '|')[0], ',')[k]; };   // TestCommands.h
      const char* const name = polish ? "2,4 GHz" : "2.4 GHz";
      inPolish(polish);
      sim_keys_ui(keyed);
      if (keyed) sim_sdr(1);
      openScreen(keyed ? "receiver" : "home");
      pass(300, 20);
      if (keyed) { EXPECT_TRUE(there(name)); shot((pre + "tiles").c_str()); whole(); }
      openScreen("wide");
      pass(4000, 20);
      EXPECT_EQ(wide(0), "2") << hook("wide");
      EXPECT_TRUE(there(polish ? "Kana\xC5\x82 6" : "Channel 6"));
      EXPECT_TRUE(there("11")) << "the least used";
      whole();
      shot((pre + "24").c_str());
      if (keyed) {
        key(RIGHT);
        EXPECT_EQ(wide(8), "7");
        key(RIGHT, 1000);
        EXPECT_EQ(wide(8), "13") << "held, it goes on to the end";
        key(LEFT, 3000);
        EXPECT_EQ(wide(8), "1");
        key(OK);
        const std::string held = wide(1);
        pass(500, 20);
        EXPECT_EQ(wide(1), held) << "the picture stands";
        shot((pre + "held").c_str());
        key(OK);
        pass(300, 20);
        EXPECT_NE(wide(1), held);
        key(DOWN);
        key(DOWN);
        key(DOWN);
        EXPECT_EQ(wide(7), "2") << "the last one";
        key(OK, 700);
        shot((pre + "options").c_str());
        whole();
        key(RETURN);
      } else {
        tapAt(40, 130);
        EXPECT_EQ(wide(8), "1") << "where the finger is";
        cli("tap 270 60");
        pass(500, 20);
        EXPECT_EQ(wide(7), "2") << "the last tab";
      }
      pass(2000, 20);
      whole();
      shot((pre + "lte").c_str());
      power(200);
      if (!lit()) {
        EXPECT_EQ(wide(0), "0") << "the screen off: WiFi and Bluetooth are back";
        power(200);
        if (isLocked()) key(OK, 1300);
        pass(1500, 20);
        EXPECT_EQ(wide(0), "2") << "and looked at again";
      }
      openScreen("home");
      pass(300, 20);
      EXPECT_EQ(wide(0), "0") << "left";
      if (keyed) sim_sdr(0);
    });
  }
}

// The line of keys: the middle one in the middle, a held key says what holding it does.
TEST(LvglKeysUi, HintsLine) {
  for (bool polish : { false, true }) {
    with(polish ? "keys ui hints pl" : "keys ui hints", [&] {
      const std::string pre = polish ? "h-pl-" : "h-";
      inPolish(polish);
      sim_keys_ui(1);
      auto hold = [&](int k, int ms, const char* name) {
        sim_keys(k);
        pass(ms, 10);
        shot((pre + name).c_str());
      };
      openScreen("home");
      pass(500, 20);
      shot((pre + "clock").c_str());
      hold(OK, 350, "clock-hold");
      EXPECT_TRUE(hinted(polish ? "opcje" : "options"));
      sim_keys(0);
      pass(300, 20);
      key(RETURN);                    // let go too soon: the apps
      pass(400, 20);
      EXPECT_FALSE(frame()) << "it rests";
      key(DOWN);                      // the clock, with nothing new too
      pass(300, 20);
      EXPECT_TRUE(frame());
      shot((pre + "clock-lit").c_str());
      whole();
      key(OK);
      EXPECT_EQ(screen(), "clock");
      key(RETURN);
      pass(300, 20);
      EXPECT_EQ(screen(), "home");
      cli("set home.field1 1");
      cli("set home.field2 2");
      cli("set home.field3 3");
      openScreen("chats");
      openScreen("home");
      pass(300, 20);
      key(DOWN);
      pass(300, 20);
      shot((pre + "clock-fields").c_str());
      whole();
      FakeNode ann(433, "Ann");
      ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
      ann.dm("Are you there?");
      pass(6000, 50);
      openScreen("home");
      key(UP);
      pass(300, 20);
      shot((pre + "clock-news").c_str());
      whole();
      FakeNode bob(434, "Bob");
      ASSERT_EQ(bob.add(ADV_CHAT), RESP_OK);
      bob.dm("Hello");
      pass(6000, 50);
      openScreen("home");
      key(UP);
      pass(300, 20);
      shot((pre + "clock-news-two").c_str());
      whole();
      key(RETURN);
      key(RIGHT);
      pass(400, 20);
      shot((pre + "apps").c_str());
      for (const char* name : { "messages", "bot", "settings", "gps", "nodes", "map", "trail" }) {
        openScreen(name);
        pass(600, 20);
        key(DOWN);
        pass(500, 20);
        shot((pre + name).c_str());
        whole();
      }
      openScreen("bot");
      pass(500, 20);
      key(DOWN);
      hold(RETURN, 500, "return-hold");
      EXPECT_TRUE(hinted(polish ? "ekran główny" : "home"));
      pass(500, 10);
      EXPECT_EQ(screen(), "home");
      EXPECT_FALSE(hinted(polish ? "ekran główny" : "home")) << "done: not said on";
      sim_keys(0);
      cli("set lock on");
      power(200);
      pass(300, 20);
      power(200);
      hold(OK, 450, "unlock");
      sim_keys(0);
    });
  }
}

// One app on Home for all of them (ui-lvgl/ReceiverScreen.h).
TEST(LvglKeysUi, Receiver) {
  for (bool polish : { false, true }) {
    with(polish ? "keys ui rx pl" : "keys ui rx", [&] {
      const std::string pre = polish ? "k-pl-" : "k-";
      inPolish(polish);
      sim_keys_ui(1);
      openScreen("home");
      const char* const app = polish ? "Odbiornik" : "Receiver";
      auto look = [&] {   // along Home's pages of apps
        openScreen("home");
        key(DOWN);
        for (int i = 0; i < 6 && !there(app); i++) key(RIGHT);
        return there(app);
      };
      EXPECT_FALSE(look()) << "not without it";
      sim_sdr(1);
      ASSERT_TRUE(look());
      pass(400, 20);
      shot((pre + "receiver-home").c_str());
      goTo(app);
      key(OK);
      EXPECT_EQ(screen(), "receiver");
      pass(400, 20);
      shot((pre + "receiver").c_str());
      whole();
      static const char* const APPS[6][3] = { { "FM radio", "Radio FM", "fm" }, { "Spectrum", "Widmo", "spectrum" }, { "Scanner", "Skaner", "scan" },
                                              { "Weather balloons", "Sondy pogodowe", "sonde" }, { "Air traffic", "Ruch w powietrzu", "air" }, { "SDR over USB", "SDR przez USB", "usbrx" } };
      for (const auto& a : APPS) {
        goTo(a[polish]);
        key(OK);
        EXPECT_EQ(screen(), a[2]);
        key(RETURN);
        EXPECT_EQ(screen(), "receiver");
        pass(400, 20);
        EXPECT_TRUE(on(a[polish])) << "on the tile it was opened with";
      }
      shot((pre + "receiver-last").c_str());
      sim_sdr(2);   // no memory: none that needs it opens, and it says why
      for (const auto& a : APPS) {
        const bool needs = strcmp(a[2], "air") && strcmp(a[2], "usbrx");
        goTo(a[polish]);
        const std::string was = split(hook("ui"), '|')[4];
        key(OK);
        EXPECT_EQ(screen(), needs ? "receiver" : a[2]);
        EXPECT_EQ(split(hook("ui"), '|')[4] != was, needs) << a[2];
        if (!strcmp(a[2], "fm")) shot((pre + "receiver-full").c_str());
        if (!needs) key(RETURN);
      }
      sim_sdr(1);
      key(RETURN);
      EXPECT_EQ(screen(), "home");
      sim_sdr(0);
    });
  }
}

// Weather balloons (ui-lvgl/SondeScreen.h): one going up and one coming down in
// the made-up air, and something that isn't one.
TEST(LvglKeysUi, Balloons) {
  for (bool polish : { false, true }) {
    with(polish ? "keys ui sonde pl" : "keys ui sonde", [&] {
      const std::string pre = polish ? "k-pl-sonde" : "k-sonde";
      auto sdr = [](int k) { return split(hook("sdr"), ',')[k]; };
      inPolish(polish);
      sim_keys_ui(1);
      hook("fakegps 50.061430,19.936580,219");
      sim_sdr(1);
      openScreen("sonde");
      pass(1000, 20);
      shot((pre + "-start").c_str());
      whole();
      pass(1000, 20);
      EXPECT_EQ(sdr(0), "2") << "swept";
      shot((pre + "-sweep").c_str());
      key(DOWN);
      for (int i = 0; i < 50 && !there("S1234567"); i++) pass(200, 20);
      EXPECT_TRUE(there("S1234567")) << "the strongest is one";
      EXPECT_NEAR(std::stoi(sdr(1)), 402500000, 1000);
      for (int i = 0; i < 20; i++) { pass(9000, 50); key(DOWN); }   // awake
      shot((pre + "-up").c_str());
      whole();
      key(RIGHT);
      EXPECT_FALSE(there("S1234567")) << "looking for others";
      shot((pre + "-others").c_str());
      for (int i = 0; i < 150 && !there("T7654321"); i++) { pass(200, 20); if (i % 30 == 29) key(DOWN); }
      EXPECT_TRUE(there("T7654321")) << "past the one left and what is none";
      for (int i = 0; i < 20; i++) { pass(9000, 50); key(DOWN); }
      shot((pre + "-down").c_str());
      whole();
      key(OK);
      EXPECT_EQ(screen(), "map");
      pass(3000, 20);
      shot((pre + "-map").c_str());
      EXPECT_EQ(sdr(0), "1") << "heard on, behind the map";
      key(RETURN);
      EXPECT_EQ(screen(), "sonde");
      key(OK, 700);
      shot((pre + "-options").c_str());
      whole();
      key(RETURN);
      key(LEFT);
      EXPECT_TRUE(there("S1234567"));
      power(200);
      pass(3000, 20);
      EXPECT_EQ(sdr(0), "1") << "with the screen off too";
      power(200);
      key(OK, 1300);                  // unlocked
      key(RETURN);
      EXPECT_EQ(screen(), "receiver");
      EXPECT_EQ(sdr(0), "0") << "left: the mesh has its radio back";
      openScreen("map");
      pass(1000, 20);
      shot((pre + "-map-after").c_str());
      sim_sdr(0);
      hook("fakegps off");
    });
  }
}

// The scanner (ui-lvgl/ScanScreen.h) over the made-up air: two talk on PMR446
// now and then, a carrier with nothing on it stands in the 2 m band.
TEST(LvglKeysUi, Scanner) {
  for (bool polish : { false, true }) {
    with(polish ? "keys ui scan pl" : "keys ui scan", [&] {
      const std::string pre = polish ? "k-pl-scan" : "k-scan";
      auto heard = [] { return split(hook("sdr hear"), ',')[2] == "1"; };
      auto until = [&](bool on) { for (int i = 0; i < 200 && heard() != on; i++) { pass(150, 20); if (i % 40 == 39) { key(UP); key(DOWN); } } return heard() == on; };
      inPolish(polish);
      sim_keys_ui(1);
      sim_sdr(1);
      openScreen("scan");
      pass(1000, 20);
      EXPECT_TRUE(there("PMR446"));
      shot((pre + "-none").c_str());
      whole();
      ASSERT_TRUE(until(true));
      pass(300, 20);
      EXPECT_TRUE(there("446.01875") || there("446.05625"));
      shot((pre + "-heard").c_str());
      whole();
      key(OK);
      pass(9000, 20);
      EXPECT_TRUE(heard()) << "stays, though it is quiet";
      shot((pre + "-hold").c_str());
      whole();
      key(OK);
      pass(3500, 20);
      ASSERT_TRUE(until(true));
      key(RIGHT);
      EXPECT_FALSE(heard()) << "left for the next";
      key(OK, 700);
      shot((pre + "-options").c_str());
      whole();
      goTo(polish ? "Nie zatrzymuj" : "Never stop");
      key(OK);
      pass(500, 20);
      openScreen("scan");
      key(OK, 700);
      EXPECT_TRUE(on(polish ? "Pasmo" : "Band")) << "held: on the first option";
      goTo("(1)");
      key(RETURN);
      key(RIGHT);
      pass(500, 20);
      shot((pre + "-2m").c_str());
      ASSERT_TRUE(until(true));
      // By hand: the channel stays.
      key(LEFT); key(LEFT);
      for (int i = 0; i < 8 && !there("PMR446"); i++) { if (heard()) key(RIGHT); key(LEFT); }
      ASSERT_TRUE(there("PMR446"));
      key(OK, 700);
      goTo(polish ? "Strojenie" : "Tuning");
      key(RIGHT);
      key(RETURN);
      pass(500, 20);
      auto at = [] { return split(hook("sdr hear"), ',')[1]; };
      for (int i = 0; i < 16 && at() != "446006250"; i++) key(LEFT);
      ASSERT_EQ(at(), "446006250");
      for (int i = 0; i < 3; i++) { pass(7000, 20); key(UP); key(DOWN); }
      EXPECT_EQ(at(), "446006250") << "though somebody talks on another";
      EXPECT_FALSE(heard());
      shot((pre + "-hand").c_str());
      whole();
      key(RIGHT);
      EXPECT_EQ(at(), "446018750");
      ASSERT_TRUE(until(true));
      pass(1000, 20);
      EXPECT_EQ(at(), "446018750");
      shot((pre + "-hand-heard").c_str());
      whole();
      // The frequency by its digits.
      key(OK, 700);
      goTo(polish ? "Pasmo" : "Band");
      key(OK);
      goTo(polish ? "Pasmo lotnicze" : "Airband");
      key(OK);
      pass(600, 20);
      EXPECT_EQ(screen(), "scan");
      EXPECT_EQ(at(), "118000000");
      key(OK);
      key(UP); key(UP); key(UP);
      EXPECT_EQ(at(), "121000000");
      key(RIGHT);
      key(UP);
      shot((pre + "-hand-digit").c_str());
      whole();
      EXPECT_EQ(at(), "121100000");
      key(LEFT); key(LEFT);
      key(UP);
      EXPECT_EQ(at(), "131100000");
      key(UP);
      EXPECT_EQ(at(), "137000000") << "the band's end";
      key(RETURN);
      EXPECT_EQ(screen(), "scan") << "done with the digits first";
      key(LEFT);
      EXPECT_NE(at(), "137000000") << "channels again";
      EXPECT_GT(std::stoul(at()), 136990000ul);
      key(OK, 700);
      goTo(polish ? "Strojenie" : "Tuning");
      key(LEFT);
      key(RETURN);
      key(RETURN);
      EXPECT_EQ(screen(), "receiver");
      EXPECT_EQ(split(hook("sdr"), ',')[0], "0");
      sim_sdr(0);
    });
  }
}

// Air traffic (ui-lvgl/AirScreen.h): the made-up air's airliners, gliders, paragliders, a
// drone, a take-off's weather, and after two minutes somebody who calls for help.
TEST(LvglKeysUi, AirTraffic) {
  for (bool polish : { false, true }) {
    with(polish ? "keys ui air pl" : "keys ui air", [&] {
      const std::string pre = polish ? "k-pl-air" : "k-air";
      auto awake = [&](int s) { for (; s > 0; s -= 9) { pass(9000, 40); hook("screen on"); } };
      inPolish(polish);
      sim_keys_ui(1);
      hook("fakegps 50.061430,19.936580,219");
      sim_sdr(1);
      openScreen("air");
      pass(600, 20);
      EXPECT_TRUE(there(polish ? "nikogo" : "Nobody"));
      shot((pre + "-none").c_str());
      whole();
      awake(20);
      EXPECT_TRUE(there("A0B1C2")) << "the nearest";
      shot((pre + "-near").c_str());
      whole();
      for (int i = 0; i < 4 && !there("Ola K"); i++) key(RIGHT);
      EXPECT_TRUE(there("Ola K"));
      shot((pre + "-para").c_str());
      whole();
      awake(30);
      EXPECT_TRUE(there("Ola K")) << "whoever is picked stays";
      for (int i = 0; i < 8 && !there("Che\xC5\x82m"); i++) key(RIGHT);
      EXPECT_TRUE(there("Che\xC5\x82m"));
      shot((pre + "-station").c_str());
      whole();
      key(DOWN);
      shot((pre + "-farther").c_str());
      key(UP); key(UP); key(UP);
      shot((pre + "-closer").c_str());
      whole();
      for (int i = 0; i < 9 && !there("LOT3KT"); i++) key(LEFT);
      EXPECT_TRUE(there("LOT3KT")) << "an airliner, by ADS-B";
      EXPECT_TRUE(there("817 km/h")) << "said apart from its place";
      key(DOWN); key(DOWN); key(DOWN); key(DOWN); key(DOWN);
      shot((pre + "-airliner").c_str());
      whole();
      awake(90);
      EXPECT_TRUE(there("Tomek")) << "picked by itself";
      shot((pre + "-help").c_str());
      whole();
      key(OK, 700);
      shot((pre + "-options").c_str());
      whole();
      key(RETURN);
      key(OK);
      EXPECT_EQ(screen(), "map");
      pass(4000, 20);
      shot((pre + "-map").c_str());
      EXPECT_EQ(split(hook("sdr"), ',')[0].back(), '1') << "heard on, behind the map";
      key(RETURN);
      EXPECT_EQ(screen(), "air");
      power(200);
      const int before = std::stoi(split(hook("sdr air"), ',')[1]);
      pass(20000, 40);
      EXPECT_GT(std::stoi(split(hook("sdr air"), ',')[1]), before) << "with the screen off too";
      power(200);
      key(OK, 1300);
      hook("fakegps off");
      pass(1000, 20);
      shot((pre + "-nogps").c_str());
      key(RETURN);
      EXPECT_EQ(screen(), "receiver");
      EXPECT_EQ(split(hook("sdr"), ',')[0].back(), '0');
      sim_sdr(0);
    });
  }
}

// An arrow is the same one whichever way it points (ui-lvgl/Shape.h): 44 pixels of it.
TEST(LvglKeysUi, ArrowsKeepTheirShape) {
  with("shape", [] {
    const auto v = split(hook("shape"), ',');
    EXPECT_NEAR(std::stoi(v[0]), 4400, 90);
    EXPECT_NEAR(std::stoi(v[1]), 4400, 90);
  });
}

// Drones by their Remote ID (helpers/air/DroneFake.h): beside the others with the
// receiver, picked alone from its options with the mesh going on; an app of their
// own on a board without it, picked with a finger.
TEST(LvglKeysUi, Drones) {
  for (bool polish : { false, true }) for (bool keys : { true, false }) {
    with(keys ? polish ? "keys ui drones pl" : "keys ui drones" : polish ? "drones pl" : "drones", [&] {
      const std::string pre = std::string("d-") + (keys ? "k" : "t") + (polish ? "-pl" : "");
      inPolish(polish);
      sim_keys_ui(keys);
      sim_sdr(keys);
      hook("fakegps 50.061430,19.936580,219");
      openScreen("air");
      pass(600, 20);
      shot((pre + "-none").c_str());
      whole();
      pass(9000, 40); hook("screen on");
      if (keys) for (int i = 0; i < 9 && !there("7ABC"); i++) key(RIGHT);
      EXPECT_TRUE(there("DJI 0B7ABC"));
      EXPECT_TRUE(there("Pilot"));
      shot((pre + "-near").c_str());
      whole();
      if (keys) {
        for (int i = 0; i < 12 && !there("204417"); i++) key(RIGHT);
        key(OK, 700);
        key(DOWN); key(DOWN); key(DOWN);
        shot((pre + "-options").c_str());
        for (int i = 0; i < 4; i++) key(RIGHT);
        shot((pre + "-alone").c_str());
        key(RETURN);
        pass(3000, 20);
        EXPECT_EQ(split(hook("sdr"), ',')[0].back(), '0') << "the mesh has its radio";
        EXPECT_FALSE(there(polish ? "Mesh wstrzymany" : "Mesh paused"));
        EXPECT_TRUE(there(polish ? "W powietrzu: 2" : "2 in the air")) << "the others have gone";
        key(RIGHT);
      } else hook("tap 146 170 80");
      pass(600, 20);
      EXPECT_TRUE(there("204417")) << "by Bluetooth, a bit at a time";
      EXPECT_TRUE(there(polish ? "Start" : "Take-off"));
      shot((pre + "-bt").c_str());
      whole();
      openScreen("home");
      if (!keys) {
        pass(500, 20);
        for (int i = 0; i < 6 && !there(polish ? "Drony" : "Drones"); i++) { hook("swipe 290 130 30 130 200"); pass(900, 20); }
        shot((pre + "-home").c_str());
        EXPECT_TRUE(there(polish ? "Drony" : "Drones"));
      }
      sim_sdr(0);
    });
  }
}

// With nobody at the keys a still screen isn't drawn over and over.
TEST(LvglKeysUi, StillScreensRest) {
  with("keys ui still", [] {
    sim_keys_ui(1);
    static int draws;
    static std::string what;
    lv_display_add_event_cb(lv_display_get_default(), [](lv_event_t*) { draws++; }, LV_EVENT_RENDER_START, nullptr);
    lv_display_add_event_cb(lv_display_get_default(), [](lv_event_t* e) {
      const lv_area_t* a = (const lv_area_t*)lv_event_get_param(e);
      char t[64];
      snprintf(t, sizeof(t), " %d,%d-%d,%d", (int)a->x1, (int)a->y1, (int)a->x2, (int)a->y2);
      if (what.size() < 400) what += t;
    }, LV_EVENT_INVALIDATE_AREA, nullptr);
    auto rests = [](const std::string& name) {
      pass(4000, 20);
      draws = 0;
      what.clear();
      pass(5000, 20);
      EXPECT_LE(draws, 11) << name << ":" << what;   // the seconds of a clock
    };
    for (const char* s : { "home", "chats", "settings", "radio", "nearby", "clock", "map", "gps", "diag", "bot", "sos" }) {
      openScreen(s);
      rests(s);
    }
    openScreen("settings");
    key(OK);
    rests("letters");
    key(RETURN, 700);
    openScreen("home");
    power(1300);
    rests("power menu");
  });
}

void sim_imu(magcal::Vec acc, magcal::Vec mag);   // variants/sim/target.cpp
void sim_gyro(magcal::Vec rate);

// The compass calibrated by turning the device (CompassCal.h): the page ends by
// itself, the heading is then the way it points; left halfway, nothing is kept.
TEST(LvglCompass, Calibration) {
  for (int k = 0; k < 3; k++) {
    with(k == 0 ? "calibration" : k == 1 ? "calibration keys" : "calibration pl", [&] {
      const std::string pre = k == 0 ? "cal-" : k == 1 ? "cal-k-" : "cal-pl-";
      inPolish(k == 2);
      sim_keys_ui(k > 0);
      // The device held at yaw / pitch / roll (degrees) in a field of 50 uT
      // dipping 66 degrees, its own magnetism added.
      magcal::Vec ax[3] = {};   // north, east, down as last held, for the gyro
      auto hold = [&ax](float yaw, float pitch, float roll, float in_s = 0) {
        const float D = 0.0174533f, y = yaw * D, p = pitch * D, r = roll * D;
        const float cy = cosf(y), sy = sinf(y), cp = cosf(p), sp = sinf(p), cr = cosf(r), sr = sinf(r);
        auto body = [&](float n, float e, float d) {   // north, east, down to forward, right, down
          return magcal::Vec{ cp * cy * n + cp * sy * e - sp * d,
                              (sr * sp * cy - cr * sy) * n + (sr * sp * sy + cr * cy) * e + sr * cp * d,
                              (cr * sp * cy + sr * sy) * n + (cr * sp * sy - sr * cy) * e + cr * cp * d };
        };
        magcal::Vec m = body(20.3f, 0, 45.7f);
        m = { m.x * 1.08f + 31, m.y * 0.95f - 12, m.z + 22 };
        sim_imu(body(0, 0, -9.81f), m);
        // Turned there in `in_s`: what stands still in the world goes round the
        // device the other way.
        magcal::Vec w = { 0, 0, 0 };
        const magcal::Vec now[3] = { body(1, 0, 0), body(0, 1, 0), body(0, 0, 1) };
        for (int i = 0; i < 3; i++) { if (in_s) w = w + cross(now[i], ax[i]) * (0.5f / in_s); ax[i] = now[i]; }
        sim_gyro(w);
      };
      hold(70, 0, 0);
      pass(300, 20);
      openScreen("compass");
      pass(300, 20);
      shot((pre + "compass").c_str());
      const char* word = k == 2 ? "Kalibruj" : "Calibrate";
      auto start = [&] { if (k) { key(OK, 700); goTo(word); key(OK); } else tap(word); };   // with keys it's in the options
      start();
      pass(400, 20);
      ASSERT_TRUE(there("%")) << screen();
      shot((pre + "start").c_str());
      float t = 0;
      auto turn = [&](int ms) {
        for (int i = 0; i < ms && !there("uT"); i += 40, t += 0.04f) {
          hold(70 + t * 47, 85 * sinf(t * 0.9f), t * 97, 0.04f);
          pass(40, 20);
        }
        sim_gyro({ 0, 0, 0 });
      };
      turn(5000);
      shot((pre + "half").c_str());
      EXPECT_EQ(cli("compass").find("calibrated"), 4u) << cli("compass");   // "not calibrated", still
      turn(60000);
      ASSERT_TRUE(there("uT")) << cli("compass.cal");
      pass(300, 20);
      shot((pre + "done").c_str());
      whole();
      if (k) key(OK); else tap("Done");
      hold(70, 20, 10);   // at once, behind the gyro's back
      pass(8000, 20);
      EXPECT_EQ(screen(), "compass");
      EXPECT_NE(cli("compass").find("heading 70"), std::string::npos) << cli("compass");
      shot((pre + "heading").c_str());
      start();
      pass(400, 20);
      if (k) key(RETURN); else openScreen("compass");
      pass(300, 20);
      EXPECT_EQ(cli("compass.cal").find("readings"), std::string::npos) << "left: not collecting";
      EXPECT_NE(cli("compass").find("heading 70"), std::string::npos) << "the old one stays";
    });
  }
}

// Back from a page opened out of its list; from the list's, to the list.
TEST(LvglKeys, BackLeadsHome) {
  with("back", [] {
    sim_keys_ui(1);
    FakeNode ann(431, "Ann");
    ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
    ann.dm("Hello");
    pass(500, 20);
    openScreen("compass");
    openScreen("wifi");               // as WiFi held in the quick panel
    key(RETURN);
    EXPECT_EQ(screen(), "home");
    openScreen("settings");
    openScreen("wifi");
    key(RETURN);
    EXPECT_EQ(screen(), "settings");
    openScreen("chats");
    goTo("Ann");
    key(OK);
    ASSERT_EQ(screen(), "thread");
    openScreen("quick");              // its list of quick messages, to be edited
    key(RETURN);
    EXPECT_EQ(screen(), "thread");
    key(RETURN);
    EXPECT_EQ(screen(), "chats");
    key(RETURN);
    EXPECT_EQ(screen(), "home");
  });
}

// The question a computer on the cable brings, over any screen: Back is "Keep card".
TEST(LvglKeys, BackClosesTheUsbQuestion) {
  with("usb question", [] {
    sim_keys_ui(1);
    openScreen("map");
    hook("usb 1");
    pass(600, 20);
    ASSERT_TRUE(there("Keep card"));
    key(RETURN);
    pass(300, 20);
    EXPECT_FALSE(there("Keep card"));
    EXPECT_EQ(screen(), "map");
    hook("usb 0");
  });
}

// A window's panel with nothing of it scrolled away: the keys start on a button at
// its bottom, and in one a little too tall that pulls the title off the top.
bool fits(lv_obj_t* layer) {
  for (int i = (int)lv_obj_get_child_count(layer) - 1; i >= 0; i--) {
    lv_obj_t* o = lv_obj_get_child(layer, i);
    if (lv_obj_is_hidden(o) || lv_obj_get_height(o) != lv_display_get_vertical_resolution(NULL) || !lv_obj_get_child_count(o)) continue;
    lv_obj_t* panel = lv_obj_get_child(o, -1);
    return lv_obj_get_scroll_top(panel) <= 0 && lv_obj_get_scroll_bottom(panel) <= 0;
  }
  ADD_FAILURE() << "no window";
  return false;
}
TEST(LvglKeys, ShortWindowsAreWhole) {
  with("short windows", [] {
    for (int keys = 1; keys >= 0; keys--) for (int pl = 0; pl < 2; pl++) {
      sim_keys_ui(keys);
      inPolish(pl);
      const std::string tag = std::string(keys ? "keys-" : "touch-") + (pl ? "pl" : "en");
      openScreen("home");
      hook("usb 1");
      pass(900, 20);
      EXPECT_TRUE(fits(lv_layer_top())) << "the USB question, " << tag;
      shot("window-usb-" + tag);
      if (keys) { key(RIGHT); shot("window-usb-drive-" + tag); }
      tap(pl ? "Dysk USB" : "USB drive");
      pass(900, 20);
      EXPECT_TRUE(fits(lv_layer_top())) << "the card lent, " << tag;
      shot("window-usb-lent-" + tag);
      hook("usb 0");   // the cable out: the card is back
      pass(3000, 50);
      openScreen("storage");
      pass(900, 20);
      if (keys) { goDownTo(pl ? "Formatuj kartę" : "Format card"); key(OK); }
      else { swipe(160, 200, 160, 40); swipe(160, 200, 160, 40); pass(600, 20); tap(pl ? "Formatuj kartę" : "Format card"); }
      pass(900, 20);
      EXPECT_TRUE(fits(lv_screen_active())) << "Format card, " << tag;
      shot("window-format-" + tag);
    }
    openScreen("home");
    inPolish(0);
    sim_keys_ui(1);
  });
}

// A saved trail's, a route's and a map area's own popup, the map above it: whole,
// their buttons two to a row.
TEST(LvglKeys, MapSheets) {
  with("map sheets", [] {
    cli("fakegps 50.061430,19.936580,219");
    sim_server() = [&](const char*, std::vector<uint8_t>& body) { body = tilePng(90, 120, 90); return 200; };
    cli("trail on");
    for (int i = 0; i < 12; i++) { gpsAt(i * 60, i * 30); pass(6000, 200); }
    cli("trail off");
    openScreen("map");
    openScreen("trailsave");
    sendRoute({ { 0, 0 }, { 500, 300 }, { 900, 1200 }, { 1500, 1300 } }, "Over the ridge");
    sim_wifi_save("home", "secret");
    pass(4000, 50);
    openScreen("map@50.06143,19.93658,13");
    openScreen("areasel");
    tap(LV_SYMBOL_MINUS);
    tap(LV_SYMBOL_MINUS);
    tap(LV_SYMBOL_DOWNLOAD " Get");
    pass(60000, 50);
    sim_keys_ui(1);
    // A card along the bottom, the map above it still the arrows'; what can be done with it is among the options.
    auto sheet = [](const std::string& name, const char* act, const std::string& back) {
      pass(900, 20);
      whole();
      lv_area_t a;
      lv_obj_get_coords(lv_obj_get_child(lv_screen_active(), -1), &a);
      EXPECT_GE(a.y1, 120) << name << ": half the map is left";
      EXPECT_FALSE(there(act)) << name;
      EXPECT_TRUE(there("\xC2\xA9")) << name;
      shot("sheet-" + name);
      const std::string at = hook("map");
      key(RIGHT);
      EXPECT_NE(hook("map"), at) << name << ": moved by the arrows";
      key(OK);
      shot("sheet-" + name + "-wheel");
      key(RIGHT);
      EXPECT_EQ(hook("map"), at) << name << ": the whole of it again";
      key(OK, 700);
      pass(300, 20);
      EXPECT_TRUE(there(act)) << name;
      whole();
      shot("sheet-" + name + "-options");
      key(RETURN);
      pass(300, 20);
      EXPECT_FALSE(there(act)) << name << ": put away";
      key(OK); key(OK);
      EXPECT_TRUE(there(act)) << name << ": OK in the wheel too";
      key(RETURN);
      key(RETURN);
      EXPECT_EQ(screen(), back) << name;
      if (back == "map") EXPECT_TRUE(there("km")) << name << ": the scale is back";
      EXPECT_FALSE(there(name.rfind("area", 0) == 0 ? "Area 1" : name.rfind("route", 0) == 0 ? "Over the ridge" : "km  -  ")) << name;
    };
    for (int pl = 0; pl < 2; pl++) {
      inPolish(pl);
      const std::string to = pl ? "-pl" : "-en";
      openScreen("map");
      openScreen("gallery@1");
      tap(pl ? "punkt" : "points");
      ASSERT_EQ(screen(), "map");
      sheet("trail" + to, "GPX", "gallery");
      openScreen("map");
      openScreen("routes");
      tap("Over the ridge");
      sheet("route" + to, pl ? "Prowadź" : "Follow", "map");
      openScreen("map");
      openScreen("areas");
      tap("Area 1");
      sheet("area" + to, pl ? "Zmień nazwę" : "Rename", "map");
    }
    inPolish(0);
    sim_server() = nullptr;
  });
}

// The wheel's Left is "me": held a moment too long, it doesn't move the map on.
TEST(LvglKeysUi, WheelArrowIsSpent) {
  with("wheel arrow", [] {
    cli("gps on");
    cli("fakegps 50.061430,19.936580,219");
    sim_keys_ui(1);
    openScreen("map@50.06143,19.93658,13");
    pass(500, 20);
    const std::string me = hook("map");
    for (int i = 0; i < 4; i++) { key(RIGHT); }
    EXPECT_NE(hook("map"), me);
    key(OK);
    key(LEFT, 900);
    pass(600, 20);
    const std::string there_ = hook("map");
    for (int i = 0; i < 4; i++) key(RIGHT);
    key(OK);
    key(LEFT);
    pass(600, 20);
    EXPECT_EQ(hook("map"), there_) << "held or pressed, the same place";
    key(LEFT);
    EXPECT_NE(hook("map"), there_) << "pressed again: the map's";
  });
}

// The pictures taken: gone through with the keys, looked at one by one, deleted.
TEST(LvglKeysUi, Gallery) {
  for (bool polish : { false, true }) {
    with(polish ? "keys ui gallery pl" : "keys ui gallery", [&] {
      const std::string pre = polish ? "k-pl-" : "k-";
      inPolish(polish);
      sim_keys_ui(1);
      for (const char* s : { "home", "clock", "chats", "settings" }) { openScreen(s); hook("shot"); pass(300, 20); }
      ASSERT_EQ(filesIn("/screenshots"), 4);
      openScreen("gallery@0");
      pass(6000, 20);
      key(DOWN);
      pass(300, 20);
      shot(pre + "gallery");
      key(OK);
      const bool first = there("  4 / 4");
      ASSERT_TRUE(first || there("  1 / 4"));
      shot(pre + "gallery-view");
      pass(3500, 20);
      EXPECT_FALSE(there(" / 4")) << "the picture alone";
      key(first ? LEFT : RIGHT);
      EXPECT_TRUE(there(first ? "  3 / 4" : "  2 / 4"));
      key(OK);
      pass(300, 20);
      EXPECT_TRUE(there(polish ? "Usuń" : "Delete"));
      shot(pre + "gallery-options");
      key(RETURN);
      pass(300, 20);
      EXPECT_TRUE(sim_gallery_state() & 1) << "the picture is still there";
      key(RETURN);
      pass(600, 20);
      EXPECT_FALSE(sim_gallery_state() & 1);
      EXPECT_EQ(screen(), "gallery");
      shot(pre + "gallery-back");
      key(OK);
      EXPECT_TRUE(there(first ? "  3 / 4" : "  2 / 4")) << "the keys are on the one looked at last";
      key(OK);
      goTo(polish ? "Usuń" : "Delete");
      key(OK);
      key(OK);
      pass(500, 20);
      EXPECT_EQ(filesIn("/screenshots"), 3);
    });
  }
}

// The line of hints goes with the selection, not after the page has come to rest.
TEST(LvglKeysUi, HintsGoWithTheKeys) {
  with("hints at once", [] {
    sim_keys_ui(1);
    std::function<std::string(lv_obj_t*)> words = [&](lv_obj_t* o) {
      if (lv_obj_is_hidden(o)) return std::string();
      lv_area_t a;
      lv_obj_get_coords(o, &a);
      std::string all = lv_obj_check_type(o, &lv_label_class) && a.y1 >= 218 ? std::string(lv_label_get_text(o)) + "|" : "";
      for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) all += words(lv_obj_get_child(o, i));
      return all;
    };
    auto said = [&] { return words(lv_layer_top()) + words(lv_layer_sys()); };
    openScreen("settings");
    key(DOWN);
    goTo("Sound");
    key(OK);
    pass(500, 20);
    int changes = 0;
    std::string was = said();
    for (int i = 0; i < 12; i++) {
      sim_keys(DOWN);
      pass(60, 10);
      sim_keys(0);
      const std::string at_once = said();
      pass(600, 10);
      EXPECT_EQ(at_once, said()) << "row " << i;
      changes += at_once != was;
      was = at_once;
    }
    EXPECT_GT(changes, 2);
  });
}

// A menu over the receiver: nothing under it is drawn, and no band swept.
TEST(LvglKeysUi, ReceiverWaitsUnderAMenu) {
  with("under a menu", [] {
    static unsigned px = 0;   // the status bar, over the menu, aside
    sim_keys_ui(1);
    sim_sdr(1);
    lv_display_add_event_cb(lv_display_get_default(), [](lv_event_t* e) { const lv_area_t* a = (const lv_area_t*)lv_event_get_param(e); if (a->y2 >= 40) px += lv_area_get_size(a); }, LV_EVENT_INVALIDATE_AREA, NULL);
    for (const char* s : { "spectrum", "scan", "wide", "fm" }) {
      openScreen(s);
      pass(5000, 20);
      auto seq = [&] { const std::string r = hook(!strcmp(s, "wide") ? "wide" : "sdr band"); return !strcmp(s, "wide") ? split(r, ',')[1] : r.substr(0, r.find(':')); };
      const bool sweeps = !strcmp(s, "spectrum") || !strcmp(s, "wide");
      std::string was = seq();
      pass(300, 20);
      if (sweeps) EXPECT_NE(seq(), was) << s;
      key(OK, 700);
      for (int i = 0; i < 2; i++) {
        pass(1000, 20);
        px = 0;
        was = seq();
        pass(6000, 20);
        EXPECT_EQ(px, 0u) << s << (i ? ", further down" : "");
        if (sweeps) EXPECT_EQ(seq(), was) << s;
        key(DOWN);
      }
      key(RETURN);
      pass(300, 20);
      was = seq();
      px = 0;
      pass(1000, 20);
      if (sweeps) { EXPECT_NE(seq(), was) << s << ": on it goes"; EXPECT_GT(px, 0u) << s; }
    }
    sim_sdr(0);
  });
}

// A button lit or pressed keeps its shape.
TEST(LvglKeysUi, ButtonsKeepTheirShape) {
  with("shapes", [] {
    sim_keys_ui(1);
    openScreen("home");
    key(DOWN);
    for (int i = 0; i < 6 && !there("Messages"); i++) key(RIGHT);
    pass(400, 20);
    goTo("Messages");
    for (int i = 0; i < 2; i++) {   // a tile of Home, a switch of the panel
      if (i) for (int k = 0; k < 8 && !litIn(lv_layer_top()); k++) key(UP);
      pass(400, 20);
      lv_obj_t* lit = litIn(lv_layer_top());
      if (!lit) lit = litIn(lv_screen_active());
      ASSERT_TRUE(lit && lv_obj_check_type(lit, &lv_button_class));
      const int32_t was = lv_obj_get_style_radius(lit, LV_PART_MAIN);
      EXPECT_EQ(was, lv_obj_get_style_radius(lv_obj_get_sibling(lit, 1), LV_PART_MAIN)) << "as the one beside it";
      lv_obj_add_state(lit, LV_STATE_PRESSED);
      pass(400, 20);
      EXPECT_EQ(lv_obj_get_style_radius(lit, LV_PART_MAIN), was);
      EXPECT_EQ(lv_obj_get_style_transform_width(lit, LV_PART_MAIN), 0);
      EXPECT_EQ(lv_obj_get_style_transform_height(lit, LV_PART_MAIN), 0);
      lv_obj_remove_state(lit, LV_STATE_PRESSED);
    }
  });
}

// What the map has heard, from its wheel: right, OK.
// The panel's handle on the title bar: in the middle of the screen, in the
// accent only where the screen has options of its own.
TEST(LvglKeysUi, PanelHandle) {
  with("panel handle", [] {
    sim_keys_ui(1);
    for (const char* s : { "chats", "clock", "diag", "gps" }) {
      SCOPED_TRACE(s);
      openScreen(s);
      pass(600, 20);
      struct F { lv_obj_t* o; } f = { nullptr };
      lv_obj_tree_walk(lv_screen_active(), [](lv_obj_t* o, void* u) -> lv_obj_tree_walk_res_t {
        if (lv_obj_get_width(o) != 36 || lv_obj_get_height(o) != 3) return LV_OBJ_TREE_WALK_NEXT;
        ((F*)u)->o = o;
        return LV_OBJ_TREE_WALK_END;
      }, &f);
      ASSERT_TRUE(f.o);
      EXPECT_FALSE(lv_obj_is_hidden(f.o));
      lv_area_t a;
      lv_obj_get_coords(f.o, &a);
      EXPECT_EQ(a.x1 + a.x2 + 1, lv_display_get_horizontal_resolution(NULL));
      const lv_color_t c = lv_obj_get_style_bg_color(f.o, LV_PART_MAIN);
      const bool options = !strcmp(s, "chats") || !strcmp(s, "diag");
      EXPECT_EQ(c.red > c.blue + 60, options) << "amber or grey";
    }
  });
}

// Another tab: the tabs stay as they are, the line under them glides, and no
// frame shows it before what is lit in it is lit.
TEST(LvglKeysUi, TabsGoOver) {
  with("tabs go over", [] {
    sim_keys_ui(1);
    auto tabs = []() -> lv_obj_t* {
      struct F { lv_obj_t* o; } f = { nullptr };
      lv_obj_tree_walk(lv_screen_active(), [](lv_obj_t* o, void* u) -> lv_obj_tree_walk_res_t {
        if (!lv_obj_check_type(o, &lv_buttonmatrix_class) || !lv_obj_get_child_count(o)) return LV_OBJ_TREE_WALK_NEXT;
        ((F*)u)->o = o;
        return LV_OBJ_TREE_WALK_END;
      }, &f);
      return f.o;
    };
    for (const char* s : { "bot", "chats", "clock", "gallery", "diag", "gps" }) {
      SCOPED_TRACE(s);
      openScreen(s);
      pass(20, 20);
      const bool first = litIn(lv_screen_active()) != nullptr;
      pass(600, 20);
      EXPECT_EQ(first, litIn(lv_screen_active()) != nullptr) << "in the first frame";
      lv_obj_t* t = tabs();
      ASSERT_TRUE(t);
      const bool stands = litIn(lv_screen_active()) != nullptr;   // an empty page has nothing to stand on
      for (int i = 0; stands && i < 8 && litIn(lv_screen_active()) != t; i++) key(UP);
      for (int k : { RIGHT, LEFT }) {
        lv_obj_t* line = lv_obj_get_child(t, 0);
        lv_area_t from, a;
        lv_obj_get_coords(line, &from);
        sim_keys(k);
        pass(40, 20);
        sim_keys(0);
        ASSERT_EQ(tabs(), t) << "the same ones";
        lv_obj_t* body = lv_obj_get_parent(t);
        ASSERT_GT(lv_obj_get_child_count(body), 1u);
        EXPECT_EQ(lv_obj_get_style_translate_x(lv_obj_get_child(body, 1), LV_PART_MAIN), 0) << "the page at once in its place";
        lv_obj_get_coords(line, &a);
        const int on_way = a.x1;
        shot((std::string("tabs-") + s + (k == RIGHT ? "-on" : "-back")).c_str());
        pass(400, 20);
        lv_obj_get_coords(line, &a);
        EXPECT_TRUE(k == RIGHT ? a.x1 > on_way && on_way >= from.x1 : a.x1 < on_way && on_way <= from.x1) << "the line glides";
        if (stands) EXPECT_EQ(litIn(lv_screen_active()), t) << "still on them";
      }
    }
  });
}

// More satellites than fit: down from the tabs to the bars, sideways through them.
TEST(LvglKeysUi, SatelliteBarsScroll) {
  with("satellite bars", [] {
    sim_keys_ui(1);
    cli("set gps on");
    auto bars = []() -> lv_obj_t* {
      lv_obj_t* o = litIn(lv_screen_active());
      return o && lv_obj_get_scroll_dir(o) == LV_DIR_HOR ? o : nullptr;
    };
    for (int pl = 0; pl < 2; pl++) {
      inPolish(pl);
      const std::string to = pl ? "-pl" : "-en";
      openScreen("home");
      openScreen("gps");
      pass(2500, 20);
      EXPECT_FALSE(bars()) << "not on them unasked";
      key(LEFT);
      key(RIGHT);
      EXPECT_FALSE(bars());
      key(RIGHT);
      EXPECT_FALSE(there("GLONASS")) << "past them, to the next tab";
      key(LEFT);
      pass(1500, 20);
      EXPECT_FALSE(bars()) << "on the tabs still";
      shot("bars-tabs" + to);
      key(DOWN);
      lv_obj_t* b = bars();
      ASSERT_TRUE(b);
      EXPECT_EQ(lv_obj_get_scroll_left(b), 0);
      EXPECT_TRUE(hinted(pl ? "przewiń" : "scroll"));
      shot("bars-start" + to);
      key(LEFT);
      EXPECT_EQ(bars(), b) << "at its beginning it stays";
      key(RIGHT);
      EXPECT_GT(lv_obj_get_scroll_left(b), 60);
      key(RIGHT, 1500);
      EXPECT_EQ(lv_obj_get_scroll_right(b), 0) << "to the last one";
      EXPECT_EQ(bars(), b);
      pass(2500, 20);
      EXPECT_EQ(lv_obj_get_scroll_right(b), 0) << "where it was left, second after second";
      shot("bars-end" + to);
      key(LEFT, 1500);
      EXPECT_EQ(lv_obj_get_scroll_left(b), 0);
      key(DOWN);
      shot("bars-down" + to);
      EXPECT_EQ(bars(), b);
      for (int i = 0; i < 3 && bars(); i++) key(UP);
      EXPECT_FALSE(bars()) << "back on the tabs";
    }
  });
}

TEST(LvglKeysUi, RecentPacketsFromTheWheel) {
  with("recent packets", [] {
    sim_keys_ui(1);
    cli("set gps on");
    openScreen("map@50.06143,19.93658,13");
    hook("flowdemo 4");
    FakeChannel talk(2, "#talk", 0x33);
    talk.setUp();
    talk.say("Marek", "anyone hearing this from the ridge?");
    pass(9000, 50);
    FakeNode ann(431, "Ann");
    ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
    ann.dm("Yes, loud and clear");   // the newest: green
    pass(5000, 50);
    shot("recent-map");
    key(OK);
    shot("recent-wheel");
    key(RIGHT);
    pass(600, 20);
    EXPECT_TRUE(on("Recent packets"));
    shot("recent-tools");
    key(OK);
    pass(600, 20);
    EXPECT_FALSE(there("TRAIL"));
    EXPECT_TRUE(there("Recent packets"));
    EXPECT_TRUE(there("0 hops") || there("hop"));
    shot("recent-list");
    lv_obj_t* dot = litIn(lv_screen_active());
    ASSERT_TRUE(dot);
    if (lv_obj_check_type(dot, &lv_label_class)) dot = lv_obj_get_parent(dot);
    dot = lv_obj_get_child(dot, 0);
    EXPECT_EQ(lv_obj_get_width(dot), 11);
    EXPECT_EQ(lv_obj_get_style_bg_opa(dot, LV_PART_MAIN), LV_OPA_COVER) << "its line's colour stays on the row lit";
    key(OK);   // nobody's position known
    EXPECT_TRUE(there("not on the map"));
    shot("recent-nowhere");
    key(RETURN);
    EXPECT_EQ(screen(), "map");
  });
}

// The question turned off: nothing on the cable going in, the card lent from Storage.
TEST(LvglKeys, CardLentFromStorage) {
  with("lend the card", [] {
    sim_keys_ui(1);
    EXPECT_EQ(cli("set storage.usb.ask off").substr(0, 2), "OK");
    openScreen("storage");
    pass(600, 20);
    goDownTo("Lend to a computer");
    for (const char* n : { "window-storage-en", "window-storage-pl" }) {
      inPolish(n[15] == 'p');
      openScreen("home");
      openScreen("storage");
      pass(600, 20);
      goDownTo(n[15] == 'p' ? "Pytaj po podłączeniu" : "Ask when plugged in");
      shot(n);
    }
    inPolish(0);
    openScreen("home");
    openScreen("storage");
    pass(600, 20);
    goDownTo("Lend to a computer");
    key(OK);
    EXPECT_TRUE(there("Plug the device into a computer first"));
    hook("usb 1");
    pass(900, 20);
    EXPECT_FALSE(there("Keep card"));
    goDownTo("Lend to a computer");
    key(OK);
    pass(600, 20);
    EXPECT_TRUE(there("USB drive"));
    key(RETURN);                      // Back doesn't take the card from the computer
    EXPECT_TRUE(there("USB drive"));
    hook("usb 0");
    pass(3000, 50);
    EXPECT_FALSE(there("USB drive"));
    EXPECT_EQ(cli("set storage.usb.ask on").substr(0, 2), "OK");
  });
}

// More options than fit under each other: the last is reached, and in view.
TEST(LvglKeys, OptionsScroll) {
  with("options", [] {
    sim_keys_ui(1);
    openScreen("spectrum");
    pass(500, 20);
    key(OK, 700);
    goTo("Gain");
    pass(400, 20);
    lv_area_t a;
    ASSERT_TRUE(frameArea(a));
    EXPECT_LE(a.y2, lv_display_get_vertical_resolution(NULL) - 20) << "above the key hints";
    shot("k-options-end");
  });
}

// Keys at random, a while: nothing used after it's gone (the sanitizers), and
// Back leads Home from wherever that got to.
TEST(LvglKeys, Random) {
  for (unsigned seed : { 3u, 11u, 47u }) with("random keys", [&] {
    sim_keys_ui(1);
    FakeNode ann(431, "Ann");
    ASSERT_EQ(ann.add(ADV_CHAT, 50070000, 19950000), RESP_OK);
    ann.dm("Hello");
    openScreen("home");
    auto rnd = [&](int n) { seed = seed * 1103515245u + 12345u; return (int)((seed >> 16) % n); };
    static const int KEYS[] = { DOWN, DOWN, DOWN, DOWN, UP, RIGHT, RIGHT, LEFT, LEFT, OK, OK, OK, RETURN, RETURN, RETURN };
    for (int i = 0; i < 2000; i++) {
      key(KEYS[rnd(15)], rnd(12) ? 60 : 600);
      if (HasFailure()) return;
    }
    if (isLocked()) return;
    key(RETURN, 1000);
    if (screen() != "home") key(RETURN, 1000);   // a field's keyboard went first
    EXPECT_EQ(screen(), "home");
  });
}

// The arrows glide (Glide.h): a list held down and the map moved never jump
// further in a frame than the eye follows, and end where they should.
TEST(LvglKeys, Glides) {
  with("glides", [] {
    sim_keys_ui(1);
    openScreen("home");
    openScreen("settings");
    pass(300, 20);
    goTo("Display");
    key(OK);
    ASSERT_EQ(screen(), "settings-page");
    pass(600, 20);
    // The rows' places, frame by frame.
    auto page = []() -> lv_obj_t* {
      lv_obj_t* o = litIn(lv_screen_active());
      while (o && !(lv_obj_is_scrollable(o) && lv_obj_get_scroll_top(o) + lv_obj_get_scroll_bottom(o) > 0)) o = lv_obj_get_parent(o);
      return o;
    };
    key(DOWN);
    lv_obj_t* list = page();
    ASSERT_TRUE(list);
    for (int k : { DOWN, UP }) {
      int at = lv_obj_get_scroll_y(list), most = 0, moved = 0;
      sim_keys(k);
      for (int ms = 0; ms < 2400; ms += 20) {
        if (ms == 1800) sim_keys(0);
        pass(20, 20);
        const int y = lv_obj_get_scroll_y(list), by = abs(y - at);
        if (by > most) most = by;
        moved += by;
        at = y;
      }
      EXPECT_GT(moved, 150) << "a long page";
      EXPECT_LE(most, 35) << (k == DOWN ? "down" : "up");
      lv_area_t a;
      ASSERT_TRUE(frameArea(a));
      EXPECT_GE(a.y1, 24) << "all of it shows";
      EXPECT_LE(a.y2, lv_display_get_vertical_resolution(NULL) - 20);
    }
    // OK while it still moves is on the row lit.
    sim_keys(DOWN);
    pass(700, 20);
    sim_keys(0);
    pass(20, 20);
    key(OK);
    EXPECT_FALSE(HasFailure());

    openScreen("map");
    pass(500, 20);
    std::string last = hook("map");
    int steps = 0;
    sim_keys(RIGHT);
    pass(60, 20);
    sim_keys(0);
    for (int i = 0; i < 20; i++) { pass(20, 20); const std::string now = hook("map"); if (now != last) steps++; last = now; }
    EXPECT_GE(steps, 5) << "a press, a few frames";
    pass(100, 20);
    EXPECT_EQ(hook("map"), last) << "and at rest";
  });
}

void sim_pressure(float hpa);   // variants/sim/target.cpp

// The altitude follows the barometer once the GPS has put it right (BaroAltitude.h).
TEST(LvglGps, BarometersAltitude) {
  with("barometer", [] {
    sim_keys_ui(1);
    openScreen("home");
    cli("set gps on");
    sim_pressure(980.0f);
    cli("fakegps 50.061430,19.936580,300");
    pass(20000, 100);
    auto high = [] { int16_t m = -1; return ui_task.core().course.currentAltitude(m) ? (int)m : -1; };
    EXPECT_EQ(high(), 300) << "the GPS's while it learns";
    pass(20000, 100);
    sim_pressure(977.0f);                          // 26 m up; the GPS hasn't noticed
    pass(2000, 100);
    EXPECT_NEAR(high(), 325, 2) << "the barometer's, the GPS pulling a little";
    openScreen("gps");
    key(RIGHT); key(RIGHT);
    pass(1200, 100);
    shot("k-gps-baro");
    sim_pressure(0);
    EXPECT_EQ(high(), 300) << "gone: the GPS's again";
    // The compass's true north, for the same place.
    EXPECT_EQ(cli("get compass.decl"), "> auto (6.4)");
    cli("set compass.decl -3");
    EXPECT_EQ(cli("get compass.decl"), "> -3.0");
    cli("set compass.decl auto");
    EXPECT_EQ(cli("get compass.decl"), "> auto (6.4)");
    cli("fakegps off");
  });
}

// Heading up (MapTurn.h): what was right of the middle is above it when you
// face east, for the tiles, the names and the arrows alike.
TEST(LvglMap, HeadingUp) {
  for (int keys : { 0, 1 }) with(keys ? "heading up keys" : "heading up", [&] {
    sim_keys_ui(keys);
    const std::string pre = keys ? "turn-k-" : "turn-";
    for (int x = 4546; x <= 4554; x++) for (int y = 2770; y <= 2781; y++) {
      const std::string dir = TILES + "/13/" + std::to_string(x);
      std::filesystem::create_directories(dir);
      const std::vector<uint8_t> d = tilePng((uint8_t)(x * 90), (uint8_t)(y * 70), (uint8_t)((x + y) * 50));
      std::ofstream(dir + "/" + std::to_string(y) + ".png", std::ios::binary).write((const char*)d.data(), d.size());
    }
    // Where four tiles meet.
    const double lon = 4550 / 8192.0 * 360 - 180, lat = atan(sinh(M_PI * (1 - 2 * 2776 / 8192.0))) * 180 / M_PI;
    char at[48];
    // Facing east, by the way walked, away from what the map shows.
    for (int i = 0; i < 24; i++) {   // (the first one is far from where it was: believed after 15 s)
      snprintf(at, sizeof(at), "fakegps 50.300000,%.6f,300", 19.95 + i * 0.0001);
      cli(at);
      pass(1000, 50);
    }
    snprintf(at, sizeof(at), "map@%.6f,%.6f,13", lat, lon);
    openScreen(at);
    pass(4000, 20);
    EXPECT_EQ(hook("map turn"), "0.0");
    shot((pre + "north").c_str());
    const int W = lv_display_get_horizontal_resolution(NULL);
    const int H = lv_display_get_vertical_resolution(NULL), top = 24, foot = keys ? 20 : 0;   // status bar, key hints
    const int cx = W / 2, cy = top + (H - top - foot) / 2;
    auto px = [&](int dx, int dy) { return display.px[(cy + dy) * W + cx + dx]; };
    std::vector<uint16_t> was;
    for (int d = 24; d <= 60; d += 12) for (int k : { -1, 1 }) for (int j : { -1, 1 }) was.push_back(px(d * k, d * j));
    ASSERT_NE(was[0], was[1]);
    if (keys) {
      openScreen("maptools");
      goTo("Heading up");
      shot((pre + "tools").c_str());
      key(OK);
      key(RETURN);
    } else {
      tapAt(W - 26, top + 118);   // the needle
    }
    pass(2500, 20);
    EXPECT_NEAR(atof(hook("map turn").c_str()), 90, 1.6);
    shot((pre + "east").c_str());
    size_t i = 0;
    for (int d = 24; d <= 60; d += 12) for (int k : { -1, 1 }) for (int j : { -1, 1 }) EXPECT_EQ(px(d * j, -d * k), was[i++]) << d << " " << k << " " << j;
    if (keys) {   // the arrows as the screen is: right is south
      float z, x0, y0, x1, y1;
      ASSERT_EQ(sscanf(hook("map").c_str(), "%f,%f,%f", &z, &x0, &y0), 3);
      key(RIGHT);
      ASSERT_EQ(sscanf(hook("map").c_str(), "%f,%f,%f", &z, &x1, &y1), 3);
      EXPECT_NEAR(x1, x0, 0.01);
      EXPECT_GT(y1, y0 + 0.05);
    }
    // South-east: corners in view, and nothing of the card's missing.
    for (int i = 0; i < 12; i++) {
      snprintf(at, sizeof(at), "fakegps %.6f,%.6f,300", 50.3 - i * 0.00005, 19.9523 + i * 0.000078);
      cli(at);
      pass(1000, 50);
    }
    EXPECT_NEAR(atof(hook("map turn").c_str()), 135, 6);
    shot((pre + "southeast").c_str());
    openScreen("areasel");
    pass(200, 20);
    EXPECT_EQ(hook("map turn"), "0.0") << "a frame is north up";
    shot((pre + "area").c_str());
    cli("fakegps off");
  });
}

// The same under a finger: the row over the keys, a tap puts the word in.
TEST(LvglScreens, WordsOffered) {
  for (bool polish : { false, true }) {
    with(polish ? "words pl" : "words", [&] {
      const std::string pre = polish ? "w-pl-" : "w-";
      inPolish(polish);
      sim_keys_ui(0);
      FakeNode ann(431, "Ann");
      ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
      ann.dm("Are you coming?");
      pass(3000, 50);
      openScreen("chats");
      tap("Ann");
      pass(400, 20);
      ASSERT_EQ(screen(), "thread");
      tapAt(180, 222);                         // the field
      pass(600, 20);
      shot((pre + "empty").c_str());
      cli(polish ? "compose juz prz" : "compose I am wai");
      pass(200, 20);
      shot((pre + "offered").c_str());
      const std::string word = split(hook("words"), '|')[0];
      tapKey(word.c_str());
      pass(200, 20);
      EXPECT_EQ(cli("compose"), std::string(polish ? "> juz " : "> I am ") + word + " ");
      shot((pre + "in").c_str());
      openScreen("quick");
      pass(300, 20);
      tap("OK");
      pass(600, 20);
      tapKey(LV_SYMBOL_BACKSPACE); tapKey(LV_SYMBOL_BACKSPACE);
      tapKey("w"); tapKey("i");
      pass(200, 20);
      shot((pre + "quick").c_str());
      for (const char* page : { "bot", "sos" }) {   // a field in a titled popup, its placeholders under it
        openScreen(page);
        pass(300, 20);
        tap(page[0] == 'b' ? polish ? "Odpowiedź" : "Reply" : polish ? "Wiadomość" : "Message");
        pass(600, 20);
        tapKey("w"); tapKey("i");
        pass(200, 20);
        EXPECT_NE(hook("words"), "");
        shot((pre + page).c_str());
      }
    });
  }
}

// What the receiver hears, on the lock screen (ui-lvgl/LockCard.h).
TEST(LvglKeysUi, LockShowsTheReceiver) {
  for (bool polish : { false, true }) {
    with(polish ? "lock card pl" : "lock card", [&] {
      const std::string pre = polish ? "lock-pl-" : "lock-";
      inPolish(polish);
      sim_keys_ui(1);
      hook("fakegps 50.061430,19.936580,219");
      cli("set lock on");
      sim_sdr(1);
      auto look = [&](const char* name) {
        if (lit()) power(200);
        pass(1500, 50);
        power(200);
        pass(1500, 50);
        ASSERT_TRUE(isLocked());
        shot((pre + name).c_str());
        whole();
      };
      auto open = [&] { key(OK, 1300); EXPECT_FALSE(isLocked()); };
      openScreen("home");
      look("none");
      open();
      openScreen("fm");
      pass(4000, 20);
      look("fm");
      EXPECT_TRUE(there("102.3  ESKA"));
      open();
      EXPECT_EQ(screen(), "fm") << "still there";
      FakeNode ann(431, "Ann");
      ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
      key(OK);   // muted
      look("fm-muted");
      open();
      key(LEFT, 1300);                // to a station that says more than fits a line
      look("fm-long");
      bool first = false, last = false;
      for (int i = 0; i < 10; i++) { first |= hinted(lv_layer_top(), "Golden hits all day long, news"); last |= hinted(lv_layer_top(), "on the hour, weather after that"); pass(1000, 50); if (!lit()) power(200); }
      EXPECT_TRUE(first && last) << "a line of it at a time";
      open();
      openScreen("scan");
      pass(6000, 20);
      look("scan");
      open();
      openScreen("sonde");
      for (int i = 0; i < 50 && !there("S1234567"); i++) pass(200, 20);
      for (int i = 0; i < 20; i++) { pass(9000, 50); key(DOWN); }
      look("sonde");
      open();
      openScreen("air");
      pass(9000, 50);
      look("air");
      EXPECT_TRUE(there("+36 m"));
      ann.dm("Are you there?");
      pass(6000, 50);
      if (!lit()) power(200);
      shot((pre + "unread").c_str());
      whole();
      cli("set lock.pin 4826");
      pass(2500, 50);
      if (!lit()) power(200);
      whole();
      shot((pre + "pin").c_str());
      cli("set lock.pin ");
      sim_sdr(0);
    });
  }
}

// The receiver lent to a computer (UsbRxScreen.h): asked for over USB, from any screen, till it is asked no more.
TEST(LvglKeysUi, SamplesForAComputer) {
  for (bool polish : { false, true }) {
    const std::string pre = polish ? "k-pl-usbrx" : "k-usbrx";
    with(pre.c_str(), [&] {
      EXPECT_EQ(cli("iq"), "Unknown command") << "a board without the receiver";
      sim_sdr(1);
      sim_keys_ui(1);
      inPolish(polish);
      openScreen("usbrx");
      pass(400, 20);
      EXPECT_TRUE(there(polish ? "Czeka na komputer" : "Waiting for the computer"));
      EXPECT_FALSE(there(polish ? "Mesh wstrzymany" : "Mesh paused")) << "not yet";
      shot((pre + "-waits").c_str());
      openScreen("chats");
      EXPECT_EQ(cli("iq"), "> 0,100000000,0,0,0,0,0,0,0");
      EXPECT_EQ(cli("iq on 50000000").substr(0, 5), "Error") << "below what it hears";
      EXPECT_EQ(cli("iq on 100300000 14").substr(0, 5), "Error");
      EXPECT_EQ(cli("iq on 100300000"), "> 100300000,250000");
      EXPECT_EQ(screen(), "usbrx");
      auto field = [](int i) { auto f = split(hook("iq"), ','); return (int)f.size() > i ? atol(f[i].c_str()) : -1; };
      for (int i = 0; i < 20; i++) { pass(1000, 20); field(0); }
      EXPECT_EQ(field(0), 1) << "as long as it is asked";
      EXPECT_NEAR(field(4), 20 * 250000 / 512, 1200);
      EXPECT_EQ(cli("iq on 446018750 7"), "> 446018750,250000");
      pass(600, 20);
      EXPECT_EQ(field(1), 446018750);
      EXPECT_EQ(field(2), 7);
      EXPECT_TRUE(there("446.01875"));
      if (!lit()) { power(200); pass(1000, 20); }
      shot((pre + "-on").c_str());
      EXPECT_EQ(cli("iq test").substr(0, 5), "Error") << "not in the middle of it";
      pass(12000, 50);
      EXPECT_EQ(field(0), 0) << "the program went without a word";
      EXPECT_TRUE(there(polish ? "Czeka na komputer" : "Waiting for the computer"));
      EXPECT_EQ(cli("iq on 100300000"), "> 100300000,250000");
      pass(600, 20);
      EXPECT_EQ(cli("iq off"), "OK");
      EXPECT_EQ(field(0), 0);
      EXPECT_EQ(cli("iq on 100300000"), "> 100300000,250000");
      pass(600, 20);
      if (!lit()) power(200);
      key(RETURN);
      EXPECT_EQ(screen(), "receiver") << "taken back on the device";
      pass(600, 20);
      EXPECT_EQ(field(0), 0);
      sim_sdr(0);
    });
  }
}
