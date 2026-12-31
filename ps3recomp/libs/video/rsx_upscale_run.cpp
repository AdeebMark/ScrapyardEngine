/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
#ifdef _WIN32
#include "rsx_upscale_run.h"
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <d3dcompiler.h>
#include <wrl/client.h>
#define RSX_D3D_API_PLAIN
#include "rsx_d3d_api.h"
#include "rsx_upscale.h"
extern "C" int ps3_host_quitting(void);      /* cellSysutil.c */
using Microsoft::WRL::ComPtr;
bool g_up_talk;

bool up_wrong(const char* who, const char* what, long long code)
{
    static std::atomic<int> said; if (said++ < 20) fprintf(stderr, "[upscale] %s: %s: %lld (0x%08X)\n", who, what, code, (unsigned)code); return false;
}

namespace {
enum Stage { asleep, busy, made, refused };
const struct { const char* id; int number; } kNames[] = { { "dlss", 1 }, { "fsr", 2 }, { "xess", 3 } };
struct Life {
    up_engine* engine = nullptr; const char* id = ""; bool looked = false, left_out = false;
    std::atomic<int> stage{ asleep }; bool open = false, talked = false; up_sizes is, want; int rest = 0, wrong = 0, good = 0; std::string why, card; std::wstring keep;
    std::thread thread;
    ~Life() { if (thread.joinable()) thread.detach(); }
} me;
constexpr int kRest = 10, kProven = 120, kWrong = 3;

up_engine* engine_of(int number)
{
    if (g_rsx_d3d.foreign) return g_rsx_d3d.engines ? g_rsx_d3d.engines[number] : nullptr;
    up_engine* const own[] = { nullptr, up_nvidia, up_amd, up_intel }; return own[number];
}
std::wstring beside_program() { wchar_t p[MAX_PATH]; const DWORD n = GetModuleFileNameW(nullptr, p, MAX_PATH); std::wstring s(p, n); return s.substr(0, s.find_last_of(L'\\')); }
/* Where a test says, beside the program, or where tools/get_dlss.py puts it. */
std::wstring folder_of(const char* id, const wchar_t* file)
{
    wchar_t e[MAX_PATH]; const DWORD n = GetEnvironmentVariableW(L"LD_UPSCALE_DLLS", e, MAX_PATH); const std::wstring here = beside_program();
    for (const std::wstring& at : { std::wstring(e, n < MAX_PATH ? n : 0), here, here + L"\\..\\sdk\\" + std::wstring(id, id + strlen(id)) + L"\\bin" })
        if (!at.empty() && GetFileAttributesW((at + L"\\" + file).c_str()) != INVALID_FILE_ATTRIBUTES) return at;
    return {};
}
ComPtr<IDXGIAdapter1> card_of(ID3D12Device* dev, DXGI_ADAPTER_DESC1& about)
{
    ComPtr<IDXGIFactory4> f; ComPtr<IDXGIAdapter1> a; about = {};
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&f))) || FAILED(f->EnumAdapterByLuid(dev->GetAdapterLuid(), IID_PPV_ARGS(&a))) || FAILED(a->GetDesc1(&about))) return nullptr;
    return a;
}
bool nvidia_rtx(const DXGI_ADAPTER_DESC1& c) { return c.VendorId == 0x10DE && wcsstr(c.Description, L"RTX"); }

/* While its first pictures are made its name stands in a file. Found there at the next start, the game has not come through them. */
std::wstring trying() { return me.keep + L"\\trying.txt"; }
void look()
{
    me.looked = true; const char *want = getenv("LD_UPSCALER"), *talk = getenv("LD_UPSCALE_LOG"); g_up_talk = talk && *talk == '1';
    for (const auto& k : kNames) if (want && !strcmp(want, k.id)) { me.engine = engine_of(k.number); me.id = k.id; }
    if (!me.engine) return;
    me.keep = beside_program() + L"\\upscaler"; CreateDirectoryW(me.keep.c_str(), nullptr);
    char was[16] = {}; if (FILE* f = _wfopen(trying().c_str(), L"rb")) { fread(was, 1, sizeof was - 1, f); fclose(f); } me.left_out = !strcmp(was, me.id);
}
bool open_it(ID3D12Device* dev)
{
    DXGI_ADAPTER_DESC1 about; const auto card = card_of(dev, about); const std::wstring at = folder_of(me.id, me.engine->file());
    char text[256] = {}; WideCharToMultiByte(CP_UTF8, 0, about.Description, -1, text, sizeof text - 1, nullptr, nullptr); me.card = text;
    if (!card) me.why = "The graphics card gave no answer.";
    else if (!strcmp(me.id, "dlss") && !nvidia_rtx(about)) me.why = "It needs an NVIDIA RTX card.";
    else if (at.empty()) me.why = "Its file is missing.";
    else me.why = me.engine->open(dev, card.Get(), at, me.keep);
    return me.why.empty();
}
bool make_it(ID3D12Device* dev, ID3D12CommandQueue* queue)
{
    ComPtr<ID3D12CommandAllocator> a; ComPtr<ID3D12GraphicsCommandList> l; ComPtr<ID3D12Fence> f;
    if (FAILED(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&a))) || FAILED(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, a.Get(), nullptr, IID_PPV_ARGS(&l))) || FAILED(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&f)))) return false;
    const bool ok = me.engine->make(l.Get(), me.want, me.card); l->Close(); if (!ok) return false;
    ID3D12CommandList* one = l.Get(); queue->ExecuteCommandLists(1, &one); if (FAILED(queue->Signal(f.Get(), 1))) return false;
    for (int i = 0; f->GetCompletedValue() < 1 && i < 20000; i++) Sleep(1);
    return f->GetCompletedValue() == 1;
}
void work(ID3D12Device* dev, ID3D12CommandQueue* queue, std::function<bool()> first)
{
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL); LARGE_INTEGER a, b, hz; QueryPerformanceFrequency(&hz); QueryPerformanceCounter(&a);
    if (!me.open) { if (!first()) me.why = "The graphics card did not take it."; else me.open = open_it(dev); } else me.engine->drop();
    if (me.open && !make_it(dev, queue)) me.why = "It did not start at this size.";
    QueryPerformanceCounter(&b); const double ms = (double)(b.QuadPart - a.QuadPart) * 1e3 / (double)hz.QuadPart;
    if (me.why.empty()) fprintf(stderr, "[upscale] %s ready in %.0f ms: %ux%u to %ux%u, %.0f MB, on %s\n", me.engine->name(), ms, me.want.w, me.want.h, me.want.out_w, me.want.out_h, (double)me.engine->memory() / 1048576, me.card.c_str());
    else fprintf(stderr, "[upscale] %s cannot run: %s\n", me.engine->name(), me.why.c_str());
    me.is = me.want; me.stage = me.why.empty() ? made : refused;
}
}

