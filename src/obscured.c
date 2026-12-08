#include "obscured.h"
#include <stdlib.h>

const wchar_t *obscured_open(const unsigned char *blob, unsigned len,
                             unsigned seed, unsigned wide_len)
{
    if (!blob || !len || !seed || !wide_len)
        return NULL;
    unsigned char *utf8 = (unsigned char *)malloc(len);
    wchar_t *wide = (wchar_t *)malloc((size_t)wide_len * sizeof(wchar_t));
    if (!utf8 || !wide) {
        free(utf8);
        free(wide);
        return NULL;
    }
    /* xorshift32, byte per step: the same stream as tools/obscure.py. */
    unsigned x = seed;
    for (unsigned i = 0; i < len; i++) {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        utf8[i] = (unsigned char)(blob[i] ^ (x & 0xFF));
    }
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *)utf8,
                                (int)len, wide, (int)wide_len);
    free(utf8);
    if (n != (int)wide_len || wide[wide_len - 1] != 0) {
        free(wide);
        return NULL;
    }
    return wide;
}

static BOOL CALLBACK open_once(PINIT_ONCE once, PVOID param, PVOID *ctx)
{
    (void)once; (void)ctx;
    obscured_slot *s = (obscured_slot *)param;
    s->text = obscured_open(s->blob, s->len, s->seed, s->wide_len);
    return TRUE;
}

const wchar_t *obscured_get(obscured_slot *slot)
{
    if (!slot)
        return NULL;
    InitOnceExecuteOnce(&slot->once, open_once, slot, NULL);
    return slot->text;
}
