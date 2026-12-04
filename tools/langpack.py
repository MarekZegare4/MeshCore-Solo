#!/usr/bin/env python3
"""
The device's language pack over USB: which one it has, put one on, take it
off. The same as the Solo site's configurator does (CMD_LANG). The pack is
made here from examples/companion_radio/i18n/po/<code>.po (tools/i18n.py) or
read from a file `tools/i18n.py pack` wrote.

Usage:
    uv run tools/langpack.py info
    uv run tools/langpack.py put pl                 # made from po/pl.po now
    uv run tools/langpack.py put build/i18n/lang-pl.bin
    uv run tools/langpack.py delete                 # English again
    uv run tools/langpack.py --port /dev/cu.usbmodem1101 info

Firmware side: examples/companion_radio/MyMeshLang.h and i18n/LangPack.h.
Needs a firmware with language packs: an ESP32 board flashed once over USB
with the full image (the "lang" partition comes with it), or an nRF52 board
with QSPI flash (the L1s, Watch13, GAT562 30S, T-Echo), where the pack is a file.
"""

import argparse
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from companion import Companion, DeviceError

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


def make(code):
    """The pack for po/<code>.po, as tools/i18n.py pack writes it."""
    import i18n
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


def main():
    ap = argparse.ArgumentParser(description="The device's language pack over USB")
    ap.add_argument("--port", "-p", help="serial port (default: auto-detect)")
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("info")
    p = sub.add_parser("put")
    p.add_argument("pack", help="a language code (made from po/<code>.po) or a pack file")
    sub.add_parser("delete")
    args = ap.parse_args()

    data = None
    if args.cmd == "put":
        if os.path.exists(args.pack):
            with open(args.pack, "rb") as fh:
                data = fh.read()
        else:
            data = make(args.pack)
    with Companion(args.port) as dev:
        try:
            if args.cmd == "info":
                print(describe(dev_info(dev)))
            elif args.cmd == "put":
                def bar(n, total):
                    print(f"\r{n}/{total} bytes", end="", flush=True)
                put(dev, data, progress=bar)
                print()
                print(describe(dev_info(dev)))
            elif args.cmd == "delete":
                delete(dev)
                print(describe(dev_info(dev)))
        except DeviceError as e:
            sys.exit(f"error: {e}")


if __name__ == "__main__":
    main()
