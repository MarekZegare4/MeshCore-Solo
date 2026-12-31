#pragma once
// Contacts and rooms from the UI: add / delete / favourite, telemetry
// permissions, path reset, factory reset, stale-contact pruning, room passwords.
// Not part of upstream MyMesh.cpp: included at its bottom, after all class
// definitions (as MyMeshBot.h and MyMeshCli.h).

#include "LongTask.h"
#include <helpers/Watchdog.h>

bool MyMesh::addDiscoveredContact(const uint8_t* pub_key, const char* name, uint8_t type,
                                  int32_t lat_e6, int32_t lon_e6) {
  if (lookupContactByPubKey(pub_key, PUB_KEY_SIZE)) return true;  // already a contact
  ContactInfo c{};   // value-initialised: every field zero, the Identity constructed
  c.id = mesh::Identity(pub_key);
  strncpy(c.name, name ? name : "", sizeof(c.name) - 1);
  c.name[sizeof(c.name) - 1] = '\0';
  c.type = type;
  c.gps_lat = lat_e6;   // a heard advert's position (Nodes), else 0,0
  c.gps_lon = lon_e6;
  c.out_path_len = OUT_PATH_UNKNOWN;   // no path yet → flood until one is learned
  c.lastmod = getRTCClock()->getCurrentTime();
  c.shared_secret_valid = false;
  if (!addContact(c)) return false;    // contacts table full
  dirty_contacts_expiry = futureMillis(LAZY_CONTACTS_WRITE_DELAY);
  return true;
}

// Full delete sequence shared by CMD_REMOVE_CONTACT and the on-device Nearby menu:
// drop the contact, its persisted blob and any saved room login, run the UI cleanup
// (favourite slot / Locator / Live Share target), then schedule the lazy write.
bool MyMesh::deleteContactByKey(const uint8_t* pub_key) {
  ContactInfo* recipient = lookupContactByPubKey(pub_key, PUB_KEY_SIZE);
  if (!recipient || !removeContact(*recipient)) return false;
  _store->deleteBlobByKey(pub_key, PUB_KEY_SIZE);
  forgetRoomPassword(pub_key);
  if (_listener) _listener->onContactRemoved(pub_key);
  dirty_contacts_expiry = futureMillis(LAZY_CONTACTS_WRITE_DELAY);
  return true;
}

// Edits made on the device leave lastmod alone. It is when the contact was
// last heard: what Nearby shows as "seen", sorts by time and prunes on, and the
// app shows as last heard. Bumping it made a repeater starred an hour after its
// last advert read "seen 0s". The app takes the change at its next contact
// sync -- a full one on every connect (meshcore-open; the 'since' filter only
// for an unknown sender) -- as it does an edit made while it was away.
// The writes are lazy, like every other contact edit.
bool MyMesh::setContactFavourite(const uint8_t* pub_key, bool fav) {
  ContactInfo* c = lookupContactByPubKey(pub_key, PUB_KEY_SIZE);
  if (!c) return false;
  if (fav) c->flags |= 0x01; else c->flags &= ~0x01;
  dirty_contacts_expiry = futureMillis(LAZY_CONTACTS_WRITE_DELAY);
  return true;
}

bool MyMesh::setContactTelemetry(const uint8_t* pub_key, uint8_t perms) {
  ContactInfo* c = lookupContactByPubKey(pub_key, PUB_KEY_SIZE);
  if (!c) return false;
  c->flags = (c->flags & ~0x0E) | ((perms & 0x07) << 1);
  dirty_contacts_expiry = futureMillis(LAZY_CONTACTS_WRITE_DELAY);
  return true;
}

bool MyMesh::factoryReset() {
  bool was_on = _serial && _serial->isEnabled();
  if (_serial) {
    MESH_DEBUG_PRINTLN("Factory reset: disabling serial interface to prevent reconnects (BLE/WiFi)");
    _serial->disable();
  }
  if (_store->formatFileSystem()) return true;
  if (was_on) _serial->enable();   // nothing erased: the link as it was
  return false;
}

// A route ended on the device: lastmod left alone, as for the favourite above.
bool MyMesh::resetContactPath(const uint8_t* pub_key) {
  ContactInfo* c = lookupContactByPubKey(pub_key, PUB_KEY_SIZE);
  if (!c) return false;
  c->out_path_len = OUT_PATH_UNKNOWN;
  c->flags &= ~CONTACT_FLAG_ROUTE_PINNED;   // a deliberate reset ends a kept route
  dirty_contacts_expiry = futureMillis(LAZY_CONTACTS_WRITE_DELAY);
  return true;
}

bool MyMesh::setContactPinned(const uint8_t* pub_key, bool pin) {
  ContactInfo* c = lookupContactByPubKey(pub_key, PUB_KEY_SIZE);
  if (!c) return false;
  if (pin) c->flags |= CONTACT_FLAG_ROUTE_PINNED; else c->flags &= ~CONTACT_FLAG_ROUTE_PINNED;
  dirty_contacts_expiry = futureMillis(LAZY_CONTACTS_WRITE_DELAY);
  return true;
}

