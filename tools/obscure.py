"""Obscured text blobs for generated headers (decoded by src/obscured.c).

Text transcribed from the games' pictures ships inside dinput8.dll, but not as
readable strings: each blob is the strings as UTF-8, NUL-separated, XORed with
a xorshift32 keystream. This keeps the text out of a strings dump or a text
editor; it is not encryption and is not meant to be. It also halves the size
of English text against wide-string literals.

pack(strings, seed) returns the C source for one blob plus each string's
offset, in wchar_t units, into the decoded wide buffer, so a table can store
`base + offset`. Identical strings share one copy.
"""


def keystream(seed, n):
    x = seed & 0xFFFFFFFF
    if not x:
        raise ValueError('xorshift32 needs a non-zero seed')
    out = bytearray(n)
    for i in range(n):
        x ^= (x << 13) & 0xFFFFFFFF
        x ^= x >> 17
        x ^= (x << 5) & 0xFFFFFFFF
        out[i] = x & 0xFF
    return out


def pack(name, strings, seed):
    """Returns (c_source, {string: wide_offset})."""
    offsets, utf8, wide = {}, bytearray(), 0
    for s in strings:
        if s in offsets:
            continue
        if '\0' in s:
            raise SystemExit('%s: a string contains NUL' % name)
        offsets[s] = wide
        utf8 += s.encode('utf-8') + b'\0'
        wide += len(s.encode('utf-16-le')) // 2 + 1
    key = keystream(seed, len(utf8))
    data = bytes(b ^ k for b, k in zip(utf8, key))
    rows = [', '.join('0x%02x' % b for b in data[i:i + 16]) for i in range(0, len(data), 16)]
    src = '\n'.join(
        ['#define %s_LEN %d' % (name.upper(), len(data)),
         '#define %s_WIDE %d' % (name.upper(), wide),
         '#define %s_SEED 0x%08xu' % (name.upper(), seed),
         'static const unsigned char %s[%s_LEN] = {' % (name, name.upper())]
        + ['    %s,' % r for r in rows] + ['};'])
    return src, offsets
