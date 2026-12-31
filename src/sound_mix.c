/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The sound mix on several threads.
 *
 * The title mixes 10.7 ms of sound at a time: a list of about 80 jobs for a job manager (module B3523C4B17650EF8) on one SPU, so on one thread here.
 * In a full battle that thread needs longer than 10.7 ms, and the sound breaks. Most of the time goes into the jobs of the voices, 4 voices in each:
 * they stand together in the list (twice, the list holds two blocks) and have nothing to do with each other, except that each adds its voices to the
 * same few buses. So the voices of a block are shared out: the mix thread and its helpers each take the next job that nobody has.
 *
 * A job is always the title's own code, run by the title's own job manager. What we give it is a list of our own with that one job in it; list, its head
 * and the head of SPURS exist only in the answers to the transfers of that thread (look()), never in the title's memory. What a voices' job writes goes
 * into a log. When all are done the mix thread puts the logs into the title's memory in the order of the list.
 *
 * The buses: the title fetches one, adds a voice, writes it back, adds the next. For us the fetch gives silence, and after each writing the job's copy is
 * silent again: so the log holds each voice by itself, and the mix thread adds them one after the other, in the same order and with the same rounding as
 * the title would have. The fetch and the writing are known by the place in the title's code they come from (BUS_GET, BUS_PUT), which is compared first.
 *
 * What can go wrong costs time, never sound: a job that read what a job before it in the block has written (clash); one that would write over what the
 * title has changed since the job read it (changed); a log without room; a helper that Windows has taken off its processor: the mix thread then does that
 * job itself, in its turn, straight in the title's memory.
 *
 * TM_MIX_THREADS=<1..4>: threads in all, 1 = as the title has it. Not set: 4 from 12 logical processors, 3 from 6, 2 from 4.
 * TM_MIX_WHEN=<ms>: a processor with few cores needs them for the picture (4 cores: 7% of the frame rate), so there the helpers come only when a list has
 * taken longer than this, and stay for 10 s after the last such list. 0 = always. Not set: 0 from 12 logical processors, else 8.
 * TM_MIX_CHECK=<n>: a test: in every n-th list each log is compared with what the job writes in its turn.
 * [mix] line, twice a minute: how long a list took, and what was not as usual. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <immintrin.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "spu_context.h"
#include "spu_coherency.h"
#pragma comment(lib, "synchronization.lib")

typedef void (*Entry)(spu_context*);
extern uint8_t* vm_base;
extern int (*g_spurs_sound_run)(Entry fn, int image_id, const uint8_t* pm, uint32_t pm_size, uint64_t data, uint32_t wid, uint32_t ea, uint32_t spu_num);      /* cellSpurs.c */
extern SPU_THREAD_LOCAL int (*g_spu_dma_hook)(spu_context*, uint32_t lsa, uint32_t ea, uint32_t size, uint32_t cmd);                                            /* spu_channels.c */
int spu_run_policy_module(Entry entry, int image_id, const uint8_t* pm, uint32_t pm_size, uint64_t data, uint32_t wid, uint32_t ea, uint32_t spu_num);
int spu_run_with_halt(Entry, spu_context*);
extern SPU_THREAD_LOCAL volatile unsigned g_spurs_pm_polls;

enum { LANES = 4, MOST = 510, LINE = 128, FEW = 3 };                       /* MOST: jobs in a list; FEW: so many voices' jobs stay with the mix thread */
enum { VOICES = 0x1D010, JOB = 0x00A00001, CODE_AT = 0x4000 };             /* the voices' job, by where it begins; a job in the list; where its program lies in the local store */
enum { BUS_GET = 0x16EA0, BUS_PUT = 0x17D50 };                             /* where the program goes on after it has fetched or written a bus */
enum { EVENTS = 400, GETS = 400, ARENA = 12 << 20, SHADOWS = 6, BUS_MOST = 0x4000 };
enum { HEAD_LIST = 8, HEAD_LISTS = 0x30, HEAD_ROWS = 0x40 };               /* in the list's head: which of its two lists is on, where they are, a row for each: taken | loaded, then the job each SPU is at */
enum Kind { PUT, BUS_IN, BUS_OUT };
#define NOTHING 0xFFFFFFFFu

