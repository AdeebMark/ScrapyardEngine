# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Every branch to an address of the UK program, and every word that holds it (function descriptors): who_calls.py 002E8780"""
import json, struct, sys, bisect
sys.path.insert(0, 'tools/dev'); t = int(sys.argv[1], 16); sys.argv = ['x']
import rate_scan as r
ks = sorted(int(k, 16) for k in json.load(open('meta/uk_xref.json'))); fn = lambda a: ks[bisect.bisect_right(ks, a) - 1]
for va, n, o in r.segs:
    for i in range(0, n - 3, 4):
        w = struct.unpack_from('>I', r.d, o + i)[0]; a = va + i
        if a < 0xC7BD3C and w >> 26 == 18 and ((w & 0x3FFFFFC) - ((w & 0x2000000) << 1) + (0 if w & 2 else a)) & 0xffffffff == t: print('%06X in %06X %s' % (a, fn(a), 'bl' if w & 1 else 'b'))
        if w == t: print('%06X holds it' % a)
