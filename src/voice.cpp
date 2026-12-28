/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Voice chat. The title has its own: in a match it takes pieces of voice from the system's voice library (cellVoice), sends them to the
 * others by its own network code, puts what comes from each of them into order and gives it back to the library, one port a player.
 * The library is made here: the microphone and the loudspeakers through Windows (WASAPI), the voice packed with Opus.
 *
 *   microphone port 0  ->  "voice out" port 4  ->  the title  ...  the title  ->  a "voice in" port 2 a player  ->  headset port 5
 *
 * A piece: 'S', a running number, which player speaks, then an Opus packet of 40 ms. The title drops pieces over 512 bytes.
 *
 * TM_VOICE=ptt (standard: only while the key is held) | open (the key switches the microphone off and on) | off (neither spoken nor heard)
 * TM_VOICE_KEY=<key>, V if not given; names as in PAD_KEYS, and MOUSE3, MOUSE4, MOUSE5    TM_VOICE_VOLUME=<percent>
 * TM_VOICE_TEST=tone: a tone instead of the microphone, all the time ("tone,key": one second of it, one of quiet noise, through all that a microphone goes through), and what is heard is written to the log (tools/dev/lan_test.py). */
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define _USE_MATH_DEFINES
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "ppu_recomp.h"
#include "ps3emu/nid.h"
#include "voice.h"
#if TM_HAVE_OPUS
#include <opus.h>
#endif

extern "C" void ps3_hle_register_ctx(uint32_t nid, const char* name, void (*fn)(ppu_context*));
extern "C" int cellPad_key_of(const char* name); extern "C" volatile int g_rsx_window_menu;

#if TM_HAVE_OPUS && defined(TM_TITLE_BCES01400)
namespace {
constexpr int RATE = 48000, PIECE = RATE / 25 /* 40 ms */, PORTS = 64, WAIT = RATE * 7 / 100 /* so much is there before a voice begins */, MOST = RATE * 3 / 10;
constexpr uint32_t ME = 0x015416D4u;      /* which player of the room this PC is */
constexpr uint32_t IN_MIC = 0, IN_VOICE = 2, OUT_VOICE = 4;
enum { PTT, OPEN, OFF };
std::atomic<int> s_mode{ PTT }, s_volume{ 100 }, s_state{ VOICE_AWAY }; std::atomic<uint64_t> s_asked{ 0 }; int s_key = 'V'; std::string s_key_name = "V"; bool s_tone, s_tone_key;

struct Port { bool used = false; uint32_t type = 0; OpusDecoder* dec = nullptr; int last = -1, who = -1; std::deque<float> pcm; bool playing = false; uint64_t heard = 0; float loud = 0; uint32_t pieces = 0, lost = 0; size_t least = MOST; };
std::mutex s_ports_lock; Port s_port[PORTS];      /* the title's numbers are one more */
std::mutex s_out_lock; std::deque<std::vector<uint8_t>> s_out;
HANDLE s_play_wake;

/* ---- Windows: the standard microphone or loudspeakers, one channel of floats at 48 kHz; Windows converts ---- */
struct Device {
    IAudioClient* client = nullptr; IAudioCaptureClient* in = nullptr; IAudioRenderClient* out = nullptr; UINT32 frames = 0;
    void close() { if (client) client->Stop(); if (in) in->Release(); if (out) out->Release(); if (client) client->Release(); client = nullptr; in = nullptr; out = nullptr; }
    HRESULT open(bool mic)
    {
        close(); IMMDeviceEnumerator* e = nullptr; IMMDevice* d = nullptr; HRESULT r = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&e));
        /* not the "communications" device: Windows turns every other sound down while that one is open */
        if (SUCCEEDED(r)) r = e->GetDefaultAudioEndpoint(mic ? eCapture : eRender, eConsole, &d); if (SUCCEEDED(r)) r = d->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&client);
        WAVEFORMATEX f = {}; f.wFormatTag = WAVE_FORMAT_IEEE_FLOAT; f.nChannels = 1; f.nSamplesPerSec = RATE; f.wBitsPerSample = 32; f.nBlockAlign = 4; f.nAvgBytesPerSec = RATE * 4;
        if (SUCCEEDED(r)) r = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY, mic ? 2000000 : 400000, 0, &f, nullptr);
        if (SUCCEEDED(r)) r = client->GetBufferSize(&frames); if (SUCCEEDED(r)) r = mic ? client->GetService(IID_PPV_ARGS(&in)) : client->GetService(IID_PPV_ARGS(&out)); if (SUCCEEDED(r)) r = client->Start();
        if (d) d->Release(); if (e) e->Release(); if (FAILED(r)) close(); return r;
    }
};

