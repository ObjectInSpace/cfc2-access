/* Icon names in the game's language. See icon_text.h. */

#include "icon_text.h"
#include "icon_text_table.h"
#include "gmd_find.h"
#include "gui_markup.h"
#include "log.h"

#include <stdio.h>
#include <string.h>

static unsigned g_gen;
static BOOL     g_have_gen;
static BOOL     g_done;
static BOOL     g_reported;

/* The name in one message: the whole text without tags (WHOLE), or the plain
 * text after <ICON token> and any tags that follow it (AFTER). Trimmed.
 * The same rule as extract() in tools/gen_icon_text.py. */
static BOOL name_from(const char *text, const char *token, int mode,
                      char *out, size_t cap)
{
    size_t n = 0;
    const char *p = text;

    out[0] = '\0';
    if (mode == ICON_TEXT_AFTER) {
        char tag[32];
        _snprintf(tag, sizeof tag, "<ICON %s>", token);
        tag[sizeof tag - 1] = '\0';
        p = strstr(text, tag);
        if (!p)
            return FALSE;
        p += strlen(tag);
        while (*p == '<') {
            const char *close = strchr(p, '>');
            if (!close)
                return FALSE;
            p = close + 1;
        }
        while (*p && *p != '<' && n + 1 < cap)
            out[n++] = *p++;
    } else {
        while (*p && n + 1 < cap) {
            if (*p == '<') {
                const char *close = strchr(p, '>');
                if (!close)
                    return FALSE;
                p = close + 1;
                continue;
            }
            out[n++] = *p++;
        }
    }
    out[n] = '\0';
    while (n > 0 && (out[n - 1] == ' ' || out[n - 1] == '\t'))
        out[--n] = '\0';
    {
        size_t lead = 0;
        while (out[lead] == ' ' || out[lead] == '\t')
            lead++;
        if (lead)
            memmove(out, out + lead, n - lead + 1);
    }
    return out[0] != '\0';
}

BOOL icon_text_step(void)
{
    unsigned gen = gmd_text_generation();
    int missing = 0;

    if (!g_have_gen || gen != g_gen) {
        /* ⚠ A new table drops the old language's names at once, before the
         * new ones can be read: an old word is not a fallback either. */
        gm_icon_game_names_clear();
        g_gen = gen;
        g_have_gen = TRUE;
        g_done = FALSE;
        g_reported = FALSE;
    }
    if (g_done)
        return TRUE;
    if (gmd_text_count() <= 0)
        return FALSE;

    for (int i = 0; i < ICON_TEXT_COUNT; i++) {
        char text[256], name[64];
        const icon_text_row *r = &ICON_TEXT_ROWS[i];
        if (!gmd_text_by_index(r->index, text, sizeof text) ||
            !name_from(text, r->token, r->mode, name, sizeof name) ||
            !gm_icon_game_name_set(r->token, name)) {
            missing++;
            if (!g_reported)
                log_line("icontext: ⛔ no game name for %s from message %d; it "
                         "will be spoken as [%s]", r->token, r->index, r->token);
        }
    }
    g_reported = TRUE;
    if (missing)
        return FALSE;
    g_done = TRUE;
    log_line("icontext: %d icon names read from the %s table",
             ICON_TEXT_COUNT, gmd_text_language() ? gmd_text_language() : "(unidentified)");
    return TRUE;
}
