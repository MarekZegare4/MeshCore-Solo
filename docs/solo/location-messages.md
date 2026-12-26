# Location messages

How Solo puts a position into an ordinary MeshCore text message, so that
another firmware or app can send and read the same. There is no new packet
type: everything below is plain text in a direct message or a channel post,
readable as it is on a device or app that knows none of it.

## Coordinates

Decimal degrees, latitude then longitude, a comma between them, no space:

```
50.06143,19.93658
```

- **Sent** with 5 decimals (about 1 m), `-` for south and west, no `+`.
- **Read** with any number of decimals, but at least one decimal point (so
  "5,6" in ordinary text is not a position), a space allowed on either side of
  the comma, latitude within ±90 and longitude within ±180. The first such pair
  in the text counts.

## The types

What can go as [MECP](#mecp), the format other mesh apps speak too, goes as
MECP; only the live position keeps Solo's own tag, as it goes every few minutes
and in an MECP app each would be a message. Solo's earlier tags are still read.

| Meaning | Sent as | Also read |
| --- | --- | --- |
| A place to save: a waypoint shared from one device to another | `MECP/3/C08 50.06143,19.93658 Hut` | `[WAY]50.06143,19.93658 Hut` |
| The sender's own position now, for following them on a map (Live share) | `[LOC]50.06143,19.93658` | `MECP/3/P05 50.06143,19.93658` |
| The sender's position once, to a conversation picked | `MECP/3/P05 50.06143,19.93658` | `[LOC]...` |
| A call for help with the sender's position | `MECP/0/B01 P05 50.06143,19.93658 212m @1432` | `[SOS] 50.06143,19.93658 212m 14:32` |
| That call for help is over: the sender is OK | `MECP/3/B03` | |

`[WAY]` and `[LOC]` may be anywhere in the text; `[SOS]` and `MECP/` only at
its start (after the sender's name in a channel post).

A coordinate pair with no tag (as the `{loc}` placeholder writes it into any
message) works too: on the receiving device the message's menu offers Save
waypoint and Navigate, as for `[WAY]`, only without a label.

### A waypoint

```
MECP/3/C08 <lat>,<lon> <label>      sent (C08: Rendezvous at)
[WAY]<lat>,<lon> <label>            read too
```

The label is the rest of the text after the coordinates, trailing spaces
trimmed; it may be empty. Solo stores up to 11 bytes of it (UTF-8, cut on a
whole character). The receiver offers to save the point; nothing moves on its
own.

### `[LOC]` — live position

```
[LOC]<lat>,<lon>             in a channel post
[LOC]<lat>,<lon> <name>      in a direct message
```

A channel post already starts with the sender's name ("Anna: [LOC]..."), as
MeshCore puts it there; a direct message has no name in its text, so the
sender adds its own after the coordinates. Only an explicit `[LOC]` moves the
sender's pin: a bare pair of numbers does not.

What Solo does with them:

- **Sending (Live share):** to one channel or one contact. The first position
  goes out at once; after that one goes when the sender has moved at least
  50 / 100 / 250 / 500 m *and* at least 30 s / 1 / 2 / 5 min have passed since
  the last one, plus an optional heartbeat every 5 or 15 min while standing
  still. A share always ends by itself after 1 / 2 / 4 / 8 / 12 h. (All of
  these are settings.)
- **Receiving:** up to 16 people followed at once, on the map, in the Live
  list and as a target to navigate to. A position is dropped 20 minutes after
  its last update. One from a contact (a direct message, the sender known by
  its key) counts as verified; one read from a channel post is matched by the
  name in front of it only.

### A call for help (SOS)

```
MECP/0/B01 P05 <lat>,<lon> <the sender's text, its placeholders filled>
MECP/0/B01 <the sender's text>                  without a position
```

A MAYDAY distress beacon (B01) at GPS coordinates (P05). The position is in
the header, so a receiver needs nothing else; the text after it is the
sender's own, set in its settings. Solo's placeholders are `{loc}` (nothing
for a fix, as the position is already there; "last fix 12min ago" for an old
one, "no GPS" without one), `{alt}` ("212m"), `{time}` ("@1432", MECP's time)
and `{batt}` ("18%").

It goes to the channels and contacts chosen beforehand, again every so often
(12 sends at most) until someone replies with the agreed acknowledgement word,
or an MECP acknowledgement (B02), or the sender stops it. Stopping one that
went out sends `MECP/3/B03` (cancel beacon: the sender is OK) to the same
places; a receiver then takes that SOS off its map. Otherwise a receiver keeps
an SOS on its map for 24 hours.

A trial (**Test SOS**) goes to the same places as a routine message with "This
is a test" (D02), and says so in words for apps that don't read MECP. It isn't an
SOS to a receiver; with a position it's a position share:

```
MECP/3/D02 P05 <lat>,<lon> SOS test <the sender's text>
```

Read too: Solo's earlier `[SOS] <text>`, the first coordinate pair after the
tag being the position.

## MECP

Solo also reads [MECP](https://github.com/mecp-org/MECP), the Mesh Emergency
Communication Protocol several other mesh apps speak:
`MECP/<severity>/<codes> <freetext>`, e.g. `MECP/0/M01 M07 P05 2pax 48.6520,20.1305`.
Severity 0 MAYDAY, 1 URGENT, 2 SAFETY, 3 ROUTINE; each code a letter and two
digits (M01 Injury, P05 At GPS coordinates, B01 Distress beacon ...).

- **Shown** in words: "MAYDAY: Injury, Fracture / immobile, At GPS coordinates
  - 2pax 48.6520,20.1305". A code not in Solo's table yet is shown as sent. On
  the L2 a MAYDAY or URGENT bubble is outlined red.
- **An SOS**: a distress beacon (B01) at any severity, or a MAYDAY that isn't a
  drill or test (D01, D02). The coordinate pair after the codes is the position.
- **An SOS acknowledged** (B02): an answer to Solo's own SOS, as the ACK word.
- **An SOS called off** (B03): the sender's SOS leaves the map. As MECP says
  (ADR 0005), it's only a claim: on a channel anyone can send one, so it ends
  only an SOS from the same sender (the same key in a direct message, the same
  name in a channel).
- **A waypoint**: C08 (Rendezvous at) with a coordinate pair; the rest of the
  text is its label.
- **A position share**: any other with P05 (At GPS coordinates) and a coordinate
  pair, as for `[LOC]`.

What Solo sends is in [the types](#the-types). The coder and decoder are
`lib/mecp` (`mecp.h`; the English texts in `mecp_text.h`, from MECP's
`languages/en.json`, CC BY 4.0).

The code: `examples/companion_radio/GeoUtils.h` (formats and parsing),
`ui-core/LiveShareEngine.h` (Live share), `ui-core/SosEngine.h` (SOS).
