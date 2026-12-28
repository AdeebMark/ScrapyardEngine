#ifndef RSX_OVERLAY_H
#define RSX_OVERLAY_H
/* A small picture of the host's over the finished frame (the performance display), and the numbers it is made
 * from; a second one in the middle of the screen, over everything (the host's settings menu); and a message that slides in at the right. Included once, by
 * rsx_live_draw.c.
 *
 * The host draws the picture on a thread of its own and hands it over with rsx_live_draw_overlay_set; the thread
 * that presents copies it to the card when it is new and draws one rectangle. Off costs one read a frame. */
#define OV_FRAMES 32768u                   /* frame times kept; half of them can be read: 30 s at up to 546 frames a second */
static struct {
    volatile LONG level;                   /* 0 off, 1 and up as the host means them; -1 = not asked yet */
    volatile LONG ready;                   /* pipeline made (by the host's thread) */
    SRWLOCK make; ID3D12RootSignature* rs; ID3D12PipelineState* pso;
    volatile LONG menu;                    /* 1 = the second picture is to be seen */
    LONGLONG last; volatile LONG head; float ms[OV_FRAMES];
} s_ov = { .level = -1, .make = SRWLOCK_INIT };
typedef struct {
    SRWLOCK lock; u8* px; u32 w, h, cap; int corner; float shade; u32 serial;      /* the newest picture: RGBA, colour times alpha */
    u32 shown, tw, th;                     /* the one on the card */
    ID3D12DescriptorHeap* heap; ID3D12Resource *tex, *up; u8* map;
} ov_picture;
static ov_picture s_ov_pic[5] = { { .lock = SRWLOCK_INIT }, { .lock = SRWLOCK_INIT }, { .lock = SRWLOCK_INIT }, { .lock = SRWLOCK_INIT }, { .lock = SRWLOCK_INIT } };      /* the performance display, the menu, the crosshair, a message at the side, chat and voices */
static volatile LONG s_ov_talk;            /* 1 = the last is to be seen */
static struct { volatile LONG on; volatile LONGLONG from; float secs; } s_ov_award;      /* the message: since when it is to be seen (0 = from the next frame), and how long */
static volatile LONG s_ov_aim;             /* 1 = the third is to be seen */

static LONG ov_level(void)
{
    if (s_ov.level < 0) { const char* e = getenv("RSX_SHOW_FPS"); const int v = e ? atoi(e) : 0; s_ov.level = v < 0 ? 0 : v > 2 ? 2 : v; }
    return s_ov.level;
}
int  rsx_live_draw_overlay_level(void) { return (int)ov_level(); }
void rsx_live_draw_toggle_fps(void) { s_ov.level = (ov_level() + 1) % 3; }      /* F10: off, small, full */
void rsx_live_draw_overlay_set_level(int level) { s_ov.level = level < 0 ? 0 : level > 2 ? 2 : level; }
void rsx_live_draw_output_size(u32* w, u32* h) { *w = s_out_w; *h = s_out_h; }

/* Every frame that was shown; also with the display off, so that it has numbers the moment it opens. */
static void ov_frame_shown(void)
{
    LARGE_INTEGER q, f; QueryPerformanceCounter(&q);
    static double k; if (k == 0.0) { QueryPerformanceFrequency(&f); k = 1e3 / (double)f.QuadPart; }
    if (s_ov.last) { s_ov.ms[(u32)s_ov.head % OV_FRAMES] = (float)((double)(q.QuadPart - s_ov.last) * k); InterlockedIncrement(&s_ov.head); }
    s_ov.last = q.QuadPart;
}
/* The newest frame times, newest first, in ms. Returns how many. */
u32 rsx_live_draw_frame_times(float* out, u32 most)
{
    const u32 head = (u32)s_ov.head; u32 n = head < OV_FRAMES / 2u ? head : OV_FRAMES / 2u;   /* the older half is being overwritten */
    if (n > most) n = most;
    for (u32 i = 0; i < n; i++) out[i] = s_ov.ms[(head - 1u - i) % OV_FRAMES];
    return n;
}
/* How many there were since the start: a reader of the times above knows from it how many are new. */
u32 rsx_live_draw_frame_count(void) { return (u32)s_ov.head; }
/* Which card draws: its LUID, 0 = none yet. */
u64 rsx_live_draw_card(void) { LUID l; if (!g.dev) return 0; g.dev->lpVtbl->GetAdapterLuid(g.dev, &l); return (u64)(u32)l.HighPart << 32 | l.LowPart; }
/* Graphics memory this program uses, in bytes. */
int rsx_live_draw_video_memory(u64* used)
{
    static IDXGIAdapter3* a;
    if (!g.dev) return 0;
    if (!a) {
        IDXGIFactory4* f = NULL; LUID luid; g.dev->lpVtbl->GetAdapterLuid(g.dev, &luid);
        if (FAILED(CreateDXGIFactory1(&IID_IDXGIFactory4, (void**)&f))) return 0;
        if (FAILED(f->lpVtbl->EnumAdapterByLuid(f, luid, &IID_IDXGIAdapter3, (void**)&a))) a = NULL;
        f->lpVtbl->Release(f);
        if (!a) return 0;
    }
    DXGI_QUERY_VIDEO_MEMORY_INFO m;
    if (FAILED(a->lpVtbl->QueryVideoMemoryInfo(a, 0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &m))) return 0;
    *used = m.CurrentUsage;
    return 1;
}

