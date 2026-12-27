/* From Calypso (github.com/TheEvilMF/Calypso, src/twistedmetal/src/tm_newcars.cpp), MIT, (c) 2026 Calypso contributors; its addresses and
 * object fields are the US release's with update 1.06, here they are the UK release's (BCES01400 v01.01). No game data in here. */
#if defined(_WIN32) && defined(TM_TITLE_BCES01400)
/*
 * Crazy 8, Yellow Jacket, Twister and the Dragula: who they are, and their files (the idea stands in tm_newcars.h). BCES01400.
 *
 * Files: <Calypso>\newcars\<car>\<path under USRDIR>, made by the setup from our part and the player's own disc. newcars.stamp, written last, holds the number of the set and every file with its
 * length. Only a whole set of this program's own number is used: a file that is missing or cut short means loading for ever, one that is too large overwrites the next car, one of another set has
 * other hit boxes than on the other players' PCs. A car without files is in no menu here; driven by somebody else he wears his lender's body.
 * Tests: TM_NEWCAR_BOTS=<letters> the computer drivers' cars by place: 0 1 2 3 ours, a..y the game's 900..924, - as drawn. TM_NEWCAR=<letter> the player at this PC, whatever was chosen. Both: @<file> = the
 * letters stand in there and are read each time somebody gets a car.
 * With one of them files without a stamp are taken, too. TM_NEWCARS_DIR: another folder than newcars\ beside or above the program.
 */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_map>
#include <vector>
#include <atomic>
#include "tm_newcars.h"
#include "../mods.h"
#include "tm_newcars_rows.inc"
#include "tm_newcars_set.h"      /* the sets of files this program can use */

namespace fs = std::filesystem;
static bool s_on;
extern "C" const char* (*g_ppu_fs_override_hook)(const char* guest_path);      /* ppu_fs.cpp */
extern "C" const char* ppu_vfs_root;
float (*tm_newcar_balance)(const char* name, float own, bool whole);

#define LIFTED(X) void func_##X##_lifted(ppu_context*)
#define ORIGINAL(X) do { func_##X##_lifted(ctx); drain(ctx); } while (0)

