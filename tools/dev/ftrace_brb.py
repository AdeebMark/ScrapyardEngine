# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""How the sound engine (BRB, SPURS policy module) keeps up in a PS3_FTRACE recording: ftrace_brb.py <file> [first s] [last s]

BRB mixes 512 samples (10.7 ms) per kick, ~94 kicks a second, and does not start
one before the last is done. Prints kicks a second (kind 15 of the brbDriver
thread, ReadyCountStore), gaps in the sound per second (kind 17) and the
policy-module runs (kind 19) of its workload."""
import sys, collections
f = sys.argv[1]; lo = float(sys.argv[2]) if len(sys.argv) > 2 else 0; hi = float(sys.argv[3]) if len(sys.argv) > 3 else 1e9
drv = None; k = collections.Counter(); h = collections.Counter(); hb = 0; pm = collections.defaultdict(list)
for l in open(f, errors='replace'):
    p = l.split()
    if p[0] == 'T' and p[2] == 'brbDriver': drv = p[1]
    if p[0] not in ('15', '17', '19'): continue
    a = float(p[4]) / 1e6; b = float(p[5]) / 1e6
    if a < lo or a > hi: continue
    if p[0] == '15' and p[1] == drv and p[2] == 'f843818d': k[int(a)] += 1
    elif p[0] == '17': h[int(a)] += 1; hb += int(p[2], 16)
    elif p[0] == '19': pm[int(p[2], 16)].append(((b - a) * 1e3, int(p[3], 16), int(p[1])))
ts = sorted(k)[1:-1]; v = sorted(k[t] for t in ts)
if v: print('kicks a second: median %d, lowest %d, seconds under 85: %d of %d' % (v[len(v) // 2], v[0], sum(x < 85 for x in v), len(v)))
print('gaps in the sound: %d (%.0f ms)' % (sum(h.values()), hb * 16 / 3))
for w, r in sorted(pm.items()):
    d = sorted(x[0] for x in r)
    print('wid %d: %d runs, mean %.2f ms, p90 %.2f, p99 %.2f, max %.1f, no polls %d, slots %s' % (w, len(d), sum(d) / len(d),
        d[int(len(d) * .9)], d[int(len(d) * .99)], d[-1], sum(x[1] == 0 for x in r), dict(collections.Counter(x[2] for x in r))))
print(' '.join('%d:%d%s' % (t, k[t], '*%d' % h[t] if h[t] else '') for t in ts))
