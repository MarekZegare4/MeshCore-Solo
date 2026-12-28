"""
The menus in a window of their own instead of a terminal: `solo window`. The
same screens (app.py), drawn on a grid of characters, so nothing is in one and
missing in the other. What a window adds: rows and keys to click, the device's
screen in its own pixels, the system's file dialog, copy and paste.

Tk only, which comes with Python (on some Linuxes as the package python3-tk).
Tk wants the main thread, so the menus run in another one: a long job doesn't
freeze the window. Window is what they know of it, the same as term.Term.
"""

import math
import queue
import re
import sys
import threading
import time
import traceback

import draw
from term import Paste

BACK, HOVER, MARKED = (17, 18, 16), (38, 39, 34), (74, 62, 28)
FONTS = ("Menlo", "Cascadia Mono", "Consolas", "DejaVu Sans Mono", "Liberation Mono", "Noto Sans Mono", "Ubuntu Mono", "Courier New")
SIZE, SIZES = 13, (8, 32)      # points
CELLS = (112, 38)              # columns and rows to begin with
MARGIN = 12                    # pixels round the grid
BUSY_S = 0.7                   # this long without asking for a key: a job runs
MAC = sys.platform == "darwin"
KEYS = {"Up": "up", "Down": "down", "Left": "left", "Right": "right", "Home": "home", "End": "end", "Prior": "pgup", "Next": "pgdn",
        "Return": "enter", "KP_Enter": "enter", "Escape": "esc", "BackSpace": "back", "Delete": "del", "Tab": "tab", "ISO_Left_Tab": "backtab",
        "KP_Up": "up", "KP_Down": "down", "KP_Left": "left", "KP_Right": "right", "KP_Home": "home", "KP_End": "end", "KP_Delete": "del"}
SHIFTED = ("up", "down", "left", "right", "home", "end", "enter")
NO_TK = ("A window needs Tk, which this Python doesn't have: run it with uv (uv run tools/solo window),\n"
         "or install it (Debian, Ubuntu: apt install python3-tk; Homebrew: brew install python-tk).")


def colour(rgb):
    return "#%02x%02x%02x" % tuple(rgb)


def mix(a, b, t):
    return tuple(round(x + (y - x) * t) for x, y in zip(a, b))


# ── A line of the menus, taken apart ──────────────────────────────────────────
def cells(line):
    """[(column, columns, text, ink, paper or None, bold)], one a character, from a line with its colours."""
    out, at, ink, paper, bold, i = [], 0, draw.WHITE, None, False, 0
    while i < len(line):
        m = draw.ESC.match(line, i)
        if m:
            i = m.end()
            if m[0].endswith("m"):
                codes = [int(c or 0) for c in m[0][2:-1].split(";")]
                while codes:
                    c = codes.pop(0)
                    if c == 0:
                        ink, paper, bold = draw.WHITE, None, False
                    elif c == 1:
                        bold = True
                    elif c in (38, 48) and codes[:1] == [2]:
                        rgb, codes = tuple(codes[1:4]), codes[4:]
                        ink, paper = (rgb, paper) if c == 38 else (ink, rgb)
            continue
        c, wide = line[i], draw.char_width(line[i])
        i += 1
        if wide:
            out.append((at, wide, c, ink, paper, bold))
            at += wide
        elif out:   # an accent, an emoji's joiner: with the one before
            a, w, text, *how = out[-1]
            out[-1] = (a, w, text + c, *how)
    return out


def runs(line):
    """[(column, columns, text, ink, paper, bold)]: neighbours that look the same together, spaces of the background left out."""
    out = []
    for at, wide, c, ink, paper, bold in cells(line):
        plain = ord(c[0]) < 0x500 and len(c) == 1   # letters, which the font has at its own width
        if out:
            a, w, text, *how = out[-1]
            if a + w == at and how == [ink, paper, bold] and (plain and out_plain or c == text[0] and c[0] in SOLID):
                out[-1] = (a, w + wide, text + c, *how)
                continue
        if c == " " and not paper:
            continue
        out.append((at, wide, c, ink, paper, bold))
        out_plain = plain
    return [(a, w - (len(t) - len(t.rstrip(" ")) if not how[1] else 0), t if how[1] else t.rstrip(" "), *how) for a, w, t, *how in out]