namespace {
constexpr uint32_t CARS = 0x012A2250u /* the vehicle of each of the 16 places */, PLAYERS = 0x01667B80u, HERE = 0x01667B00u /* the players at this PC, 4 pointers */, HERE_N = 0x0120AC74u, MODE = 0x01624B05u;
constexpr uint32_t V_NUMBER = 0x68u, V_ROW = 0x6Cu, V_STATE = 0x8Cu /* 4: its files are in */, P_WANT = 0xE0u /* the car he chose */, P_HAS = 0xF4u /* the one that was made */;
#define CAR(k, lender, file, pre, name) { tm_newcar_type(k), k, lender, file, pre, 2, k_newcar_rows[k].size, k_newcar_rows[k].health, k_newcar_rows[k].recharge, name, false, 0, 0 }
TmNewCar s_cars[TM_NEWCARS] = { CAR(0, 914, "crazy8", "c8", u"Crazy 8"), CAR(1, 910, "yjacket", "yj", u"Yellow Jacket"), CAR(2, 901, "twister", "twi", u"Twister"), CAR(3, 910, "dragula", "dra", u"Dragula") };
#undef CAR

/* A mod's balance.csv changes ours by names like the game's own: CRAZY8_INITIAL_HEALTH, crazy8 - SpecialRegenTime, .. - HackTime, .. - RamSize. Online the program's numbers count, for everybody. */
void balance()
{
    static constexpr const char* NAME[TM_NEWCARS][2] = { { "CRAZY8", "crazy8" }, { "YELLOWJACKET", "yellowjacket" }, { "TWISTER", "twister" }, { "DRAGULA", "dragula" } };
    if (tm_newcar_balance) for (TmNewCar& c : s_cars) {
        const TmNewCarRows& own = k_newcar_rows[c.k]; TmNewCarRows& now = s_newcar_rows[c.k];
        const auto of = [&](int how, const char* what, float v, bool whole) { return tm_newcar_balance((std::string(NAME[c.k][how]) + what).c_str(), v, whole); };
        c.health = now.health = std::max(1.f, of(0, "_INITIAL_HEALTH", own.health, true)); c.recharge = now.recharge = of(1, " - SpecialRegenTime", own.recharge, false);
        now.hack_time = of(1, " - HackTime", own.hack_time, false); now.ram_size = std::clamp((int)of(1, " - RamSize", (float)own.ram_size, true), 0, 5);
        /* Where ours says nothing (not finite), the lender's number is read, which a design has changed already. */
        static constexpr struct { int i; const char* what; } DRIVES[] = { { 1, " - MaxSpeedMPH" }, { 3, " - Acceleration" }, { 8, " - HopStrength" } };
        for (const auto& d : DRIVES) { uint32_t b; memcpy(&b, &own.handling[d.i], 4); if ((b & 0x7FFFFFFFu) < 0x7F800000u) now.handling[d.i] = of(1, d.what, own.handling[d.i], false); } }
}

uint32_t player_at(uint32_t n) { return PLAYERS + 0x180u * n; }
uint32_t vehicle_at(uint32_t place) { return place < 16u ? vm_read32(CARS + 4u * place) : 0; }
uint32_t r(const ppu_context* ctx, int i) { return (uint32_t)ctx->gpr[i]; }
struct Lent {      /* bytes of the game's that say something else for the time of one call */
    uint32_t a, n; uint8_t was[8];
    Lent(uint32_t at, uint32_t count, uint8_t v) : a(at), n(count) { for (uint32_t i = 0; i < n; i++) was[i] = vm_read8(a + i), vm_write8(a + i, v); }
    ~Lent() { for (uint32_t i = 0; i < n; i++) vm_write8(a + i, was[i]); }
};
struct OwnNumber {      /* a vehicle of ours says its own number for the time of one call: where the program compares it with the car that was chosen */
    uint32_t v; const TmNewCar* c;
    explicit OwnNumber(uint32_t vehicle) : v(vehicle), c(tm_newcar_of(vehicle)) { if (c && vm_read32(v + V_NUMBER) == c->lender) vm_write32(v + V_NUMBER, c->type); else c = nullptr; }
    ~OwnNumber() { if (c && vm_read32(v + V_NUMBER) == c->type) vm_write32(v + V_NUMBER, c->lender); }
    OwnNumber(const OwnNumber&) = delete;
};

/* ---- the files ---- */
std::unordered_map<std::string, std::string> s_files;      /* path under USRDIR, small letters -> ours */
std::vector<std::string> s_large;                           /* folders with a car's own pictures in twice the size (<car>\hd) */
const char* (*s_next)(const char*);

std::string key_of(const char* p) { std::string k; for (; *p; p++) { const char c = *p == '\\' ? '/' : *p >= 'A' && *p <= 'Z' ? (char)(*p + 32) : *p; if (c != '/' || (!k.empty() && k.back() != '/')) k += c; } return k; }
const char* on_path(const char* guest)      /* asked for one of ours, and neither a mod nor the disc has it: here it is */
{
    if (const char* p = s_next ? s_next(guest) : nullptr) return p;
    if (const char* u = strstr(guest, "/USRDIR/")) {
        const std::string key = key_of(u + 8); std::string ours; const auto it = s_files.find(tm_newcars_announcer_file(key, ours) ? ours : key);
        if (it != s_files.end()) {
            std::error_code ec; bool there = false; if (const char* g = strstr(guest, "/PS3_GAME/")) try { there = fs::exists(fs::path(std::string(ppu_vfs_root) + g), ec); } catch (...) {}
            if (!there) { static int said; if (said++ < 40) { fprintf(stderr, "[newcars] %s\n", u + 8); fflush(stderr); } return it->second.c_str(); } } }
    return nullptr;
}
std::string text_of(const fs::path& p) { try { return p.generic_string(); } catch (...) { return {}; } }      /* letters this Windows has no 8-bit form for */
fs::path folder(bool test)
{
    fs::path at; std::error_code ec;
#ifdef _WIN32
    if (const wchar_t* e = _wgetenv(L"TM_NEWCARS_DIR"); e && *e) return fs::path(e);
    wchar_t exe[2048]; const DWORD n = GetModuleFileNameW(nullptr, exe, 2048); if (n && n < 2048) at = fs::path(exe).parent_path();
#else
    if (const char* e = getenv("TM_NEWCARS_DIR"); e && *e) return fs::path(e);
    at = fs::read_symlink("/proc/self/exe", ec).parent_path();
#endif
    for (int i = 0; i < 5 && !at.empty(); i++, at = at.parent_path()) {
        const fs::path d = at / "newcars"; if (fs::is_regular_file(d / "newcars.stamp", ec) || (test && fs::is_directory(d, ec))) return d;
        if (at == at.root_path()) break; }
    return {};
}
/* An archive's sizes without the names in it: the largest is the .vram, the others go to main memory. */
bool archive_use(const fs::path& p, uint64_t& rest, uint64_t& large)
{
    std::ifstream f(p, std::ios::binary); unsigned char h[32]; rest = large = 0; if (!f.read((char*)h, 32) || memcmp(h, "PSAR", 4)) return false;
    const auto be = [](const unsigned char* q, int n) { uint64_t v = 0; while (n--) v = v << 8 | *q++; return v; };
    const uint64_t size = be(h + 16, 4), count = be(h + 20, 4); if (size != 30 || count > 64) return false;
    for (uint64_t i = 0; i < count; i++) { unsigned char e[30]; if (!f.read((char*)e, 30)) return false; const uint64_t n = be(e + 20, 5); if (n > large) rest += large, large = n; else rest += n; }
    return true;
}
void find_files(bool test)
{
    const fs::path dir = folder(test); if (dir.empty()) return;      /* a Calypso without them */
    struct Got { std::vector<std::pair<std::string, std::string>> files; std::string why; bool near_ = false, far_ = false; uint64_t ui[2] = {}; } got[TM_NEWCARS];
    const auto take = [&](uint32_t k, const char* path, uint64_t rest, uint64_t large) {      /* the places of the game's own cars in its memory */
        Got& g = got[k]; const std::string p = key_of(path), name = std::string(s_cars[k].file) + ".psarc"; const auto fits = [&](uint64_t a, uint64_t b) { if (rest > a || large > b) g.why = p + " is too large"; };
        if (p == "cars/" + name) g.near_ = true, fits(3300000, 7339000); else if (p == "rcars/" + name) g.far_ = true, fits(1110000, 2620000); else if (p == "ui/" + name) g.ui[0] = rest, g.ui[1] = large;
        const std::string host = text_of(dir / s_cars[k].file / path); if (host.empty()) g.why = "the folder's name has letters the game cannot open"; g.files.emplace_back(p, host); };
    std::error_code ec; std::string stamp; { std::ifstream f(dir / "newcars.stamp", std::ios::binary); if (f) { stamp.resize(65536); f.read(&stamp[0], (std::streamsize)stamp.size()); stamp.resize((size_t)f.gcount()); } }
    if (stamp.empty() && test) {
        fprintf(stderr, "[newcars] %s: no stamp, taken for a test\n", text_of(dir).c_str());
        for (uint32_t k = 0; k < TM_NEWCARS; k++)
            for (fs::recursive_directory_iterator it(dir / s_cars[k].file, ec), end; !ec && it != end; it.increment(ec)) if (it->is_regular_file(ec)) {
                uint64_t a = 0, b = 0; if (it->path().extension() == ".psarc" && !archive_use(it->path(), a, b)) got[k].why = "an archive is not whole";
                take(k, text_of(it->path().lexically_relative(dir / s_cars[k].file)).c_str(), a, b); }
    } else {
        int form = 0, lines = 0, end = -1; unsigned set = 0; const char* p = stamp.c_str(); bool good = sscanf(p, "CALYPSO NEW CARS %d %X", &form, &set) == 2 && form == 1;
        while (good && end < 0 && (p = strchr(p, '\n')) != nullptr && *++p) {
            char car[16], path[96]; unsigned len, rest, large; if (sscanf(p, "END %d", &end) == 1) break;
            if (sscanf(p, "%15s %u %u %u %95s", car, &len, &rest, &large, path) != 5 || strstr(path, "..") || strchr(path, ':')) { good = false; break; }
            lines++; for (uint32_t k = 0; k < TM_NEWCARS; k++) if (!strcmp(car, s_cars[k].file)) {
                const uintmax_t n = fs::file_size(dir / car / path, ec); if (ec) got[k].why = std::string(path) + " is missing"; else if (n != len) got[k].why = std::string(path) + " has " + std::to_string(n) + " bytes, not " + std::to_string(len);
                take(k, path, rest, large); } }
        if (!good || end != lines || !TM_NEWCARS_SET_OK(set)) { fprintf(stderr, "[newcars] left out: %s (set %08X)\n", good && end == lines ? "the files belong to another version" : "the list of the files is not whole", set); return; } }
    uint64_t ui[2] = {};
    for (uint32_t k = 0; k < TM_NEWCARS; k++) {
        Got& g = got[k]; if (g.files.empty()) continue;
        if (g.why.empty() && !(g.near_ && g.far_)) g.why = "a model is missing";
        if (g.why.empty() && (ui[0] + g.ui[0] > 12000000u || ui[1] + g.ui[1] > 50000000u)) g.why = "no room for his model in the menus";
        if (!g.why.empty()) { fprintf(stderr, "[newcars] %s left out: %s\n", s_cars[k].file, g.why.c_str()); continue; }
        ui[0] += g.ui[0]; ui[1] += g.ui[1]; s_cars[k].files = true; s_cars[k].ui_main = (uint32_t)g.ui[0]; s_cars[k].ui_video = (uint32_t)g.ui[1]; bool large = false; for (auto& f : g.files) if (!f.first.compare(0, 3, "hd/")) large = true; else s_files.emplace(std::move(f.first), std::move(f.second));
        if (large) s_large.push_back(text_of(dir / s_cars[k].file / "hd"));
        fprintf(stderr, "[newcars] %s: %zu files\n", s_cars[k].file, g.files.size()); }
}

}   // namespace
bool tm_newcar_file(const std::string& key) { return s_files.count(key) != 0; }      /* the list is made once at the start */
namespace {
/* ---- tests: other cars than the chosen ones ---- */
const char *s_me, *s_bots; struct { uint32_t was, now; } s_put[16];
/* the letter for place i of a line of letters; @<file>: of what stands in the file at this moment (only letters count, so any editor will do) */
char test_letter(const char* s, uint32_t i)
{
    char t[64], *e = t;
    if (*s == '@') {
        if (FILE* f = fopen(s + 1, "rb")) { for (int c; e < t + sizeof t - 1 && (c = fgetc(f)) != EOF; ) if (c == '-' || (c >= '0' && c < '0' + (int)TM_NEWCARS) || (c >= 'a' && c <= 'y')) *e++ = (char)c; fclose(f); }
        *e = 0; s = t;
    }
    return *s ? s[i % strlen(s)] : '-';
}
uint32_t test_choice(uint32_t n, uint32_t want)
{
    if (!s_me && !s_bots) return want;
    bool here = false; for (uint32_t i = 0; i < 4; i++) here |= vm_read32(HERE + 4u * i) == player_at(n);
    const char c = here ? s_me ? test_letter(s_me, 0) : '-' : s_bots ? test_letter(s_bots, n) : '-';
    const uint32_t t = c >= '0' && c < '0' + (int)TM_NEWCARS ? tm_newcar_type((uint32_t)(c - '0')) : c >= 'a' && c <= 'y' ? 900u + (uint32_t)(c - 'a') : want;
    if (t != want) s_put[n] = { want, t };
    return t;
}
void test_note()      /* the caller of 1D9B1C has written the number it asked for: put right before anybody looks */
{
    for (uint32_t n = 0; n < 16; n++) if (const uint32_t p = player_at(n); s_put[n].now && vm_read32(p + P_WANT) == s_put[n].was && vm_read32(p + P_HAS) == s_put[n].was) { vm_write32(p + P_WANT, s_put[n].now); vm_write32(p + P_HAS, s_put[n].now); s_put[n].now = 0; }
}

bool taken(uint32_t type) { for (uint32_t p = PLAYERS; p < player_at(16); p += 0x180u) if (vm_read32(p + 0x12Cu) && vm_read32(p + P_WANT) == type) return true; return false; }      /* somebody in the match has this car */
/* One of ours for a computer driver, as often as each of the game's own; 0: the game's draw stays. */
uint32_t draw(uint32_t games)
{
    static uint32_t x = (uint32_t)std::chrono::steady_clock::now().time_since_epoch().count() | 1u; uint32_t mine[TM_NEWCARS], n = 0;
    for (const TmNewCar& c : s_cars) if (c.files && !taken(c.type)) mine[n++] = c.type;
    if (!n) return 0;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5; const uint32_t i = x % (games + n); return i < n ? mine[i] : 0;
}

int s_making = -1;      /* the one of ours that 1D9B1C makes right now */
void name_of(ppu_context* ctx, uint32_t vehicle) { if (const TmNewCar* c = tm_newcar_of(vehicle)) ctx->gpr[4] = c->type + 100u; }      /* text "notrans" 1025.., 1016 */
}   // namespace

