#include <functional>

#include "../firmware/FakeNode.h"
#include "../firmware/Touch.h"
#include "../firmware/Walks.h"

#include "MyMesh.h"
#include "UITask.h"
#if FEAT_KID_MODE
#include <string>
#include "Board.h"
#include <helpers/MultiSerialInterface.h>
#include "../../examples/companion_radio/ui-core/UiCore.h"
#include "../../examples/companion_radio/ui-core/OwnWords.h"
#include "../../examples/companion_radio/ui-core/SettingsSchema.h"
#endif

// End-to-end Kid Mode tests on ui-lvgl (Wio Tracker L2 touch and MeshPager X2
// keys-only mode) under ASan/UBSan (env:native_lvgl).

using namespace fw;

extern MyMesh the_mesh;
extern UITask ui_task;
#if FEAT_KID_MODE
extern "C" void sim_wifi_save(const char* ssid, const char* pass);
#endif

namespace {

void with(const char* what, const std::function<void()>& use) {
  cleanDevice();
  sim_hold_clock(HELD_FROM);
  device(what, [&] {
    pass(9000);
    use();
  });
}

}  // namespace

#if FEAT_KID_MODE

extern MultiSerialInterface interface_manager;
extern "C" void sim_keys_ui(int on);

namespace {

struct StubBleIface : public BaseSerialInterface {
  bool on = true;
  void enable() override { on = true; }
  void disable() override { on = false; }
  bool isEnabled() const override { return on; }
  bool isConnected() const override { return false; }
  bool isWriteBusy() const override { return false; }
  size_t writeFrame(const uint8_t[], size_t) override { return 0; }
  size_t checkRecvFrame(uint8_t[]) override { return 0; }
};

void setupKidDevice(FakeChannel& fam, FakeChannel& oth, FakeNode& alice, const char* pin = "4321") {
  fam.setUp();
  oth.setUp();
  ASSERT_EQ(alice.add(ADV_CHAT), RESP_OK);
  ASSERT_EQ(cli(std::string("set lock.pin ") + pin), "OK");
  ASSERT_EQ(cli("set lock.kid.channel #family"), "OK");
  ASSERT_EQ(cli("set lock.kid on"), "OK");
  pass(500, 20);
  ASSERT_TRUE(ui_task.kidModeActive());
}

void pressKey(uint8_t mask, int hold_ms = 80) {
  ASSERT_EQ(cli("keys " + std::to_string(mask) + " " + std::to_string(hold_ms)), "OK");
  pass(hold_ms + 300, 20);
}

// Walks lv_layer_sys() where KeyNav's footer hint bar (s_hints) lives.
bool hintHas(const char* what) {
  struct Seek { const char* t; bool found = false; } s{ what };
  lv_obj_update_layout(lv_layer_sys());
  lv_obj_tree_walk(lv_layer_sys(), [](lv_obj_t* o, void* u) -> lv_obj_tree_walk_res_t {
    auto* k = static_cast<Seek*>(u);
    if (lv_obj_is_hidden(o)) return LV_OBJ_TREE_WALK_SKIP_CHILDREN;
    if (lv_obj_check_type(o, &lv_label_class) && strstr(lv_label_get_text(o), k->t)) k->found = true;
    return LV_OBJ_TREE_WALK_NEXT;
  }, &s);
  return s.found;
}

}  // namespace

