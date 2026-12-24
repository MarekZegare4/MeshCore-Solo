#!/usr/bin/env python3
"""boardspec: check a board's hardware description against what its firmware build enables.

Each board directory holds a board.toml: for every part of the hardware
checklist (display, input, sound, vibration, led, gps, sensors, battery,
storage, wireless, power) what the board has, where that is written
(schematic, datasheet, vendor library), and whether the firmware supports it
(status), with the build defines, header macros and source files that prove
it. This tool reads the PlatformIO compile database of each env (the final
flags, after every extends, -D and -U, in the order the compiler sees them)
and fails when the description and the build disagree, or when a part of the
checklist is left unanswered.

  boardspec.py check solo/heltec_t1 [more board dirs]
  boardspec.py check --all
  boardspec.py check --changed-since origin/dev
  boardspec.py lint --all          # the files alone, no build (fast)
  boardspec.py defines ENV [--grep RE]   # an env's final defines
  boardspec.py table [--write docs/solo/hardware.md]

Python 3.11+ (tomllib), no other dependencies; PlatformIO for check.
See tools/boardspec/README.md for the file format.
"""

import argparse
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
import tomllib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

# The checklist: every board.toml answers each of these.
CATEGORIES = {
    "display":   "Screen: driver, size; backlight / contrast (brightness), what the light is",
    "input":     "Every button / joystick / keyboard / touch / encoder on the schematic, with its polarity",
    "sound":     "Piezo (pin, PWM) or codec (I2S, address, amp enable)",
    "vibration": "Vibration motor (pin, driver transistor)",
    "led":       "LEDs: status, RGB, keyboard backlight",
    "gps":       "GNSS module: UART pins, baud, power / reset / PPS pins",
    "sensors":   "IMU, magnetometer, environment, light, distance sensors",
    "battery":   "Battery voltage divider and ADC pin, charging, fuel gauge",
    "storage":   "External flash (QSPI / SPI), PSRAM, SD card",
    "wireless":  "Bluetooth, WiFi, ESP-NOW: what the MCU has and what the build uses",
    "power":     "Power button, peripheral power rails, sleep / wake",
}
STATUSES = ("supported", "absent", "skipped")
ITEM_KEYS = {"status", "part", "source", "reason", "note", "flags", "no_flags", "compiles", "envs", "tested"}
BOARD_KEYS = {"name", "envs", "variant", "sources", "vendor", "notes", "prepare"}
# Firmware features only some boards have, by the build flag that turns each on
# (table: "which boards have"). A build with one of them must name it in its
# board.toml (check), so the table can't miss a board.
FEATURE_FLAGS = ("HIST_FLASH", "HIST_ARCHIVE", "GPS_SKYVIEW", "QSPIFLASH")
ENV_PATTERN = re.compile(r"_solo(_dual|_lvgl)?$")   # the envs a Solo board dir must describe


class Problems:
    def __init__(self):
        self.errors, self.warnings = [], []

    def error(self, where, msg):
        self.errors.append(f"{where}: {msg}")

    def warn(self, where, msg):
        self.warnings.append(f"{where}: {msg}")


# ---------------------------------------------------------------- the file

def load_spec(board_dir: Path, p: Problems):
    path = board_dir / "board.toml"
    if not path.exists():
        p.error(str(board_dir.relative_to(ROOT)), "no board.toml (every board describes its hardware: tools/boardspec/README.md)")
        return None
    try:
        with open(path, "rb") as f:
            return tomllib.load(f)
    except tomllib.TOMLDecodeError as e:
        p.error(str(path), f"not valid TOML: {e}")
        return None


def items_of(spec):
    """(category, name, item) for every item; a category is one item or a table of named items."""
    for cat in CATEGORIES:
        t = spec.get(cat)
        if not isinstance(t, dict):
            continue
        if "status" in t:
            yield cat, None, t
        else:
            for name, it in t.items():
                if isinstance(it, dict):
                    yield cat, name, it


def envs_with(spec, flag):
    """The board's envs a supported item naming `flag` covers."""
    out = set()
    for _, _, it in items_of(spec):
        if it.get("status") == "supported" and any(f.partition("=")[0] == flag for f in it.get("flags") or []):
            out |= set(it.get("envs") or spec["board"]["envs"])
    return out


