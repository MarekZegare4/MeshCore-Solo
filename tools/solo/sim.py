"""
A Solo device without one: the whole firmware as a program (the envs
sim_device... in variants/sim/platformio.ini), for each kind of screen and
buttons the solo builds have. The menus' "Try a device" and `solo sim` start
one; the tools' tests (test/tools) too.

It has no radio around it, and what it measures is made up; the rest is the
firmware as it runs on the board. PlatformIO builds it from this folder's
sources, the first time in under a minute. Not on Windows (no pseudo-terminals
there; WSL has them).
"""

import os
import re
import select
import shutil
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path
from typing import NamedTuple

import place
import say

ROOT = Path(place.REPO or os.curdir)   # without the sources build() says so
PROGRAM = Path(os.environ.get("SIM_DEVICE") or ROOT / ".pio/build/sim_device/program")
KEPT = Path(os.environ.get("SOLO_SIM_FOLDER") or ROOT / "tools/sim")   # each one's files, between starts


class Kind(NamedTuple):
    key: str
    env: str
    name: str
    boards: str
    w: int
    h: int
    control: str
    paper: bool = False   # e-ink: black on white
    files: int = 75       # about how many a build compiles, for the bar
    board: str = ""       # its SIM_BOARD: one program, laid out for another board (sim_main.cpp)


JOYSTICK, BUTTON, TOUCH = "joystick", "one button", "touch"
KINDS = [Kind("oled", "sim_device", "OLED", "Wio Tracker L1", 128, 64, JOYSTICK),
         Kind("button", "sim_device_button", "OLED, one button", "Heltec V3 and V4, ProMicro", 128, 64, BUTTON),
         Kind("l2", "sim_device_l2", "Colour touch screen", "Wio Tracker L2", 320, 240, TOUCH, files=590),
         Kind("x2", "sim_device_l2", "Colour screen, larger letters", "MeshPager X2", 320, 240, TOUCH, files=590, board="x2"),
         Kind("square", "sim_device_square", "Square OLED", "Muzi Base", 128, 128, JOYSTICK),
         Kind("t1", "sim_device_t1", "Small LCD, one button", "Heltec T1", 160, 80, BUTTON),
         Kind("eink", "sim_device_eink", 'E-ink 2.13"', "Wio Tracker L1 E-ink, landscape", 250, 122, JOYSTICK, True),
         Kind("portrait", "sim_device_eink_portrait", 'E-ink 2.13", upright', "Wio Tracker L1 E-ink, portrait", 122, 250, JOYSTICK, True),
         Kind("eink42", "sim_device_eink42", 'E-ink 4.2"', "Wio Tracker L1 with that panel", 400, 300, JOYSTICK, True),
         Kind("eink426", "sim_device_eink426", 'E-ink 4.26"', "Wio Tracker L1 with that panel", 800, 480, JOYSTICK, True),
         Kind("techo", "sim_device_techo", 'E-ink 1.54", one button', "LilyGO T-Echo", 200, 200, BUTTON, True)]


# ── Building it ───────────────────────────────────────────────────────────────
SOURCES = ("examples/companion_radio", "src", "variants/sim", "lib", "platformio.ini", "solo")


def program(kind):
    return PROGRAM if kind.env == "sim_device" else ROOT / ".pio/build" / kind.env / "program"


def stale(kind):
    """Not built yet, or the sources changed since."""
    try:
        made = program(kind).stat().st_mtime
    except OSError:
        return True
    for top in SOURCES:
        p = ROOT / top
        for f in p.rglob("*") if p.is_dir() else [p]:
            if f.suffix in (".h", ".c", ".cpp", ".ini") and "web" not in f.parts and f.stat().st_mtime > made:
                return True
    return False


def pio():
    """PlatformIO's command: installed, or brought by uv."""
    own = Path.home() / ".platformio/penv/bin/pio"
    exe = shutil.which("pio") or (str(own) if own.exists() else None)
    if exe:
        return [exe]
    if shutil.which("uv"):
        return ["uv", "tool", "run", "--from", "platformio", "pio"]
    sys.exit("The simulator is built with PlatformIO, which isn't on this computer.\n"
             "It comes by itself with uv (docs.astral.sh/uv), or: pip install platformio")


def build(kind):
    """kind's program, made anew when the sources changed since."""
    if not place.REPO:
        sys.exit(place.NO_SOURCES)
    if os.name == "nt":
        sys.exit("The simulator needs macOS or Linux; on Windows it runs in WSL.")
    if not stale(kind):
        return program(kind)
    say.progress(f"building the firmware for this computer: {kind.name}")
    try:
        p = subprocess.Popen([*pio(), "run", "-d", str(ROOT), "-e", kind.env], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                             stderr=subprocess.STDOUT, text=True, encoding="utf-8", errors="replace")
    except OSError as e:
        sys.exit(f"PlatformIO didn't start: {e}")
    out, n = [], 0
    try:
        for line in p.stdout:
            out.append(line)
            if line.startswith("Compiling "):
                n += 1
                say.progress(f"building the firmware for this computer: {kind.name}", min(n, kind.files - 1), kind.files)
        code = p.wait()
    finally:
        if p.poll() is None:
            p.kill()
        say.done()
    if code or not program(kind).exists():
        wrong = [s.strip() for s in out if re.search(r"\berror\b", s, re.I)] or [s.strip() for s in out[-12:]]
        sys.exit("The firmware didn't build:\n" + "\n".join(wrong[:12]))
    program(kind).touch()   # a build that had nothing to do leaves its time
    return program(kind)


