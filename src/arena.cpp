/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* A design of the launcher's Arena Designer: how a map looks (sun, shade, fog, sky, brightness) and the numbers of the match.
 *
 * TM_ARENA=<name>: arenas\<name>.arena beside the exe, lines of key=value, # for a comment. Keys and limits: LOOK and RULES
 * below, percentages of the map's or the title's own value, so one design fits every map; map= names the one it is for (any: all).
 * A design holds nothing of the game. Nothing of the player's files is changed either:
 *   - levels/<map>.ltn is plain text ("value // Name", also mplevels/<map>4p.ltn for split screen). The title is given a changed
 *     copy, made on this PC when the map loads (arenas\made\);
 *   - the title files its ~1,220 tuning numbers by name, most when it starts, the vehicles' when a match loads (func_001147CC int, 00114800 float, 00114834 byte: registry,
 *     name, where, default). They are set when a map of the design loads and put back when another one does.
 *   - objects, pick-ups and start places of a map (move=, pickup=, start=; arena_map.h) are changed in copies of levels/<map>.psarc and
 *     pts/<map>.pkp, .pts, made when the map is asked for and kept in arenas\made\ until another design is used. Only for a design
 *     of one map, and not in split screen (it has files of its own) or a network game (everybody needs the same map).
 * Designs of one map also stand in the game itself: MAP SELECT of a challenge goes from a map to the player's designs of it, each under its
 * name, before the next map (TM_ARENA_LIST=0: not). The one chosen there is used instead of TM_ARENA until the player leaves that menu.
 * challenge=<id>: the design is one of the launcher's challenges with goals; records.cpp writes the id behind the result.
 * TM_MOOD=<name>|random: one of the looks in k_moods for every match, unless the design in use has a look of its own; random
 * takes another one for each match. The same looks are in launcher/ui/arena.js (launcher/tests/test_goals.js compares them).
 * TM_TUNE_LIST=<file>: writes all of these numbers down. */
#if defined(TM_TITLE_BCES01400)
#include "ppu_recomp.h"
extern "C" int tm_network_match(void);      /* menu_mouse.cpp: with players on other machines */
extern "C" int tm_story_match(void);        /* ... of the story: it is played on the maps as they are */
#include "arena_map.h"
#include "mods.h"
#include "replay_world.h"
#include <math.h>
#include <mutex>
#include <set>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <random>
#include <stdexcept>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "editor.h"

extern "C" const char* (*g_ppu_fs_override_hook)(const char* guest_path);     /* ppu_fs.cpp */
void func_001147CC_lifted(ppu_context* ctx); void func_00114800_lifted(ppu_context* ctx); void func_00114834_lifted(ppu_context* ctx);

