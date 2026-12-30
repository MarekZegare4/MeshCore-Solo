"""
The device's second receiver on this computer: the MeshPager X2's LR2021 as an
SDR over USB (firmware: "iq", UsbRxScreen.h). A radio in the browser
(radiopage.py), an rtl_tcp server for SDR++, GQRX, SDR# and the like, and I/Q
recordings. Receive only, 85 to 960 MHz, 250 kHz at a time; the mesh waits
meanwhile.

Everything is on this computer alone: both servers listen on 127.0.0.1.
"""

import collections
import http.server
import json
import os
import queue
import re
import secrets
import socket
import struct
import sys
import threading
import time
import wave
import webbrowser

import radiopage
from companion import FRAME_IN, PORT_GONE, RESP_CLI_REPLY, DeviceError, cli_frame, connect

RATE = 250_000
PAIRS = 512
MIN_HZ, MAX_HZ = 85_000_000, 960_000_000
GAINS = 13   # 0: by itself
RTL_PORT = 1234
START_HZ = 100_000_000

# A block of samples (IqPack.h): '>' len(2) | code | gap + shift | number(2) | Hz(4) | I, Q, I, Q... in 8 bits
HEAD = struct.Struct("<BHBBHI")
SIZE = HEAD.size + 2 * PAIRS
MARK = bytes([FRAME_IN]) + struct.pack("<H", SIZE - 3) + b"\x7a"
GAP = 0x80

Block = collections.namedtuple("Block", "shift gap number hz data")


class Splitter:
    """What comes over the port, taken apart: blocks and the companion's own frames. After bytes went
    missing it finds the next frame by itself."""

    def __init__(self):
        self.buf = bytearray()
        self.bad = 0   # places where something was missing

    def feed(self, data):
        """[Block or a frame's payload]"""
        b, out, at = self.buf, [], 0
        b += data
        while True:
            if at < len(b) and b[at] != FRAME_IN:
                at = b.find(FRAME_IN, at)
                if at < 0:
                    at = len(b)
            if len(b) - at < 4:
                break
            n = b[at + 1] | b[at + 2] << 8
            samples = b[at:at + 4] == MARK
            if not samples and not 0 < n <= 300:
                at += 1
                continue
            end = at + 3 + n
            if len(b) < end:
                break
            if samples and (nxt := b.find(MARK, at + 1, end + 3)) >= 0 and nxt != end:   # cut on the way: the next one begins inside it
                self.bad += 1
                at = nxt
                continue
            if samples:
                _, _, _, how, number, hz = HEAD.unpack_from(b, at)
                out.append(Block(how & 15, bool(how & GAP), number, hz, bytes(b[at + HEAD.size:end])))
            else:
                out.append(bytes(b[at + 3:end]))
            at = end
        del b[:at]
        return out


class Tap:
    """A reader's own queue of the blocks. One that doesn't keep up loses the oldest."""

    def __init__(self, radio, seconds=2):
        self.radio = radio
        self.q = queue.Queue(int(seconds * RATE / PAIRS))
        self.lost = 0

    def put(self, block):
        while True:
            try:
                return self.q.put_nowait(block)
            except queue.Full:
                try:
                    self.q.get_nowait()
                    self.lost += 1
                except queue.Empty:
                    pass

    def get(self, timeout=0.5):
        """The blocks waiting, [] when none came."""
        try:
            out = [self.q.get(timeout=timeout)]
        except queue.Empty:
            return []
        while len(out) < 32:
            try:
                out.append(self.q.get_nowait())
            except queue.Empty:
                break
        return out

    def __enter__(self):
        with self.radio.lock:
            self.radio.taps.append(self)
        return self

    def __exit__(self, *exc):
        with self.radio.lock:
            self.radio.taps.remove(self)


