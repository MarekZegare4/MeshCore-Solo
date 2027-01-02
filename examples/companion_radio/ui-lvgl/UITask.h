#pragma once
// ui-lvgl: the rich (colour + touch) frontend of the UI Core. Wio Tracker L2
// first. All application state lives in the Core (../ui-core); this class owns
// only LVGL screens, display power and input. See docs/solo/developer/ui-core.md.

#include "../ui-core/Every.h"
#include <MeshCore.h>
#include <Arduino.h>
#include <helpers/ui/DisplayDriver.h>
#include <helpers/SensorManager.h>
#include <helpers/MultiSerialInterface.h>
#include <lvgl.h>
// A big zero-initialised static in PSRAM (ESP32): the internal RAM is what
// WiFi starts and joins on. Not for what DMA or an interrupt touches.
#if defined(ESP32)
  #include <esp_attr.h>
  #define PSRAM_BSS EXT_RAM_BSS_ATTR
#else
  #define PSRAM_BSS
#endif
#ifdef PIN_BUZZER
  #include <helpers/ui/buzzer.h>
#endif

#include "../UITaskBase.h"
#include "../NodePrefs.h"
#include "../Waypoint.h"
#include "../ui-core/UiCoreHost.h"
#include "../ui-core/ScreenLock.h"

// loop() waits on its own until something is due (lvport::idle, woken by a
// frame from the app): main.cpp adds no wait of its own.
#define UI_LOOP_IDLES 1

class UiCore;
class NearbyModel;
struct UiEvent;

namespace mapview { struct TileArea; }

// A popup that asks for one line of text: the field over the keyboard. `done`
// gets the keyboard's READY (OK) and CANCEL; the field is _nav_ta, the keyboard
// _nav_kb, until navClosePopup().
struct TextEntry {
  const char* title;
  lv_event_cb_t done;
  const char* text = nullptr;       // what the field starts with
  const char* hint = nullptr;       // placeholder
  size_t max_bytes = 0;             // UTF-8 bytes the field takes; 0 = no limit
  bool password = false;
  const char* accepted = nullptr;   // only these characters (lv_textarea_set_accepted_chars)
  bool words = false;               // a message: words are offered (Suggest.h)
  bool symbols = false;             // open on the digits / symbols page
  bool bare = false;                // no titled panel: the field straight on the dim, for the caller to add rows under it (returns the overlay)
};

namespace home {
// A conversation with something unread, for Home's clock page.
struct News { int channel; uint8_t key[4]; int pos; uint32_t ts; uint8_t unread; };   // channel -1: a contact, by its prefix
}

class UITask : public UITaskBase, public UiCoreHost {
public:
  UITask(mesh::MainBoard* board, MultiSerialInterface* serial) : UITaskBase(board, serial) {}

  void begin(DisplayDriver* display, SensorManager* sensors, NodePrefs* node_prefs);
  void loop() override;
  void notify(UIEventType t = UIEventType::none) override;
  void shutdown(bool restart = false) override;
  MyMesh::Listener* meshListener() override;
  // The screen as it is, re-rendered a band at a time into a small buffer
  // (no 150 KB frame at once): band(ctx, y0, rows, px) for each, px full
  // width (w) and `rows` lines of RGB565, top to bottom or (bottom_up, for
  // a BMP) bottom to top. false without the memory for even a thin band.
  // For takeScreenshot() and CMD_GET_SCREENSHOT (MyMesh, -D ENABLE_SCREENSHOT,
  // display type 2).
  typedef void (*ShotBand)(void* ctx, int y0, int rows, const uint16_t* px);
  bool captureBands(int& w, int& h, bool bottom_up, ShotBand band, void* ctx);
  bool shotWorthIt() const;   // anything new on the panel since the last screenshot
  // The panel as it is (w x h RGB565), kept up from then on; null without the
  // memory. Let go after a minute unread (loop()).
  const uint16_t* shotMirror(int& w, int& h);
  // The last frame sent, as big, let go with it; null without the memory.
  // fresh: new just now, nothing in it.
  uint16_t* shotSent(bool& fresh);
#define UI_SCREENSHOT_RGB565 1

  // UiCoreHost
  bool isViewingChannel(uint8_t channel_idx) override;
  bool isViewingDM(const uint8_t* pub_key) override;
  void onViewedHistoryGrew(bool channel) override { (void)channel; _thread_dirty = true; }
  void botSetGPS(bool on) override;
  void botBuzz(int seconds) override;
  void applySoundPrefs() override;
  void onSosRunning(bool running) override;
  int battPercent() override;
  bool cliCommand(const char* command, char* reply, int n) override;
#if FEAT_KID_MODE
  bool kidModeActive() const;
  void onKidModeChanged(bool on) override;
  void kidChannelPopup();
  void kidChannelPick(int idx);
  void kidModeRowTap();
  void kidUnlockPopup();
  void kidUnlockKey(const char* key);
  bool kidUnlockOpen() const;
  void kidUnlockClose();
#else
  constexpr bool kidModeActive() const { return false; }
#endif
#ifdef SOLO_TEST_HOOKS
  bool testCommand(const char* command, char* reply, int n);   // TestCommands.h
#endif
  // A screen opened by its name, for the tools that drive the UI (the sim's
  // pages and tests, hwtest's "idle"): the plain ones, each the same everywhere.
  // False for a name it doesn't know (the caller's own: map, gps, a page).
  bool showScreenNamed(const char* name);
  int frontValue(uint8_t k) override;   // Bluetooth, sound, tap to wake, theme, accent (SettingsCli)
  const char* frontChoice(uint8_t k, int i) override;
  void setFrontValue(uint8_t k, int v) override;
  int savedWifiCount() override;   // the networks Settings > WiFi keeps (SettingsCli)
  const char* savedWifiName(int i) override;
  const char* savedWifiPass(int i) override;
  void forgetSavedWifi(int i) override;
  void addSavedWifi(const char* ssid, const char* pass) override;

