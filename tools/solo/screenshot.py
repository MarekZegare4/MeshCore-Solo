"""
A Solo device's screen over USB: OLED, e-ink, colour (Wio Tracker L2) or Sharp
memory LCD, as a PNG or in the terminal. The build needs ENABLE_SCREENSHOT,
which the solo builds have.
"""

import array
import os
import struct
import sys
import zlib
from datetime import datetime

import draw
import say
from companion import connect, read_screen

# Firmware before v2.0 used 66 / 29, which upstream gave to its CLI since:
# asked with the new code, such firmware answers an error, and we ask again.
CMD_GET_SCREENSHOT_OLD = 66
RESP_SCREENSHOT_OLD = 29

# The frame's type byte (MyMeshScreenshot.h)
DISPLAY_TYPE_OLED = 0   # page-based, column-major (SH1106/SSD1306)
DISPLAY_TYPE_EINK = 1   # row-major, MSB-first, 1=white/0=black (GxEPD2)
DISPLAY_TYPE_RGB565 = 2 # row-major, 16-bit little-endian (colour screens, e.g. Wio Tracker L2)
DISPLAY_TYPE_SHARP = 4  # (3 is RGB565 RLE, companion.py unpacks it) row-major, LSB-first, 1=white (Adafruit_SharpMem's buffer)

TYPE_NAMES = {DISPLAY_TYPE_EINK: "e-ink", DISPLAY_TYPE_RGB565: "colour", DISPLAY_TYPE_SHARP: "Sharp"}


def _expected_buffer_size(width, height, display_type, rotation=0):
    """Bytes the firmware should send for given dims+type."""
    if display_type == DISPLAY_TYPE_RGB565:
        return width * height * 2
    if display_type == DISPLAY_TYPE_EINK:   # the panel's own rows, each whole bytes
        across, down = (height, width) if rotation & 1 else (width, height)
        return (across + 7) // 8 * down
    return (width * height) // 8   # no padding


# Each gives the picture's RGB bytes, row by row. Black-and-white ones go by a
# byte a pixel (0 or 255) first.
def _rgb(flat):
    out = bytearray(3 * len(flat))
    out[0::3] = out[1::3] = out[2::3] = flat
    return bytes(out)


_MSB = [bytes(255 * (b >> (7 - i) & 1) for i in range(8)) for b in range(256)]
_LSB = [p[::-1] for p in _MSB]


def _rows(buf, w, h, stride, bits, blank):
    """A panel's rows of packed bits as a byte a pixel; what didn't come is `blank`."""
    buf = bytes(buf[:stride * h]).ljust(stride * h, blank)
    return b"".join(b"".join([bits[b] for b in buf[y * stride:(y + 1) * stride]])[:w] for y in range(h))


def _turned(flat, w, h, rotation):
    """The w x h panel's pixels as GFX draws on it at that rotation (0-3):
    (x, y) of the picture is the panel's
      1: w-1-y, x    2: w-1-x, h-1-y    3: y, h-1-x
    (width, height, pixels) of the picture."""
    if rotation == 2:
        return w, h, flat[::-1]
    if rotation == 1:
        return h, w, b"".join(flat[x::w] for x in reversed(range(w)))
    if rotation == 3:
        return h, w, b"".join(flat[x::w][::-1] for x in range(w))
    return w, h, flat


