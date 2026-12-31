/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* DLSS, FSR and XeSS through their makers' Vulkan side: the same three as the runtime has for Direct3D (rsx_upscale_engine.h), for the layer's
 * own device, lists and pictures. When they run is up to the runtime (rsx_upscale_run.cpp), as with DirectX. */
#include "vk12_int.h"
#include "rsx_upscale_engine.h"
using namespace vk12;

/* What the library wants of the device, switched on at the start where the card has it. */
static bool all_on(Device* d, const char* who, const char* const* ext, uint32_t n)
{
    bool ok = true; for (uint32_t i = 0; i < n; i++) if (!d->extensions.count(ext[i])) { fprintf(stderr, "[upscale] %s wants %s, which is not there\n", who, ext[i]); ok = false; } return ok;
}
static Device* device_of(ID3D12Device* d) { return (Device*)(ID3D12Device2*)d; }
/* The pictures of a call, each in the layout the libraries ask for. */
struct Pics {
    ID3D12GraphicsCommandList* l; Picture light, depth, motion, exposure, to; VkCommandBuffer cb;
    explicit Pics(const up_frame& f) : l(f.list), light(native_picture(l, f.light, false)), depth(native_picture(l, f.depth, false)), motion(native_picture(l, f.motion, false)), exposure(native_picture(l, f.exposure, false)), to(native_picture(l, f.to, true)), cb(native_begin(l)) {}
    ~Pics() { native_end(l); }
};

