/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The performance display (F10, RSX_SHOW_FPS): a small panel in the launcher's look, dark steel with a fire
 * edge and the Oswald letters. Drawn here on a thread of its own a few times a second; the renderer only lays
 * the finished picture over the frame (ps3recomp rsx_overlay.h).
 *
 *   RSX_SHOW_FPS=0 off, 1 frames a second, 2 also the slowest 1 %, a graph, processor, graphics card, memory
 *   RSX_PERF_CORNER=tl|tr|bl|br   (default tl)
 *
 * tools: `perf_panel_test` in tools/dev/perf_panel_test.cpp draws it into a picture without the game. */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <psapi.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <mutex>
#include <vector>
#include "hud_font.h"
#include "perf_panel.h"
#include "voice.h"
#include "game_menu.h"
#include "editor.h"
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "pdh.lib")
#pragma comment(lib, "psapi.lib")

namespace {
struct Rgb { float r, g, b; };
constexpr Rgb hex(uint32_t v) { return { (v >> 16 & 255) / 255.f, (v >> 8 & 255) / 255.f, (v & 255) / 255.f }; }
Rgb mix(Rgb a, Rgb b, float t) { return { a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t }; }
/* the launcher's colours: launcher/ui/style.css */
const Rgb FIRE0 = hex(0xffc857), FIRE1 = hex(0xff8a24), FIRE2 = hex(0xf4611a), SOFT = hex(0xadb4bc), WHITE = hex(0xeef1f4), BAD = hex(0xff5a3c), EDGE = hex(0x5b636b);
Rgb fire(float t) { return t < .48f ? mix(FIRE0, FIRE1, t / .48f) : mix(FIRE1, FIRE2, (t - .48f) / .52f); }

struct Canvas {
    int w, h; std::vector<float> px;               /* colour times alpha, alpha */
    Canvas(int w_, int h_) : w(w_), h(h_), px((size_t)w_ * h_ * 4) {}
    void put(int x, int y, Rgb c, float a) {
        if (x < 0 || y < 0 || x >= w || y >= h || a <= 0) return;
        float* p = &px[((size_t)y * w + x) * 4]; a = std::min(a, 1.f);
        p[0] = c.r * a + p[0] * (1 - a); p[1] = c.g * a + p[1] * (1 - a); p[2] = c.b * a + p[2] * (1 - a); p[3] = a + p[3] * (1 - a);
    }
};

/* How much of a pixel lies inside a rectangle with cut corners, as the launcher's dock buttons have them. */
float cut_box(float x, float y, float x0, float y0, float x1, float y1, float cut)
{
    const float dx = std::max(x0 - x, x - x1), dy = std::max(y0 - y, y - y1);
    const float cx = std::min(x - x0, x1 - x), cy = std::min(y - y0, y1 - y);
    const float d = std::max({ dx, dy, (cut - cx - cy) * .7071f });
    return std::clamp(.5f - d, 0.f, 1.f);
}

HFONT font(int px, bool bold)
{
    static bool loaded; static std::vector<std::pair<int, HFONT>> have;
    if (!loaded) { DWORD n; loaded = true; AddFontMemResourceEx((void*)k_oswald500, sizeof k_oswald500, nullptr, &n); AddFontMemResourceEx((void*)k_oswald700, sizeof k_oswald700, nullptr, &n); }
    const int key = px * 2 + bold;
    for (auto& f : have) if (f.first == key) return f.second;
    HFONT f = CreateFontW(-px, 0, 0, 0, bold ? 700 : 500, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_ONLY_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, bold ? L"Oswald" : L"Oswald Medium");
    have.push_back({ key, f });
    return f;
}

/* Text by its baseline. right: x is its right end. Colour by height within the capital letters (0 top, 1 bottom). */
template <class C> int text(Canvas& cv, const std::wstring& s, int x, int base, int px, bool bold, bool right, C colour)
{
    static std::mutex one; std::lock_guard<std::mutex> l(one);      /* the performance display and the replay's panel are drawn by different threads */
    static HDC dc = CreateCompatibleDC(nullptr);
    SelectObject(dc, font(px, bold));
    SIZE z; GetTextExtentPoint32W(dc, s.c_str(), (int)s.size(), &z); TEXTMETRICA m; GetTextMetricsA(dc, &m);
    if (z.cx <= 0 || z.cy <= 0) return 0;
    BITMAPINFO bi = {}; bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = z.cx + 2; bi.bmiHeader.biHeight = -z.cy; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    uint32_t* bits = nullptr; HBITMAP b = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void**)&bits, nullptr, 0);
    if (!b) return 0;
    HGDIOBJ old = SelectObject(dc, b); memset(bits, 0, (size_t)(z.cx + 2) * z.cy * 4);
    SetTextColor(dc, 0xFFFFFF); SetBkMode(dc, TRANSPARENT); TextOutW(dc, 0, 0, s.c_str(), (int)s.size()); GdiFlush();
    const int x0 = right ? x - z.cx : x, y0 = base - m.tmAscent; const float cap = px * .81f;
    for (int j = 0; j < z.cy; j++) for (int i = 0; i < z.cx + 2; i++)
        if (const uint32_t v = bits[(size_t)j * (z.cx + 2) + i] & 255) cv.put(x0 + i, y0 + j, colour(std::clamp((y0 + j - (base - cap)) / cap, 0.f, 1.f)), v / 255.f);
    SelectObject(dc, old); DeleteObject(b);
    return z.cx;
}
template <class C> int text(Canvas& cv, const std::string& s, int x, int base, int px, bool bold, bool right, C colour) { return text(cv, std::wstring(s.begin(), s.end()), x, base, px, bold, right, colour); }      /* our own words: plain letters */
int text(Canvas& cv, const std::string& s, int x, int base, int px, bool bold, bool right, Rgb c) { return text(cv, s, x, base, px, bold, right, [c](float) { return c; }); }

std::string num(const char* f, double v) { char b[32]; snprintf(b, sizeof b, f, v); return b; }
}

PerfPicture perf_panel_draw(const PerfNumbers& n, int level, int screen_h)
{
    const float k = std::max(1.f, screen_h / 900.f);                    /* one size on every screen */
    auto S = [k](float v) { return (int)std::lround(v * k); };
    const bool full = level > 1;
    Canvas cv(S(full ? 176.f : 82.f), S(full ? 118.f : 36.f));
    const float cut = 7 * k, line = std::max(1.f, k);
    for (int y = 0; y < cv.h; y++) for (int x = 0; x < cv.w; x++) {
        const float px = x + .5f, py = y + .5f, t = (float)y / cv.h;
        const float out = cut_box(px, py, 0, 0, (float)cv.w, (float)cv.h, cut), in = cut_box(px, py, line, line, cv.w - line, cv.h - line, cut);
        cv.put(x, y, EDGE, out * .75f);
        if (in > 0) { cv.put(x, y, mix(hex(0x24282c), hex(0x101214), std::min(1.f, t * 1.3f)), in * .9f); if (y <= (int)(line + .5f)) cv.put(x, y, WHITE, in * .12f); }
        if (px < 3 * k) cv.put(x, y, fire(t), out);                     /* the fire edge */
    }
    const float want = n.target > 0 ? (float)n.target : 60.f;
    const auto by_rate = [&](double fps) { return fps >= want * .92 ? 0 : fps >= want * .75 ? 1 : 2; };
    const int pad = S(12), base = S(28);
    const int how = by_rate(n.fps);
    const int wide = text(cv, num("%.0f", n.fps), pad, base, S(25), true, false, [how](float t) { return how == 2 ? BAD : fire(t); });
    text(cv, "FPS", pad + wide + S(5), base, S(11), false, false, SOFT);
    if (full) {
        const int r = cv.w - S(11);
        text(cv, num("%.1f MS", n.ms), r, S(16), S(10), false, true, SOFT);
        const int w1 = text(cv, n.low > 0 ? num("%.0f", n.low) : std::string("-"), r, S(28), S(12), true, true, n.low > 0 && by_rate(n.low) == 2 ? BAD : WHITE);
        text(cv, "1% LOW", r - w1 - S(4), S(28), S(10), false, true, SOFT);
        /* the last frames: 0 to two and a half times the frame's time */
        const int x0 = pad, x1 = r, y0 = S(37), y1 = S(69), count = (int)n.frames.size(); const float due = 1000.f / want, top = due * 2.5f;
        for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) cv.put(x, y, hex(0x0b0d0f), .55f);
        for (int x = x0; x < x1 && count > 1; x++) {
            const int a = (int)((int64_t)(x1 - 1 - x) * count / (x1 - x0)), b = std::max(a + 1, (int)((int64_t)(x1 - x) * count / (x1 - x0)));
            float ms = 0; for (int i = a; i < b && i < count; i++) ms = std::max(ms, n.frames[i]);
            const float high = std::min(1.f, ms / top) * (y1 - y0); const bool late = ms > due * 1.5f;
            for (int y = y0; y < y1; y++) {
                const float cover = std::clamp(high - (y1 - 1 - y), 0.f, 1.f), t = (float)(y1 - y) / (y1 - y0);
                cv.put(x, y, late ? BAD : fire(1 - t), cover * (late ? .95f : .35f + .6f * t / std::max(.05f, high / (y1 - y0))));
            }
        }
        for (int x = x0; x < x1; x++) if ((x - x0) / S(3) % 2 == 0) cv.put(x, y1 - (int)(due / top * (y1 - y0)), WHITE, .3f);
        const auto cell = [&](int col, int row, const char* name, double part, const std::string& value) {
            const int half = (r - pad - S(12)) / 2, x = pad + col * (half + S(12)), b = S(row ? 107.f : 86.f), bar = b + S(4), e = x + half;
            text(cv, name, x, b, S(10), false, false, SOFT); text(cv, value, e, b, S(11), true, true, part > .95 ? FIRE0 : WHITE);
            const int fill = (int)std::lround(std::clamp(part, 0., 1.) * half);
            for (int y = bar; y < bar + std::max(2, S(2)); y++) for (int i = 0; i < half; i++) { if (i < fill) cv.put(x + i, y, mix(FIRE2, FIRE0, (float)i / half), 1); else cv.put(x + i, y, hex(0x434950), .8f); }
        };
        const auto percent = [](double v) { return v < 0 ? std::string("-") : num("%.0f%%", v * 100); };
        cell(0, 0, "CPU", n.cpu, percent(n.cpu)); cell(1, 0, "GPU", n.gpu, percent(n.gpu));
        cell(0, 1, "RAM", n.ram_all > 0 ? n.ram / n.ram_all : 0, num("%.1f GB", n.ram)); cell(1, 1, "VRAM", n.vram_all > 0 ? n.vram / n.vram_all : 0, num("%.1f GB", n.vram));
    }
    PerfPicture p; p.w = cv.w; p.h = cv.h; p.rgba.resize(cv.px.size());
    for (size_t i = 0; i < cv.px.size(); i++) p.rgba[i] = (uint8_t)std::lround(std::clamp(cv.px[i], 0.f, 1.f) * 255);
    return p;
}

