# Tools

On joystick devices, the tools are in **Tools**, grouped into Location, Comms
and System; the Tools home page keeps the two you used last. The navigation
tools are on the [Navigation](./navigation.md) page, Nodes and Admin on
[Contacts](./contacts.md); the [Status](#status) screen opens from its own
home page.

> [!NOTE]
> **Wio Tracker L2:** the tools are apps on the home screen: Messages, Nodes,
> Settings, Compass, Clock, GPS, Bot, Repeater, Admin, Diagnostics, Flashlight,
> Gallery, SOS. The trail, live sharing and the locator are on the map (its tools
> button) and in Settings › Map.

## Clock

The **Clock** home page shows the time with a bar under it that fills with
the seconds (Settings › Display › Clock seconds), the date, and up to three
fields you choose (hold Enter): battery, temperature, humidity, pressure, altitude
(barometric or GPS), light, CO₂, GPS position, satellites, contacts, unread
messages. The time comes from GPS or the phone app (on the Wio Tracker L2
also from the internet: whenever WiFi is connected, and once after the device
starts, when WiFi is on and a network is saved, it joins just for the time and
goes off again); the time zone and summer time are in Settings.

**Enter** on the clock opens the clock tools:

- **Alarm**: three of them, each with a time, repeating daily, on weekdays, at
  weekends or once; other days with the console's or configurator's
  `alarm.days`. In the list **Left / Right** switches one on or off, **Enter**
  opens it; on the L2 pick one by its time (one that is off is dimmed). They
  ring with the screen off or locked, but not after a shutdown.
- **Snooze**, under the alarms: off (the default), 5, 10 or 15 minutes. With it
  on, **Back** stops an alarm and any other key puts it off, as often as you
  like; on a one-button device a click puts it off, a double click or a hold
  stops it; on the L2 there are two buttons on the screen, and the device's own
  buttons put it off. One nobody answers rings three times more. While
  one is put off the bell stays in the status bar, and the alarms' screen says
  when it rings again and lets you stop it. A restart ends a snooze.
- **Timer**: a countdown that rings when it reaches zero, whatever screen
  you're on.
- **Stopwatch**.
- **Calendar**: the month with today marked and the alarms' days
  underlined; **Left / Right** pages through the months, **Enter** comes
  back to this one.
- **Daylight**: when the sun rises and sets, first and last light (civil
  twilight: enough to walk without a torch), the length of the day and what it
  gained since yesterday, and the sun's way over the sky with where it stands
  now. **Left / Right** goes a day back or on, **Enter** back to today;
  **Up / Down** (on today **Enter** too) turns to the times on a small screen.
  On the L2 it's a tab of the Clock app: the arrows step a day, a tap between
  them comes back to today. It is worked out on the device, to about a minute
  over a flat horizon -- in the mountains the sun comes later and goes earlier.
  It needs the clock set and a position: from the GPS, else its last fix, else
  the saved position.

Sunrise and sunset can also stand on the Clock page, as two of its fields
(Settings › Home).

Without Snooze any key silences the ringing; it stops by itself after a minute.

## SOS

> [!IMPORTANT]
> **Experimental.** SOS is new and hasn't been proven in the field yet. How it
> starts, its settings and [its message](#the-message-is-open-for-discussion)
> may change from one release to the next. Try it out, and don't make it your
> only way to call for help.

**Tools › SOS** sends your position to the people you choose, in a few seconds
and without opening a menu. Set it up before you need it:

| Row | Does |
| --- | ---- |
| **Hold Back** | Lets a hold of **Back** start it. Off by default |
| **Countdown** | 5, 10, 15 or 30 seconds to cancel in; 30 by default, time to stop one started in a pocket |
| **Channels** | Which channels it goes to; **Enter** switches each one |
| **Contact 1-3** | Up to three direct contacts. **Enter** picks one, **Left / Right** empties the row |
| **Message** | The text after the position, with placeholders, see below |
| **Repeat** | How often it's sent again: every 1, 2, 5 or 10 minutes, or **Off** for once |
| **Advert** | The beacon, see below: **0-hop** (default), **Flood** or **Off** |
| **Beep** | Off, or every 30 seconds, 1 or 5 minutes: `... --- ...` on the buzzer at full volume, so someone nearby can find you if you can't answer |
| **ACK word** | The word that means "received", `ACK` by default |
| **Receive** | Whose SOS makes this device ring: **Known** by default (**Receiving one** below) |
| **Test SOS** | A trial that alarms nobody (**Trying it out** below) |
| **Send SOS** | Starts it from here, on devices without a Back button too |

A change made while an SOS runs counts at once: a shorter **Repeat** or
**Beep** from the last send or beep, and Repeat switched back on sends again.

**Starting:** hold **Back** for 3 seconds. It works with the screen off and on a
locked device, and needs no PIN. The device beeps every second at full volume,
even with the buzzer off, and the screen blinks, faster as it nears the end (on
e-ink once a second). **Any key** cancels.

**The message** goes as [MECP](./location-messages.md#mecp), which other mesh
apps read too: a MAYDAY distress beacon (`B01`) at GPS coordinates (`P05`), the
position, then the **Message** row, `{loc} {alt} {time}` by default:

```
MECP/0/B01 P05 50.06143,19.93658 212m @1432
```

| Placeholder | Gives |
| ----------- | ----- |
| `{loc}` | Nothing with a fix (the position is already there), `last fix 12min ago`, or `no GPS` |
| `{alt}` | The altitude from the GPS, with a fix only |
| `{time}` | When it was sent, if the clock is set: `@1432` |
| `{batt}` | The battery, as a percentage: how long the device will last |

Anything else is sent as written, for example `{batt} blood group 0+`, or in
your own language. The position always goes, whatever the row says. A
placeholder with nothing to give leaves no gap. Ending an SOS that went out
sends `MECP/3/B03` (the sender is OK) to the same places, and Solo devices
take it off their maps.
There's no accuracy (`±3m`): with few satellites the GPS can't estimate it
well, and a wrong figure would mislead a search more than none.

The GPS is turned on for it, if it was off, and back off when the SOS ends.
Without a fix `{loc}` gives the last position from the past hour, with its age.
An older one could be far from where you are, so then it says `no GPS`. Either
way one more goes as soon as the GPS gets a fix.

**The beacon:** each send also goes out as an advert with the position at full
precision, whatever **Privacy** says for adverts, and so does one every
**Repeat** gap (5 minutes with Repeat off) until you end the SOS, after an
answer too. The messages are for people and stop once someone answers; the
beacon is for the map of whoever comes near: anyone in direct range sees you
in any MeshCore app, even if they aren't on your list. Without a position it
goes without one, and still tells someone nearby that the node is there.
**Advert** sets how far it goes: **0-hop** to whoever is in range, **Flood**
across the mesh (every repeater passes each one on, so it costs the network),
or **Off** for none. While an SOS runs the automatic advert rests, as its
position follows Privacy and would move you on others' maps.

**Receiving one:** the device rings for up to a minute, the screen on, even with the sound off, in
quiet hours or on a muted channel; any key (on the L2 a tap on **Dismiss**)
stops it. After that the repeats of the same person stay quiet for as long as
they keep coming, until they call it off or 30 minutes pass without one; if
nobody stopped it, the next repeat rings again. **Receive** picks whose:

- **Known** (the default): a contact's, a room's, or one on a private channel. On
  Public and on `#hashtag` channels anyone can write under any name, so an SOS
  there only shows a banner.
- **Everyone**: on those channels too.
- **Off**: no ring, no banner, no pin on the map; an SOS is a message like any
  other.

It doesn't ring for old posts a room sends after you log in, nor while an SOS of
your own runs. A banner names the sender, also when there's no position.
A position shows on the map and in Nodes as `SOS name`, even with **Track loc**
off; on the L2 as a red, pulsing dot, and the row in Nodes says `SOS`. Their beacon moves it as they move, while you're in its range. It stays for
24 hours, or until a restart. **Hold Enter** on the message navigates to it. Other
firmware and the phone app show it as an ordinary message.

**While it runs**, the status shows how many were sent and when the next goes.
It's sent up to 12 times, then the device goes on listening, with one more
send if the GPS gets its first fix after that. The beacon and **Beep** go on,
the beep even with the buzzer off, after an answer too, until you end the SOS.

To save the battery while it runs, the screen goes off after 30 seconds whatever
your auto-off says. The GPS stays on, past its power saving, until the SOS ends,
so the beacon gives where you are now: end it once help has found you. A GPS
the SOS turned on goes back off then. The repeater (and WiFi on the L2)
rests until the SOS ends, so the message goes out on your own network. During an
SOS the bot refuses `!gps`.

**Back** hides the status and the SOS carries on, with `SOS` in the top line
and a reminder of the way back: holding **Back** again, or **Send SOS**, brings
it back. **Hold Enter** ends it.
A restart ends it too, and doesn't put back what it rested: WiFi stays off, and
so does the repeater if a setting was saved in the meantime.

**The answer:** when a contact, or anyone on one of the chosen channels, replies
with the ACK word, the buzzer sounds whatever its setting, the repeats stop and
the screen shows **Answered**: who, what they wrote and how long ago. The word
counts on its own and in any case: `ack, on my way` does, `back` doesn't. On a
public channel anyone can send it.

Whoever has answered needs no ACK word after that: `10 more minutes` shows up
too, with a short sound, and so does anyone else who answers (the L2 shows the
latest two). On the L2 the top bar turns green, and the screen comes back to
this each time it wakes.

**Trying it out:** **Test SOS** sends the same message the same way to the same
channels and contacts, but marked as a test: `MECP/3/D02 P05 50.06143,19.93658
SOS test 212m @1432`. At the other end it's an ordinary message and nobody's
device rings. It counts down 5 seconds, goes out once (and once more with the
first GPS fix), and sends no beacon and no call-off. **Answered** shows when
someone replies with the ACK word; with no answer in 10 minutes it ends and says
so. Meanwhile the top line shows `TEST`, and **Test SOS** brings the view back.
A real SOS doesn't have to wait: holding **Back** (or **Send SOS**) starts one in
its place, and someone else's SOS ends the trial and rings.

> [!WARNING]
> This is not a rescue service. A message only reaches people whose devices are
> in range of you or of a repeater, and nothing guarantees that anyone is there
> or awake. Agree with the people you pick that they'll answer, and try it with
> **Test SOS** together, before you rely on it.

> [!NOTE]
> Other devices without a Back button start it from **Send SOS**.

### The message is open for discussion

SOS is experimental, so the format can still change. For receivers only the
start is fixed: `MECP/0/B01 P05` and the position after it (Solo's earlier
`[SOS]` is still read). That's what the map
and the banner read; everything else is for people to read and is yours to set.

Open questions, for [issue #56](https://github.com/MarekZegare4/MeshCore-Solo/issues/56):

- **Digits:** the position has 5 decimals, about 1 metre. 4 decimals, about
  11 metres, saves 2 bytes.

### On the Wio Tracker L2

The **SOS** app has the same settings, with **Top button** in place of Hold
Back; favourites with their star come first in the contact list. **Holding the top button for 5 seconds** beeps and opens **Emergency SOS**
over everything, with the screen off or locked too and without the PIN. **Slide**
the knob to the end to start: a tap or a short slide does nothing, so a button
pressed in a pocket can't send one. **Send SOS** in the app opens the same slider.

**Cancel** or either button ends the countdown, while the view blinks red,
faster near the end. While it runs, **Hide** puts the
view away, and the status bar shows a red `SOS` and a title bar's clock turns
red; hold the top button again, or tap **Send SOS** in the app, to come back.
**Slide to stop** ends it. A received SOS shows as a short message at the bottom
of the screen and on the map.

### On the MeshPager X2

**Hold the side button for 3 seconds**, with the screen off or locked too: a bar
fills, and the countdown starts. Let go sooner and nothing happens; any button
ends the countdown. While an SOS runs, holding the side button brings its view
back. This works once **Side button** is on in the SOS settings and SOS has
somebody to go to; until then holding it brings the menu with Power off.

## Bot

**Tools › Bot** answers messages for you. It watches your direct messages, two
channels and one room, each switched on separately. The Channel tab's first
row, **Bot 1 / Bot 2**, picks which channel bot the rows under it set: each has
its own channel, trigger, reply, commands and actions (for example `test` →
`ok` on #test, and `!batt !loc` on #bot), and each keeps its own reply gap:

- **Trigger and reply**: when a message contains the trigger (several can be
  separated by commas, `*` matches any message), the bot sends the reply. The
  reply can use placeholders, plus `{name}` (the sender), `{hops}`, `{path}` (the route in, as hop hashes oldest first: `3f:a1:c8`, or `direct`), `{snr}` and `{rssi}` (how its last hop was heard), and `{dist}` (how far away and which way the sender is, as for `!dist`; `no position` when either is unknown; with a distance sensor, its reading).
- **Commands**: a message starting with `!` gets live data back (a `!word`
  further on in the text does nothing, so people can talk about them):

  | Command | Reply |
  | ------- | ----- |
  | `!ping` | `pong` |
  | `!batt`, `!temp`, `!time`, `!loc` | battery, temperature, time, position |
  | `!hops` | how many hops the command took (`known route` as for `!path`) |
  | `!path` | which way it came: the hop hashes, oldest first (`3f:a1:c8`; 2-byte mode `3fa1:c802`), `direct`, or `known route` when it came over a saved path (whose hops aren't carried) |
  | `!snr` | how its last hop was heard here: SNR and RSSI |
  | `!dist` | how far away and which way the sender is (both need a position) |
  | `!status` | battery, position and time |
  | `!help` | the list of commands |

  Several in one message get one reply: `!batt !time` → `4.10V | 14:30`.

  **Allowed**, under **Commands** on the Channel, Room and Direct tabs, sets
  which of them that place answers, so `!loc` can work in a direct message from
  a favourite and not on a channel. All are on by default. A command that's off
  gets no reply, as if the word meant nothing, and `!help` leaves it out.

  **`!loc`** is the switch for your position: off, `!status` answers without
  it, `!dist` is off too and `!gps fix` answers `GPS: fix off`. It doesn't touch
  a **Reply** you wrote yourself: a `{loc}` or `{dist}` there still answers.
- **Actions** (off by default) let the command change the device: `!buzz`
  (beeps for 5 seconds, even with the sound off, to find it; `!buzz 20`
  for 20 seconds, 1 to 30), `!gps on` / `!gps off`, `!gps fix` (turns
  the GPS on, waits for a good fix and sends it), `!advert`. With **Actions** on,
  **Allowed** lists these too. During an
  [SOS](#sos) `!gps` is refused (`GPS: on for SOS`). **Actions by =
  Fav** (Other tab) lets only your favourites run them; on a channel the
  sender is just a name, so there it's a weak check.

On ESP32 boards (L2, Heltec, ...) the **Log** tab lists the bot's last 32
replies: when, who, what they asked and what it answered. Kept until a restart.

**DM allow = Fav** limits the DM bot to your favourites. **Position = Fav**
(Direct tab) keeps everyone else's commands working but treats them as if
`!loc` were off, so anyone can `!ping` you and only favourites learn where you
are. A direct message's sender is verified, so this one is a firm check.

**Quiet hours** stop the bot at night, except commands in a direct message:
those are asked for and go to one person. **Reply gap** (Other tab) is how long
it waits between replies on the channel and in the room, 10 seconds to 5
minutes: each one goes out to everyone in range, and it keeps two bots from
answering each other forever. Direct messages wait 10 seconds per contact. The
room bot uses the room's saved login.

## Auto-advert

**Tools › Auto-advert** sends your advert every 30 seconds to 1 hour (with
your position if Settings › Privacy › **Advert pos** is on), so others see
you in their Nodes list. With it on at both ends and Settings › Sound › **AD sound** set, each device beeps when it hears the
other: a hands-free "still in range".

> [!NOTE]
> **Wio Tracker L2:** in Settings › Adverts & privacy, and in the Advert
> popup of the map and Nodes.

## Repeater

**Tools › Repeater** makes the device relay other people's packets while it
keeps working as a companion. By default it relays on a separate repeater
profile (the community's repeater frequency) and switches back when you turn
it off; **Network = Current** relays on your own frequency instead.

Optional filters keep a mobile repeater from adding noise: skip adverts, a
maximum hop count, **Yield** (let fixed repeaters go first), a minimum SNR,
drop duplicates already relayed by someone else, and relay only your
**scopes**. The Status screen's **Mesh** tab shows how much it forwards.

## Melodies

**Tools › Melodies** composes two melodies of up to 32 notes (pitch, octave,
length, tempo). Use them for notifications in Settings › Sound, or for a
single contact or channel from its options. The
[configurator](./configurator.md#melodies) edits the same two melodies on a
piano roll, and takes ringtones in RTTTL.

> [!NOTE]
> **Wio Tracker L2:** the melody editor is under Settings › Sound.

## Flashlight

**Tools › System › Flashlight** lights the whole screen white at full
brightness and keeps it on until you press a key; the brightness goes back
when you leave. Not on e-ink, which gives no light.

> [!NOTE]
> **Wio Tracker L2:** the Flashlight app. A tap, the side button or the top
> button puts it away.

## Gallery

> [!NOTE]
> **Wio Tracker L2 and MeshPager X2.** Three tabs. **Screenshots** shows the ones on the SD
> card (side + top button takes one), newest first, as thumbnails, 30 to a
> page. Tap one to see it on the whole screen: swipe for the next or the
> previous, tap for its name, **Delete** and close. **Trails** lists the saved
> trails; tap one to open it on the map with Load, GPX and Delete. **Routes**
> does the same for routes.
>
> On the X2 OK opens a picture, Left / Right goes through them, OK again brings
> **Delete** and Back returns to the thumbnails. A trail, a route or a map area
> shown on the map keeps the map under the arrows: OK zooms and brings the whole
> of it back into view, OK held brings what can be done with it, Back closes it.

## FM radio, Spectrum, Scanner, Weather balloons and Air traffic

> [!NOTE]
> **MeshPager X2 only.** Its radio can also be listened with. There is one
> radio, so **the mesh hears and sends nothing meanwhile** (the screen says
> *Mesh paused*); leaving the app, an SOS or the sleep timer gives it back.
> These apps only receive. They are together under **Receiver** on the home
> screen.

**FM radio** looks for stations the first time and keeps them. Left / Right
tunes by 0.1 MHz, held goes to the next station; Up / Down is the volume, OK
mutes. The station's name and text show where it sends them (RDS). OK held:
look for stations again, pick one, gain, and the sleep timer (30 minutes
without a key, unless you set another). It plays on with the screen off.

**Spectrum** shows what is on the air from 85 to 960 MHz, now and over the last
seconds. Left / Right moves along, Up / Down shows 1 to 20 MHz or less, OK
listens to the strongest signal near the middle. OK held: go to the strongest signal, pick a
band (the mesh's, broadcast, air, marine, amateur, PMR446, 868 MHz), the mode
(FM, narrow FM, AM), the step, squelch, volume and gain. With the screen off it
plays on if you are listening; otherwise the mesh gets its radio back until the
screen is on again, and the Spectrum goes on where it was.

**Scanner** goes round a band and stops where somebody talks: PMR446, 2 m and
70 cm amateur, marine, air (AM) or LPD433. It stays
while he talks and 2.5 seconds after, for an answer. The band as it is on the
air is in the middle, who was heard last under it. With nobody heard, Left /
Right changes the band; with somebody, it goes on to the next, and OK stays
there till pressed again. Up / Down is the volume. OK held: never stop on this
one (kept over a restart, up to 24), the squelch (how much over the noise it
stops at), gain and the sleep timer. A carrier with nobody on it is left after
five seconds. OK held › **Tuning** › **By hand** stays on one channel instead:
Left / Right the channel, held it runs on, and it is heard when somebody talks
there. OK there sets the frequency by its digits: Left / Right which one,
Up / Down changes it, OK when done. It goes on with the screen off. Digital voice (DMR, TETRA)
isn't decoded.

**Weather balloons** finds and follows the radiosondes the weather services
send up twice a day (Vaisala RS41, the kind used in most of Europe). It sweeps
400–406 MHz, listens to what stands out, and once one is heard shows its
height and climb, how far and which way it is from you, its speed and the
temperature there, its flight so far, and about when and where it will land:
worked out from the winds it met on the way up. OK opens the map with the way
it flew and, dashed, the rest; Left / Right goes round the balloons heard and
on to looking for others. OK held: navigate to the landing place (it is kept
up to date while you go), save it as a waypoint, look for others, gain and the
sleep timer. It listens on with the screen off. High balloons carry a hundred
kilometres and more to a 400 MHz antenna; the mesh's own hears them less far.
Other makes of sonde aren't read, and a military one hides its position.

**Air traffic** shows who flies near you and says so: airliners and most other
aircraft with ADS-B (1090 MHz, everywhere in the world), with their call signs;
and on 868.2 MHz (Europe) gliders, ultralights and drones with ADS-L, the open
protocol of the EU's aviation agency, and paragliders and hang gliders with
FANET (Skytraxx, XC Tracer and others), with their names, people on the ground
and the weather stations some take-offs have. You are in the middle of a radar, north up, with
a small wedge where you look; an arrow is somebody flying, dots behind it where
they were, a dot at the edge somebody farther, a circle a weather station with
the arrow where the wind blows to. Beside it whoever is picked: how high over
or under you, how far and which way, climb and speed; for a station the wind,
its gusts and the temperature. The nearest is picked until you choose with Left
/ Right; Up / Down shows less or more round you. OK opens the map with
everybody on it. OK held: navigate to the one picked (kept up to date), the
range, listening to one protocol only and the sleep timer. The three take turns,
so somebody new shows within some twenty seconds; for airliners pick ADS-B
alone. It is an experiment there: the radio's maker promises 960 MHz at most,
and the mesh's antenna is made for 868. By a window or outdoors, with the
aircraft in sight, it hears them best. A call for help comes up by
itself, with a sound. It listens on with the screen off.
It needs your position (GPS) for the radar. **It isn't a collision warning**,
and an empty radar isn't an empty sky: FLARM's own protocol is encrypted and
isn't read, and older and military aircraft don't say where they are.

**Drones** say it over WiFi and Bluetooth (Remote ID, which the law asks of most
of them in Europe and the USA), a few hundred metres to a kilometre away. The
device hears them beside the rest: the end of the serial number (DJI's by
name), height, speed, and as a small ring on the radar where the pilot stands
or the drone took off. They are listened to while the screen is on. The Wio
Tracker L2 has them alone, as the **Drones** app: tap one on the radar to pick
it, and the mesh goes on meanwhile. On the X2 the same is **OK held › Listen to
› Drones**. A connected phone stays connected; WiFi goes over its channels, or
stays with your network while the map is loading. Older and home-made drones,
those of under 250 g and DJI's own older signal aren't seen.

**SDR over USB** lends the receiver to a computer: a radio with a waterfall in
its browser, and a receiver for SDR++, GQRX, SDR# and the like. On the
computer, with the cable in:

```sh
uv run solo.py radio 100.3
```

(also **Radio** in that program's menus; [how to get it](../../tools/README.md#solo-on-a-computer)).
The device goes to this screen by itself, the computer does the tuning, and
Back on the device ends it. [More about it](../../tools/README.md#a-radio-on-the-computer).

**On the lock screen** a card says what the receiver hears: the station and its
text, who was on the air last, how high the balloon is and when it lands, who
flies nearest. With a PIN it is one line.

What you may listen to depends on your country's law. The antenna is made for
the mesh's band: elsewhere only strong signals come through.

## 2.4 GHz

> [!NOTE]
> **Wio Tracker L2 and MeshPager X2.** An app of its own on the L2, one of the
> Receiver's on the X2. **WiFi and Bluetooth are off while it is open**: a
> connected phone drops off and can connect again once you leave, or once the
> screen goes off. The mesh has its own radio and goes on.

What is on the air where WiFi and Bluetooth live, now and over the last
seconds. The channel in the middle of the lit part is the one looked at: how
much of the time it is in use is over the picture, and under it which of the
WiFi channels 1, 6 and 11 is the least used, for your router (a strong signal
counts for more than a faint one). Pick a channel
with Left / Right or a finger on the picture; OK or the button at the top stops
the picture and lets it go on. Up / Down or the tabs change the band: 2.4 GHz,
the one under it, and the towers of LTE's band 7 (2620–2690 MHz).

A network is a hump 20 MHz wide, Bluetooth short lines all over the band, a
microwave oven a smear in its upper half. It says how strong and how busy, not
who: nothing is decoded. The percentage is a sample, a few thousandths of the time.

## Status

The **Status** home page sums up the radio, GPS, battery and mesh in four
tiles; **Enter** opens the Status screen, one tab per subject (**Left /
Right** between them, **Up / Down** scrolls):

| Tab | Shows |
| --- | ----- |
| **Radio** | Frequency, SF / BW / CR, TX power, the noise floor over the last half hour, the last packet's signal |
| **GPS** | On / off (**Enter** switches it), fix, satellites, position, altitude, speed, precision, time to first fix |
| **Sky** | The satellites on a sky plot, or each one's signal as bars (**Enter** swaps them); [some boards](./hardware.md#features-only-some-boards-have) |
| **Power** | Battery level, voltage, source, the time left and the trend since the device was switched on |
| **Sensors** | Temperature, pressure and humidity with their last day as a line, the pressure's trend, then the other readings (below) |
| **Mesh** | Packets received and sent with a traffic line, forwarded, nodes heard, contacts; **hold Enter** resets the counters |
| **System** | Uptime, firmware, device, memory, the send queue, errors, and a sample of every script the font covers; **Enter** shows your contact as a QR code, which the phone app scans to add you, and **Enter** again a QR code that opens this manual; any other key closes it |

**Time left** is worked out from how fast the battery has gone down on
battery power, with your battery curve: over the last six hours and over
all the time since the device was last unplugged, whichever goes faster,
so a quiet night doesn't promise days the day's use won't keep. It shows
after half an hour on battery; on USB it says **charging**.

**Sensors** keeps a reading every 15 minutes for the last 24 hours, until
the device is switched off or restarted: the lowest and highest value and a
line (a chart on e-ink). A board with no sensor of its own shows its chip's
temperature, usually a little above the air's. With a barometer, **Trend** says
where the pressure went over the last 3 hours: steady (under 1 hPa), falling
or rising, fast from 3.5 hPa. Falling pressure often brings worse weather,
falling fast wind or a storm. Going up or down a hill changes the pressure
too (1 hPa every 8 m); the trend then says **height changed** until you have
stayed at one height for 3 hours.

**GPS pwr** in Settings › System turns the GPS off between fixes to save
battery; anything that needs your position (the trail, live share, the
locator) keeps it on. Each search lasts up to 5 minutes, or up to 20 while
the GPS receives enough satellites (4) but has no fix yet.

With the GPS switched off, starting the trail, live share or track back, or
sharing or marking your position, asks first (**GPS is off**): turning it on
there starts what you chose; a share or a mark waits for the first fix, as
the last one may be old. SOS doesn't ask: it turns the GPS on itself.

> [!NOTE]
> **Wio Tracker L2:** the Diagnostics app, with a **Noise** tab that
> measures the noise floor over time and history charts you can touch for the
> value at that moment (the battery's goes back to when the device was
> switched on, with the time left under it; the memory's too, so a slow leak
> shows; the sensors' last day, which a tap on a sensor's field on the home
> page opens too), and the **GPS** app, on four tabs: **Sky** (a plot
> of the satellites and the fix), **Signal** (a bar per satellite with its
> strength, and the constellations), **Details** (position, precision,
> time to first fix and what the receiver reports) and **Options** (GPS power
> saving and the **Fixed position**, which stands in for the GPS while it's
> off).
> Your contact's QR code and the manual's are in Settings › About.
>
> If the L2 ever stops answering, it starts again by itself within 30
> seconds (the trail you were recording comes back). After that, or after
> a crash or a brown-out, it writes a report to the SD card,
> `meshcore/crash/<date>.txt`, and says so: where it stopped, and the last
> few things you did before (taps, screens, map tools, WiFi), with the free
> memory at each. Nothing is
> logged while it runs normally. If it happens, send the file with your bug
> report.

## GPIO

*Wio Tracker L1 only.* **Tools › GPIO** sets four spare pins as input,
output or (GPIO1–2) analog input, shows their level and switches outputs. The
bot's `!gpio1`…`!gpio4` commands read and set the same pins.
