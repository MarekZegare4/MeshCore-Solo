"""
Companion-protocol frames over USB serial, the device's console on them and its
screen: what the host tools here share. The same frames the phone app and the Solo site's USB
tools send: '<' len_lo len_hi payload to the device, '>' len_lo len_hi payload
back. Anything else on the line (log output, a GPX export) is skipped.
"""

import os
import struct
import sys
import time

import serial
import serial.tools.list_ports

try:
    import termios
    # The port going away: a restart (and, as it drops, pyserial's tcflush raises
    # termios.error, which is no OSError).
    PORT_GONE = (serial.SerialException, OSError, termios.error)
except ImportError:   # Windows
    PORT_GONE = (serial.SerialException, OSError)

FRAME_OUT = 0x3C   # '<'
FRAME_IN = 0x3E    # '>'
RESP_OK = 0
RESP_ERR = 1
RESP_DISABLED = 15   # a request this build leaves out (the key export without ENABLE_PRIVATE_KEY_EXPORT)

ERRORS = {
    1: "not supported by this firmware",
    2: "not found",
    3: "full",
    4: "bad state",
    5: "file error on the device",
    6: "bad argument",
}


class DeviceError(Exception):
    """code: the device's error code (ERRORS), "disabled", or None when nothing came back."""
    def __init__(self, msg, code=None):
        super().__init__(msg)
        self.code = code


def cut_utf8(s, n):
    """`s` as at most n bytes, cut on a whole character."""
    b = s.encode()
    if len(b) <= n:
        return b
    while n > 0 and (b[n] & 0xC0) == 0x80:
        n -= 1
    return b[:n]


CMD_DEVICE_QUERY = 22
RESP_DEVICE_INFO = 13
CMD_RUN_CLI = 66
RESP_CLI_REPLY = 29
CLI_MIN_VER = 14   # the protocol version the console came with (Solo 2.0)
CLI_MAX = 160   # the longest console command the firmware takes, in bytes


def cli_frame(cmd):
    """A console command's request. One too long is refused here: cut short, it would do something else."""
    if any(ch in ("\x00", "\r", "\n") or 0xD800 <= ord(ch) <= 0xDFFF for ch in cmd):
        raise DeviceError("invalid character in console command", "cli")
    b = cmd.encode()
    if len(b) > CLI_MAX:
        raise DeviceError(f"too long for the console: {len(b)} bytes, {CLI_MAX} at most", "cli")
    return bytes([CMD_RUN_CLI]) + b


def find_ports():
    """The ports a Solo device may be on, [(port, what it calls itself)]: first those that look like
    one (Seeed / Espressif / M5 USB), then any ACM/usbmodem. SOLO_PORTS names them instead (the
    tests: what is plugged in is none of theirs), "" for none."""
    if (named := os.environ.get("SOLO_PORTS")) is not None:
        return [(p, "") for p in named.split(",") if p]
    likely, others = [], []
    for p in serial.tools.list_ports.comports():
        desc = f"{p.description} {p.manufacturer or ''}".lower()
        row = (p.device, p.product or p.description or "")
        if any(k in desc for k in ("wio", "seeed", "espressif", "m5stack", "heltec", "tracker")):
            likely.append(row)
        elif "ACM" in p.device or "usbmodem" in p.device or p.device.startswith("COM"):
            others.append(row)
    return likely + others


def find_port():
    return next((port for port, _ in find_ports()), None)


