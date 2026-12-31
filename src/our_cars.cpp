/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Vehicles of our own. How they are made and what the title does with them: .claude/skills/add-vehicle/SKILL.md.
 *
 * Each has a number the title keeps free, for the menus and the players' records, and a base: a vehicle of the title whose number it takes in the match, and with it special weapons, handling, driver and sounds.
 * Only its folder name is ours, written into the vehicle right after the title made it (+70), before the pager and the sound read it.
 * The files, made on the player's PC from his game and our model (tools/dev/car_model.py), lie in vehicles\<name>\files beside the exe; without them the vehicle is not offered. Part of the extra content: off with TM_DLC=0.
 *
 * Numbers of its own (speed, weight, turning, ramming, health): the title keeps them in tables by the vehicle's row, +6C. Only the functions that read the driving and the suspension table ask tm_our_car_row (tools/post_lift.py puts that in) and
 * are sent to the row of our number, filled when ours is loaded; everything else goes on with the base's row. The dial in vehicle select is a drawing in the menu movie, as the name.
 *
 * Vehicle select: the page asks for everything (body, driver, camera, numbers, weapons, paint) by the number in its list, and knows none of it for ours. So it sees the base's number while it works out a frame, and the base's body there
 * (ui.ngp, always loaded, all vehicles in one file) is pointed at our points and paint as long as ours is chosen: menu.bin, made by car_model.py too, says where they go and which words change. The name is a drawing in the menu movie (key_prompts.cpp). */
#if defined(TM_TITLE_BCES01400)
#include "ppu_recomp.h"
#include "match_cars.h"
#include "our_cars.h"
#include "our_sounds.h"
#include "our_weapons.h"
#include <filesystem>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <unordered_map>
#include <vector>
extern "C" int32_t cellGcmMapEaIoAddress(uint32_t ea, uint32_t io, uint32_t size);      /* ps3recomp */
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
extern "C" int tm_dlc_get(void);
extern "C" int tm_story_match(void);        /* menu_mouse.cpp */
extern "C" const char* (*g_ppu_fs_override_hook)(const char* guest_path);     /* ppu_fs.cpp */
extern "C" uint8_t* vm_base;
void func_0048D664_lifted(ppu_context* ctx); void func_004465B4_lifted(ppu_context* ctx); void func_00437A14_lifted(ppu_context* ctx); void func_003CD1A8_lifted(ppu_context* ctx); void func_003CD008_lifted(ppu_context* ctx); void func_005CCF34_lifted(ppu_context* ctx); void func_005D0E3C_lifted(ppu_context* ctx); void func_005D0B68_lifted(ppu_context* ctx); void func_005D0CCC_lifted(ppu_context* ctx); void func_005D0FBC_lifted(ppu_context* ctx); void func_001D18DC_lifted(ppu_context* ctx); void func_001D1D38_lifted(ppu_context* ctx); void func_001CB900_lifted(ppu_context* ctx); void func_00490438_lifted(ppu_context* ctx); void func_003CD76C_lifted(ppu_context* ctx); extern "C" { void ps3_indirect_call(ppu_context* ctx); extern PPU_THREAD_LOCAL void (*g_trampoline_fn)(void*); }
namespace fs = std::filesystem;
namespace {
/* In the title's order. Compare with its own by TM_TUNE_LIST; the dial in vehicle select (key_prompts.cpp) has to say the same. */
struct Drive { float mass, max_mph, turbo_speed, acceleration, turbo_acceleration, braking, hand_brake, turn_rate, hop, turn_friction, rolling, centre, suspension, ram_cars, ram_things; };
struct Ours { uint32_t number, base /* what the match takes it for: special weapon, its count and controls, opponents' thinking */, body /* whose files ours are made from (car.json: base): collision, wheels, guns; its place and camera in the menus */; const char* folder; const char* name; const char* weapons; int arm; float health; Drive drive; float driver[3] /* in vehicle select, from where he sits in the base: ahead, to the left, up */; float held[3], hung[3] /* on the magnets of Road Boat and Talon, below */; bool there; float wheels[2][4] /* front, rear: how far from the middle, ahead, up, radius; 0: those of the body's vehicle */; const float (*views)[6] /* the menus' nine cameras (place, three angles), for one much larger than the body's vehicle; none: that vehicle's */; };
/* Vehicle select turns between the first three; 6 and 7 look at the driver. The body stands at -17, 23, -2.15 and looks along x. */
const float TRUCK_VIEWS[9][6] = { { 12.2f, 70, 8, -142.7f, 8.9f, .1f }, { -13, 84, 28, -166.3f, 25.2f, .1f }, { -60, 52, 13, -225.5f, 18.3f, 0 }, { 31, 84, 10, -139.6f, 3.5f, .1f }, { -17.5f, 63, 5.5f, -179.9f, 10, 0 }, { -20, 70, 7, -179.3f, 6, 0 },
                                  { -5.3f, 31, 6.4f, -160, 4, 0 }, { -1, 34, 6.5f, -145, 4, 0 }, { 30, 2.2f, 7.5f, -56.7f, 4.2f, 0 } };
Ours s_cars[] = {      /* folder: at most 8 letters, the title keeps no more */
    { 916, 918, 918, "trapper", "TRAPPER", "Red Monkey\nPiloted Red Monkey", TM_ARM_MONKEY, 260, { 5800, 120, 1.4f, .0055f, 2.4f, .0375f, .002f, .0115f, 70, .039f, .001f, -.4f, 140, 1.8f, .025f }, { -.9f, .3f, 1.f }, { 1.5f, 16.8f, 3.f }, { 0, 3.f, -3.8f }, false },      /* a loaded truck: heavier and stronger than Vermin (180, 4500, 115), turns wider, rams harder; as fast as Roadkill (owner, 2026-12-29: 108 was too slow) */
    { 920, 918, 915, "spectre", "SPECTRE", "Ghost Missile\nPiloted Ghost Missile", TM_ARM_GHOST, 130, { 2700, 145, 1.33f, .008f, 2.6f, .0375f, .002f, .028f, 70, .039f, .001f, -.4f, 140, 1.f, .025f }, { 0, -.3f, .12f }, { 1.5f, 14.3f, 2.35f }, { 0, 1.f, -1.2f }, false },      /* light and quick, best at the wheel, weak armour, as in the old games (Twisted Metal 2: 110 of 85 to 150 points, 129 mph and 171 with turbo; 3: handling 10, speed 8, armour 2 of 10) */
    { 906, 918, 915, "crazy8", "CRAZY 8", "Electric Arc\nOvercharged Arc", TM_ARM_ARC, 200, { 3800, 125, 1.4f, .0062f, 2.5f, .0375f, .002f, .019f, 70, .039f, .001f, -.4f, 140, 1.35f, .025f }, { 0, -.5f, -.1f }, { 1.5f, 14.5f, 2.4f }, { 0, 1.f, -1.4f }, false },      /* the middle in everything, as in Twisted Metal Black: between Meat Wagon (210, 4000, 115) and Roadkill (160, 3000, 120) */
    { 922, 918, 915, "brimston", "BRIMSTONE", "Dynamite Man\nPiloted Dynamite Man", TM_ARM_MAN, 170, { 3300, 134, 1.38f, .0072f, 2.55f, .0375f, .002f, .0225f, 70, .039f, .001f, -.4f, 140, 1.15f, .025f }, { 0, -.3f, -.1f }, { 1.5f, 14.4f, 2.4f }, { 0, 1.f, -1.3f }, false },      /* quicker than Crazy 8, a little less armour: close to Roadkill (160, 3000, 120) */
    { 923, 918, 915, "manslaug", "MANSLAUGHTER", "Rock Slide\nRear Rock Slide", TM_ARM_ROCKS, 320, { 8000, 112, 1.35f, .0052f, 2.3f, .0375f, .002f, .0105f, 70, .039f, .001f, -.4f, 140, 2.4f, .025f }, { 9.2f, .05f, 6.4f }, { 1.5f, 22.5f, 3.f }, { 0, 1.f, -8.6f }, false, { { 4.12f, 7.f, .32f, 2.77f }, { 4.05f, -7.54f, .32f, 2.77f } }, TRUCK_VIEWS },      /* a quarry's truck: the most armour after Juggernaut (400, 30000, 105), heavy, slow to turn, rams hard */
};
std::unordered_map<std::string, std::string> s_files;      /* path under USRDIR -> our file */
const char* (*s_next)(const char*);
const char* serve(const char* guest)
{
    if (const char* u = strstr(guest, "/USRDIR/")) if (const auto it = s_files.find(u + 8); it != s_files.end()) return it->second.c_str();
    return s_next ? s_next(guest) : nullptr;
}
const Ours* ours(uint32_t number) { for (const Ours& c : s_cars) if (c.number == number) return &c; return nullptr; }
bool place(uint32_t a) { return a >= 0x10000u && a < 0xE0000000u; }
constexpr uint32_t NUMBER = 0x68, ROW = 0x6C, FOLDER = 0x70;
/* The title wipes the first letter once the files are in. */
bool is_called(uint32_t car, const char* name) { for (uint32_t k = 0; k < 9; k++) { const uint8_t c = vm_read8(car + FOLDER + k); if (c != (uint8_t)name[k] && (k || c)) return false; if (!name[k]) return true; } return true; }
}
static bool here(uint32_t number) { const Ours* c = ours(number); return c && c->there && tm_dlc_get() && !tm_story_match(); }      /* the story may use the title's own vehicle of this number */
bool tm_our_car_open(uint32_t number) { return here(number) && tm_extra_on(number); }
bool tm_our_car_here(uint32_t number) { return here(number); }
const char* tm_our_car_name(uint32_t number) { const Ours* c = ours(number); return c ? c->name : nullptr; }
static const Ours* s_making;      /* while the title makes ours it still has the base's name */
uint32_t tm_our_car_base(uint32_t number) { const Ours* c = ours(number); return c ? c->base : number; }

