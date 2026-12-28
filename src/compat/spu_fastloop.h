/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Helpers of tools/dev/spu_fastloop.py: the single-precision SPU operations of one block with
 * ONE range check at the end of the block instead of a test and a cold call in each operation.
 *
 * Same arithmetic as the SPU_FLOAT_RZ forms of ps3recomp's spu_helpers.h (host rounding toward
 * zero, FTZ, DAZ). Those redo a lane exactly when its result is not below FLT_MAX. Here every
 * result goes into `acc`; if spf_bad(acc) at the end, the block's local-store writes are undone
 * and the block runs again in its ordinary exact form.
 *
 * Fewer checks: an Inf or NaN operand makes the result of a float operation Inf or NaN, so a
 * value that another float operation of the block reads is covered by that one's check (acc = 0
 * for it). The one thing that would get lost is an overflow, which rounding toward zero turns
 * into FLT_MAX: the host's sticky overflow flag has it (spf_over). Every operation leads to
 * acc, and spf_over takes acc as an input, so none can be moved behind it.
 *
 * _z forms leave out the "-0 becomes +0" step: only for values that nothing but other float
 * operations of the block reads (a zero's sign cannot reach their result). */
#ifndef TM_SPU_FASTLOOP_H
#define TM_SPU_FASTLOOP_H
#if defined(SPU_RZ_ALWAYS) && defined(SPU_LS_NODIAG) && defined(__AVX2__) && defined(__FMA__)
#define SPF_ON 1
#include <immintrin.h>
#define SPF_INLINE static inline __attribute__((always_inline))
#define SPF_COLD   static __attribute__((noinline, cold))

SPF_INLINE __m128 spf_ps(u128 a) { __m128 r; memcpy(&r, &a, 16); return r; }
SPF_INLINE u128 spf_st(__m128 a) { u128 r; memcpy(&r, &a, 16); return r; }
SPF_INLINE __m128i spf_acc(__m128i acc, __m128 s) {
    const __m128i i = _mm_castps_si128(s);
    return _mm_max_epu32(acc, _mm_add_epi32(i, i));        /* the sign shifted out */
}
SPF_INLINE int spf_bad(__m128i acc) {                      /* a lane at or above FLT_MAX, Inf, NaN */
    const __m128i lim = _mm_set1_epi32((int)0xFEFFFFFEu);
    return _mm_movemask_epi8(_mm_cmpeq_epi32(_mm_max_epu32(acc, lim), acc)) != 0;
}
SPF_INLINE int spf_over(__m128i acc) {
    unsigned m;
    __asm__ volatile("vstmxcsr %0" : "=m"(m) : "x"(acc) : "memory");
    return (m & 8u) != 0;
}
SPF_INLINE void spf_clear(void) { _mm_setcsr(_mm_getcsr() & ~8u); }
/* shufb with a control that does not change in the loop: made ready once. spf_plain: none of
 * its bytes asks for the constants FF or 80 (then the zeros come from the permute's mask). */
#if SPU_X512
typedef struct { __m128i at; __mmask16 keep; } spf_ctl;
SPF_INLINE spf_ctl spf_ready(u128 c) {
    __m128i x; spf_ctl r; memcpy(&x, &c, 16);
    r.at = _mm_xor_si128(x, _mm_set1_epi8(3)); r.keep = (__mmask16)~_mm_movepi8_mask(x);
    return r;
}
SPF_INLINE int spf_plain(u128 c) {
    __m128i x; memcpy(&x, &c, 16);
    return _mm_cmpge_epu8_mask(x, _mm_set1_epi8((char)0xC0)) == 0;
}
SPF_INLINE u128 spf_shufb(u128 a, u128 b, u128 c, spf_ctl r, int plain) {
    __m128i x, y;
    if (!plain) return spu_shufb(a, b, c);
    memcpy(&x, &a, 16); memcpy(&y, &b, 16);
    x = _mm_maskz_permutex2var_epi8(r.keep, x, r.at, y);
    memcpy(&a, &x, 16); return a;
}
#else
typedef int spf_ctl;
SPF_INLINE spf_ctl spf_ready(u128 c) { (void)c; return 0; }
SPF_INLINE int spf_plain(u128 c) { (void)c; return 0; }
SPF_INLINE u128 spf_shufb(u128 a, u128 b, u128 c, spf_ctl r, int plain) { (void)r; (void)plain; return spu_shufb(a, b, c); }
#endif
SPF_INLINE __m128 spf_pz(__m128 s) { return _mm_add_ps(s, _mm_setzero_ps()); }
#define SPF_OP2(name, op) \
    SPF_INLINE u128 spf_##name##_z(__m128i* acc, u128 a, u128 b) { \
        const __m128 s = op(spf_ps(a), spf_ps(b)); if (acc) *acc = spf_acc(*acc, s); return spf_st(s); } \
    SPF_INLINE u128 spf_##name(__m128i* acc, u128 a, u128 b) { \
        const __m128 s = op(spf_ps(a), spf_ps(b)); if (acc) *acc = spf_acc(*acc, s); return spf_st(spf_pz(s)); }