class Companion:
    def __init__(self, port=None, baud=115200, timeout=4.0):
        port = port or find_port()
        if not port:
            sys.exit("No device found. Plug it in, or name the port with --port.")
        self.port = port
        self.baud = baud
        self.timeout = timeout
        self._open()

    def _open(self):
        port = self.port
        # An Espressif chip's own USB-Serial-JTAG (303A:1001: the C3/C6, an S3
        # without TinyUSB) takes RTS without DTR as "reset the chip": the
        # device would restart on every connect and miss the question. Both
        # lines stay low there, set before the port opens; elsewhere DTR (and
        # RTS) up as before (TinyUSB's CDC wants DTR to send).
        # The L2's TinyUSB port reports the same 303A:1001 under its own name
        # and sends nothing with DTR low: the chip's own port is told by its
        # product string.
        jtag = any(p.device == port and p.vid == 0x303A and p.pid == 0x1001
                   and "JTAG" in (p.product or p.description or "")
                   for p in serial.tools.list_ports.comports())
        # write_timeout: a device that takes nothing in (asleep, hung, another
        # firmware) fails the write instead of holding it -- tcdrain() waited
        # on such a port for good, and so did whatever probed all the ports.
        self.ser = serial.Serial(None, self.baud, timeout=0.2, write_timeout=2.0)
        self.ser.port = port
        self.ser.dtr = not jtag
        self.ser.rts = not jtag
        self.ser.open()
        # ... though opening it still restarts the chip on macOS (the lines
        # blip before pyserial sets them): give the firmware its start.
        time.sleep(3.0 if jtag else 0.2)
        self.ser.reset_input_buffer()
        self._rx = bytearray()

    def reopen(self):
        """The same port again, after it went."""
        self.close()
        self._open()

    def close(self):
        try:
            self.ser.reset_output_buffer()   # what it never took: not waited for on closing
        except PORT_GONE:
            pass
        self.ser.close()

    def __enter__(self):
        return self

    def __exit__(self, *a):
        if self is not (_held and _held[0]):
            self.close()

    def send(self, payload: bytes):
        self.ser.write(bytes([FRAME_OUT]) + struct.pack("<H", len(payload)) + payload)

    def read_frame(self, timeout=None):
        """The next frame's payload, or None on timeout."""
        end = time.time() + (timeout if timeout is not None else self.timeout)
        while time.time() < end:
            i = self._rx.find(bytes([FRAME_IN]))
            if i < 0:
                self._rx.clear()
            else:
                del self._rx[:i]
                if len(self._rx) >= 3:
                    n = self._rx[1] | (self._rx[2] << 8)
                    if n == 1032 and self._rx[3:4] in (b"", b"\x7a"):   # a receiver's samples (radio.py), its program gone: passed over whole
                        if len(self._rx) >= 3 + n:
                            del self._rx[:3 + n]
                        else:
                            self._rx.extend(self.ser.read(max(1, self.ser.in_waiting)))
                        continue
                    if n == 0 or n > 300:
                        del self._rx[:1]
                        continue
                    if len(self._rx) >= 3 + n:
                        f = bytes(self._rx[3:3 + n])
                        del self._rx[:3 + n]
                        return f
            chunk = self.ser.read(max(1, self.ser.in_waiting))   # what's there, not a full timeout for 256
            if chunk:
                self._rx.extend(chunk)
        return None

    def ask(self, payload: bytes, code: int, timeout=None) -> bytes:
        """Send a request, wait for the frame starting with `code`; an error frame raises."""
        self.send(payload)
        end = time.time() + (timeout if timeout is not None else self.timeout)
        while time.time() < end:
            f = self.read_frame(end - time.time())
            if f is None:
                break
            if f[0] == code:
                return f
            if f[0] == RESP_ERR and len(f) <= 2:
                err = f[1] if len(f) > 1 else 0
                raise DeviceError(ERRORS.get(err, f"error {err}"), err)
            if f[0] == RESP_DISABLED and len(f) == 1:
                raise DeviceError("left out of this firmware", "disabled")
            # anything else (a push) is not ours: keep waiting
        raise DeviceError("no answer from the device")


def device_info(dev):
    """{"proto", "board", "firmware"} of a companion that answers."""
    f = dev.ask(bytes([CMD_DEVICE_QUERY, CLI_MIN_VER]), RESP_DEVICE_INFO)
    s = lambda a, n: f[a:a + n].split(b"\0")[0].decode(errors="replace")
    return {"proto": f[1], "board": s(20, 40), "firmware": s(60, 20)}


