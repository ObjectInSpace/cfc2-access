"""The game's English menu message table, read from the installed msg.arc.

Shared by the offline audits that need the corpus. Was part of the retired
log reader name_screens.py.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gmd import iter_gmds, parse_gmd  # noqa: E402

DEFAULT_GAME_DIR = (r"C:\Program Files (x86)\Steam\steamapps\common"
                    r"\CAPCOM FIGHTING COLLECTION 2")


def load_corpus():
    arc = os.path.join(DEFAULT_GAME_DIR, "nativeDX11x64", "arc", "pc",
                       "msg.arc")
    if not os.path.isfile(arc):
        sys.exit("msg.arc not found: %s" % arc)
    for name, raw in iter_gmds(arc):
        if name.endswith("menu_eng"):
            _, _, table = parse_gmd(raw)
            return table
    sys.exit("menu_eng not found")
