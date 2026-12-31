# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Makes our vehicle Manslaughter from nothing but this file (and the building blocks in trapper.py, spectre.py and brimstone.py): data/cars/manslaug/body.obj, wheel.obj, shot.obj and paint.dds. A quarry's dump truck in worn khaki camouflage: a high cab over a long hood,
two steel pipes across the front over a rusty blue bumper, a gatling gun on each front fender, a tall exhaust stack behind the cab, four huge tyres, and a ribbed tipping bed heaped with rocks.
Everything here is said in units of its own, y 0 a little behind the cab, z -4.65 the ground; P puts it into the game's. The bed and its load are objects of their own at the end of body.obj ("o bed", "o load"): they move in the match (car_model.py, src/our_weapons.cpp).
  python tools/cars/manslaughter.py [OUTDIR]"""
import math, os, random, sys
from PIL import Image, ImageChops, ImageDraw, ImageFilter
import trapper as K
from trapper import add, sub, mul, dot, normal, face, in_tile, new, grain, laid, noise, tint
from spectre import curve, coat, iron
from brimstone import eaten, streaks, down
from round import refine
SIZE, AT_Y, AT_Z = .72, 2.4, 1.118
def P(x, y, z): return (SIZE * x, SIZE * y + AT_Y, SIZE * z + AT_Z)
HUB_F, HUB_R, HUB_Z, HUB_X, TYRE, WIDE = 6.4, -13.8, -.80, 5.72, 3.85, 1.75      # wheels: ahead, up, across, radius, half as wide
TIP_FRONT, TIP_BACK = (3.68, 6.3), (-13.2, 3.77)      # what the bed turns about, over the cab and behind
DEEP = 42
SIDE_Y, SIDE_Z, BED_Y, BED_Z = (6.6, 15.5), (-1.2, 8.4), (-19.5, 4.5), (2.3, 10.4)
WANT = dict(bedside=(640, 200), cabside=(290, 300), camo=(330, 300), wheel=(260, 260), pipe=(320, 170), rock=(260, 260), hot=(150, 150), blue=(300, 84), steel=(220, 150), gate=(390, 76), grey=(300, 44), tread=(130, 130), yellow=(120, 96), gun=(170, 92), rust=(150, 120), grille=(180, 92), dark=(160, 80), side_in=(150, 80), plate=(130, 72),
            seat=(120, 84), dash=(150, 60), pipein=(110, 56), stack=(110, 60), chrome=(70, 44), brass=(90, 34), lamp=(64, 64), red=(60, 44), amber=(44, 26))
def places():
    """each picture its place on 1024 x 1024: in rows, the highest first"""
    T, x, y, row = {}, 0, 0, 0; left = sorted(WANT.items(), key=lambda k: (-k[1][1], -k[1][0]))
    while left:
        i = next((i for i, (_, (w, h)) in enumerate(left) if x + w <= 1024), None)
        if i is None: x, y, row = 0, y + row, 0; continue
        n, (w, h) = left.pop(i); T[n] = (x, y, w, h); x += w; row = max(row, h)
    if y + row > 1024: raise SystemExit('the pictures need %d of 1024' % (y + row))
    return T
T = places()
def flat(p, name, smooth=False, turn=False): K.flat(p, name, DEEP, turn, smooth)
def to(p, d, name, smooth=False, turn=False):
    """the face p (in our units) turned the way d; name: a general picture, or a function that says for a point where on the paint it is. A face without area is left out"""
    q = []
    for a in p:
        if not q or math.dist(a, q[-1]) > 1e-4: q.append(a)
    if len(q) > 1 and math.dist(q[0], q[-1]) < 1e-4: q.pop()
    if len(q) < 3: return
    if dot(normal(q), d) < 0: q = q[::-1]
    g = [P(*a) for a in q]
    if callable(name): face(g, [name(*a) for a in q], smooth)
    else: flat(g, name, smooth, turn)
def out(p, c, name, smooth=False, turn=False): m = mul(tuple(map(sum, zip(*p))), 1 / len(p)); to(p, sub(m, c), name, smooth, turn)
def box(lo, hi, name, bevel=.05, turn=False, frame=None): f = frame or (lambda p: p); K.box(lo, hi, name, bevel, turn, lambda p: P(*f(p)), DEEP * SIZE)
def tube(path, r, name, sides=8, caps=True, long=None): K.tube([P(*p) for p in path], [SIZE * a for a in r] if isinstance(r, (list, tuple)) else SIZE * r, name, sides, caps, long)
def turned(prof, c, axis, sides, name, turn=0, ends=None):
    """a round part: (radius, along) about the place c, along x, y or z; ends: a picture for its flat faces, laid on whole"""
    k = 'xyz'.index(axis); u, v = (k + 1) % 3, (k + 2) % 3; L = sum(math.dist(a, b) for a, b in zip(prof, prof[1:])) or 1; at = [0]
    for a, b in zip(prof, prof[1:]): at.append(at[-1] + math.dist(a, b))
    def place(r, h, a): p = list(c); p[k] += h; p[u] += r * math.cos(a + turn); p[v] += r * math.sin(a + turn); return P(*p)
    K.lathe(prof, sides, place, lambda i, s, t: in_tile(name, t, at[i + s] / L))
def glass(c, r, sides, name, d=1, bulge=.12):
    """a round lamp's glass that looks ahead (d 1) or back, its picture whole on it"""
    f = [(r, 0), (r * .62, bulge * .7), (0, bulge)]; K.lathe(f, sides, lambda q, h, a: P(c[0] + q * math.cos(a), c[1] + d * h, c[2] + q * math.sin(a)), lambda i, s, t: in_tile(name, .5 + .48 * f[i + s][0] / r * math.cos(2 * math.pi * t), .5 + .48 * f[i + s][0] / r * math.sin(2 * math.pi * t)))
on_side = lambda x, y, z: in_tile('cabside', (y - SIDE_Y[0]) / (SIDE_Y[1] - SIDE_Y[0]), 1 - (z - SIDE_Z[0]) / (SIDE_Z[1] - SIDE_Z[0]))
on_bed = lambda x, y, z: in_tile('bedside', (y - BED_Y[0]) / (BED_Y[1] - BED_Y[0]), 1 - (z - BED_Z[0]) / (BED_Z[1] - BED_Z[0]))

# ---- cab and hood
def nose():
    """the hull from the grille to the back of the cab, up to the windows' sill: rings of (across, up) along the vehicle"""
    ring = lambda w, top, low, cut: [(w - .25, low), (w, low + .5), (w, top - 2.4), (w - .06, top - 1.75), (w - .32, top - 1.0), (w - cut, top - .22), (w - cut - .7, top), (1.55, top + .06), (1.45, top + .12), (0, top + .12)]
    S = [(15.42, ring(4.62, 7.25, -.7, 1.0)), (15.25, ring(4.80, 7.62, -.8, 1.0)), (14.8, ring(4.90, 7.84, -.9, .98)), (13.6, ring(4.94, 7.98, -.9, .96)), (12.2, ring(4.95, 8.10, -.9, .95)), (11.75, ring(4.95, 8.16, -.9, .95))]
    def half():
        new()
        for (a, A), (b, B) in zip(S, S[1:]):
            for i in range(9):
                p = [(A[i][0], a, A[i][1]), (A[i + 1][0], a, A[i + 1][1]), (B[i + 1][0], b, B[i + 1][1]), (B[i][0], b, B[i][1])]; out(p, (0, a - .6, 3), on_side if i < 4 else 'camo', True)
        # beside and below the cab
        new(); R = S[-1][1][:7]; Y = [11.75, 10.9, 7.7, 6.75]
        for a, b in zip(Y, Y[1:]):
            for i in range(6): out([(*R[i][:1], a, R[i][1]), (R[i + 1][0], a, R[i + 1][1]), (R[i + 1][0], b, R[i + 1][1]), (R[i][0], b, R[i][1])], (0, a, 3), on_side if i < 4 else 'camo', True)
        new(); q = [(x, 6.75, z) for x, z in R]; to(q + [(0, 6.75, 8.16), (0, 6.75, -.9)], (0, -1, 0), 'camo')
        # the face: a grey frame about a deep black grille
        r = S[0][1]; new(); F = [(r[k][0], r[k][1]) for k in (1, 2, 3, 4, 5, 6, 9)]; I = [(3.95, .1), (3.95, 5.2), (3.93, 5.9), (3.85, 6.45), (3.5, 6.80), (3.0, 6.88), (0, 6.90)]
        for k in range(6): to([(F[k][0], 15.42, F[k][1]), (F[k + 1][0], 15.42, F[k + 1][1]), (I[k + 1][0], 15.50, I[k + 1][1]), (I[k][0], 15.50, I[k][1])], (0, 1, 0), 'grey')
        for k in range(6): out([(I[k][0], 15.50, I[k][1]), (I[k + 1][0], 15.50, I[k + 1][1]), (I[k + 1][0], 14.95, I[k + 1][1]), (I[k][0], 14.95, I[k][1])], (9, 15.2, 9), 'dark')
        to([(x, 14.95, z) for x, z in I] + [(0, 14.95, .1)], (0, 1, 0), lambda x, y, z: in_tile('grille', .5 + x / 8, 1 - z / 7)); to([(4.6, 15.42, -.2), (0, 15.42, -.2), (0, 15.5, .1), (3.95, 15.5, .1)], (0, 1, 0), 'grey')
        for k in range(9): box((0, 15.05, .5 + .7 * k), (3.95 if k < 8 else 3.8, 15.34, .66 + .7 * k), 'steel', 0, frame=lambda p: (p[0], p[1], p[2] - (p[1] - 15.05) * .5))
        box((1.9, 15.1, .1), (2.06, 15.44, 6.88), 'steel', 0)
        for y, w in ((14.2, .9), (13.75, .95), (13.3, 1.0)): box((0, y, 8.16), (w, y + .22, 8.27), 'dark', 0)      # slots in the hood
        # the door: steps, handle, hinges, a vent
        box((4.93, 8.3, 5.35), (5.04, 9.1, 5.5), 'chrome', 0); [box((4.92, 11.0, z), (5.05, 11.25, z + .3), 'steel', 0) for z in (2.6, 5.9)]; box((4.9, 11.9, 1.4), (5.02, 14.6, 2.6), 'plate', .03)
        for z in (3.7, 4.15, 4.6): box((4.92, 12.6, z), (5.03, 14.4, z + .2), 'dark', 0)
    K.both(half)