  // ── Navigation (called from LVGL event callbacks) ────────────────────────
  void showHome();
  void setHomePage(int page);
  void homeEdit(bool on);   // Home's apps: drag to move, tap to hide (hold an app)
  void homeAppDrop(int from, int to);
  void homeAppToggle(int pos);
  void goHome();                   // the side button: Home's clock page
  // The power button's menu (PowerMenu.h), the keys (KeyNav.h)
  void powerMenu();
  void powerMenuClose();
  void powerSos();
  bool powerMenuOpen() const;
  void powerMenuPick(int tile);
  // The quick panel, pulled down from the status bar (QuickPanel.h)
  void schemaRow(lv_obj_t* card, int idx);
  void quickPanelBuild();
  uint32_t powerButtonNap(uint32_t ms) const;   // PowerMenu.h
  bool quickPanelBegin();
  void quickPanelClose(bool animate);
  bool quickPanelOpen() const;
  void quickPanelRefresh();
  void quickPanelTile(int t, bool hold);
  void homeFieldSet(int slot, int field);
  void homeFieldOpen(int slot);      // a tap on a clock-page field: where its value comes from
  void homeSensorsPopup();
  void showChats();
  void showContacts();
  void nameFind();             // the search on this list: asked for, or ended (NameFind.h)
  void nameFindDone(bool ok);
  bool nameFindOn() const;
  void showSettings();
  void showSchemaSettings(int page);
  // Home > Admin: the repeaters / room servers to log in to (AdminScreen.h)
  void showAdminPick();
  // Settings > System > Firmware update (OtaScreen.h)
  void showOta();
  // Settings > Coverage map (CoverageUpload.h): MatterMap recording and upload, opt-in.
  void coverageSet(int what, int v);
  void coverageHomePopup();
  void coverageHomePick(int code);
  void coverageScrubHome();
  void coverageClear();
  bool coverageUpload(bool asked);
  void otaAction();
  void adminPick(int row);
  void pruneContacts();
  // GPS > Options: the position that stands in for the GPS while it's off;
  // Settings > Bluetooth (a tap on its row): the pairing PIN; Settings: factory
  // reset, asked twice (stage 1, 2; 3 erases).
  void ownPositionPopup();
  void ownPositionText(char* sub, size_t n);
  void ownPositionPick(int code);
  void ownPositionDone(bool ok);
  void clockText(char* b, size_t n);   // Time & units > Clock: the local date and time
  void clockSetPopup();
  void clockSetDone(bool ok);
  void clockSetApply();
  void blePinPopup();
  void blePinDone(bool ok);
  void factoryResetStep(int stage);
  void setBrightnessPct(uint8_t pct, bool save);
  uint8_t brightnessPct() const;
  const char* shownTitle() const { return _shown_title; }
  void applyDisplayPrefs() override;
  void applyLanguage() override;
  void languagePackChanged() override;
  void setSchemaValue(int idx, int v);
  void setMsgBanner(bool on);   // Settings > Display > Message banner
  void showNearby();
  void showMap(bool frame = true);   // in its current mode; frame: on the target, if there is one
  void openMap(bool nav, bool pick = false);   // the one map; false: from Nodes; pick: Route > Map repeater picking
  void mapLongPress(int x, int y);
  void mapZoom(int delta);
  void mapCenterOnMe();
  void mapPan(int dx, int dy);
  void mapOpenMarker(int idx);
  // Node detail > Route (RouteScreen.h) and picking its hops on the map
  void showRoute(const uint8_t* pub_key);
  void buildRoute();
  void routeRebuild();
  void routeStatus();
  uint32_t routeSig();
  void routePoll();
  void routeDiscRebuild();
  uint32_t routeDiscSig();
  void routeDiscNext(char* t, size_t n);
  void routeDiscover();
  void routeDiscTries(int sel);
  void routeUseFound(int code);   // found route code >> 1; bit 0: its way back, turned round
  void routeAct(uint8_t act);
  void routeOp(int code);
  void routeKeep();
  void showRoutePick();
  void buildRoutePick();
  void routePick(int row);
  void routeMapTap(const uint8_t* pub_key, uint8_t type);
  void routeMapDone();
  void routeShowDone();
  bool routeShowing() const { return _route_show; }
  void routeMapRefresh();
  void routeMapUndo();
  void routeMapFrame();
  void buildRouteBar(lv_obj_t* body);
  void mapFlowTick();
  const char* mapCrossName() const;
  bool onHome() const { return _screen == SCR_HOME; }
  int homeNewest(home::News* out, int max) const;   // HomeScreen.h
  bool homeNews(lv_obj_t* box);
  void homeCarry(int by);   // KeyNav.h
  bool onMap() const { return _screen == SCR_MAP; }
  bool mapPicksRoute() const { return _route_pick; }
  lv_obj_t* mapRouteBar() const;   // the bar while a route is picked or looked at
  void flowHistoryPopup();
  void flowReplay(int i);   // a history index, -1 all
  void flowReplayId(uint32_t id);   // the packet with that id, if it's still kept
  void mapFit(int32_t la0, int32_t la1, int32_t lo0, int32_t lo1);
  void mapDownloadPopup();
  // Map areas (MapAreas.h)
  void areaBuildLayer(lv_obj_t* body);
  void areaSelectBegin();
  void areaSelectEnd();
  void areaBar();
  void areaCorner();
  bool areaStepBack();
  bool areaSelecting() const;
  void areaSelectDownload();
  void areaSelectZmax(int d);
  void areaHandleDrag(int corner, int dx, int dy);
  void areaLayout();
  bool areaStartDownload(const mapview::TileArea& box, bool force, bool trails);
  void mapAreasPopup();
  void mapAreaPopup(int idx);
  void mapAreaAction(uint8_t act);
  void mapRegionsPopup();          // Map tools > Vector regions (MapRegions.h)
  void mapRegionPopup(int idx);
  void mapRegionAction(uint8_t act);
  void mapAreaRenameDone(bool ok);
  void areaPreviewEnd();   // back to the view from before a map area's preview
  void mapPreviewShow(lv_obj_t* panel);   // a trail's / route's points (navmap::pv) framed above its card
  void mapPreviewFrame();
  bool mapCardBack();
  void areaPreviewFrame();
  lv_obj_t* mapPreviewCard(const char* title);
  void mapPreviewEnd();                   // ... gone, the view back
  int  mapZoomLevel() const;
  void setTapWake(bool on);
  void mapDownloadClose();
  void mapDownloadStart();
  void mapDownloadStop();
  void mapDownloadResume();
  void mapDownloadDiscard();
  void setLiveTiles(bool on);
  void setTrails(bool on);
  void setHeadingUp(bool on);
  void mapTurnTick();
  bool mapFramed() const;
  void setVectorMap(bool on);
  void setMapLayer(int i);
  void simMapAt(const char* spec);      // "lat,lon,z" (the simulator)
  void simCompose(const char* text);    // the open thread's field: this text, keyboard up
  void simNavTarget(int32_t lat_1e6, int32_t lon_1e6);   // a waypoint as the navigation target
  UiCore& core() { return *_core; }   // sim tests
  void simDm();                         // the first chat contact's thread
  void simTrail();                      // a trail to walk back
  void simFlows();                      // packet flow lines over the map, as if just heard
  void simUnread();                     // read and new messages to open on
  void simSleep(bool on) { if (on) sleep(); else wake(); }
  void simLock(bool on) { if (on) lockScreen(); else unlockScreen(); }
  void simSend() { sendFromCompose(); } // the field, sent
#if defined(SIM_PLATFORM) && !defined(__EMSCRIPTEN__)
  bool simPinBuffersZero() const;
#if FEAT_KID_MODE
  bool simMapLiveOn() const;
  int  simTrailSyncCount() const;
  bool simMapFollow() const { return _map_follow; }
#endif
  int  simOtaLeaveCheck(int state, int hold_mode);
  int  simWifiOwnerHandoffCheck();
  int  simOtaDisableFinishSetup(int finish_state, bool forget_last = false);
  int  simOtaState() const;
#endif
  // Navigation map (NavMap.h)
  void navTargetsPopup();
  void navClosePopup();
  void navPick(int code);
  void navWaypointMenu(int idx);
  void navWaypointAction(uint8_t act);
  void navRenameDone(bool ok);
  void navMarkHere();
  void navAveragingCancel();
  void navAvgPill(bool on);
  void navToNode(const uint8_t* key, int32_t lat, int32_t lon, const char* name);
  void navToolsPopup(bool back = false);   // back: from a page it led to, as it was left
  void navToolAction(uint8_t act);
  void navSetShareTarget(int sel);
  void navWaypointsPopup();
  void navCoordsPopup();
  void navCoordsDone(bool ok);
  void shareToMessage(const char* text);
  void messageLocationAction(int idx, bool save);
  void showWifi();
  void wifiSetAllowed(bool on);
  void wifiScan();
  void wifiPick(int idx);
  void wifiOpenSaved(int idx);   // a saved network into the fields, to change its password
  void wifiTestShow(const char* msg, const char* ssid, const char* pass);   // a password check's outcome
  void wifiClockHold();   // keep a just-joined WiFi on until the clock hears from the network
  bool wifiCanStop() const;   // no active or held WiFi owner remains
  void wifiDropPending();     // drop opportunistic/pending WiFi holds and stop radio if idle
  void otaCancelPending();    // drop non-running OTA CONNECTING/CHECKED state when WiFi is disabled
  void coverageCancelPending(); // drop non-running coverage CONNECTING state when WiFi is disabled
  void wifiForget(int idx);      // (its button asks first: WifiScreen.h)
  void wifiSave();
  void wifiEdit(lv_obj_t* ta);
  void wifiKeyboardHide();
  void setNearbyFilter(uint8_t f);
  void setNearbySort(uint8_t s);
  void startNearbyScan();
  void closeScanPopup();
  void openScanNode(int row);
  void openNode(int row);
  void neighboursPopup(const uint8_t* pub_key, const char* name);   // whom a repeater hears
  void nodeAction(uint8_t action);
  void setKeyboardAlphabets(int main_idx, int alt_sel);
  void openChannel(uint8_t channel_idx);
  void openDM(const uint8_t* pub_key);
  void bannerOpen();   // the message banner tapped: its conversation
  void back();
  void sendFromCompose();
  int composeLimit() const;                 // bytes the open thread's message may take
  int composeLen(const char* typed) const;  // what `typed` takes once sent
  void setKeyboardVisible(bool show);
  void showToast(const char* text, uint32_t ms = 2500);
  // Clock tools (ClockScreen.h)
  void showClock();
  void clockTab(int tab);
  void showSun();         // Clock > Daylight
  void buildSun(lv_obj_t* body);
  void sunStep(int dir);  // a day on or back; 0: today
  void clockAction(uint8_t act);
  void setAlarm(int which, int v);
  void dismissRing();
  void snoozeRing();
  void ringKey();
  void pickAlarm(int i);
  void stopSnooze();
  // Sound (SoundScreen.h): the speaker, Settings > Sound, the melody editor
  void playMelody(const char* melody);   // through mute (alarms, previews)
  void stopMelody();
  bool melodyPlaying();
  int melodyNote();                      // the note sounding now, -1 silent
  void setSoundMode(int mode);
  void setSoundVolume(int level);
  void showMelodies(int slot);
  void melodySlot(int slot);
  void melodyPick(int idx);
  void melodySet(uint8_t which, int v);
  void melodyAction(uint8_t act);
  void conversationMelody(int v);
  void hearMelody(int slot);
#ifdef PIN_BUZZER
  // For the sim page's Web Audio speaker (sim_buzzer_* in UITask.cpp).
  bool isBuzzerPlaying() { return _buzzer.isPlaying(); }
  uint16_t buzzerFreqHz() const;
  uint8_t buzzerVolume() const { return _buzzer.getVolume(); }
#endif
  // Quick messages, placeholders, advert, Bluetooth (QuickScreen.h)
  void quickPopup();                 // the compose bar's "+"
  void quickSend(int slot);
  void quickInsert(int ph);
  void showQuickMsgs();
  void quickEdit(int slot);
  void quickEditDone(bool ok);
  void quickEditInsert(int ph);
  void advertPopup();
  void advertSend(bool flood);
  void setBluetooth(bool on);
  void markAllRead();
  // Settings > Radio (RadioScreen.h)
  void showRadio();
  void radioSet(int which, int v);
  void radioFreqPopup(bool repeater);   // the companion's frequency, or the repeater profile's
  void radioFreqDone(bool ok);
  // Settings > Radio: my presets, scopes (RadioExtras.h)
  void presetMenu(int slot);
  void presetAction(uint8_t act);
  void radioNamePopup(uint8_t what);
  void radioNameDone(bool ok);
  void showScopes();
  void scopeMenu(int idx);
  void scopeAction(uint8_t act);
  // Home > Repeater (RepeaterScreen.h)
  void showRepeater();
  void repeaterSet(int which, int v);
  void repeaterScopesPopup();
  void repeaterScopeSet(uint8_t i, bool on);
  // Channels (ChannelScreen.h)
  void channelMenu(int idx);
  void channelSet(uint8_t which, int v);
  void channelAction(uint8_t act);
  void channelQrPopup(int idx);
  void showChannelEdit(int idx);
  void channelEditType(int type);
  void channelEditHex(bool hex);
  void channelEditField(lv_obj_t* ta);
  void channelEditKbHide();
  void channelEditSave();
  // Remote admin (AdminScreen.h)
  void openAdmin(const uint8_t* pub_key);
  void adminTab(int tab);
  void adminRow(int row);
  void adminValue(uint8_t act);
  void adminChoice(int idx);
  void adminLogin(bool ok);
  void adminTextDone(bool ok);
  void adminCancelWait();
  // Bot settings (BotScreen.h)
  void showBot();
  void botTab(int tab);
  void botRow(int row);
  void botToggle(int row, bool on);
  void botCmd(int id, bool on);
  void botGap(int idx);
  void showSos();                        // SosScreen.h
  void sosSheet();                       // the slider that starts one
  void sosTest();                        // a trial, or its view
  void sosOpen();                        // the running one's view
  void sosButton();                      // Cancel / Hide, or a physical button
  void sosRow(int row);
  void sosSet(int what, int val);
  void sosChannel(int idx, bool on);
  void sosContact(int idx);
  void sosTextDone(bool ok);
  void botPick(int idx);
  void botHour(uint8_t act);
  void botTextDone(bool ok);
  // ConversationScreen.h
  void openRoom(const uint8_t* pub_key);
  void roomLoginPopup(const uint8_t* pub_key);
  void roomLoginDone(bool ok);
  void conversationMenu(const uint8_t* pub_key);   // nullptr: the open thread's
  void conversationAction(uint8_t act);
  void deletePopup(int ch, const uint8_t* pub_key);   // a channel (ch >= 0) or a contact / room
  void deletePicked(uint8_t what);                     // UiCore::DeleteWhat
  void conversationNotif(int v);
  void messageMenu(int idx);
  void messagePopupTick();
  void messageAction(uint8_t act, lv_obj_t* lbl);
  void chatFold(int which);
  void chatTab();                                // ChatTabs.h
  void chatRow(lv_obj_t* row, intptr_t arg);
  void toggleChatFilter(uint8_t which);
  // DeviceScreen.h
  void nodeNamePopup();
  void nodeNameDone(bool ok);
  void powerPopup(bool restart);
  void unlockScreen();
  void threadScrolled(bool end);      // the conversation scrolled (ThreadView.h)
  // Saved trails on the SD card (NavMap.h)
  bool saveTrailToCard(char* name_out, size_t n);
  void savedTrailsPopup();
  void trailSummaryPopup();           // the live trail's: after Stop
  void trailCard(const char* title, const char* act_text, uint8_t act, uint8_t map_act, uint32_t secs);
  void savedTrailPopup(int idx);      // -1, -2: the device's own
  void savedTrailAction(uint8_t act);
  void navFrameTrail();
  // Planned routes (RouteMap.h)
  void routesPopup();
  void routePopup(int slot);
  void routeGpxPopup();
  void routeImport(int idx);
  void routeImportTick();
  void routeAction(uint8_t act);
  void navFrameRoute();
  void navPollRoute();
  void buildRouteLayer();
  void layoutRoute(double scale);
  void refreshRouteTools();
  // Settings > Backup (BackupScreen.h)
  void showBackup();
  void buildBackup();
  void backupEdit();           // the password field tapped: the keyboard
  void backupKeyboardHide();
  void backupSave();
  void themeRestartTick();     // SettingsPages.h: the console's theme change, from the loop
  void backupOpen(int idx);    // a file of /backup tapped: opened, the parts to put back
  void backupOpenWith(int idx, const char* pw);
  void backupAskPassword(int idx, bool wrong);   // an encrypted file: its own password, in a popup
  void backupPasswordDone(bool ok);
  void backupTap(int act);     // the popups' buttons
  void backupBack();           // Back: the popup, then the keyboard, then the screen
#ifdef SOLO_TEST_HOOKS
  bool backupTestCommand(const char* cmd, char* reply, int n);   // bksave, bkload, bkls
#endif
  // Settings > Storage (StorageScreen.h)
  void showStorage();
  void showGps(bool from_settings);
  void buildGps();
  void refreshGps();
  void buildStorage();
  void storageGroup(int part);
  void pollStorage();
  void storageKeep(int idx);
  void storageClearHistory();
  void storageLiveCap(int idx);
  void storageClearLive();
  const char* cardInUse() const;   // what needs the card right now, nullptr: it can be let go
  void cardRelease();
  void storageFormatAsk();    // Storage > Format card: the popup (first confirmation)
  void storageFormatTap(bool go);   // its buttons: Format twice (the second confirmation), or Cancel
  void usbPoll();              // a computer plugged in: offer the SD card as a USB drive
  void usbTap(bool drive);
  void usbLend();              // Storage > Lend to a computer
  bool usbPanelUp() const;     // that popup's buttons
  bool locked() const;
  void pinKey(const char* key);        // the lock screen's keypad
  bool pinReturn();                    // arrow keys: Return deletes a digit
  void pinSetupPopup();                // Settings > Display > Screen PIN
  void pinSetupKey(const char* key);
  void pinRemove();
  void pinRowRefresh();
  void accentRow(lv_obj_t* body);   // Settings > Display > Accent colour
  void setAccent(int idx);
  void showDiag();
  void showDiagTab(int tab);   // diagview TAB_*
  void diagTab(int tab);
  void diagResetPopup();
  void diagReset();
  void diagNoiseRun();
  void showCompass();
#if HAS_COMPASS
  void showCompassCal();   // CompassCal.h
#if HAS_SDR
  void showReceiver();     // ReceiverScreen.h
  void showFm();           // SdrScreen.h
  void showSpectrum();
  void showSonde();        // SondeScreen.h
  void showScan();         // ScanScreen.h
  void showUsbRx();        // UsbRxScreen.h
  bool iqCommand(const char* command, char* reply, int n);
  void sondeStep(int by);
  void sondeMap();
  void sondeGo();
  void sondeSave();
#endif
#endif
#if HAS_SDR || HAS_DRONE_RX   // HAS_AIR (Board.h)
  void showAir();          // AirScreen.h
  void airMap();
  void airGo();
  void airPick(int key);
#endif
#if HAS_WIDE_RX
  void showWide();         // WideScreen.h
#endif
  void showGallery();
  void galleryTab(int tab);
  void galleryPage(int page);
  bool galleryOpen(int i);           // a screenshot on the whole screen
  void galleryStep(int d);
  void galleryViewAction(uint8_t act);
  void galleryTrail(int idx);        // -1, -2: the device's own
  void galleryRoute(int slot);       // a planned route: its card on the map
  void galleryGpx(int idx);          // a .gpx on the card: imported, then its card
  void showFlashlight();   // Flashlight.h
  void flashlightClose();
  bool flashlightOn() const;
  void showBattCurve();            // Settings > Power > Battery curve (BatteryScreen.h)
  void refreshBattCurve();
  int  battMv() const { return _batt_mv; }   // smoothed cell voltage, 0 before the first read
  NodePrefs* prefsMut() const { return _prefs; }   // for the free helpers that change a setting
  void favTap(int slot);
  void favHold(int slot);
  void favAction(uint8_t act);
  void favPick(int code);
  void pinPopup(bool channel, uint8_t ch_idx, const uint8_t* pub_key);
  void pinTo(int slot);
  void setGps(bool on);
  // What needs the GPS while it's off: asked first ("GPS is off"), then done
  // once it's turned on (GpsScreen.h).
  enum GpsAsk : uint8_t { GA_TRAIL, GA_SHARE, GA_TRACKBACK, GA_CENTRE, GA_FIX };
  bool gpsAsked(GpsAsk what);    // true: it was off, the question is up
  bool ensureGps(GpsAsk what);   // true with a fix; else asks, or says it's waiting
  void gpsAskDone(GpsAsk what);

