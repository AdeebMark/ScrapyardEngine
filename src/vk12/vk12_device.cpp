/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The device: memory, pictures, views, pipelines. */
#include "vk12_int.h"
#include <cstdarg>
#include <set>
#include <d3dcompiler.h>

namespace vk12 {
Api vk; VkInstance g_instance; PFN_vkGetInstanceProcAddr g_gipa; Slot g_slots[SLOTS];
static std::mutex s_slot_lock; static std::vector<uint32_t> s_slot_free; static uint32_t s_slot_next;

void complain(const char* fmt, ...)
{
    static std::mutex m; static std::set<std::string> said; std::lock_guard<std::mutex> g(m);
    if (said.size() > 200 || !said.insert(fmt).second) return;
    va_list a; va_start(a, fmt); fprintf(stderr, "[vk12] "); vfprintf(stderr, fmt, a); fputc('\n', stderr); va_end(a);
}
VkResult Device::ok(VkResult r, const char* what)
{
    if (r < 0) { if (r == VK_ERROR_DEVICE_LOST) lost = true; static std::atomic<int> n; if (n++ < 40) fprintf(stderr, "[vk12] %s failed: %d\n", what, (int)r); }
    return r;
}

/* ---- start ---- */
static VKAPI_ATTR VkBool32 VKAPI_CALL on_message(VkDebugUtilsMessageSeverityFlagBitsEXT sev, VkDebugUtilsMessageTypeFlagsEXT, const VkDebugUtilsMessengerCallbackDataEXT* d, void*)
{
    static std::mutex m; static std::map<std::string, int> n; std::lock_guard<std::mutex> g(m);
    if (n[d->pMessageIdName ? d->pMessageIdName : "?"]++ < 3) fprintf(stderr, "[vk12-check] %s: %s\n", sev >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT ? "error" : "warning", d->pMessage);
    return VK_FALSE;
}
bool start_instance(std::string& why)
{
    static std::mutex m; std::lock_guard<std::mutex> g(m); if (g_instance) return true;
    HMODULE dll = LoadLibraryExA("vulkan-1.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    auto gipa = dll ? (PFN_vkGetInstanceProcAddr)(void*)GetProcAddress(dll, "vkGetInstanceProcAddr") : nullptr;
    if (!gipa) { why = "this PC has no Vulkan (vulkan-1.dll comes with the graphics driver)"; return false; }
    g_gipa = gipa; auto ver = (PFN_vkEnumerateInstanceVersion)gipa(nullptr, "vkEnumerateInstanceVersion"); uint32_t v = 0;
    if (!ver || ver(&v) || v < VK_API_VERSION_1_3) { why = "Vulkan here is older than 1.3: a newer graphics driver is needed"; return false; }
    auto ie = (PFN_vkEnumerateInstanceExtensionProperties)gipa(nullptr, "vkEnumerateInstanceExtensionProperties"); uint32_t ne = 0; ie(nullptr, &ne, nullptr);
    std::vector<VkExtensionProperties> e(ne); ie(nullptr, &ne, e.data()); auto has = [&](const char* s) { for (auto& x : e) if (!strcmp(x.extensionName, s)) return true; return false; };
    std::vector<const char*> ext{ VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_WIN32_SURFACE_EXTENSION_NAME };
    if (has(VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME)) ext.push_back(VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME);
    const char* chk = getenv("VK12_CHECK"); const bool check = chk && *chk && *chk != '0'; const char* layer = "VK_LAYER_KHRONOS_validation";      /* VK_ADD_LAYER_PATH says where it is */
    if (check) ext.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    VkApplicationInfo ai{ VK_STRUCTURE_TYPE_APPLICATION_INFO }; ai.apiVersion = VK_API_VERSION_1_3; ai.pApplicationName = ai.pEngineName = "Scrapyard Engine";
    VkInstanceCreateInfo ci{ VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO }; ci.pApplicationInfo = &ai; ci.enabledExtensionCount = (uint32_t)ext.size(); ci.ppEnabledExtensionNames = ext.data();
    VkDebugUtilsMessengerCreateInfoEXT mi{ VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT }; mi.pfnUserCallback = on_message; mi.messageType = 7;
    mi.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
    VkValidationFeatureEnableEXT sync = VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT; VkValidationFeaturesEXT vf{ VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT }; vf.enabledValidationFeatureCount = 1; vf.pEnabledValidationFeatures = &sync;
    if (check) { ci.enabledLayerCount = 1; ci.ppEnabledLayerNames = &layer; ci.pNext = &mi; if (*chk == '2') mi.pNext = &vf; }
    const VkResult r = ((PFN_vkCreateInstance)gipa(nullptr, "vkCreateInstance"))(&ci, nullptr, &g_instance);
    if (r) { g_instance = VK_NULL_HANDLE; char t[80]; snprintf(t, sizeof t, "Vulkan did not start (%d)", (int)r); why = t; return false; }
#define X(n) vk.n = (PFN_vk##n)gipa(g_instance, "vk" #n);
    VK12_FN(X)
#undef X
    if (check) { VkDebugUtilsMessengerEXT ms; auto c = (PFN_vkCreateDebugUtilsMessengerEXT)gipa(g_instance, "vkCreateDebugUtilsMessengerEXT"); if (c) c(g_instance, &mi, nullptr, &ms); fprintf(stderr, "[vk12] checking every call\n"); }
    return true;
}

/* What the renderer cannot do without. */
struct Wanted {
    VkPhysicalDeviceVulkan13Features f13{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES };
    VkPhysicalDeviceVulkan12Features f12{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
    VkPhysicalDeviceVulkan11Features f11{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES };
    VkPhysicalDeviceFeatures2 f{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
    Wanted() { f.pNext = &f13; f13.pNext = &f12; f12.pNext = &f11; }
};
static bool fits(VkPhysicalDevice pd, uint32_t* family, std::string& why)
{
    VkPhysicalDeviceProperties2 p{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 }; vk.GetPhysicalDeviceProperties2(pd, &p); const std::string name = p.properties.deviceName;
    if (p.properties.apiVersion < VK_API_VERSION_1_3) { why = name + ": its driver has no Vulkan 1.3"; return false; }
    Wanted w; vk.GetPhysicalDeviceFeatures2(pd, &w.f); const auto& f = w.f.features;
    const std::pair<VkBool32, const char*> need[] = { { w.f13.dynamicRendering, "dynamicRendering" }, { w.f13.synchronization2, "synchronization2" }, { w.f13.maintenance4, "maintenance4" }, { w.f12.timelineSemaphore, "timelineSemaphore" },
        { w.f12.hostQueryReset, "hostQueryReset" }, { f.independentBlend, "independentBlend" }, { f.depthClamp, "depthClamp" }, { f.shaderStorageImageWriteWithoutFormat, "shaderStorageImageWriteWithoutFormat" } };
    for (auto& n : need) if (!n.first) { why = name + ": no " + n.second; return false; }
    uint32_t n = 0; vk.GetPhysicalDeviceQueueFamilyProperties(pd, &n, nullptr); std::vector<VkQueueFamilyProperties> q(n); vk.GetPhysicalDeviceQueueFamilyProperties(pd, &n, q.data());
    for (uint32_t i = 0; i < n; i++) if ((q[i].queueFlags & 3) == 3) { if (family) *family = i; return true; }
    why = name + ": cannot draw"; return false;
}
bool Device::start(const LUID* want, std::string& why)
{
    if (!start_instance(why)) return false;
    uint32_t n = 0; vk.EnumeratePhysicalDevices(g_instance, &n, nullptr); std::vector<VkPhysicalDevice> all(n); vk.EnumeratePhysicalDevices(g_instance, &n, all.data());
    why = "no card with Vulkan"; int best = -1;
    for (auto c : all) {
        VkPhysicalDeviceIDProperties id{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES }; VkPhysicalDeviceProperties2 p{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &id }; vk.GetPhysicalDeviceProperties2(c, &p);
        if (want && (!id.deviceLUIDValid || memcmp(id.deviceLUID, want, sizeof luid))) continue;
        const int rank = p.properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 3 : p.properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2 : 1; uint32_t fam;
        if (rank <= best || !fits(c, &fam, why)) continue;
        best = rank; pd = c; family = fam; props = p.properties; memcpy(&luid, id.deviceLUID, sizeof luid);
    }
    if (!pd) return false;
    vk.GetPhysicalDeviceMemoryProperties(pd, &mp);
    uint32_t ne = 0; vk.EnumerateDeviceExtensionProperties(pd, nullptr, &ne, nullptr); std::vector<VkExtensionProperties> e(ne); vk.EnumerateDeviceExtensionProperties(pd, nullptr, &ne, e.data());
    std::vector<const char*> ext{ VK_KHR_SWAPCHAIN_EXTENSION_NAME };
    Wanted have, on; vk.GetPhysicalDeviceFeatures2(pd, &have.f); const auto& hf = have.f.features; auto& f = on.f.features;
    f.independentBlend = f.depthClamp = f.shaderStorageImageWriteWithoutFormat = VK_TRUE;
    f.robustBufferAccess = hf.robustBufferAccess; f.shaderStorageImageReadWithoutFormat = hf.shaderStorageImageReadWithoutFormat; f.depthBounds = hf.depthBounds; f.geometryShader = hf.geometryShader;
    f.shaderClipDistance = hf.shaderClipDistance; f.samplerAnisotropy = hf.samplerAnisotropy; f.textureCompressionBC = hf.textureCompressionBC; f.fragmentStoresAndAtomics = hf.fragmentStoresAndAtomics;
    f.shaderImageGatherExtended = hf.shaderImageGatherExtended; f.depthBiasClamp = hf.depthBiasClamp; f.imageCubeArray = hf.imageCubeArray; f.fillModeNonSolid = hf.fillModeNonSolid; f.vertexPipelineStoresAndAtomics = hf.vertexPipelineStoresAndAtomics;
    on.f13.dynamicRendering = on.f13.synchronization2 = on.f13.maintenance4 = VK_TRUE; on.f13.robustImageAccess = have.f13.robustImageAccess; on.f13.shaderDemoteToHelperInvocation = have.f13.shaderDemoteToHelperInvocation;
    on.f12.timelineSemaphore = on.f12.hostQueryReset = VK_TRUE; on.f12.scalarBlockLayout = have.f12.scalarBlockLayout; on.f12.uniformBufferStandardLayout = have.f12.uniformBufferStandardLayout; on.f12.samplerMirrorClampToEdge = have.f12.samplerMirrorClampToEdge;
    f.occlusionQueryPrecise = hf.occlusionQueryPrecise; counts = hf.occlusionQueryPrecise; bounds = hf.depthBounds;
    /* For the makers' upscalers and Reflex (vk12_upscale.cpp, vk12_swap.cpp): what each asks for, where the card has it. Without it that one says so, nothing else changes. */
    f.shaderInt16 = hf.shaderInt16; f.shaderInt64 = hf.shaderInt64; on.f11.storageBuffer16BitAccess = have.f11.storageBuffer16BitAccess; on.f11.uniformAndStorageBuffer16BitAccess = have.f11.uniformAndStorageBuffer16BitAccess;
#define SAME(v, n) on.v.n = have.v.n;
    SAME(f12, shaderInt8) SAME(f12, shaderFloat16) SAME(f12, storageBuffer8BitAccess) SAME(f12, uniformAndStorageBuffer8BitAccess) SAME(f12, bufferDeviceAddress) SAME(f12, shaderSubgroupExtendedTypes) SAME(f12, vulkanMemoryModel) SAME(f12, vulkanMemoryModelDeviceScope)
    SAME(f12, separateDepthStencilLayouts) SAME(f12, descriptorIndexing) SAME(f12, runtimeDescriptorArray) SAME(f12, descriptorBindingPartiallyBound) SAME(f12, descriptorBindingVariableDescriptorCount) SAME(f12, shaderSampledImageArrayNonUniformIndexing) SAME(f12, shaderStorageBufferArrayNonUniformIndexing) SAME(f12, shaderStorageImageArrayNonUniformIndexing)
    SAME(f13, shaderIntegerDotProduct) SAME(f13, subgroupSizeControl) SAME(f13, computeFullSubgroups) SAME(f13, shaderZeroInitializeWorkgroupMemory)
#undef SAME
    auto there = [&](const char* s) { for (auto& x : e) if (!strcmp(x.extensionName, s)) return true; return false; };
    VkPhysicalDeviceMutableDescriptorTypeFeaturesEXT mu{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MUTABLE_DESCRIPTOR_TYPE_FEATURES_EXT }; VkPhysicalDevicePresentIdFeaturesKHR pi{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR }; void* more = nullptr;
    auto add = [&](const char* name, auto& s, VkBool32& bit) { if (!there(name)) return false; VkPhysicalDeviceFeatures2 q{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &s }; vk.GetPhysicalDeviceFeatures2(pd, &q); if (!bit) return false; ext.push_back(name); s.pNext = more; more = &s; return true; };
    add(VK_EXT_MUTABLE_DESCRIPTOR_TYPE_EXTENSION_NAME, mu, mu.mutableDescriptorType);
    VkPhysicalDeviceComputeShaderDerivativesFeaturesKHR cd{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COMPUTE_SHADER_DERIVATIVES_FEATURES_KHR }; add(VK_KHR_COMPUTE_SHADER_DERIVATIVES_EXTENSION_NAME, cd, cd.computeDerivativeGroupLinear);
    if (there(VK_NV_LOW_LATENCY_2_EXTENSION_NAME) && add(VK_KHR_PRESENT_ID_EXTENSION_NAME, pi, pi.presentId)) { ext.push_back(VK_NV_LOW_LATENCY_2_EXTENSION_NAME); latency = true; }
    if (on.f12.bufferDeviceAddress) for (const char* s : { VK_NVX_BINARY_IMPORT_EXTENSION_NAME, VK_NVX_IMAGE_VIEW_HANDLE_EXTENSION_NAME, VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME, VK_KHR_BUFFER_DEVICE_ADDRESS_EXTENSION_NAME }) if (there(s)) ext.push_back(s);
    on.f11.pNext = more;
    /* "Nothing" in a place of a shader, as Direct3D has it: reads give 0, writes go nowhere. */
    VkPhysicalDeviceRobustness2FeaturesEXT r2{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_EXT };
    for (auto& x : e) if (!strcmp(x.extensionName, VK_EXT_ROBUSTNESS_2_EXTENSION_NAME)) { VkPhysicalDeviceFeatures2 q{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &r2 }; vk.GetPhysicalDeviceFeatures2(pd, &q); nulls = r2.nullDescriptor; if (nulls) ext.push_back(VK_EXT_ROBUSTNESS_2_EXTENSION_NAME); break; }
    r2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_EXT, &on.f }; r2.nullDescriptor = VK_TRUE;
    const float one = 1; VkDeviceQueueCreateInfo qi{ VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO }; qi.queueFamilyIndex = family; qi.queueCount = 1; qi.pQueuePriorities = &one;
    VkDeviceCreateInfo ci{ VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, nulls ? (const void*)&r2 : (const void*)&on.f }; ci.queueCreateInfoCount = 1; ci.pQueueCreateInfos = &qi; ci.enabledExtensionCount = (uint32_t)ext.size(); ci.ppEnabledExtensionNames = ext.data();
    if (const VkResult r = vk.CreateDevice(pd, &ci, nullptr, &d)) { char t[300]; snprintf(t, sizeof t, "%s: no Vulkan device (%d)", props.deviceName, (int)r); why = t; return false; }
#define X(n) vk.n = (PFN_vk##n)vk.GetDeviceProcAddr(d, "vk" #n);
    VK12_DFN(X)
#undef X
    extensions.insert(ext.begin(), ext.end()); latency = latency && vk.SetLatencySleepModeNV && vk.LatencySleepNV && vk.SetLatencyMarkerNV;
    vk.GetDeviceQueue(d, family, 0, &q);
    /* The driver's own form of the pipelines, kept beside the shaders. */
    std::vector<char> old; if (const char* dir = getenv("RSX_SHADER_CACHE_DIR")) if (FILE* fp = fopen((std::string(dir) + "\\pipelines.bin").c_str(), "rb")) { fseek(fp, 0, SEEK_END); old.resize(ftell(fp)); rewind(fp); old.resize(fread(old.data(), 1, old.size(), fp)); fclose(fp); }
    VkPipelineCacheCreateInfo pc{ VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO }; pc.initialDataSize = old.size(); pc.pInitialData = old.data();
    if (vk.CreatePipelineCache(d, &pc, nullptr, &cache)) { pc.initialDataSize = 0; vk.CreatePipelineCache(d, &pc, nullptr, &cache); }
    /* Zeros for the places nothing is put into. */
    for (int in = 0; in < 2; in++) for (int k = 0; k < 3; k++) {
        D3D12_RESOURCE_DESC r{}; r.Dimension = k == 1 ? D3D12_RESOURCE_DIMENSION_TEXTURE3D : D3D12_RESOURCE_DIMENSION_TEXTURE2D; r.Width = r.Height = 1; r.DepthOrArraySize = k == 2 ? 6 : 1; r.MipLevels = 1;
        r.Format = in ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R8G8B8A8_UNORM; r.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS; if (!(none[in][k] = resource(r, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON, nullptr, 0))) { why = "no memory on the card"; return false; } }
    D3D12_RESOURCE_DESC b{}; b.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; b.Width = 65536; none_buf = resource(b, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_COMMON, nullptr, 0); if (none_buf) memset(none_buf->map, 0, 65536);
    printf("[vk12] Vulkan on %s, driver %u.%u.%u, depth bounds %s\n", props.deviceName, VK_API_VERSION_MAJOR(props.driverVersion), VK_API_VERSION_MINOR(props.driverVersion), VK_API_VERSION_PATCH(props.driverVersion), bounds ? "yes" : "no");
    return none_buf != nullptr;
}
bool Device::is(REFIID i) { return Named::is(i) || i == __uuidof(ID3D12Device) || i == __uuidof(ID3D12Device1); }
void Device::save_cache()
{
    const uint32_t n = made; if (n == saved || !cache) return; saved = n;
    const char* dir = getenv("RSX_SHADER_CACHE_DIR"); if (!dir) return;
    size_t len = 0; if (vk.GetPipelineCacheData(d, cache, &len, nullptr) || !len) return; std::vector<char> b(len); if (vk.GetPipelineCacheData(d, cache, &len, b.data())) return;
    const std::string to = std::string(dir) + "\\pipelines.bin", tmp = to + ".new";
    if (FILE* f = fopen(tmp.c_str(), "wb")) { const bool all = fwrite(b.data(), 1, len, f) == len; if (!fclose(f) && all) MoveFileExA(tmp.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING); else DeleteFileA(tmp.c_str()); }
}
static Device* s_last;      /* the one in use */
Device::~Device() { if (s_last == this) s_last = nullptr; if (d) { vk.DeviceWaitIdle(d); save_cache(); } }      /* the process ends with it: the driver takes the rest back */

/* ---- formats ---- */
Fmt format_of(DXGI_FORMAT f, bool depth)
{
    const VkImageAspectFlags C = VK_IMAGE_ASPECT_COLOR_BIT, D = VK_IMAGE_ASPECT_DEPTH_BIT, S = VK_IMAGE_ASPECT_STENCIL_BIT;
    switch (f) {
    case DXGI_FORMAT_R8G8B8A8_UNORM: case DXGI_FORMAT_R8G8B8A8_TYPELESS: return { VK_FORMAT_R8G8B8A8_UNORM, 4, 1, C };
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: return { VK_FORMAT_R8G8B8A8_SRGB, 4, 1, C }; case DXGI_FORMAT_B8G8R8A8_UNORM: return { VK_FORMAT_B8G8R8A8_UNORM, 4, 1, C };
    case DXGI_FORMAT_R16G16B16A16_FLOAT: return { VK_FORMAT_R16G16B16A16_SFLOAT, 8, 1, C }; case DXGI_FORMAT_R32G32B32A32_FLOAT: return { VK_FORMAT_R32G32B32A32_SFLOAT, 16, 1, C };
    case DXGI_FORMAT_R32G32B32_FLOAT: return { VK_FORMAT_R32G32B32_SFLOAT, 12, 1, C }; case DXGI_FORMAT_R32G32_FLOAT: return { VK_FORMAT_R32G32_SFLOAT, 8, 1, C };
    case DXGI_FORMAT_R32_FLOAT: return { VK_FORMAT_R32_SFLOAT, 4, 1, C }; case DXGI_FORMAT_R32_UINT: return { VK_FORMAT_R32_UINT, 4, 1, C };
    case DXGI_FORMAT_R16G16_FLOAT: return { VK_FORMAT_R16G16_SFLOAT, 4, 1, C }; case DXGI_FORMAT_R16_FLOAT: return { VK_FORMAT_R16_SFLOAT, 2, 1, C };
    case DXGI_FORMAT_R16_UNORM: return { VK_FORMAT_R16_UNORM, 2, 1, C }; case DXGI_FORMAT_R16G16_UNORM: return { VK_FORMAT_R16G16_UNORM, 4, 1, C };
    case DXGI_FORMAT_R8_UNORM: return { VK_FORMAT_R8_UNORM, 1, 1, C }; case DXGI_FORMAT_R8_UINT: return { VK_FORMAT_R8_UINT, 1, 1, C };
    case DXGI_FORMAT_R8G8_UNORM: return { VK_FORMAT_R8G8_UNORM, 2, 1, C }; case DXGI_FORMAT_R8G8_UINT: return { VK_FORMAT_R8G8_UINT, 2, 1, C };
    case DXGI_FORMAT_R10G10B10A2_UNORM: return { VK_FORMAT_A2B10G10R10_UNORM_PACK32, 4, 1, C }; case DXGI_FORMAT_R11G11B10_FLOAT: return { VK_FORMAT_B10G11R11_UFLOAT_PACK32, 4, 1, C };
    case DXGI_FORMAT_BC1_UNORM: return { VK_FORMAT_BC1_RGBA_UNORM_BLOCK, 8, 4, C }; case DXGI_FORMAT_BC2_UNORM: return { VK_FORMAT_BC2_UNORM_BLOCK, 16, 4, C };
    case DXGI_FORMAT_BC3_UNORM: return { VK_FORMAT_BC3_UNORM_BLOCK, 16, 4, C }; case DXGI_FORMAT_BC4_UNORM: return { VK_FORMAT_BC4_UNORM_BLOCK, 8, 4, C };
    case DXGI_FORMAT_BC5_UNORM: return { VK_FORMAT_BC5_UNORM_BLOCK, 16, 4, C }; case DXGI_FORMAT_BC7_UNORM: return { VK_FORMAT_BC7_UNORM_BLOCK, 16, 4, C };
    case DXGI_FORMAT_D32_FLOAT: return { VK_FORMAT_D32_SFLOAT, 4, 1, D };
    case DXGI_FORMAT_R32_TYPELESS: return depth ? Fmt{ VK_FORMAT_D32_SFLOAT, 4, 1, D } : Fmt{ VK_FORMAT_R32_SFLOAT, 4, 1, C };
    case DXGI_FORMAT_D32_FLOAT_S8X24_UINT: case DXGI_FORMAT_R32G8X24_TYPELESS: return { VK_FORMAT_D32_SFLOAT_S8_UINT, 4, 1, D | S };
    case DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS: return { VK_FORMAT_D32_SFLOAT_S8_UINT, 4, 1, D }; case DXGI_FORMAT_X32_TYPELESS_G8X24_UINT: return { VK_FORMAT_D32_SFLOAT_S8_UINT, 1, 1, S };
    case DXGI_FORMAT_UNKNOWN: return { VK_FORMAT_UNDEFINED, 1, 1, C };
    default: complain("format %d is not known", (int)f); return { VK_FORMAT_UNDEFINED, 4, 1, C };
    }
}

/* ---- memory ---- */
bool Device::memory(const VkMemoryRequirements& r, D3D12_HEAP_TYPE t, VkImage img, VkBuffer buf, VkDeviceMemory* m, uint32_t* type)
{
    const VkMemoryPropertyFlags HV = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT, HC = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, CA = VK_MEMORY_PROPERTY_HOST_CACHED_BIT, DL = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    const VkMemoryPropertyFlags must = t == D3D12_HEAP_TYPE_DEFAULT ? 0 : HV | HC, like = t == D3D12_HEAP_TYPE_DEFAULT ? DL : t == D3D12_HEAP_TYPE_READBACK ? CA : 0, not_ = t == D3D12_HEAP_TYPE_DEFAULT ? HV : t == D3D12_HEAP_TYPE_UPLOAD ? DL | CA : DL;
    std::vector<std::pair<int, uint32_t>> by;
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++) { const auto f = mp.memoryTypes[i].propertyFlags; if (!(r.memoryTypeBits >> i & 1) || (f & must) != must || (f & (VK_MEMORY_PROPERTY_PROTECTED_BIT | VK_MEMORY_PROPERTY_DEVICE_COHERENT_BIT_AMD | VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT))) continue;
        by.push_back({ ((f & like) == like ? 0 : 4) + ((f & not_ & DL) ? 2 : 0) + ((f & not_ & ~DL) ? 1 : 0), i }); }
    std::stable_sort(by.begin(), by.end(), [](auto& a, auto& b) { return a.first < b.first; });
    VkMemoryDedicatedAllocateInfo de{ VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO }; de.image = img; de.buffer = buf;
    for (auto& c : by) { VkMemoryAllocateInfo ai{ VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, img || buf ? &de : nullptr, r.size, c.second }; if (!vk.AllocateMemory(d, &ai, nullptr, m)) { if (type) *type = c.second; return true; } }
    fprintf(stderr, "[vk12] no memory: %llu bytes\n", (unsigned long long)r.size); return false;
}
void Device::image_info(const D3D12_RESOURCE_DESC& r, VkImageCreateInfo& ci, Fmt& f)
{
    const bool ds = r.Flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL; f = format_of(r.Format, ds); ci = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO }; const bool vol = r.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D;
    ci.imageType = vol ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D; ci.format = f.vk; ci.extent = { (uint32_t)r.Width, r.Height, vol ? r.DepthOrArraySize : 1u }; ci.mipLevels = r.MipLevels; ci.arrayLayers = vol ? 1u : r.DepthOrArraySize;
    if (!ci.mipLevels) for (uint32_t m = (uint32_t)(r.Width > r.Height ? r.Width : r.Height); m; m >>= 1) ci.mipLevels++;
    ci.samples = (VkSampleCountFlagBits)(r.SampleDesc.Count ? r.SampleDesc.Count : 1); ci.tiling = VK_IMAGE_TILING_OPTIMAL; ci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    ci.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (ds) ci.usage |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT; if (r.Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET) ci.usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT; if (r.Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS) ci.usage |= VK_IMAGE_USAGE_STORAGE_BIT;
    if (ci.arrayLayers >= 6 && r.Width == r.Height) ci.flags |= VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT; if (r.Format == DXGI_FORMAT_R8G8B8A8_TYPELESS || r.Format == DXGI_FORMAT_R32_TYPELESS && !ds) ci.flags |= VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT;
}
Resource* Device::resource(const D3D12_RESOURCE_DESC& r, D3D12_HEAP_TYPE t, D3D12_RESOURCE_STATES, Heap* heap, uint64_t at)
{
    Resource* o = new Resource(this); o->d = r; o->heap_type = t; VkMemoryRequirements rq; VkMemoryDedicatedRequirements dr{};
    if (r.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER) {
        VkBufferCreateInfo ci{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO }; ci.size = r.Width + 65536;      /* a block of constants is bound with its largest size, wherever it begins */
        ci.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
        if (ok(vk.CreateBuffer(d, &ci, nullptr, &o->buf), "vkCreateBuffer")) { o->Release(); return nullptr; }
        vk.GetBufferMemoryRequirements(d, o->buf, &rq);
        if (!memory(rq, t, VK_NULL_HANDLE, o->buf, &o->mem, nullptr) || ok(vk.BindBufferMemory(d, o->buf, o->mem, 0), "vkBindBufferMemory")) { o->Release(); return nullptr; }
        if (t != D3D12_HEAP_TYPE_DEFAULT && ok(vk.MapMemory(d, o->mem, 0, VK_WHOLE_SIZE, 0, (void**)&o->map), "vkMapMemory")) { o->Release(); return nullptr; }
    } else {
        VkImageCreateInfo ci; image_info(r, ci, o->f); if (o->f.vk == VK_FORMAT_UNDEFINED || ok(vk.CreateImage(d, &ci, nullptr, &o->img), "vkCreateImage")) { o->Release(); return nullptr; }
        o->d.MipLevels = (UINT16)ci.mipLevels; o->subs = ci.mipLevels * ci.arrayLayers; o->layout.assign(o->subs, VK_IMAGE_LAYOUT_UNDEFINED); vk.GetImageMemoryRequirements(d, o->img, &rq);
        if (heap) { if (!(rq.memoryTypeBits >> heap->type & 1) || at % rq.alignment || at + rq.size > heap->d.SizeInBytes || ok(vk.BindImageMemory(d, o->img, heap->mem, at), "vkBindImageMemory")) { o->Release(); return nullptr; } o->heap = heap; heap->AddRef(); }
        else if (!memory(rq, t, o->img, VK_NULL_HANDLE, &o->mem, nullptr) || ok(vk.BindImageMemory(d, o->img, o->mem, 0), "vkBindImageMemory")) { o->Release(); return nullptr; }
    }
    std::lock_guard<std::mutex> g(s_slot_lock);
    if (!s_slot_free.empty()) { o->slot = s_slot_free.back(); s_slot_free.pop_back(); } else if (s_slot_next < SLOTS) o->slot = s_slot_next++; else { complain("too many things"); o->Release(); return nullptr; }
    o->gen = ++g_slots[o->slot].gen; g_slots[o->slot].r = o; return o;
}
Resource::~Resource()
{
    if (gen) { std::lock_guard<std::mutex> g(s_slot_lock); g_slots[slot].r = nullptr; g_slots[slot].gen++; s_slot_free.push_back(slot); }
    for (auto& v : views) vk.DestroyImageView(dev->d, v.second, nullptr);
    if (img) vk.DestroyImage(dev->d, img, nullptr); if (buf) vk.DestroyBuffer(dev->d, buf, nullptr); if (mem) vk.FreeMemory(dev->d, mem, nullptr); if (heap) heap->Release();
}
Heap::~Heap() { if (mem) vk.FreeMemory(dev->d, mem, nullptr); }
QueryHeap::~QueryHeap() { if (pool) vk.DestroyQueryPool(dev->d, pool, nullptr); }
HRESULT STDMETHODCALLTYPE Device::CreateHeap(const D3D12_HEAP_DESC* h, REFIID, void** out)
{
    *out = nullptr; VkImageCreateInfo ci; Fmt f; D3D12_RESOURCE_DESC r{}; r.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; r.Width = r.Height = 256; r.DepthOrArraySize = r.MipLevels = 1; r.Format = DXGI_FORMAT_R8G8B8A8_UNORM; image_info(r, ci, f);
    VkDeviceImageMemoryRequirements q{ VK_STRUCTURE_TYPE_DEVICE_IMAGE_MEMORY_REQUIREMENTS }; q.pCreateInfo = &ci; VkMemoryRequirements2 m{ VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2 }; vk.GetDeviceImageMemoryRequirements(d, &q, &m);
    Heap* o = new Heap(this); o->d = *h; m.memoryRequirements.size = h->SizeInBytes; if (!memory(m.memoryRequirements, h->Properties.Type, VK_NULL_HANDLE, VK_NULL_HANDLE, &o->mem, &o->type)) { o->Release(); return E_OUTOFMEMORY; } *out = o; return S_OK;
}
D3D12_RESOURCE_ALLOCATION_INFO STDMETHODCALLTYPE Device::GetResourceAllocationInfo(UINT, UINT, const D3D12_RESOURCE_DESC* r)
{
    VkImageCreateInfo ci; Fmt f; image_info(*r, ci, f); if (r->Dimension == D3D12_RESOURCE_DIMENSION_BUFFER || f.vk == VK_FORMAT_UNDEFINED) return { 0, 0 };
    VkDeviceImageMemoryRequirements q{ VK_STRUCTURE_TYPE_DEVICE_IMAGE_MEMORY_REQUIREMENTS }; q.pCreateInfo = &ci; VkMemoryRequirements2 m{ VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2 }; vk.GetDeviceImageMemoryRequirements(d, &q, &m);
    return { m.memoryRequirements.size, m.memoryRequirements.alignment };
}

/* ---- views ---- */
VkImageView Resource::view(VkFormat fmt, VkImageViewType t, VkImageAspectFlags a, uint32_t mip, uint32_t mips, uint32_t layer, uint32_t layers, uint32_t sw)
{
    if (!img) return VK_NULL_HANDLE;
    const uint64_t key = (uint64_t)fmt | (uint64_t)t << 16 | (uint64_t)a << 20 | (uint64_t)mip << 24 | (uint64_t)mips << 28 | (uint64_t)layer << 33 | (uint64_t)layers << 41 | (uint64_t)sw << 49;
    std::lock_guard<std::mutex> g(vlock); VkImageView& v = views[key]; if (v) return v;
    static const VkComponentSwizzle c[8] = { VK_COMPONENT_SWIZZLE_R, VK_COMPONENT_SWIZZLE_G, VK_COMPONENT_SWIZZLE_B, VK_COMPONENT_SWIZZLE_A, VK_COMPONENT_SWIZZLE_ZERO, VK_COMPONENT_SWIZZLE_ONE, VK_COMPONENT_SWIZZLE_ZERO, VK_COMPONENT_SWIZZLE_ZERO };
    VkImageViewCreateInfo ci{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO }; ci.image = img; ci.viewType = t; ci.format = fmt; ci.subresourceRange = { a, mip, mips, layer, layers }; ci.components = { c[sw & 7], c[sw >> 3 & 7], c[sw >> 6 & 7], c[sw >> 9 & 7] };
    if (dev->ok(vk.CreateImageView(dev->d, &ci, nullptr, &v), "vkCreateImageView")) v = VK_NULL_HANDLE; return v;
}
static void fill(Desc& o, Device* dv, Resource* r) { o = {}; o.serial = dv->serial++; if (r) { o.slot = r->slot; o.gen = r->gen; o.w = (uint32_t)r->d.Width; o.h = r->d.Height; } }
void STDMETHODCALLTYPE Device::CreateShaderResourceView(ID3D12Resource* p, const D3D12_SHADER_RESOURCE_VIEW_DESC* v, D3D12_CPU_DESCRIPTOR_HANDLE at)
{
    Resource* r = (Resource*)p; Desc& o = *(Desc*)at.ptr; fill(o, this, r); if (!r) { o.kind = Desc::EMPTY; return; }
    if (r->buf) { o.kind = Desc::BUFFER; if (v) { const uint32_t s = v->Format == DXGI_FORMAT_UNKNOWN ? v->Buffer.StructureByteStride : 4; o.off = v->Buffer.FirstElement * s; o.size = (uint64_t)v->Buffer.NumElements * s; } else o.size = r->d.Width; return; }
    const bool vol = r->d.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D; const uint32_t layers = vol ? 1 : r->d.DepthOrArraySize; o.kind = Desc::IMAGE; o.mips = r->d.MipLevels; o.layers = layers; o.dim = vol ? VK_IMAGE_VIEW_TYPE_3D : layers > 1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D;
    Fmt f = r->f; uint32_t sw = 0 | 1 << 3 | 2 << 6 | 3 << 9;
    if (v) {
        if (v->Format != DXGI_FORMAT_UNKNOWN) f = format_of(v->Format, r->f.aspect & VK_IMAGE_ASPECT_DEPTH_BIT);
        sw = v->Shader4ComponentMapping & 0xFFF; auto range = [&](uint32_t first, uint32_t n) { o.mip = first; o.mips = n == ~0u || first + n > r->d.MipLevels ? r->d.MipLevels - first : n; };
        switch (v->ViewDimension) {
        case D3D12_SRV_DIMENSION_TEXTURE2D: o.dim = VK_IMAGE_VIEW_TYPE_2D; o.layers = 1; range(v->Texture2D.MostDetailedMip, v->Texture2D.MipLevels); break;
        case D3D12_SRV_DIMENSION_TEXTURE3D: o.dim = VK_IMAGE_VIEW_TYPE_3D; range(v->Texture3D.MostDetailedMip, v->Texture3D.MipLevels); break;
        case D3D12_SRV_DIMENSION_TEXTURECUBE: o.dim = VK_IMAGE_VIEW_TYPE_CUBE; o.layers = 6; range(v->TextureCube.MostDetailedMip, v->TextureCube.MipLevels); break;
        default: complain("view of kind %d", (int)v->ViewDimension);
        }
    }
    if (f.aspect == VK_IMAGE_ASPECT_STENCIL_BIT) sw = (sw & ~(7u << 3)) | 0u << 3;      /* Direct3D reads the stencil in green, Vulkan in red */
    if (f.aspect & VK_IMAGE_ASPECT_DEPTH_BIT) f.aspect = VK_IMAGE_ASPECT_DEPTH_BIT;
    if ((r->f.aspect & VK_IMAGE_ASPECT_DEPTH_BIT) && f.aspect == VK_IMAGE_ASPECT_COLOR_BIT) f.aspect = VK_IMAGE_ASPECT_DEPTH_BIT;
    if (r->f.aspect & VK_IMAGE_ASPECT_DEPTH_BIT) f.vk = r->f.vk;
    o.fmt = f.vk; o.view = r->view(f.vk, o.dim, f.aspect, o.mip, o.mips, o.layer, o.layers, sw); if (!o.view) o.kind = Desc::EMPTY;
}
void STDMETHODCALLTYPE Device::CreateUnorderedAccessView(ID3D12Resource* p, ID3D12Resource*, const D3D12_UNORDERED_ACCESS_VIEW_DESC* v, D3D12_CPU_DESCRIPTOR_HANDLE at)
{
    Resource* r = (Resource*)p; Desc& o = *(Desc*)at.ptr; fill(o, this, r); if (!r) { o.kind = Desc::EMPTY; return; }
    if (r->buf) { o.kind = Desc::BUFFER; const uint32_t s = v && v->Buffer.StructureByteStride ? v->Buffer.StructureByteStride : 4; o.off = v ? v->Buffer.FirstElement * s : 0; o.size = v ? (uint64_t)v->Buffer.NumElements * s : r->d.Width; return; }
    const Fmt f = v && v->Format != DXGI_FORMAT_UNKNOWN ? format_of(v->Format) : r->f; const bool vol = r->d.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D;
    o.kind = Desc::STORAGE; o.mip = v && !vol ? v->Texture2D.MipSlice : 0; o.mips = 1; o.layers = 1; o.fmt = f.vk; o.dim = vol ? VK_IMAGE_VIEW_TYPE_3D : VK_IMAGE_VIEW_TYPE_2D; o.view = r->view(f.vk, o.dim, f.aspect, o.mip, 1, 0, 1, 0 | 1 << 3 | 2 << 6 | 3 << 9); if (!o.view) o.kind = Desc::EMPTY;
}
void STDMETHODCALLTYPE Device::CreateRenderTargetView(ID3D12Resource* p, const D3D12_RENDER_TARGET_VIEW_DESC* v, D3D12_CPU_DESCRIPTOR_HANDLE at)
{
    Resource* r = (Resource*)p; Desc& o = *(Desc*)at.ptr; fill(o, this, r); if (!r) return; const Fmt f = v && v->Format != DXGI_FORMAT_UNKNOWN ? format_of(v->Format) : r->f; if (v) o.mip = v->Texture2D.MipSlice;
    o.kind = Desc::TARGET; o.mips = o.layers = 1; o.fmt = f.vk; o.w = o.w >> o.mip ? o.w >> o.mip : 1; o.h = o.h >> o.mip ? o.h >> o.mip : 1; o.view = r->view(f.vk, VK_IMAGE_VIEW_TYPE_2D, f.aspect, o.mip, 1, 0, 1, 0 | 1 << 3 | 2 << 6 | 3 << 9);
}
void STDMETHODCALLTYPE Device::CreateDepthStencilView(ID3D12Resource* p, const D3D12_DEPTH_STENCIL_VIEW_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE at)
{
    Resource* r = (Resource*)p; Desc& o = *(Desc*)at.ptr; fill(o, this, r); if (!r) return;
    o.kind = Desc::DEPTH; o.mips = o.layers = 1; o.fmt = r->f.vk; o.view = r->view(r->f.vk, VK_IMAGE_VIEW_TYPE_2D, r->f.aspect, 0, 1, 0, 1, 0 | 1 << 3 | 2 << 6 | 3 << 9);
}
static VkCompareOp cmp_of(D3D12_COMPARISON_FUNC f) { return f ? (VkCompareOp)(f - 1) : VK_COMPARE_OP_ALWAYS; }
VkSampler Device::sampler(const D3D12_SAMPLER_DESC& s)
{
    std::lock_guard<std::mutex> g(lock); VkSampler& v = samplers[std::string((const char*)&s, sizeof s)]; if (v) return v;
    static const VkSamplerAddressMode a[6] = { VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, VK_SAMPLER_ADDRESS_MODE_REPEAT, VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER, VK_SAMPLER_ADDRESS_MODE_MIRROR_CLAMP_TO_EDGE };
    VkSamplerCreateInfo ci{ VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO }; const UINT f = s.Filter; const bool an = (f & 0x55) == 0x55;
    ci.minFilter = (f & 0x10) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST; ci.magFilter = (f & 0x04) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST; ci.mipmapMode = (f & 0x01) ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    ci.addressModeU = a[s.AddressU < 6 ? s.AddressU : 0]; ci.addressModeV = a[s.AddressV < 6 ? s.AddressV : 0]; ci.addressModeW = a[s.AddressW < 6 ? s.AddressW : 0];
    const float lim = props.limits.maxSamplerLodBias; ci.mipLodBias = s.MipLODBias > lim ? lim : s.MipLODBias < -lim ? -lim : s.MipLODBias; ci.minLod = s.MinLOD; ci.maxLod = s.MaxLOD > 1000.f ? VK_LOD_CLAMP_NONE : s.MaxLOD;
    ci.anisotropyEnable = an && props.limits.maxSamplerAnisotropy > 1.f; ci.maxAnisotropy = ci.anisotropyEnable ? (s.MaxAnisotropy < 1 ? 1.f : (float)s.MaxAnisotropy > props.limits.maxSamplerAnisotropy ? props.limits.maxSamplerAnisotropy : (float)s.MaxAnisotropy) : 1.f;
    ci.compareEnable = (f & 0x80) != 0; ci.compareOp = cmp_of(s.ComparisonFunc); ci.borderColor = s.BorderColor[3] < .5f ? VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK : s.BorderColor[0] < .5f ? VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK : VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
    if (ok(vk.CreateSampler(d, &ci, nullptr, &v), "vkCreateSampler")) v = VK_NULL_HANDLE; return v;
}
void STDMETHODCALLTYPE Device::CreateSampler(const D3D12_SAMPLER_DESC* s, D3D12_CPU_DESCRIPTOR_HANDLE at) { Desc& o = *(Desc*)at.ptr; o = {}; o.kind = Desc::SAMPLER; o.smp = sampler(*s); o.serial = serial++; }
void STDMETHODCALLTYPE Device::CopyDescriptors(UINT nd, const D3D12_CPU_DESCRIPTOR_HANDLE* to, const UINT* tn, UINT ns, const D3D12_CPU_DESCRIPTOR_HANDLE* from, const UINT* fn, D3D12_DESCRIPTOR_HEAP_TYPE)
{
    UINT si = 0, so = 0; for (UINT i = 0; i < nd; i++) for (UINT k = 0; k < (tn ? tn[i] : 1u); k++) { if (si >= ns) return; ((Desc*)to[i].ptr)[k] = ((const Desc*)from[si].ptr)[so]; if (++so >= (fn ? fn[si] : 1u)) { so = 0; si++; } }
}

/* ---- root signatures: a flat copy of our own ---- */
struct RootHead { uint32_t magic, params, ranges, samplers; }; static const uint32_t ROOT = 0x31324B56;
struct RootParam { uint32_t type, vis, reg, count, first, n; };
HRESULT STDMETHODCALLTYPE Device::CreateRootSignature(UINT, const void* p, SIZE_T n, REFIID, void** out)
{
    const RootHead* h = (const RootHead*)p; *out = nullptr; if (n < sizeof *h || h->magic != ROOT) return E_INVALIDARG;
    const RootParam* q = (const RootParam*)(h + 1); const D3D12_DESCRIPTOR_RANGE* r = (const D3D12_DESCRIPTOR_RANGE*)(q + h->params); const D3D12_STATIC_SAMPLER_DESC* s = (const D3D12_STATIC_SAMPLER_DESC*)(r + h->ranges);
    Root* o = new Root(this);
    for (uint32_t i = 0; i < h->params; i++) { Root::Param a; a.type = (D3D12_ROOT_PARAMETER_TYPE)q[i].type; a.vis = (D3D12_SHADER_VISIBILITY)q[i].vis; a.reg = q[i].reg; a.count = q[i].count; uint32_t next = 0;
        for (uint32_t k = 0; k < q[i].n; k++) { D3D12_DESCRIPTOR_RANGE x = r[q[i].first + k]; if (x.OffsetInDescriptorsFromTableStart == D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND) x.OffsetInDescriptorsFromTableStart = next; next = x.OffsetInDescriptorsFromTableStart + x.NumDescriptors; a.ranges.push_back(x); }
        o->params.push_back(a); }
    for (uint32_t i = 0; i < h->samplers; i++) { D3D12_SAMPLER_DESC d2{}; d2.Filter = s[i].Filter; d2.AddressU = s[i].AddressU; d2.AddressV = s[i].AddressV; d2.AddressW = s[i].AddressW; d2.MipLODBias = s[i].MipLODBias; d2.MaxAnisotropy = s[i].MaxAnisotropy; d2.ComparisonFunc = s[i].ComparisonFunc; d2.MinLOD = s[i].MinLOD; d2.MaxLOD = s[i].MaxLOD;
        if (s[i].BorderColor != D3D12_STATIC_BORDER_COLOR_TRANSPARENT_BLACK) d2.BorderColor[3] = 1; if (s[i].BorderColor == D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE) d2.BorderColor[0] = d2.BorderColor[1] = d2.BorderColor[2] = 1;
        Root::Fixed f{}; f.reg = s[i].ShaderRegister; f.vis = s[i].ShaderVisibility; CreateSampler(&d2, { (SIZE_T)&f.d }); o->fixed.push_back(f); }
    *out = o; return S_OK;
}

/* ---- pipelines ---- */
Pipeline::~Pipeline() { if (p) vk.DestroyPipeline(dev->d, p, nullptr); if (root) root->Release(); }
Layout* Device::layout(const std::vector<std::pair<VkShaderStageFlags, Bind>>& b)
{
    std::string key; for (auto& x : b) { const uint32_t v[3] = { x.first, x.second.binding, (uint32_t)x.second.type }; key.append((const char*)v, sizeof v); }
    std::lock_guard<std::mutex> g(lock); Layout*& l = layouts[key]; if (l) return l;
    std::vector<VkDescriptorSetLayoutBinding> v; for (auto& x : b) v.push_back({ x.second.binding, x.second.type, 1, x.first, nullptr });
    VkDescriptorSetLayoutCreateInfo si{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO }; si.bindingCount = (uint32_t)v.size(); si.pBindings = v.data(); Layout n{};
    if (ok(vk.CreateDescriptorSetLayout(d, &si, nullptr, &n.set), "vkCreateDescriptorSetLayout")) return nullptr;
    VkPipelineLayoutCreateInfo pi{ VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO }; pi.setLayoutCount = 1; pi.pSetLayouts = &n.set; if (ok(vk.CreatePipelineLayout(d, &pi, nullptr, &n.pipe), "vkCreatePipelineLayout")) return nullptr;
    return l = new Layout(n);
}
/* Which root parameter each place of the shaders is filled from. */
void Device::sources(Pipeline* p, const std::vector<std::pair<VkShaderStageFlags, Bind>>& all)
{
    for (auto& x : all) {
        Source s{}; s.b = x.second; const uint32_t in = s.b.binding % STAGE_PLACES; const uint32_t kind = in >= AT_S ? 3 : in >= AT_T ? 2 : in >= AT_U ? 1 : 0, reg = in - (kind == 3 ? AT_S : kind == 2 ? AT_T : kind == 1 ? AT_U : AT_B);      /* b u t s */
        const D3D12_SHADER_VISIBILITY vis = x.first == VK_SHADER_STAGE_VERTEX_BIT ? D3D12_SHADER_VISIBILITY_VERTEX : x.first == VK_SHADER_STAGE_FRAGMENT_BIT ? D3D12_SHADER_VISIBILITY_PIXEL : x.first == VK_SHADER_STAGE_GEOMETRY_BIT ? D3D12_SHADER_VISIBILITY_GEOMETRY : D3D12_SHADER_VISIBILITY_ALL;
        auto sees = [&](D3D12_SHADER_VISIBILITY v) { return v == D3D12_SHADER_VISIBILITY_ALL || v == vis; };
        static const D3D12_DESCRIPTOR_RANGE_TYPE rt[4] = { D3D12_DESCRIPTOR_RANGE_TYPE_CBV, D3D12_DESCRIPTOR_RANGE_TYPE_UAV, D3D12_DESCRIPTOR_RANGE_TYPE_SRV, D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER };
        for (uint32_t i = 0; i < p->root->params.size() && !s.from; i++) { const auto& q = p->root->params[i]; if (!sees(q.vis)) continue;
            if (q.type == D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE) { for (auto& r : q.ranges) if (r.RangeType == rt[kind] && reg >= r.BaseShaderRegister && reg - r.BaseShaderRegister < r.NumDescriptors) { s.from = Source::TABLE; s.param = i; s.offset = r.OffsetInDescriptorsFromTableStart + reg - r.BaseShaderRegister; } }
            else if (q.reg == reg && ((kind == 0 && q.type == D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS))) { s.from = Source::CONSTANTS; s.param = i; }
            else if (q.reg == reg && ((kind == 0 && q.type == D3D12_ROOT_PARAMETER_TYPE_CBV) || (kind == 2 && q.type == D3D12_ROOT_PARAMETER_TYPE_SRV) || (kind == 1 && q.type == D3D12_ROOT_PARAMETER_TYPE_UAV))) { s.from = Source::ADDRESS; s.param = i; } }
        if (kind == 3 && !s.from) for (uint32_t i = 0; i < p->root->fixed.size(); i++) if (p->root->fixed[i].reg == reg && sees(p->root->fixed[i].vis)) { s.from = Source::FIXED; s.param = i; break; }
        if (!s.from) complain("a shader reads %c%u, which its root signature does not have", "buts"[kind], reg);
        if (s.b.type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC || s.b.type == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC) p->dynamics++;
        p->src.push_back(s);
    }
}
static VkShaderModule module_of(Device* dv, const D3D12_SHADER_BYTECODE& c, Shader& s)
{
    VkShaderModule m = VK_NULL_HANDLE; if (!reflect((const uint32_t*)c.pShaderBytecode, c.BytecodeLength / 4, s)) { complain("a shader that is not SPIR-V"); return m; }
    VkShaderModuleCreateInfo ci{ VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO }; ci.codeSize = c.BytecodeLength; ci.pCode = (const uint32_t*)c.pShaderBytecode; dv->ok(vk.CreateShaderModule(dv->d, &ci, nullptr, &m), "vkCreateShaderModule"); return m;
}
static VkBlendFactor factor_of(D3D12_BLEND b)
{
    switch (b) { case D3D12_BLEND_ZERO: return VK_BLEND_FACTOR_ZERO; case D3D12_BLEND_ONE: return VK_BLEND_FACTOR_ONE; case D3D12_BLEND_SRC_COLOR: return VK_BLEND_FACTOR_SRC_COLOR; case D3D12_BLEND_INV_SRC_COLOR: return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    case D3D12_BLEND_SRC_ALPHA: return VK_BLEND_FACTOR_SRC_ALPHA; case D3D12_BLEND_INV_SRC_ALPHA: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA; case D3D12_BLEND_DEST_ALPHA: return VK_BLEND_FACTOR_DST_ALPHA; case D3D12_BLEND_INV_DEST_ALPHA: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
    case D3D12_BLEND_DEST_COLOR: return VK_BLEND_FACTOR_DST_COLOR; case D3D12_BLEND_INV_DEST_COLOR: return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR; case D3D12_BLEND_SRC_ALPHA_SAT: return VK_BLEND_FACTOR_SRC_ALPHA_SATURATE;
    case D3D12_BLEND_BLEND_FACTOR: return VK_BLEND_FACTOR_CONSTANT_COLOR; case D3D12_BLEND_INV_BLEND_FACTOR: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR; default: return VK_BLEND_FACTOR_ONE; }
}
static VkStencilOpState stencil_of(const D3D12_DEPTH_STENCILOP_DESC& s, UINT8 rd, UINT8 wr)
{
    auto op = [](D3D12_STENCIL_OP o) { static const VkStencilOp t[9] = { VK_STENCIL_OP_KEEP, VK_STENCIL_OP_KEEP, VK_STENCIL_OP_ZERO, VK_STENCIL_OP_REPLACE, VK_STENCIL_OP_INCREMENT_AND_CLAMP, VK_STENCIL_OP_DECREMENT_AND_CLAMP, VK_STENCIL_OP_INVERT, VK_STENCIL_OP_INCREMENT_AND_WRAP, VK_STENCIL_OP_DECREMENT_AND_WRAP }; return t[(unsigned)o < 9 ? o : 0]; };
    return { op(s.StencilFailOp), op(s.StencilPassOp), op(s.StencilDepthFailOp), cmp_of(s.StencilFunc), rd, wr, 0 };
}
HRESULT Device::graphics(const D3D12_GRAPHICS_PIPELINE_STATE_DESC& g, bool want_bounds, void** out)
{
    *out = nullptr; const std::pair<VkShaderStageFlagBits, const D3D12_SHADER_BYTECODE*> st[3] = { { VK_SHADER_STAGE_VERTEX_BIT, &g.VS }, { VK_SHADER_STAGE_GEOMETRY_BIT, &g.GS }, { VK_SHADER_STAGE_FRAGMENT_BIT, &g.PS } };
    Shader sh[3]; std::vector<VkPipelineShaderStageCreateInfo> si; std::vector<std::pair<VkShaderStageFlags, Bind>> all; bool good = true;
    for (int i = 0; i < 3; i++) if (st[i].second->pShaderBytecode) { VkPipelineShaderStageCreateInfo s{ VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO }; s.stage = st[i].first; s.module = module_of(this, *st[i].second, sh[i]); s.pName = sh[i].entry.c_str(); good &= s.module != VK_NULL_HANDLE; si.push_back(s); for (auto& b : sh[i].binds) all.push_back({ st[i].first, b }); }
    std::sort(all.begin(), all.end(), [](auto& a, auto& b) { return a.second.binding < b.second.binding; });
    Pipeline* p = new Pipeline(this); p->root = (Root*)g.pRootSignature; p->root->AddRef(); p->lay = layout(all); sources(p, all); p->targets = g.NumRenderTargets; p->depth = g.DSVFormat != DXGI_FORMAT_UNKNOWN; p->bounds = want_bounds && bounds;
    VkVertexInputAttributeDescription at[32]; uint32_t na = 0; for (; na < g.InputLayout.NumElements && na < 32; na++) { const auto& e = g.InputLayout.pInputElementDescs[na]; at[na] = { e.SemanticIndex, 0, format_of(e.Format).vk, e.AlignedByteOffset }; }
    VkVertexInputBindingDescription vb{ 0, 0, VK_VERTEX_INPUT_RATE_VERTEX }; VkPipelineVertexInputStateCreateInfo vi{ VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO }; vi.vertexBindingDescriptionCount = na ? 1 : 0; vi.pVertexBindingDescriptions = &vb; vi.vertexAttributeDescriptionCount = na; vi.pVertexAttributeDescriptions = at;
    VkPipelineInputAssemblyStateCreateInfo ia{ VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO }; ia.topology = g.PrimitiveTopologyType == D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE ? VK_PRIMITIVE_TOPOLOGY_LINE_LIST : g.PrimitiveTopologyType == D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT ? VK_PRIMITIVE_TOPOLOGY_POINT_LIST : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo vp{ VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO }; vp.viewportCount = vp.scissorCount = 1;
    const auto& R = g.RasterizerState; VkPipelineRasterizationStateCreateInfo rs{ VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO }; rs.polygonMode = VK_POLYGON_MODE_FILL; rs.lineWidth = 1; rs.depthClampEnable = !R.DepthClipEnable;
    rs.cullMode = R.CullMode == D3D12_CULL_MODE_FRONT ? VK_CULL_MODE_FRONT_BIT : R.CullMode == D3D12_CULL_MODE_BACK ? VK_CULL_MODE_BACK_BIT : 0; rs.frontFace = R.FrontCounterClockwise ? VK_FRONT_FACE_COUNTER_CLOCKWISE : VK_FRONT_FACE_CLOCKWISE;
    rs.depthBiasEnable = R.DepthBias || R.SlopeScaledDepthBias != 0.f; rs.depthBiasConstantFactor = (float)R.DepthBias; rs.depthBiasSlopeFactor = R.SlopeScaledDepthBias; rs.depthBiasClamp = R.DepthBiasClamp;
    VkSampleMask mask = g.SampleMask; VkPipelineMultisampleStateCreateInfo ms{ VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO }; ms.rasterizationSamples = (VkSampleCountFlagBits)(g.SampleDesc.Count ? g.SampleDesc.Count : 1); ms.pSampleMask = &mask;
    const auto& D = g.DepthStencilState; VkPipelineDepthStencilStateCreateInfo ds{ VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO }; ds.depthTestEnable = D.DepthEnable; ds.depthWriteEnable = D.DepthEnable && D.DepthWriteMask; ds.depthCompareOp = cmp_of(D.DepthFunc);
    ds.stencilTestEnable = D.StencilEnable; ds.front = stencil_of(D.FrontFace, D.StencilReadMask, D.StencilWriteMask); ds.back = stencil_of(D.BackFace, D.StencilReadMask, D.StencilWriteMask); ds.depthBoundsTestEnable = p->bounds;
    VkPipelineColorBlendAttachmentState ba[8]; VkFormat cf[8]; for (uint32_t i = 0; i < g.NumRenderTargets; i++) { const auto& b = g.BlendState.RenderTarget[g.BlendState.IndependentBlendEnable ? i : 0]; cf[i] = format_of(g.RTVFormats[i]).vk;
        ba[i] = { (VkBool32)b.BlendEnable, factor_of(b.SrcBlend), factor_of(b.DestBlend), (VkBlendOp)(b.BlendOp ? b.BlendOp - 1 : 0), factor_of(b.SrcBlendAlpha), factor_of(b.DestBlendAlpha), (VkBlendOp)(b.BlendOpAlpha ? b.BlendOpAlpha - 1 : 0), b.RenderTargetWriteMask }; }
    VkPipelineColorBlendStateCreateInfo cb{ VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO }; cb.attachmentCount = g.NumRenderTargets; cb.pAttachments = ba;
    std::vector<VkDynamicState> dy{ VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_BLEND_CONSTANTS, VK_DYNAMIC_STATE_STENCIL_REFERENCE, VK_DYNAMIC_STATE_PRIMITIVE_TOPOLOGY }; if (na) dy.push_back(VK_DYNAMIC_STATE_VERTEX_INPUT_BINDING_STRIDE); if (bounds) dy.push_back(VK_DYNAMIC_STATE_DEPTH_BOUNDS);
    VkPipelineDynamicStateCreateInfo di{ VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO }; di.dynamicStateCount = (uint32_t)dy.size(); di.pDynamicStates = dy.data();
    const Fmt zf = format_of(g.DSVFormat, true); VkPipelineRenderingCreateInfo ri{ VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO }; ri.colorAttachmentCount = g.NumRenderTargets; ri.pColorAttachmentFormats = cf; if (p->depth) { ri.depthAttachmentFormat = zf.vk; if (zf.aspect & VK_IMAGE_ASPECT_STENCIL_BIT) ri.stencilAttachmentFormat = zf.vk; }
    VkGraphicsPipelineCreateInfo ci{ VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &ri }; ci.stageCount = (uint32_t)si.size(); ci.pStages = si.data(); ci.pVertexInputState = &vi; ci.pInputAssemblyState = &ia; ci.pViewportState = &vp; ci.pRasterizationState = &rs; ci.pMultisampleState = &ms; ci.pDepthStencilState = &ds; ci.pColorBlendState = &cb; ci.pDynamicState = &di;
    good = good && p->lay; if (good) { ci.layout = p->lay->pipe; good = ok(vk.CreateGraphicsPipelines(d, cache, 1, &ci, nullptr, &p->p), "vkCreateGraphicsPipelines") == VK_SUCCESS; }
    for (auto& s : si) if (s.module) vk.DestroyShaderModule(d, s.module, nullptr);
    if (!good) { p->Release(); return E_FAIL; } made++; *out = p; return S_OK;
}
HRESULT STDMETHODCALLTYPE Device::CreateComputePipelineState(const D3D12_COMPUTE_PIPELINE_STATE_DESC* c, REFIID, void** out)
{
    *out = nullptr; Shader sh; VkComputePipelineCreateInfo ci{ VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO }; ci.stage = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO }; ci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT; ci.stage.module = module_of(this, c->CS, sh); ci.stage.pName = sh.entry.c_str(); if (!ci.stage.module) return E_FAIL;
    std::vector<std::pair<VkShaderStageFlags, Bind>> all; for (auto& b : sh.binds) all.push_back({ VK_SHADER_STAGE_COMPUTE_BIT, b }); std::sort(all.begin(), all.end(), [](auto& a, auto& b) { return a.second.binding < b.second.binding; });
    Pipeline* p = new Pipeline(this); p->compute = true; p->root = (Root*)c->pRootSignature; p->root->AddRef(); p->lay = layout(all); sources(p, all); bool good = p->lay != nullptr;
    if (good) { ci.layout = p->lay->pipe; good = ok(vk.CreateComputePipelines(d, cache, 1, &ci, nullptr, &p->p), "vkCreateComputePipelines") == VK_SUCCESS; }
    vk.DestroyShaderModule(d, ci.stage.module, nullptr); if (!good) { p->Release(); return E_FAIL; } made++; *out = p; return S_OK;
}
/* A stream of { kind, value } records, each at a pointer's place. */
HRESULT STDMETHODCALLTYPE Device::CreatePipelineState(const D3D12_PIPELINE_STATE_STREAM_DESC* s, REFIID, void** out)
{
    D3D12_GRAPHICS_PIPELINE_STATE_DESC g{}; bool b = false; const uint8_t *p = (const uint8_t*)s->pPipelineStateSubobjectStream, *end = p + s->SizeInBytes; g.SampleMask = ~0u; g.SampleDesc.Count = 1; *out = nullptr;
    while (p + sizeof(void*) <= end) {
        const auto kind = *(const D3D12_PIPELINE_STATE_SUBOBJECT_TYPE*)p; auto take = [&](auto& v) { const size_t a = alignof(std::remove_reference_t<decltype(v)>), at = (4 + a - 1) & ~(a - 1); memcpy(&v, p + at, sizeof v); p += (at + sizeof v + sizeof(void*) - 1) & ~(sizeof(void*) - 1); };
        switch (kind) {
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_ROOT_SIGNATURE: take(g.pRootSignature); break; case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_VS: take(g.VS); break; case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PS: take(g.PS); break; case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_GS: take(g.GS); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_BLEND: take(g.BlendState); break; case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_MASK: take(g.SampleMask); break; case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RASTERIZER: take(g.RasterizerState); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL1: { D3D12_DEPTH_STENCIL_DESC1 d1; take(d1); memcpy(&g.DepthStencilState, &d1, sizeof g.DepthStencilState); b = d1.DepthBoundsTestEnable; break; }
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_INPUT_LAYOUT: take(g.InputLayout); break; case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PRIMITIVE_TOPOLOGY: take(g.PrimitiveTopologyType); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RENDER_TARGET_FORMATS: { D3D12_RT_FORMAT_ARRAY f; take(f); g.NumRenderTargets = f.NumRenderTargets; memcpy(g.RTVFormats, f.RTFormats, sizeof g.RTVFormats); break; }
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL_FORMAT: take(g.DSVFormat); break; case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_DESC: take(g.SampleDesc); break;
        default: complain("part %d of a pipeline", (int)kind); return E_INVALIDARG;
        }
    }
    return graphics(g, b, out);
}
HRESULT STDMETHODCALLTYPE Device::CheckFeatureSupport(D3D12_FEATURE f, void* p, UINT n)
{
    memset(p, 0, n); if (f == D3D12_FEATURE_D3D12_OPTIONS2 && n >= sizeof(D3D12_FEATURE_DATA_D3D12_OPTIONS2)) { ((D3D12_FEATURE_DATA_D3D12_OPTIONS2*)p)->DepthBoundsTestSupported = bounds; return S_OK; } return E_INVALIDARG;
}
HRESULT STDMETHODCALLTYPE Device::CreateQueryHeap(const D3D12_QUERY_HEAP_DESC* q, REFIID, void** out)
{
    *out = nullptr; const bool pixels = q->Type == D3D12_QUERY_HEAP_TYPE_OCCLUSION; if (!pixels && q->Type != D3D12_QUERY_HEAP_TYPE_TIMESTAMP) return E_NOTIMPL; if (pixels && !counts) return E_NOTIMPL; QueryHeap* o = new QueryHeap(this); o->precise = pixels; VkQueryPoolCreateInfo ci{ VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO }; ci.queryType = pixels ? VK_QUERY_TYPE_OCCLUSION : VK_QUERY_TYPE_TIMESTAMP; ci.queryCount = q->Count;
    if (ok(vk.CreateQueryPool(d, &ci, nullptr, &o->pool), "vkCreateQueryPool")) { o->Release(); return E_FAIL; } vk.ResetQueryPool(d, o->pool, 0, q->Count); *out = o; return S_OK;
}
} // namespace vk12
using namespace vk12;

