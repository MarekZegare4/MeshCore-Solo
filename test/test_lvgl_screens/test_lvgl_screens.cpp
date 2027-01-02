#include <lvgl.h>
#include <cstdlib>
#include <functional>
#include <vector>

#include "../firmware/Traces.h"
#include "../firmware/Touch.h"
#include "../fixtures/blue_tile_jpg.h"
#include "SimMainBoard.h"
#include "SimSensorManager.h"
#include "../firmware/Walks.h"

#include "SimNet.h"
#include "MyMesh.h"
#include "UITask.h"
#include "../../examples/companion_radio/ui-core/UiCore.h"

extern UITask ui_task;

// The ui-lvgl screens (the Wio Tracker L2) used as a person does, by touch, on
// the whole firmware: a route built, traced and found, a melody written, a
// repeater administered, an SOS sent and answered, a map area downloaded and
// deleted, the Gallery. What should come of it is checked where it ends up:
// the settings, the contact as the app reads it, the card, the air.
//
// Each test is a device of its own on an empty flash and card.
// WALK_SHOTS=<folder> keeps pictures of the screens it goes through.

using namespace fw;

static const char* const MAP_ICON = "\xEF\x89\xB9";   // UI_SYMBOL_MAP (ui-lvgl/Theme.h)

extern "C" int  sim_ui_show(const char* name);
extern "C" void sim_wifi_save(const char* ssid, const char* pass);
extern "C" void sim_wifi_keep();
extern "C" void sim_wifi_put_back();
extern "C" int  sim_wifi_buffers_zero();
extern "C" int  sim_gallery_state();

namespace {

// Everything below on a device just started.
void with(const char* what, const std::function<void()>& use) {
  cleanDevice();
  sim_hold_clock(HELD_FROM);
  device(what, [&] { pass(9000); use(); });
}

void open(FakeNode& n, const std::string& name) {
  (void)n;
  openScreen("nearby");
  tap(name);
  ASSERT_EQ(screen(), "node") << name;
}

// Every text in view as tall as its letters, and no taller than what holds it:
// none cut at the top or the bottom.
void whole() {
  auto walk = [](lv_obj_t* o, void*) -> lv_obj_tree_walk_res_t {
    if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return LV_OBJ_TREE_WALK_SKIP_CHILDREN;
    if (lv_obj_check_type(o, &lv_label_class) && lv_obj_is_visible(o) && *lv_label_get_text(o))
      EXPECT_GE(lv_obj_get_content_height(o), lv_font_get_line_height(lv_obj_get_style_text_font(o, LV_PART_MAIN))) << lv_label_get_text(o);
    lv_obj_t* in = lv_obj_get_parent(o);
    if (lv_obj_check_type(o, &lv_label_class) && lv_obj_is_visible(o) && *lv_label_get_text(o) && !lv_obj_has_flag(in, LV_OBJ_FLAG_SCROLLABLE))
      EXPECT_LE(lv_obj_get_height(o), lv_obj_get_height(in)) << lv_label_get_text(o);
    return LV_OBJ_TREE_WALK_NEXT;
  };
  lv_obj_tree_walk(lv_screen_active(), walk, nullptr);
  lv_obj_tree_walk(lv_layer_top(), walk, nullptr);
}

const uint8_t HILL = 0x11, TOWER = 0x22;
void repeaters() {
  cli("fakegps 50.061430,19.936580,219");
  ASSERT_EQ(addContactFull(HILL, "Hill", ADV_REPEATER, 0, 50071430, 19936580, deviceTime()), RESP_OK);
  ASSERT_EQ(addContactFull(TOWER, "Tower", ADV_REPEATER, 0, 50161430, 19936580, deviceTime()), RESP_OK);
}

}  // namespace

// ── Route and trace ───────────────────────────────────────────────────────────

TEST(LvglScreens, ARouteBuiltTracedAndSaved) {
  with("route", [] {
    repeaters();
    FakeNode ann(431, "Ann");
    ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
    open(ann, "Ann");
    tap("Path and trace");
    ASSERT_EQ(screen(), "route");
    EXPECT_TRUE(there("No path stored"));
    for (const char* r : { "Tower", "Hill" }) {
      tap(" Add");
      ASSERT_EQ(screen(), "route-pick");
      int xh, yh, xt, yt;
      ASSERT_TRUE(where("Hill", xh, yh) && where("Tower", xt, yt));
      EXPECT_LT(yh, yt) << "the nearer first";
      tap(r);
      ASSERT_EQ(screen(), "route");
    }
    EXPECT_TRUE(there("2 repeaters, not saved yet"));
    shot("route");
    // Hill first: its move buttons.
    tap("Hill");
    tap(LV_SYMBOL_UP);
    int xh, yh, xt, yt;
    ASSERT_TRUE(where("Hill", xh, yh) && where("Tower", xt, yt));
    EXPECT_LT(yh, yt);
    tap("Hill");

    sent();
    tap(" Trace");
    Frame pkt, hashes;
    int width = 0;
    ASSERT_TRUE(traceSent(pkt, hashes, width));
    ASSERT_EQ(width, 1);
    EXPECT_EQ(hashes, (Frame{ HILL, TOWER, HILL }));
    answer(pkt, { 40, 20, -10 }, 6);
    pass(600, 20);
    EXPECT_TRUE(there("Heard back in"));
    EXPECT_TRUE(there("10.0 / 6.0"));
    EXPECT_TRUE(there("5.0 / -2.5"));
    shot("route-traced");

    tap(" Save");
    EXPECT_TRUE(there("Path saved"));
    EXPECT_EQ(contact(ann.key()).path, (Frame{ HILL, TOWER }));
    tap(" Keep");
    EXPECT_TRUE(there("Path kept"));
    EXPECT_TRUE(contact(ann.key()).flags & 0x80);
    // A hop taken out, and back to the node: not saved, not changed.
    tap("Tower");
    tap(LV_SYMBOL_CLOSE);
    EXPECT_FALSE(there("Tower"));
    tapAt(23, 19);
    EXPECT_EQ(screen(), "node");
    EXPECT_EQ(contact(ann.key()).path, (Frame{ HILL, TOWER }));
  });
}

TEST(LvglScreens, WhereARouteStopsAndTheWayFound) {
  with("discover", [] {
    repeaters();
    FakeNode ann(431, "Ann");
    ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
    open(ann, "Ann");
    tap("Path and trace");
    tap(" Add"); tap("Hill");
    tap(" Add"); tap("Tower");
    sent();
    tap(" Trace");
    for (int i = 0; i < 120 && !there("No reply"); i++) pass(500, 50);
    ASSERT_TRUE(there("No reply: one of them didn't answer"));
    sent();
    tap(" Find where");
    Frame pkt, hashes;
    int width = 0;
    ASSERT_TRUE(traceSent(pkt, hashes, width));
    EXPECT_EQ(hashes, (Frame{ HILL }));
    answer(pkt, { 30 }, 7);
    for (int i = 0; i < 120 && !there("Stops after"); i++) pass(500, 50);
    EXPECT_TRUE(there("Stops after Hill: Tower didn't answer"));
    shot("route-stops");

    // Asked itself: it came by Tower alone, and back by Hill.
    ann.route = { TOWER };
    ann.back = { HILL };
    for (int i = 0; i < 20 && sim_scroll(80) > 0; i++) pass(60, 20);
    tap("1");
    tap(" Discover");
    ann.serve(4000);
    pass(600, 20);
    EXPECT_EQ(ann.discoveries, 1);
    for (int i = 0; i < 20 && sim_scroll(80) > 0; i++) pass(60, 20);
    shot("route-found");
    tap("There");
    shot("route-there");
    tap(LV_SYMBOL_SAVE " Save");
    EXPECT_EQ(contact(ann.key()).path, (Frame{ TOWER }));
    for (int i = 0; i < 20 && sim_scroll(80) > 0; i++) pass(60, 20);
    tap("Back");
    tap(LV_SYMBOL_SAVE " Save");
    EXPECT_EQ(contact(ann.key()).path, (Frame{ HILL }));
  });
}

// ── Melodies ──────────────────────────────────────────────────────────────────

TEST(LvglScreens, AMelodyWritten) {
  with("melody", [] {
    openScreen("settings");
    tap("Sound");
    tap("Melody 1");
    ASSERT_EQ(screen(), "melody");
    EXPECT_TRUE(there("Empty: press + to add a note"));
    tap(LV_SYMBOL_PLUS);
    tap("E");
    tap("1/4");
    tap(LV_SYMBOL_PLUS);   // a copy after it
    tap("Rest");
    tap(LV_SYMBOL_PLUS);
    tap("B");
    tap("6");
    EXPECT_TRUE(there("Melodies  3/32"));
    EXPECT_TRUE(there("E5"));
    EXPECT_TRUE(there("--"));
    EXPECT_TRUE(there("B6"));
    tap("120 BPM");
    tap("180 BPM");
    shot("melody");
    tap("Play");
    EXPECT_TRUE(there("Stop"));
    pass(6000, 30);
    EXPECT_TRUE(there("Play"));
    // The third out, and to the other one: kept on the way.
    tap(LV_SYMBOL_TRASH);
    EXPECT_TRUE(there("Melodies  2/32"));
    tap("Melody 2");
    EXPECT_TRUE(there("Melody 1 saved"));
    EXPECT_TRUE(there("Melodies  0/32"));
    EXPECT_EQ(cli("get melody.1"), "> 180 0b08");
    tap("Play");
    EXPECT_TRUE(there("Add a note first"));
    tap(LV_SYMBOL_PLUS);
    tapAt(23, 19);
    EXPECT_EQ(screen(), "settings-page");
    EXPECT_EQ(cli("get melody.2"), "> 120 29");
    EXPECT_EQ(cli("get melody.1"), "> 180 0b08");
  });
}

TEST(LvglScreens, SoundOffAndItsVolume) {
  with("sound", [] {
    openScreen("settings");
    tap("Sound");
    tap("Off");
    EXPECT_EQ(get("sound"), "Off");
    tap("Auto");
    EXPECT_EQ(get("sound"), "Auto");
    tap("On");
    EXPECT_EQ(get("sound"), "On");
  });
}

// ── Ask status ────────────────────────────────────────────────────────────────

TEST(LvglScreens, ANodeAskedForItsStatus) {
  with("askstatus", [] {
    FakeNode hill(441, "Hill");
    ASSERT_EQ(hill.add(), RESP_OK);
    std::vector<uint8_t> stats(56), lpp{ 1, 0x67, 0x00, 0xD7, 1, 0x88, 0x07, 0x85, 0xC8, 0x03, 0x09, 0x58, 0, 0, 0 };   // 21.5 C at 49.3, 19.9
    const uint16_t mv = 3912;
    const uint32_t up = 7260;
    memcpy(&stats[0], &mv, 2);
    memcpy(&stats[20], &up, 4);
    hill.asked = [&](const std::vector<uint8_t>& d) { return d[0] == 1 ? stats : lpp; };
    openScreen("nearby");
    shot("nodes");
    open(hill, "Hill");
    hill.answer = false;
    tap("Ask now");
    EXPECT_TRUE(there("Asking..."));
    for (int i = 0; i < 6; i++) { pass(10000, 50); cli("screen on"); }
    pass(500, 20);
    EXPECT_TRUE(there("Ask now"));
    EXPECT_TRUE(there("aren't logged in to it"));
    whole();
    shot("ask-no-reply");
    hill.answer = true;
    tap("Ask now");
    hill.serve(6000);
    shot("ask-told");
    EXPECT_TRUE(there("3.91 V"));
    EXPECT_TRUE(there("2h 1m"));
    whole();
    sim_scroll(200);
    pass(300, 20);
    EXPECT_TRUE(there("21.5 "));
    shot("ask-told-end");
    whole();
    hill.remove();
  });
}