class Cli:
    """The device's console."""

    def __init__(self, dev):
        self.dev = dev

    def dev_bytes(self, cmd):
        """The reply as it came: a long text is cut by its bytes."""
        return self.dev.ask(cli_frame(cmd), RESP_CLI_REPLY)[1:]

    def run(self, cmd):
        return self.dev_bytes(cmd).decode(errors="replace")

    def get(self, cmd):
        """A question's answer, without its "> "."""
        r = self.run(cmd)
        if not r.startswith("> "):
            raise DeviceError(r or "no reply", "cli")   # the device's refusal (an answer came)
        return r[2:]

    def put(self, cmd):
        """A setting: anything but an OK or an answer raises."""
        r = self.run(cmd)
        if not r.startswith(("OK", "> ")):
            raise DeviceError(r or "no reply", "cli")
        return r


# ── The clock ─────────────────────────────────────────────────────────────────
CMD_GET_TIME, CMD_SET_TIME, RESP_TIME = 5, 6, 9
ERR_ILLEGAL_ARG = 6


def clock_off(dev):
    """How far the device's clock is ahead of this computer's, in seconds; None: it has no time yet."""
    ts = struct.unpack_from("<I", dev.ask(bytes([CMD_GET_TIME]), RESP_TIME), 1)[0]
    return None if ts < 1_700_000_000 else ts - time.time()


def clock_set(dev):
    try:
        dev.ask(bytes([CMD_SET_TIME]) + struct.pack("<I", round(time.time())), RESP_OK)
    except DeviceError as e:
        if e.code == ERR_ILLEGAL_ARG:   # MyMesh::APP_CLOCK_BACK_MAX
            raise DeviceError("the device takes a time at most an hour earlier than its own: set it back on the device "
                              "(Settings › Display › Clock)", e.code) from None
        raise


def zone_here():
    """This computer's time zone in hours, without summer time: as the device keeps its own."""
    return -time.timezone / 3600


def zone_name(h):
    m = round(abs(h) * 60)
    return f"UTC{'-' if h < 0 else '+'}{m // 60}" + (f":{m % 60:02d}" if m % 60 else "")


def clock_lines(dev, cli):
    """What the clock says, for a person; the device's time zone in hours."""
    off = clock_off(dev)
    zone = float(cli.get("get tz.offset"))
    if off is None:
        return ["The device has no time yet."], zone
    s = abs(off)
    far = f"{s:.0f} s" if s < 90 else f"{s / 60:.0f} min" if s < 5400 else f"{s / 3600:.0f} h" if s < 172800 else f"{s / 86400:.0f} days"
    return [time.strftime("%Y-%m-%d %H:%M:%S", time.localtime(time.time() + off)) + " in this computer's time: "
            + ("on time." if s < 2 else f"{far} {'behind' if off < 0 else 'ahead of'} this computer.")], zone


def cmd_clock(args):
    dev, _ = connect(args.port)
    with dev:
        cli = Cli(dev)
        try:
            if args.set:
                clock_set(dev)
            if args.zone:
                cli.put(f"set tz.offset {zone_here():g}")
            said, zone = clock_lines(dev, cli)
        except DeviceError as e:
            sys.exit(f"error: {e}")
    print("\n".join(said))
    print(f"Time zone: {zone_name(zone)}" + ("" if zone == zone_here() else f"; this computer's is {zone_name(zone_here())} (--zone sets it)"))


# ── The GPS trail (Solo 2.6; firmware: MyMeshTrail.h) ────────────────────────
CMD_TRAIL = 0x7B
T_INFO, T_GET, T_READ, T_BEGIN, T_DATA, T_END, T_ABORT = range(7)
TRAIL_POINT = "<iiIhB"   # lat 1e-6, lon 1e-6, UTC, altitude (TRAIL_NO_ALT: none), flags (1: a new segment)
TRAIL_NO_ALT = -32768
ERR_UNSUPPORTED, ERR_NOT_FOUND = 1, 2


