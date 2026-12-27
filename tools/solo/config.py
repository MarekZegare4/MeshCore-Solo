"""
The device's configuration over USB: a backup of the whole device to a JSON
file and back, the two melodies, the order of Home's pages, the waypoints and
the settings as the menus list them.
The backup is the Solo site configurator's (configure.html, Backup tab): the
same files both ways, encrypted ones too.

Firmware side: examples/companion_radio/ui-core/SettingsCli.h (keys, opts,
melody.N, msg.N, wpts, wpt.N) and ui-new UITask.cpp (pages, OLED boards only). Needs Solo
2.3 or newer.
"""

import base64
import datetime
import json
import os
import re
import struct
import sys
import time
import xml.etree.ElementTree as ET
from pathlib import Path

import companion
import say
from companion import (PORT_GONE, RESP_CLI_REPLY, Cli, DeviceError, cli_frame, connect, cut_utf8, trail_head, trail_info, trail_put,
                       trail_read)

FORMAT = "meshcore-solo-config"
WPT_LABEL = 11   # bytes a device waypoint's name holds

# A melody note (ui-core/SoundControl.h): bits 0-2 pitch (0 rest, 1..7 c d e f
# g a b), 3-4 octave - 4, 5-6 length 1/4 .. 1/32.
MAX_NOTES, OCT_MIN, OCT_MAX = 32, 4, 6
BPMS = [60, 90, 120, 150, 180]
LETTERS = "pcdefgab"


# ── Melodies ──────────────────────────────────────────────────────────────────
def unpack(b):
    return {"p": b & 7, "o": ((b >> 3) & 3) + 4, "d": (b >> 5) & 3}


def pack(n):
    return (n["p"] & 7) | (((n["o"] - 4) & 3) << 3) | ((n["d"] & 3) << 5)


def parse_rtttl(text):
    """RTTTL to (bpm, notes, dropped): sharps drop to the note below, octaves fold into 4-6,
    lengths to 1/4..1/32 (dots dropped), the tempo to the nearest of the device's."""
    parts = text.strip().split(":")
    if len(parts) < 3:
        raise ValueError("RTTTL is name:defaults:notes")
    d = {"d": 4, "o": 6, "b": 63}
    for kv in parts[1].split(","):
        if "=" in kv:
            k, v = (x.strip().lower() for x in kv.split("=", 1))
            if k in d and v.isdigit() and int(v):
                d[k] = int(v)
    bpm = min(BPMS, key=lambda b: abs(b - d["b"]))
    notes, dropped = [], 0
    for raw in ":".join(parts[2:]).split(","):
        t = raw.strip().lower()
        if not t:
            continue
        m = re.fullmatch(r"(\d*)([pcdefgab])(#?)(\.?)(\d?)(\.?)", t)
        if not m:
            raise ValueError(f'can\'t read the note "{raw.strip()}"')
        if len(notes) >= MAX_NOTES:
            dropped += 1
            continue
        ln = int(m[1]) if m[1] else d["d"]
        dur = 0 if ln <= 4 else 1 if ln <= 8 else 2 if ln <= 16 else 3
        octv = max(OCT_MIN, min(OCT_MAX, int(m[5]) if m[5] else d["o"]))
        notes.append({"p": LETTERS.index(m[2]), "o": octv, "d": dur})
    return bpm, notes, dropped


def to_rtttl(bpm, notes):
    return f"Solo:d=8,o=5,b={bpm}:" + ",".join(
        f"{4 << n['d']}{LETTERS[n['p']]}{n['o'] if n['p'] else ''}" for n in notes)


def get_melody(cli, slot):
    bpm, _, hexs = cli.get(f"get melody.{slot}").partition(" ")
    return int(bpm), [unpack(int(hexs[i:i + 2], 16)) for i in range(0, len(hexs) - 1, 2)]


def hex_notes(notes):
    return "".join(f"{pack(n):02x}" for n in notes)


# ── Settings ──────────────────────────────────────────────────────────────────
def list_keys(cli):
    keys = []
    for page in range(1, 20):
        r = cli.run("keys" if page == 1 else f"keys {page}")
        if re.match(r"(?i)no more keys|error|unknown", r):
            break
        more = re.search(r"\(more: keys \d+\)\s*$", r)
        keys += re.sub(r"\s*\(more:.*$", "", r).split()
        if not more:
            break
    return keys


def read_settings(cli, progress, caps):
    """Every setting's value: opts' third field, or get's for a text, list or pick (Solo 2.4:
    "#text:<max>", "#list", "#pick" there). A list is a list of names, read whole in parts
    where the firmware can; one that can't be read whole is left out (in skipped)."""
    out, skipped = {}, []
    keys = [k for k in list_keys(cli) if k not in WRITE_ONLY]
    for i, k in enumerate(keys):
        progress(f"settings {i + 1}/{len(keys)}")
        r = cli.run(f"opts {k}")
        if r.startswith("> "):
            v = r[2:].split("|")[2]
            kind = re.fullmatch(r"#(text|list|pick)(?::\d+)?", v)
            if kind:
                try:
                    v = get_list(cli, k, caps) if kind[1] == "list" else cli.get(f"get {k}")
                except DeviceError as e:
                    if e.code is None:
                        raise
                    continue
                if isinstance(v, list) and v[-1:] == ["..."]:
                    skipped.append(f"{k} (too long for this firmware to read whole)")
                    continue
            out[k] = v
        elif re.search(r"(?i)unknown", r):   # before 2.3: no opts, ask each value
            try:
                out[k] = cli.get(f"get {k}")
            except DeviceError as e:
                if e.code is None:
                    raise
    return out, skipped


def parse_opts(key, r):
    """An "opts" answer ("page/SECTION|label|value|choices") as a dict. kind: None for a choice of
    a few, else "text" (max: its bytes), "list" or "pick", whose value comes by "get"."""
    where, label, value, *choices = r.split("|")
    page, _, section = where.partition("/")
    kind = re.fullmatch(r"#(text|list|pick)(?::(\d+))?", value)
    return {"key": key, "page": page, "section": section, "label": label, "kind": kind and kind[1],
            "max": int(kind[2] or 0) if kind else 0, "value": "" if kind else value,
            "choices": [c for c in choices if c != "..."], "more": "..." in choices}


