#!/usr/bin/env python3
# Power-cut sweep on an nRF52 test build (SOLO_TEST_HOOKS): `fscut <n> <what>`
# restarts the chip just before the n-th flash erase or program; after each
# restart the device must come up with its key, its setting, its files and,
# for file0/file1, a whole /cut. Run on a board with a QSPI filesystem
# (L1 family): "move" erases the 4 KB area and moves the legacy one again.
#   powercut.py --port /dev/cu.usbmodemX <what> [step] [start] [end]
#   what: move | prefs | file0 | file1 | records
# records: RecordFiles (the contacts' and advert blobs' files) on a 128-byte
# littlefs below 0xD4000, `reccut`: each n runs the next step (a save or a
# one-record write, in place) cut at its n-th operation; the list after the
# restart must be each file whole, the step's or the one before (reccut check).
# A save cut short leaves its temp file (/prefs.tmp) beside the old file: by
# design, the next save overwrites it, so the tree check ignores *.tmp.
# Test files are removed at the end; flash the release build back after.
import sys, os, time, argparse
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hwtest   # tools/solo on the path too
from hwtest import wait_port
from companion import DeviceError
import serial

ap = argparse.ArgumentParser(description="power-cut sweep over flash operations")
ap.add_argument("--port", required=True)
ap.add_argument("what", choices=["move", "prefs", "file0", "file1", "records"])
ap.add_argument("step", nargs="?", type=int, default=1)
ap.add_argument("start", nargs="?", type=int, default=1)
ap.add_argument("end", nargs="?", type=int, default=0)
args = ap.parse_args()
what, step, PORT = args.what, args.step, args.port
d = hwtest.Dut(PORT)
d.dev.timeout = 30

def key():
    return d.dev.ask(bytes([1, 3]) + b"\0" * 6 + b"ct", 5)[4:36].hex()

def tree():
    out = []
    for i in range(200):
        r = d.cli.run(f"fsls 0 {i}")
        if r.strip() == "> end": break
        if not r[2:].split(",")[0].endswith(".tmp"): out.append(r[2:])
    return out

def cut(n):
    """True when the device restarted, else the operation count."""
    try:
        r = d.cli.run(f"reccut {n}" if what == "records" else f"fscut {n} {what}")
    except (DeviceError, serial.SerialException, OSError):
        r = None
    if r and r.startswith("> "):
        return int(r[2:])
    if r and r.startswith("Error"):
        raise SystemExit(f"cut {n}: {r}")
    d.close()
    p = wait_port(60, gone_first=PORT, board=d.board, prefer=PORT)
    assert p, "no device after the cut"
    time.sleep(1)
    d.open()
    d.dev.timeout = 30
    return True

k0 = key()
t0 = tree() if what in ("move", "prefs") else None
units0 = d.cli.run("get units.imperial")
if what == "records":
    r = d.cli.run("reccut init")
    if r != "> 1":
        raise SystemExit(f"reccut init: {r}")
    # the steps differ (a save, a write; longer, shorter): the most of a few
    total = max(cut(0) for _ in range(6))
    if total is True:
        raise SystemExit("restarted without a cut")
    total += 2
else:
    total = cut(0)
if total is True:
    raise SystemExit("restarted without a cut")
print(f"{what}: {total} flash operations uncut", flush=True)
start = args.start
end = args.end or total
fails = 0
states = {}
for n in range(start, end + 1, step):
    t = time.time()
    res = cut(n)
    info = d.cli.run("fsinfo")
    st = info[2:].split(",")[0]
    states[st] = states.get(st, 0) + 1
    bad = []
    if st == "2": bad.append("FORMATTED")
    if key() != k0: bad.append("KEY")
    if d.cli.run("get units.imperial") != units0: bad.append("SETTING")
    if t0 is not None:
        t1 = tree()
        if t1 != t0: bad.append(f"TREE {sorted(set(t0) ^ set(t1))}")
    if what == "records":
        c = d.cli.run("reccut check")
        if not c.startswith("> ok"): bad.append(f"RECORDS {c}")
        extra = c
    elif what.startswith("file"):
        c = d.cli.run(f"fscheck {what[-1]}")
        if c in ("> bad",): bad.append("CUT FILE DAMAGED")
        extra = c
    else:
        extra = ""
    if res is not True: extra += f" (not cut: {res} ops)"
    print(f"n={n:4d} {info} {extra} {'OK' if not bad else 'FAIL ' + ' '.join(bad)} {time.time()-t:.0f}s", flush=True)
    fails += bool(bad)
print(f"done: {what} cuts {len(range(start, end + 1, step))}, failures {fails}, boot states {states}", flush=True)
if what == "records":
    d.cli.run("reccut end")
for fs in (0, 1):
    for name in ("/cut", "/cut.tmp", "/prefs.tmp"):
        d.cli.run(f"fsrm {fs} {name}")
d.close()