def item_label(cat, name):
    return f"{cat}.{name}" if name else cat


def lint_spec(board_dir: Path, spec, p: Problems):
    where = str((board_dir / "board.toml").relative_to(ROOT))
    board = spec.get("board")
    if not isinstance(board, dict):
        p.error(where, "no [board] table")
        return
    for k in board:
        if k not in BOARD_KEYS:
            p.error(where, f"[board] has an unknown key '{k}' (known: {', '.join(sorted(BOARD_KEYS))})")
    for k in ("name", "envs", "sources"):
        if not board.get(k):
            p.error(where, f"[board] needs '{k}'")
    if board.get("variant") and not (ROOT / "variants" / board["variant"]).is_dir():
        p.error(where, f"[board] variant '{board['variant']}' is not a directory under variants/")

    # Every Solo env in this directory is described, and nothing else.
    ini_envs = envs_in_dir(board_dir)
    listed = set(board.get("envs") or [])
    for e in sorted(set(ini_envs) - listed):
        p.error(where, f"env '{e}' (in {board_dir}/platformio.ini) is not in [board] envs")
    for e in sorted(listed - set(ini_envs)):
        p.error(where, f"[board] envs lists '{e}', which is not a solo env of {board_dir}/platformio.ini")

    for k in spec:
        if k != "board" and k not in CATEGORIES:
            p.error(where, f"unknown table [{k}] (the checklist: {', '.join(CATEGORIES)})")
    for cat, what in CATEGORIES.items():
        t = spec.get(cat)
        if not isinstance(t, dict) or not t:
            p.error(where, f"[{cat}] is missing: {what}. Answer it, even when the board has none (status = \"absent\")")
            continue
        if "status" not in t and not any(isinstance(v, dict) for v in t.values()):
            p.error(where, f"[{cat}] has no status and no items")
        if "status" in t and any(isinstance(v, dict) for v in t.values()):
            p.error(where, f"[{cat}] is one item (it has a status) and has named items too: "
                           f"make it all named items ([{cat}.<name>])")

    for cat, name, it in items_of(spec):
        lbl = item_label(cat, name)
        for k in it:
            if k not in ITEM_KEYS:
                p.error(where, f"[{lbl}] has an unknown key '{k}' (known: {', '.join(sorted(ITEM_KEYS))})")
        st = it.get("status")
        if st not in STATUSES:
            p.error(where, f"[{lbl}] status must be one of {', '.join(STATUSES)}, not {st!r}")
            continue
        if st == "supported" and not (it.get("flags") or it.get("compiles")):
            p.error(where, f"[{lbl}] is supported: name the flags / macros or the sources that make it so")
        if st == "skipped" and not it.get("reason"):
            p.error(where, f"[{lbl}] is skipped: say why (reason)")
        if st == "absent" and not (it.get("source") or board.get("sources")):
            p.error(where, f"[{lbl}] is absent: say where that is written (source)")
        if st != "supported" and it.get("tested"):
            p.error(where, f"[{lbl}] is {st}, so it cannot be tested")
        for k in ("flags", "no_flags", "compiles", "envs"):
            v = it.get(k)
            if v is not None and not (isinstance(v, list) and all(isinstance(x, str) for x in v)):
                p.error(where, f"[{lbl}] {k} must be a list of strings")
        for e in it.get("envs") or []:
            if e not in listed:
                p.error(where, f"[{lbl}] envs names '{e}', which is not in [board] envs")


# ---------------------------------------------------------------- the build

def envs_in_dir(board_dir: Path):
    ini = board_dir / "platformio.ini"
    if not ini.exists():
        return []
    out = []
    for line in ini.read_text().splitlines():
        m = re.match(r"\s*\[env:([^\]]+)\]", line)
        if m and ENV_PATTERN.search(m.group(1)):
            out.append(m.group(1))
    return out


def pio_bin():
    for c in (os.environ.get("PIO"), shutil.which("pio"), str(Path.home() / ".platformio/penv/bin/pio")):
        if c and Path(c).exists():
            return c
    sys.exit("boardspec: PlatformIO (pio) not found; set PIO=/path/to/pio")


