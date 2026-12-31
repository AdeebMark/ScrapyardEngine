/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The title's cameras: photo mode and the camera of a replay (wide windows and the field of view: wide_view.cpp).
 *
 * A camera (0x0066xxxx): +0x080 view matrix, +0x0C0 its place in the world (rows right, forward, up, position; z is up),
 * +0x100 / +0x140 view x projection of the frame before / of this one, +0x2E0 the place as it was asked for (+0x33A = 1: work
 * it out), +0x320 shape (height / width), +0x324 field of view across in degrees, +0x328 up and down, +0x32C its tangent
 * (+0x339 = 1: work it out). func_0066E808(camera) does what is marked. The views' cameras are at 0x01A05D70 (one a view);
 * func_00658E60 copies them at the start of the drawing into the renderer's table 0x01912290 (4 x 0x2D70). */
#if defined(TM_TITLE_BCES01400)
#include "ppu_recomp.h"
#include "our_cars.h"
extern "C" int tm_network_match(void);      /* menu_mouse.cpp: with players on other machines */
#include "rate_fix.h"
#include "replay_world.h"
#include "bench.h"
#include "game_menu.h"
#include "editor.h"
#include "wide_view.h"
int tm_edit_wanted(); void tm_edit_opened();      /* replay.cpp */
extern "C" void tm_world_clock(void);
#include <atomic>
#include <bit>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <thread>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <mutex>
#include <vector>
#include <wincodec.h>
#include <wrl/client.h>
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

void func_0066E808_lifted(ppu_context* ctx); void func_00658E60_lifted(ppu_context* ctx); void func_004DF010_lifted(ppu_context* ctx);
void func_0066E808(ppu_context* ctx); void func_0066E8C8(ppu_context* ctx);

extern "C" int (*g_rsx_window_key_hook)(int key);                              /* rsx_null_backend.c */
extern "C" void (*cellPad_taken_hook)(uint32_t port, uint16_t* button);        /* cellPad.c */
extern "C" void rsx_live_draw_hide_over(int on);                               /* rsx_live_draw.c */
extern "C" void rsx_live_draw_output_size(uint32_t* w, uint32_t* h);
extern "C" int rsx_live_draw_menu_set(const void* rgba, uint32_t w, uint32_t h, float shade);
extern "C" void rsx_live_draw_menu_on(int on);
extern "C" int cellPad_keyboard_active(void);
extern "C" { extern volatile int g_tm_gpu_postfx; }

