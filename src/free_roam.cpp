/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/*
 * FREE ROAM (European build): SINGLE PLAYER > FREE ROAM, a map without opponents and without an end.
 *
 * It is a fifth row of the page _1pModes (UiOffline1pModes, constructor 0x0049D2B0; its button in the menu's movie: key_prompts.cpp, mode_row) and
 * goes the way of CHALLENGE: the same setup page (GameSetup_1P, constructor 0x003E1560), the same vehicle select. On the setup page three rows that
 * mean nothing without opponents carry something else as long as it is open for free roam, and are CHALLENGE's own again after that:
 *   GAME OPTIONS -> DAMAGE            the selector at +0x238 of the page, two of its three choices
 *   BOTS         -> TIME AND WEATHER  +0x20C (room for 16 choices): the moods of arena.cpp, for this match only
 *   DIFFICULTY   -> ENDLESS           +0x240: nothing, turbo, turbo and weapons (cheats.cpp does it)
 * The words of all rows are given to the movie anew in every frame, in func_005D3438 (page, line, label, value): ours go in there.
 *
 * The match: with ACCEPT the three selectors stand at CHALLENGE's first choice with no opponents, and when the match loads the kind of game
 * (0x0120ABC4) becomes 9. That is the title's own kind for driving alone (its page has a switched-off row DEBUG DRIVING above STORY): nothing
 * counts opponents, a wrecked vehicle comes back, the match never ends, and the pause page leads out.
 * Nothing of it is kept: no records.txt, no replay, no film, no trophies (records, replay_world, hle_extra, trophies .cpp ask tm_roam_on).
 */
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "match_cars.h"
#include "ppu_recomp.h"

#ifdef TM_TITLE_BCES01400
extern "C" { extern PPU_THREAD_LOCAL void (*g_trampoline_fn)(void*); extern volatile int g_tm_roam_row /* key_prompts.cpp: the movie has the button */; void tm_arena_roam(int mood); }
void func_005E0A4C_lifted(ppu_context*); void func_0049D890_lifted(ppu_context*); void func_003E2F58_lifted(ppu_context*); void func_003E3098_lifted(ppu_context*); void func_003E297C_lifted(ppu_context*); void func_005D3438_lifted(ppu_context*);
void func_005E6FFC(ppu_context*); void func_005E0DF8(ppu_context*); void func_005CDA84(ppu_context*); void func_005EA710(ppu_context*);

