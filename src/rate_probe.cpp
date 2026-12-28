/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Measuring only: how often each place of meta/rate_sites.txt (tools/dev/rate_probe.py) runs. Creating
 * meta/rate.go starts counting anew, deleting it writes meta/rate_seen.txt: place, runs, frames it ran in, frames in all. */
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include "ppu_recomp.h"

static struct { volatile long n, frames; uint32_t last; } s[65536];
static volatile bool s_on;
extern "C" void tm_rate_seen(int id)
{
    if (!s_on) return;
    /* RATE_WATCH=<hex address>: a float; between which two of these places it changed, the last 4 as well (functions: RATE_FUNCS). */
    static const uint32_t wa = [] { const char* e = getenv("RATE_WATCH"); return e ? (uint32_t)strtoul(e, nullptr, 16) : 0u; }();
    if (wa) {
        static thread_local int h[4]; static volatile uint32_t old; uint32_t v; memcpy(&v, vm_base + wa, 4);
        if (v != old) { const uint32_t o = _byteswap_ulong(old), n = _byteswap_ulong(v); old = v; float a, b; memcpy(&a, &o, 4); memcpy(&b, &n, 4);
            if (a - b > .3f || b - a > .3f) { static volatile long c; if (InterlockedIncrement(&c) < 20000) { uint32_t fr; memcpy(&fr, vm_base + 0x017B0DE0u, 4); fprintf(stderr, "[rw] f%u t%lu %.2f -> %.2f at %d after %d %d %d %d\n", _byteswap_ulong(fr), GetCurrentThreadId(), a, b, id, h[0], h[1], h[2], h[3]); } } }
        h[3] = h[2]; h[2] = h[1]; h[1] = h[0]; h[0] = id;
    }
    uint32_t f; memcpy(&f, vm_base + 0x017B0DE0u, 4);
    InterlockedIncrement(&s[id].n); if (s[id].last != f) { s[id].last = f; InterlockedIncrement(&s[id].frames); }
}
/* The share and the least step given to a smoothing call (rate_scan.py "smooth"): their sums. */
static struct { double share, least; long n; } s_v[512];
extern "C" void tm_rate_value(int id, double share, double least) { if (s_on) { s_v[id].share += share; s_v[id].least += least; s_v[id].n++; } }
static DWORD WINAPI run(LPVOID)
{
    uint32_t f0 = 0;
    for (;; Sleep(50)) {
        const bool go = GetFileAttributesA("meta/rate.go") != INVALID_FILE_ATTRIBUTES; uint32_t f; if (!vm_base) continue; memcpy(&f, vm_base + 0x017B0DE0u, 4); f = _byteswap_ulong(f);
        if (go && !s_on) { memset(s, 0, sizeof s); memset(s_v, 0, sizeof s_v); f0 = f; s_on = true; }
        else if (!go && s_on) { s_on = false; if (FILE* o = fopen("meta/rate_seen.txt", "w")) { for (int i = 0; i < 65536; i++) if (s[i].n) fprintf(o, "%d %ld %ld %u\n", i, s[i].n, s[i].frames, f - f0); for (int i = 0; i < 512; i++) if (s_v[i].n) fprintf(o, "v%d %ld %.6g %.6g\n", i, s_v[i].n, s_v[i].share / s_v[i].n, s_v[i].least / s_v[i].n); fclose(o); } }
    }
}
static const HANDLE s_run = CreateThread(nullptr, 0, run, nullptr, 0, nullptr);
/* The vehicles, once a frame, whole: tm_rate_car learns them (func_0008ACD0, turning: r3 = vehicle), tm_rate_frame
 * (func_004DF010, the frame clock) writes meta/rate_cars.bin while meta/rate.go is there. A record: 8 words (frame,
 * milliseconds * 100, vehicle, body, title's frame time as float bits, 1 = the player's, 0, 0), CAR bytes from vehicle - 0x6000 (its health is at vehicle - 0x59F8), BODY bytes of [vehicle + 0x58]. */