// ── Find ──────────────────────────────────────────────────────────────────────

namespace {
lv_obj_t* shownOf(const lv_obj_class_t* cls) {
  struct Look { const lv_obj_class_t* cls; lv_obj_t* found; } look{ cls, nullptr };
  lv_obj_tree_walk(lv_screen_active(), [](lv_obj_t* o, void* p) -> lv_obj_tree_walk_res_t {
    Look& l = *(Look*)p;
    if (lv_obj_check_type(o, l.cls) && lv_obj_is_visible(o)) { l.found = o; return LV_OBJ_TREE_WALK_END; }
    return LV_OBJ_TREE_WALK_NEXT;
  }, &look);
  return look.found;
}
// The magnifier: the one 40 x 30 button with nothing written on it.
void tapFind() {
  lv_obj_t* found = nullptr;
  lv_obj_tree_walk(lv_screen_active(), [](lv_obj_t* o, void* p) -> lv_obj_tree_walk_res_t {
    if (lv_obj_check_type(o, &lv_button_class) && lv_obj_get_width(o) == 40 && lv_obj_get_height(o) == 30 && !lv_obj_get_child_count(o)) {
      *(lv_obj_t**)p = o;
      return LV_OBJ_TREE_WALK_END;
    }
    return LV_OBJ_TREE_WALK_NEXT;
  }, &found);
  ASSERT_NE(found, nullptr);
  lv_area_t a;
  lv_obj_get_coords(found, &a);
  tapAt((a.x1 + a.x2) / 2, (a.y1 + a.y2) / 2);
}
void findFor(const char* text) {
  tapFind();
  lv_obj_t* ta = shownOf(&lv_textarea_class);
  lv_obj_t* kb = shownOf(&lv_keyboard_class);
  ASSERT_TRUE(ta && kb);
  lv_textarea_add_text(ta, text);
  pass(100, 20);
  shot("find-typed");
  lv_obj_send_event(kb, LV_EVENT_READY, nullptr);
  pass(600, 20);
}
}  // namespace

TEST(LvglScreens, NodesFoundByName) {
  with("find", [] {
    FakeNode ann(451, "Ann"), joanna(452, "Joanna"), hill(453, "Hill");
    ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
    ASSERT_EQ(joanna.add(ADV_CHAT), RESP_OK);
    ASSERT_EQ(hill.add(), RESP_OK);
    openScreen("nearby");
    shot("find-nodes");
    whole();
    tap("Nearest"); tap("Last heard");
    tap("All"); tap("Repeaters");
    EXPECT_FALSE(there("Ann"));
    shot("find-widest");
    findFor("ANN ");               // of every type
    EXPECT_TRUE(there("\"ANN\": 2"));
    EXPECT_FALSE(there("Hill"));
    shot("find-found");
    whole();
    // A node opened and left: still searched; Back ends the search, then goes home.
    tap("Joanna");
    ASSERT_EQ(screen(), "node");
    tapAt(23, 19);
    EXPECT_EQ(screen(), "nearby");
    EXPECT_FALSE(there("Hill"));
    tapAt(23, 19);
    EXPECT_EQ(screen(), "nearby");
    EXPECT_TRUE(there("Hill"));
    EXPECT_FALSE(there("Ann")) << "the repeaters again";
    findFor("zz");
    EXPECT_TRUE(there("No such name"));
    tap(LV_SYMBOL_CLOSE);
    EXPECT_TRUE(there("Hill"));
    tapAt(23, 19);
    EXPECT_EQ(screen(), "home");

    // Who to write to: past the favourites, no repeaters.
    cli("set contacts.favourite Ann");
    ASSERT_EQ(cli("set chats.dm Favourites"), "OK");
    openScreen("contacts");
    shot("find-contacts");
    EXPECT_FALSE(there("Joanna"));
    findFor("n");
    EXPECT_TRUE(there("Joanna"));
    EXPECT_TRUE(there("\"n\": 2"));
    EXPECT_FALSE(there("Hill"));
    shot("find-contacts-found");
    whole();
    tapAt(23, 19);
    EXPECT_FALSE(there("Joanna"));
    EXPECT_TRUE(there("Ann"));
    for (FakeNode* n : { &ann, &joanna, &hill }) n->remove();
  });
}

// ── Remote admin ──────────────────────────────────────────────────────────────

TEST(LvglScreens, ARepeaterAdministered) {
  with("admin", [] {
    FakeNode hill(101, "Hill");
    ASSERT_EQ(hill.add(), RESP_OK);
    hill.on("get name", "> Hill");
    hill.on("get repeat", "> on");
    hill.on("get tx", "> 20");
    hill.on("get radio", "> 869.525,250.0,11,5");
    hill.on("set name Barn", "OK");
    hill.on("set repeat off", "OK");
    hill.on("set tx 22", "OK");
    hill.on("set radio 869.525,250.000,9,5", "OK - reboot to apply");
    hill.on("set radio 868.125,250.000,11,5", "OK - reboot to apply");
    hill.on("reboot", "OK");
    hill.on("neighbors", std::string(120, 'n'));
    auto served = [&](const std::string& until) {
      for (int i = 0; i < 100 && !there(until); i++) hill.serve(200);
      ASSERT_TRUE(there(until)) << until;
      pass(600, 20);
    };
    openScreen("admin");
    tap("Hill");
    ASSERT_EQ(screen(), "admin");
    type("password");
    served("Press to read and change");
    EXPECT_EQ(hill.logins, std::vector<std::string>{ "password" });
    shot("admin");

    tap("Name");
    served(LV_SYMBOL_BACKSPACE);
    type("Barn");
    served("Reply");
    EXPECT_EQ(hill.commands.back(), "set name Barn");
    tap("OK");

    tap("Radio");
    tap("Spreading factor");
    served("A mismatch cuts the node off");
    tap("9");
    shot("admin-sf");
    tap(" Save");
    served("reboot to apply");
    tap("OK");
    tap("Frequency (MHz)");
    served(LV_SYMBOL_BACKSPACE);
    type("868.125");
    served("reboot to apply");
    tap("OK");
    tap("Frequency (MHz)");
    served(LV_SYMBOL_BACKSPACE);
    type("99");
    EXPECT_TRUE(there("Frequency out of range"));
    tap(LV_SYMBOL_CLOSE);
    tap("TX power (dBm)");
    served(" Save");
    tap(LV_SYMBOL_PLUS); tap(LV_SYMBOL_PLUS);
    tap(" Save");
    served("Reply");
    EXPECT_EQ(hill.commands.back(), "set tx 22");
    tap("OK");

    tap("Routing");
    tap("Repeat");
    served(" Save");
    int x, y;
    ASSERT_TRUE(where("Off", x, y));
    ASSERT_TRUE(where("On", x, y));
    tapAt(x - 35, y);   // the switch between them
    tap(" Save");
    served("Reply");
    EXPECT_EQ(hill.commands.back(), "set repeat off");
    tap("OK");

    // Asked first; a tap beside it changes nothing.
    tap("Actions");
    tap("Restart");
    ASSERT_TRUE(there("Restart node?"));
    const size_t before = hill.commands.size();
    tap(LV_SYMBOL_CLOSE);
    hill.serve(1000);
    EXPECT_EQ(hill.commands.size(), before);
    tap("Restart");
    ASSERT_TRUE(where("It's offline", x, y));
    tap("Restart");   // the popup's own
    served("Reply");
    EXPECT_EQ(hill.commands.back(), "reboot");
    tap("OK");
    tap("Custom command...");
    type("neighbors");
    served("nnnnnnnn");
    shot("admin-reply");
    tap("OK");
    // No answer: a tap on the line stops waiting.
    hill.answer = false;
    tap("Sync clock");
    ASSERT_TRUE(there("Waiting for reply"));
    tap("Waiting for reply");
    EXPECT_FALSE(there("Waiting for reply"));
    tapAt(23, 19);
    EXPECT_EQ(screen(), "admin-pick");
  });
}

// A repeater's neighbours, from its node page and from Admin: the order, the
// next page, nothing told.
TEST(LvglScreens, WhomARepeaterHears) {
  for (bool polish : { false, true }) {
    with(polish ? "neighbours pl" : "neighbours", [&] {
      inPolish(polish);
      const std::string lang = polish ? "-pl" : "";
      FakeNode hill(410, "ZS-Warszewo-Północna"), far(411, "Świętosława Ćwierćnuta z Gór"), near(412, "Turbacz");
      ASSERT_EQ(hill.add(), RESP_OK);
      hill.advert(ADV_REPEATER, 49.55, 20.33);
      far.advert(ADV_REPEATER, 49.30, 19.95);
      near.advert(ADV_REPEATER, 49.54, 20.11);
      pass(1000);
      ASSERT_EQ(far.add(), RESP_OK);
      ASSERT_EQ(near.add(), RESP_OK);
      hill.asked = neighbourhood({ { far.key(), 45 * 60, -51 }, { near.key(), 90, 50 } }, 40);
      openScreen("nearby");
      tap("ZS-Warszewo-Północna");
      ASSERT_EQ(screen(), "node");
      sim_scroll(120);
      pass(400, 20);
      tap(polish ? "Jego sąsiedzi" : "Its neighbours");
      hill.serve(3000);
      pass(500, 20);
      EXPECT_TRUE(there("Turbacz"));
      EXPECT_TRUE(there("12.5 dB"));
      EXPECT_TRUE(there(polish ? "1m temu" : "1m ago"));
      whole();
      shot("summary-neighbours" + lang);
      ASSERT_EQ(ui_task.core().neighbours.count(), 14);
      for (int i = 0; i < 12; i++) sim_scroll(80);
      pass(500, 20);
      shot("summary-neighbours-more" + lang);
      tap(polish ? "Jeszcze 26" : "26 more");
      hill.serve(3000);
      EXPECT_EQ(ui_task.core().neighbours.count(), 28);
      tap(polish ? "Słyszany" : "Heard");
      hill.serve(3000);
      pass(500, 20);
      whole();
      shot("summary-neighbours-latest" + lang);
      hill.answer = false;
      tap(polish ? "Sygnał" : "Signal");
      for (int i = 0; i < 6; i++) { pass(10000, 50); cli("screen on"); }
      pass(500, 20);
      EXPECT_TRUE(there(polish ? "Zapytaj ponownie" : "Ask again"));
      whole();
      shot("summary-neighbours-no-reply" + lang);
      hill.answer = true;
      hill.asked = neighbourhood({}, 0);
      tap(polish ? "Zapytaj ponownie" : "Ask again");
      hill.serve(3000);
      pass(500, 20);
      whole();
      shot("summary-neighbours-none" + lang);
    });
    if (HasFatalFailure()) return;
  }
}

// A backup saved with a password, opened with a wrong one and the right one,
// and the password's window put away by its keyboard.
TEST(LvglScreens, ABackupWithAPassword) {
  with("backup", [] {
    openScreen("backup");
    tapAt(160, 80);   // the password field: its hint is no label
    type("secret");
    tap("Save backup");
    pass(1500, 20);
    tap(" KB");   // the file's row (its name is also in the message over it)
    ASSERT_TRUE(there("This backup is encrypted"));
    whole();
    type("wrong");
    ASSERT_TRUE(there("Wrong password. Try again:"));
    type("secret");
    EXPECT_FALSE(there("This backup is encrypted"));
    EXPECT_TRUE(there("Identity"));
    whole();
    openScreen("backup");
    tap(" KB");
    tapKey(LV_SYMBOL_KEYBOARD);
    pass(600, 20);
    EXPECT_FALSE(there("This backup is encrypted"));
    EXPECT_EQ(screen(), "backup");
  });
}