  // Kept for main.cpp's sim hooks (ui-new API).
  void openContactDM(const ContactInfo& ci) { openDM(ci.id.pub_key); }
  void openAdminFor(const ContactInfo& ci, bool from_picker) { (void)from_picker; openAdmin(ci.id.pub_key); }
  void openRouteFor(const uint8_t* pub_key) { showRoute(pub_key); }
  void openMessagesList() { showChats(); }   // sim harness
  bool openNodesMap() { openMap(false); return true; }   // sim harness
  void statusBarSync();   // up or hidden, by the screen's title bar (UITask.cpp)

  void keepTrail();   // before the device goes off or restarts
  void ownWords();    // gathered for the words offered (Suggest.h)
#if HAS_SDR
  bool sdrRoom(bool samples = true);   // memory for them, before one opens
  void sdrStop();     // the receiver's screens give the radio back (SdrScreen.h)
#endif

private:
  enum Screen : uint8_t { SCR_HOME, SCR_CHATS, SCR_CONTACTS, SCR_THREAD, SCR_SETTINGS, SCR_NEARBY, SCR_NODE, SCR_MAP, SCR_WIFI, SCR_SETTINGS_NAV, SCR_CLOCK, SCR_RADIO, SCR_CHANNEL_EDIT, SCR_ADMIN, SCR_BOT, SCR_DIAG, SCR_COMPASS, SCR_SCOPES, SCR_REPEATER, SCR_MELODY, SCR_QUICK, SCR_ADMIN_PICK, SCR_OTA, SCR_STORAGE, SCR_GPS, SCR_BATT, SCR_ROUTE, SCR_ROUTE_PICK, SCR_GALLERY, SCR_SOS, SCR_BACKUP, SCR_COMPASS_CAL, SCR_FM, SCR_SPECTRUM, SCR_SONDE, SCR_SCAN, SCR_AIR, SCR_USB_RX, SCR_RECEIVER, SCR_WIDE };

