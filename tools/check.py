#!/usr/bin/env python3
"""Every check a change goes through before it is committed, in one command.

  python3 tools/check.py                  # the usual: a minute or two
  python3 tools/check.py --quick          # the files only, no tests, no compiler: seconds
  python3 tools/check.py --build ENV ...  # also builds these firmwares
  python3 tools/check.py --full           # also the sanitizer tests and every screen size (as CI)
  python3 tools/check.py --only warnings,docs
  python3 tools/check.py --update-warnings    # the warnings as they are now become the known ones
  python3 tools/check.py --update-docs        # the generated tables in the docs written again
  python3 tools/check.py --build ENV ... --update-sizes   # their sizes now become the known ones

CI runs the same checks (run-unit-tests.yml, build-solo-sim.yml). The way a
change goes, and what to think of before it: docs/solo/developer/workflow.md.
"""
import argparse
import ast
import collections
import concurrent.futures
import os
import re
import shutil
import subprocess
import sys
import threading
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
KNOWN = "tools/known_warnings.txt"
SIZES = "tools/firmware_sizes.txt"
SIZE_JUMP = 4096      # more flash than the known size by this is pointed out
SIZE_FULL = 95.0      # as is a firmware this full, in percent
EMXX = "variants/sim/tools/emsdk/upstream/emscripten/em++"
LVGL = ".pio/libdeps/Wio_Tracker_L2_companion_solo_lvgl/lvgl"


class Skip(Exception):
    """The check can't run here (a tool missing); said, never silent."""


def run(*cmd, env=None):
    p = subprocess.run(cmd, cwd=ROOT, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                       env={**os.environ, **(env or {})})
    return p.returncode, p.stdout


def must(*cmd):
    code, out = run(*cmd)
    return [] if code == 0 else [out.strip()[-3000:] or f"{cmd[0]}: exit code {code}"]


def tracked(*globs):
    out = subprocess.check_output(["git", "ls-files", "--cached", "--others", "--exclude-standard", "--", *globs],
                                  cwd=ROOT, text=True).splitlines()
    return [f for f in out if os.path.isfile(os.path.join(ROOT, f))]


def read(path):
    with open(os.path.join(ROOT, path), encoding="utf8", errors="replace") as f:
        return f.read()


def pio():
    exe = shutil.which("pio") or os.path.expanduser("~/.platformio/penv/bin/pio")
    if not os.path.exists(exe):
        raise Skip("PlatformIO not found")
    return exe


# ── The files ─────────────────────────────────────────────────────────────────

def c_i18n():
    return must(sys.executable, "tools/i18n.py", "check")


def c_words():
    return must(sys.executable, "tools/wordlist.py", "check")


def c_boards():
    if sys.version_info < (3, 11):
        raise Skip("needs Python 3.11 (tomllib)")
    return (must(sys.executable, "tools/boardspec/boardspec.py", "lint", "--all")
            + must(sys.executable, "tools/boardspec/boardspec.py", "table", "--check", "docs/solo/hardware.md"))


def c_sources():
    """build_wasm.sh lists its sources by hand; PlatformIO takes the whole directory."""
    script = read("variants/sim/build_wasm.sh")
    return [f"{f}: not among the sources of variants/sim/build_wasm.sh"
            for f in tracked(":(glob)examples/companion_radio/*.cpp") if f not in script]


def slug(heading):
    h = re.sub(r"\[([^\]]*)\]\([^)]*\)", r"\1", re.sub(r"[`*]", "", heading.strip().lower()))
    return re.sub(r"[^\w\- ]", "", h).replace(" ", "-")


HWTESTS = ("<!-- hwtest:tests begin (tools/check.py --update-docs) -->", "<!-- hwtest:tests end -->")


