#include <gtest/gtest.h>
#include <ed_25519.h>

#include <random>
#include <string>
#include <vector>

// lib/ed25519 (orlp's) against known answers: RFC 8032's test vectors 1-3
// (keys from the seed, signatures, verification), and the key exchange
// (an X25519 of this side's scalar with the other's key turned Montgomery)
// against Python's `cryptography` -- every node's identity, adverts and
// shared secrets ride on it, so a slip in its field or scalar arithmetic
// shows here before it shows on the air.

static std::vector<uint8_t> unhex(const std::string& h) {
  std::vector<uint8_t> v;
  for (size_t i = 0; i + 1 < h.size(); i += 2) v.push_back((uint8_t)std::stoul(h.substr(i, 2), nullptr, 16));
  return v;
}
static std::string hex(const uint8_t* p, size_t n) {
  static const char* d = "0123456789abcdef";
  std::string s;
  for (size_t i = 0; i < n; i++) { s += d[p[i] >> 4]; s += d[p[i] & 15]; }
  return s;
}

// small_ed25519.c: the library built with ED25519_SMALL
extern "C" {
void sc_reduce(unsigned char* s);
void sc_muladd(unsigned char* s, const unsigned char* a, const unsigned char* b, const unsigned char* c);
void small_sc_reduce(unsigned char* s);
void small_sc_muladd(unsigned char* s, const unsigned char* a, const unsigned char* b, const unsigned char* c);
void small_ed25519_create_keypair(unsigned char* pub, unsigned char* priv, const unsigned char* seed);
void small_ed25519_derive_pub(unsigned char* pub, const unsigned char* priv);
void small_ed25519_sign(unsigned char* sig, const unsigned char* msg, size_t len, const unsigned char* pub, const unsigned char* priv);
}

struct Vector { const char *seed, *msg, *pub, *sig; };
static const Vector RFC8032[] = {
  { "9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60", "",
    "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a",
    "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b" },
  { "4ccd089b28ff96da9db6c346ec114e0f5b8a319f35aba624da8cf6ed4fb8a6fb", "72",
    "3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c",
    "92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00" },
  { "c5aa8df43f9f837bedb7442f31dcb7b166d38535076f094b85ce3a2e0b4458f7", "af82",
    "fc51cd8e6218a1a38da47ed00230f0580816ed13ba3303ac5deb911548908025",
    "6291d657deec24024827e69c3abe01a30ce548a284743a445e3680d7db5ac3ac18ff9b538d16f290ae67f760984dc6594a7c15e9716ed28dc027beceea1ec40a" },
};

TEST(Ed25519, KeyFromSeed) {
  for (const Vector& v : RFC8032) {
    uint8_t pub[32], priv[64];
    ed25519_create_keypair(pub, priv, unhex(v.seed).data());
    EXPECT_EQ(hex(pub, 32), v.pub);
    uint8_t again[32];
    ed25519_derive_pub(again, priv);
    EXPECT_EQ(hex(again, 32), v.pub) << "the key from the private key alone";
  }
}

TEST(Ed25519, SignsAsRfc8032) {
  for (const Vector& v : RFC8032) {
    uint8_t pub[32], priv[64], sig[64];
    ed25519_create_keypair(pub, priv, unhex(v.seed).data());
    const std::vector<uint8_t> msg = unhex(v.msg);
    ed25519_sign(sig, msg.data(), msg.size(), pub, priv);
    EXPECT_EQ(hex(sig, 64), v.sig);
  }
}

TEST(Ed25519, VerifiesAndRefuses) {
  for (const Vector& v : RFC8032) {
    std::vector<uint8_t> sig = unhex(v.sig), msg = unhex(v.msg);
    const std::vector<uint8_t> pub = unhex(v.pub);
    EXPECT_EQ(ed25519_verify(sig.data(), msg.data(), msg.size(), pub.data()), 1);
    sig[5] ^= 0x01;
    EXPECT_EQ(ed25519_verify(sig.data(), msg.data(), msg.size(), pub.data()), 0) << "a bit of R changed";
    sig[5] ^= 0x01;
    sig[40] ^= 0x80;
    EXPECT_EQ(ed25519_verify(sig.data(), msg.data(), msg.size(), pub.data()), 0) << "a bit of S changed";
    sig[40] ^= 0x80;
    msg.push_back(0);
    EXPECT_EQ(ed25519_verify(sig.data(), msg.data(), msg.size(), pub.data()), 0) << "another message";
  }
}

