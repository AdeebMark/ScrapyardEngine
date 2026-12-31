/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The benchmark's numbers: read, kept as build\bench\<time>.txt, compared, and turned into recommended settings. bench_plan is a plain function
 * of the numbers (tests: test_backend.cpp "bench"); starting the game for it is in backend.cpp. */
#include "backend.h"
#include "bench.h"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <mutex>
namespace fs = std::filesystem;

namespace {
std::vector<std::string> parts_of(const std::string& s, char at) { std::vector<std::string> v(1); for (char c : s) if (c == at) v.emplace_back(); else v.back() += c; return v; }
double number(const std::string& s, double lo, double hi) { char* e; const double v = strtod(s.c_str(), &e); return e == s.c_str() || *e || !std::isfinite(v) || v < lo || v > hi ? lo : v; }
bool word(const std::string& s, size_t most) { return !s.empty() && s.size() <= most && std::all_of(s.begin(), s.end(), [](char c) { return (unsigned char)c >= 32 && (unsigned char)c < 127; }); }
std::string text(double v, int digits = 3) { char b[40]; snprintf(b, sizeof b, "%.*f", digits, std::isfinite(v) ? v : 0); return b; }
const struct Number { const char* name; double BenchMap::*at; double lo, hi; } k_numbers[] = { { "seconds", &BenchMap::seconds, 0, 3600 }, { "frames", &BenchMap::frames, 0, 1e7 }, { "fps", &BenchMap::fps, 0, 10000 }, { "low", &BenchMap::low, 0, 10000 }, { "ms", &BenchMap::ms, 0, 1e5 }, { "p50", &BenchMap::p50, 0, 1e5 },
    { "p95", &BenchMap::p95, 0, 1e5 }, { "p99", &BenchMap::p99, 0, 1e5 }, { "worst", &BenchMap::worst, 0, 1e5 }, { "cpu", &BenchMap::cpu, -1, 1 }, { "gpu", &BenchMap::gpu, -1, 1 }, { "clock", &BenchMap::clock, -1, 1 }, { "ram", &BenchMap::ram, 0, 4096 }, { "vram", &BenchMap::vram, 0, 1024 }, { "front", &BenchMap::front, 0, 1 }, { "others", &BenchMap::others, -1, 1 } };
}

