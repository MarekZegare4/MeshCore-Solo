# boardspec: describe a board's hardware, check the build against it

A board port is ready when every part of the board has an answer: supported,
not on the board, or deliberately left out (and why). Ports that skip the
question ship with gaps nobody notices until a user does: a speaker that never
plays, a brightness setting that does nothing, a GPS enabled on a watch that
has none, a second button nobody wired up.

`boardspec` turns the question into a file and a check:

- each board directory holds a `board.toml`: what the board has, where that
  is written (schematic, datasheet, vendor library), and what the firmware
  does with it;
- `boardspec.py check` reads the PlatformIO compile database of each env and
  fails when the file and the build disagree, or when a part of the checklist
  has no answer.

It needs only Python 3.11+ (for `tomllib`) and PlatformIO, and reads plain
PlatformIO envs, so it fits any PlatformIO firmware, not just this one.

## Preparing a board, step by step

1. **Collect the sources.** The vendor's schematic first, then the datasheet
   or pin map, the vendor's own library or example firmware (it shows how
   each chip is set up: codec registers, keyboard scan, power rails), and
   other firmware's port of the same board (upstream variants, Meshtastic).
   Put each one in `[board] sources`.
2. **Go through the schematic part by part**, using the checklist below.
   Every IC, connector, button, LED and test point gets a line in
   `board.toml`, even the ones the firmware won't use.
3. **Wire each supported part into the build** (pins, flags, drivers,
   `build_src_filter`) and list the proof in its `flags` / `compiles`.
4. **Run the check** for every env of the board. It fails until every part
   is answered and every proof is in the final build.
5. **Test on the hardware**, part by part; set `tested = true` on what you
   have seen working. What is not tested stays visible in the table
   (`boardspec.py table`) and is named in the release notes
   (`boardspec.py untested`, below).

## The checklist

Every `board.toml` has all of these tables. A table is one item (it has a
`status`) or a group of named items (`[sound.speaker]`, `[sound.microphone]`).

| Table | What to look for |
| --- | --- |
| `display` | Driver, size; backlight pin and whether it can dim (PWM), or contrast; a panel with no light (memory LCD, e-ink) |
| `input` | Every button, joystick, keyboard, touch, encoder: pin, pull-up / pull-down, active level. Second and function buttons are easy to miss |
| `sound` | Piezo (pin, PWM), or codec + amp (I2S pins, I2C address, MCLK or not, amp enable pin), microphone |
| `vibration` | Motor and the transistor driving it, often on a line named after something else (an LED line) |
| `led` | Status, RGB, keyboard backlight, IR; LEDs wired to the charger and not to the MCU are `absent` with a note |
| `gps` | Module, UART pins and baud, power / reset / PPS / standby pins. A board without one: `absent`, and the build must not enable it |
| `sensors` | IMU, magnetometer (compass), environment, light, distance; the free I2C ports for external ones |
| `battery` | Divider ratio and ADC pin, how it is read (calibrated or raw), charger status pins, fuel gauge |
| `storage` | External flash (QSPI / SPI) and its size, PSRAM, SD card (which bus it shares) |
| `wireless` | What the MCU has (BLE, WiFi, ESP-NOW) and what the firmware uses |
| `power` | Power button, switched rails for peripherals (GPS, display, sensors), what sleep turns off and what wakes it |

## board.toml

```toml
[board]
name = "Example Tracker"
vendor = "Example Inc."
variant = "example_tracker"            # variants/<variant>: its headers are searched for macros
envs = ["Example_Tracker_solo_dual"]   # every *_solo, *_solo_dual and *_solo_lvgl env of this directory
sources = ["https://example.com/tracker/schematic.pdf", "vendor library: example-bsp"]
# prepare = ["Example_idf_libs"]       # envs to build before the check (a framework the env links against)

[display]
status = "supported"
part = "ST7789 240x135, backlight PWM on IO38"
flags = ["DISPLAY_CLASS=ST7789Display", "PIN_TFT_LEDA_CTL=38"]

[input.main]
status = "supported"
part = "user button, IO0, pull-up, low when pressed"
flags = ["PIN_USER_BTN=0"]

[sound]
status = "supported"
part = "piezo on IO5"
flags = ["PIN_BUZZER=5"]
compiles = ["src/helpers/ui/buzzer.cpp"]

[vibration]
status = "absent"
part = "no motor on the schematic"
no_flags = ["PIN_VIBRATION"]

[sensors.imu]
status = "skipped"
part = "BMI270"
reason = "no driver yet"
```

