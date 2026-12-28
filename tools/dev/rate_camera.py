# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""The chase camera in drives of rate_drive.py, side by side: rate_camera.py <tag at 30> <tag> [tag ...]   (needs numpy, the same RATE_TESTS)
Every half second from the moment the car moves off: how far behind the car, how high above it, degrees between the two headings, field of view.
A camera is recorded two frames after the car it was made for: compared without that, it seems to stay further behind at 30."""
import sys, numpy as np
src = open("tools/dev/rate_compare.py").read().split("if __name__")[0]; exec(src); base = lambda n: n.rstrip("0123456789")
def camera(tag):
    a = np.fromfile('meta/%s_cam.bin' % tag, dtype='<u4').reshape(-1, 1 + 0x340 // 4); return a[:, 0] / 1e5, a[:, 1:].copy().byteswap().view('<f4').astype('f8')
OUT = {}
for g in ARGS:
    ct, c = camera(g); at = 0.; T = tests(g)
    for n, st in NS['TESTS'].items():
        t, _, f = T[n]; b = f[:, CAR:].astype('f8'); sp = motion(t, f)[0]
        s = 0. if base(n) in NS['SHOOT'] + ('jump',) else t[int(np.argmax(sp > 2))]
        k = np.unique(np.searchsorted(ct, t + at + 1 - 2e-5)); k = k[k < len(ct)]; tc = ct[k] - at - 1; C = c[np.minimum(k + 2, len(c) - 1)]
        car = np.stack([np.interp(tc, t, b[:, (0x140 + 4 * i) // 4]) for i in range(3)], 1); fw = np.stack([np.interp(tc, t, b[:, (0x100 + 4 * i) // 4]) for i in range(2)], 1)
        d = C[:, 0xF0 // 4:0xF0 // 4 + 3] - car; h = np.degrees(np.unwrap(np.arctan2(C[:, 0xD0 // 4], C[:, 0xD4 // 4])) - np.unwrap(np.arctan2(fw[:, 0], fw[:, 1]))); h = (h + 180) % 360 - 180
        OUT[g, n] = tc - s, np.hypot(d[:, 0], d[:, 1]), d[:, 2], h, C[:, 0x324 // 4]
        at += 1 + sum(s for s, _ in st)
for n, st in NS['TESTS'].items():
    print('==', n, *ARGS)
    for s in np.arange(.25, sum(x for x, _ in st), .5):
        print('%5.2f s' % s, ' | '.join(name + ' ' + ' '.join('%7.1f' % np.interp(s, OUT[g, n][0], OUT[g, n][i]) for g in ARGS) for i, name in ((1, 'behind'), (2, 'above'), (3, 'turned'), (4, 'field'))))