WALK = "50.0614,19.9372,220,160"   # its GPS: round Kraków's main square, as the site's simulator is there


def folder(kind):
    return KEPT / kind.key


def begun(kind):
    """It has files from an earlier start."""
    return (folder(kind) / "sim_data").is_dir()


def afresh(kind):
    """Its files gone: the next start is a new device's first."""
    shutil.rmtree(folder(kind), ignore_errors=True)


def start(kind):
    return SimDevice(folder(kind), program=build(kind), env={"SIM_WALK": WALK, "SIM_BOARD": kind.board})


class SimDevice:
    """The firmware running, a pseudo-terminal its USB port (`port`), which the tools open like any
    other. It restarts as a board does (the port stays) and keeps its files in `folder` between
    starts. lose(frame): called with each frame it sends (its payload); True loses it on the way."""

    def __init__(self, folder=None, lose=None, program=None, env=None):
        import tty   # not on Windows
        self.program = program or PROGRAM
        self._env = {**os.environ, **(env or {})}
        self._tmp = None if folder else tempfile.TemporaryDirectory(prefix="solo-sim-")
        self.folder = Path(folder or self._tmp.name)
        self.folder.mkdir(parents=True, exist_ok=True)
        self.lose = lose
        self.restarts = 0
        self.crashed = None   # what it said as it went, when it wasn't a restart
        self._master, self._slave = os.openpty()   # the slave held open: the port outlives who opens it
        tty.setraw(self._slave)
        self.port = os.ttyname(self._slave)
        self._closing = False
        self._start()
        self._in = threading.Thread(target=self._to_device, daemon=True)
        self._in.start()
        self._out = threading.Thread(target=self._from_device, daemon=True)
        self._out.start()

    def _start(self):
        self._log = open(self.folder / "log.txt", "ab")
        self._proc = subprocess.Popen([self.program], cwd=self.folder, stdin=subprocess.PIPE,
                                      stdout=subprocess.PIPE, stderr=self._log, env=self._env)

    def _to_device(self):
        while not self._closing:
            try:
                if not select.select([self._master], [], [], 0.1)[0]:
                    continue
                data = os.read(self._master, 4096)
            except OSError:
                return
            try:
                os.write(self._proc.stdin.fileno(), data)
            except (OSError, ValueError):
                pass   # restarting: lost, as on a port that is gone

    def _from_device(self):
        while True:
            data = os.read(self._proc.stdout.fileno(), 65536)
            if data:
                self._put(data)
                continue
            code = self._proc.wait()
            self._log.close()
            if self._closing:
                return
            if code != 0:   # a restart is exit(0) (SimMainBoard.h)
                self.crashed = (self.folder / "log.txt").read_text(errors="replace")[-6000:] or f"exit code {code}"
                return
            self.restarts += 1
            self._start()

    def _put(self, data):
        # Each write of the device's is whole frames or plain text.
        if self.lose and data[:1] == b">":
            kept, at = b"", 0
            while at < len(data) and data[at:at + 1] == b">":
                head = data[at:at + 3]
                while len(head) < 3 or len(data) < at + 3 + (head[1] | head[2] << 8):   # cut by the pipe's end
                    data += os.read(self._proc.stdout.fileno(), 65536)
                    head = data[at:at + 3]
                end = at + 3 + (head[1] | head[2] << 8)
                if not self.lose(data[at + 3:end]):
                    kept += data[at:end]
                at = end
            data = kept + data[at:]
        at = 0
        while at < len(data):
            at += os.write(self._master, data[at:])

    def close(self):
        if self._closing:
            return
        self._closing = True
        self._proc.kill()
        self._out.join(5)
        self._in.join(5)   # a port being read can't be closed: it would wait for good
        os.close(self._master)   # before the slave, which waits for what it still holds to be read
        os.close(self._slave)
        if self._tmp:
            self._tmp.cleanup()

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()


def cmd_sim(args):
    if not args.kind:
        wide = max(len(k.key) for k in KINDS)
        print("\n".join(f"  {k.key:<{wide}}  {k.name} ({k.w}x{k.h}, {k.control}): {k.boards}" for k in KINDS))
        return
    kind = next(k for k in KINDS if k.key == args.kind)
    if args.fresh:
        afresh(kind)
    with start(kind) as d:
        print(f"{d.port}   (Ctrl-C to end)", flush=True)
        while not d.crashed:
            time.sleep(0.5)
        sys.exit("The firmware went down:\n" + d.crashed)
