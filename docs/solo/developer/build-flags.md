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

Set once per board in `solo/<board>/platformio.ini`, not usually touched
per-user. Listed here so the rest of this page can assume them.

| Flag | Meaning |
| --- | --- |
| `FIRMWARE_SOLO_BUILD=1` | Marks the build as Solo (full on-device UI) rather than a companion-only firmware. |
| `DUAL_SERIAL=1` | The companion app attaches over BLE and USB serial at once (upstream's `MultiSerialInterface`; the same as `ENABLE_USB_INTERFACE` next to `BLE_PIN_CODE`). Every solo build sets this — Solo standardises on one build per board rather than splitting BLE-only / USB-only variants. |
| `MAX_CONTACTS=<n>` | Size of the contact table. Default is 32 if unset; solo builds set 350. |
| `MAX_GROUP_CHANNELS=<n>` | Size of the channel list. Required for channel support to compile in at all — not optional the way the rest of this page is. |
| `OFFLINE_QUEUE_SIZE=<n>` | How many messages queue for later delivery while the phone app is disconnected. Default 16; solo builds set 256. |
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
| `UI_ENTER_DOUBLE_BACK=1` | Double-click Enter goes back, for a joystick whose Back button is hard to reach. Delays a single Enter by ~280 ms; in text entry a double is two Enters. Only the GAT562 30S target wires it up; off by default. |
| `UI_NO_BACK_BUTTON=1` | Three buttons, with `UI_FOUR_BUTTONS`: Up held (1 s) is Back, held 3 s SOS; Down held (its button's long press) locks and unlocks. |
| `RAK_SLOT_POWER_ALWAYS_ON` | RAK4631: 3V3_S stays on and the GPS is looked for without driving slot pins, for a module that needs them (the RAK14000 e-ink). |
| `HAS_COMPASS=1` | A magnetometer + accelerometer: the board's `board_compass_read()` feeds `ui-core/Compass.h` (tilt-compensated heading, calibration on the Compass, `compass.align`). The MuziWorks Super IO's ICM-20948. |
| `USER_BTN_POWER_OFF_CLICKS=<n>` | MuziWorks Base: how many quick clicks of the user button turn the board off; 0 in the solo builds, where that button is the joystick's Enter. |

---

### Output / feedback hardware

| Flag | Adds |
| --- | --- |
| `PIN_BUZZER` (+ `PIN_BUZZER_EN`, optional) | A passive piezo buzzer, driven by direct PWM (nRF52) or the `NonBlockingRtttl` library (everything else) for RTTTL ringtones and UI beeps. `PIN_BUZZER_EN` is an optional enable line some boards wire separately from the signal pin. |
| `PIN_VIBRATION` | A vibration motor for haptic notification, via `GenericVibration`. |
| `DISABLE_BLE_LED` | nRF52: Bluefruit leaves the blue LED alone (no blinking while advertising, no light while connected); the status bar's Bluetooth icon says the same. On in every nRF52 solo build that has the LED. |

---

### GPS

| Flag | Meaning |
| --- | --- |
| `ENV_INCLUDE_GPS=1` | Compiles in GPS support (NMEA parsing, location provider) at all. |
| `GPS_BAUD_RATE=<n>` | Baud rate for the GPS module's serial link (`Serial1`). Match your module's default. |
| `GPS_SKYVIEW` | Keeps every satellite in view (constellation, elevation, azimuth, signal) for the Status screen's Sky tab and the L2's GPS app (~1.5 KB RAM). Set on the Wio Tracker L1 and L2. |

---

### Display & battery tuning

| Flag | Meaning |
| --- | --- |
| `OLED_MISC_FIXED_FONT=1` | Pulls in a full Latin/Greek/Cyrillic 6×9 fixed font (~5 KB flash) so typed text in those alphabets renders as itself instead of block placeholders. Worth it on any board with a keyboard; skip it on space-constrained builds without one. |
| `DISPLAY_ROTATION=<0-3>` | Rotates the panel in 90° steps, for a board mounted sideways or upside down. |
| `DISPLAY_ROTATION_QUARTERS=1` | Settings › Display › Rotation in quarter turns (0°, 90°, 180°, 270°) instead of upright / upside down, for a square screen (the T-Echo). |
| `EINK_LARGE_FONT=1` | E-ink: writes in the 8×13 font at the panel's own resolution, with the larger icon set. The landscape e-ink build sets it; the narrow portrait screen keeps the 6×9. |
| `EINK_COLORS=4` | A four-colour e-ink panel (black / white / yellow / red, the L1's GDEY0213F51): a 2-bit frame, every refresh a full one, Status › Colors as a test card, no screenshot. |
| `JOYSTICK_UPRIGHT_ROTATION=<0-3>` | The display rotation at which the joystick reads upright; the joystick then turns with the screen. Set by the e-ink builds. |
| `ENABLE_SCREENSHOT` | Lets the site's [configurator](https://solo.marekzegarek.com/configure.html#screen) (or `tools/screenshot.py`) capture the screen over USB. A colour screen (the L2) renders a fresh frame and sends it as RGB565, run-length coded when the host asks for it (2.4: a second byte with bit 0 set after the command; the reply's type is 3, its chunks' count 0xFFFF but the last's), and with bit 1 set too answers type 0xFF, no data, when nothing has changed on the panel since the last. An RLE frame comes from a copy of the panel kept from the first, a band per loop. |
| `KEEP_DISPLAY_ON_USB` | Refreshes the auto-off deadline continuously while externally (USB) powered, so the auto-off timer only starts counting once power is actually removed. Off by default because OLED panels burn in quickly with a permanently-lit screen — only worth enabling for an LCD/e-ink target, or a display you don't mind replacing. |
| `AUTO_OFF_MILLIS=<ms>` | How long the display stays on before auto-off. Default 15000 (15s); `0` disables auto-off entirely. |
| `ST7735_GFX_DISPLAY` | The Heltec T1's ST7735 LCD drawn at its own 160 × 80 (`ST7735GfxDisplay`: one bit a pixel, only changed rows sent) in place of the stock driver's 128 × 64 stretched. |

---

### External PA / TX power curve

For a board with an always-on external power amplifier after the SX1262. Both
flags are needed together; leave them unset on a bare-SX1262 board.

| Flag | Meaning |
| --- | --- |
| `LORA_TX_POWER=<dBm>` / `MAX_LORA_TX_POWER=<dBm>` | Default and ceiling for the TX power the app/CLI may request. The SX1262 alone tops out at 22; a board with a PA sets these to what the PA really delivers (the GAT562 30S sets 30). |
| `NUM_PA_POINTS=<n>` + `TX_GAIN_LORA=<g0,g1,…>` | The PA's measured gain in dB for each SX1262 register setting `0 … n-1`. Requesting *X* dBm picks the lowest register setting whose `setting + gain` reaches *X*, clamped at the last entry once the PA saturates — so the reported power matches the radiated one. A request below the PA's floor gain still radiates at that floor, and the value stored/reported back is the power actually applied. |

The GAT562 30S uses the vendor-measured 869 MHz curve from
[meshtastic/firmware#11212](https://github.com/meshtastic/firmware/pull/11212).
Note the on-device **Settings › Radio › TX Pwr** row is still capped at 22 dBm;
values above that are set from the phone app or the CLI.

---

### Misc

| Flag | Meaning |
| --- | --- |
| `ADVERT_NAME='"name"'` | Sets the default node name baked into a fresh device, instead of the hex of the first 4 bytes of its public key. Note the doubled quoting — it's a C string literal passed through a build flag. |
| `MAP_VECTOR` | Wio Tracker L2: turns on the unfinished vector map (regions from `tools/maps/osm_vector.py`). Without it the vector map stays off whatever was saved. |
| `HIST_ARCHIVE` | Wio Tracker L2: message history also kept on the SD card (`ui-lvgl/HistoryStore.h`). Set in its solo build. |
| `HIST_FLASH` | Wio Tracker L1: message history also kept on the QSPI flash, across a power-off and past what RAM holds, read back a page at a time (`ui-core/HistoryLog.h`, Settings > Messages > Keep messages, off by default). Implies `HIST_ARCHIVE`'s hooks. Set in its solo builds. |
| `SOLO_TCXO_DELAY_US=<µs>` | The SX1262's TCXO start-up allowance on each wake, default 1600 (RadioLib's own is 5000). A board whose radio receives nothing, or fails to start, with a TCXO slower than that sets 5000. See [RX power save](./rx-power-save.md#tcxo-start-up). |
| `MESHCORE_VERSION='"x.y"'` | Overrides the upstream MeshCore base-version string shown in diagnostics, for boards whose port hasn't been rebased onto the latest yet. Cosmetic only — doesn't change protocol behaviour. |

---

### Tests only — never in a release

| Flag | Meaning |
| --- | --- |
| `SOLO_TEST_HOOKS` | Console commands for [`tools/hwtest.py`](../../../tools/README.md#tests-on-a-device): a key or button press, a fake GPS fix, following a route, the trail and Track back, coverage recording, the heap, the newest messages, the screen shown (`ui-core/TestHooks.h`). A test build also records coverage into `coverage-test/` and never uploads it. They let a test drive the device at a desk, so they are as reachable over Bluetooth as the console is: a device people carry must never have them. `hwtest.py --flash` builds with it into `.pio/build-test`, apart from the release builds, and `ver` says `+test` on such a firmware. |
| `SOLO_HWTEST` | **Tools › Hardware test** and the console's `hwcheck`: the board's keys read from their pins, the light, sound, vibration and LEDs shown with a yes / no, then the GPS, sensors, filesystems and battery checked, all in one line for an issue (`ui-new/HwTestScreen.h`, `ui-core/HwCheck.h`; [adding a board](new-board.md#3-the-hardware-test)). For a tester's build: it drives nothing from outside, but writes a test file and runs the buzzer, so it stays out of releases. `ver` says `+hwtest`; `hwtest.py --flash` builds it with `SOLO_TEST_HOOKS`. |
| `UI_PERF_TEST` | Wio Tracker L2: drawing-speed tools, lines on the console starting `PERF` (`ui-lvgl/PerfTest.h`). Each settings page and most screens are built and drawn once, then come draw profiles (per object, the costliest named), a popup test and a walk through the screens. Extras on top: `PERF_LISTS` times the long lists; `PERF_LIST_MUL` repeats the contacts up to 256 in New message's list; `PERF_KEEP_USB` leaves the USB popup up; `PERF_PROF` adds LVGL's own profiler, the functions taking the most CPU cycles per screen (`ui-lvgl/LvProf.h`); `PERF_WRAP_TEXT` and `PERF_WRAP_GLYPH`, with the linker `--wrap`s that `PerfTest.h` lists, add what text layout and labels cost. |
| `LCD_READ_TEST` | Wio Tracker L2: an experiment that reads the panel's registers and the scanline 12 s after the start and prints them (`WioTrackerL2Display.h` `readReg()`). |