namespace {
struct Knob { const char* key; double low, high; bool set; double v; };
enum { SUN_HEIGHT, SUN_TURN, SUN, SHADE, FOG, SKY, BRIGHT, LOOKS };
Knob s_look[LOOKS] = { { "sun_height", 3, 90 }, { "sun_turn", -180, 180 }, { "sun", 0, 400 }, { "shade", 5, 400 }, { "fog", 0, 1000 }, { "sky", 0, 400 }, { "bright", 20, 250 } };
enum { HEALTH, DAMAGE, RAM, SPEED, TURBO, JUMP, SPECIAL, PICKUPS, RULES };
Knob s_rule[RULES] = { { "health", 5, 500 }, { "damage", 0, 500 }, { "ram", 0, 500 }, { "speed", 50, 200 }, { "turbo", 25, 1000 }, { "jump", 25, 300 }, { "special", 5, 400 }, { "pickups", 5, 400 } };
enum { SUN_COLOUR, SHADE_COLOUR, FOG_COLOUR, SKY_COLOUR, COLOURS };
struct Colour { const char* key; bool set; double c[3]; } s_colour[COLOURS] = { { "sun_colour" }, { "shade_colour" }, { "fog_colour" }, { "sky_colour" } };

const struct { const char* name; const char* look; } k_moods[] = {
    { "Night", "sun=14;sun_colour=#6d82b8;shade=22;shade_colour=#8d9bd0;fog_colour=#4b5f98;sky=9;sky_colour=#7c8cc0;bright=40" },
    { "Sunset", "sun_height=7;sun=120;sun_colour=#ff8a3c;shade=75;shade_colour=#c89ab0;fog=160;fog_colour=#f0a070;sky=75;sky_colour=#ffb080" },
    { "Thick fog", "sun=25;sun_colour=#d8dde2;shade=110;shade_colour=#c8d0d8;fog=700;fog_colour=#b8c0c8;sky=60;sky_colour=#c4ccd4;bright=80" },
    { "Winter morning", "sun_height=14;sun=80;sun_colour=#ffe8d0;shade=130;shade_colour=#a8c4f0;fog=200;fog_colour=#b4cdf0;sky=90;sky_colour=#c0d8ff;bright=105" },
    { "Blood moon", "sun=25;sun_colour=#ff4030;shade=28;shade_colour=#a86878;fog=180;fog_colour=#7a1c18;sky=14;sky_colour=#e05048;bright=50" },
    { "Toxic", "sun=60;sun_colour=#c8e070;shade=80;shade_colour=#a0c080;fog=350;fog_colour=#8cb040;sky=50;sky_colour=#a8cc60;bright=85" },
};
constexpr int MOODS = sizeof k_moods / sizeof *k_moods;
int s_asked = -2, s_mood = -2 /* none asked for */, s_now = -1 /* the one of this match, -1: the map's own look */;
std::string s_challenge, s_text /* the lines of the design, ; between them */; bool s_reading;

std::string s_dir, s_map = "any";
const char* (*s_next)(const char*);
struct Var { uint32_t at; int type /* 0 int, 1 float, 2 byte */, rule; uint32_t own, title; };
std::vector<arena_map::Edit> s_edit; std::string s_edit_text;      /* the design's changes to its map */
std::vector<Var> s_vars; bool s_on, s_design, s_net /* a network game: the title's own numbers */, s_listed /* designs can be chosen in the game */; bool s_foreign /* they came from a mod */; std::string s_last /* the map whose files came last */, s_used /* the design in use */; std::mutex s_lock; std::set<std::string> s_made;

bool ends(const char* s, const char* e) { const size_t a = strlen(s), b = strlen(e); return a >= b && !strcmp(s + a - b, e); }
int rule_of(const char* n)
{
    if (strstr(n, "_INITIAL_HEALTH") || strstr(n, "_INTIAL_HEALTH")) return HEALTH;      /* (the title's own slip) */
    if (!strncmp(n, "RamDamage ", 10)) return RAM;
    if (strstr(n, "_DAMAGE")) return DAMAGE;
    if (ends(n, " - MaxSpeedMPH") || ends(n, " - Acceleration")) return SPEED;
    if (!strcmp(n, "GlobalTurboDepleteSecs")) return TURBO;
    if (ends(n, " - HopStrength")) return JUMP;
    if (ends(n, " - SpecialRegenTime")) return SPECIAL;
    if (ends(n, "PickupRegenTime") || !strcmp(n, "GlobalHealthMinRegenSecs") || !strcmp(n, "GlobalHealthMaxRegenSecs")) return PICKUPS;
    return -1;
}
void put(const Var& a, bool on)
{
    uint32_t v = s_net ? a.title : a.own; const bool changed = a.rule >= 0 && s_rule[a.rule].set; const double by = changed ? s_rule[a.rule].v / 100 : 1; on &= changed;      /* own: the title's value, or a mod's */
    if (on && a.type == 1) { float f; memcpy(&f, &v, 4); f = (float)(f * by); memcpy(&v, &f, 4); }
    else if (on && a.own) { const double x = floor((int32_t)v * by + .5), low = by > 0 ? 1 : 0; v = (uint32_t)(int32_t)(x < low ? low : a.type == 2 && x > 255 ? 255 : x); }
    if (a.type == 2) vm_write8(a.at, (uint8_t)v); else vm_write32(a.at, v);
}
void filed(ppu_context* ctx, int type)
{
    char nm[256]; uint32_t k = 0; const uint32_t p = (uint32_t)ctx->gpr[4], at = (uint32_t)ctx->gpr[5];
    for (; p && k < 255; k++) if (!(nm[k] = (char)vm_read8(p + k))) break;
    nm[k] = 0;
    float f = (float)ctx->fpr[1]; uint32_t own = (uint32_t)ctx->gpr[6]; if (type == 1) memcpy(&own, &f, 4); else if (type == 2) own &= 255;
    const uint32_t title = own;
    static const char* const list = getenv("TM_TUNE_LIST");
    if (list && *list) { static FILE* const o = fopen(list, "wb"); if (o) { fprintf(o, "%s,%d,%.9g,%08X\n", nm, type, type == 1 ? f : (double)(int32_t)own, at); fflush(o); } }
    const int r = rule_of(nm); double x; const bool mod = tm_mods_number(nm, &x); if (!at || (!mod && (r < 0 || (!s_rule[r].set && !s_listed)))) return;
    if (mod) { f = (float)x; if (type == 1) memcpy(&own, &f, 4); else own = type == 2 ? (uint32_t)(x < 0 ? 0 : x > 255 ? 255 : x) : (uint32_t)(int32_t)x; }
    std::lock_guard<std::mutex> l(s_lock);
    for (const Var& a : s_vars) if (a.at == at) return;      /* filed again, perhaps with our value as its default */
    s_vars.push_back({ at, type, r, own, title }); if (s_on || mod) put(s_vars.back(), s_on);      /* some are filed while a match loads, just before the vehicles copy them */
}
void rules(bool on)
{
    std::lock_guard<std::mutex> l(s_lock); for (const Var& a : s_vars) put(a, on);
    if (on != s_on && !s_vars.empty()) fprintf(stderr, "[arena] rules %s\n", on ? "of the design" : "as they were");
    s_on = on;
}

/* ---- the look ---- */
double light(const double* c) { return .2126 * c[0] + .7152 * c[1] + .0722 * c[2]; }
struct Ltn {
    std::vector<std::string> line;
    std::string* find(const char* name, size_t* len)      /* the first line of that name, and how long its value is */
    {
        for (auto& l : line) { const size_t c = l.find("//"); if (c == std::string::npos) continue;
            size_t a = c + 2, e = l.size(); while (a < e && l[a] == ' ') a++; while (e > a && isspace((unsigned char)l[e - 1])) e--;
            if (!l.compare(a, e - a, name)) { *len = c; return &l; } }
        return nullptr;
    }
    int get(const char* name, double* v) { size_t c; const std::string* l = find(name, &c); return l ? sscanf(l->c_str(), "%lf , %lf , %lf , %lf", v, v + 1, v + 2, v + 3) : 0; }
    void put(const char* name, const double* v, int n)
    {
        size_t c; std::string* l = find(name, &c); if (!l) return;
        std::string t; for (int i = 0; i < n; i++) { char b[40]; snprintf(b, sizeof b, "%s%.6f", i ? ", " : "", v[i]); t += b; }
        if (t.size() < c) t.resize(c, ' '); else t += ' ';
        *l = t + l->substr(c);
    }
    void number(const char* name, double by) { double v[4]; if (get(name, v) == 1) { v[0] *= by; put(name, v, 1); } }
    /* Brightness in percent of the map's own; a colour replaces the tint and leaves the brightness. */
    void colour(const char* name, const Knob* k, const Colour& c)
    {
        double v[4] = {}; const int n = get(name, v); if (n < 3) return;
        const double by = k && k->set ? k->v / 100 : 1, own = light(v), tint = light(c.c);
        for (int i = 0; i < 3; i++) v[i] = by * (c.set && tint > 0 ? c.c[i] * own / tint : v[i]);
        put(name, v, n);
    }
};
void look(Ltn& f)
{
    double inc[4], turn[4];
    if ((s_look[SUN_HEIGHT].set || s_look[SUN_TURN].set) && f.get("Sunlight Inclination", inc) == 1 && f.get("Sunlight Orientation", turn) == 1) {
        if (s_look[SUN_HEIGHT].set) inc[0] = s_look[SUN_HEIGHT].v;
        if (s_look[SUN_TURN].set) turn[0] = s_look[SUN_TURN].v;
        const double r = 3.14159265358979 / 180, ci = cos(inc[0] * r), d[3] = { -ci * cos(turn[0] * r), ci * sin(turn[0] * r), -sin(inc[0] * r) };   /* as in all 13 of the title's files */
        f.put("Sunlight Inclination", inc, 1); f.put("Sunlight Orientation", turn, 1); f.put("Sun Dir", d, 3);
    }
    f.colour("Sun Color", &s_look[SUN], s_colour[SUN_COLOUR]);
    f.colour("Ambient Color(up)", &s_look[SHADE], s_colour[SHADE_COLOUR]); f.colour("Ambient Color(dn)", &s_look[SHADE], s_colour[SHADE_COLOUR]);
    f.colour("Fog Color", nullptr, s_colour[FOG_COLOUR]); f.colour("Cloud Color", &s_look[SKY], s_colour[SKY_COLOUR]);
    if (s_look[FOG].set) {      /* thicker fog also stands higher, or it only fills the hollows */
        double top[4]; f.number("Fog Density", s_look[FOG].v / 100);
        if (s_look[FOG].v > 100 && f.get("Fog Height Control", top) == 2) { const double up = fmin(3000, (s_look[FOG].v - 100) * 8); top[0] += up; top[1] += up; f.put("Fog Height Control", top, 2); }
    }
    if (s_look[BRIGHT].set) { const double b = s_look[BRIGHT].v / 100; f.number("Dynamic Exposure Target Luminance", b); if (b < 1) { f.number("Maximum Dynamic Exposure", b); f.number("Minimum Dynamic Exposure", b); } }
}

/* The design's own copy of an archive or of a list of points, made the first time; nullptr: the player's file as it is. */
const char* changed_map(const char* guest)
{
    using namespace arena_map; const std::string file = strrchr(guest, '/') + 1, map = file.substr(0, file.rfind('.')); const char* const root = getenv("PS3_VFS_ROOT");
    const int kind = ends(guest, ".pkp") ? PICKUP : ends(guest, ".pts") ? START : MOVE;
    if (map != s_map || !root || std::none_of(s_edit.begin(), s_edit.end(), [&](const Edit& e) { return e.kind == kind; })) return nullptr;
    if (tm_network_match() || tm_story_match()) { static DWORD said; if (const DWORD now = GetTickCount(); !said || now - said > 20000) said = now | 1, fprintf(stderr, "[arena] %s stays as it is: %s\n", file.c_str(), tm_story_match() ? "the story" : "a network game"); return nullptr; }
    static std::mutex one; std::lock_guard<std::mutex> l(one); static std::set<std::string> made, failed;
    uint64_t h = 1469598103934665603ull; for (char c : "3" + s_edit_text) h = (h ^ (uint8_t)c) * 1099511628211ull;      /* 3: raised when the same lines come to make another file */
    char id[24]; snprintf(id, sizeof id, "_%016llx", (unsigned long long)h); const std::string dir = s_dir + "made\\", out = dir + "map_" + map + id + file.substr(file.rfind('.'));
    if (auto it = made.find(out); it != made.end()) return it->c_str();
    if (failed.count(out)) return nullptr;
    try {
        namespace fs = std::filesystem; std::error_code ec; fs::create_directories(dir, ec); const std::string usr = std::string(root) + "/PS3_GAME/USRDIR"; const DWORD t = GetTickCount();
        /* held open: another copy of the game with another design must not delete it, nor make it again */
        auto hold = [&] { const HANDLE f = CreateFileA(out.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr); return f != INVALID_HANDLE_VALUE; };
        const bool had = hold();
        if (!had) {
            std::vector<fs::path> old; for (auto& f : fs::directory_iterator(dir, ec)) { const std::string n = f.path().filename().string(); if (!n.compare(0, 4, "map_") && n.find(id) == std::string::npos) old.push_back(f.path()); }
            for (auto& f : old) fs::remove(f, ec);      /* up to 300 MB each: only the design in use is kept */
            const std::string mine = out + "." + std::to_string(GetCurrentProcessId()); if (kind == MOVE) make_level(usr, map, s_edit, mine); else make_points(usr, map, kind, s_edit, mine);
            /* the title keeps blocks of its files in a cache and takes them again when the file's date is the same: a date for each design */
            fs::last_write_time(mine, fs::file_time_type(std::chrono::seconds(12622780800ll + (long long)(h % 300000000))));
            fs::rename(mine, out, ec); if (ec) fs::remove(mine, ec);      /* there already: another copy with the same design was faster */
            if (!hold()) throw std::runtime_error("its changed copy cannot be opened"); }
        fprintf(stderr, "[arena] %s: changed by the design%s, %lu ms\n", file.c_str(), had ? " (made before)" : "", GetTickCount() - t); return made.insert(out).first->c_str();
    } catch (const std::exception& e) { fprintf(stderr, "[arena] %s stays as it is: %s\n", file.c_str(), e.what()); failed.insert(out); return nullptr; }
}
}
namespace {
const char* serve(const char* guest)
{
    const char* other = s_next ? s_next(guest) : nullptr; const bool ltn = ends(guest, ".ltn"); if (strstr(guest, "/USRDIR/levels/") && ends(guest, ".psarc")) s_foreign = other != nullptr;
    if (!s_edit.empty() && !other && (strstr(guest, "/USRDIR/levels/") && ends(guest, ".psarc") || strstr(guest, "/USRDIR/pts/") && (ends(guest, ".pkp") || ends(guest, ".pts")))) other = changed_map(guest);      /* a mod's file is left alone: the ids are those of the title's */
    if (!strstr(guest, "levels/") || (!ltn && !ends(guest, ".psarc"))) return other;
    std::string file = strrchr(guest, '/') + 1, map = file.substr(0, file.rfind('.'));
    if (ends(map.c_str(), "4p")) { map.resize(map.size() - 2); map = map == "sub" ? "suburbs" : map == "can" ? "canals" : map == "roof" ? "rooftops" : map; }
    const bool ours = s_map == "any" || s_map == map;
    bool fresh; { std::lock_guard<std::mutex> l(s_lock); fresh = s_last != map; s_last = map; }
    const bool story = tm_story_match() != 0, net = story || tm_network_match() != 0;      /* everybody plays by the title's own numbers there */
    if (net && (ours || !s_vars.empty())) { static bool said; if (!said) fprintf(stderr, "[arena] rules off: %s\n", story ? "the story" : "a network game"); said = true; }
    if (fresh || s_net != net || s_on != (ours && !net)) { { std::lock_guard<std::mutex> l(s_lock); s_net = net; } rules(ours && !net); }      /* the archive comes before the .ltn, and the vehicles are made in between */
    if (other || !ltn || (s_mood == -2 && (!ours || !s_design || story))) return other;
    const char* rel = strstr(guest, "PS3_GAME/"); const char* root = getenv("PS3_VFS_ROOT"); if (!rel || !root) return nullptr;
    std::lock_guard<std::mutex> l(s_lock);
    if (s_mood != -2 && s_now < 0) return nullptr;
    const std::string out = s_dir + "made\\" + (s_mood != -2 ? "mood" + std::to_string(s_now) + "_" : s_listed ? "look" + std::to_string(std::hash<std::string>{}(s_text) % 100000000) + "_" : "") + (strstr(guest, "mplevels/") ? "mp_" : "") + file; auto it = s_made.find(out);
    if (it == s_made.end()) {
        FILE* f = fopen((std::string(root) + "/" + rel).c_str(), "rb"); if (!f) return nullptr;
        Ltn t; char b[1024]; while (fgets(b, sizeof b, f)) t.line.emplace_back(b); fclose(f);
        look(t);
        CreateDirectoryA(s_dir.c_str(), nullptr); CreateDirectoryA((s_dir + "made").c_str(), nullptr); f = fopen(out.c_str(), "wb"); if (!f) return nullptr;
        bool ok = true; for (auto& x : t.line) ok &= fwrite(x.data(), 1, x.size(), f) == x.size();
        if (fclose(f) || !ok) return nullptr;
        fprintf(stderr, "[arena] %s: the look of %s\n", file.c_str(), s_mood != -2 ? k_moods[s_now].name : "the design"); it = s_made.insert(out).first;
    }
    return it->c_str();
}

void take(char* b)
{
        b[strcspn(b, "\r\n")] = 0; char* v = strchr(b, '='); if (*b == '#' || !v) return;
        if (s_reading && strncmp(b, "challenge=", 10) && !strchr(b, ';') && s_text.size() + strlen(b) < 14000) s_text += (s_text.empty() ? "" : ";") + std::string(b);
        *v++ = 0;
        if (!strcmp(b, "challenge") && strlen(v) < 32 && strspn(v, "abcdefghijklmnopqrstuvwxyz0123456789-") == strlen(v)) s_challenge = v;
        if (!strcmp(b, "map")) s_map = v;
        for (int k = 0; k < arena_map::KINDS; k++) if (!strcmp(b, arena_map::KEYS[k])) {
            if (arena_map::parse(k, v, s_edit)) s_edit_text += std::string(b) + "=" + v + ";"; else fprintf(stderr, "[arena] the line %s= is damaged and left out\n", b); return; }
        for (auto* set : { s_look, s_rule }) for (int i = 0; i < (set == s_look ? LOOKS : (int)RULES); i++) if (!strcmp(b, set[i].key)) {
            char* e; const double x = strtod(v, &e); if (e == v || !(x == x)) continue;
            set[i].set = true; set[i].v = x < set[i].low ? set[i].low : x > set[i].high ? set[i].high : x; }
        unsigned c; if (strlen(v) == 7 && sscanf(v, "#%6x", &c) == 1) for (auto& k : s_colour) if (!strcmp(b, k.key)) {
            k.set = true; for (int i = 0; i < 3; i++) k.c[i] = pow((c >> (16 - 8 * i) & 255) / 255.0, 2.2); }
}
void read(FILE* f) { static char b[8192]; s_reading = true; while (fgets(b, sizeof b, f)) take(b); s_reading = false; }
/* The look for the next match. */
void next_mood()
{
    std::lock_guard<std::mutex> l(s_lock); if (s_mood == -2) return;
    if (s_mood >= 0) s_now = s_mood;
    else { static std::mt19937 dice{ std::random_device{}() }; const int was = s_now; do s_now = (int)(dice() % (MOODS + 1)) - 1; while (s_now == was); }
    for (auto& k : s_look) k.set = false;
    for (auto& k : s_colour) k.set = false;
    if (s_now >= 0) { char b[512]; snprintf(b, sizeof b, "%s", k_moods[s_now].look); for (char* p = b; p;) { char* e = strchr(p, ';'); if (e) *e++ = 0; take(p); p = e; } }
    fprintf(stderr, "[arena] mood of this match: %s\n", s_now >= 0 ? k_moods[s_now].name : "the map's own");
}

/* ---- the player's designs in the game's own map selection ---- */
constexpr const char* MAPS[9] = { "", "city", "canals", "chase", "times", "arena", "suburbs", "park", "rooftops" };      /* by the title's own number */
constexpr uint32_t NAMES = 0x00F2F3A0u /* the texts of the maps' names, by number, kept after the first look-up (func_0013FC14) */, TEXTS = 0x5FFF2000u /* unused by the title, behind those of chat.cpp */;
std::vector<std::string> s_of[9]; std::string s_first /* TM_ARENA */; int s_at, s_pick; bool s_open; uint32_t s_named, s_own_name;
/* Another design, or none (""), from now on. No map is being loaded: the menu is open. */
void use(const std::string& name)
{
    if (name == s_used) return;
    rules(false); std::lock_guard<std::mutex> l(s_lock); s_used = name; s_last.clear(); s_design = false; s_map = "any"; s_challenge.clear(); s_text.clear(); s_edit.clear(); s_edit_text.clear();
    for (auto* set : { s_look, s_rule }) for (int i = 0; i < (set == s_look ? (int)LOOKS : (int)RULES); i++) set[i].set = false;
    for (auto& k : s_colour) k.set = false;
    if (!name.empty()) { if (FILE* f = fopen((s_dir + name + ".arena").c_str(), "rb")) { read(f); fclose(f); s_design = true; } else fprintf(stderr, "[arena] no design \"%s\"\n", name.c_str()); }
    bool own = false; for (const auto& k : s_look) own |= k.set;
    for (const auto& k : s_colour) own |= k.set;
    s_mood = own ? -2 : s_asked; fprintf(stderr, "[arena] now: %s\n", name.empty() ? "the maps as they are" : name.c_str());
}
/* The title shows this name for the map, on every page, or its own again (""). */
void name_it(uint32_t map, const std::string& name)
{
    if (s_named) vm_write32(NAMES + 4 * s_named, s_own_name); s_named = 0; if (name.empty()) return;
    int n = MultiByteToWideChar(CP_ACP, 0, name.c_str(), (int)name.size(), nullptr, 0); std::wstring w(n, 0); MultiByteToWideChar(CP_ACP, 0, name.c_str(), (int)name.size(), w.data(), n);
    if (w.size() > 26) w = w.substr(0, 24) + L"..";
    static uint32_t slot; const uint32_t t = TEXTS + (slot++ & 63) * 128;      /* a new place each time: the page may still show the last one */
    for (uint32_t i = 0; i <= w.size(); i++) vm_write16(t + 2 * i, i < w.size() ? (uint16_t)w[i] : 0);
    s_named = map; s_own_name = vm_read32(NAMES + 4 * map); vm_write32(NAMES + 4 * map, t);
}
void list_designs()
{
    namespace fs = std::filesystem; std::error_code ec; const char* const e = getenv("TM_ARENA_LIST"); if (e && *e == '0') return;
    std::vector<std::string> names; std::string of_first;
    for (auto& f : fs::directory_iterator(s_dir, ec)) if (f.path().extension() == L".arena") try { names.push_back(f.path().stem().string()); } catch (...) {}
    std::sort(names.begin(), names.end(), [](const std::string& a, const std::string& b) { return _stricmp(a.c_str(), b.c_str()) < 0; });
    for (const std::string& name : names) {
        FILE* f = fopen((s_dir + name + ".arena").c_str(), "rb"); if (!f) continue;
        static char b[8192]; std::string map; while (fgets(b, sizeof b, f)) if (!strncmp(b, "map=", 4)) { b[strcspn(b, "\r\n")] = 0; map = b + 4; } fclose(f);
        if (name == s_first) of_first = map;
        for (int i = 1; i <= 8; i++) if (map == MAPS[i]) { s_listed = true; if (name != s_first) s_of[i].push_back(name); } }
    const bool everywhere = !s_first.empty() && std::none_of(MAPS + 1, MAPS + 9, [&](const char* m) { return of_first == m; });
    for (int i = 1; i <= 8; i++) { s_of[i].insert(s_of[i].begin(), everywhere ? s_first : ""); if (of_first == MAPS[i]) s_of[i].insert(s_of[i].begin(), s_first); }      /* the one chosen in the launcher, the map as it is, the others */
}
}   // namespace