BenchRun bench_read(const std::string& all)
{
    BenchRun r; if (all.compare(0, 8, "bench=1\n") && all.compare(0, 9, "bench=1\r\n")) return r;
    for (std::string l : parts_of(all, '\n')) {
        if (!l.empty() && l.back() == '\r') l.pop_back(); const size_t q = l.find('='); if (q == std::string::npos) continue; const std::string n = l.substr(0, q), v = l.substr(q + 1);
        if (n == "end" && word(v, 80)) r.end = v; else if (n == "when" && word(v, 20)) r.when = v; else if (n == "wanted") r.wanted = (int)number(v, 0, 16); else if (n == "screen") { int w = 0, h = 0; if (sscanf(v.c_str(), "%dx%d", &w, &h) == 2 && w > 0 && h > 0 && w <= 16384 && h <= 16384) r.w = w, r.h = h; }
        else if (!n.compare(0, 4, "set.") && word(n, 40) && v.size() <= 80 && r.set.size() < 80) r.set[n.substr(4)] = v; else if (!n.compare(0, 3, "pc.") && word(n, 40) && word(v, 120) && r.pc.size() < 20) r.pc[n.substr(3)] = v;
        else if (n == "map" && r.maps.size() < 16) {
            const auto f = parts_of(v, ';'); BenchMap m; if (!word(f[0], 20) || !std::all_of(f[0].begin(), f[0].end(), [](char c) { return c >= 'a' && c <= 'z'; })) continue; m.map = f[0];
            for (size_t i = 1; i < f.size(); i++) { const size_t e = f[i].find('='); if (e == std::string::npos) continue; const std::string k = f[i].substr(0, e), x = f[i].substr(e + 1);
                if (k == "part") { const auto p = parts_of(x, ','); if (p.size() == 3 && m.parts.size() < 8) m.parts.push_back({ number(p[0], 0, 10000), number(p[1], 0, 10000), number(p[2], -1, 1) }); }
                else if (k == "line") { if (!x.empty()) for (auto& p : parts_of(x, ',')) if (m.line.size() < 2000) m.line.push_back(number(p, 0, 10000)); }
                else for (auto& s : k_numbers) if (k == s.name) m.*s.at = number(x, s.lo, s.hi); }
            if (m.fps > 0 && m.ms > 0 && m.frames > 0) r.maps.push_back(m); } }
    return r;
}
std::string bench_write(const BenchRun& r)
{
    std::string o = "bench=1\nend=" + r.end + "\nwhen=" + r.when + "\nscreen=" + std::to_string(r.w) + "x" + std::to_string(r.h) + "\nwanted=" + std::to_string(r.wanted) + "\n"; for (auto& [n, v] : r.set) o += "set." + n + "=" + v + "\n"; for (auto& [n, v] : r.pc) o += "pc." + n + "=" + v + "\n";
    for (auto& m : r.maps) { o += "map=" + m.map; for (auto& k : k_numbers) o += std::string(";") + k.name + "=" + text(m.*k.at); for (auto& p : m.parts) o += ";part=" + text(p.fps) + "," + text(p.low) + "," + text(p.gpu); o += ";line="; for (size_t i = 0; i < m.line.size(); i++) o += (i ? "," : "") + text(m.line[i], 1); o += "\n"; }
    return o;
}
bool bench_whole(const BenchRun& r) { return r.end == "done" && r.wanted > 0 && (int)r.maps.size() == r.wanted; }
double bench_fps(const BenchRun& r) { double n = 0, t = 0; for (auto& m : r.maps) n += m.frames, t += m.seconds; return t > 0 ? n / t : 0; }
double bench_low(const BenchRun& r) { double l = 0; for (auto& m : r.maps) l = l && l < m.low ? l : m.low; return l; }
int bench_score(const BenchRun& r) { return (int)std::lround(10 * (.75 * bench_fps(r) + .25 * bench_low(r))); }
/* Measured: where only the card counts (1440p, 4K) its load is 0.90 to 0.94, not 1; at 0.79 to 0.87 (720p) a larger picture costs almost as much as its work, so both count. */
const char* bench_limit(const BenchMap& m) { return m.gpu < 0 ? "?" : m.gpu >= .9 ? "gpu" : m.gpu >= .75 ? "both" : "cpu"; }
/* The card's part of a frame, 0 to 1, at its full speed. */
static double busy(const BenchMap& m) { return m.gpu < 0 ? 1 : m.gpu * (m.clock > 0 && m.gpu < .95 ? m.clock : 1); }

double bench_work(int scale, const std::string& up, const std::string& how)
{
    /* Measured 2026-12-28 (RTX 4060 Ti), the card's work against 720p, by map: 1440p 1.4 to 2.0, 4K 2.1 to 3.8; 4K with DLSS from 720p 1.4 to 1.7, at full size up to 4.5. The largest is taken. FSR, XeSS and "quality" were not measured. */
    const auto pixels = [](int s) { return s >= 3 ? 9. : s == 2 ? 4. : 1.; }; int scene = scale; const bool on = up != "off" && !up.empty();
    if (on && how == "quality" && scale == 3) scene = 2; if (on && how == "performance" && scale > 1) scene = 1;
    return .65 + .35 * pixels(scene) + (on ? .1 * pixels(scale) : 0);
}
double bench_memory(int scale, const std::string& up) { return (scale >= 3 ? 1.3 : scale == 2 ? .4 : 0) /* measured: 4K 0.8 to 1.1 GB, 1440p 0.2 to 0.3 */ + (up != "off" && !up.empty() ? .1 * scale * scale : 0); }