bool in_front() { DWORD pid = 0; GetWindowThreadProcessId(GetForegroundWindow(), &pid); return pid == GetCurrentProcessId(); }
bool key_down() { return s_key && (GetAsyncKeyState(s_key) & 0x8000) && !g_rsx_window_menu && in_front(); }
bool someone_speaks() { std::lock_guard g(s_ports_lock); const uint64_t t = GetTickCount64(); for (auto& p : s_port) if (p.used && p.dec && t - p.heard < 250 && p.loud > .01f) return true; return false; }

void microphone()
{
    CoInitializeEx(nullptr, COINIT_MULTITHREADED); int err = 0; OpusEncoder* enc = opus_encoder_create(RATE, 1, OPUS_APPLICATION_VOIP, &err); if (!enc) { fprintf(stderr, "[voice] Opus: %s\n", opus_strerror(err)); return; }
    opus_encoder_ctl(enc, OPUS_SET_BITRATE(24000)); opus_encoder_ctl(enc, OPUS_SET_INBAND_FEC(1)); opus_encoder_ctl(enc, OPUS_SET_PACKET_LOSS_PERC(10)); opus_encoder_ctl(enc, OPUS_SET_SIGNAL(OPUS_SIGNAL_VOICE));
    Device mic; std::vector<float> have; uint64_t again = 0, spoke = 0, began = GetTickCount64(); bool was = false, muted = false, used = false, told = false; uint8_t number = 0; float noise = .003f, gain = 1; uint64_t tone = 0;
    for (;;) {
        const uint64_t t = GetTickCount64(); const int mode = s_mode; const bool match = t - s_asked < 600 && mode != OFF;      /* the title asks for voice only in a match */
        if (!match) { if (mic.client) { mic.close(); fprintf(stderr, "[voice] microphone closed\n"); } have.clear(); used = false; s_state = VOICE_AWAY; Sleep(100); continue; }
        const bool down = (s_tone && !s_tone_key) || key_down(); if (mode == OPEN && down && !was && (!s_tone || s_tone_key)) { muted = !muted; fprintf(stderr, "[voice] microphone %s\n", muted ? "off" : "on"); } was = down;
        if (down) used = true;      /* push to talk: the microphone is not touched before its key is */
        const bool open = mode == OPEN ? !muted : used;
        if (!open && mic.client) { mic.close(); have.clear(); }
        if (open && !s_tone && !mic.client && t >= again) { const HRESULT r = mic.open(true); again = t + 3000; if (FAILED(r)) { if (!told) fprintf(stderr, "[voice] no microphone (%08lx)\n", (unsigned long)r); told = true; } else { told = false; fprintf(stderr, "[voice] microphone open\n"); } }
        if (s_tone) { const uint64_t due = (t - began) * RATE / 1000; for (; tone < due; tone++) have.push_back((s_tone_key ? tone / RATE % 2 ? .05f : .0f : .25f) * (float)sin(2 * M_PI * 440 * (double)tone / RATE) + (s_tone_key ? .002f * ((float)rand() / RAND_MAX - .5f) : 0)); if (s_tone_key && !open) have.clear(); }
        else if (mic.client) {
            UINT32 n = 0; HRESULT r;
            while (SUCCEEDED(r = mic.in->GetNextPacketSize(&n)) && n) { BYTE* p; DWORD flags; if (FAILED(r = mic.in->GetBuffer(&p, &n, &flags, nullptr, nullptr))) break; const float* f = (const float*)p; if (flags & AUDCLNT_BUFFERFLAGS_SILENT) have.insert(have.end(), n, 0.f); else have.insert(have.end(), f, f + n); mic.in->ReleaseBuffer(n); }
            if (FAILED(r)) { mic.close(); have.clear(); again = t + 1000; }      /* pulled out */
        }
        bool sending = false; const bool real = !s_tone || s_tone_key;
        while (have.size() >= PIECE) {
            float v[PIECE]; std::copy_n(have.begin(), PIECE, v); have.erase(have.begin(), have.begin() + PIECE); float sum = 0; for (float x : v) sum += x * x; const float loud = sqrtf(sum / PIECE);
            if (mode == OPEN && real) {      /* only what is louder than the room; more so while others are heard, who may come out of loudspeakers */
                noise = loud < noise ? loud : noise + (loud - noise) * .01f; if (loud > std::max(.006f, noise * 3) * (someone_speaks() ? 2.5f : 1)) spoke = t;
            } else if (down) spoke = t;
            if (!spoke || t - spoke > (mode == OPEN ? 500u : 150u)) continue;
            if (real) {      /* quiet microphones are lifted, slowly; loud ones come down at once */
                if (loud > .004f) { const float want = std::clamp(.12f / loud, .5f, 8.f); gain += (want - gain) * (want < gain ? .5f : .06f); } for (float& x : v) x = tanhf(x * gain); }
            uint8_t b[400]; const uint32_t me = vm_read32(ME); b[0] = 'S'; b[1] = number++; b[2] = (uint8_t)std::min(me, 255u); const int n = opus_encode_float(enc, v, PIECE, b + 3, sizeof b - 3); if (n < 1) continue;
            std::lock_guard g(s_out_lock); if (s_out.size() >= 6) s_out.pop_front(); s_out.emplace_back(b, b + 3 + n);
        }
        sending = spoke && t - spoke < 200; s_state = !s_tone && open && !mic.client ? VOICE_NONE : mode == OPEN && muted ? VOICE_MUTED : sending ? VOICE_SENDS : VOICE_READY;
        Sleep(8);
    }
}

