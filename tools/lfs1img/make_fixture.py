#!/usr/bin/env python3
"""Makes test/test_lfs_migrate/lfs1_image.h: a littlefs 1 filesystem as the
nRF52 core's InternalFS made it (128-byte blocks, 224 of them), built by the
core's own littlefs 1 (mkv1.c, against the framework package PlatformIO
installs for the nRF52 builds), from made-up files. Run from the repo root."""
import glob, os, random, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "..", "test", "test_lfs_migrate", "lfs1_image.h")
v1 = glob.glob(os.path.expanduser(
    "~/.platformio/packages/framework-arduinoadafruitnrf52*/libraries/Adafruit_LittleFS/src/littlefs"))
if not v1:
    sys.exit("no Adafruit nRF52 framework package: build an nRF52 env once first")

rng = random.Random(7)
files = {   # made up: sizes like a device's, no real key or bond
    "/_main.id": bytes(rng.randrange(256) for _ in range(96)),
    "/adafruit/bond_prph/AABBCCDDEEFF": bytes(rng.randrange(256) for _ in range(110)),
    "/prefs.json": ('{"name":"test node",' + ",".join(f'"k{i}":{i}' for i in range(400)) + "}").encode()[:3600],
    "/trail": bytes((i * 7) & 255 for i in range(1900)),
    "/a/b/c/deep": b"deep file",
}
dirs = ["/adafruit", "/adafruit/bond_cntr", "/adafruit/bond_prph", "/a", "/a/b", "/a/b/c"]

with tempfile.TemporaryDirectory() as tmp:
    exe = os.path.join(tmp, "mkv1")
    src = v1[0]
    subprocess.run(["cc", "-O1", "-DCFG_DEBUG=0", "-DLFS_NO_MALLOC", "-DLFS_NO_ASSERT", "-I", src, "-o", exe,
                    os.path.join(HERE, "mkv1.c"), os.path.join(src, "lfs.c"), os.path.join(src, "lfs_util.c")],
                   check=True)
    lines = [f"d {d}" for d in dirs]
    for i, (path, data) in enumerate(files.items()):
        fn = os.path.join(tmp, f"f{i}")
        open(fn, "wb").write(data)
        lines.append(f"f {path} {fn}")
    img_path = os.path.join(tmp, "img.bin")
    subprocess.run([exe, img_path], input="\n".join(lines) + "\n", text=True, check=True)
    img = open(img_path, "rb").read()

used = max(i for i in range(0, len(img), 128) if img[i:i + 128] != b"\xff" * 128) + 128
body = "\n".join("  " + ", ".join(f"0x{x:02x}" for x in img[i:i + 24]) + "," for i in range(0, used, 24))
open(OUT, "w").write(f"""#pragma once
// A littlefs 1 filesystem as the nRF52 core's InternalFS made it (128-byte
// blocks, 224 of them): its first {used} bytes, the rest erased (0xFF).
// Made by tools/lfs1img/make_fixture.py with the core's own littlefs 1:
//   /_main.id (96)  /adafruit/bond_cntr/  /adafruit/bond_prph/AABBCCDDEEFF (110)
//   /prefs.json (3600, starts {{"name":"test node",)  /trail (1900: byte i is i*7)
//   /a/b/c/deep ("deep file")
#include <stdint.h>
static const uint32_t kLfs1ImageLen = {used};
static const uint8_t kLfs1Image[] = {{
{body}
}};
""")
print(f"{OUT}: {used} bytes")
