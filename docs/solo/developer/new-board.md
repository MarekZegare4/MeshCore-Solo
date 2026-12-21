# Adding a board

[Go back](../README.md)

A new board is ready for a release when every step below has an answer. The
hardware part is checked by a machine: `solo/<board>/board.toml` describes the
board, and [boardspec](../../../tools/boardspec/README.md) fails the build
check when the description and the build disagree or when a part of the
board is left unanswered. CI runs it on every board a change touches.
Locally: `python3 tools/boardspec/boardspec.py check solo/<board>`. A check
of an ESP32 board, like any other ESP32 build, replaces the L2's own
framework libs: build `Wio_Tracker_L2_idf_libs` again before the L2.

## 1. The hardware: `board.toml`

Follow [boardspec's step-by-step](../../../tools/boardspec/README.md#preparing-a-board-step-by-step):
the schematic part by part, every part `supported`, `absent` or `skipped`
with a reason. In a Solo build, these are the flags that prove each part:

| Part | Solo flags (see [build flags](./build-flags.md)) | Easy to miss |
| --- | --- | --- |
| Screen | `DISPLAY_CLASS`; a memory LCD or a panel with no light: `DISPLAY_NO_LIGHT` | Brightness only works where the driver implements `setBrightness` (SH110x, SSD1306, ST7789, ST7735, the L2) and the backlight pin takes PWM; a backlight pin shared with the LCD's power (the ADV's G38) |
| Buttons | `PIN_USER_BTN`, `PIN_BACK_BTN`, joystick pins, `ENV_USE_TCA8418`, `CARDKB_I2C` | The second / function button (the T1's P0.14); its pull-up and level |
| Sound | `PIN_BUZZER` + `buzzer.cpp`; a codec: `BUZZER_I2S`, `BUZZER_CODEC_ES8311`, `PIN_I2S_*` | A speaker through a codec has no buzzer pin (the ADV): the board is silent until the codec is set up |
| Vibration | `PIN_VIBRATION` + `GenericVibration.cpp` | The motor on a line named after an LED (the Watch13's LED2) |
| GPS | `ENV_INCLUDE_GPS=1`, `PIN_GPS_*`, `GPS_BAUD_RATE`; `GPS_SKYVIEW` with a MicroNMEA GPS | A base env's `-UENV_INCLUDE_GPS` beats a solo `-D` (SCons puts `-U` last); a GPS flag on a board without one |
| Sensors | `${sensor_base.build_flags}` (and its `lib_deps`), `ENV_PIN_SDA` / `ENV_PIN_SCL` for a second I2C port, `UI_SENSORS_PAGE` | The libraries without the flags (the ADV had no drivers) |
| Battery | `PIN_VBAT_READ`, the board class's `getBattMilliVolts` | ESP32: `analogReadMilliVolts` (ESP32Board), not a raw ADC formula |
| Storage | `QSPIFLASH` / `EXTRAFS`, `HIST_FLASH`; SD | A flash chip on the board with the history left off (the T-Echo Lite) |
| Wireless | `BLE_PIN_CODE`, `DUAL_SERIAL`; ESP-NOW on boards without BLE | |
| Power | the board class's power-off / sleep; peripheral power pins | A rail left on in sleep |

## 2. The build

- One env per screen / variant in `solo/<board>/platformio.ini`, named
  `*_solo_dual` (or `*_solo_lvgl`): CI's release build picks them up by name.
- `board_build.flash_mode` matches the board: the merged `.bin` carries it,
  and web flashers write it unchanged.
- The flash size left (`pio run` prints it); nRF52 boards are tight.
- `python3 tools/i18n.py check` when the port adds UI text.

## 3. The hardware test

Build the test firmware (`tools/hwtest.py`) and go through what the board
has: every button, the sound, the vibration, the brightness levels, the GPS,
the sensors, the flash. Set `tested = true` on each part seen working. A
board only someone else has: send them the test build and ask for the same
pass; what is still untested stays marked in the table below and is named in
the release notes.

## 4. The documentation

- Its row in [hardware.md](../hardware.md): the board table is generated,
  `python3 tools/boardspec/boardspec.py table --write docs/solo/hardware.md`.
- Its screen group in the [feature matrix](./feature-matrix.md).
- Anything a user needs to know about its keys or quirks, in hardware.md.
