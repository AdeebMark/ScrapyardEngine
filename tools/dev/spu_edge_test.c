/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The geometry job's triangle test (src/compat/spu_edge.h) against the lifted code (tools/dev/spu_edge_test.py):
 * the same made-up models through both, then the whole local store and every register that is read later. */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "spu_context.h"
#undef SPU_DIRECT
static int lifted_only;
static long long passes_lifted;
void job_36DBDE8DC251D8C4_spu_func_0000B54C_lifted(spu_context*);
static inline int stop(uint32_t pc) { return pc == 0xC940 || pc == 0xC3A0 || pc == 0xC0F8 || pc == 0xBDD8; }
#define SPU_DIRECT(ctx, PC, FN) do { (ctx)->pc = (PC); if (stop(PC)) return; \
        if ((PC) == 0xB54C && lifted_only) __attribute__((musttail)) return job_36DBDE8DC251D8C4_spu_func_0000B54C_lifted(ctx); \
        __attribute__((musttail)) return FN(ctx); } while (0)
#include JOB_SOURCE
static uint64_t st = 0x9E3779B97F4A7C15ull;
static uint32_t rnd(void) { st ^= st << 13; st ^= st >> 7; st ^= st << 17; return (uint32_t)(st >> 16); }
static float unit(void) { return (float)(rnd() & 0xFFFFFF) / 16777216.0f; }
static SPU_ALIGN16 spu_context A, B, S0;
static uint8_t image[SPU_LS_SIZE]; static size_t image_len;
static u128 all(uint32_t v) { u128 r; for (int i = 0; i < 4; i++) r._u32[i] = v; return r; }
static void put(uint32_t a, uint32_t v) { v = _byteswap_ulong(v); memcpy(S0.ls_store + a, &v, 4); }
static void putf(uint32_t a, float f) { uint32_t v; memcpy(&v, &f, 4); put(a, v); }
static float odd(int wild) {
    static const uint32_t e[] = { 0, 0x80000000u, 1, 0x807FFFFFu, 0x00800000, 0x3F800000, 0xBF800000u, 0x7F7FFFFF, 0xFF7FFFFFu, 0x7F800000, 0x7FFFFFFF, 0x4F000000, 0x4EFFFFFF, 0xCF000000u, 0x5E7FFFFF, 0x5E800000, 0x4A800000 };
    uint32_t v = e[rnd() % (sizeof e / 4)]; float f; if (!wild) return unit(); memcpy(&f, &v, 4); return f;
}
/* kind 0 an ordinary model, 1 tiny triangles, 2 much behind the camera, 3 all kinds of numbers */
static void fill(int kind) {
    memset(&S0, 0, sizeof S0); memcpy(S0.ls_store, image, image_len);
    const uint32_t ring = 0x20000, in = 0x18000, out = 0x1A000;
    for (int i = 0; i < 512; i++) put(in + 4 * i - 0 + 0x800 * 0, rnd());
    float bx = 0, by = 0;
    for (uint32_t i = 0; i < 2048; i++) {
        if (i % 8 == 0) { bx = unit() * 3 - 1.5f; by = unit() * 3 - 1.5f; }
        const float size = kind == 1 ? .002f : .2f; float w = unit() * 50 + .1f, x = bx + (unit() - .5f) * size, y = by + (unit() - .5f) * size;
        if (kind == 1 && !(rnd() & 3)) x = (float)(int)(x * 640) / 640.f;                 /* on the border of a pixel */
        if (kind == 2 && (rnd() & 1)) w = -w;
        if (kind == 3) { if (!(rnd() % 6)) x = odd(1); if (!(rnd() % 6)) y = odd(1); if (!(rnd() % 6)) w = odd(1); }
        putf(ring + 16 * i, x); putf(ring + 16 * i + 4, y); putf(ring + 16 * i + 8, unit()); putf(ring + 16 * i + 12, w);
    }
    const uint32_t first = (rnd() % 60) * 1024, count = 2048, turn = 0u - first + (rnd() & 1) * 1024;
    const uint32_t end = first + count > 65535 ? 65535 : first + count;
    for (uint32_t k = 0; k < 768; k++) {
        static uint32_t near_; if (k % 3 == 0) near_ = rnd() % 2040;
        uint32_t v = first + near_ + rnd() % 8;
        if (!(rnd() % 3000)) v = end + rnd() % 50; if (!(rnd() % 200) && first) v = first - 1 - rnd() % 50;
        const uint16_t h = _byteswap_ushort((uint16_t)v); memcpy(S0.ls_store + in + 2 * k, &h, 2);
    }
    putf(0xFB20, 640); putf(0xFB24, rnd() & 1 ? -352.f : 352.f); putf(0xFB30, 640.5f); putf(0xFB34, 352.5f);
    if (kind == 3 && !(rnd() % 8)) putf(0xFB20, odd(1));
    for (int i = 0; i < 4; i++) { put(0x10030 + 4 * i, rnd() % 4 == 0); putf(0x10040 + 4 * i, 0); }
    { const uint32_t two = rnd() % 4 == 0; const float s = rnd() & 1 ? 1.f : -1.f; for (int i = 0; i < 4; i++) { put(0x10030 + 4 * i, two); putf(0x10040 + 4 * i, s); } }
    for (int i = 0; i < 128; i++) S0.gpr[i] = all(rnd());
    spu_context* c = &S0; c->ls = c->ls_store;
    static const int k[][2] = { { 105, 0xF6F0 }, { 87, 0xF700 }, { 93, 0xF710 }, { 94, 0xF720 }, { 106, 0xF730 }, { 108, 0xF740 }, { 109, 0xF750 }, { 110, 0xF760 }, { 111, 0xF770 }, { 112, 0xF780 }, { 113, 0xF790 }, { 114, 0xF7A0 } };
    for (int i = 0; i < 12; i++) c->gpr[k[i][0]] = spu_ls_read128(c, (uint32_t)k[i][1]);
    c->gpr[1] = all(0x3E000); c->gpr[107] = all(65535); c->gpr[96] = all(0x7FF07FF);
    for (int i = 0; i < 8; i++) c->gpr[118 + i] = spu_chd(c->gpr[1], 2 * i);
    const uint32_t done = rnd() % 32, have = 6 * (rnd() % 1537);
    c->gpr[83] = all(ring); c->gpr[97] = all(end << 16 | end); c->gpr[99] = all(first << 16 | first); c->gpr[98] = all((turn & 0xFFFF) << 16 | (turn & 0xFFFF));
    c->gpr[100] = all(in + 48 * done); c->gpr[101] = all(24 * (done + 1)); c->gpr[103] = all(rnd() % 3 ? 1 + rnd() % 300 : 1 + rnd() % 9);
    c->gpr[86] = all(have); c->gpr[81] = all(out + have);
    c->steps = 1; c->host_depth = 1;
}
static void load(spu_context* c) { memcpy(c, &S0, sizeof *c); c->ls = c->ls_store; }
int main(int argc, char** argv) {
    FILE* f = fopen(argv[1], "rb"); if (!f) return 2; image_len = fread(image, 1, sizeof image, f); fclose(f);
    const int rounds = atoi(argv[2]); int bad = 0; long long ends[4] = { 0 }, tris = 0, kept = 0; uint64_t cyc[2] = { 0 };
    _mm_setcsr(_mm_getcsr() | 0xE040u);
    static const int full[] = { LIVE_C3A0, -1 }, done[] = { LIVE_C0F8, -1 }, more[] = { LIVE_BDD8, -1 }, slide[] = { LIVE_C940, -1 };
    for (int r = 0; r < rounds; r++) {
        fill(r & 3); load(&A); load(&B);
        lifted_only = 1; uint64_t t = __rdtsc(); job_36DBDE8DC251D8C4_spu_func_0000B54C_lifted(&A); if ((r & 3) != 3) cyc[0] += __rdtsc() - t;
        lifted_only = 0; t = __rdtsc(); job_36DBDE8DC251D8C4_spu_func_0000B54C(&B); if ((r & 3) != 3) cyc[1] += __rdtsc() - t;
        const int e = A.pc == 0xC3A0 ? 0 : A.pc == 0xC0F8 ? 1 : A.pc == 0xBDD8 ? 2 : 3; const int* live = e == 0 ? full : e == 1 ? done : e == 2 ? more : slide; ends[e]++;
        tris += S0.gpr[103]._u32[0] - A.gpr[103]._u32[0]; kept += (A.gpr[86]._u32[0] - S0.gpr[86]._u32[0]) / 6;
        int wrong = A.pc != B.pc || memcmp(A.ls_store, B.ls_store, SPU_LS_SIZE);
        for (int i = 0; live[i] >= 0; i++) if (memcmp(&A.gpr[live[i]], &B.gpr[live[i]], 16)) { wrong = 1;
            if (bad < 5) printf("round %d kind %d end %X r%d: %08X %08X %08X %08X, ours %08X %08X %08X %08X\n", r, r & 3, A.pc, live[i], A.gpr[live[i]]._u32[0], A.gpr[live[i]]._u32[1], A.gpr[live[i]]._u32[2], A.gpr[live[i]]._u32[3],
                                B.gpr[live[i]]._u32[0], B.gpr[live[i]]._u32[1], B.gpr[live[i]]._u32[2], B.gpr[live[i]]._u32[3]); }
        if (wrong && bad < 5) printf("round %d kind %d: DIFFERENT, ends %X and %X\n", r, r & 3, A.pc, B.pc);
        bad += wrong;
    }
    printf("%d rounds, %lld triangles, %lld kept, ends: output full %lld, done %lld, next indices %lld, ring %lld; %d different; cycles a triangle %.1f -> %.1f\n",
           rounds, tris, kept, ends[0], ends[1], ends[2], ends[3], bad, (double)cyc[0] / tris, (double)cyc[1] / tris);
    return bad != 0;
}