static const uint32_t CAR = 0xF1B0, BODY = 0x200;
static uint32_t s_car[16]; static int s_cars;
extern "C" void tm_rate_car(ppu_context* ctx)
{
    const uint32_t v = (uint32_t)ctx->gpr[3];
    for (int i = 0; i < s_cars; i++) if (s_car[i] == v) return;
    if (s_cars < 16) { s_car[s_cars++] = v; fprintf(stderr, "[rate] vehicle %d at 0x%08X\n", s_cars - 1, v); }
}
extern "C" void tm_rate_any(ppu_context* ctx) { const uint64_t r = ctx->gpr[3]; ctx->gpr[3] = (uint32_t)r + 0x5A20u; tm_rate_car(ctx); ctx->gpr[3] = r; }      /* func_001CC2B8: r3 = vehicle - 0x5A20; the Talon as well, which does not turn like a car */
/* meta/rate_home.bin (body + 0xF0 .. + 0x170, taken from a recording): creating meta/rate_home.go puts the player there, standing. While meta/rate_still exists the others stand high above it, out of the way; with meta/rate_target the next vehicle stands 60 units (or the number in it) in
 * front of that place and the others high above it, out of the way. */
/* RATE_CAR=<kind, 900 to 924: src/replay_file.cpp a_vehicle>: what the player drives, RATE_BOT (912) = all the others (as src/replay_world.cpp puts its line-up in). */
static uint32_t who(uint32_t player) { static const char *c = getenv("RATE_CAR"), *b = getenv("RATE_BOT"); return !c || !*c ? 0u : player ? (b && *b ? (uint32_t)atoi(b) : 912u) : (uint32_t)atoi(c); }
extern "C" void tm_rate_row(ppu_context* ctx) { const uint32_t at = (uint32_t)ctx->gpr[3] - 0x01667B80u; if (at % 0x180u == 0 && at / 0x180u < 16u) if (const uint32_t k = who(at / 0x180u)) ctx->gpr[4] = k; }      /* func_002AF3AC */
extern "C" void tm_rate_load(ppu_context* ctx) { const uint32_t i = (uint32_t)ctx->gpr[5] & 0xFFu; if (i < 16u) if (const uint32_t k = who(i)) { ctx->gpr[4] = k; fprintf(stderr, "[rate] player %u drives %u\n", i, k); } }      /* func_001D9B1C */
static uint32_t s_me, s_target; static float s_ahead = 60;
static void put_at(uint32_t car, const uint8_t* home, float ahead, float up)
{
    const uint32_t b = vm_read32(car + 0x58); if (b < 0x10000 || b > 0x4FFF0000u) return;
    uint8_t h[0x80]; memcpy(h, home, 0x80);
    const auto rd = [&](int o) { uint32_t w; float f; memcpy(&w, home + o, 4); w = _byteswap_ulong(w); memcpy(&f, &w, 4); return f; };
    const auto add = [&](int o, float d) { float f = rd(o) + d; uint32_t w; memcpy(&w, &f, 4); w = _byteswap_ulong(w); memcpy(h + o, &w, 4); };
    for (int o = 0x30; o <= 0x50; o += 0x10) { add(o, rd(0x10) * ahead); add(o + 4, rd(0x14) * ahead); add(o + 8, up); }
    memcpy(vm_base + b + 0xF0, h, 0x80); memset(vm_base + b + 0x1B0, 0, 12); memset(vm_base + b + 0x1C0, 0, 12);
}
static void put_home()
{
    static uint8_t home[0x80]; static bool have; if (!s_cars) return;
    s_me = s_target = 0xFFFFFFFFu;
    for (int i = 0; i < s_cars; i++) { const uint32_t who = vm_read32(s_car[i] - 0x5A20u + 0x4218u); if (who > 0x10000u && who < 0x50000000u && (vm_read32(who + 0x8E84u) & 0x13u) == 0x11u) s_me = s_car[i]; }     /* as in cheats.cpp */
    if (s_me == 0xFFFFFFFFu) return;
    for (int i = 0; i < s_cars; i++) if (s_car[i] != s_me && s_car[i] < s_target) s_target = s_car[i];
    if (!have) { FILE* f = fopen("meta/rate_home.bin", "rb"); if (!f) return; have = fread(home, 1, 0x80, f) == 0x80; fclose(f); }
    static bool still; static int n, go; static bool shot; if (!(++n & 7)) { shot = false; if (FILE* f = fopen("meta/rate_target", "r")) { shot = true; if (fscanf(f, "%f", &s_ahead) != 1) s_ahead = 60; fclose(f); } } if (!(n & 7)) still = GetFileAttributesA("meta/rate_still") != INVALID_FILE_ATTRIBUTES;
    if (still) for (int i = 0; i < s_cars; i++) if (s_car[i] != s_me) put_at(s_car[i], home, shot && s_car[i] == s_target ? s_ahead : -100.f * i, shot && s_car[i] == s_target ? 0.f : 500.f);
    if (DeleteFileA("meta/rate_home.go")) { go = 3; if (shot && s_target != 0xFFFFFFFFu) vm_write32(s_target - 0x5A20u + 0x28u, 0x447A0000u); }
    if (go) { go--; put_at(s_me, home, 0, 0); vm_write32(s_me - 0x5A20u + 0x4D70u, 0x3F800000u); }      /* +0x4D70: what the abilities use up */
}
/* meta/rate_weapon holds a number: the player's vehicle has 9 shots of that weapon of its list and none of the others, for as long as the file is there
 * (list at vehicle + 0x168: +8 the chosen one, +0x20 the weapons; a weapon: +0xD0 its number, +0x11C its shots). The target gets a health of 1000 at each new
 * number. tm_rate_shot (func_001EBD80, every shot) writes meta/rate_shots.txt: milliseconds * 100, kind, who shot, the weapon's number. */
