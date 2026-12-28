/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Text chat with a key (TM_CHAT_KEY, T if not given), in the room and in the match.
 *
 * In the room the title has its own, on the page CHAT only: SQUARE asks for a line there and the page shows the last ones.
 * In a match the title has none: what others write arrives (func_0026E388) and is thrown away, as only the room's page takes it. Here the
 * key opens our keyboard, there and on every page of the room (text_entry.cpp), the line goes out by the title's own way (func_00264250), and the last lines are shown over
 * the picture for a while, with who speaks (voice.cpp) under them. */
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include "ppu_recomp.h"
#include "perf_panel.h"
#include "voice.h"

#ifdef TM_TITLE_BCES01400
extern "C" { extern int (*g_rsx_window_key_hook)(int key); extern volatile int g_rsx_window_menu;
             void rsx_live_draw_output_size(uint32_t* w, uint32_t* h); int rsx_live_draw_talk_set(const void* rgba, uint32_t w, uint32_t h); void rsx_live_draw_talk_on(int on); }
extern "C" { extern PPU_THREAD_LOCAL void (*g_trampoline_fn)(void*); }
void func_00264250(ppu_context*); void func_0026E388_lifted(ppu_context*);

namespace {
constexpr uint32_t NET = 0x01543B00u, ME = 0x015416D4u, PLACE = 0x015DBA44u /* + 4 x a client: its player of the room */, PEOPLE = 0x01667B80u, EACH = 0x180u, P_NAME = 0x0Cu, P_STATE = 0x12Cu, WORDS = 0x5FFF1000u /* unused by the title, behind those of main_menu.cpp */;
constexpr unsigned BYTES = 63, LETTERS = 60; constexpr uint64_t SHOWN = 9000; constexpr size_t LINES = 6;
struct Line { std::wstring name, text; bool mine; uint64_t at; };
std::mutex s_lock; std::deque<Line> s_lines; std::string s_send; int s_key = 'T'; const bool s_test = getenv("TM_CHAT_TEST") != nullptr;
int (*s_key_next)(int);

bool here() { return vm_read32(ME) < 16u; }      /* in a room of other PCs */
std::wstring clean(const std::string& s, size_t most)      /* UTF-8 of someone else's: only what can be seen */
{
    wchar_t w[128]; const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w, 127); std::wstring o; for (int i = 0; i < n && o.size() < most; i++) if (w[i] >= 0x20 && w[i] != 0x7F && !(w[i] >= 0x80 && w[i] < 0xA0) && !(w[i] >= 0x2000 && w[i] < 0x2070)) o += w[i]; return o;
}
std::string bytes(uint32_t at, uint32_t most) { std::string s; for (uint32_t i = 0; i < most; i++) { const char c = (char)vm_read8(at + i); if (!c) break; s += c; } return s; }
std::wstring name_of(uint32_t player) { return player < 16u ? clean(bytes(PEOPLE + player * EACH + P_NAME, 32), 16) : std::wstring(); }
uint32_t player_of(uint32_t client) { return client < 64u ? (uint32_t)(int32_t)(int8_t)vm_read8(PLACE + 4 * client) : 99u; }
void add(uint32_t client, const std::string& text, bool mine)
{
    Line l{ name_of(player_of(client)), clean(text, 64), mine, GetTickCount64() }; if (l.text.empty()) return; if (s_test) fprintf(stderr, "[chat] %s \"%s\": \"%s\"\n", mine ? "sent by" : "from", std::string(l.name.begin(), l.name.end()).c_str(), text.c_str());
    std::lock_guard g(s_lock); s_lines.push_back(l); if (s_lines.size() > LINES) s_lines.pop_front();
}
void done(int ok, const unsigned short* text, unsigned n)
{
    if (!ok || !n) return; char b[260]; int k = WideCharToMultiByte(CP_UTF8, 0, (const wchar_t*)text, (int)n, b, sizeof b, nullptr, nullptr); if (k <= 0) return;
    if (k > (int)BYTES) { k = BYTES; while (k && ((uint8_t)b[k] & 0xC0) == 0x80) k--; } std::lock_guard g(s_lock); s_send.assign(b, k);
}

int on_key(int k)
{
    if (s_key && k == s_key && !g_rsx_window_menu && here()) {
        if (tm_text_entry_ask(L"CHAT", LETTERS, done)) return 1; }
    return s_key_next ? s_key_next(k) : 0;
}

