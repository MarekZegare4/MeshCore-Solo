#!/usr/bin/env python3
"""
A Solo device's screen over USB as a PNG: OLED, e-ink, colour (Wio Tracker L2)
or Sharp memory LCD. The build needs ENABLE_SCREENSHOT, which the solo builds have.

Usage:
    uv run tools/screenshot.py                 # interactive: S takes one, Q leaves
    uv run tools/screenshot.py -o screen.png   # one, to this file
    uv run tools/screenshot.py --scale 3 --port /dev/cu.usbmodem1101
"""

import argparse
import os
import sys
from datetime import datetime

from PIL import Image

from companion import Companion, read_screen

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


def oled_buffer_to_image(buffer, width, height):
    """Decode SH1106/SSD1306 framebuffer (page-based, column-major).
    Each byte covers 8 vertical pixels; bit 0 = top pixel of the byte.
    """
    image = Image.new("1", (width, height), 0)
    pixels = image.load()
    bytes_per_page = width
    for page in range(0, height, 8):
        page_start = (page // 8) * bytes_per_page
        for col in range(width):
            byte_idx = page_start + col
            if byte_idx < len(buffer):
                byte_val = buffer[byte_idx]
                for bit in range(8):
                    if page + bit < height:
                        pixels[col, page + bit] = 1 if (byte_val & (1 << bit)) else 0
    return image.convert("RGB")


def eink_buffer_to_image(buffer, log_width, log_height, rotation):
    """Decode GxEPD2 framebuffer for any panel and rotation (0-3).

    The firmware sends GxEPD2's own width()/height() in the header (uses WIDTH_VISIBLE,
    not the full physical WIDTH) and the GxEPD2 rotation value.

    Buffer layout (always in physical panel coordinates, rotation-independent):
      row-major, stride = GxEPD2_Type::WIDTH / 8 bytes, MSB-first
      byte_idx = phys_x // 8 + phys_y * stride
      bit      = 7 - phys_x % 8
      1 = white (paper), 0 = black (ink)

    Coordinate mapping from GxEPD2 drawPixel (WIDTH = WIDTH_VISIBLE from GFX init):
      rot 0: phys_x = lx,           phys_y = ly
      rot 1: phys_x = WIDTH-1-ly,   phys_y = lx          (WIDTH = log_height)
      rot 2: phys_x = WIDTH-1-lx,   phys_y = HEIGHT-1-ly  (WIDTH = log_width, HEIGHT = log_height)
      rot 3: phys_x = ly,           phys_y = HEIGHT-1-lx  (HEIGHT = log_width)

    Physical HEIGHT (panel's longer dimension) = max(log_w, log_h) for any rotation.
    stride = buffer_size // HEIGHT  (no panel-specific constants needed).
    """
    if log_width == 0 or log_height == 0:
        return Image.new("RGB", (1, 1), (255, 255, 255))

    # Physical HEIGHT is always the longer dimension (panel HEIGHT regardless of rotation).
    phys_height = max(log_width, log_height)
    phys_stride = len(buffer) // phys_height    # bytes per physical row (e.g. 16 for 128-wide panel)

    # vis_w / vis_h are the GFX WIDTH / HEIGHT constants (from GxEPD2's Adafruit_GFX init).
    # For odd rotations GFX swaps them, so we reverse-swap to get the physical sizes.
    if rotation & 1:            # odd: GFX was initialized (WIDTH_VIS, HEIGHT) but swapped
        vis_w = log_height      # = GFX WIDTH  = WIDTH_VISIBLE (e.g. 122)
        vis_h = log_width       # = GFX HEIGHT = physical HEIGHT (e.g. 250)
    else:                       # even: no swap
        vis_w = log_width       # = GFX WIDTH  = WIDTH_VISIBLE
        vis_h = log_height      # = GFX HEIGHT = physical HEIGHT

    image  = Image.new("RGB", (log_width, log_height), (255, 255, 255))
    pixels = image.load()

    for ly in range(log_height):
        for lx in range(log_width):
            if rotation == 0:
                phys_x = lx
                phys_y = ly
            elif rotation == 1:
                phys_x = vis_w - 1 - ly   # = log_height - 1 - ly
                phys_y = lx
            elif rotation == 2:
                phys_x = vis_w - 1 - lx   # = log_width  - 1 - lx
                phys_y = vis_h - 1 - ly   # = log_height - 1 - ly
            else:                          # rotation == 3
                phys_x = ly
                phys_y = vis_h - 1 - lx   # = log_width  - 1 - lx

            byte_idx = phys_x // 8 + phys_y * phys_stride
            bit      = 7 - phys_x % 8
            if byte_idx < len(buffer):
                raw   = (buffer[byte_idx] >> bit) & 1
                color = (255, 255, 255) if raw else (0, 0, 0)
                pixels[lx, ly] = color

    return image


def sharp_buffer_to_image(buffer, width, height, rotation):
    """Adafruit_SharpMem's buffer: rows of `width` pixels, LSB first, 1 = white;
    the panel's own orientation, turned by `rotation` (GFX: 90 degrees each)."""
    image = Image.new("1", (width, height), 0)
    px = image.load()
    stride = width // 8
    for y in range(height):
        row = buffer[y * stride:(y + 1) * stride]
        for x in range(width):
            px[x, y] = 1 if row[x >> 3] & (1 << (x & 7)) else 0
    if rotation:
        image = image.rotate(90 * rotation, expand=True)   # GFX's rotation 1: the panel's right edge on top
    return image.convert("RGB")


def rgb565_buffer_to_image(buffer, width, height):
    """Colour screen: RGB565 little-endian, row-major."""
    return Image.frombuffer("RGB", (width, height), bytes(buffer), "raw", "BGR;16", 0, 1)


def buffer_to_image(buffer, width, height, display_type, rotation=0, scale=1):
    """Convert framebuffer to PIL Image, optionally upscaled."""
    if display_type == DISPLAY_TYPE_RGB565:
        image_rgb = rgb565_buffer_to_image(buffer, width, height)
    elif display_type == DISPLAY_TYPE_EINK:
        image_rgb = eink_buffer_to_image(buffer, width, height, rotation)
    elif display_type == DISPLAY_TYPE_SHARP:
        image_rgb = sharp_buffer_to_image(buffer, width, height, rotation)
    else:
        image_rgb = oled_buffer_to_image(buffer, width, height)

    if scale > 1:
        image_rgb = image_rgb.resize(
            (image_rgb.width * scale, image_rgb.height * scale),
            Image.Resampling.NEAREST,
        )

    return image_rgb


def to_image(shot, scale=1):
    """What companion.read_screen() gave as a picture."""
    kind, rotation, width, height, buf = shot
    return buffer_to_image(buf, width, height, kind, rotation=rotation, scale=scale)


def generate_filename():
    """A timestamped file (local time) in tools/pngs."""
    os.makedirs("tools/pngs", exist_ok=True)
    return os.path.join("tools/pngs", datetime.now().strftime("screenshot_%Y-%m-%d_%H-%M-%S.png"))


def capture(dev, filename, scale):
    """The screen to `filename`; False (and the reason printed) without one."""
    shot = read_screen(dev) or read_screen(dev, cmd=CMD_GET_SCREENSHOT_OLD, code=RESP_SCREENSHOT_OLD, timeout=5)
    if shot is None:
        print("No screenshot: a build without ENABLE_SCREENSHOT, or the phone app is connected.")
        return False
    kind, rotation, width, height, buf = shot
    expected = _expected_buffer_size(width, height, kind)
    if len(buf) != expected:
        print(f"The frame came damaged: {len(buf)} bytes of {expected}.")
        return False
    image = to_image(shot, scale)
    image.save(filename)
    print(f"{width}x{height} {TYPE_NAMES.get(kind, 'OLED')}, rotation {rotation}: "
          f"saved as {filename} ({image.width}x{image.height})")
    return True


def main():
    ap = argparse.ArgumentParser(description="The device's screen over USB as a PNG")
    ap.add_argument("--port", "-p", help="serial port (default: auto-detect)")
    ap.add_argument("--scale", "-s", type=int, default=1, help="upscale factor (default: 1, none)")
    ap.add_argument("--out", "-o", help="take one screenshot to this file and exit")
    args = ap.parse_args()

    with Companion(args.port) as dev:
        if args.out:
            sys.exit(0 if capture(dev, args.out, args.scale) else 1)
        print(f"Connected on {dev.port}. S takes a screenshot, Q leaves.")
        while True:
            try:
                key = input("> ").strip().upper()
            except (KeyboardInterrupt, EOFError):
                print()
                break
            if key == "Q":
                break
            if key == "S":
                capture(dev, generate_filename(), args.scale)
            elif key:
                print("S takes a screenshot, Q leaves.")


if __name__ == "__main__":
    main()