const TmNewCar* tm_newcar(uint32_t type) { const uint32_t k = tm_newcar_k(type); return k < TM_NEWCARS ? &s_cars[k] : nullptr; }
const TmNewCar* tm_newcar_of(uint32_t v) { const uint32_t k = v ? vm_read32(v + V_ROW) - TM_NEWCAR_FAR : ~0u; return k < TM_NEWCARS ? &s_cars[k] : nullptr; }
bool tm_newcar_there(uint32_t type) { const TmNewCar* c = tm_newcar(type); return c && c->files; }
void tm_newcar_out(uint32_t k, const char* why) { if (k < TM_NEWCARS && s_cars[k].files) { s_cars[k].files = false; fprintf(stderr, "[newcars] %s taken out: %s\n", s_cars[k].file, why); fflush(stderr); } }

/* A mod's number instead of ours, then the rule of the match's design (src/arena.cpp). Neither in a network game. */
extern "C" int tm_network_match(void);      /* src/menu_mouse.cpp */
static float of_a_mod(const char* name, float own, bool whole)
{
    double v = own; if (tm_network_match()) return own; const bool mod = tm_mods_number(name, &v); if (!mod) v = own;
    const float now = tm_arena_rule(name, (float)v); return whole && (mod || now != (float)v) ? std::floor(now + .5f) : now;
}
/* ---- the program's functions by address (the runtime keeps its own list to itself) ---- */
extern "C" void ppu_register_function(uint64_t addr, void (*fn)(ppu_context*));      /* ppu_loader.cpp */
static struct { uint32_t at; void (*fn)(ppu_context*); } s_put_in[64]; static std::atomic<uint32_t> s_put_in_n;      /* a dozen or so, all at the start */
tm_ppu_fn tm_newcars_function(uint32_t a)
{
    for (uint32_t i = s_put_in_n.load(std::memory_order_acquire); i--;) if (s_put_in[i].at == a) return (tm_ppu_fn)s_put_in[i].fn;
    static const std::unordered_map<uint32_t, tm_ppu_fn> all = [] { std::unordered_map<uint32_t, tm_ppu_fn> m; m.reserve((size_t)function_table_count);      /* the table is not sorted */
        for (uint64_t k = 0; k < function_table_count; k++) m.emplace((uint32_t)function_table[k].addr, (tm_ppu_fn)function_table[k].func); return m; }();
    const auto p = all.find(a); return p != all.end() ? p->second : nullptr;
}
void tm_newcars_replace(uint32_t a, void (*fn)(ppu_context*))
{
    const uint32_t n = s_put_in_n.load(); if (n >= 64u) { fprintf(stderr, "[newcars] no room to replace 0x%08X\n", a); return; }
    s_put_in[n].at = a; s_put_in[n].fn = fn; s_put_in_n.store(n + 1u, std::memory_order_release); ppu_register_function(a, fn);
}

