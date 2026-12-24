#!/usr/bin/env python3
"""
Capture a GPX track from a Solo device over USB serial.

Usage:
    uv run tools/trail_export.py [--port PORT] [--out OUT]

The device prints raw GPX 1.1 XML to the USB-CDC serial port when the user
selects Tools › Trail › Hold Enter › Export (live) or Export (saved).
This script waits for the `<?xml` start, captures bytes until `</gpx>`,
and writes them to a timestamped file in `tools/gpx/`.

> Tip: disconnect the companion app first if you are using it over USB —
> the raw GPX stream will otherwise look like garbage frames to the app.
> If the app is connected over BLE the export is safe; USB receive is
> ignored while BLE is connected.
"""

import argparse
import os
import sys
import time
from datetime import datetime

import serial

from companion import find_port

GPX_START = b"<?xml"
GPX_END   = b"</gpx>"
DEFAULT_TIMEOUT_S = 30
OUT_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "gpx")
IDLE_S = 10   # nothing for this long in the middle: the device stopped sending


def parse_args():
    parser = argparse.ArgumentParser(
        description="Capture a GPX trail dump from a Solo device over USB serial"
    )
    parser.add_argument("--port", "-p", help="Serial port (default: auto-detect)")
    parser.add_argument(
        "--out", "-o",
        help="Output file path (default: tools/gpx/trail_<timestamp>.gpx)",
    )
    parser.add_argument(
        "--timeout", "-t", type=int, default=DEFAULT_TIMEOUT_S,
        help=f"Seconds to wait for the GPX header before giving up (default: {DEFAULT_TIMEOUT_S})",
    )
    return parser.parse_args()


def default_out_path():
    os.makedirs(OUT_DIR, exist_ok=True)
    stamp = datetime.now().strftime("trail_%Y-%m-%d_%H-%M-%S.gpx")
    return os.path.join(OUT_DIR, stamp)


def wait_for_header(ser, timeout_s):
    """Drain bytes until we see the GPX start marker. Returns the buffered
    chunk that *includes* `<?xml` (or None on timeout)."""
    deadline = time.time() + timeout_s
    window = bytearray()
    while time.time() < deadline:
        chunk = ser.read(256)
        if chunk:
            window += chunk
            idx = window.find(GPX_START)
            if idx >= 0:
                return bytes(window[idx:])
            # Keep only the last len(GPX_START) - 1 bytes — anything earlier
            # cannot be the start of a marker we haven't matched yet.
            if len(window) > len(GPX_START):
                window = bytearray(window[-(len(GPX_START)):])
        else:
            # short idle — keep waiting
            time.sleep(0.01)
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


def main():
    args = parse_args()

    port = args.port or find_port()
    if not port:
        sys.exit("No device found. Plug it in, or name the port with --port.")

    out_path = args.out or default_out_path()

    print(f"Connecting to {port} at 115200 baud...")
    try:
        ser = serial.Serial(port, 115200, timeout=0.2)
    except serial.SerialException as e:
        print(f"Error opening serial port: {e}")
        sys.exit(1)

    print("Connected.")
    print()
    print("On the device: Tools › Trail › Hold Enter ›")
    print("    Export (live)   — current RAM trail")
    print("    Export (saved)  — /trail file from flash")
    print()
    print(f"Waiting for GPX stream (up to {args.timeout}s)...")

    initial = wait_for_header(ser, args.timeout)
    if initial is None:
        print(f"Timed out after {args.timeout}s — no <?xml seen.")
        ser.close()
        sys.exit(2)

    with open(out_path, "wb") as f:
        total, whole = stream_until_footer(ser, initial, f)

    ser.close()
    if not whole:
        print(f"\nThe device stopped before the end: {out_path} holds a part ({total} bytes). Export again.")
        sys.exit(3)
    print(f"\nSaved {total} bytes to {out_path}")


if __name__ == "__main__":
    main()