PerfPicture replay_panel_draw(const ReplayPanel& p, int screen_h)
{
    const float k = std::max(.8f, screen_h / 900.f); auto S = [k](float v) { return (int)std::lround(v * k); };
    if (p.badge) {
        Canvas cv(S(236), S(34)); const float cut = 8 * k, line = std::max(1.f, k);
        for (int y = 0; y < cv.h; y++) for (int x = 0; x < cv.w; x++) { const float px = x + .5f, py = y + .5f, out = cut_box(px, py, 0, 0, (float)cv.w, (float)cv.h, cut), in = cut_box(px, py, line, line, cv.w - line, cv.h - line, cut);
            cv.put(x, y, EDGE, out * .75f); if (in > 0) cv.put(x, y, mix(hex(0x24282c), hex(0x101214), (float)y / cv.h), in * .85f);
            cv.put(x, y, BAD, std::clamp(6.5f * k - hypotf(px - 20 * k, py - cv.h / 2.f), 0.f, 1.f)); }
        text(cv, "REPLAY", S(34), S(24), S(20), true, false, [](float t) { return fire(t); });
        char b[48]; snprintf(b, sizeof b, "%d:%02d / %d:%02d", (int)p.at / 60, (int)p.at % 60, (int)p.length / 60, (int)p.length % 60); text(cv, b, cv.w - S(14), S(23), S(15), false, true, WHITE);
        PerfPicture o; o.w = cv.w; o.h = cv.h; o.rgba.resize(cv.px.size()); for (size_t i = 0; i < cv.px.size(); i++) o.rgba[i] = (uint8_t)std::lround(std::clamp(cv.px[i], 0.f, 1.f) * 255);
        return o;
    }
    const bool plain = p.offer && !p.film && !p.world; const std::string key = !p.key.empty() ? p.key : p.keys ? "ESC" : p.xbox ? "B" : "CIRCLE"; float words = 0;      /* words only: as wide as they are */
    if (plain) { Canvas probe(1, 1); const auto wide = [&](const std::string& s, int size) { return s.empty() ? 0 : text(probe, s, 0, 0, size, true, false, WHITE); }; words = (wide(p.note, S(19)) + (p.action.empty() ? 0 : wide(key, S(13)) + wide(p.action, S(13)))) / k + (p.note.empty() ? 0 : 22) + (p.action.empty() ? 12 : 40); }
    Canvas cv(S(plain ? words : !p.offer ? p.world ? 700.f : 640.f : p.film && p.world ? 420.f : p.film || p.world ? 250.f : 330.f), S(p.offer ? 44.f : 78.f)); const float cut = 9 * k, line = std::max(1.f, k);
    for (int y = 0; y < cv.h; y++) for (int x = 0; x < cv.w; x++) {
        const float px = x + .5f, py = y + .5f, t = (float)y / cv.h, out = cut_box(px, py, 0, 0, (float)cv.w, (float)cv.h, cut), in = cut_box(px, py, line, line, cv.w - line, cv.h - line, cut);
        cv.put(x, y, EDGE, out * .75f); if (in > 0) cv.put(x, y, mix(hex(0x24282c), hex(0x101214), std::min(1.f, t * 1.3f)), in * .92f);
    }
    const auto cap = [&](const std::string& s, int x, int base) {      /* a key: its width comes from the letters */
        Canvas probe(1, 1); const int w = text(probe, s, 0, 0, S(13), true, false, WHITE) + S(12), y0 = base - S(15), y1 = base + S(4);
        for (int y = y0; y < y1; y++) for (int i = 0; i < w; i++) { const float in = cut_box(i + .5f, y - y0 + .5f, 0, 0, (float)w, (float)(y1 - y0), 3 * k); cv.put(x + i, y, mix(hex(0x5b636b), hex(0x32383e), (float)(y - y0) / (y1 - y0)), in); }
        text(cv, s, x + S(6), base, S(13), true, false, WHITE); return x + w + S(6);
    };
    const auto clock = [](double s) { char b[24]; snprintf(b, sizeof b, "%d:%02d", (int)s / 60, (int)s % 60); return std::string(b); };
    if (p.offer) {
        int x = S(14); const auto word = [&](const std::string& s) { x += S(4); x += text(cv, s, x, S(30), S(19), true, false, [](float t) { return fire(t); }) + S(16); };
        if (p.film) { x = cap(p.keys ? "F4" : p.xbox ? "VIEW" : "SELECT", x, S(29)); word(p.note.empty() ? "WATCH THE REPLAY" : p.note); }
        if (!p.film && !p.world) { if (!p.note.empty()) word(p.note); if (!p.action.empty()) { x = cap(key, x, S(29)); text(cv, p.action, x, S(29), S(13), false, false, SOFT); } }
        if (p.world) { x = cap(p.keys ? "F3" : p.xbox ? "Y" : "TRIANGLE", x, S(29)); word("3D REPLAY"); }
    }
    else {
        const int x0 = (int)(cv.w * REPLAY_BAR), x1 = cv.w - x0, y0 = S(34), y1 = y0 + S(6); const double len = std::max(.01, p.length);
        for (int x = x0; x < x1; x++) for (int y = y0; y < y1; y++) { const double f = (double)(x - x0) / (x1 - x0); if (f <= p.at / len) cv.put(x, y, mix(FIRE2, FIRE0, (float)f), 1); else cv.put(x, y, hex(0x434950), .9f); }
        for (double m : p.marks) { const int x = x0 + (int)(m / len * (x1 - x0)); for (int y = y0 - S(4); y < y1 + S(4); y++) for (int i = 0; i < std::max(2, S(2)); i++) cv.put(x + i, y, WHITE, .95f); }
        int x = x0 + text(cv, clock(p.at), x0, S(23), S(17), true, false, [](float t) { return fire(t); }); text(cv, " / " + clock(p.length), x, S(23), S(13), false, false, SOFT);
        std::string how = !p.note.empty() ? p.note : p.paused ? "PAUSED" : p.speed == 1 ? p.world ? "REPLAY" : "" : num(p.speed < 1 ? "%.2fX" : "%.0fX", p.speed); if (!how.empty()) text(cv, how, x1, S(23), S(16), true, true, WHITE);
        x = x0; const int base = S(65);
        const auto item = [&](const char* key, const char* pad, const char* box, const char* what) { x = cap(p.keys ? key : p.xbox ? box : pad, x, base); x += text(cv, what, x, base, S(13), false, false, SOFT) + S(12); };
        if (p.world) { item("SPACE", "CROSS", "A", "PAUSE"); item("C V", "L1 R1", "LB RB", "VEHICLE"); item("F", "TRIANGLE", "Y", "FREE CAMERA"); item("1 2", "LEFT RIGHT", "LEFT RIGHT", "SPEED"); item("ESC", "CIRCLE", "B", "END"); }
        else { item("SPACE", "CROSS", "A", "PAUSE"); item("LEFT RIGHT", "LEFT RIGHT", "LEFT RIGHT", "5 S"); item("UP DOWN", "UP DOWN", "UP DOWN", "WRECKS"); item("Q E", "L1 R1", "LB RB", "SPEED"); item("S", "SQUARE", "X", "SAVE"); item("ESC", "CIRCLE", "B", "CLOSE"); }
    }
    PerfPicture o; o.w = cv.w; o.h = cv.h; o.rgba.resize(cv.px.size());
    for (size_t i = 0; i < cv.px.size(); i++) o.rgba[i] = (uint8_t)std::lround(std::clamp(cv.px[i], 0.f, 1.f) * 255);
    return o;
}