namespace {
constexpr uint32_t WORDS = 0x5FFF4000u /* unused by the title, behind those of arena.cpp */, HINT = 0x00CB3524u, BANNER = 0x00CB35A0u /* the title's names of two texts of the page */;
constexpr uint32_t KIND = 0x0120ABC4u, LIVES = 0x0120AC88u, HARD = 0x011E33B8u /* DIFFICULTY's choice */, BOTS = 0x01624B1Du /* its upper half */;
constexpr uint32_t DAMAGE = 0x238u, LIGHT = 0x20Cu, ENDLESS = 0x240u, ROWS = 0x1F4u, LIGHT_ROW = 3;
constexpr int ROAM = 4, CHALLENGE = 2;
constexpr int LIGHTS = 7;      /* as the maps are, and the six moods of arena.cpp */
enum { NONE, CHOSEN /* the row, its page comes */, ON };
std::atomic<int> s_state{ NONE };
struct Option { uint32_t at; int count, choice, usual, titles; } s_options[] = { { DAMAGE, 2, 1, 1, 0 }, { LIGHT, LIGHTS, 0, 0, 0 }, { ENDLESS, 3, 0, 0, 0 } };
uint32_t s_page /* changed for free roam */, s_flags; bool s_open, s_hint; int s_back; uint8_t s_hard;

bool there(uint32_t p) { return p >= 0x10000u && p < 0x50000000u; }
void run(ppu_context* ctx, void (*f)(ppu_context*)) { f(ctx); while (g_trampoline_fn) { void (*t)(void*) = g_trampoline_fn; g_trampoline_fn = nullptr; t(ctx); } }
/* A function of the title called between its own: every register as it was, but not the reservation (stwcx. works only in the thread's own context). */
uint32_t call(ppu_context* ctx, void (*f)(ppu_context*), uint32_t a, uint32_t b = 0, uint32_t c = 0)
{
    const ppu_context was = *ctx; ctx->gpr[1] -= 0x100; ctx->gpr[3] = a; ctx->gpr[4] = b; ctx->gpr[5] = c; run(ctx, f); const uint32_t r = (uint32_t)ctx->gpr[3];
    const auto ra = ctx->reserve_addr; const auto rv = ctx->reserve_value; const auto rk = ctx->reserve_valid; *ctx = was; ctx->reserve_addr = ra; ctx->reserve_value = rv; ctx->reserve_valid = rk; return r;
}
uint32_t words(const char* s) { static uint32_t next = WORDS; const uint32_t at = next; for (;; s++) { vm_write16(next, (uint8_t)*s); next += 2; if (!*s) return at; } }
uint32_t letters(const char* s) { static uint32_t next = WORDS + 0xE00u; const uint32_t at = next; for (;; s++) { vm_write8(next++, (uint8_t)*s); if (!*s) return at; } }
uint32_t selector(uint32_t page, uint32_t at) { const uint32_t s = vm_read32(page + at); return there(s) ? s : 0; }
uint32_t row_of(uint32_t list, uint32_t i) { const uint32_t rows = vm_read32(list + 4 + 0x18), row = there(rows) ? vm_read32(rows + 4 * i) : 0; return there(row) ? row : 0; }

void hint(ppu_context* ctx, uint32_t page)
{
    static const uint32_t text = words("Drive around on your own: no opponents, no time limit and no end. A wrecked vehicle comes back. Pause and choose Quit to leave.");
    const uint32_t box = vm_read32(page + 0x21Cu), line = there(box) ? vm_read32(box + 0x10u) : 0; if (there(line)) call(ctx, func_005EA710, line, text);
    call(ctx, func_005CDA84, page, HINT, text);
}
void put(ppu_context* ctx, uint32_t page) { for (Option& o : s_options) if (const uint32_t s = selector(page, o.at)) call(ctx, func_005E0DF8, s, (uint32_t)o.choice); }
/* The setup page is for free roam from here on ... */
void dress(ppu_context* ctx, uint32_t page)
{
    if (s_page != page) { s_page = page; for (Option& o : s_options) if (const uint32_t s = selector(page, o.at)) { o.titles = vm_read8(s + 0x20u); if (o.titles >= o.count) vm_write8(s + 0x20u, (uint8_t)o.count); else o.titles = 0; }
        const uint32_t s = selector(page, LIGHT), none = s ? row_of(s, 0) : 0; if (none) { s_flags = vm_read16(none + 2); vm_write16(none + 2, (uint16_t)(s_flags & ~4u)); } s_hard = vm_read8(HARD); }      /* "0 bots" cannot be chosen in CHALLENGE */
    static const uint32_t name = words("FREE ROAM"); call(ctx, func_005CDA84, page, BANNER, name); put(ctx, page); hint(ctx, page);
}
/* ... and CHALLENGE's again. */
void undress()
{
    if (!s_page) return; const uint32_t page = s_page; s_page = 0; s_hint = true;
    for (Option& o : s_options) if (const uint32_t s = selector(page, o.at)) { if (vm_read8(s + 0x30u) >= o.count) vm_write8(s + 0x30u, 0); if (o.titles) vm_write8(s + 0x20u, (uint8_t)o.titles); }
    if (const uint32_t s = selector(page, LIGHT), none = s ? row_of(s, 0) : 0; none) vm_write16(none + 2, (uint16_t)s_flags);
    vm_write8(HARD, s_hard);
}
void off(const char* why) { if (s_state.exchange(NONE) != NONE) fprintf(stderr, "[roam] off (%s)\n", why); undress(); tm_arena_roam(-1); }
}