/* menu_mouse.cpp, on the title's thread: the page "GameSetup_1P" (func_003E2AB8) has read the buttons and is about to show itself; 0: another page is open, ~0: one that leads to other games. */
extern "C" void tm_arena_setup(uint32_t page)
{
    if (!s_listed || world_opening()) return;
    if (!page || page == ~0u) { s_open = false; if (page && s_at) { name_it(0, ""); s_at = 0; use(s_first); } return; }
    const uint32_t sel = vm_read32(page + 0x1FC); if (sel < 0x10000 || sel >= 0x50000000) return;
    const int now = vm_read8(sel + 0x30); if (now < 1 || now > 8) return;
    int at = now, pick = 0;
    if (at == s_at) { if (s_open) return; pick = s_pick; }      /* back from another page: as it was */
    else if (s_open && s_at && at == s_at % 8 + 1 && s_pick + 1 < (int)s_of[s_at].size()) { at = s_at; pick = s_pick + 1; }
    else if (s_open && s_at && at == (s_at + 6) % 8 + 1 && s_pick > 0) { at = s_at; pick = s_pick - 1; }
    s_open = true; s_at = at; s_pick = pick; const std::string& name = s_of[at][pick]; use(name); name_it(at, name == s_first && s_map == "any" ? "" : name);
    if (at != now) vm_write8(sel + 0x30, (uint8_t)at);
}

