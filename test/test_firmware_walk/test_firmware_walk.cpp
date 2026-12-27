#include <cstdlib>
#include <map>
#include <random>   // before Arduino.h's macros
#include <set>

#include "../firmware/Walks.h"

#include "SimDisplayDriver.h"
#include "TextFit.h"
#include "MyMesh.h"
#include "UITask.h"
#include "../../examples/companion_radio/ui-core/UiCore.h"
#include "SimSensorManager.h"

// Every ui-new screen under random keys, on a device full of long names, with
// things coming in meanwhile. The device must go on answering, nothing may be
// read or written out of place (the screen envs of variants/sim/platformio.ini
// are built with the sanitizers), and no text may be drawn past
// the edge or cut inside a letter.
//
// Each walk is a device of its own, started on the files the one before left;
// a Restart picked on the way ends it, as it should. The same keys every run:
// WALK_SEED takes others, WALKS and WALK_KEYS more of them. WALK_LOG=1 says
// each key as it goes, for finding the one that did it.

using namespace fw;

extern DISPLAY_CLASS display;
extern UITask ui_task;

namespace {

const char* const SCREENS[] = { "home", "settings", "messages", "tools", "nearby", "dashboard", "auto-advert", "battery", "live-share",
                                "locator", "trail", "compass", "repeater", "clock", "flashlight", "sos", "bot", "ringtone", "status" };

std::string screen() { return split(hook("ui"), '|')[0]; }

// What is wrong with a text on the screen: past an edge, or ending in half a
// letter; "" when nothing is.
std::string wrong(const SimText& t) {
  if (t.s.find_first_not_of(' ') == std::string::npos) return "";
  if (textfit::wholeChars(t.s.c_str(), t.s.size()) != t.s.size()) return "half a letter";
  if (t.x < 0 || t.y < 0 || t.x + t.w > display.width() || t.y + t.h > display.height()) return "past the edge";
  return "";
}

// The texts at fault, once for each screen and text; in a file, since a walk
// may end in a restart. Only one still there a while later: a tab bar turning
// and a banner coming down pass the edge on their way.
const std::string AT_FAULT = "/at_fault.txt";
void lookAtTexts(const std::string& keys) {
  static std::set<std::string> told;
  std::set<std::string> now;
  auto name = [](const SimText& t) { return "'" + t.s + "' " + std::to_string(t.x) + "," + std::to_string(t.y); };
  for (const SimText& t : sim_texts_shown()) if (!wrong(t).empty() && !told.count(screen() + t.s)) now.insert(name(t));
  if (now.empty() || !display.isOn()) return;
  std::map<std::string, int> seen;
  for (int look = 0; look < 3; look++) {   // three times: another banner may be on its way
    pass(1100 + 170 * look, 50);
    std::set<std::string> here;
    for (const SimText& t : sim_texts_shown()) here.insert(name(t));
    for (const std::string& k : here) seen[k]++;
  }
  if (!display.isOn()) return;   // off: the last frame, wherever it stopped
  for (const SimText& t : sim_texts_shown()) {
    if (!now.count(name(t)) || seen[name(t)] < 3 || !told.insert(screen() + t.s).second) continue;
    std::ofstream(std::string(DATA) + AT_FAULT, std::ios::app)
        << screen() << ": '" << t.s << "' " << wrong(t) << " (" << t.x << "," << t.y << " " << t.w << "x" << t.h << ")  after " << keys << "\n";
  }
}

struct Walk {
  std::mt19937 rng;
  std::string keys;
  explicit Walk(uint32_t seed) : rng(seed) { }
  uint32_t under(uint32_t n) { return rng() % n; }

  void key() {
#ifdef PIN_USER_BTN   // the one-button UI: its gestures
    static const char* const K[] = { "click", "click", "click", "double", "long", "long", "long", "hold" };
    const std::string cmd = std::string("btn ") + K[under(8)], k = cmd.substr(4);
#else
    static const char* const K[] = { "down", "down", "down", "up", "up", "right", "right", "left", "enter", "enter", "enter", "cancel", "menu", "next", "prev", "select" };
    std::string k = K[under(16)];
    if (under(12) == 0) k += " long";
    const std::string cmd = "key " + k;
#endif
    keys += " " + k;
    if (keys.size() > 160) keys.erase(0, keys.size() - 160);
    if (getenv("WALK_LOG")) fprintf(stderr, "%s|%s\n", screen().c_str(), k.c_str());
    ASSERT_EQ(cli(cmd), "OK") << keys;
  }