/* The editor's bar (editor.cpp). */
PerfPicture editor_panel_draw(const EditorPanel& p, int screen_w, int screen_h)
{
    const float k = std::min(std::max(1.f, screen_h / 900.f), (screen_w - 8) / 900.f); auto S = [k](float v) { return (int)std::lround(v * k); };
    Canvas cv(S(900), S(82)); const float cut = 9 * k, line = std::max(1.f, k);
    for (int y = 0; y < cv.h; y++) for (int x = 0; x < cv.w; x++) {
        const float px = x + .5f, py = y + .5f, t = (float)y / cv.h, out = cut_box(px, py, 0, 0, (float)cv.w, (float)cv.h, cut), in = cut_box(px, py, line, line, cv.w - line, cv.h - line, cut);
        cv.put(x, y, EDGE, out * .75f); if (in > 0) cv.put(x, y, mix(hex(0x24282c), hex(0x101214), std::min(1.f, t * 1.3f)), in * .88f); if (px < 4 * k) cv.put(x, y, fire(t), out); }
    const auto wide = [&](const std::string& s, int px, bool bold) { Canvas probe(1, 1); return text(probe, s, 0, 0, px, bold, false, WHITE); };
    text(cv, p.head, S(18), S(30), S(20), true, false, [](float t) { return fire(t); });
    if (p.note.empty()) text(cv, p.about, cv.w - S(16), S(28), S(14), false, true, SOFT); else text(cv, p.note, cv.w - S(16), S(29), S(16), true, true, WHITE);
    int x = S(18); const auto item = [&](const char* key, const char* pad, const char* box, const char* what, int base) {
        const std::string s = p.keys ? key : p.xbox ? box : pad; const int w = wide(s, S(12), true) + S(10), y0 = base - S(14), y1 = base + S(4);
        for (int y = y0; y < y1; y++) for (int i = 0; i < w; i++) cv.put(x + i, y, mix(hex(0x5b636b), hex(0x32383e), (float)(y - y0) / (y1 - y0)), cut_box(i + .5f, y - y0 + .5f, 0, 0, (float)w, (float)(y1 - y0), 3 * k));
        text(cv, s, x + S(5), base, S(12), true, false, WHITE); x += w + S(5); x += text(cv, what, x, base, S(12), false, false, SOFT) + S(11); };
    const int a = S(52), b = S(74);
    item("CLICK", "CROSS", "A", p.held ? "PUT DOWN" : "TAKE", a); item("R T", "LEFT RIGHT", "LEFT RIGHT", p.kind == 1 ? "OTHER KIND" : "TURN", a); item("1 2", "DOWN UP", "DOWN UP", "NEARER, FARTHER", a); item("G", "SQUARE", "X", "ON THE GROUND", a); item("DEL", "SELECT", "VIEW", "AS THE MAP HAS IT", a);
    x = S(18); item("TAB", "R1", "RB", "THINGS, PICK-UPS, STARTS", b); item("U", "L1", "LB", "UNDO", b); item("W A S D Q E", "L STICK L2 R2", "LS LT RT", "FLY", b); item("ENTER", "TRIANGLE", "Y", "SAVE AND PLAY", b); item("ESC", "CIRCLE", "B", "LEAVE", b);
    PerfPicture o; o.w = cv.w; o.h = cv.h; o.rgba.resize(cv.px.size()); for (size_t i = 0; i < cv.px.size(); i++) o.rgba[i] = (uint8_t)std::lround(std::clamp(cv.px[i], 0.f, 1.f) * 255);
    return o;
}

/* The bar of the photo mode (camera.cpp): what the keys do, or one word about what has just happened. */
PerfPicture photo_panel_draw(const PhotoPanel& p, int screen_w, int screen_h)
{
    const bool alone = !p.on; const int W = alone ? 560 : 900, H = alone ? 48 : 82;      /* a message without the photo mode */
    const float k = std::min(std::max(1.f, screen_h / 900.f), (screen_w - 8) / 900.f); auto S = [k](float v) { return (int)std::lround(v * k); };
    Canvas cv(S((float)W), S((float)H)); const float cut = 9 * k, line = std::max(1.f, k);
    for (int y = 0; y < cv.h; y++) for (int x = 0; x < cv.w; x++) {
        const float px = x + .5f, py = y + .5f, t = (float)y / cv.h, out = cut_box(px, py, 0, 0, (float)cv.w, (float)cv.h, cut), in = cut_box(px, py, line, line, cv.w - line, cv.h - line, cut);
        cv.put(x, y, EDGE, out * .75f); if (in > 0) cv.put(x, y, mix(hex(0x24282c), hex(0x101214), std::min(1.f, t * 1.3f)), in * .88f); if (px < 4 * k) cv.put(x, y, fire(t), out); }
    const auto wide = [&](const std::string& s, int px, bool bold) { Canvas probe(1, 1); return text(probe, s, 0, 0, px, bold, false, WHITE); };
    if (alone) text(cv, p.note, S(18), S(31), S(18), true, false, [](float t) { return fire(t); });
    else {
        text(cv, "PHOTO MODE", S(18), S(30), S(20), true, false, [](float t) { return fire(t); });
        if (p.note.empty()) text(cv, "THE MATCH STANDS STILL", cv.w - S(16), S(28), S(14), false, true, SOFT); else text(cv, p.note, cv.w - S(16), S(29), S(16), true, true, WHITE);
        int x = S(18); const auto item = [&](const char* key, const char* pad, const char* box, const char* what, int base) {
            const std::string s = p.keys ? key : p.xbox ? box : pad; if (s.empty()) return; const int w = wide(s, S(12), true) + S(10), y0 = base - S(14), y1 = base + S(4);
            for (int y = y0; y < y1; y++) for (int i = 0; i < w; i++) cv.put(x + i, y, mix(hex(0x5b636b), hex(0x32383e), (float)(y - y0) / (y1 - y0)), cut_box(i + .5f, y - y0 + .5f, 0, 0, (float)w, (float)(y1 - y0), 3 * k));
            text(cv, s, x + S(5), base, S(12), true, false, WHITE); x += w + S(5); x += text(cv, what, x, base, S(12), false, false, SOFT) + S(14); };
        const int a = S(52), b = S(74);
        item("ENTER", "CROSS", "A", "TAKE A PICTURE", a); item("F5", "CIRCLE", "B", "BACK TO THE MATCH", a); item("Z X", "L1 R1", "LB RB", "ZOOM", a); item("F12", "", "", "MAP EDITOR", a);
        x = S(18); item("W A S D", "LEFT STICK", "LEFT STICK", "MOVE", b); item("MOUSE", "RIGHT STICK", "RIGHT STICK", "LOOK", b); item("Q E", "L2 R2", "LT RT", "DOWN, UP", b); item("SHIFT CTRL", "", "", "FASTER, SLOWER", b);
    }
    PerfPicture o; o.w = cv.w; o.h = cv.h; o.rgba.resize(cv.px.size()); for (size_t i = 0; i < cv.px.size(); i++) o.rgba[i] = (uint8_t)std::lround(std::clamp(cv.px[i], 0.f, 1.f) * 255);
    return o;
}

