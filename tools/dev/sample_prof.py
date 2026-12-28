#!/usr/bin/env python3
# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Sampling profiler for a running twistedmetal.exe (Windows, no PDB needed).

Every few ms it suspends each thread of the process, reads RIP, resumes it,
and maps the address to a function through the linker map
(build/twistedmetal.map). Prints the hottest functions overall, per thread
(by thread description when the runtime set one), and the samples outside
the exe (system DLLs: waits, CRT, driver).

  python tools/dev/sample_prof.py [--seconds 20] [--interval 2] [--top 40]
         [--pid N] [--addr FUNC]   # --addr: per-address histogram of FUNC
         [--thread TEXT]           # only the thread whose samples hit a function
                                   # containing TEXT (or tid N): self time, and
                                   # system-DLL time charged to the exe caller
"""
import argparse
import bisect
import collections
import ctypes
import ctypes.wintypes as wt
import os
import re
import sys
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
k32 = ctypes.WinDLL("kernel32", use_last_error=True)
psapi = ctypes.WinDLL("psapi", use_last_error=True)

TH32CS_SNAPTHREAD, TH32CS_SNAPPROCESS = 0x4, 0x2
THREAD_ALL = 0x0002 | 0x0008 | 0x0010 | 0x0040 | 0x0800   # suspend, get ctx, query, query limited
CONTEXT_CONTROL = 0x100001


class THREADENTRY32(ctypes.Structure):
    _fields_ = [("dwSize", wt.DWORD), ("cntUsage", wt.DWORD), ("th32ThreadID", wt.DWORD),
                ("th32OwnerProcessID", wt.DWORD), ("tpBasePri", wt.LONG),
                ("tpDeltaPri", wt.LONG), ("dwFlags", wt.DWORD)]


class PROCESSENTRY32W(ctypes.Structure):
    _fields_ = [("dwSize", wt.DWORD), ("cntUsage", wt.DWORD), ("th32ProcessID", wt.DWORD),
                ("th32DefaultHeapID", ctypes.c_size_t), ("th32ModuleID", wt.DWORD),
                ("cntThreads", wt.DWORD), ("th32ParentProcessID", wt.DWORD),
                ("pcPriClassBase", wt.LONG), ("dwFlags", wt.DWORD),
                ("szExeFile", wt.WCHAR * 260)]


k32.CreateToolhelp32Snapshot.restype = wt.HANDLE
k32.OpenThread.restype = wt.HANDLE
k32.OpenProcess.restype = wt.HANDLE


def find_pid(name="twistedmetal.exe"):
    snap = k32.CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0)
    pe = PROCESSENTRY32W(); pe.dwSize = ctypes.sizeof(pe)
    ok = k32.Process32FirstW(snap, ctypes.byref(pe))
    while ok:
        if pe.szExeFile.lower() == name:
            k32.CloseHandle(snap); return pe.th32ProcessID
        ok = k32.Process32NextW(snap, ctypes.byref(pe))
    k32.CloseHandle(snap)
    return None


def threads_of(pid):
    snap = k32.CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0)
    te = THREADENTRY32(); te.dwSize = ctypes.sizeof(te)
    out, ok = [], k32.Thread32First(snap, ctypes.byref(te))
    while ok:
        if te.th32OwnerProcessID == pid:
            out.append(te.th32ThreadID)
        ok = k32.Thread32Next(snap, ctypes.byref(te))
    k32.CloseHandle(snap)
    return out


def exe_range(pid):
    h = k32.OpenProcess(0x0410, False, pid)
    mods = (ctypes.c_void_p * 1)(); need = wt.DWORD()
    psapi.EnumProcessModulesEx(h, mods, ctypes.sizeof(mods), ctypes.byref(need), 3)
    class MI(ctypes.Structure):
        _fields_ = [("base", ctypes.c_void_p), ("size", wt.DWORD), ("entry", ctypes.c_void_p)]
    mi = MI()
    psapi.GetModuleInformation(h, ctypes.c_void_p(mods[0]), ctypes.byref(mi), ctypes.sizeof(mi))
    k32.CloseHandle(h)
    return mi.base, mi.size


def module_ranges(pid):
    """[(base, end, name)] of every module, for samples outside the exe."""
    h = k32.OpenProcess(0x0410, False, pid)
    mods = (ctypes.c_void_p * 1024)(); need = wt.DWORD()
    psapi.EnumProcessModulesEx(h, mods, ctypes.sizeof(mods), ctypes.byref(need), 3)
    class MI(ctypes.Structure):
        _fields_ = [("base", ctypes.c_void_p), ("size", wt.DWORD), ("entry", ctypes.c_void_p)]
    out = []
    for i in range(need.value // ctypes.sizeof(ctypes.c_void_p)):
        mi = MI(); nm = ctypes.create_unicode_buffer(260)
        psapi.GetModuleInformation(h, ctypes.c_void_p(mods[i]), ctypes.byref(mi), ctypes.sizeof(mi))
        psapi.GetModuleBaseNameW(h, ctypes.c_void_p(mods[i]), nm, 260)
        out.append((mi.base, mi.base + mi.size, nm.value))
    k32.CloseHandle(h)
    return sorted(out)


def exports_of(path):
    """{rva: name} from a DLL's export table (to name hot system functions)."""
    try:
        import struct
        d = open(path, "rb").read()
        pe = struct.unpack_from("<I", d, 0x3C)[0]
        opt = pe + 24
        magic = struct.unpack_from("<H", d, opt)[0]
        ddir = opt + (112 if magic == 0x20B else 96)
        exp_rva, _ = struct.unpack_from("<II", d, ddir)
        nsec = struct.unpack_from("<H", d, pe + 6)[0]
        sopt = struct.unpack_from("<H", d, pe + 20)[0]
        secs = []
        for i in range(nsec):
            o = opt + sopt + 40 * i
            vsz, va, rsz, raw = struct.unpack_from("<IIII", d, o + 8)
            secs.append((va, max(vsz, rsz), raw))
        def off(rva):
            for va, sz, raw in secs:
                if va <= rva < va + sz:
                    return rva - va + raw
            return None
        e = off(exp_rva)
        nfun, nnames, afun, aname, aord = struct.unpack_from("<IIIII", d, e + 20)
        funcs = struct.unpack_from(f"<{nfun}I", d, off(afun))
        names = struct.unpack_from(f"<{nnames}I", d, off(aname))
        ords = struct.unpack_from(f"<{nnames}H", d, off(aord))
        res = {}
        for n, o in zip(names, ords):
            s = d[off(n):d.index(b"\0", off(n))].decode(errors="replace")
            res[funcs[o]] = s
        return res
    except Exception:
        return {}


