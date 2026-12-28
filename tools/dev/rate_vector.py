# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Places that take a share of the way with vector instructions: old * (1 - s) + target * s, s the same in all four parts.
Prints where 1 - s is made, the register s is in, and where s came from (a constant, the title's memory or a float worked out before); and where a vector
of memory is made longer or shorter by such a factor and put back ("put back at").
rate_vector.py [from-to]     Read the code before correcting one (kind vshare in tools/rate_places_uk.txt): a mix by time or by distance looks the same."""
import json, struct, sys
src = open('tools/dev/rate_const.py').read(); exec(src[src.index("d = open"):src.index("RATES")])
lo, hi = (int(v, 16) for v in (sys.argv[1] if len(sys.argv) > 1 else '60000-350000').split('-'))
x = json.load(open('meta/uk_xref.json'))
for fn in sorted(x, key=lambda k: int(k, 16)):
    a, e = int(fn, 16), int(x[fn]['end'], 16)
    if not lo <= a < hi: continue
    r = {}; f = {}; v = {}; st = {}; seen = []; n = {}
    def mem(A, i):
        b = r.get(A)
        if A == 1: return st.get(i, 'stack+%X' % i)
        if isinstance(b, int):
            c = rd(b + i & 0xFFFFFFFF, '>f') if b + i & 0xFFFFFFFF < 0xED0000 else None
            return '%.5g' % c if c is not None else 'at %X' % (b + i & 0xFFFFFFFF)
        return '%s+%X' % (b or 'r%d' % A, i & 0xFFFFFFFF)
    for p in range(a, e, 4):
        w = rd(p, '>I')
        if w is None: break
        op, D, A, B, C = w >> 26, w >> 21 & 31, w >> 16 & 31, w >> 11 & 31, w >> 6 & 31; i = s16(w & 0xFFFF); xo = w >> 1 & 1023
        if op == 15: r[D] = ((r[A] if isinstance(r.get(A), int) else 0) if A else 0) + (i << 16) & 0xFFFFFFFF
        elif op in (12, 14): r[D] = i if op == 14 and not A else ('sp', i) if A == 1 else r[A] + i & 0xFFFFFFFF if isinstance(r.get(A), int) else ('sp', r[A][1] + i) if isinstance(r.get(A), tuple) else '%s+%X' % (r.get(A) or 'r%d' % A, i & 0xFFFFFFFF)
        elif op == 24: r[A] = r.get(D) or 'r%d' % D
        elif op in (32, 33, 34, 40, 58): r[D] = 'p%X' % (p & 0xFFFF)
        elif op == 48: f[D] = mem(A, i)
        elif op == 52 and A == 1: st[i] = f.get(D, 'f%d' % D)
        elif op in (59, 63): f[D] = f.get(B, '?') if op == 63 and xo == 72 else 'worked out at %06X' % p
        elif op == 31 and xo in (103, 519, 71, 7, 359, 39):                      # lvx, lvlx, lvewx ...: a place that A and B make
            here = (A, B, n.get(A, 0), n.get(B, 0)); q = [r.get(y) if y and y != 1 else ('sp', 0) if y == 1 else 0 for y in (A, B)]
            if any(isinstance(y, tuple) for y in q): o = sum(y[1] if isinstance(y, tuple) else y if isinstance(y, int) else 0 for y in q); v[D] = ('m', st.get(o, 'stack+%X' % o))
            elif all(isinstance(y, int) for y in q): o = sum(q) & 0xFFFFFFFF; c = rd(o, '>f') if o < 0xED0000 else None; v[D] = ('m', '%.5g' % c if c is not None else 'at %X' % o)
            else: v[D] = ('m', ' + '.join('%X' % y if isinstance(y, int) else str(y) for y in q if y))
            if xo == 103 and v.get(D): v[D] = v[D] + (here,)
        elif op == 31 and xo == 231:
            if v.get(D) and v[D][0] == 'back' and v[D][2] == (A, B, n.get(A, 0), n.get(B, 0)): seen.append((v[D][3], D, 'put back at %06X, by %s' % (p, v[D][1])))
        elif op == 31 and xo in (444,): r[A] = None
        elif op == 4:
            k = w & 0x7FF
            if k == 652: v[D] = ('s', v[B][1]) if v.get(B) else None             # vspltw
            elif k == 908: v[D] = ('i', '%d' % ((A ^ 16) - 16))                   # vspltisw
            elif k == 842: v[D] = ('s', '%.5g' % (int(v[B][1]) / (1 << A))) if v.get(B) and v[B][0] == 'i' else None
            elif k == 74:
                g, h = v.get(A), v.get(B)
                if g and h and g[1] == '1' and h[0] in 'sm' and h[1] != '1': seen.append((p, B, h[1]))
                v[D] = None
            elif k & 63 == 46:                                                    # vmaddfp D = A * C + B: a vector of memory that is added to or shortened, and put back
                z = [v.get(y) for y in (A, C, B)]; s = next((q for q in z[:2] if q and q[0] == 's'), None); old = next((q for q in (z[2], z[0], z[1]) if q and q[0] == 'm' and len(q) > 2), None)
                v[D] = ('back', s[1], old[2], p) if s and old and s[1] != '1' else None
            else: v[D] = None
        if op in (12, 14, 15, 32, 33, 34, 40, 58): n[D] = n.get(D, 0) + 1
        if op in (24, 25, 26, 28) or op == 31 and xo in (28, 444, 476, 60): n[A] = n.get(A, 0) + 1
        elif op == 31 and xo in (10, 266, 40, 8, 23, 87, 279, 235, 339, 104): n[D] = n.get(D, 0) + 1
        if op == 18 and w & 1:
            for q in [0] + list(range(3, 13)): r.pop(q, None)
            for q in range(14): f.pop(q, None)
            for q in range(20): v.pop(q, None)
    for p, B, s in seen: print('%06X in %06X  v%-2d  %s' % (p, a, B, s))
