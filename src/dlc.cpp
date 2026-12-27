/* The game's extra content (DLC): TM_DLC=1, F8 while playing.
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
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

extern "C" int (*g_rsx_window_key_hook)(int key);                 /* rsx_null_backend.c */
extern "C" void rsx_live_draw_notice(const char* text, unsigned ms);   /* rsx_live_draw.c */
void func_001826D8_lifted(ppu_context* ctx);
void func_001827A8_lifted(ppu_context* ctx);
void func_00182A1C_lifted(ppu_context* ctx);
bool tm_newcars_locked(ppu_context* ctx);                         /* src/newcars */

static std::atomic<int> s_on{ 0 };
static bool pack(uint32_t item) { return item >= 50 && item <= 57; }

void func_00182A1C(ppu_context* ctx)
{
    if (tm_newcars_locked(ctx)) return;      /* one of the four new cars */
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

static int on_key(int key)
{
    if (key != VK_F8) return 0;
    const int on = !s_on; tm_dlc_set(on);
    rsx_live_draw_notice(on ? "DLC ON" : "DLC OFF", 2500);
    return 1;
}
extern "C" void tm_dlc_init(void)
{
    const char* e = getenv("TM_DLC"); s_on = e && *e == '1'; g_rsx_window_key_hook = on_key;
    if (s_on) fprintf(stderr, "[dlc] on: Axel and the extra paint packs\n");
}
#else
extern "C" void tm_dlc_init(void) {}
extern "C" int tm_dlc_get(void) { return 0; }
extern "C" void tm_dlc_set(int) {}
#endif
