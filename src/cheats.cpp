/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Cheats for the players of this PC: TM_CHEATS=<name>|<name>..., the launcher's page Cheats.
 *
 * The title has cheats of its own, opened by button combinations in a match: func_001CC2B8, once a frame for every
 * vehicle. Each is a flag of one player, and the title itself honours it wherever it counts damage or ammunition, so the
 * opponents get nothing of it. A new vehicle clears the flags (0x0004E9AC); here they are put back every frame.
 *   health   INVULNERABLE       bit 0x04 of the player's record + 0x137
 *   damage   KILLER WEAPONS     bit 0x08
 *   ammo     INFINITE WEAPONS   bit 0x10
 *   guns     MEGA GUNS          bit 0x00800000 of vehicle + 0x4D10
 * and of our own:
 *   turbo    the gauge (vehicle + 0x4DA0, 1 = full) stays full
 *   special  the special weapon is loaded again at once (the first weapon of the vehicle's list)
 * Nothing is done in a match with players on other machines. */
#if defined(TM_TITLE_BCES01400)
#include "ppu_recomp.h"
extern "C" int tm_roam_help(void);      /* free_roam.cpp: 1 no damage, 2 turbo, 4 weapons */
extern "C" int tm_network_match(void);      /* menu_mouse.cpp: with players on other machines */
#include <atomic>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

void func_001CC2B8_lifted(ppu_context* ctx);
void tm_online_car(uint32_t car);      /* online.cpp */
extern "C" void tm_camera_drove(void);      /* camera.cpp */
void tm_camera_test_car(uint32_t body);
extern "C" void tm_records_moved(void); extern "C" void tm_records_init(void);      /* records.cpp */ 
extern "C" void tm_world_car(ppu_context* ctx, uint32_t car);      /* replay_world.cpp */
#include "replay_world.h"

namespace {
constexpr uint32_t RECORDS = 0x01667B80u, RECORD = 0x180u, FLAGS = 0x137u, NET_GAME = 0x01205868u /* 0: none, 1: LAN, 2, 3: online (0x0049BC48, 0x0028B72C) */;
enum { HEALTH = 1, DAMAGE = 2, AMMO = 4, GUNS = 8, TURBO = 16, SPECIAL = 32 };
const struct { const char* name; int bit; } k_names[] = { { "health", HEALTH }, { "damage", DAMAGE }, { "ammo", AMMO }, { "guns", GUNS }, { "turbo", TURBO }, { "special", SPECIAL } };
std::atomic<int> s_on{ 0 }, s_off{ 0 } /* just turned off: the flags go once */; int s_used /* any of them in this match */; bool s_log;
bool there(uint32_t p) { return p >= 0x10000u && p < 0x50000000u; }

void help(uint32_t car)
{
    const uint32_t who = vm_read32(car + 0x4218u); if (!there(who)) return;
    const uint32_t kind = vm_read32(who + 0x8E84u), rec = RECORDS + (vm_read32(who + 0x950Cu) & 0xFFu) * RECORD;
    if (s_log) { static uint32_t seen[32]; static int n; bool old = false; for (int i = 0; i < n; i++) old |= seen[i] == car;
        if (!old && n < 32) { seen[n++] = car; fprintf(stderr, "[cheats] vehicle %08X player %08X kind %08X record %08X flags %02X turbo %08X game type %u\n", car, who, kind, rec, vm_read8(rec + FLAGS), vm_read32(car + 0x4DA0u), vm_read32(0x01205868u)); } }
    if (tm_network_match()) { static bool said; if (!said) fprintf(stderr, "[cheats] off: a network game\n"); said = true; return; }
    /* testing: TM_TEST_WIN=<seconds>: that long after the first vehicle was seen the opponents have no health (+0x28) left, and the match is won */
    static const char* const win = getenv("TM_TEST_WIN"); static const uint64_t from = GetTickCount64();
    if (win && (kind & 0x13u) == 0x12u && GetTickCount64() - from > 1000u * strtoul(win, nullptr, 10)) vm_write32(car + 0x28u, 0);
    if ((kind & 0x13u) != 0x11u) return;      /* the title's own test for a player who sits here (0x001CC36C) */
    uint32_t f = vm_read8(rec + FLAGS); const uint32_t was = f;
    if (const int off = s_off.exchange(0)) { if (off & HEALTH) f &= ~0x04u; if (off & DAMAGE) f &= ~0x08u; if (off & AMMO) f &= ~0x10u; if (off & GUNS) vm_write32(car + 0x4D10u, vm_read32(car + 0x4D10u) & ~0x00800000u); }
    s_used |= s_on; const int roam = tm_roam_help(), on = s_on | (roam & 1 ? HEALTH : 0) | (roam & 2 ? TURBO : 0) | (roam & 4 ? AMMO | SPECIAL : 0);
    if (on & HEALTH) f |= 0x04u;
    if (on & DAMAGE) f |= 0x08u;
    if (on & AMMO) f |= 0x10u;
    if (f != was) { vm_write8(rec + FLAGS, (uint8_t)f); if (f & ~was) fprintf(stderr, "[cheats] on for the player's vehicle\n"); }
    if (on & GUNS) vm_write32(car + 0x4D10u, vm_read32(car + 0x4D10u) | 0x00800000u);
    if (on & TURBO) vm_write32(car + 0x4DA0u, 0x3F800000u);
    if (on & SPECIAL) { const uint32_t w = vm_read32(car + 0x168u + 0x20u); if (there(w) && (int32_t)vm_read32(w + 0x11Cu) < 1) vm_write32(w + 0x11Cu, 1); }
}
}

void func_001CC2B8(ppu_context* ctx)
{
    const uint32_t car = (uint32_t)ctx->gpr[3];
    tm_world_car(ctx, car); func_001CC2B8_lifted(ctx); tm_camera_drove(); { static const bool photos = getenv("TM_PHOTO_TEST") != nullptr; if (photos && there(vm_read32(car + 0x4218u)) && (vm_read32(vm_read32(car + 0x4218u) + 0x8E84u) & 0x13u) == 0x11u) tm_camera_test_car(vm_read32(car + 0x5A78u)); } tm_records_moved(); tm_online_car(car);
    if ((s_on || s_off || s_log || tm_roam_help()) && !world_playing()) help(car);
}

extern "C" int tm_cheats_on(void) { return s_on | s_used; }      /* now, or earlier in this match */
extern "C" void tm_cheats_match(void) { s_used = 0; }             /* a match loads */
static int bits(const char* names)
{
    char b[256]; snprintf(b, sizeof b, "%s", names); int on = 0;
    for (char* p = strtok(b, "|"); p; p = strtok(nullptr, "|")) for (const auto& k : k_names) if (!strcmp(p, k.name)) on |= k.bit;
    return on;
}
extern "C" void tm_cheats_set(const char* names)      /* while playing (game_menu.cpp) */
{
    const int on = bits(names), was = s_on.exchange(on); s_off |= was & ~on; fprintf(stderr, "[cheats] now: %s\n", on ? names : "none");
}
extern "C" void tm_cheats_init(void)
{
    tm_records_init();
    s_log = getenv("TM_CHEATS_LOG") != nullptr || getenv("TM_TEST_WIN");
    const char* e = getenv("TM_CHEATS"); if (!e || !*e) return;
    s_on = bits(e); if (s_on) fprintf(stderr, "[cheats] %s\n", e);
}
#else
extern "C" void tm_cheats_init(void) {}
extern "C" void tm_cheats_set(const char*) {}
#endif
