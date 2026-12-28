#!/usr/bin/env python3
# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Lift the sound engine's SPU code in merged form: the five plug-in packs of the
EBOOT (images 6-10) and their job manager (pm_B3523C4B17650EF8).

Whole functions with jumps inside instead of one C function per branch target,
and the registers of call-free loops in C locals (spu_localize.py --groups). The
mix has to fit one SPU lane: idle main menu, 17.3 % of its thread before, 13.7 %
with this and a core of its own (TM_SOUND_CORE). Run from the
repo root, after the ordinary lifts exist (docs/building.md), then rebuild.
Game-derived output: never commit it.
"""
import glob, os, re, subprocess, sys

LIFTER = next((p for p in ('ps3recomp/tools/spu_lifter.py',) if os.path.exists(p)), '../ps3recomp/tools/spu_lifter.py')      # inside in a download


def entries(path):
    """The registered entry points: merging must not change them."""
    return re.findall(r'^\s*\{ (0x[0-9A-F]+)u, ', open(path).read(), re.M)


jobs = [(e, os.path.splitext(os.path.basename(e))[0]) for i in range(6, 11)
        for e in glob.glob('meta/spu/spu_%04d_at_*.elf' % i)]
jobs += [(e, os.path.splitext(os.path.basename(e))[0]) for e in glob.glob('meta/jobs_elf/pm_B3523C4B17650EF8.elf')]
if len(jobs) != 6:
    sys.exit('expected 6 images, found %d (meta/spu, meta/jobs_elf)' % len(jobs))
for elf, name in jobs:
    out = 'src/spu_gen/' + name
    old = out + '/spu_recomp.c'
    before = entries(old) if os.path.exists(old) else None
    subprocess.run([sys.executable, LIFTER, '--auto-functions', elf, '--symbol-prefix', name + '_',
                    '--merge-chunks', '--merge-entries', '-o', out], check=True, stdout=subprocess.DEVNULL)
    after = entries(old)
    print('%s: %d entry points%s' % (name, len(after), '' if before in (None, after) else '  DIFFERENT FROM BEFORE'))
subprocess.run([sys.executable, 'tools/dev/spu_localize.py', '--groups'] +
               ['src/spu_gen/%s/spu_recomp.c' % name for _, name in jobs], check=True)