static int ov_prepare(void)
{
    static const char text[] =
        "Texture2D<float4> t : register(t0);\n"
        "float4 vs(uint i : SV_VertexID) : SV_Position { float2 q = float2((i << 1) & 2, i & 2); return float4(q * float2(2, -2) + float2(-1, 1), 0, 1); }\n"
        "cbuffer C : register(b0) { int2 o, size; float shade; int from; };\n"
        "float4 ps(float4 p : SV_Position) : SV_Target { int2 q = int2(p.xy) - o; if (any(q < 0) || any(q >= size)) return float4(float3(16, 18, 20) / 255 * shade, shade); return t.Load(int3(q.x + from, q.y, 0)); }\n";
    ID3DBlob *vs = NULL, *ps = NULL, *sig = NULL, *err = NULL; int ok = 0;
    D3D12_DESCRIPTOR_RANGE range = {0}; range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV; range.NumDescriptors = 1;
    D3D12_ROOT_PARAMETER p[2] = {0};
    p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; p[0].Constants.Num32BitValues = 6;
    p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; p[1].DescriptorTable.NumDescriptorRanges = 1; p[1].DescriptorTable.pDescriptorRanges = &range;
    D3D12_ROOT_SIGNATURE_DESC rd = {0}; rd.NumParameters = 2; rd.pParameters = p;
    if (FAILED(D3D12SerializeRootSignature(&rd, D3D_ROOT_SIGNATURE_VERSION_1, &sig, &err))) goto out;
    if (FAILED(g.dev->lpVtbl->CreateRootSignature(g.dev, 0, sig->lpVtbl->GetBufferPointer(sig), sig->lpVtbl->GetBufferSize(sig), &IID_ID3D12RootSignature, (void**)&s_ov.rs))) goto out;
    if (FAILED(D3DCompile(text, sizeof text - 1, "overlay", NULL, NULL, "vs", "vs_5_0", 0, 0, &vs, &err)) ||
        FAILED(D3DCompile(text, sizeof text - 1, "overlay", NULL, NULL, "ps", "ps_5_0", 0, 0, &ps, &err))) goto out;
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d = {0};
    d.pRootSignature = s_ov.rs;
    d.VS.pShaderBytecode = vs->lpVtbl->GetBufferPointer(vs); d.VS.BytecodeLength = vs->lpVtbl->GetBufferSize(vs);
    d.PS.pShaderBytecode = ps->lpVtbl->GetBufferPointer(ps); d.PS.BytecodeLength = ps->lpVtbl->GetBufferSize(ps);
    D3D12_RENDER_TARGET_BLEND_DESC* b = &d.BlendState.RenderTarget[0];
    b->BlendEnable = TRUE; b->SrcBlend = b->SrcBlendAlpha = D3D12_BLEND_ONE; b->DestBlend = b->DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
    b->BlendOp = b->BlendOpAlpha = D3D12_BLEND_OP_ADD; b->RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    d.SampleMask = 0xFFFFFFFFu; d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID; d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE; d.NumRenderTargets = 1; d.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM; d.SampleDesc.Count = 1;
    if (FAILED(g.dev->lpVtbl->CreateGraphicsPipelineState(g.dev, &d, &IID_ID3D12PipelineState, (void**)&s_ov.pso))) goto out;
    D3D12_DESCRIPTOR_HEAP_DESC hd = {0}; hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV; hd.NumDescriptors = 1; hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    ok = 1;
    for (int i = 0; i < 5; i++) ok = ok && SUCCEEDED(g.dev->lpVtbl->CreateDescriptorHeap(g.dev, &hd, &IID_ID3D12DescriptorHeap, (void**)&s_ov_pic[i].heap));
out:
    if (!ok) fprintf(stderr, "[overlay] not possible: %s\n", err ? (const char*)err->lpVtbl->GetBufferPointer(err) : "device");
    if (vs) vs->lpVtbl->Release(vs); if (ps) ps->lpVtbl->Release(ps); if (sig) sig->lpVtbl->Release(sig); if (err) err->lpVtbl->Release(err);
    return ok;
}

