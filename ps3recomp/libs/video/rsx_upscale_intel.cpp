/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Intel XeSS for Direct3D 12, with Intel's own headers. */
#ifdef _WIN32
#include "rsx_upscale_engine.h"
#if __has_include("xess/xess_d3d12.h")
#include "xess/xess.h"
#include "xess/xess_d3d12.h"
namespace {
#define ALL(X) X(xessGetVersion) X(xessGetProperties) X(xessSetVelocityScale) X(xessForceLegacyScaleFactors) X(xessSetLoggingCallback) X(xessD3D12CreateContext) X(xessD3D12Init) X(xessD3D12Execute)
bool good(xess_result_t r, const char* what) { return r >= 0 || up_wrong("XeSS", what, r); }
void tells(const char* text, xess_logging_level_t) { fprintf(stderr, "[upscale] xess: %s\n", text); }

struct Xess final : up_engine {
#define X(f) decltype(&::f) f{};
    ALL(X)
#undef X
    xess_context_handle_t it = nullptr; xess_2d_t to{};
    const char* name() const override { return "XeSS"; }
    const wchar_t* file() const override { return L"libxess.dll"; }
    std::string open(ID3D12Device* d, IDXGIAdapter1* card, const std::wstring& folder, const std::wstring&) override
    {
        if (up_no_card(card)) return "It needs a graphics card.";
        const std::string damaged = "Its file is missing or damaged."; const std::wstring at = folder + L"\\" + file(); if (!up_untouched(at)) return damaged;
        const HMODULE m = LoadLibraryExW(at.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH); if (!m) { up_wrong("XeSS", "load", GetLastError()); return damaged; }
#define X(f) if (!(f = reinterpret_cast<decltype(f)>(GetProcAddress(m, #f)))) return damaged;
        ALL(X)
#undef X
        const xess_result_t r = xessD3D12CreateContext(d, &it); if (r < 0) it = nullptr;
        if (r == XESS_RESULT_ERROR_UNSUPPORTED_DEVICE) return "This card is too old for it.";
        if (r == XESS_RESULT_ERROR_UNSUPPORTED_DRIVER) return "It needs a newer graphics driver.";
        if (!good(r, "start")) return "It did not start.";
        xess_version_t v{}; xessGetVersion(&v); fprintf(stderr, "[upscale] xess: version %u.%u.%u\n", v.major, v.minor, v.patch);
        xessSetLoggingCallback(it, g_up_talk ? XESS_LOGGING_LEVEL_DEBUG : XESS_LOGGING_LEVEL_WARNING, tells); xessForceLegacyScaleFactors(it, true); return "";      /* a step means what it does with the other two: 1.5, 2, 3 */
    }
    bool make(ID3D12GraphicsCommandList*, const up_sizes& s, const std::string&) override
    {
        static const xess_quality_settings_t steps[] = { XESS_QUALITY_SETTING_AA, XESS_QUALITY_SETTING_QUALITY, XESS_QUALITY_SETTING_PERFORMANCE, XESS_QUALITY_SETTING_ULTRA_PERFORMANCE };
        xess_d3d12_init_params_t p{}; to = p.outputResolution = { s.out_w, s.out_h }; p.qualitySetting = steps[s.step()]; return good(xessD3D12Init(it, &p), "make") && good(xessSetVelocityScale(it, 1, 1), "scale");
    }
    bool draw(const up_frame& f) override
    {
        xess_d3d12_execute_params_t e{}; e.pColorTexture = f.light; e.pVelocityTexture = f.motion; e.pDepthTexture = f.depth; e.pOutputTexture = f.to; e.inputWidth = f.size.w; e.inputHeight = f.size.h;
        e.jitterOffsetX = f.aside[0]; e.jitterOffsetY = f.aside[1]; e.exposureScale = f.bright; e.resetHistory = f.fresh; return good(xessD3D12Execute(it, f.list, &e), "draw");
    }
    void drop() override {}                      /* it is made over in its place */
    uint64_t memory() override { xess_properties_t p{}; return xessGetProperties(it, &to, &p) >= 0 ? p.tempBufferHeapSize + p.tempTextureHeapSize : 0; }
} xess;
}
up_engine* const up_intel = &xess;
#else
up_engine* const up_intel = nullptr;
#endif
#endif
