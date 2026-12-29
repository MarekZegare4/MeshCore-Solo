# Messages

Messages holds three lists: **Channels**, **Direct** messages and **Rooms**.
Unread counts show on each conversation, on the list and on the home screen.

> [!NOTE]
> **Wio Tracker L2:** one screen with all three as sections; tap a section
> title to fold it. **New** in the header starts a conversation with any
> contact.
>
> **MeshPager X2:** tabs, changed with **Left / Right**: **All**,
> **Channels**, **Direct**, **Rooms** and **New** (only what is unread). All
> and New have the newest conversation first. A new message, a new channel,
> **Read all** and favourites only are in the options: **Up** past the tabs.

## Reading

Open a conversation to see its history as chat bubbles: yours on the right,
received ones on the left, newest at the bottom. Each bubble shows its age
and a small hop count: on a received message, how many repeaters it came
through; on your own, how many repeaters were heard passing it on. In
channels and rooms it also names the sender.

A conversation with unread messages opens on the first of them, under a
**New** line, so you read down to the newest. With nothing unread it opens
at the newest. Where the messages survive a restart (**Keep messages** on, or
the Wio Tracker L2 with an SD card), so does what is unread. The phone app
connecting marks as read the messages it takes over; those left unread from
before a restart it was never given, so they stay unread until you open them.

**Enter** on a message opens it full screen; **Left / Right** there pages to the
older and newer one.

**Hold Enter** on a message for its options:

- **Reply**: starts a message addressed to the sender (`@[name]`).
- **Send again**, **Edit and send** on your own message: sends the same text
  once more, or opens the keyboard with it to change first (Back returns to
  the conversation). For a long message that didn't get through, with no
  need to type it again.
- **Navigate**, **Save waypoint**, **Set as target**: when the message
  contains a location (see [Navigation](./navigation.md)).
- **Path** on a received message: the repeaters it came through.
  **Relayed by** on your own channel post: the repeaters heard repeating it.
- **Show route**: when the message has a route written in it, such as a
  bot's `!path` reply (`3f:a1:c8`, see [Remote bot](./tools.md#remote-bot)).
  It draws the route on a small map: you, each repeater numbered in order,
  and the sender, with how many of the hops could be placed (a repeater
  needs a position). In a direct message the route starts from you, because
  it's the way your message went; on a channel it's someone else's, so it
  doesn't. **Back** closes it.

> [!NOTE]
> **Wio Tracker L2:** hold a bubble. The card shows when it was sent, the hop
> count, the path as a diagram (on your own DM whether it was delivered), and
> **Reply** / **Set target**, or **Send again** / **Edit** on your own, plus **Route**
> when the message has a route in it: the nodes map opens with the route drawn
> and its hops numbered, and the names along the bottom; **Done** goes back to
> the conversation.

### How much is kept

The device keeps the newest 48 channel messages and 32 direct messages, all
conversations together. When a busy conversation pushes out messages you
haven't read, its unread count gets a **+** (for example `48+`).

> [!NOTE]
> **Wio Tracker L2:** 256 channel and 128 direct messages in memory, and with
> an SD card every conversation is also saved to the card (100 to 2000
> messages each, Settings › Storage). The history survives a reboot and
> scrolls back through everything on the card. **Delete after** (Settings ›
> Messages, off by default) takes messages older than 7, 30 or 90 days off the
> card.

