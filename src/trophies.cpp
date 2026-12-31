/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The title's own trophies: names, grades and pictures come from the player's TROPHY.TRP (trophy_set.h), the unlocking is the title's
 * (ps3recomp sceNpTrophy.c, which also gives the platinum when all the others are there, as the console did). Here: who gets none, and
 * the message in the picture, with a sound of our own. What is unlocked stands in gamedata\trophies\<set>.json, read by the launcher too.
 *
 *   TM_TROPHY_NOTE=1 message with a sound (default), 2 without the sound, 0 none
 *   TM_TEST_TROPHY=<id>[,<id>..]  testing: these are unlocked 20 s after the start, only when PS3_GAMEDATA_ROOT names a copy
 *
 * None is awarded with cheats on, with a mod's numbers, in a match by the rules of a design, and for a match that is only played again. */
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <mmsystem.h>
#include <wincodec.h>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "mods.h"
#include "perf_panel.h"
#include "replay_world.h"
#include "trophy_set.h"
#include "sceNpTrophy.h"
extern "C" {
void rsx_live_draw_output_size(uint32_t* w, uint32_t* h); int rsx_live_draw_award_show(const void* rgba, uint32_t w, uint32_t h, float secs); int rsx_live_draw_award_on(void);
int tm_cheats_on(void); int tm_roam_on(void); int tm_network_match(void); int tm_arena_rules(void);
}
#pragma comment(lib, "winmm.lib")

void tm_trophy_progress(void);      /* ranked.cpp */

namespace {
trophy_set::Set s_set; SceNpTrophySet s_give; std::mutex s_lock; std::deque<int> s_new /* ids; below 0: a word on why there is none */; std::atomic<int> s_note{ 1 };
std::wstring wide(const std::string& s) { std::wstring w((size_t)MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0), 0); MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), (int)w.size()); return w; }