/* A trophy (trophies.cpp): its picture, a cup in the colour of its grade, its name. */
PerfPicture trophy_draw(const TrophyCard& c, int screen_h)
{
    const float k = std::max(.8f, screen_h / 900.f); auto S = [k](float v) { return (int)std::lround(v * k); };
    const Rgb metal = c.grade == 'P' ? hex(0xb9d3ea) : c.grade == 'G' ? hex(0xf2c14e) : c.grade == 'S' ? hex(0xc3cad1) : c.grade ? hex(0xc47a43) : BAD;
    const auto colour = [&](float t) { return mix(mix(metal, WHITE, .35f), mix(metal, hex(0x101214), .25f), t); };
    const std::string small = c.grade == 'P' ? "PLATINUM TROPHY" : c.grade == 'G' ? "GOLD TROPHY" : c.grade == 'S' ? "SILVER TROPHY" : c.grade ? "BRONZE TROPHY" : "NO TROPHIES IN THIS MATCH";
    Canvas probe(1, 1); int size = S(21); const auto wide = [&] { return text(probe, c.name, 0, 0, size, true, false, [](float) { return WHITE; }); };
    int w = wide(); while (w > S(430) && size > S(13)) { size--; w = wide(); }
    const int left = c.grade ? S(118) : S(22), H = S(78); Canvas cv(std::max(left + std::min(w, S(430)) + S(26), S(320)), H); const float cut = 10 * k, line = std::max(1.f, k);
    for (int y = 0; y < cv.h; y++) for (int x = 0; x < cv.w; x++) {
        const float px = x + .5f, py = y + .5f, t = (float)y / cv.h, out = cut_box(px, py, 0, 0, (float)cv.w, (float)cv.h, cut), in = cut_box(px, py, line, line, cv.w - line, cv.h - line, cut);
        cv.put(x, y, EDGE, out * .8f); if (in > 0) { cv.put(x, y, mix(hex(0x24282c), hex(0x101214), std::min(1.f, t * 1.3f)), in * .94f); cv.put(x, y, metal, in * .16f * std::max(0.f, 1 - px / (170 * k))); }
        if (px < 4 * k) cv.put(x, y, c.grade ? colour(t) : fire(t), out); }
    if (c.grade) {
        const int x0 = S(14), y0 = S(11), n = S(56);       /* its picture, averaged down to this size */
        for (int y = -1; y <= n; y++) for (int x = -1; x <= n; x++) if (x < 0 || y < 0 || x == n || y == n) cv.put(x0 + x, y0 + y, metal, .8f);
        if (c.pw > 0 && c.ph > 0) for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) {
            const int ax = x * c.pw / n, bx = std::max(ax + 1, (x + 1) * c.pw / n), ay = y * c.ph / n, by = std::max(ay + 1, (y + 1) * c.ph / n); float s[4] = {}; const float all = 255.f * (bx - ax) * (by - ay);
            for (int j = ay; j < by; j++) for (int i = ax; i < bx; i++) for (int q = 0; q < 4; q++) s[q] += c.picture[((size_t)j * c.pw + i) * 4 + q];
            const float a = s[3] / all; if (a > 0) cv.put(x0 + x, y0 + y, { s[0] / all / a, s[1] / all / a, s[2] / all / a }, a); }
        /* the cup: bowl, handles, stem, foot; four samples to a pixel's side */
        const float cx = 94 * k, top = 24 * k, u = k; for (int y = 0; y < cv.h; y++) for (int x = (int)(cx - 18 * k); x < (int)(cx + 18 * k); x++) { int hit = 0;
            for (int s = 0; s < 16; s++) { const float px = (x + (s % 4 + .5f) / 4 - cx) / u, py = (y + (s / 4 + .5f) / 4 - top) / u, ax = fabsf(px);
                const bool bowl = py >= 0 && py <= 15 && ax < 9 * sqrtf(std::max(0.f, 1 - (py / 15.5f) * (py / 15.5f) * .94f)), stem = py > 14 && py < 23 && ax < 1.7f + (py > 20 ? (py - 20) : 0), foot = py >= 23 && py < 27 && ax < 7;
                const float d = hypotf(ax - 9.2f, py - 5); hit += bowl || stem || foot || (d > 2.9f && d < 5.2f && ax > 8); }
            cv.put(x, y, colour(std::clamp((y - top) / (27 * k), 0.f, 1.f)), hit / 16.f); } }
    text(cv, small, left, S(28), S(12), false, false, c.grade ? metal : SOFT); text(cv, c.name, left, S(57), size, true, false, [](float) { return WHITE; });
    PerfPicture o; o.w = cv.w; o.h = cv.h; o.rgba.resize(cv.px.size()); for (size_t i = 0; i < cv.px.size(); i++) o.rgba[i] = (uint8_t)std::lround(std::clamp(cv.px[i], 0.f, 1.f) * 255);
    return o;
}

