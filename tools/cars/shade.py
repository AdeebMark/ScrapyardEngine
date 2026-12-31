# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""shade.py NAME [TRIANGLES]: data/cars/NAME/shadow.obj, a plain hull of body.obj that throws the vehicle's shadow (car_model.py: dress). Needs numpy and fast-simplification (pip).
The title sorts what throws shadows on processors with a room all vehicles share; its own vehicles have some 500 triangles there. The hull lies a little inside the body, or the body would stand in its own shadow."""
import os, sys
import numpy as np, fast_simplification as fs
HERE = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))); sys.path.insert(0, os.path.join(HERE, 'tools', 'dev'))
from car_model import read_obj
def make(folder, most=900, inside=.035):
    I, V = read_obj(os.path.join(folder, 'body.obj')); P = np.array([p for p, *_ in V]); key = np.round(P / .01).astype(int); _, first, to = np.unique(key, axis=0, return_index=True, return_inverse=True); P = P[first]; F = to.ravel()[np.array(I)].reshape(-1, 3)
    F = F[(F[:, 0] != F[:, 1]) & (F[:, 1] != F[:, 2]) & (F[:, 0] != F[:, 2])]; P2, F2 = P, F
    for a in (3, 5, 7, 9): P2, F2 = fs.simplify(P2, F2, target_count=most, agg=a) if len(F2) > most else (P2, F2)
    if len(F2) > most * 1.05:      # what is left hangs together in many small pieces: those smaller than a hand's breadth of a truck go
        up = np.arange(len(P))
        for a, b, c in F:
            for d in (b, c):
                x, y = a, d
                while up[x] != x: up[x] = up[up[x]]; x = up[x]
                while up[y] != y: up[y] = up[up[y]]; y = up[y]
                up[x] = y
        for i in range(len(up)):
            while up[i] != up[up[i]]: up[i] = up[up[i]]
        size = {r: np.ptp(P[up == r], axis=0).max() for r in np.unique(up[F[:, 0]])}; low = .5
        while len(F2) > most * 1.05 and low < 6: G = F[[size[r] > low for r in up[F[:, 0]]]]; P2, F2 = fs.simplify(P, G, target_count=most, agg=9); low *= 1.3
    n = np.cross(P2[F2[:, 1]] - P2[F2[:, 0]], P2[F2[:, 2]] - P2[F2[:, 0]]); N = np.zeros_like(P2)
    for k in range(3): np.add.at(N, F2[:, k], n)
    N /= np.maximum(np.linalg.norm(N, axis=1), 1e-9)[:, None]; P2 = P2 - N * inside
    with open(os.path.join(folder, 'shadow.obj'), 'w', newline='\n') as f:
        f.write('# made by tools/cars/shade.py from body.obj\n'); [f.write('v %.3f %.3f %.3f\n' % tuple(p)) for p in P2]; f.write('vt 0 0\n'); [f.write('f %d/1 %d/1 %d/1\n' % tuple(t + 1)) for t in F2]
    print(folder, len(F2), 'triangles', len(P2), 'points; box', P2.min(0).round(2), P2.max(0).round(2), 'body', P.min(0).round(2), P.max(0).round(2))
if __name__ == '__main__': make(os.path.join(HERE, 'data', 'cars', sys.argv[1]), *map(int, sys.argv[2:3]))
