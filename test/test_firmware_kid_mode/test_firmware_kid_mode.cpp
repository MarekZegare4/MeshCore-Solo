#include "../firmware/FakeNode.h"

#include "MyMesh.h"
#include "UITask.h"
#include "../../examples/companion_radio/ui-core/BackupFile.h"
#if FEAT_KID_MODE
#include "SimDisplayDriver.h"
#include "../../examples/companion_radio/ui-core/UiCore.h"
#endif

// End-to-end Kid Mode tests on the full ui-new firmware (env:native_firmware
// and env:native_firmware_sanitize).

using namespace fw;

extern MyMesh the_mesh;
extern UITask ui_task;

#if FEAT_KID_MODE
extern DISPLAY_CLASS display;

namespace {

void key(const char* name, int times = 1) {
  while (times--) {
    ASSERT_EQ(cli(std::string("key ") + name), "OK");
    pass(200);
  }
}

std::string screen() { return split(hook("ui"), '|')[0]; }

bool shows(const std::string& text) {
  for (const SimText& t : sim_texts_shown())
    if (t.s.find(text) != std::string::npos) return true;
  return false;
}

bool rowSelected(const std::string& text) {
  for (const SimText& t : sim_texts_shown())
    if (t.s.find(text) != std::string::npos && display.lit(1, t.y + 1)) return true;
  return false;
}

std::string homePages() {
  cli("open home");
  pass(200);
  for (int i = 0; i < 16 && screen() != "home/clock"; i++) key("right");
  std::string all, last;
  for (int i = 0; i < 20; i++) {
    if (screen() != last) all += screen().substr(5) + " ";
    last = screen();
    key("right");
    if (screen() == "home/clock") break;
  }
  return all;
}

void setChannelSlot(uint8_t slot, const char* name, uint8_t secret_byte) {
  Frame f{ 32, slot };
  f.insert(f.end(), name, name + strlen(name));
  f.resize(2 + 32, 0);
  uint8_t sec[16] = {};
  if (secret_byte) memset(sec, secret_byte, sizeof(sec));
  f.insert(f.end(), sec, sec + sizeof(sec));
  ASSERT_EQ(ask(f), Frame{ RESP_OK });
}

void sendRemoteCli(FakeNode& peer, const std::string& cmd) {
  static uint32_t seq = 1;
  std::vector<uint8_t> d(5);
  const uint32_t ts = deviceTime() + (++seq);
  memcpy(d.data(), &ts, 4);
  d[4] = TXT_TYPE_CLI_COMMAND << 2;
  d.insert(d.end(), cmd.begin(), cmd.end());
  peer.payload(PAYLOAD_TYPE_TXT_MSG, d);
}

class KidModeFw : public ::testing::Test {
protected:
  UiCore& core = ui_task.core();
  FakeChannel family{ 1, "#family", 0x42 };
  FakeChannel other{ 2, "#other", 0x77 };
  FakeNode alice{ 901, "Alice" };
  uint16_t _orig_auto_off = 0;
  std::string _orig_off, _orig_bright, _orig_lock, _orig_wake;

  static void drainOfflineQueue() {
    for (int i = 0; i < 32; i++) {
      Frame r = ask({ 10 });   // CMD_SYNC_NEXT_MESSAGE
      if (r.empty() || r[0] == 10) break;   // RESP_CODE_NO_MORE_MESSAGES
    }
  }

  void SetUp() override {
    cli("set lock.kid off");
    cli("set lock.kid.channel none");
    cli("set lock.pin ");
    if (split(hook("ui"), '|')[2] == "1") { ui_task.toggleLock(); pass(150); }
    ASSERT_EQ(cli("screen on"), "OK");
    pass(300);
    _orig_auto_off = ui_task.getNodePrefs()->auto_off_secs;
    _orig_off = get("display.off");
    _orig_bright = get("display.brightness");
    _orig_lock = get("lock");
    _orig_wake = get("display.wake");
    drainOfflineQueue();
    family.setUp();
    other.setUp();
    ASSERT_EQ(alice.add(ADV_CHAT), RESP_OK);
    cli("open home");
    pass(200);
  }

  void TearDown() override {
    ui_task.keyboard().pin_mode = false;
    ui_task.keyboard().pin_kb_mask_enabled = false;
    ui_task.keyboard().prompt = nullptr;
    kidmode::scrub(ui_task.keyboard().buf, sizeof(ui_task.keyboard().buf));
    ui_task.keyboard().len = 0;
    ui_task.keyboard().cursor_pos = 0;
    cli("set lock.kid off");
    cli("set lock.kid.channel none");
    cli("set lock.pin ");
    if (split(hook("ui"), '|')[2] == "1") { ui_task.toggleLock(); pass(150); }
    ui_task.getNodePrefs()->auto_off_secs = _orig_auto_off;
    ui_task.getNodePrefs()->home_pages_mask = 0;
    ui_task.getNodePrefs()->page_order_set = 0;
    ui_task.getNodePrefs()->keyboard_cardkb_compact = 0;
    ui_task.getNodePrefs()->lock_compact = 0;
    if (!_orig_off.empty() && !startsWith(_orig_off, "Unknown") && !startsWith(_orig_off, "Error"))
      cli(std::string("set display.off ") + _orig_off);
    if (!_orig_bright.empty() && !startsWith(_orig_bright, "Unknown") && !startsWith(_orig_bright, "Error"))
      cli(std::string("set display.brightness ") + _orig_bright);
    if (!_orig_lock.empty() && !startsWith(_orig_lock, "Unknown") && !startsWith(_orig_lock, "Error"))
      cli(std::string("set lock ") + _orig_lock);
    if (!_orig_wake.empty() && !startsWith(_orig_wake, "Unknown") && !startsWith(_orig_wake, "Error"))
      cli(std::string("set display.wake ") + _orig_wake);
    core.stopSos();
    core.trail.reset();
    cli("fakegps off");
    cli("set repeater off");
    cli("set gps off");
    cli("set share off");
    cli("set alert off");
    cli("set alert.target none");
    cli("set sos.channels none");
    cli("set bot.ch1.channel none");
    drainOfflineQueue();
    family.remove();
    other.remove();
    alice.remove();
    cli("screen on");
    cli("open home");
    pass(200);
  }

  void enableKid(const char* pin = "4321", const char* ch = "#family") {
    ASSERT_EQ(cli(std::string("set lock.pin ") + pin), "OK");
    ASSERT_EQ(cli(std::string("set lock.kid.channel ") + ch), "OK");
    ASSERT_EQ(cli("set lock.kid on"), "OK");
    pass(200);
    ASSERT_TRUE(the_mesh.kidModeActive());
    ASSERT_TRUE(core.kidModeActive());
  }
};

}  // namespace