/* ---- the editor in the game (editor.cpp) ---- */
bool arena_edit_now(std::string& map, std::vector<arena_map::Edit>& all, std::string& name, std::string& why)
{
    std::lock_guard<std::mutex> l(s_lock); map = s_last; all.clear(); name.clear();
    if (std::none_of(MAPS + 1, MAPS + 9, [&](const char* m) { return map == m; })) { why = "not one of the eight maps: " + map; return false; }
    if (tm_network_match()) { why = "a network game"; return false; } if (tm_story_match()) { why = "the story"; return false; } if (s_foreign) { why = "a mod has changed this map"; return false; }
    if (s_design && s_map == map) { all = s_edit; name = s_used; } return true;
}
std::string arena_edit_save(const std::string& map, const std::vector<arena_map::Edit>& all)
{
    namespace fs = std::filesystem; static const char* const TITLES[9] = { "", "Diesel City", "Watkyn's Harbor", "Diablo Pass", "Metro Square", "Black Rock Stadium", "Sunsprings", "Thrills and Spills Park", "Skyline" };
    const int at = (int)(std::find_if(MAPS + 1, MAPS + 9, [&](const char* m) { return map == m; }) - MAPS); if (at > 8) return "";
    const bool had = s_design && !s_used.empty(), same = had && s_map == map; std::string name = same ? s_used : "", lines; std::error_code ec; fs::create_directories(s_dir, ec);
    if (had) if (FILE* f = fopen((s_dir + s_used + ".arena").c_str(), "rb")) { static char b[8192]; while (fgets(b, sizeof b, f)) { b[strcspn(b, "\r\n")] = 0; const std::string k(b, strcspn(b, "=")); if (*b && k != "map" && k != "challenge" && k != "move" && k != "pickup" && k != "start") lines += std::string(b) + "\n"; } fclose(f); }      /* its light and its rules stay; a challenge with another map is none */
    for (int i = 1; name.empty(); i++) { const std::string n = std::string("My ") + TITLES[at] + (i > 1 ? " " + std::to_string(i) : ""); if (!fs::exists(s_dir + n + ".arena", ec)) name = n; }
    lines += "map=" + map + "\n"; for (int k = 0; k < arena_map::KINDS; k++) if (const std::string t = arena_map::text(k, all); !t.empty()) lines += std::string(arena_map::KEYS[k]) + "=" + t + "\n";
    const std::string file = s_dir + name + ".arena", part = file + ".part"; FILE* f = fopen(part.c_str(), "wb"); if (!f) return ""; bool ok = fwrite(lines.data(), 1, lines.size(), f) == lines.size(); ok &= !fclose(f); if (ok) fs::rename(part, file, ec); if (!ok || ec) { fs::remove(part, ec); return ""; }
    s_used = "\1"; use(name); { std::lock_guard<std::mutex> l(s_lock); s_last = map; }
    if (s_listed) { auto& of = s_of[at]; auto it = std::find(of.begin(), of.end(), name); if (it == of.end()) it = of.insert(of.end(), name); if (s_at == at) { s_pick = (int)(it - of.begin()); name_it(at, name); } }
    return name;
}