def compile_db(env):
    """The env's compile database, from `pio run -t compiledb` (no compiling)."""
    with tempfile.TemporaryDirectory() as tmp:
        out = Path(tmp) / "compile_commands.json"
        cmd = [pio_bin(), "run", "-e", env, "-t", "compiledb"]
        # PlatformIO writes it into the project directory: keep one already there.
        own = ROOT / "compile_commands.json"
        kept = Path(tmp) / "kept.json"
        if own.exists():
            shutil.move(own, kept)
        try:
            r = subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True)
            if r.returncode != 0 or not own.exists():
                raise RuntimeError(f"pio compiledb failed for {env}:\n{r.stdout[-2000:]}{r.stderr[-2000:]}")
            shutil.move(own, out)
        finally:
            if kept.exists():
                shutil.move(kept, own)
        return json.loads(out.read_text())


def final_defines(entry):
    """The macros one compile command ends with: -D / -U in order, the last one wins."""
    args = entry.get("arguments") or shlex.split(entry["command"])
    defs = {}
    i = 0
    while i < len(args):
        a = args[i]
        if a in ("-D", "-U") and i + 1 < len(args):
            a, i = a + args[i + 1], i + 1
        if a.startswith("-D"):
            k, _, v = a[2:].partition("=")
            defs[k] = v if _ else "1"
        elif a.startswith("-U"):
            defs.pop(a[2:], None)
        i += 1
    return defs


def project_entry(db):
    """A compile command of the firmware's own sources (the build flags are the same for all of them)."""
    for e in db:
        f = e.get("file", "")
        if ".pio" not in f and "/framework" not in f and f.endswith((".cpp", ".c")):
            return e
    raise RuntimeError("no project source in the compile database")


HEADER_DEFINE = re.compile(r"^\s*#\s*define\s+(\w+)(?:\s+(.*?))?\s*(?://.*|/\*.*)?$")


def header_macros(variant):
    """#define NAME value in the variant's headers (unconditional or not: a hint, not a preprocessor)."""
    out = {}
    if not variant:
        return out
    for h in sorted((ROOT / "variants" / variant).glob("*.h")):
        for line in h.read_text(errors="replace").splitlines():
            m = HEADER_DEFINE.match(line)
            if m:
                out.setdefault(m.group(1), (m.group(2) or "1").strip())
    return out


def norm(v):
    v = v.strip()
    while v.startswith("(") and v.endswith(")"):
        v = v[1:-1].strip()
    return v.strip("'\"").replace('\\"', "").strip('"')


def check_env(board_dir, spec, env, p: Problems):
    where = f"{board_dir.name} [{env}]"
    try:
        db = compile_db(env)
    except RuntimeError as e:
        p.error(where, str(e))
        return
    defs = final_defines(project_entry(db))
    macros = header_macros(spec["board"].get("variant"))
    files = {os.path.relpath(e["file"], ROOT) if os.path.isabs(e["file"]) else e["file"] for e in db}

    def value(name):
        if name in defs:
            return defs[name], "build flags"
        if name in macros:
            return macros[name], f"variants/{spec['board'].get('variant')}/*.h"
        return None, None

    for f in FEATURE_FLAGS:
        if f in defs and env not in envs_with(spec, f):
            p.error(where, f"the build has {f}, which no supported item of board.toml names in its flags")

    for cat, name, it in items_of(spec):
        if it.get("envs") and env not in it["envs"]:
            continue
        lbl = item_label(cat, name)
        for f in it.get("flags") or []:
            k, eq, want = f.partition("=")
            got, src = value(k)
            if got is None:
                p.error(where, f"[{lbl}] needs {k}, which neither the build flags nor the variant headers define")
            elif eq and norm(got) != norm(want):
                p.error(where, f"[{lbl}] needs {k}={want}, the {src} give {k}={got}")
        for f in it.get("no_flags") or []:
            got, src = value(f)
            if got is not None and norm(got) not in ("0", "-1"):
                p.error(where, f"[{lbl}] must not have {f}, but the {src} define it ({f}={got})")
        for c in it.get("compiles") or []:
            if not any(x == c or x.endswith("/" + c) for x in files):
                p.error(where, f"[{lbl}] needs {c} compiled, it is not in the build (build_src_filter)")


