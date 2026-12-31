/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* What a phone brings for this game: its Vulkan against what src/vk12 asks for, memory, and how fast its processor is beside a PC's.
 * No app: tools/android/probe.py builds it, puts it on a phone joined by adb and runs it. The same file built for the PC gives the numbers to compare with. */
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>
#ifdef __ANDROID__
#include <dlfcn.h>
#include <sched.h>
#include <sys/mman.h>
#include <unistd.h>
#include <vulkan/vulkan.h>
#endif
using clk = std::chrono::steady_clock;
static double since(clk::time_point t) { return std::chrono::duration<double>(clk::now() - t).count(); }

/* Three kinds of work the lifted code is made of; each gives millions of steps a second. */
typedef float f4 __attribute__((vector_size(16))); typedef uint32_t u4 __attribute__((vector_size(16)));
static volatile uint64_t g_sink;
static double ints(double secs)      /* big-endian loads and stores, adds, compares, branches: the main processor's code */
{
    static thread_local uint32_t mem[1 << 16]; uint64_t n = 0; uint32_t a = 1, b = 7; auto t = clk::now(); double s;
    do { for (int i = 0; i < 100000; i++) { uint32_t* p = &mem[(a >> 7) & 0xFFFF]; uint32_t v = __builtin_bswap32(*p) + b; if (v & 0x10) b ^= v; else b += 3; *p = __builtin_bswap32(v); a = a * 1664525u + 1013904223u; } n += 100000; } while ((s = since(t)) < secs);
    g_sink = a + b; return n / s / 1e6;
}
static double vecs(double secs)      /* four floats at a time, multiply-add and shuffles: the SPU programs */
{
    static thread_local f4 m[4096]; for (auto& x : m) x = f4{ 1, .5f, .25f, 2 }; uint64_t n = 0; f4 q = { .1f, .2f, .3f, .4f }; auto t = clk::now(); double s;
    do { for (int k = 0; k < 25; k++) for (int i = 0; i < 4096; i++) { f4 x = m[i]; f4 y = __builtin_shufflevector(x, q, 1, 4, 3, 6); x = x * .999f + y * q; u4 z = (u4)x; z = (z ^ (z >> 3)) & 0x3FFFFFFFu; m[i] = (f4)z; } n += 25 * 4096; } while ((s = since(t)) < secs);
    g_sink = (uint64_t)(m[7][1] * 1000); return n / s / 1e6;
}
static void pin(int cpu)
{
#ifdef __ANDROID__
    cpu_set_t c; CPU_ZERO(&c); CPU_SET(cpu, &c); sched_setaffinity(0, sizeof c, &c);
#else
    (void)cpu;
#endif
}
static double together(int n, double secs, double (*work)(double)) { std::vector<std::thread> t; std::vector<double> r(n); for (int i = 0; i < n; i++) t.emplace_back([&, i] { r[i] = work(secs); }); double s = 0; for (int i = 0; i < n; i++) { t[i].join(); s += r[i]; } return s; }

