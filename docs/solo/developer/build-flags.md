# Build Flags

[Go back](../README.md)

Reference for the `-D` build flags a Solo build understands beyond the
per-board defaults already set in `solo/<board>/platformio.ini`. Add any of
these to your own board's `build_flags` (in `solo/<board>/platformio.ini`) to
enable optional hardware you've wired up yourself, or to tune a default.
Everything below is a no-op when left unset — adding a flag for hardware that
isn't there costs nothing and can't brick a build; the exceptions (pin
conflicts, wrong polarity) are called out per flag.

None of this needs touching to get a board running — see the
[environment list](../../../README.md#building) for the flag-free
default build for each supported board.

---

### Already part of every solo build

Not usually touched per-user; listed here so the rest of this page can assume
them. What the boards share is in the root `platformio.ini`, in sections a
board's file refers to:

| Section | Holds |
| --- | --- |
| `[solo]` | What every solo build has (the MeshCore version, among others) |
| `[solo_companion]` | The usual limits, the Bluetooth PIN, USB and Bluetooth at once |
| `[solo_nrf52]` | The nRF52 builds: `-Os`, the shorter offline queue |
| `[solo_xtensa]` | The ui-new and color builds for an ESP32 or ESP32-S3: each function's constants beside it, or the one big file of the UI doesn't link. A `-Wl,--wrap` function of ours goes in another file than its callers (`ui-lvgl/LvglWraps.cpp`), or the board restarts in a loop; `solo/color/check_wraps.py` stops such a build |
| `[solo_nrf52_extrafs]` | A second name in `extends`: the linker script and flash limit of a board whose filesystem is a part of its own flash |

A board with other limits sets its own in `solo/<board>/platformio.ini`.

| Flag | Meaning |
| --- | --- |
| `DUAL_SERIAL=1` | The companion app attaches over BLE and USB serial at once (upstream's `MultiSerialInterface`; the same as `ENABLE_USB_INTERFACE` next to `BLE_PIN_CODE`). Every solo build sets this — Solo standardises on one build per board rather than splitting BLE-only / USB-only variants. |
| `MAX_CONTACTS=<n>` | Size of the contact table. Default is 32 if unset. Solo builds set 350 (`[solo_companion]`); less where RAM is short: the 4.26" e-ink L1 250, the C6 200, the Sharp devboard 150. |
| `MAX_GROUP_CHANNELS=<n>` | Size of the channel list. Required for channel support to compile in at all — not optional the way the rest of this page is. 40 in `[solo_companion]`; 20 on the C6 and the Sharp devboard. |
| `OFFLINE_QUEUE_SIZE=<n>` | How many messages queue for later delivery while the phone app is disconnected. Default 16. Solo builds: 256 on the ESP32-S3 boards, 128 on the nRF52 ones (`[solo_nrf52]`), 64 on the C6 and the Sharp devboard, 32 on the 4.26" e-ink L1. |
| `TRAIL_CAPACITY=<n>` | Points the GPS trail holds (16 B each). Default 512 for the nRF52's RAM; the L2 sets 32768 in PSRAM. At most 65535 (the save format's count). |
| `TRAIL_SIMPLIFY=0` | Keeps every trail sample instead of storing straight stretches as their two ends. For boards with the memory for it (the L2). |
| `TRAIL_FIXED_MIN_DELTA_M=<m>` | A fixed distance between trail points instead of the Point spacing setting, which is then hidden (the L2: 5 m, against GPS jitter). |
| `UI_SENSORS_PAGE=1` | Only the default Home page order in the solo UI: sensor readings are on the Status screen's Power tab whenever the board has sensors. |
| `BLE_PIN_CODE=<n>` | See below — not a plain fixed value in practice. |
| `DISPLAY_CLASS=<Class>` | Selects the display driver (e.g. `SSD1306Display`, `GxEPDDisplay`, `ST7789Display` — see `src/helpers/ui/` for the full set). Fixed by whatever panel the board actually has; only relevant if you're wiring on a *different* display than stock, in which case the matching driver's `.cpp` also needs adding to `build_src_filter`. |

**`BLE_PIN_CODE`** has a special case baked in: if it's left at the literal
value `123456` *and* the board has a display, pairing uses a random 6-digit
PIN generated fresh each session and shown on-device, rather than a fixed one.
Any other numeric value is used as a static PIN instead. Leaving the flag out
entirely disables the PIN prompt (BLE pairing is unauthenticated).

---

### Input hardware add-ons

Each of these assumes you're wiring something up yourself — check pins are
actually free on your board first (see the board's `variant.h` and its
existing `solo/<board>/platformio.ini` for what's already claimed).

| Flag | Adds |
| --- | --- |
| `ENV_PIN_SDA` / `ENV_PIN_SCL` | CardKB (M5Stack I2C keyboard, addr `0x5F`) on a second I2C bus (resolves to `Wire1`). Probed at boot — harmless with nothing plugged in. See [External Keyboard & Joystick](../hardware.md#external-keyboard-and-joystick). |
| `CARDKB_I2C=<Wire\|Wire1>` | Same CardKB support, naming the bus directly — for a board with no free pins for a second bus, set `CARDKB_I2C=Wire` to share the primary bus (already used by the display/RTC) instead of defining `ENV_PIN_SDA`/`ENV_PIN_SCL`. Takes precedence if both are somehow set. |
| `UI_HAS_JOYSTICK=1` + `UI_HAS_JOYSTICK_UPDOWN=1` (optional) + `JOYSTICK_UP` / `JOYSTICK_DOWN` / `JOYSTICK_LEFT` / `JOYSTICK_RIGHT` + `PIN_USER_BTN` + `PIN_BACK_BTN` | A wired joystick (four direction contacts + a press contact for Enter). Replaces single-button navigation entirely once enabled. See [External Keyboard & Joystick](../hardware.md#external-keyboard-and-joystick). |
| `PIN_GPIO1` .. `PIN_GPIO4` | Up to four general-purpose pins, each independently switchable between Off / Input / Output (GPIO1/GPIO2 also get an Analog step, if wired to an ADC-capable pin) from Tools › GPIO, and via the `!gpio1`..`!gpio4` bot commands. Not restricted to any particular board — works anywhere the pins are actually free. See [Tools › GPIO](../tools.md#gpio). |
| `PIN_HALL_SENSOR` + `HALL_ACTIVE_HIGH=1` (optional) | A Hall-effect or reed sensor for a magnetic flip cover: closing locks and blanks the screen instantly, opening unlocks and wakes it, no combo either way. `HALL_ACTIVE_HIGH` is only for a module wired to pull the pin high (rather than low) when the magnet is near. See [Screen lock › Magnetic cover](../lock.md#magnetic-cover). |
| `UI_ENTER_DOUBLE_BACK=1` | Double-click Enter goes back, for a joystick whose Back button is hard to reach. Delays a single Enter by ~280 ms; in text entry a double is two Enters. The board's Enter must be created with multi-click, which only the GAT562 30S's `target.cpp` does. No release build sets it. |
| `HAS_COMPASS=1` | A magnetometer + accelerometer: the board's `board_compass_read()` feeds `ui-core/Compass.h` (tilt-compensated heading, calibration on the Compass, `compass.align`). The MuziWorks Super IO's ICM-20948. |
| `HAS_GYRO=1` | With `HAS_COMPASS`: the board's gyro too (`board_gyro_on()`, `board_gyro_read()`). The heading then follows a turn at once and doesn't tremble, and the calibration's ball lies as the device does from its first picture (`ui-core/Attitude.h`). It runs while the screen is lit. The MeshPager X2's LSM6DSO. |
| `HAS_BAROMETER=1` | A barometer always on the board: its `board_pressure()` feeds `ui-core/BaroAltitude.h`, which follows the height by the pressure and puts it right by the GPS (trail points, SOS, the GPS screen, the sensors' altitude). The MeshPager X2's SPA06-003 (`ENV_INCLUDE_SPA06`). |
| `UI_FLUSH_SCAN` | With `UI_FLUSH_DMA`, for a panel held sideways that tells which of its lines it is showing (`scanLine()` of the display's panel): a frame is turned in PSRAM and sent by a task on the other core in the panel's own order, behind that line, so nothing tears (`ui-lvgl/ScanFlush.h`). 300 KB of PSRAM, 15 KB of internal RAM. The panel needs an SPI port of its own: it is sent to from the other core. The MeshPager X2 and the Wio Tracker L2. |
| `HAS_SDR=1` | The mesh's radio is an LR2021 whose raw I/Q can be read: the color UI's Receiver app: FM radio, Spectrum, Scanner, Weather balloons and Air traffic (`src/helpers/sdr`, `ui-lvgl/ReceiverScreen.h`, `ui-lvgl/SdrScreen.h`, `ScanScreen.h`, `SondeScreen.h`), SDR over USB (`src/helpers/sdr/IqPack.h`, `ui-lvgl/UsbRxScreen.h`, `tools/solo/radio.py`), and Air traffic (`src/helpers/air`, `ui-lvgl/AirScreen.h`), which uses the chip's own FSK and LoRa modems. The variant gives the chip away and takes it back (`sdr_chip_take()`, `air_chip_take()`, `sdr_chip_back()`). ESP32-S3 with PSRAM; the MeshPager X2. |
| `HAS_WIDE_RX=1` | ESP32-S3: its own radio as a receiver of raw samples around 2.4 GHz, the color UI's 2.4 GHz app (`src/helpers/sdr/WideRx.h`, `WideScan.h`, `ui-lvgl/WideScreen.h`). Undocumented registers, after [eSpDR](https://github.com/h0m3us3r/eSpDR) (0BSD). WiFi off and Bluetooth taken down whole meanwhile (`SerialBLEInterface::suspend()`); 12 KB of internal RAM; both cores stand still for some 40 µs a capture. Needs `+<helpers/sdr/Wide*.cpp>`. The Wio Tracker L2 and the MeshPager X2. |
| `HAS_DRONE_RX=1` | ESP32-S3: drones' Remote ID over WiFi (beacons and NAN, promiscuous) and Bluetooth (a passive scan beside the phone's connection) in the color UI's Air traffic, or alone as its Drones app where there is no `HAS_SDR` (`src/helpers/air/RemoteId.h`, `DroneRx.h`, `ui-lvgl/AirScreen.h`). Only listens. Needs `+<helpers/air/*.cpp>`. The Wio Tracker L2 and the MeshPager X2. |
| `USER_BTN_POWER_OFF_CLICKS=<n>` | MuziWorks Base: how many quick clicks of the user button turn the board off; 0 in the solo builds, where that button is the joystick's Enter. |

---

### Output / feedback hardware

| Flag | Adds |
| --- | --- |
| `PIN_BUZZER` (+ `PIN_BUZZER_EN`, optional) | A passive piezo buzzer, driven by direct PWM (nRF52) or the `NonBlockingRtttl` library (everything else) for RTTTL ringtones and UI beeps. `PIN_BUZZER_EN` is an optional enable line some boards wire separately from the signal pin. |
| `BUZZER_I2S` + `PIN_I2S_BCK` / `PIN_I2S_WS` / `PIN_I2S_DOUT` (+ `PIN_I2S_MCLK`) | A speaker through an I2S codec in place of the piezo (`src/helpers/ui/buzzer.cpp`; ESP32): `PIN_BUZZER=-1` with it. |
| `BUZZER_CODEC_ES8311=<addr>` | With `BUZZER_I2S`: the codec is an ES8311 at this I2C address, set up by the same code (the Cardputer ADV's `0x18`). The L2 has its own setup in its variant. |
| `BUZZER_CODEC_WIRE=<bus>` | The I2C bus the codec is on, when it isn't `Wire` (the MeshPager X2's `Wire1`). |
| `PIN_VIBRATION` | A vibration motor for haptic notification, via `GenericVibration`. |
| `DISABLE_BLE_LED` | nRF52: Bluefruit leaves the blue LED alone (no blinking while advertising, no light while connected); the status bar's Bluetooth icon says the same. On in every nRF52 solo build that has the LED. |

---

### GPS

| Flag | Meaning |
| --- | --- |
| `ENV_INCLUDE_GPS=1` | Compiles in GPS support (NMEA parsing, location provider) at all. |
| `GPS_BAUD_RATE=<n>` | Baud rate for the GPS module's serial link (`Serial1`). Match your module's default. |
| `GPS_SKYVIEW` | Keeps every satellite in view (constellation, elevation, azimuth, signal) for the Status screen's Sky tab and the L2's GPS app (~1.5 KB RAM). [Which boards](../hardware.md#features-only-some-boards-have) |

---

### Display & battery tuning

| Flag | Meaning |
| --- | --- |
| `OLED_MISC_FIXED_FONT=1` | Pulls in a full Latin/Greek/Cyrillic 6×9 fixed font (~5 KB flash) so typed text in those alphabets renders as itself instead of block placeholders. Worth it on any board with a keyboard; skip it on space-constrained builds without one. |
| `DISPLAY_ROTATION=<0-3>` | Rotates the panel in 90° steps, for a board mounted sideways or upside down. |
| `DISPLAY_ROTATION_QUARTERS=1` | Settings › Display › Rotation in quarter turns (0°, 90°, 180°, 270°) instead of upright / upside down, for a square screen (the T-Echo). |
| `EINK_LARGE_FONT=1` | E-ink: writes in the 8×13 font at the panel's own resolution, with the larger icon set. The landscape e-ink build sets it; the narrow portrait screen keeps the 6×9. |
| `EINK_DISPLAY_MODEL=<GxEPD2 class>` | The e-ink panel. Also what makes a build an e-ink one (`Features.h`): no seconds, full refresh and rotation settings. |
| `EINK_FONT_SCALE=<n>` | The font's multiple to start with; setting it adds Settings › Display › Text size (the 4.26" panel, the T1). |
| `STATUS_ICON_SCALE=<n>` | The multiple of Home's status icons, `0` as the font's; setting it adds Settings › Display › Icon size. |
| `EINK_FAST_WRITES=1`, `EINK_SPI_HZ=<Hz>` | A big panel: the picture sent in blocks (`GxEPD2_FastWrite.h`), at this SPI clock. |
| `EINK_FRONTLIGHT_BY_HAND` | The front light only as the user turns it on, not at each touch (the T-Echo: hold the touch key). |
| `BUTTON_USE_INTERRUPTS=1` | Presses made while the loop waits for the panel are kept ([how](./ui-framework.md#from-hardware-to-handleinput)). |
| `UI_ZOOM=<n>` | LovyanGFX displays: the picture drawn small and magnified. The L2 sets 1, its UI being drawn at full size. |
| `SOLO_COLOR` | The color UI (`ui-lvgl`) instead of `ui-new`. Set by `[solo_color]` in the root `platformio.ini`, which the boards of that class share: the platform, the ESP-IDF options (`solo/color/idf`), LVGL and the flags. What differs between them are the flags below (`ui-lvgl/Board.h`). |
| `UI_TOUCH=0` | Color UI: no touch panel (default 1). Hints and settings that name a tap change with it. |
| `UI_KEYS=1` | Color UI: worked with arrow keys, OK and Return: the board's `readKeys()` gives a bit for each (`ui-lvgl/KeyNav.h`). With no `UI_TOUCH` the screens are laid out for them too (`keysUi()`): the map in `MapKeys.h`, a screen's options in `Options.h`, writing in `KeyGrid.h` or `KeyPad.h`. |
| `UI_POWER_BUTTON=1` | Color UI: a phone's side button, the board's `readPowerButton()`: a short press turns the screen off and locks, 1 s brings Power off / Reboot / SOS, 5 s switches off (`ui-core/PowerButton.h`). |
| `UI_WAKE_BUTTON=1` | Color UI: a second button that wakes the screen, the board's `readWakeButton()` (the L2). |
| `SOLO_BOARD_ID`, `USB_DRIVE_NAME` | Color UI: the board's name in crash reports and coverage uploads; the SD card's name as a USB drive. |
| `PIN_SDMMC_CLK` / `_CMD` / `_D0` | Color UI: the SD card's pins (SDMMC, 1 bit). |
| `UI_FLUSH_DMA` | Color UI: the panel is fed by DMA while LVGL draws the next strip. |
| `UI_FOUR_BUTTONS=1` | Up, Down, OK and Back only: Up / Down step through everything, OK on a value edits it (the Sharp devboard). |
| `EINK_COLORS=4` | A four-colour e-ink panel (black / white / yellow / red, the L1's GDEY0213F51): a 2-bit frame, every refresh a full one, Status › Colors as a test card, no screenshot. |
| `EINK_FULL_REFRESH_ONLY=1` | A black-and-white e-ink panel with no partial refresh worth using (the wide-temperature 2.13", GDEM0213B74WT): every refresh a full one, a run of key presses shown as one. |
| `JOYSTICK_UPRIGHT_ROTATION=<0-3>` | The display rotation at which the joystick reads upright; the joystick then turns with the screen. Set by the e-ink builds. |
| `ENABLE_SCREENSHOT` | Lets the site's [configurator](https://solo.marekzegarek.com/configure.html#screen) (or `tools/solo`) capture the screen over USB. A colour screen (the L2) renders a fresh frame and sends it as RGB565, run-length coded when the host asks for it (2.4: a second byte with bit 0 set after the command; the reply's type is 3, its chunks' count 0xFFFF but the last's), and with bit 1 set too answers type 0xFF, no data, when nothing has changed on the panel since the last (2.6: a mono screen too). With bit 2 as well (2.6) the frames after the first are type 5, only what changed (`ShotDelta.h`). An RLE frame comes from a copy of the panel kept from the first, over the loop's passes. |
| `KEEP_DISPLAY_ON_USB` | Refreshes the auto-off deadline continuously while externally (USB) powered, so the auto-off timer only starts counting once power is actually removed. Off by default because OLED panels burn in quickly with a permanently-lit screen — only worth enabling for an LCD/e-ink target, or a display you don't mind replacing. |
| `AUTO_OFF_MILLIS=<ms>` | How long the display stays on before auto-off. Default 15000 (15s); `0` disables auto-off entirely and leaves the setting out. |
| `DISPLAY_AUTO_OFF_SECS=<s>` | What Settings › Display › Auto-off starts as on a new device (`0` never), the setting staying there: the memory LCDs, which hold a picture for nothing. |
| `DISPLAY_NO_LIGHT` | A screen that gives no light and isn't e-ink (a memory LCD): no Brightness, no Flashlight. |
| `ST7735_GFX_DISPLAY` | The Heltec T1's ST7735 LCD drawn at its own 160 × 80 (`ST7735GfxDisplay`: one bit a pixel, only changed rows sent) in place of the stock driver's 128 × 64 stretched. |

---

### External PA / TX power curve

For a board with an always-on external power amplifier after the SX1262. Both
flags are needed together; leave them unset on a bare-SX1262 board.

| Flag | Meaning |
| --- | --- |
| `LORA_TX_POWER=<dBm>` / `MAX_LORA_TX_POWER=<dBm>` | Default and ceiling for the TX power the app/CLI may request. The SX1262 alone tops out at 22; a board with a PA sets these to what the PA really delivers (the GAT562 30S sets 30). |
| `MIN_LORA_TX_POWER=<dBm>` | The lowest TX power that can be asked for, -9 unless set: with a PA, what is left at the antenna at the SX1262's lowest setting (the L1 1W: 9). |
| `NUM_PA_POINTS=<n>` + `TX_GAIN_LORA=<g0,g1,…>` | The PA's measured gain in dB for each SX1262 register setting `0 … n-1`. Requesting *X* dBm picks the lowest register setting whose `setting + gain` reaches *X*, clamped at the last entry once the PA saturates — so the reported power matches the radiated one. A request below the PA's floor gain still radiates at that floor, and the value stored/reported back is the power actually applied. |

The L1 1W doesn't use the curve: its module breaks when overdriven, so its radio
class turns dBm at the antenna into the SX1262's setting and limits it there
(`variants/wio-tracker-l1-1w/ModulePower.h`, `test/test_wio_1w_power`).

The GAT562 30S uses the vendor-measured 869 MHz curve from
[meshtastic/firmware#11212](https://github.com/meshtastic/firmware/pull/11212).

---

### Misc

| Flag | Meaning |
| --- | --- |
| `ADVERT_NAME='"name"'` | Sets the default node name baked into a fresh device, instead of the hex of the first 4 bytes of its public key. Note the doubled quoting — it's a C string literal passed through a build flag. |
| `MAP_VECTOR` | Wio Tracker L2: turns on the unfinished vector map (regions from `tools/maps/osm_vector.py`). Without it the vector map stays off whatever was saved. |
| `HIST_ARCHIVE` | Wio Tracker L2: message history also kept on the SD card (`ui-lvgl/HistoryStore.h`). Set in its solo build. |
| `HIST_FLASH` | Message history also kept on the flash (the QSPI chip or an ExtraFS partition on nRF52, the `spiffs` partition on ESP32), across a power-off and past what RAM holds, read back a page at a time (`ui-core/HistoryLog.h`, Settings > Messages > Keep messages, off by default). Implies `HIST_ARCHIVE`'s hooks, and turns on `FEAT_ROUTES`. [Which boards](../hardware.md#features-only-some-boards-have). |
| `FEAT_ROUTES=1` | [Planned routes](../navigation.md#planned-routes), where `HIST_FLASH` doesn't turn them on (the L2). |
| `HIST_CH_MAX=<n>`, `HIST_DM_MAX=<n>` | Messages kept in RAM: all channels together (48), all direct ones (32). About 200 B each; the L2 has 256 and 128. |
| `NEARBY_MAX=<n>` | Rows in the Nodes list, 32; the L2 400 (every contact, the nodes heard, the live shares). |
| `ROUTE_MAX_POINTS=<n>` | Points of a planned route, 4000 (16 B each on flash); the L2 10000. |
| `WAYPOINT_CAPACITY=<n>` | Saved waypoints, 16; the L2 64. |
| `MESH_IN_PSRAM=1` | ESP32 with PSRAM: the mesh tables there (~120 KB), which leaves the internal RAM to WiFi (the L2). |
| `QSPIFLASH=1` | nRF52 with a QSPI flash chip: the second filesystem is on it, and language packs fit. |
| `EXTRAFS=1` | nRF52: the second filesystem, on a part of the chip's own flash unless `QSPIFLASH` puts it outside. |
| `OTA_ASSET_SUFFIX='"…"'` | Wio Tracker L2: the end of the release file Settings > Firmware update takes. |
| `GDFU_PROXY` | [GDFU proxy](https://github.com/MarekZegare4/MeshCore-Solo/pull/79): Tools and remote admin forward a firmware update to a node over the radio (`src/helpers/gdfu/`). Off in the releases. |
| `FEAT_KID_MODE=1` | [Kid mode](../lock.md#kid-mode) (`ui-core/KidMode.h`): restricts on-device use to one chosen channel with read-only Settings and tools until unlocked with the screen PIN. On by default; set `-D FEAT_KID_MODE=0` to compile it out completely. |
| `SOLO_TCXO_DELAY_US=<µs>` | The SX1262's TCXO start-up allowance on each wake, default 1600 (RadioLib's own is 5000). A board whose radio receives nothing, or fails to start, with a TCXO slower than that sets 5000. See [RX power save](./rx-power-save.md#tcxo-start-up). |
| `MESHCORE_VERSION='"x.y"'` | The upstream MeshCore release Solo is based on, shown on the splash screen and in Diagnostics. Set once for every solo build, in `[solo]` of the root `platformio.ini`; changed with each upstream merge. |

---

### Tests only — never in a release

| Flag | Meaning |
| --- | --- |
| `SOLO_TEST_HOOKS` | Console commands for [`tools/hwtest.py`](../../../tools/README.md#tests-on-a-device): a key or button press, a fake GPS fix, following a route, the trail and Track back, coverage recording, the heap, the newest messages, the screen shown (`ui-core/TestHooks.h`). A test build also records coverage into `coverage-test/` and never uploads it. They let a test drive the device at a desk, so they are as reachable over Bluetooth as the console is: a device people carry must never have them. `hwtest.py --flash` builds with it into `.pio/build-test`, apart from the release builds, and `ver` says `+test` on such a firmware. On boards with a speaker amplifier (`BUZZER_I2S`) it plays everything with the amplifier off; `loud on` turns the sound back on. |
| `SOLO_HWTEST` | **Tools › Hardware test** and the console's `hwcheck`: the board's keys read from their pins, the light, sound, vibration and LEDs shown with a yes / no, then the GPS, sensors, filesystems and battery checked, all in one line for an issue (`ui-new/HwTestScreen.h`, `ui-core/HwCheck.h`; [adding a board](new-board.md#3-the-hardware-test)). For a tester's build: it drives nothing from outside, but writes a test file and runs the buzzer, so it stays out of releases. `ver` says `+hwtest`; `hwtest.py --flash` builds it with `SOLO_TEST_HOOKS`. |
| `UI_PERF_TEST` | Wio Tracker L2: drawing-speed tools, lines on the console starting `PERF` (`ui-lvgl/PerfTest.h`). Each settings page and most screens are built and drawn once, then come draw profiles (per object, the costliest named), a popup test and a walk through the screens. Extras on top: `PERF_LISTS` times the long lists; `PERF_LIST_MUL` repeats the contacts up to 256 in New message's list; `PERF_KEEP_USB` leaves the USB popup up; `PERF_PROF` adds LVGL's own profiler, the functions taking the most CPU cycles per screen (`ui-lvgl/LvProf.h`); `PERF_WRAP_TEXT` and `PERF_WRAP_GLYPH`, with the linker `--wrap`s that `PerfTest.h` lists, add what text layout and labels cost. |
| `LCD_READ_TEST` | Wio Tracker L2: an experiment that reads the panel's registers and the scanline 12 s after the start and prints them (`WioTrackerL2Display.h` `readReg()`). |