BenchPlan bench_plan(const BenchRun& r, const BenchPc& pc, double rate)
{
    BenchPlan o; if (r.maps.empty()) return o;
    const auto was = [&](const char* n, const char* def) { const auto i = r.set.find(n); return i == r.set.end() || i->second.empty() ? std::string(def) : i->second; };
    struct Way { int scale; std::string up, how; }; const Way now{ std::clamp(atoi(was("RSX_RENDER_SCALE", "1").c_str()), 1, 3), was("TM_UPSCALER", "off"), was("TM_UPSCALE", "native") };
    const double work_now = bench_work(now.scale, now.up, now.how), memory_now = bench_memory(now.scale, now.up); const int most = pc.h <= 720 ? 1 : pc.h <= 1440 ? 2 : 3;      /* 1440p is what a 1080p screen shows best */
    const auto has = [&](const std::string& u) { return u == "dlss" ? pc.dlss : u == "fsr" ? pc.fsr : u == "xess" && pc.xess; }; const std::string up = has(now.up) ? now.up : pc.dlss ? "dlss" : pc.fsr ? "fsr" : pc.xess ? "xess" : "off";
    std::vector<Way> ways; for (const Way& w : { Way{ 3, up, "native" }, Way{ 3, "off", "native" }, Way{ 3, up, "quality" }, Way{ 2, up, "native" }, Way{ 2, "off", "native" }, Way{ 3, up, "performance" }, Way{ 2, up, "performance" }, Way{ 1, up, "native" }, Way{ 1, "off", "native" } })      /* the best picture first */
        if (w.scale <= most && (w.up != "off" || w.how == "native") && (ways.empty() || ways.back().scale != w.scale || ways.back().up != w.up || ways.back().how != w.how)) ways.push_back(w);
    const auto same = [](const Way& a, const Way& b) { return a.scale == b.scale && a.up == b.up && (a.up == "off" || a.how == b.how); };
    /* A picture takes as long as the slower of the two: the processor's part does not depend on the resolution, the card's grows with its work. */
    const auto weakest = [&](const Way& w, bool low) {
        double worst = 0; const double more = same(w, now) ? 1 : bench_work(w.scale, w.up, w.how) / work_now;
        for (auto& m : r.maps) { const double t = 1000 / m.fps, load = m.gpu < 0 ? 1 : m.gpu, card = t * std::min(1., busy(m) / .97), cpu = load < .9 ? t : t * .5 /* it may be faster than that, or not: an estimate */, p = more == 1 ? t : std::max(cpu, card * more); worst = std::max(worst, low ? p * std::max(1., m.fps / std::max(1., m.low)) : p); }
        return worst > 0 ? 1000 / worst : 0; };
    double memory = 0; for (auto& m : r.maps) { memory = std::max(memory, m.vram); if (m.gpu >= 0 && m.gpu < .75) o.cpu_fps = o.cpu_fps ? std::min(o.cpu_fps, m.fps) : m.fps; }
    const auto fits = [&](const Way& w) { return !pc.card_gb || same(w, now) || memory + bench_memory(w.scale, w.up) - memory_now < .85 * pc.card_gb; };
    const double wanted = std::min(rate > 0 ? rate : pc.hz, std::max(30., pc.hz)); static const double rates[] = { 240, 165, 144, 120, 100, 90, 75, 60, 50, 45, 40, 30 };
    const Way* best = nullptr; double target = wanted; const double spare = 1.06;
    /* the rate first: what the processor or the smallest picture allows, then the best picture that keeps it */
    double can = 0; for (const Way& w : ways) if (fits(w)) can = std::max(can, weakest(w, false));
    if (can < wanted * spare) { o.reaches = false; target = 0; for (double x : rates) if (x <= wanted && x * spare <= can) { target = x; break; } }
    for (const Way& w : ways) if (fits(w) && weakest(w, false) >= (target ? target * spare : can * .999)) { best = &w; break; }
    if (!best) best = &ways.back();
    o.target = target; o.expect = std::min(weakest(*best, false), target ? target : 1e9); o.low = std::min(weakest(*best, true), o.expect); o.estimate = !same(*best, now);
    const int lines = best->scale == 3 ? 2160 : best->scale == 2 ? 1440 : 720; const auto add = [&](const char* n, const std::string& to, const char* why, double a = 0, double b = 0, bool guess = false) { o.list.push_back({ n, to, why, a, b, guess }); };
    double load = 0; for (auto& m : r.maps) load = std::max(load, busy(m)); const double gb = memory + bench_memory(best->scale, best->up) - memory_now;
    add("RSX_RENDER_SCALE", std::to_string(best->scale), best->scale > now.scale ? "room" : best->scale < now.scale ? (target ? "smaller" : "small") : best->scale == most ? "screen" : "right", 100 * load, best->scale > now.scale ? gb : pc.h, best->scale != now.scale);
    if (best->up != "off" || now.up != "off") add("TM_UPSCALER", best->up, best->up == "off" ? "up_off" : best->how == "native" ? "up_edges" : "up_faster", 0, 0, best->up != now.up); if (best->up != "off") add("TM_UPSCALE", best->how, best->how == "native" ? "how_full" : "how_smaller", lines, 0, best->how != now.how || best->up != now.up);
    if (best->up == "off" && lines < pc.h) add("RSX_FSR", "1", "enlarged", lines, pc.h);
    add("TM_FPS", target ? std::to_string((int)target) : "0", !target ? "no_rate" : target >= pc.hz - 1 ? "limit_screen" : o.reaches ? "limit_wish" : "limit_even", target ? target : can, target ? weakest(*best, false) : 0, o.estimate);
    if (const std::string v = was("RSX_VSYNC", "off"); (v == "on" || v == "half") && o.low + 1 < std::min(target ? target : pc.hz, v == "on" ? pc.hz : pc.hz / 2)) add("RSX_VSYNC", "off", "vsync", o.low);
    if (was("TM_HD", "0") == "1" && pc.card_gb && gb > .85 * pc.card_gb) add("TM_HD", "0", "memory", gb, pc.card_gb);
    return o;
}

