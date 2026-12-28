/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Eight of the title's trophies ask for ranked matches, whose servers are gone. A match over our players' network counts for them
 * instead (the owner's decision, 2026-12-28), when another player drives in it; a LAN game without our server does not.
 *
 * The title counts in two functions: func_001ACD80 at every kill (kills with each vehicle and each missile), func_001AC5B0 once at the
 * end of a match (wins on each map, in each game type, on 30 days in a row; most damage with the fewest kills). Both ask one bit of the
 * room's rules whether it was a ranked match. It is set only while they run, so that nothing else of the match changes, and the title keeps
 * the counts in its own save.
 * The highest online rank came from the server. Here the title still works out the points of a match (func_002B1470, kind 15); the sum is
 * kept by us in gamedata\trophies\online_points.txt, and the title's own table says which rank it makes.
 *
 * How far a trophy is that counts something: tm_trophy_progress writes it to gamedata\trophies\progress.json for the launcher's page. */
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include "ppu_recomp.h"
#ifdef TM_TITLE_BCES01400
void func_001ACD80_lifted(ppu_context*); void func_001AC5B0_lifted(ppu_context*);
extern "C" { extern PPU_THREAD_LOCAL void (*g_trampoline_fn)(void*); int tm_network_match(void); }
extern uint64_t tm_online_seen[16];      /* online.cpp: when each player's vehicle last moved */

namespace {
constexpr uint32_t RULES = 0x01624B1Du /* bit 1: ranked */, KIND = 0x01624B05u, OTHERS = 0x015416C8u /* above 0 in a room, also alone */, ME = 0x015416D4u, PLAYER = 0x01667B00u, TROPHIES = 0x01293B40u, STATS = 0x01629B14u, DAYS = 0x011E7548u;
constexpr uint32_t DONE = 0x50u, MAPS = 0x14u, KINDS = 0x1Bu, VEHICLES = 0x23u, MISSILES = 0x49u;      /* in TROPHIES */
/* Somebody else drove in this match, and not long ago: a match alone in one's own room is no win. */
bool against()
{
    const uint32_t me = vm_read32(ME); const uint64_t t = (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    for (uint32_t i = 0; i < 15 /* 15: the title's own */; i++) if (i != me && tm_online_seen[i] && t - tm_online_seen[i] < 60000) return true; return false;
}
bool ours() { static const bool net = [] { const char* e = getenv("PS3_NET_LAN"); return e && *e; }(); return net && tm_network_match() && (int32_t)vm_read32(OTHERS) > 0 && against(); }
void run(ppu_context* c, void (*f)(ppu_context*)) { f(c); while (g_trampoline_fn) { void (*t)(void*) = g_trampoline_fn; g_trampoline_fn = nullptr; t(c); } }
struct Ranked { uint8_t was = vm_read8(RULES); Ranked() { vm_write8(RULES, was | 2); } ~Ranked() { vm_write8(RULES, (uint8_t)((vm_read8(RULES) & ~2) | (was & 2))); } };
uint32_t call(ppu_context* ctx, void (*f)(ppu_context*), uint64_t a, uint64_t b = 0, uint64_t c = 0, uint64_t d = 0)
{
    const ppu_context was = *ctx; ctx->gpr[1] -= 0x100; ctx->gpr[3] = a; ctx->gpr[4] = b; ctx->gpr[5] = c; ctx->gpr[6] = d; run(ctx, f);
    const uint32_t r = (uint32_t)ctx->gpr[3]; const auto ra = ctx->reserve_addr; const auto rv = ctx->reserve_value; const auto rk = ctx->reserve_valid; *ctx = was; ctx->reserve_addr = ra; ctx->reserve_value = rv; ctx->reserve_valid = rk; return r;
}
std::filesystem::path file() { const char* r = getenv("PS3_GAMEDATA_ROOT"); return std::filesystem::u8path(r && *r ? r : "gamedata") / "trophies" / "online_points.txt"; }
void points(ppu_context* ctx)
{
    const uint32_t me = vm_read32(PLAYER); if (!me) return; const uint32_t slot = call(ctx, func_002AF2D8, me) & 0xFF; if (slot > 15) return;
    const uint32_t now = call(ctx, func_002B1470, STATS, slot, 15, 0); unsigned long long sum = 0;
    if (FILE* f = _wfopen(file().c_str(), L"rb")) { if (fscanf(f, "%llu", &sum) != 1) sum = 0; fclose(f); }
    if (now > 1000000u) { fprintf(stderr, "[ranked] points of this match not believed: %u\n", now); return; }
    sum = std::min(sum + now, 4000000000ull); std::error_code e; std::filesystem::create_directories(file().parent_path(), e); auto part = file(); part += L".new";
    if (FILE* f = _wfopen(part.c_str(), L"wb")) { const bool ok = fprintf(f, "%llu\n", sum) > 0; if (!fclose(f) && ok) std::filesystem::rename(part, file(), e); }
    const uint32_t ranks = vm_read32(STATS + 0x16ECu) & 0xFF, top = ranks ? vm_read32(STATS + 0x1558u + 4 * std::min(ranks, 30u)) : 0, rank = call(ctx, func_002B409C, STATS, sum);
    fprintf(stderr, "[ranked] %u points in this match, %llu in all: rank %u of %u (rank 30 at %u)\n", now, sum, rank, ranks, top);
    if (ranks >= 30 && top && rank >= 30) call(ctx, func_001AC3A0, TROPHIES, 31);
}
}
/* How far the trophies are that count something, as {"13":[5,25],...}. The numbers of the save in use, or of the match that runs when they are higher;
 * of the ten stories the best one. Called every few seconds by trophies.cpp. */
void tm_trophy_progress(void)
{
    constexpr uint32_t SAVED = 0x011E7540u, STORY = 0x011E3418u, GOLD = 0x00F27E5Cu;      /* a story: 3 x 6 events of 16 bytes, the time first */
    const auto f32 = [](uint32_t a) { const uint32_t u = vm_read32(a); float f; memcpy(&f, &u, 4); return f; };
    const auto sum = [](uint32_t saved, uint32_t now, int n, int most, uint32_t leave = 0) { int s = 0; for (int i = 0; i < n; i++) if (!(leave >> i & 1)) s += std::min<int>(most, std::max(vm_read8(SAVED + saved + i), vm_read8(TROPHIES + now + i))); return s; };
    int all = 0, first = 0, gold = 0, twisted = 0, twisted_gold = 0, shot = 0, part[3] = {};
    for (uint32_t s = 0; s < 10; s++) {
        const uint32_t r = STORY + s * 0x1C0u, hard = vm_read32(r + 0x1B8); int won = 0, golds = 0; static const float slack[3] = { 1.f, 1.1f, 1.2f };
        for (uint32_t c = 0; c < 3; c++) { int here = 0; for (uint32_t e = 0; e < 6; e++) if (const float t = f32(r + c * 0x60 + e * 0x10); t > 0) { here++; golds += t <= f32(GOLD + c * 0x48 + e * 12) * slack[std::min(hard, 2u)]; } part[c] = std::max(part[c], here); won += here; }
        all = std::max(all, won); gold = std::max(gold, golds); if (hard == 2) twisted = std::max(twisted, won), twisted_gold = std::max(twisted_gold, golds);
        if (!vm_read32(r + 0x1B0) && !vm_read32(r + 0x1B4)) first = std::max(first, won); shot = std::max<int>(shot, (int)std::min(vm_read32(r + 0x1BC), 100u)); }
    unsigned long long points = 0; std::ifstream(file()) >> points;
    const struct { int id; long long have, of; } list[] = { { 1, first, 18 }, { 2, sum(0x31, MISSILES, 5, 100), 500 }, { 3, sum(0x18, VEHICLES, 25, 50, 0xF108C8u /* those of the bosses, which the title leaves out */), 800 }, { 5, twisted_gold, 18 }, { 7, twisted, 18 },
        { 9, sum(9, MAPS, 7, 10), 70 }, { 10, sum(0x10, KINDS, 8, 10), 80 }, { 11, gold, 18 }, { 12, all, 18 }, { 13, sum(0x36, 0x4E, 1, 25), 25 }, { 14, part[0], 6 }, { 15, part[2], 6 }, { 16, part[1], 6 }, { 28, shot, 100 },
        { 31, (long long)std::min(points, 99000ull), 99000 }, { 36, std::min<int>(vm_read8(DAYS), 30), 30 } };
    std::string t; bool any = false; for (const auto& x : list) { t += (t.empty() ? "{\"" : ",\"") + std::to_string(x.id) + "\":[" + std::to_string(x.have) + "," + std::to_string(x.of) + "]"; any |= x.have > 0; } t += "}\n";
    static std::string was; if (!any || t == was) return;      /* nothing at all: no save is loaded yet */
    std::error_code e; const auto to = file().parent_path() / "progress.json"; std::filesystem::create_directories(to.parent_path(), e); auto part_ = to; part_ += L".new";
    { std::ofstream f(part_, std::ios::binary); f << t; if (!f.flush()) return; } std::filesystem::rename(part_, to, e); if (!e) was = t;
}
/* A kill: (counts, how, by whom, a full-health one) */
void func_001ACD80(ppu_context* ctx)
{
    /* The freeze (0x1B) against oneself counts everywhere but in some kinds of a ranked match: left as it is in any other. */
    if (!ours() || vm_read16((uint32_t)ctx->gpr[4] + 0x50) == 0x1B) { func_001ACD80_lifted(ctx); return; }
    const Ranked r; run(ctx, func_001ACD80_lifted);
}
/* The end of a match, once. */
void func_001AC5B0(ppu_context* ctx)
{
    const uint32_t t = (uint32_t)ctx->gpr[3]; if (!ours() || vm_read8(t + DONE) == 1) { func_001AC5B0_lifted(ctx); return; }
    const Ranked r; run(ctx, func_001AC5B0_lifted); const auto sum = [&](uint32_t at, int n) { unsigned s = 0; for (int i = 0; i < n; i++) s += vm_read8(t + at + i); return s; };
    fprintf(stderr, "[ranked] counted as ranked, kind %u: wins %u on maps, %u in kinds of game, %u days in a row; kills %u with vehicles, %u with missiles\n", vm_read8(KIND), sum(MAPS, 7), sum(KINDS, 8), vm_read8(DAYS), sum(VEHICLES, 25), sum(MISSILES, 5));
    points(ctx);
}
#else
void tm_trophy_progress(void) {}
#endif
