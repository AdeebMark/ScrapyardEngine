# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Rounds a body: where a soft surface bends, its edges are halved and the new points lie on the bend instead of on the straight line, again and again until what is missing is less than `off` (game units). Flat faces beside it take the same points, so
nothing gapes. An edge asks each surface it borders on how far outside it should lie there (from the slopes at its two ends), and the new point fits all of them: the rim of a tube stays in its lid's plane."""
import json, math, os
import numpy as np
import trapper as K
KEY = lambda p: (round(p[0], 3), round(p[1], 3), round(p[2], 3))
def refine(faces, off=.006, turns=3, short=.05, keep=(), soft=1.0):
    """keep: boxes (x from, to on both sides, y from, to, z from, to) in which nothing changes (parts that come off have small rooms); soft: how much of the bend, 1 all"""
    T = []      # (points, uv, group, soft face); soft ones as triangles
    for p, uv, g, s in faces:
        q = [i for i in range(len(p)) if KEY(p[i]) != KEY(p[i - 1])]; p, uv = [p[i] for i in q], [uv[i] for i in q]
        if len(p) < 3: continue
        if not s: T.append((p, uv, g, s)); continue
        if len(p) == 4 and math.dist(p[1], p[3]) < math.dist(p[0], p[2]) * .999: p, uv = p[1:] + p[:1], uv[1:] + uv[:1]
        T += [([p[0], p[i], p[i + 1]], [uv[0], uv[i], uv[i + 1]], g, s) for i in range(1, len(p) - 1)]
    kept = lambda p: any(b[0] - .02 <= abs(p[0]) <= b[1] + .02 and b[2] - .02 <= p[1] <= b[3] + .02 and b[4] - .02 <= p[2] <= b[5] + .02 for b in keep)
    for _ in range(turns):
        N = [K.normal(p) for p, *_ in T]; near = {}
        for (p, _, g, s), n in zip(T, N):
            for q in p: near.setdefault((g, KEY(q)), []).append(n)
        def at(g, q, n): m = np.sum([o for o in near[g, KEY(q)] if K.dot(o, n) > .62], axis=0); return m / (np.linalg.norm(m) or 1)
        asks = {}
        for (p, _, g, s), n in zip(T, N):
            if s: m = [at(g, q, n) for q in p]
            for i in range(len(p)):
                j = (i + 1) % len(p); a, b = KEY(p[i]), KEY(p[j]); e = np.subtract(p[j], p[i]); l = np.linalg.norm(e)
                if l < short: asks.setdefault((min(a, b), max(a, b)), []).append(None); continue
                if not s: asks.setdefault((min(a, b), max(a, b)), []).append((n, 0)); continue
                e /= l; u, v = -math.asin(max(-1, min(1, e @ m[i]))), math.asin(max(-1, min(1, e @ m[j]))); asks.setdefault((min(a, b), max(a, b)), []).append((K.unit(tuple(m[i] + m[j])), l / 2 * math.tan((u + v) / 8 * soft)))
        new = {}
        for (a, b), L in asks.items():
            if None in L or not any(abs(d) > off for _, d in L) or kept(a) and kept(b): continue
            A, D = np.array([n for n, _ in L], float), np.array([d for _, d in L]); e = np.subtract(b, a); l = np.linalg.norm(e); e /= l; A = A - np.outer(A @ e, e); d = np.linalg.pinv(A, rcond=.25) @ D; k = np.linalg.norm(d)
            if k < off * .7: continue
            new[a, b] = tuple(np.add(a, b) / 2 + d * min(1, .16 * l / k))
        if not new: break
        out = []
        for p, uv, g, s in T:
            n = len(p); mid = [new.get((min(KEY(p[i]), KEY(p[(i + 1) % n])), max(KEY(p[i]), KEY(p[(i + 1) % n])))) for i in range(n)]
            if not any(mid): out.append((p, uv, g, s)); continue
            half = lambda i: tuple((a + b) / 2 for a, b in zip(uv[i], uv[(i + 1) % n]))
            if not s:
                P, U = [], []
                for i in range(n):
                    P.append(p[i]); U.append(uv[i])
                    if mid[i]: P.append(mid[i]); U.append(half(i))
                out.append((P, U, g, s)); continue
            c = sum(m is not None for m in mid)
            while c == 1 and not mid[0] or c == 2 and mid[2]: p, uv, mid = p[1:] + p[:1], uv[1:] + uv[:1], mid[1:] + mid[:1]
            (A, B, C), (a, b, c_) = p, uv
            if c == 1: L = [((A, mid[0], C), (a, half(0), c_)), ((mid[0], B, C), (half(0), b, c_))]
            elif c == 2:
                L = [((mid[0], B, mid[1]), (half(0), b, half(1)))]
                L += [((A, mid[0], mid[1]), (a, half(0), half(1))), ((A, mid[1], C), (a, half(1), c_))] if math.dist(A, mid[1]) < math.dist(mid[0], C) else [((A, mid[0], C), (a, half(0), c_)), ((mid[0], mid[1], C), (half(0), half(1), c_))]
            else: L = [((A, mid[0], mid[2]), (a, half(0), half(2))), ((mid[0], B, mid[1]), (half(0), b, half(1))), ((mid[2], mid[1], C), (half(2), half(1), c_)), ((mid[0], mid[1], mid[2]), (half(0), half(1), half(2)))]
            out += [(list(q), list(t), g, s) for q, t in L]
        T = out
    return T
def body(name, faces, off=.006, **k):
    """for data/cars/NAME: rounds `faces` in place and leaves alone what car.json names as loose"""
    f = os.path.join(K.HERE, 'data', 'cars', name, 'car.json'); loose = json.load(open(f)).get('loose', {}) if os.path.isfile(f) else {}
    n = sum(len(p) - 2 for p, *_ in faces); faces[:] = refine(faces, off, keep=[b[:6] for b in loose.values()], **k); print('  rounded: %d -> %d triangles' % (n, sum(len(p) - 2 for p, *_ in faces)))