def load_settings(cli):
    """Every setting as parse_opts gives it, with its value: all for one question ("optsall",
    Solo 2.4), key by key from older firmware or when a frame went missing."""
    items, end = {}, None
    cli.dev.send(cli_frame("optsall"))
    while end is None:
        f = cli.dev.read_frame()
        if f is None:
            break
        if f[0] != RESP_CLI_REPLY:
            continue
        r = f[1:].decode(errors="replace")
        key, _, rest = r[1:].partition(" ")
        if r[0] == "@" and rest.startswith("> "):
            items[key] = parse_opts(key, rest[2:])
            say.progress(f"settings {len(items)}")
        elif r[0] == "=" and key in items:
            items[key]["value"] = rest
        else:
            end = int(r[6:]) if r.startswith("> end ") else -1
    caps = capabilities(cli)
    if end != len(items):
        items = {}
        keys = list_keys(cli)
        for i, k in enumerate(keys):
            say.progress("settings", i, len(keys))
            r = cli.run(f"opts {k}")
            if r.startswith("> "):
                items[k] = parse_opts(k, r[2:])
                if items[k]["kind"] and k not in WRITE_ONLY:
                    items[k]["value"] = cli.get(f"get {k}")
    for k, it in items.items():
        if it["more"]:   # its choices didn't fit next to the key: asked alone
            r = cli.run(f"opts {k}")
            if r.startswith("> "):
                alone = parse_opts(k, r[2:])
                it["choices"], it["more"] = alone["choices"], alone["more"]
        if it["kind"] == "list":
            names = [] if it["value"] == "none" else split_names(it["value"])
            if names[-1:] == ["..."]:
                names = get_list(cli, k, caps)
            it["value"] = names
    return list(items.values())


def save_setting(cli, it, value):
    """`value` for a setting of load_settings()'s: a list's names, else as text."""
    if it["kind"] == "list":
        set_list(cli, it["key"], value, capabilities(cli))
    else:
        cli.put(f"set {it['key']} {value}".rstrip())


def get_waypoints(cli):
    """The device's waypoints and how many it holds."""
    n, cap = (int(x) for x in cli.get("wpts").split("/"))
    out = []
    for i in range(1, n + 1):
        m = re.match(r"(-?[\d.]+),(-?[\d.]+) ?(.*)$", cli.get(f"get wpt.{i}"))
        if m:
            out.append({"lat": float(m[1]), "lon": float(m[2]), "name": m[3]})
    return out, cap


def get_contacts(dev):
    """Every contact's bytes: key 32, type, flags, path length, path 64, name 32, then u32 last
    advert, i32 latitude and longitude (1e-6), u32 changed."""
    out, expect = [], None
    dev.send(bytes([CMD_GET_CONTACTS]))
    while True:
        f = dev.read_frame(15.0)
        if f is None:
            raise DeviceError("no answer from the device")
        if f[0] == 1 and len(f) <= 2:   # an error frame
            raise DeviceError(f"contacts: error {f[1] if len(f) > 1 else 0}", f[1] if len(f) > 1 else 0)
        if f[0] == RESP_CONTACTS_START and len(f) >= 5:
            expect = struct.unpack_from("<I", f, 1)[0]   # how many the device holds
        elif f[0] == RESP_CONTACT:
            out.append(f[1:])
            say.progress(f"contacts {len(out)}")
        elif f[0] == RESP_END_OF_CONTACTS:
            break
    if expect is not None and len(out) != expect:
        # Frames lost on the way: the list read again (a backup's step is tried again).
        raise DeviceError(f"{len(out)} of {expect} contacts came")
    return out


def coordinates(s):
    """(lat, lon, what follows) of a text that begins with a place, as map apps copy it -- 50.06143, 19.93658 or
    50°03'41.1"N 19°56'11.7"E, a decimal comma too -- or None. The same forms as the site takes."""
    s = s.strip()
    for a, b in ("′'", "’'", '″"', '”"'):
        s = s.replace(a, b)
    s = re.sub(r"^(-?\d+),(\d+)(\s*°?\s*[NS]?\s*)(;\s*|,\s+|\s)\s*(-?\d+),(\d+)(?![\d.,])", r"\1.\2\3 \5.\6", s, flags=re.I)
    s = re.sub(r"(\d),(\d+)(?=\s*['\"])", r"\1.\2", s)   # 41,1" in degrees, minutes, seconds
    side = lambda v, h: -abs(v) if (h or "").upper() in ("S", "W") else v
    dms = r"(\d+)\s*°\s*(?:(\d+(?:\.\d+)?)\s*'\s*)?(?:(\d+(?:\.\d+)?)\s*\"\s*)?([NSEW])"
    m = re.match(rf"{dms}\s*,?\s*{dms}(?:[\s,;]+(.*))?$", s, re.I)
    if m:
        val = lambda g: int(g[0]) + float(g[1] or 0) / 60 + float(g[2] or 0) / 3600
        la, lo = m.groups()[:4], m.groups()[4:8]
        if la[3].upper() in "EW":
            la, lo = lo, la
        if la[3].upper() not in "NS" or lo[3].upper() not in "EW":
            return None
        lat, lon, rest = side(val(la), la[3]), side(val(lo), lo[3]), m[9]
    else:
        m = re.match(r"(-?\d+(?:\.\d+)?)\s*°?\s*(?:([NS])(?![a-z]))?\s*[,;\s]\s*(-?\d+(?:\.\d+)?)\s*°?(?:\s*([EW])(?![a-z]))?(?:[\s,;]+(.*))?$", s, re.I)
        if not m:
            return None
        lat, lon, rest = side(float(m[1]), m[2]), side(float(m[3]), m[4]), m[5]
    return (lat, lon, (rest or "").strip()) if abs(lat) <= 90 and abs(lon) <= 180 else None


def fit_label(name):
    return cut_utf8(re.sub(r"\s+", " ", name or "").strip(), WPT_LABEL).decode().strip()