/* ---- numbers ---- */
static const Ours* ours_at(uint32_t car)
{
    if (!place(car)) return nullptr; const uint32_t kind = vm_read32(car + NUMBER);
    if (s_making && s_making->base == kind) return s_making;
    for (const Ours& c : s_cars) if (c.base == kind && c.there && is_called(car, c.folder)) return &c;
    return nullptr;
}
uint32_t tm_our_car_row(uint32_t car) { const Ours* c = ours_at(car); return c ? c->number - 900u : vm_read32(car + ROW); }
int tm_our_car_arm(uint32_t car) { const Ours* c = ours_at(car); return c && tm_dlc_get() ? c->arm : TM_ARM_NONE; }
uint32_t tm_our_car_number(uint32_t car) { const Ours* c = ours_at(car); return c ? c->number : vm_read32(car + NUMBER); }
/* The rows of our number, or what the title had there. */
static void numbers(uint32_t number, const Ours* c)
{
    constexpr uint32_t DRIVE = 0xF2ADF4u, DRIVE_ROW = 0x40, WHEELS = 0xF2B400u, WHEELS_ROW = 0x90; static_assert(sizeof(Drive) <= DRIVE_ROW, "one row"); static uint8_t had[25][DRIVE_ROW + WHEELS_ROW]; static bool kept[25];
    const uint32_t row = number - 900u; if (row >= 25) return;
    uint8_t* const drive = vm_base + DRIVE + row * DRIVE_ROW, * const wheels = vm_base + WHEELS + row * WHEELS_ROW;
    if (!kept[row]) { if (!c) return; memcpy(had[row], drive, DRIVE_ROW); memcpy(had[row] + DRIVE_ROW, wheels, WHEELS_ROW); kept[row] = true; }
    if (!c) { memcpy(drive, had[row], DRIVE_ROW); memcpy(wheels, had[row] + DRIVE_ROW, WHEELS_ROW); return; }
    memcpy(wheels, vm_base + WHEELS + (c->body - 900u) * WHEELS_ROW, WHEELS_ROW);      /* wheels and springs: of the vehicle whose collision body it has */
    float w[2][4]; memcpy(w, c->wheels, sizeof w);
    if (w[0][3] > 0) for (uint32_t k = 0; k < 16; k++) { const float f = w[k / 4 & 1][k & 3] * (k < 8 && !(k & 3) ? -1.f : 1.f); uint32_t v; memcpy(&v, &f, 4); vm_write32(WHEELS + row * WHEELS_ROW + 4 * k, v); }      /* front left, rear left, front right, rear right */
    memcpy(drive, vm_base + DRIVE + (c->body - 900u) * DRIVE_ROW, DRIVE_ROW);      /* its last word has no name */
    uint32_t v[sizeof(Drive) / 4]; memcpy(v, &c->drive, sizeof v); for (uint32_t k = 0; k < sizeof v / 4; k++) vm_write32(DRIVE + row * DRIVE_ROW + 4 * k, v[k]);
}
/* TRAPPER -> Trapper, as the title writes names in its lists */
static char letter(const char* name, size_t k) { const char l = name[k]; return k && name[k - 1] != ' ' && l >= 'A' && l <= 'Z' ? (char)(l + 32) : l; }
/* The title's texts have the names too: number + 100 in the table "notrans" (a table is asked for by its name). The results page and the messages about who destroyed whom ask for them, by the number in the vehicle, which is the base's; tools/post_lift.py makes them ask tm_our_car_number. */
static const Ours* on_page();      /* ours, while a page works out a frame with the base's row in its place */
uint32_t tm_our_car_text(uint32_t table, uint32_t id)
{
    constexpr uint32_t ROOM = 0x5FFFE000u /* above the key names' (key_prompts.cpp); the title does not use it */, EACH = 64, WEAPONS = 0x400u;
    const auto say = [](uint32_t at, const char* t) { for (uint32_t k = 0; k < EACH; k++) { vm_write16(at + 2 * k, (uint16_t)(k < EACH - 1 ? t[k] : 0)); if (!t[k]) break; } return at; };
    if (id >= 8000u && id < 10000u && place(table) && !memcmp(vm_base + table, "trans", 6)) {
        if (const Ours* const c = on_page(); c && id == 9003u + c->body) return say(ROOM + WEAPONS + (uint32_t)(c - s_cars) * 2 * EACH, c->weapons);      /* vehicle select: the two special weapons under the dial */
    }
    if (id == 19091u && place(table) && !memcmp(vm_base + table, "trans", 6) && here(920)) return say(ROOM + 0x300u, "Targeted by Ghost Missile!");      /* the title's warning for the kind of shot the ghost borrows ("Laughing Ghost") */
    if ((id == 19049u || (id >= 19117u && id <= 19119u)) && place(table) && !memcmp(vm_base + table, "trans", 6)) if (const int arm = tm_our_arm_here(); arm != TM_ARM_NONE) {      /* "RC Rodent Close! %d damage" and the like: what the steered one did */
        char t[EACH]; snprintf(t, sizeof t, "%s%s! %%d damage", arm == TM_ARM_ARC ? "Electric Arc" : arm == TM_ARM_GHOST ? "Ghost Missile" : arm == TM_ARM_MAN ? "Dynamite Man" : arm == TM_ARM_ROCKS ? "Rock Slide" : "Red Monkey", id == 19049u ? " Direct Hit" : id == 19117u ? " Close" : id == 19118u ? " Far" : ""); return say(ROOM + 0x100u + EACH * 2 * (id == 19049u ? 0 : id - 19116u), t); }
    if (id < 1000u || id > 1024u || !place(table) || memcmp(vm_base + table, "notrans", 8) || !here(id - 100u)) return 0;
    const Ours* const c = ours(id - 100u); const uint32_t at = ROOM + (uint32_t)(c - s_cars) * EACH;
    for (uint32_t k = 0; k < EACH / 2; k++) { vm_write16(at + 2 * k, (uint16_t)(k < EACH / 2 - 1 ? letter(c->name, k) : 0)); if (!c->name[k]) break; }
    return at;
}
/* The title's list of names, 16 letters a row: opponents are called by it over the vehicle. */
static void names()
{
    constexpr uint32_t NAMES = 0xF28064u, LETTERS = 16; static uint8_t had[sizeof s_cars / sizeof s_cars[0]][LETTERS]; static bool set[sizeof s_cars / sizeof s_cars[0]];
    for (const Ours& c : s_cars) {
        const size_t i = &c - s_cars; const bool on = here(c.number); if (on == set[i]) continue;
        uint8_t* const at = vm_base + NAMES + (c.number - 900u) * LETTERS; if (!set[i]) memcpy(had[i], at, LETTERS); set[i] = on;
        if (!on) { memcpy(at, had[i], LETTERS); continue; }
        for (uint32_t k = 0, end = 0; k < LETTERS; k++) { end |= !c.name[k] || k == LETTERS - 1; at[k] = (uint8_t)(end ? 0 : letter(c.name, k)); } }
}
/* A vehicle gets its health, new or after a wreck. By the number, and as three words: now, full and at the start. Where a kind of match gives everybody the same, that stays. */
void func_001CB900(ppu_context* ctx)
{
    const uint32_t car = (uint32_t)ctx->gpr[3]; func_001CB900_lifted(ctx); const Ours* const c = ours_at(car); if (!c) return;
    const uint32_t row = c->base - 900u, table = vm_read32(0x015416C8u) ? 0xF36A00u : 0xF36990u; if (row != 18) return;      /* the base's place in the list of healths, which does not go by rows: Vermin's */
    const float full = (float)(int32_t)vm_read32(table); uint32_t was, is; memcpy(&was, &full, 4); memcpy(&is, &c->health, 4);
    for (const uint32_t at : { 0x10u, 0x14u, 0x28u }) if (vm_read32(car + at) == was) vm_write32(car + at, is);
}

