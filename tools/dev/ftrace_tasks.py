# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md.
"""The physics' tasks (SPURS tasks, kind 22) in a PS3_FTRACE recording: ftrace_tasks.py <file> [min ms, 15]

Image 3 and 5 are Havok's. How long they were on, how much processor time they had of it (at 4.2 GHz), and each long one. Several long ones that end
together are waiting for one another: see SPU_LLAR_SLEEP."""
import collections, sys
least = float(sys.argv[2]) if len(sys.argv) > 2 else 15
c = collections.defaultdict(list)
for l in open(sys.argv[1], errors='replace'):
    p = l.split()
    if p and p[0] == '22': c[p[2]].append((float(p[4]) / 1e6, (float(p[5]) - float(p[4])) / 1e3, int(p[3], 16) / 4200, p[1]))
for i, v in sorted(c.items()):
    print('image %s: %d tasks, %.2f ms each, %.2f of it on a processor; longest %.1f ms, %d over %g ms' % (
        i, len(v), sum(x[1] for x in v) / len(v), sum(x[2] for x in v) / len(v), max(x[1] for x in v), sum(x[1] > least for x in v), least))
for s, ms, cpu, t, i in sorted((*x, i) for i, v in c.items() for x in v if x[1] > least): print('  %8.3f s  image %s task %s: %.1f ms, had %.1f' % (s, i, t, ms, cpu))