TEST_F(KidModeFw, CliValidationPinClearingAndSecretOverwrite) {
  EXPECT_EQ(get("lock.kid"), "off");
  EXPECT_EQ(get("lock.kid.channel"), "none");
  EXPECT_EQ(cli("set lock.kid on"), "Error, set a screen PIN first");

  ASSERT_EQ(cli("set lock.pin 4321"), "OK");
  EXPECT_EQ(cli("set lock.kid on"), "Error, pick a kid channel first");

  EXPECT_TRUE(startsWith(cli("set lock.kid.channel #missing"), "Error, one of: "));
  EXPECT_EQ(cli("set lock.kid.channel #family"), "OK");
  EXPECT_EQ(get("lock.kid.channel"), "#family");
  EXPECT_EQ(cli("set lock.kid bogus"), "Error, one of: on, off");
  EXPECT_EQ(cli("set lock.kid on"), "OK");
  EXPECT_EQ(get("lock.kid"), "on");
  EXPECT_EQ(the_mesh.kidAllowedChannel(), 1u);

  // Overwriting slot 1 with an empty name and identical secret also fails closed.
  setChannelSlot(1, "", 0x42);
  pass(200);
  EXPECT_EQ(the_mesh.kidAllowedChannel(), uint8_t(NodePrefs::NO_CHANNEL));
  EXPECT_EQ(get("lock.kid.channel"), "none");
  EXPECT_TRUE(the_mesh.kidModeActive());

  // Restore family channel, bind a parent pref to slot 1 (bot.ch1.channel),
  // and verify overwriting slot 1's key fails closed WITHOUT wiping parent prefs.
  family.setUp();
  ASSERT_EQ(cli("set bot.ch1.channel #family"), "OK");
  ASSERT_EQ(cli("set lock.kid.channel #family"), "OK");
  setChannelSlot(1, "#hijacked", 0x99);
  pass(200);
  EXPECT_EQ(the_mesh.kidAllowedChannel(), uint8_t(NodePrefs::NO_CHANNEL));
  EXPECT_EQ(get("lock.kid.channel"), "none");
  EXPECT_EQ(get("bot.ch1.channel"), "#hijacked");
  EXPECT_TRUE(the_mesh.kidModeActive());
  ASSERT_EQ(cli("set bot.ch1.channel none"), "OK");

  // Restore family channel and verify clearing lock.pin turns Kid Mode off.
  family.setUp();
  ASSERT_EQ(cli("set lock.kid.channel #family"), "OK");
  EXPECT_EQ(the_mesh.kidAllowedChannel(), 1u);
  ASSERT_EQ(cli("set lock.pin "), "OK");
  EXPECT_FALSE(the_mesh.kidModeActive());
  EXPECT_EQ(get("lock.kid"), "off");
}

TEST_F(KidModeFw, ChannelAndDmIsolationAndUnread) {
  // Non-vacuous contact-book hop-name check: resolves "Alice" when OFF, anonymous "?XX" when ON.
  {
    char hop[32] = "";
    contactctl::hopName(1, alice.key(), 0, hop, sizeof(hop));
    ASSERT_STREQ(hop, "Alice");
  }
  enableKid();
  {
    char hop[32] = "";
    contactctl::hopName(1, alice.key(), 0, hop, sizeof(hop));
    EXPECT_EQ(hop[0], '?');
    EXPECT_STRNE(hop, "Alice");
  }
  const int fam_before = core.history.histCountForChannel(1);
  const int oth_before = core.history.histCountForChannel(2);
  const int dm_before  = core.history.dmHistCount();

  // Allowed channel RX reaches on-device history and unread.
  family.say("Mom", "Dinner at 6");
  pass(300);
  EXPECT_EQ(core.history.histCountForChannel(1), fam_before + 1);
  EXPECT_GT(core.history.chUnread(1), 0);

  // Non-allowed channel RX and DM RX must not leak to on-device history or unread.
  other.say("Bob", "Secret adult chat");
  alice.dm("Private DM");
  pass(300);
  EXPECT_EQ(core.history.histCountForChannel(2), oth_before);
  EXPECT_EQ(core.history.chUnread(2), 0);
  EXPECT_EQ(core.history.dmHistCount(), dm_before);
  EXPECT_EQ(core.dmUnread(alice.key()), 0);
  EXPECT_EQ(core.kidUnreadTotal(), core.history.chUnread(1));
  // Overflow flag with zero remaining unread entries must NOT surface as "0+".
  core.history.restoreChUnread(1, 0, true);
  ASSERT_TRUE(core.history.chUnreadOverflow(1));
  EXPECT_FALSE(ui_task.getAnyChannelUnreadOverflow());
  core.history.setChUnread(1, 0);

  // Queued MessageArrived for the active kid channel right before switching/clearing
  // lock.kid.channel must be purged/dropped rather than alerting after revocation.
  {
    UiEvent& ev = core.events.push(UiEventType::MessageArrived, "Mom");
    ev.kind = UIEventType::channelMessage;
    ev.idx = 1;
  }
  ASSERT_EQ(cli("set lock.kid.channel none"), "OK");
  pass(200);
  EXPECT_FALSE(ui_task.alertShowing());
  ASSERT_EQ(cli("set lock.kid.channel #family"), "OK");
  pass(100);

  // UiEventQueue::purgeKidUnsafe must compact live entries and decrement _count
  // so subsequent pushes into a previously-full ring never evict preserved notices.
  {
    UiEventQueue q;
    q.push(UiEventType::BatteryLow, "Low");
    for (int i = 1; i < UiEventQueue::SIZE; i++) q.push(UiEventType::AdvertHeard);
    q.purgeKidUnsafe(false);
    q.push(UiEventType::SaveFailed);
    UiEvent e1{}, e2{}, e3{};
    ASSERT_TRUE(q.pop(e1));
    EXPECT_EQ(e1.type, UiEventType::BatteryLow);
    ASSERT_TRUE(q.pop(e2));
    EXPECT_EQ(e2.type, UiEventType::SaveFailed);
    EXPECT_FALSE(q.pop(e3));
  }

  // Deleting an unrelated channel (slot 2) while viewing #family must NOT
  // disrupt the active Kid Mode channel session or kick Messages back to Home.
  ASSERT_EQ(cli("open messages"), "OK");
  pass(150);
  ASSERT_NE(cli("ui").find("> messages|"), std::string::npos);
  setChannelSlot(2, "", 0);
  pass(200);
  EXPECT_NE(cli("ui").find("> messages|"), std::string::npos);
  EXPECT_EQ(the_mesh.kidAllowedChannel(), 1u);
  other.setUp();
  pass(100);

  // TX allowed only on allowed family channel; other channel & DM refused.
  family.heard.clear();
  EXPECT_TRUE(core.sendChannelText(1, "On my way"));
  family.listen(800);
  ASSERT_FALSE(family.heard.empty());
  EXPECT_NE(family.heard.back().find("On my way"), std::string::npos);

  other.heard.clear();
  EXPECT_FALSE(core.sendChannelText(2, "Blocked"));
  other.listen(400);
  EXPECT_TRUE(other.heard.empty());

  ContactInfo ci;
  ASSERT_TRUE(the_mesh.lookupContactByPubKey(alice.key(), PUB_KEY_SIZE));
  ci = *the_mesh.lookupContactByPubKey(alice.key(), PUB_KEY_SIZE);
  EXPECT_FALSE(core.sendDirectText(ci, "Blocked DM"));

  // Companion app still receives allowed channel, hidden channel, and DM via
  // CMD_SYNC_NEXT_MESSAGE, while outbound app sends (CMD_SEND_TXT_MSG /
  // CMD_SEND_CHANNEL_TXT_MSG) do NOT pollute on-device MessageHistory.
  int synced = 0;
  bool saw_fam = false, saw_other = false, saw_dm = false;
  for (int i = 0; i < 8; i++) {
    Frame r = ask({ 10 });   // CMD_SYNC_NEXT_MESSAGE
    if (r.empty() || r[0] == 10) break;   // RESP_CODE_NO_MORE_MESSAGES
    synced++;
    std::string s(r.begin(), r.end());
    if (s.find("Dinner at 6") != std::string::npos) saw_fam = true;
    if (s.find("Secret adult chat") != std::string::npos) saw_other = true;
    if (s.find("Private DM") != std::string::npos) saw_dm = true;
  }
  EXPECT_EQ(synced, 3);
  EXPECT_TRUE(saw_fam);
  EXPECT_TRUE(saw_other);
  EXPECT_TRUE(saw_dm);

  const uint32_t ts = deviceTime() + 50;
  Frame app_ch{ 3, 0, 2 };   // CMD_SEND_CHANNEL_TXT_MSG, TXT_TYPE_PLAIN, slot 2 (#other)
  const uint8_t* tp = reinterpret_cast<const uint8_t*>(&ts);
  app_ch.insert(app_ch.end(), tp, tp + 4);
  const char* ch_msg = "App adult post";
  app_ch.insert(app_ch.end(), ch_msg, ch_msg + strlen(ch_msg));
  ASSERT_EQ(ask(app_ch), Frame{ RESP_OK });
  pass(200);
  EXPECT_EQ(core.history.histCountForChannel(2), oth_before);

  Frame app_dm{ 2, 0, 0 };   // CMD_SEND_TXT_MSG, TXT_TYPE_PLAIN, attempt 0
  app_dm.insert(app_dm.end(), tp, tp + 4);
  app_dm.insert(app_dm.end(), alice.key(), alice.key() + 6);
  const char* dm_msg = "App adult DM";
  app_dm.insert(app_dm.end(), dm_msg, dm_msg + strlen(dm_msg));
  Frame dm_resp = ask(app_dm);
  ASSERT_FALSE(dm_resp.empty());
  EXPECT_EQ(dm_resp[0], 6u);   // RESP_CODE_SENT
  pass(200);
  EXPECT_EQ(core.history.dmHistCount(), dm_before);

  // Local CLI `send dm` / `send ch` during Kid Mode also keeps hidden history
  // untouched and does not queue ACK_PENDING DM resends.
  ASSERT_EQ(cli("send ch 2 Local cli adult post"), "OK");
  ASSERT_EQ(cli("send dm " + alice.hex() + " Local cli adult DM"), "OK");
  pass(200);
  EXPECT_EQ(core.history.histCountForChannel(2), oth_before);
  EXPECT_EQ(core.history.dmHistCount(), dm_before);
}