  void go(uint32_t presses) {
    FakeNode ann(401 + under(3), "Świętosława Ćwierćnuta");
    ann.add(under(2) ? ADV_CHAT : ADV_REPEATER);
    FakeNode hill(410, "Wzgórze Lubań");
    hill.add();
    for (uint32_t i = 0; i < presses; i++) {
      if (i % 25 == 0) {
        const bool admin = under(12) == 0;
        const std::string s = admin ? "admin " + hill.hex() : SCREENS[under(sizeof(SCREENS) / sizeof(SCREENS[0]))];
        cli("screen on");
        ASSERT_EQ(cli("open " + s), "OK") << s;
        if (admin && under(4)) { cli("admin login password"); hill.serve(2000); }
        keys = s + ":";
        pass(200);
      }
      key();
      if (::testing::Test::HasFatalFailure()) return;
      pass(under(20) ? 150 : 4000, 50);
      if (under(30) == 0) ann.dm(SAY[under(8)], deviceTime() + i);
      if (under(60) == 0) cli("fakegps 50.0" + std::to_string(10000 + under(80000)) + ",19.93");
      if (under(150) == 0) cli("fakegps off");
      lookAtTexts(keys);
      for (const Frame& raw : sent()) hill.take(raw);   // the admin screen's repeater answers
    }
    ASSERT_NE(cli("ver"), "(none)") << "no answer after" << keys;
  }
};

}  // namespace

TEST(Walk, EveryScreenUnderRandomKeys) {
  std::filesystem::remove_all(DATA);
  const uint32_t seed = env("WALK_SEED", 1), walks = env("WALKS", 12), presses = env("WALK_KEYS", 400);
  for (uint32_t w = 0; w < walks; w++) {
    sim_hold_clock(HELD_FROM + (seed + w) * 7919);   // the same walk every run
    device(("walk " + std::to_string(seed + w)).c_str(), [&] {
      pass(9000);   // past the splash, and the 8 s in which a held Enter is the CLI rescue
      inPolish(w % 2);
      fill();
      Walk(seed + w).go(presses);
    });
    if (HasFatalFailure()) return;
  }
  EXPECT_EQ(readFile(AT_FAULT), "");
}

// The screen as a picture (PBM), three pixels a pixel, in WALK_SHOTS=<folder>.
static void shot(const std::string& name) {
  const char* d = getenv("WALK_SHOTS");
  if (!d) return;
  const int k = 3, w = display.width() * k, h = display.height() * k;
  std::ofstream f(std::string(d) + "/" + name + ".pbm");
  f << "P1 " << w << " " << h << "\n";
  for (int y = 0; y < h; y++) {
    for (int x = 0; x < w; x++) f << (display.lit(x / k, y / k) ? '1' : '0');
    f << "\n";
  }
}

// What is shown now: no text past an edge or over another one.
static void fits(const std::string& what) {
  shot(what);
  const auto t = sim_texts_shown();
  for (size_t i = 0; i < t.size(); i++) {
    if (t[i].s.find_first_not_of(' ') == std::string::npos) continue;
    EXPECT_EQ(wrong(t[i]), "") << what << ": '" << t[i].s << "'";
    for (size_t j = 0; j < i; j++) {
      const bool apart = t[i].x >= t[j].x + t[j].w || t[j].x >= t[i].x + t[i].w || t[i].y >= t[j].y + t[j].h || t[j].y >= t[i].y + t[i].h;
      EXPECT_TRUE(apart) << what << ": '" << t[i].s << "' over '" << t[j].s << "'";
    }
  }
}

// Status > Sky, its plot and its bars, laid out for every shape of screen: no
// text past an edge or over another one.
TEST(Walk, TheSkyFitsTheScreen) {
  std::filesystem::remove_all(DATA);
  for (bool polish : { false, true }) {
    device(polish ? "sky pl" : "sky", [&] {
      pass(9000);
      inPolish(polish);
      const std::string lang = polish ? "-pl" : "";
      cli("screen on");
      ASSERT_EQ(cli("open status"), "OK");
      auto look = [&](const std::string& what) { fits("sky-" + what + lang); };
      auto shows = [](const char* s) {
        for (const SimText& t : sim_texts_shown()) if (t.s.find(s) != std::string::npos) return true;
        return false;
      };
      for (int i = 0; i < 6 && !shows("PDOP"); i++) { ASSERT_EQ(cli("key right"), "OK"); pass(1500, 50); }
      ASSERT_TRUE(shows("PDOP")) << "no Sky tab";
      look("plot-nofix");
      for (int i = 0; i < 4; i++) { pass(10000, 100); cli("screen on"); }   // not asleep: a key would only wake it
      pass(16000, 100);
      cli("screen on");
      EXPECT_TRUE(shows("TTFF"));
      look("plot");
      ASSERT_EQ(cli("key enter"), "OK");
      pass(1500, 50);
      EXPECT_FALSE(shows("TTFF"));
      look("bars");
    });
    if (HasFatalFailure()) return;
  }
}