def trail_info(dev):
    """{"slots", "max_points", "per_frame"}; None from a firmware that can't read trails out."""
    try:
        f = dev.ask(bytes([CMD_TRAIL, T_INFO]), CMD_TRAIL)
    except DeviceError as e:
        if e.code is None:
            raise
        return None
    return {"slots": f[3], "max_points": struct.unpack_from("<I", f, 4)[0], "per_frame": f[8]}


def trail_head(dev, tid):
    """Trail 0 (being recorded) or 1.. (saved, the newest first); None: there is none."""
    try:
        f = dev.ask(bytes([CMD_TRAIL, T_GET, tid]), CMD_TRAIL)
    except DeviceError as e:
        if e.code != ERR_NOT_FOUND:
            raise
        return None
    first, count, secs, t0, t1, meters = struct.unpack_from("<6I", f, 5)
    return {"id": tid, "gen": f[3], "recording": bool(f[4] & 1), "first": first, "count": count,
            "secs": secs, "from": t0, "to": t1, "meters": meters}


def trail_read(dev, tid, progress=None):
    """Its points as [lat, lon, utc, alt, flags], as they are on the device, and its head; None: no such trail."""
    while True:
        h = trail_head(dev, tid)
        if h is None:
            return None, None
        pts, at = [], h["first"]
        while True:
            try:
                f = dev.ask(bytes([CMD_TRAIL, T_READ, tid]) + struct.pack("<I", at), CMD_TRAIL)
            except DeviceError as e:
                if e.code != ERR_NOT_FOUND:
                    raise
                break   # gone since: from the start
            if f[3] != h["gen"]:
                break   # another trail there by now
            at, n = struct.unpack_from("<IB", f, 4)
            n = min(n, (len(f) - 9) // 15)   # what came whole (route.dev_read)
            if not n:
                return pts, h
            pts += [list(struct.unpack_from(TRAIL_POINT, f, 9 + 15 * k)) for k in range(n)]
            at += n
            if progress:
                progress(len(pts), h["count"])


def trail_put(dev, secs, points):
    """A trail into an empty place for a saved one. Raises DeviceError (code 3: none empty, or no room)."""
    dev.ask(bytes([CMD_TRAIL, T_BEGIN]) + struct.pack("<II", len(points), secs), CMD_TRAIL)
    try:
        for i in range(0, len(points), 11):
            chunk = points[i:i + 11]
            dev.ask(bytes([CMD_TRAIL, T_DATA]) + struct.pack("<IB", i, len(chunk))
                    + b"".join(struct.pack(TRAIL_POINT, *p) for p in chunk), 0)
        dev.ask(bytes([CMD_TRAIL, T_END]), CMD_TRAIL)
    except DeviceError:
        try:
            dev.ask(bytes([CMD_TRAIL, T_ABORT]), 0)
        except DeviceError:
            pass
        raise


_held = None   # (device, device_info()): what connect() gives while the menus keep it open


def hold(dev=None, info=None):
    """Keep this connection for every connect() and `with` from now on; without one, let go of it."""
    global _held
    old, _held = _held, None
    if old and old[0] is not dev:
        old[0].close()
    if dev:
        _held = (dev, info)


def connect(port=None, console=True):
    """(device, device_info()) of a Solo; exits with the reason when there's none. console: only
    one that has a console (2.0)."""
    if _held:
        return _held
    # An ESP32-C3/C6's own USB port restarts the chip as it opens, and on macOS
    # the port can go and come back meanwhile: it's waited for, once.
    over_air = bool(port) and (port == "ble" or port.startswith("ble:"))
    for tries in range(2):
        try:
            if over_air:
                import ble
                dev = ble.Ble(port)
            else:
                dev = Companion(port)
            break
        except PORT_GONE as e:
            if over_air:
                sys.exit(f"Couldn't connect over Bluetooth: {e}\nThe phone app has to be disconnected; if the device was reset, "
                         "remove it from the computer's Bluetooth settings first.")
            if tries or not port:
                sys.exit(f"Can't open the device's port: {e}")
            end = time.time() + 10
            while time.time() < end and not os.path.exists(port):
                time.sleep(0.3)
            time.sleep(1)
    try:
        info = device_info(dev)
    except DeviceError as e:
        dev.close()
        sys.exit(f"The device didn't answer ({e}). Is the phone app connected over Bluetooth?")
    if console and info["proto"] < CLI_MIN_VER:
        dev.close()
        sys.exit("This firmware has no console: it needs Solo 2.0 or newer.")
    return dev, info


# ── The screen (MyMeshScreenshot.h) ───────────────────────────────────────────
CMD_GET_SCREENSHOT = RESP_SCREENSHOT = 0x7E
SHOT_HEADER = 11   # code, type, rotation, then u16: width, height, chunk, chunks


def un_rle(d):
    """MyMeshScreenshot.h's RLE: a byte c, then c + 1 pixels (c < 128) or one pixel c - 127 times."""
    o, i = bytearray(), 0
    while i < len(d):
        c = d[i]
        i += 1
        if c >= 128:
            o += d[i:i + 2] * (c - 127)
            i += 2
        else:
            o += d[i:i + 2 * (c + 1)]
            i += 2 * (c + 1)
    return bytes(o)


def un_delta(d, last):
    """ShotDelta.h: what changed since the frame `last` (RGB565 bytes); the new one."""
    o, i, out = 0, 0, bytearray(last)
    while i < len(d):
        c = d[i]
        i += 1
        if c < 0x80:
            n = 2 * (c + 1)
            out[o:o + n] = d[i:i + n]
            i += n
        elif c < 0xC0:
            n = 2 * (c - 0x7E)
            out[o:o + n] = d[i:i + 2] * (c - 0x7E)
            i += 2
        elif c < 0xFF:
            n = 2 * (c - 0xBF)
        else:
            n = 2 * struct.unpack_from("<H", d, i)[0]
            i += 2
        o += n
    return bytes(out)


def read_screen(dev, rle=False, cmd=CMD_GET_SCREENSHOT, code=RESP_SCREENSHOT, timeout=8.0, live=False, last=None):
    """(type, rotation, w, h, bytes) of the screen (screenshot.py makes the picture
    of it), or None without screenshots. rle: asked for RLE (2.4), which a colour
    screen answers as type 3 -- returned decoded, as type 2. live (2.6): asked as
    the configurator's live view does, `last` the answer before: when the screen
    is still the same, that again."""
    dev.send(bytes([cmd, 5 | (2 if last else 0)] if live else [cmd, 1] if rle else [cmd]))
    parts, total, w = {}, None, None
    end = time.time() + timeout
    while time.time() < end:
        f = dev.read_frame(end - time.time())
        if f is None:
            break
        if f[0] == RESP_ERR and len(f) <= 2:
            return None   # no screenshots here
        if f[0] != code or len(f) < SHOT_HEADER:
            continue
        if f[1] == 0xFF and last:
            return last
        fw, fh, idx, n = struct.unpack_from("<HHHH", f, 3)
        if idx == 0:
            parts, total, w, h, kind, rot = {}, None, fw, fh, f[1], f[2]
        if w is None:
            continue
        parts[idx] = f[SHOT_HEADER:]
        if n != 0xFFFF:
            total = n   # RLE: only the last chunk says how many
        if total is not None and len(parts) >= total:
            buf = b"".join(parts[i] for i in sorted(parts))
            if kind == 3:
                buf, kind = un_rle(buf), 2
            elif kind == 5:
                buf, kind = un_delta(buf, last[4]), 2
            return kind, rot, w, h, buf
    return None
