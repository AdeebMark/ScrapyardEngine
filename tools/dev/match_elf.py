# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Where a place of another build of the game is in ours: both programs are laid beside each other, instruction by instruction.

  python tools/dev/match_elf.py <other.elf> <ours.elf> <addresses.json> <out.json>

Numbers that change with every build (jumps, addresses in two halves, distances from r2) are left out of the comparison. Code: the
instruction opposite. Data: what two instructions opposite each other point at (r2 slots, address halves), counted; where nobody points
exactly there, the shift of the nearest places on both sides if both have the same one. Every answer says how it was found and how sure it is."""
import bisect, collections, difflib, json, struct, sys
import numpy as np

class Elf:
    def __init__(s, path):
        s.d = d = open(path, 'rb').read(); ph = struct.unpack('>Q', d[32:40])[0]; n = struct.unpack('>H', d[56:58])[0]; s.seg = []
        for i in range(n):
            t, fl, off, va, pa, fs, ms, al = struct.unpack('>IIQQQQQQ', d[ph + i * 56:ph + i * 56 + 56])
            if t == 1 and ms: s.seg.append((va, fs, ms, off, fl))
        va, fs, ms, off, fl = s.seg[0]; s.base = va; s.w = np.frombuffer(d, '>u4', fs // 4, off).astype(np.uint32)
        entry = struct.unpack('>Q', d[24:32])[0]; s.toc = s.u32(entry + 4)
    def u32(s, a):
        for va, fs, ms, off, fl in s.seg:
            if va <= a and a + 4 <= va + fs: return struct.unpack('>I', s.d[off + a - va:off + a - va + 4])[0]
        return None
    def inside(s, a): return any(va <= a < va + ms for va, fs, ms, off, fl in s.seg)

def tokens(w):
    op = w >> 26; t = w.copy(); ra = (w >> 16) & 31
    m = op == 18; t[m] &= 0xFC000003
    m = op == 16; t[m] &= 0xFFFF0003
    d = ((op >= 32) & (op <= 55)) | (op == 14) | (op == 58) | (op == 62)
    t[d & (ra == 2)] &= 0xFFFF0000
    t[(op == 15)] &= 0xFFFF0000                      # lis, addis
    big = ((op == 14) | (op == 12)) & (ra != 1) & (ra != 0); t[big] &= 0xFFFF0000       # the low half of an address
    return t

def anchors(a, b, k):
    P = np.uint64(1099511628211)
    def h(t):
        x = np.zeros(len(t) - k + 1, np.uint64)
        for i in range(k): x = (x ^ t[i:len(t) - k + 1 + i].astype(np.uint64)) * P; x ^= x >> np.uint64(29)
        return x
    ha, hb = h(a), h(b)
    ua, ia, ca = np.unique(ha, return_index=True, return_counts=True); ub, ib, cb = np.unique(hb, return_index=True, return_counts=True)
    _, x, y = np.intersect1d(ua[ca == 1], ub[cb == 1], return_indices=True); p = sorted(zip(ia[ca == 1][x].tolist(), ib[cb == 1][y].tolist()))
    tails, idx, prev = [], [], [-1] * len(p)          # the longest run that goes up in both
    for n, (_, v) in enumerate(p):
        j = bisect.bisect_left(tails, v); prev[n] = idx[j - 1] if j else -1
        if j == len(tails): tails.append(v); idx.append(n)
        else: tails[j] = v; idx[j] = n
    out = []; n = idx[-1]
    while n >= 0: out.append(p[n]); n = prev[n]
    return out[::-1]

def align(a, b):
    M = np.full(len(a), -1, np.int64); la, lb = a.tolist(), b.tolist(); A = anchors(a, b, 10); ea = eb = 0
    def gap(x0, x1, y0, y1):
        while x0 < x1 and y0 < y1 and la[x0] == lb[y0]: M[x0] = y0; x0 += 1; y0 += 1
        while x0 < x1 and y0 < y1 and la[x1 - 1] == lb[y1 - 1]: x1 -= 1; y1 -= 1; M[x1] = y1
        if x0 >= x1 or y0 >= y1: return
        if x1 - x0 == y1 - y0 and x1 - x0 < 40: M[x0:x1] = np.arange(y0, y1); return
        if x1 - x0 < 6000 and y1 - y0 < 6000:
            for m in difflib.SequenceMatcher(None, la[x0:x1], lb[y0:y1], False).get_matching_blocks():
                if m.size >= 3: M[x0 + m.a:x0 + m.a + m.size] = np.arange(y0 + m.b, y0 + m.b + m.size)
    for x, y in A:
        if x < ea or y < eb: 
            if x - ea == y - eb: M[x:x + 10] = np.arange(y, y + 10); ea = x + 10; eb = y + 10
            continue
        gap(ea, x, eb, y); M[x:x + 10] = np.arange(y, y + 10); ea, eb = x + 10, y + 10
    gap(ea, len(la), eb, len(lb)); return M

def points(e, w):
    """index of an instruction -> the address it makes (r2 slot, what stands in the slot, or two halves)"""
    out = {}; hi = {}; regs = {}; s16 = lambda v: v - 65536 if v & 32768 else v
    for i, x in enumerate(w.tolist()):
        op = x >> 26; rt = (x >> 21) & 31; ra = (x >> 16) & 31; im = s16(x & 0xFFFF)
        if op == 18 and x & 1 or x == 0x4E800421: hi = {r: v for r, v in hi.items() if r >= 14}      # a call leaves r14 and up alone
        elif x == 0x4E800020 or x >> 16 == 0xF821: hi = {}                                         # a function ends, or begins
        if op == 15 and ra == 0: hi[rt] = (im << 16) & 0xFFFFFFFF; continue
        if ra == 2 and (op == 14 or 32 <= op <= 55):
            a = (e.toc + im) & 0xFFFFFFFF; out[i] = (a, None)
            if op == 32:
                v = e.u32(a)
                if v and e.inside(v): out[i] = (a, v); hi[rt] = v; continue
        elif ra in hi and (op in (12, 14) or 32 <= op <= 55):
            a = (hi[ra] + im) & 0xFFFFFFFF
            if e.inside(a): out[i] = (a, None)
            if op in (12, 14): hi[rt] = a; continue
        elif op == 24 and rt in hi: a = hi[rt] | (x & 0xFFFF); hi[ra] = a; out[i] = (a, None) if e.inside(a) else (0, None); continue
        if op == 31 or op in (20, 21, 22, 23, 30): hi.pop(rt, None); hi.pop(ra, None)       # add, or, load by index, rotate: either may be what is written
        elif 24 <= op <= 29: hi.pop(ra, None)
        elif op in (7, 8, 12, 13, 14, 15, 32, 33, 34, 35, 40, 41, 42, 43, 58): hi.pop(rt, None)
        if op in (33, 35, 37, 39, 41, 43, 45, 49, 51, 53, 55): hi.pop(ra, None)              # the forms that move their base on
    return out

def rising(p):
    """The sections keep their order, so what is pointed at goes up in both programs: the heaviest such run. A half of an address that was
    taken for a whole one falls out here."""
    ys = sorted({b for _, b, _ in p}); at = {b: i + 1 for i, b in enumerate(ys)}; tree = [(0, -1)] * (len(ys) + 1); best = []; prev = []
    for n, (a, b, w) in enumerate(p):
        i = at[b]; m = (0, -1)
        while i: m = max(m, tree[i]); i &= i - 1
        w = min(w, 20); best.append(m[0] + w); prev.append(m[1]); i = at[b]
        while i < len(tree): tree[i] = max(tree[i], (best[-1], n)); i += i & -i
    n = max(range(len(p)), key=best.__getitem__); out = []
    while n >= 0: out.append(p[n][0]); n = prev[n]
    return out[::-1]

def main():
    o, u = Elf(sys.argv[1]), Elf(sys.argv[2]); want = json.load(open(sys.argv[3])); print('toc', hex(o.toc), hex(u.toc), 'words', len(o.w), len(u.w))
    M = align(tokens(o.w), tokens(u.w)); print('instructions with one opposite: %.2f%%' % (100 * (M >= 0).mean()))
    po, pu = points(o, o.w), points(u, u.w); votes = collections.defaultdict(collections.Counter)
    for i, (a, v) in po.items():
        j = int(M[i])
        if j < 0 or j not in pu: continue
        b, x = pu[j]
        if a and b: votes[a][b] += 1
        if v and x: votes[v][x] += 1
    known = {a: c.most_common(1)[0] + (sum(c.values()),) for a, c in votes.items()}; keys = sorted(known); code_end = o.base + 4 * len(o.w); res = {}
    good = rising([(a, known[a][0], known[a][1]) for a in keys if known[a][1] >= .6 * known[a][2]]); sure = set(good)
    for a in want:
        i = (a - o.base) // 4
        if a < 0xC80000 and a % 4 == 0 and 0 <= i < len(M):
            j = int(M[i]); near = M[max(0, i - 8):i + 9]; same = int(sum(1 for k, y in enumerate(near) if y >= 0 and j >= 0 and y - j == k - min(i, 8)))
            res['%08X' % a] = dict(kind='code', ours='%08X' % (u.base + 4 * j) if j >= 0 else None, how='opposite', sure='%d/17' % same); continue
        if a in sure: b, n, t = known[a]; res['%08X' % a] = dict(kind='data', ours='%08X' % b, how='pointed at', sure='%d/%d' % (n, t)); continue
        k = bisect.bisect_left(good, a); l, r = good[max(0, k - 3):k], good[k:k + 3]; dl = [known[x][0] - x for x in l]; dr = [known[x][0] - x for x in r]
        ok = dl and dr and dl[-1] == dr[0]; d = dl[-1] if dl else dr[0]
        res['%08X' % a] = dict(kind='data', ours='%08X' % (a + d) if ok else None, how='between two', sure='-%X +%X shifts %s | %s' % (a - l[-1] if l else 0, r[0] - a if r else 0, ' '.join('%+X' % x for x in dl), ' '.join('%+X' % x for x in dr)))
    json.dump(res, open(sys.argv[4], 'w'), indent=1); c = collections.Counter((r['kind'], r['how'], r['ours'] is not None) for r in res.values())
    for k, n in c.items(): print(n, k)
    np.save(sys.argv[4] + '.npy', M)
if __name__ == '__main__': main()
