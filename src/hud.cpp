/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The HUD of a match, part by part.
 *
 * The title draws every part of its HUD in a function of its own (0x0A0000-0x0C9200; UK_HOOKS in tools/post_lift.py). Each
 * of them writes a mark into the command list before and after it draws; the renderer (rsx_live_hud.h in ps3recomp) then
 * knows which part a draw belongs to and hides, moves, sizes or fades it. The title itself notices nothing, and its menus
 * are not touched, for they are drawn elsewhere. With all options as delivered every draw is what it was. */
#include "hud.h"
#include "crosshair.h"
#include "our_cars.h"
#if defined(TM_TITLE_BCES01400)
#include "ppu_recomp.h"
#include <atomic>
#include <algorithm>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

extern "C" PPU_THREAD_LOCAL void (*g_trampoline_fn)(void*);
extern "C" int (*g_rsx_window_key_hook)(int key);                              /* rsx_null_backend.c */
extern "C" void rsx_live_draw_hud(unsigned part, int hidden, float alpha, float scale, float ax, float ay, float dx, float dy);
void func_00693678(ppu_context* ctx);

namespace {
constexpr uint32_t GCM = 0x01A22340u, VIEWS = 0x01A05D14u, MARK = 0x48550000u, RADAR = 0x011E33D5u /* how the title shows the map (game_options.cpp) */, LARGE_MAP = 4;

struct Option { const char* name; int def, lo, hi; };
const Option OPTIONS[TM_HUD_OPTIONS] = {
    { "TM_HUD", 1, 0, 1 }, { "TM_HUD_MAP", 1, 0, 1 }, { "TM_HUD_HEALTH", 1, 0, 1 }, { "TM_HUD_WEAPONS", 1, 0, 1 }, { "TM_HUD_SCORES", 1, 0, 1 },
    { "TM_HUD_AIM", 1, 0, 1 }, { "TM_HUD_NAMES", 1, 0, 1 }, { "TM_HUD_MESSAGES", 1, 0, 1 }, { "TM_HUD_BUTTONS", 1, 0, 1 },
    { "TM_HUD_SIZE", 100, 50, 150 }, { "TM_HUD_ALPHA", 100, 10, 100 }, { "TM_HUD_EDGE", 0, 0, 25 } };
std::atomic<int> s_value[TM_HUD_OPTIONS]; std::atomic<int> s_changes{ 1 };

/* What a function draws. NONE: as the function around it. */
enum Part { NONE, MAP, HEALTH, WEAPONS, SCORES, AIM, NAMES, MESSAGES, SIDEARM, LEFT, PARTS };
struct Place { int option; float ax, ay; bool world; };      /* the corner it belongs to; world: sits on something in the match, so it never moves */
const Place PLACE[PARTS] = { { TM_HUD_ALL, 0, 0, true }, { TM_HUD_MAP, -1, 1, false }, { TM_HUD_HEALTH, 1, -1, false }, { TM_HUD_WEAPONS, 0, -1, false },
    { TM_HUD_SCORES, -1, -1, false }, { TM_HUD_AIM, 0, 0, true }, { TM_HUD_NAMES, 0, 0, true }, { TM_HUD_MESSAGES, 0, 0, true }, { TM_HUD_WEAPONS, -1, -1, false }, { TM_HUD_SCORES, -1, 0, false } };
struct Fn { uint32_t at; Part part; };
#include "hud_parts.h"                         /* FUNCTIONS: every hooked function and its part */
constexpr unsigned N = sizeof FUNCTIONS / sizeof FUNCTIONS[0]; static_assert(N < 255, "LD_HUD_MODELS");

thread_local unsigned s_stack[32], s_aim; thread_local int s_depth;
char s_test[260]; bool s_testing;              /* TM_HUD_TEST=<file>: addresses in it are hidden, read again every half second */

void mark(ppu_context* ctx, unsigned n)
{
    n |= s_aim << 8;                                                            /* where our crosshair is in this frame */
    const ppu_context keep = *ctx;
    ctx->gpr[3] = MARK | n; ctx->lr = 0; func_00693678(ctx);                    /* the title's own way to write one command (0x3B8) ... */
    while (g_trampoline_fn) { void (*f)(void*) = g_trampoline_fn; g_trampoline_fn = nullptr; f(ctx); }
    *ctx = keep;
    const uint32_t at = vm_read32(vm_read32(GCM) + 8u) - 8u;                    /* ... made into one that does nothing */
    if (vm_read32(at) == 0x000403B8u && vm_read32(at + 4u) == (MARK | n)) vm_write32(at, 0x00040100u);
}
int value(int o) { return s_value[o].load(std::memory_order_relaxed); }

void hand_over()                               /* the options, to the renderer */
{
    static int seen; static uint32_t views; static bool middle; static ULONGLONG looked; static char hide[4096];
    const int c = s_changes.load(); const uint32_t v = vm_read32(VIEWS); const bool large = vm_read8(RADAR) == LARGE_MAP; bool fresh = c != seen || v != views || large != middle;
    if (s_testing && GetTickCount64() - looked > 500) {
        looked = GetTickCount64(); char t[4096] = ""; if (FILE* f = fopen(s_test, "rb")) { t[fread(t, 1, sizeof t - 1, f)] = 0; fclose(f); }
        if (strcmp(t, hide)) { memcpy(hide, t, sizeof hide); fresh = true; } }
    if (!fresh) return;
    seen = c; views = v; middle = large;
    rsx_live_draw_hud(255, 0, value(TM_HUD_ALPHA) / 100.f, 1.f, 0, 0, 0, 0);      /* LD_HUD_MODELS: health, energy, crosshair */
    const float size = value(TM_HUD_SIZE) / 100.f, alpha = value(TM_HUD_ALPHA) / 100.f, edge = value(TM_HUD_EDGE) / 50.f; const bool alone = v == 1;
    for (unsigned i = 0; i < N; i++) {
        Place p = PLACE[FUNCTIONS[i].part]; if (large && FUNCTIONS[i].part == MAP) p.ax = p.ay = 0;      /* it lies in the picture's middle */
        bool hidden = !value(TM_HUD_ALL) || !value(p.option);
        if (s_testing) { char a[16]; snprintf(a, sizeof a, "%06X", FUNCTIONS[i].at); hidden = strstr(hide, a) != nullptr; }
        const bool move = alone && !p.world;
        rsx_live_draw_hud(i + 1, hidden, alpha, move ? size : 1.f, p.ax, p.ay, move ? -p.ax * edge : 0.f, move ? -p.ay * edge * 16 / 9 : 0.f);
    }
}

int (*s_key_next)(int);
int on_key(int k)
{
    if (k == VK_F2) { tm_hud_set(TM_HUD_ALL, !value(TM_HUD_ALL)); return 1; }
    return s_key_next ? s_key_next(k) : 0;
}
}