uint32_t tm_newcars_number(uint32_t vehicle) { const TmNewCar* c = tm_newcar_of(vehicle); return c ? c->type : vm_read32(vehicle + V_NUMBER); }      /* who he is, for the replays */
void tm_newcars_install(void)
{
    s_on = true; tm_newcar_balance = of_a_mod;
    const char *me = getenv("TM_NEWCAR"), *bots = getenv("TM_NEWCAR_BOTS"); if (me && *me) s_me = me; if (bots && *bots) s_bots = bots;
    /* For development: their files are only looked for with TM_NEWCARS=1. All else below stays: the lifted code
     * reads the lists of cars from the places these fill, also for the title's own 25. */
    if (const char* e = getenv("TM_NEWCARS"); e && *e == '1') find_files(s_me || s_bots);
    if (!s_files.empty()) { s_next = g_ppu_fs_override_hook; g_ppu_fs_override_hook = on_path; }
    tm_newcars_menu_start(); tm_newcars_paint_start(); tm_newcars_crew_start(); tm_newcars_sound_start(); tm_newcar_special_start();
    fflush(stderr);
}
/* The renderer knows such a picture by the bytes of the small one in the game's memory: another paint has other bytes and stays as it is. */
void tm_newcars_pictures(void)
{
    std::string all; if (const char* e = getenv("LD_MOD_TEXTURES")) all = e;
    for (const std::string& d : s_large) all += (all.empty() ? "" : "|") + d;
    if (!s_large.empty()) _putenv_s("LD_MOD_TEXTURES", all.c_str());
}
/* The rules of a design begin while the match loads, after the cars were made (src/arena.cpp, serve): their numbers once more, as the title's own are. */
void tm_newcars_rules(void)
{
    if (!s_on) return;
    balance(); for (uint32_t i = 0; i < 16u; i++) if (const TmNewCar* c = tm_newcar_of(vehicle_at(i))) newcar_rows(c->k, c->files);
}
void tm_newcars_frame(void)
{
    if (!s_on) return;
    static bool once; if (!once) { once = true; balance(); tm_newcars_sound_hook();
        for (const TmNewCar& c : s_cars) for (uint32_t i = 0; i < 32; i++) { const size_t f = strlen(c.file); if (i < 16) vm_write8(TM_NC_FILES + 0x10u * c.k + i, i < f ? (uint8_t)c.file[i] : 0);
            size_t l = 0; while (c.name[l]) l++; vm_write8(TM_NC_NAMES + 0x20u * c.k + i, i < l ? (uint8_t)c.name[i] : 0); } }
    /* Car 916 has a real row in the program, 16: "not in the menu of the quick return" (45D688; 18E844 sets it at the start) and how many of a room may have him (16 = as many as like). */
    if (tm_newcar_there(916u)) for (const auto& w : { std::pair(0x0120ACD0u, 0u), std::pair(0x015DC4D2u, 16u) }) if (vm_read8(w.first) != w.second) vm_write8(w.first, (uint8_t)w.second);
    if (s_me || s_bots) test_note();
    tm_newcar_special_frame();
}

