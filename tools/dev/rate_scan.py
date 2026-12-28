# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Looks through the UK game program for values that are changed once a frame without the frame's time.

rate_scan.py [first address] [last address]        -> meta/rate_scan.txt, a summary on the screen

The title measures each frame (seconds, a double at 0x017B0DF0) and most code uses it. Where a stored number is
made from itself and constants alone, x = x + c, x = x * c, x = x + (target - x) * c, or a counter goes by one,
that happens twice as often at 60 frames a second as at 30. This follows the registers through each function in a
straight line and lists such stores. A candidate is not a fault: the code may run on an event or in a fixed step.
Kinds: step x+-c, keep x*c, share x+(y-x)*c, count integer +-n; '?' = other values are mixed in.
Needs input/EBOOT.elf and meta/uk_xref.json (tools/dev/xref.py)."""
import json, struct, sys, collections
DT = 0x017B0DF0; NOW = 0x017B0CF0
SMOOTH = (0x62D810, 0x62D860)         # a share of the way or at least a step, once a call; the second for angles
d = open('input/EBOOT.elf', 'rb').read(); ph = struct.unpack('>Q', d[0x20:0x28])[0]
segs = [struct.unpack('>IIQQQQQQ', d[ph + 56 * i:ph + 56 * i + 56]) for i in range(struct.unpack('>H', d[0x38:0x3A])[0])]
segs = [(s[3], s[5], s[2]) for s in segs if s[0] == 1]
def rd(a, f):
    for va, n, o in segs:
        if va <= a and a + struct.calcsize(f) <= va + n: return struct.unpack_from(f, d, o + a - va)[0]
s16 = lambda v: v - 65536 if v & 0x8000 else v
def scan(start, end):
    G = {}; F = {}; out = []; uid = [0]
    def fresh(k): uid[0] += 1; return (k, uid[0])
    for i in range(3, 11): G[i] = ('arg', i)
    for i in range(1, 14): F[i] = {('arg', i)}
    ver = collections.Counter()
    def addr(ra, off):
        b = G.get(ra, ('r', ra)) if ra else ('n', 0)
        return ('n', (b[1] + off) & 0xffffffff) if b[0] == 'n' else ('m', b, off)
    run = {}; cmp = {}                                                                    # timers: +1 / -1 a frame's time, what they are compared with
    a = start
    while a < end:
        w = rd(a, '>I')
        if w is None: break
        op = w >> 26; D = w >> 21 & 31; A = w >> 16 & 31; B = w >> 11 & 31; C = w >> 6 & 31; im = s16(w & 0xffff); x = w >> 1 & 0x3ff
        fv = lambda n: F.get(n, {('u', n)})
        if op == 15: g = G.get(A); G[D] = ('n', (im << 16) & 0xffffffff) if A == 0 else ('n', (g[1] + (im << 16)) & 0xffffffff) if g and g[0] == 'n' else fresh('g')
        elif op in (14, 12, 13):
            g = G.get(A, ('r', A)) if (A or op != 14) else ('n', 0)
            if g[0] == 'n': G[D] = ('n', (g[1] + im) & 0xffffffff)
            elif g[0] == 'load': G[D] = ('inc', g[1], im)
            elif g[0] == 'off': G[D] = ('off', g[1], g[2] + im)
            else: G[D] = ('off', g, im)
        elif op == 24 and (w & 0xffff) == 0: G[A] = G.get(D, ('r', D))                       # mr by ori
        elif op == 24: g = G.get(D); G[A] = ('n', g[1] | (w & 0xffff)) if g and g[0] == 'n' else fresh('g')
        elif op == 31 and x == 444 and D == B: G[A] = G.get(D, ('r', D))                     # mr by or
        elif op in (32, 40, 34, 42): t = addr(A, im); G[D] = ('load', t)
        elif op == 58: t = addr(A, im & ~3); G[D] = ('load', t)
        elif op in (48, 50):
            t = addr(A, im)
            if t[0] == 'n':
                if DT <= t[1] < DT + 8 or op == 48 and t[1] in (0x17B0D08, 0x17B0D14): F[D] = {'dt'}          # seconds; or ticks * a tick's length
                elif op == 50 and t[1] == NOW: F[D] = {('now', NOW)}
                else:
                    v = rd(t[1], '>f' if op == 48 else '>d') if t[1] < 0xED0000 else None
                    F[D] = {('c', v)} if v is not None else {t}
            else: F[D] = {t}
        elif op in (36, 44, 38):
            t = addr(A, im); g = G.get(D)
            if g and g[0] == 'inc' and g[1] == t and g[2]: out.append((a, 'count', g[2], t, set()))
        elif op in (52, 54):
            t = addr(A, im); s = fv(D); stack = t[0] == 'm' and t[1] == ('r', 1)
            if not stack:
                if ('now', NOW) in s and ('op', 'add') in s: out.append((a, 'moment', [q[1] for q in s if q[0] == 'c'], t, {q for q in s if q[0] not in ('c', 'op', 'now')}))
                if t in s and 'dt' in s: run[t[2] if t[0] == 'm' else t] = 'down' if ('op', 'sub') in s else 'up'
                elif (t[2] if t[0] == 'm' else t) in run and t not in s: out.append((a, 'reload' if run[t[2] if t[0] == 'm' else t] == 'down' else 'restart', [q[1] for q in s if q[0] == 'c'], t, {q for q in s if q[0] not in ('c', 'op')}))
            if t in s and 'dt' not in s:
                cs = [q[1] for q in s if q[0] == 'c']; rest = {q for q in s if q != t and q[0] not in ('c', 'op')}; ops = {q[1] for q in s if q[0] == 'op'}
                if cs: out.append((a, ('share' if 'mul' in ops and 'add' in ops and rest else 'keep' if 'mul' in ops and 'add' not in ops else 'step' if 'mul' not in ops else 'share') + ('?' if len(rest) > 1 else ''), cs, t, rest))
        elif op in (59, 63):
            x5 = w >> 1 & 31
            if x5 in (18, 20, 21, 25, 28, 29, 30, 31) and not (op == 63 and x5 < 18):
                if x5 == 25: F[D] = fv(A) | fv(C) | {('op', 'mul')}
                elif x5 == 18: F[D] = fv(A) | fv(B) | {('op', 'mul')}
                elif x5 in (20, 21): F[D] = fv(A) | fv(B) | {('op', 'add')} | ({('op', 'sub')} if x5 == 20 else set())
                else: F[D] = fv(A) | fv(B) | fv(C) | {('op', 'mul'), ('op', 'add')}
            elif op == 63 and x5 == 23: F[D] = fv(B) | fv(C)
            elif op == 63 and x in (12, 72, 40, 264, 136): F[D] = set(fv(B))
            elif op == 63 and x in (0, 32):
                for n, m in ((A, B), (B, A)):                                                  # a time that goes up, and what it is compared with
                    v = fv(n); k = [q for q in v if isinstance(q, tuple) and q[0] in ('m', 'n')]
                    if 'dt' in v and k and ('op', 'sub') not in v and ('op', 'mul') not in v and 'dt' not in fv(m): out.append((a, 'until', [m] + [q[1] for q in fv(m) if q[0] == 'c'], k[0], {q for q in fv(m) if q[0] != 'c'}))
            else: F[D] = {fresh('f')}
        elif op == 18 and w & 1:
            to = ((w & 0x3FFFFFC) - ((w & 0x2000000) << 1) + (0 if w & 2 else a)) & 0xffffffff
            if to in SMOOTH:                                                                      # value, target, share of the way, least step
                k = [fv(3), fv(4)]; what = ['time' if 'dt' in s else 'const' if all(q[0] in ('c', 'op') for q in s) else 'other' for s in k]
                out.append((a, 'smooth', [what[0]] + [q[1] for q in k[0] if q[0] == 'c'] + [what[1]] + [q[1] for q in k[1] if q[0] == 'c'], ('n', to), {q for s in k for q in s if q != 'dt' and q[0] not in ('c', 'op')}))
            for i in [0] + list(range(3, 13)): G[i] = fresh('ret')
            for i in range(0, 14): F[i] = {fresh('ret')}
        elif op == 19 and w & 1:
            for i in [0] + list(range(3, 13)): G[i] = fresh('ret')
            for i in range(0, 14): F[i] = {fresh('ret')}
        elif op in (31,) and x not in (0, 32, 151, 183, 215, 247, 407, 439, 149, 181, 662, 663, 695, 727, 759, 231, 487):
            if x in (535, 567, 599, 631): F[D] = {fresh('fx')}
            elif x in (24, 28, 60, 124, 284, 316, 412, 476, 444, 536, 792, 824, 922, 954, 986, 26, 27, 539, 794, 413): G[A] = fresh('g')
            else: G[D] = fresh('g')
        elif op in (20, 21, 23, 30, 25, 26, 27, 28, 29): G[A] = fresh('g')
        elif op in (7, 8, 33, 35, 41, 43): G[D] = fresh('g')
        a += 4
    return out
if __name__ == '__main__':
    x = json.load(open('meta/uk_xref.json')); lo = int(sys.argv[1], 16) if len(sys.argv) > 1 else 0x10000; hi = int(sys.argv[2], 16) if len(sys.argv) > 2 else 0x6B0000
    kinds = collections.Counter(); fn = 0
    with open('meta/rate_scan.txt', 'w') as o:
        for k in sorted(x):
            s = int(k, 16)
            if not lo <= s < hi: continue
            for a, kind, c, t, rest in scan(s, int(x[k]['end'], 16)):
                kinds[kind] += 1; where = hex(t[1]) if t[0] == 'n' else '%s+0x%X' % ('/'.join(map(str, t[1][:2])) if t[1][0] != 'load' else 'ptr', t[2])
                o.write('%06X in %06X %-7s %-34s %s%s\n' % (a, s, kind, c if isinstance(c, int) else ' '.join(v if isinstance(v, str) else '%.5g' % v for v in c), where, '  with ' + str(len(rest)) + ' other' if rest else ''))
    print(dict(kinds))