/* The settings menu (game_menu.cpp). */
PerfPicture menu_draw(const MenuView& v, int screen_w, int screen_h, std::vector<MenuHit>* hits)
{
    constexpr float W = 780, H = 566;
    const float k = std::min({ (float)(std::max(1., screen_h / 900.) * v.size), (screen_w - 8) / W, (screen_h - 8) / H }); auto S = [k](float x) { return (int)std::lround(x * k); };
    Canvas cv(S(W), S(H)); const float cut = 14 * k, line = std::max(1.f, k), glass = (float)v.opacity; if (hits) hits->clear();
    const auto hit = [&](decltype(MenuHit::TAB) what, int i, int x0, int y0, int x1, int y1) { if (hits) hits->push_back({ what, i, x0, y0, x1, y1 }); };
    for (int y = 0; y < cv.h; y++) {
        const float t = (float)y / cv.h; const Rgb steel = v.full ? hex(0x101214) : mix(hex(0x24282c), hex(0x101214), std::min(1.f, t * 1.6f)); const bool ends = y < cut + 2 || y > cv.h - cut - 2;
        for (int x = 0; x < cv.w; x++) {
            const bool side = x < cut + 2 || x > cv.w - cut - 2; float out = 1, in = 1;
            if (ends || side) { out = cut_box(x + .5f, y + .5f, 0, 0, (float)cv.w, (float)cv.h, cut); in = cut_box(x + .5f, y + .5f, line, line, cv.w - line, cv.h - line, cut); }
            if (v.full) { cv.put(x, y, steel, glass); continue; }      /* the renderer lays the same shade round it */
            const float edge = out * (1 - in); cv.put(x, y, steel, in * glass); if (edge > 0) cv.put(x, y, EDGE, edge * .9f);
            if (x < 4 * k) cv.put(x, y, fire(t), out);
        }
    }
    const auto box = [&](int x0, int y0, int x1, int y1, float c, auto colour, float a) { for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) cv.put(x, y, colour((float)(y - y0) / (y1 - y0)), a * cut_box(x + .5f, y + .5f, (float)x0, (float)y0, (float)x1, (float)y1, c)); };
    const auto wide = [&](const std::string& s, int px, bool bold) { Canvas probe(1, 1); return text(probe, s, 0, 0, px, bold, false, WHITE); };
    const auto middle = [&](const std::string& s, int x0, int x1, int base, int px, bool bold, auto colour) { text(cv, s, (x0 + x1 - wide(s, px, bold)) / 2, base, px, bold, false, colour); };
    const auto plain = [](Rgb c) { return [c](float) { return c; }; }; const auto hot = [](float t) { return fire(t); }; const Rgb DARK = hex(0x140a04);
    const auto cap = [&](const std::string& s, int x, int base) { const int w = wide(s, S(12), true) + S(12); box(x, base - S(14), x + w, base + S(4), 3 * k, [](float t) { return mix(hex(0x5b636b), hex(0x32383e), t); }, 1); text(cv, s, x + S(6), base, S(12), true, false, WHITE); return x + w + S(6); };

    text(cv, "SETTINGS", S(26), S(43), S(30), true, false, hot);
    if (!v.note.empty()) { const int w = wide(v.note, S(14), true); box(cv.w - S(38) - w, S(19), cv.w - S(22), S(44), 5 * k, hot, 1); text(cv, v.note, cv.w - S(30), S(37), S(14), true, true, DARK); }
    { int x = S(26); const int y0 = S(57), y1 = S(85), n = (int)v.tabs.size(), gap = S(5), each = (cv.w - 2 * x - gap * (n - 1)) / std::max(1, n);
      for (int i = 0; i < n; i++, x += each + gap) { const bool on = i == v.tab; box(x, y0, x + each, y1, 6 * k, [on](float t) { return on ? fire(t) : mix(hex(0x3a4047), hex(0x24282c), t); }, on ? 1 : .85f); middle(v.tabs[i], x, x + each, y0 + S(20), S(16), true, plain(on ? DARK : WHITE)); hit(MenuHit::TAB, i, x, y0, x + each, y1); } }
    for (int i = 0; i < (int)v.rows.size() && i < MENU_ROWS; i++) {
        const MenuRow& r = v.rows[i]; const int x0 = S(26), x1 = cv.w - S(26), y0 = S(95.f + 32 * i), y1 = y0 + S(29), base = y0 + S(21); const bool on = i == v.row;
        box(x0, y0, x1, y1, 5 * k, [on](float t) { return on ? mix(hex(0x59626b), hex(0x3a4148), t) : hex(0x0b0d0f); }, on ? .95f : .35f * std::max(.6f, glass)); if (on) for (int y = y0; y < y1; y++) for (int x = x0; x < x0 + S(4); x++) cv.put(x, y, fire((float)(y - y0) / (y1 - y0)), cut_box(x + .5f, y + .5f, (float)x0, (float)y0, (float)x1, (float)y1, 5 * k));
        hit(MenuHit::ROW, i, x0, y0, x1, y1); text(cv, r.name, x0 + S(14), base, S(17), false, false, on ? WHITE : hex(0xd4d9de));
        const int a = S(338), b = S(608); middle(r.value, a, b, base, S(16), true, [&](float t) { return r.action || on ? fire(t) : WHITE; });
        const auto arrow = [&](int at, int dir, bool there) { for (int j = -S(6); j <= S(6); j++) for (int l = 0; l < S(8); l++) cv.put(at + dir * l, y0 + S(14.5f) + j, on ? FIRE0 : SOFT, (there ? 1.f : .18f) * std::clamp((8 * k - l) * .75f - fabsf((float)j) + .5f, 0.f, 1.f)); };
        if (!r.action) { arrow(a + S(10), -1, r.less); arrow(b - S(10), 1, r.more); hit(MenuHit::LESS, i, a - S(12), y0, a + S(34), y1); hit(MenuHit::MORE, i, b - S(34), y0, b + S(12), y1); }
        if (r.action) continue;
        if (r.waiting) { const int w = wide("RESTART TO USE", S(12), true); box(x1 - w - S(18), y0 + S(6), x1 - S(6), y1 - S(6), 3 * k, hot, 1); text(cv, "RESTART TO USE", x1 - S(12), base - S(2), S(12), true, true, DARK); }
        else text(cv, r.restart ? "NEEDS A RESTART" : "NO RESTART", x1 - S(12), base - S(1), S(12), false, true, r.restart ? FIRE1 : SOFT);
    }
    if (!v.shapes.empty()) {      /* the crosshairs themselves: all of them to choose from, and the chosen one as large as in the match */
        const int top = S(101.f + 32 * v.rows.size()), side = S(57), step = S(61);
        const auto tile = [&](int x0, int y0, int x1, int y1, bool on) {
            box(x0, y0, x1, y1, 5 * k, [on](float t) { return on ? fire(t) : hex(0x3a4148); }, 1); const int l = std::max(1, S(on ? 3 : 1));
            box(x0 + l, y0 + l, x1 - l, y1 - l, 4 * k, [](float t) { return mix(hex(0x6a727a), hex(0x4a5158), t); }, 1); };
        const auto shape = [&](const crosshair::Picture& p, int x0, int y0, int x1, int y1) {      /* in the middle, cut off at the edges */
            const int ax = (x0 + x1 - p.w) / 2, ay = (y0 + y1 - p.h) / 2;
            for (int y = std::max(0, y0 - ay); y < p.h && ay + y < y1; y++) for (int x = std::max(0, x0 - ax); x < p.w && ax + x < x1; x++) {
                const uint8_t* q = &p.rgba[((size_t)y * p.w + x) * 4]; if (!q[3]) continue; const float a = q[3] / 255.f; cv.put(ax + x, ay + y, { q[0] / 255.f / a, q[1] / 255.f / a, q[2] / 255.f / a }, a); } };
        const auto own = [&](int x0, int y0, int x1, int y1, int px) { const int m = (y0 + y1) / 2; middle("GAME'S", x0, x1, m - S(2), px, true, plain(WHITE)); middle("OWN", x0, x1, m + px, px, true, plain(WHITE)); };
        const int all = (int)v.shapes.size(), lines = (all + SHAPES_WIDE - 1) / SHAPES_WIDE;
        for (int i = v.shape_first * SHAPES_WIDE; i < all && i < (v.shape_first + SHAPES_HIGH) * SHAPES_WIDE; i++) {
            const int x0 = S(26) + i % SHAPES_WIDE * step, y0 = top + (i / SHAPES_WIDE - v.shape_first) * step, x1 = x0 + side, y1 = y0 + side; tile(x0, y0, x1, y1, i == v.shape); hit(MenuHit::SHAPE, i, x0, y0, x1, y1);
            if (!v.shapes[i].drawn) { own(x0, y0, x1, y1, S(13)); continue; }
            const crosshair::Design& d = v.shapes[i].design; const double full = crosshair::draw(d, 4, false).w / 4.; shape(crosshair::draw(d, std::min(1.2 * k, S(47) / full), false), x0 + S(3), y0 + S(3), x1 - S(3), y1 - S(3)); }
        if (lines > SHAPES_HIGH) { const int x0 = S(26) + SHAPES_WIDE * step, high = SHAPES_HIGH * step - (step - side), y0 = top + high * v.shape_first / lines, y1 = top + high * (v.shape_first + SHAPES_HIGH) / lines; box(x0, top, x0 + S(4), top + high, 0, plain(hex(0x0b0d0f)), .6f); box(x0, y0, x0 + S(4), y1, 0, hot, 1); }
        for (int n = 0; n < 2; n++) {
            const int x0 = S(528), x1 = cv.w - S(26), y0 = top + n * 2 * step, y1 = y0 + step + side; tile(x0, y0, x1, y1, false);
            if (v.shape >= 0 && v.shapes[v.shape].drawn) shape(crosshair::draw(v.shapes[v.shape].design, v.shape_k, n), x0 + S(2), y0 + S(2), x1 - S(2), y1 - S(2)); else own(x0, y0, x1, y1, S(16));
            text(cv, n ? "ON A TARGET" : "IN THE MATCH", x0 + S(8), y1 - S(7), S(12), true, false, WHITE); }
    }
    { std::string rest = v.about; for (char& c : rest) c = (char)toupper((unsigned char)c);      /* the font in the exe has no small letters */ int base = S(469);      /* two lines at most */
      for (int n = 0; n < 2 && !rest.empty(); n++, base += S(18)) { size_t end = rest.size(); while (end && wide(rest.substr(0, end), S(14), false) > cv.w - S(56)) { const size_t s = rest.rfind(' ', end - 1); if (s == std::string::npos || !s) break; end = s; } text(cv, rest.substr(0, end), S(28), base, S(14), false, false, hex(0xd4d9de)); rest.erase(0, end); while (!rest.empty() && rest[0] == ' ') rest.erase(0, 1); } }
    { const int n = (int)v.buttons.size(), gap = S(10), x = S(26), each = (cv.w - 2 * x - 2 * gap) / 3; int at = (cv.w - n * each - (n - 1) * gap) / 2;
      for (int i = 0; i < n; i++, at += each + gap) { const bool on = v.row < 0 && i == v.button; const int y0 = S(497), y1 = S(529); box(at, y0, at + each, y1, 8 * k, [on](float t) { return on ? fire(t) : mix(hex(0x434950), hex(0x24282c), t); }, 1); middle(v.buttons[i], at, at + each, y0 + S(23), S(18), true, plain(on ? DARK : WHITE)); hit(MenuHit::BUTTON, i, at, y0, at + each, y1); } }
    { int x = S(28); const int base = S(552); const auto key = [&](const char* a, const char* ps, const char* xb, const char* what) { x = cap(v.keys ? a : v.xbox ? xb : ps, x, base); x += text(cv, what, x, base, S(13), false, false, SOFT) + S(14); };
      key("UP DOWN", "UP DOWN", "UP DOWN", "CHOOSE"); key("LEFT RIGHT", "LEFT RIGHT", "LEFT RIGHT", "CHANGE"); key("Q E", "L1 R1", "LB RB", "PAGE"); key("ENTER", "CROSS", "A", "OK"); key("ESC", "CIRCLE", "B", "BACK"); key("F1", "L3 + R3", "LS + RS", "THIS MENU"); }
    PerfPicture o; o.w = cv.w; o.h = cv.h; o.rgba.resize(cv.px.size());
    for (size_t i = 0; i < cv.px.size(); i++) o.rgba[i] = (uint8_t)(std::clamp(cv.px[i], 0.f, 1.f) * 255 + .5f);
    return o;
}

