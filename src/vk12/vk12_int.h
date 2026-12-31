/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
#pragma once
/* What the files of the Vulkan layer share. */
#define VK_USE_PLATFORM_WIN32_KHR 1
#define VK_NO_PROTOTYPES 1
#include "vk12.h"
#include <vulkan/vulkan.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#define VK12_FN(X) \
    X(DestroyInstance) X(EnumeratePhysicalDevices) X(GetPhysicalDeviceProperties2) X(GetPhysicalDeviceFeatures2) X(GetPhysicalDeviceMemoryProperties) \
    X(GetPhysicalDeviceQueueFamilyProperties) X(EnumerateDeviceExtensionProperties) X(CreateDevice) X(GetDeviceProcAddr) X(CreateWin32SurfaceKHR) X(DestroySurfaceKHR) \
    X(GetPhysicalDeviceSurfaceCapabilitiesKHR) X(GetPhysicalDeviceSurfaceFormatsKHR) X(GetPhysicalDeviceSurfacePresentModesKHR) X(GetPhysicalDeviceSurfaceSupportKHR) \
    X(GetPhysicalDeviceFormatProperties)
#define VK12_DFN(X) \
    X(DestroyDevice) X(GetDeviceQueue) X(DeviceWaitIdle) X(QueueSubmit2) X(QueuePresentKHR) X(QueueWaitIdle) X(AllocateMemory) X(FreeMemory) X(MapMemory) \
    X(CreateBuffer) X(DestroyBuffer) X(GetBufferMemoryRequirements) X(BindBufferMemory) X(CreateImage) X(DestroyImage) X(GetImageMemoryRequirements) X(BindImageMemory) \
    X(GetDeviceImageMemoryRequirements) X(CreateImageView) X(DestroyImageView) X(CreateSampler) X(DestroySampler) X(CreateShaderModule) X(DestroyShaderModule) \
    X(CreateDescriptorSetLayout) X(CreatePipelineLayout) X(CreateDescriptorPool) X(DestroyDescriptorPool) X(ResetDescriptorPool) X(AllocateDescriptorSets) \
    X(UpdateDescriptorSets) X(CreateGraphicsPipelines) X(CreateComputePipelines) X(DestroyPipeline) X(CreatePipelineCache) X(GetPipelineCacheData) \
    X(CreateCommandPool) X(DestroyCommandPool) X(ResetCommandPool) X(AllocateCommandBuffers) X(BeginCommandBuffer) X(EndCommandBuffer) X(ResetCommandBuffer) \
    X(CreateSemaphore) X(DestroySemaphore) X(GetSemaphoreCounterValue) X(WaitSemaphores) X(SignalSemaphore) X(CreateFence) X(DestroyFence) X(WaitForFences) X(ResetFences) \
    X(CreateQueryPool) X(DestroyQueryPool) X(ResetQueryPool) X(CmdResetQueryPool) X(CmdWriteTimestamp2) X(CmdBeginQuery) X(CmdEndQuery) X(CmdCopyQueryPoolResults) \
    X(CmdPipelineBarrier2) X(CmdBeginRendering) X(CmdEndRendering) X(CmdClearAttachments) X(CmdClearColorImage) X(CmdBindPipeline) X(CmdBindDescriptorSets) \
    X(CmdSetViewport) X(CmdSetScissor) X(CmdSetBlendConstants) X(CmdSetStencilReference) X(CmdSetDepthBounds) X(CmdSetPrimitiveTopology) \
    X(CmdBindVertexBuffers2) X(CmdBindIndexBuffer) X(CmdDraw) X(CmdDrawIndexed) X(CmdDispatch) X(CmdCopyBuffer) X(CmdCopyImage) X(CmdCopyBufferToImage) \
    X(CmdCopyImageToBuffer) X(CmdBlitImage) X(CreateSwapchainKHR) X(DestroySwapchainKHR) X(GetSwapchainImagesKHR) X(AcquireNextImageKHR) \
    X(SetLatencySleepModeNV) X(LatencySleepNV) X(SetLatencyMarkerNV) X(GetLatencyTimingsNV)      /* null without the extension */

