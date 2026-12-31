/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
#ifndef RSX_HDR_H
#define RSX_HDR_H
/* HDR10: the last step to the window while Windows shows its screen in HDR. Part of rsx_live_draw.c.
 *
 * The title presses the light of its scene into 0..1 with a filmic curve; everything above white is lost there. Its final
 * colours stay exactly as they are; beside them the card writes down how much light the curve took away (rsx_postfx_hlsl.h,
 * `extra`). Everything that is drawn over the finished picture (HUD, menus, displays) is drawn as in SDR, into a picture in
 * between that takes the place of the back buffer. The pass here turns the two into nits:
 *
 *   nits = WHITE * (picture + light taken away * HIGHLIGHTS * (1 - cover))
 *
 * cover = the picture's alpha: the title's final colours leave 0 there and what is drawn over them adds its own, so a white
 * letter is WHITE whatever burns behind it. Close to the screen's peak a soft limit acts on all three colours alike.
 *
 *   LD_HDR=auto|off          auto (default): HDR while it is switched on in Windows for the window's screen
 *   LD_HDR_WHITE=80..400     the picture's white in nits (200)
 *   LD_HDR_PEAK=200..4000    the screen's peak; 0 or not given = what the screen says of itself
 *   LD_HDR_HIGHLIGHTS=0..200 percent (100)
 *   LD_HDR_FORCE=1           for tests: also while Windows shows SDR
 *   LD_HDR_DUMP=<file>       for tests: when <file> appears, the next frame goes to <file>.hdr (10 bits, PQ) and <file>.sdr (RGBA8) */
#include <dxgi1_6.h>
static struct {
    volatile LONG asked, want; volatile float white, peak, high;      /* any thread */
    int on, failed, force; float screen_peak; HMONITOR mon; IDXGIFactory1* fac; ULONGLONG looked; const char* say;
    ID3D12Resource *real[LD_SWAP_BUFFERS], *mid; D3D12_RESOURCE_STATES mid_state;
    ID3D12RootSignature* rs; ID3D12PipelineState *pso, *alpha0; ID3D12DescriptorHeap *srv, *rtv;
    pf_tex* light; u32 light_flip;           /* the light beside the title's last finished picture, and which of its frames that was */
    ID3D12Resource* back[2]; u32 back_w, back_h, back_pitch; int back_out; u32 copies, copy_flip;      /* effects over the whole picture so far, and the frame of the last one */
} s_hdr;

/* A number of the environment; what is missing or out of its bounds counts as not given. */
static float hdr_env(const char* name, float not_given, float least, float most)
{
    const char* text = getenv(name); if (!text || !*text) return not_given;
    const float value = (float)atof(text); return value >= least && value <= most ? value : not_given;
}
static void hdr_ask(void)
{
    if (s_hdr.asked) return;
    const char *e = getenv("LD_HDR"), *f = getenv("LD_HDR_FORCE");
    s_hdr.want = !e || !*e || (_stricmp(e, "off") && strcmp(e, "0")); s_hdr.force = f && atoi(f);
    s_hdr.white = hdr_env("LD_HDR_WHITE", 200.0f, 80.0f, 400.0f); s_hdr.peak = hdr_env("LD_HDR_PEAK", 0.0f, 200.0f, 4000.0f);
    s_hdr.high = hdr_env("LD_HDR_HIGHLIGHTS", 100.0f, 0.0f, 200.0f) * 0.01f;
    InterlockedExchange(&s_hdr.asked, 1);
}
/* While running (a settings menu). */
void rsx_live_draw_set_hdr(int want, float white, float highlights) { hdr_ask(); if (white >= 80.0f && white <= 400.0f) s_hdr.white = white; if (highlights >= 0.0f && highlights <= 200.0f) s_hdr.high = highlights * 0.01f; s_hdr.looked = 0; InterlockedExchange(&s_hdr.want, want != 0); }
/* 0: the window's picture is SDR, 1: HDR. */
int rsx_live_draw_hdr_state(void) { return s_hdr.on; }
static float hdr_peak(void) { const float p = s_hdr.peak >= 200.0f ? s_hdr.peak : s_hdr.screen_peak; return p < 200.0f ? 600.0f : p > 4000.0f ? 4000.0f : p; }

