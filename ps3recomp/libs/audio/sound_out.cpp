/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* See sound_out.h. */
#ifdef _WIN32
#include "sound_device.h"
#include "sound_ring.h"
#include "sound_out.h"
#include "cellAudio.h"
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <thread>
#include <avrt.h>
#include "../../runtime/platform/sound_first.h"
#include "ps3emu/ps3_ftrace.h"
#include "ps3emu/thread_name.h"
#pragma comment(lib, "avrt.lib")

namespace sound {
namespace {
uint64_t now_ns()
{
    static const uint64_t hz = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return (uint64_t)f.QuadPart; }();
    LARGE_INTEGER q; QueryPerformanceCounter(&q); const uint64_t t = (uint64_t)q.QuadPart; return t / hz * kSecond + t % hz * kSecond / hz;
}
int setting(const char* name, int otherwise) { const char* const e = getenv(name); return e ? atoi(e) : otherwise; }

/* ---- whatever goes to a disk ---- */
class Scribe {
    struct Line { Line* next; char text[1]; }; static constexpr uint32_t kRoom = 2048, kSize = kFrames * 2;      // 11 s of the mix
    std::atomic<Line*> lines_; std::atomic<uint64_t> put_{ 0 }, got_{ 0 }; std::unique_ptr<float[]> ring_; FILE* wav_ = nullptr; std::mutex writing_; bool behind_ = false; const HANDLE go_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
public:
    Scribe()
    {
        if (const char* const e = getenv("AUDIO_WAV"); e && *e && (wav_ = fopen(e, "wb"))) ring_ = std::make_unique<float[]>((size_t)kRoom * kSize);      // raw, 32-bit float, stereo
        std::thread([this] { ps3_thread_name("sound notes"); for (;;) { WaitForSingleObject(go_, wav_ ? 50 : INFINITE); write(); } }).detach();
    }
    void line(const char* text)
    {
        const size_t n = strlen(text); auto* const l = (Line*)malloc(sizeof(Line) + n); if (!l) return; memcpy(l->text, text, n + 1);
        l->next = lines_; while (!lines_.compare_exchange_weak(l->next, l)) {} SetEvent(go_);
    }
    void mix(const float* stereo)
    {
        if (!wav_) return;
        if (put_ - got_ < kRoom) { memcpy(&ring_[put_ % kRoom * kSize], stereo, kSize * 4); put_++; } else if (!behind_) { behind_ = true; say("[sound] AUDIO_WAV: the disk is 11 s behind, blocks are missing from here on\n"); }
    }
    void write()
    {
        const std::lock_guard one(writing_); Line* in_order = nullptr; for (Line* l = lines_.exchange(nullptr); l;) { Line* const next = l->next; l->next = in_order; in_order = l; l = next; }
        while (in_order) { Line* const next = in_order->next; fputs(in_order->text, stderr); free(in_order); in_order = next; }
        for (; wav_ && got_ < put_; got_++) fwrite(&ring_[got_ % kRoom * kSize], 4, kSize, wav_);
    }
    void end() { write(); if (wav_) fflush(wav_); }
};
Scribe& scribe() { static Scribe* const s = new Scribe; return *s; }      // never taken down: threads write until the very end

/* ---- how it was: a line in the log for each match, and one for every five seconds in which something was missing ---- */
struct Tally {
    unsigned blocks = 0, gaps = 0, lost = 0, longest = 0, dry = 0, stops = 0, looks = 0; double sum = 0, least = 1e9;      // lost, longest in blocks; sum, least: ms still to play when a block was due
    void gap(unsigned n) { gaps++; lost += n; longest = std::max(longest, n); }
    std::string text() const
    {
        char t[160]; std::string s = "no gap"; if (gaps) { snprintf(t, sizeof t, "%u gap%s, %.0f ms in all, the longest %.0f ms", gaps, gaps > 1 ? "s" : "", lost * kBlockMs, longest * kBlockMs); s = t; }
        if (dry) { snprintf(t, sizeof t, " (%u because the device had run dry)", dry); s += t; }
        if (stops) { snprintf(t, sizeof t, "; silent for more than a second %u time%s", stops, stops > 1 ? "s" : ""); s += t; }
        if (looks) { snprintf(t, sizeof t, "; still to play when a block was due: %.0f ms at least, %.0f on average", least, sum / looks); s += t; }
        return s;
    }
};
constexpr unsigned kStopped = kRate / kFrames;      // blocks: a second without is no gap, the title has stopped

/* ---- the mix ---- */
/* The title's 7.1 has the order Windows has: front, centre and bass, behind, beside. Mixed for two: the centre, what is behind and what is beside at 0.707, the bass at a half.
 * Many a title fills only 5.1 of it; then on 7.1 what is behind comes from beside as well, both together as loud, and on 5.1 what is beside goes behind. */
constexpr float kHalf = 0.70710678f;
using Matrix = float[10][8];      // for each channel we mix (the stereo pair, then the loudspeakers), how much it takes of each of the title's
void fill(Matrix& m, uint32_t channels, int speakers, bool sides, float level)
{
    memset(m, 0, sizeof m); const bool all = channels == 8;
    for (int side = 0; side < 2; side++) {
        float* const two = m[side]; two[side] = 1; if (all) { two[2] = kHalf; two[3] = 0.5f; two[4 + side] = two[6 + side] = kHalf; }
        if (speakers <= 2) continue;
        float(*const to)[8] = m + 2; to[side][side] = 1; if (!all) continue;
        to[2 + side][2 + side] = 1; float* const behind = to[4 + side]; behind[4 + side] = 1;
        if (speakers == 6) { if (sides) behind[6 + side] = kHalf; }
        else if (sides) to[6 + side][6 + side] = 1;
        else behind[4 + side] = to[6 + side][4 + side] = kHalf;
    }
    for (auto& row : m) for (float& v : row) v *= level;
}
struct Slot {
    Port port; Port::Plan plan{}; bool on = false, sides = false; float level = 1; uint32_t index_at = 0, missing = 0; std::unique_ptr<Patch> patch;

