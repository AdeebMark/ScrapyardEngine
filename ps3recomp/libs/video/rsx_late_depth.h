/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The world in front of what is drawn over the finished picture, while the scene is smaller than the picture (an upscaler;
 * part of rsx_live_draw.c).
 *
 * A few things are drawn after the scene, straight into the picture, and still tested against the scene's depth: in Twisted
 * Metal the shock wave of an explosion (0x5BB8C0, a ball that bends the picture behind it) seen from outside the ball. With
 * an upscaler the scene's depth buffer has the scene's size, and a draw reaches no further than its depth buffer, so such a
 * draw needs one of the picture's size: without it the wave of an explosion behind a house went over the house.
 *
 * It is made when the first such draw of a frame comes: every pixel of the picture gets the depth of the scene's pixel that
 * covers it, the upscaler's shift of this frame taken back. What the draws write into it lasts until the next frame. This goes
 * by what a draw asks for, not by its program. LD_LATE_DEPTH=0: such draws are not tested. */
#define LD_LATE_DEPTH (1u + MAX_SURFACES)           /* its place among the depth views: behind the shared one and one per surface */

static const char ld_over_text[] =
    "Texture2D<float> scene : register(t0);\n"
    "cbuffer place : register(b0) { float2 scale, shift; int2 edge; };\n"
    "void corner(uint n : SV_VertexID, out float4 at : SV_Position) { at = float4((n & 1) * 4.0 - 1.0, 1.0 - (n >> 1) * 4.0, 0, 1); }\n"
    "void depth(float4 at : SV_Position, out float z : SV_Depth)\n"
    "{\n"
    "    const int2 from = int2(max(mad(at.xy, scale, shift), 0.0));\n"
    "    z = scene.Load(int3(min(from, edge), 0));\n"
    "}\n";
typedef struct { float scale[2], shift[2]; int edge[2]; } ld_over_place;      /* as in the text */
static struct {
    enum { LD_OVER_NEW, LD_OVER_READY, LD_OVER_OFF } state;
    ID3D12RootSignature* inputs; ID3D12PipelineState* copy;
    ID3D12Resource* depth; u32 w, h;
    u32 made_in;                                    /* the frame + 1 whose depth is in it; 0 = none yet */
    int told;
} s_over;