def add_waypoints(cli, wpts, report):
    """Append those not on the device yet (the same place, to a metre); counts (added, there, full)."""
    have, cap = get_waypoints(cli)
    added = there = full = 0
    for w in wpts:
        if any(abs(h["lat"] - w["lat"]) < 1e-5 and abs(h["lon"] - w["lon"]) < 1e-5 for h in have):
            there += 1
            continue
        if len(have) >= cap:
            full += 1
            continue
        name = fit_label(w.get("name")) or f"WP{len(have) + 1}"
        try:
            cli.put(f"set wpt.{len(have) + 1} {w['lat']:.6f},{w['lon']:.6f} {name}")
            have.append({"lat": w["lat"], "lon": w["lon"], "name": name})
            added += 1
        except DeviceError as e:
            if e.code is None:
                raise   # no answer: the caller's step is tried again
            report(f"  {name}: {e}")
    return added, there, full, cap


def wpt_summary(lead, added, there, full, cap):
    return (f"{lead} {added}" + (f", {there} already there" if there else "")
            + (f", {full} didn't fit (the device holds {cap})" if full else "") + ".")


def parse_pages(r):
    shown, _, hidden = r.partition("| hidden:")
    names = lambda s: [x.strip() for x in s.split(",") if x.strip()]
    return names(shown), names(hidden)


# ── Backup: the whole device, as the configurator's Backup tab ────────────────
# The same file both ways (configure.js, "Backup"): version 2 holds the
# contacts, channels, scopes, routes, WiFi networks and the battery curve too;
# with a password the whole of it is sealed (AES-GCM, the key from PBKDF2) and
# it also holds the identity key, the WiFi and the room passwords. Each restore step can
# run twice without harm (contacts and channels put by key and slot, lists put
# right with "+" / "-", a route already there left alone), so a run cut short
# is run again.
CMD_GET_CONTACTS, CMD_ADD_UPDATE_CONTACT = 4, 9
CMD_EXPORT_KEY, CMD_IMPORT_KEY = 23, 24
CMD_GET_CHANNEL, CMD_SET_CHANNEL, CMD_ROUTE = 31, 32, 0x7D
RESP_CONTACTS_START = 2
RESP_OK, RESP_CONTACT, RESP_END_OF_CONTACTS, RESP_PRIVATE_KEY, RESP_CHANNEL_INFO = 0, 3, 4, 14, 18
ERR_NOT_FOUND, ERR_TABLE_FULL, ERR_BAD_STATE = 2, 3, 4
R_INFO, R_GET, R_BEGIN, R_DATA, R_END, R_ABORT, R_READ = 0, 1, 2, 3, 4, 6, 7
KDF_ITERATIONS = 310000
PASSWORD_ENV = "SOLO_BACKUP_PASSWORD"
LOCK_PIN_ENV = "SOLO_LOCK_PIN"

# [part, what it is, put back unless left out]
BACKUP_PARTS = [
    ("key", "the identity key (the node becomes the one backed up)", False),
    ("identity", "name, Bluetooth name and PIN, time zone, fixed position, battery calibration", False),
    ("radio", "radio (frequency, bandwidth, SF, CR, TX power, delays)", True),
    ("channels", "channels", True),
    ("contacts", "contacts (added to those on the device)", True),
    ("scopes", "scopes", True),
    ("settings", "settings", True),
    ("home", "Home pages", True),
    ("messages", "quick messages", True),
    ("melodies", "melodies", True),
    ("waypoints", "waypoints (added to those on the device)", True),
    ("routes", "routes (added to those on the device)", True),
    ("wifi", "WiFi networks", True),
    ("battery", "battery curve", True),
    ("rooms", "room and repeater passwords", True),
    ("trails", "saved trails (into the empty places)", True),
]
# The radio's console-only values: (the name in the file, the command's).
RADIO_REST = [("txdelay", "txdelay"), ("direct_txdelay", "direct.txdelay"), ("agc_reset", "agc.reset.interval")]
PART_NAMES = [p for p, _, _ in BACKUP_PARTS]
# Settings that are actions, not values ("get" gives nothing back): never saved,
# and skipped on a restore -- an older file's empty lock.pin would take the
# screen lock off. As the firmware's (ui-core/BackupFile.h WRITE_ONLY).
WRITE_ONLY = {"lock.pin", "wifi.add"}


def cstr(b):
    return b.split(b"\0")[0].decode(errors="replace")


# ── Lists read and put in parts (Solo 2.5.1) ──
def capabilities(cli):
    """Solo 2.5.1 reads long lists in parts and has the scope commands: both told by "get scopes"."""
    try:
        cli.get("get scopes")
        return {"parts": True, "scopes": True}
    except DeviceError as e:
        if e.code is None:
            raise   # no answer, which says nothing about the firmware: the step is tried again
        return {"parts": False, "scopes": False}


def split_names(line):
    """The names of a list's line (firmware: ui-core/NameList.h). A comma in a name is "\\,"; a
    backslash before a comma, before another one or at the end is "\\\\"."""
    names, cur, i = [], "", 0
    while i <= len(line):
        if i == len(line) or line[i] == ",":
            if cur.strip():
                names.append(cur.strip())
            cur = ""
        elif line[i] == "\\" and line[i + 1:i + 2] in (",", "\\"):
            i += 1
            cur += line[i]
        else:
            cur += line[i]
        i += 1
    return names


def esc_name(name):
    """A name as it stands in a list's line (split_names the other way)."""
    return re.sub(r"\\(?=[,\\]|$)|,", lambda m: "\\" + m[0], name)


def split_wifi(line):
    """"name,password": the name as in a list, the password as it is."""
    m = re.match(r"(?:\\[,\\]|[^,])*", line)
    return "".join(split_names(m[0])), line[m.end() + 1:]


def get_list(cli, key, caps):
    """A list read whole ("get <key> <from>" after a part ending in "..."); older firmware gives
    one part, ending in "..." when cut."""
    names = []
    for _ in range(64):
        r = cli.get(f"get {key} {len(names)}" if names else f"get {key}")
        part = [] if r == "none" else split_names(r)
        more = part[-1:] == ["..."]
        if more:
            part.pop()
        if more and not part:
            break
        names += part
        if not more:
            return names
        if not caps["parts"]:
            return names + ["..."]   # before 2.5.1 the rest can't be read
    return names


