# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Single long frames in a PS3_FTRACE recording: ftrace_hitches.py <file> [first s] [last s] [min ms]

ftrace_dips.py averages groups; this lists each gap between two presented
frames (kind 10, or the RSX reaching a flip, kind 8, when none is recorded) longer than min ms (default 45) with what the RSX thread did
in it: own work, label wait, GPU fence wait; the JobQueue time, and the longest
PPU spans that cover it. Clusters (gaps under 1 s apart) are separated."""
import bisect, collections, sys
f = sys.argv[1]
lo = float(sys.argv[2]) * 1e3 if len(sys.argv) > 2 else 0
hi = float(sys.argv[3]) * 1e3 if len(sys.argv) > 3 else 1e18
mn = float(sys.argv[4]) if len(sys.argv) > 4 else 45
iv = collections.defaultdict(list); names = {}; pr = []; fx = []; rq = []; ppu = []
for l in open(f, errors='replace'):
    if l[0] == '#': print(l.strip()); continue
    p = l.split()
    if p[0] == 'T': names[int(p[1])] = ' '.join(p[2:]); continue
    k = int(p[0]); a = float(p[4]) / 1e3; b = float(p[5]) / 1e3
    if b < lo or a > hi: continue
    if k == 10: pr.append(b)
    elif k == 8: fx.append(b)
    elif k == 9: rq.append(a)
    elif k in (5, 7, 12, 16): iv[k].append((a, b, p[2]))
    elif k in (1, 2, 15) and b - a > 8: ppu.append((a, b, int(p[1]), k, p[2], p[3]))
pr = sorted(pr or fx); rq.sort()
for v in iv.values(): v.sort()
starts = {k: [x[0] for x in v] for k, v in iv.items()}
def cover(k, x, y):
    """(union, sum, longest) of kind k's spans inside x..y"""
    v = iv[k]; i = bisect.bisect_left(starts.get(k, []), x - 6000); e = x; u = s = g = 0
    while i < len(v) and v[i][0] < y:
        a, b = max(v[i][0], x), min(v[i][1], y)
        if b > a:
            s += b - a; g = max(g, b - a)
            if b > e: u += b - max(a, e); e = b
        i += 1
    return u, s, g
d = [(y - x, x, y) for x, y in zip(pr, pr[1:])]
print('presents %d, mean %.1f ms; over 40: %d, 45: %d, 60: %d, 80: %d, 120: %d' % (
    len(pr), sum(x[0] for x in d) / max(1, len(d)), *[sum(x[0] > t for x in d) for t in (40, 45, 60, 80, 120)]))
print('    t(s)     ms |   work  label    gpu | jobs on  jobs sum  longest | req | longest PPU spans')
last = -1e9
for ms, x, y in d:
    if ms < mn: continue
    if x - last > 1000: print('--')
    last = y
    dr, lb, gp, jb = (cover(k, x, y) for k in (7, 5, 12, 16))
    n = bisect.bisect(rq, y) - bisect.bisect(rq, x)
    sp = sorted(((min(b, y) - max(a, x), w, k, c, e) for a, b, w, k, c, e in ppu if a < y and b > x
                 and names.get(w) in ('main', 'SpuPostFX')), reverse=True)[:3]
    print('%8.2f %6.1f | %6.1f %6.1f %6.1f | %7.1f %9.1f %8.1f | %3d | %s' % (x / 1e3, ms, max(0, dr[0] - lb[0] - gp[0]),
        lb[0], gp[0], jb[0], jb[1], jb[2], n, '; '.join('%s %.0f k%d %s/%s' % (names[w], q, k, c, e) for q, w, k, c, e in sp)))
