/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/*
 * Which vehicles a match may have, and what each opponent drives (European build).
 *
 * CHALLENGE: four rows more on the title's own page of settings (GameSetup_1P, constructor 0x003E1560), made of the title's own widgets, so that
 * focus, arrows, sounds and mouse are the title's: VEHICLE (which one is meant), ALLOWED (yes or no), OPPONENT (which one), DRIVES (random or one).
 * Their lines are in the menu's movie: key_prompts.cpp, setup_lines. The title spaces the lines in func_003E2318, for eight; ours does it for all.
 * With ACCEPT the choices hold until the menus lead elsewhere. Vehicle select asks "is it locked" (dlc.cpp) and hears yes for what is not allowed;
 * what an opponent gets is decided where the title writes down who drives what and where it loads the vehicle (replay_world.cpp has both hooks).
 *
 * LAN and online rooms: VEHICLE and VEHICLE ALLOWED at the end of the room's settings (_pane_unrankedSettings of the room page, constructor 0x004273F8,
 * 47 rows; the movie has lines for 51). The title itself has a number for each vehicle among the room's rules, how many of it a room may have
 * (0x015DB800 + 0xCC2, 16 = any number), sends it to everybody in the room and keeps to it; its own page only offers it for five vehicles.
 * Not allowed is 0 there.
 */
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include "match_cars.h"
#include "our_cars.h"
#include "ppu_recomp.h"

#ifdef TM_TITLE_BCES01400
extern "C" { extern PPU_THREAD_LOCAL void (*g_trampoline_fn)(void*); extern volatile int g_tm_setup_lines /* key_prompts.cpp: the movie has the lines */; int tm_roam_on(void); }
void func_005E08B4_lifted(ppu_context*); void func_003E2318_lifted(ppu_context*); void func_003E297C_lifted(ppu_context*);
void func_005D5388(ppu_context*); void func_0010A1DC(ppu_context*); void func_0010A1EC(ppu_context*); void func_005E6F94(ppu_context*); void func_005D59AC(ppu_context*); void func_005C80A4(ppu_context*);
void func_005BD5EC(ppu_context*); void func_005BD98C(ppu_context*); void func_005BD620(ppu_context*); void func_005E02E0(ppu_context*); void func_0034F060(ppu_context*); void func_005D2ED0(ppu_context*);
void func_005D3438(ppu_context*); void func_005D3FFC(ppu_context*); void func_005D357C(ppu_context*); void func_005D2014(ppu_context*); void func_005E0DF8(ppu_context*); void func_005CDA84(ppu_context*); void func_005EA710(ppu_context*);
void func_00182A1C(ppu_context*); void func_000870D8(ppu_context*); void func_005D3234(ppu_context*); void func_005D34D0(ppu_context*); void func_005CDD5C(ppu_context*);
void func_004420B0_lifted(ppu_context*); void func_0043F454_lifted(ppu_context*); void func_0043B8C4_lifted(ppu_context*); void func_004ADED4_lifted(ppu_context*); void func_004AF9B8_lifted(ppu_context*); void func_004AFEC0(ppu_context*); void func_004ADBA8(ppu_context*); void func_004375F8(ppu_context*); void func_0042DEA4_lifted(ppu_context*);

