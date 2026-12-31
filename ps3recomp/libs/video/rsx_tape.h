/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
#ifndef RSX_TAPE_H
#define RSX_TAPE_H
/* The replay's two ends on the card. Included once, by rsx_live_draw.c, after rsx_overlay.h.
 *
 * Recording: rsx_live_draw_tape(want, got). Before a finished frame is shown (and before the host's displays are laid over
 * it) `want` says whether it is to be kept and how large; a compute shader turns it into NV12 (BT.709, 16..235) and the
 * bytes are read back. ld_flush(PRESENT) waits for the card, so they are there right after it: `got` runs on the presenting
 * thread and must only take the slot; another thread reads it and gives it back with rsx_live_draw_tape_free.
 *
 * Playing: a film picture (NV12, rsx_live_draw_screen_set) over the whole window, black where the shapes differ, and a panel
 * (RGBA, colour times alpha) at the bottom in the middle, which can also stand alone. Both are handed over by a thread of the host. */
#define TAPE_SLOTS 6
static struct {
    rsx_tape_want_fn want; rsx_tape_got_fn got;
    int state;                                   /* 0 not made, 1 made, -1 not possible */
    ID3D12RootSignature* rs; ID3D12PipelineState* pso; ID3D12DescriptorHeap* heap;
    ID3D12Resource *copy, *bytes, *back[TAPE_SLOTS]; u8* map[TAPE_SLOTS]; volatile LONG busy[TAPE_SLOTS];
    u32 cw, ch, w, h; int slot; long long stamp; u32 lost;
} s_tp;
static struct {
    SRWLOCK lock; volatile LONG on, state;       /* on: bit 0 the film, bit 1 the panel */
    u8* px[2]; u32 cap[2], w[2], h[2], serial[2], shown[2], tw[2], th[2];      /* 0 film, 1 panel */
    ID3D12RootSignature* rs; ID3D12PipelineState* pso[2]; ID3D12DescriptorHeap* heap;      /* views: 0 luma, 1 chroma, 2 panel */
    ID3D12Resource *tex[3], *up[3]; u8* map[3];
} s_sc = { .lock = SRWLOCK_INIT };

void rsx_live_draw_tape(rsx_tape_want_fn want, rsx_tape_got_fn got) { s_tp.got = got; s_tp.want = want; }
void rsx_live_draw_tape_free(int slot) { if (slot >= 0 && slot < TAPE_SLOTS) InterlockedExchange(&s_tp.busy[slot], 0); }

