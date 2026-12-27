"""
Real pictures in the terminals that show them: kitty's protocol (kitty,
Ghostty, Konsole) and iTerm2's (iTerm2, WezTerm, VS Code's terminal). Elsewhere
draw.py's pictures in characters stay. SOLO_PICTURES says which by hand:
kitty, iterm, or off.
"""

import base64
import os
import re
import select
import shutil
import sys
import time

import draw
import screenshot

KITTY, ITERM = "kitty", "iterm"
ASK = "\x1b_Gi=31,s=1,v=1,a=q,t=d,f=24;AAAA\x1b\\" "\x1b[16t" "\x1b[c"   # kitty's pictures? a character's size? what are you? (all answer the last)
ANSWER = re.compile(r"\x1b_G([^\x1b]*)\x1b\\|\x1b\[6;(\d+);(\d+)t|\x1b\[\?([\d;]*)c")
WAIT_S = 0.4      # for the answers; over a slow link the characters stay
MOST = 1600       # pixels across, at most: sharp enough, and quick
ID = 7


class Pictures:
    """What this terminal takes: `how` (None: no pictures) and its characters' shape."""

    def __init__(self, how=None, cell=None):
        self.how = how
        self.cell = cell or (8, 16)   # pixels
        self.last = None

    def fit(self, w, h, cols, rows):
        """(columns, rows) a w x h picture takes in that room, as large as it goes."""
        cw, ch = self.cell
        k = min(cols * cw / w, rows * ch / h)
        return max(1, min(cols, round(w * k / cw))), max(1, min(rows, round(h * k / ch)))

    def show(self, pic, cols, rows):
        """The sequence that puts pic (w, h, rgb) at the cursor, over cols x rows characters."""
        if not self.last or self.last[0] is not pic or self.last[1] != (cols, rows):
            w, h, rgb = pic
            # Made larger here, whole pixels at a time: the terminal alone would blur them.
            scale = max(1, min(-(-cols * self.cell[0] // w), MOST // w))
            data = base64.b64encode(screenshot.png(w, h, rgb, scale, quick=True)).decode()
            self.last = pic, (cols, rows), (_kitty if self.how == KITTY else _iterm)(data, cols, rows)
        return self.last[2]

    def gone(self):
        """The sequence that takes the picture off; iTerm2's go with the characters they stand on."""
        self.last = None
        return f"\x1b_Ga=d,d=I,i={ID},q=2\x1b\\" if self.how == KITTY else ""


def _kitty(data, cols, rows):
    head = f"a=T,f=100,i={ID},p=1,c={cols},r={rows},C=1,q=2,"
    out = []
    for at in range(0, len(data), 4096):
        out.append(f"\x1b_G{head}m={int(at + 4096 < len(data))};{data[at:at + 4096]}\x1b\\")
        head = ""
    return "".join(out)


def _iterm(data, cols, rows):
    size = len(data) * 3 // 4 - data.count("=")
    return (f"\x1b]1337;File=inline=1;size={size};width={cols};height={rows};preserveAspectRatio=0;doNotMoveCursor=1:{data}\x07")


def _cell(fd):
    """A character's (width, height) in pixels, as the system knows it."""
    try:
        import fcntl
        import struct
        import termios
        rows, cols, x, y = struct.unpack("HHHH", fcntl.ioctl(fd, termios.TIOCGWINSZ, bytes(8)))
        return (x / cols, y / rows) if rows and cols and x and y else None
    except (ImportError, OSError):
        return None


def told(text):
    """(kitty's pictures, sixels, a character's size) from the terminal's answers, and what else came."""
    kitty = sixel = False
    cell = None
    for m in ANSWER.finditer(text):
        if m[1] is not None:
            kitty = kitty or m[1].startswith("i=31") and m[1].endswith(";OK")
        elif m[2]:
            cell = (int(m[3]), int(m[2])) if int(m[2]) and int(m[3]) else None
        elif m[4] is not None:
            sixel = "4" in m[4].split(";")[1:]
    return kitty, sixel, cell, ANSWER.sub("", text)


def find(fd=None):
    """(Pictures, what was typed meanwhile). fd: the terminal's keys, not waiting for Enter; None: it can't be asked."""
    env = os.environ
    own = env.get("SOLO_PICTURES", "").lower()
    if own in (KITTY, ITERM):
        return Pictures(own, fd is not None and _cell(fd) or None), ""
    # tmux and screen draw everything themselves; Terminal has no pictures.
    if own or "NO_COLOR" in env or env.get("TMUX") or env.get("TERM", "").startswith(("screen", "tmux", "linux", "dumb")) \
            or env.get("TERM_PROGRAM") == "Apple_Terminal":
        return Pictures(), ""
    iterm = env.get("TERM_PROGRAM") in ("iTerm.app", "WezTerm") or env.get("LC_TERMINAL") == "iTerm2"
    if fd is None:
        return Pictures(ITERM if iterm else None), ""
    sys.__stdout__.write(ASK)
    sys.__stdout__.flush()
    got, end = b"", time.time() + WAIT_S
    while (left := end - time.time()) > 0 and not re.search(rb"\x1b\[\?[\d;]*c", got):
        if select.select([fd], [], [], left)[0]:
            more = os.read(fd, 4096)
            if not more:
                break
            got += more
    kitty, sixel, cell, typed = told(got.decode(errors="replace"))
    # VS Code's draws iTerm2's, and says it has sixels when its pictures are on.
    how = ITERM if iterm else KITTY if kitty else ITERM if sixel and env.get("TERM_PROGRAM") == "vscode" else None
    return Pictures(how, _cell(fd) or cell), typed


def put(pic):
    """A picture printed below the command that asked for it: real, or in characters."""
    cols, rows = shutil.get_terminal_size((80, 24))
    here = Pictures()
    if sys.stdin.isatty() and sys.stdout.isatty():
        if os.name == "nt":
            here, _ = find()
        else:
            import termios
            import tty
            fd = sys.stdin.fileno()
            was = termios.tcgetattr(fd)
            tty.setcbreak(fd)
            try:
                here, _ = find(fd)
            finally:
                termios.tcsetattr(fd, termios.TCSADRAIN, was)
    if not here.how:
        print("\n".join(draw.screen(*pic, cols, rows - 1)))
        return
    c, r = here.fit(*pic[:2], cols, rows - 2)
    # Room made for it first, so that nothing scrolls under it.
    sys.stdout.write("\n" * r + f"\x1b[{r}A" + here.show(pic, c, r) + f"\r\x1b[{r}B")
    sys.stdout.flush()