namespace {
constexpr uint32_t WORDS = 0x5FFF6000u /* unused by the title, behind those of free_roam.cpp */, HINT_TEXT = 0x5FFF7000u, HINT_SIZE = 0x400u, NAME = 0x5FFF7C00u, HINT = 0x00CB3524u, LOCAL = 0x00CB3534u /* "notrans" */, UP = 0x00CB3608u, DOWN = 0x00CB3618u;
constexpr uint32_t ROWS = 0x1F4u, KIND = 0x238u, BOTS = 0x20Cu;      /* of the page: its list, the selectors of GAME OPTIONS and BOTS */
constexpr int FIRST = 900, ALL = 25, TITLES = 8, OPPONENTS = 10; constexpr uint32_t OFF = 4 /* a widget's flag: cannot be reached */;
enum { VEHICLE, ALLOWED, OPPONENT, DRIVES, OURS };
constexpr int BY_BOTS[] = { 900, 901, 902, 904, 905, 908, 910, 912, 913, 914, 915, 917, 918, 919, 921 };      /* the title's own lists of what a random opponent may get */

uint32_t s_page, s_select[OURS]; std::vector<int> s_cars, s_drives /* [0] = 0: random */; int s_seen[OURS];
struct Room { uint32_t page /* the room's, with our rows */, select[2]; std::vector<int> cars; int seen[2]; bool no[ALL]; int wait; } s_room;
constexpr uint32_t ROOM_ROWS = 0x23Cu, ROOM_PANE = 0xE4u /* 2: the settings are open */, ROOM_TITLES = 0x2F, LIMITS = 0x015DB800u + 0xCC2u, ANY = 16, PANE = 0x00CB7070u, PANE_HINT = 0x00CB7570u, TABLE = 0x00CE4AF8u /* "notrans" */;
struct { int car; uint32_t at; } LIMITED[] = { { 905, 0x690u }, { 908, 0x6ECu }, { 924, 0x634u }, { 909, 0x5D8u }, { 918, 0x748u } };      /* the title's own rows about numbers: their selectors, 0 to 16 */
bool s_no[ALL]; int s_bot[OPPONENTS]; bool s_holds;
struct Given { int asked, given; } s_given[16];

bool there(uint32_t p) { return p >= 0x10000u && p < 0x50000000u; }
void run(ppu_context* ctx, void (*f)(ppu_context*)) { f(ctx); while (g_trampoline_fn) { void (*t)(void*) = g_trampoline_fn; g_trampoline_fn = nullptr; t(ctx); } }
/* A function of the title called between its own: every register as it was, but not the reservation (stwcx. works only in the thread's own context). */
uint32_t call(ppu_context* ctx, void (*f)(ppu_context*), uint32_t a, uint32_t b = 0, uint32_t c = 0, uint32_t d = 0, const float* xy = nullptr)
{
    const ppu_context was = *ctx; ctx->gpr[1] -= 0x100; ctx->gpr[3] = a; ctx->gpr[4] = b; ctx->gpr[5] = c; ctx->gpr[6] = d; if (xy) { ctx->fpr[1] = xy[0]; ctx->fpr[2] = xy[1]; } run(ctx, f); const uint32_t r = (uint32_t)ctx->gpr[3];
    const auto ra = ctx->reserve_addr; const auto rv = ctx->reserve_value; const auto rk = ctx->reserve_valid; *ctx = was; ctx->reserve_addr = ra; ctx->reserve_value = rv; ctx->reserve_valid = rk; return r;
}
uint32_t words(const char* s) { static uint32_t next = WORDS; const uint32_t at = next; for (;; s++) { vm_write16(next, (uint8_t)*s); next += 2; if (!*s) return at; } }
uint32_t half(uint32_t a) { return vm_read16(a); }
uint32_t child(ppu_context* ctx, uint32_t of, uint32_t i) { return call(ctx, func_005C80A4, of, i); }
void flag(ppu_context* ctx, uint32_t widget, uint32_t f, bool on) { if (there(widget)) call(ctx, func_005BD5EC, widget, f, on); }
int choice(int i) { return (int8_t)vm_read8(s_select[i] + 0x30u); }
void choose(ppu_context* ctx, int i, int c) { if (choice(i) != c) call(ctx, func_005E0DF8, s_select[i], (uint32_t)c); s_seen[i] = c; }
bool by_bots(int number) { for (int n : BY_BOTS) if (n == number) return tm_extra_on(number); return tm_our_car_open((uint32_t)number); }
bool allowed(int number) { return number < FIRST || number >= FIRST + ALL || !s_no[number - FIRST]; }
int car_at(const std::vector<int>& v, int i) { return i >= 0 && i < (int)v.size() ? v[i] : 0; }
uint32_t name_of(ppu_context* ctx, int number) { return call(ctx, func_0034F060, LOCAL, (uint32_t)number + 100u); }
std::u16string text_of(uint32_t at) { std::u16string t; for (int k = 0; there(at) || at >= 0x5FFE0000u; k++) { const uint16_t c = vm_read16(at + 2 * k); if (!c || k > 40) break; t += (char16_t)c; } return t; }
uint32_t bot_words(int i) { static uint32_t w[OPPONENTS]; char b[8]; snprintf(b, sizeof b, "%d", i + 1); if (!w[i]) w[i] = words(b); return w[i]; }
uint32_t yes(bool on) { static const uint32_t no = words("NO"), y = words("YES"); return on ? y : no; }
uint32_t random_word() { static const uint32_t w = words("RANDOM"); return w; }
uint32_t label(int i) { static const uint32_t w[OURS] = { words("VEHICLE"), words("VEHICLE ALLOWED"), words("BOT"), words("BOT VEHICLE") }; return w[i]; }
uint32_t value(ppu_context* ctx, int i)
{
    if (i == VEHICLE) return name_of(ctx, car_at(s_cars, choice(VEHICLE)));
    if (i == ALLOWED) return yes(allowed(car_at(s_cars, choice(VEHICLE))));
    if (i == OPPONENT) return bot_words(choice(OPPONENT) < 0 || choice(OPPONENT) >= OPPONENTS ? 0 : choice(OPPONENT));
    const int n = car_at(s_drives, choice(DRIVES)); return n ? name_of(ctx, n) : random_word();
}
/* One row as the title makes its own (func_003E0044): the label, a selector with so many choices, the two arrows. */
uint32_t make_row(ppu_context* ctx, uint32_t page, uint32_t maker, int i, int choices)
{
    const uint32_t row = call(ctx, func_005D5388, maker, 4); if (!there(row)) return 0;
    const auto style = [&](void (*f)(ppu_context*)) { const uint32_t at = (uint32_t)ctx->gpr[1] - 0x80u; const ppu_context was = *ctx; ctx->gpr[1] -= 0x200; ctx->gpr[3] = at; run(ctx, f); *ctx = was; return vm_read32(at); };
    const uint32_t height = half(page + 0x1DEu); const auto text = [&](uint32_t width, uint32_t w) { return call(ctx, func_005E6F94, maker, width & 0xFFFFu, height, w); };
    vm_write8(row + 0x84u, vm_read8(page + 0x1D2u)); vm_write32(row + 0x20u, style(func_0010A1DC)); vm_write32(row + 0x2Cu, style(func_0010A1EC));
    call(ctx, func_005D59AC, row, text(half(page + 0x1D6u) - vm_read8(page + 0x1D2u), label(i))); flag(ctx, child(ctx, row, 0), 0x10, true);
    const uint32_t sel = call(ctx, func_005E02E0, maker, (uint32_t)choices); if (!there(sel)) return 0; s_select[i] = sel;
    for (int k = 0; k < choices; k++) call(ctx, func_005E08B4_lifted, sel, text(half(page + 0x1DAu), random_word()));
    call(ctx, func_005D59AC, row, sel + 4);
    call(ctx, func_005D59AC, row, text(half(page + 0x1D8u), call(ctx, func_0034F060, LOCAL, 3))); call(ctx, func_005D59AC, row, text(half(page + 0x1DCu), call(ctx, func_0034F060, LOCAL, 4)));
    return row;
}
/* What can be driven, by the player (all) or by opponents: not what is still locked for this player, and none of the extras that are off. */
void fill(ppu_context* ctx)
{
    s_cars.clear(); s_drives.assign(1, 0); s_holds = false;
    for (int n = FIRST; n < FIRST + ALL; n++) { if (by_bots(n)) s_drives.push_back(n); if (by_bots(n) || !(call(ctx, func_00182A1C, (uint32_t)n, 0) & 0xFF)) s_cars.push_back(n); }
    for (int& b : s_bot) if (b && !by_bots(b)) b = 0;
}
void add_rows(ppu_context* ctx, uint32_t page, uint32_t maker, uint32_t list)
{
    fill(ctx); const int counts[OURS] = { (int)s_cars.size(), 2, OPPONENTS, (int)s_drives.size() }; s_page = 0;
    for (int i = 0; i < OURS; i++) {
        const uint32_t row = make_row(ctx, page, maker, i, counts[i]); if (!row) return; call(ctx, func_005E08B4_lifted, list, row);
        call(ctx, func_005BD98C, row, OFF, 1); flag(ctx, row, OFF, false); call(ctx, func_005E0DF8, s_select[i], 0); s_seen[i] = -1; }
    for (int i = 0; i < OURS; i++) call(ctx, func_005D2ED0, page, (uint32_t)(TITLES + i), label(i), value(ctx, i));
    s_page = page; fprintf(stderr, "[match cars] the page has its rows: %zu vehicles, %zu for opponents\n", s_cars.size(), s_drives.size() - 1);
}
bool our_page(uint32_t page) { return s_page && page == s_page; }
int opponents() { const uint32_t s = vm_read32(s_page + BOTS); const int n = there(s) ? vm_read8(s + 0x30u) : 0; return n < 1 ? 1 : n > OPPONENTS ? OPPONENTS : n; }
/* Once a frame while the page is open: what the player has changed, and which choices there are. */
void follow(ppu_context* ctx)
{
    const uint32_t list = vm_read32(s_page + ROWS) + 4, kind = vm_read32(s_page + KIND); const bool roam = tm_roam_on() != 0, bots = !roam && there(kind) && !vm_read8(kind + 0x30u);
    for (int i = 0; i < OURS; i++) flag(ctx, child(ctx, list, (uint32_t)(TITLES + i)), OFF, i < OPPONENT ? roam : !bots);
    if (roam) return;
    const int car = car_at(s_cars, choice(VEHICLE)); if (!car) return;
    if (choice(VEHICLE) != s_seen[VEHICLE]) { s_seen[VEHICLE] = choice(VEHICLE); choose(ctx, ALLOWED, allowed(car)); }
    if (choice(ALLOWED) != s_seen[ALLOWED]) {
        s_no[car - FIRST] = !choice(ALLOWED); int left = 0; for (int n : s_drives) left += n && allowed(n);
        if (!left) { s_no[car - FIRST] = false; choose(ctx, ALLOWED, 1); } else { s_seen[ALLOWED] = choice(ALLOWED); s_seen[OPPONENT] = -1; }      /* one the opponents can drive stays */
        for (int& b : s_bot) if (b && !allowed(b)) b = 0; }
    const int count = opponents(); for (int i = 0; i < OPPONENTS; i++) flag(ctx, child(ctx, s_select[OPPONENT] + 4, (uint32_t)i), OFF, i >= count);
    for (int i = 1; i < (int)s_drives.size(); i++) flag(ctx, child(ctx, s_select[DRIVES] + 4, (uint32_t)i), OFF, !allowed(s_drives[i]));
    if (choice(OPPONENT) >= count) choose(ctx, OPPONENT, count - 1), s_seen[OPPONENT] = -1;
    int& his = s_bot[choice(OPPONENT) < 0 ? 0 : choice(OPPONENT)];
    if (choice(OPPONENT) != s_seen[OPPONENT]) { s_seen[OPPONENT] = choice(OPPONENT); int k = 0; for (int i = 1; i < (int)s_drives.size(); i++) if (s_drives[i] == his) k = i; choose(ctx, DRIVES, k); }
    else if (choice(DRIVES) != s_seen[DRIVES]) { s_seen[DRIVES] = choice(DRIVES); his = car_at(s_drives, choice(DRIVES)); }
}
/* A text of ours with a list of vehicles behind it, at most so many: the box beside the rows holds eight lines. */
struct Hint { std::u16string t; int n = 0; void say(const char* s) { for (; *s; s++) t += (char16_t)(uint8_t)*s; } void one(ppu_context* ctx, const char* first, const char* before, int car) { if (n++ >= 8) return; say(n == 1 ? first : ", "); say(before); t += text_of(name_of(ctx, car)); }
    void end(const char* none) { char b[24]; snprintf(b, sizeof b, " and %d more.", n - 8); say(!n ? none : n > 8 ? b : "."); if (t.size() > HINT_SIZE - 1) t.resize(HINT_SIZE - 1); for (size_t k = 0; k <= t.size(); k++) vm_write16(HINT_TEXT + 2 * (uint32_t)k, k < t.size() ? (uint16_t)t[k] : 0); } };
/* The text beside the rows while one of ours is chosen. */
void hint(ppu_context* ctx, uint32_t page, int row)
{
    Hint h;
    if (row < OPPONENT) { h.say("Choose a vehicle, then whether this match may have it. Counts for you and for the bots."); for (int c : s_cars) if (!allowed(c)) h.one(ctx, " Not allowed: ", "", c); h.end(" All are allowed."); }
    else { h.say("What each bot drives. Random takes any that is allowed."); for (int i = 0; i < opponents(); i++) if (s_bot[i]) { char b[8]; snprintf(b, sizeof b, "%d ", i + 1); h.one(ctx, " Chosen: ", b, s_bot[i]); } h.end(" All are random."); }
    const uint32_t box = vm_read32(page + 0x21Cu), line = there(box) ? vm_read32(box + 0x10u) : 0; if (there(line)) call(ctx, func_005EA710, line, HINT_TEXT);
    call(ctx, func_005CDA84, page, HINT, HINT_TEXT);
}
/* ---- the room ---- */
/* Everybody has these from the start: with one of them allowed nobody is left without a vehicle. */
bool for_everybody(int car) { for (int n : BY_BOTS) if (n == car) return car != 921; return false; }
uint32_t limit_row(int car) { for (const auto& l : LIMITED) if (l.car == car) return vm_read32(s_room.page + l.at); return 0; }
void room_rows(ppu_context* ctx, uint32_t page, uint32_t maker, uint32_t list)
{
    s_room.page = 0; s_room.cars.clear(); for (int n = FIRST; n < FIRST + ALL; n++) if (by_bots(n) || !(call(ctx, func_00182A1C, (uint32_t)n, 0) & 0xFF)) s_room.cars.push_back(n);
    const uint32_t height = half(page + 0xA96u); const auto text = [&](uint32_t width, uint32_t w) { return call(ctx, func_005E6F94, maker, width & 0xFFFFu, height, w); };
    for (int i = 0; i < 2; i++) {      /* as func_0041D034 makes the last of the title's */
        const uint32_t row = call(ctx, func_005D5388, maker, 4); if (!there(row)) return; vm_write8(row + 0x84u, vm_read8(page + 0xAB0u));
        call(ctx, func_005D59AC, row, text(half(page + 0xA94u) - 10u, label(i))); flag(ctx, child(ctx, row, 0), 0x10, true);
        const int choices = i ? 2 : (int)s_room.cars.size(); const uint32_t sel = call(ctx, func_005E02E0, maker, (uint32_t)choices); if (!there(sel)) return; s_room.select[i] = sel;
        for (int k = 0; k < choices; k++) call(ctx, func_005E08B4_lifted, sel, text(half(page + 0xA94u) + 0x28u, random_word()));
        call(ctx, func_005D59AC, row, sel + 4); call(ctx, func_005D59AC, row, text(half(page + 0xA98u), call(ctx, func_0034F060, TABLE, 3))); call(ctx, func_005D59AC, row, text(half(page + 0xA9Au), call(ctx, func_0034F060, TABLE, 4)));
        call(ctx, func_005E08B4_lifted, list, row); call(ctx, func_005BD98C, row, OFF, 1); flag(ctx, row, OFF, false); vm_write16(row + 8, 0xDC); vm_write16(row + 0xA, 0x20); call(ctx, func_005E0DF8, sel, 0); s_room.seen[i] = -1;
        const ppu_context was = *ctx; ctx->gpr[1] -= 0x100; ctx->gpr[3] = page; ctx->gpr[4] = ROOM_TITLES + (uint32_t)i; ctx->gpr[5] = label(i); ctx->gpr[6] = random_word(); ctx->gpr[7] = PANE; run(ctx, func_005D3234); *ctx = was; }
    s_room.page = page; memset(s_room.no, 0, sizeof s_room.no); fprintf(stderr, "[match cars] the room has its rows: %zu vehicles\n", s_room.cars.size());
}
/* Once a frame while the settings of the room are open. */
void room_follow(ppu_context* ctx)
{
    const auto choice = [](int i) { return (int)(int8_t)vm_read8(s_room.select[i] + 0x30u); };
    for (const auto& l : LIMITED) if (const uint32_t s = vm_read32(s_room.page + l.at); there(s)) s_room.no[l.car - FIRST] = !vm_read8(s + 0x30u);      /* the title's own row may have said so */
    const int car = car_at(s_room.cars, choice(0)); if (!car) return; bool words = false; bool& no = s_room.no[car - FIRST];
    if (choice(0) == s_room.seen[0] && s_room.seen[1] >= 0 && choice(1) != s_room.seen[1]) {
        const bool off = !choice(1); int left = 0; for (int n : s_room.cars) left += for_everybody(n) && n != car && !s_room.no[n - FIRST];
        if (!off || left || !for_everybody(car)) { no = off; if (const uint32_t s = limit_row(car); there(s)) call(ctx, func_005E0DF8, s, off ? 0 : ANY); } }
    if (choice(1) != !no) call(ctx, func_005E0DF8, s_room.select[1], !no);
    words = choice(0) != s_room.seen[0] || choice(1) != s_room.seen[1] || --s_room.wait < 0; s_room.seen[0] = choice(0); s_room.seen[1] = choice(1); if (!words) return; s_room.wait = 30;
    for (int i = 0; i < 2; i++) { const uint32_t v = i ? yes(!no) : name_of(ctx, car); const ppu_context was = *ctx; ctx->gpr[1] -= 0x100; ctx->gpr[3] = s_room.page; ctx->gpr[4] = ROOM_TITLES + (uint32_t)i; ctx->gpr[5] = label(i); ctx->gpr[6] = v; ctx->gpr[7] = PANE; run(ctx, func_005D34D0); *ctx = was; }
}
/* The text beside the settings. The title has none for our rows and would empty it in every frame; it only learns that the row is another one. */
bool room_hint(ppu_context* ctx)
{
    const uint32_t list = vm_read32(s_room.page + ROOM_ROWS); static uint32_t shown = ~0u; const int row = there(list) ? (int8_t)vm_read8(list + 0x30u) - (int)ROOM_TITLES : -1; if (row < 0 || row > 1) { shown = ~0u; return false; }
    vm_write8(0x00F42807u, (uint8_t)(ROOM_TITLES + row));
    uint32_t now = (uint32_t)row; for (int i = 0; i < ALL; i++) now ^= (uint32_t)s_room.no[i] << (i + 1); if (now == shown) return true; shown = now;
    Hint h; h.say("Choose a vehicle, then whether players in this room may have it. Who has one that is switched off gets another."); for (int c : s_room.cars) if (s_room.no[c - FIRST]) h.one(ctx, " Not allowed: ", "", c); h.end(" All are allowed.");
    const uint32_t box = vm_read32(s_room.page + 0x22Cu), line = there(box) ? vm_read32(box + 0x10u) : 0; if (there(line)) call(ctx, func_005EA710, line, HINT_TEXT);
    const ppu_context was = *ctx; ctx->gpr[1] -= 0x100; ctx->gpr[3] = s_room.page; ctx->gpr[4] = PANE; ctx->gpr[5] = PANE_HINT; ctx->gpr[6] = HINT_TEXT; ctx->gpr[7] = 0; run(ctx, func_005CDD5C); *ctx = was; return true;
}

int car_for(int player, int kind)
{
    if (!s_holds || player < 1 || player > 15 || kind < FIRST || kind >= FIRST + ALL) return kind;
    Given& g = s_given[player]; if (g.given && (g.asked == kind || g.given == kind)) return g.given;
    int give = player <= OPPONENTS ? s_bot[player - 1] : 0;
    bool taken = false; for (int i = 1; i <= OPPONENTS; i++) taken |= i != player && (s_bot[i - 1] == kind || s_given[i].given == kind);      /* another one has it: random takes one that nobody has, while there is one */
    if (!give && allowed(kind) && by_bots(kind) /* not one that is switched off in the launcher */ && !taken) give = kind;
    if (!give) {      /* another one, of those that the fewest have */
        std::vector<int> best; int least = 99; for (int n : s_drives) if (n && allowed(n)) { int have = 0; for (int i = 1; i < 16; i++) have += i != player && (s_given[i].given ? s_given[i].given == n : i <= OPPONENTS && s_bot[i - 1] == n); if (have < least) { least = have; best.clear(); } if (have == least) best.push_back(n); }
        give = best.empty() ? kind : best[(size_t)rand() % best.size()]; }
    g = { kind, give }; if (give != kind) fprintf(stderr, "[match cars] opponent %d drives %d instead of %d\n", player, give, kind);
    return give;
}
}