void func_001147CC(ppu_context* ctx) { filed(ctx, 0); func_001147CC_lifted(ctx); }
void func_00114800(ppu_context* ctx) { filed(ctx, 1); func_00114800_lifted(ctx); }
void func_00114834(ppu_context* ctx) { filed(ctx, 2); func_00114834_lifted(ctx); }

/* Free roam (free_roam.cpp) asks for a mood for the match that loads, whatever is set otherwise; -1: as it was before. */
extern "C" void tm_arena_roam(int mood)
{
    static bool held; static int was; static decltype(s_look) look; static decltype(s_colour) colour; std::lock_guard<std::mutex> l(s_lock);
    if (held) { held = false; s_mood = was; memcpy(s_look, look, sizeof look); memcpy(s_colour, colour, sizeof colour); }
    if (mood < 0 || mood >= MOODS) return;
    held = true; was = s_mood; memcpy(look, s_look, sizeof look); memcpy(colour, s_colour, sizeof colour); s_mood = mood;
}
extern "C" void tm_arena_load(void) { next_mood(); editor_loaded(); }      /* a match is loaded (hle_extra.cpp) */
/* The challenge whose rules are in force on this map, or "". */
extern "C" int tm_arena_rules(void) { std::lock_guard<std::mutex> l(s_lock); if (!s_on) return 0; for (const Knob& k : s_rule) if (k.set) return 1; return 0; }      /* other numbers than the title's own are in force */
extern "C" const char* tm_arena_challenge(void) { std::lock_guard<std::mutex> l(s_lock); return s_on && s_design ? s_challenge.c_str() : ""; }