TEST(LvglScreens, AdminTurnedAway) {
  with("no admin", [] {
    FakeNode hill(101, "Hill");
    ASSERT_EQ(hill.add(), RESP_OK);
    hill.permissions = 1;
    openScreen("admin");
    tap("Hill");
    type("password");
    for (int i = 0; i < 100 && screen() == "admin"; i++) hill.serve(200);
    EXPECT_EQ(screen(), "admin-pick");
    EXPECT_TRUE(there("Not an admin on this node"));
  });
}

// The value's own window named as its row is, in the device's language.
TEST(LvglScreens, AdminSpeaksTheDevicesLanguage) {
  with("admin in Polish", [] {
    inPolish(true);
    FakeNode hill(101, "Hill");
    ASSERT_EQ(hill.add(), RESP_OK);
    hill.on("get tx", "> 20");
    openScreen("admin");
    tap("Hill");
    type("password");
    for (int i = 0; i < 100 && !there("Radio"); i++) hill.serve(200);
    tap("Radio");
    ASSERT_FALSE(there("TX power"));
    tap("dBm");
    for (int i = 0; i < 100 && !there(LV_SYMBOL_OK); i++) hill.serve(200);
    shot("admin-pl");
    EXPECT_FALSE(there("TX power"));
  });
}

extern "C" void sim_sdr(int on);

// Remote LoRa CLI on the LVGL frontend must block WiFi/BLE/USB-storage mutations,
// saved WiFi password reads, touch input injection, SDR iq commands, and test hooks.
TEST(LvglScreens, RemoteLoraCliBlocksLvglSecretsAndInput) {
  with("remote cli lvgl", [] {
    sim_sdr(1);
    struct SeededRng : mesh::RNG {
      uint32_t s = 919u;
      void random(uint8_t* d, size_t n) override {
        for (size_t i = 0; i < n; i++) { s = s * 1103515245u + 12345u; d[i] = (uint8_t)(s >> 16); }
      }
    } rng;
    mesh::LocalIdentity peer(&rng);
    const Frame dev_pub = devicePub();
    ASSERT_EQ(dev_pub.size(), (size_t)PUB_KEY_SIZE);
    uint8_t secret[PUB_KEY_SIZE];
    peer.calcSharedSecret(secret, dev_pub.data());

    Frame add_peer{ CMD_ADD_UPDATE_CONTACT };
    add_peer.insert(add_peer.end(), peer.pub_key, peer.pub_key + PUB_KEY_SIZE);
    add_peer.push_back(ADV_CHAT);
    add_peer.push_back(0x10);   // isRemoteCLIAllowed()
    add_peer.push_back(0xFF);
    add_peer.insert(add_peer.end(), 64, 0);
    char nm[32] = "RemotePeer";
    add_peer.insert(add_peer.end(), nm, nm + 32);
    add_peer.insert(add_peer.end(), 4, 0);
    ASSERT_EQ(ask(add_peer), Frame{ RESP_OK });

    ASSERT_EQ(cli("set bluetooth on"), "OK");
    ASSERT_EQ(ui_task.core().prefs()->ble_off, 0);
    ASSERT_EQ(cli("set wifi on"), "OK");
    ASSERT_EQ(cli("set wifi.add HomeNet,supersecret"), "OK");
    ASSERT_EQ(cli("get wifi.net.1"), "> HomeNet,supersecret");
    ASSERT_EQ(cli("get wifi.networks"), "> HomeNet");
    ASSERT_NE(cli("opts wifi.networks").find("HomeNet"), std::string::npos);
    int wifi_nets_idx = -1;
    for (int k = 0; k < 300; k++) {
      const std::string r = cli("optsat " + std::to_string(k));
      if (r == "No more keys") break;
      if (r.rfind("@wifi.networks ", 0) == 0) {
        ASSERT_NE(r.find("HomeNet"), std::string::npos);
        wifi_nets_idx = k;
        break;
      }
    }
    ASSERT_GE(wifi_nets_idx, 0);
    ASSERT_EQ(cli("set storage.usb.ask on"), "OK");
    ASSERT_EQ(cli("iq").rfind("> ", 0), 0u);
    ASSERT_EQ(cli("ui").rfind("> ", 0), 0u);
    ASSERT_EQ(cli("bkls").rfind("> ", 0), 0u);

    uint32_t ts = deviceTime() + 10;
    auto remoteCli = [&](const std::string& cmd) -> std::string {
      sent();
      std::vector<uint8_t> plain(5);
      ts += 2;
      memcpy(plain.data(), &ts, 4);
      plain[4] = TXT_TYPE_CLI_COMMAND << 2;
      plain.insert(plain.end(), cmd.begin(), cmd.end());

      mesh::Packet pkt;
      pkt.header = (PAYLOAD_TYPE_TXT_MSG << PH_TYPE_SHIFT) | ROUTE_TYPE_DIRECT;
      pkt.path_len = 0;
      pkt.payload[0] = dev_pub[0];
      pkt.payload[1] = peer.pub_key[0];
      pkt.payload_len = 2 + mesh::Utils::encryptThenMAC(secret, &pkt.payload[2], plain.data(), (int)plain.size());
      uint8_t raw[MAX_TRANS_UNIT + 8];
      const int n = pkt.writeTo(raw);
      hear(Frame(raw, raw + n));

      for (int i = 0; i < 40; i++) {
        pass(50, 50);
        for (const Frame& tx : sent()) {
          mesh::Packet rp;
          if (!rp.readFrom(tx.data(), (uint8_t)tx.size())) continue;
          if (rp.getPayloadType() != PAYLOAD_TYPE_TXT_MSG) continue;
          if (rp.payload_len < 2 + CIPHER_MAC_SIZE || rp.payload[0] != peer.pub_key[0] || rp.payload[1] != dev_pub[0]) continue;
          uint8_t dec[MAX_PACKET_PAYLOAD + 1] = {};
          const int dn = mesh::Utils::MACThenDecrypt(secret, dec, &rp.payload[2], rp.payload_len - 2);
          if (dn >= 5 && (dec[4] >> 2) == TXT_TYPE_CLI_DATA)
            return std::string((const char*)&dec[5], strnlen((const char*)&dec[5], dn - 5));
        }
      }
      return "";
    };

    EXPECT_EQ(remoteCli("get name").rfind("> ", 0), 0u);
    EXPECT_EQ(remoteCli("set bluetooth off"), "Error, only over USB or Bluetooth");
    EXPECT_EQ(ui_task.core().prefs()->ble_off, 0);
    EXPECT_EQ(remoteCli("set wifi off"), "Error, only over USB or Bluetooth");
    EXPECT_EQ(get("wifi"), "On");
    EXPECT_EQ(remoteCli("set wifi.add EvilNet,pwn"), "Error, only over USB or Bluetooth");
    EXPECT_EQ(remoteCli("set wifi.networks none"), "Error, only over USB or Bluetooth");
    EXPECT_EQ(remoteCli("get wifi.networks"), "Error, only over USB or Bluetooth");
    EXPECT_EQ(remoteCli("get wifi.networks 0"), "Error, only over USB or Bluetooth");
    EXPECT_EQ(remoteCli("opts wifi.networks"), "Error, only over USB or Bluetooth");
    EXPECT_EQ(remoteCli("optsat " + std::to_string(wifi_nets_idx)), "@wifi.networks Error, only over USB or Bluetooth");
    EXPECT_EQ(remoteCli("get wifi.net.1"), "Error, only over USB or Bluetooth");
    EXPECT_EQ(cli("get wifi.net.1"), "> HomeNet,supersecret");
    EXPECT_EQ(remoteCli("set storage.usb.ask off"), "Error, only over USB or Bluetooth");
    EXPECT_EQ(get("storage.usb.ask"), "on");
    EXPECT_EQ(remoteCli("input"), "Error, only over USB or Bluetooth");
    EXPECT_EQ(remoteCli("touch 10 10"), "Error, only over USB or Bluetooth");
    EXPECT_EQ(remoteCli("tap 10 10"), "Error, only over USB or Bluetooth");
    EXPECT_EQ(remoteCli("swipe 0 0 10 0"), "Error, only over USB or Bluetooth");
    EXPECT_EQ(remoteCli("iq"), "Error: over USB only");
    EXPECT_EQ(remoteCli("ui"), "Unknown command");
    EXPECT_EQ(remoteCli("bkls"), "Unknown command");
    EXPECT_EQ(remoteCli("bksave"), "Unknown command");

    sim_sdr(0);
  });
}

// ── SOS ───────────────────────────────────────────────────────────────────────

TEST(LvglScreens, AnSosSetSentAnsweredAndEnded) {
  with("sos", [] {
    cli("fakegps 50.061430,19.936580,219");
    FakeNode ann(431, "Ann");
    ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
    ann.acks = true;
    FakeChannel hike(3, "#hike", 0x33);
    hike.setUp();
    openScreen("sos");
    tap("Send SOS");
    if (there("slide for SOS")) tap("Cancel");
    tap("Channels");
    int x, y;
    ASSERT_TRUE(where("#hike", x, y));
    tapAt(285, y);
    tap(LV_SYMBOL_CLOSE);
    tap("Contact 1");
    tap("Ann");
    EXPECT_EQ(get("sos.contact1"), "Ann");
    tap("Message");
    type("Leg");
    EXPECT_EQ(get("sos.msg"), "Leg");
    tap("ACK word");
    type("ok");
    EXPECT_EQ(get("sos.ack"), "ok");
    shot("sos-page");
    for (const bool pl : { false, true }) {
      inPolish(pl);
      openScreen("sos");
      for (int i = 0; i < 9; i++) {
        whole();
        shot(std::string(pl ? "sos-pl" : "sos-en") + std::to_string(i));
        if (sim_scroll(120) <= 0) break;
        pass(60, 20);
      }
    }
    inPolish(false);
    openScreen("sos");
    tap("Everyone");
    EXPECT_EQ(get("sos.receive"), "Everyone");

    // A trial: at once, marked as one, and over without a word.
    sent();
    tap("Test SOS");
    ASSERT_TRUE(there("SOS test in"));
    for (int i = 0; i < 100 && ann.texts.empty(); i++) ann.serve(200);
    ASSERT_FALSE(ann.texts.empty());
    EXPECT_EQ(ann.texts[0].find("MECP/3/D02 "), 0u) << ann.texts[0];
    cli("screen on");
    pass(500, 20);
    EXPECT_TRUE(there("Waiting for answer"));
    whole();
    shot("sos-trial");
    tap("Hide");
    EXPECT_TRUE(there("SOS test goes on"));
    pass(4000, 20);
    shot("sos-trial-hidden");
    tap("Test SOS");
    slide("slide to stop");
    EXPECT_TRUE(there("SOS test ended"));
    ann.serve(20000);
    EXPECT_EQ(ann.texts.size(), 1u);
    ann.texts.clear();
    cli("screen on");   // gone off meanwhile
    pass(500, 20);

    // Called off in the countdown: nothing goes out.
    sent();
    tap("Send SOS");
    ASSERT_TRUE(there("Sends your position to"));
    shot("sos-sheet");
    slide("slide for SOS");
    ASSERT_TRUE(there("SOS in"));
    shot("sos-countdown");
    tap("Cancel");
    EXPECT_TRUE(there("SOS cancelled"));
    ann.serve(30000);
    EXPECT_TRUE(ann.texts.empty());

    tap("Send SOS");
    slide("slide for SOS");
    for (int i = 0; i < 400 && ann.texts.empty(); i++) ann.serve(200);
    ASSERT_FALSE(ann.texts.empty());
    EXPECT_NE(ann.texts[0].find("50.06143"), std::string::npos) << ann.texts[0];
    EXPECT_NE(ann.texts[0].find("Leg"), std::string::npos) << ann.texts[0];
    cli("screen on");
    pass(500, 20);
    ASSERT_TRUE(there("slide to stop"));
    shot("sos-sent");
    ann.dm("ok, coming");
    pass(1000, 20);
    EXPECT_TRUE(there("Answered"));
    EXPECT_TRUE(there("Ann, now"));
    EXPECT_TRUE(there("ok, coming"));
    FakeNode bob(432, "Grzegorz Brzeczyszczykiewicz");
    ASSERT_EQ(bob.add(ADV_CHAT), RESP_OK);
    bob.dm("ok, going by the ridge, some twenty minutes from here");
    pass(1000, 20);
    EXPECT_TRUE(there("ok, going by the ridge, some twenty minutes"));
    whole();
    shot("sos-answered");
    slide("slide to end");
    EXPECT_TRUE(there("SOS stopped"));
    EXPECT_FALSE(there("Answered"));
  });
}

