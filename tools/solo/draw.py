"""
Pictures in characters: a track on its map, a height or speed profile, a
melody, the battery's curve, the device's screen. Each gives a list of lines
to print or to put in the menus (app.py); nothing here talks to a device.

A map is drawn with braille characters, each 2 x 4 dots (square ones, a
character being twice as high as it is wide); a profile with bars an eighth of
a character fine.
"""

import math
import os
import re
import shutil
import sys
import unicodedata
from itertools import accumulate

# ── Colours ───────────────────────────────────────────────────────────────────
AMBER, WHITE, DIM, FAINT = (255, 176, 0), (236, 238, 232), (163, 166, 158), (96, 99, 92)
GREEN, RED, BLUE = (74, 222, 128), (248, 96, 88), (110, 170, 255)
RAMP = [(74, 200, 128), (190, 214, 84), (255, 176, 0), (248, 96, 88)]   # low to high, slow to fast
RESET = "\x1b[0m"


def colours():
    """How many this terminal shows: 0, 256 or 16 million."""
    if os.environ.get("NO_COLOR") or os.environ.get("TERM") == "dumb":
        return 0
    if os.environ.get("COLORTERM") in ("truecolor", "24bit") or os.environ.get("WT_SESSION"):
        return 1 << 24
    return 256


STYLED = sys.stdout.isatty() and os.environ.get("TERM") != "dumb"   # bold and the rest, colours or not
DEPTH = colours() if STYLED else 0


def _code(rgb, base):
    if DEPTH > 256:
        return f"{base};2;{rgb[0]};{rgb[1]};{rgb[2]}"
    r, g, b = rgb
    if max(rgb) - min(rgb) < 12:   # a grey: the ramp of 24 of them
        v = sum(rgb) // 3
        n = 16 if v < 8 else 231 if v > 247 else 232 + (v - 8) * 24 // 240
    else:
        q = lambda v: 0 if v < 48 else 1 if v < 115 else (v - 35) // 40
        n = 16 + 36 * q(r) + 6 * q(g) + q(b)
    return f"{base};5;{n}"


def fg(rgb):
    return f"\x1b[{_code(rgb, 38)}m" if DEPTH else ""


def bg(rgb):
    return f"\x1b[{_code(rgb, 48)}m" if DEPTH else ""


def paint(text, rgb=None, bold=False, back=None):
    head = ("\x1b[1m" if bold and STYLED else "") + (fg(rgb) if rgb else "") + (bg(back) if back else "")
    return f"{head}{text}{RESET}" if head else text


def ramp(t):
    """RAMP's colour at 0..1."""
    t = max(0.0, min(1.0, t)) * (len(RAMP) - 1)
    i = min(int(t), len(RAMP) - 2)
    return tuple(round(a + (b - a) * (t - i)) for a, b in zip(RAMP[i], RAMP[i + 1]))


# ── Text on a line ────────────────────────────────────────────────────────────
ESC = re.compile(r"\x1b\[[0-9;?]*[A-Za-z]")


def char_width(c):
    if unicodedata.combining(c) or c in "\u200d\ufe0f\ufe0e" or (ord(c) < 32) or 0x7F <= ord(c) < 0xA0:
        return 0
    return 2 if unicodedata.east_asian_width(c) in "WF" else 1


def width(s):
    return sum(map(char_width, ESC.sub("", s)))


def clip(s, w):
    """`s` (colours and all) as at most w columns; what's cut ends in "…"."""
    if width(s) <= w:
        return s
    if w <= 0:
        return ""
    out, at, i = "", 0, 0
    while i < len(s):
        m = ESC.match(s, i)
        if m:
            out += m[0]
            i = m.end()
            continue
        cw = char_width(s[i])
        if at + cw > w - 1:
            break
        out += s[i]
        at += cw
        i += 1
    return out + "…" + (RESET if "\x1b" in s else "")


