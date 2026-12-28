#!/usr/bin/env python3
# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Lift every SPURS job the game dumped with SPU_DUMP_MISS (meta/spu_miss) that
is not lifted yet into src/spu_gen/job_<fp> (pm_<fp> for the policy module,
which runs at LS 0xA00). Run from the repo root, then rebuild: CMake registers
every lift it finds. Game-derived output: never commit it.
"""
import glob, os, re, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
PY = sys.executable
P = '../ps3recomp/tools'
PM = {'B3523C4B17650EF8'}          # policy modules run at LS 0xA00
def lift(path):
    fp = re.search(r'spujob_([0-9A-F]{16})_', path).group(1)
    kind, base = ('pm', '0xA00') if fp in PM else ('job', '0x0')
    elf = f'meta/jobs_elf/{kind}_{fp}.elf'
    out = f'src/spu_gen/{kind}_{fp}'
    r1 = subprocess.run([PY, f'{P}/wrap_spu_elf.py', path, '--entry', base, '--base', base, '--out', elf], capture_output=True, text=True)
    if r1.returncode: return fp, kind, 'wrap failed: ' + (r1.stderr or r1.stdout)[-300:]
    r2 = subprocess.run([PY, f'{P}/spu_lifter.py', elf, '--auto-functions', elf, '--symbol-prefix', f'{kind}_{fp}_', '-o', out], capture_output=True, text=True)
    if r2.returncode: return fp, kind, 'lift failed: ' + (r2.stderr or r2.stdout)[-300:]
    unsup = re.search(r'(\d+) unsupported', r2.stdout + r2.stderr)
    return fp, kind, f'ok ({unsup.group(1) if unsup else 0} unsupported)'
os.makedirs('meta/jobs_elf', exist_ok=True)
files = [f for f in sorted(glob.glob('meta/spu_miss/spujob_*.bin')) if not glob.glob('src/spu_gen/*_' + re.search(r'spujob_([0-9A-F]{16})_', f).group(1))]
with ThreadPoolExecutor(8) as ex:
    for fp, kind, res in ex.map(lift, files):
        print(f'{kind:3s} {fp}  {res}')
