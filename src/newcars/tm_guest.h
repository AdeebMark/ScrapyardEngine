/* From Calypso (github.com/TheEvilMF/Calypso, src/twistedmetal/src/tm_guest.h), MIT, (c) 2026 Calypso contributors; its addresses and
 * object fields are the US release's with update 1.06, here they are the UK release's (BCES01400 v01.01). No game data in here. */
#pragma once
/* Calls of the game's own functions from a hook. */
#include <cstdint>
#include <cstdio>
#include "ppu_recomp.h"
typedef void (*tm_ppu_fn)(void*);
tm_ppu_fn tm_newcars_function(uint32_t a);                          /* the lifted function at this address, or what tm_newcars_replace has put there; tm_newcars.cpp */
void tm_newcars_replace(uint32_t a, void (*fn)(ppu_context*));      /* calls through pointers go to fn from now on */
extern "C" PPU_THREAD_LOCAL void (*g_trampoline_fn)(void*);
static inline void drain(ppu_context* ctx) { while (g_trampoline_fn) { void (*f)(void*) = g_trampoline_fn; g_trampoline_fn = 0; f((void*)ctx); } }

struct Frame {   /* a guest stack frame for calls made from a hook, with the registers a call may change put back */
    ppu_context* c; ppu_context saved; uint32_t sp;
    explicit Frame(ppu_context* ctx, uint32_t size = 0x300u) : c(ctx), saved(*ctx) { const uint32_t old = (uint32_t)c->gpr[1]; sp = (old - size) & ~15u; vm_write64(sp, old); c->gpr[1] = sp; }
    ~Frame() { *c = saved; }
    uint32_t local(uint32_t off) const { return sp + 0x100u + off; }
    uint32_t run(uint32_t fn) {      /* with the registers as they are: 64-bit and float arguments are set by hand */
        const tm_ppu_fn p = tm_newcars_function(fn);
        if (!p) { static int said; if (said++ < 4) fprintf(stderr, "[hook] no function 0x%08X\n", fn); return 0; }
        c->lr = 0x00482004u; p(c); drain(c); return (uint32_t)c->gpr[3]; }
    uint32_t call(uint32_t fn, uint32_t a = 0, uint32_t b = 0, uint32_t d = 0, uint32_t e = 0, uint32_t f = 0, uint32_t g = 0) {
        c->gpr[3] = a; c->gpr[4] = b; c->gpr[5] = d; c->gpr[6] = e; c->gpr[7] = f; c->gpr[8] = g; return run(fn); }
};
