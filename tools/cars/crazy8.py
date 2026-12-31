# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Makes our vehicle Crazy 8 from nothing but this file (and the building blocks in trapper.py and spectre.py): data/cars/crazy8/body.obj, wheel.obj, shot.obj and paint.dds. A coupe of the late thirties made ready for a destruction derby: orange with three white
stripes, an 8 on each door, fenders like pontoons, a bent grille, steel plates over wind screen, tail and doors, bumpers of rusty girders with spikes, two cooled guns on the front fenders, wheels with white walls. At the bumpers' ends stand the four electrodes
of its special weapon, the electric arc.
Everything here is said in metres of the real car, standing on the ground, y 0 at the wind screen: P puts it into the game's units, onto the wheels of the base esport (Kamikaze).
  python tools/cars/crazy8.py [OUTDIR]"""
import math, os, random, sys
from PIL import Image, ImageChops, ImageDraw, ImageFilter
import trapper as K
import spectre as SP
from trapper import add, sub, mul, dot, normal, face, in_tile, new, grain, laid, noise, tint
from spectre import curve, coat, iron, worn_mask
WIDE, LONG, AHEAD, DOWN = 3.6, 3.316, .709, -2.23
def P(x, y, z): return (WIDE * x, LONG * y + AHEAD, LONG * z + DOWN)
HUB_F, HUB_R, HUB_Z = 1.184, -1.417, .362
DEEP = 57      # points of the paint to a unit
SIDE_Y, SIDE_Z, TOP_X = (-2.08, 1.62), (.25, 1.44), (-.74, .74)
# ---- places on the paint
T = dict(side=(0, 0, 700, 226), top=(0, 226, 700, 300), fender_f=(700, 0, 324, 160), fender_r=(700, 160, 324, 160), orange=(700, 320, 200, 130), dark=(900, 320, 124, 130), mesh=(700, 450, 160, 70), jacket=(860, 450, 164, 70), grey=(0, 526, 330, 170), rust=(330, 526, 340, 120), tread=(330, 646, 260, 76),
         wheel=(0, 700, 300, 300), seat=(300, 722, 140, 110), dash=(440, 722, 160, 64), chrome=(440, 786, 160, 60), gun=(300, 832, 140, 110), lamp=(440, 846, 64, 64), red=(504, 846, 48, 64), amber=(552, 846, 64, 44), plate=(552, 890, 110, 60), brass=(440, 910, 110, 40), plug=(300, 942, 70, 80), slat=(370, 950, 180, 60),
         bolt=(616, 722, 256, 60), horn=(616, 850, 64, 40), stripe=(700, 520, 200, 100), copper=(680, 850, 64, 40), side_in=(872, 722, 150, 128))
def flat(p, name, smooth=False, turn=False): K.flat(p, name, DEEP, turn, smooth)
def out(p, c, name=None, smooth=False):
    """the face p turned away from the point c, on a piece of a general picture, or None: on the pictures of side and top"""
    m = mul(tuple(map(sum, zip(*p))), 1 / len(p)); p = p if dot(normal(p), sub(m, c)) > 0 else p[::-1]
    if name: flat(p, name, smooth)
    else: shell(p, smooth)
def box(lo, hi, name, bevel=.01, turn=False, frame=None): f = frame or (lambda p: p); K.box(lo, hi, name, bevel, turn, lambda p: P(*f(p)), DEEP)
def tube(path, r, name, sides=6, caps=True): r = [3.4 * a for a in r] if isinstance(r, (list, tuple)) else 3.4 * r; K.tube([P(*p) for p in path], r, name, sides, caps)
def shell(p, smooth=True):
    n = normal(p); q = [((x / WIDE), (y - AHEAD) / LONG, (z - DOWN) / LONG) for x, y, z in p]
    if abs(n[0]) > .6: face(p, [in_tile('side', (b - SIDE_Y[0]) / (SIDE_Y[1] - SIDE_Y[0]), 1 - (c - SIDE_Z[0]) / (SIDE_Z[1] - SIDE_Z[0]), 1) for a, b, c in q], smooth)
    elif abs(n[2]) > .3: face(p, [in_tile('top', (b - SIDE_Y[0]) / (SIDE_Y[1] - SIDE_Y[0]), (a - TOP_X[0]) / (TOP_X[1] - TOP_X[0]), 1) for a, b, c in q], smooth)
    else: flat(p, 'orange', smooth)

# ---- the hull: for places along it nine points from the middle of the top down to the sill (x, z)
SEC = {1.42: ((0, .85), (.07, .845), (.13, .825), (.18, .79), (.225, .74), (.255, .70), (.30, .60), (.33, .48), (.345, .36)), 1.30: ((0, .925), (.10, .92), (.19, .895), (.26, .86), (.31, .815), (.325, .77), (.36, .64), (.39, .52), (.41, .38)),
       1.18: ((0, .957), (.14, .95), (.26, .925), (.34, .90), (.39, .87), (.395, .85), (.43, .70), (.455, .56), (.47, .40)), 1.0: ((0, .99), (.15, .985), (.29, .965), (.38, .935), (.45, .90), (.455, .88), (.49, .72), (.515, .55), (.53, .38)), .8: ((0, 1.02), (.16, 1.015), (.31, .995), (.41, .965), (.48, .92), (.49, .89), (.515, .70), (.53, .50), (.535, .32)),
       .6: ((0, 1.045), (.17, 1.04), (.33, 1.02), (.44, .985), (.51, .935), (.522, .90), (.545, .70), (.555, .45), (.555, .29)), .4: ((0, 1.062), (.18, 1.057), (.35, 1.037), (.47, 1.0), (.545, .95), (.557, .91), (.575, .70), (.585, .42), (.585, .29)), .2: ((0, 1.085), (.2, 1.08), (.38, 1.06), (.50, 1.03), (.58, .975), (.595, .94), (.61, .70), (.62, .42), (.615, .29)),
       0: ((0, 1.09), (.2, 1.09), (.38, 1.07), (.52, 1.03), (.615, .985), (.635, .95), (.645, .70), (.655, .42), (.65, .29)), -.2: ((0, 1.09), (.2, 1.09), (.38, 1.07), (.54, 1.05), (.645, 1.005), (.665, .97), (.68, .70), (.688, .42), (.68, .29)), -.6: ((0, 1.09), (.2, 1.09), (.38, 1.07), (.55, 1.06), (.655, 1.035), (.693, 1.0), (.705, .70), (.712, .42), (.70, .29)),
       -1.0: ((0, 1.09), (.2, 1.085), (.39, 1.07), (.55, 1.055), (.655, 1.03), (.69, 1.0), (.705, .72), (.70, .45), (.69, .30)), -1.15: ((0, 1.075), (.2, 1.07), (.40, 1.055), (.55, 1.04), (.645, 1.015), (.68, .985), (.695, .75), (.69, .5), (.67, .30)), -1.42: ((0, 1.0), (.2, .998), (.38, .98), (.52, .945), (.605, .905), (.63, .87), (.64, .72), (.64, .5), (.62, .30)),
       -1.6: ((0, .945), (.18, .94), (.34, .92), (.46, .885), (.54, .84), (.57, .80), (.59, .66), (.59, .48), (.57, .30)), -1.8: ((0, .80), (.15, .80), (.28, .78), (.38, .74), (.45, .68), (.48, .62), (.50, .54), (.50, .42), (.49, .30)), -1.95: ((0, .63), (.13, .63), (.25, .615), (.34, .575), (.40, .52), (.42, .47), (.44, .41), (.44, .35), (.43, .30)),
       -2.03: ((0, .49), (.12, .49), (.22, .48), (.3, .455), (.35, .42), (.37, .39), (.385, .36), (.385, .33), (.38, .30))}
def ring(y, k, up=0):
    x, z = (curve(y, [(a, s[k][i]) for a, s in SEC.items()]) for i in (0, 1)); return P(x, y, z + up)
CAB_R, CAB_F = -1.15, .2
ROOF = {0: ((0, 1.318), (.07, 1.317), (.44, 1.292), (.52, 1.272), (.560, 1.245), (.585, 1.205)), -.12: ((0, 1.37), (.07, 1.369), (.44, 1.335), (.525, 1.31), (.575, 1.28), (.60, 1.235)), -.25: ((0, 1.392), (.07, 1.391), (.44, 1.356), (.53, 1.333), (.585, 1.30), (.612, 1.25)), -.5: ((0, 1.405), (.07, 1.404), (.44, 1.372), (.535, 1.35), (.592, 1.315), (.62, 1.262)),
        -.72: ((0, 1.40), (.07, 1.399), (.44, 1.37), (.535, 1.348), (.594, 1.313), (.624, 1.26)), -.86: ((0, 1.38), (.07, 1.379), (.44, 1.35), (.54, 1.327), (.597, 1.292), (.63, 1.235)), -.97: ((0, 1.337), (.07, 1.336), (.44, 1.307), (.54, 1.285), (.602, 1.25), (.637, 1.19)), -1.06: ((0, 1.25), (.07, 1.249), (.44, 1.217), (.545, 1.195), (.615, 1.165), (.655, 1.11)),
        -1.15: ((0, 1.075), (.07, 1.075), (.40, 1.055), (.55, 1.04), (.645, 1.015), (.68, .985))}
def roof(y, k, up=0): x, z = (curve(y, [(a, s[k][i]) for a, s in ROOF.items()]) for i in (0, 1)); return P(x, y, z + up)
HATCH_R, HATCH_F, POST = -.70, -.22, -.70      # the hatch over the companion is open: with half of the weapons he stands up there. POST: the side window's rear end
def hull():
    Y = [-2.03, -1.95, -1.88, -1.8, -1.7, -1.6, -1.42, -1.28, CAB_R, -1.0, -.85, -.6, -.4, -.2, 0, .1, CAB_F, .4, .6, .8, 1.0, 1.18, 1.27, 1.36, 1.42]
    mid = lambda y: P(0, y, .6)
    def side():
        new()
        for a, b in zip(Y, Y[1:]):
            for k in range(8):
                if k < 4 and CAB_R < (a + b) / 2 < CAB_F: continue
                out([ring(a, k), ring(a, k + 1), ring(b, k + 1), ring(b, k)], P(0, (a + b) / 2, .55 if k > 3 else .3), smooth=True)
        nose = [P(*q) for q in ((0, 1.475, .81), (.07, 1.46, .815), (.13, 1.44, .82), (.185, 1.42, .82), (.235, 1.40, .80), (.245, 1.425, .70), (.245, 1.46, .58), (.235, 1.50, .43), (.225, 1.545, .28))]; new()      # the mouth in which the grille stands
        for k in range(8): out([ring(1.42, k), ring(1.42, k + 1), nose[k + 1], nose[k]], P(0, 1.2, .5), smooth=True)
        last = [ring(-2.03, k) for k in range(9)]; new(); c = P(0, -2.06, .40)
        for k in range(8): out([c, last[k], last[k + 1]], P(0, -1.8, .4), 'orange')
        R = [0, -.06, -.12, HATCH_F, -.4, -.55, HATCH_R, -.80, -.88, -.97, -1.02, -1.06, -1.11, CAB_R]; new()
        for a, b in zip(R, R[1:]):
            for k in range(5): out([roof(a, k), roof(a, k + 1), roof(b, k + 1), roof(b, k)], P(0, (a + b) / 2 + (.12 if b < -1 else 0), .9), smooth=True) if not (k == 1 and HATCH_R <= b and a <= HATCH_F and side.right) else None
            if a <= POST:      # behind the side window: the body goes up to the roof
                m = lambda y: mul(add(roof(y, 5), ring(y, 4)), .5); [out([p(a), q(a), q(b), p(b)], P(0, (a + b) / 2, 1), smooth=True) for p, q in ((lambda y: roof(y, 5), m), (m, lambda y: ring(y, 4)))]
        new()      # lining: dark, a little inside
        for a, b in ((0, HATCH_F), (HATCH_F, HATCH_R), (HATCH_R, -.86), (-.86, -1.02), (-1.02, -1.12)):
            for k in range(5):
                if k == 1 and a == HATCH_F and side.right: continue
                p = [roof(y, j, -.02) for y, j in ((a, k), (a, k + 1), (b, k + 1), (b, k))]; flat(p if normal(p)[2] < 0 else p[::-1], 'side_in')
        rail = [roof(y, 5) for y in (0, -.12, -.3, -.5, POST)]; K.tube(rail, .075, 'orange', 5, False)      # frame of the side window: rail, rear post with a round corner, sill
        w = [P(.624, POST + .0, 1.255), P(.635, -.70, 1.18), P(.65, -.70, 1.09), P(.66, -.685, 1.03), P(.665, -.64, 1.025)]; K.tube(w, .07, 'orange', 5, False)
        K.tube([ring(y, 4) for y in (POST, -.4, -.2, 0, .1)], .06, 'chrome', 5, False)
        new(); a0, a1, a2 = P(.585, .0, 1.205), P(.595, -.07, 1.215), P(.55, .02, 1.28); b0, b1, b2 = ring(.21, 4), ring(.10, 4), P(.555, .262, 1.03)      # the front post: outside, ahead, inside
        out([a0, a1, b1, b0], P(0, .1, 1.1)); out([a0, a2, b2, b0], P(.4, -.3, 1.1), 'orange'); out([a1, a2, b2, b1], P(.7, .3, 1.1), 'dark')
        g = [P(.597, .17, 1.0), P(.603, .035, .995), P(.588, .035, 1.175)]; out(g, P(0, .1, 1.1), 'mesh'); out(g, P(1.2, .1, 1.1), 'mesh'); tube([(.606, .03, .985), (.588, .02, 1.21)], .014, 'gun', 5, False)      # the quarter light, a grid
    side.right = True; n = len(K.faces); side(); right = K.faces[n:]; side.right = False; n = len(K.faces); side(); left = K.faces[n:]; del K.faces[n:]
    for p, uv, g, s in left:      # its mirror picture; soft over the middle line, for the points there are the same
        p = [(-x, y, z) for x, y, z in p][::-1]; shell(p, s) if abs(sum(b[0] for b in uv) / len(uv) - 350) < 350 and sum(b[1] for b in uv) / len(uv) < 526 * 1 else K.faces.append((p, uv[::-1], g, s))
def plates():
    """steel over the wind screen, with a slit and a grid in it; over the tail; the hatch"""
    low = lambda x: P(x, .262 - .07 * (x / .57) ** 2, 1.092 - .085 * (x / .57) ** 2); high = lambda x: P(x * .97, .02 - .02 * (x / .57) ** 2, 1.325 - .06 * (x / .57) ** 2); o = K.unit((0, .8, 1))
    at = lambda x, t, up=0: add(tuple(a + (b - a) * t for a, b in zip(low(x), high(x))), mul(o, up)); X = (-.565, -.3, 0, .3, .565)
    for t0, t1, up in ((-.03, .33, .05), (.67, 1.04, .09)):
        for a, b in zip(X, X[1:]):
            new(); p = [at(a, t0, up), at(b, t0, up), at(b, t1, up), at(a, t1, up)]; out(p, P(0, -.4, 1), 'grey'); p = [at(a, t0, up - .06), at(b, t0, up - .06), at(b, t1, up - .06), at(a, t1, up - .06)]; out(p, P(0, .8, 1.5), 'dark')
            for t in (t0, t1): out([at(a, t, up), at(b, t, up), at(b, t, up - .06), at(a, t, up - .06)], at((a + b) / 2, (t0 + t1) / 2, up - .03), 'grey')
        for x in (-.565, .565): out([at(x, t0, up), at(x, t1, up), at(x, t1, up - .06), at(x, t0, up - .06)], P(0, .1, 1.2), 'grey')
        for x in (-.44, 0, .44): K.tube([at(x, t0 + .01, up + .02), at(x, t1 - .01, up + .02)], .05, 'rust', 4)
    n = 9      # the grid in the slit
    for k in range(n): x = -.53 + 1.0 * k / n; [K.tube([at(x + (d < 0) * .1, .31, .02), at(x + (d > 0) * .1, .69, .02)], .018, 'gun', 3, False) for d in (1, -1)]
    for x in (-.40, 0, .40): K.tube([at(x, .3, .05), at(x, .7, .07)], .055, 'grey', 4, False)
    for i, x in enumerate((-.50, -.17, .17, .50)): box((x - .012, -.13, 1.30 if abs(x) > .4 else 1.355), (x + .012, .0, 1.33 if abs(x) > .4 else 1.385), 'gun', 0, frame=lambda p: (p[0], p[1], p[2] - max(0, p[1] + .1) * .3))
    # the tail: five plates one over the other, bent as the body is
    Y = (-1.74, -1.82, -1.9, -1.97, -2.03)
    for s in (1, -1):
        new()
        for a, b in zip(Y, Y[1:]):
            for k in range(4):
                f = lambda y, j: (lambda q: (s * (q[0] + .05 * j / 4), q[1] - .05, q[2] + .07))(ring(y, j)); p = [f(a, k), f(a, k + 1), f(b, k + 1), f(b, k)]; out(p, P(0, -1.6, .3), 'grey', True)
        e = [(lambda q: (s * (q[0] + .05 * j / 4), q[1] - .05, q[2] + .07))(ring(Y[0], j)) for j in range(5)]
        for j in range(4): g = [ring(Y[0], i) for i in (j, j + 1)]; g = [(s * q[0], q[1], q[2]) for q in g]; out([e[j], e[j + 1], g[1], g[0]], P(0, -1.9, .7), 'grey')
        for k in (1, 3): K.tube([(lambda q: (s * q[0], q[1] - .08, q[2] + .11))(ring(y, k)) for y in Y], .06, 'rust', 5)
    # the hatch: a frame of flat bars over the old roof; its half over the companion slid to the other side
    z = lambda x, y: (roof(y, 1)[2] + (roof(y, 2)[2] - roof(y, 1)[2]) * max(0, abs(x) - .07) / .37 - DOWN) / LONG
    for (x0, y0), (x1, y1) in (((-.46, HATCH_R), (.46, HATCH_R)), ((-.46, HATCH_F), (.46, HATCH_F)), ((-.46, HATCH_R), (-.46, HATCH_F)), ((.46, HATCH_R), (.46, HATCH_F)), ((.055, HATCH_R), (.055, HATCH_F))):
        m = ((x0 + x1) / 2, (y0 + y1) / 2); pts = [(x0, y0), m, (x1, y1)] if x0 != x1 else [(x0, y0), (x1, y1)]; new()
        for (a, b), (c, d) in zip(pts, pts[1:]):
            w = (.018, 0) if a == c else (0, .02); q = [(a - w[0], b - w[1]), (c - w[0], d - w[1]), (c + w[0], d + w[1]), (a + w[0], b + w[1])]; top = [P(u, v, z(u, v) + .022) for u, v in q]; low_ = [P(u, v, z(u, v) - .03) for u, v in q]; flat(top if normal(top)[2] > 0 else top[::-1], 'gun')
            for i in range(4): out([top[i], top[(i + 1) % 4], low_[(i + 1) % 4], low_[i]], mul(tuple(map(sum, zip(*top))), .25), 'gun')
    q = [(-.44, HATCH_R + .03), (-.06, HATCH_R + .03), (-.06, HATCH_F - .03), (-.44, HATCH_F - .03)]; top = [P(u, v, z(u, v) + .04) for u, v in q]; low_ = [P(u, v, z(u, v) + .005) for u, v in q]; new(); shell(top if normal(top)[2] > 0 else top[::-1], False)
    for i in range(4): out([top[i], top[(i + 1) % 4], low_[(i + 1) % 4], low_[i]], mul(tuple(map(sum, zip(*top))), .25), 'gun')
    # the rear window: a grid behind bent bars
    new(); g = lambda y, x: (lambda a, b: P(x, y, ((a[2] + (b[2] - a[2]) * min(1, abs(x) / .44)) - DOWN) / LONG + .022))(roof(y, 1), roof(y, 2)); H = lambda x: -1.035 - .06 * (x / .40) ** 2
    for x0, x1 in [(-.40 + .1 * k, -.30 + .1 * k) for k in range(8)]: p = [g(-1.135, x0), g(-1.135, x1), g(H(x1), x1), g(H(x0), x0)]; out(p, P(0, -.6, .9), 'mesh')
    for x in (-.31, -.2, -.1, .1, .2, .31): a, b, c = g(-1.148, x), g(-1.09, x), g(H(x) + .02, x); K.tube([a, add(a, (0, -.13, .05)), add(b, (0, -.16, .08)), add(c, (0, -.12, .1)), c], .035, 'dark', 4, False)
    tube([(0, -1.14, 1.10), (0, -1.03, 1.29)], .02, 'orange', 5, False)

# ---- fenders: the line of the top, of the edge over the wheel, and where they meet the hull (x, z)
# top: the line of the crown; hub, r = (ahead, up): the opening, an ellipse about the wheel, which lets the tyre be seen; low: the lower edge outside of it. The front one runs out into the running board, the rear one rises from it and is cut off high behind, so that the tyre is seen standing on the ground
FENDERS = dict(f=dict(top=[(.50, .292), (.60, .302), (.70, .36), (.80, .50), (.90, .655), (1.0, .755), (1.1, .805), (1.2, .822), (1.32, .808), (1.44, .75), (1.56, .635), (1.64, .50), (1.70, .37)], low=[(.50, .20), (.80, .205), (1.55, .29), (1.70, .29)],
                      inner=[(.50, .555, .285), (.8, .53, .50), (1.0, .515, .62), (1.18, .465, .64), (1.35, .40, .58), (1.5, .36, .42), (1.70, .42, .33)], edge=[(.50, .925), (.80, .945), (1.35, .945), (1.5, .93), (1.6, .885), (1.66, .82), (1.70, .72)], hub=HUB_F, z=.35, r=(.425, .335), Y=(.50, .62, .70, .758, .775, .85, 1.0, 1.184, 1.37, 1.52, 1.593, 1.608, 1.66, 1.70)),
               r=dict(top=[(-.70, .292), (-.80, .325), (-.9, .45), (-1.0, .615), (-1.1, .755), (-1.2, .83), (-1.32, .87), (-1.44, .88), (-1.56, .865), (-1.68, .81), (-1.8, .715), (-1.9, .59), (-1.97, .47), (-1.99, .43)], low=[(-.70, .20), (-1.0, .205), (-1.8, .375), (-1.99, .385)],
                      inner=[(-.70, .70, .285), (-.95, .70, .52), (-1.2, .68, .81), (-1.42, .62, .865), (-1.6, .56, .83), (-1.8, .49, .64), (-1.9, .47, .52), (-1.99, .50, .41)], edge=[(-.70, .925), (-.98, .945), (-1.75, .945), (-1.88, .915), (-1.96, .86), (-1.99, .78)], hub=HUB_R, z=.35, r=(.425, .335), Y=(-.70, -.82, -.92, -.990, -1.008, -1.085, -1.235, -1.417, -1.60, -1.75, -1.826, -1.842, -1.92, -1.99)))
def lip(F, y):
    """the lower edge: straight, then round a small corner into the opening, whose upper half is half an ellipse and whose ends go straight down"""
    k = (y - F['hub']) / F['r'][0]; low = curve(y, F['low']); c = .055; d = (abs(k) - 1) * F['r'][0]
    return max(low, F['z'] + F['r'][1] * math.sqrt(max(0, 1 - k * k))) if abs(k) <= 1 else low + (c - math.sqrt(c * c - (c - d) ** 2) if d < c else 0)
def places(F, n=20):
    """places along the fender: over the opening even steps of its angle, so that its edge is a clean bow; close together at its round corners"""
    h, r, (y0, y1) = F['hub'], F['r'][0], sorted((F['Y'][0], F['Y'][-1])); Y = {round(h - r * math.cos(math.pi * i / n), 4) for i in range(n + 1)}
    for s in (1, -1): Y |= {round(h + s * (r + d), 4) for d in (.0015, .012, .032, .055)}; e = y1 if s > 0 else y0; m = max(1, round((abs(e - h) - r - .055) / .06)); Y |= {round(h + s * (r + .055) + (e - h - s * (r + .055)) * i / m, 4) for i in range(m + 1)}
    return sorted((y for y in Y if y0 <= y <= y1), reverse=F['Y'][0] > F['Y'][-1])
def fender(which):
    """from the hull over a round crown down to the edge, which is rolled into a bead all along the opening"""
    F = FENDERS[which]; tile = 'fender_' + which; c1 = lambda n, y, i=1: curve(y, [(q[0], q[i]) for q in F[n]]); rows, long, L = [], [0], 0; new(); K.calm.add(K.group); PL = places(F)
    for y in PL:
        t, l, xi, zi, xo = c1('top', y), lip(F, y), c1('inner', y), c1('inner', y, 2), c1('edge', y); zi = min(zi, t - .005); h = max(.02, t - l); d = min(.17, h * .62); w = min(.26, (xo - xi) * .52); b = min(.02, h * .2)
        rows.append([P(*q) for q in ((xi, y, zi), (xi + (xo - xi - w) * .42, y, zi + (t - zi) * .74), *((xo - w + w * math.sin(a), y, t - d + d * math.cos(a)) for a in (0, .42, .80, 1.16, math.pi / 2)), (xo + .002, y, l + b * 1.7), (xo + .016, y, l + b * .9), (xo + .006, y, l))])
        if len(rows) > 1: L += math.dist(rows[-1][3], rows[-2][3]); long.append(L)
    m = rows[len(rows) // 2]; V = [0]
    for a, b in zip(m, m[1:]): V.append(V[-1] + math.dist(a, b))
    V = [v / V[-1] for v in V]; mid = lambda y, x: P(x, y, .2)
    for i in range(len(rows) - 1):
        a, b, y = rows[i], rows[i + 1], (PL[i] + PL[i + 1]) / 2
        for k in range(len(V) - 1):
            p, uv = [a[k], a[k + 1], b[k + 1], b[k]], [in_tile(tile, long[j] / L, V[m], 1) for j, m in ((i, k), (i, k + 1), (i + 1, k + 1), (i + 1, k))]; c = mul(tuple(map(sum, zip(*p))), .25); ok = dot(normal(p), sub(c, mid(F['hub'] + (y - F['hub']) * .6, .68 if k < 4 else .6))) > 0; face(p if ok else p[::-1], uv if ok else uv[::-1])
    new(); G = []      # the inside of the wheel house: a dark tunnel to the chassis
    for i, y in enumerate(PL):
        if i % 2 and 0 < i < len(PL) - 1 and abs(abs(y - F['hub']) - F['r'][0]) > .06: continue
        e = rows[i][-1]; G.append((e, (P(.44, 0, 0)[0], e[1], e[2] + .05)))
    for a, b in zip(G, G[1:]): p = [a[0], a[1], b[1], b[0]]; flat(p if dot(normal(p), sub(P(.7, F['hub'], .33), mul(add(a[0], b[1]), .5))) > 0 else p[::-1], 'dark')
    ends = [q[1] for q in G]; c = P(.44, F['hub'], .22)
    for a, b in zip(ends, ends[1:]): p = [c, a, b]; flat(p if normal(p)[0] > 0 else p[::-1], 'dark')
    if which == 'r': out([P(.47, -1.99, .39)] + rows[-1][::2] + [rows[-1][-1]], mul(tuple(map(sum, zip(*rows[-2]))), 1 / len(V)), 'orange')
def boards():
    """the running board: the fenders' own section carried on between them, orange at its edge, a tread plate on it, a seam plate with bolts over each joint"""
    new(); S = ((.53, .315), (.575, .292), (.925, .292), (.937, .255), (.937, .20), (.60, .20)); Y = (.52, -.72); q = [[P(x, y, z) for x, z in S] for y in Y]
    for k in range(5): p = [q[0][k], q[0][k + 1], q[1][k + 1], q[1][k]]; m = P(.75, -.1, .24); flat(p if dot(normal(p), sub(mul(add(p[0], p[2]), .5), m)) > 0 else p[::-1], 'dark' if k == 4 else 'orange', False)
    t = [P(x, y, .298) for x, y in ((.60, .48), (.915, .48), (.915, -.68), (.60, -.68))]; flat(t if normal(t)[2] > 0 else t[::-1], 'tread', False)
    for y in (.50, -.70): box((.57, y - .028, .286), (.944, y + .028, .306), 'grey', 0); box((.93, y - .028, .20), (.95, y + .028, .300), 'grey', 0)
