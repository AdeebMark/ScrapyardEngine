# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""What two copies see of the same vehicles: lan_compare.py meta/lan_pos_1.txt meta/lan_pos_2.txt [first s] [last s]
Each file: TM_NET_POS (src/online.cpp). For every vehicle the distance between its places in the two copies at the same moment."""
import bisect, sys
def read(p):
    d = {}
    for l in open(p):
        v = l.split()
        if len(v) == 6: d.setdefault(int(v[1]), []).append((int(v[0]) / 1000, *map(float, v[2:])))
    return d
a, b = read(sys.argv[1]), read(sys.argv[2]); t0 = min(x[0][0] for x in a.values()); lo, hi = (float(x) for x in (sys.argv[3:5] + ['0', '1e9'][len(sys.argv[3:5]):]))
for n in sorted(set(a) & set(b)):
    T = [r[0] for r in b[n]]; off = []; way = 0; last = None; health = []
    for r in a[n]:
        if not lo <= r[0] - t0 <= hi: continue
        i = bisect.bisect(T, r[0])
        if not 0 < i < len(T) or T[i] - T[i - 1] > .5: continue
        p, q = b[n][i - 1], b[n][i]; k = (r[0] - p[0]) / (q[0] - p[0]); at = [p[j] + k * (q[j] - p[j]) for j in (1, 2, 3)]
        off.append(sum((r[j + 1] - at[j]) ** 2 for j in range(3)) ** .5); health.append((r[4], q[4]))
        if last: way += sum((r[j] - last[j]) ** 2 for j in (1, 2, 3)) ** .5
        last = r
    if off: s = sorted(off); print('player %d: %d moments, way %.0f, apart: median %.2f, 95%% %.2f, most %.2f; health at the end %.1f / %.1f' % (n, len(s), way, s[len(s) // 2], s[int(len(s) * .95)], s[-1], *health[-1]))