TEST_F(KidModeFw, ActivationTeardownStopsActiveSessions) {
  // Start SOS (targeting non-kid channel #other), repeater, live share, locator,
  // and live track before enabling Kid Mode.
  ASSERT_EQ(cli("set repeater on"), "OK");
  ASSERT_EQ(cli("set share on"), "OK");
  ASSERT_EQ(cli("set alert.target 50.06143,19.93658 Home"), "OK");
  ASSERT_EQ(cli("set alert on"), "OK");
  ASSERT_EQ(cli("set sos.channels #other"), "OK");
  EXPECT_TRUE(the_mesh.repeating());
  int32_t tlat = 0, tlon = 0;
  ASSERT_TRUE(ui_task.activeTargetPos(tlat, tlon));
  core.startSos();
  EXPECT_FALSE(core.sos.idle());
  // Mark real SOS as already sent so stopSos() emits MECP B03 cancel.
  core.sos.markSent(millis(), false, true);
  other.heard.clear();
  core.live_share.track().update(alice.key(), "Alice", 50061430, 19936580, deviceTime(), true);
  ASSERT_GT(core.live_share.track().active(deviceTime()), 0);
  core.until_read.arrived(millis(), false, nullptr, 1);
  // Configure PIN and Kid channel BEFORE seeding the alert and queued event so
  // no intermediate cli() round-trip drains core.events before set lock.kid on.
  ASSERT_EQ(cli("set lock.pin 4321"), "OK");
  ASSERT_EQ(cli("set lock.kid.channel #family"), "OK");
  // Start a ringing countdown timer, raise a non-kid alert, and queue an unsafe DM event.
  core.clock.startTimer(1);
  pass(150);
  ASSERT_TRUE(core.clock.isTimerRinging());
  ui_task.showAlert("Msg: Alice", 5000);
  pass(1100);
  ASSERT_TRUE(shows("Msg: Alice"));
  core.events.push(UiEventType::MessageArrived, "SecretAlice");
  // Seed cached AdminSession login on alice so we verify kidTeardown + admin.clear()
  // drops _ok/_ok_prefix instead of reusing a stale READY session after unlock.
  ContactInfo* admin_ci = the_mesh.lookupContactByPubKey(alice.key(), PUB_KEY_SIZE);
  ASSERT_NE(admin_ci, nullptr);
  core.admin.start(*admin_ci);
  ASSERT_TRUE(core.admin.login("secret"));
  ASSERT_TRUE(core.admin.onLoginResult(admin_ci->id.pub_key, true, PERM_ACL_ADMIN));
  ASSERT_EQ(core.admin.state(), AdminSession::READY);
  the_mesh.forgetRoomPassword(admin_ci->id.pub_key);

  ASSERT_EQ(cli("set lock.kid on"), "OK");

  // MECP B03 SOS-Cancel must still reach non-kid SOS channel #other!
  other.listen(800);
  ASSERT_FALSE(other.heard.empty());
  EXPECT_NE(other.heard.back().find("B03"), std::string::npos) << other.heard.back();

  EXPECT_TRUE(core.sos.idle());
  EXPECT_FALSE(core.clock.isTimerRinging());
  EXPECT_FALSE(ui_task.isRinging());
  EXPECT_FALSE(shows("SecretAlice"));
  EXPECT_FALSE(shows("Msg: Alice"));
  EXPECT_FALSE(the_mesh.repeating());
  EXPECT_FALSE(ui_task.activeTargetPos(tlat, tlon));
  EXPECT_EQ(core.live_share.track().active(deviceTime()), 0);
  EXPECT_FALSE(core.until_read.due(millis() + UntilRead::GAP_MS + 10));

  // Verify disabling Kid Mode preserves parent's persisted prefs & resyncs msgCount().
  ASSERT_EQ(core.msgCount(), 0);
  other.say("Bob", "While kid mode on");
  pass(250);
  ASSERT_EQ(cli("set lock.kid off"), "OK");
  pass(200);
  EXPECT_EQ(get("repeater"), "on");
  EXPECT_EQ(get("share"), "on");
  EXPECT_EQ(get("alert"), "on");
  EXPECT_TRUE(the_mesh.repeating());
  EXPECT_TRUE(ui_task.activeTargetPos(tlat, tlon));
  EXPECT_EQ(core.msgCount(), 1);
  core.admin.start(*admin_ci);
  EXPECT_EQ(core.admin.state(), AdminSession::NEED_PASSWORD);
  core.admin.end();
  // Stale undrained ClockAlert (ring already ended: !clock.isRinging()) must be dropped on setKidMode(true).
  ASSERT_FALSE(core.clock.isRinging());
  core.events.push(UiEventType::ClockAlert, "SOS: Alice");
  core.events.push(UiEventType::ClockRingEnded);
  ASSERT_EQ(core.setKidMode(true), kidmode::ENABLE_OK);
  bool saw_clock_alert = false, saw_ring_ended = false;
  UiEvent ev;
  while (core.events.pop(ev)) {
    if (ev.type == UiEventType::ClockAlert) saw_clock_alert = true;
    if (ev.type == UiEventType::ClockRingEnded) saw_ring_ended = true;
  }
  EXPECT_FALSE(saw_clock_alert);
  EXPECT_TRUE(saw_ring_ended);
  ASSERT_EQ(core.setKidMode(false), kidmode::ENABLE_OK);
  ASSERT_EQ(cli("set share off"), "OK");
  ASSERT_EQ(cli("set alert off"), "OK");
  ASSERT_EQ(cli("set sos.channels none"), "OK");
}

