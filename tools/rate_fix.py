# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Puts the corrections of the 60 mode (src/rate_fix.h) into the lifted UK code: rate_fix.py [recomp folder]
The places are in tools/rate_places_uk.txt; all must be found, or nothing is changed. May be run again.
moment, pause: a store of a float register. smooth: a call of the title's smoothing (share in f3, least step in f4).
share, keep, step with a register: that register is corrected before this instruction; way: a vector register. vshare: a share held in all four parts of one. follow, vfollow: the same two for a camera's way to a car, made for the step the car has taken. frame: the length of a frame is evened out, before anything uses it. push: speed = share * speed + push, both vector registers. skip: from here to that address only in a frame that completes a 1/30 s. press: what one press of a button adds, worked out with the frame's length squared. count: a whole number just changed by one. ground, over60, rise: one place each of their own. wander: a random factor. inl60: the third smoothing written out in place (registers: frame, share, step); turn: the same for a car's turning, and the value itself."""
import os, re, sys
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, os.path.join(HERE, 'dev'))
from lift_lines import Lift
STORE = re.compile(r'\{ float ftmp = \(float\)ctx->fpr\[(\d+)\];.*?vm_write32\((.*), tmp\); \}')
OURS = re.compile(r'(tm_rate_(?:way|ground|vshare|vfollow|push|over60|inl60|turn|pad|rise|frame)\([^;]*\); |if \(tm_rate_twice\(ctx\)\) return; |if \(tm_rate_skip\(\)\) goto loc_\w+; |ctx->[fg]pr\[\d+\] = tm_rate_\w+\([^;]*\); )+(/\* tm_rate_smooth \*/ )?')
def place(L, at, a, kind, reg, bad):
    line = L.text[at[0]][at[1]]
    if kind not in ('moment', 'pause'):
        if kind == 'smooth': new = 'ctx->fpr[3] = tm_rate_share(ctx->fpr[3]); ctx->fpr[4] = tm_rate_step(ctx->fpr[4]); /* tm_rate_smooth */ '
        elif kind == 'ground': new = 'tm_rate_ground(ctx); '
        elif kind in ('over60', 'pad', 'rise'): new = 'tm_rate_%s(ctx); ' % kind
        elif kind == 'frame': new = 'tm_rate_frame(); '
        elif kind == 'twice': new = 'if (tm_rate_twice(ctx)) return; '
        elif kind == 'skip': new = 'if (tm_rate_skip()) goto loc_%s; ' % reg[0].zfill(8)
        elif kind == 'script': new = 'ctx->gpr[3] = tm_rate_script(ctx->gpr[3], ctx->gpr[31], ctx->gpr[1]); '
        elif kind == 'code': new = 'ctx->gpr[3] = tm_rate_code(ctx->gpr[3], ctx->gpr[4], ctx->gpr[31] + %s); ' % reg[0]
        elif kind in ('inl60', 'turn'): new = 'tm_rate_%s(%s); ' % (kind, ', '.join('&ctx->fpr[%s]' % r[1:] for r in reg))
        elif kind == 'count': new = 'ctx->gpr[%s] = tm_rate_count(ctx->gpr[%s], %d); ' % (reg[0][1:], reg[0][1:], int(reg[1]))
        elif kind == 'push': new = 'tm_rate_push(&ctx->vr[%s], &ctx->vr[%s]); ' % (reg[0][1:], reg[1][1:])
        elif kind in ('way', 'vshare', 'vfollow'): new = 'tm_rate_%s(&ctx->vr[%s]); ' % (kind, reg[0][1:])
        else: r = reg[0]; r = ('ctx->gpr[%s]' if r[0] == 'r' else 'ctx->fpr[%s]') % r[1:]; new = '%s = tm_rate_%s(%s); ' % (r, kind, r)
        if kind == 'smooth' and 'func_0062D8' not in line: bad.append(a); return 0
        k = len(line) - len(line.lstrip()); L.text[at[0]][at[1]] = line[:k] + new + line[k:]; return 1
    m = STORE.search(line)
    if not m: bad.append(a); return 0
    L.text[at[0]][at[1]] = line[:m.start()] + 'ctx->fpr[%s] = tm_rate_%s(ctx->fpr[%s], (uint32_t)(%s)); ' % (m[1], kind, m[1], m[2]) + line[m.start():]; return 1
# The second list, tools/rate_places_calypso_uk.txt (its head explains the rules), calls src/rate_calypso.h. What is put in stands between marks.
MARKED = re.compile(r'/\*\+cal\*/.*?/\*cal\+\*/'); mark = lambda c: '/*+cal*/%s/*cal+*/' % c
LABEL = re.compile(r'\s*(?:loc_[0-9A-F]{8}:\s*)?')
def reg_(r):
    m = re.fullmatch(r'm(8|32)\(r(\d+)([+-]0x[0-9A-Fa-f]+)\)', r)
    if m: return 'vm_read%s((uint32_t)ctx->gpr[%s] %s)' % (m[1], m[2], m[3])
    return 'ctx->%s[%s]' % (dict(r='gpr', f='fpr', v='vr')[r[0]], r[1:]) if re.fullmatch(r'[rfv]\d+', r) else r
