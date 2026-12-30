#pragma once
// Test hooks for tools/hwtest.py: CLI commands that drive a device at a desk
// the way its user would outdoors. Only in a build with -D SOLO_TEST_HOOKS
// (hwtest.py --flash makes one, in a build directory of its own); a release
// has none of this, so nothing here is reachable over Bluetooth on a device
// people carry. `ver` says "+test" on such a build.
//
//   fakegps <lat>,<lon>[,<alt m>]  a fix there, as the GPS would give it:
//                              every screen, the trail and the route guide see it
//   fakegps off                the real receiver again
//   guide                      the route guide, "> state,slot,left m,off m,label"
//                              (state 0 off, 1 on route, 2 off route, 3 finished)
//   target <lat>,<lon>|off     the Locator's target a spot there (RAM: not saved), or none
//   compass.view               Tools › Compass as its screens show it (ui-core/CompassView.h):
//                              "> <status>,<heading>,<from compass>,<goal>,<goal deg>,<goal m>,
//                              <turn>|<turn text>|<source>" (status: compassview::Status);
//                              not "compass", the magnetometer's own command on a board with one
//   follow <slot> [reversed]   follow a planned route, as Routes > Follow does
//   follow off                 stop following
//   guidesave <ms>             the guide saves progress at most this often (2 min; till a restart)
//   trackback                  Track back: the trail walked backwards, as Trail > Track back
//   trail on|off|clear         record the trail, stop, empty it (as Trail's own actions)
//   trail save|load [1]        Trail > Save / Load (1: the older): "> <SavedTrails::Result>"
//   trail drop                 the newest saved one deleted, the older back in its place
//   trail                      "> <recording 0/1>,<points>"
//   hang                       the loop stuck from its next pass (the watchdog's test)
//   boot                       "> <why the device last started>,-" (the L2's: with its last crash)
//   room                       the bulk FS's room counted: "> <bytes>,<ms>,<bytes kept>,<ms>,<used blocks>"
//                              (DataStore::bulkRoom(): counted whole, then as kept)
//   usb [clear]                the USB serial's frames since boot (or the last clear):
//                              "> <sent>,<cut at the 300 ms limit>,<over 50 ms>,<longest ms>"
//   mem                        "> <free heap>,<total>,<stack free>,<uptime s>" (0: unknown;
//                              an ESP32's internal RAM, not its PSRAM)
//   lastdm                     the newest direct message, "> <in/out>,<prefix hex>,<ack 0-3>,<text>"
//   lastch                     the newest channel post, "> <channel>,<text>"
//   unread <channel> <n>       that many of the channel's newest left unread, "> <unread>"
//   loops                      since the last ask: "> <loop passes a second>,<busy %>,<seconds>"
//   rxps [0|1|2]               RX power save off / for every node / for v1.16+ only, as the
//                              radio runs it (not saved); alone: "> <set>,<armed>,<asleep %>,
//                              <watchdog soft>,<hard>,<packets received>"
//   txpre <symbols>            send with this preamble (an older node's 16) until the radio is set again
//   path open <key hex>        the path editor (ui-core/PathEditor.h) on a contact, named by its
//                              key's first bytes, as Nodes > Path opens it
//   path                       the editor as its screen shows it, poll()ed first as the screen's
//                              pass does: "> <state>,<fail>,<hops>,<to node>,<edited>,<stored>,
//                              <pinned>,<too long>,<can save>,<trace width>,<links>,<reached>|
//                              <hop name>;<hop name>..." (state and fail: PathEditor's enums)
//   path add <key hex>|rm <i>|up <i>|down <i>|clear   the list, as the screen edits it
//   path tonode|pin 0|1        trace on to the node / keep the route
//   path trace|probe|stop|save
//   path link <k>              link k of the last result, "> <out SNR x4>,<back SNR x4>"
//   path disc <tries>|stop     path discovery; alone: "> <discovering>,<waiting>,<try>,<done>,
//                              <answered>,<failed>,<next in s>,<routes found>"
//   path found <i>             "> <times>,<out hops>,<back hops>|<out>|<back as a route>"
//   path use <i> [back]        route i (or its way back turned round) into the list
//   admin start <key hex>      remote admin (ui-core/AdminSession.h) of a contact, as Tools > Admin
//                              opens it; then admin login <password>|run <tab> <row>|set <text>|
//                              value <v>|step <dir>|send|cancel|end, as its screen drives it
//   admin                      "> <state>,<outcome>,<value>,<freq>,<bw>,<sf>,<cr>|<text>|<reply>",
//                              the outcome taken as the screen takes it (AdminSession's enums)
//   nearby <filter> <sort> <row> [lat,lon]   the Nearby list (ui-core/NearbyModel.h) built as its
//                              screen builds it -- filter and sort its enums, a rank origin
//                              optional: "> <rows>|<name>,<type>,<dist m or -1>,<fav>,<live>,
//                              <verified>,<sos>,<contact>,<has key>,<has prefix>,<advert hops
//                              or -1>,<hops away, as listed, or -1>" for that row
//   gpx <file> [max points]    (the sim) a GPX file imported into a route slot as the L2 imports
//                              one off its card (ui-core/GpxImport.h): "> <result>,<slot>,<points>,
//                              <heights 0/1>,<stray dm>,<name>" (result: gpximport::Result)
//   fstree <0|1>               (nRF52) a tree of folders and files made on the primary (0) or
//                              secondary (1) filesystem, then removed by rmdir_r: "> <blocks
//                              before>,<with the tree>,<after>,<rmdir refused 0/1>,<gone 0/1>"
//   fsinfo                     (nRF52) "> <InternalFS at boot: 0 mounted, 1 moved from the
//                              legacy area, 2 formatted>,<block size>,<blocks>"
//   fsmove                     (nRF52, INTERNAL_FS_ADDR) InternalFS's files copied into the legacy
//                              area, its own area erased and a restart, no reply: they are moved
//                              from there again. "Error, ...": not copied, nothing erased
//   fscat <0|1> <offset> <path>  (nRF52) up to 48 bytes of a file: "> <size>,<hex>"
//   legacyw erase|<offset> <hex>  (nRF52, INTERNAL_FS_ADDR) the legacy area erased, or words
//                              written into it (tests the move from a littlefs 1 image)
//   fsls <0|1> <i>             (nRF52) entry i of the filesystem, depth first: "> <path>,<size>,
//                              <dir 0/1>", or "> end"
//   fscut <n> move|prefs|file0|file1  (nRF52) a restart just before the n-th flash operation
//                              (0: none) of the move from the legacy area, 8 settings saves, or
//                              8 saves of a test file /cut on filesystem 0/1, as a power cut
//                              between two would leave the flash. Not reached: "> <operations>"
//   fscheck <0|1>              (nRF52) /cut on that filesystem: "> <seq>,<only the temp file
//                              0/1>", "> none", "> bad" (damaged)
//   fsrm <0|1> <path>          (nRF52) a file removed: "> 1", or "> 0" when there was none
//   lfsbench <kb> <contacts>   (nRF52) an ExtraFS-like filesystem (CustomLFS2, 128-byte blocks
//                              through the page cache) formatted on the <kb> of free flash just
//                              below 0xD4000, past the app: /adv_blobs (100 x 190 B, 20 under
//                              96 KB) and
//                              /channels3 written, then a contacts save as DataStore's (records
//                              to a temp file, renamed over), 20 advert blob updates, mounted
//                              again and read back: "> <page rewrite ms>,<save ms>,<blob avg
//                              ms>,<blob worst ms>,<page writes in the save>,<read back 0/1>".
//                              The area is erased after. Feeds the watchdog itself.
//   contactsbench <kb> <contacts>  (nRF52) the same area, the blobs in DataStore's files of 10
//                              and /channels3, then the DataStore's own
//                              contacts: a /contacts3 as a firmware before 2.5.1 left it, moved
//                              by a save to the files of 25 (last first, /contacts3 cut back),
//                              one contact changed and saved, mounted again and loaded: "> <move
//                              ms>,<one change ms>,<files>,</contacts3 gone 0/1>,<blocks used>,
//                              <blocks>,<all loaded as saved 0/1>,<6 advert blobs replaced with
//                              the list full 0/1>,<the first ms (it reads the ring's index)>,
//                              <the slowest of the other 5 ms>,<the most page writes one of
//                              them took>,<the one change's page writes>"
//   reccut init|<n>|check|end  (nRF52, QSPI) RecordFiles cut by a restart (power cut): init
//                              formats the area below 0xD4000 and saves 15 records; <n> runs
//                              the next step (a save, or a write of one record) with a restart
//                              before its n-th flash operation (0: none), "> <operations>" if
//                              not reached; check: "> ok,<generation>,<files of the step's
//                              result, the old ones after>,<records>" or "> bad,..."; end
//                              erases the area and the journal
//   contactslegacy             (nRF52) the contacts' files of 25 put back together as the one
//                              /contacts3 a firmware before 2.5.1 kept (its files removed), as
//                              after an update: "> <records>". A restart then loads it.
//   contactssave               (nRF52) the contacts saved now, as the lazy write saves them:
//                              "> <ms>,<files>,</contacts3 still there 0/1>"
//
// The frontends add their own (ui-new/UITask.cpp: ui, btn down|up, screen on|off;
// ui-lvgl/SettingsPages.h: ui, screen on|off, and on the L2 sdbench -- the SD card's
// read speed, SdBench.h). The keys, the one button's gestures and the L2's tap and
// swipe are in every build (the configurator's live view): UITask::remoteInput().

#ifdef SOLO_TEST_HOOKS
#include <helpers/sensors/EnvironmentSensorManager.h>
#include <helpers/Uptime.h>
#include <helpers/DeviceDiag.h>
#include <helpers/Watchdog.h>
#if defined(NRF52_PLATFORM)
  #include <InternalFileSystem.h>
  #include <CustomLFS2.h>
  #include "../RecordFiles.h"
  #include <flash/flash_nrf5x.h>
  #ifdef USE_CC310_HW_CRYPTO
    #include <Adafruit_nRFCrypto.h>
  #endif
#endif
#include <helpers/ArduinoSerialInterface.h>   // g_serial_tx
#ifdef ESP32
  #include <esp_heap_caps.h>
  #include <helpers/esp32/LightSleep.h>
#endif

#include <memory>
#include <new>
#include "NearbyModel.h"
#include "CompassView.h"
#if FEAT_ROUTES && defined(SIM_PLATFORM)
  #include "GpxImport.h"
#endif

extern uint32_t g_loop_passes, g_loop_busy_us;   // main.cpp
extern uint32_t g_loop_slow[8][2], g_loop_slows;
extern volatile bool g_test_hang;
inline uint32_t g_test_nap_until = 0;   // "naps <s>": sleep as on battery till then
#if defined(ESP32) && defined(BLE_PIN_CODE)
extern uint32_t g_ble_gap_ms;   // esp32/SerialBLEInterface.cpp
#endif
const char* testResetReason();

#if defined(NRF52_PLATFORM)
lfs_ssize_t _getLfsUsedBlockCount(FILESYSTEM* fs);   // DataStore.cpp
#endif

