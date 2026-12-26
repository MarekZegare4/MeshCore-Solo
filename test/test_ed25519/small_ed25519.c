// lib/ed25519 once more, as the nRF52 solo builds have it (ED25519_SMALL: a
// smaller table, loops for the unrolled arithmetic), under other names, so the
// test can hold the two against each other.
#define ED25519_SMALL
#define ge_scalarmult_base            small_ge_scalarmult_base
#define ge_add                        small_ge_add
#define ge_double_scalarmult_vartime  small_ge_double_scalarmult_vartime
#define ge_frombytes_negate_vartime   small_ge_frombytes_negate_vartime
#define ge_madd                       small_ge_madd
#define ge_msub                       small_ge_msub
#define ge_p1p1_to_p2                 small_ge_p1p1_to_p2
#define ge_p1p1_to_p3                 small_ge_p1p1_to_p3
#define ge_p2_0                       small_ge_p2_0
#define ge_p2_dbl                     small_ge_p2_dbl
#define ge_p3_0                       small_ge_p3_0
#define ge_p3_dbl                     small_ge_p3_dbl
#define ge_p3_to_cached               small_ge_p3_to_cached
#define ge_p3_to_p2                   small_ge_p3_to_p2
#define ge_p3_tobytes                 small_ge_p3_tobytes
#define ge_sub                        small_ge_sub
#define ge_tobytes                    small_ge_tobytes
#define ge_scalarmult                 small_ge_scalarmult
#define sc_reduce                     small_sc_reduce
#define sc_muladd                     small_sc_muladd
#define sha512                        small_sha512
#define sha512_init                   small_sha512_init
#define sha512_update                 small_sha512_update
#define sha512_final                  small_sha512_final
#define ed25519_sign                  small_ed25519_sign
#define ed25519_create_keypair        small_ed25519_create_keypair
#define ed25519_derive_pub            small_ed25519_derive_pub
#include "../../lib/ed25519/ge.c"
#include "../../lib/ed25519/sc.c"
#undef K
#include "../../lib/ed25519/sha512.c"
#include "../../lib/ed25519/keypair.c"
#include "../../lib/ed25519/sign.c"
