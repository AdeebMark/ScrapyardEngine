/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The file of a recorded match. It holds movements, shots and choices, nothing of the game and nothing about the player or the PC.
 *
 *   "SYREPLAY1\n", lines of key=value (the launcher shows them), an empty line, then
 *   size packed, size unpacked, FNV-1a of the unpacked (32 bits each, little-endian), the rest packed with Windows' LZMS.
 * Places are kept to 1/1024 unit, turns to 1/30000, as differences from the moment before and with equal bytes side by side: ~5 times smaller.
 * Shots name vehicles by the player's number and a place inside the vehicle, never by an address. */
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <compressapi.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include "replay_file.h"
#include "our_cars.h"
#include "lzms.h"
#pragma comment(lib, "cabinet.lib")

namespace {
constexpr char MAGIC[] = "SYREPLAY1\n"; constexpr size_t MOST = 400u << 20, HEAD = 16384, SAMPLES = 130000, SHOTS = 200000, PADS = 400000;
struct Out {
    std::vector<uint8_t> b;
    template <class T> void put(T v) { const size_t n = b.size(); b.resize(n + sizeof v); memcpy(&b[n], &v, sizeof v); }
};
struct In {
    const uint8_t *p, *e; bool ok = true;
    template <class T> T get() { T v{}; if ((size_t)(e - p) < sizeof v) { ok = false; return v; } memcpy(&v, p, sizeof v); p += sizeof v; return v; }
};
uint32_t fnv(const uint8_t* p, size_t n) { uint32_t h = 2166136261u; for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 16777619u; return h; }

/* One number of every moment: differences, small ones first, each of their four bytes in a row of its own. */
template <class F> void column(Out& o, size_t n, F value)
{
    const size_t at = o.b.size(); o.b.resize(at + 4 * n); uint32_t was = 0;
    for (size_t i = 0; i < n; i++) { const uint32_t v = (uint32_t)value(i), d = v - was, z = d << 1 ^ (uint32_t)((int32_t)d >> 31); was = v; for (int k = 0; k < 4; k++) o.b[at + k * n + i] = (uint8_t)(z >> 8 * k); }
}
template <class F> void column(In& in, size_t n, F take)
{
    if ((size_t)(in.e - in.p) < 4 * n) { in.ok = false; return; }
    uint32_t was = 0; for (size_t i = 0; i < n; i++) { uint32_t z = 0; for (int k = 0; k < 4; k++) z |= (uint32_t)in.p[k * n + i] << 8 * k; was += z >> 1 ^ (0u - (z & 1)); take(i, (int32_t)was); }
    in.p += 4 * n;
}
int32_t whole(double v, double by) { v *= by; return v != v ? 0 : (int32_t)std::lround(std::clamp(v, -2.1e9, 2.1e9)); }
double scale(int k)      /* of word k of the body; 0: not needed */
{
    if (k < 24) return (k & 3) == 3 ? 0 : k < 12 ? 30000 : 1024;
    return k < 32 ? 30000 : k >= 48 && k < 56 && (k & 3) != 3 ? (k < 52 ? 1024 : 4096) : 0;
}
constexpr double CLOCK = 20000, HEALTH = 256;
constexpr int POINTERS[] = { 2, 4, 6 };      /* who, target, weapon */

/* The 17 vehicles of vehicle select, by their numbers in the title's table (900 Darkside ... 924); the others are bosses, missiles and the like. */
bool a_vehicle(uint32_t k) { return tm_our_car_name(k) || (k >= 900 && k <= 924 && k != 903 && k != 906 && k != 907 && k != 911 && k != 916 && k != 920 && k != 922 && k != 923); }
bool fine(float f) { return std::isfinite(f) && fabs(f) < 1e7f; }
bool line_ok(const std::string& s) { return std::all_of(s.begin(), s.end(), [](char c) { return (unsigned char)c >= 32; }); }

void body(Out& o, const ReplayMatch& m)
{
    for (int v : m.setup) o.put((uint8_t)v);
    o.put((float)m.length); o.b.insert(o.b.end(), m.rows, m.rows + sizeof m.rows);
    for (const ReplayDriver& d : m.who) {
        const size_t n = std::min(d.way.size(), SAMPLES); o.put((uint32_t)n); if (!n) continue;
        o.put(d.kind); o.put((uint8_t)d.mine); o.put(d.paint[0]); o.put(d.paint[1]);
        column(o, n, [&](size_t i) { return whole(d.way[i].t, CLOCK); });
        column(o, n, [&](size_t i) { return d.way[i].health > 0 ? std::max(1, whole(d.way[i].health, HEALTH)) : 0; });
        for (int k = 0; k < REPLAY_BODY; k++) if (const double s = scale(k)) column(o, n, [&](size_t i) { return whole(d.way[i].f[k], s); });
    }
    const size_t shots = std::min(m.fired.size(), SHOTS); o.put((uint32_t)shots);
    for (size_t i = 0; i < shots; i++) {
        const Fired& f = m.fired[i]; o.put((float)f.t); o.put((uint8_t)f.r[1]); o.put((uint8_t)f.r[3]);
        for (int k : POINTERS) { uint8_t who = 255; uint32_t in = 0; for (int j = 0; j < 16; j++) if (const uint32_t c = m.who[j].car; c && f.r[k] >= c && f.r[k] < c + REPLAY_CAR) { who = (uint8_t)j; in = (uint32_t)f.r[k] - c; } o.put(who); o.put((uint16_t)in); }
        o.put((int32_t)f.r[5] >= -65536 && (int32_t)f.r[5] < 65536 ? (int32_t)f.r[5] : 0);      /* an address there would mean nothing the next time */
        for (int k = 0; k < 4; k++) { o.put((uint8_t)f.have[k]); if (f.have[k]) for (uint32_t w : f.v[k]) o.put(w); }
        for (int k : { 0, 2, 3 }) o.put((uint8_t)f.s[k]);
        o.put((float)f.f1); o.put((float)f.f2);
    }
    const size_t pads = std::min(m.pad.size(), PADS); o.put((uint32_t)pads);
    column(o, pads, [&](size_t i) { return whole(m.pad[i].t, CLOCK); }); for (int k = 0; k < 20; k++) column(o, pads, [&](size_t i) { return (int32_t)m.pad[i].b[k]; });
    o.put((uint32_t)std::min<size_t>(m.wrecks.size(), 1000)); for (size_t i = 0; i < m.wrecks.size() && i < 1000; i++) o.put((float)m.wrecks[i]);
}
bool body(In& in, ReplayMatch& m)      /* vehicles stand at made-up addresses, one behind the other: replay_world.cpp puts the real ones in */
{
    for (int& v : m.setup) if ((v = in.get<uint8_t>()) > 63) return false;
    m.length = in.get<float>(); if (!(m.length > 0 && m.length < 1900) || in.e - in.p < (ptrdiff_t)sizeof m.rows) return false;
    memcpy(m.rows, in.p, sizeof m.rows); in.p += sizeof m.rows; int mine = 0;
    for (int j = 0; j < 16; j++) {
        ReplayDriver& d = m.who[j]; const uint32_t n = in.get<uint32_t>(); if (!in.ok || n > SAMPLES) return false; if (!n) continue;
        d.car = 0x10000000u + REPLAY_CAR * (uint32_t)j; d.kind = in.get<uint32_t>(); d.mine = in.get<uint8_t>() != 0; mine += d.mine; d.paint[0] = in.get<uint64_t>(); d.paint[1] = in.get<uint64_t>();
        if (!a_vehicle(d.kind) || n < 2 || (size_t)(in.e - in.p) < 8ull * n) return false;
        d.way.resize(n); for (Shot& s : d.way) memset(&s, 0, sizeof s);
        column(in, n, [&](size_t i, int32_t v) { d.way[i].t = (float)(v / CLOCK); }); column(in, n, [&](size_t i, int32_t v) { d.way[i].health = (float)(v / HEALTH); });
        for (int k = 0; k < REPLAY_BODY; k++) if (const double s = scale(k)) column(in, n, [&](size_t i, int32_t v) { d.way[i].f[k] = (float)(v / s); });
        if (!in.ok) return false;
        for (size_t i = 0; i < n; i++) { const Shot& s = d.way[i]; if (!(s.t >= 0 && s.t < 1900) || (i && s.t < d.way[i - 1].t) || s.health < 0 || s.health > 1e6f) return false; for (int k = 12; k < 15; k++) if (fabs(s.f[k]) > 100000) return false; }
    }
    if (mine != 1) return false;
    const uint32_t shots = in.get<uint32_t>(); if (!in.ok || shots > SHOTS) return false; m.fired.resize(shots); double last = 0;
    for (Fired& f : m.fired) {
        f = {}; f.t = in.get<float>(); f.r[1] = in.get<uint8_t>(); f.r[3] = in.get<uint8_t>(); bool good = f.t >= last && f.t < 1900 && f.r[1] >= 1 && f.r[1] < 0x7E && f.r[3] < 16; last = f.t;
        for (int k : POINTERS) { const uint8_t who = in.get<uint8_t>(); const uint16_t at = in.get<uint16_t>(); if (who == 255) continue; if (who > 15 || !m.who[who].car || at >= REPLAY_CAR || (at & 3)) good = false; else f.r[k] = m.who[who].car + at; }
        good &= f.r[2] != 0; f.r[5] = (uint64_t)(int64_t)in.get<int32_t>();
        for (int k = 0; k < 4; k++) if ((f.have[k] = in.get<uint8_t>() != 0)) for (uint32_t& w : f.v[k]) w = in.get<uint32_t>();
        if (f.have[0]) for (int j = 0; j < 3; j++) { float x; memcpy(&x, &f.v[0][j], 4); good &= fine(x); }
        for (int k : { 0, 2, 3 }) f.s[k] = in.get<uint8_t>();
        const float a = in.get<float>(), b = in.get<float>(); good &= fine(a) && fine(b); f.f1 = a; f.f2 = b; if (!good || !in.ok) return false;
    }
    const uint32_t pads = in.get<uint32_t>(); if (!in.ok || pads > PADS || (size_t)(in.e - in.p) < 84ull * pads) return false; m.pad.resize(pads);
    column(in, pads, [&](size_t i, int32_t v) { m.pad[i].t = (float)(v / CLOCK); }); for (int k = 0; k < 20; k++) column(in, pads, [&](size_t i, int32_t v) { m.pad[i].b[k] = (uint16_t)v; });
    const uint32_t wrecks = in.get<uint32_t>(); if (!in.ok || wrecks > 1000) return false; for (uint32_t i = 0; i < wrecks; i++) { const float t = in.get<float>(); if (!(t >= 0 && t < 1900)) return false; m.wrecks.push_back(t); }
    return in.ok && in.p == in.e;
}
}

