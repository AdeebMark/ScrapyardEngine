/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Draw distance: TM_DRAW_DISTANCE=<factor> (1 = as on the PS3, up to 8; default 2).
 *
 * The title's scene trees have a node per object, "HierLod" (func_0020CD54 prints them):
 *     +0  type 1, number of versions n, 0, 0        +4  0        +8  the object's middle
 *     +0x18  n offsets, each from its own address, to 16 bytes a version:
 *            0, distance up to which it is drawn, 0, offset to its node
 * About three in four objects of a map have one version only, with 150 to 1000 units, so they
 * appear all at once in front of the car. The distances are data of the map: they are
 * multiplied here after a load, on a thread of its own, and nothing else changes.
 * TM_DRAW_DISTANCE=ab: the factor on and off, 3 s each (boot_main.cpp s_ab_table). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern "C" { volatile int g_tm_draw_distance = 1; }

#if defined(_WIN32) && defined(TM_TITLE_BCES01400)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <unordered_map>
#include <mutex>
#include <vector>

extern "C" uint8_t* vm_base;

namespace {

float s_factor = 2;
volatile LONG s_loads;                           /* match loads asked for */

struct Dist { float own, set; };
std::unordered_map<uint32_t, Dist> s_known;      /* where a distance is, the map's value and ours */

uint32_t be(const uint8_t* p) { uint32_t v; memcpy(&v, p, 4); return _byteswap_ulong(v); }
float bef(const uint8_t* p) { const uint32_t v = be(p); float f; memcpy(&f, &v, 4); return f; }
void put(uint32_t ea, float f)
{
    uint32_t v;
    memcpy(&v, &f, 4);
    *(volatile uint32_t*)(vm_base + ea) = _byteswap_ulong(v);   /* one aligned store: a job reads the old or the new one */
}

/* The node at `a`, if it is one; everything it points to has to lie in [lo, hi). */
int node(uint32_t a, uint32_t lo, uint32_t hi, uint32_t* at)
{
    const uint8_t* p = vm_base + a;
    const uint32_t n = p[1];
    if (n < 1 || n > 16 || a + 0x18 + 20 * n > hi || be(p + 4)) return 0;
    const uint32_t first = be(p + 0x18);
    if (first < 4 * n || first > 0x60 || first & 3) return 0;
    for (uint32_t i = 0; i < n; i++) {
        if (be(p + 0x18 + 4 * i) != first + 12 * i) return 0;
        const uint32_t v = a + 0x18 + first + 16 * i;
        if (v + 16 > hi) return 0;
        const uint8_t* e = vm_base + v;
        const float d = bef(e + 4);
        if (be(e) || be(e + 8) || !(d >= 20 && d <= 200000)) return 0;
        const uint32_t child = v + 12 + be(e + 12);
        if (child < lo || child + 4 > hi || child & 3 || vm_base[child] > 0x13) return 0;
        at[i] = v + 4;
    }
    return (int)n;
}

/* Looks through the memory in use; true when a distance was found that is not ours yet. */
bool scan(void)
{
    bool fresh = false;
    for (uint64_t a = 0x40000000u; a < 0x50000000u;) {
        MEMORY_BASIC_INFORMATION m;
        if (!VirtualQuery(vm_base + a, &m, sizeof m)) break;
        const uint64_t end = (uint64_t)((uint8_t*)m.BaseAddress + m.RegionSize - vm_base);
        const uint32_t lo = (uint32_t)a, hi = (uint32_t)(end < 0x50000000u ? end : 0x50000000u);
        a = end;
        if (m.State != MEM_COMMIT || !(m.Protect & PAGE_READWRITE)) continue;
        for (uint32_t w = lo; w + 0x40 <= hi; w += 4) {
            if ((*(const uint32_t*)(vm_base + w) & 0xFFFF00FFu) != 1) continue;     /* 01 nn 00 00 */
            uint32_t at[16];
            const int n = node(w, lo, hi, at);
            for (int i = 0; i < n; i++) {
                const float d = bef(vm_base + at[i] + 0);
                const auto k = s_known.find(at[i]);
                if (k != s_known.end() && (d == k->second.set || d == k->second.own)) {
                    const float want = g_tm_draw_distance ? k->second.own * s_factor : k->second.own;
                    if (d != want) { put(at[i], want); k->second.set = want; }
                    continue;
                }
                const Dist v{ d, g_tm_draw_distance ? d * s_factor : d };
                put(at[i], v.set);
                s_known[at[i]] = v;
                fresh = true;
            }
        }
    }
    return fresh;
}

std::mutex s_asked_lock; std::vector<std::pair<uint32_t, float>> s_asked;      /* the editor moved something: the map's own distance is another one there */
void asked()
{
    std::vector<std::pair<uint32_t, float>> all; { std::lock_guard<std::mutex> l(s_asked_lock); all.swap(s_asked); }
    for (auto [at, own] : all) { const Dist v{ own, g_tm_draw_distance ? own * s_factor : own }; put(at, v.set); s_known[at] = v; }
}

DWORD WINAPI worker(LPVOID)
{
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
    LONG seen = 0;
    int on = g_tm_draw_distance;
    ULONGLONG quiet = 0;                         /* look until nothing new came for a while */
    for (;;) {
        Sleep(100); asked();
        const ULONGLONG now = GetTickCount64();
        if (seen != s_loads) { seen = s_loads; quiet = now + 30000; }
        if (on != g_tm_draw_distance) {          /* the comparison: only what is known */
            on = g_tm_draw_distance;
            for (auto& k : s_known)
                if (bef(vm_base + k.first) == k.second.set) {
                    k.second.set = on ? k.second.own * s_factor : k.second.own;
                    put(k.first, k.second.set);
                }
        }
        if (now >= quiet) continue;
        const size_t before = s_known.size();
        LARGE_INTEGER f, t0, t1;
        QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t0);
        if (scan()) {
            QueryPerformanceCounter(&t1);
            quiet = GetTickCount64() + 20000;
            fprintf(stderr, "[draw-distance] x%g: %zu distances (%zu new places), %.0f ms\n", s_factor, s_known.size(),
                    s_known.size() - before, 1000.0 * (t1.QuadPart - t0.QuadPart) / f.QuadPart);
        }
        Sleep(400);
    }
}

} // namespace

void tm_draw_distance_set(uint32_t at, float own)
{
    if (s_factor == 1) put(at, own); else { std::lock_guard<std::mutex> l(s_asked_lock); s_asked.push_back({ at, own }); }
}

extern "C" void tm_draw_distance_load(void) { InterlockedIncrement(&s_loads); }   /* WorldLoader::loadGame (hle_extra.cpp) */
extern "C" void tm_draw_distance_init(void)
{
    const char* e = getenv("TM_DRAW_DISTANCE");
    if (e && strcmp(e, "ab")) {
        s_factor = (float)atof(e);
        g_tm_draw_distance = 1;                  /* s_ab_table reads the number as on or off */
    }
    if (!(s_factor > 0.1f)) s_factor = 1;
    if (s_factor > 8) s_factor = 8;
    if (s_factor == 1) return;
    CreateThread(NULL, 0, worker, NULL, 0, NULL);
}
#else
extern "C" void tm_draw_distance_load(void) {}
extern "C" void tm_draw_distance_init(void) {}
#endif
