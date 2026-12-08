/*
 * Obscured text blobs: picture-transcribed game text kept out of plain sight
 * in the DLL (tools/obscure.py writes them). Not encryption: it only keeps the
 * text out of a strings dump or a text editor.
 */
#ifndef CFC2_OBSCURED_H
#define CFC2_OBSCURED_H

#include <windows.h>

/* Decode one blob into a heap wide-character buffer of `wide_len` units
 * (NUL-separated strings, addressed by the generator's offsets). The buffer
 * is never freed. Returns NULL if the blob does not decode to exactly
 * `wide_len` units of valid UTF-8. Call once per blob, under an INIT_ONCE. */
const wchar_t *obscured_open(const unsigned char *blob, unsigned len,
                             unsigned seed, unsigned wide_len);

/* The same decode once per caller-owned slot, thread-safely: every caller of
 * one slot gets the one buffer (or NULL after a failed decode). */
typedef struct {
    INIT_ONCE once;
    const wchar_t *text;
    const unsigned char *blob;
    unsigned len, seed, wide_len;
} obscured_slot;

#define OBSCURED_SLOT(blob, NAME) \
    { INIT_ONCE_STATIC_INIT, NULL, (blob), NAME##_LEN, NAME##_SEED, NAME##_WIDE }

const wchar_t *obscured_get(obscured_slot *slot);

#endif /* CFC2_OBSCURED_H */