/* Road Boat holds a vehicle before its magnet, the roof towards it (func_00197960), Talon carries one under its own (func_00120B10). How far off it hangs stands in the title's code for each number, three words: for Road Boat across, away from it (the height of the roof + 12), up; for Talon across,
 * ahead (so that the roof's middle is under the magnet), down (the height of the roof - 1). Ours got Vermin's, a high van, and hung in the air a good metre before the magnet (owner, 2026-12-30). */
static void hangs(ppu_context* ctx, void (*lifted)(ppu_context*), const float (Ours::*where)[3])
{
    const Ours* const c = ours_at((uint32_t)ctx->gpr[3]); const uint32_t to[3] = { (uint32_t)ctx->gpr[4], (uint32_t)ctx->gpr[5], (uint32_t)ctx->gpr[6] }; lifted(ctx); if (!c) return;
    for (int k = 0; k < 3; k++) if (place(to[k])) { uint32_t v; memcpy(&v, &(c->*where)[k], 4); vm_write32(to[k], v); }
}
void func_001D18DC(ppu_context* ctx) { hangs(ctx, func_001D18DC_lifted, &Ours::held); }
void func_001D1D38(ppu_context* ctx) { hangs(ctx, func_001D1D38_lifted, &Ours::hung); }

/* ---- vehicle select ---- */
namespace {
struct Word { uint32_t at, was, is, kind; };
struct Block { uint32_t vram, at; std::vector<uint8_t> data; };
struct Menu { const Ours* car = nullptr; uint32_t base = 0, scene = 0, picture = 0, far_ = 0; std::vector<Block> blocks; std::vector<Word> words; TmShownPoses man; } s_menu[sizeof s_cars / sizeof s_cars[0]];
const Menu* s_shown; ULONGLONG s_seen, s_split_seen;      /* whose body stands in the base's place; when the page was last there, and that of split screen */

bool menu_read(Menu& m, const Ours& car, const fs::path& path)
{
    std::vector<uint8_t> d; if (FILE* f = _wfopen(path.c_str(), L"rb")) { uint8_t b[65536]; for (size_t n; (n = fread(b, 1, sizeof b, f)) > 0;) d.insert(d.end(), b, b + n); fclose(f); }
    size_t p = 0; bool ok = true; const auto u32 = [&]() -> uint32_t { if (p + 4 > d.size()) { ok = false; return 0; } uint32_t v; memcpy(&v, &d[p], 4); p += 4; return v; };
    if (u32() != 0x4D455953u || u32() != 4) return false;      /* SYEM */
    m.base = u32(); m.scene = u32(); m.picture = u32(); m.far_ = u32();
    for (uint32_t n = u32(); ok && n && n <= 16; n--) { Block b; b.vram = u32(); b.at = u32(); const uint32_t len = u32(); if (!ok || len > d.size() - p || b.at > 0x10000000u) return false; b.data.assign(&d[p], &d[p] + len); p += (size_t)len + 3 & ~(size_t)3; m.blocks.push_back(std::move(b)); }
    for (uint32_t n = u32(); ok && n && n <= 4096; n--) { Word w; w.at = u32(); w.was = u32(); w.is = u32(); w.kind = u32(); if (w.at > 0x8000000u) return false; m.words.push_back(w); }
    if (!ok || m.base != car.body || m.words.empty()) return false;
    if (p + 44 <= d.size() && u32() == 0x45564F4Du) { TmShownPoses& t = m.man; t.at = u32(); t.points = u32(); memcpy(t.org, &d[p], 32); }      /* MOVE */
    m.car = &car; return true;
}
constexpr uint32_t OWN = 0x4FD00000u /* behind the title's last block, which ends at 0x4FD00000; mapped for the graphics card where the title's jobs look for it too: its place less 0x40000000. The title keeps 28 bits of such a place, so it has to lie below 0x50000000 */, OWN_ROOM = 0x300000u;
/* Where the menu's file lies, found from the base's scene. */
struct Lies {
    uint32_t file = 0, near_ = 0, far_ = 0;
    Lies(const Menu& m, uint32_t scene)
    {
        if (!place(scene) || scene < m.scene + 0x40000000u || scene >= 0x60000000u) return;
        file = scene - m.scene; near_ = file - 0x40000000u; far_ = vm_read32(file + m.picture + 0x14) - m.far_; if (far_ >= 0x10000000u) file = 0;
    }
    uint32_t value(const Word& w, bool ours) const { const uint32_t v = ours ? w.is : w.was; return w.kind == 1 || (w.kind == 3 && !ours) ? v + near_ : w.kind == 2 || (w.kind == 4 && !ours) ? v + far_ : w.kind >= 3 ? v + OWN - 0x40000000u : v; }
    void put(const Menu& m) const
    {
        for (const Block& b : m.blocks) {
            if (b.vram == 2) { static const bool there = VirtualAlloc(vm_base + OWN, OWN_ROOM, MEM_COMMIT, PAGE_READWRITE) && cellGcmMapEaIoAddress(OWN, OWN - 0x40000000u, OWN_ROOM) == 0; if (!there || b.at + b.data.size() > OWN_ROOM) continue; }
            memcpy(vm_base + (b.vram == 2 ? OWN + b.at : b.vram ? 0xC0000000u + b.at + far_ : file + b.at), b.data.data(), b.data.size()); }
    }
};
/* Puts our body in the base's place, or the base's back. Looks at the memory each time: the menu is loaded anew after every match, sometimes elsewhere. */
void menu_body(const Menu& m, bool on)
{
    constexpr uint32_t BODIES = 0x0178BA6Cu; const uint32_t body = vm_read32(BODIES + 4 * (m.base - 900)); if (!place(body)) return;
    const Lies l(m, vm_read32(body)); const uint32_t file = l.file; if (!file) return; const auto value = [&](const Word& w, bool ours) { return l.value(w, ours); };
    bool now = true, was = true; for (const Word& w : m.words) { const uint32_t v = vm_read32(file + w.at); now &= v == value(w, true); was &= v == value(w, false); }
    if (on ? !was : !now) return;      /* done already, or not the file we know */
    if (on) l.put(m);
    for (const Word& w : m.words) vm_write32(file + w.at, value(w, on));
    fprintf(stderr, "[our cars] vehicle select: %s in the place of %u\n", on ? m.car->name : "the title's own", m.base);
}
void menu_show(const Menu* m) { if (s_shown && s_shown != m) menu_body(*s_shown, false); s_shown = m; if (m) menu_body(*m, true); }

/* Split screen shows two vehicles at once, perhaps ours beside its base: there ours gets a copy of the file's front part, with the scenes, and the words are changed in it. Nodes count from themselves, all other places go on leading into the title's own file. */
struct Copy { uint32_t of = 0, scene = 0, from = 0, list = 0; } s_copy[sizeof s_cars / sizeof s_cars[0]];
/* The scene's list of matrices (from the title's, once a frame) with the motion of the wheels, two each: front at -x, at x, the same rear. The title turns them about the places of the base's wheels; ours stand elsewhere, so each turns about its own. */
constexpr uint32_t LIST_HEAD = 0x30, LIST = LIST_HEAD + 8 * 0x40; constexpr float RESTS[2][3] = { { 2.984f, 4.636f, -1.031f }, { 3.311f, -3.988f, -1.031f } }, DRAWN = .22f /* a wheel is drawn that much above its place in the title's reckoning */;
void split_wheels()
{
    for (size_t i = 0; i < sizeof s_cars / sizeof s_cars[0]; i++) { const Copy& c = s_copy[i]; const Ours* const o = s_menu[i].car; if (!c.list || !o || !place(c.from)) continue;
        memcpy(vm_base + c.list, vm_base + c.from, LIST); for (uint32_t k = 0; k < LIST_HEAD; k += 4) if (const uint32_t v = vm_read32(c.from + k); v >= 0xFF000000u) vm_write32(c.list + k, v + c.from - c.list);      /* a link counts from itself */
        for (uint32_t k = 0; k < 8; k++) { const uint32_t m = c.list + LIST_HEAD + 0x40 * k; const float* const r = RESTS[k / 4], *const w = o->wheels[k / 4], side = k & 2 ? 1.f : -1.f, by[3] = { side * (w[0] - r[0]), w[1] - r[1], w[2] + DRAWN - r[2] };
            for (uint32_t x = 0; x < 3; x++) { float at; uint32_t v = vm_read32(m + 0x30 + 4 * x); memcpy(&at, &v, 4); at += by[x]; for (uint32_t y = 0; y < 3; y++) { float t; v = vm_read32(m + 0x10 * y + 4 * x); memcpy(&t, &v, 4); at -= by[y] * t; } memcpy(&v, &at, 4); vm_write32(m + 0x30 + 4 * x, v); } } }
}
uint32_t split_scene(const Menu& m, uint32_t scene)      /* the base's scene -> ours */
{
    constexpr uint32_t ROOM = 0x59000000u /* behind the sound ports of the runtime (vm.h), not used by the title; the graphics card does not reach it */, EACH = 0x01000000u, MOST = 5 /* up to 0x5E000000: there the menu library has its second block (main_menu.cpp) */, BEHIND = 0x4000, PROGRAM = 0x43474200u /* CGB, at +0x40 of a shader program */;
    const size_t i = &m - s_menu; Copy& c = s_copy[i]; if (c.of == scene) return c.scene; if (i >= MOST) return 0;
    const Lies l(m, scene); uint32_t len = m.picture; for (const Word& w : m.words) if (w.at > len) len = w.at;
    len += BEHIND; if (!l.file || len > EACH - 0x10000u) return 0;
    if (s_shown == &m) { menu_body(m, false); s_shown = nullptr; }
    for (const Word& w : m.words) if (vm_read32(l.file + w.at) != l.value(w, false)) return 0;      /* not the file we know */
    const uint32_t to = ROOM + (uint32_t)i * EACH + (l.file & 0xFFFFu); if (!VirtualAlloc(vm_base + to, len + 0x1000, MEM_COMMIT, PAGE_READWRITE)) return 0;
    l.put(m); memcpy(vm_base + to, vm_base + l.file, len); for (const Word& w : m.words) vm_write32(to + w.at, l.value(w, true));
    /* The card reads the shader programs, and the title keeps their state in them: the copy's materials lead to the title's own. */
    uint32_t programs = 0; for (uint32_t o = 0; o + 4 <= len; o += 4) if (const uint32_t v = vm_read32(to + o), at = o + v; v >> 24 == 0xFFu && at < o && !(at & 3) && vm_read32(l.file + at + 0x40) == PROGRAM) { vm_write32(to + o, v + l.file - to); programs++; }
    /* The shapes we leave as they are lead to the title's too: of those that are seen through the title keeps only 28 bits of the address, which do not lead to the copy. A leaf is { 6, 0, 0, 0; 0; link to the record }, a record's material hangs on +14, what belongs to it lies right before it. */
    const auto ours_there = [&](uint32_t a, uint32_t b) { for (const Word& w : m.words) if (w.at >= a && w.at < b) return true; return false; };
    uint32_t shapes = 0; for (uint32_t o = 8; o + 4 <= len; o += 4) if (vm_read32(l.file + o - 8) == 0x06000000u && !vm_read32(l.file + o - 4)) if (const uint32_t v = vm_read32(to + o), at = o + v, mat = at + 0x14 + (v && v < len && at < len - 0x100 && !(at & 3) ? vm_read32(l.file + at + 0x14) : 0); mat != at + 0x14 && mat < len && !ours_there(o, o + 4) && !ours_there(at, at + 0xC0) && !ours_there(mat - 0x1000, mat + 0x20)) { vm_write32(to + o, v + l.file - to); shapes++; }
    constexpr uint32_t PLACES = 0x2C; c = {}; if (const uint32_t v = vm_read32(to + m.scene + PLACES)) { const uint32_t at = to + m.scene + PLACES; vm_write32(at, v + l.file - to); if (m.car->wheels[0][3] > 0) { c.from = l.file + m.scene + PLACES + v; c.list = (to + len + 0x3F) & ~0x3Fu; vm_write32(at, c.list - at); } }      /* where the scene's moving parts (wheels, nets) stand, a matrix each */
    c.of = scene; c.scene = to + m.scene; split_wheels(); fprintf(stderr, "[our cars] split screen: %s has a body of its own at %08X (%u programs, %u shapes of the title)\n", m.car->name, c.scene, programs, shapes); return c.scene;
}
}
/* From one of ours to another with the same body the title sees no other vehicle and leaves the camera where it is: it takes its place once more. */
static struct { bool now = false; const Ours* to = nullptr; struct { uint32_t which, how; const Ours* of; bool there; } last[4] = {}; } s_camera;
void func_003C3DEC(ppu_context* ctx);
static void camera_again(ppu_context* ctx, uint32_t player, const Ours* to)
{
    auto& l = s_camera.last[player]; if (!l.there || l.of == to || !(l.of && l.of->views || to && to->views) || vm_read32(0x00F424E4u + 4 * player) != (to ? to : l.of)->body - 900u) return;
    static thread_local ppu_context keep; memcpy(&keep, ctx, sizeof keep); ctx->gpr[1] = keep.gpr[1] - 0x100; ctx->gpr[3] = l.which; ctx->gpr[4] = l.how; ctx->gpr[5] = player;
    s_camera.now = true; s_camera.to = to; func_003C3DEC(ctx); s_camera.now = false; memcpy(ctx, &keep, sizeof keep);
}
/* The page reads the keys in the middle of its frame, from the row it sees: for that moment it is ours again. A key that leads to ours puts the base's row there at once, because the rest of that frame starts the camera's way for the new vehicle. */
static struct { uint32_t page, list; const Ours* in; bool split; } s_run;      /* in: ours, while the list says the base's row for it */
static const Menu* menu_of(const Ours* c) { for (const Menu& x : s_menu) if (x.car == c) return &x; return nullptr; }
static const Ours* ours_in(uint32_t list) { const uint32_t n = 900u + vm_read8(list + 0x30); return tm_our_car_open(n) ? ours(n) : nullptr; }
void func_005CCF34(ppu_context* ctx)
{
    if (!s_run.page || (uint32_t)ctx->gpr[3] != s_run.page) { func_005CCF34_lifted(ctx); return; }
    const uint32_t list = s_run.list; if (s_run.in && vm_read8(list + 0x30) == s_run.in->body - 900u) vm_write8(list + 0x30, (uint8_t)(s_run.in->number - 900u));
    func_005CCF34_lifted(ctx);
    if ((s_run.in = ours_in(list))) { vm_write8(list + 0x30, (uint8_t)(s_run.in->body - 900u)); if (!s_run.split) menu_show(menu_of(s_run.in)); }
}
/* `was`: where the page keeps the row it has shown last. It decides whether the body is loaded and from which side it comes in, so it holds our row between two frames. */
static bool page_runs(ppu_context* ctx, uint32_t at, uint32_t was, uint32_t who /* 0, in split screen 1 and 2 */, void (*run)(ppu_context*))
{
    const uint32_t page = (uint32_t)ctx->gpr[3], list = vm_read32(page + at); if (!place(list)) { run(ctx); return false; }
    static const Ours* all[3]; static ULONGLONG when[3]; const Ours*& chosen = all[who]; ULONGLONG& seen = when[who]; const ULONGLONG time = GetTickCount64();
    if (chosen && time - seen > 1000 && tm_our_car_open(chosen->number) && tm_match_car_allowed(chosen->number) && (vm_read8(list + 0x30) == chosen->body - 900u || vm_read8(list + 0x30) == chosen->base - 900u)) vm_write8(list + 0x30, (uint8_t)(chosen->number - 900u));      /* the page opens again: the title knows only the base's number of the last match */
    const Ours* const c = ours_in(list); const Menu* const m = menu_of(c); seen = time; (who ? s_split_seen : s_seen) = time;
    if (c) {
        const int row = (int)c->number - 900, base = (int)c->body - 900; int last = (int)vm_read32(page + was);
        if (last == row && (who || !m || s_shown == m)) last = base; else if (last >= row) last = base + 1; else if (last == base) last = row;      /* the last two: any row but the base's, on the side it came from */
        vm_write32(page + was, (uint32_t)last); vm_write8(list + 0x30, (uint8_t)base); }
    menu_show(who ? nullptr : m); if (who == 1) split_wheels(); s_run = { page, list, c, who != 0 }; run(ctx); const Ours* const now = s_run.in; s_run = {}; chosen = now; camera_again(ctx, who ? who - 1 : 0, now);
    if (now && vm_read32(page + at) == list && vm_read8(list + 0x30) == now->body - 900u) vm_write8(list + 0x30, (uint8_t)(now->number - 900u));
    if (c && vm_read32(page + was) == c->body - 900u) vm_write32(page + was, c->number - 900u);
    return now != nullptr;
}
void func_0048D664(ppu_context* ctx)
{
    page_runs(ctx, 0x90, 0xD4, 0, func_0048D664_lifted);
}
/* Vehicle select in split screen: a page for each player, each with a list at +0xFC and the row shown last at +0x150. The parts of the movie have the player's number in their names. */
void func_00490438(ppu_context* ctx)
{
    constexpr uint32_t LIST = 0xFC, LAST = 0x150; static ULONGLONG seen; const uint32_t page = (uint32_t)ctx->gpr[3]; const ppu_context keep = *ctx;
    ctx->gpr[4] = vm_read32(vm_read32(vm_read32(page) + 0x50)); ctx->ctr = ctx->gpr[4]; ps3_indirect_call(ctx); while (g_trampoline_fn) { void (*f)(void*) = g_trampoline_fn; g_trampoline_fn = nullptr; f(ctx); } const uint32_t player = (uint32_t)ctx->gpr[3]; *ctx = keep;
    if (player > 1) { func_00490438_lifted(ctx); return; }
    if (const ULONGLONG time = GetTickCount64(); true) { if (time - seen > 1000) for (Copy& c : s_copy) c = {}; seen = time; }      /* opened anew: the menu may have been loaded again */
    page_runs(ctx, LIST, LAST, player + 1, func_00490438_lifted);
}
void func_003CD76C(ppu_context* ctx)      /* a player's half shows this body (.., place, row, player) */
{
    constexpr uint32_t SCENES = 0x0178BAE0u; const uint32_t number = 900u + ((uint32_t)ctx->gpr[5] & 0xFFu); const Ours* const c = tm_our_car_open(number) ? ours(number) : s_run.split ? s_run.in : nullptr;
    if (!c) { func_003CD76C_lifted(ctx); return; }
    const uint32_t row = c->body - 900u, had = vm_read32(SCENES + 4 * row); const Menu* const m = menu_of(c); ctx->gpr[5] = row;
    if (const uint32_t own = m ? split_scene(*m, had) : 0) vm_write32(SCENES + 4 * row, own);
    func_003CD76C_lifted(ctx); vm_write32(SCENES + 4 * row, had);
}
/* The page of a game room (LAN, online). func_004465B4 shows what is chosen there, right after func_00437A14 has filled the list: between the two the base's row goes in. */
static struct { uint32_t page; const Ours* in; } s_room;
static const Ours* on_page() { return s_run.in ? s_run.in : s_room.in; }
constexpr uint32_t ROOM_LIST = 0x810, ROOM_LAST = 0x1F4C;
void func_00437A14(ppu_context* ctx)
{
    const uint32_t page = (uint32_t)ctx->gpr[3]; const int asked = (int32_t)ctx->gpr[5]; func_00437A14_lifted(ctx); tm_room_car_gone(ctx, page, asked); if (!s_room.page || s_room.page != page || s_room.in) return;
    const uint32_t list = vm_read32(page + ROOM_LIST); if (!place(list)) return;
    const Ours* const c = ours_in(list); const Menu* const m = menu_of(c); s_seen = GetTickCount64();
    if (c) {
        const uint32_t row = c->number - 900u, base = c->body - 900u, last = vm_read32(page + ROOM_LAST);
        if (last == row && (!m || s_shown == m)) vm_write32(page + ROOM_LAST, base); else if (last == base) vm_write32(page + ROOM_LAST, row);
        vm_write8(list + 0x30, (uint8_t)base); s_room.in = c; }
    menu_show(m);
}
void func_004465B4(ppu_context* ctx)
{
    const uint32_t page = (uint32_t)ctx->gpr[3]; s_room = { page, nullptr }; func_004465B4_lifted(ctx); const Ours* const c = s_room.in; s_room = {}; camera_again(ctx, 0, c); if (!c) return;
    const uint32_t list = vm_read32(page + ROOM_LIST), row = c->number - 900u, base = c->body - 900u;
    if (vm_read8(list + 0x30) == base) vm_write8(list + 0x30, (uint8_t)row);
    if (vm_read32(page + ROOM_LAST) == base) vm_write32(page + ROOM_LAST, row);
}
/* Name and dial are pictures of the page's movie, set by their number. While ours is meant the list says the base's row, so the title asks for the base's: ours is put in its place here, before the movie hears of it. Set again afterwards, as it was until 2026-12-30, the base's name
 * could be seen for a moment, and for a whole frame when the key led from ours to another vehicle; and ours stood there a frame before its body. */