> [!NOTE]
> **[Some boards](./hardware.md#features-only-some-boards-have)**, the Wio Tracker L1 among them: with
> **Keep messages** on (Settings › Messages, off by default) messages are also saved on the flash, 500, 1000 or 2500 in total:
> two thirds for channels, one third for direct messages and rooms. The newest
> come back after a power-off. Scrolling past the oldest message of a
> conversation goes on to the saved ones, twelve at a time; **Back** returns
> to the newest.
> The flash is shared with the contacts, channels and settings, and room for
> all of them at their most is always kept: where the flash is small (the
> Heltec T1's 100 KB beside up to 350 contacts) fewer messages fit than the
> limit, the oldest going first. Planned routes and the saved trail share
> that room too, and are refused with **No room on flash** when it's gone.
>
> Messages are saved within a minute of arriving, or sooner in a burst.
> Cutting the power (the L1's switch, a pulled cable) can lose that last
> minute; hibernating and the low-battery shutdown save first.
>
> The other boards have no room for it: an nRF52 without a flash chip has
> only the 28 KB that holds its contacts.

## Writing

Open a conversation and choose **+ Send** (or Enter at the bottom of the
history). Pick a quick message or **Custom message** for the keyboard.

- **Quick messages**: ten of your own, edited in Settings › Messages, or
  typed on a computer in the [configurator](./configurator.md).
- If a message can't be sent, you stay where you were: the keyboard keeps
  the text (its label reads **Not sent**), so you can send it again.
- **Placeholders** fill in live data when the message is sent:
  `{loc}` (your GPS position), `{time}`, `{batt}`, and the readings of any
  sensor the device has: `{temp}`, `{hum}`, `{pres}`, `{alt}`, `{lux}`,
  `{dist}`, `{co2}`.
- **How much is left:** a message holds 160 bytes, less what the send adds
  (a channel post carries your name and ": "). Within the last 40 the
  keyboard shows the bytes left, counting placeholders as they will be
  filled in. An accented or Cyrillic letter takes two bytes. The keyboard
  stops taking letters at the limit.

> [!NOTE]
> **Wio Tracker L2:** the compose bar sits under the conversation; its **+**
> opens quick messages and placeholders. Quick messages are edited in
> Settings › Messages & contacts.

### The keyboard

The on-screen keyboard is a letter grid (or a phone-style T9 keypad, Settings ›
Keyboard › Layout).

#### Moving the cursor

While you type, a line under the text marks where the next letter goes. To
fix something earlier in the message, press **Up** from the top row of keys.
The cursor turns into a block on the letter it stands before, the keys stay
on screen without a selection, and the bottom row shows what the arrows do
now (`<> char  ^v word`):

| Key | Does |
| --- | ---- |
| **Left / Right** | Moves one letter |
| **Up** | Back to the start of the word (the one before, if already there) |
| **Down** | On to the end of the word (the next one, if already there) |
| **Hold Enter** | Deletes the letter before the cursor |
| **Enter**, **Back** | Back to the keys; typing carries on at the cursor |

Up at the very start of the text goes to the bottom row of keys, and Down at
the very end goes back to the top row. So if you pressed Up by mistake, one
Down returns you where you were. The text never shifts around the cursor:
what you see is what will be sent.

Accented letters don't need a language setting: **hold Enter** on the base
letter and pick from its variants, for example `a` → `á à â ä å ą…`, `z` →
`ź ż ž`. This covers Polish, Czech, German, French, Spanish, Nordic, Baltic,
Croatian, Turkish and the other European languages written in Latin, with Azeri
and Esperanto. (Not in the T9 layout.)

Settings › Keyboard picks two scripts, **Main** and **Additional**, from Latin,
Cyrillic and Greek; the keyboard's **#@/abc** key cycles between them and
symbols. The Ukrainian, Belarusian, Serbian, Macedonian, Kazakh, Kyrgyz, Tatar,
Mongolian and Tajik letters, and the accented Greek ones, are variants of a
letter too: hold Enter on `и` for `і ї`, on `г` for `ґ`, on `н` for `ң`. Received messages in any of these scripts display
correctly whatever the keyboard is set to. A CardKB or the Cardputer ADV's keyboard
types them too: [Cyrillic and Greek on Latin keys](./hardware.md#cyrillic-and-greek-on-latin-keys).

> [!NOTE]
> **Wio Tracker L2:** a phone-style keyboard. Hold a key for its accents and
> slide along them, letting go on the one you want; the one you picked last
> is under your finger next time, so holding and letting go types it again. Tap shift
> twice quickly for caps lock (the key turns solid; tap it again to end it).
> Hold backspace: letters go first, then whole words. The globe key switches
> between the two alphabets. **1#** opens digits and
> symbols; **#+=** there opens a second page with brackets `[ ] { } < >`,
> `` \ | ~ ^ ` $ `` and a few more (`£ ¥ § ° ± × ÷ • … « » –`).

On the Wio Tracker L2 and the MeshPager X2 up to three **words are offered**
over the keys as you write a message, a quick message or a reply of the bot's:
tap one, or on the X2 go **Up** from the top row and press **OK**. Plain
letters are enough: "dzie" offers "dzień". The words are the common ones of
the menus' language, English or Polish (another: Settings › Keyboard ›
Suggestions, where they can also be turned off), and your own: names of
contacts and channels, and words from messages you sent that are still in
memory. Nothing is stored for it, and nothing leaves the device.
A word missing or wrong? The lists are plain text files
[anyone can correct](./developer/words.md).

## Channels

**Hold Enter** on a channel for its options:

| Option | Does |
| ------ | ---- |
| Mark all read | Clears its unread count |
| Notif, Melody | Its own notification and sound, instead of the global ones, see [Sound for one conversation](#sound-for-one-conversation) |
| Fav | Marks it as a favourite (shared with the app) |
| Save | With Keep messages on (the boards that have it): whether its new messages go on the flash. Off for a busy channel you only read live, so it leaves the room to the others; what's already saved stays until the limit or Delete after removes it |
| Scope | The region its messages are tagged with: **Default** follows the list's default, `*` sends none; the list is in Settings › Radio › Scope |
| Pin to dial | Puts it on the Favourites page |
| Edit | Renames it or changes its secret |
| QR code | The channel as a code the phone app scans, so someone beside you can join it. It holds the channel's key: whoever scans it can read the channel |
| Delete | Asks what goes, see [Deleting a conversation](#deleting-a-conversation) |

The order of the list is in Settings › Contacts › **Channel order**: as the
channels were added (Slots), the one with the newest message first (Newest),
or by name. Favourites stay on top while **Favourites first** is on.

**+ Add channel** at the end of the list adds:

- **Public**: the default public channel, if you deleted it.
- **Hashtag**: a topic such as `#hiking`. Anyone who types the same topic
  joins the same channel.
- **Private**: a name and a secret, typed as a passphrase or as the 32-digit
  hex key (the format of channel QR codes).

> [!NOTE]
> **Wio Tracker L2:** hold a channel, or tap ⚙ in an open channel, for its
> options.

## Sound for one conversation

**Notif** in a contact's or a channel's options (**Alerts** on the L2):

| Choice | Sounds |
| ------ | ------ |
| Default | As Settings › Sound says |
| Off (Muted) | Never |
| On (Always) | Over a mute and the quiet hours too |
| Until read | As On, and again every 5 seconds until someone presses a key or touches the screen, or an app reads the message. After 5 minutes once a minute. For a device left by a window, for messages that mustn't be missed |

The key does what it always does, and the message stays unread until you open
it. A restart ends the repeating. Rooms have no choice of their own.

## Direct messages

**Hold Enter** on a contact: Mark as read, Notif, Melody, Fav, Pin to dial,
Delete, Find….
**Fav** is the star shared with the app and sorts favourites to the top;
**Pin to dial** only puts the contact on the Favourites page.
**Find…** lists only the contacts with a part of a name, favourites or not, as
[in Nodes](./contacts.md#nearby-nodes); **Back** ends it. With nothing on the list,
**Hold Enter** opens it at once.

> [!NOTE]
> **Wio Tracker L2:** the magnifier over the list of **New message**.

## Rooms

Opening a room logs in first. You type the password once (empty if the room
has none); it's saved on the device, including passwords set from the app,
so the next time it logs in without asking. A wrong password is forgotten and
you're asked again. **Hold Enter** on a room offers **Login…**, **Logout**,
**Delete** and **Find…**.

## Deleting a conversation

**Delete** in the options of a contact, a room or a channel asks what goes:

| Choice | Does |
| ------ | ---- |
| Messages only | Empties the conversation; the contact, room or channel stays |
| Contact only / Channel only | Removes it; its messages stay saved, and come back when you add it again |
| Both | Removes it and its messages |

Deleted messages are gone from memory and from the flash or the SD card, and
can't be brought back. What the phone app has already fetched stays in the
app, and a contact or channel deleted from the app leaves its messages on the
device.

On a flash that is full, **Not deleted: storage full** means that the contact
or channel is still there, and some of its saved messages may be too: they are
written anew without that conversation, which needs a little room. Try again
after deleting a route or the saved trail.

> [!NOTE]
> **Wio Tracker L2:** the bin in the options of a chat (hold it in the list,
> or ⚙ in the open one), or **Delete contact** on a node's card.
