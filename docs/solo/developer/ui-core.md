# UI Core

[Go back](../README.md)

How the on-device interface is put together: what is shared, what each
interface does by itself, and where a new piece goes. The details of a part
are in the comment at the top of its file; this page says which file.

Solo has two interfaces ("frontends") over one core:

| | Boards | Drawn with | Input |
| --- | --- | --- | --- |
| `ui-new` | every board but the L2: OLED, LCD, e-ink | `DisplayDriver`, one frame at a time ([UI framework](./ui-framework.md)) | keys: joystick, buttons, one button, CardKB |
| `ui-lvgl` | Wio Tracker L2 | LVGL 9, a tree of objects | touch, two buttons |

**UI Core** (`examples/companion_radio/ui-core/`) is everything they have in
common: what the device knows and does, with no drawing in it. A feature or a
fix made there reaches both. What each kind of screen shows is in the
[feature matrix](./feature-matrix.md).

## How it fits together

```
 app (USB, BLE)          radio
        │                  │
        └──── MyMesh ──────┘
           │         ▲
  Listener │         │ send, savePrefs, contacts, channels
           ▼         │
         UiCore ─────┘   models, engines, settings
           │   ▲
   events, │   │ actions (plain methods), state read directly
 UiCoreHost│   │
           ▼   │
     UITask of ui-new or ui-lvgl ── display, keys / touch, sound, power
```

- **`MyMesh` → Core.** `MyMesh` knows no UI. It reports through
  `MyMesh::Listener` (`MyMesh.h`), upstream's interface with Solo's own calls
  added, each doing nothing by default. `UiCore` is that listener;
  `main.cpp` gets it from `UITaskBase::meshListener()`.
- **Core → frontend, usually:** an event. An engine pushes a `UiEvent`
  (`UiEvents.h`: a message arrived, the alarm rings, a target reached) and the
  frontend takes it from the queue in its own `loop()` (`drainCoreEvents()`)
  and shows it its own way. The queue is short and drops the oldest, so an
  event is only a hint: the state itself stays readable on the engine.
- **Core → frontend, when the answer is needed now:** `UiCoreHost`. Is this
  conversation on screen? What is the battery at? Apply this brightness. These
  calls come from the middle of mesh processing, so they must not draw or wait.
- **Frontend → Core:** ordinary calls (`sendDirectText()`, `startSos()`,
  `setGpsEnabled()`) and reading the engines, which are public members of
  `UiCore`.
- **`UITaskBase`** (`UITaskBase.h`) is what both `UITask`s give `main.cpp`: the
  loop, the link to the app, and one way to switch off or restart, which saves
  everything first.

Each frontend makes one `UiCore` in `begin()` and calls its `loop()` on every
pass, before it drains the events.

## What is in the Core

Models hold data, engines act over time (`begin()`, `loop()`), controls are
sets of functions over the settings that both frontends call.