def pad(s, w):
    s = clip(s, w)
    return s + " " * (w - width(s))


def wrap(s, w):
    """A line cut in pieces of w columns, between words where it can; one already drawn stays whole."""
    if "\x1b" in s or width(s) <= w:
        return [s]
    out, line = [], ""
    for word in s.split(" "):
        while width(word) > w:
            if line:
                out.append(line)
                line = ""
            out.append(word[:w])
            word = word[w:]
        if line and width(line) + 1 + width(word) > w:
            out.append(line)
            line = word
        else:
            line = f"{line} {word}" if line else word
    return out + [line]


def clean(s):
    """Text from a device or a file, without anything a terminal would obey."""
    return "".join(c if c.isprintable() else " " for c in s)


# ── A canvas of braille dots ──────────────────────────────────────────────────
DOT = ((0x01, 0x08), (0x02, 0x10), (0x04, 0x20), (0x40, 0x80))


class Canvas:
    def __init__(self, cols, rows):
        self.cols, self.rows = cols, rows
        self.w, self.h = cols * 2, rows * 4
        self.bits = [[0] * cols for _ in range(rows)]
        self.rgb = [[None] * cols for _ in range(rows)]
        self.over = {}   # (col, row): (character, colour), over the dots

    def dot(self, x, y, rgb):
        if 0 <= x < self.w and 0 <= y < self.h:
            self.bits[y >> 2][x >> 1] |= DOT[y & 3][x & 1]
            self.rgb[y >> 2][x >> 1] = rgb

    def line(self, x0, y0, x1, y1, rgb):
        # Only what may show: far off the edges when zoomed in, a line is long.
        seg = clip_line(x0, y0, x1, y1, self.w, self.h)
        if not seg:
            return
        x0, y0, x1, y1 = map(round, seg)
        n = max(abs(x1 - x0), abs(y1 - y0), 1)
        for i in range(n + 1):
            self.dot(round(x0 + (x1 - x0) * i / n), round(y0 + (y1 - y0) * i / n), rgb)

    def text(self, col, row, s, rgb, free=False):
        """Over the dots; free: only where nothing is written yet. Whether it went on."""
        cells = []
        for c in s:
            if char_width(c):
                cells.append((c, col))
                col += char_width(c)
        if free and (not 0 <= row < self.rows or any(not 0 <= x < self.cols or (x, row) in self.over for _, x in cells)):
            return False
        for c, x in cells:
            if 0 <= row < self.rows and 0 <= x and x + char_width(c) <= self.cols:
                self.over[(x, row)] = (c, rgb)
                if char_width(c) == 2:
                    self.over[(x + 1, row)] = ("", rgb)
        return True

    def lines(self):
        out = []
        for r in range(self.rows):
            s, last = "", None
            for c in range(self.cols):
                ch, rgb = self.over.get((c, r)) or (chr(0x2800 + self.bits[r][c]) if self.bits[r][c] else " ", self.rgb[r][c])
                if ch not in ("", " ") and rgb != last:
                    s += (RESET if DEPTH and not rgb else "") + (fg(rgb) if rgb else "")
                    last = rgb
                s += ch
            out.append(s + (RESET if DEPTH and last else ""))
        return out


def clip_line(x0, y0, x1, y1, w, h):
    """The part of a line inside 0..w, 0..h (Liang-Barsky); None outside."""
    t0, t1, dx, dy = 0.0, 1.0, x1 - x0, y1 - y0
    for p, q in ((-dx, x0), (dx, w - 1 - x0), (-dy, y0), (dy, h - 1 - y0)):
        if p == 0:
            if q < 0:
                return None
        elif p < 0:
            t0 = max(t0, q / p)
        else:
            t1 = min(t1, q / p)
    if t0 > t1:
        return None
    return x0 + t0 * dx, y0 + t0 * dy, x0 + t1 * dx, y0 + t1 * dy