def with_hwtests(readme):
    """tools/README.md with the table of hwtest.py's tests as their docstrings are now (read, not
    imported: that needs pyserial)."""
    rows = ["| Test | Checks |", "| --- | --- |"]
    for fn in ast.parse(read("tools/hwtest.py")).body:
        for d in getattr(fn, "decorator_list", []):
            if isinstance(d, ast.Call) and getattr(d.func, "id", "") == "test":
                reboot = "`--reboot`: " if d.keywords else ""
                text = " ".join((ast.get_docstring(fn) or "").split()).replace("|", "\\|")
                rows.append(f"| `{d.args[0].value}` | {reboot}{text} |")
    head, rest = readme.split(HWTESTS[0])
    return head + HWTESTS[0] + "\n" + "\n".join(rows) + "\n" + HWTESTS[1] + rest.split(HWTESTS[1])[1]


def c_docs():
    """What Solo's pages point at exists: files, headings, build flags, tools."""
    bad = []
    pages = tracked("docs/solo/*.md", "tools/*.md", "README.md", "CONTRIBUTING.md", "RELEASE.md")
    for page in pages:
        for target, anchor in re.findall(r"\]\((?!https?:|mailto:)([^)\s#]*)(?:#([^)\s]*))?\)", read(page)):
            path = os.path.normpath(os.path.join(os.path.dirname(page), target)) if target else page
            if not os.path.exists(os.path.join(ROOT, path)):
                bad.append(f"{page}: no such file: {target}")
            elif anchor and path.endswith(".md") and anchor not in map(slug, re.findall(r"^#+ (.*)$", read(path), re.M)):
                bad.append(f"{page}: no such heading: {target}#{anchor}")
    flags = "docs/solo/developer/build-flags.md"
    code = "\n".join(map(read, tracked("src/*.h", "src/*.cpp", "examples/*.h", "examples/*.cpp", "variants/*.h", "variants/*.cpp")))
    words = set(re.findall(r"\w+", code))
    for flag in sorted(set(re.findall(r"`([A-Z][A-Z0-9]*_[A-Z0-9_]+)(?:=[^`]*)?`", read(flags)))):
        if flag not in words:
            bad.append(f"{flags}: {flag}: no code reads it")
    # The console's keys (test_firmware_cli checks what each row says takes).
    page = "docs/solo/settings-keys.md"
    table = read("examples/companion_radio/ui-core/SettingsCli.h").split("static const Key KEYS[] = {")[1].split("\n};")[0]
    keys, rows = set(re.findall(r'\bK[BX]?\("([^"]+)"', table)), re.findall(r"^\| `([^`]+)` \|", read(page), re.M)
    bad += [f"{page}: no row for the key {k}" for k in sorted(keys - set(rows))]
    bad += [f"{page}: {k}: no such key" for k in sorted(set(rows) - keys)]
    # A source file a guide names exists somewhere.
    names = {os.path.basename(f) for f in tracked("*.h", "*.cpp", "*.sh", "*.py", "*.c")}
    for page in tracked("docs/solo/developer/*.md"):
        text = re.sub(r"```.*?```", "", read(page), flags=re.S)
        for name in sorted(set(re.findall(r"`(?:[\w./-]*/)?(\w+\.(?:h|cpp|sh|py|c))`", text)) - names):
            bad.append(f"{page}: no such source file: {name}")
    readme = read("tools/README.md")
    if with_hwtests(readme) != readme:
        bad.append("tools/README.md: the device tests' table is out of date (tools/check.py --update-docs)")
    for tool in tracked(":(glob)tools/*.py", ":(glob)tools/solo/*.py"):
        if os.path.basename(tool) not in readme:
            bad.append(f"tools/README.md: {os.path.basename(tool)} is missing")
    return bad


# ── The compiler ──────────────────────────────────────────────────────────────

