/* Recipes: what a pipeline is made of besides the title's shader programs -- hashes of the two programs, what a draw adds
 * to them, render state. Nothing of the title is in one, so a list of them can travel with the port, and with the
 * programs read out of the player's own files every shader and pipeline can be made before the first match
 * (rsx_live_draw_prepare). Pipelines met while playing are added to <shader cache>\met.rec, for the next preparation.
 *
 * The idea, the way the programs are found, and the first list come from Calypso (MIT, docs/licenses/Calypso-MIT.txt of
 * scrapyard-engine); the record is our own renderer's. Included by rsx_live_draw.c in front of build_pso. */
#ifndef RSX_RECIPES_H
#define RSX_RECIPES_H

/* Compared and hashed as bytes: no padding, unused bytes 0. tools/shader_list.py writes the same. */
typedef struct {
    u64 prog;                       /* rsx_fp_hash_words of the vertex program */
    u32 branch_bits, start;         /* BRB/CLB outcomes; the slot it sits at when it branches, else 0 */
    u16 inputs; u8 vtex, zero[5];
} ld_recipe_v;
typedef struct {
    u64 prog;                       /* rsx_fp_structural_hash of the fragment program */
    u32 ctrl;                       /* ld_recipe_ctrl */
    u16 cube, vol, x32, unnorm;     /* texture units: cube map, volume, float over RGBA8, addressed in texels (2D only) */
    u8 srgb, alpha, scale, zero;    /* alpha test function - 0x200 + 1; render scale when the program reads its position, else 1 */
    u8 gamma[16], expand[16];
    rsx_fp_shadow_desc shadow[16];
} ld_recipe_p;
typedef struct {
    u8 rt[10], cull, ccw; float slope;
    u8 z[6], front[4], back[4], mask[3], blend[3];   /* mask, blend: colour targets B..D */
    u8 nrt, fp16, topo, smooth, bounds, zero;
    u16 size8, w, h;                /* lines and points (ld_wide_gs) */
} ld_recipe_s;
typedef struct { ld_recipe_v v; ld_recipe_p p; ld_recipe_s s; } ld_recipe;
_Static_assert(sizeof(ld_recipe_v) == 24 && sizeof(ld_recipe_p) == 120 && sizeof(ld_recipe_s) == 48 && sizeof(ld_recipe) == 192, "tools/shader_list.py");
/* The list: this, then nv ld_recipe_v, np ld_recipe_p, ns ld_recipe_s, nl links. */
typedef struct { char magic[4]; u32 nv, np, ns, nl; } ld_recipe_head;     /* "SPL1" */
typedef struct { u16 v, p, s, flags; } ld_recipe_link;                    /* flags 1: seen in play */

static u32 ld_recipe_ctrl(u32 c) { return c == RSX_FP_CTRL_AUTO ? c : (c & 0x40u) | (c & 0xEu ? 0xEu : 0u); }

/* The shader texts of a recipe; the draw and the preparation take them from here, so both get the same. <= 0: cannot be drawn. */
static int ld_recipe_text_v(const ld_recipe_v* r, const u8* uc, u32 size, char* out, u32 cap)
{
    rsx_vp_set_branch_base(r->start);
    rsx_vp_set_branch_bits(r->branch_bits);
    return rsx_vp_decompile_compact_ex(uc, size, r->vtex, r->inputs, out, cap);
}
static int ld_recipe_text_p(const ld_recipe_p* r, const u8* uc, u32 size, u32 n_const, char* out, u32 cap)
{
    int gamma = 0, expand = 0, compare = 0;
    for (u32 u = 0; u < 16u; u++) { gamma |= r->gamma[u]; expand |= r->expand[u]; compare |= r->shadow[u].enabled; }
    u32 count = 0; int n = -1;
    for (const rsx_fp_shadow_desc* sh = compare ? r->shadow : NULL;; sh = NULL) {
        n = r->vol || gamma || expand
            ? rsx_fp_decompile_buffered_shadow_color_expand_vol_ex(uc, size, r->ctrl, r->cube, r->vol, sh,
                  gamma ? r->gamma : NULL, expand ? r->expand : NULL, out, cap, &count)
            : sh ? rsx_fp_decompile_buffered_shadow_ex(uc, size, r->ctrl, r->cube, sh, out, cap, &count)
                 : rsx_fp_decompile_buffered_ex(uc, size, r->ctrl, r->cube, out, cap, &count);
        if (n > 0 || !sh) break;
        /* The comparison is refused for some fetches (TXB/TXL/TXD on a comparing unit): drawn uncompared rather than dropped. */
        static u32 said;
        if (PS3_LOG_FIRST(said, 4)) fprintf(stderr, "[shadow16] comparison rejected by the translator; program translated without it\n");
    }
    if (n <= 0 || count != n_const) return -1;
    if (r->alpha && rsx_fp_apply_alpha_test_buffered(out, cap, 0x1FFu + r->alpha) < 0) return -1;
    if (rsx_fp_apply_unnorm_scale_buffered(out, cap, r->unnorm) < 0) return -1;
    if (r->x32 && ld_x32_apply(out, cap, r->x32) < 0) return -1;
    if (r->scale > 1u && rsx_fp_apply_wpos_scale(out, cap, r->scale) < 0) return -1;
    if (r->srgb && rsx_fp_apply_srgb_output(out, cap) < 0) return -1;
    return (int)strlen(out);
}

