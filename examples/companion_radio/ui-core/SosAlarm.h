#pragma once
// Whose SOS, heard here, has been answered with a key: its repeats (every
// 1-10 minutes, up to 12 of them) shouldn't ring again, someone else's
// should. By name, as a channel gives no more. Names nobody has heard of can
// be made up: with all the places taken by fresh ones it stops ringing for
// new ones too. UiCore rings (ClockEngine::ringSos()).

#include "../TextFit.h"
#include <string.h>

class SosAlarm {
public:
  static const uint32_t QUIET_MS = 30UL * 60000UL;   // since the key; a repeat keeps it going
  static const int SLOTS = 4;

  // Should this one ring? (`name`: whose; a repeat of one already answered: no.)
  bool shouldRing(const char* name, uint32_t now) {
    int taken = 0;
    for (Entry& e : _e) {
      if (!e.name[0]) continue;
      if (now - e.at >= QUIET_MS) { e.name[0] = '\0'; continue; }
      if (!strcmp(e.name, cut(name).s)) { e.at = now; return false; }
      taken++;
    }
    return taken < SLOTS;
  }
  void rang(const char* name) { strcpy(_ringing, cut(name).s); }
  bool isFor(const char* name) const { return !strcmp(_ringing, cut(name).s); }
  // A key: the one that rang last is known about.
  void answered(uint32_t now) {
    for (Entry& e : _e)
      if (!e.name[0]) { textfit::copy(e.name, sizeof(e.name), _ringing); e.at = now; return; }
  }
  // They are safe: another SOS of theirs is a new one.
  void ended(const char* name) {
    for (Entry& e : _e) if (!strcmp(e.name, cut(name).s)) e.name[0] = '\0';
  }

private:
  struct Name { char s[32]; };
  static Name cut(const char* name) { Name n; textfit::copy(n.s, sizeof(n.s), name && *name ? name : "?"); return n; }
  struct Entry { char name[32]; uint32_t at; };
  Entry _e[SLOTS] = {};
  char  _ringing[32] = "";
};
