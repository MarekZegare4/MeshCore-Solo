# Host-side tools

Helper scripts that run on your computer, not on the device.

| Tool | Purpose |
| ---- | ------- |
| `screenshot.py` | capture the device display over USB serial and save it as a PNG |
| `trail_export.py` | save a GPS trail from the device as GPX, over USB serial |
| `console.py` | the device's console (get / set settings, the radio, the name) over USB serial |
| `route.py` | put a planned GPX route on the device to follow; list and delete routes |
| `langpack.py` | put a language pack on the device (made from `po/<code>.po`), see which one it has, take it off |
| `i18n.py` | the UI's texts: extract them, check the translations, make the language packs |
| `config.py` | the whole configuration to a JSON backup and back; the melodies (RTTTL); the order of Home's pages; waypoints from a GPX |
| `coverage.py` | which lines of the firmware the tests on the computer run |
| `hwtest.py` | tests on a device plugged in: builds and flashes a firmware, then drives it over USB and checks what it does |
| `check.py` | every check a change goes through before a commit: translations, board descriptions, docs, compiler warnings, the native tests ([how a change goes](../docs/solo/developer/workflow.md)) |
| `memwatch.py` | the L2's memory, live, on a build with the test hooks |
| `rxps_trial.py` | the radio's receive power saving, compared on a device ([what it measures](../docs/solo/developer/rx-power-save.md)) |
| `powercut.py` | on an nRF52 test build: restarts the board before each flash write in turn (moving the filesystem, saving settings, a file) and checks it comes up whole |
| `companion.py` | what the tools above share: the companion protocol over USB, the console, the screen |
| `gpx-downloader/index.html` | the same GPX capture in a browser, via Web Serial |
| `bdf2mono.py` | convert a fixed-cell BDF font to a MonoFont header |