bool tm_match_car_allowed(uint32_t number) { return !s_holds || allowed((int)number); }
/* replay_world.cpp: the title writes down who drives what (player, the call as it is: r4 kind, r5 and r6 colours), or loads a vehicle (r4 kind). */
void tm_match_car_written(ppu_context* ctx, uint32_t player)
{
    const int kind = (int)ctx->gpr[4], give = car_for((int)player, kind); if (give == kind) return;
    const uint32_t at = (uint32_t)ctx->gpr[1] - 0x90u; const ppu_context was = *ctx; ctx->gpr[1] -= 0x200; ctx->gpr[3] = (uint32_t)give; ctx->gpr[4] = at; ctx->gpr[5] = 0; run(ctx, func_000870D8); *ctx = was;      /* the colours the title has for it */
    ctx->gpr[4] = (uint32_t)give; ctx->gpr[5] = vm_read64(at); ctx->gpr[6] = vm_read64(at + 8);
}
void tm_match_car_loaded(ppu_context* ctx, uint32_t player) { ctx->gpr[4] = (uint32_t)car_for((int)player, (int)ctx->gpr[4]); }
/* free_roam.cpp has the hooks of the page's ACCEPT, DEFAULT and hint. */
void tm_match_cars_accept(uint32_t page) { if (!our_page(page)) return; s_holds = true; memset(s_given, 0, sizeof s_given); fprintf(stderr, "[match cars] not allowed:"); for (int i = 0; i < ALL; i++) if (s_no[i]) fprintf(stderr, " %d", FIRST + i); fprintf(stderr, "; opponents:"); for (int b : s_bot) fprintf(stderr, " %d", b); fprintf(stderr, "\n"); }
void tm_match_cars_default(ppu_context* ctx, uint32_t page) { if (!our_page(page)) return; memset(s_no, 0, sizeof s_no); memset(s_bot, 0, sizeof s_bot); for (int i = 0; i < OURS; i++) { choose(ctx, i, 0); s_seen[i] = -1; } }
bool tm_match_cars_hint(ppu_context* ctx, uint32_t page)
{
    if (!our_page(page) || tm_roam_on()) return false; const uint32_t list = vm_read32(page + ROWS); const int row = there(list) ? (int8_t)vm_read8(list + 0x30u) - TITLES : -1; if (row < 0 || row >= OURS) return false; hint(ctx, page, row); return true;
}
/* menu_mouse.cpp, after each update of the menus: the page in front, its name. */
void tm_match_cars_frame(uint32_t menu, const char* page)
{
    static std::string before; const bool again = before != page; if (!menu) return; before = page;
    if (!strcmp(page, "GameSetup_1P")) { if (!again) return; /* ACCEPT was pressed, the next page is on its way */ if (s_holds) fprintf(stderr, "[match cars] the settings again\n"); s_holds = false; return; }
    if (s_holds && (!strcmp(page, "MainMenu") || !strcmp(page, "_1pModes") || !strncmp(page, "Story", 5) || !strncmp(page, "GameSetup_", 10))) { s_holds = false; fprintf(stderr, "[match cars] over (%s)\n", page); }
}
/* main_menu.cpp, a list for so many rows is made. */
void tm_match_cars_list(ppu_context* ctx) { if ((uint32_t)ctx->lr == 0x00427A24u) { s_room.page = 0; ctx->gpr[4] = ROOM_TITLES + 2; } if ((uint32_t)ctx->lr == 0x003E198Cu) { s_page = 0; if (g_tm_setup_lines) ctx->gpr[4] = TITLES + OURS; } }
/* A row goes into a list or selector (list, widget). Behind the page's eighth: r29 = the page, r30 = what makes widgets; behind the last of the room's settings r30 and r31. */
void func_005E08B4(ppu_context* ctx)
{
    const bool last = (uint32_t)ctx->lr == 0x003E1AA4u && g_tm_setup_lines; const uint32_t list = (uint32_t)ctx->gpr[3], page = (uint32_t)ctx->gpr[29], maker = (uint32_t)ctx->gpr[30];
    const bool room = (uint32_t)ctx->lr == 0x00427F60u; const uint32_t rooms_maker = (uint32_t)ctx->gpr[31];
    run(ctx, func_005E08B4_lifted); if (last) add_rows(ctx, page, maker, list); else if (room) room_rows(ctx, maker /* r30 */, rooms_maker, list);
}
/* The page puts its lines below each other (page), once a frame: the title for its eight of 37 dots, here for as many as there are, in the same space. */
void func_003E2318(ppu_context* ctx)
{
    const uint32_t page = (uint32_t)ctx->gpr[3]; if (!our_page(page) || !vm_read32(page + 0x58u)) { func_003E2318_lifted(ctx); return; }
    follow(ctx); for (int i = 0; i < OURS; i++) call(ctx, func_005D3438, page, (uint32_t)(TITLES + i), label(i), value(ctx, i));
    const uint32_t list = vm_read32(page + ROWS) + 4; bool on[TITLES + OURS]; int count = 0; for (int i = 0; i < TITLES + OURS; i++) count += on[i] = !(call(ctx, func_005BD620, child(ctx, list, (uint32_t)i), OFF) & 0xFF);
    call(ctx, func_005D2014, page, UP, 0); call(ctx, func_005D2014, page, DOWN, 0);
    const float step = count > 10 ? 33.f : 37.f; float xy[2] = { 180.f, 175.f };
    for (int i = 0; i < TITLES + OURS; i++) {
        if (on[i]) { char b[8]; snprintf(b, sizeof b, "line%d", i); for (uint32_t k = 0; k < sizeof b; k++) vm_write8(NAME + k, (uint8_t)b[k]); call(ctx, func_005D3FFC, page, NAME, 0, 0, xy); call(ctx, func_005D2014, page, NAME, 1); xy[1] += step; }
        call(ctx, func_005D357C, page, (uint32_t)i, on[i]); }
}
/* The room page puts the lines of an open pane below each other (page); post_lift.py makes it ask how many the settings have. */
void func_004420B0(ppu_context* ctx) { const uint32_t page = (uint32_t)ctx->gpr[3]; if (s_room.page && page == s_room.page && vm_read32(page + 0x58u) && vm_read32(page + ROOM_PANE) == 2) room_follow(ctx); func_004420B0_lifted(ctx); }
uint32_t tm_room_lines() { return ROOM_TITLES + (s_room.page ? 2 : 0); }
void func_0043B8C4(ppu_context* ctx) { if (!s_room.page || (uint32_t)ctx->gpr[3] != s_room.page || !room_hint(ctx)) func_0043B8C4_lifted(ctx); }
/* The room takes a vehicle away from a player who has it: the title gives the next one of the list and says so. The owner wants the title's default instead (Death Warrant, what a new save starts with), as long as that is allowed.
 * was, now: rows of the list before and after; -> the default's row or -1. */
