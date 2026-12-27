"""
A Solo device to plug the host tools into, without one: the whole firmware as
a program (pio run -e sim_device), its USB port a pseudo-terminal the tools
open like any other port. It restarts as a board does (the port stays), keeps
its files between starts, and frames can be lost on the way.

    python3 test/tools/sim_device.py [folder]     # one to play with; prints its port
"""

import os
import select
import subprocess
import sys
import tempfile
import threading
import time
import tty
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
PROGRAM = Path(os.environ.get("SIM_DEVICE") or ROOT / ".pio/build/sim_device/program")


class SimDevice:
    """lose(frame): called with each frame the device sends (its payload); True loses it on the way."""

    def __init__(self, folder=None, lose=None):
        self._tmp = None if folder else tempfile.TemporaryDirectory(prefix="solo-sim-")
        self.folder = Path(folder or self._tmp.name)
        self.folder.mkdir(parents=True, exist_ok=True)
        self.lose = lose
        self.restarts = 0
        self.crashed = None   # what it said as it went, when it wasn't a restart
        self._master, self._slave = os.openpty()   # the slave held open: the port outlives who opens it
        tty.setraw(self._slave)
        self.port = os.ttyname(self._slave)
        self._closing = False
        self._start()
        self._in = threading.Thread(target=self._to_device, daemon=True)
        self._in.start()
        self._out = threading.Thread(target=self._from_device, daemon=True)
        self._out.start()

    def _start(self):
        self._log = open(self.folder / "log.txt", "ab")
        self._proc = subprocess.Popen([PROGRAM], cwd=self.folder, stdin=subprocess.PIPE,
                                      stdout=subprocess.PIPE, stderr=self._log)

    def _to_device(self):
        while not self._closing:
            try:
                if not select.select([self._master], [], [], 0.1)[0]:
                    continue
                data = os.read(self._master, 4096)
            except OSError:
                return
            try:
                os.write(self._proc.stdin.fileno(), data)
            except (OSError, ValueError):
                pass   # restarting: lost, as on a port that is gone

    def _from_device(self):
        while True:
            data = os.read(self._proc.stdout.fileno(), 65536)
            if data:
                self._put(data)
                continue
            code = self._proc.wait()
            self._log.close()
            if self._closing:
                return
            if code != 0:   # a restart is exit(0) (SimMainBoard.h)
                self.crashed = (self.folder / "log.txt").read_text(errors="replace")[-6000:] or f"exit code {code}"
                return
            self.restarts += 1
            self._start()

    def _put(self, data):
        # Each write of the device's is whole frames or plain text.
        if self.lose and data[:1] == b">":
            kept, at = b"", 0
            while at < len(data) and data[at:at + 1] == b">":
                head = data[at:at + 3]
                while len(head) < 3 or len(data) < at + 3 + (head[1] | head[2] << 8):   # cut by the pipe's end
                    data += os.read(self._proc.stdout.fileno(), 65536)
                    head = data[at:at + 3]
                end = at + 3 + (head[1] | head[2] << 8)
                if not self.lose(data[at + 3:end]):
                    kept += data[at:end]
                at = end
            data = kept + data[at:]
        at = 0
        while at < len(data):
            at += os.write(self._master, data[at:])

    def close(self):
        if self._closing:
            return
        self._closing = True
        self._proc.kill()
        self._out.join(5)
        self._in.join(5)   # a port being read can't be closed: it would wait for good
        os.close(self._master)   # before the slave, which waits for what it still holds to be read
        os.close(self._slave)
        if self._tmp:
            self._tmp.cleanup()

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()


if __name__ == "__main__":
    with SimDevice(sys.argv[1] if len(sys.argv) > 1 else None) as d:
        print(f"{d.port}   (Ctrl-C to end)", flush=True)
        try:
            while not d.crashed:
                time.sleep(0.5)
            sys.exit(d.crashed)
        except KeyboardInterrupt:
            pass