Python dependencies are managed with [uv](https://docs.astral.sh/uv/) — run the
scripts with `uv run tools/<script>.py` from the repository root.

> [!TIP]
> The [configurator on the Solo site](https://solo.marekzegarek.com/configure.html) does all of
> this (settings, Home pages, quick messages, melodies, routes, screenshots, GPX export, the
> console, a backup) with nothing to install (Chrome or Edge), and is the easiest option for
> most people. The scripts here are the offline equivalents: everything the site does stays
> possible without it, and the backup files are the same.

> [!IMPORTANT]
> Solo builds serve Bluetooth and USB at the same time, so the companion app can
> stay connected over Bluetooth. If the app is connected over USB, disconnect
> it: two programs on one serial port disrupt each other's frames. (On the
> stock companion firmware, USB serial is suspended while Bluetooth is
> connected.)

---

## Display screenshot

All solo firmware environments are built with `-D ENABLE_SCREENSHOT`, so no
special build is needed. On other environments (repeater, room server, the
non-solo companion builds) add the flag yourself:

```sh
PLATFORMIO_BUILD_FLAGS="-D ENABLE_SCREENSHOT" pio run -e <env> -t upload
```

**Usage:**

1. Connect the device over USB, with no companion app attached
2. Run the tool:

   ```sh
   uv run tools/screenshot.py
   ```

   Options:
   - `--port PORT` — serial port to use (default: auto-detect)
   - `--scale SCALE` — upscale factor for the output image (1 = none; default: 1)
   - `--out FILE` — take one screenshot to this file and exit

3. Press **S** in the tool's interactive menu to capture
4. The PNG lands in `tools/pngs/` with a timestamped filename

**How it works:**

- The tool sends `CMD_GET_SCREENSHOT` (0x7E; 66 to firmware before 2.0) to the device
- The device replies with `RESP_CODE_SCREENSHOT` (0x7E; 29 before 2.0) carrying the framebuffer
- The framebuffer arrives in chunks (a 128 × 64 display is 1024 bytes, split
  across several frames), which the tool reassembles into a PNG
- A colour screen (Wio Tracker L2) sends a freshly rendered frame as RGB565
  (display type 2): 320 × 240 is 150 KB, about a second over USB

---

## GPX trail export

Connect the device over USB, with no companion app attached:

```sh
uv run tools/trail_export.py          # the trail being recorded, or without one the newest saved
uv run tools/trail_export.py list     # what trails there are
uv run tools/trail_export.py saved    # the newest saved one; saved2: the one before it
```

- `--port PORT` — serial port to use (default: auto-detect)
- `--out OUT` — output file (default: a timestamped file in `tools/gpx/`)

Before Solo 2.6 the device has to send it: the script says so and waits. There,
choose **Tools › Trail › Hold Enter › Trail file › Export (live)** or
**Export (saved)**.

---

## Console

```sh
uv run tools/console.py                 # interactive; exit or Ctrl-D to leave
uv run tools/console.py get radio       # one command
```

The same commands as the phone app's console: `get radio`, `set tx 14`,
`get name`, and every setting by its key (`keys` lists them). Needs Solo 2.0 or
newer. Options: `--port PORT`.

The ten quick messages a conversation offers (one press to send; on a
one-button board the way to write a message) are set the same way, numbered
from 1; `{loc}`, `{time}`, `{batt}` fill in when sent. Needs Solo 2.3 or newer.

```bash
uv run tools/console.py msgs                          # the slots in use
uv run tools/console.py set msg.2 "On my way, there by {time}"
uv run tools/console.py set msg.2                     # empties it
```

---

## Configuration: backup, melodies, Home pages

```sh
uv run tools/config.py export                     # solo-backup_<name>_<date>.json
uv run tools/config.py export -e                  # encrypted (password asked): also the key, WiFi passwords
uv run tools/config.py import backup.json         # all but the key and the name/PIN/time zone
uv run tools/config.py import backup.json --only settings,melodies --dry-run
uv run tools/config.py import backup.json --identity   # also the name, Bluetooth PIN, time zone
uv run tools/config.py import backup.json --key   # also the identity key (asks first; --yes doesn't)
uv run tools/config.py melody 1                   # melody 1 as RTTTL
uv run tools/config.py melody 2 "Tune:d=8,o=5,b=120:c,e,g,c6"
uv run tools/config.py melody 2 clear             # empty it
uv run tools/config.py pages                      # Home's pages in order
uv run tools/config.py pages Clock Messages Status Tools   # that order, the rest hidden
uv run tools/config.py waypoints                  # the device's waypoints
uv run tools/config.py waypoints walk.gpx         # add a GPX's waypoints (not those already there)
uv run tools/config.py waypoints --delete 3
```

A backup is the configurator's (Backup tab), the same files both ways: the
name, Bluetooth PIN and time zone, the radio, the settings (by their keys, as
`keys` lists them), Home's pages, the quick messages, both melodies, the
waypoints, and since Solo 2.5.1 the contacts, channels, scope list, routes,
saved WiFi networks (L2) and the battery curve. With `-e` the whole file is
encrypted with a password (PBKDF2-SHA256 and AES-GCM, as the configurator) and
also holds the identity key and the WiFi passwords; without one they're left
out. For a script, `--password-env` takes the password from
`$SOLO_BACKUP_PASSWORD`, and a locked screen's PIN comes from `$SOLO_LOCK_PIN`
(else it's asked).

Loading puts back all but the identity key (`--key`) and the name, PIN and
time zone (`--identity`), so another device is set up the same way without
becoming a copy; settings a board doesn't have are skipped, and contacts,
waypoints and routes are added to those there. A run cut short (the cable
out) is run again: each step can be done twice without harm, and lists are
put right name by name, never emptied first.

The melodies are the Ringtone editor's two (Settings › Sound plays them for
messages and adverts): up to 32 notes, C4 to B6, 1/4 to 1/32, at 60-180 BPM.
RTTTL in is folded to fit: sharps drop to the note below, octaves to 4-6.
Home's page order matters most on a one-button board, where it can't be
changed by hand; the color screen (L2) sets its Home on the device. Needs Solo
2.3 or newer.

**How it works:** CLI commands (`CMD_RUN_CLI_COMMAND`, as the console):
`opts <key>` gives a setting's label, value and choices, `get/set melody.N
<bpm> <hex notes>` a melody (a byte a note, see
[`SoundControl.h`](../examples/companion_radio/ui-core/SoundControl.h)),
`pages` / `set pages <names>` Home's order.

---

## Planned routes

A route planned beforehand (a GPX from any planner) to follow on the device:
**Tools › Trail › Hold Enter › Routes** (on the Wio Tracker L2: **Map ›
tools › Route**). The device points the way to the next bend, shows how far is
left, and beeps when you leave the route and when you reach its end. Needs
Solo 2.3 or newer on [a board with routes](../docs/solo/hardware.md#features-only-some-boards-have):
8 of them, up to 4000 points each, on the Wio Tracker L2 up to 10 000 (it
also imports a .gpx straight from its SD card, from `/routes` or the card's top
folder).

```sh
uv run tools/route.py upload walk.gpx                       # as many points as the device holds
uv run tools/route.py upload walk.gpx -n 300 --name "Hala"  # fewer points, another name
uv run tools/route.py upload walk.gpx --reverse --dry-run   # just the numbers, nothing sent
uv run tools/route.py list                                  # numbered from 1
uv run tools/route.py delete 2                              # route 2 of the list
```

### Language packs

The screen in another language: ESP32 boards flashed once over USB with the
full image, which brings the `lang` partition, and nRF52 boards with QSPI
flash, where the pack is a file
([which boards](../docs/solo/hardware.md#features-only-some-boards-have)). The pack is made from
`examples/companion_radio/i18n/po/<code>.po`; see
[docs/solo/developer/i18n.md](../docs/solo/developer/i18n.md).

```sh
uv run tools/langpack.py info
uv run tools/langpack.py put pl          # Polish, shown at once
uv run tools/langpack.py delete          # English again
```

The GPX's track segments (or its route points) are joined into one line and
simplified to the point count (Douglas-Peucker by rank): the bends stay, the
straight stretches go, and the tool prints how far the simplified line strays
from the original at most. Heights are kept when the GPX has them.

**How it works:** `CMD_ROUTE` (0x7D) frames, documented in
[`MyMeshRoutes.h`](../examples/companion_radio/MyMeshRoutes.h): `INFO` for
the limits, `BEGIN` / `DATA` × n / `END` to write one, `GET` and `DELETE`. The
device writes the route to a temporary file and only renames it into place
once it's whole, so a cut-short upload changes nothing.

---

## Tests on a device

One command for an iteration on the firmware: build, flash, test.

```sh
uv run tools/hwtest.py --flash WioTrackerL1_companion_solo_dual   # build a test firmware, flash it, test
uv run tools/hwtest.py                                            # test what's on the device
uv run tools/hwtest.py --only settings,route-walk                 # some of them (--list names and explains them)
uv run tools/hwtest.py --reboot                                   # also what has to survive a restart
uv run tools/hwtest.py --all                                      # every device plugged in, one after another
uv run tools/hwtest.py --pair                                     # two devices: also messages over the air
uv run tools/hwtest.py --repeat 5                                 # a soak: five rounds, the heap compared
uv run tools/hwtest.py --flash <env> --release                    # the plain firmware back, without test hooks
uv run tools/hwtest.py --flash <env> --switch                     # another env than hwtest last put on this device
```

No device at hand? `python3 test/tools/sim_device.py` runs the whole firmware
as a program (`pio run -e sim_device` first) and prints a port; every tool here
takes it as `--port`. The tools' own tests (`test/tools`, part of
`tools/check.py`) work so.

hwtest notes the env it flashed on each device (by its public key, in
`.pio/hwtest/flashed.json`) and won't flash another one there without
`--switch`: the L1's OLED and e-ink builds answer as the same board, and the
wrong one still boots -- an e-ink build on the OLED L1 waits out a 10 s panel
timeout three times at start and on every refresh.

On an nRF52 it touches the port at 1200 baud and copies the UF2; it touches
again only while the app still answers (a touch on the bootloader's own port
left it without its drive), and a bootloader up without the drive gets the
same build over serial DFU (adafruit-nrfutil, the board's port only).

Each test puts back what it changed: a setting flipped is set back, a waypoint
or route it added is deleted, a trail it recorded cleared (it won't start on a
device that holds a trail). Screenshots, a log of each walk and `report.json`
land in `.pio/hwtest/<board>-<time>/`; the exit status is non-zero when a test
failed, so it can stand in a script.

<!-- hwtest:tests begin (tools/check.py --update-docs) -->
| Test | Checks |
| --- | --- |
| `identity` | ver, board and the protocol version. |
| `unknown-command` | An unknown command's reply, and the xx\| prefix reflected. |
| `batch` | A set inside batch on / batch off takes milliseconds, the save once at the end. |
| `radio` | get radio, set radio and set tx to what they are. |
| `clock` | The clock set from the CLI (seconds and local time, back too) and from the app (back by an hour at most); the computer's time put back after. |
| `optsall` | "optsall" (2.4): every key's opts in one ask, the same as key by key. |
| `settings` | Every setting set to another choice, read back and set back. |
| `settings-persist` | `--reboot`: A setting changed in a batch never closed is there after a restart. |
| `time-zone` | `--reboot`: A half-hour time zone (upstream's hours, 5.5): the clock's local time moves by its minutes, and it is there after a restart; an offset that isn't a quarter hour is refused. |
| `buzzer` | Upstream's "buzzer" is the sound switch ("sound"). |
| `pages` | Home's pages reordered, read back, put back. |
| `quick-messages` | A quick message written, read back (UTF-8), put back. |
| `melodies` | A melody written, read back, through RTTTL, put back. |
| `fs-tree` | (nRF52) A folder tree made and removed by rmdir_r on both filesystems: refused by rmdir, gone, no blocks left behind. |
| `fs-move` | `--reboot`: (nRF52, 4 KB internal area) The internal filesystem's files put in the legacy area and its own erased: on the restart they come over again, the key and a setting with them; the next restart mounts it as it is, and a setting changed in between is kept. Whatever happens, the key is put back. |
| `signing` | Ten messages signed with the node's own key, each checked by the code (or the chip) that checks other nodes' adverts, and refused once a bit is changed; how long a signature takes. |
| `pairing-keys` | (nRF52) The key exchange of pairing over Bluetooth, both its ends on the device's crypto chip: they come to the same secret. Not a phone: that, by hand. |
| `lfs-bench` | (nRF52) A 128-byte-block filesystem, as ExtraFS boards have, on the free flash past the app: a page rewrite timed on this chip, a contacts save and advert updates, read back. |
| `contacts-bench` | (nRF52) The contacts' files of 25 on a 128-byte-block filesystem past the app: a /contacts3 of an older firmware, more than one file of it and its copy fit, moved, one contact changed, loaded. |
| `contacts-move` | `--reboot`: (nRF52) An update from before 2.5.1: the contacts put back into the one /contacts3 it kept, a restart moves them to the files of 25 as it loads them (the restart timed, against one with nothing to move), and the restart after that loads the same contacts from the files. |
| `waypoints` | A waypoint added, read back, refused twice, deleted. |
| `routes` | A 41-point route sent, listed with its length, read back point by point, deleted. |
| `list-parts` | The favourite contacts read whole in parts, each name whole; one taken off with "-" and put back with "+", the rest as they were; a list ending in "..." refused set back. |
| `key-backup` | The identity key exported and imported back (the app's identity backup, the configurator's): the same key, and the same public key after it; with a screen PIN, none or a wrong one refused. |
| `scopes` | The scope list for a backup: one added with "+", made a channel's pick and the default, taken out with "-" (its channel back to Default, the default back to what it was); all as before. |
| `wifi-backup` | (L2) The saved WiFi networks read with their passwords over USB ("get wifi.net.<n>"), the same names as Settings > WiFi lists. |
| `sd-backup` | (L2) Settings > Backup's work on the card: the device saved plain and sealed ("bksave"), listed newest first ("bkls"), and each put back ("bkload", the screen's default parts) with nothing refused; a sealed one opens only with its password. The times say what the password's key (PBKDF2, 310000 rounds) costs here. |
| `storage-room` | The room the history, routes, saved trail and language pack may take (StorageMap.h), beside what's held for the contacts and settings: counted whole (a walk of the filesystem), then kept, so a history flush doesn't count it again. |
| `contacts-prune` | Settings > Contacts > Prune now on a long list: 100 contacts last heard long ago removed in one job ("Please wait" and a bar past a second), saved before it answers, well inside the watchdog's 30 s. The device's own contacts are never pruned: with any of them due, it's skipped. |
| `map-layers` | (L2) The map's layers from the card's /sdcard/layers.txt (map/MapLayers.h), written with the built-in ones when it isn't there. |
| `lang-pack` | A language pack (Polish, made from po/pl.po) put on: the screen in it, the console English; then the device as it was (its own pack made again from its .po). |
| `screenshot` | The screen over USB as a PNG, not all black. |
| `live-view` | The screen as the configurator's live view asks for it (2.6): "nothing changed" while it stays put, a colour screen's frames as what changed since the last; each the same picture as a whole one asked for beside it. |
| `loops` | How often loop() runs and how busy it is, screen on and off: the firmware's own measure of what it wakes for (no current meter needed). |
| `keys` | Keys move the UI: Home, its context menu opened and closed. |
| `hwcheck` | Tools > Hardware test (-D SOLO_HWTEST) run through with nobody at the device: a key answers the first question yes, the rest time out as no; then `hwcheck`'s line, its file written and read back on every filesystem. |
| `screens` | Home's pages one by one, each opened where it opens a screen, with a screenshot of each; then back to Home. The UI stays up throughout. |
| `screen-tour` | Every screen the keys reach, opened as its menu entry opens it, with a screenshot; Up/Down a few rows there and back (no Enter: nothing changed), then Home. Each must stay up and keep its place. Flashlight leaves on any key, so it only gets opened. |
| `gps-fake` | A fake fix taken, bad ones refused. |
| `route-walk` | 800 m north: on it, 100 m off to the east, back on, to the end. |
| `route-reversed` | The same 800 m followed reversed: from its north end down to the south. |
| `route-loop` | A loop (a 200 m square, start = end): followed from the start, it does not finish at once, and does finish once walked round. |
| `route-far-start` | Started 300 m east of the route: off it, no "Off route" for that; on reaching it "On route", not "Back on route". |
| `route-shortcut` | A U (400 m north, 100 m east, 400 m south) with a long tail east: cut across the U, the guide takes up the far side instead of calling you off. |
| `route-resume` | `--reboot`: An out-and-back route (400 m north and back down the same line), a restart on the way back: the guide picks up on the way back, where it was. Found afresh it would take the way out, the earliest of the two. |
| `route-resume-away` | `--reboot`: A loop route (a 400 m square, start = end), a restart halfway round with the first fix 1.3 km away (a detour): off the route, the progress kept; back where it was, on it again with the same distance left. Found afresh it would take the start of the loop. |
| `loop-watchdog` | `--reboot`: The main loop stuck ("hang"): within 30 s the watchdog restarts the device (helpers/Watchdog.h, every board), and the reason is there after ("boot"); on the L2 a core dump too (Diagnostics' "Last start" / "Last crash"). |
| `crash-report` | `--reboot`: A hang after a few screens: after the watchdog's restart a report is on the card (meshcore/crash/) with the backtrace and the last things done, the screen opened just before the hang the last of them. Deleted after. |
| `coverage-crash` | `--reboot`: Rows recorded, then a hang and the watchdog's restart: the rows are in the file after it (synced to the card, not only flushed -- a file left at 0 B in its directory entry was deleted as empty). A test build's files only. |
| `compass` | Walked north-east with a fake fix, a target 1.2 km off at 84 degrees: the compass shows 044 NE and the target 40 degrees to the right (ui-core/ CompassView.h, the same on every screen), with a screenshot of it. A board with no GPS to fake but a calibrated magnetometer (the C6): the screen's heading is the magnetometer's, as its own `compass` command gives it. |
| `trackback` | A trail recorded on an L (400 m north, 200 m east), then Track back: "to start", walked back to "Back at the start". |
| `trail-read` | A trail read out (CMD_TRAIL, what the configurator and trail_export.py use) while it's recorded and once saved: the points the device has, the same in both. The trails saved before stay. |
| `trail-restart` | `--reboot`: (L2) The live trail's copy on the card: a trail there and recording after a restart; more of it recorded, then a hang: after the watchdog's restart all but the last minute's is there (the copy is written once a minute); cleared, then a hang at once: it stays away. |
| `guide-switch` | Track back started while a route is followed takes its place, and a route followed during Track back takes Track back's: one guide at a time. |
| `coverage` | MatterMap recording (opt-in): with a fake fix, turned on, a "nothing heard" row; turned off, the file finished and waiting. The test's file is deleted after, auto upload held off meanwhile: nothing is sent. |
| `coverage-home` | The home zone set after recording: a finished file keeps only its rows away from it, the file being written loses its rows in it and, being in the zone now, is finished; then "cov clear" deletes every file. A test build's files only (coverage-test/: the user's recordings are elsewhere); recording, home and auto upload put back. |
| `one-button` | Click (next), double click (back), hold (OK), on a one-button board. |
| `app-start` | CMD_APP_START: the self-info frame against the CLI's own answers. |
| `contacts` | A contact added, read, updated, listed (all and since) and removed over the companion protocol. |
| `history-scroll` | A long channel history is one list (Keep messages on): up from the newest past the ring into the flash log one message at a time, the place in the whole conversation for the scrollbar, round to the newest past the oldest, and down again. In a test channel (a free slot, put back after, its messages deleted). Keep messages off: on for the test, then off. |
| `thread-scroll` | The L2's long conversation is one list: swiped up from the newest to the oldest and down again, the message at the view's top only ever moves one way while the window of 50 bubbles moves under it, the bar goes by the whole conversation; messages coming in while reading far up don't move the view. In a test channel (a free slot with a fresh secret, so the card's copy starts empty; put back after). |
| `message-popup` | The L2's message popup with something already typed: Reply puts the name before it (once), Edit takes its place only on a second tap. In a test channel, put back after. |
| `channels` | CMD_GET_CHANNEL / SET_CHANNEL: channel 0 renamed and put back; an index past the end is an error. |
| `device-stats` | GET_STATS (core, radio, packets) and GET_BATT_AND_STORAGE: the sizes and what's plausible. |
| `tuning` | GET/SET_TUNING_PARAMS against rxdelay and af, put back through the CLI (a float: no round trip by bytes). |
| `other-params` | SET_OTHER_PARAMS, SET_AUTOADD_CONFIG and SET_PATH_HASH_MODE, each read back and put back. |
| `chats` | hist list / hist <conv> <j> / hist read: the conversations the configurator's Chats tab reads (no send: that goes on air). |
<!-- hwtest:tests end -->

After them `memory`, on a test build: the free heap at the end against the
start; with `--repeat`, the first round's end against the last's (more than
4 KB less fails). And with `--pair` only, `pair`: a direct message each way
between the two devices, received (in the device's history) and ACKed.

Tests from `keys` on need the test build; `keys`, `screens` and `one-button`
the joystick / one-button UI (not the L2's touch screen); the route tests a
board with routes. Each is skipped, with the reason, where it can't run.

After every test the device's time since boot is read: had it gone back, the
device restarted (a crash, a watchdog) during that test, which then fails.

**Two devices.** `--pair` exchanges the two as contacts (as a QR code would,
removed again afterwards if they weren't contacts before) and sends a direct
message each way over the radio; both need a test build and the same radio
settings. A message with no known path goes out as a flood, so the repeaters
around carry it once; the messages stay in both devices' histories.

**Flashing.** Before anything the device has to answer as a Solo companion
(an observer or a repeater on that port does not), and with more than one
plugged in `--port` says which (flash each, then `--all` / `--pair`). An
nRF52 board goes into its bootloader by the 1200-baud touch and gets
`firmware.uf2` copied to the drive that appears (should none appear, a double
press of reset brings it up); an ESP32 board is flashed with `pio run -t
upload`. Afterwards the same board is waited for, whichever port it comes
back on.

**The test build** (`-D SOLO_TEST_HOOKS`, in `.pio/build-test`; `ver` says
`+test`) adds console commands to drive the device the way its user would,
from [`ui-core/TestHooks.h`](../examples/companion_radio/ui-core/TestHooks.h):

| Command | Does |
| --- | --- |
| `key <up\|down\|left\|right\|enter\|cancel\|next\|prev\|select\|home\|menu> [long]` | A key press (held, with `long`), waking the screen first as a real one does. Not on the L2 |
| `btn down`, `btn up` | The one button of a one-button board pressed, let go: gestures timed as for the real one |
| `ui` | `> <screen>\|<banner or ->\|<locked 0/1>\|<display on/off>\|<banners so far>`; Home with its page, `home/tools`; the count tells a new banner from one still up with the same text |
| `fakegps <lat>,<lon>[,<alt m>]`, `fakegps off` | A GPS fix there for every screen, the trail and the route guide; the real receiver again |
| `follow <slot> [reversed]`, `follow off` | Follow a planned route (as Routes › Follow), stop |
| `guide` | `> <state>,<slot>,<m left>,<m off>,<header>`: state 0 off, 1 on the route, 2 off it, 3 finished |
| `trail on\|off\|clear`, `trail`, `trail at <i>` | Record the trail, stop, empty it; `> <recording 0/1>,<points>`; point i as `> <lat>,<lon>,<UTC>` |
| `find <text>` | L2: `> <x>,<y>` of the label in view with that text, for `tap`; `> none` |
| `compose`, `compose <text>` | L2: the text typed in the open conversation's field; put there |
| `trackback` | Track back, as Trail › Track back |
| `mem` | `> <free heap>,<total>,<stack free>,<seconds since boot>` |
| `lastdm`, `lastch` | The newest direct message (`> in\|out,<prefix>,<ack>,<text>`), channel post (`> <channel>,<text>`) |
| `loops` | `> <loop passes a second>,<busy %>,<seconds>` since the last ask |
| `blegap <ms>` | ESP32: at least so long between two frames over Bluetooth |
| `nap battery`, `nap usb` | ui-new: the loop sleeps between passes as on battery, though USB is in (what `loops` measures); as ever |
| `cov ...` | MatterMap recording (L2): `cov` its state; `cov on\|off`, `cov auto on\|off`, `cov home <lat>,<lon> <r>`, `cov count <name>`, `cov rm <name>`, `cov clear` (in RAM, a test build's `coverage-test/` files) |
| `screen on\|off`, `idle <screen>`, `idle` | L2: the screen woken, put off; a screen opened; `> <areas>,<pixels>` sent to the panel since the last ask (what a screen left alone redraws) |
| `hang`, `boot` | L2: the loop stuck from its next pass (for the watchdog); `> <why it last started>,<the last crash>` |
| `crash`, `crash rm` | L2: the newest crash report, `> <file>,<things noted>,<backtrace 0/1>,<the last>`; deleted |

They are as reachable over Bluetooth as the rest of the console, which is why
only a test build has them: never give one to a device people carry
(`hwtest.py --flash <env> --release` puts the plain firmware back).

---

## Font conversion

```sh
uv run tools/bdf2mono.py <font.bdf> <first_hex> <last_hex> <VarPrefix> > out.h
```

Writes the font as [`MonoFont`](../src/helpers/ui/MonoFont.h): each glyph a
whole cell, one bit per codepoint in the range for whether the font draws it
(the rest are blank), and a rank table that finds a glyph's cell from that
bit -- about 230 bytes for U+0020-04FF where a GFX glyph table took ~10 KB.
The misc-fixed fonts in `src/helpers/ui/` -- [`MiscFixedFont.h`](../src/helpers/ui/MiscFixedFont.h)
(the unified 6×9 Latin/Greek/Cyrillic display font), `MiscFixed8x13Font.h`
and `MiscFixed9x15Font.h` -- come from `6x9.bdf`, `8x13.bdf` and `9x15.bdf`
over U+0020-04FF.
