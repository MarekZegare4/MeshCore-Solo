#pragma once
// A backup's encryption, the configurator's own (meshcore-solo-site
// configure.js seal / unseal; tools/solo/config.py the same): the key from the
// password by PBKDF2-HMAC-SHA256, the JSON sealed with AES-256-GCM (the tag
// after the text, as WebCrypto puts it), salt, IV and data in base64.
//
//   bkcrypt::deriveKey(pw, salt, iters, key, step)   the AES key; step(done, of)
//                                                    now and then (a few seconds)
//   bkcrypt::seal(key, iv, data, len, tag)           in place
//   bkcrypt::open(key, iv, data, len, tag)           in place; false: wrong
//                                                    password or a damaged file
//   bkcrypt::b64encode / b64decode
//
// Pure: no board, no files; test/test_firmware_backup checks it against the
// RFC and NIST vectors.

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <SHA256.h>
#include <AES.h>
#include <GCM.h>
#ifdef ESP32
#include <soc/soc_caps.h>
#if SOC_SHA_SUPPORT_RESUME
#include <sha/sha_core.h>
#endif
#endif

namespace bkcrypt {

static const uint32_t ITERATIONS = 310000;   // the configurator's (configure.js, config.py KDF_ITERATIONS)
static const size_t SALT_LEN = 16, IV_LEN = 12, TAG_LEN = 16, KEY_LEN = 32;

using Step = void (*)(uint32_t done, uint32_t of);

// PBKDF2-HMAC-SHA256 (RFC 8018), one block of 32 bytes: all an AES-256 key
// takes. HMAC's two padded keys are hashed once, and each round starts from
// those two states: two SHA-256 blocks a round instead of four. On an ESP32
// with the SHA engine (SOC_SHA_SUPPORT_RESUME: a state written back in) the
// blocks go to it straight; in software (the L2, its code in PSRAM) 310000
// rounds took 55 s, and as many through mbedtls' HMAC (its four blocks a round,
// the engine taken and given back for each) 51 s. Elsewhere (the sim, the
// tests) rweather's SHA256.
#if defined(ESP32) && SOC_SHA_SUPPORT_RESUME
inline bool deriveKeyHw(const uint8_t k[64], const uint8_t* salt, size_t salt_len,
                        uint32_t iterations, uint8_t key[KEY_LEN], Step step) {
  if (salt_len > 64 - 4 - 9) return false;   // the first round's text in one block
  uint32_t blk[16], si[8], so[8], u[8];      // word-aligned, as the engine reads them
  uint8_t* b = (uint8_t*)blk;
  // A 32-byte text after a 64-byte key block: one block, padded for 96 bytes.
  auto padFor = [&](size_t text, size_t total) {
    memset(b + text, 0, 64 - text);
    b[text] = 0x80;
    const uint32_t bits = (uint32_t)total * 8;
    b[62] = (uint8_t)(bits >> 8); b[63] = (uint8_t)bits;
  };
  esp_sha_acquire_hardware();
  esp_sha_set_mode(SHA2_256);
  for (int i = 0; i < 64; i++) b[i] = k[i] ^ 0x36;
  esp_sha_block(SHA2_256, blk, true);
  esp_sha_read_digest_state(SHA2_256, si);
  for (int i = 0; i < 64; i++) b[i] = k[i] ^ 0x5C;
  esp_sha_block(SHA2_256, blk, true);
  esp_sha_read_digest_state(SHA2_256, so);
  // U1 = HMAC(salt || INT(1)), then Un = HMAC(Un-1).
  memcpy(b, salt, salt_len);
  memset(b + salt_len, 0, 4); b[salt_len + 3] = 1;
  padFor(salt_len + 4, 64 + salt_len + 4);
  esp_sha_write_digest_state(SHA2_256, si);
  esp_sha_block(SHA2_256, blk, false);
  esp_sha_read_digest_state(SHA2_256, u);
  for (uint32_t r = 0; r < iterations; r++) {
    if (r) {
      memcpy(b, u, 32);   // the pad after it stays from the round before
      esp_sha_write_digest_state(SHA2_256, si);
      esp_sha_block(SHA2_256, blk, false);
      esp_sha_read_digest_state(SHA2_256, u);
    }
    memcpy(b, u, 32);
    if (r == 0) padFor(32, 96);
    esp_sha_write_digest_state(SHA2_256, so);
    esp_sha_block(SHA2_256, blk, false);
    esp_sha_read_digest_state(SHA2_256, u);
    if (r == 0) memcpy(key, u, KEY_LEN);
    else for (size_t i = 0; i < KEY_LEN; i++) key[i] ^= ((uint8_t*)u)[i];
    if ((r & 0x3FF) == 0x3FF) {   // the engine let go now and then: another may want it
      esp_sha_release_hardware();
      if (step) step(r, iterations);
      esp_sha_acquire_hardware();
      esp_sha_set_mode(SHA2_256);
    }
  }
  esp_sha_release_hardware();
  memset(blk, 0, sizeof(blk)); memset(si, 0, sizeof(si)); memset(so, 0, sizeof(so)); memset(u, 0, sizeof(u));
  return true;
}
#endif

inline void deriveKey(const char* password, size_t pw_len, const uint8_t* salt, size_t salt_len,
                      uint32_t iterations, uint8_t key[KEY_LEN], Step step = nullptr) {
  uint8_t k[SHA256::BLOCK_SIZE] = {};   // HMAC's key block: a long password hashed
  if (pw_len > sizeof(k)) {
    SHA256 h;
    h.update(password, pw_len);
    h.finalize(k, SHA256::HASH_SIZE);
  } else {
    memcpy(k, password, pw_len);
  }
#if defined(ESP32) && SOC_SHA_SUPPORT_RESUME
  if (deriveKeyHw(k, salt, salt_len, iterations, key, step)) { memset(k, 0, sizeof(k)); return; }
#endif
  uint8_t pad[SHA256::BLOCK_SIZE];
  SHA256 inner, outer;
  for (size_t i = 0; i < sizeof(pad); i++) pad[i] = k[i] ^ 0x36;
  inner.update(pad, sizeof(pad));
  for (size_t i = 0; i < sizeof(pad); i++) pad[i] = k[i] ^ 0x5C;
  outer.update(pad, sizeof(pad));

  uint8_t u[SHA256::HASH_SIZE];
  static const uint8_t BLOCK_1[4] = { 0, 0, 0, 1 };
  SHA256 h = inner;
  h.update(salt, salt_len);
  h.update(BLOCK_1, sizeof(BLOCK_1));
  h.finalize(u, sizeof(u));
  h = outer;
  h.update(u, sizeof(u));
  h.finalize(u, sizeof(u));
  memcpy(key, u, KEY_LEN);
  for (uint32_t r = 1; r < iterations; r++) {
    h = inner;
    h.update(u, sizeof(u));
    h.finalize(u, sizeof(u));
    h = outer;
    h.update(u, sizeof(u));
    h.finalize(u, sizeof(u));
    for (size_t i = 0; i < KEY_LEN; i++) key[i] ^= u[i];
    if (step && (r & 0x3FF) == 0) step(r, iterations);
  }
  memset(k, 0, sizeof(k));
  memset(pad, 0, sizeof(pad));
  memset(u, 0, sizeof(u));
}

inline void deriveKey(const char* password, const uint8_t* salt, size_t salt_len, uint32_t iterations,
                      uint8_t key[KEY_LEN], Step step = nullptr) {
  deriveKey(password, strlen(password), salt, salt_len, iterations, key, step);
}

inline void seal(const uint8_t key[KEY_LEN], const uint8_t iv[IV_LEN], uint8_t* data, size_t len, uint8_t tag[TAG_LEN]) {
  GCM<AES256> gcm;
  gcm.setKey(key, KEY_LEN);
  gcm.setIV(iv, IV_LEN);
  gcm.encrypt(data, data, len);
  gcm.computeTag(tag, TAG_LEN);
  gcm.clear();
}

inline bool open(const uint8_t key[KEY_LEN], const uint8_t iv[IV_LEN], uint8_t* data, size_t len, const uint8_t tag[TAG_LEN]) {
  GCM<AES256> gcm;
  gcm.setKey(key, KEY_LEN);
  gcm.setIV(iv, IV_LEN);
  gcm.decrypt(data, data, len);
  const bool ok = gcm.checkTag(tag, TAG_LEN);
  gcm.clear();
  if (!ok) memset(data, 0, len);   // nothing of a text that failed its check is used
  return ok;
}

// ── Base64 (RFC 4648, with padding) ──
static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

constexpr size_t b64len(size_t n) { return (n + 2) / 3 * 4; }

// out holds b64len(n) + 1 (a NUL after); returns the characters written.
inline size_t b64encode(const uint8_t* in, size_t n, char* out) {
  size_t o = 0;
  for (size_t i = 0; i < n; i += 3) {
    const uint32_t v = (uint32_t)in[i] << 16 | (i + 1 < n ? (uint32_t)in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
    out[o++] = B64[v >> 18 & 63];
    out[o++] = B64[v >> 12 & 63];
    out[o++] = i + 1 < n ? B64[v >> 6 & 63] : '=';
    out[o++] = i + 2 < n ? B64[v & 63] : '=';
  }
  out[o] = '\0';
  return o;
}

inline int b64value(char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+' || c == '-') return 62;   // also base64url's
  if (c == '/' || c == '_') return 63;
  return -1;
}

// Into out (cap bytes; in place is fine: out never passes in); whitespace
// skipped, padding optional. -1: not base64, or more than cap.
inline long b64decode(const char* in, size_t n, uint8_t* out, size_t cap) {
  uint32_t acc = 0;
  int bits = 0;
  size_t o = 0;
  for (size_t i = 0; i < n; i++) {
    const char c = in[i];
    if (c == '=') break;
    if (c == ' ' || c == '\n' || c == '\r' || c == '\t') continue;
    const int v = b64value(c);
    if (v < 0) return -1;
    acc = acc << 6 | (uint32_t)v;
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      if (o >= cap) return -1;
      out[o++] = (uint8_t)(acc >> bits);
    }
  }
  return (long)o;
}

}  // namespace bkcrypt
