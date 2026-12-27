"""
The device's console over USB: the same commands as the phone app's console
and the Solo site's (get radio, set tx 14, get name, keys, any setting by its
key). Needs Solo 2.0 or newer.
"""

import sys

from companion import Cli, DeviceError, connect


def cmd_console(args):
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
