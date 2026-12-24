"""
Companion-protocol frames over USB serial, shared by the host tools here
(console.py, route.py). The same frames the phone app and the Solo site's USB
tools send: '<' len_lo len_hi payload to the device, '>' len_lo len_hi payload
back. Anything else on the line (log output, a GPX export) is skipped.
"""

import struct
import sys
import time

import serial
import serial.tools.list_ports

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


CMD_RUN_CLI = 66
CLI_MAX = 160   # the longest console command the firmware takes, in bytes


def cli_frame(cmd):
    """A console command's request. One too long is refused here: cut short, it would do something else."""
    b = cmd.encode()
    if len(b) > CLI_MAX:
        raise DeviceError(f"too long for the console: {len(b)} bytes, {CLI_MAX} at most", "cli")
    return bytes([CMD_RUN_CLI]) + b


def find_port():
    """The first port that looks like a Solo device (Seeed / Espressif / M5 USB), else any ACM/usbmodem."""
    ports = list(serial.tools.list_ports.comports())
    for p in ports:
        desc = f"{p.description} {p.manufacturer or ''}".lower()
        if any(k in desc for k in ("wio", "seeed", "espressif", "m5stack", "heltec", "tracker")):
            return p.device
    for p in ports:
        if "ACM" in p.device or "usbmodem" in p.device or p.device.startswith("COM"):
            return p.device
    return None


class Companion:
    def __init__(self, port=None, baud=115200, timeout=4.0):
        port = port or find_port()
        if not port:
            sys.exit("No device found. Plug it in, or name the port with --port.")
        self.port = port
        self.timeout = timeout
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
        self.ser = serial.Serial(None, baud, timeout=0.2, write_timeout=2.0)
        self.ser.port = port
        self.ser.dtr = not jtag
        self.ser.rts = not jtag
        self.ser.open()
        # ... though opening it still restarts the chip on macOS (the lines
        # blip before pyserial sets them): give the firmware its start.
        time.sleep(3.0 if jtag else 0.2)
        self.ser.reset_input_buffer()
        self._rx = bytearray()

    def close(self):
        try:
            self.ser.reset_output_buffer()   # what it never took: not waited for on closing
        except (serial.SerialException, OSError):
            pass
        self.ser.close()

    def __enter__(self):
        return self

    def __exit__(self, *a):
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