# Characters that are shapes: drawn as such, to the pixel, for a font leaves seams between them.
# (left, top, right, bottom) of the character's box.
SHAPES = {"▀": [(0, 0, 1, .5)], "▐": [(.5, 0, 1, 1)], "▔": [(0, 0, 1, .125)]}
SHAPES.update({chr(0x2580 + n): [(0, 1 - n / 8, 1, 1)] for n in range(1, 9)})        # ▁ to █
SHAPES.update({chr(0x2590 - n): [(0, 0, n / 8, 1)] for n in range(1, 8)})            # ▏ to ▉
_Q = [(0, 0, .5, .5), (.5, 0, 1, .5), (0, .5, .5, 1), (.5, .5, 1, 1)]
SHAPES.update({c: [q for i, q in enumerate(_Q) if n >> i & 1] for n, c in enumerate(draw.QUAD) if c not in SHAPES and c != " "})
SHADES = {"░": 0.16, "▒": 0.4, "▓": 0.7}
SOLID = "█▀▄▔░▒▓▁▂▃▅▆▇─"   # as one, when side by side
ARMS = {"─": "lr", "│": "ud", "┌": "dr", "┐": "dl", "└": "ur", "┘": "ul", "├": "udr", "┤": "udl", "┬": "lrd", "┴": "lru", "┼": "udlr",
        "╭": "dr", "╮": "dl", "╰": "ur", "╯": "ul"}
ROUND = "╭╮╰╯"
ARROWS = {"↑": "up", "↓": "down", "←": "left", "→": "right"}
NAMED = {"Enter": "enter", "Esc": "esc", "Space": " ", "Ctrl-U": "ctrl-u", "Del": "del", "Tab": "tab"}


def hint_spots(hints, row):
    """Where the keys said at the bottom are, to click: [(column, row, columns, rows, key)].
    One key takes its whole hint; "↑↓" or "+ -" each its own character."""
    out, at = [], 1
    for keys, what in hints:
        wide = draw.width(keys) + 1 + draw.width(what)
        one = NAMED.get(keys) or (keys.lower() if len(keys) == 1 and keys not in ARROWS else None)
        if one:
            out.append((at, row, wide, 1, one))
        else:
            for m in re.finditer(r"[↑↓←→]|[^\s↑↓←→]+", keys):
                k = ARROWS.get(m[0]) or NAMED.get(m[0]) or (m[0].lower() if len(m[0]) == 1 else None)
                if k:
                    out.append((at + m.start(), row, len(m[0]), 1, k))
        at += wide + 3
    return out


class Mouse(tuple):
    """("mouse", column, row, "down" / "drag" / "up"); .on: where on the picture, 0..1 across and down."""
    on = None


class Pictures:
    """As image.Pictures: how large a picture comes out. Whole pixels, so that none is blurred."""
    how = "window"

    def __init__(self, win):
        self.win = win

    def zoom(self, w, h, cols, rows):
        """(times larger, times smaller)"""
        k = min(cols * self.win.cw / w, rows * self.win.ch / h)
        return (int(k), 1) if k >= 1 else max(((a, b) for b in (2, 3, 4, 5) for a in range(1, b) if a / b <= k), key=lambda z: z[0] / z[1], default=(1, 6))

    def fit(self, w, h, cols, rows):
        up, down = self.zoom(w, h, cols, rows)
        return max(1, min(cols, math.ceil(w * up / down / self.win.cw))), max(1, min(rows, math.ceil(h * up / down / self.win.ch)))


