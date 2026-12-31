/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* AMD FSR for Direct3D 12, with AMD's own headers. Its loader picks the newest version this card can do: FSR 4 on a Radeon RX 9000, else FSR 3. */
#ifdef _WIN32
#include "rsx_upscale_engine.h"
#if __has_include("ffx_upscale.h")
#include "ffx_upscale.h"
#include "dx12/ffx_api_dx12.h"
#include <vector>
namespace {
bool good(ffxReturnCode_t r, const char* what) { return r == FFX_API_RETURN_OK || up_wrong("FSR", what, r); }
void tells(uint32_t kind, const wchar_t* text) { static int n; if (g_up_talk || (kind == FFX_API_MESSAGE_TYPE_ERROR && n++ < 20)) fprintf(stderr, "[upscale] fsr: %ls\n", text); }

struct Fsr final : up_engine {
    ID3D12Device* dev = nullptr; ffxContext it = nullptr; PfnFfxCreateContext create{}; PfnFfxDestroyContext destroy{}; PfnFfxQuery query{}; PfnFfxDispatch dispatch{};
    const char* name() const override { return "FSR"; }
    const wchar_t* file() const override { return L"amd_fidelityfx_upscaler_dx12.dll"; }
    std::string open(ID3D12Device* d, IDXGIAdapter1* card, const std::wstring& folder, const std::wstring&) override
    {
        if (up_no_card(card)) return "It needs a graphics card.";
        const char* const damaged = "One of its files is missing or damaged."; const std::wstring loader = folder + L"\\amd_fidelityfx_loader_dx12.dll"; if (!up_untouched(loader) || !up_untouched(folder + L"\\" + file())) return damaged;
        const HMODULE m = LoadLibraryExW(loader.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH); if (!m) { up_wrong("FSR", "load", GetLastError()); return damaged; }
        auto take = [m](auto& f, const char* n) { f = reinterpret_cast<std::remove_reference_t<decltype(f)>>(GetProcAddress(m, n)); return f != nullptr; };
        if (!take(create, "ffxCreateContext") || !take(destroy, "ffxDestroyContext") || !take(query, "ffxQuery") || !take(dispatch, "ffxDispatch")) return damaged;
        dev = d; uint64_t n = 8, id[8]; const char* names[8]{}; ffxQueryDescGetVersions q{}; q.header.type = FFX_API_QUERY_DESC_TYPE_GET_VERSIONS; q.createDescType = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE; q.device = d; q.outputCount = &n; q.versionIds = id; q.versionNames = names;
        const ffxReturnCode_t r = query(nullptr, &q.header); if (r == FFX_API_RETURN_NO_PROVIDER) return damaged; if (!good(r, "versions") || !n) return "It does not run on this card.";
        for (uint64_t i = 0; i < n && i < 8; i++) fprintf(stderr, "[upscale] fsr: this card can do %s\n", names[i] ? names[i] : "?");
        return "";
    }
    bool make(ID3D12GraphicsCommandList*, const up_sizes& s, const std::string&) override
    {
        ffxCreateBackendDX12Desc on{}; on.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12; on.device = dev;
        ffxCreateContextDescUpscaleVersion as{}; as.header = { FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE_VERSION, &on.header }; as.version = FFX_UPSCALER_VERSION;
        ffxCreateContextDescUpscale c{}; c.header = { FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE, &as.header }; c.flags = FFX_UPSCALE_ENABLE_HIGH_DYNAMIC_RANGE; c.maxRenderSize = { s.w, s.h }; c.maxUpscaleSize = { s.out_w, s.out_h }; c.fpMessage = tells;
        if (good(create(&it, &c.header, nullptr), "make")) return true;
        it = nullptr; return false;
    }
    bool draw(const up_frame& f) override
    {
        const uint32_t read = FFX_API_RESOURCE_STATE_COMPUTE_READ; ffxDispatchDescUpscale d{}; d.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE; d.commandList = f.list;
        d.color = ffxApiGetResourceDX12(f.light, read); d.depth = ffxApiGetResourceDX12(f.depth, read); d.motionVectors = ffxApiGetResourceDX12(f.motion, read); d.exposure = ffxApiGetResourceDX12(f.exposure, read); d.output = ffxApiGetResourceDX12(f.to, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
        d.renderSize = { f.size.w, f.size.h }; d.upscaleSize = { f.size.out_w, f.size.out_h }; d.jitterOffset = { f.aside[0], f.aside[1] }; d.motionVectorScale = { 1, 1 }; d.frameTimeDelta = f.ms; d.preExposure = 1; d.reset = f.fresh;
        d.cameraNear = f.nearest; d.cameraFar = f.farthest; d.cameraFovAngleVertical = f.fov; d.viewSpaceToMetersFactor = 1; return it && good(dispatch(&it, &d.header), "draw");
    }
    void drop() override { if (it) destroy(&it, nullptr); it = nullptr; }
    uint64_t memory() override
    {
        FfxApiEffectMemoryUsage m{}; ffxQueryDescUpscaleGetGPUMemoryUsage q{}; q.header.type = FFX_API_QUERY_DESC_TYPE_UPSCALE_GPU_MEMORY_USAGE; q.gpuMemoryUsageUpscaler = &m; return it && query(&it, &q.header) == FFX_API_RETURN_OK ? m.totalUsageInBytes : 0;
    }
} fsr;
}
up_engine* const up_amd = &fsr;
#else
up_engine* const up_amd = nullptr;
#endif
#endif
