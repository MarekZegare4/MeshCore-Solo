#!/usr/bin/env python3
"""
Tests on a device plugged in over USB: what the configurator and the host
tools drive (the CLI, settings, Home pages, quick messages, melodies,
waypoints, routes, screenshots), each test putting back what it changed.
Optionally builds and flashes a firmware first, so one command does a whole
iteration:

    uv run tools/hwtest.py                                  # the device plugged in
    uv run tools/hwtest.py --flash WioTrackerL1_companion_solo_dual
    uv run tools/hwtest.py --only settings,routes --port /dev/cu.usbmodem21101
    uv run tools/hwtest.py --reboot                         # also: settings survive a restart
    uv run tools/hwtest.py --list

--flash builds a test firmware (-D SOLO_TEST_HOOKS -D SOLO_HWTEST, in .pio/build-test, apart
from the release builds): it adds CLI commands for the tests that need a hand
on the device -- keys, a fake GPS fix, following a route (ui-core/TestHooks.h).
`ver` says "+test" on it. --release flashes the plain firmware instead; the
tests that need the hooks are skipped on it.

Flashing: an nRF52 board (a firmware.uf2 in the build) goes into its
bootloader by the 1200-baud touch and gets the UF2 copied to the drive that
appears; an ESP32 one through `pio run -t upload`. Before either the device
must answer as a Solo companion (an observer or repeater on that port does
not), and with more than one plugged in, --port says which.

Screenshots and a report go to .pio/hwtest/<board>-<time>/.
"""

import argparse
import datetime
import glob
import http.server
import json
import math
import os
import plistlib
import re
import socket
import struct
import subprocess
import sys
import signal
import threading
import time
import traceback
from pathlib import Path

sys.path[:0] = [str(Path(__file__).resolve().parent), str(Path(__file__).resolve().parent / "solo")]
import serial
import serial.tools.list_ports
from companion import (CLI_MIN_VER, CMD_RUN_CLI, PORT_GONE, RESP_CLI_REPLY, Cli, Companion, DeviceError,
                       device_info, read_screen, trail_head, trail_info, trail_read)
import config
import langpack
import route
import screenshot

ROOT = Path(__file__).resolve().parent.parent
PIO = os.path.expanduser("~/.platformio/penv/bin/pio")

# A build's flash or RAM this full or more is warned about (build()).
SIZE_WARN_PCT = 95
# Free heap left after the tests below which the memory check fails: a DM's
# signing takes ~8 KB of it (on the L1 at 5 KB free it failed, ERR 4).
HEAP_MIN = 8192

# Settings a test doesn't flip even for a moment: they delete messages or
# contacts, can power the device off, or send an advert.
SETTINGS_SKIP = {"messages.keep", "messages.expire", "contacts.expiry", "batt.shutdown", "advert.interval"}


class Fail(Exception):
    pass


def check(cond, msg):
    if not cond:
        raise Fail(msg)


class Skip(Exception):
    pass


# ── Device ───────────────────────────────────────────────────────────────────

def candidate_ports():
    out = []
    for p in serial.tools.list_ports.comports():
        if "usbmodem" in p.device or "ACM" in p.device or p.device.startswith("COM") or "usbserial" in p.device:
            if p.device.startswith("/dev/tty.") and sys.platform == "darwin":
                continue
            out.append(p.device)
    return out


def probe(port):
    """(board, firmware) when a Solo companion answers on `port`, else None."""
    try:
        dev = Companion(port, timeout=2.0)
    except PORT_GONE + (SystemExit,):
        return None
    try:
        info = device_info(dev)
        return info["board"], info["firmware"]
    except PORT_GONE + (DeviceError,):
        return None   # not a companion, or gone mid-way (a board restarting)
    finally:
        try:
            dev.close()
        except PORT_GONE:
            pass


def wait_port(timeout, gone_first=None, board=None, prefer=None):
    """The port of a Solo device once it answers (`board`: that board only,
    with others plugged in; `prefer`: tried first, listed or not: a simulated
    device's isn't); first waiting for `gone_first` to vanish."""
    end = time.time() + timeout
    if gone_first:   # an nRF52's port goes away as it restarts; an ESP32-S3's USB/JTAG port stays
        gone_by = time.time() + 3
        while time.time() < gone_by and gone_first in candidate_ports():
            time.sleep(0.3)
    while time.time() < end:
        ports = candidate_ports()
        if prefer and os.path.exists(prefer):
            ports = [prefer] + [p for p in ports if p != prefer]
        for p in ports:
            i = probe(p)
            if i and (board is None or i[0] == board):
                return p
        time.sleep(1)
    return None