class Radio:
    """The device's receiver: tuned from here, its blocks given to every Tap."""

    ASK_S = 2.0   # the device stops by itself 10 s after the last word (usbrx::ALIVE_MS)

    def __init__(self, dev, hz=START_HZ, gain=0):
        self.dev = dev
        if not hasattr(dev, "ser"):
            raise DeviceError("The samples need the USB cable: Bluetooth is too slow for them.")
        self.lock = threading.Lock()
        self.taps = []
        self.hz, self.gain = hz, gain
        self.on = True            # wanted
        self.error = ""           # why there's nothing
        self.gone = None          # the port went
        self.blocks = self.gaps = 0
        self.at = time.time()     # the last block came
        self._last = None
        self._new = threading.Event()
        self._end = threading.Event()     # no more asking
        self._quiet = threading.Event()   # no more reading
        self._replies = queue.Queue()
        self._threads = []

    # ── What the device is told ───────────────────────────────────────────────
    def start(self):
        if hasattr(self.dev.ser, "set_buffer_size"):   # Windows: 4 KB by itself
            self.dev.ser.set_buffer_size(rx_size=1 << 20)
        self._run(self._read)
        try:
            self._tune()
        except BaseException:
            self.stop()
            raise
        self._run(self._keep)
        return self

    def _run(self, fn):
        t = threading.Thread(target=fn, daemon=True)
        t.start()
        self._threads.append(t)

    def tune(self, hz=None, gain=None):
        """At once for the caller; of several in a row the device gets the last."""
        with self.lock:
            if hz is not None:
                self.hz = max(MIN_HZ, min(MAX_HZ, int(hz)))
            if gain is not None:
                self.gain = max(0, min(GAINS, int(gain)))
            self.on = True
        self._new.set()

    def _ask(self, cmd, timeout=4.0):
        while not self._replies.empty():
            self._replies.get_nowait()
        self.dev.send(cli_frame(cmd))
        try:
            return self._replies.get(timeout=timeout)
        except queue.Empty:
            raise DeviceError("no answer from the device") from None

    def _tune(self):
        r = self._ask(f"iq on {self.hz} {self.gain}")
        if r.startswith("Unknown command"):
            raise DeviceError("This device has no second receiver: only the MeshPager X2 has one (Solo 2.7).", "none")
        if not r.startswith("> "):
            raise DeviceError(r.removeprefix("Error: "), "cli")
        self.error = ""

    def _keep(self):
        while not self._end.is_set():
            new = self._new.wait(self.ASK_S)
            if self._end.is_set():
                return
            self._new.clear()
            try:
                if new and self.on:
                    self._tune()
                    continue
                r = self._ask("iq")
                f = r[2:].split(",")
                if self.on and not self._new.is_set() and f[0] == "0":
                    self.on = False
                    self.error = "The device stopped it: it's on another screen, or the mesh needs its radio."
                elif self.on and f[0] == "1" and time.time() - self.at > 4:
                    self.error = "The device doesn't hear anything: its receiver didn't start."
            except DeviceError as e:
                self.error = str(e)
                if e.code == "cli":
                    self.on = False
            except PORT_GONE as e:
                self._went(e)

    def _went(self, e):
        if not self._end.is_set():
            self.gone = e
            self.on = False
            self.error = "The device is gone. Plug it in and start the radio again."
            self._end.set()

    def _read(self):
        parts, ser = Splitter(), self.dev.ser
        while not self._quiet.is_set():
            try:
                data = ser.read(max(1, ser.in_waiting))
            except PORT_GONE as e:
                return self._went(e)
            for f in parts.feed(data) if data else ():
                if isinstance(f, bytes):
                    if f[0] == RESP_CLI_REPLY:
                        self._replies.put(f[1:].decode(errors="replace"))
                    continue
                self.at = time.time()
                self.blocks += 1
                if f.gap or (self._last is not None and f.number != (self._last + 1) & 0xFFFF):
                    self.gaps += 1
                    f = f._replace(gap=True)
                self._last = f.number
                with self.lock:
                    for t in self.taps:
                        t.put(f)

    def stop(self):
        """No more samples; the port is as it was, for other commands."""
        self._end.set()
        self._new.set()
        for t in self._threads[1:]:
            t.join(6)
        if self.gone is None:
            try:
                self._ask("iq off")
            except (DeviceError, *PORT_GONE):
                pass
        self._quiet.set()
        self._threads[0].join(3)
        if self.gone is None:
            time.sleep(0.05)   # what was still on its way
            try:
                self.dev.ser.reset_input_buffer()
            except PORT_GONE:
                pass

    def __enter__(self):
        return self.start()

    def __exit__(self, *exc):
        self.stop()


# ── A recording ───────────────────────────────────────────────────────────────
WIDE = [[struct.pack("<h", max(-32768, min(32767, (b - 256 if b > 127 else b) << s))) for b in range(256)] for s in range(9)]


def free_name(hz):
    """As SDR programs name theirs: they read the frequency out of it."""
    return f"solo_{time.strftime('%Y%m%d_%H%M%S')}_{hz}Hz_IQ.wav"