  void buildStatusBar();
  void refreshStatusBar();
  void fitHeader();
  lv_obj_t* newScreen(const char* title, bool with_back);
#if FEAT_KID_MODE
  static bool kidScreenAllowed(Screen s);
  static void kidDisableControls(lv_obj_t* root, lv_obj_t* keep = nullptr);
  static void kidDisableRow(lv_obj_t* row);
  void kidLockUi(lv_obj_t* root, lv_obj_t* keep = nullptr);
  void kidScrubPin();
#else
  static void kidDisableRow(lv_obj_t*) {}
  void kidLockUi(lv_obj_t*, lv_obj_t* = nullptr) {}
#endif
  void firstFrame();
  void keysFirstLook();   // KeyNav.h
  bool hintsWanted();
  bool _first_frame = false;
  void showSplash();   // Splash.h
  // The screen being shown: newScreen()'s, already while it slides in (popups
  // and keyboards go on it, not on the one sliding out).
  lv_obj_t* screen() const { return _scr ? _scr : lv_screen_active(); }
  void buildHome();
  void buildHomeClock(lv_obj_t* box);
  void buildHomeMap(lv_obj_t* box);
  void homeFieldText(uint8_t field, char* buf, int n);
  bool homeMapFit();
#ifdef UI_PERF_TEST
  void perfMap(bool reset = false);
  void perfLayers();
  void perfWalk();   // PerfTest.h: loop()'s self-driving walk through the screens
  void perfNearbyAgain() { _nearby_sig = 0; refreshNearbyList(); }
#endif
  void homeMapLayout();
  void homeMapLoop();
  void refreshHome();
  uint32_t homeShows();
  void homeSwipePoll();
  void buildChats();
  void refreshChats();
  void fillChats();
  void chatTabs(lv_obj_t* body);   // ChatTabs.h
  void fillChatTabs();
  lv_obj_t* chatRows() const;      // the virtual list of Messages: a tab's, or the whole page
  void buildContacts();
  void fill(void (UITask::*fn)(int), int from, int to);
  void then(void (UITask::*fn)(int), int arg);
  void fillStart(int n, int first, void (UITask::*row)(int));
  void fillStep();
  void fillTick();
  void fillFlush();
  int fillPending() const;
  void buildSettings();
  static const int SETTINGS_GROUPS = 6;
  void settingsGroup(int i);
  void buildSchemaSettings();
  void schemaRows(lv_obj_t* body, uint8_t page);
  void schemaSection(int i);
  void schemaExtras(int page);
  void showMapOptions(uint8_t section);
  void msgBannerRow(lv_obj_t* card);
  void buildKeyboardPage(lv_obj_t* body);
  void buildAboutPage(lv_obj_t* body);
  void buildAdminPick();
  void buildOta();
  void refreshOta();
  void otaTick();
  void coverageBegin();
  void coverageTick();
  void coverageStartTask();
  void coverageStatusText(char* st, size_t n);
  void buildCoveragePage(lv_obj_t* body);
  bool coverageBusy() const;
  void otaLeave();
  bool otaBusy() const;
  bool wifiInUse() const;   // a map download or an update holds the WiFi
  void buildNearby();
  void refreshNearbyList();
  uint32_t nearbySignature() const;
  void showScanPopup();
  void refreshScanPopup();
  void buildMap();
  void buildMapLayers(lv_obj_t* body);     // MapScreen.h: buildMap()'s pieces
  void buildMapControls(lv_obj_t* body);
  void layoutMap();
  void layoutMapMarks(double left, double top, int w, int h);
  void mapLoop();
  void rebuildMapMarkers();
  void rebuildNodeMarkers();
  void addMapMark(uint8_t kind, int idx, int32_t lat_e6, int32_t lon_e6, uint32_t col, const char* text, bool sos = false);
  void mapPointToLatLon(int x, int y, int32_t& lat_e6, int32_t& lon_e6) const;
  double mapCenterBias() const;
  void mapShowWorld(double wx, double wy, int z, double bias = 0);
  int mapBottomH() const;
  void mapPlaceBottom();
  void mapCardPlace(lv_obj_t* panel);
  void buildNavLayers();
  void buildNavControls(lv_obj_t* body);
  void rebuildNavMarkers();
  bool navTrailSync();
  bool trailJournalTick(bool now = false);   // NavMap.h: the live trail's copy on the card
  void trailJournalRestore();
  void layoutNav();
  void refreshNavBar();
  void navFrameTarget();
  void navFitView();
  void navSetTarget(uint8_t kind, const uint8_t* key, int32_t lat, int32_t lon, const char* name);
  lv_obj_t* navPopupPanel(const char* title, bool full, bool bottom = false);
  lv_obj_t* navTextEntry(const TextEntry& t);   // popup + one-line field + keyboard (NavMap.h)
  void navRenamePopup(int idx);
  void navAddWaypoint(int32_t lat, int32_t lon);
  void navDropAt(int x, int y);
  void navSpotPopup(int32_t lat, int32_t lon);
  void placeCard(lv_obj_t* parent, int32_t lat, int32_t lon);
  void refreshNavTools();
  void navPollAveraging();
  bool navCurrentTarget(int32_t& lat, int32_t& lon, char* name, int n, bool& person, bool& set);
  bool exportTrailGpx(char* name_out, size_t n);
  void mapDownloadTick();
  void wifiClockTick();             // the clock from NTP while WiFi is up (LvglPort.h ntpStart())
  bool _ntp_on = false;
  uint32_t _ntp_hold_ms = 0;        // a password check's connection kept for the clock (wifiClockHold)
  void mapLiveBegin();
  void refreshDownloadPopup();
  void buildWifi();
  void pollWifiScan();
  void buildNode();
  void refreshNode();
  void buildThread();
  void threadOpenAt(int first);
  void reopenThreadIfUnread();
  void reopenThread();
  bool threadInView() const;   // a thread on a lit, unlocked screen
  void refreshThread();
  uint32_t threadRowKey(int i) const;     // ThreadView.h: refreshThread()'s pieces
  uint32_t threadRowState(int i) const;
  void buildThreadRow(int i, bool room);
  bool patchThread(int n, bool room);
  void rebuildThread(int n, bool room);
  void threadBarSync();
  void refreshThreadAges();
  uint32_t threadSignature() const;
  void buildClock();
  void buildRadio();
  void rebuildRadio();
  void rebuildSchemaSettings();
  void rebuildInPlace(void (UITask::*build)());
  void rebuildSoon(void (UITask::*fn)());   // after the switch that asked for it has moved
  void radioGroup(int i);
  void buildRadioExtras(lv_obj_t* body);
  void buildScopes();
  void buildRepeater();
  void rebuildRepeater();
  void repeaterGroup(int i);
  void repeaterRelays();
  void buildSoundRows(lv_obj_t* body, bool top);
  void buildMelodies();
  void buildQuickMsgs();
  bool sendThreadText(const char* text);
  void refreshMelody();
  void melodySave();
  void radioCloseFreq();
  void buildChannelEdit();
  void buildAdmin();
  void buildBot();
  void refreshAdminStatus();
  void adminLeave();
  void adminPoll();
  void roomPoll();
  void lockScreen();
  void refreshLock();
  void clearPinBuffers();
  bool lockCardNow(void* out);   // LockCard.h
  void lockCardShow();
  void lockPoll();
  bool sosViewOpen() const;
  void sosViewClose();
  void sosLive();
  void sosRefresh();
  void sosButtonHeld();
  void sosStart();
  void pollPowerButton();
  void pollKeys();
  void mapKeys(uint8_t held, uint8_t down, uint8_t up, uint32_t now);   // MapKeys.h
  bool mapKeysOn(lv_obj_t* root);
  void mapCross(int& x, int& y) const;
  void crossWorld(double& x, double& y) const;
  void mapKeysToBar();
  void mapWheelAlone(bool on);
  void mapCrossPlace();
  bool mapWheelOpen() const;
#if HAS_SDR
  void sdrTick();          // SdrTick.h
  void sondeTick();        // SondeScreen.h
  void sondeShow();
  void scanTick();         // ScanScreen.h
  void scanKey(uint8_t key);
  void usbRxTick();        // UsbRxScreen.h
  bool usbRxAlive();
  bool sondePlace(int32_t& lat, int32_t& lon) const;
  bool sondeOnMap() const;
  void sondeLayer(lv_obj_t* marks);
  void sondeLayout(double scale);
  void sondeMarks();
  void sondeMark(int i);
  bool sdrReturn();
  bool sdrPlaying() const;
  bool sdrOn() const;
  void sdrKeys(uint8_t held, uint8_t down, uint8_t up, uint32_t now);
  bool sdrKeysOn(lv_obj_t* root) const;
#else
  bool sdrOn() const { return false; }
#endif
#if HAS_SDR || HAS_DRONE_RX   // HAS_AIR (Board.h)
  void airLoop();          // AirScreen.h
  void airTick();
  void airShow();
  void airKey(uint8_t key);
  void airMarks();
  void airMark(int key);
  bool airOnMap() const;
  bool sondeFrom(int32_t& lat, int32_t& lon) const;   // HearParts.h
#endif
#if HAS_WIDE_RX
  void wideTick();         // WideScreen.h
  void wideStop();
  bool wideOn() const;
  void wideKeys(uint8_t held, uint8_t down, uint8_t up, uint32_t now);
  bool wideKeysOn(lv_obj_t* root) const;
#else
  bool wideOn() const { return false; }
#endif
  void mapWheel(bool open);
  void keyArrow(uint8_t key, bool fresh);
  void keyReturn();
  void sosPoll();
  void sosTick();
  void buildSos();
  void favGrid(lv_obj_t* grid);
  void favRefresh();
  int unreadTotal();   // DMs, channels and rooms
  void buildDiag();
  void diagSection(int sec);
  void refreshDiag();
  void sampleHistory();            // DiagScreen.h: History's readings, from loop()
  void fillHistory();
  void buildCompass();
  void buildGallery();
  void galleryTick();
  void galleryCloseView();
  void galleryBack();                // the full view closes, else Home
  void refreshCompass();
#if HAS_COMPASS
  void pollCompassCal();
#endif
  void favPickPopup(int slot);
  void adminValuePopup();
  void adminTextPopup(const char* text, bool digits);
  void adminReplyPopup(const char* text);
  bool radioPopupOpen() const;
  void refreshClock();
  void showRing(const char* text);
  void hideRing();
  void drainCoreEvents();
  void userInput();   // a key or a touch, the screen on or off
  void notifyMessage(const UiEvent& ev);
  void onMessageArrived(const UiEvent& ev);
  void wake();
  void sleep();
  void toggleMute();
  void takeScreenshot();
  Every _next_wake_poll;
  Every _next_touch_poll;   // tap to wake, while the screen is off
  bool _wake_down = false;
  uint32_t _wake_since_ms = 0;   // when the top button went down
  uint32_t autoOffMillis() const;
  uint32_t idleMillis(uint32_t lv_next);
  void pollButtons();             // loop()'s pieces (UITask.cpp)
  void autoSleep();
  void debugProbes();
  void pollScreen();
  bool cpuNeeded();
  bool dozeOk();
  void checkLowBattery();

#ifdef PIN_BUZZER
  genericBuzzer _buzzer;
  char _notif_mel_buf[220];    // a user melody's RTTTL while it plays (the player copies it)
#endif
  // Who the message being notified came from (SoundNotifier's overrides).
  bool    _notif_dm_valid = false;
  uint8_t _notif_dm_prefix[4] = {0};
  int     _notif_ch_idx = -1;