/* ---- render state <-> recipe ---- */
static void ld_recipe_state_of(ld_recipe_s* s, const D3D12_GRAPHICS_PIPELINE_STATE_DESC* pd, const render_state_t* rs)
{
    memset(s, 0, sizeof *s);
    const D3D12_RENDER_TARGET_BLEND_DESC* const r = pd->BlendState.RenderTarget;
    const D3D12_DEPTH_STENCIL_DESC* const d = &pd->DepthStencilState;
    const u8 rt[10] = { (u8)r->BlendEnable, (u8)r->LogicOpEnable, (u8)r->SrcBlend, (u8)r->DestBlend, (u8)r->BlendOp, (u8)r->SrcBlendAlpha,
                        (u8)r->DestBlendAlpha, (u8)r->BlendOpAlpha, (u8)r->LogicOp, r->RenderTargetWriteMask };
    const u8 z[6] = { (u8)d->DepthEnable, (u8)d->DepthWriteMask, (u8)d->DepthFunc, (u8)d->StencilEnable, d->StencilReadMask, d->StencilWriteMask };
    memcpy(s->rt, rt, sizeof rt); memcpy(s->z, z, sizeof z);
    for (u32 b = 0; b < 2u; b++) {
        const D3D12_DEPTH_STENCILOP_DESC* const o = b ? &d->BackFace : &d->FrontFace; u8* const t = b ? s->back : s->front;
        t[0] = (u8)o->StencilFailOp; t[1] = (u8)o->StencilDepthFailOp; t[2] = (u8)o->StencilPassOp; t[3] = (u8)o->StencilFunc;
    }
    s->cull = (u8)pd->RasterizerState.CullMode; s->ccw = pd->RasterizerState.FrontCounterClockwise != 0; s->slope = pd->RasterizerState.SlopeScaledDepthBias;
    s->nrt = (u8)pd->NumRenderTargets; s->fp16 = rs->rt_fp16 != 0; s->bounds = rs->depth_bounds != 0;
    for (u32 i = 1; pd->BlendState.IndependentBlendEnable && i < s->nrt && i < 4u; i++) { s->mask[i - 1u] = r[i].RenderTargetWriteMask; s->blend[i - 1u] = r[i].BlendEnable != 0; }
    s->topo = (u8)rs->topology;
    if (s->topo) { s->size8 = (u16)rs->wide_size8; s->smooth = rs->wide_smooth != 0; s->w = (u16)rs->wide_w; s->h = (u16)rs->wide_h; }
}
/* As apply_render_state and build_pso make it. rs gets what ld_create_pso and ld_wide_gs read. */
static void ld_recipe_state_to(const ld_recipe_s* s, u32 inputs, D3D12_GRAPHICS_PIPELINE_STATE_DESC* pd, D3D12_INPUT_ELEMENT_DESC il[16], render_state_t* rs)
{
    memset(pd, 0, sizeof *pd); memset(rs, 0, sizeof *rs);
    u32 n = 0;
    for (u32 a = 0; a < 16u; a++) if (inputs >> a & 1u) {
        const D3D12_INPUT_ELEMENT_DESC e = { "ATTR", a, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, n * 16u, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 };
        il[n++] = e;
    }
    pd->InputLayout.pInputElementDescs = n ? il : NULL; pd->InputLayout.NumElements = n;
    D3D12_RENDER_TARGET_BLEND_DESC* const r = pd->BlendState.RenderTarget; D3D12_DEPTH_STENCIL_DESC* const d = &pd->DepthStencilState;
    r->BlendEnable = s->rt[0]; r->LogicOpEnable = s->rt[1]; r->SrcBlend = s->rt[2]; r->DestBlend = s->rt[3]; r->BlendOp = s->rt[4];
    r->SrcBlendAlpha = s->rt[5]; r->DestBlendAlpha = s->rt[6]; r->BlendOpAlpha = s->rt[7]; r->LogicOp = s->rt[8]; r->RenderTargetWriteMask = s->rt[9];
    pd->BlendState.IndependentBlendEnable = s->nrt > 1u;
    for (u32 i = 1; i < s->nrt && i < 4u; i++) { r[i] = r[0]; r[i].RenderTargetWriteMask = s->mask[i - 1u]; r[i].BlendEnable = s->blend[i - 1u]; }
    d->DepthEnable = s->z[0]; d->DepthWriteMask = s->z[1]; d->DepthFunc = s->z[2]; d->StencilEnable = s->z[3]; d->StencilReadMask = s->z[4]; d->StencilWriteMask = s->z[5];
    for (u32 b = 0; b < 2u; b++) {
        D3D12_DEPTH_STENCILOP_DESC* const o = b ? &d->BackFace : &d->FrontFace; const u8* const t = b ? s->back : s->front;
        o->StencilFailOp = t[0]; o->StencilDepthFailOp = t[1]; o->StencilPassOp = t[2]; o->StencilFunc = t[3];
    }
    pd->pRootSignature = g.rootsig_x; pd->SampleMask = 0xFFFFFFFFu; pd->SampleDesc.Count = 1; pd->DSVFormat = DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
    pd->RasterizerState.FillMode = D3D12_FILL_MODE_SOLID; pd->RasterizerState.CullMode = s->cull; pd->RasterizerState.FrontCounterClockwise = s->ccw;
    pd->RasterizerState.SlopeScaledDepthBias = s->slope;
    pd->PrimitiveTopologyType = s->topo == 1u ? D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE : s->topo == 2u ? D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT : D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pd->NumRenderTargets = s->nrt;
    for (u32 i = 0; i < s->nrt; i++) pd->RTVFormats[i] = s->fp16 ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R8G8B8A8_UNORM;
    rs->topology = s->topo; rs->wide_size8 = s->size8; rs->wide_smooth = s->smooth; rs->wide_w = s->w; rs->wide_h = s->h; rs->depth_bounds = s->bounds; rs->rt_fp16 = s->fp16; rs->rt_count = s->nrt;
}

