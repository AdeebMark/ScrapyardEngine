/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The geometry job's triangle test, eight triangles at a time (job 36DBDE8DC251D8C4, the loop at 0xB54C).
 *
 * Every model that is drawn goes through this SPU job. Its busiest loop takes eight triangles of the
 * index list, looks up their corners in a ring of 2048 vertices in the local store (already on the
 * screen: x, y, z divided by |w|, and w) and writes the ones that can be seen into an output list.
 * An SPU looks at one corner at a time; here all eight triangles are done together.
 *
 * Only that loop is ours. Vertices, transfers, output and everything unusual stay with the title's own
 * lifted code: tm_edge_passes() says where it has to go on, and gives a pass back untouched (0xB54C) when
 *   - a corner is not in the ring yet, or the output could get full in this pass, or
 *   - a number is so large that this processor could round it in another way than an SPU.
 * So the same triangles come out in the same order, bit for bit, and so does every register that later
 * code reads: tools/dev/spu_edge_test.py compares it with the lifted code.
 *
 * A triangle is seen when
 *   it reaches into the screen (-1..1), and it faces the camera or is drawn from both sides, and its
 *   corners do not all lie in one column or one row of pixels;
 *   or a corner is not in front of the camera (then nothing can be said), but not when none is;
 *   or a corner has left the ring. */
#ifndef TM_SPU_EDGE_H
#define TM_SPU_EDGE_H
#if defined(SPF_ON)
#include <stdlib.h>
enum { EDGE_PASS = 0xB54C, EDGE_NEXT_INDICES = 0xBDD8, EDGE_DONE = 0xC0F8 };
enum { EDGE_OUT_FULL = 9216, EDGE_TRI_BYTES = 6 };

SPF_INLINE uint32_t edge_w(const uint8_t* ls, uint32_t a) { uint32_t v; memcpy(&v, ls + a, 4); return __builtin_bswap32(v); }
SPF_INLINE __m256 edge_f(const uint8_t* ls, uint32_t a) { return _mm256_castsi256_ps(_mm256_set1_epi32((int)edge_w(ls, a))); }
SPF_INLINE u128 edge_all(uint32_t v) { u128 r; r._u32[0] = r._u32[1] = r._u32[2] = r._u32[3] = v; return r; }
SPF_INLINE u128 edge_tail(uint32_t first, uint32_t rest) { u128 r; r._u32[0] = first; r._u32[1] = r._u32[2] = r._u32[3] = rest; return r; }
SPF_INLINE void edge_add(u128* r, uint32_t v) { for (int i = 0; i < 4; i++) r->_u32[i] += v; }
/* to a whole number as an SPU does it: what is too large becomes the largest (the processor's own answer is the smallest) */
SPF_INLINE __m256i edge_int(__m256 v) {
    const __m256 big = _mm256_cmp_ps(v, _mm256_set1_ps(2147483648.0f), _CMP_GE_OQ);
    return _mm256_xor_si256(_mm256_cvttps_epi32(v), _mm256_castps_si256(big));
}
/* Does a triangle reach into the screen in one direction? Its nearest corner must not lie beyond the far edge, nor its farthest before the near one. */
SPF_INLINE __m256 edge_reaches(__m256 p, __m256 q, __m256 r) {
    const __m256 near_edge = _mm256_set1_ps(-1.0f), far_edge = _mm256_set1_ps(1.0f);
    const __m256 low = _mm256_min_ps(p, _mm256_min_ps(q, r)), high = _mm256_max_ps(p, _mm256_max_ps(q, r));
    return _mm256_and_ps(_mm256_cmp_ps(low, far_edge, _CMP_LE_OQ), _mm256_cmp_ps(high, near_edge, _CMP_GT_OQ));
}
/* Do all three corners fall on the same pixel in one direction? */
SPF_INLINE __m256i edge_one_pixel(__m256 p, __m256 q, __m256 r, __m256 scale, __m256 middle) {
    const __m256i first = edge_int(_mm256_fmadd_ps(p, scale, middle));
    const __m256i off = _mm256_or_si256(_mm256_xor_si256(first, edge_int(_mm256_fmadd_ps(q, scale, middle))), _mm256_xor_si256(first, edge_int(_mm256_fmadd_ps(r, scale, middle))));
    return _mm256_cmpeq_epi32(off, _mm256_setzero_si256());
}
/* x, y and w of one corner of eight triangles, still in the PS3's byte order when read */
SPF_INLINE void edge_corner(const uint8_t* ring, const uint32_t at[24], int c, __m256* x, __m256* y, __m256* w) {
    const __m256i sw = _mm256_setr_epi8(3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12, 3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12);
#define EDGE_TWO(k) _mm256_inserti128_si256(_mm256_castsi128_si256(_mm_loadu_si128((const __m128i*)(ring + at[3 * (k) + c]))), _mm_loadu_si128((const __m128i*)(ring + at[3 * (k) + 12 + c])), 1)
    const __m256i t0 = EDGE_TWO(0), t1 = EDGE_TWO(1), t2 = EDGE_TWO(2), t3 = EDGE_TWO(3);
#undef EDGE_TWO
    const __m256i xy01 = _mm256_unpacklo_epi32(t0, t1), xy23 = _mm256_unpacklo_epi32(t2, t3);
    const __m256i zw01 = _mm256_unpackhi_epi32(t0, t1), zw23 = _mm256_unpackhi_epi32(t2, t3);
    *x = _mm256_castsi256_ps(_mm256_shuffle_epi8(_mm256_unpacklo_epi64(xy01, xy23), sw));
    *y = _mm256_castsi256_ps(_mm256_shuffle_epi8(_mm256_unpackhi_epi64(xy01, xy23), sw));
    *w = _mm256_castsi256_ps(_mm256_shuffle_epi8(_mm256_unpackhi_epi64(zw01, zw23), sw));
}