TEST(Ed25519, KeyExchangeBothWays) {
  uint8_t pa[32], ka[64], pb[32], kb[64], ab[32], ba[32];
  ed25519_create_keypair(pa, ka, unhex(RFC8032[0].seed).data());
  ed25519_create_keypair(pb, kb, unhex(RFC8032[1].seed).data());
  ed25519_key_exchange(ab, pb, ka);
  ed25519_key_exchange(ba, pa, kb);
  EXPECT_EQ(hex(ab, 32), "5166f24a6918368e2af831a4affadd97af0ac326bdf143596c045967cc00230e");
  EXPECT_EQ(hex(ba, 32), hex(ab, 32));
}

// The small build gives the very same keys, signatures and sums.
TEST(Ed25519Small, Rfc8032) {
  for (const Vector& v : RFC8032) {
    uint8_t pub[32], priv[64], sig[64];
    small_ed25519_create_keypair(pub, priv, unhex(v.seed).data());
    EXPECT_EQ(hex(pub, 32), v.pub);
    const std::vector<uint8_t> msg = unhex(v.msg);
    small_ed25519_sign(sig, msg.data(), msg.size(), pub, priv);
    EXPECT_EQ(hex(sig, 64), v.sig);
  }
}

TEST(Ed25519Small, SameAsTheFullOne) {
  std::mt19937 rnd(25519);
  for (int n = 0; n < 400; n++) {
    uint8_t seed[32], pub[32], priv[64], spub[32], spriv[64], sig[64], ssig[64];
    for (uint8_t& b : seed) b = (uint8_t)rnd();
    std::vector<uint8_t> msg(rnd() % 300);   // over one and two blocks of SHA-512
    for (uint8_t& b : msg) b = (uint8_t)rnd();
    ed25519_create_keypair(pub, priv, seed);
    small_ed25519_create_keypair(spub, spriv, seed);
    ASSERT_EQ(hex(pub, 32), hex(spub, 32)) << n;
    ASSERT_EQ(hex(priv, 64), hex(spriv, 64)) << n;
    ed25519_sign(sig, msg.data(), msg.size(), pub, priv);
    small_ed25519_sign(ssig, msg.data(), msg.size(), pub, priv);
    ASSERT_EQ(hex(sig, 64), hex(ssig, 64)) << n;
  }
}

// Digits at their limits: all ones, all zeros, the group's order and the numbers beside it.
TEST(Ed25519Small, ScalarsAtTheirLimits) {
  std::vector<std::vector<uint8_t>> v = { std::vector<uint8_t>(32, 0xff), std::vector<uint8_t>(32, 0) };
  std::vector<uint8_t> l = unhex("edd3f55c1a631258d69cf7a2def9de1400000000000000000000000000000010");
  for (int d = -1; d <= 1; d++) { v.push_back(l); v.back()[0] += d; }
  std::vector<uint8_t> clamped(32, 0xff); clamped[0] = 0xf8; clamped[31] = 0x7f; v.push_back(clamped);
  std::mt19937 rnd(1);
  for (int n = 0; n < 40; n++) { v.emplace_back(32); for (uint8_t& b : v.back()) b = (uint8_t)rnd(); }
  for (const auto& a : v) for (const auto& b : v) {
    std::vector<uint8_t> x(a), y;
    x.insert(x.end(), b.begin(), b.end());
    y = x;
    sc_reduce(x.data()); small_sc_reduce(y.data());
    ASSERT_EQ(hex(x.data(), 32), hex(y.data(), 32));
    for (const auto& c : v) {
      uint8_t s[32], t[32];
      sc_muladd(s, a.data(), b.data(), c.data()); small_sc_muladd(t, a.data(), b.data(), c.data());
      ASSERT_EQ(hex(s, 32), hex(t, 32));
    }
    std::vector<uint8_t> key(a); key[31] &= 127;   // ge_scalarmult_base's condition
    uint8_t p[32], q[32];
    ed25519_derive_pub(p, key.data()); small_ed25519_derive_pub(q, key.data());
    ASSERT_EQ(hex(p, 32), hex(q, 32));
  }
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