/* For the others: this match, or the way into it, is free roam. */
extern "C" int tm_roam_on(void) { return s_state == ON; }
/* What the player's vehicle has in this match (cheats.cpp): 1 no damage, 2 turbo, 4 weapons. */
extern "C" int tm_roam_help(void) { return s_state != ON ? 0 : (s_options[0].choice ? 0 : 1) | (s_options[2].choice > 0 ? 2 : 0) | (s_options[2].choice > 1 ? 4 : 0); }
/* A match loads (1), or the menus (0): before anything of it (hle_extra.cpp). */
extern "C" void tm_roam_load(int match)
{
    if (!match || s_state != ON) { tm_arena_roam(-1); return; }
    vm_write32(KIND, 9); vm_write32(LIVES, 0); vm_write8(BOTS, vm_read8(BOTS) & 0x0Fu); tm_arena_roam(s_options[1].choice - 1);
    fprintf(stderr, "[roam] damage %d, light %d, endless %d\n", s_options[0].choice, s_options[1].choice, s_options[2].choice);
}
/* After each update of the menus (menu_mouse.cpp): the page in front, its name. */
void tm_roam_frame(ppu_context* ctx, uint32_t menu, const char* page)
{
    const bool setup = menu && !strcmp(page, "GameSetup_1P"), modes = menu && !strcmp(page, "_1pModes");
    if (setup && s_state == CHOSEN) { s_state = ON; s_open = false; fprintf(stderr, "[roam] on\n"); }
    if ((modes && s_state == ON) || (menu && (!strcmp(page, "MainMenu") || !strncmp(page, "Story", 5) || !strncmp(page, "GameSetup_2", 11) || !strncmp(page, "GameSetup_4", 11)) && s_state != NONE)) { if (modes) s_back = 1; off(page); }
    if (modes && s_back) {      /* back from it: the title puts the cursor on its first row */
        const uint32_t list = vm_read32(menu + 0x8Cu); if (there(list) && vm_read8(list + 0x20u) > ROAM) { if ((int8_t)vm_read8(list + 0x30u) != ROAM) call(ctx, func_005E0DF8, list, ROAM); if (++s_back > 3) s_back = 0; } else s_back = 0; }
    if (!setup) { s_open = false; if (!modes) s_back = 0; return; }
    if (s_state != ON) { if (s_hint) { s_hint = false; call(ctx, func_003E297C_lifted, menu); } return; }
    if (!s_open) { s_open = true; dress(ctx, menu); }
    for (Option& o : s_options) if (const uint32_t s = selector(menu, o.at)) o.choice = vm_read8(s + 0x30u) < o.count ? vm_read8(s + 0x30u) : o.usual;
    const uint32_t list = vm_read32(menu + ROWS), row = there(list) ? row_of(list, LIGHT_ROW) : 0; if (row) vm_write16(row + 2, (uint16_t)(vm_read16(row + 2) & ~4u));      /* the title takes BOTS away unless GAME OPTIONS stands at its first choice */
}

