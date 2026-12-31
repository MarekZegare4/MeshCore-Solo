#!/usr/bin/env python3
"""
The host tools (tools/solo, tools/hwtest.py) run as a person runs them, each against the whole
firmware on a pseudo-terminal (tools/solo/sim.py): what they print, what they save
and what the device has after. Also with answers lost on the way.

    pio run -e sim_device && uv run python -m unittest discover test/tools     # or tools/check.py --only tools
"""

import base64
import json
import os
import codecs
import fcntl
import pty
import re
import select
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import termios
import time
import types
import unittest
import urllib.error
import urllib.request
import wave
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parent.parent.parent
sys.path[:0] = [str(ROOT / "tools"), str(ROOT / "tools/solo")]
import ble
import chats
import companion
import config
import draw
import image
import radio
import radiopage
import route
import screenshot
import sim
import sound
import term
import window
from sim import SimDevice

SOLO = os.environ.get("SOLO_PROGRAM") or str(ROOT / "tools/solo")   # or the one file tools/onefile.py makes
PASSWORD = "żółw, 1\\2"
NAMES = ["a,b", "back\\slash", "żółw", "plain", "end\\"]


def tool(name, *args, port=None, env=None, stdin="", timeout=100):
    """(exit code, everything printed) of tools/solo's command `name`, or of hwtest.py."""
    what = [str(ROOT / "tools/hwtest.py")] if name == "hwtest" else [SOLO, name]
    r = subprocess.run([sys.executable, *what[:1], *(["--port", port] if port else []), *what[1:], *args],
                       capture_output=True, text=True, input=stdin, timeout=timeout, env={**os.environ, **(env or {})})
    return r.returncode, r.stdout + r.stderr


def key(first):
    return bytes([first]) + bytes(range(0x41, 0x60))


def contact(first, name, kind=1, flags=0, lat=0, lon=0, lastmod=1_760_000_000, path=b"", out_path_len=0xFF):
    return (key(first) + bytes([kind, flags, out_path_len]) + path.ljust(64, b"\0")
            + name.encode().ljust(32, b"\0") + struct.pack("<IiiI", 1_759_000_000, lat, lon, lastmod))


def write_gpx(path, pts, name="Szlak", wpts=()):
    body = "".join(f'<trkpt lat="{a}" lon="{b}">' + (f"<ele>{e}</ele>" if e is not None else "") + "</trkpt>" for a, b, e in pts)
    w = "".join(f'<wpt lat="{a}" lon="{b}"><name>{n}</name></wpt>' for a, b, n in wpts)
    Path(path).write_text(f'<?xml version="1.0"?><gpx xmlns="http://www.topografix.com/GPX/1/1">{w}'
                          f"<trk><name>{name}</name><trkseg>{body}</trkseg></trk></gpx>", encoding="utf-8")


ROUTE = [(50.0 + i * 1e-3, 20.0 + (i % 7) * 1e-3, 200 + i) for i in range(41)]


TRAILS = [{"secs": 3700, "points": [[50000000 + i * 700, 20000000 - i % 5 * 900, 1_790_000_000 + i * 20,
                                     companion.TRAIL_NO_ALT if i == 7 else 200 + i, int(i in (0, 30))] for i in range(47)]},
          {"secs": 60, "points": [[-33900000, -70500000, 1_780_000_000, 5, 1], [-33901000, -70500000, 1_780_000_060, 6, 0]]}]


def fill(dev):
    """Something in every part of a backup."""
    cli = companion.Cli(dev)
    for c in ["set name Żubr, L1", "set pin 654321", "set tz.offset 5.75", "set radio 869.4625,62.5,8,6", "set tx 14",
              "set ble.name Żubr w plecaku", "set lat 50.123456", "set lon -19.5", "set txdelay 1.5", "set direct.txdelay 0.75",
              "set agc.reset.interval 40", "set alert.target 50.100000,19.900000 Dom",
              "set gps.interval 0", "set scopes +" + ",".join(map(config.esc_name, NAMES[:3])), "set scope.ch.1 a\\,b",
              "set scope.default żółw", "set units.imperial on", "set msg.1 Cześć, to ja", "set msg.10 ostatnia",
              "set melody.2 150 212223", "set wpt.1 50.100000,19.900000 Dom", "set wpt.2 -33.900000,-70.500000 Obóz",
              "set pages Messages, Clock, Tools, Settings"]:
        r = cli.run(c)
        if c != "set gps.interval 0" and not r.startswith(("OK", "> ")):
            raise AssertionError(f"{c}: {r}")
    for idx, name in ((1, "#góry"), (2, "Rodzina")):
        dev.ask(bytes([config.CMD_SET_CHANNEL, idx]) + name.encode().ljust(32, b"\0") + bytes([idx]) * 16, config.RESP_OK)
    cli.put("set scope.ch.1 a\\,b")
    for i in range(30):
        dev.ask(bytes([config.CMD_ADD_UPDATE_CONTACT]) + contact(i + 1, f"Kontakt {i} ł", 1 + i % 3, i % 2,
                                                                50_000_000 + i, -19_000_000 - i), config.RESP_OK)
    cli.put("set room.pw 03414243,ha,sło 1")
    for t in TRAILS:
        companion.trail_put(dev, t["secs"], t["points"])


class ToolsTest(unittest.TestCase):
    def setUp(self):
        self._dirs = []
        self._devices = []
        self.tmp = Path(self.folder())

    def folder(self):
        d = tempfile.TemporaryDirectory(prefix="solo-tools-")
        self._dirs.append(d)
        return d.name

    def device(self, filled=False, **kw):
        d = SimDevice(**kw)
        self._devices.append(d)
        if filled:
            with companion.Companion(d.port) as dev:
                fill(dev)
        return d

    def tearDown(self):
        crashed = [d.crashed for d in self._devices if d.crashed]
        for d in self._devices:
            d.close()
        for d in self._dirs:
            d.cleanup()
        self.assertFalse(crashed, "the firmware went down:\n" + "\n".join(crashed))

    def ok(self, name, *args, **kw):
        code, out = tool(name, *args, **kw)
        self.assertEqual(code, 0, out)
        return out

    def refused(self, says, name, *args, **kw):
        code, out = tool(name, *args, **kw)
        self.assertNotEqual(code, 0, out)
        self.assertNotIn("Traceback", out)
        self.assertRegex(out, says)
        return out

    def backup(self, d, *args, env=None):
        """What `solo backup` saves of a device, as a dict."""
        f = self.tmp / f"b{time.monotonic_ns()}.json"
        out = self.ok("backup", *args, str(f), port=d.port, env=env)
        return json.loads(f.read_text(encoding="utf-8")), f, out

    def same(self, a, b, but=()):
        strip = lambda x: {k: v for k, v in x.items() if k not in ("format", "version", "saved", "device", "skipped", *but)}
        a, b = strip(a), strip(b)
        for x in (a, b):   # the list goes round in the device's own order
            x["contacts"] = sorted(x["contacts"])
            x["scopes"] = {**x["scopes"], "list": sorted(x["scopes"]["list"])}
        for k in sorted(set(a) | set(b)):
            self.assertEqual(a.get(k), b.get(k), k)


class Console(ToolsTest):
    def test_commands(self):
        d = self.device()
        self.assertRegex(self.ok("console", "get", "radio", port=d.port), r"^> [\d.]+,[\d.]+,\d+,\d+\n$")
        self.assertEqual(self.ok("console", "set", "name", "Żółw", port=d.port), "OK\n")
        self.assertEqual(self.ok("console", "get", "name", port=d.port), "> Żółw\n")
        self.refused("too long for the console: 170 bytes", "console", "set", "name", "x" * 161, port=d.port)
        out = self.ok("console", port=d.port, stdin="get tx\n\nno such thing\nexit\nget name\n")
        self.assertRegex(out, r"> \d+")
        self.assertIn("Unknown command", out)
        self.assertNotIn("Żółw", out)   # after exit

    def test_no_device(self):
        self.refused("Can't open the device's port", "console", "ver", port="/dev/no-such-port")
        with self.device(lose=lambda f: True) as d:
            self.refused("didn't answer", "console", "ver", port=d.port)

    # Two ports' worth of noise between the frames: log lines, a '>' in them, a push.
    def test_frames_in_noise(self):
        d = self.device()
        with companion.Companion(d.port) as dev:
            os.write(d._master, b"log > line\r\n>\x00\x00>\xff\xff>\x02\x00\x80\x01")
            self.assertEqual(companion.Cli(dev).run("get tx"), "> 20")

    # Unplugged, or restarted (over USB the port goes): said in a line, no traceback.
    def test_the_port_going_away(self):
        a = self.device()
        gone = "import sys, runpy, termios, serial\nsys.path.insert(0, %r)\nimport companion\n" % str(ROOT / "tools/solo") + (
            "def go(*a, **k): raise serial.SerialException('read failed: [Errno 6] Device not configured')\n"
            "def drop(*a): raise termios.error(6, 'Device not configured')\n"
            "was = companion.Cli.dev_bytes\n"
            "def ask(self, cmd):\n"
            "    self.dev.ser.reset_output_buffer = drop\n"
            "    go()\n"
            "companion.Cli.dev_bytes = ask\n"
            "sys.argv = ['solo'] + sys.argv[1:]\n"
            "runpy.run_path(%r, run_name='__main__')\n") % str(ROOT / "tools/solo/__main__.py")
        for cmd, code, says in (("reboot", 0, "^The device is restarting\\.$"),
                                ("get tx", 1, "^The connection to the device was lost: read failed")):
            r = subprocess.run([sys.executable, "-c", gone, "--port", a.port, "console", *cmd.split()],
                               capture_output=True, text=True, timeout=60)
            self.assertEqual(r.returncode, code, r.stdout + r.stderr)
            self.assertNotIn("Traceback", r.stderr)
            self.assertRegex(r.stdout + r.stderr, says)