void loudspeakers()
{
    CoInitializeEx(nullptr, COINIT_MULTITHREADED); Device dev; uint64_t again = 0, used = 0; std::vector<float> mix;
    for (;;) {
        const uint64_t t = GetTickCount64(); bool any = false; { std::lock_guard g(s_ports_lock); for (auto& p : s_port) any |= p.used && !p.pcm.empty(); } if (any) used = t;
        if (!any && (!dev.client || t - used > 10000)) { dev.close(); WaitForSingleObject(s_play_wake, 1000); continue; }
        if (!dev.client) { if (t < again) { Sleep(100); continue; } again = t + 3000; const HRESULT r = dev.open(false); if (FAILED(r)) { fprintf(stderr, "[voice] no sound device (%08lx)\n", (unsigned long)r); { std::lock_guard g(s_ports_lock); for (auto& p : s_port) p.pcm.clear(); } continue; } }
        UINT32 full = 0; BYTE* to; if (FAILED(dev.client->GetCurrentPadding(&full))) { dev.close(); again = t + 500; continue; }
        const UINT32 n = dev.frames - full; if (!n) { Sleep(5); continue; } mix.assign(n, 0.f);
        { std::lock_guard g(s_ports_lock); for (auto& p : s_port) {
            if (!p.used || p.pcm.empty()) { p.playing = false; continue; }
            if (!p.playing) { if (p.pcm.size() < WAIT && t - p.heard < 100) continue; p.playing = true; }
            const size_t k = std::min<size_t>(n, p.pcm.size()); for (size_t i = 0; i < k; i++) mix[i] += p.pcm[i]; p.pcm.erase(p.pcm.begin(), p.pcm.begin() + k); if (k < n) p.playing = false; } }
        const float volume = s_volume / 100.f; if (FAILED(dev.out->GetBuffer(n, &to))) { dev.close(); again = t + 500; continue; }
        for (UINT32 i = 0; i < n; i++) ((float*)to)[i] = tanhf(mix[i] * volume); dev.out->ReleaseBuffer(n, 0); Sleep(5);
    }
}

/* ---- the library, as the title calls it ---- */
constexpr uint32_t BAD = 0x80310804u;      /* CELL_VOICE_ERROR_ARGUMENT_INVALID */
Port* port(uint64_t id) { const uint32_t i = (uint32_t)id - 1; return i < PORTS && s_port[i].used ? &s_port[i] : nullptr; }
void ok(ppu_context* c) { c->gpr[3] = 0; }
void bad(ppu_context* c) { c->gpr[3] = (uint64_t)(int64_t)(int32_t)BAD; }