typedef struct { uint32_t kind, lsa, ea, size, at; } Event;                /* at: of its bytes in the lane's room */
typedef struct { int n, ngets, bad; Event e[EVENTS]; struct { uint32_t ea, size, at; } get[GETS]; } Log;
typedef struct Lane {
    spu_context* ctx; int fresh; uint8_t head[LINE], spurs[LINE]; uint8_t* list; uint32_t list_ea, list_size, head_ea;
    Log* log; Log* logs; uint8_t* room; uint32_t used; uint32_t gen; int nlogs;
} Lane;
/* the title's job manager and what SPURS starts it with */
typedef struct { Entry fn; int image; const uint8_t* program; uint32_t size, wid, ea; uint64_t data; } Manager;
static Manager s_manager;
static Lane s_lane[LANES]; static __declspec(thread) Lane* t_lane; static int s_threads, s_check, s_track; static double s_when;

/* one block of voices: the jobs and who has which. What is known of a job is one word, so that it changes at once: whoever comes late, with a block that is
 * over or a job the mix thread has done itself, changes nothing */
enum State { NONE, BUSY, READY, BAD, OURS };
typedef union { struct { uint8_t state, lane; uint16_t log; uint32_t block; }; LONG64 word; } Ticket;      /* whose it is, and which of his logs holds it */
typedef union { struct { uint32_t left, block; }; LONG64 word; } Claim;                                    /* how many jobs of the block nobody has yet */
static LONG64 ticket(uint32_t block, enum State state, int lane, int log) { const Ticket t = { { (uint8_t)state, (uint8_t)lane, (uint16_t)log, block } }; return t.word; }
static volatile LONG64 s_claim, s_state[MOST]; static uint64_t s_job[MOST];
#define PATIENCE 1.0      /* ms: a job takes 0.2 to 0.7; a helper that is behind has lost its processor */
static volatile LONG s_gen; static int s_njobs;
static struct { ULONGLONG since; int lists, alone, blocks, jobs, helped, clash, changed, late, bad, lost, moved; double ms, worst, voices; long long words, off, state, state_off; double diff, loud; } s_c;

static uint32_t rd32(const uint8_t* p) { uint32_t v; memcpy(&v, p, 4); return _byteswap_ulong(v); }
static void wr32(uint8_t* p, uint32_t v) { v = _byteswap_ulong(v); memcpy(p, &v, 4); }
static double now_ms(void) { LARGE_INTEGER count, second; QueryPerformanceFrequency(&second); QueryPerformanceCounter(&count); return 1000.0 * (double)count.QuadPart / (double)second.QuadPart; }

/* ---- what has been written since the block began, by lines ---- */
static uint64_t s_bits[1 << 19]; static uint32_t s_lines[16384]; static int s_nlines;
static void forget(void) { if (s_nlines > 16384) memset(s_bits, 0, sizeof s_bits); else for (int i = 0; i < s_nlines; i++) s_bits[s_lines[i] >> 6] = 0; s_nlines = 0; }
static void wrote(uint32_t ea, uint32_t size)
{
    for (uint32_t line = ea / LINE, end = (ea + size + LINE - 1) / LINE; line < end; line++) {
        const uint64_t bit = 1ull << line % 64; if (s_bits[line / 64] & bit) continue;
        s_bits[line / 64] |= bit; if (s_nlines < 16384) s_lines[s_nlines] = line; s_nlines++;
    }
}
static int written(uint32_t ea, uint32_t size) { for (uint32_t line = ea / LINE, end = (ea + size + LINE - 1) / LINE; line < end; line++) if (s_bits[line / 64] & 1ull << line % 64) return 1; return 0; }

