# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Makes our vehicle Brimstone from nothing but this file (and the building blocks in trapper.py and spectre.py): data/cars/brimston/body.obj, wheel.obj, shot.obj and paint.dds. A preacher's coupe pickup of the seventies: dirty white, eaten by rust, shot full of
holes; stained glass in the windows, broken where the driver looks out; a wooden cross with a point on each door, a long bloody stake along the hood and out over the bumper; a gatling gun on the right wall of the bed, and in the bed somebody wrapped in cloth.
Everything here is said in units of its own, y 0 at the doors' middle, z -2.92 the ground; P puts it onto the wheels of the base esport (Kamikaze).
  python tools/cars/brimstone.py [OUTDIR]"""
import math, os, random, sys
from PIL import Image, ImageChops, ImageDraw, ImageFilter
import trapper as K
from trapper import add, sub, mul, dot, normal, face, in_tile, new, grain, laid, noise, tint
from spectre import curve, coat, iron
from round import body as round_off
WX, WY, AT_Y, AT_Z = .87, .7906, -.243, .0786
def P(x, y, z): return (WX * x, WY * y + AT_Y, WY * z + AT_Z)
def back(p): return (p[0] / WX, (p[1] - AT_Y) / WY, (p[2] - AT_Z) / WY)
HUB_F, HUB_R, HUB_Z = 6.17, -4.74, -1.40
DEEP = 48
SIDE_Y, SIDE_Z, TOP_Y, TOP_X = (-9.4, 9.4), (-1.65, 2.9), (-2.9, 9.4), (-3.35, 3.35)
T = dict(side=(0, 0, 740, 180), top=(0, 180, 502, 300), white=(740, 0, 284, 170), bed=(502, 180, 238, 238), glass=(740, 170, 284, 80), glass_s=(740, 250, 142, 70), glass_r=(882, 250, 142, 70), wood=(740, 320, 284, 80), stake=(740, 400, 284, 80), wheel=(0, 480, 300, 300), rust=(300, 480, 260, 110), front=(300, 590, 260, 70),
         gun=(300, 660, 170, 100), brass=(470, 660, 90, 36), rope=(470, 696, 90, 64), dark=(560, 418, 180, 90), side_in=(560, 508, 180, 90), seat=(560, 598, 130, 90), dash=(560, 688, 150, 60), chrome=(300, 760, 120, 50), lamp=(420, 760, 64, 64), red=(484, 760, 50, 90), cloth=(740, 480, 170, 130), post=(534, 760, 50, 90), dirt=(584, 748, 156, 100), iron=(300, 810, 120, 60),
         man_head=(740, 610, 284, 284), man_coat=(0, 780, 244, 244), man_legs=(300, 872, 150, 150), man_hand=(452, 872, 142, 142), man_hand2=(596, 872, 142, 142), man_shoe=(740, 896, 128, 128), man_tnt=(870, 896, 128, 128))
def flat(p, name, smooth=False, turn=False): K.flat(p, name, DEEP, turn, smooth)
def shell(p, smooth=True):
    n, q = normal(p), [back(a) for a in p]
    if abs(n[0]) > .6: face(p, [in_tile('side', (b - SIDE_Y[0]) / (SIDE_Y[1] - SIDE_Y[0]), 1 - (c - SIDE_Z[0]) / (SIDE_Z[1] - SIDE_Z[0]), 1) for a, b, c in q], smooth)
    elif n[2] > .3 and min(b for _, b, _ in q) > TOP_Y[0]: face(p, [in_tile('top', (b - TOP_Y[0]) / (TOP_Y[1] - TOP_Y[0]), (a - TOP_X[0]) / (TOP_X[1] - TOP_X[0]), 1) for a, b, c in q], smooth)
    else: flat(p, 'white', smooth)
def out(p, c, name=None, smooth=False):
    """the face p turned away from the point c, on a piece of a general picture, or None: on the pictures of side and top. A face without area is left out"""
    q = []
    for a in p:
        if not q or math.dist(a, q[-1]) > 1e-4: q.append(a)
    if len(q) > 1 and math.dist(q[0], q[-1]) < 1e-4: q.pop()
    if len(q) < 3: return
    m = mul(tuple(map(sum, zip(*q))), 1 / len(q)); q = q if dot(normal(q), sub(m, c)) > 0 else q[::-1]
    if name: flat(q, name, smooth)
    else: shell(q, smooth)
def to(p, d, name=None, smooth=False):
    """the same, turned the way d"""
    m = mul(tuple(map(sum, zip(*p))), 1 / len(p)); out(p, sub(m, d), name, smooth)
def box(lo, hi, name, bevel=.03, turn=False, frame=None): f = frame or (lambda p: p); K.box(lo, hi, name, bevel, turn, lambda p: P(*f(p)), DEEP)
def tube(path, r, name, sides=6, caps=True): K.tube([P(*p) for p in path], [.8 * a for a in r] if isinstance(r, (list, tuple)) else .8 * r, name, sides, caps)
def round_(prof, c, axis, sides, name, turn=0):
    """a round part: (radius, along) about the place c, in game units, along x, y or z"""
    k = 'xyz'.index(axis); u, v = (k + 1) % 3, (k + 2) % 3; L = sum(math.dist(a, b) for a, b in zip(prof, prof[1:])) or 1; at = [0]
    for a, b in zip(prof, prof[1:]): at.append(at[-1] + math.dist(a, b))
    def place(r, h, a): p = list(c); p[k] += h; p[u] += r * math.cos(a + turn); p[v] += r * math.sin(a + turn); return tuple(p)
    K.lathe(prof, sides, place, lambda i, s, t: in_tile(name, t, at[i + s] / L))

# ---- the hull: lines along the car, (y, value). The body's side from the rail of hood and bed down to the sill
RAIL_X = [(9.2, 2.98), (8.8, 3.0), (8.3, 3.02), (7.5, 3.12), (6.5, 3.18), (4, 3.22), (-8.6, 3.22), (-9.05, 3.12)]
RAIL_Z = [(9.2, .50), (8.8, .74), (8.3, .86), (7.5, 1.0), (6.5, 1.07), (5.5, 1.12), (3.6, 1.17), (.5, 1.27), (-1.2, 1.34), (-2.6, 1.42), (-5, 1.38), (-8.3, 1.32), (-8.7, 1.16), (-9.05, .92)]
WAIST = [(9.2, 3.12), (8.3, 3.37), (7.5, 3.54), (6.5, 3.60), (4, 3.62), (0, 3.62), (-2, 3.63), (-3.5, 3.67), (-5, 3.71), (-6.5, 3.67), (-8, 3.63), (-9.05, 3.60)]
FOOT = [(9.2, -.66), (8.8, -.80), (8.3, -1.10), (7.8, -1.32), (4, -1.44), (2, -1.50), (-2.6, -1.51), (-6.4, -1.44), (-9.05, -1.22)]
ARCH = ((HUB_F, 1.92, .40), (HUB_R, 1.90, .36))      # middle, half as long, how high its top
def arch(y):
    for m, a, top in ARCH:
        k = (y - m) / a
        if abs(k) < 1: return HUB_Z - .35 + (top - HUB_Z + .35) * (1 - abs(k) ** 2.3) ** (1 / 2.3)
    return -9
def side_line(y):
    rx, rz, w, f = (curve(y, L) for L in (RAIL_X, RAIL_Z, WAIST, FOOT)); d = w - rx
    L = [(rx, rz), (rx + d * .45, rz - .10), (rx + d * .82, rz - .33 * (rz + .2) / 1.2 - .1), (w, min(rz - .3, .38)), (w, -.22), (w - .07, max(f + .22, -.86)), (w - .33 * min(1, max(.35, (9.3 - y) / 1.2)), f)]; cut = arch(y)
    if cut > f:      # over a wheel: what is lower than the opening ends at it
        for i in range(1, 7):
            if L[i][1] < cut <= L[i - 1][1]: t = (L[i - 1][1] - cut) / (L[i - 1][1] - L[i][1]); e = (L[i - 1][0] + (L[i][0] - L[i - 1][0]) * t, cut); L[i:] = [e] * (7 - i); break
    return [P(x, y, z) for x, z in L]
def spread(m, a, n=16): return [m + a * math.sin(math.pi / 2 * (2 * i / n - 1)) for i in range(n + 1)]
FLAP = (-7.35, -3.35)      # the upper part of the bed's wall opens there (car.json: flaps)
def sides():
    """right side: the skin, the inner side of the wheel houses with a rolled lip"""
    Y = sorted({9.2, 8.9, 8.6, 8.3, 4.0, 3.2, 2.4, 1.4, .4, -.6, -1.5, -2.2, -2.8, FLAP[1], FLAP[0], -7.9, -8.3, -8.7, -9.05, *[m + s * (a + .012) for m, a, _ in ARCH for s in (1, -1)], *(y for m, a, _ in ARCH for y in spread(m, a * .999))}, reverse=True); L = [side_line(y) for y in Y]; new()
    for i, (a, b) in enumerate(zip(L, L[1:])):
        y = (Y[i] + Y[i + 1]) / 2
        for k in range(6):
            if side.right != 0 and FLAP[0] < y < FLAP[1] and k < 2: continue
            out([a[k], a[k + 1], b[k + 1], b[k]], P(0, y, -.3), smooth=True)
    for m, a, top in ARCH:
        new(); E = [side_line(y)[6] for y in spread(m, a * .999)]; lip = [add(e, (-.07, 0, -.035)) for e in E]; deep = [(P(1.75, 0, 0)[0], e[1], e[2] + .05) for e in E]
        for i in range(len(E) - 1):
            c = P(3, m, HUB_Z)
            for u, v, n in ((E, lip, 'white'), (lip, deep, 'dark')): q = [u[i], v[i], v[i + 1], u[i + 1]]; to(q, sub(c, mul(add(q[0], q[2]), .5)), n, True)
        new(); mid = P(1.75, m, HUB_Z); [to([mid, deep[i], deep[i + 1]], (1, 0, 0), 'dark') for i in range(len(E) - 1)]
def side(): sides()
side.right = 1
def flap():
    """the part of the wall that opens over the missiles, right side, a little proud of the skin; and what is seen in the wall when it is open"""
    y0, y1 = FLAP; Y = [y0 + .03, (2 * y0 + y1) / 3, (y0 + 2 * y1) / 3, y1 - .03]; L = [side_line(y) for y in Y]; new(); o = (.012, 0, .012)
    rows = [[P(2.86, y, curve(y, RAIL_Z) - .02)] + [add(q, o) for q in l[:3]] for y, l in zip(Y, L)]
    for a, b in zip(rows, rows[1:]):
        for k in range(3): out([a[k], a[k + 1], b[k + 1], b[k]], P(2.6, back(a[0])[1], .3), smooth=k > 0)
    a, b = rows[0], rows[-1]
    for k in range(3): u = [add(q, (-.03 if k else 0, 0, -.06)) for q in (a[k], a[k + 1], b[k + 1], b[k])]; to(u, sub(P(2.8, back(a[0])[1], .2), mul(add(u[0], u[2]), .5)), 'dark')
    for r, d in ((rows[0], (0, -1, 0)), (rows[-1], (0, 1, 0))):
        for k in range(3): to([r[k], r[k + 1], add(r[k + 1], (-.03, 0, -.06)), add(r[k], (0, 0, -.06))], d, 'white')
def well():
    y0, y1 = FLAP; new(); a, b = [(x, z) for x, z in ((2.86, 1.34), (2.86, .42), (3.58, .42), (3.58, .84))], None
    for (x0, z0), (x1, z1) in zip(a, a[1:]): out([P(x0, y0, z0), P(x0, y1, z0), P(x1, y1, z1), P(x1, y0, z1)], P(9 if x0 == x1 == 2.86 else 3.2 if x0 != x1 else -9, -5.3, 9 if x0 != x1 else z0), 'dark')
    for y, d in ((y0, 1), (y1, -1)): to([P(2.86, y, 1.34), P(2.86, y, .42), P(3.58, y, .42), P(3.58, y, .84), P(3.38, y, 1.2)], (0, d, 0), 'dark')
def bed():
    f, x, y0, y1 = .31, 2.83, -8.75, -2.6; new(); w = in_tile; uv = lambda q: in_tile('bed', (q[0] + x) / (2 * x), (y1 - q[1]) / (y1 - y0))
    for i in range(6): a, b = -x + x * i / 3, -x + x * (i + 1) / 3; q = [(a, y0, f), (b, y0, f), (b, y1, f), (a, y1, f)]; face([P(*p) for p in q], [uv(p) for p in q], False)
    def wall():
        Y = [y0, -8.3, FLAP[0], FLAP[1], y1]; z = lambda y: curve(y, RAIL_Z)
        for a, b in zip(Y, Y[1:]):
            new(); to([P(x, a, f), P(x, b, f), P(x, b, z(b) - .03), P(x, a, z(a) - .03)], (-1, 0, 0), 'white')
            if not (a == FLAP[0] and side.right): to([P(x, a, z(a) - .03), P(x, b, z(b) - .03), (side_line(b)[0]), (side_line(a)[0])], (0, 0, 1), 'white')
        tube([(x + .02, y, z(y) - .02) for y in (-8.5, -7.4, -5.4, -3.4, y1)], .05, 'iron', 5, False)
        for y in (-7.7, -5.2): box((x - .06, y - .07, f), (x + .02, y + .07, z(y) - .1), 'white', 0)
    K.both(wall); new(); to([P(-x, y1, f), P(x, y1, f), P(x, y1, 1.42), P(-x, y1, 1.42)], (0, -1, 0), 'white')
    to([P(-x, y1, 1.42), P(x, y1, 1.42), P(2.5, -1.66, 1.42), P(-2.5, -1.66, 1.42)], (0, 0, 1), 'white')      # the deck behind the window
    tube([(-x, y1, 1.42), (x, y1, 1.42)], .06, 'iron', 5, False); new()
    to([P(-x, y0, f), P(x, y0, f), P(x, -9.1, -.45), P(-x, -9.1, -.45)], (0, -1, .4), 'rust'); tube([(-x, y0, f - .02), (x, y0, f - .02)], .07, 'rust', 5, False)
    for s in (1, -1): box((s * 1.3 - .10, -6.0, f), (s * 1.3 + .10, -5.75, f + .05), 'iron', 0); tube([(s * 1.3 - .16, -5.9, f), (s * 1.3 - .10, -5.9, f + .22), (s * 1.3 + .10, -5.9, f + .22), (s * 1.3 + .16, -5.9, f)], .03, 'iron', 4, False)
def wrapped():
    """who lies in the bed: a bent body in cloth, tied with rope"""
    path = [(-.62, -3.15, .50), (-.80, -3.55, .60), (-1.02, -4.0, .62), (-1.05, -4.5, .60), (-.72, -5.0, .66), (-.25, -5.35, .64), (.18, -5.75, .56), (.20, -6.2, .52), (-.06, -6.65, .46), (-.2, -6.95, .40)]; r = [.16, .36, .38, .50, .56, .52, .42, .36, .27, .12]
    K.tube([P(*p) for p in path], [a * .92 for a in r], 'cloth', 8, True)
    for i in (2, 5, 8):
        a = path[i]; b = path[i - 1]; d = K.unit(sub(P(*a), P(*b))); u = K.unit(K.cross(d, (0, 0, 1))); v = K.cross(u, d); q = [add(P(*a), add(mul(u, (r[i] * .92 + .02) * math.cos(t)), mul(v, (r[i] * .92 + .02) * math.sin(t)))) for t in [2 * math.pi * k / 9 for k in range(10)]]; K.tube(q, .035, 'rope', 3, False)
def front():
    """hood, cowl, the grille between the lamps, bumper"""
    Z0 = [(9.2, .66), (8.8, .80), (8.3, .91), (7.5, 1.06), (6.5, 1.11), (5.5, 1.16), (4.5, 1.19), (3.6, 1.20), (3.3, 1.22)]; Y = [9.2, 9.0, 8.7, 8.3, 7.8, 7.0, 6.0, 5.02]; X = (1, .97, .90, .60, .27, 0)
    def pt(y, k): rx, rz, z = curve(y, RAIL_X), curve(y, RAIL_Z), curve(y, Z0); t = X[k]; return P(rx * t, y, z + (rz - z) * min(1, max(0, (t - .45) / .55)) ** 2.2 + (.035 if .1 < t < .93 and y > 4.9 else 0) * (y < 9.1))
    def half():
        new()
        for a, b in zip(Y, Y[1:]):
            for k in range(5): out([pt(a, k), pt(a, k + 1), pt(b, k + 1), pt(b, k)], P(0, a, -3), smooth=True)
        new(); C = [4.94, 4.2, 3.5, 3.28]      # the cowl
        for a, b in zip(C, C[1:]):
            for k in range(5): out([pt(a, k), pt(a, k + 1), pt(b, k + 1), pt(b, k)], P(0, a, -3), smooth=True)
        for k in range(5): to([pt(5.02, k), pt(5.02, k + 1), pt(4.94, k + 1), pt(4.94, k)], (0, 0, 1), 'dark')
        for y in (5.12, 4.84): K.tube([add(pt(y, k), (0, 0, .015)) for k in (1, 2, 3, 5)], .028, 'chrome', 4, False)
        # the face: the lip over the grille, the lamps' plate, set back
        new(); lip = [pt(9.2, k) for k in range(6)]; low = [add(p, (0, -.03, -.13)) for p in lip]; inner = [add(p, (0, -.24, -.02)) for p in low]
        for k in range(5): to([lip[k], lip[k + 1], low[k + 1], low[k]], (0, 1, 0), 'white'); to([low[k], low[k + 1], inner[k + 1], inner[k]], (0, 0, -1), 'dark')
        plate = lambda x, z: P(x, 8.90 + .20 * (z + .6), z); q = [(0, .45), (2.95, .33), (3.02, -.55), (0, -.62)]; p = [plate(*a) for a in q]; uv = [in_tile('front', .5 + x / 6.3, (.5 - z) / 1.15) for x, z in q]; ok = normal(p)[1] > 0; face(p if ok else p[::-1], uv if ok else uv[::-1], False)
        e = side_line(9.2); n_ = [add((P(2.93, 0, 0)[0], q[1], q[2]), (0, plate(0, back(q)[2])[1] - q[1], 0)) for q in e]; new()
        for k in range(6): to([e[k], e[k + 1], n_[k + 1], n_[k]], (0, 1, 0), 'white')      # the corner beside the lamps
        for z in (-.42, -.24, -.06, .12): box((0, 9.0, z - .03), (1.62, 9.12, z + .03), 'chrome', 0, frame=lambda p: (p[0], p[1] + .20 * (p[2] + .6) - .02, p[2]))
        box((1.62, 8.98, -.55), (1.72, 9.14, .30), 'chrome', 0, frame=lambda p: (p[0], p[1] + .20 * (p[2] + .6) - .03, p[2]))
        for x in (2.08, 2.70):
            c = plate(x, -.10); round_([(.30, -.05), (.29, .08), (.245, .05)], c, 'y', 18, 'chrome'); f = [(.245, .05), (.16, .10), (0, .125)]
            K.lathe(f, 18, lambda r, h, a: add(c, (r * math.cos(a), h, r * math.sin(a))), lambda i, s, t: in_tile('lamp', .5 + 2 * f[i + s][0] * math.cos(2 * math.pi * t), .5 + 2 * f[i + s][0] * math.sin(2 * math.pi * t)))
        round_([(.10, 0), (.10, -.02), (.0, -.03)], P(2.05, 9.31, -.92), 'y', 8, 'dark'); box((1.9, 8.2, -1.1), (2.2, 9.2, -.8), 'dark', 0)
        to([P(0, 8.9, -.62), P(3.0, 8.75, -.6), P(3.0, 8.6, -1.2), P(0, 9.0, -1.3)], (0, 1, 0), 'dark')
        box((.55, 3.42, 1.22), (.62, 3.55, 1.30), 'iron', 0); tube([(.58, 3.48, 1.30), (1.25, 3.12, 1.46), (2.05, 2.75, 1.66)], .022, 'iron', 4, False); K.tube([P(1.5, 3.1, 1.44), P(2.45, 2.42, 1.90)], .022, 'dark', 4, False)      # wiper
    K.both(half); B = [(3.50, 8.2), (3.42, 8.62), (3.05, 9.02), (2.4, 9.22), (1.4, 9.32), (0, 9.34)]; B = [(-x, y) for x, y in B] + B[-2::-1]; Q = [(-.20, -.66), (0, -.74), (.015, -1.0), (-.02, -1.16), (-.2, -1.26)]; new(); X = lambda x, d: x + (d * (1 if x > 0 else -1) if abs(x) > 3.1 else .3 * d * (abs(x) > 3) * (1 if x > 0 else -1))
    for (x0, a), (x1, b) in zip(B, B[1:]):
        for (d0, z0), (d1, z1) in zip(Q, Q[1:]): out([P(X(x0, d0), a + d0, z0), P(X(x1, d0), b + d0, z0), P(X(x1, d1), b + d1, z1), P(X(x0, d1), a + d1, z1)], P((x0 + x1) * .42, 8.3, -.95), 'rust', True)

# ---- the cab. Its frame: for the wind screen, the roof and the posts
def scr(s, t, up=0):
    """a place on the wind screen: s -1 .. 1 across, t 0 .. 1 from the cowl to the roof"""
    w = 2.80 + (2.24 - 2.80) * t; y = 3.24 + (1.44 - 3.24) * t - .22 * s * s * (1 - .35 * t); z = 1.26 + (2.45 - 1.26) * t - .05 * s * s; return add(P(w * s, y, z), mul((0, .55, .83), up))
def sidew(y, z, up=0): t = (z - 1.3) / 1.25; return P(3.10 - .50 * max(0, t) + up, y, z)      # a place in the plane of the side window
SW = [(2.62, 1.36), (1.05, 2.40), (-.42, 2.47), (-.72, 1.40)]      # its corners: front low, front high, rear high, rear low
def rear(s, t): return P(2.34 * s * (1 - .10 * t), -1.62 + .40 * t, 1.46 + 1.02 * t)
def clip(poly, a, b, c):
    """what of a polygon lies where a x + b y <= c"""
    r = []
    for p, q in zip(poly, poly[1:] + poly[:1]):
        d, e = a * p[0] + b * p[1] - c, a * q[0] + b * q[1] - c
        if d <= 0: r.append(p)
        if d * e < 0: k = d / (d - e); r.append((p[0] + (q[0] - p[0]) * k, p[1] + (q[1] - p[1]) * k))
    return r
def mosaic(frame, seeds, place, uv, broken=(), wide=.045, only=None):
    """a stained glass window: each seed gets the ground that is nearer to it than to others; lead between them. Panes in `broken` are out, with splinters left at the lead"""
    r = random.Random(5); done = set()
    for i, (x, y) in enumerate(seeds):
        c = frame
        for j, (u, v) in enumerate(seeds):
            if j != i and c: c = clip(c, 2 * (u - x), 2 * (v - y), u * u + v * v - x * x - y * y)
        if len(c) < 3: continue
        m = (sum(p[0] for p in c) / len(c), sum(p[1] for p in c) / len(c)); new()
        if i in broken:
            for p, q in zip(c, c[1:] + c[:1]):
                if r.random() < .5 or math.dist(p, q) < .12: continue
                k = r.uniform(.25, .55); g = [p, q, (q[0] + (m[0] - q[0]) * k * .5, q[1] + (m[1] - q[1]) * k * .5), (p[0] + (m[0] - p[0]) * k, p[1] + (m[1] - p[1]) * k)][:3 if r.random() < .6 else 4]; pane(g, place, uv, i)
        else: pane(c, place, uv, i)
        if only and i in only: continue
        for p, q in zip(c, c[1:] + c[:1]):
            key = tuple(sorted((tuple(round(a, 2) for a in p), tuple(round(a, 2) for a in q))))
            if key in done or math.dist(p, q) < .02: continue
            done.add(key); lead(place(*p), place(*q), normal([place(*o) for o in c]), wide)
def lead(a, b, n, w):
    d = K.unit(sub(b, a)); s = mul(K.cross(d, n), w); a, b = sub(a, mul(d, w * .6)), add(b, mul(d, w * .6))
    for k in (1, -1): o = mul(n, k * w * .5); p = [add(add(a, s), o), add(add(b, s), o), add(sub(b, s), o), add(sub(a, s), o)]; to(p, mul(n, k), 'dark')
def pane(c, place, uv, i):
    p = [place(*q) for q in c]; t = [uv(*q) for q in c]; face(p, t, False); face(p[::-1], t[::-1], False)
WIND = [(-.86, .22), (-.90, .72), (-.62, .12), (-.60, .52), (-.66, .90), (-.36, .16), (-.36, .56), (-.38, .92), (0, .16), (-.13, .52), (.13, .52), (0, .88), (.36, .16), (.36, .56), (.38, .92), (.62, .12), (.60, .52), (.66, .90), (.86, .22), (.90, .72)]
HOLE_W = (3, 6, 2, 5, 4, 16)      # before the driver, who sits at the left; one on the other side
SIDE_S = [(2.1, 1.5), (1.75, 1.78), (1.35, 1.45), (1.2, 2.0), (.85, 1.62), (.75, 2.25), (.35, 1.42), (.3, 1.95), (-.1, 1.62), (-.1, 2.25), (-.5, 1.5), (-.42, 1.95)]
def cab():
    LX = (2.24, 2.30, 2.36, 2.40, 2.40, 2.38, 2.34)      # half the roof's flat part, for each place along it
    RY, RZ = (1.44, 1.22, .85, .2, -.5, -1.0, -1.28), (2.50, 2.62, 2.70, 2.76, 2.80, 2.78, 2.66)
    def half():
        new(); c = P(0, 0, 0); R = []
        for y, z, w in zip(RY, RZ, LX): R.append([P(0, y, z + .02), P(w * .5, y, z + .01), P(w * .88, y, z - .03), P(w, y, z - .07), P(w + .12, y, z - .16), P(w + .20, y, z - .31)])
        for a, b in zip(R, R[1:]):
            for k in range(5): out([a[k], a[k + 1], b[k + 1], b[k]], c, smooth=True)
        new()
        for a, b in zip(R, R[1:]):
            for k in (0, 1, 2, 3): u = [add(q, (0, 0, -.07)) for q in (a[k], a[k + 1], b[k + 1], b[k])]; to(u, (0, 0, -1), 'side_in')
        # over the side window: from the roof's edge to its rail; the post ahead; the wide post behind, which runs out along the bed as in the original
        new(); top = [r[5] for r in R]; rail = [sidew(*q) for q in ((1.25, 2.27), (1.10, 2.40), (.85, 2.42), (.2, 2.45), (-.42, 2.47))]
        for i in range(4): out([top[i], top[i + 1], rail[i + 1], rail[i]], P(0, .3, 2), smooth=True)
        new(); foot, foot2 = P(3.18, 3.30, 1.20), P(3.14, 2.72, 1.32); a, b = scr(1, .03), scr(1, 1); out([foot, foot2, rail[0], R[0][5]], P(0, 1, 1.4), smooth=True); out([a, foot, R[0][5], R[0][3]], P(0, -4, 1), smooth=True); out([foot2, rail[0], add(scr(.93, 1), (0, -.1, 0)), add(scr(.93, .03), (0, -.2, 0))], P(4, 3, 3), 'dark')
        to([a, scr(.94, .03), scr(.94, 1), R[0][3]], (0, 1, 1), 'white')
        new(); H = [sidew(-.42, 2.47), sidew(-.60, 1.90), sidew(-.72, 1.40), P(3.16, -.80, 1.30)]; B = [P(2.52, -1.28, 2.34), P(2.76, -1.75, 1.98), P(3.0, -2.35, 1.66), P(3.22, -2.95, 1.43)]; M = [P(2.545, -.95, 2.48), P(2.80, -1.2, 1.95), P(3.05, -1.4, 1.52), P(3.22, -1.6, 1.36)]
        out([rail[4], R[4][5], R[5][5], M[0]], P(0, -1, 2), smooth=True); out([M[0], R[5][5], R[6][5], B[0]], P(0, -1, 2), smooth=True)
        for i in range(3): out([H[i], H[i + 1], M[i + 1], M[i]], P(0, -1, 1.5), smooth=True); out([M[i], M[i + 1], B[i + 1], B[i]], P(0, -1, 1.5), smooth=True)
        new(); I = [P(2.34, -1.30, 2.52), P(2.52, -1.78, 2.02), P(2.68, -2.35, 1.66), P(2.83, -2.95, 1.42)]; E = [P(2.34, -1.28, 2.52), P(2.36, -1.5, 1.9), P(2.40, -1.66, 1.46), P(2.5, -2.6, 1.42)]
        out([R[6][3], R[6][5], B[0], I[0]], P(0, -1, 1)); 
        for i in range(3): to([B[i], B[i + 1], I[i + 1], I[i]], (0, -.6, .8), None, True); to([I[i], I[i + 1], E[i + 1], E[i]], (-1, 0, 0), 'white')
        for i in range(3): to([add(q, (-.10, 0, 0)) for q in (H[i], H[i + 1], M[i + 1], M[i])], (-1, 0, 0), 'side_in')
        to([R[6][0], R[6][1], rear(.5, 1), rear(0, 1)], (0, -1, 0), 'white'); to([R[6][1], R[6][3], rear(1, 1), rear(.5, 1)], (0, -1, 0), 'white')
        K.tube([sidew(*q, .01) for q in ((2.62, 1.35), (1.05, 2.41), (-.42, 2.48), (-.72, 1.38), (2.62, 1.35))], .045, 'iron', 5, False)      # the rubber about the side window
        K.tube([rear(1, 0), rear(1, 1), rear(0, 1)], .06, 'iron', 5, False); K.tube([rear(1, 0), rear(0, 0)], .06, 'iron', 5, False)
        K.tube([scr(0, 0, .02), scr(.5, 0, .02), scr(.95, 0, .02), scr(.95, 1, .02), scr(.5, 1, .02), scr(0, 1, .02)], .05, 'iron', 5, False)
        tube([(1.92, -1.22, 2.50), (1.96, -1.95, 1.48)], .07, 'post', 6); box((1.80, -2.08, 1.42), (2.12, -1.86, 1.48), 'post', 0)      # the bars that hold the window's wall
        box((3.16, -.62, .98), (3.24, -.16, 1.10), 'chrome', 0, frame=lambda p: (p[0] + .30, p[1], p[2])); box((3.50, .28, .86), (3.60, .40, .94), 'chrome', 0)      # handle, lock
        new(); to([P(3.16, 3.3, 1.18), P(3.16, -.80, 1.30), sidew(-.72, 1.38), sidew(2.62, 1.34)], (.2, 0, 1), 'white')
    K.both(half)
    glass = lambda x0, x1, y0, y1, n='glass': lambda a, b: in_tile(n, (a - x0) / (x1 - x0), 1 - (b - y0) / (y1 - y0))
    mosaic([(-.95, 0), (.95, 0), (.95, 1), (-.95, 1)], WIND, scr, glass(-1, 1, 0, 1), HOLE_W, .032)
    new(); t = glass(-1, 1, 0, 1, 'glass_r'); [pane([(a, 0), (a + 1, 0), (a + 1, 1), (a, 1)], rear, t, 0) for a in (-1, 0)]      # the rear one is whole: its lead is painted
    # no glass in the doors (owner, 2026-12-30): driver and companion are seen from both sides
def inside():
    f = -.95; new(); to([P(-3.1, -1.3, f), P(3.1, -1.3, f), P(3.1, 3.2, f), P(-3.1, 3.2, f)], (0, 0, 1), 'dark'); to([P(-3.1, -1.35, f), P(3.1, -1.35, f), P(2.7, -1.5, 1.46), P(-2.7, -1.5, 1.46)], (0, 1, 0), 'side_in'); to([P(-3.0, 2.95, f), P(3.0, 2.95, f), P(3.0, 2.95, 1.2), P(-3.0, 2.95, 1.2)], (0, -1, 0), 'dark')
    to([P(-2.7, -1.5, 1.44), P(2.7, -1.5, 1.44), P(2.4, -1.64, 1.46), P(-2.4, -1.64, 1.46)], (0, 0, 1), 'dark')
    def half():
        new()
        for a, b in ((-1.3, 0), (0, 1.4), (1.4, 2.95)): to([P(3.12, a, f), P(3.12, b, f), P(3.04, b, 1.30), P(3.04, a, 1.30)], (-1, 0, 0), 'side_in')
        box((2.7, -.5, .3), (3.06, 1.3, .45), 'seat', 0)
    K.both(half); g = lambda p: (p[0], p[1] - (p[2] + .4) * .16, p[2])
    box((-2.75, -1.0, -.95), (2.75, .85, -.62), 'seat', 0); box((-2.75, -1.12, -.62), (2.75, -.80, .95), 'seat', 0, frame=g)      # one bench
    new(); q = [P(-2.95, 2.0, .55), P(2.95, 2.0, .55), P(2.95, 2.15, 1.18), P(-2.95, 2.15, 1.18)]; uv = [in_tile('dash', *a) for a in ((1, 1), (0, 1), (0, 0), (1, 0))]; ok = normal(q)[1] < 0; face(q if ok else q[::-1], uv if ok else uv[::-1], False); to([P(-2.95, 2.15, 1.18), P(2.95, 2.15, 1.18), P(2.8, 3.2, 1.24), P(-2.8, 3.2, 1.24)], (0, 0, 1), 'dark'); to([P(-2.95, 2.0, .55), P(2.95, 2.0, .55), P(2.95, 2.9, .5), P(-2.95, 2.9, .5)], (0, 0, -1), 'dark')
    c = (-1.25, 1.42, .92); W = [(c[0] + .62 * math.cos(t), c[1] - .24 * math.sin(t), c[2] + .56 * math.sin(t)) for t in [2 * math.pi * k / 12 for k in range(13)]]; tube(W, .04, 'dark', 4, False); [tube([c, W[k]], .025, 'chrome', 4, False) for k in (1, 5, 9)]; tube([c, (c[0], 2.2, .75)], .05, 'dark', 5)      # steering wheel
    tube([(0, 1.62, 2.36), (.02, 1.60, 1.98)], .01, 'rope', 3, False); box((-.03, 1.58, 1.62), (.07, 1.62, 2.0), 'wood', 0); box((-.11, 1.58, 1.84), (.15, 1.62, 1.92), 'wood', 0)      # a small cross at the mirror's place

# ---- what makes it a preacher's
def cross():
    """on the door, right side: two rough boards, the upright with a point below, nails and rope"""
    x = lambda y, z: 3.66 + (0 if z < .5 else -(z - .5) * .16) + (0 if z > -.9 else (z + .9) * .10); Y = 1.07
    def board(pts, d, name):      # outline (y, z), thickness
        new(); a = [P(x(y, z) + d, y, z) for y, z in pts]; b = [P(x(y, z) - .02, y, z) for y, z in pts]; to(a, (1, 0, 0), name); m = P(x(Y, 0), sum(y for y, _ in pts) / len(pts), sum(z for _, z in pts) / len(pts)); [out([a[i - 1], a[i], b[i], b[i - 1]], m, name) for i in range(len(a))]
    up = [(Y - .27, 1.52), (Y + .29, 1.56), (Y + .30, .5), (Y + .28, -1.25), (Y - .02, -2.02), (Y - .28, -1.22), (Y - .30, .5)]; board(up, .15, 'wood')
    for s in (1, -1): board([(Y, 1.06), (Y + s * .9, .98), (Y + s * 1.62, .72), (Y + s * 1.58, .20), (Y + s * .85, .42), (Y, .50)], .27, 'wood')
    for a, b in (((Y - .34, 1.12), (Y + .34, .44)), ((Y + .34, 1.12), (Y - .34, .44))): K.tube([P(x(*a) + .08, *a), P(x(Y, .8) + .33, (a[0] + b[0]) / 2, .78), P(x(*b) + .08, *b)], .04, 'rope', 3, False)
    for s in (1, -1): c = P(x(Y, .5) + .27, Y + s * 1.35, .50); round_([(.075, 0), (0, .05)], c, 'x', 5, 'iron')
def stake():
    """along the hood and out over the bumper, sharpened, blood on its fore part; two iron straps, a strip of cloth"""
    S = [(3.55, 1.50, .32, .23), (5.0, 1.49, .33, .25), (6.6, 1.42, .33, .25), (8.2, 1.29, .33, .25), (9.6, 1.18, .32, .25), (10.6, 1.10, .30, .24), (11.3, 1.05, .19, .16), (11.95, 1.0, .02, .02)]; new(); n = 8; rows = []; r = random.Random(3)
    for y, z, w, h in S: rows.append([P(a * w + r.uniform(-.012, .012), y, z + b * h + r.uniform(-.012, .012)) for a, b in ((-.8, -1), (.8, -1), (1, -.75), (1, .75), (.8, 1), (-.8, 1), (-1, .75), (-1, -.75))])
    for i in range(len(S) - 1):
        for k in range(n):
            j = (k + 1) % n; p = [rows[i][k], rows[i][j], rows[i + 1][j], rows[i + 1][k]]; L = lambda y: (y - 3.55) / 8.4; uv = [in_tile('stake', L(S[a][0]), (k + b) / 8) for a, b in ((i, 0), (i, 1), (i + 1, 1), (i + 1, 0))]; m = mul(add(P(0, S[i][0], S[i][1]), P(0, S[i + 1][0], S[i + 1][1])), .5); ok = dot(normal(p), sub(mul(tuple(map(sum, zip(*p))), .25), m)) > 0; face(p if ok else p[::-1], uv if ok else uv[::-1], False)
    flat(rows[0], 'wood')
    for y in (4.35, 7.7): z = curve(y, [(a, b) for a, b, *_ in S]); g = curve(y, [(9.2, .66), (7.5, 1.06), (5.5, 1.16), (3.6, 1.20)]); K.tube([P(-.75, y, g + .03), P(-.38, y, g + .06), P(-.36, y, z + .27), P(.36, y, z + .27), P(.38, y, g + .06), P(.75, y, g + .03)], .05, 'iron', 5)
    for k in range(2): y = 6.2 + .15 * k; z = curve(y, [(a, b) for a, b, *_ in S]); e = .02 * (k & 1); K.tube([P(a * (.36 + e), y + .05 * a, z + b * (.28 + e)) for a, b in ((-1, -1), (1, -1), (1, 1), (-1, 1), (-1, -1))], .07, 'cloth', 3, False)
def tail():
    """right rear corner: the wall's end turned in, the black housing set into it, the lamp"""
    e = side_line(-9.05); e = e[:1] + [mul(add(e[0], e[1]), .5)] + e[1:]; c = P(3.16, -9.05, .1); a = [add(P(2.83, -9.05, back(e[0])[2]), (0, 0, 0))] + e + [P(2.83, -9.05, -1.22)]; new(); n = len(a)
    rim = [add(add(p, mul(sub(c, p), .09)), (0, -.02, 0)) for p in a]; deep = [add(p, (0, .16, 0)) for p in rim]
    for i in range(n): to([a[i - 1], a[i], rim[i], rim[i - 1]], (0, -1, 0), 'white'); out([rim[i - 1], rim[i], deep[i], deep[i - 1]][::-1], add(c, mul(sub(rim[i], c), 3)), 'dark')
    to(deep, (0, -1, 0), 'dark'); to([P(2.83, -8.75, .3), P(2.83, -9.05, .3), P(2.83, -9.05, back(e[0])[2]), P(2.83, -8.75, 1.10)], (-1, 0, 0), 'white')
    new(); q = [(2.96, .34), (3.46, .34), (3.46, -.40), (2.96, -.40)]; p = [P(x, -9.10, z) for x, z in q]; uv = [in_tile('red', u, v) for u, v in ((0, 0), (1, 0), (1, 1), (0, 1))]; ok = normal(p)[1] < 0; face(p if ok else p[::-1], uv if ok else uv[::-1], False)
    for i in range(4): out([p[i - 1], p[i], add(p[i], (0, .20, 0)), add(p[i - 1], (0, .20, 0))], mul(tuple(map(sum, zip(*p))), .25), 'chrome')
    tube([(2.92, -9.10, .40), (3.50, -9.10, .40)], .03, 'chrome', 4)