TEST(LvglKidMode, TouchScreensMessagesIsolationAndBlockedViews) {
  with("lvgl-kid-touch", [] {
    FakeChannel fam(1, "#family", 0x42);
    FakeChannel oth(2, "#other", 0x77);
    FakeNode alice(811, "Alice");
    // Seed pre-existing outgoing messages BEFORE enabling Kid Mode to test
    // OwnWords isolation non-vacuously (OwnWords::gather reads "Me: " entries).
    fam.setUp();
    oth.setUp();
    ASSERT_EQ(alice.add(ADV_CHAT), RESP_OK);
    ASSERT_TRUE(ui_task.core().sendChannelText(1, "Supercalifragilistic"));
    ASSERT_TRUE(ui_task.core().sendChannelText(2, "Forbiddenwordzzz"));
    {
      ContactInfo* ci = the_mesh.lookupContactByPubKey(alice.key(), PUB_KEY_SIZE);
      ASSERT_NE(ci, nullptr);
      ASSERT_TRUE(ui_task.core().sendDirectText(*ci, "Secretwordqqq"));
    }
    pass(200, 20);
    // Non-vacuous check: with Kid Mode OFF, OwnWords includes all 3 words.
    {
      suggest::Own::Entry buf[64];
      suggest::Own own(buf, 64);
      suggest::gather(own, ui_task.core().history);
      suggest::Offer off;
      suggest::Finder::find("Forbiddenw", suggest::Dict{}, &own, off);
      ASSERT_GT(off.n, 0);
      suggest::Finder::find("Secretword", suggest::Dict{}, &own, off);
      ASSERT_GT(off.n, 0);
    }

    // Non-vacuous check: Home edit mode can hide app 0 ("Messages") and reorder
    // app 0 past Kid-visible app 2 ("Settings") while Kid Mode is OFF; entering
    // Kid Mode leaves edit mode so stale homeAppToggle/homeAppDrop calls are no-ops.
    openScreen("home");
    ui_task.homeEdit(true);
    pass(200, 20);
    ASSERT_TRUE(there("Done"));
    int mx = -1, my = -1, sx = -1, sy = -1;
    ASSERT_TRUE(where("Messages", mx, my));
    ASSERT_TRUE(where("Settings", sx, sy));
    ASSERT_LT(mx, sx);
    ui_task.homeAppDrop(0, 2);
    pass(200, 20);
    ASSERT_TRUE(where("Messages", mx, my));
    ASSERT_TRUE(where("Settings", sx, sy));
    ASSERT_GT(mx, sx);
    ui_task.homeAppDrop(2, 0);
    pass(200, 20);
    ASSERT_TRUE(where("Messages", mx, my));
    ASSERT_TRUE(where("Settings", sx, sy));
    ASSERT_LT(mx, sx);
    ui_task.homeAppToggle(0);
    ui_task.homeEdit(false);
    pass(200, 20);
    ASSERT_FALSE(there("Messages"));
    ui_task.homeEdit(true);
    ui_task.homeAppToggle(0);
    pass(200, 20);
    ASSERT_TRUE(there("Done"));

    // Non-vacuous check: an active non-kid toast on lv_layer_top() must be dismissed on Kid Mode entry.
    ui_task.showToast("SOS: SecretAlice", 5000);
    pass(100, 20);
    ASSERT_TRUE(there("SOS: SecretAlice"));

    setupKidDevice(fam, oth, alice);

    // Home screen: edit mode exited on Kid Mode entry, active toast dismissed, no Flashlight app, homeEdit/homeApp* blocked.
    EXPECT_EQ(screen(), "home");
    EXPECT_FALSE(there("Done"));
    EXPECT_FALSE(there("SOS: SecretAlice"));
    ui_task.homeAppToggle(0);
    ui_task.homeAppDrop(0, 2);
    ui_task.homeEdit(true);
    pass(200, 20);
    EXPECT_FALSE(there("Done"));
    ui_task.setHomePage(3);   // home::APPS
    pass(200, 20);
    ASSERT_TRUE(where("Messages", mx, my));
    ASSERT_TRUE(where("Settings", sx, sy));
    EXPECT_LT(mx, sx);
    EXPECT_FALSE(there("Flashlight"));
    ui_task.setHomePage(1);   // home::CLOCK
    pass(200, 20);

    // Messages jumps straight into #family thread; Back returns to Home.
    ui_task.showChats();
    pass(400, 20);
    EXPECT_EQ(screen(), "thread");
    EXPECT_TRUE(there("#family"));
    ui_task.back();
    pass(400, 20);
    EXPECT_EQ(screen(), "home");

    // OwnWords + RX isolation: allowed channel works; other channel & DM excluded.
    {
      suggest::Own::Entry buf[64];
      suggest::Own own(buf, 64);
      suggest::gather(own, ui_task.core().history);
      suggest::Offer off;
      suggest::Finder::find("Supercalif", suggest::Dict{}, &own, off);
      EXPECT_GT(off.n, 0);
      suggest::Finder::find("Forbiddenw", suggest::Dict{}, &own, off);
      EXPECT_EQ(off.n, 0);
      suggest::Finder::find("Secretword", suggest::Dict{}, &own, off);
      EXPECT_EQ(off.n, 0);
    }
    const int fam_before = ui_task.core().history.histCountForChannel(1);
    const int oth_before = ui_task.core().history.histCountForChannel(2);
    const int dm_before = ui_task.core().history.dmHistCount();
    fam.say("Dad", "Hello kid");
    oth.say("Bob", "Adult msg");
    alice.dm("Adult dm");
    pass(400, 20);
    EXPECT_EQ(ui_task.core().history.histCountForChannel(1), fam_before + 1);
    EXPECT_EQ(ui_task.core().history.histCountForChannel(2), oth_before);
    EXPECT_EQ(ui_task.core().history.dmHistCount(), dm_before);

    // Clearing kid channel shows "Kid mode: no channel"; CLI unlock from here
    // must transition to chats list (not a bogus "Channel 255" thread!).
    ASSERT_EQ(cli("set lock.kid.channel none"), "OK");
    pass(200, 20);
    ui_task.showChats();
    pass(400, 20);
    EXPECT_EQ(screen(), "thread");
    EXPECT_TRUE(there("Kid mode: no channel"));
    ASSERT_EQ(cli("set lock.kid off"), "OK");
    pass(400, 20);
    EXPECT_EQ(screen(), "chats");
    EXPECT_FALSE(there("Channel 255"));
    ASSERT_EQ(cli("set lock.kid.channel #family"), "OK");
    ASSERT_EQ(cli("set lock.kid on"), "OK");
    pass(200, 20);
    openScreen("home");

    // Non-vacuous OFF preconditions for openMap(false), quickPanel, Map tools button,
    // Waypoints popup, TrailStore rendering, and _map_follow restoration.
    ui_task.core().waypoints.add(50061430, 19936580, deviceTime(), "SecretHome");
    int trail_pts = 0;
    {
      TrailStore& ts = ui_task.core().trail.store();
      const uint32_t t0 = deviceTime();
      for (int i = 0; i < 5; i++)
        ASSERT_TRUE(ts.addPoint(50061430 + i * 1000, 19936580 + (i % 2) * 1000 + i * 500, t0 + (uint32_t)i * 60, 1));
      ts.settle();
      trail_pts = ts.count();
      ASSERT_GE(trail_pts, 4);
    }
    ASSERT_EQ(cli("set lock.kid off"), "OK");
    pass(200, 20);
    ui_task.showFlashlight();
    pass(150, 20);
    ASSERT_TRUE(ui_task.flashlightOn());
    ui_task.flashlightClose();
    pass(150, 20);
    ASSERT_FALSE(ui_task.flashlightOn());
    swipe(160, 4, 160, 190, 220);
    ASSERT_TRUE(ui_task.quickPanelOpen());
    ui_task.quickPanelClose(false);
    pass(200, 20);
    ui_task.openMap(false);
    pass(300, 20);
    ASSERT_EQ(screen(), "map");
    ASSERT_FALSE(ui_task.mapPicksRoute());
    ASSERT_EQ(ui_task.simTrailSyncCount(), trail_pts);
    ASSERT_TRUE(ui_task.simMapFollow());
    ui_task.simMapAt("50.06,19.93,14");
    pass(150, 20);
    ASSERT_FALSE(ui_task.simMapFollow());
    // Regression: Node > Route > Map must preserve _route_pick when Kid Mode is OFF,
    // and entering Kid Mode must tear down route picking cleanly.
    ui_task.showRoute(alice.key());
    pass(250, 20);
    tap("Map");
    pass(300, 20);
    ASSERT_EQ(screen(), "map");
    ASSERT_TRUE(ui_task.mapPicksRoute());
    ASSERT_NE(ui_task.mapRouteBar(), nullptr);
    ASSERT_EQ(cli("set lock.kid on"), "OK");
    pass(200, 20);
    EXPECT_EQ(screen(), "home");
    EXPECT_FALSE(ui_task.mapPicksRoute());
    EXPECT_EQ(ui_task.mapRouteBar(), nullptr);
    EXPECT_EQ(ui_task.core().trail.store().count(), trail_pts);
    EXPECT_EQ(ui_task.simTrailSyncCount(), 0);
    EXPECT_TRUE(ui_task.simMapFollow());
    // Home minimap & full Map in Kid Mode keep parent's trail hidden while preserving
    // boot-default _map_follow == true; unlocking re-syncs the preserved trail immediately.
    ui_task.setHomePage(2);   // home::MAP
    pass(300, 20);
    EXPECT_EQ(ui_task.simTrailSyncCount(), 0);
    ui_task.openMap(true);
    pass(300, 20);
    EXPECT_EQ(screen(), "map");
    EXPECT_EQ(ui_task.simTrailSyncCount(), 0);
    EXPECT_TRUE(ui_task.simMapFollow());
    ASSERT_EQ(cli("set lock.kid off"), "OK");
    pass(200, 20);
    EXPECT_EQ(screen(), "map");
    EXPECT_TRUE(ui_task.simMapFollow());
    EXPECT_EQ(ui_task.simTrailSyncCount(), trail_pts);
    ui_task.openMap(true);
    pass(300, 20);
    ASSERT_TRUE(there(LV_SYMBOL_BARS));
    ui_task.navToolsPopup();
    pass(250, 20);
    ASSERT_TRUE(there("Map tools"));
    ui_task.navTargetsPopup();
    pass(250, 20);
    ASSERT_TRUE(there("SecretHome"));
    ui_task.back();
    // Regression (ASan UAF): leaving Map with area-selection active frees the
    // map screen; enabling Kid Mode afterwards must not touch freed s_bar/s_layer.
    ui_task.openMap(true);
    pass(250, 20);
    ui_task.areaSelectBegin();
    ASSERT_TRUE(ui_task.areaSelecting());
    openScreen("home");
    pass(250, 20);
    EXPECT_FALSE(ui_task.areaSelecting());
    ASSERT_EQ(cli("set lock.kid on"), "OK");
    pass(200, 20);

    for (const char* blocked : { "contacts", "nearby", "wifi", "radio", "scopes", "repeater",
                                 "bot", "storage", "gallery", "quick", "sos", "ota", "admin",
                                 "backup" }) {
      EXPECT_FALSE(ui_task.showScreenNamed(blocked)) << blocked;
      pass(150, 20);
      EXPECT_EQ(screen(), "home") << blocked;
    }
    ui_task.openMap(false);
    pass(150, 20);
    EXPECT_EQ(screen(), "home");

    ui_task.routesPopup();
    pass(150, 20);
    EXPECT_FALSE(there("Routes"));

    ui_task.showFlashlight();
    pass(150, 20);
    EXPECT_FALSE(ui_task.flashlightOn());

    ui_task.powerMenu();
    EXPECT_FALSE(ui_task.powerMenuOpen());
    pass(150, 20);
    EXPECT_FALSE(ui_task.powerMenuOpen());

    ui_task.powerSos();
    EXPECT_FALSE(ui_task.powerMenuOpen());

    EXPECT_FALSE(ui_task.quickPanelBegin());
    swipe(160, 4, 160, 190, 220);
    EXPECT_FALSE(ui_task.quickPanelOpen());

    // USB mount popup suppressed in Kid Mode.
    ASSERT_EQ(cli("usb 1"), "OK");
    pass(400, 20);
    EXPECT_FALSE(ui_task.usbPanelUp());
    ASSERT_EQ(cli("usb 0"), "OK");

    // Read-only Map during Kid Mode hides Tools button and blocks tools/waypoints/routes popups.
    ui_task.openMap(true);
    pass(400, 20);
    EXPECT_EQ(screen(), "map");
    EXPECT_FALSE(there(LV_SYMBOL_BARS));
    ui_task.navToolsPopup();
    pass(150, 20);
    EXPECT_FALSE(there("Map tools"));
    ui_task.navTargetsPopup();
    pass(150, 20);
    EXPECT_FALSE(there("SecretHome"));
    ui_task.routesPopup();
    pass(150, 20);
    EXPECT_FALSE(there("Routes"));

    ui_task.showDiag();
    pass(400, 20);
    EXPECT_EQ(screen(), "diag");
    EXPECT_FALSE(there("Noise"));
    EXPECT_FALSE(there("Reset"));

    ui_task.showClock();
    pass(400, 20);
    EXPECT_EQ(screen(), "clock");
    EXPECT_TRUE(there("Stopwatch"));
    EXPECT_FALSE(there("Alarm"));
    EXPECT_FALSE(there("Timer"));

    // Bidirectional CLI unlock while on SCR_CLOCK must rebuild full 5-tab clock screen
    // in the ACTIVE UI language (not stuck in i18n::English from SettingsCli::handle)!
    {
      static const uint32_t H[] = { i18n::fnv1a("Timer") };
      static const uint32_t O[] = { 0 };
      static const char T[] = "Minutnik\0";
      static const i18n::Lang FAKE_PL = { 99, "pl", "Polski", 1, H, O, T, i18n::PL_SLAVIC, (uint32_t)sizeof(T), nullptr };
      const i18n::Lang* prev_lang = i18n::activeRef();
      i18n::activeRef() = &FAKE_PL;
      ASSERT_EQ(cli("set lock.kid off"), "OK");
      pass(400, 20);
      i18n::activeRef() = prev_lang;
      EXPECT_EQ(i18n::englishDepth(), 0);
      EXPECT_EQ(screen(), "clock");
      EXPECT_TRUE(there("Alarm"));
      EXPECT_TRUE(there("Minutnik"));
      EXPECT_FALSE(there("Timer"));
    }
    // Entering Kid Mode while a child screen popup (e.g. Repeater frequency popup)
    // is open must tear it down cleanly without leaving dangling overlay state.
    ui_task.showRepeater();
    pass(250, 20);
    ui_task.radioFreqPopup(true);
    pass(200, 20);
    ASSERT_TRUE(there("Frequency, MHz"));
    ASSERT_EQ(cli("set lock.kid on"), "OK");
    pass(300, 20);
    EXPECT_FALSE(there("Frequency, MHz"));
    EXPECT_EQ(screen(), "home");
    ASSERT_EQ(cli("set lock.kid off"), "OK");
    pass(200, 20);
    ui_task.showRepeater();
    pass(200, 20);
    ui_task.back();
    pass(200, 20);
    EXPECT_EQ(screen(), "home");
    ASSERT_EQ(cli("set lock.kid on"), "OK");
    pass(200, 20);

    // GPS read-only (non-vacuous): with GPS off and Kid Mode OFF, "Turn on" is shown;
    // with Kid Mode ON, "Turn on" is hidden.
    ASSERT_EQ(cli("set gps off"), "OK");
    ASSERT_EQ(cli("set lock.kid off"), "OK");
    pass(200, 20);
    ui_task.showGps(false);
    pass(400, 20);
    ASSERT_EQ(screen(), "gps");
    ASSERT_TRUE(there("Turn on"));
    ASSERT_EQ(cli("set lock.kid on"), "OK");
    pass(300, 20);
    ui_task.showGps(false);
    pass(400, 20);
    EXPECT_EQ(screen(), "gps");
    EXPECT_FALSE(there("Turn on"));

    ui_task.showScreenNamed("battery");
    pass(400, 20);
    EXPECT_EQ(screen(), "battery");
    EXPECT_FALSE(there("Reset"));

    // Queued MessageArrived for the active kid channel right before revoking
    // lock.kid.channel must be purged/dropped rather than showing a banner.
    {
      UiEvent& ev = ui_task.core().events.push(UiEventType::MessageArrived, "Mom");
      ev.kind = UIEventType::channelMessage;
      ev.idx = 1;
    }
    ASSERT_EQ(cli("set lock.kid.channel none"), "OK");
    pass(250, 20);
    EXPECT_FALSE(there("Mom"));
    ASSERT_EQ(cli("set lock.kid.channel #family"), "OK");
    pass(200, 20);

    // Pocket lock sleeps and wakes without asking for parent PIN.
    ui_task.simLock(true);
    pass(300, 20);
    EXPECT_TRUE(ui_task.locked());
    EXPECT_FALSE(there("Enter PIN"));

    // Ringing alarm overlay must stay foregrounded above rebuilt lock screen across
    // CLI Kid Mode OFF <-> ON transitions so Dismiss/Snooze stays clickable.
    ui_task.core().events.push(UiEventType::ClockAlert, "Wake up");
    pass(200, 20);
    ASSERT_TRUE(there("Wake up"));
    ASSERT_EQ(cli("set lock.kid off"), "OK");
    pass(250, 20);
    ASSERT_EQ(cli("set lock.kid on"), "OK");
    pass(250, 20);
    tap("Dismiss");
    pass(200, 20);
    EXPECT_FALSE(there("Wake up"));
    EXPECT_TRUE(ui_task.locked());
    EXPECT_FALSE(there("Enter PIN"));

    ui_task.simLock(false);
    pass(300, 20);
    EXPECT_FALSE(ui_task.locked());
    EXPECT_TRUE(ui_task.kidModeActive());

    // Disabling Kid Mode via CLI while asleep on SCR_THREAD (auto_lock == 0) must arm
    // PIN lock on wake WITHOUT prematurely clearing unseen channel unread counts.
    ui_task.showChats();
    pass(250, 20);
    ASSERT_EQ(screen(), "thread");
    ASSERT_EQ(cli("set lock off"), "OK");
    ASSERT_EQ(cli("set display.wake off"), "OK");
    ui_task.simSleep(true);
    pass(300, 20);
    EXPECT_FALSE(ui_task.locked());
    fam.say("Mom", "Arrived while asleep");
    pass(400, 20);
    ASSERT_GT(ui_task.core().history.chUnread(1), 0);
    ASSERT_EQ(cli("set lock.kid off"), "OK");
    pass(300, 20);
    EXPECT_TRUE(ui_task.locked());
    EXPECT_GT(ui_task.core().history.chUnread(1), 0);
    ui_task.simSleep(false);
    pass(300, 20);
    EXPECT_TRUE(ui_task.locked());
    EXPECT_TRUE(there("Enter PIN"));

    // Sleeping while partial PIN digits are typed on s_lock must clear visible dots
    // and scrub _pin_entry so waking accepts a fresh 4-digit PIN cleanly.
    ui_task.pinKey("1");
    ui_task.pinKey("2");
    pass(100, 20);
    ASSERT_TRUE(there("\xE2\x80\xA2\xE2\x80\xA2"));
    ASSERT_FALSE(ui_task.simPinBuffersZero());
    ui_task.simSleep(true);
    pass(200, 20);
    EXPECT_TRUE(ui_task.simPinBuffersZero());
    ui_task.simSleep(false);
    pass(200, 20);
    EXPECT_TRUE(ui_task.locked());
    EXPECT_FALSE(there("\xE2\x80\xA2"));
    for (const char* d : { "4", "3", "2", "1" }) ui_task.pinKey(d);
    pass(200, 20);
    EXPECT_FALSE(ui_task.locked());

    // Direct lockScreen() (QuickPanel/PowerMenu Lock) over an open pinSetupPopup()
    // must keep s_lock's dot/status labels alive after deferred popup deletion.
    ui_task.pinSetupPopup();
    pass(200, 20);
    ui_task.pinSetupKey("1");
    ui_task.pinSetupKey("2");
    pass(100, 20);
    ASSERT_TRUE(there("\xE2\x80\xA2\xE2\x80\xA2"));
    ui_task.simLock(true);
    pass(250, 20);
    ASSERT_TRUE(ui_task.locked());
    ASSERT_TRUE(there("Enter PIN"));
    ui_task.pinKey("1");
    ui_task.pinKey("2");
    pass(100, 20);
    EXPECT_TRUE(there("\xE2\x80\xA2\xE2\x80\xA2"));
    ASSERT_FALSE(ui_task.simPinBuffersZero());
    // Clearing PIN over CLI while locked with partial digits swaps PIN card -> slider card
    // in refreshLock() and scrubs _pin_entry cleanly in RAM.
    ASSERT_EQ(cli("set lock on"), "OK");
    ASSERT_EQ(cli("set lock.pin "), "OK");
    pass(1200, 100);
    EXPECT_TRUE(ui_task.locked());
    EXPECT_FALSE(there("Enter PIN"));
    EXPECT_FALSE(there("\xE2\x80\xA2"));
    EXPECT_TRUE(ui_task.simPinBuffersZero());
    ASSERT_EQ(cli("set lock.pin 4321"), "OK");
    pass(1200, 100);
    ASSERT_TRUE(ui_task.locked());
    ASSERT_TRUE(there("Enter PIN"));
    EXPECT_FALSE(there("\xE2\x80\xA2"));
    for (const char* d : { "4", "3", "2", "1" }) ui_task.pinKey(d);
    pass(200, 20);
    EXPECT_FALSE(ui_task.locked());

    // Sleeping while pinSetupPopup() is open mid-confirm (auto_lock == 0, !pinSet())
    // must close the popup and scrub both _pin_entry and _pin_new in RAM.
    ASSERT_EQ(cli("set lock off"), "OK");
    ASSERT_EQ(cli("set lock.pin "), "OK");
    ui_task.pinSetupPopup();
    pass(200, 20);
    for (const char* d : { "5", "6", "7", "8", LV_SYMBOL_OK, "5", "6" }) ui_task.pinSetupKey(d);
    pass(100, 20);
    ASSERT_TRUE(there("Once more to confirm"));
    ASSERT_TRUE(there("\xE2\x80\xA2\xE2\x80\xA2"));
    ASSERT_FALSE(ui_task.simPinBuffersZero());
    ui_task.simSleep(true);
    pass(200, 20);
    EXPECT_TRUE(ui_task.simPinBuffersZero());
    ui_task.simSleep(false);
    pass(200, 20);
    EXPECT_FALSE(there("Once more to confirm"));
    EXPECT_FALSE(there("\xE2\x80\xA2"));

    // Deferred mapLiveBegin() across sleep/lock on SCR_MAP: disabling Kid Mode via
    // CLI while asleep must defer live tiles until wake + unlock (then refresh
    // map availability/layout immediately), and leaving SCR_MAP must cancel deferral.
    ASSERT_EQ(cli("set wifi on"), "OK");
    ui_task.setLiveTiles(true);
    sim_wifi_save("home", "secret");
    ASSERT_EQ(cli("set lock.pin 4321"), "OK");
    ASSERT_EQ(cli("set lock.kid on"), "OK");
    pass(200, 20);
    ui_task.openMap(true);
    pass(300, 20);
    ASSERT_EQ(screen(), "map");
    ASSERT_FALSE(ui_task.simMapLiveOn());
    ui_task.simSleep(true);
    pass(200, 20);
    ASSERT_EQ(cli("set lock.kid off"), "OK");
    pass(250, 20);
    EXPECT_TRUE(ui_task.locked());
    EXPECT_FALSE(ui_task.simMapLiveOn());
    ui_task.simSleep(false);
    pass(200, 20);
    EXPECT_TRUE(ui_task.locked());
    EXPECT_FALSE(ui_task.simMapLiveOn());
    for (const char* d : { "4", "3", "2", "1" }) ui_task.pinKey(d);
    pass(250, 20);
    EXPECT_FALSE(ui_task.locked());
    EXPECT_TRUE(ui_task.simMapLiveOn());
    EXPECT_FALSE(there("No map on the SD card"));

    // Leaving SCR_MAP while deferred clears _map_live_defer so waking on Home does not start live tiles.
    ASSERT_EQ(cli("set lock.kid on"), "OK");
    pass(200, 20);
    ui_task.openMap(true);
    pass(300, 20);
    ASSERT_FALSE(ui_task.simMapLiveOn());
    ui_task.simSleep(true);
    pass(200, 20);
    ASSERT_EQ(cli("set lock.kid off"), "OK");
    pass(250, 20);
    EXPECT_FALSE(ui_task.simMapLiveOn());
    ui_task.showHome();
    pass(200, 20);
    ui_task.simSleep(false);
    pass(200, 20);
    for (const char* d : { "4", "3", "2", "1" }) ui_task.pinKey(d);
    pass(250, 20);
    EXPECT_FALSE(ui_task.locked());
    EXPECT_FALSE(ui_task.simMapLiveOn());
  });
}

