"""
Where this program runs from: the repository, or one file, solo.py, that
tools/onefile.py made of it (`packed` is that file's own module). What needs
the firmware's sources asks here.
"""

import os

try:
    import packed   # VERSION; LANGUAGES: (code, name, texts translated, texts, the pack)
except ImportError:
    packed = None

REPO = None if packed else os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
NO_SOURCES = """A simulated device is made from the firmware's sources, which this one file doesn't have. With them:

  git clone https://github.com/MarekZegare4/MeshCore-Solo
  cd MeshCore-Solo
  uv run tools/solo"""


def out_dir(name):
    """The folder for files without a name given: tools/<name>, or for the one file the current folder."""
    return os.path.join(REPO, "tools", name) if REPO else os.getcwd()