| Subject | Files |
| --- | --- |
| Messages | `MessageHistory.h` (in RAM: delivery, resends, unread), `HistoryLog.h` (on flash, `HIST_FLASH`), `DmUnreadTable.h`, `UnreadKeep.h` (the unread counts across a restart), `MessageText.h` (placeholders, quick messages) |
| Channels, contacts, rooms | `ChannelControl.h`, `ContactControl.h`, `Favourites.h`, `RoomSessions.h`, `AdminSession.h` (remote admin) |
| Nodes and paths | `NearbyModel.h` (the Nodes list), `NameSearch.h` (a node by a part of its name), `PathEditor.h` (a route to a node, traced), `PingEngine.h`, `NodeStatus.h` (its battery, uptime and sensors, asked for), `Neighbours.h` (whom a repeater hears, asked for), `HopRoute.h`, `PacketFlow.h`, `SignalMeter.h` |
| Position and course | `CourseEngine.h`, `Compass.h` with `MagCal.h`, `CompassView.h`, `GpsAverager.h`, `EtaTracker.h` |
| Navigation | `LocatorEngine.h` (the target, arrival alerts), `LiveShareEngine.h`, `WaypointModel.h`, `TrailEngine.h`, `TrackBack.h`, `RouteGuide.h` (a planned route), `GpxImport.h`, `MapFrame.h` |
| Clock and SOS | `ClockEngine.h`, `CalendarMath.h`, `SunMath.h`, `SosEngine.h` |
| Radio, repeater, bot | `RadioControl.h`, `RepeaterControl.h`, `BotConfig.h`, `BotCommands.h` (the bot itself: `MyMeshBot.h`) |
| Settings | `SettingsSchema.h`, `SettingsCli.h`, `SoundControl.h`, `SoundNotifier.h`, `ScreenLock.h`, `KeyboardData.h`, `KeyLayouts.h` (Latin keycaps in Cyrillic and Greek) |
| Battery and status | `Battery.h`, `BattLog.h`, `BattLearn.h`, `StatusHistory.h`, `SensorLog.h`, `Diagnostics.h`, `Telemetry.h` |
| Backup | `BackupFile.h`, `BackupCrypt.h`, `JsonText.h` (written and put back by `MyMeshBackup.h`) |
| Coverage map | `CoverageRecorder.h` (the L2 uploads it: `CoverageUpload.h`) |
| Tests | `TestHooks.h`, `HwCheck.h` |

Stores that aren't only the UI's are a directory up: `Trail.h`, `Waypoint.h`,
`PlannedRoute.h`, `ScopeList.h`, `LiveTrack.h`, `NodePrefs.h`, `DataStore.h`.

### Rules for code in the Core

- No drawing, no display class, no screen pointers. Text it hands out is
  translated (`TR()`) and cut on a whole character (`TextFit.h`).
- It runs on an nRF52 too: no exceptions, no STL containers, sizes fixed at
  build time. RAM is the short one there; a board with PSRAM raises the limits
  with [build flags](./build-flags.md).
- It is header-only and compiled as a part of each frontend's `UITask.cpp`, so
  a new header needs no change in any `platformio.ini`. One that depends on
  neither `MyMesh` nor the board can be tested alone.
- Anything remembered by a contact's key or a channel's number is dropped when
  that contact or channel goes: `UiCore::cleanupContactPrefs()` and
  `chanctl::onRemoved()`, whoever removed it.
- Times are compared so that `millis()` may wrap: `Every.h`.

## Settings

`SettingsSchema.h` is one table of settings over `NodePrefs`: label, hint,
section, choices, and what to do after a change. A row added there appears

- on the L2, on its page (`schemaRows()`);
- in ui-new, in the section that shows its schema section (the `SCHEMA_*`
  placeholders in `SettingsScreen.h`);
- in the console and the configurator, once it has a key in
  `SettingsCli.h` and a row in [Settings keys](../settings-keys.md).