class Recording:
    """The samples to a WAV as they come: I left, Q right, 16 bits. It ends when tuned elsewhere (a file is of
    one frequency) or full (a WAV holds 4 GB: 71 minutes)."""

    FULL = (1 << 32) - (1 << 20)

    def __init__(self, radio, path=None):
        self.radio, self.hz = radio, radio.hz
        self.path = os.path.abspath(path or free_name(self.hz))
        self.seconds = 0.0
        self.gaps = 0
        self.why = ""   # it ended by itself
        self.file = open(self.path, "wb")
        self.wav = wave.open(self.file, "wb")
        self.wav.setparams((2, 2, RATE, 0, "NONE", ""))
        self._end = threading.Event()
        self._t = threading.Thread(target=self._write, daemon=True)
        self._t.start()

    @property
    def going(self):
        return self._t.is_alive()

    def _write(self):
        n = 0
        try:
            with Tap(self.radio, 8) as tap:
                while not self._end.is_set():
                    got = tap.get(0.3)
                    if self.radio.hz != self.hz:
                        self.why = "tuned elsewhere"
                        return
                    got = [b for b in got if b.hz == self.hz]
                    self.gaps += sum(b.gap for b in got) + tap.lost
                    tap.lost = 0
                    self.wav.writeframesraw(b"".join(b"".join(map(WIDE[min(b.shift, 8)].__getitem__, b.data)) for b in got))
                    n += len(got) * PAIRS
                    self.seconds = n / RATE
                    if n * 4 > self.FULL:
                        self.why = "the file is full"
                        return
        except OSError as e:
            self.why = str(e)
        finally:
            try:
                with self.file:
                    self.wav.close()   # writes how long it is
            except OSError as e:
                self.why = self.why or str(e)

    def stop(self):
        self._end.set()
        self._t.join(5)
        return self


# ── rtl_tcp, for the SDR programs ─────────────────────────────────────────────
class RtlTcp:
    """What rtl_tcp says, with this receiver behind it. One program at a time."""

    TUNER, STEPS = 5, 29   # an R820T, whose 29 steps of gain the programs know: spread over the 13 here
    TOP_TENTHS = 496

    def __init__(self, radio, port=RTL_PORT):
        self.radio = radio
        self.sock = socket.create_server(("127.0.0.1", port))
        self.port = self.sock.getsockname()[1]
        self.client = False
        self.asked_rate = None   # another than the one there is
        self._conn = None
        self._end = False
        threading.Thread(target=self._serve, daemon=True).start()

    def _serve(self):
        while not self._end:
            try:
                conn, _ = self.sock.accept()
            except OSError:
                return
            self._conn, self.client, self.asked_rate = conn, True, None
            try:
                conn.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                conn.sendall(b"RTL0" + struct.pack(">II", self.TUNER, self.STEPS))
                threading.Thread(target=self._commands, args=(conn,), daemon=True).start()
                self._samples(conn)
            except OSError:
                pass
            finally:
                self.client = False
                conn.close()

    def _commands(self, conn):
        buf = b""
        try:
            while data := conn.recv(256):
                buf += data
                while len(buf) >= 5:
                    self.command(*struct.unpack_from(">BI", buf))
                    buf = buf[5:]
        except OSError:
            pass
        try:
            conn.shutdown(socket.SHUT_RDWR)   # _samples ends too
        except OSError:
            pass

    def command(self, what, value):
        if what == 0x01:
            self.radio.tune(hz=value)
        elif what == 0x02:
            self.asked_rate = value if value != RATE else None
        elif what == 0x03 and not value:   # by itself
            self.radio.tune(gain=0)
        elif what == 0x04:   # in tenths of a dB
            self.radio.tune(gain=1 + round(min(value, self.TOP_TENTHS) / self.TOP_TENTHS * (GAINS - 1)))
        elif what == 0x0D:
            self.radio.tune(gain=1 + round(min(value, self.STEPS - 1) / (self.STEPS - 1) * (GAINS - 1)))

    def _samples(self, conn):
        scale = Scale()
        with Tap(self.radio) as tap:
            while not self._end:
                got = tap.get()
                if got:
                    conn.sendall(b"".join(map(scale.bytes, got)))
                elif conn.fileno() < 0:
                    return

    def close(self):
        self._end = True
        for s in (self.sock, self._conn):
            try:
                s and s.close()
            except OSError:
                pass


