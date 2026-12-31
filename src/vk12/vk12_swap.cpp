/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The window: finished pictures are drawn into pictures of ours and copied to the screen's when shown. */
#include "vk12_int.h"

namespace vk12 {
enum { FRAMES = 3 };
/* NVIDIA Reflex: the driver says when a frame may begin (sleep) and is told where each one is (marks, by its number). */
static struct Latency {
    std::mutex m; Device* dev = nullptr; VkSwapchainKHR sc = VK_NULL_HANDLE; VkSemaphore sem = VK_NULL_HANDLE; uint64_t value = 0; bool boost = false; unsigned us = 0;
    std::atomic<bool> on{ false }; std::atomic<uint64_t> sending{ 0 }, showing{ 0 }; uint64_t shown = 0;
    bool mode() { VkLatencySleepModeInfoNV i{ VK_STRUCTURE_TYPE_LATENCY_SLEEP_MODE_INFO_NV }; i.lowLatencyMode = on; i.lowLatencyBoost = on && boost; i.minimumIntervalUs = on ? us : 0; return !dev->ok(vk.SetLatencySleepModeNV(dev->d, sc, &i), "vkSetLatencySleepModeNV"); }
    void window(VkSwapchainKHR s) { std::lock_guard<std::mutex> g(m); sc = s; shown = 0; if (sc) mode(); }      /* s made for it; none: the old one goes */
} s_lat;
uint64_t latency_frame() { return s_lat.on ? s_lat.sending.load() : 0; }
struct Swap final : Obj<IDXGISwapChain3> {
    Device* dev; Queue* q; HWND wnd; DXGI_SWAP_CHAIN_DESC1 d; std::vector<Resource*> back; uint32_t cur = 0; UINT shown = 0; DXGI_COLOR_SPACE_TYPE space = DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
    VkSurfaceKHR surf = VK_NULL_HANDLE; VkSwapchainKHR sc = VK_NULL_HANDLE; std::vector<VkImage> img; std::vector<VkSemaphore> done; VkExtent2D ext{}; bool lat = false; VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR; bool hdr = false, stale = true;
    VkCommandPool pool = VK_NULL_HANDLE; struct F { VkCommandBuffer cb; VkFence fence; VkSemaphore got; } f[FRAMES]{}; uint32_t fi = 0; ULONGLONG saved = 0;
    Swap(Device* v, Queue* k, HWND w, const DXGI_SWAP_CHAIN_DESC1& s) : dev(v), q(k), wnd(w), d(s) {}
    bool is(REFIID i) override { return i == __uuidof(IDXGIObject) || i == __uuidof(IDXGIDeviceSubObject) || i == __uuidof(IDXGISwapChain) || i == __uuidof(IDXGISwapChain1) || i == __uuidof(IDXGISwapChain2); }
    bool start()
    {
        VkWin32SurfaceCreateInfoKHR ci{ VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR }; ci.hinstance = GetModuleHandleW(nullptr); ci.hwnd = wnd; VkBool32 can = VK_FALSE;
        if (dev->ok(vk.CreateWin32SurfaceKHR(g_instance, &ci, nullptr, &surf), "vkCreateWin32SurfaceKHR")) return false; vk.GetPhysicalDeviceSurfaceSupportKHR(dev->pd, dev->family, surf, &can); if (!can) { fprintf(stderr, "[vk12] this card cannot show pictures in the window\n"); return false; }
        VkCommandPoolCreateInfo pi{ VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr, VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, dev->family }; if (dev->ok(vk.CreateCommandPool(dev->d, &pi, nullptr, &pool), "vkCreateCommandPool")) return false;
        for (auto& x : f) { VkCommandBufferAllocateInfo ai{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1 }; VkFenceCreateInfo fc{ VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, nullptr, VK_FENCE_CREATE_SIGNALED_BIT }; VkSemaphoreCreateInfo s{ VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO }; if (vk.AllocateCommandBuffers(dev->d, &ai, &x.cb) || vk.CreateFence(dev->d, &fc, nullptr, &x.fence) || vk.CreateSemaphore(dev->d, &s, nullptr, &x.got)) return false; }
        return buffers();
    }
    bool buffers()
    {
        RECT r; if ((!d.Width || !d.Height) && GetClientRect(wnd, &r)) { d.Width = r.right; d.Height = r.bottom; } D3D12_RESOURCE_DESC t{}; t.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; t.Width = d.Width ? d.Width : 1; t.Height = d.Height ? d.Height : 1; t.DepthOrArraySize = t.MipLevels = 1; t.Format = d.Format; t.SampleDesc.Count = 1; t.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        for (UINT i = 0; i < d.BufferCount; i++) { Resource* b = dev->resource(t, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON, nullptr, 0); if (!b) return false; back.push_back(b); } cur = 0; stale = true; return true;
    }
    void no_latency() { if (lat) s_lat.window(VK_NULL_HANDLE); lat = false; }
    void drop() { { std::lock_guard<std::mutex> g(dev->qlock); vk.DeviceWaitIdle(dev->d); } for (auto b : back) b->Release(); back.clear(); }
    ~Swap() override { no_latency(); drop(); if (sc) vk.DestroySwapchainKHR(dev->d, sc, nullptr); for (auto s : done) vk.DestroySemaphore(dev->d, s, nullptr); for (auto& x : f) { if (x.fence) vk.DestroyFence(dev->d, x.fence, nullptr); if (x.got) vk.DestroySemaphore(dev->d, x.got, nullptr); } if (pool) vk.DestroyCommandPool(dev->d, pool, nullptr); if (surf) vk.DestroySurfaceKHR(g_instance, surf, nullptr); }
    std::vector<VkSurfaceFormatKHR> formats() { uint32_t n = 0; vk.GetPhysicalDeviceSurfaceFormatsKHR(dev->pd, surf, &n, nullptr); std::vector<VkSurfaceFormatKHR> v(n); vk.GetPhysicalDeviceSurfaceFormatsKHR(dev->pd, surf, &n, v.data()); return v; }
    bool make(VkPresentModeKHR m, bool h)
    {
        VkSurfaceCapabilitiesKHR c; if (dev->ok(vk.GetPhysicalDeviceSurfaceCapabilitiesKHR(dev->pd, surf, &c), "surface")) return false; VkExtent2D e = c.currentExtent; if (e.width == ~0u) e = { d.Width, d.Height }; if (!e.width || !e.height) return false;
        VkSurfaceFormatKHR sf{}; for (auto& x : formats()) if (h ? x.colorSpace == VK_COLOR_SPACE_HDR10_ST2084_EXT && (x.format == VK_FORMAT_A2B10G10R10_UNORM_PACK32 || x.format == VK_FORMAT_A2R10G10B10_UNORM_PACK32) : x.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR && (x.format == VK_FORMAT_B8G8R8A8_UNORM || x.format == VK_FORMAT_R8G8B8A8_UNORM)) { sf = x; break; }
        if (!sf.format) { complain("the window takes no picture format of ours"); return false; }
        no_latency(); { std::lock_guard<std::mutex> g(dev->qlock); vk.DeviceWaitIdle(dev->d); } const VkSwapchainKHR old = sc; VkSwapchainCreateInfoKHR ci{ VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR }; ci.surface = surf; ci.minImageCount = c.minImageCount > 3 ? c.minImageCount : 3; if (c.maxImageCount && ci.minImageCount > c.maxImageCount) ci.minImageCount = c.maxImageCount;
        ci.imageFormat = sf.format; ci.imageColorSpace = sf.colorSpace; ci.imageExtent = e; ci.imageArrayLayers = 1; ci.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT; ci.preTransform = c.currentTransform; ci.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR; ci.presentMode = m; ci.clipped = VK_TRUE; ci.oldSwapchain = old; sc = VK_NULL_HANDLE;
        VkSwapchainLatencyCreateInfoNV low{ VK_STRUCTURE_TYPE_SWAPCHAIN_LATENCY_CREATE_INFO_NV }; low.latencyModeEnable = VK_TRUE; const bool want_low = s_lat.on && dev->latency; if (want_low) ci.pNext = &low;
        const VkResult r = vk.CreateSwapchainKHR(dev->d, &ci, nullptr, &sc); if (old) vk.DestroySwapchainKHR(dev->d, old, nullptr); if (dev->ok(r, "vkCreateSwapchainKHR")) { sc = VK_NULL_HANDLE; return false; }
        uint32_t n = 0; vk.GetSwapchainImagesKHR(dev->d, sc, &n, nullptr); img.resize(n); vk.GetSwapchainImagesKHR(dev->d, sc, &n, img.data()); for (auto s : done) vk.DestroySemaphore(dev->d, s, nullptr); done.assign(n, VK_NULL_HANDLE); VkSemaphoreCreateInfo s{ VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO }; for (auto& x : done) vk.CreateSemaphore(dev->d, &s, nullptr, &x);
        ext = e; mode = m; hdr = h; stale = false; if (want_low) { lat = true; s_lat.window(sc); } fprintf(stderr, "[vk12] window %ux%u, %u pictures, %s%s\n", e.width, e.height, n, m == VK_PRESENT_MODE_FIFO_KHR ? "with the screen" : m == VK_PRESENT_MODE_MAILBOX_KHR ? "at once, whole pictures" : "at once", h ? ", HDR10" : ""); return true;
    }
    VkPresentModeKHR wanted(UINT interval, UINT flags)
    {
        if (interval) return VK_PRESENT_MODE_FIFO_KHR; uint32_t n = 0; vk.GetPhysicalDeviceSurfacePresentModesKHR(dev->pd, surf, &n, nullptr); std::vector<VkPresentModeKHR> v(n); vk.GetPhysicalDeviceSurfacePresentModesKHR(dev->pd, surf, &n, v.data()); auto has = [&](VkPresentModeKHR m) { return std::find(v.begin(), v.end(), m) != v.end(); };
        if (!(flags & DXGI_PRESENT_ALLOW_TEARING) && has(VK_PRESENT_MODE_MAILBOX_KHR)) return VK_PRESENT_MODE_MAILBOX_KHR; return has(VK_PRESENT_MODE_IMMEDIATE_KHR) ? VK_PRESENT_MODE_IMMEDIATE_KHR : VK_PRESENT_MODE_FIFO_KHR;
    }
    UINT last_i = ~0u, last_f = 0; VkPresentModeKHR want = VK_PRESENT_MODE_FIFO_KHR;
    /* With Reflex the title's thread uses the window's chain too: one at a time, and never while this one waits for a picture. */
    VkResult next_picture(VkSemaphore got, uint32_t* i)
    {
        if (!lat) return vk.AcquireNextImageKHR(dev->d, sc, 200000000, got, VK_NULL_HANDLE, i);
        for (const ULONGLONG from = GetTickCount64();; std::this_thread::sleep_for(std::chrono::microseconds(250))) { std::lock_guard<std::mutex> g(s_lat.m); const VkResult r = vk.AcquireNextImageKHR(dev->d, sc, 0, got, VK_NULL_HANDLE, i); if ((r != VK_NOT_READY && r != VK_TIMEOUT) || GetTickCount64() - from > 200) return r; }
    }
    void show(Resource* b)
    {
        for (int again = 0; again < 2; again++) {
            const bool h = space == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020; if ((stale || !sc || want != mode || h != hdr || (s_lat.on && !lat && dev->latency)) && !make(want, h)) return;
            F& x = f[fi]; vk.WaitForFences(dev->d, 1, &x.fence, VK_TRUE, UINT64_MAX); uint32_t i = 0; VkResult r = next_picture(x.got, &i);
            if (r == VK_ERROR_OUT_OF_DATE_KHR) { stale = true; continue; } if (r == VK_TIMEOUT || r == VK_NOT_READY) return; if (r < 0) { dev->ok(r, "vkAcquireNextImageKHR"); stale = true; return; }
            vk.ResetFences(dev->d, 1, &x.fence); fi = (fi + 1) % FRAMES; VkCommandBufferBeginInfo bi{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO }; bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT; vk.ResetCommandBuffer(x.cb, 0); vk.BeginCommandBuffer(x.cb, &bi);
            VkImageMemoryBarrier2 m[2]{}; for (auto& v : m) { v.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2; v.srcQueueFamilyIndex = v.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED; v.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }; v.dstStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT; }
            m[0].image = b->img; m[0].oldLayout = b->layout[0]; m[0].newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL; m[0].srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT; m[0].srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT; m[0].dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT; b->layout[0] = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            m[1].image = img[i]; m[1].newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; m[1].srcStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT; m[1].dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
            VkDependencyInfo di{ VK_STRUCTURE_TYPE_DEPENDENCY_INFO }; di.imageMemoryBarrierCount = 2; di.pImageMemoryBarriers = m; vk.CmdPipelineBarrier2(x.cb, &di);
            VkImageBlit bl{}; bl.srcSubresource = bl.dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }; bl.srcOffsets[1] = { (int)b->d.Width, (int)b->d.Height, 1 }; bl.dstOffsets[1] = { (int)ext.width, (int)ext.height, 1 };
            vk.CmdBlitImage(x.cb, b->img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, img[i], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bl, b->d.Width == ext.width && b->d.Height == ext.height ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
            m[1].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; m[1].newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR; m[1].srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT; m[1].dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT; m[1].dstAccessMask = 0; di.imageMemoryBarrierCount = 1; di.pImageMemoryBarriers = &m[1]; vk.CmdPipelineBarrier2(x.cb, &di); vk.EndCommandBuffer(x.cb);
            VkSemaphoreSubmitInfo w{ VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO }, s = w; w.semaphore = x.got; w.stageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT; s.semaphore = done[i]; s.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT; VkCommandBufferSubmitInfo c{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO, nullptr, x.cb, 0 };
            VkSubmitInfo2 si{ VK_STRUCTURE_TYPE_SUBMIT_INFO_2 }; si.waitSemaphoreInfoCount = 1; si.pWaitSemaphoreInfos = &w; si.commandBufferInfoCount = 1; si.pCommandBufferInfos = &c; si.signalSemaphoreInfoCount = 1; si.pSignalSemaphoreInfos = &s;
            VkPresentInfoKHR pi{ VK_STRUCTURE_TYPE_PRESENT_INFO_KHR }; pi.waitSemaphoreCount = 1; pi.pWaitSemaphores = &done[i]; pi.swapchainCount = 1; pi.pSwapchains = &sc; pi.pImageIndices = &i;
            uint64_t id = lat ? s_lat.showing.load() : 0; if (id <= s_lat.shown) id = 0; VkPresentIdKHR pid{ VK_STRUCTURE_TYPE_PRESENT_ID_KHR, nullptr, 1, &id }; VkLatencySubmissionPresentIdNV of{ VK_STRUCTURE_TYPE_LATENCY_SUBMISSION_PRESENT_ID_NV }; of.presentID = id; if (id) { s_lat.shown = id; pi.pNext = &pid; si.pNext = &of; }
            std::lock_guard<std::mutex> g(dev->qlock); if (dev->ok(vk.QueueSubmit2(dev->q, 1, &si, x.fence), "vkQueueSubmit2 (show)")) return; { std::unique_lock<std::mutex> alone(s_lat.m, std::defer_lock); if (lat) alone.lock(); r = vk.QueuePresentKHR(dev->q, &pi); } if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_SUBOPTIMAL_KHR) stale = true; else if (r < 0) dev->ok(r, "vkQueuePresentKHR"); return;
        }
    }
    HRESULT STDMETHODCALLTYPE Present(UINT interval, UINT flags) override
    {
        q->submit(VK_NULL_HANDLE, 0); if (interval != last_i || flags != last_f) { want = wanted(interval, flags); last_i = interval; last_f = flags; }
        if (!IsIconic(wnd)) for (UINT i = 0; i < (interval > 1 ? interval : 1u); i++) show(back[cur]);
        cur = (cur + 1) % d.BufferCount; shown++; const ULONGLONG now = GetTickCount64(); if (!saved) saved = now; if (now - saved > 60000) { saved = now; if (dev->made != dev->saved) std::thread([v = dev] { v->save_cache(); }).detach(); }
        return dev->lost ? DXGI_ERROR_DEVICE_REMOVED : S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetBuffer(UINT i, REFIID iid, void** out) override { return i < back.size() ? back[i]->QueryInterface(iid, out) : DXGI_ERROR_INVALID_CALL; }
    HRESULT STDMETHODCALLTYPE ResizeBuffers(UINT n, UINT w, UINT h, DXGI_FORMAT fm, UINT fl) override { q->submit(VK_NULL_HANDLE, 0); drop(); if (n) d.BufferCount = n; d.Width = w; d.Height = h; if (fm != DXGI_FORMAT_UNKNOWN) d.Format = fm; d.Flags = fl; return buffers() ? S_OK : E_OUTOFMEMORY; }
    UINT STDMETHODCALLTYPE GetCurrentBackBufferIndex() override { return cur; }
    HRESULT STDMETHODCALLTYPE CheckColorSpaceSupport(DXGI_COLOR_SPACE_TYPE c, UINT* can) override { *can = 0; if (c == DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709) *can = 1; else if (c == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020) for (auto& x : formats()) if (x.colorSpace == VK_COLOR_SPACE_HDR10_ST2084_EXT) *can = 1; return S_OK; }
    HRESULT STDMETHODCALLTYPE SetColorSpace1(DXGI_COLOR_SPACE_TYPE c) override { space = c; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetDesc1(DXGI_SWAP_CHAIN_DESC1* o) override { *o = d; return S_OK; } HRESULT STDMETHODCALLTYPE GetHwnd(HWND* h) override { *h = wnd; return S_OK; } HRESULT STDMETHODCALLTYPE GetDevice(REFIID iid, void** out) override { return dev->QueryInterface(iid, out); } HRESULT STDMETHODCALLTYPE GetLastPresentCount(UINT* n) override { *n = shown; return S_OK; }
    HRESULT STDMETHODCALLTYPE Present1(UINT i, UINT fl, const DXGI_PRESENT_PARAMETERS*) override { return Present(i, fl); }
    HRESULT STDMETHODCALLTYPE GetFullscreenState(BOOL* on, IDXGIOutput** o) override { if (on) *on = FALSE; if (o) *o = nullptr; return S_OK; }
#define NOT override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID, UINT, const void*) NOT HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID, const IUnknown*) NOT HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID, UINT*, void*) NOT HRESULT STDMETHODCALLTYPE GetParent(REFIID, void**) NOT
    HRESULT STDMETHODCALLTYPE SetFullscreenState(BOOL, IDXGIOutput*) NOT HRESULT STDMETHODCALLTYPE GetDesc(DXGI_SWAP_CHAIN_DESC*) NOT HRESULT STDMETHODCALLTYPE ResizeTarget(const DXGI_MODE_DESC*) NOT HRESULT STDMETHODCALLTYPE GetContainingOutput(IDXGIOutput**) NOT HRESULT STDMETHODCALLTYPE GetFrameStatistics(DXGI_FRAME_STATISTICS*) NOT
    HRESULT STDMETHODCALLTYPE GetFullscreenDesc(DXGI_SWAP_CHAIN_FULLSCREEN_DESC*) NOT HRESULT STDMETHODCALLTYPE GetCoreWindow(REFIID, void**) NOT BOOL STDMETHODCALLTYPE IsTemporaryMonoSupported() override { return FALSE; } HRESULT STDMETHODCALLTYPE GetRestrictToOutput(IDXGIOutput**) NOT
    HRESULT STDMETHODCALLTYPE SetBackgroundColor(const DXGI_RGBA*) NOT HRESULT STDMETHODCALLTYPE GetBackgroundColor(DXGI_RGBA*) NOT HRESULT STDMETHODCALLTYPE SetRotation(DXGI_MODE_ROTATION) NOT HRESULT STDMETHODCALLTYPE GetRotation(DXGI_MODE_ROTATION*) NOT
    HRESULT STDMETHODCALLTYPE SetSourceSize(UINT, UINT) NOT HRESULT STDMETHODCALLTYPE GetSourceSize(UINT*, UINT*) NOT HRESULT STDMETHODCALLTYPE SetMaximumFrameLatency(UINT) override { return S_OK; } HRESULT STDMETHODCALLTYPE GetMaximumFrameLatency(UINT*) NOT HANDLE STDMETHODCALLTYPE GetFrameLatencyWaitableObject() override { return nullptr; }
    HRESULT STDMETHODCALLTYPE SetMatrixTransform(const DXGI_MATRIX_3X2_F*) NOT HRESULT STDMETHODCALLTYPE GetMatrixTransform(DXGI_MATRIX_3X2_F*) NOT HRESULT STDMETHODCALLTYPE ResizeBuffers1(UINT, UINT, UINT, DXGI_FORMAT, UINT, const UINT*, IUnknown* const*) NOT
#undef NOT
};
} // namespace vk12
using namespace vk12;
static std::atomic<Device*> s_lat_dev;
extern "C" int vk12_latency_can(void) { Device* d = s_lat_dev; return d && d->latency; }
extern "C" int vk12_latency_set(int on, int boost, unsigned us)
{
    Device* d = s_lat_dev; if (!d || !d->latency) return 0; std::lock_guard<std::mutex> g(s_lat.m); s_lat.dev = d;
    if (!s_lat.sem) { VkSemaphoreTypeCreateInfo t{ VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO, nullptr, VK_SEMAPHORE_TYPE_TIMELINE, 0 }; VkSemaphoreCreateInfo ci{ VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &t }; if (d->ok(vk.CreateSemaphore(d->d, &ci, nullptr, &s_lat.sem), "vkCreateSemaphore")) return 0; }
    s_lat.boost = boost != 0; s_lat.us = us; s_lat.on = on != 0; return !s_lat.sc || s_lat.mode();      /* no window for it yet: the next picture makes one */
}
extern "C" void vk12_latency_sleep(void)
{
    uint64_t v; { std::lock_guard<std::mutex> g(s_lat.m); if (!s_lat.sc || !s_lat.on) return; v = ++s_lat.value; VkLatencySleepInfoNV i{ VK_STRUCTURE_TYPE_LATENCY_SLEEP_INFO_NV }; i.signalSemaphore = s_lat.sem; i.value = v; if (s_lat.dev->ok(vk.LatencySleepNV(s_lat.dev->d, s_lat.sc, &i), "vkLatencySleepNV")) return; }
    VkSemaphoreWaitInfo w{ VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO, nullptr, 0, 1, &s_lat.sem, &v }; vk.WaitSemaphores(s_lat.dev->d, &w, 200000000);
}
extern "C" void vk12_latency_mark(unsigned long long frame, int type)      /* the types are NVIDIA's own numbers, the same in both */
{
    if (type == VK_LATENCY_MARKER_RENDERSUBMIT_START_NV) s_lat.sending = frame; if (type == VK_LATENCY_MARKER_PRESENT_START_NV) s_lat.showing = frame;
    std::lock_guard<std::mutex> g(s_lat.m); if (!s_lat.sc) return; VkSetLatencyMarkerInfoNV i{ VK_STRUCTURE_TYPE_SET_LATENCY_MARKER_INFO_NV }; i.presentID = frame; i.marker = (VkLatencyMarkerNV)type; vk.SetLatencyMarkerNV(s_lat.dev->d, s_lat.sc, &i);
}
extern "C" unsigned vk12_latency_report(double* ms)      /* from the start of a frame to the end of its drawing: how many are known, and their sum */
{
    *ms = 0; std::lock_guard<std::mutex> g(s_lat.m); if (!s_lat.sc || !vk.GetLatencyTimingsNV) return 0; VkLatencyTimingsFrameReportNV r[64]; for (auto& x : r) x = { VK_STRUCTURE_TYPE_LATENCY_TIMINGS_FRAME_REPORT_NV };
    VkGetLatencyMarkerInfoNV i{ VK_STRUCTURE_TYPE_GET_LATENCY_MARKER_INFO_NV }; i.timingCount = 64; i.pTimings = r; vk.GetLatencyTimingsNV(s_lat.dev->d, s_lat.sc, &i); unsigned n = 0;
    for (uint32_t k = 0; k < i.timingCount && k < 64; k++) if (r[k].simStartTimeUs && r[k].gpuRenderEndTimeUs > r[k].simStartTimeUs) { *ms += (double)(r[k].gpuRenderEndTimeUs - r[k].simStartTimeUs) * 1e-3; n++; } return n;
}
extern "C" HRESULT vk12_create_swapchain(IUnknown* queue, HWND window, const DXGI_SWAP_CHAIN_DESC1* d, IDXGISwapChain1** out)
{
    *out = nullptr; Queue* q = (Queue*)queue; s_lat_dev = q->dev; Swap* s = new Swap(q->dev, q, window, *d); if (!s->start()) { s->Release(); return E_FAIL; } *out = s; return S_OK;
}
