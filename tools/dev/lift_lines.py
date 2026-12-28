# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Finds the line of lifted C++ (src/recomp) that belongs to an instruction address of the UK program.
The lifter writes one line an instruction, without addresses; calls (ctx->lr = 0x...) and labels (loc_...) name
theirs. Between two of them the lines are counted, and a place is only given where the count fits exactly.
    from lift_lines import Lift; Lift().find(0x8AEF4) -> (file, line index) or None"""
import glob, json, re, bisect
DEF = re.compile(r'^(?:extern "C" )?void func_([0-9A-F]{8})(_uk|_lifted)?\(ppu_context\* ctx\) \{'); LAB = re.compile(r'^\s*loc_([0-9A-F]{8}):'); CALL = re.compile(r'ctx->lr = 0x([0-9A-F]{8})')
class Lift:
    def __init__(s, recomp='src/recomp'):
        t = json.load(open('tools/region_uk.json'))['functions']; back = {k: v['uk'] for k, v in t.items() if v['uk']}
        s.text = {}; s.at = {}; s.known = {}
        for f in sorted(glob.glob(recomp + '/ppu_recomp_*.cpp')):
            s.text[f] = open(f, encoding='utf-8', errors='surrogateescape', newline='').read().split('\n')
            for i, l in enumerate(s.text[f]):
                m = l.startswith('void func_') and DEF.match(l)
                if m: s.at[int(m[1] if m[2] == '_uk' else back.get(m[1], m[1]), 16)] = (f, i)
        s.starts = sorted(s.at); s.ends = {int(f['start'], 16): int(f['end'], 16) for f in json.load(open('meta/functions.json'))}
    def lines(s, start):
        """[(address, line)] of a function: only what is certain."""
        f, i = s.at[start]; L = s.text[f]; marks = []; body = []; i += 1
        while not L[i].startswith('}'):
            t = L[i].strip()
            m = LAB.match(L[i])
            if m: marks.append((len(body), int(m[1], 16), 0)); t = L[i][m.end():].strip()
            if t and not t.startswith(('PPU_MM', 'uint64_t _cs_', '//', '/*', '#')) and t not in ('{', '}', ';'):
                body.append(i); c = CALL.search(t)
                if c: marks.append((len(body), int(c[1], 16), 1))
            i += 1
        end = s.ends.get(start)                              # the last stretch: up to the function's end
        if end: marks.append((len(body), end, 0))
        marks = [(0, start, 0)] + marks; out = {}
        for (n0, a0, _), (n1, a1, _) in zip(marks, marks[1:]):
            if a1 - a0 == 4 * (n1 - n0): out.update((a0 + 4 * k, body[n0 + k]) for k in range(n1 - n0))
        return f, out
    def find(s, a):
        k = bisect.bisect(s.starts, a) - 1
        while k >= 0 and s.starts[k] > a - 0x8000:
            f, m = s.lines(s.starts[k])
            if a in m: return f, m[a]
            k -= 1
            if k < bisect.bisect(s.starts, a) - 12: break
    def find_all(s, a):
        """Every copy: where code jumps into the middle of a function, the lifter writes its rest out a second time."""
        out = set()
        for b in s.starts[bisect.bisect(s.starts, a - 0x8000):bisect.bisect(s.starts, a)]:
            if b not in s.known: s.known[b] = s.lines(b)
            f, m = s.known[b]
            if a in m: out.add((f, m[a]))
        return sorted(out)
if __name__ == '__main__':
    import sys
    s = Lift()
    for a in sys.argv[1:]:
        r = s.find(int(a, 16)); print(a, r and (r[0], r[1] + 1, s.text[r[0]][r[1]].strip()[:150]))
