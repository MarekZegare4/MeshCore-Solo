#pragma once

#include <Arduino.h>
#include <Mesh.h>
#ifdef CONTACT_SECRETS   // how many are kept, all contacts together (SharedSecrets.h); else one in each
  #include "SharedSecrets.h"
#endif

#define OUT_PATH_UNKNOWN   0xFF

// ContactInfo::flags bit 7: the route in out_path was set by hand (the device's
// Route editor) and is kept: a path heard from the contact, or a message that
// goes unanswered, doesn't replace it. Reset path (or a new route saved) clears
// / sets it. Upstream's bits, below: 0 the favourite star, 1-3 the telemetry
// permissions, 4 remote CLI -- the top bit is the one furthest from theirs.
#define CONTACT_FLAG_ROUTE_PINNED  0x80

struct ContactInfo {
  mesh::Identity id;
  char name[32];
  uint8_t type;   // on of ADV_TYPE_*
  uint8_t flags;
  uint8_t out_path_len;
  mutable bool shared_secret_valid; // flag to indicate if shared_secret has been calculated
  uint8_t out_path[MAX_PATH_SIZE];
  uint32_t last_advert_timestamp;   // by THEIR clock
  uint32_t lastmod;  // by OUR clock
  int32_t gps_lat, gps_lon;    // 6 dec places
  uint32_t sync_since;

#ifdef CONTACT_SECRETS
  const uint8_t* getSharedSecret(const mesh::LocalIdentity& self_id) const {
    static SharedSecrets<CONTACT_SECRETS> secrets;
    return secrets.get(self_id, id.pub_key);
  }
#else
  const uint8_t* getSharedSecret(const mesh::LocalIdentity& self_id) const {
    if (!shared_secret_valid) {
      self_id.calcSharedSecret(shared_secret, id.pub_key);
      shared_secret_valid = true;
    }
    return shared_secret;
  }
#endif

  bool isFav() const { return flags & 0x01; }
  bool isTelemBaseAllowed() const { return flags & 0x02; }
  bool isTelemLocAllowed() const { return flags & 0x04; }
  bool isTelemEnvAllowed() const { return flags & 0x08; }
  bool isRemoteCLIAllowed() const { return flags & 0x10; }
  bool isEmptySlot() const {
    for (int i = 0; i < PUB_KEY_SIZE; i++) {
      if (id.pub_key[i] != 0) return false;
    }
    return true;
  }

#ifndef CONTACT_SECRETS
private:
  mutable uint8_t shared_secret[PUB_KEY_SIZE];
#endif
};
