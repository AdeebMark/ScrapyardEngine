/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md. */
/* Included by rsx_live_draw.c: converted vertices are kept, not made anew for every draw.
 *
 * A direct draw's vertices are converted by the helpers, up to 60 MB of them a frame in a full battle. Counted there: a fifth of it is a mesh that
 * was converted for a draw shortly before (another pass over the same scene), and most of the rest is what it was in the frame before.
 *
 * 1. In one stretch, that is until ld_pool_join lets the title have its memory back, the title leaves the vertices of its draws alone. A draw with the
 *    same source as one before it in the stretch takes that one's vertices: no conversion, no look at the source.
 * 2. A mesh met again in the next frames gets a place in the store: a part at the end of the vertex buffer (of each frame set its own, so the card is
 *    never still reading what is written). The draw is then recorded with that place at once; the helper takes a hash of the source and converts only
 *    if it is not the one the place was made from. In one turn of the frame set a place serves one stretch only: a later one in the same frame could
 *    find other vertices at the source, and gets a place of its own.
 *
 * What changes all the time goes the old way, without a hash. A full store takes nothing more, and is emptied when the frame set's turn comes.
 *
 * LD_GEOM_STORE=<MB for each frame set>: 0 = off, and no sharing in a stretch either. Not set: 128.
 * LD_DIRECT_VERIFY=1 compares every vertex a draw is given with a fresh conversion (slow). LD_GEOM_STATS=1: [store] line every 300 frames. */

#include <intrin.h>
#include <wmmintrin.h>

enum { GEOM_BUCKETS = 4096, GEOM_WAYS = 8, GEOM_CHUNKS = 65536, GEOM_SHARED = 8192, GEOM_AGAIN = 4 };
enum { GEOM_SEEN = 0, GEOM_HELD, GEOM_MOVING };
typedef struct { u32 check, at, chunks, turn, frame, until; volatile LONG changed; LONG known; u8 state, streak; } geom_entry;
typedef struct { __declspec(align(64)) u64 key[GEOM_WAYS]; geom_entry e[GEOM_WAYS]; } geom_bucket;
typedef struct { geom_bucket* bucket; u64* hash; u32 used, chunks, emptied; int full; } geom_store;
static geom_store s_geom[2];
static struct { u64 key, epoch; u32 check, turn, at; } s_geom_shared[GEOM_SHARED];
static struct { u64 draws[4], bytes[4]; volatile LONG64 kept, made; u32 since, emptied; } s_geom_n;      /* new, in the stretch, held, moving */

static u32 ld_geom_store_bytes(void)
{
    static int mb = -1;
    if (mb < 0) {
        const char* e = getenv("LD_GEOM_STORE");
        mb = e && *e ? atoi(e) : 128;
        int cpu[4]; __cpuid(cpu, 1);
        if (mb < 0 || !(cpu[2] >> 25 & 1)) mb = 0;                        /* no AES in the processor */
        if (mb > 1024) mb = 1024;
        fprintf(stderr, "[live-draw] store for converted vertices: %d MB for each frame set (LD_GEOM_STORE)\n", mb);
    }
    return (u32)mb << 20;
}

/* ---- the hash: 8 lanes of 16 bytes, an AES round for each piece ---- */
typedef struct { __m128i v[8]; } geom_hash;
__attribute__((target("aes"))) static void geom_hash_begin(geom_hash* h)
{
    for (int i = 0; i < 8; i++) h->v[i] = _mm_set_epi64x((long long)(0x9E3779B97F4A7C15ull * (u32)(i + 1)), (long long)(0xC2B2AE3D27D4EB4Full * (u32)(i + 11)));
}
__attribute__((target("aes"))) static void geom_hash_add(geom_hash* h, const u8* p, size_t n)
{
    __m128i a = h->v[0], b = h->v[1], c = h->v[2], d = h->v[3], e = h->v[4], f = h->v[5], g8 = h->v[6], k = h->v[7];
    const u64 all = n;
#define GEOM_IN(i) _mm_loadu_si128((const __m128i*)(p + 16 * (i)))
    for (; n >= 128; n -= 128, p += 128) {
        a = _mm_aesenc_si128(a, GEOM_IN(0)); b = _mm_aesenc_si128(b, GEOM_IN(1)); c = _mm_aesenc_si128(c, GEOM_IN(2)); d = _mm_aesenc_si128(d, GEOM_IN(3));
        e = _mm_aesenc_si128(e, GEOM_IN(4)); f = _mm_aesenc_si128(f, GEOM_IN(5)); g8 = _mm_aesenc_si128(g8, GEOM_IN(6)); k = _mm_aesenc_si128(k, GEOM_IN(7));
    }
    for (; n >= 16; n -= 16, p += 16) { const __m128i t = _mm_aesenc_si128(a, GEOM_IN(0)); a = b; b = c; c = d; d = e; e = f; f = g8; g8 = k; k = t; }
#undef GEOM_IN
    if (n) { u8 rest[16] = {0}; memcpy(rest, p, n); b = _mm_aesenc_si128(b, _mm_loadu_si128((const __m128i*)rest)); }
    a = _mm_aesenc_si128(a, _mm_cvtsi64_si128((long long)all));      /* so that where one part ends counts too */
    h->v[0] = a; h->v[1] = b; h->v[2] = c; h->v[3] = d; h->v[4] = e; h->v[5] = f; h->v[6] = g8; h->v[7] = k;
}
__attribute__((target("aes"))) static u64 geom_hash_end(const geom_hash* h, u32* more)
{
    const __m128i odd = _mm_set_epi64x(0x452821E638D01377ll, 0x13198A2E03707344ll);
    __m128i x = _mm_aesenc_si128(h->v[0], odd);
    for (int i = 1; i < 8; i++) x = _mm_aesenc_si128(_mm_aesenc_si128(x, h->v[i]), odd);
    x = _mm_aesenc_si128(_mm_aesenc_si128(x, odd), odd);
    if (more) *more = (u32)_mm_extract_epi32(x, 2);
    const u64 r = (u64)_mm_cvtsi128_si64(x); return r ? r : 1u;      /* 0 = no hash yet */
}

