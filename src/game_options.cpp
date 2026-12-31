/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The title's own options that are settings of ours: the volumes, the sound's format, subtitles, how the radar looks (European build).
 * Its pages CONTROLS, DISPLAY and AUDIO are gone from its menu (main_menu.cpp); the launcher and the menu F1 have what was in them.
 *
 * The title keeps them in one block that goes into the save (0x011E33B8). Once its main menu is there the save has been read:
 *  - a setting that was never made takes over what the save says, so nothing is lost for who had changed it in the title;
 *  - from then on ours counts: another value there is put right, and the title's sound is told as its page AUDIO did it (0x004897D4, 0x00489B68).
 *  - in a match the pause page can still change them: that is the player's word too, and becomes the setting.
 * The page's MUSIC CHANNEL had two more choices: the console's own playlists, which do not exist here, and NONE, which is our volume 0. */
#include "game_options.h"
#if defined(TM_TITLE_BCES01400)
#include "ppu_recomp.h"
#include "settings_file.h"
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string>

extern "C" { extern PPU_THREAD_LOCAL void (*g_trampoline_fn)(void*); extern volatile int tm_match_loaded; }
void func_006125AC(ppu_context*); void func_00610248(ppu_context*); void func_00619BA4(ppu_context*);

namespace {
constexpr uint32_t BLOCK = 0x011E33B8u, SOUND = 0x018F6570u, OUTPUT = 0x018F5F50u, MUSIC = 0x01904394u, SUBTITLES = 0x00F71088u;
struct Option { const char* name; uint32_t at; bool percent; int def, last; };
const Option OPTIONS[TM_GAME_OPTIONS] = { { "TM_SOUND_MUSIC", 0x04, true, 100, 100 }, { "TM_SOUND_EFFECTS", 0x08, true, 100, 100 }, { "TM_SOUND_VOICES", 0x0C, true, 100, 100 },
    { "TM_SOUND_FORMAT", 0x10, false, 3, 3 }, { "TM_SUBTITLES", 0x20, false, 0, 1 }, { "TM_HUD_RADAR", 0x1D, false, 0, 4 } };
std::atomic<int> s_want[TM_GAME_OPTIONS]; int s_had[TM_GAME_OPTIONS]; bool s_ready;      /* had: what stood there when it was last looked at */

int there(const Option& o) { if (!o.percent) return vm_read8(BLOCK + o.at); const uint32_t u = vm_read32(BLOCK + o.at); float f; memcpy(&f, &u, 4); return f >= 0 && f <= 1 ? (int)lroundf(f * 100) : 100; }
void call(ppu_context* ctx, void (*f)(ppu_context*), uint32_t a, uint32_t b, float x)      /* every register as it was, but not the reservation */
{
    const ppu_context was = *ctx; ctx->gpr[1] -= 0x100; ctx->gpr[3] = a; ctx->gpr[4] = b; ctx->fpr[1] = x; f(ctx);
    while (g_trampoline_fn) { void (*t)(void*) = g_trampoline_fn; g_trampoline_fn = nullptr; t(ctx); }
    const auto ra = ctx->reserve_addr; const auto rv = ctx->reserve_value; const auto rk = ctx->reserve_valid; *ctx = was; ctx->reserve_addr = ra; ctx->reserve_value = rv; ctx->reserve_valid = rk;
}
void put(ppu_context* ctx, int n, int v)
{
    const Option& o = OPTIONS[n]; const float f = v / 100.f; uint32_t u; memcpy(&u, &f, 4);
    if (o.percent) vm_write32(BLOCK + o.at, u); else vm_write8(BLOCK + o.at, (uint8_t)v);
    switch (n) {
    case TM_SOUND_MUSIC: call(ctx, func_006125AC, SOUND, 0, f); break;
    case TM_SOUND_EFFECTS: vm_write32(SOUND + 0x3DC, u); break;
    case TM_SOUND_VOICES: vm_write32(SOUND + 0x3E0, u); break;
    case TM_SOUND_FORMAT: call(ctx, func_00610248, OUTPUT, (uint32_t)v, 0); break;
    case TM_SUBTITLES: vm_write8(SUBTITLES, v != 0); break;
    default: break; }      /* the radar reads the block */
}
void store(int n, int v) { s_want[n] = v; tm_setting_keep(OPTIONS[n].name, std::to_string(v).c_str()); }
}

extern "C" int tm_game_option_get(int n) { if (n < 0 || n >= TM_GAME_OPTIONS) return 0; const int v = s_want[n]; return v < 0 ? OPTIONS[n].def : v; }
extern "C" void tm_game_option_set(int n, int v) { if (n >= 0 && n < TM_GAME_OPTIONS) s_want[n] = std::clamp(v, 0, OPTIONS[n].last); }
extern "C" void tm_game_options_init(void)
{
    for (int n = 0; n < TM_GAME_OPTIONS; n++) { s_want[n] = -1; const char* e = getenv(OPTIONS[n].name); if (e && *e >= '0' && *e <= '9') tm_game_option_set(n, atoi(e)); }
}
/* After each update of the menus, on the title's own thread (hle_extra.cpp); page: the one that takes input. */
void tm_game_options_frame(ppu_context* ctx, const char* page)
{
    if (!s_ready) {
        static ULONGLONG since; if (strcmp(page, "MainMenu")) { since = 0; return; }
        if (!since) since = GetTickCount64();
        if (GetTickCount64() - since < 500) return;
        s_ready = true;
        if (const int channel = vm_read8(BLOCK + 0x11); channel != 1) {      /* NONE, or the console's playlists: the title's own music, and silence as a volume */
            if (channel == 0 && s_want[TM_SOUND_MUSIC] < 0) store(TM_SOUND_MUSIC, 0);
            vm_write8(BLOCK + 0x11, 1); call(ctx, func_00619BA4, MUSIC, 1, 0); }
        for (int n = 0; n < TM_GAME_OPTIONS; n++) {
            const int v = there(OPTIONS[n]); s_had[n] = v; if (s_want[n] >= 0) continue;
            if (v != OPTIONS[n].def && v <= OPTIONS[n].last) { store(n, v); fprintf(stderr, "[options] %s=%d, from the save\n", OPTIONS[n].name, v); } else s_want[n] = OPTIONS[n].def; }
    }
    for (int n = 0; n < TM_GAME_OPTIONS; n++) {
        const int v = there(OPTIONS[n]), want = s_want[n];
        if (v != want) {
            if (tm_match_loaded && v != s_had[n] && v <= OPTIONS[n].last) { store(n, v); fprintf(stderr, "[options] %s=%d, from the pause page\n", OPTIONS[n].name, v); }
            else { put(ctx, n, want); fprintf(stderr, "[options] %s=%d (was %d)\n", OPTIONS[n].name, want, v); } }
        s_had[n] = there(OPTIONS[n]); }
}
#else
extern "C" void tm_game_options_init(void) {}
extern "C" int tm_game_option_get(int) { return 0; }
extern "C" void tm_game_option_set(int, int) {}
void tm_game_options_frame(struct ppu_context*, const char*) {}
#endif
