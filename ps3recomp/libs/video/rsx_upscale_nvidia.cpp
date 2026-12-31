/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* NVIDIA DLSS for Direct3D 12, with NVIDIA's own headers. nvsdk_ngx_d.lib is only the way to the driver, which loads nvngx_dlss.dll itself. */
#ifdef _WIN32
#include "rsx_upscale_engine.h"
#if __has_include("nvsdk_ngx.h")
#include "nvsdk_ngx.h"
#include "nvsdk_ngx_defs.h"
#include "nvsdk_ngx_params.h"
#include "nvsdk_ngx_helpers.h"
#pragma comment(lib, "nvsdk_ngx_d.lib")
namespace {
const char kProject[] = "7d1f0c52-3a6e-4f0b-9a57-2c1b6e9d4f38", kVersion[] = "1.0";      /* NGX wants a program to have a name of this kind */
bool good(NVSDK_NGX_Result r, const char* what) { return NVSDK_NGX_SUCCEED(r) || up_wrong("DLSS", what, (long long)(unsigned)r); }
void NVSDK_CONV tells(const char* text, NVSDK_NGX_Logging_Level, NVSDK_NGX_Feature) { if (g_up_talk) fprintf(stderr, "[upscale] ngx: %s", text); }

struct Dlss final : up_engine {
    NVSDK_NGX_Parameter* all = nullptr; NVSDK_NGX_Handle* it = nullptr; std::wstring at; const wchar_t* folders[1]{}; NVSDK_NGX_FeatureCommonInfo common{};
    const char* name() const override { return "DLSS"; }
    const wchar_t* file() const override { return L"nvngx_dlss.dll"; }
    std::string open(ID3D12Device* dev, IDXGIAdapter1* card, const std::wstring& folder, const std::wstring& keep) override
    {
        at = folder; folders[0] = at.c_str(); common.PathListInfo = { folders, 1 }; common.LoggingInfo.LoggingCallback = tells; common.LoggingInfo.DisableOtherLoggingSinks = true; common.LoggingInfo.MinimumLoggingLevel = g_up_talk ? NVSDK_NGX_LOGGING_LEVEL_VERBOSE : NVSDK_NGX_LOGGING_LEVEL_OFF;
        NVSDK_NGX_FeatureDiscoveryInfo ask{}; ask.SDKVersion = NVSDK_NGX_Version_API; ask.FeatureID = NVSDK_NGX_Feature_SuperSampling; ask.Identifier.IdentifierType = NVSDK_NGX_Application_Identifier_Type_Project_Id;
        ask.Identifier.v.ProjectDesc = { kProject, NVSDK_NGX_ENGINE_TYPE_CUSTOM, kVersion }; ask.ApplicationDataPath = keep.c_str(); ask.FeatureInfo = &common;
        /* The answer itself first: when the question fails, what it asks for reads as nothing, so as yes. */
        NVSDK_NGX_FeatureRequirement needs{}; const NVSDK_NGX_Result r = NVSDK_NGX_D3D12_GetFeatureRequirements(card, &ask, &needs); const unsigned no = needs.FeatureSupported;
        if (r == NVSDK_NGX_Result_FAIL_NotImplemented) return "Its file is missing or damaged.";
        if (r == NVSDK_NGX_Result_FAIL_FeatureNotSupported || (NVSDK_NGX_SUCCEED(r) && (no & NVSDK_NGX_FeatureSupportResult_AdapterUnsupported))) return "It needs an NVIDIA RTX card.";
        if (!good(r, "question")) return "It did not start.";
        if (no & NVSDK_NGX_FeatureSupportResult_DriverVersionUnsupported) return "It needs a newer NVIDIA driver.";
        if (no & NVSDK_NGX_FeatureSupportResult_OSVersionBelowMinimumSupported) return "It needs a newer Windows.";
        if (no || !good(NVSDK_NGX_D3D12_Init_with_ProjectID(kProject, NVSDK_NGX_ENGINE_TYPE_CUSTOM, kVersion, keep.c_str(), dev, &common, NVSDK_NGX_Version_API), "start") || !good(NVSDK_NGX_D3D12_GetCapabilityParameters(&all), "abilities")) return "It did not start.";
        int old = 0, can = 0; unsigned major = 0, minor = 0; all->Get(NVSDK_NGX_Parameter_SuperSampling_NeedsUpdatedDriver, &old); all->Get(NVSDK_NGX_Parameter_SuperSampling_Available, &can);
        if (old) { all->Get(NVSDK_NGX_Parameter_SuperSampling_MinDriverVersionMajor, &major); all->Get(NVSDK_NGX_Parameter_SuperSampling_MinDriverVersionMinor, &minor); char t[64]; snprintf(t, sizeof t, "It needs NVIDIA driver %u.%02u or newer.", major, minor); return t; }
        return can ? "" : "It did not start.";
    }
    /* NVIDIA's own order: its network K, and M where a point of the scene stands for two or more and the card is an RTX 40 or newer (older ones take twice the time for it). */
    static unsigned network(const up_sizes& s, const std::string& card)
    {
        const size_t p = card.find("RTX "); const bool late = p != std::string::npos && card.find("Quadro") == std::string::npos && p + 5 < card.size() && card[p + 4] >= '4' && card[p + 4] <= '9' && card[p + 5] >= '0' && card[p + 5] <= '9';
        return late && s.step() >= up_sizes::half ? NVSDK_NGX_DLSS_Hint_Render_Preset_M : NVSDK_NGX_DLSS_Hint_Render_Preset_K;
    }
    bool make(ID3D12GraphicsCommandList* l, const up_sizes& s, const std::string& card) override
    {
        /* Which of these it looks at goes by the sizes, not by the step it is told: they all say the same. */
        for (const char* n : { NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_DLAA, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_UltraQuality, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Quality,
                               NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Balanced, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Performance, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_UltraPerformance }) all->Set(n, network(s, card));
        all->Set(NVSDK_NGX_Parameter_FreeMemOnReleaseFeature, 1);
        static const NVSDK_NGX_PerfQuality_Value steps[] = { NVSDK_NGX_PerfQuality_Value_DLAA, NVSDK_NGX_PerfQuality_Value_MaxQuality, NVSDK_NGX_PerfQuality_Value_MaxPerf, NVSDK_NGX_PerfQuality_Value_UltraPerformance };
        NVSDK_NGX_DLSS_Create_Params p{}; p.Feature = { s.w, s.h, s.out_w, s.out_h, steps[s.step()] }; p.InFeatureCreateFlags = NVSDK_NGX_DLSS_Feature_Flags_IsHDR | NVSDK_NGX_DLSS_Feature_Flags_MVLowRes;
        if (good(NGX_D3D12_CREATE_DLSS_EXT(l, 1, 1, &it, all, &p), "make")) return true;
        it = nullptr; return false;
    }
    bool draw(const up_frame& f) override
    {
        NVSDK_NGX_D3D12_DLSS_Eval_Params e{}; e.Feature.pInColor = f.light; e.Feature.pInOutput = f.to; e.pInDepth = f.depth; e.pInMotionVectors = f.motion; e.pInExposureTexture = f.exposure;
        e.InRenderSubrectDimensions = { f.size.w, f.size.h }; e.InMVScaleX = e.InMVScaleY = 1; e.InJitterOffsetX = f.aside[0]; e.InJitterOffsetY = f.aside[1]; e.InFrameTimeDeltaInMsec = f.ms; e.InReset = f.fresh;
        return it && good(NGX_D3D12_EVALUATE_DLSS_EXT(f.list, it, all, &e), "draw");
    }
    void drop() override { if (it) NVSDK_NGX_D3D12_ReleaseFeature(it); it = nullptr; }
    uint64_t memory() override { unsigned long long n = 0; return all && NVSDK_NGX_SUCCEED(NGX_DLSS_GET_STATS(all, &n)) ? n : 0; }
} dlss;
}
up_engine* const up_nvidia = &dlss;
#else
up_engine* const up_nvidia = nullptr;
#endif
#endif