namespace up {
bool chosen() { if (!me.looked) look(); return me.engine; }
const char* name() { return me.engine ? me.engine->name() : ""; }
bool again() { const bool was = me.left_out; me.left_out = false; me.talked = me.talked && !was; return was; }
bool ready(ID3D12Device* dev, ID3D12CommandQueue* queue, const up_sizes& want, const std::function<bool()>& first, void (*say)(const char*, unsigned))
{
    if (!chosen()) return false;
    if (me.wrong >= kWrong && me.stage == made) { me.why = "It stopped after an error."; me.stage = refused; fprintf(stderr, "[upscale] %s: %s\n", name(), me.why.c_str()); }
    if ((me.left_out || me.stage == refused) && !me.talked) {
        me.talked = true; const std::string text = std::string(name()) + (me.left_out ? " IS OFF: THE GAME STOPPED WITH IT LAST TIME. F6 TRIES IT AGAIN" : " IS OFF. " + me.why); say(text.c_str(), 8000); fprintf(stderr, "[upscale] %s\n", text.c_str());
    }
    if (me.left_out || me.stage == refused || me.stage == busy) return false;
    if (me.stage == made) { if (me.is == want) { me.rest = 0; return true; } if (++me.rest <= kRest) return false; }      /* by then no picture on its way uses it */
    if (me.thread.joinable()) me.thread.join();
    me.rest = 0; me.want = want; me.stage = busy; me.thread = std::thread(work, dev, queue, first); return false;
}
bool draw(const up_frame& f)
{
    if (!me.good && !me.wrong) if (FILE* t = _wfopen(trying().c_str(), L"wb")) { fputs(me.id, t); fclose(t); }
    const bool ok = me.engine->draw(f); me.wrong = ok ? 0 : me.wrong + 1; if (ok && (++me.good == kProven || (me.good < kProven && ps3_host_quitting()))) DeleteFileW(trying().c_str());      /* a game that is being closed has not been stopped by it */
    return ok;
}
}

extern "C" int ups_possible(ID3D12Device* dev, const char* name)
{
    for (const auto& k : kNames) if (!strcmp(name, k.id)) {
        up_engine* const e = engine_of(k.number); DXGI_ADAPTER_DESC1 about; if (!e || folder_of(k.id, e->file()).empty() || !card_of(dev, about)) return 0;
        return k.number == 1 ? nvidia_rtx(about) : !(about.Flags & DXGI_ADAPTER_FLAG_SOFTWARE);
    }
    return 0;
}

/* ---- the makers' files ---- */
#include <wintrust.h>
#include <softpub.h>
#pragma comment(lib, "wintrust.lib")
/* Some of the loaders take a file that was cut or changed, and the game stops in it. Its signature covers every byte, and Windows can check that without the
 * network. Only that counts here: a certificate this PC cannot follow up to its root, or one that has run out since, says nothing about the bytes. */
bool up_untouched(const std::wstring& file)
{
    WINTRUST_FILE_INFO what{ sizeof what, file.c_str() }; WINTRUST_DATA ask{ sizeof ask }; GUID how = WINTRUST_ACTION_GENERIC_VERIFY_V2; const HWND nobody = (HWND)INVALID_HANDLE_VALUE;
    ask.dwUIChoice = WTD_UI_NONE; ask.dwUnionChoice = WTD_CHOICE_FILE; ask.pFile = &what; ask.dwStateAction = WTD_STATEACTION_VERIFY; ask.dwProvFlags = WTD_REVOCATION_CHECK_NONE | WTD_CACHE_ONLY_URL_RETRIEVAL;
    const LONG said = WinVerifyTrust(nobody, &how, &ask); ask.dwStateAction = WTD_STATEACTION_CLOSE; WinVerifyTrust(nobody, &how, &ask);
    for (const LONG fine : { (LONG)ERROR_SUCCESS, (LONG)CERT_E_CHAINING, (LONG)CERT_E_UNTRUSTEDROOT, (LONG)CERT_E_EXPIRED, (LONG)CERT_E_REVOCATION_FAILURE }) if (said == fine) return true;
    fprintf(stderr, "[upscale] %ls is not as its maker left it (0x%08lX)\n", file.c_str(), (unsigned long)said); return false;
}
bool up_no_card(IDXGIAdapter1* a) { DXGI_ADAPTER_DESC1 d; return !a || FAILED(a->GetDesc1(&d)) || (d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE); }
#endif
