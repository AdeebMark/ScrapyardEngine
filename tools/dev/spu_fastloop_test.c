/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* One job's converted blocks against their original form (tools/dev/spu_fastloop_test.py):
 * random registers and local store, then every register, the local store, pc and the next
 * function must be equal. With "time": TSC cycles of both forms on ordinary data. */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "spu_context.h"
typedef struct { const char* name; void (*fast)(spu_context*); void (*exact)(spu_context*); int loop; } spf_case;
static int spf_left, spf_redos;
static inline int spf_step(void) { return --spf_left > 0; }
#define SPF_TEST 1
#define SPF_AND && spf_step()
#define SPF_COUNT(n)
#define SPF_REDO spf_redos++;
#include JOB_SOURCE
#include "spf_stubs.h"

static uint64_t st = 0x9E3779B97F4A7C15ull;
static uint32_t rnd(void) { st ^= st << 13; st ^= st >> 7; st ^= st << 17; return (uint32_t)(st >> 16); }
static const uint32_t edge[] = { 0, 0x80000000u, 1, 0x807FFFFFu, 0x00800000, 0x3F800000, 0x7F7FFFFF, 0xFF7FFFFFu, 0x7F7FFFFE,
    0x7F800000, 0x7FC00000, 0x7FFFFFFF, 0xFFFFFFFFu, 0x4F000000, 0x1F800000, 0x7F000000, 0x00010203, 0x04050607, 0x80808080u };