A row a board has no use for is left out with `#if` in the table, so nothing
offers it. The pages for the console only (the bot's, the repeater's, the
SOS's) have screens of their own in both frontends.

What isn't a choice of values has its own code: the radio parameters
(`RadioControl.h`), texts, lists of names and picks (the `XKEYS` in
`SettingsCli.h`), and settings only a frontend keeps, such as the L2's theme
(`UiCoreHost::FrontKey`). How a new field is stored:
[Persistence](./ui-framework.md#8-persistence).

## Adding something

1. The logic and its state in `ui-core/`: a new header, or the one on that
   subject.
2. A member of `UiCore`, with `begin()` and `loop()` called there if it acts
   over time.
3. An event in `UiEvents.h` if the user must hear of it with no screen open,
   handled in both `drainCoreEvents()`.
4. The view in each frontend: [ui-new](./ui-framework.md#1-the-screen-model),
   and below for `ui-lvgl`.
5. Tests: the header alone (`test/test_<name>`), or the whole firmware on the
   computer (`test/test_firmware_*`, through `Harness.h`).
6. Its row in the [feature matrix](./feature-matrix.md).

The way a change goes from there: [How a change goes](./workflow.md).

## ui-lvgl

One file a screen, all included into `ui-lvgl/UITask.cpp`; each says at its
top what it shows. The shared parts:

| File | What it is |
| --- | --- |
| `LvglPort.h` | The only place that touches the hardware: panel, touch, SD card, WiFi, the CPU clock. A second version of it is the simulator's |
| `Theme.h` | Colours, spacing, fonts, and the rules every widget follows |
| `Widgets.h` | Rows, switches, popups, toasts: every screen is made of these |
| `VirtualList.h` | A long list as only the rows it shows |
| `Keyboard.h` | The keyboard; its letters are the Core's `KeyboardData.h` |
| `SettingsPages.h` | The schema's pages and the ones built by hand |
| `lv_conf.h` | LVGL's options |

### The maps

`MapScreen.h` is the map: tiles, panning, zoom, markers. `NavMap.h` is what
navigation puts on it, `NodesView.h` opens it with the nodes. Under it, in
`ui-lvgl/map/`:

| File | What it does |
| --- | --- |
| `TileProvider.h` | Gives the picture of one tile from the card. `VectorTileProvider.h` is another, unfinished ([`MAP_VECTOR`](./build-flags.md#misc)) |
| `TileCache.h` | Decoded tiles in PSRAM; decoding runs on a task of its own |
| `TileDownloader.h` | An area fetched over WiFi, taken up again after a break |
| `LiveCache.h` | Tiles fetched while browsing, up to a size |
| `MapLayers.h` | The tile servers, from `layers.txt` on the card |
| `AreaStore.h` | The areas downloaded |

### The loop's sleep

Between two passes the loop task sleeps and the core halts: `napMillis()`
(ui-new: 5 ms with the screen on, 10 ms off, 1 ms on USB power or while
something is under way) or `idleMillis()` (the L2: until LVGL's next timer). A
packet and a frame from the app over Bluetooth wake it at once (`LoopNap.h`).
Anything else that comes in from an interrupt or another task and can't wait
that long calls `loopnap::wake()` or `wakeFromIsr()`; work done a bit a pass
makes `napMillis()` / `idleMillis()` say 1 while it lasts. `hwtest.py --only
loops` counts the passes.

### What to watch on the L2

- **Internal RAM** is the limit, not PSRAM: WiFi and Bluetooth need it at the
  same time. Large statics go to PSRAM (`PSRAM_BSS` in `UITask.h`), the mesh
  tables too (`MESH_IN_PSRAM`), and the drawing buffers shrink while WiFi is
  on (`dmaForWifi()`).
- **The loop is the radio's too.** Long work goes to a task of its own (tiles,
  downloads, uploads, GPX import, updates), or is told to the watchdog and the
  user as a `longtask::Job` (`LongTask.h`).
- **With the screen off LVGL doesn't run,** nor do its timers. Delete an object
  with `lvport::deleteLater()`, not LVGL's own asynchronous delete, and don't
  wait for an LVGL timer with work that must happen.
- **Drawing speed.** Letters and line breaks are cached (`LvglWraps.cpp`), fast
  lines have their own code (`FastLine.h`). Measure before and after with
  [`UI_PERF_TEST`](./build-flags.md#tests-only--never-in-a-release).
- **After a crash** a report is on the card (`CrashLog.h`).
- A change in `sdkconfig` or a build of another ESP32 board needs
  `pio run -e Wio_Tracker_L2_idf_libs` before the next L2 build.

## In the browser

Both frontends run on a computer from the same sources
([`build_wasm.sh`](../../../variants/sim/build_wasm.sh)): `ui-new` as an OLED or
e-ink, and with `SIM_UI=lvgl` the L2. It compiles the files it lists, so a new
`.cpp` has to be added there; `tools/check.py` says so when one is missing.