TEST_F(KidModeFw, UiNewAllowedReadOnlyAndBlockedScreens) {
  enableKid();

  // Home page intersection: only Clock, Messages ("quick"), Map, Status, Tools, Settings.
  const std::string pages = homePages();
  EXPECT_NE(pages.find("clock"), std::string::npos) << pages;
  EXPECT_NE(pages.find("quick"), std::string::npos) << pages;
  EXPECT_NE(pages.find("settings"), std::string::npos) << pages;
  EXPECT_EQ(pages.find("favourites"), std::string::npos) << pages;
  EXPECT_EQ(pages.find("bluetooth"), std::string::npos) << pages;
  EXPECT_EQ(pages.find("advert"), std::string::npos) << pages;
  EXPECT_EQ(pages.find("shutdown"), std::string::npos) << pages;

  // Direct jump to allowed channel in Messages; Back returns to Home.
  ASSERT_EQ(cli("open messages"), "OK");
  pass(200);
  EXPECT_EQ(screen(), "messages");
  EXPECT_TRUE(shows("#family"));
  key("cancel");
  EXPECT_TRUE(startsWith(screen(), "home/")) << screen();

  // Clearing kid channel while Kid Mode is active shows "Kid mode: no channel".
  ASSERT_EQ(cli("set lock.kid.channel none"), "OK");
  ASSERT_EQ(cli("open messages"), "OK");
  pass(200);
  EXPECT_TRUE(shows("Kid mode: no channel"));
  key("cancel");
  EXPECT_TRUE(startsWith(screen(), "home/")) << screen();
  ASSERT_EQ(cli("set lock.kid.channel #family"), "OK");

  // Blocked screens (including Flashlight, SOS, Nearby, Bot, Repeater, Admin).
  for (const char* blocked : { "flashlight", "nearby", "bot", "repeater", "sos",
                               "live-share", "locator", "ringtone", "auto-advert", "battery" }) {
    cli(std::string("open ") + blocked);
    pass(200);
    EXPECT_TRUE(startsWith(screen(), "home/")) << blocked << " opened " << screen();
  }
  ui_task.gotoFlashlight();
  pass(150);
  EXPECT_TRUE(startsWith(screen(), "home/"));

  // Allowed read-only screens open: trail/map, status, clock, compass, settings.
  for (const char* allowed : { "trail", "status", "clock", "compass", "settings" }) {
    ASSERT_EQ(cli(std::string("open ") + allowed), "OK") << allowed;
    pass(200);
    EXPECT_NE(screen(), "home/clock") << allowed << " failed to open";
    cli("open home");
    pass(150);
  }

  // Live `set pages` hiding Tools while on Compass must evict curr back to Home.
  ASSERT_EQ(cli("open compass"), "OK");
  pass(200);
  ASSERT_EQ(screen(), "compass");
  ASSERT_TRUE(startsWith(cli("set pages Clock, Messages"), "OK"));
  pass(200);
  EXPECT_TRUE(startsWith(screen(), "home/")) << screen();
  ui_task.getNodePrefs()->home_pages_mask = 0;
  ui_task.getNodePrefs()->page_order_set = 0;
  the_mesh.savePrefs();

  // Live `set pages` hiding Tools while keeping Map must not trap TrailScreen's Back button.
  ui_task.gotoToolsScreen();
  pass(150);
  ui_task.gotoTrailScreen();
  pass(150);
  ASSERT_EQ(screen(), "trail");
  ASSERT_TRUE(startsWith(cli("set pages Clock, Map, Messages, Settings"), "OK"));
  pass(150);
  ASSERT_EQ(screen(), "trail");
  key("cancel");
  EXPECT_TRUE(startsWith(screen(), "home/")) << screen();
  ui_task.getNodePrefs()->home_pages_mask = 0;
  ui_task.getNodePrefs()->page_order_set = 0;
  the_mesh.savePrefs();

  // Settings read-only (non-vacuous): prove OFF mutates Display settings (`display.off`),
  // then verify ON leaves every Display row unchanged under the exact same key sequence.
  ASSERT_EQ(cli("set lock.kid off"), "OK");
  ASSERT_EQ(cli("set display.off 30 s"), "OK");
  pass(150);
  const std::string off_before = get("display.off");
  const std::string wake_before = get("display.wake");
  const std::string alert_before = get("display.alert");
  const std::string lock_before = get("lock");
  ASSERT_EQ(cli("open settings"), "OK");
  pass(200);
  key("enter");   // expand Display
  key("down");    // row 1 (Brightness if present, else Screen off after)
  key("right");
  key("down");    // row 2 (Screen off after)
  key("right");
  key("cancel");  // save prefs on leave
  EXPECT_NE(get("display.off"), off_before);   // non-vacuous precondition proof!
  // Restore & re-enable Kid Mode (row 2 may be display.wake on boards without Brightness).
  ASSERT_EQ(cli(std::string("set display.off ") + off_before), "OK");
  ASSERT_EQ(cli(std::string("set display.wake ") + wake_before), "OK");
  ASSERT_EQ(cli("set lock.kid on"), "OK");
  pass(200);
  ASSERT_EQ(cli("open settings"), "OK");
  pass(200);
  key("enter");   // expand Display
  for (int i = 0; i < 6; i++) {
    key("down");
    key("right");
  }
  key("cancel");
  EXPECT_EQ(get("display.off"), off_before);
  EXPECT_EQ(get("display.wake"), wake_before);
  EXPECT_EQ(get("display.alert"), alert_before);
  EXPECT_EQ(get("lock"), lock_before);

  // Pocket lock wakes WITHOUT parent PIN while Kid Mode is active, and enabling
  // Kid Mode while already pocket-locked keeps HomeScreen on the lock page.
  ASSERT_EQ(cli("set lock.kid off"), "OK");
  pass(150);
  // Regression for HomeScreen::_prev_page clobber: lock on a blocked page (Advert),
  // unlock (leaving _prev_page == ADVERT), then enable Kid Mode via CLI and send
  // Enter immediately. Must land on home/clock and NOT transmit a LoRa advert!
  cli("open home");
  pass(150);
  for (int i = 0; i < 16 && screen() != "home/advert"; i++) key("right");
  ASSERT_EQ(screen(), "home/advert");
  ui_task.lockScreen();
  pass(150);
  ASSERT_EQ(screen(), "home/lock");
  ASSERT_EQ(cli("set lock.pin "), "OK");
  ui_task.toggleLock();
  pass(150);
  ASSERT_EQ(screen(), "home/advert");
  ASSERT_EQ(cli("set lock.pin 4321"), "OK");
  sent();
  ASSERT_EQ(cli("set lock.kid on"), "OK");
  ASSERT_EQ(cli("key enter"), "OK");
  pass(250);
  EXPECT_EQ(screen(), "home/clock");
  EXPECT_TRUE(sent().empty());

  ASSERT_EQ(cli("set lock.kid off"), "OK");
  pass(150);
  ui_task.lockScreen();
  pass(150);
  ASSERT_EQ(screen(), "home/lock");
  ASSERT_EQ(cli("set lock.kid on"), "OK");
  pass(150);
  EXPECT_EQ(screen(), "home/lock");
  EXPECT_EQ(split(hook("ui"), '|')[2], "1");
  ui_task.toggleLock();
  pass(150);
  EXPECT_EQ(split(hook("ui"), '|')[2], "0");
  EXPECT_TRUE(the_mesh.kidModeActive());

  // Idle timeout cancels _unlock_for_kid and restores a clean keyboard even when auto_off_secs == 0 ("Never").
  const uint16_t saved_aoff = ui_task.getNodePrefs()->auto_off_secs;
  ui_task.getNodePrefs()->auto_off_secs = 0;
  ui_task.beginKidUnlock();
  pass(150);
  ASSERT_TRUE(ui_task.keyboard().pin_mode);
  ui_task.keyboard().beginPin("43", KeyboardWidget::PIN_MAX_LEN, true, "PIN");
  pass(16000, 1000);
  EXPECT_FALSE(ui_task.keyboard().pin_mode);
  EXPECT_EQ(ui_task.keyboard().buf[0], '\0');
  EXPECT_EQ(ui_task.keyboard().buf[1], '\0');
  ui_task.getNodePrefs()->auto_off_secs = saved_aoff;

  // CLI unlock while Kid Mode PIN prompt is open cancels the prompt and restores a clean keyboard.
  ui_task.beginKidUnlock();
  pass(150);
  ASSERT_TRUE(ui_task.keyboard().pin_mode);
  ui_task.keyboard().beginPin("99", KeyboardWidget::PIN_MAX_LEN, true, "PIN");
  ASSERT_EQ(cli("set lock.kid off"), "OK");
  pass(150);
  EXPECT_FALSE(ui_task.keyboard().pin_mode);
  EXPECT_EQ(ui_task.keyboard().buf[0], '\0');
  EXPECT_EQ(ui_task.keyboard().buf[1], '\0');

  // CLI `set lock.kid off` while display is asleep with auto_lock=0 must arm Screen PIN lock.
  ASSERT_EQ(cli("set lock off"), "OK");
  ASSERT_EQ(cli("set lock.kid on"), "OK");
  pass(150);
  ASSERT_EQ(cli("screen off"), "OK");
  pass(150);
  ASSERT_EQ(split(hook("ui"), '|')[2], "0");
  ASSERT_EQ(cli("set lock.kid off"), "OK");
  pass(150);
  EXPECT_EQ(split(hook("ui"), '|')[2], "1");
  ASSERT_EQ(cli("screen on"), "OK");
  pass(150);
  EXPECT_EQ(screen(), "home/lock");
  // Clean unlock and restore lock pref for subsequent tests (including --gtest_shuffle).
  ASSERT_EQ(cli("set lock.pin "), "OK");
  ui_task.toggleLock();
  pass(150);
  ASSERT_EQ(split(hook("ui"), '|')[2], "0");
  ASSERT_EQ(cli(std::string("set lock ") + lock_before), "OK");

  // Locking during Settings > Display > Screen PIN setup must cancel _edit_lock_pass
  // and scrub both _kb.buf and _lock_pass_first (parity with ui-lvgl pinSleepReset).
  ASSERT_EQ(cli("open settings"), "OK");
  pass(200);
  key("enter");   // expand Display
  for (int i = 0; i < 16 && !rowSelected("Screen PIN"); i++) key("down");
  ASSERT_TRUE(rowSelected("Screen PIN"));
  key("enter");   // open Screen PIN setup
  ASSERT_TRUE(ui_task.keyboard().pin_mode);
  ui_task.keyboard().beginPin("5678", KeyboardWidget::PIN_MAX_LEN, true, "PIN");
  ASSERT_EQ(cli("type"), "OK");   // advance to "Again" with _lock_pass_first == "5678"
  pass(150);
  ASSERT_TRUE(shows("Again"));
  ASSERT_EQ(ui_task.keyboard().buf[0], '\0');
  ASSERT_FALSE(ui_task.pinBuffersClean());   // _lock_pass_first holds "5678"
  ui_task.keyboard().beginPin("56", KeyboardWidget::PIN_MAX_LEN, true, "Again");
  ASSERT_EQ(ui_task.keyboard().buf[0], '5');
  ASSERT_EQ(ui_task.keyboard().buf[1], '6');
  ui_task.toggleLock();
  pass(150);
  EXPECT_FALSE(ui_task.keyboard().pin_mode);
  EXPECT_TRUE(ui_task.pinBuffersClean());
  ui_task.toggleLock();
  pass(150);
  EXPECT_FALSE(ui_task.keyboard().pin_mode);
  EXPECT_FALSE(shows("Again"));

  // Non-Cancel screen switch out of Settings (Simpson shortcuts / languagePackChanged)
  // and re-entering Settings via onShow() must cancel _edit_lock_pass and scrub both PIN buffers.
  key("enter");   // cursor is still on Screen PIN
  ASSERT_TRUE(ui_task.keyboard().pin_mode);
  ui_task.keyboard().beginPin("5678", KeyboardWidget::PIN_MAX_LEN, true, "PIN");
  ASSERT_EQ(cli("type"), "OK");
  pass(150);
  ASSERT_TRUE(shows("Again"));
  ASSERT_FALSE(ui_task.pinBuffersClean());
  ASSERT_EQ(cli("open settings"), "OK");
  pass(150);
  EXPECT_FALSE(ui_task.keyboard().pin_mode);
  EXPECT_EQ(ui_task.keyboard().len, 0);
  EXPECT_TRUE(ui_task.pinBuffersClean());

  key("enter");   // expand Display
  for (int i = 0; i < 16 && !rowSelected("Screen PIN"); i++) key("down");
  ASSERT_TRUE(rowSelected("Screen PIN"));
  key("enter");
  ASSERT_TRUE(ui_task.keyboard().pin_mode);
  ui_task.keyboard().beginPin("5678", KeyboardWidget::PIN_MAX_LEN, true, "PIN");
  ASSERT_EQ(cli("type"), "OK");
  pass(150);
  ASSERT_TRUE(shows("Again"));
  ASSERT_FALSE(ui_task.pinBuffersClean());
  ASSERT_EQ(cli("open home"), "OK");
  pass(150);
  EXPECT_FALSE(ui_task.keyboard().pin_mode);
  EXPECT_TRUE(ui_task.pinBuffersClean());
}

