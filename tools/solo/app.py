"""
The menus: `solo` started by itself. Everything the commands do, gone through
with the arrow keys, and drawn where a picture says more: trails and routes on
their map, the nodes around, melodies, the device's own screen, live.

Each screen is a method that draws a frame, takes a key and goes on till Esc;
the work itself is the commands' (config.py, route.py, trail.py ...). What
those print and ask comes here through say.py.
"""

import contextlib
import io
import math
import os
import re
import shlex
import struct
import sys
import time
import webbrowser
from argparse import Namespace
from datetime import datetime
from pathlib import Path

import ble
import companion
import config
import draw
import langpack
import place
import radio
import route
import say
import screenshot
import sim
import trail
from companion import PORT_GONE, Cli, DeviceError
from draw import AMBER, BLUE, DIM, FAINT, GREEN, RED, WHITE, clean, clip, pad, paint, width, wrap
from term import Paste, Term
from views import Views
from window import hint_spots

GONE = (DeviceError,) + PORT_GONE
KINDS = {1: ("●", GREEN, "companion"), 2: ("▲", AMBER, "repeater"), 3: ("■", BLUE, "room"), 4: ("◆", WHITE, "sensor")}


class Teller(say.Teller):
    """What a job says, drawn (App.job)."""

    def __init__(self, app):
        self.app = app

    def progress(self, text, n=0, of=0):
        self.app.show_progress(text, n, of)

    def done(self):
        self.app.show_progress("", 0, 0)

    def can_ask(self):
        return True

    def secret(self, question):
        return self.app.ask(question, secret=True) or ""

    def confirm(self, question):
        return self.app.confirm(question)


