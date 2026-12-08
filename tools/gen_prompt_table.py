"""
Generate src/prompt_table.h -- captured GUI text -> the GMD label that produced it.

⭐ WHY A GENERATED TABLE. The mod already reads the live GMD at runtime
(gmd_find.c), but a reverse lookup needs the whole string set indexed by TEXT,
and building that in-process means walking 4165 strings on the worker thread.
The corpus is fixed data shipped with the game, so the index is computed here,
offline, and verified against the same source the mod reads.

⭐⭐ WHAT THIS IS FOR, AND WHAT IT IS NOT. It answers "which LABEL produced this
string?". Because CFC2's help strings are per-ROW (see
docs/screen-id-from-prompt-text.md), that answers "which row is focused?"
directly, and "which screen?" only where a label belongs to one screen.

⛔ AMBIGUITY IS A VALUE, NOT A GUESS. Measured over the corpus:
  - button hint strips: 74 distinct texts, and after collapsing PLATFORM
    variants (_XB / _PS / _NX_EU / _NX_US -- same screen, different controller
    glyph) exactly ONE text still maps to two distinct screens.
  - prose captions: 164 distinct texts, 4 collisions, all near-synonyms.
Those entries are emitted with PROMPT_AMBIGUOUS so the mod can say nothing
rather than pick. See memory: inconclusive-must-be-a-return-value.

Usage:  python tools/gen_prompt_table.py [--game-dir DIR]
"""

import argparse
import os
import re
import sys
import collections

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gmd import iter_gmds, parse_gmd  # noqa: E402

DEFAULT_GAME_DIR = (r"C:\Program Files (x86)\Steam\steamapps\common"
                    r"\CAPCOM FIGHTING COLLECTION 2")

# Platform variants of ONE screen's strip: the controller glyph differs, the
# screen does not. Collapsing these is what takes the ambiguous-strip count
# from 31 down to 1.
PLATFORM_SUFFIX = re.compile(r"_(XB|XBO|PS|PS4|PS5|NX|NX_EU|NX_US|STM|NX2)$")


def canonical(label):
    """Strip repeated platform suffixes: HELP_X_NX_EU -> HELP_X."""
    prev = None
    while prev != label:
        prev = label
        label = PLATFORM_SUFFIX.sub("", label)
    return label