/* ---- kept results --------------------------------------------------------------------------------------------------------------------- */
namespace backend {
namespace {
constexpr int KEPT = 20; std::atomic<bool> s_news{ false }; std::mutex s_bench_lock; std::string s_ended;      /* how the last run of this session went */
/* What a result depends on, and what a profile could change. */
const char* const k_seen[] = { "PS3_BORDERLESS", "PS3_WINDOW", "RSX_RENDER_SCALE", "TM_UPSCALER", "TM_UPSCALE", "RSX_FSR", "TM_NO_MLAA", "TM_DRAW_DISTANCE", "TM_HD", "TM_WIDE", "TM_FOV", "TM_HDR", "RSX_REFLEX", "TM_HIGH_PERF", "TM_JQ_WORKERS", "TM_JQ_EXTRA", "TM_SOUND_CORE", "TM_FPS", "RSX_VSYNC" };
bool counts(const std::string& n) { return n != "TM_FPS" && n != "RSX_VSYNC"; }      /* no limit while it runs: they do not change a result */
fs::path dir() { return here() / L"bench"; }
fs::path raw() { return root() / L"meta" / L"bench.txt"; }
fs::path begun() { return dir() / L"begun.txt"; }
fs::path file(const std::string& n) { if (n.size() != 15 || n[8] != '-' || n.find_first_not_of("0123456789-") != std::string::npos) throw Error("That result does not exist."); return dir() / (n + ".txt"); }
std::vector<std::string> names() { std::vector<std::string> v; std::error_code ec; for (auto& d : fs::directory_iterator(dir(), ec)) { const std::string n = d.path().stem().string(); try { if (d.path().extension() == L".txt" && file(n) == d.path()) v.push_back(n); } catch (const Error&) {} } std::sort(v.rbegin(), v.rend()); return v; }
BenchRun stored(const std::string& n) { const auto t = slurp(file(n), 1 << 20); BenchRun r = bench_read(t.value_or("")); if (!bench_whole(r)) throw Error("That result does not exist."); return r; }
bool alike(const BenchRun& a, const BenchRun& b)      /* the same PC and settings: only then a difference says something */
{
    for (const char* n : { "cpu", "card", "driver", "version" }) { const auto x = a.pc.find(n), y = b.pc.find(n); if (x == a.pc.end() || y == b.pc.end() || x->second != y->second) return false; }
    std::map<std::string, std::string> x = a.set, y = b.set; for (auto* m : { &x, &y }) std::erase_if(*m, [](auto& e) { return !counts(e.first); }); return x == y && a.w == b.w && a.h == b.h && a.maps.size() == b.maps.size();
}
BenchPc pc_of(const BenchRun& r)
{
    BenchPc p; DEVMODEW d = { .dmSize = sizeof d }; if (EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &d) && d.dmDisplayFrequency > 1) p.hz = d.dmDisplayFrequency; const auto all = settings_now(); const auto on = all.find("PS3_SCREEN"); if (on != all.end()) for (auto& s : screens()) if (s.id == on->second && s.hz) p.hz = s.hz; if (r.w && r.h) p.w = r.w, p.h = r.h;
    const auto mb = r.pc.find("card_mb"); if (mb != r.pc.end()) p.card_gb = atof(mb->second.c_str()) / 1024; p.dlss = can_upscale("dlss"); p.fsr = can_upscale("fsr"); p.xess = can_upscale("xess"); return p;
}
std::string pairs(const std::map<std::string, std::string>& m) { std::string o; for (auto& [a, b] : m) o += (o.empty() ? "" : ",") + jstr(a) + ":" + jstr(b); return "{" + o + "}"; }
std::string setting_now(const std::string& n) { const auto all = settings_now(); const auto i = all.find(n); if (i != all.end() && !i->second.empty()) return i->second; return n == "RSX_RENDER_SCALE" || n == "RSX_FSR" ? "1" : n == "TM_UPSCALER" || n == "RSX_VSYNC" ? "off" : n == "TM_UPSCALE" ? "native" : "0"; }
}

