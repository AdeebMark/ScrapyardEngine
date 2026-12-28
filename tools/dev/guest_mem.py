# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Reads the memory of a running game from outside: Guest(pid).floats(address, n). The guest's 4 GB are found by the EBOOT's first bytes."""
import ctypes as C, struct
from ctypes import wintypes as W
k = C.WinDLL('kernel32', use_last_error=True); k.OpenProcess.restype = W.HANDLE
class MBI(C.Structure): _fields_ = [('base', C.c_uint64), ('alloc', C.c_uint64), ('ap', W.DWORD), ('part', W.WORD), ('size', C.c_uint64), ('state', W.DWORD), ('prot', W.DWORD), ('type', W.DWORD)]
class Guest:
    def __init__(self, pid, elf='input/EBOOT.elf'):
        self.h = k.OpenProcess(0x410, False, pid); f = open(elf, 'rb'); d = f.read(0x2000); at = struct.unpack_from('>Q', d, 32)[0]
        off, va = struct.unpack_from('>QQ', d, at + 8); f.seek(off + 0x200); sign = f.read(64); m = MBI(); a, seen = 0, set(); self.base = None
        while a < 1 << 47 and k.VirtualQueryEx(W.HANDLE(self.h), C.c_void_p(a), C.byref(m), C.sizeof(m)):
            if m.alloc and m.alloc not in seen:
                seen.add(m.alloc)
                if self.raw(m.alloc + va + 0x200, 64) == sign: self.base = m.alloc; break
            a = m.base + m.size
        if self.base is None: raise SystemExit('the game\'s memory was not found')
    def raw(self, a, n):
        b = C.create_string_buffer(n); got = C.c_size_t()
        return b.raw if k.ReadProcessMemory(W.HANDLE(self.h), C.c_void_p(a), b, C.c_size_t(n), C.byref(got)) and got.value == n else None
    def read(self, ea, n): return self.raw(self.base + ea, n)
    def floats(self, ea, n): return struct.unpack('>%df' % n, self.read(ea, 4 * n))
    def u32(self, ea): return struct.unpack('>I', self.read(ea, 4))[0]