TEST_F(KidModeFw, PinUnlockAndFiveTryLockout) {
  enableKid("4321", "#family");

  ui_task.beginKidUnlock();
  pass(150);
  KeyboardWidget& kb = ui_task.keyboard();
  ASSERT_TRUE(kb.pin_mode);

  // 5 wrong attempts trigger 30 s lockout.
  for (int i = 0; i < 5; i++) {
    kb.beginPin("1111", KeyboardWidget::PIN_MAX_LEN, false, "Kid mode PIN");
    ASSERT_EQ(cli("type"), "OK");
    pass(150);
    EXPECT_TRUE(the_mesh.kidModeActive());
  }

  // Even correct PIN is rejected during 30 s lockout and immediately scrubbed from _kb.buf.
  ui_task.beginKidUnlock();
  pass(150);
  kb.beginPin("4321", KeyboardWidget::PIN_MAX_LEN, false, "Kid mode PIN");
  ASSERT_EQ(cli("type"), "OK");
  pass(150);
  EXPECT_TRUE(the_mesh.kidModeActive());
  EXPECT_EQ(kb.len, 0);
  for (int i = 0; i < 4; i++) EXPECT_EQ(kb.buf[i], '\0');

  // After 31 s lockout expires, correct PIN unlocks Kid Mode.
  pass(31000, 1000);
  ASSERT_EQ(cli("screen on"), "OK");
  if (split(hook("ui"), '|')[2] == "1") { ui_task.toggleLock(); pass(150); }
  ui_task.beginKidUnlock();
  pass(150);
  kb.beginPin("4321", KeyboardWidget::PIN_MAX_LEN, false, "Kid mode PIN");
  ASSERT_EQ(cli("type"), "OK");
  pass(150);
  EXPECT_FALSE(the_mesh.kidModeActive());
  EXPECT_EQ(get("lock.kid"), "off");

  // CardKB Compact mode: Tab and arrows must be no-ops on PIN prompts (no
  // placeholder popup, no split-brain highlight motion) and plain Enter (0x0d)
  // must submit the typed PIN instead of appending digit '1'.
  ASSERT_EQ(cli("set lock.kid on"), "OK");
  pass(150);
  ui_task.getNodePrefs()->keyboard_cardkb_compact = 1;
  ui_task.beginKidUnlock();
  pass(150);
  ASSERT_TRUE(kb.pin_mode);
  ASSERT_EQ(cli("cardkb 3433"), "OK");
  pass(150);
  ASSERT_EQ(kb.cursor_pos, 2);
  ASSERT_EQ(cli("cardkb 09b4b5"), "OK");
  pass(150);
  EXPECT_EQ(kb.cursor_pos, 2);
  EXPECT_EQ(kb.row, 0);
  EXPECT_EQ(kb.col, 0);
  ASSERT_EQ(cli("cardkb 32310d"), "OK");
  pass(250);
  ui_task.getNodePrefs()->keyboard_cardkb_compact = 0;
  EXPECT_FALSE(the_mesh.kidModeActive());
  EXPECT_EQ(get("lock.kid"), "off");
}