def load_map(path):
    rvas, names = [], []
    pat = re.compile(r"^\s*[0-9a-f]{4}:[0-9a-f]{8}\s+(\S+)\s+([0-9a-f]{16})\s")
    base = 0x140000000
    with open(path, errors="replace") as f:
        for line in f:
            m = pat.match(line)
            if m:
                rvas.append(int(m.group(2), 16) - base); names.append(m.group(1))
    order = sorted(range(len(rvas)), key=rvas.__getitem__)
    return [rvas[i] for i in order], [names[i] for i in order]


def text_end(path):
    """RVA of the end of the code section, from the map's segment table."""
    end, pat = 0, re.compile(r"^\s*0001:([0-9a-f]{8})\s+([0-9a-f]+)H\s")
    with open(path, errors="replace") as f:
        for line in f:
            m = pat.match(line)
            if m:
                end = max(end, int(m.group(1), 16) + int(m.group(2), 16))
            elif "Publics by Value" in line:
                break
    return 0x1000 + end


def short(n):
    n = re.sub(r"^(job|pm)_([0-9A-F]{16})_spu_func_([0-9A-F]+)$", r"\1_\2:\3", n)
    return n[:90]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--pid", type=int)
    ap.add_argument("--seconds", type=float, default=20)
    ap.add_argument("--interval", type=float, default=2, help="ms between rounds")
    ap.add_argument("--top", type=int, default=40)
    ap.add_argument("--addr", help="print an address histogram of this function")
    ap.add_argument("--thread", help="focus on one thread: a tid, or part of a function name it runs")
    ap.add_argument("--map", default=os.path.join(ROOT, "build", "twistedmetal.map"))
    a = ap.parse_args()
    pid = a.pid or find_pid()
    if not pid:
        sys.exit("twistedmetal.exe is not running")
    rvas, names = load_map(a.map)
    code_end = text_end(a.map)
    base, size = exe_range(pid)
    mods = module_ranges(pid)
    mod_bases = [m[0] for m in mods]
    outside = collections.Counter()
    hproc = k32.OpenProcess(0x0410, False, pid)
    k32.ReadProcessMemory.argtypes = [wt.HANDLE, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t, ctypes.c_void_p]
    stk = (ctypes.c_uint64 * 512)()
    charged = collections.defaultdict(collections.Counter)

    def exe_caller(rsp):
        """First stack word that looks like a return address into the exe."""
        n = 512
        while n >= 64:
            if k32.ReadProcessMemory(hproc, rsp, stk, n * 8, None):
                for v in stk[:n]:
                    if base <= v < base + size:
                        q = v - base
                        k = bisect.bisect_right(rvas, q) - 1
                        if k >= 0 and names[k][:2] not in ("__", "??") and q - rvas[k] < 0x40000 and q < code_end:
                            return names[k]
                return "?"
            n //= 2
        return "?"

    ctx_buf = ctypes.create_string_buffer(1232 + 16)
    caddr = (ctypes.addressof(ctx_buf) + 15) & ~15
    handles, desc = {}, {}
    per_func, per_thread, per_addr = collections.Counter(), collections.defaultdict(collections.Counter), collections.Counter()
    total = 0
    t_end = time.time() + a.seconds
    rounds = 0
    while time.time() < t_end:
        if rounds % 200 == 0:
            for tid in threads_of(pid):
                if tid not in handles:
                    h = k32.OpenThread(THREAD_ALL, False, tid)
                    if h:
                        handles[tid] = h
                        p = ctypes.c_wchar_p()
                        try:
                            if k32.GetThreadDescription(wt.HANDLE(h), ctypes.byref(p)) >= 0 and p.value:
                                desc[tid] = p.value
                        except Exception:
                            pass
        rounds += 1
        for tid, h in list(handles.items()):
            if a.thread and a.thread.isdigit() and int(a.thread) != tid:
                continue
            if k32.SuspendThread(wt.HANDLE(h)) == 0xFFFFFFFF:
                del handles[tid]; continue
            ctypes.memset(caddr, 0, 1232)
            ctypes.c_uint32.from_address(caddr + 0x30).value = CONTEXT_CONTROL
            ok = k32.GetThreadContext(wt.HANDLE(h), ctypes.c_void_p(caddr))
            rip = ctypes.c_uint64.from_address(caddr + 0xF8).value if ok else 0
            caller = None
            if ok and a.thread and not (base <= rip < base + size) and (not a.thread.isdigit() or int(a.thread) == tid):
                caller = exe_caller(ctypes.c_uint64.from_address(caddr + 0x98).value)
            k32.ResumeThread(wt.HANDLE(h))
            if not ok:
                continue
            total += 1
            if base <= rip < base + size:
                rva = rip - base
                i = bisect.bisect_right(rvas, rva) - 1
                fn = names[i] if i >= 0 else "?"
                if a.addr and fn == a.addr:
                    per_addr[rva - rvas[i]] += 1
            else:
                fn = "<outside exe>"
                j = bisect.bisect_right(mod_bases, rip) - 1
                if caller:
                    charged[tid][(caller, mods[j][2] if j >= 0 and rip < mods[j][1] else "?",
                                  rip - mods[j][0] if j >= 0 else 0)] += 1
                if j >= 0 and rip < mods[j][1]:
                    outside[(mods[j][2], rip - mods[j][0])] += 1
                else:
                    outside[("?", rip)] += 1
            per_func[fn] += 1
            per_thread[tid][fn] += 1
        time.sleep(a.interval / 1000.0)

    print(f"{total} samples, {rounds} rounds, {len(handles)} threads")
    print("\n== hottest functions (all threads)")
    for fn, n in per_func.most_common(a.top):
        print(f"{100.0 * n / total:6.2f}%  {short(fn)}")
    print("\n== outside the exe, by module function (nearest export)")
    sysdir = os.path.join(os.environ.get("SystemRoot", r"C:\Windows"), "System32")
    exp_cache, agg = {}, collections.Counter()
    for (mod, off), n in outside.items():
        if mod not in exp_cache:
            e = exports_of(os.path.join(sysdir, mod))
            exp_cache[mod] = (sorted(e), e)
        keys, e = exp_cache[mod]
        k = bisect.bisect_right(keys, off) - 1
        agg[f"{mod}!{e[keys[k]] if k >= 0 else hex(off)}"] += n
    for name, n in agg.most_common(25):
        print(f"{100.0 * n / total:6.2f}%  {name}")
    print("\n== per thread (busy = samples in the exe)")
    rows = []
    for tid, c in per_thread.items():
        t = sum(c.values()); busy = t - c["<outside exe>"]
        rows.append((busy, tid, t, c))
    for busy, tid, t, c in sorted(rows, reverse=True)[:24]:
        top = ", ".join(f"{short(f)} {100.0 * n / t:.0f}%" for f, n in c.most_common(4) if f != "<outside exe>")
        print(f"tid {tid:6d} {desc.get(tid, ''):20s} in-exe {100.0 * busy / t:5.1f}%  {top}")
    if a.thread:
        pick = int(a.thread) if a.thread.isdigit() else max(
            per_thread, key=lambda t: sum(n for f, n in per_thread[t].items() if a.thread in f))
        c = per_thread[pick]; t = sum(c.values())
        print(f"\n== thread {pick}: self time in the exe ({t} samples)")
        for f, n in c.most_common(a.top):
            print(f"{100.0 * n / t:6.2f}%  {short(f)}")
        print("\n== same thread: system-DLL time by exe caller")
        agg = collections.Counter()
        for (caller, mod, off), n in charged[pick].items():
            if mod not in exp_cache:
                e = exports_of(os.path.join(sysdir, mod)); exp_cache[mod] = (sorted(e), e)
            keys, e = exp_cache[mod]; k = bisect.bisect_right(keys, off) - 1
            agg[(caller, f"{mod}!{e[keys[k]] if k >= 0 else '?'}")] += n
        by = collections.Counter()
        for (caller, _), n in agg.items():
            by[caller] += n
        for caller, n in by.most_common(25):
            det = ", ".join(f"{w} {100.0 * m / t:.1f}%" for (cc, w), m in agg.most_common() if cc == caller)
            print(f"{100.0 * n / t:6.2f}%  {short(caller)}   [{det[:150]}]")
    if a.addr:
        print(f"\n== {a.addr} offsets")
        for off, n in sorted(per_addr.items(), key=lambda x: -x[1])[:60]:
            print(f"  +0x{off:05X} {n}")


if __name__ == "__main__":
    main()
