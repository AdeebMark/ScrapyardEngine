#!/usr/bin/env python3
# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Keep SPU registers in C locals inside lifted SPU functions (speed).

The SPU lifter writes every register as ctx->gpr[N], a u128 union. clang gives
union accesses "may alias anything" TBAA, so after each register store it must
reload every other register, ctx->ls and the LS diagnostic gate from memory:
a hot post-FX loop becomes mostly loads and stores.

This pass rewrites each lifted function so the registers it uses live in
locals (sr_N), loaded once at entry. Locals never have their address taken, so
LS stores cannot alias them and clang keeps them in xmm registers.
ctx->gpr[] is brought back in step only where something else can see it:

  * before every exit (SPU_DIRECT, SPU_RET, SPU_RET_REG, return, stop, halt,
    end of function): the registers this function writes (TMW_OUT);
  * around every call that may run other SPU code or touch the context
    (direct/indirect function calls, spu_wrch / spu_rdch / spu_rchcnt):
    TMW_OUT before, then all registers this function uses reloaded (TMW_IN).

An earlier attempt flushed and reloaded every register at every call and
gained nothing; here the sets are per function, and clang drops the reloads
of registers that are dead afterwards.

The lifted sources are game-derived and gitignored: this only edits them in
place. Originals are copied to meta/spu_prelocal/<dir>/ first; --restore puts
them back. A re-lift drops the change (run this again).

  python tools/dev/spu_localize.py                 # all job_* and pm_* lifts
  python tools/dev/spu_localize.py job_DD7A...     # some directories
  python tools/dev/spu_localize.py --restore       # undo
  python tools/dev/spu_localize.py --groups <file> ...  # only the merged group
        functions (spu_lifter.py --merge-entries) of these files, no backup:
        lift_sound.py uses it
