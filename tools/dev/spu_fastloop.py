#!/usr/bin/env python3
# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Faster hot blocks in the lifted SPU jobs (post-FX, Edge geometry).

Works on two shapes of lifted function: a loop whose body is one straight block, and
a straight block with several float operations (also when the lifter cut it into several
functions: they are put together first). For each, a second form is written:

  * registers in C locals, one per definition (clang keeps them in xmm registers);
  * float operations without a range test each: one test per pass over the block
    (src/compat/spu_fastloop.h). If it fails, the pass is undone (its local-store
    writes are put back) and done again by the original code, <name>_it;
  * ctx->gpr[] gets every register the loop writes when it ends; for some loops
    (LAST_PASS_AGAIN) by doing the last pass with the original code.

The result is bit for bit the same: tools/dev/spu_fastloop_test.py runs both forms of
every block on random registers and local store and compares everything.

The lifted sources are game-derived and gitignored: this edits them in place, the
original goes to meta/spu_prefast/<dir>/. A re-lift drops the change (run it again).

  python tools/dev/spu_fastloop.py               # all job_* lifts
  python tools/dev/spu_fastloop.py job_DD7A...   # some
  python tools/dev/spu_fastloop.py --restore
"""
import argparse, os, re, shutil, sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
GEN = os.path.join(ROOT, "src", "spu_gen")
BACKUP = os.path.join(ROOT, "meta", "spu_prefast")
IMAGES = {"spu_0000_at_00D39700"}      # SPURS task images: the antialiasing (MLAA)
MARK = "/* tm-fastloop: tools/dev/spu_fastloop.py */"
FUNC = re.compile(r"^void (\w+)\(spu_context\* ctx\) \{\s*$")
GPR = re.compile(r"ctx->gpr\[(\d+)\]")
ASSIGN = re.compile(r"^ctx->gpr\[(\d+)\] = (spu_\w+)\((.*)\);$")
WRITE = re.compile(r"^spu_ls_write128\(ctx, (.*), ctx->gpr\[(\d+)\]\);$")
LOOPIF = re.compile(r"^if \((ctx->gpr\[\d+\]\._u(?:32|16)\[\d+\] [=!]= 0)\) goto (loc_\w+);$")
ARITH = {"spu_fa", "spu_fs", "spu_fm", "spu_fma", "spu_fms", "spu_fnms"}
BAD = {"spu_rdch", "spu_rchcnt", "spu_link", "spu_halt", "spu_stop"}
# helpers that are pure functions of their operands: everything the lifter writes as
# "ctx->gpr[N] = spu_x(...)" except the channel reads and links above


# Loops with many passes over a short block: leaving the last pass to the original code beats
# holding every written register until the end of each pass (measured, --replay).
LAST_PASS_AGAIN = re.compile(r"job_80DD1F2B53F5F4B4_|job_2FB208EBA32116F3_spu_func_0000(1470|0970|0B40|0FD0)$")


def is_comment(t):
    return not t or re.fullmatch(r"/\*.*?\*/;?", t) is not None


def pure(t):
    if is_comment(t):
        return True
    m = ASSIGN.match(t)
    if m:
        rest = GPR.sub("", m[3])
        if m[2] == "spu_ls_read128":
            rest = rest.replace("ctx,", "", 1)
        return m[2] not in BAD and "ctx" not in rest and "spu_" not in rest and ";" not in rest
    return WRITE.match(t) is not None


def split(body):
    """-> (kind, pre, block, cond, post) or None"""
    text = [l.strip() for l in body]
    for i, t in enumerate(text):
        m = LOOPIF.match(t)
        if not m:
            continue
        lab = m[2] + ":"
        if lab in text[:i]:
            j = text.index(lab)
            if all(pure(x) for x in text[j + 1:i]) and sum(m[2] + ";" in x for x in text) == 1:
                return "loop", body[:j], text[j + 1:i], m[1], body[i + 1:]
    n = 0
    while n < len(text) and pure(text[n]):
        n += 1
    if sum(1 for t in text[:n] if (ASSIGN.match(t) or [0, 0, ""])[2] in ARITH) >= 6:
        return "line", [], text[:n], None, body[n:]
    return None


def steps(lines):
    """Every conditional jump gets SPF_AND: nothing in the game, a step limit in the test."""
    return [re.sub(r"^(\s*)if \((.*)\) goto (loc_\w+);$", r"\1if ((\2) SPF_AND) goto \3;", l) for l in lines]


COMPARE = {"spu_fcgt", "spu_fceq", "spu_fcmgt", "spu_fcmeq", "spu_ceq", "spu_cgt", "spu_clgt"}   # whole lanes of 0 or 1 bits
LOGIC = {"spu_and", "spu_or", "spu_xor", "spu_nor", "spu_nand", "spu_andc", "spu_orc", "spu_eqv"}


def moves_finite(op, al, finite, masks):
    """Does the result hold nothing but whole lanes of values that are in `finite`, and zeros?"""
    if op == "spu_selb":
        return al[0] in finite and al[1] in finite and al[2] in masks
    if op in ("spu_shlqbyi", "spu_rotqbyi", "spu_rotqmbyi"):
        return al[0] in finite and al[1].isdigit() and int(al[1]) % 4 == 0
    return op == "spu_ori" and al[0] in finite and al[1] == "0"


def convert(name, kind, pre, block, cond, post):
    block = [t for t in block if not is_comment(t)]
    keep_all = not LAST_PASS_AGAIN.match(name)
    # pass 1: definitions and how each is used
    cur, defs, uses, exposed, written = {}, [], {}, set(), []
    for k, t in enumerate(block):
        m = ASSIGN.match(t)
        for r in GPR.findall(m[3] if m else t):
            if r in cur:
                uses.setdefault(cur[r], []).append(m[2] if m else "store")
            else:
                exposed.add(r)
        if m:
            cur[m[1]] = k
            defs.append(k)
    final = dict(cur)
    if cond:
        for r in GPR.findall(cond):
            if r in final:
                uses.setdefault(final[r], []).append("cond")
            else:
                exposed.add(r)
    written = sorted(final, key=int)
    keep = {final[r] for r in written if kind == "line" or keep_all or r in exposed}
    floaty = ARITH | {"spu_fcgt"}

    def zero_free(k):
        return k not in keep and all(u in floaty for u in uses.get(k, []))
    # an operation read by another float operation needs no check of its own: worth it (one
    # read of the host's flags per pass) from a certain number on
    covered = {k for k in defs if any(u in ARITH for u in uses.get(k, []))}
    ar = [k for k in defs if ASSIGN.match(block[k])[2] in ARITH]
    sticky = len([k for k in ar if k in covered]) >= 16
    ctls = sorted({c for t in block for c in re.findall(r"spu_shufb\(.*, ctx->gpr\[(\d+)\]\);$", t)
                   if c not in final}, key=int) if kind == "loop" else []
    # pass 2: text
    cur, checked, masks, out, nw = {}, set(), set(), [], 0

    def reg(m):
        r = m[1]
        return cur.get(r, "sr_" + r)
    ops = 0
    for k, t in enumerate(block):
        m = ASSIGN.match(t)
        if not m:
            w = WRITE.match(t)
            out.append("spf_wr(ls, %s, %s, &und[%d]);" % (GPR.sub(reg, w[1]), reg([0, w[2]]), nw))
            nw += 1
            continue
        dst, op, args = m[1], m[2], GPR.sub(reg, m[3])
        v = "v%d_%d" % (int(dst), k)
        if op in ARITH:
            ops += 1
            e = "spf_%s%s(%s, %s)" % (op[4:], "_z" if zero_free(k) else "",
                                      "0" if sticky and k in covered else "&acc", args)
        elif op == "spu_ls_read128":
            e = "spf_rd(ls, %s)" % args.split(",", 1)[1].strip()
        elif op == "spu_fcgt":
            for x in {a.strip() for a in args.split(",")} - checked:      # not known to be finite: ask at the end
                out.append("acc = spf_acc(acc, spf_ps(%s));" % x)
                checked.add(x)
            e = "spf_fcgt(%s)" % args
        elif op == "spu_shufb" and args.rsplit(", sr_", 1)[-1] in ctls:
            e = "spf_shufb(%s, ctl_%s, plain)" % (args, args.rsplit(", sr_", 1)[-1])
        else:
            e = "%s(%s)" % (op, args)
        out.append("const u128 %s = %s;" % (v, e))
        al = [a.strip() for a in args.split(",")]
        if op in ARITH or moves_finite(op, al, checked, masks):
            checked.add(v)
        if op in COMPARE or op in LOGIC and all(a in masks for a in al):
            masks.add(v)
        cur[dst] = v
    ind = "            "
    it = ["SPF_COLD void %s_it(spu_context* ctx) {" % name] + ["        " + t for t in block] + ["}"]
    live = sorted(exposed, key=int)
    head = "void %s(spu_context* ctx) {" % name
    L = [head] + steps(pre)
    if ctls:            # the loop twice: with every fixed shufb control plain, and in general
        L = ["SPF_INLINE void %s_run(spu_context* ctx, const int plain) {" % name]
    L += ["        {", "        uint8_t* const ls = ctx->ls;", "        SPF_COUNT(%s)" % name]
    if live:
        L.append("        u128 " + ", ".join("sr_%s = ctx->gpr[%s]" % (r, r) for r in live) + ";")
    L += ["        const spf_ctl ctl_%s = spf_ready(sr_%s);" % (c, c) for c in ctls]
    if sticky:
        L.append("        spf_clear();")
    if nw:
        L.append("        spf_undo und[%d];" % nw)
    undo = "spf_rollback(ls, und, %d); " % nw if nw else ""
    if kind == "loop":
        carried = [r for r in live if r in final]
        flush = " ".join("ctx->gpr[%s] = sr_%s;" % (r, r) for r in carried)
        load = " ".join("sr_%s = ctx->gpr[%s];" % (r, r) for r in carried)
        L += ["        for (;;) {", ind + "__m128i acc = _mm_setzero_si128();", ind + "const int more = 1 SPF_AND;"]
        L += [ind + t for t in out]
        if keep_all:
            L += [ind + "if (__builtin_expect(!(%s) || !more, 0) && !(spf_bad(acc)%s)) {" % (
                      GPR.sub(reg, cond), " || spf_over(acc)" if sticky else ""),
                  ind + "    " + " ".join("ctx->gpr[%s] = %s;" % (r, cur[r]) for r in written) + " break; }"]
        L += [ind + "if (__builtin_expect(!(%s) || !more || spf_bad(acc)%s, 0)) {" % (
            GPR.sub(reg, cond), " || spf_over(acc)" if sticky else ""),
              ind + "    " + undo + flush,
              ind + "    %s_it(ctx); SPF_REDO" % name,
              ind + "    if (!(%s) || !more) break;" % cond,
              ind + "    " + load + (" spf_clear();" if sticky else "") + " continue;",
              ind + "}"]
        L += [ind + "sr_%s = %s;" % (r, cur[r]) for r in carried]
        L += ["        }"]
    else:
        L += [ind + "__m128i acc = _mm_setzero_si128();"] + [ind + t for t in out]
        L += [ind + "if (__builtin_expect(spf_bad(acc)%s, 0)) { %s%s_it(ctx); }" % (
            " || spf_over(acc)" if sticky else "", undo, name),
              ind + "else { " + " ".join("ctx->gpr[%s] = %s;" % (r, cur[r]) for r in written) + " }"]
    L += ["        }"]
    if ctls:
        L += ["}", head] + steps(pre)
        L += ["        if (%s) %s_run(ctx, 1); else %s_run(ctx, 0);" % (
            " && ".join("spf_plain(ctx->gpr[%s])" % c for c in ctls), name, name)]
    L += steps(post) + ["}"]
    return it + L


TAIL = re.compile(r"^\{ SPU_DIRECT\(ctx, 0x[0-9A-F]+, (\w+)\); \}$")
BACK = r"^\s*if \((ctx->gpr\[\d+\]\._u32\[0\] [=!]= 0)\) \{ SPU_DIRECT\(ctx, 0x[0-9A-F]+, %s\); \}$"


def chain(name, body, funcs):
    """A straight block that goes on in the next function: the next one's text after it, up to
    a jump back to the start (which makes it a loop) or the first other branch."""
    body, seen = list(body), {name}
    while len(body) < 700:
        text = [l.strip() for l in body]
        m = TAIL.match(text[-1]) if text else None
        if not m or m[1] in seen or m[1] not in funcs or not all(pure(t) for t in text[:-1]):
            break
        nxt = funcs[m[1]]
        if any(l.startswith("loc_") for l in nxt):
            break
        seen.add(m[1])
        body = body[:-1] + nxt
    for i, l in enumerate(body):
        m = re.match(BACK % name, l)
        if m and all(pure(t.strip()) for t in body[:i]):
            lab = "loc_ring"
            return [lab + ":"] + body[:i] + ["        if (%s) goto %s;" % (m[1], lab)] + body[i + 1:]
    return body


def transform(src):
    lines, res, names, i = src.split("\n"), [], [], 0
    funcs = {}
    for k, l in enumerate(lines):
        if FUNC.match(l):
            funcs[FUNC.match(l)[1]] = lines[k + 1:lines.index("}", k)]
    while i < len(lines):
        m = FUNC.match(lines[i])
        if lines[i].startswith("#include") and "spu_helpers.h" in lines[i]:
            res += [lines[i], MARK, '#include "../../compat/spu_fastloop.h"',
                    "#ifndef SPF_TEST", "#ifdef SPF_RECORD",
                    "#define SPF_COUNT(n) { static int seen, left = 6; if (left > 0 && (++seen & 127) == 0) spf_record(#n, ctx, &seen, &left); }",
                    "#else", "#define SPF_COUNT(n)", "#endif", "#define SPF_AND", "#define SPF_REDO", "#endif"]
            i += 1
            continue
        if not m:
            res.append(lines[i]); i += 1
            continue
        j = i + 1
        while lines[j] != "}":
            j += 1
        body = lines[i + 1:j]
        s = split(body)
        if not s or s[0] == "line":
            body = chain(m[1], body, funcs)
            s = split(body)
        if s:
            names.append((m[1], s[0]))
            res += ["#if SPF_ON"] + convert(m[1], *s)
            res += ["#endif", "#if !SPF_ON || defined(SPF_TEST)", "#if SPF_ON",
                    "void %s_exact(spu_context* ctx) {" % m[1], "#else", lines[i], "#endif"]
            res += steps(body) + ["}", "#endif"]
        else:
            res += steps(lines[i:j + 1])
        i = j + 1
    if names:
        res += ["#ifdef SPF_TEST", "const spf_case spf_cases[] = {"]
        res += ['    { "%s", %s, %s_exact, %d },' % (n[-8:], n, n, k == "loop") for n, k in names]
        res += ["    { 0, 0, 0, 0 } };", "#endif", ""]
    return "\n".join(res), names


# The geometry job's triangle test: not another form of the lifted loop but one of our own, eight
# triangles at a time (src/compat/spu_edge.h). The lifted pass stays as ..._lifted for what that hands back.
EDGE = "job_36DBDE8DC251D8C4"


def edge(text):
    f = EDGE + "_spu_func_0000"
    head = "void %sB54C(spu_context* ctx) {\n" % f
    inc = '#include "../../compat/spu_fastloop.h"\n'
    if text.count(head) != 1 or text.count(inc) != 1:
        raise SystemExit("%s: the triangle test is not where it was" % EDGE)
    at = text.index(head)
    end = text.index("\n}\n", at) + 3
    ours = """#ifdef SPF_ON