extern "C" int tm_hud_get(int o) { return o >= 0 && o < TM_HUD_OPTIONS ? value(o) : 0; }
extern "C" void tm_hud_set(int o, int v)
{
    if (o < 0 || o >= TM_HUD_OPTIONS) return;
    v = std::min(std::max(v, OPTIONS[o].lo), OPTIONS[o].hi);
    if (s_value[o].exchange(v) != v) s_changes++;
}
extern "C" int tm_hud_changes(void) { return s_changes.load(); }
extern "C" void tm_hud_init(void)
{
    for (int i = 0; i < TM_HUD_OPTIONS; i++) { s_value[i] = OPTIONS[i].def; const char* e = getenv(OPTIONS[i].name); if (e && *e) tm_hud_set(i, atoi(e)); }
    tm_crosshair_init();
    if (const char* e = getenv("TM_HUD_TEST")) if (*e && strlen(e) < sizeof s_test) { strcpy(s_test, e); s_testing = true; }
    s_key_next = g_rsx_window_key_hook; g_rsx_window_key_hook = on_key;
}
extern "C" void tm_hud_begin(void* c, unsigned at)
{
    if (s_depth == 0) { hand_over(); s_aim = tm_crosshair_mark(); }
    const unsigned out = s_depth > 0 && s_depth <= 32 ? s_stack[s_depth - 1] : 0; unsigned n = out;
    for (unsigned i = 0; i < N; i++) if (FUNCTIONS[i].at == at) { if (FUNCTIONS[i].part != NONE || s_testing || !out) n = i + 1; break; }
    if (s_depth < 32) s_stack[s_depth] = n;
    s_depth++;
    if (n != out) mark((ppu_context*)c, n);
}
extern "C" void tm_hud_end(void* c)
{
    ppu_context* const ctx = (ppu_context*)c;
    while (g_trampoline_fn) { void (*f)(void*) = g_trampoline_fn; g_trampoline_fn = nullptr; f(ctx); }      /* the function's own end */
    s_depth--;
    const unsigned n = s_depth < 32 ? s_stack[s_depth] : 0, out = s_depth > 0 && s_depth <= 32 ? s_stack[s_depth - 1] : 0;
    if (n != out) mark(ctx, out);
}
#define X(a) void func_##a##_lifted(ppu_context*); void func_##a(ppu_context* ctx) { tm_hud_begin(ctx, 0x##a##u); if (0x##a##u == 0x00153970u /* "Opponents" */) tm_with_talons(ctx, func_##a##_lifted); else func_##a##_lifted(ctx); tm_hud_end(ctx); }
HUD_FUNCTIONS(X)
#undef X
/* Two parts are models that stand before the camera: health and turbo, and the energy. func_00138930 puts one there once a
 * frame: element +0xC, +0x10 = its place (16/9 = the picture's edge, measured; 0 the middle, x to the left, y upwards), element +4 = the model, whose
 * +0x5C is its size. The title's own numbers are put back at once. */