# ---------------------------------------------------------------- boards

def all_boards():
    return sorted(d for d in (ROOT / "solo").iterdir() if d.is_dir() and envs_in_dir(d))


def changed_boards(ref):
    r = subprocess.run(["git", "diff", "--name-only", f"{ref}...HEAD"], cwd=ROOT, capture_output=True, text=True)
    if r.returncode != 0:
        r = subprocess.run(["git", "diff", "--name-only", ref], cwd=ROOT, capture_output=True, text=True)
    if r.returncode != 0:
        sys.exit(f"boardspec: git diff against {ref} failed: {r.stderr.strip()}")
    paths = [Path(x) for x in r.stdout.split()]
    if Path("platformio.ini") in paths:   # [solo], [nrf52_fs4k] and the base sections are in every build
        return all_boards()
    out = []
    for d in all_boards():
        variant = None
        try:
            with open(d / "board.toml", "rb") as f:
                variant = tomllib.load(f).get("board", {}).get("variant")
        except (OSError, tomllib.TOMLDecodeError):
            pass
        rel = d.relative_to(ROOT)
        for x in paths:
            if x.parts[:2] == rel.parts[:2] or (variant and x.parts[:2] == ("variants", variant)):
                out.append(d)
                break
    return out


def board_dirs(args):
    if args.all:
        return all_boards()
    if args.changed_since:
        return changed_boards(args.changed_since)
    return [Path(b).resolve() for b in args.boards]


def run(args, build):
    p = Problems()
    dirs = board_dirs(args)
    if not dirs:
        print("boardspec: no boards to check")
        return 0
    for d in dirs:
        spec = load_spec(d, p)
        if spec is None:
            continue
        n = len(p.errors)
        lint_spec(d, spec, p)
        if build and len(p.errors) == n:
            for env in spec["board"].get("prepare") or []:
                print(f"boardspec: {d.name}: building {env} first ([board] prepare)", flush=True)
                r = subprocess.run([pio_bin(), "run", "-e", env], cwd=ROOT, capture_output=True, text=True)
                if r.returncode != 0:
                    p.error(f"{d.name} [{env}]", f"the prepare build failed:\n{r.stdout[-2000:]}{r.stderr[-2000:]}")
            for env in spec["board"]["envs"]:
                print(f"boardspec: {d.name} [{env}]", flush=True)
                check_env(d, spec, env, p)
    for w in p.warnings:
        print("warning:", w)
    for e in p.errors:
        print("error:", e)
    print(f"boardspec: {len(dirs)} board(s), {len(p.errors)} error(s)")
    return 1 if p.errors else 0


# ---------------------------------------------------------------- table

TABLE_BEGIN = "<!-- boardspec:table begin (tools/boardspec/boardspec.py table --write) -->"
TABLE_END = "<!-- boardspec:table end -->"
FEATURES_BEGIN = "<!-- boardspec:features begin (tools/boardspec/boardspec.py table --write) -->"
FEATURES_END = "<!-- boardspec:features end -->"
MARK = {"supported": "✓", "absent": "—", "skipped": "✗"}


def lang_envs(d, spec):
    """Language packs: a file on the QSPI flash, or an ESP32's `lang` partition (solo/partitions/)."""
    if "solo/partitions/" in (d / "platformio.ini").read_text():
        return set(spec["board"]["envs"])
    return envs_with(spec, "QSPIFLASH")


def features():
    """Which boards have what the others lack, for the pages that say "some boards"."""
    rows = ["| Board | Keep messages | Planned routes | Status › Sky | Language packs |", "| --- |" + " :-: |" * 4]
    for d in all_boards():
        try:
            with open(d / "board.toml", "rb") as f:
                spec = tomllib.load(f)
        except (OSError, tomllib.TOMLDecodeError):
            continue
        every = set(spec["board"]["envs"])
        flash, card = envs_with(spec, "HIST_FLASH"), envs_with(spec, "HIST_ARCHIVE")
        def cell(envs, yes="✓"):
            return "—" if not envs else yes if envs == every else "✓²"
        rows.append(f"| {spec['board']['name']} | " + " | ".join((
            cell(flash | card, "on the SD card" if card else "✓"), cell(flash | card),   # Features.h: FEAT_ROUTES
            cell(envs_with(spec, "GPS_SKYVIEW"), "GPS app" if card else "✓"),
            cell(lang_envs(d, spec)))) + " |")
    rows += ["", "✓² not in every build of the board: the Heltec V3's joystick build has no GPS (its pins are the joystick's)."]
    return "\n".join(rows)


