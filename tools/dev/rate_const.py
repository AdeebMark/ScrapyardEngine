# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Every place that adds, takes off or multiplies by a constant that is the length of a frame at 30 or 60 (0.030-0.0345, 0.016-0.0168) or
the rate itself (30, 60 with --rates): rate_const.py [--rates]. The title wrote some of its clocks with such a number instead of the frame's time.
Finds constants loaded with lis / addi / lfs in one function, in the order of the code. Needs input/EBOOT.elf, meta/uk_xref.json."""
import json, struct, sys
import capstone
d = open('input/EBOOT.elf', 'rb').read(); ph = struct.unpack('>Q', d[0x20:0x28])[0]
segs = [struct.unpack('>IIQQQQQQ', d[ph + 56 * i:ph + 56 * i + 56]) for i in range(struct.unpack('>H', d[0x38:0x3A])[0])]
segs = [(s[3], s[5], s[2]) for s in segs if s[0] == 1]
def rd(a, f):
    for va, n, o in segs:
        if va <= a and a + 4 <= va + n: return struct.unpack_from(f, d, o + a - va)[0]
s16 = lambda v: v - 65536 if v & 0x8000 else v
RATES = '--rates' in sys.argv
frame = lambda v: v is not None and (abs(v) in (30., 60.) if RATES else .030 <= abs(v) <= .0345 or .0160 <= abs(v) <= .0168)
NAME = {(59, 21): 'fadds', (59, 20): 'fsubs', (59, 25): 'fmuls', (63, 21): 'fadd', (63, 20): 'fsub', (63, 25): 'fmul', (59, 29): 'fmadds', (59, 28): 'fmsubs', (59, 31): 'fnmadds', (59, 30): 'fnmsubs', (59, 18): 'fdivs', (63, 0): 'fcmpu'}
x = json.load(open('meta/uk_xref.json'))
for fn in sorted(x):
    a, e = int(fn, 16), int(x[fn]['end'], 16)
    if a >= 0x6B0000: continue
    r, f = {}, {}
    for p in range(a, e, 4):
        w = rd(p, '>I')
        if w is None: break
        op, D, A, B, C, imm = w >> 26, w >> 21 & 31, w >> 16 & 31, w >> 11 & 31, w >> 6 & 31, s16(w & 0xFFFF)
        if op == 15: r[D] = (imm << 16) + (0 if A == 0 else r.get(A, 0)) if A == 0 or A in r else None
        elif op in (14, 12) and A and r.get(A) is not None: r[D] = r[A] + imm
        elif op == 24 and r.get(D) is not None: r[A] = r[D] | (w & 0xFFFF)
        elif op == 48:
            f[D] = None
            if r.get(A) is not None and 0x10000 <= r[A] + imm < 0xF10000: f[D] = rd(r[A] + imm, '>f')
        elif op in (32, 34, 40, 14, 12, 50, 49): (f if op in (50, 49) else r)[D] = None
        elif op in (59, 63):
            k = NAME.get((op, w >> 1 & 31)) or ('fcmpu' if op == 63 and w >> 1 & 1023 == 0 else None)
            if op == 63 and w >> 1 & 1023 == 72: f[D] = f.get(B); continue
            if k:
                used = {'fmuls': (A, C), 'fmul': (A, C)}.get(k, (A, B, C) if k.startswith(('fm', 'fnm')) else (A, B))
                for q in used:
                    if frame(f.get(q)): print('%06X in %s %-7s f%d = %.6g  (f%d, f%d, f%d -> f%d)' % (p, fn[2:], k, q, f[q], A, B, C, D))
            if k != 'fcmpu': f[D] = None
        elif op == 31 and D in r and (w >> 1 & 1023) in (23, 87, 279, 266, 10, 40, 8, 235): r[D] = None