// Status > Sensors: the day's lines, its trend, every part scrolled into view.
TEST(Walk, TheSensorsFitTheScreen) {
  std::filesystem::remove_all(DATA);
  for (bool polish : { false, true }) {
    device(polish ? "sensors pl" : "sensors", [&] {
      pass(9000);
      inPolish(polish);
      const std::string lang = polish ? "-pl" : "";
      auto shows = [](const char* s) {
        for (const SimText& t : sim_texts_shown()) if (t.s.find(s) != std::string::npos) return true;
        return false;
      };
      auto look = [&](const std::string& what) {
        cli("screen on");
        ASSERT_EQ(cli("open status"), "OK");
        const char* tab = polish ? "Temperatura" : "Temperature";
        for (int i = 0; i < 6 && !shows(tab); i++) { ASSERT_EQ(cli("key right"), "OK"); pass(1500, 50); }
        ASSERT_TRUE(shows(tab)) << "no Sensors tab";
        bool trend = false;
        for (int i = 0; i < 6; i++) {
          fits("sensors-" + what + "-" + std::to_string(i) + lang);
          trend |= shows(polish ? "spada" : "falling");
          ASSERT_EQ(cli("key down"), "OK");
          pass(1500, 50);
        }
        EXPECT_EQ(trend, what == "day") << what;
      };
      SimSensorManager::setEnvTemperature(21);
      look("alone");
      // A day of it: a warm afternoon, the glass falling at the end.
      for (int i = 0; i < 100; i++) {
        const float day = sinf((i - 30) * 6.283f / 96);
        SimSensorManager::setEnvTemperature(12 + 9 * day);
        SimSensorManager::setWeather(60 - 20 * day, 1014 - (i > 80 ? (i - 80) * 0.25f : 0));
        pass(900000, 30000);
      }
      look("day");
      SimSensorManager::setWeather(0, 0);
    });
    if (HasFatalFailure()) return;
  }
}

// Clock tools > Alarm, one of them, and one ringing with Snooze on (drawn over
// what was there, so only looked at).
TEST(Walk, TheAlarmsFitTheScreen) {
  std::filesystem::remove_all(DATA);
  for (bool polish : { false, true }) {
    device(polish ? "alarms pl" : "alarms", [&] {
      pass(9000);
      inPolish(polish);
      const std::string lang = polish ? "-pl" : "";
      auto press = [](const char* k) { cli("screen on"); ASSERT_EQ(cli(std::string("key ") + k), "OK"); pass(1500, 50); };
      cli("set tz.offset 0");
      cli("set alarm2.time 06:45");
      cli("set alarm2.days mon,tue,wed,thu,fri");
      cli("set alarm3.days mon,sat");
      cli("set alarm3 on");
      cli("set alarm.snooze 15 min");
      cli("screen on");
      ASSERT_EQ(cli("open clock"), "OK");
      pass(1500, 50);
      fits("clock-tools" + lang);
      press("enter");
      fits("alarms" + lang);
      press("enter");
      fits("alarm" + lang);
      press("cancel");
      const unsigned at = (unsigned)(deviceTime() / 60 + 1);
      char hm[8];
      snprintf(hm, sizeof(hm), "%02u:%02u", at / 60 % 24, at % 60);
      cli(std::string("set alarm.time ") + hm);
      cli("set alarm on");
      UiCore& core = ui_task.core();
      for (int i = 0; i < 80 && !core.clock.isRinging(); i++) pass(1000, 100);
      ASSERT_TRUE(core.clock.isRinging());
      pass(1500, 50);
      shot("alarm-rings" + lang);
      press("enter");
      ASSERT_TRUE(core.clock.snoozed());
      pass(5000, 50);
      cli("screen on");
      for (int i = 0; i < 4; i++) press("down");
      fits("alarm-put-off" + lang);
#if defined(PIN_USER_BTN)   // one button, locked: a click puts it off, a double click stops it
      {
        ASSERT_EQ(cli("btn click"), "OK");
        ui_task.toggleLock();
        for (const bool stop : { false, true }) {
          for (int i = 0; i < 16 * 60 && !core.clock.isRinging(); i++) pass(1000, 100);
          ASSERT_TRUE(core.clock.isRinging());
          ASSERT_EQ(cli(stop ? "btn double" : "btn click"), "OK");
          pass(500, 50);
          EXPECT_FALSE(core.clock.isRinging());
          EXPECT_EQ(core.clock.snoozed(), !stop);
        }
      }
#endif
    });
    if (HasFatalFailure()) return;
  }
}

