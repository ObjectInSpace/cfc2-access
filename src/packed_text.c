/* The Compression API is declared for Windows 8 and later; the game needs
 * Windows 10, so this file may target it. */
#ifdef _WIN32_WINNT
#undef _WIN32_WINNT
#endif
#define _WIN32_WINNT 0x0602
#include "packed_text.h"
#include <compressapi.h>
#include <stdlib.h>

const wchar_t *packed_open(const unsigned char *blob, unsigned len,
                           unsigned raw_len, unsigned wide_len)
{
    DECOMPRESSOR_HANDLE h = NULL;
    unsigned char *utf8;
    wchar_t *wide;
    SIZE_T got = 0;
    BOOL ok;
    int n;

    if (!blob || !len || !raw_len || !wide_len)
        return NULL;
    utf8 = (unsigned char *)malloc(raw_len);
    wide = (wchar_t *)malloc((size_t)wide_len * sizeof(wchar_t));
    if (!utf8 || !wide || !CreateDecompressor(COMPRESS_ALGORITHM_LZMS, NULL, &h)) {
        free(utf8);
        free(wide);
        return NULL;
    }
    /* Decompress() only reads its input; the SDK declares it non-const. */
    ok = Decompress(h, (PVOID)(ULONG_PTR)blob, len, utf8, raw_len, &got);
    CloseDecompressor(h);
    if (!ok || got != raw_len) {
        free(utf8);
        free(wide);
        return NULL;
    }
    n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *)utf8,
                            (int)raw_len, wide, (int)wide_len);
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
    packed_slot *s = (packed_slot *)param;
    s->text = packed_open(s->blob, s->len, s->raw_len, s->wide_len);
    return TRUE;
}

const wchar_t *packed_get(packed_slot *slot)
{
    if (!slot)
        return NULL;
    InitOnceExecuteOnce(&slot->once, open_once, slot, NULL);
    return slot->text;
}
