<p align="center"><img src="./img/hero.png" alt="MeshCore Solo" width="640"></p>

# MeshCore Solo

Solo is a MeshCore companion firmware that works on its own: messages, contacts,
GPS navigation and tools right on the device, no phone needed. The phone app
still connects as with the stock firmware, over Bluetooth or USB.

**Try it in your browser: [solo.marekzegarek.com](https://solo.marekzegarek.com)**

## What it does

- **Messages without a phone**: channels, direct messages and rooms, with
  quick replies, live placeholders (`{loc}`, `{time}`, sensor readings) and
  keyboards for Latin, Cyrillic, Greek and European diacritics.
- **GPS navigation**: trail recording with GPX export, routes planned on a
  computer to follow, waypoints, a compass,
  navigate to any node, waypoint or shared location, live location sharing
  and a geofence alert (Locator).
- **Nearby nodes**: who's around, signal and distance, ping, a node's
  status, the neighbours a repeater hears, and remote admin of your repeaters
  and rooms.
- **Tools**: clock with three alarms, timer, stopwatch, sunrise and sunset, a remote bot that answers
  commands over the mesh, repeater mode, a ringtone editor, a status screen
  with the radio, GPS, battery, sensors and mesh counters, and
  [SOS](./tools.md#sos) (experimental).
- **Screen lock** with an optional PIN.
- **On the Wio Tracker L2**: an offline map, message history on the SD card,
  the SD card as a USB drive, GPX routes imported from the card, updates over
  WiFi, and [coverage recording](./coverage-map.md) for MatterMap (voluntary).

## Devices

The firmware is the same everywhere; how you drive it depends on the device.
These docs mark the differences with notes like this:

> [!NOTE]
> **Wio Tracker L2:** what's different on the touch screen.

| Group | Devices | Controls |
| ----- | ------- | -------- |
| **Joystick** | Wio Tracker L1 (OLED / e-ink), GAT562 30S and Mesh Tracker Pro, MuziWorks Base + Super IO, Heltec V3/V4 with a joystick | Four directions, Enter, Back |
| **One button** | Heltec V3/V4 on its own, Heltec Mesh Node T1, GAT562 Watch13, LilyGO T-Echo, ProMicro with a button | Click, double click, hold ([One button](./one-button.md)) |
| **Keyboard** | M5Stack Cardputer ADV, T-Echo Lite + KeyShield, Simpson, any board with a CardKB | Keys; arrows or their Fn combinations for the directions |
| **Touch** | Wio Tracker L2 | Taps, swipes and holds; two side buttons |

| OLED | E-ink | Wio Tracker L2 |
| :---: | :---: | :---: |
| ![Clock page](./img/oled-clock.png) | ![A channel](./img/eink-channel.png) | ![Home screen](./img/l2-home.png) |

The joystick, one-button and keyboard devices share one interface, sized for small OLED
and e-ink screens. The Wio Tracker L2 has its own, built for a 320 × 240
colour touch screen, with extras its hardware allows: an offline map, message
history on the SD card and updates over WiFi.

## Pages

- [Getting started](./getting-started.md): controls, the home screen and its quick panels, the phone app, updates
- [Messages](./messages.md): channels, direct messages, rooms, typing
- [Contacts](./contacts.md): nearby nodes, paths and trace, favourites, cleaning up, remote admin
- [Navigation](./navigation.md): trail, planned routes, waypoints, compass, sharing your location, Locator, the map
- [Tools](./tools.md): clock tools, SOS, bot, auto-advert, repeater, ringtones, flashlight, the Status screen, GPIO
- [Settings](./settings.md): what is where
- [Screen lock](./lock.md): locking, auto-lock, PIN
- [Hardware](./hardware.md): external keyboards and joysticks, e-ink (colour too), the MuziWorks Super IO, the Heltec T1, the Simpson board, the Wio Tracker L2's buttons, SD card and WiFi
- [One button](./one-button.md): the whole interface from a single button
- [Settings keys](./settings-keys.md): every setting by its console name, and what it takes
- [Configurator](./configurator.md): settings, Home's pages, quick messages, melodies, routes, trails, chats and a backup, from a computer over USB or Bluetooth
- [Solo in the terminal](../../tools/README.md#solo-on-a-computer): the same without a browser, offline, and a simulated device to try
- [Coverage map](./coverage-map.md): help draw MatterMap, a map of where the mesh is heard (Wio Tracker L2, voluntary)

For developers: [how a change goes](./developer/workflow.md), [UI Core](./developer/ui-core.md), [UI framework](./developer/ui-framework.md), [build flags](./developer/build-flags.md), [feature matrix](./developer/feature-matrix.md), [RX power save](./developer/rx-power-save.md), [UI translations](./developer/i18n.md), [the words the keyboard suggests](./developer/words.md), [adding a board](./developer/new-board.md), [location messages](./location-messages.md) (MECP and the `[LOC]` text formats, for other firmware).

## Contributors

Big thanks to the people who contributed to Solo:
[vanous](https://github.com/vanous), [marczykm](https://github.com/marczykm),
[tchellow](https://github.com/tchellow), [3urobeat](https://github.com/3urobeat),
[pmow](https://github.com/pmow), [sim1988son](https://github.com/sim1988son),
[Blake-Latchford](https://github.com/Blake-Latchford), [GHOSTEMANE](https://github.com/GHOSTEMANE)
and [tywilly](https://github.com/tywilly).

RX power save is timed after [IoTThinks](https://github.com/IoTThinks)'
[PowerSaving firmware](https://github.com/IoTThinks/MeshCore/tree/PowerSaving-v18)
(see [RX power save](./developer/rx-power-save.md#credits)).

The FM radio, the Spectrum and SDR over USB read the LR2021's raw samples the way
[lr2021-sdr](https://github.com/SAMS0N1TE/lr2021-sdr) by SAMS0N1TE found.
The weather balloons' frames are read after
[bazjo's description of the RS41](https://github.com/bazjo/RS41_Decoding).

The words the keyboard offers are counted from the sentences of
[Tatoeba](https://tatoeba.org)'s contributors ([CC BY 2.0 FR](https://creativecommons.org/licenses/by/2.0/fr/)).

The coverage map is [MatterMap](https://mattermeshos.com/coverage/) by Andrea
Quartararo ([MatterMesh OS](https://mattermeshos.com)).

Built on [MeshCore](https://github.com/meshcore-dev/MeshCore) and the work of
its [community](https://github.com/meshcore-dev/MeshCore/graphs/contributors).
