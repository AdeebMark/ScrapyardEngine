/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Sounds of our own in the match. The title's sound banks are shared by all vehicles, so what only ours may say is mixed in here, into the finished sound (sound_extra): louder the nearer the camera, left or right of it, as loud as EFFECTS in the menu.
 * The files are WAV, one channel, 16 bits, any rate: vehicles\<name>\weapon. */
#if defined(TM_TITLE_BCES01400)
#include "ppu_recomp.h"
#include "our_sounds.h"
#include "game_options.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <map>
#include <mutex>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
namespace {
constexpr uint32_t CAMERA = 0x01A05D70u;      /* camera.cpp: +0C0 right, forward, up, place */
constexpr float NEAR_ = 45, FAR_ = 900; constexpr int MOST = 24;
struct Wave { std::vector<float> pcm; double rate = 48000; };
struct Voice { const Wave* wave = nullptr; int number = 0; double pos = 0, step = 1; float at[3] = {}, loud = 1, now[2] = {}; int wait = 0; bool ending = false, fresh = true; };
std::map<std::string, Wave> s_waves; std::mutex s_lock; Voice s_voice[MOST]; int s_number; float s_ear[12]; ULONGLONG s_stepped; float s_open;
float rf(uint32_t a) { const uint32_t v = vm_read32(a); float f; memcpy(&f, &v, 4); return f; }
}
void tm_our_sounds_load(const wchar_t* folder)
{
    std::error_code ec; for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        if (it->path().extension() != L".wav") continue; std::vector<uint8_t> d; if (FILE* f = _wfopen(it->path().c_str(), L"rb")) { uint8_t b[65536]; for (size_t n; (n = fread(b, 1, sizeof b, f)) > 0;) d.insert(d.end(), b, b + n); fclose(f); }
        Wave w; bool ok = false; const auto u32 = [&](size_t p) { uint32_t v; memcpy(&v, &d[p], 4); return v; }; if (d.size() < 44 || memcmp(&d[0], "RIFF", 4)) continue;
        for (size_t p = 12; p + 8 <= d.size();) { const size_t len = std::min<size_t>(u32(p + 4), d.size() - p - 8);
            if (!memcmp(&d[p], "fmt ", 4) && len >= 16) { ok = d[p + 8] == 1 && d[p + 10] == 1 && d[p + 22] == 16; w.rate = u32(p + 12); }
            if (!memcmp(&d[p], "data", 4) && ok) for (size_t k = 0; k + 2 <= len; k += 2) { int16_t s; memcpy(&s, &d[p + 8 + k], 2); w.pcm.push_back(s / 32768.f); }
            p += 8 + len + (len & 1); }
        if (w.pcm.size() > 16 && w.rate >= 8000 && w.rate <= 96000) { std::lock_guard<std::mutex> l(s_lock); s_waves.emplace(it->path().stem().string(), std::move(w)); } }
}
int tm_our_sound(const char* name, const float* at, float loud, float pitch, float wait)
{
    std::lock_guard<std::mutex> l(s_lock); const auto w = s_waves.find(name); if (w == s_waves.end()) return -1;
    for (Voice& v : s_voice) if (!v.wave) { v = {}; v.wave = &w->second; v.number = ++s_number & 0x7FFFFFFF; v.step = w->second.rate * pitch / 48000; v.loud = loud; v.wait = (int)(wait * 48000); memcpy(v.at, at, sizeof v.at); return v.number; }
    return -1;
}
void tm_our_sound_at(int sound, const float* at) { if (sound < 0) return; std::lock_guard<std::mutex> l(s_lock); for (Voice& v : s_voice) if (v.wave && v.number == sound) memcpy(v.at, at, sizeof v.at); }
void tm_our_sound_end(int sound) { if (sound < 0) return; std::lock_guard<std::mutex> l(s_lock); for (Voice& v : s_voice) if (v.wave && v.number == sound) v.ending = true; }
void tm_our_sounds_step()
{
    if (s_waves.empty()) return; const uint32_t c = vm_read32(CAMERA); std::lock_guard<std::mutex> l(s_lock); if (c >= 0x10000u && c < 0x50000000u) for (int row = 0; row < 4; row++) for (int k = 0; k < 3; k++) s_ear[3 * row + k] = rf(c + 0xC0 + 16 * row + 4 * k);
    s_stepped = GetTickCount64();
}
void tm_our_sounds_mix(float* mix, float* front, unsigned frames)
{
    std::lock_guard<std::mutex> l(s_lock);
    const ULONGLONG since = GetTickCount64() - s_stepped; const bool runs = since < 200; if (since > 3000) for (Voice& v : s_voice) v.wave = nullptr;      /* the match is gone */
    const float all = tm_game_option_get(TM_SOUND_EFFECTS) / 100.f; if (!runs && s_open <= 0) return;
    const float open0 = s_open; s_open = std::clamp(s_open + (runs ? .2f : -.2f), 0.f, 1.f);
    for (Voice& v : s_voice) {
        if (!v.wave) continue; if (v.wait > 0) { if (runs) v.wait -= (int)frames; continue; }
        float d[3], far_ = 0, side = 0; for (int k = 0; k < 3; k++) { d[k] = v.at[k] - s_ear[9 + k]; far_ += d[k] * d[k]; side += d[k] * s_ear[k]; } far_ = std::sqrt(far_); side = far_ > 1 ? side / far_ : 0;
        const float near_ = NEAR_ / std::max(NEAR_, far_) * std::clamp((FAR_ - far_) / (FAR_ * .4f), 0.f, 1.f), gain = v.ending ? 0 : v.loud * near_ * all, want[2] = { gain * std::sqrt((1 - side * .8f) / 2) * 1.414f, gain * std::sqrt((1 + side * .8f) / 2) * 1.414f };
        if (v.fresh) { v.fresh = false; v.now[0] = want[0]; v.now[1] = want[1]; }
        const float ease = std::min(1.f, frames / (v.ending ? 1200.f : 700.f)), go[2] = { (want[0] - v.now[0]) * ease / frames, (want[1] - v.now[1]) * ease / frames }; const auto& pcm = v.wave->pcm; const size_t size = pcm.size();
        for (unsigned i = 0; i < frames; i++) {
            const size_t p = (size_t)v.pos; if (p + 1 >= size) { v.wave = nullptr; break; } const float f = (float)(v.pos - p), s = (pcm[p] + (pcm[p + 1] - pcm[p]) * f) * (open0 + (s_open - open0) * i / frames);
            for (int e = 0; e < 2; e++) { v.now[e] += go[e]; mix[2 * i + e] += s * v.now[e]; if (front) front[2 * i + e] += s * v.now[e]; } v.pos += v.step; }
        if (v.wave && v.ending && v.now[0] + v.now[1] < .002f) v.wave = nullptr; }
}
#endif