  DisplayDriver* _display = nullptr;
  SensorManager* _sensors = nullptr;
  NodePrefs*     _prefs = nullptr;
  bool _gps_from_settings = false;   // GPS screen: Back returns there (else Home)
  UiCore*        _core = nullptr;

  Screen   _screen = SCR_HOME;
  // What newScreen() last loaded, for the slide direction (Anim.h)
  Screen    _shown_screen = SCR_HOME;
  char      _shown_title[32] = "";
  bool      _nav_back = false;       // set by back() around the screen it shows
  lv_obj_t* _scr = nullptr;          // the screen newScreen() built (active once its slide starts)
  static int screenDepth(Screen s);
  Screen   _direct = SCR_HOME;       // the page opened from outside its list (jumped()): Back leads Home; SCR_HOME: none
  static bool jumped(Screen from, Screen to);
  bool     _quick_from_thread = false;   // Quick messages opened from a conversation: Back returns there
  bool     _asleep = false;
  Every _next_status;
  Every _next_thread_check;
  Every _next_thread_ages;
  Every _next_trackback;
  Every _next_frame;     // KeyNav.h: where the frame is, looked at again
  Every _next_doze;      // asleep: whether the clock may doze, looked at every 2 s
  uint32_t _theme_restart_ms = 0;  // a theme set from the console: restart then (0: none); asleep too
  Every _next_clock;
  uint32_t _clock_pending = 0;   // Clock: the time typed in, while asked about going back
  uint8_t  _settings_page = 0;   // settings::Page shown in SCR_SETTINGS_NAV
  lv_obj_t* _ota_status = nullptr;
  lv_obj_t* _cov_status = nullptr;   // Settings > Coverage map: the live line
  lv_obj_t* _ota_bar = nullptr;
  lv_obj_t* _ota_btn = nullptr;
  lv_obj_t* _ota_btn_lbl = nullptr;
  uint32_t _map_left_ms = 0;          // when the map was left, for dropping live tiles' WiFi
#if FEAT_KID_MODE
  bool     _map_live_defer = false;   // mapLiveBegin() deferred while asleep or locked
#endif
  bool     _admin_from_pick = false;   // Admin opened from its Home tile (back returns there)
  uint16_t _batt_mv = 0;         // smoothed, read every 8 s: the status bar and the low-battery shutdown
  Every _next_batt;
  lv_obj_t* _prune_lbl = nullptr;
  // Screen PIN (DeviceScreen.h): a salted hash in NodePrefs (ui-core/ScreenLock.h)
  bool pinSet() const { return _prefs && screenlock::isSet(*_prefs); }
  bool      _tap_wake = true;      // a touch wakes the dark screen (NVS)
  char      _pin_entry[9] = "";    // digits typed so far
  char      _pin_new[9] = "";      // setup: the first entry, waiting for its confirmation
  screenlock::Attempts _pin_tries;