/* ---- met while playing: <shader cache>\met.rec, one ld_recipe after the other ---- */
#define LD_MET_MOST 16384u
static const ld_recipe* s_recipe_now;      /* of the pipeline build_pso makes; NULL = one a recipe cannot say */
static u64* s_met;                         /* hashes of those in the file, open addressing */
static u32 s_met_n;
static u64 ld_recipe_hash(const void* r, u32 size) { const u64 h = fnv1a(r, size, 1469598103934665603ull); return h ? h : 1u; }
static int ld_met_add(u64 h)               /* 1 = new */
{
    u32 i = (u32)(h ^ (h >> 31)) & (LD_MET_MOST * 2u - 1u);
    for (; s_met[i]; i = (i + 1u) & (LD_MET_MOST * 2u - 1u)) if (s_met[i] == h) return 0;
    if (s_met_n >= LD_MET_MOST) return 0;
    s_met[i] = h; s_met_n++; return 1;
}
static FILE* ld_met_open(const char* mode)
{
    char path[MAX_PATH];
    if (!shader_disk_cache_prepare() || snprintf(path, sizeof path, "%s\\met.rec", g_ld_shader_disk_dir) >= (int)sizeof path) return NULL;
    return fopen(path, mode);
}
static void ld_recipe_note(const D3D12_GRAPHICS_PIPELINE_STATE_DESC* pd, const render_state_t* rs)
{
    if (!s_recipe_now) return;
    if (!s_met) {
        s_met = (u64*)calloc(LD_MET_MOST * 2u, sizeof *s_met); if (!s_met) return;
        FILE* f = ld_met_open("rb");
        if (f) { ld_recipe r; while (fread(&r, sizeof r, 1, f) == 1) ld_met_add(ld_recipe_hash(&r, sizeof r)); fclose(f); }
    }
    ld_recipe r = *s_recipe_now;
    ld_recipe_state_of(&r.s, pd, rs);
    /* Only what the recipe says completely: made again from it, the description must be the same. */
    D3D12_GRAPHICS_PIPELINE_STATE_DESC again; D3D12_INPUT_ELEMENT_DESC il[16]; render_state_t none;
    ld_recipe_state_to(&r.s, r.v.inputs, &again, il, &none);
    if (memcmp(&again.BlendState, &pd->BlendState, sizeof again.BlendState) || memcmp(&again.RasterizerState, &pd->RasterizerState, sizeof again.RasterizerState) ||
        memcmp(&again.DepthStencilState, &pd->DepthStencilState, sizeof again.DepthStencilState) || again.InputLayout.NumElements != pd->InputLayout.NumElements ||
        memcmp(again.RTVFormats, pd->RTVFormats, sizeof again.RTVFormats) || again.DSVFormat != pd->DSVFormat) {
        static u32 n; if (PS3_LOG_FIRST(n, 8)) fprintf(stderr, "[recipe] a pipeline that a recipe cannot say: not noted\n");
        return;
    }
    if (!ld_met_add(ld_recipe_hash(&r, sizeof r))) return;
    FILE* f = ld_met_open("ab");
    if (f) { fwrite(&r, sizeof r, 1, f); fclose(f); }
}
#endif
