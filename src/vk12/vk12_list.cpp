/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Commands: what a list records, the queue, fences. */
#include "vk12_int.h"

namespace vk12 {
static const VkPipelineStageFlags2 S_ALL = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, S_SH = VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
    S_Z = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT, S_C = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, S_T = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
static const VkAccessFlags2 A_C = VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, A_Z = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
    A_W = VK_ACCESS_2_MEMORY_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
Use use_of(D3D12_RESOURCE_STATES s, bool)
{
    if (s & D3D12_RESOURCE_STATE_RENDER_TARGET) return { VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, S_C, A_C };
    if (s & D3D12_RESOURCE_STATE_UNORDERED_ACCESS) return { VK_IMAGE_LAYOUT_GENERAL, S_SH, VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT };
    if (s & D3D12_RESOURCE_STATE_DEPTH_WRITE) return { VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, S_Z, A_Z };
    if (s & D3D12_RESOURCE_STATE_COPY_DEST) return { VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, S_T, VK_ACCESS_2_TRANSFER_WRITE_BIT };
    if (s & (D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE)) return { VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, S_SH, VK_ACCESS_2_SHADER_READ_BIT };
    if (s & D3D12_RESOURCE_STATE_COPY_SOURCE) return { VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, S_T, VK_ACCESS_2_TRANSFER_READ_BIT };
    if (s & D3D12_RESOURCE_STATE_DEPTH_READ) return { VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL, S_Z, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT };
    return { VK_IMAGE_LAYOUT_UNDEFINED, S_ALL, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT };      /* COMMON: whoever uses it next brings it along */
}
static const Use U_READ = { VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, S_SH, VK_ACCESS_2_SHADER_READ_BIT }, U_STORE = { VK_IMAGE_LAYOUT_GENERAL, S_SH, VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT },
    U_BOTH = { VK_IMAGE_LAYOUT_GENERAL, S_C | S_Z | S_SH, A_C | A_Z | VK_ACCESS_2_SHADER_READ_BIT },
    U_COLOR = { VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, S_C, A_C }, U_DEPTH = { VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, S_Z, A_Z }, U_FROM = { VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, S_T, VK_ACCESS_2_TRANSFER_READ_BIT }, U_TO = { VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, S_T, VK_ACCESS_2_TRANSFER_WRITE_BIT };

/* ---- what belongs to an allocator ---- */
Allocator::~Allocator()
{
    if (pool) vk.DestroyCommandPool(dev->d, pool, nullptr); for (auto p : dpools) vk.DestroyDescriptorPool(dev->d, p, nullptr);
    for (auto& c : chunks) { vk.DestroyBuffer(dev->d, c.buf, nullptr); vk.FreeMemory(dev->d, c.mem, nullptr); }
}
HRESULT STDMETHODCALLTYPE Allocator::Reset()
{
    if (dev->ok(vk.ResetCommandPool(dev->d, pool, 0), "vkResetCommandPool")) return E_FAIL;
    used = 0; chunk = at = 0; sets.clear(); for (size_t i = 0; i <= dpool && i < dpools.size(); i++) vk.ResetDescriptorPool(dev->d, dpools[i], 0); dpool = 0; return S_OK;
}
VkCommandBuffer Allocator::next()
{
    if (used == cbs.size()) { VkCommandBufferAllocateInfo ai{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1 }; VkCommandBuffer c = VK_NULL_HANDLE; if (dev->ok(vk.AllocateCommandBuffers(dev->d, &ai, &c), "vkAllocateCommandBuffers")) return c; cbs.push_back(c); }
    return cbs[used++];
}
VkDescriptorSet Allocator::set(VkDescriptorSetLayout l)
{
    for (;;) {
        if (dpool == dpools.size()) {
            const uint32_t N = 512; const VkDescriptorPoolSize s[] = { { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, N * 12 }, { VK_DESCRIPTOR_TYPE_SAMPLER, N * 12 }, { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, N * 3 }, { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, N }, { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, N } };
            VkDescriptorPoolCreateInfo ci{ VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO }; ci.maxSets = N; ci.poolSizeCount = 5; ci.pPoolSizes = s; VkDescriptorPool p; if (dev->ok(vk.CreateDescriptorPool(dev->d, &ci, nullptr, &p), "vkCreateDescriptorPool")) return VK_NULL_HANDLE; dpools.push_back(p);
        }
        VkDescriptorSetAllocateInfo ai{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, dpools[dpool], 1, &l }; VkDescriptorSet s = VK_NULL_HANDLE; if (!vk.AllocateDescriptorSets(dev->d, &ai, &s)) return s;
        if (++dpool > 4096) return VK_NULL_HANDLE;
    }
}
bool Allocator::room(uint32_t bytes, VkBuffer& b, uint32_t& off, uint8_t*& p)
{
    const size_t SIZE = 1u << 20; bytes = (bytes + 255) & ~255u;
    if (at + bytes > SIZE) { chunk++; at = 0; }
    if (chunk == chunks.size()) {
        Chunk c{}; VkBufferCreateInfo ci{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO }; ci.size = SIZE; ci.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT; if (dev->ok(vk.CreateBuffer(dev->d, &ci, nullptr, &c.buf), "vkCreateBuffer")) return false;
        VkMemoryRequirements r; vk.GetBufferMemoryRequirements(dev->d, c.buf, &r); if (!dev->memory(r, D3D12_HEAP_TYPE_UPLOAD, VK_NULL_HANDLE, c.buf, &c.mem, nullptr) || vk.BindBufferMemory(dev->d, c.buf, c.mem, 0) || vk.MapMemory(dev->d, c.mem, 0, VK_WHOLE_SIZE, 0, (void**)&c.map)) return false; chunks.push_back(c);
    }
    b = chunks[chunk].buf; off = (uint32_t)at; p = chunks[chunk].map + at; at += bytes; return true;
}

/* ---- the list ---- */
struct List final : Child<ID3D12GraphicsCommandList1> {
    VkCommandBuffer cb = VK_NULL_HANDLE; Allocator* a; bool open = false, hosted = false;
    struct Params { Pipeline* pso = nullptr; Root* root = nullptr; UINT64 table[16]{}, addr[16]{}; uint32_t c[16][64]{}; bool cdirty[16]{}; VkBuffer cbuf[16]{}; uint32_t coff[16]{}; bool dirty = true; VkDescriptorSet set = VK_NULL_HANDLE; VkPipelineLayout pl = VK_NULL_HANDLE; uint32_t dyn[16]{}; uint32_t nd = 0; } P[2];      /* 0 draws, 1 compute */
    VkPipeline bound[2]{}; Desc rt[8]{}, ds{}; uint32_t nrt = 0; bool has_ds = false; uint32_t feed = 0;      /* targets the bound shaders read, too: a bit each, 8 = the depth; they are in the general layout then */
    bool in = false; uint32_t in_n = 0; bool in_z = false; VkExtent2D area{}; bool wrote = false;
    std::vector<VkImageMemoryBarrier2> ib; VkMemoryBarrier2 mb{ VK_STRUCTURE_TYPE_MEMORY_BARRIER_2 };
    VkViewport vp{}; VkRect2D sc{}; D3D12_RECT rsc{}; bool vdirty = true, sdirty = true; float bf[4]{ 1, 1, 1, 1 }; uint32_t sref = 0; float db[2]{ 0, 1 }; VkPrimitiveTopology topo = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST; bool dyn = true;
    List(Device* d, Allocator* al) : Child(d), a(al) { begin(); }
    bool is(REFIID i) override { return Child::is(i) || i == __uuidof(ID3D12GraphicsCommandList) || i == __uuidof(ID3D12CommandList); }