/* The keyboard for a line of text (text_entry.cpp). */
PerfPicture entry_draw(const EntryView& v, int screen_w, int screen_h, std::vector<EntryHit>* hits)
{
    const float k = std::max(.5f, std::min(screen_w / 1280.f, screen_h / 720.f)); auto S = [k](float x) { return (int)std::lround(x * k); };
    Canvas cv(S(680), S(v.line ? 128 : 372)); const float line = std::max(1.f, k), cut = 10 * k; const Rgb DARK = hex(0x140a04); if (hits) hits->clear();
    for (int y = 0; y < cv.h; y++) for (int x = 0; x < cv.w; x++) {
        const float out = cut_box(x + .5f, y + .5f, 0, 0, (float)cv.w, (float)cv.h, cut), in = cut_box(x + .5f, y + .5f, line, line, cv.w - line, cv.h - line, cut);
        cv.put(x, y, EDGE, out); cv.put(x, y, mix(hex(0x24282c), hex(0x101214), std::min(1.f, 1.3f * y / cv.h)), in); if (x < 4 * k) cv.put(x, y, fire((float)y / cv.h), out); }
    const auto box = [&](int x0, int y0, int x1, int y1, float c, auto colour, float a) { for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) cv.put(x, y, colour((float)(y - y0) / (y1 - y0)), a * cut_box(x + .5f, y + .5f, (float)x0, (float)y0, (float)x1, (float)y1, c)); };
    const auto wide = [](const std::wstring& s, int px, bool bold) { Canvas probe(1, 1); return text(probe, s, 0, 0, px, bold, false, [](float) { return WHITE; }); };
    const int left = S(24), right = cv.w - S(24);
    std::wstring head = v.title; while (head.size() > 1 && wide(head, S(20), true) > right - left - S(80)) head.pop_back();
    text(cv, head, left, S(37), S(20), true, false, [](float t) { return fire(t); });
    text(cv, std::to_string(v.text.size()) + " / " + std::to_string(v.limit), right, S(36), S(14), false, true, v.text.size() >= v.limit ? FIRE1 : SOFT);
    {   /* the line itself; a long one is moved so that the cursor stays in sight */
        const int y0 = S(50), y1 = S(90), x0 = left + S(12), room = right - left - S(26), px = S(22); box(left, y0, right, y1, 5 * k, [](float) { return EDGE; }, 1); box(left + 1, y0 + 1, right - 1, y1 - 1, 5 * k, [](float) { return hex(0x0b0d0f); }, 1);
        size_t from = 0; while (from < v.cursor && wide(v.text.substr(from, v.cursor - from), px, false) > room) from++;
        std::wstring part = v.text.substr(from); while (!part.empty() && wide(part, px, false) > room) part.pop_back();
        text(cv, part, x0, S(78), px, false, false, [](float) { return WHITE; });
        if (v.blink) { const int x = x0 + wide(v.text.substr(from, v.cursor - from), px, false); for (int y = y0 + S(8); y < y1 - S(8); y++) for (int i = 0; i < std::max(2, S(2)); i++) cv.put(x + i, y, FIRE0, 1); }
    }
    const auto key = [&](int row, int col, int x0, int x1, const std::wstring& s, bool lit) {
        const int y0 = S(102.f + 44 * row), y1 = y0 + S(39), px = S(row == 4 ? 15 : 19); const bool on = row == v.row && col == v.col;
        box(x0, y0, x1, y1, 5 * k, [&](float t) { return on ? fire(t) : lit ? mix(hex(0x7a5a3a), hex(0x54391f), t) : mix(hex(0x434950), hex(0x2a2f34), t); }, 1);
        text(cv, s, (x0 + x1 - wide(s, px, true)) / 2, y0 + S(row == 4 ? 25 : 26), px, true, false, [on, &DARK](float) { return on ? DARK : WHITE; }); if (hits) hits->push_back({ row, col, x0, y0, x1, y1 }); };
    const int gap = S(5);
    if (!v.line) for (int r = 0; r < 4; r++) for (int c = 0; c < ENTRY_WIDE; c++) { const int all = right - left + gap; key(r, c, left + all * c / ENTRY_WIDE, left + all * (c + 1) / ENTRY_WIDE - gap, std::wstring(1, ENTRY_KEYS[v.shift][r][c]), false); }
    if (!v.line) { const wchar_t* names[ENTRY_LAST] = { L"CANCEL", L"SHIFT", L"SPACE", L"DELETE", L"OK" }; const float at[ENTRY_LAST + 1] = { 0, .18f, .34f, .66f, .82f, 1 }; const int all = right - left + gap;
      for (int c = 0; c < ENTRY_LAST; c++) key(4, c, left + (int)(all * at[c]), left + (int)(all * at[c + 1]) - gap, names[c], c == 1 && v.shift); }
    { int x = left; const int base = S(v.line ? 115 : 352); const auto word = [&](const char* a, const char* what) { const std::string s = a; const std::wstring n(s.begin(), s.end()); const int w = wide(n, S(12), true) + S(12);
        box(x, base - S(14), x + w, base + S(4), 3 * k, [](float t) { return mix(hex(0x5b636b), hex(0x32383e), t); }, 1); text(cv, s, x + S(6), base, S(12), true, false, WHITE); x += w + S(6); x += text(cv, what, x, base, S(13), false, false, SOFT) + S(16); };
      if (v.keys) { word("ENTER", "OK"); word("ESC", "CANCEL"); word("CTRL V", "PASTE"); }
      else { word(v.xbox ? "A" : "CROSS", "TYPE"); word(v.xbox ? "X" : "SQUARE", "DELETE"); word(v.xbox ? "Y" : "TRIANGLE", "SPACE"); word(v.xbox ? "LB" : "L1", "SHIFT"); word("START", "OK"); word(v.xbox ? "B" : "CIRCLE", "CANCEL"); } }
    const int above = v.line ? S(420) : 0; const size_t skip = (size_t)above * cv.w * 4;      /* the picture lies in the middle of the screen: nothing above it moves the line down */
    PerfPicture o; o.w = cv.w; o.h = cv.h + above; o.rgba.resize(skip + cv.px.size()); for (size_t i = 0; i < cv.px.size(); i++) o.rgba[skip + i] = (uint8_t)(std::clamp(cv.px[i], 0.f, 1.f) * 255 + .5f);
    return o;
}

/* Chat and voices over the match (chat.cpp): the newest line lowest, under it who speaks and our own microphone. */
PerfPicture talk_draw(const TalkView& v, int screen_w, int screen_h)
{
    const float k = std::max(.6f, std::min(screen_w / 1280.f, screen_h / 720.f)); auto S = [k](float x) { return (int)std::lround(x * k); };
    const auto wide = [](const std::wstring& s, int px, bool bold) { Canvas probe(1, 1); return text(probe, s, 0, 0, px, bold, false, [](float) { return WHITE; }); }; const auto plain = [](Rgb c) { return [c](float) { return c; }; };
    struct Row { std::wstring name, text; Rgb colour; bool voice; }; std::vector<Row> rows; const int px = S(17), most = S(520), step = S(27);
    for (const auto& l : v.lines) {      /* a long one goes on in the next row */
        std::wstring rest = l.text, name = l.name; int room = most - S(26) - (name.empty() ? 0 : wide(name, px, true) + S(10));
        while (!rest.empty()) { size_t n = rest.size(); while (n > 1 && wide(rest.substr(0, n), px, false) > room) { const size_t s = rest.rfind(L' ', n - 1); n = s != std::wstring::npos && s > 0 ? s : n - 1; } rows.push_back({ name, rest.substr(0, n), l.mine ? FIRE1 : FIRE0, false }); while (n < rest.size() && rest[n] == L' ') n++; rest.erase(0, n); name.clear(); room = most - S(26); } }
    for (const auto& s : v.speakers) rows.push_back({ s, L"SPEAKS", FIRE0, true });
    { const std::wstring key(v.key.begin(), v.key.end()); const Rgb c = v.mic == VOICE_SENDS ? FIRE0 : SOFT; const wchar_t* w = v.mic == VOICE_SENDS ? L"YOU SPEAK" : v.mic == VOICE_NONE ? L"NO MICROPHONE" : nullptr;
      if (w) rows.push_back({ L"", w, c, true }); else if (v.mic == VOICE_MUTED) rows.push_back({ L"", L"MICROPHONE OFF" + (key.empty() ? L"" : L", " + key + L" SWITCHES IT ON"), c, true });
      else if (v.mic == VOICE_READY && (v.open || !key.empty())) rows.push_back({ L"", v.open ? L"MICROPHONE ON" + (key.empty() ? L"" : L", " + key + L" SWITCHES IT OFF") : L"HOLD " + key + L" TO TALK", c, true }); }
    Canvas cv(most, std::max(1, (int)rows.size() * step));
    for (size_t i = 0; i < rows.size(); i++) {
        const Row& r = rows[i]; const int y0 = (int)i * step, y1 = y0 + step - S(3), base = y0 + S(18); int x = S(12);
        const int w = std::min(most, x + (r.voice ? S(18) : 0) + (r.name.empty() ? 0 : wide(r.name, px, true) + S(10)) + wide(r.text, px, false) + S(12));
        for (int y = y0; y < y1; y++) for (int i2 = 0; i2 < w; i2++) { const float in = cut_box(i2 + .5f, y - y0 + .5f, 0, 0, (float)w, (float)(y1 - y0), 5 * k); cv.put(i2, y, hex(0x101214), in * .72f); if (i2 < S(3)) cv.put(i2, y, r.colour, in); }
        if (r.voice) { for (int j = 0; j < 3; j++) { const int high = S(5 + 4.f * j); for (int y = 0; y < high; y++) for (int q = 0; q < S(3); q++) cv.put(x + S(5.f * j) + q, base - y, r.colour, 1); } x += S(18); }      /* three bars that grow */
        if (!r.name.empty()) x += text(cv, r.name, x, base, px, true, false, plain(r.colour)) + S(10); text(cv, r.text, x, base, px, false, false, plain(r.voice && r.name.empty() ? r.colour : WHITE)); }
    PerfPicture o; o.w = cv.w; o.h = cv.h; o.rgba.resize(cv.px.size()); for (size_t i = 0; i < cv.px.size(); i++) o.rgba[i] = (uint8_t)(std::clamp(cv.px[i], 0.f, 1.f) * 255 + .5f);
    return o;
}