void create(ppu_context* c)      /* (id: out, what it shall be) */
{
    std::lock_guard g(s_ports_lock); for (uint32_t i = 0; i < PORTS; i++) if (!s_port[i].used) { Port& p = s_port[i]; p = Port(); p.used = true; p.type = vm_read32((uint32_t)c->gpr[4]); vm_write32((uint32_t)c->gpr[3], i + 1); return ok(c); }
    bad(c);
}
void remove(ppu_context* c) { std::lock_guard g(s_ports_lock); Port* p = port((uint32_t)c->gpr[3]); if (!p) return bad(c); if (p->dec) opus_decoder_destroy(p->dec); *p = Port(); ok(c); }
void info(ppu_context* c)      /* CellVoiceBasePortInfo: type, state, how many connections, which, bytes that wait, size of a piece */
{
    uint32_t type, bytes = 0; { std::lock_guard g(s_ports_lock); const Port* p = port((uint32_t)c->gpr[3]); if (!p) return bad(c); type = p->type; }
    if (type == OUT_VOICE) { s_asked = GetTickCount64(); std::lock_guard g(s_out_lock); if (!s_out.empty()) bytes = (uint32_t)s_out.front().size(); } else bytes = 0x400;      /* a port to be written to: the room in it; with none the title keeps the piece to itself */
    const uint32_t at = (uint32_t)c->gpr[4]; vm_write32(at, type); vm_write32(at + 4, 3 /* running */); vm_write16(at + 8, 0); vm_write32(at + 0x10, bytes); vm_write32(at + 0x14, bytes); ok(c);
}
void take(ppu_context* c)      /* (port, where to, size: in and out) */
{
    const uint32_t to = (uint32_t)c->gpr[4], size = (uint32_t)c->gpr[5]; const uint32_t room = vm_read32(size); std::vector<uint8_t> b;
    { std::lock_guard g(s_out_lock); if (!s_out.empty()) { b.swap(s_out.front()); s_out.pop_front(); } } if (b.size() > room) b.clear();
    for (uint32_t i = 0; i < b.size(); i++) vm_write8(to + i, b[i]); vm_write32(size, (uint32_t)b.size()); ok(c);
}
void give(ppu_context* c)      /* (port, from where, size): a piece from another player */
{
    const uint32_t which = (uint32_t)c->gpr[3], from = (uint32_t)c->gpr[4], n = vm_read32((uint32_t)c->gpr[5]); ok(c); if (s_mode == OFF || n < 4 || n > 0x200) return;
    uint8_t b[0x200]; for (uint32_t i = 0; i < n; i++) b[i] = vm_read8(from + i); if (b[0] != 'S') return;
    std::lock_guard g(s_ports_lock); Port* p = port(which); if (!p) return bad(c); int err; if (!p->dec && !(p->dec = opus_decoder_create(RATE, 1, &err))) return;
    const uint64_t t = GetTickCount64(); const int gone = p->last < 0 || t - p->heard > 1000 ? 0 : (uint8_t)(b[1] - p->last - 1); if (gone > 200) return;      /* a late one, or the same again */
    if (p->pcm.empty() && t - p->heard > 1000) opus_decoder_ctl(p->dec, OPUS_RESET_STATE);
    float v[PIECE]; const auto add = [&](int k) { if (k > 0) p->pcm.insert(p->pcm.end(), v, v + k); };
    for (int i = std::min(gone, 3); i > 0; i--) add(i == 1 ? opus_decode_float(p->dec, b + 3, (int)n - 3, v, PIECE, 1) : opus_decode_float(p->dec, nullptr, 0, v, PIECE, 0));      /* the last lost one is in this piece once more, in short */
    const int k = opus_decode_float(p->dec, b + 3, (int)n - 3, v, PIECE, 0); if (k < 1) return; float sum = 0; for (int i = 0; i < k; i++) sum += v[i] * v[i]; add(k);
    p->least = std::min(p->least, p->pcm.size() - (size_t)k);
    if (p->pieces % 50 == 49) { if (p->least > (size_t)WAIT) { const size_t over = std::min(p->least - WAIT / 2, p->pcm.size()); p->pcm.erase(p->pcm.begin(), p->pcm.begin() + over); } p->least = MOST; }      /* so much was never needed in two seconds: later than it must be */
    p->loud = sqrtf(sum / k); p->last = b[1]; p->who = b[2]; p->heard = t; p->pieces++; p->lost += gone; if (p->pcm.size() > MOST) p->pcm.erase(p->pcm.begin(), p->pcm.begin() + (p->pcm.size() - WAIT));      /* too far behind */
    if (p->pieces == 1) fprintf(stderr, "[voice] the first of player %d\n", p->who); if (s_tone && p->pieces % 50 == 0) fprintf(stderr, "[voice] test: player %d, %u pieces, %u lost, loudness %.3f, %d ms wait\n", p->who, p->pieces, p->lost, p->loud, (int)(p->pcm.size() * 1000 / RATE));
    SetEvent(s_play_wake);
}
}

