# Settings keys

[Go back](./README.md)

Every setting the console reads and writes with `get <key>` and `set <key>
<value>`; what else the console does is in
[Settings › Console](./settings.md#console). The headings are those the
configurator uses. A device lists only the keys it has: `keys` on it shows
them, `opts <key>` one key's choices there.

**Takes** is what `set` accepts and `get` answers, case ignored; a switch
takes `on` or `off`. A list is names with commas between them, and since
Solo 2.5.1 `+` or `-` in front adds or removes only those named. An empty
**Boards** cell means every board; [which boards keep messages on flash or
take language packs](./hardware.md#features-only-some-boards-have).

## Display & power

| Key | Setting | Takes | Boards |
| --- | --- | --- | --- |
| `display.brightness` | Brightness | `Lowest`, `Low`, `Medium`, `High`, `Max` | not e-ink or the Sharp LCD |
| `display.off` | Screen off after | `5 s`, `15 s`, `30 s`, `1 min`, `2 min`, `5 min`, `Never` | not the e-ink Wio Tracker L1 or the T-Echo Lite |
| `display.wake` | Wake on message | on / off |  |
| `display.alert` | Message alert | `Normal`, `Compact`, `Off` |  |
| `lock` | Lock screen | on / off |  |
| `lock.clock` | Lock clock | `Big`, `Compact` | not the Wio Tracker L2 |
| `display.language` | Language | `English`, or the pack's language by name or code (`pl`) | with a language pack on it |
| `display.text.size` | Text size | `1x` to `5x` | the 4.26" e-ink L1, Heltec T1 |
| `display.icon.size` | Icon size | `Auto`, `1x` to `8x` | the 4.26" e-ink L1 |
| `batt.display` | Battery display | `Icon`, `Percent`, `Voltage` |  |
| `display.signal` | Signal bars | on / off |  |
| `lock.pin` | Screen PIN | 4 to 8 digits, empty for none; reads back empty, as only a hash of it is kept |  |
| `lock.kid` | Kid mode | on / off (requires a screen PIN and a kid channel) |  |
| `lock.kid.channel` | Kid channel | a channel's name, or `none` |  |
| `batt.shutdown` | Battery shutdown | `Off`, `3.0 V`, `3.1 V`, `3.2 V`, `3.3 V`, `3.4 V`, `3.5 V` |  |
| `batt.learn` | Learn battery | on / off | the nRF52 boards, Wio Tracker L2 |
| `gps.interval` | GPS power saving | `Always on`, `1 min`, `5 min`, `15 min`, `30 min`, `1 h` | with a GPS |
| `clock.12h` | 12-hour clock | on / off |  |
| `clock.summer` | Summer time | `Off`, `Europe`, `North America`, `Australia`, `New Zealand` |  |
| `clock.seconds` | Clock seconds | on / off | not e-ink |
| `clock.gps` | Time from GPS | on / off |  |
| `units.imperial` | Imperial units | on / off |  |

## Messages & contacts

| Key | Setting | Takes | Boards |
| --- | --- | --- | --- |
| `autoadd` | Add heard nodes | `All`, `By type` |  |
| `autoadd.chat` | Companions | on / off |  |
| `autoadd.repeater` | Repeaters | on / off |  |
| `autoadd.room` | Rooms | on / off |  |
| `autoadd.sensor` | Sensors | on / off |  |
| `autoadd.overwrite` | Replace oldest | on / off |  |
| `autoadd.max.hops` | Up to | `Any`, `0 hops`, `1 hop`, `2 hops`, `3 hops`, `5 hops`, `8 hops` |  |
| `contacts.expiry` | Contact expiry | `Off`, `7d`, `30d`, `90d` |  |
| `contacts.fav.first` | Favourites first | on / off |  |
| `contacts.channel.order` | Channel order | `Slots`, `Newest`, `Name` |  |
| `dm.resend` | Resend direct messages | `Off`, `1 more`, `2 more`, `3 more`, `4 more`, `5 more` |  |
| `messages.keep` | Keep messages | `Off`, `500`, `1000`, `2500` | keeping messages on flash |
| `messages.expire` | Delete after | `Never`, `7 days`, `30 days`, `90 days` | keeping messages on flash, or on the card (L2) |
| `channels.unsaved` | Channels not kept | channel names, or `none` | keeping messages on flash |

## Sound

| Key | Setting | Takes | Boards |
| --- | --- | --- | --- |
| `sound.volume` | Volume | `Quietest`, `Quiet`, `Medium`, `Loud`, `Loudest` | with a buzzer or speaker |
| `quiet` | Quiet hours | on / off |  |
| `quiet.from` | From | `00:00` to `23:00` |  |
| `quiet.until` | Until | `00:00` to `23:00` |  |
| `melody.dm` | Direct messages | `Built-in`, `Melody 1`, `Melody 2`, `None` | with a buzzer or speaker |
| `melody.channel` | Channels | `Built-in`, `Melody 1`, `Melody 2`, `None` | with a buzzer or speaker |
| `melody.advert` | Adverts | `Built-in`, `Melody 1`, `Melody 2`, `None` | with a buzzer or speaker |
| `advert.sound` | Advert sound for | `All`, `0 hops` | with a buzzer or speaker |
| `channels.muted` | Muted channels | channel names, or `none` | with a buzzer or speaker |
| `channels.always` | Channels always heard | channel names, or `none` | with a buzzer or speaker |
| `channels.untilread` | Channels heard until read | channel names, or `none` | with a buzzer or speaker |
| `channels.melody1` | Channels with melody 1 | channel names, or `none` | with a buzzer or speaker |
| `channels.melody2` | Channels with melody 2 | channel names, or `none` | with a buzzer or speaker |
| `contacts.muted` | Muted contacts | contact names, or `none` | with a buzzer or speaker |
| `contacts.always` | Contacts always heard | contact names, or `none` | with a buzzer or speaker |
| `contacts.untilread` | Contacts heard until read | contact names, or `none` | with a buzzer or speaker |
| `contacts.melody1` | Contacts with melody 1 | contact names, or `none` | with a buzzer or speaker |
| `contacts.melody2` | Contacts with melody 2 | contact names, or `none` | with a buzzer or speaker |

## Privacy

| Key | Setting | Takes | Boards |
| --- | --- | --- | --- |
| `advert.loc` | Position in adverts | on / off |  |
| `advert.loc.precision` | Precision | `Exact`, `~100 m`, `~500 m`, `~1 km` |  |
| `telemetry.base` | Status | `Nobody`, `Allowed`, `Everyone` |  |
| `telemetry.loc` | Location | `Nobody`, `Allowed`, `Everyone` |  |
| `telemetry.env` | Sensors | `Nobody`, `Allowed`, `Everyone` |  |

## Advert

| Key | Setting | Takes | Boards |
| --- | --- | --- | --- |
| `advert.interval` | Auto-advert | `Off`, `30 s`, `1 min`, `2 min`, `5 min`, `10 min`, `30 min`, `1 h` |  |

## Advanced radio

| Key | Setting | Takes | Boards |
| --- | --- | --- | --- |
| `radio.hash.size` | Path hash size | `1 byte`, `2 bytes`, `3 bytes` |  |
| `radio.double.ack` | Double ACK | on / off |  |
| `radio.lbt` | Listen before talk | on / off |  |
| `radio.interference` | Interference | `Off`, `8 dB`, `10 dB`, `12 dB`, `14 dB`, `16 dB`, `20 dB` |  |
| `radio.rx.boost` | Boosted RX gain | on / off | with an SX126x radio |
| `radio.rx.delay` | RX delay | `Off`, `2`, `5`, `10`, `20` |  |
| `radio.airtime` | Airtime factor | `0.0 x`, `0.5 x`, `1.0 x`, `2.0 x`, `3.0 x`, `5.0 x`, `9.0 x` |  |
| `radio.preset1` | Preset 1 | `Alps,869.4625,62.5,8,8` (name, then as `radio`), empty to delete |  |
| `radio.preset2` | Preset 2 | `Alps,869.4625,62.5,8,8` (name, then as `radio`), empty to delete |  |
| `radio.preset3` | Preset 3 | `Alps,869.4625,62.5,8,8` (name, then as `radio`), empty to delete |  |
| `radio.preset4` | Preset 4 | `Alps,869.4625,62.5,8,8` (name, then as `radio`), empty to delete |  |

## Map options

| Key | Setting | Takes | Boards |
| --- | --- | --- | --- |
| `map.flow` | Packet flow | on / off |  |
| `map.view` | Map view | `All`, `Trail`, `People`, `Waypoints` |  |
| `trail.spacing` | Point spacing | `5 m`, `10 m`, `25 m`, `100 m` | not the Wio Tracker L2 |
| `trail.pause` | Auto-pause | `Off`, `1 min`, `2 min`, `5 min` |  |
| `trail.lowbatt` | Save on low battery | on / off |  |
| `gps.avg` | Waypoint averaging | `Off`, `5 s`, `10 s`, `30 s` |  |
| `share.others` | Show others' positions | on / off |  |
| `share.stop` | Stop sharing after | `1 h`, `2 h`, `4 h`, `8 h`, `12 h` |  |
| `share.move` | Send after moving | `50 m`, `100 m`, `250 m`, `500 m` |  |
| `share.every` | At most every | `30 s`, `1 min`, `2 min`, `5 min` |  |
| `share.heartbeat` | Heartbeat | `Off`, `5 min`, `15 min` |  |
| `share.to` | Share to | a channel's name, else a contact's |  |
| `share.scope` | Scope | `Target's`, `*` or a name from the scope list |  |
| `alert` | Arrival alert | on / off |  |
| `alert.radius` | Radius | `50 m`, `100 m`, `250 m`, `500 m`, `1 km` |  |
| `alert.on` | Alert on | `Arrive`, `Leave`, `Both` |  |
| `alert.beeper` | Proximity beeper | on / off |  |
| `alert.target` | Target | `50.061430,19.936580 Home` (a place), `contact 1a2b3c4d5e6f` (a contact, by its key), `share 50.061430,19.936580 Ala` (someone's live share on a channel), `none` |  |

## Repeater

| Key | Setting | Takes | Boards |
| --- | --- | --- | --- |
| `repeater` | Repeater | on / off |  |
| `repeater.network` | Relay on | `Current`, `Custom` |  |
| `repeater.radio` | Its own radio | `869.525,62.5,8,8` (frequency, bandwidth, SF, CR) |  |
| `repeater.skip.adverts` | Skip adverts | on / off |  |
| `repeater.max.hops` | Max hops | `Off`, `1`, `2`, `3`, `4`, `5`, `6`, `7`, `8` |  |
| `repeater.yield` | Yield | `Off`, `x2`, `x3`, `x4`, `x5`, `x6`, `x7`, `x8`, `x9` |  |
| `repeater.min.snr` | Min SNR (dB) | `Off`, `-20` to `10` |  |
| `repeater.skip.dups` | Skip duplicates | on / off |  |
| `repeater.scope.only` | Scope only | on / off |  |
| `repeater.scopes` | Extra scopes | names from the scope list, or `none` |  |

## Bot

| Key | Setting | Takes | Boards |
| --- | --- | --- | --- |
| `bot.ch1` | Enable | on / off |  |
| `bot.ch1.channel` | Channel | a channel's name, or `none` |  |
| `bot.ch1.commands` | Commands | on / off |  |
| `bot.ch1.allowed` | Allowed | commands: `ping,batt,help`, or `none` |  |
| `bot.ch1.actions` | Actions | on / off |  |
| `bot.ch1.trigger` | Trigger | a text, up to 63 bytes; empty: none |  |
| `bot.ch1.reply` | Reply | a text, up to 139 bytes, placeholders too; empty: none |  |
| `bot.ch2` | Enable | on / off |  |
| `bot.ch2.channel` | Channel | a channel's name, or `none` |  |
| `bot.ch2.commands` | Commands | on / off |  |
| `bot.ch2.allowed` | Allowed | commands: `ping,batt,help`, or `none` |  |
| `bot.ch2.actions` | Actions | on / off |  |
| `bot.ch2.trigger` | Trigger | a text, up to 63 bytes; empty: none |  |
| `bot.ch2.reply` | Reply | a text, up to 139 bytes, placeholders too; empty: none |  |
| `bot.room` | Enable | on / off |  |
| `bot.room.room` | Room | a room's name, or `none` |  |
| `bot.room.commands` | Commands | on / off |  |
| `bot.room.allowed` | Allowed | commands: `ping,batt,help`, or `none` |  |
| `bot.room.actions` | Actions | on / off |  |
| `bot.room.trigger` | Trigger | a text, up to 63 bytes; empty: none |  |
| `bot.room.reply` | Reply | a text, up to 139 bytes, placeholders too; empty: none |  |
| `bot.dm` | Enable | on / off |  |
| `bot.dm.allow` | DM allow | `All`, `Favourites` |  |
| `bot.dm.position` | Position | `All`, `Favourites` |  |
| `bot.dm.commands` | Commands | on / off |  |
| `bot.dm.allowed` | Allowed | commands: `ping,batt,help`, or `none` |  |
| `bot.dm.actions` | Actions | on / off |  |
| `bot.dm.trigger` | Trigger | a text, up to 63 bytes; empty: none |  |
| `bot.dm.reply` | Reply | a text, up to 139 bytes, placeholders too; empty: none |  |
| `bot.quiet.from` | Quiet from | `00:00` to `23:00` |  |
| `bot.quiet.to` | Quiet to | `00:00` to `23:00`; the same as from: always on |  |
| `bot.actions.by` | Actions by | `All`, `Favourites` |  |
| `bot.gap` | Reply gap | `10 s`, `30 s`, `1 min`, `5 min` |  |

## SOS

| Key | Setting | Takes | Boards |
| --- | --- | --- | --- |
| `sos` | Top button | on / off |  |
| `sos.countdown` | Countdown | `5 s`, `10 s`, `15 s`, `30 s` |  |
| `sos.channels` | Channels | channel names, or `none` |  |
| `sos.contact1` | Contact 1 | a contact's name, or `none` |  |
| `sos.contact2` | Contact 2 | a contact's name, or `none` |  |
| `sos.contact3` | Contact 3 | a contact's name, or `none` |  |
| `sos.msg` | Message | a text, up to 71 bytes |  |
| `sos.repeat` | Repeat | `Off`, `1 min`, `2 min`, `5 min`, `10 min` |  |
| `sos.advert` | Advert | `Off`, `0-hop`, `Flood` |  |
| `sos.beep` | Beep | `Off`, `30 s`, `1 min`, `5 min` |  |
| `sos.ack` | ACK word | a word, up to 15 bytes |  |
| `sos.receive` | Receive | `Off`, `Known`, `Everyone` |  |

## Tools

| Key | Setting | Takes | Boards |
| --- | --- | --- | --- |
| `alarm` | Alarm | on / off |  |
| `alarm.time` | Time | `6:45` |  |
| `alarm.days` | Days | `mon,tue,wed,thu,fri`, or `none` for once |  |
| `alarm2` | Alarm 2 | on / off |  |
| `alarm2.time` | Time 2 | `6:45` |  |
| `alarm2.days` | Days 2 | as `alarm.days` |  |
| `alarm3` | Alarm 3 | on / off |  |
| `alarm3.time` | Time 3 | `6:45` |  |
| `alarm3.days` | Days 3 | as `alarm.days` |  |
| `alarm.snooze` | Snooze | `Off`, `5 min`, `10 min`, `15 min` |  |
| `coverage` | Record coverage | on / off | Wio Tracker L2 |
| `coverage.home` | Home | `50.06143,19.93658`, or `none` | Wio Tracker L2 |
| `coverage.home.radius` | Home radius | `Off`, `250 m`, `500 m`, `1000 m` | Wio Tracker L2 |
| `coverage.upload` | Upload automatically | on / off | Wio Tracker L2 |
| `gpio.1` | GPIO 1 | `Off`, `Input`, `Output low`, `Output high`, `Analog` | Wio Tracker L1 |
| `gpio.2` | GPIO 2 | `Off`, `Input`, `Output low`, `Output high`, `Analog` | Wio Tracker L1 |
| `gpio.3` | GPIO 3 | `Off`, `Input`, `Output low`, `Output high` | Wio Tracker L1 |
| `gpio.4` | GPIO 4 | `Off`, `Input`, `Output low`, `Output high` | Wio Tracker L1 |

## More

| Key | Setting | Takes | Boards |
| --- | --- | --- | --- |
| `display.rotation` | Rotation | `Normal`, `Upside down`; on the T-Echo `0 deg`, `90 deg`, `180 deg`, `270 deg` | e-ink |
| `display.joystick` | Joystick | `0 deg`, `90 deg`, `180 deg`, `270 deg` | the e-ink Wio Tracker L1 |
| `display.full.refresh` | Full refresh | `Off`, `Every 5`, `Every 10`, `Every 20`, `Every 30` | e-ink |
| `display.panel.sleep` | Panel sleep | on / off | e-ink |
| `trail.pace` | Pace on the trail | on / off | not the Wio Tracker L2 |
| `display.tap.wake` | Tap to wake | on / off | Wio Tracker L2 |
| `display.theme` | Theme | `Dark`, `Light`; restarts the device | Wio Tracker L2 |
| `display.accent` | Accent colour | `Amber`, `Orange`, `Coral`, `Violet`, `Cyan`, `Lime` | Wio Tracker L2 |
| `keyboard.type` | Type | `ABC`, `T9` | not the Wio Tracker L2; on the MeshPager X2 `QWERTY`, `Two presses` |
| `keyboard.words` | Suggestions | `Auto`, `Off`, `English`, `Polski` | Wio Tracker L2, MeshPager X2 |
| `keyboard.alphabet` | Alphabet | `Latin`, `Cyrillic`, `Greek` |  |
| `keyboard.additional` | Additional | `Latin`, `Cyrillic`, `Greek` |  |
| `keyboard.cardkb` | CardKB | `Full`, `Compact` | with a CardKB connector |
| `keyboard.cyrillic` | Cyrillic keys | `Russian`, `Ukrainian`, `Phonetic` | with a CardKB connector, Cardputer ADV |
| `keyboard.alt` | Fn letters | `Auto`, `Off`, `Accents`, or a language as Settings names it | with a CardKB connector; on the Cardputer ADV it is Alt letters |
| `chats.dm` | Direct messages | `All`, `Favourites` |  |
| `chats.channels` | Channels | `All`, `Favourites` |  |
| `chats.rooms` | Rooms | `All`, `Favourites` |  |
| `channels.favourite` | Favourite channels | channel names, or `none` |  |
| `contacts.favourite` | Favourite contacts | contact names, or `none` |  |
| `radio.powersave` | RX power save | `Off`, `On`, `Max` |  |
| `radio.auto.power` | Auto power | on / off |  |
| `gps` | GPS | on / off | with a GPS |
| `share` | Live share | on / off |  |
| `bluetooth` | Bluetooth | on / off | with Bluetooth |
| `sound` | Sound | `On`, `Off`, `Auto` | with a buzzer or speaker |
| `wifi` | WiFi | on / off | Wio Tracker L2 |
| `wifi.networks` | Saved networks | names; one left out is forgotten | Wio Tracker L2 |
| `wifi.add` | Add a network | `Home,password` | Wio Tracker L2 |
| `storage.usb.ask` | Ask when plugged in | on / off | Wio Tracker L2, MeshPager X2 |
| `home.field1` | Field 1 | `None`, `Battery (V)`, `Battery (%)`, `Temperature`, `Humidity`, `Pressure`, `Position`, `Altitude (sensor)`, `Altitude (GPS)`, `Sunrise`, `Sunset`, `Light`, `CO2`, `Contacts`, `Unread`, `Satellites` |  |
| `home.field2` | Field 2 | as `home.field1` |  |
| `home.field3` | Field 3 | as `home.field1` |  |
| `home.fav1` | Favourite 1 | a channel's or a contact's name, or `none` |  |
| `home.fav2` | Favourite 2 | a channel's or a contact's name, or `none` |  |
| `home.fav3` | Favourite 3 | a channel's or a contact's name, or `none` |  |
| `home.fav4` | Favourite 4 | a channel's or a contact's name, or `none` |  |
| `home.fav5` | Favourite 5 | a channel's or a contact's name, or `none` |  |
| `home.fav6` | Favourite 6 | a channel's or a contact's name, or `none` |  |