/* What this match looks like and goes by, for its replay: mood=<name>, or the design's lines with ; between them, or "". */
std::string tm_arena_look() { std::lock_guard<std::mutex> l(s_lock); return s_mood != -2 ? s_now >= 0 ? std::string("mood=") + k_moods[s_now].name : "" : s_on && s_design ? s_text : ""; }

/* From main(), after tm_key_prompts_init: both use the same hook. */
extern "C" void tm_arena_init(void)
{
    tm_mods_init(); bool hooked = tm_mods_numbers(); if (hooked) { s_next = g_ppu_fs_override_hook; g_ppu_fs_override_hook = serve; }      /* numbers of a mod are set when a map loads, too */
    const bool replay = world_opening(); std::string look_of = replay ? world_look() : ""; const bool of_mood = !look_of.compare(0, 5, "mood=");      /* a replay looks as its match did */
    const char* mood = replay ? of_mood ? look_of.c_str() + 5 : nullptr : getenv("TM_MOOD"); const char* e = replay ? !of_mood && !look_of.empty() ? "of the replay" : nullptr : getenv("TM_ARENA"); const bool design = e && *e;
    if (design && strpbrk(e, "\\/:") || design && strstr(e, "..")) { fprintf(stderr, "[arena] TM_ARENA is a name, not a path\n"); return; }
    char exe[MAX_PATH]; const DWORD n = GetModuleFileNameA(nullptr, exe, sizeof exe); if (!n || n >= sizeof exe) return;
    s_dir.assign(exe, n); s_dir.resize(s_dir.rfind('\\') + 1); s_dir += "arenas\\";
    if (!replay) { if (design) s_first = e; list_designs(); }
    if (design) {
        if (replay) { s_reading = true; for (char* p = look_of.data(); p;) { char* n = strchr(p, ';'); if (n) *n++ = 0; take(p); p = n; } s_reading = false; s_design = true; fprintf(stderr, "[arena] the design of the replay, map: %s\n", s_map.c_str()); }
        else if (FILE* f = fopen((s_dir + e + ".arena").c_str(), "rb")) { read(f); fclose(f); s_design = true; s_used = e; fprintf(stderr, "[arena] design \"%s\", map: %s\n", e, s_map.c_str()); }
        else fprintf(stderr, "[arena] no design \"%s\"\n", e);
    }
    bool own = false; for (const auto& k : s_look) own |= k.set;
    for (const auto& k : s_colour) own |= k.set;
    if (mood && *mood) { if (!strcmp(mood, "random")) s_asked = -1; else for (int i = 0; i < MOODS; i++) if (!strcmp(mood, k_moods[i].name)) s_asked = i; }
    if (!own) s_mood = s_asked;
    next_mood();      /* the hook is there in any case: the editor (editor.cpp) asks which map is loaded */
    if (!hooked) { s_next = g_ppu_fs_override_hook; g_ppu_fs_override_hook = serve; }
}
#else
extern "C" void tm_arena_init(void) {}
#endif