std::string replay_write(const std::wstring& path, const ReplayMatch& m)
{
    for (const ReplayDriver& d : m.who) if (!d.way.empty() && !a_vehicle(d.kind)) return "vehicle " + std::to_string(d.kind) + " cannot be replayed";
    Out raw; body(raw, m); if (raw.b.size() > MOST) return "too long";
    std::vector<uint8_t> packed; SIZE_T need = 0;
    if (GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version")) { packed = lzms_wrap(raw.b.data(), raw.b.size()); need = packed.size(); }      /* Wine cannot pack: as it is, any Windows reads it */
    else {
        COMPRESSOR_HANDLE c = nullptr; if (!CreateCompressor(COMPRESS_ALGORITHM_LZMS, nullptr, &c)) return "Windows cannot pack";
        Compress(c, raw.b.data(), raw.b.size(), nullptr, 0, &need); packed.resize(need); const bool done = need && Compress(c, raw.b.data(), raw.b.size(), packed.data(), need, &need); CloseCompressor(c); if (!done) return "Windows cannot pack";
    }
    std::string text = MAGIC; for (const auto& [k, v] : m.head) if (!v.empty() && line_ok(v)) text += k + "=" + v + "\n"; text += "\n"; if (text.size() > HEAD) return "its head is too long";
    const uint32_t sizes[3] = { (uint32_t)need, (uint32_t)raw.b.size(), fnv(raw.b.data(), raw.b.size()) };
    const std::wstring part = path + L".part"; HANDLE f = CreateFileW(part.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr); if (f == INVALID_HANDLE_VALUE) return "it cannot be written";
    const auto put = [f](const void* p, size_t n) { DWORD did = 0; return WriteFile(f, p, (DWORD)n, &did, nullptr) && did == n; };
    const bool ok = put(text.data(), text.size()) && put(sizes, sizeof sizes) && put(packed.data(), need) && FlushFileBuffers(f); CloseHandle(f);
    if (!ok || !MoveFileExW(part.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) { DeleteFileW(part.c_str()); return "it cannot be written"; }
    return "";
}
std::string replay_read(const std::wstring& path, ReplayMatch& m)
{
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr); if (f == INVALID_HANDLE_VALUE) return "it cannot be opened";
    LARGE_INTEGER size{}; GetFileSizeEx(f, &size); std::vector<uint8_t> all; DWORD did = 0; bool ok = size.QuadPart > 32 && size.QuadPart < (LONGLONG)MOST; if (ok) { all.resize((size_t)size.QuadPart); ok = ReadFile(f, all.data(), (DWORD)all.size(), &did, nullptr) && did == all.size(); } CloseHandle(f);
    return ok ? replay_read(all, m) : "it is damaged or not a replay";
}
std::string replay_read(const std::vector<uint8_t>& all, ReplayMatch& m)
{
    const char* bad = "it is damaged or not a replay"; bool ok = all.size() > 32 && all.size() < MOST; if (!ok || memcmp(all.data(), MAGIC, sizeof MAGIC - 1)) return bad;
    size_t at = sizeof MAGIC - 1; for (;;) {
        size_t e = at; while (e < all.size() && e < HEAD && all[e] != '\n') e++; if (e >= all.size() || e >= HEAD) return bad;
        const std::string l((const char*)&all[at], e - at); at = e + 1; if (l.empty()) break; const size_t q = l.find('='); if (q == std::string::npos || !line_ok(l)) return bad; m.head[l.substr(0, q)] = l.substr(q + 1); }
    uint32_t sizes[3]; if (all.size() - at < sizeof sizes) return bad; memcpy(sizes, &all[at], sizeof sizes); at += sizeof sizes; if (sizes[0] != all.size() - at || !sizes[1] || sizes[1] > MOST) return bad;
    std::vector<uint8_t> raw(sizes[1]); ok = lzms_unpack(&all[at], sizes[0], raw.data(), raw.size());
    if (!ok || fnv(raw.data(), raw.size()) != sizes[2]) return bad;
    In in{ raw.data(), raw.data() + raw.size() }; return body(in, m) ? "" : bad;
}
void replay_list(const std::wstring& folder, bool kept, std::vector<ReplayItem>& to)
{
    WIN32_FIND_DATAW d; HANDLE h = FindFirstFileW((folder + L"\\*.syreplay").c_str(), &d); if (h == INVALID_HANDLE_VALUE) return;
    do {
        const std::wstring n = d.cFileName; if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY || !n.ends_with(L".syreplay") || to.size() >= 2000) continue;
        ReplayItem i; i.path = folder + L"\\" + n; i.kept = kept; i.bad = true; std::string b(HEAD, 0); DWORD did = 0;
        HANDLE f = CreateFileW(i.path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr); if (f == INVALID_HANDLE_VALUE) continue;
        if (!ReadFile(f, b.data(), (DWORD)b.size(), &did, nullptr)) did = 0; CloseHandle(f); b.resize(did);
        const size_t first = sizeof MAGIC - 1, end = b.find("\n\n"); uint32_t packed = 0;
        if (did > first && !b.compare(0, first, MAGIC) && end != std::string::npos && end >= first - 1 && end + 14 <= b.size()) {
            memcpy(&packed, &b[end + 2], 4); i.bad = ((uint64_t)d.nFileSizeHigh << 32 | d.nFileSizeLow) != end + 14 + (uint64_t)packed;
            for (size_t at = first; at < end;) { const size_t e = std::min(b.find('\n', at), end); const std::string l = b.substr(at, e - at); const size_t q = l.find('='); if (q == std::string::npos || !line_ok(l)) { i.bad = true; break; } i.head[l.substr(0, q)] = l.substr(q + 1); at = e + 1; } }
        to.push_back(std::move(i));
    } while (FindNextFileW(h, &d)); FindClose(h);
    std::stable_sort(to.begin(), to.end(), [](const ReplayItem& a, const ReplayItem& b) { const auto t = [](const ReplayItem& i) { const auto m = i.head.find("made"); return m == i.head.end() ? std::string() : m->second; }; return t(a) > t(b); });
}
int replay_thin(const std::wstring& folder, int most)
{
    if (most <= 0) return 0;
    std::vector<std::wstring> all; WIN32_FIND_DATAW d; HANDLE h = FindFirstFileW((folder + L"\\????-??-?? ??-??-?? *.syreplay").c_str(), &d); if (h == INVALID_HANDLE_VALUE) return 0;
    do { const std::wstring n = d.cFileName; if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && n.size() > 28 && n.ends_with(L".syreplay") && iswdigit(n[0]) && iswdigit(n[18])) all.push_back(n); } while (FindNextFileW(h, &d)); FindClose(h);
    std::sort(all.begin(), all.end()); int gone = 0; for (size_t i = 0; i + most < all.size(); i++) gone += DeleteFileW((folder + L"\\" + all[i]).c_str()) != 0; return gone;      /* the names begin with the time */
}
#endif