// A route typed on the device (ui-core/PathEditor.h): `hops` hashes of
// `hash_size` bytes into the contact's out_path (0 hops: direct), the packed length byte as
// the mesh stores a learned path (top 2 bits: size - 1). lastmod left alone,
// as for setContactFavourite().
bool MyMesh::setContactPath(const uint8_t* pub_key, const uint8_t* path, uint8_t hash_size, uint8_t hops, bool pin) {
  if (hash_size < 1 || hash_size > 3 || hops > 63 || hops * hash_size > MAX_PATH_SIZE) return false;
  ContactInfo* c = lookupContactByPubKey(pub_key, PUB_KEY_SIZE);
  if (!c) return false;
  memcpy(c->out_path, path, hops * hash_size);
  c->out_path_len = (uint8_t)(((hash_size - 1) << 6) | hops);
  if (pin) c->flags |= CONTACT_FLAG_ROUTE_PINNED; else c->flags &= ~CONTACT_FLAG_ROUTE_PINNED;
  dirty_contacts_expiry = futureMillis(LAZY_CONTACTS_WRITE_DELAY);
  return true;
}

// Shared staleness test for the Settings > Contacts "Prune now" sweep.
//
// Caveat on lastmod, deliberately accepted: edits on the device leave it alone
// (setContactFavourite() above), but the app can write it outright
// (CMD_IMPORT_CONTACT / the contact-update handler) -- with its own copy of it,
// or the time of the edit, which only ever keeps a contact longer.
//
// Favourites are always exempt; a contact never actually heard from
// (lastmod==0, shouldn't happen for a real saved contact, but a defensive
// check costs nothing) or whose lastmod reads ahead of "now" (clock skew, or
// an unset RTC after a battery pull) is left alone rather than guessed at
// either way.
static bool contactIsStale(const ContactInfo& ci, uint32_t now, uint32_t threshold_secs) {
  if (ci.flags & 0x01) return false;   // favourite bit, same one setContactFavourite() writes
  if (ci.lastmod == 0 || now < ci.lastmod) return false;
  return (now - ci.lastmod) >= threshold_secs;
}

// Threshold in seconds for the configured expiry index, or 0 when expiry is
// Off -- the one place the NodePrefs table is read, so count and prune can't
// disagree about which contacts are in scope.
uint32_t MyMesh::staleContactThresholdSecs() const {
  return (uint32_t)NodePrefs::contactExpiryDays(_prefs.contact_expiry_idx) * 86400UL;
}

int MyMesh::countStaleContacts() {
  uint32_t threshold_secs = staleContactThresholdSecs();
  if (threshold_secs == 0) return 0;
  uint32_t now = getRTCClock()->getCurrentTime();
  int count = 0;
  int n = getNumContacts();
  for (int i = 0; i < n; i++) {
    ContactInfo ci;
    if (getContactByIdx(MAX_ANON_CONTACTS + i, ci) && contactIsStale(ci, now, threshold_secs)) count++;
  }
  return count;
}

int MyMesh::pruneStaleContacts() {
  uint32_t threshold_secs = staleContactThresholdSecs();
  if (threshold_secs == 0) return 0;
  uint32_t now = getRTCClock()->getCurrentTime();
  const int n = getNumContacts();
  // One job, "Please wait" and a bar: the removals the first fifth, then the
  // contacts saved at once (most of their files change) rather than seconds
  // later, unannounced, by the lazy write.
  longtask::Job job(100);
  int removed = 0;
  // Walk backwards: removeContact() puts the last contact in a removed one's
  // place, and from the end every one past i has been looked at already.
  // deleteContactByKey()'s steps, the room passwords left for one pass after.
  for (int i = n - 1; i >= 0; i--) {
    watchdog::feed();
    ContactInfo ci;
    if (getContactByIdx(MAX_ANON_CONTACTS + i, ci) && contactIsStale(ci, now, threshold_secs)) {
      ContactInfo* c = lookupContactByPubKey(ci.id.pub_key, PUB_KEY_SIZE);
      if (c && removeContact(*c)) {
        _store->deleteBlobByKey(ci.id.pub_key, PUB_KEY_SIZE);   // a file each on the ESP32
        if (_listener) _listener->onContactRemoved(ci.id.pub_key);
        removed++;
      }
    }
    longtask::progress((uint32_t)(n - i) * 20 / (uint32_t)n, 100);
  }
  if (removed) {
    forgetRoomPassword(nullptr);   // every one whose contact went
    longtask::Part part(20, 100, 100);
    saveContacts();
  }
  return removed;
}

static void scrubRoomPw(void* p, size_t n) {
  for (volatile uint8_t* q = (volatile uint8_t*)p; n--; ) *q++ = 0;
}

