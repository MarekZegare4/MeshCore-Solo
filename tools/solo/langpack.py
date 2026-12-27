"""
The device's language pack over USB: which one it has, put one on, take it
off. The same as the Solo site's configurator does (CMD_LANG). The pack is
made here from examples/companion_radio/i18n/po/<code>.po (tools/i18n.py) or
read from a file `tools/i18n.py pack` wrote.

Firmware side: examples/companion_radio/MyMeshLang.h and i18n/LangPack.h.
Needs a firmware with language packs: an ESP32 board flashed once over USB
with the full image (the "lang" partition comes with it), or an nRF52 board
with QSPI flash (the L1s, Watch13, GAT562 30S, T-Echo), where the pack is a file.
"""

import os
import struct
import sys
import time

import place
import say
from companion import DeviceError, connect

CMD_LANG = 0x7C
INFO, BEGIN, DATA, END, DELETE, ABORT = range(6)
RESP_OK = 0
STATES = {0: "takes packs", 1: "English only (this board takes no packs)",
          2: "no room for packs (ESP32: no \"lang\" partition, flash the full image over USB once)"}


def dev_info(dev):
    """The device's answer to INFO as a dict."""
    f = dev.ask(bytes([CMD_LANG, INFO]), CMD_LANG)
    state, max_size, per_frame, lid, count, size, made = struct.unpack_from("<BIBBIII", f, 3)
    code = f[22:30].split(b"\0", 1)[0].decode()
    name = f[30:].decode(errors="replace")
    return {"ver": f[2], "state": state, "max_size": max_size, "per_frame": per_frame,
            "id": lid, "count": count, "size": size, "made": made, "code": code, "name": name}


def texts():
    """tools/i18n.py, which makes the packs from the repository's translations."""
    tools = os.path.join(place.REPO, "tools")
    if tools not in sys.path:
        sys.path.append(tools)
    import i18n
    return i18n


def languages():
    """[(code, name, texts translated, texts)] of the repository's translations, or of the packs in the one file."""
    if place.packed:
        return [row[:4] for row in place.packed.LANGUAGES]
    return [(c, name, done, total) for _, c, _, name, _, done, total in texts().language_rows([])]


def make(code):
    """The pack for po/<code>.po, as tools/i18n.py pack writes it."""
    if place.packed:
        for row in place.packed.LANGUAGES:
            if row[0] == code:
                return row[4]
        raise SystemExit(f"No {code} pack in here; there are: {', '.join(row[0] for row in place.packed.LANGUAGES)}")
    i18n = texts()
    errors = []
    for lid, c, rule, name, rows, done, total in i18n.language_rows(errors):
        if c == code:
            if errors:
                raise SystemExit("\n".join("error: " + e for e in errors))
            return i18n.make_pack(lid, c, rule, name, rows, int(time.time()))
    raise SystemExit(f"no po/{code}.po")


def put(dev, data, info=None, progress=None):
    """Sends the pack; the language id END reports."""
    info = info or dev_info(dev)
    if info["state"] != 0:
        raise DeviceError(STATES.get(info["state"], f"state {info['state']}"))
    if len(data) > info["max_size"]:
        raise DeviceError(f"the pack is {len(data)} bytes, the device holds {info['max_size']}")
    per = info["per_frame"]
    dev.ask(bytes([CMD_LANG, BEGIN]) + struct.pack("<I", len(data)), CMD_LANG, timeout=10)   # erases first
    try:
        for at in range(0, len(data), per):
            dev.ask(bytes([CMD_LANG, DATA]) + struct.pack("<I", at) + data[at:at + per], RESP_OK)
            if progress:
                progress(min(at + per, len(data)), len(data))
        return dev.ask(bytes([CMD_LANG, END]), CMD_LANG, timeout=10)[2]
    except DeviceError:
        try:
            dev.ask(bytes([CMD_LANG, ABORT]), RESP_OK)
        except DeviceError:
            pass
        raise


def delete(dev):
    dev.ask(bytes([CMD_LANG, DELETE]), RESP_OK)


def describe(i):
    if i["state"] != 0:
        return STATES.get(i["state"], f"state {i['state']}")
    if not i["id"]:
        return "no pack: English"
    made = time.strftime("%Y-%m-%d", time.gmtime(i["made"]))
    return f"{i['name']} ({i['code']}), {i['count']} texts, {i['size']} bytes, made {made}"


def cmd_lang(args):
    data = None
    if args.what == "put":
        if not args.pack:
            sys.exit("Which one? A language code (made from po/<code>.po) or a pack file.")
        if os.path.exists(args.pack):
            with open(args.pack, "rb") as fh:
                data = fh.read()
        else:
            data = make(args.pack)
    dev, _ = connect(args.port)
    with dev:
        try:
            if data is not None:
                put(dev, data, progress=lambda n, of: say.progress("sending the pack", n, of))
            elif args.what == "delete":
                delete(dev)
            say.done()
            print(describe(dev_info(dev)))
        except DeviceError as e:
            say.done()
            sys.exit(f"error: {e}")