/* ---- NVIDIA DLSS ---- */
#if __has_include("nvsdk_ngx_vk.h")
#include "nvsdk_ngx.h"
#include "nvsdk_ngx_defs.h"
#include "nvsdk_ngx_params.h"
#include "nvsdk_ngx_vk.h"
#include "nvsdk_ngx_helpers.h"
#include "nvsdk_ngx_helpers_vk.h"
#pragma comment(lib, "nvsdk_ngx_d.lib")
namespace {
const char kProject[] = "7d1f0c52-3a6e-4f0b-9a57-2c1b6e9d4f38", kVersion[] = "1.0";
bool good(NVSDK_NGX_Result r, const char* what) { return NVSDK_NGX_SUCCEED(r) || up_wrong("DLSS (Vulkan)", what, (long long)(unsigned)r); }
void NVSDK_CONV tells(const char* m, NVSDK_NGX_Logging_Level, NVSDK_NGX_Feature) { if (g_up_talk) fprintf(stderr, "[upscale] ngx: %s", m); }
struct Dlss final : up_engine {
    Device* dev = nullptr; NVSDK_NGX_Parameter* all = nullptr; NVSDK_NGX_Handle* it = nullptr; std::wstring at; const wchar_t* folders[1]{}; NVSDK_NGX_FeatureCommonInfo common{};
    const char* name() const override { return "DLSS"; }
    const wchar_t* file() const override { return L"nvngx_dlss.dll"; }
    std::string open(ID3D12Device* d, IDXGIAdapter1*, const std::wstring& folder, const std::wstring& keep) override
    {
        dev = device_of(d); at = folder; folders[0] = at.c_str(); common.PathListInfo = { folders, 1 }; common.LoggingInfo.LoggingCallback = tells; common.LoggingInfo.DisableOtherLoggingSinks = true; common.LoggingInfo.MinimumLoggingLevel = g_up_talk ? NVSDK_NGX_LOGGING_LEVEL_VERBOSE : NVSDK_NGX_LOGGING_LEVEL_OFF;
        NVSDK_NGX_FeatureDiscoveryInfo ask{}; ask.SDKVersion = NVSDK_NGX_Version_API; ask.FeatureID = NVSDK_NGX_Feature_SuperSampling; ask.Identifier.IdentifierType = NVSDK_NGX_Application_Identifier_Type_Project_Id;
        ask.Identifier.v.ProjectDesc = { kProject, NVSDK_NGX_ENGINE_TYPE_CUSTOM, kVersion }; ask.ApplicationDataPath = keep.c_str(); ask.FeatureInfo = &common;
        NVSDK_NGX_FeatureRequirement needs{}; const NVSDK_NGX_Result r = NVSDK_NGX_VULKAN_GetFeatureRequirements(g_instance, dev->pd, &ask, &needs); const unsigned no = needs.FeatureSupported;
        if (r == NVSDK_NGX_Result_FAIL_NotImplemented) return "Its file is missing or damaged.";
        if (r == NVSDK_NGX_Result_FAIL_FeatureNotSupported || (NVSDK_NGX_SUCCEED(r) && (no & NVSDK_NGX_FeatureSupportResult_AdapterUnsupported))) return "It needs an NVIDIA RTX card.";
        const std::string not_started = "It did not start."; if (!good(r, "question")) return not_started;
        if (no & NVSDK_NGX_FeatureSupportResult_DriverVersionUnsupported) return "It needs a newer NVIDIA driver.";
        if (no & NVSDK_NGX_FeatureSupportResult_OSVersionBelowMinimumSupported) return "It needs a newer Windows.";
        uint32_t n = 0; VkExtensionProperties* e = nullptr; if (no || !good(NVSDK_NGX_VULKAN_GetFeatureDeviceExtensionRequirements(g_instance, dev->pd, &ask, &n, &e), "extensions")) return not_started;
        std::vector<const char*> names; for (uint32_t i = 0; i < n; i++) names.push_back(e[i].extensionName); if (!all_on(dev, "dlss", names.data(), n)) return not_started;
        if (!good(NVSDK_NGX_VULKAN_Init_with_ProjectID(kProject, NVSDK_NGX_ENGINE_TYPE_CUSTOM, kVersion, keep.c_str(), g_instance, dev->pd, dev->d, g_gipa, vk.GetDeviceProcAddr, &common, NVSDK_NGX_Version_API), "start") || !good(NVSDK_NGX_VULKAN_GetCapabilityParameters(&all), "abilities")) return not_started;
        int can = 0, old = 0; all->Get(NVSDK_NGX_Parameter_SuperSampling_NeedsUpdatedDriver, &old); all->Get(NVSDK_NGX_Parameter_SuperSampling_Available, &can); return old ? "It needs a newer NVIDIA driver." : can ? "" : not_started;
    }
    bool make(ID3D12GraphicsCommandList* l, const up_sizes& s, const std::string& card) override
    {
        const size_t p = card.find("RTX "); const bool late = p != std::string::npos && card.find("Quadro") == std::string::npos && card.size() > p + 5 && card[p + 4] >= '4' && card[p + 5] >= '0' && card[p + 5] <= '9';      /* as on the Direct3D side */
        const unsigned net = late && s.step() >= up_sizes::half ? NVSDK_NGX_DLSS_Hint_Render_Preset_M : NVSDK_NGX_DLSS_Hint_Render_Preset_K;
        for (const char* h : { NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_DLAA, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_UltraQuality, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Quality, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Balanced,
                               NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Performance, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_UltraPerformance }) all->Set(h, net);
        all->Set(NVSDK_NGX_Parameter_FreeMemOnReleaseFeature, 1);
        static const NVSDK_NGX_PerfQuality_Value steps[] = { NVSDK_NGX_PerfQuality_Value_DLAA, NVSDK_NGX_PerfQuality_Value_MaxQuality, NVSDK_NGX_PerfQuality_Value_MaxPerf, NVSDK_NGX_PerfQuality_Value_UltraPerformance };
        NVSDK_NGX_DLSS_Create_Params c{}; c.Feature = { s.w, s.h, s.out_w, s.out_h, steps[s.step()] }; c.InFeatureCreateFlags = NVSDK_NGX_DLSS_Feature_Flags_IsHDR | NVSDK_NGX_DLSS_Feature_Flags_MVLowRes;
        const bool ok = good(NGX_VULKAN_CREATE_DLSS_EXT1(dev->d, native_begin(l), 1, 1, &it, all, &c), "make"); native_end(l); if (!ok) it = nullptr; return ok;
    }
    bool draw(const up_frame& f) override
    {
        if (!it) return false;
        Pics p(f); auto res = [](const Picture& x, bool write) { return NVSDK_NGX_Create_ImageView_Resource_VK(x.view, x.image, x.range, x.format, x.w, x.h, write); };
        NVSDK_NGX_Resource_VK light = res(p.light, false), depth = res(p.depth, false), motion = res(p.motion, false), exposure = res(p.exposure, false), to = res(p.to, true);
        NVSDK_NGX_VK_DLSS_Eval_Params e{}; e.Feature.pInColor = &light; e.Feature.pInOutput = &to; e.pInDepth = &depth; e.pInMotionVectors = &motion; e.pInExposureTexture = &exposure;
        e.InRenderSubrectDimensions = { f.size.w, f.size.h }; e.InMVScaleX = e.InMVScaleY = 1; e.InJitterOffsetX = f.aside[0]; e.InJitterOffsetY = f.aside[1]; e.InFrameTimeDeltaInMsec = f.ms; e.InReset = f.fresh;
        return good(NGX_VULKAN_EVALUATE_DLSS_EXT(p.cb, it, all, &e), "draw");
    }
    void drop() override { if (it) NVSDK_NGX_VULKAN_ReleaseFeature(it); it = nullptr; }
    uint64_t memory() override { unsigned long long b = 0; return all && NVSDK_NGX_SUCCEED(NGX_DLSS_GET_STATS(all, &b)) ? b : 0; }
} dlss;
}
#define DLSS &dlss
#else
#define DLSS nullptr
#endif