def rear_end():
    def half():
        new(); to([P(0, -9.02, -.45), P(3.55, -9.02, -.48), P(3.45, -8.95, -1.22), P(0, -8.95, -1.30)], (0, -1, 0), 'dark')
        box((1.7, -9.1, -1.0), (2.0, -8.6, -.7), 'dark', 0)
    K.both(half)
def rear_bumper():      # one piece by itself: a hit can tear it off
    B = [(-3.78, -8.5), (-3.70, -8.95), (-3.35, -9.20), (-2.2, -9.30), (0, -9.36), (2.2, -9.30), (3.35, -9.20), (3.70, -8.95), (3.78, -8.5)]; S = [(.10, -.50), (0, -.56), (-.02, -.84), (.02, -1.06), (.12, -1.13)]; new()
    c = P(0, -7.6, -.8)
    for (x0, a), (x1, b) in zip(B, B[1:]):
        for (d0, z0), (d1, z1) in zip(S, S[1:]): out([P(x0, a + d0, z0), P(x1, b + d0, z0), P(x1, b + d1, z1), P(x0, a + d1, z1)], P((x0 + x1) * .42, -8.4, -.8), 'rust', True)
        to([P(x0, a + .12, -.50), P(x1, b + .12, -.50), P(x1 * .97, b + .34, -.52), P(x0 * .97, a + .34, -.52)], (0, 0, 1), 'rust')