/* ---- a car is made ---- */

/* (manager, number, place) -> 1 when there is a new one. The only place that makes cars. Ours are made as their lender with another file and another row of the tables. */
LIFTED(001D9B1C);
void tm_newcars_make(ppu_context* ctx)      /* func_001D9B1C of src/replay_world.cpp ends here */
{
    const uint32_t mgr = r(ctx, 3), n = r(ctx, 5) & 0xFFu;
    if (n > 15u) { static int said; if (said++ < 8) { fprintf(stderr, "[newcars] a car for place %u of 0..15: refused\n", n); fflush(stderr); } ctx->gpr[3] = 0; return; }      /* it would be built over other memory */
    const uint32_t want = test_choice(n, r(ctx, 4)), v = vehicle_at(vm_read8(player_at(n) + 0x124u)); const TmNewCar *is = tm_newcar(want), *has = tm_newcar_of(v);
    if (has && vm_read32(v + V_NUMBER) == has->type) vm_write32(v + V_NUMBER, has->lender);      /* 4D9058, 5AB88 below */
    const uint32_t type = is ? is->lender : want;
    if (v && is != has && type == vm_read32(v + V_NUMBER)) {      /* another car although the number is the same: the old one goes first, as the program does it with two numbers */
        if (vm_read32(v + V_STATE) != 4u) { ctx->gpr[3] = 0; return; }
        Frame f(ctx); f.call(0x001D99D0u, mgr, v); }
    if (is) { balance(); newcar_rows(is->k, is->files); s_making = (int)is->k; }
    ctx->gpr[4] = type; ORIGINAL(001D9B1C); s_making = -1;
    if (is && r(ctx, 3) == 1u) { static int said; if (said++ < 64) { fprintf(stderr, "[newcars] place %u: %s%s\n", n, is->file, is->files ? "" : " in his lender's body"); fflush(stderr); } }
}
void tm_newcars_file(ppu_context* ctx)      /* in there: the name of the archive (r4) and the row (r28 -> vehicle+0x6C) */
{
    if (s_making < 0) return;
    const TmNewCar& c = s_cars[s_making]; ctx->gpr[28] = TM_NEWCAR_FAR + c.k; if (c.files) ctx->gpr[4] = TM_NC_FILES + 0x10u * c.k;
}
/* (base, place, how, flags, number): a computer driver or a person of the story gets a car. The original knows 900..924 only. */
LIFTED(000DAB64);
void func_000DAB64(ppu_context* ctx)
{
    const uint32_t type = r(ctx, 7); if (!tm_newcar(type)) { ORIGINAL(000DAB64); return; }
    const uint32_t n = r(ctx, 4), how = r(ctx, 5), flags = r(ctx, 6), car = r(ctx, 3) + n * 0x9540u, p = player_at(n & 0xFFu);
    { Frame f(ctx); vm_write32(car + 0x950Cu, n); f.call(0x000D5DCCu, car, how); f.call(0x000D50B4u, car, 0); vm_write32(car + 0x9510u, flags ? flags : 0x47Fu); f.call(0x001D9B1Cu, CARS, type, n); f.call(0x002AF470u, p, type); }
    ctx->gpr[3] = p;
}
/* The garage of the story (in the match) and the car of a training: both compare the choice with the number in the vehicle. */
LIFTED(004D9058); LIFTED(0005AB88);
#define COMPARES(X) void func_##X(ppu_context* ctx) { uint32_t v[4] = {}; for (uint32_t i = 0; i < 4; i++) if (const uint32_t p = vm_read32(HERE + 4u * i)) v[i] = vehicle_at(vm_read8(p + 0x125u)); \
    const OwnNumber a(v[0]), b(v[1]), c(v[2]), d(v[3]); ORIGINAL(X); }