def girder(rows, name, c):
    """a bent girder: rows of points across, closed at its ends"""
    new(); n = len(rows[0])
    for a, b in zip(rows, rows[1:]):
        m = mul(tuple(map(sum, zip(*(a + b)))), 1 / (2 * n))
        for k in range(n): j = (k + 1) % n; p = [a[k], a[j], b[j], b[k]]; q = mul(tuple(map(sum, zip(*p))), .25); w = (0, q[1] - m[1], q[2] - m[2]); flat(p if (normal(p)[1] * c[k] if k in c else dot(normal(p), w)) > 0 else p[::-1], name)
    for r, o in ((rows[0], rows[1]), (rows[-1], rows[-2])): out(r, mul(tuple(map(sum, zip(*o))), 1 / n), name)
def bumpers():
    F = ((0, 1.79, .185, .415), (.36, 1.785, .205, .455), (.72, 1.75, .25, .50), (.93, 1.67, .31, .52)); B = ((0, -2.18, .30, .60), (.36, -2.165, .312, .613), (.68, -2.10, .326, .632))
    for S, d in ((F, 1), (B, -1)):
        rows = []
        for x, y, l, h in [(-x, y, l, h) for x, y, l, h in S[:0:-1]] + list(S): rows.append([P(x, y - d * t, z) for t, z in ((.0, h), (.0, h - .045), (.045, h - .06), (.045, l + .06), (.0, l + .045), (.0, l), (.12, l + .005), (.12, h - .005))])      # its web lies back between the flanges
        girder(rows, 'rust', {1: d, 2: d, 3: d, 6: -d})
    def side():
        for d, x, y, l, h in ((1, .37, 1.785, .15, .54), (-1, .455, -2.15, .27, .655)):      # the posts, with holes; and what holds them
            y0, y1 = sorted((y + d * .03, y - d * .05)); box((x - .038, y0, l), (x + .038, y1, h), 'rust', 0)
            y0, y1 = sorted((y - d * .05, y - d * .5)); [box((x - .03, y0, z), (x + .03, y1, z + .045), 'dark', 0) for z in (h - .13,)]
        for z in (.185, .505): tube([(.37, 1.80, z), (.37, 1.985, z + .012)], [.024, .002], 'horn', 6, False)      # the spikes
        new(); g = [P(x, 1.752, z) for x, z in ((.19, .25), (.315, .262), (.315, .332), (.19, .32))]; flat(g if normal(g)[1] > 0 else g[::-1], 'amber'); box((.18, 1.735, .24), (.325, 1.75, .342), 'gun', 0)
        for x, y, z in ((.87, 1.66, .515), (.61, -2.06, .63)):      # the electrodes: a foot, a ribbed insulator, a rod with a ball
            c = P(x, y, z); lathe([(.15, 0), (.14, .09), (.09, .12), (.13, .19), (.08, .23), (.11, .30), (.05, .38)], c, 7, 'plug'); K.tube([add(c, (0, 0, .36)), add(c, (0, 0, .56))], .035, 'copper', 3, False); K.ball(add(c, (0, 0, .6)), (.085, .085, .085), 'copper', 6, 3)
        tube([(.42, -1.45, .215), (.42, -2.10, .21)], [.05, .055], 'gun', 8); o = P(.42, -2.103, .21); flat([(o[0] + .14 * math.cos(k * math.pi / 4), o[1], o[2] + .14 * math.sin(k * math.pi / 4)) for k in range(8)], 'dark')
    K.both(side); new(); g = [P(x, -2.143, z) for x, z in ((-.125, .37), (.125, .37), (.125, .50), (-.125, .50))]; g = g if normal(g)[1] < 0 else g[::-1]; face(g, [in_tile('plate', a, b) for a, b in [(.5 + x / .9, .5 - (z - P(0, 0, .435)[2]) / .431) for x, y, z in g]], False)