static int countLabels(const char* text, bool exact = false) {
  struct Ctx { const char* text; bool exact; int n; } ctx = { text, exact, 0 };
  lv_obj_tree_walk(lv_screen_active(), [](lv_obj_t* o, void* ud) -> lv_obj_tree_walk_res_t {
    if (lv_obj_is_hidden(o)) return LV_OBJ_TREE_WALK_SKIP_CHILDREN;
    if (lv_obj_check_type(o, &lv_label_class)) {
      auto* c = (Ctx*)ud;
      const char* t = lv_label_get_text(o);
      if (t && (c->exact ? !strcmp(t, c->text) : strstr(t, c->text) != nullptr)) c->n++;
    }
    return LV_OBJ_TREE_WALK_NEXT;
  }, &ctx);
  return ctx.n;
}

TEST(LvglKidMode, SettingsReadOnlyBtPinMaskedAndNoOraclePinUnlock) {
  with("lvgl-kid-unlock", [] {
    FakeChannel fam(1, "#family", 0x42);
    FakeChannel oth(2, "#other", 0x77);
    FakeNode alice(812, "Alice");
    // Enable WiFi BEFORE Kid Mode and prove it survives Kid Mode ON -> OFF.
    ASSERT_EQ(cli("set wifi on"), "OK");
    ASSERT_EQ(get("wifi"), "On");
    sim_wifi_save("HomeNet", "secret123");
    the_mesh.getNodePrefs()->cov_on = 1;
    the_mesh.getNodePrefs()->cov_home_lat = 50061430;
    the_mesh.getNodePrefs()->cov_home_lon = 19936580;
    auto covStatusPlain = [] {
      return countLabels("Not recording.") + countLabels("Waiting for a GPS fix.")
           + countLabels("No SD card: nothing is recorded.")
           + countLabels("In the home zone: not recording here.");
    };
    // Non-vacuous BT PIN, WiFi SSID, and Coverage home-zone/status checks: all
    // render in plaintext when Kid Mode is OFF and mask to "Locked" when ON.
    static StubBleIface stub_ble;
    stub_ble.on = true;
    interface_manager.addInterface(InterfaceType::Bluetooth, &stub_ble);
    the_mesh.setBLEPin(654321);
    ui_task.showSettings();
    pass(400, 20);
    for (int i = 0; i < 6 && !there("Bluetooth") && sim_scroll(80) > 0; i++) pass(60, 20);
    ASSERT_TRUE(there("Bluetooth"));
    EXPECT_TRUE(there("PIN 654321"));
    for (int i = 0; i < 6 && !there("WiFi") && sim_scroll(80) > 0; i++) pass(60, 20);
    ASSERT_TRUE(there("WiFi"));
    EXPECT_TRUE(there("HomeNet"));
    EXPECT_EQ(countLabels("Locked", true), 0);
    ui_task.blePinPopup();
    pass(250, 20);
    EXPECT_TRUE(there("Bluetooth PIN"));
    ui_task.back();
    pass(200, 20);
    ui_task.showSchemaSettings(settings::PG_COUNT + 5);   // PG_COVERAGE
    pass(300, 20);
    ASSERT_EQ(countLabels("50.06143, 19.93658", true), 1);
    ASSERT_EQ(covStatusPlain(), 1);
    ASSERT_EQ(countLabels("Locked", true), 0);

    setupKidDevice(fam, oth, alice, "4321");

    // Settings: Bluetooth PIN and saved WiFi SSID are BOTH masked as "Locked"
    // (exact count == 2 prevents Bluetooth from aliasing WiFi); blePinPopup() blocked.
    ui_task.showSettings();
    pass(500, 20);
    EXPECT_EQ(screen(), "settings");
    for (int i = 0; i < 6 && !there("Bluetooth") && sim_scroll(80) > 0; i++) pass(60, 20);
    EXPECT_TRUE(there("Bluetooth"));
    for (int i = 0; i < 6 && !there("WiFi") && sim_scroll(80) > 0; i++) pass(60, 20);
    EXPECT_TRUE(there("WiFi"));
    EXPECT_EQ(countLabels("Locked", true), 2);
    EXPECT_EQ(countLabels("654321"), 0);
    EXPECT_EQ(countLabels("HomeNet"), 0);
    ui_task.blePinPopup();
    pass(200, 20);
    EXPECT_FALSE(there("Bluetooth PIN"));
    for (int i = 0; i < 6 && sim_scroll(-80) > 0; i++) pass(60, 20);

    // Coverage map stays browsable read-only while masking BOTH Home Zone coords
    // and Status to "Locked" (exact count == 2 prevents either row from aliasing).
    ui_task.showSchemaSettings(settings::PG_COUNT + 5);   // PG_COVERAGE
    pass(300, 20);
    ASSERT_EQ(screen(), "settings-page");
    ASSERT_EQ(countLabels("HOME ZONE", true), 1);
    EXPECT_EQ(countLabels("50.06143"), 0);
    EXPECT_EQ(countLabels("19.93658"), 0);
    EXPECT_EQ(covStatusPlain(), 0);
    EXPECT_EQ(countLabels("Locked", true), 2);
    ui_task.showSettings();
    pass(400, 20);

    // Blocked popups in Settings are no-ops.
    ui_task.nodeNamePopup();
    pass(150, 20);
    EXPECT_FALSE(there("Node name"));
    ui_task.powerPopup(true);
    pass(150, 20);
    EXPECT_FALSE(there("Restart?"));
    ui_task.powerPopup(false);
    pass(150, 20);
    EXPECT_FALSE(there("Power off?"));

    // Open Display page and trigger Kid mode PIN unlock popup.
    tap("Display");
    pass(400, 20);
    EXPECT_EQ(screen(), "settings-page");
    tap("Kid mode");
    pass(300, 20);
    EXPECT_TRUE(there("Unlock kid mode"));

    // No-oracle check: entering 4 wrong digits does NOT auto-submit or count a miss until OK.
    for (const char* d : { "1", "1", "1", "1" }) ui_task.kidUnlockKey(d);
    pass(150, 20);
    EXPECT_FALSE(there("Wrong PIN"));
    EXPECT_TRUE(ui_task.kidModeActive());

    // Pressing OK registers the first miss; 4 more trigger 30 s lockout.
    ui_task.kidUnlockKey(LV_SYMBOL_OK);
    pass(150, 20);
    EXPECT_TRUE(there("Wrong PIN"));
    for (int attempt = 1; attempt < 5; attempt++) {
      for (const char* d : { "1", "1", "1", "1" }) ui_task.kidUnlockKey(d);
      ui_task.kidUnlockKey(LV_SYMBOL_OK);
      pass(150, 20);
    }
    EXPECT_TRUE(there("Too many tries - wait "));

    // Correct PIN during lockout is refused.
    for (const char* d : { "4", "3", "2", "1" }) ui_task.kidUnlockKey(d);
    ui_task.kidUnlockKey(LV_SYMBOL_OK);
    pass(150, 20);
    EXPECT_TRUE(ui_task.kidModeActive());

    // Wait past 30 s lockout with auto_off_secs == 0 ("Never"): kid unlock popup
    // must STILL auto-close and scrub non-empty partial PIN digits on idle!
    const uint16_t saved_aoff = the_mesh.getNodePrefs()->auto_off_secs;
    the_mesh.getNodePrefs()->auto_off_secs = 0;
    pass(31000, 500);
    EXPECT_FALSE(there("Unlock kid mode"));
    tap("Kid mode");
    pass(300, 20);
    ASSERT_TRUE(there("Unlock kid mode"));
    ui_task.kidUnlockKey("4");
    ui_task.kidUnlockKey("3");
    pass(100, 20);
    ASSERT_TRUE(there("\xE2\x80\xA2\xE2\x80\xA2"));
    ASSERT_FALSE(ui_task.simPinBuffersZero());
    pass(31000, 500);
    EXPECT_FALSE(ui_task.locked());
    EXPECT_FALSE(there("Unlock kid mode"));
    EXPECT_TRUE(ui_task.simPinBuffersZero());
    lv_display_trigger_activity(NULL);
    the_mesh.getNodePrefs()->auto_off_secs = saved_aoff;
    tap("Kid mode");
    pass(300, 20);
    EXPECT_TRUE(there("Unlock kid mode"));
    EXPECT_FALSE(there("\xE2\x80\xA2"));
    for (const char* d : { "4", "3", "2", "1" }) ui_task.kidUnlockKey(d);
    ui_task.kidUnlockKey(LV_SYMBOL_OK);
    pass(300, 20);
    EXPECT_FALSE(ui_task.kidModeActive());
    EXPECT_EQ(get("lock.kid"), "off");
    // Parent's persisted WiFi preference, saved SSID, and Coverage home zone/status survive intact!
    EXPECT_EQ(get("wifi"), "On");
    ui_task.showSettings();
    pass(400, 20);
    EXPECT_EQ(countLabels("HomeNet", true), 1);
    EXPECT_EQ(countLabels("Locked", true), 0);
    ui_task.showSchemaSettings(settings::PG_COUNT + 5);   // PG_COVERAGE
    pass(300, 20);
    EXPECT_EQ(countLabels("50.06143, 19.93658", true), 1);
    EXPECT_EQ(covStatusPlain(), 1);
    EXPECT_EQ(countLabels("Locked", true), 0);
  });
}