COMPARES(004D9058) COMPARES(0005AB88)

/* ---- in the match ---- */

LIFTED(001CB900);
void func_001CB900(ppu_context* ctx)      /* the health of a vehicle that starts */
{
    const uint32_t v = r(ctx, 3); ORIGINAL(001CB900); const TmNewCar* c = tm_newcar_of(v); if (!c) return;
    const uint32_t row = 4u * (c->lender - 900u) + (c->lender > 909u ? 4u : 0);      /* behind car 909 stands his trailer */
    const float his = (float)vm_read32(((int32_t)vm_read32(0x015416C8u) > 0 ? 0x00F369B4u : 0x00F36944u) + row);
    for (const uint32_t at : { 0x10u, 0x14u, 0x28u }) if (tm_float(v + at) == his) tm_float(v + at, c->health);      /* a leader has 200, whoever he is */
}
LIFTED(001C94E8);
void func_001C94E8(ppu_context* ctx)      /* a car is lost: the program counts them by number, for the limits of a room; ours would count for the lender */
{
    const uint32_t v = r(ctx, 3); const TmNewCar* c = tm_newcar_of(v); if (!c) { ORIGINAL(001C94E8); return; }
    const uint32_t i = c->lender - 900u, place = vm_read8(v + 0x4F88u) & 15u, mode = vm_read8(MODE), team = mode >= 3u && mode <= 8u ? vm_read32(player_at(place) + 0x50u) & 1u : 0;
    const uint32_t a = 0x015DC4DBu + 16u * i + place, b = 0x015DC66Bu + 2u * i + team; const uint8_t was_a = vm_read8(a), was_b = vm_read8(b);
    ORIGINAL(001C94E8); vm_write8(a, was_a); vm_write8(b, was_b);
}
LIFTED(0028D760);
void func_0028D760(ppu_context* ctx)      /* (player, name): a computer driver is called like his car */
{
    if (const TmNewCar* c = tm_newcar(vm_read32(r(ctx, 3) + P_WANT))) {
        const uint32_t name = r(ctx, 4); bool car = name - 0x00F28064u < 28u * 16u /* a guest is told the car as a row of this table (0x04), so ours lie in it (916) or behind its 25 */; for (uint32_t i = 0; i < 25 && !car; i++) car = name == vm_read32(0x00F38134u + 4u * i);
        if (car) ctx->gpr[4] = TM_NC_NAMES + 0x20u * c->k; }
    ORIGINAL(0028D760);
}
LIFTED(000C8AE8);
void tm_newcars_killed_by(ppu_context* ctx) { const uint32_t at = r(ctx, 3); const OwnNumber n(tm_float(at + 0x5Cu) > 0 ? vm_read32(at + 0x58u) : 0); ORIGINAL(000C8AE8); }      /* func_000C8AE8 of src/hud.cpp ends here. The picture beside "killed by": our own row of the table (tm_newcars_menu.cpp) */
LIFTED(001E4470);
void func_001E4470(ppu_context* ctx)      /* "killed by": a computer driver's name comes from a table of 25 */
{
    const TmNewCar* c = tm_newcar_of(vm_read32(r(ctx, 3) + 0x3CCu)); if (!c) { ORIGINAL(001E4470); return; }
    const uint32_t at = 0x00F38134u + 4u * (c->lender - 900u), was = vm_read32(at); vm_write32(at, TM_NC_NAMES + 0x20u * c->k); ORIGINAL(001E4470); vm_write32(at, was);
}
LIFTED(001ACD80);
void func_001ACD80(ppu_context* ctx)      /* (statistics, hit, who): the trophy for kills of every car. The lender's count stands at its end for this one */
{
    const uint32_t v = vm_read32(r(ctx, 4) + 8u); const TmNewCar* c = v && vm_read16(v + 4u) == 2u ? tm_newcar_of(v) : nullptr; if (!c) { ORIGINAL(001ACD80); return; }
    const Lent full(r(ctx, 3) + 0x23u + c->lender - 900u, 1, 0x32); ORIGINAL(001ACD80);
}
void tm_newcars_seconds(ppu_context* ctx) { if (tm_newcar_of(r(ctx, 31))) ctx->gpr[4] = 0x10; }      /* seconds driven by car: place 16 is nobody */
/* His name at the HUD. Each place holds the vehicle somewhere else. */
void tm_newcars_name_14AA44(ppu_context* ctx) { name_of(ctx, vm_read32(r(ctx, 31) + 0x470u)); }
void tm_newcars_name_14AB08(ppu_context* ctx) { name_of(ctx, vm_read32(r(ctx, 31) + 0x470u)); }
void tm_newcars_name_15330C(ppu_context* ctx) { name_of(ctx, r(ctx, 26)); }
void tm_newcars_name_153C98(ppu_context* ctx) { name_of(ctx, vehicle_at(vm_read8(r(ctx, 29) + 0x125u))); }
void tm_newcars_name_172AEC(ppu_context* ctx) { name_of(ctx, r(ctx, 30)); }
void tm_newcars_name_468F68(ppu_context* ctx) { name_of(ctx, r(ctx, 27)); }

