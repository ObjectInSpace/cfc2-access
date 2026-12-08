/* Self-test for src/icon_text.c: icon names read from the message table.
 *
 * A synthetic table is planted through the shipping seam (gmd_test_set_blob),
 * holding the game's real strings at the generated indices, so the reader and
 * its extraction rule run exactly as in the game.
 *
 * Build/run: tools\run_icon_text_test.ps1 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include "../src/memsafe.h"
#include "../src/gmd_find.h"
#include "../src/gui_markup.h"
#include "../src/icon_text.h"
#include "../src/icon_text_table.h"
#include "../src/log.h"

static int g_failed, g_checked;

static void ok(const char *what, BOOL cond, const char *got)
{
    g_checked++;
    printf("%s  %-44s %s\n", cond ? "ok  " : "FAIL", what, got ? got : "");
    if (!cond) g_failed++;
}

/* One table: `lang` chooses the strings planted at the listed indices. */
static void plant(int lang, BOOL drop_one)
{
    static const char *const en[][2] = {
        { "C_LP", "Light Punch" }, { "C_MP", "Medium Punch" }, { "C_HP", "Heavy Punch" },
        { "C_LK", "Light Kick" }, { "C_MK", "Medium Kick" }, { "C_HK", "Heavy Kick" },
        { "C_P", "Punch" }, { "C_K", "Kick" }, { "CANCEL", "Cancel" },
        { "DECIDE", "<SIZE 58><ICON DECIDE></SIZE>Confirm" },
        { "KB_UP", "Up" }, { "KB_DOWN", "Down" }, { "KB_LEFT", "Left" }, { "KB_RIGHT", "Right" },
        { "C_SP", "<SIZE 58><ICON C_SP></SIZE>Special Move" },
        { "C_A", "<SIZE 58><ICON C_4T></SIZE>Charge <SIZE 58><ICON C_A></SIZE>Any Attack "
                 "<SIZE 58><ICON C_A1></SIZE>Attack 1 <SIZE 58><ICON C_A2></SIZE>Attack 2 "
                 "<SIZE 58><ICON C_B></SIZE>Boost <SIZE 58><ICON C_W></SIZE>Weapon" },
        { "C_P2", "<SIZE 58><ICON C_P2></SIZE>Punch <SIZE 58><ICON C_K2></SIZE>Kick "
                  "<SIZE 58><ICON C_S2></SIZE>Special" },
        { "C_P3", "<SIZE 58><ICON C_P3></SIZE>Punch <SIZE 58><ICON C_K3></SIZE>Kick "
                  "<SIZE 58><ICON C_J></SIZE>Jump" },
        { "C_AT", "<SIZE 58><ICON C_AT></SIZE>Attack <SIZE 58><ICON C_AC></SIZE>Action "
                  "<SIZE 58><ICON C_J1></SIZE>Jump" },
        { "C_M", "<SIZE 58><ICON C_A></SIZE>Vertical Slash<SIZE 58><ICON C_B></SIZE>"
                 "Horizontal Slash<SIZE 58><ICON C_K2></SIZE>Kick<SIZE 58><ICON C_M></SIZE>Side Step" },
    };
    int count = gmd_test_label_count();
    const char **at = (const char **)calloc((size_t)count, sizeof *at);
    SIZE_T cap = (SIZE_T)count * 32 + 65536, pos = 0;
    char *blob = (char *)VirtualAlloc(NULL, cap, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);

    for (size_t i = 0; i < sizeof en / sizeof en[0]; i++)
        for (int r = 0; r < ICON_TEXT_COUNT; r++)
            if (strcmp(ICON_TEXT_ROWS[r].token, en[i][0]) == 0)
                at[ICON_TEXT_ROWS[r].index] = en[i][1];
    if (lang == 1)   /* French, one word: a new table replaces the old */
        for (int r = 0; r < ICON_TEXT_COUNT; r++)
            if (strcmp(ICON_TEXT_ROWS[r].token, "C_LP") == 0)
                at[ICON_TEXT_ROWS[r].index] = "Poing l\xc3\xa9ger";
    if (drop_one)    /* a legend that does not name C_M */
        for (int r = 0; r < ICON_TEXT_COUNT; r++)
            if (strcmp(ICON_TEXT_ROWS[r].token, "C_M") == 0)
                at[ICON_TEXT_ROWS[r].index] = "<ICON C_A>Vertical Slash";
    for (int i = 0; i < count; i++) {
        int w = _snprintf(blob + pos, cap - pos, "%s", at[i] ? at[i] : "");
        pos += (SIZE_T)w + 1;
    }
    free(at);
    gmd_test_set_blob((BYTE *)blob, count);
}

static const char *say(const char *token)
{
    static char tmp[32];
    const char *s = gm_icon(token, tmp, sizeof tmp);
    return s ? s : "(none)";
}

int main(void)
{
    log_init();
    if (!mem_guard_install()) { printf("FATAL: guard\n"); return 1; }

    ok("no table: step reports not ready", !icon_text_step(), NULL);
    ok("no table: C_LP has no name", strcmp(say("C_LP"), "(none)") == 0, say("C_LP"));

    plant(0, FALSE);
    ok("English table: step completes", icon_text_step(), NULL);
    ok("WHOLE message: C_LP", strcmp(say("C_LP"), "Light Punch") == 0, say("C_LP"));
    ok("AFTER, tags skipped: DECIDE", strcmp(say("DECIDE"), "Confirm") == 0, say("DECIDE"));
    ok("AFTER, mid-legend: C_A2", strcmp(say("C_A2"), "Attack 2") == 0, say("C_A2"));
    ok("AFTER, last in legend: C_W", strcmp(say("C_W"), "Weapon") == 0, say("C_W"));
    ok("AFTER, no trailing space: C_M", strcmp(say("C_M"), "Side Step") == 0, say("C_M"));
    {
        int missing = 0;
        for (int r = 0; r < ICON_TEXT_COUNT; r++)
            if (strcmp(say(ICON_TEXT_ROWS[r].token), "(none)") == 0) missing++;
        char n[16]; _snprintf(n, sizeof n, "%d missing", missing);
        ok("every listed token named", missing == 0, n);
    }

    plant(1, FALSE);
    ok("new table: step completes", icon_text_step(), NULL);
    ok("new table: its word", strcmp(say("C_LP"), "Poing l\xc3\xa9ger") == 0, say("C_LP"));

    plant(0, TRUE);
    ok("a name that cannot be read: not ready", !icon_text_step(), NULL);
    ok("  ... and is not kept from the old table", strcmp(say("C_M"), "(none)") == 0, say("C_M"));
    ok("  ... the others are read", strcmp(say("C_LP"), "Light Punch") == 0, say("C_LP"));

    printf("\n%d checked, %d failed\n", g_checked, g_failed);
    return g_failed ? 1 : 0;
}