def lathe(profile, c, sides, name, axis=2, turn=1):
    """a round part about an upright (2) or lengthwise (1) line; its picture runs around it"""
    n = len(profile) - 1; top = profile[-1][1] or 1
    K.lathe(profile, sides, (lambda r, h, a: (c[0] + r * math.cos(a), c[1] + r * math.sin(a), c[2] + h)) if axis == 2 else (lambda r, h, a: (c[0] + r * math.cos(a), c[1] + turn * h, c[2] + r * math.sin(a))), lambda i, s, t: in_tile(name, t, 1 - (i + s) / n))
def grille():
    new(); a, b, c, d = (0, 1.505, .80), (0, 1.70, .235), (.23, 1.555, .235), (.24, 1.405, .81); lerp = lambda u, v: tuple((a[i] * (1 - u) + d[i] * u) * (1 - v) + (b[i] * (1 - u) + c[i] * u) * v for i in range(3))
    def side():
        new(); p = [P(*add(q, (0, -.035, 0))) for q in (a, b, c, d)]; flat(p if normal(p)[1] > 0 else p[::-1], 'dark')
        for k in range(12):
            v0 = .03 + .08 * k; v1 = v0 + .046; q = lambda u, v, o: P(*add(lerp(u, v), (0, o, 0))); s = [(v0, .014), (v1, .0)]; new()
            for (va, oa), (vb, ob) in zip(s, s[1:]): p = [q(0, va, oa), q(1, va, oa), q(1, vb, ob), q(0, vb, ob)]; flat(p if normal(p)[1] > 0 else p[::-1], 'slat')
    K.both(side); tube([(0, 1.49, .835), (0, 1.53, .80), (0, 1.625, .52), (0, 1.72, .235)], [.012, .016, .014, .014], 'chrome', 6); new(); K.both(lambda: out([P(0, 1.55, .80), P(.045, 1.50, .815), P(0, 1.60, .63)], P(0, 1.2, .7), 'chrome'))
    K.both(lambda: K.tube([P(*add(q, (0, .005, 0))) for q in (a, d, (.24, 1.48, .52), c)], .05, 'chrome', 5, False))
