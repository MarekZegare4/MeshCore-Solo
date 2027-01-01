## Solo v2.6.0-rc2

> [!NOTE]
> **This is a release candidate.** Please report anything that looks wrong before the final 2.6.0: an [issue](https://github.com/MarekZegare4/MeshCore-Solo/issues) with your board and what you did helps most. You can update straight from any Solo 2.x, and no settings are reset.

> [!WARNING]
> **Make a full backup first if you might go back to an older version.** On the nRF52 boards (e.g. the L1), 2.4.1 and older erase contacts, channels and settings.

What changed since rc1. Everything new in 2.6 is in the [rc1 notes](https://github.com/MarekZegare4/MeshCore-Solo/releases/tag/v2.6.0-rc1).

**All boards**
- **Unread messages stay unread after a restart**, on boards that keep messages.
- **Nodes sorted by name or by hops.**
- **One bad battery reading no longer switches the device off**, and the level jumps about less.
- **The same names everywhere**: one thing has one name in the menus, the docs and the computer program.
- **GPS with a weak signal**: with power saving on, a search goes on for up to 20 minutes while enough satellites are heard, instead of giving up after 5. The satellite count no longer freezes when the fix is lost. (#98)
- **Logging out of a room** really ends the connection. (#101, #103)
- **Safer remote console**: a contact you let run commands over the mesh can no longer read or change the PIN, the screen lock and the room and WiFi passwords, or press keys and touch the screen. (#104)
- **Safer restore**: a damaged or edited backup is checked line by line, and a wrong number is refused instead of becoming another one. (#105)
- Thanks to @andrewmoroz, who sent in the fixes in #102 to #106.

**Wio Tracker L2**
- **Word suggestions** over the keyboard as you write a message, in English or Polish: Settings > Keyboard > Suggestions.
- **The map can turn with the direction you walk**: Map tools > Heading up.
- **The screen wakes again**: without an SD card, the buttons could stop answering after some time, until a restart.
- **All contacts in Nodes**, not just the first 64.
- **Smoother**: moving lists, maps and popups no longer show a torn picture, and tabs change without a jump.
- **More free memory** for WiFi, Bluetooth and maps.
- **A map server that refuses a tile** no longer makes the device drop WiFi; the map says which server it was.
- **Brightness goes down to 1 %.**
- **The "Connected to a computer" question** can be turned off; the card can also be lent from Settings > Storage.
- **Back** goes Home from a conversation opened from Home, not to the list.
- **2.4 GHz**, a new app: what is on the air where WiFi and Bluetooth are, how much each WiFi channel is in use and which is the least. WiFi and Bluetooth are off while it is open; the mesh goes on.
- **Drones**, a new app: those nearby that broadcast Remote ID, on a radar and on the map, with their height and where the pilot stands. Not tried on a real drone yet.
- **Arrows** in Nodes and on the map keep their shape as they turn.
- **WiFi** is switched off only when nothing needs it any more: an update check, the map and a coverage upload no longer cut each other off. (#106)
- **Gallery and PIN**: crashes on closing a picture or a PIN at the wrong moment are fixed, and a PIN left half typed is cleared when the screen goes off. (#106)

**New board (experimental): Seeed MeshPager X2**
- The L2's color interface made for keys: the line at the bottom always says what each key does.
- **A receiver**: FM radio with station names, spectrum, channel scanner, weather balloons, air traffic (airliners by ADS-B too, as an experiment, and drones by Remote ID), and SDR over USB for your computer's browser or SDR++. It only receives, and the mesh waits while it is on.
- **SOS with one button**: hold the side button for 3 seconds, with the screen off or locked too. Held together with back it brings Power off.
- A compass steadied by the gyro, altitude from the barometer, and light sleep between packets on battery.
- **Not tried yet**: a weather balloon, a glider, a paraglider or a walkie-talkie on the air, and the phone app over Bluetooth. If you have the board, please tell me how it goes.

**New build: GAT562 30S T9**
- The 30S with the 12-key pad: letters typed on the pad, Polish built in. No screenshots, BME680 or VL53L0X in this one. Thanks to @kocelll, who made and tested it (#97, #99).

**E-ink**
- **Full-refresh panels** (colour and wide-temperature) answer keys without waiting up to a minute for the next refresh. (#95)
- **New build (experimental)**: Wio Tracker L1 with the wide-temperature 2.13" panel GDEM0213B74WT, for -25 to 50 °C. Not tried on the panel yet. (#95)

**Good to know**
- **L2 and X2: install this version by hand.** Settings > Firmware update offers only final releases.

## Solo v2.6.0-rc1

> [!NOTE]
> **This is a release candidate.** Please report anything that looks wrong before the final 2.6.0: an [issue](https://github.com/MarekZegare4/MeshCore-Solo/issues) with your board and what you did helps most. You can update straight from any Solo 2.x, and no settings are reset.

> [!WARNING]
> **Make a full backup first if you might go back to an older version.** On the nRF52 boards (e.g. the L1), 2.4.1 and older erase contacts, channels and settings.

**Highlights**
- **SOS alarm.** Someone else's SOS now rings like an alarm, even when muted or in quiet hours. Tools > SOS > Receive sets whose: Off, Known (the default) or Everyone. **Test SOS** sends a trial that rings nobody's alarm.
- **A program for your computer**: settings, full backup, chats, trails, routes and the device's live screen, over USB or Bluetooth. It is one file, `solo.py`, attached below. With [uv](https://docs.astral.sh/uv/) installed:
  ```
  uv run https://github.com/MarekZegare4/MeshCore-Solo/releases/download/v2.6.0-rc1/solo.py
  ```
  Add `window` at the end to open it in a window instead of the terminal.
- **More free memory and longer sleep.** On the L1, free memory is about double (15 → 30 KB), and on battery the processor is busy for less than half the time it was.

**New: messages and nodes**
- **Until read**: a contact's or channel's sound repeats until you react. (#61)
- **Delete one conversation**, with or without its contact or channel.
- **A channel as a QR code**, for the phone next to you to scan.
- **Ask its status**: a contact's battery, sensors and position, if it allows that; also a repeater's or room's you are logged in to.
- **Its neighbours**: the repeaters a repeater hears, with signal, distance and direction.
- **Find by name** in Nodes and the contact lists.
- **`{dist}` in the bot's replies**: how far away the sender is and in which direction. (#94)

**New: trails, clock and sensors**
- **A trail's summary** after Stop: length, time in motion, average speed, climb, height profile and how much of the way had signal.
- **Two saved trails** instead of one, and trails can be read over Bluetooth too. (#90)
- **Three alarms and a snooze.**
- **Daylight**: sunrise, sunset and day length for any date, also as fields on Home's clock page.
- **The sensors' last 24 hours** as charts, with the pressure trend.
- **Low battery warning** at 15 % and 5 %.
- **Status > Sky on the L1 e-ink, T-Echo and T-Echo Lite.**

**New: keyboards and backup**
- **Cyrillic and Greek from a CardKB and the Cardputer ADV** (#84), and Fn + a letter types your language's letters.
- **Seven more languages' letters** on every keyboard.
- **A fuller backup**: also the position, Bluetooth name, battery calibration, advanced radio settings and saved trails. Room and repeater passwords go only into an encrypted file.

**Wio Tracker L2**
- **Crash after WiFi was switched off** and a map tile was loaded later.
- **Crashes with popups**: opening one after a message's details could restart the device.
- **"No tiles" with the map on the card**: a tile that couldn't be read for a moment is tried again, and so is a map that wasn't found at first.
- **Yellow water on Esri Topo**: red and blue were swapped on all Esri maps, Satellite included.
- **0 % battery after some restarts** is fixed.
- **Delete after** also works on the message history on the SD card.

**Fixes for all boards**
- **Clock stuck in a wrong year** (1933 on ESP32 boards, 2069 on others) after a contact with an impossible date; the app couldn't set it right. The device now corrects itself after the update.
- **A save that fails or is cut off by a power loss** keeps the old file. This covers settings, contacts, channels, keys, trails and routes.
- **Auto sound**: muting with the quick switch and switching back returns to Auto, not On.
- **Deleting a contact in Nodes** could remove a different one, if the first was gone meanwhile.
- **A removed channel** is no longer used by the bot or live location sharing.
- **Long bot answers** in direct messages and rooms were not sent at all; now they are shortened to fit.
- **Sensor readings after humidity** (pressure, altitude) could go missing.
- **Route guidance** on routes that come back the same way.
- **Unfinished coverage files** are picked up again after a restart.
- **ESP32 boards**: Bluetooth is many times faster, and full frames no longer lose their last bytes.
- **MECP 1.6.0** messages are read correctly. Thanks @Blake-Latchford (#87, #91).

**New board (experimental): Wio Tracker L1 1W**
- Use only the file with `L1-1W` in its name on this board, and **never an ordinary L1 file: its transmit power can destroy the 1W radio module.**
- Transmit power is limited to 20 dBm for now. Nobody has run this build on the hardware yet; if you have the board, please tell me how it goes.

**Good to know**
- **L2: install this version by hand.** Settings > Firmware update offers only final releases. It will offer 2.6.0 once that is out.
- **The [website](https://solo.marekzegarek.com/) is up to date with this version**: the full 2.6 backup, trails, live view of the 4.2" and 4.26" e-inks (#93) and the new Polish language pack are there. It works with 2.5.2 too.
- **Tested on hardware**: Wio Tracker L1 (OLED) and L2, though not every new function on both. The other boards' firmware builds and passes the tests on a computer.
- The window version of `solo.py` was tried only on macOS.

## Solo v2.5.2

> [!NOTE]
> You can update straight from any Solo 2.x, no need to erase the device or install the versions in between.

> [!WARNING]
> **Going back to an older version loses data.** 2.5.0 can't read the contacts any more, and on the nRF52 boards (e.g. the L1) 2.4.1 and older erase contacts, channels and settings. If you might go back, make a full backup in the configurator first.

**Fixes**
- **The device restarted every 30 s after an erase with the MeshCore flasher** (L1, L1 e-ink, T-Echo, Watch13, Muzi Base): 2.5.0 and 2.5.1 got stuck on the empty filesystem the flasher's erase leaves. If your device is in this state, install 2.5.2 over it; nothing else is needed. (#85)
- **Random restarts on ESP32 boards** (L2, Heltec V4, Cardputer ADV): after a long job such as a save, the radio could be reset without need, and that reset could hang the device.
- **Brightness and Flashlight now work** on the Heltec V3/V4, T1, GAT562 boards, ProMicro and Cardputer ADV. Before, the setting did nothing there.
- **A deleted channel's messages showed up in the next channel put in its place** until a restart.
- **A channel on Home keeps its own name**: only hashtag channels show `#`, the others get a group icon.
- **L2: a long conversation scrolls as one list**, without the Older / Newer buttons, and the scrollbar shows the place in the whole conversation.
- **L2: changing the brightness with the screen off** no longer lights up a black screen, and a theme set from the configurator is applied at once, also with the screen off.
- **Cardputer ADV**: the battery level is read correctly, and sensors on the Grove port are found.
- **Heltec V3 with a joystick**: GPS detection no longer takes over the joystick's left / right pins.

**New**
- **L2: full backup to the SD card** (Settings > System > Backup), and back from it. It is the configurator's own file, so a backup made in one opens in the other. With a password the file is encrypted and also holds the identity key and the WiFi passwords. When restoring, you choose which parts to put back. The 5 newest backups are kept.
- **Add a node you didn't add earlier**: nodes heard but not in your contacts (auto-add off, too many hops, contacts full) are now listed in Nodes with their type and distance, and can be added from there. The list is kept until a restart. A node's details also show how many hops its last advert took.
- **Cardputer ADV**: sound through the built-in speaker, and its own keyboard handling: Enter sends, the arrows move the cursor, and Alt + a letter types your language's letters (Settings > Keyboard > Alt letters, twelve languages).
- **Heltec T1**: the function key is Back.
- **Watch13**: the vibration motor works.
- **Tools > Satellites** on the Cardputer ADV, T1, Heltec V3 (button build), V4, Tracker Pro and ProMicro.
- **What each board supports** is now listed in the [docs](https://github.com/MarekZegare4/MeshCore-Solo/blob/main/docs/solo/hardware.md).

**Notes**
- No settings are reset. On the Cardputer ADV and T1 the screen is dimmer than before: Brightness now works there, and its default is the middle level.
- Tested on hardware: Wio Tracker L1 (OLED) and L2. The changes for the other boards weren't tested on hardware by me; they are listed below.
- L2 updates over WiFi from Settings > Firmware update once this release is published.

## Solo v2.5.1

> [!WARNING]
> **Going back to 2.5.0 after this update loses your contacts.** 2.5.1 moves them into new files on the first start, and 2.5.0 reads only the old single contacts file. If you might go back, back up your contacts in the MeshCore app first.

**Fixes**
- **Contacts lost, or not saved, on boards with a small-block flash filesystem** (GAT562 30S / Mesh Tracker Pro, ProMicro, Simpson, Heltec T1, T-Echo Lite): contacts are now kept in files of 25, and only the files that changed are written. A long contact list fits again, alongside room kept for the message history, routes, trail and language pack.
- **Long "freezes" when saving contacts on the QSPI boards** (L1, T-Echo, Watch13, Muzi Base): every flash read waited a whole millisecond. A save after removing a contact took 0.7–3.3 s and now takes 0.1–0.5 s. Pruning 100 contacts now takes about 0.1 s instead of about 0.35 s.
- **A hang is caught on every board from the very start of boot**: one watchdog for all platforms, fed through the long steps of setup.
- **L2: the 2.5.0 merged image (`-merged.bin`) didn't boot** when flashed whole: it now uses the flash mode of a normal upload.
- **A long contact or channel list read by the configurator could turn favourites off.** Lists too long for one reply (favourites, muted, always heard, melodies, bot allowed, SOS channels) were cut mid-name, and saving one back turned the rest off. Such a list now ends in `...` and can't be set back that way; the configurator reads it whole in parts.
- **A long conversation's history scrolled in pages that looked like a wrap** (boards keeping messages on flash: L1, Watch13, T-Echo, Heltec, Cardputer, T1, Muzi Base, C6): past the newest messages the list jumped to a page of older ones and the scrollbar counted only that page. It is now one list that moves a message per press both ways, and the scrollbar shows the place in the whole conversation.
- **A backup put back refused the bot's channel or Live share's target when it was "none"** (their channel slot empty): the console now takes `none` for them, as it reads them.

**New**
- **Full backup in the configurator** (Backup tab): besides the settings, now the contacts, channels, scopes, routes, waypoints, quick messages, melodies and the battery curve. With a password the file is encrypted (AES-GCM) and also holds the identity key and, on the L2, the saved WiFi passwords. The WiFi passwords leave the device over a USB cable only. When the screen lock is set, the identity key needs its PIN (also for the MeshCore app's identity backup: turn the lock off for it). If the connection drops halfway (Bluetooth out of range), connect again and press Continue: what's done is kept. Loading a backup twice changes nothing, and lists are never emptied on the way.
- **The clock from the configurator** (Device tab): the device's time against the computer's, set from it with one press over USB or Bluetooth, and the time zone set to the computer's when they differ.
- **Full backup from a terminal**: `tools/config.py export` / `import` (in the firmware's repository, with uv) now saves and loads the same backup as the configurator, encrypted too (`export -e`).
- **Long lists in the console**: `get <list> <from>` reads a long list in parts, and `set <list> +a,b` / `-a,b` adds or takes off names. New commands for the scope list: `scopes`, `scope.default`, `scope.ch.<n>` ([docs](https://github.com/MarekZegare4/MeshCore-Solo/blob/main/docs/solo/settings.md)).
- **"Please wait" with a progress bar** for long steps: removing contacts, Prune now, erase, and a filesystem converted at boot.
- **L2: your own map layers** in `/sdcard/layers.txt` on the card ([docs](https://github.com/MarekZegare4/MeshCore-Solo/blob/main/docs/solo/navigation.md)).
- **Quick panels keep to three rows** with one button.
- **GDFU proxy** (Wio Tracker L1): forwards firmware updates over long-range radio. Thanks @maciellePT (#79). It is off in the release builds; turn it on with `-D GDFU_PROXY` when you build the firmware yourself.
- The VL53L0X distance sensor is left out of the Solo builds (it was never used there).

**Notes**
- No settings are reset. The contacts are moved into the new files on the first start.
- Tested on hardware: Wio Tracker L1, L2 and FireBeetle C6. The other boards, including those with the small-block filesystem, weren't tested on hardware by me this time.
- L2 updates over WiFi from Settings > Firmware update once this release is published.

## Solo v2.5.0

**New**
- **New boards** (experimental, reports welcome):
  - **MuziWorks Base + Super IO** (Uno SX1262, Duo LR1121): 128x128 OLED, joystick with Back. The magnetometer gives a compass heading while standing still. Calibrate it once on Tools > Compass. Not tested on hardware by me.
  - **Heltec Mesh Node T1**: the 160x80 LCD at its native resolution, and the user button runs the [one-button](https://github.com/MarekZegare4/MeshCore-Solo/blob/main/docs/solo/one-button.md) UI. Tested by a user.
  - **Wio Tracker L1 with a 4-colour 2.13" e-ink** (GDEY0213F51): the landscape UI, plus Status > Colors as a test card. Each refresh is a full one of about 20 s, so the screen catches up with a delay.
- **Send again / Edit and send** on your own message, for one that didn't get through.
- **Taller screens get longer quick panels.** The Home pages show as many rows as fit. On Settings that means the buzzer, auto-off, message alert and auto-lock, changed right there.
- **Wake by button from hibernate** on the T-Echo (side button), the T-Echo Lite (BOOT) and the Muzi Base (joystick centre).
- **T-Echo:** Rotation in quarter turns (0°, 90°, 180°, 270°).
- **MECP 1.5.0**: 11 new codes, which used to show as raw tags (e.g. "M17"). Thanks @Blake-Latchford (#78).
- The blue Bluetooth LED stays off on the nRF52 boards. The status bar icon shows the same.

**Fixes**
- **Deaf radio after a strong nearby signal**: the SX1262 AGC lockup fix is now on every board, and it also holds through power-save receive.
- **Stuck at boot after a power cut during a flash write (nRF52)**: the filesystems moved to littlefs 2. The old ones are converted in place on first start, with every file kept. On the boards with QSPI flash (L1, T-Echo, Watch13), the internal filesystem also gets its own 4 KB blocks, which a power cut can't tear.
- **Message history deleted** when the settings were lost: only turning Keep messages off deletes it now.
- **Early low-battery shutdown**: the battery isn't read during or just after a transmit.
- **Hang at boot (nRF52)** when an I2C device held the bus after a reset: the bus is cleared first.
- **Clock jumped +28 h** after 48.5 days of uptime (nRF52).
- **An IMU or EEPROM taken for a clock chip**: an RTC is used only if it reads like one.
- **Heltec V3**: the radio's hardware reset pin is wired again.
- **Cardputer ADV**: the arrows, Esc and Backspace work without Fn, and Fn+Del unlocks the lock screen.

**Notes**
- No settings are reset.
- **Flashing an older Solo afterwards erases the nRF52 filesystems** (contacts, channels, settings), because older firmware can't read littlefs 2. If you might go back, back up first: contacts and channels in the MeshCore app, settings in the configurator.
- L2 updates over WiFi from Settings > Firmware update once this release is published.

## Solo v2.4.1

Solo now runs on **MeshCore 1.19** (companion v1.19.0).

**New**
- **Language packs.** The screens can now be in another language: the configurator's Device tab puts a pack on the device, and Settings > Display > **Language** switches between it and English. **Polish** is the first. It works on the ESP32 boards (L2, Heltec V3/V4, Cardputer, the Sharp devboard) and on the nRF52 boards with QSPI flash (L1, T-Echo). A pack survives updates; `lang delete` takes it off. Want to translate Solo into your language? See [Contributing a translation](https://github.com/MarekZegare4/MeshCore-Solo/blob/main/docs/solo/developer/i18n.md).
- **New board: LilyGO T-Echo** (experimental): the side button runs the [one-button](https://github.com/MarekZegare4/MeshCore-Solo/blob/main/docs/solo/one-button.md) UI, the touch key is Back (held: the front light), 200x200 e-ink. Not tested on hardware by us; reports welcome.
- **Time zones in quarter hours** (#75): `set tz.offset 5.5` (or `5:30`, `5.75`, `-3.5`), and the Time zone menu lists all 38 zones in use. Whole-hour settings are kept as they were.
- **From MeshCore 1.19:**
  - GPS commands: `gps period` (any time, e.g. `2m`), `gps firstfix` (how long to search for the first fix), `gps once`, `gps sync`, `gps fix_stats`.
  - `ble.name` for your own Bluetooth name, `adc.multiplier` to scale the battery voltage, and `get/set buzzer` as upstream names the sound switch.
  - Upstream's security and stability fixes, among them the CLI reply buffers and contact names from the app.

**Fixes**
- **Starring a contact** (or changing its path, telemetry or pin on the device) made it look just heard: "seen 0 s" in Nearby, and it moved to the top. The time it was last heard is now kept.
- **Learning the battery curve** was lost when the device went dark before the low-battery shutdown (e.g. the shutdown level was changed during the run, or the cell gave out first). The run is now kept on the flash: after charging, the curve is worked out from it. A restart on battery carries on with the run. A run under 6 h says so instead of ending silently.
- **A setting with a value none of the menu's steps has** (set from the console or the app, e.g. `gps period 2m`) showed the nearest step. It now shows the real value.
- **L2:** the screen title fits on one line.
- **Polish wording**, less literal throughout.

**Notes**
- No settings are reset.
- **Language packs on the L2 and other ESP32 boards need a full flash over USB once** (the `-merged.bin` at `0x0`, e.g. from the website's flasher): the pack has its own flash partition, which an update over WiFi can't add. Without it the device says so. Everything else works after an update over WiFi.
- L2 updates over WiFi from Settings > Firmware update once this release is published.

## Solo v2.4.0

**New**
- **MECP (#63).** Solo now speaks [MECP](https://github.com/mecp-org/MECP), an open format for short emergency and coordination messages that other mesh clients use too:
  - An **SOS** goes as `MECP/0/B01 P05 lat,lon …` (your text after it, the time as `@HHMM`). **Stop** sends `MECP/3/B03`, and the SOS pin goes away on the devices that got it.
  - A **shared waypoint** goes as `MECP/3/C08 lat,lon name`, a **one-off position** as `MECP/3/P05 lat,lon`. Live position sharing stays on `[LOC]`, as it's sent every few minutes.
  - MECP messages from anyone are **shown in words**, e.g. "MAYDAY: Injury, At GPS coordinates". A distress beacon or a MAYDAY counts as an SOS (alert, pin on the map, Navigate), a position as a position. A received `B02` acknowledges your SOS.
  - Solo's own `[SOS]`, `[WAY]` and `[LOC]` are still read, so older devices' messages work as before. See [Location messages](https://github.com/MarekZegare4/MeshCore-Solo/blob/main/docs/solo/location-messages.md#mecp).
  - The decoder and encoder are by @Blake-Latchford (#64, #65, #66).
- **Signal bars (#60)** in the status bar: how well repeaters near you were heard in the last 10 minutes. Empty until the first repeater is heard, then grey (on the L2) when the last one is older. Status > Radio (L2: Diag > Live) names the repeater and its SNR. Nothing is sent for it. Settings > Display > **Signal bars**.
- **Map views and zoom** on every map (Trail, Nodes, Home's mini map, L2 Map tools):
  - **View: All / Trail / People / Waypoints** chooses what the map fits in, and it's kept. **All** now always includes your waypoints.
  - **Up / Down** zoom in steps down to a set scale (100 m to 50 km across). On one-button boards: Zoom in / Zoom out in the menu.
- **A new compass** (Tools > Compass), on every screen:
  - Where there's room (the L2, the 4.2" and 4.26" e-ink, the Sharp) a **dial** that turns under a fixed pointer, the degrees in large digits beside it. On the OLED and the 2.13" e-ink a **tape** across the screen, with the heading under a pointer in the middle.
  - With **somewhere to go** (the next bend of a route you follow or of Track back, else the Locator's target) it shows where it lies and how far: "40° right", "ahead" within 10°, "1.2 km". On the L2 a green arc runs from the pointer to it: turn until the dot is under the pointer.
  - The heading comes from a calibrated compass where the board has one, else from the course you walk. Without one it says why: waiting for a GPS fix, the GPS off, or move to set the heading.
- **Your marker is an arrow** on the maps, pointing the way you're heading (from the course you walk). A cross when there's no heading yet.
- **The battery curve learnt from your own cell** (L1, L2 and the other nRF52 boards): let the device run down from full to the low-battery shutdown in one go, without USB, and it learns how your battery empties. The time left then follows your cell, and gets better with each run. On by default: Settings > Power > **Learn battery**. On the L2 the points of the curve can also be set by hand in 0.01 V steps.
- **Configurator:**
  - **Live view**: the device's screen in the browser, and you can use it from there: the keys, the button, or the L2's touch.
  - **Every setting** is now in it and in `tools/console.py`: SOS, the bot, alarm, coverage map, GPIO, repeater, screen, keyboard, chat list, power saving, sounds per chat, Home's fields and favourites, radio presets, the lock PIN, WiFi (L2), and more. Settings a board has no use for are left out.
  - Much faster: all settings read in one go; an L2 screenshot in about a third of the time.
- **Chats on the website**, a page of their own next to the configurator: your direct messages, channels and room servers in the browser over USB, read from the history the device keeps, and new messages sent from there. Nothing is taken from the phone's queue, so the app still gets every message; opening a chat marks it read, as on the device. A device used before connects by itself.
- **New board: GAT562 Mesh Tracker Pro** (experimental): joystick, GPS, no buzzer. See [Hardware](https://github.com/MarekZegare4/MeshCore-Solo/blob/main/docs/solo/hardware.md#gat562-mesh-tracker-pro). By @tywilly (#73).

**L2**
- **The Gallery shows a trail or route on the map** when you tap it, before Load or Follow: dashed, with the card at the bottom. The same from Map tools and after a GPX import.
- **Time left on battery** was 2-4 times too long: the L2 now has its own cell's curve, learnt over two full runs.
- **`!buzz`** from the bot now buzzes on the L2 too (it only answered "Buzzing").

**Fixes**
- **L2 hang after a long time with the screen off.** Screens rebuilt while the screen was off (a message, the lock screen) were kept in memory until it came on again; a long enough spell ran the memory out and the device restarted. Diag > Live and the History chart now show the PSRAM, and crash reports include it.
- **L2 crash** when holding a message after using the map with little memory left.
- **L2 memory after the map**: the map's tile cache now leaves about 1 MB of PSRAM free (it took all but ~200 KB).
- **L2 did not start on its own** when plugged in after the battery had run down or after Power off: it needed the reset button. It now starts within 30 s of USB power coming.
- **`!buzz`** is no longer cut short by the message's own sound, and the reply says how long ("Buzzing 5 s").
- **`set dutycycle` did nothing** (#67): the console said OK and the airtime limit stayed as it was. Now it is set (e.g. 10 % for the EU 869.4–869.65 MHz band). By @GHOSTEMANE (#69).
- **Location requests with GPS power saving** (#68): a contact allowed to ask for your location got none while the GPS slept between fixes. Now it gets the last fix from the GPS, if it is younger than two sleep periods plus two minutes; never a typed position. By @GHOSTEMANE (#70, #71).
- **A GPS that couldn't be switched on** (#72): when the GPS module said nothing in the first seconds after the start (one had got stuck silent, and a restart or power off didn't clear it, as its power stays on), switching the GPS on did nothing at all. Now the device holds it off for a second, wakes it and listens again ("Looking for the GPS..."), also by itself at the start when the GPS was left on; "No GPS found" if it still says nothing. `gps diag` in the console tells how the GPS answered. On the L1, "No GPS found" now says what brings a wedged module back: the power switch off, then on.
- **Polish (and other) letters cut in half** at the end of names fitted into a shorter field: waypoint labels, live-share and SOS names, route and GPX names, the bot log, toasts, message history, path hops, Home's conversations. A channel reply's @[nick] could put half a letter into the message sent. Names are now cut on a whole character.
- **A contact added from the app without a position** got a random one (whatever was in memory), and could show up on the map somewhere odd.
- **Admin commands with a long value** reached the node cut short. The editor now stops where the command still fits.
- **Messages lost when the flash filled up** mid-save: the history believed it had kept them. Now a message counts as saved only once it is read back from the flash, and the rest is tried again.
- **L2: the contact list to the app** took seconds with the screen off (over 30 s for 112 contacts); now about a second.
- **GPX routes simplified** on the L2 and on the website could come out slightly different from the same file, one straying further than shown. They are now the same.
- **Channel names sent to the app** could carry leftover bytes after the name.
- **Rescue console:** `cat` of a large file restarted the device.

**Thanks** to @Blake-Latchford, @GHOSTEMANE and @tywilly for their pull requests in this release.

**Notes**
- No settings are reset. New options start at their defaults: Signal bars On, map View All, Learn battery On.
- **Solo 2.3 and older don't understand an MECP SOS:** they show it as a plain message, with no alert or pin. Update the devices in your group together.
- The configurator needs Solo 2.4 on the device for the new settings, the live view's controls; Chats needs it too.
- **ProMicro:** without a CardKB it runs on [one button](https://github.com/MarekZegare4/MeshCore-Solo/blob/main/docs/solo/one-button.md), a push button from P1.00 to GND (not tested on hardware).
- **Not tested on hardware this time:** the GAT562 Watch13, the M5Stack Cardputer ADV, the T-Echo Lite + KeyShield and the Simpson. Reports are welcome.
- L2 updates over WiFi from Settings > Firmware update once this release is published.

## Solo v2.3.0

**New**
- **Planned routes.** Plan a route on a computer in any planner that saves GPX, put it on the device, and follow it:
  - The navigation view points to the next bend and shows the distance left and the time to the end.
  - **Off route** plays a tune when you stray more than 50 m. **Back on route** tells you when you're on it again, and **Route finished** at the end.
  - Follow it either way round. It keeps going on any screen and through a restart, and picks up where you were, even after a detour.
  - Home's map draws it, and the compass marks the next bend.
  - The device keeps 8 routes of up to 4,000 points. Send them from the [configurator](https://solo.marekzegarek.com/configure.html) or with `tools/route.py`. On the device: Tools > Trail, hold Enter, **Routes...**
  - On the Wio Tracker L1 (OLED and e-ink), the L2, the Watch13, the Heltec V3/V4 and the Cardputer.
- **Track back.** Your trail, followed back to where you began, the same way as a route: **Off route**, corners you cut are skipped, the time to the start, on any screen and through a restart.
- **One button.** The whole interface from a single button:
  - The Heltec V3/V4 have new `-button` firmware files that run on the PRG button alone, with nothing wired up. On the GAT562 Watch13 the second button is Back.
  - **Click** goes to the next row, **double click** goes back, **hold** is OK. Hold **2 s** for the menu or to unlock, **5 s** for SOS.
  - Text is typed by letter groups, a PIN on a combination lock, and the ringtone editor works too. See [One button](https://github.com/MarekZegare4/MeshCore-Solo/blob/main/docs/solo/one-button.md).
- **Configurator.** A web page that sets up the device over USB from Chrome or Edge on a computer: [solo.marekzegarek.com/configure.html](https://solo.marekzegarek.com/configure.html).
  - Every setting, Home's pages, quick messages, the two melodies (paste a ringtone, hear it, send it), routes and the trail, waypoints, screenshots and the console.
  - A backup to a file and back, also to set up a second device the same way.
  - The same works without a browser: `tools/config.py`, `tools/route.py` and `tools/console.py`.
- **Set the clock by hand (#59).** **Settings > Clock**, before Time zone:
  - Setting it more than 5 minutes back asks first. Other nodes keep the newest time they've had from this one, so for that long they ignore its adverts and its logins to repeaters and rooms. Messages go as usual.
  - **Time from GPS** can be turned off, for a GPS that gives a wrong time. It's on by default.
  - The phone app may now set the clock up to an hour back, to correct a clock that ran ahead.
- **Radio power save is back.** **Settings > Radio > Power save**:
  - **On** hears every node and the radio sleeps about a third of the time.
  - **Max** sleeps about two thirds of the time at SF8 and below, but misses nodes on firmware older than companion v1.16.
  - It's off by default, off while repeating, and SX1262 radios only. The radio also wakes faster from each sleep.
- **Waypoints:** **+ Mark here** at the end of the list. With a target set, Locator offers **Navigate**.

**L2**
- **Coverage map (MatterMap)**, voluntary and off by default. **Settings > Coverage map** records where the mesh is heard as you walk: every packet with your position and its signal, saved to the SD card and uploaded to [MatterMap](https://mattermeshos.com/coverage/), the coverage map by Andrea Quartararo ([MatterMesh OS](https://mattermeshos.com)), over your saved WiFi.
  - Nothing is recorded inside your **home zone**. Setting the zone also takes out points already recorded there.
  - **Delete recorded points** removes everything on the card.
  - See [Coverage map](https://github.com/MarekZegare4/MeshCore-Solo/blob/main/docs/solo/coverage-map.md).
- **GPX routes from the SD card:** Map tools > Route > **Import** reads a `.gpx` from `/routes` or the card's top folder. The Gallery has a **Routes** tab.
- **Map:**
  - Lines are easier to see on any map layer: the trail is blue, the route magenta, Track back dashed over the trail.
  - Home's mini map shows your trail, route and target.
  - Recent packets lists every packet heard.
- **Faster:**
  - Screens build about twice as fast and draw 25-40% faster.
  - Moving the map is about 40% faster, and map tiles are read off the card twice as fast.
  - With 8 packet flows on the map, the device is no longer busy all the time.
- **Longer battery:**
  - With the screen off on battery, the processor slows down while it waits.
  - With the screen off, the device is now busy 3% of the time instead of 46%.
- **If it ever hangs,** it restarts by itself within 30 s, and your trail comes back. It then writes a report to `meshcore/crash/` on the card: please attach it to a bug report.
- **Settings > Clock** sets the date and time on wheels, like the alarm.
- **Map tools:** Reset is red, and grey when there's no trail. After a reset the height chart goes too.

**Other devices (OLED and e-ink)**
- The M5Stack Cardputer ADV takes screenshots.
- The Simpson, the Cardputer and the T-Echo Lite + KeyShield keep their keyboard or keypad. One-button mode is only on one-button boards. A CardKB keeps the normal keyboard.

**Fixes**
- **Heading at walking pace.** Below 5.4 km/h the heading never updated. It now comes after about 12 m and holds while you stand.
  - The direction to a target close by is right: it was up to 9° off at 5 m.
  - The time to arrive no longer jumps about.
- **Battery time left** no longer promises days after a quiet night.
- **A clock set back** no longer comes forward again at the next start.
- **The phone app on Bluetooth and a tool on USB together:**
  - Each now gets only its own replies. Before, they read each other's and showed stray errors.
  - Messages still reach both.
- **Heltec V4 over USB:** some replies to the configurator and the console never arrived.

**Notes**
- No settings are reset. New options start at their defaults: Power save Off, Time from GPS On, Coverage map Off.
- The configurator and the USB tools need Solo 2.3 on the device.
- **Not tested on hardware this time:** the GAT562 Watch13, the M5Stack Cardputer ADV, the T-Echo Lite + KeyShield and the Simpson. They build and share the code tested on the L1, the L2 and the Heltec V4. Reports are welcome.
- L2 updates over WiFi from Settings > Firmware update once this release is published.

## Solo v2.2.1

A quick fix release.

**Fixes**
- **ESP32 boards start again (#58).** Since v2.1.0 the M5Stack Cardputer ADV and the Heltec V3 / V4 crashed at every start: three dots, then a reset, over and over. The screen setup asked for something that wasn't there yet. Erasing the flash didn't help. They start normally now, and your settings are kept. Thanks for the report.
- **E-ink going grey.** v2.2.0 put the panel to sleep a second after each refresh. On some panels the picture then faded to grey within seconds. By default the panel now stays powered, as it did before v2.2.0.

**E-ink (Wio Tracker L1)**
- **New: Settings > Display > Panel sleep.**
  - **Off** (default): the panel stays powered and every picture stays crisp, on any panel.
  - **On**: the panel goes to sleep a second after its last refresh. That's what the panel maker recommends. Nothing is held on the screen for hours, so nothing burns in, and the battery lasts longer. Only turn it on if your panel stays crisp with it.

**What we found about the L1's 2.13" panels**

The L1 E-Ink uses a Good Display GDEY0213B74 panel. It is marked **0213BN-B74**. Not all of these panels behave the same:
- **Some panels keep their picture without power,** as e-paper should. On these, Panel sleep On works well.
- **Panels marked "V4"** lose the picture to grey a few seconds after the power to the panel goes off. This happens after a full refresh as well as a partial one. A full refresh only clears what earlier screens left behind; it doesn't make the picture last. A longer, stronger refresh didn't help either: we tried forcing the panel's cold-weather setting, and the refresh got slower but the picture still faded. It looks like a difference in the panels themselves, not something the firmware can drive around. These panels stay crisp only while powered, so leave Panel sleep **Off** there.
- **To know which you have**, turn Panel sleep On and watch the screen for a minute after it changes. If it greys, turn it back Off.
- A full refresh still happens every 10 partial ones by default (Settings > Display > Full rfsh). It clears ghosting, and with Panel sleep Off the picture is driven again right after it, so it stays crisp.

Thanks to NIk on discord who tried several builds on their panels to pin this down.

**Notes**
- No settings are reset. Panel sleep starts Off.
- L2 updates over WiFi from Settings > Firmware update once this release is published.

## Solo v2.2.0

**New**
- **Two channel bots.** Tools > Bot > Channel now has **Bot 1 / Bot 2**. Each one has its own channel, trigger, reply, commands, allowed list, actions and reply gap. For example, `test` → `ok` on #test and `!batt !loc` on #bot. Your current channel bot becomes Bot 1.
- **Battery since boot and time left.** The battery chart now goes back to when the device was switched on. **Time left** is worked out from how fast the battery has gone down since it was last unplugged, using your battery curve. It shows after 30 min on battery and says *charging* on USB. L2: Diagnostics > History. Other devices: Status > Power.
- **SOS, from the feedback on #56:**
  - The countdown now starts at 30 s by default, so there is time to stop an SOS started in a pocket.
  - The countdown ticks louder, whatever the volume, and blinks faster towards the end.
  - **Advert** can now be Off, 0-hop or Flood. The auto advert pauses while an SOS runs.
  - Hiding the SOS view tells you how to get back to it.

**L2**
- **Keyboard:**
  - The rows line up, and a comma sits beside the space bar.
  - Hold a key and slide along its accents. Let go on the one you want. The one you picked last comes first next time.
  - Tap shift twice quickly for caps lock.
  - Hold backspace: it deletes letters first, then whole words.
  - Taps register faster.
- **Quick panel:**
  - It follows your finger down from the status bar, and only a pull opens it, so a tap no longer opens it.
  - All eight tiles fit on one page.
  - The slide is smooth.
- **Clock page:** tap a field to go where its value comes from:
  - battery: the history chart;
  - GPS: the GPS screen;
  - contacts: Nodes;
  - unread: Messages;
  - a sensor: every sensor's reading.
- **Clock from the internet** without anything else using WiFi:
  - **After start-up:** with WiFi on and a network saved, the device connects once just to get the time, then turns WiFi off again.
  - **Saving a network** in Settings > WiFi also sets the clock.
- Favourites: no hint under the tiles.

**Other devices (OLED and e-ink)**
- **E-ink burn-in:** the panel now goes to sleep a second after each refresh, keeping the image. Before, a still screen stayed powered for hours and could burn in. A full refresh now happens every 10 partial ones by default, against ghosting.
- E-ink SOS: the countdown blinks on every frame and ticks on time, even during a slow refresh.

**Fixes**
- **Nodes:** with more contacts than rows, the list kept the first ones in the table, usually the ones made at home. In another town, none of the nodes around you showed, in the list or on the map. It now keeps the best ones: favourites, then the nearest or latest. Live and SOS shares always stay on the list. The L2 map ranks contacts by what is around the middle of the view.
- L2 chat: if a message came in while a message's menu was open, Reply / Path / Resend could act on the next message.
- L2 Gallery: the tabs respond while thumbnails are still loading, and the spacing is even.
- L2 SOS: the countdown blinks the backlight on a red screen instead of redrawing the whole screen, which tore.
- L2 keyboard: after sliding a finger off a held key, the next key you tapped was sometimes lost.

**Notes**
- No settings are reset. New options start at their defaults.
- L2 updates over WiFi from Settings > Firmware update once this release is published.

## Solo v2.1.0

**New**
- **SOS (experimental, issue #56).** Off by default. After a countdown your position goes to the channels and contacts you choose, and is sent again until someone answers with the ACK word. **Answered** shows who replied, what they wrote and when. An optional beep plays `... --- ...` until you end it. While an SOS runs, the screen goes off after 30 s and the repeater rests (WiFi too on the L2). A received SOS shows a banner and stays on the map for 24 h. Other devices: Tools > SOS, start by holding Back for 3 s. L2: the SOS app, start by holding the top button for 5 s and sliding (this works over the lock screen and the PIN too). The message starts with `[SOS]`, then your own text with placeholders (`{loc} {alt} {time}` by default, `{batt}` too); the position always goes. The messages stop once someone answers, but a zero-hop advert with your position goes on until you end the SOS, with each send and then at the Repeat interval (every 5 min with Repeat off), so anyone in range sees you on their map in any app, and a Solo that received your SOS moves it as you move. The GPS stays on until the end. Settings changed while it runs count at once. On the L2 someone's SOS is a red, pulsing dot on the maps and says `SOS` in Nodes. **Still experimental: feedback on #56.**
- **Discover (route discovery).** Under Route (L2) or Path / trace (other devices): ask a contact for its route, with 1, 3 or 5 tries 20 s apart. The routes found can be used in the route editor, the way back as well.
- **Routes from messages on the map.** A route written in a message can be shown on the map (L2: Route, other devices: Show route).
- **Summer time.** Settings > Summer time (Europe, North America, Australia, New Zealand) moves the clock an hour ahead and back by itself. The alarm keeps its time across the change.
- **GPS is off:** starting the trail, live share or track back, sharing or marking your position, or centring the map on you now asks to turn the GPS on, instead of waiting silently or switching it on unasked. A share or a mark waits for a fresh fix.
- **Bot**
  - New: `{path}` / `!path` (#55), `{snr}` / `{rssi}` / `!snr`, `!dist`.
  - **Allowed commands**: which commands it answers, set per channel, room and direct.
  - Actions can be limited to favourites (**Actions by All / Fav**). **Position = Fav** limits who gets your position the same way.
  - **Reply gap**: a minimum time between its replies.
  - Commands count only at the start of a message.
  - On the L2: a **Log** tab with the bot's last 32 replies.

**L2**
- **Gallery** app: your screenshots as thumbnails, a full view with swipe and delete, and the saved trails.
- The clock is set from the network (NTP) while WiFi is up.
- **Settings in one consistent order**:
  - Name and Radio first.
  - Then Bluetooth, WiFi and GPS side by side. Tap a row for its details: the pairing PIN, saved networks, or the GPS screen, which has a new **Options** tab for power saving and the fixed position.
  - Then Device, Mesh & data (Auto-advert is now under Adverts & privacy) and System.
- **Recent packets on the map**: tap the packet-flow legend to list the last 10 packets and replay one, or **Play all**.
- Keyboard: a second symbols page behind `#+=` with brackets and the rest of ASCII.
- One switch size and one height for main action buttons on every screen.

**Other devices (OLED and e-ink)**
- **Messages kept across a power-off** (Wio Tracker L1 OLED and e-ink, GAT562 Watch13, Heltec V3 / V4, Cardputer ADV; the other boards have no flash to spare). Settings > Messages > **Keep messages** (Off / 500 / 1000 / 2500; off by default) saves them on the flash. Scroll past the oldest message to read older ones. **Delete after** and **Delete history** clean up. A busy channel can be left out with Channel options > **Save**.
- E-ink: a shutdown leaves **Powered off** on the panel.
- E-ink SOS: its status refreshes every 15 s and counts in minutes, so the panel isn't redrawn every second.

**Fixes**
- **Share my pos** with the GPS off could send the last, possibly old position as the current one. It now asks to turn the GPS on first. From Trail it also goes to a running live share, as it does from the Map page.
- Discover: a reply that came after its try had timed out could replace the contact's route.
- Settings: the time zone says it's the winter time, which summer time adds an hour to.
- Home: the title bar was missing for a moment when the Clock page is hidden.
- Channel list: says "Fav only" when that filter hides every channel (#54).
- Bot: `!hops` / `{hops}` say "known route" as `!path` does.
- L2: map lines start from the middle of the position and node dots.
- On a locked device with the screen off, one click of Back could start an SOS and cancel it straight away; after an unfinished unlock sequence the Back hold sometimes didn't start one; picking an SOS contact stalled the device for a moment.
- L2: a setting change could be saved at once instead of a moment later, a WiFi test could time out straight away, and the home page could flip without the hold at the edge.

**Notes**
- No settings are reset. New options start at their defaults.
- L2 updates over WiFi from Settings > Firmware update once this release is published.

## Solo v2.0.2

**New**
- Turn dial / compass rose in navigation (L2 nav bar and narrow L1/OLED screens)
- Path hash size on Status > Radio (L2: Diag > Radio)
- `UI_NO_HIBERNATE` flag hides the Hibernate row
- Simpson board updates (PR #53)

**Fixes**
- L2: top button wakes the screen at once and switches it off on release; no bright bar at power-on; banners/toasts no longer wait on a sleeping screen; battery shows icon, percentage or voltage (not the icon too); chat previews no longer cut at the bottom
- L2: SD unmount waits for the tile being read, with a timeout so Format / USB drive can't hang the UI
- `!temp` / `{temp}` fall back to the chip's temperature
- Nearby: names take the room the row leaves; long distances can't squeeze them to nothing
- Settings: Home pages listed in order, numbered 1-10
- Simpson: Enter isn't lost when another key is pressed while it is held
- Status: GPS chip no longer highlighted while the receiver is duty-sleeping

## Solo v2.0.1

A small update to 2.0: a new board, a boot-loop fix for the ProMicro with a CardKB, and a few smaller fixes.

Coming from 2.0, your settings, contacts, channels and messages stay as they are, and you don't need to erase the flash.

> [!NOTE]
> **Wio Tracker L2:** Settings › Firmware update finds 2.0.1 and installs it over WiFi.

### New board

- **Simpson** *(experimental)*: a DIY nRF52840 board with an SH1106 OLED and its own keypad (T9 typing, buzzer). Its schematic and keypad are in the [hardware docs](https://github.com/MarekZegare4/MeshCore-Solo/blob/main/docs/solo/hardware.md#simpson). Thanks to @sim1988son (#49).

### Fixes

- **ProMicro with a CardKB:** since rc3 the device froze on the boot screen and rebooted over and over. On this board the CardKB shares the I2C bus with the screen, and the keyboard was being read in the middle of a screen update. (#51)
- **ProMicro and GAT562 Mesh Watch13:** Cyrillic, Greek and accented letters now show as themselves instead of filled squares. Both builds now have the full screen font the other OLED boards already use.
- **Ping (OLED):** the ping result window now scrolls. Up and Down reach the last row (SNR back), which used to be hidden, and Enter sends the ping from any row. (#50)
- **Wio Tracker L2:** a long screen title now fits in the title bar. First the battery percentage, then the button labels make room for it (their icons stay); only if that isn't enough is the title shortened with "…".

### For builders

- New build flag `UI_ENTER_DOUBLE_BACK=1`: double-clicking Enter goes back, for a joystick whose Back button is hard to reach. Off by default; only the GAT562 30S target wires it up. See [build flags](https://github.com/MarekZegare4/MeshCore-Solo/blob/main/docs/solo/developer/build-flags.md).

## MeshCore Solo Companion Firmware v2.0

The biggest Solo release so far:
- the Wio Tracker L2 with a colour touch interface;
- four e-ink builds for the Wio Tracker L1;
- a new interface on the OLED;
- the settings the phone app used to keep to itself, now on the device.

Built on MeshCore 1.18. This page lists everything new since 1.28. Testers coming from a release candidate will find what changed since rc3 at the end.

> [!WARNING]
> **Coming from 1.x: your settings start again from the defaults**, apart from the node's name and position, its radio settings (frequency, bandwidth, spreading factor, coding rate, TX power), the Bluetooth PIN and the default scope, which carry over.
>
> **Coming from rc1, rc2 or rc3: every setting starts again from the defaults**, including the **device name, the radio settings and the Bluetooth PIN**. 2.0 saves its settings in a new file, `/prefs.json`, and doesn't read the release candidates' file. **Set your radio first** (Settings › Radio, or the app), or the device won't hear your mesh.
>
> Either way, your identity, contacts, channels, scope list, messages, waypoints and trails stay as they are, and you don't need to erase the flash.

> [!NOTE]
> **Wio Tracker L2:** from rc1 or later, Settings › Firmware update finds 2.0 and installs it over WiFi.

### New devices and builds

- **Wio Tracker L2**, with a colour touch interface built for its 320 × 240 screen:
  - **Home**: a phone-style home screen with the clock, telemetry, a small map and the apps, which you can arrange. Pull down from the status bar for the quick panel: Bluetooth, WiFi, GPS, sound, trail and live sharing switches, advert, lock and brightness.
  - **Map**: an offline map from the microSD card, downloaded on the device over WiFi, with hiking trails, a grid, a scale bar and saved trails. **Layers**: Topo, Light, Dark, Satellite and Esri Topo.
  - **Messages**: history kept on the SD card.
  - **GPS** on three tabs: Sky, Signal and Details.
  - **Diagnostics**: an RF noise tab, and charts with a readout under your finger.
  - **Clock**: alarm, timer, stopwatch, calendar, and a big clock in the splash's lettering.
  - **A dark and a light theme**, with an accent colour.
  - **Flashlight** app.
  - Also: a screen PIN, screenshots, the SD card as a USB drive, and firmware updates from GitHub over WiFi.
- **Four Wio Tracker L1 E-ink builds:**
  - **2.13" landscape**, with a larger 8 × 13 font.
  - **2.13" portrait**: the tall screen fits whole message bubbles, a trail map with a height profile, the clock, the calendar and charts.
  - **4.2" 400 × 300** (`WioTrackerL1Eink42`): a 9 × 15 font, its own icons, and screens laid out for the room: status tiles, a node list with a detail pane, charts and the sky view.
  - **4.26" 800 × 480** (`WioTrackerL1Eink426`, Good Display GDEQ0426T82), laid out like the 4.2", with **Text size** and **Icon size** in Settings › Display. Contributed by @pmow.

### A new interface on the OLED and e-ink

- **Home pages slide sideways**, with quick panels and a map page. Each panel's first row is the way into the full screen ("All settings", "All messages", "All tools"); the rows after it are shortcuts.
- **One Status page and screen** replace the Radio, GPS and Sensors pages and Diagnostics.
- **Settings** use one list style throughout, with switches for on / off values.
- **Alerts drop in from the top** as a banner and slide away. **Message alert** in Settings › Display picks the banner, a small envelope with a count beside the battery, or no alert.
- **Popups, alerts and bubbles** share one soft-cornered frame. Tab bars glide, and the page below slides in. The screen redraws only the parts that changed.
- **A bolt beside the battery** while USB power is connected (nRF52 boards and the L2).
- **Nearby › Map**: the nodes with a position and you on one view. On e-ink it also writes the nodes' names beside their dots and draws your trail and waypoints. On the 4.2" and 4.26" the selected node sits beside the map, with a compass pointing at it.
- **Clock tools**: a calendar with today and the alarm's days.
- **Tools › Satellites**: a sky plot and a signal bar for each satellite.
- **Tools › System › Flashlight**: the whole screen lit (not on e-ink).
- **The keyboard's cursor mode** marks the place between letters, and Up / Down move a word.

### The phone app's settings on the device

- **Privacy**: whether your adverts carry your position, and how exactly: **Exact**, or rounded to about 100 m, 500 m or 1 km on a fixed grid. A fixed position, typed in or taken from a waypoint. Who may ask for your status, location and sensors. The Bluetooth PIN. Precision contributed by @pmow.
- **Adding contacts**: all heard nodes or only some types, up to how many hops, and whether to replace the oldest when the list is full.
- **Advanced radio**, at the end of Radio: path hash size, double ACK, listen before talk, interference threshold, RX boost, RX delay and airtime.
- **Per contact**: who may ask for its telemetry, reset its path, share it with the nodes nearby.
- **Factory reset** in Settings › System, asked twice.
- **A console**: the phone app's console and the site's USB tools take upstream MeshCore's companion commands, plus a key for every setting (`keys`, `get`, `set`).
- **The app on Bluetooth and USB at the same time.** A Bluetooth connection no longer shuts the USB link, and turning Bluetooth off leaves USB on.

### Messages and contacts

- **A conversation opens at its first unread message**, under a "New" line. Messages that arrive while the screen is dark or locked stay unread until you see them.
- **The bytes a message has left**, counted as it will go out, shown over the last 40 bytes. Nothing past the limit can be typed or sent.
- **Path and trace**: **Path / trace** in a contact's options (**Route** in a node's card on the L2):
  - Edit the repeaters a message goes through.
  - Trace the path out and back, with the signal in dB for every hop.
  - **Find where** shows where the path stops.
  - **Keep** a route, so a path heard from the node doesn't replace it.
- **Channel order** in Settings › Contacts: by slot, newest message first, or by name. A channel's scope can be **Default**, which follows the scope the list marks as default.
- **QR codes**: of this manual, and of your contact for another phone to add (Status › System; Settings › About on the L2).
- **Unread counts show a "+"** when a full history has dropped older messages.
- **Quiet hours** mute the device on a schedule and keep the screen dark for new messages. The alarm still rings.

### Navigation and the map

- **Pointers to other nodes**: Nodes shows an arrow to each node beside its distance. Node detail shows how many repeaters a message takes to reach it. The L2 and the e-ink also draw a compass.
- **Packet flow**: every packet the radio hears is drawn as a line from its origin, through the repeaters, to you, with a legend counting each kind over the last minute. Kinds have their own colours on the L2 and their own dashes on the 4.2" and 4.26" e-ink. Off by default: **Flow** in the Nodes map's options, Map options › On the map › **Packet flow** on the L2.
- **Trails record altitude**, with a height profile showing the climb and the highest and lowest points. GPX exports carry the altitude.
- **Live location sharing has its own scope**, and each session ends by itself after 1–12 h.

### Device

- **A screen-lock PIN**, including at boot. The radio and the app keep working while the screen is locked. Contributed by @3urobeat.
- **Battery curve**: set your cell's voltage at each 10 % step.
- **The clock survives a power loss**: it is saved every 30 minutes and restored on the next start.

### Fixes

- **Pwr save (RX duty-cycle) is disabled.** With it on, the radio missed every packet from a sender with a different preamble length, such as a repeater on firmware before 1.16.
- **Signing from the app failed on the L1**: the device promised a buffer it couldn't allocate.
- **GPS power saving never updated the position**: it put the receiver back to sleep before a new fix.
- **Sending no longer stutters** while the contact list is saved.
- **Each packet heard could hold the device up for up to 300 ms** when no app was connected over USB.
- **Settings were lost on restart on a device that had run Meshtastic.**
- **Settings, contacts, channels, trails and waypoints could be lost** if the power went at the wrong moment while saving.
- **The radio stays serviced while the e-ink screen refreshes**, so a long refresh no longer misses packets.
- **ESP32 boards stay findable over Bluetooth** after the Bluetooth stack restarts.
- **Bluetooth switched off stays off** over a reboot or hibernation.
- **Messages:**
  - A flood DM's acknowledgement folded into the return path now reaches the screen.
  - A late acknowledgement for an earlier attempt marks the message delivered.
  - A direct message's last retry drops the direct path and floods.
  - A failed send keeps the text you typed.
  - A message from someone named "Me" is no longer shown as yours.
- **Scopes:** removing a scope moves its channels to the default, not to unscoped, and adverts use the default scope too.
- **Channels:** joining a #channel trims spaces and keeps the case, as the app does.
- **The room bot** no longer answers the old posts a room replays after login.
- **The alarm** follows a change of time zone.
- **A new auto-advert interval** counts from the last advert.
- **The nRF52 builds queue up to 128 messages** for the app while it is disconnected.
- **Wio Tracker L2:**
  - WiFi could fail to start or join after opening the map.
  - Fast typing: a second finger is a new tap, not a slide.
  - The SD card isn't remounted while it's a USB drive.
- **Upstream MeshCore 1.18 fixes**, among them security fixes (a buffer overflow in decryption, console buffers), the ESP32 clock reading 1970 after a crash, and the TX power on LR1121 radios.

<details>
<summary><b>Changes since rc3</b></summary>

- **Settings are saved in `/prefs.json`** (see the warning above).
- **The app on Bluetooth and USB at the same time.**
- **Path and trace**, **packet flow**, **flashlight**, **channel order**, gliding tab bars, and the lettering clock on the portrait e-ink.
- **The e-ink Nodes map**: names beside the dots, your trail and waypoints, a clearer scale bar, and on the 4.2" and 4.26" a pane beside it with the selected node and the flow legend.
- **Console**: `txdelay`, `direct.txdelay` and `agc.reset.interval`.
- **Wio Tracker L2:**
  - A light theme and map layers.
  - A title bar with the clock on screens with a title, controls in one shape, and the Nodes filters in one row.
  - The quick panel no longer stalls or tears when pulled.
  - The GPS sky plot is no longer cut off.
- **4.26" e-ink**: lines and outlines are drawn at the panel's scale, and a conversation no longer jumps on opening.
- **Fixes**:
  - GPS power saving.
  - The 300 ms USB hold-up.
  - Saving when the power goes.
  - Scopes and the room bot.
  - DM retries and late ACKs.
  - #channel names.
  - The alarm and the time zone.
  - The auto-advert interval.
  - "Me".
  - `nan` in the console.
  - Auto pwr after a TX power change.
  - WiFi, fast typing and the SD card on the L2.
  - Upstream 1.18.

</details>

---

## MeshCore Solo Companion Firmware v2.0-rc3

The third release candidate for 2.0. Settings carry over from rc1 and rc2; coming from 1.x, read the rc1 notes below first.

> [!NOTE]
> **Wio Tracker L2: install this release by hand.** Settings › Firmware update only offers final releases, never a release candidate.

### What's new

- **The settings the phone app had to itself are on the device**, on every screen:
  - **Privacy**: whether your adverts carry your position, and how exactly (**Exact**, or rounded to about 100 m, 500 m or 1 km, on a fixed grid so many adverts can't be averaged back to the spot); a fixed position, typed in or taken from a waypoint; who may ask for your status, location and sensors; the Bluetooth PIN. Precision contributed by @pmow.
  - **Adding contacts**: all heard nodes or only some types, up to how many hops, and whether to replace the oldest when the list is full.
  - **Advanced radio**, at the end of Radio: path hash size, double ACK, listen before talk, interference threshold, RX boost, RX delay and airtime.
  - **Per contact**, in a node's options (the node card on the L2): who may ask for its telemetry, reset its path, share it with the nodes nearby.
  - **Factory reset** in Settings › System, asked twice.
- **A console.** The phone app's console and the site's USB tools take upstream MeshCore's companion commands (`get radio`, `set tx`, `set name` ...) plus a key for every setting: `keys` lists them, `get` and `set` read and change them as the Settings screen shows them.
- **QR codes**: of this manual, and of your contact for another phone to add. Status › System, Enter (Settings › About on the L2).
- **A conversation opens on its first unread message**, under a "New" line, and reads down to the newest. Messages that arrive while the screen is dark or locked stay unread until you see them.
- **A fourth Wio Tracker L1 E-ink build, for a 4.26" 800 × 480 panel** (`WioTrackerL1Eink426`, Good Display GDEQ0426T82), laid out like the 4.2", with **Text size** and **Icon size** in Settings › Display. Contributed by @pmow.
- **OLED and E-ink:**
  - **Nearby › Map**: the nodes with a position and you on one view; Left / Right picks a node, Up / Down zooms on it.
  - **A calendar** in Clock tools: the month, today and the alarm's days.
  - **Cursor mode** in the keyboard marks the place between letters instead of pushing the text apart, and keeps the keys in view; Up / Down move a word.
  - **CardKB keys typed during an E-ink refresh** aren't lost any more. Contributed by @pmow.
- **Wio Tracker L2:** a Message banner switch in Settings › Display.

### Fixes

- **Sending no longer stutters** while the contact list is saved: contacts and paths are written a while after a change, never while you are typing.
- **The clock survives a power loss**: it is saved every 30 minutes and restored on the next start.
- **A hashtag channel's favourite tile** showed its name with two `#`.

---

## MeshCore Solo Companion Firmware v2.0-rc2

The second release candidate for 2.0. Settings carry over from rc1; coming from 1.x, read the rc1 notes below first.

> [!NOTE]
> **Wio Tracker L2: install this release by hand.** Settings › Firmware update only offers final releases, never a release candidate.

### What's new

- **A third Wio Tracker L1 E-ink build, for a 4.2" 400 × 300 panel** (`WioTrackerL1Eink42`), with a 9 × 15 font, its own icons, and screens laid out for the room: tiles on the status page, a node list with a detail pane, charts, the sky view and the clock tools.
- **Alerts drop in from the top** on the OLED and E-ink builds, as a banner that slides down and away, instead of a box over the middle of the screen. A new-message alert lasts two seconds; on E-ink it simply appears and goes.
- **A bolt beside the battery when USB power is connected.** Where the board can sense it (the nRF52 boards, the Wio Tracker L2); the screen redraws as the cable goes in or out.
- **Message alert** in Settings › Display (OLED and E-ink): **Normal** is the banner, **Compact** an envelope with the number of new messages beside the battery, blinking for a moment, **Off** no alert at all.
- **The bytes a message has left**, on every screen, counted as it will go out: a channel post less your name, placeholders as they will be filled in, an accented or Cyrillic letter as two. It shows over the last 40 bytes, and nothing past the limit can be typed or sent.
- **The splash grows with the screen**, and the start-up "Loading..." is three dots in the middle of the screen, so it needs no orientation.
- **Wio Tracker L2:**
  - GPS on three tabs: Sky, Signal (a bar per satellite, with a dB-Hz scale) and Details.
  - Charts with a value axis, a grid and a readout under your finger; the big clock in the splash's lettering.
  - The USB-drive offer waits until the screen is unlocked, with a PIN or without.
  - A pull-down quick panel from the status bar, and a faster screen fade.
- **A channel's scope can follow the default.** "Default" is the new start value for a channel, and follows whichever scope the list marks as default; `*` still sends unscoped.
- **Home panels list the way in first:** "All settings", "All messages" and "All tools" head their panels, the shortcuts after.
- **On / Off** are written the same way on every screen, and the GPS switch no longer looks like a battery.

### Fixes

- **Settings were lost on restart on a device that had run Meshtastic.** It leaves a `/prefs` folder behind, which our settings file could neither be read from nor saved over, so no change survived. The folder is now removed on start.
- **Bluetooth switched off stays off** over a reboot or hibernation.
- **A tool opened from the Tools page goes back to Home** on Back, not to the full tools list.
- **A change made in Settings is saved** on the way to a screen opened from it.
- **L2 GPS signal chart** spans its box from the first bar.
- **L2: a direct message waiting for delivery shows a dot per send**, as on the L1, so each automatic resend adds one; it used to stay at "..." until it failed.
- **L2: the radio LED lights only while transmitting**; it was lit all the time and went dark on transmit.
- **L2: the Nodes list and the scan results update** when a node starts or stops sharing its location live, or when its name or signal report arrives later.

---

## MeshCore Solo Companion Firmware v2.0-rc1

A release candidate for 2.0: please report anything that looks wrong before the final release.

> [!WARNING]
> **Your settings start again from the defaults.** 2.0 stores its settings in a new format, so it cannot read the old file. It does keep the node's name and position, its radio settings (frequency, bandwidth, spreading factor, coding rate, TX power), the Bluetooth PIN and the default scope. Your identity, contacts, channels, scope list, waypoints and saved trails stay as they are. You do not need to erase the flash.
>
> **Wio Tracker L2: install this release by hand.** Settings › Firmware update only offers final releases, never a release candidate.

### What's new

- **Wio Tracker L2 is supported**, with a new colour touch interface built for its 320×240 screen:
  - Home: a phone-style home screen with the clock, telemetry, a small map and the apps; you can arrange the apps.
  - Map: an offline map from the microSD card, downloaded on the device over WiFi, with hiking trails, a grid, a scale bar and saved trails.
  - Messages: message history kept on the SD card.
  - GPS: a sky plot of the satellites.
  - Diagnostics: an RF noise tab and history charts.
  - Clock: alarm, timer, stopwatch and a calendar.
  - Also: a screen PIN, screenshots, the SD card as a USB drive, and firmware updates from GitHub over WiFi.
- **Two Wio Tracker L1 E-ink builds:**
  - Landscape, with a larger 8×13 font.
  - Portrait, which uses the tall screen for whole message bubbles, a trail map with a height profile, and the clock, calendar and charts.
- **A refreshed L1 interface:**
  - Home pages slide sideways and gain quick panels and a map page.
  - A single Status page and screen replace the Radio, GPS and Sensors pages and Diagnostics.
  - Settings use one list style throughout, with switches for on/off values.
  - Popups, alerts and bubbles share one soft-cornered frame.
  - The screen only redraws the parts that changed.
- **Pointers to other nodes on every screen size.** Nodes shows an arrow towards each node beside its distance. Node detail shows how many repeaters a message takes to reach that node; the L2 and the E-ink also draw a compass pointing at it.
- **Trails record altitude**, and a trail's height profile shows the climb and the highest and lowest points (Trail › Trail height on the L1; Map tools on the L2). GPX exports carry the altitude.
- **A screen-lock PIN.** You can set a PIN that locks the screen, including at boot; the radio and the app link keep working while it is locked. Contributed by @3urobeat.
- **Quiet hours** mute the device on a schedule and keep the screen dark for new messages. The alarm still rings.
- **Battery curve editor:** set your cell's voltage at each 10 % step, so the battery percentage matches your battery.
- **Tools › Satellites on the L1 OLED:** a sky plot and a signal bar for each satellite.
- **Live location sharing has its own scope and ends by itself.** Each sharing session runs for a set time (1–12 h) and then stops.
- **Unread counts show a "+"** when a full history has dropped older messages, so the count can be higher than shown.

### Fixes

- **Pwr save (RX duty-cycle) is disabled.** With it on, the radio silently missed every packet from a sender whose preamble length differed from ours, for example a repeater still on pre-v1.16 firmware. Reception could fall from several messages a minute to a few a day.
- **Signing from the app failed on the L1.** The device promised the app an 8 KB buffer it could not allocate, so every signing request was refused. It now allocates what memory allows and reports that size.
- **A flood DM's acknowledgement folded into the return path now reaches the screen**, so such a message gets its tick.
- **The radio stays serviced while the e-ink screen refreshes.** Before, a long refresh could make the device miss packets.
- **ESP32 boards stay findable over Bluetooth** after the Bluetooth stack restarts, or after a connection that never paired.
- **On the L1, UI timers survive the millisecond counter wrapping around.** A failed send now keeps the text you typed, and lists stop at their ends.
- **On-screen keyboard letters could be blank** on some screens.
- **The hop/ack marker no longer overlaps the age** on long sender names.
- **The nRF52 builds queue up to 128 messages** for the app while it is disconnected.

---

## MeshCore Solo Companion Firmware v1.28

### What's new

- **The Clock/Lock dashboard gets a separate "Altitude (GPS)" field**, alongside the existing barometric one (now labelled "Altitude (Baro)") — the original single Altitude field only ever read a barometric sensor's telemetry, showing `--` on any board without one even with a perfectly good GPS fix.
- **Received messages now show how many hops they actually took to reach you**, right in the message list — the same tiny digit-icon a sent message already uses for its repeater/echo count, now shown for incoming DMs and channel posts too, using the hop path the mesh already records for them.
- **Scope is now a shared, freely-definable list, not one device-wide text field.** Settings › Radio › Scope manages a small named list (`*`/wildcard always first, plus a movable default) instead of a single free-typed name. Each channel picks exactly one scope of its own — a `Scope: <name>` row in the channel's context menu, matching the phone app's own per-channel region picker — and the channel's history title shows the tag when it's set to anything but `*`. Tools › Repeater's "Extra scopes" now multi-selects from the same list instead of comma-typing region names, capped at the same 4 active relay scopes as before. A channel set to `*` sends unscoped; DMs and the repeater's primary relay slot follow the list's default entry. Upgrading carries an existing single-scope setup over unchanged: the old Scope becomes the default entry and every channel you already had is seeded with it, so nothing changes on the air.
- **GAT562 30S reports and uses its real TX power.** The board's always-on external PA is rated at 30 dBm, but the firmware wrote the request straight to the SX1262 register (max 22), so the reported power never matched the radiated one and couldn't ask for more. TX power now goes through the PA's measured gain curve (up to 30 dBm from the app/CLI), and every setter stores and reports the power actually applied. The other GAT562 boards and every non-PA build are unchanged.
- **Settings › Contacts can now clean out contacts you haven't heard from in a while.** New "Expire" option (Off/7d/30d/90d) plus a "Prune now" action that shows exactly how many contacts would be removed before you confirm. Favourites are always kept regardless of age.

### Fixes

- **Long messages no longer stretch their chat bubble across the whole row**, which hid which side a message came from. A bubble now always leaves a gutter on the side away from its sender — on the left for your own messages, on the right for received ones — and long text wraps a little earlier to fit.
- **The same channel could be added twice from the device.** "+ Add channel" happily saved a second copy of Public (or of any channel you already had), which is the same channel listed twice with split history and unread counts. Adding a channel whose key already exists is now refused ("Already added" / "Channel already exists"); renaming an existing channel still works. Duplicates you already have are left alone.
- **A message sent from the phone app could show "0s" on the device indefinitely.** Its age was measured from the phone's timestamp, so a phone clock ahead of the device's (or on local time) made the age negative and pinned it at 0s until the device's clock caught up. Sent messages now age from the moment the device saw them, and a received message whose timestamp is unknown or ahead of the device clock ages from its receipt time.
- **Upgrading from a firmware older than v1.27** (one that predates several past settings-layout changes) no longer runs a chain of one-time migrations on first boot: the few settings they used to backfill now start at today's plain defaults, the same as a fresh device. Current-version upgrades are unaffected.
- **Heltec V3/V4 with a wired joystick: Enter felt laggy and unreliable.** The Enter contact had no internal pull-up and buffered every click for ~280 ms waiting for a double/triple click that the joystick code ignores, so a quick double-tap was silently dropped. It's now wired like the direction and Back contacts. Boards without a joystick are unaffected.
- **Every altitude reading (baro + GPS, Clock and Lock screen) and the GPS home page's "alt" row now respect Settings › System › Units**, same as every other distance in the UI — none of them checked metric/imperial before. Locator's Radius row had the same gap and is fixed the same way.
- **The Radio home page's noise floor showed "n/a" whenever Pwr save (RX duty-cycle) was on**, on the assumption duty-cycle RX can't sample it. That's stale — the radio already recalibrates it periodically even under duty-cycle, which is why Diagnostics' own reading was already showing something real. Radio home page now matches.
- **"Msg wake" moved from Settings › Sound to Settings › Display** — a more logical home for a display-wake toggle than notifications. Menu order only; the setting itself is unaffected.
- **Remote Bot's channel replies (trigger reply, channel command reply, `!gps` fix result) never showed which repeaters echoed them back**, unlike every other way of posting to a channel. Bot-originated posts now arm the same relay tracking an app or on-device send already gets.
- **Creating a new message channel didn't refresh the channel list until leaving and re-entering the screen.** Contributed by @3urobeat.
- **The DM and channel history lists didn't wrap at their ends like every other list in the UI.** UP at the oldest message now wraps straight to the newest, and DOWN past the newest wraps to the compose row and back to the oldest, closing the loop both ways.
- **Unselected message bubbles had a stray light-filled header strip behind the sender name**, the one place in the UI with a filled patch on an otherwise plain row. Unselected bubbles are now plain (matching every other unselected row); the selected fill is unchanged.
- **A received message could show no time at all — just the sender name and hop count** — whenever its timestamp read slightly ahead of the device's own clock (sender/receiver clock skew, or the receiver's clock not synced yet) or was genuinely unknown. Both cases now show the receipt time instead of going blank.

---

## MeshCore Solo Companion Firmware v1.27

### What's new

- **Long names and labels scroll into view when selected instead of staying stuck behind an ellipsis.** Any selected row that would otherwise truncate — contacts, channels, messages, settings values, and more — now pauses, scrolls to reveal the full text, then swings back to the start and repeats, for as long as it stays selected; unselected rows keep the plain static ellipsis. E-ink gets its own slower cadence to suit the panel.
- **Messages sent from the phone app now show up in the device's own chat history**, not just on the phone — open a DM, room, or channel on the device and a message you just sent from the app is right there, with the same delivery-confirmation markers (pending/delivered for DMs, pending/relayed for channels) a message composed on the device itself gets.
- **The Favourites Dial takes channels and room servers, not just contacts.** Pinning an empty tile now opens the Messages screen's own Direct/Channels/Rooms browse — the same list you already use to open a conversation — instead of a picker built on the dial, and the tile opens the right thing: a DM, a channel history, or a room (running its login handshake first, which the dial used to skip). Channel tiles are marked with a leading `#` and carry their own unread badge. You can also pin straight from the Messages context menus, which every kind now has, and the dial itself gained **Unpin** / **Replace** under Hold Enter on a filled tile.
- **Favourites now behave the same on every list.** A favourite is marked with a ★ on its row and sorted above everything else — in Messages (contacts, rooms, channels) and in Tools › Nodes alike, and the Locator target picker marks them too. New **Settings › Contacts › Favs top** turns the sorting off if you'd rather keep the natural order; it's on by default. On Nodes, the old `Favourite` menu row actually pinned to the dial despite its name — it's now split into a real `Fav: ON/OFF` and a separate `Pin to dial`.
- **Contacts and rooms can be marked as favourites from the device.** `Fav: ON/OFF` joins the contact and room context menus, alongside the one channels already had. It's the same starred flag the phone app shows, so it syncs both ways — and it's what the Settings › Contacts › `DMs`/`Rooms` = `Fav` list filters read, which previously could only be satisfied by starring someone in the app.
- **"Path" / "Relayed by" — see which repeaters actually carried a message.** Hold Enter on a message (list or fullscreen) and, when the data is available, the Options menu gains a new row: **Path (N hops)** on a received message lists the repeaters it actually travelled through, in order; **Relayed by (N)** on your own channel post lists every distinct repeater heard echoing it back into the mesh. Each hop resolves to a contact's name where known, or a short hex tag otherwise.
- **Settings › Sound gains "Msg wake".** Turn it off if you don't want an incoming message to turn the screen back on when it was off and no phone/app is connected. On by default — today's behaviour is unchanged either way.
- **A brand-new (or factory-reset) device now shows every Home page by default**, instead of a curated 5-page carousel (Clock, Tools, Shutdown, Favourites, Map) that made the rest opt-in only. Existing devices' own saved Home Pages selection is untouched.
- **Repeater builds now default to a 6-minute local advert interval** (was 2 minutes) — quieter out of the box for a unit sitting on a desk or freshly deployed. Change it anytime under Settings › Radio.
- **The lock screen now shows a title bar** (status icons and battery, node name deliberately left off so a locked device doesn't announce whose it is) and its clock is left-aligned instead of centred. Contributed by @3urobeat.
- **The Clock page's data fields gain a `Sats` option** — GPS satellite count, or `--` without a fix.

### Fixes

- **Changing a setting and then rebooting or powering off without first backing out of that screen could silently lose the change** — most commonly hit via the low-battery auto-shutdown, which can fire mid-edit regardless of which screen is open. Every settings screen already saved correctly on its own Back/Cancel path, but the actual reboot/power-off code itself never flushed anything on its own. It now does, unconditionally, on every real shutdown/reboot path (including the phone app's and the serial CLI's reboot commands) — a deliberate factory reset is the one reboot that still wipes settings, as intended.
- **A low-battery auto-shutdown (or long-press power-off) could lose recently learned contacts** — new contacts, path updates, favourites — leaving only Public channels behind after the device came back up. Contact writes are deliberately debounced to spare the flash, and under regular mesh traffic that debounce timer can stay pending for the device's whole uptime; the low-battery/power-off path never flushed it before shutting down. Every shutdown, power-off and reboot path (device menu, phone app, serial CLI) now flushes it first, the same as the settings fix above.
- **A device with its own working clock (a board with a real RTC, or the browser demo) could have its time dragged backwards on boot** by a contact's older saved timestamp, instead of that timestamp only ever being used as a floor when the clock had no better source. Fixed so an already-correct clock is never rolled back.
- **Diagnostics › Live always showed "N/A" for Heap free / Stack free on ESP32 boards** (Heltec V3/V4 and others) — those stats only had an implementation for nRF52. Now reported correctly on ESP32 too.
- **Hovering a "Path" / "Relayed by" repeater name too long to fit could look stuck — a letter or two in, then crawling, before snapping back to the start.** Its marquee shared the same single animation slot as the row underneath it (by design, only one thing animates at a time) but both could end up drawing "selected" in the same frame, each resetting the other's state every redraw. The popup's own faster redraw request was also being silently discarded by its callers, capping the actual redraw rate far below what the animation needed. Both fixed.

- **Remote Bot's channel auto-replies showed up in the device's own history as if someone else had sent them, labelled with the device's own name.** The reply was stored with the device's node name as the sender prefix instead of the `"Me: "` convention the history view uses to tell an outgoing post apart from an incoming one, so the bubble rendered left-anchored like an incoming message. Now framed the same way an on-device or app-originated channel post is.
- **A room server could end up pinned to the Favourites Dial and then never be removed.** The pin picker's "recent conversations" tier didn't filter by contact type, and room posts share the DM history, so a room could appear there; opening it from the dial then skipped the login handshake, and Unpin only existed in the chat contact list, which rooms never appear in. Rooms are now pinned deliberately (and open correctly), and any tile can be unpinned from the dial itself.
- **Bluetooth connect/disconnect/reconnect cycles (e.g. a phone drifting in and out of range) could make the device nearly unresponsive for a few seconds at a time**, including briefly after turning BLE off. A failed BLE notify was retried on a fixed short interval, repeatedly hitting a blocking wait deep in the BLE stack while the link stayed marginal. Failed sends now back off exponentially (capped at 2s) instead of hammering the same blocking call.
- **Enter on a `Notif:` / `Melody:` / `Fav:` / `Sort:` row in a context menu now changes the value instead of closing the menu.** Those rows show a value you step through with LEFT/RIGHT, but Enter treated them as ordinary menu picks and dismissed the popup, so changing two of them meant reopening the menu in between. Enter now advances the value and the menu stays open — only Back closes it — across the Messages contact/room/channel menus, Tools › Nodes, and the Ringtone editor, matching what Trail › Settings already did. The Nodes `Fav` row was the worst of it: LEFT/RIGHT did nothing there at all, so the only way to toggle a favourite was an Enter that closed the menu on every flip.
- **Settings rows Auto-off, Low battery, GPS pwr and Battery ignored Enter**, even though their options wrap around exactly like the melody, keyboard and clock rows next to them, where Enter has always stepped to the next value. They now accept Enter too. Rows that ramp between fixed ends instead of wrapping — Brightness, Volume, TX Pwr, Timezone, SF/BW/CR — stay LEFT/RIGHT-only, since there is nothing to wrap to.
- **The Settings › Contacts filter rows read `DM`, `all` and `fav` in three different casings** from each other and from the rest of the screen. Now `DMs`, `All` and `Fav`.
- **The four navigate views behaved differently from each other.** They all draw the same screen — distance, bearing to target, your heading — but only two (Nodes › Navigate and Trail › Track back) showed the closing-speed/**ETA** line, and each left the view on a different key. All four now show the ETA line, and **Back** is the only way out of any of them.
- **A location shared in a message could be navigated to and saved as a waypoint, but not set as the Locator target** — the one row that Nodes and Waypoints both offer for a coordinate. **Set as target** now joins Navigate and Save waypoint in the message Options menu.
- **Tools › Nodes refused to make a Locator target out of a node whose full public key it didn't have**, even with a perfectly good position on screen — e.g. someone sharing their location on a channel without being a contact. **Set as target** is now offered whenever the node has a position: with an identity it follows them as they move, without one it pins the place they were last seen.
- **Tools › Locator's target picker listed the people pinned to the Favourites Dial as its top tier**, which stopped making sense once pinning and favouriting became separate things — pinning puts something on a home page, and has nothing to say about who you'd geofence. The picker now leads with your **favourites** instead (still offered before they have a known position, so you can arm ahead of time); everyone else with a resolvable position follows, as before.
- **Hold Enter no longer doubles as a second Back key.** On several screens (Tools, Locator, Live Share, Repeater, Remote Bot, Auto-Advert, GPIO, Compass, Dashboard config, the Messages navigate view) and inside any open popup, Hold Enter quietly meant "go back" instead of opening a context menu like everywhere else. It now only opens a menu, or does nothing where there is none — Back is the single way back. The keyboard's Space / OK-Done / `{}` cells got the same fix: Hold Enter there no longer closes the keyboard like Cancel.
- **Deleting a channel, deleting a saved radio preset, Trail's "Reset trail", and Diagnostics' "Reset counters" all fired immediately on a single Enter, with no way back.** Deleting a contact already asks first and defaults to Cancel; these four didn't, and Reset trail was the worst of them — it wipes the entire recorded GPS trail with no undo short of a prior manual Save, more destructive than the GPS-off prompt already sitting one menu over in the same screen. All four now confirm the same way contact-delete does.
- **Tools › Repeater hid its Network mode, profile and every flood filter until the Repeater switch itself was turned ON**, so setting one up meant enabling it first, configuring blind, and only then seeing what you'd set — every other on/off tool (Bot, Live Share, Locator) already leaves its settings visible and editable while off. Repeater now does too.
- **Tools › Admin's Reboot fired a remote node's reboot immediately on a single Enter, with no way back**, unlike Start OTA right next to it on the same tab, which already asks first — an unattended repeater you can't physically power-cycle deserves at least as much caution as a DFU update it will resume normal operation from either way. Reboot now confirms the same way.
- **The one alert after a successful advert or message send didn't match the rest of the app's toasts.** `"Advert sent!"` / `"Advert failed.."` and `"Sent!"` were the only alerts anywhere with trailing punctuation; every other confirmation (`"Preset saved"`, `"Contact added"`, `"Target set"`, …) is bare. Also, unpinning something from the Favourites Dial reported which slot it came out of on some screens but not others — pinning always said so, unpinning only did from the Messages screens. Both now match the rest.

---

## MeshCore Solo Companion Firmware v1.26

### What's new

- **On-device community scope, and repeater-side scope filtering.** Settings › Radio gets a **Scope** field — type a region/community name (e.g. `pl`) and every device typing the same name derives the same shared tag, no key exchange needed; it's what your own DM/channel sends carry, previously only settable from a connected app. Tools › Repeater gains **Scope only** (only relay flood traffic matching your own scope, or one of the new **Extra scopes** below — a no-op until a scope is actually set, so it can't silently blackhole all forwarding) and **Extra scopes** (comma-separated additional regions to relay for, without changing what scope this device's own messages send under).
- **Optional magnetic "flip cover" screen lock**, for anyone who wants to wire a Hall-effect or reed sensor to a free GPIO — no board ships one built in. Set `PIN_HALL_SENSOR` as a build flag on your own env and closing the cover locks and blanks the screen instantly, opening it unlocks and wakes it — no combo, independent of Auto-lock. See [Screen Lock](docs/solo/lock.md#magnetic-cover).
- **Experimental: solo build for ProMicro (nRF52840)**, with CardKB support sharing the board's primary I2C bus (no free pins for a second one on this board). Contributed by @tchellow — thanks!
- **New [Build Flags](docs/solo/developer/build-flags.md) reference** — every optional `-D` flag a solo build understands (GPIO, CardKB/joystick, Hall-sensor cover lock, buzzer/vibration, GPS switch, display/battery tuning) in one place.
- **Tools › Admin gains a "Start OTA" action** for a repeater/room server you're logged into — sends the same `start ota` CLI command the Custom-command row already reached, now with its own menu row and a confirm ("Start" defaulting to "Cancel" first) since it puts the remote into BLE DFU mode for the duration of the update.

### Fixes

- **Paging through the fullscreen message view now reads like a book** — **RIGHT** moves forward to the newer message, **LEFT** back to the older one, and the `<` / `>` markers along the bottom edge follow suit. It was the other way round before.
- **Hardware CAD and RSSI interference-threshold detection were silently hardcoded off on companion_radio**, regardless of any setting. CAD now auto-enables whenever RX power-save (duty-cycle) is active — the noise floor isn't kept fresh during duty-cycle sleep, so a fresh hardware channel scan before TX is needed instead of the RSSI-threshold check.
- **A long message could split a multi-byte UTF-8 character in half when truncated to fit the send frame** (e.g. a Polish/accented character landing right at the cut-off), delivering a mangled trailing byte to the app. Truncation now stops at the last complete character.
- **Deleting the default "Public" channel didn't stick — it came back on every reboot.** A deleted channel is correctly left out of the saved channel file (to avoid rewriting it every save), but the Public channel was unconditionally re-added at every boot *before* the saved list was loaded, so its absence from the file never got a chance to matter. Now only seeded on a genuinely fresh device (no channel file yet) — once you've saved any channel state at all, your own list is authoritative.
- **Tools › Nodes could show a handful of blank "Unknown" entries** — always the first ones in the list, regardless of any auto-add setting. The list read from the wrong starting offset into the contact table, landing on internally-reserved bookkeeping slots instead of your real contacts; with 8 or fewer saved contacts, every row shown could end up blank, and any device with more had that same number of real contacts silently missing off the end of the list. Fixed.
- **The keyboard's multi-line text preview could show the cursor stranded on an empty line below whatever you'd just typed**, rather than right after it — most noticeable composing a short message, since it showed up as soon as the preview area had room for more lines than your text needed. The cursor now always renders on the line where the text actually ends.
- **`resetContacts()` only cleared the first few reserved bookkeeping slots, not the whole contact table**, despite its own comment describing the opposite. Only reachable today via private-key import (which reloads contacts to invalidate cached shared secrets) and left over stale entries if the reload produced fewer contacts than were already in memory. Fixed regardless, to match the stated intent.
- **The splash screen showed "1.17" instead of the actual upstream base, "1.17.1"** — the version string was never bumped when v1.17.1 was merged in (see v1.25's "Updated upstream base" note below). Now matches what's actually shipping.

---

## MeshCore Solo Companion Firmware v1.25

### What's new

- **Experimental: M5Stack Cardputer ADV and LilyGO T-Echo Lite + KeyShield board support** — built-in keyboard, no CardKB or joystick needed. Full companion/solo/repeater/room-server env range.
- **Experimental: solo builds for Heltec V3 and V4** — full on-device UI, driven by CardKB or a wired joystick.
- **Screenshot support added to the Heltec V3/V4 solo builds.**
- **GPS duty-cycling** (Settings › System › "GPS pwr") — sleeps GPS between fixes to save power. Stays on automatically when Trail (including waypoint navigate/average/track-back), Live share, Locator, Compass/Nearby, navigating a shared location, or `!gps fix` need it.
- **RX power-save (Settings › Radio › Pwr save) now recovers on its own** if the hardware duty-cycle sequencer gets stuck.
- **Updated upstream base to companion-v1.17.1** — hardware Channel Activity Detection, MCU temperature telemetry, LR2021 standby fix, scoped-reply routing fix, RX boosted-gain restored correctly after an AGC reset, T-Echo Lite/Card and Heltec T096/T1 pin fixes, T-Beam Supreme S3 display fix, and misc upstream fixes.

### Fixes

- **Interference detection (`int.thresh`) stopped updating noise floor while RX power-save was on** — now refreshes periodically.
- **Clock's "Messages" field showed nothing on a locked screen** — now shows the unread count.
- **Unified "OFF"/"ON" casing across all screens.**

---

## MeshCore Solo Companion Firmware v1.24

### What's new

- **Auto-Reply Bot is renamed to Remote Bot.** It's grown beyond auto-replies into remote device control (Actions, below), so the Tools screen entry and docs now say "Remote Bot" — same screen, same settings, nothing to reconfigure.
- **Remote Bot gains Actions: `!buzz`, `!gps`, `!advert`.** A new **Actions** toggle (per target — Direct/Channel/Room, nested under each target's existing **Commands** toggle) enables three commands that change the device's own behaviour instead of just reporting on it: `!buzz [seconds]` sounds the buzzer as a find-me signal (default 5s, capped at 30s, sounds even if the buzzer is muted), `!gps on`/`!gps off` toggles GPS, and `!advert` sends an immediate advert (0 hop). Off by default; combines with the existing query commands in one message the same way (`!batt !gps on` → `4.10V | GPS: on`).
- **`!gps fix [seconds]` — single-shot GPS location, no need to leave GPS running.** Turns GPS on (if it wasn't already), waits for a stabilised fix (HDOP ≤ 2.0 — falls back to ≥8 satellites on GPS hardware that doesn't report HDOP — then averages for 10s), sends the position, and restores GPS to whatever state it was in before — up to a 90s timeout by default (override with an optional argument, clamped to 15-300s, for a poor sky view where 90s isn't always enough), after which it reports a partial fix (if it got at least some samples) or failure. Replies in two parts: an immediate "acquiring fix..." ack, then the actual position as a follow-up message once ready. Only one fix request can be in flight at a time (a second one gets "fix already pending"); same Actions toggle as `!buzz`/`!gps`/`!advert`.
- **Bot Trigger fields accept multiple phrases.** Pack several trigger words into one Trigger field, comma-separated (`hi,hello there,yo`) — matching any one of them fires the reply, same as before for a single phrase.
- **Remote Bot Actions gain `!gpio1`..`!gpio4`** (Wio Tracker L1 only — 4 otherwise-unused pins). Each pin is independently set to Off/Input/Output (GPIO1/GPIO2 also offer Analog) from a new **Tools › GPIO** screen; `!gpio1 on`/`!gpio1 off` drives an Output pin remotely, a bare `!gpio1` reports the current mode and reading (including a millivolt value in Analog mode). Gated by the same per-target Actions toggle as `!buzz`/`!gps`/`!advert`.
- **GAT562 30S solo builds now use the same OLED font as the Wio Tracker L1.** The misc-fixed 6x9 font (full Latin, Greek and Cyrillic) had only ever reached the SH1106 and e-ink drivers, so on this board every keyboard alphabet beyond ASCII, and every accented contact name, was still being transliterated (`Łódź` → `Lodz`) or drawn as a filled block. Solo builds only — the font costs ~14 KB of flash and the repeater/companion builds have no keyboard to type those alphabets on; they keep the built-in font and are byte-for-byte unchanged.

 _Work in progress territory_

- **Optional CardKB support (Wio Tracker L1, Grove I2C) — full keyboard-only navigation.** Plug an M5Stack CardKB into the Grove connector and it's auto-detected at boot — no setting to flip. Typing goes straight into the message/name field instead of navigating the on-screen keyboard grid, always as plain Latin text regardless of the Settings › Keyboard language/type — arrows and Esc work as expected everywhere else too (including inside the placeholder and accent popups). Enter acts like the physical centre button (advances the on-screen grid selection) rather than submitting, so **Fn+Enter** sends the message/confirms the field from anywhere, and **Fn+`<letter>`** opens that letter's accent popup directly (no arrow-hunting needed — handy for Polish/Czech/etc. diacritics — and works no matter what language/keyboard type is configured, since CardKB always types Latin either way). **Tab** is the Hold-Enter equivalent everywhere, including message reply/navigate and the Bot/Admin/Repeater menus — same single shortcut whether or not the on-screen keyboard is showing.
- **Settings › Keyboard gets an "Ext. KB" row** (boards that support CardKB, above). Switching it to **Compact** hides the on-screen letter grid, special-row icons, and status line entirely — a CardKB typist never looks at any of it, and none of it (script/page, T9-vs-ABC, caps) is actually actionable from CardKB anyway — replacing them with just a reminder of the Tab/Fn+letter shortcuts; the accent and placeholder popups still show normally. With the grid hidden, arrows and Tab take on more useful direct meanings instead of driving an invisible grid selection: **arrows** move the text cursor immediately (no more entering cursor mode first), **plain Enter** submits the message/field (same as Fn+Enter — there's no grid cell to commit), and **plain Tab** opens the placeholder picker directly. Compact is designed to need no joystick/physical button at all, and reclaims the freed space for extra message-preview lines. Off (**Full**) by default.

### Fixes (mostly from the CardKB implementation)

- **DM/room replies sometimes didn't show who they were addressed to, and room messages could wrap incorrectly.** The reply-prefix (`@[nick] `) was being stripped at the wrong point for room posts and DMs feeding the fullscreen message view, so a DM reply's "To:" header could go missing while a room reply showed the raw `@[nick] ` marker as literal message text; a related mismatch meant the history list's scrollbar/box-height sizing pass wrapped room messages with their sender name still attached, disagreeing with the actual rendered text.
- **Remote Bot Actions (`!buzz`/`!gps`/`!advert`/`!gpio1`..`!gpio4`) ran immediately on every matching message, before quiet hours/cooldown/per-contact throttle were checked** — those gates only suppressed the reply text, not the actual buzz/GPS toggle/advert/pin write, so e.g. `!buzz` still audibly buzzed during configured quiet hours, and repeating a command wasn't rate-limited at all. Actions now only run once those checks have passed.
- **A channel's or DM/room's unread badge could claim messages the history no longer held** — e.g. showing "7 unread" on a conversation that opens to an empty list, and opening it only knocked the count down by one instead of clearing it. Every unread badge is now capped at what its message ring actually still holds; a channel's counter only decrements on eviction when the dropped message was itself unread (previously it decremented regardless, undercounting newer unread messages), and a DM sender's badge now self-heals (and frees up for a new sender) once their messages have left the shared 32-slot DM ring.
- **CardKB's Fn+`<letter>` accent-popup shortcut could open the accent popup while the device was locked**, unlike every other key on the keyboard (all of which are correctly discarded while locked) — it went straight to the keyboard widget instead of through the normal locked-input gate. Now respects the lock like everything else. Since a locked device now correctly ignores CardKB entirely, **Fn+Esc** (single press) is added as CardKB's own lock/unlock gesture — otherwise a CardKB-only setup had no way to unlock at all.
- **Triple-click could still toggle the buzzer while the screen was locked**, on boards that don't have a joystick (the single-user-button and analog-button variants) — the joystick variant already correctly suppressed it. Now consistent everywhere.
- **Shift didn't capitalise ł, ń, ź, ż (or ĺ, ľ, ň, ž)** — a case-pairing rule for the wider Latin Extended-A block missed a parity flip around three unpaired codepoints, so e.g. typing "Łódź" with Shift held produced "łódź" instead. Fixed for the whole block.
- **A long press on the physical button neither woke a sleeping display nor kept it awake**, and — while unlocked with the display off — could deliver its action to a screen you couldn't see, so the context menu was found already open at the next wake instead of the press simply waking the device. Long-press now goes through the same wake/keep-awake handling every other key already gets.
- **Typing on CardKB right after cycling a T9 letter, then tapping that same T9 cell again quickly, could overwrite an unrelated character.** None of CardKB's direct actions — typing, moving the cursor with the arrows, or opening the placeholder picker with Tab — were invalidating the pending T9 cycle the way every on-screen keypress already does, so the next tap "continued" the cycle against a moved cursor.
- **The keyboard's text preview could split a Cyrillic, Greek or accented character in half at the end of a line**, drawing garbage on both sides of the break, and fitted only half as much text per line as it had room for. Line breaks in the preview were counted in bytes rather than characters — every other part of the keyboard already counted characters.
- **Caps-lock and one-shot Shift looked identical on the keyboard's ⇧ key**, so there was no way to tell whether the next letter alone or every following letter would be capitalised. Caps-lock is now marked with an underline on the key.
- **E-ink: the screen faded as you used it** — text drawn a few updates earlier went grey while whatever had just changed stayed crisp, and only a full refresh brought it back (until the next few updates ate it again). A partial update is differential: the panel drives only the pixels that differ from the previous frame and leaves the rest to hold their own charge, which this panel doesn't do well. Every update now drives the whole image, at the cost of a few milliseconds of SPI — the refresh itself takes exactly as long as before, so nothing got slower. Cutting power mid-image also leaves much less residue on the panel now. **Full rfsh** is still there for clearing ghosts and can stay off.
- **A message containing a line break drew two words on top of each other.** Newlines the sender typed were treated as ordinary characters — measured as a blank 6px cell, then handed to the display, which moved back to the left edge one row down mid-line and drew the rest of it over the following line. Line breaks now end the line properly (blank lines included) in the fullscreen message view and the history list, and fold into a space in the one-line message previews.

---

## MeshCore Solo Companion Firmware v1.23.1

### Fixes

- **Tools › Admin login could get stuck on "Logging in..." forever** if the remote node never sent back a reply — most commonly after its admin/room password was changed, since the on-device UI auto-retries the old saved password with no timeout to fall back on. It now gives up after the same estimated-timeout window the rest of Admin's commands use, forgets the stale saved password, and returns you to the picker to try again with the new one.
- **Changing a remote's admin password from Tools › Admin › System didn't update this device's own saved copy** — the very next login attempt to that node retried the password you'd just replaced, hitting the "stuck on Logging in…" case above. The confirmation the remote echoes back is now saved as the new on-device password to match.
- **A slow-to-arrive Admin login reply, after you'd already given up on it (Cancel or the new timeout above), could get delivered to whatever screen you'd since moved to and silently overwrite your saved password for that node with unrelated data.** Giving up on a login now also stops tracking it mesh-side, so a late reply is simply dropped instead of misrouted.
- **Opening Admin on a second, password-less node while an earlier room/repeater login elsewhere was still in flight could wrongly show you as logged in as admin on the new node** — a reply meant for the earlier login was accepted as this node's own since both merely looked like "a login is pending," without checking it actually named this node. Now checked.

---

## MeshCore Solo Companion Firmware v1.23

### What's new

- **Nodes is now the single node hub.** "Nearby Nodes" is renamed **Nodes** and gains on-device contact management — no phone app needed: **Hold Enter** on a row opens **Add contact** (for a scanned-but-unknown node), **Favourite/Unfavourite** (pins to the first free Favourites Dial slot, shown as a star in the list), and **Delete contact** (confirm first, defaults to Cancel). The filter strip (**LEFT/RIGHT**) is now a visible, wraparound tab carousel instead of a hidden mode. The old read-only **Recent adverts** home page is retired — its passively-heard nodes now simply show up in the Nodes list (All filter) — so there's one list instead of two.
- **On-device channel management.** Messages › Channels gets a **"+ Add channel"** row and per-channel **Edit**/**Delete** — no phone app required. Adding a channel now starts with a **type picker**, matching the phone app: **Public** (re-adds the well-known default channel, no typing needed), **Hashtag** (type just a topic name, e.g. `test` — the channel name and secret are both derived from it, same convention as the app's `#topic` channels), or **Private** (manual Name + Secret, typing either a passphrase hashed to the channel secret, or the exact 32-hex-character key from a channel QR code).
- **Tools › Admin — administer a remote repeater/room from the device.** Log into a node you have admin rights on (same self-healing saved-password handshake as room logins) and browse its settings in category tabs — **System** (name, owner info), **Radio** (Frequency/Bandwidth/Spreading factor/Coding rate/TX power), **Routing** (Repeat/Advert interval/Flood advert interval/Max hops), **Actions** (reboot, send advert, sync clock, …) — plus a free-text **Custom command…** escape hatch (with **{}**-key command-name completion) for anything not covered. Radio and Routing fields use a type-appropriate editor instead of raw text — a digit-cursor for Frequency (the same widget Settings' own Radio screen uses locally), discrete-set stepping for Bandwidth/Spreading factor/Coding rate, plain number steppers for the rest, and an ON/OFF toggle for Repeat — adjusting a value costs no mesh traffic until you actually confirm it with **Enter** (**Cancel** sends nothing). Reachable either from **Tools › Admin** (opens the same Nodes list to pick a target) or directly via a repeater/room's own **Hold Enter › Admin** action.
- **Auto-Reply Bot gains a third target: room servers**, alongside DM and Channel, with its own trigger/reply/commands — the screen is redesigned as a circular tab carousel (**Direct/Channel/Room/Other**, **LEFT/RIGHT** to switch, **UP/DOWN** within a tab) instead of one long list. Each target's **Enable** and **Commands** toggle is now fully independent (they used to secretly share the DM tab's setting for Channel/Room too). New `{name}`/`{hops}` reply placeholders, a DM allow-list (all chat contacts or favourites only), and a dedicated stepper for Quiet Hours.
- **Keyboard: accent popup, selectable main script, better editing.** Holding **Enter** on a Latin letter with accented variants (`a c d e i l n o r s t u y z`) now opens a one-row popup of that letter's accents — e.g. holding `a` offers `á à â ã ä å ą` — covering every European Latin-diacritic letter (Polish, Czech, Slovak, German, French, Spanish, Portuguese, Nordic, …) from one popup instead of a separate page per language. **Settings › Keyboard** splits **Alphabet** into **Main** and **Additional**: Main picks which script (Latin/Cyrillic/Greek) the keyboard opens on by default, Additional picks the second one reached via the **#@/abc** cycle key — so a Cyrillic or Greek typist can make their own script the default instead of always landing on Latin first. Shift is now **one-shot** by default (capitalises just the next letter; **Hold Enter** on Shift toggles the old sticky caps-lock back on), **Hold Enter** on Backspace clears the whole field, and **UP** from the top letter row enters a cursor-positioning mode (**LEFT/RIGHT** move; **UP/DOWN** jump to start/end, then continue on to the special row / letter grid if pressed again once already there) so you can edit or insert anywhere in what you've typed, not just at the end.
- **Messages get a messenger-style history.** History bubbles are now sized to their content and anchored **right** (outgoing) / **left** (incoming); the list runs **newest at the bottom**, growing upward as you scroll into the past; the **[+ send]** compose button moved to the right edge to match.
- **Clock Tools: alarm repeat.** The Alarm screen gains a **Repeat** row (Off/Daily/Weekdays/Weekends) — Hour/Minute merge into one **Time** row edited with an HH:MM digit cursor, and **Repeat**/**Armed** now respond to **LEFT/RIGHT** like every other Settings field instead of Enter-only.
- **Diagnostics becomes a tab carousel** (Live/System/Font): **System** adds firmware version + build date, device model and the active radio parameters; **Font** is a rendering test card with one sample line per script the on-device font covers, so coverage can be eyeballed directly.
- **One unified display font.** OLED and e-ink now both draw a single misc-fixed 6×9 font (full Latin/Greek/Cyrillic coverage) generated by a new BDF-to-GFX converter (`tools/bdf2gfx.py`), retiring the old Default/Lemon switch and the keyboard's per-render font-swap workaround.
- **Discoverable context menus.** Every screen with a **Hold Enter** action menu now shows a small **≡** glyph in its header, which highlights while the menu is open — so the shortcut no longer has to be guessed.
- **Status bar and list polish** — background-mode icons (Bluetooth/GPS fix/alarm/mute/auto-advert/trail/live-share/repeater/battery) now drop by priority once space runs out, instead of crushing the node name down to a couple of characters; unread counts everywhere are drawn as a filled pill badge; DM/Channel history headers match every other screen's header style; the default home-page carousel is trimmed to Clock/Tools/Shutdown/Favourites/Map (Recent/Radio/BT/Advert/GPS/Sensors are still available, just opt-in under Settings › Home Pages — existing users' saved layouts are unaffected).
- **On-device room Logout** — Messages' room context menu gains a **Logout** entry (mirrors the app's own logout) alongside the existing **Login…**, forgetting the saved password so the next open prompts for one again.

### Fixes

- **Admin's typed Radio/Routing fields could get stuck on an unreachable value** — a field fetched from a node whose real value sat outside this screen's declared range (e.g. set by a different firmware/build) rejected every further adjustment in both directions. Fetched values are now clamped into range on entry.
- **Admin: the CLI's `"> "` reply-decoration prefix leaked into the pre-filled keyboard** when editing Name/Owner info (and the old single Radio-string field) — stripped once, consistently, before either the typed editors or the keyboard consume a reply.
- **Admin: Cancel / a failed login always dropped you onto the "pick a node" list**, even if you'd opened Admin directly from a node's own Hold Enter action while just browsing Nodes — it now returns to wherever you actually came from.
- **A message arriving while you'd scrolled up to an older one could silently swap in a different message at the same on-screen position** — history entries are numbered newest-first, so an insert used to shift every older message's index without updating your selection. The selection now shifts with it, so you keep looking at the same message.
- **One-shot Shift + T9 multi-tap didn't capitalise the letter you actually landed on** — Shift was consumed after the first tap of a cell, so cycling to the 2nd/3rd/etc. candidate always came out lowercase regardless of Shift. It now capitalises whichever candidate you settle on.
- **Deleting a channel could leave stale notification/favourite state behind** for whatever channel later got added into that freed slot — channel delete now also clears the per-channel notification override/mute and favourite flag, matching the existing cleanup for the bot/live-share/melody fields.
- **A hex channel secret of all zeros silently self-deleted the channel you'd just saved** — that value is reserved internally as the empty-slot marker. Now rejected up front ("Invalid secret") instead of failing invisibly after the save.
- **A room's logged-in status could be misreported after 8+ distinct rooms were logged into in one session** — the tracking ring's lookup didn't account for wraparound (only its insert/remove paths did), which the new on-device Logout now depends on for showing the right menu item.
- **Bot screen's tab order** now reliably starts on **Channel** even after the later room-target tabs were added (double-checked against the earlier "starts on Channel" fix, which the tab reshuffle could otherwise have silently undone).
- Reverted **corner-anchored context-menu popups** back to centred — looked bad on some screens; the header's **≡** discoverability hint stays.
- **Unread pill badge digits weren't centred** — the classic built-in OLED font always pads a measured string by one trailing column regardless of the glyph, throwing off centring math that assumed symmetric padding.
- **Status bar battery icon** stood 2px taller than its neighbours and its charge nub could drift off-centre at certain box heights — now sized and centred consistently with the rest of the row.
- Removed the now-inert **Settings › Display › Font** toggle, a leftover from the font unification above with no remaining effect.

### Under the hood

- **Shared `TabBar.h`** extracted from Nodes/Bot's independently duplicated tab-carousel rendering (Admin and Diagnostics are now the 3rd/4th consumers) — also fixes a tab that didn't quite fit vanishing outright instead of ellipsizing.
- **`MyMesh::setChannelLocal()`** factors out the setChannel/saveChannels/onChannelRemoved sequence previously duplicated across the BLE app's two `CMD_SET_CHANNEL` branches, now shared with the new on-device channel editor.
- **One canonical Admin entry point** — `UITask::openAdminFor()` / `AdminScreen::startFor()` — reached identically whether Admin is opened from Nodes' Hold-Enter action or the target picker.
- **`KeyboardWidget` reworked to UTF-8 codepoints** throughout (insert, backspace, T9 in-place cycling), so a multi-byte alt-alphabet character can never be split.
- **`NodePrefs` schema grew twice this cycle** — `alarm_repeat_mask`/`keyboard_alt_alphabet`, then the bot room-target/per-target-independence fields — each verified via a standalone host compile and `sizeof`/`offsetof` check, with the schema sentinel bumped both times; existing users' prefs upgrade in place with safe defaults.

---

## MeshCore Solo Companion Firmware v1.22

### What's new

- **T9 on-screen keyboard** — a new keyboard option under **Settings › Keyboard**. Alongside the existing alphabetical **ABC** grid, pick **T9** for phone-keypad-style entry: each key is labelled with its digit and a letter group (e.g. `2abc`), and repeated **Enter** presses cycle through the letters and then the digit. (The alphabetical grid was previously mislabelled *QWERTY* in Settings — it's always been a-b-c order and is now correctly named **ABC**.)
- **Auto-save GPS trail on shutdown** — a new **Tools › Trail › Settings › Auto-save** toggle (default off). With it on, the live trail is written to flash automatically at power-off, so a **low-battery auto-shutdown** no longer loses the whole route. It only writes when the trail actually has points, so an empty trail can't overwrite a previously saved one. Saves to the same `/trail` file as the manual **Trail › Save**.
- **Clock Tools from the Tools menu** — the Alarm / Timer / Stopwatch screen (reachable by pressing **Enter** on the Clock home page) now also has its own entry under **Tools › System**, so it's discoverable without first finding it on the clock face.
- **Map & Shutdown pages are reorderable** — the **Map** home page shipped with no entry under **Settings › Home Pages**, so it was always shown and couldn't be moved. It's now a first-class page there: **toggle its visibility** and **reorder it** like any other (visible by default; existing users keep it on). Reordering also now covers the **Shutdown** page, which was previously pinned to the end of the carousel.

### Fixes

- **Battery reads high and jittery on Wio Tracker L1** — a power-saving change had switched the battery-voltage divider on for only ~10 ms before each reading, too short for the high-impedance divider node to settle, so a full LiPo could report 4.6–5.0 V. The divider is now held on continuously again (a negligible ~2 µA on the 2×1 MΩ divider), giving stable, accurate readings. The CPU-sleep and LED energy savings from the same optimisation pass are untouched.
- **Home page visibility no longer resets on update** — the prefs schema-migration that turned the **Favourites** page on ran on *every* firmware update (any schema-version bump), so a page you'd deliberately hidden kept coming back after each release. It's now gated to the single upgrade that introduced Favourites, so your hidden pages stay hidden.
- **A batch of solo-mode fixes** from a UI audit:
  - a **locked device didn't show the alarm** — it woke the display, then immediately re-blanked, so a ringing alarm played to a dark screen. The lock screen now draws the alert and holds the wake for the whole ring.
  - **background-mode status icons vanished when Bluetooth was off** — the auto-advert / live-share / trail / repeater indicators were nested inside the "BT on" check and are now always shown while their mode is active.
  - a **long alert message** ("GPS on, tracking started") spilled past its box on a narrow screen — it now wraps to up to three lines and the box grows to fit.
  - a **contact name pushed from the phone app** wasn't guaranteed to be NUL-terminated.
  - the **timer / alarm could mis-fire** for a deadline landing past the ~49-day `millis()` rollover.
  - toggling a **channel's favourite from its context menu** could retarget the menu onto a different channel once the list re-sorted.
- **A repeater could appear twice** on the discovery scan and in the app — a discover response often arrives more than once (the direct copy plus a re-flooded copy carry different packet hashes, so the mesh's duplicate filter passes both), and each copy was listed. Duplicate copies of the same response are now dropped for a few seconds after the first.
- **Favourites self-heal** — a pinned favourite whose contact no longer exists (e.g. after clearing contacts) now reverts to an empty **+** tile instead of showing **(gone)**, and the stale pin is cleared from prefs.
- **Radio preset names no longer seed `{loc}`/`{time}` placeholders** — those only make sense in a message; the preset-name keyboard (Settings › Radio and Tools › Repeater "+ Save current…") now opens empty. The message-slot editor still keeps them. The room-login **password** keyboard drops them too.
- **Room chat opens automatically after a successful login** — logging in to a room server (first-time or a remembered password) used to drop you back on the room list, needing a second **Enter** to actually open the chat. The chat now opens on its own once the login succeeds, as long as you're still on that room in the picker.

### Under the hood

- **OLED draws less** — the SH1106 driver now skips pushing a frame over I²C when it's byte-identical to the last one, cutting redundant traffic and a little power on the static screens (clock, home) that don't change between updates.

---

## MeshCore Solo Companion Firmware v1.21

### What's new

- **Live Location Sharing** — broadcast your position over the mesh as `[LOC]` messages, **movement-gated**, to a channel or a single contact. Others who share theirs show up as pins on the map with live **distance/bearing in Nearby Nodes**, and a **status-bar indicator** appears while your own share is active. `[LOC]` is parsed in DMs, channel messages **and room messages**; DM shares name the sender.
- **Locator** (geofence) — arm a geofence around a **target** — a saved waypoint *or* a person (their live `[LOC]` or last-known position) — and get an alert when you **arrive/leave** or they get **near/far**, with an optional **homing beeper** that ticks faster the closer you get (and overrides a muted buzzer). Arm it from **Tools › Locator** or straight from **Nearby Nodes** / **Waypoints**; pick the target from a list (favourites first, then any contact), and clear it via a **"None"** entry. The active target is drawn as a **flag** on the map.
- **One active target across Locator / Navigate / Map** — a single **"Set as target"** action everywhere, backed by a shared resolver that prefers a live `[LOC]` share over the last-advertised GPS, so the three features always agree on where you're headed.
- **Follow live contacts** — **Navigate** to a contact who is live-sharing and the view **follows them as they move**, adding an **ETA** line. **Quick-share** your own position straight from the Map.
- **Map & status-bar upgrades** — the home mini-map gains a **north marker** and a **scale tick**; the status line shows the tracked-node count and, with a fix, an **arrow + distance to the nearest tracked contact** (e.g. `Track:3 →120m`); a **GPS fix icon** sits in the top status bar (boxed once a fix is valid, plain while searching), shown only on GPS boards while **GPS** is enabled in Settings.
- **Trail auto-pause** — recording **freezes on stops** (banking elapsed time and breaking the map line across the idle gap) and **resumes on movement** without ending the session; the home-screen blink keeps going while paused.
- **Collapsible Tools** — tools are grouped into fold-in-place **Location / Comms / System** sections, the same model as Settings (Tools always opens folded to the section list), and the home carousel now uses **page-indicator icons** instead of dots.
- **Clock tools — alarm, timer, stopwatch** — press **Enter** on the Clock page for three time utilities: a **one-shot wake alarm** (set hour/minute with the digit editor; a **bell** marks it on the clock face and the status bar while armed), a **countdown timer** (full **HH:MM:SS**, single-digit cursor), and a **stopwatch**. The alarm and timer **ring with a melody — overriding mute** — and are silenced by **any key**. They keep running with the display off or locked, and the alarm is scheduled as an **absolute instant** so it survives the clock re-syncs the mesh / app / GPS / CLI can trigger at any time (it can't wake the device from a full Shutdown, where the CPU is off).
- **Waypoint coordinate editor** — add a waypoint by scroll-editing its latitude/longitude digit by digit.
- **On-device room login with saved passwords** — log in to a room server straight from the device (no phone app): pick the room and the password prompt appears automatically (a blank password works for open rooms), or re-login any time via the room's **context-menu "Login…"**. The password is **remembered across reboots**, so a room you've used before logs back in without retyping; a failed login (e.g. the server's password changed) forgets the stale password so the next attempt prompts again. Room passwords entered via the **phone app** are saved on the device too, so it can post to that room standalone after a reboot. Saved passwords are written with the same atomic, crash-safe persistence as contacts and channels.

### Fixes

- **Critical — low-heap hang and contact loss on RAM-tight builds.** With `MAX_CONTACTS=350` and `OFFLINE_QUEUE_SIZE=256` the device ran with very little free heap; an allocation in the input/menu path could then fail and **hang the UI** (notably when entering Diagnostics), and a crash or reset mid-save could **wipe all contacts**. Fixed by two independent changes:
  - **Right-sized message-history rings** — the on-device scrollback rings were halved (96→48 channel, 64→32 DM), recovering **~14 KB of free heap** (measured 3 → 17 KB). History is RAM-only, so the only cost is shorter on-device scrollback.
  - **Atomic persistence** — contacts, channels and prefs are now written to a temp file and **atomically renamed** into place; an interrupted save (crash, reset, full flash) leaves the previous good file intact instead of truncating it.
- **USB host stall** — `Serial.write()` is bounded so a stalled USB host can no longer hang the device indefinitely.
- **Nearby Nodes** — live `[LOC]` senders now respect the type filter and sort by their shared position; the distance-sorted list refreshes so live shares bubble to the top.
- **Map** — live contacts are labelled before waypoints, so a person's name shows rather than a nearby waypoint's.
- **GPS status icon** is hidden when GPS is turned off in Settings, instead of sitting there empty.
- **Trail — start with GPS off** now prompts **"GPS is off — Enable GPS & start"** instead of silently starting a session that shows "Waiting for GPS fix" forever and records nothing.
- Null-guarded the Locator target picker and clamped the loc-share channel index on load.
- **e-ink button responsiveness** — joystick and Back presses are no longer dropped during a slow panel refresh. The directional buttons were never initialised for interrupt edge-capture (only the user button was), so they silently stayed on the polling path; now every button is initialised, and a burst of taps captured while the panel is refreshing replays as **discrete navigation steps** instead of collapsing into a single ignored multi-click. Edge capture and the live-pin self-heal are both debounced, so **contact bounce can't surface one press as a double-tap** (e.g. start+stop on the stopwatch).

### Under the hood

- **Streaming trail simplification** — GPS points are simplified as they're recorded via a fixed-corridor (Reumann–Witkam) pass: straight runs collapse to their two endpoints while curves stay bounded to within the **Min dist** tolerance of the real track, so the 512-point buffer covers a far longer route than a flat point budget would suggest. The buffer is kept at 512 points to bound the static RAM footprint on nRF52.
- A UITask-decoupled active-target resolver (`resolvePersonPos` / `activeTargetPos`) replaces the duplicated target-resolution logic that lived separately in the Locator, Navigate and Map entry points.
- `-Os` size optimisation on the e-ink and GAT562 30S solo envs to keep them within the flash budget.
- **Input edge-capture + key queue** — on e-ink, button edges are latched by a GPIO interrupt during the blocking `endFrame()` refresh and replayed once the loop runs again; `loop()` then drains the whole burst into a small key FIFO and applies every key before a **single** redraw. Rapid navigation neither gets lost nor costs one slow refresh per step. (Buttons fall back to polling automatically if no GPIOTE channel is free.)
- **Ringtone player on a hardware timer** — note advance moved off the `loop()` poll onto an nRF52 TIMER1 compare interrupt, so a blocking e-ink refresh can no longer stretch or skip a note; alarm/timer melodies stay on tempo regardless of render cadence.

> **Upgrade note:** if a previous version lost your contacts after a hang, you'll need to re-add them once — the atomic-save protection applies from this release onward.