class TaggedCli(Cli):
    """The CLI with each command tagged ("k3|get tx"): the device reflects the
    tag, so a reply is matched to its command. Without it one late or
    duplicated reply would shift every later one by one. Replies with another
    tag, and error frames (which the CLI never sends: they belong to something
    else), are noted in the report and passed over."""

    TAGS = "abcdefghijkmnpqrstuvwxyz23456789"

    def __init__(self, dev, dut):
        super().__init__(dev)
        self.dut = dut
        self.n = 0

    def raw(self, cmd):
        """Untagged, as the configurator sends it."""
        return super().run(cmd)

    def run(self, cmd, timeout=None):
        """timeout: seconds for a command that runs long (a backup), else the link's."""
        self.n += 1
        tag = self.TAGS[self.n % 32] + self.TAGS[(self.n // 32) % 32]
        self.dev.send(bytes([CMD_RUN_CLI]) + f"{tag}|{cmd}".encode()[:160])
        end = time.time() + (timeout or self.dev.timeout)
        while time.time() < end:
            f = self.dev.read_frame(end - time.time())
            if f is None:
                break
            if f[0] == RESP_CLI_REPLY:
                text = f[1:].decode(errors="replace")
                if text.startswith(tag + "|"):
                    return text[3:]
                self.dut.strays.append(f"{self.dut.current}: {cmd!r}: a reply to another command ({text[:30]!r})")
            elif f[0] == 1 and len(f) <= 2:   # RESP_ERR
                self.dut.strays.append(f"{self.dut.current}: {cmd!r}: an error frame ({f[1] if len(f) > 1 else '?'})")
        raise DeviceError(f"no reply to {cmd!r}")


class Dut:
    """The device under test: the companion link, the CLI on it, and how to reconnect."""

    def __init__(self, port):
        self.port = port
        self.open()

    def open(self):
        self.dev = Companion(self.port, timeout=8.0)   # an ESP32 writing its flash can stall for seconds
        self.cli = TaggedCli(self.dev, self)
        self.strays = getattr(self, "strays", [])
        self.current = getattr(self, "current", "-")
        info = device_info(self.dev)
        self.proto, self.board, self.firmware = info["proto"], info["board"], info["firmware"]
        self.hooks = "+test" in self.cli.run("ver")

    def close(self):
        try:
            self.dev.close()
        except Exception:
            pass

    def reboot(self, cmd="reboot"):
        try:
            self.cli.run(cmd)
        except (DeviceError, serial.SerialException, OSError):
            pass   # the port goes away mid-reply
        self.close()
        p = wait_port(40, gone_first=self.port, board=self.board, prefer=self.port)
        check(p, "the device didn't come back after a reboot")
        self.port = p
        time.sleep(1)
        self.open()

    def hang(self):
        """The main loop stuck, until the watchdog's restart (a board whose USB port goes with it)."""
        try:
            self.cli.run("hang")
        except (DeviceError, serial.SerialException, OSError):
            pass
        t0 = time.time()
        self.close()
        while time.time() - t0 < 45 and self.port in candidate_ports():
            time.sleep(0.3)
        p = wait_port(60, board=self.board, prefer=self.port)
        check(p, "the device didn't come back from the hang")
        self.port = p
        time.sleep(1)
        self.open()

    def knows(self, cmd):
        r = self.cli.run(cmd)
        return not re.search(r"(?i)unknown command", r)


# ── Tests ────────────────────────────────────────────────────────────────────
# Each takes the Dut and the output directory, raises Fail / Skip, and leaves
# the device as it found it. Returns a short note for the report, or None.

TESTS = []


def test(name, needs_reboot=False):
    def deco(fn):
        TESTS.append((name, fn, needs_reboot))
        return fn
    return deco


@test("identity")
def t_identity(d, out):
    """ver, board and the protocol version."""
    check(d.proto >= CLI_MIN_VER, f"protocol {d.proto}, the CLI needs {CLI_MIN_VER}")
    ver = d.cli.run("ver")
    check(ver and "unknown" not in ver.lower(), f"ver: {ver!r}")
    board = d.cli.run("board")
    check(board, "board: empty")
    return f"{board}, {ver}"


@test("unknown-command")
def t_unknown(d, out):
    """An unknown command's reply, and the xx| prefix reflected."""
    r = d.cli.run("no such command here")
    check(re.search(r"(?i)unknown command", r), f"got {r!r}")
    r = d.cli.raw("ab|no such command")
    check(r.startswith("ab|"), f"the xx| prefix isn't reflected: {r!r}")


@test("batch")
def t_batch(d, out):
    """A set inside batch on / batch off takes milliseconds, the save once at the end."""
    if not d.knows("batch off"):
        raise Skip("no batch in this firmware")
    v = d.cli.get("get tx")
    t0 = time.time(); d.cli.put(f"set tx {v}"); plain = time.time() - t0
    d.cli.put("batch on")
    try:
        t0 = time.time()
        for _ in range(5):
            d.cli.put(f"set tx {v}")
        batched = (time.time() - t0) / 5
    finally:
        t0 = time.time(); d.cli.put("batch off"); flush = time.time() - t0
    check(batched < 0.2, f"a set in a batch took {batched * 1000:.0f} ms")
    return f"set {plain * 1000:.0f} ms, in a batch {batched * 1000:.0f} ms, the save {flush * 1000:.0f} ms"


@test("radio")
def t_radio(d, out):
    """get radio, set radio and set tx to what they are."""
    r = d.cli.get("get radio")
    check(re.match(r"^[\d.]+,[\d.]+,\d+,\d+$", r), f"get radio: {r!r}")
    d.cli.put(f"set radio {r}")
    check(d.cli.get("get radio") == r, "the radio changed after setting it to itself")
    tx = d.cli.get("get tx")
    d.cli.put(f"set tx {tx}")
    check(d.cli.get("get tx") == tx, "tx changed after setting it to itself")
    return r + f", {tx} dBm"


CMD_GET_DEVICE_TIME, CMD_SET_DEVICE_TIME, RESP_CURR_TIME = 5, 6, 9


def device_time(d):
    return struct.unpack_from("<I", d.dev.ask(bytes([CMD_GET_DEVICE_TIME]), RESP_CURR_TIME), 1)[0]


def app_set_time(d, t):
    """CMD_SET_DEVICE_TIME as the phone app sends it: True when taken."""
    try:
        d.dev.ask(bytes([CMD_SET_DEVICE_TIME]) + struct.pack("<I", t), 0)
        return True
    except DeviceError:
        return False


@test("clock")
def t_clock(d, out):
    """The clock set from the CLI (seconds and local time, back too) and from
    the app (back by an hour at most); the computer's time put back after."""
    if not d.knows("clock"):
        raise Skip("no clock command (older firmware)")
    try:
        now = int(time.time())
        r = d.cli.get(f"time {now - 120}")
        check(abs(device_time(d) - (now - 120)) <= 3, f"time <seconds>: {r!r}, the device at {device_time(d)}")
        m = re.search(r"UTC(?:([+-])(\d+)(?::(\d\d))?)?\b", r)   # UTC, UTC+2, UTC-3:30
        check(m, f"no UTC offset in {r!r}")
        tz = (-1 if m.group(1) == "-" else 1) * (int(m.group(2) or 0) * 60 + int(m.group(3) or 0))
        local = datetime.datetime.fromtimestamp(now - 600, datetime.timezone.utc) + datetime.timedelta(minutes=tz)
        r = d.cli.get("time " + local.strftime("%Y-%m-%d %H:%M"))
        want = (now - 600) // 60 * 60
        check(abs(device_time(d) - want) <= 3, f"time <local>: {r!r}, the device at {device_time(d)}, not {want}")
        check(d.cli.run("time soon").startswith("Error"), "time soon taken")
        check(d.cli.run("time 2026-02-30 10:00").startswith("Error"), "30 February taken")
        now = int(time.time())
        check(app_set_time(d, now), "the app's time (now) refused")
        check(app_set_time(d, now - 1800), "the app half an hour back: refused")
        check(abs(device_time(d) - (now - 1800)) <= 3, "the app's time half an hour back not set")
        check(not app_set_time(d, now - 1800 - 7200), "the app two hours back: taken")
    finally:
        app_set_time(d, int(time.time()))
    drift = device_time(d) - int(time.time())
    check(abs(drift) <= 3, f"the clock {drift} s off after the test")
    zone = f"UTC{'-' if tz < 0 else '+'}{abs(tz) // 60}" + (f":{abs(tz) % 60:02d}" if tz % 60 else "")
    return f"{zone}, CLI back 2 and 10 min, the app back 30 min taken and 2.5 h refused"


def opts(d, key):
    r = d.cli.run(f"opts {key}")
    if not r.startswith("> "):
        return None
    f = r[2:].split("|")
    return {"where": f[0], "label": f[1], "value": f[2], "choices": [c for c in f[3:] if c != "..."]}


@test("optsall")
def t_optsall(d, out):
    """"optsall" (2.4): every key's opts in one ask, the same as key by key."""
    if not d.knows("optsat 0"):
        raise Skip("no optsall in this firmware (before 2.4)")
    t0 = time.time()
    d.dev.send(bytes([CMD_RUN_CLI]) + b"optsall")   # untagged, as the configurator
    got, vals, end = {}, {}, None
    while end is None:
        f = d.dev.read_frame()
        check(f is not None, f"optsall stopped after {len(got)} keys")
        if f[0] != RESP_CLI_REPLY:
            continue
        r = f[1:].decode(errors="replace")
        k, _, rest = r.partition(" ")
        if r.startswith("@"):
            got[k[1:]] = rest
        elif r.startswith("="):
            vals[k[1:]] = rest
        elif r.startswith("> end "):
            end = int(r[6:])
        else:
            raise Fail(f"optsall: {r[:40]!r}")
    ms = (time.time() - t0) * 1000
    keys = config.list_keys(d.cli)
    check(end == len(got), f"optsall: end says {end}, {len(got)} came")
    check(list(got) == keys, f"optsall's keys aren't keys': {set(got) ^ set(keys)}")
    for k in keys:
        one = d.cli.run(f"opts {k}")
        a, b = got[k].split("|"), one.split("|")
        cut = a[-1] == "..."   # less room next to the key: fewer choices
        check(a[:3] == b[:3] and (cut or a == b), f"{k}: optsall …{got[k][-40:]!r} ({len(got[k])} B), opts …{one[-40:]!r} ({len(one)} B)")
        if a[2].startswith("#"):
            check(k in vals, f"{k}: no value after it")
            check("> " + vals[k] == d.cli.run(f"get {k}"), f"{k}: value {vals[k]!r} isn't get's")
    return f"{len(got)} keys ({len(vals)} values) in {ms:.0f} ms"


@test("settings")
def t_settings(d, out):
    """Every setting set to another choice, read back and set back."""
    keys = config.list_keys(d.cli)
    check(keys, "no keys")
    if not d.knows("opts " + keys[0]):
        raise Skip("no opts in this firmware (before 2.3)")
    batch = d.knows("batch on") and d.cli.run("batch on") == "OK"
    bad, done, skipped = [], 0, []
    try:
        for k in keys:
            o = opts(d, k)
            if o is None or o["value"].startswith("#"):
                continue   # not on this board; a text, list or pick (2.4: no choice to flip)
            if k in SETTINGS_SKIP:
                skipped.append(k)
                continue
            other = next((c for c in o["choices"] if c.lower() != o["value"].lower()), None)
            if other is None:
                continue
            try:
                d.cli.put(f"set {k} {other}")
                now = opts(d, k)["value"]
                if now.lower() != other.lower():
                    bad.append(f"{k}: set {other!r}, reads {now!r}")
            finally:
                d.cli.put(f"set {k} {o['value']}")
            back = opts(d, k)["value"]
            if back.lower() != o["value"].lower():
                bad.append(f"{k}: didn't go back to {o['value']!r} ({back!r})")
            done += 1
    finally:
        if batch:
            d.cli.run("batch off")
    check(not bad, "; ".join(bad))
    return f"{done} flipped and back" + (f", left alone: {', '.join(skipped)}" if skipped else "")


@test("settings-persist", needs_reboot=True)
def t_persist(d, out):
    """A setting changed in a batch never closed is there after a restart."""
    key = "units.imperial"
    o = opts(d, key)
    if o is None:
        raise Skip(f"no {key} here")
    other = "on" if o["value"] == "off" else "off"
    batch = d.knows("batch on") and d.cli.run("batch on") == "OK"
    d.cli.put(f"set {key} {other}")
    try:
        if batch:
            time.sleep(7)   # no batch off: the device saves by itself once the CLI goes quiet
        d.reboot()
        check(opts(d, key)["value"] == other, f"{key} wasn't kept over a restart" + (" (the batch's idle save)" if batch else ""))
    finally:
        d.cli.put(f"set {key} {o['value']}")
    return "kept over a restart" + (", saved by the batch's idle timeout" if batch else "")


@test("time-zone", needs_reboot=True)
def t_time_zone(d, out):
    """A half-hour time zone (upstream's hours, 5.5): the clock's local time
    moves by its minutes, and it is there after a restart; an offset that
    isn't a quarter hour is refused."""
    was = d.cli.get("get tz.offset")
    if d.cli.run("set tz.offset 5.5") != "OK":
        raise Skip("whole hours only (older firmware)")
    try:
        check(d.cli.get("get tz.offset") == "5.5", "5.5 doesn't read back")
        check(d.cli.run("set tz.offset 5.3").startswith("Error"), "5.3 taken")
        check(d.cli.put("set tz.offset +5:45") and d.cli.get("get tz.offset") == "5.75", "+5:45 isn't 5.75")
        d.cli.put("set tz.offset 5.5")
        r = d.cli.get("clock")
        m = re.search(r"(\d{4}-\d\d-\d\d \d\d:\d\d:\d\d) UTC([+-])(\d+):(\d\d)", r)
        check(m, f"no half-hour offset in {r!r}")
        off = (-1 if m.group(2) == "-" else 1) * (int(m.group(3)) * 60 + int(m.group(4)))
        check(off in (330, 390), f"UTC{m.group(2)}{m.group(3)}:{m.group(4)}, not 5:30 (6:30 in summer time)")
        local = datetime.datetime.strptime(m.group(1), "%Y-%m-%d %H:%M:%S").replace(tzinfo=datetime.timezone.utc)
        utc = local - datetime.timedelta(minutes=off)
        drift = utc.timestamp() - time.time()
        # A wrong offset is a quarter hour out at least; the clock itself may
        # be seconds behind after a restart (the clock test checks that).
        check(abs(drift) <= 60, f"the local time {m.group(1)} is {drift:+.0f} s off UTC+{off // 60}:{off % 60:02d}")
        d.reboot()
        check(d.cli.get("get tz.offset") == "5.5", "5.5 wasn't kept over a restart")
    finally:
        d.cli.put(f"set tz.offset {was}")
    return f"UTC+{off // 60}:{off % 60:02d} on the clock, kept over a restart, {was} put back"


@test("buzzer")
def t_buzzer(d, out):
    """Upstream's "buzzer" is the sound switch ("sound")."""
    r = d.cli.run("get buzzer")
    if not r.startswith("> "):
        raise Skip("no buzzer command (no buzzer, or older firmware)")
    was = d.cli.get("get sound")
    try:
        d.cli.put("set buzzer off")
        check(d.cli.get("get buzzer") == "off" and d.cli.get("get sound") == "Off", "buzzer off isn't sound Off")
        d.cli.put("set buzzer on")
        check(d.cli.get("get buzzer") == "on" and d.cli.get("get sound") == "On", "buzzer on isn't sound On")
        check(d.cli.run("set buzzer loud").startswith("Error"), "loud taken")
    finally:
        d.cli.put(f"set sound {was}")
    return f"off and on as the sound switch, {was} put back"


@test("pages")
def t_pages(d, out):
    """Home's pages reordered, read back, put back."""
    if not d.knows("pages"):
        raise Skip("this device sets Home's pages on itself")
    before = d.cli.get("pages")
    shown, hidden = config.parse_pages(before)
    check(len(shown) >= 2, f"pages: {before!r}")
    swapped = [shown[1], shown[0]] + shown[2:]
    try:
        d.cli.put("set pages " + ", ".join(swapped))
        now, _ = config.parse_pages(d.cli.get("pages"))
        check(now == swapped, f"set {swapped}, reads {now}")
    finally:
        d.cli.put("set pages " + ", ".join(shown))
    check(d.cli.get("pages") == before, "Home's pages didn't go back")


@test("quick-messages")
def t_msgs(d, out):
    """A quick message written, read back (UTF-8), put back."""
    if not d.knows("msgs"):
        raise Skip("no quick messages over the CLI")
    slot = 10
    before = d.cli.get(f"get msg.{slot}")
    text = "hwtest ąę 123"
    try:
        d.cli.put(f"set msg.{slot} {text}")
        check(d.cli.get(f"get msg.{slot}") == text, "the message doesn't read back")
    finally:
        d.cli.put(f"set msg.{slot} {before}" if before else f"set msg.{slot}")
    check(d.cli.get(f"get msg.{slot}") == before, "msg.10 didn't go back")


@test("melodies")
def t_melodies(d, out):
    """A melody written, read back, through RTTTL, put back."""
    if not d.knows("get melody.2"):
        raise Skip("no melodies over the CLI")
    raw = d.cli.get("get melody.2")
    bpm, _, hexs = raw.partition(" ")
    tune = "Tune:d=8,o=5,b=120:c,e,g,c6"
    b2, notes, _ = config.parse_rtttl(tune)
    try:
        d.cli.put(f"set melody.2 {b2} {config.hex_notes(notes)}")
        rb, rn = config.get_melody(d.cli, 2)
        check(rb == b2 and config.hex_notes(rn) == config.hex_notes(notes), "the melody doesn't read back")
        check(config.to_rtttl(rb, rn).split(":", 1)[1] == config.to_rtttl(b2, notes).split(":", 1)[1], "RTTTL round trip differs")
    finally:
        d.cli.put(f"set melody.2 {bpm} {hexs}".strip())
    check(d.cli.get("get melody.2") == raw, "melody 2 didn't go back")


@test("fs-tree")
def t_fs_tree(d, out):
    """(nRF52) A folder tree made and removed by rmdir_r on both filesystems: refused by rmdir, gone, no blocks left behind."""
    need_hooks(d)
    got = []
    for fs in (0, 1):
        t, d.dev.timeout = d.dev.timeout, 60.0   # 128-byte blocks: every erase rewrites a 4 KB page
        try:
            r = d.cli.run(f"fstree {fs}")
        finally:
            d.dev.timeout = t
        if re.match(r"(?i)unknown", r):
            raise Skip("no fstree (not an nRF52 build on littlefs 2)")
        if fs == 1 and r.startswith("Error, no such"):
            continue   # one filesystem only
        m = re.match(r"^> (\d+),(\d+),(\d+),([01]),([01])$", r)
        check(m, f"fstree {fs}: {r!r}")
        before, with_tree, after = int(m[1]), int(m[2]), int(m[3])
        check(m[4] == "1", f"fs {fs}: rmdir took a folder that isn't empty")
        check(m[5] == "1", f"fs {fs}: rmdir_r left the tree")
        check(with_tree > before, f"fs {fs}: the tree took no blocks ({before} -> {with_tree})")
        check(after == before, f"fs {fs}: {after - before} blocks left behind ({before} -> {with_tree} -> {after})")
        got.append(f"fs {fs}: {before}->{with_tree}->{after} blocks")
    return ", ".join(got)


@test("fs-move", needs_reboot=True)
def t_fs_move(d, out):
    """(nRF52, 4 KB internal area) The internal filesystem's files put in the legacy area and its own
    erased: on the restart they come over again, the key and a setting with them; the next restart
    mounts it as it is, and a setting changed in between is kept. Whatever happens, the key is put back."""
    need_hooks(d)
    r = d.cli.run("fsinfo")
    if re.match(r"(?i)unknown", r) or not r.startswith("> ") or r.split(",")[1] != "4096":
        raise Skip("no 4 KB internal area here")
    key = lambda: d.dev.ask(bytes([1, 3]) + b"\0" * 6 + b"hwtest", 5)[4:36].hex()
    k0 = key()
    f = d.dev.ask(bytes([23]), 14)   # CMD_EXPORT_PRIVATE_KEY (refused with a screen PIN: no test then)
    check(len(f) == 65, "the key couldn't be kept before the move")
    # On disk too, for a test cut short: `solo restore --only key <file>` puts it back.
    keep = out / f"key-{k0[:8]}.json"
    with open(os.open(keep, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600), "w") as kf:
        json.dump({"format": config.FORMAT, "version": 2, "key": f[1:65].hex()}, kf)
    o = opts(d, "units.imperial")
    other = "on" if o["value"] == "off" else "off"
    d.cli.put(f"set units.imperial {other}")   # not what an older copy in the legacy area has
    try:
        d.reboot("fsmove")
        moved = r = d.cli.run("fsinfo")
        check(r.startswith("> 1,4096,"), f"not moved on the restart after fsmove: {r!r}")
        check(key() == k0, "the key changed over the move")
        check(opts(d, "units.imperial")["value"] == other, "a setting changed over the move")
        d.cli.put(f"set units.imperial {o['value']}")
        d.reboot()
        r = d.cli.run("fsinfo")
        check(r.startswith("> 0,4096,"), f"the restart after the move didn't just mount: {r!r}")
        check(opts(d, "units.imperial")["value"] == o["value"], "a setting changed after the move wasn't kept")
        check(key() == k0, "the key changed over the restart")
    finally:
        if key() != k0:
            d.dev.ask(bytes([24]) + f[1:], RESP_OK)   # CMD_IMPORT_PRIVATE_KEY
        check(key() == k0, f"the key isn't back: it's in {keep} (solo restore --only key)")
        keep.unlink()   # a private key: gone once it isn't needed
        d.cli.put(f"set units.imperial {o['value']}")
    return f"moved ({moved[2:]}), then mounted ({r[2:]}) with a setting kept, key {k0[:8]}"


@test("signing")
def t_signing(d, out):
    """Ten messages signed with the node's own key, each checked by the code (or the chip) that
    checks other nodes' adverts, and refused once a bit is changed; how long a signature takes."""
    need_hooks(d)
    sign, verify, swap, good = (int(x) for x in d.cli.get("signbench").split(","))
    check(good == 10, f"{good} of 10 signatures checked as they should")
    check(sign < 150000, f"a signature takes {sign / 1000:.0f} ms")
    return f"signature {sign / 1000:.1f} ms, check {verify / 1000:.1f} ms, key exchange {swap / 1000:.1f} ms"


@test("pairing-keys")
def t_pairing_keys(d, out):
    """(nRF52) The key exchange of pairing over Bluetooth, both its ends on the device's crypto
    chip: they come to the same secret. Not a phone: that, by hand."""
    need_hooks(d)
    r = d.cli.run("pairkeys")
    if re.match(r"(?i)unknown", r):
        raise Skip("not an nRF52 with the CC310")
    check(r == "> 1", f"pairkeys: {r!r}")


@test("lfs-bench")
def t_lfs_bench(d, out):
    """(nRF52) A 128-byte-block filesystem, as ExtraFS boards have, on the free flash past the
    app: a page rewrite timed on this chip, a contacts save and advert updates, read back."""
    need_hooks(d)
    r = d.cli.run("lfsbench 9999 1")
    if re.match(r"(?i)unknown", r):
        raise Skip("no lfsbench (not an nRF52 build on littlefs 2)")
    m = re.match(r"^Error, only (\d+) KB free", r)
    check(m, f"lfsbench probe: {r!r}")
    kb = min(int(m[1]) // 4 * 4, 100)
    if kb < 24:
        raise Skip(f"only {m[1]} KB free past the app")
    blobs = 100 * 180 if kb >= 96 else 20 * 180
    contacts = max(10, int((kb * 1024 * 0.7 - blobs - 2720) / (2 * 152)))
    t, d.dev.timeout = d.dev.timeout, 120.0
    try:
        r = d.cli.run(f"lfsbench {kb} {contacts}")
    finally:
        d.dev.timeout = t
    m = re.match(r"^> (\d+),(\d+),(\d+),(\d+),(\d+),([01])$", r)
    check(m, f"lfsbench {kb} {contacts}: {r!r}")
    rw, save, bavg, bmax, ops, back = (int(x) for x in m.groups())
    check(back == 1, "the contacts didn't read back as written")
    check(save < 20000, f"a save of {contacts} contacts took {save} ms")
    return (f"{kb} KB, page rewrite {rw} ms; {contacts} contacts saved in {save} ms "
            f"({ops} flash ops), advert {bavg} ms (worst {bmax}), read back")


@test("contacts-bench")
def t_contacts_bench(d, out):
    """(nRF52) The contacts' files of 25 on a 128-byte-block filesystem past the app: a /contacts3 of
    an older firmware, more than one file of it and its copy fit, moved, one contact changed, loaded."""
    need_hooks(d)
    r = d.cli.run("contactsbench 9999 1")
    if re.match(r"(?i)unknown", r):
        raise Skip("no contactsbench (not an nRF52 build on littlefs 2)")
    m = re.match(r"^Error, only (\d+) KB free", r)
    check(m, f"contactsbench probe: {r!r}")
    kb = min(int(m[1]) // 4 * 4, 100)
    if kb < 24:
        raise Skip(f"only {m[1]} KB free past the app")
    blobs = 100 * 190 if kb >= 96 else 20 * 190
    # past what a whole second copy left room for, short of the area's own size
    contacts = int((kb * 1024 * 0.7 - blobs - 2720) / 152)   # filled as 350 fill a 100 KB ExtraFS
    t, d.dev.timeout = d.dev.timeout, 120.0
    try:
        r = d.cli.run(f"contactsbench {kb} {contacts}")
    finally:
        d.dev.timeout = t
    m = re.match(r"^> (\d+),(\d+),(\d+),([01]),(\d+),(\d+),([01]),([01]),(\d+),(\d+),(\d+),(\d+)$", r)
    check(m, f"contactsbench {kb} {contacts}: {r!r}")
    move, change, files, gone, used, blocks, same, blobs_ok, blob_first, blob_ms, blob_ops, change_ops = (int(x) for x in m.groups())
    check(gone == 1, "/contacts3 still there after the move")
    check(files == (contacts + 24) // 25, f"{files} files for {contacts} contacts")
    check(same == 1, "the contacts didn't load as saved")
    check(change < 10000, f"one contact changed took {change} ms")
    check(blobs_ok == 1, "an advert blob couldn't be replaced with the list full")
    check(blob_first < 10000, f"the first advert blob took {blob_first} ms")
    check(blob_ms < 10000, f"an advert blob took {blob_ms} ms")
    return (f"{kb} KB, {contacts} contacts ({contacts * 152 // 1024} KB, twice that would not fit): "
            f"moved in {move} ms to {files} files, one changed {change} ms ({change_ops} page writes), {used}/{blocks} blocks, loaded back; "
            f"advert blobs replaced: the first {blob_first} ms (the index read), the others at most {blob_ms} ms ({blob_ops} page writes)")


@test("contacts-move", needs_reboot=True)
def t_contacts_move(d, out):
    """(nRF52) An update from before 2.5.1: the contacts put back into the one /contacts3 it kept,
    a restart moves them to the files of 25 as it loads them (the restart timed, against one
    with nothing to move), and the restart after that loads the same contacts from the files."""
    need_hooks(d)
    if re.match(r"(?i)unknown", d.cli.run("contactssave")):
        raise Skip("no contactssave (not an nRF52 build on littlefs 2)")
    keys = lambda: sorted(c["key"] for c in list_contacts(d)[1])
    k0 = keys()
    t0 = time.monotonic()
    d.reboot()
    plain = time.monotonic() - t0
    check(keys() == k0, "not the same contacts after a plain restart")
    # One file of them all written, the files of 25 removed: on the L1's QSPI
    # 10-20 s, past the usual reply timeout (seen twice, 2026-12-16).
    t, d.dev.timeout = d.dev.timeout, 60.0
    try:
        t1 = time.monotonic()
        r = d.cli.run("contactslegacy")
        put_back = time.monotonic() - t1
    finally:
        d.dev.timeout = t
    check(r.startswith("> "), f"contactslegacy: {r!r}")
    t0 = time.monotonic()
    d.reboot()
    moving = time.monotonic() - t0
    check(keys() == k0, "not the same contacts after the move")
    r = d.cli.run("contactssave")
    m = re.match(r"^> (\d+),(\d+),([01])$", r)
    check(m, f"contactssave: {r!r}")
    ms, files, legacy = int(m[1]), int(m[2]), int(m[3])
    check(legacy == 0, "/contacts3 still there after the restart")
    check(files == (len(k0) + 24) // 25, f"{files} files for {len(k0)} contacts")
    check(moving - plain < 20, f"the move took {moving - plain:.1f} s")
    d.reboot()
    check(keys() == k0, "not the same contacts loaded from the files")
    return (f"{len(k0)} contacts put back in one file ({put_back:.1f} s), moved to {files} files by a restart "
            f"({moving:.1f} s, one with nothing to move {plain:.1f} s), the same after another; "
            f"a save with nothing changed {ms} ms")


@test("waypoints")
def t_waypoints(d, out):
    """A waypoint added, read back, refused twice, deleted."""
    if not d.knows("wpts"):
        raise Skip("no waypoints over the CLI")
    have, cap = config.get_waypoints(d.cli)
    if len(have) >= cap:
        raise Skip(f"waypoints full ({cap})")
    n = len(have) + 1
    lat, lon = 49.232417, 19.981722
    d.cli.put(f"set wpt.{n} {lat:.6f},{lon:.6f} hwtest")
    try:
        now, _ = config.get_waypoints(d.cli)
        check(len(now) == n, f"{len(now)} waypoints after adding one to {len(have)}")
        w = now[-1]
        check(abs(w["lat"] - lat) < 1e-5 and abs(w["lon"] - lon) < 1e-5 and w["name"] == "hwtest", f"reads back {w}")
        added, there, full, _ = config.add_waypoints(d.cli, [{"lat": lat, "lon": lon, "name": "x"}], print)
        check((added, there) == (0, 1), "the same place added twice")
    finally:
        d.cli.put(f"set wpt.{n}")
    after, _ = config.get_waypoints(d.cli)
    check(after == have, "the waypoints didn't go back")


def upload_route(d, info, pts, name):
    """Sends (lat, lon, ele|None) points as a route; its slot."""
    has_ele = any(p[2] is not None for p in pts)
    f = d.dev.ask(bytes([route.CMD_ROUTE, route.BEGIN, 0xFF]) + struct.pack("<HB", len(pts), 1 if has_ele else 0)
                  + name.encode(), route.CMD_ROUTE)
    slot = f[2]
    try:
        per = info["per_frame"]
        for i in range(0, len(pts), per):
            chunk = pts[i:i + per]
            body = b"".join(struct.pack("<iih", round(p[0] * 1e6), round(p[1] * 1e6),
                                        route.ELE_NONE if p[2] is None else round(p[2])) for p in chunk)
            d.dev.ask(bytes([route.CMD_ROUTE, route.DATA]) + struct.pack("<HB", i, len(chunk)) + body, 0)
        d.dev.ask(bytes([route.CMD_ROUTE, route.END]), route.CMD_ROUTE)
    except DeviceError:
        d.dev.ask(bytes([route.CMD_ROUTE, route.ABORT]), 0)
        raise
    return slot


@test("routes")
def t_routes(d, out):
    """A 41-point route sent, listed with its length, read back point by point, deleted."""
    try:
        info = route.dev_info(d.dev)
    except DeviceError as e:
        raise Skip(f"no routes ({e})")
    if info["used"] == (1 << info["slots"]) - 1:
        raise Skip("every route slot is taken")
    before = route.dev_list(d.dev, info)
    # A loop of 40 points round a 300 m circle, with elevation.
    pts = [(49.25 + 0.0027 * math.sin(a), 19.95 + 0.0041 * math.cos(a), 1000 + 10 * math.sin(a))
           for a in (2 * math.pi * i / 40 for i in range(41))]
    want = route.length(pts)
    slot = upload_route(d, info, pts, "hwtest")
    try:
        rows = route.dev_list(d.dev, route.dev_info(d.dev))
        mine = [r for r in rows if r[0] == slot]
        check(mine and mine[0][1] == len(pts) and mine[0][3] == "hwtest", f"listed as {mine}")
        got = mine[0][2]
        check(abs(got - want) < max(5, want * 0.01), f"length {got} m, sent {want:.0f} m")
        back = route.dev_read(d.dev, slot)   # Solo 2.5.1: a backup reads it back
        sent = [(round(p[0] * 1e6), round(p[1] * 1e6), round(p[2])) for p in pts]
        check([(round(p[0] * 1e6), round(p[1] * 1e6), p[2]) for p in back] == sent,
              f"read back {len(back)} points, not the {len(sent)} sent")
    finally:
        d.dev.ask(bytes([route.CMD_ROUTE, route.DELETE, slot]), 0)
    check(route.dev_list(d.dev, route.dev_info(d.dev)) == before, "the routes didn't go back")
    return f"{len(pts)} points, {want:.0f} m, slot {slot}"


def list_parts(d, key):
    """A list setting read whole, part by part ("get <key> <from>", Solo 2.5.1)."""
    names = []
    for _ in range(100):
        r = d.cli.get(f"get {key} {len(names)}" if names else f"get {key}")
        part = [] if r == "none" else config.split_names(r)
        more = part[-1:] == ["..."]
        if more:
            part.pop()
        check(part or not more, f"{key}: a part with nothing but '...'")
        names += part
        if not more:
            return names
    raise Fail(f"{key}: no end after 100 parts")


@test("list-parts")
def t_list_parts(d, out):
    """The favourite contacts read whole in parts, each name whole; one taken off with "-" and put
    back with "+", the rest as they were; a list ending in "..." refused set back."""
    favs = list_parts(d, "contacts.favourite")
    first = d.cli.get("get contacts.favourite")
    if not favs:
        raise Skip("no favourite contacts")
    check(len(set(favs)) == len(favs), f"a name twice in {favs}")
    one = favs[-1]
    check(d.cli.run(f"set contacts.favourite -{config.esc_name(one)}") == "OK", "the '-' set")
    try:
        check(list_parts(d, "contacts.favourite") == favs[:-1], f"after -{one}")
    finally:
        check(d.cli.run(f"set contacts.favourite +{config.esc_name(one)}") == "OK", "the '+' set")
    check(list_parts(d, "contacts.favourite") == favs, "not as before after +")
    cut = config.split_names(first)[-1:] == ["..."]
    if cut:
        r = d.cli.run(f"set contacts.favourite {config.esc_name(favs[0])},...")
        check(r.startswith("Error, a list read cut short"), f"a cut list set back: {r!r}")
    return f"{len(favs)} favourites" + (" in parts" if cut else "")


@test("key-backup")
def t_key_backup(d, out):
    """The identity key exported and imported back (the app's identity backup, the configurator's): the
    same key, and the same public key after it; with a screen PIN, none or a wrong one refused."""
    d.dev.send(bytes([23]))   # CMD_EXPORT_PRIVATE_KEY
    f = d.dev.read_frame(d.dev.timeout)
    if f and f[0] == 15:      # RESP_CODE_DISABLED: firmware before 2.5.1
        raise Skip("key export not built in")
    check(f and f[0] == 14 and len(f) == 65, f"export: {f.hex() if f else None}")
    key = f[1:]
    pub = app_start(d)["key"]
    d.dev.ask(bytes([24]) + key, RESP_OK)   # CMD_IMPORT_PRIVATE_KEY, the same one back
    check(d.dev.ask(bytes([23]), 14)[1:] == key, "another key after the import")
    check(app_start(d)["key"] == pub, "another public key")
    check(d.cli.run("set lock.pin 4826") == "OK", "set lock.pin")
    try:
        check(ask_err(d, bytes([23])) == 4, "no PIN: not BAD_STATE")
        check(ask_err(d, bytes([23]) + b"1111") == 4, "a wrong PIN: not BAD_STATE")
        check(d.dev.ask(bytes([23]) + b"4826", 14)[1:] == key, "with the PIN")
    finally:
        check(d.cli.run("set lock.pin ") == "OK", "lock.pin cleared")
    return f"key {key[:2].hex()}..., public {pub[:4].hex()}"


@test("scopes")
def t_scopes(d, out):
    """The scope list for a backup: one added with "+", made a channel's pick and the default, taken
    out with "-" (its channel back to Default, the default back to what it was); all as before."""
    try:
        was = d.cli.get("get scopes")
    except DeviceError as e:
        raise Skip(f"no scope commands ({e})")
    default, ch0 = d.cli.get("get scope.default"), d.cli.get("get scope.ch.0")
    names = [] if was == "none" else config.split_names(was)
    if len(names) >= 8:
        raise Skip("the scope list is full")
    check(d.cli.run("set scopes +hwtest") == "OK", "set scopes +hwtest")
    try:
        check(d.cli.get("get scopes") == ",".join([*map(config.esc_name, names), "hwtest"]), "not added last")
        check(d.cli.run("set scope.ch.0 hwtest") == "OK" and d.cli.get("get scope.ch.0") == "hwtest", "channel 0's pick")
        check(d.cli.run("set scope.default hwtest") == "OK" and d.cli.get("get scope.default") == "hwtest", "the default")
    finally:
        d.cli.run("set scope.default " + default)
        d.cli.run("set scopes -hwtest")
    check(d.cli.get("get scopes") == was, f"scopes now {d.cli.get('get scopes')!r}, were {was!r}")
    check(d.cli.get("get scope.ch.0") == "Default", "channel 0 not back on Default")
    d.cli.run("set scope.ch.0 " + ch0)
    check(d.cli.get("get scope.ch.0") == ch0 and d.cli.get("get scope.default") == default, "not as before")
    return f"{len(names)} scopes, default {default}"


@test("wifi-backup")
def t_wifi_backup(d, out):
    """(L2) The saved WiFi networks read with their passwords over USB ("get wifi.net.<n>"), the
    same names as Settings > WiFi lists."""
    r = d.cli.run("get wifi.net.1")
    if "not on this device" in r or r.startswith("Unknown"):
        raise Skip("no saved networks kept here")
    nets = d.cli.get("get wifi.networks")
    names = [] if nets == "none" else config.split_names(nets)
    got = []
    for i in range(1, len(names) + 1):
        got.append(config.split_wifi(d.cli.get(f"get wifi.net.{i}"))[0])
    check(got == names, f"read {got}, listed {names}")
    check(d.cli.run(f"get wifi.net.{len(names) + 1}").startswith("Error"), "one past the last")
    return f"{len(names)} networks"


@test("sd-backup")
def t_sd_backup(d, out):
    """(L2) Settings > Backup's work on the card: the device saved plain and sealed ("bksave"),
    listed newest first ("bkls"), and each put back ("bkload", the screen's default parts) with
    nothing refused; a sealed one opens only with its password. The times say what the password's
    key (PBKDF2, 310000 rounds) costs here."""
    need_hooks(d)
    r = d.cli.run("bksave")
    if re.match(r"(?i)unknown", r):
        raise Skip("no SD backup on this board")
    if "no SD card" in r:
        raise Skip("no SD card in")
    m = re.match(r"^> ([^,]+\.json),(\d+),(\d+),(\d+)$", r)
    check(m, f"bksave: {r!r}")
    plain, plain_ms, contacts, settings = m[1], int(m[2]), int(m[3]), int(m[4])
    check(settings > 20, f"only {settings} settings saved")
    # Each step holds the loop for seconds: the radio's RX watchdog must not read that as a stuck
    # chip (two in a row once made it hard-reset the SX1262, which then hung on the wrong SPI bus).
    rxps = lambda: d.cli.run("rxps").split(",")
    r0 = d.cli.run("rxps")
    hard0 = r0.split(",")[4] if r0.startswith("> ") else None   # an SX1262 board's
    # The KDF on the chip against Python's (RFC 7914's vector, then the backups' rounds).
    import hashlib
    for it in (80000, 310000):
        kr = d.cli.run(f"bkkdf {it} NaCl Password", timeout=90)
        km = re.match(r"^> ([0-9a-f]{64}),(\d+)$", kr)
        check(km, f"bkkdf: {kr!r}")
        check(km[1] == hashlib.pbkdf2_hmac("sha256", b"Password", b"NaCl", it, 32).hex(), f"PBKDF2 {it}: {km[1]}")
    kdf_ms = int(km[2])
    m = re.match(r"^> ([^,]+\.json),(\d+),", d.cli.run("bksave hwtest-pw", timeout=90))
    check(m, "bksave with a password")
    sealed, sealed_ms = m[1], int(m[2])
    files = d.cli.get("bkls").split(",")
    check(files[0] == sealed and plain in files, f"bkls: {files}")
    m = re.match(r"^> (\d+),(\d+),(\d+)$", d.cli.run(f"bkload {plain}", timeout=60))
    check(m and int(m[2]) == 0, f"bkload {plain}: {m and m.group(0)}")
    put, load_ms = int(m[1]), int(m[3])
    check(d.cli.run(f"bkload {sealed} wrong-pw", timeout=90) == "Error, open 3", "a wrong password opened it")
    m = re.match(r"^> (\d+),(\d+),(\d+)$", d.cli.run(f"bkload {sealed} hwtest-pw", timeout=90))
    check(m and int(m[2]) == 0, f"bkload {sealed}: {m and m.group(0)}")
    if hard0 is not None:
        time.sleep(4)   # past the watchdog's 3 s
        check(rxps()[4] == hard0, f"the radio was hard-reset ({hard0} -> {rxps()[4]})")
    return (f"{contacts} contacts, {settings} settings; KDF {kdf_ms} ms; save {plain_ms} ms, sealed {sealed_ms} ms; "
            f"{put} put back in {load_ms} ms, sealed {m[3]} ms")


@test("storage-room")
def t_storage_room(d, out):
    """The room the history, routes, saved trail and language pack may take (StorageMap.h), beside
    what's held for the contacts and settings: counted whole (a walk of the filesystem), then kept,
    so a history flush doesn't count it again."""
    need_hooks(d)
    r = d.cli.run("room")
    if re.match(r"(?i)unknown", r):
        raise Skip("no room hook")
    m = re.match(r"^> (\d+),(\d+),(\d+),(\d+),(-?\d+)$", r)
    check(m, f"room: {r!r}")
    room, ms, kept, kept_ms, blocks = (int(x) for x in m.groups())
    check(room != 0xFFFFFFFF, "the bulk filesystem's size unknown")
    check(room > 0, "no room left for the history")
    check(kept == room, f"kept as {kept}, counted {room} ({r})")
    check(kept_ms < 5, f"the kept room took {kept_ms} ms ({r})")
    check(ms < 5000, f"counting the room took {ms} ms")
    used = f", {blocks} blocks used" if blocks >= 0 else ""
    return f"{room // 1024} KB for the bulk files, counted in {ms} ms{used}, then kept"


@test("contacts-prune")
def t_contacts_prune(d, out):
    """Settings > Contacts > Prune now on a long list: 100 contacts last heard long ago removed in one
    job ("Please wait" and a bar past a second), saved before it answers, well inside the watchdog's
    30 s. The device's own contacts are never pruned: with any of them due, it's skipped."""
    need_hooks(d)
    r = d.cli.run("contactsprune 0")
    if re.match(r"(?i)unknown", r):
        raise Skip("no contactsprune hook")
    was = d.cli.get("get contacts.expiry")
    keys = [bytes([0xC1, 0x9E, i]) + bytes((i * 13 + j) & 0xFF for j in range(29)) for i in range(100)]
    added = []
    t = d.dev.timeout
    try:
        check(d.cli.put("set contacts.expiry 3"), "contacts.expiry 3 (90 days) not taken")
        m = re.match(r"^> (\d+),\d+$", d.cli.run("contactsprune 0"))
        check(m, "contactsprune 0: no count")
        if int(m.group(1)):
            raise Skip(f"{m.group(1)} of the device's own contacts are due: not pruning them")
        n0, _ = list_contacts(d)
        for i, k in enumerate(keys):   # lastmod 1e6: long ago whatever the device's clock says
            try:
                d.dev.ask(contact_frame(k, f"prune {i}") + struct.pack("<I", 1000000), RESP_OK)
            except DeviceError as e:
                if "full" in str(e):
                    raise Skip(f"no room for {len(keys)} more beside the device's {n0} contacts")
                raise
            added.append(k)
        d.dev.timeout = 60.0
        r = d.cli.run("contactsprune 1")
        m = re.match(r"^> (\d+),(\d+)$", r)
        check(m, f"contactsprune 1: {r!r}")
        removed, ms = int(m.group(1)), int(m.group(2))
        check(removed == len(keys), f"{removed} pruned of {len(keys)}")
        n1, _ = list_contacts(d)
        check(n1 == n0, f"{n0} contacts before, {n1} after the prune")
        added = [k for k in added if knows_contact(d, k)]
        check(not added, f"{len(added)} test contacts still there")
        check(ms < 20000, f"the prune held the device {ms} ms: near the watchdog's 30 s")
        return f"{removed} pruned and saved in {ms} ms, {n0} contacts kept"
    finally:
        d.dev.timeout = t
        d.cli.put(f"set contacts.expiry {was}")
        for k in added:
            try:
                d.dev.ask(bytes([CMD_REMOVE_CONTACT]) + k, RESP_OK)
            except (DeviceError, Fail):
                pass


@test("no-card")
def t_no_card(d, out):
    """(L2, X2) Mounting with no SD card in leaves the button on GPIO0 readable: a failed mount once
    switched its input off, and it read as held until a restart."""
    need_hooks(d)
    r = d.cli.run("nocard")
    if re.match(r"(?i)unknown", r):
        raise Skip("no SD card slot of this kind on this board")
    m = re.match(r"^> ([01]),([01])$", r)
    check(m, f"nocard: {r!r}")
    check(m[2] == "1", "the button on GPIO0 went dead after failed mounts")
    return "a card is in: not tried" if m[1] == "1" else "10 failed mounts, the button still answers"


@test("map-layers")
def t_map_layers(d, out):
    """(L2) The map's layers from the card's /sdcard/layers.txt (map/MapLayers.h), written with the
    built-in ones when it isn't there."""
    need_hooks(d)
    r = d.cli.run("layers")
    if re.match(r"(?i)unknown", r):
        raise Skip("no map layers (not an L2)")
    m = re.match(r"^> ([01]),(\d+),(\d+),(.*)$", r)
    check(m, f"layers: {r!r}")
    card, count, shown, names = int(m[1]), int(m[2]), int(m[3]), m[4].split("|")
    if not card:
        raise Skip("no card in the device")
    check(1 <= count <= 12 and len(names) == count, f"{count} layers: {names}")
    check(shown < count, f"layer {shown} shown of {count}")
    return f"{count} layers from the card: {', '.join(names)}"


@test("wifi-off")
def t_wifi_off(d, out):
    """(L2) WiFi switched off with the map's connection still open and data waiting in it, then used
    again: v2.5.0 crashed there. This computer is the tile server, so both must be on one network."""
    need_hooks(d)
    if not re.match(r"^> \d", d.cli.run("net")):
        raise Skip("no map fetcher (not an L2)")
    body = b"x" * 3000

    class Tile(http.server.BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"

        def do_GET(self):
            self.send_response(200)
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            self.wfile.flush()
            time.sleep(0.5)   # the tile is taken by now: this stays unread in its connection
            self.wfile.write(b"y" * 4000)

        def log_message(self, *a):
            pass

    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:   # sends nothing: which address is ours
        s.connect(("192.0.2.1", 9))
        here = s.getsockname()[0]
    srv = http.server.ThreadingHTTPServer(("", 0), Tile)
    srv.daemon_threads = True
    threading.Thread(target=srv.serve_forever, daemon=True).start()

    def state():
        return [int(x) for x in d.cli.get("net").split(",")]

    def until(what, ok, secs):
        end = time.time() + secs
        while time.time() < end:
            st = state()
            if ok(st):
                return st
            time.sleep(0.3)
        return None

    held = d.cli.get("slow").split() if d.knows("slow") else None   # how many passes held the loop, then which
    try:
        for turn in range(3):
            r = d.cli.run("net on")
            if r.startswith("Error"):
                raise Skip(r)
            if not until("on", lambda s: s[1], 30):
                raise Skip("the saved network isn't in range")
            check(d.cli.run(f"net get http://{here}:{srv.server_port}/{turn}") == "OK", "the fetch didn't start")
            got = until("tile", lambda s: s[2], 40)
            check(got, "no answer")
            if got[2] != 1 and turn == 0:
                raise Skip(f"this computer can't be reached from the device ({got[2]}): another network, a firewall?")
            check(got[2] == 1 and got[3] == len(body), f"turn {turn + 1}: {got}")
            time.sleep(1.5)
            check(d.cli.run("net off") == "OK", "net off")
            off = until("off", lambda s: not s[0], 10)
            check(off and off[4] == 0, f"the radio stayed on: {state()}")
        if held:
            now = d.cli.get("slow").split()
            check(now[0] == held[0], f"the loop stood still while WiFi came or went: {' '.join(now[1:])} (at ms:for ms)")
        return "3 times off and on again"
    finally:
        d.cli.run("net off")
        srv.shutdown()


@test("lang-pack")
def t_lang_pack(d, out):
    """A language pack (Polish, made from po/pl.po) put on: the screen in it, the console English; then the device as it was (its own pack made again from its .po)."""
    try:
        info = langpack.dev_info(d.dev)
    except DeviceError as e:
        raise Skip(f"no language packs ({e})")
    if info["state"] != 0:
        raise Skip(langpack.describe(info))
    had = info["id"]
    if had and info["code"] != "pl":   # its pack can't be read back: put back from its .po, if there is one
        try:
            had_data = langpack.make(info["code"])
        except SystemExit:
            raise Skip(f"it has a {info['code']} pack, which this test would replace for good")
    lang_was = d.cli.get("get display.language") if had else None
    data = langpack.make("pl")
    t0 = time.time()
    lid = langpack.put(d.dev, data, info)
    secs = time.time() - t0
    try:
        check(lid == 1, f"END said language {lid}")
        now = langpack.dev_info(d.dev)
        check(now["id"] == 1 and now["code"] == "pl" and now["size"] == len(data), f"INFO: {now}")
        check(d.cli.get("get display.language") == "Polski", "display.language isn't Polski")
        check("Polski (pl)" in d.cli.run("lang"), f"lang: {d.cli.run('lang')!r}")
        check(d.cli.get("opts display.language").split("|")[3:] == ["English", "Polski"],
              f"opts: {d.cli.run('opts display.language')!r}")
        shot(d, out, "lang-pl.png")
    finally:
        if not had:   # it had none: off again
            langpack.delete(d.dev)
        else:         # its own pack back, and the language it showed
            if info["code"] != "pl":
                langpack.put(d.dev, had_data)
            d.cli.put("set display.language " + lang_was)
    if not had:
        check(langpack.dev_info(d.dev)["id"] == 0, "the pack didn't come off")
    else:
        check(d.cli.get("get display.language") == lang_was, f"display.language isn't {lang_was} again")
    return f"{len(data)} bytes in {secs:.1f} s" + ("" if not had else f", its {info['code']} pack put back")


def shot(d, out, name):
    """The screen as a PNG in `out` (the image), or None without screenshots."""
    s = read_screen(d.dev)
    if s is None:
        return None
    img = screenshot.to_image(s, scale=1 if s[2] >= 240 else 3)
    img.save(out / name)
    return img


@test("screenshot")
def t_screenshot(d, out):
    """The screen over USB as a PNG, not all black."""
    img = shot(d, out, "screen.png")
    if img is None:
        raise Skip("no screenshot (old firmware, or the phone app holds it)")
    check(img.getextrema() != ((0, 0), (0, 0), (0, 0)), "the screen is all black")
    note = ""
    if read_screen(d.dev)[0] == 2:
        # A colour screen asked for RLE: the same picture as without, while
        # the screen stays put (a clock may tick between two: a few goes).
        for _ in range(5):
            a, z, b = read_screen(d.dev), read_screen(d.dev, rle=True), read_screen(d.dev)
            check(z is not None and len(z[4]) == len(a[4]), "the RLE frame is not a whole screen")
            if a[4] == b[4]:
                check(z[4] == a[4], "the RLE frame is not the screen")
                note = ", RLE the same"
                break
    return f"{img.width}x{img.height}{note}, {out / 'screen.png'}"


# ── With the test hooks (a --flash build) ──────────────────────────────────

@test("live-view")
def t_live_view(d, out):
    """The screen as the configurator's live view asks for it (2.6): "nothing
    changed" while it stays put, a colour screen's frames as what changed since
    the last; each the same picture as a whole one asked for beside it."""
    first = read_screen(d.dev, live=True)
    if first is None:
        raise Skip("no screenshot (old firmware, or the phone app holds it)")
    if d.knows("idle"):
        d.cli.run("idle settings")   # the L2: a list to drag
    same = 0
    last = first
    how = d.cli.run("input")
    moves = {"> touch": ["swipe 160 180 160 80 500", "swipe 160 80 160 180 500"],
             "> keys": ["key right", "key left"], "> button": ["btn click"]}.get(how, [])
    frames, checked, wrong, end = 0, 0, 0, time.time() + 12
    k = 0
    while time.time() < end:
        if moves and k % 25 == 0:
            d.cli.run(moves[k // 25 % len(moves)])
        k += 1
        now = read_screen(d.dev, live=True, last=last)
        check(now is not None, f"no frame after {frames}")
        same += now is last
        frames += now is not last
        last = now
        if k % 25 == 24:   # come to rest: against a whole frame, before and after the same
            time.sleep(0.8)
            last = read_screen(d.dev, live=True, last=last)
            a = read_screen(d.dev)
            b = read_screen(d.dev)
            if a[4] == b[4]:
                # A toast or the clock's minute can come between the two reads: once.
                ok = last[4] == a[4]
                checked += ok
                wrong += not ok
                check(wrong < 2, f"after {frames} frames the live view is not the screen, twice")
            last = read_screen(d.dev, live=True)
    if d.knows("idle"):
        d.cli.run("idle home")
    check(checked > 0, "the screen never came to rest")
    check(same > 0, "never \"nothing changed\"")
    return f"{frames} new frames, {same} times nothing changed, {checked} times the same as a whole one"


@test("loops")
def t_loops(d, out):
    """How often loop() runs and how busy it is, screen on and off: the
    firmware's own measure of what it wakes for (no current meter needed)."""
    need_hooks(d)
    if not d.knows("loops"):
        raise Skip("no loops command (older test build)")
    res = {}
    naps = d.cli.run("nap battery") == "OK"   # ui-new: as unplugged, or the USB's own 1 ms passes are counted
    try:
        for state, secs in (("on", 8), ("off", 12)):
            d.cli.run(f"screen {state}")
            time.sleep(2)
            d.cli.get("loops")   # from here
            time.sleep(secs)
            f = d.cli.get("loops").split(",")
            res[state] = (int(f[0]), float(f[1]))
    finally:
        if naps:
            d.cli.run("nap usb")
        d.cli.run("screen on")
    (out / "loops.json").write_text(json.dumps(res))
    if naps:
        check(res["off"][0] < 200, f"{res['off'][0]} passes a second with the screen off: the loop doesn't sleep")
        check(res["on"][0] < 400, f"{res['on'][0]} passes a second with the screen on: the loop doesn't sleep")
    return "  ".join(f"screen {k}: {v[0]}/s, {v[1]}% busy" for k, v in res.items())


def internal_ram(d):
    """(free, largest block) of the ESP32's internal RAM, in bytes."""
    f = d.cli.get("psram").split(",")
    return int(f[6]), int(f[7])


def task_list(d):
    """{task: (bytes of its stack never used, permille of a core since the last look)}."""
    res, at = {}, 0
    while True:
        rows = [r.split() for r in d.cli.run(f"tasks {at}")[1:].split(",") if r.strip()]   # ">" alone: none past the last
        for r in rows:
            res[" ".join(r[:-2])] = (int(r[-2]), int(r[-1]))
        at += 6
        if len(rows) < 6:
            return res


# Bytes of internal RAM that must stay free (color boards), with room to spare
# below what was measured on a MeshPager X2 (2026-12-30: 96, 73, 71, 47 KB).
# WiFi takes 25 KB as it joins, a TLS connection 10 more.
RAM_FLOOR = {"home": 78000, "wifi": 58000, "radio": 56000, "radio+wifi": 34000}
STACK_FLOOR = 350   # bytes no task may come nearer to its stack's end than


@test("memory-floor")
def t_memory_floor(d, out):
    """(Color boards) Internal RAM left on the home page, with WiFi up, with
    the FM radio on and with both (WiFi leaving its sound whole), and what
    every task's stack has to spare."""
    need_hooks(d)
    if not d.knows("tasks 0") or not d.knows("psram"):
        raise Skip("not a color board")
    left = {}

    def look(state):
        time.sleep(1)
        left[state] = internal_ram(d)

    sdr = d.knows("sdr")
    try:
        d.cli.run("screen on")
        d.cli.run("idle home")
        if d.cli.get("net").split(",")[0] == "1":   # the start's own look at the network's clock
            d.cli.run("net off")
            time.sleep(6)
        look("home")
        if sdr:
            check(d.cli.run("idle fm") == "OK", "the radio refused")
            time.sleep(3)
            check(receiver_state(d)["state"] == 1, "the radio didn't start")
            look("radio")
            d.cli.run("idle home")
        if not d.cli.run("net on").startswith("Error"):
            time.sleep(8)
            if d.cli.get("net").split(",")[1] == "1":
                look("wifi")
                if sdr:
                    d.cli.run("screen on")
                    check(d.cli.run("idle fm") == "OK", "the radio refused with WiFi on")
                    time.sleep(3)
                    a = receiver_state(d)
                    check(a["state"] == 1, "the radio didn't start with WiFi on")
                    time.sleep(4)
                    b = receiver_state(d)
                    check(b["breaks"] - a["breaks"] <= 1 and b["late"] == a["late"], f"WiFi breaks the radio up: {a} then {b}")
                    look("radio+wifi")
        tasks = task_list(d)
    finally:
        d.cli.run("idle home")
        d.cli.run("net off")
    (out / "memory-floor.json").write_text(json.dumps({"left": left, "tasks": tasks}))
    for state, (free, big) in left.items():
        check(free >= RAM_FLOOR[state], f"{state}: {free} bytes of internal RAM left, {RAM_FLOOR[state]} wanted")
    name, (spare, _) = min(tasks.items(), key=lambda t: t[1][0])
    check(spare >= STACK_FLOOR, f"the stack of {name} has {spare} bytes to spare")
    return "  ".join(f"{k} {v[0] // 1024} KB" for k, v in left.items()) + f"  tightest stack {name} {spare}"


@test("light-sleep")
def t_light_sleep(d, out):
    """(MeshPager X2) As on battery with the screen off: mostly asleep, off the
    USB bus meanwhile and back on it after, without a restart."""
    need_hooks(d)
    r = d.cli.run("naps")
    if not re.match(r"^> \d", r):
        raise Skip("no light sleep in this build")
    if d.cli.get("gps").startswith("on"):
        raise Skip("the GPS is on: it keeps the chip awake")

    def naps():
        return [int(x) for x in d.cli.get("naps").split(",")]

    if naps()[3] < 35000:   # Bluetooth advertises fast for 30 s from a start, which leaves no time to sleep
        time.sleep(35 - naps()[3] / 1000)
    d.cli.run("net off")
    d.cli.run("screen off")
    a, t0, secs = naps(), time.time(), 20
    check(d.cli.run(f"naps {secs}") == "OK", "naps refused")
    d.close()
    time.sleep(secs + 2)
    p = wait_port(20, board=d.board, prefer=d.port)
    check(p, "the device didn't come back on USB")
    d.port = p
    d.open()
    b, took = naps(), time.time() - t0
    d.cli.run("screen on")
    check(b[3] > a[3], "it restarted")
    slept = (b[2] - a[2]) / 1000
    check(abs((b[3] - a[3]) / 1000 - took) < 1, f"its clock counted {(b[3] - a[3]) / 1000:.1f} s of {took:.1f}")
    check(slept > secs * 0.6, f"asleep {slept:.1f} s of {secs}")
    return f"asleep {slept:.1f} s of {secs}, {b[0] - a[0]} naps, {b[1] - a[1]} ended by a packet or the button"


@test("gps-restart", needs_reboot=True)
def t_gps_restart(d, out):
    """The GPS switched on goes on talking after a restart, which takes its power
    for a moment, and after being switched off and on again at once."""
    def heard():
        m = re.search(r"\bub:(\d+)", d.cli.run("gps diag"))
        if not m:
            raise Skip("no GPS on this board")
        return int(m[1])

    def talks(when):
        time.sleep(3)      # its start-up lines are over
        a = heard()
        time.sleep(2.5)
        n = heard() - a
        check(n > 0, f"the GPS is silent {when}")
        return n

    heard()
    was = d.cli.get("gps").startswith("on")
    try:
        d.cli.put("gps on")
        n = [talks("once on")]
        d.cli.put("gps off")
        d.cli.put("gps on")
        n.append(talks("after off and on"))
        for _ in range(2):
            d.reboot()
            n.append(talks("after a restart"))
    finally:
        if not was:
            d.cli.put("gps off")
    return "bytes in 2.5 s: " + ", ".join(map(str, n))


def need_hooks(d):
    if not d.hooks:
        raise Skip("needs a test build (--flash, not --release)")


def ui_state(d):
    r = d.cli.get("ui").split("|")
    return {"screen": r[0], "alert": r[1], "locked": r[2] == "1", "display": r[3],
            "seq": int(r[4]) if len(r) > 4 else None}


def has_keys(d):
    return d.hooks and d.knows("key cancel")


def go_home(d):
    """Out of wherever the UI is, onto Home. The boot splash takes no keys
    (3 s, ui-new BOOT_SCREEN_MILLIS): a test run straight after a start waits it out."""
    end = time.time() + 8
    while ui_state(d)["screen"] == "splash" and time.time() < end:
        time.sleep(0.3)
    for _ in range(4):
        d.cli.put("key cancel")
        time.sleep(0.25)
    d.cli.put("key home")
    time.sleep(0.5)
    st = ui_state(d)
    if st["locked"]:
        raise Skip("the screen is locked")
    check(st["screen"].startswith("home"), f"not on Home: {st['screen']}")
    return st


@test("keys")
def t_keys(d, out):
    """Keys move the UI: Home, its context menu opened and closed."""
    need_hooks(d)
    if not has_keys(d):
        raise Skip("no keys on this frontend (a touch screen)")
    st = go_home(d)
    check(st["display"] == "on", "the screen is off after keys")
    d.cli.put("key enter long")   # Home's context menu ...
    time.sleep(0.5)
    shot(d, out, "home-menu.png")
    d.cli.put("key cancel")       # ... and out of it
    time.sleep(0.3)
    check(ui_state(d)["screen"].startswith("home"), "not back on Home after the menu")
    r = d.cli.run("key sideways")
    check(r.startswith("Error"), f"a bad key name: {r!r}")


HWCHECK_RE = re.compile(r"^HW \S+ .+: keys (?P<keys>.+?) light (?P<light>[yn?-]) snd (?P<snd>[yn?-]) "
                        r"vib (?P<vib>[yn?-]) led (?P<led>[yn?-]) gps (?P<gps>\S+) sens (?P<sens>\d+) "
                        r"fs (?P<fs>\S+) batt (?P<batt>\d+)$")


@test("hwcheck")
def t_hwcheck(d, out):
    """Tools > Hardware test (-D SOLO_HWTEST) run through with nobody at the
    device: a key answers the first question yes, the rest time out as no;
    then `hwcheck`'s line, its file written and read back on every filesystem."""
    need_hooks(d)
    if not d.knows("hwcheck"):
        raise Skip("no hardware test in this frontend")
    d.cli.put("open hwtest")
    time.sleep(0.5)
    check(ui_state(d)["screen"] == "hwtest", "Tools > Hardware test didn't open")
    shot(d, out, "hwtest-keys.png")
    line = d.cli.get("hwcheck")   # before a run: the screen's part "?"
    check(HWCHECK_RE.match(line), f"hwcheck: {line!r}")
    time.sleep(17)   # the keys step waits 15 s for a key no one presses; then the first question
    shot(d, out, "hwtest-ask.png")
    d.cli.put("key enter")   # yes to whichever question shows
    deadline = time.time() + 60
    while time.time() < deadline:
        time.sleep(2)
        line = d.cli.get("hwcheck")
        if not line.split(": ", 1)[1].startswith("keys ? "):
            break
    m = HWCHECK_RE.match(line)
    check(m, f"hwcheck after the run: {line!r}")
    shot(d, out, "hwtest-done.png")
    answers = [m[k] for k in ("light", "snd", "vib", "led")]
    asked = [a for a in answers if a != "-"]
    check(not asked or asked[0] == "y", f"the key didn't answer the first question: {line!r}")
    check(all(a in ("n", "-") for a in asked[1:]), f"an unanswered question isn't no: {line!r}")
    check(all(p == "ok" for p in m["fs"].split("/")), f"a filesystem failed: {line!r}")
    d.cli.put("key cancel")
    time.sleep(0.5)
    check(ui_state(d)["screen"] != "hwtest", "a key didn't leave the summary")
    go_home(d)
    return line


def next_page(d, press, tries=8):
    """Home's next page: `press` (a key, a click) until the page changes, as
    Favourites first walks its tiles. The page now."""
    was = ui_state(d)["screen"]
    for _ in range(tries):
        press()
        now = ui_state(d)["screen"]
        if now != was:
            return now
    return was


def key_right(d):
    d.cli.put("key right")
    time.sleep(0.35)


def home_to(d, page, press=None, pages=14):
    """Home's pages stepped until `page` shows; False if it never does (hidden)."""
    press = press or (lambda: key_right(d))
    for _ in range(pages):
        if ui_state(d)["screen"] == f"home/{page}":
            return True
        next_page(d, press)
    return ui_state(d)["screen"] == f"home/{page}"


@test("screens")
def t_screens(d, out):
    """Home's pages one by one, each opened where it opens a screen, with a
    screenshot of each; then back to Home. The UI stays up throughout."""
    need_hooks(d)
    if not has_keys(d):
        raise Skip("no keys on this frontend (a touch screen)")
    go_home(d)
    seen, opened = [], []
    for _ in range(14):
        sc = ui_state(d)["screen"]
        page = sc.split("/", 1)[-1]
        if page in seen:
            break
        seen.append(page)
        shot(d, out, f"home-{page}.png")
        if page in ("tools", "settings", "map"):
            d.cli.put("key enter")
            time.sleep(0.6)
            now = ui_state(d)["screen"]
            check(not now.startswith("home/") or now != sc, f"Enter on {page} opened nothing")
            shot(d, out, f"open-{page}.png")
            opened.append(f"{page}>{now}")
            go_home(d)
            home_to(d, page)
        next_page(d, lambda: key_right(d))
    check(len(seen) >= 3, f"Home's pages: {seen}")
    return f"pages {', '.join(seen)}; opened {', '.join(opened) or 'none'}"


TOUR = ["messages", "nearby", "trail", "settings", "tools", "dashboard", "auto-advert", "battery",
        "live-share", "locator", "compass", "repeater", "clock", "sos", "bot", "flashlight"]


@test("screen-tour")
def t_screen_tour(d, out):
    """Every screen the keys reach, opened as its menu entry opens it, with a
    screenshot; Up/Down a few rows there and back (no Enter: nothing changed),
    then Home. Each must stay up and keep its place. Flashlight leaves on any
    key, so it only gets opened."""
    need_hooks(d)
    if not d.knows("open home"):
        raise Skip("no 'open' on this frontend")
    go_home(d)
    seen = []
    try:
        for name in TOUR:
            check(d.cli.run(f"open {name}") == "OK", f"open {name} refused")
            time.sleep(0.5)
            st = ui_state(d)
            check(st["screen"] == name, f"open {name}: the UI shows {st['screen']}")
            check(st["display"] == "on", f"{name}: the display is off")
            shot(d, out, f"tour-{name}.png")
            if name != "flashlight":
                for k in ("down", "down", "down", "up", "up", "up"):
                    d.cli.put(f"key {k}")
                    time.sleep(0.15)
                time.sleep(0.4)
                st = ui_state(d)
                check(st["screen"] == name, f"{name}: Up/Down left it for {st['screen']}")
            seen.append(name)
            check(d.cli.run("open home") == "OK", "open home refused")
            time.sleep(0.4)
            check(ui_state(d)["screen"].startswith("home"), f"back from {name}: not on Home")
    finally:
        d.cli.run("open home")
    check(d.cli.run("open nothing-such").startswith("Error"), "an unknown screen isn't an error")
    return f"{len(seen)} screens"


M_LAT = 1 / 111320.0


def offset(lat, lon, north_m, east_m):
    return lat + north_m * M_LAT, lon + east_m * M_LAT / math.cos(math.radians(lat))


def guide_state(d):
    st, slot, left, off, label = d.cli.get("guide").split(",", 4)
    return {"state": int(st), "slot": int(slot), "left": int(left), "off": int(off), "label": label}


def need_gps(d):
    """A fake fix needs a GPS for it to stand in front of: a board without one skips."""
    r = d.cli.run("fakegps off")
    if "no GPS" in r:
        raise Skip("no GPS on this board")


@test("gps-fake")
def t_gps(d, out):
    """A fake fix taken, bad ones refused."""
    need_hooks(d)
    need_gps(d)
    lat, lon = 49.2319, 19.9817
    try:
        d.cli.put(f"fakegps {lat},{lon},1500")
        time.sleep(1.5)
        r = d.cli.run("fakegps 91,0")
        check(r.startswith("Error"), f"91 N taken: {r!r}")
        r = d.cli.run("fakegps nowhere")
        check(r.startswith("Error"), f"a bad position taken: {r!r}")
    finally:
        d.cli.put("fakegps off")


LAT0, LON0 = 49.25, 19.95
ON, OFF, FINISHED = 1, 2, 3


class Walk:
    """A route on the device walked by fake fixes, in metres north / east of
    LAT0, LON0. As a context manager it sends the route and cleans up after:
    the guide stopped, the fake fix off, the route deleted. Each step logs the
    guide's state and the banner showing, for <name>.txt in the report."""

    def __init__(self, d, out, name, legs=None):
        self.d, self.out, self.name = d, out, name
        self.legs = legs   # [(north, east), ...] of the route, or None (a trail's Track back)
        self.alerts, self.log, self.slot = [], [], None
        self.stale, self.last = ("-", None), ("-", None)
        self.has_ui = d.knows("ui")

    def __enter__(self):
        need_gps(self.d)
        if self.legs is not None:
            try:
                info = route.dev_info(self.d.dev)
            except DeviceError as e:
                raise Skip(f"no routes ({e})")
            if info["used"] == (1 << info["slots"]) - 1:
                raise Skip("every route slot is taken")
            pts = [offset(LAT0, LON0, n, e) + (None,) for n, e in self.legs]
            self.slot = upload_route(self.d, info, pts, "hwtest " + self.name)
        return self

    def __exit__(self, *exc):
        (self.out / f"{self.name}.txt").write_text("\n".join(self.log) + "\n\nalerts: " + ", ".join(self.alerts) + "\n")
        self.d.cli.run("follow off")
        self.d.cli.run("fakegps off")
        if self.slot is not None:
            try:
                self.d.dev.ask(bytes([route.CMD_ROUTE, route.DELETE, self.slot]), 0)
            except DeviceError:
                pass
        return False

    def put(self, north, east):
        la, lo = offset(LAT0, LON0, north, east)
        self.d.cli.put(f"fakegps {la:.6f},{lo:.6f}")

    def follow(self, reversed=False):
        self.d.cli.put(f"follow {self.slot}" + (" reversed" if reversed else ""))
        self.left_over()

    def left_over(self):
        """A banner still up from before (the last test's "Route finished") isn't this walk's:
        the count of banners shown tells a new one with the same text from it."""
        st = ui_state(self.d) if self.has_ui else None
        self.stale = (st["alert"], st["seq"]) if st else ("-", None)

    def at(self, north, east=0, wait=1.1):
        self.put(north, east)
        time.sleep(wait)
        g = guide_state(self.d)
        st = ui_state(self.d) if self.has_ui else {"alert": "-", "seq": None}
        a, seq = st["alert"], st["seq"]
        if (a, seq) == self.stale:
            a = "-"
        elif a != "-" and (seq is None and a != self.last[0] or seq is not None and seq != self.last[1]):
            self.alerts.append(a)
        if a != "-":
            self.last = (a, seq)
        self.log.append(f"{north:5.0f} N {east:5.0f} E: {g['state']} {g['label']}" + (f"  [{a}]" if a != "-" else ""))
        return g

    def path(self, points, step=40, wait=1.1):
        """Walks straight between (north, east) points, a fix every `step` m; the last state."""
        g = None
        for (n0, e0), (n1, e1) in zip(points, points[1:]):
            dist = math.hypot(n1 - n0, e1 - e0)
            k = max(1, int(math.ceil(dist / step)))
            for i in range(1, k + 1):
                g = self.at(n0 + (n1 - n0) * i / k, e0 + (e1 - e0) * i / k, wait)
        return g

    def saw(self, text):
        return any(text in a for a in self.alerts)

    def check_alerts(self, *want, absent=()):
        if not self.has_ui:
            return
        for w in want:
            check(self.saw(w), f"no {w!r} alert (saw {self.alerts})")
        for w in absent:
            check(not any(a.startswith(w) for a in self.alerts), f"a {w!r} alert, which shouldn't be (saw {self.alerts})")


STRAIGHT = [(100 * i, 0) for i in range(9)]   # 800 m north


@test("route-walk")
def t_route_walk(d, out):
    """800 m north: on it, 100 m off to the east, back on, to the end."""
    need_hooks(d)
    with Walk(d, out, "route-walk", STRAIGHT) as w:
        w.put(0, 0); time.sleep(1.2)
        w.follow()
        g = w.at(0, 0, 2.2)
        check(g["state"] == ON, f"at the start: state {g['state']} ({g['label']})")
        check(abs(g["left"] - 800) < 30, f"at the start {g['left']} m left, not 800")
        g = w.path([(0, 0), (320, 0)])
        check(g["state"] == ON and abs(g["left"] - 480) < 40, f"at 320 m: {g}")
        w.path([(320, 0), (320, 100)], step=25)
        g = w.at(320, 100, 2.2)
        check(g["state"] == OFF, f"100 m off the route: state {g['state']} ({g['label']})")
        check(abs(g["off"] - 100) < 15, f"off by {g['off']} m, not 100")
        w.path([(320, 100), (320, 0)])
        g = w.at(320, 0, 2.2)
        check(g["state"] == ON, f"back on the route: state {g['state']} ({g['label']})")
        w.path([(320, 0), (800, 0)])
        g = w.at(800, 0, 2.2)
        check(g["state"] == FINISHED, f"at the end: state {g['state']} ({g['label']})")
        w.check_alerts("Off route", "Back on route", "Route finished")
    return "on, off, back on, finished; alerts: " + ", ".join(w.alerts)


@test("route-reversed")
def t_route_reversed(d, out):
    """The same 800 m followed reversed: from its north end down to the south."""
    need_hooks(d)
    with Walk(d, out, "route-reversed", STRAIGHT) as w:
        w.put(800, 0); time.sleep(1.2)
        w.follow(reversed=True)
        g = w.at(800, 0, 2.2)
        check(g["state"] == ON and abs(g["left"] - 800) < 30, f"at the north end: {g}")
        g = w.path([(800, 0), (400, 0)])
        check(g["state"] == ON and abs(g["left"] - 400) < 40, f"half way down: {g}")
        w.path([(400, 0), (0, 0)])
        g = w.at(0, 0, 2.2)
        check(g["state"] == FINISHED, f"at the south end: state {g['state']} ({g['label']})")
        w.check_alerts("Route finished")
    return "finished at the start of the route"


@test("route-loop")
def t_route_loop(d, out):
    """A loop (a 200 m square, start = end): followed from the start, it does
    not finish at once, and does finish once walked round."""
    need_hooks(d)
    sq = [(0, 0), (200, 0), (200, 200), (0, 200), (0, 0)]
    legs = [(0, 0), (100, 0), (200, 0), (200, 100), (200, 200), (100, 200), (0, 200), (0, 100), (0, 0)]
    with Walk(d, out, "route-loop", legs) as w:
        w.put(0, 0); time.sleep(1.2)
        w.follow()
        g = w.at(0, 0, 3.2)
        check(g["state"] == ON, f"at the start of a loop: state {g['state']} ({g['label']})")
        check(abs(g["left"] - 800) < 40, f"at the start {g['left']} m left, not 800")
        g = w.path(sq[:2])
        check(g["state"] == ON, f"200 m into the loop: state {g['state']} ({g['label']})")
        w.path(sq[1:])
        g = w.at(0, 0, 2.2)
        check(g["state"] == FINISHED, f"round the loop: state {g['state']} ({g['label']})")
        w.check_alerts("Route finished")
    return "not finished at the start, finished round it"


@test("route-far-start")
def t_route_far(d, out):
    """Started 300 m east of the route: off it, no "Off route" for that; on
    reaching it "On route", not "Back on route"."""
    need_hooks(d)
    with Walk(d, out, "route-far-start", STRAIGHT) as w:
        w.put(200, 300); time.sleep(1.2)
        w.follow()
        g = w.at(200, 300, 2.2)
        check(g["state"] == OFF, f"300 m away: state {g['state']} ({g['label']})")
        w.path([(200, 300), (200, 0)])
        g = w.at(200, 0, 2.2)
        check(g["state"] == ON, f"on reaching the route: state {g['state']} ({g['label']})")
        w.check_alerts("On route", absent=("Off route", "Back on route"))
    return "alerts: " + ", ".join(w.alerts)


@test("route-shortcut")
def t_route_short(d, out):
    """A U (400 m north, 100 m east, 400 m south) with a long tail east: cut
    across the U, the guide takes up the far side instead of calling you off."""
    need_hooks(d)
    legs = [(0, 0), (200, 0), (400, 0), (400, 100), (200, 100), (0, 100), (0, 600), (0, 1100)]
    with Walk(d, out, "route-shortcut", legs) as w:
        w.put(0, 0); time.sleep(1.2)
        w.follow()
        w.path([(0, 0), (200, 0)])
        w.path([(200, 0), (200, 100)], step=25)
        g = None
        for _ in range(12):   # off the route a full search runs at most every 10 s
            g = w.at(200, 100, 1.0)
            if g["state"] == ON:
                break
        check(g["state"] == ON, f"across the U: state {g['state']} ({g['label']})")
        # 1900 m in all; across the U is 700 m along it (400 up, 100 over, 200 down)
        check(abs(g["left"] - 1200) < 60, f"taken up with {g['left']} m left, not ~1200 (the far side)")
    return f"{g['left']} m left after the shortcut"


@test("route-resume", needs_reboot=True)
def t_route_resume(d, out):
    """An out-and-back route (400 m north and back down the same line), a
    restart on the way back: the guide picks up on the way back, where it was.
    Found afresh it would take the way out, the earliest of the two."""
    need_hooks(d)
    legs = [(100 * n, 0) for n in (0, 1, 2, 3, 4, 3, 2, 1, 0)]
    with Walk(d, out, "route-resume", legs) as w:
        d.cli.put("guidesave 0")   # the walk takes seconds; the guide saves at most every 2 min
        w.put(0, 0); time.sleep(1.2)
        w.follow()
        w.path([(0, 0), (400, 0), (200, 0)])
        before = guide_state(d)
        check(before["state"] == ON and abs(before["left"] - 200) < 40, f"before the restart: {before}")
        d.reboot()
        g = guide_state(d)
        check(g["slot"] == w.slot, f"after the restart the guide follows slot {g['slot']}, not {w.slot}")
        g = w.at(200, 0, 2.5)   # the fake fix went with the restart: where we are, again
        check(g["state"] == ON, f"after the restart: state {g['state']} ({g['label']})")
        check(abs(g["left"] - before["left"]) < 60,
              f"after the restart {g['left']} m left, before {before['left']}" + (" (taken up on the way out)" if g["left"] > 500 else ""))
    return f"{before['left']} m left before the restart, {g['left']} m after"


@test("route-resume-away", needs_reboot=True)
def t_route_resume_away(d, out):
    """A loop route (a 400 m square, start = end), a restart halfway round
    with the first fix 1.3 km away (a detour): off the route, the progress
    kept; back where it was, on it again with the same distance left. Found
    afresh it would take the start of the loop."""
    need_hooks(d)
    legs = [(0, 0), (400, 0), (400, 400), (0, 400), (0, 0)]
    with Walk(d, out, "route-resume-away", legs) as w:
        d.cli.put("guidesave 0")
        w.put(0, 0); time.sleep(1.2)
        w.follow()
        w.path([(0, 0), (400, 0), (400, 400)])
        before = guide_state(d)
        check(before["state"] == ON and abs(before["left"] - 800) < 60, f"before the restart: {before}")
        d.reboot()
        g = w.at(400, 1700, 2.5)
        check(g["state"] == OFF, f"restarted 1.3 km away: state {g['state']} ({g['label']}), not off the route")
        check(abs(g["left"] - before["left"]) < 60, f"away: {g['left']} m left, before {before['left']}")
        w.path([(400, 1700), (400, 900), (400, 400)])
        g = guide_state(d)
        check(g["state"] == ON, f"back where it was: state {g['state']} ({g['label']})")
        check(abs(g["left"] - before["left"]) < 80,
              f"back: {g['left']} m left, before {before['left']}" + (" (taken up at the loop's start)" if g["left"] > 1200 else ""))
    return f"{before['left']} m left before, {g['left']} m back on it"


@test("loop-watchdog", needs_reboot=True)
def t_loop_watchdog(d, out):
    """The main loop stuck ("hang"): within 30 s the watchdog restarts the device
    (helpers/Watchdog.h, every board), and the reason is there after ("boot"); on
    the L2 a core dump too (Diagnostics' "Last start" / "Last crash")."""
    need_hooks(d)
    if not d.knows("boot"):
        raise Skip("no loop watchdog on this board")
    try:
        d.cli.run("hang")
    except (DeviceError, serial.SerialException, OSError):
        pass
    t0 = time.time()
    # A C6's USB/JTAG port stays through the chip's reset, and opening it again
    # restarts the chip (companion.py): asked on the same connection till it
    # answers. An nRF52's port, or the L2's TinyUSB one, goes: opened again.
    reply, t, d.dev.timeout = None, d.dev.timeout, 2.0
    try:
        while time.time() - t0 < 75 and d.port in candidate_ports():
            try:
                reply = d.cli.get("boot")
                break
            except DeviceError:   # stuck, or restarting: asked again
                time.sleep(1)
            except (serial.SerialException, OSError):   # the connection gone with the restart
                break
    finally:
        d.dev.timeout = t
    if reply is None:
        d.close()
        p = wait_port(max(5, 75 - (time.time() - t0)), board=d.board, prefer=d.port)
        check(p, "the device didn't come back from the hang (frozen: no watchdog?)")
        d.port = p
        time.sleep(1)
        d.open()
        reply = d.cli.get("boot")
    secs = time.time() - t0
    check(secs > 20, f"answering {secs:.0f} s after the hang: the loop wasn't stuck")
    why, crash = reply.split(",", 1)
    check("watchdog" in why.lower(), f"started again by {why!r}, not the watchdog")
    if crash.strip() == "-":   # a board that keeps no core dump
        return f"restarted after {secs:.0f} s ({why})"
    check(crash.strip() != "", "no core dump of the hang")
    return f"restarted after {secs:.0f} s, last crash {crash}"


@test("crash-report", needs_reboot=True)
def t_crash_report(d, out):
    """A hang after a few screens: after the watchdog's restart a report is on
    the card (meshcore/crash/) with the backtrace and the last things done,
    the screen opened just before the hang the last of them. Deleted after."""
    need_hooks(d)
    if not d.knows("crash"):
        raise Skip("no crash report on this board")
    need_card(d)
    for w in ("map", "settings", "diag"):
        d.cli.put(f"idle {w}")
        time.sleep(0.8)
    d.hang()
    r = d.cli.get("crash")
    try:
        check(r, "no report written after the watchdog restart (an SD card in?)")
        name, ev, bt, last = r.split(",", 3)
        check(bt == "1", f"{name}: no backtrace in it")
        check(int(ev) >= 3, f"{name}: {ev} things noted, not the screens opened")
        check(last.startswith("scr ") and "Diag" in last, f"{name}: the last thing noted is {last!r}, not the Diagnostics screen")
    finally:
        if r:
            d.cli.run("crash rm")
    return f"{name}: {ev} things noted, the last {last!r}"


@test("coverage-crash", needs_reboot=True)
def t_coverage_crash(d, out):
    """Rows recorded, then a hang and the watchdog's restart: the rows are in
    the file after it (synced to the card, not only flushed -- a file left at
    0 B in its directory entry was deleted as empty). A test build's files only."""
    need_hooks(d)
    if not d.knows("boot"):
        raise Skip("no loop watchdog on this board")
    need_card(d)
    r = d.cli.run("cov")
    if not r.startswith("> "):
        raise Skip(f"no coverage recording here ({r})")
    kept = cov_kept(d)
    try:
        d.cli.put("cov auto off")
        d.cli.get("cov home 0,0 0")
        d.cli.put(f"fakegps {LAT0},{LON0}")
        time.sleep(2.5)
        d.cli.put("cov on")
        for _ in range(20):
            time.sleep(1)
            if cov_state(d)["rows"] >= 1:
                break
        name = d.cli.get("cov file")
        check(name, f"no file being written: {cov_state(d)}")
        time.sleep(17)   # past the flush (15 s)
        d.hang()
        c = d.cli.get(f"cov count {name}.csv")
        check(c.split(",")[0] not in ("-1", "0"), f"{name} after the restart: {c} (rows, in the zone): the rows lost")
    finally:
        d.cli.run("cov off")
        d.cli.run("cov clear")
        d.cli.run("fakegps off")
        cov_put_back(d, kept)
    return f"{name}: {c.split(',')[0]} rows kept through the hang"


@test("compass")
def t_compass(d, out):
    """Walked north-east with a fake fix, a target 1.2 km off at 84 degrees: the
    compass shows 044 NE and the target 40 degrees to the right (ui-core/
    CompassView.h, the same on every screen), with a screenshot of it. A board
    with a calibrated magnetometer (the C6, the X2): the screen's
    heading is the magnetometer's, as its own `compass` command gives it."""
    need_hooks(d)
    if not d.knows("compass.view"):
        raise Skip("no compass state in this build")
    opener = "open" if d.knows("open home") else "idle"
    if d.cli.run("fakegps off").startswith("Error") or re.search(r"heading \d", d.cli.run("compass")):
        return compass_mag(d, out, opener)   # a calibrated magnetometer goes before the way walked
    b, g = math.radians(44), math.radians(84)
    with Walk(d, out, "compass") as w:
        try:
            for m in range(0, 65, 5):
                w.put(m * math.cos(b), m * math.sin(b))
                time.sleep(1.1)
            n0, e0 = 60 * math.cos(b), 60 * math.sin(b)
            la, lo = offset(LAT0, LON0, n0 + 1200 * math.cos(g), e0 + 1200 * math.sin(g))
            check(d.cli.run(f"target {la:.6f},{lo:.6f}") == "OK", "target refused")
            check(d.cli.run(f"{opener} compass") == "OK", f"{opener} compass refused")
            time.sleep(1.5)
            parts = d.cli.get("compass.view").split("|")
            v = [int(x) for x in parts[0].split(",")]
            status, heading, _, goal, goal_deg, goal_m, turn = v
            check(status == 0, f"no heading: status {status}")
            check(abs(heading - 44) <= 2, f"heading {heading}, not 44")
            check(goal == 1 and abs(goal_deg - 84) <= 2, f"the target at {goal_deg} deg (goal {goal}), not 84")
            check(abs(goal_m - 1200) <= 30, f"the target {goal_m} m off, not 1200")
            check(abs(turn - 40) <= 3 and parts[1].endswith("right"), f"turn {turn} \"{parts[1]}\", not 40 right")
            img = shot(d, out, "compass.png")
        finally:
            d.cli.run("target off")
            d.cli.run(f"{opener} home")
    return f"{heading} deg, target {turn} deg right at {goal_m} m" + (f", {out / 'compass.png'}" if img else "")


def compass_mag(d, out, opener):
    """The compass test on a board with a magnetometer and no GPS: the screen
    shows the magnetometer's heading (left lying still), no goal without a fix."""
    m = re.search(r"heading (-|\d+)", d.cli.run("compass"))
    if not m or m.group(1) == "-":
        raise Skip("the magnetometer gives no heading (not calibrated?)")
    try:
        check(d.cli.run(f"{opener} compass") == "OK", f"{opener} compass refused")
        time.sleep(1.5)
        parts = d.cli.get("compass.view").split("|")
        status, heading, from_compass, goal = (int(x) for x in parts[0].split(",")[:4])
        mag = int(re.search(r"heading (\d+)", d.cli.run("compass")).group(1))
        check(status == 0 and from_compass == 1 and parts[2] == "Compass",
              f"not the magnetometer's heading: status {status}, from compass {from_compass}, \"{parts[2]}\"")
        diff = (heading - mag + 540) % 360 - 180
        check(abs(diff) <= 3, f"the screen's heading {heading}, the magnetometer's {mag}")
        check(goal == 0, "a goal without a fix")
        img = shot(d, out, "compass.png")
    finally:
        d.cli.run(f"{opener} home")
    return f"{heading} deg from the magnetometer ({mag})" + (f", {out / 'compass.png'}" if img else "")


def receiver_state(d):
    r = d.cli.get("sdr").split("|")
    keys = ("state", "hz", "snr", "pilot", "load", "breaks", "late", "sweep_ms", "err", "stations")
    return dict(zip(keys, (float(x) for x in r[0].split(","))))


@test("receiver")
def t_receiver(d, out):
    """The mesh's radio lent to the FM radio and the spectrum (HAS_SDR), three
    times over: listening keeps up with the samples, a sweep comes round (the
    weather balloons' band too, what stands out in it listened to), stations are searched for, the
    scanner stops at a broadcast station, aircraft are listened for by both
    modems, and on the home page the mesh has its radio back, its settings as
    they were and the noise floor measured anew. Receives only."""
    need_hooks(d)
    if not d.knows("sdr"):
        raise Skip("no receiver in this build")
    radio, seen = d.cli.get("get radio"), []
    try:
        for i in range(3):
            d.cli.run("screen on")
            check(d.cli.run("idle spectrum") == "OK", "the spectrum refused")
            time.sleep(1)
            check(d.cli.run("sdr at 98000 1 0") == "OK", "sdr at refused")
            time.sleep(2)
            s = receiver_state(d)
            check(s["state"] == 2 and not s["err"], f"no sweep: {s}")
            check(0 < s["sweep_ms"] < 300, f"a sweep of 1 MHz took {s['sweep_ms']:.0f} ms")
            sweep = s["sweep_ms"]
            check(d.cli.run("sdr at 98000 0 0") == "OK", "sdr at refused")
            time.sleep(2)
            a = receiver_state(d)
            time.sleep(4)
            b = receiver_state(d)
            check(b["state"] == 1 and not b["err"], f"not listening: {b}")
            check(b["load"] < 95, f"{b['load']:.0f}% of a core")
            check(b["breaks"] - a["breaks"] <= 1 and b["late"] == a["late"], f"samples lost: {a} then {b}")
            seen.append(b["load"])
            check(d.cli.run("idle home") == "OK", "home refused")
            time.sleep(1.5)
            check(receiver_state(d)["state"] == 0, "the radio isn't back")
        # The FM radio's search for stations, the deepest its reader's stack goes.
        d.cli.run("screen on")
        check(d.cli.run("idle fm") == "OK", "the FM radio refused")
        time.sleep(1.5)
        check(d.cli.run("sdr scan") == "OK", "the search refused")
        end = time.time() + 45
        time.sleep(0.5)
        while receiver_state(d)["state"] == 3 and time.time() < end:
            time.sleep(0.3)
        b = receiver_state(d)
        check(b["state"] == 1 and not b["err"], f"the search for stations: {b}")
        check(b["stations"] > 0, "no station found")
        spare = task_list(d)["sdr_read"][0]
        check(spare >= 2 * STACK_FLOOR, f"the stack of sdr_read has {spare} bytes to spare")
        # The scanner: over broadcast FM, where somebody always talks.
        d.cli.run("screen on")
        check(d.cli.run("idle scan") == "OK", "the scanner refused")
        time.sleep(1)
        check(d.cli.run("sdr scan at 88000 108000") == "OK", "sdr scan at refused")
        end, scan = time.time() + 12, None
        while time.time() < end:
            scan = d.cli.get("sdr hear").split("|")[0].split(",")
            if scan[2] == "1":
                break
            time.sleep(0.2)
        check(scan[2] == "1", f"no station found: {scan}")
        # The balloons: the band swept, and what stands out in it listened to in turn.
        d.cli.run("screen on")
        check(d.cli.run("idle sonde") == "OK", "the balloons refused")
        rounds, phases, end = 0, set(), time.time() + 45
        while time.time() < end and rounds < 2:
            d.cli.run("screen on")
            v = d.cli.get("sdr sonde").split("|")[0].split(",")
            phases.add(int(v[0]))
            rounds = int(v[3])
            if int(v[5]):
                break                    # one is up there
            time.sleep(0.3)
        b = receiver_state(d)
        check(not b["err"] and b["load"] < 95, f"looking for balloons: {b}")
        check(0 in phases and (rounds >= 2 or len(phases) > 1), f"400-406 MHz wasn't gone round: {phases}, {rounds}")
        d.cli.run("idle home")
        time.sleep(1.5)
        check(receiver_state(d)["state"] == 0, "the radio isn't back after the balloons")
        # Air traffic: the chip's own modems, the three protocols in turns.
        d.cli.run("screen on")
        check(d.cli.run("idle air") == "OK", "air traffic refused")
        # What it listens to is the user's choice, kept: all in turn, else one of them.
        only = {"1": {"1"}, "2": {"0"}, "3": {"2"}, "4": set()}.get(d.cli.get("sdr air").split("|")[0].split(",")[6])
        turns, end = set(), time.time() + (14 if only is None else 5)
        while time.time() < end and (only is not None or len(turns) < 3):
            v = d.cli.get("sdr air").split("|")[0].split(",")
            check(v[4] == "0", f"the modem refused a setting: {v}")
            if receiver_state(d)["state"]:
                turns.add(v[0])
            time.sleep(0.3)
        check(turns == ({"0", "1", "2"} if only is None else only), f"FANET, ADS-L and ADS-B don't take turns: {turns}, chosen {only}")
        d.cli.run("idle home")
        time.sleep(1.5)
        check(receiver_state(d)["state"] == 0, "the radio isn't back after air traffic")
    finally:
        d.cli.run("idle home")
    check(d.cli.get("get radio") == radio, "the mesh's radio settings changed")
    time.sleep(3)
    r = d.dev.ask(bytes([CMD_GET_STATS, 1]), RESP_STATS)
    nf = struct.unpack_from("<h", r, 2)[0]
    check(-140 <= nf < -60, f"noise floor {nf} dBm: the radio isn't receiving")
    return f"sweep {sweep:.0f} ms, load {max(seen):.0f}%, noise floor {nf} dBm after"


@test("receiver-room")
def t_receiver_room(d, out):
    """The receiver after a long look at the map: its tiles in memory and no
    room for the samples beside them, so they go and every screen opens, each
    leaving as much as it found. With no memory at all the screen doesn't
    open: the Receiver stays, and says why."""
    need_hooks(d)
    if not d.knows("sdr"):
        raise Skip("no receiver in this build")
    screen = lambda: d.cli.get("ui").split("|")

    def psram():
        return int(d.cli.get("psram").split(",")[0])
    try:
        d.cli.run("screen on")
        d.cli.run("idle map")
        time.sleep(3)
        d.cli.run("idle receiver")
        time.sleep(1.5)
        largest = int(d.cli.get("hog psram 200").split(",")[1])
        check(largest <= 200 * 1024, f"{largest} bytes in one piece still")
        tiles = int(d.cli.get("map tiles"))
        if tiles >= 8:               # (none without a card)
            d.cli.run("idle fm")
            time.sleep(1)
            check(screen()[0] == "fm", f"the radio didn't open, with {tiles} tiles to give back")
            check(receiver_state(d)["state"] in (1, 3), "the radio didn't start")
        d.cli.run("idle receiver")
        time.sleep(1.5)
        d.cli.run("hog psram 200")
        for name in ("fm", "spectrum", "scan", "sonde"):
            d.cli.run("screen on")
            seq = screen()[4]
            d.cli.run("idle " + name)
            u = screen()
            check(u[0] == "receiver", f"{name} opened with no memory for it")
            check(u[4] != seq, f"{name}: nothing said why")
        d.cli.run("hog off")
        left = []
        for _ in range(3):
            for name in ("fm", "spectrum", "scan", "sonde", "air", "usbrx"):
                d.cli.run("screen on")
                d.cli.run("idle " + name)
                check(screen()[0] == name, f"{name} didn't open")
                time.sleep(0.5)
                d.cli.run("idle receiver")
            time.sleep(1.5)
            left.append((internal_ram(d)[0], psram()))
        check(left[0][0] - left[-1][0] < 2000 and left[0][1] - left[-1][1] < 20000, f"memory not given back: {left}")
    finally:
        d.cli.run("hog off")
        d.cli.run("idle home")
        time.sleep(4)                # the screen's buffers grow again
    return f"{tiles} map tiles given back; {left[-1][0] // 1024} KB of internal RAM after 18 more"


@test("wide")
def t_wide(d, out):
    """The 2.4 GHz band by the ESP32-S3's own radio (HAS_WIDE_RX), six times
    over: pictures of every band keep coming, nearly every capture works, WiFi
    and Bluetooth go off for it and come back, and no memory is lost. Receives only."""
    need_hooks(d)
    if not d.knows("wide"):
        raise Skip("no 2.4 GHz receiver in this build")

    def wide():
        return [int(x) for x in d.cli.get("wide").split("|")[0].split(",")]   # state, pictures, captures, missed, cut, ms, gain, band ...
    left, rate = [], []
    try:
        for i in range(6):
            d.cli.run("screen on")
            check(d.cli.run("idle wide") == "OK", "the screen refused")
            d.cli.run(f"wide band {i % 3}")
            end = time.time() + 8
            while time.time() < end and wide()[0] != 2:
                time.sleep(0.2)
            a = wide()
            check(a[0] == 2, f"not looking: {a}")
            time.sleep(2)
            b = wide()
            check(b[0] == 2 and b[7] == i % 3, f"stopped: {b}")
            rate.append((b[1] - a[1]) / 2)
            check(rate[-1] >= 8, f"{rate[-1]} pictures a second: {b}")
            check(b[3] - a[3] <= (b[2] - a[2]) * 0.1, f"captures missed: {a} then {b}")
            check(d.cli.run("idle home") == "OK", "home refused")
            time.sleep(1.5)
            check(wide()[0] == 0, "still looking")
            left.append(internal_ram(d)[0])
        check(left[1] - left[-1] < 1000, f"memory not given back: {left}")
    finally:
        d.cli.run("idle wide")
        d.cli.run("wide band 0")
        d.cli.run("idle home")
    return f"{min(rate):.0f} pictures a second and more; {left[-1] // 1024} KB of internal RAM after"


@test("drones")
def t_drones(d, out):
    """Drones' Remote ID (HAS_DRONE_RX) on the Air traffic screen, or the L2's
    Drones: Bluetooth's adverts and WiFi's frames keep coming over the
    channels, both let go once it's left, and no memory is lost in four
    rounds, each after the 2.4 GHz screen, which has Bluetooth off for itself.
    Receives only; no drone needed."""
    need_hooks(d)
    if not d.knows("drones"):
        raise Skip("no Remote ID in this build")

    def heard():
        return [int(x) for x in d.cli.get("drones").split(",")]   # read, adverts, frames, by BLE, by WiFi, lost, channel, scanning, WiFi
    left, seen, channels = [], [0, 0], set()
    try:
        for i in range(4):
            d.cli.run("screen on")
            if d.knows("wide"):
                check(d.cli.run("idle wide") == "OK", "the 2.4 GHz screen refused")
                time.sleep(1.5)
                d.cli.run("idle home")
                time.sleep(0.5)
            check(d.cli.run("idle air") == "OK", "the screen refused")
            end = time.time() + 8
            while time.time() < end and not (heard()[7] and heard()[8]):
                time.sleep(0.2)
            a = heard()
            check(a[7] == 1 and a[8] == 1, f"not listening: {a}")
            for _ in range(20):
                time.sleep(0.2)
                channels.add(heard()[6])
            b = heard()
            seen = [seen[0] + b[1] - a[1], seen[1] + b[2] - a[2]]
            check(d.cli.run("idle home") == "OK", "home refused")
            time.sleep(3)
            c = heard()
            check(c[6] == 0 and c[7] == 0 and c[8] == 0, f"still listening: {c}")
            left.append(internal_ram(d)[0])
        check(seen[0] > 0, "not one Bluetooth advert")
        check(len(channels - {0}) >= 4 and 6 in channels, f"WiFi stays on channels {channels}")
        check(left[1] - left[-1] < 1500, f"memory not given back: {left}")
    finally:
        d.cli.run("idle home")
    return f"{seen[0]} adverts and {seen[1]} WiFi frames in 16 s; {left[-1] // 1024} KB of internal RAM after"


@test("trackback")
def t_trackback(d, out):
    """A trail recorded on an L (400 m north, 200 m east), then Track back:
    "to start", walked back to "Back at the start"."""
    need_hooks(d)
    rec, pts = (int(x) for x in d.cli.get("trail").split(","))
    if rec or pts:
        raise Skip(f"a trail is on the device ({pts} points): not wiping it")
    with Walk(d, out, "trackback") as w:
        try:
            w.put(0, 0); time.sleep(1.2)
            d.cli.put("trail on")
            w.path([(0, 0), (400, 0), (400, 200)], step=30)
            time.sleep(1.5)
            n = int(d.cli.get("trail").split(",")[1])
            check(n >= 2, f"the trail has {n} points")
            w.left_over()
            r = d.cli.run("trackback")
            check(r == "OK", f"trackback: {r}")
            g = w.at(400, 200, 2.2)
            check(g["state"] == ON and g["label"].endswith("to start"), f"Track back at the far end: {g}")
            check(abs(g["left"] - 600) < 60, f"{g['left']} m to the start, not 600")
            w.path([(400, 200), (400, 0), (0, 0)])
            g = w.at(0, 0, 2.2)
            check(g["state"] == FINISHED, f"at the start: state {g['state']} ({g['label']})")
            w.check_alerts("Back at the start")
        finally:
            d.cli.run("trail off")
            d.cli.run("trail clear")
    return f"{n} trail points, back at the start"


@test("trail-read")
def t_trail_read(d, out):
    """A trail read out (CMD_TRAIL, what the configurator and tools/solo use) while it's recorded and
    once saved: the points the device has, the same in both. The trails saved before stay."""
    need_hooks(d)
    need_gps(d)
    info = trail_info(d.dev)
    if not info or not d.knows("trail"):
        raise Skip("no trails to read here")
    if d.cli.get("trail") != "0,0":
        raise Skip("a trail is on the device: not wiping it")
    heads = lambda: [trail_head(d.dev, i) for i in range(1, info["slots"] + 1)]
    before = [h and (h["count"], h["from"], h["to"]) for h in heads()]
    if not info["slots"] or all(before):
        raise Skip("no empty place to save a trail in")
    saved = False
    try:
        d.cli.put("trail on")
        for i in range(25):
            lat, lon = offset(LAT0, LON0, 40 * i, 60 * (i % 2))
            d.cli.put(f"fakegps {lat:.6f},{lon:.6f},{900 + i}")
            time.sleep(1.2)
        live, h = trail_read(d.dev, 0)
        check(h["recording"] and len(live) >= 20, f"{len(live)} points read of the trail being recorded: {h}")
        d.cli.put("trail off")
        live, h = trail_read(d.dev, 0)
        n = int(d.cli.get("trail").split(",")[1])
        check(len(live) == n == h["count"], f"{len(live)} points read, {n} on the device")
        for i in (0, n // 2, n - 1):
            lat, lon, _ = d.cli.get(f"trail at {i}").split(",")
            check((round(float(lat) * 1e6), round(float(lon) * 1e6)) == tuple(live[i][:2]), f"point {i}: {live[i]}, {lat},{lon} on the device")
        saved = d.cli.get("trail save") == "0"
        check(saved, "not saved")
        kept, _ = trail_read(d.dev, 1)
        check(kept == live, f"the saved one differs: {len(kept)} points of {n}")
    finally:
        d.cli.run("trail off")
        d.cli.run("trail clear")
        d.cli.run("fakegps off")
        if saved:
            d.cli.put("trail drop")
    after = [h and (h["count"], h["from"], h["to"]) for h in heads()]
    check(after == before, f"the saved trails were {before}, are {after}")
    return f"{n} points, live and saved"


@test("trail-restart", needs_reboot=True)
def t_trail_restart(d, out):
    """(L2) The live trail's copy on the card: a trail there and recording after
    a restart; more of it recorded, then a hang: after the watchdog's restart
    all but the last minute's is there (the copy is written once a minute);
    cleared, then a hang at once: it stays away."""
    need_hooks(d)
    if not d.knows("boot") or not d.knows("crash"):
        raise Skip("no trail copy on a card here")
    need_card(d)
    rec, pts = (int(x) for x in d.cli.get("trail").split(","))
    if rec or pts:
        raise Skip(f"a trail is on the device ({pts} points): not wiping it")
    trail = lambda: [int(x) for x in d.cli.get("trail").split(",")]
    try:
        with Walk(d, out, "trail-restart") as w:
            w.put(0, 0); time.sleep(1.2)
            d.cli.put("trail on")
            w.path([(0, 0), (300, 0)], step=30)
            time.sleep(1.5)
            n0 = trail()[1]
            check(n0 >= 2, f"the trail has {n0} points")
        d.reboot()
        rec, n1 = trail()
        check(rec == 1 and n1 >= n0, f"after the restart: recording {rec}, {n1} points of {n0}")
        with Walk(d, out, "trail-restart-2") as w:
            w.path([(300, 0), (600, 0)], step=30)
            time.sleep(1.5)
            n2 = trail()[1]
            check(n2 > n1, f"nothing recorded after the restart ({n1} -> {n2} points)")
            time.sleep(62)   # past the next copy
        d.hang()
        rec, n3 = trail()
        check(rec == 1 and n3 >= n2, f"after the hang: recording {rec}, {n3} points of {n2}")
        d.cli.put("trail clear")   # reset: its copy goes at once, not with the next minute's
        time.sleep(2)
        d.hang()
        check(trail() == [0, 0], f"a cleared trail came back after a hang: {trail()}")
    finally:
        d.cli.run("fakegps off")
        d.cli.run("trail off")
        d.cli.run("trail clear")
    return f"{n0} points, {n1} after a restart; {n2}, {n3} after a hang"


@test("guide-switch")
def t_guide_switch(d, out):
    """Track back started while a route is followed takes its place, and a
    route followed during Track back takes Track back's: one guide at a time."""
    need_hooks(d)
    rec, pts = (int(x) for x in d.cli.get("trail").split(","))
    if rec or pts:
        raise Skip(f"a trail is on the device ({pts} points): not wiping it")
    with Walk(d, out, "guide-switch", STRAIGHT) as w:
        trail_slot = route.dev_info(d.dev)["slots"]   # PlannedRoute::TRAIL_SLOT = ROUTE_SLOTS
        try:
            w.put(0, 0); time.sleep(1.2)
            d.cli.put("trail on")
            w.follow()
            g = w.path([(0, 0), (300, 0)], step=30)
            check(g["state"] == ON and g["slot"] == w.slot, f"following the route: {g}")
            time.sleep(1.5)
            r = d.cli.run("trackback")
            check(r == "OK", f"trackback during the route: {r}")
            g = w.at(300, 0, 2.2)
            check(g["slot"] == trail_slot and g["label"].endswith("to start"),
                  f"Track back didn't take the route's place: {g}")
            check(abs(g["left"] - 300) < 50, f"{g['left']} m to the start, not 300")
            w.follow()
            g = w.at(300, 0, 2.2)
            check(g["slot"] == w.slot and g["state"] == ON and not g["label"].endswith("to start"),
                  f"the route didn't take Track back's place: {g}")
            check(abs(g["left"] - 500) < 50, f"back on the route {g['left']} m left, not 500")
        finally:
            d.cli.run("trail off")
            d.cli.run("trail clear")
    return "route -> Track back -> route"


def need_card(d):
    """A color board without its card: nothing kept there to test. (Others have no "layers".)"""
    if d.cli.run("layers").startswith("> 0,"):
        raise Skip("no card in the device")


def cov_state(d):
    on, auto, rows, pend, fix, home, newest = d.cli.get("cov").split(",", 6)
    return {"on": on == "1", "auto": auto == "1", "rows": int(rows), "pending": int(pend),
            "fix": fix == "1", "home": home == "1", "newest": newest}


COV_KEYS = ("coverage.home", "coverage.home.radius", "coverage.upload", "coverage")


def cov_kept(d):
    return {k: d.cli.get(f"get {k}") for k in COV_KEYS}


def cov_put_back(d, kept):
    """Through the settings, which are saved: the "cov" hooks change RAM only, and
    any other save meanwhile (a fake fix's) has put the test's values on the flash."""
    for k in COV_KEYS:
        d.cli.run(f"set {k} {kept[k]}")
    d.cli.run("cov " + kept["coverage"])   # recording started, or stopped, now
    now = cov_kept(d)
    check(now == kept, f"the coverage settings weren't put back: {now}, not {kept}")


@test("coverage")
def t_coverage(d, out):
    """MatterMap recording (opt-in): with a fake fix, turned on, a "nothing
    heard" row; turned off, the file finished and waiting. The test's file is
    deleted after, auto upload held off meanwhile: nothing is sent."""
    need_hooks(d)
    need_card(d)
    r = d.cli.run("cov")
    if not r.startswith("> "):
        raise Skip(f"no coverage recording here ({r})")
    st = cov_state(d)
    if st["on"]:
        raise Skip("recording is on: not touching the user's file")
    made, auto = None, st["auto"]
    try:
        d.cli.put("cov auto off")
        d.cli.put(f"fakegps {LAT0},{LON0}")
        time.sleep(2.5)
        st = cov_state(d)
        if st["home"]:
            raise Skip("the test position is in the home zone")
        before = st["pending"]
        d.cli.put("cov on")
        for _ in range(20):
            time.sleep(1)
            st = cov_state(d)
            if st["rows"] >= 1:
                break
        check(st["fix"], f"the fake fix not taken for recording: {st}")
        check(st["rows"] >= 1, f"no row written in 20 s: {st} (an SD card in?)")
        row = d.cli.get("cov last")
        # t,lat,lon,acc,age,src,kind,snr,rssi,hop,hb,len,rt: a "nothing heard" row, or a packet's
        check(re.match(r"^\d{10},-?\d+\.\d{5},-?\d+\.\d{5},\d*,\d+,R,(N,,,,,,|P,-?\d+\.\d,-?\d+,[0-9a-f]*,[1-3]?,\d+,[FD])$", row),
              f"a row not in MatterMap's format: {row!r}")
        la, lo = (float(x) for x in row.split(",")[1:3])
        check(abs(la - LAT0) < 1e-4 and abs(lo - LON0) < 1e-4, f"the row's position {la},{lo} isn't the fix")
        d.cli.put("cov off")
        time.sleep(1)
        st = cov_state(d)
        check(st["pending"] == before + 1, f"no finished file waiting: {st}")
        made = st["newest"]
        check(re.match(r"^\d{8}-\d{6}\.csv$", made), f"file name {made!r}")
    finally:
        d.cli.run("cov off")
        if made:
            d.cli.run(f"cov rm {made}")
        d.cli.run("fakegps off")
        d.cli.run("cov auto " + ("on" if auto else "off"))
    return f"a row recorded, {made} finished, deleted"


@test("coverage-home")
def t_coverage_home(d, out):
    """The home zone set after recording: a finished file keeps only its rows
    away from it, the file being written loses its rows in it and, being in
    the zone now, is finished; then "cov clear" deletes every file. A test build's files only
    (coverage-test/: the user's recordings are elsewhere); recording, home
    and auto upload put back."""
    need_hooks(d)
    need_card(d)
    r = d.cli.run("cov")
    if not r.startswith("> "):
        raise Skip(f"no coverage recording here ({r})")
    kept = cov_kept(d)
    d.cli.put("cov off")
    a = (int(LAT0 * 1e6), int(LON0 * 1e6))
    b = (int((LAT0 + 0.02) * 1e6), a[1])   # ~2.2 km north
    def fix(p):
        d.cli.put(f"fakegps {p[0] / 1e6:.6f},{p[1] / 1e6:.6f}")
        time.sleep(2.5)
    def rows_at_least(k, secs):
        for _ in range(secs):
            time.sleep(1)
            if cov_state(d)["rows"] >= k:
                return True
        return False
    try:
        d.cli.put("cov auto off")
        d.cli.get("cov home 0,0 0")   # no zone while recording
        fix(a)
        d.cli.put("cov on")
        check(rows_at_least(1, 20), f"no row at A in 20 s: {cov_state(d)}")
        f1 = d.cli.get("cov file")
        fix(b)
        def at_b():   # a row at B (a "nothing heard" one every 30 s; packets heard add rows at A too)
            for _ in range(40):
                time.sleep(1)
                row = d.cli.get("cov last").split(",")
                if len(row) > 2 and abs(float(row[1]) - b[0] / 1e6) < 1e-4:
                    return True
            return False
        check(at_b(), f"no row at B: {cov_state(d)}")
        d.cli.put("cov off")
        time.sleep(1.5)
        fix(a)
        d.cli.put("cov on")
        check(rows_at_least(1, 20), f"no row at A in the second file: {cov_state(d)}")
        f2 = d.cli.get("cov file")
        check(f2 and f2 != f1, f"the second file {f2!r} is the first {f1!r}")
        n1 = int(d.cli.get(f"cov count {f1}.csv").split(",")[0])
        check(n1 >= 2, f"{f1} has {n1} rows, not A's and B's")
        gone = d.cli.get(f"cov home {a[0]},{a[1]} 1")   # 250 m round A
        check(gone.isdigit() and int(gone) >= 2, f"rows taken out: {gone}, not A's in both files")
        r1, h1 = (int(x) for x in d.cli.get(f"cov count {f1}.csv").split(","))
        check(r1 >= 1 and h1 == 0 and r1 + int(gone) >= n1 + 1, f"{f1} after: {r1},{h1} (rows, in the zone): B's rows only")
        c2 = d.cli.get(f"cov count {f2}.csv")
        check(c2 in ("0,0", "-1,-1"), f"the file being written after: {c2}, not 0,0 (its rows out)")
        # Now in the home zone: the file being written is finished -- with no
        # rows left, deleted -- and nothing more is recorded here.
        time.sleep(1.5)
        check(d.cli.get("cov file") == "", "a file still being written in the home zone")
        check(d.cli.get(f"cov count {f2}.csv") == "-1,-1", f"{f2}, empty, not deleted when finished")
        check(cov_state(d)["home"], "the fix at A isn't in the home zone")
        d.cli.put("cov clear")
        st = cov_state(d)
        check(st["pending"] == 0 and d.cli.get(f"cov count {f1}.csv") == "-1,-1", f"files left after clear: {st}")
    finally:
        d.cli.run("cov off")
        d.cli.run("cov clear")
        d.cli.run("fakegps off")
        cov_put_back(d, kept)
    return "home rows out of a finished file and the one being written (finished at home), then all cleared"


# One button: the gestures timed by the host, through the firmware's own OneButton.

def btn(d, held, gap=0.45):
    d.cli.put("btn down")
    time.sleep(held)
    d.cli.put("btn up")
    time.sleep(gap)


def click(d):
    btn(d, 0.08)


def double(d):
    btn(d, 0.08, 0.12)
    btn(d, 0.08)


@test("one-button")
def t_one_button(d, out):
    """Click (next), double click (back), hold (OK), on a one-button board."""
    need_hooks(d)
    r = d.cli.run("btn up")
    if r != "OK":
        raise Skip("not a one-button board")
    go_home(d)
    p0 = ui_state(d)["screen"]
    p1 = next_page(d, lambda: click(d))   # a page with rows (Favourites, Tools) walks them first
    check(p1.startswith("home/") and p1 != p0, f"clicks on Home: {p0} -> {p1}")
    double(d)
    check(ui_state(d)["screen"] == p0, f"a double click: not back on {p0} ({ui_state(d)['screen']})")
    if not home_to(d, "tools", press=lambda: click(d)):
        raise Skip("no Tools page on Home")
    btn(d, 0.8)   # LONG: OK
    now = ui_state(d)["screen"]
    check(now == "tools", f"a hold on Home's Tools: {now}")
    shot(d, out, "one-button-tools.png")
    click(d)
    double(d)
    check(ui_state(d)["screen"].startswith("home"), f"a double click out of Tools: {ui_state(d)['screen']}")
    return f"{p0} -> {p1} -> back; Tools opened and left"


# ── Two devices (--pair) ─────────────────────────────────────────────────────

CMD_APP_START, RESP_SELF_INFO = 1, 5
CMD_SEND_TXT_MSG, RESP_SENT = 2, 6
CMD_EXPORT_CONTACT, RESP_EXPORT_CONTACT, CMD_IMPORT_CONTACT = 17, 11, 18
CMD_REMOVE_CONTACT, CMD_GET_CONTACT_BY_KEY, RESP_CONTACT = 15, 30, 3
PUSH_SEND_CONFIRMED = 0x82


def pubkey(d):
    f = d.dev.ask(bytes([CMD_APP_START]) + bytes(7) + b"hwtest", RESP_SELF_INFO)
    return f[4:36]


def knows_contact(d, key):
    try:
        d.dev.ask(bytes([CMD_GET_CONTACT_BY_KEY]) + key, RESP_CONTACT)
        return True
    except DeviceError:
        return False


def send_dm(a, b_key, text):
    """A sends a direct message; (the ACK code to wait for, est. timeout ms)."""
    ts = int(time.time())
    f = a.dev.ask(bytes([CMD_SEND_TXT_MSG, 0, 0]) + struct.pack("<I", ts) + b_key[:6] + text.encode(), RESP_SENT)
    ack = f[2:6]
    timeout = struct.unpack_from("<I", f, 6)[0] if len(f) >= 10 else 15000
    return ack, timeout


def wait_ack(a, ack, timeout_s):
    end = time.time() + timeout_s
    while time.time() < end:
        f = a.dev.read_frame(end - time.time())
        if f and f[0] == PUSH_SEND_CONFIRMED and f[1:5] == ack:
            return struct.unpack_from("<I", f, 5)[0]
    return None


def wait_dm(b, text, timeout_s):
    end = time.time() + timeout_s
    while time.time() < end:
        r = b.cli.get("lastdm")
        if r != "none":
            direction, _, _, got = r.split(",", 3)
            if direction == "in" and got == text:
                return True
        time.sleep(0.5)
    return False


def pair_dm(a, b, out):
    """A's message to B over the air: B has it, A gets the ACK."""
    for x in (a, b):
        if not x.hooks:
            raise Skip(f"{x.board} isn't a test build")
    ra, rb = a.cli.get("get radio"), b.cli.get("get radio")
    if ra != rb:
        raise Skip(f"different radio settings: {ra} / {rb}")
    ka, kb = pubkey(a), pubkey(b)
    added = []
    try:
        for x, y, ky in ((a, b, kb), (b, a, ka)):   # each other's contact, as a QR would give it
            if not knows_contact(x, ky):
                adv = y.dev.ask(bytes([CMD_EXPORT_CONTACT]), RESP_EXPORT_CONTACT)[1:]
                x.dev.ask(bytes([CMD_IMPORT_CONTACT]) + adv, 0)
                added.append((x, ky))
        notes = []
        for x, y, ky, tag in ((a, b, kb, "A->B"), (b, a, ka, "B->A")):
            text = f"hwtest {tag} {int(time.time()) % 100000}"
            ack, est = send_dm(x, ky, text)
            got = wait_dm(y, text, max(20, est / 1000 * 3))
            check(got, f"{tag}: {y.board} never got {text!r}")
            trip = wait_ack(x, ack, max(20, est / 1000 * 3))
            check(trip is not None, f"{tag}: no ACK on {x.board}")
            notes.append(f"{tag} delivered, ACK in {trip} ms")
        return "; ".join(notes)
    finally:
        for x, key in added:
            try:
                x.dev.ask(bytes([CMD_REMOVE_CONTACT]) + key, 0)
            except DeviceError:
                pass


# ── Companion protocol: frames the phone app sends ──────────────────────────
# One test per group of commands; each reads what is there, changes it, reads
# it back, and puts the old value back (a key by its own bytes, not by a CLI
# round trip, where the stored value is a float).

CMD_GET_CONTACTS, CMD_ADD_UPDATE_CONTACT = 4, 9
CMD_GET_BATT_AND_STORAGE, CMD_SET_TUNING_PARAMS = 20, 21
CMD_GET_CHANNEL, CMD_SET_CHANNEL = 31, 32
CMD_GET_TUNING_PARAMS, CMD_GET_STATS = 43, 56
CMD_SET_OTHER_PARAMS, CMD_SET_PATH_HASH_MODE = 38, 61
CMD_SET_AUTOADD_CONFIG, CMD_GET_AUTOADD_CONFIG = 58, 59
RESP_OK, RESP_ERR_CODE = 0, 1
RESP_CONTACTS_START, RESP_END_OF_CONTACTS = 2, 4
RESP_BATT_AND_STORAGE, RESP_CHANNEL_INFO = 12, 18
RESP_TUNING_PARAMS, RESP_STATS, RESP_AUTOADD_CONFIG = 23, 24, 25
ERR_NOT_FOUND, ERR_ILLEGAL_ARG = 2, 6


def ask_err(d, payload):
    """The error code a request is answered with (it must be an error frame)."""
    d.dev.send(payload)
    end = time.time() + d.dev.timeout
    while time.time() < end:
        f = d.dev.read_frame(end - time.time())
        if f is None:
            break
        if f[0] == RESP_ERR_CODE and len(f) <= 2:
            return f[1] if len(f) > 1 else 0
        if f[0] == RESP_OK:
            raise Fail(f"{payload[:2].hex()}: answered OK, an error was expected")
    raise Fail(f"{payload[:2].hex()}: no answer")


def app_start(d):
    """CMD_APP_START parsed: a dict of what the device says about itself."""
    f = d.dev.ask(bytes([CMD_APP_START]) + bytes(7) + b"hwtest", RESP_SELF_INFO)
    check(len(f) >= 58, f"self info is {len(f)} bytes")
    return {"type": f[1], "tx": f[2], "max_tx": f[3], "key": f[4:36],
            "lat": struct.unpack_from("<i", f, 36)[0], "lon": struct.unpack_from("<i", f, 40)[0],
            "multi_acks": f[44], "advert_loc": f[45], "telemetry": f[46], "manual_add": f[47],
            "freq_khz": struct.unpack_from("<I", f, 48)[0], "bw_hz": struct.unpack_from("<I", f, 52)[0],
            "sf": f[56], "cr": f[57], "name": f[58:].decode(errors="replace")}


@test("app-start")
def t_app_start(d, out):
    """CMD_APP_START: the self-info frame against the CLI's own answers."""
    a = app_start(d)
    check(any(a["key"]), "the public key is all zeros")
    check(a["tx"] <= a["max_tx"] and a["max_tx"] > 0, f"tx {a['tx']} dBm of {a['max_tx']}")
    fr, bw, sf, cr = d.cli.get("get radio").split(",")
    check(abs(a["freq_khz"] - float(fr) * 1000) < 2, f"freq {a['freq_khz']} kHz, the CLI says {fr} MHz")
    check(abs(a["bw_hz"] - float(bw) * 1000) < 2, f"bandwidth {a['bw_hz']} Hz, the CLI says {bw} kHz")
    check(a["sf"] == int(sf) and a["cr"] == int(cr), f"sf/cr {a['sf']}/{a['cr']}, the CLI says {sf}/{cr}")
    name = d.cli.get("get name")
    check(a["name"] == name, f"name {a['name']!r}, the CLI says {name!r}")
    again = app_start(d)   # a second start gives the same answer (the contacts iterator is reset, nothing else)
    check(again["key"] == a["key"] and again["name"] == a["name"], "a second APP_START answered differently")
    return f"{a['name']}, {a['tx']} dBm, key {a['key'][:4].hex()}"


def contact_frame(key, name, ctype=1, flags=0, lat=0, lon=0, adv=0):
    """The optional lastmod is left out, so the device stamps its own clock."""
    return (bytes([CMD_ADD_UPDATE_CONTACT]) + key + bytes([ctype, flags, 0xFF]) + bytes(64)
            + name.encode().ljust(32, b"\0") + struct.pack("<Iii", adv, lat, lon))


def parse_contact(f):
    return {"key": f[1:33], "type": f[33], "flags": f[34], "path_len": f[35],
            "name": f[100:132].split(b"\0")[0].decode(errors="replace"),
            "adv": struct.unpack_from("<I", f, 132)[0],
            "lat": struct.unpack_from("<i", f, 136)[0], "lon": struct.unpack_from("<i", f, 140)[0],
            "lastmod": struct.unpack_from("<I", f, 144)[0]}


def list_contacts(d, since=None):
    """CMD_GET_CONTACTS: (the count the start frame announces, the contacts sent)."""
    d.dev.send(bytes([CMD_GET_CONTACTS]) + (struct.pack("<I", since) if since is not None else b""))
    got, count = [], None
    end = time.time() + 20
    while time.time() < end:
        f = d.dev.read_frame(end - time.time())
        if f is None:
            break
        if f[0] == RESP_CONTACTS_START:
            count = struct.unpack_from("<I", f, 1)[0]
        elif f[0] == RESP_CONTACT and count is not None:
            got.append(parse_contact(f))
        elif f[0] == RESP_END_OF_CONTACTS:
            check(count is not None, "the end of the contacts came without a start")
            return count, got
    raise Fail("the contact list never ended")


@test("clock-ahead", needs_reboot=True)
def t_clock_ahead(d, out):
    """A contact the app sends dated 2069 doesn't take the clock there at the
    next start (it did, and the app was then refused when it set the time)."""
    key, far = os.urandom(32), 3142132096
    d.dev.ask(contact_frame(key, "hwtest clock") + struct.pack("<I", far), RESP_OK)
    try:
        d.reboot()
        t = device_time(d)
        check(t < time.time() + 3600, f"the clock at {t} after a restart")
        f = parse_contact(d.dev.ask(bytes([CMD_GET_CONTACT_BY_KEY]) + key, RESP_CONTACT))
        check(f["lastmod"] < time.time() + 3600, f"the contact still dated {f['lastmod']}")
        check(app_set_time(d, int(time.time())), "the app couldn't set the clock")
        check(not app_set_time(d, far), "2069 was taken from the app")
    finally:
        d.dev.ask(bytes([CMD_REMOVE_CONTACT]) + key, RESP_OK)
    return "a contact dated 2069 left it alone over a restart"


@test("contacts")
def t_contacts(d, out):
    """A contact added, read, updated, listed (all and since) and removed over the companion protocol."""
    key = bytes([0xC0, 0x7E]) + bytes((i * 7 + 3) & 0xFF for i in range(30))
    check(not knows_contact(d, key), "the test contact is already there")
    n0, _ = list_contacts(d)
    added = False
    try:
        d.dev.ask(contact_frame(key, "hwtest one", lat=50123456, lon=19654321, adv=1700000000), RESP_OK)
        added = True
        f = parse_contact(d.dev.ask(bytes([CMD_GET_CONTACT_BY_KEY]) + key, RESP_CONTACT))
        check(f["name"] == "hwtest one" and f["type"] == 1 and f["path_len"] == 0xFF, f"read back {f}")
        check(f["lat"] == 50123456 and f["lon"] == 19654321 and f["adv"] == 1700000000, f"position/advert: {f}")
        check(f["lastmod"] > 1000000000, f"lastmod {f['lastmod']}: not the device's clock")
        # an update of the same key: the name and the position change, the entry is still one
        d.dev.ask(contact_frame(key, "hwtest two", flags=1, lat=-1000, lon=2000, adv=1700000001), RESP_OK)
        f = parse_contact(d.dev.ask(bytes([CMD_GET_CONTACT_BY_KEY]) + key, RESP_CONTACT))
        check(f["name"] == "hwtest two" and f["flags"] & 1 and f["lat"] == -1000 and f["lon"] == 2000,
              f"after the update {f}")
        n1, every = list_contacts(d)
        check(n1 == n0 + 1, f"{n0} contacts before, {n1} announced with the new one")
        check(len(every) == n1, f"{n1} announced, {len(every)} sent")
        check(sum(c["key"] == key for c in every) == 1, "the new contact isn't in the list exactly once")
        _, since = list_contacts(d, since=f["lastmod"] - 1)
        check(any(c["key"] == key for c in since), "the list since its own lastmod doesn't have it")
        _, later = list_contacts(d, since=f["lastmod"] + 86400)
        check(not later, f"{len(later)} contacts modified since tomorrow")
        _, every = list_contacts(d, since=0xFFFFFFF0)
        check(len(every) == n1, f"since a time that can't be: {len(every)} contacts of {n1}, not all of them")
    finally:
        if added:
            d.dev.ask(bytes([CMD_REMOVE_CONTACT]) + key, RESP_OK)
    check(not knows_contact(d, key), "the contact is still there after the removal")
    check(ask_err(d, bytes([CMD_REMOVE_CONTACT]) + key) == ERR_NOT_FOUND, "a second removal wasn't 'not found'")
    # The frame without its optional lat/lon (an older app): the new contact has
    # no position, not whatever the device's stack held.
    short_key = bytes([0xC0, 0x7F]) + key[2:]
    check(not knows_contact(d, short_key), "the short-frame test contact is already there")
    try:
        d.dev.ask(contact_frame(short_key, "hwtest short")[:-8], RESP_OK)
        f = parse_contact(d.dev.ask(bytes([CMD_GET_CONTACT_BY_KEY]) + short_key, RESP_CONTACT))
        check(f["lat"] == 0 and f["lon"] == 0, f"no position sent, read back {f['lat']}, {f['lon']}")
    finally:
        if knows_contact(d, short_key):
            d.dev.ask(bytes([CMD_REMOVE_CONTACT]) + short_key, RESP_OK)
    n2, _ = list_contacts(d)
    check(n2 == n0, f"{n0} contacts at the start, {n2} at the end")
    return f"{n0} contacts, one added, updated and removed; one without a position"


def hist_view(d):
    """histview: the open channel's list (MessagesScreen::testView)."""
    f = [int(x) for x in d.cli.get("histview").split(",")]
    return dict(zip(("open", "sel", "scroll", "count", "base", "total", "older", "ring"), f))


def free_channel(d):
    """A slot with no channel, and what it holds (its name and secret, to put back)."""
    for i in range(64):
        try:
            f = d.dev.ask(bytes([CMD_GET_CHANNEL, i]), RESP_CHANNEL_INFO)   # past any push that comes first
        except DeviceError as e:
            if e.code is None:
                raise
            break
        if not f[2:34].split(b"\0")[0]:
            return i, f[2:50]
    raise Skip("no free channel slot")


def drop_channel(d, slot, was):
    """The test channel away, with its messages: the history kept on flash or the card would hold them."""
    try:
        d.cli.put(f"histforget {slot}")
    finally:
        d.dev.ask(bytes([CMD_SET_CHANNEL, slot]) + was[:32] + was[32:48], RESP_OK)


@test("history-scroll")
def t_history_scroll(d, out):
    """A long channel history is one list (Keep messages on): up from the newest past the ring into
    the flash log one message at a time, the place in the whole conversation for the scrollbar, round
    to the newest past the oldest, and down again. In a test channel (a free slot, put back after,
    its messages deleted). Keep messages off: on for the test, then off."""
    need_hooks(d)
    if not d.knows("histview") or not has_keys(d) or not d.cli.run("get messages.keep").startswith("> "):
        raise Skip("no histview / keys (a board without the flash log)")
    keep = d.cli.get("get messages.keep")
    slot, was = free_channel(d)
    total = 75
    secret = bytes(range(0x40, 0x50))
    try:
        if keep.lower() == "off":
            d.cli.put("set messages.keep 500")   # put back after: off again deletes the log at the next start
        d.dev.ask(bytes([CMD_SET_CHANNEL, slot]) + b"#hwtest".ljust(32, b"\0") + secret, RESP_OK)
        d.cli.put(f"histforget {slot}")   # what a run cut short left in the log
        for i in range(0, total, 12):
            d.cli.put(f"histfill {slot} {i} {min(12, total - i)}")
            time.sleep(0.6)   # the loop writes the burst before the ring lets any go
        time.sleep(1.5)
        d.cli.put(f"chat {slot}")
        time.sleep(0.5)
        v = hist_view(d)
        check(v["open"] == 1, f"not opened: {v}")
        check(v["total"] == total, f"the conversation is {v['total']}, not {total}: {v}")
        ring = v["count"]
        check(0 < ring < total, f"the ring holds {ring}")
        # Up to the oldest, one message a press, the place counted in all of them.
        d.cli.put("key down")   # from "New" / wherever it opened: to the newest first
        for _ in range(total + 2):
            v = hist_view(d)
            if v["base"] + v["sel"] <= 0:
                break
            d.cli.put("key down")
            time.sleep(0.05)
        v = hist_view(d)
        if v["sel"] == -1:
            d.cli.put("key up")
            time.sleep(0.05)
            v = hist_view(d)
        check(v["base"] + v["sel"] == 0, f"not on the newest: {v}")
        pages = turns = 0
        for g in range(1, total):
            d.cli.put("key up")
            time.sleep(0.05)
            w = hist_view(d)
            check(w["base"] + w["sel"] == g, f"press {g}: at {w['base'] + w['sel']} ({w}, before {v})")
            check(w["total"] == total, f"press {g}: the conversation's {w['total']}")
            check(w["scroll"] <= w["sel"] < w["scroll"] + 8, f"press {g}: the selection off screen ({w})")
            pages += w["older"] and not v["older"]
            turns += w["base"] != v["base"]
            if g in (ring, ring + 1) or (turns == 1 and w["base"] != v["base"]):
                shot(d, out, f"history-{g}.png")
            v = w
        check(v["older"] == 1 and v["ring"] == 0, f"at the oldest the list isn't a page past the ring: {v}")
        shot(d, out, "history-oldest.png")
        d.cli.put("key up")   # past the oldest: round to the newest
        time.sleep(0.2)
        w = hist_view(d)
        check(w["base"] == 0 and w["ring"] == 1, f"past the oldest not round to the newest: {w}")
        # Down from the oldest again: up to it, then down one at a time.
        for _ in range(total):
            x = hist_view(d)
            if x["base"] + x["sel"] >= total - 1:
                break
            d.cli.put("key up")
            time.sleep(0.03)
        v = hist_view(d)
        check(v["base"] + v["sel"] == total - 1, f"not back at the oldest: {v}")
        for g in range(total - 2, -1, -1):
            d.cli.put("key down")
            time.sleep(0.05)
            w = hist_view(d)
            check(w["base"] + w["sel"] == g, f"down to {g}: at {w['base'] + w['sel']} ({w})")
            check(w["scroll"] <= w["sel"] < w["scroll"] + 8, f"down to {g}: the selection off screen ({w})")
        check(w["ring"] == 1, f"at the newest the ring isn't in the list: {w}")
        return f"{total} messages, ring {ring}, page turns {turns} each way, one message a press"
    finally:
        d.cli.put("key cancel")
        drop_channel(d, slot, was)
        if keep.lower() == "off":
            d.cli.put("set messages.keep Off")


def thread_view(d):
    """thread: the L2's open conversation (ui-lvgl/ThreadView.h): its window of bubbles over the
    conversation, the scroll, its own bar, and the texts at the window's ends and the view's top."""
    r = d.cli.get("thread")
    check(r.count("|") == 3, f"thread: {r!r}")
    head, oldest, top, newest = r.split("|")
    f = [int(x) for x in head.split(",")]
    v = dict(zip(("skip", "built", "total", "top", "bottom", "bar", "bar_y", "bar_h"), f))
    num = lambda t: int(t.rsplit("f", 1)[1]) if t.startswith("Bot: f") else -1
    v.update(oldest=num(oldest), at=num(top), newest=num(newest))
    return v


@test("thread-scroll")
def t_thread_scroll(d, out):
    """The L2's long conversation is one list: swiped up from the newest to the oldest and down again,
    the message at the view's top only ever moves one way while the window of 50 bubbles moves under
    it, the bar goes by the whole conversation; messages coming in while reading far up don't move the
    view. In a test channel (a free slot with a fresh secret, so the card's copy starts empty; put back
    after)."""
    need_hooks(d)
    if not d.knows("thread") or not d.knows("chat 0"):
        raise Skip("no thread / chat hooks (not the L2)")
    d.cli.run("screen on")
    if d.cli.get("ui").split("|")[2] == "1" and d.knows("keys 0 10"):   # a locked X2 doesn't scroll
        d.cli.run("keys 16 1400")
        time.sleep(1.8)
        check(d.cli.get("ui").split("|")[2] == "0", "still locked")
    slot, was = free_channel(d)
    total = 120
    try:
        d.dev.ask(bytes([CMD_SET_CHANNEL, slot]) + b"#hwtest".ljust(32, b"\0") + os.urandom(16), RESP_OK)
        for i in range(0, total, 12):
            d.cli.put(f"histfill {slot} {i} {min(12, total - i)}")
            time.sleep(0.3)
        time.sleep(1)
        d.cli.put(f"chat {slot}")
        time.sleep(1.5)
        v = thread_view(d)
        check(v["total"] == total and v["built"] == 50, f"opened: {v}")
        # Down to the newest first (it may open on "New").
        for _ in range(40):
            if v["skip"] == 0 and v["bottom"] <= 0:
                break
            d.cli.put("swipe 160 180 160 60 250")
            time.sleep(1.2)
            v = thread_view(d)
        check(v["skip"] == 0 and v["newest"] == total - 1, f"not down at the newest: {v}")
        shot(d, out, "thread-newest.png")

        def swipe_to(sx, way):
            seen, moves = [], 0
            w = thread_view(d)
            for _ in range(80):   # to the end: the oldest at the top, or the newest at the bottom
                if (w["at"] == 0 and w["top"] <= 0) if way < 0 else (w["skip"] == 0 and w["bottom"] <= 0):
                    break
                d.cli.put(sx)
                time.sleep(1.2)
                x = thread_view(d)
                check(x["built"] == 50, f"{x['built']} bubbles built: {x}")
                check((x["at"] - w["at"]) * way >= 0, f"the view jumped back: {w['at']} then {x['at']} ({w} -> {x})")
                check((x["bar_y"] - w["bar_y"]) * way >= 0, f"the bar went back: {w['bar_y']} then {x['bar_y']}")
                moves += x["skip"] != w["skip"]
                seen.append(x["at"])
                w = x
            return w, seen, moves

        v, up_seen, up_moves = swipe_to("swipe 160 70 160 180 250", -1)
        check(v["at"] == 0 and v["oldest"] == 0 and v["top"] <= 0, f"not up at the oldest: {v}")
        check(up_moves >= 3, f"the window moved {up_moves} times on the way up")
        shot(d, out, "thread-oldest.png")
        d.cli.put(f"histfill {slot} {total} 3")   # come in while reading the oldest
        time.sleep(1.5)
        w = thread_view(d)
        check(w["at"] == 0 and w["top"] <= 0 and w["total"] == total + 3, f"what came in moved the view: {v} -> {w}")
        total += 3
        v, down_seen, down_moves = swipe_to("swipe 160 180 160 70 250", 1)
        check(v["skip"] == 0 and v["newest"] == total - 1 and v["bottom"] <= 0, f"not down at the newest: {v}")
        shot(d, out, "thread-back.png")
        return (f"{total} messages: up in {len(up_seen)} swipes (window moved {up_moves}x), "
                f"down in {len(down_seen)} ({down_moves}x), the view never back; 3 in while at the oldest kept it")
    finally:
        d.cli.run("idle home")
        drop_channel(d, slot, was)


@test("message-popup")
def t_message_popup(d, out):
    """The L2's message popup with something already typed: Reply puts the name before it (once), Edit
    takes its place only on a second tap. In a test channel, put back after."""
    need_hooks(d)
    if not d.knows("compose") or not d.knows("chat 0"):
        raise Skip("no compose / chat hooks (not the L2)")
    slot, was = free_channel(d)

    def tap(text, held=""):
        xy = d.cli.get(f"find {text}")
        if xy == "none":
            shot(d, out, "message-popup-missing.png")
            raise Fail(f"no {text!r} on the screen")
        d.cli.put("tap " + xy.replace(",", " ") + held)
        time.sleep(1.5 if held else 1)
    typed = lambda: d.cli.get("compose")
    try:
        d.dev.ask(bytes([CMD_SET_CHANNEL, slot]) + b"#hwtest".ljust(32, b"\0") + os.urandom(16), RESP_OK)
        d.cli.put(f"histfill {slot} 0 1")
        d.cli.put(f"histfill {slot} 1 1 Me")
        time.sleep(0.5)
        d.cli.put(f"chat {slot}")
        time.sleep(1.5)
        d.cli.get("compose half a thought")
        for _ in range(2):
            tap("f000", " 700")   # held: its popup
            shot(d, out, "message-popup.png")
            tap("Reply")
            check(typed() == "@[Bot] half a thought", f"after Reply: {typed()!r}")
            d.cli.put(f"chat {slot}")   # the keyboard down: the bubbles back in view
            time.sleep(1)
            d.cli.get("compose @[Bot] half a thought")
        tap("f001", " 700")
        tap("Edit")
        check(typed() == "@[Bot] half a thought", f"Edit's first tap: {typed()!r}")
        shot(d, out, "message-popup-edit.png")
        tap("Replace?")
        check(typed() == "f001", f"Edit's second tap: {typed()!r}")
    finally:
        d.cli.run("idle home")
        drop_channel(d, slot, was)


@test("channels")
def t_channels(d, out):
    """CMD_GET_CHANNEL / SET_CHANNEL: channel 0 renamed and put back; an index past the end is an error."""
    f = d.dev.ask(bytes([CMD_GET_CHANNEL, 0]), RESP_CHANNEL_INFO)
    check(len(f) >= 50 and f[1] == 0, f"channel 0: {len(f)} bytes")
    name, secret = f[2:34].split(b"\0")[0], f[34:50]
    check(not any(f[2:34].split(b"\0", 1)[1]), f"the name field carries bytes after its NUL: {f[2:34]!r}")
    new = (name[:28] + b" hw").ljust(32, b"\0")
    old = name.ljust(32, b"\0")
    try:
        d.dev.ask(bytes([CMD_SET_CHANNEL, 0]) + new + secret, RESP_OK)
        g = d.dev.ask(bytes([CMD_GET_CHANNEL, 0]), RESP_CHANNEL_INFO)
        check(g[2:34].split(b"\0")[0] == new.rstrip(b"\0") and g[34:50] == secret, f"renamed: {g[2:34]!r}")
    finally:
        d.dev.ask(bytes([CMD_SET_CHANNEL, 0]) + old + secret, RESP_OK)
    g = d.dev.ask(bytes([CMD_GET_CHANNEL, 0]), RESP_CHANNEL_INFO)
    check(g[1:50] == f[1:50], "channel 0 didn't come back as it was")
    check(ask_err(d, bytes([CMD_GET_CHANNEL, 200])) == ERR_NOT_FOUND, "channel 200 isn't 'not found'")
    check(ask_err(d, bytes([CMD_SET_CHANNEL, 200]) + old + secret) == ERR_NOT_FOUND, "setting channel 200 isn't 'not found'")
    return f"channel 0 {name.decode(errors='replace')!r} renamed and back"


@test("device-stats")
def t_stats(d, out):
    """GET_STATS (core, radio, packets) and GET_BATT_AND_STORAGE: the sizes and what's plausible."""
    f = d.dev.ask(bytes([CMD_GET_STATS, 0]), RESP_STATS)
    check(len(f) == 11 and f[1] == 0, f"core stats: {len(f)} bytes")
    batt, up = struct.unpack_from("<HI", f, 2)
    check(batt == 0 or 2500 <= batt <= 5500, f"battery {batt} mV")
    mv = mem(d)   # only a test build has it
    if mv:
        check(abs(up - mv[1]) < 10, f"uptime {up} s, mem says {mv[1]} s")
    f = d.dev.ask(bytes([CMD_GET_STATS, 1]), RESP_STATS)
    check(len(f) == 14 and f[1] == 1, f"radio stats: {len(f)} bytes")
    nf = struct.unpack_from("<h", f, 2)[0]
    check(-140 <= nf <= 0, f"noise floor {nf} dBm")
    f = d.dev.ask(bytes([CMD_GET_STATS, 2]), RESP_STATS)
    check(len(f) >= 26 and f[1] == 2, f"packet stats: {len(f)} bytes")
    check(ask_err(d, bytes([CMD_GET_STATS, 9])) == ERR_ILLEGAL_ARG, "stats type 9 isn't an illegal argument")
    f = d.dev.ask(bytes([CMD_GET_BATT_AND_STORAGE]), RESP_BATT_AND_STORAGE)
    check(len(f) == 11, f"battery and storage: {len(f)} bytes")
    bmv, used, total = struct.unpack_from("<HII", f, 1)
    check(total > 0 and used <= total, f"storage {used} of {total} kB")
    return f"battery {bmv} mV, storage {used}/{total} kB, noise floor {nf} dBm"


@test("tuning")
def t_tuning(d, out):
    """GET/SET_TUNING_PARAMS against rxdelay and af, put back through the CLI (a float: no round trip by bytes)."""
    f = d.dev.ask(bytes([CMD_GET_TUNING_PARAMS]), RESP_TUNING_PARAMS)
    check(len(f) == 9, f"tuning: {len(f)} bytes")
    rx, af = struct.unpack_from("<II", f, 1)
    cli_rx, cli_af = d.cli.get("get rxdelay"), d.cli.get("get af")
    check(abs(float(cli_rx) * 1000 - rx) <= 1 and abs(float(cli_af) * 1000 - af) <= 1,
          f"frame {rx}/{af}, CLI {cli_rx}/{cli_af}")
    try:
        d.dev.ask(bytes([CMD_SET_TUNING_PARAMS]) + struct.pack("<II", 1500, 2250), RESP_OK)
        g = d.dev.ask(bytes([CMD_GET_TUNING_PARAMS]), RESP_TUNING_PARAMS)
        check(struct.unpack_from("<II", g, 1) == (1500, 2250), f"set 1500/2250, reads {struct.unpack_from('<II', g, 1)}")
        check(abs(float(d.cli.get("get af")) - 2.25) < 0.001, "the CLI doesn't see the new af")
    finally:
        d.cli.put(f"set rxdelay {cli_rx}")
        d.cli.put(f"set af {cli_af}")
    check(d.cli.get("get rxdelay") == cli_rx and d.cli.get("get af") == cli_af, "rxdelay/af didn't come back")
    return f"rxdelay {cli_rx}, af {cli_af}"


@test("other-params")
def t_other_params(d, out):
    """SET_OTHER_PARAMS, SET_AUTOADD_CONFIG and SET_PATH_HASH_MODE, each read back and put back."""
    a = app_start(d)
    try:
        new_multi = 1 if a["multi_acks"] == 0 else 0
        new_manual = 1 - (a["manual_add"] & 1)
        d.dev.ask(bytes([CMD_SET_OTHER_PARAMS, new_manual, a["telemetry"], a["advert_loc"], new_multi]), RESP_OK)
        b = app_start(d)
        check(b["manual_add"] == new_manual and b["multi_acks"] == new_multi, f"set {new_manual}/{new_multi}, reads {b['manual_add']}/{b['multi_acks']}")
        check(b["telemetry"] == a["telemetry"] and b["advert_loc"] == a["advert_loc"], "telemetry or advert policy changed on the way")
        check(d.cli.get("get multi.acks") == str(new_multi), "the CLI doesn't see multi.acks")
    finally:
        d.dev.ask(bytes([CMD_SET_OTHER_PARAMS, a["manual_add"], a["telemetry"], a["advert_loc"], a["multi_acks"]]), RESP_OK)
    b = app_start(d)
    check((b["manual_add"], b["telemetry"], b["advert_loc"], b["multi_acks"]) ==
          (a["manual_add"], a["telemetry"], a["advert_loc"], a["multi_acks"]), "the other params didn't come back")

    f = d.dev.ask(bytes([CMD_GET_AUTOADD_CONFIG]), RESP_AUTOADD_CONFIG)
    check(len(f) == 3, f"autoadd: {len(f)} bytes")
    cfg, hops = f[1], f[2]
    try:
        d.dev.ask(bytes([CMD_SET_AUTOADD_CONFIG, cfg ^ 1, (hops + 3) % 60]), RESP_OK)
        g = d.dev.ask(bytes([CMD_GET_AUTOADD_CONFIG]), RESP_AUTOADD_CONFIG)
        check(g[1] == cfg ^ 1 and g[2] == (hops + 3) % 60, f"autoadd set {cfg ^ 1}/{(hops + 3) % 60}, reads {g[1]}/{g[2]}")
        d.dev.ask(bytes([CMD_SET_AUTOADD_CONFIG, 0, 200]), RESP_OK)
        check(d.dev.ask(bytes([CMD_GET_AUTOADD_CONFIG]), RESP_AUTOADD_CONFIG)[2] == 64, "max hops 200 isn't cut to 64")
    finally:
        d.dev.ask(bytes([CMD_SET_AUTOADD_CONFIG, cfg, hops]), RESP_OK)
    g = d.dev.ask(bytes([CMD_GET_AUTOADD_CONFIG]), RESP_AUTOADD_CONFIG)
    check((g[1], g[2]) == (cfg, hops), f"autoadd {g[1]}/{g[2]}, was {cfg}/{hops}")

    mode = d.cli.get("get path.hash.mode")
    try:
        want = (int(mode) + 1) % 3
        d.dev.ask(bytes([CMD_SET_PATH_HASH_MODE, 0, want]), RESP_OK)
        check(d.cli.get("get path.hash.mode") == str(want), "the CLI doesn't see the new path hash mode")
        check(ask_err(d, bytes([CMD_SET_PATH_HASH_MODE, 0, 3])) == ERR_ILLEGAL_ARG, "path hash mode 3 isn't an illegal argument")
    finally:
        d.dev.ask(bytes([CMD_SET_PATH_HASH_MODE, 0, int(mode)]), RESP_OK)
    check(d.cli.get("get path.hash.mode") == mode, "the path hash mode didn't come back")
    return f"manual add, multi acks, autoadd {cfg}/{hops}, path hash {mode}: set and back"


@test("chats")
def t_chats(d, out):
    """hist list / hist <conv> <j> / hist read: the conversations the configurator's Chats tab reads (no send: that goes on air)."""
    if not d.knows("hist list 0"):
        raise Skip("no chats over USB in this firmware")
    convs = []
    for k in range(60):
        r = d.cli.get(f"hist list {k}")
        if r == "end":
            break
        f = r.split("|")
        check(len(f) >= 6 and f[0] in ("ch", "dm", "rm"), f"hist list {k}: {r!r}")
        convs.append({"kind": f[0], "id": f[1], "name": "|".join(f[2:-3]),
                      "count": int(f[-3]), "unread": int(f[-2]), "ts": int(f[-1])})
    else:
        raise Fail("hist list never ended")
    ts = [v["ts"] for v in convs]
    check(ts == sorted(ts, reverse=True), f"not newest first: {ts}")
    check(len({(v["kind"], v["id"]) for v in convs}) == len(convs), "a conversation listed twice")
    check(d.cli.run("hist list 999") == "> end", "past the end isn't '> end'")
    check(d.cli.run("hist xx 1 0").startswith("Error"), "a bad conversation isn't an error")
    if not convs:
        raise Skip("no history on the device")
    for v in convs[:5]:
        conv = f"{v['kind']} {v['id']}"
        r = d.cli.get(f"hist {conv} 0")
        m = re.match(r"^(\d+)\|(\d+)\|([io])(\d)\|(\d+)\|(.*)$", r, re.S)
        check(m, f"hist {conv} 0: {r!r}")
        check(int(m[1]) == v["count"], f"{conv}: {m[1]} messages, the list says {v['count']}")
        check(int(m[2]) == v["ts"], f"{conv}: the newest at {m[2]}, the list says {v['ts']}")
        total, got = int(m[5]), m[6].encode()
        while len(got) < total:   # the rest of a long one, from where the frame cut it
            r = d.cli.get(f"hist {conv} 0 {len(got)}")
            part = r.split("|", 4)[4].encode()
            check(part, f"{conv}: no progress at byte {len(got)} of {total}")
            got += part
        check(len(got) == total, f"{conv}: {len(got)} bytes put together, {total} said")
        check(d.cli.get(f"hist {conv} {v['count']}") == f"{v['count']}|none", f"{conv}: past the last isn't 'none'")
    calm = next((v for v in convs if v["unread"] == 0), None)   # marking read can't be undone: only where nothing is unread
    if calm:
        check(d.cli.run(f"hist read {calm['kind']} {calm['id']}") == "OK", "hist read didn't answer OK")
    check(d.cli.run("hist read dm 00000000").startswith("Error"), "hist read of an unknown contact isn't an error")
    return f"{len(convs)} conversations, the newest of {min(5, len(convs))} read whole"


@test("unread-restart", needs_reboot=True)
def t_unread_restart(d, out):
    """What is unread stays unread over a restart, and what was read stays read (UnreadKeep.h): a
    channel's kept messages marked by a hook, its own count put back. Nothing is sent."""
    if not d.knows("unread x"):
        raise Skip("no test hooks")
    if d.cli.run("get messages.keep") == "> Off":
        raise Skip("Keep messages is off")
    need_card(d)   # where the color boards keep them

    def channels():
        got = {}
        for k in range(60):
            r = d.cli.get(f"hist list {k}")
            if r == "end":
                break
            f = r.split("|")
            if f[0] == "ch":
                got[f[1]] = (int(f[-3]), int(f[-2]))
        return got
    was = channels()
    ch = next((c for c, (count, _) in was.items() if count >= 2), None)
    if ch is None:
        raise Skip("no channel with two messages")
    before = was[ch][1]
    try:
        check(d.cli.get(f"unread {ch} 2") == "2", "the hook didn't leave two unread")
        d.reboot()
        n = channels()[ch][1]
        check(n >= 2, f"2 left unread, {n} after a restart")   # one more may have come
        d.cli.get(f"unread {ch} 0")
        d.reboot()
        n = channels()[ch][1]
        check(n < 2, f"all read, {n} unread after a restart")
    finally:
        d.cli.get(f"unread {ch} {before}")
    return f"2 of channel {ch}'s messages unread after a restart, none after they were read"


# ── Flashing ─────────────────────────────────────────────────────────────────

def pio_env(release):
    """A test build goes to a directory of its own, so it's never taken for a release."""
    if release:
        return None, ROOT / ".pio" / "build"
    e = dict(os.environ, PLATFORMIO_BUILD_DIR=str(ROOT / ".pio" / "build-test"),
             PLATFORMIO_BUILD_FLAGS=(os.environ.get("PLATFORMIO_BUILD_FLAGS", "") + " -D SOLO_TEST_HOOKS -D SOLO_HWTEST").strip())
    return e, ROOT / ".pio" / "build-test"


def build(env, release):
    penv, bdir = pio_env(release)
    print(f"Building {env}" + ("" if release else " (test build)") + "...")
    r = subprocess.run([PIO, "run", "-e", env], cwd=ROOT, capture_output=True, text=True, env=penv)
    if r.returncode:
        print(r.stdout[-3000:], r.stderr[-2000:])
        sys.exit("The build failed.")
    for kind, used, total in re.findall(r"(RAM|Flash):.*\(used (\d+) bytes from (\d+) bytes\)", r.stdout):
        pct = 100.0 * int(used) / int(total)
        print(f"  {kind}: used {used} bytes from {total} bytes ({pct:.1f}%)")
        if pct >= SIZE_WARN_PCT:
            print(f"  WARNING: {kind} {pct:.1f}% full, {int(total) - int(used)} bytes left "
                  f"(warned from {SIZE_WARN_PCT}%)")
    return bdir / env


def uf2_volumes():
    return {v for v in glob.glob("/Volumes/*") if os.path.exists(os.path.join(v, "INFO_UF2.TXT"))}


# The env hwtest last flashed on each device, by its public key. One board can
# take several envs that all answer as the same board (the L1 as OLED or each
# e-ink panel), and the wrong one still boots: an e-ink build on the OLED L1
# waits out GxEPD2's 10 s BUSY timeout three times at start and once per
# refresh, which looked like a firmware fault (2026-11-28).
FLASHED = ROOT / ".pio" / "hwtest" / "flashed.json"


def device_key(port):
    d = Dut(port)
    try:
        return pubkey(d).hex()
    finally:
        d.close()


def flashed_envs():
    try:
        return json.loads(FLASHED.read_text())
    except (OSError, ValueError):
        return {}


NRFUTIL = os.path.expanduser("~/.platformio/packages/tool-adafruit-nrfutil/adafruit-nrfutil.py")


def serial_dfu(pkg, port):
    """The nRF52 bootloader up without its UF2 drive: the same image over its CDC port."""
    # The bootloader comes up on the app's port name; never another port (the
    # other device plugged in).
    if port not in candidate_ports() or not pkg.exists() or not os.path.exists(NRFUTIL):
        sys.exit("No UF2 drive appeared and no serial DFU to fall back on: is this an nRF52 board?")
    print(f"No UF2 drive: serial DFU on {port}...")
    r = subprocess.run([os.path.join(os.path.dirname(PIO), "python"), NRFUTIL,
                        "dfu", "serial", "-pkg", str(pkg), "-p", port, "-b", "115200", "--singlebank"],
                       capture_output=True, text=True, timeout=300)
    if r.returncode or "Device programmed" not in r.stdout:
        tail = (r.stdout + r.stderr).strip().splitlines()[-2:]
        sys.exit("Serial DFU failed (" + " / ".join(tail) + ").\n"
                 "The bootloader takes one DFU per reset: power the board off and on, then again.")


def esp_upload_port(port):
    """Where esptool finds an ESP32: a board on its own USB-JTAG port (the C6) is
    reset into download mode there; one whose app has a USB CDC port of its own
    (TinyUSB, the L2) restarts into the ROM's USB-JTAG on a 1200-baud touch --
    under another port name, its serial the same MAC with colons. Found by that,
    so no other board plugged in is taken for it."""
    info = next((p for p in serial.tools.list_ports.comports() if p.device == port), None)
    if not info or "JTAG" in (info.product or "") or not info.serial_number:
        return port
    sn = info.serial_number.upper()
    want = ":".join(sn[i:i + 2] for i in range(0, len(sn), 2)) if len(sn) == 12 else sn
    for go in range(3):   # the L2 now and then comes back in its app, restarted by a watchdog: touched again
        print(f"Download mode on {port} (1200-baud touch{', again' if go else ''})...")
        try:
            s = serial.Serial(port, 1200)
            time.sleep(0.1)
            s.close()
        except PORT_GONE:
            pass
        end = time.time() + 10
        while time.time() < end:
            for p in serial.tools.list_ports.comports():
                if (p.serial_number or "").upper() == want and "JTAG" in (p.product or ""):
                    time.sleep(0.5)
                    return p.device
            time.sleep(0.25)
    sys.exit(f"The board on {port} didn't come up in download mode (no USB-JTAG port with serial {want}).")


def mac_locked():
    """A locked Mac mounts no drive that comes up: loginwindow refuses and ejects
    it over and over, and resets a bootloader taking an image over serial."""
    if sys.platform != "darwin":
        return False
    r = subprocess.run(["ioreg", "-n", "Root", "-d1", "-a"], capture_output=True)
    try:
        users = plistlib.loads(r.stdout).get("IOConsoleUsers", [])
    except Exception:   # not told: flash as usual
        return False
    return any(u.get("CGSSessionScreenIsLocked") for u in users)


def flash(env, port, release, switch=False, board=None):
    """`board`: as the caller's probe found it. Probed again right away, a board
    on its USB/JTAG port (the C6) can still be busy answering the last one."""
    if board is None:
        found = probe(port)
        if not found:
            sys.exit(f"No Solo companion answers on {port}.")
        board = found[0]
    key = device_key(port)
    known = flashed_envs()
    was = known.get(key)
    if was and was != env and not switch:
        sys.exit(f"This {board} last ran {was} (flashed by hwtest), not {env}: another display or\n"
                 f"panel answers as the same board. --switch to put {env} on it.")
    if not was:
        print(f"  first hwtest flash of this device ({key[:8]}): noting it as {env}")
    out = build(env, release)
    uf2 = out / "firmware.uf2"
    if uf2.exists():
        if mac_locked():
            sys.exit("This Mac is locked: it wouldn't mount the bootloader's drive, and the board would be left\n"
                     "in its bootloader. Unlock it (and keep it so), then again.")
        before = uf2_volumes()
        vol = None
        # A touch reaches the app, which restarts into the bootloader; the drive
        # can take a while to mount. Touched again, the port is the bootloader's
        # own, and it then stays with no drive (seen three times, 2026-11-27/28):
        # so again only while the app still answers, else over serial DFU.
        for attempt in range(3):
            print(f"Bootloader on {port} (1200-baud touch)..." if not attempt else "  again...")
            try:
                s = serial.Serial(port, 1200)
                time.sleep(0.3)
                s.close()
            except serial.SerialException:
                pass
            end = time.time() + 25
            while not vol and time.time() < end:
                vol = next(iter(uf2_volumes() - before), None)   # never one there before: another board's
                time.sleep(0.5)
            if vol or (port in candidate_ports() and not probe(port)):
                break   # the drive, or the bootloader without one
            time.sleep(1)
        if vol:
            print(f"Copying firmware.uf2 to {vol}...")
            try:
                with open(uf2, "rb") as src, open(os.path.join(vol, "firmware.uf2"), "wb") as dst:
                    dst.write(src.read())
            except OSError:
                pass   # the bootloader restarts the board as soon as it has it all
        else:
            serial_dfu(out / "firmware.zip", port)
    else:
        up = esp_upload_port(port)
        print(f"Uploading to {up}...")
        r = subprocess.run([PIO, "run", "-e", env, "-t", "upload", "--upload-port", up],
                           cwd=ROOT, capture_output=True, text=True, env=pio_env(release)[0])
        if r.returncode:
            print(r.stdout[-3000:], r.stderr[-2000:])
            sys.exit("The upload failed.")
    if not uf2.exists():
        time.sleep(3)   # an ESP32 restarts after the upload: not the old firmware's last breath
    print("Waiting for the device...")
    p = wait_port(60, gone_first=port if uf2.exists() else None, board=board, prefer=port)
    if not p:
        sys.exit("The device didn't come back after flashing.")
    time.sleep(1)
    known[key] = env
    FLASHED.parent.mkdir(parents=True, exist_ok=True)
    FLASHED.write_text(json.dumps(known, indent=1, sort_keys=True) + "\n")
    return p


# ── Main ─────────────────────────────────────────────────────────────────────

def found_devices():
    out = [(p, probe(p)) for p in candidate_ports()]
    return [(p, i) for p, i in out if i]


def pick_port(args):
    if args.port:
        if not probe(args.port):
            sys.exit(f"No Solo companion answers on {args.port} (busy in a browser or the console?).")
        return args.port
    found = found_devices()
    if not found:
        sys.exit("No Solo device found (free the port: Disconnect in the browser).")
    if len(found) > 1:
        sys.exit("More than one device: say which with --port, or test them all with --all\n"
                 + "\n".join(f"  {p}  {b} {f}" for p, (b, f) in found))
    return found[0][0]


def mem(d):
    """(free heap, uptime s) on a test build, else None."""
    if not d.hooks:
        return None
    f = d.cli.get("mem").split(",")
    return int(f[0]), int(f[3])


# The L2 joins WiFi once after boot for the clock (ui-lvgl/WifiScreen.h:
# WIFI_CLOCK_BOOT_MS 15 s, then up to WIFI_CLOCK_JOIN_MS 50 s): the internal
# heap is ~40 KB down meanwhile, and the WiFi stack's first start keeps ~14 KB
# for good (the lwIP task, netif, event loop; checked: five more on/off rounds
# came back to the byte). A heap baseline taken before that is no baseline.
BOOT_WIFI_JOIN_S = 15 + 50 + 3


def settle(d):
    """Past the device's own start-up work, so the memory check starts from where it stays."""
    m = mem(d)
    if not m or m[1] >= BOOT_WIFI_JOIN_S or d.cli.run("get wifi").lower() != "> on":
        return
    print(f"  waiting {BOOT_WIFI_JOIN_S - m[1]} s for the boot's WiFi clock join to end")
    time.sleep(BOOT_WIFI_JOIN_S - m[1])


def run_one(name, fn, *a):
    t0 = time.time()
    trace = None
    try:
        note = fn(*a)
        status = "PASS"
    except Skip as e:
        status, note = "SKIP", str(e)
    except Fail as e:
        status, note = "FAIL", str(e)
    except Exception as e:
        status, note = "ERROR", f"{type(e).__name__}: {e}"
        trace = traceback.format_exc()
    return {"test": name, "status": status, "seconds": round(time.time() - t0, 2), "note": note or ""}, trace


def show(r, prefix=""):
    print(f"  {prefix}{r['status']:5} {r['test']:18} {r['seconds']:5.1f} s  {r['note']}")


def out_dir(d, under=None):
    stamp = datetime.datetime.now().strftime("%Y%m%d-%H%M%S")
    o = Path(under or ROOT / ".pio" / "hwtest") / f"{re.sub(r'[^A-Za-z0-9]+', '-', d.board).strip('-')}-{stamp}"
    o.mkdir(parents=True, exist_ok=True)
    return o


def suite(d, args, want):
    """Every test wanted on one device, --repeat times over; its results."""
    out = out_dir(d, args.out)
    print(f"\n{d.board}, {d.firmware} (protocol {d.proto})" + (", test build" if d.hooks else "") + f", {d.port}")
    results, marks = [], []
    settle(d)
    if d.hooks and d.knows("usb"):
        d.cli.get("usb clear")
    m0 = mem(d)
    up = m0[1] if m0 else None
    # The tests read the screen's texts in English (alerts, labels): a
    # language pack's language is put back after them.
    lang = d.cli.run("get display.language")
    lang = lang[2:] if lang.startswith("> ") and lang[2:] != "English" else None
    if lang:
        d.cli.put("set display.language English")
        print(f"  the screen in English for the tests, {lang} after")
    try:
        for rnd in range(args.repeat):
            if args.repeat > 1:
                print(f" round {rnd + 1}/{args.repeat}")
            for name, fn, rb in TESTS:
                if want and name not in want:
                    continue
                if rb and not args.reboot and not (want and name in want):
                    continue
                d.current = name
                r, trace = run_one(name, fn, d, out)
                if r["status"] == "ERROR" and re.search(r"PortNotOpen|SerialException|Errno 6|Device not configured", r["note"]):
                    d.close()   # the link went (a restart gone wrong): back to the same board, if it comes
                    p = wait_port(40, board=d.board, prefer=d.port)
                    if not p:
                        results.append(r); show(r)
                        print("  the device is gone: the rest skipped")
                        break
                    d.port = p
                    d.open()
                if trace:
                    (out / f"{name}.trace.txt").write_text(trace)
                m = None
                try:
                    m = mem(d)
                except (DeviceError, serial.SerialException, OSError):
                    pass
                if m and up is not None and not rb and m[1] < up:   # the clock since boot went back: it restarted
                    r["status"], r["note"] = "FAIL", f"the device restarted during this test ({r['note']})".rstrip(" ()")
                if m:
                    up = m[1]
                r["round"] = rnd + 1
                results.append(r)
                show(r)
            m = mem(d)
            if m:
                marks.append(m[0])
    finally:
        if lang:
            try:
                d.cli.put(f"set display.language {lang}")
            except (DeviceError, serial.SerialException, OSError) as e:
                print(f"  display.language not put back to {lang}: {e}")
    if m0 and m0[0] and marks:   # free heap (0: a simulated device doesn't tell): the first round's end against the last's (or the start against the end)
        base, last = (marks[0], marks[-1]) if len(marks) > 1 else (m0[0], marks[-1])
        drop = base - last
        r = {"test": "memory", "seconds": 0, "round": args.repeat,
             "status": "FAIL" if drop > 4096 or last < HEAP_MIN else "PASS",
             "note": f"free heap {base} -> {last} bytes ({-drop:+d})" + (", rounds' ends compared" if len(marks) > 1 else "")
                     + (f", under {HEAP_MIN} (signing needs ~8 KB)" if last < HEAP_MIN else "")}
        results.append(r)
        show(r)
    if d.hooks and d.knows("usb"):   # every frame to the host whole (a cut one: the 300 ms limit hit)
        sent, cut, slow, longest = (int(x) for x in d.cli.get("usb").split(","))
        r = {"test": "usb-frames", "seconds": 0, "round": args.repeat, "status": "FAIL" if cut else "PASS",
             "note": f"{sent} frames, {cut} cut, {slow} over 50 ms, the longest {longest} ms"}
        results.append(r)
        show(r)
    (out / "report.json").write_text(json.dumps({"board": d.board, "firmware": d.firmware, "port": d.port,
                                                 "results": results, "stray_errors": d.strays},
                                                indent=2, ensure_ascii=False))
    if d.strays:
        print(f"  Stray frames, passed over: {'; '.join(d.strays)}")
    return results, out


def stop_as_exit(signum, frame):
    raise SystemExit(f"stopped (signal {signum})")


def main():
    # A test that changes the device puts it back in its `finally`, which a
    # SIGTERM or SIGHUP (a stopped task, a closed terminal) skips as Python
    # takes them: channel 0 was left as "Public hw" on the L1 (seen 2026-12-20).
    # Raised as SystemExit they unwind like Ctrl-C does.
    for sig in (signal.SIGTERM, signal.SIGHUP):
        signal.signal(sig, stop_as_exit)
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--port")
    ap.add_argument("--flash", metavar="ENV", help="build this PlatformIO env (a test build) and flash it first")
    ap.add_argument("--release", action="store_true", help="with --flash: the plain firmware, without the test hooks")
    ap.add_argument("--switch", action="store_true", help="with --flash: another env than the one hwtest last put on this device")
    ap.add_argument("--only", help="comma-separated test names")
    ap.add_argument("--reboot", action="store_true", help="also the tests that restart the device")
    ap.add_argument("--all", action="store_true", help="every device plugged in, one after another")
    ap.add_argument("--pair", action="store_true", help="two devices: also a message each way over the air")
    ap.add_argument("--repeat", type=int, default=1, metavar="N", help="the tests N times over (a soak; the heap compared)")
    ap.add_argument("--out", metavar="DIR", help="where the reports and screenshots go (default: .pio/hwtest)")
    ap.add_argument("--list", action="store_true")
    args = ap.parse_args()
    if args.list:
        for name, fn, rb in TESTS:
            doc = " ".join((fn.__doc__ or "").split())
            print(f"{name:18}" + (" (--reboot) " if rb else " ") + (doc if len(doc) < 100 else doc[:97] + "..."))
        print(f"{'memory':18} test build: free heap at the end against the start (or the rounds' ends)")
        print(f"{'pair':18} --pair: a direct message each way between two devices, delivered and ACKed")
        return

    want = set(args.only.split(",")) if args.only else None
    names = {n for n, _, _ in TESTS} | {"pair", "memory"}
    if want and want - names:
        sys.exit(f"No test {', '.join(want - names)} (see --list)")
    if args.pair:
        args.all = True
    if args.all:
        if args.flash:
            sys.exit("--flash takes one device: flash each with --port, then --all / --pair.")
        ports = [p for p, _ in found_devices()]
        if not ports:
            sys.exit("No Solo device found (free the port: Disconnect in the browser).")
        if args.pair and len(ports) != 2:
            sys.exit(f"--pair needs two devices plugged in, found {len(ports)}.")
    else:
        port = pick_port(args)
        found = probe(port)
        if not found:   # a board just flashed or restarted can miss the first ask
            time.sleep(3)
            found = probe(port)
        if not found:
            sys.exit(f"No Solo companion answers on {port}.")
        board, fw = found
        print(f"{port}: {board}, {fw}")
        if args.flash:
            port = flash(args.flash, port, args.release, args.switch, board)
        ports = [port]

    duts = [Dut(p) for p in ports]
    bad = total = skipped = 0
    try:
        for d in duts:
            if want == {"pair"}:
                continue
            res, _ = suite(d, args, want)
            total += len(res)
            bad += sum(r["status"] in ("FAIL", "ERROR") for r in res)
            skipped += sum(r["status"] == "SKIP" for r in res)
        if args.pair:
            a, b = duts
            print(f"\nPair: {a.board} <-> {b.board}")
            r, trace = run_one("pair", pair_dm, a, b, None)
            if trace:
                print(trace)
            show(r)
            total += 1
            bad += r["status"] in ("FAIL", "ERROR")
            skipped += r["status"] == "SKIP"
    finally:
        for d in duts:
            d.close()
    print(f"\n{total - bad - skipped}/{total} passed" + (f", {skipped} skipped" if skipped else "")
          + (f", {bad} failed" if bad else "") + f". Reports in {args.out or '.pio/hwtest/'}")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