namespace {
constexpr uint32_t CAMERAS = 0x01A05D70u, LAYOUT = 0x01A05D10u, PAUSED = 0x017B0D18u;
float rf(uint32_t at) { return std::bit_cast<float>(vm_read32(at)); }
void wf(uint32_t at, float number) { vm_write32(at, std::bit_cast<uint32_t>(number)); }
bool there(uint32_t p) { return p >= 0x10000u && p < 0x50000000u; }

/* ---- photo mode: F5 in a match. The match stands still, the camera flies, only the view is drawn. ---- */
std::atomic<int> s_wish{ 0 }, s_wish_editor{ 0 };                  /* asked for (a key) */
bool s_photo; uint32_t s_cam; uint8_t s_own[0x340]; double s_pos[3], s_yaw, s_pitch, s_zoom; LARGE_INTEGER s_last;
std::atomic<uint32_t> s_pad{ 0x80808080u }; std::atomic<uint32_t> s_buttons{ 0 };      /* the controller while it flies the camera */
std::atomic<uint32_t> s_test_car{ 0 }; std::atomic<ULONGLONG> s_drove{ 0 };           /* when a vehicle was last moved: a match runs */
bool s_key_cam, s_key_was, s_mouse;

HWND window() { static HWND w; if (!w || !IsWindow(w)) { struct F { static BOOL CALLBACK f(HWND h, LPARAM p) { DWORD id; GetWindowThreadProcessId(h, &id); RECT r;
    if (id == GetCurrentProcessId() && IsWindowVisible(h) && GetClientRect(h, &r) && r.right > 300) { *(HWND*)p = h; return FALSE; } return TRUE; } }; w = nullptr; EnumWindows(F::f, (LPARAM)&w); } return w; }

/* The bar that says what this is and which key does what. It goes after some seconds and comes back with a movement; it is never in a picture.
 * The editor's bar and the settings menu are drawn into the same sheet, so this one keeps away while one of them is open. */
constexpr int SHOWN = 6000; std::atomic<ULONGLONG> s_touched{ 0 }, s_note_until{ 0 }; std::atomic<bool> s_saving{ false }; std::mutex s_bar_lock; std::string s_note;
void bar()
{
    PhotoPanel was; uint32_t ww = 0, wh = 0; bool shown = false; std::vector<uint8_t> px;
    for (;; Sleep(30)) {
        const ULONGLONG t = GetTickCount64(); const bool other = tm_game_menu_open() || (s_photo && editor_on()); const bool word = t < s_note_until, on = s_photo;
        std::lock_guard<std::mutex> l(s_bar_lock);
        if (other) { shown = false; continue; }
        if (s_saving || !(word || (on && t - s_touched < SHOWN))) { if (shown) rsx_live_draw_menu_on(0); shown = false; continue; }
        PhotoPanel p; p.on = on; p.keys = cellPad_keyboard_active() != 0; { static const char* const st = getenv("TM_PAD_STYLE"); p.xbox = st && !_stricmp(st, "xbox"); } if (word) p.note = s_note;
        uint32_t w = 0, h = 0; rsx_live_draw_output_size(&w, &h); if (w < 64 || h < 64 || w > 4096 || h > 4096) continue;
        if (shown && p == was && w == ww && h == wh) continue;
        const PerfPicture o = photo_panel_draw(p, (int)w, (int)h); px.assign((size_t)w * h * 4, 0); const int x0 = ((int)w - o.w) / 2, y0 = (int)h - o.h - (int)h / 45;
        for (int y = 0; y < o.h; y++) if (y0 + y >= 0 && x0 >= 0 && x0 + o.w <= (int)w) memcpy(&px[((size_t)(y0 + y) * w + x0) * 4], &o.rgba[(size_t)y * o.w * 4], (size_t)o.w * 4);
        if (rsx_live_draw_menu_set(px.data(), w, h, 0)) { rsx_live_draw_menu_on(1); shown = true; was = p; ww = w; wh = h; }
    }
}
void bar_begins() { static std::atomic<bool> once{ false }; if (!once.exchange(true)) std::thread(bar).detach(); }
void note(const char* what, int ms = 3000) { { std::lock_guard<std::mutex> l(s_bar_lock); s_note = what; } s_note_until = GetTickCount64() + ms; bar_begins(); }

/* pictures\<time>.png beside the exe */
void save_picture()
{
    static std::atomic<bool> busy{ false }; if (busy.exchange(true)) return;
    s_saving = true;
    std::thread([] {
        using Microsoft::WRL::ComPtr; bool ok = false; std::wstring path; const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        Sleep(180);      /* until the bar has gone from the screen */
        const HWND h = window(); RECT r; wchar_t exe[MAX_PATH]; const DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH);
        if (h && GetClientRect(h, &r) && r.right > 0 && r.bottom > 0 && n && n < MAX_PATH) {
            path.assign(exe, n); path = path.substr(0, path.rfind(L'\\') + 1) + L"pictures"; CreateDirectoryW(path.c_str(), nullptr);
            SYSTEMTIME t; GetLocalTime(&t); wchar_t f[80]; swprintf(f, 80, L"\\%04d-%02d-%02d %02d-%02d-%02d-%03d.png", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds); path += f;
            const HDC dc = GetDC(h), m = CreateCompatibleDC(dc); const HBITMAP b = CreateCompatibleBitmap(dc, r.right, r.bottom); const HGDIOBJ old = SelectObject(m, b);
            const BOOL drawn = PrintWindow(h, m, 3 /* the client area, as the screen has it */); SelectObject(m, old);
            ComPtr<IWICImagingFactory> w; ComPtr<IWICBitmap> bmp; ComPtr<IWICStream> s; ComPtr<IWICBitmapEncoder> e; ComPtr<IWICBitmapFrameEncode> fr; WICPixelFormatGUID px = GUID_WICPixelFormat24bppBGR;
            ok = drawn && SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&w))) && SUCCEEDED(w->CreateBitmapFromHBITMAP(b, nullptr, WICBitmapIgnoreAlpha, &bmp)) &&
                SUCCEEDED(w->CreateStream(&s)) && SUCCEEDED(s->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) && SUCCEEDED(w->CreateEncoder(GUID_ContainerFormatPng, nullptr, &e)) &&
                SUCCEEDED(e->Initialize(s.Get(), WICBitmapEncoderNoCache)) && SUCCEEDED(e->CreateNewFrame(&fr, nullptr)) && SUCCEEDED(fr->Initialize(nullptr)) && SUCCEEDED(fr->SetSize(r.right, r.bottom)) &&
                SUCCEEDED(fr->SetPixelFormat(&px)) && SUCCEEDED(fr->WriteSource(bmp.Get(), nullptr)) && SUCCEEDED(fr->Commit()) && SUCCEEDED(e->Commit());
            DeleteObject(b); DeleteDC(m); ReleaseDC(h, dc);
        }
        if (SUCCEEDED(co)) CoUninitialize();
        fprintf(stderr, ok ? "[photo] saved %ls\n" : "[photo] the picture could not be saved: %ls\n", path.c_str()); MessageBeep(ok ? MB_OK : MB_ICONERROR); note(ok ? "PICTURE SAVED" : "THE PICTURE COULD NOT BE SAVED"); s_saving = false; busy = false;
    }).detach();
}