    void begin()
    {
        cb = a->next(); VkCommandBufferBeginInfo bi{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO }; bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT; if (!cb || dev->ok(vk.BeginCommandBuffer(cb, &bi), "vkBeginCommandBuffer")) return; open = true;
        for (auto& p : P) p = Params(); bound[0] = bound[1] = VK_NULL_HANDLE; nrt = 0; feed = 0; has_ds = in = hosted = false; wrote = true; ib.clear(); mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER_2 }; vdirty = sdirty = dyn = true; bf[0] = bf[1] = bf[2] = bf[3] = 1; sref = 0; db[0] = 0; db[1] = 1;
        mb.srcStageMask = mb.dstStageMask = S_ALL; mb.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT; mb.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;      /* behind everything the queue did before */
        static std::atomic<bool> zeros{ false }; if (dev->none[0][0] && !zeros.exchange(true)) for (auto& row : dev->none) for (auto* r : row) { to(r, 0, r->subs, U_TO); flush(); VkClearColorValue z{}; VkImageSubresourceRange q{ VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, r->subs }; vk.CmdClearColorImage(cb, r->img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &z, 1, &q); to(r, 0, r->subs, { VK_IMAGE_LAYOUT_GENERAL, S_ALL, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT }); flush(); }
    }
    /* ---- dependencies ---- */
    void mem(VkPipelineStageFlags2 s, VkAccessFlags2 sa, VkPipelineStageFlags2 d, VkAccessFlags2 da) { mb.srcStageMask |= s; mb.srcAccessMask |= sa & A_W; mb.dstStageMask |= d; mb.dstAccessMask |= da; }
    void to(Resource* r, uint32_t first, uint32_t n, const Use& u, VkPipelineStageFlags2 s = S_ALL, VkAccessFlags2 sa = VK_ACCESS_2_MEMORY_WRITE_BIT)
    {
        for (uint32_t i = first; i < first + n && i < r->subs; i++) { if (r->layout[i] == u.layout) continue;
            const uint32_t m = r->d.MipLevels; uint32_t e = i; while (e + 1 < first + n && e + 1 < r->subs && r->layout[e + 1] == r->layout[i] && (e + 1) / m == i / m) e++;
            VkImageMemoryBarrier2 b{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2 }; b.srcStageMask = s; b.srcAccessMask = sa & A_W; b.dstStageMask = u.stage; b.dstAccessMask = u.access; b.oldLayout = r->layout[i]; b.newLayout = u.layout; b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED; b.image = r->img; b.subresourceRange = { r->f.aspect, i % m, e - i + 1, i / m, 1 };
            /* A second change of the same picture waits for the first. */
            for (auto& o : ib) if (o.image == b.image && o.subresourceRange.baseArrayLayer == b.subresourceRange.baseArrayLayer && o.subresourceRange.baseMipLevel < b.subresourceRange.baseMipLevel + b.subresourceRange.levelCount && b.subresourceRange.baseMipLevel < o.subresourceRange.baseMipLevel + o.subresourceRange.levelCount) { flush(); break; }
            ib.push_back(b); for (uint32_t k = i; k <= e; k++) r->layout[k] = u.layout; i = e; }
    }
    void end_pass() { if (in) { vk.CmdEndRendering(cb); in = false; wrote = true; } }
    void flush()
    {
        if (ib.empty() && !mb.srcStageMask) return; end_pass();
        VkDependencyInfo di{ VK_STRUCTURE_TYPE_DEPENDENCY_INFO }; di.memoryBarrierCount = mb.srcStageMask ? 1 : 0; di.pMemoryBarriers = &mb; di.imageMemoryBarrierCount = (uint32_t)ib.size(); di.pImageMemoryBarriers = ib.data(); vk.CmdPipelineBarrier2(cb, &di); ib.clear(); mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER_2 };
    }
    static uint32_t sub_of(Resource* r, uint32_t mip, uint32_t layer) { return layer * r->d.MipLevels + mip; }
    void view_to(Resource* r, const Desc& d, const Use& u) { for (uint32_t l = 0; l < d.layers; l++) to(r, sub_of(r, d.mip, d.layer + l), d.mips, u); }
    void STDMETHODCALLTYPE ResourceBarrier(UINT n, const D3D12_RESOURCE_BARRIER* b) override
    {
        for (UINT i = 0; i < n; i++) {
            if (b[i].Type == D3D12_RESOURCE_BARRIER_TYPE_UAV) { mem(S_SH, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, S_ALL, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT); continue; }
            if (b[i].Type != D3D12_RESOURCE_BARRIER_TYPE_TRANSITION) { mem(S_ALL, VK_ACCESS_2_MEMORY_WRITE_BIT, S_ALL, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT); continue; }
            const auto& t = b[i].Transition; Resource* r = (Resource*)t.pResource; const Use f = use_of(t.StateBefore, false), u = use_of(t.StateAfter, false);
            if (r->buf) { mem(f.stage, f.access, S_ALL, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT); continue; }
            const uint32_t first = t.Subresource == D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES ? 0 : t.Subresource, cnt = t.Subresource == D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES ? r->subs : 1;
            if (u.layout == VK_IMAGE_LAYOUT_UNDEFINED) mem(f.stage, f.access, u.stage, u.access); else to(r, first, cnt, u, f.stage, f.access);
        }
        P[0].dirty = P[1].dirty = true;
    }
    /* ---- drawing into ---- */
    static VkRenderingAttachmentInfo att(const Desc& d, VkImageLayout l) { VkRenderingAttachmentInfo x{ VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO }; x.imageView = d.view; x.imageLayout = l; x.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD; x.storeOp = VK_ATTACHMENT_STORE_OP_STORE; return x; }
    bool begin_pass(uint32_t n, bool z)
    {
        if (n > nrt) { complain("a draw into %u targets with %u set", n, nrt); return false; } if (z && !has_ds) z = false;
        for (uint32_t i = 0; i < n; i++) if (Resource* r = at_slot(rt[i].slot, rt[i].gen)) view_to(r, rt[i], feed >> i & 1 ? U_BOTH : U_COLOR); else { complain("a draw into a target that is gone"); return false; }
        if (z) { if (Resource* r = at_slot(ds.slot, ds.gen)) view_to(r, ds, feed >> 8 & 1 ? U_BOTH : U_DEPTH); else z = false; }
        if (in && in_n == n && in_z == z && ib.empty() && !mb.srcStageMask) return true;
        end_pass(); if (wrote) { mem(S_C | S_Z, A_C | A_Z, S_C | S_Z, A_C | A_Z); wrote = false; } flush(); wrote = false;
        VkExtent2D e{ ~0u, ~0u }; auto least = [&](const Desc& d) { if (d.w < e.width) e.width = d.w; if (d.h < e.height) e.height = d.h; }; VkRenderingAttachmentInfo c[8], za; for (uint32_t i = 0; i < n; i++) { c[i] = att(rt[i], feed >> i & 1 ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL); least(rt[i]); } if (z) { za = att(ds, feed >> 8 & 1 ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL); least(ds); }
        if (e.width == ~0u) return false;
        VkRenderingInfo ri{ VK_STRUCTURE_TYPE_RENDERING_INFO }; ri.renderArea = { { 0, 0 }, e }; ri.layerCount = 1; ri.colorAttachmentCount = n; ri.pColorAttachments = c; if (z) { ri.pDepthAttachment = &za; if (ds.fmt == VK_FORMAT_D32_SFLOAT_S8_UINT) ri.pStencilAttachment = &za; }
        vk.CmdBeginRendering(cb, &ri); in = true; in_n = n; in_z = z; if (area.width != e.width || area.height != e.height) { area = e; sdirty = true; } return true;
    }
    void clear(const Desc& d, bool depth, VkClearValue v, bool cd, bool cs, UINT n, const D3D12_RECT* q)
    {
        Resource* r = at_slot(d.slot, d.gen); if (!r) return; end_pass(); view_to(r, d, depth ? U_DEPTH : U_COLOR); if (wrote) mem(S_C | S_Z, A_C | A_Z, S_C | S_Z, A_C | A_Z); flush();
        const D3D12_RECT all{ 0, 0, (LONG)d.w, (LONG)d.h }; if (!n) { n = 1; q = &all; }
        for (UINT i = 0; i < n; i++) {
            const LONG x0 = q[i].left < 0 ? 0 : q[i].left, y0 = q[i].top < 0 ? 0 : q[i].top, x1 = q[i].right > (LONG)d.w ? (LONG)d.w : q[i].right, y1 = q[i].bottom > (LONG)d.h ? (LONG)d.h : q[i].bottom; if (x1 <= x0 || y1 <= y0) continue;
            VkRenderingInfo ri{ VK_STRUCTURE_TYPE_RENDERING_INFO }; ri.renderArea = { { x0, y0 }, { (uint32_t)(x1 - x0), (uint32_t)(y1 - y0) } }; ri.layerCount = 1; VkRenderingAttachmentInfo c = att(d, depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL), s = c; c.clearValue = s.clearValue = v;
            if (!depth || cd) c.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR; if (cs) s.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR; if (depth) { ri.pDepthAttachment = &c; if (d.fmt == VK_FORMAT_D32_SFLOAT_S8_UINT) ri.pStencilAttachment = &s; } else { ri.colorAttachmentCount = 1; ri.pColorAttachments = &c; }
            vk.CmdBeginRendering(cb, &ri); vk.CmdEndRendering(cb);
        }
        wrote = true;
    }
    void STDMETHODCALLTYPE ClearRenderTargetView(D3D12_CPU_DESCRIPTOR_HANDLE h, const FLOAT c[4], UINT n, const D3D12_RECT* q) override { VkClearValue v; memcpy(v.color.float32, c, 16); clear(*(Desc*)h.ptr, false, v, false, false, n, q); }
    void STDMETHODCALLTYPE ClearDepthStencilView(D3D12_CPU_DESCRIPTOR_HANDLE h, D3D12_CLEAR_FLAGS f, FLOAT z, UINT8 s, UINT n, const D3D12_RECT* q) override { VkClearValue v; v.depthStencil = { z, s }; clear(*(Desc*)h.ptr, true, v, f & D3D12_CLEAR_FLAG_DEPTH, f & D3D12_CLEAR_FLAG_STENCIL, n, q); }
    void STDMETHODCALLTYPE OMSetRenderTargets(UINT n, const D3D12_CPU_DESCRIPTOR_HANDLE* h, BOOL one, const D3D12_CPU_DESCRIPTOR_HANDLE* z) override
    {
        Desc t[8]{}; for (UINT i = 0; i < n && i < 8; i++) t[i] = one ? ((const Desc*)h[0].ptr)[i] : *(const Desc*)h[i].ptr; const Desc nz = z ? *(const Desc*)z->ptr : Desc{};
        bool same = n == nrt && (z != nullptr) == has_ds && (!z || nz.serial == ds.serial); for (UINT i = 0; same && i < n; i++) same = t[i].serial == rt[i].serial; if (same) return;
        end_pass(); P[0].dirty = true; memcpy(rt, t, sizeof rt); nrt = n; ds = nz; has_ds = z && nz.kind == Desc::DEPTH;
    }
    /* ---- what the shaders read ---- */
    uint32_t fed(const Pipeline* o, const Desc& d) const      /* is it one of the targets of this draw? */
    {
        auto over = [&](const Desc& t) { return t.slot == d.slot && t.gen == d.gen && t.mip >= d.mip && t.mip < d.mip + d.mips && t.layer >= d.layer && t.layer < d.layer + d.layers; };
        uint32_t f = 0; for (uint32_t i = 0; i < o->targets && i < nrt; i++) if (over(rt[i])) f |= 1u << i; if (o->depth && has_ds && over(ds)) f |= 256; return f;
    }
    bool bind(bool compute)
    {
        Params& p = P[compute]; Pipeline* o = p.pso; if (!o || !p.root) { complain("work without a pipeline"); return false; }
        bool cb_new = false; for (auto& s : o->src) if (s.from == Source::CONSTANTS && p.cdirty[s.param]) { VkBuffer b; uint32_t off; uint8_t* at; if (!a->room(256, b, off, at)) return false; memcpy(at, p.c[s.param], 256); if (b != p.cbuf[s.param]) p.dirty = true; p.cbuf[s.param] = b; p.coff[s.param] = off; p.cdirty[s.param] = false; cb_new = true; }
        if (!p.dirty && !cb_new) return true;
        if (!compute) feed = 0;
        VkDescriptorImageInfo ii[80]; VkDescriptorBufferInfo bi[16]; VkWriteDescriptorSet w[80]; uint32_t nw = 0, nb = 0, nd = 0, off[16]; uint64_t hash = 1469598103934665603ull ^ (uint64_t)o->lay->set; auto mix = [&](uint64_t v) { hash = (hash ^ v) * 1099511628211ull; hash ^= hash >> 29; };
        const uint32_t ubo = dev->props.limits.maxUniformBufferRange < 65536 ? dev->props.limits.maxUniformBufferRange : 65536;
        for (auto& s : o->src) {
            if (nw >= 80 || nd >= 16) { complain("too many things for one draw"); return false; }
            VkWriteDescriptorSet& x = w[nw]; x = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET }; x.dstBinding = s.b.binding; x.descriptorCount = 1; x.descriptorType = s.b.type; VkDescriptorImageInfo& im = ii[nw]; im = {}; nw++;
            const Desc* d = nullptr; if (s.from == Source::TABLE && p.table[s.param]) d = (const Desc*)p.table[s.param] + s.offset; else if (s.from == Source::FIXED) d = &p.root->fixed[s.param].d;
            switch (s.b.type) {
            case VK_DESCRIPTOR_TYPE_SAMPLER: if (!d || d->kind != Desc::SAMPLER) { static const D3D12_SAMPLER_DESC plain = { D3D12_FILTER_MIN_MAG_MIP_POINT, D3D12_TEXTURE_ADDRESS_MODE_CLAMP, D3D12_TEXTURE_ADDRESS_MODE_CLAMP, D3D12_TEXTURE_ADDRESS_MODE_CLAMP }; im.sampler = dev->sampler(plain); } else im.sampler = d->smp; x.pImageInfo = &im; mix((uint64_t)im.sampler); break;
            case VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE: case VK_DESCRIPTOR_TYPE_STORAGE_IMAGE: {
                const bool st = s.b.type == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE; Resource* r = d && d->kind == (st ? Desc::STORAGE : Desc::IMAGE) && d->dim == s.b.dim ? at_slot(d->slot, d->gen) : nullptr;
                if (r) { im.imageView = d->view; im.imageLayout = st ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL; const uint32_t f = st || compute ? 0 : fed(o, *d); if (f) { feed |= f; im.imageLayout = VK_IMAGE_LAYOUT_GENERAL; mix(1); } else view_to(r, *d, st ? U_STORE : U_READ); mix(d->serial); mix((uint64_t)d->view); }
                else if (dev->nulls) { im.imageView = VK_NULL_HANDLE; im.imageLayout = VK_IMAGE_LAYOUT_GENERAL; mix(2); }
                else { const int k = s.b.dim == VK_IMAGE_VIEW_TYPE_3D ? 1 : s.b.dim == VK_IMAGE_VIEW_TYPE_CUBE ? 2 : 0; Resource* z = dev->none[s.b.integer][k]; im.imageView = z->view(z->f.vk, s.b.dim, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, k == 2 ? 6 : 1, 0 | 1 << 3 | 2 << 6 | 3 << 9); im.imageLayout = VK_IMAGE_LAYOUT_GENERAL; mix((uint64_t)im.imageView); }
                x.pImageInfo = &im; break; }
            case VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC: case VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC: {
                VkDescriptorBufferInfo& q = bi[nb++]; q = { dev->none_buf->buf, 0, ubo }; off[nd] = 0; Resource* r;
                if (s.from == Source::CONSTANTS) { q = { p.cbuf[s.param], 0, 256 }; off[nd] = p.coff[s.param]; }
                else if (s.from == Source::ADDRESS && p.addr[s.param] && (r = g_slots[(p.addr[s.param] >> 36) - 1].r)) { const uint64_t at = p.addr[s.param] & 0xFFFFFFFFFull; if (s.b.type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC) { q = { r->buf, 0, ubo }; off[nd] = (uint32_t)at; } else q = { r->buf, at, r->d.Width > at ? r->d.Width - at : 4 }; }
                else if (d && d->kind == Desc::BUFFER && (r = at_slot(d->slot, d->gen))) q = { r->buf, d->off, d->size ? d->size : 4 };
                x.pBufferInfo = &q; nd++; mix((uint64_t)q.buffer); mix(q.offset); mix(q.range); break; }
            default: complain("a shader reads something of kind %d", (int)s.b.type); return false;
            }
        }
        VkDescriptorSet& set = a->sets[hash]; if (!set && nw) { if (!(set = a->set(o->lay->set))) return false; for (uint32_t i = 0; i < nw; i++) w[i].dstSet = set; vk.UpdateDescriptorSets(dev->d, nw, w, 0, nullptr); }
        p.dirty = false; if (nw && (set != p.set || p.pl != o->lay->pipe || nd != p.nd || memcmp(off, p.dyn, nd * 4))) { vk.CmdBindDescriptorSets(cb, compute ? VK_PIPELINE_BIND_POINT_COMPUTE : VK_PIPELINE_BIND_POINT_GRAPHICS, o->lay->pipe, 0, 1, &set, nd, off); p.set = set; p.pl = o->lay->pipe; p.nd = nd; memcpy(p.dyn, off, nd * 4); }
        return true;
    }
    bool ready()
    {
        if (!open || !bind(false)) return false; Pipeline* o = P[0].pso; if (o->compute || !vp.width || !vp.height || !begin_pass(o->targets, o->depth)) return false;
        if (bound[0] != o->p) vk.CmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, bound[0] = o->p);
        if (vdirty) { vk.CmdSetViewport(cb, 0, 1, &vp); vdirty = false; }
        if (sdirty) { auto in_ = [](LONG v, uint32_t top) { return v < 0 ? 0 : v > (LONG)top ? (LONG)top : v; }; const LONG x0 = in_(rsc.left, area.width), y0 = in_(rsc.top, area.height), x1 = in_(rsc.right, area.width), y1 = in_(rsc.bottom, area.height); sc = { { x0, y0 }, { x1 > x0 ? (uint32_t)(x1 - x0) : 0, y1 > y0 ? (uint32_t)(y1 - y0) : 0 } }; vk.CmdSetScissor(cb, 0, 1, &sc); sdirty = false; }
        if (dyn) { vk.CmdSetBlendConstants(cb, bf); vk.CmdSetStencilReference(cb, VK_STENCIL_FACE_FRONT_AND_BACK, sref); vk.CmdSetDepthBounds(cb, db[0], db[1]); vk.CmdSetPrimitiveTopology(cb, topo); dyn = false; }
        return true;
    }
    /* Counting visible pixels: begun inside the pass of the draw it is for, as Vulkan wants it. */
    QueryHeap* counted = nullptr; UINT counted_at = 0; bool counting = false;
    void count() { if (counted && !counting) { vk.CmdBeginQuery(cb, counted->pool, counted_at, VK_QUERY_CONTROL_PRECISE_BIT); counting = true; } }
    void STDMETHODCALLTYPE DrawInstanced(UINT v, UINT i, UINT fv, UINT fi) override { if (ready()) { count(); vk.CmdDraw(cb, v, i, fv, fi); } }
    void STDMETHODCALLTYPE DrawIndexedInstanced(UINT n, UINT i, UINT fx, INT base, UINT fi) override { if (ready()) { count(); vk.CmdDrawIndexed(cb, n, i, fx, base, fi); } }
    void STDMETHODCALLTYPE Dispatch(UINT x, UINT y, UINT z) override { if (!open || !bind(true) || !P[1].pso->compute) return; end_pass(); flush(); if (bound[1] != P[1].pso->p) vk.CmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, bound[1] = P[1].pso->p); vk.CmdDispatch(cb, x, y, z); }

    /* ---- state ---- */
    void STDMETHODCALLTYPE SetPipelineState(ID3D12PipelineState* s) override { Pipeline* p = (Pipeline*)s; Params& q = P[p->compute]; if (q.pso != p) { if (!q.pso || q.pso->lay != p->lay || q.pso->root != p->root || q.pso->targets != p->targets || q.pso->depth != p->depth) q.dirty = true; q.pso = p; } }
    void root(int k, ID3D12RootSignature* r) { if (P[k].root == (Root*)r) return; P[k].root = (Root*)r; P[k].dirty = true; memset(P[k].table, 0, sizeof P[k].table); memset(P[k].addr, 0, sizeof P[k].addr); for (bool& b : P[k].cdirty) b = true; }
    void STDMETHODCALLTYPE SetGraphicsRootSignature(ID3D12RootSignature* r) override { root(0, r); } void STDMETHODCALLTYPE SetComputeRootSignature(ID3D12RootSignature* r) override { root(1, r); }
    void table(int k, UINT i, UINT64 v) { if (i < 16) { P[k].table[i] = v; P[k].dirty = true; } } void addr(int k, UINT i, UINT64 v) { if (i < 16 && P[k].addr[i] != v) { P[k].addr[i] = v; P[k].dirty = true; } }
    void consts(int k, UINT i, UINT n, const void* v, UINT at) { if (i < 16 && at + n <= 64) { memcpy(P[k].c[i] + at, v, n * 4); P[k].cdirty[i] = true; } else complain("more than 64 root constants"); }
    void STDMETHODCALLTYPE SetDescriptorHeaps(UINT, ID3D12DescriptorHeap* const*) override {}
    void STDMETHODCALLTYPE SetGraphicsRootDescriptorTable(UINT i, D3D12_GPU_DESCRIPTOR_HANDLE h) override { table(0, i, h.ptr); } void STDMETHODCALLTYPE SetComputeRootDescriptorTable(UINT i, D3D12_GPU_DESCRIPTOR_HANDLE h) override { table(1, i, h.ptr); }
    void STDMETHODCALLTYPE SetGraphicsRoot32BitConstant(UINT i, UINT v, UINT at) override { consts(0, i, 1, &v, at); } void STDMETHODCALLTYPE SetComputeRoot32BitConstant(UINT i, UINT v, UINT at) override { consts(1, i, 1, &v, at); }
    void STDMETHODCALLTYPE SetGraphicsRoot32BitConstants(UINT i, UINT n, const void* v, UINT at) override { consts(0, i, n, v, at); } void STDMETHODCALLTYPE SetComputeRoot32BitConstants(UINT i, UINT n, const void* v, UINT at) override { consts(1, i, n, v, at); }
    void STDMETHODCALLTYPE SetGraphicsRootConstantBufferView(UINT i, D3D12_GPU_VIRTUAL_ADDRESS v) override { addr(0, i, v); } void STDMETHODCALLTYPE SetComputeRootConstantBufferView(UINT i, D3D12_GPU_VIRTUAL_ADDRESS v) override { addr(1, i, v); }
    void STDMETHODCALLTYPE SetGraphicsRootShaderResourceView(UINT i, D3D12_GPU_VIRTUAL_ADDRESS v) override { addr(0, i, v); } void STDMETHODCALLTYPE SetComputeRootShaderResourceView(UINT i, D3D12_GPU_VIRTUAL_ADDRESS v) override { addr(1, i, v); }
    void STDMETHODCALLTYPE SetGraphicsRootUnorderedAccessView(UINT i, D3D12_GPU_VIRTUAL_ADDRESS v) override { addr(0, i, v); } void STDMETHODCALLTYPE SetComputeRootUnorderedAccessView(UINT i, D3D12_GPU_VIRTUAL_ADDRESS v) override { addr(1, i, v); }
    void STDMETHODCALLTYPE RSSetViewports(UINT n, const D3D12_VIEWPORT* v) override { if (n) { vp = { v->TopLeftX, v->TopLeftY + v->Height, v->Width, -v->Height, v->MinDepth, v->MaxDepth }; vdirty = true; } }      /* up is up, as in Direct3D */
    void STDMETHODCALLTYPE RSSetScissorRects(UINT n, const D3D12_RECT* r) override { if (n) { rsc = *r; sdirty = true; } }
    void STDMETHODCALLTYPE OMSetBlendFactor(const FLOAT f[4]) override { if (f) memcpy(bf, f, 16); else bf[0] = bf[1] = bf[2] = bf[3] = 1; dyn = true; } void STDMETHODCALLTYPE OMSetStencilRef(UINT r) override { sref = r; dyn = true; } void STDMETHODCALLTYPE OMSetDepthBounds(FLOAT lo, FLOAT hi) override { db[0] = lo; db[1] = hi; dyn = true; }
    void STDMETHODCALLTYPE IASetPrimitiveTopology(D3D12_PRIMITIVE_TOPOLOGY t) override { static const VkPrimitiveTopology k[6] = { VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_PRIMITIVE_TOPOLOGY_POINT_LIST, VK_PRIMITIVE_TOPOLOGY_LINE_LIST, VK_PRIMITIVE_TOPOLOGY_LINE_STRIP, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP }; topo = k[(unsigned)t < 6 ? t : 0]; dyn = true; }
    static bool where(UINT64 va, VkBuffer& b, VkDeviceSize& off) { if (!va) return false; Resource* r = g_slots[(va >> 36) - 1].r; if (!r || !r->buf) return false; b = r->buf; off = va & 0xFFFFFFFFFull; return true; }
    void STDMETHODCALLTYPE IASetIndexBuffer(const D3D12_INDEX_BUFFER_VIEW* v) override { VkBuffer b; VkDeviceSize o; if (v && where(v->BufferLocation, b, o)) vk.CmdBindIndexBuffer(cb, b, o, v->Format == DXGI_FORMAT_R16_UINT ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32); }
    void STDMETHODCALLTYPE IASetVertexBuffers(UINT s, UINT n, const D3D12_VERTEX_BUFFER_VIEW* v) override { for (UINT i = 0; v && i < n; i++) { VkBuffer b; VkDeviceSize o, z = v[i].SizeInBytes, st = v[i].StrideInBytes; if (where(v[i].BufferLocation, b, o)) vk.CmdBindVertexBuffers2(cb, s + i, 1, &b, &o, &z, &st); } }

    /* ---- copies ---- */
    static VkExtent3D extent(Resource* r, uint32_t mip) { auto h = [&](uint32_t v) { v >>= mip; return v ? v : 1u; }; return { h((uint32_t)r->d.Width), h(r->d.Height), r->d.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D ? h(r->d.DepthOrArraySize) : 1u }; }
    static VkBufferImageCopy region(const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& f, Resource* img, uint32_t sub, VkImageAspectFlags aspect)
    {
        const Fmt q = format_of(f.Footprint.Format, false); const uint32_t m = img->d.MipLevels; VkBufferImageCopy c{}; c.bufferOffset = f.Offset; c.bufferRowLength = f.Footprint.RowPitch / q.bytes * q.block; c.bufferImageHeight = (f.Footprint.Height + q.block - 1) / q.block * q.block; c.imageSubresource = { aspect, sub % m, sub / m, 1 }; return c;
    }
    /* A picture with depth and stencil: the second half of its subresources is the stencil. */
    static VkImageAspectFlags plane(Resource* r, uint32_t& sub) { if (!(r->f.aspect & VK_IMAGE_ASPECT_DEPTH_BIT)) return VK_IMAGE_ASPECT_COLOR_BIT; if (sub >= r->subs) { sub -= r->subs; return VK_IMAGE_ASPECT_STENCIL_BIT; } return VK_IMAGE_ASPECT_DEPTH_BIT; }
    void STDMETHODCALLTYPE CopyTextureRegion(const D3D12_TEXTURE_COPY_LOCATION* d, UINT x, UINT y, UINT z, const D3D12_TEXTURE_COPY_LOCATION* s, const D3D12_BOX* b) override
    {
        if (!open) return; Resource *D = (Resource*)d->pResource, *S = (Resource*)s->pResource; end_pass();
        if (D->img && S->buf) {
            uint32_t sub = d->SubresourceIndex; const auto as = plane(D, sub); const auto& f = s->PlacedFootprint; VkBufferImageCopy c = region(f, D, sub, as); const Fmt q = format_of(f.Footprint.Format); const VkExtent3D e = extent(D, c.imageSubresource.mipLevel); const uint32_t bx = b ? b->left : 0, by = b ? b->top : 0;
            c.bufferOffset += (uint64_t)(by / q.block) * f.Footprint.RowPitch + (uint64_t)(bx / q.block) * q.bytes; c.imageOffset = { (int)x, (int)y, (int)z }; const uint32_t w = b ? b->right - b->left : f.Footprint.Width, h = b ? b->bottom - b->top : f.Footprint.Height, dp = b ? b->back - b->front : f.Footprint.Depth;
            if (x >= e.width || y >= e.height) return; c.imageExtent = { w < e.width - x ? w : e.width - x, h < e.height - y ? h : e.height - y, dp ? dp : 1 }; to(D, sub, 1, U_TO); flush(); vk.CmdCopyBufferToImage(cb, S->buf, D->img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
        } else if (D->buf && S->img) {
            uint32_t sub = s->SubresourceIndex; const auto as = plane(S, sub); const auto& f = d->PlacedFootprint; VkBufferImageCopy c = region(f, S, sub, as); const Fmt q = format_of(f.Footprint.Format); const VkExtent3D e = extent(S, c.imageSubresource.mipLevel);
            c.bufferOffset += (uint64_t)(y / q.block) * f.Footprint.RowPitch + (uint64_t)(x / q.block) * q.bytes; if (b) { c.imageOffset = { (int)b->left, (int)b->top, (int)b->front }; if (b->left >= e.width || b->top >= e.height) return; c.imageExtent = { (b->right < e.width ? b->right : e.width) - b->left, (b->bottom < e.height ? b->bottom : e.height) - b->top, b->back - b->front }; } else c.imageExtent = e;
            to(S, sub, 1, U_FROM); flush(); vk.CmdCopyImageToBuffer(cb, S->img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, D->buf, 1, &c); hosted |= D->heap_type == D3D12_HEAP_TYPE_READBACK;
        } else if (D->img && S->img) {
            uint32_t ss = s->SubresourceIndex, ds2 = d->SubresourceIndex; const auto sa = plane(S, ss), da = plane(D, ds2); VkImageCopy c{}; c.srcSubresource = { sa, ss % S->d.MipLevels, ss / S->d.MipLevels, 1 }; c.dstSubresource = { da, ds2 % D->d.MipLevels, ds2 / D->d.MipLevels, 1 }; c.dstOffset = { (int)x, (int)y, (int)z };
            const VkExtent3D e = extent(S, c.srcSubresource.mipLevel), t = extent(D, c.dstSubresource.mipLevel); if (b) { c.srcOffset = { (int)b->left, (int)b->top, (int)b->front }; if (b->left >= e.width || b->top >= e.height) return; c.extent = { (b->right < e.width ? b->right : e.width) - b->left, (b->bottom < e.height ? b->bottom : e.height) - b->top, b->back - b->front }; } else c.extent = e;
            if (x >= t.width || y >= t.height) return; if (c.extent.width > t.width - x) c.extent.width = t.width - x; if (c.extent.height > t.height - y) c.extent.height = t.height - y;
            if (S == D) { complain("a copy inside one picture"); return; } to(S, ss, 1, U_FROM); to(D, ds2, 1, U_TO); flush(); vk.CmdCopyImage(cb, S->img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, D->img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
        } else complain("CopyTextureRegion between buffers");
    }
    void STDMETHODCALLTYPE CopyResource(ID3D12Resource* d, ID3D12Resource* s) override
    {
        if (!open) return; Resource *D = (Resource*)d, *S = (Resource*)s; if (D->buf) { CopyBufferRegion(d, 0, s, 0, S->d.Width < D->d.Width ? S->d.Width : D->d.Width); return; }
        end_pass(); to(S, 0, S->subs, U_FROM); to(D, 0, D->subs, U_TO); flush(); std::vector<VkImageCopy> v; const uint32_t m = S->d.MipLevels < D->d.MipLevels ? S->d.MipLevels : D->d.MipLevels;
        for (uint32_t i = 0; i < m; i++) { VkImageCopy c{}; const uint32_t l = S->subs / S->d.MipLevels; c.srcSubresource = { S->f.aspect, i, 0, l }; c.dstSubresource = { D->f.aspect, i, 0, l }; c.extent = extent(S, i); const VkExtent3D t = extent(D, i); if (t.width < c.extent.width) c.extent.width = t.width; if (t.height < c.extent.height) c.extent.height = t.height; v.push_back(c); }
        vk.CmdCopyImage(cb, S->img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, D->img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, (uint32_t)v.size(), v.data());
    }
    void STDMETHODCALLTYPE CopyBufferRegion(ID3D12Resource* d, UINT64 at, ID3D12Resource* s, UINT64 from, UINT64 n) override { if (!open) return; end_pass(); flush(); const VkBufferCopy c{ from, at, n }; vk.CmdCopyBuffer(cb, ((Resource*)s)->buf, ((Resource*)d)->buf, 1, &c); hosted |= ((Resource*)d)->heap_type == D3D12_HEAP_TYPE_READBACK; }
    void STDMETHODCALLTYPE EndQuery(ID3D12QueryHeap* h, D3D12_QUERY_TYPE, UINT i) override { if (!open) return; if (((QueryHeap*)h)->precise) { count(); vk.CmdEndQuery(cb, ((QueryHeap*)h)->pool, i); counted = nullptr; counting = false; return; } vk.CmdWriteTimestamp2(cb, S_ALL, ((QueryHeap*)h)->pool, i); }
    void STDMETHODCALLTYPE ResolveQueryData(ID3D12QueryHeap* h, D3D12_QUERY_TYPE, UINT i, UINT n, ID3D12Resource* d, UINT64 at) override { if (!open) return; end_pass(); flush(); vk.CmdCopyQueryPoolResults(cb, ((QueryHeap*)h)->pool, i, n, ((Resource*)d)->buf, at, 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT); vk.CmdResetQueryPool(cb, ((QueryHeap*)h)->pool, i, n); hosted = true; }

    HRESULT STDMETHODCALLTYPE Close() override
    {
        if (!open) return E_FAIL; end_pass(); if (hosted) mem(S_T, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT); flush(); open = false; return dev->ok(vk.EndCommandBuffer(cb), "vkEndCommandBuffer") ? E_FAIL : S_OK;
    }
    HRESULT STDMETHODCALLTYPE Reset(ID3D12CommandAllocator* al, ID3D12PipelineState* p) override { a = (Allocator*)al; begin(); if (p) SetPipelineState(p); return open ? S_OK : E_FAIL; }
    void STDMETHODCALLTYPE ClearState(ID3D12PipelineState*) override { complain("ClearState"); }
    D3D12_COMMAND_LIST_TYPE STDMETHODCALLTYPE GetType() override { return D3D12_COMMAND_LIST_TYPE_DIRECT; }
    /* not used by the renderer */
#define NO(n) { complain(n); }
    void STDMETHODCALLTYPE CopyTiles(ID3D12Resource*, const D3D12_TILED_RESOURCE_COORDINATE*, const D3D12_TILE_REGION_SIZE*, ID3D12Resource*, UINT64, D3D12_TILE_COPY_FLAGS) override NO("CopyTiles")
    void STDMETHODCALLTYPE ResolveSubresource(ID3D12Resource*, UINT, ID3D12Resource*, UINT, DXGI_FORMAT) override NO("ResolveSubresource")
    void STDMETHODCALLTYPE ExecuteBundle(ID3D12GraphicsCommandList*) override NO("ExecuteBundle") void STDMETHODCALLTYPE SOSetTargets(UINT, UINT, const D3D12_STREAM_OUTPUT_BUFFER_VIEW*) override NO("SOSetTargets")
    void STDMETHODCALLTYPE ClearUnorderedAccessViewUint(D3D12_GPU_DESCRIPTOR_HANDLE, D3D12_CPU_DESCRIPTOR_HANDLE, ID3D12Resource*, const UINT[4], UINT, const D3D12_RECT*) override NO("ClearUnorderedAccessViewUint")
    void STDMETHODCALLTYPE ClearUnorderedAccessViewFloat(D3D12_GPU_DESCRIPTOR_HANDLE, D3D12_CPU_DESCRIPTOR_HANDLE, ID3D12Resource*, const FLOAT[4], UINT, const D3D12_RECT*) override NO("ClearUnorderedAccessViewFloat")
    void STDMETHODCALLTYPE DiscardResource(ID3D12Resource*, const D3D12_DISCARD_REGION*) override {} void STDMETHODCALLTYPE BeginQuery(ID3D12QueryHeap* h, D3D12_QUERY_TYPE, UINT i) override { counted = (QueryHeap*)h; counted_at = i; counting = false; } void STDMETHODCALLTYPE SetPredication(ID3D12Resource*, UINT64, D3D12_PREDICATION_OP) override NO("SetPredication")
    void STDMETHODCALLTYPE SetMarker(UINT, const void*, UINT) override {} void STDMETHODCALLTYPE BeginEvent(UINT, const void*, UINT) override {} void STDMETHODCALLTYPE EndEvent() override {}
    void STDMETHODCALLTYPE ExecuteIndirect(ID3D12CommandSignature*, UINT, ID3D12Resource*, UINT64, ID3D12Resource*, UINT64) override NO("ExecuteIndirect")
    void STDMETHODCALLTYPE AtomicCopyBufferUINT(ID3D12Resource*, UINT64, ID3D12Resource*, UINT64, UINT, ID3D12Resource* const*, const D3D12_SUBRESOURCE_RANGE_UINT64*) override NO("AtomicCopyBufferUINT") void STDMETHODCALLTYPE AtomicCopyBufferUINT64(ID3D12Resource*, UINT64, ID3D12Resource*, UINT64, UINT, ID3D12Resource* const*, const D3D12_SUBRESOURCE_RANGE_UINT64*) override NO("AtomicCopyBufferUINT64")
    void STDMETHODCALLTYPE SetSamplePositions(UINT, UINT, D3D12_SAMPLE_POSITION*) override {} void STDMETHODCALLTYPE ResolveSubresourceRegion(ID3D12Resource*, UINT, UINT, UINT, ID3D12Resource*, UINT, D3D12_RECT*, DXGI_FORMAT, D3D12_RESOLVE_MODE) override NO("ResolveSubresourceRegion")
    void STDMETHODCALLTYPE SetViewInstanceMask(UINT) override {}
#undef NO
};
ID3D12GraphicsCommandList1* new_list(Device* d, Allocator* a) { return new List(d, a); }

/* ---- a library's turn in our list ---- */
Picture native_picture(ID3D12GraphicsCommandList* l, ID3D12Resource* p, bool write)
{
    Picture o{}; Resource* r = (Resource*)p; if (!r || !r->img) return o; ((List*)l)->to(r, 0, r->subs, write ? U_STORE : U_READ); VkImageCreateInfo ci; Fmt f; r->dev->image_info(r->d, ci, f);
    const VkImageAspectFlags a = f.aspect & VK_IMAGE_ASPECT_DEPTH_BIT ? VK_IMAGE_ASPECT_DEPTH_BIT : f.aspect;
    o = { r->img, r->view(f.vk, VK_IMAGE_VIEW_TYPE_2D, a, 0, 1, 0, 1, 0 | 1 << 3 | 2 << 6 | 3 << 9), { a, 0, 1, 0, 1 }, f.vk, (uint32_t)r->d.Width, r->d.Height, ci.usage }; return o;
}
VkCommandBuffer native_begin(ID3D12GraphicsCommandList* p) { List* l = (List*)p; l->end_pass(); l->flush(); return l->cb; }
void native_end(ID3D12GraphicsCommandList* p)      /* what was bound is gone, what was written is there for all */
{
    List* l = (List*)p; for (auto& q : l->P) { q.set = VK_NULL_HANDLE; q.pl = VK_NULL_HANDLE; q.dirty = true; } l->bound[0] = l->bound[1] = VK_NULL_HANDLE; l->vdirty = l->sdirty = l->dyn = l->wrote = true;
    l->mem(S_ALL, VK_ACCESS_2_MEMORY_WRITE_BIT, S_ALL, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
}

/* ---- queue and fences ---- */
void STDMETHODCALLTYPE Queue::ExecuteCommandLists(UINT n, ID3D12CommandList* const* l) { std::lock_guard<std::mutex> g(m); for (UINT i = 0; i < n; i++) waiting.push_back(((List*)l[i])->cb); }
HRESULT Queue::submit(VkSemaphore sem, uint64_t value)
{
    std::lock_guard<std::mutex> g(m); std::vector<VkCommandBufferSubmitInfo> c; for (auto b : waiting) c.push_back({ VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO, nullptr, b, 0 }); waiting.clear(); if (c.empty() && !sem) return S_OK;
    VkSemaphoreSubmitInfo s{ VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO }; s.semaphore = sem; s.value = value; s.stageMask = S_ALL; VkSubmitInfo2 si{ VK_STRUCTURE_TYPE_SUBMIT_INFO_2 }; si.commandBufferInfoCount = (uint32_t)c.size(); si.pCommandBufferInfos = c.data(); si.signalSemaphoreInfoCount = sem ? 1 : 0; si.pSignalSemaphoreInfos = &s;
    VkLatencySubmissionPresentIdNV of{ VK_STRUCTURE_TYPE_LATENCY_SUBMISSION_PRESENT_ID_NV }; of.presentID = latency_frame(); if (of.presentID) si.pNext = &of;
    std::lock_guard<std::mutex> q(dev->qlock); return dev->ok(vk.QueueSubmit2(dev->q, 1, &si, VK_NULL_HANDLE), "vkQueueSubmit2") ? DXGI_ERROR_DEVICE_REMOVED : S_OK;
}
HRESULT STDMETHODCALLTYPE Queue::GetTimestampFrequency(UINT64* f) { *f = (UINT64)(1e9 / (double)dev->props.limits.timestampPeriod); return S_OK; }
Fence::~Fence() { if (th.joinable()) { { std::lock_guard<std::mutex> g(m); stop = true; } cv.notify_all(); th.join(); } if (sem) vk.DestroySemaphore(dev->d, sem, nullptr); }
UINT64 STDMETHODCALLTYPE Fence::GetCompletedValue() { uint64_t v = 0; return dev->ok(vk.GetSemaphoreCounterValue(dev->d, sem, &v), "vkGetSemaphoreCounterValue") || dev->lost ? UINT64_MAX : v; }
HRESULT STDMETHODCALLTYPE Fence::Signal(UINT64 v) { VkSemaphoreSignalInfo s{ VK_STRUCTURE_TYPE_SEMAPHORE_SIGNAL_INFO, nullptr, sem, v }; return dev->ok(vk.SignalSemaphore(dev->d, &s), "vkSignalSemaphore") ? E_FAIL : S_OK; }
HRESULT STDMETHODCALLTYPE Fence::SetEventOnCompletion(UINT64 v, HANDLE e)
{
    if (!e) { VkSemaphoreWaitInfo w{ VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO, nullptr, 0, 1, &sem, &v }; return dev->ok(vk.WaitSemaphores(dev->d, &w, UINT64_MAX), "vkWaitSemaphores") ? E_FAIL : S_OK; }
    if (GetCompletedValue() >= v) { SetEvent(e); return S_OK; }
    { std::lock_guard<std::mutex> g(m); waits.insert({ v, e }); if (!th.joinable()) th = std::thread([this] { run(); }); } cv.notify_one(); return S_OK;
}
void Fence::run()      /* sets the events; the smallest value comes first */
{
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST); std::unique_lock<std::mutex> g(m);
    for (;;) {
        cv.wait(g, [&] { return stop || !waits.empty(); }); if (stop) return; const uint64_t v = waits.begin()->first; g.unlock();
        VkSemaphoreWaitInfo w{ VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO, nullptr, 0, 1, &sem, &v }; const VkResult r = vk.WaitSemaphores(dev->d, &w, 20000000); if (r < 0) dev->ok(r, "vkWaitSemaphores"); const uint64_t done = GetCompletedValue(); g.lock();
        while (!waits.empty() && waits.begin()->first <= done) { SetEvent(waits.begin()->second); waits.erase(waits.begin()); }
    }
}
HRESULT STDMETHODCALLTYPE Device::CreateCommandQueue(const D3D12_COMMAND_QUEUE_DESC*, REFIID, void** out) { *out = new Queue(this); return S_OK; }
HRESULT STDMETHODCALLTYPE Device::CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE, REFIID, void** out)
{
    *out = nullptr; Allocator* o = new Allocator(this); VkCommandPoolCreateInfo ci{ VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr, VK_COMMAND_POOL_CREATE_TRANSIENT_BIT, family }; if (ok(vk.CreateCommandPool(d, &ci, nullptr, &o->pool), "vkCreateCommandPool")) { o->Release(); return E_FAIL; } *out = o; return S_OK;
}
HRESULT STDMETHODCALLTYPE Device::CreateCommandList(UINT, D3D12_COMMAND_LIST_TYPE, ID3D12CommandAllocator* a, ID3D12PipelineState*, REFIID, void** out) { *out = new_list(this, (Allocator*)a); return S_OK; }
HRESULT STDMETHODCALLTYPE Device::CreateFence(UINT64 v, D3D12_FENCE_FLAGS, REFIID, void** out)
{
    *out = nullptr; Fence* o = new Fence(this); VkSemaphoreTypeCreateInfo t{ VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO, nullptr, VK_SEMAPHORE_TYPE_TIMELINE, v }; VkSemaphoreCreateInfo ci{ VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &t }; if (ok(vk.CreateSemaphore(d, &ci, nullptr, &o->sem), "vkCreateSemaphore")) { o->Release(); return E_FAIL; } *out = o; return S_OK;
}
} // namespace vk12
