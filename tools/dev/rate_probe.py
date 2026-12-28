# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Counts how often the places of meta/rate_scan.txt run in a match (measuring build, not for playing).
rate_probe.py on     copies src/recomp to build/rate_recomp with a counter at each place -> meta/rate_sites.txt;
                     build with build_rate.bat (made in meta)
rate_probe.py show [share]   the places that ran in at least that share of the frames (default 0.5), from meta/rate_seen.txt"""
import glob, os, shutil, sys
sys.path.insert(0, 'tools/dev')
from lift_lines import Lift
if sys.argv[1] == 'on':
    os.makedirs('build/rate_recomp', exist_ok=True); L = Lift(); ids = []; smooth = []; touched = set()
    for l in open('meta/rate_scan.txt'):
        if l.split()[3] == 'smooth':
            f, i = L.find(int(l[:6], 16)); k = len(L.text[f][i]) - len(L.text[f][i].lstrip()); L.text[f][i] = L.text[f][i][:k] + 'tm_rate_value(%d, ctx->fpr[3], ctx->fpr[4]); ' % len(smooth) + L.text[f][i][k:]; smooth.append(l); touched.add(f); continue
        if "('r', 1)" in l or 'r/1+' in l or l.split()[3] in ('moment', 'reload', 'restart', 'until'): continue     # the stack; the timers
        r = L.find(int(l[:6], 16))
        if r: L.text[r[0]][r[1]] = L.text[r[0]][r[1]].replace('{', '{ tm_rate_seen(%d);' % len(ids), 1) if '{' in L.text[r[0]][r[1]] else L.text[r[0]][r[1]].replace('vm_write', 'tm_rate_seen(%d); vm_write' % len(ids), 1); ids.append(l); touched.add(r[0])
    if os.environ.get('RATE_FUNCS'):                                                 # e.g. 2C0000-360000: how often each function starts
        lo, hi = (int(v, 16) for v in os.environ['RATE_FUNCS'].split('-'))
        for at, (f, i) in L.at.items():
            if lo <= at < hi and len(ids) < 65536: L.text[f][i] += ' tm_rate_seen(%d);' % len(ids); ids.append('%06X function\n' % at); touched.add(f)
    open('meta/rate_sites.txt', 'w').writelines(ids); open('meta/rate_smooth.txt', 'w').writelines(smooth)
    for at in (int(a, 16) for a in os.environ.get('RATE_CHAINS', '').split()):        # who calls these functions
        f, i = L.at[at]; L.text[f][i] += ' tm_rate_chain(ctx, 0x%X);' % at; touched.add(f)
    for at, call in ((0x8ACD0, 'tm_rate_car'), (0x4DF010, 'tm_rate_frame'), (0x1EBD80, 'tm_rate_shot'), (0x1CC2B8, 'tm_rate_any'), (0x2AF3AC, 'tm_rate_row'), (0x1D9B1C, 'tm_rate_load')):      # the vehicles: src/rate_probe.cpp
        f, i = L.at[at]; L.text[f][i] += ' %s(ctx);' % call; touched.add(f)
    for f in glob.glob('src/recomp/*'):
        o = 'build/rate_recomp/' + os.path.basename(f); f = f.replace('/', os.sep)
        k = next((t for t in L.text if os.path.basename(t) == os.path.basename(f)), None)
        if k in touched:
            t = '\n'.join(L.text[k]); i = t.index('#include'); new = (t[:i] + 'struct ppu_context; extern "C" { void tm_rate_seen(int); void tm_rate_car(ppu_context*); void tm_rate_frame(ppu_context*); void tm_rate_shot(ppu_context*); void tm_rate_row(ppu_context*); void tm_rate_any(ppu_context*); void tm_rate_load(ppu_context*); void tm_rate_chain(ppu_context*, int); void tm_rate_value(int, double, double); }\n' + t[i:]).encode('utf-8', 'surrogateescape')
            if not os.path.exists(o) or open(o, 'rb').read() != new: open(o, 'wb').write(new)
        elif not os.path.exists(o) or os.path.getsize(o) != os.path.getsize(f): shutil.copy2(f, o)
    print(len(ids), 'places in', len(touched), 'files')
else:
    ids = open('meta/rate_sites.txt').read().split('\n'); low = float(sys.argv[2]) if len(sys.argv) > 2 else .5
    for l in open('meta/rate_seen.txt'):
        if l[0] == 'v': continue
        i, n, f, all_ = map(int, l.split())
        if all_ and f / all_ >= low: print('%5.2f of frames %6.1f a frame  %s' % (f / all_, n / max(1, f), ids[i]))
