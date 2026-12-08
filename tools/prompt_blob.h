/* Test helper: plant a synthetic message table holding chosen texts at the
 * indices of chosen prompt labels, through the SHIPPING gmd_test_set_blob()
 * seam, so prompt_identify() reads it exactly as it reads the game's table.
 *
 * Every other index holds a unique filler string. Header-only; include once
 * per test program, after prompt_table.h is reachable as ../src. */
#ifndef CFC2_TEST_PROMPT_BLOB_H
#define CFC2_TEST_PROMPT_BLOB_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include "../src/memsafe.h"
#include "../src/gmd_find.h"
#include "../src/prompt_id.h"
#include "../src/prompt_table.h"

typedef struct { const char *label; const char *text; } pb_entry;

/* Index of a prompt label, or -1 if the table does not hold it. */
static int pb_index(const char *label)
{
    for (int i = 0; i < PROMPT_ROW_COUNT; i++)
        if (strcmp(PROMPT_ROWS[i].label, label) == 0)
            return PROMPT_ROWS[i].index;
    return -1;
}

/* Plant `n` entries; returns FALSE (and says why) if a label is unknown or
 * the prompt texts could not all be read back. */
static BOOL pb_plant(const pb_entry *e, int n)
{
    static char *blob;
    int count = gmd_test_label_count();
    const char **at = (const char **)calloc((size_t)count, sizeof(*at));
    SIZE_T cap = (SIZE_T)count * 32 + 65536, pos = 0;

    if (!at || !mem_guard_install()) { free(at); return FALSE; }
    for (int i = 0; i < n; i++) {
        int idx = pb_index(e[i].label);
        if (idx < 0 || idx >= count) {
            printf("FATAL  test label %s is not a prompt label\n", e[i].label);
            free(at);
            return FALSE;
        }
        at[idx] = e[i].text;
    }
    /* A fresh allocation per plant: the table must re-read, not reuse. */
    blob = (char *)VirtualAlloc(NULL, cap, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!blob) { free(at); return FALSE; }
    for (int i = 0; i < count; i++) {
        int w = at[i] ? _snprintf(blob + pos, cap - pos, "%s", at[i])
                      : _snprintf(blob + pos, cap - pos, "filler %d", i);
        pos += (SIZE_T)w + 1;
    }
    free(at);
    gmd_test_set_blob((BYTE *)blob, count);
    for (int tries = 0; tries < 1000; tries++)
        if (prompt_id_step())
            return TRUE;
    printf("FATAL  prompt texts never finished reading\n");
    return FALSE;
}

#endif
