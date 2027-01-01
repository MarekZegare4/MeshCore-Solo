# Host-side tools

Helper scripts that run on your computer, not on the device.

| Tool | Purpose |
| ---- | ------- |
| `solo/` | **a device from the computer**: menus to go through with the arrow keys, or one command at a time -- settings, backup, trails, routes, screen, language, console; or a simulated device, without one |
| `onefile.py` | makes `solo/` into one file, `solo.py`, attached to each release |
| `i18n.py` | the UI's texts: extract them, check the translations, make the language packs |
| `wordlist.py` | packs the words the keyboards offer, `examples/companion_radio/words/*.txt` ([how to edit them](../docs/solo/developer/words.md)) |
| `coverage.py` | which lines of the firmware the tests on the computer run |
| `hwtest.py` | tests on a device plugged in: builds and flashes a firmware, then drives it over USB and checks what it does |
| `check.py` | every check a change goes through before a commit: translations, board descriptions, docs, compiler warnings, the native tests ([how a change goes](../docs/solo/developer/workflow.md)) |
| `memwatch.py` | the L2's memory, live, on a build with the test hooks |
| `rxps_trial.py` | the radio's receive power saving, compared on a device ([what it measures](../docs/solo/developer/rx-power-save.md)) |
| `powercut.py` | on an nRF52 test build: restarts the board before each flash write in turn (moving the filesystem, saving settings, a file) and checks it comes up whole |
| `bdf2mono.py` | convert a fixed-cell BDF font to a MonoFont header |