def table():
    cats = [c for c in CATEGORIES if c not in ("wireless", "power")]
    heads = {"led": "LED", "gps": "GPS"}
    rows = ["| Board | " + " | ".join(heads.get(c, c.capitalize()) for c in cats) + " |",
            "| --- |" + " :-: |" * len(cats)]
    for d in all_boards():
        try:
            with open(d / "board.toml", "rb") as f:
                spec = tomllib.load(f)
        except (OSError, tomllib.TOMLDecodeError):
            continue
        cells = []
        for c in cats:
            its = [it for cat, _, it in items_of(spec) if cat == c]
            if any(it.get("status") != "absent" for it in its):
                its = [it for it in its if it.get("status") != "absent"]   # what isn't there doesn't make it partial
            sts = {it.get("status") for it in its}
            if not its:
                cells.append("?")
            elif sts == {"supported"}:
                cells.append(MARK["supported"] + ("" if all(it.get("tested") for it in its) else "¹"))
            elif "supported" in sts:
                cells.append("part" + ("" if all(it.get("tested") for it in its if it.get("status") == "supported") else "¹"))
            elif "skipped" in sts:
                cells.append(MARK["skipped"])
            else:
                cells.append(MARK["absent"])
        rows.append(f"| {spec.get('board', {}).get('name', d.name)} | " + " | ".join(cells) + " |")
    rows += ["", "✓ supported, part: some of it, ✗ on the board but not supported (yet), — not on the board; "
             "¹ not tested on the hardware. Each board's details: `solo/<board>/board.toml`."]
    return "\n".join(rows)


# ---------------------------------------------------------------- pins

PIN_NAME = re.compile(r"PIN|^P_|_PIN$|LED|BUTTON|BTN|KEY|SDA|SCL|MOSI|MISO|SCK|SCLK|_CS$|NSS|_RX$|_TX$|RXD|TXD|"
                      r"IRQ|INT\d?$|RST|RESET|BUSY|DIO|_EN$|ENABLE|VEXT|ADC|BAT|BUZZ|VIB|MOTOR|PPS|WAKE|STANDBY|LIGHT|POWER|PWR")
NOT_PIN = re.compile(r"COUNT|NUM_|_NUM$|NUMBER|FREQ|BAUD|VOLT|MV$|_MS$|SIZE|ADDR|LEVEL|ACTIVE|MULT|RATIO|ATTEN|"
                     r"RESOLUTION|BITS|WIDTH|HEIGHT|INTERFACES|_HIGH$|_LOW$|STATE|CHANNEL|_ON_VALUE$|^PIN_A\d+$")   # PIN_A5: an analog alias


def pin_value(v, defs, depth=0):
    """A macro's value as a pin number: plain, (a + b), _PINNUM(port, pin), P0_14 / P1.10,
    or another macro's; None when it isn't one."""
    v = norm(v)
    if depth > 8 or not v:
        return None
    m = re.fullmatch(r"_?PINNUM\(\s*(\d+)\s*,\s*(\d+)\s*\)", v) or re.fullmatch(r"P(\d)[._](\d+)", v)
    if m:
        return int(m.group(1)) * 32 + int(m.group(2))
    if re.fullmatch(r"GPIO_NUM_(\d+)", v):
        return int(v[9:])
    if re.fullmatch(r"\w+", v) and v in defs and v != defs[v]:
        return pin_value(defs[v], defs, depth + 1)
    if re.fullmatch(r"[\d\s+*()]+", v):
        try:
            n = eval(v, {"__builtins__": {}})   # digits, + * and brackets only (matched above)
        except Exception:
            return None
        return n if isinstance(n, int) and 0 <= n < 128 else None
    return None