GUN = (3.62, 1.92)
def gatling():
    """on the right wall of the bed: six barrels in two rings, the motor and the box behind, a hoop with cartridges, its stand on the rail"""
    x, z = GUN; c = lambda y: P(x, y, z)
    for k in range(6): a = 2 * math.pi * k / 6 + .3; K.tube([add(c(y), (.155 * math.cos(a), 0, .155 * math.sin(a))) for y in (-3.6, -.35)], .058, 'gun', 7)
    for y, r, d in ((-.62, .25, .16), (-1.7, .24, .10), (-3.0, .26, .22)): round_([(.05, 0), (r, 0), (r, d), (.05, d)], c(y), 'y', 14, 'gun')
    round_([(0, 0), (.27, .02), (.31, .14), (.31, .85), (.25, .98), (.1, 1.0)], P(x, -4.75, z), 'y', 10, 'gun'); round_([(0, 0), (.16, 0), (.18, .06), (.18, .34)], P(x, -5.22, z), 'y', 10, 'iron')
    box((x - .42, -5.0, z - .42), (x + .36, -3.95, z + .20), 'gun', .05); box((x - .30, -5.45, z - .52), (x + .12, -4.9, z - .10), 'gun', .04); box((x + .30, -4.75, z - .24), (x + .46, -4.15, z + .10), 'iron', 0); box((x - .2, -4.85, z + .2), (x + .15, -4.05, z + .42), 'gun', 0)
    H = [(x - .02, -4.45 + .62 * math.cos(t), z + .30 + .66 * math.sin(t)) for t in [math.pi * (k / 7) for k in range(8)]]; new()
    for a, b in zip(H, H[1:]):
        m = P(x, -4.45, z + .2)
        for d0, d1, n in ((-.13, .13, None),): p = [P(a[0] + d0, *a[1:]), P(a[0] + d1, *a[1:]), P(b[0] + d1, *b[1:]), P(b[0] + d0, *b[1:])]; o_ = [add(q, mul(K.unit(sub(q, m)), .09)) for q in p]; out(p, add(m, mul(sub(p[0], m), 3)), 'brass'); out(o_, m, 'brass'); [to([p[i], p[j], o_[j], o_[i]], (s, 0, 0), 'brass') for i, j, s in ((0, 3, -1), (1, 2, 1))]
    box((3.05, -4.8, 1.36), (3.55, -4.1, z - .38), 'iron', 0); box((2.80, -4.95, 1.33), (3.40, -3.95, 1.42), 'iron', 0); tube([(3.05, -2.3, 1.38), (3.35, -2.42, z - .20)], .06, 'iron', 5); box((3.3, -2.55, z - .30), (3.72, -2.3, z - .20), 'iron', 0)
    for i in range(4): a = (3.42 - .14 * i, -4.55 + .1 * i, 1.62 - .10 * i)      # belt down into the bed
    S = [(x - .40, -4.5, z - .05), (3.05, -4.5, 1.98), (2.84, -4.55, 1.72), (2.72, -4.6, 1.30), (2.62, -4.7, .74), (2.45, -4.8, .36)]
    for a, b in zip(S, S[1:]): new(); p = [P(a[0], a[1] - .15, a[2]), P(a[0], a[1] + .15, a[2]), P(b[0], b[1] + .15, b[2]), P(b[0], b[1] - .15, b[2])]; flat(p, 'brass'); flat(p[::-1], 'brass')
    box((1.9, -5.15, .31), (2.72, -4.35, .82), 'iron', 0)      # its box