def warnings():
    """{(file, warning): places} in the companion's code, both interfaces on every simulated display."""
    if not os.path.exists(os.path.join(ROOT, EMXX)):
        raise Skip("no emsdk (variants/sim/build_wasm.sh says how to install it)")
    lvgl = os.environ.get("LVGL_DIR") or os.path.join(ROOT, LVGL)
    if not os.path.exists(os.path.join(lvgl, "lvgl.h")):
        raise Skip("no LVGL sources: build the L2 once, or set LVGL_DIR")
    seen = set()
    with concurrent.futures.ThreadPoolExecutor() as ex:
        runs = ex.map(lambda of: run("variants/sim/build_wasm.sh", env={"SIM_WARNINGS": "1", "LVGL_DIR": lvgl, **of}),
                      [{"SIM_UI": "lvgl"}, {"SIM_UI": "new"}, {"SIM_OLED": "square"}]
                      + [{"SIM_EINK": e} for e in ("landscape", "portrait", "wide", "big", "square", "colour", "t1")])
        for code, out in runs:
            if code:
                raise RuntimeError("does not compile:\n" + "\n".join(l for l in out.splitlines() if "error" in l)[-3000:])
            for path, line, text, kind in re.findall(r"^(\S+?):(\d+):\d+: warning: (.*) \[-W([^\]]+)\]$", out, re.M):
                path = os.path.relpath(os.path.normpath(os.path.join(ROOT, path)), ROOT)
                if path.startswith("examples/companion_radio/"):
                    seen.add((path, kind, int(line), text))
    found = collections.defaultdict(list)
    for path, kind, line, text in sorted(seen):
        found[path, kind].append(f"{path}:{line}: {text} [{kind}]")
    return found


def c_warnings():
    known = {}
    for line in read(KNOWN).splitlines():
        if line and line[0] != "#":
            n, path, kind = line.split()
            known[path, kind] = int(n)
    bad = []
    for key, places in warnings().items():
        if len(places) > known.get(key, 0):
            bad.append(f"{len(places)} where {known.get(key, 0)} are known:\n    " + "\n    ".join(places))
    return bad


def update_warnings():
    with open(os.path.join(ROOT, KNOWN), "w", encoding="utf8") as f:
        f.write("# Warnings the companion's code had when tools/check.py began to count them:\n"
                "# how many, file, kind. More of them fails the check. Only ever make it shorter:\n"
                "# fix some, then python3 tools/check.py --update-warnings\n")
        for (path, kind), places in sorted(warnings().items()):
            f.write(f"{len(places)} {path} {kind}\n")


# ── The tests and the builds ──────────────────────────────────────────────────

PIO = threading.Lock()   # one PlatformIO at a time: after platformio.ini changes each clears .pio/build, the other's too


def tests(*args):
    with PIO:
        code, out = run(pio(), "test", *args)
    if code == 0 and re.search(r"\d+ test cases: \d+ succeeded", out):
        return []
    log = f".pio/check-{args[1]}.log"
    with open(os.path.join(ROOT, log), "w", encoding="utf8") as f:
        f.write(out)
    lines = [l for l in out.splitlines() if re.search(r"FAILED|error|ERRORED|Failure", l)]
    return ["\n".join(lines[-40:] or [out[-3000:]]) + f"\nall of it: {log}"]


def tools():
    """tools/*.py against the whole firmware on a pseudo-terminal (test/tools), its test classes at the same time."""
    if os.name == "nt":
        raise Skip("no pseudo-terminals on Windows")
    py = [sys.executable]
    if run(*py, "-c", "import cryptography, PIL, serial")[0]:
        if not shutil.which("uv"):
            raise Skip("needs pyserial, cryptography and pillow (pip), or uv")
        py = ["uv", "run", "python"]
    with PIO:
        for env in ("sim_device", "sim_device_button", "sim_device_eink", "sim_device_l2"):
            if bad := build(env):
                return bad
            os.utime(os.path.join(ROOT, ".pio/build", env, "program"))   # up to date for tools/solo/sim.py, which builds it otherwise
    names = re.findall(r"^class (\w+)\((?:ToolsTest|unittest\.TestCase)\):", read("test/tools/test_tools.py"), re.M)
    with concurrent.futures.ThreadPoolExecutor() as ex:
        runs = ex.map(lambda n: run(*py, "-W", "ignore", "-m", "unittest", f"test_tools.{n}", env={"PYTHONPATH": "test/tools"}),
                      [n for n in names if n != "ToolsTest"])
        return [out[-6000:] for code, out in runs if code]