/* Is the window's screen in HDR now? A factory that is not current any more says that something about the screens has changed. */
static int hdr_screen_on(void)
{
    static int was; const HMONITOR m = MonitorFromWindow(s_ld_hwnd, MONITOR_DEFAULTTONEAREST); const ULONGLONG now = GetTickCount64();
    if (m == s_hdr.mon && s_hdr.looked && now - s_hdr.looked < 500) return was;
    s_hdr.looked = now;
    if (m == s_hdr.mon && s_hdr.fac && s_hdr.fac->lpVtbl->IsCurrent(s_hdr.fac)) return was;
    if (s_hdr.fac) s_hdr.fac->lpVtbl->Release(s_hdr.fac);
    if (FAILED(CreateDXGIFactory1(&IID_IDXGIFactory1, (void**)&s_hdr.fac))) { s_hdr.fac = NULL; return was = 0; }
    s_hdr.mon = m; was = 0;
    IDXGIAdapter1* a = NULL;
    for (UINT i = 0; SUCCEEDED(s_hdr.fac->lpVtbl->EnumAdapters1(s_hdr.fac, i, &a)); i++) {      /* every card's: a laptop's screen may hang on the other one */
        IDXGIOutput* o = NULL;
        for (UINT k = 0; SUCCEEDED(a->lpVtbl->EnumOutputs(a, k, &o)); k++) {
            IDXGIOutput6* o6 = NULL; DXGI_OUTPUT_DESC1 d;
            if (SUCCEEDED(o->lpVtbl->QueryInterface(o, &IID_IDXGIOutput6, (void**)&o6))) {
                if (SUCCEEDED(o6->lpVtbl->GetDesc1(o6, &d)) && d.Monitor == m) { was = d.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020; s_hdr.screen_peak = d.MaxLuminance; }
                o6->lpVtbl->Release(o6);
            }
            o->lpVtbl->Release(o);
        }
        a->lpVtbl->Release(a);
    }
    fprintf(stderr, "[hdr] screen: %s, peak %.0f nits\n", was ? "HDR" : "SDR", (double)s_hdr.screen_peak);
    return was;
}
/* Asked once a frame, before anything touches a back buffer. */
static int hdr_wanted(void) { hdr_ask(); if (!s_hdr.want || s_hdr.failed || !s_ld_hwnd) return 0; return hdr_screen_on() || s_hdr.force; }