WIN = dict(sill=8.24, top=10.62, y0=7.55, y1=11.05)
def house():
    """the cab above the sill: posts, roof, all windows open"""
    def x(z): return 3.98 - (z - 8.2) * .255
    def front(z): return 11.72 - (z - 8.2) * .30
    def back(z): return 7.0 + (z - 8.2) * .06
    Z = (8.16, WIN['sill'], WIN['top'], 10.92); def_ = 'camo'
    def half():
        def strip(p, d, name=def_, t=.17):      # a piece of a wall with its inner side
            to(p, d, name); n = mul(K.unit(d), -t); to([add(q, n) for q in p], mul(d, -1), 'side_in')
        new(); s = lambda y, z: (x(z), y, z); o = (1, 0, .25); zs, zt, zz = WIN['sill'], WIN['top'], 10.92; f = lambda z: front(z) - .55; b = lambda z: back(z) + .55
        strip([s(front(zs), zs), s(f(zs), zs), s(f(zt), zt), s(front(zt), zt)], o); strip([s(b(zs), zs), s(back(zs), zs), s(back(zt), zt), s(b(zt), zt)], o); strip([s(back(zt), zt), s(front(zt), zt), s(front(zz), zz), s(back(zz), zz)], o)
        new(); [to([s(y(zs), zs), s(y(zt), zt), (x(zt) - .17, y(zt), zt), (x(zs) - .17, y(zs), zs)], (0, d, 0), 'camo') for y, d in ((f, -1), (b, 1))]; to([s(b(zt), zt), s(f(zt), zt), (x(zt) - .17, f(zt), zt), (x(zt) - .17, b(zt), zt)], (0, 0, -1), 'dark')
        # shoulder between hull and windows, the sill
        new(); E = 3.98; to([(4.02, 11.75, 8.16), (4.02, 6.75, 8.16), (E, 6.9, 8.24), (E, 11.72, 8.24)], (.3, 0, 1), 'camo'); to([(E, b(zs), zs), (E, f(zs), zs), (E - .4, f(zs), zs), (E - .4, b(zs), zs)], (0, 0, 1), 'dark'); tube([(E - .05, 7.4, 8.27), (E - .05, 11.2, 8.27)], .07, 'dark', 5, False)
        # wind screen: posts at the side and in the middle, a strip above
        new(); g = lambda a, z: (a, front(z), z); d = (0, 1, .3); strip([g(x(zs), zs), g(x(zs) - .42, zs), g(x(zt) - .36, zt), g(x(zt), zt)], d); strip([g(0, zt), g(x(zt), zt), g(x(zz), zz), g(0, zz)], d); to([g(x(zs) - .42, zs), g(x(zt) - .36, zt), add(g(x(zt) - .36, zt), (0, -.17, 0)), add(g(x(zs) - .42, zs), (0, -.17, 0))], (-1, 0, 0), 'camo')
        tube([(0, front(zs), 8.16), (0, front(zt), zt)], .09, 'camo', 6, False); to([(0, 11.80, 8.16), (4.0, 11.80, 8.16), (x(zs) - .3, front(zs), zs), (0, front(zs), zs)], (0, 1, 1), 'camo'); tube([(.4, 11.78, 8.27), (3.3, 11.78, 8.27)], .05, 'dark', 4, False)
        tube([(1.1, 11.8, 8.30), (1.5, 11.62, 8.9), (2.35, 11.44, 9.6)], .035, 'dark', 4, False); tube([(1.75, 11.52, 9.25), (2.9, 11.38, 9.85)], .035, 'dark', 4, False)
        # the back: wall, small window
        new(); d = (0, -1, 0); g = lambda a, z: (a, back(z), z); strip([g(0, 8.16), g(x(8.2), 8.16), g(x(8.8), 8.8), g(0, 8.8)], d); strip([g(1.9, 8.8), g(x(8.8), 8.8), g(x(10.2), 10.2), g(1.9, 10.2)], d); strip([g(0, 10.2), g(x(10.2), 10.2), g(x(zz), zz), g(0, zz)], d)
        for a in (.35, 1.0, 1.65): tube([g(a, 8.8), g(a, 10.2)], .05, 'steel', 4, False)
        # the roof: rounded edges, a rim, plates with rivets
        new(); R = [(0, 10.92), (.14, 11.06), (.42, 11.16)]; w, y0, y1 = x(zz), back(zz), front(zz); L = [[(w - i, y1 - i, z), (w - i, y0 + i, z), (0, y0 + i, z)] for i, z in R]
        for a, e in zip(L, L[1:]): out([a[0], a[1], e[1], e[0]], (0, 9, 9), 'camo', True); out([a[1], a[2], e[2], e[1]], (0, 9, 9), 'camo', True); out([(0, a[0][1], a[0][2]), a[0], e[0], (0, e[0][1], e[0][2])], (0, 9, 9), 'camo', True)
        a = L[-1]; to([(0, a[0][1], 11.16), a[0], a[1], a[2]], (0, 0, 1), 'camo', True); to([(0, y0 + .2, 10.80), (w - .2, y0 + .2, 10.80), (w - .2, y1 - .2, 10.80), (0, y1 - .2, 10.80)], (0, 0, -1), 'dark')
        for y in (7.6, 9.0, 10.4): box((0, y - .07, 11.14), (w - .45, y + .07, 11.21), 'camo', 0)
        # the sun visor
        v = lambda p: (p[0] * (1 - .04 * (p[1] - 10.9)), p[1], p[2] - (p[1] - 10.9) * .42); box((0, 10.9, 10.90), (w + .1, 12.25, 11.04), 'camo', .03, frame=v); [box((a, 10.95, 11.03), (a + .1, 12.1, 11.10), 'steel', 0, frame=v) for a in (.5, 1.7, 2.9)]; tube([(w - .1, 11.0, 10.2), (w - .05, 12.0, 10.45)], .05, 'steel', 4, False)
        # a spot light on the roof, one each side
        c = (2.75, 9.9, 11.66); tube([(2.75, 9.75, 11.1), (2.75, 9.75, 11.5)], .09, 'steel', 5, False); turned([(0, -.42), (.24, -.36), (.38, -.1), (.42, .16), (.36, .18)], c, 'y', 14, 'steel'); glass((c[0], c[1] + .16, c[2]), .36, 14, 'lamp', 1, .08)
        # mirror
        tube([(4.75, 12.9, 6.95), (5.6, 13.05, 7.35), (7.35, 13.3, 8.35)], .10, 'steel', 6); tube([(4.85, 12.5, 6.6), (6.3, 13.1, 7.8)], .06, 'dark', 5); turned([(0, .22), (.34, .18), (.50, .02), (.52, -.12), (.46, -.14), (0, -.12)], (7.62, 13.3, 8.6), 'y', 14, 'steel')
    K.both(half)
def inside():
    f = 5.6; new(); to([(-4.6, 7.0, f), (4.6, 7.0, f), (4.6, 11.6, f), (-4.6, 11.6, f)], (0, 0, 1), 'dark'); to([(-4.6, 6.98, f), (4.6, 6.98, f), (4.0, 7.1, 8.8), (-4.0, 7.1, 8.8)], (0, 1, 0), 'side_in'); to([(-4.6, 11.5, f), (4.6, 11.5, f), (4.2, 11.6, 8.16), (-4.2, 11.6, 8.16)], (0, -1, 0), 'dark')
    def half():
        new(); to([(4.72, 7.0, f), (4.72, 11.6, f), (3.7, 11.6, 8.24), (3.7, 7.0, 8.24)], (-1, 0, 0), 'side_in'); g = lambda p: (p[0], p[1] - (p[2] - 6.8) * .14, p[2])
        box((.55, 7.75, 5.6), (3.35, 9.75, 6.25), 'seat', .06); box((.55, 7.6, 6.25), (3.35, 8.05, 8.75), 'seat', .06, frame=g); box((3.45, 8.0, 7.3), (4.2, 10.4, 7.5), 'seat', 0)
        to([(0, 10.85, 8.1), (3.95, 10.85, 8.1), (3.95, 11.7, 8.2), (0, 11.7, 8.2)], (0, 0, 1), 'dark'); to([(0, 11.0, 7.0), (3.95, 11.0, 7.0), (3.95, 11.6, 6.9), (0, 11.6, 6.9)], (0, 0, -1), 'dark')
    K.both(half); new(); to([(-3.95, 11.0, 7.0), (3.95, 11.0, 7.0), (3.95, 10.85, 8.1), (-3.95, 10.85, 8.1)], (0, -1, 0), lambda x, y, z: in_tile('dash', .5 - x / 8, (8.1 - z) / 1.12))
    c = (-1.95, 10.15, 7.55); W = [(c[0] + .86 * math.cos(t), c[1] - .42 * math.sin(t), c[2] + .74 * math.sin(t)) for t in [2 * math.pi * k / 16 for k in range(17)]]; tube(W, .07, 'dark', 5, False); [tube([c, W[k]], .045, 'chrome', 4, False) for k in (1, 7, 12)]; tube([c, (c[0], 11.1, 7.1)], .09, 'dark', 6); tube([(-.3, 10.4, 5.6), (-.2, 10.0, 7.3)], .06, 'chrome', 5); turned([(0, -.13), (.13, 0), (0, .13)], (-.2, 10.0, 7.35), 'z', 7, 'dark')

