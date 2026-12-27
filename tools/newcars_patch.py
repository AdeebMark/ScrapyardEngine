"""Puts the places of the new cars (tools/newcars_places_uk.txt, src/newcars) into the lifted UK code: newcars_patch.py [recomp folder]
All must be found as they are expected, or nothing is changed. May be run again."""
import os, re, sys
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, os.path.join(HERE, 'dev'))
from lift_lines import Lift
OURS = re.compile(r'\{ void tm_newcars_\w+\(ppu_context\*\); tm_newcars_\w+\(ctx\); \} ')
def place(line, a, kind, arg):
    """The new line, or None when the old one is not what it should be."""
    if kind == 'call':
        if not re.search(r'ctx->lr = 0x0*%X\b' % (a + 4), line): return None
        k = len(line) - len(line.lstrip()); return line[:k] + '{ void %s(ppu_context*); %s(ctx); } ' % (arg[0], arg[0]) + line[k:]
    was, new = (int(x, 0) for x in arg)
    form = {'list': r'(int64_t b = \(int64_t\)\(?)(-?(?:0x[0-9A-Fa-f]+|\d+))(\)?;)', 'table': r'(\(uint64_t\)\(int64_t\)\()(-?(?:0x[0-9A-Fa-f]+|\d+))(\))'}[kind]
    m = re.findall(form, line)
    if len(m) != 1 or int(m[0][1], 0) not in (was, new): return None
    return re.sub(form, lambda q: q[1] + ('0x%X' % new if kind == 'list' else str(new)) + q[3], line)
def apply(recomp='src/recomp'):
    L = Lift(recomp); bad = []; copies = 0; before = {f: list(t) for f, t in L.text.items()}
    for f in L.text: L.text[f] = [OURS.sub('', l) if 'tm_newcars_' in l else l for l in L.text[f]]
    for l in open(os.path.join(HERE, 'newcars_places_uk.txt')):
        if l.startswith('#') or not l.strip(): continue
        a, kind, *arg = l.split(); all_at = L.find_all(int(a, 16))
        if not all_at: bad.append(a + ' (not there)')
        for f, i in all_at:
            new = place(L.text[f][i], int(a, 16), kind, arg); copies += 1
            if new is None: bad.append('%s (%s:%d %s)' % (a, os.path.basename(f), i + 1, L.text[f][i].strip()[:110]))
            else: L.text[f][i] = new
    if bad: raise SystemExit('newcars_patch: not what was expected at\n  ' + '\n  '.join(bad))
    n = 0
    for f in L.text:
        if L.text[f] == before[f]: continue
        n += sum(a != b for a, b in zip(L.text[f], before[f]))
        with open(f + '.new', 'w', encoding='utf-8', errors='surrogateescape', newline='') as o: o.write('\n'.join(L.text[f]))
        os.replace(f + '.new', f)                            # never half a file, also when this is stopped
    return n
if __name__ == '__main__': print(apply(*sys.argv[1:2]), 'places changed')