TEST(LvglKidMode, MeshPagerX2KeysModeScrollingAndBack) {
  with("lvgl-kid-x2", [] {
    sim_keys_ui(1);
    FakeChannel fam(1, "#family", 0x42);
    FakeChannel oth(2, "#other", 0x77);
    FakeNode alice(813, "Alice");
    setupKidDevice(fam, oth, alice, "4321");

    // Settings Time & units page (100% disabled controls) still scrolls down on X2.
    ui_task.showSchemaSettings(settings::PG_COUNT + 4);   // PG_TIME
    pass(400, 20);
    EXPECT_EQ(screen(), "settings-page");
    lv_obj_t* time_list = lv_obj_get_child(lv_screen_active(), 1);
    ASSERT_NE(time_list, nullptr);
    const int32_t time_y0 = lv_obj_get_scroll_y(time_list);
    for (int i = 0; i < 6; i++) pressKey(PAD_DOWN);
    EXPECT_GT(lv_obj_get_scroll_y(time_list), time_y0);

    // Settings Display page on X2: disabled controls still reveal their FLAG_NOTE
    // subtitles (e.g. Bluetooth "Locked", Kid channel "#family"), allow scrolling
    // down strictly (non-vacuous scroll delta), and OK on Kid mode opens unlock.
    static StubBleIface stub_ble_x2;
    stub_ble_x2.on = true;
    interface_manager.addInterface(InterfaceType::Bluetooth, &stub_ble_x2);
    the_mesh.setBLEPin(654321);
    // Visit Power first so s_left[SCR_SETTINGS_NAV] is populated; opening Display
    // afterwards must NOT spontaneously snap down to off-screen Kid mode on periodic look().
    ui_task.showSchemaSettings(settings::PG_COUNT + 3);   // PG_POWER
    pass(300, 20);
    ui_task.showSettings();
    pass(400, 20);
    EXPECT_TRUE(there("Locked"));
    EXPECT_FALSE(there("654321"));
    ui_task.showSchemaSettings(settings::PG_COUNT + 2);   // PG_DISPLAY
    pass(400, 20);
    EXPECT_EQ(screen(), "settings-page");
    lv_obj_t* list = lv_obj_get_child(lv_screen_active(), 1);
    ASSERT_NE(list, nullptr);
    const int32_t y_before = lv_obj_get_scroll_y(list);
    EXPECT_EQ(y_before, 0);
    for (int i = 0; i < 10; i++) {
      int kx = -1, ky = -1;
      if (where("Kid mode", kx, ky) && ky >= 40 && ky <= 200) break;
      pressKey(PAD_DOWN);
    }
    const int32_t y_after = lv_obj_get_scroll_y(list);
    EXPECT_GT(y_after, y_before);
    // Let KeyNav's periodic look() focus the newly scrolled-in Kid mode row.
    pass(400, 20);
    EXPECT_TRUE(there("#family"));

    // Pressing OK on the focused Kid mode row opens Unlock kid mode; Return closes popup without exiting Settings page.
    ASSERT_TRUE(hintHas("open"));
    pressKey(PAD_OK);
    pass(200, 20);
    EXPECT_TRUE(there("Unlock kid mode"));
    pressKey(PAD_RETURN);
    EXPECT_FALSE(there("Unlock kid mode"));
    EXPECT_EQ(screen(), "settings-page");
    // Scrolling back up so the only enabled row (Kid mode) leaves view must clear the "open" footer hint.
    for (int i = 0; i < 10; i++) pressKey(PAD_UP);
    pass(300, 20);
    EXPECT_FALSE(hintHas("open"));

    // Disabled segmented pick (Sound mode) must not be focused or mutated by OK/Right on X2.
    // Non-vacuous OFF precondition: focus starts on Sound mode and PAD_OK mutates it.
    ASSERT_EQ(cli("set lock.kid off"), "OK");
    pass(200, 20);
    const std::string sound_before = get("sound");
    ui_task.showSchemaSettings(settings::PG_SOUND);
    pass(300, 20);
    pressKey(PAD_OK);
    ASSERT_NE(get("sound"), sound_before);
    ASSERT_EQ(cli("set sound " + sound_before), "OK");
    ASSERT_EQ(cli("set lock.kid on"), "OK");
    pass(200, 20);
    ui_task.showSchemaSettings(settings::PG_SOUND);
    pass(300, 20);
    pressKey(PAD_OK);
    pressKey(PAD_RIGHT);
    EXPECT_EQ(get("sound"), sound_before);

    // X2 Settings: non-vacuous check of KeyNav footer hints on lv_layer_sys().
    // First prove hintHas("change") fires on enabled switch rows when Kid Mode is OFF.
    ASSERT_EQ(cli("set lock.kid off"), "OK");
    pass(200, 20);
    ui_task.showSettings();
    pass(400, 20);
    bool saw_change_off = false;
    for (int i = 0; i < 8; i++) {
      if (hintHas("change")) { saw_change_off = true; break; }
      pressKey(PAD_DOWN);
    }
    ASSERT_TRUE(saw_change_off);
    ASSERT_EQ(cli("set lock.kid on"), "OK");
    pass(200, 20);

    // Now in Kid Mode, scroll GPS (first enabled row, with disabled switch child)
    // into view: footer hint on lv_layer_sys() must show "open" and NOT "change",
    // PAD_RIGHT must not toggle GPS, and PAD_OK proves focus was on the GPS row.
    const std::string gps_before = get("gps");
    ui_task.showSettings();
    pass(400, 20);
    for (int i = 0; i < 10; i++) {
      int gx = -1, gy = -1;
      if (where("GPS", gx, gy) && gy >= 40 && gy <= 200) break;
      pressKey(PAD_DOWN);
    }
    pass(400, 20);
    EXPECT_FALSE(hintHas("change"));
    EXPECT_TRUE(hintHas("open"));
    pressKey(PAD_RIGHT);
    EXPECT_EQ(get("gps"), gps_before);
    pressKey(PAD_OK);
    EXPECT_EQ(screen(), "gps");

    // X2 Home PAD_UP options/switches drawer: prove it opens when OFF and is blocked when ON.
    ASSERT_EQ(cli("set lock.kid off"), "OK");
    pass(200, 20);
    openScreen("home");
    pressKey(PAD_UP);
    ASSERT_TRUE(there("Home screen"));
    pressKey(PAD_RETURN);
    ASSERT_FALSE(there("Home screen"));
    ASSERT_EQ(cli("set lock.kid on"), "OK");
    pass(200, 20);
    openScreen("home");
    pressKey(PAD_UP);
    EXPECT_FALSE(there("Home screen"));

    // In-place SCR_MAP rebuild on CLI Kid Mode OFF must keep X2 map crosshair
    // (27x27 overlay on map body) and full wheel working after deleteDue().
    ui_task.openMap(true);
    pass(300, 20);
    ASSERT_EQ(screen(), "map");
    ASSERT_EQ(cli("set lock.kid off"), "OK");
    pass(400, 20);
    ASSERT_EQ(screen(), "map");
    {
      bool has_cross = false;
      lv_obj_update_layout(lv_screen_active());
      lv_obj_tree_walk(lv_screen_active(), [](lv_obj_t* o, void* u) -> lv_obj_tree_walk_res_t {
        if (!lv_obj_is_hidden(o) && lv_obj_get_width(o) == 27 && lv_obj_get_height(o) == 27)
          *static_cast<bool*>(u) = true;
        return LV_OBJ_TREE_WALK_NEXT;
      }, &has_cross);
      EXPECT_TRUE(has_cross);
    }
    ASSERT_FALSE(there("closer"));
    pressKey(PAD_OK);
    EXPECT_TRUE(there("closer"));
    pressKey(PAD_RIGHT);
    EXPECT_TRUE(there("Map tools"));
    pressKey(PAD_RETURN);
    EXPECT_FALSE(there("Map tools"));
    EXPECT_FALSE(there("closer"));
  });
}

#else

TEST(LvglKidModeDisabled, CompiledOutCleanly) {
  with("lvgl-kid-disabled", [] {
    EXPECT_FALSE(the_mesh.kidModeActive());
    EXPECT_FALSE(ui_task.kidModeActive());
    EXPECT_TRUE(the_mesh.kidChannelAllowed(0));
    EXPECT_TRUE(the_mesh.kidChannelAllowed(NodePrefs::NO_CHANNEL));
    EXPECT_TRUE(startsWith(cli("opts lock.kid"), "Error, no key"));
    EXPECT_TRUE(startsWith(cli("opts lock.kid.channel"), "Error, no key"));
    EXPECT_EQ(cli("get lock.kid"), "Unknown command");
    EXPECT_EQ(cli("get lock.kid.channel"), "Unknown command");
    EXPECT_EQ(cli("set lock.kid off"), "Unknown command");
    EXPECT_EQ(cli("set lock.kid.channel Public"), "Unknown command");
  });
}

#endif

FIRMWARE_TEST_MAIN_NO_DEVICE()
