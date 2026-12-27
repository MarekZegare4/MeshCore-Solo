"""
A device over Bluetooth instead of the USB cable: the same frames through its
Nordic UART service, one a notification, no "<" and length before them. The
phone app has to be disconnected: a device talks to one at a time.

This one needs a library of its own, bleak (Python has no Bluetooth): `uv run`
brings it, else pip install bleak. Without it everything goes over USB.
"""

import asyncio
import queue
import sys
import threading
import time

from companion import Companion

SERVICE = "6e400001-b5a3-f393-e0a9-e50e24dcca9e"
RX, TX = "6e400002-b5a3-f393-e0a9-e50e24dcca9e", "6e400003-b5a3-f393-e0a9-e50e24dcca9e"
PREFIX = "ble:"
MISSING = ("Bluetooth needs one more package, bleak: run it with uv (uv run tools/solo), or pip install bleak.\n"
           "Over USB nothing more is needed.")
PAIRING_S = 90   # the system asks for the device's PIN meanwhile

_loop = None


def library():
    try:
        import bleak
        return bleak
    except ImportError:
        sys.exit(MISSING)


def wait(coro, timeout):
    """A coroutine's value, run on the Bluetooth thread. What goes wrong there comes as an OSError,
    like a port that is gone."""
    global _loop
    if not _loop:
        _loop = asyncio.new_event_loop()
        threading.Thread(target=_loop.run_forever, daemon=True).start()
    job = asyncio.run_coroutine_threadsafe(coro, _loop)
    try:
        return job.result(timeout)
    except KeyboardInterrupt:
        job.cancel()
        raise
    except Exception as e:
        job.cancel()
        raise OSError(str(e) or f"Bluetooth: no answer in {timeout:.0f} s") from e


_seen = {}   # address: what the scan gave, which a connection takes sooner than an address


def scan(seconds=5.0):
    """The Solo devices around, [(address, name, signal in dBm)], the nearest first."""
    bleak = library()

    async def go():
        return await bleak.BleakScanner.discover(seconds, return_adv=True)
    out = []
    for dev, adv in wait(go(), seconds + 15).values():
        if SERVICE in [u.lower() for u in adv.service_uuids]:
            _seen[dev.address] = dev
            out.append((dev.address, adv.local_name or dev.name or dev.address, adv.rssi))
    return sorted(out, key=lambda d: -d[2])


class Ble(Companion):
    """port: "ble:" and the address, or the name or its end ("ble:my-l1"); "ble:" alone takes the only one."""

    def __init__(self, port, timeout=8.0):
        self.port, self.timeout = port if port.startswith(PREFIX) else PREFIX, timeout
        self.client = None
        self._open()

    def _open(self):
        bleak = library()
        want = self.port[len(PREFIX):]
        if want not in _seen:
            got = scan()
            hits = [d for d in got if want in (d[0], "") or d[1].lower().endswith(want.lower())]
            if len(hits) != 1:
                sys.exit(("More than one device" if hits else "No such device") + " over Bluetooth"
                         + (": " + ", ".join(d[1] for d in (hits or got)) if got else ". Is Bluetooth on in it, and the phone app disconnected?"))
            want = hits[0][0]
        self.port = PREFIX + want   # that one again, should it drop
        self.frames = queue.Queue()
        frames = self.frames

        async def go():
            client = bleak.BleakClient(_seen[want], disconnected_callback=lambda _: frames.put(None))
            await client.connect()
            try:
                await client.start_notify(TX, lambda _, data: frames.put(bytes(data)))
            except BaseException:
                await client.disconnect()
                raise
            return client
        self.client = wait(go(), PAIRING_S)

    def reopen(self):
        self.close()
        self._open()

    def close(self):
        client, self.client = self.client, None
        if client:
            try:
                wait(client.disconnect(), 5)
            except OSError:
                pass

    def _gone(self):
        self.frames.put(None)   # said again to whoever asks next
        raise OSError("Bluetooth disconnected")

    def send(self, payload):
        if not self.client or not self.client.is_connected:
            self._gone()
        wait(self.client.write_gatt_char(RX, payload, response=True), PAIRING_S)

    def read_frame(self, timeout=None):
        end = time.time() + (self.timeout if timeout is None else timeout)
        while (left := end - time.time()) > 0:
            try:
                f = self.frames.get(timeout=left)
            except queue.Empty:
                return None
            if f is None:
                self._gone()
            if f:
                return f
        return None
