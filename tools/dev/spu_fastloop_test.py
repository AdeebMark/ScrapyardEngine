#!/usr/bin/env python3
# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Check tools/dev/spu_fastloop.py: build each job with both forms of its blocks and
compare them on random data (spu_fastloop_test.c).

  python tools/dev/spu_fastloop_test.py [--time] [--avx2] [--rounds N] [job_...]
"""
import argparse, concurrent.futures as cf, os, re, subprocess, sys, tempfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
RT = os.path.join(ROOT, "..", "ps3recomp")
CL = r"C:\Program Files\LLVM\bin\clang.exe"
ap = argparse.ArgumentParser()
ap.add_argument("dirs", nargs="*")
ap.add_argument("--time", action="store_true")
ap.add_argument("--avx2", action="store_true")
ap.add_argument("--replay", action="store_true", help="recorded blocks in meta/spf_state (TM_SPF_RECORD)")
ap.add_argument("--rounds", type=int, default=200)
a = ap.parse_args()
tmp = tempfile.mkdtemp(prefix="spf_")
open(os.path.join(tmp, "spf_stubs.h"), "w").close()
isa = ["-mavx2", "-mfma"] if a.avx2 else ["-mavx2", "-mfma", "-mavx512f", "-mavx512vl", "-mavx512bw", "-mavx512dq", "-mavx512vbmi",
                                       "-mprefer-vector-width=256"]


def build(d):
    src = os.path.join(ROOT, "src", "spu_gen", d, "spu_recomp.c")
    if "tm-fastloop" not in open(src, encoding="utf-8").read(2000):
        return d, None, "not converted"
    exe = os.path.join(tmp, d + ".exe")
    cmd = [CL, "-O2", "-w", "-std=c17", "-DSPU_RZ_ALWAYS=1", "-DSPU_LS_NODIAG=1", "-ffp-contract=off", "-frounding-math", *isa,
           "-DJOB_SOURCE=\"%s\"" % src.replace("\\", "/"), "-I", tmp, "-I", os.path.join(ROOT, "src", "compat"),
           "-I", os.path.join(RT, "runtime", "spu"), "-I", os.path.join(RT, "include"), "-I", os.path.dirname(src),
           os.path.join(ROOT, "tools", "dev", "spu_fastloop_test.c"),
           os.path.join(ROOT, "tools", "dev", "spu_fastloop_stubs.c"), "-o", exe]
    r = subprocess.run(cmd, capture_output=True, text=True)
    return d, exe if r.returncode == 0 else None, r.stderr[-1500:]


def run(exe):
    return subprocess.run([exe, "time" if a.time else "check", str(a.rounds)], capture_output=True, text=True, timeout=600)


dirs = a.dirs or sorted(x for x in os.listdir(os.path.join(ROOT, "src", "spu_gen")) if x.startswith("job_") or x == "spu_0000_at_00D39700")
bad = 0
if a.replay:
    st = os.path.join(ROOT, "meta", "spf_state")
    exes = {d: e for d, e, _ in cf.ThreadPoolExecutor(6).map(build, dirs)}
    rows = {}
    for f in sorted(os.listdir(st)):
        m = re.fullmatch(r"(job_[0-9A-F]+|spu_0000_at_00D39700)_spu_func_([0-9A-F]{8})_\d+\.bin", f)
        if m and exes.get(m[1]) and (not a.dirs or m[1] in a.dirs):
            r = subprocess.run([exes[m[1]], "replay", os.path.join(st, f), m[2]], capture_output=True, text=True)
            v = [int(x) for x in r.stdout.split()]
            if len(v) == 5:
                rows.setdefault((m[1], m[2]), []).append(v)
            bad += r.returncode != 0
    for (d, n), v in sorted(rows.items()):
        p, redo, ex, fa, same = (sum(x[i] for x in v) for i in range(5))
        if ex / len(v) > (3000 if not a.dirs else 0):
            print("%s %s  %d calls  %5d passes, %4d redone  exact %8d  fast %8d cycles  x%.2f%s" % (
                d, n, len(v), p, redo, ex, fa, ex / max(fa, 1), "" if same == len(v) else "  DIFFERENT"))
    print("%d blocks, %d calls, %d failed" % (len(rows), sum(map(len, rows.values())), bad))
    sys.exit(bad != 0)
with cf.ThreadPoolExecutor(1 if a.time else 6) as ex:
    built = list(cf.ThreadPoolExecutor(6).map(build, dirs))
    for (d, exe, err), r in zip(built, ex.map(lambda b: run(b[1]) if b[1] else None, built)):
        if r is None:
            print(d + ":", err)
            bad += err != "not converted"
        else:
            print("%s:%s%s" % (d, "\n" if a.time else " ", r.stdout.rstrip() + (" exit %d" % r.returncode if r.returncode else "")))
            bad += r.returncode != 0
sys.exit(bad != 0)