    /* The block that is due, big-endian as the title writes it, into `out`: `width` channels side by side. */
    Was take(float* out, uint32_t width, int speakers)
    {
        const uint32_t n = port.channels; const char* const from = port.block(port.taken); if (port.ready == 0 && !written(from, port.bytes())) return Was::nothing;
        float in[kFrames * 8]; uint32_t any = 0; { uint32_t w[kFrames * 8]; memcpy(w, from, port.bytes()); for (uint32_t i = 0; i < kFrames * n; i++) { w[i] = _byteswap_ulong(w[i]); any |= w[i] << 1; } memcpy(in, w, port.bytes()); }
        if (!any) { memset(out, 0, kFrames * width * 4); return Was::silence; }
        if (n == 8 && !sides) for (uint32_t i = 0; i < kFrames && !sides; i++) sides = in[i * 8 + 6] != 0 || in[i * 8 + 7] != 0;
        Matrix m; fill(m, n, speakers, sides, level);
        for (uint32_t c = 0; c < width; c++) for (uint32_t i = 0; i < kFrames; i++) { float s = 0; for (uint32_t k = 0; k < n; k++) s += in[i * n + k] * m[c][k]; out[i * width + c] = s; }
        return Was::sound;
    }
};

class Out {
public:
    std::atomic<bool> running{ false }; std::atomic<const char*> next_part{ nullptr }; std::atomic<sound_extra_fn*> extra{ nullptr };
    Slot slots[CELL_AUDIO_PORT_MAX]; sound_lock lock{}; std::thread thread; sound_title title{};

