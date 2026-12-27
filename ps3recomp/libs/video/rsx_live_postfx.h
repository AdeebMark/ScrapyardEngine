/* Post-processing on the graphics card, for a title that does it with SPU jobs on
 * its picture in main memory and uploads the result (Twisted Metal). Part of
 * rsx_live_draw.c, which includes it. Shaders: rsx_postfx_hlsl.h.
 *
 * The title's side leaves out the jobs and hands over their parameters
 * (rsx_live_draw_postfx_submit); the passes run when the picture has been uploaded.
 * The brightness of the tiles comes back a frame or two later (_brightness). */
#include "rsx_postfx_hlsl.h"

enum { PF_DEPTH, PF_AO, PF_AO_X, PF_AO_Y, PF_JOIN, PF_MOTION, PF_FOCUS_HALF, PF_FOCUS_X, PF_FOCUS_Y, PF_FOCUS_MIX, PF_MOTION_MAX, PF_MOTION_BLUR,
       PF_MIX, PF_BLUR_X, PF_BLUR_Y, PF_HALVE, PF_ADD_UP, PF_FLARE, PF_FINAL, PF_SHRINK, PF_LIGHT, PF_ENLARGE, PF_MIX_LIT, PF_SHADERS };
static const char* const pf_entry[PF_SHADERS] = { "depth_half", "ao", "ao_blur_x", "ao_blur_y", "join", "motion", "focus_half", "focus_x", "focus_y", "focus_mix",
       "motion_max", "motion_blur", "mix", "blur_x", "blur_y", "halve", "add_up", "flare", "final", "shrink", "light", "enlarge", "mix_lit" };
/* The title's picture. With RSX_RENDER_SCALE = k the passes work on k times as many pixels
 * each way (RS in the shaders); layers that come through main memory keep the title's size. */
#define PF_W 1280u
#define PF_H 704u                              /* all views together */
#define PF_VIEWS 2u
#define PF_K ld_scene_scale()                  /* of the scene; the same as PF_KO but for DLSS Quality and below */
#define PF_KO ld_render_scale()                /* of the finished picture */
#define PF_MAX_TEX 48
#define PF_MAX_PASS 48
#define PF_SLOTS 4
#define PF_LAYER     (PF_W * PF_H * 4u)
#define PF_LAYERS    (PF_LAYER * 3u + PF_LAYER / 2u)     /* light 1, light 2, depth, particles: the shaders know the order */
#define PF_DIRS_AT   PF_LAYERS
#define PF_MATS_AT   (PF_DIRS_AT + 4096u)
#define PF_TABLE_AT  (PF_MATS_AT + 8192u * PF_VIEWS)
#define PF_ZERO_AT   (PF_TABLE_AT + 4096u)
#define PF_UPLOAD    (PF_ZERO_AT + 256u)
typedef struct { ID3D12Resource* r; D3D12_RESOURCE_STATES state; u32 w, h; DXGI_FORMAT fmt; } pf_tex;
/* only: 0 always, 1 with the lens flare, 2 without; + 4 with DLSS (or a scene smaller than the picture), + 8 without */
typedef struct { int shader, t0, t1, t4, u0, u1, f0, only; } pf_pass;
/* LD_POSTFX_DIRECT=0: the layers go through main memory, as the title sends them. */
volatile int g_ld_postfx_direct = 1;
/* The passes for one kind of picture: [0] one view of 1280x704, [1] split screen, two of 1024x352. */
typedef struct {
    volatile LONG state;                     /* as s_pf.state */
    u32 w, h, views;                         /* of one view, in the title's pixels */
    pf_tex tex[PF_MAX_TEX]; u32 n_tex;
    pf_pass pass[PF_MAX_PASS]; u32 n_pass;
    ID3D12DescriptorHeap* heap;
    int fin;                                 /* the finished picture's texture */
    int extra;                               /* HDR: the light the final colours cannot hold, -1 = not wanted */
    int light, lit;                          /* what goes into DLSS and what comes out, -1 = not wanted */
} pf_layout;
static pf_layout s_pf_lay[2] = { { 0, PF_W, PF_H, 1u }, { 0, 1024u, PF_H / 2u, 2u } };
static __declspec(thread) pf_layout* pf_l;   /* the one being made or run by this thread */
static struct {
    volatile LONG state;                     /* 0 not tried, 1 being made, 2 ready, -1 failed */
    ID3D12RootSignature* rs; ID3D12PipelineState* pso[PF_SHADERS];
    ID3D12Resource* layers;                  /* a copy of the slot's layers in the card's own memory */
    ID3D12Resource* log;                     /* 64 sums, always in UAV state between runs */
    struct { ID3D12Resource *up, *back; u8* px; u64 fence; int out; u32 w; } slot[PF_SLOTS];
    pf_layout *lay, *p_lay;                  /* title's thread: of this pass; and of p */
    u32 ring_w[PF_SLOTS]; int run_slot;      /* width of a ring entry's layers; slot of the first view's run */
    rsx_postfx_params p; int from, p_from;   /* ring entry with its layers, -1 = the slot */
    int have, cur, filled; SRWLOCK lock;   /* cur: the slot of p */
    /* Layers that never leave the card: the title's copies of them to main memory are
     * recorded into ring[] (rsx_live_draw_handover_copy -> pf_layer_copy). */
    ID3D12Resource* ring[PF_SLOTS]; u32 at, got, frame;   /* RSX thread: entry being filled, bytes so far */
    volatile LONG want;                      /* the last passes ran here: keep them on the card */
    volatile LONG seq;                       /* complete sets; the newest is ring[seq % PF_SLOTS] */
    u32 ea[4]; volatile u32 ea_w; LONG used; int passes;        /* title's thread: where it reads them, last set used */
    u64 direct, n_from[2];
    ID3D12Resource* now; u32 now_frame;      /* this frame's scene as it is, for DLSS (pf_take_now) */
    int set_on;                              /* RSX thread: this frame's set goes to ring[at] */
    float bright[64]; int bright_new;
    u32 src_ea; u64 runs;
} s_pf;