void work()      /* the picture of it */
{
    TalkView was; bool shown = false; uint32_t ow = 0, oh = 0;
    for (;; Sleep(80)) {
        TalkView v; const uint64_t t = GetTickCount64(); int who[8]; const int n = tm_voice_speakers(who, 8);
        { std::lock_guard g(s_lock); while (!s_lines.empty() && t - s_lines.front().at > SHOWN) s_lines.pop_front(); for (auto& l : s_lines) v.lines.push_back({ l.name, l.text, l.mine }); }
        for (int i = 0; i < n; i++) if (std::wstring name = name_of((uint32_t)who[i]); !name.empty()) v.speakers.push_back(name);
        v.mic = tm_voice_state();
        /* the key is told once a match; after that only what changes is shown */
        static int last; static uint64_t since; if (v.mic != last) { if (!last || v.mic == VOICE_NONE || v.mic == VOICE_MUTED || (last == VOICE_MUTED && v.mic == VOICE_READY)) since = t; last = v.mic; }
        if ((v.mic == VOICE_READY || v.mic == VOICE_NONE) && t - since > 6000) v.mic = VOICE_AWAY; v.open = tm_voice_open(); if (v.mic == VOICE_READY || v.mic == VOICE_MUTED) v.key = tm_voice_key();
        uint32_t w = 0, h = 0; rsx_live_draw_output_size(&w, &h);
        if (v.lines.empty() && v.speakers.empty() && v.mic == VOICE_AWAY) { if (shown) rsx_live_draw_talk_on(0); shown = false; continue; }
        if (!w || !h || (shown && v == was && w == ow && h == oh)) continue;
        const PerfPicture p = talk_draw(v, (int)w, (int)h); if (!rsx_live_draw_talk_set(p.rgba.data(), (uint32_t)p.w, (uint32_t)p.h)) continue;
        rsx_live_draw_talk_on(1); shown = true; was = v; ow = w; oh = h;
    }
}
}

/* The title's own thread, once a frame (src/camera.cpp). */
void tm_chat_frame(ppu_context* ctx)
{
    if (s_test) {      /* TM_CHAT_TEST=<file>: its first line is sent as if it had been typed */
        static uint64_t next; const uint64_t t = GetTickCount64(); static const char* file = getenv("TM_CHAT_TEST");
        if (t > next) { next = t + 500; if (FILE* f = fopen(file, "rb")) { char b[64] = ""; if (!fgets(b, sizeof b, f)) *b = 0; fclose(f); remove(file); b[strcspn(b, "\r\n")] = 0; std::lock_guard g(s_lock); s_send = b; } } }
    std::string s; { std::lock_guard g(s_lock); s.swap(s_send); } if (s.empty() || !here()) return;
    for (uint32_t i = 0; i <= s.size(); i++) vm_write8(WORDS + i, (uint8_t)(i < s.size() ? s[i] : 0));
    const ppu_context was = *ctx; ctx->gpr[1] -= 0x100; ctx->gpr[3] = NET; ctx->gpr[4] = WORDS; func_00264250(ctx); while (g_trampoline_fn) { void (*f)(void*) = g_trampoline_fn; g_trampoline_fn = nullptr; f(ctx); }
    const bool out = (uint32_t)ctx->gpr[3] != 0; const auto a = ctx->reserve_addr; const auto v = ctx->reserve_value; const auto k = ctx->reserve_valid; *ctx = was; ctx->reserve_addr = a; ctx->reserve_value = v; ctx->reserve_valid = k;
    if (out) add(vm_read32(ME), s, true); else fprintf(stderr, "[chat] the title did not take the line\n");
}
/* A line from another PC, on its way to the room's page, which takes it while the first player's state is 2 to 7. */
void func_0026E388(ppu_context* ctx)
{
    const uint32_t r3 = (uint32_t)ctx->gpr[3];
    { const uint32_t at = vm_read32(r3 + 0x6344Cu); if (at) add(vm_read32(r3 + 0x63F68u), bytes(at + 4, 64), false); }
    func_0026E388_lifted(ctx);
}
extern "C" void tm_chat_init(void)
{
    const char* lan = getenv("PS3_NET_LAN"); if (!lan || !*lan) return;
    if (const char* e = getenv("TM_CHAT_KEY"); e && *e) { std::string n = e; for (char& x : n) x = (char)toupper((unsigned char)x); const int k = n == "NONE" ? 0 : tm_voice_key_of(n.c_str()); if (k || n == "NONE") s_key = k; else fprintf(stderr, "[chat] unknown key \"%s\"\n", e); }
    s_key_next = g_rsx_window_key_hook; g_rsx_window_key_hook = on_key; std::thread(work).detach();
}
#else
void tm_chat_frame(ppu_context*) {}
extern "C" void tm_chat_init(void) {}
#endif