def drop(a): return 1 if math.sin(a) > 0 else 1 + .42 * abs(math.sin(a)) ** 3
def lamps():
    """pods like drops, their round end ahead"""
    c = P(.39, 1.44, .665)
    prof = [(0, -.78), (.15, -.62), (.28, -.32), (.36, .0), (.36, .06), (.31, .09)]; K.lathe(prof, 11, lambda r, h, a: (c[0] + r * math.cos(a) * .98, c[1] + h, c[2] + r * math.sin(a) * drop(a) - (.0 if h > -.3 else (h + .3) * .12)), lambda i, s, t: in_tile('chrome', t, 1 - (i + s) / 5))
    q = [.31, .18, 0]; K.lathe([(.31, .07), (.18, .13), (0, .15)], 11, lambda r, h, a: (c[0] + r * math.cos(a) * .98, c[1] + h, c[2] + r * math.sin(a) * drop(a)), lambda i, s, t: in_tile('lamp', .5 + 1.55 * q[i + s] * math.cos(2 * math.pi * t), .5 - 1.55 * q[i + s] * math.sin(2 * math.pi * t)))
    box((.375, 1.30, .50), (.405, 1.42, .60), 'chrome', 0)
    # the tail lamp: a drop of red glass on the rear fender
    m = P(.765, -1.885, .50); new(); ring_ = [(m[0] + x * .52, m[1] - .30 - .62 * z + .1, m[2] + z) for x, z in ((0, -.26), (.13, -.17), (.24, .05), (.27, .20), (.2, .31), (0, .34), (-.2, .31), (-.27, .20), (-.24, .05), (-.13, -.17))]
    ring_ = [(x, tail_y(x, z) - .03, z) for x, y, z in ring_]; o = (m[0], tail_y(m[0], m[2] + .1) - .15, m[2] + .08)
    for i in range(10): p = [o, ring_[i], ring_[(i + 1) % 10]]; n = normal(p); p = p if n[1] < 0 else p[::-1]; face(p, [in_tile('red', .5 + (x - m[0]) / .34, .5 - (z - m[2] - .04) / .66) for x, y, z in p])
    K.tube(ring_ + ring_[:1], .03, 'chrome', 3, False)