  // Open conversation (SCR_THREAD)
  bool     _thread_is_channel = false;
  int      _thread_skip = 0;          // newest messages below the 50 built (the window moves as it scrolls)
  bool     _thread_to_end = false;    // the next refresh scrolls down to the newest (a message sent)
  int      _thread_new = -1;          // on opening: newest-first index of the first unread (-1: none)
  uint32_t _thread_new_key = 0;       // and that message, marked with "New" while the thread is open
  bool     _thread_new_on = false;
  int      loadThreadPage(int& total);
  uint8_t  _thread_channel = 0;
  uint8_t  _thread_key[PUB_KEY_SIZE] = {0};
  bool     _thread_dirty = false;
  uint32_t _thread_sig = 0;

  // Widgets
  lv_obj_t* _status_time = nullptr;
  lv_obj_t* _status_icons = nullptr;   // a row of icon labels, rebuilt with the state
  lv_obj_t* _status_batt = nullptr;
  lv_obj_t* _status_chg = nullptr;    // the charging bolt, green, left of the battery
  char      _status_sig[128] = "";      // what the icon row shows, to skip unchanged rebuilds
  lv_obj_t* _toast = nullptr;
  lv_timer_t* _toast_timer = nullptr;
  uint16_t    _toast_seq = 0;   // each toast shown counts one (tools/hwtest.py's "ui": the same text twice)
  lv_obj_t* _home_clock = nullptr;
  lv_obj_t* _home_date = nullptr;
  lv_obj_t* _home_unread = nullptr;
  lv_obj_t* _header = nullptr;    // current screen's title bar (nullptr on Home)
  lv_obj_t* _hdr_clock = nullptr;   // its time and battery, at the right end
  lv_obj_t* _hdr_title = nullptr;   // its title, which the battery's level gives way to
  lv_obj_t* _hdr_time = nullptr;
  lv_obj_t* _hdr_batt = nullptr;
  lv_obj_t* _body = nullptr;
  lv_obj_t* _thread_list = nullptr;
  lv_obj_t* _compose_ta = nullptr;
  lv_obj_t* _keyboard = nullptr;

