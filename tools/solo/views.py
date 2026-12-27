"""
The larger screens of the menus (app.py): a conversation, the melody editor
and the route editor. Each draws a frame, takes a key and goes on till Esc.
"""

import os
import re
import time
from pathlib import Path

import chats
import config
import draw
import route
import sound
from companion import DeviceError
from draw import AMBER, BLUE, DIM, FAINT, GREEN, RED, WHITE, clean, clip, pad, paint, width
from term import Paste

SIGNS = {"dm": ("●", GREEN), "ch": ("◇", AMBER), "rm": ("■", BLUE)}


class Views:
    # ── Chats ─────────────────────────────────────────────────────────────────
    POLL_S = 3.0

    def chats(self):
        def read():
            try:
                return chats.read_list(self.cli)
            except DeviceError as e:
                raise DeviceError("Chats need Solo 2.4 or newer." if "nknown command" in str(e) else str(e), e.code)
        got = self.job("Chats", read, quiet=True)
        if got is None:
            return
        at, seen = 0, {}

        def preview(n, cols, high):
            v = got[n]
            key = (chats.conv_id(v), v["ts"], v["count"])
            if key not in seen:
                seen[key] = chats.read_thread(self.cli, v, 6)[1][::-1]
            return ["", *chats.lines(v, seen[key], cols)][:1] + chats.lines(v, seen[key], cols)[-(high - 1):]

        def fresh():
            new = chats.read_list(self.cli)
            changed = new != got
            got[:] = new
            return changed
        while self.dev:
            rows = [(f"{paint(*SIGNS.get(v['kind'], ('·', DIM)))} {clean(v['name'])}",
                     f"{chats.when(v['ts'])}" + (f"  {v['unread']} new" if v["unread"] else "")) for v in got]
            open_now = chats.conv_id(got[at]) if at < len(got) else None
            k, at = self.list("Chats", rows, at, keys=["n"], side=preview, hints=[("N", "write to another")], head=[""], wait=self.POLL_S, idle=fresh,
                              empty="No conversations yet. N writes to someone.")
            if k is None:
                return
            if k == "idle":   # the same one stays chosen where it moved to
                at = next((i for i, v in enumerate(got) if chats.conv_id(v) == open_now), 0)
                continue
            v = got[at] if k == "enter" else self.write_to()
            if v:
                self.talk(v)
                got[:] = chats.read_list(self.cli)
                at = next((i for i, x in enumerate(got) if chats.conv_id(x) == chats.conv_id(v)), 0)

    def write_to(self):
        """Someone or a channel to write to; None at Esc."""
        got = self.job("Chats", lambda: chats.places(self.dev), quiet=True)
        if got is None:
            return None
        rows, of = [], []
        for kind, title in (("ch", "Channels"), ("dm", "People"), ("rm", "Room servers")):
            some = [v for v in got if v["kind"] == kind]
            if some:
                rows += [title, *((f"{paint(*SIGNS[kind])} {clean(v['name'])}", "") for v in some)]
                of += [None, *some]
        k, at = self.list("Chats › write to", rows, enter="write", empty="No channels or contacts on the device.")
        return of[at] if k == "enter" else None

    def talk(self, v):
        """A conversation: its messages, and a line to write in."""
        PAGE = 30
        text, at, up, wrong = [], 0, 0, ""
        count, msgs = chats.read_thread(self.cli, v, PAGE)   # the newest first
        chats.mark_read(self.cli, v)
        polled = time.time()

        def refresh():
            nonlocal count, msgs
            n, first = chats.read_msg(self.cli, v, 0)
            if first and (n != count or not msgs or first != msgs[0]):
                more = max(PAGE, len(msgs) + max(0, n - count))
                count, msgs = chats.read_thread(self.cli, v, more)
                v["unread"] = 1   # it's being looked at: read, on the device too
                chats.mark_read(self.cli, v)
        while True:
            cols, high = self.body_size()
            room = high - 3
            body = chats.lines(v, msgs[::-1], cols) or [paint(" No messages yet.", DIM)]
            up = max(0, min(up, len(body) - room))
            if up and up == len(body) - room and len(msgs) < count:   # the top of what's read: earlier ones
                msgs += chats.read_thread(self.cli, v, PAGE, len(msgs))[1]
                continue
            shown = body[max(0, len(body) - room - up):len(body) - up]
            shown = [""] * (room - len(shown)) + shown
            if up:
                shown[-1] = pad(shown[-1], cols - 2) + paint("↓", AMBER)
            left = chats.MAX_BYTES - len("".join(text).encode())
            start = 0
            field = cols - 12
            while width("".join(text[start:at])) > field - 1:
                start += 1
            line = paint(" > ", AMBER, bold=True) + clip("".join(text[start:]), field)
            note = paint(wrong, RED) if wrong else paint(f"{len(msgs)} of {count} read; ↑ for earlier ones", FAINT) if len(msgs) < count else ""
            self.draw(f"Chats › {v['name']} · {chats.KINDS[v['kind']]}",
                      [*shown, " " + note, paint("─" * cols, FAINT), pad(line, cols - 6) + paint(f"{left:>4} ", RED if left < 0 else DIM)],
                      [("Enter", "send"), ("↑↓", "scroll"), ("Esc", "back")], (3 + width("".join(text[start:at])), room + 2))
            k = self.t.key(max(0.05, self.POLL_S - (time.time() - polled)))
            if k is None:
                refresh()
                polled = time.time()
            elif k == "esc":
                return
            elif k == "enter":
                if "".join(text).strip():
                    try:
                        chats.send(self.cli, v, "".join(text))
                        text, at, up, wrong = [], 0, 0, ""
                    except DeviceError as e:
                        if e.code is None:
                            raise
                        wrong = f"Not sent: {e}"
                    refresh()
            elif isinstance(k, Paste):
                new = [c for c in re.sub(r"\s*[\r\n]+\s*", " ", k) if c.isprintable()]
                text[at:at] = new
                at += len(new)
            elif not isinstance(k, str):
                pass
            elif k in ("up", "down", "pgup", "pgdn"):
                up += {"up": 1, "down": -1, "pgup": room - 1, "pgdn": 1 - room}[k]
            elif k in ("left", "right", "home", "end"):
                at = {"left": max(0, at - 1), "right": min(len(text), at + 1), "home": 0, "end": len(text)}[k]
            elif k == "back":
                if at:
                    at -= 1
                    del text[at]
                wrong = ""
            elif k == "del":
                del text[at:at + 1]
            elif k == "ctrl-u":
                text, at = [], 0
            elif len(k) == 1:
                text.insert(at, k)
                at += 1
                wrong = ""

    # ── A melody ──────────────────────────────────────────────────────────────
    ROLL = [(o, p) for o in range(config.OCT_MIN, config.OCT_MAX + 1) for p in range(1, 8)]   # C4 .. B6
    TUNE_KEYS = [("←→", "the note"), ("↑↓", "its pitch"), ("A-G", "a note"), ("P", "rest"), ("1-4", "length 1/4 to 1/32"), ("I", "insert"),
                 ("Del", "delete"), ("T", "tempo"), ("X", "clear"), ("U", "undo"), ("R", "RTTTL")]

    def tune(self, slot, bpm, notes):
        """The melody editor; (bpm, notes) to put on the device, or None."""
        notes = [dict(n) for n in notes]
        first = (bpm, [dict(n) for n in notes])
        sel, length, said, undo = 0, 1, "", []
        player = sound.Player()
        play_from = None
        keep = lambda: undo.append((bpm, [dict(n) for n in notes], sel))
        self.t.mouse(True)
        try:
            while True:
                cols, rows = self.body_size()
                help_lines = key_lines(self.TUNE_KEYS, cols - 2)
                high = max(5, rows - 5 - len(help_lines))
                here = notes[sel] if sel < len(notes) else None
                row = self.ROLL.index((here["o"], here["p"])) if here and here["p"] else self.near(notes, sel)
                low = max(0, min(len(self.ROLL) - high, row - high // 2)) if len(self.ROLL) > high else 0
                wide = 3 if cols >= 5 + 3 * config.MAX_NOTES else 2
                fit = (cols - 6) // wide
                left = max(0, min(sel - fit + 1, config.MAX_NOTES - fit)) if sel >= fit else 0
                at_play = None
                if play_from:
                    t, n = time.time() - play_from, 0
                    while n < len(notes) and t >= sound.seconds(bpm, notes[:n + 1]):
                        n += 1
                    at_play = n if n < len(notes) else None
                    if at_play is None:
                        play_from = None
                body = [" " + paint(f"{len(notes)} of {config.MAX_NOTES} notes   {bpm} BPM   {sound.seconds(bpm, notes):.1f} s", DIM)
                        + ("   " + paint(said, AMBER) if said else "")]
                grid = range(left, min(config.MAX_NOTES, left + fit))
                lit = sel if at_play is None else at_play
                for r in range(min(len(self.ROLL), low + high) - 1, low - 1, -1):
                    o, p = self.ROLL[r]
                    line = paint(f" {config.LETTERS[p].upper()}{o} ", WHITE if here and (here["o"], here["p"]) == (o, p) else FAINT if p != 1 else DIM) + paint("│", FAINT)
                    for i in grid:
                        n = notes[i] if i < len(notes) else None
                        hit = n and n["p"] and (n["o"], n["p"]) == (o, p)
                        line += paint("█" * (wide - 1) + "▌", WHITE if i == lit else AMBER) if hit else \
                            paint("░" * wide, FAINT) if i == lit else paint(("·" if i % 4 == 0 else " ") + " " * (wide - 1), FAINT)
                    body.append(line)
                body.append(paint(" ── ", FAINT) + paint("│", FAINT) + "".join(
                    paint("–".ljust(wide) if i < len(notes) and not notes[i]["p"] else " " * wide, WHITE if i == lit else AMBER) for i in grid))
                body.append(paint(" 1/ ", FAINT) + paint("│", FAINT) + "".join(
                    paint((str(4 << notes[i]["d"]) if i < len(notes) else "+" if i == len(notes) else "").ljust(wide), WHITE if i == lit else DIM) for i in grid))
                body += [""] * (rows - len(body) - len(help_lines)) + help_lines
                self.draw(f"Melodies › Melody {slot}", body, [("Space", "stop" if play_from else "play"), ("Enter", "put it on the device"), ("Esc", "leave")])
                k = self.t.key(0.04 if play_from else None)
                said = "" if k is not None else said
                if k is None or k == "resize":
                    continue
                if k == "esc":
                    if (bpm, notes) == first or self.confirm(f"Leave melody {slot} as it was on the device?", "Leave it", "Go on"):
                        return None
                elif k == "enter":
                    return bpm, notes
                elif k == " ":
                    if play_from or not notes:
                        player.stop()
                        play_from = None
                    elif player.play(bpm, notes):
                        play_from = time.time()
                    else:
                        said = "No player here to play it with (paplay or aplay)."
                elif k in ("left", "right"):
                    sel = max(0, min(len(notes), config.MAX_NOTES - 1, sel + (1 if k == "right" else -1)))
                elif k in ("home", "end"):
                    sel = 0 if k == "home" else max(0, len(notes) - 1)
                elif k in ("up", "down") and here:
                    keep()
                    r = (self.ROLL.index((here["o"], here["p"])) if here["p"] else -1) + (1 if k == "up" else -1)
                    if r < 0:
                        here["p"] = 0
                    else:
                        here["o"], here["p"] = self.ROLL[min(r, len(self.ROLL) - 1)]
                elif k in ("del", "back"):
                    at = sel if k == "del" else sel - 1
                    if 0 <= at < len(notes):
                        keep()
                        del notes[at]
                        sel = at
                elif isinstance(k, Paste) or k == "r":
                    new = self.ask_rtttl(str(k) if isinstance(k, Paste) else "", bpm, notes)
                    if new:
                        keep()
                        (bpm, notes, dropped), sel = new, 0
                        said = f"{dropped} more notes don't fit" if dropped else ""
                elif isinstance(k, tuple):
                    i, r = (k[1] - 5) // wide + left, low + high - 1 - (k[2] - 2 - 1)
                    if k[3] == "down" and k[1] >= 5 and i in grid and low <= r < min(len(self.ROLL), low + high):
                        keep()
                        sel = min(i, len(notes))
                        if sel == len(notes):
                            notes.append({"d": length})
                        notes[sel]["o"], notes[sel]["p"] = self.ROLL[r]
                    elif k[3] == "down" and i < len(notes) and i in grid:
                        sel = i
                elif k == "t":
                    keep()
                    bpm = config.BPMS[(config.BPMS.index(bpm) + 1) % len(config.BPMS)] if bpm in config.BPMS else config.BPMS[2]
                elif k == "x" and notes:
                    keep()
                    notes, sel = [], 0
                elif k == "u" and undo:
                    bpm, notes, sel = undo.pop()
                elif k == "i" and len(notes) < config.MAX_NOTES:
                    keep()
                    o, p = self.ROLL[self.near(notes, sel)]
                    notes.insert(sel, {"o": o, "p": p, "d": length})
                elif k in ("1", "2", "3", "4"):
                    length = int(k) - 1
                    if here:
                        keep()
                        here["d"] = length
                elif len(k) == 1 and k.lower() in config.LETTERS:   # a letter sets or adds that note, in the octave of the one before
                    keep()
                    p = config.LETTERS.index(k.lower())
                    o = self.ROLL[self.near(notes, sel)][0]
                    if here:
                        here.update(p=p, **({"o": o} if p else {}))
                    else:
                        notes.append({"o": o, "p": p, "d": length})
                    sel = min(sel + 1, config.MAX_NOTES - 1)
        finally:
            player.stop()
            self.t.mouse(False)

    def near(self, notes, sel):
        """The row of the last note with a pitch at or before `sel`; A5 to begin with."""
        n = next((n for n in reversed(notes[:sel + 1]) if n["p"]), None)
        return self.ROLL.index((n["o"], n["p"]) if n else (5, 6))

    def ask_rtttl(self, text, bpm, notes):
        """parse_rtttl() of what is typed, pasted or in a file; None at Esc."""
        from app import unquoted

        def read(s):
            f = unquoted(s)
            if ":" not in s and os.path.isfile(f) or os.path.isabs(f) and os.path.isfile(f):
                s = (Path(f).read_text(encoding="utf-8", errors="replace").strip().splitlines() or [""])[0]
            return config.parse_rtttl(s)

        def wrong(s):
            try:
                read(s)
            except ValueError as e:
                return str(e)
        if not text or wrong(text):
            text = self.ask("The melody as RTTTL", text or (config.to_rtttl(bpm, notes) if notes else ""), check=wrong,
                            note="As ringtones are written: name:d=8,o=5,b=120:c,e,g,c6\nor a file with one in it. To copy this one, select it.")
        return read(text) if text else None

    # ── A route ───────────────────────────────────────────────────────────────
    ROUTE_KEYS = [("←→", "the point (Shift: farther)"), ("[", "start here"), ("]", "end here"), ("M", "move it"), ("A", "add one after"), ("Del", "remove"),
                  ("U", "undo"), ("R", "the other way round"), ("P", "how many points go"), ("N", "name"), ("S", "save as GPX"), ("+ -", "zoom"), ("0", "all of it")]

    def edit_route(self, pts, name, info, marks=()):
        """The route editor: a line trimmed, its points moved, added and removed; sent or saved from here.
        info: route.dev_info(), None without a device."""
        pts = [tuple(p[:3]) for p in pts]
        pins, undo, most = set(), [], info["max_points"] if info else 4000
        count, sel, moving, said, hand = most, 0, False, "", None
        view, ranked, kept, off, along = draw.View(pts), None, [], 0.0, []
        changed = edited = False

        def keep():
            nonlocal edited
            undo.append((list(pts), set(pins), sel))
            del undo[:-50]
            edited = True
        self.t.mouse(True)
        try:
            while True:
                if ranked is None or changed:
                    ranked = route.rank_points(pts)
                    along = [0.0]
                    for a, b in zip(pts, pts[1:]):
                        along.append(along[-1] + route.haversine(a, b))
                    changed, kept = False, []
                if not kept:
                    kept, off = route.pick_points(pts, max(2, count), ranked, pins)
                    line = [pts[i] for i in kept]
                cols, rows = self.body_size()
                help_lines = key_lines([("↑↓←→", "move the point"), ("Enter", "leave it there")] if moving else self.ROUTE_KEYS, cols - 2)
                has = sum(p[2] is not None for p in pts) > 1
                low = 5 if has and rows >= 20 else 0
                high = rows - low - 2 - len(help_lines)
                w, h = cols * 2, (high - (high > 5 and cols > 30)) * 4
                lat, lon, ele = pts[sel]
                x, y = view.at(lat, lon, w, h)
                if not (0 <= x < w and 0 <= y < h):   # the point left the picture: after it
                    view.lat, view.lon = lat, lon
                body = [" " + paint(f"{clean(name)}   {draw.dist(along[-1])}   {len(pts)} points"
                                    + (f", {len(kept)} go to the device" + (f" (off by up to {off:.0f} m)" if off >= 1 else "") if len(kept) < len(pts) else ""), WHITE)
                        + ("   " + paint(clean(said), AMBER) if said else ""),
                        " " + paint(f"Point {sel + 1} of {len(pts)} · {draw.dist(along[sel])} from the start"
                                    + (f" · {ele:.0f} m" if ele is not None else "") + (" · set by hand" if sel in pins else ""), DIM)]
                body += draw.track_map([line], cols, high, [*marks, (lat, lon, "", "◎" if not moving else "✛", WHITE)], view)
                if low:
                    body += [" " + s for s in draw.height_or_speed([pts], cols - 2, low)]
                self.draw("Routes › edit", body + help_lines,
                          [("Enter", "leave it there"), ("Esc", "put it back")] if moving else ([("Enter", "send to the device")] if info else [("S", "save as GPX")]) + [("Esc", "leave")])
                k = self.t.key()
                if k != "resize":
                    said = ""
                step = view.scale(w, h) * 2
                if isinstance(k, tuple):
                    m = view.scale(w, h)
                    x, y = k[1] * 2 + 1, (k[2] - 2 - 2) * 4 + 2
                    if k[3] == "up":
                        hand = None
                    elif 0 <= y < h:
                        if k[3] == "down":
                            d, i = min(((view.at(*pts[i][:2], w, h)[0] - x) ** 2 + (view.at(*pts[i][:2], w, h)[1] - y) ** 2, i) for i in kept)
                            hand = None
                            if d < 400:
                                sel, hand = i, "picked"
                        elif hand:
                            if hand == "picked":
                                keep()
                                pins.add(sel)
                                hand = "moving"
                            pts[sel] = (view.lat - (y - h / 2) * m / 110540, view.lon + (x - w / 2) * m / view.kx, pts[sel][2])
                            changed = True
                elif not isinstance(k, str) or isinstance(k, Paste):
                    pass
                elif moving:
                    if k in ("up", "down", "left", "right", "s-up", "s-down", "s-left", "s-right"):
                        by = step * (5 if k.startswith("s-") else 1)
                        k = k.removeprefix("s-")
                        lat += {"up": by, "down": -by}.get(k, 0) / 110540
                        lon += {"right": by, "left": -by}.get(k, 0) / view.kx
                        pts[sel] = (lat, lon, ele)
                        changed = True
                    elif k == "enter":
                        moving = False
                    elif k == "esc":
                        pts, pins, sel = undo.pop()
                        moving, changed = False, True
                elif k in ("+", "=", "-", "0"):
                    if k in ("+", "="):
                        view.lat, view.lon = lat, lon
                    view.key(k, w, h)
                elif k in ("left", "right", "s-left", "s-right", "up", "down"):
                    by = max(1, len(kept) // 20) if k not in ("left", "right") else 1
                    i = min(range(len(kept)), key=lambda j: abs(kept[j] - sel))
                    sel = kept[max(0, min(len(kept) - 1, i + (by if k in ("right", "s-right", "up") else -by)))]
                elif k in ("home", "end"):
                    sel = 0 if k == "home" else len(pts) - 1
                elif k in ("[", "]"):
                    new = pts[sel:] if k == "[" else pts[:sel + 1]
                    if len(new) < 2:
                        said = "Choose a point along it first (← →)"
                    elif len(new) < len(pts):
                        keep()
                        pins = {p - sel for p in pins if p >= sel} if k == "[" else {p for p in pins if p <= sel}
                        pts, changed = new, True
                        sel = 0 if k == "[" else len(pts) - 1
                        view = draw.View(pts)
                elif k == "m":
                    keep()
                    pins.add(sel)
                    moving = True
                elif k == "a":
                    j = min(sel, len(pts) - 2)
                    a, b = pts[j], pts[j + 1]
                    keep()
                    pins = {p + (p > j) for p in pins} | {j + 1}
                    pts.insert(j + 1, ((a[0] + b[0]) / 2, (a[1] + b[1]) / 2, None if a[2] is None or b[2] is None else (a[2] + b[2]) / 2))
                    sel, changed, moving = j + 1, True, True
                elif k == "del" or k == "back":
                    if len(pts) > 2:
                        keep()
                        del pts[sel]
                        pins = {p - (p > sel) for p in pins if p != sel}
                        sel, changed = min(sel, len(pts) - 1), True
                elif k == "u" and undo:
                    pts, pins, sel = undo.pop()
                    changed, view = True, draw.View(pts)
                elif k == "r":
                    keep()
                    n = len(pts) - 1
                    pts, pins, sel, changed = pts[::-1], {n - p for p in pins}, n - sel, True
                elif k == "p":
                    s = self.ask("How many points at most", str(count), note=f"2 to {most}; the most telling ones are kept",
                                 check=lambda s: None if s.isdigit() and 2 <= int(s) <= most else f"A number from 2 to {most}")
                    if s:
                        count, kept = int(s), []
                elif k == "n":
                    name = self.ask("The route's name", name, limit=route.NAME_MAX) or name
                elif k == "s":
                    said = "Saved to " + self.save_route(line, name)
                    edited = False
                elif k == "enter" and info:
                    if self.send_route(info, line, name):
                        return
                elif k == "esc":
                    if not edited or self.confirm("Leave the route? What was changed in it goes.", "Leave", "Go on"):
                        return
        finally:
            self.t.mouse(False)


def key_lines(keys, cols):
    """What the keys do, in as few lines as they take."""
    out, line = [], ""
    for k, what in keys:
        item = paint(k, AMBER) + " " + paint(what, DIM)
        if line and width(line) + 3 + width(item) > cols:
            out.append(line)
            line = ""
        line += ("   " if line else " ") + item
    return out + [line]