extern "C" int tm_voice_state(void) { return s_state; }
extern "C" int tm_voice_open(void) { return s_mode == OPEN; }
extern "C" const char* tm_voice_key(void) { return s_key_name.c_str(); }
extern "C" int tm_voice_speakers(int* who, int most)
{
    std::lock_guard g(s_ports_lock); const uint64_t t = GetTickCount64(); int n = 0; if (s_mode == OFF) return 0; for (auto& p : s_port) if (n < most && p.used && p.dec && p.who >= 0 && t - p.heard < 400) who[n++] = p.who; return n;
}
extern "C" void tm_voice_set(const char* mode) { s_mode = !strcmp(mode, "off") || !strcmp(mode, "0") ? OFF : !strcmp(mode, "open") ? OPEN : PTT; if (s_mode == OFF) { std::lock_guard g(s_ports_lock); for (auto& p : s_port) p.pcm.clear(); } }
extern "C" void tm_voice_volume(int percent) { s_volume = std::clamp(percent, 0, 300); }
extern "C" int tm_voice_key_of(const char* name) { static const struct { const char* n; int k; } mouse[] = { { "MOUSE3", VK_MBUTTON }, { "MOUSE4", VK_XBUTTON1 }, { "MOUSE5", VK_XBUTTON2 } }; for (auto& m : mouse) if (!strcmp(m.n, name)) return m.k; return cellPad_key_of(name); }

void tm_voice_register(void)      /* src/hle_extra.cpp, instead of ps3recomp's, which is silent */
{
    if (const char* e = getenv("TM_VOICE")) tm_voice_set(e); if (const char* e = getenv("TM_VOICE_VOLUME"); e && *e) tm_voice_volume(atoi(e)); if (const char* e = getenv("TM_VOICE_TEST")) s_tone = !strncmp(e, "tone", 4), s_tone_key = !strcmp(e, "tone,key");
    if (const char* e = getenv("TM_VOICE_KEY"); e && *e) { std::string n = e; for (char& x : n) x = (char)toupper((unsigned char)x); if (n == "NONE") { s_key = 0; s_key_name.clear(); } else if (const int k = tm_voice_key_of(n.c_str())) { s_key = k; s_key_name = n; } else fprintf(stderr, "[voice] unknown key \"%s\"\n", e); }
    const auto reg = [](const char* n, void (*f)(ppu_context*)) { ps3_hle_register_ctx(ps3_compute_nid(n), n, f); };
    for (const char* n : { "cellVoiceInit", "cellVoiceInitEx", "cellVoiceEnd", "cellVoiceStop", "cellVoiceConnectIPortToOPort", "cellVoiceDisconnectIPortFromOPort", "cellVoiceSetNotifyEventQueue", "cellVoiceRemoveNotifyEventQueue", "cellVoiceResetPort" }) reg(n, ok);
    static std::atomic<bool> up; const auto start = [](ppu_context* c) { ok(c); if (up.exchange(true)) return; s_play_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr); std::thread(microphone).detach(); std::thread(loudspeakers).detach(); fprintf(stderr, "[voice] ready\n"); };
    reg("cellVoiceStart", start); reg("cellVoiceStartEx", start); reg("cellVoiceCreatePort", create); reg("cellVoiceDeletePort", remove); reg("cellVoiceGetPortInfo", info); reg("cellVoiceReadFromOPort", take); reg("cellVoiceWriteToIPort", give);
}
#else
extern "C" int tm_voice_state(void) { return VOICE_AWAY; }
extern "C" int tm_voice_open(void) { return 0; }
extern "C" const char* tm_voice_key(void) { return ""; }
extern "C" int tm_voice_speakers(int*, int) { return 0; }
extern "C" void tm_voice_set(const char*) {}
extern "C" void tm_voice_volume(int) {}
extern "C" int tm_voice_key_of(const char* name) { return cellPad_key_of(name); }
void tm_voice_register(void) { fprintf(stderr, "[voice] built without it\n"); }
#endif
