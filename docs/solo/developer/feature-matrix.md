# Feature matrix

[Go back](../README.md)

What each kind of screen gets. Solo has two UIs: **ui-new** (buttons, every
board but the L2 and the X2) and **ui-lvgl** (color, touch or keys: the Wio
Tracker L2, the MeshPager X2). Within ui-new,
some content depends on the screen's size and kind, the rest on the hardware
(build flags).

Keep this up to date: a change that adds a feature to only one UI, or only
to some screens, adds or corrects its row here in the same commit.

### Screen groups

| Column | Boards | Logical size, font | Notes |
| --- | --- | --- | --- |
| **Small** | Wio Tracker L1 (OLED) and L1 1W, Heltec V3/V4, GAT562 30S, Mesh Tracker Pro and Watch13, ProMicro, Simpson, Cardputer ADV (TFT), T-Echo Lite (e-ink), Heltec T1 (LCD) | 128 × 64, 6 × 9 | The T-Echo Lite is e-ink, so it also gets what's marked *e-ink*; the T1 is 160 × 80 (26 × 8), still short of the height tests below |
| **Tall OLED** | MuziWorks Base + Super IO (`Muzi_Base_*_superIO_solo_dual`) | 128 × 128, 6 × 9 | Small's column, but `expandHistory()` holds (whole bubbles) and the quick panels have more rows (`quickFit()`) |
| **E-ink L** | Wio Tracker L1 e-ink, landscape; the 4-colour 2.13" (`WioTrackerL1Eink213c_solo_dual`) and the wide-temperature one (`WioTrackerL1Eink213wt_solo_dual`) | 250 × 122, 8 × 13 | Larger icons; the 4-colour one adds Status › Colors (`EINK_COLORS=4`) |
| **E-ink P** | Wio Tracker L1 e-ink, portrait | 122 × 250, 6 × 9 | |
| **E-ink S** | LilyGO T-Echo (`LilyGo_T-Echo_companion_solo_dual`) | 200 × 200, 8 × 13 | Square, laid out as landscape: 25 × 15; gets what E-ink L gets |
| **E-ink 4.2"** | Wio Tracker L1 with the 4.2" 400 × 300 panel (`WioTrackerL1Eink42_solo_dual`) | 400 × 300, 9 × 15 | Its own icon set |
| **E-ink 4.26"** | Wio Tracker L1 with the 4.26" 800 × 480 panel (`WioTrackerL1Eink426_solo_dual`) | 400 × 240 at 2x, 9 × 15 | Text and icon size settings; "wide" like the 4.2", 16 lines |
| **L2** | Wio Tracker L2; MeshPager X2 (experimental) | 320 × 240, ui-lvgl | The X2 has no touch panel: the same screens laid out for arrow keys, OK and Return (`UI_KEYS` without `UI_TOUCH`): a row lit whole, values and tabs changed with Left and Right, a line saying what each key does (a mark on the key: held, it does more), one panel pulled down by Up on every screen (the quick panel's switches and the brightness, then what a title bar holds elsewhere; a held OK starts on the options), a wheel under OK on the map, letters on a QWERTY grid or in two presses; the side button locks and switches off (`UI_POWER_BUTTON`). FM radio, Spectrum, Scanner, Weather balloons and Air traffic under one Receiver app (`HAS_SDR`). The altitude follows its barometer, put right by the GPS (`HAS_BAROMETER`). Lists and the map glide to where the keys take them; on both, frames are sent behind the line the panel shows, so they don't tear (`UI_FLUSH_SCAN`) |

What decides it in ui-new (look for these when adding a screen):

| Test | Where it's true |
| --- | --- |
| `Features::IS_EINK`, `display.isEink()` | E-ink L, E-ink P, E-ink S, E-ink 4.2", E-ink 4.26", T-Echo Lite |
| `expandHistory()`: 9 or more lines | Tall OLED, E-ink L, E-ink P, E-ink S, E-ink 4.2", E-ink 4.26" |
| `quickFit()`: quick-panel rows the height holds | 3 on Small, 8 on Tall OLED; more rows add Settings switches and recent tools |
| `height() >= 18 * lineHeight` | E-ink P, E-ink 4.2" |
| `width() >= 40 * charWidth` ("wide") | E-ink 4.2", E-ink 4.26" |
| `isLandscape()` | Small, Tall OLED, E-ink L, E-ink S, E-ink 4.2", E-ink 4.26" |

The tables below have no E-ink 4.26" column: it gets what the E-ink 4.2"
column says, except what hangs on the height test above (the keyboard's
taller keys).

Cells: **yes**, **—** (not there), a short note where it differs, or the
build flag it needs.

### Messages

| Feature | Small | E-ink L | E-ink P | E-ink 4.2" | L2 |
| --- | --- | --- | --- | --- | --- |
| Channels, direct, rooms | yes | yes | yes | yes | one screen: sections on the L2, tabs on the X2 |
| Opens on the first unread, "New" line | yes | yes | yes | yes | yes |
| Unread kept across a restart | with Keep messages (`HIST_FLASH`) | same | same | same | with an SD card |
| Bubbles | 2-line boxes | whole text | whole text | whole text | whole text |
| History kept | 48 ch / 32 DM in memory; up to 2500 on flash (`HIST_FLASH`) on [some boards](../hardware.md#features-only-some-boards-have) | same | same | same | 256 / 128 in memory, all on SD (`HIST_ARCHIVE`) |
| One conversation deleted (messages, contact or channel, both) | yes | yes | yes | yes | yes |
| Path of a message | Path list | same | same | same | path diagram on the card |
| Quick messages, placeholders | yes | yes | yes | yes | yes |
| Bytes left while typing | yes | yes | yes | yes | yes |
| Words offered while typing (`ui-core/WordSuggest.h`) | not yet | not yet | not yet | not yet | yes |
| Keyboard | letter grid or T9 | same | same, taller keys | same, taller keys | phone-style touch |
| Cursor mode | yes | yes | yes | yes | — (touch places the cursor) |
| Accents | Hold Enter on the letter | same | same | same | hold the key |
| Sound for one conversation, Until read | yes | yes | yes | yes | yes, Alerts |
| Message alert setting (banner / corner / off) | yes, no blink on e-ink | yes, no blink | yes, no blink | yes, no blink | banner on / off, tap to open |

### Contacts and home

| Feature | Small | E-ink L | E-ink P | E-ink 4.2" | L2 |
| --- | --- | --- | --- | --- | --- |
| Home | pages, Left / Right | same | same | same | swiped pages, apps six to a page |
| Favourites | 6 slots, 3 columns | 3 columns | 2 columns | 3 columns | favourite chats page |
| Quick panel | per-page quick rows, as many as the height holds | same | same | same | pull-down panel |
| Nearby nodes | list | list, direction arrows | list, direction arrows | list + detail pane | Nodes app |
| Order of the nodes (distance, last heard, name, hops) | Nodes › options, the first 32 | same | same | same | choice over the list, all of them |
| Map of nodes | yes (Nodes › Map) | yes | yes | yes | yes, on the tile map |
| Contact details | yes | + compass rose, path hops | + compass rose, path hops | + compass rose, path hops | card with actions |
| Asking a node for its status (battery, uptime, sensors, position) | Nodes › options | same | same | same | Node card |
| Finding a node or contact by a part of its name | Nodes, contact list › options | same | same | same | Magnifier on Nodes and New message |
| Contact expiry / removal | yes | yes | yes | yes | yes |
| Remote admin | yes | yes | yes | yes | yes |
| A repeater's neighbours | yes, dB or age | yes, dB or age | yes, dB or age | dB and age | in the node's card and Admin, coloured bars |
| Adding contacts (auto-add by type, hops, replace oldest) | Settings › Contacts | same | same | same | Messages & contacts |
| Privacy (position in adverts, telemetry requests) | Settings › Privacy | same | same | same | Settings › Privacy |
| Per-contact actions (telemetry permissions, reset path, share nearby) | Nodes › options | same | same | same | Node card |
| Fixed position, Bluetooth PIN | Settings › Privacy | same | same | same | GPS › Options; Settings › Bluetooth |
| Factory reset | Settings › System | same | same | same | Settings, at the bottom |
| Console (companion CLI, upstream commands plus settings keys) | app / USB tools | same | same | same | same |

### Navigation (`ENV_INCLUDE_GPS`)

| Feature | Small | E-ink L | E-ink P | E-ink 4.2" | L2 |
| --- | --- | --- | --- | --- | --- |
| Trail | 512 points, simplified | same | same | same | 32 768 points, copy on SD |
| Saved trails (`SavedTrails.h`) | the two newest | same | same | same | the two newest, any number on SD |
| Trail summary (`TrailProfile.h`): length, time in motion, climb, way with signal | + shape, three pages | + shape | + map and elevation profile | + map and elevation profile | a card after Stop, elevation profile with the signal |
| Saved trail view | yes | yes | + map and elevation profile | + map and elevation profile | on the map, profile view |
| GPX | from the configurator over USB or Bluetooth (`MyMeshTrail.h`), sent over USB | same | same | same | also to `trails/` on SD |
| Waypoints, averaging | yes, from a GPX too (the configurator) | same | same | same | yes, 64 |
| Planned routes (`FEAT_ROUTES`) | 8, from the configurator; boards with `HIST_FLASH` | same | same | same | 8, from the configurator or SD |
| Track back | as a route; without routes, breadcrumbs | same | same | same | as a route |
| Target, navigation view | yes, + flag on the Compass | yes | yes | wide layout | on the map + Compass app |
| Live sharing, locator | yes | yes | yes | yes | yes |
| Map | position, trail, target | same | same | same | offline tiles on SD, download over WiFi, north up or heading up |

### Tools and status

| Feature | Small | E-ink L | E-ink P | E-ink 4.2" | L2 |
| --- | --- | --- | --- | --- | --- |
| Clock set by hand, Time from GPS | Settings › Display, field by field | same | same | same | Time & units, on wheels |
| Clock (3 alarms with snooze, timer, stopwatch) | yes, tenths on the stopwatch | no tenths | no tenths | wide layout | Clock app |
| Daylight (sunrise, sunset, twilight) | Clock: the sky, the times a page further; clock fields | as OLED | the sky and the times together | the sky and the times together | tab of the Clock app; clock fields |
| Calendar | Clock (tight grid) | Clock (tight grid) | + under the clock, on the lock screen | + under the clock | in the Clock app |
| Bot, repeater, auto-advert | yes | yes | yes | yes | yes |
| SOS (experimental) | Tools › SOS, hold Back | same | same | same | SOS app, hold the top button, then a slider |
| Test SOS: a trial that alarms nobody | Tools › SOS | same | same | same | SOS app |
| Others' SOS: rings as an alarm, Receive Off / Known / Everyone | Tools › SOS | same | same | same | SOS app |
| Melodies (`PIN_BUZZER`) | Melodies tool | same | same | wide editor | Settings › Sound |
| Status: Radio, GPS, Power, Mesh | yes, 32 min history | yes, 8 h charts | yes, 8 h charts | tiles with charts | Diagnostics app (+ noise chart) |
| Sky view (`GPS_SKYVIEW`) | Status › Sky, [some boards](../hardware.md#features-only-some-boards-have) | same | + signal bars under the plot | + signal bars beside the plot | GPS app: Sky, Signal, Details |
| Advanced radio (hash size, double ACK, CAD, interference, RX boost, RX delay, airtime) | end of Settings › Radio | same | same | same | Radio › Advanced |
| Low battery warning at 15 % and 5 % | yes | yes | yes | yes | yes |
| Sensors' last day, pressure trend (`SensorLog.h`) | Status › Sensors, lines | same, charts | same, charts | same, charts | Diagnostics › History, Home › a sensor's field |
| Battery curve | Settings | same | same | same | Settings › Power, draggable chart |
| QR code of the manual | Status › System, Enter | same | same | same | Settings › About |
| QR code of your contact | Status › System, Enter | same | same | same | Settings › About |
| QR code of a channel | the channel's options | same | same | same | the channel's options |

### Device

| Feature | Small | E-ink L | E-ink P | E-ink 4.2" | L2 |
| --- | --- | --- | --- | --- | --- |
| Screen lock, PIN | yes | yes | yes | yes | yes, slide to unlock; X2: OK held, a card with what the receiver hears |
| Kid mode (`FEAT_KID_MODE`) | yes | yes | yes | yes | yes |
| Magnetic cover (`PIN_HALL_SENSOR`) | yes | yes | yes | yes | — |
| Brightness | yes (OLED, TFT) | — | — | — | yes |
| Rotation, joystick rotation, full refresh | — (T-Echo Lite: rotation and full refresh) | yes | yes | yes | — |
| Power off | Shutdown page | same | same | same | Settings › System |
| Firmware update | over USB | same | same | same | over WiFi from GitHub |
| Screenshot (`ENABLE_SCREENSHOT`) | from the configurator | same | same | same | side + top button to SD, or from the configurator |
| Receiver (`HAS_SDR`): FM radio, Spectrum, Scanner, Weather balloons, Air traffic, SDR over USB | — | — | — | — | X2 only |
| 2.4 GHz band (`HAS_WIDE_RX`) | — | — | — | — | yes |
| Drones by Remote ID (`HAS_DRONE_RX`) | — | — | — | — | yes; X2: in Air traffic |
| SD card, USB drive | — | — | — | — | yes |
| Coverage map (MatterMap recording and upload) | — | — | — | — | Settings › Coverage map, off by default |
| Backup of the whole device | from the configurator | same | same | same | also to the SD card, Settings › System › Backup |

E-ink S (the T-Echo) gets rotation (in quarter turns) and full refresh, but no
joystick rotation: it has no joystick.

### Hardware add-ons (ui-new only)

| Feature | Flag | Boards |
| --- | --- | --- |
| CardKB, typing Cyrillic and Greek too | `CARDKB_I2C` or `ENV_PIN_SDA` / `ENV_PIN_SCL` | any ui-new board with free I2C |
| GPIO tool, `!gpio` | `PIN_GPIO1`..`PIN_GPIO4` | any ui-new board with free pins |
| Wired joystick | `UI_HAS_JOYSTICK` | Heltec V3/V4 (and any board wired for it) |
| Vibration | `PIN_VIBRATION` | GAT562 Watch13, Simpson |

### Gaps

Things one side has that the other could:

- **L2 → ui-new**: history on an SD card (no card on the L1); a base map
  under the trail and the nodes (no card either, but the L1 has 2 MB of QSPI
  flash: a lite vector pack is being measured).
- **ui-new → L2**: T9 layout; CardKB; GPIO on the Grove port; the magnetic
  cover (no sensor).
- **Small screens**: the e-ink charts (RAM: 8 h of history).
