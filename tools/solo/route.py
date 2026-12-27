"""
Planned routes on the device: a GPX route put on it to follow, the ones there
listed, shown, deleted. The same as the Route card of the Solo site's
configurator. On the device: Tools > Trail, hold Enter, Routes.

The GPX's tracks (or its route) become one line, simplified to as many points
as the device holds (or --points): Douglas-Peucker by rank, so the bends stay
and the straight stretches go; the deviation printed is how far the simplified
line strays from the original at most.

Firmware side: examples/companion_radio/MyMeshRoutes.h (CMD_ROUTE) and
PlannedRoute.h. Needs Solo 2.3 or newer on a board that keeps messages on flash.
"""

import math
import os
import struct
import sys
import xml.etree.ElementTree as ET
from datetime import datetime
from xml.sax.saxutils import escape

import companion
import draw
import say
from companion import DeviceError, cut_utf8

CMD_ROUTE = 0x7D
INFO, GET, BEGIN, DATA, END, DELETE, ABORT, READ = range(8)
ELE_NONE = -32768
NAME_MAX = 23   # bytes, UTF-8


# ── GPX ──────────────────────────────────────────────────────────────────────

def read_gpx(path):
    """(points [(lat, lon, ele|None)], name) -- every track segment in order, else the route's points."""
    try:
        root = ET.parse(path).getroot()
    except (OSError, ET.ParseError) as e:
        sys.exit(f"Can't read {path}: {e}")
    pts = []
    for tag in ("{*}trkpt", "{*}rtept"):
        for n in root.iterfind(".//" + tag):
            try:
                lat, lon = float(n.get("lat")), float(n.get("lon"))
            except (TypeError, ValueError):
                continue
            e = n.find("{*}ele")
            try:
                ele = float(e.text) if e is not None else None
            except (TypeError, ValueError):
                ele = None
            pts.append((lat, lon, ele))
        if pts:
            break
    clean = [p for i, p in enumerate(pts) if i == 0 or p[:2] != pts[i - 1][:2]]
    name = None
    for tag in ("{*}trk/{*}name", "{*}rte/{*}name", "{*}metadata/{*}name"):
        n = root.find(tag)
        if n is not None and n.text and n.text.strip():
            name = n.text.strip()
            break
    return clean, name


def read_tracks(path):
    """A GPX's segments apart, with their times, as draw.py takes them; a route's points as one."""
    try:
        root = ET.parse(path).getroot()
    except (OSError, ET.ParseError) as e:
        sys.exit(f"Can't read {path}: {e}")
    segs = []
    for seg in root.findall(".//{*}trkseg") or root.findall(".//{*}rte"):
        pts = []
        for n in [*seg.iterfind("{*}trkpt"), *seg.iterfind("{*}rtept")]:
            try:
                lat, lon = float(n.get("lat")), float(n.get("lon"))
            except (TypeError, ValueError):
                continue
            try:
                ele = float(n.findtext("{*}ele"))
            except (TypeError, ValueError):
                ele = None
            try:
                at = int(datetime.fromisoformat(n.findtext("{*}time").replace("Z", "+00:00")).timestamp())
            except (AttributeError, ValueError, OverflowError):
                at = None
            pts.append((lat, lon, ele, at))
        if pts:
            segs.append(pts)
    return segs


def haversine(a, b):
    r = math.pi / 180
    dlat, dlon = (b[0] - a[0]) * r, (b[1] - a[1]) * r
    s = math.sin(dlat / 2) ** 2 + math.cos(a[0] * r) * math.cos(b[0] * r) * math.sin(dlon / 2) ** 2
    return 2 * 6371008.8 * math.asin(min(1, math.sqrt(s)))


def length(pts):
    return sum(haversine(pts[i - 1], pts[i]) for i in range(1, len(pts)))


