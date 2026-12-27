#!/usr/bin/env python3
"""
tools/solo as one file, solo.py, for a release: to download and run, without
the repository.

    python3 tools/onefile.py [-o out/solo.py] [--version v2.6.0]

In it, as readable text: the program's modules and pyserial (USB needs nothing
else, any Python from 3.9 will do), and the language packs made from the
translations. uv, reading its header, brings what Bluetooth and encrypted
backups need. "Try a device" is the one thing left out: it needs the sources.
"""

import argparse
import base64
import os
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SERIAL = ("__init__", "serialutil", "serialposix", "serialwin32", "win32", "tools/__init__", "tools/list_ports", "tools/list_ports_common",
          "tools/list_ports_linux", "tools/list_ports_osx", "tools/list_ports_posix", "tools/list_ports_windows")

# How the program calls itself, in its help and hints.
CALLED = (("uv run tools/solo", "uv run solo.py"),
          ("tools/gpx/trail_", "trail_"), ("tools/pngs/screenshot_", "screenshot_"),
          ("Without uv: pip install\npyserial (and cryptography for encrypted backups, bleak for Bluetooth), then\npython3 tools/solo.",
           "Without uv: python3 solo.py;\nencrypted backups then need pip install cryptography, Bluetooth pip install bleak."))
KEPT_AS_IS = ("place.py",)   # says how to get the sources

HEAD = '''#!/usr/bin/env python3
# /// script
# requires-python = ">=3.9"
# dependencies = ["bleak", "cryptography"]
# ///
"""
Solo {version} in one file: a MeshCore Solo device from this computer.

    uv run solo.py          the menus (uv: https://docs.astral.sh/uv/)
    python3 solo.py         the same without uv: over USB nothing to install
    uv run solo.py --help   its commands

Made by tools/onefile.py of https://github.com/MarekZegare4/MeshCore-Solo
(MIT License): each module of tools/solo is below as it is there. With it goes
pyserial {serial} (https://github.com/pyserial/pyserial), under its own licence:

{licence}
"""

import sys

if sys.version_info < (3, 9):
    sys.exit("Solo needs Python 3.9 or newer.")

import os

# Only what's in here and installed: not a json.py that happens to lie in the same folder.
if sys.path and os.path.realpath(sys.path[0] or ".") == os.path.dirname(os.path.realpath(__file__)):
    del sys.path[0]

import importlib.abc
import importlib.util

MODULES = {{}}
'''

LICENCE = '''Copyright (c) 2001-2020 Chris Liechti <cliechti@gmx.net>
All Rights Reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are
met:

  * Redistributions of source code must retain the above copyright
    notice, this list of conditions and the following disclaimer.

  * Redistributions in binary form must reproduce the above
    copyright notice, this list of conditions and the following
    disclaimer in the documentation and/or other materials provided
    with the distribution.

  * Neither the name of the copyright holder nor the names of its
    contributors may be used to endorse or promote products derived
    from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
"AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.'''

TAIL = '''

class Inside(importlib.abc.MetaPathFinder, importlib.abc.InspectLoader):
    """Imports the modules above, before any of the same name elsewhere."""

    def find_spec(self, name, path=None, target=None):
        return importlib.util.spec_from_loader(name, self) if name in MODULES else None

    def is_package(self, name):
        return MODULES[name][0].endswith("/__init__.py")

    def get_source(self, name):
        return MODULES[name][1]

    def get_code(self, name):
        path, text = MODULES[name]
        return compile(text, "solo.py/" + path, "exec", dont_inherit=True)


if __name__ == "__main__":
    sys.meta_path.insert(0, Inside())
    exec(sys.meta_path[0].get_code("__main__"), {"__name__": "__main__", "__builtins__": __builtins__})
'''


def quoted(text):
    """A Python literal of it that still reads as the text."""
    out = 'r"""' + text + '"""'
    if '"""' in text or text.endswith(('"', "\\")):
        out = '"""' + text.replace("\\", "\\\\").replace('"""', '\\"\\"\\"') + '"""'
    if eval(out) != text:
        raise ValueError("a module that doesn't come back the same")
    return out


def modules():
    """[(name, path, text)] of the program and of pyserial."""
    unused = {old for old, _ in CALLED}
    for f in sorted((ROOT / "tools/solo").glob("*.py")):
        text = f.read_text(encoding="utf-8")
        if f.name not in KEPT_AS_IS:
            for old, new in reversed(CALLED):   # the longest first
                if old in text:
                    unused.discard(old)
                    text = text.replace(old, new)
        yield f.stem, f.name, text
    if unused:
        sys.exit(f"tools/onefile.py: no longer in tools/solo, CALLED is out of date: {unused}")
    import serial
    for m in SERIAL:
        name = "serial." + m.replace("/", ".")
        yield name[:-len(".__init__")] if name.endswith(".__init__") else name, f"serial/{m}.py", \
            (Path(serial.__file__).parent / f"{m}.py").read_text(encoding="utf-8")


def languages():
    sys.path.insert(0, str(ROOT / "tools"))
    import i18n
    errors = []
    rows = i18n.language_rows(errors)
    if errors:
        sys.exit("\n".join("error: " + e for e in errors))
    return [(code, name, done, total, i18n.make_pack(lid, code, rule, name, texts, int(time.time())))
            for lid, code, rule, name, texts, done, total in rows]


def packed(version):
    out = [f'"""What tools/onefile.py put in."""\n\nimport base64\n\nVERSION = {version!r}\nLANGUAGES = [']
    for code, name, done, total, pack in languages():
        text = base64.b64encode(pack).decode()
        lines = "\n".join(f"        {text[i:i + 120]!r}" for i in range(0, len(text), 120))
        out.append(f"    ({code!r}, {name!r}, {done}, {total}, base64.b64decode(\n{lines})),")
    return "\n".join(out) + "\n]\n"


def make(version):
    import serial
    out = [HEAD.format(version=version, serial=serial.__version__, licence=LICENCE)]
    for name, path, text in [*modules(), ("packed", "packed.py", packed(version))]:
        out.append(f"\n\n# {'─' * 4} {path} {'─' * (90 - len(path))}\nMODULES[{name!r}] = ({path!r}, {quoted(text)})\n")
    return "".join(out) + TAIL


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", "-o", default=str(ROOT / "out/solo.py"))
    ap.add_argument("--version", help="shown by --version (default: from git)")
    args = ap.parse_args()
    version = args.version or subprocess.check_output(["git", "describe", "--tags", "--always", "--dirty", "--match", "v*"], cwd=ROOT, text=True).strip()
    text = make(version)
    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    with open(args.out, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    os.chmod(args.out, 0o755)
    print(f"{args.out}: {version}, {len(text.encode()) // 1024} KB")


if __name__ == "__main__":
    main()
