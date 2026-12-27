#!/usr/bin/env python3
"""
What the tests on the computer run of the firmware's code: line coverage by
part and by file. It says where nothing looks; a line that ran is not a line
checked, so there is no limit to pass.

    python3 tools/coverage.py                # the summary; every line in .pio/coverage/html/index.html
    python3 tools/coverage.py --markdown F   # the summary added to a file too (GitHub's $GITHUB_STEP_SUMMARY)

Needs PlatformIO and gcovr (pip), or uv, which fetches it. Not counted: the
code only a board has (the radio, displays, sensors, storage chips, WiFi).
"""

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / ".pio" / "coverage"
ENVS = ["native", "native_kiss_modem", "native_firmware", "native_screen_eink", "native_screen_one_button", "native_lvgl"]
PARTS = [("examples/companion_radio/ui-core/", "Shared by both UIs (ui-core)"),
         ("examples/companion_radio/ui-new/", "Button UI (ui-new)"),
         ("examples/companion_radio/ui-lvgl/", "Touch UI (ui-lvgl)"),
         ("examples/companion_radio/", "Companion: messages, app, storage"),
         ("src/helpers/", "src/helpers"),
         ("src/", "Mesh (src)")]


def pio():
    p = shutil.which("pio") or os.path.expanduser("~/.platformio/penv/bin/pio")
    if not os.path.exists(p):
        sys.exit("PlatformIO (pio) not found")
    return p


def test(env):
    """One env's tests, built with counters in a folder of its own."""
    build = OUT / env
    shutil.rmtree(build, ignore_errors=True)   # the counts of the run before
    r = subprocess.run([pio(), "test", "-e", env, "-vv"], cwd=ROOT, capture_output=True, text=True, env={
        **os.environ, "PLATFORMIO_BUILD_DIR": str(build), "PLATFORMIO_EXTRA_SCRIPTS": "pre:variants/sim/coverage_build.py"})
    print(f"{'ok' if r.returncode == 0 else 'FAILED':8} {env}", flush=True)
    return "" if r.returncode == 0 else f"{env}:\n{failures(r.stdout, r.stderr)}"


def failures(out, err):
    """What went wrong, out of a run whose end is the compiler's warnings: each
    failed check or error with the lines after it; else the end of both."""
    lines = (out + "\n" + err).split("\n")
    keep = set()
    for i, l in enumerate(lines):
        if re.search(r": Failure$|\berror:|ERROR: |runtime error|the device hangs|undefined reference", l):
            keep.update(range(i, min(i + 14, len(lines))))
    return "\n".join(lines[i] for i in sorted(keep))[:12000] or (out[-4000:] + "\n" + err[-4000:])


def gcovr(*args):
    cmd = [shutil.which("gcovr")] if shutil.which("gcovr") else [shutil.which("uvx") or sys.exit("gcovr not found: pip install gcovr"), "gcovr"]
    tool = ["--gcov-executable", "xcrun llvm-cov gcov"] if sys.platform == "darwin" else []
    subprocess.run([*cmd, *tool, "--root", str(ROOT), "--filter", "src/", "--filter", "examples/companion_radio/",
                    "--exclude", "src/helpers/(CommonCLI|RegionMap).cpp",   # a repeater's, never called here
                    "--gcov-ignore-errors=no_working_dir_found", "--gcov-ignore-parse-errors=all",
                    "--merge-mode-functions=merge-use-line-min", *args, str(OUT)], cwd=ROOT, check=True)


def summary(files):
    part = lambda f: next(name for prefix, name in PARTS if f.startswith(prefix))
    lines = defaultdict(lambda: [0, 0])
    for f in files:
        for k in (part(f["filename"]), "All of it"):
            lines[k][0] += f["line_covered"]
            lines[k][1] += f["line_total"]
    pct = lambda c, t: f"{100 * c // t if t else 100}%"
    md = ["## Test coverage", "", "Lines run by the tests on the computer. The code only a board has isn't counted.", "",
          "| Part | Lines run | |", "| --- | ---: | ---: |"]
    md += [f"| {k} | {pct(*lines[k])} | {lines[k][0]} of {lines[k][1]} |" for k in [n for _, n in PARTS if n in lines] + ["All of it"]]
    least = sorted(files, key=lambda f: f["line_covered"] - f["line_total"])[:25]
    md += ["", "Most lines not run:", "", "| File | Lines run | Not run |", "| --- | ---: | ---: |"]
    md += [f"| {f['filename']} | {pct(f['line_covered'], f['line_total'])} | {f['line_total'] - f['line_covered']} |" for f in least]
    return "\n".join(md) + "\n"


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--markdown", metavar="FILE", help="add the summary to this file")
    a = ap.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    for e in ENVS:   # one after another: they share .pio/libdeps
        subprocess.run([pio(), "pkg", "install", "-s", "-e", e], cwd=ROOT, check=True)
    with ThreadPoolExecutor(3) as ex:
        bad = [b for b in ex.map(test, ENVS) if b]
    html = OUT / "html"
    shutil.rmtree(html, ignore_errors=True)
    html.mkdir()
    gcovr("--json-summary", str(OUT / "summary.json"), "--html-nested", str(html / "index.html"))
    md = summary(json.loads((OUT / "summary.json").read_text())["files"])
    print("\n" + md)
    if a.markdown:
        with open(a.markdown, "a", encoding="utf8") as f:
            f.write(md)
    if bad:
        sys.exit("\n".join(bad))


if __name__ == "__main__":
    main()