#ifdef __ANDROID__
static void vulkan()
{
    void* so = dlopen("libvulkan.so", RTLD_NOW); if (!so) { printf("vulkan: none\n"); return; } auto gi = (PFN_vkGetInstanceProcAddr)dlsym(so, "vkGetInstanceProcAddr");
    VkApplicationInfo ai{ VK_STRUCTURE_TYPE_APPLICATION_INFO }; ai.apiVersion = VK_API_VERSION_1_3; VkInstanceCreateInfo ci{ VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO }; ci.pApplicationInfo = &ai; VkInstance in;
    if (int r = ((PFN_vkCreateInstance)gi(nullptr, "vkCreateInstance"))(&ci, nullptr, &in)) { printf("vulkan: did not start (%d)\n", r); return; }
#define F(n) auto n = (PFN_vk##n)gi(in, "vk" #n)
    F(EnumeratePhysicalDevices); F(GetPhysicalDeviceProperties2); F(GetPhysicalDeviceFeatures2); F(EnumerateDeviceExtensionProperties); F(GetPhysicalDeviceFormatProperties); F(GetPhysicalDeviceMemoryProperties);
    uint32_t n = 1; VkPhysicalDevice pd; EnumeratePhysicalDevices(in, &n, &pd); if (!n) { printf("vulkan: no card\n"); return; }
    VkPhysicalDeviceVulkan12Properties p12{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES }; VkPhysicalDeviceProperties2 p{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &p12 }; GetPhysicalDeviceProperties2(pd, &p); const auto v = p.properties.apiVersion; const auto& l = p.properties.limits;
    printf("vulkan: %s, Vulkan %u.%u.%u, driver %s\n", p.properties.deviceName, VK_API_VERSION_MAJOR(v), VK_API_VERSION_MINOR(v), VK_API_VERSION_PATCH(v), p12.driverInfo);
    VkPhysicalDeviceVulkan13Features a{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES }; VkPhysicalDeviceVulkan12Features b{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &a }; VkPhysicalDeviceFeatures2 f{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &b }; GetPhysicalDeviceFeatures2(pd, &f); const auto& c = f.features;
#define S(x, y) printf("%s %s\n", x.y ? "  yes" : "  NO ", #y)
    printf("needed:\n"); S(a, dynamicRendering); S(a, synchronization2); S(a, maintenance4); S(b, timelineSemaphore); S(b, hostQueryReset); S(c, independentBlend); S(c, depthClamp); S(c, shaderStorageImageWriteWithoutFormat);
    printf("wanted:\n"); S(c, depthBounds); S(c, geometryShader); S(c, textureCompressionBC); S(c, samplerAnisotropy); S(c, shaderClipDistance); S(c, depthBiasClamp); S(c, fragmentStoresAndAtomics); S(c, vertexPipelineStoresAndAtomics); S(c, robustBufferAccess); S(c, shaderStorageImageReadWithoutFormat); S(c, dualSrcBlend); S(a, shaderDemoteToHelperInvocation); S(b, scalarBlockLayout); S(b, uniformBufferStandardLayout); S(b, samplerMirrorClampToEdge); S(b, shaderFloat16);
    n = 0; EnumerateDeviceExtensionProperties(pd, nullptr, &n, nullptr); std::vector<VkExtensionProperties> e(n); EnumerateDeviceExtensionProperties(pd, nullptr, &n, e.data());
    for (const char* x : { "VK_KHR_swapchain", "VK_EXT_robustness2", "VK_EXT_custom_border_color", "VK_EXT_attachment_feedback_loop_layout", "VK_KHR_present_wait", "VK_GOOGLE_display_timing", "VK_EXT_external_memory_host" }) { bool has = false; for (auto& y : e) has |= !strcmp(y.extensionName, x); printf("%s %s\n", has ? "  yes" : "  NO ", x); }
    printf("limits: uniform range %u, dynamic uniform %u, dynamic storage %u, offset alignment %u/%u, sampled a stage %u, samplers a stage %u, picture %u, anisotropy %.0f\n", l.maxUniformBufferRange, l.maxDescriptorSetUniformBuffersDynamic, l.maxDescriptorSetStorageBuffersDynamic, (unsigned)l.minUniformBufferOffsetAlignment, (unsigned)l.minStorageBufferOffsetAlignment, l.maxPerStageDescriptorSampledImages, l.maxPerStageDescriptorSamplers, l.maxImageDimension2D, l.maxSamplerAnisotropy);
    const struct { VkFormat f; const char* n; VkFormatFeatureFlags need; } fm[] = {
#define Y(x, need) { VK_FORMAT_##x, #x, need }
#define TEX (VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT)
#define RT (TEX | VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT)
        Y(BC1_RGBA_UNORM_BLOCK, TEX), Y(BC2_UNORM_BLOCK, TEX), Y(BC3_UNORM_BLOCK, TEX), Y(BC5_UNORM_BLOCK, TEX), Y(BC7_UNORM_BLOCK, TEX), Y(R8G8B8A8_UNORM, RT | VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT), Y(B8G8R8A8_UNORM, RT), Y(R16G16B16A16_SFLOAT, RT | VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT), Y(B10G11R11_UFLOAT_PACK32, RT | VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT), Y(A2B10G10R10_UNORM_PACK32, RT),
        Y(R16G16_SFLOAT, RT | VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT), Y(R16G16_UNORM, RT), Y(R16_SFLOAT, RT | VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT), Y(R32_SFLOAT, TEX | VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT), Y(R32G32B32A32_SFLOAT, VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT), Y(D32_SFLOAT, VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT | TEX), Y(D32_SFLOAT_S8_UINT, VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT | TEX), Y(D24_UNORM_S8_UINT, VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) };
    printf("formats:\n"); for (auto& x : fm) { VkFormatProperties q; GetPhysicalDeviceFormatProperties(pd, x.f, &q); const auto miss = x.need & ~q.optimalTilingFeatures; printf("%s %s", miss ? "  NO " : "  yes", x.n); if (miss) printf(" (missing 0x%x)", miss); printf("\n"); }
    VkPhysicalDeviceMemoryProperties m; GetPhysicalDeviceMemoryProperties(pd, &m); printf("memory:"); for (uint32_t i = 0; i < m.memoryTypeCount; i++) printf(" [%x]", m.memoryTypes[i].propertyFlags); for (uint32_t i = 0; i < m.memoryHeapCount; i++) printf(" heap %.1f GB", m.memoryHeaps[i].size / 1073741824.); printf("\n");
}
#endif
int main(int argc, char** argv)
{
    const double secs = argc > 1 ? atof(argv[1]) : 1; setvbuf(stdout, nullptr, _IONBF, 0);
#ifdef __ANDROID__
    vulkan();
    void* r = mmap(nullptr, 5ull << 30, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0); printf("page %ld, 5 GB of addresses %s\n", sysconf(_SC_PAGESIZE), r == MAP_FAILED ? "NO" : "yes");
    for (int c = 0; c < (int)std::thread::hardware_concurrency(); c++) std::thread([=] { pin(c); const double a = ints(secs * .4), b = vecs(secs * .4); printf("core %d: whole numbers %.0f, vectors %.0f\n", c, a, b); }).join();
#endif
    printf("one: whole numbers %.0f, vectors %.0f\n", ints(secs), vecs(secs)); const int n = (int)std::thread::hardware_concurrency();
    for (int k : { 4, 8, n }) printf("%d together: whole numbers %.0f, vectors %.0f\n", k, together(k, secs, ints), together(k, secs, vecs));
    printf("held for %.0f s, 8 vectors:", secs * 15); for (int i = 0; i < 5; i++) printf(" %.0f", together(8, secs * 3, vecs)); printf("\n");      /* does heat slow it down? */
}
