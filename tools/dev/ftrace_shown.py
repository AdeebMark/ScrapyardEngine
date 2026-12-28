# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""How evenly frames reach the screen: ftrace_shown.py <PS3_FTRACE file> ...
For the moments a frame was finished (the RSX at its flip, kind 8) and shown (after Present, kind 10): frames a second, the
slowest hundredth as a rate (1% low, worked out as the performance display does), gaps under 3 ms (a frame nobody can see) and
gaps over 1.5 times the median. With LD_SHOW_AT_FLIP=ab (kind 21, who 77) old and new way are listed apart. Several files
are read at the same time."""
import sys
from concurrent.futures import ProcessPoolExecutor
def read(f):
    fin, shown, sw = [], [], []
    for l in open(f, errors='replace'):
        if l.startswith(('8 ', '10 ', '21 ')):
            p = l.split(); t = float(p[5]) / 1e3
            if p[0] == '8': fin.append(t)
            elif p[0] == '10': shown.append(t)
            elif p[1] == '77': sw.append((t, int(p[2], 16)))
    return f, sorted(fin), sorted(shown), sorted(sw)
def line(name, gaps):
    if len(gaps) < 100: return '  %-16s too few frames' % name
    s = sorted(gaps, reverse=True); n = max(1, len(s) // 100); med = s[len(s) // 2]
    return '  %-16s %5d frames  avg %4.0f  1%% low %3.0f  longest %5.1f ms  under 3 ms %4.1f%%  over 1.5x median %4.1f%%' % (
        name, len(s), 1e3 * len(s) / sum(s), 1e3 * n / sum(s[:n]), s[0], 100 * sum(x < 3 for x in s) / len(s), 100 * sum(x > 1.5 * med for x in s) / len(s))
def gaps(t, wins): return [b - a for x, y in wins for q in [[v for v in t if x <= v < y]] for a, b in zip(q, q[1:])]
def report(f):
    f, fin, shown, sw = read(f); out = [f]
    if sw:
        ends = [t for t, _ in sw[1:]] + [shown[-1]]
        for on in (0, 1):
            w = [(t + 100, e - 20) for (t, o), e in zip(sw, ends) if o == on]
            out += [' at the flip' if on else ' old way', line('finished', gaps(fin, w)), line('shown', gaps(shown, w))]
    else: out += [line('finished', gaps(fin, [(0, 1e12)])), line('shown', gaps(shown, [(0, 1e12)]))]
    return '\n'.join(out)
if __name__ == '__main__':
    with ProcessPoolExecutor(min(4, len(sys.argv) - 1 or 1)) as ex:
        for r in ex.map(report, sys.argv[1:]): print(r)
