"""
Chats: the conversations the device keeps, and a message sent from here --
the same as the Solo site's Chats page. Through the console's "hist" and
"send" (Solo 2.4; firmware: ui-core/SettingsCli.h), so what is read is the
device's own history: what the phone app hasn't fetched yet stays for it.
"""

import re
import sys
import time

import config
import draw
from companion import Cli, DeviceError, connect
from draw import wrap

MAX_BYTES = 140   # fits the console's frame and a channel post with the sender's name
MAX_CONVS = 40
KINDS = {"dm": "direct message", "ch": "channel", "rm": "room server"}


def conv_id(v):
    return f"{v['kind']} {v['id']}"


def read_list(cli):
    """The conversations with messages in them, the newest first."""
    out = []
    for k in range(MAX_CONVS):
        r = cli.get(f"hist list {k}")
        if r == "end":
            break
        f = r.split("|")   # a "|" may be in the name
        if len(f) >= 6:
            out.append({"kind": f[0], "id": f[1], "name": "|".join(f[2:-3]), "count": int(f[-3]), "unread": int(f[-2]), "ts": int(f[-1])})
    return out


def read_msg(cli, v, j):
    """(how many there are, message j counted from the newest or None), its text whole."""
    ask = f"hist {conv_id(v)} {j}"
    r = cli.dev_bytes(ask)
    m = re.match(rb"> (\d+)\|(\d+)\|([io])(\d)\|(\d+)\|(.*)$", r, re.S)
    if not m:
        n = re.match(rb"> (\d+)\|none", r)
        if not n:
            raise DeviceError(r.decode(errors="replace") or "no reply", "cli")
        return int(n[1]), None
    text, total = m[6], int(m[5])
    while len(text) < total:   # the rest, from where the frame cut it
        more = re.match(rb"> \d+\|\d+\|[io]\d\|\d+\|(.*)$", cli.dev_bytes(f"{ask} {len(text)}"), re.S)
        if not more or not more[1]:
            break
        text += more[1]
    return int(m[1]), {"ts": int(m[2]), "out": m[3] == b"o", "ack": int(m[4]), "text": text.decode(errors="replace")}


def read_thread(cli, v, n, start=0):
    """(how many there are, up to n messages from the start-th newest on, the newest first)."""
    out, count = [], 0
    for j in range(start, start + n):
        count, m = read_msg(cli, v, j)
        if m is None:
            break
        out.append(m)
        if j + 1 >= count:
            break
    return count, out


def mark_read(cli, v):
    if v.get("unread"):
        cli.put(f"hist read {conv_id(v)}")
        v["unread"] = 0


def send(cli, v, text):
    text = " ".join(text.split("\n")).strip()
    if not text:
        raise DeviceError("nothing to send", "cli")
    if len(text.encode()) > MAX_BYTES:
        raise DeviceError(f"too long: {len(text.encode())} bytes, {MAX_BYTES} at most", "cli")
    r = cli.run(f"send {conv_id(v)} {text}")
    if r != "OK":
        raise DeviceError(re.sub(r"^Error,?\s*", "", r) or "not sent", "cli")


def places(dev):
    """Whom one can write to: the channels, then the people and room servers among the contacts."""
    out = []
    for i in range(256):
        try:
            f = dev.ask(bytes([config.CMD_GET_CHANNEL, i]), config.RESP_CHANNEL_INFO)
        except DeviceError as e:
            if e.code != config.ERR_NOT_FOUND:
                raise
            break
        name = config.cstr(f[2:34])
        if name:
            out.append({"kind": "ch", "id": str(i), "name": name, "count": 0, "unread": 0, "ts": 0})
    people = [{"kind": "rm" if f[32] == 3 else "dm", "id": f[:4].hex(), "name": config.cstr(f[99:131]) or f[:4].hex(),
               "count": 0, "unread": 0, "ts": 0} for f in config.get_contacts(dev) if f[32] in (1, 3)]
    return out + sorted(people, key=lambda v: v["name"].lower())


def split_author(v, m):
    """(who, the text): a channel's and a room's messages begin with their author's name."""
    if v["kind"] == "ch" or (v["kind"] == "rm" and not m["out"]):
        who, colon, text = m["text"].partition(": ")
        if colon and 0 < len(who) < 40:
            return "" if m["out"] else who, text
    return "" if m["out"] else v["name"], m["text"]