def set_list(cli, key, want, caps):
    """A list put right by what's on it now: the missing names added, the extra ones taken
    off, a few a request; never cleared first, so a run cut short leaves no list empty."""
    if not caps["parts"]:
        cli.put(f"set {key} {','.join(map(esc_name, want))}" if want else f"set {key} none")
        return
    have = get_list(cli, key, caps)
    low = lambda xs: {x.lower() for x in xs}
    add = [w for w in want if w.lower() not in low(have)]
    off = [h for h in have if h.lower() not in low(want)]
    for sign, names in (("-", list(map(esc_name, off))), ("+", list(map(esc_name, add)))):
        i = 0
        while i < len(names):
            chunk = [names[i]]
            i += 1
            while i < len(names) and len(",".join(chunk)) + len(names[i]) < 120:
                chunk.append(names[i])
                i += 1
            cli.put(f"set {key} {sign}{','.join(chunk)}")


# ── Encryption, as the configurator's (WebCrypto) ──
def need_crypto():
    """Said before a password is typed and a whole device read."""
    try:
        import cryptography.hazmat.primitives.ciphers.aead   # noqa: F401
    except ImportError:
        sys.exit("An encrypted backup needs one more package, cryptography: run it with uv (uv run tools/solo), or pip install cryptography.")


def _aes(password, salt, iterations):
    from cryptography.hazmat.primitives import hashes
    from cryptography.hazmat.primitives.ciphers.aead import AESGCM
    from cryptography.hazmat.primitives.kdf.pbkdf2 import PBKDF2HMAC
    key = PBKDF2HMAC(algorithm=hashes.SHA256(), length=32, salt=salt, iterations=iterations).derive(password.encode())
    return AESGCM(key)


def seal(obj, password):
    salt, iv = os.urandom(16), os.urandom(12)
    data = _aes(password, salt, KDF_ITERATIONS).encrypt(iv, json.dumps(obj, ensure_ascii=False).encode(), None)
    b64 = lambda b: base64.b64encode(b).decode()
    return {"kdf": {"name": "PBKDF2", "hash": "SHA-256", "iterations": KDF_ITERATIONS, "salt": b64(salt)},
            "cipher": {"name": "AES-GCM", "iv": b64(iv)}, "data": b64(data)}


def unseal(enc, password):
    from cryptography.exceptions import InvalidTag
    aes = _aes(password, base64.b64decode(enc["kdf"]["salt"]), int(enc["kdf"]["iterations"]))
    try:
        return json.loads(aes.decrypt(base64.b64decode(enc["cipher"]["iv"]), base64.b64decode(enc["data"]), None))
    except InvalidTag:
        return None


def ask_password(args, new):
    need_crypto()
    if args.password_env:
        pw = os.environ.get(PASSWORD_ENV)
        if not pw:
            sys.exit(f"--password-env: {PASSWORD_ENV} is not set.")
        return pw
    pw = say.teller.secret("Backup password")
    if new and pw and say.teller.secret("Again") != pw:
        sys.exit("The two passwords differ.")
    return pw


# ── The identity key, through the screen lock's PIN ──
def with_pin(dev, head, code, args):
    """The key's frame, with the screen-lock PIN after it when the device asks for one
    (BAD_STATE): from SOLO_LOCK_PIN, else typed. None when no PIN is given."""
    try:
        return dev.ask(head, code)
    except DeviceError as e:
        if e.code != ERR_BAD_STATE:
            raise
    pin = os.environ.get(LOCK_PIN_ENV)
    for tries in range(5):
        if not pin:
            if not say.teller.can_ask():
                return None
            pin = say.teller.secret("Wrong PIN, again (five wrong ones: 30 s of refusals)" if tries
                                    else "The device's screen is locked: its PIN for the identity key")
            if not pin:
                return None
        try:
            return dev.ask(head + pin.encode(), code)
        except DeviceError as e:
            if e.code != ERR_BAD_STATE:
                raise
        pin = None
    return None


# ── Steps, tried again when an answer was lost ──
RECONNECT_S = 120


def reconnect(dev, label, why):
    """Waits for a device that went (a cable pulled, out of Bluetooth's reach) and opens it again:
    what was done stays done, and the steps go on from the one that broke."""
    end = time.time() + RECONNECT_S
    while (left := end - time.time()) > 0:
        say.progress(f"The device went at {label}: connect it again, it goes on from there ({left:.0f} s)")
        time.sleep(1)
        try:
            dev.reopen()
            companion.device_info(dev)
            return
        except (DeviceError, SystemExit) + PORT_GONE:
            pass
    say.done()
    sys.exit(f"The device went at {label} ({why}). Connect it and run it again: what's done stays.")


def run_steps(steps, dev):
    """Each (label, fn) in turn; one that got no answer (a code-less DeviceError) is tried twice
    more, a device that went waited for. Raises SystemExit naming the step when it still fails."""
    for at, (label, fn) in enumerate(steps):
        tries = 0
        while True:
            say.progress(label, at, len(steps))
            try:
                fn()
                break
            except DeviceError as e:
                if e.code is not None or tries == 2:
                    say.done()
                    sys.exit(f"Stopped at {label}: {e}. Run it again: each step can be done twice.")
                tries += 1
                time.sleep(1)
            except PORT_GONE as e:
                reconnect(dev, label, e)
    say.done()


def number(cli, key):
    """A number the console gives; None where it doesn't."""
    r = cli.run(f"get {key}")
    if not re.fullmatch(r"> -?\d+(\.\d+)?", r):
        return None
    v = float(r[2:])
    return int(v) if v.is_integer() else v