    void run()
    {
        ps3_thread_name("sound out"); SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL); DWORD task = 0; AvSetMmThreadCharacteristicsW(L"Pro Audio", &task);
        due_ = 0; if (dev_) dev_->silence(dev_->size);
        while (running) {
            const uint64_t now = now_ns(); if (Device* const d = device_arrived()) change(d, now);
            if (!dev_) { if (now < due_) nap(); else { due_ = (now - due_ > kSecond / 20 ? now : due_) + kBlock; look(now, 0); block(now, 0); title.gone(); } continue; }
            uint32_t queued = 0; if (HRESULT hr = dev_->queued(queued); FAILED(hr) || taken_away(now, hr)) { lose("the device", hr); continue; }
            pulls_.saw(queued, now);
            if (dev_->size - queued < kFrames) {
                if (!full_since_) full_since_ = now; else if (now - full_since_ > kSecond) { lose("the device takes nothing", E_FAIL); continue; }
                if (dev_->more) WaitForSingleObject(dev_->more, 10); else nap();
                continue;
            }
            full_since_ = 0;
            /* Not more than half a ring within one block's time: the title looks once in that time how far we are, and a whole ring of eight at once looks to it as if nothing were gone. */
            if (now - round_ >= kBlock) { round_ = now; in_round_ = 0; }
            if (in_round_ == 4 || (look(now, queued) && pulls_.can_wait(queued, now))) { nap(); continue; }
            in_round_++; block(now, queued); title.gone();
        }
    }
    void part_over() { const std::string t = all_.text(); if (all_.blocks > kStopped) say("[sound] %s, %.0f s: %s%s\n", part_, all_.blocks * kBlockMs / 1e3, t.c_str(), waits().c_str()); }

private:
    Device* dev_ = nullptr; int speakers_ = 2; Pulls pulls_; uint64_t due_ = 0, full_since_ = 0, round_ = 0, silent_from_ = 0, told_ = 0; int in_round_ = 0;
    Tally all_, recent_; const char* part_ = "start"; const bool hold_ = setting("AUDIO_HOLD", 1), mute_ = getenv("PS3_MUTE") != nullptr; const uint64_t lose_every_ = setting("AUDIO_TEST_LOSE", 0) * kSecond; uint64_t lose_at_ = 0;
    const HANDLE timer_ = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);

    void nap()      // a millisecond, whatever Windows' own clock is set to
    {
        LARGE_INTEGER in; in.QuadPart = -10000; if (timer_ && SetWaitableTimer(timer_, &in, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(timer_, 20); else Sleep(1);
    }
    bool taken_away(uint64_t now, HRESULT& hr)      // a test: every so many seconds the device is gone
    {
        if (!lose_every_) return false;
        if (!lose_at_) lose_at_ = now + lose_every_;
        if (now < lose_at_) return false;
        lose_at_ = now + lose_every_; hr = AUDCLNT_E_DEVICE_INVALIDATED; return true;
    }
    void change(Device* d, uint64_t now)
    {
        /* It starts with as much silence as the one before still has to play: no hole, and nothing twice at once. */
        uint32_t left = d->size; if (dev_ && FAILED(dev_->queued(left))) left = d->size;
        d->silence(std::min(left, d->size)); if (dev_) { say("[sound] Windows has another default device: the sound goes there\n"); device_back(dev_, false); }
        if (d->speakers != speakers_) { say("[sound] %d loudspeakers: %s\n", d->speakers, d->speakers > 2 ? "every channel of the game goes to its own" : "the stereo mix"); for (Slot& s : slots) s.patch.reset(); }
        if (d->opened_ms > 1000) say("[sound] Windows took %.1f s to open the device\n", d->opened_ms / 1e3);
        dev_ = d; speakers_ = d->speakers; pulls_.begin(d->period, d->size, now); d->queued(left); pulls_.left = left; silent_from_ = 0; full_since_ = 0;
    }
    void lose(const char* what, HRESULT hr) { say("[sound] %s: 0x%08lX, looking for another\n", what, (unsigned long)hr); device_back(dev_, true); dev_ = nullptr; due_ = 0; full_since_ = 0; }

    /* Decides for each port what the next block will be. true: one is worth waiting for. */
    bool look(uint64_t now, uint32_t queued)
    {
        bool wait = false; double left = 1e9; sound_lock_take(&lock, SOUND_WAIT_PORTS);
        for (Slot& s : slots) if (s.on) { s.plan = s.port.plan(now, hold_); wait |= s.plan.wait; if (s.port.keeps_full) left = std::min(left, (queued + (s.port.ready ? s.port.ready - 1.0 : 0.0) * kFrames) * 1e3 / kRate); }
        sound_lock_give(&lock); if (left < 1e9) reserve_ = left; else reserve_ = -1;
        return wait;
    }
    double reserve_ = -1;
    template<class F> void tally(F f) { f(all_); f(recent_); }
    void lost(unsigned blocks) { tally([&](Tally& t) { t.gap(blocks); }); if (PS3_FT_ON()) { const uint64_t t = ps3_ft_now(); ps3_ft_span(PS3_FT_AUDIO_HOLE, 0, blocks, 0, t - blocks * kBlock, t); } }
    void count(Slot& s, bool there)
    {
        if (there) { if (s.missing && s.missing <= kStopped) lost(s.missing); s.missing = 0; }
        else if (s.missing || s.port.last == Was::sound) if (++s.missing == kStopped + 1) tally([](Tally& t) { t.stops++; });
    }

    void block(uint64_t now, uint32_t queued)
    {
        const uint32_t width = 2 + (speakers_ > 2 ? speakers_ : 0); float mix[kFrames * 10] = {}, one[kFrames * 10]; bool sounding = false;
        sound_lock_take(&lock, SOUND_WAIT_PORTS);
        for (Slot& s : slots) if (s.on) {
            if (!s.patch) s.patch = std::make_unique<Patch>(width);
            const bool ours = s.plan.step == Step::patch; const Was before = s.port.last; Was was = ours ? Was::nothing : s.take(one, width, speakers_); if (s.plan.step == Step::drop) was = Was::nothing;
            sounding |= before == Was::sound; count(s, was != Was::nothing);
            if (!ours) { s.port.gone(was); if (s.index_at) title.place(s.index_at, (uint32_t)(s.port.taken % s.port.blocks)); }      // the title wants the place in the ring, not the count. At once: it may be about to write there
            if (was != Was::nothing) s.patch->heard(one);
            else if (ours || before != Was::nothing || s.patch->running()) s.patch->missing(one);
            else { memset(one, 0, sizeof one); s.patch->heard(one); }
            for (uint32_t i = 0; i < kFrames * width; i++) mix[i] += one[i];
        }
        sound_lock_give(&lock);

        float two[kFrames * 2], front[kFrames * 2]; for (uint32_t i = 0; i < kFrames; i++) for (uint32_t c = 0; c < 2; c++) { two[i * 2 + c] = mix[i * width + c]; if (width > 2) front[i * 2 + c] = mix[i * width + 2 + c]; }
        if (const auto more = extra.load()) more(two, width > 2 ? front : nullptr, kFrames);      // the player's songs, voices, our vehicles
        for (float& v : two) v = std::clamp(v, -1.0f, 1.0f);
        scribe().mix(two); if (dev_) play(two, front, mix, width, queued, sounding);
        tally([&](Tally& t) { t.blocks++; if (reserve_ >= 0) { t.looks++; t.sum += reserve_; t.least = std::min(t.least, reserve_); } }); report(now);
    }
    void play(const float* two, const float* front, const float* mix, uint32_t width, uint32_t queued, bool sounding)
    {
        BYTE* at = nullptr; HRESULT hr = dev_->render->GetBuffer(kFrames, &at); if (FAILED(hr)) return lose("GetBuffer", hr);
        if (width == 2) memcpy(at, two, kFrames * 8);
        else { float* to = (float*)at; for (uint32_t i = 0; i < kFrames; i++) for (int c = 0; c < speakers_; c++) *to++ = std::clamp(c < 2 ? front[i * 2 + c] : mix[i * width + 2 + c], -1.0f, 1.0f); }
        if (FAILED(hr = dev_->render->ReleaseBuffer(kFrames, mute_ ? AUDCLNT_BUFFERFLAGS_SILENT : 0))) return lose("ReleaseBuffer", hr);
        pulls_.gave(kFrames);
        /* What it took last it still plays for a period. Later than that it had nothing: we were late ourselves. */
        const uint64_t now = now_ns(); if (silent_from_ && now > silent_from_) {
            const auto blocks = (unsigned)std::max<uint64_t>(1, (now - silent_from_ + kBlock / 2) / kBlock); if (PS3_FT_ON()) { const uint64_t t = ps3_ft_now(); ps3_ft_span(PS3_FT_AUDIO_DRY, 0, 0, 0, t, t); }
            if (sounding && blocks > kStopped) tally([](Tally& t) { t.stops++; }); else if (sounding) { lost(blocks); tally([](Tally& t) { t.dry++; }); }
        }
        silent_from_ = now + (uint64_t)(queued + kFrames + pulls_.period) * kSecond / kRate;
    }
    std::string waits()
    {
        const LONG64 w = InterlockedExchange64(&g_sound_waited, 0); const double ms = (double)(w >> 36) / 1e3; if (ms < 3) return {};
        char t[160]; std::wstring name = L"no name"; const auto id = (DWORD)w;
        if (const HANDLE h = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, id)) { if (PWSTR n = nullptr; SUCCEEDED(GetThreadDescription(h, &n)) && n) { if (*n) name = n; LocalFree(n); } CloseHandle(h); }
        snprintf(t, sizeof t, "; waited %.0f ms for %s, which thread %lu had (%ls)", ms, (w >> 32 & 15) == SOUND_WAIT_LINE ? "a lock line" : "the ports", (unsigned long)id, name.c_str()); return t;
    }
    void report(uint64_t now)
    {
        if (now - told_ >= 5 * kSecond) { if (told_ && (recent_.gaps || recent_.stops)) say("[sound] %s, second %.0f: %s\n", part_, all_.blocks * kBlockMs / 1e3, recent_.text().c_str()); recent_ = {}; told_ = now; }
        if (const char* const next = next_part.exchange(nullptr)) { part_over(); all_ = {}; part_ = next; }
    }
};
Out& out() { static Out* const o = new Out; return *o; }
}

