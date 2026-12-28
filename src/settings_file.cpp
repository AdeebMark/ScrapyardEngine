/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
#include "settings_file.h"
#include <cstdio>
#include <mutex>
#include <string>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

static bool put(const std::string& name, const std::string* value)
{
    static std::mutex one; std::lock_guard<std::mutex> l(one);
    char exe[MAX_PATH]; const DWORD n = GetModuleFileNameA(nullptr, exe, sizeof exe);
    if (!n || n >= sizeof exe) return false;
    std::string path(exe, n), text, out; path = path.substr(0, path.rfind('\\') + 1) + "settings.ini";
    if (FILE* f = fopen(path.c_str(), "rb")) {
        char b[4096]; size_t k; while ((k = fread(b, 1, sizeof b, f)) != 0) text.append(b, k);
        const bool bad = ferror(f) != 0; fclose(f); if (bad) return false;
    } else if (GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES) return false;   /* there, but not readable: leave it */
    const std::string key = name + "="; bool done = !value;
    for (size_t p = 0; p < text.size();) {
        size_t e = text.find('\n', p); e = e == std::string::npos ? text.size() : e + 1;
        const std::string line = text.substr(p, e - p); size_t s = !p && !text.compare(0, 3, "\xEF\xBB\xBF") ? 3 : 0; s = line.find_first_not_of(" \t", s); p = e;
        if (s != std::string::npos && line.compare(s, key.size(), key) == 0) { if (!done) out += key + *value + "\r\n"; done = true; }
        else out += line;
    }
    if (!done) { if (!out.empty() && out.back() != '\n') out += "\r\n"; out += key + *value + "\r\n"; }
    if (out == text) return true;
    const std::string fresh = path + ".game";
    FILE* f = fopen(fresh.c_str(), "wb"); if (!f) return false;
    const bool ok = fwrite(out.data(), 1, out.size(), f) == out.size();
    if (fclose(f) != 0 || !ok || !MoveFileExA(fresh.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) { DeleteFileA(fresh.c_str()); return false; }
    return true;
}
bool tm_setting_keep(const char* name, const char* value) { const std::string v = value; return put(name, &v); }
bool tm_setting_drop(const char* name) { return put(name, nullptr); }