class Backup(ToolsTest):
    def test_whole_device_and_back(self):
        env = {config.PASSWORD_ENV: PASSWORD}
        a, b = self.device(filled=True), self.device()
        gpx = self.tmp / "r.gpx"
        write_gpx(gpx, ROUTE)
        self.ok("route", "send", str(gpx), port=a.port)

        plain, _, said = self.backup(a)
        self.assertIn("30 contacts", said)
        self.assertNotIn("key", plain)
        self.assertEqual(plain["identity"], {"name": "Żubr, L1", "tz": 5.75, "pin": "654321", "ble": "Żubr w plecaku",
                                             "lat": 50.123456, "lon": -19.5})
        radio = {**plain["radio"], "freq": round(plain["radio"]["freq"], 4)}   # a float there
        self.assertEqual(radio, {"freq": 869.4625, "bw": 62.5, "sf": 8, "cr": 6, "tx": 14,
                                 "txdelay": 1.5, "direct_txdelay": 0.75, "agc_reset": 40})
        self.assertNotIn("rooms", plain)
        self.assertEqual(sorted(plain["scopes"]["list"]), sorted(NAMES[:3]))
        self.assertEqual(plain["scopes"]["channels"], {"1": "a,b"})
        self.assertEqual([c["name"] for c in plain["channels"]], ["Public", "#góry", "Rodzina"])
        self.assertEqual(plain["home"]["pages"][:4], ["Messages", "Clock", "Tools", "Settings"])
        self.assertEqual((plain["messages"][0], plain["messages"][9]), ("Cześć, to ja", "ostatnia"))
        self.assertEqual(plain["melodies"]["2"], {"bpm": 150, "notes": "212223"})
        self.assertEqual([w["name"] for w in plain["waypoints"]], ["Dom", "Obóz"])
        self.assertEqual(plain["routes"][0]["points"], [[round(x * 1e6), round(y * 1e6), e] for x, y, e in ROUTE])
        self.assertEqual(plain["trails"], TRAILS)
        self.assertEqual(plain["settings"]["units.imperial"].lower(), "on")

        sealed, f, said = self.backup(a, "-e", "--password-env", env=env)
        self.assertIn("the identity key", said)
        self.assertEqual(set(sealed), {"format", "version", "saved", "device", "name", "encrypted"})
        self.assertEqual(os.stat(f).st_mode & 0o77, 0)
        self.refused("Wrong password", "restore", str(f), "--password-env", port=b.port, env={config.PASSWORD_ENV: "x"})

        before, _, _ = self.backup(b)
        self.ok("restore", str(f), "--dry-run", "--password-env", port=b.port, env=env)
        self.same(before, self.backup(b)[0])

        out = self.ok("restore", str(f), "--identity", "--key", "--yes", "--password-env", port=b.port, env=env)
        self.assertRegex(out, r"Done: \d+ put back\.")
        inner = config.unseal(sealed["encrypted"], PASSWORD)
        got = config.unseal(self.backup(b, "-e", "--password-env", env=env)[0]["encrypted"], PASSWORD)
        self.same(got, inner)
        self.assertEqual(len(inner["key"]), 128)
        self.assertEqual(inner["rooms"], [{"key": "03414243", "pass": "ha,sło 1"}])

        # Again: nothing added twice. And there after a restart.
        self.ok("restore", str(f), "--password-env", port=b.port, env=env)
        self.assertEqual(self.ok("console", "reboot", port=b.port).strip(), "The device is restarting.")
        end = time.time() + 10
        while not b.restarts and time.time() < end:
            time.sleep(0.1)
        self.assertEqual(b.restarts, 1)
        self.same(self.backup(b)[0], plain)

    # The default parts: the device stays who it is.
    def test_import_leaves_the_node_itself(self):
        a, b = self.device(filled=True), self.device()
        _, f, _ = self.backup(a)
        was = self.backup(b)[0]
        self.ok("restore", str(f), port=b.port)
        now = self.backup(b)[0]
        self.assertEqual(now["identity"], was["identity"])
        self.assertEqual(len(now["contacts"]), 30)

    def test_only_some_parts(self):
        a, b = self.device(filled=True), self.device()
        _, f, _ = self.backup(a)
        was = self.backup(b)[0]
        out = self.ok("restore", str(f), "--only", "melodies,waypoints,wifi", port=b.port)
        self.assertIn("Not in the file: wifi", out)
        now = self.backup(b)[0]
        self.assertEqual(now["melodies"]["2"]["notes"], "212223")
        self.assertEqual(len(now["waypoints"]), 2)
        self.same(now, was, but=("melodies", "waypoints"))
        self.refused("No part melody", "restore", str(f), "--only", "melody", port=b.port)

    # The lock's PIN before the identity key goes either way.
    def test_key_behind_the_screen_pin(self):
        env = {config.PASSWORD_ENV: PASSWORD}
        d = self.device(filled=True)
        self.ok("console", "set", "lock.pin", "4821", port=d.port)
        d1, f, out = self.backup(d, "-e", "--password-env", env=env)
        self.assertIn("identity key (the screen PIN wasn't given)", out)
        self.assertNotIn("key", config.unseal(d1["encrypted"], PASSWORD))
        env[config.LOCK_PIN_ENV] = "4821"
        d2, f, out = self.backup(d, "-e", "--password-env", env=env)
        self.assertIn("key", config.unseal(d2["encrypted"], PASSWORD))
        self.assertIn(" 1 not (above)", self.ok("restore", str(f), "--only", "key", "--yes", "--password-env",
                                               port=d.port, env={config.PASSWORD_ENV: PASSWORD}))
        self.ok("restore", str(f), "--only", "key", "--yes", "--password-env", port=d.port, env=env)

    # The configurator's file (the same format; made by the site's tests,
    # SAVE_BACKUP in its tests/README.md) put back with tools/solo; one from
    # before 2.6 too, which knows less.
    def test_the_sites_file(self):
        for name in ("site_backup.json", "site_backup_2.5.json"):
            with self.subTest(name):
                self.site_file(ROOT / "test/tools/fixtures" / name)

    def site_file(self, f):
        env = {config.PASSWORD_ENV: PASSWORD}
        want = config.unseal(json.loads(f.read_text(encoding="utf-8"))["encrypted"], PASSWORD)
        self.assertEqual((want["identity"]["name"], len(want["contacts"]), len(want["routes"][0]["points"])), ("Żubr, L1", 30, 41))
        d = self.device()
        # What the file doesn't know stays as the device had it.
        was = self.backup(d)[0]
        for part in ("identity", "radio", "settings"):
            want[part] = {**was[part], **want[part]}
        out = self.ok("restore", str(f), "--identity", "--key", "--yes", "--password-env", port=d.port, env=env)
        self.assertRegex(out, r"Done: \d+ put back\.")
        self.same(config.unseal(self.backup(d, "-e", "--password-env", env=env)[0]["encrypted"], PASSWORD), want)

    def test_not_a_backup(self):
        f = self.tmp / "x.json"
        for text in ("", "[]", '{"format": "other"}', "{"):
            f.write_text(text)
            self.refused("isn't a Solo|Can't read", "restore", str(f))

    # A backup says what it left out, or has it: an answer lost on the way is
    # asked again. Every answer in turn is lost once, on a device of its own.
    def test_no_answer_lost_unnoticed(self):
        whole, _, _ = self.backup(self.device(filled=True))
        kinds = ["get scopes", "get tz.offset", "get pin", "get scope.default", "get scope.ch.1", "pages", "get msg.3",
                 "get melody.1", "get melody.2", "wpts", "get wpt.2", "get batt.curve.src", "opts units.imperial"]

        def one(what):
            d = self.device(filled=True)
            return what, self.lossy_backup(d, what)

        with ThreadPoolExecutor(4) as ex:
            for what, got in ex.map(one, kinds):
                with self.subTest(what):
                    self.same(got, whole, but=("key",))

    def lossy_backup(self, d, what):
        """The export's steps in this process, the first answer to `what` lost."""
        lost = []
        class Dev(companion.Companion):
            def send(self, payload):
                if payload[1:] == what.encode() and not lost:
                    lost.append(1)
                    return   # as if neither had come
                super().send(payload)
        out = {"skipped": []}
        with Dev(d.port, timeout=0.7) as dev:
            info = companion.device_info(dev)
            config.run_steps(config.export_steps(dev, companion.Cli(dev), info, out, "", None), print)
        self.assertTrue(lost, f"never asked: {what}")
        return out

    # The same for a restore: answers lost, then the device is as after a whole one.
    def test_restore_with_answers_lost(self):
        a = self.device(filled=True)
        whole, f, _ = self.backup(a)
        n = [0]
        def lose(frame):
            n[0] += 1
            return n[0] % 97 == 0
        b = self.device(lose=lose)
        self.ok("restore", str(f), "--identity", port=b.port, timeout=200)
        b.lose = None
        self.assertGreater(n[0], 97)
        self.same(self.backup(b)[0], whole)

    # Kid mode: lock.kid is omitted from backups; lock.kid.channel is skipped
    # when restoring onto a device with Kid mode active; older / FEAT_KID_MODE=0
    # devices that refuse `get lock.kid` restore cleanly.
    def test_kid_mode_backup_and_restore(self):
        a, b = self.device(filled=True), self.device(filled=True)
        self.ok("console", "set", "lock.pin", "4321", port=a.port)
        self.ok("console", "set", "lock.kid.channel", "Rodzina", port=a.port)
        self.ok("console", "set", "lock.kid", "on", port=a.port)

        data, f, _ = self.backup(a)
        self.assertNotIn("lock.kid", data["settings"])
        self.assertEqual(data["settings"]["lock.kid.channel"], "Rodzina")

        # Target with Kid mode active on a different channel: restore skips lock.kid.channel.
        self.ok("console", "set", "lock.pin", "9876", port=b.port)
        self.ok("console", "set", "lock.kid.channel", "#góry", port=b.port)
        self.ok("console", "set", "lock.kid", "on", port=b.port)
        self.ok("restore", str(f), "--only", "settings", port=b.port)
        self.assertEqual(self.ok("console", "get", "lock.kid.channel", port=b.port).strip(), "> #góry")
        self.assertEqual(self.ok("console", "get", "lock.kid", port=b.port).strip(), "> on")

        # Simulated older / FEAT_KID_MODE=0 firmware: `keys` omits lock.kid*, and
        # opts/get/set on lock.kid* fail with real CLI errors (testing that BACKUP_SKIP
        # and skip_kid_ch run before caps["keys"] allowlist rejection).
        self.ok("console", "set", "lock.kid", "off", port=b.port)
        injected = dict(data, settings=dict(data["settings"], **{"lock.kid": "on"}))
        with companion.Companion(b.port) as dev:
            real_cli = companion.Cli(dev)
            class OlderCli(companion.Cli):
                def run(self, cmd):
                    if cmd == "keys" or cmd.startswith("keys "):
                        r = super().run(cmd)
                        r = re.sub(r"\block\.kid(?:\.channel)?\b", "", r)
                        return re.sub(r"  +", " ", r).strip()
                    if cmd.startswith("opts lock.kid"):
                        return f"Error, no key {cmd.split()[1]} (see keys)"
                    if cmd.startswith(("get lock.kid", "set lock.kid")):
                        return "Unknown command"
                    return super().run(cmd)
            cli = OlderCli(dev)
            tally = {"ok": 0, "bad": 0}
            config.run_steps(config.apply_steps(dev, cli, injected, {"settings"}, tally, None, ""), dev)
            self.assertEqual(tally["bad"], 0)
            self.assertEqual(real_cli.get("get lock.kid.channel"), "#góry")
            self.assertEqual(real_cli.get("get lock.kid"), "off")

            # Real FEAT_KID_MODE=1 target with Kid mode OFF restores lock.kid.channel
            # while still skipping the injected "lock.kid":"on" entry cleanly.
            tally2 = {"ok": 0, "bad": 0}
            config.run_steps(config.apply_steps(dev, real_cli, injected, {"settings"}, tally2, None, ""), dev)
            self.assertEqual(tally2["bad"], 0)
            self.assertEqual(real_cli.get("get lock.kid.channel"), "Rodzina")
            self.assertEqual(real_cli.get("get lock.kid"), "off")

        # Key-by-key load_settings() fallback still reads lock.kid even though backups omit it.
        with companion.Companion(a.port) as dev:
            real_send, real_read = dev.send, dev.read_frame
            optsall_dropped = [False]
            fallback_gets = []
            def drop_optsall_send(frame):
                if frame == config.cli_frame("optsall"):
                    optsall_dropped[0] = True
                    return
                return real_send(frame)
            def drop_optsall_read(*args, **kwargs):
                if optsall_dropped[0]:
                    optsall_dropped[0] = False
                    return None   # force key-by-key fallback (end != len(items))
                return real_read(*args, **kwargs)
            dev.send = drop_optsall_send
            dev.read_frame = drop_optsall_read
            class SpyCli(companion.Cli):
                def get(self, cmd):
                    if cmd.startswith("get "):
                        fallback_gets.append(cmd[4:])
                    return super().get(cmd)
            loaded = {it["key"]: it["value"] for it in config.load_settings(SpyCli(dev))}
            self.assertIn("lock.kid", fallback_gets)
            self.assertEqual(loaded.get("lock.kid"), "on")