extern "C" int vk12_possible(char* why, size_t cap)
{
    std::string w; if (!start_instance(w)) { snprintf(why, cap, "%s", w.c_str()); return 0; }
    uint32_t n = 0; vk.EnumeratePhysicalDevices(g_instance, &n, nullptr); std::vector<VkPhysicalDevice> all(n); vk.EnumeratePhysicalDevices(g_instance, &n, all.data()); w = "no card with Vulkan";
    for (auto c : all) if (fits(c, nullptr, w)) return 1;
    snprintf(why, cap, "%s", w.c_str()); return 0;
}
extern "C" HRESULT WINAPI vk12_create_device(IUnknown* adapter, D3D_FEATURE_LEVEL, REFIID, void** out)
{
    *out = nullptr; LUID id{}; bool want = false; IDXGIAdapter* a = nullptr;
    if (adapter && SUCCEEDED(adapter->QueryInterface(__uuidof(IDXGIAdapter), (void**)&a))) { DXGI_ADAPTER_DESC d; if (SUCCEEDED(a->GetDesc(&d))) { id = d.AdapterLuid; want = true; } a->Release(); }
    Device* d = new Device; std::string why; if (!d->start(want ? &id : nullptr, why)) { fprintf(stderr, "[vk12] %s\n", why.c_str()); return E_FAIL; }
    vk12::s_last = d; *out = static_cast<ID3D12Device2*>(d); return S_OK;
}
extern "C" void vk12_save(void) { if (vk12::s_last) vk12::s_last->save_cache(); }
extern "C" HRESULT WINAPI vk12_serialize_root(const D3D12_ROOT_SIGNATURE_DESC* d, D3D_ROOT_SIGNATURE_VERSION, ID3DBlob** out, ID3DBlob** err)
{
    if (err) *err = nullptr; std::vector<RootParam> p; std::vector<D3D12_DESCRIPTOR_RANGE> r;
    for (UINT i = 0; i < d->NumParameters; i++) { const auto& q = d->pParameters[i]; RootParam o{ (uint32_t)q.ParameterType, (uint32_t)q.ShaderVisibility, 0, 0, (uint32_t)r.size(), 0 };
        if (q.ParameterType == D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE) { o.n = q.DescriptorTable.NumDescriptorRanges; r.insert(r.end(), q.DescriptorTable.pDescriptorRanges, q.DescriptorTable.pDescriptorRanges + o.n); }
        else if (q.ParameterType == D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS) { o.reg = q.Constants.ShaderRegister; o.count = q.Constants.Num32BitValues; } else o.reg = q.Descriptor.ShaderRegister;
        p.push_back(o); }
    const RootHead h{ ROOT, (uint32_t)p.size(), (uint32_t)r.size(), d->NumStaticSamplers }; std::string b((const char*)&h, sizeof h); b.append((const char*)p.data(), p.size() * sizeof p[0]); b.append((const char*)r.data(), r.size() * sizeof r[0]); b.append((const char*)d->pStaticSamplers, d->NumStaticSamplers * sizeof(D3D12_STATIC_SAMPLER_DESC));
    if (FAILED(D3DCreateBlob(b.size(), out))) return E_OUTOFMEMORY; memcpy((*out)->GetBufferPointer(), b.data(), b.size()); return S_OK;
}
