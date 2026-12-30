<p align="center"><img src="./docs/solo/img/hero.png" alt="MeshCore Solo" width="640"></p>

<h1 align="center">MeshCore Solo Companion Firmware</h1>

<p align="center">
  A fork of the official <a href="https://github.com/meshcore-dev/MeshCore">MeshCore</a> companion radio firmware with a full standalone on-device UI:<br>
  messages, contacts, GPS navigation and tools without a phone.
</p>

<p align="center">
  <a href="https://github.com/MarekZegare4/MeshCore-Solo/releases/latest"><img src="https://img.shields.io/github/v/release/MarekZegare4/MeshCore-Solo?label=release&color=2ea44f" alt="Latest release"></a>
  <a href="https://solo.marekzegarek.com"><img src="https://img.shields.io/badge/try%20it-in%20your%20browser-0a84ff" alt="Try it in your browser"></a>
  <a href="./docs/solo/README.md"><img src="https://img.shields.io/badge/docs-read-555" alt="Documentation"></a>
  <a href="https://discord.gg/sdhYArU2jr"><img src="https://img.shields.io/badge/Discord-MeshCore-5865F2?logo=discord&logoColor=white" alt="MeshCore Discord"></a>
</p>

<p align="center">
  <img src="./docs/solo/img/oled-status.png" alt="Status page on the OLED" height="150">
  &nbsp;
  <img src="./docs/solo/img/eink-channel.png" alt="A channel on the e-ink" height="150">
  &nbsp;
  <img src="./docs/solo/img/l2-home.png" alt="Home screen on the Wio Tracker L2" height="150">
</p>

<p align="center">
  <a href="https://buymeacoffee.com/MarekZegarek"><img src="https://cdn.buymeacoffee.com/buttons/v2/default-yellow.png" alt="Buy Me a Coffee" height="44"></a>
</p>

---

## Supported devices