  // Nearby (SCR_NEARBY) / node detail (SCR_NODE); list data in NearbyModel
  NearbyModel* _nearby = nullptr;
  NearbyModel* _scan = nullptr;    // NODE_DISCOVER results: nodes in range now (popup over the list)
  bool      _scanning = false;
  bool      _node_from_scan = false;
  uint32_t  _scan_sig = 0;
  lv_obj_t* _scan_overlay = nullptr;
  lv_obj_t* _scan_list = nullptr;
  lv_obj_t* _scan_status = nullptr;
  uint32_t  _scan_until_ms = 0;
  uint32_t  _nearby_sig = 0;
  Every  _next_compass;
  Every  _next_nearby;
  bool      _pinging = false;
  uint32_t  _ping_started_ms = 0;
  uint32_t  _ui_started_ms = 0;   // begin(): the side button held soon after is the CLI rescue
  lv_obj_t* _nearby_list = nullptr;
  lv_obj_t* _nearby_status = nullptr;
  lv_obj_t* _node_info = nullptr;
  lv_obj_t* _node_ping = nullptr;
  lv_obj_t* _node_delete_lbl = nullptr;
  lv_obj_t* _node_path_lbl = nullptr;
  bool      _node_from_map = false;
  lv_obj_t* _route_status = nullptr;     // Route screen (RouteScreen.h)
  lv_obj_t* _route_list = nullptr;
  lv_obj_t* _route_trace_btn = nullptr;
  lv_obj_t* _route_save_btn = nullptr;
  lv_obj_t* _route_probe_row = nullptr;   // "Find where it stops", after a trace with no reply
  lv_obj_t* _route_note = nullptr;
  lv_obj_t* _route_disc = nullptr;        // Discover: the tries, its progress, the routes found
  uint32_t  _route_disc_shown = 0xFFFFFFFF;   // what routeDiscRebuild() drew (routeDiscSig())
  lv_obj_t* _route_keep_btn = nullptr;    // header: Keep (accent while kept)
  uint32_t  _route_shown = 0xFFFFFFFF;     // what routeRebuild() drew (routeSig())
  Every  _next_route;
  Every  _next_flow;            // the map's packet flow repaint
  uint8_t   _flow_legend_tick = 0;        // its legend, every 10th repaint
  bool      _route_pick = false;         // the nodes map taps repeaters into the route
  bool      _route_show = false;         // the nodes map shows a message's route (_core->hop_route)
  lv_obj_t* _route_bar = nullptr;
  lv_obj_t* _route_lbl = nullptr;