void func_00138930_lifted(ppu_context*);
void func_00138930(ppu_context* ctx)
{
    const uint32_t el = (uint32_t)ctx->gpr[3], node = vm_read32(el + 4u), kind = vm_read32(el);
    const Part part = kind == 0x00CE4BD0u ? HEALTH : kind == 0x00CE4CC0u ? SCORES : NONE;
    const auto get = [](uint32_t a) { const uint32_t v = vm_read32(a); float f; memcpy(&f, &v, 4); return f; };
    const auto put = [](uint32_t a, float f) { uint32_t v; memcpy(&v, &f, 4); vm_write32(a, v); };
    static struct Size { uint32_t node; float title, ours; } sizes[16]; static unsigned used; Size* z = nullptr;      /* the main thread only */
    if (part == NONE || !node) { func_00138930_lifted(ctx); return; }
    const Place& p = PLACE[part]; const bool hidden = !value(TM_HUD_ALL) || !value(p.option), alone = vm_read32(VIEWS) == 1;
    const float size = alone ? value(TM_HUD_SIZE) / 100.f : 1.f, edge = alone ? value(TM_HUD_EDGE) / 50.f : 0.f, x = get(el + 0xCu), y = get(el + 0x10u);
    constexpr float K = 16 / 9.f;
    put(el + 0xCu, (-p.ax + (x / K + p.ax) * size + p.ax * edge) * K);
    put(el + 0x10u, (p.ay + (y / K - p.ay) * size - p.ay * edge * K) * K);
    func_00138930_lifted(ctx); while (g_trampoline_fn) { void (*f)(void*) = g_trampoline_fn; g_trampoline_fn = nullptr; f(ctx); }
    put(el + 0xCu, x); put(el + 0x10u, y);
    const float now = get(node + 0x5Cu), factor = hidden ? .0001f : size;
    for (Size& s : sizes) if (s.node == node) z = &s;
    if (!z) { if (factor == 1.f) return; z = &sizes[used++ % 16]; *z = { node, now, now }; }
    if (now != z->ours) z->title = now;                                         /* the title has set it anew */
    z->ours = z->title * factor; put(node + 0x5Cu, z->ours);
}
/* The crosshair, a model too: its size is taken from +0x50 every frame, its place is worked out in here. */
void func_000D86D0_lifted(ppu_context*);
void func_000D86D0(ppu_context* ctx)
{
    const uint32_t size = (uint32_t)ctx->gpr[3] + 0x50u, was = vm_read32(size), object = size - 0x50u, view = (uint32_t)ctx->gpr[4];
    tm_crosshair_place(object, view); const bool hidden = !value(TM_HUD_ALL) || !value(TM_HUD_AIM) || tm_crosshair_takes(object, view);
    if (hidden) vm_write32(size, 0x38D1B717u);                                   /* 0.0001 */
    func_000D86D0_lifted(ctx); while (g_trampoline_fn) { void (*f)(void*) = g_trampoline_fn; g_trampoline_fn = nullptr; f(ctx); }
    if (hidden) vm_write32(size, was);
}
#else
extern "C" void tm_hud_init(void) {}
extern "C" int tm_hud_get(int) { return 1; }
extern "C" void tm_hud_set(int, int) {}
extern "C" int tm_hud_changes(void) { return 0; }
extern "C" void tm_hud_begin(void*, unsigned) {}
extern "C" void tm_hud_end(void*) {}
#endif
