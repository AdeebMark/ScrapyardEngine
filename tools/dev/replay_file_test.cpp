/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The replay's file without the game: written and read again, damaged and hostile files, and which ones are deleted.
 * clang-cl /std:c++20 /EHsc /O2 /Isrc tools\dev\replay_file_test.cpp src\replay_file.cpp; arguments: an empty folder, then real files to read (all optional but the first). */
#include <windows.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include "replay_file.h"
#include "our_cars.h"
const char* tm_our_car_name(uint32_t number) { return number == 916 ? "TRAPPER" : nullptr; }      /* our_cars.cpp */
static int bad; static void is(bool ok, const char* what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad |= !ok; }
static std::vector<uint8_t> slurp(const std::wstring& p) { std::vector<uint8_t> v; if (FILE* f = _wfopen(p.c_str(), L"rb")) { uint8_t b[4096]; size_t n; while ((n = fread(b, 1, sizeof b, f))) v.insert(v.end(), b, b + n); fclose(f); } return v; }
static void put(const std::wstring& p, const std::vector<uint8_t>& v) { FILE* f = _wfopen(p.c_str(), L"wb"); fwrite(v.data(), 1, v.size(), f); fclose(f); }
int wmain(int n, wchar_t** a)
{
    for (int i = 2; i < n; i++) { ReplayMatch x; const std::string e = replay_read(a[i], x); is(e.empty(), ("a real file: " + (e.empty() ? x.head["map"] : e)).c_str()); }
    if (n < 2) return 2; const std::wstring dir = a[1], p = dir + L"\\a.syreplay"; std::mt19937 dice(5); std::uniform_real_distribution<float> any(-1, 1);
    ReplayMatch m; m.head = { { "map", "suburbs" }, { "result", "won" } }; m.length = 120; for (int i = 0; i < 8; i++) m.setup[i] = i; m.rows[17] = 3;
    for (int j = 0; j < 7; j++) { ReplayDriver& d = m.who[j]; d.car = 0x20000000 + j * REPLAY_CAR; d.kind = 912 + (j < 4 ? j : j + 1); d.mine = !j; d.paint[0] = 0x123456789abcdefull * j; double yaw = j, x = 100 * j, y = 0;
        for (int i = 0; i < 7200; i++) { Shot s{}; s.t = i / 60.f; s.health = 100 - i * .01f; yaw += .02 * any(dice); x += cos(yaw); y += sin(yaw); s.f[0] = (float)sin(yaw); s.f[1] = (float)-cos(yaw); s.f[4] = (float)cos(yaw); s.f[5] = (float)sin(yaw); s.f[10] = 1; s.f[12] = (float)x; s.f[13] = (float)y; s.f[14] = any(dice) * .05f; for (int k = 0; k < 3; k++) { s.f[16 + k] = s.f[20 + k] = s.f[12 + k]; } s.f[26] = s.f[30] = (float)sin(yaw / 2); s.f[27] = s.f[31] = (float)cos(yaw / 2); s.f[48] = 60 * (float)cos(yaw); s.f[49] = 60 * (float)sin(yaw); s.f[54] = any(dice); d.way.push_back(s); } }
    for (int i = 0; i < 500; i++) { Fired f{}; f.t = i * .2f; f.r[0] = 0x012AB3E0; f.r[1] = 1 + i % 0x7D; f.r[2] = m.who[i % 7].car; f.r[3] = i % 7; f.r[4] = i % 3 ? m.who[(i + 1) % 7].car + 0x5A78 : 0; f.r[5] = i % 2 ? 7 : 0x30001234; f.r[6] = m.who[i % 7].car + 0x1234; for (int k = 0; k < 4; k++) if ((f.have[k] = k != 3 || i % 5 == 0)) for (int c = 0; c < 4; c++) { const float v = 10 * any(dice); memcpy(&f.v[k][c], &v, 4); } f.s[0] = 1; f.s[1] = 0x40001000; f.f1 = 1.5; m.fired.push_back(f); }
    for (int i = 0; i < 1000; i++) { ReplayPad b{}; b.t = i * .1f; b.b[3] = (uint16_t)(i & 0x40); m.pad.push_back(b); } m.wrecks = { 5, 70 };
    std::string why = replay_write(p, m); is(why.empty(), ("written " + why).c_str()); const auto file = slurp(p); printf("     %zu bytes for 7 vehicles and 120 s\n", file.size());
    ReplayMatch r; why = replay_read(p, r); is(why.empty(), ("read " + why).c_str()); double off = 0, turn = 0, time = 0; bool same = r.head == m.head && !memcmp(r.rows, m.rows, sizeof m.rows) && !memcmp(r.setup, m.setup, sizeof m.setup) && r.wrecks == m.wrecks && r.pad.size() == m.pad.size() && r.fired.size() == m.fired.size();
    for (int j = 0; j < 16; j++) { same &= r.who[j].way.size() == m.who[j].way.size() && r.who[j].kind == m.who[j].kind && r.who[j].mine == m.who[j].mine && r.who[j].paint[0] == m.who[j].paint[0]; for (size_t i = 0; same && i < m.who[j].way.size(); i++) { const Shot &x = m.who[j].way[i], &y = r.who[j].way[i]; time = fmax(time, fabs(x.t - y.t)); for (int k = 0; k < 24; k++) if ((k & 3) != 3) (k < 12 ? turn : off) = fmax(k < 12 ? turn : off, fabs(x.f[k] - y.f[k])); } }
    is(same, "everything is there"); printf("     furthest off: place %.5f, turn %.6f, time %.6f\n", off, turn, time); is(off < .001 && turn < .0001 && time < .0001, "as exact as it should be");
    bool shots = true; for (size_t i = 0; i < m.fired.size(); i++) { const Fired &x = m.fired[i], &y = r.fired[i]; const auto rel = [](const ReplayMatch& q, uint64_t v) { for (int j = 0; j < 16; j++) if (q.who[j].car && v >= q.who[j].car && v < q.who[j].car + REPLAY_CAR) return (int64_t)j << 32 | (int64_t)(v - q.who[j].car); return (int64_t)-1; }; shots &= x.r[1] == y.r[1] && x.r[3] == y.r[3] && !memcmp(x.v, y.v, sizeof x.v) && !memcmp(x.have, y.have, sizeof x.have) && y.r[5] == (i % 2 ? 7 : 0) && !y.s[1]; for (int k : { 2, 4, 6 }) shots &= rel(m, x.r[k]) == rel(r, y.r[k]); } is(shots, "shots: vehicles by number, other addresses gone");
    int took = 0; for (int i = 0; i < 300; i++) { auto b = file; if (i % 3) b[dice() % b.size()] ^= 1 << dice() % 8; else b.resize(dice() % b.size()); put(p, b); ReplayMatch x; if (replay_read(p, x).empty() && !(i % 3 && x.length == r.length)) took++; } is(!took, "300 damaged files: none is taken (a changed letter in the readable lines may be)");
    const auto twist = [&](auto change) { ReplayMatch x = m; change(x); if (!replay_write(p, x).empty()) return true; ReplayMatch y; return !replay_read(p, y).empty(); };
    is(twist([](ReplayMatch& x) { x.who[0].kind = 5000; }), "refused: a vehicle that does not exist"); is(twist([](ReplayMatch& x) { x.fired[3].r[1] = 0; }), "refused: weapon 0"); is(twist([](ReplayMatch& x) { x.who[2].way[9].f[12] = 1e8f; }), "refused: a place outside the world");
    is(twist([](ReplayMatch& x) { x.who[1].mine = true; }), "refused: two players"); is(twist([](ReplayMatch& x) { x.fired[3].f1 = NAN; }), "refused: not a number"); is(twist([](ReplayMatch& x) { x.who[3].way[8].t = 0; }), "refused: time runs back");
    DeleteFileW(p.c_str()); for (int i = 0; i < 8; i++) { wchar_t f[64]; swprintf(f, 64, L"\\2026-12-2%d 10-00-00 park won.syreplay", i); put(dir + f, { 1 }); } put(dir + L"\\My best match.syreplay", { 1 }); put(dir + L"\\2020-01-01 notes.syreplay", { 1 });
    is(replay_thin(dir, 0) == 0, "no limit: nothing is deleted"); is(replay_thin(dir, 5) == 3 && slurp(dir + L"\\2026-12-22 10-00-00 park won.syreplay").empty() && !slurp(dir + L"\\2026-12-23 10-00-00 park won.syreplay").empty(), "five are left, the oldest are gone"); is(!slurp(dir + L"\\My best match.syreplay").empty() && !slurp(dir + L"\\2020-01-01 notes.syreplay").empty(), "files with other names stay"); return bad;
}