def rank_points(pts):
    """Douglas-Peucker ranks in metres (the ends: inf); the indices by rank, highest first.
    Points are listed as ranked (a point after the one that split its span), and
    the sort is stable: where a child, capped, ranks as its parent, the parent
    comes first -- as the device's (ui-core/GpxImport.h) and the site's."""
    n = len(pts)
    k = math.cos(math.radians(pts[0][0]))
    X = [p[1] * k * 111320 for p in pts]
    Y = [p[0] * 110574 for p in pts]
    rank = [0.0] * n
    rank[0] = rank[-1] = math.inf
    ranked = [0, n - 1] if n > 1 else [0]
    stack = [(0, n - 1, math.inf)]
    while stack:
        a, b, cap = stack.pop()
        if b - a < 2:
            continue
        dx, dy = X[b] - X[a], Y[b] - Y[a]
        l2 = dx * dx + dy * dy
        best, bi = -1.0, -1
        for i in range(a + 1, b):
            t = ((X[i] - X[a]) * dx + (Y[i] - Y[a]) * dy) / l2 if l2 else 0
            t = max(0.0, min(1.0, t))
            ex, ey = X[a] + t * dx - X[i], Y[a] + t * dy - Y[i]
            d = ex * ex + ey * ey
            if d > best:
                best, bi = d, i
        d = min(math.sqrt(best), cap)
        rank[bi] = d
        ranked.append(bi)
        stack.append((a, bi, d))
        stack.append((bi, b, d))
    order = sorted(ranked, key=lambda i: -rank[i])
    return rank, order


def simplify(pts, count):
    """(the `count` most telling points in order, the most the line then strays in metres)."""
    keep, off = pick_points(pts, count, None if count >= len(pts) else rank_points(pts))
    return [pts[i] for i in keep], off


def pick_points(pts, count, ranked, pinned=()):
    """simplify() by the points' numbers, ranked: rank_points() of them; the pinned (set by hand) stay first."""
    if count >= len(pts):
        return list(range(len(pts))), 0.0
    rank, order = ranked
    if pinned:
        order = sorted(order, key=lambda i: 0 if i in (0, len(pts) - 1) else 1 if i in pinned else 2)
    off = max((rank[i] for i in order[count:] if i not in pinned), default=0.0)
    return sorted(order[:count]), off


def gpx(points, name):
    """A line as a GPX track."""
    row = lambda p: f'<trkpt lat="{p[0]:.6f}" lon="{p[1]:.6f}">' + (f"<ele>{p[2]:.0f}</ele>" if p[2] is not None else "") + "</trkpt>"
    return ('<?xml version="1.0" encoding="UTF-8"?>\n<gpx version="1.1" creator="MeshCore Solo" xmlns="http://www.topografix.com/GPX/1/1">\n'
            f"<trk><name>{escape(name)}</name>\n<trkseg>\n" + "\n".join(map(row, points)) + "\n</trkseg></trk>\n</gpx>\n")


def fmt_dist(m):
    return f"{m:.0f} m" if m < 1000 else f"{m / 1000:.2f} km"


# ── Device ───────────────────────────────────────────────────────────────────

def dev_info(dev):
    f = dev.ask(bytes([CMD_ROUTE, INFO]), CMD_ROUTE)
    slots, max_pts, used = f[3], struct.unpack_from("<H", f, 4)[0], struct.unpack_from("<I", f, 6)[0]
    return {"slots": slots, "max_points": max_pts, "used": used, "per_frame": f[10] or 16}


def dev_list(dev, info):
    rows = []
    for s in range(info["slots"]):
        if not info["used"] & (1 << s):
            continue
        f = dev.ask(bytes([CMD_ROUTE, GET, s]), CMD_ROUTE)
        count, length_m = struct.unpack_from("<HI", f, 3)
        rows.append((s, count, length_m, f[10:].decode(errors="replace")))
    return rows