// A channel's options, with the longest of its Notif choices.
TEST(Walk, TheChannelsOptionsFitTheScreen) {
  std::filesystem::remove_all(DATA);
  for (bool polish : { false, true }) {
    device(polish ? "options pl" : "options", [&] {
      pass(9000);
      inPolish(polish);
      cli("chadd 1 #bots");
      ASSERT_EQ(cli("set channels.untilread #bots,Public"), "OK");
      cli("screen on");
      ASSERT_EQ(cli("open messages"), "OK");
      for (const char* k : { "down", "enter", "menu" }) { ASSERT_EQ(cli(std::string("key ") + k), "OK"); pass(1500, 50); }
      shot(std::string("options") + (polish ? "-pl" : ""));
      bool shown = false;
      for (const SimText& t : sim_texts_shown()) {
        if (t.s.find(polish ? "Do odczytu" : "Until read") == std::string::npos) continue;
        shown = true;
        EXPECT_EQ(wrong(t), "") << t.s;
      }
      EXPECT_TRUE(shown);
      // The channel as a QR code, from there: Delete's row is the last, it's before.
      for (const char* k : { "up", "up", "enter" }) { ASSERT_EQ(cli(std::string("key ") + k), "OK"); pass(500, 50); }
      fits(std::string("channel-qr") + (polish ? "-pl" : ""));
      ASSERT_FALSE(sim_texts_shown().empty());
      bool told = false;   // on a square screen one line fits under the code
      for (const SimText& t : sim_texts_shown()) told = told || t.s == (polish ? "Zeskanuj" : "Scan to join") || t.s == (polish ? "Kod QR" : "QR code");
      EXPECT_TRUE(told);
      cli("key enter");
      pass(500, 50);
      EXPECT_EQ(screen(), "messages");
    });
    if (HasFatalFailure()) return;
  }
}

// Tools > Trail, recorded and stopped: what it came to, every block of it.
TEST(Walk, TheTrailsSummaryFitsTheScreen) {
  std::filesystem::remove_all(DATA);
  for (bool polish : { false, true }) {
    device(polish ? "summary pl" : "summary", [&] {
      pass(9000);
      inPolish(polish);
      const std::string lang = polish ? "-pl" : "";
      auto shows = [](const char* s) {
        for (const SimText& t : sim_texts_shown()) if (t.s.find(s) != std::string::npos) return true;
        return false;
      };
      auto press = [](const char* k) { cli("screen on"); ASSERT_EQ(cli(std::string("key ") + k), "OK"); pass(1500, 50); };
      hike();
      cli("screen on");
      ASSERT_EQ(cli("open trail"), "OK");
      pass(1500, 50);
      fits("trail-live" + lang);
      press("menu");
      press("enter");                  // Stop tracking
      EXPECT_EQ(hook("trail")[0], '0');
      pass(3000, 50);
      cli("screen on");
      pass(1500, 50);
      fits("trail-summary" + lang);
      EXPECT_TRUE(shows(polish ? "Podsumowanie" : "Trail summary"));
      std::string all;
      for (int i = 0; i < 6; i++) {
        for (const SimText& t : sim_texts_shown()) all += t.s + "|";
        press("down");
        if (i < 5) fits("trail-summary" + std::to_string(i + 1) + lang);
      }
      for (const char* want : { polish ? "W ruchu" : "In motion", polish ? "Sygn" : "Signal", "km", "669 m", "1375 m" })
        EXPECT_NE(all.find(want), std::string::npos) << want << " in " << all;
    });
    if (HasFatalFailure()) return;
  }
}