#define SPF_OP3(name, op) \
    SPF_INLINE u128 spf_##name##_z(__m128i* acc, u128 a, u128 b, u128 c) { \
        const __m128 s = op(spf_ps(a), spf_ps(b), spf_ps(c)); if (acc) *acc = spf_acc(*acc, s); return spf_st(s); } \
    SPF_INLINE u128 spf_##name(__m128i* acc, u128 a, u128 b, u128 c) { \
        const __m128 s = op(spf_ps(a), spf_ps(b), spf_ps(c)); if (acc) *acc = spf_acc(*acc, s); return spf_st(spf_pz(s)); }
SPF_OP2(fa, _mm_add_ps)
SPF_OP2(fs, _mm_sub_ps)
SPF_OP2(fm, _mm_mul_ps)
SPF_OP3(fma, _mm_fmadd_ps)       /* a*b + c */
SPF_OP3(fms, _mm_fmsub_ps)       /* a*b - c */
SPF_OP3(fnms, _mm_fnmadd_ps)     /* c - a*b */
/* Compares of two results that went into acc: both are finite, and DAZ is on. */
SPF_INLINE u128 spf_fcgt(u128 a, u128 b) { return spf_st(_mm_cmp_ps(spf_ps(a), spf_ps(b), _CMP_GT_OQ)); }

SPF_INLINE u128 spf_rd(const uint8_t* ls, uint32_t a) {
    const __m128i v = spu_ls_bswap_words(_mm_loadu_si128((const __m128i*)(ls + (a & (SPU_LS_MASK & ~0xFu)))));
    u128 r; memcpy(&r, &v, 16); return r;
}
/* A store, keeping what was there: the address and the old 16 bytes. */
typedef struct { __m128i old; uint32_t at; } spf_undo;
SPF_INLINE void spf_wr(uint8_t* ls, uint32_t a, u128 v, spf_undo* u) {
    __m128i x; memcpy(&x, &v, 16);
    a &= SPU_LS_MASK & ~0xFu;
    u->at = a;
    u->old = _mm_loadu_si128((const __m128i*)(ls + a));
    _mm_storeu_si128((__m128i*)(ls + a), spu_ls_bswap_words(x));
}
SPF_COLD void spf_rollback(uint8_t* ls, const spf_undo* u, int n) {
    while (n--) _mm_storeu_si128((__m128i*)(ls + u[n].at), u[n].old);
}
#ifdef SPF_RECORD
/* cmake -DTM_SPF_RECORD=ON: while meta/spf_state/go exists, the registers and local store at
 * the start of some calls of each block, for spu_fastloop_test.py --replay. Game data. */
#include <stdio.h>
SPF_COLD void spf_record(const char* name, const spu_context* ctx, int* seen, int* left) {
    char p[160]; FILE* f = fopen("meta/spf_state/go", "rb");
    (void)seen;
    if (!f) return;
    fclose(f);
    snprintf(p, sizeof p, "meta/spf_state/%s_%d.bin", name, --*left);
    f = fopen(p, "wb");
    if (!f) return;
    fwrite(ctx->gpr, 1, sizeof ctx->gpr, f); fwrite(ctx->ls, 1, SPU_LS_SIZE, f); fclose(f);
}
#endif
#endif
#endif
