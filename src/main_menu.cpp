/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/*
 * The main menu (European build).
 *  - EXIT, a fifth row that closes the game. UiMainMenu's constructor (0x0047F4D0) puts its rows into a list one by one; behind the fourth ours is
 *    added the same way, so keys, mouse, controller and sounds treat it like the others. Its button in the menu's movie: key_prompts.cpp, exit_row.
 *  - QUICK ONLINE ACTION looked for a match on servers that are gone. It is the launcher's "Quick play" now, and
 *  - triangle (NETWORK LOG IN) says how it stands with our server: both in online_go.cpp.
 */
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <thread>
#include "ppu_recomp.h"

#ifdef TM_TITLE_BCES01400
extern "C" { extern PPU_THREAD_LOCAL void (*g_trampoline_fn)(void*); extern volatile int g_tm_exit_row /* key_prompts.cpp: the movie has the button */; void tm_replay_quit(void); void ps3_host_quit(const char* why); }
void tm_online_quick(void);      /* online_go.cpp */
void func_005E00F0_lifted(ppu_context*); void func_005E0A4C_lifted(ppu_context*); void func_004809A0_lifted(ppu_context*); void func_0048009C_lifted(ppu_context*); void func_005E6FFC(ppu_context*); void func_005CBCDC(ppu_context*);

namespace {
constexpr uint32_t TEXTS = 0x5FFF0800u;      /* unused by the title, behind those of online_people.cpp (32 bytes x 42) */
constexpr int EXIT = 4, QUICK = 2;
void run(ppu_context* ctx, void (*f)(ppu_context*)) { f(ctx); while (g_trampoline_fn) { void (*t)(void*) = g_trampoline_fn; g_trampoline_fn = nullptr; t(ctx); } }
/* Ours called in the middle of the title's: every register as it was, but not the reservation (stwcx. works only in the thread's own context). */
struct Kept { ppu_context* c; ppu_context was; explicit Kept(ppu_context* ctx) : c(ctx), was(*ctx) { c->gpr[1] -= 0x100; }
              ~Kept() { const auto a = c->reserve_addr; const auto v = c->reserve_value; const auto k = c->reserve_valid; *c = was; c->reserve_addr = a; c->reserve_value = v; c->reserve_valid = k; } };
uint32_t words(const char* s) { static uint32_t next = TEXTS; const uint32_t at = next; for (;; s++) { vm_write16(next, (uint8_t)*s); next += 2; if (!*s) return at; } }
uint32_t letters(const char* s) { const uint32_t at = TEXTS + 0x100; for (uint32_t i = 0;; i++) { vm_write8(at + i, (uint8_t)s[i]); if (!s[i]) return at; } }
}

/* A list for so many rows. */
void func_005E00F0(ppu_context* ctx) { if ((uint32_t)ctx->lr == 0x0047F714u && g_tm_exit_row) ctx->gpr[4] = 5; func_005E00F0_lifted(ctx); }
/* A row (list, widget, button's name, movie). In the constructor's loop: r26 = which, r27 = the list, r30 = the page, r31 = what makes widgets. */
void func_005E0A4C(ppu_context* ctx)
{
    const bool last = (uint32_t)ctx->lr == 0x0047F7B0u && (uint32_t)ctx->gpr[26] == 3 && g_tm_exit_row; const uint64_t list = ctx->gpr[27], page = ctx->gpr[30], maker = ctx->gpr[31];
    run(ctx, func_005E0A4C_lifted); if (!last) return;
    const uint32_t movie = vm_read32((uint32_t)page + 0x58); if (!movie) return;
    static const uint32_t text = words("EXIT"), name = letters("MainMenu.btn4");
    const Kept kept(ctx);
    ctx->gpr[3] = maker; ctx->gpr[4] = vm_read16((uint32_t)page + 0x94); ctx->gpr[5] = vm_read16((uint32_t)page + 0x96); ctx->gpr[6] = text; ctx->gpr[7] = name; ctx->gpr[8] = movie; run(ctx, func_005E6FFC);
    const uint64_t row = (uint32_t)ctx->gpr[3]; ctx->gpr[3] = list; ctx->gpr[4] = row; ctx->gpr[5] = name; ctx->gpr[6] = movie; run(ctx, func_005E0A4C_lifted);
}
/* Once a frame: the title switches QUICK ONLINE ACTION off (bit 4 of a row's word +2) while nobody has logged in to its own servers, and leaves that row if it is chosen. */
void func_0048009C(ppu_context* ctx)
{
    const uint32_t list = vm_read32((uint32_t)ctx->gpr[3] + 0x88); const bool here = list && vm_read8(list + 0x30) == QUICK;
    if (here) vm_write8(list + 0x30, 3); run(ctx, func_0048009C_lifted); if (here && vm_read8(list + 0x30) == 3) vm_write8(list + 0x30, QUICK);
    if (!list) return; const uint32_t rows = vm_read32(list + 4 + 0x18), row = rows ? vm_read32(rows + 4 * QUICK) : 0; if (row) vm_write16(row + 2, (uint16_t)(vm_read16(row + 2) & ~4u));
}
/* UiMainMenu::onSelect(this): the list at +0x88, its row at +0x30. */
void func_004809A0(ppu_context* ctx)
{
    const uint32_t list = vm_read32((uint32_t)ctx->gpr[3] + 0x88); const int row = list ? (int8_t)vm_read8(list + 0x30) : -1;
    if (row != EXIT && row != QUICK) { func_004809A0_lifted(ctx); return; }
    if (row == QUICK) { tm_online_quick(); return; }      /* the page stays: it is left through its own rows (online_go.cpp) */
    { const Kept kept(ctx); run(ctx, func_005CBCDC); }      /* the page fades out */
    static bool once; if (once) return; once = true; fprintf(stderr, "[menu] EXIT\n");
    std::thread([] { tm_replay_quit(); ps3_host_quit("main menu"); Sleep(20000); TerminateProcess(GetCurrentProcess(), 0); }).detach();      /* it waits for a save that is being written */
}
/* The words at triangle: "log in" to servers that are gone. 0 = the title's own. */
uint32_t tm_main_menu_text(ppu_context* ctx) { if ((uint32_t)ctx->gpr[4] != 0xC4Bu) return 0; static const uint32_t t = words(" ONLINE STATUS"); return t; }
#else
uint32_t tm_main_menu_text(struct ppu_context*) { return 0; }
#endif