"""
import argparse
import os
import re
import shutil
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
GEN = os.path.join(ROOT, "src", "spu_gen")
BACKUP = os.path.join(ROOT, "meta", "spu_prelocal")
MARK = "/* tmw-localized: tools/dev/spu_localize.py */"

PRELUDE = MARK + r"""
#define TMW_DIRECT(c, p, f)  do { TMW_OUT SPU_DIRECT(c, p, f); } while (0)
#define TMW_RET(c)           do { TMW_OUT SPU_RET(c); } while (0)
#define TMW_RET_REG(c, n)    do { TMW_OUT SPU_RET_REG(c, n); } while (0)
"""

FUNC_START = re.compile(r"^(?:static __attribute__\(\(noinline\)\) )?void (\w+)\(spu_context\* ctx\) \{\s*$")
GPR = re.compile(r"ctx->gpr\[(\d+)\]")
GPR_WRITE = re.compile(r"ctx->gpr\[(\d+)\](?:\._\w+\[\d+\])? = (?!=)")
CALL = re.compile(r"\b(\w*spu_func_[0-9A-Fa-f]+|spu_indirect_branch)\(ctx\);")
STOP_RET = re.compile(r"\b(spu_stop|spu_halt)\(ctx\); return;")
RDCH_LINE = re.compile(r"^(\s*)(sr_\d+) = (.*\b(?:spu_rdch|spu_rchcnt)\(ctx,.*);\s*$")
WRCH_LINE = re.compile(r"^(\s*)(spu_wrch\(ctx,.*;)\s*$")


class Unsupported(Exception):
    pass


def transform_body(name, body):
    """body: the lines between the opening and closing brace of one function."""
    text = "\n".join(body)
    used = sorted({int(n) for n in GPR.findall(text)}, key=int)
    if not used:
        return None                      # nothing to localize
    written = sorted({int(n) for n in GPR_WRITE.findall(text)}, key=int)

    out = []
    for line in body:
        l = GPR.sub(lambda m: "sr_" + m.group(1), line)
        if "spu_rdch(ctx" in l or "spu_rchcnt(ctx" in l:
            m = RDCH_LINE.match(l)
            if not m:
                raise Unsupported(f"{name}: channel read in an unexpected form: {line.strip()}")
            l = f"{m.group(1)}TMW_OUT {{ u128 _tmw_t = {m.group(3)}; TMW_IN {m.group(2)} = _tmw_t; }}"
            out.append(l)
            continue
        if "spu_wrch(ctx" in l:
            m = WRCH_LINE.match(l)
            if not m or l.count("spu_wrch(") != 1:
                raise Unsupported(f"{name}: channel write in an unexpected form: {line.strip()}")
            out.append(f"{m.group(1)}TMW_OUT {m.group(2)} TMW_IN")
            continue
        # calls that run other SPU code: flush before, reload after the
        # drain/restore that follows them in the same block
        if CALL.search(l):
            if "spu_img_restore(ctx, _si);" not in l:
                raise Unsupported(f"{name}: call without the usual drain block: {line.strip()}")
            l = CALL.sub(lambda m: "TMW_OUT " + m.group(0), l)
            l = l.replace("spu_img_restore(ctx, _si);", "spu_img_restore(ctx, _si); TMW_IN")
        elif "spu_drain_call(ctx" in l:
            raise Unsupported(f"{name}: call not recognised: {line.strip()}")
        # exits
        l = STOP_RET.sub(lambda m: f"TMW_OUT {m.group(1)}(ctx); @@RET@@", l)
        l = re.sub(r"\breturn;", "do { TMW_OUT return; } while (0);", l)
        l = l.replace("@@RET@@", "return;")
        l = re.sub(r"\bSPU_DIRECT\(", "TMW_DIRECT(", l)
        l = re.sub(r"\bSPU_RET_REG\(", "TMW_RET_REG(", l)
        l = re.sub(r"\bSPU_RET\(", "TMW_RET(", l)
        out.append(l)

    if re.search(r"ctx->gpr", "\n".join(out)):
        raise Unsupported(f"{name}: ctx->gpr left over")

    decl = "        u128 " + ", ".join(f"sr_{n} = ctx->gpr[{n}]" for n in used) + ";"
    tmw_out = " ".join(f"ctx->gpr[{n}] = sr_{n};" for n in written)
    tmw_in = " ".join(f"sr_{n} = ctx->gpr[{n}];" for n in used)
    head = [f"#define TMW_OUT {tmw_out}", f"#define TMW_IN {tmw_in}"]
    return head, [decl] + out + ["        TMW_OUT"], ["#undef TMW_OUT", "#undef TMW_IN"]


def is_leaf_loop(body):
    """A loop, and nothing that makes the registers go back to memory inside:
    with calls or channel accesses the write-backs cost more than they save
    (sound mix, every group localized: 15.7 -> 23.3 % of its thread)."""
    seen = set()
    loop = False
    for l in body:
        if "spu_drain_call(" in l or "spu_wrch(" in l or "spu_rdch(" in l or "spu_rchcnt(" in l:
            return False
        t = l.strip()
        if t.startswith("loc_") and t.endswith(":"):
            seen.add(t[:-1])
        loop = loop or any(g in seen for g in re.findall(r"goto (loc_\w+);", l))
    return loop


def transform_file(path, groups_only=False):
    with open(path, encoding="utf-8") as f:
        lines = f.read().split("\n")
    if any(MARK in l for l in lines[:10]):
        return None
    res, i, nfunc, nloc = [], 0, 0, 0
    inserted = False
    while i < len(lines):
        line = lines[i]
        m = FUNC_START.match(line)
        if m and groups_only and "_spu_group_" not in m.group(1):
            m = None
        if not m:
            if not inserted and line.startswith("#include") and "spu_helpers.h" in line:
                res.append(line)
                res.extend(PRELUDE.rstrip("\n").split("\n"))
                inserted = True
            else:
                res.append(line)
            i += 1
            continue
        j = i + 1
        while j < len(lines) and lines[j] != "}":
            j += 1
        if j >= len(lines):
            raise Unsupported(f"{path}: no closing brace for {m.group(1)}")
        if groups_only and not is_leaf_loop(lines[i + 1:j]):
            res.extend(lines[i:j + 1])
            i = j + 1
            continue
        nfunc += 1
        t = transform_body(m.group(1), lines[i + 1:j])
        if t is None:
            res.extend(lines[i:j + 1])
        else:
            head, body, tail = t
            res.extend(head + [line] + body + ["}"] + tail)
            nloc += 1
        i = j + 1
    if not inserted:
        raise Unsupported(f"{path}: spu_helpers.h include not found")
    return "\n".join(res), nfunc, nloc


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("dirs", nargs="*", help="src/spu_gen subdirectories (default: job_* and pm_*)")
    ap.add_argument("--restore", action="store_true", help="put the originals back")
    ap.add_argument("--groups", action="store_true", help="the arguments are files; only their group functions")
    a = ap.parse_args()
    if a.groups:
        for path in a.dirs:
            r = transform_file(path, True)
            if r is None:
                print(f"{path}: already localized")
                continue
            with open(path, "w", encoding="utf-8", newline="\n") as f:
                f.write(r[0])
            print(f"{path}: {r[2]} group functions localized")
        return
    dirs = a.dirs or sorted(d for d in os.listdir(GEN) if d.startswith(("job_", "pm_")))
    for d in dirs:
        src = os.path.join(GEN, d, "spu_recomp.c")
        bak = os.path.join(BACKUP, d, "spu_recomp.c")
        if a.restore:
            if os.path.exists(bak):
                shutil.copy2(bak, src)
                print(f"{d}: restored")
            continue
        try:
            r = transform_file(src)
        except Unsupported as e:
            print(f"{d}: SKIPPED ({e})")
            continue
        if r is None:
            print(f"{d}: already localized")
            continue
        text, nfunc, nloc = r
        os.makedirs(os.path.dirname(bak), exist_ok=True)
        if not os.path.exists(bak):
            shutil.copy2(src, bak)
        with open(src, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
        print(f"{d}: {nloc}/{nfunc} functions localized")


if __name__ == "__main__":
    sys.exit(main())