static int ov_take(ov_picture* o, const void* rgba, u32 w, u32 h, int corner, float shade)
{
    if (!g.ready || s_ov.ready < 0 || !w || !h || w > 4096u || h > 4096u) return 0;
    if (!s_ov.ready) {      /* two threads may come at once */
        AcquireSRWLockExclusive(&s_ov.make);
        if (!s_ov.ready) InterlockedExchange(&s_ov.ready, ov_prepare() ? 1 : -1);
        ReleaseSRWLockExclusive(&s_ov.make);
        if (s_ov.ready < 0) return 0;
    }
    AcquireSRWLockExclusive(&o->lock);
    if (w * h * 4u > o->cap) { u8* n = (u8*)realloc(o->px, w * h * 4u); if (n) { o->px = n; o->cap = w * h * 4u; } }
    const int ok = w * h * 4u <= o->cap;
    if (ok) { memcpy(o->px, rgba, w * h * 4u); o->w = w; o->h = h; o->corner = corner; o->shade = shade; o->serial++; }
    ReleaseSRWLockExclusive(&o->lock);
    return ok;
}
/* The host's thread: a new picture (RGBA, colour already times alpha). corner: 0 top left, 1 top right, 2 bottom
 * left, 3 bottom right. Returns 0 when the renderer is not up (try again later) or cannot do it. */
int rsx_live_draw_overlay_set(const void* rgba, u32 w, u32 h, int corner) { return ov_take(&s_ov_pic[0], rgba, w, h, corner, 0.0f); }
/* The menu: in the middle; shade (0 to 1) darkens the screen around it. */
int  rsx_live_draw_menu_set(const void* rgba, u32 w, u32 h, float shade) { return ov_take(&s_ov_pic[1], rgba, w, h, 4, shade); }
/* The crosshair: two pictures side by side, w x h each; the right one is for state 1. Where: rsx_live_draw_aim_at. */
int  rsx_live_draw_aim_set(const void* rgba, u32 w, u32 h) { return ov_take(&s_ov_pic[2], rgba, w * 2u, h, 5, 0.0f); }
u32  rsx_live_draw_aim_height(void) { u32 x, y, w, h = 0; if (g.dev && s_out_h) ld_output_rect(&x, &y, &w, &h); return h; }      /* of the picture in the window, 0 = not yet */
void rsx_live_draw_aim_on(int on) { InterlockedExchange(&s_ov_aim, on != 0); }
void rsx_live_draw_menu_on(int on) { InterlockedExchange(&s_ov.menu, on != 0); }
/* Chat and voices: at the left, its lower end two thirds down. */
int  rsx_live_draw_talk_set(const void* rgba, u32 w, u32 h) { return ov_take(&s_ov_pic[4], rgba, w, h, 7, 0.0f); }
void rsx_live_draw_talk_on(int on) { InterlockedExchange(&s_ov_talk, on != 0); }
/* A message (a trophy): comes in from the right, stays, goes out again. One at a time: ask whether the last one is gone. */
int  rsx_live_draw_award_show(const void* rgba, u32 w, u32 h, float secs)
{
    if (s_ov_award.on || !ov_take(&s_ov_pic[3], rgba, w, h, 6, 0.0f)) return 0;
    s_ov_award.secs = secs; s_ov_award.from = 0; InterlockedExchange(&s_ov_award.on, 1); return 1;
}
int  rsx_live_draw_award_on(void) { return (int)s_ov_award.on; }