// ── Home ──────────────────────────────────────────────────────────────────────

// The clock page as first drawn is the one that stays: the values beside the
// clock came up in the small font and grew a second later.
// Three alarms picked by their times, one rung and put off, and given up.
TEST(LvglScreens, AlarmsAndSnooze) {
  with("alarms", [] {
    for (const bool pl : { false, true }) {
      inPolish(pl);
      cli("set alarm2.time 06:45");
      cli("set alarm3.time 09:30");
      cli("set alarm3.days sat,sun");
      cli("set alarm.snooze Off");
      const std::string to = pl ? "-pl" : "";
      openScreen("clock");
      tap("06:45");
      whole();
      shot("alarm" + to);
      EXPECT_EQ(get("alarm2"), "off");
      tapAt(230, 100);   // the switch
      cli("set alarm.snooze 10 min");
      openScreen("clock");
      whole();
      shot("alarm-snooze" + to);
      cli("set tz.offset 0");
      const uint32_t at = deviceTime() / 60 + 1;
      char hm[8];
      snprintf(hm, sizeof(hm), "%02u:%02u", (unsigned)(at / 60 % 24), (unsigned)(at % 60));
      cli(std::string("set alarm.time ") + hm);
      cli("set alarm on");
      const char* snooze = pl ? "Drzemka 10" : "Snooze 10";
      for (int i = 0; i < 80 && !there(snooze); i++) pass(1000, 100);
      ASSERT_TRUE(there(snooze));
      whole();
      shot("alarm-rings" + to);
      tap(snooze);
      EXPECT_FALSE(there(snooze));
      cli("screen on");
      openScreen("clock");
      EXPECT_TRUE(there(pl ? "Zadzwoni znowu za 10 min" : "Rings again in 10 min"));
      whole();
      shot("alarm-put-off" + to);
      tap("Stop");
      EXPECT_TRUE(there(pl ? "Budzik wyłączony" : "Alarm stopped"));
      EXPECT_FALSE(there(pl ? "Zadzwoni znowu" : "Rings again"));
    }
  });
}

// Alerts > Until read: chosen in the conversation's options, sounding again
// till a touch, on a dark screen too.
TEST(LvglScreens, SoundsUntilRead) {
  with("until read", [] {
    FakeNode ann(431, "Ann");
    ASSERT_EQ(ann.add(ADV_CHAT), RESP_OK);
    auto sounds = [](uint32_t ms) {
      int n = 0;
      bool was = false;
      for (uint32_t t = 0; t < ms; t += 50) {
        pass(50, 50);
        const bool now = ui_task.melodyPlaying();
        n += now && !was;
        was = now;
      }
      return n;
    };
    for (const bool pl : { false, true }) {
      inPolish(pl);
      cli("set contacts.untilread Ann");
      ann.dm("hello");
      openScreen("chats");
      tap("Ann");
      tapAt(213, 20);   // the options
      whole();
      const char* now = pl ? "Do odczytu" : "Until read";
      EXPECT_TRUE(there(now));
      shot(std::string("until-read") + (pl ? "-pl" : ""));
      tap(now);
      shot(std::string("until-read-list") + (pl ? "-pl" : ""));
      openScreen("home");
      ann.dm("are you there?");
      EXPECT_EQ(sounds(11000), 3);
      tapAt(160, 5);
      EXPECT_EQ(sounds(11000), 0) << "a touch";
      ann.dm("in the dark");
      cli("screen off");
      EXPECT_GE(sounds(11000), 2);
      cli("screen on");
    }
    ann.remove();
  });
}

// A channel's options and the channel as a QR code, a long name's too.
TEST(LvglScreens, TheChannelsQrCode) {
  with("channel qr", [] {
    cli("chadd 1 Żółta łódź na Śniardwach");
    for (const bool pl : { false, true }) {
      inPolish(pl);
      for (const char* name : { "Public", "Żółta łódź" }) {
        openScreen("chats");
        tap(name);
        tapAt(213, 20);
        whole();
        const std::string to = std::string(name[0] == 'P' ? "-short" : "-long") + (pl ? "-pl" : "");
        shot("channel-options" + to);
        tap("QR");
        EXPECT_TRUE(there(pl ? "Zeskanuj" : "Scan with"));
        whole();
        shot("channel-qr" + to);
      }
    }
  });
}

// A key held and let go, the finger still: the first of its letters, wherever
// on the row the key is. Slid along to another: that one is the first next time.
TEST(LvglScreens, AHeldKeysFirstLetterIsUnderTheFinger) {
  with("held keys", [] {
    ASSERT_EQ(cli("chat 0"), "OK");
    pass(700, 20);
    tapAt(170, 219);   // the field: the keyboard
    int x, y;
    auto empty = [&](const char* key) {
      hook("compose  ");   // a space alone
      ASSERT_TRUE(where(key, x, y, true)) << key;
    };
    const std::pair<const char*, const char*> keys[] = {
      { "a", " á" }, { "s", " ś" }, { "e", " é" }, { "u", " ú" }, { "i", " í" }, { "o", " ó" }, { "l", " ł" }, { "n", " ñ" }, { "z", " ź" },
    };
    for (const auto& k : keys) {
      empty(k.first);
      tapAt(x, y, 900);
      EXPECT_EQ(hook("compose"), k.second);
    }
    empty("l");
    swipe(x, y, x - 45, y, 1200);
    const std::string other = hook("compose");
    EXPECT_NE(other, " ł");
    EXPECT_EQ(other.size(), 3u) << other;
    empty("l");
    tapAt(x, y, 900);
    EXPECT_EQ(hook("compose"), other);
  });
}

// Home > a sensor's field: every reading, and the way to their last day.
TEST(LvglScreens, TheSensorsLastDay) {
  with("sensors", [] {
    pass(20000, 100);
    for (int i = 0; i < 100; i++) {
      const float day = sinf((i - 30) * 6.283f / 96);
      SimSensorManager::setEnvTemperature(12 + 9 * day);
      SimSensorManager::setWeather(60 - 20 * day, 1014 - (i > 80 ? (i - 80) * 0.25f : 0));
      pass(900000, 30000);
    }
    cli("set home.field1 Temperature");
    for (const bool pl : { false, true }) {
      inPolish(pl);
      const std::string to = pl ? "-pl" : "";
      openScreen("home");
      tap("\xC2\xB0""C");
      whole();
      EXPECT_TRUE(there(pl ? "spada" : "falling"));
      shot("sensors-popup" + to);
      tap(pl ? "Ostatnia doba" : "The last day");
      pass(500, 20);
      EXPECT_EQ(screen(), "diag");
      whole();
      shot("sensors-day1" + to);
      sim_scroll(150); pass(300, 20);
      whole();
      EXPECT_TRUE(there(pl ? "spada" : "falling"));
      shot("sensors-day2" + to);
      sim_scroll(150); pass(300, 20);
      shot("sensors-day3" + to);
    }
    SimSensorManager::setWeather(0, 0);
    pass(2000000, 30000);
    EXPECT_FALSE(there("hPa")) << "the sensor gone, its chart too";
  });
}

TEST(LvglScreens, TheClocksFieldsComeUpInTheirSize) {
  with("clock fields", [] {
    auto fonts = [] {
      std::vector<const lv_font_t*> f;
      auto walk = [](lv_obj_t* o, void* u) -> lv_obj_tree_walk_res_t {
        if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return LV_OBJ_TREE_WALK_SKIP_CHILDREN;
        if (lv_obj_check_type(o, &lv_label_class))
          ((std::vector<const lv_font_t*>*)u)->push_back(lv_obj_get_style_text_font(o, LV_PART_MAIN));
        return LV_OBJ_TREE_WALK_NEXT;
      };
      lv_obj_tree_walk(lv_screen_active(), walk, &f);
      return f;
    };
    for (int i = 0; i < 3; i++) sim_open(("field@" + std::to_string(i) + ":" + std::to_string(i + 1)).c_str());
    openScreen("settings");
    sim_open("home");
    ASSERT_EQ(screen(), "home");
    const auto first = fonts();
    shot("clock-first");
    pass(3000, 20);
    shot("clock-later");
    EXPECT_EQ(first, fonts());
  });
}

// Changed from a computer or the phone with Home open: there within a second.
TEST(LvglScreens, HomeShowsWhatIsSetElsewhere) {
  with("home set elsewhere", [] {
    openScreen("home");
    ASSERT_FALSE(there("Kasia"));
    ASSERT_FALSE(there("Contacts"));
    EXPECT_EQ(cli("set name Kasia"), "OK");
    EXPECT_EQ(cli("set home.field2 Contacts"), "OK");
    pass(1500, 20);
    EXPECT_TRUE(there("Kasia"));
    EXPECT_TRUE(there("Contacts"));
    EXPECT_EQ(cli("set home.field2 None"), "OK");
    pass(1500, 20);
    EXPECT_FALSE(there("Contacts"));
    EXPECT_EQ(cli("swipe 60 120 280 120"), "OK");   // to the favourites
    pass(1500, 20);
    ASSERT_FALSE(there("Public"));
    EXPECT_EQ(cli("set home.fav1 Public"), "OK");
    pass(1500, 20);
    EXPECT_TRUE(there("Public"));
  });
}

// No battery reading (the L2 now and then started without one): unknown, not
// empty, and shown once there is one.
TEST(LvglScreens, ABatteryNotReadIsNotEmpty) {
  SimMainBoard::setBattMilliVolts(0);
  with("battery not read", [] {
    openScreen("home");
    EXPECT_FALSE(there(LV_SYMBOL_BATTERY_EMPTY));
    ASSERT_EQ(cli("set batt.display Percent"), "OK");
    pass(1500, 20);
    EXPECT_FALSE(there("0%"));
    EXPECT_TRUE(there("--"));
    SimMainBoard::setBattMilliVolts(4200);
    pass(9000);
    EXPECT_TRUE(there("100%"));
    EXPECT_FALSE(there("--"));
  });
  SimMainBoard::setBattMilliVolts(4000);   // its usual one
}