/* RGBA, colour times alpha */
bool png(const std::string& file, TrophyCard& c)
{
    IWICImagingFactory* fac = nullptr; IWICStream* in = nullptr; IWICBitmapDecoder* dec = nullptr; IWICBitmapFrameDecode* frame = nullptr; IWICFormatConverter* conv = nullptr; UINT w = 0, h = 0;
    HRESULT hr = file.empty() ? E_FAIL : CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&fac)); if (SUCCEEDED(hr)) hr = fac->CreateStream(&in); if (SUCCEEDED(hr)) hr = in->InitializeFromMemory((BYTE*)file.data(), (DWORD)file.size());
    if (SUCCEEDED(hr)) hr = fac->CreateDecoderFromStream(in, nullptr, WICDecodeMetadataCacheOnDemand, &dec); if (SUCCEEDED(hr)) hr = dec->GetFrame(0, &frame); if (SUCCEEDED(hr)) hr = fac->CreateFormatConverter(&conv);
    if (SUCCEEDED(hr)) hr = conv->Initialize(frame, GUID_WICPixelFormat32bppPRGBA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom); if (SUCCEEDED(hr)) hr = conv->GetSize(&w, &h); if (SUCCEEDED(hr) && (!w || !h || w > 2048 || h > 2048)) hr = E_FAIL;
    if (SUCCEEDED(hr)) { c.pw = (int)w; c.ph = (int)h; c.picture.resize((size_t)w * h * 4); hr = conv->CopyPixels(nullptr, w * 4, (UINT)c.picture.size(), c.picture.data()); }
    for (IUnknown* u : { (IUnknown*)conv, (IUnknown*)frame, (IUnknown*)dec, (IUnknown*)in, (IUnknown*)fac }) if (u) u->Release(); return SUCCEEDED(hr);
}
/* Three struck notes of our own, like steel on steel; higher for the rarer ones. */
void ring(char grade)
{
    static std::vector<uint8_t> wav[2]; std::vector<uint8_t>& o = wav[grade == 'P' || grade == 'G']; constexpr int RATE = 44100, N = RATE * 14 / 10;
    if (o.empty()) {
        o.resize(44 + N * 2); const auto u32 = [&](int at, uint32_t v) { memcpy(&o[at], &v, 4); }; memcpy(&o[0], "RIFF", 4); u32(4, 36 + N * 2); memcpy(&o[8], "WAVEfmt ", 8); u32(16, 16); u32(20, 1 | 1 << 16); u32(24, RATE); u32(28, RATE * 2); u32(32, 2 | 16 << 16); memcpy(&o[36], "data", 4); u32(40, N * 2);
        const bool high = &o == &wav[1]; const double notes[3] = { high ? 392. : 294., high ? 587.3 : 440., high ? 784. : 587.3 }, at[3] = { 0, .11, .22 };
        for (int i = 0; i < N; i++) { double v = 0; for (int k = 0; k < 3; k++) { const double t = i / (double)RATE - at[k]; if (t < 0) continue;
                static const double part[4][3] = { { 1, 1, 3.2 }, { 2.76, .45, 6 }, { 5.4, .22, 11 }, { 8.93, .1, 18 } }; for (auto& p : part) v += p[1] * exp(-t * p[2]) * sin(6.283185307 * notes[k] * p[0] * t) * std::min(1., t * 700); }
            const int16_t s = (int16_t)(std::clamp(v * .16, -1., 1.) * 32000 * std::min(1., (N - i) / 4000.)); memcpy(&o[44 + i * 2], &s, 2); } }
    PlaySoundW((LPCWSTR)o.data(), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}
void show()      /* one after the other */
{
    CoInitializeEx(nullptr, COINIT_MULTITHREADED); double since = 0;
    for (unsigned beat = 1;; beat++, Sleep(50)) {
        if (beat % 100 == 0) tm_trophy_progress();
        if (const char* t = getenv("TM_TEST_TROPHY"); t && *t && since >= 0) { since += .05; if (since > 20) { since = -1; const char* own = getenv("PS3_GAMEDATA_ROOT");
                if (!own || !*own) fprintf(stderr, "[trophies] TM_TEST_TROPHY needs a copy of the data (PS3_GAMEDATA_ROOT)\n");
                else for (const char* p = t; *p; p += strcspn(p, ","), p += *p == ',') { const int id = atoi(p), r = sceNpTrophyUnlockTrophy(1, 1, id, nullptr); fprintf(stderr, "[trophies] test: %d -> 0x%08X\n", id, (unsigned)r); } } }
        int id; { std::lock_guard<std::mutex> l(s_lock); if (s_new.empty()) continue; id = s_new.front(); }
        if (!s_note) { std::lock_guard<std::mutex> l(s_lock); s_new.pop_front(); continue; }
        uint32_t w = 0, h = 0; rsx_live_draw_output_size(&w, &h); if (!h || rsx_live_draw_award_on()) continue;
        TrophyCard c; if (id >= 0) { const auto& t = s_set.list[(size_t)id]; c.name = wide(t.name); c.grade = t.grade; png(trophy_set::picture(s_set, id), c); }
        else { c.grade = 0; c.name = id == -1 ? L"Cheats were used" : id == -2 ? L"A mod changes numbers" : L"A design's own rules"; }
        const PerfPicture p = trophy_draw(c, (int)std::min<uint32_t>(h, w * 9 / 16)); if (!rsx_live_draw_award_show(p.rgba.data(), (uint32_t)p.w, (uint32_t)p.h, id < 0 ? 4.f : c.grade == 'P' ? 8.f : 5.5f)) continue;
        if (id >= 0 && s_note == 1) ring(c.grade); std::lock_guard<std::mutex> l(s_lock); s_new.pop_front();
    }
}
const SceNpTrophySet* set(const char* id) { return !s_set.list.empty() && !s_set.id.compare(0, strlen(id), id) ? &s_give : nullptr; }
int allow(const char*, s32 id)
{
    if (getenv("TM_TEST_TROPHY")) return 1; if (world_playing() || tm_roam_on()) return 0;      /* a match that was played before; free roam */
    const int why = tm_mods_numbers() ? -2 : tm_network_match() ? 0 : tm_cheats_on() ? -1 : tm_arena_rules() ? -3 : 0; if (!why) return 1;
    fprintf(stderr, "[trophies] %d not awarded: %s\n", (int)id, why == -1 ? "cheats" : why == -2 ? "numbers of a mod" : "rules of a design");
    static bool told[4]; if (!told[-why]) { told[-why] = true; std::lock_guard<std::mutex> l(s_lock); s_new.push_back(why); } return 0;
}
void unlocked(const char*, s32 id) { if (id < 0 || (size_t)id >= s_set.list.size()) return; std::lock_guard<std::mutex> l(s_lock); s_new.push_back(id); }
}
extern "C" void tm_trophy_note(int how) { s_note = how; }      /* game_menu.cpp */
extern "C" void tm_trophies_init(const char* vfs_root)
{
    if (const char* e = getenv("TM_TROPHY_NOTE"); e && *e) s_note = atoi(e);
    s_set = trophy_set::read(std::filesystem::u8path(vfs_root) / "PS3_GAME"); fprintf(stderr, "[trophies] %zu in the set %s\n", s_set.list.size(), s_set.id.c_str()); if (s_set.list.empty()) return;
    s_give.count = (u32)s_set.list.size(); s_give.title = s_set.title.c_str(); s_give.about = s_set.about.c_str();
    for (size_t i = 0; i < s_set.list.size(); i++) { const auto& t = s_set.list[i]; s_give.grade[i] = t.grade == 'P' ? SCE_NP_TROPHY_GRADE_PLATINUM : t.grade == 'G' ? SCE_NP_TROPHY_GRADE_GOLD : t.grade == 'S' ? SCE_NP_TROPHY_GRADE_SILVER : SCE_NP_TROPHY_GRADE_BRONZE;
        s_give.hidden[i] = t.hidden; s_give.platinum[i] = t.needs; s_give.name[i] = t.name.c_str(); s_give.detail[i] = t.detail.c_str(); }
    sceNpTrophy_set_hook = set; sceNpTrophy_allow_hook = allow; sceNpTrophy_unlocked_hook = unlocked; std::thread(show).detach();
}
#endif