def tail_y(x, z):
    """where the rear fender's back is at a height (the title's units)"""
    z = (z - DOWN) / LONG; lo, hi = -1.99, -1.5
    for _ in range(18):
        y = (lo + hi) / 2
        if curve(y, FENDERS['r']['top']) - .02 < z: lo = y
        else: hi = y
    return P(0, lo, 0)[1]
GUN_X, GUN_Z, GUN_Y = .735, .885, -.06
BOX = box
def guns():
    """a cooled gun on each front fender: receiver, yellow jacket with a black band, flash cone, belt into the hood, a bracket"""
    X, Z = GUN_X, GUN_Z; c = P(X, 0, Z); box = lambda lo, hi, *a, **k: BOX((lo[0], lo[1] + GUN_Y, lo[2]), (hi[0], hi[1] + GUN_Y, hi[2]), *a, **k)
    box((X - .058, .585, Z - .10), (X + .058, .98, Z + .072), 'gun', .012); box((X - .042, .62, Z + .07), (X + .042, .80, Z + .09), 'gun', 0); box((X + .055, .80, Z - .02), (X + .075, .95, Z + .045), 'brass', 0); box((X - .02, .555, Z - .06), (X + .02, .59, Z + .05), 'gun', 0)
    at = lambda y: P(0, y + GUN_Y, 0)[1]; lathe([(.15, 0), (.265, .03), (.265, .66)], (c[0], at(.97), c[2]), 10, 'jacket', 1); lathe([(.275, 0), (.275, .17)], (c[0], at(.97) + .64, c[2]), 10, 'dark', 1); lathe([(.265, 0), (.265, .88)], (c[0], at(.97) + .79, c[2]), 10, 'jacket', 1)
    lathe([(.285, 0), (.285, .15), (.08, .17)], (c[0], at(.97) + 1.64, c[2]), 10, 'gun', 1); lathe([(.08, 0), (.16, .34), (.05, .12)], (c[0], at(.97) + 1.78, c[2]), 8, 'gun', 1)
    box((X - .018, 1.46, Z + .08), (X + .018, 1.485, Z + .125), 'gun', 0); box((X - .05, .72, Z - .22), (X + .05, .90, Z - .09), 'gun', 0, frame=lambda p: (p[0], p[1] + (Z - .09 - p[2]) * .35, p[2])); box((X - .035, 1.20, Z - .14), (X + .035, 1.30, Z - .06), 'gun', 0)
    S = [(X - .05, .80, Z + .02), (X - .10, .80, Z + .035), (X - .15, .80, Z - .0), (X - .18, .80, Z - .09), (X - .225, .80, Z - .15), (X - .27, .80, Z - .13)]
    for a, b in zip(S, S[1:]): new(); m = lambda p, dy: P(p[0], p[1] + dy + GUN_Y, p[2]); p = [m(a, -.045), m(a, .045), m(b, .045), m(b, -.045)]; flat(p, 'brass'); flat(p[::-1], 'brass')
def trim():
    """handles, mirrors, plates on doors and hood, aerial"""
    box((.70, -.80, .892), (.728, -.61, .92), 'chrome', 0); box((.68, -.79, .875), (.712, -.75, .935), 'chrome', 0)
    tube([(.62, .06, .985), (.70, .05, 1.0), (.735, .045, 1.05)], .009, 'chrome', 4, False); K.lathe([(.0, -.17), (.13, -.12), (.17, 0), (0, .01)], 8, lambda r, h, a: add(P(.745, .04, 1.075), (r * math.cos(a), h, r * math.sin(a))), lambda i, s, t: in_tile('chrome', t, (i + s) / 3))
    z = lambda y: ring(y, 6)[0] / WIDE      # the plate along the door's foot, with straps
    for a, b in ((-.64, -.36), (-.36, -.08), (-.08, .22)): box((min(z(a), z(b)) - .01, a + .004, .315), (max(z(a), z(b)) + .018, b - .004, .53), 'grey', 0)
    for y in (-.55, .02): box((z(y), y - .045, .31), (z(y) + .034, y + .045, .56), 'gun', 0)
def inside():
    new(); f, x0 = .375, .60
    def side():
        new()
        for a, b in ((-1.0, -.7), (-.7, -.35), (-.35, 0), (0, .2)): X = lambda y: ring(y, 4)[0] / WIDE - .035; p = [P(X(a), a, 1.0), P(X(b), b, .99), P(X(b), b, f), P(X(a), a, f)]; flat(p if normal(p)[0] < 0 else p[::-1], 'side_in')
        p = [P(.66, y, z) for y, z in ((-1.0, .98), (-1.0, 1.2), (-.86, 1.24), (-.72, 1.26), (-.72, 1.0))]; flat(p if normal(p)[0] < 0 else p[::-1], 'side_in')
        x = .385; g = lambda p: (p[0], p[1] - (p[2] - .5) * .22, p[2]); box((x - .19, -.62, f), (x + .19, -.18, .455), 'seat', 0); box((x - .19, -.66, .44), (x + .19, -.565, .86), 'seat', .02, frame=g); box((x - .11, -.655, .86), (x + .11, -.58, .97), 'seat', 0, frame=g)
        tube([(.45, -.95, f), (.47, -.93, 1.0), (.42, -.90, 1.28), (0, -.90, 1.315)], .02, 'jacket', 6, False)      # the cage
    K.both(side); new(); flat([P(-.62, -1.0, f), P(.62, -1.0, f), P(.62, .28, f), P(-.62, .28, f)], 'dark'); p = [P(-.66, -.99, f), P(.66, -.99, f), P(.66, -.99, 1.02), P(-.66, -.99, 1.02)]; flat(p if normal(p)[1] > 0 else p[::-1], 'side_in'); p = [P(-.64, -.99, 1.02), P(.64, -.99, 1.02), P(.64, -1.14, 1.05), P(-.64, -1.14, 1.05)]; flat(p if normal(p)[2] > 0 else p[::-1], 'dark')
    p = [P(-.58, .19, f), P(.58, .19, f), P(.58, .19, 1.0), P(-.58, .19, 1.0)]; flat(p if normal(p)[1] < 0 else p[::-1], 'dark'); new(); q = [P(-.57, .06, .76), P(.57, .06, .76), P(.57, .1, .945), P(-.57, .1, .945)]; ok = normal(q)[1] < 0; uv = [in_tile('dash', a, b) for a, b in ((1, 1), (0, 1), (0, 0), (1, 0))]; face(q if ok else q[::-1], uv if ok else uv[::-1], False)
    p = [P(-.57, .1, .945), P(.57, .1, .945), P(.57, .25, 1.02), P(-.57, .25, 1.02)]; flat(p if normal(p)[2] > 0 else p[::-1], 'gun'); box((-.13, -.9, f), (.13, .1, .52), 'dark', 0); tube([(.02, -.22, .52), (.03, -.18, .66)], .012, 'chrome', 5); K.ball(P(.03, -.18, .68), (.09, .09, .09), 'horn', 7, 5)
def under(): new(); p = [P(-.48, -2.0, .27), P(.48, -2.0, .27), P(.55, 1.55, .25), P(-.55, 1.55, .25)]; flat(p if normal(p)[2] < 0 else p[::-1], 'dark'); box((-.12, .4, .13), (.12, .9, .28), 'dark', 0)
def build():
    hull(); plates(); K.both(boards); bumpers(); grille(); K.both(lamps); K.both(guns); K.both(trim); inside(); under()

def wheel():
    """what is seen of a wheel from outside, over the base's tyre (radius 1.2), x = 0 at its side: a white wall, a steel rim with five openings, nuts; and a dark disc that closes it towards the inside"""
    n = 24; prof = [(1.185, -.10), (1.12, -.012), (1.03, .012), (.99, .03), (.81, .03), (.785, -.02), (.75, -.035), (.68, -.17), (.30, -.20), (.27, -.10), (.21, -.03), (0, .01)]
    K.lathe(prof, n, lambda r, h, a: (h, r * math.cos(a), r * math.sin(a)), lambda i, s, t: in_tile('wheel', .5 + .5 * prof[i + s][0] / 1.19 * math.cos(2 * math.pi * t), .5 - .5 * prof[i + s][0] / 1.19 * math.sin(2 * math.pi * t)))
    if sum(K.normal(p)[0] for p, *_ in K.faces) < 0: K.faces[:] = [(p[::-1], uv[::-1], g, s) for p, uv, g, s in K.faces]      # a dish has no outside of its own
    for k in range(5): a = 2 * math.pi * (k + .5) / 5; c = (-.21, .40 * math.cos(a), .40 * math.sin(a)); K.lathe([(.05, -.05), (.05, .07), (0, .09)], 5, lambda r, h, b: (c[0] + h, c[1] + r * math.cos(b), c[2] - r * math.sin(b)), lambda i, s, t: in_tile('chrome', t, (i + s) / 2))
    new(); flat([(-.75, .9 * math.cos(2 * math.pi * k / 14), -.9 * math.sin(2 * math.pi * k / 14)) for k in range(14)], 'dark')
