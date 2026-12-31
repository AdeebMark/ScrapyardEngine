/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Results on this PC instead of the online ranking, whose server is gone: records.txt beside the exe.
 *
 * The story's results screen (func_004D4780, `this` in hand; hle_extra.cpp calls this once a frame, before it) asks the
 * server for the player's place and keeps it at +0xFC; from 1 on it is shown in the title's own line for it. Here the place
 * among this PC's own results of the same event and difficulty goes there. The time is at 0x00FB7810 (seconds), the event
 * from func_0004CED4 (1 to 18), the difficulty (0 to 2) as func_0005A0F0 finds it.
 * A challenge match ends with its own results page (func_004674C8): won, lost or tie is the
 * text it chose, kills and deaths are in the title's table of results. The time is counted here, while vehicles move.
 * A line of the file: date time|story|event|difficulty|seconds   or   date time|challenge|map|result|kills|deaths|seconds
 * |challenge id (map = the name of its .ltn; the id is that of the design in use, arena.cpp, and - without one, with cheats or with a mod's numbers). Only added to. TM_RECORDS=0: nothing is kept. */
#if defined(TM_TITLE_BCES01400)
#include "ppu_recomp.h"
extern "C" int tm_network_match(void);      /* menu_mouse.cpp: with players on other machines */
#include "mods.h"
#include "replay_world.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <mutex>
#include <string>
#include <utility>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

void func_0004CED4(ppu_context* ctx); void func_004674C8_lifted(ppu_context* ctx);
void func_005C80A4(ppu_context* ctx);      /* (part of a page, n): the n-th text on it, the words at +0x24 */
void func_0034F060(ppu_context* ctx);      /* (table, id): the words of a text (0x0034F170 here; named after the US build) */
extern "C" const char* (*g_ppu_fs_override_hook)(const char* guest_path);     /* ppu_fs.cpp */

extern "C" const char* tm_arena_challenge(void); extern "C" int tm_cheats_on(void); extern "C" int tm_roam_on(void);      /* free_roam.cpp */
extern "C" void tm_replay_moved(void); extern "C" void tm_replay_results(void); extern "C" void tm_replay_story_page(void);      /* replay.cpp */ extern "C" void tm_world_results(void); extern "C" void tm_world_rows(void);      /* replay_world.cpp */

static bool off() { static const bool v = [] { const char* e = getenv("TM_RECORDS"); return e && *e == '0'; }(); return v; }

static std::string file()
{
    char exe[MAX_PATH]; const DWORD n = GetModuleFileNameA(nullptr, exe, sizeof exe); if (!n || n >= sizeof exe) return {};
    std::string p(exe, n); return p.substr(0, p.rfind('\\') + 1) + "records.txt";
}
/* The place of this result, 1 = the best so far; the result goes to the end of the file. */
static int keep(int event, int hard, double secs)
{
    const std::string path = file(); if (path.empty()) return 0;
    int place = 1;
    if (FILE* f = fopen(path.c_str(), "rb")) {
        char b[256]; while (fgets(b, sizeof b, f)) { int e, d; double s; const char* p = strchr(b, '|'); if (p && sscanf(p, "|story|%d|%d|%lf", &e, &d, &s) == 3 && e == event && d == hard && s < secs) place++; }
        fclose(f);
    }
    SYSTEMTIME t; GetLocalTime(&t); FILE* f = fopen(path.c_str(), "ab"); if (!f) { fprintf(stderr, "[records] %s cannot be written\n", path.c_str()); return place; }
    fprintf(f, "%04d-%02d-%02d %02d:%02d|story|%d|%d|%.2f\r\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, event, hard, secs);
    if (fclose(f)) fprintf(stderr, "[records] %s cannot be written\n", path.c_str());
    fprintf(stderr, "[records] event %d, difficulty %d, %.2f s: place %d on this PC\n", event, hard, secs, place);
    return place;
}
extern "C" void tm_records_story(ppu_context* ctx, uint32_t menu)
{
    static ULONGLONG last; static int place; const ULONGLONG now = GetTickCount64(); const bool fresh = now - last > 1500; last = now;
    tm_replay_story_page();
    if (off() || !menu) return;
    if (fresh) {      /* the screen has just been opened */
        uint32_t v = vm_read32(0x00FB7810u); float secs; memcpy(&secs, &v, 4); place = 0;
        const uint64_t r3 = ctx->gpr[3], r4 = ctx->gpr[4], r5 = ctx->gpr[5], r6 = ctx->gpr[6]; func_0004CED4(ctx); const int event = (int)ctx->gpr[3];      /* a leaf: these are all it touches */
        ctx->gpr[3] = r3; ctx->gpr[4] = r4; ctx->gpr[5] = r5; ctx->gpr[6] = r6;
        int32_t hard = (int32_t)vm_read32(0x00F27F48u); if (hard < 0) hard = (int32_t)vm_read32(0x011E3418u + vm_read32(0x0120AC94u) * 448u + 0x1B8u);
        if (secs > 1.f && secs < 36000.f && event >= 1 && event <= 18 && hard >= 0 && hard <= 3) place = keep(event, hard, secs);
        else fprintf(stderr, "[records] nothing to keep: event %d, difficulty %d, %.2f s\n", event, hard, secs);
    }
    if (place && (int32_t)vm_read32(menu + 0xFCu) < 1) vm_write32(menu + 0xFCu, (uint32_t)place);
}

/* ---- challenge matches ---- */
static std::mutex s_lock; static std::string s_map; static const char* (*s_next)(const char*);
static double s_played; static bool s_kept;
static const char* watch(const char* guest)
{
    if (const char* n = strstr(guest, "levels/")) { const char* a = strrchr(n, '/') + 1; const char* z = strrchr(a, '.');
        if (z && !strcmp(z, ".ltn") && z > a && z - a < 24) { std::lock_guard<std::mutex> l(s_lock); s_map.assign(a, z); } }
    return s_next ? s_next(guest) : nullptr;
}
extern "C" void tm_records_init(void) { s_next = g_ppu_fs_override_hook; g_ppu_fs_override_hook = watch; }
extern "C" void tm_cheats_match(void);      /* cheats.cpp */
extern "C" void tm_records_load(int again) { tm_cheats_match(); s_played = 0; s_kept = again != 0; }      /* a match is loaded (hle_extra.cpp) */
extern "C" void tm_records_moved(void)                                       /* a vehicle was moved (cheats.cpp): not while the match stands still */
{
    static LARGE_INTEGER last, hz; LARGE_INTEGER now; QueryPerformanceCounter(&now); if (!hz.QuadPart) QueryPerformanceFrequency(&hz);
    const double s = (double)(now.QuadPart - last.QuadPart) / hz.QuadPart; if (s < .002) return; last = now; tm_replay_moved(); if (s < .25) s_played += s;
}
static uint32_t ask(ppu_context* ctx, void (*f)(ppu_context*), uint32_t a, uint32_t b)
{
    static ppu_context keep; memcpy(&keep, ctx, sizeof keep); ctx->gpr[3] = a; ctx->gpr[4] = b; f(ctx); const uint32_t r = (uint32_t)ctx->gpr[3]; memcpy(ctx, &keep, sizeof keep); return r;
}
static bool same(uint32_t a, uint32_t b) { if (a < 0x10000u || b < 0x10000u) return false; for (int i = 0; i < 200; i++) { const uint16_t c = vm_read16(a + 2 * i); if (c != vm_read16(b + 2 * i)) return false; if (!c) return i > 0; } return false; }
void func_004674C8(ppu_context* ctx)      /* (page, page before): the results of a challenge or split screen match */
{
    const uint32_t page = (uint32_t)ctx->gpr[3]; tm_world_rows(); func_004674C8_lifted(ctx); tm_world_results(); tm_replay_results();
    if (s_kept || tm_roam_on() || !page || tm_network_match() || vm_read32(0x0120AC74u) > 1u) return;      /* one person at this PC, no network */
    const uint32_t part = vm_read32(page + 0xE8u), line = part ? ask(ctx, func_005C80A4, part, 0) : 0, words = line ? vm_read32(line + 0x24u) : 0; const char* result = nullptr;
    for (const auto& r : { std::pair<uint32_t, const char*>{ 0x2C0u, "won" }, { 700u, "lost" }, { 0x2BAu, "tie" } }) if (!result && same(words, ask(ctx, func_0034F060, 0x00CE3DA8u, r.first))) result = r.second;
    const uint32_t level = vm_read32(0x00F2EB44u), game = vm_read32(0x0120ABC4u); uint32_t who = 0;
    for (uint32_t i = 0, n = vm_read32(0x012A22DCu); i < n && i < 16u; i++) {      /* the vehicles: ours is the one a player of this PC sits in */
        const uint32_t car = vm_read32(0x012A2290u + 4 * i), p = car ? vm_read32(car + 0x4218u) : 0; if (p < 0x10000u || (vm_read32(p + 0x8E84u) & 0x13u) != 0x11u) continue;
        who = car; const uint32_t row = 0x015CEB94u + 0x54u * (vm_read32(p + 0x950Cu) & 15u); const int kills = vm_read16(row + 0x10u), deaths = vm_read16(row + 0x12u);
        if (!result) result = (int32_t)vm_read32(car + 0x4D10u) < 0 ? "lost" : "won";
        std::string map; { std::lock_guard<std::mutex> l(s_lock); map = s_map; }
        fprintf(stderr, "[records] challenge, %s: %s, %d kills, %d deaths, %.1f s (game %u, level %08X)\n", map.c_str(), result, kills, deaths, s_played, game, level);
        if (s_played < 3 || map.empty() || kills > 9999 || deaths > 9999) return;
        s_kept = true; world_save(map.c_str(), result, kills, deaths); if (off()) return;
        std::string id = tm_arena_challenge(); if (id.empty() || tm_cheats_on() || tm_mods_numbers()) id = "-";
        SYSTEMTIME t; GetLocalTime(&t); FILE* f = fopen(file().c_str(), "ab"); if (!f) { fprintf(stderr, "[records] records.txt cannot be written\n"); return; }
        fprintf(f, "%04d-%02d-%02d %02d:%02d|challenge|%s|%s|%d|%d|%.2f|%s\r\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, map.c_str(), result, kills, deaths, s_played, id.c_str());
        if (fclose(f)) fprintf(stderr, "[records] records.txt cannot be written\n");
        return;
    }
    if (!who) fprintf(stderr, "[records] challenge: no vehicle of ours, nothing kept\n");
}
#endif
