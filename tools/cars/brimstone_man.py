# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Brimstone's special weapon: a man with sticks of dynamite taped round his body, who hangs on the stake before the bumper, flies, clings to a vehicle and pulls the trigger. brimstone.py calls it: shot.obj is the man as he hangs there, shot.poses all his poses
(16 bits a number, thousandths; how many points, how many poses, then the points of each in the order in which car_model.py's read_obj has those of shot.obj; our_weapons.cpp moves him from one to the other).
He is sculpted from round forms that melt into each other (distances: below 0 is inside), as one would in clay: skull, brow, eyes, lips, ears, fingers, folds of the cloth. From that come a mesh with few triangles, its picture on the paint (colour, hair, stubble, dirt, blood, and the shade in every
fold, which the mesh is too coarse for) and the way each point faces. He looks to +y, up is +z, his right hand lies at +x; 0 0 0 is where the stake meets his belly, or where he lies on a hood.
Needs numpy, scipy, scikit-image, fast-simplification and xatlas (pip), on the PC where the vehicle is made only."""
import math, os, struct, sys
import numpy as np
from trapper import add, sub, mul, dot, cross, unit
import trapper as K
# where the bones begin when he stands with his arms out, and what they hang from
BONES = dict(hips=(None, (0, 0, -.30)), chest=('hips', (0, .0, .10)), neck=('chest', (0, -.03, 1.00)), **{n + s: (p if p in ('hips', 'chest') else p + s, (k * x, y, z)) for s, k in (('R', 1), ('L', -1)) for n, p, x, y, z in (
    ('arm', 'chest', .44, -.04, .80), ('fore', 'arm', 1.10, -.04, .80), ('hand', 'fore', 1.70, -.04, .80), ('leg', 'hips', .22, 0, -.36), ('shin', 'leg', .24, .02, -1.36), ('foot', 'shin', .24, -.02, -2.28))})
REST = dict(hips=(0, 0, 1), chest=(0, 0, 1), neck=(0, 0, 1), foot=(0, 1, 0), leg=(0, 0, -1), shin=(0, 0, -1))
# ---- the poses: which way each bone points, said in the man's own directions (x to his right, y before him, z up), and where the belly is
def turn_to(a, b):
    """the shortest turn that takes a to b, as three rows"""
    a, b = unit(a), unit(b); v, c = cross(a, b), dot(a, b)
    if c < -.9999: return [(-1, 0, 0), (0, 1, 0), (0, 0, -1)]
    k = 1 / (1 + c); return [(v[0] * v[0] * k + c, v[0] * v[1] * k - v[2], v[0] * v[2] * k + v[1]), (v[1] * v[0] * k + v[2], v[1] * v[1] * k + c, v[1] * v[2] * k - v[0]), (v[2] * v[0] * k - v[1], v[2] * v[1] * k + v[0], v[2] * v[2] * k + c)]
def times(A, B): return [tuple(sum(A[i][k] * B[k][j] for k in range(3)) for j in range(3)) for i in range(3)]
def of(A, p): return tuple(dot(r, p) for r in A)
def spin(M, axis, deg):
    c, s = math.cos(math.radians(deg)), math.sin(math.radians(deg)); R = {'x': [(1, 0, 0), (0, c, -s), (0, s, c)], 'y': [(c, 0, s), (0, 1, 0), (-s, 0, c)], 'z': [(c, -s, 0), (s, c, 0), (0, 0, 1)]}[axis]; return times(R, M)
ONE = [(1, 0, 0), (0, 1, 0), (0, 0, 1)]
def posed(pose):
    """bone -> (turn, where it begins) of a pose { 'root': (tilt ahead, lean to the right, turn) in degrees, 'at': place, bone: way or (tilt, lean, turn) for chest and neck }. The ways of the arms count from the chest, those of the legs from the hips"""
    out = {}
    for n, (up, at) in BONES.items():
        kind = n.rstrip('RL') if n not in ('hips',) else n
        if up is None: t, l, z = pose.get('root', (0, 0, 0)); M = spin(spin(spin(ONE, 'z', -z), 'y', l), 'x', -t); out[n] = (M, add(pose.get('at', (0, 0, 0)), of(M, at))); continue
        base, o = out[up]; o = add(o, of(base, sub(at, BONES[up][1]))); way = pose.get(n)
        if n in ('chest', 'neck'): t, l, z = way or (0, 0, 0); M = times(base, spin(spin(spin(ONE, 'z', -z), 'y', l), 'x', -t))
        else:
            side = 1 if n.endswith('R') else -1; rest = REST.get(kind, (side, 0, 0)); trunk = out['chest' if kind in ('arm', 'fore', 'hand') else 'hips'][0]
            if way is None: M = base if kind in ('hand', 'foot') else times(trunk, ONE)
            else: M = times(trunk, turn_to(rest, way)) if kind != 'foot' else times(base, turn_to(rest, way))
        out[n] = (M, o)
    return out
POSES = [      # 0 to 5: he hangs on the stake and throws himself about, once round in five seconds; 6: doubled up, as he comes up; 7, 8: he flies; 9: lands; 10: on his knees, the trigger up; 11: he presses it
    dict(root=(-14, 0, 0), chest=(-12, 0, 0), neck=(-14, 0, 10), armR=(.75, .25, .75), foreR=(.25, .35, 1), armL=(-.9, .2, .1), foreL=(-.45, .5, .8), legR=(.12, .25, -1), shinR=(.05, -.45, -1), legL=(-.16, .10, -1), shinL=(-.1, -.7, -1), footR=(0, .7, -.7), footL=(0, .7, -.7)),
    dict(root=(4, 4, 0), chest=(34, 6, 8), neck=(28, 0, -8), armR=(.7, .55, -.5), foreR=(.2, .8, -.7), armL=(-.6, .5, -.7), foreL=(-.1, .7, -.9), legR=(.14, .45, -1), shinR=(.05, -.5, -1), legL=(-.14, .30, -1), shinL=(-.1, -.3, -1), footR=(0, .8, -.6), footL=(0, .8, -.6)),
    dict(root=(8, 0, 0), chest=(48, -4, -6), neck=(34, 0, 0), armR=(.55, .45, -.8), foreR=(.1, .35, -1), armL=(-.55, .4, -.8), foreL=(-.15, .5, -1), legR=(.12, .35, -1), shinR=(.05, -.7, -1), legL=(-.14, .5, -1), shinL=(-.05, -.8, -1), footR=(0, .7, -.7), footL=(0, .7, -.7)),
    dict(root=(-6, -4, 0), chest=(4, -8, -14), neck=(-4, 0, -26), armR=(.8, .5, .2), foreR=(-.1, .7, .7), armL=(-.85, -.1, -.3), foreL=(-.7, .5, -.4), legR=(.18, .15, -1), shinR=(.1, -.3, -1), legL=(-.16, .5, -1), shinL=(-.1, -.5, -1), footR=(0, .7, -.7), footL=(0, .9, -.4)),
    dict(root=(-16, 5, 0), chest=(-20, 6, 8), neck=(-22, 0, 14), armR=(.8, -.1, .55), foreR=(.45, .1, 1), armL=(-.75, .1, .7), foreL=(-.35, .2, 1), legR=(.2, .05, -1), shinR=(.05, -.8, -1), legL=(-.14, .35, -1), shinL=(-.1, -.35, -1), footR=(0, .6, -.8), footL=(0, .8, -.5)),
    dict(root=(-10, -5, 0), chest=(-2, -10, -16), neck=(-6, -6, -20), armR=(.85, .3, -.2), foreR=(.5, .75, .5), armL=(-.75, .25, .75), foreL=(-.3, .45, .95), legR=(.12, .5, -1), shinR=(.05, -.45, -1), legL=(-.18, .05, -1), shinL=(-.1, -.6, -1), footR=(0, .8, -.5), footL=(0, .6, -.8)),
    dict(root=(35, 0, 0), chest=(62, 0, 0), neck=(45, 0, 0), armR=(.6, .5, -.6), foreR=(0, .6, -.8), armL=(-.6, .5, -.6), foreL=(0, .6, -.8), legR=(.12, 1, -.5), shinR=(0, -.2, -1), legL=(-.12, 1, -.4), shinL=(0, -.3, -1), footR=(0, .9, -.4), footL=(0, .9, -.4)),
    dict(root=(80, 0, 0), chest=(-10, 0, 0), neck=(-48, 0, 0), armR=(.42, .30, 1), foreR=(.22, .25, 1), armL=(-.75, .05, .75), foreL=(-.55, .3, 1), legR=(.16, .12, -1), shinR=(.05, -.5, -1), legL=(-.2, -.1, -1), shinL=(-.1, -.1, -1), footR=(0, .3, -1), footL=(0, .3, -1)),
    dict(root=(76, 7, 0), chest=(-14, 4, 6), neck=(-44, 0, -8), armR=(.5, .15, 1), foreR=(.15, .4, 1), armL=(-1, -.05, .35), foreL=(-.8, .3, .7), legR=(.18, -.12, -1), shinR=(.08, -.1, -1), legL=(-.16, .2, -1), shinL=(-.1, -.6, -1), footR=(0, .3, -1), footL=(0, .3, -1)),
    dict(root=(66, 0, 0), chest=(6, 0, 0), neck=(-40, 0, 0), at=(0, 0, 1.12), armR=(.8, .55, .45), foreR=(.2, .75, .7), armL=(-.8, .55, .45), foreL=(-.3, .7, .75), legR=(.45, .9, -.8), shinR=(.1, -.7, -.9), legL=(-.45, .8, -.9), shinL=(-.1, -.8, -.9), footR=(0, .2, -1), footL=(0, .2, -1)),
    dict(root=(12, 0, 0), chest=(4, 0, -6), neck=(-6, 0, 0), at=(0, -.55, 1.30), armR=(.55, .15, 1), foreR=(.15, .2, 1), armL=(-.55, .75, -.4), foreL=(-.1, .85, -.6), legR=(.3, .9, -1), shinR=(.05, -1, -.12), legL=(-.3, .75, -1), shinL=(-.05, -1, -.1), footR=(0, -.1, -1), footL=(0, -.1, -1)),
    dict(root=(-4, 0, 0), chest=(-20, 0, 6), neck=(-26, 0, 0), at=(0, -.55, 1.40), armR=(.35, .1, 1), foreR=(.05, .05, 1), armL=(-1, .05, .5), foreL=(-.6, .2, 1), legR=(.32, .7, -1), shinR=(.05, -1, -.12), legL=(-.32, .6, -1), shinL=(-.05, -1, -.1), footR=(0, -.1, -1), footL=(0, -.1, -1))]
SIZE = 1.0
# ---- clay
A = lambda *v: np.array(v, float)
def ball(P, c, r): return np.linalg.norm(P - A(*c), axis=1) - r
def egg(P, c, r):
    q = P - A(*c); a = np.linalg.norm(q / A(*r), axis=1); b = np.linalg.norm(q / A(*r) ** 2, axis=1); return a * (a - 1) / np.maximum(b, 1e-6)
def limb(P, a, b, ra, rb):
    a, b = A(*a), A(*b); d = b - a; t = np.clip((P - a) @ d / (d @ d), 0, 1); return np.linalg.norm(P - a - t[:, None] * d, axis=1) - (ra + (rb - ra) * t)
def slab(P, c, h, r): q = np.abs(P - A(*c)) - A(*h) + r; return np.linalg.norm(np.maximum(q, 0), axis=1) + np.minimum(q.max(1), 0) - r
def melt(a, b, k): h = np.maximum(k - np.abs(a - b), 0) / k; return np.minimum(a, b) - h * h * k / 4
def cut(a, b, k): return -melt(-a, b, k)      # b taken out of a
def step(a, b, x): t = np.clip((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t)
from scipy.ndimage import map_coordinates
CLOUD = np.random.default_rng(922).random((48, 48, 48)).astype(np.float32) * 2 - 1
def grain(P, f, o=0.0):
    f = A(*f) if np.ndim(f) else A(f, f, f); return map_coordinates(CLOUD, (P * f + o + 100).T, order=1, mode='wrap')
def rough(P, f, n=4, o=0.0): return sum(grain(P, (A(*f) if np.ndim(f) else f) * 2 ** i, o + 7.3 * i) * .5 ** i for i in range(n)) / 1.6
def mirrored(P): Q = P.copy(); Q[:, 0] = np.abs(Q[:, 0]); return Q
# ---- the head, in heads: crown .48, chin -.47
SKULL, HEAD = A(0, .02, 1.47), .60
EYE = A(.115, .268, .022)
def hairline(q): return np.interp(q[:, 1], [-.45, -.2, -.05, .03, .09, .2, .3, .45], [-.24, -.17, -.06, .02, .20, .27, .315, .335]) + .05 * np.maximum(np.abs(q[:, 0]) - .13, 0) / .1 * (q[:, 1] > .12)
def hair(q): return step(-.018, .030, q[:, 2] - hairline(q) + .020 * grain(q, 16)) * step(.62, .30, np.abs(q[:, 1] - .0) * (q[:, 2] < -.1))
def lens(q): return np.sqrt(((q[:, 0] - EYE[0]) / .053) ** 2 + ((q[:, 2] - EYE[2] + .10 * (q[:, 0] - EYE[0])) / .024) ** 2)      # below 1: between the lids
def lips(q): return np.sqrt((q[:, 0] / .078) ** 2 + ((q[:, 2] + .268) / .058) ** 2)
def head(P, fine=True):
    q = mirrored((P - SKULL) / HEAD); x, y, z = q.T
    d = melt(egg(q, (0, -.07, .15), (.262, .345, .325)), egg(q, (0, .10, -.09), (.208, .25, .345)), .12)
    d = melt(d, limb(q, (.170, .02, -.20), (.045, .265, -.405), .070, .062), .08); d = melt(d, ball(q, (0, .288, -.412), .062), .06); d = melt(d, egg(q, (.142, .225, -.045), (.068, .062, .045)), .07)
    d = melt(d, limb(q, (.03, .318, .080), (.155, .255, .088), .036, .030), .05); d = cut(d, egg(q, (.112, .345, .024), (.070, .055, .040)), .045)
    d = melt(d, limb(q, (0, .322, .055), (0, .408, -.095), .020, .032), .04); d = melt(d, ball(q, (0, .415, -.108), .036), .022); d = melt(d, ball(q, (.040, .372, -.120), .027), .022); d = cut(d, egg(q, (.021, .398, -.142), (.012, .020, .012)), .010)
    lid = np.maximum(ball(q, EYE, .070), -(lens(q) - 1) * .026); d = melt(d, lid, .016); d = np.minimum(d, ball(q, EYE, .058))
    r = lips(q); d = cut(d, egg(q, (0, .37, -.268), (.074, .11, .054)), .012); d = melt(d, np.sqrt(((r - 1) * .064) ** 2 + (y - .352 + 2.6 * x * x) ** 2) - .018, .020)
    d = np.minimum(d, np.maximum(np.abs(np.hypot(x, y - .20) - .118) - .010, np.abs(z + .232) - .018))      # upper teeth
    d = cut(d, limb(q, (.050, .372, -.110), (.098, .285, -.30), .008, .012), .030)
    e = q - A(.262, -.045, -.005); e = np.stack([e[:, 0] * .94 + e[:, 1] * .34, e[:, 1] * .94 - e[:, 0] * .34, e[:, 2] + .12 * e[:, 1]], 1); ear = cut(egg(e, (0, 0, 0), (.026, .058, .092)), egg(e, (.026, .008, .008), (.018, .034, .056)), .014); d = melt(d, ear, .018)
    d = melt(d, limb(q, (0, -.09, -.24), (0, -.13, -1.05), .172, .190), .08); d = melt(d, limb(q, (.155, -.06, -.24), (.045, .055, -.74), .030, .028), .05); d = melt(d, egg(q, (0, .085, -.56), (.032, .035, .045)), .04)
    h = hair(q); d = d - h * (.026 + (.012 * grain(q * A(1, 1, .45), 34) + .010 * grain(q * A(1, .6, .5), 15, 3) if fine else 0))
    if fine: d = d + .0016 * grain(q, 60) - .004 * step(.02, 0, np.abs(z - .175 - .012 * np.sin(x * 30))) * (x < .15) * (y > .2) - .004 * step(.02, 0, np.abs(z - .215)) * (x < .13) * (y > .2)      # the brow is drawn up in folds
    return d * HEAD
# ---- the clothes
def trunk(P):
    x, y, z = P.T; Z = [-.62, -.40, -.15, .12, .45, .68, .84, .94, 1.04]; rx, ry, cy = (np.interp(z, Z, v) for v in ([.355, .372, .355, .345, .425, .455, .40, .25, .150], [.25, .262, .245, .238, .285, .285, .24, .18, .145], [0, 0, 0, .005, .01, -.01, -.03, -.04, -.05])); q = np.hypot(x / rx, (y - cy) / ry); return np.maximum((q - 1) * np.minimum(rx, ry), np.maximum(z - 1.06, -.60 - z))
def opening(z): return np.interp(z, [-.6, -.2, .40, .62, .86, .97, 1.1], [.315, .305, .27, .175, .115, .105, .15])
def shirt(P): return (np.abs(P[:, 0]) < opening(P[:, 2]) - .012) & (P[:, 1] > 0) & (P[:, 2] < 1.02)
def jacket(P, fine=True):
    q = mirrored(P); x, y, z = q.T; t = trunk(P); s = P[:, 0] > 0
    arm = np.minimum(limb(q, (.34, -.04, .775), (1.10, -.05, .80), .175, .128), limb(q, (1.10, -.05, .80), (1.67, -.04, .80), .128, .098)); d = melt(t - .050, arm, .13)
    ang = np.arctan2(z - .80, y + .04); o = grain(P, (2.2, 1.5, 1.5), 5) * 1.8
    f = .024 * np.exp(-((x - 1.10) / .20) ** 2) * np.sin(44 * x + 2.2 * np.sin(ang) + 3 * o) * (.6 + .4 * np.cos(ang - 1.2)) + .017 * np.exp(-((x - 1.56) / .11) ** 2) * np.sin(62 * x + 1.4 * np.cos(ang) + 2 * o) + .018 * np.exp(-((x - .52) / .16) ** 2) * np.sin(26 * (x + .7 * z) + 3 * o) * step(.35, .6, z)
    f = f + .020 * step(.62, .25, x) * step(.75, .3, z) * np.sin(15 * z + 9 * x + 5 * o) + .014 * rough(P, 5, 3) * (1 if fine else .6); d = d - f
    d = d - .014 * step(.03, 0, np.abs(z + .505)) * (x < .6) - .012 * step(.03, 0, np.abs(x - 1.625)) - .006 * step(.012, 0, np.abs(x - .47 - .05 * (z - .8))) * (z > .55)      # hem, cuffs, the seam of the sleeve
    d = np.maximum(d, -.53 - z); w = opening(z); d = np.where(y > -.02, cut(d, np.maximum(x - w, -(y + .02)), .02), d)
    collar = np.maximum(np.abs(np.hypot(x / .205, (y + .045) / .20) - 1) * .20 - .020, np.abs(z - 1.02 - .10 * np.maximum(-y, 0) - .02) - .075); d = melt(d, np.where(y > .02, np.maximum(collar, .085 - x), collar), .035)
    d = np.where((y < .30) | (x > w), d, np.maximum(d, x - w)); under = np.maximum(t + .004 - .006 * np.sin(24 * z + 12 * x + 4 * o) * (fine or 1), np.maximum(z - 1.0, -.36 - z)); return np.minimum(d, under)
def jeans(P, fine=True):
    q = mirrored(P); x, y, z = q.T; o = grain(P, 2.0, 9) * 1.6
    d = melt(egg(q, (0, -.01, -.40), (.375, .262, .27)), limb(q, (.185, .0, -.48), (.232, .02, -1.36), .208, .150), .10); d = melt(d, np.minimum(limb(q, (.232, .02, -1.36), (.242, -.03, -2.16), .150, .142), egg(q, (.24, -.055, -1.68), (.150, .172, .30))), .05); d = melt(d, egg(q, (.17, -.13, -.55), (.20, .185, .23)), .08)
    a = np.arctan2(y, x - .23); knee = np.exp(-((z + 1.38) / .16) ** 2); d = d - .020 * knee * np.sin(36 * z + 2 * np.sin(a) + 3 * o) * (.45 - .55 * np.sin(a)) - .024 * step(-1.85, -2.15, z) * np.sin(40 * z + 2 * np.cos(a) + 3 * o) - .015 * step(-.95, -.62, z) * np.sin(20 * (z + .9 * x) + 3 * o)
    d = d - .011 * rough(P, 5, 3, 3) - .010 * step(.022, 0, np.abs(z + 2.205)) - .006 * step(.010, 0, np.abs(a) * .15) * (z < -.5); return np.maximum(d, np.maximum(-2.24 - z, z + .20))
def shoe(P, fine=True):
    q = P - A(.245, 0, 0); x, y, z = q.T; d = melt(egg(q, (.004, .20, -2.375), (.108, .235, .105)), egg(q, (0, -.09, -2.36), (.098, .13, .125)), .09); d = melt(d, limb(q, (0, -.05, -2.10), (0, -.06, -2.33), .108, .112), .07); d = np.maximum(d, -2.425 - z)
    w = np.interp(y, [-.24, -.1, .05, .25, .45], [.075, .088, .080, .102, .06]); sole = np.maximum(np.maximum(np.abs(x) - w - .016, np.abs(y - .11) - .345), np.abs(z + 2.435) - .030); d = np.minimum(d, sole)
    return d - .006 * np.sin(48 * y) * step(.06, .14, y) * step(.30, .2, y) * (z > -2.33) - .003 * rough(P, 8, 2)
KNUCKLES = (-.078, -.026, .026, .076)
def fingers(P, right):
    """a palm and five fingers, along +x, its inner side up; the right one round a stick, the left one spread"""
    d = melt(slab(P, (1.815, -.04, .785), (.105, .100, .036), .034), limb(P, (1.56, -.04, .80), (1.74, -.04, .79), .072, .066), .05); d = melt(d, egg(P, (1.785, .055, .795), (.075, .040, .036)), .04)
    for i, k in enumerate(KNUCKLES):
        y, l = -.04 + k, (.88, 1.0, .97, .80)[3 - i]
        if right: c = [(1.90, y, .785), (1.985, y * .9, .805), (1.985, y * .85, .895), (1.925, y * .85, .932)]
        else: c = [(1.905, y, .785), (1.905 + .095 * l, y * 1.25 - .005, .800 + .01 * i), (1.905 + .170 * l, y * 1.5 - .01, .825 + .012 * i), (1.905 + .225 * l, y * 1.7 - .01, .868 + .012 * i)]
        r = (.0275, .0255, .0235, .0195); f = np.minimum.reduce([limb(P, c[j], c[j + 1], r[j], r[j + 1]) for j in range(3)]); f = np.minimum(f, ball(P, c[1], .0278)); d = melt(d, f, .012)
    c = [(1.735, .070, .795), (1.80, .135, .845), (1.872, .125, .905)] if right else [(1.735, .070, .795), (1.80, .150, .815), (1.865, .195, .842)]
    d = melt(d, np.minimum(limb(P, c[0], c[1], .036, .030), limb(P, c[1], c[2], .030, .022)), .022); return d + .002 * grain(P, 38)
# ---- colours, on a point of the surface; a: how deep it lies in a fold (1 open, 0 shut), b: how far an edge stands out
def tone(v, *c): n = len(c) - 1; v = np.clip(v, 0, 1) * n; i = np.minimum(v.astype(int), n - 1); f = (v - i)[:, None]; c = np.array(c, float); return c[i] * (1 - f) + c[i + 1] * f
def over(C, c, m): m = np.clip(m, 0, 1)[:, None]; return C * (1 - m) + np.array(c, float) * m
def skin(P): return tone(.5 + .55 * rough(P, 9, 4, 2), (112, 78, 62), (143, 105, 86), (166, 128, 107))      # muted, as the title's own people are (chars/*_ai.psarc: 256 dots a person, hardly any colour, deep folds)
def blood(P, m, o=1.0): n = rough(P, 7, 4, o); return np.clip((m + n * .8 - .35) * 4, 0, 1)
def face_paint(P, N, a, b):
    Q = (P - SKULL) / HEAD; q = mirrored(Q); x, y, z = q.T; n = rough(P, 30, 3, 4); C = skin(P)
    C = over(C, (146, 84, 70), .40 * np.exp(-(np.hypot((x - .15) / .08, (z + .06) / .07)) ** 2) * (y > .1) + .5 * np.exp(-(np.linalg.norm(q - A(0, .42, -.10), axis=1) / .06) ** 2) + .4 * (x > .235) * (np.abs(z) < .12))
    beard = step(-.12, -.22, z - .16 * np.maximum(.25 - y, 0)) * step(-.66, -.46, z) * step(-.08, .02, y) + .8 * step(.03, 0, np.abs(z + .175)) * (x < .10) * (y > .3); beard = beard * step(.97, 1.18, lips(q)); C = over(C, (58, 46, 40), beard * (.40 + .12 * n + .34 * (grain(P, 230) > .12)))
    C = over(C, (74, 40, 36), .75 * np.exp(-(np.hypot((x - .105) / .075, (z - .0) / .045)) ** 4) * (y > .15) * (lens(q) > 1)); r = lips(q); C = over(C, (120, 66, 58), step(1.30, 1.16, r) * step(.80, .92, r) * (y > .28)); inside = (r < .93) & (y > .16) & (y < .365); C = np.where(inside[:, None], (46, 14, 14), C)
    teeth = inside & (np.abs(z + .232) < .020) & (np.abs(np.hypot(x, y - .20) - .128) < .016); C = np.where(teeth[:, None], tone(1 - .9 * np.exp(-((x / .024 - np.round(x / .024)) / .10) ** 2), (92, 70, 50), (176, 164, 138)), C)
    eye = (np.abs(ball(q, EYE, .058)) < .006) & (lens(q) < 1.03) & (y > .2); e = q - EYE; i = np.hypot(e[:, 0], e[:, 2] + .002); E = tone(1 - lens(q) * .55, (128, 86, 78), (196, 186, 174)); E = over(E, (140, 60, 52), .30 * (grain(P, 70) > .2) * (i > .03)); E = over(E, (74, 84, 84), step(.0275, .0245, i)); E = over(E, (24, 26, 28), step(.028, .026, i) * step(.021, .025, i)); E = over(E, (8, 8, 9), step(.0125, .0105, i)); E = over(E, (250, 250, 246), step(.0060, .0045, np.hypot(e[:, 0] - .009, e[:, 2] - .011))); C = np.where(eye[:, None], E, C)
    C = over(C, (28, 16, 12), .85 * step(1.22, 1.03, lens(q)) * (lens(q) > 1.0) * (y > .2) * (z > .02))      # lashes
    brow = np.exp(-((z - .098 - .10 * x + .9 * np.maximum(x - .13, 0)) / .017) ** 2) * step(.022, .045, x) * step(.195, .165, x) * (y > .15); C = over(C, (40, 27, 19), brow * (.75 + .5 * grain(P * A(1, 1, .4), 90)))
    h = hair(q); s = grain(P * A(1, 1, .16), 95, 2) * .6 + grain(P * A(1, .8, .2), 42, 5) * .5; C = over(C, (40, 28, 20), h * .75 * step(.05, .4, h)); C = np.where((h > .45)[:, None], tone(.42 + .62 * s, (16, 11, 8), (44, 30, 20), (86, 62, 42)), C)
    wound = np.exp(-(np.linalg.norm((Q - A(.10, .27, .235)) / A(.06, .08, .05), axis=1)) ** 2) * 1.3; run = sum(np.exp(-((Q[:, 0] - c - .010 * np.sin(z * 26 + c * 50)) / w) ** 2) * step(e_, e_ + .08, z) * step(.26, .22, z) for c, w, e_ in ((.148, .012, -.42), (.095, .009, .10), (.172, .008, -.20))) * (Q[:, 1] > 0); C = over(C, (92, 12, 10), .92 * np.clip(blood(P, wound, 3) + run * (.8 + .4 * n), 0, 1))
    return over(C, (60, 48, 38), .30 * np.clip(rough(P, 6, 3, 8) + .25, 0, 1) + .35 * step(-.55, -.80, z)), np.where(eye, 90, np.where(h > .5, 22, 24))
def hand_paint(P, N, a, b):
    C = skin(P); C = over(C, (140, 82, 68), .45 * (P[:, 0] > 1.88) * step(.1, .5, b)); C = over(C, (84, 50, 40), .5 * step(.7, .3, a)); C = over(C, (64, 48, 36), .55 * np.clip(rough(P, 12, 3, 1) + .1, 0, 1)); return over(C, (88, 12, 10), blood(P, .28 * np.ones(len(P)), 6) * .85), 24
def jacket_paint(P, N, a, b):
    q = mirrored(P); x, y, z = q.T; w = rough(P, 5, 4, 1); C = tone(.45 + .5 * w, (34, 28, 23), (58, 48, 39), (84, 71, 58)); C = over(C, (134, 115, 94), .70 * step(.25, .9, b) * (.7 + .6 * grain(P, 40))); C = over(C, (14, 11, 9), .80 * step(.85, .35, a)); seam = step(.012, .004, np.abs(x - .47 - .05 * (z - .8))) * (z > .5) + step(.010, .003, np.abs(x)) * (y < 0) * (z < 1) + step(.010, .003, np.abs(z - .76)) * (x < .47) * (y < 0); C = over(C, (16, 11, 8), .85 * seam); C = over(C, (112, 88, 62), .6 * step(.026, .020, np.abs(x)) * step(.012, .016, np.abs(x)) * (np.sin(P[:, 2] * 260) > 0) * (y < 0) * (z < 1))
    w_ = opening(z); zip_ = (np.abs(x - w_ - .012) < .007) & (y > .05) & (z < .98) & (x < .5); C = np.where(zip_[:, None], tone(.5 + .5 * np.sin(z * 300), (36, 34, 31), (92, 88, 80)), C); m = shirt(P)
    S = tone(.55 + .5 * rough(P, 6, 4, 6), (84, 78, 68), (124, 117, 104), (146, 139, 125)); S = over(S, (72, 60, 48), .5 * step(.85, .4, a) + .35 * np.clip(rough(P, 4, 3, 11), 0, 1)); S = over(S, (96, 74, 40), .35 * np.exp(-((z - .62) / .16) ** 2) * (x < .16)); C = np.where(m[:, None], S, C)
    r = np.hypot(P[:, 0], (P[:, 2] + .02) * .8); soak = .95 * np.exp(-(r / .30) ** 2) + .55 * np.exp(-(P[:, 0] / .16) ** 2) * step(.05, -.10, z) * step(-.62, -.4, z); C = over(C, (70, 9, 8), .93 * blood(P, soak, 2)); C = over(C, (44, 7, 6), .8 * blood(P, soak - .32, 2)); return over(C, (96, 80, 60), .28 * np.clip(rough(P, 2.6, 4, 14), 0, 1)), np.where(m, 20, 22)
def jeans_paint(P, N, a, b):
    q = mirrored(P); x, y, z = q.T; C = tone(.5 + .5 * rough(P, 6, 4, 3), (34, 38, 46), (54, 60, 70), (78, 85, 95)); C = C * (1 + .10 * np.sin((P[:, 0] + P[:, 1]) * 330 + P[:, 2] * 330))[:, None]; fade = .55 * np.exp(-(((z + .92) / .34) ** 2 + ((x - .22) / .10) ** 2)) * (y > 0) + .6 * np.exp(-(((z + 1.36) / .13) ** 2)) * (y > .05); C = over(C, (112, 118, 122), fade * (.8 + .5 * grain(P, 26))); C = over(C, (122, 128, 132), .60 * step(.25, .9, b)); C = over(C, (13, 15, 19), .80 * step(.85, .35, a))
    ang = np.abs(np.arctan2(y, x - .23)); C = over(C, (20, 25, 34), .8 * step(.05, .02, ang) * (z < -.35)); C = over(C, (120, 96, 62), .38 * (np.abs(ang - .10) < .016) * (np.sin(z * 240) > -.2) * (z < -.35)); C = over(C, (70, 54, 38), .75 * step(-1.65, -2.2, z) * np.clip(.5 + rough(P, 5, 4, 5), 0, 1) + .4 * np.exp(-((z + 1.36) / .12) ** 2) * (y > .05) * np.clip(.4 + rough(P, 9, 3, 9), 0, 1)); C = np.where((z > -.27)[:, None], tone(.5 + .4 * rough(P, 14, 2), (24, 17, 12), (58, 42, 28)), C)
    return over(C, (74, 10, 8), .9 * blood(P, .9 * np.exp(-((z + .35) / .22) ** 2) * np.exp(-(x / .22) ** 2) + .35 * np.exp(-((x - .15) / .06) ** 2) * step(-1.3, -.5, z) * (y > 0), 7)), 22
def shoe_paint(P, N, a, b):
    x, y, z = (P - A(.245, 0, 0)).T; C = tone(.45 + .5 * rough(P, 9, 4), (26, 20, 16), (50, 38, 28), (78, 60, 44)); C = over(C, (112, 92, 70), .6 * step(.2, .9, b)); C = over(C, (12, 9, 7), .7 * step(.8, .3, a)); C = np.where((z < -2.402)[:, None], tone(.5 + .4 * rough(P, 20, 2), (16, 15, 14), (44, 41, 38)), C); lace = (np.abs(x) < .040) & (y > .03) & (y < .27) & (z > -2.35) & (np.sin(y * 105 + np.sign(np.sin(x * 60)) * 1.2) > .55); C = np.where(lace[:, None], (138, 126, 104), C); return over(C, (92, 76, 56), .55 * step(-2.30, -2.44, z) * np.clip(.5 + rough(P, 9, 3, 2), 0, 1)), 24
# ---- from clay to triangles
def dig(f, lo, hi, d):
    """the skin of a form: points and triangles"""
    from skimage.measure import marching_cubes
    n = [int((b - a) / d) + 2 for a, b in zip(lo, hi)]; g = np.stack(np.meshgrid(*(lo[k] + d * np.arange(n[k]) for k in range(3)), indexing='ij'), -1).reshape(-1, 3); v = np.concatenate([f(g[i:i + 400000]) for i in range(0, len(g), 400000)]).reshape(n)
    P, F, *_ = marching_cubes(np.pad(v, 1, constant_values=1.0), 0); return (P - 1) * d + A(*lo), F.astype(np.int64)
def slope(f, P, e=.004): g = np.stack([f(P + e * np.eye(3)[k]) - f(P - e * np.eye(3)[k]) for k in range(3)], 1); return g / np.maximum(np.linalg.norm(g, axis=1), 1e-9)[:, None]
def onto(f, P, n=3):
    for _ in range(n): P = P - np.clip(f(P), -.02, .02)[:, None] * slope(f, P)
    return P
def thin(f, P, F, most):
    import fast_simplification as fs
    P, F = fs.simplify(P.astype(np.float32), F, target_count=most, agg=4); P = P.astype(float); P = P - np.clip(f(P), -.012, .012)[:, None] * slope(f, P); keep = np.linalg.norm(np.cross(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]]), axis=1) > 1e-9; F = F[keep]
    n = np.cross(P[F].astype(float)[:, 1] - P[F][:, 0], P[F][:, 2] - P[F][:, 0]); out = (n * slope(f, P[F].mean(1))).sum(1); return P, F if (out > 0).mean() > .5 else F[:, ::-1]
class Part:
    def __init__(s, name, f, colour, lo, hi, d, most, tile): s.name, s.f, s.colour, s.lo, s.hi, s.d, s.most, s.tile = name, f, colour, lo, hi, d, most, tile
    def make(s):
        import xatlas
        P, F = dig(s.f, s.lo, s.hi, s.d)
        P, F = thin(s.f, P, F, s.most); N = slope(s.f, P, .010); T = K.T[s.tile]; atlas = xatlas.Atlas(); atlas.add_mesh(P.astype(np.float32), F.astype(np.uint32), N.astype(np.float32)); c = xatlas.ChartOptions(); c.max_iterations = 4; o = xatlas.PackOptions(); o.resolution = 2 * T[2]; o.padding = 3; o.bilinear = True; o.create_image = False; atlas.generate(c, o); m, F, uv = atlas[0]
        w = max(atlas.width, atlas.height); s.uv = uv * [atlas.width / w, atlas.height / w]; s.P, s.F, s.N = P[m], F.astype(np.int64), N[m]; print('  %-8s %5d triangles %5d points, %d of its picture used, %d x %d' % (s.name, len(s.F), len(s.P), 100 * atlas.utilization, atlas.width, atlas.height)); return s
    def bake(s, size):
        """its picture: every dot is looked up on the clay"""
        at = np.full((size, size), -1, int); W = np.zeros((size, size, 3)); q = s.uv * size - .5
        for t, (a, b, c) in enumerate(q[s.F]):
            x0, y0 = np.maximum(np.floor(np.minimum(np.minimum(a, b), c)).astype(int) - 1, 0); x1, y1 = np.minimum(np.ceil(np.maximum(np.maximum(a, b), c)).astype(int) + 2, size); d = (b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1])
            if abs(d) < 1e-9 or x1 <= x0 or y1 <= y0: continue
            X, Y = np.meshgrid(np.arange(x0, x1), np.arange(y0, y1)); u = ((X - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (Y - a[1])) / d; v = ((b[0] - a[0]) * (Y - a[1]) - (X - a[0]) * (b[1] - a[1])) / d; e = 1.2 / max(math.sqrt(abs(d)), 1); i = (u > -e) & (v > -e) & (u + v < 1 + e); old = at[y0:y1, x0:x1]; inside = (u >= 0) & (v >= 0) & (u + v <= 1); i &= (old < 0) | inside; old[i] = t; W[y0:y1, x0:x1][i] = np.stack([1 - u - v, u, v], -1)[i]
        y, x = np.nonzero(at >= 0); t, w = s.F[at[y, x]], W[y, x][:, :, None]; P = (s.P[t] * w).sum(1); L = (s.N[t] * w).sum(1); L /= np.maximum(np.linalg.norm(L, axis=1), 1e-9)[:, None]; P = onto(s.f, P); N = slope(s.f, P, .004)
        a = 1 - np.clip(sum(np.maximum(h - s.f(P + N * h), 0) / h * k for h, k in ((.015, .30), (.04, .32), (.09, .30), (.20, .22))), 0, 1); e = .012; b = sum(s.f(P + e * v) for v in np.concatenate([np.eye(3), -np.eye(3)])) / e * .55      # shut in; standing out
        C, shine = s.colour(P, N, np.clip(a, 0, 1), b); up = (N - L) @ A(.10, .25, .55); C = C * ((.42 + .58 * a) * np.clip(1 + .85 * up, .5, 1.5))[:, None] * LIGHT
        from scipy.ndimage import distance_transform_edt
        im = np.zeros((size, size, 4)); im[y, x, :3] = C; im[y, x, 3] = shine; near = distance_transform_edt(at < 0, return_distances=False, return_indices=True); return np.clip(im[near[0], near[1]], 0, 255).astype(np.uint8)
LIGHT = .80      # the title's light is strong
PARTS = lambda: [Part('head', head, face_paint, (-.24, -.26, .86), (.24, .32, 1.80), .0075, 1150, 'man_head'), Part('jacket', jacket, jacket_paint, (-1.74, -.36, -.56), (1.74, .36, 1.18), .014, 1500, 'man_coat'), Part('jeans', jeans, jeans_paint, (-.44, -.34, -2.28), (.44, .34, -.16), .013, 760, 'man_legs'),
    Part('hand R', lambda P: fingers(P, True), hand_paint, (1.58, -.18, .70), (2.04, .20, .98), .006, 330, 'man_hand'), Part('hand L', lambda P: fingers(P, False), hand_paint, (1.58, -.24, .70), (2.18, .24, .96), .006, 330, 'man_hand2'), Part('shoe', shoe, shoe_paint, (.10, -.28, -2.48), (.40, .50, -2.10), .009, 170, 'man_shoe')]
def bones_of(name, P):
    """how much each point goes with which bone"""
    x, y, z = P.T; X = np.abs(x); W = {}
    def give(b, w): W[b] = W.get(b, 0) + w
    if name == 'head': n = step(.98, 1.20, z); give('neck', n); give('chest', 1 - n)
    elif name.startswith('hand'): give('handR' if name[-1] == 'R' else 'handL', np.ones(len(P)))
    elif name.startswith('shoe'): give('foot' + name[-1], np.ones(len(P)))
    elif name == 'jacket':
        arm = step(.34, .60, X) * step(.44, .62, z); fore = step(.98, 1.22, X); low = step(.42, -.30, z) * (1 - arm); give('chest', 1 - arm - low); give('hips', low)
        for s, k in (('R', x > 0), ('L', x <= 0)): give('arm' + s, k * arm * (1 - fore)); give('fore' + s, k * arm * fore)
    elif name == 'jeans':
        leg = step(-.28, -.66, z); shin = step(-1.22, -1.50, z); r = step(-.10, .10, x); give('hips', 1 - leg)
        for s, k in (('R', r), ('L', 1 - r)): give('leg' + s, k * leg * (1 - shin)); give('shin' + s, k * leg * shin)
    return W
def sticks():
    """what is better built than sculpted: the dynamite about his belly with its tape, the stick in his hand, cords. [(points, triangles, way out, place on the paint, bones)]"""
    out = []; T = K.T['man_tnt']; uv = lambda a, b: (T[0] + 2 + a * (T[2] - 4), T[1] + 2 + b * (T[3] - 4))
    def tube(path, r, n, u, bones, caps=(True, True), v=(0, 1)):
        P, F, N, U = [], [], [], []; path = [A(*p) for p in path]; m = len(path)
        for i, p in enumerate(path):
            d = path[min(i + 1, m - 1)] - path[max(i - 1, 0)]; d /= np.linalg.norm(d); e = np.cross(d, (0, 0, 1) if abs(d[2]) < .9 else (0, 1, 0)); e /= np.linalg.norm(e); g = np.cross(d, e)
            for k in range(n + 1): t = 2 * math.pi * k / n; o = e * math.cos(t) + g * math.sin(t); P.append(p + r * o); N.append(o); U.append(uv(u[0] + (u[1] - u[0]) * k / n, v[0] + (v[1] - v[0]) * i / (m - 1)))
        for i in range(m - 1):
            for k in range(n): a = i * (n + 1) + k; F += [(a, a + 1, a + n + 2), (a, a + n + 2, a + n + 1)]
        for end, i in ((caps[0], 0), (caps[1], m - 1)):
            if not end: continue
            d = (path[-1] - path[0]) * (1 if i else -1); d /= np.linalg.norm(d); b = len(P); P.append(path[i]); N.append(d); U.append(uv(.88, .12))
            for k in range(n): t = 2 * math.pi * k / n; P.append(P[i * (n + 1) + k]); N.append(d); U.append(uv(.88 + .11 * math.cos(t), .12 + .11 * math.sin(t)))
            F += [(b, b + 1 + k, b + 1 + (k + 1) % n) for k in range(n)]
        P, N, F = np.array(P), np.array(N), np.array(F); c = np.cross(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]]); f = (c * N[F].sum(1)).sum(1) < 0; F[f] = F[f][:, ::-1]; out.append((P, F, N, np.array(U), bones(P)))
    belly = lambda P: {'hips': step(.42, -.30, P[:, 2]), 'chest': 1 - step(.42, -.30, P[:, 2])}; hand = lambda P: {'handR': np.ones(len(P))}; R = .062
    for i in range(6): t = math.radians(90 + 17.5 * (i - 2.5)); c = (.385 * math.cos(t), .318 * math.sin(t)); tube([(*c, .06), (*c, .56)], R, 8, (.02, .30), belly)
    for z in (.17, .43):      # tape: once round them, under the jacket at both ends
        P, F, N, U = [], [], [], []
        for j in range(15):
            t = math.radians(22 + 136 * j / 14); r = 1 + .012 * math.cos(j * math.pi); o = A(math.cos(t) * .318, math.sin(t) * .385, 0); o /= np.linalg.norm(o)
            for k, h in enumerate((-.045, .045)): P.append((.462 * r * math.cos(t), .392 * r * math.sin(t), z + h + .006 * math.sin(3.1 * j + z * 9))); N.append(o); U.append(uv(.36 + .22 * k, .02 + .96 * j / 14))
        for j in range(14): a = 2 * j; F += [(a, a + 2, a + 1), (a + 1, a + 2, a + 3)]
        P, N, F = np.array(P), np.array(N), np.array(F); c = np.cross(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]]); f = (c * N[F].sum(1)).sum(1) < 0; F[f] = F[f][:, ::-1]; out.append((P, F, N, np.array(U), belly(P)))
    for a, b in ((-.09, (.62, .68)), (.10, (.70, .76))): tube([(a, .335, .55), (a * 1.25, .355, .62), (a * 1.1 + .02, .335, .69), (a * .7 + .05, .312, .76), (.105 + a * .2, .290, .83), (.150, .235, .90)], .0075, 3, b, belly, (False, False))
    tube([(1.900, -.24, .862), (1.900, .20, .862)], .050, 8, (.02, .30), hand); tube([(1.900, .20, .862), (1.905, .27, .875), (1.93, .33, .92), (1.915, .37, .985)], .009, 3, (.80, .86), hand, (False, True)); return out
def tnt_paint(size):
    """the sticks' picture: red wax paper with print, tape, wires, cord, an end of a stick"""
    y, x = np.mgrid[0:size, 0:size] / size; P = np.stack([x * 1.3, y * 1.3, 0 * x], -1).reshape(-1, 3); n = rough(P, 14, 4).reshape(size, size); a = x < .33; C = tone((.45 + .5 * n).ravel(), (70, 10, 8), (132, 24, 18), (168, 42, 30)).reshape(size, size, 3); u = (x - .02) / .28; I = np.full((size, size), 58.)
    def lay(m, c, k=1.0): nonlocal C; m = np.clip(m * k, 0, 1)[..., None]; C = C * (1 - m) + np.array(c, float) * m
    lay(a * np.exp(-((u % .5 - .25) / .05) ** 2) * (np.abs(y - .5) < .30) * (np.sin(y * 150) > .1), (212, 190, 150), .8); lay(a * (np.abs(y - .03) < .018) + a * (np.abs(y - .97) < .018), (40, 8, 6), .8); lay(a * (n > .35), (190, 128, 100), .5)
    t = (x >= .33) & (x < .60); lay(t, (118, 118, 112)); lay(t * (n + .3 * np.sin(y * 90)), (70, 68, 64), .8); lay(t * ((x < .372) | (x > .558)), (52, 50, 47), .7); lay(t * (np.sin(x * 420) > .4), (146, 146, 140), .35)
    for lo, hi, c in ((.60, .69, (24, 86, 44)), (.69, .785, (170, 136, 26)), (.785, .87, (150, 140, 112))): m = (x >= lo) & (x < hi); lay(m, c); lay(m * (np.sin((y + x) * 260) > .2) * (lo > .78), (74, 66, 48), .8); lay(m * np.clip(n, 0, 1), (30, 26, 20), .7)
    m = x >= .87; lay(m, (168, 138, 94)); r = np.hypot(x - .88 - 0 * y, y - .12); r = np.hypot((x - .88), (y - .12)); lay(m * (r < .030), (30, 22, 16)); lay(m * np.clip(n + .2, 0, 1), (96, 70, 44), .7); lay(m * (r > .095), (96, 16, 12), .9); C *= LIGHT * 1.05; return np.dstack([np.clip(C, 0, 255), I]).astype(np.uint8)
POSED = None
def write(folder):
    """shot.obj, shot.poses; the pictures stay in POSED for man_paint"""
    global POSED; M = []; pictures = {}
    for p in PARTS():
        p.make(); T = K.T[p.tile]; pictures[p.tile] = p; uv = np.array([T[0], T[1]]) + 1 + p.uv * (T[2] - 2); far = p.name == 'hand L'; Q, N = (p.P * A(-1, 1, 1), p.N * A(-1, 1, 1)) if far else (p.P, p.N); M.append((p.name, Q, p.F[:, ::-1] if far else p.F, N, uv, bones_of(p.name + ' R' if p.name == 'shoe' else p.name, Q)))
        if p.name == 'shoe': Q, N = p.P * A(-1, 1, 1), p.N * A(-1, 1, 1); M.append(('shoe L', Q, p.F[:, ::-1], N, uv, bones_of('shoe L', Q)))
    M += [('tnt', *m) for m in sticks()]; P, F, N, U, at = [], [], [], [], 0; W = {b: [] for b in BONES}
    for _, p, f, n, u, w in M:
        P.append(p); F.append(f + at); N.append(n); U.append(u); at += len(p); [W[b].append(np.broadcast_to(np.asarray(w.get(b, 0.0), float), (len(p),))) for b in BONES]
    P, F, N, U = map(np.concatenate, (P, F, N, U)); W = {b: np.concatenate(v) for b, v in W.items()}; s = sum(W.values()); W = {b: v / s for b, v in W.items()}; every, face = [], None
    for q in POSES:
        B = posed(q); X, Y = np.zeros_like(P), np.zeros_like(N)
        for b, w in W.items(): m, o = B[b]; m = np.array(m); X += w[:, None] * ((P - A(*BONES[b][1])) @ m.T + A(*o)); Y += w[:, None] * (N @ m.T)
        every.append(X * SIZE); face = Y / np.maximum(np.linalg.norm(Y, axis=1), 1e-9)[:, None] if face is None else face
    with open(os.path.join(folder, 'shot.obj'), 'w', newline='\n') as f:
        f.write('# made by tools/cars/brimstone_man.py\n'); [f.write('v %.4f %.4f %.4f 1 1 1\n' % tuple(p)) for p in every[0]]; [f.write('vt %.5f %.5f\n' % (u / 1024, 1 - v / 1024)) for u, v in U]; [f.write('vn %.3f %.3f %.3f\n' % tuple(n)) for n in face]; [f.write('f ' + ' '.join('%d/%d/%d' % (i, i, i) for i in t + 1) + '\n') for t in F]
    sys.path.insert(0, os.path.join(K.HERE, 'tools', 'dev')); from car_model import read_obj; I, V = read_obj(os.path.join(folder, 'shot.obj')); first = {}; corner = F.ravel()
    for n, j in enumerate(I): first.setdefault(j, corner[n])
    order = [first[j] for j in range(len(V))]
    with open(os.path.join(folder, 'shot.poses'), 'wb') as f: f.write(struct.pack('<2H', len(V), len(every))); [f.write(np.round(1000 * p[order]).astype('<i2').tobytes()) for p in every]
    print('the man:', len(F), 'triangles,', len(V), 'points,', len(every), 'poses'); POSED = pictures
def paint(im, sh, Z):
    """his pictures onto the vehicle's paint (Z: dots to a unit of K.T)"""
    from PIL import Image
    for name, p in (*POSED.items(), ('man_tnt', None)):
        x, y, w, h = K.T[name]; size = w * Z; a = p.bake(size) if p else tnt_paint(size); im.paste(Image.fromarray(a[..., :3]), (x * Z, y * Z)); sh.paste(Image.fromarray(a[..., 3]), (x * Z, y * Z))