/* TM_EDGE_OWN=0: the lifted code does it all, for comparing. */
SPF_INLINE int tm_edge_on(void) {
    static volatile int on = -1;
    if (__builtin_expect(on < 0, 0)) { const char* e = getenv("TM_EDGE_OWN"); on = !(e && *e == '0'); }
    return on;
}

/* As many passes as can be done here; then where the title's code goes on. */
static uint32_t tm_edge_passes(spu_context* ctx)
{
    uint8_t* const ls = ctx->ls;
    u128* const r = ctx->gpr;
    uint32_t in = r[100]._u32[0] & (SPU_LS_MASK & ~0xFu), out = r[81]._u32[0], have = r[86]._u32[0], left = r[103]._u32[0], step = r[101]._u32[0];
    const uint32_t in0 = in, out0 = out, have0 = have, left0 = left, step0 = step;
    const uint32_t ring = r[83]._u32[0], turn = r[98]._u32[0] & 0xFFFFu, end = r[97]._u32[0] & 0xFFFFu, begin = r[99]._u32[0] & 0xFFFFu;
    /* the pixels' scale and middle, which side is the front: nothing here is ever near these limits */
    const __m256 sx = edge_f(ls, 0xFB20), sy = edge_f(ls, 0xFB24), ox = edge_f(ls, 0xFB30), oy = edge_f(ls, 0xFB34), front = edge_f(ls, 0x10040);
    const uint32_t most = 0x4E800000u;                       /* 2^30 */
    if ((edge_w(ls, 0xFB20) & 0x7FFFFFFFu) > most || (edge_w(ls, 0xFB24) & 0x7FFFFFFFu) > most || (edge_w(ls, 0xFB30) & 0x7FFFFFFFu) > most ||
        (edge_w(ls, 0xFB34) & 0x7FFFFFFFu) > most || (edge_w(ls, 0x10040) & 0x7FFFFFFFu) > 0x3F800000u || !left) return EDGE_PASS;
    if ((ring & 15u) || ring > SPU_LS_SIZE - 2048u * 16u || (out & 1u)) return EDGE_PASS;
    const uint32_t both = (edge_w(ls, 0x10030) & 1u) ? 0xFFu : 0u;
    const __m256 zero = _mm256_setzero_ps();
    const __m256i mag = _mm256_set1_epi32(0x7FFFFFFF);
    uint32_t next = EDGE_PASS, seen = 0, n = 0, last = in;
    int any = 0;
    for (;;) {
        if (have > EDGE_OUT_FULL - 8u * EDGE_TRI_BYTES || in > SPU_LS_SIZE - 48u || out > SPU_LS_SIZE - 8u * EDGE_TRI_BYTES) break;
        /* the 24 indices */
        const __m128i sw16 = _mm_setr_epi8(1, 0, 3, 2, 5, 4, 7, 6, 9, 8, 11, 10, 13, 12, 15, 14);
        const __m128i i0 = _mm_shuffle_epi8(_mm_loadu_si128((const __m128i*)(ls + in)), sw16), i1 = _mm_shuffle_epi8(_mm_loadu_si128((const __m128i*)(ls + in + 16)), sw16),
                      i2 = _mm_shuffle_epi8(_mm_loadu_si128((const __m128i*)(ls + in + 32)), sw16);
        const __m128i hi = _mm_max_epu16(_mm_max_epu16(i0, i1), i2), lim = _mm_set1_epi16((short)end);
        if (_mm_movemask_epi8(_mm_cmpeq_epi16(_mm_max_epu16(hi, lim), hi))) break;          /* one at or above the end */
        __declspec(align(32)) uint32_t at[24]; __declspec(align(16)) uint16_t ix[24];
        _mm_store_si128((__m128i*)ix, i0); _mm_store_si128((__m128i*)(ix + 8), i1); _mm_store_si128((__m128i*)(ix + 16), i2);
        const __m128i tn = _mm_set1_epi16((short)turn), wrap = _mm_set1_epi16(0x7FF);
#define EDGE_AT(k, v) _mm256_store_si256((__m256i*)(at + 8 * (k)), _mm256_slli_epi32(_mm256_cvtepu16_epi32(_mm_and_si128(_mm_add_epi16(v, tn), wrap)), 4))
        EDGE_AT(0, i0); EDGE_AT(1, i1); EDGE_AT(2, i2);
#undef EDGE_AT
        __m256 ax, ay, aw, bx, by, bw, cx, cy, cw;
        edge_corner(ls + ring, at, 0, &ax, &ay, &aw); edge_corner(ls + ring, at, 1, &bx, &by, &bw); edge_corner(ls + ring, at, 2, &cx, &cy, &cw);
        /* below 2^62 nothing that follows can come near the largest number, and there is no Inf or NaN */
#define EDGE_M(a, b) _mm256_max_epu32(a, _mm256_and_si256(_mm256_castps_si256(b), mag))
        __m256i m = _mm256_and_si256(_mm256_castps_si256(ax), mag); m = EDGE_M(m, ay); m = EDGE_M(m, aw); m = EDGE_M(m, bx); m = EDGE_M(m, by); m = EDGE_M(m, bw); m = EDGE_M(m, cx); m = EDGE_M(m, cy); m = EDGE_M(m, cw);
#undef EDGE_M
        if (_mm256_movemask_ps(_mm256_castsi256_ps(_mm256_cmpgt_epi32(m, _mm256_set1_epi32(0x5E7FFFFF))))) break;
        /* on the screen */
        const uint32_t on = (uint32_t)_mm256_movemask_ps(_mm256_and_ps(edge_reaches(ax, bx, cx), edge_reaches(ay, by, cy)));
        /* the side that is seen: the turn from the first side (1 to 2) to the second (1 to 3) */
        const __m256 s1x = _mm256_sub_ps(bx, ax), s1y = _mm256_sub_ps(by, ay), s2x = _mm256_sub_ps(cx, ax), s2y = _mm256_sub_ps(cy, ay);
        const __m256 turned = _mm256_sub_ps(_mm256_mul_ps(s1x, s2y), _mm256_mul_ps(s1y, s2x));
        const uint32_t faces = (uint32_t)_mm256_movemask_ps(_mm256_cmp_ps(_mm256_mul_ps(turned, front), zero, _CMP_GT_OQ)) | both;
        /* all in one column or row of pixels */
        const __m256i column = edge_one_pixel(ax, bx, cx, sx, ox), row = edge_one_pixel(ay, by, cy, sy, oy);
        const uint32_t thin = (uint32_t)_mm256_movemask_ps(_mm256_castsi256_ps(_mm256_or_si256(column, row)));
        /* in front of the camera: all corners, any corner */
        const uint32_t all_front = (uint32_t)_mm256_movemask_ps(_mm256_cmp_ps(_mm256_min_ps(_mm256_min_ps(aw, bw), cw), zero, _CMP_GT_OQ));
        const uint32_t any_front = (uint32_t)_mm256_movemask_ps(_mm256_cmp_ps(_mm256_max_ps(_mm256_max_ps(aw, bw), cw), zero, _CMP_GT_OQ));
        seen = ((on & faces & ~thin) | ~all_front) & any_front;
        /* corners that have left the ring */
        const __m128i lo = _mm_min_epu16(_mm_min_epu16(i0, i1), i2), beg = _mm_set1_epi16((short)begin);
        if (_mm_movemask_epi8(_mm_cmpeq_epi16(_mm_max_epu16(lo, beg), lo)) != 0xFFFF)
            for (int k = 0; k < 8; k++) if (ix[3 * k] < begin || ix[3 * k + 1] < begin || ix[3 * k + 2] < begin) seen |= 1u << k;
        n = left < 8u ? left : 8u;
        seen &= 0xFFu >> (8u - n);
        for (uint32_t s = seen; s; s &= s - 1u) {
            const uint8_t* t = ls + in + EDGE_TRI_BYTES * (uint32_t)__builtin_ctz(s); uint32_t a; uint16_t b;
            memcpy(&a, t, 4); memcpy(&b, t + 4, 2); memcpy(ls + out, &a, 4); memcpy(ls + out + 4, &b, 2);
            out += EDGE_TRI_BYTES; have += EDGE_TRI_BYTES;
        }
        any = 1; last = in; left -= n;
        if (!left) { next = EDGE_DONE; break; }
        in += 48u;
        const int over = step == 768u;
        step += 24u;
        if (over) { next = EDGE_NEXT_INDICES; break; }
    }
    if (!any) return EDGE_PASS;
    /* the registers as the lifted loop leaves them, as far as anybody reads them (spu_edge_test.py works out which) */
    edge_add(&r[81], out - out0); edge_add(&r[86], have - have0); edge_add(&r[103], left - left0); edge_add(&r[100], in - in0); edge_add(&r[101], step - step0);
    if (next == EDGE_DONE) {
        uint32_t f[3][8]; uint32_t bits = 0;
        for (uint32_t k = 0; k != 24; k++) { uint16_t v; memcpy(&v, ls + last + 2 * k, 2); f[k % 3][k / 3] = __builtin_bswap16(v); }
        for (int c = 0; c < 3; c++) for (int k = 0; k < 4; k++) r[90 - c]._u32[k] = f[c][2 * k] << 16 | f[c][2 * k + 1];
        for (int k = 0; k < 8; k++) bits |= (seen >> k & 1u) << (7 - k);       /* the first triangle is the highest bit */
        r[80] = r[82] = edge_tail(0, bits);
        r[84] = spf_rd(ls, out - 2u);                                           /* nobody reads it from here on: a called function keeps it and gives it back */
        r[117] = edge_all(n);
        r[85] = edge_all(0xFFFFu); r[91] = edge_all(0x80000000u); r[92] = edge_all(0x7FF00u); r[95] = edge_all(32u); r[115] = edge_all(0); r[116] = edge_all(0x41808u);
    }
    return next;
}
#endif
#endif