TEST_F(KidModeFw, ParentTelemetryAndRemoteCliBlockLockKeysOnly) {
  FakeNode parent(902, "Parent");
  parent.answer = false;
  ASSERT_EQ(parent.add(ADV_CHAT), RESP_OK);
  // Grant parent telemetry + remote CLI (0x10) permissions.
  ContactInfo* c = the_mesh.lookupContactByPubKey(parent.key(), PUB_KEY_SIZE);
  ASSERT_NE(c, nullptr);
  c->flags |= 0x10 | 0x02;
  const std::string telem_before = get("telemetry.base");
  ASSERT_EQ(cli("set telemetry.base Allowed"), "OK");

  enableKid();

  // Authorized parent telemetry request still succeeds during Kid Mode.
  parent.responses.clear();
  sent();
  parent.request({ REQ_TYPE_GET_TELEMETRY_DATA });
  parent.serve(1200);
  EXPECT_FALSE(parent.responses.empty());

  // Remote CLI: normal read works during Kid Mode.
  parent.commands.clear();
  sent();
  sendRemoteCli(parent, "get name");
  parent.serve(1200);
  ASSERT_FALSE(parent.commands.empty());
  EXPECT_TRUE(startsWith(parent.commands.back(), "> ")) << parent.commands.back();

  // Remote CLI: lock.pin, lock.kid, lock.kid.channel and UI input commands are always refused.
  for (const char* cmd : { "get lock.kid", "set lock.kid off", "opts lock.kid",
                           "get lock.kid.channel", "set lock.kid.channel none",
                           "set lock.pin ", "input", "key enter", "btn click" }) {
    parent.commands.clear();
    sent();
    sendRemoteCli(parent, cmd);
    parent.serve(1200);
    ASSERT_FALSE(parent.commands.empty()) << cmd;
    EXPECT_EQ(parent.commands.back(), "Error, only over USB or Bluetooth") << cmd;
  }
  EXPECT_TRUE(the_mesh.kidModeActive());
  parent.remove();
  ASSERT_EQ(cli(std::string("set telemetry.base ") + telem_before), "OK");
}

