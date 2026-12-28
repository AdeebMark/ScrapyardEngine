#!/usr/bin/env python3
# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Coarse function boundaries for a lifted SPURS job, so its loops stay local.

ps3recomp's find_spu_functions.py makes EVERY branch target a function start.
That is safe (no branch can land on an unknown symbol) but the lifter then
turns each loop iteration into a return to the trampoline dispatcher, which
made the 68 KB Edge geometry job cost ~14 ms per call (about 10 fps).

Here the seeds are only real entry points: the ELF entry, brsl/brasl call
targets, and the indirect targets find_spu_functions already detects
(link-register resumes, computed branches, jump tables, ila continuations,
Duff's devices, function-pointer tables). Then, until nothing changes, any
plain branch that leaves the function it sits in makes its target a start.
Branches inside one function become `goto`s in the lifted C.

Usage (from the repo root):
    python tools/dev/spu_job_functions.py <job.elf> --out <functions.json> --code-out <code.bin>
then
    python ../ps3recomp/tools/spu_lifter.py <code.bin> --base 0 --functions <functions.json>
        --symbol-prefix job_<FP>_ -o src/spu_gen/job_<FP>
"""
import argparse
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PS3RECOMP_TOOLS = os.path.normpath(os.path.join(HERE, "..", "..", "..", "ps3recomp", "tools"))
sys.path.insert(0, PS3RECOMP_TOOLS)

import find_spu_functions as fsf  # noqa: E402
from spu_disasm import disassemble_spu  # noqa: E402


def branch_target(ins):
    for t in (x.strip() for x in ins.operands.split(",")):
        if t.startswith("0x"):
            try:
                return int(t, 16)
            except ValueError:
                return None
    return None


def main():
    p = argparse.ArgumentParser(description=__doc__,
                                formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("elf")
    p.add_argument("--out", required=True)
    p.add_argument("--code-out", required=True)
    a = p.parse_args()

    buf = open(a.elf, "rb").read()
    elf = fsf.parse_elf(buf)
    code, base = fsf.text_image(buf, elf["phs"])
    insns = disassemble_spu(code, base_addr=base)
    by_addr = {i.addr: i for i in insns}
    lo, hi = base, base + len(code)

    def ok(t):
        return lo <= t < hi and (t & 3) == 0 and t in by_addr

    seeds = set()
    if lo <= elf["entry"] < hi:
        seeds.add(elf["entry"])
    seeds |= {t for t in fsf.collect_brsl_targets(insns) if ok(t)}
    indirect = (fsf.collect_link_register_targets(insns)
                | fsf.collect_computed_branch_targets(insns)
                | fsf.collect_jump_table_targets(insns, code, lo, hi)
                | fsf.collect_ila_continuation_targets(insns, lo, hi)
                | fsf.collect_duff_targets(insns, lo, hi)
                | fsf.collect_function_pointer_tables(buf, elf["phs"], lo, hi, by_addr))
    seeds |= {t for t in indirect if ok(t)}
    if not seeds:
        seeds.add(lo)

    calls = {"brsl", "brasl"}
    plain = [i for i in insns
             if i.mnemonic in fsf._BRANCH_MNEMONICS and i.mnemonic not in calls]
    no_fall = {"stop", "stopd", "iret", "br", "bra", "bi"}   # bi: return or indirect jump

    def extent(s, next_start):
        """End of the code reachable from s without leaving [s, next_start).
        find_spu_functions.find_end stops at the first br/return, which is
        where a loop ends, so it cut every loop body off its function."""
        seen, todo, far = set(), [s], s
        while todo:
            pc = todo.pop()
            while s <= pc < next_start and pc not in seen:
                ins = by_addr.get(pc)
                if ins is None:
                    break
                seen.add(pc)
                far = max(far, pc)
                mn = ins.mnemonic
                if mn in fsf._BRANCH_MNEMONICS and mn not in calls:
                    t = branch_target(ins)
                    if t is not None and s <= t < next_start:
                        todo.append(t)
                if mn in no_fall:
                    break
                pc += 4
        return far + 4

    while True:
        starts = sorted(seeds)
        funcs = []
        for k, s in enumerate(starts):
            nxt = starts[k + 1] if k + 1 < len(starts) else hi
            e = extent(s, nxt)
            if e > s:
                funcs.append((s, e))
        # Which function each instruction falls in.
        owner = {}
        for s, e in funcs:
            for x in range(s, e, 4):
                owner[x] = s
        added = 0
        for i in plain:
            f = owner.get(i.addr)
            if f is None:
                continue  # not inside any function: never lifted
            t = branch_target(i)
            if t is None or not ok(t):
                continue
            if owner.get(t) != f and t not in seeds:
                seeds.add(t)
                added += 1
        if not added:
            break

    with open(a.out, "w") as f:
        json.dump([{"start": s, "end": e} for s, e in funcs], f)
    with open(a.code_out, "wb") as f:
        f.write(code)
    cov = sum(e - s for s, e in funcs)
    print(f"{os.path.basename(a.elf)}: {len(funcs)} functions, "
          f"{cov:,}/{len(code):,} bytes covered")


if __name__ == "__main__":
    main()