/* What a page over the whole picture begins and ends with: its ground, and its form for the card. */
static void page_back(Canvas& cv)
{
    const int w = cv.w, h = cv.h; const float k = h / 720.f; auto S = [k](float v) { return (int)std::lround(v * k); };
    for (int y = 0; y < h; y++) { const float t = (float)y / h; const Rgb c = mix(hex(0x0b0c0e), mix(hex(0x1a1310), hex(0x2a1509), t), t * t); for (int x = 0; x < w; x++) { const float side = 2.f * x / w - 1; cv.put(x, y, mix(c, hex(0x060607), side * side * .7f), 1); } }
    for (int y = h - S(4); y < h; y++) for (int x = 0; x < w; x++) cv.put(x, y, fire((float)x / w), 1);
}
static std::vector<uint8_t> page_nv12(const Canvas& cv)
{
    const int w = cv.w, h = cv.h;
    std::vector<uint8_t> o((size_t)w * h * 3 / 2);      /* BT.709, 16 to 235 */
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { const float* c = &cv.px[((size_t)y * w + x) * 4]; o[(size_t)y * w + x] = (uint8_t)std::lround(16 + 219 * std::clamp(.2126f * c[0] + .7152f * c[1] + .0722f * c[2], 0.f, 1.f)); }
    for (int y = 0; y < h / 2; y++) for (int x = 0; x < w / 2; x++) {
        float c[3] = {}; for (int j = 0; j < 4; j++) { const float* q = &cv.px[((size_t)(y * 2 + j / 2) * w + x * 2 + j % 2) * 4]; for (int i = 0; i < 3; i++) c[i] += q[i] / 4; }
        const float l = .2126f * c[0] + .7152f * c[1] + .0722f * c[2]; uint8_t* u = &o[(size_t)w * h + (size_t)y * w + x * 2]; u[0] = (uint8_t)std::lround(128 + 224 * std::clamp((c[2] - l) / 1.8556f, -.5f, .5f)); u[1] = (uint8_t)std::lround(128 + 224 * std::clamp((c[0] - l) / 1.5748f, -.5f, .5f));
    }
    return o;
}
std::vector<uint8_t> replay_page_draw(const ReplayPage& p, int w, int h)
{
    Canvas cv(w, h); const float k = h / 720.f; auto S = [k](float v) { return (int)std::lround(v * k); };
    page_back(cv);
    const auto middle = [&](const std::string& s, int base, int px, bool bold, auto colour) { Canvas probe(1, 1); const int wide = text(probe, s, 0, 0, px, bold, false, WHITE); text(cv, s, (w - wide) / 2, base, px, bold, false, colour); return wide; };
    const bool list = !p.items.empty(); const int top = list ? S(215) : S(345);
    middle(p.title, top, S(58), true, [](float t) { return fire(t); });
    if (!p.about.empty()) middle(p.about, top + S(44), S(20), false, [](float) { return WHITE; });
    if (!list) for (int i = 0; i < 5; i++) for (int y = 0; y < S(8); y++) for (int x = 0; x < S(26); x++) { const float in = cut_box(x + .5f, y + .5f, 0, 0, 26 * k, 8 * k, 2 * k); cv.put(w / 2 + S((i - 2.5f) * 34 + 4) + x, top + S(82) + y, i == p.step % 5 ? FIRE0 : hex(0x434950), in); }
    for (int i = 0; i < (int)p.items.size(); i++) {
        const int bw = (int)(w * REPLAY_ITEM_WIDE), bh = (int)(h * REPLAY_ITEM_HIGH), x0 = (w - bw) / 2, y0 = (int)(h * (REPLAY_ITEM_TOP + REPLAY_ITEM_STEP * i)); const bool on = i == p.focus;
        for (int y = 0; y < bh; y++) for (int x = 0; x < bw; x++) { const float t = (float)y / bh, out = cut_box(x + .5f, y + .5f, 0, 0, (float)bw, (float)bh, 10 * k); cv.put(x0 + x, y0 + y, on ? fire(t) : mix(hex(0x3a4047), hex(0x1c2024), t), out); if (y < std::max(1, S(1))) cv.put(x0 + x, y0 + y, WHITE, out * .25f); }
        middle(p.items[i], y0 + bh / 2 + S(9), S(23), true, [on](float) { return on ? hex(0x140a04) : WHITE; });
    }
    const std::string foot = !p.note.empty() ? p.note : list ? p.keys ? "UP DOWN  CHOOSE      ENTER  OK" : p.xbox ? "UP DOWN  CHOOSE      A  OK" : "UP DOWN  CHOOSE      CROSS  OK" : p.keys ? "ESC  CANCEL" : p.xbox ? "B  CANCEL" : "CIRCLE  CANCEL";
    middle(foot, h - S(38), S(15), false, [](float) { return SOFT; });
    return page_nv12(cv);
}
std::vector<uint8_t> replay_list_draw(const ReplayListPage& p, int w, int h)
{
    Canvas cv(w, h); page_back(cv); const float k = h / 720.f; auto S = [k](float v) { return (int)std::lround(v * k); };
    const auto wide = [](const std::string& s, int px, bool bold) { Canvas probe(1, 1); return text(probe, s, 0, 0, px, bold, false, WHITE); }; const auto middle = [&](const std::string& s, int base, int px, bool bold, auto colour) { text(cv, s, (w - wide(s, px, bold)) / 2, base, px, bold, false, colour); };
    middle("REPLAYS", S(100), S(52), true, [](float t) { return fire(t); });
    const int all = (int)p.lines.size(); if (!all) middle("NO REPLAYS YET. EVERY CHALLENGE MATCH YOU PLAY IS KEPT HERE.", S(345), S(22), false, [](float) { return WHITE; });
    const int bw = (int)(w * REPLAY_LINE_WIDE), bh = (int)(h * REPLAY_LINE_HIGH), x0 = (w - bw) / 2;
    for (int i = p.first; i < std::min(all, p.first + REPLAY_LINES); i++) {
        const ReplayLine& l = p.lines[i]; const int y0 = (int)(h * (REPLAY_LINE_TOP + REPLAY_LINE_STEP * (i - p.first))); const bool on = i == p.focus;
        for (int y = 0; y < bh; y++) for (int x = 0; x < bw; x++) { const float t = (float)y / bh, out = cut_box(x + .5f, y + .5f, 0, 0, (float)bw, (float)bh, 10 * k); cv.put(x0 + x, y0 + y, on ? fire(t) : mix(hex(0x3a4047), hex(0x1c2024), t), out); if (y < std::max(1, S(1))) cv.put(x0 + x, y0 + y, WHITE, out * .25f); }
        const int base = y0 + bh / 2 + S(8); const auto ink = [on](Rgb c) { return [on, c](float) { return on ? hex(0x140a04) : c; }; };
        text(cv, l.map, x0 + S(24), base, S(21), true, false, ink(WHITE));
        if (!l.result.empty()) text(cv, l.result, x0 + bw * 40 / 100, base, S(19), true, false, ink(l.bad ? SOFT : l.result == "WON" ? FIRE0 : WHITE));
        text(cv, l.about, x0 + bw / 2, base, S(17), false, false, ink(WHITE)); if (l.kept) text(cv, "KEPT", x0 + bw * 73 / 100, base, S(16), true, false, ink(FIRE0));
        text(cv, l.made, x0 + bw - S(24) - wide(l.made, S(17), false), base, S(17), false, false, ink(SOFT)); }
    if (all > REPLAY_LINES) { const int y0 = (int)(h * REPLAY_LINE_TOP), high = (int)(h * (REPLAY_LINE_STEP * (REPLAY_LINES - 1) + REPLAY_LINE_HIGH)), at = high * p.first / all, len = std::max(S(12), high * REPLAY_LINES / all);      /* where in the list */
        for (int y = 0; y < high; y++) for (int x = 0; x < S(5); x++) cv.put(x0 + bw + S(12) + x, y0 + y, y >= at && y < at + len ? FIRE0 : hex(0x2a2e33), 1); }
    middle(!p.note.empty() ? p.note : p.keys ? "ENTER  WATCH      K  KEEP      DEL  DELETE      ESC  BACK" : p.xbox ? "A  WATCH      X  KEEP      Y  DELETE      B  BACK" : "CROSS  WATCH      SQUARE  KEEP      TRIANGLE  DELETE      CIRCLE  BACK", h - S(38), S(16), false, [&](float) { return p.note.empty() ? SOFT : WHITE; });
    return page_nv12(cv);
}

#ifndef PERF_PANEL_TEST
#include <dxgi1_4.h>
extern "C" int rsx_live_draw_overlay_level(void);
extern "C" int rsx_live_draw_overlay_set(const void* rgba, uint32_t w, uint32_t h, int corner);
extern "C" uint32_t rsx_live_draw_frame_times(float* out, uint32_t most);
extern "C" int rsx_live_draw_video_memory(uint64_t* used);
extern "C" void rsx_live_draw_output_size(uint32_t* w, uint32_t* h);
extern "C" uint32_t rsx_live_draw_frame_count(void);
extern "C" uint64_t rsx_live_draw_card(void);
extern "C" double rsx_live_draw_fps_limit(void);
extern "C" unsigned long long tm_camera_drove_at(void);      /* camera.cpp: when a vehicle was last moved */

