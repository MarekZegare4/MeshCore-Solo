#!/usr/bin/env python3
"""
The device's console over USB: the same commands as the phone app's console
and the Solo site's (get radio, set tx 14, get name, keys, any setting by its
key). Needs Solo 2.0 or newer.

Usage:
    uv run tools/console.py                  # interactive; Ctrl-D or "exit" to leave
    uv run tools/console.py get radio        # one command, then exit
    uv run tools/console.py --port /dev/cu.usbmodem1101 keys
"""

import argparse
import sys

from companion import Cli, DeviceError, connect


def main():
    ap = argparse.ArgumentParser(description="The device's console over USB")
    ap.add_argument("--port", "-p", help="serial port (default: auto-detect)")
    ap.add_argument("command", nargs="*", help="one command to run (default: interactive)")
    args = ap.parse_args()

    dev, _ = connect(args.port)
    with dev:
        cli = Cli(dev)
        if args.command:
            try:
                print(cli.run(" ".join(args.command)))
            except DeviceError as e:
                sys.exit(str(e))
            return

        print(f"Connected on {dev.port}. Type a command (keys lists the settings), exit to leave.")
        while True:
            try:
                cmd = input("> ").strip()
            except (EOFError, KeyboardInterrupt):
                print()
                break
            if cmd in ("exit", "quit"):
                break
            if not cmd:
                continue
            try:
                print(cli.run(cmd) or "(no reply)")
            except DeviceError as e:
                print(f"! {e}")


if __name__ == "__main__":
    main()