void on_pad(uint32_t port, uint16_t* b)        /* the title gets a controller nobody touches */
{
    if (const unsigned press = port == 0 && !s_photo ? editor_press() : 0) { b[2] = press & 0xFF; b[3] = press >> 8 & 0xFF; b[4] = b[5] = b[6] = b[7] = 128; for (int i = 8; i < 20; i++) b[i] = 0; if (press & 0x20) b[8] = 255; if (press & 0x80) b[9] = 255; if (press & 0x4000) b[14] = 255; /* how hard: the title's menus want it, too */ return; }
    static bool held; if (!s_photo) { if (!held) return; if (b[2] | b[3]) { b[2] = b[3] = 0; b[4] = b[5] = b[6] = b[7] = 128; return; } held = false; return; }      /* the button that ended it must not fire */
    held = true;
    if (port == 0) { s_pad = (uint32_t)(b[6] & 255) << 24 | (b[7] & 255) << 16 | (b[4] & 255) << 8 | (b[5] & 255);
        const uint32_t now = b[2] | b[3] << 8, was = s_buttons.exchange(now); if (!cellPad_keyboard_active() && editor_on()) { static const struct { uint32_t b; int act; } acts[] = { { 0x4000, ED_TAKE }, { 0x2000, ED_LEAVE }, { 0x8000, ED_GROUND }, { 0x1000, ED_SAVE }, { 0x400, ED_UNDO }, { 0x800, ED_KIND }, { 1, ED_OWN }, { 0x80, ED_TYPE_LESS }, { 0x20, ED_TYPE_MORE } };
            for (const auto& a : acts) if (now & ~was & a.b) editor_act(a.act); }
        else if (!cellPad_keyboard_active()) { if (now & ~was & 0x4000u) save_picture(); if (now & ~was & 0x2000u) s_wish = 1; } }
    b[2] = b[3] = 0; b[4] = b[5] = b[6] = b[7] = 128; for (int i = 8; i < 20; i++) b[i] = 0;
}

void run(ppu_context* ctx, void (*f)(ppu_context*), uint32_t r3, double f1 = 0)      /* the title's function, and its registers as they were */
{
    static thread_local ppu_context keep; memcpy(&keep, ctx, sizeof keep); ctx->gpr[3] = r3; ctx->fpr[1] = f1; f(ctx); memcpy(ctx, &keep, sizeof keep);
}
constexpr uint32_t TABLE = 0x01912290u, TABLE_NEXT = 0x00F4A448u;
bool paused() { return vm_read8(PAUSED) || vm_read8(PAUSED + 2); }
void end(ppu_context* ctx)
{
    editor_close();
    if (s_cam == vm_read32(CAMERAS)) {
        memcpy(vm_base + s_cam + 0x2E0, s_own + 0x0C0, 0x40); vm_write8(s_cam + 0x33Au, 1); uint32_t v; memcpy(&v, s_own + 0x324, 4); v = _byteswap_ulong(v); float fov; memcpy(&fov, &v, 4);
        run(ctx, func_0066E8C8, s_cam, fov); run(ctx, func_0066E808, s_cam); memcpy(vm_base + s_cam + 0x100, vm_base + s_cam + 0x140, 0x40); }
    s_photo = false; vm_write8(PAUSED, 0); rsx_live_draw_hide_over(0); fprintf(stderr, "[photo] off\n");
}
/* The replay in the world has a camera of its own (replay_world.cpp); the match goes on under it. The title moves its own once more
 * at each step, and the drawing reads that one, so every time it is worked out the place is ours (func_0066E808). */