def pins_of(defs):
    """name -> pin number for the macros that look like pins."""
    out = {}
    for k, v in defs.items():
        if PIN_NAME.search(k) and not NOT_PIN.search(k):
            n = pin_value(v, defs)
            if n is not None:
                out[k] = n
    return out


def other_source(src):
    """The text of a `sources` entry to compare with: "meshtastic/firmware <path>" (fetched from
    GitHub), a local file, or None for anything else (a URL to a PDF, a library's name)."""
    m = re.match(r"meshtastic/firmware\s+(\S+\.h)\b", src)
    if m:
        import urllib.request
        url = f"https://raw.githubusercontent.com/meshtastic/firmware/master/{m.group(1)}"
        try:
            with urllib.request.urlopen(url, timeout=20) as r:
                return url, r.read().decode(errors="replace")
        except OSError as e:
            print(f"boardspec: {url}: {e}", file=sys.stderr)
            return None
    f = ROOT / src.split()[0]
    if f.suffix == ".h" and f.is_file():
        return str(f.relative_to(ROOT)), f.read_text(errors="replace")
    return None


def text_macros(text):
    out = {}
    for line in text.splitlines():
        m = HEADER_DEFINE.match(line)
        if m:
            out.setdefault(m.group(1), (m.group(2) or "1").strip())
    return out


def pins(board_dir: Path):
    """The pins other ports of the board define that this one's build never names: a second
    button, an LED line driving a motor, a power switch -- each to answer in board.toml."""
    with open(board_dir / "board.toml", "rb") as f:
        spec = tomllib.load(f)
    b = spec.get("board", {})
    ours = dict(header_macros(b.get("variant")))
    for env in b.get("envs", []):
        try:
            ours.update(final_defines(project_entry(compile_db(env))))
        except RuntimeError as e:
            print(f"boardspec: {e}", file=sys.stderr)
    used = set(pins_of(ours).values())
    # Every branch of the variant's #if counts (a header with an SX1262 and an LR1121 pin for one name).
    if b.get("variant"):
        for h in sorted((ROOT / "variants" / b["variant"]).glob("*.h")):
            for line in h.read_text(errors="replace").splitlines():
                m = HEADER_DEFINE.match(line)
                if m and PIN_NAME.search(m.group(1)) and not NOT_PIN.search(m.group(1)):
                    n = pin_value(m.group(2) or "", ours)
                    if n is not None:
                        used.add(n)
    others = [o for o in map(other_source, b.get("sources", [])) if o]
    if not others:
        print(f"{board_dir.name}: no source to compare with -- add \"meshtastic/firmware variants/<...>/variant.h\" "
              "(or a local header) to [board] sources")
        return 0
    missing = 0
    for where, text in others:
        theirs = pins_of(text_macros(text))
        by_pin = {}
        for k, n in theirs.items():
            if n not in used:
                by_pin.setdefault(n, []).append(k)
        print(f"{board_dir.name} vs {where}: {len(theirs)} pin names there, {len(by_pin)} pin(s) this build never names")
        for n in sorted(by_pin):
            port = f" (P{n // 32}.{n % 32:02d})" if b.get("variant") and "nrf" in (where + str(b)).lower() else ""
            print(f"  {n:3d}{port}  {', '.join(sorted(by_pin[n]))}")
        missing += len(by_pin)
    return missing


# ---------------------------------------------------------------- untested

def git(*a):
    r = subprocess.run(["git", *a], cwd=ROOT, capture_output=True, text=True)
    return r.stdout.strip() if r.returncode == 0 else None