def exhaust():
    tube([(2.0, 4.6, -1.40), (2.5, 4.0, -1.62), (3.05, 3.35, -1.66), (3.52, 2.72, -1.62)], .17, 'rust', 6); K.tube([P(3.30, 3.02, -1.64), P(3.62, 2.58, -1.61)], .18, 'iron', 7, False); c = P(3.60, 2.60, -1.61); d = K.unit(sub(P(3.62, 2.58, -1.61), P(3.30, 3.02, -1.64)))
    K.tube([c, add(c, mul(d, .015))], .12, 'dark', 8)
def under():
    new(); to([P(-2.6, -8.9, -1.2), P(2.6, -8.9, -1.2), P(2.9, 8.7, -1.15), P(-2.9, 8.7, -1.15)], (0, 0, -1), 'dark')
    K.both(lambda: to([P(2.6, 4.1, -1.2), P(2.6, -2.75, -1.2), P(3.28, -2.75, -1.50), P(3.28, 4.1, -1.44)], (0, 0, -1), 'dark')); box((-.5, 3.6, -1.7), (.5, 7.2, -1.1), 'dark', 0); tube([(0, 3.6, -1.35), (0, -4.6, -1.4)], .14, 'dark', 6, False); round_([(0, -.38), (.36, -.2), (.42, 0), (.36, .2), (0, .38)], P(0, HUB_R, -1.40), 'x', 8, 'dark'); tube([(-2.4, HUB_R, -1.4), (2.4, HUB_R, -1.4)], .13, 'dark', 6, False)
