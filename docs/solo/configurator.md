# Configurator

**[solo.marekzegarek.com/configure.html](https://solo.marekzegarek.com/configure.html)**
sets up a Solo device from a computer, over a USB cable or Bluetooth: the
settings, Home's pages, quick messages, the melodies, routes to follow,
waypoints, the nodes on a map, and a backup of all of it to a file.

It needs Chrome or Edge on a computer, or Chrome on Android (the browser
talks to the device over Web Serial or Web Bluetooth), and Solo 2.3 or newer.
Older firmware gets the tabs it can answer: the device's name and radio,
screenshots, the trail and the console.

1. Disconnect the phone app.
2. Plug the device in and press **USB**, or press **Bluetooth** to connect
   without a cable.
3. Pick the device in the list the browser shows.

Nothing is changed until you save it, except on the **Settings** tab, where
a change goes to the device straight away.

## Tabs

| Tab | Does |
| --- | ---- |
| **Device** | The board, firmware and battery; the clock against the computer's, set from it with one press; the name, Bluetooth PIN, radio (frequency, bandwidth, spreading factor, coding rate), TX power, time zone, Bluetooth name and, for a device without GPS, its position; the battery's curve, once learnt or set |
| **Settings** | Every setting of the device's Settings, grouped the same way, with a search |
| **Tools** | Since Solo 2.4: each tool's settings on a card of its own -- Trail, Live share, Locator, SOS, Repeater, Bot, the alarms, coverage (L2) and the GPIO pins (L1) -- so a device with one button is set up here |
| **Home screen** | The pages Home turns through: drag them into order, untick the ones to hide. Not on the Wio Tracker L2, which arranges its home screen itself |
| **Quick messages** | The ten messages a conversation offers to send with one press; `{loc}`, `{time}` and `{batt}` fill in when sent |
| **Melodies** | The two melodies of **Tools › Melodies**, on a piano roll; play them, or start from a ringtone in RTTTL |
| **Nodes** | The contacts, the last heard first, how far each is, and a map of those that send their position |
| **Routes & trail** | A GPX to follow on the device, its waypoints, and the trails recorded on it ([Navigation](./navigation.md#planned-routes)) |
| **Screenshots** | What's on the screen, as a PNG; and the **Live view** button at the top (below) |
| **Console** | The same text commands as the phone app's console ([Settings](./settings.md)) |
| **Backup** | Everything above to a `.json` file, and back onto this device or another one |

**Chats**, a page of its own, shows the device's conversations and sends from
the computer's keyboard (Solo 2.4 or newer). **New conversation** lists its
channels and contacts, to write to someone for the first time.

### Live view

**Live view**, next to Connect, shows the device's screen in a window that
stays over every tab: change a setting and see what it does. Drag it by its
bar; 1x–3x sizes it, the arrow saves the frame to Screenshots. Up to 30
frames a second on the L1. Since Solo 2.4 the L2 sends its frames from a
copy of the screen it keeps while the view is open, between its other work
(a screen in motion may show a seam), codes them run-length, several times
smaller than the 150 KB a frame is, and sends nothing while the screen stays
the same. Since Solo 2.6 it sends only what changed since the last frame:
over USB 12 or so a second while a list is dragged, 4 while a map is; over
Bluetooth one or two, and 0 to 1 on a map.
Anything else asked of the device goes first.

Since Solo 2.4 the device can be used from it with a pad of arrows, OK,
Back, Home and Menu (and the keyboard's arrows, **Enter**, **Esc**; **Shift**
or holding a button for a long press) -- a device with one button too: its
screen works as with a CardKB while you do, and as before once its button
is pressed again. On the L2 you tap and drag on the screen itself (since Solo 2.6 it follows the pointer as it moves). A locked screen stays locked: its PIN is asked as on the device.

### Clock

The Device tab shows the device's clock in the computer's time and how far
it is ahead or behind. **Set from this computer** puts the computer's time
on it, over USB or Bluetooth, as the phone app does. A time later than the
device's always goes; one earlier by more than an hour is refused (other
nodes keep the newest time they had from this one): set that on the device,
Settings › Display › Clock, which says what it costs. When the device's time zone
isn't the computer's, a button sets it (the winter one: summer time is a
setting of its own).

### Melodies

Across is the order of the notes, up is the pitch: C4 to B6, a rest row under
them, and a row with each note's length (1/4 to 1/32) at the bottom. Click a
cell to put a note there; click the length row to make that note shorter.
With the roll selected, the keys **A**–**G** type a note, **P** a rest,
**1**–**4** the length, the arrows move and change the pitch, **Space**
plays.

The device has no sharps: an RTTTL ringtone's sharps go to the note below,
and its octaves to 4–6.

### Routes & trail

Open a `.gpx` (or drop it on the map), or a trail from the device: **Trails on
the device** lists the one being recorded and the saved ones (Solo 2.6, over
USB and Bluetooth), each with a button to open it here and one to save it as a
GPX. A long trail takes a while over Bluetooth. With older firmware, export it
on the device, over USB: it opens here by itself. Then:

- **Click** a point to pick it, **drag** it to move it, **double-click** the
  line to add one. **Start here** and **End here** cut the route at the
  picked point; **Reverse** turns it round. **Undo** takes back the last
  change. The wheel zooms, dragging the map pans.
- **Points to send** sets how many points go to the device: the straight
  stretches go first and the bends stay; the ± figure is how far the
  simplified line strays from the original at most. Points you moved or
  added always go.
- **Send to device** puts it on the device as a route; **Save GPX** saves the
  whole line, with its times and waypoints.

A trail sent back as a route (**Reverse** first) leads you home the way you
came.

Under the routes on the device are its **waypoints**, each with a button to
delete it. When the open GPX has waypoints, **Add them to the device** puts
them after the device's own, leaving out any already there and any past what
the device holds (16, the Wio Tracker L2 64). A name is cut to 11 bytes.

To add one by hand, type a name and its coordinates under the list and press
**Add**: latitude, longitude in degrees, as a map app copies them
(`50.06143, 19.93658`, or `50°03'41.1"N 19°56'11.7"E`). Without a name it is
called `WP` and its number.

### Backup

A backup holds how the device is set up: the name, Bluetooth PIN and time zone,
the radio, the settings, Home's pages, the quick messages, the melodies, the
waypoints, and since Solo 2.5.1 also the contacts, the channels, the scope
list, the routes, the saved WiFi networks (L2) and the battery curve. Since
Solo 2.6 also the advanced radio settings, the Bluetooth name, the fixed
position, the battery calibration, the Locator's target, the passwords of
rooms and repeaters and the saved trails. Saved trails go only into the
device's empty places for them, so none there is lost. Not in it: the messages,
the trail being recorded, coverage files and the language pack.

**The password.** Without one the file is plain JSON and leaves out the
secrets. With one the whole file is encrypted (AES-GCM) and also holds:

- the **identity key** (the node's private key), over USB or Bluetooth. When
  the screen lock is on, the page asks for its PIN;
- the **WiFi passwords**, over USB only: the device doesn't give them out
  over Bluetooth, so a backup made over Bluetooth has the networks without
  their passwords;
- the **passwords of rooms and repeaters** the device has logged in to, over
  USB only too.

The password is asked when you open the file, which is decrypted in the
browser; nothing goes to the device before **Load onto the device**. There
is no way to open the file without the password.

**Loading.** You pick which parts go back. The identity key and what is
the node's own (its name, Bluetooth name and PIN, time zone, fixed position
and battery calibration) are left out unless you tick them, so a backup sets
up a second device without making it a copy of the first. The battery
calibration only goes onto the same kind of board. Ticking the key makes
the device the node that was backed up: don't keep both on the air. Contacts,
waypoints and routes are added to those on the device, not put in their
place.

**A broken connection** (Bluetooth out of range, the device switched off)
loses nothing: connect again and press **Continue** (keep the page open).
Each step can be done twice without harm, so after a page reload just load
the file again from the start.

The screen lock's PIN is never in a backup (the device keeps only its hash),
and putting a backup back leaves the lock as it is.

Keep backup files private: an encrypted one is as safe as its password.

**On the Wio Tracker L2 itself:** Settings › System › **Backup**
saves the same file to the SD card, in `/backup`, named by the date, time
and node name; the 5 newest saved there are kept, other files are left
alone. Type a password above **Save backup** for an encrypted file (with the
identity key, the WiFi and the room passwords); the key takes a few seconds to work
out. A file of `/backup` tapped opens the same choice of parts as here (an
encrypted one with the password typed in the field), then **Restore** twice;
restart afterwards. Files go both ways: one saved on the card opens in the
configurator and `tools/solo`, and theirs copied into `/backup` (over
USB, Settings › Storage lends the card to a computer) show on the device.

## Without a browser

<img src="./img/terminal-home.png" alt="Solo in the terminal" width="640">

The same from a terminal, with [uv](https://docs.astral.sh/uv/):

```sh
uv run https://github.com/MarekZegare4/MeshCore-Solo/releases/latest/download/solo.py
```

Or download that file, `solo.py`, from the release: `uv run solo.py` then works
offline, and so does `python3 solo.py` over USB, with nothing installed. In the
firmware's repository it is `uv run tools/solo`.

It finds the device over USB (or Bluetooth: **C**) and opens menus to go
through with the arrow keys. Everything this page and
[Chats](https://solo.marekzegarek.com/chats.html) do is there: conversations,
the settings, the clock, the backup and back (the same files), the melody and
route editors, trails and routes drawn on a map with their height profile,
waypoints, the device's screen live (a real picture in iTerm2, kitty, WezTerm and
VS Code's terminal, characters elsewhere), the console; and the nodes around on a map.
With `window` after it (`uv run solo.py window`) the same opens in a window of its own,
to click through as well.
**Try a device** runs the firmware on the computer, with no device at all (only
from the repository, whose sources it needs). A
command after it does one thing, for a script: `uv run solo.py backup -e`, `trail saved -o hike.gpx`,
`route send walk.gpx`, `get radio`.

[`tools/README.md`](../../tools/README.md) has the rest.