bool MyMesh::getRoomPassword(const uint8_t* pub_key, char* out_password, uint8_t max_len) {
  File f = DataStore::openSaved(_store->getPrimaryFS(), ROOM_PW_FILE, ROOM_PW_TMP);
  if (!f) return false;

  RoomPwRec rec;
  bool found = false;
  while (f.read((uint8_t *)&rec, sizeof(rec)) == sizeof(rec)) {
    if (memcmp(rec.key, pub_key, 4) == 0) {
      strncpy(out_password, rec.pw, max_len - 1);
      out_password[max_len - 1] = 0;
      found = true;
      break;
    }
  }
  f.close();
  scrubRoomPw(&rec, sizeof(rec));
  return found;
}

int MyMesh::roomPasswordAt(int i, uint8_t* key4, char* out_password, uint8_t max_len) {
  File f = DataStore::openSaved(_store->getPrimaryFS(), ROOM_PW_FILE, ROOM_PW_TMP);
  if (!f) return 0;
  RoomPwRec rec;
  int count = 0;
  while (count < MAX_SAVED_ROOM_PASSWORDS && f.read((uint8_t *)&rec, sizeof(rec)) == sizeof(rec)) {
    if (count++ != i) continue;
    memcpy(key4, rec.key, sizeof(rec.key));
    rec.pw[sizeof(rec.pw) - 1] = 0;
    snprintf(out_password, max_len, "%s", rec.pw);
  }
  f.close();
  scrubRoomPw(&rec, sizeof(rec));
  return count;
}

static bool writeRoomPasswords(FILESYSTEM* fs, const RoomPwRec* recs, int count) {
  File f = DataStore::openWrite(fs, ROOM_PW_TMP);
  if (!f) return false;
  const size_t want = sizeof(RoomPwRec) * count;
  const bool ok = f.write((const uint8_t*)recs, want) == want;
  return DataStore::finishWrite(fs, f, ROOM_PW_TMP, ROOM_PW_FILE, ok);
}

bool MyMesh::saveRoomPassword(const uint8_t* pub_key, const char* password) {
  // The table is tiny (<= MAX_SAVED_ROOM_PASSWORDS * 20 bytes), so just load
  // it whole, update/append/evict in RAM, then rewrite -- simpler and just
  // as crash-safe as a record seek given how rarely this runs (once per new
  // room login).
  RoomPwRec recs[MAX_SAVED_ROOM_PASSWORDS];
  int count = 0;
  File rf = DataStore::openSaved(_store->getPrimaryFS(), ROOM_PW_FILE, ROOM_PW_TMP);
  if (rf) {
    RoomPwRec rec;
    while (count < MAX_SAVED_ROOM_PASSWORDS && rf.read((uint8_t *)&rec, sizeof(rec)) == sizeof(rec)) {
      if (memcmp(rec.key, pub_key, 4) != 0) { // drop stale entry for this key -- replaced below
        recs[count++] = rec;
      }
    }
    rf.close();
    scrubRoomPw(&rec, sizeof(rec));
  }

  RoomPwRec new_rec;
  memset(&new_rec, 0, sizeof(new_rec));
  memcpy(new_rec.key, pub_key, 4);
  strncpy(new_rec.pw, password, sizeof(new_rec.pw) - 1);
  new_rec.pw[sizeof(new_rec.pw) - 1] = 0;

  if (count < MAX_SAVED_ROOM_PASSWORDS) {
    recs[count++] = new_rec;
  } else { // table full and not already present -- evict oldest (front)
    memmove(&recs[0], &recs[1], sizeof(RoomPwRec) * (MAX_SAVED_ROOM_PASSWORDS - 1));
    recs[MAX_SAVED_ROOM_PASSWORDS - 1] = new_rec;
  }

  const bool ok = writeRoomPasswords(_store->getPrimaryFS(), recs, count);
  scrubRoomPw(&new_rec, sizeof(new_rec));
  scrubRoomPw(recs, sizeof(recs));
  return ok;
}

// pub_key nullptr: every password whose contact is gone (a prune's, in one pass).
void MyMesh::forgetRoomPassword(const uint8_t* pub_key) {
  RoomPwRec recs[MAX_SAVED_ROOM_PASSWORDS];
  int count = 0;
  File rf = DataStore::openSaved(_store->getPrimaryFS(), ROOM_PW_FILE, ROOM_PW_TMP);
  if (!rf) return;

  RoomPwRec rec;
  bool removed = false;
  while (count < MAX_SAVED_ROOM_PASSWORDS && rf.read((uint8_t *)&rec, sizeof(rec)) == sizeof(rec)) {
    if (pub_key ? memcmp(rec.key, pub_key, 4) == 0 : !lookupContactByPubKey(rec.key, 4)) {
      removed = true;
    } else {
      recs[count++] = rec;
    }
  }
  rf.close();
  if (removed) {
    writeRoomPasswords(_store->getPrimaryFS(), recs, count);
  }
  scrubRoomPw(&rec, sizeof(rec));
  scrubRoomPw(recs, sizeof(recs));
}
