# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Bloom steps and the final picture of the post-FX pass as plain formulas, compared with the title's own result:
pfx_check.py [capture folder, default meta/pfx] (record one with drive_match.py --capture).
The reference for the shaders (docs/postfx.md). Colours are RGB x multiplier in A.
Prints, per step, how many pixels differ by 0, 1, 2 ... steps of 255 (9 = 9 or more)."""
import math, os, sys
from collections import Counter
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from pfx_capture import Mem, stages
# From the SPU code (LS 0xC60: ilhu 0x3E8C, 0x3E60, 0x3DE0, 0x3D00, 0x3B80).
BLUR = (70/256, 56/256, 28/256, 8/256, 1/256)
def decode(b, w, h): return [[(b[o+1]*b[o], b[o+2]*b[o], b[o+3]*b[o]) for o in range(y*w*4, (y+1)*w*4, 4)] for y in range(h)]
def encode(v):
    a = max(1, min(255, math.ceil(max(v) / 255 - 1e-6))); return (a,) + tuple(min(255, int(c / a)) for c in v)
def half(a, w, h):
    """E26C00: mean of 2x2 pixels."""
    return [[tuple((a[2*y][2*x][t] + a[2*y][2*x+1][t] + a[2*y+1][2*x][t] + a[2*y+1][2*x+1][t]) / 4 for t in range(3)) for x in range(w//2)] for y in range(h//2)]
def add_up(a, s, w, h):
    """E56200: the picture plus the half-size one, enlarged bilinearly."""
    H, W = h//2 - 1, w//2 - 1; out = []
    for y in range(h):
        y0 = (y - 1) // 2; v = .25 if y & 1 else .75; r0, r1 = s[max(y0, 0)], s[min(y0 + 1, H)]; row = []
        for x in range(w):
            x0 = (x - 1) // 2; u = .25 if x & 1 else .75; p, q = max(x0, 0), min(x0 + 1, W)
            row.append(tuple(a[y][x][t] + (r0[p][t]*(1-u) + r0[q][t]*u)*(1-v) + (r1[p][t]*(1-u) + r1[q][t]*u)*v for t in range(3)))
        out.append(row)
    return out
def blur(a, w, h):
    """E0E400: 9 pixels across, then 9 down."""
    def one(L):
        n = len(L) - 1
        return [tuple(BLUR[0]*L[i][t] + sum(BLUR[q]*(L[max(0, i-q)][t] + L[min(n, i+q)][t]) for q in range(1, 5)) for t in range(3)) for i in range(n + 1)]
    c = list(zip(*[one(r) for r in a])); return list(zip(*[one(r) for r in c]))
def final(m, first, n, stride):
    """E52C80: bloom, filmic curve, saturation, tint, darker corners, table. Read from the SPU code."""
    import struct
    F = lambda ea, k: struct.unpack('>%df' % k, m.read(ea, 4 * k))
    j = m.u32(first, 32); W, H = 1280, 704
    gain, white, A, B, C, D, E, FF, tr, tg, tb, sat = F(j[15] + 12, 12); tint = (tr, tg, tb); edge = F(j[17], 3); table = m.read(j[13], 4096)
    curve = lambda x: (x*(A*x + C*B) + D*E) / (x*(A*x + B) + D*FF) - E/FF
    k = 1 / curve(white); x0, y0 = F(first + 84, 2)
    x1 = F(first + stride + 92, 1)[0]; y1 = F(first + (n - 1)*stride + 96, 1)[0]
    pic = decode(m.read(j[18], W*4*H), W, H); bloom = decode(m.read(j[20] + 0xA10, W*H), W//2, H//2)
    zero = [[(0, 0, 0)]*W]*H; bloom = add_up(zero, bloom, W, H); out = []
    for y in range(H):
        py = (y0 + (y1 - y0)*y/H)**2; row = []
        for x in range(W):
            c = [curve((pic[y][x][t] + gain*bloom[y][x][t]) / 4096) * k for t in range(3)]
            L = .2126*c[0] + .7152*c[1] + .0722*c[2]; v = min(1, (x0 + (x1 - x0)*x/W)**2 + py)
            q = [((c[t] - L)*sat + L)*tint[t] for t in range(3)]
            row.append(tuple(table[max(0, min(4095, int((q[t] + (edge[t] - q[t])*v)*4096)))] for t in range(3)))
        out.append(row)
    return out
def mix(m, first):
    """E17100: particles over the picture, exposure, bright part for the bloom, mean log2 brightness
    of each 320x44 tile. Returns the picture and the bloom source as A R G B, and the 64 means."""
    import struct
    j = m.u32(first, 32); W, H = 1280, 704
    expo, low, cap = struct.unpack('>3f', m.read(j[13] + 16, 12)); low *= 16; cap *= 16
    pic = decode(m.read(j[15], W*4*H), W, H); part = decode(m.read(j[16], W*4*H), W, H); wt = m.read(j[17], W*2*H//2*1)
    out = bytearray(W*4*H); glow = [[[0, 0, 0] for _ in range(W//2)] for _ in range(H//2)]; logs = [0.0]*64
    for y in range(H):
        base = (y//2)*W*2 + (y & 1)*4
        for x in range(W):
            w = 1 - wt[base + (x//4)*8 + (x & 3)]/255
            c = [(pic[y][x][t]*w + part[y][x][t])/256 for t in range(3)]
            logs[y//44*4 + x//320] += math.log2(1 + .2126*c[0] + .7152*c[1] + .0722*c[2])
            c = [v*expo for v in c]; M = int(max(c)) + 1; ex = max(0, min(cap, M - low))
            o = (y*W + x)*4; out[o] = min(255, int(M - ex)); g = glow[y//2][x//2]
            for t in range(3):
                q = c[t]/M; out[o + 1 + t] = min(255, int(q*256)); g[t] += q*ex
    gb = bytearray(W*H); o = 0
    for r in glow:
        for g in r:
            g = [v/16 for v in g]; M = int(max(g)) + 1; gb[o] = M
            for t in range(3): gb[o + 1 + t] = min(255, int(g[t]/M*256))
            o += 4
    return out, gb, [v/(320*44) for v in logs]
def compare_bytes(name, a, b, w):
    e = Counter(); al = Counter()
    for o in range(0, len(a), 4):
        e[min(9, max(abs(a[o+t] - b[o+t]) for t in (1, 2, 3)))] += 1; al[a[o] - b[o]] += 1
    print('%-10s %dx%d  within 1: %5.1f%%  %s  A off: %s' % (name, w, len(a)//4//w, 100*(e[0] + e[1])/(len(a)//4), dict(sorted(e.items())), dict(al.most_common(4))))
def flare(m, first):
    """E2BB00: the small bloom picture fades out from the centre by 1 - r^4, then eight scaled,
    tinted copies of it (nearest pixel) are added up."""
    import struct
    j = m.u32(first, 32); W, H = j[14], j[15]; p = struct.unpack('>32f', m.read(j[13], 128)); k = struct.unpack('>f', m.read(first + 76, 4))[0]
    b = bytearray(m.read(j[16], W*4*H)); out = bytearray(W*4*H)
    def put(d, o, c):
        M = int(max(c)) + 1; d[o] = M
        for t in range(3): d[o + 1 + t] = min(255, int(c[t]/M*256))
    for y in range(H):
        for x in range(W):
            o = (y*W + x)*4; f = max(0, 1 - ((2*x/W - 1)**2 + (2*y/H - 1)**2)**2)
            put(b, o, [b[o + 1 + t]*b[o]/256*f for t in range(3)])
    for y in range(H):
        for x in range(W):
            c = [0.0]*3
            for g in range(8):
                r, gg, bb, s = p[4*g:4*g + 4]
                sx = int((2*x/W - 1)*(-W/2)/s); sy = int((2*y/H - 1)*(-H/2)/s)
                if not (-W//2 <= sx < W//2 and -H//2 <= sy < H//2): continue
                o = ((sy + H//2)*W + sx + W//2)*4; a = b[o]*k/256
                c[0] += b[o+1]*a*r; c[1] += b[o+2]*a*gg; c[2] += b[o+3]*a*bb
            put(out, (y*W + x)*4, c)
    return out
def compare_plain(name, got, b, w):
    e = Counter(min(9, max(abs(v[t] - b[(y*w + x)*4 + 1 + t]) for t in range(3))) for y, r in enumerate(got) for x, v in enumerate(r)); n = sum(e.values())
    print('%-10s %dx%d  pixels %6d  within 1: %5.1f%%  %s' % (name, w, len(got), n, 100*(e[0] + e[1])/n, dict(sorted(e.items()))))
def compare(name, got, b, w):
    e = Counter()
    for y, r in enumerate(got):
        for x, v in enumerate(r):
            t = b[(y*w + x)*4:(y*w + x)*4 + 4]
            if not any(t[1:]) and max(v) < 1: continue
            g = encode(v); e[min(9, int(max(abs(g[i]*g[0] - t[i]*t[0]) for i in (1, 2, 3)) / max(1, t[0])))] += 1
    n = sum(e.values()) or 1
    print('%-10s %dx%d  lit pixels %6d  within 1: %5.1f%%  %s' % (name, w, len(got), n, 100*(e[0] + e[1])/n, dict(sorted(e.items()))))
if __name__ == '__main__':
    folder = sys.argv[1] if len(sys.argv) > 1 else 'meta/pfx'; m = Mem(folder)
    size = {640: 352, 320: 176, 160: 88, 80: 44}
    for name, lst, n, stride, first, ch in stages(folder):
        j = m.u32(first, 32); k = name[3:]; got = None
        if k == 'E26C00': src, dst, w = j[14], j[15], j[16] // 4; got = half(decode(m.read(src, w*4*size[w]), w, size[w]), w, size[w]); w //= 2
        elif k == 'E0E400': src, dst, w = j[12:15]; got = blur(decode(m.read(src, w*4*size[w]), w, size[w]), w, size[w])
        elif k == 'E56200':
            dst, src, w = j[14], j[15], j[16] // 4; h = size[w]
            got = add_up(decode(m.read(dst, w*4*h), w, h), decode(m.read(src, w*h), w//2, h//2), w, h)
        fin = final(m, first, n, stride) if k == 'E52C80' else None
        fl = flare(m, first) if k == 'E2BB00' else None
        mx = mix(m, first) if k == 'E17100' else None
        for ea, d in ch: m.write(ea, d)
        if fl: compare_bytes(name, fl, m.read(j[17], j[14]*4*j[15]), j[14])
        if mx:
            import struct
            compare_bytes(name, mx[0], m.read(j[15], 1280*4*704), 1280); compare_bytes('  glow', mx[1], m.read(j[18], 1280*704), 640)
            r = struct.unpack('>64f', m.read(j[19], 256)); print('  brightness of the 64 tiles: largest difference %.4f' % max(abs(p - q) for p, q in zip(mx[2], r)), [round(v, 3) for v in mx[2][:4]], [round(v, 3) for v in r[:4]])
        if fin: compare_plain(name, fin, m.read(j[18], 1280*4*704), 1280)
        if got: compare(name, got, m.read(dst, w*4*len(got)), w)
