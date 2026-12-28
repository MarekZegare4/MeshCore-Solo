"""
The terminal as a screen for the menus: keys and the mouse in, whole frames
of lines out. Python's own library only -- no curses, which Windows' Python
hasn't got: termios there is on macOS and Linux, msvcrt on Windows, and the
rest is what every terminal of today understands (Terminal, iTerm, Windows
Terminal, VS Code's, any Linux one).
"""

import os
import re
import shutil
import sys
import time

import draw
import image

WINDOWS = os.name == "nt"
if WINDOWS:
    import ctypes
    import msvcrt
else:
    import select
    import termios
    import tty

NAMES = {"A": "up", "B": "down", "C": "right", "D": "left", "H": "home", "F": "end", "Z": "backtab",
         "1~": "home", "4~": "end", "7~": "home", "8~": "end", "3~": "del", "5~": "pgup", "6~": "pgdn"}
WIN = {"H": "up", "P": "down", "M": "right", "K": "left", "G": "home", "O": "end", "I": "pgup", "Q": "pgdn", "S": "del"}
CHARS = {"\r": "enter", "\n": "enter", "\x7f": "back", "\x08": "back", "\t": "tab", "\x1b": "esc", "\x15": "ctrl-u"}
LATE = re.compile(r"\x1b_[^\x1b]*\x1b\\|\x1b\[\?[\d;]*c|\x1b\[6;\d+;\d+t")   # the terminal's answers (image.py), too late to count
CSI = re.compile(r"\x1b(?:\[(<?)([0-9;]*)([A-Za-z~])|O([A-Z]))")


class Paste(str):
    """Text pasted (or a file dropped on the window: its path), whole."""


