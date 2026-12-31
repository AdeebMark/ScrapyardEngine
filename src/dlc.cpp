/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The game's extra content (DLC): on unless TM_DLC=0; the settings menu in the game (F1) and the launcher switch it.
 * One switch for all of it: whatever is added later asks tm_dlc_get() too.
 *
 * The disc holds it all, locked: the vehicle Axel (item 21) and the extra paint packs (items 50..57,
 * cars/skpacks/). The title opened Axel with a small key file from the PlayStation Store, AXEL.EDAT
 * (func_0028D8C0), which can no longer be had on a PC; the packs with online ranks, whose servers are gone.
 * Only the answers to "is it locked?" change here. The list of what the player owns is not touched, so
 * nothing of this reaches the save, and off is exactly the title's own state.
 *     func_00182A1C(vehicle id = 900 + item, online)  1 = locked
 *     func_001826D8(item), func_001827A8(item, 0 ranked | 1 | 2 offline)  1 = owned */
#if defined(TM_TITLE_BCES01400)
#include "ppu_recomp.h"
#include "match_cars.h"
#include "our_cars.h"
#include "settings_file.h"
#include <atomic>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void func_001826D8_lifted(ppu_context* ctx);
void func_001827A8_lifted(ppu_context* ctx);
void func_00182A1C_lifted(ppu_context* ctx);

static std::atomic<int> s_on{ 1 };
static bool pack(uint32_t item) { return item >= 50 && item <= 57; }

/* Parts of it that are off while the rest is on: TM_EXTRAS_OFF, their names with | between (the launcher's page Vehicles, launcher/ui/vehicles.js).
 * A vehicle that is off is not in vehicle select and no opponent gets it; one that another player or a replay brings is still seen. */
static std::atomic<uint32_t> s_off{ 0 };
enum { PAINTS = 0 };
static const struct { const char* name; uint32_t number; } PARTS[] = { { "paints", PAINTS }, { "axel", 921 }, { "trapper", 916 }, { "spectre", 920 }, { "crazy8", 906 }, { "brimston", 922 }, { "manslaug", 923 } };
static uint32_t parts(const char* names)
{
    uint32_t off = 0, i = 0;
    for (const char* e = names; e && *e;) { const size_t n = strcspn(e, "|"); i = 0; for (const auto& p : PARTS) { if (strlen(p.name) == n && !strncmp(e, p.name, n)) off |= 1u << i; i++; } e += n + (e[n] == '|'); }
    return off;
}
bool tm_extra_on(uint32_t number) { uint32_t i = 0; for (const auto& p : PARTS) { if (p.number == number) return s_on && !(s_off & 1u << i); i++; } return true; }

void func_00182A1C(ppu_context* ctx)
{
    const uint32_t id = (uint32_t)ctx->gpr[3], asks = (uint32_t)ctx->lr;
    func_00182A1C_lifted(ctx);
    if (id == 900 + 21) ctx->gpr[3] = !tm_extra_on(id);
    else if (tm_our_car_open(id) && tm_our_car_page(asks)) ctx->gpr[3] = 0;
    if (tm_our_car_page(asks) && !tm_match_car_allowed(id)) ctx->gpr[3] = 1;      /* the match is without it: match_cars.cpp */
}
void func_001826D8(ppu_context* ctx)
{
    const uint32_t item = (uint32_t)ctx->gpr[3];
    func_001826D8_lifted(ctx);
    if (tm_extra_on(PAINTS) && pack(item)) ctx->gpr[3] = 1;
}
void func_001827A8(ppu_context* ctx)
{
    const uint32_t item = (uint32_t)ctx->gpr[3], kind = (uint32_t)ctx->gpr[4];
    func_001827A8_lifted(ctx);
    if (tm_extra_on(PAINTS) && pack(item) && kind >= 2) ctx->gpr[3] = 1;
}

/* The choice goes into settings.ini beside the exe. */
extern "C" int tm_dlc_get(void) { return s_on; }
extern "C" void tm_dlc_set(int on)
{
    s_on = on != 0; tm_setting_keep("TM_DLC", on ? "1" : "0");
    fprintf(stderr, "[dlc] %s\n", on ? "on" : "off");
}

extern "C" void tm_dlc_init(void)
{
    const char* e = getenv("TM_DLC"); s_on = !(e && *e == '0'); s_off = parts(getenv("TM_EXTRAS_OFF"));
    fprintf(stderr, "[dlc] %s", s_on ? "on" : "off"); uint32_t i = 0; for (const auto& p : PARTS) if (s_off & 1u << i++) fprintf(stderr, ", without %s", p.name); fprintf(stderr, "\n");
}
#else
extern "C" void tm_dlc_init(void) {}
extern "C" int tm_dlc_get(void) { return 0; }
extern "C" void tm_dlc_set(int) {}
#endif