static int pf_ups_wanted(void) { static int on = -1; if (on < 0) { const char* e = getenv("LD_UPSCALER"); on = e && *e && strcmp(e, "off") != 0; } return on; }
/* Unless it is switched off for good: Windows' own switch may be moved while the game runs. */
static int pf_hdr_wanted(void) { static int on = -1; if (on < 0) { const char* e = getenv("LD_HDR"); on = !e || !*e || (_stricmp(e, "off") && strcmp(e, "0")); } return on; }
static int pf_tex_new(u32 w, u32 h, DXGI_FORMAT fmt)
{
    if (pf_l->n_tex >= PF_MAX_TEX) return -1;
    pf_tex* t = &pf_l->tex[pf_l->n_tex];
    D3D12_HEAP_PROPERTIES hp = {0}; hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC rd = {0};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; rd.Width = w; rd.Height = h;
    rd.DepthOrArraySize = 1; rd.MipLevels = 1; rd.Format = fmt; rd.SampleDesc.Count = 1;
    rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    if (FAILED(g.dev->lpVtbl->CreateCommittedResource(g.dev, &hp, D3D12_HEAP_FLAG_NONE, &rd,
            D3D12_RESOURCE_STATE_UNORDERED_ACCESS, NULL, &IID_ID3D12Resource, (void**)&t->r))) return -1;
    t->state = D3D12_RESOURCE_STATE_UNORDERED_ACCESS; t->w = w; t->h = h; t->fmt = fmt;
    return (int)pf_l->n_tex++;
}
#define PF_NONE (-2)
static int pf_add3(int shader, int t0, int t1, int t4, int u0, int u1, int f0, int only)
{
    if (pf_l->n_pass >= PF_MAX_PASS || t0 == -1 || t1 == -1 || t4 == -1 || u0 == -1 || u1 == -1 || f0 == -1) return 0;
    const pf_pass p = { shader, t0, t1, t4, u0, u1, f0, only };
    pf_l->pass[pf_l->n_pass++] = p;
    return 1;
}
static int pf_add(int shader, int t0, int t1, int u0, int u1, int f0, int only) { return pf_add3(shader, t0, t1, PF_NONE, u0, u1, f0, only); }
static int pf_blur(int in, int only)
{
    const u32 w = pf_l->tex[in].w, h = pf_l->tex[in].h;
    const int f = pf_tex_new(w, h, DXGI_FORMAT_R32G32B32A32_FLOAT), o = pf_tex_new(w, h, DXGI_FORMAT_R8G8B8A8_UNORM);
    return pf_add(PF_BLUR_X, in, PF_NONE, PF_NONE, PF_NONE, f, only) &&
           pf_add(PF_BLUR_Y, f, PF_NONE, o, PF_NONE, PF_NONE, only) ? o : -1;
}
static int pf_halve(int in, int only)
{
    const int o = pf_tex_new(pf_l->tex[in].w / 2u, pf_l->tex[in].h / 2u, DXGI_FORMAT_R8G8B8A8_UNORM);
    return pf_add(PF_HALVE, in, PF_NONE, o, PF_NONE, PF_NONE, only) ? o : -1;
}
static int pf_add_up(int big, int small_one, int out, int only)
{
    if (out < 0) out = pf_tex_new(pf_l->tex[big].w, pf_l->tex[big].h, DXGI_FORMAT_R8G8B8A8_UNORM);
    return pf_add(PF_ADD_UP, big, small_one, out, PF_NONE, PF_NONE, only) ? out : -1;
}
/* The title's pass, step by step (docs/postfx.md of Scrapyard Engine). */
static int pf_graph(void)
{
    const DXGI_FORMAT rgba = DXGI_FORMAT_R8G8B8A8_UNORM, f1 = DXGI_FORMAT_R32_FLOAT, f4 = DXGI_FORMAT_R32G32B32A32_FLOAT;
    const u32 W = pf_l->w * PF_K, H = pf_l->h * PF_K, w = W / 2u, h2 = H / 2u;
    const int N = PF_NONE;
    /* Ambient occlusion, the light layers and the particles. */
    const int z = pf_tex_new(w, h2, DXGI_FORMAT_R32G32_FLOAT), a = pf_tex_new(w, h2, f1), t = pf_tex_new(w, h2, f1);
    const int pic = pf_tex_new(W, H, rgba), part = pf_tex_new(W, H, rgba), cover = pf_tex_new(W, H, f1);
    if (!pf_add(PF_DEPTH, N, N, N, N, z, 0) || !pf_add(PF_AO, z, N, N, N, a, 0) ||
        !pf_add(PF_AO_X, a, z, N, N, t, 0) || !pf_add(PF_AO_Y, t, z, N, N, a, 0) ||
        !pf_add(PF_AO_X, a, z, N, N, t, 0) || !pf_add(PF_AO_Y, t, z, N, N, a, 0) ||
        !pf_add(PF_JOIN, a, z, pic, part, cover, 0)) return 0;
    /* Blur by distance and by motion. */
    const int mot = pf_tex_new(W, H, rgba), sharp = pf_tex_new(W, H, rgba), moved = pf_tex_new(W, H, rgba), tiles = pf_tex_new(pf_l->w / 64u, pf_l->h / 88u, rgba);
    const int g0 = pf_tex_new(w, h2, f4), g1f = pf_tex_new(w, h2, f4);
    if (!pf_add(PF_MOTION, N, N, mot, N, N, 0) || !pf_add(PF_FOCUS_HALF, pic, mot, N, N, g0, 0) ||
        !pf_add(PF_FOCUS_X, g0, N, N, N, g1f, 0) || !pf_add(PF_FOCUS_Y, g1f, N, N, N, g0, 0) ||
        !pf_add3(PF_FOCUS_MIX, pic, mot, g0, sharp, N, N, 0) || !pf_add(PF_MOTION_MAX, mot, N, tiles, N, N, 0) ||
        !pf_add3(PF_MOTION_BLUR, sharp, mot, tiles, moved, N, N, 0)) return 0;
    /* Particles over the picture, bloom, final colours. */
    const u32 WO = pf_l->w * PF_KO, HO = pf_l->h * PF_KO;
    const int mixed = pf_tex_new(WO, HO, rgba), glow_big = pf_tex_new(WO / 2u, HO / 2u, rgba), fin = pf_tex_new(WO, HO, rgba);
    pf_l->fin = fin;
    pf_l->light = pf_l->lit = -1;
    if (pf_ups_wanted() || PF_K != PF_KO) {
        pf_l->light = pf_tex_new(W, H, DXGI_FORMAT_R16G16B16A16_FLOAT); pf_l->lit = pf_tex_new(WO, HO, DXGI_FORMAT_R16G16B16A16_FLOAT);
        if (!pf_add3(PF_LIGHT, moved, part, cover, N, N, pf_l->light, 4) || !pf_add(PF_ENLARGE, pf_l->light, N, N, N, pf_l->lit, 4) ||
            !pf_add(PF_MIX_LIT, pf_l->lit, N, mixed, glow_big, N, 4)) return 0;
    }
    if (PF_K == PF_KO && !pf_add3(PF_MIX, moved, part, cover, mixed, glow_big, N, 8)) return 0;
    int glow = glow_big;                                   /* the bloom keeps the title's size, so its width */
    if (PF_KO > 1u) { glow = pf_tex_new(pf_l->w / 2u, pf_l->h / 2u, rgba); if (!pf_add(PF_SHRINK, glow_big, N, glow, N, N, 0)) return 0; }
    int b[4], i;
    if ((b[0] = pf_blur(glow, 0)) < 0) return 0;
    for (i = 1; i < 4; i++) {
        const int h = pf_halve(b[i - 1], 0);
        if (h < 0 || (b[i] = pf_blur(h, 0)) < 0) return 0;
    }
    const int a2 = pf_add_up(b[2], b[3], -1, 0); if (a2 < 0) return 0;
    const int a1 = pf_add_up(b[1], a2, -1, 0); if (a1 < 0) return 0;
    const int fl = pf_tex_new(pf_l->w / 8u, pf_l->h / 8u, rgba);
    if (fl < 0 || !pf_add(PF_FLARE, a2, PF_NONE, fl, PF_NONE, PF_NONE, 1)) return 0;
    const int f2 = pf_blur(fl, 1); if (f2 < 0) return 0;
    int f3 = pf_halve(f2, 1); if (f3 < 0 || (f3 = pf_blur(f3, 1)) < 0 || (f3 = pf_blur(f3, 1)) < 0) return 0;
    const int g2 = pf_add_up(f2, f3, -1, 1); if (g2 < 0) return 0;
    const int g1 = pf_add_up(a1, g2, -1, 1); if (g1 < 0) return 0;
    const int o = pf_add_up(b[0], g1, -1, 1);
    if (o < 0 || pf_add_up(b[0], a1, o, 2) < 0) return 0;
    pf_l->extra = -1;
    if (pf_hdr_wanted() && pf_l->views == 1u && (pf_l->extra = pf_tex_new(WO, HO, DXGI_FORMAT_R11G11B10_FLOAT)) < 0) return 0;
    return pf_add(PF_FINAL, mixed, o, fin, pf_l->extra >= 0 ? pf_l->extra : PF_NONE, PF_NONE, 0);
}
/* Textures and descriptors of the layout pf_l. */
static int pf_setup_layout(void)
{
    if (!pf_graph()) return 0;
    D3D12_DESCRIPTOR_HEAP_DESC hd = {0};
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV; hd.NumDescriptors = pf_l->n_pass * 6u;
    hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    if (FAILED(g.dev->lpVtbl->CreateDescriptorHeap(g.dev, &hd, &IID_ID3D12DescriptorHeap, (void**)&pf_l->heap))) return 0;
    D3D12_CPU_DESCRIPTOR_HANDLE at;
    pf_l->heap->lpVtbl->GetCPUDescriptorHandleForHeapStart(pf_l->heap, &at);
    for (u32 i = 0; i < pf_l->n_pass; i++) {
        const pf_pass* q = &pf_l->pass[i];
        const int id[6] = { q->t0, q->t1, q->u0, q->u1, q->f0, q->t4 };
        for (u32 k = 0; k < 6; k++, at.ptr += g.srv_step) {
            const pf_tex* t = id[k] >= 0 ? &pf_l->tex[id[k]] : NULL;
            const DXGI_FORMAT fmt = t ? t->fmt : DXGI_FORMAT_R8G8B8A8_UNORM;
            if (k < 2 || k == 5) {
                D3D12_SHADER_RESOURCE_VIEW_DESC sd = {0};
                sd.Format = fmt; sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D; sd.Texture2D.MipLevels = 1;
                sd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                g.dev->lpVtbl->CreateShaderResourceView(g.dev, t ? t->r : NULL, &sd, at);
            } else {
                D3D12_UNORDERED_ACCESS_VIEW_DESC ud = {0};
                ud.Format = fmt; ud.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
                g.dev->lpVtbl->CreateUnorderedAccessView(g.dev, t ? t->r : NULL, NULL, &ud, at);
            }
        }
    }
    return 1;
}
static int pf_setup(void)
{
    D3D12_DESCRIPTOR_RANGE range[3] = {0};
    range[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV; range[0].NumDescriptors = 2;
    range[1].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV; range[1].NumDescriptors = 3;
    range[1].OffsetInDescriptorsFromTableStart = 2;
    range[2].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV; range[2].NumDescriptors = 1; range[2].BaseShaderRegister = 4;
    range[2].OffsetInDescriptorsFromTableStart = 5;
    D3D12_ROOT_PARAMETER p[5] = {0};
    p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; p[0].Constants.Num32BitValues = 48;
    p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    p[1].DescriptorTable.NumDescriptorRanges = 3; p[1].DescriptorTable.pDescriptorRanges = range;
    p[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV; p[2].Descriptor.ShaderRegister = 2;
    p[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV; p[3].Descriptor.ShaderRegister = 3;
    p[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV; p[4].Descriptor.ShaderRegister = 3;
    D3D12_ROOT_SIGNATURE_DESC rsd = {0}; rsd.NumParameters = 5; rsd.pParameters = p;
    ID3DBlob *sig = NULL, *err = NULL;
    if (FAILED(D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1, &sig, &err))) return 0;
    HRESULT hr = g.dev->lpVtbl->CreateRootSignature(g.dev, 0, sig->lpVtbl->GetBufferPointer(sig),
                     sig->lpVtbl->GetBufferSize(sig), &IID_ID3D12RootSignature, (void**)&s_pf.rs);
    sig->lpVtbl->Release(sig);
    if (FAILED(hr)) return 0;
    const char* smooth = getenv("LD_SMOOTH_BLUR");
    char ratio[16]; snprintf(ratio, sizeof ratio, "%.4f", (double)PF_KO / (double)PF_K);
    for (int i = 0; i < PF_SHADERS; i++) {
        const u32 rs = i < PF_MIX || i == PF_LIGHT ? PF_K : PF_KO;           /* before DLSS the scene's size, behind it the picture's */
        const D3D_SHADER_MACRO pf_macros[] = { { "RS", rs == 3u ? "3" : rs == 2u ? "2" : "1" }, { "LIT_RS", ratio }, { "MIX", i == PF_MIX_LIT ? "mix_lit" : "mix" },
            { i == PF_MIX_LIT ? "LIT" : "NOT_LIT", "1" }, { i == PF_FINAL && pf_hdr_wanted() ? "HDR" : "SDR", "1" }, { smooth && *smooth == '0' ? NULL : "SMOOTH_BLUR", "1" }, { NULL, NULL } };
        ID3DBlob* cs = NULL; err = NULL;
        if (FAILED(D3DCompile(rsx_postfx_hlsl, sizeof(rsx_postfx_hlsl) - 1u, "postfx", pf_macros, NULL, pf_entry[i], "cs_5_0",
                              D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &cs, &err))) {
            fprintf(stderr, "[postfx] %s: %s\n", pf_entry[i], err ? (const char*)err->lpVtbl->GetBufferPointer(err) : "?");
            if (err) err->lpVtbl->Release(err);
            return 0;
        }
        if (err) err->lpVtbl->Release(err);
        D3D12_COMPUTE_PIPELINE_STATE_DESC pd = {0};
        pd.pRootSignature = s_pf.rs;
        pd.CS.pShaderBytecode = cs->lpVtbl->GetBufferPointer(cs); pd.CS.BytecodeLength = cs->lpVtbl->GetBufferSize(cs);
        hr = g.dev->lpVtbl->CreateComputePipelineState(g.dev, &pd, &IID_ID3D12PipelineState, (void**)&s_pf.pso[i]);
        cs->lpVtbl->Release(cs);
        if (FAILED(hr)) return 0;
    }
    D3D12_HEAP_PROPERTIES hp = {0}; hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC bd = {0};
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; bd.Width = 256; bd.Height = 1; bd.DepthOrArraySize = 1; bd.MipLevels = 1;
    bd.SampleDesc.Count = 1; bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR; bd.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    if (FAILED(g.dev->lpVtbl->CreateCommittedResource(g.dev, &hp, D3D12_HEAP_FLAG_NONE, &bd,
            D3D12_RESOURCE_STATE_UNORDERED_ACCESS, NULL, &IID_ID3D12Resource, (void**)&s_pf.log))) return 0;
    bd.Width = PF_LAYERS; bd.Flags = D3D12_RESOURCE_FLAG_NONE;
    if (FAILED(g.dev->lpVtbl->CreateCommittedResource(g.dev, &hp, D3D12_HEAP_FLAG_NONE, &bd,
            D3D12_RESOURCE_STATE_COPY_DEST, NULL, &IID_ID3D12Resource, (void**)&s_pf.layers))) return 0;
    bd.Width = (UINT64)PF_LAYERS * PF_K * PF_K;
    for (int i = 0; i < PF_SLOTS; i++)
        if (FAILED(g.dev->lpVtbl->CreateCommittedResource(g.dev, &hp, D3D12_HEAP_FLAG_NONE, &bd,
                D3D12_RESOURCE_STATE_COPY_DEST, NULL, &IID_ID3D12Resource, (void**)&s_pf.ring[i]))) return 0;
    for (int i = 0; i < PF_SLOTS; i++) {
        D3D12_RANGE none = {0, 0};
        s_pf.slot[i].up = ld_guest_buffer(D3D12_HEAP_TYPE_UPLOAD, PF_UPLOAD);
        s_pf.slot[i].back = ld_guest_buffer(D3D12_HEAP_TYPE_READBACK, 256);
        if (!s_pf.slot[i].up || !s_pf.slot[i].back ||
            FAILED(s_pf.slot[i].up->lpVtbl->Map(s_pf.slot[i].up, 0, &none, (void**)&s_pf.slot[i].px))) return 0;
        memset(s_pf.slot[i].px + PF_ZERO_AT, 0, 256);
    }
    return 1;
}
/* Called by the title's post-processing thread. The first call makes everything
 * (the device may be used from any thread; no command list is). */
static int rsx_live_draw_postfx_ready(pf_layout* lay)
{
    const LONG st = ReadAcquire(&s_pf.state);
    if (st == 2) {
        const LONG ls = ReadAcquire(&lay->state);
        if (ls) return ls == 2;
        pf_l = lay;                              /* only the title's thread gets here */
        const int ok = pf_setup_layout();
        fprintf(stderr, ok ? "[postfx] on the graphics card: %u view(s) of %ux%u, %u passes\n" : "[postfx] setup failed, the SPU jobs stay for %u view(s) of %ux%u (%u passes)\n",
                lay->views, lay->w, lay->h, lay->n_pass);
        WriteRelease(&lay->state, ok ? 2 : -1);
        return ok;
    }
    if (st || !g.ready || !ld_nv3089_guest() || ld_nv3089_lag() || InterlockedCompareExchange(&s_pf.state, 1, 0)) return 0;
    const int ok = pf_setup();
    if (!ok) fprintf(stderr, "[postfx] setup failed, the SPU jobs stay\n");
    WriteRelease(&s_pf.state, ok ? 2 : -1);
    return ok && rsx_live_draw_postfx_ready(lay);
}
static void pf_collect(void)          /* under the lock: brightness sums whose list the card has finished */
{
    const u64 done = g.fence->lpVtbl->GetCompletedValue(g.fence);
    for (int i = 0; i < PF_SLOTS; i++) {
        if (!s_pf.slot[i].out || s_pf.slot[i].fence > done) continue;
        s_pf.slot[i].out = 0;
        int newer = 0;                /* one more recent is finished too: only that counts */
        for (int k = 0; k < PF_SLOTS; k++) newer |= s_pf.slot[k].out && s_pf.slot[k].fence <= done && s_pf.slot[k].fence > s_pf.slot[i].fence;
        if (newer) continue;
        D3D12_RANGE all = {0, 256}, none = {0, 0}; u32* v = NULL;
        if (FAILED(s_pf.slot[i].back->lpVtbl->Map(s_pf.slot[i].back, 0, &all, (void**)&v))) continue;
        for (int k = 0; k < 64; k++) s_pf.bright[k] = (float)((double)v[k] / 16384.0 / (s_pf.slot[i].w * 11.0));
        s_pf.bright_new = 1;
        s_pf.slot[i].back->lpVtbl->Unmap(s_pf.slot[i].back, 0, &none);
    }
}
/* At the start of a pass: 1 = the card does it, the title's jobs can stay away. */
int rsx_live_draw_postfx_begin(u32 width, u32 views)
{
    pf_layout* const lay = &s_pf_lay[views == 2u];
    if (lay->w != width || lay->views != views || !rsx_live_draw_postfx_ready(lay)) return 0;
    int k = -1;
    AcquireSRWLockExclusive(&s_pf.lock);
    pf_collect();
    const u64 done = g.fence->lpVtbl->GetCompletedValue(g.fence);
    for (int i = 0; i < PF_SLOTS && k < 0; i++)
        if (i != s_pf.cur && s_pf.slot[i].fence <= done && !s_pf.slot[i].out) k = i;
    ReleaseSRWLockExclusive(&s_pf.lock);
    if (k < 0) return 0;                          /* rare: all in flight */
    s_pf.filled = k; s_pf.lay = lay;
    return 1;
}
/* The layers are taken here, where the title would read them: by the time the
 * picture is uploaded the next frame's are there. */
void rsx_live_draw_postfx_layers(u32 ea_light1, u32 ea_light2, u32 ea_depth, u32 ea_particles)
{
    extern u8* vm_base;
    u8* px = s_pf.slot[s_pf.filled].px;
    const LONG seq = ReadAcquire(&s_pf.seq);
    const u32 ea[4] = { ea_light1, ea_light2, ea_depth, ea_particles };
    const u32 bytes = s_pf.lay->w * PF_H * 4u;
    s_pf.from = seq != s_pf.used && s_pf.ring_w[(u32)seq % PF_SLOTS] == s_pf.lay->w ? (int)((u32)seq % PF_SLOTS) : -1;
    s_pf.used = seq;
    s_pf.n_from[s_pf.from >= 0]++;
    if (((s_pf.n_from[0] + s_pf.n_from[1]) & 4095u) == 0)
        fprintf(stderr, "[postfx] layers on the card for %llu passes, through main memory for %llu\n",
                (unsigned long long)s_pf.n_from[1], (unsigned long long)s_pf.n_from[0]);
    if (memcmp(ea, s_pf.ea, sizeof ea) || s_pf.ea_w != s_pf.lay->w || !g_ld_postfx_direct) {   /* moved, or switched off: start over */
        WriteRelease(&s_pf.want, 0); s_pf.passes = 0; memcpy(s_pf.ea, ea, sizeof ea); s_pf.ea_w = s_pf.lay->w;
    } else if (++s_pf.passes == 8) {
        WriteRelease(&s_pf.want, 1);
    }
    if (s_pf.from >= 0) return;
    memcpy(px, vm_base + ea_light1, bytes);
    memcpy(px + PF_LAYER, vm_base + ea_light2, bytes);
    memcpy(px + PF_LAYER * 2u, vm_base + ea_depth, bytes);
    memcpy(px + PF_LAYER * 3u, vm_base + ea_particles, bytes / 2u);
}
void rsx_live_draw_postfx_submit(const rsx_postfx_params* p)
{
    if (p) {
        u8* px = s_pf.slot[s_pf.filled].px;
        memcpy(px + PF_DIRS_AT, p->dirs, 4096); memcpy(px + PF_MATS_AT, p->mats, 8192u * s_pf.lay->views); memcpy(px + PF_TABLE_AT, p->table, 4096);
    }
    AcquireSRWLockExclusive(&s_pf.lock);
    if (p) { s_pf.p = *p; s_pf.p_lay = s_pf.lay; s_pf.cur = s_pf.filled; s_pf.p_from = s_pf.from; }
    else { WriteRelease(&s_pf.want, 0); s_pf.passes = 0; s_pf.used = ReadAcquire(&s_pf.seq); }
    s_pf.have = p != NULL;
    ReleaseSRWLockExclusive(&s_pf.lock);
}
int rsx_live_draw_postfx_brightness(float out[64])
{
    AcquireSRWLockExclusive(&s_pf.lock);
    const int n = s_pf.bright_new;
    if (n) memcpy(out, s_pf.bright, sizeof(s_pf.bright));
    s_pf.bright_new = 0;
    ReleaseSRWLockExclusive(&s_pf.lock);
    return n;
}
void rsx_live_draw_guest_wrote_src(u32 ea) { s_pf.src_ea = ea; }

static u32 pf_to(D3D12_RESOURCE_BARRIER* b, int i, D3D12_RESOURCE_STATES state)
{
    if (i < 0 || pf_l->tex[i].state == state) return 0;
    memset(b, 0, sizeof *b);
    b->Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; b->Transition.pResource = pf_l->tex[i].r;
    b->Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b->Transition.StateBefore = pf_l->tex[i].state; b->Transition.StateAfter = state;
    pf_l->tex[i].state = state;
    return 1;
}
static void pf_barrier(ID3D12Resource* r, D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b)
{
    D3D12_RESOURCE_BARRIER t = {0};
    t.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; t.Transition.pResource = r;
    t.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES; t.Transition.StateBefore = a; t.Transition.StateAfter = b;
    g.list->lpVtbl->ResourceBarrier(g.list, 1, &t);
}
static void pf_copy(ID3D12Resource* dst, u32 x, u32 y, ID3D12Resource* src)
{
    D3D12_TEXTURE_COPY_LOCATION s = {0}, d = {0}; D3D12_BOX box = { 0, 0, 0, pf_l->w * PF_KO, pf_l->h * PF_KO, 1 };
    s.pResource = src; d.pResource = dst;
    g.list->lpVtbl->CopyTextureRegion(g.list, &d, x * PF_KO, y * PF_KO, 0, &s, &box);
}
/* Which view of the picture is uploaded from src_ea (anywhere in its first row); -1 = none. */
static int pf_view_at(u32 src_ea)
{
    const pf_layout* const l = s_pf.p_lay;
    if (!s_pf.have || !l) return -1;
    for (u32 v = 0; v < l->views; v++)
        if (src_ea - (s_pf.p.ea_picture + v * l->w * 4u * l->h) < l->w * 4u) return (int)v;
    return -1;
}
/* The list's state for the passes. */
static void pf_bind(int k, ID3D12Resource* layers)
{
    (void)k;
    g.list->lpVtbl->SetDescriptorHeaps(g.list, 1, &pf_l->heap);
    g_ld_list_epoch++;
    g.list->lpVtbl->SetComputeRootSignature(g.list, s_pf.rs);
    g.list->lpVtbl->SetComputeRootUnorderedAccessView(g.list, 4, s_pf.log->lpVtbl->GetGPUVirtualAddress(s_pf.log));
    g.list->lpVtbl->SetComputeRootShaderResourceView(g.list, 2, layers->lpVtbl->GetGPUVirtualAddress(layers));
}
/* light through DLSS into lit. 0: there is no picture of it. The list's state is gone either way. */
static int pf_dlss(float exposure)
{
    D3D12_RESOURCE_BARRIER b[2]; ID3D12Resource* const depth = ld_ups_depth();
    if (pf_to(b, pf_l->light, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE)) g.list->lpVtbl->ResourceBarrier(g.list, 1, b);
    if (depth) pf_barrier(depth, D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    ID3D12Resource* const light = pf_l->tex[pf_l->light].r;
    ups_opaque(g.list, light);
    ups_exposure(exposure);
    ID3D12Resource* out = ups_picture(g.list, light, depth);
    if (depth) pf_barrier(depth, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_DEPTH_WRITE);
    if (!out) return 0;                                    /* enlarge copies it as it is */
    if (pf_to(b, pf_l->lit, D3D12_RESOURCE_STATE_COPY_DEST)) g.list->lpVtbl->ResourceBarrier(g.list, 1, b);
    pf_barrier(out, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_SOURCE);
    g.list->lpVtbl->CopyResource(g.list, pf_l->tex[pf_l->lit].r, out);
    pf_barrier(out, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    return 1;
}
/* A view of the picture has come from guest address src_ea to x, y of surface si: run the passes on it. */
static void pf_run(u32 si, u32 x, u32 y, u32 h, u32 src_ea)
{
    surface_t* s = &g.surfaces[si];
    const int v = pf_view_at(src_ea);
    if (v < 0) return;
    pf_l = s_pf.p_lay;
    if (s->w < x + pf_l->w || s->h < y + pf_l->h || h < pf_l->h || s->k != PF_KO || (src_ea - s_pf.p.ea_picture) % (pf_l->w * 4u)) return;
    const int first = v == 0, last = (u32)v + 1u == pf_l->views;
    if (!first && s_pf.run_slot != s_pf.cur) return;                    /* the view before was not run */
    s_pf.run_slot = first ? s_pf.cur : -1;
    const int now = s_pf.now && s_pf.now_frame == s_ld_flips && pf_l->views == 1u;
    ID3D12Resource* const layers = now ? s_pf.now : s_pf.p_from >= 0 ? s_pf.ring[s_pf.p_from] : s_pf.layers;
    s_pf.p.ao[v][7] = s_pf.p.motion[v][7] = now || s_pf.p_from >= 0 ? 1.0f : 0.0f;   /* size and byte order: the card's own or the title's */
    const float view[4] = { (float)pf_l->w, (float)pf_l->h, (float)(v * (int)pf_l->h), (float)v };
    memcpy(&s_pf.p.ao[v][44], view, sizeof view); memcpy(&s_pf.p.motion[v][44], view, sizeof view); memcpy(&s_pf.p.mix[v][44], view, sizeof view);
    const rsx_postfx_params* const p = &s_pf.p;
    const int k = s_pf.cur;
    const int ups = pf_l->light >= 0 && pf_l->views == 1u && g_ups_on, lit = pf_l->light >= 0 && (ups || PF_K != PF_KO);
    s_pf.p.motion[v][26] = ups ? 1.0f : 0.0f;                                 /* numbers of ours in the stencil: */
    if (ups) ups_blur_matrices(s_pf.slot[k].px + PF_MATS_AT, s_pf.slot[k].px + PF_MATS_AT);
    D3D12_RESOURCE_BARRIER b[8];
    pf_barrier(s->tex, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_DEST);
    if (first && s_pf.p_from < 0 && !now) g.list->lpVtbl->CopyBufferRegion(g.list, s_pf.layers, 0, s_pf.slot[k].up, 0, PF_LAYERS);
    pf_barrier(layers, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    if (first) {
        pf_barrier(s_pf.log, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_DEST);
        g.list->lpVtbl->CopyBufferRegion(g.list, s_pf.log, 0, s_pf.slot[k].up, PF_ZERO_AT, 256);
        pf_barrier(s_pf.log, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    }

    pf_bind(k, layers);
    const D3D12_GPU_VIRTUAL_ADDRESS up = s_pf.slot[k].up->lpVtbl->GetGPUVirtualAddress(s_pf.slot[k].up);
    D3D12_GPU_DESCRIPTOR_HANDLE table;
    pf_l->heap->lpVtbl->GetGPUDescriptorHandleForHeapStart(pf_l->heap, &table);
    for (u32 i = 0; i < pf_l->n_pass; i++, table.ptr += 6u * g.srv_step) {
        const pf_pass* q = &pf_l->pass[i];
        if ((q->only & 3) && (q->only & 3) != (p->flare_on >> v & 1u ? 1 : 2)) continue;
        if ((q->only & 12) && !(q->only & 4) == lit) continue;
        if (q->shader == PF_ENLARGE && ups && pf_dlss(p->mix[v][0])) { pf_bind(k, layers); continue; }
        u32 n = 0;
        n += pf_to(b + n, q->t0, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        n += pf_to(b + n, q->t1, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        n += pf_to(b + n, q->t4, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        n += pf_to(b + n, q->u0, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        n += pf_to(b + n, q->u1, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        n += pf_to(b + n, q->f0, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        if (n) g.list->lpVtbl->ResourceBarrier(g.list, n, b);
        g.list->lpVtbl->SetPipelineState(g.list, s_pf.pso[q->shader]);
        const float* c = q->shader <= PF_JOIN ? p->ao[v] : q->shader <= PF_MOTION_BLUR ? p->motion[v] : q->shader == PF_MIX || q->shader == PF_MIX_LIT ? p->mix[v] : q->shader == PF_FLARE ? p->flare : q->shader == PF_FINAL ? p->fin[v] : NULL;
        if (c) g.list->lpVtbl->SetComputeRoot32BitConstants(g.list, 0, 48, c, 0);
        g.list->lpVtbl->SetComputeRootShaderResourceView(g.list, 3, up + (q->shader == PF_AO ? PF_DIRS_AT : q->shader == PF_MOTION ? PF_MATS_AT + 8192u * (u32)v : PF_TABLE_AT));
        g.list->lpVtbl->SetComputeRootDescriptorTable(g.list, 1, table);
        const pf_tex* o = &pf_l->tex[q->u0 >= 0 ? q->u0 : q->f0];
        if (q->shader == PF_MIX || q->shader == PF_MIX_LIT) g.list->lpVtbl->Dispatch(g.list, pf_l->w * PF_KO / 16u, pf_l->h * PF_KO / 22u, 1);
        else if (q->shader == PF_MOTION_MAX) g.list->lpVtbl->Dispatch(g.list, o->w, o->h, 1);
        else g.list->lpVtbl->Dispatch(g.list, (o->w + 7u) / 8u, (o->h + 7u) / 8u, 1);
    }
    if (last) {
        pf_barrier(s_pf.log, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
        g.list->lpVtbl->CopyBufferRegion(g.list, s_pf.slot[k].back, 0, s_pf.log, 0, 256);
        pf_barrier(s_pf.log, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    }
    if (pf_to(b, pf_l->fin, D3D12_RESOURCE_STATE_COPY_SOURCE)) g.list->lpVtbl->ResourceBarrier(g.list, 1, b);
    pf_copy(s->tex, x, y, pf_l->tex[pf_l->fin].r);
    if (pf_l->extra >= 0) hdr_light(&pf_l->tex[pf_l->extra], si);
    pf_barrier(s->tex, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_RENDER_TARGET);
    pf_barrier(layers, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
    if (ups) ups_picture_done(g.list, rtv_handle(LD_SWAP_BUFFERS + si), pf_l->w * PF_KO, pf_l->h * PF_KO);
    if (g_ups_on) ups_scene_over();
    ID3D12DescriptorHeap* heaps[] = {g.srv_heap, g.smp_heap};
    g.list->lpVtbl->SetDescriptorHeaps(g.list, 2, heaps);
    s_pf.slot[k].fence = g.fence_value + 1u; s_pf.slot[k].out = last; s_pf.slot[k].w = pf_l->w;   /* signalled by the next submit or flush */
    ld_surface_note_write(si, LD_SURFACE_WRITE_OTHER);
    if (s_pf.runs++ == 0) fprintf(stderr, "[postfx] first picture done on the card, surface %u\n", si);
}
static void pf_layer_put(ID3D12Resource* to, u32 l, ID3D12Resource* res, D3D12_RESOURCE_STATES state, DXGI_FORMAT fmt, u32 k, u32 x, u32 y, u32 dx, u32 dy, u32 wt, u32 h, u32 lw, u32 lh, u32 dst_pitch)
{
    D3D12_TEXTURE_COPY_LOCATION src = {0}, dst = {0};
    src.pResource = res; dst.pResource = to; dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    dst.PlacedFootprint.Offset = (UINT64)l * PF_LAYER * k * k;
    dst.PlacedFootprint.Footprint.Format = fmt; dst.PlacedFootprint.Footprint.Width = lw * k;
    dst.PlacedFootprint.Footprint.Height = lh * k; dst.PlacedFootprint.Footprint.Depth = 1;
    dst.PlacedFootprint.Footprint.RowPitch = dst_pitch * k;
    D3D12_BOX box = { x * k, y * k, 0, (x + wt) * k, (y + h) * k, 1 };
    if (state != D3D12_RESOURCE_STATE_COPY_SOURCE) pf_barrier(res, state, D3D12_RESOURCE_STATE_COPY_SOURCE);
    g.list->lpVtbl->CopyTextureRegion(g.list, &dst, dx * k, dy * k, 0, &src, &box);
    if (state != D3D12_RESOURCE_STATE_COPY_SOURCE) pf_barrier(res, D3D12_RESOURCE_STATE_COPY_SOURCE, state);
}
/* With DLSS the passes work on the scene that has just been drawn, as Calypso does, not on the title's copies: those are of
 * the frame before (A and the depth go out only after the picture is up), and DLSS needs picture, depth and motion of one
 * frame. Called when the title is about to put its finished picture over the scene. */
static void pf_take_now(u32 src_ea)
{
    if (!pf_ups_wanted() || s_pf.now_frame == s_ld_flips || ReadAcquire(&s_pf.state) != 2 || pf_view_at(src_ea) != 0 || s_pf.p_lay->views != 1u) return;
    static const u32 at[3] = { 0xAB0000u, 0x1190000u, 0x1BE0000u };
    int s[3] = { -1, -1, -1 }; u32 z = ~0u;
    for (u32 i = 0; i < g.n_surfaces; i++)
        for (int j = 0; j < 3; j++) {
            const surface_t* c = &g.surfaces[i];
            if (c->tex && !c->location && c->offset == at[j] && c->w == PF_W && c->h >= PF_H && c->k == PF_K &&
                c->fmt == (j == 2 ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R8G8B8A8_UNORM)) s[j] = (int)i;
        }
    for (u32 i = 0; i < g.n_zdepths; i++) if (g.zdepths[i].tex && !g.zdepths[i].location && g.zdepths[i].offset == 0x1870000u && g.zdepths[i].k == PF_K) z = i;
    if (s[0] < 0 || s[1] < 0 || s[2] < 0 || z == ~0u || !ld_guest_zeta_ready(z)) return;
    if (!s_pf.now) {
        D3D12_RESOURCE_DESC d; s_pf.ring[0]->lpVtbl->GetDesc(s_pf.ring[0], &d);
        D3D12_HEAP_PROPERTIES hp = {0}; hp.Type = D3D12_HEAP_TYPE_DEFAULT;
        if (FAILED(g.dev->lpVtbl->CreateCommittedResource(g.dev, &hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COPY_DEST, NULL, &IID_ID3D12Resource, (void**)&s_pf.now))) { s_pf.now = NULL; return; }
    }
    for (u32 l = 0; l < 2u; l++) pf_layer_put(s_pf.now, l, g.surfaces[s[l]].tex, D3D12_RESOURCE_STATE_RENDER_TARGET, DXGI_FORMAT_R8G8B8A8_UNORM, PF_K, 0, 0, 0, 0, PF_W, PF_H, PF_W, PF_H, PF_W * 4u);
    pf_layer_put(s_pf.now, 2u, g.zdepths[z].pack, g.zdepths[z].pack_state, DXGI_FORMAT_R8G8B8A8_UNORM, PF_K, 0, 0, 0, 0, PF_W, PF_H, PF_W, PF_H, PF_W * 4u);
    pf_layer_put(s_pf.now, 3u, g.surfaces[s[2]].tex, D3D12_RESOURCE_STATE_RENDER_TARGET, DXGI_FORMAT_R16G16B16A16_FLOAT, PF_K, 0, 0, 0, 0, PF_W / 2u, PF_H / 2u, PF_W / 2u, PF_H / 2u, PF_W * 4u);
    if (s_pf.now_frame == 0u) fprintf(stderr, "[postfx] on the scene of the same frame from frame %u on\n", g_ld_frames);
    s_pf.now_frame = s_ld_flips;
}
/* RSX thread. The title copies wt x h pixels at x, y of `res` to its main memory at
 * dst_ea: when that is one of the layers, a copy on the card does. 0 = not handled. */
static int pf_layer_copy(int kind, u32 index, ID3D12Resource* res, u32 x, u32 y, u32 wt, u32 h, u32 dst_ea, u32 dst_pitch)
{
    const u32 layer = dst_pitch * PF_H;                     /* bytes of a full-size one */
    if (!s_pf.ea[0] || dst_pitch != s_pf.ea_w * 4u) return 0;
    u32 l = 0;
    while (l < 4u && (dst_ea < s_pf.ea[l] || dst_ea >= s_pf.ea[l] + (l == 3u ? layer / 2u : layer))) l++;
    if (l == 4u || (kind == 2) != (l == 2u)) return 0;
    /* One frame's copies go one way or the other, never half and half. */
    if (s_pf.frame != g_ld_frames) { s_pf.frame = g_ld_frames; s_pf.got = 0; s_pf.set_on = ReadAcquire(&s_pf.want) != 0; }
    if (!s_pf.set_on) return 0;
    const DXGI_FORMAT fmt = kind == 2 ? DXGI_FORMAT_R8G8B8A8_UNORM : g.surfaces[index].fmt;
    if (fmt != (l == 3u ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R8G8B8A8_UNORM)) return 0;
    const u32 texel = l == 3u ? 8u : 4u, off = dst_ea - s_pf.ea[l], dx = off % dst_pitch / texel, dy = off / dst_pitch;
    const u32 lw = dst_pitch / texel, lh = l == 3u ? PF_H / 2u : PF_H;
    if (dx + wt > lw || dy + h > lh || (kind == 2 && !ld_guest_zeta_ready(index))) return 0;
    if (kind == 2) res = g.zdepths[index].pack;
    if (!s_pf.got) s_pf.at = (u32)(s_pf.seq + 1) % PF_SLOTS;
    const D3D12_RESOURCE_STATES state = kind == 2 ? g.zdepths[index].pack_state : D3D12_RESOURCE_STATE_RENDER_TARGET;
    const u32 k = ld_guest_src_scale(kind, index);
    if (k != PF_K) return 0;
    pf_layer_put(s_pf.ring[s_pf.at], l, res, state, fmt, k, x, y, dx, dy, wt, h, lw, lh, dst_pitch);
    s_pf.got += wt * h * texel;
    if (s_pf.got >= layer * 3u + layer / 2u) {
        s_pf.got = 0; s_pf.ring_w[s_pf.at] = dst_pitch / 4u;
        InterlockedIncrement(&s_pf.seq);
        if (s_pf.direct++ == 0) fprintf(stderr, "[postfx] the layers stay on the card (frame %u)\n", g_ld_frames);
    }
    return 1;
}
static int pf_direct(void) { return ReadAcquire(&s_pf.want) != 0; }
/* The rectangle about to be uploaded is a picture the passes will replace. */
static int pf_replaces(u32 si, u32 h, u32 src_ea)
{
    const surface_t* s = &g.surfaces[si];
    const pf_layout* const l = s_pf.p_lay;
    return ReadAcquire(&s_pf.want) && s->fmt == DXGI_FORMAT_R8G8B8A8_UNORM && pf_view_at(src_ea) >= 0 && s->w >= l->w && h >= l->h;
}
/* Split screen: one of its views is what comes from src_ea. */
static int pf_split_view(u32 src_ea) { return ReadAcquire(&s_pf.state) == 2 && s_pf.p_lay && s_pf.p_lay->views > 1u ? pf_view_at(src_ea) : -1; }
static void ld_postfx_uploaded(u32 si, u32 x, u32 y, u32 h, u32 src_ea)
{
    if (ReadAcquire(&s_pf.state) != 2) return;
    AcquireSRWLockExclusive(&s_pf.lock);
    pf_run(si, x, y, h, src_ea);
    if (s_pf.p_lay && s_pf.p_lay->views == 1u && pf_view_at(src_ea) == 0) ld_over_begins();
    ReleaseSRWLockExclusive(&s_pf.lock);
}