static uint32_t picture(uint32_t page, uint32_t value, bool dial)
{
    const Ours* const c = s_run.page && s_run.page == page ? s_run.in : s_room.page && s_room.page == page ? s_room.in : nullptr; if (!c) return value;
    const uint32_t each = dial ? 10u : 1u, first = dial ? 19u : 1u; return value == first + each * (c->body - 900u) ? first + each * (c->number - 900u) : value;
}
constexpr uint32_t PAGE_TEXT = 0xCC0000u, ROOM_TEXT = 0xCB0000u;
void func_005D0E3C(ppu_context* ctx)      /* (page, part of the movie, its variable, value) */
{
    const uint32_t var = (uint32_t)ctx->gpr[5]; if (var == PAGE_TEXT - 8912 || var == PAGE_TEXT - 8592) ctx->gpr[6] = picture((uint32_t)ctx->gpr[3], (uint32_t)ctx->gpr[6], var == PAGE_TEXT - 8592);
    func_005D0E3C_lifted(ctx);
}
void func_005D0B68(ppu_context* ctx) { if ((uint32_t)ctx->gpr[4] == PAGE_TEXT - 8832) ctx->gpr[5] = picture((uint32_t)ctx->gpr[3], (uint32_t)ctx->gpr[5], true); func_005D0B68_lifted(ctx); }      /* (page, variable, value) */
void func_005D0FBC(ppu_context* ctx) { if ((uint32_t)ctx->gpr[5] == ROOM_TEXT + 0x700C) ctx->gpr[7] = picture((uint32_t)ctx->gpr[3], (uint32_t)ctx->gpr[7], false); func_005D0FBC_lifted(ctx); }      /* the game room's: (page, part, part of it, variable, value) */
void func_005D0CCC(ppu_context* ctx) { if ((uint32_t)ctx->gpr[5] == ROOM_TEXT + 0x702C) ctx->gpr[6] = picture((uint32_t)ctx->gpr[3], (uint32_t)ctx->gpr[6], true); func_005D0CCC_lifted(ctx); }      /* (page, part, variable, value) */
/* Any page sends the camera to a vehicle (row, player, ..) and shows its body (.., 0x251C = the player's vehicle, row). What is under the camera is kept at 0xF424E4, one word a player, and the camera reads it every frame: so the base's row goes there,
 * also where a page has not been told of the base, as the game room once the choice is made. That room then asks for the body by this word (0x00445F48): s_view says that ours is meant. */