  // Map (SCR_MAP): view centre in fractional tile coords at zoom _map_z
  double    _map_cx = 0, _map_cy = 0;
  int       _map_z = 0;             // 0 = not initialised yet
  bool      _map_follow = true;     // keep centred on own position until panned
  bool      _map_pending = false;   // visible tiles still to decode
  Every  _next_map_marks;
  lv_obj_t* _map_area = nullptr;
  lv_obj_t* _map_tiles[6] = {nullptr};
  lv_obj_t* _map_marks = nullptr;
  lv_obj_t* _map_me = nullptr;
  lv_obj_t* _map_zoom_lbl = nullptr;
  lv_obj_t* _map_center_btn = nullptr;   // accent while the map follows you
  Every  _next_follow;
  lv_obj_t* _map_hint = nullptr;
  lv_obj_t* _map_dl_pill = nullptr;     // download progress over the map
  lv_obj_t* _dl_overlay = nullptr;      // download popup
  lv_obj_t* _dl_info = nullptr;
  lv_obj_t* _dl_bar = nullptr;          // progress while downloading
  lv_obj_t* _dl_err = nullptr;          // failures, one line
  lv_obj_t* _dl_sub = nullptr;
  lv_obj_t* _dl_start_lbl = nullptr;
  lv_obj_t* _dl_job_row = nullptr;      // "Unfinished ... Resume" in the popup
  lv_obj_t* _dl_job_lbl = nullptr;
  uint8_t   _dl_last_state = 0;

  // The map (SCR_MAP)
  bool      _map_nodes = false;       // opened from Nodes: their markers too, Back returns there
  Every  _next_nav_bar;
  lv_obj_t* _nav_bar = nullptr;       // target bar along the bottom
  lv_obj_t* _nav_title = nullptr;
  lv_obj_t* _nav_info = nullptr;
  lv_obj_t* _nav_clear = nullptr;
  lv_obj_t* _nav_overlay = nullptr;   // target list / waypoint menu / rename
  lv_obj_t* _nav_ta = nullptr;
  lv_obj_t* _nav_kb = nullptr;
  lv_obj_t* _nav_del_lbl = nullptr;
  Waypoint  _nav_wp = {};             // waypoint the menu / rename is about
  lv_obj_t* _nav_rec = nullptr;       // "REC 1.2 km  LIVE 58m" pill
  lv_obj_t* _nav_avg_pill = nullptr;  // GPS averaging progress (tap: cancel)
  lv_obj_t* _nav_trail_lbl = nullptr; // tools panel
  lv_obj_t* _nav_route_lbl = nullptr; // tools panel: the route followed (RouteMap.h)
  lv_obj_t* _nav_trail_btn = nullptr;
  lv_obj_t* _nav_reset_lbl = nullptr;
  lv_obj_t* _nav_share_lbl = nullptr;
  lv_obj_t* _nav_share_btn = nullptr;
  lv_obj_t* _nav_tb_btn = nullptr;
  int32_t   _nav_spot_lat = 0, _nav_spot_lon = 0;   // the spot a long-press picked
  char      _share_text[96] = "";     // waiting for a conversation to be picked (shareToMessage)

  // WiFi settings (SCR_WIFI)
  bool      _wifi_scanning = false;
  lv_obj_t* _wifi_ssid = nullptr;
  lv_obj_t* _wifi_pass = nullptr;
  lv_obj_t* _wifi_kb = nullptr;
  lv_obj_t* _wifi_list = nullptr;
  lv_obj_t* _wifi_status = nullptr;
};
