/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* A crosshair of the player's own: TM_CROSSHAIR=<name> of a ready-made one (src/crosshair_draw.h) or of build\crosshairs\<name>.crosshair,
 * TM_CROSSHAIR_SIZE=<percent>. Unset: the title's own.
 *
 * The title's crosshair is a model that stands in the match, 20 units before the camera; func_000D86D0 puts it there once a frame
 * (object +0x38 = the model, model +0xF bit 0x80 = to be seen, object +0x60 = its place before the camera). Its place on the screen is worked out here
 * when the title begins to draw its HUD, and handed to the renderer under a number that travels in the HUD's marks
 * (src/hud.cpp), so ours lies in the same frame as the picture it belongs to. The title's own is made invisibly small.
 * Only with one view on the screen, and only the common crosshair (RING below): some special weapons bring one of another kind and keep it. */
#include "crosshair.h"
#include "crosshair_draw.h"
#if defined(TM_TITLE_BCES01400)
#include "ppu_recomp.h"
#include "hud.h"
#include <atomic>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <stdio.h>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
namespace fs = std::filesystem;
extern "C" void rsx_live_draw_aim_at(unsigned mark, float x, float y, int state);
extern "C" int  rsx_live_draw_aim_set(const void* rgba, unsigned w, unsigned h);
extern "C" void rsx_live_draw_aim_on(int on);
extern "C" unsigned rsx_live_draw_aim_height(void);

namespace {
constexpr uint32_t CAMERAS = 0x01A05D70u, VIEWS = 0x01A05D14u, PAUSED = 0x017B0D18u;      /* +0, +2: the match stands still */
/* The title has seven of them, 0x90 apart from 0x00FCEAE0 on, one kind each. These two are what a match shows nearly always: the ring that all common
 * weapons share (it jumps to an opponent and turns red), and the small dot that stays where the side arm shoots. */
constexpr uint32_t RING = 0x00FCED20u, DOT = 0x00FCEDB0u;
std::mutex s_lock; std::string s_name; crosshair::Design s_design;      /* under the lock */
std::atomic<int> s_size{ 100 }, s_changes{ 1 }; std::atomic<bool> s_ours{ false }; bool s_test;
bool s_fresh, s_near; ULONGLONG s_placed; unsigned s_mark;   /* the title's thread only */

fs::path folder() { wchar_t exe[MAX_PATH]; const DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH); return n && n < MAX_PATH ? fs::path(exe).parent_path() / L"crosshairs" : fs::path(L"crosshairs"); }
bool find(const std::string& name, crosshair::Design* d)
{
    for (auto& r : crosshair::READY) if (name == r.name) return crosshair::parse(r.code, d);
    if (name.find_first_of("\\/:*?\"<>|") != std::string::npos || name[0] == '.') return false;
    std::ifstream f(folder() / (name + ".crosshair"), std::ios::binary); if (!f) return false;
    std::string t(1 << 16, 0); f.read(t.data(), (std::streamsize)t.size()); t.resize((size_t)f.gcount()); return crosshair::parse(t, d);
}
float real(uint32_t a) { const uint32_t v = vm_read32(a); float f; memcpy(&f, &v, 4); return f; }

/* 0..1 of the picture. +0x60: the place as the camera sees it: right, forward, up. (Not the model's place in the world with the view's matrix: by the time
 * the HUD is drawn the camera has moved on, and in turns ours was up to 15 points beside the title's.) The matrix only gives the angle of view. */
bool on_screen(uint32_t object, uint32_t cam, bool still, float* x, float* y)
{
    const uint32_t m = cam + (still ? 0x140u : 0x100u); const auto wide = [&](uint32_t c) { const float a = real(m + c), b = real(m + 0x10u + c), d = real(m + 0x20u + c); return std::sqrt(a * a + b * b + d * d); };
    const float ahead = real(object + 0x64u); if (!(ahead > 0.01f)) return false;
    *x = .5f + .5f * wide(0) * real(object + 0x60u) / ahead; *y = .5f - .5f * wide(4) * real(object + 0x68u) / ahead; return true;
}
void hand_over()      /* the picture, when it or the window has changed */
{
    static int seen; static unsigned tall; const int c = s_changes.load(); const unsigned h = rsx_live_draw_aim_height(); if ((c == seen && h == tall) || !h) return;
    crosshair::Design d; bool ours; { std::lock_guard<std::mutex> l(s_lock); d = s_design; ours = s_ours; }
    if (ours) {
        const double k = h / 720. * s_size / 100; const crosshair::Picture a = crosshair::draw(d, k, false), b = crosshair::draw(d, k, true); std::vector<uint8_t> both((size_t)a.w * 2 * a.h * 4);
        for (int y = 0; y < a.h; y++) { memcpy(&both[(size_t)y * a.w * 8], &a.rgba[(size_t)y * a.w * 4], (size_t)a.w * 4); memcpy(&both[(size_t)y * a.w * 8 + (size_t)a.w * 4], &b.rgba[(size_t)y * a.w * 4], (size_t)a.w * 4); }
        if (!rsx_live_draw_aim_set(both.data(), (unsigned)a.w, (unsigned)a.h)) return;      /* the renderer is not ready: again next time */
        fprintf(stderr, "[crosshair] %d x %d for a picture %u high\n", a.w, a.h, h); }
    rsx_live_draw_aim_on(ours); seen = c; tall = h;
}
}

