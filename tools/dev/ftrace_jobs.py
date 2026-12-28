# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Time per JobQueue job binary in a PS3_FTRACE recording: ftrace_jobs.py <file> [first s] [last s]
Columns: jobs a frame, median and mean us a job, ms a frame. Compare builds by the median:
fps moves with the scene and in 60 Hz steps."""
import collections, statistics, sys
lo = float(sys.argv[2]) * 1e6 if len(sys.argv) > 2 else 0
hi = float(sys.argv[3]) * 1e6 if len(sys.argv) > 3 else 1e18
j = collections.defaultdict(list); n = 0
for l in open(sys.argv[1], errors='replace'):
    p = l.split()
    if l[0] in '#T' or not lo <= float(p[4]) <= hi: continue
    if p[0] == '9': n += 1
    if p[0] == '16': j[p[2]].append(float(p[5]) - float(p[4]))
print('%d frames' % n)
for k, v in sorted(j.items(), key=lambda x: -sum(x[1])):
    print('%-10s %7.1f %8.0f %8.0f %7.2f' % (k, len(v) / n, statistics.median(v), sum(v) / len(v), sum(v) / 1e3 / n))
print('total %.1f ms a frame' % (sum(map(sum, j.values())) / 1e3 / n))