static int hdr_prepare(void)
{
    static const char text[] =
        "cbuffer C : register(b0) { float4 at; float4 n; };\n"      /* the picture's place in the window; WHITE, PEAK, HIGHLIGHTS (0 = no light), - */
        "Texture2D<float4> t0 : register(t0); Texture2D<float3> t1 : register(t1); SamplerState s0 : register(s0);\n"
        "float4 vs(uint i : SV_VertexID) : SV_Position { float2 q = float2((i << 1) & 2, i & 2); return float4(q * float2(2, -2) + float2(-1, 1), 0, 1); }\n"
        "float4 none(float4 p : SV_Position) : SV_Target { return 0; }\n"
        "static const float3x3 BT2020 = { 0.627404, 0.329283, 0.043313, 0.069097, 0.919540, 0.011362, 0.016391, 0.088013, 0.895595 };\n"
        /* The brightest colour comes ever closer to PEAK and never reaches it; the others keep their share of it. White itself is left alone as long as the screen can show it. */
        "float3 under_peak(float3 nits) {\n"
        "    float top = max(nits.r, max(nits.g, nits.b)), start = clamp(n.x, 0.75 * n.y, 0.98 * n.y), left = n.y - start;\n"
        "    return top > start ? nits * ((n.y - left * exp((start - top) / left)) / top) : nits; }\n"
        "float4 ps(float4 p : SV_Position) : SV_Target {\n"
        "    float4 c = t0.Load(int3(p.xy, 0)); float3 l = c.rgb <= 0.04045 ? c.rgb / 12.92 : pow((c.rgb + 0.055) / 1.055, 2.4);\n"
        "    float2 q = (p.xy - at.xy) / at.zw; if (n.z > 0 && all(q == saturate(q))) l += t1.SampleLevel(s0, q, 0) * n.z * (1 - c.a);\n"
        "    l = mul(BT2020, under_peak(l * n.x));\n"
        "    float3 y = pow(saturate(l / 10000), 0.1593017578125);\n"
        "    return float4(pow((0.8359375 + 18.8515625 * y) / (1 + 18.6875 * y), 78.84375), 1); }\n";
    ID3DBlob *vs = NULL, *ps = NULL, *no = NULL, *sig = NULL, *err = NULL; int ok = 0;
    D3D12_DESCRIPTOR_RANGE range = {0}; range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV; range.NumDescriptors = 2;
    D3D12_ROOT_PARAMETER p[2] = {0};
    p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; p[0].Constants.Num32BitValues = 8;
    p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; p[1].DescriptorTable.NumDescriptorRanges = 1; p[1].DescriptorTable.pDescriptorRanges = &range;
    D3D12_STATIC_SAMPLER_DESC smp = {0}; smp.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR; smp.AddressU = smp.AddressV = smp.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP; smp.MaxLOD = D3D12_FLOAT32_MAX;
    D3D12_ROOT_SIGNATURE_DESC rd = {0}; rd.NumParameters = 2; rd.pParameters = p; rd.NumStaticSamplers = 1; rd.pStaticSamplers = &smp;
    if (FAILED(D3D12SerializeRootSignature(&rd, D3D_ROOT_SIGNATURE_VERSION_1, &sig, &err))) goto out;
    if (FAILED(g.dev->lpVtbl->CreateRootSignature(g.dev, 0, sig->lpVtbl->GetBufferPointer(sig), sig->lpVtbl->GetBufferSize(sig), &IID_ID3D12RootSignature, (void**)&s_hdr.rs))) goto out;
    if (FAILED(D3DCompile(text, sizeof text - 1, "hdr", NULL, NULL, "vs", "vs_5_0", 0, 0, &vs, &err)) || FAILED(D3DCompile(text, sizeof text - 1, "hdr", NULL, NULL, "ps", "ps_5_0", 0, 0, &ps, &err)) || FAILED(D3DCompile(text, sizeof text - 1, "hdr", NULL, NULL, "none", "ps_5_0", 0, 0, &no, &err))) goto out;
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d = {0}; d.pRootSignature = s_hdr.rs;
    d.VS.pShaderBytecode = vs->lpVtbl->GetBufferPointer(vs); d.VS.BytecodeLength = vs->lpVtbl->GetBufferSize(vs);
    d.PS.pShaderBytecode = ps->lpVtbl->GetBufferPointer(ps); d.PS.BytecodeLength = ps->lpVtbl->GetBufferSize(ps);
    d.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL; d.SampleMask = 0xFFFFFFFFu;
    d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID; d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE; d.NumRenderTargets = 1; d.RTVFormats[0] = DXGI_FORMAT_R10G10B10A2_UNORM; d.SampleDesc.Count = 1;
    if (FAILED(g.dev->lpVtbl->CreateGraphicsPipelineState(g.dev, &d, &IID_ID3D12PipelineState, (void**)&s_hdr.pso))) goto out;
    d.PS.pShaderBytecode = no->lpVtbl->GetBufferPointer(no); d.PS.BytecodeLength = no->lpVtbl->GetBufferSize(no); d.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM; d.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALPHA;
    if (FAILED(g.dev->lpVtbl->CreateGraphicsPipelineState(g.dev, &d, &IID_ID3D12PipelineState, (void**)&s_hdr.alpha0))) goto out;
    D3D12_DESCRIPTOR_HEAP_DESC hd = {0}; hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV; hd.NumDescriptors = 4; hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    if (FAILED(g.dev->lpVtbl->CreateDescriptorHeap(g.dev, &hd, &IID_ID3D12DescriptorHeap, (void**)&s_hdr.srv))) goto out;
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV; hd.NumDescriptors = 1; hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    ok = SUCCEEDED(g.dev->lpVtbl->CreateDescriptorHeap(g.dev, &hd, &IID_ID3D12DescriptorHeap, (void**)&s_hdr.rtv));
out:
    if (!ok) fprintf(stderr, "[hdr] not possible: %s\n", err ? (const char*)err->lpVtbl->GetBufferPointer(err) : "device");
    if (vs) vs->lpVtbl->Release(vs); if (ps) ps->lpVtbl->Release(ps); if (no) no->lpVtbl->Release(no); if (sig) sig->lpVtbl->Release(sig); if (err) err->lpVtbl->Release(err);
    return ok;
}
static void hdr_drop(void)                    /* before the swap chain's pictures are made anew; the card is idle */
{
    for (u32 i = 0; i < LD_SWAP_BUFFERS; i++) if (s_hdr.real[i]) { s_hdr.real[i]->lpVtbl->Release(s_hdr.real[i]); s_hdr.real[i] = NULL; }
    if (s_hdr.mid) { s_hdr.mid->lpVtbl->Release(s_hdr.mid); s_hdr.mid = NULL; }
}
/* After the swap chain's pictures were made in HDR10: they go to real[], and one RGBA8 picture stands in for all of them. */
static int hdr_take(u32 w, u32 h)
{
    const DXGI_COLOR_SPACE_TYPE pq = DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020; UINT can = 0;
    if (!s_hdr.pso && !hdr_prepare()) return 0;
    if (FAILED(g.swap->lpVtbl->CheckColorSpaceSupport(g.swap, pq, &can)) || !(can & DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT) || FAILED(g.swap->lpVtbl->SetColorSpace1(g.swap, pq))) return 0;
    D3D12_HEAP_PROPERTIES hp = {0}; hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC rd = {0}; rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; rd.Width = w; rd.Height = h; rd.DepthOrArraySize = 1; rd.MipLevels = 1;
    rd.Format = DXGI_FORMAT_R8G8B8A8_UNORM; rd.SampleDesc.Count = 1; rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    if (FAILED(g.dev->lpVtbl->CreateCommittedResource(g.dev, &hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_PRESENT, NULL, &IID_ID3D12Resource, (void**)&s_hdr.mid))) { s_hdr.mid = NULL; return 0; }
    for (u32 i = 0; i < LD_SWAP_BUFFERS; i++) { s_hdr.real[i] = g.backbuf[i]; g.backbuf[i] = s_hdr.mid; s_hdr.mid->lpVtbl->AddRef(s_hdr.mid); }
    return 1;
}
static ID3D12Resource* hdr_back(ID3D12Resource* from, D3D12_RESOURCE_STATES state, DXGI_FORMAT f)      /* a copy the processor can read (tests) */
{
    D3D12_HEAP_PROPERTIES hp = {0}; hp.Type = D3D12_HEAP_TYPE_READBACK; ID3D12Resource* r = NULL;
    D3D12_RESOURCE_DESC rd = {0}; rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; rd.Width = (u64)s_hdr.back_pitch * s_hdr.back_h; rd.Height = 1; rd.DepthOrArraySize = 1; rd.MipLevels = 1; rd.SampleDesc.Count = 1; rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (FAILED(g.dev->lpVtbl->CreateCommittedResource(g.dev, &hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COPY_DEST, NULL, &IID_ID3D12Resource, (void**)&r))) return NULL;
    D3D12_TEXTURE_COPY_LOCATION s = {0}, d = {0}; s.pResource = from; s.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; d.pResource = r; d.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    D3D12_SUBRESOURCE_FOOTPRINT* q = &d.PlacedFootprint.Footprint; q->Format = f; q->Width = s_hdr.back_w; q->Height = s_hdr.back_h; q->Depth = 1; q->RowPitch = s_hdr.back_pitch;
    ld_barrier(from, state, D3D12_RESOURCE_STATE_COPY_SOURCE); g.list->lpVtbl->CopyTextureRegion(g.list, &d, 0, 0, 0, &s, NULL); ld_barrier(from, D3D12_RESOURCE_STATE_COPY_SOURCE, state);
    return r;
}
static const char* hdr_dump_name(void) { static const char* e = (const char*)-1; if (e == (const char*)-1) e = getenv("LD_HDR_DUMP"); return e && *e ? e : NULL; }
/* The list's last work before a present: the picture in between, in PRESENT state, onto the window's own. scene: a picture of the title's may be in it. */
static void hdr_finish(u32 bbi, int scene)
{
    if (!s_hdr.on) return;
    pf_tex* const l = scene && s_hdr.light && s_ld_flips - s_hdr.light_flip <= 1u ? s_hdr.light : NULL;
    if (l && l->state != D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE) { ld_barrier(l->r, l->state, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE); l->state = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE; }
    D3D12_CPU_DESCRIPTOR_HANDLE c, rtv; D3D12_GPU_DESCRIPTOR_HANDLE t;
    s_hdr.srv->lpVtbl->GetCPUDescriptorHandleForHeapStart(s_hdr.srv, &c); s_hdr.srv->lpVtbl->GetGPUDescriptorHandleForHeapStart(s_hdr.srv, &t); c.ptr += (SIZE_T)s_ld_set_now * 2u * g.srv_step; t.ptr += (u64)s_ld_set_now * 2u * g.srv_step;      /* each frame its own two */
    s_hdr.rtv->lpVtbl->GetCPUDescriptorHandleForHeapStart(s_hdr.rtv, &rtv);
    D3D12_SHADER_RESOURCE_VIEW_DESC v = {0}; v.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D; v.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; v.Texture2D.MipLevels = 1;
    v.Format = DXGI_FORMAT_R8G8B8A8_UNORM; g.dev->lpVtbl->CreateShaderResourceView(g.dev, s_hdr.mid, &v, c); c.ptr += g.srv_step;
    v.Format = DXGI_FORMAT_R11G11B10_FLOAT; g.dev->lpVtbl->CreateShaderResourceView(g.dev, l ? l->r : NULL, &v, c);
    ID3D12Resource* const real = s_hdr.real[bbi]; g.dev->lpVtbl->CreateRenderTargetView(g.dev, real, NULL, rtv);
    ld_barrier(s_hdr.mid, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE); ld_barrier(real, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
    u32 x, y, w, h; ld_output_rect(&x, &y, &w, &h);
    const float k[8] = { (float)x, (float)y, (float)w, (float)h, s_hdr.white, hdr_peak(), l ? s_hdr.high : 0.0f, 0.0f };
    g.list->lpVtbl->OMSetRenderTargets(g.list, 1, &rtv, FALSE, NULL); g.list->lpVtbl->SetDescriptorHeaps(g.list, 1, &s_hdr.srv);
    g.list->lpVtbl->SetGraphicsRootSignature(g.list, s_hdr.rs); g.list->lpVtbl->SetPipelineState(g.list, s_hdr.pso); g_ld_list_epoch++;
    g.list->lpVtbl->SetGraphicsRoot32BitConstants(g.list, 0, 8, k, 0); g.list->lpVtbl->SetGraphicsRootDescriptorTable(g.list, 1, t);
    const D3D12_VIEWPORT vp = { 0.0f, 0.0f, (float)s_out_w, (float)s_out_h, 0.0f, 1.0f }; const D3D12_RECT sc = { 0, 0, (LONG)s_out_w, (LONG)s_out_h };
    g.list->lpVtbl->RSSetViewports(g.list, 1, &vp); g.list->lpVtbl->RSSetScissorRects(g.list, 1, &sc);
    g.list->lpVtbl->IASetPrimitiveTopology(g.list, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST); g.list->lpVtbl->DrawInstanced(g.list, 3, 1, 0, 0);
    ld_barrier(s_hdr.mid, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_PRESENT); ld_barrier(real, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
    const char* const e = hdr_dump_name();
    if (e && !s_hdr.back_out && GetFileAttributesA(e) != INVALID_FILE_ATTRIBUTES) {
        s_hdr.back_w = s_out_w; s_hdr.back_h = s_out_h; s_hdr.back_pitch = (s_out_w * 4u + 255u) & ~255u; s_hdr.back_out = 1 + (l != NULL);
        s_hdr.back[0] = hdr_back(real, D3D12_RESOURCE_STATE_PRESENT, DXGI_FORMAT_R10G10B10A2_UNORM); s_hdr.back[1] = hdr_back(s_hdr.mid, D3D12_RESOURCE_STATE_PRESENT, DXGI_FORMAT_R8G8B8A8_UNORM);
    }
}
static void hdr_dump(void)                    /* after the present, which waited for the card */
{
    if (!s_hdr.back_out) return;
    const char* const e = hdr_dump_name();
    for (int i = 0; i < 2; i++) {
        char path[MAX_PATH]; snprintf(path, sizeof path, "%s.%s", e, i ? "sdr" : "hdr"); FILE* f = fopen(path, "wb"); u8* p = NULL;
        if (f && s_hdr.back[i] && SUCCEEDED(s_hdr.back[i]->lpVtbl->Map(s_hdr.back[i], 0, NULL, (void**)&p)))
            for (u32 y = 0; y < s_hdr.back_h; y++) fwrite(p + (size_t)y * s_hdr.back_pitch, 4, s_hdr.back_w, f);
        if (f) fclose(f); if (s_hdr.back[i]) { s_hdr.back[i]->lpVtbl->Release(s_hdr.back[i]); s_hdr.back[i] = NULL; }
    }
    fprintf(stderr, "[hdr] frame %u written, %ux%u, with the scene's light: %d, whole-picture effects so far %u, in this frame: %d\n", g_ld_frames, s_hdr.back_w, s_hdr.back_h, s_hdr.back_out - 1, s_hdr.copies, s_ld_flips - s_hdr.copy_flip <= 1u);
    s_hdr.back_out = 0; DeleteFileA(e);
}
#endif