def dev_read(dev, slot, count=0):
    """A route's points read back (Solo 2.5.1): (lat, lon, ele|None) as sent."""
    pts = []
    while True:
        f = dev.ask(bytes([CMD_ROUTE, READ, slot]) + struct.pack("<H", len(pts)), CMD_ROUTE)
        n = min(f[5], (len(f) - 6) // 10)   # over Bluetooth an ESP32 before Solo 2.6 cut a full frame's last bytes
        if not n:
            return pts
        for k in range(n):
            lat, lon, ele = struct.unpack_from("<iih", f, 6 + 10 * k)
            pts.append((lat / 1e6, lon / 1e6, None if ele == ELE_NONE else ele))
        say.progress(f"{len(pts)} points" + (f" of {count}" if count else ""), len(pts), count)


def connect(port):
    dev, _ = companion.connect(port, console=False)
    try:
        info = dev_info(dev)
    except DeviceError as e:
        dev.close()
        sys.exit(f"The device has no routes ({e}): it needs Solo 2.3 or newer, on a board that keeps messages on flash.")
    return dev, info


def cmd_list(args):
    dev, info = connect(args.port)
    with dev:
        rows = dev_list(dev, info)
    if not rows:
        print(f"No routes on the device (room for {info['slots']}).")
    for s, count, length_m, name in rows:   # numbered from 1, as the waypoints
        print(f"{s + 1}  {name or f'Route {s + 1}':<24} {fmt_dist(length_m):>9}  {count} pts")


def cmd_delete(args):
    dev, info = connect(args.port)
    with dev:
        if not 1 <= args.n <= info["slots"]:
            sys.exit(f"Route 1 to {info['slots']} (route list numbers them).")
        try:
            dev.ask(bytes([CMD_ROUTE, DELETE, args.n - 1]), 0)
        except DeviceError as e:
            sys.exit(f"Couldn't delete route {args.n}: {e}")
    print(f"Deleted route {args.n}.")


def send(dev, info, points, name):
    """The points (at most info["max_points"]) as a new route; (its number from 1, its length in metres)."""
    if info["used"] == (1 << info["slots"]) - 1:
        sys.exit(f"The device holds {info['slots']} routes: delete one first (route list, route delete).")
    has_ele = any(p[2] is not None for p in points)
    begun = False
    try:
        f = dev.ask(bytes([CMD_ROUTE, BEGIN, 0xFF]) + struct.pack("<HB", len(points), 1 if has_ele else 0)
                    + cut_utf8(name, NAME_MAX), CMD_ROUTE)
        slot, begun = f[2], True
        per = info["per_frame"]
        for i in range(0, len(points), per):
            chunk = points[i:i + per]
            body = b"".join(
                struct.pack("<iih", round(p[0] * 1e6), round(p[1] * 1e6),
                            ELE_NONE if p[2] is None else max(-32767, min(32767, round(p[2]))))
                for p in chunk)
            dev.ask(bytes([CMD_ROUTE, DATA]) + struct.pack("<HB", i, len(chunk)) + body, 0)
            say.progress("sending the route", i + len(chunk), len(points))
        f = dev.ask(bytes([CMD_ROUTE, END]), CMD_ROUTE)
        begun = False
        return slot + 1, struct.unpack_from("<I", f, 3)[0]
    except DeviceError as e:
        if begun:
            try:
                dev.ask(bytes([CMD_ROUTE, ABORT]), 0)
            except DeviceError:
                pass
        sys.exit(f"The route didn't go: {e}")
    finally:
        say.done()


def open_gpx(path):
    """(points, name) of a GPX's line; exits without one."""
    pts, name = read_gpx(path)
    if len(pts) < 2:
        sys.exit("That GPX has no track or route in it.")
    return pts, name or os.path.splitext(os.path.basename(path))[0]


def cmd_send(args):
    pts, gpx_name = open_gpx(args.gpx)
    if args.reverse:
        pts.reverse()
    name = args.name or gpx_name

    dev = info = None
    max_pts = args.points or 4000
    if not args.dry_run:
        dev, info = connect(args.port)
        max_pts = min(args.points or info["max_points"], info["max_points"])
    kept, dev_m = simplify(pts, max(2, max_pts))
    print(f"{name}: {fmt_dist(length(pts))}, {len(pts)} points -> {len(kept)} (strays up to {dev_m:.0f} m)")
    if args.dry_run:
        return
    with dev:
        n, meters = send(dev, info, kept, name)
    print(f"Sent as route {n}: {fmt_dist(meters)}. "
          "On the device: Tools > Trail, hold Enter, Routes (L2: Map > tools > Route).")


def cmd_show(args):
    dev, info = connect(args.port)
    with dev:
        rows = {s + 1: (name, count) for s, count, _, name in dev_list(dev, info)}
        if args.n not in rows:
            sys.exit(f"No route {args.n} (route list numbers them).")
        try:
            pts = dev_read(dev, args.n - 1, rows[args.n][1])
        except DeviceError as e:
            sys.exit(f"Reading a route back needs Solo 2.5.1 or newer ({e}).")
        finally:
            say.done()
    print("\n".join(draw.track_page(rows[args.n][0] or f"Route {args.n}", [pts])))