# ── Save ──
def export_steps(dev, cli, info, out, password, args):
    caps = {}
    s = []
    add = lambda label: (lambda fn: s.append((label, fn)) or fn)

    @add("name and radio")
    def _():
        out["device"] = {k: info[k] for k in ("board", "firmware")}
        r = cli.run("get tz.offset")
        tz = float(r[2:]) if r.startswith("> ") else 0.0
        out["identity"] = {"name": cli.get("get name"), "tz": int(tz) if tz.is_integer() else tz}
        r = cli.run("get pin")
        if re.fullmatch(r"> \d{6}", r):
            out["identity"]["pin"] = r[2:]
        r = cli.run("get ble.name")
        if r.startswith("> "):   # "": from the name
            out["identity"]["ble"] = "" if r[2:] == f"MeshCore-{out['identity']['name']}" else r[2:]
        lat, lon, adc = (number(cli, k) for k in ("lat", "lon", "adc.multiplier"))
        if lat or lon:
            out["identity"].update(lat=lat, lon=lon)
        if adc is not None:
            out["identity"]["adc"] = adc
        freq, bw, sf, cr = (float(x) for x in cli.get("get radio").split(","))
        out["radio"] = {"freq": freq, "bw": bw, "sf": int(sf), "cr": int(cr), "tx": int(cli.get("get tx"))}
        for k, cmd in RADIO_REST:
            v = number(cli, cmd)
            if v is not None:
                out["radio"][k] = v
        caps.update(capabilities(cli))

    @add("identity key")
    def _():
        if not password:
            out["skipped"].append("identity key (no password)")
            return
        try:
            f = with_pin(dev, bytes([CMD_EXPORT_KEY]), RESP_PRIVATE_KEY, args)
        except DeviceError as e:
            if e.code == "disabled":
                out["skipped"].append("identity key (this firmware doesn't give it out)")
                return
            raise
        if f is None:
            out["skipped"].append("identity key (the screen PIN wasn't given)")
        else:
            out["key"] = f[1:65].hex()

    @add("channels")
    def _():
        out["channels"] = []
        for i in range(64):
            try:
                f = dev.ask(bytes([CMD_GET_CHANNEL, i]), RESP_CHANNEL_INFO)
            except DeviceError as e:
                if e.code == ERR_NOT_FOUND:
                    break
                raise
            name, secret = cstr(f[2:34]), f[34:50]
            if name or any(secret):
                out["channels"].append({"idx": i, "name": name, "secret": secret.hex()})

    @add("contacts")
    def _():
        out["contacts"] = [f.hex() for f in get_contacts(dev)]   # CMD_ADD_UPDATE_CONTACT's own bytes

    @add("scopes")
    def _():
        if not caps["scopes"]:
            return
        sc = {"list": get_list(cli, "scopes", caps), "default": cli.get("get scope.default"), "channels": {}}
        for c in out.get("channels", []):
            r = cli.run(f"get scope.ch.{c['idx']}")
            if r.startswith("> ") and r[2:] != "Default":
                sc["channels"][str(c["idx"])] = r[2:]
        out["scopes"] = sc

    @add("settings")
    def _():
        out["settings"], skipped = read_settings(cli, say.progress, caps)
        out["skipped"] += skipped

    @add("Home pages")
    def _():
        try:
            out["home"] = {"pages": parse_pages(cli.get("pages"))[0]}
        except DeviceError as e:
            if e.code is None:
                raise
            # a colour screen: Home is arranged on the device

    @add("quick messages")
    def _():
        try:
            out["messages"] = [cli.get(f"get msg.{i}") for i in range(1, 11)]
        except DeviceError as e:
            if e.code is None:
                raise

    @add("melodies")
    def _():
        try:
            out["melodies"] = {}
            for sl in (1, 2):
                bpm, notes = get_melody(cli, sl)
                out["melodies"][str(sl)] = {"bpm": bpm, "notes": hex_notes(notes)}
        except DeviceError as e:
            out.pop("melodies", None)
            if e.code is None:
                raise

    @add("waypoints")
    def _():
        try:
            wp, _ = get_waypoints(cli)
        except DeviceError as e:
            if e.code is None:
                raise
            return
        if wp:
            out["waypoints"] = wp

    @add("routes")
    def _():
        try:
            info_f = dev.ask(bytes([CMD_ROUTE, R_INFO]), CMD_ROUTE)
        except DeviceError as e:
            if e.code is None:
                raise
            return
        slots, used = info_f[3], struct.unpack_from("<I", info_f, 6)[0]
        routes = []
        for sl in range(slots):
            if not used & (1 << sl):
                continue
            g = dev.ask(bytes([CMD_ROUTE, R_GET, sl]), CMD_ROUTE)
            count = struct.unpack_from("<H", g, 3)[0]
            r = {"name": g[10:].decode(errors="replace"), "flags": g[9], "points": []}
            while len(r["points"]) < count:
                at = len(r["points"])
                try:
                    f = dev.ask(bytes([CMD_ROUTE, R_READ, sl, at & 0xFF, at >> 8]), CMD_ROUTE)
                except DeviceError as e:
                    if e.code is None:
                        raise
                    out["skipped"].append("routes (this firmware can't read them back: Solo 2.5.1 or newer)")
                    return
                n = f[5]
                if not n:
                    break
                for k in range(n):
                    r["points"].append(list(struct.unpack_from("<iih", f, 6 + 10 * k)))
                say.progress(f"routes {r['name']} {len(r['points'])}/{count}")
            routes.append(r)
        out["routes"] = routes

    @add("saved trails")
    def _():
        info = trail_info(dev)
        trails = []
        for i in range(1, (info["slots"] if info else 0) + 1):
            pts, h = trail_read(dev, i, lambda n, of: say.progress(f"saved trails {n}/{of}"))
            if pts:
                trails.append({"secs": h["secs"], "points": pts})
        if trails:
            out["trails"] = trails

    @add("WiFi networks")
    def _():
        names = out.get("settings", {}).get("wifi.networks")
        if not isinstance(names, list) or not names:
            return
        if not password:
            out["skipped"].append("WiFi passwords (no password)")
            return
        wifi = []
        for i in range(1, len(names) + 1):
            r = cli.run(f"get wifi.net.{i}")
            if not r.startswith("> "):
                out["skipped"].append(f"WiFi passwords ({r})")
                return
            ssid, pw = split_wifi(r[2:])
            wifi.append({"ssid": ssid, "pass": pw})
        out["wifi"] = wifi

    @add("battery curve")
    def _():
        r = cli.run("get batt.curve.src")
        if r.startswith("> ") and r[2:] != "builtin":
            out["battery"] = {"curve": cli.get("get batt.curve"), "src": r[2:]}

    @add("room passwords")
    def _():
        r = cli.run("get room.pw")   # Solo 2.6
        if not re.fullmatch(r"> [1-9]\d*", r):
            return
        if not password:
            out["skipped"].append("room passwords (no password)")
            return
        rooms = []
        for i in range(1, int(r[2:]) + 1):
            r = cli.run(f"get room.pw.{i}")
            if not r.startswith("> "):
                out["skipped"].append(f"room passwords ({r})")
                return
            node, _, pw = r[2:].partition(",")
            rooms.append({"key": node, "pass": pw})
        out["rooms"] = rooms

    return s