bool s_world_on; double s_world_place[4][3]; uint8_t s_world_before[0x40], s_world_now[0x40]; bool s_world_cut;
void world_place(uint32_t cam) { for (uint32_t r = 0; r < 4; r++) for (uint32_t i = 0; i < 4; i++) wf(cam + 0x2E0u + 16 * r + 4 * i, i < 3 ? (float)s_world_place[r][i] : r == 3); vm_write8(cam + 0x33Au, 1); }
void world_put(ppu_context* ctx, uint32_t cam)
{
    world_place(cam); run(ctx, func_0066E808, cam); if (s_world_cut) memcpy(s_world_before, vm_base + cam + 0x140, 0x40); memcpy(vm_base + cam + 0x100, s_world_before, 0x40); memcpy(s_world_now, vm_base + cam + 0x140, 0x40);      /* the picture before, for the motion blur */
}
double axis(uint32_t v);
bool world_view(ppu_context* ctx, uint32_t cam)
{
    bool& on = s_world_on; static LARGE_INTEGER last; static bool mouse; LARGE_INTEGER q, hz; QueryPerformanceCounter(&q); QueryPerformanceFrequency(&hz); const double dt = fmin(.1, (double)(q.QuadPart - last.QuadPart) / hz.QuadPart); last = q;
    double look[4] = { 0, 0, 0, 1 }, tx = 0, ty = 0; const HWND w = window(); const bool front = w && GetForegroundWindow() == w && !tm_game_menu_open(); const auto key = [&](int k) { return front && (GetAsyncKeyState(k) & 0x8000) ? 1.0 : 0.0; };
    if (on && !tm_bench_on()) {
        const bool keys = cellPad_keyboard_active(); const uint32_t p = keys ? 0x80808080u : s_pad.load(), b = keys ? 0 : s_buttons.load();
        look[0] = axis(p >> 24) + key('D') - key('A'); look[1] = -axis(p >> 16) + key('W') - key('S'); look[2] = key('E') - key('Q') + (b >> 9 & 1) - (b >> 8 & 1); look[3] = key(VK_SHIFT) ? 4 : key(VK_CONTROL) ? .2 : 1;
        tx = (axis(p >> 8) + key(VK_RIGHT) - key(VK_LEFT)) * 1.8 * dt; ty = (-axis(p) + key(VK_UP) - key(VK_DOWN)) * 1.4 * dt;
        if (front) { RECT r; GetClientRect(w, &r); POINT m{ r.right / 2, r.bottom / 2 }, now; ClientToScreen(w, &m); if (GetCursorPos(&now)) { if (mouse) { tx += (now.x - m.x) * .0022; ty -= (now.y - m.y) * .0022; } SetCursorPos(m.x, m.y); } mouse = true; } else mouse = false;
    }
    const bool use = there(cam) && world_camera(look, tx, ty, dt, cam, s_world_place, s_world_cut); if (use != on) { on = use; mouse = false; rsx_live_draw_hide_over(on ? tm_bench_on() ? 2 : 1 : 0); } if (!on) return false;
    memcpy(s_world_before, s_world_now, 0x40); world_put(ctx, cam); return true;
}
double axis(uint32_t v) { const double d = ((int)(v & 255) - 128) / 127.0; return fabs(d) < .2 ? 0 : (d - copysign(.2, d)) / .8; }
void fly(ppu_context* ctx)
{
    static ULONGLONG ready; if (const int why = tm_edit_wanted()) {      /* the launcher's "Edit in the game": as soon as the match has run for a second; 2: loaded again with a saved design */
        const uint32_t c = vm_read32(CAMERAS); const ULONGLONG t = GetTickCount64(); if (!there(c) || vm_read32(LAYOUT) || vm_read8(PAUSED) || vm_read8(PAUSED + 2) || t - s_drove > 300) ready = 0; else if (!ready) ready = t; else if (t - ready > (why == 2 ? 300 : 1000)) { ready = 0; if (why == 1) { s_wish_editor = 1; s_wish = 1; } tm_edit_opened(); } }
    const uint32_t cam = vm_read32(CAMERAS); static bool world; if (world_playing()) { world = true; s_wish = 0; world_view(ctx, cam); return; } if (world) { world = false; world_view(ctx, 0); }
    if (s_wish.exchange(0)) {
        if (s_photo && s_wish_editor.exchange(0)) { if (editor_on()) editor_act(ED_LEAVE); else editor_open(); }
        else if (s_photo) { if (editor_on()) editor_act(ED_LEAVE); else end(ctx); return; }
        else {
        const bool editor = s_wish_editor.exchange(0);
        if (!there(cam) || vm_read32(LAYOUT) || vm_read8(PAUSED) || vm_read8(PAUSED + 2) || GetTickCount64() - s_drove > 300) { fprintf(stderr, "[photo] only while a match with one player's view runs\n"); note(editor ? "MAP EDITOR: ONLY IN A RUNNING MATCH OF ONE PLAYER" : "PHOTO MODE: ONLY IN A RUNNING MATCH OF ONE PLAYER"); s_wish_editor = 0; return; }
        s_cam = cam; memcpy(s_own, vm_base + cam, sizeof s_own); for (int i = 0; i < 3; i++) s_pos[i] = rf(cam + 0xF0u + 4u * i);
        s_yaw = atan2(rf(cam + 0xD4u), rf(cam + 0xD0u)); s_pitch = asin(fmax(-1, fmin(1, rf(cam + 0xD8u)))); s_zoom = 1; QueryPerformanceCounter(&s_last); s_photo = true; s_mouse = false; s_pad = 0x80808080u;
        rsx_live_draw_hide_over(1); fprintf(stderr, "[photo] on\n"); s_touched = GetTickCount64(); s_note_until = 0; bar_begins(); if (editor) editor_open(); }
    }
    if (!s_photo) return;
    if (cam != s_cam) { editor_loaded(); s_photo = false; vm_write8(PAUSED, 0); rsx_live_draw_hide_over(0); fprintf(stderr, "[photo] off: the match is over\n"); return; }
    LARGE_INTEGER q, hz; QueryPerformanceCounter(&q); QueryPerformanceFrequency(&hz); const double dt = fmin(.1, (double)(q.QuadPart - s_last.QuadPart) / hz.QuadPart); s_last = q;
    const HWND w = window(); const bool front = w && GetForegroundWindow() == w && !tm_game_menu_open(); const auto key = [&](int k) { return front && (GetAsyncKeyState(k) & 0x8000) ? 1.0 : 0.0; };
    s_key_cam = cellPad_keyboard_active(); const uint32_t p = s_key_cam ? 0x80808080u : s_pad.load(), b = s_key_cam ? 0 : s_buttons.load();      /* the keys arrive as a controller, too */
    double side = axis(p >> 24), ahead = -axis(p >> 16), look_x = axis(p >> 8), look_y = -axis(p), up = ((b >> 9 & 1) ? 1 : 0) - ((b >> 8 & 1) ? 1 : 0);
    side += key('D') - key('A'); ahead += key('W') - key('S'); up += key('E') - key('Q'); look_x += key(VK_RIGHT) - key(VK_LEFT); look_y += key(VK_UP) - key(VK_DOWN);
    const bool edit = editor_on(); double zoom = key('X') - key('Z') + (edit ? 0 : ((b >> 11 & 1) ? 1 : 0) - ((b >> 10 & 1) ? 1 : 0));
    static const bool still = getenv("TM_PHOTO_TEST") != nullptr;
    if (front && !still) {      /* the mouse turns it; the pointer is held in the middle */
        RECT r; GetClientRect(w, &r); POINT m{ r.right / 2, r.bottom / 2 }, now; ClientToScreen(w, &m); if (GetCursorPos(&now)) { if (s_mouse) { if (now.x != m.x || now.y != m.y) s_touched = GetTickCount64(); s_yaw -= (now.x - m.x) * .0022 / s_zoom; s_pitch -= (now.y - m.y) * .0022 / s_zoom; } SetCursorPos(m.x, m.y); } s_mouse = true; } else s_mouse = false;
    if (side || ahead || up || look_x || look_y || zoom || s_key_cam != s_key_was) s_touched = GetTickCount64();
    s_key_was = s_key_cam;
    const double fast = key(VK_SHIFT) ? 4 : key(VK_CONTROL) ? .2 : 1; s_zoom = fmax(.6, fmin(8, s_zoom * exp(zoom * dt)));
    s_yaw -= look_x * 1.8 * dt / s_zoom; s_pitch = fmax(-1.55, fmin(1.55, s_pitch + look_y * 1.4 * dt / s_zoom));
    if (const char* t = getenv("TM_PHOTO_TEST")) { static FILETIME last; WIN32_FILE_ATTRIBUTE_DATA a; if (GetFileAttributesExA(t, GetFileExInfoStandard, &a) && CompareFileTime(&a.ftLastWriteTime, &last)) { last = a.ftLastWriteTime;      /* testing: "yaw pitch ahead up zoom", degrees and units; "car angle distance height zoom": looks at the player's vehicle, 0 = from behind, 90 = from its right side; "eye x y z  x y z zoom": stands at the first place, looks at the second */
        if (FILE* f = fopen(t, "r")) { double y, i, g, u, z, to[3]; if (fscanf(f, "eye %lf %lf %lf %lf %lf %lf %lf", &y, &i, &g, &to[0], &to[1], &to[2], &z) == 7) { const double at[3] = { y, i, g }; for (int k = 0; k < 3; k++) { s_pos[k] = at[k]; to[k] -= at[k]; } s_yaw = atan2(to[1], to[0]); s_pitch = atan2(to[2], hypot(to[0], to[1])); s_zoom = z; } else if (rewind(f), fscanf(f, "car %lf %lf %lf %lf", &y, &g, &u, &z) == 4) { if (const uint32_t c = s_test_car) { const double a = y / 57.29578, hx = rf(c + 0x100u), hy = rf(c + 0x104u), bx = -hx * cos(a) + hy * sin(a), by = -hy * cos(a) - hx * sin(a); s_pos[0] = rf(c + 0x120u) + g * bx; s_pos[1] = rf(c + 0x124u) + g * by; s_pos[2] = rf(c + 0x128u) + u; s_yaw = atan2(-by, -bx); s_pitch = atan2(-u, g); s_zoom = z; } } else if (rewind(f), fscanf(f, "%lf %lf %lf %lf %lf", &y, &i, &g, &u, &z) == 5) { s_yaw += y / 57.29578; s_pitch = i / 57.29578; s_pos[0] += g * cos(s_yaw); s_pos[1] += g * sin(s_yaw); s_pos[2] += u; s_zoom = z; } fclose(f); } } }
    const double cy = cos(s_yaw), sy = sin(s_yaw), cp = cos(s_pitch), sp = sin(s_pitch), v = 40 * fast * dt, m[4][4] = { { sy, -cy, 0, 0 }, { cy * cp, sy * cp, sp, 0 }, { -cy * sp, -sy * sp, cp, 0 }, {} };
    for (int i = 0; i < 3; i++) s_pos[i] += v * (m[0][i] * side + m[1][i] * ahead + (i == 2 ? up : 0));
    for (uint32_t r = 0; r < 4; r++) for (uint32_t i = 0; i < 4; i++) wf(cam + 0x2E0u + 16 * r + 4 * i, (float)(r < 3 ? m[r][i] : i < 3 ? s_pos[i] : 1));
    vm_write8(cam + 0x33Au, 1); uint32_t own; memcpy(&own, s_own + 0x324, 4); own = _byteswap_ulong(own); float fov; memcpy(&fov, &own, 4);
    run(ctx, func_0066E8C8, cam, 2 * 57.29578 * atan(tan(fov / 57.29578 / 2) / s_zoom)); run(ctx, func_0066E808, cam);
    memcpy(vm_base + cam + 0x100, vm_base + cam + 0x140, 0x40);      /* standing still for the motion blur */
    if (edit) {
        EditorEye e; for (int i = 0; i < 3; i++) { e.at[i] = s_pos[i]; e.right[i] = m[0][i]; e.ahead[i] = m[1][i]; e.up[i] = m[2][i]; } e.high = rf(cam + 0x32Cu); e.across = e.high / fmax(.05, rf(cam + 0x320u)); bool saved = false;
        const double turn = key('R') - key('T') + (b >> 7 & 1) - (b >> 5 & 1), reach = key('2') - key('1') + (b >> 4 & 1) - (b >> 6 & 1);
        if (editor_frame(e, turn, reach, dt, !tm_game_menu_open(), saved)) end(ctx); }
}
/* The settings menu (game_menu.cpp) is open: a match nobody from outside plays in stands still. */
void menu_pause()
{
    static bool mine; const bool want = tm_game_menu_open() && !s_photo && !world_playing() && !tm_network_match();
    if (!mine && want && !paused() && GetTickCount64() - s_drove < 300) mine = true; else if (mine && !want) { mine = false; vm_write8(PAUSED, 0); }
    if (mine) vm_write8(PAUSED, 1);
}
int (*s_key_next)(int);
int on_key(int k)
{
    if (k == VK_F5) { s_wish = 1; return 1; }
    if (k == VK_F12) { s_wish_editor = 1; s_wish = 1; return 1; }
    if (s_photo && editor_on()) {
        static const struct { int key, act; } acts[] = { { VK_SPACE, ED_TAKE }, { 'G', ED_GROUND }, { VK_DELETE, ED_OWN }, { VK_BACK, ED_OWN }, { 'U', ED_UNDO }, { VK_TAB, ED_KIND }, { 'R', ED_TYPE_MORE }, { 'T', ED_TYPE_LESS }, { VK_RETURN, ED_SAVE }, { VK_ESCAPE, ED_LEAVE } };
        for (const auto& a : acts) if (k == a.key) { editor_act(a.act); return 1; } }
    if (s_photo && (k == VK_RETURN || k == VK_SPACE || k == 'P')) { save_picture(); return 1; }
    return s_key_next ? s_key_next(k) : 0;
}
}

