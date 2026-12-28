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
#include "settings_file.h"
#include <atomic>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

void func_001826D8_lifted(ppu_context* ctx);
void func_001827A8_lifted(ppu_context* ctx);
void func_00182A1C_lifted(ppu_context* ctx);

static std::atomic<int> s_on{ 1 };
static bool pack(uint32_t item) { return item >= 50 && item <= 57; }

void func_00182A1C(ppu_context* ctx)
{
    const uint32_t id = (uint32_t)ctx->gpr[3];
    func_00182A1C_lifted(ctx);
    if (s_on && id == 900 + 21) ctx->gpr[3] = 0;
}
void func_001826D8(ppu_context* ctx)
{
    const uint32_t item = (uint32_t)ctx->gpr[3];
    func_001826D8_lifted(ctx);
    if (s_on && pack(item)) ctx->gpr[3] = 1;
}
void func_001827A8(ppu_context* ctx)
{
    const uint32_t item = (uint32_t)ctx->gpr[3], kind = (uint32_t)ctx->gpr[4];
    func_001827A8_lifted(ctx);
    if (s_on && pack(item) && kind >= 2) ctx->gpr[3] = 1;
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
    const char* e = getenv("TM_DLC"); s_on = !(e && *e == '0');
    fprintf(stderr, "[dlc] %s\n", s_on ? "on: Axel and the extra paint packs" : "off");
}
#else
extern "C" void tm_dlc_init(void) {}
extern "C" int tm_dlc_get(void) { return 0; }
extern "C" void tm_dlc_set(int) {}
#endif