class Scale:
    """The blocks as rtl_tcp has them, unsigned bytes round 128. Each has its own shift; these need one for
    all: the largest lately. Up at once, down after some quiet seconds or tuned elsewhere."""

    HOLD = 5 * RATE // PAIRS
    TABLES = [bytes(max(0, min(255, 128 + ((b - 256 if b > 127 else b) + (1 << d >> 1) >> d))) for b in range(256)) for d in range(16)]

    def __init__(self):
        self.hz, self.shift, self.high, self.n = None, 0, 0, 0

    def bytes(self, b):
        if b.hz != self.hz:
            self.hz, self.shift, self.high, self.n = b.hz, b.shift, 0, 0
        self.high, self.n = max(self.high, b.shift), self.n + 1
        if b.shift > self.shift or self.n >= self.HOLD:
            self.shift, self.high, self.n = max(self.high, b.shift), b.shift, 0
        return b.data.translate(self.TABLES[self.shift - b.shift])


# ── The page ──────────────────────────────────────────────────────────────────
class Page:
    """The radio in the browser: http://127.0.0.1:<port>/<token>/. The token keeps other pages open in the same
    browser, and other people on this computer, away from it."""

    def __init__(self, radio, about="", rtl=None):
        self.radio, self.about, self.rtl = radio, about, rtl
        self.rec = None
        self.token = secrets.token_urlsafe(12)
        page = self

        class Handler(http.server.BaseHTTPRequestHandler):
            def log_message(self, *a):
                pass

            def do_GET(self):
                page.answer(self)

            do_POST = do_GET

        class Server(http.server.ThreadingHTTPServer):
            daemon_threads = True

            def handle_error(self, request, client_address):
                pass   # a tab closed in the middle

        self.server = Server(("127.0.0.1", 0), Handler)
        self.port = self.server.server_address[1]
        self.url = f"http://127.0.0.1:{self.port}/{self.token}/"
        threading.Thread(target=self.server.serve_forever, daemon=True).start()

    def answer(self, h):
        def give(code, kind="text/plain", body=b""):
            h.send_response(code)
            h.send_header("Content-Type", kind)
            h.send_header("Content-Length", str(len(body)))
            h.send_header("Cache-Control", "no-store")
            h.send_header("Referrer-Policy", "no-referrer")
            h.send_header("X-Content-Type-Options", "nosniff")
            h.end_headers()
            h.wfile.write(body)
        head = f"/{self.token}/"
        if h.headers.get("Host") != f"127.0.0.1:{self.port}" or not secrets.compare_digest(h.path[:len(head)].encode(), head.encode()):
            return give(404)
        what = h.path[len(head):]
        if h.command == "POST":
            try:
                ask = json.loads(h.rfile.read(min(int(h.headers.get("Content-Length") or 0), 4096)))
                self.do(what, ask)
            except (ValueError, KeyError, TypeError, AttributeError):
                return give(400)
            return give(200, "application/json", json.dumps(self.state()).encode())
        if what == "":
            return give(200, "text/html; charset=utf-8", radiopage.PAGE.encode())
        if what == "state":
            return give(200, "application/json", json.dumps(self.state()).encode())
        if what == "iq":
            h.send_response(200)
            h.send_header("Content-Type", "application/octet-stream")
            h.send_header("Cache-Control", "no-store")
            h.end_headers()
            with Tap(self.radio, 0.5) as tap:
                while not self.radio._end.is_set():
                    h.wfile.write(b"".join(struct.pack("<BBHI", b.shift, b.gap, b.number, b.hz) + b.data for b in tap.get()))
            return None
        return give(404)

    def do(self, what, ask):
        if what == "tune":
            self.radio.tune(ask.get("hz"), ask.get("gain"))
        elif what == "record":
            if self.rec and self.rec.going:
                self.rec.stop()
            elif ask["on"]:
                self.rec = Recording(self.radio)
        else:
            raise ValueError

    def state(self):
        r, rec = self.radio, self.rec
        return {"about": self.about, "hz": r.hz, "gain": r.gain, "on": r.on, "error": r.error, "gaps": r.gaps, "gone": r.gone is not None,
                "rtl": self.rtl and self.rtl.port, "client": bool(self.rtl and self.rtl.client), "rate": self.rtl and self.rtl.asked_rate,
                "rec": rec and {"file": rec.path, "s": round(rec.seconds, 1), "going": rec.going, "why": rec.why, "gaps": rec.gaps}}

    def close(self):
        if self.rec and self.rec.going:
            self.rec.stop()
        self.server.shutdown()
        self.server.server_close()