/* ---- the transfers of a lane ---- */
static Event* event(Lane* l, uint32_t kind, uint32_t lsa, uint32_t ea, uint32_t size)
{
    Log* g = l->log; const uint32_t need = kind == BUS_IN ? 0 : (size + 63) & ~63u;
    if (g->n >= EVENTS || l->used + need > ARENA) { g->bad = 1; return NULL; }
    Event* e = &g->e[g->n++]; *e = (Event){ kind, lsa, ea, size, l->used }; l->used += need; return e;
}
static int look(spu_context* c, uint32_t lsa, uint32_t ea, uint32_t size, uint32_t cmd)
{
    Lane* l = t_lane; uint8_t* ls = c->ls + lsa; cmd &= 0xFFFF;
    if (!l) return 0;
    if (cmd >= 0x80) {                                                     /* one line, all or nothing */
        uint8_t* own = ea == l->head_ea ? l->head : ea - s_manager.ea < 0x2000 ? l->spurs : NULL;
        if (!own) { if (l->log) l->log->bad = 1; return 0; }
        if (cmd == 0xD0) { if (own == l->spurs) memcpy(own, vm_base + ea, LINE); memcpy(ls, own, LINE); c->atomic_stat = 4; }
        else { memcpy(own, ls, LINE); c->atomic_stat = cmd == 0xB4 ? 0 : 2; }
        return 1;
    }
    if ((cmd & 0xF0) == 0x40) {
        if (ea - l->list_ea < l->list_size) { const uint32_t n = l->list_size - (ea - l->list_ea); memset(ls, 0, size); memcpy(ls, l->list + (ea - l->list_ea), size < n ? size : n); return 1; }
        Log* g = l->log; if (!g) return 0;
        if (c->gpr[0]._u32[0] == BUS_GET) { memset(ls, 0, size); event(l, BUS_IN, lsa, ea, size); if (size > BUS_MOST) g->bad = 1; return 1; }
        int own = 0;
        for (int i = 0; i < g->n; i++) if (g->e[i].kind == PUT && g->e[i].ea < ea + size && ea < g->e[i].ea + g->e[i].size) {      /* what this job has written itself */
            const Event* e = &g->e[i]; const uint32_t a = e->ea > ea ? e->ea : ea, z = e->ea + e->size < ea + size ? e->ea + e->size : ea + size;
            if (!own++) memcpy(ls, vm_base + ea, size);
            memcpy(ls + (a - ea), l->room + e->at + (a - e->ea), z - a);
        }
        const uint32_t need = (size + 63) & ~63u;
        if (g->ngets >= GETS || l->used + need > ARENA) { g->bad = 1; return own != 0; }
        g->get[g->ngets].ea = ea; g->get[g->ngets].size = size; g->get[g->ngets++].at = own ? NOTHING : l->used;
        if (!own) { memcpy(l->room + l->used, vm_base + ea, size); l->used += need; }
        return own != 0;
    }
    if ((cmd & 0xF0) == 0x20) {
        if (!l->log) { if (s_track) wrote(ea, size); return 0; }
        const int bus = c->gpr[0]._u32[0] == BUS_PUT; Event* e = event(l, bus ? BUS_OUT : PUT, lsa, ea, size);
        if (e) memcpy(l->room + e->at, ls, size);
        if (bus) memset(ls, 0, size);
        return 1;
    }
    if (l->log) l->log->bad = 1;                                           /* nothing else is known from these jobs */
    return 0;
}

/* ---- some jobs, by the title's job manager on this lane: 1 = through to the end ---- */
static int run_jobs(Lane* l, const uint64_t* job, int n, Log* log)
{
    spu_context* c = l->ctx; const uint8_t* real = vm_base + (uint32_t)s_manager.data;
    if (l->fresh) { spu_coh_unregister(c); spu_mfc_release(c); memset(c, 0, sizeof *c); spu_context_init(c, 0); memcpy(c->ls + 0xA00, s_manager.program, s_manager.size); l->fresh = 0; }
    c->image_id = s_manager.image; c->policy_mode = 1;
    l->head_ea = (uint32_t)s_manager.data; memcpy(l->head, real, LINE); l->list_ea = rd32(real + HEAD_LISTS); l->list_size = (uint32_t)((n * 8 + 8 + LINE - 1) & ~(LINE - 1));
    memset(l->list, 0, l->list_size); memcpy(l->list, job, (size_t)n * 8);
    wr32(l->head + HEAD_LIST, 0); wr32(l->head + HEAD_ROWS, 0); memset(l->head + HEAD_ROWS + 4, 0xFF, 12);
    uint8_t* ls = c->ls; memcpy(ls + 0x100, vm_base + s_manager.ea, 0x80);      /* the SPURS kernel's block: as spurs_policy.c fills it */
    static const uint32_t at[] = { 0x1C0, 0x1C4, 0x1C8, 0x1CC, 0x1D0, 0x1D4, 0x1D8, 0x1DC, 0x1E0, 0x1E4 }; const uint32_t v[] = { 0, s_manager.ea, 0, 8, 0, 0xA00, s_manager.wid, s_manager.wid, SPURS_PM_EXIT_TO_KERNEL_LS, SPURS_PM_SELECT_WORKLOAD_LS };
    for (int i = 0; i < 10; i++) wr32(ls + at[i], v[i]);
    memset(&c->gpr[4], 0, sizeof c->gpr[4]);
    c->gpr[0]._u32[0] = SPURS_PM_EXIT_TO_KERNEL_LS; c->gpr[1]._u32[0] = 0x3FFB0; c->gpr[3]._u32[0] = 0x100; c->gpr[4]._u32[0] = (uint32_t)(s_manager.data >> 32); c->gpr[4]._u32[1] = (uint32_t)s_manager.data; c->gpr[5]._u32[0] = 0;
    l->log = log; t_lane = l; g_spu_dma_hook = look;
    spu_run_with_halt(s_manager.fn, c);
    g_spu_dma_hook = NULL; t_lane = NULL; l->log = NULL;
    const int through = (c->pc & SPU_LS_MASK) == SPURS_PM_EXIT_TO_KERNEL_LS && rd32(l->head + HEAD_ROWS) == (uint32_t)(n << 16 | n) && rd32(l->head + HEAD_ROWS + 4) == 0xFFFFFFFFu;
    if (!through) l->fresh = 1;
    return through;
}

