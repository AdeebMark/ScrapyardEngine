#!/usr/bin/env python3
# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""On Linux: the steps step_ppu and step_spu of tools/setup_game.py (translating the game code).      python3 tools/dev/linux/lift.py ppu|spu [jobs]
Needs input/EBOOT.elf and ../ps3recomp with our patch. The two parts do not depend on each other and may run at the same time."""
import hashlib, json, os, shutil, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..', '..')); os.chdir(ROOT); P = os.path.join(ROOT, '..', 'ps3recomp', 'tools'); E = 'input/EBOOT.elf'
def run(*c, out=None):
    r = subprocess.run([sys.executable, *c], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if r.returncode: sys.exit('%s: code %d\n%s' % (c[0], r.returncode, (r.stdout[-1500:] + r.stderr[-3000:]).decode('utf-8', 'replace')))
    if out: open(out, 'wb').write(r.stdout)
def tool(n, *a, **k): run(os.path.join(P, n), *a, **k)
def ppu(jobs):
    tool('elf_parser.py', E, '--imports', out='meta/imports.json'); tool('find_functions.py', E, '--output', 'meta/functions.json')
    run('tools/seed_gaps.py', '--region', 'uk'); tool('ppu_loader.py', E, '-o', 'meta/'); print('analysed', flush=True)
    new = 'src/recomp.new'; shutil.rmtree(new, ignore_errors=True)       # a stopped lift must not look like a finished one
    tool('ppu_lifter.py', E, '--functions', 'meta/functions.seeded.json', '--hle-stubs', 'meta/EBOOT.imports.json', '--toc', '0xF21968', '--code-end', '0xC7BD3C', '--chunk-lines', '300000', '--output', new, '-j', str(jobs))
    shutil.rmtree('src/recomp', ignore_errors=True); os.replace(new, 'src/recomp'); run('tools/post_lift.py', '--region', 'uk'); print('ppu done')
def spu(jobs):
    t = json.load(open('tools/spu_programs_uk.json')); elf = open(E, 'rb').read()
    for d in ('meta/spu', 'meta/jobs_elf', 'meta/jobs_bin'): shutil.rmtree(d, ignore_errors=True); os.makedirs(d)
    for q in t['programs']:
        b = elf[q['offset']:q['offset'] + q['size']]
        if hashlib.sha1(b).hexdigest() != q['sha1']: sys.exit('SPU program %s is not where it should be' % q['name'])
        open(('meta/spu/%s.elf' if q['kind'] == 'image' else 'meta/jobs_bin/%s.bin') % q['name'], 'wb').write(b)
    def lift(q):
        n = q['name']; e = 'meta/spu/%s.elf' % n
        if q['kind'] != 'image':
            base = '0xA00' if q['kind'] == 'pm' else '0x0'; e = 'meta/jobs_elf/%s.elf' % n
            tool('wrap_spu_elf.py', 'meta/jobs_bin/%s.bin' % n, '--entry', base, '--base', base, '--out', e)
        out = 'src/spu_gen/' + n; shutil.rmtree(out, ignore_errors=True); tool('spu_lifter.py', e, '--auto-functions', e, '--symbol-prefix', n + '_', '-o', out)
    os.makedirs('src/spu_gen', exist_ok=True)
    with ThreadPoolExecutor(jobs) as ex: list(ex.map(lift, t['programs']))
    print('programs lifted', flush=True); run('tools/dev/lift_sound.py'); run('tools/dev/spu_fastloop.py')
    tool('build_spu_workloads.py', '--images', 'meta/spu', '--lifted', 'src/spu_gen', '--out', 'src/spu_gen/spu_workloads.c', '--title', 'twistedmetal', '--constructor', '--skip-lift'); print('spu done')
{'ppu': ppu, 'spu': spu}[sys.argv[1]](int(sys.argv[2]) if len(sys.argv) > 2 else 6)