/* A piece of a draw, on a helper: 1 = the store has it already. */
static int geom_same(const rsx_vertex_range_attr* attr, u32 n_attr, u32 first, u32 count, u64* was, volatile LONG* changed)
{
    geom_hash h; u32 done = 0; geom_hash_begin(&h);
    for (u32 i = 0; i < n_attr; i++) {
        if ((done >> i & 1u) || !attr[i].src) continue;
        /* attributes that lie in one another's vertices: read once, as one run */
        const u8* lo = attr[i].src; const u8* hi = lo + rsx_vertex_attrib_size(attr[i].type, attr[i].size); const u32 stride = attr[i].stride;
        for (u32 k = i + 1; k < n_attr; k++) {
            if ((done >> k & 1u) || !attr[k].src || attr[k].stride != stride) continue;
            const u8* a = attr[k].src; const u8* b = a + rsx_vertex_attrib_size(attr[k].type, attr[k].size); if (a > lo) a = lo; if (b < hi) b = hi;
            if ((size_t)(b - a) <= stride) { lo = a; hi = b; done |= 1u << k; }
        }
        geom_hash_add(&h, lo + (size_t)first * stride, (size_t)(count - 1u) * stride + (size_t)(hi - lo));
    }
    const u64 now = geom_hash_end(&h, NULL);
    if (*was == now) { InterlockedAdd64(&s_geom_n.kept, count); return 1; }
    if (*was) InterlockedIncrement(changed);
    *was = now; InterlockedAdd64(&s_geom_n.made, count); return 0;
}

/* The card is through with the buffers of the frame set that is on now. */
static u32 s_geom_turn = 1;
static void ld_geom_turn(void)
{
    geom_store* s = &s_geom[s_ld_set_now]; s_geom_turn++;
    if (!s->full || g_ld_frames - s->emptied < 300u) return;
    for (u32 b = 0; b < GEOM_BUCKETS; b++) memset(s->bucket[b].key, 0, sizeof s->bucket[b].key);
    s->used = s->chunks = 0; s->full = 0; s->emptied = g_ld_frames; s_geom_n.emptied++;
}

static geom_entry* geom_find(geom_store* s, u64 key, u32 check)      /* NULL: no room for it */
{
    geom_bucket* b = &s->bucket[key % GEOM_BUCKETS]; int old = -1;
    for (int i = 0; i < GEOM_WAYS; i++) if (b->key[i] == key && b->e[i].check == check) return &b->e[i];
    for (int i = 0; i < GEOM_WAYS; i++) {
        if (!b->key[i]) { old = i; break; }
        if (b->e[i].state == GEOM_SEEN && (old < 0 || g_ld_frames - b->e[i].frame > g_ld_frames - b->e[old].frame)) old = i;
    }
    if (old < 0) { s->full = 1; return NULL; }
    b->key[old] = key; memset(&b->e[old], 0, sizeof b->e[old]); b->e[old].check = check; b->e[old].frame = g_ld_frames - 100u; return &b->e[old];
}

