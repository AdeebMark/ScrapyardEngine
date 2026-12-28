/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The console's keyboard: wherever the title wants a line of text (a room's name and password, the chat, a clan's message) it asks the system,
 * and the system shows a keyboard. Here that is a line with keys under it, over the title's picture (entry_draw in perf_panel.cpp).
 * It is typed on the real keyboard, clicked with the mouse, or chosen with a controller. The title's side is ps3recomp's osk_native.c.
 *
 * The title's letters are those of Western Europe. With another keyboard language chosen in Windows (Arabic, Russian ...) the keys type
 * what they do on an American keyboard, so nobody has to switch. */
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>
#include "osk_native.h"
#include "perf_panel.h"
#include "voice.h"

extern "C" {
extern int (*g_rsx_window_type_hook)(unsigned key, unsigned scan, int again); extern void (*g_rsx_window_mouse_hook)(unsigned msg, int x, int y, int w, int h, int wheel); extern volatile int g_rsx_window_menu;      /* rsx_null_backend.c */
extern void (*cellPad_taken_hook)(uint32_t port, uint16_t* button); int cellPad_port_on_keyboard(uint32_t port);      /* cellPad.c */
void rsx_live_draw_output_size(uint32_t* w, uint32_t* h); int rsx_live_draw_menu_set(const void* rgba, uint32_t w, uint32_t h, float shade); void rsx_live_draw_menu_on(int on);
}

