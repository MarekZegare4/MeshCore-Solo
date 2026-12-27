#!/usr/bin/env python3
"""
The host tools (tools/*.py) run as a person runs them, each against the whole
firmware on a pseudo-terminal (sim_device.py): what they print, what they save
and what the device has after. Also with answers lost on the way.

    pio run -e sim_device && uv run python -m unittest discover test/tools     # or tools/check.py --only tools
"""

import json
import os
import re
import struct
import subprocess
import sys
import tempfile
import time
import unittest
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from sim_device import ROOT, SimDevice

sys.path.insert(0, str(ROOT / "tools"))
import companion
import config
import route
import screenshot

PASSWORD = "żółw, 1\\2"
NAMES = ["a,b", "back\\slash", "żółw", "plain", "end\\"]


def tool(name, *args, port=None, env=None, stdin="", timeout=100):
    """(exit code, everything printed) of tools/<name>.py."""
    r = subprocess.run([sys.executable, str(ROOT / "tools" / f"{name}.py")] + (["--port", port] if port else []) + list(args),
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
        """What config.py export saves of a device, as a dict."""
        f = self.tmp / f"b{time.monotonic_ns()}.json"
        out = self.ok("config", "export", *args, str(f), port=d.port, env=env)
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


class Backup(ToolsTest):
    def test_whole_device_and_back(self):
        env = {config.PASSWORD_ENV: PASSWORD}
        a, b = self.device(filled=True), self.device()
        gpx = self.tmp / "r.gpx"
        write_gpx(gpx, ROUTE)
        self.ok("route", "upload", str(gpx), port=a.port)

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
        self.refused("Wrong password", "config", "import", str(f), "--password-env", port=b.port, env={config.PASSWORD_ENV: "x"})

        before, _, _ = self.backup(b)
        self.ok("config", "import", str(f), "--dry-run", "--password-env", port=b.port, env=env)
        self.same(before, self.backup(b)[0])

        out = self.ok("config", "import", str(f), "--identity", "--key", "--yes", "--password-env", port=b.port, env=env)
        self.assertRegex(out, r"Done: \d+ put back\.")
        inner = config.unseal(sealed["encrypted"], PASSWORD)
        got = config.unseal(self.backup(b, "-e", "--password-env", env=env)[0]["encrypted"], PASSWORD)
        self.same(got, inner)
        self.assertEqual(len(inner["key"]), 128)
        self.assertEqual(inner["rooms"], [{"key": "03414243", "pass": "ha,sło 1"}])

        # Again: nothing added twice. And there after a restart.
        self.ok("config", "import", str(f), "--password-env", port=b.port, env=env)
        tool("console", "reboot", port=b.port)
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
        self.ok("config", "import", str(f), port=b.port)
        now = self.backup(b)[0]
        self.assertEqual(now["identity"], was["identity"])
        self.assertEqual(len(now["contacts"]), 30)

    def test_only_some_parts(self):
        a, b = self.device(filled=True), self.device()
        _, f, _ = self.backup(a)
        was = self.backup(b)[0]
        out = self.ok("config", "import", str(f), "--only", "melodies,waypoints,wifi", port=b.port)
        self.assertIn("Not in the file: wifi", out)
        now = self.backup(b)[0]
        self.assertEqual(now["melodies"]["2"]["notes"], "212223")
        self.assertEqual(len(now["waypoints"]), 2)
        self.same(now, was, but=("melodies", "waypoints"))
        self.refused("No part melody", "config", "import", str(f), "--only", "melody", port=b.port)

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
        self.assertIn(" 1 not (above)", self.ok("config", "import", str(f), "--only", "key", "--yes", "--password-env",
                                               port=d.port, env={config.PASSWORD_ENV: PASSWORD}))
        self.ok("config", "import", str(f), "--only", "key", "--yes", "--password-env", port=d.port, env=env)

    # The configurator's file (the same format; made by the site's tests,
    # SAVE_BACKUP in its tests/README.md) put back with config.py; one from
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
        out = self.ok("config", "import", str(f), "--identity", "--key", "--yes", "--password-env", port=d.port, env=env)
        self.assertRegex(out, r"Done: \d+ put back\.")
        self.same(config.unseal(self.backup(d, "-e", "--password-env", env=env)[0]["encrypted"], PASSWORD), want)

    def test_not_a_backup(self):
        f = self.tmp / "x.json"
        for text in ("", "[]", '{"format": "other"}', "{"):
            f.write_text(text)
            self.refused("isn't a Solo|Can't read", "config", "import", str(f))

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
        self.ok("config", "import", str(f), "--identity", port=b.port, timeout=200)
        b.lose = None
        self.assertGreater(n[0], 97)
        self.same(self.backup(b)[0], whole)


class Small(ToolsTest):
    def test_melody(self):
        d = self.device()
        rtttl = "Tune:d=8,o=5,b=120:c,e,g,4c6,p"
        self.assertIn("Melody 2: 5 notes, 120 BPM", self.ok("config", "melody", "2", rtttl, port=d.port))
        shown = self.ok("config", "melody", "2", port=d.port).strip()
        self.assertEqual(config.parse_rtttl(shown)[:2], config.parse_rtttl(rtttl)[:2])
        self.ok("config", "melody", "2", "clear", port=d.port)
        self.assertIn("empty", self.ok("config", "melody", "2", port=d.port))
        self.refused("RTTTL", "config", "melody", "2", "do re mi", port=d.port)
        self.refused("Melody 1 or 2", "config", "melody", "3")

    def test_pages(self):
        d = self.device()
        out = self.ok("config", "pages", "Clock", "Messages", "Tools", "Settings", port=d.port)
        self.assertRegex(out, r"Home: Clock, Messages, Tools, Settings\nHidden: .*Map")
        self.refused("Nonsense|no page|Error", "config", "pages", "Nonsense", port=d.port)

    def test_waypoints(self):
        d = self.device()
        gpx = self.tmp / "w.gpx"
        write_gpx(gpx, [], wpts=[(50.1, 19.9, "Dom &amp; ogród z długą nazwą"), (-33.9, -70.5, ""), (50.1, 19.9, "drugi raz")])
        out = self.ok("config", "waypoints", str(gpx), port=d.port)
        self.assertIn("Added 2, 1 already there", out)
        self.assertRegex(out, r"1  50\.10000,19\.90000  Dom & ogró\n")
        self.assertIn("Waypoints 1/", self.ok("config", "waypoints", "--delete", "1", port=d.port))
        write_gpx(gpx, [], wpts=[(10 + i, 10, f"P{i}") for i in range(80)])
        self.assertRegex(self.ok("config", "waypoints", str(gpx), port=d.port), r"didn't fit \(the device holds \d+\)")

    def test_routes(self):
        d = self.device()
        self.assertIn("No routes on the device", self.ok("route", "list", port=d.port))
        gpx = self.tmp / "r.gpx"
        write_gpx(gpx, ROUTE, name="Szlak na Śnieżkę i z powrotem")
        self.assertIn("41 points -> 41", self.ok("route", "upload", str(gpx), "--dry-run"))
        self.ok("route", "upload", str(gpx), "--reverse", "--points", "20", port=d.port)
        self.ok("route", "upload", str(gpx), "--name", "Druga", port=d.port)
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
            code, out = tool("route", "upload", str(gpx), port=d.port)
            if code:
                break
        self.assertRegex(out, r"The device holds \d+ routes: delete one first")
        write_gpx(gpx, [])
        self.refused("no track or route", "route", "upload", str(gpx), port=d.port)

    def test_language_pack(self):
        d = self.device()
        self.assertEqual(self.ok("langpack", "info", port=d.port), "no pack: English\n")
        self.assertRegex(self.ok("langpack", "put", "pl", port=d.port), r"Polski \(pl\), \d+ texts")
        self.assertIn("no pack", self.ok("langpack", "delete", port=d.port))
        bad = self.tmp / "bad.bin"
        bad.write_bytes(b"not a pack" * 100)
        self.refused("error:", "langpack", "put", str(bad), port=d.port)
        self.refused("no po/xx.po", "langpack", "put", "xx", port=d.port)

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
        self.refused("No trails on the device", "trail_export", port=d.port)
        with companion.Companion(d.port) as dev:
            cli = companion.Cli(dev)
            for t in TRAILS:
                companion.trail_put(dev, t["secs"], t["points"])
            with self.assertRaises(companion.DeviceError) as full:   # both places taken
                companion.trail_put(dev, 1, TRAILS[0]["points"])
            self.assertEqual(full.exception.code, 3)
        saved = self.tmp / "s.gpx"   # none being recorded: the newest saved one
        self.assertIn("47 points", self.ok("trail_export", "-o", str(saved), port=d.port))
        text = saved.read_text()
        self.assertEqual(text.count("<trkseg>"), 2)
        self.assertEqual((text.count("<trkpt"), text.count("<ele>")), (47, 46))
        self.assertIn("<time>2026-09-21T14:13:20Z</time>", text)
        pts, _ = route.read_gpx(saved)
        self.assertEqual([(round(a * 1e6), round(b * 1e6)) for a, b, *_ in pts], [tuple(p[:2]) for p in TRAILS[0]["points"]])

        trail = self.walk(d)
        out = self.tmp / "t.gpx"
        self.ok("trail_export", "-o", str(out), port=d.port)
        self.check_walk(out, trail)
        said = self.ok("trail_export", "list", port=d.port)
        self.assertRegex(said, r"(?s)^live .* 4 points.*\nsaved .* 1:01 h  47 points\nsaved2 .* 111 m  0:01 h  2 points")
        self.ok("trail_export", "saved2", "-o", str(out), port=d.port)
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
        code = ("import argparse, sys; sys.path.insert(0, sys.argv[1]); import trail_export; "
                "trail_export.capture(sys.argv[2], argparse.Namespace(timeout=20, out=sys.argv[3]))")
        cap = subprocess.Popen([sys.executable, "-c", code, str(ROOT / "tools"), d.port, str(out)],
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        time.sleep(1.5)
        # Trail > hold Enter > Trail file... (above Settings..., the last) > Export (live) (after Save trail)
        wire = lambda c: (os.write(d._proc.stdin.fileno(), b"<" + struct.pack("<H", 1 + len(c)) + bytes([66]) + c.encode()), time.sleep(0.3))
        for c in ("open trail", "key menu", "key up", "key up", "key enter", "key down", "key enter"):
            wire(c)
        said = cap.communicate(timeout=30)[0]
        self.assertEqual(cap.returncode, 0, said)
        self.check_walk(out, trail)


# The pictures of the panels the sim isn't: a known picture packed as each
# panel's buffer is (MyMeshScreenshot.h), unpacked by the tool.
class Pictures(unittest.TestCase):
    def check(self, w, h, kind, rot, buf):
        img = screenshot.buffer_to_image(bytes(buf), w, h, kind, rotation=rot).convert("L")
        self.assertEqual(img.size, (w, h))
        for y in range(h):
            for x in range(w):
                self.assertEqual(img.getpixel((x, y)) > 128, self.ink(x, y), (x, y, rot))

    @staticmethod
    def ink(x, y):
        return (x * 7 + y * 3) % 11 < 4 or (x < 5 and y < 9)

    def test_eink_every_way_round(self):
        W, H, STRIDE = 122, 250, 16
        for rot in range(4):
            w, h = (H, W) if rot & 1 else (W, H)
            buf = bytearray(STRIDE * H)
            for y in range(h):
                for x in range(w):
                    if self.ink(x, y):   # GxEPD2's drawPixel
                        px, py = [(x, y), (W - 1 - y, x), (W - 1 - x, H - 1 - y), (y, H - 1 - x)][rot]
                        buf[px // 8 + py * STRIDE] |= 0x80 >> (px & 7)
            self.check(w, h, screenshot.DISPLAY_TYPE_EINK, rot, buf)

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


if __name__ == "__main__":
    unittest.main()