# ── A track ───────────────────────────────────────────────────────────────────
# Its segments as [[(lat, lon, height or None[, time or None])]].
def metres(a, b):
    p = math.radians
    h = (math.sin(p(b[0] - a[0]) / 2) ** 2
         + math.cos(p(a[0])) * math.cos(p(b[0])) * math.sin(p(b[1] - a[1]) / 2) ** 2)
    return 2 * 6371000 * math.asin(math.sqrt(min(1.0, h)))


def dist(m):
    return f"{m:.0f} m" if m < 1000 else f"{m / 1000:.2f} km" if m < 100000 else f"{m / 1000:.0f} km"


def series(segs):
    """Along the track: [(metres from the start, height or None, km/h or None)], a point each.
    The speed is over half a minute or so, a GPS' own jitter being larger than a step."""
    out, d = [], 0.0
    for seg in segs:
        at = []
        for i, p in enumerate(seg):
            if i:
                d += metres(seg[i - 1], p)
            at.append(d)
        k = 0
        for i, p in enumerate(seg):
            t = p[3] if len(p) > 3 else None
            v = None
            if t is not None:
                while k < i and seg[k][3] is not None and t - seg[k][3] > 30:
                    k += 1
                if seg[k][3] is not None and t > seg[k][3]:
                    v = (at[i] - at[k]) / (t - seg[k][3]) * 3.6
            out.append((at[i], p[2], v))
    return out


def climb(heights, step=5):
    """Metres up and down, a change under `step` not counted (a GPS' height wavers)."""
    up = down = 0
    hs = [h for h in heights if h is not None]
    last = hs[0] if hs else 0
    for h in hs:
        if abs(h - last) >= step:
            up, down = up + max(0, h - last), down + max(0, last - h)
            last = h
    return up, down


class View:
    """A map's place and scale: what fits everything, then moved and zoomed by the keys."""

    def __init__(self, points):
        lats, lons = [p[0] for p in points] or [0], [p[1] for p in points] or [0]
        self.lat, self.lon = (min(lats) + max(lats)) / 2, (min(lons) + max(lons)) / 2
        self.kx = max(0.01, math.cos(math.radians(self.lat))) * 111320
        self.wide = max((max(lons) - min(lons)) * self.kx, 20)
        self.high = max((max(lats) - min(lats)) * 110540, 20)
        self.fit = (self.lat, self.lon)
        self.zoom = 1.0

    def scale(self, w, h):
        """Metres a dot, on a canvas of w x h dots."""
        return max(self.wide / max(1, w - 6), self.high / max(1, h - 6)) / self.zoom

    def key(self, k, w, h):
        """A key of the map's; whether it was one."""
        m = self.scale(w, h)
        if k in ("+", "="):
            self.zoom = min(self.zoom * 1.5, 4000)
        elif k == "-":
            self.zoom = max(self.zoom / 1.5, 0.2)
        elif k == "0":
            self.zoom, (self.lat, self.lon) = 1.0, self.fit
        elif k in ("left", "right"):
            self.lon += (w / 5) * m / self.kx * (1 if k == "right" else -1)
        elif k in ("up", "down"):
            self.lat += (h / 5) * m / 110540 * (1 if k == "up" else -1)
        else:
            return False
        return True

    def at(self, lat, lon, w, h):
        m = self.scale(w, h)
        return (lon - self.lon) * self.kx / m + w / 2, (self.lat - lat) * 110540 / m + h / 2


def nice(m):
    """The round length (1, 2, 5 x 10^n) at most m."""
    if m <= 0:
        return 1
    p = 10 ** math.floor(math.log10(m))
    return next(k * p for k in (5, 2, 1) if k * p <= m) if m >= p else p


