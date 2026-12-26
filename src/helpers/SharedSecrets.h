#pragma once

#include <string.h>
#include <Mesh.h>

// The secrets shared with other nodes, the last CONTACT_SECRETS of them used,
// for boards short of RAM: 32 bytes in every ContactInfo are 11 KB for 350
// contacts, most never written to. One that isn't here is worked out again
// (31 ms on an nRF52). Kept by the whole public key, and for one key of ours:
// neither a contact replaced nor our own key changed can meet an old one.
template <int N>
class SharedSecrets {
  struct Entry { uint8_t pub[PUB_KEY_SIZE], secret[PUB_KEY_SIZE]; uint32_t used; };   // used: 0 = empty
  Entry _e[N];
  uint8_t _own[PUB_KEY_SIZE];
  uint32_t _clock;

public:
  SharedSecrets() { memset(this, 0, sizeof(*this)); }

  // Good until the next call: copy it to keep it.
  const uint8_t* get(const mesh::LocalIdentity& self, const uint8_t* pub) {
    if (memcmp(_own, self.pub_key, PUB_KEY_SIZE) != 0) {
      memset(_e, 0, sizeof(_e));
      memcpy(_own, self.pub_key, PUB_KEY_SIZE);
    }
    if (++_clock == 0) {   // round once in four thousand million uses: all start over
      memset(_e, 0, sizeof(_e));
      _clock = 1;
    }
    Entry* oldest = &_e[0];
    for (Entry& e : _e) {
      if (e.used && memcmp(e.pub, pub, PUB_KEY_SIZE) == 0) { e.used = _clock; return e.secret; }
      if (e.used < oldest->used) oldest = &e;
    }
    self.calcSharedSecret(oldest->secret, pub);
    memcpy(oldest->pub, pub, PUB_KEY_SIZE);
    oldest->used = _clock;
    return oldest->secret;
  }
};