/* ---- a log into the title's memory ---- */
static void put(uint32_t ea, const uint8_t* from, uint32_t size)
{
    memcpy(vm_base + ea, from, size);
    for (uint32_t a = ea & ~127u; a < ea + size; a += 128) if (spu_coh_is_reserved(a)) { spu_lockline_lock(); spu_coh_notify_write(a); spu_lockline_unlock(); }
}
__attribute__((target("avx2"))) static void add(uint8_t* sum, const uint8_t* voice, uint32_t size)
{
    const __m256i sw = _mm256_setr_epi8(3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12, 3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12);
    for (uint32_t i = 0; i + 32 <= size; i += 32) {
        const __m256 a = _mm256_castsi256_ps(_mm256_shuffle_epi8(_mm256_loadu_si256((const __m256i*)(sum + i)), sw)), b = _mm256_castsi256_ps(_mm256_shuffle_epi8(_mm256_loadu_si256((const __m256i*)(voice + i)), sw));
        _mm256_storeu_si256((__m256i*)(sum + i), _mm256_shuffle_epi8(_mm256_castps_si256(_mm256_add_ps(a, b)), sw));
    }
}
static int merge(const Log* g, const uint8_t* room)                        /* 0: a bus was written that was not fetched (nothing has been done then) */
{
    static __declspec(align(64)) uint8_t copy[SHADOWS][BUS_MOST]; uint32_t lsa[SHADOWS]; int n = 0;
    for (int i = 0; i < g->n; i++) {
        const Event* e = &g->e[i]; int k = 0;
        if (e->kind == PUT) continue;
        while (k < n && lsa[k] != e->lsa) k++;
        if (e->kind == BUS_IN ? k == SHADOWS || (e->size & 31) : k == n) return 0;
        if (k == n) lsa[n++] = e->lsa;
    }
    n = 0; const unsigned mode = _mm_getcsr(); _mm_setcsr((mode | 0x1F80) | 0xE040);      /* rounds as an SPU does */
    for (int i = 0; i < g->n; i++) {
        const Event* e = &g->e[i]; int k = 0;
        if (e->kind != BUS_IN) wrote(e->ea, e->size);
        if (e->kind == PUT) { put(e->ea, room + e->at, e->size); continue; }
        while (k < n && lsa[k] != e->lsa) k++;
        if (e->kind == BUS_IN) { if (k == n) lsa[n++] = e->lsa; memcpy(copy[k], vm_base + e->ea, e->size); }
        else { add(copy[k], room + e->at, e->size); put(e->ea, copy[k], e->size); }
    }
    _mm_setcsr(mode); return 1;
}
static int clash(const Log* g) { for (int i = 0; i < g->ngets; i++) if (written(g->get[i].ea, g->get[i].size)) return 1; return 0; }

static int changed(const Log* g, const uint8_t* room)
{
    for (int i = 0; i < g->ngets; i++) if (g->get[i].at != NOTHING)
        for (int k = 0; k < g->n; k++) if (g->e[k].kind == PUT && g->e[k].ea < g->get[i].ea + g->get[i].size && g->get[i].ea < g->e[k].ea + g->e[k].size) {
            if (memcmp(vm_base + g->get[i].ea, room + g->get[i].at, g->get[i].size)) return 1;
            break;
        }
    return 0;
}
/* for the check: did it read what stands there now? */
static int same_input(const Log* g, const uint8_t* room) { for (int i = 0; i < g->ngets; i++) if (g->get[i].at != NOTHING && memcmp(vm_base + g->get[i].ea, room + g->get[i].at, g->get[i].size)) return 0; return 1; }