def bolt():
    """the electric arc: one long from y 0 to 1 (src/our_weapons.cpp stretches it from the vehicle to whom it holds), broken as lightning is, with branches: three thin blades about each piece"""
    r = random.Random(8); new()
    def line(pts, w):
        for (a, wa), (b, wb) in zip(zip(pts, w), zip(pts[1:], w[1:])):
            for k in range(3):
                t = math.pi * k / 3 + .3; o = (math.cos(t), 0, math.sin(t)); p = [add(a, mul(o, -wa)), add(a, mul(o, wa)), add(b, mul(o, wb)), add(b, mul(o, -wb))]; uv = [in_tile('bolt', u, v) for u, v in ((.0, .03), (.0, .97), (1, .97), (1, .03))]; face(p, uv, False); face(p[::-1], uv[::-1], False)
    for s, wide in ((0, 4.2), (1, 2.6)):      # Black's: a tenth of its length
        n = 15; pts = [(0, 0, 0)]
        for i in range(1, n): e = min(1, 4 * i / n, 4 * (n - i) / n); pts.append((r.uniform(-1, 1) * wide * e, (i + r.uniform(-.3, .3)) / n, r.uniform(-1, 1) * wide * e))
        pts.append((0, 1, 0)); line(pts, [.34 - .16 * s] * (n + 1))
        for i in range(3, n - 1, 4): a = pts[i]; q = [a]; [q.append(add(q[-1], (r.uniform(-.2, .9) * (1 if a[0] > 0 else -1), .032, r.uniform(-.3, .8)))) for _ in range(3)]; line(q, [.16, .12, .08, .01])

