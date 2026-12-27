"""
The device's console over USB: the same commands as the phone app's console
and the Solo site's (get radio, set tx 14, get name, keys, any setting by its
key). Needs Solo 2.0 or newer.
"""

import sys

from companion import PORT_GONE, Cli, DeviceError, connect

RESTARTS = "The device is restarting."


def run(cli, cmd):
    """The command's reply; None for a restart, which gives none (and over USB takes the port away)."""
    try:
        return cli.run(cmd)
    except (DeviceError,) + PORT_GONE as e:
        if cmd.strip() == "reboot" and getattr(e, "code", None) is None:
            return None
        raise


def cmd_console(args):
    dev, _ = connect(args.port)
    with dev:
        cli = Cli(dev)
        if args.command:
            try:
                r = run(cli, " ".join(args.command))
                print(RESTARTS if r is None else r)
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
                r = run(cli, cmd)
                if r is None:
                    print(RESTARTS)
                    break
                print(r or "(no reply)")
            except DeviceError as e:
                print(f"! {e}")
