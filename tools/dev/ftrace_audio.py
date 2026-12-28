# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Gaps in the sound against long frames in a PS3_FTRACE recording: ftrace_audio.py <file> [first s] [last s] [min ms]

Kind 17 = cellAudio blocks (5.3 ms) the game left empty between two with sound,
kind 18 = the host's audio device about to run dry. A gap counts as "with a
long frame" when it overlaps a frame longer than min ms (default 45), 50 ms
either side; "expected" is the share of the time such windows cover."""
import sys
f = sys.argv[1]
lo = float(sys.argv[2]) if len(sys.argv) > 2 else 0
hi = float(sys.argv[3]) if len(sys.argv) > 3 else 1e9
mn = float(sys.argv[4]) if len(sys.argv) > 4 else 45
fl, holes, dry = [], [], 0
for l in open(f, errors='replace'):
    if l[:2] not in ('8 ', '17', '18'): continue
    p = l.split(); a = float(p[4]) / 1e6; b = float(p[5]) / 1e6
    if a < lo or b > hi: continue
    if p[0] == '8': fl.append(b)
    elif p[0] == '17': holes.append((a, b, int(p[2], 16)))
    else: dry += 1
fl.sort(); holes.sort()
lng = [(x, y) for x, y in zip(fl, fl[1:]) if (y - x) * 1e3 >= mn]
T = fl[-1] - fl[0]
hit = [next(((x, y) for x, y in lng if a < y + .05 and b > x - .05), None) for a, b, n in holes]
cov = 0; e = 0
for x, y in lng:
    x, y = max(x - .05, e), y + .05
    if y > x: cov += y - x; e = y
print('%.0f s, %d frames over %.0f ms; %d gaps in the sound (%.0f ms in all), %d device underruns' % (
    T, len(lng), mn, len(holes), sum(n for *_, n in holes) * 16 / 3, dry))
if holes:
    print('gaps with a long frame: %d of %d (%.0f%%); expected by chance %.0f%%' % (
        sum(h is not None for h in hit), len(holes), 100 * sum(h is not None for h in hit) / len(holes), 100 * cov / T))
for (a, b, n), h in list(zip(holes, hit))[:80]:
    print('%8.2f  %4.0f ms  %s' % (a, n * 16 / 3, 'frame of %.0f ms' % ((h[1] - h[0]) * 1e3) if h else ''))