# ---- the paint
Z, S = K.Z, K.S; ORANGE, WHITE = (204, 90, 32), (226, 216, 200)
def rusty(a, b, seed, much=.5, runs=None):
    """rust that eats through: spots with a dark edge and bare metal in the middle, runs under them"""
    w, h = a.size; m = grain(w, h, seed, ((70, .4), (18, .34), (5, .26))); cut = int(178 - 34 * much); s = m.point(lambda v: max(0, min(255, (v - cut) * 11))); laid(a, (128, 46, 14), s.filter(ImageFilter.MaxFilter(7)).filter(ImageFilter.GaussianBlur(3)).point(lambda v: int(v * .7))); a.paste(tint(grain(w, h, seed + 4, ((9, .6), (3, .4))), (54, 34, 26), (138, 82, 50)), (0, 0), s)
    k = m.point(lambda v: max(0, min(255, (v - cut - 24) * 12))); a.paste(tint(grain(w, h, seed + 6, ((14, .5), (4, .5))), (72, 74, 78), (146, 148, 150)), (0, 0), k); b.paste(40, (0, 0), s)
    if runs:
        r = random.Random(seed); d = Image.new('L', (w, h)); q = ImageDraw.Draw(d)
        for _ in range(runs): x, y, l = r.randrange(w), r.randrange(int(h * .7)), r.randrange(h // 10, h // 3); [q.line((x + i, y, x + i + r.randrange(-3, 4), y + int(l * r.random())), fill=r.randrange(50, 130), width=3) for i in range(0, r.randrange(4, 26), 3)]
        laid(a, (112, 40, 14), d.filter(ImageFilter.GaussianBlur(2)))
def enamel(w, h, seed, much=.5, runs=None):
    a, b = coat(w, h, ORANGE, seed, .9); laid(a, (240, 128, 44), grain(w, h, seed + 21, ((150, .6), (40, .4))).point(lambda v: max(0, v - 120) // 2)); laid(a, (176, 52, 14), grain(w, h, seed + 31, ((110, .6), (30, .4))).point(lambda v: max(0, v - 132))); rusty(a, b, seed + 50, much, runs); return a, b
def old_white(im, m, seed): w, h = im.size; g = grain(w, h, seed, ((26, .4), (8, .34), (3, .26))); laid(im, WHITE, ImageChops.multiply(m, g.point(lambda v: 250 if v > 96 else max(0, (v - 78) * 13)))); laid(im, (168, 122, 86), ImageChops.multiply(m, grain(w, h, seed + 3, ((44, .5), (11, .5))).point(lambda v: max(0, v - 146) * 2)))
def steel(w, h, seed):
    a, b = iron(w, h, seed, (70, 72, 74), (126, 129, 132)); a = Image.blend(a, tint(grain(w, h, seed + 1, ((220, .6), (6, .2), (3, .2))), (66, 68, 71), (128, 131, 134)), .55); laid(a, (34, 32, 31), grain(w, h, seed + 7, ((60, .5), (15, .5))).point(lambda v: max(0, 104 - v) * 3)); laid(a, (116, 62, 34), grain(w, h, seed + 8, ((34, .5), (9, .3), (3, .2))).point(lambda v: max(0, v - 150) * 5)); return a, b
def seams(d, pts, w=5): d.line([(x + 2, y + 3) for x, y in pts], fill=(238, 142, 74), width=2); d.line(pts, fill=(46, 20, 10), width=w, joint='curve')
def rivets(d, pts, r=5):
    for x, y in pts: d.ellipse((x - r, y - r + 2, x + r, y + r + 2), fill=(24, 22, 22)); d.ellipse((x - r, y - r, x + r, y + r), fill=(128, 126, 124)); d.ellipse((x - r * .6, y - r * .7, x + r * .2, y), fill=(190, 188, 184))
def eight(size):
    """the figure on the doors: two rings, the upper one smaller"""
    w, h = size; k = 4; m = Image.new('L', (w * k, h * k)); d = ImageDraw.Draw(m); W, H = w * k, h * k
    d.ellipse((W * .13, 0, W * .87, H * .54), fill=255); d.ellipse((0, H * .42, W, H), fill=255); d.ellipse((W * .34, H * .12, W * .66, H * .41), fill=0); d.ellipse((W * .27, H * .56, W * .73, H * .87), fill=0); return m.resize((w, h), Image.LANCZOS)
def paint(path):
    im, sh = Image.new('RGB', (S, S), (90, 60, 40)), Image.new('L', (S, S), 60); size = lambda n: (T[n][2] * Z, T[n][3] * Z)
    def lay(name, a, b=60): x, y, w, h = (v * Z for v in T[name]); im.paste(a, (x, y)); sh.paste(b, (x, y, x + w, y + h) if isinstance(b, int) else (x, y))
    down = Image.linear_gradient('L'); soil = lambda a, seed, k=1.2: laid(a, (66, 46, 34), ImageChops.multiply(grain(*a.size, seed, ((50, .5), (12, .3), (4, .2))), down.resize(a.size).point(lambda v: int(max(0, v - 130) * k))).point(lambda v: min(255, v * 2)))
    def bare(a, b, pts, seed, bolts=True, about=True):      # a plate of steel let into the body
        w, h = a.size; m = Image.new('L', (w, h)); ImageDraw.Draw(m).polygon(pts, fill=255); q, s = steel(w, h, seed); a.paste(q, (0, 0), m); b.paste(s, (0, 0), m); d = ImageDraw.Draw(a); seams(d, pts + pts[:1], 6)
        if bolts:
            c = (sum(x for x, _ in pts) / len(pts), sum(y for _, y in pts) / len(pts)); P_ = []
            for (x0, y0), (x1, y1) in zip(pts, pts[1:] + pts[:1]): n = max(1, int(math.hypot(x1 - x0, y1 - y0) / 62)); P_ += [(x0 + (x1 - x0) * (i + .5) / n, y0 + (y1 - y0) * (i + .5) / n) for i in range(n)]
            rivets(d, [(x + (c[0] - x) * 16 / max(16, math.hypot(c[0] - x, c[1] - y)), y + (c[1] - y) * 16 / max(16, math.hypot(c[0] - x, c[1] - y))) for x, y in P_], 5)
    # the sides: ahead is right
    w, h = size('side'); a, b = enamel(w, h, 201, .12, 26); X = lambda y: (y - SIDE_Y[0]) / (SIDE_Y[1] - SIDE_Y[0]) * w; Y = lambda z: (1 - (z - SIDE_Z[0]) / (SIDE_Z[1] - SIDE_Z[0])) * h; at = lambda *q: [(X(y), Y(z)) for y, z in q]
    bare(a, b, at((.27, .90), (.60, .865), (1.02, .84), (1.35, .72), (1.42, .60), (1.40, .30), (.42, .30), (.31, .42), (.27, .62)), 211); bare(a, b, at((-.955, .975), (-1.2, .935), (-1.52, .83), (-1.45, .66), (-1.1, .56), (-.98, .60), (-.96, .80)), 212)
    d = ImageDraw.Draw(a); seams(d, at((.24, .97), (.235, .72), (.22, .50), (.16, .33), (.05, .31), (-.66, .31), (-.80, .38), (-.90, .58), (-.94, .82), (-.935, 1.0))); seams(d, at((.235, .555), (-.89, .555)), 4); seams(d, at((.24, .90), (1.40, .745)), 4)
    for y in (.44, .60, .76): q = [X(y - .045), Y(.945 - (y - .4) * .13), X(y + .045), Y(.905 - (y - .4) * .13)]; d.rounded_rectangle(q, 12, fill=(16, 14, 14), outline=(60, 28, 14), width=4); d.arc((q[0] - 3, q[1] - 3, q[2] + 3, q[3] + 3), 180, 340, fill=(244, 160, 92), width=3)
    c, r = (X(-.24), Y(.765)), (Y(.765) - Y(.985)); m = Image.new('L', (w, h)); ImageDraw.Draw(m).ellipse((c[0] - r, c[1] - r, c[0] + r, c[1] + r), fill=255); old_white(a, m, 221); g = eight((int(r * .98), int(r * 1.52))); o = Image.new('L', (w, h)); o.paste(g, (int(c[0] - g.width / 2), int(c[1] - g.height / 2))); laid(a, (22, 20, 20), ImageChops.multiply(o, grain(w, h, 222, ((14, .5), (4, .5))).point(lambda v: 252 if v > 74 else 90)))
    m = Image.new('L', (w, h)); ImageDraw.Draw(m).polygon(at((-.88, .535), (-.80, .33), (-.66, .33), (-.62, .535)), fill=255); a.paste(steel(w, h, 213)[0], (0, 0), m); d = ImageDraw.Draw(a); [d.ellipse((X(-.835 + .032 * i) - 6, Y(.505 - .036 * j) - 6, X(-.835 + .032 * i) + 6, Y(.505 - .036 * j) + 6), fill=(12, 11, 11)) for i in range(5) for j in range(5)]
    seams(d, at((-.72, 1.25), (-.80, 1.05), (-1.02, 1.03), (-1.14, 1.0)), 3); soil(a, 231); lay('side', a, b)
    # from above: ahead is right
    w, h = size('top'); a, b = enamel(w, h, 202, .15); Y = lambda x: (x - TOP_X[0]) / (TOP_X[1] - TOP_X[0]) * h; m = Image.new('L', (w, h)); q = ImageDraw.Draw(m); [q.rectangle((0, min(Y(u), Y(v)), w, max(Y(u), Y(v))), fill=255) for u, v in ((-.095, .095), (.155, .225), (-.155, -.225))]; q.polygon([(X(1.36), 0), (X(1.36), Y(-.12)), (X(1.47), Y(0)), (X(1.36), Y(.12)), (X(1.36), h), (w, h), (w, 0)], fill=0); old_white(a, m, 223)
    d = ImageDraw.Draw(a); s = lambda pts: [seams(d, [(X(y), Y(k * x)) for y, x in pts], 4) for k in (1, -1)]
    s([(.235, 0), (.225, .56)]); s([(-1.17, 0), (-1.17, .60)]); s([(-1.33, 0), (-1.35, .3), (-1.42, .42), (-1.60, .47), (-1.75, .46)]); s([(.30, .52), (1.0, .37), (1.38, .20)]); rivets(d, [(X(.27), Y(-.48 + .12 * k)) for k in range(9)], 4)
    x0, y0, x1, y1 = X(HATCH_R + .03), Y(-.44), X(HATCH_F - .03), Y(-.06); q, _ = coat(int(x1 - x0), int(y1 - y0), (190, 84, 32), 214, 1); a_ = Image.new('L', q.size); ImageDraw.Draw(a_).rectangle((0, q.height * .56, q.width, q.height * .74), fill=255); old_white(q, a_, 224); rusty(q, Image.new('L', q.size), 215, 1.1); d_ = ImageDraw.Draw(q); [d_.line((0, y, q.width, y), fill=(60, 26, 14), width=3) for y in range(0, q.height, 34)]; rivets(d_, [(x, y) for x in range(16, q.width, 60) for y in (14, q.height - 14)], 5); a.paste(q, (int(x0), int(y0)))
    lay('top', a, b)
    # fenders: along them, from the hull (above) to the edge
    for n, s_ in (('fender_f', 203), ('fender_r', 204)): w, h = size(n); a, b = enamel(w, h, s_, .1, 14); laid(a, (118, 34, 14), ImageChops.multiply(down.resize((w, h)).point(lambda v: max(0, v - 196) * 2.2), grain(w, h, s_ + 5, ((30, .5), (8, .5)))).point(lambda v: min(200, v * 2))); laid(a, (96, 34, 16), ImageChops.multiply(down.transpose(Image.ROTATE_90).resize((w, h)).point(lambda v: max(0, v - 222, 33 - v) * 4), grain(w, h, s_ + 6)).point(lambda v: min(150, v * 1.6))); lay(n, a, b)
    lay('orange', *enamel(*size('orange'), 205, .1)); w, h = size('dark'); lay('dark', tint(grain(w, h, 206), (13, 13, 14), (36, 36, 38)), 26)
    # steel plates, girders, chequer plate
    a, b = steel(*size('grey'), 207); lay('grey', a, b); a, b = steel(*size('side_in'), 217); lay('side_in', tint(a.convert('L'), (14, 14, 15), (78, 74, 68)), 30)
    w, h = size('rust'); a = tint(grain(w, h, 208, ((60, .4), (16, .35), (4, .25))), (58, 26, 18), (150, 74, 44)); laid(a, (156, 128, 116), grain(w, h, 218, ((90, .5), (9, .3), (3, .2))).point(lambda v: max(0, v - 152) * 4)); laid(a, (40, 22, 18), grain(w, h, 219, ((30, .5), (7, .5))).point(lambda v: max(0, 92 - v) * 5)); r = random.Random(9); d = ImageDraw.Draw(a); [d.line((x, y, x + r.randrange(20, 120), y + r.randrange(-8, 9)), fill=(176, 132, 112), width=1) for x, y in [(r.randrange(w), r.randrange(h)) for _ in range(60)]]; lay('rust', a, 46)
    w, h = size('tread'); a = tint(grain(w, h, 209, ((50, .5), (10, .3), (4, .2))), (70, 34, 28), (142, 88, 74)); d = ImageDraw.Draw(a)
    for j in range(0, h // 13 + 1):
        for i in range(0, w // 26 + 1): x, y = i * 26 + (j & 1) * 13, j * 13; k = 7 if (i + j) & 1 else -7; d.line((x - 7, y - k * .6, x + 7, y + k * .6), fill=(54, 26, 22), width=5); d.line((x - 7, y - k * .6 - 2, x + 7, y + k * .6 - 2), fill=(178, 128, 112), width=2)
    laid(a, (36, 24, 22), grain(w, h, 216, ((80, .6), (20, .4))).point(lambda v: max(0, 110 - v) * 3)); lay('tread', a, 70)
    w, h = size('mesh'); a = Image.new('RGB', (w, h), (10, 10, 11)); d = ImageDraw.Draw(a)
    for x in range(-h, w + h, 24): d.line((x, 0, x + h * .75, h), fill=(66, 66, 66), width=8); d.line((x + h * .75, 0, x, h), fill=(66, 66, 66), width=8); d.line((x, 0, x + h * .75, h), fill=(186, 186, 182), width=4); d.line((x + h * .75, 0, x, h), fill=(168, 168, 164), width=4)
    lay('mesh', a, 90)
    w, h = size('jacket'); a, b = coat(w, h, (150, 140, 30), 226, 1); laid(a, (84, 82, 20), grain(w, h, 227, ((60, .5), (14, .5))).point(lambda v: max(0, v - 118) * 2)); laid(a, (54, 48, 30), grain(w, h, 228, ((22, .5), (6, .5))).point(lambda v: max(0, v - 158) * 6)); lay('jacket', a, b); a, b = iron(*size('gun'), 229, (30, 31, 34), (96, 98, 102)); lay('gun', a, b)
    w, h = size('chrome'); a = Image.new('RGB', (w, h)); d = ImageDraw.Draw(a)
    for y in range(h): v = .5 + .5 * math.sin(y / h * 8.2 + .4); c_ = int(70 + 122 * v); d.line((0, y, w, y), fill=(c_, c_ + 2, c_ + 5))
    laid(a, (84, 58, 40), grain(w, h, 230, ((24, .5), (6, .5))).point(lambda v: max(0, v - 140) * 4)); lay('chrome', a, 190); w, h = size('slat'); a = tint(grain(w, h, 232, ((40, .5), (8, .5))), (104, 98, 90), (206, 200, 190)); laid(a, (110, 64, 36), grain(w, h, 233, ((26, .5), (6, .5))).point(lambda v: max(0, v - 146) * 4)); lay('slat', a, 170)
    w, h = size('lamp'); a = Image.new('RGB', (w, h), (120, 124, 126)); d = ImageDraw.Draw(a); c_ = w / 2; [d.ellipse((c_ - r_, c_ - r_, c_ + r_, c_ + r_), fill=(int(146 + 104 * (1 - r_ / c_)), int(148 + 98 * (1 - r_ / c_)), int(140 + 84 * (1 - r_ / c_)))) for r_ in range(int(c_), 0, -1)]; [d.line((x, 0, x, h), fill=(150, 152, 146), width=2) for x in range(0, w, 11)]; lay('lamp', a, 235)
    w, h = size('red'); a = Image.new('RGB', (w, h), (96, 8, 12)); d = ImageDraw.Draw(a); [d.ellipse((w / 2 - r_, h * .4 - r_ * 1.2, w / 2 + r_, h * .4 + r_ * 1.2), fill=(int(120 + 115 * (1 - r_ / w * 1.6)), 14, 22)) for r_ in range(int(w * .6), 0, -1)]; lay('red', a, 235)
    w, h = size('amber'); a = tint(grain(w, h, 234), (176, 104, 14), (246, 176, 40)); d = ImageDraw.Draw(a); [d.line((x, 0, x, h), fill=(140, 82, 12), width=3) for x in range(6, w, 11)]; d.rectangle((0, 0, w - 1, h - 1), outline=(40, 30, 24), width=5); lay('amber', a, 200)
    w, h = size('plate'); a, _ = coat(w, h, (226, 104, 30), 235, 1); d = ImageDraw.Draw(a); d.rectangle((0, 0, w - 1, h - 1), outline=(30, 24, 20), width=5); digits(d, '032 408', w * .07, h * .40, w * .9, h * .46); digits(d, '1941', w * .70, h * .12, w * .24, h * .17)
    for i, c in enumerate('ILLINOIS'):
        x, y, g, t = w * (.07 + .068 * i), h * .12, w * .04, h * .17; L = dict(I=((.5, 0), (.5, 1)), L=((0, 0), (0, 1), (1, 1)), N=((0, 1), (0, 0), (1, 1), (1, 0)), O=((0, 0), (1, 0), (1, 1), (0, 1), (0, 0)), S=((1, 0), (0, 0), (0, .5), (1, .5), (1, 1), (0, 1)))[c]; d.line([(x + a_ * g, y + b_ * t) for a_, b_ in L], fill=(28, 22, 20), width=4)
    lay('plate', a, 80)
    w, h = size('seat'); a = tint(grain(w, h, 236, ((40, .4), (9, .3), (3, .3))), (34, 26, 20), (92, 72, 52)); d = ImageDraw.Draw(a); [(d.line((x, 0, x, h), fill=(20, 15, 12), width=5), d.line((x + 5, 0, x + 5, h), fill=(112, 90, 68), width=2)) for x in range(14, w, 38)]; lay('seat', a, 60)
    w, h = size('dash'); a, _ = coat(w, h, (150, 66, 24), 237, 1); d = ImageDraw.Draw(a)
    for x, r_ in ((.18, .36), (.36, .36), (.52, .2), (.62, .2)): c_ = (w * x, h * .5); r_ *= h; d.ellipse((c_[0] - r_, c_[1] - r_, c_[0] + r_, c_[1] + r_), fill=(176, 172, 160)); r_ *= .84; d.ellipse((c_[0] - r_, c_[1] - r_, c_[0] + r_, c_[1] + r_), fill=(16, 14, 12)); [d.line((c_[0] + r_ * .7 * math.cos(t), c_[1] + r_ * .7 * math.sin(t), c_[0] + r_ * .94 * math.cos(t), c_[1] + r_ * .94 * math.sin(t)), fill=(230, 214, 170), width=3) for t in [2.4 + .47 * k for k in range(11)]]; d.line((*c_, c_[0] + r_ * .7 * math.cos(3.9), c_[1] + r_ * .7 * math.sin(3.9)), fill=(232, 70, 30), width=4)
    d.rectangle((w * .72, h * .2, w * .95, h * .8), fill=(40, 34, 30), outline=(120, 104, 84), width=4); lay('dash', a, 80)
    w, h = size('brass'); a = tint(grain(w, h, 238), (112, 80, 30), (206, 164, 84)); d = ImageDraw.Draw(a); [(d.line((x, 0, x, h), fill=(48, 34, 16), width=6), d.line((x + 9, 0, x + 9, h), fill=(240, 214, 146), width=3)) for x in range(0, w, 20)]; lay('brass', a, 170)
    w, h = size('plug'); a = tint(grain(w, h, 239, ((20, .5), (6, .5))), (186, 180, 170), (240, 236, 228)); laid(a, (90, 66, 48), grain(w, h, 240, ((16, .5), (5, .5))).point(lambda v: max(0, v - 160) * 5)); d = ImageDraw.Draw(a); d.rectangle((0, int(h * .8), w, h), fill=(104, 104, 104)); lay('plug', a, 200)
    w, h = size('horn'); lay('horn', tint(grain(w, h, 241, ((20, .5), (5, .5))), (150, 138, 124), (232, 222, 206)), 120); w, h = size('copper'); lay('copper', tint(grain(w, h, 242), (138, 72, 34), (236, 156, 96)), 220)
    # the arc: white in the middle; blue or violet come from the light it is given (car.json: glow)
    w, h = size('bolt'); a = Image.new('RGB', (w, h)); d = ImageDraw.Draw(a)
    for y in range(h): k = min(1, max(0, 1 - abs(2 * y / h - 1)) * 1.6) ** 1.5; d.line((0, y, w, y), fill=tuple(int(c + (255 - c) * k) for c in (100, 80, 255)))
    lay('bolt', a, 255)      # the shine is what shines here: the light of the lamps' material goes by it
    # the wheel from outside: the tyre's black shoulder with its blocks, a white band, an orange rim with five openings, a chrome cap with the 8. Nothing on it runs round: rings look like a wheel that never stops
    w, h = size('wheel'); a = tint(grain(w, h, 243, ((40, .5), (8, .5))), (17, 17, 18), (40, 40, 42)); b = Image.new('L', (w, h), 26); d = ImageDraw.Draw(a); c_, k = w / 2, w / 2 / 1.19; at = lambda r_, t_: (c_ + r_ * k * math.cos(t_), c_ + r_ * k * math.sin(t_)); circle = lambda r_: (c_ - r_ * k, c_ - r_ * k, c_ + r_ * k, c_ + r_ * k)
    for i in range(40): t0 = 2 * math.pi * i / 40; d.polygon([at(1.19, t0), at(1.19, t0 + .06), at(1.085, t0 + .075), at(1.085, t0 + .03)], fill=(8, 8, 8)); d.line([at(1.19, t0 + .064), at(1.085, t0 + .08)], fill=(66, 66, 67), width=3)
    m = Image.new('L', (w, h)); q = ImageDraw.Draw(m); q.ellipse(circle(1.0), fill=255); q.ellipse(circle(.80), fill=0); wall = tint(grain(w, h, 244, ((50, .5), (12, .3), (4, .2))), (170, 167, 158), (222, 218, 208)); laid(wall, (104, 84, 64), grain(w, h, 245, ((30, .5), (9, .5))).point(lambda v: max(0, v - 150) * 3)); a.paste(wall, (0, 0), m); d = ImageDraw.Draw(a)
    for t0, r0, r1, wd in ((.4, .82, 1.0, 16), (.52, .86, 1.0, 9), (2.7, .8, .97, 20), (4.4, .84, 1.0, 12), (4.55, .8, .93, 7)): d.line([at(r0, t0), at(r1, t0 + .05)], fill=(62, 54, 46), width=wd)      # scrapes and kicks across the white
    m = Image.new('L', (w, h)); ImageDraw.Draw(m).ellipse(circle(.79), fill=255); rim, rs = enamel(w, h, 246, .55); a.paste(rim, (0, 0), m); b.paste(rs, (0, 0), m); d = ImageDraw.Draw(a)
    d.ellipse(circle(.80), outline=(24, 20, 18), width=9); d.ellipse(circle(.69), outline=(112, 44, 14), width=7)
    for i in range(5):
        t0 = 2 * math.pi * i / 5; pts = [at(r_, t0 + s_) for r_, s_ in ((.38, -.24), (.43, -.36), (.60, -.36), (.645, -.28), (.655, 0), (.645, .28), (.60, .36), (.43, .36), (.38, .24), (.37, 0))]; d.polygon(pts, fill=(12, 11, 11)); d.line(pts + pts[:1], fill=(92, 36, 12), width=8, joint='curve'); d.line(pts[2:7], fill=(240, 150, 84), width=4)
    d.ellipse(circle(.33), fill=(40, 34, 30)); cap, cs = steel(w, h, 247); m = Image.new('L', (w, h)); ImageDraw.Draw(m).ellipse(circle(.285), fill=255); a.paste(cap, (0, 0), m); b.paste(215, (0, 0, w, h), m); e = eight((int(.25 * k), int(.40 * k))); a.paste((26, 18, 14), (int(c_ - e.width / 2), int(c_ - e.height / 2)), e)
    lay('wheel', a, b); K.save(im, sh, path)
SEG = {'0': 'abcdef', '1': 'bc', '2': 'abged', '3': 'abgcd', '4': 'fgbc', '5': 'afgcd', '6': 'afgedc', '7': 'abc', '8': 'abcdefg', '9': 'abcdfg', ' ': ''}
def digits(d, text, x, y, w, h):
    s = w / len(text); a, t = s * .72, max(3, int(h * .16)); L = dict(a=((0, 0), (1, 0)), b=((1, 0), (1, .5)), c=((1, .5), (1, 1)), d=((0, 1), (1, 1)), e=((0, .5), (0, 1)), f=((0, 0), (0, .5)), g=((0, .5), (1, .5)))
    for i, c in enumerate(text): [d.line([(x + i * s + p * a, y + q * h) for p, q in L[k]], fill=(28, 22, 20), width=t) for k in SEG[c]]
if __name__ == '__main__':
    from round import body as round_off; K.T = T; to = sys.argv[1] if len(sys.argv) > 1 else os.path.join(K.HERE, 'data', 'cars', 'crazy8'); os.makedirs(to, exist_ok=True)
    for name, make in (('body', build), ('wheel', wheel), ('shot', bolt)): K.faces.clear(); make(); name == 'body' and (round_off('crazy8', K.faces, .0035), [K.both(lambda w=w: fender(w)) for w in 'fr']); K.write(os.path.join(to, name + '.obj'), 'crazy8.py')
    paint(os.path.join(to, 'paint.dds'))