static ID3DBlob* ld_over_compile(const char* entry, const char* target)
{
    ID3DBlob *code = NULL, *said = NULL;
    if (D3DCompile(ld_over_text, strlen(ld_over_text), "depth over the picture", NULL, NULL, entry, target, 0, 0, &code, &said) < 0) {
        fprintf(stderr, "[scale] depth for the picture, %s: %s\n", entry, said ? (const char*)said->lpVtbl->GetBufferPointer(said) : "does not compile");
        code = NULL;
    }
    if (said) said->lpVtbl->Release(said);
    return code;
}
static int ld_over_inputs(void)
{
    D3D12_DESCRIPTOR_RANGE scene = { .RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 1 };
    const D3D12_ROOT_PARAMETER in[] = {
        { .ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, .DescriptorTable = { 1, &scene }, .ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL },
        { .ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, .Constants = { 0, 0, sizeof(ld_over_place) / 4u }, .ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL } };
    const D3D12_ROOT_SIGNATURE_DESC all = { .NumParameters = 2, .pParameters = in };
    ID3DBlob *packed = NULL, *said = NULL; int ok = 0;
    if (D3D12SerializeRootSignature(&all, D3D_ROOT_SIGNATURE_VERSION_1, &packed, &said) >= 0) {
        ok = g.dev->lpVtbl->CreateRootSignature(g.dev, 0, packed->lpVtbl->GetBufferPointer(packed), packed->lpVtbl->GetBufferSize(packed),
                                                &IID_ID3D12RootSignature, (void**)&s_over.inputs) >= 0;
        packed->lpVtbl->Release(packed);
    }
    if (said) said->lpVtbl->Release(said);
    return ok;
}
static int ld_over_pipeline(void)
{
    ID3DBlob* const corner = ld_over_compile("corner", "vs_5_0"); ID3DBlob* const depth = corner ? ld_over_compile("depth", "ps_5_0") : NULL; HRESULT made = E_FAIL;
    if (depth) {
        const D3D12_GRAPHICS_PIPELINE_STATE_DESC what = {
            .pRootSignature = s_over.inputs,
            .VS = { corner->lpVtbl->GetBufferPointer(corner), corner->lpVtbl->GetBufferSize(corner) },
            .PS = { depth->lpVtbl->GetBufferPointer(depth), depth->lpVtbl->GetBufferSize(depth) },
            .RasterizerState = { .FillMode = D3D12_FILL_MODE_SOLID, .CullMode = D3D12_CULL_MODE_NONE },
            .DepthStencilState = { .DepthEnable = TRUE, .DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS },
            .PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, .DSVFormat = DXGI_FORMAT_D32_FLOAT_S8X24_UINT,
            .SampleMask = UINT_MAX, .SampleDesc = { 1, 0 } };
        made = g.dev->lpVtbl->CreateGraphicsPipelineState(g.dev, &what, &IID_ID3D12PipelineState, (void**)&s_over.copy);
        if (made < 0) fprintf(stderr, "[scale] no pipeline for the picture's depth: 0x%08lX\n", (unsigned long)made);
        depth->lpVtbl->Release(depth);
    }
    if (corner) corner->lpVtbl->Release(corner);
    return made >= 0;
}
/* The buffer, as large as the picture; it is made again when that changes. */
static int ld_over_buffer(u32 w, u32 h)
{
    if (s_over.depth && s_over.w == w && s_over.h == h) return 1;
    if (s_over.depth) retire_texture(s_over.depth);
    s_over.depth = NULL; s_over.made_in = 0; s_over.w = w; s_over.h = h;
    const D3D12_HEAP_PROPERTIES card = { .Type = D3D12_HEAP_TYPE_DEFAULT };
    const D3D12_CLEAR_VALUE far_away = { .Format = DXGI_FORMAT_D32_FLOAT_S8X24_UINT, .DepthStencil = { 1.0f, 0 } };
    const D3D12_RESOURCE_DESC what = { .Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = w, .Height = h, .DepthOrArraySize = 1, .MipLevels = 1,
        .Format = far_away.Format, .SampleDesc = { 1, 0 }, .Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL };
    if (g.dev->lpVtbl->CreateCommittedResource(g.dev, &card, D3D12_HEAP_FLAG_NONE, &what, D3D12_RESOURCE_STATE_DEPTH_WRITE, &far_away, &IID_ID3D12Resource, (void**)&s_over.depth) < 0) {
        s_over.depth = NULL; return 0;
    }
    g.dev->lpVtbl->CreateDepthStencilView(g.dev, s_over.depth, NULL, dsv_handle(LD_LATE_DEPTH));      /* NULL: the whole of it, in its own format */
    return 1;
}
static int ld_over_fill(u32 scene_index, const surface_t* picture)
{
    const zdepth_t* const scene = &g.zdepths[scene_index]; D3D12_GPU_DESCRIPTOR_HANDLE read, unused; float jx = 0.0f, jy = 0.0f;
    if (!depth_snapshot_descriptors(scene_index, &read, &unused)) return 0;
    ups_offset(&jx, &jy);                           /* in the title's pixels, of which one is scene->k of the scene's */
    const float ratio = (float)scene->k / (float)picture->k;
    const ld_over_place place = { { ratio, ratio }, { jx * (float)scene->k, jy * (float)scene->k }, { (int)(scene->w * scene->k) - 1, (int)(scene->h * scene->k) - 1 } };
    const D3D12_CPU_DESCRIPTOR_HANDLE into = dsv_handle(LD_LATE_DEPTH);
    const D3D12_RECT whole = { 0, 0, (LONG)s_over.w, (LONG)s_over.h }; const D3D12_VIEWPORT view = { .Width = (float)s_over.w, .Height = (float)s_over.h, .MaxDepth = 1.0f };
    ID3D12DescriptorHeap* const heaps[2] = { g.srv_heap, g.smp_heap }; ID3D12GraphicsCommandList* const l = g.list;

    ld_barrier(scene->tex, D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    l->lpVtbl->SetDescriptorHeaps(l, 2, heaps);
    l->lpVtbl->SetGraphicsRootSignature(l, s_over.inputs); l->lpVtbl->SetPipelineState(l, s_over.copy);
    l->lpVtbl->SetGraphicsRootDescriptorTable(l, 0, read); l->lpVtbl->SetGraphicsRoot32BitConstants(l, 1, sizeof place / 4u, &place, 0);
    l->lpVtbl->OMSetRenderTargets(l, 0, NULL, FALSE, &into);
    l->lpVtbl->ClearDepthStencilView(l, into, D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL, 1.0f, 0, 0, NULL);      /* the stencil part too: the scene's is not carried over */
    l->lpVtbl->RSSetScissorRects(l, 1, &whole); l->lpVtbl->RSSetViewports(l, 1, &view);
    l->lpVtbl->IASetPrimitiveTopology(l, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    l->lpVtbl->DrawInstanced(l, 3, 1, 0, 0);
    ld_barrier(scene->tex, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_DEPTH_WRITE);
    g_ld_list_epoch++;                              /* what the list had bound is not bound any more */
    if (!s_over.told) { s_over.told = 1; fprintf(stderr, "[live-draw] frame %u: the first draw over the finished picture that the scene's depth hides (%ux%u from %ux%u)\n", (unsigned)g_ld_frames, s_over.w, s_over.h, scene->w * scene->k, scene->h * scene->k); }
    s_over.made_in = g_ld_frames + 1u;
    return 1;
}
/* The scene's depth (zslot as zdepth_get gives it) in the size of the picture, ready in dsv_handle(LD_LATE_DEPTH); 0 = there
 * is none. To be called before anything of the draw is bound. */
static int ld_late_depth(u32 zslot, const surface_t* picture)
{
    if (s_over.state == LD_OVER_NEW) {
        const char* const set = getenv("LD_LATE_DEPTH");
        s_over.state = !(set && *set == '0') && ld_over_inputs() && ld_over_pipeline() ? LD_OVER_READY : LD_OVER_OFF;
    }
    if (s_over.state == LD_OVER_OFF) return 0;
    if (!ld_over_buffer(picture->w * picture->k, picture->h * picture->k)) { s_over.state = LD_OVER_OFF; return 0; }
    return s_over.made_in == g_ld_frames + 1u || ld_over_fill(zslot - 1u, picture);
}