static int room_default(ppu_context* ctx, int was, int now)
{
    constexpr int DEFAULT = 910 - FIRST; if (was < 0 || was >= ALL || now == was || now == DEFAULT || vm_read8(LIMITS + (uint32_t)was) || vm_read8(LIMITS + DEFAULT) != ANY) return -1;
    if (call(ctx, func_00182A1C, FIRST + DEFAULT, 0) & 0xFF) return -1; fprintf(stderr, "[match cars] the room took %d away, %d instead\n", FIRST + was, FIRST + DEFAULT); return DEFAULT;
}
/* our_cars.cpp, behind func_00437A14 of the room's page: was = the row it was asked for. */
void tm_room_car_gone(ppu_context* ctx, uint32_t page, int was)
{
    const uint32_t list = vm_read32(page + 0x810u); if (!there(list)) return; const int row = room_default(ctx, was, (int8_t)vm_read8(list + 0x30u)); if (row < 0) return;
    call(ctx, func_005E0DF8, list, (uint32_t)row); vm_write32(page + 0x1EE8u, (uint32_t)row); const ppu_context keep = *ctx; ctx->gpr[1] -= 0x200; ctx->gpr[3] = page; ctx->gpr[4] = (uint32_t)row; ctx->gpr[5] = (uint64_t)-1; run(ctx, func_004375F8); *ctx = keep;
}
/* Two players at one PC in a room, each half a page (page, opened just now, row). */
void func_004ADED4(ppu_context* ctx)
{
    const uint32_t page = (uint32_t)ctx->gpr[3], list = vm_read32(page + 0x100u); const int was = (int32_t)ctx->gpr[5]; func_004ADED4_lifted(ctx);
    if (!there(list) || (int8_t)vm_read8(list + 0x30u) == was || was < 0 || was >= ALL) return; const int row = room_default(ctx, was, (int8_t)vm_read8(list + 0x30u));
    if (row >= 0) { call(ctx, func_005E0DF8, list, (uint32_t)row); call(ctx, func_004ADBA8, page, (uint32_t)row); }
}
/* Such a half, once a frame. Who has pressed READY keeps vehicle and READY in the title, whatever the room does: READY is taken back as if pressed again, then the title sees to the vehicle. */
void func_004AF9B8(ppu_context* ctx)
{
    const uint32_t page = (uint32_t)ctx->gpr[3], list = vm_read32(page + 0x100u); const int row = there(list) ? (int8_t)vm_read8(list + 0x30u) : -1;
    if (row >= 0 && row < ALL && vm_read8(page + 0x1A0u) == 1 && !vm_read8(LIMITS + (uint32_t)row)) { fprintf(stderr, "[match cars] READY taken back\n"); call(ctx, func_004AFEC0, page, (uint32_t)row); }
    func_004AF9B8_lifted(ctx);
}
/* The settings are read from the room's rules (page), and written into them. */
void func_0042DEA4(ppu_context* ctx)
{
    const uint32_t page = (uint32_t)ctx->gpr[3]; run(ctx, func_0042DEA4_lifted); if (!s_room.page || page != s_room.page) return;
    for (int i = 0; i < ALL; i++) s_room.no[i] = !vm_read8(LIMITS + (uint32_t)i); s_room.seen[1] = -1;
}
void func_0043F454(ppu_context* ctx)      /* the last part of it, with and without ADVANCED; then the rules go to the room */
{
    const uint32_t page = (uint32_t)ctx->gpr[3]; run(ctx, func_0043F454_lifted); if (!s_room.page || page != s_room.page) return;
    int left = 0; for (int n : s_room.cars) left += for_everybody(n) && !s_room.no[n - FIRST] && (vm_read8(LIMITS + (uint32_t)(n - FIRST)) || !limit_row(n)); if (!left) s_room.no[910 - FIRST] = false;      /* the numbers under ADVANCED can take the last ones too */
    fprintf(stderr, "[match cars] the room, not allowed:");
    for (int n : s_room.cars) { const uint32_t at = LIMITS + (uint32_t)(n - FIRST); if (s_room.no[n - FIRST]) { vm_write8(at, 0); fprintf(stderr, " %d", n); } else if (!vm_read8(at)) vm_write8(at, ANY); } fprintf(stderr, "\n");
}
#endif
