/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/*
 * The main menu (European build).
 *  - EXTRAS and EXIT (closes the game), a fifth and a sixth row. UiMainMenu's constructor (0x0047F4D0) puts its rows into a list one by one; behind the
 *    fourth ours are added the same way, so keys, mouse, controller and sounds treat them like the others. Their buttons in the menu's movie: key_prompts.cpp, more_rows.
 *  - QUICK ONLINE ACTION looked for a match on servers that are gone. It is the launcher's "Quick play" now, and
 *  - triangle (NETWORK LOG IN) says how it stands with our server: both in online_go.cpp.
 *  - MULTI-PLAYER: ONLINE is gone, LAN is ONLINE/LAN (owner, 2026-12-31).
 * Its page OPTIONS (owner, 2026-12-28): CONTROLS, DISPLAY and AUDIO are gone, for the launcher and the menu F1 have all of it (game_options.cpp).
 * CUSTOM PAINT SHOP stays, and the first row is ours: GAME SETTINGS opens the menu F1. The constructor (0x00482004) makes five rows from two
 * lists on its stack, words and buttons; the words are put there before the first row is made, the other rows get none, and the list ends after two.
 * EXTRAS (owner, 2026-12-29) is the same page of the title with other words: GAME MOVIES, its page MOVIES, and REPLAYS, our list (replay.cpp). The title
 * makes the page once and shows it again and again, so its title and words are changed when the row is chosen (dress); s_extras says which of the two it is.
 */
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <thread>
#include "match_cars.h"
#include "ppu_recomp.h"
void tm_roam_list(ppu_context*); bool tm_roam_row(ppu_context*);      /* free_roam.cpp: a fifth row of the page behind SINGLE PLAYER */

#ifdef TM_TITLE_BCES01400
extern "C" { extern PPU_THREAD_LOCAL void (*g_trampoline_fn)(void*); void ps3_indirect_call(ppu_context*); extern volatile int g_tm_exit_row /* key_prompts.cpp: the movie has the button */; void tm_replay_quit(void); void ps3_host_quit(const char* why); void tm_game_menu_show(void); }
void tm_online_quick(void);      /* online_go.cpp */ void tm_replay_list(void);      /* replay.cpp */
void func_005E00F0_lifted(ppu_context*); void func_007A8BFC_lifted(ppu_context*); void func_005E0A4C_lifted(ppu_context*); void func_004809A0_lifted(ppu_context*); void func_0048009C_lifted(ppu_context*); void func_004825E8_lifted(ppu_context*); void func_005E6FFC(ppu_context*); void func_005CBCDC(ppu_context*); void func_005CD850(ppu_context*);

namespace {
constexpr uint32_t TEXTS = 0x5FFF0800u;      /* unused by the title, behind those of online_people.cpp (32 bytes x 42) */
constexpr int QUICK = 2, OPTIONS = 3, EXTRAS = 4, EXIT = 5, PAINT = 0, MOVIES = 4 /* of the title's five */, PAGE_ROWS = 2 /* OPTIONS and EXTRAS; menu_mouse.cpp too */;
bool s_extras;      /* the page OPTIONS is EXTRAS */
uint32_t s_page, s_page_table, s_page_words[2] /* the title's: CUSTOM PAINT SHOP, MOVIES */;      /* the page OPTIONS, made once and shown again and again */
void run(ppu_context* ctx, void (*f)(ppu_context*)) { f(ctx); while (g_trampoline_fn) { void (*t)(void*) = g_trampoline_fn; g_trampoline_fn = nullptr; t(ctx); } }
/* Ours called in the middle of the title's: every register as it was, but not the reservation (stwcx. works only in the thread's own context). */
struct Kept { ppu_context* c; ppu_context was; explicit Kept(ppu_context* ctx) : c(ctx), was(*ctx) { c->gpr[1] -= 0x100; }
              ~Kept() { const auto a = c->reserve_addr; const auto v = c->reserve_value; const auto k = c->reserve_valid; *c = was; c->reserve_addr = a; c->reserve_value = v; c->reserve_valid = k; } };
uint32_t words(const char* s) { static uint32_t next = TEXTS; const uint32_t at = next; for (;; s++) { vm_write16(next, (uint8_t)*s); next += 2; if (!*s) return at; } }
uint32_t letters(const char* s) { static uint32_t next = TEXTS + 0x200; const uint32_t at = next; for (;; s++) { vm_write8(next++, (uint8_t)*s); if (!*s) return at; } }
/* The page's own title and words for OPTIONS or EXTRAS. SetText as 005E6FFC does it: movie->Invoke("%s.SetText", result, values, 1). */
void dress(ppu_context* ctx)
{
    const uint32_t movie = s_page && vm_read32(s_page) == s_page_table ? vm_read32(s_page + 0x58) : 0; if (!movie || !s_page_words[0]) return;
    static const uint32_t extras = words("EXTRAS"), options = words("OPTIONS"), settings = words("GAME SETTINGS"), replays = words("REPLAYS"), set[2] = { letters("OptionsMenu.PaintBtn.SetText"), letters("OptionsMenu.ControlsBtn.SetText") };
    const uint32_t text[2] = { s_extras ? s_page_words[1] : settings, s_extras ? replays : s_page_words[0] };
    const Kept kept(ctx); const uint32_t at = (uint32_t)ctx->gpr[1] + 0x80;
    ctx->gpr[3] = s_page; ctx->gpr[4] = s_extras ? extras : options; run(ctx, func_005CD850);
    for (int i = 0; i < 2; i++) {
        vm_write32(at + 0x00, 0); vm_write32(at + 0x04, 5); vm_write32(at + 0x08, text[i]); vm_write32(at + 0x0C, 0);      /* a value: words */
        vm_write32(at + 0x10, 0); vm_write32(at + 0x14, 0); vm_write32(at + 0x18, 0); vm_write32(at + 0x1C, 0);      /* the answer: none */
        ctx->gpr[3] = movie; ctx->gpr[4] = set[i]; ctx->gpr[5] = at + 0x10; ctx->gpr[6] = at; ctx->gpr[7] = 1; ctx->ctr = vm_read32(vm_read32(vm_read32(movie) + 0x58)); ps3_indirect_call(ctx); run(ctx, [](ppu_context*) {}); }
}
}