def ack(v, m):
    """How a message sent went, as the device shows it: a channel's is only heard repeated, or not."""
    if not m["out"]:
        return ""
    if v["kind"] == "ch":
        return "repeated ✓" if m["ack"] == 2 else ""
    return ("", "sending", "delivered ✓", "not delivered")[m["ack"] & 3]


def when(ts, day=True):
    if ts < 1_000_000_000:
        return ""   # sent or received before the device knew the time
    t, now = time.localtime(ts), time.localtime()
    return time.strftime("%H:%M" if t[:3] == now[:3] or not day else "%d.%m %H:%M" if t[0] == now[0] else "%d.%m.%Y %H:%M", t)


def lines(v, msgs, cols):
    """Messages (the oldest first) as they are shown: the others' on the left, one's own on the right."""
    out, last = [], None
    most = max(16, min(cols - 2, max(30, cols * 3 // 4)))
    for m in msgs:
        who, text = split_author(v, m)
        about = "  ".join(filter(None, [when(m["ts"]), ack(v, m)]))
        text = wrap(draw.clean(text), most - 2)
        if m["out"]:
            wide = max([draw.width(s) for s in text] + [draw.width(about)])
            left = " " * max(0, cols - wide - 3)
            bad = m["ack"] == 3 and v["kind"] != "ch"
            out += ["", *(left + draw.paint(draw.pad(s, wide), draw.WHITE) + draw.paint(" ▐", draw.AMBER) for s in text),
                    left + draw.paint(draw.pad(about, wide), draw.RED if bad else draw.DIM) + draw.paint(" ▐", draw.AMBER)]
            last = None
        else:
            out.append("")
            if v["kind"] != "dm" and who != last:
                out.append(draw.paint(" ▌ ", draw.FAINT) + draw.paint(draw.clean(who), draw.BLUE, bold=True))
            out += [draw.paint(" ▌ ", draw.FAINT) + s for s in text]
            out.append(draw.paint(" ▌ ", draw.FAINT) + draw.paint(about, draw.DIM))
            last = who
    return out[1:]


# ── The commands ──────────────────────────────────────────────────────────────
def find(dev, cli, who):
    """A conversation by its name (whole, large and small letters the same) or "ch 3" / "dm a1b2c3d4"; exits without
    exactly one: a message isn't sent to a guess."""
    found = {conv_id(v): v for v in places(dev)}
    found.update({conv_id(v): v for v in read_list(cli)})
    if who.lower() in found:
        return found[who.lower()]
    for same in (lambda n: n == who, lambda n: n.lower() == who.lower()):
        got = [v for v in found.values() if same(v["name"])]
        if len(got) == 1:
            return got[0]
        if got:
            sys.exit(f"More than one {who}: " + ", ".join(f'"{conv_id(v)}" ({KINDS[v["kind"]]})' for v in got) + ". Name it so.")
    near = [v["name"] for v in found.values() if who.lower() in v["name"].lower()]
    sys.exit(f"No {who} on the device." + (f" Is it {', '.join(near[:5])}?" if near else ""))


def run(args, fn):
    dev, _ = connect(args.port)
    with dev:
        try:
            return fn(dev, Cli(dev))
        except DeviceError as e:
            sys.exit("Chats need Solo 2.4 or newer." if "nknown command" in str(e) else f"error: {e}")


def cmd_chats(args):
    def go(dev, cli):
        if not args.who:
            got = read_list(cli)
            for v in got:
                print(f"{conv_id(v):<12} {draw.pad(draw.clean(v['name']), 26)} {v['count']:>4}  {when(v['ts']):<16}"
                      + (f"  {v['unread']} new" if v["unread"] else ""))
            if not got:
                print("No conversations yet.")
            return
        v = find(dev, cli, args.who)
        _, msgs = read_thread(cli, v, args.count)
        for m in reversed(msgs):
            who, text = split_author(v, m)
            print(f"{when(m['ts']):<16}  {'Me' if m['out'] else draw.clean(who)}: {draw.clean(text)}" + (f"  ({ack(v, m)})" if ack(v, m) else ""))
        if not msgs:
            print("No messages.")
        mark_read(cli, v)
    run(args, go)


def cmd_send(args):
    def go(dev, cli):
        v = find(dev, cli, args.who)
        send(cli, v, " ".join(args.text))
        print(f"Sent to {draw.clean(v['name'])} ({KINDS[v['kind']]}).")
    run(args, go)
