#pragma once
// Kid mode policy (FEAT_KID_MODE): pure, Arduino-free rules shared by MyMesh,
// UiCore, and every UI frontend. Locks the device to one chosen family channel
// (identified by slot index + non-zero 32-bit FNV-1a of its 32-byte secret)
// while keeping Settings and non-mutating tools readable until unlocked with
// the screen PIN.

#include <stddef.h>
#include <stdint.h>
#include "../Features.h"
#include "../NodePrefs.h"

namespace kidmode {

// Any non-zero byte in lock_screen_password means a PIN hash is stored.
__attribute__((noinline, pure)) inline bool hasPin(const NodePrefs* p) {
  if (!p) return false;
  for (uint8_t b : p->lock_screen_password) if (b) return true;
  return false;
}

#if FEAT_KID_MODE

static constexpr size_t SECRET_LEN = 32;

enum EnableErr : uint8_t {
  ENABLE_OK = 0,
  ENABLE_NO_PIN,
  ENABLE_NO_CHANNEL,
};

// Single shared non-inlined scrubber for transient PIN buffers so call sites
// don't duplicate volatile zero loops across flash-constrained targets.
__attribute__((noinline)) inline void scrub(void* buf, size_t n) {
  for (volatile uint8_t* p = static_cast<volatile uint8_t*>(buf); n--; p++) *p = 0;
}

// Full non-zero 32-bit FNV-1a over a channel's 32-byte secret. Returns 0 for
// an all-zero (empty/deleted) secret; a non-zero secret that happens to hash
// to 0 maps to 1 so 0 is strictly reserved for "unset / empty".
__attribute__((noinline)) inline uint32_t secretHash(const uint8_t* secret, size_t len = SECRET_LEN) {
  if (!secret || len == 0) return 0;
  bool any = false;
  uint32_t h = 2166136261u;
  for (size_t i = 0; i < len; i++) {
    if (secret[i]) any = true;
    h ^= secret[i];
    h *= 16777619u;
  }
  if (!any) return 0;
  return h ? h : 1u;
}

inline bool secretMatches(const NodePrefs* p, const uint8_t* secret, size_t len = SECRET_LEN) {
  if (!p || p->kid_channel_hash == 0) return false;
  const uint32_t h = secretHash(secret, len);
  return h != 0 && h == p->kid_channel_hash;
}

// Active only when kid_mode is set AND a screen PIN exists (fail-open if the
// PIN is absent so a device can never be trapped in Kid Mode without a PIN).
inline bool active(const NodePrefs* p) {
  return p && p->kid_mode != 0 && hasPin(p);
}

inline EnableErr checkEnable(const NodePrefs* p, bool channel_exists) {
  if (!hasPin(p)) return ENABLE_NO_PIN;
  if (!p || p->kid_channel_idx == NodePrefs::NO_CHANNEL || p->kid_channel_hash == 0 || !channel_exists)
    return ENABLE_NO_CHANNEL;
  return ENABLE_OK;
}

// Allowed channel slot while Kid Mode is active (fail-closed: NO_CHANNEL if
// unset, hash missing, or channel no longer exists).
inline uint8_t allowedChannel(const NodePrefs* p, bool channel_exists) {
  if (!p || !channel_exists || p->kid_channel_idx == NodePrefs::NO_CHANNEL || p->kid_channel_hash == 0)
    return NodePrefs::NO_CHANNEL;
  return p->kid_channel_idx;
}

inline bool channelAllowed(const NodePrefs* p, int ch_idx, bool allowed_channel_exists) {
  if (!active(p)) return true;
  if (ch_idx < 0 || ch_idx >= (int)NodePrefs::NO_CHANNEL) return false;
  const uint8_t allowed = allowedChannel(p, allowed_channel_exists);
  return allowed != NodePrefs::NO_CHANNEL && (uint8_t)ch_idx == allowed;
}

// Normal screen lock requires the PIN on wake; while Kid Mode is active,
// waking from pocket lock does not ask for the parent PIN (the PIN instead
// unlocks Kid Mode itself).
inline bool screenUnlockNeedsPin(const NodePrefs* p) {
  return hasPin(p) && !active(p);
}

#endif

}  // namespace kidmode