void say(const char* form, ...) { char t[512]; va_list a; va_start(a, form); vsnprintf(t, sizeof t, form, a); va_end(a); scribe().line(t); }
}

extern "C" {
int sound_out_start(const sound_title* title)
{
    using namespace sound; Out& o = out(); device_look(); device_wait(300);      // normally it is there at once; the title does not wait longer for one that is not
    static std::once_flag once; std::call_once(once, [] { atexit([] { out().part_over(); scribe().end(); }); });      // the match the player leaves with the game
    try { o.title = *title; o.running = true; o.thread = std::thread([&o] { o.run(); }); } catch (...) { o.running = false; return -1; }
    return 0;
}
void sound_out_stop(void) { auto& o = sound::out(); o.running = false; if (o.thread.joinable()) o.thread.join(); }      // the device stays, for the next time
void sound_port_start(int port, void* ring, uint32_t channels, uint32_t blocks, float level, uint32_t index_at, uint64_t taken)
{
    auto& o = sound::out(); sound_lock_take(&o.lock, SOUND_WAIT_PORTS); auto& s = o.slots[port]; s = {}; s.port.ring = (char*)ring; s.port.channels = channels; s.port.blocks = blocks; s.port.taken = taken;
    s.level = level > 0 && level < 1 ? level : 1; s.index_at = index_at; s.on = ring && blocks; sound_lock_give(&o.lock);
}
void sound_port_stop(int port) { auto& o = sound::out(); sound_lock_take(&o.lock, SOUND_WAIT_PORTS); o.slots[port].on = false; sound_lock_give(&o.lock); }
uint64_t sound_port_taken(int port) { auto& o = sound::out(); sound_lock_take(&o.lock, SOUND_WAIT_PORTS); const uint64_t n = o.slots[port].port.taken; sound_lock_give(&o.lock); return n; }
void sound_ring_clear(void* ring, uint32_t bytes) { sound::clear(ring, bytes); }

void sound_part(const char* name) { sound::out().next_part = name; }
void sound_prepare(void) { if (!getenv("PS3_NO_AUDIO")) sound::device_look(); }
void sound_extra(sound_extra_fn* add) { sound::out().extra = add; }
}
#endif