def size_from(out):
    """What PlatformIO said of the firmware it built: flash and RAM, (used, of) each; or None."""
    found = {k.lower(): (int(u), int(o)) for k, u, o in re.findall(r"^(RAM|Flash):.*used (\d+) bytes from (\d+) bytes", out, re.M)}
    return found if len(found) == 2 else None


def build(env, sizes=None):
    """Builds it; `sizes`, when given, gets its size (the sim has none)."""
    code, out = run(pio(), "run", "-e", env)
    if code:
        return ["\n".join([l for l in out.splitlines() if "error" in l.lower()][-20:]) or out[-2000:]]
    if sizes is None:
        return []
    sizes[env] = size_from(out)
    return [] if sizes[env] else ["built, but PlatformIO didn't say its size"]


def known_sizes():
    try:
        rows = [l.split() for l in read(SIZES).splitlines() if l and not l.startswith("#")]
    except FileNotFoundError:
        return {}
    return {env: (int(flash), int(ram)) for env, flash, ram in rows}


def size_lines(sizes, known):
    """(a table's row, a warning or None) for each firmware built."""
    for env, s in sizes.items():
        (flash, room), (ram, _) = s["flash"], s["ram"]
        full = 100 * flash / room
        was = known.get(env)
        d_flash, d_ram = (flash - was[0], ram - was[1]) if was else (None, None)
        diff = lambda d: "new" if d is None else f"{d:+d}"
        warn = []
        if d_flash is not None and d_flash >= SIZE_JUMP:
            warn.append(f"{d_flash} bytes of flash more than in {SIZES}")
        if full >= SIZE_FULL:
            warn.append(f"flash {full:.1f} % full, {room - flash} bytes left")
        yield ((env, str(flash), f"{full:.1f} %", diff(d_flash), str(ram), diff(d_ram)),
               f"{env}: {'; '.join(warn)}" if warn else None)


def show_sizes(sizes):
    head = ("firmware", "flash", "full", "change", "RAM", "change")
    rows = list(size_lines(sizes, known_sizes()))
    table = [head] + [r for r, _ in rows]
    width = [max(len(r[i]) for r in table) for i in range(len(head))]
    print()
    for r in table:
        print("  ".join(c.ljust(w) if i == 0 else c.rjust(w) for i, (c, w) in enumerate(zip(r, width))))
    for _, w in rows:
        if w:   # GitHub shows "::warning::" lines on the pull request
            print(("::warning::" if os.environ.get("GITHUB_ACTIONS") else "warning  ") + w)
    if os.environ.get("GITHUB_STEP_SUMMARY"):
        with open(os.environ["GITHUB_STEP_SUMMARY"], "a", encoding="utf8") as f:
            f.write("| " + " | ".join(head) + " |\n|---|" + "---:|" * (len(head) - 1) + "\n")
            f.writelines("| " + " | ".join(r) + " |\n" for r, _ in rows)


def update_sizes(sizes):
    every = {**known_sizes(), **{e: (s["flash"][0], s["ram"][0]) for e, s in sizes.items()}}
    with open(os.path.join(ROOT, SIZES), "w", encoding="utf8") as f:
        f.write("# Flash and RAM of the firmwares, in bytes, that check.py --build compares with\n"
                "# (--update-sizes writes them: with a release, or a change meant to cost that much).\n")
        f.writelines(f"{e} {fl} {ra}\n" for e, (fl, ra) in sorted(every.items()))


QUICK = {"i18n": c_i18n, "words": c_words, "boards": c_boards, "sources": c_sources, "docs": c_docs}
USUAL = {"warnings": c_warnings,
         "native": lambda: tests("-e", "native", "-e", "native_kiss_modem"),
         "firmware": lambda: tests("-e", "native_firmware", "-a", "--gtest_shuffle"),
         "tools": tools}