class App(Views):
    def __init__(self, port=None, t=None):
        self.port = port
        self.t = t or Term()   # or a window.Window
        self.dev = self.info = None
        self.about = {}
        self.picture = None
        self.beside = None   # a list's side's picture, in it (as draw()'s)
        self.job_title = ""
        self.job_out = None
        self.last_folder = None
        self.sim = None   # the simulated device running here

    # ── The frame every screen has ────────────────────────────────────────────
    def body_size(self):
        cols, rows = self.t.size()
        return cols, max(1, rows - 4)

    def draw(self, title, body, hints, cursor=None, picture=None, spots=(), more=()):
        """title over the body (its lines), the keys below. cursor: (column, line) in the body.
        picture: (column, line, columns, lines, (w, h, rgb)) over spaces in it.
        spots: (column, line, columns, lines, key) each, what a click there gives in a window.
        more: lines of keys (as hints) above the last one."""
        cols, rows = self.t.size()
        head = paint(" ▌SOLO▐ ", AMBER, bold=True) + (paint(clean(title), WHITE, bold=True) if title else "")
        on = clean(self.about.get("name", "")) if self.dev else "no device"
        right = paint("■ ", GREEN if self.dev else FAINT) + paint(on, DIM) + " "
        room = cols - width(right)
        lines = [pad(head, room) + right, paint("─" * cols, FAINT)]
        lines += body[:rows - 4 - len(more)]
        lines += [""] * (rows - 2 - len(more) - len(lines))
        lines += [hint_line(h) for h in more]
        lines.append(paint("─" * cols, FAINT))
        hints = list(hints)
        while len(hints) > 1 and sum(width(k) + width(what) + 4 for k, what in hints) > cols:
            del hints[-2]   # too narrow for all of them: the way back stays
        lines.append(hint_line(hints))
        spots = [(s[0], s[1] + 2, *s[2:]) for s in spots if s[1] < rows - 4]
        for i, h in enumerate([*more, [], hints]):   # [] is the line between
            spots += hint_spots(h, rows - 2 - len(more) + i)
        self.t.title(on if self.dev else "")
        self.t.frame(lines, (cursor[0], cursor[1] + 2) if cursor else None,
                     (picture[0], picture[1] + 2, *picture[2:]) if picture else None,
                     spots)

    def columns(self, left, right, wide):
        """Two bodies side by side, the left one `wide` columns."""
        n = max(len(left), len(right))
        left, right = left + [""] * (n - len(left)), right + [""] * (n - len(right))
        return [pad(a, wide) + b for a, b in zip(left, right)]

    # ── A list to go through ──────────────────────────────────────────────────
    def list(self, title, rows, at=0, keys=(), side=None, hints=(), enter="open", wait=None, idle=None, head=(), empty="Nothing here.", esc="back"):
        """rows: (label, detail) each, or a string for a heading. Gives ("enter" or one of `keys` or a
        Paste, the row's number); (None, row) at Esc. side(row, cols, rows): a picture beside it.
        idle(): called every `wait` s; true: ("idle", row)."""
        can = [i for i, r in enumerate(rows) if not isinstance(r, str)]
        at = min(can, key=lambda i: abs(i - at)) if can else 0
        top = 0
        while True:
            cols, high = self.body_size()
            both = side and cols >= 90
            labels = max([width(rows[i][0]) for i in can] or [10])
            wide = min(max(labels + max([width(rows[i][1]) for i in can] or [0]) + 8, 34), cols // 2 if both else cols)
            room = high - len(head)
            top = max(0, min(top, len(rows) - room))
            first = at - 1 if at and isinstance(rows[at - 1], str) else at
            top = first if first < top else at - room + 1 if at >= top + room else top
            where = []
            out = list_lines(rows, at, top, room, wide, min(labels, wide - 10), where)
            if not can:
                out = ["", "  " + paint(empty, DIM)]
            self.beside = None
            if both:
                out = self.columns(out, side(at, cols - wide - 2, room) if can else [], wide + 2)
            self.draw(title, list(head) + out,
                      ([("↑↓", "choose"), ("Enter", enter)] if can and enter else []) + [h for h in hints if can or h[0] not in ("D", "E")] + ([("Esc", esc)] if esc else []),
                      picture=(wide + 2 + self.beside[0], len(head) + self.beside[1], *self.beside[2:]) if self.beside else None,
                      spots=[(1, len(head) + line, wide - 2, 1, ("row", i)) for line, i in where] if can else ())
            k = self.t.key(wait)
            if isinstance(k, tuple) and k[0] == "row":   # a click: takes the row, one more on it opens; a box is ticked at once
                was, at = at, k[1]
                k = " " if " " in keys else "enter" if at == was else None
                if k is None:
                    continue
            if k is None:
                if idle and idle():
                    return "idle", at
            elif isinstance(k, Paste):
                if "paste" in keys:
                    return k, at
            elif k == "esc" or (k in ("left", "back") and "left" not in keys):
                return None, at
            elif not isinstance(k, str):
                pass
            elif k in keys and (can or k not in ("enter", "d", "e")):
                return k, at
            elif not can:
                pass
            elif k in ("enter", "right"):
                if enter:
                    return "enter", at
            elif k in ("up", "down", "pgup", "pgdn", "home", "end"):
                i = can.index(at)
                i = {"up": i - 1, "down": i + 1, "pgup": max(0, i - room), "pgdn": min(len(can) - 1, i + room),
                     "home": 0, "end": -1}[k]
                at = can[i % len(can)]
            elif len(k) == 1 and k.isalnum():   # the next row beginning so
                after = [i for i in can if i > at] + [i for i in can if i <= at]
                first = lambda i: re.search(r"[^\W_]|$", draw.ESC.sub("", rows[i][0]))[0].lower()
                at = next((i for i in after if first(i) == k.lower()), at)

    # ── Asking ────────────────────────────────────────────────────────────────
    def ask(self, question, value="", secret=False, limit=0, note="", check=None):
        """A line of text; None at Esc. limit: its bytes. check(text): why it can't be, or None."""
        text, at, wrong = list(value), len(value), ""
        while True:
            cols, _ = self.body_size()
            field = max(10, min(cols - 6, 100))
            shown = "".join("•" if secret else c for c in text)
            start = 0
            while width(shown[start:at]) > field - 2:
                start += 1
            line = clip(shown[start:], field)
            used = len("".join(text).encode())
            body = ["", "  " + paint(clean(question), WHITE, bold=True), "",
                    "  " + paint("▏", AMBER) + line, "  " + paint("▔" * field, FAINT)]
            if limit:
                body.append("  " + paint(f"{used} of {limit} bytes", RED if used > limit else DIM))
            body += ["  " + paint(s, DIM) for s in note.split("\n") if s]
            if wrong:
                body += ["", "  " + paint(wrong, RED)]
            self.draw("", body, [("Enter", "take it"), ("Ctrl-U", "empty"), ("Esc", "leave it")],
                      (3 + width(shown[start:at]), 3))
            k = self.t.key()
            if k == "enter":
                s = "".join(text)
                wrong = "Too long." if limit and used > limit else (check(s) if check else None) or ""
                if not wrong:
                    return s
            elif k == "esc":
                return None
            elif isinstance(k, Paste):
                new = [c for c in k.strip().replace("\r", "\n").replace("\n", " ") if c.isprintable()]
                text[at:at] = new
                at += len(new)
            elif not isinstance(k, str):
                pass
            elif k == "back":
                if at:
                    at -= 1
                    del text[at]
            elif k == "del":
                del text[at:at + 1]
            elif k == "ctrl-u":
                text, at = [], 0
            elif k in ("left", "right", "home", "end"):
                at = {"left": max(0, at - 1), "right": min(len(text), at + 1), "home": 0, "end": len(text)}[k]
            elif len(k) == 1:
                text.insert(at, k)
                at += 1

    def confirm(self, question, yes="Yes", no="No"):
        lines = question.split("\n")
        k, at = self.list("", [(no, ""), (yes, "")], head=["", *("  " + paint(s, WHITE) for s in lines), ""], enter="choose")
        return k == "enter" and at == 1

    def note(self, title, lines, bad=False):
        """Something said, till a key; long ones scroll."""
        top = 0
        while True:
            cols, high = self.body_size()
            body = [""] + ["  " + (paint(s, RED) if bad else s) for line in lines for s in wrap(line, cols - 4)]
            top = max(0, min(top, len(body) - high))
            self.draw(title, body[top:], ([("↑↓", "scroll")] if len(body) > high else []) + [("Enter", "go on")])
            k = self.t.key()
            if k in ("up", "down"):
                top += 1 if k == "down" else -1
            elif k in ("enter", "esc", "back", "left", " ", "q"):
                return

    def choose(self, title, options, now="", note=""):
        """One of the options; None at Esc."""
        rows = [(o, "now" if o.lower() == now.lower() else "") for o in options]
        at = next((i for i, r in enumerate(rows) if r[1]), 0)
        k, at = self.list(title, rows, at, enter="choose", head=["", "  " + paint(note, DIM), ""] if note else [""])
        return options[at] if k == "enter" else None

    def tick(self, title, options, on, note="", order=False):
        """Boxes to tick; the ticked ones' list, None at Esc. order: rows can be moved, and stay in it."""
        options, on, at = list(options), set(on), 0
        while True:
            rows = [(("☑ " if o in on else "☐ ") + clean(o), "") for o in options]
            keys = [" ", "enter", "s"] + (["+", "-", "s-up", "s-down"] if order else [])
            k, at = self.list(title, rows, at, keys=keys, enter="", head=["", "  " + paint(note, DIM), ""] if note else [""],
                              hints=[("↑↓", "choose"), ("Space", "tick")] + ([("+ -", "move")] if order else []) + [("Enter", "save")])
            if k is None:
                return None
            if k in ("enter", "s"):
                return [o for o in options if o in on]
            if k == " ":
                on ^= {options[at]}
            else:
                to = at + (1 if k in ("+", "s-down") else -1)
                if 0 <= to < len(options):
                    options[at], options[to] = options[to], options[at]
                    at = to

    # ── Jobs ──────────────────────────────────────────────────────────────────
    def show_progress(self, text, n, of):
        cols, _ = self.body_size()
        body = [""]
        said = self.job_out.getvalue().replace("\r", "\n").splitlines() if self.job_out else []
        body += ["  " + clean(s) for s in said[-10:]]
        if text:
            wide = min(50, cols - 6)
            body += ["", "  " + (paint(say.bar(n, of, wide), AMBER) + f"  {100 * n // of} %" if of else paint("…", AMBER)),
                     "", "  " + paint(clean(text), DIM)]
        self.draw(self.job_title, body, [("", "please wait")])

    def job(self, title, fn, quiet=False):
        """fn() with its progress shown; its value, or None when it failed (which is said here).
        What it prints is shown at the end, unless quiet."""
        self.job_title, self.job_out = title, io.StringIO()
        value, bad = None, ""
        self.show_progress(title, 0, 0)
        try:
            with contextlib.redirect_stdout(self.job_out):
                value = fn()
        except SystemExit as e:
            bad = str(e.code) if e.code else ""
        except DeviceError as e:
            bad = str(e)
        except PORT_GONE as e:
            self.drop()
            bad = f"The device is gone: {e}"
        except OSError as e:
            bad = str(e)
        said = [clean(s) for s in self.job_out.getvalue().replace("\r", "\n").splitlines() if s.strip()]
        self.job_out = None
        if bad or (said and not quiet):
            self.note(title, said + ([""] if said and bad else []) + [paint(clean(s), RED) for s in bad.splitlines()])
        return None if bad else value if value is not None else True

    @property
    def cli(self):
        return Cli(self.dev)

    # ── The connection ────────────────────────────────────────────────────────
    def drop(self):
        with contextlib.suppress(*PORT_GONE):
            companion.hold()
        companion._held = None
        self.dev = self.info = self.picture = None
        self.about = {}

    def stop_sim(self):
        if self.sim:
            self.sim.close()
            self.sim = None

    def connect(self, port):
        if self.sim and port != self.sim.port:
            self.stop_sim()

        def go():
            dev, info = companion.connect(port)
            companion.hold(dev, info)
            self.dev, self.info = dev, info
            self.look()
        self.job("Connecting", go, quiet=True)
        if self.dev and not self.about:
            self.drop()

    def look(self):
        """What Home says of the device."""
        a = {"name": self.cli.get("get name")}
        for k, cmd in (("radio", "get radio"), ("tx", "get tx"), ("clock", "clock")):
            r = self.cli.run(cmd)
            a[k] = r[2:] if r.startswith("> ") else ""
        try:
            f = self.dev.ask(bytes([20]), 12)   # CMD_GET_BATT_AND_STORAGE
            a["mv"], a["used"], a["total"] = struct.unpack_from("<HII", f.ljust(11, b"\0"), 1)
        except DeviceError as e:
            if e.code is None:
                raise
        self.about = a
        self.shoot()

    def shoot(self):
        shot = companion.read_screen(self.dev, rle=True)
        self.picture = screenshot.to_rgb(shot) if shot else None

    def alive(self):
        """The port still there; the small screens' picture fresh."""
        if not self.dev:
            return False
        try:
            if self.dev.port.startswith(ble.PREFIX):
                if not self.dev.client.is_connected:
                    raise OSError("out of reach")
                return False   # a picture every two seconds would keep the radio busy
            if not os.path.exists(self.dev.port) and os.name != "nt":
                raise OSError("unplugged")
            if self.sim and self.sim.crashed:
                raise OSError("stopped")
            if self.picture and (self.sim or self.picture[0] * self.picture[1] <= 40000):
                self.shoot()
        except GONE:
            self.drop()
            return True
        return False

    # ── Home ──────────────────────────────────────────────────────────────────
    HOME = [("Chats", "read and write messages", "chats"),
            "Device", ("Settings", "every setting, by page", "settings"), ("Home pages", "which, in what order", "pages"),
            ("Quick messages", "ten to send with a press", "messages"), ("Melodies", "two, to write and hear", "melodies"),
            ("Clock", "set from this computer", "clock"), ("Language", "a language pack", "language"),
            ("Battery curve", "", "battery"),
            "Around",
            ("Nodes", "the contacts on a map", "nodes"), ("Trails", "recorded and saved", "trails"),
            ("Routes", "to follow on the device", "routes"), ("Waypoints", "", "waypoints"),
            "Backup", ("Save a backup", "the whole device to a file", "backup"), ("Restore a backup", "all of it or a part", "restore"),
            "Look inside", ("Live screen", "and its keys, from here", "live"), ("Console", "its commands", "console"),
            ("Radio", "MeshPager X2: its receiver, in the browser", "radio"),
            "Without a device", ("Try a device", "the firmware, simulated here", "try_device"), ("Open a GPX", "drawn, edited, sent", "gpx")]
    ALONE = ("gpx", "try_device")   # no device needed

    def home(self):
        at = 0
        tried = None   # a port that didn't work isn't tried again by itself
        while True:
            if not self.dev and self.sim and self.sim.crashed:
                went, self.sim.crashed = self.sim.crashed, None
                self.stop_sim()
                self.note("Try a device", ["The simulated device went down. Its last words:", "", *went.splitlines()[-20:]], bad=True)
            if not self.dev:
                ports = [p for p, _ in companion.find_ports()]
                if self.sim:   # let go for another that wasn't found
                    self.connect(self.sim.port)
                elif self.port or (len(ports) == 1 and ports[0] != tried):
                    tried = self.port or ports[0]
                    self.port = None
                    self.connect(tried)
                elif not ports:
                    tried = None
            rows = [r if isinstance(r, str) else (r[0], r[1]) for r in self.HOME]
            k, at = self.list("", rows, at, keys=["c", "q"], side=self.card, wait=2.0, idle=self.poll,
                              hints=[("C", "connect" if not self.dev else "another device"), ("Q", "quit")], esc="")
            if k == "c":
                self.pick_port()
            elif k in (None, "q"):
                if k == "q" or self.confirm("Leave Solo?", "Leave", "Stay"):
                    return
            elif k == "enter":
                what = self.HOME[at][2]
                if what not in self.ALONE and not self.dev:
                    self.pick_port()
                    if not self.dev:
                        continue
                try:
                    getattr(self, what)()
                    if self.dev:
                        self.look()
                except PORT_GONE as e:
                    self.drop()
                    self.note("", [f"The device is gone: {e}"], bad=True)
                except DeviceError as e:
                    self.note("", [str(e)], bad=True)

    def poll(self):
        return self.alive() if self.dev else bool(companion.find_ports())

    def pick_port(self):
        ports = companion.find_ports()
        head = [] if ports else ["", "  No device found over USB. A cable for charging only won't do, and only one", 
                                 "  program at a time can use the port: close the configurator or the app there.", ""]
        k, at = self.list("Connect", [(p, clean(what)) for p, what in ports] + [("Bluetooth", "looks for the devices around")], enter="connect", head=head)
        if k != "enter":
            return
        if at < len(ports):
            port = ports[at][0]
        else:
            self.drop()   # one connected already doesn't show itself to others
            got = self.job("Looking for devices over Bluetooth", ble.scan, quiet=True)
            if got is None:
                return
            if not got:
                self.note("Connect", ["No device found over Bluetooth.", "", "Its Bluetooth has to be on, and the phone app disconnected."])
                return
            k, at = self.list("Connect › Bluetooth", [(clean(name), f"{rssi} dBm") for _, name, rssi in got], enter="connect",
                              head=["", "  " + paint("The first time the computer asks for the device's Bluetooth PIN.", DIM), ""])
            if k != "enter":
                return
            port = ble.PREFIX + got[at][0]
        self.drop()
        self.connect(port)

    def card(self, at, cols, rows):
        """Home's right side: the device, and its screen."""
        if not self.dev:
            return ["", paint("No device", WHITE, bold=True), "", paint("Plug one in over USB:", DIM),
                    paint("it's found by itself.", DIM), "", paint("C connects over Bluetooth, or chooses", DIM), paint("among several.", DIM)]
        a = self.about
        out = ["", paint(clean(a["name"]), AMBER, bold=True), paint(clean(f"{self.info['board']}   {self.info['firmware']}"), DIM), ""]
        row = lambda what, text: out.append(paint(what.ljust(9), FAINT) + text)
        with contextlib.suppress(ValueError):
            f, bw, sf, cr = a["radio"].split(",")
            row("Radio", f"{float(f):g} MHz  BW {float(bw):g}  SF {sf}  CR {cr}" + (f"  {a['tx']} dBm" if a["tx"] and cols > 60 else ""))
        if a.get("mv"):
            row("Battery", f"{a['mv'] / 1000:.2f} V")
        if a.get("total"):
            row("Storage", paint(say.bar(a["used"], a["total"], 12), AMBER) + f"  {a['used']} of {a['total']} KB")
        if a["clock"]:
            row("Clock", clean(a["clock"].split(",")[0]))
        if self.picture and rows - len(out) > 8:
            wide, high = min(cols - 4, 100), rows - len(out) - 3
            if self.t.pictures.how:
                wide, high = self.t.pictures.fit(*self.picture[:2], wide, high)
                pic = [""] * high
                self.beside = 1, len(out) + 2, wide, high, self.picture
            else:
                pic = draw.screen(*self.picture, wide, high)
                wide = max(map(width, pic))
            out += ["", paint("╭" + "─" * wide + "╮", FAINT)] + [paint("│", FAINT) + pad(p, wide) + paint("│", FAINT) for p in pic]
            out.append(paint("╰" + "─" * wide + "╯", FAINT))
        return out

    # ── Settings ──────────────────────────────────────────────────────────────
    OWN = [("name", "Name", 31, ""), ("radio", "Radio", 31, "frequency,bandwidth,SF,CR as 869.525,250,11,5"),
           ("tx", "TX power", 4, "dBm"), ("tz.offset", "Time zone", 6, "hours from UTC, as 1 or 5:30"),
           ("pin", "Bluetooth PIN", 6, "six digits, 0 for a random one; from the next start"),
           ("ble.name", "Bluetooth name", 31, "empty: from the name; from the next start"),
           ("lat", "Fixed latitude", 12, "degrees"), ("lon", "Fixed longitude", 12, "degrees")]

    def load_settings(self):
        own = []
        for key, label, most, note in self.OWN:
            r = self.cli.run(f"get {key}")
            if r.startswith("> "):
                r = ",".join(f"{float(x):.7g}" for x in r[2:].split(",")) if key == "radio" else r[2:]   # a float there
                own.append({"key": key, "page": "Name & radio", "section": "", "label": label, "kind": "text", "max": most,
                            "value": r, "choices": [], "more": False, "note": note})
        return own + config.load_settings(self.cli)

    def settings(self):
        items = self.job("Settings", self.load_settings, quiet=True)
        at = 0
        while items and self.dev:
            pages = list(dict.fromkeys(i["page"] for i in items))
            rows = [(p, str(sum(i["page"] == p for i in items))) for p in pages]

            def inside(n, cols, high):
                return ["", *setting_lines([i for i in items if i["page"] == pages[n]], cols)][:high]
            k, at = self.list("Settings", rows, at, keys=["/"], side=inside, hints=[("/", "find")], head=[""])
            if k is None:
                return
            if k == "/":
                word = self.ask("Find a setting")
                if word:
                    items = self.settings_page(f"“{word}”", items, lambda i: all(
                        w in f"{i['key']} {i['label']} {i['page']} {i['section']}".lower() for w in word.lower().split()))
            else:
                page = pages[at]
                items = self.settings_page(page, items, lambda i: i["page"] == page)

    def settings_page(self, title, items, mine):
        """One page of them (mine(item)); the settings as they are after."""
        at = 0
        while True:
            rows, of, last = [], [], None
            for it in by_section(filter(mine, items)):
                if it["section"] and last != it["section"]:
                    rows.append(it["section"].capitalize())
                    of.append(None)
                last = it["section"]
                rows.append((it["label"], shown_value(it)))
                of.append(it)
            k, at = self.list(f"Settings › {title}", rows, at, enter="change", empty="No such setting.",
                              side=lambda n, cols, high: about_setting(of[n], cols, high))
            if k is None:
                return items
            it = of[at]
            value = self.new_value(it)
            if value is None or value == it["value"]:
                continue
            done = self.job(it["label"], lambda: self.put_setting(it, value), quiet=True)
            if not self.dev:
                return None
            if done:   # another may have changed with it
                items = self.job("Settings", self.load_settings, quiet=True) or items

    def put_setting(self, it, value):
        if it["page"] == "Name & radio" and it["key"] != "ble.name" and not value:
            raise DeviceError("it can't be empty")
        config.save_setting(self.cli, it, value)
        if it["key"] == "name":
            self.about["name"] = value

    def new_value(self, it):
        note = it["key"] + (f"\n{it['note']}" if it.get("note") else "")
        if it["kind"] == "list":
            options = list(dict.fromkeys([*it["value"], *it["choices"]]))
            if options and not it["more"]:
                return self.tick(it["label"], options, it["value"], it["key"])
            s = self.ask(it["label"], ",".join(map(config.esc_name, it["value"])), note=note + "\nnames with a comma between; empty for none")
            return None if s is None else config.split_names(s)
        if it["kind"] == "text" or not it["choices"]:
            return self.ask(it["label"], it["value"], limit=it["max"], note=note)
        if len(it["choices"]) == 2 and {c.lower() for c in it["choices"]} == {"on", "off"}:
            return next(c for c in it["choices"] if c.lower() != it["value"].lower())   # a switch: over
        if it["more"]:
            return self.ask(it["label"], it["value"], note=note)
        return self.choose(it["label"], it["choices"], it["value"], it["key"])

    # ── The device's own things ───────────────────────────────────────────────
    def pages(self):
        def read():
            try:
                return config.parse_pages(self.cli.get("pages"))
            except DeviceError as e:
                sys.exit("This device's Home is arranged on the device itself." if "nknown" in str(e) else str(e))
        got = self.job("Home pages", read, quiet=True)
        if not got:
            return
        want = self.tick("Home pages", got[0] + got[1], got[0], "The pages of the device's Home, in their order.", order=True)
        if want is not None and want != got[0]:
            self.job("Home pages", lambda: config.cmd_pages(Namespace(port=None, names=want)))

    def messages(self):
        got = self.job("Quick messages", lambda: [self.cli.get(f"get msg.{i}") for i in range(1, 11)], quiet=True)
        at = 0
        while got and self.dev:
            rows = [(f"{i:2}  {clean(m) or '–'}", "") for i, m in enumerate(got, 1)]
            k, at = self.list("Quick messages", rows, at, enter="write", keys=["d"], hints=[("D", "empty")], head=[""])
            if k is None:
                return
            text = "" if k == "d" else self.ask(f"Quick message {at + 1}", got[at], note="{loc}, {time} and {batt} fill in as it's sent.")
            if text is not None and text != got[at]:
                if self.job("Quick messages", lambda: self.cli.put(f"set msg.{at + 1} {text}".rstrip()), quiet=True):
                    got[at] = text

    def melodies(self):
        at = 0
        while self.dev:
            got = self.job("Melodies", lambda: [config.get_melody(self.cli, n) for n in (1, 2)], quiet=True)
            if not got:
                return
            rows = [(f"Melody {i}", f"{len(notes)} notes, {bpm} BPM" if notes else "empty") for i, (bpm, notes) in enumerate(got, 1)]

            def roll(n, cols, high):
                return ["", *draw.melody(got[n][1], cols), "", *wrap(config.to_rtttl(*got[n]), cols - 2)] if got[n][1] else []
            k, at = self.list("Melodies", rows, at, keys=["d", "paste"], side=roll, enter="edit", hints=[("D", "empty")], head=[""])
            if k is None:
                return
            slot = at + 1
            if k == "d":
                if self.confirm(f"Empty melody {slot}?", "Empty it"):
                    self.job("Melodies", lambda: config.cmd_melody(Namespace(port=None, slot=slot, rtttl="clear")), quiet=True)
                continue
            bpm, notes = got[at]
            if isinstance(k, Paste):
                new = self.ask_rtttl(str(k), bpm, notes)
                if not new:
                    continue
                bpm, notes, _ = new
            new = self.tune(slot, bpm, notes)
            if new:
                self.job("Melodies", lambda: self.cli.put(f"set melody.{slot} {new[0]} {config.hex_notes(new[1])}".strip()), quiet=True)

    def clock(self):
        at, said = 0, []
        while self.dev:
            got = self.job("Clock", lambda: companion.clock_lines(self.dev, self.cli), quiet=True)
            if not got:
                return
            lines, zone = got
            here = companion.zone_here()
            rows = [("Set the time from this computer", "")]
            if zone != here:
                rows.append((f"Set the time zone to {companion.zone_name(here)}", "as on this computer"))
            cols, _ = self.body_size()
            head = ["", *("  " + x for s in lines for x in wrap(s, cols - 4)), "  " + paint(f"Time zone {companion.zone_name(zone)}", DIM), ""]
            k, at = self.list("Clock", rows, at, enter="set", head=head + ["  " + paint(s, AMBER) for s in said] + ([""] if said else []), wait=1.0, idle=lambda: True)
            if k is None:
                return
            if k == "enter":
                done = self.job("Clock", (lambda: self.cli.put(f"set tz.offset {here:g}")) if at else (lambda: companion.clock_set(self.dev)), quiet=True)
                said = ["Set."] if done else []

    def battery(self):
        curve = self.job("Battery curve", lambda: (self.cli.get("get batt.curve"), self.cli.get("get batt.curve.src")), quiet=True)
        if not curve:
            return
        cols, high = self.body_size()
        if curve[0] == "builtin":
            self.note("Battery curve", ["The built-in one: nothing learnt or set yet.", "",
                                        "Settings › Power › Learn battery on the device measures its own."])
            return
        mv = [int(v) for v in curve[0].split(",")]
        chart = draw.profile([(i * 100 / (len(mv) - 1), v) for i, v in enumerate(mv)], cols - 6, min(high - 5, 18), "mV", lambda x: f"{x:.0f} %")
        self.note("Battery curve", [paint(clean(curve[1]), DIM), "", *chart])

    def language(self):
        info = self.job("Language", lambda: langpack.dev_info(self.dev), quiet=True)
        if not info:
            return
        if info["state"]:
            return self.note("Language", [langpack.describe(info)])
        langs = self.job("Language", langpack.languages, quiet=True) or []
        rows = [("English", "" if info["id"] else "now")]
        rows += [(name, ("now   " if info["code"] == c and info["id"] else "") + f"{100 * done // max(total, 1)} % translated")
                 for c, name, done, total in langs]
        rows.append(("From a file…", "a .bin pack"))
        k, at = self.list("Language", rows, enter="put on", head=["", "  " + paint(langpack.describe(info), DIM), ""])
        if k == "enter" and (at or info["id"]):
            pack = None if not at else langs[at - 1][0] if at <= len(langs) else self.pick_file("A language pack", (".bin",))
            if at and not pack:
                return
            args = Namespace(port=None, what="put" if at else "delete", pack=pack)
            self.job("Language", lambda: langpack.cmd_lang(args))

    # ── Maps ──────────────────────────────────────────────────────────────────
    def track(self, title, segs, marks=(), hints=(), said=""):
        """A track full screen; the key of `hints` that was pressed, None at Esc."""
        view, by = draw.View([p for s in segs for p in s] or [m[:2] for m in marks]), "height"
        has = {"height": sum(p[2] is not None for s in segs for p in s) > 1,
               "speed": any(v is not None for _, _, v in draw.series(segs))}
        if not has["height"]:
            by = "speed" if has["speed"] else "height"
        while True:
            cols, rows = self.body_size()
            low = max(4, min(8, rows // 4)) if has[by] and rows >= 16 else 0
            high = rows - low - 1 - bool(said)
            body = [" " + paint(draw.facts(segs), DIM)] + ([" " + paint(clean(said), AMBER)] if said else [])
            body += draw.track_map(segs, cols, high, marks, view, by)
            if low:
                body += [" " + x for x in draw.height_or_speed(segs, cols - 2, low, by)]
            both = has["height"] and has["speed"]
            self.draw(title, body, list(hints) + [("+ -", "zoom"), ("↑↓←→", "move"), ("0", "all of it")]
                      + ([("H", "speed" if by == "height" else "height")] if both else []) + [("Esc", "back")])
            k = self.t.key()
            if view.key(k, cols * 2, high * 4):
                continue
            if k == "esc":
                return None
            if k == "h" and both:
                by = "speed" if by == "height" else "height"
            elif isinstance(k, str) and any(k == ("enter" if h == "Enter" else h.lower()) for h, _ in hints):
                return k

    def trails(self):
        at = 0
        while self.dev:
            def heads():
                info = companion.trail_info(self.dev)
                if not info:
                    sys.exit("Reading trails needs Solo 2.6 or newer. On an older one: Tools › Trail › Trail file › Export\n"
                             "on the device, with `solo trail` waiting for it.")
                return [h for h in (companion.trail_head(self.dev, i) for i in range(info["slots"] + 1)) if h]
            got = self.job("Trails", heads, quiet=True)
            if got is None:
                return
            k, at = self.list("Trails", [(trail.describe(h), "") for h in got], at, enter="look at it", head=[""],
                              empty="No trails on the device.")
            if k is None:
                return
            read = self.job("Trails", lambda: (companion.trail_read(
                self.dev, got[at]["id"], lambda n, of: say.progress(f"{n} of {of} points", n, of)), trail.waypoints_of(self.dev)), quiet=True)
            if not read or read[0][0] is None:
                continue
            (points, h), wpts = read
            name = {0: "Being recorded" if h["recording"] else "On the device", 1: "Saved"}.get(h["id"], "Saved before")
            marks = [(w["lat"], w["lon"], w["name"]) for w in wpts]
            said = ""
            while k := self.track(f"Trails › {name}", trail.segments(points), marks, [("S", "save as GPX"), ("E", "make a route of it")], said):
                if k == "s":
                    path = self.job("Trails", lambda: trail.save(points, wpts, h), quiet=True)
                    said = f"Saved to {short(path)}" if path else ""
                else:
                    self.open_editor([p for s in trail.segments(points) for p in s], trail.name_of(h), marks)

    def routes(self):
        at = 0
        while self.dev:
            def read():
                info = route.dev_info(self.dev)
                return info, route.dev_list(self.dev, info)
            got = self.job("Routes", read, quiet=True)
            if not got:
                return
            info, rows = got
            k, at = self.list("Routes", [(f"{s + 1}  {clean(name) or 'Route'}", f"{draw.dist(m)}  {n} points") for s, n, m, name in rows], at,
                              keys=["a", "d", "e", "paste"], enter="look at it", hints=[("A", "add a GPX"), ("E", "edit"), ("D", "delete")],
                              head=["", "  " + paint(f"{len(rows)} of {info['slots']}, up to {info['max_points']} points each", DIM), ""],
                              empty="No routes on the device. A adds one from a GPX.")
            if k is None:
                return
            if k == "a" or isinstance(k, Paste):
                path = unquoted(k) if isinstance(k, Paste) else self.pick_file("A GPX to follow", (".gpx",))
                got = path and self.job("Routes", lambda: route.open_gpx(path), quiet=True)
                if got:
                    self.edit_route(*got, info, self.waypoints_in(path))
                continue
            s, count, _, name = rows[at]
            if k == "d":
                if self.confirm(f"Delete {clean(name) or f'route {s + 1}'} from the device?", "Delete"):
                    self.job("Routes", lambda: self.dev.ask(bytes([route.CMD_ROUTE, route.DELETE, s]), 0), quiet=True)
                continue
            pts = self.job("Routes", lambda: route.dev_read(self.dev, s, count), quiet=True)
            if pts and k == "e":
                self.edit_route(pts, name or f"Route {s + 1}", info)   # sent as another: the one there stays till it's deleted
                continue
            said = ""
            while pts and (k := self.track(f"Routes › {clean(name) or f'Route {s + 1}'}", [pts], hints=[("S", "save as GPX"), ("E", "edit")], said=said)):
                if k == "e":
                    self.edit_route(pts, name or f"Route {s + 1}", info)
                    break
                said = "Saved to " + self.save_route(pts, name or f"Route {s + 1}")

    def open_editor(self, pts, name, marks=()):
        """The route editor for a line that isn't one of the device's routes; without a device it only saves."""
        if len(pts) < 2:
            return self.note("Routes", ["Too few points for a route."])
        info = self.job("Routes", lambda: route.dev_info(self.dev), quiet=True) if self.dev else None
        self.edit_route(pts, name, info or None, marks)

    def waypoints_in(self, path):
        return [(w["lat"], w["lon"], w["name"]) for w in config.gpx_waypoints(path)]

    def save_route(self, pts, name):
        """Where the line went, as a GPX: tools/gpx, never over another."""
        folder = Path(place.out_dir("gpx"))
        folder.mkdir(parents=True, exist_ok=True)
        base = re.sub(r"[^\w.-]+", "_", name).strip("._") or "route"
        path, n = folder / f"{base}.gpx", 2
        while path.exists():
            path, n = folder / f"{base}_{n}.gpx", n + 1
        path.write_text(route.gpx(pts, name), encoding="utf-8")
        return short(path)

    def send_route(self, info, pts, name):
        def send():
            info.update(route.dev_info(self.dev))   # a place may have come free, or gone, since
            n, m = route.send(self.dev, info, pts, name)
            print(f"Sent as route {n}: {draw.dist(m)}.")
            print("On the device: Tools › Trail, hold Enter, Routes (L2: Map › tools › Route).")
            return True
        return self.job("Routes", send)

    def waypoints(self):
        at = 0
        while self.dev:
            got = self.job("Waypoints", lambda: config.get_waypoints(self.cli), quiet=True)
            if not got:
                return
            wpts, cap = got

            def around(n, cols, high):
                marks = [(w["lat"], w["lon"], w["name"], "◆", AMBER if i == n else BLUE) for i, w in enumerate(wpts)]
                return draw.track_map([], cols, high, sorted(marks, key=lambda m: m[4] != AMBER))
            k, at = self.list("Waypoints", [(f"{i:2}  {clean(w['name'])}", f"{w['lat']:.5f}, {w['lon']:.5f}") for i, w in enumerate(wpts, 1)], at,
                              keys=["a", "g", "d", "paste"], side=around, enter="", empty="No waypoints on the device.",
                              head=["", "  " + paint(f"{len(wpts)} of {cap}", DIM), ""],
                              hints=[("A", "add"), ("G", "from a GPX"), ("D", "delete")])
            if k is None:
                return
            if k == "d":
                if self.confirm(f"Delete waypoint {clean(wpts[at]['name'])}?", "Delete"):
                    self.job("Waypoints", lambda: self.cli.put(f"set wpt.{at + 1}"), quiet=True)
            elif k == "a":
                def wrong(s):
                    return None if config.coordinates(s) else "A latitude and a longitude, then its name: 50.06143, 19.93658 Rynek"
                s = self.ask("Where, and its name", note="50.06143, 19.93658 Rynek\nor 50°03'41.1\"N 19°56'11.7\"E Rynek, as a map app copies it", check=wrong)
                if s:
                    lat, lon, name = config.coordinates(s)
                    self.job("Waypoints", lambda: print(config.wpt_summary("Added", *config.add_waypoints(
                        self.cli, [{"lat": lat, "lon": lon, "name": name}], print))))
            else:
                path = unquoted(k) if isinstance(k, Paste) else self.pick_file("A GPX with waypoints", (".gpx",))
                if path:
                    self.job("Waypoints", lambda: config.cmd_waypoints(Namespace(port=None, gpx=path, delete=None)))

    def nodes(self):
        def read():
            r = [self.cli.run(f"get {k}") for k in ("lat", "lon")]
            own = tuple(float(x[2:]) if x.startswith("> ") else 0.0 for x in r)
            return own, [contact(f) for f in config.get_contacts(self.dev)]
        got = self.job("Nodes", read, quiet=True)
        if not got:
            return
        own, found = got
        own = own if any(own) else None
        found.sort(key=lambda c: -c["heard"])
        placed = [c for c in found if c["at"]]
        centre = own or (placed[0]["at"] if placed else (0, 0))
        # The picture fits the nearer nine tenths: one contact abroad would make the rest a dot.
        near = sorted((c["at"] for c in placed), key=lambda p: draw.metres(centre, p))
        view = draw.View([centre, *near[:max(1, len(near) * 9 // 10)]])
        marks = lambda on=None: ([(*own, "here", "✚", RED)] if own else []) + [
            (*c["at"], c["name"], KINDS.get(c["kind"], ("·", DIM, ""))[0], WHITE if c is on else KINDS.get(c["kind"], ("·", DIM, ""))[1])
            for c in sorted(placed, key=lambda c: c is not on)]
        rows = []
        for c in found:
            sign, rgb, _ = KINDS.get(c["kind"], ("·", DIM, ""))
            far = draw.dist(draw.metres(own, c["at"])) if own and c["at"] else ""
            rows.append((f"{paint(sign, rgb)} {clean(c['name'])}", f"{far:>8}  {ago(c['heard']):>8}"))
        at = 0
        legend = "   ".join(f"{paint(s, rgb)} {paint(what, DIM)}" for s, rgb, what in KINDS.values())
        while True:
            k, at = self.list("Nodes", rows, at, keys=["m"], enter="on the map", hints=[("M", "the whole map")], empty="No contacts on the device.",
                              side=lambda n, cols, high: draw.track_map([], cols, high, marks(found[n]), view),
                              head=[" " + legend + paint(f"   {len(found)}, {len(placed)} with a position", DIM), ""])
            if k is None:
                return
            c = found[at]
            if k == "enter":
                if not c["at"]:
                    self.note("Nodes", [f"{clean(c['name'])} gave no position in its adverts."])
                    continue
                view.lat, view.lon = c["at"]
                view.zoom = max(view.zoom, min(200, max(view.wide, view.high) / 5000))
            self.node_map(view, marks(c), legend)

    def node_map(self, view, marks, legend):
        while True:
            cols, rows = self.body_size()
            self.draw("Nodes › map", [" " + legend, *draw.track_map([], cols, rows - 1, marks, view)],
                      [("+ -", "zoom"), ("↑↓←→", "move"), ("0", "all"), ("Esc", "back")])
            k = self.t.key()
            if not view.key(k, cols * 2, (rows - 1) * 4) and k in ("esc", "enter"):
                return

    # ── Files ─────────────────────────────────────────────────────────────────
    def pick_file(self, title, kinds):
        """A file by its name's end, the newest first, from the folders they're likely in; a path
        typed, pasted or dropped on the window too. None at Esc."""
        folders = [self.last_folder, Path.cwd(), Path(place.out_dir("gpx")), Path.home() / "Downloads", Path.home() / "Desktop", Path.home() / "Documents"]
        seen = {}
        for d in filter(None, folders):
            with contextlib.suppress(OSError):
                for f in d.iterdir():
                    if f.suffix.lower() in kinds and f.is_file():
                        if ".json" in kinds and not is_backup(f):
                            continue
                        seen.setdefault(f.resolve(), f.stat().st_mtime)
        files = sorted(seen, key=lambda f: -seen[f])[:200]
        drawn = {}

        def look(n, cols, high):
            f = files[n]
            if (f, cols, high) not in drawn:
                try:
                    if f.suffix.lower() not in (".gpx", ".json"):
                        lines = [f"{f.stat().st_size} bytes"]
                    elif f.stat().st_size > 8 << 20:
                        lines = [paint("A large file: Enter opens it.", DIM)]
                    elif f.suffix.lower() == ".gpx":
                        segs = route.read_tracks(f)
                        lines = [paint(draw.facts(segs), DIM), *draw.track_map(segs, cols, high - 2, [
                            (w["lat"], w["lon"], w["name"]) for w in config.gpx_waypoints(f)])]
                    else:
                        lines = backup_lines(f)
                except (SystemExit, OSError, ValueError) as e:
                    lines = [paint(clean(str(e)), RED)]
                drawn[(f, cols, high)] = [paint(clip(short(f.parent), cols), FAINT), *lines]
            return drawn[(f, cols, high)]
        beside = self.body_size()[0] >= 90
        rows = [(clean(f.name), datetime.fromtimestamp(seen[f]).strftime("%Y-%m-%d") + ("" if beside else "  " + short(f.parent))) for f in files]
        while True:
            k, at = self.list(title, rows, keys=["p", "paste"], side=look, hints=[("P", "another file" if self.t.pick else "a path")], enter="take it",
                              head=[""] if self.t.pick else ["", "  " + paint("Or drop the file on this window.", DIM), ""], empty=f"No {' / '.join(kinds)} files in the usual folders.")
            if k is None:
                return None
            if k == "enter":
                path = files[at]
            else:
                path = unquoted(k) if isinstance(k, Paste) else self.t.pick(title, kinds) if self.t.pick else unquoted(self.ask("The file's path") or "")
                if not path:
                    continue
            if os.path.isfile(path):
                self.last_folder = Path(path).resolve().parent
                return str(path)
            self.note(title, [f"No such file: {clean(str(path))}"], bad=True)

    def gpx(self):
        while True:
            path = self.pick_file("Open a GPX", (".gpx",))
            if not path:
                return
            got = self.job("Open a GPX", lambda: (route.read_tracks(path), config.gpx_waypoints(path)), quiet=True)
            if got and (got[0] or got[1]):
                marks = [(w["lat"], w["lon"], w["name"]) for w in got[1]]
                if self.track(os.path.basename(path), got[0], marks, [("E", "edit, send")] if got[0] else []) == "e":
                    line = self.job("Open a GPX", lambda: route.open_gpx(path), quiet=True)
                    if line:
                        self.open_editor(*line, marks)
            elif got:
                self.note("Open a GPX", ["No track, route or waypoints in it."])

    # ── Backup ────────────────────────────────────────────────────────────────
    def backup(self):
        k, at = self.list("Save a backup", [("With a password", "with the identity key and passwords"), ("Without one", "all but those")],
                          enter="go on", head=["", *("  " + x for x in wrap("The settings, contacts, channels, scopes, routes, trails, waypoints, quick messages, "
                                                                          "melodies and the battery curve, in one file.", min(72, self.body_size()[0] - 4))), ""])
        if k is None:
            return
        self.job("Save a backup", lambda: config.cmd_export(Namespace(port=None, file=None, encrypt=at == 0, password_env=False)) or
                 print(f"In {short(Path.cwd())}." + ("" if at else " Keep the password: without it the file can't be opened.")))

    def restore(self):
        path = self.pick_file("Restore a backup", (".json",))
        if not path:
            return
        d = self.job("Restore a backup", lambda: config.open_backup(path, Namespace(password_env=False)), quiet=True)
        if not d:
            return
        parts = {p: what[0].upper() + what[1:] + (f"  ({len(d[p])})" if isinstance(d[p], list) else "")
                 for p, what, _ in config.BACKUP_PARTS if config.has_part(d, p)}
        usual = {p for p, _, on in config.BACKUP_PARTS if on}
        ident = d.get("identity")
        whose = clean(config._safe_text((ident.get("name") if isinstance(ident, dict) else None) or "a device"))
        saved = clean(config._safe_text(d.get("saved") or ""))[:10]
        want = self.tick("Restore a backup", parts.values(), [parts[p] for p in parts if p in usual],
                         f"From {whose}, saved {saved}. Goes onto {clean(self.about['name'])}.")
        if not want:
            return
        only = ",".join(p for p in parts if parts[p] in want)
        self.job("Restore a backup", lambda: config.cmd_import(
            Namespace(port=None, file=os.path.basename(path), only=only, identity=False, key=False, yes=False, dry_run=False, password_env=False), d))

    # ── The device's screen, live ─────────────────────────────────────────────
    KEYS = {"up": "up", "down": "down", "left": "left", "right": "right", "enter": "enter", "esc": "cancel", "back": "cancel", "home": "home", "m": "menu"}
    PRESSES = {" ": "click", "enter": "long", "esc": "double", "h": "hold"}

    def live(self):
        mode = self.cli.run("input")
        mode = mode[2:].strip() if mode.startswith("> ") else ""
        # A one-button board takes the arrows too; one tried here starts with its button.
        one = mode == "keys" and self.cli.run("btn ?").startswith("Error, btn")
        if one and self.sim:
            mode = "button"
        keys = {"keys": [("↑↓←→ Enter Esc", "the device's"), ("M", "menu"), ("Shift", "held")] + [("B", "its button")] * one,
                "button": [("Space", "click: next"), ("Enter", "long: OK"), ("Esc", "double: back"), ("H", "hold: menu"), ("B", "arrow keys")],
                "touch": [("Mouse", "tap, drag")]}
        if mode == "touch":
            self.t.mouse(True)
        shot, said, press = None, "", None
        fresh = time.time()
        try:
            while True:
                new = companion.read_screen(self.dev, live=True, last=shot) or companion.read_screen(self.dev)
                if not new:
                    return self.note("Live screen", ["This firmware gives no pictures of its screen, or the phone app holds it."])
                if new is not shot or not shot:
                    pic = screenshot.to_rgb(new)
                shot = new
                cols, rows = self.body_size()
                real = self.t.pictures.how
                if real:
                    wide, high = self.t.pictures.fit(*pic[:2], cols - 2, rows - 2)
                    lines = [" " * wide] * high
                else:
                    lines = draw.screen(*pic, cols - 2, rows - 2)
                    wide = max(map(width, lines))
                small = not real and draw.screen_size(*pic[:2], cols - 2, rows - 2)[2] == "quad" and wide * 2 < pic[0]
                tip = paint(clip("Smaller letters in this window (Ctrl or Cmd with -) show more of it.", cols - 2), DIM) if small else ""
                left, top = (cols - wide) // 2, max(0, (rows - len(lines) - 1) // 2)
                self.draw("Live screen", [""] * top + [" " * left + s for s in lines] + ["", " " * left + paint(said, AMBER) if said else " " + tip],
                          keys.get(mode, []) + [("S", "save a PNG"), ("Q", "back")], picture=(left, top, wide, len(lines), pic) if real else None)
                if said and time.time() - fresh > 4:
                    said = ""
                wait = 0.03 if mode == "touch" else 0.1
                while (k := self.t.key(wait)) is not None:
                    wait = 0
                    if isinstance(k, tuple) and mode == "touch":
                        x, y = getattr(k, "on", None) or ((k[1] - left) / max(wide, 1), (k[2] - 2 - top) / max(len(lines), 1))
                        x, y = math.floor(x * pic[0]), math.floor(y * pic[1])
                        if not (0 <= x < pic[0] and 0 <= y < pic[1]):
                            x, y = max(0, min(pic[0] - 1, x)), max(0, min(pic[1] - 1, y))
                            if k[3] == "down":
                                continue
                        if k[3] == "up":
                            self.cli.run("touch up") if press else None
                            press = None
                        elif press != (x, y):
                            press = (x, y)
                            self.cli.run(f"touch {x} {y}")
                    elif k == "q":
                        return
                    elif k == "b" and one:
                        mode = "keys" if mode == "button" else "button"
                    elif k == "s":
                        said, fresh = "Saved to " + short(screenshot.save(shot, scale=1 if pic[0] >= 240 else 3)), time.time()
                    elif isinstance(k, str) and not isinstance(k, Paste):
                        held, k = k.startswith("s-"), k.removeprefix("s-")
                        if mode == "keys" and k in self.KEYS:
                            self.cli.run(f"key {self.KEYS[k]}" + (" long" if held else ""))
                        elif mode == "button" and k in self.PRESSES:
                            self.cli.run(f"btn {self.PRESSES[k]}")
                        elif k == "esc":
                            return
        finally:
            if press:
                with contextlib.suppress(*GONE):
                    self.cli.run("touch up")
            self.t.mouse(False)

    # ── A device without one ──────────────────────────────────────────────────
    def try_device(self):
        if not place.REPO:
            return self.note("Try a device", place.NO_SOURCES.splitlines())
        kinds, at = sim.KINDS, 0
        now = self.sim and next((i for i, k in enumerate(kinds) if sim.folder(k) == self.sim.folder), None)
        if now is not None:
            at = now
        while True:
            k, at = self.list("Try a device", [(k.name, "running" if i == now else "") for i, k in enumerate(kinds)], at, keys=["n"], enter="start",
                              side=lambda i, cols, high: sim_lines(kinds[i], cols, high),
                              hints=[("N", "start as new")] if sim.begun(kinds[at]) else [])
            if k is None:
                return
            kind = kinds[at]
            if k == "n":
                if not sim.begun(kind):
                    continue
                if not self.confirm(f"{kind.name}: forget its settings, messages and the rest, and start as a new device?", "Start as new"):
                    continue
            if k == "n" or at != now:
                if os.name != "nt" and self.job("Try a device", lambda: sim.build(kind), quiet=True) is None:
                    continue
                self.drop()
                self.stop_sim()
                now = None
                if k == "n":
                    sim.afresh(kind)
                self.sim = self.job("Try a device", lambda: sim.start(kind), quiet=True)
                if self.sim:
                    self.connect(self.sim.port)
            if self.dev:
                return self.live()

    # ── The console ───────────────────────────────────────────────────────────
    def console(self):
        log, past, text, back = [paint("Any command of the device's: keys lists the settings, get and set read and change them.", DIM)], [], "", 0
        while True:
            cols, rows = self.body_size()
            shown = [" " + s for line in log for s in wrap(line, cols - 2)][-(rows - 2):]
            line = text if width(text) < cols - 5 else "…" + text[-(cols - 7):]
            self.draw("Console", shown + ["", paint(" > ", AMBER, bold=True) + line], [("Enter", "send"), ("↑↓", "earlier ones"), ("Esc", "back")],
                      (3 + width(line), len(shown) + 1))
            k = self.t.key()
            if k == "esc" or (k == "enter" and text.strip() in ("exit", "quit")):
                return
            if isinstance(k, Paste):
                text += clean(k.strip())
            elif k == "enter" and text.strip():
                cmd, text, back = text.strip(), "", 0
                past.append(cmd)
                log.append(paint("> ", AMBER) + clean(cmd))
                try:
                    log += [clean(s) for s in (self.cli.run(cmd) or "(no reply)").splitlines()]
                except DeviceError as e:
                    log.append(paint(str(e), RED))
                log = log[-500:]
            elif k in ("up", "down") and past:
                back = max(0, min(len(past), back + (1 if k == "up" else -1)))
                text = past[-back] if back else ""
            elif k == "back":
                text = text[:-1]
            elif k == "ctrl-u":
                text = ""
            elif isinstance(k, str) and len(k) == 1:
                text += k

    def radio(self):
        self.draw("Radio", ["", "  " + paint("Starting the receiver", DIM)], [("", "please wait")])
        station = radio.Station(self.dev, self.info["board"])
        try:
            webbrowser.open(station.page.url)
            while not station.radio.gone:
                cols, _ = self.body_size()
                rec = station.page.rec
                going = bool(rec and rec.going)
                sdr = f"SDR++, GQRX, SDR#: source rtl_tcp, 127.0.0.1, port {station.rtl.port}, sample rate 250 kHz." if station.rtl else station.rtl_error
                text = ["The radio is open in the browser: " + station.page.url, "", sdr, "", "The mesh waits meanwhile; back here gives it its radio again.", "", *station.lines()]
                self.draw("Radio", ["", *("  " + s for t in text for s in wrap(t, cols - 4) or [""])],
                          [("Enter", "open the page"), ("R", "stop recording" if going else "record I/Q"), ("Esc", "back")])
                k = self.t.key(0.5)
                if k == "enter":
                    webbrowser.open(station.page.url)
                elif k == "r":
                    station.page.do("record", {"on": not going})
                elif k in ("esc", "q"):
                    return
            raise station.radio.gone
        finally:
            station.close()


# ── Small things ──────────────────────────────────────────────────────────────
def hint_line(hints):
    return " " + "   ".join(paint(k, AMBER) + " " + paint(what, DIM) for k, what in hints)


def list_lines(rows, at, top, high, wide, labels, where=None):
    """where: a list that gets (line, row) of each."""
    out = []
    airy = len(rows) + sum(isinstance(r, str) for r in rows[1:]) <= high   # room for a line before each heading
    lit = draw.STYLED and "\x1b[1m" + draw.fg(WHITE) or ""
    for i in range(top, min(len(rows), top + high)):
        if isinstance(rows[i], str):
            out += [""] if airy and i else []
            out.append(" " + paint(clip(rows[i], wide - 2), FAINT, bold=True))
            continue
        label, detail = rows[i]
        if where is not None:
            where.append((len(out), i))
        label = pad(label, labels) if detail else clip(label, wide - 5)
        s = f"{label}  {paint(clip(clean(detail), wide - labels - 7), WHITE if i == at else DIM)}" if detail else label
        out.append(paint(" ▌ ", AMBER) + paint(s.replace(draw.RESET, draw.RESET + lit), WHITE, bold=True) if i == at else "   " + s)
    if top + high < len(rows) and out:
        out[-1] = pad(out[-1], wide - 1) + paint("↓", AMBER)
    if top > 0 and out:
        out[0] = pad(out[0], wide - 1) + paint("↑", AMBER)
    return out


def sim_lines(kind, cols, high):
    """Beside the list of simulated devices: the screen's shape, and what it is."""
    per = 34 / 400   # characters a pixel; the largest still fits
    k = min(1.0, (cols - 6) / (kind.w * per), 2 * (high - 9) / (kind.h * per)) * per if kind.w >= 400 else min(0.16, (cols - 6) / kind.w)
    wide, tall = max(14, round(kind.w * k)), max(3, round(kind.h * k / 2))
    size = f"{kind.w} x {kind.h}"
    ink = draw.bg((222, 222, 212)) + draw.fg((26, 26, 26)) if kind.paper else ""
    inside = lambda s: ink + s.center(wide) + (draw.RESET if ink else "")
    return ["", paint("╭" + "─" * wide + "╮", FAINT),
            *(paint("│", FAINT) + inside(size if i == tall // 2 else "") + paint("│", FAINT) for i in range(tall)),
            paint("╰" + "─" * wide + "╯", FAINT), "", paint(kind.name, AMBER, bold=True), paint("As on: ", FAINT) + kind.boards,
            paint("Keys:  ", FAINT) + {sim.JOYSTICK: "arrows, Enter, Esc", sim.BUTTON: "one, clicked and held", sim.TOUCH: "the mouse, as a finger"}[kind.control], "",
            *(paint(s, DIM) for s in wrap("The firmware itself, running on this computer. Everything in these menus works on it; "
                                          "only the radio hears nobody." + (" It keeps what you set." if not sim.begun(kind) else " It goes on from the last time."), min(cols - 2, 60)))]


def shown_value(it):
    if it["key"] in config.WRITE_ONLY:
        return ""
    if it["kind"] == "list":
        return ", ".join(map(clean, it["value"])) or "none"
    return clean(it["value"]) or "–"


def by_section(items):
    """The settings of a page, each section's together (one may come back later in the device's list)."""
    items = list(items)
    order = list(dict.fromkeys((i["page"], i["section"]) for i in items))
    return sorted(items, key=lambda i: order.index((i["page"], i["section"])))


def about_setting(it, cols, high):
    """Beside a page of settings: the one chosen, and what it can be."""
    out = ["", paint(clean(it["label"]), WHITE, bold=True), paint(it["key"], DIM), ""]
    if it["kind"] == "text" or not it["choices"]:
        return out + [clean(s) for s in wrap(shown_value(it), cols - 2)]
    on = {v.lower() for v in it["value"]} if it["kind"] == "list" else {it["value"].lower()}
    signs = "☑☐" if it["kind"] == "list" else "●○"
    options = list(dict.fromkeys([*(it["value"] if it["kind"] == "list" else []), *it["choices"]]))
    if it["kind"] != "list" and not any(o.lower() in on for o in options):
        out += [clean(it["value"]), ""]
    for o in options:
        out.append(paint(f"{signs[0]} {clean(o)}", AMBER) if o.lower() in on else paint(f"{signs[1]} {clean(o)}", DIM))
    return out if len(out) <= high else out[:high - 1] + [paint("  …", DIM)]


def setting_lines(items, cols):
    items = by_section(items)
    labels = max(width(i["label"]) for i in items)
    out, last = [], None
    for it in items:
        if it["section"] != last and it["section"]:
            out += ([""] if out else []) + [paint(it["section"].capitalize(), FAINT, bold=True)]
        last = it["section"]
        out.append(paint(pad(it["label"], labels), DIM) + "  " + clip(shown_value(it), max(4, cols - labels - 3)))
    return out


def unquoted(s):
    """A path as a terminal pastes a dropped file: quoted, or its spaces escaped."""
    s = str(s).strip()
    if s and not os.path.exists(s) and os.name != "nt":
        with contextlib.suppress(ValueError):
            parts = shlex.split(s)
            s = parts[0] if len(parts) == 1 else s
    return os.path.expanduser(s.strip("\"'"))


def short(path):
    home, s = str(Path.home()), str(path)
    return "~" + s[len(home):] if s.startswith(home) else s


def contact(f):
    """config.get_contacts()'s bytes as what Nodes shows."""
    heard, lat, lon = struct.unpack_from("<Iii", f.ljust(148, b"\0"), 131)
    return {"kind": f[32], "name": config.cstr(f[99:131]) or f[:4].hex(), "heard": heard,
            "at": (lat / 1e6, lon / 1e6) if (lat or lon) and abs(lat) <= 90e6 and abs(lon) <= 180e6 else None}


def ago(ts):
    s = time.time() - ts
    if ts < 1000000000 or s < -600:
        return ""
    return "now" if s < 60 else f"{s // 60:.0f} min" if s < 3600 else f"{s // 3600:.0f} h" if s < 86400 else f"{s // 86400:.0f} d"


def is_backup(f):
    try:
        with open(f, encoding="utf-8", errors="replace") as fh:
            return config.FORMAT in fh.read(200)
    except OSError:
        return False


def backup_lines(f):
    d = config.json.loads(Path(f).read_text(encoding="utf-8"))
    inside = [f"{what[0].upper() + what[1:]}" + (f"  ({len(d[p])})" if isinstance(d[p], list) else "")
              for p, what, _ in config.BACKUP_PARTS if config.has_part(d, p)]
    return [paint(clean((d.get("identity") or {}).get("name") or d.get("name") or "A device"), AMBER, bold=True),
            paint(clean(f"{(d.get('device') or {}).get('board', '')}   saved {str(d.get('saved') or '')[:10]}"), DIM), "",
            *(["Encrypted: it opens with its password."] if d.get("encrypted") else [clean(s) for s in inside])]


def run(port=None, t=None):
    app = App(port, t)
    was, say.teller = say.teller, Teller(app)
    try:
        with app.t:
            app.home()
    except (KeyboardInterrupt, EOFError):
        pass
    finally:
        say.teller = was
        app.drop()
        app.stop_sim()