// Cold-boot RC ramp starting below cutoff (e.g. 1.07 V -> 3.22 V -> 4.04 V):
// unknown ("--"), not empty / 0%, until it climbs above cutoff.
TEST(LvglScreens, ABatteryColdRampIsNotEmpty) {
  SimMainBoard::setBattMilliVolts(1070);
  with("battery cold ramp", [] {
    // with() runs pass(9000) before the body: samples 1-2 are both 1070 mV.
    openScreen("home");
    EXPECT_FALSE(there(LV_SYMBOL_BATTERY_EMPTY));
    EXPECT_TRUE(there("--"));
    ASSERT_EQ(cli("set batt.display Voltage"), "OK");
    pass(1100);
    EXPECT_FALSE(there("1.07V"));
    EXPECT_TRUE(there("--"));
    ASSERT_EQ(cli("set batt.display Percent"), "OK");
    pass(1100);
    EXPECT_FALSE(there("0%"));
    EXPECT_TRUE(there("--"));
    // Each step advances 6900 + 1100 = 8000 ms (matching checkLowBattery()'s
    // 8000 ms poll) so sample boundaries stay locked without cumulative drift.
    SimMainBoard::setBattMilliVolts(3220);
    pass(6900);   // sample 3 (~16 s): median(1070, 1070, 3220) == 1070 -> still "--"
    cli("screen on");
    pass(1100);
    EXPECT_FALSE(there("0%"));
    EXPECT_TRUE(there("--"));
    SimMainBoard::setBattMilliVolts(4040);
    pass(6900);   // sample 4 (~24 s): median(1070, 3220, 4040) == 3220 -> still "--"
    cli("screen on");
    pass(1100);
    EXPECT_FALSE(there("0%"));
    EXPECT_TRUE(there("--"));
    pass(6900);   // sample 5 (~32 s): median(3220, 4040, 4040) == 4040, unsettled -> "86%"
    cli("screen on");
    pass(1100);
    EXPECT_FALSE(there("--"));
    EXPECT_TRUE(there("86%"));
    pass(6900);   // sample 6 (~40 s): settled at 4040 -> stays up, Voltage mode shows 4.04V
    cli("screen on");
    ASSERT_EQ(cli("set batt.display Voltage"), "OK");
    pass(1100);
    EXPECT_EQ(screen(), "home");
    EXPECT_TRUE(there("4.04V"));
  });
  SimMainBoard::setBattMilliVolts(4000);   // its usual one
}

// Clock > Daylight: the times, a day on and back to today, no position, the far
// north; the clock page's fields open it.
TEST(LvglScreens, TheDaylight) {
  for (bool polish : { false, true }) {
    with(polish ? "sun pl" : "sun", [&] {
      inPolish(polish);
      const std::string lang = polish ? "-pl" : "";
      cli("set tz.offset 1");
      cli("set clock.gps off");
      cli("time 1798282800");   // 2026-12-26 11:00 UTC
      cli("fakegps off");
      openScreen("clock");
      tap(polish ? "Słońce" : "Daylight");
      const char* unknown = polish ? "Pozycja nieznana" : "Position unknown";
      if (there(unknown)) shot("summary-sun-nowhere" + lang);
      cli("fakegps 50.061430,19.936580,219");
      pass(3000, 50);
      EXPECT_FALSE(there(unknown)) << "comes up by itself";
      for (const char* want : { "07:38", "15:43", "8h05m", "26" }) EXPECT_TRUE(there(want)) << want;
      whole();
      shot("summary-sun-winter" + lang);
      tap(LV_SYMBOL_RIGHT);
      tap(LV_SYMBOL_RIGHT);
      EXPECT_TRUE(there("28"));
      whole();
      shot("summary-sun-later" + lang);
      tap("28");   // the date: today
      EXPECT_TRUE(there("26"));
      cli("time 1782030600");   // 2026-06-21 08:30 UTC
      pass(3000, 50);
      EXPECT_TRUE(there("21"));
      shot("summary-sun-summer" + lang);
      cli("time 1782075600");
      pass(3000, 50);
      shot("summary-sun-night" + lang);
      cli("fakegps 78.220000,15.650000,20");
      openScreen("clock");
      EXPECT_TRUE(there(polish ? "Słońce nie zachodzi" : "The sun doesn't set"));
      whole();
      shot("summary-sun-north" + lang);
      cli("fakegps 50.061430,19.936580,219");
      cli("set home.field1 Sunrise");
      cli("set home.field2 Sunset");
      openScreen("home");
      pass(1500, 50);
      shot("summary-sun-fields" + lang);
      tap(polish ? "Wschód" : "Sunrise");
      EXPECT_EQ(screen(), "clock");
      ASSERT_EQ(cli("set clock.12h on"), "OK");
      openScreen("home");
      pass(1500, 50);
      EXPECT_TRUE(there("7:54"));
      EXPECT_FALSE(there("19:54"));
      tap(polish ? "Zachód" : "Sunset");
      EXPECT_TRUE(there("7:54"));
      EXPECT_FALSE(there("19:54"));
    });
    if (HasFatalFailure()) return;
  }
}

// ── Tiles on the card ─────────────────────────────────────────────────────────

namespace {

// Tiles round Kraków at z13, each this file.
const std::string TILES = std::string(SD_ROOT) + "/maps";
void tilesOnCard(const uint8_t* d, size_t n) {
  for (int x = 4546; x <= 4554; x++) {
    const std::string dir = TILES + "/13/" + std::to_string(x);
    std::filesystem::create_directories(dir);
    for (int y = 2770; y <= 2781; y++) std::ofstream(dir + "/" + std::to_string(y) + ".png", std::ios::binary).write((const char*)d, n);
  }
}
void readable(bool on) {
  for (const auto& e : std::filesystem::recursive_directory_iterator(TILES))
    if (e.is_regular_file()) std::filesystem::permissions(e.path(), on ? std::filesystem::perms::owner_all : std::filesystem::perms::none);
}
// How many of the screen's points are this tile's blue.
int blue() {
  int n = 0;
  for (const uint16_t c : display.px) n += (c >> 11) < 8 && (c & 31) > 22;
  return n;
}

}  // namespace

TEST(LvglScreens, AJpegTileInItsColours) {
  with("jpeg tile", [] {
    tilesOnCard(BLUE_TILE_JPG, sizeof(BLUE_TILE_JPG));
    openScreen("map@50.06143,19.93658,13");
    pass(3000, 20);
    shot("jpeg-tile");
    EXPECT_GT(blue(), 30000);
  });
}

// The card not read for a moment (too many files open): the tiles are there
// all the same, and come once it can be.
TEST(LvglScreens, ATileTheCardDidntGiveIsAskedForAgain) {
  if (geteuid() == 0) GTEST_SKIP() << "root reads any file";
  with("unread tile", [] {
    tilesOnCard(BLUE_TILE_JPG, sizeof(BLUE_TILE_JPG));
    readable(false);
    openScreen("map@50.06143,19.93658,13");
    pass(3000, 20);
    ASSERT_LT(blue(), 5000);
    readable(true);
    pass(10000, 20);
    EXPECT_GT(blue(), 30000);
  });
}

// The map's folder not found as the page was built: Home and the map look again.
TEST(LvglScreens, AMapThatTurnsUpIsShown) {
  with("map turns up", [] {
    cli("fakegps 50.061430,19.936580,219");
    std::filesystem::remove_all(TILES);
    openScreen("home");
    swipe(280, 120, 60, 120);   // the page after the clock
    ASSERT_TRUE(there("No map on the SD card"));
    tilesOnCard(BLUE_TILE_JPG, sizeof(BLUE_TILE_JPG));
    pass(12000, 20);
    shot("home-map-found");
    EXPECT_FALSE(there("No map on the SD card"));

    std::filesystem::remove_all(TILES);
    openScreen("map@50.06143,19.93658,13");
    ASSERT_TRUE(there("No map on the SD card"));
    tilesOnCard(BLUE_TILE_JPG, sizeof(BLUE_TILE_JPG));
    pass(12000, 20);
    EXPECT_FALSE(there("No map on the SD card"));
    EXPECT_GT(blue(), 30000);
  });
}

// ── Map areas ─────────────────────────────────────────────────────────────────

namespace {

uint32_t crcOf(const std::vector<uint8_t>& d, size_t from) {
  uint32_t c = 0xFFFFFFFF;
  for (size_t i = from; i < d.size(); i++) { c ^= d[i]; for (int k = 0; k < 8; k++) c = c >> 1 ^ (c & 1 ? 0xEDB88320 : 0); }
  return ~c;
}
// A 256x256 picture of one colour, as a tile server's (8-bit palette), stored not packed.
std::vector<uint8_t> tilePng(uint8_t r, uint8_t g, uint8_t b) {
  std::vector<uint8_t> p{ 0x89, 'P', 'N', 'G', 13, 10, 26, 10 };
  auto be32 = [](std::vector<uint8_t>& o, uint32_t v) { for (int s = 24; s >= 0; s -= 8) o.push_back((uint8_t)(v >> s)); };
  auto chunk = [&](const char* type, const std::vector<uint8_t>& d) {
    be32(p, (uint32_t)d.size());
    const size_t from = p.size();
    p.insert(p.end(), type, type + 4);
    p.insert(p.end(), d.begin(), d.end());
    be32(p, crcOf(p, from));
  };
  std::vector<uint8_t> h;
  be32(h, 256); be32(h, 256);
  h.insert(h.end(), { 8, 3, 0, 0, 0 });
  chunk("IHDR", h);
  chunk("PLTE", { r, g, b });
  std::vector<uint8_t> z{ 0x78, 0x01 };
  uint32_t s1 = 1, s2 = 0;
  size_t left = 257 * 256;
  while (left) {
    const uint16_t n = (uint16_t)std::min<size_t>(left, 65535);
    left -= n;
    z.push_back(left == 0);
    z.insert(z.end(), { (uint8_t)n, (uint8_t)(n >> 8), (uint8_t)~n, (uint8_t)(~n >> 8) });
    z.insert(z.end(), n, 0);
    s2 = (s2 + (uint32_t)(n % 65521) * s1) % 65521;
  }
  be32(z, s2 << 16 | s1);
  chunk("IDAT", z);
  chunk("IEND", {});
  return p;
}

}  // namespace

// A server that refuses the live tiles: asked twice, told, and left alone --
// the WiFi stays as it was. One that's busy: a pause, with the WiFi up.
TEST(LvglScreens, AServerThatRefusesIsLeftAlone) {
  for (int code : { 403, 503 }) with(code == 403 ? "refused" : "busy", [&] {
    std::filesystem::create_directories(TILES);
    sim_wifi_save("home", "secret");
    int asked = 0;
    sim_server() = [&](const char*, std::vector<uint8_t>&) { asked++; return code; };
    openScreen("map@50.06143,19.93658,13");
    pass(6000, 50);
    EXPECT_EQ(asked, code == 403 ? 2 : 3);
    if (code == 403) EXPECT_TRUE(there("won't send its tiles here"));
    shot(code == 403 ? "map-refused" : "map-busy");
    int up = 0;
    for (int i = 0; i < 25; i++) { pass(1000, 50); const int st = atoi(hook("net live").c_str()); up += st == 2 || st == 3; }
    EXPECT_EQ(up, 25) << "the WiFi goes up and down";
    if (code == 403) { pass(20000, 50); EXPECT_EQ(asked, 2); }
    else { pass(90000, 100); EXPECT_GT(asked, 3) << "asked again after the pause"; }
    sim_server() = nullptr;
  });
}