def untested(since, upto="HEAD"):
    """The release notes' "Untested on hardware": each board changed since `since` (its
    directory or its variant), with those commits, and what its board.toml supports but
    nobody has seen working; then the boards not changed that still have such parts."""
    changed, rest = [], []
    for d in all_boards():
        try:
            with open(d / "board.toml", "rb") as f:
                spec = tomllib.load(f)
        except (OSError, tomllib.TOMLDecodeError):
            continue
        b = spec.get("board", {})
        paths = [str(d.relative_to(ROOT))] + ([f"variants/{b['variant']}"] if b.get("variant") else [])
        log = git("log", "--no-merges", "--format=%h %s", f"{since}..{upto}", "--", *paths,
                  f":(exclude){d.relative_to(ROOT)}/board.toml") or ""   # the description isn't the firmware
        commits = [c for c in log.splitlines() if c]
        open_ = [item_label(cat, name) for cat, name, it in items_of(spec)
                 if it.get("status") == "supported" and not it.get("tested")]
        (changed if commits else rest).append((b.get("name", d.name), commits, open_))
    out = ["## Untested on hardware", ""]
    if changed:
        out += [f"Changed since {since} for these boards; worth a check on the device before relying on it:", ""]
        for name, commits, open_ in changed:
            out.append(f"- **{name}**" + (f" (never tried: {', '.join(open_)})" if open_ else ""))
            out += [f"  - {c}" for c in commits[:8]]
            if len(commits) > 8:
                out.append(f"  - ...and {len(commits) - 8} more")
    else:
        out.append(f"No board-specific changes since {since}.")
    others = [(n, o) for n, _, o in rest if o]
    if others:
        out += ["", "Supported but not yet tried on the hardware (unchanged boards):", ""]
        out += [f"- **{n}**: {', '.join(o)}" for n, o in others]
    out += ["", "Tried one of these? An issue saying what worked (or not) settles it: "
            "`tested = true` in `solo/<board>/board.toml`."]
    return "\n".join(out)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    for name in ("check", "lint"):
        s = sub.add_parser(name)
        s.add_argument("boards", nargs="*", help="board directories (solo/<board>)")
        s.add_argument("--all", action="store_true", help="every board under solo/")
        s.add_argument("--changed-since", metavar="REF", help="the boards a git diff against REF touches")
    d = sub.add_parser("defines", help="print an env's final build defines (what the compiler sees)")
    d.add_argument("env")
    d.add_argument("--grep", metavar="RE", help="only the names matching this regular expression")
    t = sub.add_parser("table")
    t.add_argument("--write", metavar="MD", help="put the tables between the boardspec markers in this file")
    t.add_argument("--check", metavar="MD", help="fail when a table in this file is out of date")
    pn = sub.add_parser("pins", help="pins other ports of the board define that this build never names")
    pn.add_argument("boards", nargs="+", help="board directories (solo/<board>)")
    u = sub.add_parser("untested", help="the release notes' section: boards changed since a tag, and what nobody tried")
    u.add_argument("--since", metavar="TAG", help="the release before (default: the newest v* tag before --upto)")
    u.add_argument("--upto", metavar="REF", default="HEAD", help="the release (default HEAD)")
    args = ap.parse_args()

    if args.cmd == "pins":
        for d in args.boards:
            pins(Path(d).resolve())
        return

    if args.cmd == "untested":
        since = args.since or git("describe", "--tags", "--abbrev=0", "--match", "v*", f"{args.upto}^")
        if not since:
            sys.exit("boardspec: no v* tag before " + args.upto + " (give --since)")
        print(untested(since, args.upto))
        return

    if args.cmd in ("check", "lint"):
        if not (args.all or args.changed_since or args.boards):
            ap.error("name board directories, --all or --changed-since")
        sys.exit(run(args, build=args.cmd == "check"))

    if args.cmd == "defines":
        defs = final_defines(project_entry(compile_db(args.env)))
        for k in sorted(defs):
            if not args.grep or re.search(args.grep, k):
                print(f"{k}={defs[k]}")
        return

    md = args.write or args.check
    parts = ((TABLE_BEGIN, TABLE_END, table()), (FEATURES_BEGIN, FEATURES_END, features()))
    if not md:
        print("\n\n".join(tab for _, _, tab in parts))
        return
    text = new = Path(md).read_text()
    for begin, end, tab in parts:
        if begin not in new or end not in new:
            sys.exit(f"boardspec: {md} has no {begin}")
        head, rest = new.split(begin, 1)
        _, tail = rest.split(end, 1)
        new = f"{head}{begin}\n{tab}\n{end}{tail}"
    if args.check:
        if new != text:
            sys.exit(f"boardspec: the tables in {md} are out of date (run: tools/boardspec/boardspec.py table --write {md})")
        return
    Path(md).write_text(new)


if __name__ == "__main__":
    main()