void tm_camera_test_car(uint32_t body) { s_test_car = body; }      /* cheats.cpp: the vehicle of the player here, for TM_PHOTO_TEST */
extern "C" void tm_camera_drove(void) { s_drove = GetTickCount64(); }      /* cheats.cpp: a vehicle was moved */
extern "C" unsigned long long tm_camera_drove_at(void) { return s_drove; }      /* perf_panel.cpp */
extern "C" void tm_camera_pad(const uint16_t* b) { s_pad = (uint32_t)(b[6] & 255) << 24 | (b[7] & 255) << 16 | (b[4] & 255) << 8 | (b[5] & 255); s_buttons = b[2] | b[3] << 8; }      /* the controller during a replay */
void tm_online_frame(void);      /* online.cpp */
void tm_chat_frame(ppu_context* ctx);      /* chat.cpp */
void func_004DF010(ppu_context* ctx) { tm_online_frame(); tm_our_cars_frame(); tm_chat_frame(ctx); tm_world_clock(); if (s_photo) vm_write8(PAUSED, 1); menu_pause(); func_004DF010_lifted(ctx); tm_rate_clock(); tm_wide_step(ctx, GetTickCount64() - s_drove, paused()); }
void func_0066E808(ppu_context* ctx)      /* a camera's matrices, from its place and its lens */
{
    const uint32_t cam = (uint32_t)ctx->gpr[3];
    if (s_world_on && world_playing() && cam == vm_read32(CAMERAS)) world_place(cam);
    func_0066E808_lifted(ctx);
}
void func_00658E60(ppu_context* ctx)
{
    static const bool test = getenv("TM_PHOTO_TEST") != nullptr; if (test && !s_photo && GetFileAttributesA(getenv("TM_PHOTO_TEST")) != INVALID_FILE_ATTRIBUTES) s_wish = 1;
    fly(ctx); const uint32_t base = TABLE + (vm_read32(TABLE_NEXT) & 3u) * 0x2D70u; func_00658E60_lifted(ctx); const uint32_t n = vm_read32(base + 4u);
    if (s_world_on && n) { s_world_cut = false; world_put(ctx, base + 0x20u); }
    tm_wide_drawn(base + 0x20u, 0x340u, n, paused());
}
void tm_photo_note(const char* what) { note(what, 4000); }      /* editor.cpp */
extern "C" int tm_camera_photo(void) { s_wish = 1; return 1; }
extern "C" int tm_camera_editor(void) { s_wish_editor = 1; s_wish = 1; return 1; }
extern "C" void tm_camera_init(void) { tm_camera_options(getenv("TM_WIDE"), getenv("TM_FOV")); s_key_next = g_rsx_window_key_hook; g_rsx_window_key_hook = on_key; cellPad_taken_hook = on_pad; }
#else
extern "C" void tm_camera_init(void) {}
extern "C" int tm_camera_photo(void) { return 0; }
extern "C" int tm_camera_editor(void) { return 0; }
extern "C" unsigned long long tm_camera_drove_at(void) { return 0; }
#endif
