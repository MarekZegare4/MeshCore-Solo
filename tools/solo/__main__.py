#!/usr/bin/env python3
"""
Solo on a computer: a device's settings, backup, trails and routes, screen,
language and console over USB. Started by itself it shows menus to go through
with the arrow keys; with a command it does that one thing.

    uv run tools/solo                              the menus
    uv run tools/solo window                       the same in a window of their own
    uv run tools/solo backup                       the whole device to solo-backup_<name>_<date>.json
    uv run tools/solo backup -e my-l1.json         encrypted: also the identity key, WiFi and room passwords
    uv run tools/solo restore my-l1.json           all but the key and what is this node's own (--identity, --key)
    uv run tools/solo restore my-l1.json --only settings,melodies --dry-run
    uv run tools/solo get radio                    a setting; set tx 14 changes one, console keys lists them
    uv run tools/solo chats                        the conversations; chats Ania shows one
    uv run tools/solo send Ania "Będę o 18"        a message, to a contact or a channel
    uv run tools/solo clock --set                  the device's clock from this computer
    uv run tools/solo console                      the device's console
    uv run tools/solo trail -o hike.gpx            the trail being recorded (or the newest saved) as a GPX
    uv run tools/solo trail saved --show           a saved one drawn here
    uv run tools/solo route send walk.gpx          a GPX to follow on the device; route list, show 1, delete 1
    uv run tools/solo show walk.gpx                a GPX file drawn here, no device needed
    uv run tools/solo waypoints walk.gpx           a GPX's waypoints onto the device
    uv run tools/solo melody 2 "Tune:d=8,o=5,b=120:c,e,g,c6"
    uv run tools/solo pages Clock Messages Tools Settings
    uv run tools/solo screenshot -o screen.png     the screen as a PNG; --show: here
    uv run tools/solo lang put pl                  a language pack; lang info, lang delete
    uv run tools/solo radio 100.3                  a MeshPager X2's receiver: a radio in the browser, and for SDR++
    uv run tools/solo sim eink                     a device without one: the firmware running here, and its --port

Over Bluetooth instead of USB: --port ble (the only device around) or
--port ble:my-l1 (by its name), with the phone app disconnected.

"solo <command> --help" has each one's options. Without uv: pip install
pyserial (and cryptography for encrypted backups, bleak for Bluetooth), then
python3 tools/solo.
"""

import argparse
import os
import sys

try:
    import serial   # noqa: F401 -- said plainly here, not as a traceback from the first module
except ImportError:
    sys.exit("This needs pyserial: run it with uv (uv run tools/solo), or pip install pyserial.")

import chats
import companion
import config
import console
import draw
import langpack
import place
import radio
import route
import screenshot
import sim
import trail


def cmd_show(args):
    segs = route.read_tracks(args.gpx)
    marks = [(w["lat"], w["lon"], w["name"]) for w in config.gpx_waypoints(args.gpx)]
    if not segs and not marks:
        sys.exit("That GPX has no track, route or waypoints in it.")
    print("\n".join(draw.track_page(os.path.basename(args.gpx), segs, marks)))


def cmd_window(args):
    import app
    import window
    window.run(lambda t: app.run(args.port, t))