TEST(LvglScreens, AMapAreaFetchedNamedShownAndDeleted) {
  with("areas", [] {
    cli("fakegps 50.061430,19.936580,219");
    int asked = 0;
    bool up = true;
    sim_server() = [&](const char* url, std::vector<uint8_t>& body) {
      asked++;
      if (!up) return 0;
      unsigned h = 0;
      for (const char* c = url; *c; c++) h = h * 31 + (uint8_t)*c;
      body = tilePng((uint8_t)h, (uint8_t)(h >> 8), 200);
      return 200;
    };
    openScreen("map@50.06143,19.93658,13");
    openScreen("areasel");
    shot("area-begin");
    ASSERT_TRUE(there("z9-16"));
    tap(LV_SYMBOL_DOWNLOAD " Get");
    EXPECT_TRUE(there("Pick a WiFi network first"));
    sim_wifi_save("home", "secret");
    pass(4000, 50);
    tap(LV_SYMBOL_MINUS);   // to z14: a few tiles
    tap(LV_SYMBOL_MINUS);
    ASSERT_TRUE(there("z9-14"));
    shot("area-frame");
    // A corner pulled in: fewer still.
    swipe(70, 30, 120, 60);
    tap(LV_SYMBOL_DOWNLOAD " Get");
    EXPECT_TRUE(there("Downloading Area 1"));
    pass(60000, 50);
    ASSERT_GT(asked, 3);
    const int tiles = asked;
    openScreen("areas");
    ASSERT_TRUE(there("Area 1"));
    EXPECT_FALSE(there("unfinished"));
    shot("areas");
    tap("Area 1");
    EXPECT_TRUE(there("Zoom "));
    shot("area");
    tap("Rename");
    type("Dom");
    ASSERT_TRUE(there("Dom"));
    // What is there already isn't asked for again; a refresh asks for it all.
    tap("Dom");
    tap("Fill");
    pass(20000, 50);
    EXPECT_EQ(asked, tiles);
    openScreen("areas");
    tap("Dom");
    tap("Refresh");
    pass(60000, 50);
    EXPECT_EQ(asked, 2 * tiles);
    openScreen("areas");
    tap("Dom");
    tap("Delete");
    ASSERT_TRUE(there("Delete?"));
    tap("Delete?");
    pass(10000, 50);
    openScreen("areas");
    EXPECT_TRUE(there("No areas yet"));
    int left = 0;
    for (const auto& e : std::filesystem::recursive_directory_iterator(SD_ROOT)) left += e.path().extension() == ".png";
    EXPECT_EQ(left, 0);

    // The network gone half way: unfinished, and Fill completes it.
    openScreen("map@50.06143,19.93658,13");
    openScreen("areasel");
    tap(LV_SYMBOL_MINUS);
    tap(LV_SYMBOL_MINUS);
    up = false;
    tap(LV_SYMBOL_DOWNLOAD " Get");
    pass(30000, 50);
    openScreen("areas");
    EXPECT_TRUE(there("unfinished"));
    up = true;
    pass(400000, 100);
    openScreen("areas");
    EXPECT_FALSE(there("unfinished")) << "the tiles that didn't come were asked for again";
    sim_server() = nullptr;
  });
}

// ── Gallery ───────────────────────────────────────────────────────────────────

TEST(LvglScreens, TheGallery) {
  with("gallery", [] {
    openScreen("gallery");
    EXPECT_TRUE(there("No screenshots yet"));
    tap("Trails");
    EXPECT_TRUE(there("No saved trails yet"));
    tap("Routes");
    EXPECT_TRUE(there("No routes yet"));

    for (const char* s : { "home", "clock", "chats" }) { openScreen(s); hook("shot"); pass(300, 20); }
    ASSERT_EQ(filesIn("/screenshots"), 3);
    std::ofstream(SD_ROOT "/screenshots/scr_0004.bmp") << "not a picture";
    openScreen("gallery@0");
    pass(6000, 20);
    shot("gallery");
    EXPECT_TRUE(there("?")) << "the damaged one";
    tapAt(60, 120);
    EXPECT_TRUE(there("Can't read this file"));
    tapAt(160, 120);   // the newest whole one
    tapAt(160, 200);   // the bar
    ASSERT_TRUE(there("scr_0003  2 / 4"));
    shot("gallery-view");
    swipe(280, 150, 40, 150);
    EXPECT_TRUE(there("scr_0002  3 / 4"));
    swipe(40, 150, 280, 150);
    EXPECT_TRUE(there("scr_0003  2 / 4"));
    tap(" Delete");
    swipe(280, 150, 40, 150);   // asked about the one before
    EXPECT_FALSE(there("Delete?"));
    tap(" Delete");
    tap("Delete?");
    EXPECT_EQ(filesIn("/screenshots"), 3);
    EXPECT_FALSE(std::filesystem::exists(SD_ROOT "/screenshots/scr_0002.bmp"));
    tap(LV_SYMBOL_CLOSE);
    EXPECT_EQ(screen(), "gallery");

    // A trail kept on the card, looked at, exported, deleted.
    cli("trail on");
    for (int i = 0; i < 12; i++) { gpsAt(i * 60, i * 30); pass(6000, 200); }
    cli("trail off");
    openScreen("map");
    openScreen("trailsave");
    ASSERT_EQ(filesIn("/trails"), 1);
    openScreen("gallery@1");
    tap("points");
    ASSERT_EQ(screen(), "map");
    EXPECT_TRUE(there("Loading replaces the trail on the map"));
    shot("gallery-trail");
    tap("GPX");
    EXPECT_EQ(filesIn("/trails"), 2);
    cli("trail clear");
    tap("Load");
    EXPECT_TRUE(there("Trail loaded"));
    EXPECT_NE(hook("trail"), "0,0");
    openScreen("gallery@1");
    tap("points");
    tap("Delete");
    tap("Delete?");
    EXPECT_EQ(filesIn("/trails"), 1) << "the GPX stays";

    // A route off the card.
    std::filesystem::create_directories(SD_ROOT "/routes");
    std::ofstream(SD_ROOT "/routes/peak.gpx") << "<gpx><trk><name>Peak</name><trkseg>"
        "<trkpt lat=\"49.25\" lon=\"19.95\"/><trkpt lat=\"49.26\" lon=\"19.96\"/><trkpt lat=\"49.27\" lon=\"19.95\"/></trkseg></trk></gpx>";
    openScreen("gallery@2");
    tap("peak.gpx");
    EXPECT_EQ(screen(), "map");
    openScreen("gallery@2");
    ASSERT_TRUE(there("Peak"));
    EXPECT_TRUE(there("3 points"));
    shot("gallery-routes");
  });
}

// Deferred deletes on the Gallery (screen rebuild or viewer close followed
// immediately by another open before deleteDue() runs) must not clobber the
// active viewer, double-free s_full, or let s_dec write into a freed grid.
TEST(LvglScreens, GalleryDeferredDeleteAndRebuild) {
  with("gallery-deferred", [] {
    for (const char* s : { "home", "clock", "chats" }) { openScreen(s); hook("shot"); pass(300, 20); }
    ASSERT_EQ(filesIn("/screenshots"), 3);
    openScreen("gallery@0");
    pass(400, 20);

    // Rebuild the screen while the viewer is open, then open another shot
    // before deleteDue() runs on the departing screen.
    ui_task.galleryOpen(0);
    ASSERT_TRUE(sim_gallery_state() & 1);
    ui_task.showGallery();
    EXPECT_FALSE(sim_gallery_state() & 1);
    ui_task.galleryOpen(1);
    ASSERT_TRUE(sim_gallery_state() & 1);
    pass(500, 20);   // deleteDue() frees the departing screen and old viewer
    EXPECT_TRUE(sim_gallery_state() & 1);
    tapAt(160, 200);   // reveal the bar to confirm the live viewer title
    EXPECT_TRUE(there("scr_0002  2 / 3"));

    // Close the viewer (deferred delete) and reopen immediately before deleteDue().
    ui_task.galleryViewAction(1 /* V_CLOSE */);
    EXPECT_FALSE(sim_gallery_state() & 1);
    ui_task.galleryOpen(0);
    ASSERT_TRUE(sim_gallery_state() & 1);
    pass(500, 20);
    EXPECT_TRUE(sim_gallery_state() & 1);
    tapAt(160, 200);
    EXPECT_TRUE(there("scr_0003  1 / 3"));
    ui_task.galleryViewAction(1 /* V_CLOSE */);
    pass(300, 20);
    EXPECT_FALSE(sim_gallery_state() & 1);

    // Repeated grid rebuilds while thumbnails are queued/decoding must stop
    // the active decoder cleanly before the departing grid buffer is freed.
    for (int r = 0; r < 4; r++) {
      pass(350, 10);
      ui_task.galleryPage(0);
      EXPECT_FALSE(sim_gallery_state() & 2);
    }
    pass(3000, 20);
    EXPECT_TRUE(sim_gallery_state() & 4);

    // Deleting the open shot when the replacement file is corrupt closes the
    // viewer cleanly instead of leaving stale pixels or out-of-range index.
    std::ofstream(SD_ROOT "/screenshots/scr_0004.bmp") << "not a picture";
    std::filesystem::remove(SD_ROOT "/screenshots/scr_0001.bmp");
    std::filesystem::remove(SD_ROOT "/screenshots/scr_0002.bmp");
    ui_task.showGallery();
    pass(300, 20);
    ASSERT_TRUE(ui_task.galleryOpen(1));   // scr_0003 (valid), leaving scr_0004 (corrupt)
    ASSERT_TRUE(sim_gallery_state() & 1);
    ui_task.galleryViewAction(0 /* V_DELETE arm */);
    ui_task.galleryViewAction(0 /* V_DELETE confirm */);
    pass(300, 20);
    EXPECT_FALSE(sim_gallery_state() & 1);
  });
}