| Device | MCU | Display | Firmware file |
| ------ | --- | ------- | ------------- |
| Seeed Wio Tracker L1 (OLED) | nRF52840 | SSD1306 / SH1106 128 × 64 | `solo-<version>-WioTrackerL1.uf2` |
| Seeed Wio Tracker L1 1W *(experimental, [its own firmware only](./docs/solo/hardware.md#wio-tracker-l1-1w))* | nRF52840 | SH1106 128 × 64 | `solo-<version>-WioTrackerL1-1W.uf2` |
| Seeed Wio Tracker L1 (E-ink 2.13") | nRF52840 | 250 × 122, landscape or portrait | `solo-<version>-WioTrackerL1Eink-landscape.uf2` or `-portrait.uf2` |
| Seeed Wio Tracker L1 (E-ink 2.13" 4-colour) *(experimental)* | nRF52840 | 250 × 122, black / white / yellow / red | `solo-<version>-WioTrackerL1Eink213c.uf2` |
| Seeed Wio Tracker L1 (E-ink 2.13" wide temperature) *(experimental)* | nRF52840 | 250 × 122, down to -25 °C | `solo-<version>-WioTrackerL1Eink213wt.uf2` |
| Seeed Wio Tracker L1 (E-ink 4.2") | nRF52840 | 400 × 300 | `solo-<version>-WioTrackerL1Eink42.uf2` |
| Seeed Wio Tracker L1 (E-ink 4.26") | nRF52840 | 800 × 480 | `solo-<version>-WioTrackerL1Eink426.uf2` |
| Seeed Wio Tracker L2 | ESP32-S3 | 320 × 240 touch LCD | `solo-<version>-Wio-Tracker-L2-merged.bin` |
| Seeed MeshPager X2 *(experimental, [keys instead of touch](./docs/solo/hardware.md#meshpager-x2))* | ESP32-S3 | 320 × 240 LCD | `solo-<version>-MeshPager-X2-merged.bin` |
| GAT562 30S Mesh Kit | nRF52840 | SSD1306 128 × 64 | `solo-<version>-GAT562-30S-Mesh-Kit.uf2` |
| GAT562 Mesh Tracker Pro *(experimental)* | nRF52840 | SSD1306 128 × 64 | `solo-<version>-GAT562-Mesh-Tracker-Pro.uf2` |
| GAT562 Mesh Watch13 *(experimental)* | nRF52840 | SSD1306 128 × 64 | `solo-<version>-GAT562-Mesh-Watch13.uf2` |
| Heltec LoRa32 V3 *(experimental)* | ESP32-S3 | SSD1306 128 × 64 | `solo-<version>-Heltec-v3-merged.bin`, or `-Heltec-v3-button-merged.bin` for its own button alone |
| Heltec LoRa32 V4 *(experimental)* | ESP32-S3 | SSD1306 128 × 64 | `solo-<version>-heltec-v4-merged.bin`, or `-heltec-v4-button-merged.bin` for its own button alone |
| Heltec Mesh Node T1 *(experimental)* | nRF52840 | ST7735 LCD 160 × 80 | `solo-<version>-Heltec-t1.uf2` |
| M5Stack Cardputer ADV *(experimental)* | ESP32-S3 | ST7789 TFT 240 × 135 | `solo-<version>-M5Stack-Cardputer-ADV-merged.bin` |
| LilyGO T-Echo *(experimental)* | nRF52840 | GxEPD2 200 × 200 | `solo-<version>-LilyGo-T-Echo.uf2` |
| LilyGO T-Echo Lite + KeyShield *(experimental)* | nRF52840 | 1.22" e-ink 192 × 176 | `solo-<version>-LilyGo-T-Echo-Lite-keyshield.uf2` |
| MuziWorks Base + Super IO *(experimental)* | nRF52840 | SH1107 128 × 128 | `solo-<version>-Muzi-Base-Uno-superIO.uf2` (SX1262) or `-Muzi-Base-Duo-superIO.uf2` (LR1121) |
| ProMicro *(experimental)* | nRF52840 | SSD1306 128 × 64 | `solo-<version>-ProMicro.uf2` |
| Simpson (DIY, [schematic](./docs/solo/hardware.md#simpson)) *(experimental)* | nRF52840 | SH1106 128 × 64 | `solo-<version>-Simpson.uf2` |

Firmware files are on the [releases page](https://github.com/MarekZegare4/MeshCore-Solo/releases). Every binary serves the companion app over Bluetooth and USB serial at the same time.

Heltec V3/V4 run either from their own button ([one button](./docs/solo/one-button.md), the `-button` file) or with [a keyboard or joystick wired up](./docs/solo/hardware.md#wiring-on-the-heltec-v3--v4); the T-Echo runs from its button and touch key ([one button](./docs/solo/one-button.md)); ProMicro runs from a CardKB or from [one button](./docs/solo/one-button.md) wired to P1.00; the T-Echo Lite needs the KeyShield; Simpson has its own keypad. The rest work out of the box.

---

## Flashing

> [!WARNING]
> Coming from official or other custom firmware: back up your data in the companion app, then **Erase flash** in the [MeshCore Flasher](https://meshcore.io/flasher) before flashing. Updating from an earlier Solo release doesn't need this unless the release notes say so.

**nRF52840 boards** — press reset twice quickly; the device shows up as a USB drive. Copy the `.uf2` onto it.

**ESP32-S3 boards** — flash the `-merged.bin` at offset `0x0` with the [MeshCore Flasher](https://meshcore.io/flasher) or `esptool.py --chip esp32s3 write_flash 0x0 <file>-merged.bin`. The Wio Tracker L2 and the MeshPager X2 then update themselves over WiFi (Settings › Firmware update).

---

## Documentation

[Documentation](./docs/solo/README.md) — getting started, messages, navigation, tools, settings, hardware and developer guides.

---

## From a computer

Everything on the device can also be set, read and backed up from a computer, over USB or Bluetooth. Two ways, the same features and the same backup files:

| | |
| --- | --- |
| **[Configurator](https://solo.marekzegarek.com/configure.html)** | a web page, nothing to install; Chrome or Edge. [Chats](https://solo.marekzegarek.com/chats.html) beside it |
| **[Solo in the terminal](./tools/README.md#solo-on-a-computer)** | a program for macOS, Linux and Windows that works offline |

<p align="center">
  <a href="./tools/README.md#solo-on-a-computer"><img src="./docs/solo/img/terminal-home.png" alt="Solo in the terminal: the menus and the device's screen" width="49%"></a>
  <a href="./tools/README.md#solo-on-a-computer"><img src="./docs/solo/img/terminal-trail.png" alt="A recorded trail with its height profile, drawn in the terminal" width="49%"></a>
</p>

- Chats from the keyboard, every setting, melodies, the clock, language packs
- Trails and routes drawn on a map with their height profile, a route editor, GPX in and out
- The device's screen live, driven from the keyboard or the mouse
- An encrypted backup of the whole device, put back in part or in full

With [uv](https://docs.astral.sh/uv/) installed, one line starts it:

```sh
uv run https://github.com/MarekZegare4/MeshCore-Solo/releases/latest/download/solo.py
```

The same in a window of its own, with rows and keys to click: put `window` after it.

Or download [`solo.py`](https://github.com/MarekZegare4/MeshCore-Solo/releases/latest/download/solo.py) and run `python3 solo.py`: over USB, Python alone is enough.

**No device yet?** *Try a device* runs the firmware on your computer, with an OLED, one button, e-ink or the L2's touch screen (macOS, Linux). It is built from this repository:

```sh
git clone https://github.com/MarekZegare4/MeshCore-Solo
cd MeshCore-Solo
uv run tools/solo
```

---

## Building

```sh
pio run -e <env> -t upload                                  # build and flash over USB
FIRMWARE_VERSION=v1.0.0 bash build.sh build-firmware <env>  # release artifacts into out/
```

Environments are the `*_solo_dual` (OLED / e-ink) and `*_solo_lvgl` (color) entries in `solo/<board>/platformio.ini`. The Wio Tracker L2 and the MeshPager X2 need `pio run -e Wio_Tracker_L2_idf_libs` once before their first build (it rebuilds the framework libs for its ESP-IDF options). Optional hardware (CardKB, joystick, GPIO, buzzer…) is enabled with [build flags](./docs/solo/developer/build-flags.md). Releasing: [RELEASE.md](./RELEASE.md).

This README and [CONTRIBUTING.md](./CONTRIBUTING.md) are protected from upstream merges via `.gitattributes`; after cloning run once `git config merge.ours.driver true`.

---

## Community

Questions and feedback: the [Solo firmware thread](https://discord.com/channels/1495203904898728149/1505294337884553447) on the [MeshCore Discord](https://discord.gg/sdhYArU2jr), or an [issue](https://github.com/MarekZegare4/MeshCore-Solo/issues).

---

## Contributors

Big thanks to [vanous](https://github.com/vanous), [marczykm](https://github.com/marczykm), [tchellow](https://github.com/tchellow), [3urobeat](https://github.com/3urobeat), [pmow](https://github.com/pmow), [sim1988son](https://github.com/sim1988son), [Blake-Latchford](https://github.com/Blake-Latchford), [GHOSTEMANE](https://github.com/GHOSTEMANE) and [tywilly](https://github.com/tywilly).

RX power save is timed after [IoTThinks](https://github.com/IoTThinks)' [PowerSaving firmware](https://github.com/IoTThinks/MeshCore/tree/PowerSaving-v18).

The coverage map is [MatterMap](https://mattermeshos.com/coverage/) by Andrea Quartararo ([MatterMesh OS](https://mattermeshos.com)).

Built on upstream [MeshCore](https://github.com/meshcore-dev/MeshCore) and its [community](https://github.com/meshcore-dev/MeshCore/graphs/contributors).