/* ---- computer drivers of an offline match ---- */

LIFTED(00155098);
void func_00155098(ppu_context* ctx)      /* the next opponent, a number out of 15. 1551B4 takes the answer as a start to count from: it has its own place */
{
    const bool next = (uint32_t)ctx->lr - 0x001561E0u < 0x3A8u; ORIGINAL(00155098); if (next) if (const uint32_t t = draw(15)) ctx->gpr[3] = t;
}
/* 1551B4 counts on from the first opponent's number, so nobody comes twice. After one of ours it would start again with 901: the number that gave way to him is taken up again, and a car that is taken is passed over. */
void tm_newcars_opponent(ppu_context* ctx)
{
    static constexpr uint32_t THEIRS[] = { 901, 902, 904, 905, 908, 910, 912, 913, 914, 915, 917, 918, 919, 921 }; constexpr uint32_t N = sizeof THEIRS / sizeof *THEIRS;
    static uint32_t waits; const uint32_t game = r(ctx, 26) == 901u && waits ? waits : r(ctx, 26); uint32_t t = draw(N), i = 0; waits = t ? game : 0;
    if (!t) { t = game; while (i < N && THEIRS[i] != t) i++; if (i < N) for (uint32_t n = 0; n < N && taken(t); n++) t = THEIRS[++i % N]; }
    ctx->gpr[7] = ctx->gpr[26] = t;
}