/* The rows of the page _1pModes (main_menu.cpp has the two functions): how many, and ours behind the fourth. In the loop: r26 = the list, r27 = which, r30 = the page, r31 = what makes widgets. */
void tm_roam_list(ppu_context* ctx) { if ((uint32_t)ctx->lr == 0x0049D458u && g_tm_roam_row) ctx->gpr[4] = ROAM + 1; }
bool tm_roam_row(ppu_context* ctx)
{
    if ((uint32_t)ctx->lr != 0x0049D4ECu || (uint32_t)ctx->gpr[27] != 3 || !g_tm_roam_row) return false;
    const uint64_t list = ctx->gpr[26], page = ctx->gpr[30], maker = ctx->gpr[31]; run(ctx, func_005E0A4C_lifted); const uint32_t movie = vm_read32((uint32_t)page + 0x58u); if (!movie) return true;
    static const uint32_t text = words("FREE ROAM"), name = letters("_1pModes.btn4"); const ppu_context was = *ctx; ctx->gpr[1] -= 0x100;
    ctx->gpr[3] = maker; ctx->gpr[4] = vm_read16((uint32_t)page + 0x94u); ctx->gpr[5] = vm_read16((uint32_t)page + 0x96u); ctx->gpr[6] = text; ctx->gpr[7] = name; ctx->gpr[8] = movie; run(ctx, func_005E6FFC);
    const uint64_t row = (uint32_t)ctx->gpr[3]; ctx->gpr[3] = list; ctx->gpr[4] = row; ctx->gpr[5] = name; ctx->gpr[6] = movie; run(ctx, func_005E0A4C_lifted);
    const auto ra = ctx->reserve_addr; const auto rv = ctx->reserve_value; const auto rk = ctx->reserve_valid; *ctx = was; ctx->reserve_addr = ra; ctx->reserve_value = rv; ctx->reserve_valid = rk; return true;
}
/* _1pModes, a row is chosen (this): ours goes the way of CHALLENGE. */
void func_0049D890(ppu_context* ctx)
{
    const uint32_t list = vm_read32((uint32_t)ctx->gpr[3] + 0x8Cu); if (!list || (int8_t)vm_read8(list + 0x30u) != ROAM) { if (s_state != NONE) off("another row"); func_0049D890_lifted(ctx); return; }
    s_state = CHOSEN; vm_write8(list + 0x30u, CHALLENGE); run(ctx, func_0049D890_lifted); vm_write8(list + 0x30u, ROAM);
}
/* The setup page, ACCEPT (this): the title reads its selectors here, and gets a CHALLENGE without opponents. */
void func_003E2F58(ppu_context* ctx)
{
    const uint32_t page = (uint32_t)ctx->gpr[3]; if (s_state != ON || page != s_page) { tm_match_cars_accept(page); func_003E2F58_lifted(ctx); return; }
    for (const Option& o : s_options) if (const uint32_t s = selector(page, o.at)) vm_write8(s + 0x30u, 0);
    run(ctx, func_003E2F58_lifted); for (const Option& o : s_options) if (const uint32_t s = selector(page, o.at)) vm_write8(s + 0x30u, (uint8_t)o.choice);
}
/* The setup page, DEFAULT (this). */
void func_003E3098(ppu_context* ctx)
{
    const uint32_t page = (uint32_t)ctx->gpr[3]; run(ctx, func_003E3098_lifted); tm_match_cars_default(ctx, page); if (s_state != ON || page != s_page) return;
    for (Option& o : s_options) o.choice = o.usual; put(ctx, page);
}
/* The setup page, the text beside the rows (this): the title has one for each kind of match. */
void func_003E297C(ppu_context* ctx) { const uint32_t page = (uint32_t)ctx->gpr[3]; if (s_state == ON && page == s_page) hint(ctx, page); else if (!tm_match_cars_hint(ctx, page)) func_003E297C_lifted(ctx); }
/* A line of a page (page, which, label, value), once a frame. */
void func_005D3438(ppu_context* ctx)
{
    if (s_state == ON && s_page && (uint32_t)ctx->gpr[3] == s_page) {
        static const uint32_t names[] = { words("DAMAGE"), words("TIME AND WEATHER"), words("ENDLESS") }, yes[] = { words("NO"), words("YES") }, endless[] = { words("NOTHING"), words("TURBO"), words("TURBO AND WEAPONS") },
            lights[LIGHTS] = { words("AS USUAL"), words("NIGHT"), words("SUNSET"), words("THICK FOG"), words("WINTER MORNING"), words("BLOOD MOON"), words("TOXIC") };      /* k_moods of arena.cpp */
        const int i = (uint32_t)ctx->lr == 0x003E26D4u ? 0 : (uint32_t)ctx->lr == 0x003E2778u ? 1 : (uint32_t)ctx->lr == 0x003E27B0u ? 2 : -1;
        if (i >= 0) if (const uint32_t s = selector(s_page, s_options[i].at)) { const int c = vm_read8(s + 0x30u) < s_options[i].count ? vm_read8(s + 0x30u) : s_options[i].usual; ctx->gpr[5] = names[i]; ctx->gpr[6] = i == 0 ? yes[c] : i == 1 ? lights[c] : endless[c]; } }
    func_005D3438_lifted(ctx);
}
#else
extern "C" int tm_roam_on(void) { return 0; }
extern "C" int tm_roam_help(void) { return 0; }
extern "C" void tm_roam_load(int) {}
#endif
