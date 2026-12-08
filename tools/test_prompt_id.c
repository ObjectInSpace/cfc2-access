/*
 * Self-test for src/prompt_id.c -- captured text -> GMD label.
 *
 * ⭐ THE DISCRIMINATING CASES ARE THE NEGATIVES. A matcher that returns a
 * plausible label for everything would pass a test made only of positives, and
 * that is precisely the failure this project keeps paying for: a row added on
 * plausibility made one screen speak another's labels AND suppressed the
 * discovery block that would have exposed it.
 *
 * So the cases that carry weight here are:
 *   - an AMBIGUOUS text must report ambiguity, not pick a screen;
 *   - an unknown text must report NONE, not a near match;
 *   - a blank/short text must report NONE;
 *   - nothing is identified before the message table is read, and a new
 *     table (another language) replaces what was read from the old one.
 *
 * ⭐ The texts live in a synthetic message table planted through the shipping
 * seam (tools/prompt_blob.h); the mod ships no prompt text. The English
 * strings below are the game's, as captured live, and stay in the test.
 *
 * Build/run: tools\run_pi_test.ps1
 */

#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <windows.h>

#include "prompt_blob.h"

static int g_failed;
static int g_checked;

static const char *rname(prompt_id_result r)
{
    switch (r) {
    case PROMPT_ID_NONE:      return "NONE";
    case PROMPT_ID_FOUND:     return "FOUND";
    case PROMPT_ID_AMBIGUOUS: return "AMBIGUOUS";
    }
    return "?";
}

static void expect(const char *what, const char *in,
                   prompt_id_result want_result, const char *want_label)
{
    prompt_id got = prompt_identify(in);
    g_checked++;

    BOOL ok = (got.result == want_result);
    if (ok && want_label) {
        ok = (got.label != NULL) && strcmp(got.label, want_label) == 0;
    }
    if (ok && want_result != PROMPT_ID_FOUND) {
        /* ⛔ No label unless found: returning a representative for an
         * ambiguous text would be the confident wrong answer this prevents. */
        ok = (got.label == NULL) && (got.index == -1);
    }
    if (ok && want_label) {
        ok = got.index == pb_index(want_label);
    }

    if (ok) {
        printf("ok    %-34s %s %s\n", what, rname(got.result),
               got.label ? got.label : "");
    } else {
        printf("FAIL  %-34s got %s %s\n", what, rname(got.result),
               got.label ? got.label : "(null)");
        printf("      wanted %s %s\n", rname(want_result),
               want_label ? want_label : "(no label)");
        g_failed++;
    }
}

static const pb_entry ENGLISH[] = {
    { "HELP_GAME_TITLE",         "Choose the game you want to play." },
    { "HELP_GAME_VERSION",       "Choose a game version." },
    { "HELP_GAME_VERSION_ON",    "Choose a game version." },
    { "HELP_PLAYER",             "Choose a player number." },
    { "HELP_OFFLINE_PLAY",       "Play offline." },
    { "HELP_ONLINE_PLAY",        "Play online using a network connection." },
    { "HELP_EXIT",               "Exit the application." },
    { "HB_LOBBY_CANCEL",         "<SIZE 58><ICON CANCEL></SIZE>Cancel Ready" },
    { "HELP_BUTTON_LOBBY_READY", "<SIZE 58><ICON CANCEL></SIZE>Cancel Ready" },
    { "HELP_OPTION",             "Change various in-game settings." },
    { "HELP_OP_SYSTEM",          "Change various in-game settings." },
    /* Platform variants of one strip: the base label must be named. The
     * padded copy proves rows are compared trimmed. */
    { "HELP_BUTTON_SEL_GAME_XB",    "<ICON DECIDE>Select" },
    { "HELP_BUTTON_SEL_GAME_NX_EU", "  <ICON DECIDE>Select " },
    { "HELP_BUTTON_SEL_GAME",       "<ICON DECIDE>Select" },
    { "HELP_BUTTON_SPACE",       " " },
};

static const pb_entry FRENCH[] = {
    { "HELP_OFFLINE_PLAY", "Jouer hors ligne." },
};