/* The card's load by this and every other program, as Windows' task manager shows it: its 3D engine. The card that draws the
 * game; the busiest one only while that is not known. */
static double gpu_load()
{
    static PDH_HQUERY q; static PDH_HCOUNTER c; static int state;
    if (!state) state = PdhOpenQueryW(nullptr, 0, &q) == ERROR_SUCCESS && PdhAddEnglishCounterW(q, L"\\GPU Engine(*engtype_3D)\\Utilization Percentage", 0, &c) == ERROR_SUCCESS ? 1 : -1;
    if (state < 0 || PdhCollectQueryData(q) != ERROR_SUCCESS) return -1;
    DWORD bytes = 0, n = 0;
    if (PdhGetFormattedCounterArrayW(c, PDH_FMT_DOUBLE, &bytes, &n, nullptr) != (PDH_STATUS)PDH_MORE_DATA || !bytes) return -1;
    std::vector<uint8_t> mem(bytes); auto* it = (PDH_FMT_COUNTERVALUE_ITEM_W*)mem.data();
    if (PdhGetFormattedCounterArrayW(c, PDH_FMT_DOUBLE, &bytes, &n, it) != ERROR_SUCCESS) return -1;
    std::vector<std::pair<std::wstring, double>> cards;                /* pid_<n>_luid_<card>_phys_... : one sum a card */
    for (DWORD i = 0; i < n; i++) {
        if (it[i].FmtValue.CStatus != ERROR_SUCCESS) continue;
        const wchar_t* at = wcsstr(it[i].szName, L"luid_"); if (!at) continue;
        auto f = std::find_if(cards.begin(), cards.end(), [&](auto& p) { return p.first == at; });
        if (f == cards.end()) cards.push_back({ at, it[i].FmtValue.doubleValue }); else f->second += it[i].FmtValue.doubleValue;
    }
    const uint64_t id = rsx_live_draw_card(); wchar_t mine[40]; swprintf(mine, 40, L"luid_0x%08X_0x%08X_", (unsigned)(id >> 32), (unsigned)id); const size_t len = wcslen(mine);
    double most = 0, own = -1; for (auto& p : cards) { most = std::max(most, p.second); if (id && !_wcsnicmp(p.first.c_str(), mine, len)) own = std::max(own, p.second); }
    if (own >= 0) most = own;
    return std::min(1., most / 100);
}

static double cpu_load()
{
    static uint64_t idle0, all0; FILETIME i, k, u;
    if (!GetSystemTimes(&i, &k, &u)) return -1;
    const auto v = [](FILETIME f) { return (uint64_t)f.dwHighDateTime << 32 | f.dwLowDateTime; };
    const uint64_t idle = v(i) - idle0, all = v(k) + v(u) - all0; idle0 = v(i); all0 = v(k) + v(u);
    return all ? 1. - (double)idle / (double)all : -1;
}

/* The loads the display shows (it asks once a second, page "everything"): for bench.cpp. Below 0: not known. */
static std::atomic<double> s_cpu_now{ -1 }, s_gpu_now{ -1 };
extern "C" void tm_perf_loads(double* cpu, double* gpu) { *cpu = s_cpu_now; *gpu = s_gpu_now; }
static double card_memory()      /* of the card that draws, in GB; the largest one while that is not known. A card in the processor takes most of its memory from the PC's */
{
    IDXGIFactory1* f = nullptr; IDXGIAdapter1* a = nullptr; double most = 0, own = 0; const uint64_t id = rsx_live_draw_card();
    if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), (void**)&f))) return 0;
    for (UINT i = 0; f->EnumAdapters1(i, &a) == S_OK; i++) { DXGI_ADAPTER_DESC1 d; if (SUCCEEDED(a->GetDesc1(&d))) {
        double gb = d.DedicatedVideoMemory / 1073741824.; if (gb < 1.5) gb += d.SharedSystemMemory / 1073741824.; most = std::max(most, gb);
        if (id && ((uint64_t)(uint32_t)d.AdapterLuid.HighPart << 32 | d.AdapterLuid.LowPart) == id) own = gb; } a->Release(); }
    f->Release(); return own > 0 ? own : most;
}

static volatile int s_corner = -1;      /* 0 top left, 1 top right, 2 bottom left, 3 bottom right */
extern "C" void tm_perf_panel_corner(const char* c) { s_corner = (c[0] == 'b' ? 2 : 0) + (c[0] && c[1] == 'r' ? 1 : 0); }
/* The slowest hundredth begins anew with every match: the stops of loading would stay in it for half a minute. */
static std::atomic<bool> s_loads{ false };
extern "C" void tm_perf_panel_load(void) { s_loads = true; }      /* hle_extra.cpp: a match is loaded */
static DWORD WINAPI panel_thread(LPVOID arg)
{
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    if (s_corner < 0) { const char* c = getenv("RSX_PERF_CORNER"); tm_perf_panel_corner(c ? c : ""); }
    PerfNumbers n; const int title = (int)(intptr_t)arg; n.cpu = n.gpu = -1; n.vram_all = card_memory();
    std::vector<float> ms(16384), sorted; ULONGLONG slow = 0, moves = 0; bool failed = false, loads = false; uint32_t from = 0; int asked = 0;
    for (;; Sleep(100)) {
        const int level = rsx_live_draw_overlay_level(); static ULONGLONG drawn; static int was;
        const ULONGLONG now = GetTickCount64();
        if (s_loads.exchange(false)) { loads = true; moves = 0; }
        if (loads) {      /* until the vehicles have moved for half a second */
            if (now - std::min<ULONGLONG>(now, tm_camera_drove_at()) > 300) moves = 0; else if (!moves) moves = now; else if (now - moves > 500) { loads = false; from = rsx_live_draw_frame_count(); }
        }
        if (level < 2) asked = 0;
        if (level <= 0) { was = 0; continue; }
        if (!asked && level > 1) { asked = 1; cpu_load(); gpu_load(); n.cpu = n.gpu = -1; s_cpu_now = s_gpu_now = -1; slow = now; }      /* both are means since the last question: that was before the display was switched off */
        const double most = rsx_live_draw_fps_limit(); n.target = most > 0 && most < title ? (int)(most + .5) : title;
        if (level == was && now - drawn < (level > 1 ? 250u : 500u)) continue;
        const uint32_t got = rsx_live_draw_frame_times(ms.data(), (uint32_t)ms.size());
        double sum = 0; uint32_t k = 0; while (k < got && sum < 500) sum += ms[k++];
        n.fps = sum > 0 ? 1000. * k / sum : 0; n.ms = k ? sum / k : 0;
        /* the slowest hundredth of the last half minute, as a rate; of this match only */
        const uint32_t may = loads ? 0 : std::min(got, rsx_live_draw_frame_count() - from);
        uint32_t m = 0; for (double s = 0; m < may && s < 30000; m++) s += ms[m];
        sorted.assign(ms.begin(), ms.begin() + m); std::sort(sorted.begin(), sorted.end(), std::greater<float>());
        const uint32_t worst = std::max(1u, m / 100); double t = 0; for (uint32_t i = 0; i < worst && i < m; i++) t += sorted[i];
        n.low = m >= 100 && t > 0 ? 1000. * worst / t : 0;
        n.frames.assign(ms.begin(), ms.begin() + std::min(got, 150u));
        if (level > 1 && (now - slow > 1000 || asked == 1)) {
            if (asked == 1) asked = 2; else { slow = now; n.cpu = cpu_load(); n.gpu = gpu_load(); s_cpu_now = n.cpu; s_gpu_now = n.gpu; }
            uint64_t used = 0; if (rsx_live_draw_video_memory(&used)) n.vram = used / 1073741824.;
            PROCESS_MEMORY_COUNTERS pm = { sizeof pm }; if (GetProcessMemoryInfo(GetCurrentProcess(), &pm, sizeof pm)) n.ram = pm.WorkingSetSize / 1073741824.;
            MEMORYSTATUSEX ms_all = { sizeof ms_all }; if (GlobalMemoryStatusEx(&ms_all)) n.ram_all = ms_all.ullTotalPhys / 1073741824.;
        }
        uint32_t w = 0, h = 0; rsx_live_draw_output_size(&w, &h); if (!h) continue;
        const PerfPicture p = perf_panel_draw(n, level, (int)h);
        if (rsx_live_draw_overlay_set(p.rgba.data(), (uint32_t)p.w, (uint32_t)p.h, s_corner)) { drawn = now; was = level; }
        else if (!failed) { failed = true; fprintf(stderr, "[perf-panel] waiting for the renderer\n"); }
    }
}
extern "C" void tm_perf_panel_start(int target) { CreateThread(nullptr, 0, panel_thread, (LPVOID)(intptr_t)target, 0, nullptr); }
#endif
#else
extern "C" void tm_perf_panel_start(int) {}
extern "C" void tm_perf_panel_load(void) {}
#endif
