#include "../firmware/Harness.h"

#include "MyMesh.h"
#include "ui-core/ScreenLock.h"

// The screen lock's PIN (ui-core/ScreenLock.h): what guards the identity key,
// and the pause after wrong tries.

using namespace fw;

static const Frame BAD_STATE{ RESP_ERR, 4 };
static Frame exportKey(const std::string& pin) {
  Frame f{ 23 };   // CMD_EXPORT_PRIVATE_KEY
  f.insert(f.end(), pin.begin(), pin.end());
  return ask(f);
}
static Frame importKey(Frame key, const std::string& pin) {
  key[0] = 24;     // CMD_IMPORT_PRIVATE_KEY
  key.insert(key.end(), pin.begin(), pin.end());
  return ask(key);
}

TEST(Lock, FiveWrongPinsPauseTheKeysBackup) {
  const Frame key = exportKey("");
  ASSERT_EQ(key.size(), 65u);
  ASSERT_EQ(cli("set lock.pin 4321"), "OK");

  // Four misses, then the right one: counted from nothing again.
  for (int i = 0; i < 4; i++) EXPECT_EQ(exportKey("1111"), BAD_STATE);
  EXPECT_EQ(exportKey("4321"), key);
  for (int i = 0; i < 4; i++) EXPECT_EQ(exportKey("1111"), BAD_STATE);
  EXPECT_EQ(exportKey("4321"), key);

  // No PIN at all is no guess.
  for (int i = 0; i < 10; i++) EXPECT_EQ(exportKey(""), BAD_STATE);
  EXPECT_EQ(exportKey("4321"), key);

  // The fifth starts 30 s in which the right one is refused as well, the
  // import with it (one count for both).
  for (int i = 0; i < 5; i++) EXPECT_EQ(exportKey("1111"), BAD_STATE);
  EXPECT_EQ(exportKey("4321"), BAD_STATE);
  EXPECT_EQ(importKey(key, "4321"), BAD_STATE);
  pass(28000, 1000);
  EXPECT_EQ(exportKey("4321"), BAD_STATE);
  pass(3000, 1000);
  EXPECT_EQ(exportKey("4321"), key);
  EXPECT_EQ(importKey(key, "4321"), Frame{ RESP_OK });

  for (const char* near : { "432", "43210", "4321 ", "04321" }) EXPECT_EQ(exportKey(near), BAD_STATE) << near;
  EXPECT_EQ(cli("set lock.pin "), "OK");
  EXPECT_EQ(exportKey(""), key);
}

TEST(Lock, TriesAreCounted) {
  screenlock::Attempts a;
  EXPECT_FALSE(a.blocked());
  EXPECT_EQ(a.secondsLeft(), 0u);
  EXPECT_EQ(a.left(), screenlock::TRIES);
  for (int i = 1; i < screenlock::TRIES; i++) {
    EXPECT_FALSE(a.miss());
    EXPECT_EQ(a.left(), screenlock::TRIES - i);
    EXPECT_FALSE(a.blocked());
  }
  EXPECT_TRUE(a.miss());
  EXPECT_TRUE(a.blocked());
  EXPECT_NEAR(a.secondsLeft(), 30, 1);
  sim_skip_ms(20000);
  EXPECT_TRUE(a.blocked());
  EXPECT_NEAR(a.secondsLeft(), 10, 1);
  sim_skip_ms(10100);
  EXPECT_EQ(a.secondsLeft(), 0u);
  EXPECT_FALSE(a.blocked());
  EXPECT_EQ(a.left(), screenlock::TRIES) << "all of them again";
}

TEST(Lock, ThePinIsNotKept) {
  std::unique_ptr<NodePrefs> p(new NodePrefs()), q(new NodePrefs());
  EXPECT_FALSE(screenlock::isSet(*p));
  screenlock::set(*p, "4321", the_mesh.getRNG());
  screenlock::set(*q, "4321", the_mesh.getRNG());
  EXPECT_TRUE(screenlock::isSet(*p));
  EXPECT_TRUE(screenlock::check(*p, "4321"));
  EXPECT_FALSE(screenlock::check(*p, "4322"));
  EXPECT_FALSE(screenlock::check(*p, ""));
  EXPECT_FALSE(screenlock::check(*p, nullptr));
  EXPECT_NE(memcmp(p->lock_screen_password, q->lock_screen_password, sizeof(p->lock_screen_password)), 0) << "salted";
  screenlock::set(*p, "", the_mesh.getRNG());
  EXPECT_FALSE(screenlock::isSet(*p));

  ASSERT_EQ(cli("set lock.pin 90817263"), "OK");
  EXPECT_EQ(readFile("/prefs.json").find("90817263"), std::string::npos);
  EXPECT_EQ(cli("set lock.pin "), "OK");
}

FIRMWARE_TEST_MAIN()