void {f}B54C(spu_context* ctx) {{
        switch (tm_edge_on() ? tm_edge_passes(ctx) : EDGE_PASS) {{
        case EDGE_NEXT_INDICES: SPU_DIRECT(ctx, 0xBDD8, {f}BDD8);
        case EDGE_DONE: SPU_DIRECT(ctx, 0xC0F8, {f}C0F8);
        default: __attribute__((musttail)) return {f}B54C_lifted(ctx);
        }}
}}
#endif
""".format(f=f)
    lifted = "#ifdef SPF_ON\nvoid %sB54C_lifted(spu_context* ctx) {\n#else\n%s#endif\n" % (f, head) + text[at + len(head):end]
    text = text[:at] + lifted + ours + text[end:]
    return text.replace(inc, inc + '#include "../../compat/spu_edge.h"\n', 1)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("dirs", nargs="*")
    ap.add_argument("--restore", action="store_true")
    a = ap.parse_args()
    total = [0, 0]
    for d in a.dirs or sorted(x for x in os.listdir(GEN) if x.startswith("job_") or x in IMAGES):
        src, bak = (os.path.join(b, d, "spu_recomp.c") for b in (GEN, BACKUP))
        text = open(src, encoding="utf-8").read()
        if a.restore:
            if os.path.exists(bak) and MARK in text:
                shutil.copyfile(bak, src)
                print(d, "restored")
            continue
        if MARK in text:                       # done before: start again from the original
            text = open(bak, encoding="utf-8").read()
        else:
            os.makedirs(os.path.dirname(bak), exist_ok=True)
            shutil.copyfile(src, bak)
        new, names = transform(text)
        if d == EDGE and names:
            new = edge(new)
        with open(src, "w", encoding="utf-8", newline="\n") as f:
            f.write(new if names else text)
        nl = sum(k == "loop" for _, k in names)
        total[0] += nl; total[1] += len(names) - nl
        print("%s: %d loops, %d straight blocks" % (d, nl, len(names) - nl))
    if not a.restore:
        print("total: %d loops, %d straight blocks" % tuple(total))


if __name__ == "__main__":
    sys.exit(main())