static LARGE_INTEGER q0, qf; static FILE* s_shots;
static void choose()
{
    static int n, want = -1, is = -1; if (!s_cars || s_me == 0xFFFFFFFFu || !s_me) return;
    if (!(++n & 7)) { want = -1; if (FILE* f = fopen("meta/rate_weapon", "r")) { if (fscanf(f, "%d", &want) != 1) want = -1; fclose(f); } }
    const uint32_t list = s_me - 0x5A20u + 0x168u, w = want < 0 ? 0 : vm_read32(list + 0x20u + 4u * want);
    if (want != is) {
        is = want; const uint32_t t = s_target - 0x5A20u; if (s_target != 0xFFFFFFFFu && want >= 0) vm_write32(t + 0x28u, 0x447A0000u);
        static bool told; if (!told) { told = true; fprintf(stderr, "[rate] weapons, chosen %d:", vm_read32(list + 8u)); for (uint32_t i = 0; i < 20; i++) { const uint32_t p = vm_read32(list + 0x20u + 4u * i); if (p > 0x10000u && p < 0x50000000u) fprintf(stderr, " %u=%u(%d)", i, vm_read32(p + 0xD0u), (int)vm_read32(p + 0x11Cu)); } fprintf(stderr, "\n"); }
    }
    if (w > 0x10000u && w < 0x50000000u) for (int i = 0; i < 20; i++) { const uint32_t p = vm_read32(list + 0x20u + 4u * i); if (p > 0x10000u && p < 0x50000000u) vm_write32(p + 0x11Cu, i == want ? 9 : 0); }
    static int chosen = -1; const int c = (int)vm_read32(list + 8u); if (s_on && c != chosen) { chosen = c; fprintf(stderr, "[rate] weapon %d chosen, %d wanted\n", c, want); }
}
extern "C" void tm_rate_shot(ppu_context* ctx)
{
    if (!s_on || !s_shots) return; LARGE_INTEGER q; QueryPerformanceCounter(&q); const uint32_t w = (uint32_t)ctx->gpr[9];
    fprintf(s_shots, "%u %d %08X %d\n", (uint32_t)((q.QuadPart - q0.QuadPart) * 100000 / qf.QuadPart), (int)ctx->gpr[4], (uint32_t)ctx->gpr[5], w > 0x10000u && w < 0x50000000u ? (int)vm_read32(w + 0xD0u) : -1);
}
/* Frozen by a weapon (vehicle + 0x4D10, bit 0x10000000; +0x4D88 how far the player has broken free, +0x4D90 seconds left): creating meta/rate_freeze.go
 * freezes the player's vehicle for 5 s. The log says when it, or the target, is frozen and free again. */