/* TM_MIX_CHECK: the log goes in, what it made is kept, memory goes back, the job runs in its turn, and both are compared */
static int compare(const Log* g, const uint8_t* room, uint64_t job)
{
    static uint8_t* was, * is; if (!was) { was = malloc(ARENA); is = malloc(ARENA); if (!was || !is) return 0; }
    if (!same_input(g, room)) { s_c.moved++; return merge(g, room); }
    for (int i = 0; i < g->n; i++) memcpy(was + g->e[i].at, vm_base + g->e[i].ea, g->e[i].kind == BUS_IN ? 0 : g->e[i].size);
    if (!merge(g, room)) return 0;
    for (int i = 0; i < g->n; i++) memcpy(is + g->e[i].at, vm_base + g->e[i].ea, g->e[i].kind == BUS_IN ? 0 : g->e[i].size);
    for (int i = 0; i < g->n; i++) memcpy(vm_base + g->e[i].ea, was + g->e[i].at, g->e[i].kind == BUS_IN ? 0 : g->e[i].size);
    if (!run_jobs(&s_lane[0], &job, 1, NULL)) return 1;
    for (int i = 0; i < g->ngets; i++) if (g->get[i].at != NOTHING) {      /* the title may have changed it while the job ran again */
        int put = 0; for (int k = 0; k < g->n && !put; k++) put = g->e[k].kind == PUT && g->e[k].ea < g->get[i].ea + g->get[i].size && g->get[i].ea < g->e[k].ea + g->e[k].size;
        if (!put && memcmp(vm_base + g->get[i].ea, room + g->get[i].at, g->get[i].size)) { s_c.moved++; return 1; }
    }
    for (int i = 0; i < g->n; i++) {
        const Event* e = &g->e[i]; if (e->kind == BUS_IN) continue;
        for (uint32_t k = 0; k + 4 <= e->size; k += 4) {
            const uint32_t a = rd32(is + e->at + k), b = rd32(vm_base + e->ea + k);
            if (e->kind == PUT) { s_c.state++; s_c.state_off += a != b; continue; }
            float x, y; memcpy(&x, &a, 4); memcpy(&y, &b, 4); s_c.words++; s_c.off += a != b;
            const double d = (double)x - y; if (d > s_c.diff) s_c.diff = d; if (-d > s_c.diff) s_c.diff = -d; if (y > s_c.loud) s_c.loud = y;
        }
    }
    return 1;
}

