# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""On/off comparison inside one PS3_FTRACE recording: ftrace_ab.py <file>. Record with a switch on =ab
(boot_main.cpp s_ab_table), best on a paused scene: every frame then has the same draws. Prints, for each half,
frames, ms a frame, and ms a frame of RSX thread work, label wait, GPU wait and jobs."""
import sys, bisect
start = 0; win = []; spans = {5: [], 7: [], 12: [], 16: []}; flips = []
for l in open(sys.argv[1], errors='replace'):
    if l[0] == '#' and 'start_us=' in l: start = float(l.split('start_us=')[1].split()[0]) / 1e3
    if l[0] in '#T': continue
    p = l.split(); k = int(p[0]); a, b = float(p[4]) / 1e3, float(p[5]) / 1e3
    if k == 21:
        if a >= start: win.append((a, b, int(p[2], 16)))
    elif k == 9: flips.append(a)
    elif k in spans: spans[k].append((a, b))
flips.sort()
if not win: sys.exit('no switch in this recording (kind 21): was one set to ab?')
tot = {0: [0] * 6, 1: [0] * 6}
def merge(sp):
    out = []
    for x, y in sorted(sp):
        if out and x <= out[-1][1]: out[-1][1] = max(out[-1][1], y)
        else: out.append([x, y])
    return out
def cross(p, q):
    out = []; i = j = 0
    while i < len(p) and j < len(q):
        x, y = max(p[i][0], q[j][0]), min(p[i][1], q[j][1])
        if x < y: out.append((x, y))
        if p[i][1] < q[j][1]: i += 1
        else: j += 1
    return out
drain = merge(spans[7]); waits = cross(drain, merge(spans[5] + spans[12]))   # waits inside the drain, once each
def within(sp, a, b): return sum(max(0, min(y, b) - max(x, a)) for x, y in sp)
for a, b, on in sorted(win):
    n = bisect.bisect(flips, b) - bisect.bisect(flips, a)
    lab, gpu, job = (within(spans[k], a, b) for k in (5, 12, 16))
    row = [n, b - a, within(drain, a, b) - within(waits, a, b), lab, gpu, job]
    tot[on] = [x + y for x, y in zip(tot[on], row)]
    print('on ' if on else 'off', '%6.1f s' % (a / 1e3), n, 'frames', *['%.2f' % (v / max(n, 1)) for v in row[1:]])
print('      frames  ms/frame  rsx-work  label  gpu  jobs')
for on in (0, 1):
    t = tot[on]; print('%-4s %6d  ' % ('on' if on else 'off', t[0]), '  '.join('%.2f' % (v / max(t[0], 1)) for v in t[1:]))
