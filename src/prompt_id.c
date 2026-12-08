/* Captured GUI text -> the GMD label that produced it. See prompt_id.h. */

#include "prompt_id.h"
#include "prompt_table.h"
#include "gmd_find.h"

#include <string.h>
#include <ctype.h>

/* ⭐ The texts are read from the live message table, never shipped. One heap
 * copy per row, trimmed, valid for one table generation (a language change
 * replaces the table and drops the copies). NULL is an unread row; an empty
 * string is a row read as blank, which identifies nothing.
 *
 * Worker thread only, like every caller: no lock. */
static char    *g_text[PROMPT_ROW_COUNT];
static int      g_next;              /* rows read so far this generation */
static unsigned g_gen;               /* generation the copies belong to  */
static BOOL     g_have_gen;

/* Rows read per step: bounded, because a table whose span could not be
 * validated costs a VirtualQuery (~3 ms) per string. */
#define PROMPT_STEP_ROWS 64

int prompt_table_size(void)
{
    return PROMPT_ROW_COUNT;
}

static void trim(const char **s, size_t *n)
{
    const char *a = *s, *e = *s + *n;
    while (a < e && isspace((unsigned char)*a)) a++;
    while (e > a && isspace((unsigned char)e[-1])) e--;
    *s = a;
    *n = (size_t)(e - a);
}

static void drop_texts(void)
{
    for (int i = 0; i < PROMPT_ROW_COUNT; i++) {
        if (g_text[i])
            HeapFree(GetProcessHeap(), 0, g_text[i]);
        g_text[i] = NULL;
    }
    g_next = 0;
}

static char *copy_trimmed(const char *s)
{
    size_t n = strlen(s);
    char *p;
    trim(&s, &n);
    p = (char *)HeapAlloc(GetProcessHeap(), 0, n + 1);
    if (!p)
        return NULL;
    memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

BOOL prompt_id_step(void)
{
    unsigned gen;
    int stop;

    if (gmd_text_count() <= 0)
        return FALSE;
    gen = gmd_text_generation();
    if (!g_have_gen || gen != g_gen) {
        drop_texts();
        g_gen = gen;
        g_have_gen = TRUE;
    }
    stop = g_next + PROMPT_STEP_ROWS;
    if (stop > PROMPT_ROW_COUNT)
        stop = PROMPT_ROW_COUNT;
    while (g_next < stop) {
        char buf[256];
        /* ⚠ A row that cannot be read stops the step and is retried: skipping
         * it would make its text silently unmatchable for the session. */
        if (!gmd_text_by_index(PROMPT_ROWS[g_next].index, buf, sizeof(buf)))
            return FALSE;
        g_text[g_next] = copy_trimmed(buf);
        if (!g_text[g_next])
            return FALSE;
        g_next++;
    }
    return g_next >= PROMPT_ROW_COUNT;
}

prompt_id prompt_identify(const char *captured)
{
    prompt_id out;
    const char *s;
    size_t n;
    int found = -1;

    out.result = PROMPT_ID_NONE;
    out.label  = NULL;
    out.index  = -1;

    if (!captured)
        return out;

    /* A blank or near-blank capture identifies nothing. The corpus's one such
     * placeholder (HELP_BUTTON_SPACE, literally " ") would otherwise match
     * noise; the row side is guarded the same way below. */
    {
        const char *p = captured;
        int visible = 0;
        while (*p) {
            if (!isspace((unsigned char)*p))
                visible++;
            p++;
        }
        if (visible < 3)
            return out;
    }

    /* ⚠ Answer only from a complete table: a partial one would report NONE for
     * a text it simply has not read yet, and AMBIGUOUS can only be decided
     * once every row sharing the text is known. */
    if (!prompt_id_step())
        return out;

    s = captured;
    n = strlen(s);
    trim(&s, &n);

    /* ⚠ Interior whitespace is compared exactly. The Select Game strip contains
     * a deliberate double space ("play.  <ICON ...>") and collapsing runs would
     * make distinct strings compare equal -- widening a matcher until it
     * matches is how this project produced its false positives. */
    for (int i = 0; i < PROMPT_ROW_COUNT; i++) {
        const char *t = g_text[i];
        /* A blank row (trimmed to nothing) cannot equal a capture of three or
         * more visible characters, so the guard above covers it. */
        if (!t || strlen(t) != n || memcmp(t, s, n) != 0)
            continue;
        if (found < 0) {
            found = i;
            continue;
        }
        if (PROMPT_ROWS[i].group != PROMPT_ROWS[found].group) {
            /* ⛔ Several screens share this text. Report that; do NOT return
             * a label, which would be a confident wrong answer -- and a wrong
             * name is indistinguishable from a right one to a blind user. */
            out.result = PROMPT_ID_AMBIGUOUS;
            return out;
        }
        /* Platform variants of one label: the shortest name is the base. */
        {
            size_t li = strlen(PROMPT_ROWS[i].label);
            size_t lf = strlen(PROMPT_ROWS[found].label);
            if (li < lf || (li == lf &&
                            strcmp(PROMPT_ROWS[i].label, PROMPT_ROWS[found].label) < 0))
                found = i;
        }
    }
    if (found < 0)
        return out;

    out.result = PROMPT_ID_FOUND;
    out.label  = PROMPT_ROWS[found].label;
    out.index  = PROMPT_ROWS[found].index;
    return out;
}
