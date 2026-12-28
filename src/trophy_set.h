/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The title's set of trophies out of the player's own PS3_GAME/TROPDIR/<id>/TROPHY.TRP, for the game (trophies.cpp) and the launcher.
 * The file: big-endian, magic DCA24D00, the number of entries at 0x10, then entries of 64 bytes from 0x40 on: name[32], offset, size
 * (64 bits each). TROP.SFM is the English text (XML behind a comment with a signature), TROPnnn.PNG the pictures. */
#pragma once
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>
namespace trophy_set {
struct Trophy { int id = -1, needs = -1 /* the platinum it counts for */; char grade = 'B' /* P G S B */; bool hidden = false; std::string name, detail; /* UTF-8 */ };
struct Set { std::string id /* NPWR00295_00 */, title, about; std::vector<Trophy> list; std::filesystem::path file; std::map<std::string, std::pair<uint64_t, uint64_t>> parts; };

inline uint64_t be(const char* p, int n) { uint64_t v = 0; while (n--) v = v << 8 | (uint8_t)*p++; return v; }
inline std::string part(const Set& s, const std::string& name)
{
    const auto p = s.parts.find(name); if (p == s.parts.end() || p->second.second > (4u << 20)) return {};
    std::ifstream f(s.file, std::ios::binary); f.seekg((std::streamoff)p->second.first); std::string b((size_t)p->second.second, 0); f.read(b.data(), (std::streamsize)b.size()); b.resize((size_t)f.gcount()); return b.size() == p->second.second ? b : std::string();
}
inline std::string picture(const Set& s, int id) { char n[32]; snprintf(n, sizeof n, "TROP%03d.PNG", id); return part(s, n); }

inline std::string plain(std::string s)                  /* the five words XML has for its own signs */
{
    static const char* const w[][2] = { { "&lt;", "<" }, { "&gt;", ">" }, { "&quot;", "\"" }, { "&apos;", "'" }, { "&amp;", "&" } };
    for (auto& [from, to] : w) for (size_t i = 0; (i = s.find(from, i)) != std::string::npos; i++) s.replace(i, strlen(from), to);
    return s;
}
inline std::string between(const std::string& s, const std::string& tag, size_t from, size_t to)
{
    const size_t a = s.find("<" + tag + ">", from); if (a >= to) return {}; const size_t b = a + tag.size() + 2, e = s.find("</" + tag + ">", b); return e >= to ? std::string() : plain(s.substr(b, e - b));
}
inline std::string value(const std::string& head, const char* name)
{
    const std::string k = std::string(" ") + name + "=\""; const size_t a = head.find(k); if (a == std::string::npos) return {}; const size_t b = a + k.size(), e = head.find('"', b); return e == std::string::npos ? std::string() : head.substr(b, e - b);
}
/* game: the folder with TROPDIR in it (PS3_GAME). Without the file, or with one that is damaged: an empty list. */
inline Set read(const std::filesystem::path& game)
{
    std::error_code ec; Set s;
    for (auto& d : std::filesystem::directory_iterator(game / "TROPDIR", ec)) {
        std::ifstream f(d.path() / "TROPHY.TRP", std::ios::binary); char head[64], e[64]; if (!f.read(head, 64) || be(head, 4) != 0xDCA24D00u) continue;
        s = {}; s.file = d.path() / "TROPHY.TRP"; const uint64_t n = be(head + 16, 4), size = std::filesystem::file_size(s.file, ec);
        for (uint64_t i = 0; i < n && i < 1024 && f.read(e, 64); i++) { const uint64_t at = be(e + 32, 8), len = be(e + 40, 8); if (at <= size && len <= size - at) s.parts[std::string(e, strnlen(e, 32))] = { at, len }; }
        const std::string x = part(s, "TROP.SFM"); s.id = between(x, "npcommid", 0, x.size()); s.title = between(x, "title-name", 0, x.size()); s.about = between(x, "title-detail", 0, x.size());
        for (size_t a = 0; (a = x.find("<trophy ", a)) != std::string::npos;) {
            const size_t h = x.find('>', a); if (h == std::string::npos) break; const std::string t = x.substr(a, h - a + 1); size_t end = x.find("</trophy>", h); if (end == std::string::npos) end = x.size();
            Trophy o; const std::string id = value(t, "id"), pid = value(t, "pid"), g = value(t, "ttype"); o.id = id.empty() ? -1 : atoi(id.c_str()); o.needs = pid.empty() ? -1 : atoi(pid.c_str()); o.hidden = value(t, "hidden") == "yes"; o.grade = g.empty() ? 'B' : g[0];
            o.name = between(x, "name", h, end); o.detail = between(x, "detail", h, end); if (o.id == (int)s.list.size() && o.id < 128) s.list.push_back(o);      /* numbered from 0 without a gap */
            a = h; }
        if (!s.list.empty()) return s; }
    return {};
}
}