/* ---- the voices of one block ---- */
static int turn(int i, LONG64 from, LONG64 to) { return InterlockedCompareExchange64(&s_state[i], to, from) == from; }
static int take(uint32_t gen)      /* the next job that nobody has; -1: none in this block */
{
    for (;;) {
        Claim now, next; now.word = s_claim; if (now.block != gen || !now.left) return -1;
        next = now; next.left--; if (InterlockedCompareExchange64(&s_claim, next.word, now.word) == now.word) return s_njobs - (int)now.left;
    }
}
static void hand_over(uint32_t gen, int wait);
static int share(Lane* l, uint32_t gen)
{
    int did = 0;
    if (l->gen != gen) { l->gen = gen; l->used = 0; l->nlogs = 0; }
    for (int i; (i = take(gen)) >= 0; did++) {
        const int me = (int)(l - s_lane), at = l->nlogs++; Log* g = &l->logs[at]; g->n = g->ngets = g->bad = 0;
        if (!turn(i, ticket(gen, NONE, 0, 0), ticket(gen, BUSY, me, at))) return did;
        const uint64_t job = s_job[i];
        if (!run_jobs(l, &job, 1, g)) g->bad = 1;
        turn(i, ticket(gen, BUSY, me, at), ticket(gen, g->bad ? BAD : READY, me, at));
        if (!me) hand_over(gen, 0);
    }
    return did;
}
static DWORD WINAPI helper(LPVOID p)
{
    Lane* l = p; LONG seen = s_gen; { ULONG room = 256 * 1024; SetThreadStackGuarantee(&room); } SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    { const char* e = getenv("SPURS_PM_AFFINITY"); DWORD_PTR all, sys; const DWORD_PTR its = e ? (DWORD_PTR)strtoull(e, NULL, 16) : 0;      /* that core is the mix thread's */
      if (its && GetProcessAffinityMask(GetCurrentProcess(), &all, &sys) && (all & ~its)) SetThreadAffinityMask(GetCurrentThread(), all & ~its); }
    for (;;) {
        while (s_gen == seen) WaitOnAddress(&s_gen, &seen, sizeof seen, INFINITE);
        seen = s_gen; share(l, (uint32_t)seen);
    }
}
static int s_at, s_ok;      /* the mix thread: the next job to go into memory */
static void hand_over(uint32_t gen, int wait)      /* the logs that are ready, in the order of the list */
{
    const int check = s_check && s_c.lists % s_check == 0;
    for (; s_at < s_njobs && s_ok; s_at++) {
        Ticket now; int st; const double from = wait ? now_ms() : 0;
        for (unsigned k = 0;; k++) {
            now.word = s_state[s_at]; st = now.state; if (st == READY || st == BAD) break;
            if (!wait) return;
            if ((k & 63) == 63 && now_ms() - from > PATIENCE && turn(s_at, now.word, ticket(gen, OURS, 0, 0))) { s_c.late++; st = OURS; break; }
            _mm_pause();
        }
        const Lane* its = &s_lane[now.lane]; const Log* g = &its->logs[now.log]; int in = 0;
        s_track = 1;
        if (st == BAD) s_c.bad++;
        else if (st == READY) { if (clash(g)) s_c.clash++; else if (changed(g, its->room)) s_c.changed++; else if (!(in = check ? compare(g, its->room, s_job[s_at]) : merge(g, its->room))) s_c.bad++; }
        if (!in) s_ok = run_jobs(&s_lane[0], &s_job[s_at], 1, NULL);
        s_track = 0;
    }
}
static int voices(const uint64_t* job, int n)
{
    const double t0 = now_ms(); const uint32_t gen = (uint32_t)s_gen + 1;
    s_njobs = n; memcpy(s_job, job, (size_t)n * 8); forget(); s_at = 0; s_ok = 1;
    for (int i = 0; i < n; i++) InterlockedExchange64(&s_state[i], ticket(gen, NONE, 0, 0));
    { const Claim all = { { (uint32_t)n, gen } }; InterlockedExchange64(&s_claim, all.word); } InterlockedExchange(&s_gen, (LONG)gen); WakeByAddressAll((void*)&s_gen);
    s_c.helped += n - share(&s_lane[0], gen); hand_over(gen, 1);
    s_c.jobs += n; s_c.blocks++; s_c.voices += now_ms() - t0; return s_ok;
}

static int is_voices(uint64_t job)
{
    const uint8_t* e = (const uint8_t*)&job; const uint32_t d = rd32(e + 4), code = rd32(vm_base + d + 12);
    if (rd32(vm_base + d + 0x70) != VOICES) return 0;
    static uint32_t good, other; if (code == good) return 1; if (code == other) return 0;
    /* brsl to the transfers, just before the two places */
    if (rd32(vm_base + code + (BUS_GET - 4 - CODE_AT)) == 0x33029380u && rd32(vm_base + code + (BUS_PUT - 4 - CODE_AT)) == 0x3300C180u) { good = code; return 1; }
    other = code; fprintf(stderr, "[mix] the voices' program at %08X is another one: mixed on one thread\n", code); return 0;
}
static void say(void)
{
    const ULONGLONG now = GetTickCount64(); if (!s_c.since) s_c.since = now;
    if (now - s_c.since < 30000 || !s_c.lists) return;
    fprintf(stderr, "[mix] %d threads: %d lists (%d without helpers), %.2f ms each, the longest %.2f, voices %.2f; %d voices' jobs, helpers did %d; again: %d clashed, %d changed, %d late, %d no log, %d lists not finished\n",
            s_threads, s_c.lists, s_c.alone, s_c.ms / s_c.lists, s_c.worst, s_c.voices / s_c.lists, s_c.jobs, s_c.helped, s_c.clash, s_c.changed, s_c.late, s_c.bad, s_c.lost);
    if (s_c.words + s_c.state) fprintf(stderr, "[mix] check: buses %lld numbers, %lld not the same, off by %g at most (loudest %g); the rest %lld, %lld not the same; %d jobs left out, the title changed what they read\n", s_c.words, s_c.off, s_c.diff, s_c.loud, s_c.state, s_c.state_off, s_c.moved);
    memset(&s_c, 0, sizeof s_c); s_c.since = now;
}

