#!/usr/bin/env python3
# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""The two halves of the link between engine and game code (src/code_link.h).

    kit_link.py engine <out.c> <list of objects and libraries, a file> <llvm-nm>     at our build: what the engine needs and gives
    kit_link.py game(<engine.txt>)  -> text of a C file                              on the player's PC (tools/player_build.py)"""
import hashlib, os, re, subprocess, sys
# what the engine gives to the game code: its functions of these names, and a few of the C library
GIVES = re.compile(r'^(\?func_[0-9A-F]{8}(_\w+)?@@|\?tm_\w+@@YA(XPEAUppu_context@@@|[A-Z_]+@|[A-Z_]*X)Z$|(tm|ppu|spu|ps3|lv2|vm)_\w+$)'); LIB = ['memcpy', 'memset', 'memmove', 'memcmp', 'getenv']
DATA = ['g_spu_stack_reset_hint']
NEEDS = re.compile(r'^\?func_[0-9A-F]{8}(_\w+)?@@')
def slots(names, first):
    """A function per name that jumps through a slot; the table of them."""
    t = ''.join('".globl \\"%s\\"\\n.def \\"%s\\"; .scl 2; .type 32; .endef\\n\\"%s\\": jmpq *tms_%d(%%rip)\\n"\n' % (n, n, n, i) for i, n in enumerate(names) if n not in DATA)
    d = ''.join('".globl \\"__imp_%s\\"\\n\\"__imp_%s\\":\\n"\n' % (n, n) * (n in DATA or n == 'spu_indirect_branch') + '"tms_%d: .quad %s\\n"\n' % (i, first) for i, n in enumerate(names))
    return '__asm__(".att_syntax\\n.text\\n"\n' + t + '".data\\n.p2align 3\\n"\n' + d + '".text\\n");\n'
def table(kind, name, rows): # rows: (what, name)
    s = ''.join('"tmn_%s%d: .asciz \\"%s\\"\\n"\n' % (kind, i, n) for i, (w, n) in enumerate(rows))
    q = ''.join('".quad %s, tmn_%s%d\\n"\n' % (w, kind, i) for i, (w, n) in enumerate(rows))
    return '__asm__(".att_syntax\\n.section .rdata,\\"dr\\"\\n"\n' + s + '".p2align 3\\n.globl %s\\n%s:\\n"\n' % (name, name) + q + '".quad 0, 0\\n.text\\n");\n'
q = lambda n: '\\"%s\\"' % n
def engine(out, listing, nm):
    objs = [l.strip() for l in open(listing) if l.strip()]; have, want = {}, set()
    for i in range(0, len(objs), 20):
        for l in subprocess.run([nm, '--no-sort', *objs[i:i + 20]], capture_output=True, text=True).stdout.splitlines():
            p = l.split()
            if len(p) == 2 and p[0] == 'U': want.add(p[1])
            elif len(p) == 3 and p[1] in 'TDBR': have[p[2]] = p[1]
    needs = sorted(n for n in want if n not in have and NEEDS.match(n))
    gives = sorted(n for n, k in have.items() if k == 'T' and GIVES.match(n)) + DATA + LIB
    ident = hashlib.sha256('\n'.join(needs + ['-'] + gives).encode()).hexdigest()[:16] + '-' + re.search(r'SCRAPYARD_VERSION +"([^"]+)', open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'launcher', 'version.h')).read())[1]
    text = '/* Made by tools/kit_link.py. */\nconst char tm_engine_id[] = "%s";\n/* a line of the log asks for the table by this name: empty here */\nconst unsigned long long function_table[3] = {0}, function_table_count = 0;\n' % ident + slots(needs, 'tm_code_missing') + \
        table('a', 'tm_engine_needs', [('tms_%d' % i, n) for i, n in enumerate(needs)]) + table('b', 'tm_engine_gives', [(q(n), n) for n in gives])
    open(out, 'w', newline='\n').write(text); print('kit_link: the engine needs %d and gives %d' % (len(needs), len(gives)))
def game(info):
    r = [l.split(' ', 1) for l in info.splitlines() if l]; ident = dict(r)['id']
    needs = [v for k, v in r if k == 'give']; gives = [v for k, v in r if k == 'need']; tls = sorted((int(v.split()[0]), v.split()[1]) for k, v in r if k == 'tls')
    at = 0; b = ''
    for o, n in tls: b += '".zero %d\\n.globl %s\\n%s: .quad 0\\n"\n' % (o - at, n, n); at = o + 8
    return '''/* Made by tools/kit_link.py. */
#include "code_link.h"
''' + slots(needs, 0) + table('a', 'tm_code_needs', [('tms_%d' % i, n) for i, n in enumerate(needs)]) + table('b', 'tm_code_gives', [(q(n), n) for n in gives]) + \
    '__asm__(".att_syntax\\n.section .tls$,\\"dw\\"\\n.p2align 4\\n"\n' + b + '".text\\n");\n' + '''
extern const tm_link_need tm_code_needs[]; extern const tm_link_give tm_code_gives[];
extern const char function_table[]; extern const uint64_t function_table_count;
unsigned _tls_index; int _fltused = 0x9875;
uint8_t* vm_base; int vm_inline_ok, vm_inline_st_ok; uint32_t ppu_vm_size, ppu_hle_inject_base; __declspec(selectany) const unsigned char* g_spu_coh_bits = 0; volatile int g_spu_direct;
#pragma section(".CRT$XCA", read)
#pragma section(".CRT$XCZ", read)
__declspec(allocate(".CRT$XCA")) void (*tm_ctor_a[1])(void) = {0}; __declspec(allocate(".CRT$XCZ")) void (*tm_ctor_z[1])(void) = {0};
/* a frame larger than a page touches every page of it, as the system wants it */
__attribute__((naked)) void __chkstk(void)
{
    __asm__("push %%rcx\\n push %%rax\\n cmp $4096, %%rax\\n lea 24(%%rsp), %%rcx\\n jb 2f\\n1: sub $4096, %%rcx\\n test %%rcx, (%%rcx)\\n sub $4096, %%rax\\n cmp $4096, %%rax\\n ja 1b\\n2: sub %%rax, %%rcx\\n test %%rcx, (%%rcx)\\n pop %%rax\\n pop %%rcx\\n ret" ::: "memory");
}
__declspec(dllexport) const tm_code_table tm_code = { TM_CODE_MAGIC, "''' + ident + '''", tm_code_needs, tm_code_gives, tm_ctor_a, tm_ctor_z, &_tls_index,
    &vm_base, &vm_inline_ok, &vm_inline_st_ok, &ppu_vm_size, &ppu_hle_inject_base, &g_spu_coh_bits, &g_spu_direct, function_table, &function_table_count };
'''
if __name__ == '__main__': engine(*sys.argv[2:5])