TEST_F(KidModeFw, FirmwareBackupOmitsKidModeAndSkipsChannelWhileActive) {
  enableKid();
  bkfile::Buf inner;
  jsonw::Writer w(bkfile::Buf::put, &inner);
  bkfile::Report rep;
  ASSERT_TRUE(the_mesh.backupWrite(w, false, rep));
  const std::string json(inner.p, inner.n);
  EXPECT_EQ(json.find("\"lock.kid\""), std::string::npos);
  EXPECT_NE(json.find("\"lock.kid.channel\":\"#family\""), std::string::npos);

  // Restoring a backup with lock.kid.channel="#other" while Kid Mode is active
  // must skip lock.kid.channel and leave #family intact.
  std::string patched = json;
  const size_t pos = patched.find("\"lock.kid.channel\":\"#family\"");
  ASSERT_NE(pos, std::string::npos);
  patched.replace(pos, strlen("\"lock.kid.channel\":\"#family\""), "\"lock.kid.channel\":\"#other\"");

  bkfile::Report rrep;
  the_mesh.backupRestore(jsonr::parse(&patched[0], patched.size()), bkfile::partBit(bkfile::P_SETTINGS), rrep);
  EXPECT_EQ(get("lock.kid.channel"), "#family");
  EXPECT_TRUE(the_mesh.kidModeActive());

  // Turning Kid Mode off allows restore to update lock.kid.channel, while an
  // explicitly injected "lock.kid":"on" entry is still skipped cleanly (bad == 0).
  std::string with_kid = patched;
  const size_t kpos = with_kid.find("\"lock.kid.channel\":\"#other\"");
  ASSERT_NE(kpos, std::string::npos);
  with_kid.replace(kpos, strlen("\"lock.kid.channel\":\"#other\""),
                   "\"lock.kid\":\"on\",\"lock.kid.channel\":\"#other\"");
  ASSERT_EQ(cli("set lock.kid off"), "OK");
  bkfile::Report rrep2;
  the_mesh.backupRestore(jsonr::parse(&with_kid[0], with_kid.size()), bkfile::partBit(bkfile::P_SETTINGS), rrep2);
  EXPECT_EQ(rrep2.bad, 0);
  EXPECT_EQ(get("lock.kid.channel"), "#other");
  EXPECT_FALSE(the_mesh.kidModeActive());
}

TEST_F(KidModeFw, ChannelSecretOverwriteClearsPriorHistory) {
  // Slot 1 initially holds #family (secret 0x42). Populate it with adult-only
  // messages, unread count, and a per-channel pref.
  family.say("Bob", "Secret adult chat");
  pass(250);
  ASSERT_GE(core.addOwnChannelMsg(1, "privateword"), 0);
  ui_task.getNodePrefs()->ch_fav_bitmask |= (1ULL << 1);
  ASSERT_EQ(core.history.histCountForChannel(1), 2);
  ASSERT_EQ(core.history.chUnread(1), 1);

  // Pure rename (same secret 0x42) must preserve history, unread, and prefs.
  setChannelSlot(1, "#family2", 0x42);
  pass(150);
  EXPECT_EQ(core.history.histCountForChannel(1), 2);
  EXPECT_EQ(core.history.chUnread(1), 1);
  EXPECT_NE(ui_task.getNodePrefs()->ch_fav_bitmask & (1ULL << 1), 0ULL);

  // Overwriting slot 1 in-place with a DIFFERENT non-zero secret (0x99) must
  // wipe prior RAM history and unread count so assigning slot 1 as the Kid
  // channel never leaks prior channel messages, while keeping parent channel prefs intact.
  setChannelSlot(1, "#kids", 0x99);
  pass(150);
  EXPECT_EQ(core.history.histCountForChannel(1), 0);
  EXPECT_EQ(core.history.chUnread(1), 0);
  EXPECT_NE(ui_task.getNodePrefs()->ch_fav_bitmask & (1ULL << 1), 0ULL);
  ui_task.getNodePrefs()->ch_fav_bitmask &= ~(1ULL << 1);

  ASSERT_EQ(cli("set lock.pin 4321"), "OK");
  ASSERT_EQ(cli("set lock.kid.channel #kids"), "OK");
  ASSERT_EQ(cli("set lock.kid on"), "OK");
  ASSERT_EQ(cli("open messages"), "OK");
  pass(250);
  EXPECT_TRUE(shows("#kids"));
  EXPECT_FALSE(shows("Secret adult chat"));
  EXPECT_FALSE(shows("privateword"));
  EXPECT_EQ(core.kidUnreadTotal(), 0);

  // Overwriting the active Kid channel slot with a new secret (0xaa) while Kid
  // Mode is ON must wipe its RAM messages, clear lock.kid.channel, and evict UI.
  ASSERT_GE(core.addOwnChannelMsg(1, "kidpost"), 0);
  ASSERT_EQ(core.history.histCountForChannel(1), 1);
  setChannelSlot(1, "#rotated", 0xaa);
  pass(200);
  EXPECT_EQ(core.history.histCountForChannel(1), 0);
  EXPECT_EQ(get("lock.kid.channel"), "none");
  EXPECT_TRUE(startsWith(screen(), "home/")) << screen();
}