class Term:
    def __init__(self):
        self.raw = ""
        self.shown = None   # the last frame's lines and size
        self.pictures = image.Pictures()   # what it takes of them (image.py)
        self.placed = None   # the picture on it: where, its size, itself
        self.on = False

    # ── On and off ──
    def __enter__(self):
        if WINDOWS:
            k = ctypes.windll.kernel32
            self.modes = []
            for handle, bits in ((-11, 0x4), (-10, None)):   # stdout: escape sequences
                h, mode = k.GetStdHandle(handle), ctypes.c_uint32()
                if k.GetConsoleMode(h, ctypes.byref(mode)):
                    self.modes.append((h, mode.value))
                    if bits:
                        k.SetConsoleMode(h, mode.value | bits)
        else:
            self.fd = sys.stdin.fileno()
            self.was = termios.tcgetattr(self.fd)
            tty.setcbreak(self.fd)   # Ctrl-C still stops it
        self.on = True
        # The other screen, no cursor, pastes marked as such.
        self.write("\x1b[?1049h\x1b[?25l\x1b[?2004h\x1b[2J")
        self.pictures, self.raw = image.find(None if WINDOWS else self.fd)
        return self

    def __exit__(self, *exc):
        if not self.on:
            return
        self.on = False
        self.mouse(False)
        self.write((self.pictures.gone() if self.placed else "") + "\x1b[?2004l\x1b[?25h\x1b[0m\x1b[?1049l")
        if WINDOWS:
            for h, mode in self.modes:
                ctypes.windll.kernel32.SetConsoleMode(h, mode)
        else:
            termios.tcsetattr(self.fd, termios.TCSADRAIN, self.was)

    def write(self, s):
        sys.__stdout__.write(s)
        sys.__stdout__.flush()

    def mouse(self, on):
        """Clicks as ("mouse", column, row, "down" / "drag" / "up"), from 0."""
        self.write("\x1b[?1002h\x1b[?1006h" if on else "\x1b[?1006l\x1b[?1002l")

    # ── Only a window has these (window.py) ──
    pick = None   # the system's file dialog

    def title(self, name):
        pass

    # ── Out ──
    def size(self):
        """(columns, rows)"""
        return shutil.get_terminal_size((80, 24))

    def frame(self, lines, cursor=None, picture=None, spots=()):
        """The whole screen: only the lines that changed go out. cursor: (column, row) of a field's.
        picture: (column, row, columns, rows, (w, h, rgb)), over spaces of the lines.
        spots: what can be clicked, a window's only."""
        cols, rows = self.size()
        lines = [draw.clip(s, cols) for s in lines[:rows]]
        lines += [""] * (rows - len(lines))
        old = self.shown if self.shown and self.shown[1] == (cols, rows) else None
        out = ""
        if self.placed and (not old or not picture or picture[:4] != self.placed[:4]):
            out, old, self.placed = self.pictures.gone(), None, None   # the characters under it all anew
        out += "" if old else "\x1b[0m\x1b[2J"
        over = False   # a line the picture stands on was written: that wipes it
        for i, s in enumerate(lines):
            if not old or old[0][i] != s:
                over = over or bool(picture) and picture[1] <= i < picture[1] + picture[3]
                out += f"\x1b[{i + 1};1H\x1b[0m{s}\x1b[0m\x1b[K" if draw.width(s) < cols else f"\x1b[{i + 1};1H\x1b[0m{s}\x1b[0m"
        if picture and (not self.placed or picture[4] is not self.placed[4] or over):
            out += f"\x1b[{picture[1] + 1};{picture[0] + 1}H" + self.pictures.show(picture[4], picture[2], picture[3])
            self.placed = picture
        out += f"\x1b[{cursor[1] + 1};{cursor[0] + 1}H\x1b[?25h" if cursor else "\x1b[?25l"
        self.shown = (lines, (cols, rows))
        self.write("\x1b[?2026h" + out + "\x1b[?2026l")   # all at once, where the terminal can

    # ── In ──
    def _more(self, timeout):
        """What was typed within `timeout` s, added to self.raw; whether anything."""
        if WINDOWS:
            end = time.time() + timeout
            while not msvcrt.kbhit():
                if time.time() >= end:
                    return False
                time.sleep(0.01)
            while msvcrt.kbhit():
                c = msvcrt.getwch()
                if c in "\x00\xe0" and msvcrt.kbhit():   # a key of its own: its second half says which
                    k = WIN.get(msvcrt.getwch())
                    if k:
                        self.raw += next(f"\x1b[{seq}" for seq, name in NAMES.items() if name == k)
                    continue
                if c == "\x03":
                    raise KeyboardInterrupt
                self.raw += c
            return True
        if not select.select([self.fd], [], [], timeout)[0]:
            return False
        data = self.rest + os.read(self.fd, 4096)
        if data == b"":
            raise EOFError   # the terminal is gone
        # A letter cut in the middle waits for its other half.
        cut = 0
        for n in range(1, min(4, len(data)) + 1):
            b = data[-n]
            if b & 0xC0 == 0xC0:
                need = 2 if b < 0xE0 else 3 if b < 0xF0 else 4
                cut = n if need > n else 0
                break
            if b < 0x80:
                break
        self.rest = data[len(data) - cut:] if cut else b""
        self.raw += (data[:len(data) - cut] if cut else data).decode(errors="replace")
        return True

    rest = b""

    def key(self, timeout=None):
        """The next key: a character, a name ("up", "enter", "s-left" ...), a Paste, ("mouse", ...);
        "resize" when the window's size changed, None when nothing came in `timeout` s."""
        end = None if timeout is None else time.time() + timeout
        while True:
            k = self._next()
            if k is not None:
                return k
            left = 0.25 if end is None else min(0.25, end - time.time())
            if left <= 0:
                return None
            if self.raw and not self._more(0.05) and self.raw[0] == "\x1b" and not self.raw.startswith("\x1b[200~"):
                # Escape by itself, or something unknown: not waited for any more.
                alone = len(self.raw) == 1
                self.raw = self.raw[1:] if alone else ""
                if alone:
                    return "esc"
                continue
            if not self.raw and not self._more(left) and self.shown and self.shown[1] != tuple(self.size()):
                return "resize"

    def _next(self):
        s = self.raw
        if not s:
            return None
        if s.startswith("\x1b[200~"):   # a paste, to its end
            stop = s.find("\x1b[201~")
            if stop < 0:
                return None
            self.raw = s[stop + 6:]
            return Paste(s[6:stop])
        if s[0] == "\x1b":
            m = LATE.match(s)
            if m:
                self.raw = s[m.end():]
                return self._next()
            m = CSI.match(s)
            if not m:
                if len(s) > 1 and s[1] not in "[O":   # Alt with a key: the key
                    self.raw = s[1:]
                    return self._next()
                return None
            self.raw = s[m.end():]
            if m[1]:
                b, x, y = (int(v) for v in m[2].split(";"))
                if b >= 64:
                    return "up" if b == 64 else "down" if b == 65 else self._next()   # the wheel
                return ("mouse", x - 1, y - 1, "up" if m[3] == "m" else "drag" if b & 32 else "down")
            num, _, mod = m[2].partition(";") if m[2] else ("", "", "")
            name = NAMES.get(m[4] or (num + "~" if m[3] == "~" else m[3]))
            if not name:
                return self._next()
            return ("s-" if mod == "2" else "") + name
        self.raw = s[1:]
        c = s[0]
        if c in CHARS:
            return CHARS[c]
        if c < " ":
            return self._next()
        return c