/* A list for so many rows. */
void func_005E00F0(ppu_context* ctx)
{
    if ((uint32_t)ctx->lr == 0x0047F714u && g_tm_exit_row) ctx->gpr[4] = 6;
    tm_roam_list(ctx); tm_match_cars_list(ctx);
    if ((uint32_t)ctx->lr == 0x004822C4u) {      /* the page OPTIONS: its five words at +0x7C of the stack */
        static const uint32_t settings = words("GAME SETTINGS"), replays = words("REPLAYS"), none = words(""); const uint32_t w = (uint32_t)ctx->gpr[1] + 0x7C, paint = vm_read32(w + 4 * PAINT), movies = vm_read32(w + 4 * MOVIES);
        s_page_words[0] = paint; s_page_words[1] = movies;
        const uint32_t rows[5] = { s_extras ? movies : settings, s_extras ? replays : paint, none, none, none }; for (int i = 0; i < 5; i++) vm_write32(w + 4 * i, rows[i]); }
    func_005E00F0_lifted(ctx);
}
/* A row (list, widget, button's name, movie). In the constructor's loop: r26 = which, r27 = the list, r30 = the page, r31 = what makes widgets. */
void func_005E0A4C(ppu_context* ctx)
{
    if (tm_roam_row(ctx)) return;
    if ((uint32_t)ctx->lr == 0x00482350u) {      /* r26 = which, r30 = the page OPTIONS */
        const uint32_t row = (uint32_t)ctx->gpr[26], page = (uint32_t)ctx->gpr[30]; run(ctx, func_005E0A4C_lifted); if (row != 4) return; vm_write8(vm_read32(page + 0x8C) + 0x20, PAGE_ROWS); s_page = page; s_page_table = vm_read32(page);
        if (s_extras) { static const uint32_t title = words("EXTRAS"); const Kept kept(ctx); ctx->gpr[3] = page; ctx->gpr[4] = title; run(ctx, func_005CD850); } return; }
    const bool last = (uint32_t)ctx->lr == 0x0047F7B0u && (uint32_t)ctx->gpr[26] == 3 && g_tm_exit_row; const uint64_t list = ctx->gpr[27], page = ctx->gpr[30], maker = ctx->gpr[31];
    run(ctx, func_005E0A4C_lifted); if (!last) return;
    const uint32_t movie = vm_read32((uint32_t)page + 0x58); if (!movie) return;
    static const struct { uint32_t text, name; } more[2] = { { words("EXTRAS"), letters("MainMenu.btn4") }, { words("EXIT"), letters("MainMenu.btn5") } };
    for (const auto& [text, name] : more) {
    const Kept kept(ctx);
    ctx->gpr[3] = maker; ctx->gpr[4] = vm_read16((uint32_t)page + 0x94); ctx->gpr[5] = vm_read16((uint32_t)page + 0x96); ctx->gpr[6] = text; ctx->gpr[7] = name; ctx->gpr[8] = movie; run(ctx, func_005E6FFC);
    const uint64_t row = (uint32_t)ctx->gpr[3]; ctx->gpr[3] = list; ctx->gpr[4] = row; ctx->gpr[5] = name; ctx->gpr[6] = movie; run(ctx, func_005E0A4C_lifted); }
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
    if (row == EXTRAS) { s_extras = true; dress(ctx); vm_write8(list + 0x30, OPTIONS); run(ctx, func_004809A0_lifted); vm_write8(list + 0x30, EXTRAS); return; }
    if (row != EXIT && row != QUICK) { if (row == OPTIONS) { s_extras = false; dress(ctx); } func_004809A0_lifted(ctx); return; }
    if (row == QUICK) { tm_online_quick(); return; }      /* the page stays: it is left through its own rows (online_go.cpp) */
    { const Kept kept(ctx); run(ctx, func_005CBCDC); }      /* the page fades out */
    static bool once; if (once) return; once = true; fprintf(stderr, "[menu] EXIT\n");
    std::thread([] { tm_replay_quit(); ps3_host_quit("main menu"); Sleep(20000); TerminateProcess(GetCurrentProcess(), 0); }).detach();      /* it waits for a save that is being written */
}
/* UiOptionsMenu::onSelect(this): the list at +0x8C. OPTIONS: GAME SETTINGS, the title's first row; EXTRAS: the title's fifth, REPLAYS. */
void func_004825E8(ppu_context* ctx)
{
    const uint32_t list = vm_read32((uint32_t)ctx->gpr[3] + 0x8C); if (!list) { func_004825E8_lifted(ctx); return; } const uint8_t row = vm_read8(list + 0x30);
    if (row == (s_extras ? 1 : 0)) { if (s_extras) tm_replay_list(); else tm_game_menu_show(); return; }      /* the page stays below it */
    vm_write8(list + 0x30, s_extras ? MOVIES : PAINT); run(ctx, func_004825E8_lifted); vm_write8(list + 0x30, row);
}
/* MULTI-PLAYER MODE SELECT, UiMultiplayerMenu (constructor 0x0049A7D0, onEnter 0x0049AE40, once a frame 0x0049B3FC): ONLINE led to servers that are gone. Its row is not in the movie any more (key_prompts.cpp, one_row), and the title itself
 * switches the row off and steps over it while nobody has logged in there: that is what it hears on this page, always. LAN, the way to our online play, is ONLINE/LAN. */
