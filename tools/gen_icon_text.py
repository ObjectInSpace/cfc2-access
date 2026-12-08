"""
Generate src/icon_text_table.h -- which game message names each icon token.

The mod speaks a button picture as a word ("<ICON C_LP>" -> "light punch").
Where the game itself has a word for that button, in all 14 languages, the
mod reads it from the live message table instead of using its own English
(src/icon_text.c). This table says WHERE: a GMD index, and either
  WHOLE -- the message is the name ("Light Punch", MENU_KBD_SHOT1), or
  AFTER -- the message is a legend, and the name is the text after the token
           ("<ICON C_A></SIZE>Any Attack <ICON C_A1>..." -> "Any Attack").

Only sources whose meaning matches the mod's own reading are listed; a game
word that means something else (MENU_KBD_LEFT for "back") is not a
translation of it. Motions and diagonals are spelled from the mod's direction
words. Buttons and keys whose picture carries a label (START, BACK, LSB,
Esc, Shift, ...) are spoken as printed: the picture sheet font_img_kbd in
msg.arc is the same for every language, so that is what the screen shows.

Every entry is checked in all 14 languages: it must yield a non-empty name.

Usage:  python tools/gen_icon_text.py [--game-dir DIR] [--check]
"""

import argparse
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gmd import iter_gmds, parse_gmd  # noqa: E402

DEFAULT_GAME_DIR = (r"C:\Program Files (x86)\Steam\steamapps\common"
                    r"\CAPCOM FIGHTING COLLECTION 2")

# token, label, mode. Order is the lookup order: the first source wins.
SOURCES = [
    ("C_LP", "MENU_KBD_SHOT1", "WHOLE"),
    ("C_MP", "MENU_KBD_SHOT2", "WHOLE"),
    ("C_HP", "MENU_KBD_SHOT3", "WHOLE"),
    ("C_LK", "MENU_KBD_SHOT4", "WHOLE"),
    ("C_MK", "MENU_KBD_SHOT5", "WHOLE"),
    ("C_HK", "MENU_KBD_SHOT6", "WHOLE"),
    ("C_P", "CMD_NAME_PWS1_FF_01", "WHOLE"),
    ("C_K", "CMD_NAME_PWS1_FF_02", "WHOLE"),
    ("CANCEL", "SYSTEM_CANCEL", "WHOLE"),
    # The confirm button's own strip ("<ICON DECIDE>Confirm"), so the hint
    # strip's stutter rule still sees the icon and its action as one word.
    ("DECIDE", "HELP_BUTTON_1", "AFTER"),
    # The arrow keys are drawn as bare arrows; the game's keyboard settings
    # name the four directions.
    ("KB_UP", "MENU_KBD_UP", "WHOLE"),
    ("KB_DOWN", "MENU_KBD_DOWN", "WHOLE"),
    ("KB_LEFT", "MENU_KBD_LEFT", "WHOLE"),
    ("KB_RIGHT", "MENU_KBD_RIGHT", "WHOLE"),
    ("C_SP", "HELP_SPMOVE", "AFTER"),
    # Game legends, generic reading first (Cybots' "Any Attack" for C_A).
    ("C_A", "HELP_MOVES_CYBOTS", "AFTER"),
    ("C_A1", "HELP_MOVES_CYBOTS", "AFTER"),
    ("C_A2", "HELP_MOVES_CYBOTS", "AFTER"),
    ("C_B", "HELP_MOVES_CYBOTS", "AFTER"),
    ("C_W", "HELP_MOVES_CYBOTS", "AFTER"),
    ("C_P2", "HELP_MOVES_PFIGHT", "AFTER"),
    ("C_K2", "HELP_MOVES_PFIGHT", "AFTER"),
    ("C_S2", "HELP_MOVES_PFIGHT", "AFTER"),
    ("C_P3", "HELP_MOVES_PWS1", "AFTER"),
    ("C_K3", "HELP_MOVES_PWS1", "AFTER"),
    ("C_J", "HELP_MOVES_PWS1", "AFTER"),
    ("C_AT", "HELP_MOVES_PWS2", "AFTER"),
    ("C_AC", "HELP_MOVES_PWS2", "AFTER"),
    ("C_J1", "HELP_MOVES_PWS2", "AFTER"),
    ("C_M", "HELP_MOVES_STG2", "AFTER"),
]


def extract(text, token, mode):
    """The same rule as icon_text.c: returns the name, or '' if none."""
    if mode == "WHOLE":
        return re.sub(r"<[^>]*>", "", text).strip()
    m = re.search(r"<ICON %s>((?:<[^>]*>)*)([^<]*)" % re.escape(token), text)
    return m.group(2).strip() if m else ""


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--game-dir", default=DEFAULT_GAME_DIR)
    ap.add_argument("--check", action="store_true",
                    help="fail if the header differs from what would be written")
    args = ap.parse_args()

    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    out_path = os.path.join(root, "src", "icon_text_table.h")
    arc = os.path.join(args.game_dir, "nativeDX11x64", "arc", "pc", "msg.arc")

    tables, order = {}, None
    for name, raw in iter_gmds(arc):
        m = re.search(r"menu_(\w+)$", name)
        if m:
            _, _, t = parse_gmd(raw)
            tables[m.group(1)] = t
            if m.group(1) == "eng":
                order = list(t.keys())
    if len(tables) != 14 or order is None:
        sys.exit("expected 14 menu tables, found %d" % len(tables))

    index_of = {label: i for i, label in enumerate(order)}
    lines, bad = [], []
    for token, label, mode in SOURCES:
        if label not in index_of:
            sys.exit("%s: label %s not in the corpus" % (token, label))
        for lang, t in sorted(tables.items()):
            if list(t.keys()).index(label) != index_of[label]:
                bad.append("%s: %s has another index in %s" % (token, label, lang))
            if not extract(t[label], token, mode):
                bad.append("%s: %s yields no name in %s" % (token, label, lang))
        lines.append('    { "%s", %d, ICON_TEXT_%s },  /* %s: %s */'
                     % (token, index_of[label], mode, label,
                        extract(tables["eng"][label], token, mode)))
    if bad:
        sys.exit("\n".join(bad))

    text = ("/* GENERATED by tools/gen_icon_text.py -- do not edit.\n"
            " * Icon tokens the game names itself: where to read the name in\n"
            " * the live message table (src/icon_text.c). No text is shipped;\n"
            " * the comments give the English for reference only. */\n"
            "#ifndef CFC2_ICON_TEXT_TABLE_H\n#define CFC2_ICON_TEXT_TABLE_H\n\n"
            "enum { ICON_TEXT_WHOLE, ICON_TEXT_AFTER };\n\n"
            "typedef struct { const char *token; int index; int mode; } icon_text_row;\n\n"
            "static const icon_text_row ICON_TEXT_ROWS[] = {\n"
            + "\n".join(lines) + "\n};\n\n"
            "#define ICON_TEXT_COUNT %d\n\n#endif\n" % len(lines))

    if args.check:
        with open(out_path, encoding="utf-8") as f:
            if f.read() != text:
                sys.exit("icon_text_table.h is stale")
        print("icon_text_table.h is current")
        return
    with open(out_path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    print("wrote %s: %d tokens, checked in 14 languages" % (out_path, len(lines)))


if __name__ == "__main__":
    main()