/* ---- AMD FSR ---- */
#if __has_include("vk/ffx_api_vk.h")
#include "ffx_upscale.h"
#include "vk/ffx_api_vk.h"
namespace {
bool good(ffxReturnCode_t r, const char* what) { return r == FFX_API_RETURN_OK || up_wrong("FSR (Vulkan)", what, r); }
void says(uint32_t kind, const wchar_t* m) { static int n; if (g_up_talk || (kind == FFX_API_MESSAGE_TYPE_ERROR && n++ < 20)) fprintf(stderr, "[upscale] fsr: %ls\n", m); }
struct Fsr final : up_engine {
    Device* dev = nullptr; ffxContext it = nullptr; PfnFfxCreateContext create{}; PfnFfxDestroyContext destroy{}; PfnFfxQuery query{}; PfnFfxDispatch dispatch{};
    const char* name() const override { return "FSR"; }
    const wchar_t* file() const override { return L"amd_fidelityfx_upscaler_vk.dll"; }
    std::string open(ID3D12Device* d, IDXGIAdapter1* card, const std::wstring& folder, const std::wstring&) override
    {
        if (up_no_card(card)) return "It needs a graphics card.";
        dev = device_of(d); const std::string damaged = "One of its files is missing or damaged."; const std::wstring loader = folder + L"\\amd_fidelityfx_loader_vk.dll"; if (!up_untouched(loader) || !up_untouched(folder + L"\\" + file())) return damaged;
        const HMODULE m = LoadLibraryExW(loader.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH); if (!m) return damaged; auto take = [m](auto& f, const char* n) { f = reinterpret_cast<std::remove_reference_t<decltype(f)>>(GetProcAddress(m, n)); return f != nullptr; };
        if (!take(create, "ffxCreateContext") || !take(destroy, "ffxDestroyContext") || !take(query, "ffxQuery") || !take(dispatch, "ffxDispatch")) return damaged;
        uint64_t n = 8, id[8]; const char* names[8]{}; VkDeviceContext on{ dev->d, dev->pd, vk.GetDeviceProcAddr }; ffxQueryDescGetVersions q{}; q.header.type = FFX_API_QUERY_DESC_TYPE_GET_VERSIONS; q.createDescType = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE; q.device = &on; q.outputCount = &n; q.versionIds = id; q.versionNames = names;
        const ffxReturnCode_t r = query(nullptr, &q.header); if (r == FFX_API_RETURN_NO_PROVIDER) return damaged; if (!good(r, "versions") || !n) return "It does not run on this card.";
        for (uint64_t i = 0; i < n && i < 8; i++) fprintf(stderr, "[upscale] fsr (Vulkan): this card can do %s\n", names[i] ? names[i] : "?"); return "";
    }
    bool make(ID3D12GraphicsCommandList*, const up_sizes& s, const std::string&) override
    {
        ffxCreateBackendVKDesc on{}; on.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK; on.deviceContext = { dev->d, dev->pd, vk.GetDeviceProcAddr };
        ffxCreateContextDescUpscaleVersion as{}; as.header = { FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE_VERSION, &on.header }; as.version = FFX_UPSCALER_VERSION;
        ffxCreateContextDescUpscale c{}; c.header = { FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE, &as.header }; c.flags = FFX_UPSCALE_ENABLE_HIGH_DYNAMIC_RANGE; c.maxRenderSize = { s.w, s.h }; c.maxUpscaleSize = { s.out_w, s.out_h }; c.fpMessage = says;
        if (good(create(&it, &c.header, nullptr), "make")) return true;
        it = nullptr; return false;
    }
    static FfxApiResource res(const Picture& p, uint32_t state)
    {
        VkImageCreateInfo i{ VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO }; i.imageType = VK_IMAGE_TYPE_2D; i.format = p.format; i.extent = { p.w, p.h, 1 }; i.mipLevels = i.arrayLayers = 1; i.usage = p.usage;
        return ffxApiGetResourceVK((void*)p.image, ffxApiGetImageResourceDescriptionVK(p.image, i, 0), state);
    }
    bool draw(const up_frame& f) override
    {
        if (!it) return false;
        Pics p(f); const uint32_t read = FFX_API_RESOURCE_STATE_COMPUTE_READ; ffxDispatchDescUpscale d{}; d.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE; d.commandList = p.cb;
        d.color = res(p.light, read); d.depth = res(p.depth, read); d.motionVectors = res(p.motion, read); d.exposure = res(p.exposure, read); d.output = res(p.to, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
        d.renderSize = { f.size.w, f.size.h }; d.upscaleSize = { f.size.out_w, f.size.out_h }; d.jitterOffset = { f.aside[0], f.aside[1] }; d.motionVectorScale = { 1, 1 }; d.frameTimeDelta = f.ms; d.preExposure = 1; d.reset = f.fresh;
        d.cameraNear = f.nearest; d.cameraFar = f.farthest; d.cameraFovAngleVertical = f.fov; d.viewSpaceToMetersFactor = 1; return good(dispatch(&it, &d.header), "draw");
    }
    void drop() override { if (it) destroy(&it, nullptr); it = nullptr; }
    uint64_t memory() override { FfxApiEffectMemoryUsage m{}; ffxQueryDescUpscaleGetGPUMemoryUsage q{}; q.header.type = FFX_API_QUERY_DESC_TYPE_UPSCALE_GPU_MEMORY_USAGE; q.gpuMemoryUsageUpscaler = &m; return it && !query(&it, &q.header) ? m.totalUsageInBytes : 0; }
} fsr;
}
#define FSR &fsr
#else
#define FSR nullptr
#endif

/* ---- Intel XeSS ---- */
#if __has_include("xess/xess_vk.h")
#include "xess/xess.h"
#include "xess/xess_vk.h"
namespace {
#define ALL(X) X(xessGetVersion) X(xessGetProperties) X(xessSetVelocityScale) X(xessForceLegacyScaleFactors) X(xessSetLoggingCallback) X(xessVKGetRequiredDeviceExtensions) X(xessVKCreateContext) X(xessVKBuildPipelines) X(xessVKInit) X(xessVKExecute)
bool good(xess_result_t r, const char* what) { return r >= 0 || up_wrong("XeSS (Vulkan)", what, r); }
void told(const char* m, xess_logging_level_t) { fprintf(stderr, "[upscale] xess: %s\n", m); }
struct Xess final : up_engine {
#define X(f) decltype(&::f) f{};
    ALL(X)
#undef X
    Device* dev = nullptr; xess_context_handle_t it = nullptr; xess_2d_t to{};
    const char* name() const override { return "XeSS"; }
    const wchar_t* file() const override { return L"libxess.dll"; }
    std::string open(ID3D12Device* d, IDXGIAdapter1* card, const std::wstring& folder, const std::wstring&) override
    {
        if (up_no_card(card)) return "It needs a graphics card.";
        dev = device_of(d); const std::string damaged = "Its file is missing or damaged.", old = "This card is too old for it."; const std::wstring at = folder + L"\\" + file(); if (!up_untouched(at)) return damaged;
        const HMODULE m = LoadLibraryExW(at.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH); if (!m) return damaged;
#define X(f) if (!(f = reinterpret_cast<decltype(f)>(GetProcAddress(m, #f)))) return damaged;
        ALL(X)
#undef X
        uint32_t n = 0; const char* const* e = nullptr; if (!good(xessVKGetRequiredDeviceExtensions(g_instance, dev->pd, &n, &e), "extensions") || !all_on(dev, "xess", e, n)) return old;
        const xess_result_t r = xessVKCreateContext(g_instance, dev->pd, dev->d, &it); if (r < 0) it = nullptr;
        if (r == XESS_RESULT_ERROR_UNSUPPORTED_DEVICE) return old;
        if (r == XESS_RESULT_ERROR_UNSUPPORTED_DRIVER) return "It needs a newer graphics driver.";
        if (!good(r, "start")) return "It did not start.";
        xess_version_t v{}; xessGetVersion(&v); fprintf(stderr, "[upscale] xess (Vulkan): version %u.%u.%u\n", v.major, v.minor, v.patch);
        xessSetLoggingCallback(it, g_up_talk ? XESS_LOGGING_LEVEL_DEBUG : XESS_LOGGING_LEVEL_WARNING, told); xessForceLegacyScaleFactors(it, true); return "";
    }
    bool make(ID3D12GraphicsCommandList*, const up_sizes& s, const std::string&) override
    {
        static const xess_quality_settings_t steps[] = { XESS_QUALITY_SETTING_AA, XESS_QUALITY_SETTING_QUALITY, XESS_QUALITY_SETTING_PERFORMANCE, XESS_QUALITY_SETTING_ULTRA_PERFORMANCE };
        xess_vk_init_params_t p{}; to = p.outputResolution = { s.out_w, s.out_h }; p.qualitySetting = steps[s.step()];
        /* The long part first; the start itself sends work to the card by itself, and nobody else may meanwhile. */
        good(xessVKBuildPipelines(it, VK_NULL_HANDLE, true, p.initFlags), "pipelines"); std::lock_guard<std::mutex> g(dev->qlock); return good(xessVKInit(it, &p), "make") && good(xessSetVelocityScale(it, 1, 1), "scale");
    }
    bool draw(const up_frame& f) override
    {
        Pics p(f); auto res = [](const Picture& x) { return xess_vk_image_view_info{ x.view, x.image, x.range, x.format, x.w, x.h }; };
        xess_vk_execute_params_t e{}; e.colorTexture = res(p.light); e.velocityTexture = res(p.motion); e.depthTexture = res(p.depth); e.outputTexture = res(p.to); e.inputWidth = f.size.w; e.inputHeight = f.size.h;
        e.jitterOffsetX = f.aside[0]; e.jitterOffsetY = f.aside[1]; e.exposureScale = f.bright; e.resetHistory = f.fresh; return good(xessVKExecute(it, p.cb, &e), "draw");
    }
    void drop() override {}
    uint64_t memory() override { xess_properties_t p{}; return xessGetProperties(it, &to, &p) >= 0 ? p.tempBufferHeapSize + p.tempTextureHeapSize : 0; }
} xess;
}
#define XESS &xess
#else
#define XESS nullptr
#endif

extern "C" up_engine* const vk12_engines[4] = { nullptr, DLSS, FSR, XESS };
