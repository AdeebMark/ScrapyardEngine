/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The benchmark: TM_BENCH=<file> plays three recorded matches (data/bench, inside the exe) one after the other, measures every frame and
 * writes the numbers into that file; then the game ends. The launcher starts it and shows the result (launcher/bench.cpp).
 *
 * The recordings are replays in the world (replay_world.cpp): vehicles, shots and wrecks at the same place and time in every run, whatever the
 * frame rate. A match is seen as its player saw it, then from behind two of the others, then from a flight over the map (bench_part).
 * The first second of each map is not counted: the match is still being put together there. Nobody can drive meanwhile; Esc ends it.
 * No limit, no film, no cheats, no designs: the launcher leaves those settings out for this one start and does not touch the player's file.
 *   TM_BENCH_FILES=<replay>;<replay>..: testing, these recordings instead.
 * The file, lines of text: end=done, stopped or why it could not go on; a line for each map with fps, low (the slowest 1 %), frame times in ms, loads
 * 0 to 1 (-1: not known), clock (how fast the card ran, of its most), memory in GB, front (how much of the time the window was in front), others (the processor, by other programs), part= fps, low, card's load; line= fps each half second. */
#include "bench.h"
#if defined(_WIN32) && defined(TM_TITLE_BCES01400)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#include <winternl.h>
#include <d3dkmthk.h>
#pragma comment(lib, "gdi32.lib")
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>
#include "perf_panel.h"
#include "replay_world.h"
extern "C" { uint32_t rsx_live_draw_frame_times(float* out, uint32_t most); uint32_t rsx_live_draw_frame_count(void); uint64_t rsx_live_draw_card(void); int rsx_live_draw_video_memory(uint64_t* used); void rsx_live_draw_output_size(uint32_t* w, uint32_t* h);
             void ps3_host_quit(const char* why); void tm_perf_loads(double* cpu, double* gpu); }