def call(c):
    m = re.fullmatch(r'(?:([rf]\d+) = )?(\w+)\((.*?)\)', c.strip()) or re.fullmatch(r'(?:([rf]\d+) = )?(\w+)\((.*)\)', c.strip())
    return '%stm_cal_%s(%s);' % (reg_(m[1]) + ' = ' if m[1] else '', m[2], ', '.join(reg_(a.strip()) for a in m[3].split(',')))
def place2(L, at, a, rule, bad):
    line = L.text[at[0]][at[1]]; cr = '\r' if line.endswith('\r') else ''; line = line.rstrip('\r'); k = LABEL.match(line).end(); head, body = line[:k], line[k:]
    before = after = ''
    if rule in ('moment', 'again', 'step'): return place(L, at, a, {'again': 'pause', 'step': 'smooth'}.get(rule, rule), [], bad)
    if rule[0] in '*^~/#':
        r = reg_(rule[1:])
        if rule[1] == 'v': after = "tm_cal_vector('%s', &%s);" % (rule[0], r)
        else: after = '%s = tm_cal_%s(%s);' % (r, dict(zip('*^~/#', ('part', 'keep', 'mix', 'over', 'number')))[rule[0]] if rule[1] == 'f' else {'/': 'wait', '#': 'number'}[rule[0]], r)
        if 'goto' in body or r not in body: bad.append(a)
    elif rule == 'wait':
        body = body.replace('if (', 'if (' + mark('!tm_cal_tick() || ('), 1); m = re.search(r'\) goto loc_[0-9A-F]{8};', body)
        if not m: bad.append(a); return 0
        body = body[:m.start()] + mark(')') + body[m.start():]
    else:
        rest = rule
        if rest.endswith('& tick'): rest = rest[:-6]
        if rest.startswith('before '): before = ' '.join(call(c) for c in rest[7:].split(' & '))
        elif rest.startswith('after '): after = ' '.join(call(c) for c in rest[6:].split(' & '))
        elif rest != 'tick': bad.append(a); return 0
        if rule.endswith('tick'): body = mark('if (tm_cal_tick()) {') + body + mark('}')
    L.text[at[0]][at[1]] = head + (mark(before) if before else '') + body + (mark(after) if after else '') + cr; return 1
def apply(recomp='src/recomp'):
    L = Lift(recomp); n = 0; bad = []; before = {f: list(t) for f, t in L.text.items()}
    ours = [tuple(l.split()[:2]) for l in open(os.path.join(HERE, 'rate_places_uk.txt')) if l.strip() and l[0] != '#']; twice = {a for a in ours if ours.count(a) > 1}
    if twice: raise SystemExit('rate_fix: twice in the list: ' + ' '.join(a for a, _ in sorted(twice)))
    for f in L.text: L.text[f] = [OURS.sub('', MARKED.sub('', l)) if 'tm_rate_' in l or '+cal*/' in l else l for l in L.text[f]]      # start from the title's own code
    for l in open(os.path.join(HERE, 'rate_places_uk.txt')):
        if l.startswith('#') or not l.strip(): continue
        a, kind, *reg = l.split(); all_at = L.find_all(int(a, 16))
        if not all_at: bad.append(a)
        for at in all_at: n += place(L, at, a, kind, reg, bad)
    for l in open(os.path.join(HERE, 'rate_places_calypso_uk.txt'), encoding='utf-8'):
        if l.startswith('#') or not l.strip(): continue
        a, rule = l.split(' ; ')[0].split(' ', 1); all_at = L.find_all(int(a, 16))
        if not all_at: bad.append(a)
        for at in all_at: n += place2(L, at, a, rule.strip(), bad)
    if bad: raise SystemExit('rate_fix: not what was expected at ' + ' '.join(bad))
    n = 0
    for f in L.text:
        if L.text[f] == before[f]: continue
        n += sum(a != b for a, b in zip(L.text[f], before[f]))
        t = '\n'.join(L.text[f])
        if '+cal*/' in t and 'rate_calypso.h' not in t: t = t.replace('#include "ppu_recomp.h"', '#include "ppu_recomp.h"\n#include "../../src/rate_calypso.h"', 1)
        if 'rate_fix.h' not in t: t = t.replace('#include "ppu_recomp.h"', '#include "ppu_recomp.h"\n#include "../../src/rate_fix.h"', 1)
        with open(f + '.new', 'w', encoding='utf-8', errors='surrogateescape', newline='') as o: o.write(t)
        os.replace(f + '.new', f)                            # never half a file, also when this is stopped
    return n
if __name__ == '__main__': print(apply(*sys.argv[1:2]), 'places changed')