class Window:
    def __init__(self):
        import tkinter
        from tkinter import font
        self.tk = tkinter
        self.root = root = tkinter.Tk(className="Solo")
        root.title("Solo")
        root.configure(bg=colour(BACK))
        have = set(font.families())
        self.family = next((f for f in FONTS if f in have), font.nametofont("TkFixedFont").actual("family"))
        self.canvas = tkinter.Canvas(root, bg=colour(BACK), highlightthickness=0, bd=0)
        self.canvas.pack(fill="both", expand=True)
        self.pictures = Pictures(self)
        self.keys = queue.Queue()
        self.calls = queue.Queue()     # (function, [its value], done): for the window's own thread
        self.next = None               # the newest frame, not drawn yet
        self.shown = None              # (lines, cursor, picture, spots) on the canvas
        self.rows_drawn = []
        self.photo = self.photo_of = None
        self.photo_at = None           # its left, top, width and height in pixels
        self.spots, self.hot = [], None
        self.mouse_on = self.pressed = False
        self.marked = None             # the text chosen with the mouse: (from, to), each (row, column)
        self.asked = time.time()       # when the menus last waited for a key
        self.waiting = False
        self.closed = False
        self.name = ""
        self.wheel = 0.0
        self.points = SIZE
        self.font_set()
        wide, high = (round(CELLS[0] * self.cw) + 2 * MARGIN, CELLS[1] * self.ch + 2 * MARGIN)
        wide, high = min(wide, root.winfo_screenwidth() - 80), min(high, root.winfo_screenheight() - 140)
        root.geometry(f"{wide}x{high}")
        root.minsize(round(60 * self.cw) + 2 * MARGIN, 20 * self.ch + 2 * MARGIN)
        self.pixels = (wide, high)
        self.measure()
        self.bind()

    def bind(self):
        root, c = self.root, self.canvas
        root.protocol("WM_DELETE_WINDOW", self.close)
        root.report_callback_exception = self.went_wrong
        root.bind("<KeyPress>", self.on_key)
        c.bind("<Configure>", self.on_size)
        for seq, how in (("<ButtonPress-1>", "down"), ("<B1-Motion>", "drag"), ("<ButtonRelease-1>", "up")):
            c.bind(seq, lambda e, how=how: self.on_mouse(e, how))
        c.bind("<Motion>", self.on_move)
        c.bind("<Leave>", lambda e: self.hover(None))
        c.bind("<MouseWheel>", lambda e: self.on_wheel(e.delta / (1 if MAC and abs(e.delta) < 120 else 120)))
        c.bind("<Button-4>", lambda e: self.on_wheel(1))
        c.bind("<Button-5>", lambda e: self.on_wheel(-1))
        try:   # Tk 9: a touchpad's scrolling, in pixels, down in the lower half
            c.bind("<TouchpadScroll>", lambda e: self.on_wheel(((e.delta & 0xFFFF) ^ 0x8000) / self.ch - 0x8000 / self.ch))
        except self.tk.TclError:
            pass
        cmd = "Command" if MAC else "Control"
        does = [("Copy", "c", self.copy), ("Paste", "v", self.paste), ("Larger letters", "plus", lambda: self.larger(1)),
                ("Smaller letters", "minus", lambda: self.larger(-1)), ("As at first", "0", lambda: self.larger(0))]
        for _, key, fn in does + [("", "equal", lambda: self.larger(1))]:
            root.bind(f"<{cmd}-{key}>", lambda e, fn=fn: (fn(), "break")[1])
        if MAC:   # there always is a menu bar: with these in it, not the interpreter's
            bar = self.tk.Menu(root)
            for title, part in (("Edit", does[:2]), ("View", does[2:])):
                menu = self.tk.Menu(bar, tearoff=False)
                for name, key, fn in part:
                    menu.add_command(label=name, command=fn, accelerator="Cmd+" + {"plus": "+", "minus": "-"}.get(key, key.upper()))
                bar.add_cascade(label=title, menu=menu)
            root.configure(menu=bar)
            root.createcommand("tk::mac::Quit", self.close)
        self.icon = self.tk.PhotoImage(width=64, height=64)
        self.icon.put(colour(BACK), to=(0, 0, 64, 64))
        self.icon.put(colour(draw.AMBER), to=(14, 12, 24, 52))
        self.icon.put(colour(draw.WHITE), to=(32, 40, 50, 46))
        root.iconphoto(True, self.icon)

    # ── The grid ──
    def font_set(self):
        from tkinter import font
        self.font = font.Font(root=self.root, family=self.family, size=self.points)
        self.fat = font.Font(root=self.root, family=self.family, size=self.points, weight="bold")
        self.cw = self.font.measure("M" * 100) / 100
        self.ch = max(self.font.metrics("linespace"), round(self.cw * 2))

    def measure(self):
        w, h = self.pixels
        self.grid = max(20, int((w - 2 * MARGIN) / self.cw)), max(8, int((h - 2 * MARGIN) / self.ch))
        self.left, self.top = round((w - self.grid[0] * self.cw) / 2), (h - self.grid[1] * self.ch) // 2

    def larger(self, by):
        self.points = max(SIZES[0], min(SIZES[1], self.points + by)) if by else SIZE
        self.font_set()
        self.afresh()

    def on_size(self, e):
        if (e.width, e.height) != self.pixels:
            self.pixels = e.width, e.height
            self.afresh()

    def afresh(self):
        self.measure()
        shown, self.shown, self.rows_drawn, self.photo_of, self.marked = self.shown, None, [], None, None
        self.canvas.delete("all")
        if shown and not self.next:
            self.paint(shown)   # what there is, till the menus draw for the new size

    def x(self, col):
        return self.left + round(col * self.cw)

    def y(self, row):
        return self.top + row * self.ch

    # ── Drawing (the window's thread) ──
    def paint(self, frame):
        lines, cursor, picture, spots = frame
        c = self.canvas
        if self.marked and any(lines[r:r + 1] != self.rows_drawn[r:r + 1] for r, _, _ in self.marked_rows()):
            self.mark(None)
        for i, line in enumerate(lines):
            if i >= len(self.rows_drawn) or self.rows_drawn[i] != line:
                c.delete(f"r{i}")
                self.paint_line(i, line)
        for i in range(len(lines), len(self.rows_drawn)):
            c.delete(f"r{i}")
        self.rows_drawn = list(lines)
        c.delete("cursor")
        if cursor:
            x, y = self.x(cursor[0]), self.y(cursor[1])
            c.create_rectangle(x, y + 1, x + 2, y + self.ch - 1, fill=colour(draw.AMBER), width=0, tags="cursor")
        self.paint_picture(picture)
        self.shown = frame
        if spots != self.spots:
            self.spots = spots
            self.hover(None)
        if self.name and self.root.title() != self.name:
            self.root.title(self.name)

    def paint_line(self, row, line):
        c, tag, y = self.canvas, f"r{row}", self.y(row)
        for at, wide, text, ink, paper, bold in runs(line):
            x, right, fill = self.x(at), self.x(at + wide), colour(ink)
            if paper:
                c.create_rectangle(x, y, right, y + self.ch, fill=colour(paper), width=0, tags=tag)
            first = text[0]
            if first in SHAPES:
                w = right - x
                for a, b, d, e in SHAPES[first]:
                    c.create_rectangle(x + round(a * w), y + round(b * self.ch), x + max(round(d * w), round(a * w) + 1), y + max(round(e * self.ch), round(b * self.ch) + 1),
                                       fill=fill, width=0, tags=tag)
            elif first in SHADES:
                c.create_rectangle(x, y, right, y + self.ch, fill=colour(mix(paper or BACK, ink, SHADES[first])), width=0, tags=tag)
            elif first in ARMS:
                self.paint_arms(first, x, y, right, fill, tag)
            elif 0x2800 < ord(first) < 0x2900:
                bits, dot = ord(first) - 0x2800, max(1, round(self.cw / 2 * 0.72))
                for n, (i, j) in enumerate(((0, 0), (0, 1), (0, 2), (1, 0), (1, 1), (1, 2), (0, 3), (1, 3))):
                    if bits >> n & 1:
                        px, py = x + round((i + .5) * self.cw / 2 - dot / 2), y + round((j + .5) * self.ch / 4 - dot / 2)
                        c.create_rectangle(px, py, px + dot, py + dot, fill=fill, width=0, tags=tag)
            elif ord(first) < 0x500:
                c.create_text(x, y + self.ch / 2, text=text, anchor="w", font=self.fat if bold else self.font, fill=fill, tags=tag)
            else:   # a sign another font may lend, at another width: in the middle of its place
                c.create_text((x + right) / 2, y + self.ch / 2, text=text, font=self.fat if bold else self.font, fill=fill, tags=tag)

    def paint_arms(self, c, x, y, right, fill, tag):
        mx, my, low = (x + right) // 2, y + self.ch // 2, y + self.ch
        ends = {"l": (x, my), "r": (right, my), "u": (mx, y), "d": (mx, low)}
        if c in ROUND:
            a, b = (ends[k] for k in ARMS[c])
            near = lambda p: (mx + max(-5, min(5, p[0] - mx)), my + max(-5, min(5, p[1] - my)))
            self.canvas.create_line(*a, *near(a), fill=fill, tags=tag)
            self.canvas.create_line(*near(a), mx, my, *near(b), smooth=True, fill=fill, tags=tag)
            self.canvas.create_line(*near(b), *b, fill=fill, tags=tag)
        elif c == "─":   # a whole row of them
            self.canvas.create_line(x, my, right, my, fill=fill, tags=tag)
        else:
            for k in ARMS[c]:
                self.canvas.create_line(mx, my, *ends[k], fill=fill, tags=tag)

    def paint_picture(self, picture):
        if not picture:
            self.canvas.delete("picture")
            self.photo = self.photo_of = self.photo_at = None
            return
        col, row, cols, rows, (w, h, rgb) = picture
        if self.photo_of and self.photo_of[4] is picture[4] and self.photo_of[:4] == picture[:4]:
            return
        photo = self.tk.PhotoImage(master=self.root, data=b"P6 %d %d 255\n" % (w, h) + bytes(rgb), format="ppm")
        up, down = self.pictures.zoom(w, h, cols, rows)
        photo = photo.zoom(up) if up > 1 else photo
        photo = photo.subsample(down) if down > 1 else photo
        left = self.x(col) + round((cols * self.cw - photo.width()) / 2)
        top = self.y(row) + (rows * self.ch - photo.height()) // 2
        self.canvas.delete("picture")
        self.canvas.create_image(left, top, image=photo, anchor="nw", tags="picture")
        self.photo, self.photo_of, self.photo_at = photo, picture, (left, top, photo.width(), photo.height())

    # ── Hands on it (the window's thread) ──
    def on_key(self, e):
        if MAC and e.state & 0x8:   # Command: the menu's
            return
        k = KEYS.get(e.keysym)
        if k:
            if e.state & 0x1:
                k = "backtab" if k == "tab" else "s-" + k if k in SHIFTED else k
            self.keys.put(k)
        elif e.char == "\x15":
            self.keys.put("ctrl-u")
        elif e.char and e.char.isprintable():
            for c in e.char:
                self.keys.put(c)
        self.tick_soon()

    def cell(self, e):
        return int((e.x - self.left) // self.cw), int((e.y - self.top) // self.ch)

    def spot(self, col, row):
        return next((s for s in self.spots if s[0] <= col < s[0] + s[2] and s[1] <= row < s[1] + s[3]), None)

    def on_mouse(self, e, how):
        col, row = self.cell(e)
        if how == "down":
            self.canvas.focus_set()
            self.mark(None)
            hit = self.spot(col, row)
            if hit:
                self.pressed = False
                self.keys.put(hit[4])
                return self.tick_soon()
            self.pressed = (row, col)
        elif not self.pressed:
            return
        if self.mouse_on:
            m = Mouse(("mouse", col, row, how))
            if self.photo_at:
                x, y, w, h = self.photo_at
                m.on = (e.x - x) / w, (e.y - y) / h
            self.keys.put(m)
            self.tick_soon()
        elif how == "drag" and (row, col) != self.pressed:
            self.mark((self.pressed, (row, col)))
        if how == "up":
            self.pressed = False

    def on_move(self, e):
        self.hover(self.spot(*self.cell(e)))

    def hover(self, spot):
        if spot == self.hot:
            return
        self.hot = spot
        self.canvas.delete("hover")
        self.canvas.configure(cursor="hand2" if spot else "")
        if spot:
            col, row, cols, rows, _ = spot
            self.canvas.create_rectangle(self.x(col) - 3, self.y(row), self.x(col + cols) + 3, self.y(row + rows), fill=colour(HOVER), width=0, tags="hover")
            self.canvas.tag_lower("hover")

    def on_wheel(self, by):
        self.wheel += by
        while abs(self.wheel) >= 1:
            self.keys.put("up" if self.wheel > 0 else "down")
            self.wheel -= math.copysign(1, self.wheel)
        self.tick_soon()

    def mark(self, area):
        self.marked = area
        self.canvas.delete("marked")
        if area:
            for row, a, b in self.marked_rows():
                self.canvas.create_rectangle(self.x(a), self.y(row), self.x(b), self.y(row + 1), fill=colour(MARKED), width=0, tags="marked")
            self.canvas.tag_lower("marked")

    def marked_rows(self):
        (r0, c0), (r1, c1) = sorted(self.marked)
        cols, rows = self.grid
        for r in range(max(0, r0), min(rows - 1, r1) + 1):
            yield r, max(0, c0) if r == r0 else 0, min(cols, c1 + 1) if r == r1 else cols

    def copy(self):
        if not self.marked or not self.shown:
            return
        lines = [cells(self.shown[0][r]) if r < len(self.shown[0]) else [] for r, _, _ in self.marked_rows()]
        text = "\n".join("".join(ch[2] for ch in line if a <= ch[0] < b).rstrip() for line, (_, a, b) in zip(lines, self.marked_rows()))
        self.root.clipboard_clear()
        self.root.clipboard_append(text)

    def paste(self):
        try:
            text = self.root.clipboard_get()
        except self.tk.TclError:
            return   # nothing, or not text
        self.keys.put(Paste(text))
        self.tick_soon()

    def close(self):
        if self.closed:
            return
        if self.busy():
            from tkinter import messagebox
            if not messagebox.askyesno("Solo", "It is still at work with the device. Close it anyway?", icon="warning", default="no", parent=self.root):
                return
        self.closed = True
        self.keys.put(None)

    def busy(self):
        return not self.waiting and time.time() - self.asked > BUSY_S

    def went_wrong(self, kind, value, trace):
        if issubclass(kind, KeyboardInterrupt):
            self.closed = True
            self.keys.put(None)
        else:
            traceback.print_exception(kind, value, trace)

    # ── Between the two threads ──
    def tick_soon(self):
        self.root.after(5, self.tick)

    def tick(self):
        while not self.calls.empty():
            fn, value, done = self.calls.get()
            try:
                value.append(fn())
            finally:
                done.set()
        frame, self.next = self.next, None
        if frame:
            self.paint(frame)

    # ── What the menus know (their own thread): as term.Term ──
    def __enter__(self):
        return self

    def __exit__(self, *exc):
        pass

    def size(self):
        return self.grid

    def title(self, name):
        self.name = f"{name} – Solo" if name else "Solo"

    def mouse(self, on):
        self.mouse_on = on

    def frame(self, lines, cursor=None, picture=None, spots=()):
        if self.closed:
            raise EOFError
        cols, rows = self.drawn_for = self.grid
        lines = [draw.clip(s, cols) for s in lines[:rows]]
        self.now = {s[4] for s in spots}
        self.next = (lines, cursor, picture, list(spots))

    def key(self, timeout=None):
        end = None if timeout is None else time.time() + timeout
        self.waiting = True
        try:
            while not self.closed:
                left = 0.1 if end is None else min(0.1, max(0, end - time.time()))
                try:
                    k = self.keys.get(timeout=left) if left else self.keys.get_nowait()
                except queue.Empty:
                    if self.drawn_for != self.grid:
                        return "resize"
                    if end is not None and time.time() >= end:
                        return None
                    continue
                if isinstance(k, tuple) and k[0] == "row" and k not in self.now:
                    continue   # clicked on a list that is gone by now
                if k is not None:
                    return k
            raise EOFError
        finally:
            self.waiting, self.asked = False, time.time()

    def pick(self, title, kinds):
        """The system's own dialog; the file's path, or "" when none was taken."""
        from tkinter import filedialog

        def ask():
            return filedialog.askopenfilename(parent=self.root, title=title, filetypes=[(" ".join(kinds), " ".join("*" + k for k in kinds)), ("All files", "*")])
        value, done = [], threading.Event()
        self.waiting = True
        self.calls.put((ask, value, done))
        while not done.wait(0.1):
            if self.closed:
                raise EOFError
        return value[0] if value and value[0] else ""


def run(menus):
    """menus(window) in a window, till either ends."""
    if sys.platform == "win32":   # its own pixels, not stretched ones
        import contextlib
        import ctypes
        with contextlib.suppress(AttributeError, OSError):
            ctypes.windll.shcore.SetProcessDpiAwareness(1)
    try:
        import tkinter
    except ImportError:
        sys.exit(NO_TK)
    try:
        win = Window()
    except tkinter.TclError as e:
        sys.exit(f"No window can be opened here: {e}")
    draw.STYLED, draw.DEPTH = True, 1 << 24   # whatever it was started from
    wrong = []

    def go():
        try:
            menus(win)
        except BaseException as e:   # said below, by the thread that can
            wrong.append(e)
            traceback.print_exc()
    work = threading.Thread(target=go, daemon=True)
    work.start()
    left = [None]

    def turn():
        win.tick()
        if win.closed and left[0] is None:
            win.root.withdraw()
            left[0] = time.time() + 5   # for the device to be let go
        if not work.is_alive() or (left[0] and time.time() > left[0]):
            if wrong and not win.closed:
                from tkinter import messagebox
                messagebox.showerror("Solo", f"Something went wrong: {wrong[0]!r}", parent=win.root)
            return win.root.destroy()
        win.root.after(20, turn)
    win.root.after(1, turn)
    if MAC:   # in front of the terminal it was started from
        win.root.lift()
        win.root.focus_force()
    win.root.mainloop()
    if wrong:
        sys.exit(1)