// Clock tools > Daylight, a winter's day and a summer one, the far north, and
// with nothing to work it out from; the clock page's Sunrise and Sunset.
TEST(Walk, TheDaylightFitsTheScreen) {
  std::filesystem::remove_all(DATA);
  for (bool polish : { false, true }) {
    device(polish ? "sun pl" : "sun", [&] {
      pass(9000);
      inPolish(polish);
      const std::string lang = polish ? "-pl" : "";
      auto shown = [] {
        std::string all;
        for (const SimText& t : sim_texts_shown()) all += t.s + "|";
        return all;
      };
      auto press = [](const char* k) { cli("screen on"); ASSERT_EQ(cli(std::string("key ") + k), "OK"); pass(1500, 50); };
      cli("set tz.offset 1");
      cli("set clock.gps off");
      cli("time 1798282800");   // 2026-12-26 11:00 UTC
      cli("set home.field1 Sunrise");
      cli("set home.field2 Sunset");
      cli("screen on");
      ASSERT_EQ(cli("open clock"), "OK");
      pass(1500, 50);
      for (int i = 0; i < 4; i++) press("down");
      press("enter");
      fits("sun-nowhere" + lang);
      EXPECT_NE(shown().find(polish ? "Pozycja nieznana" : "Position unknown"), std::string::npos) << shown();
      cli("fakegps 50.061430,19.936580,219");
      pass(3000, 50);
      std::string all;
      auto both = [&](const std::string& name) {   // the sky, the times (one page on a tall screen)
        press("up");
        press("up");
        fits(name + lang);
        all = shown();
        press("down");
        fits(name + "-times" + lang);
        all += shown();
        press("down");
      };
      both("sun-winter");
      for (const char* want : { "07:38", "15:43", "8h05m" }) EXPECT_NE(all.find(want), std::string::npos) << want << " in " << all;
      ASSERT_EQ(cli("set clock.12h on"), "OK");
      both("sun-12h");
      for (const char* want : { "7:38", "3:43", "4:22" }) EXPECT_NE(all.find(want), std::string::npos) << want << " in " << all;
      EXPECT_EQ(all.find("15:43"), std::string::npos) << all;
      cli("set clock.12h off");
      for (int i = 0; i < 3; i++) press("right");
      fits("sun-later" + lang);
      EXPECT_NE(shown().find("29"), std::string::npos) << shown();
      press("enter");   // today
      cli("fakegps 78.220000,15.650000,20");
      pass(3000, 50);
      both("sun-north");
      EXPECT_NE(all.find("--"), std::string::npos) << all;
      cli("time 1782030600");   // 2026-06-21 08:30 UTC
      pass(3000, 50);
      both("sun-north-summer");
      cli("fakegps 50.061430,19.936580,219");
      pass(3000, 50);
      both("sun-summer");
      cli("time 1782075600");   // and by night
      pass(3000, 50);
      both("sun-night");
      press("cancel");
      press("cancel");
      cli("open home");
      pass(1500, 50);
      shot("sun-fields" + lang);
    });
    if (HasFatalFailure()) return;
  }
}

// A text field on a CardKB in every script, its hints and its grid.
TEST(Walk, TheCardKBsFieldFitsTheScreen) {
  std::filesystem::remove_all(DATA);
  for (bool polish : { false, true }) {
    device(polish ? "cardkb pl" : "cardkb", [&] {
      pass(9000);
      inPolish(polish);
      const std::string lang = polish ? "-pl" : "";
      cli("set keyboard.additional Latin");
      const char* const FORMS[][3] = { { "Cyrillic", "Russian", "ru" }, { "Cyrillic", "Phonetic", "ph" }, { "Greek", "Russian", "el" } };
      for (const auto& f : FORMS) {
        cli(std::string("set keyboard.alphabet ") + f[0]);
        cli(std::string("set keyboard.cyrillic ") + f[1]);
        for (const char* mode : { "Compact", "Full" }) {
          cli(std::string("set keyboard.cardkb ") + mode);
          cli("open home"); pass(500, 50);
          cli("open nearby"); pass(500, 50);
          cli("type Ghbdtn");
          pass(500, 50);
          fits(std::string("cardkb-") + f[2] + "-" + mode + lang);
          cli("cardkb af"); pass(500, 50);   // Latin
          fits(std::string("cardkb-") + f[2] + "-" + mode + "-latin" + lang);
          cli("cardkb 9a"); pass(500, 50);   // its accents
          shot(std::string("cardkb-") + f[2] + "-" + mode + "-accents" + lang);
          cli("key cancel"); pass(300, 50); cli("key cancel"); pass(300, 50);
        }
      }
      // Settings > Keyboard's rows, a language's hint and a held Cyrillic key.
      cli("set keyboard.alphabet Latin"); cli("set keyboard.cardkb Compact"); cli("set keyboard.alt Latviešu");
      cli("open nearby"); pass(500, 50); cli("type a"); pass(500, 50);
      fits("cardkb-language" + lang);
      cli("key cancel"); pass(300, 50);
      cli("set keyboard.alphabet Cyrillic"); cli("set keyboard.cardkb Full");
      cli("open home"); pass(500, 50); cli("open nearby"); pass(500, 50); cli("type a"); pass(300, 50);
      cli("key down"); pass(300, 50); cli("key down"); pass(300, 50); cli("key up"); pass(300, 50);
      for (int k = 0; k < 9; k++) { cli("key right"); pass(200, 50); }
      cli("key menu"); pass(500, 50);
      shot("grid-variants" + lang);
      cli("key cancel"); pass(300, 50); cli("key cancel"); pass(300, 50);
    });
    if (HasFatalFailure()) return;
  }
}