static bool s_held;      /* shown in that way: it stays until another is */
static const Ours* s_view[4];
void func_003CD008(ppu_context* ctx)
{
    const uint32_t number = 900u + (uint32_t)ctx->gpr[3]; const Ours* c = tm_our_car_open(number) ? ours(number) : s_run.in ? s_run.in : s_room.in;
    if (c) ctx->gpr[3] = c->body - 900u;
    if ((uint32_t)ctx->gpr[4] < 4u) s_view[(uint32_t)ctx->gpr[4]] = c;
    func_003CD008_lifted(ctx);
}
/* (which camera, .., player): takes the camera's place for the vehicle under it from a list, 25 rows a camera. One of ours with cameras of its own has them in the body's row for this moment. */
void func_003C3DEC_lifted(ppu_context* ctx);
void func_003C3DEC(ppu_context* ctx)
{
    constexpr uint32_t PLACES = 0x0178855Cu; const uint32_t player = (uint32_t)ctx->gpr[5], row = player < 4u ? vm_read32(0x00F424E4u + 4 * player) : 0; const Ours* const c = s_camera.now ? s_camera.to : s_run.page ? s_run.in /* the page has just gone on to it */ : player < 4u ? s_view[player] : nullptr; if (player < 4u) s_camera.last[player] = { (uint32_t)ctx->gpr[3], (uint32_t)ctx->gpr[4], c, true };
    if (!c || !c->views || c->body - 900u != row) { func_003C3DEC_lifted(ctx); return; }
    uint32_t was[9][6]; for (uint32_t n = 0; n < 54; n++) { const uint32_t at = PLACES + 0x258 * (n / 6) + 24 * row + 4 * (n % 6); uint32_t v; memcpy(&v, &c->views[n / 6][n % 6], 4); was[n / 6][n % 6] = vm_read32(at); vm_write32(at, v); }
    func_003C3DEC_lifted(ctx); for (uint32_t n = 0; n < 54; n++) vm_write32(PLACES + 0x258 * (n / 6) + 24 * row + 4 * (n % 6), was[n / 6][n % 6]);
}
/* The menu's driver sits where a list says, a row a vehicle, whatever seats its model has. Ours has the row of its own number there, which the title leaves empty; tools/post_lift.py makes the title ask here for the row, for each player. The vehicles stand across: ahead is x, left is y. */
uint32_t tm_our_car_driver(uint32_t player, uint32_t row)
{
    constexpr uint32_t PLACES = 0x01789A74u, SIZES = 0x00F42220u; const Ours* const c = player < 4u ? s_view[player] : nullptr; if (!c || c->body - 900u != row) return row;
    const uint32_t own = c->number - 900u; vm_write32(SIZES + 4 * own, vm_read32(SIZES + 4 * row));
    for (uint32_t k = 0; k < 3; k++) { uint32_t v = vm_read32(PLACES + 12 * row + 4 * k); float f; memcpy(&f, &v, 4); f += c->driver[k]; memcpy(&v, &f, 4); vm_write32(PLACES + 12 * own + 4 * k, v); }
    return own;
}
void func_003CD1A8(ppu_context* ctx)
{
    if ((uint32_t)ctx->gpr[4] == 0x251Cu) {
        const uint32_t number = 900u + ((uint32_t)ctx->gpr[5] & 0xFFu); const Ours* c = tm_our_car_open(number) ? ours(number) : nullptr;
        if (!c && (uint32_t)ctx->lr == 0x00445F48u && s_view[0] && s_view[0]->body == number) c = s_view[0];
        if (c) { ctx->gpr[5] = c->body - 900u; s_held = true; menu_show(menu_of(c)); } else if (!s_run.in && !s_room.in) { s_held = false; menu_show(nullptr);
            if ((uint32_t)ctx->lr < 0x00445E60u || (uint32_t)ctx->lr >= 0x004465B4u /* the game room: it asks again */) s_view[0] = nullptr; } }      /* the main menu and mode select show the base's body: the driver has to sit in the base's place too, or the clown stands half behind the menu's words */
    func_003CD1A8_lifted(ctx);
}
/* Which pages may offer ours, by the place that asks "is it locked": vehicle select, also in split screen, and the game room. Not: the paint shop (ours has no paints of the title's), story. */
bool tm_our_car_page(uint32_t asks) { return (asks >= 0x0048CD48u && asks < 0x0048D664u) || (asks >= 0x00437A14u && asks < 0x00438000u) || (asks >= 0x0048F6B8u && asks < 0x00490438u); }
/* The figure of the special weapon that waits on the vehicle moves in vehicle select too, as it does in the match: its points are the body's last ones. */
static void shown_moves()
{
    for (const Menu& m : s_menu) if (m.car && m.man.points && (s_shown == &m || (s_copy[&m - s_menu].of && GetTickCount64() - s_split_seen < 1000)))
        for (const Block& b : m.blocks) if (b.vram == 2 && m.man.at >= b.at && m.man.at + 6 * m.man.points <= b.at + b.data.size() && b.at + b.data.size() <= OWN_ROOM) tm_our_shown_pose(m.man, OWN + m.man.at);
}
void tm_our_cars_frame() { names(); if (s_shown && !s_held && GetTickCount64() - s_seen > 1000) menu_show(nullptr); shown_moves(); }      /* the page is gone: other pages show the base */

