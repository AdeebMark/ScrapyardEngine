/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* See sound_device.h. */
#ifdef _WIN32
#include "sound_device.h"
#include "sound_ring.h"
#include "sound_out.h"
#include <atomic>
#include <mutex>
#include <thread>
#include <mmreg.h>
#include <ks.h>
#include <ksmedia.h>
#include "ps3emu/thread_name.h"
using Microsoft::WRL::ComPtr;
namespace sound {
namespace {
constexpr HRESULT kNone = HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
HANDLE go() { static const HANDLE h = CreateEventW(nullptr, FALSE, FALSE, nullptr); return h; }
HANDLE there() { static const HANDLE h = CreateEventW(nullptr, FALSE, FALSE, nullptr); return h; }
std::atomic<Device*> arrived, back; std::atomic<bool> lost, named;

struct Listener final : IMMNotificationClient {      // lives as long as the program
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override { const bool us = id == __uuidof(IUnknown) || id == __uuidof(IMMNotificationClient); *out = us ? this : nullptr; return us ? S_OK : E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow flow, ERole role, LPCWSTR) override { if (flow == eRender && role == eConsole) { named = true; SetEvent(go()); } return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override { return S_OK; }
};
int setting(const char* name) { const char* const e = getenv(name); return e ? atoi(e) : 0; }

/* Two loudspeakers get the stereo mix, 5.1 and 7.1 the title's own channels, headphones and everything else what Windows makes of stereo. */
WAVEFORMATEXTENSIBLE format_for(int speakers, bool at_the_sides)
{
    WAVEFORMATEXTENSIBLE f{}; auto& w = f.Format; w.nChannels = (WORD)speakers; w.nSamplesPerSec = kRate; w.wBitsPerSample = 32; w.nBlockAlign = (WORD)(speakers * 4); w.nAvgBytesPerSec = kRate * w.nBlockAlign;
    w.wFormatTag = WAVE_FORMAT_EXTENSIBLE; w.cbSize = sizeof f - sizeof w; f.Samples.wValidBitsPerSample = 32; f.SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
    f.dwChannelMask = speakers == 8 ? KSAUDIO_SPEAKER_7POINT1_SURROUND : speakers == 2 ? KSAUDIO_SPEAKER_STEREO : at_the_sides ? KSAUDIO_SPEAKER_5POINT1_SURROUND : KSAUDIO_SPEAKER_5POINT1; return f;
}

struct Keeper {
    ComPtr<IMMDeviceEnumerator> list; Listener listener; std::wstring playing; const char* step = "";
    /* S_FALSE: the default device is the one that plays. */
    HRESULT open(Device& d)
    {
        HRESULT hr; ComPtr<IMMDevice> device; step = "the list of devices";
        if (!list) { if (FAILED(hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&list)))) return hr; list->RegisterEndpointNotificationCallback(&listener); }
        step = "the default device"; if (FAILED(hr = list->GetDefaultAudioEndpoint(eRender, eConsole, &device))) return hr;
        if (LPWSTR id = nullptr; SUCCEEDED(device->GetId(&id)) && id) { d.id = id; CoTaskMemFree(id); }
        if (!playing.empty() && d.id == playing) return S_FALSE;
        int speakers = 2; bool sides = false;
        const auto activate = [&] { d.client.Reset(); return device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)d.client.GetAddressOf()); };
        step = "Activate"; if (FAILED(hr = activate())) return hr;
        if (WAVEFORMATEX* own = nullptr; SUCCEEDED(d.client->GetMixFormat(&own)) && own) {
            speakers = own->nChannels < 6 ? 2 : own->nChannels < 8 ? 6 : 8;
            if (own->wFormatTag == WAVE_FORMAT_EXTENSIBLE) sides = ((const WAVEFORMATEXTENSIBLE*)own)->dwChannelMask & (SPEAKER_SIDE_LEFT | SPEAKER_SIDE_RIGHT);
            CoTaskMemFree(own);
        }
        if (const int n = setting("AUDIO_SPEAKERS"); n == 2 || n == 6 || n == 8) speakers = n;
        /* 60 ms in the queue: with every processor busy the thread that fills it may be late. And three periods at least, or there is nothing to spare when one is taken. */
        REFERENCE_TIME period = 0, queue = 600000; if (const int ms = setting("PS3_AUDIO_BUF_MS"); ms >= 10 && ms <= 500) queue = ms * 10000ll;
        if (FAILED(d.client->GetDevicePeriod(&period, nullptr)) || period <= 0) period = 100000;
        queue = std::max(queue, 3 * period); step = "Initialize"; hr = E_FAIL;
        for (const int n : { speakers, 2 }) {      // Windows converts what the device cannot do itself
            const auto f = format_for(n, sides); constexpr DWORD convert = AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
            for (const DWORD tell : { (DWORD)AUDCLNT_STREAMFLAGS_EVENTCALLBACK, (DWORD)0 }) {      // without the event we look every millisecond
                if (FAILED(hr) && d.speakers == 0 && FAILED(hr = activate())) return hr;      // one that has refused once takes nothing more
                hr = d.client->Initialize(AUDCLNT_SHAREMODE_SHARED, tell | convert, queue, 0, &f.Format, nullptr); d.speakers = SUCCEEDED(hr) ? n : 0;
                if (SUCCEEDED(hr)) { if (tell) { d.more = CreateEventW(nullptr, FALSE, FALSE, nullptr); d.client->SetEventHandle(d.more); } break; }
            }
            if (SUCCEEDED(hr)) break;
        }
        if (FAILED(hr)) return hr;
        UINT32 size = 0; step = "the queue"; if (FAILED(hr = d.client->GetBufferSize(&size)) || FAILED(hr = d.client->GetService(IID_PPV_ARGS(&d.render)))) return hr;
        d.size = size; d.period = std::min((uint32_t)(period * kRate / 10000000), size / 2); d.silence(size); step = "Start"; return d.client->Start();
    }
    void clear_up()
    {
        for (Device* d = back.exchange(nullptr); d;) {
            Device* const next = d->next; uint32_t left = 0;
            if (d->replaced) { for (int i = 0; i < 30 && SUCCEEDED(d->queued(left)) && left; i++) Sleep(10); Sleep(d->period * 1000 / kRate + 1); }      // its last sounds
            delete d; d = next;
        }
    }
    void run()
    {
        ps3_thread_name("sound device"); SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST); CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        bool need = true; int tries = 0; ULONGLONG since = 0; HRESULT said = S_OK;
        for (;;) {
            clear_up();
            if (lost.exchange(false)) { playing.clear(); need = true; if (GetTickCount64() - since > 1000) tries = 0; else Sleep(tries < 20 ? 100 : 1000); }      // one that is gone at once each time is not tried a hundred times a second
            if (named.exchange(false)) { need = true; tries = 0; }
            if (need) {
                auto* const d = new Device; const uint64_t from = GetTickCount64(); const HRESULT hr = open(*d); d->opened_ms = (double)(GetTickCount64() - from);
                if (hr == S_OK) { playing = d->id; delete arrived.exchange(d); SetEvent(there()); since = GetTickCount64(); if (FAILED(said)) say("[sound] sound again\n"); said = S_OK; }
                else {
                    if (FAILED(hr) && hr != said) say("[sound] no sound: %s, 0x%08lX. Tried again until there is a device\n", step, (unsigned long)hr);
                    if (FAILED(hr)) { said = hr; if (hr != kNone && list) { list->UnregisterEndpointNotificationCallback(&listener); list.Reset(); } }      // Windows' sound service may have been started anew: the old list hears nothing any more
                    delete d;
                }
                need = FAILED(hr); tries++;
            }
            WaitForSingleObject(go(), !need ? INFINITE : tries < 20 ? 100 : 1000);
        }
    }
};
}

HRESULT Device::silence(uint32_t up_to)
{
    uint32_t have = 0; BYTE* at = nullptr; HRESULT hr = queued(have); if (FAILED(hr) || have >= up_to) return hr;
    return FAILED(hr = render->GetBuffer(up_to - have, &at)) ? hr : render->ReleaseBuffer(up_to - have, AUDCLNT_BUFFERFLAGS_SILENT);
}
void device_look() { static std::once_flag once; std::call_once(once, [] { there(); go(); std::thread([] { static Keeper* const k = new Keeper; k->run(); }).detach(); }); }
Device* device_arrived() { return arrived.load(std::memory_order_relaxed) ? arrived.exchange(nullptr) : nullptr; }
void device_wait(unsigned ms) { if (!arrived) WaitForSingleObject(there(), ms); }
void device_back(Device* d, bool gone)
{
    if (!d) return;
    d->replaced = !gone; d->next = back; while (!back.compare_exchange_weak(d->next, d)) {}
    if (gone) lost = true;
    SetEvent(go());
}
}
#endif
