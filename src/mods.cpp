/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Mods. TM_MODS=<name>|<name>: folders in mods\ beside the exe; the first one wins what two of them change. In a mod's folder:
 *   files\<path under USRDIR>   in the place of the game's file, for example files\cars\axel\axl_prot.rtt or a whole .psarc
 *   balance.csv                 NAME,VALUE a line: the title's own numbers (TM_TUNE_LIST=<file> writes all of them down)
 *   textures\<name>.dds         a picture in the place of a texture; the names and the format are those of the HD pack (hd\pack, rsx_hd.h)
 *   mod.json                    name, author, version, description, for the launcher only
 * The player's own files are never written to. A mod made for the US release with its update may not fit the UK one. */
#include <ctype.h>
#include <filesystem>
#include <map>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <unordered_map>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "mods.h"
extern "C" const char* (*g_ppu_fs_override_hook)(const char* guest_path);     /* ppu_fs.cpp */
namespace fs = std::filesystem;
namespace {
std::unordered_map<std::string, std::string> s_files;    /* path under USRDIR, small letters, / -> the mod's file */
std::map<std::string, double> s_numbers;
std::string s_pictures;                                  /* the mods' folders of pictures, a|b */
const char* (*s_next)(const char*);

std::string key_of(const char* p)
{
    std::string k; for (; *p; p++) { const char c = *p == '\\' ? '/' : (char)tolower((unsigned char)*p); if (c == '/' && (k.empty() || k.back() == '/')) continue; k += c; } return k;
}
const char* serve(const char* guest)
{
    if (const char* u = strstr(guest, "/USRDIR/")) { const auto it = s_files.find(key_of(u + 8)); if (it != s_files.end()) { static int said; if (said < 60) { said++; fprintf(stderr, "[mods] %s\n", u + 8); } return it->second.c_str(); } }
    return s_next ? s_next(guest) : nullptr;
}
void numbers(const fs::path& p)
{
    FILE* f = _wfopen(p.c_str(), L"rb"); if (!f) return; char b[512];
    while (fgets(b, sizeof b, f)) {
        b[strcspn(b, "\r\n")] = 0; char* const v = strrchr(b, ','); if (*b == '#' || !v) continue; *v = 0;
        char* e; const double x = strtod(v + 1, &e); if (e == v + 1 || !(x > -1e9 && x < 1e9)) continue;
        const char* n = b; if (!strncmp(n, "\xEF\xBB\xBF", 3)) n += 3; s_numbers.emplace(n, x); }
    fclose(f);
}
}   // namespace

bool tm_mods_number(const char* name, double* v) { const auto it = s_numbers.find(name); if (it == s_numbers.end()) return false; *v = it->second; return true; }
bool tm_mods_numbers(void) { return !s_numbers.empty(); }
/* Before tm_arena_init: a design changes the look of the file it gets from here. */
void tm_mods_init(void)
{
    const char* e = getenv("TM_MODS"); if (!e || !*e) return;
    if (const char* lan = getenv("PS3_NET_LAN"); lan && *lan) { fprintf(stderr, "[mods] off: this copy plays with others\n"); return; }
    wchar_t exe[MAX_PATH]; const DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH); if (!n || n >= MAX_PATH) return;
    const fs::path mods = fs::path(exe).parent_path() / L"mods";
    for (std::string all = e, name; !all.empty();) {
        const size_t q = all.find('|'); name = all.substr(0, q); all = q == std::string::npos ? "" : all.substr(q + 1);
        if (name.empty() || name[0] == '.' || name.find_first_of("\\/:") != std::string::npos) continue;
        std::error_code ec; const fs::path root = mods / name; if (!fs::is_directory(root, ec)) { fprintf(stderr, "[mods] %s: not there\n", name.c_str()); continue; }
        const fs::path from = root / L"files"; size_t files = 0, had = s_numbers.size();
        if (fs::is_directory(from, ec)) for (fs::recursive_directory_iterator it(from, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
            if (!it->is_regular_file(ec)) continue;
            try { files += s_files.emplace(key_of(it->path().lexically_relative(from).generic_string().c_str()), it->path().generic_string()).second; }
            catch (const std::exception&) { fprintf(stderr, "[mods] %s: a file with letters this Windows cannot use here was left out\n", name.c_str()); } }
        if (const fs::path pics = root / L"textures"; fs::is_directory(pics, ec)) try { s_pictures += (s_pictures.empty() ? "" : "|") + pics.string(); } catch (const std::exception&) {}
        numbers(root / L"balance.csv"); fprintf(stderr, "[mods] %s: %zu files, %zu numbers\n", name.c_str(), files, s_numbers.size() - had); }
    if (const char* own = getenv("LD_MOD_TEXTURES"); own && *own && !s_pictures.empty()) s_pictures += std::string("|") + own;      /* our_cars.cpp */
    if (!s_pictures.empty()) _putenv_s("LD_MOD_TEXTURES", s_pictures.c_str());
    if (!s_files.empty()) { s_next = g_ppu_fs_override_hook; g_ppu_fs_override_hook = serve; }
}
