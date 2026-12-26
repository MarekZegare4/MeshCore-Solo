#!/usr/bin/env python3
"""
A GPS trail from a Solo device over USB, as a GPX file: the one being recorded
or a saved one. The configurator does the same over USB or Bluetooth (Routes &
trail).

Usage:
    uv run tools/trail_export.py                # the one being recorded (or loaded); without one, the newest saved
    uv run tools/trail_export.py list           # what the device has
    uv run tools/trail_export.py saved          # the newest saved one
    uv run tools/trail_export.py saved2         # the one saved before it
    uv run tools/trail_export.py saved -o hike.gpx

Needs Solo 2.6 or newer. An older one sends the GPX itself: this script then
waits for Tools › Trail › Hold Enter › Trail file › Export on the device
(disconnect the companion app from USB first).

Firmware side: examples/companion_radio/MyMeshTrail.h
"""

import argparse
import os
import sys
import time
from datetime import datetime, timezone
from xml.sax.saxutils import escape

import serial

from companion import (Cli, DeviceError, TRAIL_NO_ALT, connect, trail_head, trail_info, trail_read)

GPX_START = b"<?xml"
GPX_END   = b"</gpx>"
DEFAULT_TIMEOUT_S = 30
OUT_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "gpx")
IDLE_S = 10   # nothing for this long in the middle: the device stopped sending
WHICH = {"live": 0, "saved": 1, "saved2": 2}


def parse_args():
    parser = argparse.ArgumentParser(description="A GPS trail from a Solo device over USB, as a GPX file")
    parser.add_argument("which", nargs="?", choices=["list", *WHICH],
                        help="list, live, saved (the newest saved), saved2 (the one before it)")
    parser.add_argument("--port", "-p", help="Serial port (default: auto-detect)")
    parser.add_argument("--out", "-o", help="Output file path (default: tools/gpx/trail_<when it began>.gpx)")
    parser.add_argument("--timeout", "-t", type=int, default=DEFAULT_TIMEOUT_S,
                        help=f"Older firmware: seconds to wait for the export (default: {DEFAULT_TIMEOUT_S})")
    return parser.parse_args()


def default_out_path(ts=0):
    os.makedirs(OUT_DIR, exist_ok=True)
    when = datetime.fromtimestamp(ts) if ts > 1000000000 else datetime.now()
    return os.path.join(OUT_DIR, when.strftime("trail_%Y-%m-%d_%H-%M-%S.gpx"))


# ── The trail read point by point ────────────────────────────────────────────