namespace {
constexpr double SKIP = 1;      /* seconds */
std::wstring s_out; std::vector<std::wstring> s_files; int s_count, s_at = -1; std::atomic<bool> s_over{ false };
struct Load { double cpu = 0, gpu = 0; int n = 0; double clock = 0; int clocks = 0; };
struct Map { std::string name; std::vector<float> ms[BENCH_PARTS]; std::vector<float> line; Load load[BENCH_PARTS]; double ram = 0, vram = 0; int front = 0, looked = 0; double others = 0; int others_n = 0; };
std::vector<Map> s_maps; std::mutex s_lock; std::string s_end;

double fps(const std::vector<float>& v) { double t = 0; for (float x : v) t += x; return t > 0 ? 1000 * v.size() / t : 0; }
double slowest(std::vector<float> v, double part)      /* the mean of the slowest frames, as a rate: like the performance display */
{
    if (v.empty()) return 0; std::sort(v.begin(), v.end(), std::greater<float>()); const size_t n = std::max<size_t>(1, (size_t)(v.size() * part)); double t = 0; for (size_t i = 0; i < n; i++) t += v[i]; return t > 0 ? 1000 * n / t : 0;
}
double at(std::vector<float> v, double part) { if (v.empty()) return 0; std::sort(v.begin(), v.end()); return v[std::min(v.size() - 1, (size_t)(v.size() * part))]; }
std::string number(double v) { char b[40]; snprintf(b, sizeof b, "%.3f", std::isfinite(v) ? v : 0); return b; }
std::string text()
{
    uint32_t w = 0, h = 0; rsx_live_draw_output_size(&w, &h); std::string o = "bench=1\nend=" + s_end + "\nscreen=" + std::to_string(w) + "x" + std::to_string(h) + "\nwanted=" + std::to_string(s_count) + "\n";
    for (const Map& m : s_maps) {
        std::vector<float> all; Load l; for (int i = 0; i < BENCH_PARTS; i++) { all.insert(all.end(), m.ms[i].begin(), m.ms[i].end()); l.cpu += m.load[i].cpu; l.gpu += m.load[i].gpu; l.n += m.load[i].n; l.clock += m.load[i].clock; l.clocks += m.load[i].clocks; } if (all.size() < 20) continue;
        double sum = 0; for (float x : all) sum += x; o += "map=" + m.name;
        const struct { const char* name; double v; } k[] = { { "seconds", sum / 1000 }, { "frames", (double)all.size() }, { "fps", fps(all) }, { "low", slowest(all, .01) }, { "ms", sum / all.size() }, { "p50", at(all, .5) }, { "p95", at(all, .95) }, { "p99", at(all, .99) }, { "worst", at(all, 1) },
            { "cpu", l.n ? l.cpu / l.n : -1 }, { "gpu", l.n ? l.gpu / l.n : -1 }, { "clock", l.clocks ? l.clock / l.clocks : -1 }, { "ram", m.ram }, { "vram", m.vram }, { "front", m.looked ? (double)m.front / m.looked : 1 }, { "others", m.others_n ? m.others / m.others_n : -1 } };
        for (const auto& e : k) o += std::string(";") + e.name + "=" + number(e.v);
        for (int i = 0; i < BENCH_PARTS; i++) o += ";part=" + number(fps(m.ms[i])) + "," + number(slowest(m.ms[i], .01)) + "," + number(m.load[i].n ? m.load[i].gpu / m.load[i].n : -1);
        o += ";line="; for (size_t i = 0; i < m.line.size(); i++) { char b[24]; snprintf(b, sizeof b, "%s%.1f", i ? "," : "", m.line[i]); o += b; } o += "\n"; }
    return o;
}
void write()      /* whole or not at all */
{
    const std::string t = text(); const std::wstring part = s_out + L".part"; FILE* f = _wfopen(part.c_str(), L"wb"); if (!f) { fprintf(stderr, "[bench] the result cannot be written\n"); return; }
    const bool ok = fwrite(t.data(), 1, t.size(), f) == t.size(); if (!fclose(f) && ok) MoveFileExW(part.c_str(), s_out.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}
/* How fast the card's 3D engine runs, of what it can: a card with little to do slows down to save power and then looks busy. Windows' own numbers,
 * the same for every maker; below 0 = the driver does not say. */
double card_clock()
{
    static D3DKMT_HANDLE card; static bool asked; if (!asked) { const uint64_t id = rsx_live_draw_card(); if (!id) return -1; asked = true; D3DKMT_OPENADAPTERFROMLUID o = {}; o.AdapterLuid.LowPart = (DWORD)id; o.AdapterLuid.HighPart = (LONG)(id >> 32); if (!D3DKMTOpenAdapterFromLuid(&o)) card = o.hAdapter; }
    if (!card) return -1; D3DKMT_NODE_PERFDATA d = {}; D3DKMT_QUERYADAPTERINFO q = {}; q.hAdapter = card; q.Type = KMTQAITYPE_NODEPERFDATA; q.pPrivateDriverData = &d; q.PrivateDriverDataSize = sizeof d;      /* node 0: the 3D engine */
    return D3DKMTQueryAdapterInfo(&q) || !d.Frequency || d.MaxFrequency < d.Frequency / 2 ? -1 : std::min(1., (double)d.Frequency / d.MaxFrequency);
}
/* The part of the processor other programs use, 0 to 1, since the last question: with something large beside it a result says little about the game. */
double others()
{
    static uint64_t idle0, all0, own0; FILETIME i, k, u, c, e, pk, pu; if (!GetSystemTimes(&i, &k, &u) || !GetProcessTimes(GetCurrentProcess(), &c, &e, &pk, &pu)) return -1; const auto v = [](FILETIME f) { return (uint64_t)f.dwHighDateTime << 32 | f.dwLowDateTime; };
    const uint64_t idle = v(i), all = v(k) + v(u), own = v(pk) + v(pu); const double t = (double)(all - all0), o = t > 0 && all0 ? (t - (double)(idle - idle0) - (double)(own - own0)) / t : -1; idle0 = idle; all0 = all; own0 = own; return all0 && o < 0 && o > -.2 ? 0 : o;
}
bool in_front() { DWORD id = 0; GetWindowThreadProcessId(GetForegroundWindow(), &id); return id == GetCurrentProcessId(); }

void measure()
{
    std::vector<float> got(16384); uint32_t seen = 0; bool running = false; double line_ms = 0; int line_n = 0; ULONGLONG looked = 0, moved = GetTickCount64(); int last_at = -1; bool last_run = false;
    for (;; Sleep(20)) {
        if (s_over) return;
        const ULONGLONG n = GetTickCount64(); ReplayPanel p; const bool run = world_running() && !world_over(); if (run != last_run || s_at != last_at) { last_run = run; last_at = s_at; moved = n; }
        if (n - moved > 180000) { tm_bench_stop("a map did not load"); return; }
        if (!run) { if (running) { running = false; std::lock_guard<std::mutex> l(s_lock); if (line_n) s_maps.back().line.push_back((float)(1000 * line_n / line_ms)); line_ms = line_n = 0; fprintf(stderr, "[bench] %s: %.1f fps\n", s_maps.back().name.c_str(), [] { std::vector<float> a; for (auto& v : s_maps.back().ms) a.insert(a.end(), v.begin(), v.end()); return fps(a); }()); write(); } continue; }
        world_panel(p); if (p.at < SKIP) { seen = rsx_live_draw_frame_count(); looked = n; others(); continue; }
        if (!running) { running = true; line_ms = line_n = 0; }
        const int part = bench_part(p.at, p.length); const uint32_t count = rsx_live_draw_frame_count(), fresh = std::min<uint32_t>(count - seen, (uint32_t)got.size()); seen = count;
        const uint32_t have = fresh ? rsx_live_draw_frame_times(got.data(), fresh) : 0; std::lock_guard<std::mutex> l(s_lock); Map& m = s_maps.back();
        for (uint32_t i = have; i-- > 0;) { m.ms[part].push_back(got[i]); line_ms += got[i]; line_n++; if (line_ms >= 500) { m.line.push_back((float)(1000 * line_n / line_ms)); line_ms = line_n = 0; } }
        if (n - looked >= 1000) {
            looked = n; double cpu, gpu; tm_perf_loads(&cpu, &gpu); if (cpu >= 0 && gpu >= 0) { m.load[part].cpu += cpu; m.load[part].gpu += gpu; m.load[part].n++; } if (const double c = card_clock(); c > 0) { m.load[part].clock += c; m.load[part].clocks++; } if (const double x = others(); x >= 0) { m.others += x; m.others_n++; } m.looked++; m.front += in_front();
            uint64_t used = 0; if (rsx_live_draw_video_memory(&used)) m.vram = std::max(m.vram, used / 1073741824.); PROCESS_MEMORY_COUNTERS pm = { sizeof pm }; if (GetProcessMemoryInfo(GetCurrentProcess(), &pm, sizeof pm)) m.ram = std::max(m.ram, pm.WorkingSetSize / 1073741824.); }
    }
}
void finish(const char* why) { if (s_over.exchange(true)) return; std::lock_guard<std::mutex> l(s_lock); s_end = why; write(); fprintf(stderr, "[bench] %s\n", why); }
}

int bench_part(double t, double length) { const double k = length > 0 ? t / length : 0; return k < .4 ? 0 : k < .54 ? 1 : k < .68 ? 2 : 3; }
extern "C" int tm_bench_on(void) { return !s_out.empty(); }
bool tm_bench_more() { return s_at + 1 < s_count; }
std::string tm_bench_about() { return s_over ? "" : "MAP " + std::to_string(std::max(1, s_at + 1)) + " OF " + std::to_string(s_count); }
bool tm_bench_next()
{
    if (!tm_bench_more()) return false; s_at++; bool ok = false;
    if (!s_files.empty()) ok = world_open(s_files[(size_t)s_at]);
    else { const std::wstring name = L"BENCH_" + std::to_wstring(s_at + 1); const HRSRC r = FindResourceW(nullptr, name.c_str(), (LPCWSTR)RT_RCDATA); const HGLOBAL g = r ? LoadResource(nullptr, r) : nullptr; if (g) ok = world_open_bytes((const uint8_t*)LockResource(g), SizeofResource(nullptr, r)); }
    if (!ok) { tm_bench_stop("a recording cannot be read"); return false; }
    std::lock_guard<std::mutex> l(s_lock); s_maps.emplace_back(); s_maps.back().name = world_map(); return true;
}
void tm_bench_stop(const char* why) { if (s_over) return; finish(why); std::thread([] { ps3_host_quit("benchmark"); Sleep(20000); TerminateProcess(GetCurrentProcess(), 0); }).detach(); }
extern "C" void tm_bench_init(void)      /* before tm_replay_init */
{
    const wchar_t* e = _wgetenv(L"TM_BENCH"); if (!e || !*e) return; s_out = e; DeleteFileW(e);
    if (const wchar_t* f = _wgetenv(L"TM_BENCH_FILES"); f && *f) for (std::wstring all = f; !all.empty();) { const size_t q = all.find(L';'); if (q) s_files.push_back(all.substr(0, q)); all = q == std::wstring::npos ? L"" : all.substr(q + 1); }
    if (!s_files.empty()) s_count = (int)s_files.size(); else while (FindResourceW(nullptr, (L"BENCH_" + std::to_wstring(s_count + 1)).c_str(), (LPCWSTR)RT_RCDATA)) s_count++;
    fprintf(stderr, "[bench] %d maps\n", s_count); tm_bench_next(); std::thread(measure).detach();
}
#else
extern "C" int tm_bench_on(void) { return 0; }
extern "C" void tm_bench_init(void) {}
bool tm_bench_next() { return false; } bool tm_bench_more() { return false; } std::string tm_bench_about() { return ""; } void tm_bench_stop(const char*) {}
#endif
