# Hardware

## What each board supports

Generated from each board's `solo/<board>/board.toml`, which CI checks
against the build ([adding a board](./developer/new-board.md)).

<!-- boardspec:table begin (tools/boardspec/boardspec.py table --write) -->
| Board | Display | Input | Sound | Vibration | LED | GPS | Sensors | Battery | Storage |
| --- | :-: | :-: | :-: | :-: | :-: | :-: | :-: | :-: | :-: |
| FireBeetle 2 ESP32-C6 + Sharp LCD (breadboard) | ✓ | ✓ | — | — | ✓¹ | — | ✓ | ✓¹ | part¹ |
| GAT562 30S Mesh Kit | ✓¹ | ✓¹ | ✓¹ | — | ✗ | part¹ | ✓¹ | ✓¹ | — |
| GAT562 Mesh Tracker Pro | ✓¹ | ✓¹ | — | — | ✗ | ✓¹ | ✓¹ | ✓¹ | — |
| GAT562 Mesh Watch13 | ✓¹ | ✓¹ | — | ✓¹ | — | — | — | ✓¹ | ✓¹ |
| Heltec Mesh Node T1 | ✓ | ✓¹ | ✓¹ | — | ✓¹ | ✓¹ | ✗ | ✓¹ | ✓¹ |
| Heltec V3 | ✓¹ | ✓¹ | — | — | ✓¹ | part¹ | ✓¹ | ✓¹ | ✓¹ |
| Heltec V4 | ✓ | ✓¹ | — | — | ✓¹ | ✓¹ | ✓¹ | ✓¹ | ✓¹ |
| LilyGO T-Echo | ✓¹ | part¹ | — | — | ✗ | ✓¹ | ✓¹ | ✓¹ | ✓¹ |
| LilyGO T-Echo Lite + KeyShield | ✓¹ | ✓¹ | ✗ | ✗ | part¹ | ✓¹ | ✗ | ✓¹ | ✗ |
| M5Stack Cardputer ADV | ✓¹ | ✓¹ | part¹ | — | ✗ | ✓¹ | part¹ | ✓¹ | part¹ |
| MeshPager X2 | ✓¹ | ✓¹ | part¹ | — | — | ✓¹ | ✓¹ | ✓¹ | ✓¹ |
| MuziWorks Base + Super IO | ✓¹ | ✓¹ | ✓¹ | — | ✓¹ | ✓¹ | ✓¹ | ✓¹ | ✓¹ |
| ProMicro (DIY) | ✓¹ | ✓¹ | — | — | ✗ | ✓¹ | ✓¹ | ✓¹ | ✓¹ |
| Sharp devboard (ESP32, ESP-NOW) | ✓ | ✓ | — | — | — | ✗ | — | — | ✓¹ |
| Simpson | ✓¹ | ✓¹ | ✓¹ | ✓¹ | ✗ | ✓¹ | — | ✓¹ | ✓¹ |
| Wio Tracker L1 (OLED) | ✓ | ✓ | ✓ | — | ✗ | ✓ | ✓ | ✓ | ✓ |
| Wio Tracker L1 1W | ✓¹ | ✓¹ | ✓¹ | — | ✗ | ✓¹ | ✓¹ | ✓¹ | ✓¹ |
| Wio Tracker L1 (e-ink) | ✓¹ | ✓ | ✓¹ | — | ✗ | ✓¹ | ✓¹ | ✓¹ | ✓ |
| Wio Tracker L2 | ✓ | ✓ | ✓ | — | ✗ | ✓ | ✗ | ✓ | ✓ |

✓ supported, part: some of it, ✗ on the board but not supported (yet), — not on the board; ¹ not tested on the hardware. Each board's details: `solo/<board>/board.toml`.
<!-- boardspec:table end -->

### Features only some boards have

Generated the same way. The other pages say "some boards" and link here.