def oled_to_rgb(buf, w, h):
    """SH1106/SSD1306: pages of 8 rows, a byte a column, bit 0 on top."""
    buf = bytes(buf).ljust(w * ((h + 7) // 8), b"\0")
    pages = [[_LSB[b] for b in buf[p:p + w]] for p in range(0, w * ((h + 7) // 8), w)]
    return _rgb(b"".join(bytes([col[y & 7] for col in pages[y >> 3]]) for y in range(h)))


def eink_to_rgb(buf, w, h, rotation):
    """GxEPD2, any panel and rotation (0-3).

    The firmware sends GxEPD2's own width()/height() (WIDTH_VISIBLE, not the
    whole physical WIDTH) and its rotation. The buffer is always in the
    panel's own coordinates: row-major, MSB first, 1 = white (paper). The
    panel may be taller than wide (the 2.13") or wider than tall (the 4.2"
    and 4.26", the T1's LCD): the rotation says which side is which.
    """
    if not w or not h:
        return b""
    vw, vh = (h, w) if rotation & 1 else (w, h)
    return _rgb(_turned(_rows(buf, vw, vh, len(buf) // vh, _MSB, b"\xff"), vw, vh, rotation)[2])


def sharp_to_rgb(buf, w, h, rotation):
    """Adafruit_SharpMem's buffer: rows of `w` pixels, LSB first, 1 = white; the panel's own
    way up, turned by `rotation`. (width, height, RGB)"""
    w, h, flat = _turned(_rows(buf, w, h, w // 8, _LSB, b"\xff"), w, h, rotation)
    return w, h, _rgb(flat)


def rgb565_to_rgb(buf):
    """A colour screen's: 16 bits a pixel, little-endian."""
    px = array.array("H", bytes(buf))
    if sys.byteorder == "big":
        px.byteswap()
    seen = {}
    for v in set(px):   # a screen has few colours next to its pixels
        r, g, b = v >> 11, v >> 5 & 63, v & 31
        seen[v] = bytes((r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2))
    return b"".join([seen[v] for v in px])


def to_rgb(shot):
    """What companion.read_screen() gave as (width, height, RGB bytes)."""
    kind, rotation, w, h, buf = shot
    if kind == DISPLAY_TYPE_RGB565:
        return w, h, rgb565_to_rgb(buf)
    if kind == DISPLAY_TYPE_EINK:
        return w, h, eink_to_rgb(buf, w, h, rotation)
    if kind == DISPLAY_TYPE_SHARP:
        return sharp_to_rgb(buf, w, h, rotation)
    return w, h, oled_to_rgb(buf, w, h)


def png(w, h, rgb, scale=1):
    """The picture as a PNG file's bytes, each pixel `scale` x `scale`."""
    rows = []
    for y in range(h):
        row = rgb[3 * w * y:3 * w * (y + 1)]
        if scale > 1:
            row = b"".join(row[i:i + 3] * scale for i in range(0, len(row), 3))
        rows.append((b"\0" + row) * scale)
    chunk = lambda kind, data: struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w * scale, h * scale, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(b"".join(rows), 9)) + chunk(b"IEND", b""))


def to_image(shot, scale=1):
    """The same as a Pillow image, for the device tests."""
    from PIL import Image
    w, h, rgb = to_rgb(shot)
    img = Image.frombytes("RGB", (w, h), rgb)
    return img.resize((w * scale, h * scale), Image.Resampling.NEAREST) if scale > 1 else img


def generate_filename():
    """A timestamped file (local time) in tools/pngs."""
    out = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "pngs")
    os.makedirs(out, exist_ok=True)
    return os.path.join(out, datetime.now().strftime("screenshot_%Y-%m-%d_%H-%M-%S.png"))


def take(dev):
    """read_screen()'s answer from any firmware; exits with the reason without one."""
    shot = read_screen(dev) or read_screen(dev, cmd=CMD_GET_SCREENSHOT_OLD, code=RESP_SCREENSHOT_OLD, timeout=5)
    if shot is None:
        sys.exit("No screenshot: a build without ENABLE_SCREENSHOT, or the phone app is connected.")
    kind, rotation, w, h, buf = shot
    size = _expected_buffer_size(w, h, kind, rotation)
    if len(buf) != size:
        sys.exit(f"The frame came damaged: {len(buf)} bytes of {size}.")
    return shot


def save(shot, path=None, scale=1):
    """The PNG file; where it went."""
    path = path or generate_filename()
    with open(path, "wb") as f:
        f.write(png(*to_rgb(shot), scale))
    return path


def cmd_screenshot(args):
    dev, _ = connect(args.port, console=False)
    with dev:
        say.progress("reading the screen")
        try:
            shot = take(dev)
        finally:
            say.done()
    if args.show:
        cols, rows = draw.shutil.get_terminal_size((80, 24))
        print("\n".join(draw.screen(*to_rgb(shot), cols, rows - 1)))
        if not args.out:
            return
    path = save(shot, args.out, args.scale)
    kind, rotation, w, h, _ = shot
    print(f"{w}x{h} {TYPE_NAMES.get(kind, 'OLED')}, rotation {rotation}: saved as {path}")
