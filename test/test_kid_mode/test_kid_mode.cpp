#include <gtest/gtest.h>

#include <cstring>
#include <stdint.h>

#include "../../examples/companion_radio/ui-core/KidMode.h"

#if FEAT_KID_MODE

namespace {

void initPrefs(NodePrefs& p, bool with_pin = true, uint8_t kid = 0, uint8_t ch = NodePrefs::NO_CHANNEL, uint32_t hash = 0) {
  memset((void*)static_cast<NodePrefsFields*>(&p), 0, sizeof(NodePrefsFields));
  if (with_pin) p.lock_screen_password[0] = 0x5A;
  p.kid_mode = kid;
  p.kid_channel_idx = ch;
  p.kid_channel_hash = hash;
}

}  // namespace

TEST(KidModePolicy, SecretHashFull32BitAndZeroReserved) {
  uint8_t zeros[kidmode::SECRET_LEN] = {};
  EXPECT_EQ(kidmode::secretHash(zeros), 0u);
  EXPECT_EQ(kidmode::secretHash(nullptr), 0u);
  EXPECT_EQ(kidmode::secretHash(zeros, 0), 0u);

  // Full 32-bit FNV-1a: verify bit 31 is preserved (not masked to 31 bits).
  uint8_t secret[kidmode::SECRET_LEN] = {};
  bool saw_high_bit = false;
  uint32_t prev = 0;
  for (uint16_t v = 1; v <= 64; v++) {
    secret[0] = (uint8_t)v;
    secret[31] = (uint8_t)(v * 17u);
    const uint32_t h = kidmode::secretHash(secret);
    EXPECT_NE(h, 0u);
    EXPECT_NE(h, prev);
    if (h & 0x80000000u) saw_high_bit = true;
    prev = h;
  }
  EXPECT_TRUE(saw_high_bit) << "full 32-bit FNV-1a must preserve bit 31";

  // Verify exact FNV-1a math on a known 1-byte secret (no 31-bit mask).
  const uint8_t one[1] = { 0x01 };
  const uint32_t expected = (2166136261u ^ 0x01u) * 16777619u;
  EXPECT_EQ(kidmode::secretHash(one, 1), expected ? expected : 1u);
}

TEST(KidModePolicy, SecretMatches) {
  uint8_t secA[kidmode::SECRET_LEN] = {};
  uint8_t secB[kidmode::SECRET_LEN] = {};
  secA[0] = 0xAB;
  secB[0] = 0xAC;
  const uint32_t hA = kidmode::secretHash(secA);
  ASSERT_NE(hA, 0u);

  NodePrefs p;
  initPrefs(p, true, 1, 2, hA);
  EXPECT_TRUE(kidmode::secretMatches(&p, secA));
  EXPECT_FALSE(kidmode::secretMatches(&p, secB));

  uint8_t zeros[kidmode::SECRET_LEN] = {};
  EXPECT_FALSE(kidmode::secretMatches(&p, zeros));

  p.kid_channel_hash = 0;
  EXPECT_FALSE(kidmode::secretMatches(&p, secA));
  EXPECT_FALSE(kidmode::secretMatches(&p, zeros));
  EXPECT_FALSE(kidmode::secretMatches(nullptr, secA));
}

TEST(KidModePolicy, ActiveFailsOpenWithoutPin) {
  NodePrefs no_pin;
  initPrefs(no_pin, false, 1, 0, 0x12345678u);
  EXPECT_FALSE(kidmode::hasPin(&no_pin));
  EXPECT_FALSE(kidmode::active(&no_pin));

  // Any single non-zero byte anywhere in the 32-byte hash counts as a PIN set.
  no_pin.lock_screen_password[NodePrefs::LOCK_HASH_LEN - 1] = 0x01;
  EXPECT_TRUE(kidmode::hasPin(&no_pin));
  EXPECT_TRUE(kidmode::active(&no_pin));

  no_pin.kid_mode = 0;
  EXPECT_FALSE(kidmode::active(&no_pin));
  EXPECT_FALSE(kidmode::active(nullptr));
}

TEST(KidModePolicy, CheckEnableRequiresPinAndValidChannel) {
  NodePrefs no_pin, no_ch, no_hash, gone;
  initPrefs(no_pin, false, 0, 0, 0xCAFEBABEu);
  EXPECT_EQ(kidmode::checkEnable(&no_pin, true), kidmode::ENABLE_NO_PIN);

  initPrefs(no_ch, true, 0, NodePrefs::NO_CHANNEL, 0xCAFEBABEu);
  EXPECT_EQ(kidmode::checkEnable(&no_ch, true), kidmode::ENABLE_NO_CHANNEL);

  initPrefs(no_hash, true, 0, 0, 0);
  EXPECT_EQ(kidmode::checkEnable(&no_hash, true), kidmode::ENABLE_NO_CHANNEL);

  initPrefs(gone, true, 0, 1, 0xCAFEBABEu);
  EXPECT_EQ(kidmode::checkEnable(&gone, false), kidmode::ENABLE_NO_CHANNEL);
  EXPECT_EQ(kidmode::checkEnable(&gone, true), kidmode::ENABLE_OK);
}

TEST(KidModePolicy, ChannelFilteringFailClosedWhenActive) {
  NodePrefs off, on;
  initPrefs(off, true, 0, 2, 0xDEADBEEFu);
  EXPECT_TRUE(kidmode::channelAllowed(&off, 0, true));
  EXPECT_TRUE(kidmode::channelAllowed(&off, 2, false));

  initPrefs(on, true, 1, 2, 0xDEADBEEFu);
  EXPECT_EQ(kidmode::allowedChannel(&on, true), 2u);
  EXPECT_EQ(kidmode::allowedChannel(&on, false), uint8_t(NodePrefs::NO_CHANNEL));
  EXPECT_TRUE(kidmode::channelAllowed(&on, 2, true));
  EXPECT_FALSE(kidmode::channelAllowed(&on, 0, true));
  EXPECT_FALSE(kidmode::channelAllowed(&on, -1, true));
  EXPECT_FALSE(kidmode::channelAllowed(&on, NodePrefs::NO_CHANNEL, true));
  EXPECT_FALSE(kidmode::channelAllowed(&on, 2, false));

  on.kid_channel_idx = NodePrefs::NO_CHANNEL;
  EXPECT_EQ(kidmode::allowedChannel(&on, true), uint8_t(NodePrefs::NO_CHANNEL));
  EXPECT_FALSE(kidmode::channelAllowed(&on, 0, true));
}

TEST(KidModePolicy, ScreenUnlockNeedsPinClearedWhileKidModeActive) {
  NodePrefs no_pin, pin_normal, pin_kid;
  initPrefs(no_pin, false, 0);
  EXPECT_FALSE(kidmode::screenUnlockNeedsPin(&no_pin));

  initPrefs(pin_normal, true, 0);
  EXPECT_TRUE(kidmode::screenUnlockNeedsPin(&pin_normal));

  initPrefs(pin_kid, true, 1, 0, 0x87654321u);
  EXPECT_FALSE(kidmode::screenUnlockNeedsPin(&pin_kid));
}

#else

TEST(KidModePolicy, DisabledAtBuildTimeHasPinStillWorks) {
  NodePrefs p;
  memset((void*)static_cast<NodePrefsFields*>(&p), 0, sizeof(NodePrefsFields));
  EXPECT_FALSE(kidmode::hasPin(&p));
  p.lock_screen_password[0] = 0x5A;
  EXPECT_TRUE(kidmode::hasPin(&p));
  EXPECT_FALSE(kidmode::hasPin(nullptr));
}

#endif

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