/* The picture on the card. The last present waited for the card: nothing in flight reads it. */
static int ov_upload(ov_picture* o)
{
    int ok = 1;
    AcquireSRWLockExclusive(&o->lock);
    if (o->serial != o->shown) {
        const u32 w = o->w, h = o->h, pitch = (w * 4u + 255u) & ~255u;
        if (w != o->tw || h != o->th || !o->tex) {
            if (o->tex) { o->tex->lpVtbl->Release(o->tex); o->tex = NULL; }
            if (o->up) { o->up->lpVtbl->Release(o->up); o->up = NULL; }
            D3D12_HEAP_PROPERTIES hp = {0}; hp.Type = D3D12_HEAP_TYPE_DEFAULT;
            D3D12_RESOURCE_DESC rd = {0}; rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; rd.Width = w; rd.Height = h; rd.DepthOrArraySize = 1; rd.MipLevels = 1;
            rd.Format = DXGI_FORMAT_R8G8B8A8_UNORM; rd.SampleDesc.Count = 1;
            ok = SUCCEEDED(g.dev->lpVtbl->CreateCommittedResource(g.dev, &hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, NULL, &IID_ID3D12Resource, (void**)&o->tex));
            hp.Type = D3D12_HEAP_TYPE_UPLOAD; rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; rd.Width = (u64)pitch * h; rd.Height = 1; rd.Format = DXGI_FORMAT_UNKNOWN; rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            ok = ok && SUCCEEDED(g.dev->lpVtbl->CreateCommittedResource(g.dev, &hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_GENERIC_READ, NULL, &IID_ID3D12Resource, (void**)&o->up));
            const D3D12_RANGE none = {0};
            ok = ok && SUCCEEDED(o->up->lpVtbl->Map(o->up, 0, &none, (void**)&o->map));
            o->tw = ok ? w : 0; o->th = ok ? h : 0;
            if (ok) {
                D3D12_CPU_DESCRIPTOR_HANDLE c; o->heap->lpVtbl->GetCPUDescriptorHandleForHeapStart(o->heap, &c);
                g.dev->lpVtbl->CreateShaderResourceView(g.dev, o->tex, NULL, c);
            }
        }
        if (ok) {
            for (u32 y = 0; y < h; y++) memcpy(o->map + (size_t)y * pitch, o->px + (size_t)y * w * 4u, w * 4u);
            ld_barrier(o->tex, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
            D3D12_TEXTURE_COPY_LOCATION dst = {0}, src = {0};
            dst.pResource = o->tex; dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            src.pResource = o->up; src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            src.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM; src.PlacedFootprint.Footprint.Width = w; src.PlacedFootprint.Footprint.Height = h;
            src.PlacedFootprint.Footprint.Depth = 1; src.PlacedFootprint.Footprint.RowPitch = pitch;
            g.list->lpVtbl->CopyTextureRegion(g.list, &dst, 0, 0, 0, &src, NULL);
            ld_barrier(o->tex, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            o->shown = o->serial;
        }
    }
    ReleaseSRWLockExclusive(&o->lock);
    return ok && o->tex;
}

/* Over the finished back buffer, which is in PRESENT state. */
static void ov_draw(u32 bbi, ov_picture* p)
{
    if (s_ov.ready <= 0 || !p->serial || !ov_upload(p)) return;
    const u32 w = p->corner == 5 ? p->tw / 2u : p->tw, h = p->th, edge = p->corner >= 4 ? 0 : s_out_h / 60u; const int corner = p->corner;
    LONG x, y; int from = 0;
    if (corner == 5) {
        u32 ox, oy, ow, oh; ld_output_rect(&ox, &oy, &ow, &oh);
        const float px = s_aim_now.x * (float)ow, py = s_aim_now.y * (float)oh; if (!(px > -4096.0f && px < 65536.0f && py > -4096.0f && py < 65536.0f)) return;
        x = (LONG)ox + (LONG)floorf(px - (float)w * 0.5f + 0.5f); y = (LONG)oy + (LONG)floorf(py - (float)h * 0.5f + 0.5f); from = s_aim_now.state ? (int)w : 0;
    } else if (corner == 7) {
        const u32 low = s_out_h * 64u / 100u; if (h > low || w > s_out_w) return;
        x = (LONG)(s_out_h / 60u); y = (LONG)(low - h);
    } else if (corner == 6) {
        LARGE_INTEGER q, f; QueryPerformanceCounter(&q); QueryPerformanceFrequency(&f); if (!s_ov_award.from) s_ov_award.from = q.QuadPart;
        const float t = (float)((double)(q.QuadPart - s_ov_award.from) / (double)f.QuadPart), end = s_ov_award.secs, slide = 0.35f, gap = (float)(s_out_h / 60u);
        if (t >= end) { InterlockedExchange(&s_ov_award.on, 0); return; }
        float away = t < slide ? 1.0f - t / slide : t > end - slide ? 1.0f - (end - t) / slide : 0.0f; away = t < slide ? away * away * away : away * away;
        const ov_picture* perf = &s_ov_pic[0]; const int under = ov_level() > 0 && perf->corner == 1 && s_over_hidden != 1 ? (int)perf->th + (int)gap : 0;      /* below the performance display */
        x = (LONG)((float)s_out_w - ((float)w + gap) * (1.0f - away)); y = (LONG)gap + under;
        if (x >= (LONG)s_out_w) return;
    } else {
    if (w + 2u * edge > s_out_w || h + 2u * edge > s_out_h) return;
    x = (LONG)(corner == 4 ? (s_out_w - w) / 2u : corner & 1 ? s_out_w - edge - w : edge), y = (LONG)(corner == 4 ? (s_out_h - h) / 2u : corner & 2 ? s_out_h - edge - h : edge);
    }
    ld_barrier(g.backbuf[bbi], D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
    D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtv_handle(bbi);
    D3D12_GPU_DESCRIPTOR_HANDLE t; p->heap->lpVtbl->GetGPUDescriptorHandleForHeapStart(p->heap, &t);
    struct { LONG at[2], size[2]; float shade; int from; } c = { { x, y }, { (LONG)w, (LONG)h }, p->shade, from };
    g.list->lpVtbl->OMSetRenderTargets(g.list, 1, &rtv, FALSE, NULL);
    g.list->lpVtbl->SetDescriptorHeaps(g.list, 1, &p->heap);
    g.list->lpVtbl->SetGraphicsRootSignature(g.list, s_ov.rs);
    g.list->lpVtbl->SetPipelineState(g.list, s_ov.pso);
    g_ld_list_epoch++;
    g.list->lpVtbl->SetGraphicsRoot32BitConstants(g.list, 0, 6, &c, 0);
    g.list->lpVtbl->SetGraphicsRootDescriptorTable(g.list, 1, t);
    const D3D12_VIEWPORT vp = { 0.0f, 0.0f, (float)s_out_w, (float)s_out_h, 0.0f, 1.0f };
    const D3D12_RECT sc = p->shade > 0.0f ? (D3D12_RECT){ 0, 0, (LONG)s_out_w, (LONG)s_out_h } : (D3D12_RECT){ x, y, x + (LONG)w, y + (LONG)h };
    g.list->lpVtbl->RSSetViewports(g.list, 1, &vp);
    g.list->lpVtbl->RSSetScissorRects(g.list, 1, &sc);
    g.list->lpVtbl->IASetPrimitiveTopology(g.list, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    g.list->lpVtbl->DrawInstanced(g.list, 3, 1, 0, 0);
    ld_barrier(g.backbuf[bbi], D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
}
static void ld_draw_overlay(u32 bbi) { if (ov_level() > 0 && s_over_hidden != 1) ov_draw(bbi, &s_ov_pic[0]); }
static void ld_draw_aim(u32 bbi) { if (s_ov_aim && s_aim_now.on && !s_over_hidden) ov_draw(bbi, &s_ov_pic[2]); }
static void ld_draw_talk(u32 bbi) { if (s_ov_talk && !s_over_hidden) ov_draw(bbi, &s_ov_pic[4]); }
static void ld_draw_menu(u32 bbi) { if (s_ov.menu) ov_draw(bbi, &s_ov_pic[1]); }
static void ld_draw_award(u32 bbi) { static int first; if (!first) { first = 1; fprintf(stderr, "[live-draw] first picture on the screen\n"); } if (!s_ov_award.on) return; if (s_over_hidden) s_ov_award.from = 0; else ov_draw(bbi, &s_ov_pic[3]); }      /* photo mode: afterwards */
#endif
