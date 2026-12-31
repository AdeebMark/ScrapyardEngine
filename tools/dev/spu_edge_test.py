#!/usr/bin/env python3
# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Our triangle test of the geometry job (src/compat/spu_edge.h) against the lifted code, on made-up models:
the local store, where the code goes on and every register that is read afterwards must be the same.
Which registers those are is worked out from the job's own code (live registers at each way out of the loop).

  python tools/dev/spu_edge_test.py <raw job binary, e.g. meta/spu_relift/36DBDE8DC251D8C4.bin> [--rounds N] [--avx2]
"""
import argparse, os, re, subprocess, sys, tempfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
RT = os.path.join(ROOT, "..", "ps3recomp")
FIRST, LAST, ENDS = 0xB54C, 0xBDD8, (0xC3A0, 0xC0F8, 0xBDD8, 0xC940)


def live_registers(raw):
    ins = {}
    for l in subprocess.run([sys.executable, os.path.join(RT, "tools", "spu_disasm.py"), raw], capture_output=True, text=True, check=True).stdout.split("\n"):
        m = re.match(r"([0-9A-F]{8}):\s+[0-9A-F]{8}\s+(\S+)\s*(.*)", l)
        if m:
            ins[int(m[1], 16)] = (m[2], m[3].strip())

    def info(a):                                  # written, read, where it can go on
        op, arg = ins[a]
        r = [int(x) for x in re.findall(r"\$r(\d+)", arg)]
        t = re.search(r"0x([0-9A-Fa-f]+)\s*$", arg)
        if op in ("nop", "lnop", "hbr", "hbra", "hbrr", "hbrp", "dsync", "sync", "stop"): return set(), set(), [a + 4]
        if op in ("br", "bra"): return set(), set(), [int(t[1], 16)]
        if op in ("brz", "brnz", "brhz", "brhnz"): return set(), set(r), [int(t[1], 16), a + 4]
        if op in ("brsl", "brasl"): return set(r[:1]), set(), [int(t[1], 16), a + 4]
        if op == "bisl": return {0}, {1, 3, 4, 126} | set(r[1:]), [a + 4]
        if op == "bi": return set(), set(r), []
        if op in ("biz", "binz", "bihz", "bihnz"): return set(), set(r), [a + 4]
        # a function that keeps a register of its caller on its stack (80 and up, by the ABI) does not use it: it gives it back
        if op == "stqd" and r[0] >= 80 and re.search(r", -0x[0-9A-F]+\(\$r1\)$", arg, re.I): return set(), {1}, [a + 4]
        if op in ("stqd", "stqx", "stqa", "stqr", "wrch", "heqi", "hgti", "heq", "hgt", "hlgt", "hlgti"): return set(), set(r), [a + 4]
        if op == "iohl": return set(r), set(r), [a + 4]
        if op in ("addx", "sfx", "cgx", "bgx"): return set(r[:1]), set(r), [a + 4]
        return set(r[:1]), set(r[1:]), [a + 4]
    I = {a: info(a) for a in ins}
    live = {a: set() for a in ins}
    change = True
    while change:
        change = False
        for a in sorted(ins, reverse=True):
            d, u, s = I[a]
            n = u | (set().union(*[live.get(x, set()) for x in s]) - d if s else set())
            if n != live[a]:
                live[a] = n
                change = True
    return {e: sorted(live[e]) for e in ENDS}


ap = argparse.ArgumentParser()
ap.add_argument("raw")
ap.add_argument("--rounds", type=int, default=200000)
ap.add_argument("--avx2", action="store_true")
a = ap.parse_args()
live = live_registers(a.raw)
print("; ".join("%X reads %s" % (e, " ".join(map(str, v))) for e, v in live.items()))
tmp = tempfile.mkdtemp(prefix="edge_")
src = os.path.join(ROOT, "src", "spu_gen", "job_36DBDE8DC251D8C4", "spu_recomp.c")
exe = os.path.join(tmp, "edge.exe")
isa = ["-mavx2", "-mfma"] + ([] if a.avx2 else ["-mavx512f", "-mavx512vl", "-mavx512bw", "-mavx512dq", "-mavx512vbmi", "-mprefer-vector-width=256"])
r = subprocess.run([r"C:\Program Files\LLVM\bin\clang.exe", "-O2", "-w", "-std=c17", "-DSPU_RZ_ALWAYS=1", "-DSPU_LS_NODIAG=1", "-ffp-contract=off", *isa,
                    '-DJOB_SOURCE="%s"' % src.replace("\\", "/"), *["-DLIVE_%X=%s" % (e, ",".join(map(str, v))) for e, v in live.items()],
                    "-I", os.path.join(ROOT, "src", "compat"), "-I", os.path.join(RT, "runtime", "spu"), "-I", os.path.join(RT, "include"), "-I", os.path.dirname(src),
                    os.path.join(ROOT, "tools", "dev", "spu_edge_test.c"), os.path.join(ROOT, "tools", "dev", "spu_fastloop_stubs.c"), "-o", exe], capture_output=True, text=True)
if r.returncode:
    sys.exit(r.stderr[-3000:])
sys.exit(subprocess.run([exe, a.raw, str(a.rounds)]).returncode)