/* ---- may this car be chosen? ---- */

LIFTED(002AA25C); LIFTED(002A1928);
void func_002AA25C(ppu_context* ctx) { if (tm_newcar(r(ctx, 4))) ctx->gpr[3] = 0; else ORIGINAL(002AA25C); }                             /* (., number): is he limited in this room? no */
void func_002A1928(ppu_context* ctx) { if (tm_newcar(900u + r(ctx, 5))) ctx->gpr[3] = 1; else ORIGINAL(002A1928); }                     /* (., place, number - 900, side): are there any left? always */
bool tm_newcars_not_here = false;
bool tm_newcars_locked(ppu_context* ctx) { const TmNewCar* c = tm_newcar(r(ctx, 3)); if (c) ctx->gpr[3] = c->files && !tm_newcars_not_here ? 0 : 1; return c != nullptr; }      /* src/dlc.cpp asks this first */      /* (number, .): is he locked? without his files he is, and in no menu */
void tm_newcars_team(ppu_context* ctx) { if (const TmNewCar* c = tm_newcar(vm_read32(r(ctx, 30) + P_WANT))) ctx->gpr[4] = c->type - 900u; }      /* sides are changed: ours stays; the original takes Death Warrant for a car it does not find */

/* "May this car stay?" of the game room (page, forced, row, pad) and of the page after a death (page, forced, row). For rows 25..27 they read the limits of other cars; row 16 has its own (tm_newcars_frame). A car they shall set themselves (forced)
 * goes by those limits, too: we set it, and they only look. Row 16 is one the game offers nobody: the count at their start (2A928C) notes "none left" for it each time, and the page they were asked by reads that next
 * (4461DC, 4AF150) and then takes no choice: it is there again when they are through. */
LIFTED(00437A14); LIFTED(004ADED4);
static void row_16_left(void) { if (tm_newcar_there(916u)) for (const uint32_t side : { 0x015DC4B0u, 0x015DC4B1u }) vm_write8(side, 1); }
void func_00437A14(ppu_context* ctx)
{
    const uint32_t page = r(ctx, 3), i = r(ctx, 5); const Lent left(0x015DC4DBu, 3, 0x10), used(0x015DC6CFu, 6, 0);
    if ((r(ctx, 4) & 0xFFu) && i < 28u && tm_newcar_there(900u + i) && vm_read32(HERE_N) <= 1u) {
        { Frame f(ctx); f.call(0x005E0DF8u, vm_read32(page + 0x810u), i); vm_write32(page + 0x1EE8u, i); f.call(0x004375F8u, page, i, ~0u); }
        if (const uint32_t p = vm_read32(HERE); p && vm_read32(p + P_WANT) == 900u + i) ctx->gpr[4] = 0; }
    ORIGINAL(00437A14); row_16_left();
}
void func_004ADED4(ppu_context* ctx)
{
    const uint32_t page = r(ctx, 3), i = r(ctx, 5); const Lent left(0x015DC4DBu, 3, 0x10), used(0x015DC6CFu, 6, 0);
    if ((r(ctx, 4) & 0xFFu) && i < 28u && tm_newcar_there(900u + i)) {
        uint32_t here; { Frame f(ctx); here = f.call(vm_read32(vm_read32(vm_read32(page) + 0x60u)), page); f.call(0x005E0DF8u, vm_read32(page + 0x100u), i); f.call(0x004ADBA8u, page, i); }
        if (const uint32_t p = here < 4u ? vm_read32(HERE + 4u * here) : 0; p && vm_read32(p + P_WANT) == 900u + i) ctx->gpr[4] = 0; }
    ORIGINAL(004ADED4); row_16_left();
}
#endif
