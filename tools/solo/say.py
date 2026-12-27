"""
What a long job says and asks while it runs: how far it is, a question, a
password. On the command line as text; the menus (app.py) put a Teller of
their own in `teller`, and the same jobs draw a bar and open a field there.
"""

import getpass
import sys


class Teller:
    WIDTH = 24

    def progress(self, text, n=0, of=0):
        """How far a job is: `text`, with a bar when it's known (n of `of`)."""
        if not sys.stderr.isatty():
            return   # a log or a pipe: only the outcome
        print(f"\r  {bar(n, of, self.WIDTH) + '  ' if of else ''}{text}...".ljust(60)[:78], end="", file=sys.stderr, flush=True)

    def done(self):
        if sys.stderr.isatty():
            print("\r".ljust(79), end="\r", file=sys.stderr)

    def can_ask(self):
        return sys.stdin.isatty()

    def secret(self, question):
        return getpass.getpass(f"{question}: ")

    def confirm(self, question):
        return input(f"{question} [y/N] ").strip().lower() in ("y", "yes")


def bar(n, of, width):
    """A bar of `width` characters, an eighth of one the finest step."""
    eighths = max(0, min(width * 8, round(width * 8 * n / of))) if of else 0
    full, part = divmod(eighths, 8)
    return ("█" * full + (" ▏▎▍▌▋▊▉"[part] if part else "")).ljust(width, "░")


teller = Teller()


def progress(text, n=0, of=0):
    teller.progress(text, n, of)


def done():
    teller.done()