def build(which=None):
    K.both(sides); K.both(flap); K.both(well); bed(); wrapped(); front(); cab(); inside(); K.both(cross); stake(); K.both(tail); rear_end(); rear_bumper(); gatling(); K.both(exhaust); under()

def wheel():
    """what is seen of a wheel from outside, over the base's tyre (radius 1.2), x = 0 at its side: a plain black steel rim, deep, with the lug cross in the middle; a dark disc closes it towards the inside"""
    n = 24; prof = [(1.185, -.10), (1.10, -.012), (.84, .03), (.76, .0), (.72, -.05), (.67, -.24), (.40, -.27), (.34, -.20), (.30, -.10), (.18, -.07), (0, -.06)]
    K.lathe(prof, n, lambda r, h, a: (h, r * math.cos(a), r * math.sin(a)), lambda i, s, t: in_tile('wheel', .5 + .5 * prof[i + s][0] / 1.19 * math.cos(2 * math.pi * t), .5 - .5 * prof[i + s][0] / 1.19 * math.sin(2 * math.pi * t)))
    if sum(K.normal(p)[0] for p, *_ in K.faces) < 0: K.faces[:] = [(p[::-1], uv[::-1], g, s) for p, uv, g, s in K.faces]
    for k in range(2):      # the cross: two bars over the hub
        a = math.pi / 2 * k; c, d = math.cos(a), math.sin(a); K.box((-.09, -.27, -.065), (-.03, .27, .065), 'iron', 0, False, lambda p, c=c, d=d: (p[0] + .001 * k, p[1] * c - p[2] * d, p[1] * d + p[2] * c), DEEP)
    for k in range(4): a = math.pi / 2 * k + math.pi / 4; c = (-.25, .52 * math.cos(a), .52 * math.sin(a)); K.lathe([(.055, -.04), (.055, .05), (0, .07)], 5, lambda r, h, b, c=c: (c[0] + h, c[1] + r * math.cos(b), c[2] - r * math.sin(b)), lambda i, s, t: in_tile('iron', t, (i + s) / 2))
    new(); flat([(-.75, .9 * math.cos(2 * math.pi * k / 14), -.9 * math.sin(2 * math.pi * k / 14)) for k in range(14)], 'dark')