// WiFi rollback snapshots require wifiKeep(), forgetWifi() scrubs the vacated
// slot and invalidates kept snapshots, and trial connects scrub credentials.
TEST(LvglScreens, WifiRollbackAndCredentialZeroing) {
  with("wifi-hygiene", [] {
    ui_task.addSavedWifi("Alpha", "alpha-very-long-secret-password");
    ui_task.addSavedWifi("Beta", "beta-secret");
    ASSERT_EQ(ui_task.savedWifiCount(), 2);

    // Overwriting a longer password with a shorter one zeroes past-NUL tail bytes.
    ui_task.addSavedWifi("Alpha", "short");
    EXPECT_EQ(sim_wifi_buffers_zero() & 7, 3);

    // wifiPutBack() without a prior wifiKeep() must not wipe saved networks.
    sim_wifi_put_back();
    ASSERT_EQ(ui_task.savedWifiCount(), 2);
    EXPECT_STREQ(ui_task.savedWifiName(0), "Alpha");
    EXPECT_STREQ(ui_task.savedWifiPass(0), "short");

    // Forgetting a network zeroes the vacated slot and clears any kept snapshot.
    ui_task.addSavedWifi("Temp", "temp-secret");
    ASSERT_EQ(ui_task.savedWifiCount(), 3);
    sim_wifi_keep();
    ASSERT_TRUE(sim_wifi_buffers_zero() & 4);
    ui_task.forgetSavedWifi(0);
    ASSERT_EQ(ui_task.savedWifiCount(), 2);
    EXPECT_EQ(sim_wifi_buffers_zero() & 7, 3) << "tail zero, kept zero, kept invalid";
    sim_wifi_put_back();
    ASSERT_EQ(ui_task.savedWifiCount(), 2);
    EXPECT_STREQ(ui_task.savedWifiName(0), "Alpha");

    // CLI addSavedWifi() clears any prior kept snapshot so a stale rollback
    // cannot clobber networks added over CLI.
    sim_wifi_keep();
    ui_task.addSavedWifi("CliAdded", "cli-secret");
    ASSERT_EQ(ui_task.savedWifiCount(), 3);
    EXPECT_EQ(sim_wifi_buffers_zero() & 7, 3);
    sim_wifi_put_back();
    ASSERT_EQ(ui_task.savedWifiCount(), 3);
    ui_task.forgetSavedWifi(0);
    ASSERT_EQ(ui_task.savedWifiCount(), 2);

    // Normal UI rollback (wifiKeep + lvport::saveWifi) restores the snapshot
    // once, then scrubs and invalidates it.
    sim_wifi_keep();
    sim_wifi_save("Wrong", "bad-pass");
    ASSERT_EQ(ui_task.savedWifiCount(), 3);
    sim_wifi_put_back();
    ASSERT_EQ(ui_task.savedWifiCount(), 2);
    EXPECT_STREQ(ui_task.savedWifiName(0), "Alpha");
    EXPECT_EQ(sim_wifi_buffers_zero() & 7, 3);
    sim_wifi_put_back();
    ASSERT_EQ(ui_task.savedWifiCount(), 2);

    // Saving through the WiFi screen clears both kept snapshot and test password.
    auto fillWifiForm = [](const char* ssid, const char* pass) {
      lv_obj_t* fields[2] = { nullptr, nullptr };
      lv_obj_tree_walk(lv_screen_active(), [](lv_obj_t* o, void* u) -> lv_obj_tree_walk_res_t {
        lv_obj_t** pair = (lv_obj_t**)u;
        if (lv_obj_check_type(o, &lv_textarea_class)) {
          if (!pair[0]) pair[0] = o;
          else if (!pair[1]) pair[1] = o;
        }
        return LV_OBJ_TREE_WALK_NEXT;
      }, fields);
      ASSERT_TRUE(fields[0] && fields[1]);
      lv_textarea_set_text(fields[0], ssid);
      lv_textarea_set_text(fields[1], pass);
    };

    openScreen("wifi");
    fillWifiForm("Cafe", "cafe-secret");
    ui_task.wifiSave();
    pass(400, 20);
    EXPECT_STREQ(ui_task.savedWifiName(0), "Cafe");
    EXPECT_EQ(sim_wifi_buffers_zero() & 15, 11) << "tail zero, kept zero, kept invalid, test pass zero";
    ASSERT_TRUE(sim_wifi_buffers_zero() & 32) << "NTP clock hold keeps WiFi up right after save";
    ui_task.wifiForget(0);
    EXPECT_EQ(ui_task.savedWifiCount(), 2);
    EXPECT_STREQ(ui_task.savedWifiName(0), "Alpha");
    EXPECT_FALSE(sim_wifi_buffers_zero() & 32) << "forgetting the just-joined network drops NTP hold and stops WiFi";
    EXPECT_EQ(sim_wifi_buffers_zero() & 15, 11);

    // Disabling WiFi mid-test cancels the test, zeroes credentials, and turns radio off.
    openScreen("wifi");
    fillWifiForm("MidCancel", "mid-cancel-secret");
    ui_task.wifiSave();
    ASSERT_TRUE(sim_wifi_buffers_zero() & 16);
    ui_task.wifiSetAllowed(false);
    EXPECT_EQ(sim_wifi_buffers_zero() & 63, 11) << "test cancelled, credentials zeroed, radio off";

    // Double-tap wifiSave() while a password test is in flight must roll back the
    // first unverified entry before snapshotting, so a second failure restores the
    // last known-good password rather than the first typo.
    ui_task.wifiSetAllowed(true);
    openScreen("wifi");
    fillWifiForm("GoodHome", "good-pass");
    ui_task.wifiSave();
    pass(400, 20);
    ASSERT_STREQ(ui_task.savedWifiName(0), "GoodHome");
    ASSERT_STREQ(ui_task.savedWifiPass(0), "good-pass");
    openScreen("wifi");
    fillWifiForm("GoodHome", "typo1");
    ui_task.wifiSave();
    ASSERT_TRUE(sim_wifi_buffers_zero() & 16);
    fillWifiForm("GoodHome", "typo2");
    ui_task.wifiSave();
    ASSERT_TRUE(sim_wifi_buffers_zero() & 16);
    sim_wifi_put_back();
    EXPECT_STREQ(ui_task.savedWifiName(0), "GoodHome");
    EXPECT_STREQ(ui_task.savedWifiPass(0), "good-pass");
    ui_task.wifiSetAllowed(false);

    // Saving while WiFi is disabled also clears any kept snapshot and test password.
    openScreen("wifi");
    fillWifiForm("OfflineNet", "offline-secret");
    ui_task.wifiSave();
    pass(200, 20);
    EXPECT_STREQ(ui_task.savedWifiName(0), "OfflineNet");
    EXPECT_EQ(sim_wifi_buffers_zero() & 15, 11);
    ui_task.wifiSetAllowed(true);

    // Saving a second network while an NTP clock hold from a prior save is active
    // must clear the stale NTP hold so leaving SCR_WIFI mid-test stops WiFi.
    openScreen("wifi");
    fillWifiForm("TakeoverA", "pass-a");
    ui_task.wifiSave();
    pass(400, 20);
    ASSERT_TRUE(sim_wifi_buffers_zero() & 32);
    fillWifiForm("TakeoverB", "pass-b");
    ui_task.wifiSave();
    ASSERT_TRUE(sim_wifi_buffers_zero() & 16);
    ui_task.showSettings();
    EXPECT_FALSE(sim_wifi_buffers_zero() & 32) << "stale NTP hold must not keep WiFi up after leaving SCR_WIFI";
  });
}

// Screen PIN buffers must be completely zeroed on close, mismatch, success,
// wrong lock entry, and sleep, without dangling-pointer UAF on slider lock.
TEST(LvglScreens, PinBuffersScrubbedOnCloseAndSleep) {
  with("pin-scrub", [] {
    auto enterSetup = [](const char* digits, bool ok) {
      for (const char* p = digits; *p; p++) { char k[2] = { *p, '\0' }; ui_task.pinSetupKey(k); }
      if (ok) ui_task.pinSetupKey(LV_SYMBOL_OK);
    };
    auto enterLock = [](const char* digits, bool ok) {
      for (const char* p = digits; *p; p++) { char k[2] = { *p, '\0' }; ui_task.pinKey(k); }
      if (ok) ui_task.pinKey(LV_SYMBOL_OK);
    };

    // Regression for s_pin_dots UAF: open+close PIN setup (no PIN set), lock onto
    // the slider card, then sleep (clearPinBuffers must not dereference freed dots).
    ui_task.pinSetupPopup();
    enterSetup("12", false);
    ui_task.navClosePopup();
    pass(100, 20);   // deleteDue() frees the setup popup
    ui_task.simLock(true);
    ASSERT_TRUE(ui_task.locked());
    ui_task.simSleep(true);
    EXPECT_TRUE(ui_task.simPinBuffersZero());
    ui_task.simSleep(false);
    ui_task.simLock(false);
    pass(100, 20);

    // Sleeping while pinSetupPopup is open closes the popup and scrubs buffers.
    ui_task.pinSetupPopup();
    enterSetup("1234", true);
    enterSetup("12", false);
    ASSERT_TRUE(there("Once more to confirm"));
    ui_task.simSleep(true);
    EXPECT_TRUE(ui_task.simPinBuffersZero());
    ui_task.simSleep(false);
    pass(100, 20);
    EXPECT_FALSE(there("Once more to confirm"));

    // Screen change while PIN setup popup is open also scrubs both buffers.
    ui_task.pinSetupPopup();
    enterSetup("5678", true);
    EXPECT_FALSE(ui_task.simPinBuffersZero());
    ui_task.showHome();
    EXPECT_TRUE(ui_task.simPinBuffersZero());

    // The screen going off closes the setup: nothing left of it to go on from.
    ui_task.pinSetupPopup();
    enterSetup("1234", true);
    enterSetup("12", false);
    pass(100, 20);
    ASSERT_TRUE(there("Set screen PIN"));
    ui_task.simSleep(true);
    ui_task.simSleep(false);
    pass(100, 20);
    EXPECT_FALSE(there("Set screen PIN"));
    EXPECT_TRUE(ui_task.simPinBuffersZero());

    // Completing PIN setup scrubs both buffers.
    ui_task.pinSetupPopup();
    enterSetup("1234", true);
    enterSetup("1234", true);
    EXPECT_TRUE(ui_task.simPinBuffersZero());

    // Partial lock entry is scrubbed on sleep, wrong PIN, and unlock.
    ui_task.simLock(true);
    ASSERT_TRUE(ui_task.locked());
    enterLock("123", false);
    EXPECT_FALSE(ui_task.simPinBuffersZero());
    EXPECT_TRUE(there("\xE2\x80\xA2"));
    ui_task.simSleep(true);
    EXPECT_TRUE(ui_task.simPinBuffersZero());
    ui_task.simSleep(false);
    pass(100, 20);
    ASSERT_TRUE(ui_task.locked());
    EXPECT_FALSE(there("\xE2\x80\xA2")) << "stale PIN dots must clear on sleep";
    enterLock("9999", true);
    EXPECT_TRUE(ui_task.locked());
    EXPECT_TRUE(ui_task.simPinBuffersZero());
    enterLock("1234", false);
    EXPECT_FALSE(ui_task.locked());
    pass(100, 20);

    // Changing the PIN, the screen off: the lock card's dots and message are
    // its own then, so after unlocking the popup mustn't be left there, dead.
    ui_task.pinSetupPopup();
    pass(100, 20);
    ASSERT_TRUE(there("Change PIN"));
    ui_task.simSleep(true);
    ui_task.simSleep(false);
    enterLock("1234", false);
    ASSERT_FALSE(ui_task.locked());
    pass(100, 20);
    EXPECT_FALSE(there("Change PIN"));
    EXPECT_TRUE(ui_task.simPinBuffersZero());

    // Removing PIN -> slider lock -> sleep must also be UAF-free under ASan.
    ui_task.pinSetupPopup();
    ui_task.pinRemove();
    pass(100, 20);
    ui_task.simLock(true);
    ui_task.simSleep(true);
    EXPECT_TRUE(ui_task.simPinBuffersZero());
    ui_task.simSleep(false);
    ui_task.simLock(false);
  });
}

// Leaving the OTA screen resets OTA state before deciding whether to turn WiFi
// off, preserving WiFi when another owner (coverage upload or NTP hold) is active,
// and refuses to leave while OTA is busy.
TEST(LvglScreens, OtaLeavePreservesActiveWifiOwner) {
  with("ota-leave", [] {
    // CONNECTING (1) with coverage upload active: state -> IDLE, net stays UP.
    EXPECT_EQ(ui_task.simOtaLeaveCheck(1, 1), 3);
    // CONNECTING (1) with NTP clock hold active: state -> IDLE, net stays UP.
    EXPECT_EQ(ui_task.simOtaLeaveCheck(1, 2), 3);
    // CONNECTING (1) with no other WiFi user: state -> IDLE, net goes OFF.
    EXPECT_EQ(ui_task.simOtaLeaveCheck(1, 0), 2);
    // FAILED (6) with coverage upload active: state -> IDLE, net stays UP.
    EXPECT_EQ(ui_task.simOtaLeaveCheck(6, 1), 3);
    // FAILED (6) with NTP clock hold active: state -> IDLE, net stays UP.
    EXPECT_EQ(ui_task.simOtaLeaveCheck(6, 2), 3);
    // FAILED (6) with no other WiFi user: state -> IDLE, net goes OFF.
    EXPECT_EQ(ui_task.simOtaLeaveCheck(6, 0), 2);
    // CHECKING (2) / INSTALLING (4): otaLeave refuses to reset state or drop WiFi.
    EXPECT_EQ(ui_task.simOtaLeaveCheck(2, 0), 1);
    EXPECT_EQ(ui_task.simOtaLeaveCheck(4, 0), 1);
    // CHECKED (3) with coverage upload active: state -> IDLE, net stays UP; idle -> net goes OFF.
    EXPECT_EQ(ui_task.simOtaLeaveCheck(3, 1), 3);
    EXPECT_EQ(ui_task.simOtaLeaveCheck(3, 0), 2);

    // TileDownloader::liveEnd() via wifiSetAllowed(false) preserves WiFi while
    // coverageBusy(), off-screen ota::CHECKED does not block wifiCanStop(),
    // wifiSetAllowed(false) clears on-screen CHECKED, and coverageTick() stops
    // WiFi after an NTP-hold handoff.
    const int hf = ui_task.simWifiOwnerHandoffCheck();
    EXPECT_EQ(hf, 2047) << "all WiFi owner/handoff invariants must hold";
    pass(700, 50);   // drives coverageTick() -> DONE -> IDLE -> netEnd()
    EXPECT_FALSE(sim_wifi_buffers_zero() & 32) << "coverageTick must stop WiFi after NTP hold releases";

    // Disabling WiFi during active ota::CHECKING on SCR_OTA keeps WiFi up while
    // running, then otaTick() drops WiFi once the worker publishes CHECKED or FAILED.
    EXPECT_EQ(ui_task.simOtaDisableFinishSetup(3 /* CHECKED */), 3);
    pass(350, 50);
    EXPECT_EQ(ui_task.simOtaState(), 0) << "otaTick must clear CHECKED to IDLE when WiFi is disabled";
    EXPECT_FALSE(sim_wifi_buffers_zero() & 32) << "otaTick must stop WiFi when CHECKING ends with WiFi disabled";

    EXPECT_EQ(ui_task.simOtaDisableFinishSetup(6 /* FAILED */), 3);
    pass(350, 50);
    EXPECT_EQ(ui_task.simOtaState(), 6) << "otaTick keeps FAILED visible on SCR_OTA while turning WiFi off";
    EXPECT_FALSE(sim_wifi_buffers_zero() & 32) << "otaTick must stop WiFi when FAILED finishes with WiFi disabled";

    // Forgetting the last saved network during active ota::CHECKING on SCR_OTA
    // (with WiFi still enabled) also drops WiFi once CHECKING finishes in CHECKED.
    EXPECT_EQ(ui_task.simOtaDisableFinishSetup(3 /* CHECKED */, true), 3);
    pass(350, 50);
    EXPECT_EQ(ui_task.simOtaState(), 0) << "otaTick clears CHECKED to IDLE when no saved WiFi network remains";
    EXPECT_FALSE(sim_wifi_buffers_zero() & 32) << "otaTick stops WiFi when last saved network was forgotten";
  });
}