/* the one the lanes were made ready for? */
static int is_known(const Manager* m) { return m->data == s_manager.data && m->ea == s_manager.ea && m->program == s_manager.program && m->fn == s_manager.fn; }

/* in place of spu_run_policy_module for the sound's manager */
static int mix(Entry fn, int image, const uint8_t* pm, uint32_t size, uint64_t data, uint32_t wid, uint32_t ea, uint32_t spu)
{
    static uint64_t job[MOST + 1]; uint8_t* head = vm_base + (uint32_t)data; const uint32_t on = rd32(head + HEAD_LIST);
    if (spu || on > 1 || !data) return 0;
    uint8_t* row = head + HEAD_ROWS + 16 * on; const uint32_t list = rd32(head + HEAD_LISTS + 4 * on); int n = 0, many = 0;
    if (rd32(row) || !list) return 0;                                      /* not at its beginning: the title's manager goes on alone */
    for (;; n++) { if (n == MOST) return 0; memcpy(&job[n], vm_base + list + 8 * n, 8); if (!job[n]) break; if (rd32((uint8_t*)&job[n]) != JOB) return 0; many += is_voices(job[n]); }
    if (many <= FEW) return 0;
    const Manager m = { fn, image, pm, size, wid, ea, data };
    if (!is_known(&m)) for (Lane* l = s_lane; l < s_lane + s_threads; l++) l->fresh = 1;
    s_manager = m;
    static double until; const double t0 = now_ms(); const int help = s_when <= 0 || s_check || t0 < until; int done = 0;
    while (done < n) {
        const int v = help && is_voices(job[done]); int z = done + 1; while (z < n && (!help || is_voices(job[z]) == v)) z++;
        const int ok = v && z - done > FEW ? voices(job + done, z - done) : run_jobs(&s_lane[0], job + done, z - done, NULL);
        if (!ok) { s_c.lost++; done = z; break; }                          /* a job died: the title's own way loses the rest of its list, too. We go on behind it */
        done = z;
    }
    const double ms = now_ms() - t0; s_c.lists++; s_c.ms += ms; if (ms > s_c.worst) s_c.worst = ms; s_c.alone += !help; if (s_when > 0 && ms > s_when) until = now_ms() + 10000; say();
    spu_lockline_lock(); wr32(row, (uint32_t)(done << 16 | done)); memset(row + 4, 0xFF, 12); spu_coh_notify_write((uint32_t)data); spu_lockline_unlock();
    return 0;                                                              /* and the title's manager finds its list done, closes it, and does what has come since */
}

void tm_sound_mix_init(void)
{
    const char* e = getenv("TM_MIX_THREADS"), * c = getenv("TM_MIX_CHECK"); const DWORD cpus = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    s_threads = e && *e ? atoi(e) : cpus >= 12 ? 4 : cpus >= 6 ? 3 : cpus >= 4 ? 2 : 1; s_check = c ? atoi(c) : 0;
    { const char* w = getenv("TM_MIX_WHEN"); s_when = w && *w ? atof(w) : cpus >= 12 ? 0 : 8; }
    if (s_threads > LANES) s_threads = LANES;
    if (s_threads < 2 && !s_check) return;
    if (s_threads < 1) s_threads = 1;
    for (Lane* l = s_lane; l < s_lane + s_threads; l++) {
        l->ctx = _aligned_malloc(sizeof(spu_context), 64); l->list = malloc((MOST + 33) * 8); l->logs = malloc(MOST * sizeof(Log)); l->room = malloc(ARENA); l->fresh = 1;
        if (!l->ctx || !l->list || !l->logs || !l->room) { fprintf(stderr, "[mix] no memory: mixed on one thread\n"); return; }
        memset(l->ctx, 0, sizeof *l->ctx); spu_context_init(l->ctx, 0);
    }
    for (int i = 1; i < s_threads; i++) { HANDLE t = CreateThread(NULL, 16u << 20, helper, &s_lane[i], STACK_SIZE_PARAM_IS_A_RESERVATION, NULL); if (!t) { s_threads = i; break; } SetThreadDescription(t, L"sound mix helper"); CloseHandle(t); }
    g_spurs_sound_run = mix; fprintf(stderr, "[mix] the voices on %d threads%s\n", s_threads, s_when > 0 ? ", when a list takes long" : "");
}