void func_0024D70C_lifted(ppu_context* ctx);
void func_0024D70C(ppu_context* ctx) { const uint32_t from = (uint32_t)ctx->lr; if (from > 0x0049AE40u && from < 0x0049B8BCu) { ctx->gpr[3] = 0; return; } func_0024D70C_lifted(ctx); }
static uint32_t one_row_text(uint32_t id, uint32_t from)
{
    if (from < 0x0049A538u || from >= 0x0049B8BCu) return 0;
    if (id == 0x44u) { static const uint32_t t = words("ONLINE/LAN"); return t; }
    if (id == 0x124u) { static const uint32_t t = words("ONLINE AND LAN GAMES"); return t; }      /* the line below, for this row */
    return 0;
}
/* The title's words by number that are others here: at triangle "log in" to servers that are gone, and MOVIES. 0 = the title's own. */
uint32_t tm_main_menu_text(ppu_context* ctx) { if (const uint32_t t = one_row_text((uint32_t)ctx->gpr[4], (uint32_t)ctx->lr)) return t; if ((uint32_t)ctx->gpr[4] == 0x2B16u) { static const uint32_t m = words("GAME MOVIES"); return m; } if ((uint32_t)ctx->gpr[4] != 0xC4Bu) return 0; static const uint32_t t = words(" ONLINE STATUS"); return t; }
/* The memory of the title's menu library (Scaleform), one block of 36 MB. GAME ROOM > SETTINGS draws a map as one shape: Watkyn's Harbor and Sunsprings have 34,000
 * points, and their 272 KB in one piece were often not to be had any more. The library does not look: it copied its points from address 0 (coloured triangles over the map).
 * GSysAllocStatic(this, block, bytes, second block, bytes, ..) takes up to four blocks; the second is ours, used when the first is full. */
void func_007A8BFC(ppu_context* ctx)
{
    static const bool on = [] { const char* e = getenv("TM_MENU_MEMORY"); return !e || *e != '0'; }();
    if (on && (uint32_t)ctx->lr == 0x005B2904u && !(uint32_t)ctx->gpr[6]) { ctx->gpr[6] = 0x5E000000u /* unused by the title, behind the vehicles of our_cars.cpp */; ctx->gpr[7] = 0x01000000u; }
    func_007A8BFC_lifted(ctx);
}
#else
uint32_t tm_main_menu_text(struct ppu_context*) { return 0; }
#endif