namespace {
constexpr uint32_t PASSWORD = 0x20000000u, NO_SPACE = 1;      /* CellOskDialogParam: its panel, what is forbidden */
std::mutex s_lock;                                /* all below */
EntryView s_view; std::wstring s_text; uint64_t s_token; bool s_secret, s_no_space; std::vector<EntryHit> s_hits; int s_pw, s_ph;
bool s_fresh[256];                                /* keys pressed since it opened: the one that opened it goes on repeating */
std::atomic<bool> s_open{ false }; std::atomic<uint32_t> s_swallow{ 0 }; std::atomic<ULONGLONG> s_touched{ 0 };
HANDLE s_wake; void (*s_done)(int, const unsigned short*, unsigned);      /* not the title's line but one of ours (chat.cpp) */

bool allowed(wchar_t c) { return ((c >= 0x20 && c < 0x7F) || (c > 0xA0 && c < 0x100)) && !(c == ' ' && s_no_space); }
void touched() { s_touched = GetTickCount64(); SetEvent(s_wake); }
void type(wchar_t c) { if (allowed(c) && s_text.size() < s_view.limit) s_text.insert(s_view.cursor++, 1, c); }
void erase() { if (s_view.cursor) s_text.erase(--s_view.cursor, 1); }
void finish(bool ok)
{
    if (!s_open.exchange(false)) return;
    std::vector<uint16_t> t(s_text.begin(), s_text.end()); t.push_back(0);
    fprintf(stderr, "[keyboard] %s, %u letters\n", ok ? "ok" : "cancelled", (unsigned)s_text.size());
    s_swallow = 0xFF; if (s_done) s_done(ok, t.data(), (unsigned)s_text.size()); else osk_native_did_finish(s_token, ok ? 0 : 1, t.data(), (uint32_t)s_text.size()); s_text.clear(); g_rsx_window_menu = 0; SetEvent(s_wake);
}
void press(int row, int col)
{
    if (row < 0) return;
    if (row < 4) { type(ENTRY_KEYS[s_view.shift][row][col]); return; }
    if (col == 0) finish(false); else if (col == 1) s_view.shift = !s_view.shift; else if (col == 2) type(' '); else if (col == 3) erase(); else finish(true);
}
/* the middle of a key, 0 to 1: up and down go to the nearest one */
double middle(int row, int col) { static const double last[ENTRY_LAST] = { .09, .26, .5, .74, .91 }; return row < 4 ? (col + .5) / ENTRY_WIDE : last[col]; }
void step(int dy, int dx)
{
    if (s_view.row < 0) { s_view.row = 1; s_view.col = 0; return; }
    const int wide = s_view.row < 4 ? ENTRY_WIDE : ENTRY_LAST; if (dx) { s_view.col = (s_view.col + dx + wide) % wide; return; }
    const double at = middle(s_view.row, s_view.col); s_view.row = (s_view.row + dy + 5) % 5; const int n = s_view.row < 4 ? ENTRY_WIDE : ENTRY_LAST; int best = 0;
    for (int i = 1; i < n; i++) if (std::abs(middle(s_view.row, i) - at) < std::abs(middle(s_view.row, best) - at) - 1e-6) best = i;
    s_view.col = best;
}

/* What a key types on an American keyboard. */
wchar_t american(unsigned k, bool shift, bool caps)
{
    if (k >= 'A' && k <= 'Z') return (wchar_t)(shift != caps ? k : k + 32);
    if (k >= '0' && k <= '9') return shift ? L")!@#$%^&*("[k - '0'] : (wchar_t)k;
    static const struct { unsigned k; wchar_t a, b; } more[] = { { VK_OEM_1, ';', ':' }, { VK_OEM_2, '/', '?' }, { VK_OEM_3, '`', '~' }, { VK_OEM_4, '[', '{' }, { VK_OEM_5, '\\', '|' }, { VK_OEM_6, ']', '}' }, { VK_OEM_7, '\'', '"' },
        { VK_OEM_COMMA, ',', '<' }, { VK_OEM_PERIOD, '.', '>' }, { VK_OEM_MINUS, '-', '_' }, { VK_OEM_PLUS, '=', '+' } };
    for (const auto& m : more) if (m.k == k) return shift ? m.b : m.a;
    return 0;
}
void paste()
{
    if (!OpenClipboard(nullptr)) return;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) if (const wchar_t* p = (const wchar_t*)GlobalLock(h)) { for (const wchar_t* c = p; *c && s_text.size() < s_view.limit; c++) type(*c == '\n' || *c == '\t' ? L' ' : *c); GlobalUnlock(h); }
    CloseClipboard();
}
int on_type(unsigned k, unsigned scan, int again)      /* the window's thread */
{
    if (!s_open) return 0;
    std::lock_guard<std::mutex> l(s_lock); if (!s_open) return 0;
    if (k == VK_F11 || k == VK_F9) { SetEvent(s_wake); return 0; }      /* full screen, FSR */
    if (k > 255) return 1;
    if (again && !s_fresh[k]) return 1;
    s_fresh[k] = true; s_view.keys = true; s_view.row = -1; touched();
    BYTE state[256] = {}; GetKeyboardState(state); const bool ctrl = state[VK_CONTROL] & 0x80, alt = state[VK_MENU] & 0x80, shift = state[VK_SHIFT] & 0x80;
    size_t& at = s_view.cursor;
    switch (k) {
    case VK_RETURN: if (!again) finish(true); return 1;
    case VK_ESCAPE: if (!again) finish(false); return 1;
    case VK_BACK: erase(); return 1;
    case VK_DELETE: if (at < s_text.size()) s_text.erase(at, 1); return 1;
    case VK_LEFT: if (at) at--; return 1;
    case VK_RIGHT: if (at < s_text.size()) at++; return 1;
    case VK_HOME: at = 0; return 1;
    case VK_END: at = s_text.size(); return 1;
    }
    if (ctrl && !alt) { if (k == 'V') paste(); return 1; }
    wchar_t c[8] = {}; const int n = ToUnicodeEx(k, scan & 0xFF, state, c, 7, 4 /* leaves the keyboard's state alone */, GetKeyboardLayout(0));
    if (n == 1 && allowed(c[0])) type(c[0]); else if (!ctrl && !alt) type(american(k, shift, state[VK_CAPITAL] & 1));
    return 1;
}

