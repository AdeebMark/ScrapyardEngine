# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Where the slow frames of a long PS3_FTRACE recording come from: ftrace_dips.py <file> [first s] [last s]

Groups frames (flip request to flip request) by length and prints, per group,
the mean of: RSX thread waiting on a label, RSX thread in the GPU fence, the
rest of its drain time (its own CPU work), JobQueue jobs, and the main and
SpuPostFX waits. Then the slowest seconds."""
import bisect, collections, sys
f = sys.argv[1]; lo = float(sys.argv[2]) * 1e3 if len(sys.argv) > 2 else 0
hi = float(sys.argv[3]) * 1e3 if len(sys.argv) > 3 else 1e18
iv = collections.defaultdict(list); names = {}; fl = []; raw = []
for l in open(f, errors='replace'):
    if l[0] == '#': continue
    p = l.split()
    if p[0] == 'T': names[int(p[1])] = ' '.join(p[2:]); continue
    k = int(p[0]); a = float(p[4]) / 1e3; b = float(p[5]) / 1e3
    if k == 9: fl.append(a); continue
    if k in (5, 7, 12, 16): iv[k].append((a, b))
    if k in (1, 2, 15): raw.append((int(p[1]), k, p[2], p[3], a, b))
for w, k, a, b, t0, t1 in raw:
    n = names.get(w)
    if n in ('main', 'SpuPostFX'): iv[(n, k, b if k == 2 else a + '/' + b)].append((t0, t1))
fl = sorted(x for x in fl if lo <= x <= hi); N = len(fl) - 1
def per_frame(v):
    """Union length of the intervals inside each frame."""
    out = [0.0] * N; e = -1.0
    for a, b in sorted(v):
        a = max(a, e)
        if b <= a: continue
        e = b
        i = max(0, bisect.bisect_right(fl, a) - 1)
        while i < N and fl[i] < b:
            out[i] += max(0.0, min(b, fl[i + 1]) - max(a, fl[i])); i += 1
    return out
d = [y - x for x, y in zip(fl, fl[1:])]
c = {k: per_frame(v) for k, v in iv.items()}
for k in (5, 7, 12, 16): c.setdefault(k, [0.0] * N)
work = [max(0.0, x - y - z) for x, y, z in zip(c[7], c[5], c[12])]
wsum = [0.0] * N
for a, b in iv[16]:
    i = bisect.bisect_right(fl, a) - 1
    if 0 <= i < N: wsum[i] += b - a
print('frames %d, mean %.1f ms' % (N, sum(d) / N))
print('%-10s %6s %7s | %8s %7s %7s | %8s %8s' % ('frame ms', 'count', 'time %', 'rsx work', 'label', 'gpu', 'jobs on', 'jobs sum'))
edges = [0, 30, 36, 42, 50, 60, 80, 1e9]; T = sum(d)
wk = sorted((k for k in c if isinstance(k, tuple)), key=lambda k: -sum(c[k]))[:9]
rows = []
for x, y in zip(edges, edges[1:]):
    s = [i for i in range(N) if x <= d[i] < y]
    if not s: continue
    m = lambda v: sum(v[i] for i in s) / len(s)
    print('%4.0f-%-5s %6d %6.1f%% | %8.1f %7.1f %7.1f | %8.1f %8.1f' % (x, '%.0f' % y if y < 1e8 else 'up', len(s), 100 * sum(d[i] for i in s) / T, m(work), m(c[5]), m(c[12]), m(c[16]), m(wsum)))
    rows.append(('%.0f+' % x, [m(c[k]) for k in wk]))
print('\nPPU waits (ms a frame) by frame length'); print(' ' * 34 + ' '.join('%6s' % r[0] for r in rows))
for j, k in enumerate(wk): print('%-34s' % ('%s k%d %s' % k)[:34] + ' '.join('%6.1f' % r[1][j] for r in rows))
print('\nslowest seconds: t(s) frames | rsx work, label, gpu, jobs sum per frame')
sec = collections.defaultdict(list)
for i in range(N): sec[int(fl[i] / 1000)].append(i)
for t, s in sorted(sec.items(), key=lambda kv: len(kv[1]))[:14]:
    m = lambda v: sum(v[i] for i in s) / len(s)
    print('%5d %3d | %6.1f %6.1f %6.1f %7.1f  (frame no %d)' % (t, len(s), m(work), m(c[5]), m(c[12]), m(wsum), s[0]))
