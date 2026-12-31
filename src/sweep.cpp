/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* One thing comes into the physics' world (func_00A855F8, Havok's three sorted lists of where every box begins and ends on x, y and z).
 *
 * For every new box the title moves the ends behind it one by one, goes over all boxes to put their places right, and over the ends before it to find which boxes it
 * touches. That is little work for one box, but at the start of a match and when something breaks hundreds come in one step, and each goes over all the others: 30 ms of the
 * first two frames. Here is the same work in big steps: the same lists, the same pairs in the same order, bit for bit.
 *
 * TM_SWEEP=0: the title's own way. TM_SWEEP=check: both ways for every box, one after the other on the same memory, and the two results compared (the log says how many). */
#if defined(TM_TITLE_BCES01400)
#include "ppu_recomp.h"
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <tmmintrin.h>
#include <smmintrin.h>

extern "C" uint8_t* vm_base;
void func_00A855F8_lifted(ppu_context* ctx);
void func_00A0CDE8(ppu_context* ctx);      /* a list grows: (memory, list, bytes of one) */
void func_00A18918(ppu_context* ctx);      /* what belongs to this thread; +2C its memory */
extern "C" PPU_THREAD_LOCAL void (*g_trampoline_fn)(void*);

namespace {
void run(ppu_context* ctx, void (*f)(ppu_context*)) { f(ctx); while (g_trampoline_fn) { void (*t)(void*) = g_trampoline_fn; g_trampoline_fn = nullptr; t(ctx); } }
/* The world: lists of {address, count, room | flags}. A box (28 bytes): begin y, z, end y, z, begin x, end x as places in the lists, its handle. An end (8 bytes): value, box;
 * odd values are ends, even ones beginnings. Markers would shorten the search in a world of many thousand boxes. */
enum : uint32_t { NODES = 0xA0, XS = 0xAC, YS = 0xB8, ZS = 0xC4, MARKERS = 0xD0, NODE = 28 };
inline uint32_t rd(uint32_t at) { uint32_t v; memcpy(&v, vm_base + at, 4); return _byteswap_ulong(v); }
inline void wr(uint32_t at, uint32_t v) { v = _byteswap_ulong(v); memcpy(vm_base + at, &v, 4); }
inline uint32_t room(uint32_t list) { return rd(list + 8) & 0x3FFFFFFFu; }

struct End { uint32_t value, box; };      /* as they lie in memory: big end first */
struct Places { uint32_t begin, end; };

/* The two ends of a box into one list, which has room for them. */
Places put_in(uint32_t list, uint32_t lo, uint32_t hi, uint32_t box)
{
    const uint32_t count = rd(list + 4) + 2; wr(list + 4, count);
    End* const e = reinterpret_cast<End*>(vm_base + rd(list)); int64_t i = (int64_t)count - 3;
    e[i + 2] = e[i]; i--;                                              /* the last one stands behind everything */
    const auto before = [&](uint32_t key) {                            /* the first from behind that stays */
        int64_t k = i;
        for (;; k--) { const uint32_t v = _byteswap_ulong(e[k].value); if (!(v > key || (v == key && _byteswap_ulong(e[k].box) > box))) return k; } };
    int64_t to = before(hi); if (to < i) memmove(e + to + 3, e + to + 1, (size_t)(i - to) * sizeof(End));
    i = to; e[i + 2] = { _byteswap_ulong(hi), _byteswap_ulong(box) }; const uint32_t end = (uint32_t)(i + 2);
    to = before(lo); if (to < i) memmove(e + to + 2, e + to + 1, (size_t)(i - to) * sizeof(End));
    i = to; e[i + 1] = { _byteswap_ulong(lo), _byteswap_ulong(box) };
    return { (uint32_t)(i + 1), end };
}

/* Every place at or behind the new beginning goes up by one, at or behind the new end by two. */
__attribute__((target("sse4.1"))) void move_places(uint32_t nodes, uint32_t n, Places x, Places y, Places z)
{
    const __m128i turn = _mm_set_epi8(12, 13, 14, 15, 8, 9, 10, 11, 4, 5, 6, 7, 0, 1, 2, 3);
    const __m128i a1 = _mm_set_epi32((int)z.begin - 1, (int)y.begin - 1, (int)z.begin - 1, (int)y.begin - 1), a2 = _mm_set_epi32((int)z.end - 2, (int)y.end - 2, (int)z.end - 2, (int)y.end - 2);
    const __m128i b1 = _mm_set1_epi32((int)x.begin - 1), b2 = _mm_set1_epi32((int)x.end - 2);
    uint8_t* p = vm_base + nodes;
    for (uint8_t* const stop = p + (size_t)n * NODE; p < stop; p += NODE) {
        __m128i v = _mm_shuffle_epi8(_mm_loadu_si128((const __m128i*)p), turn), w = _mm_shuffle_epi8(_mm_loadl_epi64((const __m128i*)(p + 16)), turn);
        v = _mm_sub_epi32(_mm_sub_epi32(v, _mm_cmpgt_epi32(v, a1)), _mm_cmpgt_epi32(v, a2)); w = _mm_sub_epi32(_mm_sub_epi32(w, _mm_cmpgt_epi32(w, b1)), _mm_cmpgt_epi32(w, b2));
        _mm_storeu_si128((__m128i*)p, _mm_shuffle_epi8(v, turn)); _mm_storel_epi64((__m128i*)(p + 16), _mm_shuffle_epi8(w, turn));
    }
}

void grow(ppu_context* ctx, uint32_t list, uint32_t bytes)
{
    run(ctx, func_00A18918);
    ctx->gpr[3] = rd((uint32_t)ctx->gpr[3] + 0x2C); ctx->gpr[4] = list; ctx->gpr[5] = bytes; run(ctx, func_00A0CDE8);
}

/* Has everything room, and are there no markers (the title never makes any)? Else the title's own way. */
bool fits(uint32_t world)
{
    if (rd(world + MARKERS) || rd(world + NODES + 4) >= room(world + NODES)) return false;
    for (uint32_t list = XS; list <= ZS; list += 12) if (rd(world + list + 4) < 4 || rd(world + list + 4) + 2 > room(world + list)) return false;
    return true;
}

void add(ppu_context* ctx, uint32_t world, uint32_t handle, uint32_t box, uint32_t pairs)
{
    const uint32_t me = rd(world + NODES + 4), nodes = rd(world + NODES); wr(world + NODES + 4, me + 1);
    const uint32_t lo[3] = { rd(box) & ~1u, rd(box + 4) & ~1u, rd(box + 8) & ~1u }, hi[3] = { rd(box + 16) | 1u, rd(box + 20) | 1u, rd(box + 24) | 1u };
    const Places x = put_in(world + XS, lo[0], hi[0], me), y = put_in(world + YS, lo[1], hi[1], me), z = put_in(world + ZS, lo[2], hi[2], me);
    move_places(nodes, me, x, y, z);
    const uint32_t mine = nodes + me * NODE; wr(mine, y.begin); wr(mine + 4, z.begin); wr(mine + 8, y.end); wr(mine + 12, z.end); wr(mine + 16, x.begin); wr(mine + 20, x.end); wr(mine + 24, handle);
    wr(handle, me);

    /* A bit for every box that lies over the new one on x: those that began before it and have not ended, and those that begin inside it. */
    static thread_local std::vector<uint32_t> bits; const uint32_t words = ((me + 1) >> 5) + 8; bits.assign(words, 0); uint32_t* const bit = bits.data();
    const End* const e = reinterpret_cast<const End*>(vm_base + rd(world + XS)); uint32_t i = 1;
    const auto flip = [&](uint32_t n) { bit[n >> 5] ^= 1u << (n & 31); };
    for (; i < x.begin; i++) flip(_byteswap_ulong(e[i].box));
    for (i++; i < x.end; i++) if (!(e[i].value & 0x01000000u)) flip(_byteswap_ulong(e[i].box));

    for (uint32_t w = 0; w <= (me + 1) >> 5; w++)
        for (uint32_t left = bit[w]; left; left &= left - 1) {
            const uint32_t at = nodes + (w * 32 + (uint32_t)__builtin_ctz(left)) * NODE;
            if ((int32_t)((rd(at + 8) - y.begin) | (y.end - rd(at)) | (z.end - rd(at + 4)) | (rd(at + 12) - z.begin)) < 0) continue;
            const uint32_t other = rd(at + 24);
            if (rd(pairs + 4) == room(pairs)) grow(ctx, pairs, 8);
            const uint32_t n = rd(pairs + 4), to = rd(pairs) + 8 * n; wr(to, handle); wr(to + 4, other); wr(pairs + 4, n + 1);
        }
}

/* ---- TM_SWEEP=check ---- */
struct Piece { uint32_t at, bytes; std::vector<uint8_t> was, title; };
void keep(std::vector<Piece>& all, uint32_t at, uint32_t bytes) { if (at && bytes) all.push_back({ at, bytes, { vm_base + at, vm_base + at + bytes }, {} }); }
void both(ppu_context* ctx, uint32_t world, uint32_t handle, uint32_t box, uint32_t pairs)
{
    static uint32_t same, other, left_out; std::vector<Piece> all; const uint32_t count = rd(world + NODES + 4);
    const bool roomy = rd(pairs + 4) + count + 1 <= room(pairs);        /* no list may move in memory between the two */
    if (!roomy) { left_out++; run(ctx, func_00A855F8_lifted); return; }
    keep(all, world + NODES, 0x40); keep(all, rd(world + NODES), (count + 1) * NODE); keep(all, handle, 4); keep(all, pairs, 12); keep(all, rd(pairs), room(pairs) * 8);
    for (uint32_t list = XS; list <= ZS; list += 12) keep(all, rd(world + list), (rd(world + list + 4) + 2) * 8);
    run(ctx, func_00A855F8_lifted);
    for (Piece& p : all) { p.title.assign(vm_base + p.at, vm_base + p.at + p.bytes); memcpy(vm_base + p.at, p.was.data(), p.bytes); }
    add(ctx, world, handle, box, pairs); bool good = true;
    for (Piece& p : all) if (memcmp(vm_base + p.at, p.title.data(), p.bytes)) { good = false; if (other < 8) fprintf(stderr, "[sweep] box %u: %u bytes at %08X differ\n", count, p.bytes, p.at); memcpy(vm_base + p.at, p.title.data(), p.bytes); }
    good ? same++ : other++;
    if (((same + other) & 255) == 0 || !good) fprintf(stderr, "[sweep] %u boxes alike, %u different, %u not compared (now %u boxes)\n", same, other, left_out, count + 1);
}
} // namespace

void func_00A855F8(ppu_context* ctx)
{
    static const int way = [] { const char* e = getenv("TM_SWEEP"); return !e || !*e ? 1 : !strcmp(e, "check") ? 2 : atoi(e); }();
    const uint32_t world = (uint32_t)ctx->gpr[3], handle = (uint32_t)ctx->gpr[4], box = (uint32_t)ctx->gpr[5], pairs = (uint32_t)ctx->gpr[6];
    if (!way || !fits(world)) { func_00A855F8_lifted(ctx); return; }
    if (way == 2) { both(ctx, world, handle, box, pairs); return; }
    add(ctx, world, handle, box, pairs);
}
#endif