typedef struct { u32 at; int ring, commit; u64* hash; volatile LONG* changed; } geom_place;      /* ring: takes room in the ring; commit: needs a helper */
/* Where the vertices of the direct draw in s_direct are to stand. Called when the draw is certain. RSX thread. */
static geom_place ld_geom_place(u32 stride, u32 ring_at)
{
    geom_place p = { ring_at, 1, 1, NULL, NULL };
    const u32 room = ld_geom_store_bytes(), total = s_direct.count; geom_store* s = &s_geom[s_ld_set_now]; int kind = 0;
    if (!room || !stride) return p;
    struct { const u8* src; u32 stride, form; float value[4]; } id[RSX_DSP_NUM_VERTEX_ATTR]; geom_hash h; u32 check;
    memset(id, 0, s_direct.n_attr * sizeof id[0]);
    for (u32 i = 0; i < s_direct.n_attr; i++) {
        const rsx_vertex_range_attr* a = &s_direct.attr[i];
        if (a->src) { id[i].src = a->src; id[i].stride = a->stride; id[i].form = 1u | (u32)a->type << 8 | (u32)a->size << 16; }
        else memcpy(id[i].value, a->value, 16);
    }
    geom_hash_begin(&h); geom_hash_add(&h, (const u8*)id, s_direct.n_attr * sizeof id[0]); geom_hash_add(&h, (const u8*)&total, 4);
    const u64 first = geom_hash_end(&h, &check); u64 key = first;
    const u32 sh = (u32)(key >> 40) % GEOM_SHARED;
    if (s_geom_shared[sh].key == key && s_geom_shared[sh].check == check && s_geom_shared[sh].epoch == s_pool_epoch && s_geom_shared[sh].turn == s_geom_turn) {
        p.at = s_geom_shared[sh].at; p.ring = p.commit = 0; kind = 1;
    } else {
        if (!s->bucket) {
            s->bucket = (geom_bucket*)_aligned_malloc(GEOM_BUCKETS * sizeof(geom_bucket), 64); s->hash = (u64*)malloc(GEOM_CHUNKS * sizeof(u64));
            if (!s->bucket || !s->hash) { _aligned_free(s->bucket); s->bucket = NULL; free(s->hash); s->hash = NULL; return p; }
            memset(s->bucket, 0, GEOM_BUCKETS * sizeof(geom_bucket));
        }
        geom_entry* e = NULL;
        for (u32 again = 0; again < GEOM_AGAIN; again++, key += 0x9E3779B97F4A7C15ull) {      /* the 2nd, 3rd .. stretch that draws it in this turn */
            e = geom_find(s, key ? key : 1u, check);
            if (!e || e->turn != s_geom_turn) break;
            if (e->state == GEOM_MOVING) { e = NULL; break; }
            if (again == GEOM_AGAIN - 1u) e = NULL;
        }
        if (e) {
            const u32 pieces = (total + LD_POOL_CHUNK - 1u) / LD_POOL_CHUNK;
            if (e->state == GEOM_SEEN && g_ld_frames - e->frame <= 4u) {
                const u64 at = ((u64)VERT_BUFFER_SIZE + s->used + stride - 1u) / stride * stride, end = at + (u64)total * stride;
                if (end > (u64)VERT_BUFFER_SIZE + room || s->chunks + pieces > GEOM_CHUNKS) s->full = 1;
                else {
                    e->state = GEOM_HELD; e->at = (u32)at; e->chunks = s->chunks; e->changed = e->known = 0; e->streak = 0;
                    memset(s->hash + s->chunks, 0, pieces * sizeof(u64)); s->used = (u32)(end - VERT_BUFFER_SIZE); s->chunks += pieces;
                }
            } else if (e->state == GEOM_MOVING && (LONG)(g_ld_frames - e->until) >= 0) { e->state = GEOM_HELD; e->known = e->changed; e->streak = 0; }
            else if (e->state == GEOM_HELD) {
                if (e->changed != e->known) { e->known = e->changed; e->streak++; } else e->streak = 0;
                if (e->streak >= 3) { e->state = GEOM_MOVING; e->until = g_ld_frames + 120u; }
            }
            e->turn = s_geom_turn; e->frame = g_ld_frames;
            if (e->state == GEOM_HELD) { p.at = e->at; p.ring = 0; p.hash = s->hash + e->chunks; p.changed = &e->changed; kind = 2; }
            else if (e->state == GEOM_MOVING) kind = 3;
        }
        s_geom_shared[sh].key = first; s_geom_shared[sh].check = check; s_geom_shared[sh].epoch = s_pool_epoch; s_geom_shared[sh].turn = s_geom_turn; s_geom_shared[sh].at = p.at;
    }
    s_geom_n.draws[kind]++; s_geom_n.bytes[kind] += (u64)total * stride;
    return p;
}

static void ld_geom_say(void)
{
    const u32 n = g_ld_frames - s_geom_n.since; if (n < 300u) return;
    const double f = n, mb = 1048576.0 * f, all = (double)(s_geom_n.kept + s_geom_n.made);
    fprintf(stderr, "[store] frame %u, a frame: %.0f draws %.1f MB the old way, %.0f %.1f MB as a draw just before, %.0f %.1f MB from the store (%.0f%% unchanged), %.0f %.1f MB changing all the time; store %.0f and %.0f MB, emptied %u times\n",
            g_ld_frames, s_geom_n.draws[0] / f, s_geom_n.bytes[0] / mb, s_geom_n.draws[1] / f, s_geom_n.bytes[1] / mb, s_geom_n.draws[2] / f, s_geom_n.bytes[2] / mb,
            all ? 100.0 * (double)s_geom_n.kept / all : 0.0, s_geom_n.draws[3] / f, s_geom_n.bytes[3] / mb, s_geom[0].used / 1048576.0, s_geom[1].used / 1048576.0, s_geom_n.emptied);
    memset(&s_geom_n, 0, sizeof s_geom_n); s_geom_n.since = g_ld_frames;
}
