#include <cstdlib>
#include <map>
#include <random>   // before Arduino.h's macros
#include <set>

#include "../firmware/FakeNode.h"
#include "../firmware/LangPacks.h"
#include "../firmware/Routes.h"

#include "SimDisplayDriver.h"
#include "TextFit.h"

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

namespace {

uint32_t env(const char* name, uint32_t otherwise) { const char* v = getenv(name); return v ? (uint32_t)atol(v) : otherwise; }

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

// The Polish texts as the configurator would put them on (tools/i18n.py).
void inPolish(bool on) {
  const std::string DIR = std::string(DATA) + "_lang";
  if (!on) { cli("lang delete"); return; }
  ASSERT_EQ(system(("python3 tools/i18n.py pack -o " + DIR + " pl > /dev/null").c_str()), 0);
  std::ifstream in(DIR + "/lang-pl.bin", std::ios::binary);
  const std::string b((std::istreambuf_iterator<char>(in)), {});
  ASSERT_EQ(sendPack(Frame(b.begin(), b.end())).size(), 3u);
}

void fill() {
  cli("fakegps 50.061430,19.936580,219");
  cli("set name Zażółć gęślą jaźń bardzo");
  static const char* const NAMES[] = { "Łódź Śródmieście 🚀", "Wzgórze św. Bronisławy", "Ann", "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW", "Pokój Rynek Główny" };
  const uint8_t types[] = { ADV_CHAT, ADV_REPEATER, ADV_CHAT, ADV_REPEATER, ADV_ROOM };
  for (int i = 0; i < 5; i++) {
    addContactFull((uint8_t)(0x21 + i), NAMES[i], types[i], i < 3, 50061430 + i * 9000, 19936580 - i * 12000, deviceTime() - i * 4000);
  }
  cli("chadd 1 #żółć-kanał-testowy-dł");
  cli("chadd 2 #bots");
  cli("histfill 1 0 12");
  cli("histfill 2 0 12 Me");
  cli("dmadd Grzegorz Brzęczyszczykiewicz");
  sendRoute({ { 0, 0 }, { 500, 300 }, { 900, 1200 }, { 1500, 1300 } }, "Szlak na Połoninę Wetlińską");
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
    const std::string say[] = { "Cześć!", std::string(150, 'W'), "długa wiadomość żółtą łódką po Śniardwach, a potem jeszcze kawałek dalej", "[SOS] help 50.1,19.9",
                                "[LOC] 50.10000,19.90000", "@[Zażółć gęślą jaźń bardzo] hej", "[WAY] Schronisko Śnieżka 50.7,15.7", "🚀🚀🚀" };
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
      if (under(30) == 0) ann.dm(say[under(8)], deviceTime() + i);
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

FIRMWARE_TEST_MAIN_NO_DEVICE()