def track_map(segs, cols, rows, marks=(), view=None, by="height", ends=True):
    """The track, coloured by height or speed; marks: [(lat, lon, name[, sign, colour])]."""
    pts = [p for s in segs for p in s]
    view = view or View(pts or [m[:2] for m in marks])
    foot = rows > 5 and cols > 30   # the scale has the last line to itself
    rows -= foot
    cv = Canvas(cols, rows)
    along = series(segs)
    vals = [a[1] if by == "height" else a[2] for a in along]
    known = sorted(v for v in vals if v is not None)
    lo, hi = (known[len(known) // 50], known[-1 - len(known) // 50]) if known else (0, 0)
    i = 0
    for seg in segs:
        last = None
        for p in seg:
            v = vals[i]
            i += 1
            rgb = AMBER if v is None or hi - lo < 1 else ramp((v - lo) / (hi - lo))
            xy = view.at(p[0], p[1], cv.w, cv.h)
            cv.line(*(last or xy), *xy, rgb)
            last = xy
    cell = lambda lat, lon: tuple(int(v // d) for v, d in zip(view.at(lat, lon, cv.w, cv.h), (2, 4)))
    if ends and pts:
        cv.text(*cell(*pts[-1][:2]), "■", RED)
        cv.text(*cell(*pts[0][:2]), "●", GREEN)
    named = []
    for lat, lon, name, *look in marks:
        c, r = cell(lat, lon)
        if not (0 <= c < cols and 0 <= r < rows):
            continue
        cv.text(c, r, *(look or ("◆", BLUE)))
        named.append((c, r, clean(name)))
    for c, r, name in named:   # a name never over another's sign
        cv.text(c + 2, r, name, WHITE, free=True) or cv.text(c - 1 - width(name), r, name, WHITE, free=True)
    if not foot:
        return cv.lines()
    m = view.scale(cv.w, cv.h) * 2   # metres a column
    bar = nice(m * max(6, cols // 4))
    n = max(2, round(bar / m))
    return cv.lines() + [paint(" ├" + "─" * (n - 2) + "┤ " + (f"{bar / 1000:g} km" if bar >= 1000 else f"{bar:g} m") + "   ↑ N", DIM)]


# ── Charts ────────────────────────────────────────────────────────────────────
BARS = " ▁▂▃▄▅▆▇█"


def profile(points, cols, rows, unit, cross=lambda x: f"{x:g}", title=""):
    """An area under [(x, y or None)]: the highest and lowest y on the left, x below."""
    known = [(x, y) for x, y in points if y is not None]
    if len(known) < 2 or rows < 3 or cols < 24:
        return []
    lo, hi = min(y for _, y in known), max(y for _, y in known)
    x0, x1 = points[0][0], points[-1][0]
    labels = [f"{hi:.0f} {unit}", f"{lo:.0f} {unit}"]
    lw = max(map(len, labels)) + 1
    n, h = cols - lw - 1, rows - 1
    ys, k = [], 0
    for c in range(n):   # each column: the mean of what falls in it, else the nearest before
        a, b = x0 + (x1 - x0) * c / n, x0 + (x1 - x0) * (c + 1) / n
        got = []
        while k < len(known) and known[k][0] <= b:
            if known[k][0] >= a:
                got.append(known[k][1])
            k += 1
        ys.append(sum(got) / len(got) if got else None)
    last = next((y for y in ys if y is not None), lo)
    for c in range(n):   # between two points far apart: a straight line
        if ys[c] is None:
            nxt = next((j for j in range(c, n) if ys[j] is not None), None)
            ys[c] = last if nxt is None else last + (ys[nxt] - last) / (nxt - c + 1)
        last = ys[c]
    span = max(hi - lo, 1e-9)
    tops = [round((y - lo) / span * (h * 8 - 2)) + 2 for y in ys]   # an edge under the lowest too
    out = []
    for r in range(h):
        base = (h - 1 - r) * 8
        body, was = "", None
        for c in range(n):
            v = max(0, min(8, tops[c] - base))
            rgb = ramp((ys[c] - lo) / span)
            if v and rgb != was:
                body += fg(rgb)
                was = rgb
            body += BARS[v]
        label = labels[0] if r == 0 else labels[1] if r == h - 1 else ""
        out.append(paint(label.rjust(lw - 1), DIM) + paint("│" if r else "┐", FAINT) + body + (RESET if DEPTH else ""))
    left, right = cross(x0), cross(x1)
    mid = f" {title} " if title else ""
    gap = max(0, n - len(left) - len(right) - len(mid))
    out.append(" " * lw + paint(left + " " * (gap // 2) + mid + " " * (gap - gap // 2) + right, DIM))
    return out


def height_or_speed(segs, cols, rows, by="height"):
    """profile() of a track; [] when it has none of it."""
    return profile([(d / 1000, h if by == "height" else v) for d, h, v in series(segs)], cols, rows,
                   "m" if by == "height" else "km/h", lambda x: f"{x:.1f} km", by)


def facts(segs):
    """What a track's numbers say, in one line."""
    along = series(segs)
    if not along:
        return "no points"
    out = [dist(along[-1][0])]
    hs = [h for _, h, _ in along if h is not None]
    if hs:
        up, down = climb(hs)
        out.append(f"↑ {up:.0f} m  ↓ {down:.0f} m  ({min(hs):.0f}–{max(hs):.0f} m)")
    secs = sum(s[-1][3] - s[0][3] for s in segs if len(s) > 1 and len(s[0]) > 3 and s[0][3] and s[-1][3])
    if secs > 0:
        out.append(f"{secs // 3600}:{secs // 60 % 60:02d} h  ⌀ {along[-1][0] / secs * 3.6:.1f} km/h")
    out.append(f"{len(along)} points")
    return "   ".join(out)


def track_page(title, segs, marks=(), size=None):
    """A whole track for the command line: its map, its profile, its numbers."""
    cols, rows = size or shutil.get_terminal_size((80, 24))
    cols = min(cols, 140)
    has = any(p[2] is not None for s in segs for p in s)
    low = 6 if has else 0
    return ([paint(clean(title), AMBER, bold=True), paint(facts(segs), DIM)]
            + track_map(segs, cols, max(8, min(rows - 4 - low, 40)), marks)
            + (height_or_speed(segs, cols, low) if has else []))


# ── A melody ──────────────────────────────────────────────────────────────────
def melody(notes, cols, names="CDEFGAB"):
    """The notes (config.unpack's: pitch, octave, length) as a piano roll; a column is a 1/32."""
    used = [(n["o"], n["p"]) for n in notes if n["p"]]
    if not used:
        return []
    low, high = min(used), max(used)
    rolls = [(o, p) for o in range(low[0], high[0] + 1) for p in range(1, 8) if low <= (o, p) <= high][::-1]
    total = sum(8 >> n["d"] for n in notes)
    per = max(1, math.ceil(total / max(1, cols - 5)))   # 1/32s a column, when it's long
    out = []
    for o, p in rolls:
        row, at = "", 0
        for n in notes:
            end = at + (8 >> n["d"])
            wide = max(1, end // per - at // per) if per > 1 else end - at
            hit = n["p"] and (n["o"], n["p"]) == (o, p)
            row += paint("█" * (wide - 1) + "▌", AMBER) if hit else paint("·" if at % 8 == 0 else " ", FAINT) + " " * (wide - 1)
            at = end
        out.append(paint(f"{names[p - 1]}{o} ", DIM) + paint("│", FAINT) + row)
    return out


# ── The device's screen ───────────────────────────────────────────────────────
QUAD = " ▘▝▀▖▌▞▛▗▚▐▜▄▙▟█"   # bit 0: top left, 1: top right, 2: bottom left, 3: bottom right


def screen_size(w, h, cols, rows):
    """How a w x h screen goes on cols x rows characters: (columns, rows, how: "half", "braille", "quad")."""
    if w <= 400 and w * h <= 40000:   # a black-and-white one: every pixel, when it fits
        if w <= cols and (h + 1) // 2 <= rows:
            return w, (h + 1) // 2, "half"
        if (w + 1) // 2 <= cols and (h + 3) // 4 <= rows:
            return (w + 1) // 2, (h + 3) // 4, "braille"
    k = min(cols / w, rows * 2 / h)
    return max(1, int(w * k)), max(1, int(h * k / 2)), "quad"


def _shrunk(flat, w, h, to_w, to_h):
    """A picture of a byte a pixel at to_w x to_h, each the mean of what it covers, as RGB."""
    xs = [min(i * w // to_w, w - 1) for i in range(to_w)] + [w]
    out = bytearray()
    for r in range(to_h):
        y0 = min(r * h // to_h, h - 1)
        y1 = max(y0 + 1, (r + 1) * h // to_h)
        sums = [0, *accumulate(map(sum, zip(*(flat[y * w:(y + 1) * w] for y in range(y0, y1)))))]
        for x0, x1 in zip(xs, xs[1:]):
            x1 = max(x1, x0 + 1)
            out += bytes([(sums[x1] - sums[x0]) // ((x1 - x0) * (y1 - y0))]) * 3
    return to_w, to_h, bytes(out)


def screen(w, h, rgb, cols, rows):
    """An RGB picture (3 bytes a pixel) in characters."""
    cs, rs, how = screen_size(w, h, cols, rows)
    lum = lambda x, y: rgb[3 * (y * w + x) + 1] > 127 if x < w and y < h else False
    out = []
    if how == "half":
        for r in range(rs):
            out.append("".join(" ▀▄█"[lum(x, 2 * r) + 2 * lum(x, 2 * r + 1)] for x in range(cs)))
        return out
    if how == "braille":
        for r in range(rs):
            out.append("".join(chr(0x2800 + sum(DOT[j][i] for j in range(4) for i in range(2) if lum(2 * c + i, 4 * r + j)))
                               for c in range(cs)).replace("\u2800", " "))
        return out
    # Each character: the two colours its four quarters are closest to. A
    # black-and-white picture made smaller goes to greys, each quarter the mean
    # of its pixels: thin letters taken every few pixels fall apart.
    if set(rgb) <= {0, 255} and (w > cs * 2 or h > rs * 2):
        w, h, rgb = _shrunk(rgb[1::3], w, h, cs * 2, rs * 2)
    xs = [min(w - 1, int((i + 0.5) * w / (cs * 2))) for i in range(cs * 2)]
    ys = [min(h - 1, int((i + 0.5) * h / (rs * 2))) for i in range(rs * 2)]
    for r in range(rs):
        rowa, rowb = ys[2 * r] * w * 3, ys[2 * r + 1] * w * 3
        s, was = "", None
        for c in range(cs):
            a, b = xs[2 * c] * 3, xs[2 * c + 1] * 3
            q = [rgb[i:i + 3] for i in (rowa + a, rowa + b, rowb + a, rowb + b)]
            if q[0] == q[1] == q[2] == q[3]:
                lo = hi = q[0]
                bits = 0
            else:
                g = [2 * p[0] + 5 * p[1] + p[2] for p in q]
                mid = (min(g) + max(g)) / 2
                bits = sum(1 << i for i in range(4) if g[i] > mid)
                mix = lambda ps: bytes(sum(p[k] for p in ps) // len(ps) for k in range(3)) if ps else q[0]
                hi, lo = mix([q[i] for i in range(4) if bits >> i & 1]), mix([q[i] for i in range(4) if not bits >> i & 1])
            if DEPTH and (hi, lo) != was:
                s += fg(hi) + bg(lo)
                was = (hi, lo)
            s += QUAD[bits] if DEPTH else QUAD[15 if not bits and lo[1] > 127 else bits]
        out.append(s + (RESET if DEPTH else ""))
    return out
