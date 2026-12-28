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

// Where the frame stands: the text under it.
lv_obj_t* frame() {
  lv_obj_t* sys = lv_layer_sys();
  for (uint32_t i = 0; i < lv_obj_get_child_count(sys); i++) {
    lv_obj_t* o = lv_obj_get_child(sys, i);
    if (lv_obj_get_style_border_width(o, LV_PART_MAIN) >= 2 && !lv_obj_is_hidden(o)) return o;
  }
  return nullptr;
}
bool on(const std::string& what) {
  int x, y;
  lv_obj_t* f = frame();
  if (!f || !where(what, x, y)) return false;
  lv_area_t a;
  lv_obj_get_coords(f, &a);
  return x >= a.x1 && x <= a.x2 && y >= a.y1 && y <= a.y2;
}
// The frame led to it: towards it while it's in view, else on down the page.
// `matrix`: a key of a keyboard, not a label.
void goTo(const std::string& what, bool matrix = false) {
  for (int i = 0; i < 60; i++) {
    int x, y;
    lv_obj_t* f = frame();
    ASSERT_NE(f, nullptr) << "no frame on " << screen();
    lv_area_t a;
    lv_obj_get_coords(f, &a);
    if (!where(what, x, y, matrix)) { key(DOWN); continue; }
    if (x >= a.x1 && x <= a.x2 && y >= a.y1 && y <= a.y2) return;
    key(y > a.y2 ? DOWN : y < a.y1 ? UP : x > a.x2 ? RIGHT : LEFT);
  }
  FAIL() << "the frame doesn't reach '" << what << "' on " << screen();
}
void goToKey(const std::string& k) { goTo(k, true); }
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
    EXPECT_TRUE(there("Reboot"));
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
    ASSERT_NE(frame(), nullptr) << "the first key brings the frame";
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
    for (int i = 0; i < 6 && !there("Lock"); i++) key(UP);
    goTo("Lock");
    shot("x2-quick");
    key(RETURN);
    EXPECT_FALSE(there("Lock"));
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

TEST(LvglKeys, SosFromThePowerMenu) {
  for (bool polish : { false, true }) {
    with(polish ? "power sos pl" : "power sos", [&] {
      inPolish(polish);
      cli("set sos on");
      sim_power_button(1);
      pass(3000, 20);
      EXPECT_TRUE(there("SOS"));
      whole();
      shot(polish ? "x2-power-sos-pl" : "x2-power-sos");
      sim_power_button(0);
      pass(300, 20);
      key(RIGHT);
      goTo("SOS");
      key(OK);
      EXPECT_FALSE(there(polish ? "Wyłącz" : "Power off"));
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
      ASSERT_NE(frame(), nullptr) << "there without a key pressed first";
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
      ASSERT_NE(frame(), nullptr);
      EXPECT_EQ(screen(), "thread");
      shot((pre + "pad-away").c_str());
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
      EXPECT_TRUE(there(polish ? "Miejsca" : "Places"));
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
      key(OK);
      EXPECT_EQ(screen(), "thread");
      key(RETURN); key(RETURN);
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
// curve, a chart. And the map's frame for a download, which stays while the
// map moves under it.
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
      EXPECT_NE(frame(), nullptr);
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
      shot((pre + "area").c_str());
      key(OK);
      shot((pre + "area-wheel").c_str());
      key(UP);
      key(RIGHT);                     // to its buttons
      pass(300, 20);
      ASSERT_NE(frame(), nullptr);
      shot((pre + "area-bar").c_str());
      key(RETURN);
      EXPECT_EQ(screen(), "map");
      EXPECT_EQ(frame(), nullptr);
      key(RETURN);                    // the frame put away before the map is left
      EXPECT_EQ(screen(), "map");
      key(RETURN);
      EXPECT_NE(screen(), "map");
    });
  }
}

// Each place that asks for text: the field in view above the letters.
TEST(LvglKeysUi, FieldsAboveTheLetters) {
  with("keys ui fields", [] {
    sim_keys_ui(1);
    auto clear = [](const char* name) {
      pass(400, 20);
      shot(name);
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
    key(DOWN, 600); key(DOWN, 600);
    pass(200, 20);
    shot("k-f-words");
    key(RIGHT);
    pass(100, 20);
    shot("k-f-words2");
    EXPECT_TRUE(there("OK{temp}"));
    key(RETURN, 700);
    openScreen("bot");
    pass(300, 20);
    goTo("Reply"); key(OK);
    clear("k-f-bot");
    key(DOWN, 600); key(DOWN, 600);
    shot("k-f-bot1");
    key(RETURN);
    shot("k-f-bot2");
    openScreen("chats");
    pass(300, 20);
    goTo(" Add channel"); key(OK);
    pass(300, 20);
    shot("k-f-chan0");
    key(OK);
    clear("k-f-channel");
  });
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
      if (k) { goTo(word); key(OK); } else tap(word);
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
      if (k) { goTo(word); key(OK); } else tap(word);
      pass(400, 20);
      if (k) key(RETURN); else openScreen("compass");
      pass(300, 20);
      EXPECT_EQ(cli("compass.cal").find("readings"), std::string::npos) << "left: not collecting";
      EXPECT_NE(cli("compass").find("heading 70"), std::string::npos) << "the old one stays";
    });
  }
}