/* The car of player r4 (r3: the list of cars, 0x00FC70E8). Talon has a list of its own, so a place that gives a new opponent his vehicle found none there, read the vehicle's
 * own place (+0x4F88) out of address 0 and put him into vehicle 0, the player's: a match against Talons alone was over at once. The title never gives Talon to an opponent; the test
 * switch does. These 14 places want any vehicle, so they get it from the list of all; the others ask for a car and still get none. */
void func_000CA77C_lifted(ppu_context* ctx);
void func_000CA77C(ppu_context* ctx)
{
    const uint32_t i = (uint32_t)ctx->gpr[4] & 0xFFu, from = (uint32_t)ctx->lr; func_000CA77C_lifted(ctx); if (ctx->gpr[3] || i > 15) return;
    for (uint32_t a : { 0x52BB4u, 0x55530u, 0x55C0Cu, 0x55E88u, 0x56034u, 0x56244u, 0x56820u, 0x56968u, 0x56BF8u, 0x57FBCu, 0x58290u, 0x15540Cu, 0x155AE4u, 0x1564B0u }) if (from == a) { ctx->gpr[3] = vm_read32(0x012A2290u + 4 * i); return; }
}

/* The title counts as opponents only those its own driver steers (0x017B3114), and that driver cannot fly: a Talon hovers where it was put. As long as one is whole the match goes on,
 * and the screen counts it. Added only while the title looks at the number. */