def cmd_export(args):
    password = ask_password(args, new=True) if args.encrypt else ""
    dev, info = connect(args.port)
    out = {"format": FORMAT, "version": 2,
           "saved": datetime.datetime.now(datetime.timezone.utc).isoformat(timespec="milliseconds").replace("+00:00", "Z"),
           "skipped": []}
    with dev:
        cli = Cli(dev)
        run_steps(export_steps(dev, cli, info, out, password, args), dev)
    name = args.file
    if not name:   # never over an earlier one of the same day
        base = "solo-backup_{}_{}".format(
            re.sub(r"[^\w.-]+", "_", out["identity"]["name"] or "device")[:24], datetime.date.today().isoformat())
        name, k = f"{base}.json", 2
        while Path(name).exists():
            name, k = f"{base}_{k}.json", k + 1
    f = ({"format": FORMAT, "version": 2, "saved": out["saved"], "device": out["device"], "name": out["identity"]["name"],
          "encrypted": seal(out, password)} if password else out)
    Path(name).write_text(json.dumps(f, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    if password:
        os.chmod(name, 0o600)
    n = lambda k: len(out.get(k) or [])
    print(f"Saved {name}{', encrypted' if password else ''}: {n('contacts')} contacts, {n('channels')} channels, "
          f"{n('routes')} routes, {len(out.get('settings', {}))} settings" + (", the identity key" if "key" in out else "") + ".")
    if out["skipped"]:
        print("Left out: " + "; ".join(out["skipped"]) + ".")


# ── Load ──
def open_backup(path, args):
    try:
        d = json.loads(Path(path).read_text(encoding="utf-8"))
    except (OSError, ValueError) as e:
        sys.exit(f"Can't read {path}: {e}")
    if not isinstance(d, dict) or d.get("format") != FORMAT:
        sys.exit(f"{path} isn't a Solo configurator backup.")
    if d.get("encrypted"):
        inner = unseal(d["encrypted"], ask_password(args, new=False))
        if inner is None:
            sys.exit("Wrong password (or the file is damaged).")
        d = inner
    return d


def has_part(d, k):
    v = d.get(k)
    return bool(v) and not (isinstance(v, (list, dict)) and not v)


def apply_steps(dev, cli, d, want, tally, args, board):
    caps = {}
    s = []
    add = lambda label: (lambda fn: s.append((label, fn)) or fn)

    def refused(e, label):
        tally["bad"] += 1
        print(f"\r  {label}: {e}".ljust(50))

    def run(cmd, label=None):
        """A console command; a refusal is reported and the run goes on, a lost answer goes up
        (the step is tried again)."""
        try:
            cli.put(cmd)
            tally["ok"] += 1
            return True
        except DeviceError as e:
            if e.code is None:
                raise
            refused(e, label or cmd)
            return False

    @add("checking the firmware")
    def _():
        caps.update(capabilities(cli))

    if "key" in want:
        @add("identity key")
        def _():
            try:
                f = with_pin(dev, bytes([CMD_IMPORT_KEY]) + bytes.fromhex(d["key"]), RESP_OK, args)
            except DeviceError as e:
                if e.code is None:
                    raise
                refused("this firmware doesn't accept one" if e.code == "disabled" else e, "identity key")
                return
            if f is None:
                refused("the screen PIN wasn't given", "identity key")
            else:
                tally["ok"] += 1

    if "identity" in want:
        @add("name, PIN and time zone")
        def _():
            i = d["identity"]
            if i.get("name"):
                run(f"set name {i['name']}")
            if i.get("pin"):
                run(f"set pin {i['pin']}", "set pin")
            if "tz" in i:
                run(f"set tz.offset {i['tz']}")
            if "ble" in i:
                run(f"set ble.name {i['ble']}".strip(), "set ble.name")
            for k in ("lat", "lon"):
                if k in i:
                    run(f"set {k} {i[k]:.6f}")
            # The battery reading's scale is the board's: not onto another kind.
            if "adc" in i and (d.get("device") or {}).get("board") == board and number(cli, "adc.multiplier") not in (None, i["adc"]):
                run(f"set adc.multiplier {i['adc']}")

    if "radio" in want:
        @add("radio")
        def _():
            r = d["radio"]
            run(f"set radio {r['freq']},{r['bw']},{r['sf']},{r['cr']}")
            if "tx" in r:
                run(f"set tx {r['tx']}")
            for k, cmd in RADIO_REST:
                if k in r:
                    run(f"set {cmd} {r[k]}")

    if "channels" in want:
        for c in d["channels"]:
            def put_channel(c=c):
                f = bytearray(50)
                f[0], f[1] = CMD_SET_CHANNEL, c["idx"]
                name = cut_utf8(c["name"], 31)
                f[2:2 + len(name)] = name
                f[34:50] = bytes.fromhex(c["secret"])[:16].ljust(16, b"\0")
                try:
                    dev.ask(bytes(f), RESP_OK)
                    tally["ok"] += 1
                except DeviceError as e:
                    if e.code is None:
                        raise
                    refused("no such slot here", f"channel {c['idx'] + 1} {c['name']}")
            s.append((f"channel {c['idx'] + 1}: {c['name']}", put_channel))

    if "contacts" in want:
        # Favourites first: when the device holds fewer, they're the ones kept.
        fav = lambda h: int(h[66:68], 16) & 1
        todo = [h for h in d["contacts"] if fav(h)] + [h for h in d["contacts"] if not fav(h)]
        state = {"at": 0, "full": False}   # a step tried again goes on from where it was

        def put_contacts(end):
            while state["at"] < end and not state["full"]:
                body = bytes.fromhex(todo[state["at"]])
                try:
                    dev.ask(bytes([CMD_ADD_UPDATE_CONTACT]) + body, RESP_OK)
                    tally["ok"] += 1
                except DeviceError as e:
                    if e.code is None:
                        raise
                    if e.code == ERR_TABLE_FULL:
                        state["full"] = True
                        refused(f"the device is full, {len(todo) - state['at']} left out", "contacts")
                        return
                    refused(e, f"contact {cstr(body[99:131])}")
                state["at"] += 1
        for i in range(0, len(todo), 25):
            end = min(i + 25, len(todo))
            s.append((f"contacts {i + 1}-{end} of {len(todo)}", lambda end=end: put_contacts(end)))

    if "scopes" in want:
        @add("scopes")
        def _():
            if not caps["scopes"]:
                refused("this firmware has no scope commands (Solo 2.5.1 or newer)", "scopes")
                return
            sc = d["scopes"]
            try:
                set_list(cli, "scopes", sc["list"], caps)
                tally["ok"] += 1
            except DeviceError as e:
                if e.code is None:
                    raise
                refused(e, "scopes")
            run(f"set scope.default {sc['default']}")
            for idx, v in (sc.get("channels") or {}).items():
                run(f"set scope.ch.{idx} {v}")

    if "settings" in want:
        entries = list(d["settings"].items())
        def put_settings(part):
            for k, v in part:
                if k == "wifi.networks":
                    continue   # the networks come with their passwords (wifi below)
                if k in WRITE_ONLY:
                    continue   # an action, not a value (an older file's empty lock.pin: the lock off)
                if isinstance(v, list):
                    if v[-1:] == ["..."]:
                        refused("cut short in the file, left as it is", k)
                        continue
                    try:
                        set_list(cli, k, v, caps)
                        tally["ok"] += 1
                    except DeviceError as e:
                        if e.code is None:
                            raise
                        refused(e, f"set {k}")
                elif isinstance(v, str) and re.fullmatch(r"#(text|list|pick)(:\d+)?", v):
                    continue   # an older config.py's file: a marker, not a value
                else:
                    run(f"set {k} {v}")
        for i in range(0, len(entries), 10):
            part = entries[i:i + 10]
            s.append((f"settings {i + 1}-{i + len(part)} of {len(entries)}", lambda part=part: put_settings(part)))

    if "home" in want:
        s.append(("Home pages", lambda: run("set pages " + ", ".join(d["home"]["pages"]))))

    if "messages" in want:
        @add("quick messages")
        def _():
            for i, m in enumerate(d["messages"][:10], 1):
                run(f"set msg.{i} {m}" if m else f"set msg.{i}", f"set msg.{i}")

    if "melodies" in want:
        @add("melodies")
        def _():
            for sl in ("1", "2"):
                m = d["melodies"].get(sl)
                if m:
                    run(f"set melody.{sl} {m['bpm']} {m.get('notes', '')}".strip(), f"set melody.{sl}")

    if "waypoints" in want:
        @add("waypoints")
        def _():
            added, there, full, cap = add_waypoints(cli, d["waypoints"], lambda t: refused(t.strip(), "waypoint"))
            tally["ok"] += added
            if full:
                refused(f"{full} didn't fit (the device holds {cap})", "waypoints")

    if "routes" in want:
        for r in d["routes"]:
            def put_route(r=r):
                info = dev.ask(bytes([CMD_ROUTE, R_INFO]), CMD_ROUTE)
                slots, used, per = info[3], struct.unpack_from("<I", info, 6)[0], info[10] or 16
                for sl in range(slots):   # already there (a run before this one broke later): left
                    if used & (1 << sl):
                        g = dev.ask(bytes([CMD_ROUTE, R_GET, sl]), CMD_ROUTE)
                        if struct.unpack_from("<H", g, 3)[0] == len(r["points"]) and g[10:] == cut_utf8(r["name"], 23):
                            return
                n = len(r["points"])
                try:
                    dev.ask(bytes([CMD_ROUTE, R_BEGIN, 0xFF, n & 0xFF, n >> 8, r["flags"] & 1]) + cut_utf8(r["name"], 23), CMD_ROUTE)
                except DeviceError as e:
                    if e.code is None:
                        raise
                    refused("no room or no free slot" if e.code == ERR_TABLE_FULL else e, f"route {r['name']}")
                    return
                try:
                    for i in range(0, n, per):
                        chunk = r["points"][i:i + per]
                        f = bytes([CMD_ROUTE, R_DATA, i & 0xFF, i >> 8, len(chunk)]) + b"".join(
                            struct.pack("<iih", *p) for p in chunk)
                        dev.ask(f, RESP_OK)
                    dev.ask(bytes([CMD_ROUTE, R_END]), CMD_ROUTE)
                    tally["ok"] += 1
                except DeviceError as e:
                    try:
                        dev.ask(bytes([CMD_ROUTE, R_ABORT]), RESP_OK)
                    except DeviceError:
                        pass
                    if e.code is None:
                        raise
                    refused("no room" if e.code == ERR_TABLE_FULL else e, f"route {r['name']}")
            s.append((f"route {r['name']}", put_route))

    if "trails" in want:
        for k, t in enumerate(d["trails"]):
            def put_trail(t=t, name=f"saved trail {k + 1}"):
                info = trail_info(dev)
                if not info or not info["slots"]:
                    refused("this firmware can't take one: Solo 2.6 or newer", name)
                    return
                for i in range(1, info["slots"] + 1):   # already there: left
                    h = trail_head(dev, i)
                    if h and (h["count"], h["from"], h["to"]) == (len(t["points"]), t["points"][0][2], t["points"][-1][2]):
                        return
                if len(t["points"]) > info["max_points"]:
                    refused(f"{len(t['points'])} points, this device holds {info['max_points']}", name)
                    return
                try:
                    trail_put(dev, t["secs"], t["points"])
                    tally["ok"] += 1
                except DeviceError as e:
                    if e.code is None:
                        raise
                    refused("the device holds two already, or no room" if e.code == ERR_TABLE_FULL else e, name)
            if t["points"]:
                s.append((f"saved trail {k + 1}", put_trail))

    if "wifi" in want:
        @add("WiFi networks")
        def _():
            for w in d["wifi"]:
                run(f"set wifi.add {esc_name(w['ssid'])},{w['pass']}", f"WiFi {w['ssid']}")

    if "battery" in want:
        s.append(("battery curve", lambda: run(f"set batt.curve {d['battery']['curve']}")))

    if "rooms" in want:
        @add("room passwords")
        def _():
            for x in d["rooms"]:
                run(f"set room.pw {x['key']},{x['pass']}", f"password of {x['key']}")
    return s


def cmd_import(args, d=None):
    d = d or open_backup(args.file, args)   # the menus have opened it already
    have = [p for p in PART_NAMES if has_part(d, p)]
    if args.only:
        want = [p.strip() for p in args.only.split(",") if p.strip()]
        bad = [p for p in want if p not in PART_NAMES]
        if bad:
            sys.exit(f"No part {', '.join(bad)}: parts are {', '.join(PART_NAMES)}")
    else:
        want = [p for p, _, on in BACKUP_PARTS if on] + (["identity"] if args.identity else []) + (["key"] if args.key else [])
    missing = [p for p in want if p not in have]
    want = [p for p in PART_NAMES if p in want and p in have]
    if args.only and missing:
        print(f"Not in the file: {', '.join(missing)}.")
    src = (d.get("identity") or {}).get("name") or "a device"
    board = (d.get("device") or {}).get("board")
    saved = str(d.get("saved") or "")[:10]
    print(f"{args.file}: {src}{f' ({board})' if board else ''}{f', saved {saved}' if saved else ''}.")
    print("Putting back: " + ", ".join(f"{p}{f' ({len(d[p])})' if isinstance(d[p], list) else ''}" for p in want) + ".")
    if not want:
        sys.exit("Nothing to put back.")
    if args.dry_run:
        return
    if "key" in want and not args.yes:
        print("The identity key makes this device the node that was backed up: other nodes and the app will take it\n"
              "for that one. Don't keep both devices on the air with the same key.")
        if not say.teller.confirm("Put the key on this device?"):
            sys.exit("Left as it is.")
    dev, info = connect(args.port)
    tally = {"ok": 0, "bad": 0}
    with dev:
        cli = Cli(dev)
        # One save at the end instead of one per key (older firmware: unknown, saves each).
        batch = cli.run("batch on") == "OK"
        try:
            run_steps(apply_steps(dev, cli, d, set(want), tally, args, info["board"]), dev)
        finally:
            if batch:
                try:
                    cli.run("batch off")
                except (DeviceError,) + PORT_GONE:
                    pass
    print(f"Done: {tally['ok']} put back" + (f", {tally['bad']} not (above)." if tally["bad"] else "."))


# ── Commands ──────────────────────────────────────────────────────────────────
def cmd_melody(args):
    if args.slot not in (1, 2):
        sys.exit("Melody 1 or 2.")
    dev, _ = connect(args.port)
    with dev:
        cli = Cli(dev)
        try:
            if not args.rtttl:
                bpm, notes = get_melody(cli, args.slot)
                print(to_rtttl(bpm, notes) if notes else f"(melody {args.slot} is empty)")
                return
            text = args.rtttl
            if text.strip().lower() == "clear":   # empty, its tempo kept
                bpm, _ = get_melody(cli, args.slot)
                cli.put(f"set melody.{args.slot} {bpm}")
                print(f"Melody {args.slot} emptied.")
                return
            if ":" not in text and Path(text).is_file():
                text = Path(text).read_text(encoding="utf-8").strip().splitlines()[0]
            try:
                bpm, notes, dropped = parse_rtttl(text)
            except ValueError as e:
                sys.exit(f"RTTTL: {e}")
            cli.put(f"set melody.{args.slot} {bpm} {hex_notes(notes)}".strip())
            print(f"Melody {args.slot}: {len(notes)} notes, {bpm} BPM" + (f"; {dropped} more left out (at most {MAX_NOTES})." if dropped else "."))
        except DeviceError as e:
            sys.exit(f"{e} (needs Solo 2.3 or newer)")


def cmd_pages(args):
    dev, _ = connect(args.port)
    with dev:
        cli = Cli(dev)
        try:
            if args.names:
                cli.put("set pages " + ", ".join(args.names))
            shown, hidden = parse_pages(cli.get("pages"))
        except DeviceError as e:
            if re.search(r"(?i)unknown", str(e)):
                sys.exit("This device sets its Home pages on the device itself.")
            sys.exit(str(e))
    print("Home: " + ", ".join(shown) + (f"\nHidden: {', '.join(hidden)}" if hidden else ""))


def gpx_waypoints(path):
    try:
        root = ET.parse(path).getroot()
    except (OSError, ET.ParseError) as e:
        sys.exit(f"Can't read {path}: {e}")
    out = []
    for el in root.iter():
        if el.tag.rsplit("}", 1)[-1] != "wpt":
            continue
        name = next((c.text or "" for c in el if c.tag.rsplit("}", 1)[-1] == "name"), "")
        try:
            out.append({"lat": float(el.get("lat")), "lon": float(el.get("lon")), "name": name.strip()})
        except (TypeError, ValueError):
            continue   # a <wpt> without a usable lat/lon
    return out


def cmd_waypoints(args):
    wpts = gpx_waypoints(args.gpx) if args.gpx else None
    if wpts is not None and not wpts:
        sys.exit(f"{args.gpx} has no waypoints.")
    dev, _ = connect(args.port)
    with dev:
        cli = Cli(dev)
        try:
            if args.delete:
                cli.put(f"set wpt.{args.delete}")
                print(f"Deleted waypoint {args.delete}.")
            if wpts:
                print(wpt_summary("Added", *add_waypoints(cli, wpts, print)))
            have, cap = get_waypoints(cli)
        except DeviceError as e:
            sys.exit(f"{e} (needs Solo 2.3 or newer)")
    print(f"Waypoints {len(have)}/{cap}:")
    for i, w in enumerate(have, 1):
        print(f"  {i:2}  {w['lat']:.5f},{w['lon']:.5f}  {w['name']}")