namespace vk12 {
struct Api {
#define X(n) PFN_vk##n n;
    VK12_FN(X) VK12_DFN(X)
#undef X
};
extern Api vk;
extern VkInstance g_instance; extern PFN_vkGetInstanceProcAddr g_gipa;
bool start_instance(std::string& why);

/* A stage's places in the descriptor set: 48 each, buffers of constants, writable things, textures, samplers. */
enum { AT_B = 0, AT_U = 4, AT_T = 8, AT_S = 32, STAGE_PLACES = 48 };
inline unsigned stage_base(VkShaderStageFlagBits s) { return s == VK_SHADER_STAGE_FRAGMENT_BIT ? 1u * STAGE_PLACES : s == VK_SHADER_STAGE_GEOMETRY_BIT ? 2u * STAGE_PLACES : 0u; }

struct Bind { uint32_t binding; VkDescriptorType type; VkImageViewType dim; bool integer; };
struct Shader { std::string entry; std::vector<Bind> binds; };
bool reflect(const uint32_t* words, size_t n, Shader& s);

struct Fmt { VkFormat vk; uint32_t bytes, block; VkImageAspectFlags aspect; };      /* bytes of a texel or block */
Fmt format_of(DXGI_FORMAT f, bool depth = false);
void complain(const char* fmt, ...);      /* the first of each kind only */

/* ---- objects ---- */
struct Device;
template <class I> struct Obj : I {
    std::atomic<ULONG> refs{ 1 };
    virtual ~Obj() {}
    virtual bool is(REFIID) { return false; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override
    {
        if (!out) return E_POINTER;
        if (iid == __uuidof(IUnknown) || iid == __uuidof(I) || is(iid)) { *out = static_cast<I*>(this); this->AddRef(); return S_OK; }
        *out = nullptr; return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override { const ULONG n = --refs; if (!n) delete this; return n; }
};
struct ByGuid { bool operator()(const GUID& a, const GUID& b) const { return memcmp(&a, &b, sizeof a) < 0; } };
struct Private { std::map<GUID, std::vector<uint8_t>, ByGuid> data; std::map<GUID, IUnknown*, ByGuid> things; ~Private() { for (auto& t : things) if (t.second) t.second->Release(); } };
template <class I> struct Named : Obj<I> {
    std::unique_ptr<Private> priv; bool is(REFIID i) override { return i == __uuidof(ID3D12Object); }
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID g, UINT* n, void* p) override
    {
        if (!priv) return DXGI_ERROR_NOT_FOUND;
        auto i = priv->data.find(g); if (i == priv->data.end()) return DXGI_ERROR_NOT_FOUND;
        const UINT have = (UINT)i->second.size(), room = *n; *n = have; if (!p) return S_OK; if (room < have) return DXGI_ERROR_MORE_DATA;
        memcpy(p, i->second.data(), have); return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID g, UINT n, const void* p) override
    { if (!priv) priv.reset(new Private); if (p) priv->data[g].assign((const uint8_t*)p, (const uint8_t*)p + n); else priv->data.erase(g); return S_OK; }
    HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID g, const IUnknown* t) override
    { if (!priv) priv.reset(new Private); IUnknown*& at = priv->things[g]; if (t) const_cast<IUnknown*>(t)->AddRef(); if (at) at->Release(); at = const_cast<IUnknown*>(t); return S_OK; }
    HRESULT STDMETHODCALLTYPE SetName(LPCWSTR) override { return S_OK; }
};
template <class I> struct Child : Named<I> {
    Device* dev; explicit Child(Device* d) : dev(d) {}
    bool is(REFIID i) override { return i == __uuidof(ID3D12Object) || i == __uuidof(ID3D12DeviceChild); }
    HRESULT STDMETHODCALLTYPE GetDevice(REFIID iid, void** out) override;
};

struct Heap;
struct Use { VkImageLayout layout; VkPipelineStageFlags2 stage; VkAccessFlags2 access; };
struct Resource final : Child<ID3D12Resource> {
    D3D12_RESOURCE_DESC d{}; D3D12_HEAP_TYPE heap_type = D3D12_HEAP_TYPE_DEFAULT; Fmt f{};
    VkBuffer buf = VK_NULL_HANDLE; VkImage img = VK_NULL_HANDLE; VkDeviceMemory mem = VK_NULL_HANDLE; Heap* heap = nullptr; uint8_t* map = nullptr;
    uint32_t slot = 0, gen = 0, subs = 1; std::vector<VkImageLayout> layout;      /* layout: of each subresource, as the list being recorded leaves it */
    std::mutex vlock; std::map<uint64_t, VkImageView> views;
    using Child::Child; ~Resource() override;
    bool is(REFIID i) override { return Child::is(i) || i == __uuidof(ID3D12Pageable); }
    VkImageView view(VkFormat fmt, VkImageViewType t, VkImageAspectFlags a, uint32_t mip, uint32_t mips, uint32_t layer, uint32_t layers, uint32_t swizzle);
    HRESULT STDMETHODCALLTYPE Map(UINT, const D3D12_RANGE*, void** out) override { if (!map) return E_FAIL; if (out) *out = map; return S_OK; }
    void STDMETHODCALLTYPE Unmap(UINT, const D3D12_RANGE*) override {}
    D3D12_RESOURCE_DESC STDMETHODCALLTYPE GetDesc() override { return d; }
    D3D12_GPU_VIRTUAL_ADDRESS STDMETHODCALLTYPE GetGPUVirtualAddress() override { return buf ? (uint64_t)(slot + 1) << 36 : 0; }
    HRESULT STDMETHODCALLTYPE WriteToSubresource(UINT, const D3D12_BOX*, const void*, UINT, UINT) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE ReadFromSubresource(void*, UINT, UINT, UINT, const D3D12_BOX*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetHeapProperties(D3D12_HEAP_PROPERTIES* p, D3D12_HEAP_FLAGS* f2) override { if (p) { *p = {}; p->Type = heap_type; } if (f2) *f2 = D3D12_HEAP_FLAG_NONE; return S_OK; }
};
struct Slot { std::atomic<Resource*> r; std::atomic<uint32_t> gen; };
enum { SLOTS = 65536 }; extern Slot g_slots[SLOTS];
inline Resource* at_slot(uint32_t s, uint32_t gen) { return s < SLOTS && g_slots[s].gen == gen ? g_slots[s].r.load() : nullptr; }

struct Desc {
    enum Kind : uint32_t { NONE = 0, IMAGE, STORAGE, BUFFER, TARGET, DEPTH, SAMPLER, EMPTY };
    uint32_t kind, slot, gen, mip, mips, layer, layers, w, h; VkImageViewType dim; VkFormat fmt; uint32_t pad;
    uint64_t serial; union { VkImageView view; VkSampler smp; }; uint64_t off, size;
};
struct DescHeap final : Child<ID3D12DescriptorHeap> {
    D3D12_DESCRIPTOR_HEAP_DESC d; std::vector<Desc> v;
    DescHeap(Device* dv, const D3D12_DESCRIPTOR_HEAP_DESC& q) : Child(dv), d(q), v(q.NumDescriptors) {}
    D3D12_DESCRIPTOR_HEAP_DESC STDMETHODCALLTYPE GetDesc() override { return d; }
    D3D12_CPU_DESCRIPTOR_HANDLE STDMETHODCALLTYPE GetCPUDescriptorHandleForHeapStart() override { return { (SIZE_T)v.data() }; }
    D3D12_GPU_DESCRIPTOR_HANDLE STDMETHODCALLTYPE GetGPUDescriptorHandleForHeapStart() override { return { (UINT64)v.data() }; }
};
struct Heap final : Child<ID3D12Heap> {
    D3D12_HEAP_DESC d{}; VkDeviceMemory mem = VK_NULL_HANDLE; uint32_t type = 0;
    using Child::Child; ~Heap() override; D3D12_HEAP_DESC STDMETHODCALLTYPE GetDesc() override { return d; }
};
struct QueryHeap final : Child<ID3D12QueryHeap> { VkQueryPool pool = VK_NULL_HANDLE; bool precise = false; using Child::Child; ~QueryHeap() override; };

struct Root final : Child<ID3D12RootSignature> {
    struct Param { D3D12_ROOT_PARAMETER_TYPE type; D3D12_SHADER_VISIBILITY vis; uint32_t reg, count; std::vector<D3D12_DESCRIPTOR_RANGE> ranges; };
    struct Fixed { uint32_t reg; D3D12_SHADER_VISIBILITY vis; Desc d; };
    std::vector<Param> params; std::vector<Fixed> fixed; using Child::Child;
};
struct Layout { VkDescriptorSetLayout set; VkPipelineLayout pipe; };
struct Source { Bind b; enum { NOWHERE, TABLE, CONSTANTS, ADDRESS, FIXED } from; uint32_t param, offset; };      /* where a place of the set gets its thing */
struct Pipeline final : Child<ID3D12PipelineState> {
    VkPipeline p = VK_NULL_HANDLE; Layout* lay = nullptr; Root* root = nullptr; std::vector<Source> src; uint32_t dynamics = 0;
    bool compute = false, depth = false, bounds = false; uint32_t targets = 0;
    using Child::Child; ~Pipeline() override; HRESULT STDMETHODCALLTYPE GetCachedBlob(ID3DBlob**) override { return E_NOTIMPL; }
};

struct Allocator final : Child<ID3D12CommandAllocator> {
    VkCommandPool pool = VK_NULL_HANDLE; std::vector<VkCommandBuffer> cbs; size_t used = 0;
    std::vector<VkDescriptorPool> dpools; size_t dpool = 0; std::unordered_map<uint64_t, VkDescriptorSet> sets;
    struct Chunk { VkBuffer buf; VkDeviceMemory mem; uint8_t* map; }; std::vector<Chunk> chunks; size_t chunk = 0, at = 0;      /* root constants */
    using Child::Child; ~Allocator() override; HRESULT STDMETHODCALLTYPE Reset() override;
    VkCommandBuffer next(); VkDescriptorSet set(VkDescriptorSetLayout l); bool room(uint32_t bytes, VkBuffer& b, uint32_t& off, uint8_t*& p);
};
struct Fence final : Child<ID3D12Fence> {
    VkSemaphore sem = VK_NULL_HANDLE; std::thread th; std::mutex m; std::condition_variable cv; std::multimap<uint64_t, HANDLE> waits; bool stop = false;
    using Child::Child; ~Fence() override; void run();
    UINT64 STDMETHODCALLTYPE GetCompletedValue() override; HRESULT STDMETHODCALLTYPE SetEventOnCompletion(UINT64 v, HANDLE e) override; HRESULT STDMETHODCALLTYPE Signal(UINT64 v) override;
};
struct Queue final : Child<ID3D12CommandQueue> {
    std::mutex m; std::vector<VkCommandBuffer> waiting; using Child::Child;
    HRESULT submit(VkSemaphore sem, uint64_t value);      /* what waits, and then the signal */
    void STDMETHODCALLTYPE UpdateTileMappings(ID3D12Resource*, UINT, const D3D12_TILED_RESOURCE_COORDINATE*, const D3D12_TILE_REGION_SIZE*, ID3D12Heap*, UINT, const D3D12_TILE_RANGE_FLAGS*, const UINT*, const UINT*, D3D12_TILE_MAPPING_FLAGS) override {}
    void STDMETHODCALLTYPE CopyTileMappings(ID3D12Resource*, const D3D12_TILED_RESOURCE_COORDINATE*, ID3D12Resource*, const D3D12_TILED_RESOURCE_COORDINATE*, const D3D12_TILE_REGION_SIZE*, D3D12_TILE_MAPPING_FLAGS) override {}
    void STDMETHODCALLTYPE ExecuteCommandLists(UINT n, ID3D12CommandList* const* l) override;
    void STDMETHODCALLTYPE SetMarker(UINT, const void*, UINT) override {} void STDMETHODCALLTYPE BeginEvent(UINT, const void*, UINT) override {} void STDMETHODCALLTYPE EndEvent() override {}
    HRESULT STDMETHODCALLTYPE Signal(ID3D12Fence* f, UINT64 v) override { return submit(((Fence*)f)->sem, v); }
    HRESULT STDMETHODCALLTYPE Wait(ID3D12Fence*, UINT64) override { return S_OK; }      /* one queue */
    HRESULT STDMETHODCALLTYPE GetTimestampFrequency(UINT64* f) override; HRESULT STDMETHODCALLTYPE GetClockCalibration(UINT64*, UINT64*) override { return E_NOTIMPL; }
    D3D12_COMMAND_QUEUE_DESC STDMETHODCALLTYPE GetDesc() override { return {}; }
};

struct Device final : Named<ID3D12Device2> {
    VkPhysicalDevice pd = VK_NULL_HANDLE; VkDevice d = VK_NULL_HANDLE; VkQueue q = VK_NULL_HANDLE; uint32_t family = 0; LUID luid{};
    VkPhysicalDeviceProperties props{}; VkPhysicalDeviceMemoryProperties mp{}; bool bounds = false, counts = false, hdr = false, nulls = false; std::atomic<bool> lost{ false };
    VkPipelineCache cache = VK_NULL_HANDLE; std::atomic<uint32_t> made{ 0 }, saved{ 0 }; std::mutex lock, qlock; std::map<std::string, Layout*> layouts; std::map<std::string, VkSampler> samplers;
    VkDescriptorPool dummy = VK_NULL_HANDLE; Resource* none[2][3] = {}; Resource* none_buf = nullptr;      /* what an empty place shows: zeros; [integer][2D, 3D, cube] */
    std::atomic<uint64_t> serial{ 1 };
    std::set<std::string> extensions; bool latency = false;      /* switched on; Reflex can be used */
    ~Device() override; bool is(REFIID i) override; bool start(const LUID* want, std::string& why); void save_cache();
    bool memory(const VkMemoryRequirements& r, D3D12_HEAP_TYPE t, VkImage img, VkBuffer buf, VkDeviceMemory* m, uint32_t* type); VkResult ok(VkResult r, const char* what);
    Resource* resource(const D3D12_RESOURCE_DESC& d, D3D12_HEAP_TYPE t, D3D12_RESOURCE_STATES st, Heap* heap, uint64_t at); void image_info(const D3D12_RESOURCE_DESC& d, VkImageCreateInfo& ci, Fmt& f);
    Layout* layout(const std::vector<std::pair<VkShaderStageFlags, Bind>>& b); VkSampler sampler(const D3D12_SAMPLER_DESC& s);
    HRESULT graphics(const D3D12_GRAPHICS_PIPELINE_STATE_DESC& d, bool bounds, void** out);
    void sources(Pipeline* p, const std::vector<std::pair<VkShaderStageFlags, Bind>>& b);
    UINT STDMETHODCALLTYPE GetNodeCount() override { return 1; }
    HRESULT STDMETHODCALLTYPE CreateCommandQueue(const D3D12_COMMAND_QUEUE_DESC*, REFIID, void** out) override;
    HRESULT STDMETHODCALLTYPE CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE, REFIID, void** out) override;
    HRESULT STDMETHODCALLTYPE CreateGraphicsPipelineState(const D3D12_GRAPHICS_PIPELINE_STATE_DESC* p, REFIID, void** out) override { return graphics(*p, false, out); }
    HRESULT STDMETHODCALLTYPE CreateComputePipelineState(const D3D12_COMPUTE_PIPELINE_STATE_DESC*, REFIID, void** out) override;
    HRESULT STDMETHODCALLTYPE CreateCommandList(UINT, D3D12_COMMAND_LIST_TYPE, ID3D12CommandAllocator*, ID3D12PipelineState*, REFIID, void** out) override;
    HRESULT STDMETHODCALLTYPE CheckFeatureSupport(D3D12_FEATURE f, void* p, UINT n) override;
    HRESULT STDMETHODCALLTYPE CreateDescriptorHeap(const D3D12_DESCRIPTOR_HEAP_DESC* q, REFIID, void** out) override { *out = new DescHeap(this, *q); return S_OK; }
    UINT STDMETHODCALLTYPE GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE) override { return sizeof(Desc); }
    HRESULT STDMETHODCALLTYPE CreateRootSignature(UINT, const void* p, SIZE_T n, REFIID, void** out) override;
    void STDMETHODCALLTYPE CreateConstantBufferView(const D3D12_CONSTANT_BUFFER_VIEW_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE) override { complain("CreateConstantBufferView"); }
    void STDMETHODCALLTYPE CreateShaderResourceView(ID3D12Resource*, const D3D12_SHADER_RESOURCE_VIEW_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE) override;
    void STDMETHODCALLTYPE CreateUnorderedAccessView(ID3D12Resource*, ID3D12Resource*, const D3D12_UNORDERED_ACCESS_VIEW_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE) override;
    void STDMETHODCALLTYPE CreateRenderTargetView(ID3D12Resource*, const D3D12_RENDER_TARGET_VIEW_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE) override;
    void STDMETHODCALLTYPE CreateDepthStencilView(ID3D12Resource*, const D3D12_DEPTH_STENCIL_VIEW_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE) override;
    void STDMETHODCALLTYPE CreateSampler(const D3D12_SAMPLER_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE) override;
    void STDMETHODCALLTYPE CopyDescriptors(UINT, const D3D12_CPU_DESCRIPTOR_HANDLE*, const UINT*, UINT, const D3D12_CPU_DESCRIPTOR_HANDLE*, const UINT*, D3D12_DESCRIPTOR_HEAP_TYPE) override;
    void STDMETHODCALLTYPE CopyDescriptorsSimple(UINT n, D3D12_CPU_DESCRIPTOR_HANDLE to, D3D12_CPU_DESCRIPTOR_HANDLE from, D3D12_DESCRIPTOR_HEAP_TYPE) override { memcpy((void*)to.ptr, (void*)from.ptr, n * sizeof(Desc)); }
    D3D12_RESOURCE_ALLOCATION_INFO STDMETHODCALLTYPE GetResourceAllocationInfo(UINT, UINT, const D3D12_RESOURCE_DESC*) override;
    D3D12_HEAP_PROPERTIES STDMETHODCALLTYPE GetCustomHeapProperties(UINT, D3D12_HEAP_TYPE t) override { D3D12_HEAP_PROPERTIES p{}; p.Type = t; return p; }
    HRESULT STDMETHODCALLTYPE CreateCommittedResource(const D3D12_HEAP_PROPERTIES* hp, D3D12_HEAP_FLAGS, const D3D12_RESOURCE_DESC* r, D3D12_RESOURCE_STATES st, const D3D12_CLEAR_VALUE*, REFIID, void** out) override
    { *out = resource(*r, hp->Type, st, nullptr, 0); return *out ? S_OK : E_OUTOFMEMORY; }
    HRESULT STDMETHODCALLTYPE CreateHeap(const D3D12_HEAP_DESC*, REFIID, void** out) override;
    HRESULT STDMETHODCALLTYPE CreatePlacedResource(ID3D12Heap* h, UINT64 at, const D3D12_RESOURCE_DESC* r, D3D12_RESOURCE_STATES st, const D3D12_CLEAR_VALUE*, REFIID, void** out) override
    { *out = resource(*r, ((Heap*)h)->d.Properties.Type, st, (Heap*)h, at); return *out ? S_OK : E_INVALIDARG; }
    HRESULT STDMETHODCALLTYPE CreateReservedResource(const D3D12_RESOURCE_DESC*, D3D12_RESOURCE_STATES, const D3D12_CLEAR_VALUE*, REFIID, void**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateSharedHandle(ID3D12DeviceChild*, const SECURITY_ATTRIBUTES*, DWORD, LPCWSTR, HANDLE*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE OpenSharedHandle(HANDLE, REFIID, void**) override { return E_NOTIMPL; } HRESULT STDMETHODCALLTYPE OpenSharedHandleByName(LPCWSTR, DWORD, HANDLE*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE MakeResident(UINT, ID3D12Pageable* const*) override { return S_OK; } HRESULT STDMETHODCALLTYPE Evict(UINT, ID3D12Pageable* const*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE CreateFence(UINT64 v, D3D12_FENCE_FLAGS, REFIID, void** out) override;
    HRESULT STDMETHODCALLTYPE GetDeviceRemovedReason() override { return lost ? DXGI_ERROR_DEVICE_HUNG : S_OK; }
    void STDMETHODCALLTYPE GetCopyableFootprints(const D3D12_RESOURCE_DESC*, UINT, UINT, UINT64, D3D12_PLACED_SUBRESOURCE_FOOTPRINT*, UINT*, UINT64*, UINT64*) override { complain("GetCopyableFootprints"); }
    HRESULT STDMETHODCALLTYPE CreateQueryHeap(const D3D12_QUERY_HEAP_DESC*, REFIID, void** out) override;
    HRESULT STDMETHODCALLTYPE SetStablePowerState(BOOL) override { return S_OK; } HRESULT STDMETHODCALLTYPE CreateCommandSignature(const D3D12_COMMAND_SIGNATURE_DESC*, ID3D12RootSignature*, REFIID, void**) override { return E_NOTIMPL; }
    void STDMETHODCALLTYPE GetResourceTiling(ID3D12Resource*, UINT*, D3D12_PACKED_MIP_INFO*, D3D12_TILE_SHAPE*, UINT*, UINT, D3D12_SUBRESOURCE_TILING*) override {}
    LUID STDMETHODCALLTYPE GetAdapterLuid() override { return luid; }
    HRESULT STDMETHODCALLTYPE CreatePipelineLibrary(const void*, SIZE_T, REFIID, void**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetEventOnMultipleFenceCompletion(ID3D12Fence* const*, const UINT64*, UINT, D3D12_MULTIPLE_FENCE_WAIT_FLAGS, HANDLE) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetResidencyPriority(UINT, ID3D12Pageable* const*, const D3D12_RESIDENCY_PRIORITY*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE CreatePipelineState(const D3D12_PIPELINE_STATE_STREAM_DESC*, REFIID, void** out) override;
};
template <class I> HRESULT STDMETHODCALLTYPE Child<I>::GetDevice(REFIID iid, void** out) { return dev->QueryInterface(iid, out); }
ID3D12GraphicsCommandList1* new_list(Device* d, Allocator* a);
Use use_of(D3D12_RESOURCE_STATES s, bool depth);
/* For a library that records into our list: its pictures in the layout it wants (null in, null out), then the command buffer, then the list is ours again. */
struct Picture { VkImage image; VkImageView view; VkImageSubresourceRange range; VkFormat format; uint32_t w, h; VkImageUsageFlags usage; };
Picture native_picture(ID3D12GraphicsCommandList* l, ID3D12Resource* r, bool write);
VkCommandBuffer native_begin(ID3D12GraphicsCommandList* l); void native_end(ID3D12GraphicsCommandList* l);
uint64_t latency_frame();      /* the number of the frame being sent to the card, 0: none (Reflex) */
} // namespace vk12