Python dependencies are managed with [uv](https://docs.astral.sh/uv/) — run the
scripts with `uv run tools/<script>.py` from the repository root. For
`tools/solo` alone, `pip install pyserial` will do too, then
`python3 tools/solo`.

> [!TIP]
> The [configurator on the Solo site](https://solo.marekzegarek.com/configure.html) does all of
> this (chats, settings, Home pages, quick messages, melodies, routes, screenshots, GPX export, the
> console, a backup) with nothing to install (Chrome or Edge), and is the easiest option for
> most people. `tools/solo` is its offline equivalent: everything the site does stays
> possible without it, and the backup files are the same.

> [!IMPORTANT]
> Solo builds serve Bluetooth and USB at the same time, so the companion app can
> stay connected over Bluetooth. If the app is connected over USB, disconnect
> it: two programs on one serial port disrupt each other's frames. (On the
> stock companion firmware, USB serial is suspended while Bluetooth is
> connected.)

---

## Solo on a computer

Without this repository, from the [latest release](https://github.com/MarekZegare4/MeshCore-Solo/releases/latest),
where the whole program is one file, `solo.py`:

```sh
uv run https://github.com/MarekZegare4/MeshCore-Solo/releases/latest/download/solo.py
```

Or download it and run `uv run solo.py`, which then works offline too; without
uv, `python3 solo.py` (3.9 or newer) needs nothing installed for USB (an
encrypted backup needs `cryptography`, Bluetooth `bleak`). Files it saves go to the current folder. Only *Try a device* isn't in it: that one is
made from the firmware's sources. In the repository, the same program is:

```sh
uv run tools/solo
```

Connect the device over USB, with no companion app on the same port. The
device is found by itself (`--port PORT` names one) and the menus open. Without
the cable: **C › Bluetooth**, or `--port ble` (`--port ble:my-l1` by its name),
with the phone app disconnected; the computer asks for the Bluetooth PIN the
first time. That needs one more package, `bleak`, which uv brings.

- **Chats**: the conversations the device keeps, and messages written from the keyboard here.
- **Settings**: every setting the device has, by page, with what each can be; `/` finds one.
- **Melodies**: an editor, note by note, with the melody played here; a ringtone (RTTTL) pasted in.
- **Clock**: the time and the time zone set from this computer.
- **Home pages, Quick messages, Language, Battery curve.**
- **Nodes**: the contacts, how far they are, and a map of them.
- **Trails, Routes, Waypoints**: each trail and route drawn on a map, coloured
  by height or speed, with its profile; a trail saved as GPX.
- **The route editor**, for a GPX, a route or a trail: cut at either end, points moved (with the
  mouse too), added and removed, turned round, then sent to the device or saved as GPX.
- **Save a backup, Restore a backup.**
- **Live screen**: the device's own screen here, and its keys (or the mouse, on a touch screen).
- **Console.**
- **Radio**: a MeshPager X2's receiver, in the browser ([below](#a-radio-on-the-computer)).
- **Try a device**: no device needed. The firmware itself runs on this computer, with the
  screen and buttons (or the touch screen) of the one you choose, and all of the above works on it ([below](#a-simulated-device)).
- **Open a GPX**: any trail or route file drawn, with no device at all.

The same menus open in a window of their own, too:

```sh
uv run solo.py window                        # uv run tools/solo window here
```

<img src="../docs/solo/img/window-route.png" alt="Solo in its window: a route on its map, with its height profile" width="640">

There a click takes a row and another opens it, the keys at the bottom are
buttons too, the device's screen has its own pixels, and files are chosen in
the system's dialog. Text is marked with the mouse; Cmd or Ctrl with C, V, +, -
and 0 copies, pastes and changes the letters' size. It needs Tk, which comes
with uv's Python; with another one it may be a package (Debian and Ubuntu:
`python3-tk`).

Arrows and Enter go through them, Esc goes back, the line at the bottom says
which keys do what; a file dropped on the window is taken where one is asked
for. It works in any terminal of today (macOS, Linux, Windows Terminal), 80
columns wide or more; from about 90 the pictures stand beside the lists.
`NO_COLOR=1` leaves the colours out.

The device's screen is a real picture, every pixel of it, in iTerm2, kitty,
Ghostty, WezTerm, Konsole and VS Code's terminal (with
`terminal.integrated.enableImages` on); elsewhere, and in tmux, it is drawn in
characters. `SOLO_PICTURES=off` keeps the characters, `kitty` or `iterm` says
which pictures the terminal takes when it isn't recognised.

With a command it does that one thing, for a script or a quick look
(`uv run tools/solo --help`, or `--help` after a command):

```sh
uv run tools/solo get radio                  # any console command: get, set, or console <command>
uv run tools/solo set tx 14
uv run tools/solo console                    # the console itself; exit or Ctrl-D to leave
uv run tools/solo chats                      # the conversations; chats Ania shows one
uv run tools/solo send Ania "Back at 18"     # a message, to a contact or a channel by its name
uv run tools/solo clock --set --zone         # the time and the time zone from this computer
uv run tools/solo screenshot -o screen.png   # the screen as a PNG; --scale 3 larger, --show here
uv run tools/solo show walk.gpx              # a GPX drawn here, no device needed
```

### A radio on the computer

A MeshPager X2's radio can listen to more than the mesh, and over the cable its
raw samples come to the computer: 250 kHz at a time, from 85 to 960 MHz.

```sh
uv run tools/solo radio                      # a radio in the browser
uv run tools/solo radio 145.5                # beginning there, in MHz
uv run tools/solo radio 446 --record --seconds 60    # no page: the raw samples to a WAV
```

<img src="../docs/solo/img/radio-page.png" alt="The radio's page: the frequency, the spectrum and the waterfall" width="640">

- **The page** has the spectrum, the waterfall and the sound: broadcast FM,
  narrow FM and AM, with squelch, volume and gain. A click tunes there, the
  wheel goes by a step, over a digit of the frequency by that digit; a number
  typed goes to it. Left / Right tune, Up / Down is the volume, Space mutes. It
  needs no internet: the program itself serves it, to this computer only.
- **SDR++, GQRX, SDR# and others**: source *rtl_tcp* (*RTL-TCP*), address
  `127.0.0.1`, port `1234`, **sample rate 250 kHz**: the receiver has no other.
  Both can run together; whoever tuned last decides where. `--rtl-tcp PORT` takes
  another port, `--rtl-tcp 0` none.
- **Record I/Q** on the page, or `--record`, saves the samples as those programs
  do: a WAV with I on the left, Q on the right, 16 bits. It takes 1 MB a second
  and holds up to 71 minutes, on one frequency.

The mesh waits meanwhile; ending the program (Ctrl-C) or Back on the device gives
it its radio again, and so does an SOS. It needs the cable: Bluetooth is too
slow. A sample has 8 bits, scaled block by block. *Gaps* counts the places
where some were lost on the way. It only receives; what you may listen to
depends on your country's law.

### A simulated device

**Try a device** in the menus runs the whole Solo firmware as a program: the
OLED of the Wio Tracker L1, the one-button Heltecs, the Muzi Base's square
OLED, the Heltec T1's LCD, the L1's e-ink panels (2.13", 4.2", 4.26"), the
T-Echo's, the Wio Tracker L2's colour touch screen and the MeshPager X2's. Its screen opens live,
driven by the arrow keys or, on a one-button one, by Space (click) and Enter
(held); the L2's and the X2's by the mouse, best in a terminal that shows [real pictures](#solo-on-a-computer). Settings, melodies, backups, routes: the menus work on it as
on a real one, so a backup can be looked into here before it goes on a device.
The radio hears nobody. With its GPS on it walks round the main square of
Kraków, for trails, the compass and the L2's map, whose tiles come over this
computer's network as they come over WiFi on the board. What you set stays in `tools/sim`, one folder for each;
**N** starts one as new.

It is built from this repository by [PlatformIO](https://platformio.org/)
(the one installed, or brought by uv), again only when the sources changed.
macOS and Linux; on Windows in WSL. The first start of the L2's takes a minute
or two, the others' less.

```sh
uv run tools/solo sim                        # what there is
uv run tools/solo sim eink                   # that one, until Ctrl-C; prints its port
uv run tools/solo --port <that port> chats   # any command, or hwtest.py, on it
```

What needs a newer firmware says so: the console Solo 2.0, most of the rest
2.3, trails 2.6.

### Trails

```sh
uv run tools/solo trail                 # the one being recorded, or without one the newest saved, as a GPX
uv run tools/solo trail list            # what trails there are
uv run tools/solo trail saved --show    # the newest saved one, drawn; saved2: the one before it
uv run tools/solo trail saved -o hike.gpx
```

Without `-o` the file is a timestamped one in `tools/gpx/`. Before Solo 2.6 the
device has to send it: the command says so and waits. There, choose
**Tools › Trail › Hold Enter › Trail file › Export (live)** or **Export (saved)**.

### Backup

```sh
uv run tools/solo backup                          # solo-backup_<name>_<date>.json
uv run tools/solo backup -e                       # encrypted (password asked): also the key, WiFi and room passwords
uv run tools/solo restore backup.json             # all but the key and the name/PIN/time zone
uv run tools/solo restore backup.json --only settings,melodies --dry-run
uv run tools/solo restore backup.json --identity  # also the name, Bluetooth PIN, time zone
uv run tools/solo restore backup.json --key       # also the identity key (asks first; --yes doesn't)
```

A backup is the configurator's (Backup tab), the same files both ways: the
name, Bluetooth PIN and time zone, the radio, the settings (by their keys, as
`keys` in the console lists them), Home's pages, the quick messages, both
melodies, the waypoints, and since Solo 2.5.1 the contacts, channels, scope
list, routes, saved trails, saved WiFi networks (L2) and the battery curve. With `-e` the
whole file is encrypted with a password (PBKDF2-SHA256 and AES-GCM, as the
configurator; it needs the `cryptography` package, which uv brings) and
also holds the identity key and the WiFi and room passwords; without one they're left
out. For a script, `--password-env` takes the password from
`$SOLO_BACKUP_PASSWORD`, and a locked screen's PIN comes from `$SOLO_LOCK_PIN`
(else it's asked).

Restoring puts back all but the identity key (`--key`) and the name, PIN and
time zone (`--identity`), so another device is set up the same way without
becoming a copy; settings a board doesn't have are skipped, and contacts,
waypoints and routes are added to those there. When the connection drops, the
run waits two minutes for the device and goes on where it broke; stopped
altogether, it is run again: each step can be done twice without harm, and lists are
put right name by name, never emptied first.

### Melodies, Home pages, quick messages, waypoints

```sh
uv run tools/solo melody 1                   # melody 1 as RTTTL
uv run tools/solo melody 2 "Tune:d=8,o=5,b=120:c,e,g,c6"
uv run tools/solo melody 2 clear             # empty it
uv run tools/solo pages                      # Home's pages in order
uv run tools/solo pages Clock Messages Status Tools   # that order, the rest hidden
uv run tools/solo console msgs               # the quick messages in use
uv run tools/solo set msg.2 "On my way, there by {time}"   # {loc}, {time}, {batt} fill in when sent
uv run tools/solo waypoints                  # the device's waypoints
uv run tools/solo waypoints walk.gpx         # add a GPX's waypoints (not those already there)
uv run tools/solo waypoints --delete 3
```

The melodies are the Ringtone editor's two (Settings › Sound plays them for
messages and adverts): up to 32 notes, C4 to B6, 1/4 to 1/32, at 60-180 BPM.
RTTTL in is folded to fit: sharps drop to the note below, octaves to 4-6.
Home's page order matters most on a one-button board, where it can't be
changed by hand; the color screen (L2) sets its Home on the device.

### Planned routes

```sh
uv run tools/solo route send walk.gpx                       # as many points as the device holds
uv run tools/solo route send walk.gpx -n 300 --name "Hala"  # fewer points, another name
uv run tools/solo route send walk.gpx --reverse --dry-run   # just the numbers, nothing sent
uv run tools/solo route list                                # numbered from 1
uv run tools/solo route show 2                              # route 2 drawn here
uv run tools/solo route delete 2
```

The GPX's track segments (or its route points) are joined into one line and
simplified to the point count (Douglas-Peucker by rank): the bends stay, the
straight stretches go, and the tool prints how far the simplified line strays
from the original at most. Heights are kept when the GPX has them.

### Language packs

The screen in another language: ESP32 boards flashed once over USB with the
full image, which brings the `lang` partition, and nRF52 boards with QSPI
flash, where the pack is a file
([which boards](../docs/solo/hardware.md#features-only-some-boards-have)). The pack is made from
`examples/companion_radio/i18n/po/<code>.po`; see
[docs/solo/developer/i18n.md](../docs/solo/developer/i18n.md).

```sh
uv run tools/solo lang info
uv run tools/solo lang put pl          # Polish, shown at once
uv run tools/solo lang delete          # English again
```

### How it works

`tools/solo` is a folder Python runs as it is: `__main__.py` has the commands,
`app.py` the menus, `views.py` their larger screens (a conversation, the melody
and route editors), `term.py` the keys and the screen, `window.py` the same as a window, `draw.py` the pictures
in characters, `image.py` the real ones, `say.py` what a long job says meanwhile. The work is in
`config.py` (backup, settings, melodies, waypoints), `route.py`, `trail.py`,
`chats.py`, `langpack.py`, `screenshot.py`, `sound.py` (a melody played here),
`radio.py` (the receiver's samples, rtl_tcp, recordings; its page and that page's arithmetic are in `radiopage.py`) and
`console.py`, over `companion.py` (and `ble.py`, the same over Bluetooth): the
companion protocol's frames and the console on them, which the device tests use too.
`place.py` knows whether it runs from here or from the one file [`onefile.py`](./onefile.py)
makes, `solo.py`: the modules as readable text, pyserial and the language packs in it.
`sim.py` is the simulated devices (the envs `sim_device…` in
[`variants/sim/platformio.ini`](../variants/sim/platformio.ini)); this program's own tests run on them.

- The console is `CMD_RUN_CLI_COMMAND`: `optsall` gives every setting's label,
  value and choices, `get/set melody.N <bpm> <hex notes>` a melody (a byte a
  note, see [`SoundControl.h`](../examples/companion_radio/ui-core/SoundControl.h)),
  `pages` / `set pages <names>` Home's order.
- The screen is `CMD_GET_SCREENSHOT` (0x7E; 66 before 2.0): the framebuffer in
  chunks, made into a picture here. Solo builds have it (`-D ENABLE_SCREENSHOT`).
- Trails are `CMD_TRAIL` ([`MyMeshTrail.h`](../examples/companion_radio/MyMeshTrail.h)),
  routes `CMD_ROUTE` ([`MyMeshRoutes.h`](../examples/companion_radio/MyMeshRoutes.h)):
  the device writes a route to a temporary file and only renames it into place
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

No device at hand? `uv run tools/solo sim oled` runs the whole firmware
as a program and prints a port; every tool here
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
| `no-card` | (L2, X2) Mounting with no SD card in leaves the button on GPIO0 readable: a failed mount once switched its input off, and it read as held until a restart. |
| `map-layers` | (L2) The map's layers from the card's /sdcard/layers.txt (map/MapLayers.h), written with the built-in ones when it isn't there. |
| `wifi-off` | (L2) WiFi switched off with the map's connection still open and data waiting in it, then used again: v2.5.0 crashed there. This computer is the tile server, so both must be on one network. |
| `lang-pack` | A language pack (Polish, made from po/pl.po) put on: the screen in it, the console English; then the device as it was (its own pack made again from its .po). |
| `screenshot` | The screen over USB as a PNG, not all black. |
| `live-view` | The screen as the configurator's live view asks for it (2.6): "nothing changed" while it stays put, a colour screen's frames as what changed since the last; each the same picture as a whole one asked for beside it. |
| `loops` | How often loop() runs and how busy it is, screen on and off: the firmware's own measure of what it wakes for (no current meter needed). |
| `memory-floor` | (Color boards) Internal RAM left on the home page, with WiFi up, with the FM radio on and with both (WiFi leaving its sound whole), and what every task's stack has to spare. |
| `light-sleep` | (MeshPager X2) As on battery with the screen off: mostly asleep, off the USB bus meanwhile and back on it after, without a restart. |
| `gps-restart` | `--reboot`: The GPS switched on goes on talking after a restart, which takes its power for a moment, and after being switched off and on again at once. |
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
| `compass` | Walked north-east with a fake fix, a target 1.2 km off at 84 degrees: the compass shows 044 NE and the target 40 degrees to the right (ui-core/ CompassView.h, the same on every screen), with a screenshot of it. A board with a calibrated magnetometer (the C6, the X2): the screen's heading is the magnetometer's, as its own `compass` command gives it. |
| `receiver` | The mesh's radio lent to the FM radio and the spectrum (HAS_SDR), three times over: listening keeps up with the samples, a sweep comes round (the weather balloons' band too, what stands out in it listened to), stations are searched for, the scanner stops at a broadcast station, aircraft are listened for by both modems, and on the home page the mesh has its radio back, its settings as they were and the noise floor measured anew. Receives only. |
| `receiver-room` | The receiver after a long look at the map: its tiles in memory and no room for the samples beside them, so they go and every screen opens, each leaving as much as it found. With no memory at all the screen doesn't open: the Receiver stays, and says why. |
| `wide` | The 2.4 GHz band by the ESP32-S3's own radio (HAS_WIDE_RX), six times over: pictures of every band keep coming, nearly every capture works, WiFi and Bluetooth go off for it and come back, and no memory is lost. Receives only. |
| `drones` | Drones' Remote ID (HAS_DRONE_RX) on the Air traffic screen, or the L2's Drones: Bluetooth's adverts and WiFi's frames keep coming over the channels, both let go once it's left, and no memory is lost in four rounds, each after the 2.4 GHz screen, which has Bluetooth off for itself. Receives only; no drone needed. |
| `trackback` | A trail recorded on an L (400 m north, 200 m east), then Track back: "to start", walked back to "Back at the start". |
| `trail-read` | A trail read out (CMD_TRAIL, what the configurator and tools/solo use) while it's recorded and once saved: the points the device has, the same in both. The trails saved before stay. |
| `trail-restart` | `--reboot`: (L2) The live trail's copy on the card: a trail there and recording after a restart; more of it recorded, then a hang: after the watchdog's restart all but the last minute's is there (the copy is written once a minute); cleared, then a hang at once: it stays away. |
| `guide-switch` | Track back started while a route is followed takes its place, and a route followed during Track back takes Track back's: one guide at a time. |
| `coverage` | MatterMap recording (opt-in): with a fake fix, turned on, a "nothing heard" row; turned off, the file finished and waiting. The test's file is deleted after, auto upload held off meanwhile: nothing is sent. |
| `coverage-home` | The home zone set after recording: a finished file keeps only its rows away from it, the file being written loses its rows in it and, being in the zone now, is finished; then "cov clear" deletes every file. A test build's files only (coverage-test/: the user's recordings are elsewhere); recording, home and auto upload put back. |
| `one-button` | Click (next), double click (back), hold (OK), on a one-button board. |
| `app-start` | CMD_APP_START: the self-info frame against the CLI's own answers. |
| `clock-ahead` | `--reboot`: A contact the app sends dated 2069 doesn't take the clock there at the next start (it did, and the app was then refused when it set the time). |
| `contacts` | A contact added, read, updated, listed (all and since) and removed over the companion protocol. |
| `history-scroll` | A long channel history is one list (Keep messages on): up from the newest past the ring into the flash log one message at a time, the place in the whole conversation for the scrollbar, round to the newest past the oldest, and down again. In a test channel (a free slot, put back after, its messages deleted). Keep messages off: on for the test, then off. |
| `thread-scroll` | The L2's long conversation is one list: swiped up from the newest to the oldest and down again, the message at the view's top only ever moves one way while the window of 50 bubbles moves under it, the bar goes by the whole conversation; messages coming in while reading far up don't move the view. In a test channel (a free slot with a fresh secret, so the card's copy starts empty; put back after). |
| `message-popup` | The L2's message popup with something already typed: Reply puts the name before it (once), Edit takes its place only on a second tap. In a test channel, put back after. |
| `channels` | CMD_GET_CHANNEL / SET_CHANNEL: channel 0 renamed and put back; an index past the end is an error. |
| `device-stats` | GET_STATS (core, radio, packets) and GET_BATT_AND_STORAGE: the sizes and what's plausible. |
| `tuning` | GET/SET_TUNING_PARAMS against rxdelay and af, put back through the CLI (a float: no round trip by bytes). |
| `other-params` | SET_OTHER_PARAMS, SET_AUTOADD_CONFIG and SET_PATH_HASH_MODE, each read back and put back. |
| `chats` | hist list / hist <conv> <j> / hist read: the conversations the configurator's Chats tab reads (no send: that goes on air). |
| `unread-restart` | `--reboot`: What is unread stays unread over a restart, and what was read stays read (UnreadKeep.h): a channel's kept messages marked by a hook, its own count put back. Nothing is sent. |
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
| `crash`, `crash rm`, `crash pick <n>`, `crash line <n>` | L2: the newest crash report, `> <file>,<things noted>,<backtrace 0/1>,<the last>`; deleted; the n-th newest on the card taken instead; its line n |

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