<!-- boardspec:features begin (tools/boardspec/boardspec.py table --write) -->
| Board | Keep messages | Planned routes | Status › Sky | Language packs |
| --- | :-: | :-: | :-: | :-: |
| FireBeetle 2 ESP32-C6 + Sharp LCD (breadboard) | ✓ | ✓ | — | — |
| GAT562 30S Mesh Kit | — | — | — | — |
| GAT562 Mesh Tracker Pro | — | — | ✓ | — |
| GAT562 Mesh Watch13 | ✓ | ✓ | — | ✓ |
| Heltec Mesh Node T1 | ✓ | ✓ | ✓ | — |
| Heltec V3 | ✓ | ✓ | ✓² | ✓ |
| Heltec V4 | ✓ | ✓ | ✓ | ✓ |
| LilyGO T-Echo | ✓ | ✓ | ✓ | ✓ |
| LilyGO T-Echo Lite + KeyShield | — | — | ✓ | — |
| M5Stack Cardputer ADV | ✓ | ✓ | ✓ | ✓ |
| MeshPager X2 | on the SD card | ✓ | GPS app | ✓ |
| MuziWorks Base + Super IO | ✓ | ✓ | ✓ | ✓ |
| ProMicro (DIY) | — | — | ✓ | — |
| Sharp devboard (ESP32, ESP-NOW) | ✓ | ✓ | — | ✓ |
| Simpson | — | — | ✓ | — |
| Wio Tracker L1 (OLED) | ✓ | ✓ | ✓ | ✓ |
| Wio Tracker L1 1W | ✓ | ✓ | ✓ | ✓ |
| Wio Tracker L1 (e-ink) | ✓ | ✓ | ✓ | ✓ |
| Wio Tracker L2 | on the SD card | ✓ | GPS app | ✓ |

✓² not in every build of the board: the Heltec V3's joystick build has no GPS (its pins are the joystick's).
<!-- boardspec:features end -->

## Wio Tracker L1 1W

The L1 with a power amplifier. **Flash only the 1W file on it.** The other L1
files are for another board: different pins, and the power they set the radio to
can destroy the 1W module.