void func_0015272C_lifted(ppu_context* ctx);
void tm_with_talons(ppu_context* ctx, void (*f)(ppu_context*))
{
    constexpr uint32_t LEFT = 0x017B3114u; uint32_t n = 0;
    for (uint32_t i = 0; i < 16; i++) {
        const uint32_t car = vm_read32(0x012A2290u + 4 * i), who = place(car) && vm_read32(car + NUMBER) == 924 ? vm_read32(car + 0x4218u) : 0; if (!place(who) || (vm_read32(who + 0x8E84u) & 0x13u) != 0x12u) continue;
        n += (vm_read32(car + 0x4D10u) >> 30 & 1) && (int32_t)vm_read32(car + 0x28u) > 0; }      /* in play, health above 0 */
    if (!n) { f(ctx); return; }
    vm_write32(LEFT, vm_read32(LEFT) + n); f(ctx); vm_write32(LEFT, vm_read32(LEFT) - n);
}
void func_0015272C(ppu_context* ctx) { tm_with_talons(ctx, func_0015272C_lifted); }      /* is the match over; the words "Opponents": hud.cpp */

void tm_our_car_load(ppu_context* ctx, void (*load)(ppu_context*))
{
    static const std::vector<uint32_t> tests = [] { std::vector<uint32_t> v; for (const char* e = getenv("TM_OPPONENT_CAR"); e && *e;) { char* end; const uint32_t n = (uint32_t)strtoul(e, &end, 10); if (end == e) break; if (n) v.push_back(n); e = *end == ',' ? end + 1 : end; } return v; }();      /* for tests: all but the first player drive this one, or these in turn */
    const uint32_t list = (uint32_t)ctx->gpr[3], player = (uint32_t)ctx->gpr[5] & 0xFFu, number = !tests.empty() && player ? tests[(player - 1) % tests.size()] : (uint32_t)ctx->gpr[4], slot = list + 4 * player;
    const bool story = tm_story_match() != 0;
    if (story) for (const Ours& o : s_cars) numbers(o.number, nullptr);
    const Ours* c = story ? nullptr : ours(number); const uint32_t kind = c ? c->base : number; if (c && (!c->there || !tm_dlc_get())) c = nullptr;      /* another player's or a replay's, and it is not here: the base is seen */ ctx->gpr[4] = kind;
    /* The title keeps a player's vehicle when its number is the one wanted: base and guest share it, so the name decides too. */
    if (const uint32_t was = vm_read32(slot); place(was) && vm_read32(was + NUMBER) == kind) {
        bool guest = false; for (const Ours& o : s_cars) if (o.base == kind && is_called(was, o.folder)) guest = true;
        if (c ? !is_called(was, c->folder) : guest) vm_write32(was + NUMBER, 0); }
    if (c) numbers(c->number, c);
    s_making = c; load(ctx); s_making = nullptr;
    if (!c) return;
    if (const uint32_t car = vm_read32(slot); place(car) && vm_read32(car + NUMBER) == kind && !is_called(car, c->folder)) { for (uint32_t k = 0, end = 0; k < 9; k++) { end |= !c->folder[k]; vm_write8(car + FOLDER + k, end ? 0 : (uint8_t)c->folder[k]); if (end) break; } fprintf(stderr, "[our cars] player %u drives %s\n", (slot - list) / 4, c->name); }
}