std::string bench_start()
{
    BenchRun r; for (const auto& [n, v] : settings_now()) if (std::any_of(std::begin(k_seen), std::end(k_seen), [&](const char* k) { return n == k; })) r.set[n] = v; r.pc = this_pc();
    std::error_code ec; fs::create_directories(dir(), ec); fs::remove(raw(), ec); const std::string ok = play_bench(raw()); write_whole(begun(), bench_write(r)); return ok;      /* what it runs with: known also when this window is closed meanwhile */
}
void bench_over()
{
    std::lock_guard l(s_bench_lock); const auto b = slurp(begun(), 1 << 16); if (!b) return; std::error_code ec; fs::remove(begun(), ec);
    BenchRun r = bench_read(slurp(raw(), 1 << 20).value_or("")); const BenchRun was = bench_read(*b); r.set = was.set; r.pc = was.pc; SYSTEMTIME t; GetLocalTime(&t); char n[32], w[32]; snprintf(n, sizeof n, "%04d%02d%02d-%02d%02d%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond); snprintf(w, sizeof w, "%04d-%02d-%02d %02d:%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute); r.when = w;
    if (bench_whole(r)) { write_whole(file(n), bench_write(r)); const auto all = names(); for (size_t i = KEPT; i < all.size(); i++) fs::remove(file(all[i]), ec); } s_ended = bench_whole(r) ? "done" : r.end.empty() || r.end == "done" ? "broken" : r.end; s_news = true;
}
bool bench_news() { return s_news.exchange(false); }
std::string bench()
{
    if (!running()) bench_over(); std::string o; std::vector<std::pair<std::string, BenchRun>> all; for (auto& n : names()) try { all.push_back({ n, stored(n) }); } catch (const Error&) {}
    for (size_t i = 0; i < all.size(); i++) {
        const BenchRun& r = all[i].second; const BenchRun* before = nullptr; for (size_t k = i + 1; k < all.size() && !before; k++) if (alike(r, all[k].second)) before = &all[k].second; char b[200];
        snprintf(b, sizeof b, ",\"fps\":%.1f,\"low\":%.1f,\"score\":%d,\"w\":%d,\"h\":%d,\"before\":", bench_fps(r), bench_low(r), bench_score(r), r.w, r.h); o += (i ? ",{\"name\":" : "{\"name\":") + jstr(all[i].first) + ",\"when\":" + jstr(r.when) + b; if (before) { snprintf(b, sizeof b, "{\"fps\":%.1f,\"low\":%.1f,\"when\":", bench_fps(*before), bench_low(*before)); o += b + jstr(before->when) + "}"; } else o += "null";
        o += ",\"set\":" + pairs(r.set) + ",\"pc\":" + pairs(r.pc) + ",\"maps\":["; for (size_t k = 0; k < r.maps.size(); k++) { const BenchMap& m = r.maps[k];
            snprintf(b, sizeof b, "\",\"fps\":%.1f,\"low\":%.1f,\"ms\":%.2f,\"p95\":%.2f,\"p99\":%.2f,\"worst\":%.1f,", m.fps, m.low, m.ms, m.p95, m.p99, m.worst); o += (k ? ",{\"map\":\"" : "{\"map\":\"") + m.map + b; snprintf(b, sizeof b, "\"cpu\":%.2f,\"gpu\":%.2f,\"ram\":%.1f,\"vram\":%.1f,\"front\":%.2f,\"others\":%.2f,\"limit\":\"%s\",\"parts\":[", m.cpu, m.gpu, m.ram, m.vram, m.front, m.others, bench_limit(m)); o += b;
            for (size_t j = 0; j < m.parts.size(); j++) { snprintf(b, sizeof b, "%s%.1f", j ? "," : "", m.parts[j].fps); o += b; } o += "],\"line\":["; if (i == 0) for (size_t j = 0; j < m.line.size(); j++) { snprintf(b, sizeof b, "%s%.0f", j ? "," : "", m.line[j]); o += b; } o += "]}"; }
        o += "]}"; }
    const BenchPc p = pc_of({}); return "{\"list\":[" + o + "],\"ended\":" + [] { std::lock_guard l(s_bench_lock); return jstr(s_ended); }() + ",\"hz\":" + std::to_string((int)p.hz) + "}";
}
std::string bench_plans(const std::string& name, double rate)
{
    const BenchRun r = stored(name); const BenchPc pc = pc_of(r); const BenchPlan p = bench_plan(r, pc, rate); char b[260]; std::string o;
    for (auto& a : p.list) { snprintf(b, sizeof b, "\",\"a\":%.1f,\"b\":%.1f,\"estimate\":%s}", a.a, a.b, a.estimate ? "true" : "false"); o += (o.empty() ? "" : ",") + std::string("{\"name\":\"") + a.name + "\",\"from\":" + jstr(setting_now(a.name)) + ",\"to\":" + jstr(a.to) + ",\"why\":\"" + a.why + b; }
    snprintf(b, sizeof b, "{\"target\":%.0f,\"expect\":%.0f,\"low\":%.0f,\"cpu\":%.0f,\"hz\":%.0f,\"reaches\":%s,\"estimate\":%s,\"list\":[", p.target, p.expect, p.low, p.cpu_fps, pc.hz, p.reaches ? "true" : "false", p.estimate ? "true" : "false"); return b + o + "]}";
}
std::string bench_apply(const std::string& name, double rate, const std::string& which)      /* which: the names the player left switched on, with | */
{
    const BenchRun r = stored(name); std::map<std::string, std::string> set; const auto want = parts_of(which, '|'); for (auto& a : bench_plan(r, pc_of(r), rate).list) if (std::find(want.begin(), want.end(), a.name) != want.end()) set[a.name] = a.to; return profile_set(set) ? "true" : "false";
}
std::string bench_words(const std::string& name)      /* fits into one message of a chat (2000 letters) */
{
    static const std::map<std::string, const char*> k_maps = { { "suburbs", "Sunsprings" }, { "park", "Thrills and Spills Park" }, { "rooftops", "Skyline" }, { "city", "Diesel City" }, { "canals", "Watkyns Harbor" }, { "chase", "Diablo Pass" }, { "times", "Metro Square" }, { "arena", "Black Rock Stadium" } };
    const BenchRun r = stored(name); const auto pc = [&](const char* n) { const auto i = r.pc.find(n); return i == r.pc.end() ? std::string("?") : i->second; }; char b[260]; snprintf(b, sizeof b, "Scrapyard Engine %s benchmark, %s\r\nScore %d   %.1f fps   1%% low %.1f\r\n", pc("version").c_str(), r.when.c_str(), bench_score(r), bench_fps(r), bench_low(r)); std::string o = b;
    for (auto& m : r.maps) { const auto k = k_maps.find(m.map); const std::string held = bench_limit(m); snprintf(b, sizeof b, "%s: %.1f fps, 1%% low %.1f, %.1f ms (99%% under %.1f), processor %.0f%%, card %.0f%%, held back by %s, card memory %.1f GB, memory %.1f GB\r\n", k == k_maps.end() ? m.map.c_str() : k->second, m.fps, m.low, m.ms, m.p99, 100 * std::max(0., m.cpu), 100 * std::max(0., m.gpu), held == "gpu" ? "the card" : held == "cpu" ? "the processor" : held == "both" ? "both" : "?", m.vram, m.ram); o += b; if (m.front < .95) o += "  (another window was in front for a part of it)\r\n"; if (m.others > .1) { snprintf(b, sizeof b, "  (other programs used %.0f%% of the processor)\r\n", 100 * m.others); o += b; } }
    o += "PC: " + pc("cpu") + ", " + pc("threads") + " threads, " + pc("memory") + "; " + pc("card") + ", driver " + pc("driver") + "; " + pc("windows") + "\r\nShown at " + std::to_string(r.w) + " x " + std::to_string(r.h) + ". Settings:"; if (r.set.empty()) o += " as they come"; for (auto& [n, v] : r.set) if (counts(n) && o.size() < 1800) o += " " + n + "=" + v; return o + "\r\n";
}
std::string bench_delete(const std::string& name) { std::error_code ec; fs::remove(file(name), ec); if (ec) throw Error("The result could not be deleted."); return bench(); }
}