namespace testhooks {

// Stands in front of the board's provider: with a fake fix on, the position
// is the fake one; everything else (power, time, the parser) goes through.
class FakeLocation : public LocationProvider {
public:
  LocationProvider* real = nullptr;
  bool on = false;
  long lat = 0, lon = 0, alt_mm = 0;

  long getLatitude() override  { return on ? lat : real->getLatitude(); }
  long getLongitude() override { return on ? lon : real->getLongitude(); }
  long getAltitude() override  { return on ? alt_mm : real->getAltitude(); }
  long satellitesCount() override { return on ? 9 : real->satellitesCount(); }
  long getHDOP() override      { return on ? 9 : real->getHDOP(); }
  bool isValid() override      { return on || real->isValid(); }
  long getTimestamp() override { return real->getTimestamp(); }
  void syncTime() override     { real->syncTime(); }
  bool waitingTimeSync() override { return real->waitingTimeSync(); }
  void sendSentence(const char* s) override { real->sendSentence(s); }
  bool waitFor(const char* p, uint32_t ms) override { return real->waitFor(p, ms); }
  void drain() override  { real->drain(); }
  void reset() override  { real->reset(); }
  void begin() override  { real->begin(); }
  void stop() override   { real->stop(); }
  void loop() override   { real->loop(); }
  bool isActive() override { return real->isActive(); }
  // The GPS's power and cycling are the board's provider's.
  bool isGpsOn() const override { return real->isGpsOn(); }
  void setGpsOn(bool on) override { real->setGpsOn(on); }
  void setGpsPeriod(uint32_t s) override { real->setGpsPeriod(s); }
  uint32_t getGpsPeriod() const override { return real->getGpsPeriod(); }
  void setFirstFixTimeout(uint32_t s) override { real->setFirstFixTimeout(s); }
  uint32_t getFirstFixTimeout() const override { return real->getFirstFixTimeout(); }
  bool startOnce() override { return real->startOnce(); }
  uint32_t getAcquisitionAge() const override { return real->getAcquisitionAge(); }
  bool hasHardwareEnableState() const override { return real->hasHardwareEnableState(); }
  bool isHardwareEnabled() const override { return real->isHardwareEnabled(); }
  bool detect(uint32_t ms) override { return real->detect(ms); }
  GpsGuard* getGuard() override { return real->getGuard(); }
  bool getClockOffset(long& o) override { return real->getClockOffset(o); }
  bool applyTimeNow() override { return real->applyTimeNow(); }
  FixStats getFixStats() const override { return real->getFixStats(); }
  // A fake fix is a fresh one each time it is read: the sensor manager
  // notes a fix by its acquiredAt.
  LastFix getLastFix() const override {
    if (!on) return real->getLastFix();
    LastFix f;
    f.valid = true; f.latitude = lat; f.longitude = lon; f.altitude = alt_mm;
    f.satellites = 9; f.timestamp = real->getTimestamp(); f.acquiredAt = millis(); f.fixMode = 3;
    return f;
  }
  void formatDiagnostics(char* out, size_t n) override {
    if (on) snprintf(out, n, "fake fix (test build)");
    else real->formatDiagnostics(out, n);
  }
};

inline FakeLocation& fake() { static FakeLocation f; return f; }

#if ENV_INCLUDE_GPS && defined(SIM_PLATFORM)
// The sim's sensor manager takes a provider to put in front of its own (the
// native tests, test/test_firmware_*).
inline bool install(SimSensorManager& s) {
  LocationProvider* p = s.getLocationProvider();
  if (p == &fake()) return true;
  fake().real = p;
  s.setLocationFront(&fake());
  return true;
}
#elif ENV_INCLUDE_GPS
// The sensor manager's provider pointer is protected: reached through a
// member pointer named in a derived class, which C++ allows.
struct SensorsPeek : EnvironmentSensorManager {
  static LocationProvider* EnvironmentSensorManager::* loc() { return &SensorsPeek::_location; }
};

// Puts the fake in front of the board's provider (once); false with no GPS.
inline bool install(EnvironmentSensorManager& s) {
  LocationProvider*& p = s.*SensorsPeek::loc();
  if (p == &fake()) return true;
  if (!p) return false;
  fake().real = p;
  p = &fake();
  return true;
}
#else
inline bool install(SensorManager&) { return false; }   // a board with no GPS (the C6, the Sharp)
#endif

// The board's own provider, for code that needs its concrete type (the sky view).
inline LocationProvider* real(LocationProvider* p) { return p == &fake() ? fake().real : p; }

// A contact by the first bytes of its key, written in hex; null if none.
inline ContactInfo* contactByHex(const char* hex) {
  uint8_t key[PUB_KEY_SIZE];
  int len = 0;
  while (len < PUB_KEY_SIZE && isxdigit((unsigned char)hex[0]) && isxdigit((unsigned char)hex[1])) {
    char b[3] = { hex[0], hex[1], 0 };
    key[len++] = (uint8_t)strtoul(b, nullptr, 16);
    hex += 2;
  }
  return len && (*hex == '\0' || *hex == ' ') ? the_mesh.lookupContactByPubKey(key, len) : nullptr;
}

// "admin ...": the remote admin session, driven as its screen drives it.
inline void adminCmd(AdminSession& s, const char* a, char* reply, int n) {
  auto ok = [&](bool b, const char* err) { snprintf(reply, n, b ? "OK" : "Error, %s", err); };
  int tab = 0, row = 0, d = 0;
  float v = 0;
  if (!*a) {
    const AdminSession::Outcome o = s.take();
    snprintf(reply, n, "> %d,%d,%g,%.3f,%g,%d,%d|%s|%s", (int)s.state(), (int)o, s.value, s.radio_freq, s.radio_bw,
             (int)s.radio_sf, (int)s.radio_cr, s.text(), s.reply());
    return;
  }
  if (!strncmp(a, "start ", 6)) {
    ContactInfo* c = contactByHex(a + 6);
    if (c) s.start(*c);
    return ok(c != nullptr, "no such contact");
  }
  if (!strncmp(a, "login ", 6)) return ok(s.login(a + 6), "not sent");
  if (sscanf(a, "run %d %d", &tab, &row) == 2) {
    if (tab < 0 || tab >= admin::TAB_COUNT || row < 0 || row >= admin::rowCount(tab)) return ok(false, "no such field");
    return ok(s.run(admin::field(tab, row)), "not ready");
  }
  if (!strncmp(a, "set ", 4)) return ok(s.sendSet(a + 4), "not sent");
  if (sscanf(a, "value %f", &v) == 1) { s.value = v; return ok(true, ""); }
  if (sscanf(a, "step %d", &d) == 1) { s.stepValue(d); return ok(true, ""); }
  if (!strcmp(a, "send")) return ok(s.sendValue(), "not sent");
  if (!strcmp(a, "cancel")) { s.cancelWait(); return ok(true, ""); }
  if (!strcmp(a, "end")) { s.end(); return ok(true, ""); }
  ok(false, "admin start|login|run|set|value|step|send|cancel|end");
}

// "path ...": the path editor, driven as its screen drives it.
inline void pathCmd(PathEditor& r, const char* a, char* reply, int n) {
  auto ok = [&](bool b, const char* err) { snprintf(reply, n, b ? "OK" : "Error, %s", err); };
  if (!*a) {
    r.poll();
    int o = snprintf(reply, n, "> %d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d|", (int)r.state(), (int)r.failure(), r.count(),
                     (int)r.toNode(), (int)r.edited(), (int)r.hasStoredPath(), (int)r.pinned(), (int)r.tooLong(),
                     (int)r.canSave(), (int)r.traceWidth(), r.links(), r.reached());
    for (int i = 0; i < r.count() && o < n; i++) o += snprintf(reply + o, n - o, "%s%s", i ? ";" : "", r.hop(i).name);
    return;
  }
  int i = 0, d = 0;
  if (!strncmp(a, "open ", 5)) {
    ContactInfo* c = contactByHex(a + 5);
    return ok(c && r.open(c->id.pub_key), "no such contact");
  }
  if (!strncmp(a, "add ", 4)) {
    ContactInfo* c = contactByHex(a + 4);
    return ok(c && r.addRepeater(c->id.pub_key), "not added");
  }
  if (sscanf(a, "rm %d", &i) == 1) { r.remove(i); return ok(true, ""); }
  if (sscanf(a, "up %d", &i) == 1) return ok(r.move(i, -1), "can't move");
  if (sscanf(a, "down %d", &i) == 1) return ok(r.move(i, 1), "can't move");
  if (!strcmp(a, "clear")) { r.clear(); return ok(true, ""); }
  if (sscanf(a, "tonode %d", &d) == 1) { r.setToNode(d != 0); return ok(true, ""); }
  if (sscanf(a, "pin %d", &d) == 1) { snprintf(reply, n, "> %d", (int)r.setPinned(d != 0)); return; }
  if (!strcmp(a, "trace")) return ok(r.trace(), "not sent");
  if (!strcmp(a, "probe")) return ok(r.probe(), "not sent");
  if (!strcmp(a, "stop")) { r.cancelTrace(); return ok(true, ""); }
  if (!strcmp(a, "save")) return ok(r.save(), "not saved");
  if (sscanf(a, "link %d", &i) == 1) {
    int16_t out = 0, back = 0;
    if (!r.linkSnrX4(i, out, back)) return ok(false, "no such link");
    snprintf(reply, n, "> %d,%d", out, back);
    return;
  }
  if (!strcmp(a, "disc")) {
    snprintf(reply, n, "> %d,%d,%d,%d,%d,%d,%d,%d", (int)r.discovering(), (int)r.discoverWaiting(), r.discoverTry(),
             r.discoverDone(), r.discoverAnswered(), (int)r.discoverFailed(), r.discoverNextIn(), r.foundCount());
    return;
  }
  if (!strcmp(a, "disc stop")) { r.stopDiscover(); return ok(true, ""); }
  if (sscanf(a, "disc %d", &d) == 1) return ok(r.discover(d), "not sent");
  if (sscanf(a, "found %d", &i) == 1) {
    if (i < 0 || i >= r.foundCount()) return ok(false, "no such route");
    const PathEditor::Found& f = r.found(i);
    char out[64], back[64];
    r.foundText(i, false, out, sizeof(out));
    r.foundText(i, true, back, sizeof(back), true);
    snprintf(reply, n, "> %d,%d,%d|%s|%s", f.times, PathEditor::foundHops(f, false), PathEditor::foundHops(f, true), out, back);
    return;
  }
  if (sscanf(a, "use %d", &i) == 1) return ok(r.useFound(i, strstr(a, " back") != nullptr), "no such route");
  ok(false, "path open|add|rm|up|down|clear|tonode|pin|trace|probe|stop|save|link|disc|found|use");
}

#if defined(NRF52_PLATFORM) && LFS_VERSION >= 0x00020000
// "fstree": rmdir_r on a tree three folders deep, each with a file too big to
// be inline. Blocks in use back where they were shows nothing was left behind
// (littlefs 1's patched lfs_remove() left a folder's entries as orphans).
inline void fstreeCmd(bool second, char* reply, int n) {
  DataStore* ds = the_mesh.getDataStore();
  FILESYSTEM* fs = ds ? (second ? ds->getSecondaryFS() : ds->getPrimaryFS()) : nullptr;
  if (!fs) { snprintf(reply, n, "Error, no such filesystem"); return; }
  auto used = [fs]() { fs->_lockFS(); lfs_ssize_t u = lfs_fs_size(fs->_getFS()); fs->_unlockFS(); return (long)u; };
  const long before = used();
  static const char* const files[] = { "/fstree/f", "/fstree/a/f", "/fstree/a/b/f", "/fstree/a/b/g" };
  uint8_t buf[64];
  for (int i = 0; i < (int)sizeof(buf); i++) buf[i] = (uint8_t)i;
  bool made = fs->mkdir("/fstree/a/b");
  for (const char* f : files) {
    File w = fs->open(f, FILE_O_WRITE);
    if (!w) { made = false; continue; }
    for (int k = 0; k < 20; k++) w.write(buf, sizeof(buf));   // 1280 bytes
    w.close();
  }
  const long with = used();
  const bool refused = !fs->rmdir("/fstree");
  const bool removed = fs->rmdir_r("/fstree") && !fs->exists("/fstree");
  if (!made) { snprintf(reply, n, "Error, tree not made"); return; }
  snprintf(reply, n, "> %ld,%ld,%ld,%d,%d", before, with, used(), (int)refused, (int)removed);
}
#endif
#if defined(NRF52_PLATFORM) && LFS_VERSION >= 0x00020000
// "fscut", "fscheck": power cuts. /cut is saved as DataStore saves its files (a
// temp file, the old one removed, the temp renamed), each time with a new
// sequence number and length; its header carries a sum of the rest.
struct CutHdr { uint32_t magic, seq, len, sum; };
static const uint32_t CUT_MAGIC = 0x31545543;   // "CUT1"
inline uint8_t cutByte(uint32_t seq, uint32_t i) { return (uint8_t)(seq * 31u + i * 7u + (i >> 8)); }
inline uint32_t cutLen(uint32_t seq) { return 200u + (seq * 2654435761u) % 9000u; }

inline bool cutWrite(FILESYSTEM* fs, uint32_t seq) {
  const uint32_t len = cutLen(seq);
  CutHdr h = { CUT_MAGIC, seq, len, 0 };
  for (uint32_t i = 0; i < len; i++) h.sum = (h.sum ^ cutByte(seq, i)) * 16777619u;
  fs->remove("/cut.tmp");
  File f = fs->open("/cut.tmp", FILE_O_WRITE);
  if (!f) return false;
  bool ok = f.write((const uint8_t*)&h, sizeof(h)) == sizeof(h);
  uint8_t buf[64];
  for (uint32_t i = 0; ok && i < len; i += sizeof(buf)) {
    const uint32_t k = len - i < sizeof(buf) ? len - i : sizeof(buf);
    for (uint32_t j = 0; j < k; j++) buf[j] = cutByte(seq, i + j);
    ok = f.write(buf, k) == k;
  }
  f.close();
  if (!ok) return false;
  fs->remove("/cut");
  return fs->rename("/cut.tmp", "/cut");
}

// The sequence number of a whole /cut, -1 none, -2 damaged.
inline long cutRead(FILESYSTEM* fs, const char* path) {
  File f = fs->open(path, FILE_O_READ);
  if (!f) return -1;
  CutHdr h;
  bool ok = f.read((uint8_t*)&h, sizeof(h)) == (int)sizeof(h) && h.magic == CUT_MAGIC &&
            h.len == cutLen(h.seq) && f.size() == sizeof(h) + h.len;
  uint32_t sum = 0;
  uint8_t buf[64];
  for (uint32_t i = 0; ok && i < h.len; i += sizeof(buf)) {
    const uint32_t k = h.len - i < sizeof(buf) ? h.len - i : sizeof(buf);
    ok = f.read(buf, k) == (int)k;
    for (uint32_t j = 0; ok && j < k; j++) {
      ok = buf[j] == cutByte(h.seq, i + j);
      sum = (sum ^ buf[j]) * 16777619u;
    }
  }
  f.close();
  return ok && sum == h.sum ? (long)h.seq : -2;
}

inline FILESYSTEM* cutFs(int which) {
  DataStore* ds = the_mesh.getDataStore();
  return ds ? (which ? ds->getSecondaryFS() : ds->getPrimaryFS()) : nullptr;
}

// "> <seq>,<0: /cut, 1: only /cut.tmp (cut between the remove and the rename)>",
// "> none", "> bad". /cut there must be whole: littlefs commits a file whole.
inline void fscheckCmd(int which, char* reply, int n) {
  FILESYSTEM* fs = cutFs(which);
  if (!fs) { snprintf(reply, n, "Error, no such filesystem"); return; }
  long seq = cutRead(fs, "/cut");
  int from_tmp = 0;
  if (seq == -1) { seq = cutRead(fs, "/cut.tmp"); from_tmp = 1; }
  if (seq == -1) snprintf(reply, n, "> none");
  else if (seq < 0) snprintf(reply, n, "> bad");
  else snprintf(reply, n, "> %ld,%d", seq, from_tmp);
}

// A restart just before the n-th flash operation (n 0: none) of: the move from
// the legacy area (the own area erased first), 8 settings saves, or 8 saves of
// /cut on filesystem 0 or 1. Not reached: "> <operations it took>".
inline void fscutCmd(const char* a, char* reply, int n) {
  long cut = 0;
  char what[8] = "";
  if (sscanf(a, "%ld %7s", &cut, what) != 2) { snprintf(reply, n, "Error, fscut <n> move|prefs|file0|file1"); return; }
  const bool move = !strcmp(what, "move"), prefs = !strcmp(what, "prefs");
  FILESYSTEM* fs = !strcmp(what, "file0") ? cutFs(0) : !strcmp(what, "file1") ? cutFs(1) : nullptr;
  if (!move && !prefs && !fs) { snprintf(reply, n, "Error, fscut <n> move|prefs|file0|file1"); return; }
  if (move && (!InternalFS.copyToLegacy() || !InternalFS.eraseOwnArea())) { snprintf(reply, n, "Error, not copied, or no own area"); return; }
  long seq = fs ? cutRead(fs, "/cut") : 0;
  if (fs && seq < 0) seq = cutRead(fs, "/cut.tmp");
  const uint32_t ops0 = flash_nrf5x_ops;
  flash_nrf5x_cut_in = cut > 0 ? cut : -1;
  bool ok = true;
  if (move) ok = InternalFS.begin();
  else if (prefs) for (int i = 0; i < 8; i++) the_mesh.savePrefs();
  else for (int i = 0; i < 8 && ok; i++) ok = cutWrite(fs, (uint32_t)(seq < 0 ? 0 : seq) + 1 + i);
  flash_nrf5x_cut_in = -1;
  if (!ok) { snprintf(reply, n, "Error, failed"); return; }
  snprintf(reply, n, "> %lu", (unsigned long)(flash_nrf5x_ops - ops0));
}
#endif

#if defined(NRF52_PLATFORM) && LFS_VERSION >= 0x00020000
extern "C" uint32_t __etext, __data_start__, __data_end__;
// "lfsbench": what a contacts save and an advert cost on a 128-byte-block
// filesystem (the ExtraFS boards'), on this chip, with the SoftDevice running.
inline void lfsbenchCmd(const char* a, char* reply, int n) {
  unsigned kb = 0, contacts = 0;
  if (sscanf(a, "%u %u", &kb, &contacts) != 2 || kb < 24 || contacts == 0) { snprintf(reply, n, "Error, lfsbench <kb, 24 or more> <contacts>"); return; }
  const uint32_t app_end = (uint32_t)&__etext + ((uint32_t)&__data_end__ - (uint32_t)&__data_start__);
  const uint32_t top = 0xD4000, base = top - kb * 1024;
  if (base % 4096 || base < ((app_end + 4095) & ~4095u)) { snprintf(reply, n, "Error, only %lu KB free below 0xD4000", (unsigned long)((top - ((app_end + 4095) & ~4095u)) / 1024)); return; }
  auto feed = []() { watchdog::feed(); };
  const int nblobs = kb >= 96 ? 100 : 20;
  // a page rewrite as the cache does it: erase, then the 4 KB programmed
  // (on the heap for the run only: 4 KB of RAM is a lot on the nRF52)
  uint8_t* page = (uint8_t*)malloc(4096);
  if (!page) { snprintf(reply, n, "Error, no 4 KB of heap"); return; }
  memset(page, 0xA5, 4096);
  uint32_t t0 = millis();
  for (int i = 0; i < 8; i++) { flash_nrf5x_erase_page(base); flash_nrf5x_program(base, page, 4096); feed(); }
  const uint32_t rewrite_ms = (millis() - t0) / 8;
  free(page);
  CustomLFS2* fs = new CustomLFS2(base, kb * 1024, 128);
  bool ok = fs && fs->formatRegion() && fs->begin();
  auto record = [](uint32_t i, int part, uint8_t* b, int len) { for (int k = 0; k < len; k++) b[k] = (uint8_t)(i * 31 + part * 7 + k); };
  static const int parts[] = { 32, 32, 1, 1, 1, 4, 1, 4, 64, 4, 4, 4 };
  uint8_t buf[192];
  if (ok) {
    File f = fs->open("/adv_blobs", FILE_O_WRITE);
    memset(buf, 0, sizeof(buf));
    for (int i = 0; f && i < nblobs; i++) { f.write(buf, 190); feed(); }
    if (f) f.close();
    f = fs->open("/channels3", FILE_O_WRITE);
    for (int i = 0; f && i < 40; i++) f.write(buf, 68);
    if (f) f.close();
  }
  uint32_t save_ms = 0, ops0 = flash_nrf5x_ops, save_ops = 0;
  if (ok) {
    t0 = millis();
    fs->remove("/contacts3.tmp");
    File f = fs->open("/contacts3.tmp", FILE_O_WRITE);
    for (uint32_t i = 0; f && ok && i < contacts; i++) {
      for (int p = 0; p < 12 && ok; p++) { record(i, p, buf, parts[p]); ok = f.write(buf, parts[p]) == (size_t)parts[p]; }
      feed();
    }
    if (f) f.close(); else ok = false;
    ok = ok && fs->rename("/contacts3.tmp", "/contacts3");
    save_ms = millis() - t0;
    save_ops = flash_nrf5x_ops - ops0;
  }
  uint32_t blob_sum = 0, blob_max = 0;
  for (int i = 0; ok && i < 20; i++) {
    t0 = millis();
    File f = fs->open("/adv_blobs", FILE_O_WRITE);
    if (!f) { ok = false; break; }
    f.seek((uint32_t)((i * 37) % nblobs) * 190);
    memset(buf, i + 1, 190);
    f.write(buf, 190);
    f.close();
    const uint32_t d = millis() - t0;
    blob_sum += d; if (d > blob_max) blob_max = d;
    feed();
  }
  bool back = false;
  if (ok) {
    fs->end();
    back = fs->begin();
    File f = back ? fs->open("/contacts3", FILE_O_READ) : File(*fs);
    back = back && f && f.size() == contacts * 152;
    uint8_t want[64];
    for (uint32_t i = 0; back && i < contacts; i++)
      for (int p = 0; p < 12 && back; p++) {
        record(i, p, want, parts[p]);
        back = f.read(buf, parts[p]) == parts[p] && memcmp(buf, want, parts[p]) == 0;
      }
    if (f) f.close();
    fs->end();
  }
  for (uint32_t p = base; p < top; p += 4096) { flash_nrf5x_erase_page(p); feed(); }
  delete fs;
  if (!ok) { snprintf(reply, n, "Error, failed (rewrite %lu ms)", (unsigned long)rewrite_ms); return; }
  snprintf(reply, n, "> %lu,%lu,%lu,%lu,%lu,%d", (unsigned long)rewrite_ms, (unsigned long)save_ms,
           (unsigned long)(blob_sum / 20), (unsigned long)blob_max, (unsigned long)save_ops, back ? 1 : 0);
}
#endif

#if defined(NRF52_PLATFORM) && LFS_VERSION >= 0x00020000
// "contactsbench": the contacts list of contacts contacts, made up, for the DataStore.
struct BenchContacts : DataStoreHost {
  uint32_t count = 0, changed = 0xFFFFFFFF, loaded = 0;
  bool all_same = true;
  static void make(uint32_t i, ContactInfo& c, uint32_t bump) {
    memset(&c, 0, sizeof(c));
    uint8_t key[32];
    for (int b = 0; b < 32; b++) key[b] = (uint8_t)(i * 7 + b + 1);
    key[0] = (uint8_t)i; key[1] = (uint8_t)(i >> 8);
    c.id = mesh::Identity(key);
    snprintf(c.name, sizeof(c.name), "bench %lu", (unsigned long)i);
    c.type = ADV_TYPE_CHAT;
    c.out_path_len = OUT_PATH_UNKNOWN;
    c.lastmod = 1000 + i + bump;
  }
  bool getContactForSave(uint32_t idx, ContactInfo& c) override {
    if (idx >= count) return false;
    make(idx, c, idx == changed ? 7 : 0);
    return true;
  }
  bool onContactLoaded(const ContactInfo& c) override {
    ContactInfo want;
    make(loaded, want, loaded == changed ? 7 : 0);
    all_same = all_same && !memcmp(c.id.pub_key, want.id.pub_key, 32) && !strcmp(c.name, want.name) && c.lastmod == want.lastmod;
    loaded++;
    return true;
  }
  bool onChannelLoaded(uint8_t, const ChannelDetails&) override { return true; }
  bool getChannelForSave(uint8_t, ChannelDetails&) override { return false; }
};

inline void contactsbenchCmd(const char* a, char* reply, int n) {
  unsigned kb = 0, contacts = 0;
  if (sscanf(a, "%u %u", &kb, &contacts) != 2 || kb < 24 || contacts == 0) { snprintf(reply, n, "Error, contactsbench <kb, 24 or more> <contacts>"); return; }
  const uint32_t app_end = (uint32_t)&__etext + ((uint32_t)&__data_end__ - (uint32_t)&__data_start__);
  const uint32_t top = 0xD4000, base = top - kb * 1024;
  if (base % 4096 || base < ((app_end + 4095) & ~4095u)) { snprintf(reply, n, "Error, only %lu KB free below 0xD4000", (unsigned long)((top - ((app_end + 4095) & ~4095u)) / 1024)); return; }
  auto feed = []() { watchdog::feed(); };
  const int nblobs = kb >= 96 ? 100 : 20;
  CustomLFS2* fs = new CustomLFS2(base, kb * 1024, 128);
  bool ok = fs && fs->formatRegion() && fs->begin();
  uint8_t buf[192];
  memset(buf, 0, sizeof(buf));
  // the advert blobs as DataStore keeps them: 10 records to a file (its
  // BlobRec: timestamp, 7 bytes of key, length, the packet; 180 bytes), each
  // a key of its own
  static const int BLOB_REC = 180;
  auto blobKey = [](int i, uint8_t* key) { for (int b = 0; b < 32; b++) key[b] = (uint8_t)(0xB0 + i * 3 + b); };
  for (int k = 0; ok && k * 10 < nblobs; k++) {
    char path[24];
    snprintf(path, sizeof(path), "/adv_blobs_%d", k);
    File f = fs->open(path, FILE_O_WRITE);
    for (int i = k * 10; f && ok && i < nblobs && i < k * 10 + 10; i++) {
      uint8_t r[BLOB_REC], key[32];
      memset(r, 0, sizeof(r));
      const uint32_t ts = 1000 + i;
      memcpy(r, &ts, 4);
      blobKey(i, key);
      memcpy(r + 4, key, 7);
      r[11] = 166;
      ok = f.write(r, sizeof(r)) == sizeof(r);
    }
    if (f) f.close(); else ok = false;
    feed();
  }
  if (ok) {
    File f = fs->open("/channels3", FILE_O_WRITE);
    for (int i = 0; f && i < 40; i++) f.write(buf, 68);
    if (f) f.close();
  }
  BenchContacts host;
  host.count = contacts;
  // /contacts3 as before: one file, the records one after another
  if (ok) {
    File f = fs->open("/contacts3", FILE_O_WRITE);
    ok = (bool)f;
    ContactInfo c;
    for (uint32_t i = 0; ok && i < contacts; i++) {
      host.getContactForSave(i, c);
      // DataStore's record: what packContact() writes
      uint8_t r[152], *p = r;
      memcpy(p, c.id.pub_key, 32); p += 32; memcpy(p, c.name, 32); p += 32;
      *p++ = c.type; *p++ = c.flags; *p++ = 0; memcpy(p, &c.sync_since, 4); p += 4; *p++ = c.out_path_len;
      memcpy(p, &c.last_advert_timestamp, 4); p += 4; memcpy(p, c.out_path, 64); p += 64;
      memcpy(p, &c.lastmod, 4); p += 4; memcpy(p, &c.gps_lat, 4); p += 4; memcpy(p, &c.gps_lon, 4);
      ok = f.write(r, sizeof(r)) == sizeof(r);
      feed();
    }
    if (f) f.close();
  }
  uint32_t move_ms = 0, change_ms = 0, files = 0, used = 0, blocks = 0, blob_first = 0, blob_ms = 0, blob_ops = 0, change_ops = 0;
  bool legacy_gone = false, blobs_ok = true;
  if (ok) {
    DataStore ds(*fs, rtc_clock);
    uint32_t t0 = millis();
    ds.saveContacts(&host);
    move_ms = millis() - t0;
    feed();
    legacy_gone = !fs->exists("/contacts3");
    host.changed = contacts / 2;
    t0 = millis();
    const uint32_t change0 = flash_nrf5x_ops;
    ds.saveContacts(&host);
    change_ms = millis() - t0;
    change_ops = flash_nrf5x_ops - change0;
    feed();
    // adverts with the list full: the first blob (its file the one rewritten
    // first) and a few more, each replaced
    uint8_t pkt[166], key[32];
    memset(pkt, 0x5C, sizeof(pkt));
    for (int i = 0; i < 6; i++) {
      blobKey(i == 0 ? 0 : (i * 17) % nblobs, key);
      t0 = millis();
      const uint32_t ops0 = flash_nrf5x_ops;
      const bool put = ds.putBlobByKey(key, 32, pkt, sizeof(pkt));
      const uint32_t d = millis() - t0;
      if (i > 0 && flash_nrf5x_ops - ops0 > blob_ops) blob_ops = flash_nrf5x_ops - ops0;
      if (!put) blobs_ok = false;
      if (i == 0) blob_first = d;
      else if (d > blob_ms) blob_ms = d;
      feed();
    }
    char path[24];
    for (;; files++) { snprintf(path, sizeof(path), "/contacts3_%lu", (unsigned long)files); if (!fs->exists(path)) break; }
    used = (uint32_t)lfs_fs_size(fs->_getFS());
    blocks = fs->_getFS()->cfg->block_count;
    fs->end();
    ok = fs->begin();
    if (ok) {
      DataStore again(*fs, rtc_clock);
      again.loadContacts(&host);
    }
    fs->end();
  }
  for (uint32_t p = base; p < top; p += 4096) { flash_nrf5x_erase_page(p); feed(); }
  delete fs;
  if (!ok) { snprintf(reply, n, "Error, failed"); return; }
  snprintf(reply, n, "> %lu,%lu,%lu,%d,%lu,%lu,%d,%d,%lu,%lu,%lu,%lu", (unsigned long)move_ms, (unsigned long)change_ms, (unsigned long)files,
           legacy_gone ? 1 : 0, (unsigned long)used, (unsigned long)blocks, host.all_same && host.loaded == contacts ? 1 : 0,
           blobs_ok ? 1 : 0, (unsigned long)blob_first, (unsigned long)blob_ms, (unsigned long)blob_ops, (unsigned long)change_ops);
}

// "reccut": RecordFiles (records 152 B, 5 a file, 11..19 of them) on a 128-byte
// littlefs on 24 KB of free flash below 0xD4000 (as contactsbench), cut by
// a restart. Each step is a save() (from a record on changed, the list longer
// or shorter: files patched in place, added, cut back, removed) or, every
// other, a write() of one record (in place, or one more at the end). Before
// it, a journal on the QSPI filesystem (its writes not counted, never cut):
// the step's generation, what it changes and the records before it. After a
// restart the list must be, file by file, the step's result up to some file
// and what was there before from it on: a file whole one or the other.
namespace reccut {
static const uint16_t REC = 152, PER = 5, MAXN = 19;
static const uint32_t KB = 24, TOP = 0xD4000, MAGIC = 0x52435554;
struct Journal { uint32_t magic, g, op, from, before, after; };   // op 0: save, 1: write

inline void make(uint8_t* r, uint32_t g, uint32_t j) {
  memcpy(r, &g, 4);
  memcpy(r + 4, &j, 4);
  for (int b = 8; b < REC; b++) r[b] = (uint8_t)(g * 31 + j * 7 + b);
}
inline CustomLFS2* mount(bool format) {
  const uint32_t app_end = (uint32_t)&__etext + ((uint32_t)&__data_end__ - (uint32_t)&__data_start__);
  const uint32_t base = TOP - KB * 1024;
  if (base < ((app_end + 4095) & ~4095u)) return nullptr;
  CustomLFS2* fs = new CustomLFS2(base, KB * 1024, 128);
  if (fs && ((format && !fs->formatRegion()) || !fs->begin())) { delete fs; return nullptr; }
  return fs;
}
struct List : RecordFiles::Sink, RecordFiles::Source {
  uint8_t* r;
  uint32_t n = 0;
  List() : r((uint8_t*)malloc((MAXN + PER) * REC)) { }
  ~List() { free(r); }
  bool take(uint32_t i, const uint8_t* rec) override {
    if (n >= MAXN + PER) return false;   // a list past what a step leaves: bad
    memcpy(r + n * REC, rec, REC);
    n++;
    return true;
  }
  int get(uint32_t i, uint8_t* rec) override {
    if (i >= n) return -1;
    memcpy(rec, r + i * REC, REC);
    return 1;
  }
};
// The step's result: the records before it with its own in [from, after) (a
// save) or at from (a write).
inline void result(const Journal& jr, const List& before, List& after) {
  after.n = jr.after;
  for (uint32_t j = 0; j < jr.after; j++) {
    const bool mine = jr.op == 0 ? j >= jr.from : j == jr.from;
    if (mine) make(after.r + j * REC, jr.g, j);
    else memcpy(after.r + j * REC, before.r + j * REC, REC);
  }
}
inline bool readJournal(FILESYSTEM* q, Journal& jr, List& before) {
  File f = q->open("/rcj", FILE_O_READ);
  if (!f) return false;
  bool ok = f.read((uint8_t*)&jr, sizeof(jr)) == (int)sizeof(jr) && jr.magic == MAGIC && jr.before <= MAXN &&
            jr.after <= MAXN && f.read(before.r, jr.before * REC) == (int)(jr.before * REC);
  before.n = ok ? jr.before : 0;
  f.close();
  return ok;
}
inline bool writeJournal(FILESYSTEM* q, const Journal& jr, const List& before) {
  q->remove("/rcj");
  File f = q->open("/rcj", FILE_O_WRITE);
  if (!f) return false;
  const bool ok = f.write((const uint8_t*)&jr, sizeof(jr)) == sizeof(jr) &&
                  f.write(before.r, jr.before * REC) == (size_t)(jr.before * REC);
  f.close();
  return ok;
}

inline void cmd(const char* a, char* reply, int n) {
  FILESYSTEM* q = cutFs(1);
  if (!q) { snprintf(reply, n, "Error, no QSPI filesystem for the journal"); return; }
  if (!strcmp(a, "end")) {
    for (uint32_t p = TOP - KB * 1024; p < TOP; p += 4096) { flash_nrf5x_erase_page(p); watchdog::feed(); }
    q->remove("/rcj");
    snprintf(reply, n, "> 1");
    return;
  }
  const bool init = !strcmp(a, "init"), check = !strcmp(a, "check");
  long cut = 0;
  if (!init && !check && sscanf(a, "%ld", &cut) != 1) { snprintf(reply, n, "Error, reccut init|<n>|check|end"); return; }
  CustomLFS2* fs = mount(init);
  if (!fs) { snprintf(reply, n, "Error, no room below 0xD4000 or no filesystem there"); return; }
  RecordFiles files(fs, "/r", REC, PER);
  List before, after, now;
  Journal jr;
  if (!before.r || !after.r || !now.r) { delete fs; snprintf(reply, n, "Error, no heap"); return; }
  if (init) {   // generation 0: 15 records, saved uncut
    before.n = 15;
    for (uint32_t j = 0; j < before.n; j++) make(before.r + j * REC, 0, j);
    jr = { MAGIC, 0, 0, 0, before.n, before.n };
    const bool ok = files.save(before) && writeJournal(q, jr, before);
    fs->end(); delete fs;
    snprintf(reply, n, ok ? "> 1" : "Error, init failed");
    return;
  }
  if (!readJournal(q, jr, before)) { fs->end(); delete fs; snprintf(reply, n, "Error, no journal (reccut init)"); return; }
  files.load(now);
  if (check) {
    result(jr, before, after);
    // file by file: the result's up to file m, the old ones from there on
    int m_ok = -1;
    const uint32_t nf = (MAXN + PER - 1) / PER;
    for (uint32_t m = 0; m <= nf && m_ok < 0; m++) {
      uint32_t k = 0, at = 0;
      bool same = true;
      for (;; k++) {
        const List& v = k < m ? after : before;
        if (k * PER >= v.n) break;   // that file isn't there: the list ends
        const uint32_t cnt = v.n - k * PER < PER ? v.n - k * PER : PER;
        if (at + cnt > now.n || memcmp(now.r + at * REC, v.r + k * PER * REC, cnt * REC)) { same = false; break; }
        at += cnt;
        if (cnt < PER) { k++; break; }   // a short file is the last read
      }
      if (same && at == now.n) m_ok = (int)m;
    }
    fs->end(); delete fs;
    if (m_ok < 0) snprintf(reply, n, "> bad,%lu,%lu,%lu", (unsigned long)jr.g, (unsigned long)now.n, (unsigned long)jr.after);
    else snprintf(reply, n, "> ok,%lu,%d,%lu", (unsigned long)jr.g, m_ok, (unsigned long)now.n);
    return;
  }
  // a step, from what the files hold now
  jr.g++;
  jr.before = now.n;
  memcpy(before.r, now.r, now.n * REC);
  before.n = now.n;
  if (jr.g % 2) {   // a save: from a record on, 11..19 of them
    jr.op = 0;
    jr.after = 11 + (jr.g * 7) % 9;
    jr.from = (jr.g * 13) % jr.after;
    if (jr.from > before.n) jr.from = before.n;
  } else {          // a write: one record, or one more at the end
    jr.op = 1;
    jr.from = (jr.g * 11) % (before.n + 1);
    if (jr.from >= MAXN) jr.from = before.n - 1;
    jr.after = jr.from >= before.n ? before.n + 1 : before.n;
  }
  if (!writeJournal(q, jr, before)) { fs->end(); delete fs; snprintf(reply, n, "Error, journal"); return; }
  result(jr, before, after);
  const uint32_t ops0 = flash_nrf5x_ops;
  flash_nrf5x_cut_in = cut > 0 ? cut : -1;
  bool ok;
  if (jr.op == 0) ok = files.save(after);
  else ok = files.write(jr.from, after.r + jr.from * REC);
  flash_nrf5x_cut_in = -1;
  fs->end(); delete fs;
  if (!ok) { snprintf(reply, n, "Error, step failed"); return; }
  snprintf(reply, n, "> %lu", (unsigned long)(flash_nrf5x_ops - ops0));
}
}  // namespace reccut
#endif

#if defined(NRF52_PLATFORM) && LFS_VERSION >= 0x00020000
inline void contactsLegacyCmd(char* reply, int n) {
  FILESYSTEM* fs = the_mesh.getDataStore()->getContactsFS();
  File out = fs->open("/contacts3.tmp", FILE_O_WRITE);
  if (!out) { snprintf(reply, n, "Error, can't write"); return; }
  uint32_t bytes = 0;
  uint8_t buf[152];
  char path[24];
  for (int k = 0;; k++) {
    snprintf(path, sizeof(path), "/contacts3_%d", k);
    File in = fs->open(path, FILE_O_READ);
    if (!in) break;
    for (int got; (got = in.read(buf, sizeof(buf))) > 0;) { out.write(buf, got); bytes += got; }
    in.close();
  }
  out.close();
  fs->rename("/contacts3.tmp", "/contacts3");
  for (int k = 0;; k++) {
    snprintf(path, sizeof(path), "/contacts3_%d", k);
    if (!fs->exists(path)) break;
    fs->remove(path);
  }
  snprintf(reply, n, "> %lu", (unsigned long)(bytes / 152));
}

inline void contactsSaveCmd(char* reply, int n) {
  DataStore* ds = the_mesh.getDataStore();
  const uint32_t t0 = millis();
  ds->saveContacts(&the_mesh, [](const ContactInfo& c) { return c.type != ADV_TYPE_NONE; });   // MyMesh's save_filter
  const uint32_t ms = millis() - t0;
  FILESYSTEM* fs = ds->getContactsFS();
  int files = 0;
  char path[24];
  for (;; files++) { snprintf(path, sizeof(path), "/contacts3_%d", files); if (!fs->exists(path)) break; }
  snprintf(reply, n, "> %lu,%d,%d", (unsigned long)ms, files, fs->exists("/contacts3") ? 1 : 0);
}
#endif

#if defined(NRF52_PLATFORM)
// "fsls": walks the tree to entry want, depth first (each ask walks again).
// A File has no destructor: every one opened is closed on every way out.
inline bool fslsWalk(FILESYSTEM* fs, char* path, size_t cap, int& i, int want, char* reply, int n) {
  File dir = fs->open(path, FILE_O_READ);
  if (!dir) return false;
  bool found = false;
  const size_t len = strlen(path);
  if (dir.isDirectory()) {
    while (!found) {
      File f = dir.openNextFile();
      if (!f) break;
      const bool sub = f.isDirectory();
      snprintf(path + len, cap - len, "%s%s", len > 1 ? "/" : "", f.name());
      if (i++ == want) {
        snprintf(reply, n, "> %s,%lu,%d", path, sub ? 0UL : (unsigned long)f.size(), (int)sub);
        found = true;
      }
      f.close();
      if (!found && sub) found = fslsWalk(fs, path, cap, i, want, reply, n);
      path[len] = 0;
    }
  }
  dir.close();
  return found;
}

inline void fscatCmd(const char* a, char* reply, int n) {
  int which = 0;
  unsigned long off = 0;
  char path[96];
  DataStore* ds = the_mesh.getDataStore();
  if (sscanf(a, "%d %lu %95s", &which, &off, path) != 3 || !ds) { snprintf(reply, n, "Error, fscat <0|1> <offset> <path>"); return; }
  FILESYSTEM* fs = which ? ds->getSecondaryFS() : ds->getPrimaryFS();
  File f = fs ? fs->open(path, FILE_O_READ) : File(InternalFS);
  if (!f) { snprintf(reply, n, "Error, no such file"); return; }
  uint8_t buf[48];
  int got = 0;
  const unsigned long size = f.size();
  if (f.seek(off)) got = f.read(buf, sizeof(buf));
  f.close();
  int o = snprintf(reply, n, "> %lu,", size);
  for (int i = 0; i < got && o + 2 < n; i++) o += snprintf(reply + o, n - o, "%02x", buf[i]);
}

#if defined(INTERNAL_FS_ADDR)
inline void legacywCmd(const char* a, char* reply, int n) {
  const uint32_t base = InternalFileSystem::legacyAddr(), size = InternalFileSystem::legacySize();
  if (!strcmp(a, "erase")) {
    bool ok = true;
    for (uint32_t p = 0; p < size; p += 4096) ok = ok && flash_nrf5x_erase_page(base + p);
    snprintf(reply, n, ok ? "OK" : "Error, erase failed");
    return;
  }
  unsigned long off = 0;
  char hex[100];
  if (sscanf(a, "%lu %99s", &off, hex) != 2) { snprintf(reply, n, "Error, legacyw erase|<offset> <hex>"); return; }
  uint32_t words[12];
  const size_t len = strlen(hex) / 2;
  if (len == 0 || len % 4 || len > sizeof(words) || off % 4 || off + len > size) { snprintf(reply, n, "Error, whole words inside the area"); return; }
  for (size_t i = 0; i < len; i++) {
    unsigned v;
    sscanf(hex + 2 * i, "%2x", &v);
    ((uint8_t*)words)[i] = (uint8_t)v;
  }
  snprintf(reply, n, flash_nrf5x_program(base + off, words, len) ? "OK" : "Error, write failed");
}
#endif

inline void fslsCmd(const char* a, char* reply, int n) {
  int which = 0, want = 0;
  DataStore* ds = the_mesh.getDataStore();
  if (sscanf(a, "%d %d", &which, &want) != 2 || !ds) { snprintf(reply, n, "Error, fsls <0|1> <i>"); return; }
  FILESYSTEM* fs = which ? ds->getSecondaryFS() : ds->getPrimaryFS();
  if (!fs) { snprintf(reply, n, "Error, no such filesystem"); return; }
  char path[96] = "/";
  int i = 0;
  if (!fslsWalk(fs, path, sizeof(path), i, want, reply, n)) snprintf(reply, n, "> end");
}
#endif

// "nearby ...": the list rebuilt for each ask (on the heap only while it's
// asked: a test build of a small board has no 3 KB to keep for it).
template <typename Core>
inline void nearbyCmd(Core& core, const char* a, char* reply, int n) {
  int filter = 0, sort = 0, row = 0;
  double lat = 0, lon = 0;
  const int got = sscanf(a, "%d %d %d %lf,%lf", &filter, &sort, &row, &lat, &lon);
  if (got != 3 && got != 5) { snprintf(reply, n, "Error, nearby <filter> <sort> <row> [lat,lon]"); return; }
  NearbyModel* m = new (std::nothrow) NearbyModel();
  if (!m) { snprintf(reply, n, "Error, no memory"); return; }
  m->bindModel(&core, core.prefs());
  m->setFilter((uint8_t)filter);
  m->setSortMode((uint8_t)sort);
  if (got == 5) m->setRankOrigin((int32_t)lround(lat * 1e6), (int32_t)lround(lon * 1e6));
  m->refreshModel();
  int o = snprintf(reply, n, "> %d|", m->count());
  if (row >= 0 && row < m->count()) {
    const NearbyModel::Entry& e = m->at(row);
    snprintf(reply + o, n - o, "%s,%d,%ld,%d,%d,%d,%d,%d,%d,%d,%d,%d", e.name, (int)e.type,
             e.dist_km < 0 ? -1L : (long)lroundf(e.dist_km * 1000), (int)e.fav, (int)e.is_live, (int)e.live_verified,
             (int)e.is_sos, (int)(e.contact_idx >= 0), (int)e.has_key, (int)e.has_prefix, (int)e.hops, (int)e.away);
  }
  delete m;
}

template <typename Core>
inline bool handle(Core& core, const char* cmd, char* reply, int n) {
  (void)core;
  if (!strncmp(cmd, "nearby ", 7)) { nearbyCmd(core, cmd + 7, reply, n); return true; }
#if FEAT_ROUTES && defined(SIM_PLATFORM)
  if (!strncmp(cmd, "gpx ", 4)) {
    char file[160];
    int max_points = 0;
    if (sscanf(cmd + 4, "%159s %d", file, &max_points) < 1) { snprintf(reply, n, "Error, gpx <file> [max points]"); return true; }
    const char* base = strrchr(file, '/');
    gpximport::Prepared p;
    gpximport::Result r = gpximport::prepare(file, base ? base + 1 : file, max_points, p);
    const int count = p.count, ele = p.ele, dev_dm = (int)lroundf(p.dev_m * 10);
    char name[ROUTE_NAME_LEN];
    snprintf(name, sizeof(name), "%s", p.name);
    int slot = -1;
    if (r == gpximport::OK) r = gpximport::write(p, slot);
    else p.release();
    snprintf(reply, n, "> %d,%d,%d,%d,%d,%s", (int)r, slot, count, ele, dev_dm, name);
    return true;
  }
#endif
  if (!strcmp(cmd, "admin") || !strncmp(cmd, "admin ", 6)) {
    adminCmd(core.admin, cmd[5] ? cmd + 6 : cmd + 5, reply, n);
    return true;
  }
  if (!strcmp(cmd, "path") || !strncmp(cmd, "path ", 5)) {
    pathCmd(core.route, cmd[4] ? cmd + 5 : cmd + 4, reply, n);
    return true;
  }
  if (!strncmp(cmd, "fakegps ", 8)) {   // not "gps ...": those are upstream's GPS commands
    const char* a = cmd + 8;
    if (!install(sensors)) { snprintf(reply, n, "Error, no GPS on this board"); return true; }
    if (!strcmp(a, "off")) { fake().on = false; snprintf(reply, n, "OK"); return true; }
    char* e;
    const double la = strtod(a, &e);
    if (e == a || *e != ',') { snprintf(reply, n, "Error, fakegps <lat>,<lon>[,<alt m>] or fakegps off"); return true; }
    const char* b = e + 1;
    const double lo = strtod(b, &e);
    if (e == b || (*e && *e != ',')) { snprintf(reply, n, "Error, fakegps <lat>,<lon>[,<alt m>] or fakegps off"); return true; }
    const double al = *e ? strtod(e + 1, nullptr) : 0;
    if (la < -90 || la > 90 || lo < -180 || lo > 180) { snprintf(reply, n, "Error, out of range"); return true; }
    fake().lat = lround(la * 1e6);
    fake().lon = lround(lo * 1e6);
    fake().alt_mm = lround(al * 1000);
    fake().on = true;
    snprintf(reply, n, "OK");
    return true;
  }
  if (!strncmp(cmd, "follow ", 7)) {
#if FEAT_ROUTES
    const char* a = cmd + 7;
    if (!strcmp(a, "off")) { core.guide.stop(); snprintf(reply, n, "OK"); return true; }
    char* e;
    const long slot = strtol(a, &e, 10);
    if (e == a || (*e && strcmp(e, " reversed"))) { snprintf(reply, n, "Error, follow <slot> [reversed] or follow off"); return true; }
    snprintf(reply, n, core.guide.start((int)slot, *e != 0) ? "OK" : "Error, no route there");
#else
    snprintf(reply, n, "Error, no routes on this board");
#endif
    return true;
  }
  if (!strncmp(cmd, "guidesave ", 10)) {
#if FEAT_ROUTES
    core.guide.saveEvery((uint32_t)strtoul(cmd + 10, nullptr, 10));
    snprintf(reply, n, "OK");
#else
    snprintf(reply, n, "Error, no routes on this board");
#endif
    return true;
  }
  if (!strcmp(cmd, "trackback")) {
#if FEAT_ROUTES
    snprintf(reply, n, core.startTrackBack() ? "OK" : "Error, no trail to walk back");
#else
    snprintf(reply, n, "Error, no routes on this board");
#endif
    return true;
  }
  if (!strcmp(cmd, "trail")) {
    snprintf(reply, n, "> %d,%d", core.trail.isRecording() ? 1 : 0, core.trail.store().count());
    return true;
  }
  if (!strncmp(cmd, "trail ", 6)) {
    const char* a = cmd + 6;
    if (!strcmp(a, "on")) core.trail.setActive(true);
    else if (!strcmp(a, "off")) core.trail.setActive(false);
    else if (!strcmp(a, "clear")) core.trail.reset();
    else if (!strcmp(a, "save")) { snprintf(reply, n, "> %d", (int)core.trail.save()); return true; }
    else if (!strcmp(a, "load")) { snprintf(reply, n, "> %d", (int)core.trail.load()); return true; }
    else if (!strcmp(a, "load 1")) { snprintf(reply, n, "> %d", (int)core.trail.load(1)); return true; }   // the older one
    else if (!strcmp(a, "drop")) { snprintf(reply, n, SavedTrails::remove(0) ? "OK" : "Error, none saved"); return true; }
    else if (!strncmp(a, "at ", 3)) {   // point i: "> <lat>,<lon>,<UTC>"
      const TrailStore& t = core.trail.store();
      const int i = atoi(a + 3);
      if (i < 0 || i >= t.count()) { snprintf(reply, n, "Error, no such point"); return true; }
      snprintf(reply, n, "> %.6f,%.6f,%lu", t.at(i).lat_1e6 / 1e6, t.at(i).lon_1e6 / 1e6, (unsigned long)t.at(i).ts);
      return true;
    }
    else { snprintf(reply, n, "Error, trail on/off/clear/save/load/drop/at <i>"); return true; }
    snprintf(reply, n, "OK");
    return true;
  }
  // The watchdog (helpers/Watchdog.h). The L2 answers both itself, with its
  // core dump (ui-lvgl/TestCommands.h); here no dump: "-".
  if (!strcmp(cmd, "hang")) { g_test_hang = true; snprintf(reply, n, "OK"); return true; }
  if (!strcmp(cmd, "boot")) { snprintf(reply, n, "> %s,-", testResetReason()); return true; }
  if (!strcmp(cmd, "room")) {
    DataStore* ds = the_mesh.getDataStore();
    if (!ds) { snprintf(reply, n, "Error, no DataStore"); return true; }
    FILESYSTEM* fs = ds->getBulkFS();
    ds->bulkFreed(fs);   // a whole count, then the kept one
    const uint32_t t0 = millis();
    const uint32_t room = ds->bulkRoom(fs);
    const uint32_t t1 = millis();
    const uint32_t again = ds->bulkRoom(fs);
    const uint32_t t2 = millis();
#if defined(NRF52_PLATFORM)
    const long blocks = (long)_getLfsUsedBlockCount(fs);
#else
    const long blocks = -1;
#endif
    snprintf(reply, n, "> %lu,%lu,%lu,%lu,%ld", (unsigned long)room, (unsigned long)(t1 - t0),
             (unsigned long)again, (unsigned long)(t2 - t1), blocks);
    return true;
  }
#if defined(ESP32) && defined(BLE_PIN_CODE)
  if (!strncmp(cmd, "blegap ", 7)) { g_ble_gap_ms = atoi(cmd + 7); snprintf(reply, n, "OK"); return true; }
#endif
  // "slow": how many passes held the loop for 80 ms or more, and the last eight: "> <n> <uptime ms>:<ms> ..."
  if (!strcmp(cmd, "slow")) {
    int o = snprintf(reply, n, "> %lu", (unsigned long)g_loop_slows);
    for (uint32_t i = g_loop_slows > 8 ? g_loop_slows - 8 : 0; i < g_loop_slows && o < n - 20; i++)
      o += snprintf(reply + o, n - o, " %lu:%lu", (unsigned long)g_loop_slow[i % 8][0], (unsigned long)g_loop_slow[i % 8][1]);
    return true;
  }
  if (!strcmp(cmd, "loops")) {
    static uint32_t at_ms = 0, at_passes = 0, at_busy = 0;
    const uint32_t now = millis(), dt = now - at_ms, p = g_loop_passes - at_passes, b = g_loop_busy_us - at_busy;
    const unsigned long permille = dt ? (unsigned long)((uint64_t)b / dt) : 0;   // us busy per ms
    snprintf(reply, n, "> %lu,%lu.%lu,%lu", (unsigned long)(dt ? (uint64_t)p * 1000 / dt : 0),
             permille / 10, permille % 10, (unsigned long)(dt / 1000));
    at_ms = now; at_passes = g_loop_passes; at_busy = g_loop_busy_us;
    return true;
  }
#if defined(USE_SX1262) && !defined(SIM_PLATFORM)
  if (!strcmp(cmd, "rxps")) {
    const uint16_t pm = radio_driver.sampleAsleepPermille(1000);
    snprintf(reply, n, "> %u,%u,%u.%u,%lu,%lu,%lu", radio_driver.getPowerSaving(), radio_driver.getPowerSavingActive(),
             pm / 10, pm % 10, (unsigned long)radio_driver.getRxPsWatchdogSoftCount(),
             (unsigned long)radio_driver.getRxPsWatchdogHardCount(), (unsigned long)radio_driver.getRecvCount());
    return true;
  }
  if (!strncmp(cmd, "rxps ", 5)) {
    radio_driver.setPowerSaving((uint8_t)atoi(cmd + 5));
    snprintf(reply, n, "OK");
    return true;
  }
  if (!strncmp(cmd, "txpre ", 6)) {
    radio_driver.forceTxPreamble((uint16_t)atoi(cmd + 6));
    snprintf(reply, n, "OK");
    return true;
  }
#endif
  if (!strcmp(cmd, "usb") || !strcmp(cmd, "usb clear")) {   // the USB serial frames: "> <sent>,<cut>,<over 50 ms>,<longest ms>"
    snprintf(reply, n, "> %lu,%lu,%lu,%lu", (unsigned long)g_serial_tx.frames, (unsigned long)g_serial_tx.cut,
             (unsigned long)g_serial_tx.slow, (unsigned long)g_serial_tx.max_ms);
    if (cmd[3]) memset(&g_serial_tx, 0, sizeof(g_serial_tx));
    return true;
  }
#if defined(NRF52_PLATFORM)
  if (!strncmp(cmd, "fsls ", 5)) { fslsCmd(cmd + 5, reply, n); return true; }
  if (!strncmp(cmd, "fscat ", 6)) { fscatCmd(cmd + 6, reply, n); return true; }
#if defined(INTERNAL_FS_ADDR)
  if (!strncmp(cmd, "legacyw ", 8)) { legacywCmd(cmd + 8, reply, n); return true; }
#endif
  if (!strcmp(cmd, "fsmove")) {   // the own area erased, then a restart: begin() moves the files again
    // The legacy area holds an older firmware's files, or none (the flasher's
    // erase): without a fresh copy there, the key and settings would be lost.
    if (!InternalFS.copyToLegacy()) { snprintf(reply, n, "Error, not copied to the legacy area"); return true; }
    if (!InternalFS.eraseOwnArea()) { snprintf(reply, n, "Error, no own area"); return true; }
    NVIC_SystemReset();
  }
  if (!strcmp(cmd, "fsinfo")) {   // "> <boot: 0 mounted, 1 moved, 2 formatted>,<block size>,<blocks>"
    lfs_t* l = InternalFS._getFS();
    snprintf(reply, n, "> %d,%lu,%lu", (int)InternalFS.bootState(), (unsigned long)l->cfg->block_size,
             (unsigned long)l->block_count);
    return true;
  }
#endif
#if defined(NRF52_PLATFORM) && LFS_VERSION >= 0x00020000
  if (!strncmp(cmd, "fstree ", 7)) { fstreeCmd(cmd[7] == '1', reply, n); return true; }
  if (!strncmp(cmd, "lfsbench ", 9)) { lfsbenchCmd(cmd + 9, reply, n); return true; }
  if (!strncmp(cmd, "contactsbench ", 14)) { contactsbenchCmd(cmd + 14, reply, n); return true; }
  if (!strncmp(cmd, "reccut ", 7)) { reccut::cmd(cmd + 7, reply, n); return true; }
  if (!strcmp(cmd, "contactslegacy")) { contactsLegacyCmd(reply, n); return true; }
  if (!strcmp(cmd, "contactssave")) { contactsSaveCmd(reply, n); return true; }
  if (!strncmp(cmd, "fscut ", 6)) { fscutCmd(cmd + 6, reply, n); return true; }
  if (!strncmp(cmd, "fscheck ", 8)) { fscheckCmd(cmd[8] == '1', reply, n); return true; }
  if (!strncmp(cmd, "fsrm ", 5) && cmd[5] && cmd[6] == ' ') {   // a file removed: "> 1" gone, "> 0" none there
    FILESYSTEM* fs = cutFs(cmd[5] == '1');
    if (!fs) { snprintf(reply, n, "Error, no such filesystem"); return true; }
    snprintf(reply, n, "> %d", (int)fs->remove(cmd + 7));
    return true;
  }
#endif
  // "contactsprune 0": how many Settings > Contacts > Prune now would remove;
  // "contactsprune 1": removed, and how long it held the loop (the save in it).
  if (!strncmp(cmd, "contactsprune ", 14)) {
    const uint32_t t0 = millis();
    const int k = cmd[14] == '1' ? the_mesh.pruneStaleContacts() : the_mesh.countStaleContacts();
    snprintf(reply, n, "> %d,%lu", k, (unsigned long)(millis() - t0));
    return true;
  }
  // "signbench": this node's own signature on ten messages, each checked by Identity::verify()
  // (the CC310 on an nRF52, not the code that signed) and refused once changed:
  // "> <sign, us>,<verify, us>,<key exchange, us>,<as it should be, of 10>"
  if (!strcmp(cmd, "signbench")) {
    uint32_t sign = 0, verify = 0, swap = 0;
    int good = 0;
    for (int i = 0; i < 10; i++) {
      uint8_t msg[150], sig[SIGNATURE_SIZE], secret[PUB_KEY_SIZE];
      const int len = 1 + i * 16;
      for (int j = 0; j < len; j++) msg[j] = (uint8_t)random(256);
      const uint32_t t0 = micros();
      the_mesh.self_id.sign(sig, msg, len);
      const uint32_t t1 = micros();
      const bool ok = the_mesh.self_id.verify(sig, msg, len);
      const uint32_t t2 = micros();
      the_mesh.self_id.calcSharedSecret(secret, the_mesh.self_id);
      const uint32_t t3 = micros();
      sign += t1 - t0; verify += t2 - t1; swap += t3 - t2;
      msg[0] ^= 1;
      if (ok && !the_mesh.self_id.verify(sig, msg, len)) good++;
      watchdog::feed();
    }
    snprintf(reply, n, "> %lu,%lu,%lu,%d", (unsigned long)sign / 10, (unsigned long)verify / 10, (unsigned long)swap / 10, good);
    return true;
  }
#if defined(NRF52_PLATFORM) && defined(USE_CC310_HW_CRYPTO)
  // "pairkeys": what pairing over Bluetooth computes (Bluefruit's BLESecurity: P-256 on the
  // CC310, its curve from Cc310Curves.cpp), both ends of it here: "> 1" they agree on a secret
  if (!strcmp(cmd, "pairkeys")) {
    struct End { nRFCrypto_ECC_PrivateKey prv; nRFCrypto_ECC_PublicKey pub, peer; uint8_t raw[65], secret[32]; };
    std::unique_ptr<End[]> e(new (std::nothrow) End[2]);
    if (!e) { snprintf(reply, n, "Error, no heap"); return true; }
    bool ok = true;
    for (int i = 0; i < 2; i++) {
      memset(e[i].secret, i, sizeof(e[i].secret));
      ok = ok && e[i].prv.begin(CRYS_ECPKI_DomainID_secp256r1) && e[i].pub.begin(CRYS_ECPKI_DomainID_secp256r1)
              && e[i].peer.begin(CRYS_ECPKI_DomainID_secp256r1) && nRFCrypto_ECC::genKeyPair(e[i].prv, e[i].pub)
              && e[i].pub.toRaw(e[i].raw, sizeof(e[i].raw)) == sizeof(e[i].raw);
    }
    for (int i = 0; i < 2; i++)
      ok = ok && e[i].peer.fromRaw(e[1 - i].raw, sizeof(e[i].raw))
              && nRFCrypto_ECC::SVDP_DH(e[i].prv, e[i].peer, e[i].secret, sizeof(e[i].secret)) == sizeof(e[i].secret);
    ok = ok && !memcmp(e[0].secret, e[1].secret, sizeof(e[0].secret)) && memcmp(e[0].raw, e[1].raw, sizeof(e[0].raw));
    for (int i = 0; i < 2; i++) { e[i].prv.end(); e[i].pub.end(); e[i].peer.end(); }
    snprintf(reply, n, "> %d", (int)ok);
    return true;
  }
#endif
  if (!strcmp(cmd, "mem")) {
    uint32_t fr = 0, total = 0;
#ifdef ESP32
    fr = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_INTERNAL);     // not the PSRAM: what runs short
    total = (uint32_t)heap_caps_get_total_size(MALLOC_CAP_INTERNAL);
#else
    DeviceDiag::getHeapStats(fr, total);
#endif
    snprintf(reply, n, "> %lu,%lu,%lu,%lu", (unsigned long)fr, (unsigned long)total,
             (unsigned long)DeviceDiag::getStackFreeBytes(), (unsigned long)(uptimeMillis() / 1000));
    return true;
  }
#if defined(NRF52_PLATFORM)
  if (!strcmp(cmd, "tasks")) {   // the bytes each task's stack never needed: "> loop 1200,BLE 3000,..."
    TaskStatus_t st[12];
    const UBaseType_t got = uxTaskGetSystemState(st, 12, NULL);
    int o = snprintf(reply, n, ">");
    for (UBaseType_t i = 0; i < got && o < n - 24; i++)
      o += snprintf(reply + o, n - o, "%c%s %lu", i ? ',' : ' ', st[i].pcTaskName,
                    (unsigned long)st[i].usStackHighWaterMark * sizeof(StackType_t));
    return true;
  }
#endif
#if defined(ESP32) && configUSE_TRACE_FACILITY && configGENERATE_RUN_TIME_STATS
  // "tasks <from>": six tasks from there on, "> <name> <bytes of its stack never needed>
  // <permille of a core since the last "tasks 0">,..."; nothing past the last
  if (!strncmp(cmd, "tasks", 5)) {
    static PSRAM_BSS TaskStatus_t st[32], was[32];
    static UBaseType_t got = 0;
    static uint32_t dt = 0, last = 0;
    const int from = atoi(cmd + 5);
    if (from == 0) {
      static UBaseType_t had = 0;
      memcpy(was, st, sizeof(was));
      had = got;
      configRUN_TIME_COUNTER_TYPE total = 0;
      got = uxTaskGetSystemState(st, 32, &total);
      dt = (uint32_t)total - last;
      last = (uint32_t)total;
      for (UBaseType_t i = 0; i < got; i++) {   // kept as the time since: ulRunTimeCounter goes on counting
        uint32_t before = 0;
        for (UBaseType_t k = 0; k < had; k++) if (was[k].xHandle == st[i].xHandle) before = (uint32_t)was[k].ulRunTimeCounter;
        st[i].uxBasePriority = dt >= 1000 ? ((uint32_t)st[i].ulRunTimeCounter - before) / (dt / 1000) : 0;
      }
    }
    int o = snprintf(reply, n, ">");
    for (UBaseType_t i = from; i < got && i < (UBaseType_t)from + 6 && o < n - 24; i++)
      o += snprintf(reply + o, n - o, "%c%s %lu %lu", i > (UBaseType_t)from ? ',' : ' ', st[i].pcTaskName,
                    (unsigned long)st[i].usStackHighWaterMark * sizeof(StackType_t), (unsigned long)st[i].uxBasePriority);
    return true;
  }
  // "naps": light sleep since the start: "> <sleeps>,<ended by a pin>,<ms asleep>,<uptime ms>,
  // <packets received>"
  // "naps <s>": for that long as if on battery, with the screen off: USB goes quiet meanwhile
  if (!strncmp(cmd, "naps ", 5) && lightsleep::BUILT && lightsleep::ready()) {
    g_test_nap_until = millis() + atoi(cmd + 5) * 1000UL;
    snprintf(reply, n, "OK");
    return true;
  }
  if (!strcmp(cmd, "naps") && lightsleep::BUILT && lightsleep::ready()) {
#if CONFIG_PM_LIGHT_SLEEP_CALLBACKS
    const lightsleep::Stats s = lightsleep::stats();
    snprintf(reply, n, "> %lu,%lu,%lu,%lu,%lu", (unsigned long)s.sleeps, (unsigned long)s.pin_wakes,
             (unsigned long)(s.slept_us / 1000), (unsigned long)uptimeMillis(), (unsigned long)radio_driver.getPacketsRecv());
#endif
    return true;
  }
#endif
  if (!strcmp(cmd, "lastdm")) {
    const MessageHistory& h = core.history;
    if (h.dmHistCount() == 0) { snprintf(reply, n, "> none"); return true; }
    const DmHistEntry& e = h.dmAtPos(h.dmHistPosNewest(0));
    snprintf(reply, n, "> %s,%02x%02x%02x%02x,%d,%s", e.outgoing ? "out" : "in", e.prefix[0], e.prefix[1],
             e.prefix[2], e.prefix[3], (int)e.ack_status, e.text);
    return true;
  }
  // "histfill <slot> <from> <k>": k messages filed in a channel as received
  // ("Bot: f<from+i>", a second apart, oldest first). At most a save burst a
  // call (HistoryLog::SAVE_BURST): what leaves the ring unsaved is gone, so
  // let the loop write them before the next.
  if (!strncmp(cmd, "histfill ", 9)) {
    int slot = -1, from = 0, k = 0;
    char who[12] = "Bot";   // "Me": ours
    if (sscanf(cmd + 9, "%d %d %d %11s", &slot, &from, &k, who) < 3 || slot < 0 || slot >= MAX_GROUP_CHANNELS || k < 1 || k > 12) {
      snprintf(reply, n, "Error, histfill <slot> <from> <1-12> [who]");
      return true;
    }
    const uint32_t now = rtc_clock.getCurrentTime();
    char t[24];
    for (int i = 0; i < k; i++) {
      snprintf(t, sizeof(t), "%s: f%03d", who, from + i);
      core.addChannelMsg((uint8_t)slot, t, now - 100000 + from + i);
    }
    snprintf(reply, n, "OK");
    return true;
  }
  // "histforget <slot>": a channel's messages deleted, the kept ones too.
  if (!strncmp(cmd, "histforget ", 11)) {
    const int slot = atoi(cmd + 11);
    const bool ok = slot >= 0 && slot < MAX_GROUP_CHANNELS && core.deleteChannel(slot, UiCore::DEL_MESSAGES);
    snprintf(reply, n, ok ? "OK" : "Error, not deleted");
    return true;
  }
  // "chadd <slot> <name>": a channel of that name in the slot, its secret
  // made up from the name (for screenshots of channels beside contacts).
  if (!strncmp(cmd, "chadd ", 6)) {
    int slot = -1, at = 0;
    if (sscanf(cmd + 6, "%d %n", &slot, &at) != 1 || slot < 0 || slot >= MAX_GROUP_CHANNELS || !cmd[6 + at]) {
      snprintf(reply, n, "Error, chadd <slot> <name>");
      return true;
    }
    ChannelDetails ch;
    memset(&ch, 0, sizeof(ch));
    strncpy(ch.name, cmd + 6 + at, sizeof(ch.name) - 1);
    for (int i = 0; i < 16; i++) ch.channel.secret[i] = (uint8_t)(ch.name[i % strlen(ch.name)] + 31 * i + slot);
    snprintf(reply, n, the_mesh.setChannelLocal((uint8_t)slot, ch) ? "OK" : "Error, not set");
    return true;
  }
  // "dmadd <name>": a chat contact of that name with one message in from it.
  if (!strncmp(cmd, "dmadd ", 6) && cmd[6]) {
    ContactInfo c;
    memset(&c, 0, sizeof(c));
    strncpy(c.name, cmd + 6, sizeof(c.name) - 1);
    for (int i = 0; i < PUB_KEY_SIZE; i++) c.id.pub_key[i] = (uint8_t)(c.name[i % strlen(c.name)] * 7 + i);
    c.type = ADV_TYPE_CHAT;
    c.out_path_len = OUT_PATH_UNKNOWN;
    c.lastmod = rtc_clock.getCurrentTime();
    if (!the_mesh.addContact(c)) { snprintf(reply, n, "Error, not added"); return true; }
    core.addDMMsg(c.id.pub_key, false, "Hi", c.lastmod);
    snprintf(reply, n, "OK");
    return true;
  }
  if (!strcmp(cmd, "lastch")) {
    const MessageHistory& h = core.history;
    if (h.chHistCount() == 0) { snprintf(reply, n, "> none"); return true; }
    const ChHistEntry& e = h.chAtPos(h.chHistPosNewest(0));
    snprintf(reply, n, "> %d,%s", (int)e.ch_idx, e.text);
    return true;
  }
  if (!strncmp(cmd, "unread ", 7)) {
    int ch = -1, k = 0;
    if (sscanf(cmd + 7, "%d %d", &ch, &k) != 2 || k < 0 || k > 99) { snprintf(reply, n, "Error, unread <channel> <n>"); return true; }
    core.history.setChUnread(ch, (uint8_t)k);
    snprintf(reply, n, "> %d", (int)core.history.chUnread(ch));
    return true;
  }
  if (!strncmp(cmd, "target ", 7)) {
    const char* a = cmd + 7;
    if (!strcmp(a, "off")) { core.locator.clearTarget(); snprintf(reply, n, "OK"); return true; }
    char* e;
    const double la = strtod(a, &e);
    const double lo = *e == ',' ? strtod(e + 1, nullptr) : 1000;
    if (e == a || la < -90 || la > 90 || lo < -180 || lo > 180) { snprintf(reply, n, "Error, target <lat>,<lon> or target off"); return true; }
    core.locator.setTarget(0, nullptr, lround(la * 1e6), lround(lo * 1e6), "test");
    snprintf(reply, n, "OK");
    return true;
  }
  if (!strcmp(cmd, "compass.view")) {
    const compassview::State st = compassview::read(core);
    char turn[24];
    compassview::turnText(turn, sizeof(turn), st);
    snprintf(reply, n, "> %d,%d,%d,%d,%d,%ld,%d|%s|%s", (int)st.status, st.heading, (int)st.from_compass, (int)st.goal,
             st.goal_deg, lroundf(st.goal_km * 1000.0f), st.turn, turn, compassview::sourceText(st));
    return true;
  }
  if (!strcmp(cmd, "guide")) {
#if FEAT_ROUTES
    const RouteGuide& g = core.guide;
    char label[40];
    g.label(label, sizeof(label), false);
    snprintf(reply, n, "> %d,%d,%lu,%lu,%s", (int)g.state(), g.slot(), (unsigned long)g.remainingM(),
             (unsigned long)g.offM(), label);
#else
    snprintf(reply, n, "Error, no routes on this board");
#endif
    return true;
  }
  // MatterMap recording: "cov" -> "> on,auto,rows,pending,fix ok,in home,newest pending";
  // "cov on|off", "cov auto on|off" (RAM only, as a test wants), "cov rm <name>".
  if (!strcmp(cmd, "cov") || !strncmp(cmd, "cov ", 4)) {
    CoverageRecorder& c = core.coverage;
    NodePrefs* p = core.prefs();
    if (!c.available() || !p) { snprintf(reply, n, "Error, no coverage recording on this board"); return true; }
    const char* a = cmd + 3;
    while (*a == ' ') a++;
    if (!strcmp(a, "on") || !strcmp(a, "off")) { p->cov_on = a[1] == 'n'; c.apply(); snprintf(reply, n, "OK"); return true; }
    if (!strcmp(a, "auto on") || !strcmp(a, "auto off")) { p->cov_auto = a[6] == 'n'; snprintf(reply, n, "OK"); return true; }
    if (!strcmp(a, "last")) { snprintf(reply, n, "> %s", c.lastRow()); return true; }
    // "cov home" -> "> lat,lon,r"; "cov home <lat>,<lon> <r>" sets it (RAM) and
    // scrubs, -> "> rows taken out".
    if (!strcmp(a, "home")) {
      snprintf(reply, n, "> %ld,%ld,%u", (long)p->cov_home_lat, (long)p->cov_home_lon, (unsigned)p->cov_home_r);
      return true;
    }
    if (!strncmp(a, "home ", 5)) {
      long la = 0, lo = 0;
      unsigned r = 0;
      if (sscanf(a + 5, "%ld,%ld %u", &la, &lo, &r) != 3) { snprintf(reply, n, "Error, cov home <lat_1e6>,<lon_1e6> <r>"); return true; }
      p->cov_home_lat = (int32_t)la; p->cov_home_lon = (int32_t)lo; p->cov_home_r = (uint8_t)r;
      snprintf(reply, n, "> %d", c.scrubHome());
      return true;
    }
    // "cov count <name>" -> "> rows,rows in the home zone" (-1 when it isn't there).
    if (!strncmp(a, "count ", 6)) {
      char path[112];
      snprintf(path, sizeof(path), "%s/%s", c.dir(), a + 6);
      FILE* f = strstr(a, "/") || strstr(a, "..") ? nullptr : fopen(path, "r");
      if (!f) { snprintf(reply, n, "> -1,-1"); return true; }
      char line[160];
      int rows = 0, home = 0;
      while (fgets(line, sizeof(line), f)) {
        if (line[0] == '#') continue;
        rows++;
        const char* la = strchr(line, ',');
        const char* lo = la ? strchr(la + 1, ',') : nullptr;
        if (la && lo && NodePrefs::covHomeRadiusM(p->cov_home_r) && (p->cov_home_lat || p->cov_home_lon)
            && geo::haversineKm((int32_t)lround(strtod(la + 1, nullptr) * 1e6), (int32_t)lround(strtod(lo + 1, nullptr) * 1e6),
                                p->cov_home_lat, p->cov_home_lon) * 1000.0f < NodePrefs::covHomeRadiusM(p->cov_home_r))
          home++;
      }
      fclose(f);
      snprintf(reply, n, "> %d,%d", rows, home);
      return true;
    }
    if (!strcmp(a, "file")) { snprintf(reply, n, "> %s", c.status().name); return true; }   // the one being written
    if (!strcmp(a, "clear")) { snprintf(reply, n, c.clearAll() ? "OK" : "Error, no storage"); return true; }
    if (!strncmp(a, "rm ", 3)) {
      char path[112];
      snprintf(path, sizeof(path), "%s/%s", c.dir(), a + 3);
      snprintf(reply, n, strstr(a, "/") || strstr(a, "..") || remove(path) != 0 ? "Error, not removed" : "OK");
      return true;
    }
    char names[8][CoverageRecorder::NAME_LEN + 4] = {};
    int pend = c.pending(names, 8);
    const char* newest = pend ? names[(pend < 8 ? pend : 8) - 1] : "";
    CoverageRecorder::Status s = c.status();
    snprintf(reply, n, "> %d,%d,%lu,%d,%d,%d,%s", (int)p->cov_on, (int)p->cov_auto, (unsigned long)s.rows, pend,
             (int)s.fix_ok, (int)s.home, newest);
    return true;
  }
  return false;
}

}  // namespace testhooks
#endif