# ---- the paint
Z, S = K.Z, K.S; PALE = (196, 190, 172)
def down(a, k=1.0): return Image.linear_gradient('L').resize(a.size).point(lambda v: int(v * k))
def streaks(w, h, seed, wide=5, sharp=2.2):      # runs from above to below
    n = noise(max(4, w // wide), 4, 1, seed).resize((w, h), Image.BICUBIC); return ImageChops.multiply(n, grain(w, h, seed + 3, ((60, .6), (14, .4)))).point(lambda v: max(0, min(255, int((v - 74) * sharp))))
def eaten(a, b, m, seed):
    """rust where m is: brown about it, dark and rough in it, holes eaten through in the middle"""
    w, h = a.size; g = grain(w, h, seed, ((34, .4), (11, .34), (4, .26))); s = ImageChops.multiply(m, g).point(lambda v: max(0, min(255, (v - 62) * 7))); halo = s.filter(ImageFilter.MaxFilter(9)).filter(ImageFilter.GaussianBlur(9)); laid(a, (150, 92, 44), halo.point(lambda v: int(v * .75)))
    a.paste(tint(grain(w, h, seed + 4, ((9, .6), (3, .4))), (48, 28, 18), (128, 72, 38)), (0, 0), s); laid(a, (20, 13, 10), ImageChops.multiply(m, g).point(lambda v: max(0, min(255, (v - 118) * 9)))); b.paste(24, (0, 0), s)
def dirty(w, h, seed, much=.5):
    """old white: grey and yellow clouds, grime that ran down, rust that breaks out in spots"""
    a, b = coat(w, h, PALE, seed, .25); b = b.point(lambda v: int(v * .55)); laid(a, (150, 140, 116), grain(w, h, seed + 11, ((130, .6), (34, .4))).point(lambda v: max(0, v - 100))); laid(a, (92, 80, 62), streaks(w, h, seed + 12).point(lambda v: int(v * .42))); laid(a, (142, 88, 44), streaks(w, h, seed + 15, 9, 1.6).point(lambda v: max(0, v - 90) // 2))
    m = grain(w, h, seed + 13, ((90, .45), (24, .33), (7, .22))).point(lambda v: max(0, min(255, int((v - 190 + 30 * much) * 8)))); eaten(a, b, m, seed + 14); return a, b
def shots(a, pts, seed, r=5.5):
    """bullet holes: a bright bruise, a black hole, rust that runs from it"""
    q = random.Random(seed); w, h = a.size; m = Image.new('L', a.size); d = ImageDraw.Draw(m)
    for x, y in pts: l = q.randrange(20, 90); d.polygon([(x - r * .8, y), (x + r * .8, y), (x + q.uniform(-2, 2), y + l)], fill=q.randrange(90, 170)); d.ellipse((x - r * 2.1, y - r * 2.1, x + r * 2.1, y + r * 2.1), fill=110)
    laid(a, (112, 58, 26), m.filter(ImageFilter.GaussianBlur(3))); d = ImageDraw.Draw(a)
    for x, y in pts: k = r * q.uniform(.8, 1.2); d.ellipse((x - k * 1.45, y - k * 1.45, x + k * 1.45, y + k * 1.45), fill=(92, 80, 68)); d.ellipse((x - k * 1.1, y - k * 1.1, x + k * 1.35, y + k * 1.35), fill=(176, 168, 152)); d.ellipse((x - k, y - k, x + k, y + k), fill=(10, 8, 7))
def blood(a, m, seed, k=1.0):
    w, h = a.size; g = grain(w, h, seed, ((46, .45), (14, .33), (5, .22))); s = ImageChops.multiply(m, g).point(lambda v: max(0, min(235, int((v - 58) * 6 * k)))); a.paste(tint(grain(w, h, seed + 2, ((22, .6), (6, .4))), (38, 6, 5), (98, 15, 12)), (0, 0), s)
def gap(d, pts, w=6): d.line([(x + 3, y + 3) for x, y in pts], fill=(222, 216, 200), width=2); d.line(pts, fill=(30, 22, 16), width=w, joint='curve')
def boards(w, h, n, seed, dark, light): a, _ = K.planks(w, h, n, seed, dark, light); return a
HUES = ((58, 48, 142), (92, 52, 148), (46, 104, 54), (150, 46, 56), (40, 70, 150), (118, 62, 150), (134, 58, 96), (58, 118, 70), (70, 60, 168), (176, 122, 44))
def window(w, h, frame, seeds, place, seed, lead=0, order=(4, 1, 5, 0, 3, 8, 2, 1, 6, 0, 5, 7, 4, 3, 1, 9, 0, 2, 5, 8)):
    """stained glass: each pane its own hue, brighter in the middle, streaked as old glass is"""
    a = Image.new('RGB', (w, h), (30, 26, 40)); light = grain(w, h, seed, ((40, .5), (12, .3), (5, .2)))
    for i, (x, y) in enumerate(seeds):
        c = frame
        for j, (u, v) in enumerate(seeds):
            if j != i and c: c = clip(c, 2 * (u - x), 2 * (v - y), u * u + v * v - x * x - y * y)
        if len(c) < 3: continue
        hue = HUES[order[i % len(order)]]; m = Image.new('L', (w, h)); ImageDraw.Draw(m).polygon([place(*p) for p in c], fill=255); m = m.filter(ImageFilter.MaxFilter(5)); a.paste(tint(light, tuple(int(k * .34) for k in hue), tuple(min(255, int(k * 1.15) + 10) for k in hue)), (0, 0), m); inner = m.filter(ImageFilter.GaussianBlur(14)).point(lambda v: max(0, v - 170)); laid(a, tuple(min(255, int(k * 1.35) + 34) for k in hue), inner)
        if lead: d = ImageDraw.Draw(a); q = [place(*p) for p in c]; d.line(q + q[:2], fill=(16, 15, 17), width=lead, joint='curve')
    laid(a, (52, 40, 30), grain(w, h, seed + 7, ((60, .5), (9, .5))).point(lambda v: max(0, v - 150) * 2)); return a
def paint(path):
    im, sh = Image.new('RGB', (S, S), (90, 80, 66)), Image.new('L', (S, S), 50); size = lambda n: (T[n][2] * Z, T[n][3] * Z)
    def lay(name, a, b=50): x, y, w, h = (v * Z for v in T[name]); im.paste(a, (x, y)); sh.paste(b, (x, y, x + w, y + h) if isinstance(b, int) else (x, y))
    # the side: ahead is right
    w, h = size('side'); a, b = dirty(w, h, 301, .5); X = lambda y: (y - SIDE_Y[0]) / (SIDE_Y[1] - SIDE_Y[0]) * w; Y = lambda z: (1 - (z - SIDE_Z[0]) / (SIDE_Z[1] - SIDE_Z[0])) * h; at = lambda *q: [(X(y), Y(z)) for y, z in q]
    m = Image.new('L', (w, h)); d = ImageDraw.Draw(m)
    for c, r0, top in ARCH: d.line(at(*[(c + r0 * math.sin(t), arch(c + r0 * .999 * math.sin(t)) + .05) for t in [-1.57 + 3.14 * k / 24 for k in range(25)]]), fill=255, width=34, joint='curve')
    for c, z, k in ((HUB_F - 1.95, -.3, 60), (HUB_R + 1.6, .45, 52), (HUB_R - 1.95, -.5, 44), (8.3, -.2, 60), (HUB_R + 1.95, -.6, 46), (HUB_F + 1.4, .3, 40)): d.ellipse((X(c) - k, Y(z) - k * .8, X(c) + k, Y(z) + k), fill=230)
    d.line(at((9.2, -.9), (4.2, -1.45), (-2.6, -1.5), (-9, -1.2)), fill=200, width=20); d.line(at((-.8, 1.30), (-1.6, 1.36), (-2.9, 1.40)), fill=215, width=22); d.line(at((-1.0, 1.95), (-2.4, 1.62), (-3.2, 1.4)), fill=150, width=26); eaten(a, b, m.filter(ImageFilter.GaussianBlur(10)), 302)
    m = Image.new('L', (w, h)); d = ImageDraw.Draw(m); d.rectangle((X(-3), Y(1.32), X(3.1), Y(.8)), fill=150); laid(a, (164, 96, 40), ImageChops.multiply(m.filter(ImageFilter.GaussianBlur(12)), streaks(w, h, 303, 6, 2.6)))
    laid(a, (70, 56, 42), ImageChops.multiply(grain(w, h, 304, ((50, .5), (12, .3), (4, .2))), down(a).point(lambda v: max(0, v - 150) * 2)).point(lambda v: min(200, v * 2)))
    d = ImageDraw.Draw(a); gap(d, at((3.35, 1.18), (3.38, .4), (3.35, -.6), (3.22, -1.46))); gap(d, at((-1.16, 1.32), (-1.20, .4), (-1.18, -.6), (-1.05, -1.5))); gap(d, at((-2.75, 1.42), (-2.78, .2), (-2.72, -1.5)), 4); gap(d, at((3.3, -1.30), (-1.0, -1.32)), 3)
    [d.line(at((y0, .40), (y1, .40)), fill=(84, 72, 56), width=3) for y0, y1 in ((8.2, 3.45), (3.25, -1.1), (-1.3, -8.9))]; [d.line(at((y0, .375), (y1, .375)), fill=(226, 220, 204), width=2) for y0, y1 in ((8.2, 3.45), (3.25, -1.1), (-1.3, -8.9))]
    q = at((8.1, .02), (7.86, .02), (7.86, -.13), (8.1, -.13)); d.polygon(q, fill=(166, 92, 22)); d.line(q + q[:1], fill=(46, 36, 28), width=4)      # side lamp
    c = (X(-7.75), Y(.72)); d.ellipse((c[0] - 26, c[1] - 26, c[0] + 26, c[1] + 26), fill=(150, 142, 124), outline=(36, 28, 22), width=4)      # the tank's lid
    shots(a, at((4.35, .62), (4.62, .95), (3.72, .25), (4.05, -.62), (2.55, -.45), (2.32, -.82), (-.55, .55), (-.9, -.55), (-1.55, .85), (-1.85, .32), (-2.05, -.35), (-6.95, .62), (-7.25, .28), (-8.1, .55), (-8.35, .12), (-7.9, -.62), (7.6, .52), (-3.05, 1.05), (-.2, 1.08)), 305); lay('side', a, b)
    # hood, cowl and roof from above: ahead is right
    w, h = size('top'); a, b = dirty(w, h, 311, .45); X = lambda y: (y - TOP_Y[0]) / (TOP_Y[1] - TOP_Y[0]) * w; Y = lambda x: (x - TOP_X[0]) / (TOP_X[1] - TOP_X[0]) * h
    x0 = int(X(5.0)); n = Image.new('L', (w, h)); ImageDraw.Draw(n).rectangle((x0, Y(-2.86), w, Y(2.86)), fill=255); run = noise(6, h // 5, 1, 312).resize((w, h), Image.BICUBIC); laid(a, (92, 60, 34), ImageChops.multiply(n, ImageChops.multiply(run, grain(w, h, 313, ((50, .6), (12, .4)))).point(lambda v: max(0, min(240, (v - 52) * 4))))); laid(a, (40, 30, 24), ImageChops.multiply(n, noise(5, h // 7, 1, 314).resize((w, h), Image.BICUBIC).point(lambda v: max(0, v - 168) * 3)))
    m = Image.new('L', (w, h)); d = ImageDraw.Draw(m); r = random.Random(4)
    for _ in range(34): y, x, l = r.uniform(5.1, 9.0), r.gauss(0, 1.0), r.uniform(.2, 1.5); d.line((X(y), Y(x), X(y - l), Y(x + r.uniform(-.15, .15))), fill=r.randrange(150, 255), width=r.randrange(6, 26))
    d.ellipse((X(6.4), Y(-1.0), X(9.0), Y(1.0)), fill=150); blood(a, m.filter(ImageFilter.GaussianBlur(5)), 315, 1.1)
    n = Image.new('L', (w, h)); ImageDraw.Draw(n).rectangle((X(3.2), Y(-3.1), X(4.95), Y(3.1)), fill=255); a.paste(tint(grain(w, h, 316, ((60, .5), (14, .3), (4, .2))), (44, 30, 20), (122, 82, 48)), (0, 0), n.point(lambda v: int(v * .9))); d = ImageDraw.Draw(a); d.rectangle((X(3.15), Y(-2.4), X(3.62), Y(2.4)), fill=(18, 15, 13)); [d.line((X(3.18), Y(x / 10), X(3.6), Y(x / 10)), fill=(58, 46, 36), width=4) for x in range(-23, 24, 2)]
    m = Image.new('L', (w, h)); d = ImageDraw.Draw(m); d.line([(X(1.42 - .1 * x * x / 4), Y(x)) for x in (-2.3, -1.2, 0, 1.2, 2.3)], fill=235, width=52); d.line([(X(-1.25), Y(-2.3)), (X(-1.25), Y(2.3))], fill=200, width=34); [d.ellipse((X(y) - k, Y(x) - k, X(y) + k, Y(x) + k), fill=255) for y, x, k in ((.75, .9, 34), (.2, -1.1, 26), (-.35, .35, 40), (.9, -1.7, 30), (-.8, 1.6, 24))]; d.line((X(9.2), Y(-3), X(9.2), Y(3)), fill=230, width=40); [d.line((X(5.1), Y(s * 2.95), X(9), Y(s * 2.95)), fill=170, width=22) for s in (1, -1)]; eaten(a, b, m.filter(ImageFilter.GaussianBlur(8)), 317)
    d = ImageDraw.Draw(a); [gap(d, [(X(y), Y(s * x)) for y, x in ((5.0, 2.92), (8.2, 2.86), (9.05, 2.74))], 5) for s in (1, -1)]; [d.line((X(-1.1), Y(s * 1.7), X(1.2), Y(s * 1.62)), fill=(120, 108, 88), width=4) for s in (1, -1)]
    shots(a, [(X(y), Y(x)) for y, x in ((.55, .15), (-.1, 1.05), (.1, -.55), (-.7, -1.5), (6.1, 1.9), (7.0, -2.2), (5.6, -1.6), (7.7, 1.5))], 318, 7); lay('top', a, b)
    a, b = dirty(*size('white'), 321, .6); shots(a, [(120, 90), (310, 210), (430, 120), (210, 280)], 322); lay('white', a, b)
    # the bed's floor: sheet with ridges along it, over it blood and dirt
    w, h = size('bed'); a = tint(grain(w, h, 331, ((80, .5), (18, .3), (5, .2))), (78, 58, 42), (178, 158, 130)); d = ImageDraw.Draw(a); n = 17
    for k in range(n): x = (k + .5) * w / n; d.rectangle((x - 7, 0, x - 3, h), fill=(206, 188, 160)); d.rectangle((x + 4, 0, x + 9, h), fill=(48, 34, 26))
    laid(a, (104, 62, 32), grain(w, h, 332, ((60, .5), (15, .3), (4, .2))).point(lambda v: max(0, v - 112) * 3)); m = Image.new('L', (w, h)); d = ImageDraw.Draw(m); d.ellipse((w * .10, h * .05, w * .66, h * .74), fill=255); r = random.Random(6); [d.line((x, y, x + r.randrange(-12, 12), y + r.randrange(30, 170)), fill=230, width=r.randrange(8, 24)) for x, y in [(r.randrange(w), r.randrange(int(h * .8))) for _ in range(26)]]; blood(a, m.filter(ImageFilter.GaussianBlur(12)), 333, 1.0); laid(a, (40, 28, 20), grain(w, h, 334, ((40, .5), (9, .5))).point(lambda v: max(0, v - 160) * 4)); lay('bed', a, 70)
    # windows
    w, h = size('glass'); lay('glass', window(w, h, [(-1, 0), (1, 0), (1, 1), (-1, 1)], WIND, lambda x, y: ((x + 1) / 2 * w, (1 - y) * h), 341), 225); w, h = size('glass_s'); lay('glass_s', window(w, h, [(2.7, 1.3), (2.7, 2.5), (-.8, 2.5), (-.8, 1.3)], SIDE_S, lambda x, y: ((x - 2.7) / -3.5 * w, (1 - (y - 1.3) / 1.2) * h), 342), 225)
    w, h = size('glass_r'); lay('glass_r', window(w, h, [(-1, 0), (1, 0), (1, 1), (-1, 1)], [(-.85, .25), (-.8, .8), (-.5, .12), (-.45, .55), (-.28, .92), (0, .28), (-.12, .68), (.16, .8), (.5, .12), (.42, .5), (.34, .95), (.85, .25), (.78, .75)], lambda x, y: ((x + 1) / 2 * w, (1 - y) * h), 343, 8), 225)
    # wood: the crosses; the stake, its point at the right in blood
    w, h = size('wood'); a = boards(w, h, 2, 351, (64, 40, 30), (152, 112, 84)); m = Image.new('L', (w, h)); d = ImageDraw.Draw(m); r = random.Random(8); [d.line((x, y, x + r.randrange(30, 180), y + r.randrange(-8, 8)), fill=255, width=r.randrange(8, 34)) for x, y in [(r.randrange(w), r.randrange(h)) for _ in range(22)]]; blood(a, m.filter(ImageFilter.GaussianBlur(4)), 352, 1.0); laid(a, (26, 18, 14), grain(w, h, 353, ((40, .5), (8, .5))).point(lambda v: max(0, v - 165) * 4)); lay('wood', a, 34)
    w, h = size('stake'); a = boards(w, h, 1, 354, (70, 44, 32), (168, 122, 90)); d = ImageDraw.Draw(a); r = random.Random(12); [d.line((x, y, x + r.randrange(60, 420), y + r.randrange(-6, 6)), fill=(44, 26, 20), width=r.randrange(2, 5)) for x, y in [(r.randrange(w), r.randrange(h)) for _ in range(40)]]
    m = Image.linear_gradient('L').transpose(Image.ROTATE_90).resize((w, h)).point(lambda v: max(0, min(255, int((v - 60) * 1.75)))); blood(a, m, 355, 1.15); lay('stake', a, 60)
    w, h = size('rust'); a = tint(grain(w, h, 361, ((60, .4), (16, .35), (4, .25))), (52, 32, 20), (146, 96, 56)); laid(a, (178, 160, 134), grain(w, h, 362, ((90, .5), (9, .3), (3, .2))).point(lambda v: max(0, v - 158) * 4)); laid(a, (34, 22, 16), grain(w, h, 363, ((30, .5), (7, .5))).point(lambda v: max(0, 92 - v) * 5)); lay('rust', a, 60)
    w, h = size('front'); a = tint(grain(w, h, 364, ((70, .5), (18, .3), (4, .2))), (26, 19, 14), (98, 68, 42)); m = Image.new('L', (w, h), 90); blood(a, m, 365, 1.2); d = ImageDraw.Draw(a); [d.line((0, y, w, y), fill=(14, 11, 9), width=3) for y in range(6, h, 14)]; lay('front', a, 40)
    a, b = iron(*size('gun'), 371, (40, 42, 48), (112, 116, 126)); laid(a, (92, 58, 36), grain(*size('gun'), 372, ((26, .5), (7, .5))).point(lambda v: max(0, v - 156) * 4)); lay('gun', a, b); a, b = iron(*size('iron'), 373, (34, 31, 29), (92, 84, 76)); laid(a, (96, 56, 30), grain(*size('iron'), 374, ((26, .5), (7, .5))).point(lambda v: max(0, v - 130) * 3)); lay('iron', a, b)
    w, h = size('brass'); a = tint(grain(w, h, 375), (104, 76, 30), (198, 158, 82)); d = ImageDraw.Draw(a); [(d.line((x, 0, x, h), fill=(40, 28, 14), width=6), d.line((x + 9, 0, x + 9, h), fill=(236, 208, 140), width=3)) for x in range(0, w, 20)]; lay('brass', a, 170)
    w, h = size('rope'); a = tint(grain(w, h, 376, ((12, .5), (4, .5))), (88, 66, 42), (176, 146, 104)); d = ImageDraw.Draw(a); [d.line((x, 0, x + 24, h), fill=(62, 44, 28), width=4) for x in range(-24, w, 12)]; lay('rope', a, 20)
    w, h = size('dark'); lay('dark', tint(grain(w, h, 377), (12, 11, 11), (34, 32, 31)), 22); a = tint(grain(*size('side_in'), 378), (36, 29, 23), (96, 80, 64)); lay('side_in', a, 24)
    w, h = size('seat'); a = tint(grain(w, h, 379, ((40, .4), (9, .3), (3, .3))), (52, 16, 14), (118, 44, 36)); d = ImageDraw.Draw(a); [(d.line((x, 0, x, h), fill=(26, 9, 8), width=5), d.line((x + 5, 0, x + 5, h), fill=(142, 66, 54), width=2)) for x in range(14, w, 34)]; lay('seat', a, 60)
    w, h = size('dash'); a = tint(grain(w, h, 380), (40, 30, 22), (92, 70, 50)); d = ImageDraw.Draw(a); d.rectangle((w * .52, h * .18, w * .95, h * .72), fill=(20, 17, 15), outline=(128, 112, 88), width=4)
    for x, r_ in ((.60, .2), (.73, .23), (.87, .2)): c_ = (w * x, h * .45); r_ *= h; d.ellipse((c_[0] - r_, c_[1] - r_, c_[0] + r_, c_[1] + r_), fill=(222, 208, 172)); d.line((*c_, c_[0] - r_ * .6, c_[1] - r_ * .5), fill=(150, 26, 20), width=4)
    d.rectangle((w * .08, h * .22, w * .40, h * .7), fill=(60, 45, 33), outline=(24, 18, 14), width=4); lay('dash', a, 60)
    w, h = size('chrome'); a = Image.new('RGB', (w, h)); d = ImageDraw.Draw(a)
    for y in range(h): v = .5 + .5 * math.sin(y / h * 8.2 + .4); c_ = int(56 + 116 * v); d.line((0, y, w, y), fill=(c_, c_ - 3, c_ - 10))
    laid(a, (92, 58, 34), grain(w, h, 381, ((24, .5), (6, .5))).point(lambda v: max(0, v - 124) * 4)); lay('chrome', a, 160)
    w, h = size('lamp'); a = Image.new('RGB', (w, h), (120, 120, 112)); d = ImageDraw.Draw(a); c_ = w / 2; [d.ellipse((c_ - r_, c_ - r_, c_ + r_, c_ + r_), fill=(int(150 + 98 * (1 - r_ / c_)), int(146 + 92 * (1 - r_ / c_)), int(122 + 82 * (1 - r_ / c_)))) for r_ in range(int(c_), 0, -1)]; [d.line((x, 0, x, h), fill=(146, 142, 126), width=2) for x in range(0, w, 11)]; laid(a, (84, 56, 34), grain(w, h, 382, ((30, .5), (8, .5))).point(lambda v: max(0, v - 150) * 3)); lay('lamp', a, 235)
    w, h = size('red'); a = Image.new('RGB', (w, h), (92, 8, 10)); d = ImageDraw.Draw(a); d.rectangle((0, 0, w, h * .24), fill=(26, 74, 40)); [d.ellipse((w / 2 - r_, h * .64 - r_ * 1.3, w / 2 + r_, h * .64 + r_ * 1.3), fill=(int(116 + 118 * (1 - r_ / w * 1.8)), 14, 20)) for r_ in range(int(w * .52), 0, -1)]; [d.line((0, y, w, y), fill=(58, 8, 10), width=3) for y in range(int(h * .26), h, 16)]; d.rectangle((0, h * .23, w, h * .26), fill=(30, 26, 24)); lay('red', a, 235)
    w, h = size('cloth'); a = tint(grain(w, h, 391, ((36, .4), (9, .3), (3, .3))), (54, 36, 24), (136, 104, 72)); n = noise(w // 8, 5, 1, 392).resize((w, h), Image.BICUBIC); laid(a, (34, 22, 15), n.point(lambda v: max(0, v - 150) * 2)); laid(a, (166, 134, 96), n.point(lambda v: max(0, 90 - v))); m = grain(w, h, 393, ((60, .6), (16, .4))).point(lambda v: 255 if v > 150 else 0); blood(a, m.filter(ImageFilter.GaussianBlur(8)), 394, .9); lay('cloth', a, 20)
    a, b = iron(*size('post'), 395, (52, 34, 22), (124, 84, 52)); lay('post', a, 50); w, h = size('dirt'); lay('dirt', tint(grain(w, h, 396), (50, 40, 32), (110, 92, 72)), 20)
    # the wheel from outside: grey dust on the tyre's shoulder, a black rim with rust in it. Nothing on it runs round
    w, h = size('wheel'); a = tint(grain(w, h, 401, ((40, .5), (8, .5))), (26, 25, 24), (62, 60, 57)); b = Image.new('L', (w, h), 22); d = ImageDraw.Draw(a); c_, k = w / 2, w / 2 / 1.19; pt = lambda r_, t_: (c_ + r_ * k * math.cos(t_), c_ + r_ * k * math.sin(t_)); circle = lambda r_: (c_ - r_ * k, c_ - r_ * k, c_ + r_ * k, c_ + r_ * k)
    for i in range(30): t0 = 2 * math.pi * i / 30; d.polygon([pt(1.19, t0), pt(1.19, t0 + .10), pt(1.03, t0 + .12), pt(1.03, t0 + .03)], fill=(12, 12, 12)); d.line([pt(1.19, t0 + .10), pt(1.04, t0 + .12)], fill=(92, 88, 82), width=3)
    m = Image.new('L', (w, h)); ImageDraw.Draw(m).ellipse(circle(.80), fill=255); rim = tint(grain(w, h, 402, ((50, .5), (12, .3), (4, .2))), (18, 17, 17), (58, 54, 50)); laid(rim, (84, 50, 30), grain(w, h, 403, ((38, .5), (10, .3), (4, .2))).point(lambda v: max(0, v - 150) * 4)); a.paste(rim, (0, 0), m); b.paste(90, (0, 0, w, h), m); d = ImageDraw.Draw(a)
    for i in range(8):      # slots near the rim's edge, each its own
        t0 = 2 * math.pi * i / 8 + .2; d.polygon([pt(.62, t0 - .17), pt(.70, t0 - .15), pt(.70, t0 + .15), pt(.62, t0 + .17)], fill=(4, 4, 4)); d.line([pt(.70, t0 - .15), pt(.70, t0 + .15)], fill=(120, 108, 94), width=3)
    for t0, r0, r1, wd in ((.7, .74, .82, 16), (2.9, .73, .80, 20), (4.1, .75, .82, 12)): d.line([pt(r0, t0), pt(r1, t0 + .08)], fill=(150, 144, 132), width=wd)      # scrapes
    lay('wheel', a, b); import brimstone_man; brimstone_man.paint(im, sh, Z); K.save(im, sh, path)
if __name__ == '__main__':
    K.T = T; to_ = sys.argv[1] if len(sys.argv) > 1 else os.path.join(K.HERE, 'data', 'cars', 'brimston'); os.makedirs(to_, exist_ok=True)
    for name, make in (('body', build), ('wheel', wheel)): K.faces.clear(); make(); name == 'body' and round_off('brimston', K.faces); K.write(os.path.join(to_, name + '.obj'), 'brimstone.py')
    import brimstone_man; brimstone_man.write(to_)
    paint(os.path.join(to_, 'paint.dds'))
