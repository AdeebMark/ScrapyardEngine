# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""The ways of the vehicles in a .syreplay (src/replay_file.cpp): replay_way.py FILE -> [(mine, [(t, x, y, z)])]"""
import array, ctypes, struct, sys

def ways(path):
    d = open(path, 'rb').read(); at = d.index(b'\n\n') + 2; packed, size, _ = struct.unpack_from('<3I', d, at)
    cab = ctypes.WinDLL('cabinet'); h = ctypes.c_void_p(); got = ctypes.c_size_t(); out = ctypes.create_string_buffer(size)
    assert cab.CreateDecompressor(5, None, ctypes.byref(h))
    ok = cab.Decompress(h, d[at + 12:], ctypes.c_size_t(packed), out, ctypes.c_size_t(size), ctypes.byref(got)); cab.CloseDecompressor(h); assert ok and got.value == size
    b, p, res = out.raw, 8 + 4 + 16 * 0x54, []
    used = [k for k in range(56) if (k < 24 and k % 4 != 3) or 24 <= k < 32 or (48 <= k and k % 4 != 3)]
    def column(q, n):
        v, was = [], 0
        for a, c, e, g in zip(b[q:q + n], b[q + n:q + 2 * n], b[q + 2 * n:q + 3 * n], b[q + 3 * n:q + 4 * n]):
            z = a | c << 8 | e << 16 | g << 24; was = (was + (z >> 1 ^ -(z & 1))) & 0xFFFFFFFF; v.append(was - (was >> 31 << 32))
        return v
    for _ in range(16):
        n, = struct.unpack_from('<I', b, p); p += 4
        if not n: continue
        mine = b[p + 4]; p += 4 + 1 + 16; t = column(p, n); first = p + 8 * n
        xyz = [column(first + 4 * n * used.index(k), n) for k in (12, 13, 14)]; p = first + 4 * n * len(used)
        res.append((bool(mine), [(a / 20000, x / 1024, y / 1024, z / 1024) for a, x, y, z in zip(t, *xyz)]))
    return res