class Station:
    """All of it together, for the command and for the menus."""

    def __init__(self, dev, about="", hz=START_HZ, gain=0, port=RTL_PORT):
        self.rtl_error = ""
        self.rtl = self.page = None
        self.radio = Radio(dev, hz, gain).start()
        try:
            if port is not None:
                try:
                    self.rtl = RtlTcp(self.radio, port)
                except OSError:
                    self.rtl_error = f"Port {port} is another program's, so no SDR++ this time (--rtl-tcp takes another port)."
            self.page = Page(self.radio, about, self.rtl)
        except BaseException:
            self.close()
            raise

    def lines(self):
        r = self.radio
        out = [f"{r.hz / 1e6:.6f}".rstrip("0").ljust(7, "0") + " MHz, gain " + (str(r.gain) if r.gain else "by itself") + (f", gaps: {r.gaps}" if r.gaps else "")]
        if r.error:
            out.append(r.error)
        if self.rtl and self.rtl.client:
            out.append("An SDR program is connected." + ("" if not self.rtl.asked_rate else
                       f" It asks for {self.rtl.asked_rate / 1e6:g} MHz of samples: choose 250 kHz there, nothing else fits."))
        rec = self.page and self.page.rec
        if rec:
            out.append(f"{'Recording' if rec.going else 'Recorded'} {rec.seconds:.0f} s: {rec.path}" + (f" ({rec.why})" if rec.why else ""))
        return out

    def close(self):
        if self.page:
            self.page.close()
        if self.rtl:
            self.rtl.close()
        self.radio.stop()


# ── The command ───────────────────────────────────────────────────────────────
def mhz(s):
    """A frequency as typed, in Hz: 100.3, 100.3M, 446006.25k, 100300000."""
    m = re.fullmatch(r"\s*([\d.,]+)\s*(k|m|hz|khz|mhz)?\s*", s, re.I)
    try:
        v = float(m[1].replace(",", "."))
    except (TypeError, ValueError):
        raise ValueError(f"not a frequency: {s}") from None
    unit = (m[2] or "").lower()[:1]
    hz = round(v * (1000 if unit == "k" else 1 if unit == "h" or not unit and v >= MIN_HZ else 1_000_000))
    if not MIN_HZ <= hz <= MAX_HZ:
        raise ValueError(f"the receiver hears {MIN_HZ // 10 ** 6} to {MAX_HZ // 10 ** 6} MHz")
    return hz


def cmd_radio(args):
    try:
        hz = mhz(args.mhz) if args.mhz else START_HZ
    except ValueError as e:
        sys.exit(str(e))
    dev, info = connect(args.port)
    with dev:
        try:
            if args.record is not None:
                return record(dev, hz, args)
            station = Station(dev, info["board"], hz, args.gain, args.rtl_tcp or None)
        except DeviceError as e:
            sys.exit(str(e))
        try:
            print(f"The radio: {station.page.url}")
            if station.rtl:
                print(f"SDR++, GQRX, SDR#: source rtl_tcp, 127.0.0.1, port {station.rtl.port}, sample rate 250 kHz")
            elif station.rtl_error:
                print(station.rtl_error)
            print("The mesh waits until this ends: Ctrl-C", flush=True)
            if not args.no_browser:
                webbrowser.open(station.page.url)
            said = []
            while not station.radio.gone:
                time.sleep(0.5)
                now = station.lines()[1:]
                for s in now:
                    if re.sub(r" \d+ s:", "", s) not in said:
                        print(s, flush=True)
                said = [re.sub(r" \d+ s:", "", s) for s in now]
            sys.exit(station.radio.error)
        finally:
            station.close()


def record(dev, hz, args):
    with Radio(dev, hz, args.gain) as radio:
        try:
            rec = Recording(radio, args.record or None)
        except OSError as e:
            sys.exit(f"Can't write there: {e}")
        print(f"Recording {hz / 1e6:g} MHz to {rec.path}" + ("" if args.seconds else ": Ctrl-C to end"), flush=True)
        try:
            while rec.going and radio.on and not (args.seconds and rec.seconds >= args.seconds):
                time.sleep(0.05)
        except KeyboardInterrupt:
            pass
        rec.stop()
        print(f"{rec.seconds:.1f} s, " + (f"gaps: {rec.gaps}" if rec.gaps else "without a gap"))
        if rec.why or radio.error:
            sys.exit(rec.why or radio.error)