def c_escape(s):
    out = []
    for ch in s:
        if ch == '"':
            out.append('\\"')
        elif ch == "\\":
            out.append("\\\\")
        elif ch == "\r":
            out.append("\\r")
        elif ch == "\n":
            out.append("\\n")
        elif ch == "\t":
            out.append("\\t")
        elif ord(ch) < 0x20:
            out.append("\\x%02x" % ord(ch))
        else:
            out.append(ch)
    return "".join(out)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--game-dir", default=DEFAULT_GAME_DIR)
    ap.add_argument("--out", default=None)
    args = ap.parse_args()

    here = os.path.dirname(os.path.abspath(__file__))
    root = os.path.dirname(here)
    out_path = args.out or os.path.join(root, "src", "prompt_table.h")

    arc = os.path.join(args.game_dir, "nativeDX11x64", "arc", "pc", "msg.arc")
    if not os.path.isfile(arc):
        sys.exit("msg.arc not found: %s" % arc)

    table = None
    for name, raw in iter_gmds(arc):
        if name.endswith("menu_eng"):
            _, _, table = parse_gmd(raw)
            break
    if table is None:
        sys.exit("menu_eng not found in msg.arc")

    labels = list(table.keys())

    # Only the help family: these are what the shell pushes through setText as
    # captions and hint strips. Other labels (move names, rosters) are item
    # DATA and are already reachable by index.
    def is_prompt(label):
        # HELP_/HB_ are the per-row captions and button strips.
        if label.startswith(("HELP_", "HB_")):
            return True
        # ⭐⭐ ACHIEVEMENT NAMES ARE ITEM LABELS, and the Fighter Awards screen
        # hands them to us as live text on every cursor move:
        #     "The Year We Made Contact"  = ACHIEVEMENT_07_NAME
        #     "Fighting Game Fans Rejoice!" = ACHIEVEMENT_01_NAME
        # 40 of them, matching that screen's 40-item horizontal list exactly.
        #
        # ⛔ They were being REFUSED and logged as "caption not in the corpus",
        # so the mod threw away the one thing that names those rows. That
        # screen's captions do not track the cursor at all (the same
        # "View all of your challenges." arrives at every position), so this is
        # the ONLY route to a name there.
        #
        # ⚠ Included because they are unambiguous item names verified against
        # the shipped corpus -- the same standard every other entry meets --
        # not because the screen needs rescuing.
        if label.startswith("ACHIEVEMENT_") and label.endswith("_NAME"):
            return True
        # ⭐⭐⭐ ACHIEVEMENT DESCRIPTIONS ARE THE "HINTS" VIEW'S ENTIRE CONTENT.
        #
        # MEASURED 2026-09-30 (02:38 run). The Fighter Awards button strip
        # offers "<ICON DECIDE>Hints"; pressing it opens a modal whose strip
        # collapses to "<ICON CANCEL>Back", and the only text it sets is one
        # achievement DESCRIPTION -- the hint for the row you are standing on:
        #
        #     "Encounter Shin Akuma or Ultimate Rugal in Arcade Mode of
        #      Capcom vs. SNK 2..."   = ACHIEVEMENT_11_DESC
        #
        # and the cursor was on "The True(r) Final Battle" = ACHIEVEMENT_11_NAME.
        # The pairing is exact.
        #
        # ⛔ It was REFUSED -- "caption not in the corpus, not spoken" -- so the
        # mod discarded the one string that answers the screen. Precisely the
        # bug the _NAME clause above was added to fix, one family over.
        #
        # ⚠ Same standard as every other entry, not a rescue: all 40 texts are
        # UNIQUE within the family AND against the whole 4165-string corpus
        # (0 collisions, verified), so identification cannot be ambiguous.
        #
        # ⚠ These are DESCRIPTIONS, so a caller must not speak one as a row
        # LABEL. The hint view has no cursor rows at all -- see the modal path.
        if label.startswith("ACHIEVEMENT_") and label.endswith("_DESC"):
            return True
        return False

    # ⭐ THE TABLE CARRIES NO TEXT (2026-12-08). The mod reads each label's
    # string from the live message table, so the shipped DLL holds none of the
    # game's prose and the lookup works in whichever of the 14 languages the
    # game is showing. Label hashes and indices are the same in every locale
    # (verified for all 4165), which is what makes an index list sufficient.
    #
    # What is computed here is only what does not depend on the language:
    # which labels are prompts, and which labels are platform variants of one
    # screen (the canonical group). Ambiguity and the blank-placeholder
    # exclusion depend on the text, so prompt_id.c decides them at run time.
    rows = []
    groups = {}
    for i, label in enumerate(labels):
        if not is_prompt(label):
            continue
        canon = canonical(label)
        group = groups.setdefault(canon, len(groups))
        rows.append((label, i, group, canon))

    # The English corpus's figures, reported so a regeneration that changes
    # them is noticed. They describe English only.
    by_text = collections.defaultdict(set)
    for label, i, group, canon in rows:
        text = table[label]
        if len(text.strip()) >= 3:
            by_text[text.strip()].add(canon)
    ambiguous = [t for t, c in by_text.items() if len(c) > 1]

    with open(out_path, "w", encoding="utf-8", newline="\n") as f:
        f.write("/* GENERATED by tools/gen_prompt_table.py -- do not edit.\n"
                " *\n"
                " * The GMD labels whose text the shell sets as row captions,\n"
                " * button strips and achievement names and descriptions.\n"
                " * Source: label list of arc/pc/msg.arc (same in every language).\n"
                " *\n"
                " * ⭐ No text: prompt_id.c reads each index from the live table.\n"
                " * `group` is shared by platform variants of one screen's label\n"
                " * (_XB, _PS, _NX_EU, ...); matches from different groups are\n"
                " * AMBIGUOUS and must not be resolved to one.\n"
                " */\n"
                "#ifndef CFC2_PROMPT_TABLE_H\n"
                "#define CFC2_PROMPT_TABLE_H\n\n"
                "typedef struct {\n"
                "    const char *label;  /* the GMD label */\n"
                "    int         index;  /* its GMD index */\n"
                "    int         group;  /* canonical label, platform variants merged */\n"
                "} prompt_row;\n\n")
        f.write("static const prompt_row PROMPT_ROWS[] = {\n")
        for label, i, group, canon in rows:
            f.write('    { "%s", %d, %d },\n' % (label, i, group))
        f.write("};\n\n")
        f.write("#define PROMPT_ROW_COUNT %d\n\n" % len(rows))
        f.write("#endif /* CFC2_PROMPT_TABLE_H */\n")

    print("wrote %s" % out_path)
    print("  %d prompt labels in %d canonical groups" % (len(rows), len(groups)))
    print("  English: %d distinct texts, %d shared across groups (ambiguous)"
          % (len(by_text), len(ambiguous)))
    for t in sorted(ambiguous):
        print("     %-46r -> %s" % (t[:44], ", ".join(sorted(by_text[t]))))


if __name__ == "__main__":
    main()