/* The sounds of a launcher that comes out or goes in are named after the vehicle's files (+79 of the vehicle, a copy of the folder's name): "arti_esport_...". Ours have none by their own name: the body's name is there while the title looks. */
static void launcher(ppu_context* ctx, void (*lifted)(ppu_context*))
{
    const uint32_t who = (uint32_t)ctx->gpr[3], car = place(who) ? vm_read32(who) : 0; const Ours* c = nullptr;
    if (place(car)) for (const Ours& o : s_cars) if (o.there && vm_read32(car + NUMBER) == o.base && is_called(car, o.folder)) c = &o;
    const uint32_t name = c ? vm_read32(0x00F380D0u + 4 * (c->body - 900)) : 0; if (!place(name)) { lifted(ctx); return; }
    uint8_t was[9]; for (uint32_t k = 0, end = 0; k < 9; k++) { was[k] = vm_read8(car + 0x79 + k); const uint8_t l = end || k == 8 ? 0 : vm_read8(name + k); end |= !l; vm_write8(car + 0x79 + k, l); }
    lifted(ctx); for (uint32_t k = 0; k < 9; k++) vm_write8(car + 0x79 + k, was[k]);
}
void func_00602FE0_lifted(ppu_context*); void func_0060319C_lifted(ppu_context*); void func_00603680_lifted(ppu_context*); void func_0060383C_lifted(ppu_context*);
void func_00602FE0(ppu_context* ctx) { launcher(ctx, func_00602FE0_lifted); }
void func_0060319C(ppu_context* ctx) { launcher(ctx, func_0060319C_lifted); }
void func_00603680(ppu_context* ctx) { launcher(ctx, func_00603680_lifted); }
void func_0060383C(ppu_context* ctx) { launcher(ctx, func_0060383C_lifted); }

/* Makes the path of a sound file: r3 = name, r4 = folder, r5 = ending (0 bnk, 1 xfx). The title loads every vehicle's .xfx at the start into one room (0x475F84E0). One it does not know, ours, it loads in the middle of a match. After every match
 * the title begins to fill the room anew (func_005F95CC) but keeps the list of what is in it, so from the second match on ours went over ambu.xfx and, being longer, into axel.xfx. With Axel among the opponents the title then took a number of sounds out of that, cleared 3 MB of its memory, Havok's world with it, and waited for ever for a
 * lock at address 0 (2026-12-30). Ours are copies of the body's file, which is there from the start: that one is named. TM_OUR_XFX=0: as before, for tests. */
void func_0060FFE0_lifted(ppu_context* ctx);
void func_0060FFE0(ppu_context* ctx)
{
    static const bool on = [] { const char* e = getenv("TM_OUR_XFX"); return !e || atoi(e) != 0; }(); const uint32_t name = (uint32_t)ctx->gpr[3];
    if (on && (uint32_t)ctx->gpr[5] == 1u && place(name)) for (const Ours& o : s_cars) if (o.there && !strncmp((const char*)vm_base + name, o.folder, 9)) { if (const uint32_t body = vm_read32(0x00F380D0u + 4 * (o.body - 900)); place(body)) ctx->gpr[3] = body; break; }
    func_0060FFE0_lifted(ctx);
}

extern "C" void tm_our_cars_init(void)
{
    wchar_t exe[MAX_PATH]; const DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH); if (!n || n >= MAX_PATH) return;
    for (Ours& c : s_cars) {
        const fs::path from = fs::path(exe).parent_path() / L"vehicles" / c.folder / L"files"; std::error_code ec; const std::string f = c.folder;
        if (!fs::is_regular_file(from / "cars" / (f + ".psarc"), ec) || !fs::is_regular_file(from / "rcars" / (f + ".psarc"), ec)) { fprintf(stderr, "[our cars] %s: no files\n", c.name); continue; }
        try { for (fs::recursive_directory_iterator it(from, ec), end; !ec && it != end; it.increment(ec)) if (it->is_regular_file(ec)) s_files.emplace(it->path().lexically_relative(from).generic_string(), it->path().generic_string()); c.there = true; tm_our_sounds_load((from.parent_path() / L"weapon").c_str()); tm_our_poses_load((from.parent_path() / L"weapon" / L"poses.bin").c_str()); if (const fs::path pics = from.parent_path() / L"textures"; fs::is_directory(pics, ec)) { const char* had = getenv("LD_MOD_TEXTURES"); const std::string all = (had && *had ? std::string(had) + "|" : std::string()) + pics.string(); _putenv_s("LD_MOD_TEXTURES", all.c_str()); }
            if (!menu_read(s_menu[&c - s_cars], c, from.parent_path() / L"menu.bin")) fprintf(stderr, "[our cars] %s: no body for vehicle select\n", c.name); }
        catch (const std::exception&) { fprintf(stderr, "[our cars] %s: a folder with letters this Windows cannot use here\n", c.name); } }
    if (!s_files.empty()) { s_next = g_ppu_fs_override_hook; g_ppu_fs_override_hook = serve; fprintf(stderr, "[our cars] %zu files\n", s_files.size()); }
}
#else
extern "C" void tm_our_cars_init(void) {}
#endif
