#pragma once
// The hardware test's line (-D SOLO_HWTEST only): what ui-new's Tools ›
// Hardware test (HwTestScreen.h) and the CLI's `hwcheck` report. The parts a
// person must judge (keys, light, sound, vibration, LED) come from the last
// run of the screen; the rest is checked here, each time it is asked:
//   gps   "-" not in the build, "none" not heard, "<n>sat" heard (", fix")
//   sens  the sensors that answered on the bus
//   fs    a file written, read back and removed: per filesystem "ok", "w!"
//         (not written), "r!" (read back wrong)
//   batt  the battery's mV
// Included by a frontend after DataStore and the sensors (ui-new's UITask.cpp).

#ifdef SOLO_HWTEST

#include <string.h>
#include <stdio.h>

namespace hwcheck {

enum : uint8_t { NO = 0, YES = 1, NONE = 2 };
static inline char mark(uint8_t a) { return a == YES ? 'y' : a == NO ? 'n' : '-'; }

// The screen's part of the line, from its last run ("" before one).
static inline char* manualRef() { static char m[80] = ""; return m; }
static inline void setManual(const char* s) { strncpy(manualRef(), s, 79); manualRef()[79] = '\0'; }

// One filesystem: a file written, read back and removed.
static inline const char* fsCheck(DataStore& store, FILESYSTEM* fs) {
  static const char* PATH = "/hwtest.tmp";
  uint8_t buf[256], back[256];
  for (int i = 0; i < (int)sizeof(buf); i++) buf[i] = (uint8_t)(i * 7 + 3);
  File f = DataStore::openWrite(fs, PATH);
  if (!f) return "w!";
  const size_t put = f.write(buf, sizeof(buf));
  f.close();
  if (put != sizeof(buf)) { store.removeFile(fs, PATH); return "w!"; }
  File r = DataStore::openRead(fs, PATH);
  if (!r) { store.removeFile(fs, PATH); return "r!"; }
  const int got = r.read(back, sizeof(back));
  r.close();
  store.removeFile(fs, PATH);
  return got == (int)sizeof(back) && memcmp(buf, back, sizeof(buf)) == 0 ? "ok" : "r!";
}

// The automatic part: "gps .. sens .. fs .. batt ..". lpp: the sensors as
// querySensors(TELEM_PERM_ENVIRONMENT) gave them (the caller takes the bus).
static inline void autoPart(char* out, int n, SensorManager& sm, const uint8_t* lpp, uint8_t lpp_len,
                            DataStore* store, uint16_t batt_mv) {
  int o = 0;
#if ENV_INCLUDE_GPS
  LocationProvider* loc = sm.getLocationProvider();
  if (!loc || !sm.isGPSDetected()) o += snprintf(out + o, n - o, "gps none");
  else o += snprintf(out + o, n - o, "gps %ldsat%s", loc->satellitesCount(), loc->isValid() ? ",fix" : "");
#else
  o += snprintf(out + o, n - o, "gps -");
#endif
  {
    uint8_t chans[16];
    int nc = 0;
    LPPReader r(lpp, lpp_len);
    uint8_t ch, type;
    while (r.readHeader(ch, type)) {
      bool seen = false;
      for (int i = 0; i < nc; i++) if (chans[i] == ch) seen = true;
      if (!seen && nc < 16) chans[nc++] = ch;
      r.skipData(type);
    }
    if (o < n) o += snprintf(out + o, n - o, " sens %d", nc);
  }
  if (store && o < n) {
    o += snprintf(out + o, n - o, " fs %s", fsCheck(*store, store->getPrimaryFS()));
    if (store->getSecondaryFS() && o < n) o += snprintf(out + o, n - o, "/%s", fsCheck(*store, store->getSecondaryFS()));
  }
  if (o < n) snprintf(out + o, n - o, " batt %u", (unsigned)batt_mv);
}

}  // namespace hwcheck

#endif  // SOLO_HWTEST