int main(void)
{
    printf("prompt_id self-test\n");
    printf("-------------------\n");
    printf("table holds %d labels\n\n", prompt_table_size());

    /* ⭐ LIVENESS FIRST. An empty label list would make every negative below
     * pass vacuously (memory: probe-zero-checked-looks-like-zero-failed). */
    g_checked++;
    if (prompt_table_size() < 100) {
        printf("FAIL  label list is implausibly small (%d) -- regenerate with "
               "tools/gen_prompt_table.py\n", prompt_table_size());
        g_failed++;
    } else {
        printf("ok    label list is populated (%d labels)\n\n",
               prompt_table_size());
    }

    /* --- Before any table: nothing is identified. --- */
    expect("no table yet: known text",
           "Choose the game you want to play.", PROMPT_ID_NONE, NULL);

    if (!pb_plant(ENGLISH, (int)(sizeof ENGLISH / sizeof ENGLISH[0])))
        return 1;

    /* --- Positives: the real live capture, and the Select Game row set. --- */

    /* ⭐ THE ACTUAL LIVE CAPTURE from the 21:19 run. */
    expect("live: select game caption",
           "Choose the game you want to play.",
           PROMPT_ID_FOUND, "HELP_GAME_TITLE");

    /* Its siblings on the SAME screen -- the evidence that these captions are
     * per-ROW, not per-screen. */
    expect("sibling row: game version",
           "Choose a game version.",
           /* ⛔ AMBIGUOUS: HELP_GAME_VERSION and HELP_GAME_VERSION_ON share
            * this text (offline vs online Select Game). Must not pick one. */
           PROMPT_ID_AMBIGUOUS, NULL);

    expect("sibling row: player",
           "Choose a player number.",
           PROMPT_ID_FOUND, "HELP_PLAYER");

    /* Main menu rows: a different caption each, same screen. */
    expect("main menu row: offline",
           "Play offline.", PROMPT_ID_FOUND, "HELP_OFFLINE_PLAY");
    expect("main menu row: online",
           "Play online using a network connection.",
           PROMPT_ID_FOUND, "HELP_ONLINE_PLAY");
    expect("main menu row: quit",
           "Exit the application.", PROMPT_ID_FOUND, "HELP_EXIT");

    /* Whitespace on either side must not defeat a match: the shell pads some
     * strips. Interior spacing is still exact. */
    expect("leading/trailing space ignored",
           "   Play offline.  ", PROMPT_ID_FOUND, "HELP_OFFLINE_PLAY");

    /* Platform variants are one screen: not ambiguous, and the base named. */
    expect("platform variants collapse",
           "<ICON DECIDE>Select", PROMPT_ID_FOUND, "HELP_BUTTON_SEL_GAME");

    printf("\n");

    /* --- ⛔ THE DISCRIMINATING NEGATIVES. --- */

    expect("ambiguous: two lobby screens",
           "<SIZE 58><ICON CANCEL></SIZE>Cancel Ready",
           PROMPT_ID_AMBIGUOUS, NULL);

    expect("ambiguous: options vs system",
           "Change various in-game settings.",
           PROMPT_ID_AMBIGUOUS, NULL);

    expect("unknown text",
           "This string is not in the corpus at all.",
           PROMPT_ID_NONE, NULL);

    /* A filler string sits at a non-prompt index: only prompt labels count. */
    expect("non-prompt label's text",
           "filler 0", PROMPT_ID_NONE, NULL);

    /* A NEAR miss must not match. Substring or fuzzy matching would turn every
     * partial capture into a confident wrong screen -- and the capture buffer
     * is only 256 bytes, so partial captures are real. */
    expect("near miss: truncated caption",
           "Choose the game you want to pl",
           PROMPT_ID_NONE, NULL);

    expect("near miss: superstring",
           "Choose the game you want to play. And then some.",
           PROMPT_ID_NONE, NULL);

    expect("near miss: interior space",
           "Play  offline.", PROMPT_ID_NONE, NULL);

    expect("blank", "   ", PROMPT_ID_NONE, NULL);
    expect("empty", "", PROMPT_ID_NONE, NULL);
    expect("NULL", NULL, PROMPT_ID_NONE, NULL);
    expect("short", "ab", PROMPT_ID_NONE, NULL);

    /* --- A new table (the player chose French) replaces the old texts. --- */
    if (!pb_plant(FRENCH, (int)(sizeof FRENCH / sizeof FRENCH[0])))
        return 1;
    expect("new table: its own text found",
           "Jouer hors ligne.", PROMPT_ID_FOUND, "HELP_OFFLINE_PLAY");
    expect("new table: old language gone",
           "Play offline.", PROMPT_ID_NONE, NULL);

    printf("\n%d checked, %d failed\n", g_checked, g_failed);
    return g_failed ? 1 : 0;
}