// ── What a trail came to ──────────────────────────────────────────────────────

// Stopped in Map tools: its numbers and its chart; saved from there; on the
// map; the saved one's profile the same card. In Polish too.
TEST(LvglScreens, TheTrailsSummaryAfterStop) {
  for (bool polish : { false, true }) {
    with(polish ? "summary pl" : "summary", [&] {
      inPolish(polish);
      const std::string lang = polish ? "-pl" : "";
      auto facts = [&] {
        EXPECT_TRUE(there("18.7 km"));
        EXPECT_TRUE(there("3h10"));
        EXPECT_TRUE(there("2h40"));
        EXPECT_TRUE(there(polish ? "W ruchu" : "In motion"));
        EXPECT_TRUE(there("669 m"));
        EXPECT_TRUE(there("(6")) << "with signal, of the way";
        whole();
      };
      hike();
      cli("screen on");
      openScreen("maptools");
      shot("summary-tools" + lang);
      tap(" Stop");
      facts();
      shot("summary" + lang);
      tap(polish ? " Zapisz" : " Save");
      EXPECT_EQ(filesIn("/trails"), 1);
      facts();
      pass(4000, 50);
      int x, y;
      ASSERT_TRUE(where(MAP_ICON, x, y));
      tapAt(x, y);
      EXPECT_FALSE(there("2h40"));
      shot("summary-map" + lang);
      openScreen("maptools");
      sim_scroll(80);   // its row looks out from under the edge
      pass(300, 20);
      tap(polish ? "Podsumowanie" : "Summary");
      facts();
      openScreen("maptools");
      sim_scroll(80);
      pass(300, 20);
      shot("summary-tools2" + lang);
      openScreen("savedtrail0");
      shot("summary-saved-map" + lang);
      tap(polish ? " Profil" : " Profile");
      facts();
      shot("summary-saved" + lang);
      ASSERT_TRUE(where(MAP_ICON, x, y));
      tapAt(x, y);
      EXPECT_TRUE(there(polish ? " Profil" : " Profile"));
      tap(polish ? " Profil" : " Profile");
      cli("trail clear");
      tap(polish ? " Wczytaj" : " Load");
      EXPECT_NE(hook("trail"), "0,0");

      // No heights (loaded points without them): the average speed, the signal alone.
      TrailStore& ts = ui_task.core().trail.store();
      cli("fakegps off");
      ts.clear();
      ts.setActive(true);
      for (int i = 0; i < 40; i++)
        ts.addPoint(50000000 + i * 500, 19000000 + i % 2 * 300, 1790000000u + i * 40, 5, TRAIL_ALT_NONE, i < 25 ? TRAIL_FLAGS_SIGNAL : TRAIL_FLAG_SIGNAL_KNOWN);
      openScreen("maptools");
      tap(" Stop");
      EXPECT_TRUE(there(polish ? "Średnio" : "Average"));
      EXPECT_TRUE(there("(62%)"));
      whole();
      shot("summary-flat" + lang);
    });
  }
}

// ── Waypoints ─────────────────────────────────────────────────────────────────

// A waypoint's window open while the configurator deletes another: what is
// pressed there is still about the one it names.
TEST(LvglScreens, AWaypointsWindowStaysWithIt) {
  with("waypoints", [] {
    ASSERT_EQ(cli("set wpt.1 50.01,19.91 Car"), "OK");
    ASSERT_EQ(cli("set wpt.2 50.02,19.92 Camp"), "OK");
    ASSERT_EQ(cli("set wpt.3 50.03,19.93 Water"), "OK");
    ASSERT_EQ(sim_ui_show("places"), 1);
    pass(700, 20);
    int x, y, ex, ey;
    ASSERT_TRUE(where("Camp", x, y));
    ASSERT_TRUE(where(LV_SYMBOL_EDIT, ex, ey));
    tapAt(ex, y + 8);
    shot("waypoint");
    ASSERT_TRUE(there(" Name"));
    ASSERT_EQ(cli("set wpt.1"), "OK");   // Car goes, Camp is the first now
    tap(LV_SYMBOL_TRASH);
    tap("Delete?");
    EXPECT_EQ(get("wpt.1"), "50.030000,19.930000 Water");
    EXPECT_EQ(hook("wpts"), "1/64");
  });
}

// ── The configurator's live view ──────────────────────────────────────────────

// Frames asked for as the live view does (bit 0 RLE, 1 the last one came
// whole, 2 what changed): put together, always the panel.
struct LiveView {
  std::vector<uint16_t> px;
  int bytes = 0;
  uint8_t ask(uint8_t flags) {
    std::vector<uint8_t> d;
    uint8_t type = 0;
    roundTrip({ 0x7E, flags }, [&](const Frame& f) {
      if (f[0] != 0x7E) return false;
      type = f[1];
      d.insert(d.end(), f.begin() + 11, f.end());
      return (f[7] | f[8] << 8) + 1 == (f[9] | f[10] << 8);
    });
    bytes = (int)d.size();
    if (type == 0xFF) return type;
    if (type != 5) px.clear();
    size_t o = 0;
    for (size_t i = 0; i < d.size();) {
      const uint8_t c = d[i++];
      auto two = [&] { const uint16_t v = d.at(i) | d.at(i + 1) << 8; i += 2; return v; };
      if (type == 3) {
        if (c < 128) for (int k = 0; k <= c; k++) px.push_back(two());
        else px.insert(px.end(), c - 127, two());
      } else if (c < 0x80) for (int k = 0; k <= c; k++) px.at(o++) = two();
      else if (c < 0xC0) { const uint16_t v = two(); for (int k = 0; k < c - 0x7E; k++) px.at(o++) = v; }
      else o += c < 0xFF ? c - 0xBF : two();
    }
    return type;
  }
  bool same() const { return px.size() == 320 * 240 && std::equal(px.begin(), px.end(), &display.px[0]); }
};

TEST(LvglScreens, TheLiveViewIsTheScreen) {
  with("live", [] {
    openScreen("settings");
    LiveView v;
    EXPECT_EQ(v.ask(5), 3);
    EXPECT_TRUE(v.same());
    const int whole = v.bytes;
    EXPECT_EQ(v.ask(7), 0xFF);
    tap("Radio");
    EXPECT_EQ(v.ask(7), 5);
    EXPECT_TRUE(v.same()) << "the page opened";
    openScreen("settings");
    EXPECT_EQ(v.ask(5), 3) << "the last one lost on the way: whole again";
    EXPECT_TRUE(v.same());

    // A finger led down the list: the list goes with it, frame after frame.
    auto y = [] { int x, at = -1; where("Radio", x, at); return at; };
    const int from = y();
    ASSERT_GT(from, 0);
    int least = whole;
    for (int k = 0; k <= 8; k++) {
      ASSERT_EQ(cli("touch 160 " + std::to_string(200 - 5 * k)), "OK");
      pass(100, 20);
      v.ask(7);
      if (k) least = std::min(least, v.bytes);
      EXPECT_TRUE(v.same()) << "led by " << 5 * k;
    }
    EXPECT_LT(y(), from - 15) << "the list didn't follow the finger";
    EXPECT_LT(least, whole);
    ASSERT_EQ(cli("touch up"), "OK");
    pass(800, 20);

    // Put down and lifted between two of LVGL's looks: still a tap.
    int x, at;
    openScreen("settings");
    ASSERT_TRUE(where("Radio", x, at));
    cli("touch " + std::to_string(x) + " " + std::to_string(at));
    cli("touch up");
    pass(800, 20);
    EXPECT_FALSE(there("Bluetooth") && there("Radio") && y() == at) << "the tap was missed";
    // The page gone with the finger down: lifted by itself.
    openScreen("settings");
    cli("touch 160 120");
    pass(3000, 20);
    EXPECT_EQ(lv_indev_get_state(lv_indev_get_next(NULL)), LV_INDEV_STATE_RELEASED);
  });
}

// ── Nodes ─────────────────────────────────────────────────────────────────────

// More contacts than the 64 rows there once were: all of them, in each order.
TEST(LvglScreens, NodesInEveryOrder) {
  for (const bool polish : { false, true }) with("orders", [polish] {
    const std::string lang = polish ? "-pl" : "";
    cli("fakegps 49.25,19.95");
    for (int k = 1; k <= 90; k++) {
      char name[24];
      snprintf(name, sizeof(name), "Node %02d", k);
      ASSERT_EQ(addContactFull((uint8_t)(0x20 + k), name, ADV_REPEATER, 0, 49250000 + (91 - k) * 9000, 19950000, deviceTime() - k * 60), RESP_OK);
    }
    ASSERT_EQ(addContact(0x91, "Zakopane", ADV_REPEATER, 0), RESP_OK);
    ASSERT_EQ(addContact(0x92, "Two away", ADV_REPEATER, 2, { 1, 2 }), RESP_OK);
    ASSERT_EQ(addContact(0x93, "\xC5\x81\xC3\xB3" "d\xC5\xBA", ADV_REPEATER, 12, Frame(12, 7)), RESP_OK);
    ASSERT_EQ(addContact(0x94, "Alfa", ADV_CHAT, 1, { 1 }), RESP_OK);
    inPolish(polish);
    openScreen("nearby");
    EXPECT_TRUE(there("94 "));
    EXPECT_TRUE(there("Node 90"));
    whole();
    shot("orders-near" + lang);
    tap(polish ? "Najbliższe" : "Nearest");
    shot("orders-choice" + lang);
    tap(polish ? "Nazwa" : "Name");
    EXPECT_TRUE(there("Alfa"));
    shot("orders-name" + lang);
    whole();
    tap(polish ? "Nazwa" : "Name");
    tap(polish ? "Hopy" : "Hops");
    EXPECT_TRUE(there("Zakopane"));
    shot("orders-hops" + lang);
    sim_scroll(100);
    pass(400, 20);
    EXPECT_TRUE(there(polish ? "12 hopów" : "12 hops"));
    whole();
  });
}

#include "keys_and_power.inc"

FIRMWARE_TEST_MAIN_NO_DEVICE()