Item keys:

| Key | Meaning |
| --- | --- |
| `status` | `supported` (the build uses it), `absent` (not on the board), `skipped` (on the board, not used) |
| `part` | What it is: chip, pins, how it is wired |
| `source` | Where that is written, when not one of the board's `sources` |
| `reason` | Why a part on the board is not used; required for `skipped` |
| `flags` | Macros the build must have: `NAME` (defined) or `NAME=value`. Found in the final build flags, or as a `#define` in the variant's headers |
| `no_flags` | Macros the build must not have (or has as 0 / -1) |
| `compiles` | Source files that must be in the build (its `build_src_filter`) |
| `envs` | Only for these envs of the board (a board with several screens or variants) |
| `tested` | `true` once seen working on the hardware |
| `note` | Anything else |

A `supported` item needs at least one `flags` or `compiles` entry: the proof
that the build really does what the file says. Unknown keys and tables are
errors, so a typo can't hide an answer.

## Running it

```sh
python3 tools/boardspec/boardspec.py lint --all                       # the files only, no build: seconds
python3 tools/boardspec/boardspec.py check solo/heltec_t1             # one board, every env
python3 tools/boardspec/boardspec.py check --changed-since origin/dev # what a branch touches
python3 tools/boardspec/boardspec.py table --write docs/solo/hardware.md
python3 tools/boardspec/boardspec.py pins solo/lilygo_techo          # pins other ports define, this build never names
python3 tools/boardspec/boardspec.py untested                         # release notes: since the last v* tag
python3 tools/boardspec/boardspec.py untested --since v2.5.0 --upto v2.5.1
```

`pins` compares the board with other firmware's port of it: each `[board]
sources` entry written `meshtastic/firmware <path to variant.h>` is fetched
from GitHub (a local header path is read as is), its pin macros evaluated
(`(32 + 10)`, `_PINNUM(1, 10)`, `P1.10`, another macro), and every pin there
that neither this build's final defines nor any branch of the variant's
headers names is listed: a second button, an LED line driving a motor, a
power switch. Each one gets an answer in `board.toml` (supported, or a
`note` / `skipped` item saying why not).

`untested` writes the release notes' "Untested on hardware" section: each
board whose directory or variant changed since the release before (its
commits, `board.toml` itself left out), with the supported parts nobody has
marked `tested`; then the unchanged boards that still have such parts. The
Solo release workflow puts it at the top of the draft's notes.

`check` runs `pio run -e <env> -t compiledb` for each env (a few seconds,
nothing is compiled) and reads a firmware source's compile command, its `-D` and `-U` in
order. That is what the compiler sees, after every `extends` and `${...}`:
a `-D` in a board's own section and a `-U` from its base may look fine in
`platformio.ini` while SCons puts every `-U` after every `-D`, so the `-U`
wins.

Header macros are read from `variants/<variant>/*.h` as written, without the
preprocessor: a `#define` inside an `#if` counts as defined. Keep pin
definitions unconditional, or prove them with a build flag.

The check proves the file and the build agree. It cannot prove the file
agrees with the board: that is what the sources, the step-by-step pass over
the schematic and `tested` are for.

`table` writes two tables into the page: the boards and their hardware, and
the features only some boards have, each found by its build flag in the
`flags` of a supported item. For those flags (`FEATURE_FLAGS` in
`boardspec.py`) `check` also works the other way round: a build that has one
no item names fails, so the table can't miss a board.
