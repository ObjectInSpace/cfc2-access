"""Compressed text blobs for generated headers (unpacked by src/packed_text.c).

Text transcribed from the games' pictures ships inside dinput8.dll compressed,
so it is not readable in a text editor or a strings dump, and it is smaller.
Each blob is the strings as UTF-8, NUL-separated, compressed with the Windows
Compression API (LZMS, cabinet.dll). The mod unpacks it with the same API, so
neither side needs third-party code. Building therefore needs Windows 8 or
later, as playing does.

pack(name, strings) returns the C source for one blob plus each string's
offset, in wchar_t units, into the unpacked wide buffer, so a table can store
`base + offset`. Identical strings share one copy.
"""

import ctypes

COMPRESS_ALGORITHM_LZMS = 5


def compress(data):
    cab = ctypes.WinDLL('cabinet', use_last_error=True)
    handle = ctypes.c_void_p()
    if not cab.CreateCompressor(COMPRESS_ALGORITHM_LZMS, None, ctypes.byref(handle)):
        raise OSError(ctypes.get_last_error(), 'CreateCompressor failed')
    try:
        cap = len(data) + 65536
        out = ctypes.create_string_buffer(cap)
        size = ctypes.c_size_t()
        ok = cab.Compress(handle, data, ctypes.c_size_t(len(data)), out,
                          ctypes.c_size_t(cap), ctypes.byref(size))
        if not ok:
            raise OSError(ctypes.get_last_error(), 'Compress failed')
        packed = out.raw[:size.value]
    finally:
        cab.CloseCompressor(handle)
    if decompress(packed, len(data)) != data:
        raise SystemExit('compressed text does not round-trip')
    return packed


def decompress(packed, raw_len):
    cab = ctypes.WinDLL('cabinet', use_last_error=True)
    handle = ctypes.c_void_p()
    if not cab.CreateDecompressor(COMPRESS_ALGORITHM_LZMS, None, ctypes.byref(handle)):
        raise OSError(ctypes.get_last_error(), 'CreateDecompressor failed')
    try:
        out = ctypes.create_string_buffer(raw_len)
        size = ctypes.c_size_t()
        if not cab.Decompress(handle, packed, ctypes.c_size_t(len(packed)), out,
                              ctypes.c_size_t(raw_len), ctypes.byref(size)):
            raise OSError(ctypes.get_last_error(), 'Decompress failed')
        return out.raw[:size.value]
    finally:
        cab.CloseDecompressor(handle)


def pack(name, strings):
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
    data = compress(bytes(utf8))
    rows = [', '.join('0x%02x' % b for b in data[i:i + 16]) for i in range(0, len(data), 16)]
    src = '\n'.join(
        ['#define %s_LEN %d' % (name.upper(), len(data)),
         '#define %s_RAW %d' % (name.upper(), len(utf8)),
         '#define %s_WIDE %d' % (name.upper(), wide),
         'static const unsigned char %s[%s_LEN] = {' % (name, name.upper())]
        + ['    %s,' % r for r in rows] + ['};'])
    return src, offsets