static ID3D12RootSignature* tp_root(u32 constants, u32 views, u32 uavs)
{
    ID3DBlob *sig = NULL, *err = NULL; ID3D12RootSignature* rs = NULL;
    D3D12_DESCRIPTOR_RANGE r[2] = {0};
    r[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV; r[0].NumDescriptors = views;
    r[1].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV; r[1].NumDescriptors = uavs; r[1].OffsetInDescriptorsFromTableStart = views;
    D3D12_ROOT_PARAMETER p[2] = {0};
    p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; p[0].Constants.Num32BitValues = constants;
    p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; p[1].DescriptorTable.NumDescriptorRanges = uavs ? 2u : 1u; p[1].DescriptorTable.pDescriptorRanges = r;
    D3D12_STATIC_SAMPLER_DESC s = {0}; s.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT; s.AddressU = s.AddressV = s.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP; s.MaxLOD = D3D12_FLOAT32_MAX;
    D3D12_ROOT_SIGNATURE_DESC d = {0}; d.NumParameters = 2; d.pParameters = p; d.NumStaticSamplers = 1; d.pStaticSamplers = &s;
    if (SUCCEEDED(D3D12SerializeRootSignature(&d, D3D_ROOT_SIGNATURE_VERSION_1, &sig, &err)))
        g.dev->lpVtbl->CreateRootSignature(g.dev, 0, sig->lpVtbl->GetBufferPointer(sig), sig->lpVtbl->GetBufferSize(sig), &IID_ID3D12RootSignature, (void**)&rs);
    if (sig) sig->lpVtbl->Release(sig); if (err) err->lpVtbl->Release(err);
    return rs;
}
static ID3DBlob* tp_compile(const char* text, const char* entry, const char* model)
{
    ID3DBlob *b = NULL, *err = NULL;
    if (FAILED(D3DCompile(text, strlen(text), "tape", NULL, NULL, entry, model, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &b, &err)))
        fprintf(stderr, "[tape] %s: %s\n", entry, err ? (const char*)err->lpVtbl->GetBufferPointer(err) : "?");
    if (err) err->lpVtbl->Release(err);
    return b;
}
static ID3D12DescriptorHeap* tp_heap(u32 n)
{
    ID3D12DescriptorHeap* h = NULL; D3D12_DESCRIPTOR_HEAP_DESC d = {0};
    d.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV; d.NumDescriptors = n; d.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    g.dev->lpVtbl->CreateDescriptorHeap(g.dev, &d, &IID_ID3D12DescriptorHeap, (void**)&h); return h;
}
static ID3D12Resource* tp_resource(D3D12_HEAP_TYPE heap, DXGI_FORMAT f, u64 w, u32 h, D3D12_RESOURCE_STATES st, D3D12_RESOURCE_FLAGS flags)
{
    ID3D12Resource* r = NULL; D3D12_HEAP_PROPERTIES hp = {0}; hp.Type = heap;
    D3D12_RESOURCE_DESC d = {0}; const int buffer = f == DXGI_FORMAT_UNKNOWN;
    d.Dimension = buffer ? D3D12_RESOURCE_DIMENSION_BUFFER : D3D12_RESOURCE_DIMENSION_TEXTURE2D; d.Width = w; d.Height = h; d.DepthOrArraySize = 1; d.MipLevels = 1;
    d.Format = f; d.SampleDesc.Count = 1; d.Layout = buffer ? D3D12_TEXTURE_LAYOUT_ROW_MAJOR : D3D12_TEXTURE_LAYOUT_UNKNOWN; d.Flags = flags;
    g.dev->lpVtbl->CreateCommittedResource(g.dev, &hp, D3D12_HEAP_FLAG_NONE, &d, st, NULL, &IID_ID3D12Resource, (void**)&r); return r;
}
static D3D12_CPU_DESCRIPTOR_HANDLE tp_view(ID3D12DescriptorHeap* h, u32 i)
{
    D3D12_CPU_DESCRIPTOR_HANDLE c; h->lpVtbl->GetCPUDescriptorHandleForHeapStart(h, &c);
    c.ptr += (SIZE_T)i * g.dev->lpVtbl->GetDescriptorHandleIncrementSize(g.dev, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV); return c;
}

/* ---- recording ---- */
static int tp_prepare(void)
{
    static const char text[] =
        "Texture2D<float4> t : register(t0); RWByteAddressBuffer o : register(u0); SamplerState s : register(s0);\n"
        "cbuffer C : register(b0) { uint2 size; float2 one; };\n"
        "float3 at(uint2 p) { return t.SampleLevel(s, (float2(p) + .5) * one, 0).rgb; }\n"
        "uint luma(float3 c) { return (uint)(16.5 + 219 * dot(saturate(c), float3(.2126, .7152, .0722))); }\n"
        "[numthreads(8, 8, 1)] void cs(uint3 id : SV_DispatchThreadID) {\n"      /* one id: 4 x 2 pixels */
        "  uint2 p = id.xy * uint2(4, 2); if (p.x >= size.x || p.y >= size.y) return;\n"
        "  uint uv = 0; uint y[2] = { 0, 0 };\n"
        "  for (uint b = 0; b < 2; b++) { float3 sum = 0;\n"
        "    for (uint j = 0; j < 2; j++) for (uint i = 0; i < 2; i++) { float3 c = at(p + uint2(b * 2 + i, j)); y[j] |= luma(c) << (8 * (b * 2 + i)); sum += c * .25; }\n"
        "    sum = saturate(sum); float l = dot(sum, float3(.2126, .7152, .0722));\n"
        "    uv |= ((uint)(128.5 + 224 * (sum.b - l) / 1.8556) | (uint)(128.5 + 224 * (sum.r - l) / 1.5748) << 8) << (16 * b); }\n"
        "  o.Store(p.y * size.x + p.x, y[0]); o.Store((p.y + 1) * size.x + p.x, y[1]); o.Store(size.x * size.y + p.y / 2 * size.x + p.x, uv); }\n";
    ID3DBlob* cs = tp_compile(text, "cs", "cs_5_0"); if (!cs) return 0;
    s_tp.rs = tp_root(4, 1, 1); s_tp.heap = tp_heap(2);
    if (s_tp.rs) {
        D3D12_COMPUTE_PIPELINE_STATE_DESC d = {0}; d.pRootSignature = s_tp.rs; d.CS.pShaderBytecode = cs->lpVtbl->GetBufferPointer(cs); d.CS.BytecodeLength = cs->lpVtbl->GetBufferSize(cs);
        g.dev->lpVtbl->CreateComputePipelineState(g.dev, &d, &IID_ID3D12PipelineState, (void**)&s_tp.pso);
    }
    cs->lpVtbl->Release(cs); return s_tp.rs && s_tp.heap && s_tp.pso;
}
/* The card is idle here (ld_idle; a frame that was taken is waited for). The slots keep their size while one is being read. */
static int tp_size(u32 w, u32 h)
{
    ld_idle();
    if (s_tp.copy && (s_tp.cw != s_out_w || s_tp.ch != s_out_h)) { s_tp.copy->lpVtbl->Release(s_tp.copy); s_tp.copy = NULL; }
    if (!s_tp.copy) {
        s_tp.copy = tp_resource(D3D12_HEAP_TYPE_DEFAULT, DXGI_FORMAT_R8G8B8A8_UNORM, s_out_w, s_out_h, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE); if (!s_tp.copy) return 0;
        s_tp.cw = s_out_w; s_tp.ch = s_out_h; g.dev->lpVtbl->CreateShaderResourceView(g.dev, s_tp.copy, NULL, tp_view(s_tp.heap, 0));
    }
    if (s_tp.w == w && s_tp.h == h && s_tp.bytes) return 1;
    for (int i = 0; i < TAPE_SLOTS; i++) if (s_tp.busy[i]) return 0;
    if (s_tp.bytes) { s_tp.bytes->lpVtbl->Release(s_tp.bytes); s_tp.bytes = NULL; }
    const u32 size = w * h * 3u / 2u; int ok = 1;
    for (int i = 0; i < TAPE_SLOTS; i++) {
        if (s_tp.back[i]) s_tp.back[i]->lpVtbl->Release(s_tp.back[i]);
        s_tp.back[i] = tp_resource(D3D12_HEAP_TYPE_READBACK, DXGI_FORMAT_UNKNOWN, size, 1, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE);
        ok = ok && s_tp.back[i] && SUCCEEDED(s_tp.back[i]->lpVtbl->Map(s_tp.back[i], 0, NULL, (void**)&s_tp.map[i]));
    }
    s_tp.bytes = tp_resource(D3D12_HEAP_TYPE_DEFAULT, DXGI_FORMAT_UNKNOWN, size, 1, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    if (!ok || !s_tp.bytes) return 0;
    D3D12_UNORDERED_ACCESS_VIEW_DESC u = {0}; u.ViewDimension = D3D12_UAV_DIMENSION_BUFFER; u.Format = DXGI_FORMAT_R32_TYPELESS; u.Buffer.NumElements = size / 4u; u.Buffer.Flags = D3D12_BUFFER_UAV_FLAG_RAW;
    g.dev->lpVtbl->CreateUnorderedAccessView(g.dev, s_tp.bytes, NULL, &u, tp_view(s_tp.heap, 1));
    s_tp.w = w; s_tp.h = h; return 1;
}
/* The frame in back buffer bbi (PRESENT state) onto the list. */
static void tape_take(u32 bbi)
{
    s_tp.slot = -1; if (!s_tp.want || s_tp.state < 0) return;
    u32 w = 0, h = 0; long long stamp = 0; if (!s_tp.want(s_out_w, s_out_h, &w, &h, &stamp)) return;
    if (!s_tp.state) { s_tp.state = tp_prepare() ? 1 : -1; if (s_tp.state < 0) { fprintf(stderr, "[tape] this card cannot record\n"); return; } }
    int k = 0; while (k < TAPE_SLOTS && s_tp.busy[k]) k++;
    if (k == TAPE_SLOTS || !w || !h || w % 16u || h % 2u || !tp_size(w, h)) { if (!(s_tp.lost++ & 255u)) fprintf(stderr, "[tape] a frame was left out (%u so far)\n", s_tp.lost); return; }
    ld_barrier(g.backbuf[bbi], D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_SOURCE);
    g.list->lpVtbl->CopyResource(g.list, s_tp.copy, g.backbuf[bbi]);
    ld_barrier(g.backbuf[bbi], D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_PRESENT);
    ld_barrier(s_tp.copy, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    ld_barrier(s_tp.bytes, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    D3D12_GPU_DESCRIPTOR_HANDLE t; s_tp.heap->lpVtbl->GetGPUDescriptorHandleForHeapStart(s_tp.heap, &t);
    struct { u32 w, h; float x, y; } c = { w, h, 1.0f / (float)w, 1.0f / (float)h };
    g.list->lpVtbl->SetDescriptorHeaps(g.list, 1, &s_tp.heap);
    g.list->lpVtbl->SetComputeRootSignature(g.list, s_tp.rs); g.list->lpVtbl->SetPipelineState(g.list, s_tp.pso); g_ld_list_epoch++;
    g.list->lpVtbl->SetComputeRoot32BitConstants(g.list, 0, 4, &c, 0); g.list->lpVtbl->SetComputeRootDescriptorTable(g.list, 1, t);
    g.list->lpVtbl->Dispatch(g.list, (w / 4u + 7u) / 8u, (h / 2u + 7u) / 8u, 1);
    ld_barrier(s_tp.bytes, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    g.list->lpVtbl->CopyBufferRegion(g.list, s_tp.back[k], 0, s_tp.bytes, 0, (u64)w * h * 3u / 2u);
    ld_barrier(s_tp.bytes, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
    ld_barrier(s_tp.copy, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
    s_tp.slot = k; s_tp.stamp = stamp;
}
/* Right after the flush that waited for it. */
static void tape_give(void)
{
    if (s_tp.slot < 0 || !g.ready) return;
    const int k = s_tp.slot; s_tp.slot = -1; InterlockedExchange(&s_tp.busy[k], 1);
    s_tp.got(k, s_tp.map[k], s_tp.w, s_tp.h, s_tp.stamp);
}

/* ---- playing ---- */
static int sc_prepare(void)
{
    static const char text[] =
        "Texture2D<float> l : register(t0); Texture2D<float2> c : register(t1); Texture2D<float4> p : register(t2); SamplerState s : register(s0);\n"
        "cbuffer C : register(b0) { float2 at, size; };\n"
        "float4 vs(uint i : SV_VertexID) : SV_Position { float2 q = float2((i << 1) & 2, i & 2); return float4(q * float2(2, -2) + float2(-1, 1), 0, 1); }\n"
        "float4 film(float4 v : SV_Position) : SV_Target { float2 q = (v.xy - at) / size; if (any(q < 0) || any(q > 1)) return float4(0, 0, 0, 1);\n"
        "  float y = (l.SampleLevel(s, q, 0) * 255 - 16) / 219; float2 u = (c.SampleLevel(s, q, 0) * 255 - 128) / 224;\n"
        "  return float4(saturate(float3(y + 1.5748 * u.y, y - .1873 * u.x - .4681 * u.y, y + 1.8556 * u.x)), 1); }\n"
        "float4 panel(float4 v : SV_Position) : SV_Target { return p.Load(int3(int2(v.xy - at), 0)); }\n";
    ID3DBlob *vs = tp_compile(text, "vs", "vs_5_0"), *ps[2] = { tp_compile(text, "film", "ps_5_0"), tp_compile(text, "panel", "ps_5_0") }; int ok = vs && ps[0] && ps[1];
    s_sc.rs = tp_root(4, 3, 0); s_sc.heap = tp_heap(3); ok = ok && s_sc.rs && s_sc.heap;
    for (int i = 0; ok && i < 2; i++) {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC d = {0}; d.pRootSignature = s_sc.rs;
        d.VS.pShaderBytecode = vs->lpVtbl->GetBufferPointer(vs); d.VS.BytecodeLength = vs->lpVtbl->GetBufferSize(vs);
        d.PS.pShaderBytecode = ps[i]->lpVtbl->GetBufferPointer(ps[i]); d.PS.BytecodeLength = ps[i]->lpVtbl->GetBufferSize(ps[i]);
        D3D12_RENDER_TARGET_BLEND_DESC* b = &d.BlendState.RenderTarget[0]; b->BlendEnable = i;
        b->SrcBlend = b->SrcBlendAlpha = D3D12_BLEND_ONE; b->DestBlend = b->DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA; b->BlendOp = b->BlendOpAlpha = D3D12_BLEND_OP_ADD; b->RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        d.SampleMask = 0xFFFFFFFFu; d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID; d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE; d.NumRenderTargets = 1; d.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM; d.SampleDesc.Count = 1;
        ok = SUCCEEDED(g.dev->lpVtbl->CreateGraphicsPipelineState(g.dev, &d, &IID_ID3D12PipelineState, (void**)&s_sc.pso[i]));
    }
    const DXGI_FORMAT f[3] = { DXGI_FORMAT_R8_UNORM, DXGI_FORMAT_R8G8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM };      /* a table needs all three views */
    for (u32 i = 0; ok && i < 3; i++) { D3D12_SHADER_RESOURCE_VIEW_DESC v = {0}; v.Format = f[i]; v.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D; v.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; v.Texture2D.MipLevels = 1;
        g.dev->lpVtbl->CreateShaderResourceView(g.dev, NULL, &v, tp_view(s_sc.heap, i)); }
    if (vs) vs->lpVtbl->Release(vs);
    for (int i = 0; i < 2; i++) if (ps[i]) ps[i]->lpVtbl->Release(ps[i]);
    return ok;
}
static int sc_set(int k, const u8* px, u32 w, u32 h, u32 pitch)
{
    if (!g.ready || s_sc.state < 0 || !w || !h || w > 4096u || h > 2304u || (!k && (w & 1u || h & 1u))) return 0;
    if (!s_sc.state) { const int ok = sc_prepare(); InterlockedExchange(&s_sc.state, ok ? 1 : -1); if (!ok) return 0; }
    const u32 row = k ? w * 4u : w, rows = k ? h : h * 3u / 2u;
    AcquireSRWLockExclusive(&s_sc.lock);
    if (row * rows > s_sc.cap[k]) { u8* n = (u8*)realloc(s_sc.px[k], row * rows); if (n) { s_sc.px[k] = n; s_sc.cap[k] = row * rows; } }
    const int ok = row * rows <= s_sc.cap[k];
    if (ok) { for (u32 y = 0; y < rows; y++) memcpy(s_sc.px[k] + (size_t)y * row, px + (size_t)y * pitch, row); s_sc.w[k] = w; s_sc.h[k] = h; s_sc.serial[k]++; }
    ReleaseSRWLockExclusive(&s_sc.lock); return ok;
}
int  rsx_live_draw_screen_set(const u8* nv12, u32 w, u32 h, u32 pitch) { return sc_set(0, nv12, w, h, pitch); }
int  rsx_live_draw_panel_set(const u8* rgba, u32 w, u32 h) { return sc_set(1, rgba, w, h, w * 4u); }
void rsx_live_draw_screen_on(int film, int panel) { InterlockedExchange(&s_sc.on, (film ? 1 : 0) | (panel ? 2 : 0) | (panel == 2 ? 4 : 0)); }

static int sc_plane(u32 i, DXGI_FORMAT f, u32 w, u32 h, u32 bpp, const u8* px, int fresh)      /* one texture, made again when the size changes */
{
    const u32 pitch = (w * bpp + 255u) & ~255u;
    ld_idle();
    if (fresh) {
        if (s_sc.tex[i]) s_sc.tex[i]->lpVtbl->Release(s_sc.tex[i]);
        if (s_sc.up[i]) s_sc.up[i]->lpVtbl->Release(s_sc.up[i]);
        s_sc.tex[i] = tp_resource(D3D12_HEAP_TYPE_DEFAULT, f, w, h, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_FLAG_NONE);
        s_sc.up[i] = tp_resource(D3D12_HEAP_TYPE_UPLOAD, DXGI_FORMAT_UNKNOWN, (u64)pitch * h, 1, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE);
        const D3D12_RANGE none = {0}; if (!s_sc.tex[i] || !s_sc.up[i] || FAILED(s_sc.up[i]->lpVtbl->Map(s_sc.up[i], 0, &none, (void**)&s_sc.map[i]))) return 0;
        g.dev->lpVtbl->CreateShaderResourceView(g.dev, s_sc.tex[i], NULL, tp_view(s_sc.heap, i));
    }
    for (u32 y = 0; y < h; y++) memcpy(s_sc.map[i] + (size_t)y * pitch, px + (size_t)y * w * bpp, w * bpp);
    ld_barrier(s_sc.tex[i], D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
    D3D12_TEXTURE_COPY_LOCATION dst = {0}, src = {0}; dst.pResource = s_sc.tex[i]; dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    src.pResource = s_sc.up[i]; src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    D3D12_SUBRESOURCE_FOOTPRINT* fp = &src.PlacedFootprint.Footprint; fp->Format = f; fp->Width = w; fp->Height = h; fp->Depth = 1; fp->RowPitch = pitch;
    g.list->lpVtbl->CopyTextureRegion(g.list, &dst, 0, 0, 0, &src, NULL);
    ld_barrier(s_sc.tex[i], D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE); return 1;
}
/* Over the finished back buffer, which is in PRESENT state. */
static void ld_draw_screen(u32 bbi)
{
    const LONG on = s_sc.on; if (!on || s_sc.state <= 0) return;
    int have[2] = { 0, 0 };
    AcquireSRWLockExclusive(&s_sc.lock);
    for (int k = 0; k < 2; k++) {
        if (!(on >> k & 1) || !s_sc.serial[k]) continue;
        const u32 w = s_sc.w[k], h = s_sc.h[k]; have[k] = 1; if (s_sc.serial[k] == s_sc.shown[k]) continue;
        const int fresh = w != s_sc.tw[k] || h != s_sc.th[k];
        have[k] = k ? sc_plane(2, DXGI_FORMAT_R8G8B8A8_UNORM, w, h, 4, s_sc.px[1], fresh)
                    : sc_plane(0, DXGI_FORMAT_R8_UNORM, w, h, 1, s_sc.px[0], fresh) && sc_plane(1, DXGI_FORMAT_R8G8_UNORM, w / 2u, h / 2u, 2, s_sc.px[0] + (size_t)w * h, fresh);
        s_sc.tw[k] = have[k] ? w : 0; s_sc.th[k] = have[k] ? h : 0; s_sc.shown[k] = have[k] ? s_sc.serial[k] : 0;
    }
    ReleaseSRWLockExclusive(&s_sc.lock);
    if (!have[0] && !have[1]) return;
    ld_barrier(g.backbuf[bbi], D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
    D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtv_handle(bbi); D3D12_GPU_DESCRIPTOR_HANDLE t; s_sc.heap->lpVtbl->GetGPUDescriptorHandleForHeapStart(s_sc.heap, &t);
    g.list->lpVtbl->OMSetRenderTargets(g.list, 1, &rtv, FALSE, NULL); g.list->lpVtbl->SetDescriptorHeaps(g.list, 1, &s_sc.heap);
    g.list->lpVtbl->SetGraphicsRootSignature(g.list, s_sc.rs); g_ld_list_epoch++;
    g.list->lpVtbl->SetGraphicsRootDescriptorTable(g.list, 1, t); g.list->lpVtbl->IASetPrimitiveTopology(g.list, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const D3D12_VIEWPORT vp = { 0.0f, 0.0f, (float)s_out_w, (float)s_out_h, 0.0f, 1.0f }; g.list->lpVtbl->RSSetViewports(g.list, 1, &vp);
    for (int k = 0; k < 2; k++) {
        if (!have[k]) continue;
        const u32 w = s_sc.tw[k], h = s_sc.th[k]; float c[4]; D3D12_RECT r = { 0, 0, (LONG)s_out_w, (LONG)s_out_h };
        if (k) { if (w > s_out_w || h > s_out_h) continue;
            const LONG x = (LONG)(s_out_w - w) / 2, up = (LONG)(s_out_h / 13u), y = on & 4 ? (LONG)(s_out_h / 50u) : (LONG)s_out_h - (LONG)h - up < 0 ? 0 : (LONG)s_out_h - (LONG)h - up;
            c[0] = (float)x; c[1] = (float)y; c[2] = (float)w; c[3] = (float)h; r.left = x; r.top = y; r.right = x + (LONG)w; r.bottom = y + (LONG)h; }
        else { const float a = (float)s_out_w / (float)w, b = (float)s_out_h / (float)h, m = a < b ? a : b; c[2] = w * m; c[3] = h * m; c[0] = (s_out_w - c[2]) / 2; c[1] = (s_out_h - c[3]) / 2; }
        g.list->lpVtbl->SetPipelineState(g.list, s_sc.pso[k]); g.list->lpVtbl->SetGraphicsRoot32BitConstants(g.list, 0, 4, c, 0);
        g.list->lpVtbl->RSSetScissorRects(g.list, 1, &r); g.list->lpVtbl->DrawInstanced(g.list, 3, 1, 0, 0);
    }
    ld_barrier(g.backbuf[bbi], D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
}
#endif