void (*s_pad_next)(uint32_t, uint16_t*); void (*s_mouse_next)(unsigned, int, int, int, int, int);
void on_pad(uint32_t port, uint16_t* b)      /* outside every other user: the title sees a controller nobody touches, until all is let go */
{
    if (port >= 8 || (!s_open && !(s_swallow >> port & 1))) { if (s_pad_next) s_pad_next(port, b); return; }
    static uint32_t was[8], going[8]; static ULONGLONG next[8];
    const uint32_t buttons = b[2] | b[3] << 8; uint32_t is = buttons; const bool stick = b[6] < 50 || b[6] > 205 || b[7] < 50 || b[7] > 205;
    if (b[7] < 50) is |= 0x10; if (b[7] > 205) is |= 0x40; if (b[6] < 50) is |= 0x80; if (b[6] > 205) is |= 0x20;
    if (!s_open) { if (!buttons && !stick) { s_swallow &= ~(1u << port); was[port] = 0; } }
    else {
        const bool first = !(s_swallow.fetch_or(1u << port) >> port & 1); if (first) was[port] = is;      /* what is held from before does not count */
        if (!cellPad_port_on_keyboard(port)) {
            uint32_t fresh = is & ~was[port]; const ULONGLONG t = GetTickCount64(); const uint32_t goes = is & 0x80F0u;      /* directions and delete go on while held */
            if (goes != going[port]) { going[port] = goes; next[port] = t + 400; } else if (goes && !first && !(goes & ~was[port]) && t >= next[port]) { fresh |= goes; next[port] = t + 90; }
            if (fresh) {
                std::lock_guard<std::mutex> l(s_lock); if (s_open) {
                    s_view.keys = false; touched();
                    if (fresh & 0xF0u || s_view.row < 0) step(fresh & 0x10 ? -1 : fresh & 0x40 ? 1 : 0, fresh & 0x50 ? 0 : fresh & 0x80 ? -1 : fresh & 0x20 ? 1 : 0);
                    else if (fresh & 0x4000) press(s_view.row, s_view.col);
                    if (fresh & 0x8000) erase(); if (fresh & 0x1000) type(' '); if (fresh & 0x400) s_view.shift = !s_view.shift;
                    if (fresh & 0x2000) finish(false); else if (fresh & 0x8) finish(true); } }
        }
        was[port] = is;
    }
    b[2] = b[3] = 0; b[4] = b[5] = b[6] = b[7] = 128; for (int i = 8; i < 20; i++) b[i] = 0;
}
void on_mouse(unsigned msg, int x, int y, int w, int h, int wheel)
{
    if (!s_open) { if (s_mouse_next) s_mouse_next(msg, x, y, w, h, wheel); return; }
    std::lock_guard<std::mutex> l(s_lock); if (!s_open) return;
    if (msg == WM_RBUTTONDOWN) { finish(false); return; }
    if (msg != WM_MOUSEMOVE && msg != WM_LBUTTONDOWN) return;
    static int lx = -1, ly; if (msg == WM_MOUSEMOVE && x == lx && y == ly) return; lx = x; ly = y;
    x -= (w - s_pw) / 2; y -= (h - s_ph) / 2; int row = -1, col = 0;
    for (const auto& i : s_hits) if (x >= i.x0 && x < i.x1 && y >= i.y0 && y < i.y1) { row = i.row; col = i.col; }
    if (row != s_view.row || col != s_view.col || msg == WM_LBUTTONDOWN) { s_view.row = row; s_view.col = col; s_view.keys = true; touched(); }
    if (msg == WM_LBUTTONDOWN) press(row, col);
}

