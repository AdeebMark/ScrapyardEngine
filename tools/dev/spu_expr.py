# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""SPU code as readable expressions: spu_expr.py <raw SPU binary, base 0> [first hex] [last hex]
Per basic block: values used once are folded into their user, dead ones are left out, float constants
and constant-pool loads are shown as numbers. For reading what a job computes (docs/postfx.md), not
for running it. x.s[n] = word n of a quadword; sel(mask, a, b) = mask ? a : b. Prints game code in
another form: never commit the output."""
import os, re, struct, subprocess, sys
RAW = sys.argv[1]; LO = int(sys.argv[2], 16) if len(sys.argv) > 2 else 0; HI = int(sys.argv[3], 16) if len(sys.argv) > 3 else 1 << 30
_UP = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'); DIS = os.path.join(_UP, *([] if os.path.isdir(os.path.join(_UP, 'ps3recomp', 'tools')) else ['..']), 'ps3recomp', 'tools', 'spu_disasm.py')
D = open(RAW, 'rb').read(); I = []
for l in subprocess.run([sys.executable, DIS, RAW], capture_output=True, text=True).stdout.split('\n'):
    m = re.match(r'([0-9A-F]{8}):\s+([0-9A-F]{8})\s+(\S+)\s*(.*)', l)
    if m: I.append((int(m[1], 16), m[3], [x.strip() for x in m[4].split(',')] if m[4] else [], int(m[2], 16)))
STORE = {'stqd', 'stqx', 'stqa', 'stqr'}; NOP = {'nop', 'lnop', 'hbr', 'hbra', 'hbrr', 'hbrp', 'dsync', 'sync', '.word', 'stop', 'stopd'}
BR = {'br', 'brz', 'brnz', 'brhz', 'brhnz', 'bi', 'biz', 'binz', 'bihz', 'bihnz', 'brsl', 'bisl', 'bra', 'brasl'}
COND = {'brz', 'brnz', 'brhz', 'brhnz', 'biz', 'binz', 'bihz', 'bihnz'}
def reg(x):
    m = re.fullmatch(r'\$r(\d+)', x); return int(m[1]) if m else None
def imm(x):
    try: return int(x, 0)
    except ValueError: return None
def io(op, a):
    """(defined register, used registers)"""
    r = [reg(re.sub(r'.*\((\$r\d+)\)$', r'\1', x)) for x in a]
    if op in NOP: return None, []
    if op in STORE or op in COND or op in ('wrch', 'heqi', 'hgti', 'heq', 'hgt'): return None, [x for x in r if x is not None]
    if op in ('br', 'bra'): return None, []
    if op == 'bi': return None, [3] + list(range(80, 128)) + [1]
    if op in ('brsl', 'bisl', 'brasl'): return 0, list(range(1, 80)) + list(range(80, 128))
    if op == 'iohl': return r[0], [r[0]]
    return r[0], [x for x in r[1:] if x is not None]
targets = set()
for ea, op, a, w in I:
    if op in BR and a and imm(a[-1]) is not None: targets.add(imm(a[-1]))
blocks = []; cur = []
for t in I:
    if cur and (t[0] in targets): blocks.append(cur); cur = []
    cur.append(t)
    if t[1] in BR: blocks.append(cur); cur = []
if cur: blocks.append(cur)
at = {b[0][0]: k for k, b in enumerate(blocks)}
def succ(k):
    op, a = blocks[k][-1][1:3]; s = []
    if op in BR and op not in ('brsl', 'bisl', 'brasl') and a and imm(a[-1]) in at: s.append(at[imm(a[-1])])
    if op not in ('br', 'bi', 'bra') and k + 1 < len(blocks): s.append(k + 1)
    return s
live = [set() for _ in blocks]; go = True
while go:
    go = False
    for k in range(len(blocks) - 1, -1, -1):
        L = set().union(*[live[s] for s in succ(k)]) if succ(k) else set()
        if blocks[k][-1][1] in ('bi',): L = {3, 1} | set(range(80, 128))
        for ea, op, a, w in reversed(blocks[k]):
            d, u = io(op, a)
            if d is not None: L.discard(d)
            L |= set(u)
        if L != live[k]: live[k] = L; go = True
def fnum(w):
    f = struct.unpack('>f', struct.pack('>I', w & 0xFFFFFFFF))[0]
    if w == 0: return '0'
    return '%.7g' % f if 1e-7 < abs(f) < 1e8 and w & 0xFFFFFFFF > 0x30000000 else '0x%X' % (w & 0xFFFFFFFF)
def pool(ea):
    q = struct.unpack('>4I', D[ea:ea+16]) if ea + 16 <= len(D) else None
    if q is None: return None
    return fnum(q[0]) if len(set(q)) == 1 else 'k{%s}' % ', '.join(fnum(x) for x in q)
BIN = {'fa': '+', 'fs': '-', 'fm': '*', 'a': '+i', 'and': '&', 'or': '|', 'xor': '^', 'ah': '+h', 'fcgt': '>', 'cgt': '>i', 'clgt': '>u', 'ceq': '==', 'fceq': '==', 'mpy': '*i', 'mpyu': '*u', 'shl': '<<'}
IMM = {'ai': '+i', 'ahi': '+h', 'andi': '&', 'ori': '|', 'xori': '^', 'ceqi': '==', 'cgti': '>i', 'clgti': '>u', 'shli': '<<', 'mpyi': '*i', 'mpyui': '*u', 'andbi': '&b', 'orbi': '|b', 'ceqbi': '==b', 'ceqhi': '==h', 'roti': 'rotl', 'cgtbi': '>b', 'clgtbi': '>ub', 'clgthi': '>uh', 'rotmai': '>>s', 'rotmahi': '>>sh', 'rotmi': '>>u', 'rothmi': '>>uh', 'orhi': '|h', 'andhi': '&h'}
def shuf(a, b, c, consts):
    q = consts.get(c)
    if q is None: return 'shufb(%s, %s, %s)' % (a, b, c)
    if all(q[i] % 4 == 0 and q[i+1] == q[i] + 1 and q[i+2] == q[i] + 2 and q[i+3] == q[i] + 3 and q[i] < 32 for i in (0, 4, 8, 12)):
        w = [q[i] // 4 for i in (0, 4, 8, 12)]
        if len(set(w)) == 1: return '%s.%s' % ((a, 'xyzw'[w[0]]) if w[0] < 4 else (b, 'xyzw'[w[0] - 4]))
        if all(x < 4 for x in w): return '%s.%s' % (a, ''.join('xyzw'[x] for x in w))
        if all(x > 3 for x in w): return '%s.%s' % (b, ''.join('xyzw'[x - 4] for x in w))
        return '{%s}' % ', '.join('%s.%s' % ((a, 'xyzw'[x]) if x < 4 else (b, 'xyzw'[x - 4])) for x in w)
    if a == b: return 'bytes(%s, %s)' % (a, ' '.join('%X' % (x & 15) if x < 0x80 else '-' for x in q))
    return 'bytes(%s | %s, %s)' % (a, b, ' '.join('%02X' % x if x < 0x80 else '--' for x in q))
def run(k):
    b = blocks[k]; ea0, eaN = b[0][0], b[-1][0]
    if eaN < LO or ea0 >= HI: return
    out_live = set().union(*[live[s] for s in succ(k)]) if succ(k) else {3}
    defs = {}; uses = {}; ver = {}; N = []          # node: [ea, op, args, use nodes, rd]
    for n, (ea, op, a, w) in enumerate(b):
        d, u = io(op, a); src = {}
        for r in u: src[r] = defs.get(r); uses.setdefault(defs.get(r), []).append(n) if defs.get(r) is not None else None
        N.append([ea, op, a, src, d])
        if d is not None: defs[d] = n
    if b[-1][1] in ('brsl', 'bisl', 'brasl'): out_live = out_live | set(range(3, 80))      # its arguments
    final = {n for r, n in defs.items() if r in out_live}
    keep = set()
    for n in range(len(N) - 1, -1, -1):
        d = N[n][4]
        if d is None and N[n][1] not in NOP or n in final or any(x in keep for x in uses.get(n, [])) or N[n][1] in BR or N[n][1] in ('rdch', 'rchcnt'): keep.add(n)
    name = {}; text = {}; val = {}; quad = {}
    print('\n%05X: %s%s' % (ea0, '-> ' + ' '.join('%X' % blocks[s][0][0] for s in succ(k)), '   LOOP' if k in succ(k) else ''))
    for n, (ea, op, a, src, d) in enumerate(N):
        if n not in keep: continue
        def R(x):
            r = reg(x); m = src.get(r); return 'r%d' % r if m is None else text[m]
        def V(x):
            m = src.get(reg(x)); return None if m is None else val.get(m)
        def Q(x):
            m = src.get(reg(x)); return None if m is None else quad.get(m)
        e = None; v = None; q = None
        if op in ('il', 'ila', 'ilhu', 'ilh', 'iohl', 'fsmbi'):
            i = imm(a[1])
            if op == 'il': v = i & 0xFFFFFFFF
            elif op == 'ila': v = i & 0x3FFFF
            elif op == 'ilhu': v = (i & 0xFFFF) << 16
            elif op == 'ilh': v = (i & 0xFFFF) * 0x10001
            elif op == 'iohl': p = V(a[0]); v = None if p is None else p | (i & 0xFFFF); e = '%s|0x%X' % (R(a[0]), i)
            else: q = [0xFF if i >> (15 - t) & 1 else 0 for t in range(16)]; e = 'bytemask(%04X)' % (i & 0xFFFF)
            if v is not None: e = fnum(v) if v > 0xFFFF else str(v); q = list(struct.pack('>I', v)) * 4
        elif op in ('lqr', 'lqa'):
            t = imm(a[1]); e = pool(t & ~15) if t is not None and (t & ~15) + 16 <= len(D) else 'LS[%s]' % a[1]
            if t is not None and (t & ~15) + 16 <= len(D): q = list(D[t & ~15:(t & ~15) + 16]); e = '%s' % e
        elif op == 'lqd': m = re.match(r'(-?\w+)\((\$r\d+)\)', a[1]); e = 'LS[%s + %s]' % (R(m[2]), m[1])
        elif op == 'lqx': e = 'LS[%s + %s]' % (R(a[1]), R(a[2]))
        elif op in STORE:
            if op == 'stqd': m = re.match(r'(-?\w+)\((\$r\d+)\)', a[1]); e = 'LS[%s + %s] = %s' % (R(m[2]), m[1], R(a[0]))
            else: e = 'LS[%s] = %s' % (' + '.join(R(x) if reg(x) is not None else x for x in a[1:]), R(a[0]))
        elif op in ('fma', 'fms', 'fnms'): e = {'fma': '(%s*%s + %s)', 'fms': '(%s*%s - %s)', 'fnms': '(%s*%s -> %s - it)'}[op] % (R(a[1]), R(a[2]), R(a[3])) if op != 'fnms' else '(%s - %s*%s)' % (R(a[3]), R(a[1]), R(a[2]))
        elif op == 'mpya': e = '(%s*i%s + %s)' % (R(a[1]), R(a[2]), R(a[3]))
        elif op == 'frest': e = 'est(%s)' % R(a[1])
        elif op == 'frsqest': e = 'rsqest(%s)' % R(a[1])
        elif op == 'fi': x = R(a[2]); e = ('rsqrt(%s)' if x.startswith('rsqest') or (src.get(reg(a[2])) is not None and N[src[reg(a[2])]][1] == 'frsqest') else 'rcp(%s)') % R(a[1])
        elif op == 'selb': e = 'sel(%s, %s, %s)' % (R(a[3]), R(a[2]), R(a[1]))
        elif op == 'shufb':
            m = src.get(reg(a[3])); c = R(a[3]); e = shuf(R(a[1]), R(a[2]), c, {c: quad.get(m)} if m is not None and quad.get(m) else {})
        elif op in ('sf', 'sfh'): e = '(%s -i %s)' % (R(a[2]), R(a[1]))
        elif op == 'sfi': e = '(%s -i %s)' % (a[2], R(a[1]))
        elif op == 'andc': e = '(%s & ~%s)' % (R(a[1]), R(a[2]))
        elif op == 'nor': e = '~(%s | %s)' % (R(a[1]), R(a[2])) if a[1] != a[2] else '~%s' % R(a[1])
        elif op in ('ori', 'shlqbyi', 'rotqbyi', 'orbi', 'ai') and imm(a[2]) == 0: e = R(a[1]); v = V(a[1]); q = Q(a[1])
        elif op in ('cuflt', 'csflt'): s = 155 - imm(a[2]); e = 'float(%s)%s' % (R(a[1]), '' if not s else '/2^%d' % s)
        elif op in ('cfltu', 'cflts'): s = 173 - imm(a[2]); e = '%s(%s%s)' % ('uint' if op == 'cfltu' else 'int', R(a[1]), '' if not s else '*2^%d' % s)
        elif op in BIN: e = '(%s %s %s)' % (R(a[1]), BIN[op], R(a[2]))
        elif op in IMM: e = '(%s %s %s)' % (R(a[1]), IMM[op], a[2])
        elif op in COND: e = '%s %s -> %s' % ({'brz': 'if 0', 'brnz': 'if not 0', 'brhz': 'if h 0', 'brhnz': 'if h not 0'}.get(op, op), R(a[0]), R(a[1]) if a[1].startswith('$') else a[1])
        else: e = '%s(%s)' % (op, ', '.join(R(x) if reg(x) is not None and not (d is not None and x is a[0]) else x for x in a if not (d is not None and x is a[0])))
        val[n] = v; quad[n] = q
        if d is None or op in BR: print('  %05X  %s' % (ea, e)); continue
        c = len(uses.get(n, [])); const = v is not None or (q is not None and op in ('lqr', 'lqa', 'fsmbi'))
        if (const and n not in final and len(e) < 60) or (n not in final and (c == 1 and len(e) < 110 and not (op in ('lqd', 'lqx')) or re.fullmatch(r'\w+(\.\w+)?', e))): text[n] = e; continue
        if op == 'ori' and re.fullmatch(r'\w+', e) and n not in final: text[n] = e; continue
        ver[d] = ver.get(d, 0) + 1; nm = 'r%d' % d if n in final else 'r%d_%d' % (d, ver[d])
        text[n] = nm; print('  %05X  %s = %s' % (ea, nm, e))
for k in range(len(blocks)):
    if all(t[1] in NOP for t in blocks[k]): continue
    run(k)
