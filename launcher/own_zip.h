/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Zip files by ourselves, for where Windows' tar.exe is missing: Wine has none, and an update, a mod and a report need it. Reads what is stored or deflated, up to 2 GB a file; no Zip64, no password.
 * Every file's CRC is checked; a name that leaves the folder stops it. Writes with deflate's fixed codes: enough for the text of a report. */
#pragma once
#include <windows.h>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
extern "C" int tm_inflate(uint8_t* out, uint32_t out_cap, const uint8_t* src, uint32_t src_len);
namespace own_zip {
namespace fs = std::filesystem; typedef std::vector<uint8_t> bytes;
inline uint32_t crc(const uint8_t* p, size_t n)
{
    static uint32_t t[8][256]; static const bool made = [] { for (uint32_t i = 0; i < 256; i++) { uint32_t c = i; for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1; t[0][i] = c; }
        for (int j = 1; j < 8; j++) for (int i = 0; i < 256; i++) t[j][i] = (t[j - 1][i] >> 8) ^ t[0][t[j - 1][i] & 255]; return true; }(); (void)made;
    uint32_t c = ~0u; for (; n >= 8; n -= 8, p += 8) { uint32_t a, b; memcpy(&a, p, 4); memcpy(&b, p + 4, 4); a ^= c;
        c = t[7][a & 255] ^ t[6][a >> 8 & 255] ^ t[5][a >> 16 & 255] ^ t[4][a >> 24] ^ t[3][b & 255] ^ t[2][b >> 8 & 255] ^ t[1][b >> 16 & 255] ^ t[0][b >> 24]; }
    while (n--) c = t[0][(c ^ *p++) & 255] ^ (c >> 8); return ~c;
}
inline uint32_t le(const uint8_t* p, int n) { uint32_t v = 0; while (n--) v = v << 8 | p[n]; return v; }
/* the name inside a zip as a path below the folder; empty: not to be trusted */
inline fs::path below(const std::string& s, bool utf8)
{
    if (s.empty() || s.find('\0') != s.npos) return {};
    wchar_t w[1024]; int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), (int)s.size(), w, 1023); if (!n && !utf8) n = MultiByteToWideChar(437, 0, s.data(), (int)s.size(), w, 1023); if (n <= 0) return {};
    std::wstring all(w, n); fs::path to; for (size_t at = 0; at <= all.size();) { size_t e = all.find_first_of(L"/\\", at); if (e == all.npos) e = all.size(); const std::wstring part = all.substr(at, e - at); at = e + 1;
        if (part.empty() && at > all.size()) break;         /* the slash behind a folder */
        if (part.empty() || part.find_first_not_of(L". ") == part.npos || part.find_first_of(L":*?\"<>|") != part.npos) return {}; to /= part; }
    return to;
}
inline bool unpack(const fs::path& zip, const fs::path& into)
{
    std::ifstream f(zip, std::ios::binary); std::error_code ec; const uint64_t size = fs::file_size(zip, ec); if (!f || ec || size < 22) return false;
    auto read = [&](uint64_t at, uint64_t n, bytes& b) { if (at > size || n > size - at) return false; b.resize((size_t)n); f.clear(); f.seekg((std::streamoff)at); return !n || (f.read((char*)b.data(), (std::streamsize)n) && (uint64_t)f.gcount() == n); };
    bytes end, dir, in, out, head; const uint64_t tail = size < 65557 ? size : 65557; if (!read(size - tail, tail, end)) return false;
    size_t e = end.size() - 22; while (le(&end[e], 4) != 0x06054B50u) if (!e--) return false;
    const uint32_t many = le(&end[e + 10], 2); if (many == 0xFFFF || !read(le(&end[e + 16], 4), le(&end[e + 12], 4), dir)) return false;
    size_t p = 0; for (uint32_t i = 0; i < many; i++) {
        if (p + 46 > dir.size() || le(&dir[p], 4) != 0x02014B50u) return false;
        const uint8_t* d = &dir[p]; const uint32_t flags = le(d + 8, 2), how = le(d + 10, 2), sum = le(d + 16, 4), packed = le(d + 20, 4), whole = le(d + 24, 4), name = le(d + 28, 2), at = le(d + 42, 4); const size_t next = p + 46 + name + le(d + 30, 2) + le(d + 32, 2);
        if (next > dir.size() || flags & 1 || (how != 0 && how != 8) || whole > 0x7FFFFFFFu || packed > 0x7FFFFFFFu || (!how && packed != whole)) return false;
        const std::string s((const char*)d + 46, name); p = next; const fs::path rel = below(s, flags & 0x800); if (rel.empty()) return false;
        const fs::path to = into / rel; if (s.back() == '/' || s.back() == '\\') { fs::create_directories(to, ec); continue; }
        if (!read(at, 30, head) || le(&head[0], 4) != 0x04034B50u) return false;
        if (uint64_t(whole) > uint64_t(packed) * 1040 + 64) return false;       /* more than deflate can do: the size is a lie */
        if (!read(uint64_t(at) + 30 + le(&head[26], 2) + le(&head[28], 2), packed, in)) return false;
        if (how) { out.resize(whole ? whole : 1); in.insert(in.begin(), { 0x78, 0x9C }); if (tm_inflate(out.data(), whole ? whole : 1, in.data(), packed + 2) != (int)whole) return false; } else out.swap(in);
        if (crc(out.data(), whole) != sum) return false;
        fs::create_directories(to.parent_path(), ec); std::ofstream o(to, std::ios::binary); o.write((const char*)out.data(), whole); o.close(); if (!o) return false;
    }
    return true;
}
inline std::string deflate(const std::string& s)
{
    std::string o; uint64_t bits = 0; int have = 0; auto put = [&](uint32_t v, int n) { bits |= uint64_t(v) << have; have += n; while (have >= 8) { o += char(bits); bits >>= 8; have -= 8; } };
    auto code = [&](uint32_t v, int n) { uint32_t r = 0; for (int i = 0; i < n; i++) r |= (v >> i & 1) << (n - 1 - i); put(r, n); };
    auto sym = [&](uint32_t v) { if (v < 144) code(0x30 + v, 8); else if (v < 256) code(0x190 + v - 144, 9); else if (v < 280) code(v - 256, 7); else code(0xC0 + v - 280, 8); };
    const size_t n = s.size(); std::vector<int64_t> last(1 << 15, -1); auto hash = [&](size_t i) { return (uint32_t)((uint8_t(s[i]) << 16 | uint8_t(s[i + 1]) << 8 | uint8_t(s[i + 2])) * 2654435761u) >> 17; };
    put(1, 1); put(1, 2);
    for (size_t i = 0; i < n;) {
        size_t len = 0, dist = 0; if (i + 3 <= n) { int64_t& l = last[hash(i)]; if (l >= 0 && i - (size_t)l <= 32768) { dist = i - (size_t)l; while (len < 258 && i + len < n && s[i + len] == s[(size_t)l + len]) len++; } l = (int64_t)i; }
        if (len < 3) { sym((uint8_t)s[i++]); continue; }
        uint32_t c = 257, base = 3, extra = 0; if (len == 258) c = 285; else { for (;; c++) { extra = c < 265 ? 0 : (c - 261) / 4; if (len < base + (1u << extra)) break; base += 1u << extra; } } sym(c); if (len != 258) put(uint32_t(len - base), extra);
        uint32_t k = 0, from = 1; for (;; k++) { extra = k < 4 ? 0 : k / 2 - 1; if (dist < from + (1u << extra)) break; from += 1u << extra; } code(k, 5); put(uint32_t(dist - from), extra);
        for (size_t e = i + len, j = i + 1; j < e; j++) if (j + 3 <= n) last[hash(j)] = (int64_t)j; i += len;
    }
    sym(256); if (have) put(0, 8 - have); return o;
}
/* the files of one folder, without folders in it, as a zip */
inline bool pack(const fs::path& folder, const fs::path& zip)
{
    std::string out, dir; uint32_t many = 0; auto w = [](std::string& o, uint32_t v, int n) { while (n--) { o += char(v); v >>= 8; } };
    SYSTEMTIME t; GetLocalTime(&t); const uint32_t when = uint32_t(t.wYear - 1980) << 25 | t.wMonth << 21 | t.wDay << 16 | t.wHour << 11 | t.wMinute << 5 | t.wSecond / 2;
    for (auto& e : fs::directory_iterator(folder)) if (e.is_regular_file()) {
        std::ifstream f(e.path(), std::ios::binary); const std::string s((std::istreambuf_iterator<char>(f)), {}); const std::u8string u = e.path().filename().u8string(); const std::string name(u.begin(), u.end()), z = deflate(s); const uint32_t at = (uint32_t)out.size();
        std::string h; for (uint32_t v : { 20u, 0x800u, 8u }) w(h, v, 2); w(h, when, 4); w(h, crc((const uint8_t*)s.data(), s.size()), 4); w(h, (uint32_t)z.size(), 4); w(h, (uint32_t)s.size(), 4); w(h, (uint32_t)name.size(), 2); w(h, 0, 2);
        w(out, 0x04034B50u, 4); out += h + name + z; w(dir, 0x02014B50u, 4); w(dir, 20, 2); dir += h; w(dir, 0, 2); w(dir, 0, 2); w(dir, 0, 2); w(dir, 0, 4); w(dir, at, 4); dir += name; many++;
    }
    const uint32_t at = (uint32_t)out.size(); out += dir; w(out, 0x06054B50u, 4); w(out, 0, 4); w(out, many, 2); w(out, many, 2); w(out, (uint32_t)dir.size(), 4); w(out, at, 4); w(out, 0, 2);
    std::ofstream o(zip, std::ios::binary); o.write(out.data(), (std::streamsize)out.size()); o.close(); return many && o;
}
}
