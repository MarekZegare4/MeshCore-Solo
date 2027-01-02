# Screen lock

The lock keeps pocket presses from doing anything. It locks the screen only:
messages still arrive, alarms still ring and the phone app still connects.
[SOS](./tools.md#sos), when switched on, also starts from a locked device.

## Locking and unlocking

**Hold Back and press Enter three times** within 3 seconds; the same locks
and unlocks. With a CardKB, **Fn+Esc** does it in one press; on the Cardputer ADV,
which has no Back to hold, **Fn+Backspace**.

**Settings › Display › Lock screen** locks the device whenever the screen
turns off by itself.

The lock screen has the status bar on top and one of two looks, set in
Settings › Display › **Lock clock**:

- **Big**: the time in large digits, the date, and how many messages are
  unread.
- **Compact**: a smaller time with the date beside it, and the Clock page's
  fields as rows below (unread messages too, if no field shows them).

The key that wakes the screen does nothing else, so a glance shows the data.
A key pressed on the lit lock screen brings up the unlock hint at the bottom
for a few seconds; it counts the presses. On e-ink the hint stays up.

> [!NOTE]
> **Wio Tracker L2:** with **Lock screen** on (Settings › Display), waking
> the screen shows a clock card with **slide to unlock**. Settings › Display
> › **Tap to wake** decides whether a tap wakes it or only the top button.

> [!NOTE]
> **MeshPager X2:** hold **OK** to unlock; the field fills while you do. With
> the [Receiver](./tools.md#fm-radio-spectrum-scanner-weather-balloons-and-air-traffic)
> on, a card says what it hears.

## PIN

**Settings › Display › Screen PIN** adds a PIN to unlocking, asked also right
after power-up.

- Enter on the row opens a number pad. Type the PIN (at least 4 characters),
  confirm, then type it again. The pad's keyboard key switches to letters.
- A wrong PIN shows how many tries are left; after 5 in a row, entry pauses
  for 30 seconds.
- Enter on the row again removes the PIN.

The PIN is stored as a salted hash, never as the PIN itself.

> [!NOTE]
> **Wio Tracker L2:** **Settings › Display › Screen PIN**, digits only. With a PIN, the lock card comes up every time the screen wakes, and
> the SD card isn't offered as a USB drive until it's unlocked.

## Magnetic cover

A Hall or reed sensor wired to a free pin (`PIN_HALL_SENSOR`, see
[Build flags](./developer/build-flags.md)) locks and blanks the screen when a
magnetic cover closes and unlocks it when it opens (asking for the PIN, if
one is set).

## Kid mode

Kid mode restricts on-device use to one chosen family channel while keeping
Settings and non-mutating tools readable until unlocked with the screen PIN.

### Setup

1. Set a PIN in **Settings > Display > Screen PIN** (or `set lock.pin <digits>`).
2. Choose the allowed channel in **Settings > Display > Kid channel** (or
   `set lock.kid.channel <name>`).
3. Switch **Settings > Display > Kid mode** on (or `set lock.kid on`).

### What stays available

- **Messages**: opens straight into the chosen channel; Back returns to Home.
  Other channels, direct messages, rooms, contacts, and favourites are hidden
  and blocked.
- **Home**: keeps the read-only Clock page (no field editing or quick panel)
  plus the allowed views (Messages, Map, Status, Tools, and Settings on
  OLED/e-ink; Clock, Map, and the filtered Apps page on colour screens),
  hiding Favourites, Bluetooth, Advert, and Shutdown.
- **Settings**: browsable read-only. The Bluetooth PIN, saved WiFi networks,
  and coverage home zone are masked as `Locked`. Selecting
  **Settings > Display > Kid mode** opens the parent PIN prompt to unlock Kid
  mode (5 wrong tries pause entry for 30 seconds).
- **Tools**: Map and Trail (pan, zoom, center only), Status / Diagnostics
  (read-only, no noise scan or resets), Clock (Stopwatch, Calendar, Daylight;
  Alarms and Timer are blocked), Compass (no calibration), plus GPS and Battery
  curve read-only on colour screens.

Flashlight, SOS (including physical button holds), Bluetooth/WiFi/Radio/System
actions, USB storage popups, Backup, OTA, Receiver/2.4 GHz/Drones, and all
settings edits are blocked while Kid mode is active.

### Screen lock and parent access

- While Kid mode is active, pocket lock still sleeps and wakes the screen
  without asking for the parent PIN (the PIN unlocks Kid mode itself).
- Removing the screen PIN turns Kid mode off.
- Configuration backups omit `lock.kid` (restoring a backup never re-enables
  Kid mode). `lock.kid.channel` is saved in backups and skipped when restoring
  while Kid mode is active or onto firmware built without Kid mode.
- Local USB and Bluetooth configurator and companion app access keep working,
  as do telemetry, auto-advert, and remote LoRa CLI (except `lock.pin`,
  `lock.kid`, `lock.kid.channel`, and live-view UI input commands `input`,
  `key`, `btn`, `touch`, `tap`, `swipe`, which are always refused over remote
  LoRa).
