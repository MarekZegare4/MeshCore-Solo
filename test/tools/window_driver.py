"""Drives the menus' window from inside, for test_tools.py: a hidden one, clicked and typed at as Tk
would say it. Run with a simulated device's port; ends with 0, or 77 where no window can be opened."""

import sys
import threading
import time
import traceback
from pathlib import Path
from types import SimpleNamespace as Event

sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent / "tools/solo"))
import app
import draw
import window

port, touch, gpx = sys.argv[1], sys.argv[2], sys.argv[3]
failed = []


class Hidden(window.Window):
    def __init__(self):
        super().__init__()
        self.root.withdraw()
        kept = [""]   # not the clipboard of whoever runs the tests
        self.root.clipboard_clear = lambda: None
        self.root.clipboard_append = lambda s: kept.__setitem__(0, s)
        self.root.clipboard_get = lambda: kept[0]


class Driver:
    def __init__(self, win):
        self.w = win

    def do(self, fn):
        """fn() on the window's own thread; its value."""
        value, done = [], threading.Event()
        self.w.calls.put((fn, value, done))
        assert done.wait(10) and value, "it went wrong there"
        return value[0]

    def text(self):
        shown = self.w.shown
        return "\n".join(draw.ESC.sub("", s) for s in shown[0]) if shown else ""

    def wait(self, says, not_=""):
        end = time.time() + 20
        while time.time() < end:
            t = self.text()
            if says in t and not (not_ and not_ in t):
                return t
            time.sleep(0.03)
        raise AssertionError(f"never {says!r}:\n{self.text()}")

    def click(self, says, times=1):
        self.wait(says)
        r, line = next((i, s) for i, s in enumerate(self.text().splitlines()) if says in s)
        e = Event(x=self.w.x(draw.width(line[:line.index(says)])) + 3, y=self.w.y(r) + 3)
        for _ in range(times):
            self.do(lambda: (self.w.on_mouse(e, "down"), self.w.on_mouse(e, "up")))
            time.sleep(0.1)

    def key(self, sym, char="", state=0):
        self.do(lambda: (self.w.on_key(Event(keysym=sym, char=char, state=state)), 1))


def drive(d):
    w = d.w
    d.wait("Console")
    assert w.root.title().endswith("– Solo")
    # A row: one click takes it, another opens it.
    d.click("Console")
    d.wait("▌ Console")
    d.click("Console")
    d.wait("Any command of the device's")
    for c in "get name":
        d.key("x", c)
    assert d.wait("> get name")
    d.key("Return")
    d.wait("> get name\n > ")   # and its answer
    # Chosen with the mouse, copied, pasted.
    r = next(i for i, s in enumerate(d.text().splitlines()) if "get name" in s)
    d.do(lambda: [w.on_mouse(Event(x=w.x(c) + 2, y=w.y(r) + 2), how) for c, how in ((3, "down"), (10, "drag"), (10, "up"))])
    kept = d.do(lambda: (w.copy(), w.root.clipboard_get())[1])
    assert kept == "get name", kept
    d.do(lambda: (w.paste(), 1))
    d.wait(" > get name\n")
    d.click("Esc back")   # the keys said at the bottom are clicked too
    d.wait("Q quit")
    # A file by the system's dialog.
    from tkinter import filedialog
    filedialog.askopenfilename = lambda **kw: gpx
    d.click("Open a GPX", 2)
    d.click("P another file")
    d.wait("points", "Name")
    assert any(0x2800 < ord(c) < 0x2900 for c in d.text())
    # Other sizes: what's shown is drawn for each.
    for by in (6, -9, 0):
        before = w.grid
        d.do(lambda: (w.larger(by), 1))
        end = time.time() + 5
        while (len(w.shown[0]) if w.shown else 0) != w.grid[1] and time.time() < end:
            time.sleep(0.03)
        assert w.grid != before and len(w.shown[0]) == w.grid[1]
    took = d.do(lambda: (lambda t, f: (w.afresh(), w.root.update_idletasks(), time.time() - t)[2])(time.time(), w.shown))
    print(f"drawn whole in {took * 1000:.0f} ms")
    d.key("Escape")
    d.key("Escape")
    d.wait("Q quit")
    # The screen, its own pixels; a touch one takes the mouse where it points.
    d.click("Live screen", 2)
    d.wait("S save a PNG")
    end = time.time() + 10
    while not w.photo_at and time.time() < end:
        time.sleep(0.03)
    x, y, wide, high = w.photo_at
    assert (wide % 128, high % 64) == (0, 0) or touch == "yes", (wide, high)
    if touch == "yes":
        w.pressed_at = []
        ask, w_app = running[0].cli.__class__.run, running[0]
        w_app.cli.__class__.run = lambda self, cmd: (w.pressed_at.append(cmd), ask(self, cmd))[1]
        d.do(lambda: [w.on_mouse(Event(x=x + wide * 3 // 4, y=y + high // 4), how) for how in ("down", "up")])
        end = time.time() + 5
        while "touch up" not in w.pressed_at and time.time() < end:
            time.sleep(0.03)
        assert w.pressed_at[:2] == ["touch 240 60", "touch up"], w.pressed_at
    d.click("Q back")
    d.wait("Q quit")
    d.do(lambda: (w.close(), 1))


running = []


def menus(win):
    def go():
        try:
            drive(Driver(win))
        except BaseException:
            failed.append(traceback.format_exc())
            win.closed = True
            win.keys.put(None)
    was = app.App.__init__
    app.App.__init__ = lambda self, *a: (running.append(self), was(self, *a))[1]
    threading.Thread(target=go, daemon=True).start()
    app.run(port, win)


window.Window = Hidden
try:
    window.run(menus)
except SystemExit as e:
    if "indow" not in str(e):   # none can be opened, or no Tk
        raise
    print(e)
    sys.exit(77)
if failed:
    sys.exit(failed[0])
