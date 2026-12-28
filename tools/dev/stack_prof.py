#!/usr/bin/env python3
# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Call-stack sampler for one thread of a running twistedmetal.exe (no PDB needed).

  python tools/dev/stack_prof.py --thread FUNC|TID [--pid N] [--seconds 9]
         [--min 3] [--depth 40] [--under FUNC]

sample_prof.py says which function runs; this one says who called it: it prints
the share of samples in which each function is somewhere on the stack
(inclusive), then the call tree down to branches of --min percent.
--thread takes a tid or part of a name sample_prof.py shows for the thread.
--under starts the tree at that function.
"""
import argparse, bisect, collections, ctypes, ctypes.wintypes as wt, os, re, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import sample_prof as sp

k32, dbg = sp.k32, ctypes.WinDLL("dbghelp", use_last_error=True)
U64 = ctypes.c_uint64


class ADDR(ctypes.Structure):
    _fields_ = [("off", U64), ("seg", wt.WORD), ("mode", wt.DWORD)]


class FRAME(ctypes.Structure):
    _fields_ = [("pc", ADDR), ("ret", ADDR), ("frame", ADDR), ("stack", ADDR), ("bstore", ADDR),
                ("table", ctypes.c_void_p), ("params", U64 * 4), ("far", wt.BOOL), ("virt", wt.BOOL),
                ("res", U64 * 3), ("kd", ctypes.c_byte * 256)]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--pid", type=int)
    ap.add_argument("--thread", required=True)
    ap.add_argument("--seconds", type=float, default=9)
    ap.add_argument("--min", type=float, default=3)
    ap.add_argument("--depth", type=int, default=40)
    ap.add_argument("--top", type=int, default=70)
    ap.add_argument("--under")
    a = ap.parse_args()
    pid = a.pid or sp.find_pid()
    rvas, names = sp.load_map(os.path.join(sp.ROOT, "build", "twistedmetal.map"))
    base, size = sp.exe_range(pid)
    proc = wt.HANDLE(k32.OpenProcess(0x0410, False, pid))
    dbg.SymSetOptions(0x4)                                   # deferred loads
    dbg.SymInitializeW(proc, None, True)
    buf = ctypes.create_string_buffer(1232 + 16)
    c = (ctypes.addressof(buf) + 15) & ~15

    def name(pc):
        if not base <= pc < base + size:
            return "<system>"
        n = names[bisect.bisect_right(rvas, pc - base) - 1]
        m = re.match(r"\?(func_[0-9A-F]{8})", n)
        return m.group(1) if m else re.sub(r"^\?([^@]+)@@.*", r"\1", n)[:60]

    def grab(h, walk):
        k32.SuspendThread(h)
        try:
            ctypes.memset(c, 0, 1232)
            ctypes.c_uint32.from_address(c + 0x30).value = 0x10000B
            if not k32.GetThreadContext(h, ctypes.c_void_p(c)):
                return []
            reg = lambda o: U64.from_address(c + o).value
            if not walk:
                return [reg(0xF8)]
            f = FRAME()
            f.pc.off, f.frame.off, f.stack.off = reg(0xF8), reg(0xA0), reg(0x98)
            f.pc.mode = f.frame.mode = f.stack.mode = 3
            out = []
            while len(out) < 200 and dbg.StackWalk64(
                    0x8664, proc, h, ctypes.byref(f), ctypes.c_void_p(c), None,
                    ctypes.cast(dbg.SymFunctionTableAccess64, ctypes.c_void_p),
                    ctypes.cast(dbg.SymGetModuleBase64, ctypes.c_void_p), None) and f.pc.off:
                out.append(f.pc.off)
            return out
        finally:
            k32.ResumeThread(h)

    hs = {t: wt.HANDLE(k32.OpenThread(sp.THREAD_ALL, False, t)) for t in sp.threads_of(pid)}
    if a.thread.isdigit():
        tid = int(a.thread)
    else:
        hits, end = collections.Counter(), time.time() + 2
        while time.time() < end:
            for t, h in hs.items():
                p = grab(h, False)
                if p and a.thread in name(p[0]):
                    hits[t] += 1
        if not hits:
            sys.exit("no thread runs " + a.thread)
        tid = hits.most_common(1)[0][0]
    incl, tree, total, end = collections.Counter(), collections.Counter(), 0, time.time() + a.seconds
    while time.time() < end:
        st = [name(p) for p in reversed(grab(hs[tid], True))]
        if not st:
            continue
        total += 1
        incl.update(set(st))
        if a.under:
            st = st[st.index(a.under):] if a.under in st else []
        path = []
        for s in st[:a.depth]:
            if path and path[-1] == s:
                continue
            path.append(s)
            tree[tuple(path)] += 1
    print(f"thread {tid}: {total} samples\n== on the stack (inclusive)")
    for n, k in incl.most_common(a.top):
        print(f"{100 * k / total:6.1f}%  {n}")
    print("== call tree")

    def show(path, ind):
        kids = [(k, p) for p, k in tree.items() if len(p) == len(path) + 1 and p[:len(path)] == path
                and 100 * k / total >= a.min]
        for k, p in sorted(kids, reverse=True):
            print(f"{100 * k / total:6.1f}% {' ' * ind}{p[-1]}")
            show(p, ind + 1)
    show((), 0)


if __name__ == "__main__":
    main()
