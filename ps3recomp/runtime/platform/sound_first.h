/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The threads that make the sound go before all others, also where one of them has to wait for a lock.
 *
 * A block of sound passes through many hands: the title's timer, its driver, SPURS, the mixer, the way to the device. Together they need a fraction of one
 * processor, but Windows sees only threads like any other and may let each of them wait for a whole time slice. sound_first() puts one ahead of everything.
 *
 * That alone does not help against a lock: when the thread that holds it has lost its processor, the sound waits until that one gets its turn again. So the
 * waiting thread lends it its own priority:
 *     sound_loan loan = { 0 };   ... in the loop that waits: sound_lend(&loan, <thread id of the holder>);   ... has the lock: sound_loan_over(&loan);
 * and who lets go of a lock others sleep on calls sound_loan_back() behind that.
 *
 * What is lent stands in one table, a word for each borrower: its thread id and its own priority. Whoever takes the word out, the borrower or the lender, and
 * only that one, puts the priority back; so there is no lock in here, and nobody waits for anybody. A place that is taken means that someone lends already.
 * SOUND_FIRST=0 switches all of it off, to compare. */
#ifndef PS3_SOUND_FIRST_H
#define PS3_SOUND_FIRST_H
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <stdlib.h>
#pragma comment(lib, "synchronization.lib")
#ifdef __cplusplus
extern "C" {
#endif

enum { SOUND_LOANS = 512 };
__declspec(selectany) volatile LONG64 g_sound_loans[SOUND_LOANS] = { 0 };      /* thread id << 8 | its own priority + 128 */
__declspec(selectany) volatile LONG64 g_sound_waited = 0;                       /* the longest wait since somebody looked: us << 36 | which lock << 32 | who held it */
__declspec(selectany) volatile LONG g_sound_first_off = -1;
enum { SOUND_WAIT_LINE, SOUND_WAIT_PORTS };

static __inline int sound_first_on(void) { if (g_sound_first_off < 0) { const char* const e = getenv("SOUND_FIRST"); g_sound_first_off = e && *e == '0'; } return !g_sound_first_off; }
static __inline void sound_first(void* thread) { if (sound_first_on()) SetThreadPriority(thread ? (HANDLE)thread : GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL); }
static __inline int sound_is_first(void) { return GetThreadPriority(GetCurrentThread()) > THREAD_PRIORITY_HIGHEST; }

typedef struct { HANDLE to; LONG64 word; } sound_loan;
static __inline volatile LONG64* sound_loan_place(DWORD thread) { return &g_sound_loans[thread / 4u % SOUND_LOANS]; }      /* Windows' thread ids are multiples of 4 */
static __inline void sound_loan_settle(HANDLE borrower, LONG64 word)
{
    if (InterlockedCompareExchange64(sound_loan_place((DWORD)(word >> 8)), 0, word) == word) SetThreadPriority(borrower, (int)(word & 0xFF) - 128);
}
static __inline void sound_loan_over(sound_loan* l)
{
    if (l->to) { sound_loan_settle(l->to, l->word); CloseHandle(l->to); l->to = NULL; }
}
static __inline void sound_loan_back(void)
{
    const DWORD me = GetCurrentThreadId(); const LONG64 word = *sound_loan_place(me); if ((DWORD)(word >> 8) == me) sound_loan_settle(GetCurrentThread(), word);
}
static __declspec(noinline) void sound_lend(sound_loan* l, DWORD holder)
{
    volatile LONG64* const at = sound_loan_place(holder); HANDLE h; int own;
    if (l->to && (DWORD)(l->word >> 8) == holder && *at == l->word) return;      /* it still has it */
    sound_loan_over(l);
    if (!holder || holder == GetCurrentThreadId() || !sound_first_on() || !sound_is_first() || !(h = OpenThread(THREAD_QUERY_LIMITED_INFORMATION | THREAD_SET_LIMITED_INFORMATION, FALSE, holder))) return;
    own = GetThreadPriority(h); l->word = (LONG64)holder << 8 | (LONG64)((own + 128) & 0xFF);
    if (own <= THREAD_PRIORITY_HIGHEST && !InterlockedCompareExchange64(at, l->word, 0)) {
        SetThreadPriority(h, THREAD_PRIORITY_TIME_CRITICAL);
        if (*at == l->word) { l->to = h; return; }
        SetThreadPriority(h, own);      /* it let go and gave back before it had anything */
    }
    CloseHandle(h);
}

static __inline LONGLONG sound_clock(void) { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart; }
static __declspec(noinline) void sound_has_waited(int lock, DWORD holder, LONGLONG since)
{
    LARGE_INTEGER hz; LONG64 us, was; QueryPerformanceFrequency(&hz); us = (sound_clock() - since) * 1000000 / hz.QuadPart; if (us < 1000 || !sound_is_first()) return;
    if (us > 0x3FFFFFF) us = 0x3FFFFFF;
    while ((was = g_sound_waited) >> 36 < us && InterlockedCompareExchange64(&g_sound_waited, us << 36 | (LONG64)lock << 32 | holder, was) != was) {}
}

/* A lock for a few instructions, all 0 in the beginning. owner: the thread that has it. */
typedef struct { volatile LONG owner, asleep; } sound_lock;
static __declspec(noinline) void sound_lock_wait(sound_lock* l, int name)
{
    const LONG me = (LONG)GetCurrentThreadId(); const LONGLONG since = sound_clock(); sound_loan loan = { NULL, 0 }; LONG has = 0, last = 0;
    for (int i = 0; i < 1000; i++) { YieldProcessor(); if (!l->owner && !InterlockedCompareExchange(&l->owner, me, 0)) return; }
    InterlockedIncrement(&l->asleep);
    while ((has = InterlockedCompareExchange(&l->owner, me, 0)) != 0) { last = has; sound_lend(&loan, (DWORD)has); WaitOnAddress(&l->owner, &has, sizeof has, 2); }
    InterlockedDecrement(&l->asleep); sound_loan_over(&loan); sound_has_waited(name, (DWORD)last, since);
}
static __inline void sound_lock_take(sound_lock* l, int name) { if (InterlockedCompareExchange(&l->owner, (LONG)GetCurrentThreadId(), 0)) sound_lock_wait(l, name); }
static __inline void sound_lock_give(sound_lock* l) { InterlockedExchange(&l->owner, 0); if (l->asleep) { WakeByAddressAll((void*)&l->owner); sound_loan_back(); } }

#ifdef __cplusplus
}
#endif
#else
static inline void sound_first(void* thread) { (void)thread; }
#endif
#endif