TEST_F(KidModeFw, EinkWakesToOverwriteSensitiveGlass) {
  other.say("Bob", "Secret glass msg");
  pass(250);
  ASSERT_EQ(cli("chat 2"), "OK");
  pass(250);
  ASSERT_TRUE(shows("Secret glass msg"));
  ASSERT_EQ(cli("set lock.pin 4321"), "OK");
  ASSERT_EQ(cli("set lock.kid.channel #family"), "OK");

  if (!display.isEink()) {
    // Non-e-ink (OLED): enabling Kid Mode while off keeps panel off.
    ASSERT_EQ(cli("screen off"), "OK");
    pass(150);
    ASSERT_FALSE(display.isOn());
    ASSERT_EQ(cli("set lock.kid on"), "OK");
    pass(250);
    EXPECT_FALSE(display.isOn());
    EXPECT_TRUE(shows("Secret glass msg"));
    return;
  }

  // Bistable e-ink, unlocked & off: enabling Kid Mode wakes panel to overwrite glass.
  ASSERT_EQ(cli("screen off"), "OK");
  pass(150);
  ASSERT_FALSE(display.isOn());
  ASSERT_EQ(cli("set lock.kid on"), "OK");
  pass(250);
  EXPECT_TRUE(display.isOn());
  EXPECT_FALSE(shows("Secret glass msg"));

  // Locked & off with unread hidden DM on glass: wakes, overwrites lock frame, then sleeps.
  ASSERT_EQ(cli("set lock.kid off"), "OK");
  pass(150);
  const uint8_t orig_lock_compact = ui_task.getNodePrefs()->lock_compact;
  ui_task.getNodePrefs()->lock_compact = 1;
  alice.dm("Private locked DM");
  pass(250);
  ui_task.toggleLock();
  pass(250);
  ASSERT_TRUE(shows("1 new") || shows("Msgs"));
  ASSERT_EQ(cli("screen off"), "OK");
  pass(150);
  ASSERT_EQ(cli("set lock.kid on"), "OK");
  pass(250);
  EXPECT_FALSE(shows("1 new"));
  EXPECT_FALSE(shows("Msgs"));
  pass(2500, 250);
  EXPECT_FALSE(display.isOn());

  // Already-awake locked e-ink with a ringing alarm (60 s wake window): enabling
  // Kid Mode must NOT shorten _lock_wake_until to 2 s.
  ASSERT_EQ(cli("set lock.kid off"), "OK");
  ui_task.wakeForAlarm();
  pass(150);
  ASSERT_TRUE(display.isOn());
  ASSERT_EQ(cli("set lock.kid on"), "OK");
  pass(3000, 250);
  EXPECT_TRUE(display.isOn());
  ui_task.getNodePrefs()->lock_compact = orig_lock_compact;

  // `set pages` evicting Compass while off wakes to overwrite glass; keeping Messages does not wipe unread.
  ASSERT_EQ(cli("screen on"), "OK");
  ui_task.toggleLock();
  pass(150);
  ASSERT_EQ(cli("open compass"), "OK");
  pass(250);
  ASSERT_TRUE(shows("Compass"));
  ASSERT_EQ(cli("screen off"), "OK");
  pass(150);
  ASSERT_TRUE(startsWith(cli("set pages Clock, Messages"), "OK"));
  pass(250);
  EXPECT_TRUE(startsWith(screen(), "home/")) << screen();
  EXPECT_FALSE(shows("Compass"));

  ASSERT_EQ(cli("set display.wake off"), "OK");
  ASSERT_EQ(cli("open messages"), "OK");
  pass(200);
  ASSERT_EQ(core.history.chUnread(1), 0);
  ASSERT_EQ(cli("screen off"), "OK");
  pass(150);
  family.say("Mom", "Unread while asleep");
  pass(250);
  ASSERT_FALSE(display.isOn());
  ASSERT_GT(core.history.chUnread(1), 0);
  ASSERT_TRUE(startsWith(cli("set pages Clock, Messages, Settings"), "OK"));
  pass(250);
  EXPECT_FALSE(display.isOn());
  EXPECT_GT(core.history.chUnread(1), 0);
}

TEST_F(KidModeFw, RecordedTrailHiddenInKidModeAndPreservedOnUnlock) {
  // Seed a recorded parent trail (zig-zagging so Reumann-Witkam keeps vertices).
  TrailStore& tr = core.trail.store();
  const uint32_t t0 = deviceTime();
  for (int i = 0; i < 5; i++) {
    ASSERT_TRUE(tr.addPoint(50061430 + i * 1000, 19936580 + (i % 2) * 1000 + i * 500, t0 + (uint32_t)i * 60, 1, (int16_t)(210 + i * 5)));
  }
  tr.settle();
  const int npts = tr.count();
  ASSERT_GE(npts, 4);

  // Non-vacuous OFF preconditions: Tools > Trail opens Trail summary, cycling
  // reaches Trail list, and Home Map page displays the recorded trail distance.
  ASSERT_EQ(cli("open trail"), "OK");
  pass(200);
  ASSERT_TRUE(shows("Trail summary"));
  key("left");
  ASSERT_TRUE(shows("Trail list"));
  cli("open home");
  pass(150);
  for (int i = 0; i < 16 && screen() != "home/map"; i++) key("right");
  ASSERT_EQ(screen(), "home/map");
  ASSERT_FALSE(shows("No trail"));

  // Enabling Kid Mode hides the parent's trail on Home Map and locks Tools > Trail
  // to V_MAP without erasing the unsaved TrailStore points.
  enableKid();
  EXPECT_EQ(tr.count(), npts);
  ASSERT_EQ(cli("open trail"), "OK");
  pass(200);
  EXPECT_TRUE(shows("Trail map"));
  EXPECT_FALSE(shows("Trail summary"));
  EXPECT_TRUE(shows("No GPS / no trail"));
  key("right");
  EXPECT_TRUE(shows("Trail map"));
  EXPECT_FALSE(shows("Trail height"));
  key("left");
  EXPECT_TRUE(shows("Trail map"));
  EXPECT_FALSE(shows("Trail summary"));
  EXPECT_FALSE(shows("Trail list"));

  // Map zoom in Kid Mode: Enter zooms in (also enabling 1-button Long=zoom in),
  // and Down zooms out.
  ASSERT_EQ(cli("fakegps 50.06143,19.93658"), "OK");
  ASSERT_EQ(cli("open trail"), "OK");
  pass(250);
  auto gridScale = []() {
    static const char* const SCALES[] = { "5m", "10m", "20m", "50m", "100m", "200m", "500m", "1km" };
    for (int i = 0; i < (int)(sizeof(SCALES) / sizeof(SCALES[0])); i++)
      if (shows(SCALES[i])) return i;
    return -1;
  };
  const int scale0 = gridScale();
  ASSERT_GT(scale0, 0);
  key("enter");
  const int scale1 = gridScale();
  ASSERT_GE(scale1, 0);
  EXPECT_LT(scale1, scale0);
  key("down");
  EXPECT_EQ(gridScale(), scale0);
  ASSERT_EQ(cli("fakegps off"), "OK");

  cli("open home");
  pass(150);
  for (int i = 0; i < 16 && screen() != "home/map"; i++) key("right");
  ASSERT_EQ(screen(), "home/map");
  EXPECT_TRUE(shows("No trail"));

  // Disabling Kid Mode restores the preserved parent trail and all 4 views.
  ASSERT_EQ(cli("set lock.kid off"), "OK");
  pass(200);
  EXPECT_EQ(tr.count(), npts);
  ASSERT_EQ(cli("open trail"), "OK");
  pass(200);
  EXPECT_TRUE(shows("Trail summary"));
}

#else

TEST(KidModeFwDisabled, CompiledOutCleanly) {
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

  // Downgrade backup restore from default (FEAT_KID_MODE=1) firmware skips
  // both lock.kid and lock.kid.channel cleanly with zero errors.
  std::string downgrade = R"({"format":"meshcore-solo-config","version":2,"settings":{"lock.kid":"on","lock.kid.channel":"#family"}})";
  bkfile::Report rrep;
  the_mesh.backupRestore(jsonr::parse(&downgrade[0], downgrade.size()), bkfile::partBit(bkfile::P_SETTINGS), rrep);
  EXPECT_EQ(rrep.bad, 0);
}

#endif

FIRMWARE_TEST_MAIN()