static void freeze()
{
    static uint32_t was[2]; static double since[2]; if (!s_me || s_me == 0xFFFFFFFFu) return;
    const uint32_t me = s_me - 0x5A20u;
    if (DeleteFileA("meta/rate_freeze.go")) { vm_write32(me + 0x4D88u, 0); vm_write32(me + 0x4D8Cu, 0); vm_write32(me + 0x4D94u, 0); vm_write32(me + 0x4D90u, 0x40A00000u); vm_write32(me + 0x4D10u, vm_read32(me + 0x4D10u) | 0x10000000u); }
    LARGE_INTEGER q, f; QueryPerformanceCounter(&q); QueryPerformanceFrequency(&f); const double t = (double)q.QuadPart / f.QuadPart;
    static float far_; for (int i = 0; i < 2; i++) {
        const uint32_t c = i ? s_target : s_me; if (c == 0xFFFFFFFFu) continue;
        const uint32_t is = vm_read32(c - 0x5A20u + 0x4D10u) & 0x10000000u;
        if (is && !i) { const uint32_t b = vm_read32(me + 0x4D88u); float v; memcpy(&v, &b, 4); if (v > 0) far_ = v; }
        if (is != was[i]) { if (is) since[i] = t, far_ = 0; else fprintf(stderr, "[rate] %s frozen for %.2f s, broken free %.3f\n", i ? "target" : "player", t - since[i], i ? 0.f : far_); was[i] = is; }
    }
}
extern "C" void tm_rate_frame(ppu_context*)
{
    put_home(); choose(); freeze();
    static FILE *o, *s_cam; static bool was;
    if (s_on && !was) { o = fopen("meta/rate_cars.bin", "wb"); QueryPerformanceFrequency(&qf); QueryPerformanceCounter(&q0); s_shots = fopen("meta/rate_shots.txt", "w"); }
    if (!s_on && was && o) { fclose(o); o = nullptr; if (s_shots) fclose(s_shots); s_shots = nullptr; if (s_cam) fclose(s_cam); s_cam = nullptr; }
    was = s_on; if (!s_on || !o) return;
    LARGE_INTEGER q; QueryPerformanceCounter(&q); double dt; uint64_t b; memcpy(&b, vm_base + 0x017B0DF0u, 8); b = _byteswap_uint64(b); memcpy(&dt, &b, 8); const float df = (float)dt; uint32_t db; memcpy(&db, &df, 4);
    /* the controllers' motors (0x018E7334, 244 bytes a pad, +0x80 small, +0x81 large), when they change: kind -9 in rate_shots.txt, small * 256 + large */
    static int motor = -1; int m = 0; for (uint32_t i = 0; i < 4; i++) m |= vm_read8(0x018E73B4u + 244u * i) << 8 | vm_read8(0x018E73B5u + 244u * i);
    if (m != motor && s_shots) { motor = m; fprintf(s_shots, "%u -9 0 %d\n", (uint32_t)((q.QuadPart - q0.QuadPart) * 100000 / qf.QuadPart), m); }
    /* shots left of the player's first weapon, its special, when they change: kind -8 */
    static int left = -1; if (s_shots && s_me && s_me != 0xFFFFFFFFu) { const uint32_t w = vm_read32(s_me - 0x5A20u + 0x188u); const int l = w > 0x10000u && w < 0x50000000u ? (int)vm_read32(w + 0x11Cu) : -1; if (l != left) { left = l; fprintf(s_shots, "%u -8 0 %d\n", (uint32_t)((q.QuadPart - q0.QuadPart) * 100000 / qf.QuadPart), l); } }
    /* the first view's camera (camera.cpp): milliseconds * 100, its fields */
    if (!s_cam) fprintf(stderr, "[rate] camera at 0x%08X\n", vm_read32(0x01A05D70u)), s_cam = fopen("meta/rate_cam.bin", "wb"); const uint32_t at = vm_read32(0x01A05D70u);
    if (s_cam && at > 0x10000u && at < 0x50000000u) { const uint32_t ms = (uint32_t)((q.QuadPart - q0.QuadPart) * 100000 / qf.QuadPart); fwrite(&ms, 1, 4, s_cam); fwrite(vm_base + at, 1, 0x340, s_cam); }
    for (int i = 0; i < s_cars; i++) {
        if (s_car[i] != s_me && s_car[i] != s_target) continue;
        const uint32_t body = vm_read32(s_car[i] + 0x58);
        const uint32_t h[8] = { vm_read32(0x017B0DE0u), (uint32_t)((q.QuadPart - q0.QuadPart) * 100000 / qf.QuadPart), s_car[i], body, db, s_car[i] == s_me };
        if (body < 0x10000 || body > 0x4FFF0000u) continue;
        fwrite(h, 1, 32, o); fwrite(vm_base + s_car[i] - 0x6000, 1, CAR, o); fwrite(vm_base + body, 1, BODY, o);
    }
}
/* The way to a place: the guest call chain, the first 6 times while counting (rate_probe.py CHAINS). */
extern "C" void ppu_dump_guest_stack(ppu_context*, const char*);
extern "C" void tm_rate_chain(ppu_context* ctx, int at)
{
    static struct { int at, n; } seen[32]; if (!s_on) return;
    for (auto& s : seen) if (s.at == at || !s.at) { s.at = at; if (s.n++ < 6) { char b[24]; snprintf(b, sizeof b, "rate-%X", at); ppu_dump_guest_stack(ctx, b); } return; }
}