def utc(ts):
    return datetime.fromtimestamp(ts, timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def gpx(points, waypoints):
    """The same file as the device writes (Trail.h)."""
    out = ['<?xml version="1.0" encoding="UTF-8"?>',
           '<gpx version="1.1" creator="MeshCore" xmlns="http://www.topografix.com/GPX/1/1">']
    out += [f'<wpt lat="{w["lat"]}" lon="{w["lon"]}"><name>{escape(w["name"])}</name></wpt>' for w in waypoints]
    out.append("<trk><name>MeshCore Trail</name>")
    for i, (lat, lon, ts, alt, flags) in enumerate(points):
        if i == 0 or flags & 1:
            out.append(("</trkseg>\n" if i else "") + "<trkseg>")
        ele = "" if alt == TRAIL_NO_ALT else f"<ele>{alt}</ele>"
        out.append(f'<trkpt lat="{lat / 1e6:.6f}" lon="{lon / 1e6:.6f}">{ele}<time>{utc(ts)}</time></trkpt>')
    return "\n".join(out + ["</trkseg>", "</trk></gpx>", ""])


def describe(h):
    name = "live" if h["id"] == 0 else "saved" if h["id"] == 1 else f"saved{h['id']}"
    when = datetime.fromtimestamp(h["from"]).strftime("%Y-%m-%d %H:%M") if h["from"] > 1000000000 else "clock not set"
    dist = f"{h['meters']} m" if h["meters"] < 1000 else f"{h['meters'] / 1000:.2f} km"
    mins = h["secs"] // 60
    return (f"{name:<7} {when:<17} {dist:>9}  {mins // 60}:{mins % 60:02d} h  {h['count']} points"
            + ("  (recording)" if h["recording"] else ""))


def read_out(dev, info, args):
    if args.which == "list":
        heads = [h for h in (trail_head(dev, i) for i in range(info["slots"] + 1)) if h]
        print("\n".join(map(describe, heads)) if heads else "No trails on the device.")
        return
    tid = WHICH[args.which] if args.which else 0
    show = (lambda n, of: print(f"\rReading... {n} of {of} points", end="", file=sys.stderr, flush=True)) if sys.stderr.isatty() else None
    points, h = trail_read(dev, tid, show)
    if points is None and not args.which:
        points, h = trail_read(dev, 1, show)
    if points is None:
        sys.exit("No trails on the device." if not args.which else f"No {args.which} trail on the device (trail_export.py list shows what's there).")
    from config import get_waypoints
    try:
        waypoints = get_waypoints(Cli(dev))[0]
    except DeviceError as e:
        if e.code is None:
            raise
        waypoints = []
    path = args.out or default_out_path(h["from"])
    with open(path, "w", encoding="utf-8") as f:
        f.write(gpx(points, waypoints))
    if show:
        print("\r".ljust(50), end="\r", file=sys.stderr)
    print(describe(h))
    print(f"Saved to {path}")


# ── Older firmware: the GPX the device sends on its own ──────────────────────

def wait_for_header(ser, timeout_s):
    """Drain bytes until we see the GPX start marker. Returns the buffered
    chunk that *includes* `<?xml` (or None on timeout)."""
    deadline = time.time() + timeout_s
    window = bytearray()
    while time.time() < deadline:
        window += ser.read(256)
        idx = window.find(GPX_START)
        if idx >= 0:
            return bytes(window[idx:])
        window = window[-len(GPX_START):]   # anything earlier can't be the start of a marker
    return None


def stream_until_footer(ser, initial, out_file):
    """Write the GPX to out_file up to `</gpx>`: (bytes written, whether it came to the end)."""
    data = bytearray(initial)
    shown = 0
    last = time.time()
    while data.find(GPX_END, max(0, len(data) - 300)) < 0:
        chunk = ser.read(256)
        if chunk:
            data += chunk
            last = time.time()
            if len(data) - shown >= 1024:
                print(f"\rReceiving... ({len(data)} B)", end="", flush=True)
                shown = len(data)
        elif time.time() - last > IDLE_S:
            out_file.write(data)
            return len(data), False
    end = data.find(GPX_END) + len(GPX_END)
    out_file.write(data[:end] + b"\n")
    return end, True


def capture(port, args):
    try:
        ser = serial.Serial(port, 115200, timeout=0.2)
    except serial.SerialException as e:
        sys.exit(f"Error opening serial port: {e}")
    with ser:
        print("This firmware sends the GPX on its own. On the device: Tools › Trail › Hold Enter › Trail file ›")
        print("    Export (live)   the current trail")
        print("    Export (saved)  the saved one")
        print(f"Waiting for it (up to {args.timeout} s)...", flush=True)
        initial = wait_for_header(ser, args.timeout)
        if initial is None:
            print(f"Nothing came in {args.timeout} s.")
            sys.exit(2)
        out_path = args.out or default_out_path()
        with open(out_path, "wb") as f:
            total, whole = stream_until_footer(ser, initial, f)
    if not whole:
        print(f"\nThe device stopped before the end: {out_path} holds a part ({total} bytes). Export again.")
        sys.exit(3)
    print(f"\nSaved {total} bytes to {out_path}")


def main():
    args = parse_args()
    dev, _ = connect(args.port)
    with dev:
        info = trail_info(dev)
        if info:
            read_out(dev, info, args)
            return
        port = dev.port
    if args.which:
        sys.exit("Choosing a trail needs Solo 2.6 or newer.")
    capture(port, args)


if __name__ == "__main__":
    try:
        main()
    except DeviceError as e:
        sys.exit(f"The device stopped answering: {e}")