class Small(ToolsTest):
    def test_a_simulated_device(self):
        out = self.ok("sim")
        for k in sim.KINDS:
            self.assertRegex(out, rf"(?m)^  {k.key} .*{k.w}x{k.h}")
        env = {**os.environ, "SOLO_SIM_FOLDER": self.folder()}
        for kind, says in (("button", "128x64 OLED"), ("eink", "250x122 e-ink"), ("l2", "320x240 colour")):
            p = subprocess.Popen([sys.executable, SOLO, "sim", kind], stdout=subprocess.PIPE, text=True, env=env)
            try:
                port = p.stdout.readline().split()[0]
                self.assertIn(says, self.ok("screenshot", "-o", str(self.tmp / "s.png"), port=port))
            finally:
                p.terminate()
                p.wait()
                p.stdout.close()

    def test_melody(self):
        d = self.device()
        rtttl = "Tune:d=8,o=5,b=120:c,e,g,4c6,p"
        self.assertIn("Melody 2: 5 notes, 120 BPM", self.ok("melody", "2", rtttl, port=d.port))
        shown = self.ok("melody", "2", port=d.port).strip()
        self.assertEqual(config.parse_rtttl(shown)[:2], config.parse_rtttl(rtttl)[:2])
        self.ok("melody", "2", "clear", port=d.port)
        self.assertIn("empty", self.ok("melody", "2", port=d.port))
        self.refused("RTTTL", "melody", "2", "do re mi", port=d.port)
        self.refused("Melody 1 or 2", "melody", "3")

    def test_pages(self):
        d = self.device()
        out = self.ok("pages", "Clock", "Messages", "Tools", "Settings", port=d.port)
        self.assertRegex(out, r"Home: Clock, Messages, Tools, Settings\nHidden: .*Map")
        self.refused("Nonsense|no page|Error", "pages", "Nonsense", port=d.port)

    def test_waypoints(self):
        d = self.device()
        gpx = self.tmp / "w.gpx"
        write_gpx(gpx, [], wpts=[(50.1, 19.9, "Dom &amp; ogród z długą nazwą"), (-33.9, -70.5, ""), (50.1, 19.9, "drugi raz")])
        out = self.ok("waypoints", str(gpx), port=d.port)
        self.assertIn("Added 2, 1 already there", out)
        self.assertRegex(out, r"1  50\.10000,19\.90000  Dom & ogró\n")
        self.assertIn("Waypoints 1/", self.ok("waypoints", "--delete", "1", port=d.port))
        write_gpx(gpx, [], wpts=[(10 + i, 10, f"P{i}") for i in range(80)])
        self.assertRegex(self.ok("waypoints", str(gpx), port=d.port), r"didn't fit \(the device holds \d+\)")

    def test_routes(self):
        d = self.device()
        self.assertIn("No routes on the device", self.ok("route", "list", port=d.port))
        gpx = self.tmp / "r.gpx"
        write_gpx(gpx, ROUTE, name="Szlak na Śnieżkę i z powrotem")
        self.assertIn("41 points -> 41", self.ok("route", "send", str(gpx), "--dry-run"))
        self.ok("route", "send", str(gpx), "--reverse", "--points", "20", port=d.port)
        self.ok("route", "send", str(gpx), "--name", "Druga", port=d.port)
        out = self.ok("route", "list", port=d.port)
        self.assertRegex(out, r"1  Szlak na Śnieżkę i z +[\d.]+ km  20 pts\n2  Druga +[\d.]+ km  41 pts")
        with companion.Companion(d.port) as dev:
            self.assertEqual(route.dev_read(dev, 1), ROUTE)
            back = route.dev_read(dev, 0)
            self.assertEqual((back[0], back[-1]), (ROUTE[-1], ROUTE[0]))
        self.ok("route", "delete", "1", port=d.port)
        self.assertNotIn("Szlak", self.ok("route", "list", port=d.port))
        self.refused("Couldn't delete route 1", "route", "delete", "1", port=d.port)
        self.refused("Route 1 to", "route", "delete", "99", port=d.port)
        for i in range(20):
            code, out = tool("route", "send", str(gpx), port=d.port)
            if code:
                break
        self.assertRegex(out, r"The device holds \d+ routes: delete one first")
        write_gpx(gpx, [])
        self.refused("no track or route", "route", "send", str(gpx), port=d.port)

    def test_language_pack(self):
        d = self.device()
        self.assertEqual(self.ok("lang", "info", port=d.port), "no pack: English\n")
        self.assertRegex(self.ok("lang", "put", "pl", port=d.port), r"Polski \(pl\), \d+ texts")
        self.assertIn("no pack", self.ok("lang", "delete", port=d.port))
        bad = self.tmp / "bad.bin"
        bad.write_bytes(b"not a pack" * 100)
        self.refused("error:", "lang", "put", str(bad), port=d.port)
        self.refused("no po/xx.po", "lang", "put", "xx", port=d.port)

    def test_screenshot(self):
        d = self.device()
        png = self.tmp / "s.png"
        self.assertIn("128x64 OLED", self.ok("screenshot", "-o", str(png), "--scale", "2", port=d.port))
        from PIL import Image
        img = Image.open(png).convert("L")
        self.assertEqual(img.size, (256, 128))
        lit = sum(p > 128 for p in img.tobytes()) / (256 * 128)
        self.assertTrue(0.01 < lit < 0.9, lit)

    # The live trail and the saved ones, read point by point.
    def test_trail_export(self):
        d = self.device()
        self.refused("No trails on the device", "trail", port=d.port)
        with companion.Companion(d.port) as dev:
            cli = companion.Cli(dev)
            for t in TRAILS:
                companion.trail_put(dev, t["secs"], t["points"])
            with self.assertRaises(companion.DeviceError) as full:   # both places taken
                companion.trail_put(dev, 1, TRAILS[0]["points"])
            self.assertEqual(full.exception.code, 3)
        saved = self.tmp / "s.gpx"   # none being recorded: the newest saved one
        self.assertIn("47 points", self.ok("trail", "-o", str(saved), port=d.port))
        text = saved.read_text()
        self.assertEqual(text.count("<trkseg>"), 2)
        self.assertEqual((text.count("<trkpt"), text.count("<ele>")), (47, 46))
        self.assertIn("<time>2026-09-21T14:13:20Z</time>", text)
        pts, _ = route.read_gpx(saved)
        self.assertEqual([(round(a * 1e6), round(b * 1e6)) for a, b, *_ in pts], [tuple(p[:2]) for p in TRAILS[0]["points"]])

        trail = self.walk(d)
        out = self.tmp / "t.gpx"
        self.ok("trail", "-o", str(out), port=d.port)
        self.check_walk(out, trail)
        said = self.ok("trail", "list", port=d.port)
        self.assertRegex(said, r"(?s)^live .* 4 points.*\nsaved .* 1:01 h  47 points\nsaved2 .* 111 m  0:01 h  2 points")
        self.ok("trail", "saved2", "-o", str(out), port=d.port)
        self.assertEqual(out.read_text().count("<trkpt"), 2)

    def walk(self, d):
        """A short trail recorded, a waypoint beside it; its points."""
        with companion.Companion(d.port) as dev:
            cli = companion.Cli(dev)
            cli.put("trail on")
            for i in range(4):
                cli.put(f"fakegps {50 + i * 0.002:.4f},{20 + i % 2 * 0.003},{200 + i}")
                time.sleep(1.3)   # one sample a second
            cli.put("trail off")
            n = int(cli.get("trail").split(",")[1])
            self.assertEqual(n, 4)
            trail = [tuple(map(float, cli.get(f"trail at {i}").split(",")[:2])) for i in range(n)]
            cli.put("set wpt.1 50.100000,19.900000 A & B")
        return trail

    def check_walk(self, gpx, trail):
        pts, _ = route.read_gpx(gpx)
        self.assertEqual([p[:2] for p in pts], trail)
        self.assertEqual([(w["name"], w["lat"]) for w in config.gpx_waypoints(gpx)], [("A & B", 50.1)])

    # The GPX the device sends on its own, from its menu as a person does it:
    # what the script waits for with older firmware.
    def test_trail_sent_by_the_device(self):
        d = self.device()
        trail = self.walk(d)
        out = self.tmp / "t.gpx"
        code = ("import argparse, sys; sys.path.insert(0, sys.argv[1]); import trail; "
                "trail.capture(sys.argv[2], argparse.Namespace(timeout=20, out=sys.argv[3]))")
        cap = subprocess.Popen([sys.executable, "-c", code, str(ROOT / "tools/solo"), d.port, str(out)],
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        time.sleep(1.5)
        # Trail > hold Enter > Trail file... (above Settings..., the last) > Export (live) (after Save trail)
        wire = lambda c: (os.write(d._proc.stdin.fileno(), b"<" + struct.pack("<H", 1 + len(c)) + bytes([66]) + c.encode()), time.sleep(0.3))
        for c in ("open trail", "key menu", "key up", "key up", "key enter", "key down", "key enter"):
            wire(c)
        said = cap.communicate(timeout=30)[0]
        self.assertEqual(cap.returncode, 0, said)
        self.check_walk(out, trail)


# The menus (`tools/solo` by itself) in a terminal of their own: keys in, what
# the screen shows out. app.py's frames are whole lines, each put in its place.
    def test_chats_and_clock(self):
        d = self.device(filled=True)
        self.assertEqual(tool("chats", port=d.port), (0, "No conversations yet.\n"))
        code, said = tool("send", "rodzina", "Idę", "na Turbacz", port=d.port)
        self.assertEqual((code, said), (0, "Sent to Rodzina (channel).\n"))
        self.assertRegex(tool("chats", port=d.port)[1], r"^ch \d +Rodzina +1 ")
        self.assertRegex(tool("chats", "Rodzina", port=d.port)[1], "Me: Idę na Turbacz")
        code, said = tool("send", "Rodz", "nie tam", port=d.port)   # never to a guess
        self.assertNotEqual(code, 0)
        self.assertRegex(said, "No Rodz on the device. Is it Rodzina")
        code, said = tool("clock", "--set", "--zone", port=d.port)
        self.assertEqual(code, 0, said)
        self.assertRegex(said, "on time")
        self.assertEqual(said.splitlines()[-1], f"Time zone: {companion.zone_name(companion.zone_here())}")


class Terminal:
    KEYS = {"up": "\x1b[A", "down": "\x1b[B", "right": "\x1b[C", "left": "\x1b[D", "enter": "\r", "esc": "\x1b", "del": "\x1b[3~", "end": "\x1b[F"}
    LINE = re.compile(r"\x1b\[2J|\x1b\[(\d+);1H(.*?)(?=\x1b\[\d+;\d+H|\x1b\[\?|\x1b\[2J|$)", re.S)

    def __init__(self, *args, size=(110, 40), cwd=None, env=None):
        self.pid, self.fd = pty.fork()
        if not self.pid:
            os.chdir(cwd or ROOT)
            env = {**{k: v for k, v in os.environ.items() if k not in ("COLUMNS", "LINES", "NO_COLOR")}, "TERM": "xterm-256color", "SOLO_PORTS": "", **(env or {})}
            time.sleep(0.1)   # the size is set first
            os.execve(sys.executable, [sys.executable, SOLO, *args], env)
        fcntl.ioctl(self.fd, termios.TIOCSWINSZ, struct.pack("HHHH", size[1], size[0], 0, 0))
        self.raw, self.rows, self.status = "", {}, None
        self.letters = codecs.getincrementaldecoder("utf-8")("replace")   # one may be cut between two reads

    def read(self):
        if select.select([self.fd], [], [], 0.05)[0]:
            try:
                data = os.read(self.fd, 1 << 16)
            except OSError:
                data = b""
            self.raw += self.letters.decode(data)
            if not data:   # it ended
                self.status = os.waitpid(self.pid, 0)[1] if self.status is None else self.status
        done = self.raw.rfind("\x1b[?2026l")   # whole frames only
        for m in self.LINE.finditer(self.raw[:max(done, 0)]):
            if m[1]:
                self.rows[int(m[1])] = draw.ESC.sub("", m[2])
            else:
                self.rows = {}
        self.raw = self.raw[done:] if done >= 0 and self.status is None else self.raw

    @property
    def text(self):
        return "\n".join(self.rows.get(i, "") for i in range(1, 60)).rstrip()

    def wait(self, says, timeout=20):
        end = time.time() + timeout
        while time.time() < end:
            self.read()
            if re.search(says, self.text):
                return self.text
            if self.status is not None:
                break
        raise AssertionError(f"never {says!r}; the screen, exit {self.status}:\n{self.text}\n{draw.ESC.sub('', self.raw)[-2000:]}")

    def keys(self, *keys):
        for k in keys:
            os.write(self.fd, self.KEYS.get(k, k).encode())
            time.sleep(0.12)   # Esc by itself is told by nothing coming after it

    def choose(self, label):
        """Down to the row beginning with `label` (the bar beside it), and Enter."""
        self.wait(rf"{re.escape(label)}|[^↑]↓")   # or further down a longer list
        for _ in range(60):
            if re.search(rf"▌ +{re.escape(label)}", self.text):
                return self.keys("enter")
            was, end = self.text, time.time() + 5
            self.keys("down")
            while self.text == was and time.time() < end:
                self.read()
        raise AssertionError(f"no row {label!r}:\n{self.text}")

    def close(self):
        if self.fd is None:
            return
        if self.status is None:
            os.kill(self.pid, 9)
            self.status = os.waitpid(self.pid, 0)[1]
        os.close(self.fd)
        self.fd = None


class OneFile(ToolsTest):
    """tools/onefile.py's solo.py, away from the repository and with nothing installed."""

    def test_it_runs_alone(self):
        f = self.tmp / "solo.py"
        subprocess.run([sys.executable, str(ROOT / "tools/onefile.py"), "-o", str(f), "--version", "v9.8"], check=True, capture_output=True)
        for other in ("json.py", "config.py"):   # what may lie in Downloads
            (self.tmp / other).write_text("raise SystemExit('not this one')")

        def solo(*args, python=("-S", "-E")):   # -S: no site-packages, so no pyserial but its own
            r = subprocess.run([sys.executable, *python, str(f), *args], capture_output=True, text=True, timeout=100, cwd=self.tmp)
            self.assertNotIn("Traceback", r.stderr)
            return r.returncode, r.stdout + r.stderr
        self.assertEqual(solo("--version"), (0, "Solo v9.8\n"))
        self.assertNotIn("tools/", solo("--help")[1])
        code, out = solo("sim", "oled")
        self.assertEqual(code, 1)
        self.assertIn("git clone", out)
        for port, needs in (("ble", "uv run solo.py"), ("/dev/none", "error|No such")):
            code, out = solo("--port", port, "chats")
            self.assertEqual(code, 1)
            self.assertRegex(out, needs)
        d = self.device(filled=True)
        self.assertRegex(solo("--port", d.port, "lang", "put", "pl")[1], r"Polski \(pl\), \d+ texts")
        self.assertRegex(solo("--port", d.port, "lang", "put", "xx")[1], "No xx pack in here; there are: .*pl")
        self.assertEqual(solo("--port", d.port, "trail", "saved")[0], 0)
        self.assertEqual(solo("--port", d.port, "screenshot")[0], 0)
        for made in ("trail_*.gpx", "screenshot_*.png"):   # beside it, there's no tools/
            self.assertEqual(len(list(self.tmp.glob(made))), 1, made)
        (self.tmp / "e.json").write_text(json.dumps({"format": config.FORMAT, "version": 2, "encrypted": {"data": ""}}))
        for needs in (("backup", "-e", "x.json"), ("restore", "e.json")):   # before any password
            self.assertIn("needs one more package, cryptography: run it with uv (uv run solo.py)", solo("--port", d.port, *needs)[1])

class Menus(ToolsTest):
    def open(self, d, **kw):
        t = Terminal("--port", d.port, cwd=self.tmp, **kw)
        self.addCleanup(t.close)
        return t

    def ask(self, d, cmd):
        with companion.Companion(d.port) as dev:
            return companion.Cli(dev).run(cmd)

    # Every entry of Home opened and left again, wide and narrow, with colours and without.
    def test_every_screen_opens(self):
        def one(kw):
            d = self.device(filled=True)
            t = self.open(d, **kw)
            t.wait("Settings +every")
            for name, says in (("Chats", "No conversations"), ("Clock", "Set the time from"), ("Settings", "Name & radio"), ("Home pages", "☑ Messages"), ("Quick messages", "Cześć, to ja"),
                               ("Melodies", "3 notes, 150 BPM"), ("Battery curve", "built-in"), ("Language", "Polski"),
                               ("Nodes", "Kontakt 3 ł"), ("Trails", "47 points"), ("Routes", "No routes"), ("Waypoints", "Dom"),
                               ("Save a backup", "With a password"), ("Restore a backup", "a path"), ("Live screen", "Q back"),
                               ("Console", "Any command"), ("Open a GPX", "a path")):
                t.choose(name)
                t.wait(says)
                t.keys("q" if name == "Live screen" else "enter" if name == "Battery curve" else "esc")
                t.wait("Q quit")
            t.keys("q")
            end = time.time() + 5
            while t.status is None and time.time() < end:
                t.read()
            self.assertEqual(t.status, 0)
        with ThreadPoolExecutor(3) as ex:
            list(ex.map(one, ({}, {"size": (80, 24), "env": {"COLORTERM": "truecolor"}}, {"size": (60, 20), "env": {"NO_COLOR": "1"}})))

    def test_settings(self):
        d = self.device()
        t = self.open(d)
        t.choose("Settings")
        t.wait("Advanced radio")
        t.keys("/")
        t.wait("Find a setting")
        t.keys(*"units.imp", "enter")
        t.wait("Imperial units +off")
        t.keys("enter")   # a switch: over at once
        t.wait("Imperial units +on")
        t.keys("esc")
        t.wait("/ find")
        t.choose("Name & radio")
        t.wait("Settings › Name")
        t.choose("Name")
        t.wait("of 31 bytes")
        t.keys("\x15", *"Żółw", "enter")
        t.wait(r"Name +Żółw")
        t.keys("down", "enter", "\x15", *"1,2", "enter")
        t.wait("rror")   # the device's refusal, said; the old value kept
        t.keys("enter", "esc")
        t.wait("/ find")
        t.choose("Display & power")
        t.wait("Settings › Display")
        t.choose("Screen off after")
        t.wait("Enter choose")
        t.choose("30 s")
        t.wait(r"Screen off after +30 s")
        t.close()
        self.assertEqual(self.ask(d, "get name"), "> Żółw")
        self.assertEqual(self.ask(d, "get units.imperial").lower(), "> on")
        self.assertEqual(self.ask(d, "get display.off"), "> 30 s")

    def test_backup_there_and_back(self):
        d = self.device(filled=True)
        t = self.open(d)
        t.choose("Save a backup")
        t.choose("With a password")
        t.wait("Backup password")
        t.keys(*"abc", "enter")
        t.wait("Again")
        t.keys(*"abc", "enter")
        t.wait("Saved solo-backup", 60)
        t.keys("enter")
        f, = self.tmp.glob("solo-backup*.json")
        self.assertIn("key", config.unseal(json.loads(f.read_text(encoding="utf-8"))["encrypted"], "abc"))
        self.ask(d, "set msg.1 inna")
        t.choose("Restore a backup")
        t.wait("a path")
        t.keys(f"\x1b[200~{f}\x1b[201~")   # dropped on the window
        t.wait("Backup password")
        t.keys(*"abc", "enter")
        t.wait("☐ The identity key")
        t.keys("enter")
        t.wait(r"Done: \d+ put back\.", 60)
        t.close()
        self.assertEqual(self.ask(d, "get msg.1"), "> Cześć, to ja")

    def test_a_route_and_its_picture(self):
        d = self.device()
        gpx = self.tmp / "moja trasa.gpx"
        write_gpx(gpx, ROUTE, name="Szlak")
        t = self.open(d)
        t.choose("Trails")
        t.wait("No trails on the device")
        t.keys("esc")
        t.choose("Routes")
        t.wait("No routes")
        t.keys("\x1b[200~" + str(gpx).replace(" ", "\\ ") + "\x1b[201~")   # its spaces as a terminal pastes them
        self.assertRegex(t.wait("41 points"), "[\u2801-\u28ff]{2}")
        self.assertRegex(t.text, r"240 m[^\n]*[▁-█]")
        t.keys("+", "left", "0", "enter")
        t.wait("Sent as route 1")
        t.keys("enter")
        t.choose("1  Szlak")
        t.wait("Routes › Szlak")
        t.close()
        with companion.Companion(d.port) as dev:
            self.assertEqual(route.dev_read(dev, 0), ROUTE)

    # Trimmed, a point taken out, one moved and all of it back; then what is left is what the device gets.
    def test_the_route_editor(self):
        d = self.device()
        gpx = self.tmp / "szlak.gpx"
        write_gpx(gpx, ROUTE, name="Szlak")
        t = self.open(d)
        t.choose("Routes")
        t.wait("No routes")
        t.keys(f"\x1b[200~{gpx}\x1b[201~")
        t.wait("Point 1 of 41")
        t.keys("right", "right", "[")
        t.wait("Point 1 of 39")
        t.keys("right", "del")
        t.wait("38 points")
        t.keys("m", "up", "up", "right")
        t.wait("move the point")
        t.keys("esc")   # the move put back
        t.wait("Del remove")
        t.keys("u")     # and the point
        t.wait("39 points")
        t.keys("m", "up", "enter", "end", "left", "]")
        t.wait("Point 38 of 38")
        t.keys("enter")
        t.wait("Sent as route 1")
        t.close()
        with companion.Companion(d.port) as dev:
            got = route.dev_read(dev, 0)
        want = ROUTE[2:-1]
        self.assertEqual(len(got), len(want))
        self.assertEqual([g[0] > w[0] for g, w in zip(got, want)], [False, True] + [False] * 36)   # the moved one, north of where it was
        self.assertEqual(got[2:], want[2:])

    def test_a_melody_written(self):
        d = self.device()
        t = self.open(d)
        t.choose("Melodies")
        t.choose("Melody 1")
        t.wait("0 of 32 notes")
        t.keys("c", "e", "1", "g", "p", "3", "up", "left", "del", "u", "t")
        t.wait("4 of 32 notes")
        t.keys("enter")
        t.wait("Melody 1 +4 notes")
        t.choose("Melody 1")
        t.wait("4 of 32 notes")
        t.keys("a", "esc")
        t.wait("Leave melody 1")
        t.keys("esc")
        t.wait("RTTTL")
        t.keys("esc", "down", "enter")
        t.wait("Melody 1 +4 notes")
        t.close()
        with companion.Companion(d.port) as dev:
            _, notes = config.get_melody(companion.Cli(dev), 1)
        self.assertEqual([(config.LETTERS[n["p"]], 4 << n["d"]) for n in notes][:3], [("c", 8), ("e", 8), ("g", 4)])

    def test_chats(self):
        d = self.device(filled=True)
        t = self.open(d)
        t.choose("Chats")
        t.wait("No conversations")
        t.keys("n")
        t.choose("◇ Rodzina")
        t.wait("Chats › Rodzina")
        t.keys(*"Będę o 18", "enter")
        t.wait("Będę o 18 +▐")
        t.keys(*("x" * 141), "enter")
        t.wait("Not sent: too long")
        t.keys("\x15", "esc")
        t.wait("Rodzina +[0-9]{2}:[0-9]{2}")
        t.close()
        rodzina = next(i for i in range(8) if self.ask(d, f"hist ch {i} 0") != "> 0|none")
        self.assertRegex(self.ask(d, f"hist ch {rodzina} 0"), r"\|Me: Będę o 18$")

    # The keys go to the device, and its screen comes back.
    def test_live_screen(self):
        d = self.device()
        t = self.open(d, size=(140, 44))
        t.choose("Live screen")
        t.wait("Q back")
        time.sleep(3)   # past the start-up picture
        t.keys("m")
        t.wait("█{40}")   # the menu's chosen row, a bar across

    # The simulated devices: started from the menus, driven, kept, started as new.
    def test_a_device_tried(self):
        home = Path(self.folder())
        t = self.open(self.device(), size=(140, 44), env={"SOLO_SIM_FOLDER": str(home)})
        t.choose("Try a device")
        t.wait("128 x 64")
        t.keys("down")
        t.wait("Heltec V3")
        t.keys("enter")   # its button drives it, or the arrows
        t.wait("Space click", 60)
        time.sleep(3)
        t.keys(" ", "enter")
        t.wait("B arrow keys")
        t.keys("b")
        t.wait("B its button")
        t.keys("q")
        t.choose("Console")
        t.wait("Any command")
        t.keys(*"set name Próba", "enter", *"get name", "enter")
        t.wait("> Próba")
        t.keys("esc")
        t.wait("■ Próba")
        self.assertTrue((home / "button/sim_data").is_dir())
        t.choose("Try a device")
        t.wait("running")
        t.choose('E-ink 2.13"')
        t.wait("⣿{30}", 60)   # paper
        t.keys("q")
        t.wait("Q quit")
        self.assertNotIn("Próba", t.text)
        t.choose("Try a device")
        t.keys("up", "up", "up", "up", "up", "enter")
        t.wait("■ Próba", 60)   # as it was left
        t.keys("q")
        t.choose("Try a device")
        t.keys("n")
        t.wait("start as a new device")
        t.keys("down", "enter")
        t.wait("Space click", 60)
        self.assertNotIn("Próba", t.text)

    # The L2: its screen touched with the mouse.
    def test_a_touch_screen_tried(self):
        t = self.open(self.device(), size=(170, 56), env={"SOLO_SIM_FOLDER": self.folder(), "COLORTERM": "truecolor"})
        t.choose("Try a device")
        t.choose("Colour touch screen")
        t.wait("Mouse tap, drag", 60)
        time.sleep(3.5)   # its splash
        for up in "Mm":   # down and up on the clock, in the middle of it: its page
            os.write(t.fd, f"\x1b[<0;85;22{up}".encode())
            time.sleep(0.2)
        time.sleep(1)
        t.keys("q")
        t.choose("Console")
        t.wait("Any command")
        t.keys(*"ui", "enter")
        t.wait(r"> clock\|")

    def test_a_tried_device_that_goes_down(self):
        t = self.open(self.device(), size=(140, 44), env={"SOLO_SIM_FOLDER": self.folder()})
        t.choose("Try a device")
        t.keys("enter")
        t.wait("Q back", 60)
        t.keys("q")
        t.wait("■ ")
        out = subprocess.run(["pgrep", "-P", str(t.pid)], capture_output=True, text=True).stdout.split()
        self.assertEqual(len(out), 1)
        os.kill(int(out[0]), 11)
        t.wait("simulated device went down", 30)
        t.keys("enter")
        t.wait("Q quit")

    def test_the_device_pulled_out(self):
        d = self.device()
        t = self.open(d)
        t.choose("Console")
        t.wait("Any command")
        t.keys(*"ver", "enter")
        t.wait("Build:")
        d.close()
        t.keys(*"ver", "enter", "esc")
        t.wait("no device", 30)
        self.assertIsNone(t.status)


class Parts(unittest.TestCase):
    def test_places_as_maps_copy_them(self):
        for text, want in {"50.06143, 19.93658 Rynek": (50.06143, 19.93658, "Rynek"), "50,06143 19,93658": (50.06143, 19.93658, ""),
                           "50,06143; 19,93658 Dom": (50.06143, 19.93658, "Dom"), "50.5 N 19.5 W": (50.5, -19.5, ""),
                           "50°03'41.1\"N 19°56'11.7\"E Rynek Główny": (50.061417, 19.936583, "Rynek Główny"),
                           "19°56′11,7″E 50°03′41,1″S": (-50.061417, 19.936583, ""), "50.1 19.9 Ewa": (50.1, 19.9, "Ewa"),
                           "50.1, 19.9 Nowy Targ": (50.1, 19.9, "Nowy Targ"), "50,19": (50.0, 19.0, ""), "50.1 19.9 2 stawy": (50.1, 19.9, "2 stawy"),
                           "91, 0": None, "Rynek": None, "50°N 19°N": None}.items():
            got = config.coordinates(text)
            self.assertEqual(got and (round(got[0], 6), round(got[1], 6), got[2]), want, text)

    def test_points_set_by_hand_stay(self):
        pts = [(50 + i * 1e-3, 20.0, None) for i in range(20)]   # a straight line: any could go
        kept, _ = route.pick_points(pts, 4, route.rank_points(pts), {7, 11})
        self.assertEqual(kept, [0, 7, 11, 19])
        f = Path(tempfile.mkdtemp()) / "a.gpx"
        f.write_text(route.gpx(ROUTE, "Żółty & <las>"), encoding="utf-8")
        self.assertEqual(route.read_gpx(f), (ROUTE, "Żółty & <las>"))

    # A cable pulled in the middle of a backup: the device waited for, and on from the same step.
    def test_steps_go_on_after_the_device_went(self):
        done, tries = [], []

        class Dev:
            def reopen(self):
                tries.append(1)
                if len(tries) < 2:
                    raise OSError("not there yet")

            def ask(self, *a, **kw):
                return bytes([companion.RESP_DEVICE_INFO, 14]).ljust(90, b"\0")

        def second():
            if not tries:
                raise OSError("gone")
            done.append("second")
        config.run_steps([("first", lambda: done.append("first")), ("second", second), ("third", lambda: done.append("third"))], Dev())
        self.assertEqual((done, len(tries)), (["first", "second", "third"], 2))

    # An ESP32 before 2.6 cut a full frame's last three bytes over Bluetooth: the point there is asked for again.
    def test_a_route_from_cut_frames(self):
        raw = [struct.pack("<iih", round(a * 1e6), round(b * 1e6), e) for a, b, e in ROUTE]

        class Dev:
            def ask(self, payload, code):
                at = struct.unpack_from("<H", payload, 3)[0]
                some = raw[at:at + 17]
                return (bytes([code, route.READ, 0, payload[3], payload[4], len(some)]) + b"".join(some))[:173]
        self.assertEqual(route.dev_read(Dev(), 0), ROUTE)

    # The Bluetooth link on a made-up library: a frame a notification, and a drop said as a port's is.
    def test_bluetooth(self):
        clients = []

        class Client:
            def __init__(self, dev, disconnected_callback):
                self.gone, self.is_connected = disconnected_callback, False
                clients.append(self)

            async def connect(self):
                self.is_connected = True

            async def disconnect(self):
                self.is_connected = False

            async def start_notify(self, _, fn):
                self.fn = fn

            async def write_gatt_char(self, _, data, response):
                self.fn(None, bytearray([0x80, 1]))   # a push first
                self.fn(None, bytearray([companion.RESP_CLI_REPLY]) + b"> " + data[1:])

        class Scanner:
            @staticmethod
            async def discover(_, return_adv):
                solo = lambda a, n, r: (types.SimpleNamespace(address=a, name=n), types.SimpleNamespace(service_uuids=[ble.SERVICE], local_name=n, rssi=r))
                other = (types.SimpleNamespace(address="X", name="TV"), types.SimpleNamespace(service_uuids=[], local_name="TV", rssi=-10))
                return {"A": solo("A", "MeshCore-a", -80), "B": solo("B", "MeshCore-b", -60), "X": other}
        was = sys.modules.get("bleak")
        sys.modules["bleak"] = types.SimpleNamespace(BleakScanner=Scanner, BleakClient=Client)
        try:
            self.assertEqual([d[1] for d in ble.scan()], ["MeshCore-b", "MeshCore-a"])
            with self.assertRaisesRegex(SystemExit, "More than one"):
                ble._seen.clear() or ble.Ble("ble")
            dev = ble.Ble("ble:core-b")
            self.assertEqual(companion.Cli(dev).run("ver"), "> ver")
            clients[-1].is_connected = False
            clients[-1].gone(None)
            for _ in range(2):   # said each time, not once
                with self.assertRaises(companion.PORT_GONE):
                    companion.Cli(dev).run("ver")
            dev.reopen()
            self.assertEqual((companion.Cli(dev).run("ver"), dev.port), ("> ver", "ble:B"))
            dev.close()
        finally:
            sys.modules.pop("bleak") if was is None else sys.modules.update(bleak=was)

    def test_a_melody_as_a_wav(self):
        import io
        import wave
        with wave.open(io.BytesIO(sound.wav(120, [{"p": 6, "o": 4, "d": 0}, {"p": 0, "o": 4, "d": 1}]))) as w:
            self.assertAlmostEqual(w.getnframes() / w.getframerate(), 0.75, places=3)
            pcm = w.readframes(w.getframerate() // 4)
        self.assertAlmostEqual(sum(a < 128 <= b for a, b in zip(pcm, pcm[1:])) * 4, 440, delta=8)

    def test_messages_side_by_side(self):
        v = {"kind": "ch", "id": "0", "name": "Public"}
        out = [draw.ESC.sub("", s) for s in chats.lines(v, [{"ts": 0, "out": False, "ack": 0, "text": "Ania: " + "słowo " * 20},
                                                           {"ts": 0, "out": True, "ack": 2, "text": "Me: Tak"}], 40)]
        self.assertEqual(out[0].split(), ["▌", "Ania"])
        self.assertTrue(all(draw.width(s) <= 40 for s in out), out)
        self.assertRegex(out[-1], r"^ {10,}repeated ✓ ▐$")


def block(number, hz=100_000_000, shift=2, gap=False, data=None):
    return radio.HEAD.pack(0x3E, radio.SIZE - 3, 0x7A, shift | (0x80 if gap else 0), number, hz) + (data or bytes(range(256)) * 4)


class Samples(unittest.TestCase):
    """The receiver's samples on their way: taken apart, scaled, heard."""

    def test_taken_apart(self):
        reply = b">\x04\x00\x1dabc"
        line = b"log text\r\n" + block(1) + reply + block(2, shift=8, gap=True) + block(3)
        for cut in (1, 7, 1000, len(line)):   # however it comes
            sp, got = radio.Splitter(), []
            for i in range(0, len(line), cut):
                got += sp.feed(line[i:i + cut])
            self.assertEqual([x if isinstance(x, bytes) else (x.number, x.shift, x.gap, x.hz) for x in got],
                             [(1, 2, False, 100_000_000), b"\x1dabc", (2, 8, True, 100_000_000), (3, 2, False, 100_000_000)])
            self.assertEqual(got[0].data, bytes(range(256)) * 4)

    def test_bytes_lost(self):
        sp = radio.Splitter()
        got = sp.feed(block(1) + block(2)[:500] + block(3) + block(4)[300:] + block(5) + b">\x03\x00\x1dok" + block(6))
        self.assertEqual([x if isinstance(x, bytes) else x.number for x in got if isinstance(x, bytes) or x.number in range(1, 7)], [1, 3, 5, b"\x1dok", 6])

    def test_one_scale_for_all(self):
        sc = radio.Scale()
        b = lambda shift, hz=1: radio.Block(shift, False, 0, hz, bytes([0, 64, 192, 127]) * 256)
        self.assertEqual(sc.bytes(b(2))[:4], bytes([128, 192, 64, 255]))
        self.assertEqual(sc.bytes(b(4))[:4], bytes([128, 192, 64, 255]))   # louder: up at once
        self.assertEqual(sc.bytes(b(2))[:4], bytes([128, 144, 112, 160]))  # the quiet one keeps its proportion
        self.assertEqual(sc.bytes(b(2, hz=2))[:4], bytes([128, 192, 64, 255]))
        sc.bytes(b(6, hz=2))
        for _ in range(2 * sc.HOLD):
            last = sc.bytes(b(2, hz=2))
        self.assertEqual(last[:4], bytes([128, 192, 64, 255]))   # and down again after a while

    def test_frequencies(self):
        for s, hz in (("100.3", 100_300_000), ("100,3", 100_300_000), ("446006.25k", 446_006_250), ("145.5 MHz", 145_500_000), ("433920000", 433_920_000)):
            self.assertEqual(radio.mhz(s), hz)
        for s in ("", "x", "50", "1090", "1.2.3"):
            with self.assertRaises(ValueError):
                radio.mhz(s)

    @unittest.skipUnless(shutil.which("node"), "no node")
    def test_heard(self):
        """The page's own arithmetic: a 1 kHz tone sent each way comes out as 1 kHz, in the middle and beside it."""
        js = radiopage.DSP + """
        const out = {};
        for (const [mode, off, dev] of [["wfm", 0, 60000], ["nfm", 0, 3000], ["nfm", -80000, 3000], ["am", 45000, 0]]) {
          const d = new Demod(mode, off), s = new Spectrum(5), pcm = [];
          let ph = 0, db = null;
          for (let b = 0, t = 0; b < 480; b++) {
            const iq = new Float32Array(2 * PAIRS);
            for (let i = 0; i < PAIRS; i++, t++) {
              const tone = Math.sin(2 * Math.PI * 1000 * t / RATE), a = 0.1 * (dev ? 1 : 1 + 0.5 * tone);
              ph += 2 * Math.PI * (off + dev * tone) / RATE;
              iq[2 * i] = a * Math.cos(ph) + 1e-4 * (Math.random() - 0.5); iq[2 * i + 1] = a * Math.sin(ph) + 1e-4 * (Math.random() - 0.5);
            }
            db = s.push(iq) || db;
            pcm.push(...d.run(iq));
          }
          const tail = pcm.slice(-Math.floor(d.rate / 2)), at = (hz) => { let c = 0, q = 0; tail.forEach((v, i) => { c += v * Math.cos(2 * Math.PI * hz * i / d.rate); q += v * Math.sin(2 * Math.PI * hz * i / d.rate); }); return 2 * Math.hypot(c, q) / tail.length; };
          const all = Math.sqrt(2 * tail.reduce((a, v) => a + v * v, 0) / tail.length);
          out[mode + off] = { rate: pcm.length / (480 * PAIRS / RATE), tone: at(1000), all, off: (db.indexOf(Math.max(...db)) - BINS / 2) / BINS * RATE, above: above(db, off, 10000), beside: above(db, off ? 0 : 60000, 5000) };
        }
        out.flat = [0, 50e3, 100e3, 124e3].map((hz) => new Spectrum(1).flat[Math.round((hz / RATE + 0.5) * BINS)]);
        console.log(JSON.stringify(out));"""
        got = json.loads(subprocess.run(["node", "-"], input=js, capture_output=True, text=True, check=True, timeout=60).stdout)
        for v, measured in zip(got["flat"], (0, 3.35, 13, 17.2)):   # on an X2
            self.assertAlmostEqual(v, measured, delta=0.5)
        for name, rate, loud, off in (("wfm0", 50000, 0.65, 0), ("nfm0", 31250, 0.33, 0), ("nfm-80000", 31250, 0.33, -80000), ("am45000", 31250, 0.35, 45000)):
            g = got[name]
            self.assertAlmostEqual(g["rate"], rate, delta=60, msg=name)
            self.assertAlmostEqual(g["tone"], loud, delta=0.06, msg=name)
            self.assertLess(g["all"], g["tone"] * 1.03, name)   # that and nothing else
            self.assertLess(abs(g["off"] - off), 62000 if name == "wfm0" else 3500, name)
            self.assertGreater(g["above"], 20, name)
            if name != "wfm0":
                self.assertLess(g["beside"], 5, name)


class Receiver(ToolsTest):
    """The MeshPager X2's receiver on the computer (radio.py), its samples made up by the simulator."""

    def x2(self):
        return self.device(program=ROOT / ".pio/build/sim_device_l2/program", env={"SIM_BOARD": "x2"})

    def ask(self, d, cmd):
        with companion.Companion(d.port) as dev:
            return companion.Cli(dev).run(cmd)

    def until(self, true, what, timeout=10):
        end = time.time() + timeout
        while time.time() < end:
            if got := true():
                return got
            time.sleep(0.05)
        self.fail(what)

    def test_a_radio(self):
        d = self.x2()
        dev, _ = companion.connect(d.port)
        with dev:
            st = radio.Station(dev, "X2", 100_300_000, port=0)
            try:
                url = st.page.url
                get = lambda what, post=None: urllib.request.urlopen(urllib.request.Request(url + what, None if post is None else json.dumps(post).encode()), timeout=5).read()
                self.assertIn(b"<title>Solo radio</title>", get(""))
                with urllib.request.urlopen(url + "iq", timeout=5) as r:   # as the page takes them
                    seen = [struct.unpack("<BBHI", r.read(1032)[:8]) for _ in range(200)]
                self.assertEqual({x[3] for x in seen}, {100_300_000})
                self.assertEqual([x[2] - seen[0][2] & 0xFFFF for x in seen], list(range(200)))

                self.assertEqual(json.loads(get("tune", {"hz": 145_470_000}))["hz"], 145_470_000)
                self.until(lambda: self.hz(st) == 145_470_000, "never tuned")
                for bad in (("tune", {"hz": "x"}), ("record", {}), ("else", {}), ("tune", [])):
                    with self.assertRaises(urllib.error.HTTPError):
                        get(*bad)
                for other in (f"http://127.0.0.1:{st.page.port}/", f"http://127.0.0.1:{st.page.port}/x/state", url.replace("127.0.0.1", "localhost")):
                    with self.assertRaises(urllib.error.HTTPError):   # another page in the same browser
                        urllib.request.urlopen(other, timeout=5)

                with socket.create_connection(("127.0.0.1", st.rtl.port), 5) as s:   # as SDR++ does
                    self.assertEqual(s.recv(12, socket.MSG_WAITALL), b"RTL0" + struct.pack(">II", 5, 29))
                    for what, v in ((0x02, 2_400_000), (0x01, 446_000_000), (0x03, 1), (0x0D, 28)):
                        s.sendall(struct.pack(">BI", what, v))
                    since = time.time()
                    n = 0
                    while time.time() - since < 2:
                        n += len(s.recv(65536))
                    self.assertAlmostEqual(n / 2, 500_000, delta=100_000)
                    self.until(lambda: (self.hz(st), st.radio.gain) == (446_000_000, 13), "SDR++ didn't tune it")
                    self.assertRegex("\n".join(st.lines()), "446.000 MHz, gain 13[^$]*connected. It asks for 2.4 MHz")
                self.until(lambda: not st.rtl.client, "still connected")

                st.radio._ask("iq off")   # Back on the device
                self.until(lambda: not st.radio.on, "never noticed")
                self.assertIn("The device stopped it", json.loads(get("state"))["error"])
                get("tune", {})
                self.until(lambda: st.radio.on and not st.radio.error, "never came back")
            finally:
                st.close()
            self.assertEqual(st.radio.gaps, 0)
            self.assertRegex(companion.Cli(dev).run("iq"), "^> 0,")   # the port as it was, the device stopped
            self.assertTrue(companion.Cli(dev).get("get radio"))

    def hz(self, st):
        with radio.Tap(st.radio) as tap:
            got = tap.get(1)
        return got and got[-1].hz

    def test_recorded(self):
        d = self.x2()
        f = self.tmp / "a.wav"
        out = self.ok("radio", "446.0", "--record", str(f), "--seconds", "1.5", port=d.port)
        self.assertIn("without a gap", out)
        with wave.open(str(f)) as w:
            self.assertEqual(w.getparams()[:3], (2, 2, 250_000))
            self.assertAlmostEqual(w.getnframes() / 250_000, 1.5, delta=0.3)
            self.assertGreater(max(struct.unpack("<2000h", w.readframes(1000))), 20)
        self.refused("85 to 960 MHz", "radio", "50", port=d.port)
        self.refused("Can't write", "radio", "--record", str(self.tmp / "no/a.wav"), port=d.port)

    def test_the_program_killed(self):
        """What it left coming on the port is passed over; ten seconds on, the device stops."""
        d = self.x2()
        p = subprocess.Popen([sys.executable, SOLO, "--port", d.port, "radio", "--no-browser", "--rtl-tcp", "0"], stdout=subprocess.PIPE, text=True)
        self.assertIn("http://127.0.0.1:", p.stdout.readline())
        time.sleep(1)
        p.kill()
        p.wait()
        p.stdout.close()
        self.assertRegex(self.ask(d, "iq"), "^> 1,")
        self.assertEqual(self.ask(d, "iq off"), "OK")

    def test_a_device_without_it(self):
        self.refused("only the MeshPager X2", "radio", port=self.device().port)

    def test_from_the_menus(self):
        d = self.x2()
        t = Terminal("--port", d.port, cwd=self.tmp, env={"BROWSER": "true"})
        self.addCleanup(t.close)
        t.wait("Settings +every")
        t.choose("Radio")
        t.wait("http://127.0.0.1:")
        t.keys("r")
        t.wait("Recording [1-9]")
        t.keys("r")
        t.wait("Recorded")
        t.keys("esc")
        t.wait("Q quit")
        self.assertEqual(len(list(self.tmp.glob("solo_*Hz_IQ.wav"))), 1)
        t.choose("Clock")
        t.wait("Set the time from")


class Drawn(unittest.TestCase):
    def test_track_map(self):
        square = [[(50.0, 20.0, 100), (50.01, 20.0, 200), (50.01, 20.0156, 300), (50.0, 20.0156, 100)]]
        lines = draw.track_map(square, 60, 20, [(50.005, 20.0078, "Środek")])
        self.assertEqual((len(lines), {len(x) for x in lines[:-1]}), (20, {60}))
        self.assertRegex(lines[-1], r"├─+┤ 200 m +↑ N")
        text = "\n".join(lines)
        self.assertRegex(text, "◆ Środek")
        self.assertEqual((text.count("●"), text.count("■")), (1, 1))
        rows = [i for i, x in enumerate(lines) if re.search("[\u2801-\u28ff]", x)]
        cols = [m.start() for x in lines for m in re.finditer("[\u2801-\u28ff]", x)]
        self.assertAlmostEqual((max(cols) - min(cols)) / (max(rows) - min(rows)), 2, delta=0.25)   # square on the ground, square here

    def test_facts(self):
        seg = [(50 + i * 0.001, 20.0, 100 + (i % 2) * 2 + i * 10, 1_790_000_000 + i * 60) for i in range(11)]
        self.assertRegex(draw.facts([seg]), r"^1\.11 km   ↑ 100 m  ↓ 0 m  \(100–200 m\)   0:10 h  ⌀ 6\.7 km/h   11 points$")
        self.assertEqual(draw.facts([]), "no points")

    def test_profile(self):
        lines = draw.profile([(0, 0), (1, 100), (2, None), (3, 0)], 60, 8, "m")
        self.assertEqual(len(lines), 8)
        self.assertRegex(lines[0], "^100 m")
        self.assertRegex(lines[6], "^ +0 m")
        self.assertLess(max(map(len, lines)), 61)
        self.assertEqual(draw.profile([(0, None), (1, 5)], 60, 8, "m"), [])

    def test_text_cut_by_its_width(self):
        self.assertEqual(draw.clip("żółw", 4), "żółw")
        self.assertEqual(draw.clip("żółwie", 4), "żół…")
        self.assertEqual(draw.width("\x1b[1m山道\x1b[0m"), 4)
        self.assertEqual(draw.clean("a\x1b[2Jb\n"), "a [2Jb ")

    # A screen in characters, whatever the room: never wider than it.
    # A black-and-white panel larger than the window: thin lines stay, as greys.
    def test_paper_made_smaller(self):
        rgb = bytearray(b"\xff" * 400 * 300 * 3)
        for y in range(300):
            rgb[3 * (y * 400 + 201):3 * (y * 400 + 202)] = b"\0\0\0"
        lines = draw.screen(400, 300, bytes(rgb), 80, 30)
        self.assertEqual(len(lines), 30)
        self.assertTrue(all(any(c in "▌▐▘▝▀" for c in draw.ESC.sub("", x)) for x in lines), lines[:3])

    def test_screen_fits(self):
        for w, h in ((128, 64), (250, 122), (122, 250), (320, 240), (800, 480)):
            rgb = bytes((x * 7 + y * 3) % 256 for y in range(h) for x in range(w) for _ in range(3))
            for cols, rows in ((60, 16), (100, 30), (260, 70)):
                lines = draw.screen(w, h, rgb, cols, rows)
                self.assertLessEqual(len(lines), rows)
                self.assertTrue(all(0 < draw.width(x) <= cols for x in lines), (w, h, cols, rows))


# The pictures of the panels the sim isn't: a known picture packed as each
# panel's buffer is (MyMeshScreenshot.h), unpacked by the tool.
class RealPictures(unittest.TestCase):
    """image.py: which terminals show pictures, and when one goes out."""

    PIC = (4, 2, bytes(range(24)))

    def test_what_the_terminal_said(self):
        self.assertEqual(image.told("\x1b_Gi=31;OK\x1b\\\x1b[6;18;9t\x1b[?62;4;22cq"), (True, True, (9, 18), "q"))   # and a key typed
        self.assertEqual(image.told("\x1b[?64;14c"), (False, False, None, ""))
        self.assertEqual(image.told("\x1b_Gi=31;ENOTSUP:no\x1b\\\x1b[?1c"), (False, False, None, ""))

    def test_which_ones(self):
        def how(answer="", **env):
            r, w = os.pipe()
            os.write(w, answer.encode())
            out = open(os.devnull, "w")
            try:
                with mock.patch.dict(os.environ, {"TERM": "xterm-256color", **env}, clear=True), mock.patch.object(sys, "__stdout__", out):
                    return image.find(r)[0].how
            finally:
                os.close(r), os.close(w), out.close()
        self.assertEqual(how("\x1b_Gi=31;OK\x1b\\\x1b[?62c"), "kitty")
        self.assertEqual(how("\x1b[?62;4c", TERM_PROGRAM="iTerm.app"), "iterm")
        self.assertEqual(how("\x1b[?62;4c", TERM_PROGRAM="vscode"), "iterm")
        self.assertIsNone(how("\x1b[?1;2c", TERM_PROGRAM="vscode"))   # its pictures switched off
        self.assertIsNone(how("\x1b[?62;4c"))
        self.assertIsNone(how(""))   # no answer
        self.assertIsNone(how("\x1b_Gi=31;OK\x1b\\\x1b[?62c", TMUX="/tmp/x"))
        self.assertIsNone(how("\x1b_Gi=31;OK\x1b\\\x1b[?62c", SOLO_PICTURES="off"))
        self.assertEqual(how(SOLO_PICTURES="kitty"), "kitty")

    def test_its_shape(self):
        p = image.Pictures("kitty", (8, 16))
        self.assertEqual(p.fit(320, 240, 118, 36), (96, 36))
        self.assertEqual(p.fit(128, 64, 60, 40), (60, 15))

    def test_when_it_goes_out(self):
        for how, start in (("kitty", "\x1b_Ga=T"), ("iterm", "\x1b]1337;File=")):
            t, out = term.Term(), []
            t.pictures = image.Pictures(how)
            t.write, t.size = out.append, lambda: (40, 10)
            frame = lambda lines, pic: (out.clear(), t.frame(lines, picture=pic and (5, 2, 8, 2, pic)), out[0])[2]
            self.assertIn("\x1b[3;6H" + start, frame(["a"], self.PIC))
            self.assertNotIn(start, frame(["b"], self.PIC))                 # a line beside it
            self.assertIn(start, frame(["b", "", "left"], self.PIC))        # one it stands on
            self.assertIn(start, frame(["b", "", "left"], (4, 2, bytes(24))))   # another picture
            off = frame(["b", "", "left"], None)
            self.assertNotIn(start, off)
            self.assertIn("\x1b[2J", off)
            self.assertEqual("a=d" in off, how == "kitty")
            self.assertNotIn("a=d", frame(["c"], None))

    def test_a_late_answer_is_no_key(self):
        t = term.Term()
        t.raw = "\x1b_Gi=31;OK\x1b\\\x1b[6;18;9t\x1b[?62;4cq"
        self.assertEqual(t._next(), "q")

    def test_sent_whole(self):
        s = image.Pictures("kitty").show((200, 100, os.urandom(60000)), 25, 6)
        parts = re.findall(r"\x1b_G([^;]*);([^\x1b]*)\x1b\\", s)
        self.assertGreater(len(parts), 3)
        self.assertTrue(all(len(d) <= 4096 for _, d in parts))
        self.assertEqual([h[-3:] for h, _ in parts], ["m=1"] * (len(parts) - 1) + ["m=0"])
        self.assertEqual(base64.b64decode("".join(d for _, d in parts))[:8], b"\x89PNG\r\n\x1a\n")


class InAWindow(ToolsTest):
    """window.py: the menus drawn by Tk instead of a terminal."""

    def drive(self, d, touch):
        write_gpx(self.tmp / "walk.gpx", ROUTE)
        # No screen on a server: one that nobody sees.
        x = ["xvfb-run", "-a"] if sys.platform == "linux" and not os.environ.get("DISPLAY") and shutil.which("xvfb-run") else []
        r = subprocess.run([*x, sys.executable, str(ROOT / "test/tools/window_driver.py"), d.port, touch, str(self.tmp / "walk.gpx")],
                           capture_output=True, text=True, timeout=120)
        if r.returncode == 77:
            self.skipTest(r.stdout.strip())
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)

    def test_clicked_through(self):
        self.drive(self.device(filled=True), "no")

    def test_a_touch_screen(self):
        self.drive(self.device(program=ROOT / ".pio/build/sim_device_l2/program"), "yes")

    def test_a_line_taken_apart(self):
        with mock.patch.multiple(draw, STYLED=True, DEPTH=1 << 24):
            line = draw.paint(" ▌ ", (1, 2, 3)) + "Żółw  idzie " + draw.paint("███▌", (4, 5, 6), bold=True) + "e\u0301"
        self.assertEqual(window.runs(line), [(1, 1, "▌", (1, 2, 3), None, False), (3, 11, "Żółw  idzie", draw.WHITE, None, False),
                                             (15, 3, "███", (4, 5, 6), None, True), (18, 1, "▌", (4, 5, 6), None, True),
                                             (19, 1, "e\u0301", draw.WHITE, None, False)])

    def test_keys_to_click(self):
        self.assertEqual(window.hint_spots([("↑↓", "choose"), ("Enter", "open"), ("+ -", "zoom"), ("A-G", "a note"), ("C", "connect")], 9),
                         [(1, 9, 1, 1, "up"), (2, 9, 1, 1, "down"), (13, 9, 10, 1, "enter"), (26, 9, 1, 1, "+"), (28, 9, 1, 1, "-"), (50, 9, 9, 1, "c")])


class Pictures(unittest.TestCase):
    def check(self, w, h, kind, rot, buf):
        self.look(screenshot.to_image((kind, rot, w, h, bytes(buf))).convert("L"), w, h, rot)

    def look(self, img, w, h, rot):
        self.assertEqual(img.size, (w, h))
        for y in range(h):
            for x in range(w):
                self.assertEqual(img.getpixel((x, y)) > 128, self.ink(x, y), (x, y, rot))

    @staticmethod
    def ink(x, y):
        return (x * 7 + y * 3) % 11 < 4 or (x < 5 and y < 9)

    def test_eink_every_way_round(self):
        # The 2.13", the 4.2" (wider than tall), the T1's LCD: GxEPD2's drawPixel.
        for W, H, STRIDE in ((122, 250, 16), (400, 300, 50), (160, 80, 20)):
            for rot in range(4):
                w, h = (H, W) if rot & 1 else (W, H)
                buf = bytearray(STRIDE * H)
                for y in range(h):
                    for x in range(w):
                        if self.ink(x, y):
                            px, py = [(x, y), (W - 1 - y, x), (W - 1 - x, H - 1 - y), (y, H - 1 - x)][rot]
                            buf[px // 8 + py * STRIDE] |= 0x80 >> (px & 7)
                self.check(w, h, screenshot.DISPLAY_TYPE_EINK, rot, buf)
                self.assertEqual(screenshot._expected_buffer_size(w, h, screenshot.DISPLAY_TYPE_EINK, rot), len(buf))

    def test_sharp_every_way_round(self):
        W, H = 400, 240
        for rot in range(4):
            w, h = (H, W) if rot & 1 else (W, H)
            buf = bytearray(W // 8 * H)
            for y in range(h):
                for x in range(w):
                    if self.ink(x, y):
                        px, py = [(x, y), (W - 1 - y, x), (W - 1 - x, H - 1 - y), (y, H - 1 - x)][rot]
                        buf[px // 8 + py * (W // 8)] |= 1 << (px & 7)
            shot = (screenshot.DISPLAY_TYPE_SHARP, rot, W, H, bytes(buf))
            self.assertEqual(screenshot.to_rgb(shot)[:2], (w, h))
            self.look(screenshot.to_image(shot).convert("L"), w, h, rot)

    def test_oled(self):
        for h in (64, 128):
            buf = bytearray(128 * h // 8)
            for y in range(h):
                for x in range(128):
                    buf[y // 8 * 128 + x] |= self.ink(x, y) << (y & 7)
            self.check(128, h, screenshot.DISPLAY_TYPE_OLED, 0, buf)

    def test_colour_run_lengths(self):
        px = [0x1234] * 200 + [1, 2, 3, 3, 4] + list(range(300))
        out, i = bytearray(), 0
        while i < len(px):   # shotRleRow
            r = 1
            while i + r < len(px) and r < 128 and px[i + r] == px[i]:
                r += 1
            if r >= 2:
                out += bytes([127 + r]) + struct.pack("<H", px[i])
                i += r
                continue
            k = i + 1
            while k < len(px) and k - i < 128 and not (k + 1 < len(px) and px[k + 1] == px[k]):
                k += 1
            out += bytes([k - i - 1]) + struct.pack(f"<{k - i}H", *px[i:k])
            i = k
        self.assertEqual(companion.un_rle(bytes(out)), struct.pack(f"<{len(px)}H", *px))


# hwtest.py itself, its tests that need no board: in a few parts, at the same time.
class HwTest(ToolsTest):
    PARTS = [
        "identity,unknown-command,batch,radio,clock,optsall,settings,buzzer,pages,quick-messages,melodies,waypoints,routes,"
        "key-backup,scopes,storage-room,contacts-prune,lang-pack,screenshot,live-view,keys,gps-fake,app-start,contacts,channels,"
        "device-stats,tuning,other-params,settings-persist,time-zone",
        "history-scroll,screens",
        "screen-tour,compass",
        "route-walk",
        "route-loop,guide-switch",
        "trackback",
        "route-resume,chats",   # the messages back from the flash after the restart
    ]

    def test_hwtest(self):
        def part(names):
            d = self.device()
            if "chats" in names:
                with companion.Companion(d.port) as dev:
                    companion.Cli(dev).put("set messages.keep 500")
                    companion.Cli(dev).put("histfill 0 0 5")
            return names, tool("hwtest", "--only", names, "--out", self.folder(), port=d.port, timeout=240)
        with ThreadPoolExecutor(len(self.PARTS)) as ex:
            for names, (code, out) in ex.map(part, self.PARTS):
                with self.subTest(names):
                    self.assertEqual(code, 0, out)
                    self.assertNotIn("SKIP", out)


class BackupValidation(unittest.TestCase):
    def test_config_apply_steps_hostile_value_matrix(self):
        """Hostile JSON scalars/containers (309+ digit ints, lone UTF-16 surrogates, Unicode digits) must never crash or slip past config.apply_steps/unseal."""
        class SafeHostileCli:
            def __init__(self):
                self.sent = []
            def run(self, cmd):
                companion.cli_frame(cmd)
                if cmd.startswith("keys"):
                    return "display.off units.imperial bot.ch1.allowed contacts.favourite"
                if cmd in ("opts bot.ch1.allowed", "opts contacts.favourite"):
                    return "> Bot/CH1|Allowed|#list"
                if cmd.startswith("opts "):
                    return "> Display/Main|Lbl|on|on|off"
                if not cmd.startswith("get "):
                    self.sent.append(cmd)
                return "Error"
            def get(self, cmd):
                if cmd == "wpts":
                    return "0/32"
                if cmd == "get scopes":
                    return "hills"
                if cmd == "get contacts.favourite":
                    return "Alice"
                if cmd == "get bot.ch1.allowed":
                    return "ping"
                return ""
            def put(self, cmd):
                companion.cli_frame(cmd)
                self.sent.append(cmd)
                raise companion.DeviceError("refused", code=1)
        class SafeHostileDev:
            def __init__(self):
                self.asked = 0
            def ask(self, frame, expect):
                self.asked += 1
                raise companion.DeviceError("refused", code=1)

        hostile = [
            10 ** 308, 10 ** 309, -(10 ** 309), 10 ** 400, 10 ** 4000,
            10 ** 4300 - 1, 10 ** 4300,
            float("inf"), float("-inf"), float("nan"),
            None, True, False, "", "a\nb", "a\rb", "a\x00b", "\ud800", "\udfff", [], {},
        ]
        all_parts = {
            "key", "identity", "radio", "channels", "contacts", "scopes", "settings",
            "home", "messages", "melodies", "waypoints", "routes", "trails", "wifi",
            "battery", "rooms",
        }
        for val in hostile:
            doc = {
                "key": val,
                "identity": {"name": val, "pin": val, "tz": val, "ble": val, "lat": val, "lon": val, "adc": val},
                "radio": {"freq": val, "bw": val, "sf": val, "cr": val, "tx": val, "agc_reset": val, "txdelay": val, "direct_txdelay": val},
                "channels": [{"idx": val, "name": val, "secret": val}],
                "contacts": [val],
                "scopes": {"list": [val], "default": val, "channels": {"0": val}},
                "settings": {"units.imperial": val, "display.off": val, "bot.ch1.allowed": [val]},
                "home": {"pages": [val]},
                "messages": [val],
                "melodies": {"1": {"bpm": val, "notes": val}},
                "waypoints": [{"lat": val, "lon": val, "name": val}],
                "routes": [{"name": val, "flags": val, "points": [[val, val, val], [val, val, val]]}],
                "trails": [{"secs": val, "points": [[val, val, val, val, val]]}, {"secs": val, "points": []}],
                "wifi": [{"ssid": val, "pass": val}],
                "battery": {"curve": val},
                "rooms": [{"key": val, "pass": val}],
            }
            tally = {"ok": 0, "bad": 0}
            steps = config.apply_steps(
                SafeHostileDev(), SafeHostileCli(), doc, all_parts, tally, types.SimpleNamespace(), "board"
            )
            for lbl, fn in steps:
                lbl.encode("utf-8")
                fn()
            val_lbl = type(val).__name__ if isinstance(val, int) and abs(val) >= 10 ** 308 else repr(val)
            if val != "":
                self.assertEqual(tally["ok"], 0, f"Hostile value {val_lbl} unexpectedly succeeded: {tally}")
            self.assertGreater(tally["bad"], 0, f"Hostile value {val_lbl} produced zero refusals: {tally}")
            top_doc = {p: val for p in all_parts}
            tally2 = {"ok": 0, "bad": 0}
            steps2 = config.apply_steps(
                SafeHostileDev(), SafeHostileCli(), top_doc, all_parts, tally2, types.SimpleNamespace(), "board"
            )
            for _, fn in steps2:
                fn()
            self.assertEqual(tally2["ok"], 0, f"Hostile container {val_lbl} unexpectedly succeeded: {tally2}")
            self.assertGreater(tally2["bad"], 0, f"Hostile container {val_lbl} produced zero refusals: {tally2}")
            self.assertIsNone(config.unseal(
                {"format": "meshcore-solo-config", "sealed": True, "kdf": val, "cipher": val, "data": val}, "pw"
            ))
            # Provide valid algorithm headers so hostile iterations/salt/iv/data actually reach inner checks.
            b64_16 = base64.b64encode(b"x" * 16).decode()
            b64_12 = base64.b64encode(b"x" * 12).decode()
            self.assertIsNone(config.unseal(
                {"kdf": {"name": "PBKDF2", "hash": "SHA-256", "iterations": val, "salt": b64_16},
                 "cipher": {"name": "AES-GCM", "iv": b64_12}, "data": b64_16}, "pw"
            ))
            self.assertIsNone(config.unseal(
                {"kdf": {"name": "PBKDF2", "hash": "SHA-256", "iterations": 1, "salt": val},
                 "cipher": {"name": "AES-GCM", "iv": b64_12}, "data": b64_16}, "pw"
            ))
            self.assertIsNone(config.unseal(
                {"kdf": {"name": "PBKDF2", "hash": "SHA-256", "iterations": 1, "salt": b64_16},
                 "cipher": {"name": "AES-GCM", "iv": val}, "data": b64_16}, "pw"
            ))
            self.assertIsNone(config.unseal(
                {"kdf": {"name": "PBKDF2", "hash": "SHA-256", "iterations": 1, "salt": b64_16},
                 "cipher": {"name": "AES-GCM", "iv": b64_12}, "data": val}, "pw"
            ))

        cli_p = SafeHostileCli()
        dev_p = SafeHostileDev()
        ptally = {"ok": 0, "bad": 0}
        pdoc = {
            "channels": [
                {"idx": 1, "name": "\ud800", "secret": "11" * 16},
                {"idx": 2, "name": "WsHex", "secret": "11 " * 16},
                {"idx": 3, "name": "ZeroSec", "secret": "00" * 16},
                {"idx": 4, "name": "EmptySec", "secret": ""},
                {"idx": True, "name": "BoolIdx", "secret": "11" * 16},
                {"idx": 256, "name": "BigIdx", "secret": "11" * 16},
            ],
            "contacts": ["aa " * 35],
            "key": "ab\n" * 64,
            "scopes": {"list": ["bad\ud800"], "channels": {"\u00b2": "hills", "\u0661": "hills", "0": "a\ud800b"}},
            "settings": {"not.a.real.key": "1", "display.off": ["badlist"]},
            "routes": [
                {"name": "R", "flags": 10 ** 4000, "points": [[50000000, 20000000, 100], [50000100, 20000100, 100]]},
                {"name": "GeoLat", "flags": 0, "points": [[95000000, 20000000, 100], [50000100, 20000100, 100]]},
                {"name": "GeoLon", "flags": 0, "points": [[50000000, -181000000, 100], [50000100, 20000100, 100]]},
            ],
            "trails": [
                {"secs": 10, "points": [[91000000, 20000000, 1, 100, 1]]},
                {"secs": 10, "points": [[50000000, 185000000, 1, 100, 1]]},
            ],
            "melodies": {"1": {"bpm": 10 ** 4000, "notes": "22"}},
            "radio": {"tx": 10 ** 4000, "agc_reset": 10 ** 4000, "freq": 868.5, "bw": 125, "sf": 10 ** 4000, "cr": 5},
            "waypoints": [{"lat": 50.0, "lon": 20.0, "name": "wp\ud800"}],
            "wifi": [{"ssid": "x" * 33, "pass": "ok"}, {"ssid": "ok", "pass": "p" * 65}],
            "rooms": [{"key": "03414243GARBAGE", "pass": "pw"}, {"key": "03414243a", "pass": "pw"}],
        }
        for _, fn in config.apply_steps(dev_p, cli_p, pdoc, set(pdoc.keys()), ptally, types.SimpleNamespace(), "board"):
            fn()
        self.assertEqual(dev_p.asked, 0, "Hostile parity payload reached dev.ask()")
        self.assertEqual(cli_p.sent, [], f"Hostile parity payload reached cli.put(): {cli_p.sent}")
        self.assertEqual(ptally["ok"], 0)
        self.assertGreaterEqual(ptally["bad"], 26, f"Expected all hostile parity entries refused: {ptally}")

        # Pagination past page 20, skipping list_keys when settings aren't requested,
        # atomic scopes pre-check + bitmask list '+' before '-', and strict unseal() headers.
        class PagedCli:
            def __init__(self):
                self.cmds = []
            def run(self, cmd):
                self.cmds.append(cmd)
                if cmd == "keys":
                    return "k1 (more: keys 2)"
                if cmd.startswith("keys "):
                    pg = int(cmd.split()[1])
                    return f"k{pg} (more: keys {pg + 1})" if pg < 25 else f"k{pg}"
                return "Error"
            def get(self, cmd):
                return "hills" if cmd == "get scopes" else "ping"
            def put(self, cmd):
                self.cmds.append(cmd)
                raise companion.DeviceError("refused", code=1)
        pcli = PagedCli()
        keys25 = config.list_keys(pcli)
        self.assertEqual(len(keys25), 25)
        self.assertIn("k25", keys25)
        nkeys_cli = PagedCli()
        for _, fn in config.apply_steps(dev_p, nkeys_cli, {"messages": ["hi"]}, {"messages"}, {"ok": 0, "bad": 0}, types.SimpleNamespace(), "board"):
            fn()
        self.assertFalse(any(c.startswith("keys") for c in nkeys_cli.cmds))

        # Scopes pre-check rejects *, >23B, >8 before sending any '-'; bitmask list sends '+' before '-'.
        for bad_sc in (["*"], ["a" * 24], [f"s{i}" for i in range(9)]):
            scli = SafeHostileCli()
            stally = {"ok": 0, "bad": 0}
            for _, fn in config.apply_steps(dev_p, scli, {"scopes": {"list": bad_sc}}, {"scopes"}, stally, types.SimpleNamespace(), "board"):
                fn()
            self.assertEqual(scli.sent, [], f"Bad scope list mutated device: {bad_sc} -> {scli.sent}")
            self.assertEqual(stally["bad"], 1)
        bcli = SafeHostileCli()
        btally = {"ok": 0, "bad": 0}
        for _, fn in config.apply_steps(dev_p, bcli, {"settings": {"bot.ch1.allowed": ["badcmd"]}}, {"settings"}, btally, types.SimpleNamespace(), "board"):
            fn()
        self.assertEqual(bcli.sent, ["set bot.ch1.allowed +badcmd"])
        self.assertEqual(btally["bad"], 1)

        # Overlong contacts.* list entries (>40 UTF-8 bytes) reject BEFORE any '-' wipe command.
        for bad_item in ("A" * 41, "A" * 200):
            ccli = SafeHostileCli()
            ctally = {"ok": 0, "bad": 0}
            for _, fn in config.apply_steps(dev_p, ccli, {"settings": {"contacts.favourite": [bad_item]}}, {"settings"}, ctally, types.SimpleNamespace(), "board"):
                fn()
            self.assertEqual(ccli.sent, [], f"Overlong contacts list mutated device: {ccli.sent}")
            self.assertEqual(ctally["bad"], 1)

        # Two-element route points [lat, lon] normalize with default ele = -32768 (parity with C++).
        class RouteDev:
            def __init__(self):
                self.frames = []
            def ask(self, frame, expect):
                self.frames.append(frame)
                if frame[:2] == bytes([config.CMD_ROUTE, config.R_INFO]):
                    return bytes([config.CMD_ROUTE, 0, 0, 4, 0, 0, 0, 0, 0, 0, 16])
                return bytes([expect])
        rdev = RouteDev()
        rtally = {"ok": 0, "bad": 0}
        for _, fn in config.apply_steps(rdev, SafeHostileCli(),
                                        {"routes": [{"name": "TwoEl", "points": [[50000000, 20000000], [50000100, 20000100]]}]},
                                        {"routes"}, rtally, types.SimpleNamespace(), "board"):
            fn()
        self.assertEqual(rtally, {"ok": 1, "bad": 0})
        data_frame = next(f for f in rdev.frames if f[:2] == bytes([config.CMD_ROUTE, config.R_DATA]))
        self.assertEqual(struct.unpack_from("<iih", data_frame, 5), (50000000, 20000000, -32768))

        # Strict unseal() header/encoding validation matches BackupFile.h.
        good_sealed = config.seal({"format": config.FORMAT, "version": 2}, "pw")
        self.assertIsNotNone(config.unseal(good_sealed, "pw"))
        for mut in (
            lambda e: e["kdf"].update({"name": "SCRYPT"}),
            lambda e: e["kdf"].update({"hash": "SHA-1"}),
            lambda e: e["cipher"].update({"name": "AES-CBC"}),
            lambda e: e["kdf"].update({"salt": ""}),
            lambda e: e["kdf"].update({"salt": base64.b64encode(b"x" * 65).decode()}),
            lambda e: e["cipher"].update({"iv": base64.b64encode(b"x" * 11).decode()}),
            lambda e: e.update({"data": base64.b64encode(b"x" * 15).decode()}),
            lambda e: e["kdf"].update({"salt": "not!base64!!"}),
            lambda e: e["kdf"].update({"iterations": 0}),
            lambda e: e["kdf"].update({"iterations": -1}),
            lambda e: e["kdf"].update({"iterations": 10_000_001}),
            lambda e: e["kdf"].update({"iterations": 1.5}),
            lambda e: e["kdf"].update({"salt": "AAAA\u00e9"}),
        ):
            bad_e = json.loads(json.dumps(good_sealed))
            mut(bad_e)
            self.assertIsNone(config.unseal(bad_e, "pw"))

        # open_backup() rejects non-dict/empty-dict "encrypted" fields without prompting (parity with BackupFile.h).
        with tempfile.TemporaryDirectory(prefix="solo-open-") as td:
            for bad_enc in ({}, "", [], 0, 0.0, True, "oops"):
                p = Path(td) / "bad_enc.json"
                p.write_text(json.dumps({"format": config.FORMAT, "version": 2, "encrypted": bad_enc}), encoding="utf-8")
                with mock.patch.object(config, "ask_password", side_effect=AssertionError("should not prompt")):
                    with self.assertRaises(SystemExit):
                        config.open_backup(str(p), types.SimpleNamespace(password_env=False))
            for ok_enc in (None, False):
                p = Path(td) / "ok_enc.json"
                p.write_text(json.dumps({"format": config.FORMAT, "version": 2, "encrypted": ok_enc}), encoding="utf-8")
                self.assertEqual(config.open_backup(str(p), types.SimpleNamespace(password_env=False))["format"], config.FORMAT)

        mcli = SafeHostileCli()
        mtally = {"ok": 0, "bad": 0}
        for _, fn in config.apply_steps(dev_p, mcli, {"settings": {"display.off": "#text:\u0661"}}, {"settings"}, mtally, types.SimpleNamespace(), "board"):
            fn()
        self.assertEqual(mcli.sent, ["set display.off #text:\u0661"])
        import io
        buf = io.BytesIO()
        strict_out = io.TextIOWrapper(buf, encoding="utf-8", errors="strict")
        old_stdout = sys.stdout
        try:
            sys.stdout = strict_out
            config.cmd_import(
                types.SimpleNamespace(file="bad\ud800.json", only=None, identity=False, key=False, dry_run=True, yes=False, port=None),
                d={"format": "meshcore-solo-config", "version": 2,
                   "identity": {"name": "N\ud800"}, "device": {"board": "B\udfff"},
                   "saved": 10 ** 4300, "settings": {"display.off": "30 s"}},
            )
            strict_out.flush()
        finally:
            sys.stdout = old_stdout
        self.assertIn("Putting back: settings", buf.getvalue().decode("utf-8"))
        import app
        seen_head = []
        fake_app = types.SimpleNamespace(
            about={"name": "Me"},
            pick_file=lambda *a, **kw: "hostile.json",
            job=lambda *a, **kw: {"format": config.FORMAT, "version": 2, "identity": [1], "saved": 10 ** 4300, "messages": ["hi"]},
            tick=lambda title, items, checked, head: (seen_head.append(head), None)[1],
        )
        app.App.restore(fake_app)
        self.assertEqual(len(seen_head), 1)
        self.assertIn("From a device", seen_head[0])
        with self.assertRaises(companion.DeviceError):
            companion.cli_frame("set name bad\ud800")


if __name__ == "__main__":
    unittest.main()