std::vector<std::string> tm_crosshair_names(void)
{
    std::vector<std::string> v, own; for (auto& r : crosshair::READY) v.push_back(r.name);
    std::error_code ec; for (auto& e : fs::directory_iterator(folder(), ec)) if (e.path().extension() == L".crosshair") { std::string n; bool plain = true; for (wchar_t c : e.path().stem().wstring()) { plain &= c > 31 && c < 127; n += (char)c; } if (plain) own.push_back(n); }
    std::sort(own.begin(), own.end()); v.insert(v.end(), own.begin(), own.end()); return v;
}
bool tm_crosshair_design(const std::string& name, crosshair::Design* d) { return !name.empty() && find(name, d); }
void tm_crosshair_set(const char* name)
{
    crosshair::Design d; const std::string n = name ? name : ""; const bool ok = !n.empty() && find(n, &d);
    if (!n.empty() && !ok) fprintf(stderr, "[crosshair] there is no crosshair \"%s\": the title's own is shown\n", n.c_str());
    { std::lock_guard<std::mutex> l(s_lock); s_name = n; s_design = d; s_ours = ok; } s_changes++;
}
void tm_crosshair_size(int percent) { percent = std::min(std::max(percent, 50), 300); if (s_size.exchange(percent) != percent) s_changes++; }
void tm_crosshair_init(void)
{
    if (const char* e = getenv("TM_CROSSHAIR_SIZE")) if (*e) tm_crosshair_size(atoi(e));
    if (const char* e = getenv("TM_CROSSHAIR")) if (*e) tm_crosshair_set(e);
    const char* t = getenv("TM_CROSSHAIR_TEST"); s_test = t && *t == '1';      /* both are drawn, ours over the title's */
}
bool tm_crosshair_takes(unsigned object, unsigned view) { return s_ours && !s_test && view == 0 && (object == RING || (object == DOT && s_near)) && vm_read32(VIEWS) == 1; }
void tm_crosshair_place(unsigned object, unsigned view)
{
    if (object == RING && view == 0) { s_fresh = true; s_placed = GetTickCount64(); }
}
unsigned tm_crosshair_mark(void)
{
    hand_over(); s_near = s_near && s_mark; if (!s_ours || vm_read32(VIEWS) != 1) return s_mark = 0;
    const bool still = vm_read8(PAUSED) || vm_read8(PAUSED + 2u);
    const uint32_t node = vm_read32(RING + 0x38u), dot = vm_read32(DOT + 0x38u), cam = vm_read32(CAMERAS);
    if (!node || !cam || !(vm_read8(node + 0xFu) & 0x80) || !tm_hud_get(TM_HUD_ALL) || !tm_hud_get(TM_HUD_AIM)) return s_mark = 0;
    if (!s_fresh) { if (!still && GetTickCount64() - s_placed > 500) s_mark = 0; return s_mark; }      /* one place a frame; it stays while the match stands still */
    s_fresh = false; s_mark = 0; float x, y, u, v;
    if (!on_screen(RING, cam, still, &x, &y)) return 0;
    s_near = dot && on_screen(DOT, cam, still, &u, &v) && std::fabs(u - x) * 1280 < 12 && std::fabs(v - y) * 720 < 12;      /* the dot in the middle of ours: not two of them */
    const auto target = [](uint32_t p, uint32_t at) { const uint32_t t = vm_read32(p); return t && vm_read32(t + at); };
    static unsigned next; next = next % 255u + 1u; s_mark = next;
    rsx_live_draw_aim_at(s_mark, x, y, target(RING + 0x3Cu, 0x3D4u) || target(RING + 0x40u, 8u));
    return s_mark;
}
#else
std::vector<std::string> tm_crosshair_names(void) { return {}; }
bool tm_crosshair_design(const std::string&, crosshair::Design*) { return false; }
void tm_crosshair_set(const char*) {}
void tm_crosshair_size(int) {}
void tm_crosshair_init(void) {}
#endif