static uint32_t word(int mode) {
    const uint32_t r = rnd();
    switch (mode) {
    case 0: return (r & 0x807FFFFFu) | ((0x70 + rnd() % 0x20) << 23);   /* an ordinary float */
    case 1: return r & 0x3FFFF;                                       /* an address */
    case 2: return r % 1024;                                          /* a count */
    case 3: return edge[r % (sizeof edge / sizeof *edge)];
    case 4: return 0u - (r % 1024) * 16;                              /* a count up to zero */
    default: return r;
    }
}
static u128 vec(int calm) {
    u128 v; const int m = calm ? (int)(rnd() % 3) : (int)(rnd() % 7);
    for (int i = 0; i < 4; i++) v._u32[i] = word(m == 6 ? (int)(rnd() % 6) : m);
    return v;
}
static SPU_ALIGN16 spu_context A, B, S0;
static void fill(int calm) {          /* 2: for timing, mostly narrow floats */
    memset(&S0, 0, sizeof S0);
    for (int i = 0; i < 128; i++) { S0.gpr[i] = vec(calm);
        if (calm == 2 && (rnd() & 1)) for (int k = 0; k < 4; k++) S0.gpr[i]._u32[k] = (rnd() & 0x807FFFFFu) | (0x7D + rnd() % 4) << 23; }
    for (int i = 0; i < SPU_LS_SIZE; i += 16) { u128 v = vec(calm);
        if (calm == 2) for (int k = 0; k < 4; k++) v._u32[k] = (rnd() & 0x807FFFFFu) | (0x7D + rnd() % 4) << 23;
        memcpy(S0.ls_store + i, &v, 16); }
}
static void load(spu_context* c) { memcpy(c, &S0, sizeof *c); c->ls = c->ls_store; g_spu_trampoline_fn = 0; }
/* replay <file> <block>: a recorded start of one block. passes, passes done again, cycles. */
static int replay(const char* path, const char* name) {
    FILE* f = fopen(path, "rb"); const spf_case* c = spf_cases;
    if (!f) return 1;
    memset(&S0, 0, sizeof S0);
    if (fread(S0.gpr, 1, sizeof S0.gpr, f) != sizeof S0.gpr || fread(S0.ls_store, 1, SPU_LS_SIZE, f) != SPU_LS_SIZE) return 1;
    fclose(f);
    while (c->name && strcmp(c->name, name)) c++;
    if (!c->name) return 1;
    uint64_t best[2] = { ~0ull, ~0ull }; int left = 0;
    for (int r = 0; r < 60; r++) for (int k = 0; k < 2; k++) {
        spu_context* x = k ? &B : &A; load(x); x->steps = 0;
        spf_left = 1 << 24; spf_redos = 0;
        uint64_t t = __rdtsc(); (k ? c->fast : c->exact)(x); t = __rdtsc() - t;
        if (t < best[k]) best[k] = t;
        left = spf_left;
    }
    const int same = !memcmp(A.gpr, B.gpr, sizeof A.gpr) && !memcmp(A.ls_store, B.ls_store, SPU_LS_SIZE) && A.pc == B.pc;
    printf("%d %d %llu %llu %d\n", (1 << 24) - left, spf_redos, (unsigned long long)best[0], (unsigned long long)best[1], same);
    return !same;
}
int main(int argc, char** argv) {
    const int timing = argc > 1 && !strcmp(argv[1], "time"), rounds = argc > 2 ? atoi(argv[2]) : 200;
    if (argc > 3 && !strcmp(argv[1], "replay")) { _mm_setcsr(_mm_getcsr() | 0xE040u); return replay(argv[2], argv[3]); }
    int bad = 0; long long redone = 0, runs = 0;
    _mm_setcsr(_mm_getcsr() | 0xE040u);
    if (!timing) for (int r = 0; r < rounds; r++) {
        fill(r & 1);
        const int limit = 1 + (r * 7) % 40;
        for (const spf_case* c = spf_cases; c->name; c++) {
            load(&A); spf_left = limit; c->exact(&A); void* fa = (void*)g_spu_trampoline_fn;
            load(&B); spf_left = limit; spf_redos = 0; c->fast(&B); void* fb = (void*)g_spu_trampoline_fn;
            redone += spf_redos; runs++;
            int w = -1;
            for (int i = 0; i < 128 && w < 0; i++) if (memcmp(&A.gpr[i], &B.gpr[i], 16)) w = i;
            const int l = memcmp(A.ls_store, B.ls_store, SPU_LS_SIZE) != 0;
            if ((w >= 0 || l || A.pc != B.pc || fa != fb) && bad++ < 8)
                printf("  %s round %d: ls %d pc %05X %05X reg %d %08X %08X %08X %08X / %08X %08X %08X %08X\n", c->name, r, l, A.pc, B.pc, w,
                       A.gpr[w<0?0:w]._u32[0], A.gpr[w<0?0:w]._u32[1], A.gpr[w<0?0:w]._u32[2], A.gpr[w<0?0:w]._u32[3], B.gpr[w<0?0:w]._u32[0], B.gpr[w<0?0:w]._u32[1], B.gpr[w<0?0:w]._u32[2], B.gpr[w<0?0:w]._u32[3]);
        }
    }
    else for (const spf_case* c = spf_cases; c->name; c++) if (c->loop) {
        uint64_t best[2] = { ~0ull, ~0ull }; int n = 200, rd = 1 << 30;
        for (int r = 0; r < 80; r++) {
            if (r % 2 == 0) fill(2);
            for (int k = 0; k < 2; k++) {
                spu_context* x = k ? &B : &A; load(x);
                spf_left = n; spf_redos = 0;
                uint64_t t = __rdtsc(); (k ? c->fast : c->exact)(x); t = __rdtsc() - t;
                if (n - spf_left < n - 1) continue;      /* left the loop early */
                if (k) { if (spf_redos < rd || (spf_redos == rd && t < best[1])) { rd = spf_redos; best[1] = t; } } else if (t < best[0]) best[0] = t;
            }
        }
        if (best[0] != ~0ull && best[1] != ~0ull)
            printf("  %s  exact %6.0f  fast %6.0f cycles a pass, x%.2f  (%d of %d passes redone)\n", c->name,
                   (double)best[0] / n, (double)best[1] / n, (double)best[0] / best[1], rd, n);
    }
    if (timing) for (const spf_case* c = spf_cases; c->name; c++) if (!c->loop) {      /* one call: only the long ones */
        uint64_t best[2] = { ~0ull, ~0ull };
        for (int r = 0; r < 200; r++) {
            if (r % 4 == 0) fill(2);
            for (int k = 0; k < 2; k++) {
                spu_context* x = k ? &B : &A; load(x);
                uint64_t t = __rdtsc(); (k ? c->fast : c->exact)(x); t = __rdtsc() - t;
                if (t < best[k]) best[k] = t;
            }
        }
        if (best[0] > 300) printf("  %s  exact %6llu  fast %6llu cycles a call, x%.2f\n", c->name,
                                  (unsigned long long)best[0], (unsigned long long)best[1], (double)best[0] / best[1]);
    }
    if (!timing) printf("%lld block runs, %lld passes done again, %d different\n", runs, redone, bad);
    return bad != 0;
}