// Nodes > a repeater > Its neighbours: both orders, one in full, the last page.
TEST(Walk, TheNeighboursFitTheScreen) {
  std::filesystem::remove_all(DATA);
  for (bool polish : { false, true }) {
    device(polish ? "neighbours pl" : "neighbours", [&] {
      pass(9000);
      inPolish(polish);
      const std::string lang = polish ? "-pl" : "";
      auto press = [](const char* k) { cli("screen on"); ASSERT_EQ(cli(std::string("key ") + k), "OK"); pass(1500, 50); };
      FakeNode hill(410, "Wzgórze Lubań"), far(411, "Świętosława Ćwierćnuta"), near(412, "Turbacz");
      hill.advert(ADV_REPEATER, 49.55, 20.33);
      far.advert(ADV_REPEATER, 49.30, 19.95);
      near.advert(ADV_REPEATER, 49.54, 20.11);
      pass(1000);
      ASSERT_EQ(hill.add(), RESP_OK);
      ASSERT_EQ(far.add(), RESP_OK);
      ASSERT_EQ(near.add(), RESP_OK);
      hill.asked = neighbourhood({ { far.key(), 45 * 60, -51 }, { near.key(), 90, 50 } }, 40);
      cli("screen on");
      ASSERT_EQ(cli("open admin " + hill.hex()), "OK");
      ui_task.core().admin.login("password");
      hill.serve(2000);
      cli("screen on");
      ASSERT_EQ(cli("open admin " + hill.hex()), "OK");   // logged in now: no keyboard
      pass(1500, 50);
      press("right"); press("right"); press("up");   // Routing, its last row
      fits("neighbours-row" + lang);
      press("enter");
      shot("neighbours-asking" + lang);
      hill.serve(3000);
      cli("screen on");
      pass(1500, 50);
      fits("neighbours" + lang);
      ASSERT_EQ(ui_task.core().neighbours.count(), 14);
      press("up");
      fits("neighbours-more" + lang);
      press("down");
      press("enter");
      fits("neighbours-one" + lang);
      press("cancel");
      press("right");
      hill.serve(3000);
      cli("screen on");
      pass(1500, 50);
      fits("neighbours-latest" + lang);
      hill.answer = false;
      press("left");
      for (int i = 0; i < 6; i++) { pass(10000); cli("screen on"); }
      pass(1500, 50);
      fits("neighbours-no-reply" + lang);
      hill.answer = true;
      hill.asked = neighbourhood({}, 0);
      press("enter");
      hill.serve(3000);
      cli("screen on");
      pass(1500, 50);
      fits("neighbours-none" + lang);
      // A weak one by a long name: the name cut, never the figure.
      hill.asked = neighbourhood({ { far.key(), 45 * 60, -51 }, { near.key(), 90, 50 } }, 2);
      press("enter");
      hill.serve(3000);
      cli("screen on");
      pass(1500, 50);
      fits("neighbours-weak" + lang);
      bool whole = false;
      for (const SimText& t : sim_texts_shown()) whole = whole || (t.s.find("-12.8") != std::string::npos && t.s.find("dB") != std::string::npos);
      EXPECT_TRUE(whole);
    });
    if (HasFatalFailure()) return;
  }
}

FIRMWARE_TEST_MAIN_NO_DEVICE()