- **TX power** is what the antenna gets: 9 to 20 dBm, 20 by default. Seeed's
  [module datasheet](https://files.seeedstudio.com/products/100013283/src/Wio-SX1262-1W%20Wireless%20Module%20Datasheet.pdf)
  allows more, but a setting too high damages the module, so Solo stays at the
  limit MeshCore uses until more is tried on real boards.
- **Never transmit without the antenna**: that too can damage the module.
- The module is made for 902 to 928 MHz. Its power at 868 MHz isn't specified.
- There is no **Tools › GPIO**: the L1's GPIO pins belong to the radio here.
- The Grove connector's 5 V supply is off. A keyboard or sensor there hasn't been
  tried yet.

## External keyboard and joystick

Two optional add-ons, detected at boot; a build with them enabled works the
same with nothing plugged in.

| Device | CardKB | Wired joystick |
| ------ | :----: | :------------: |
| Wio Tracker L1 (OLED / e-ink / 1W) | Grove connector | built in |
| GAT562 30S Mesh Kit | — | built in |
| GAT562 Mesh Tracker Pro | — | built in |
| Heltec V3 / V4 | soldered (below) | soldered (below) |
| MuziWorks Base + Super IO | — | built in (and a Back button) |
| Heltec Mesh Node T1 | — ([one button](./one-button.md) and the function key) | — |
| ProMicro | on the main I2C bus (or [one button](./one-button.md) on P1.00) | — |
| LilyGO T-Echo | — ([one button](./one-button.md) and the touch key) | — |
| Cardputer ADV, T-Echo Lite + KeyShield, Simpson | built-in keyboard instead | — |

### CardKB

An M5Stack CardKB types straight into any text field, in Latin, Cyrillic or
Greek ([below](#cyrillic-and-greek-on-latin-keys)).

| Key | Does |
| --- | ---- |
| Arrows, Enter, Esc | Same as the joystick, Enter and Back |
| Backspace | Deletes before the cursor |
| **Fn+Enter** | Submits the field |
| **Fn+letter** | A letter of your language, e.g. in Polish Fn+A ą, Z ż, Z again ź ([below](#letters-of-your-language)); without one picked, the accents for that letter (Fn+A → á à ä…). In Cyrillic and Greek another letter |
| **Fn+Space** | The other script |
| **Fn+Up** | The letter before the cursor to a capital, and back |
| **Tab** | Hold Enter (options menus) |
| **Fn+Esc** | Locks / unlocks the screen |

Settings › Keyboard › **Ext. KB**: **Full** keeps the on-screen grid, so the
CardKB and the joystick can be mixed; **Compact** hides it, the arrows move the
text cursor (left / right a character, up / down a word) and Enter submits. Compact needs no joystick at all.

#### Letters of your language

Settings › Keyboard › **Fn letters** picks what Fn types on Latin keys:

- **Auto**: the letters of the interface's language; with English the accents.
- **Accents**: every accent of the letter, to pick with the arrows and Enter.
- A language: Polski, Čeština, Slovenčina, Deutsch, Français, Español,
  Português, Italiano, Svenska/Suomi, Dansk/Norsk, Magyar, Română, Suomi,
  Eesti, Lietuvių, Latviešu, Hrvatski (Slovene and Bosnian too), Türkçe,
  Íslenska. Fn with the same key again gives the key's next letter (Polish
  Fn+Z twice: ź). Fn with any other key opens its accents.
- **Off**.

Finnish and Estonian letters that come doubled have a key each: ä A, ö O, ü U,
Finnish å W, Estonian õ Y. **Fn+Up** makes the last letter a capital.

#### Cyrillic and Greek on Latin keys

The CardKB and the Cardputer ADV type the script the keyboard is on: a text
field starts with Settings › Keyboard › **Main**, and **Fn+Space** goes to
**Additional** and back. For Cyrillic with Latin at hand, set Main to Cyrillic
and Additional to Latin. In the Compact layout the script is shown under the
text.

Settings › Keyboard › **Cyrillic** picks what the Latin keys type:

- **Russian**: ЙЦУКЕН, as on a PC (Q й, W ц, E у…).
- **Ukrainian**: the same with і on S and є, ї in their places.
- **Phonetic**: by sound (A а, B б, D д…), for reading off the Latin keys.

The CardKB has fewer keys than a PC keyboard, so some letters are typed with
**Fn**:

| Layout | Fn and |
| ------ | ------ |
| Russian | P х, L ж, K э, `,` б, `.` ю, T ё, M ъ |
| Ukrainian | P х, L ж, K є, `,` б, `.` ю, S ї, U ґ |
| Phonetic | C ч, S ш, W щ, U ю, E э, O ё, X ъ |
| Greek (a Greek PC layout) | a vowel: its accented letters |

The same key with Fn again gives the next letter that belongs there (Russian
Fn+B: і, then ї), so every layout has the Russian, Ukrainian and Belarusian
letters; those of Serbian and Macedonian, Kazakh, Kyrgyz, Tatar, Mongolian and
Tajik are there too (Russian and Ukrainian layouts: Fn+J ө ђ, X ћ ҷ җ, H һ ҳ, Z ѕ; the
rest on the letter they come from: К қ, Н ң, Г ғ, У ү ұ, А ә). A capital of a letter typed with Fn: **Fn+Up** after it. Commas,
periods and the signs on the CardKB's Sym key stay as printed.

On the Cardputer ADV, which has a PC's keys, the Russian and Ukrainian letters
are where a PC has them: `;` ж, `'` э, `[` х, `]` ъ, `,` б, `.` ю, `` ` `` ё, with
Shift their capitals. A period is then on `/` and a comma on Shift+`/`;
Shift with 2, 4, 6, 7, 9, 0 gives `"` `;` `:` `?` `(` `)`.

### Wired joystick

Four direction contacts and a press contact (Enter), each shorted to ground
when pressed; the firmware enables the pull-ups, so no resistors are needed.
The board's own button becomes Back. Settings › Display › **Joystick
rotation** turns the directions for a stick mounted sideways.

### Wiring on the Heltec V3 / V4

Neither board has a joystick or a keyboard connector, so both are soldered to
free pins. V3 and V4 use the same pins (confirmed on a V4).

| Function | GPIO |
| -------- | :--: |
| CardKB SDA / SCL | 3 / 4 (second I2C bus, not the display's) |
| Joystick up / down / left / right | 23 / 6 / 47 / 48 |
| Joystick press (Enter) | 33 |
| Back | 0 (the PRG button, nothing to wire) |

The pins are set in [`solo/heltec_v3/platformio.ini`](../../solo/heltec_v3/platformio.ini)
and [`solo/heltec_v4/platformio.ini`](../../solo/heltec_v4/platformio.ini).
For a CardKB-only build, comment out the joystick block there and use
Ext. KB = Compact.

The V3 joystick build has no GPS: the V3's GPS pins (47 / 48) are the
joystick's left and right. A GPS on the V3 needs the button build
(`Heltec_v3_button_companion_solo_dual`); the V4's GPS has pins of its own.

### Built-in keyboards

The Cardputer ADV types straight into a text field, with no on-screen grid
(like the [CardKB](#cardkb)'s Compact layout, always). Its arrows are printed
on `;` `.` `,` `/`:

| Key | Does |
| --- | ---- |
| `;` `.` `,` `/` | Up, down, left, right outside a text field; with **Fn** everywhere (in a text field they move the cursor: a character left / right, a word back / on) |
| `` ` `` (Esc), Backspace | Back outside a text field; **Fn+`** everywhere |
| Enter | Enter; in a text field sends it |
| **Alt+letter** | A letter of your language, as AltGr on a PC: in Polish Alt+A ą, C ć, E ę, L ł, N ń, O ó, S ś, Z ż, X ź; in German Alt+A ä, O ö, U ü, S ß. Alt again on the same key gives its next letter (Polish Alt+Z twice: ź); with Shift the capital. **Settings › Keyboard › Alt letters** picks the language: Auto (the UI's; with English every accent, as Fn+letter's), Off, or one of Polski, Čeština, Slovenčina, Deutsch, Français, Español, Português, Italiano, Svenska/Suomi, Dansk/Norsk, Magyar, Română, Suomi, Eesti, Lietuvių, Latviešu, Hrvatski, Türkçe, Íslenska |
| **Fn+letter** | Accents for that letter (Fn+A → á à ä…) |
| **Fn+Space** | The other script: [Cyrillic and Greek](#cyrillic-and-greek-on-latin-keys) |
| **Tab** | Hold Enter (options menus); in a text field the placeholders |
| **Fn+Backspace** | Locks / unlocks the screen |

In a text field `;` `.` `,` `/` `` ` `` type themselves and Backspace
deletes.

The Cardputer ADV plays its sounds (melodies, alerts, the alarm) through
its speaker; a plugged-in headphone jack turns the speaker off.

The T-Echo Lite has a T9 keypad on its KeyShield add-on (without it the
board has no usable input); its keymap is in its driver under `variants/`.

## E-ink

The e-ink Wio Tracker L1 comes in six builds, one per screen and
orientation, since every screen is laid out for one shape:

- **Landscape** (250 × 122) writes in a larger 8 × 13 font, with larger icons.
- **Portrait** (250 × 122) keeps the 6 × 9 font and fits more lines.
- **4-colour 2.13"** (250 × 122, black / white / yellow / red, Good Display
  GDEY0213F51, in place of the black-and-white 2.13" on the same wiring),
  *experimental*: the landscape layout, plus Status › Colors, a test card of
  the four inks. Every refresh is a full one and takes about 20 seconds, so
  the screen catches up with a short delay, and there are no screenshots.
- **Wide-temperature 2.13"** (250 × 122, black and white, Good Display
  GDEM0213B74WT, -25 to 50 °C, in place of the usual 2.13" on the same
  wiring), *experimental, not yet tried in the cold*: the landscape layout.
  Every refresh is a full one of about 2 seconds, longer in the cold, so
  several quick key presses are shown at once and the clock follows within a
  minute or so.
- **4.2"** (400 × 300, Good Display GDEY042T81, on the same wiring in place of
  the 2.13") writes in a 9 × 15 font with its own icon set, and uses the
  room for tiles on the status page, a node list with a detail pane, charts,
  the sky view and the clock tools.
- **4.26"** (800 × 480, Good Display GDEQ0426T82, on the board's 24-pin e-ink
  connector) writes in the 4.2"'s 9 × 15 font at twice the size and lays its
  screens out the same way. 250 contacts and 32 queued messages, since the
  panel's image takes 48 KB of memory.

| Landscape | Portrait | |
| :---: | :---: | :---: |
| ![A channel in landscape](./img/eink-channel.png) | ![Clock and calendar in portrait](./img/eink-clock.png) | ![The sky view in portrait](./img/eink-sky.png) |

| 4.2" |
| :---: |
| ![The status page on the 4.2"](./img/eink42-status.png) |

The e-ink screens show more than the OLED, the portrait one most:

- a month calendar (portrait) under the clock and on the lock screen, the
  alarms' days marked;
- whole message bubbles;
- charts of the last 8 hours on the Status screen;
- a compass rose and the path's hops on a contact's details, and direction
  arrows in the node list;
- under a saved trail (portrait), its map and elevation profile.

Powering off leaves **Powered off** on the screen, and it stays there even if
you then use the power switch. The switch alone cuts the board with no warning,
so the screen goes grey or dark soon after: power off first to keep it clean.

Settings › Display has a few settings of its own:

- **Rotation** turns the screen upside down; the joystick turns with it. On
  the T-Echo, whose screen is square, it turns in quarters: 0°, 90°, 180°, 270°.
- **Joystick** rotation, for a joystick mounted another way.
- **Full rfsh**: how many partial updates between full ones, against
  ghosting (10 by default).
- **Panel sleep**: On puts the panel to sleep a second after its last
  refresh: no voltage held on it, so nothing burns in and the battery lasts
  longer. Off by default, as some 2.13" panels (marked 0213BN-B74 V4) go grey
  within seconds without that voltage; if yours stays crisp, turn it on.
- **Text size** and **Icon size** (4.26" only): the text and the status
  bar's icons, larger or smaller.

The panel refreshes only when what it shows changes. Times are shown to the
minute (no seconds counting up), and clock seconds are hidden by default.

## GAT562 30S T9

The GAT562 30S with the 12-key pad has a build of its own,
`solo-<version>-GAT562-30S-T9.uf2`. In a text field press a key again for its
next letter; with the menus in Polish the Polish letters are there too. The
joystick moves the cursor, OK held sends. **DEL** deletes, and is Back outside a
text; held for 2 seconds it is always Back. To make room for Polish, this build
has no screenshots and doesn't read the BME680 and VL53L0X sensors.

## GAT562 Mesh Tracker Pro

- **Buttons**: the five-way joystick moves and selects; the key marked
  **SOS** is Back (it doesn't send an SOS: that's Tools › SOS).
- **GPS**: an L76K, its power switched by the firmware, so GPS off in
  Settings cuts it.
- **No buzzer** and no QSPI flash, so the build has no sounds and no
  Keep messages.

The board's schematic is in the maker's
[GAT562-family](https://github.com/gat-iot/GAT562-family) repository; the
build is `solo-<version>-GAT562-Mesh-Tracker-Pro.uf2`.

## MuziWorks Base + Super IO

*Experimental, not yet tried on the hardware by us.* Two builds: `Uno`
(SX1262) and `Duo` (LR1121).

- **Screen**: the Super IO's 128 × 128 OLED. The extra height goes to longer
  quick panels (more rows on each Home page) and whole message bubbles.
- **Buttons**: the five-way joystick, as on the Wio Tracker L1; its centre
  is Enter, the separate key is Back. Five quick clicks don't turn it off
  here (the stock firmware's habit): Power off on the Shutdown page does, and
  the joystick's centre wakes it.
- **Compass**: the Super IO's magnetometer gives a heading standing still
  ([Navigation](./navigation.md)); calibrate it once first.
- **GPS** and the **buzzer** are on switched power: GPS off in Settings and
  Power off cut them.

## Heltec Mesh Node T1

*Experimental.* The 0.96" 160 × 80 LCD in the 6 × 9 font (26 × 8
characters); Settings › Display › Text size doubles it. Its user button
runs the whole interface ([One button](./one-button.md)); the function key
beside it is Back. The build is
`solo-<version>-Heltec-t1.uf2`.

## Simpson

A DIY board by [sim1988son](https://github.com/sim1988son), an extended
FakeTec: a ProMicro nRF52840 with a RA-01S (SX1262) radio, an ATGM336H GPS,
a 1.3" SH1106 OLED, a 4×4 keypad on a PCF8574 I2C expander (address 0x20),
a buzzer and a vibration motor. The GPS, the buzzer and the motor are each
switched by a MOSFET.

[![Simpson schematic](./hardware/simpson-schematic.png)](./hardware/simpson-schematic.pdf)

The schematic as a PDF: [simpson-schematic.pdf](./hardware/simpson-schematic.pdf).
The build is `solo-<version>-Simpson.uf2`; pins are in
[`variants/simpson`](../../variants/simpson).

### The keypad

**Fn** steps through four modes, shown in the corner of a text field and as
an alert: **Ctl** (navigation), **abc**, **ABC** and **123**. Bluetooth, GPS
and the brightness keys do the same in every mode.

Ctl:

| | | | |
| :-: | :-: | :-: | :-: |
| Back | Up | — | Bluetooth page |
| Left | Enter | Right | Brightness + |
| Symbols | Down | — | Brightness − |
| Messages | — | **Fn** | Status page |

abc / ABC (T9: pressing a key again cycles its letters) and 123:

| | | | |
| :-: | :-: | :-: | :-: |
| `.,?!` / 1 | ABC / 2 | DEF / 3 | Bluetooth page |
| GHI / 4 | JKL / 5 | MNO / 6 | Brightness + |
| PQRS / 7 | TUV / 8 | WXYZ / 9 | Brightness − |
| Backspace | Space / 0 | **Fn** | Status page |

Symbols opens the keyboard's symbols page while a text field is open.

## Wio Tracker L2

- **Buttons**: the top one turns the screen off and on; the side one goes
  home, and held and let go mutes the sound. Side + top takes a screenshot
  (a BMP in `screenshots/` on the SD card); the [configurator](./configurator.md) takes one
  too.
  Holding the side button in the first seconds after power-on starts the CLI
  rescue on USB serial.
- **SD card**: holds the message history, maps, GPX trails and live map tiles.
  Settings › Storage shows what takes the space, how many messages each
  conversation keeps, and deletes the history.
- **USB drive**: plugged into a computer, the device asks whether to keep the
  SD card or lend it to the computer. Charging and the USB connection (the
  configurator, the app) work either way. While lent, the device can't use
  the card; eject it on the computer and the device restarts. With a screen
  PIN set, it doesn't ask until the screen is unlocked. Settings › Storage ›
  **Ask when plugged in** turns the question off; **Lend to a computer** there
  lends the card at any time.
- **WiFi**: used only for map downloads, live tiles, updates, the
  [coverage map](./coverage-map.md)'s uploads and setting the clock after a
  start, and off the rest of the time. While it's connected the clock is set from the internet
  (the router's time server first). Settings › WiFi saves several networks and joins the
  strongest; the WiFi switch in Settings forbids it entirely.

## MeshPager X2

Experimental. No touch panel; seven buttons:

- **Arrows, OK (left), back (right, the printed arrow)**: the arrows move what
  is lit, Left and Right change a value or the tab, and the line at the bottom
  says what each key does here. **Up** from the first row pulls down the
  same panel on every screen: the switches (Bluetooth, WiFi, GPS and the rest;
  OK held on one opens its settings) with the brightness under them, and then,
  by the screen's name, its own options. **OK** held goes straight to the options. Back held goes home.
  A key underlined in that line does more when held, and fills while it is.
  On the home screen's clock page, Down goes to the clock and OK opens it.
- **Side button**: a short press turns the screen off and locks. To unlock,
  hold OK. **Held for 3 seconds it calls SOS**, see
  [SOS](./tools.md#on-the-meshpager-x2), once you have picked who gets it. Held **together with back** it brings
  Power off, Restart and SOS, and switches off after 5 seconds. Back held and
  the side button pressed: a screenshot.
  The screen gone off by itself locks too, unless Settings › Display ›
  **Lock screen** is off.
- **Writing**: a QWERTY grid the arrows move over. OK writes the letter, OK
  held shows its accents, back deletes, back held closes the keyboard.
  The line over the keys says what OK and back do on the key chosen, and
  the words offered take its place. A key that does more when held fills while OK
  is held on it.
  Settings › Keyboard › **Type** has the other kind, **Two presses**: a group
  of letters, then a letter in it.
- **Receiver**: FM radio, Spectrum, Scanner, Weather balloons, Air traffic and SDR over USB, see [Tools](./tools.md#fm-radio-spectrum-scanner-weather-balloons-and-air-traffic), and the [2.4 GHz](./tools.md#24-ghz) band.

## Build flags

Extra hardware (a buzzer, a vibration motor, a Hall sensor for a magnetic
cover, GPIO, an external PA) is enabled with build flags in your own
`solo/<board>/platformio.ini`; see [Build flags](./developer/build-flags.md).