DWORD WINAPI work(LPVOID)      /* draws it */
{
    EntryView was; bool shown = false; uint32_t ow = 0, oh = 0;
    for (;;) {
        WaitForSingleObject(s_wake, s_open ? 100 : INFINITE);
        if (!s_open) { if (shown) rsx_live_draw_menu_on(0); shown = false; continue; }
        EntryView v; { std::lock_guard<std::mutex> l(s_lock); v = s_view; v.text = s_secret ? std::wstring(s_text.size(), L'*') : s_text; }
        v.line = s_done && v.keys; v.blink = (GetTickCount64() - s_touched) / 500 % 2 == 0;
        uint32_t w = 0, h = 0; rsx_live_draw_output_size(&w, &h); if (!w || !h || (shown && v == was && w == ow && h == oh)) continue;
        std::vector<EntryHit> hits; const PerfPicture p = entry_draw(v, (int)w, (int)h, &hits);
        if (!s_open || !rsx_live_draw_menu_set(p.rgba.data(), (uint32_t)p.w, (uint32_t)p.h, s_done ? 0.f : .45f)) continue;
        { std::lock_guard<std::mutex> l(s_lock); s_hits.swap(hits); s_pw = p.w; s_ph = p.h; }
        rsx_live_draw_menu_on(1); shown = true; was = v; ow = w; oh = h;
    }
}

void open(const OskNativeRequest* r)      /* the title's thread */
{
    std::lock_guard<std::mutex> l(s_lock); if (s_open && s_done) s_done(0, nullptr, 0); s_done = nullptr; const char* pad = getenv("TM_PAD_STYLE"); const bool keys = s_view.keys;
    s_view = EntryView(); s_view.keys = keys; s_view.xbox = pad && !_stricmp(pad, "xbox"); s_view.limit = r->limit; s_token = r->token; s_secret = r->panels & PASSWORD; s_no_space = r->prohibit & NO_SPACE;
    for (int i = 0; r->message[i]; i++) if (r->message[i] >= 0x20) s_view.title += (wchar_t)r->message[i]; if (s_view.title.empty()) s_view.title = L"TEXT";
    s_text.clear(); for (int i = 0; r->initial[i] && s_text.size() < r->limit; i++) if (allowed((wchar_t)r->initial[i])) s_text += (wchar_t)r->initial[i];
    s_view.cursor = s_text.size(); if (cellPad_port_on_keyboard(0)) s_view.keys = true; else { s_view.keys = false; s_view.row = 1; }
    memset(s_fresh, 0, sizeof s_fresh); s_swallow = 0; s_open = true; g_rsx_window_menu = 1; touched();
    fprintf(stderr, "[keyboard] opened, room for %u letters\n", r->limit);
}
void close(uint64_t token) { std::lock_guard<std::mutex> l(s_lock); if (!s_done && token == s_token && s_open.exchange(false)) { g_rsx_window_menu = 0; SetEvent(s_wake); } }
}

extern "C" int tm_text_entry_ask(const wchar_t* title, unsigned limit, void (*done)(int, const unsigned short*, unsigned))
{
    std::lock_guard<std::mutex> l(s_lock); if (s_open || !s_wake || !done) return 0; const char* pad = getenv("TM_PAD_STYLE");
    s_view = EntryView(); s_view.xbox = pad && !_stricmp(pad, "xbox"); s_view.limit = limit; s_view.title = title; s_done = done; s_secret = s_no_space = false; s_text.clear();
    memset(s_fresh, 0, sizeof s_fresh); s_swallow = 0; s_open = true; g_rsx_window_menu = 1; touched(); return 1;
}
extern "C" void tm_text_entry_init(void)      /* after every other user of the controller's and the mouse's hooks */
{
    s_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr); CreateThread(nullptr, 0, work, nullptr, 0, nullptr);
    g_osk_open_hook = open; g_osk_close_hook = close; g_rsx_window_type_hook = on_type;
    s_pad_next = cellPad_taken_hook; cellPad_taken_hook = on_pad; s_mouse_next = g_rsx_window_mouse_hook; g_rsx_window_mouse_hook = on_mouse;
}