SCREENS = ["screen_square", "screen_eink", "screen_eink_portrait", "screen_eink_wide", "screen_one_button", "lvgl"]   # variants/sim/platformio.ini
FULL = {"sanitize": lambda: tests("-e", "native_firmware_sanitize", "-e", "native_sanitize"),
        "screens": lambda: tests(*[a for s in SCREENS for a in ("-e", "native_" + s)])}


def timed(fn):
    t = time.time()
    try:
        bad, state = fn(), None
        state = "FAILED" if bad else "ok"
    except Skip as e:
        bad, state = [str(e)], "SKIPPED"
    except Exception as e:   # a check that broke has not passed
        bad, state = [f"{type(e).__name__}: {e}"], "FAILED"
    return state, bad, time.time() - t


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--quick", action="store_true", help="the files only: no tests, no compiler")
    ap.add_argument("--full", action="store_true", help="also the sanitizer tests and every screen size")
    ap.add_argument("--only", help="comma-separated: " + ", ".join([*QUICK, *USUAL, *FULL]))
    ap.add_argument("--build", nargs="+", action="extend", metavar="ENV", default=[], help="firmwares to build too, one after another")
    ap.add_argument("--strict", action="store_true", help="a skipped check fails too (CI)")
    ap.add_argument("--update-warnings", action="store_true", help=f"write {KNOWN}")
    ap.add_argument("--size", nargs=2, metavar=("ENV", "LOG"), help="nothing but the size of a firmware, from the log of its build (CI)")
    ap.add_argument("--update-sizes", action="store_true", help=f"with --build: write {SIZES}")
    ap.add_argument("--update-docs", action="store_true", help="write the docs' generated tables")
    a = ap.parse_args()
    if a.size:
        size = size_from(read(a.size[1]))
        if not size:
            print(f"no size in {a.size[1]}")
            return 1
        show_sizes({a.size[0]: size})
        return 0
    if a.update_docs:
        subprocess.check_call([sys.executable, "tools/boardspec/boardspec.py", "table", "--write", "docs/solo/hardware.md"], cwd=ROOT)
        text = with_hwtests(read("tools/README.md"))
        with open(os.path.join(ROOT, "tools/README.md"), "w", encoding="utf8") as f:
            f.write(text)
        return 0
    if a.update_warnings:
        update_warnings()
        return 0
    every = {**QUICK, **USUAL, **FULL}
    if a.only:
        names = a.only.split(",")
        if set(names) - set(every):
            ap.error("no such check: " + ", ".join(sorted(set(names) - set(every))))
        checks = {n: every[n] for n in names}
    else:
        checks = {**QUICK, **({} if a.quick else USUAL), **(FULL if a.full else {})}

    failed = skipped = 0
    sizes = {}

    def show(name, result):
        nonlocal failed, skipped
        state, bad, took = result
        failed += state == "FAILED"
        skipped += state == "SKIPPED"
        print(f"{state:8} {name}  ({took:.0f} s)", flush=True)
        for b in bad:
            print("  " + b.replace("\n", "\n  "), flush=True)

    with concurrent.futures.ThreadPoolExecutor(4) as ex:
        jobs = {ex.submit(timed, fn): n for n, fn in checks.items()}
        for j in concurrent.futures.as_completed(jobs):
            show(jobs[j], j.result())
    for env in a.build:   # one at a time: they share PlatformIO's packages
        show(env, timed(lambda: build(env, sizes)))
    sizes = {e: v for e, v in sizes.items() if v}
    if sizes:
        show_sizes(sizes)
        if a.update_sizes:
            update_sizes(sizes)
    print(f"\n{failed} failed, {skipped} skipped" if failed or skipped else "\nAll good")
    return 1 if failed or (a.strict and skipped) else 0


if __name__ == "__main__":
    sys.exit(main())