# ---- the front: pipes, bumper; fenders and what stands on them
def pipes():
    """two pipes across, one over the other, each hollow, burnt at the cut ends; straps and arms that hold them"""
    for z, x0, x1, flip in ((4.62, -4.95, 5.80, 1), (1.98, -5.65, 5.10, -1)):
        c, n, r, q = 16.85, 24, 1.26, 1.07; ring = lambda x, k, R: (x, c + R * math.cos(2 * math.pi * k / n), z + R * math.sin(2 * math.pi * k / n)); X = [x0, x0 + .14, x1 - .14, x1]; R = [r - .05, r, r, r - .05]; new(); u = lambda x: (x - x0) / (x1 - x0)
        for i in range(3):
            for k in range(n): a = [(u(X[i]), k / n), (u(X[i]), (k + 1) / n), (u(X[i + 1]), (k + 1) / n), (u(X[i + 1]), k / n)]; p = [P(*ring(X[i], k, R[i])), P(*ring(X[i], k + 1, R[i])), P(*ring(X[i + 1], k + 1, R[i + 1])), P(*ring(X[i + 1], k, R[i + 1]))]; uv = [in_tile('pipe', s if flip > 0 else 1 - s, (t + (.5 if flip < 0 else 0)) % 1.0001 if not (flip < 0 and t == .5) else t - .5 if k >= n // 2 else 1) for s, t in a]; ok = dot(normal(p), sub(p[0], P(X[i], c, z))) > 0; face(p if ok else p[::-1], uv if ok else uv[::-1], True)
        for x, d in ((x0, 1), (x1, -1)):
            new()
            for k in range(n): to([ring(x, k, R[0]), ring(x, k + 1, R[0]), ring(x, k + 1, q), ring(x, k, q)], (-d, 0, 0), 'rust')
            new()
            for k in range(n): p = [ring(x, k, q), ring(x, k + 1, q), ring(x + d * 2.4, k + 1, q), ring(x + d * 2.4, k, q)]; a = [(0, k / n), (0, (k + 1) / n), (1, (k + 1) / n), (1, k / n)]; g = [P(*e) for e in p]; uv = [in_tile('pipein', *e) for e in a]; m = P(x + d, c, z); ok = dot(normal(g), sub(m, g[0])) > 0; face(g if ok else g[::-1], uv if ok else uv[::-1], True)
            new(); to([ring(x + d * 2.4, k, q) for k in range(n)], (-d, 0, 0), 'dark')
    def half():
        for z in (4.62, 1.98): tube([(3.1, 16.85 + 1.33 * math.cos(t), z + 1.33 * math.sin(t)) for t in [2 * math.pi * k / 18 for k in range(19)]], .10, 'steel', 6, False); box((2.92, 15.2, z - .22), (3.28, 15.75, z + .22), 'steel', .04)
        box((2.9, 15.35, .3), (3.3, 15.62, 6.1), 'steel', .04); [turned([(.12, 0), (.12, .09), (0, .11)], (3.1, 15.62, z), 'y', 6, 'steel') for z in (3.3, 5.95, .55)]
    K.both(half)
def bumper():
    """one heavy piece bent round the front, with a shelf of tread plate"""
    B = [(7.15, 10.75), (7.18, 12.5), (7.0, 15.0), (6.5, 16.3), (5.4, 17.15), (3.2, 17.35), (0, 17.4)]; low = lambda y: -1.45 - (17.4 - y) * .145; S = [(-.10, .50), (0, .38), (.02, -.6), (0, 0), (-.16, -.12)]
    def half():
        new()
        for (x0, a), (x1, b) in zip(B, B[1:]):
            for i in range(4):
                def at(x, y, k): d, z = S[k]; s = d * .8; return (x + (s if x > 6 else s * x / 8), y + (s if y > 13 else 0), z if k < 3 else low(y) + (.12 if k == 3 else 0) + z)
                p = [at(x0, a, i), at(x1, b, i), at(x1, b, i + 1), at(x0, a, i + 1)]; out(p, (x0 * .45, 11.5, -.6), lambda x, y, z: in_tile('blue', min(1, (abs(x) if y > 15.5 else 6.6 + 16.2 - y) / 12.2), min(1, max(0, (.5 - z) / 3.1))), True)
            to([(x0 - .1, a - .08, .50), (x1 - .1 * (x1 > 0), b - .08, .50), (x1 * .75, min(b, 15.3), .50), (x0 * .75, min(a, 15.3), .50)], (0, 0, 1), 'plate')
        new(); to([(7.1, 10.76, .45), (7.1, 10.76, -2.4), (4.6, 10.76, -2.2), (4.6, 10.76, .45)], (0, -1, 0), 'blue'); to([(0, 17.2, -1.4), (5.3, 17.0, -1.45), (6.9, 15.0, -1.75), (7.0, 10.8, -2.4), (0, 10.8, -2.2)], (0, 0, -1), 'dark')
        # the headlamp in its box, just ahead of the wheel
        box((5.72, 12.9, .5), (6.92, 14.0, 1.95), 'camo', .10); c = (6.32, 14.0, 1.24); turned([(.56, -.06), (.55, .12), (.46, .06)], c, 'y', 18, 'chrome'); glass((c[0], c[1] + .05, c[2]), .47, 18, 'lamp', 1, .12); [tube([(5.7, 14.06, z), (6.94, 14.06, z)], .04, 'steel', 4, False) for z in ()]
        for x in (1.2, 2.2): box((x, 17.3, -.95), (x + .5, 17.62, -.35), 'steel', .05)      # tow lugs
    K.both(half)
ARC = 4.42
def fender():
    """over the front wheel: a wide round fender with a rolled edge, from the bumper to the locker behind the wheel"""
    n = 18; t0, t1 = math.radians(12), math.radians(186); A = [t0 + (t1 - t0) * k / n for k in range(n + 1)]; at = lambda t, r: (HUB_F + r * math.cos(t), HUB_Z + r * math.sin(t)); E = [(4.7, 0), (7.05, .02), (7.38, -.04), (7.52, -.20), (7.52, -.46)]; new(); L = [[(x, *at(t, ARC + d)) for x, d in E] for t in A]
    cut = lambda p: (p[0], p[1], p[2])
    for i in range(n):
        for k in range(4): out([cut(L[i][k]), cut(L[i][k + 1]), cut(L[i + 1][k + 1]), cut(L[i + 1][k])], (5.9, HUB_F, HUB_Z), 'camo', True)
    new(); D = [[(7.46, *at(t, ARC - .46)), (7.30, *at(t, ARC - .22)), (4.7, *at(t, ARC - .16))] for t in A]
    for i in range(n):
        for k in range(2): p = [D[i][k], D[i][k + 1], D[i + 1][k + 1], D[i + 1][k]]; to(p, sub((5.9, HUB_F, HUB_Z), p[0]), 'dark', True)
        to([L[i][4], D[i][0], D[i + 1][0], L[i + 1][4]], sub((5.9, HUB_F, HUB_Z), L[i][4]), 'camo')
    new(); to([(4.72, *at(t, ARC - .1)) for t in A] + [(4.72, 2.0, -1.0), (4.72, 10.8, -1.0)], (1, 0, 0), 'dark')
    to([L[0][k] for k in range(5)] + [D[0][0], D[0][1], D[0][2]], (0, 1, -1), 'camo')
def locker():
    """behind the wheel: a chest with a step, on its lid the cradle where the rocket lies that is chosen"""
    y0, y1 = -2.15, 1.95; box((4.1, y0, -1.95), (7.35, y1, 3.35), 'camo', .10); box((7.33, y0 + .4, .55), (7.45, y1 - .4, 2.85), 'camo', .04); box((7.42, -.35, 1.9), (7.52, .15, 2.2), 'chrome', 0); [box((7.34, y, 2.75), (7.47, y + .3, 3.1), 'steel', 0) for y in (-1.5, 1.0)]
    for z in (-1.75, -.75): box((7.2, y0 + .3, z), (7.95, y1 - .3, z + .16), 'plate', .03)
    for y in (-1.45, .95):
        new(); H = [(-.75, .9), (-.62, .42), (-.3, .18), (0, .10), (.3, .18), (.62, .42), (.75, .9)]; c = 6.35; q = [(c + a, 3.35 + b) for a, b in H]; w = .11
        for (a, b), (e, f) in zip(q, q[1:]): out([(a, y - w, b), (a, y + w, b), (e, y + w, f), (e, y - w, f)], (c, y, -9), 'dark')
        for s in (1, -1): to([(a, y + s * w, b) for a, b in q] + [(c + .75, y + s * w, 3.3), (c - .75, y + s * w, 3.3)], (0, s, 0), 'yellow')
        for s in (1, -1): to([(c + s * .75, y - w, 3.3), (c + s * .75, y + w, 3.3), (c + s * .75, y + w, 4.25), (c + s * .75, y - w, 4.25)], (s, 0, 0), 'yellow')
GUN = (6.35, 4.62)
def gatling():
    """on the fender: seven barrels in three rings, the motor, a box behind, a hoop with cartridges, its foot"""
    x, z = GUN; c = lambda y: (x, y, z)
    for k in range(7): a = 2 * math.pi * k / 7 + .3; tube([add(c(y), (.40 * math.cos(a), 0, .40 * math.sin(a))) for y in (6.4, 10.45)], .13, 'gun', 7)
    tube([c(6.4), c(10.2)], .12, 'gun', 6)
    for y, r, d in ((9.75, .66, .32), (8.2, .62, .22), (6.75, .68, .5)): turned([(.15, 0), (r, 0), (r, d), (.15, d)], c(y), 'y', 16, 'gun')
    turned([(0, 0), (.70, .04), (.82, .3), (.82, 1.9), (.66, 2.2), (.2, 2.25)], c(4.35), 'y', 16, 'gun'); turned([(0, 0), (.42, 0), (.46, .12), (.46, .75)], c(3.65), 'y', 14, 'steel')
    box((x - 1.0, 4.0, z - .95), (x + .92, 6.3, z + .35), 'gun', .10); box((x - .8, 3.2, z - .95), (x + .4, 4.1, z + .15), 'gun', .08); box((x + .86, 4.4, z - .5), (x + 1.06, 5.8, z + .15), 'steel', .03)
    H = [(x - .1, 5.2 + 1.0 * math.cos(t), z + .55 + 1.0 * math.sin(t)) for t in [math.pi * k / 9 for k in range(10)]]; new(); m = (x - .1, 5.2, z + .55)
    for a, b in zip(H, H[1:]):
        p = [(a[0] - .24, *a[1:]), (a[0] + .24, *a[1:]), (b[0] + .24, *b[1:]), (b[0] - .24, *b[1:])]; o = [add(q, mul(K.unit((0, q[1] - m[1], q[2] - m[2])), .16)) for q in p]; strip = lambda e: (lambda u: lambda *_: None)
        out(o, m, 'brass'); to(p, sub(m, p[0]), 'brass'); [to([p[i], p[j], o[j], o[i]], (s, 0, 0), 'brass') for i, j, s in ((0, 3, -1), (1, 2, 1))]
    box((x - .55, 4.6, 3.3), (x + .45, 6.6, z - .85), 'steel', .05); box((x - .3, 8.3, 3.45), (x + .3, 8.6, z - .5), 'steel', .03)
def stack():
    x, y = -5.75, 6.05; tube([(-4.5, 7.4, 4.9), (-5.2, 6.7, 4.95), (x + .1, y + .1, 5.25), (x, y, 5.9), (x, y, 7.0)], .30, 'stack', 12, False); turned([(.30, 0), (.44, .06), (.45, .25), (.45, 3.55), (.42, 3.75), (.30, 3.85)], (x, y, 6.8), 'z', 16, 'stack')
    tube([(x, y, 10.6), (x, y, 11.8), (x, y - .12, 12.4), (x, y - .5, 13.1)], [.30, .30, .30, .31], 'stack', 14, False); tube([(x, y - .02, 11.9), (x, y - .12, 12.4), (x, y - .5, 13.1)], [.25, .25, .26], 'dark', 14, False); d = K.unit((0, -.38, .7)); new()
    for z in (7.5, 9.9): tube([(x + .48 * math.cos(t), y + .48 * math.sin(t), z) for t in [2 * math.pi * k / 14 for k in range(15)]], .06, 'steel', 5, False); tube([(x + .45, y + .1, z), (-4.4 + (z - 8.2) * .28, 7.1, z)], .07, 'steel', 5, False)

# ---- what carries it
def frame():
    box((-4.55, 3.3, 2.3), (4.55, 6.72, 5.9), 'dark', .12); box((-3.9, 3.6, 5.86), (3.9, 6.5, 6.02), 'steel', .05); [box((-3.4 + 1.3 * k, 3.24, 2.9), (-2.5 + 1.3 * k, 3.34, 5.4), 'steel', 0) for k in range(6)]      # radiators behind the cab
    box((-3.6, 2.0, -1.2), (3.6, 6.7, 2.4), 'dark', .1); box((-3.3, 6.7, -1.3), (3.3, 14.8, -.4), 'dark', 0)
    def half():
        box((1.5, -15.0, .1), (2.35, 2.2, 1.95), 'steel', .06); box((1.42, -11.0, .0), (2.45, 1.8, .16), 'steel', 0); box((1.42, -11.0, 1.86), (2.45, 1.8, 2.02), 'steel', 0)
        for y in (-9.6, -7.6, -5.4, -1.0): turned([(.22, 0), (.22, .10), (0, .12)], (2.35, y, 1.0), 'x', 6, 'rust')
        # cylinder: its foot on the frame, the barrel; the rod belongs to the bed
        box((2.2, -3.4, -1.5), (5.5, -2.4, -.9), 'steel', .06); box((4.55, -3.5, -2.0), (5.65, -2.3, -1.2), 'yellow', .10); x = 5.1
        turned([(0, 0), (.42, 0), (.46, .10), (.46, 4.6), (.54, 4.64), (.54, 4.95), (.30, 5.0)], (x, -2.9, -1.75), 'z', 14, 'yellow'); tube([(x - .52, -2.9, -1.2), (x - .60, -2.9, 1.2), (x - .52, -2.9, 2.6)], .09, 'dark', 5, False)
        # hoses from the cab to the frame
        for k in range(2): tube([(2.7 + .5 * k, 3.3, 1.9 - .5 * k), (2.9 + .5 * k, 2.0, 1.7 - .6 * k), (3.0 + .4 * k, .4, .7 - .9 * k), (2.6, -1.6, .6 - .5 * k)], .11, 'dark', 6, False)
        # the bed's hinge
        box((1.6, -14.0, 1.9), (2.5, -12.3, 4.0), 'steel', .08); turned([(.42, 0), (.42, 1.1), (.0, 1.15)], (1.5, *TIP_BACK), 'x', 12, 'rust')
        tube([(0, HUB_R, HUB_Z), (4.6, HUB_R, HUB_Z)], .62, 'yellow', 12, False); tube([(0, HUB_F, HUB_Z), (4.6, HUB_F, HUB_Z)], .55, 'dark', 10, False); turned([(1.55, 0), (1.55, .3), (.8, .45)], (3.7, HUB_R, HUB_Z), 'x', 18, 'rust')
        # rear lamps: two each side
        for x0 in (1.05, 1.95): box((x0 - .06, -15.86, -.26), (x0 + .76, -15.66, .98), 'steel', 0); new(); to([(x0, -15.88, -.20), (x0 + .70, -15.88, -.20), (x0 + .70, -15.88, .92), (x0, -15.88, .92)], (0, -1, 0), lambda x, y, z, x0=x0: in_tile('red', (x - x0) / .7, (.92 - z) / 1.12))
    K.both(half); box((-3.05, -15.7, -.85), (3.05, -11.4, 1.75), 'steel', .10); box((-2.95, -15.55, 1.72), (2.95, -11.6, 2.45), 'rust', .08); [box((-1.9 + 2.2 * k, -13.2, 2.43), (-.5 + 2.2 * k, -12.2, 2.5), 'dark', 0) for k in range(2)]; turned([(0, -1.25), (.9, -1.0), (1.25, 0), (.9, 1.0), (0, 1.25)], (0, HUB_R, HUB_Z), 'y', 14, 'yellow'); box((-1.1, -15.95, -.62), (1.1, -15.68, -.36), 'dark', 0)
    turned([(0, -1.5), (.75, -1.5), (.75, 1.5), (0, 1.5)], (0, 1.6, .9), 'z', 14, 'steel')

# ---- the bed: moves
BELLY = [(4.10, 8.9), (3.0, 7.75), (1.4, 6.45), (-.6, 5.0), (-2.4, 3.75), (-4.0, 3.0), (-5.8, 2.52), (-7.6, 2.4), (-9.4, 2.62), (-11.4, 3.2), (-13.6, 4.15), (-16.0, 5.55), (-18.4, 7.35), (-19.3, 7.42)]      # its underside, seen from the side
BAND = 7.62; RIM = 9.72
def foot(z): return 6.55 - max(0, BAND - z) * .20      # how wide it is at a height
def bed():
    def half():
        new(); Y = sorted({y for y, _ in BELLY} | {-17.2, -9.0, -3.0}, reverse=True); low = lambda y: curve(y, BELLY) if 0 else next(a[1] + (b[1] - a[1]) * (a[0] - y) / (a[0] - b[0]) for a, b in zip(BELLY, BELLY[1:]) if a[0] >= y >= b[0] - 1e-9)
        for a, b in zip(Y, Y[1:]):      # the slanting side in two strips, the underside
            for t0, t1 in ((0, .5), (.5, 1)):
                p = []
                for y, t in ((a, t0), (b, t0), (b, t1), (a, t1)): z = min(low(y), BAND); z = BAND + (z - BAND) * t; p.append((foot(z), y, z))
                to(p, (1, 0, -.2), on_bed, False)
        new()
        for a, b in zip(BELLY, BELLY[1:]): za, zb = min(a[1], BAND) if a[0] < 4 else a[1], min(b[1], BAND); to([(0, a[0], a[1]), (foot(a[1]), a[0], a[1]), (foot(b[1]), b[0], b[1]), (0, b[0], b[1])], (0, .1, -1) if a[0] < 3 else (0, 1, -1), 'camo', True)
        # the upright band under the rim, the rim itself, the inner side
        new(); w = 6.62; to([(w, 4.10, BAND), (w, -19.3, BAND), (w, -19.3, RIM), (w, 3.9, RIM)], (1, 0, 0), on_bed); to([(w, 4.1, BAND), (w, -19.3, BAND), (foot(BAND), -19.3, BAND), (foot(BAND), 4.1, BAND)], (0, 0, -1), 'camo')
        box((5.98, -19.35, RIM - .06), (6.86, 3.3, RIM + .24), 'grey', .06); to([(6.1, 3.3, RIM), (6.1, -19.2, RIM), (5.7, -18.6, 7.9), (5.7, 2.4, 7.9)], (-1, 0, 0), 'camo')
        for y0, y1 in ((3.6, .3), (.1, -4.9), (-5.1, -9.9), (-16.9, -19.2)): box((w - .02, y1, BAND + .22), (w + .08, y0, BAND + .34), 'camo', 0)
        # ribs down the side
        for y, d in ((.9, .1), (-2.1, .05), (-4.9, 0), (-7.7, 0), (-10.5, -.06), (-13.3, -.12)):
            z = min(low(y) + .15, BAND - .5); new(); q = [(y - .42, BAND + .1), (y + .42, BAND + .1), (y + .26 + d, z), (y - .26 + d, z)]; o = [(foot(b) + (.40 if b > z else .26), a, b) for a, b in q]; i = [(foot(b) - .02, a, b) for a, b in q]; to(o, (1, 0, -.2), 'camo'); m = mul(tuple(map(sum, zip(*o))), .25); [out([o[k - 1], o[k], i[k], i[k - 1]], m, 'camo') for k in range(4)]
        for a, b in zip(BELLY[1:], BELLY[2:-1]): tube([(foot(a[1]) + .02, *a), (foot(b[1]) + .02, *b)], .13, 'camo', 5, False)      # its lower edge
        for y in (2.55, -7.0, -17.75): box((w + .02, y - .52, 8.18), (w + .16, y + .52, 8.70), 'grey', .03); new(); to([(w + .17, y - .42, 8.25), (w + .17, y + .42, 8.25), (w + .17, y + .42, 8.63), (w + .17, y - .42, 8.63)], (1, 0, 0), lambda x, b, z, y=y: in_tile('amber', .5 + (b - y) / .86, (8.63 - z) / .38))
        # chests at the sides behind
        box((6.6, -16.3, 6.75), (8.25, -10.7, 8.45), 'camo', .12); box((6.6, -16.4, 8.42), (8.4, -10.6, 9.05), 'camo', .22); [box((8.2, y, 7.0), (8.36, y + .35, 8.6), 'steel', .03) for y in (-15.6, -13.6, -11.6)]
        for y in (-10.35, -16.65): turned([(0, 0), (.62, .02), (.66, .12), (.66, 2.5), (.58, 2.6), (.0, 2.62)], (7.15, y, 6.62), 'z', 14, 'grey')
        for y in (-10.35, -16.65): tube([(7.15, y, 9.2), (6.95, y, 9.95), (6.5, y, 10.1), (6.15, y, 9.7)], .16, 'grey', 7, False)
        # the rod of the cylinder, its eye under the bed
        tube([(5.1, -2.9, -1.35), (5.1, -2.9, 4.15)], .27, 'chrome', 12, False); box((4.6, -3.4, 3.6), (5.6, -2.4, 4.8), 'yellow', .10); turned([(.34, 0), (.34, .16), (0, .2)], (5.6, -2.9, 4.1), 'x', 10, 'rust'); box((2.6, -14.0, 3.2), (3.3, -12.2, 4.9), 'camo', .06)
        # the front wall and its lip over the cab
        new(); to([(0, 4.1, 8.9), (foot(9), 4.1, 8.9), (6.62, 3.9, RIM), (6.4, 4.75, 10.3), (0, 4.75, 10.3)], (0, 1, -.1), 'camo'); to([(0, 4.75, 10.3), (6.4, 4.75, 10.3), (6.2, 4.55, 10.45), (0, 4.55, 10.45)], (0, .2, 1), 'grey'); to([(0, 4.55, 10.45), (6.2, 4.55, 10.45), (6.1, 3.3, RIM + .2), (0, 3.3, RIM + .2)], (0, -.4, 1), 'grey'); to([(0, 3.3, RIM + .2), (6.1, 3.3, RIM + .2), (5.7, 1.9, 7.9), (0, 1.9, 7.9)], (0, -1, 0), 'camo'); to([(6.62, 3.9, RIM), (6.4, 4.75, 10.3), (6.2, 4.55, 10.45), (6.1, 3.3, RIM + .2), (6.62, 3.3, RIM)], (1, 0, 0), 'grey')
        for x in (1.3, 3.9): new(); q = [(x - .3, 4.12, 8.9), (x + .3, 4.12, 8.9), (x + .3, 4.72, 10.2), (x - .3, 4.72, 10.2)]; o = [add(e, (0, .16, -.05)) for e in q]; to(o, (0, 1, 0), 'camo'); [out([o[k - 1], o[k], q[k], q[k - 1]], mul(tuple(map(sum, zip(*o))), .25), 'camo') for k in range(4)]
        # hooks of the gate
        box((3.1, -19.85, 7.75), (4.7, -19.3, 9.45), 'camo', .14); [tube([(3.0, -19.72, z), (4.8, -19.72, z)], .16, 'camo', 8) for z in (8.15, 9.05)]
    K.both(half); new(); to([(-6.62, -19.34, BAND - .2), (6.62, -19.34, BAND - .2), (6.62, -19.34, RIM), (-6.62, -19.34, RIM)], (0, -1, 0), lambda x, y, z: in_tile('gate', .5 + x / 13.3, (RIM - z) / 2.35)); box((-6.7, -19.5, RIM - .06), (6.7, -18.9, RIM + .24), 'grey', .06); box((-6.6, -19.55, BAND - .28), (6.6, -19.2, BAND + .02), 'camo', .04); to([(-6.1, -18.9, RIM), (6.1, -18.9, RIM), (5.7, -18.0, 7.9), (-5.7, -18.0, 7.9)], (0, 1, 0), 'camo')
def boulder(c, r, seed, name='rock', cuts=15, sink=-9, shape=P):
    """a broken stone: what some planes leave of a block, flat faces and sharp edges. sink: what lies wholly below this height is left out"""
    q = random.Random(seed); D = []; long = (1, q.uniform(.72, 1.0), q.uniform(.55, .8)); turn = q.uniform(0, 6.283)
    while len(D) < cuts:
        z, t = q.uniform(-1, 1), q.uniform(0, 6.283); d = (math.sqrt(1 - z * z) * math.cos(t), math.sqrt(1 - z * z) * math.sin(t), z)
        if all(dot(d, e) < .74 for e, _ in D) or q.random() < .002: D.append((d, q.uniform(.70, .95)))
    D += [((x, y, z), 1.0) for x, y, z in ((1, 0, 0), (-1, 0, 0), (0, 1, 0), (0, -1, 0), (0, 0, 1), (0, 0, -1)) if all(dot((x, y, z), e) < .8 for e, _ in D)]
    def put(p): x, y, z = (p[i] * long[i] * r for i in range(3)); return (c[0] + x * math.cos(turn) - y * math.sin(turn), c[1] + x * math.sin(turn) + y * math.cos(turn), c[2] + z)
    for d, h in D:
        u = K.unit(K.cross(d, (0, 0, 1) if abs(d[2]) < .8 else (1, 0, 0))); v = K.cross(d, u); p = [add(mul(d, h), add(mul(u, 4 * a), mul(v, 4 * b))) for a, b in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
        for e, k in D:
            if e is d or not p: continue
            n = []
            for a, b in zip(p, p[1:] + p[:1]):
                x, y = dot(a, e) - k, dot(b, e) - k
                if x <= 0: n.append(a)
                if x * y < 0: n.append(add(a, mul(sub(b, a), x / (x - y))))
            p = n
        L = [x for j, x in enumerate(p) if all(math.dist(x, y) > .03 for y in p[:j])]
        if len(L) < 3: continue
        G = [put(x) for x in L]
        if max(x[2] for x in G) < sink: continue
        m = mul(tuple(map(sum, zip(*G))), 1 / len(G)); g = [shape(*x) for x in G]
        if dot(normal(G), sub(m, c)) < 0: g, L = g[::-1], L[::-1]
        k, s0, t0, w = .30 * min(1, r / 1.6 + .2), q.uniform(.34, .66), q.uniform(.34, .66), q.uniform(-.5, .5); new()
        face(g, [in_tile(name, min(1, max(0, s0 + k * (dot(x, u) * math.cos(w) - dot(x, v) * math.sin(w)))), min(1, max(0, t0 + k * (dot(x, u) * math.sin(w) + dot(x, v) * math.cos(w))))) for x in L], False)
def rest():
    """what always lies in the bed: a floor of gravel, lower than the heap that comes on top of it with the special weapon, and some rocks. Without it one looks through the empty bed at the frame"""
    nx, ny = 6, 11; q = random.Random(9); new(); g = lambda x, y: 7.85 + max(0, 1 - (x / 5.9) ** 2) * min(1, max(0, (2.6 - y) / 3), max(0, (y + 18.2) / 3)) * (.55 + .4 * math.sin(y * .85 + x * .3)); X = [-5.9 + 11.8 * i / nx for i in range(nx + 1)]; Y = [2.6 - 20.8 * j / ny for j in range(ny + 1)]
    H = {(i, j): (X[i] + q.uniform(-.4, .4) * (0 < i < nx), Y[j] + q.uniform(-.35, .35) * (0 < j < ny), g(X[i], Y[j]) + q.uniform(.0, .42) * (0 < i < nx and 0 < j < ny)) for i in range(nx + 1) for j in range(ny + 1)}; uv = lambda x, y, z: in_tile('rock', abs((x * .15) % 2 - 1), abs((y * .15) % 2 - 1))
    for i in range(nx):
        for j in range(ny): [to(t, (0, 0, 1), uv, True) for t in ((H[i, j], H[i + 1, j], H[i + 1, j + 1]), (H[i, j], H[i + 1, j + 1], H[i, j + 1]))]
    for k, (x, y, r) in enumerate(((-3.3, -.9, 1.75), (2.3, -2.9, 1.5), (4.1, .7, 1.0), (-.3, .9, 1.05), (-1.5, -5.4, 1.35), (4.2, -6.2, 1.1), (1.4, -8.6, 1.85), (-4.3, -8.3, 1.3), (-1.6, -11.6, 1.5), (4.1, -11.6, 1.35), (1.7, -14.3, 1.5), (-4.0, -14.4, 1.7), (-.9, -16.7, 1.05), (4.3, -16.4, 1.15))): boulder((x, y, g(x, y) + r * .2), r, 90 + k, cuts=8, sink=g(x, y) + .3)
def load():
    """the heap: gravel, and rocks half sunk in it"""
    nx, ny = 7, 12; q = random.Random(4); g = lambda x, y: 8.55 + 1.55 * max(0, 1 - (x / 5.6) ** 2) * (1 if -15.5 < y < .5 else .55); new(); X = [-6 + 12 * i / nx for i in range(nx + 1)]; Y = [3.1 - 21.9 * j / ny for j in range(ny + 1)]; H = {(i, j): (X[i] + q.uniform(-.3, .3) * (0 < i < nx), Y[j] + q.uniform(-.3, .3) * (0 < j < ny), g(X[i], Y[j]) + q.uniform(-.28, .28)) for i in range(nx + 1) for j in range(ny + 1)}
    uv = lambda x, y, z: in_tile('rock', abs((x * .16) % 2 - 1), abs((y * .16) % 2 - 1))
    for i in range(nx):
        for j in range(ny):
            a, b, c, d = H[i, j], H[i + 1, j], H[i + 1, j + 1], H[i, j + 1]
            for t in ((a, b, c), (a, c, d)): to(t, (0, 0, 1), uv, True)
    L = []
    while len(L) < 25:
        r = q.uniform(1.7, 2.7) if len(L) < 13 else q.uniform(.8, 1.3); x, y = q.uniform(-5.1, 5.1) * (1 - r * .1), q.uniform(-17.3, 1.6)
        if all(math.hypot(x - a, y - b) > .66 * (r + s) for a, b, _, s in L): L.append((x, y, g(x, y) + r * q.uniform(-.12, .22), r))
    for k, c in enumerate(L): boulder(c[:3], c[3], 60 + k, sink=g(c[0], c[1]) - .1)

def wheel():
    """the whole wheel, tyre and rim, in the game's units, its middle at 0, outside +x: a quarry tyre with deep lugs, a dished rim, rusty brown, ten nuts. Nothing on it runs round but what is round"""
    n, R, W = 32, TYRE * SIZE, WIDE * SIZE; prof = [(.50, -.62), (.54, -1.0), (.78, -1.0), (.90, -.92), (.95, -.78), (.95, .78), (.90, .92), (.77, 1.0), (.57, 1.0), (.50, .90)]
    wh = lambda r, t, k=1.0: in_tile('wheel', .5 + .495 * k * r * math.cos(t), .5 + .495 * k * r * math.sin(t))
    place = lambda r, h, a: (h * W, r * R * math.cos(a), r * R * math.sin(a))
    def ring(a, b, f): K.lathe([a, b], n, place, f)
    new(); S0 = len(K.faces)
    for i in range(len(prof) - 1):
        a, b = prof[i], prof[i + 1]
        for k in range(n):
            t0, t1 = 2 * math.pi * k / n, 2 * math.pi * (k + 1) / n; p = [place(*a, t0), place(*a, t1), place(*b, t1), place(*b, t0)]; tread = i == 4
            uv = [in_tile('tread', (k % 8 + e) / 8, (h + .8) / 1.6) for (r, h), e in ((a, 0), (a, 1), (b, 1), (b, 0))] if tread else [wh(r, t) for (r, h), t in ((a, t0), (a, t1), (b, t1), (b, t0))]
            c = (0, .76 * R * math.cos((t0 + t1) / 2), .76 * R * math.sin((t0 + t1) / 2)); m = mul(tuple(map(sum, zip(*p))), .25); ok = dot(normal(p), sub(m, c)) > 0; face(p if ok else p[::-1], uv if ok else uv[::-1], True)
    N = 16
    for k in range(2 * N):      # lugs, left and right in turn, over the shoulder
        t = math.pi * k / N; s = 1 if k & 1 else -1; w, r1 = .122, 1.0; L = [(s * .02, -.10), (s * .55, .0), (s * .90, .05), (s * 1.0, .06)]; H = [r1, r1, .985, .90]; new(); rows = [[(h, t + e - w * .62), (h, t + e + w * .62)] for h, e in L]
        top = [[place(q, h, a) for h, a in r] for q, r in zip(H, rows)]; low = [[place(q - (.07 if i < 3 else .03), h, a) for h, a in r] for i, (q, r) in enumerate(zip(H, rows))]; c = place(.86, s * .5, t)
        def lug(p, u): m = mul(tuple(map(sum, zip(*p))), 1 / len(p)); ok = dot(normal(p), sub(m, c)) > 0; uv = [in_tile('tread', *e) for e in u]; face(p if ok else p[::-1], uv if ok else uv[::-1], False)
        for i in range(3):
            lug([top[i][0], top[i][1], top[i + 1][1], top[i + 1][0]], ((.05, .06 + .1 * i), (.2, .06 + .1 * i), (.2, .15 + .1 * i), (.05, .15 + .1 * i)))
            for e in (0, 1): lug([top[i][e], low[i][e], low[i + 1][e], top[i + 1][e]], ((.7, .4), (.75, .4), (.75, .6), (.7, .6)))
        lug([top[0][0], top[0][1], low[0][1], low[0][0]], ((.7, .4), (.8, .4), (.8, .5), (.7, .5)))
    rim = [(.50, .90), (.505, .97), (.475, .92), (.445, .50), (.39, .29), (.29, .27), (.24, .58), (.15, .70), (0, .72)]; new()
    for i in range(len(rim) - 1):
        a, b = rim[i], rim[i + 1]
        for k in range(n):
            t0, t1 = 2 * math.pi * k / n, 2 * math.pi * (k + 1) / n; p = [place(*a, t0), place(*a, t1), place(*b, t1), place(*b, t0)][:3 if b[0] == 0 else 4]; uv = [wh(r, t) for (r, h), t in ((a, t0), (a, t1), (b, t1), (b, t0))][:len(p)]; d = (b[1] - a[1], a[0] - b[0]); m = (t0 + t1) / 2; want = (d[1] + 1e-6, d[0] * math.cos(m), d[0] * math.sin(m)); ok = dot(normal(p), want) > 0; face(p if ok else p[::-1], uv if ok else uv[::-1], True)
    for k in range(10): a = 2 * math.pi * k / 10; c = place(.352, .29, a); K.lathe([(.075, 0), (0, .15)], 6, lambda r, h, b, c=c: (c[0] + h, c[1] + r * math.cos(b), c[2] + r * math.sin(b)), lambda i, s, t: in_tile('rust', t, s))
    new(); p = [place(.52, -.62, 2 * math.pi * k / n) for k in range(n)]; face(p if normal(p)[0] < 0 else p[::-1], [wh(.45, 2 * math.pi * k / n) for k in (range(n) if normal(p)[0] < 0 else range(n)[::-1])], False)
def rock(): boulder((0, 0, 0), 1.15, 11, 'hot', shape=lambda *p: p)      # what is thrown, one unit in radius: src/our_weapons.cpp gives each its size

# ---- the paint
Z, S = K.Z, K.S; KHAKI, BROWN, GREEN = (124, 114, 82), (102, 86, 60), (90, 89, 60)
def camo(w, h, seed, much=.5, patches=True, base=KHAKI):
    """worn khaki with patches of brown and dark green, dust, runs of grime, rust that breaks out"""
    a, b = coat(w, h, base, seed, .45); b = b.point(lambda v: int(v * .42))
    if patches:
        for c, i, cut in ((GREEN, 1, 158), (BROWN, 2, 164), ((146, 138, 98), 3, 166)): m = grain(w, h, seed + 40 * i, ((150, .55), (56, .3), (22, .15))).filter(ImageFilter.GaussianBlur(3)).point(lambda v, cut=cut: max(0, min(150, (v - cut) * 16))); laid(a, c, m)
    laid(a, (160, 148, 112), grain(w, h, seed + 11, ((130, .6), (34, .4))).point(lambda v: max(0, v - 128))); laid(a, (58, 50, 34), streaks(w, h, seed + 12, 6).point(lambda v: int(v * .40))); laid(a, (122, 74, 34), streaks(w, h, seed + 15, 10, 1.6).point(lambda v: max(0, v - 96) // 2))
    m = grain(w, h, seed + 13, ((90, .45), (24, .33), (7, .22))).point(lambda v: max(0, min(255, int((v - 202 + 30 * much) * 8)))); eaten(a, b, m, seed + 14); return a, b
def rivet(a, pts, r=5):
    d = ImageDraw.Draw(a)
    for x, y in pts: d.ellipse((x - r, y - r + 2, x + r + 1, y + r + 3), fill=(44, 38, 26)); d.ellipse((x - r, y - r, x + r, y + r), fill=(120, 112, 76)); d.ellipse((x - r * .5, y - r * .7, x + r * .3, y), fill=(190, 182, 140))
def line(d, p, w=5): d.line([(x + 3, y + 3) for x, y in p], fill=(176, 168, 124), width=2); d.line(p, fill=(34, 29, 19), width=w, joint='curve')
def paint(path):
    im, sh = Image.new('RGB', (S, S), (80, 76, 54)), Image.new('L', (S, S), 40); size = lambda n: (T[n][2] * Z, T[n][3] * Z)
    def lay(name, a, b=40): x, y, w, h = (v * Z for v in T[name]); im.paste(a, (x, y)); sh.paste(b, (x, y, x + w, y + h) if isinstance(b, int) else (x, y))
    r = random.Random(5); lay('camo', *camo(*size('camo'), 501, .3))
    # hood and door from the side: ahead is right
    w, h = size('cabside'); a, b = camo(w, h, 511, .3); X = lambda y: (y - SIDE_Y[0]) / (SIDE_Y[1] - SIDE_Y[0]) * w; Y = lambda z: (1 - (z - SIDE_Z[0]) / (SIDE_Z[1] - SIDE_Z[0])) * h; at = lambda *q: [(X(y), Y(z)) for y, z in q]
    m = Image.new('L', (w, h)); d = ImageDraw.Draw(m); [d.line(at((y, z), (y + .06, z - l)), fill=230, width=k) for y, z, l, k in ((11.75, 6.4, 2.4, 18), (7.4, 4.0, 1.6, 14), (15.0, 2.2, 1.6, 18))]; d.line(at((6.6, -.6), (15.5, -.6)), fill=200, width=26); eaten(a, b, m.filter(ImageFilter.GaussianBlur(9)), 512)
    d = ImageDraw.Draw(a); line(d, at((11.3, 8.2), (11.3, 1.5), (10.9, .9), (7.75, .9), (7.55, 1.4), (7.55, 8.2))); line(d, at((11.6, 8.3), (11.6, -.9)), 4); line(d, at((14.75, 7.6), (14.75, -.8)), 4); line(d, at((11.7, 5.2), (14.7, 5.2)), 4); q = at((12.1, 4.9), (14.5, 4.9), (14.5, 3.35), (12.1, 3.35)); d.polygon(q, fill=None); line(d, q + q[:1], 3)
    rivet(a, at(*[(11.95 + .5 * k, 7.0) for k in range(6)], *[(14.98, -.4 + .62 * k) for k in range(12)], *[(6.95, -.4 + .62 * k) for k in range(13)], *[(11.42, .2 + .62 * k) for k in range(12)]), 6)
    q = at((8.0, 3.9), (10.6, 3.9), (10.6, 2.9), (8.0, 2.9)); n = Image.new('L', (w, h)); N = ImageDraw.Draw(n); K.T = T
    for k in range(5): N.polygon(at((8.0 + .56 * k, 2.6), (8.3 + .56 * k, 2.6), (8.6 + .56 * k, 3.3), (8.3 + .56 * k, 3.3)), fill=210)      # worn warning stripes on the door
    laid(a, (188, 142, 40), ImageChops.multiply(n, grain(w, h, 513, ((30, .6), (7, .4))).point(lambda v: 255 if v > 104 else 40))); lay('cabside', a, b)
    # the bed from the side: rivets, the band, rust that ran from the seams
    w, h = size('bedside'); a, b = camo(w, h, 521, .3); X = lambda y: (y - BED_Y[0]) / (BED_Y[1] - BED_Y[0]) * w; Y = lambda z: (1 - (z - BED_Z[0]) / (BED_Z[1] - BED_Z[0])) * h; at = lambda *q: [(X(y), Y(z)) for y, z in q]
    m = Image.new('L', (w, h)); d = ImageDraw.Draw(m); d.line(at((-19.3, BAND), (4.2, BAND)), fill=170, width=9); [d.line(at((y, BAND), (y + .1, BAND - l)), fill=230, width=k) for y, l, k in ((-.6, 1.2, 10), (-3.4, 1.7, 13), (-6.2, .9, 10), (-9.0, 2.0, 13), (-12.0, 1.3, 10), (-16.4, .7, 12))]; d.line(at(*BELLY[1:-1]), fill=215, width=14); eaten(a, b, m.filter(ImageFilter.GaussianBlur(8)), 522); laid(a, (150, 96, 44), ImageChops.multiply(streaks(w, h, 523, 7, 2.4), down(a, .7)).point(lambda v: int(v * .55)))
    n = Image.new('L', (w, h)); N = ImageDraw.Draw(n); [N.line(at((y + s * .42, BAND), (y + s * .28 + e, 2.6)), fill=170, width=9) for y, e in ((.9, .1), (-2.1, .05), (-4.9, 0), (-7.7, 0), (-10.5, -.06), (-13.3, -.12)) for s in (1, -1)]; laid(a, (44, 38, 24), n.filter(ImageFilter.GaussianBlur(5)))
    rivet(a, at(*[(3.6 - .62 * k, RIM - .35) for k in range(37)], *[(3.4 - .62 * k, BAND - .28) for k in range(36)], *[(a_[0] + (b_[0] - a_[0]) * t, a_[1] + (b_[1] - a_[1]) * t + .42) for a_, b_ in zip(BELLY[1:], BELLY[2:-1]) for t in (0, .33, .66)]), 5); lay('bedside', a, b)
    # the gate, its number in old white paint
    w, h = size('gate'); a, b = camo(w, h, 531, .35); d = ImageDraw.Draw(a); line(d, [(0, h * .14), (w, h * .14)], 4); rivet(a, [(14 + 34 * k, h * .07) for k in range(w // 34)], 5); n = Image.new('L', (w, h)); N = ImageDraw.Draw(n); u, v = w * .885, h * .30; k = h * .50
    N.line([(u, v + k * .18), (u + k * .2, v), (u + k * .2, v + k)], fill=255, width=11); N.line([(u + k * .86, v + k), (u + k * .86, v), (u + k * .45, v + k * .66), (u + k * 1.05, v + k * .66)], fill=255, width=11); laid(a, (30, 27, 20), ImageChops.multiply(n, grain(w, h, 532, ((20, .5), (6, .5))).point(lambda v: 235 if v > 84 else 30))); lay('gate', a, b)
    # pipes: khaki, a sleeve of bare violet steel on one end, a blue line between; brown burns
    w, h = size('pipe'); a, b = camo(w, h, 541, .6); x = int(w * .60); s, t = iron(w - x, h, 542, (58, 52, 60), (132, 122, 134)); laid(s, (110, 64, 42), grain(w - x, h, 543, ((40, .5), (11, .3), (4, .2))).point(lambda v: max(0, min(235, (v - 146) * 7)))); a.paste(s, (x, 0)); b.paste(100, (x, 0, w, h)); d = ImageDraw.Draw(a); d.line((x, 0, x, h), fill=(70, 82, 132), width=9); d.line((x - 7, 0, x - 7, h), fill=(168, 142, 62), width=5)
    m = Image.new('L', (w, h)); d = ImageDraw.Draw(m); [d.ellipse((u * w - k, v * h - k, u * w + k, v * h + k * 1.5), fill=240) for u, v, k in ((.05, .3, 30), (.22, .7, 26), (.36, .15, 34), (.5, .5, 24), (.12, .9, 30), (.44, .85, 26))]; d.rectangle((0, 0, 16, h), fill=255); d.rectangle((w - 16, 0, w, h), fill=255); eaten(a, b, m.filter(ImageFilter.GaussianBlur(9)), 544); lay('pipe', a, b)
    w, h = size('pipein'); a = tint(grain(w, h, 551, ((40, .5), (10, .5))), (44, 20, 14), (150, 84, 62)); laid(a, (14, 9, 8), Image.linear_gradient('L').transpose(Image.ROTATE_90).resize((w, h)).point(lambda v: min(250, int(v * 1.1)))); lay('pipein', a, 24)
    # bumper: dark blue, eaten by brown rust
    w, h = size('blue'); a, b = coat(w, h, (30, 54, 60), 561, .8); laid(a, (14, 22, 28), streaks(w, h, 562, 6).point(lambda v: int(v * .6))); m = grain(w, h, 563, ((60, .4), (18, .35), (5, .25))).point(lambda v: max(0, min(255, (v - 146) * 6))); eaten(a, b, m, 564); laid(a, (150, 146, 128), grain(w, h, 565, ((90, .3), (5, .4), (3, .3))).point(lambda v: max(0, v - 186) * 3)); lay('blue', a, b.point(lambda v: int(v * .6)))
    a, b = iron(*size('steel'), 571, (58, 56, 56), (128, 122, 116)); laid(a, (112, 66, 36), grain(*size('steel'), 572, ((44, .5), (12, .3), (4, .2))).point(lambda v: max(0, min(240, (v - 136) * 6)))); lay('steel', a, b.point(lambda v: v // 2)); a, b = iron(*size('grey'), 573, (92, 94, 100), (164, 166, 172)); laid(a, (124, 84, 50), grain(*size('grey'), 574, ((30, .5), (8, .5))).point(lambda v: max(0, v - 160) * 5)); w, h = size('grey'); rivet(a, [(16 + 40 * k, h * .5) for k in range(w // 40)], 5); lay('grey', a, b.point(lambda v: v // 2))
    a, b = coat(*size('yellow'), (140, 124, 66), 575, .8); laid(a, (88, 52, 28), grain(*size('yellow'), 576, ((40, .5), (10, .5))).point(lambda v: max(0, min(240, (v - 148) * 6)))); laid(a, (40, 34, 22), streaks(*size('yellow'), 577, 5).point(lambda v: int(v * .4))); lay('yellow', a, 48)
    a, b = iron(*size('gun'), 581, (40, 42, 48), (112, 116, 126)); laid(a, (92, 58, 36), grain(*size('gun'), 582, ((26, .5), (7, .5))).point(lambda v: max(0, v - 156) * 4)); lay('gun', a, b); w, h = size('rust'); a = tint(grain(w, h, 583, ((60, .4), (16, .35), (4, .25))), (50, 28, 16), (150, 92, 50)); lay('rust', a, 40)
    w, h = size('brass'); a = tint(grain(w, h, 584), (104, 76, 30), (198, 158, 82)); d = ImageDraw.Draw(a); [(d.line((x, 0, x, h), fill=(40, 28, 14), width=6), d.line((x + 9, 0, x + 9, h), fill=(236, 208, 140), width=3)) for x in range(0, w, 20)]; lay('brass', a, 150)
    w, h = size('grille'); a = tint(grain(w, h, 585), (5, 5, 6), (22, 22, 23)); d = ImageDraw.Draw(a); [d.line((x, 0, x, h), fill=(34, 33, 32), width=2) for x in range(0, w, 10)]; lay('grille', a, 24)
    w, h = size('dark'); lay('dark', tint(grain(w, h, 586), (13, 12, 12), (38, 36, 34)), 22); lay('side_in', tint(grain(*size('side_in'), 587), (38, 34, 26), (94, 86, 64)), 24)
    w, h = size('plate'); a, b = iron(w, h, 588, (62, 60, 58), (126, 122, 116)); d = ImageDraw.Draw(a)      # tread plate
    for j in range(h // 16 + 1):
        for i in range(w // 16 + 1): x, y, s = i * 16 + 8 * (j & 1), j * 16, 5 if (i + j) & 1 else -5; d.line((x - 5, y - s, x + 5, y + s), fill=(176, 170, 160), width=4); d.line((x - 4, y - s + 3, x + 6, y + s + 3), fill=(42, 38, 34), width=2)
    laid(a, (104, 62, 34), grain(w, h, 589, ((30, .5), (8, .5))).point(lambda v: max(0, v - 140) * 4)); lay('plate', a, 22)
    w, h = size('seat'); a = tint(grain(w, h, 590, ((40, .4), (9, .3), (3, .3))), (34, 28, 22), (84, 70, 54)); d = ImageDraw.Draw(a); [(d.line((x, 0, x, h), fill=(18, 15, 12), width=5), d.line((x + 5, 0, x + 5, h), fill=(104, 90, 70), width=2)) for x in range(14, w, 34)]; laid(a, (168, 150, 116), grain(w, h, 591, ((24, .5), (5, .5))).point(lambda v: max(0, v - 178) * 6)); lay('seat', a, 24)
    w, h = size('dash'); a = tint(grain(w, h, 592), (30, 28, 24), (76, 72, 60)); d = ImageDraw.Draw(a)
    for x, k in ((.60, .25), (.72, .30), (.86, .25), (.48, .16)): c = (w * x, h * .48); k *= h; d.ellipse((c[0] - k - 4, c[1] - k - 4, c[0] + k + 4, c[1] + k + 4), fill=(120, 114, 100)); d.ellipse((c[0] - k, c[1] - k, c[0] + k, c[1] + k), fill=(16, 16, 15)); [d.line((c[0] + k * .7 * math.cos(t / 3), c[1] + k * .7 * math.sin(t / 3), c[0] + k * .9 * math.cos(t / 3), c[1] + k * .9 * math.sin(t / 3)), fill=(220, 214, 190), width=2) for t in range(7, 21)]; d.line((*c, c[0] - k * .6, c[1] - k * .5), fill=(214, 60, 30), width=4)
    d.rectangle((w * .06, h * .2, w * .34, h * .75), fill=(44, 42, 36), outline=(18, 17, 14), width=4); [d.ellipse((w * (.38 + .035 * i) - 5, h * .3 - 5, w * (.38 + .035 * i) + 5, h * .3 + 5), fill=c) for i, c in enumerate(((180, 40, 26), (190, 150, 40), (60, 140, 60)))]; lay('dash', a, 40)
    w, h = size('stack'); a, b = iron(w, h, 593, (70, 64, 60), (136, 126, 116)); laid(a, (120, 70, 38), grain(w, h, 594, ((36, .5), (10, .5))).point(lambda v: max(0, min(235, (v - 128) * 6)))); laid(a, (18, 16, 15), down(a).point(lambda v: max(0, v - 196) * 4)); lay('stack', a, 60)
    w, h = size('chrome'); a = Image.new('RGB', (w, h)); d = ImageDraw.Draw(a)
    for y in range(h): v = .5 + .5 * math.sin(y / h * 8.2 + .4); c = int(66 + 126 * v); d.line((0, y, w, y), fill=(c, c - 2, c - 6))
    laid(a, (92, 58, 34), grain(w, h, 595, ((24, .5), (6, .5))).point(lambda v: max(0, v - 150) * 4)); lay('chrome', a, 150)
    w, h = size('lamp'); a = Image.new('RGB', (w, h), (120, 120, 112)); d = ImageDraw.Draw(a); c = w / 2; [d.ellipse((c - k, c - k, c + k, c + k), fill=(int(158 + 94 * (1 - k / c)), int(152 + 88 * (1 - k / c)), int(124 + 82 * (1 - k / c)))) for k in range(int(c), 0, -1)]; [d.line((x, 0, x, h), fill=(150, 146, 128), width=2) for x in range(0, w, 11)]; lay('lamp', a, 235)
    w, h = size('red'); a = Image.new('RGB', (w, h), (104, 8, 10)); d = ImageDraw.Draw(a); [d.ellipse((w / 2 - k, h * .5 - k * .8, w / 2 + k, h * .5 + k * .8), fill=(int(116 + 126 * (1 - k / w * 1.8)), 16, 20)) for k in range(int(w * .52), 0, -1)]; [d.line((0, y, w, y), fill=(62, 8, 10), width=3) for y in range(6, h, 13)]; lay('red', a, 235)
    w, h = size('amber'); a = Image.new('RGB', (w, h), (196, 120, 40)); d = ImageDraw.Draw(a); [d.ellipse((w / 2 - k, h / 2 - k * .6, w / 2 + k, h / 2 + k * .6), fill=(255, int(150 + 80 * (1 - k / w * 1.8)), int(60 + 110 * (1 - k / w * 1.8)))) for k in range(int(w * .52), 0, -1)]; lay('amber', a, 235)
    # rock: grey, layered, cracks, light on the edges
    w, h = size('rock'); g = grain(w, h, 601, ((110, .30), (40, .28), (14, .22), (4, .20))); a = tint(g, (52, 51, 52), (138, 135, 131)); l = noise(w // 2, 14, 1, 602).resize((w * 2, h * 2), Image.BICUBIC).rotate(24).crop((w // 2, h // 2, w // 2 + w, h // 2 + h)); laid(a, (34, 33, 34), l.point(lambda v: max(0, 104 - v))); laid(a, (164, 159, 152), l.point(lambda v: max(0, v - 160))); laid(a, (112, 94, 70), grain(w, h, 603, ((90, .6), (24, .4))).point(lambda v: max(0, v - 140))); d = ImageDraw.Draw(a)
    for _ in range(12):
        x, y, t = r.randrange(w), r.randrange(h), r.uniform(0, 6.3); p = [(x, y)]
        for _ in range(r.randrange(3, 9)): t += r.gauss(0, .5); x += 26 * math.cos(t); y += 26 * math.sin(t); p.append((x, y))
        d.line([(u + 2, v + 2) for u, v in p], fill=(132, 128, 122), width=2); d.line(p, fill=(44, 43, 44), width=2)
    lay('rock', a, 24)
    # the same stone, heated: what is thrown glows in its cracks
    w, h = size('hot'); b = a.crop((100, 100, 100 + w, 100 + h)); g = noise(w, 9, 1, 621).resize((w, h)).filter(ImageFilter.GaussianBlur(3)); l = grain(w, h, 622, ((70, .6), (24, .4))); m = ImageChops.lighter(g.point(lambda v: max(0, 255 - abs(v - 128) * 9)), l.point(lambda v: max(0, 255 - abs(v - 128) * 11))); laid(b, (70, 18, 8), m.filter(ImageFilter.GaussianBlur(9)).point(lambda v: min(255, int(v * 1.5)))); laid(b, (226, 74, 14), m.filter(ImageFilter.GaussianBlur(3))); laid(b, (255, 206, 96), m.point(lambda v: max(0, v - 150) * 2)); lay('hot', b, 24)
    # tyres: grey with dust, the lugs lighter; the wheel from outside
    w, h = size('tread'); a = tint(grain(w, h, 611, ((40, .5), (8, .5))), (24, 24, 26), (64, 63, 63)); laid(a, (112, 98, 74), grain(w, h, 612, ((60, .5), (14, .5))).point(lambda v: max(0, v - 136))); lay('tread', a, 22)
    w, h = size('wheel'); a = tint(grain(w, h, 613, ((50, .4), (12, .35), (4, .25))), (30, 30, 33), (74, 73, 75)); b = Image.new('L', (w, h), 22); c, k = w / 2, w / 2 * .99; pt = lambda q, t: (c + q * k * math.cos(t), c + q * k * math.sin(t)); ring = lambda q: (c - q * k, c - q * k, c + q * k, c + q * k)
    laid(a, (124, 106, 78), grain(w, h, 614, ((60, .5), (16, .3), (5, .2))).point(lambda v: max(0, v - 126))); d = ImageDraw.Draw(a)
    for i in range(20): t = 2 * math.pi * i / 20; d.line([pt(.80, t), pt(.94, t + .03)], fill=(18, 18, 19), width=8); d.line([pt(.80, t + .035), pt(.94, t + .065)], fill=(96, 92, 84), width=3)
    for i, word in enumerate(((.68, .5, 9), (.68, 3.6, 7))):      # raised letters on the side, worn off: short strokes
        for j in range(word[2]): t = word[1] + .11 * j; d.line([pt(word[0] - .035, t), pt(word[0] + .035, t + .02)], fill=(112, 108, 100), width=6); d.line([pt(word[0] - .035 + .07 * (j & 1), t), pt(word[0] - .035 + .07 * (j & 1), t + .06)], fill=(112, 108, 100), width=5)
    m = Image.new('L', (w, h)); ImageDraw.Draw(m).ellipse(ring(.525), fill=255); rim = tint(grain(w, h, 615, ((50, .45), (14, .33), (4, .22))), (46, 31, 20), (124, 86, 50)); laid(rim, (30, 18, 12), grain(w, h, 616, ((36, .5), (10, .3), (4, .2))).point(lambda v: max(0, v - 146) * 4)); laid(rim, (140, 108, 64), grain(w, h, 617, ((44, .6), (9, .4))).point(lambda v: max(0, v - 160) * 4)); a.paste(rim, (0, 0), m); b.paste(44, (0, 0, w, h), m); d = ImageDraw.Draw(a)
    for i in range(5): t = 2 * math.pi * i / 5 + .3; d.polygon([pt(.40, t - .10), pt(.455, t - .09), pt(.455, t + .09), pt(.40, t + .10)], fill=(12, 9, 8)); d.line([pt(.455, t - .09), pt(.455, t + .09)], fill=(186, 140, 82), width=3)
    [d.line([pt(q, t), pt(q + .05, t + e)], fill=(158, 124, 78), width=g) for q, t, e, g in ((.46, .9, .1, 9), (.45, 2.6, .14, 11), (.47, 4.4, .08, 8))]; d.ellipse(ring(.10), fill=(64, 44, 28)); d.line([pt(.09, .8), pt(.09, 3.94)], fill=(176, 128, 70), width=9); lay('wheel', a, b); K.save(im, sh, path)
def build():
    """the parts in their order: (name of the object, faces before it). The last two move"""
    nose(); house(); inside(); pipes(); bumper(); K.both(fender); K.both(locker); K.both(gatling); stack(); frame(); at = [('truck', 0), ('bed', len(K.faces))]; bed(); rest(); at.append(('load', len(K.faces))); load(); return at
if __name__ == '__main__':
    K.T = T; to_ = sys.argv[1] if len(sys.argv) > 1 else os.path.join(K.HERE, 'data', 'cars', 'manslaug'); os.makedirs(to_, exist_ok=True); only = sys.argv[2:]
    if not only or 'body' in only:
        K.faces.clear(); at = build(); parts = [K.faces[a:b] for (_, a), b in zip(at, [n for _, n in at[1:]] + [len(K.faces)])]; parts = [refine(p, .034) if n != 'load' else p for (n, _), p in zip(at, parts)]; K.faces[:] = sum(parts, []); f = os.path.join(to_, 'body.obj'); K.write(f, 'manslaughter.py', sum(map(len, parts[:-1])))
        L = open(f).read().split('\n'); i = next(k for k, l in enumerate(L) if l.startswith('f ')); j = 0; o = []
        for (n, _), p in zip(at, parts): o += ['o ' + n] + L[i + j:i + j + len(p)]; j += len(p); print('  %s: %d triangles' % (n, sum(len(q) - 2 for q, *_ in p)))
        open(f, 'w', newline='\n').write('\n'.join(L[:i] + o) + '\n')
    for name, make in (('wheel', wheel), ('shot', rock)):
        if not only or name in only: K.faces.clear(); make(); K.write(os.path.join(to_, name + '.obj'), 'manslaughter.py')
    if not only or 'paint' in only: paint(os.path.join(to_, 'paint.dds'))
