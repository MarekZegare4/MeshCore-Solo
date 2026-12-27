"""
A melody played on the computer, as the device's buzzer would: written as a
WAV and given to the system's own player (afplay, winsound, paplay or aplay).
"""

import contextlib
import io
import os
import shutil
import subprocess
import sys
import tempfile
import wave

RATE = 22050
SEMITONES = (0, 0, 2, 4, 5, 7, 9, 11)   # by config's pitch, 1..7 = c d e f g a b


def frequency(n):
    return 440 * 2 ** ((12 * (n["o"] + 1) + SEMITONES[n["p"]] - 69) / 12)


def seconds(bpm, notes):
    return sum(60 / bpm / (1 << n["d"]) for n in notes)


def wav(bpm, notes):
    """The notes (config.unpack's) as a WAV: a square wave, a short gap after each."""
    pcm = bytearray()
    for n in notes:
        long = round(RATE * 60 / bpm / (1 << n["d"]))
        on = max(1, long - RATE // 80) if n["p"] else 0
        half = RATE / (2 * frequency(n)) if n["p"] else 1
        pcm += bytes(128 + (24 if int(i / half) % 2 else -24) for i in range(on)) + b"\x80" * (long - on)
    out = io.BytesIO()
    with wave.open(out, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(1)
        w.setframerate(RATE)
        w.writeframes(bytes(pcm))
    return out.getvalue()


class Player:
    def __init__(self):
        self.proc = self.path = None

    def play(self, bpm, notes):
        """Starts it (what played before stops); False: no way to play here."""
        self.stop()
        fd, self.path = tempfile.mkstemp(suffix=".wav")
        with os.fdopen(fd, "wb") as f:
            f.write(wav(bpm, notes))
        if os.name == "nt":
            import winsound
            winsound.PlaySound(self.path, winsound.SND_FILENAME | winsound.SND_ASYNC)
            return True
        for cmd in (["afplay"], ["paplay"], ["pw-play"], ["aplay", "-q"]):
            if shutil.which(cmd[0]) and (cmd[0] != "afplay" or sys.platform == "darwin"):
                self.proc = subprocess.Popen([*cmd, self.path], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                return True
        self.stop()
        return False

    def stop(self):
        if os.name == "nt" and self.path:
            import winsound
            winsound.PlaySound(None, 0)
        if self.proc:
            self.proc.terminate()
            self.proc.wait()
            self.proc = None
        if self.path:
            with contextlib.suppress(OSError):
                os.unlink(self.path)
            self.path = None
