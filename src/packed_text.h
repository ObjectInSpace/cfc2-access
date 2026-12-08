/*
 * Compressed text blobs: picture-transcribed game text, stored compressed in
 * the DLL (tools/pack_text.py writes them) so it is not readable as plain text
 * and takes less space. Unpacked with the Windows Compression API (LZMS).
 */
#ifndef CFC2_PACKED_TEXT_H
#define CFC2_PACKED_TEXT_H

#include <windows.h>

/* Unpack one blob into a heap wide-character buffer of `wide_len` units
 * (NUL-separated strings, addressed by the generator's offsets). The buffer
 * is never freed. Returns NULL unless the blob unpacks to exactly `raw_len`
 * bytes of valid UTF-8 making `wide_len` units. */
const wchar_t *packed_open(const unsigned char *blob, unsigned len,
                           unsigned raw_len, unsigned wide_len);

/* The same unpack once per caller-owned slot, thread-safely: every caller of
 * one slot gets the one buffer (or NULL after a failed unpack). */
typedef struct {
    INIT_ONCE once;
    const wchar_t *text;
    const unsigned char *blob;
    unsigned len, raw_len, wide_len;
} packed_slot;

#define PACKED_SLOT(blob, NAME) \
    { INIT_ONCE_STATIC_INIT, NULL, (blob), NAME##_LEN, NAME##_RAW, NAME##_WIDE }

const wchar_t *packed_get(packed_slot *slot);

#endif /* CFC2_PACKED_TEXT_H */
