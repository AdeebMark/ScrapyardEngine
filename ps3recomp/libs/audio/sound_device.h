/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The device the sound is played on: Windows' default one, whatever that is at the moment.
 *
 * Opening one can take Windows half a minute, on a PC without a processor to spare, and ten seconds for a headset that was asleep. So a thread of its own looks after it,
 * from the start of the program on: it opens the default device, hands it over with its queue full of silence, looks for the next one when Windows names another or this one
 * is gone, and plays out and closes the one that was given back. Who mixes never waits for any of that; he looks whether something has arrived. */
#ifndef SOUND_DEVICE_H
#define SOUND_DEVICE_H
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <wrl/client.h>
#include <cstdint>
#include <string>

namespace sound {
struct Device {
    Microsoft::WRL::ComPtr<IAudioClient> client; Microsoft::WRL::ComPtr<IAudioRenderClient> render; HANDLE more = nullptr;      // more: it has taken something
    uint32_t size = 0, period = 0; int speakers = 2; std::wstring id; double opened_ms = 0; bool replaced = false;             // replaced: another one plays, but this one still has something
    Device* next = nullptr;
    ~Device() { if (client) client->Stop(); if (more) CloseHandle(more); }
    HRESULT queued(uint32_t& frames) { UINT32 n = 0; const HRESULT hr = client->GetCurrentPadding(&n); frames = n; return hr; }
    HRESULT silence(uint32_t up_to);
};
void device_look();                       // somebody wants sound: from now on there is one as soon as there can be
Device* device_arrived();                 // a new one, once; it is the caller's until he gives it back
void device_wait(unsigned ms);            // until one arrives
void device_back(Device* d, bool lost);   // lost: it does not play any more, another one is needed
}
#endif
