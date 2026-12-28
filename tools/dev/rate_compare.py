# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Drives of rate_drive.py side by side: rate_compare.py <tag at 30> <tag> [tag ...]   (needs numpy)
Per test, from the moment the car moves off or fires: speed, way, heading (degrees turned) and slip (degrees between heading and way)."""
import sys
import numpy as np
sys.path.insert(0, 'tools/dev'); sys.argv, ARGS = ['x', 'none', '30'], sys.argv[1:]
import ast
SRC = open('tools/dev/rate_drive.py').read(); NS = {'os': __import__('os')}
exec(SRC[SRC.index('GAS, FULL'):SRC.index('def pad(')], NS)
CAR, BODY, R = 0xF1B0 // 4, 0x200 // 4, (32 + 0xF1B0 + 0x200) // 4
def load(tag, target=False):
    a = np.fromfile('meta/%s_cars.bin' % tag, dtype='<u4').reshape(-1, R); a = a[(a[:, 5] == 1) != target]
    w = a[:, 8:].copy().byteswap(); return a[:, 1] / 1e5, w, w.view('<f4')
def player(tag): a = np.fromfile('meta/%s_cars.bin' % tag, dtype='<u4').reshape(-1, R); return int(a[a[:, 5] == 1][0, 2]) - 0x5A20
def tests(tag, target=False):
    """{name: (seconds since the first step after standing, words, floats)}"""
    t, w, f = load(tag, target); out = {}; at = 0.
    for n, st in NS['TESTS'].items():
        end = at + 1 + sum(s for s, _ in st); m = (t >= at + 1) & (t < end); out[n] = (t[m] - at - 1, w[m], f[m]); at = end
    return out
def motion(t, f):
    b = f[:, CAR:].astype('f8'); v = b[:, 0x1B0 // 4:0x1B0 // 4 + 2]; p = b[:, 0x140 // 4:0x140 // 4 + 2]
    sp = np.hypot(*v.T); fw = b[:, 0x100 // 4:0x100 // 4 + 2]; h = np.unwrap(np.arctan2(fw[:, 0], fw[:, 1])); c = np.unwrap(np.arctan2(-v[:, 1], v[:, 0]))
    return sp, np.concatenate([[0], np.cumsum(np.hypot(*np.diff(p, axis=0).T))]), np.degrees(h - h[0]), v
if __name__ == '__main__':
    TT = {g: tests(g, True) for g in ARGS}
    base = lambda n: n.rstrip('0123456789')
    for n in NS['TESTS']:                                          # the target's health
        if base(n) not in NS['SHOOT']: continue
        print('==', n)
        for g in ARGS:
            t, w, f = TT[g][n]; h = f[:, 0x608 // 4].astype('f8'); d = np.diff(h); k = np.flatnonzero(abs(d) > 1e-4)
            print('  %-8s %3d hits, damage %.2f; first at %s  %s' % (g, len(k), h[0] - h[-1], '%.2f s' % t[k[0] + 1] if len(k) else '-', ' '.join('%.2f:%.2f' % (t[i + 1], -d[i]) for i in k) if len(k) < 16 else ''))
            if base(n) in ('slot', 'hold', 'tap', 'spec', 'alt', 'charge', 'ram', 'altram', 'load'):                              # the player's shots of this test, from the moment the button goes down
                at = 0.
                for m, st in NS['TESTS'].items():
                    if m == n: break
                    at += 1 + sum(s for s, _ in st)
                S = [l.split() for l in open('meta/%s_shots.txt' % g)]; S = [(int(l[0]) / 1e5 - at - 1, l[1], l[3]) for l in S if int(l[2], 16) == player(g)]; S = [s for s in S if -.05 < s[0] < sum(s for s, _ in NS['TESTS'][n]) - .02]
                print('           shots', len(S), ' '.join('%.2f:%s/%s' % s for s in S[:14]))
    T = {g: tests(g) for g in ARGS}; print('tags', *ARGS)
    for n in NS['TESTS']:
        if base(n) in NS['SHOOT']: continue
        print('==', n)
        M = {g: motion(T[g][n][0], T[g][n][2]) for g in ARGS}; start = {}
        for g in ARGS:                                        # the clock starts when the car does: 2 units a second
            i = int(np.argmax(M[g][0] > 2)); start[g] = 0. if base(n) == 'jump' else T[g][n][0][i] - (M[g][0][i] - 2) / 50
        if base(n) in ('jump', 'leap'): print('highest', ' '.join('%.1f' % (T[g][n][2][:, CAR + 0x148 // 4].max() - T[g][n][2][-1, CAR + 0x148 // 4]) for g in ARGS))
        for s in np.arange(.5, sum(x for x, _ in NS['TESTS'][n]), .5):
            row = ['%4.1f s' % s]
            for k, name in ((0, 'speed'), (1, 'way'), (2, 'heading')):
                row.append(name + ' ' + ' '.join('%7.1f' % np.interp(s + start[g], T[g][n][0], M[g][k]) for g in ARGS))
            if base(n) in ('jump', 'leap'): row.append('height ' + ' '.join('%7.1f' % (np.interp(s + start[g], T[g][n][0], T[g][n][2][:, CAR + 0x148 // 4]) - T[g][n][2][0, CAR + 0x148 // 4]) for g in ARGS))
            print(' | '.join(row))
