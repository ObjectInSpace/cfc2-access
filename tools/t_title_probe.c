/* Does the SHIPPING title path speak "PRESS <DECIDE> TO START"?
 *
 * End to end like t_hint_probe.c: the string goes through the shipping
 * setText detour, the message table is planted through gmd_test_set_blob(),
 * and what menu_speak_check_title() said is read back out of the log. */
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include "../src/gui_text.h"
#include "../src/gui_markup.h"
#include "../src/menu_speak.h"
#include "../src/gmd_find.h"
#include "../src/memsafe.h"
#include "../src/log.h"

/* The exact string the game set (run-2026-09-09-2250.log). */
#define LIVE_ENG "<FONT 2>PRESS <SIZE 80><ICON DECIDE></SIZE> TO START</FONT>"
#define MSG_ENG  "PRESS <SIZE 80><ICON DECIDE></SIZE> TO START"
#define MSG_FRE  "APPUYEZ SUR <SIZE 80><ICON DECIDE></SIZE> POUR COMMENCER"
#define LIVE_FRE "<FONT 2>" MSG_FRE "</FONT>"
/* What menu_speak_line() logs for a line it handed to the speech backend.
 * The test process has no backend, so every line it speaks is refused. */
#define SPOKE    "NOT SPOKEN (backend refused): "
#define STRIP    "<SIZE 58><ICON DECIDE></SIZE>Confirm"

static long log_size(void)
{
    FILE *lf = fopen("CFC2Access.log", "rb");
    long n = 0;
    if (!lf) return 0;
    fseek(lf, 0, SEEK_END);
    n = ftell(lf);
    fclose(lf);
    return n;
}

static int log_tail_says(long from, const char *want)
{
    FILE *lf = fopen("CFC2Access.log", "rb");
    static char buf[65536];
    size_t n;
    if (!lf) return 0;
    fseek(lf, from, SEEK_SET);
    n = fread(buf, 1, sizeof buf - 1, lf);
    buf[n] = 0;
    fclose(lf);
    return strstr(buf, want) != NULL;
}

/* A table holding `msg` at both title indices (35 and 461). */
static BOOL plant_table(const char *msg)
{
    int count = gmd_test_label_count();
    SIZE_T cap = (SIZE_T)count * 32 + 65536, pos = 0;
    char *blob = (char *)VirtualAlloc(NULL, cap, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!blob || !mem_guard_install()) return FALSE;
    for (int i = 0; i < count; i++) {
        int w = (i == 35 || i == 461) ? _snprintf(blob + pos, cap - pos, "%s", msg)
                                      : _snprintf(blob + pos, cap - pos, "filler %d", i);
        pos += (SIZE_T)w + 1;
    }
    gmd_test_set_blob((BYTE *)blob, count);
    return TRUE;
}

static void set_text(const char *s)
{
    static ULONGLONG o[GT_CLASS_SIZE / 8];
    memset(o, 0, sizeof o);
    o[0] = GT_VTABLE_ADDR;
    gt_test_settext_body(o, s, NULL, 0);
}

static int bad;
static void verdict(int ok, const char *what)
{
    printf("  %s  %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) bad = 1;
}

int main(void)
{
    long before;
    log_init();
    if (!plant_table(MSG_ENG)) { printf("FATAL  could not plant the table\n"); return 1; }
    gt_test_reset();
    gt_test_focus_enable();

    /* 1. Held while the button name is unread: no [DECIDE] is spoken. */
    gm_icon_game_names_clear();
    set_text(LIVE_ENG);
    before = log_size();
    menu_speak_check_title();
    menu_speak_check_title();
    verdict(!log_tail_says(before, SPOKE),
            "1. held, not spoken as [DECIDE], while the button name is unread");

    /* 2. Spoken once the name arrives, with no new setText. */
    gm_icon_game_name_set("DECIDE", "Enter");
    before = log_size();
    menu_speak_check_title();
    verdict(log_tail_says(before, SPOKE "\"PRESS Enter TO START\""),
            "2. spoken as PRESS Enter TO START once the name is read");

    /* 3. Not repeated on later polls. */
    before = log_size();
    menu_speak_check_title();
    menu_speak_check_title();
    verdict(log_size() == before, "3. not repeated on later polls");

    /* 4. Some other marked-up strip is not the title. */
    set_text(STRIP);
    before = log_size();
    menu_speak_check_title();
    verdict(!log_tail_says(before, SPOKE), "4. a button strip is not spoken");

    /* 5. Pressing confirm sets the same title again with nothing spoken in
     * between (user 2026-12-08: heard twice, the second on confirm). Other
     * text comes first: an identical setText never reaches the slot. */
    set_text(STRIP);
    set_text(LIVE_ENG);
    before = log_size();
    menu_speak_check_title();
    menu_speak_check_title();
    verdict(!log_tail_says(before, SPOKE),
            "5. the same title set again on confirm is not repeated");

    /* 5b. Returning to the title after the menu spoke speaks it again. */
    menu_speak_line("Main Menu");
    set_text(STRIP);
    set_text(LIVE_ENG);
    before = log_size();
    menu_speak_check_title();
    verdict(log_tail_says(before, SPOKE "\"PRESS Enter TO START\""),
            "5b. returning to the title from the menu speaks it again");

    /* 6. Matched from the live table, so another language works. */
    if (!plant_table(MSG_FRE)) { printf("FATAL  could not plant the table\n"); return 1; }
    set_text(LIVE_FRE);
    before = log_size();
    menu_speak_check_title();
    verdict(log_tail_says(before, SPOKE "\"APPUYEZ SUR Enter POUR COMMENCER\""),
            "6. a French table's title is matched and spoken");

    /* 7. The English title against a French table is not ours. */
    set_text(LIVE_ENG);
    before = log_size();
    menu_speak_check_title();
    verdict(!log_tail_says(before, SPOKE),
            "7. text not in the current table is not spoken");

    printf(bad ? "\nFAILED\n" : "\nall cases passed\n");
    return bad;
}
