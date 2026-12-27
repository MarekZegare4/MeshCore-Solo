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


def _expected_buffer_size(width, height, display_type):
    """Bytes the firmware should send for given dims+type."""
    if display_type == DISPLAY_TYPE_RGB565:
        return width * height * 2
    if display_type == DISPLAY_TYPE_SHARP:
        return width * height // 8
    if display_type == DISPLAY_TYPE_EINK:
        # GxEPD2 buffer is in physical panel coordinates: row-major,
        # stride = ceil(WIDTH_VISIBLE / 8) bytes, HEIGHT rows.
        # WIDTH_VISIBLE = shorter visible dim regardless of rotation.
        visible_short = min(width, height)
        phys_stride   = (visible_short + 7) // 8
        phys_height   = max(width, height)
        return phys_stride * phys_height
    # OLED: packed bits, no padding
    return (width * height) // 8


# Each gives the picture's RGB bytes, row by row. Black-and-white ones go by a
# byte a pixel (0 or 1) first.
def _rgb(bits):
    return b"".join(_BW[b] for b in bits)


_BW = (b"\0\0\0", b"\xff\xff\xff")


def oled_to_rgb(buf, w, h):
    """SH1106/SSD1306: pages of 8 rows, a byte a column, bit 0 on top."""
    at = lambda i: buf[i] if i < len(buf) else 0
    return _rgb((at((y >> 3) * w + x) >> (y & 7)) & 1 for y in range(h) for x in range(w))


def eink_to_rgb(buf, w, h, rotation):
    """GxEPD2, any panel and rotation (0-3).

    The firmware sends GxEPD2's own width()/height() (WIDTH_VISIBLE, not the
    whole physical WIDTH) and its rotation. The buffer is always in the
    panel's own coordinates: row-major, MSB first, 1 = white (paper), a row as
    many bytes as the panel is wide -- the shorter side, so the buffer's
    length by the longer one says how many.

    From GxEPD2's drawPixel (W, H: the panel's visible sides):
      rot 0: x, y    rot 1: W-1-y, x    rot 2: W-1-x, H-1-y    rot 3: y, H-1-x
    """
    if not w or not h:
        return b""
    vw, vh = (h, w) if rotation & 1 else (w, h)
    stride = len(buf) // max(w, h)
    place = [lambda x, y: (x, y), lambda x, y: (vw - 1 - y, x),
             lambda x, y: (vw - 1 - x, vh - 1 - y), lambda x, y: (y, vh - 1 - x)][rotation & 3]

    def pixel(x, y):
        px, py = place(x, y)
        i = (px >> 3) + py * stride
        return buf[i] >> (7 - (px & 7)) & 1 if i < len(buf) else 1
    return _rgb(pixel(x, y) for y in range(h) for x in range(w))


def sharp_to_rgb(buf, w, h, rotation):
    """Adafruit_SharpMem's buffer: rows of `w` pixels, LSB first, 1 = white; the panel's own
    way up, turned by `rotation` (GFX: 90 degrees each, the panel's right edge on top for 1).
    (width, height, RGB)"""
    stride = w // 8
    bit = lambda x, y: buf[y * stride + (x >> 3)] >> (x & 7) & 1
    if rotation == 1:
        return h, w, _rgb(bit(w - 1 - y, x) for y in range(w) for x in range(h))
    if rotation == 2:
        return w, h, _rgb(bit(w - 1 - x, h - 1 - y) for y in range(h) for x in range(w))
    if rotation == 3:
        return h, w, _rgb(bit(y, h - 1 - x) for y in range(w) for x in range(h))
    return w, h, _rgb(bit(x, y) for y in range(h) for x in range(w))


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
    kind, _, w, h, buf = shot
    if len(buf) != _expected_buffer_size(w, h, kind):
        sys.exit(f"The frame came damaged: {len(buf)} bytes of {_expected_buffer_size(w, h, kind)}.")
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