def parser():
    ap = argparse.ArgumentParser(prog="solo", description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", "-p", help="serial port (default: found by itself), or ble, ble:<name> over Bluetooth")
    ap.add_argument("--version", action="version", version=f"Solo {place.packed.VERSION if place.packed else 'from ' + place.REPO}")
    sub = ap.add_subparsers(dest="cmd", metavar="command")

    def add(to, name, fn, text, port=True, **kw):
        p = to.add_parser(name, help=text, description=text, **kw)
        p.set_defaults(fn=fn)
        if port:   # after the command too
            p.add_argument("--port", "-p", default=argparse.SUPPRESS, help=argparse.SUPPRESS)
        return p

    add(sub, "window", cmd_window, "the menus in a window of their own")

    p = add(sub, "backup", config.cmd_export, "save the whole device to a file",
            epilog=f"A locked screen's PIN, for the identity key: typed when asked, or ${config.LOCK_PIN_ENV}.")
    p.add_argument("file", nargs="?")
    p.add_argument("--encrypt", "-e", action="store_true",
                   help="with a password (asked); then it also holds the identity key, the WiFi and the room passwords")
    p.add_argument("--password-env", action="store_true", help=f"the password from ${config.PASSWORD_ENV} instead of asked")

    p = add(sub, "restore", config.cmd_import, "put a backup back on a device")
    p.add_argument("file")
    p.add_argument("--only", help=f"comma-separated parts: {', '.join(config.PART_NAMES)}")
    p.add_argument("--identity", action="store_true", help="also what is this node's own: the name, Bluetooth name and PIN, time zone, fixed position, battery calibration")
    p.add_argument("--key", action="store_true", help="also the identity key: this device becomes the backed-up node")
    p.add_argument("--yes", "-y", action="store_true", help="don't ask before putting the key on")
    p.add_argument("--password-env", action="store_true", help=f"an encrypted file's password from ${config.PASSWORD_ENV}")
    p.add_argument("--dry-run", action="store_true", help="show what would be put back, send nothing")

    p = add(sub, "console", console.cmd_console, "the device's console, or one command of it", port=False)
    p.add_argument("command", nargs=argparse.REMAINDER)
    for verb, text in (("get", "read a setting"), ("set", "change a setting")):
        p = add(sub, verb, console.cmd_console, text, port=False)
        p.add_argument("command", nargs=argparse.REMAINDER, metavar="key")

    p = add(sub, "chats", chats.cmd_chats, "the conversations on the device, or one of them")
    p.add_argument("who", nargs="?", help='a contact or a channel by its name, or "ch 0" / "dm a1b2c3d4" as listed')
    p.add_argument("--count", "-n", type=int, default=20, help="how many messages (default: 20)")
    p = add(sub, "send", chats.cmd_send, "send a message to a contact or a channel")
    p.add_argument("who", help='its name, or "ch 0" / "dm a1b2c3d4"')
    p.add_argument("text", nargs="+")

    p = add(sub, "clock", companion.cmd_clock, "the device's clock against this computer's")
    p.add_argument("--set", action="store_true", help="set the time from this computer")
    p.add_argument("--zone", action="store_true", help="set the time zone too (without summer time, a setting of its own)")

    p = add(sub, "trail", trail.cmd_trail, "a GPS trail as a GPX, or drawn here")
    p.add_argument("which", nargs="?", choices=["list", *trail.WHICH],
                   help="list, live, saved (the newest saved), saved2 (the one before it)")
    p.add_argument("--out", "-o", help="the file (default: tools/gpx/trail_<when it began>.gpx)")
    p.add_argument("--show", action="store_true", help="draw it here instead (with --out: and save it)")
    p.add_argument("--timeout", "-t", type=int, default=trail.DEFAULT_TIMEOUT_S,
                   help=f"older firmware: seconds to wait for the export (default: {trail.DEFAULT_TIMEOUT_S})")

    routes = add(sub, "route", None, "routes to follow on the device", port=False).add_subparsers(dest="what", required=True)
    p = add(routes, "send", route.cmd_send, "put a GPX route on the device")
    p.add_argument("gpx")
    p.add_argument("--points", "-n", type=int, help="points to keep (default: as many as the device holds)")
    p.add_argument("--name", help=f"name on the device (up to {route.NAME_MAX} bytes; default: the GPX's)")
    p.add_argument("--reverse", "-r", action="store_true", help="the other way round")
    p.add_argument("--dry-run", action="store_true", help="simplify and print, send nothing")
    add(routes, "list", route.cmd_list, "the routes on the device")
    for name, fn, text in (("show", route.cmd_show, "draw a route here"), ("delete", route.cmd_delete, "delete a route")):
        add(routes, name, fn, text).add_argument("n", type=int, help="its number (route list, from 1)")

    add(sub, "show", cmd_show, "a GPX file drawn here", port=False).add_argument("gpx")

    p = add(sub, "waypoints", config.cmd_waypoints, "list the waypoints, add a GPX's, or delete one")
    p.add_argument("gpx", nargs="?", help="a GPX whose waypoints to add")
    p.add_argument("--delete", type=int, metavar="N", help="delete waypoint N (from 1)")

    p = add(sub, "melody", config.cmd_melody, "show a melody as RTTTL, or set it from RTTTL")
    p.add_argument("slot", type=int)
    p.add_argument("rtttl", nargs="?", help="RTTTL text, a file holding it, or clear")

    p = add(sub, "pages", config.cmd_pages, "Home's pages, or their order (the rest hidden)")
    p.add_argument("names", nargs="*")

    p = add(sub, "screenshot", screenshot.cmd_screenshot, "the device's screen as a PNG, or here")
    p.add_argument("--out", "-o", help="the file (default: tools/pngs/screenshot_<now>.png)")
    p.add_argument("--scale", "-s", type=int, default=1, help="times larger (default: 1)")
    p.add_argument("--show", action="store_true", help="show it here instead (with --out: and save it)")

    p = add(sub, "lang", langpack.cmd_lang, "the device's language pack")
    p.add_argument("what", choices=["info", "put", "delete"])
    p.add_argument("pack", nargs="?", help="a language code (made from po/<code>.po) or a pack file")

    p = add(sub, "radio", radio.cmd_radio, "a MeshPager X2's receiver on this computer: a radio in the browser, rtl_tcp for SDR++, recordings")
    p.add_argument("mhz", nargs="?", help="where to begin, in MHz (85 to 960)")
    p.add_argument("--gain", type=int, default=0, choices=range(radio.GAINS + 1), metavar=f"0-{radio.GAINS}", help="the receiver's gain (default: 0, by itself)")
    p.add_argument("--rtl-tcp", type=int, default=radio.RTL_PORT, metavar="PORT", help=f"the port SDR programs connect to (default: {radio.RTL_PORT}; 0: none)")
    p.add_argument("--no-browser", action="store_true", help="only print the page's address")
    p.add_argument("--record", nargs="?", const="", metavar="FILE", help="no page: the raw samples to a WAV (I and Q, 16 bits, 250 kHz)")
    p.add_argument("--seconds", type=float, help="how long to record (default: until Ctrl-C)")

    p = add(sub, "sim", sim.cmd_sim, "a simulated device: its port, for the other commands", port=False)
    p.add_argument("kind", nargs="?", choices=[k.key for k in sim.KINDS], help="which (without it: what there is)")
    p.add_argument("--fresh", action="store_true", help="without what it kept from the last time")
    return ap


def main():
    for f in (sys.stdout, sys.stderr):   # Windows' old code pages have no "ł" or "█"
        if hasattr(f, "reconfigure") and (f.encoding or "").lower().replace("-", "") != "utf8":
            f.reconfigure(encoding="utf-8", errors="replace")
    ap = parser()
    args = ap.parse_args()
    if args.cmd:
        if args.cmd in ("get", "set"):
            args.command = [args.cmd, *args.command]
        try:
            args.fn(args)
        except KeyboardInterrupt:
            sys.exit(130)
        except companion.PORT_GONE as e:
            if isinstance(e, BrokenPipeError) or getattr(e, "filename", None):
                raise   # not the device: what reads this went, or a file
            sys.exit(f"The connection to the device was lost: {e}")
        return
    if not (sys.stdin.isatty() and sys.stdout.isatty()) or os.environ.get("TERM") == "dumb":
        ap.print_help()
        return
    import app
    app.run(args.port)


if __name__ == "__main__":
    main()
