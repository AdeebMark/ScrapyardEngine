/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Recipes: what a pipeline is made of besides the title's shader programs -- hashes of the two programs, what a draw adds
 * to them, render state. Nothing of the title is in one, so a list of them can travel with the port, and with the
 * programs read out of the player's own files every shader and pipeline can be made before the first match
 * (rsx_live_draw_prepare). Pipelines met while playing are added to <shader cache>\met.rec, for the next preparation.
 * Included by rsx_live_draw.c in front of build_pso. */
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
/* Render state: every byte has its place in ld_state_fields below, except these. */
typedef struct {
    u8 fixed[12]; float slope; u8 stencil[14];
    u8 more_mask[3], more_blend[3];             /* colour targets B, C, D: write mask, blending */
    u8 targets, fp16, topology, smooth, bounds, zero;
    u16 size8, w, h;                            /* lines and points (ld_wide_gs) */
} ld_recipe_s;
typedef struct { ld_recipe_v v; ld_recipe_p p; ld_recipe_s s; } ld_recipe;
_Static_assert(sizeof(ld_recipe_v) == 24 && sizeof(ld_recipe_p) == 120 && sizeof(ld_recipe_s) == 48 && sizeof(ld_recipe) == 192, "tools/shader_list.py");
/* The list file: a head, its three tables one behind the other, then which rows of them make a pipeline. */
typedef struct {
    char magic[4];                              /* "SPL1" */
    u32 nv, np, ns;                             /* rows of ld_recipe_v, ld_recipe_p, ld_recipe_s */
    u32 nl;                                     /* links */
} ld_recipe_head;
typedef struct {
    u16 v; u16 p; u16 s;
    u16 flags;                                  /* 1: seen in play */
} ld_recipe_link;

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

/* ---- render state <-> recipe ----
 * One table for both ways, so that what is read back cannot differ from what was written: a byte of the recipe and the
 * member of the pipeline's description it stands for. Every such value fits a byte. */
typedef struct { u16 recipe, desc; } ld_state_field;
#define LD_FIELD(at, member) { (u16)(at), (u16)offsetof(D3D12_GRAPHICS_PIPELINE_STATE_DESC, member) }
#define LD_BLEND(at, member) LD_FIELD(at, BlendState.RenderTarget[0].member)
#define LD_DEPTH(at, member) LD_FIELD(16 + (at), DepthStencilState.member)
#define LD_FACE(at, face) LD_DEPTH(at, face.StencilFailOp), LD_DEPTH((at) + 1, face.StencilDepthFailOp), \
                          LD_DEPTH((at) + 2, face.StencilPassOp), LD_DEPTH((at) + 3, face.StencilFunc)
static const ld_state_field ld_state_fields[] = {
    LD_BLEND(0, BlendEnable),    LD_BLEND(2, SrcBlend),      LD_BLEND(3, DestBlend),      LD_BLEND(4, BlendOp),
    LD_BLEND(1, LogicOpEnable),  LD_BLEND(5, SrcBlendAlpha), LD_BLEND(6, DestBlendAlpha), LD_BLEND(7, BlendOpAlpha),
    LD_BLEND(8, LogicOp),        LD_BLEND(9, RenderTargetWriteMask),
    LD_FIELD(10, RasterizerState.CullMode), LD_FIELD(11, RasterizerState.FrontCounterClockwise),
    LD_DEPTH(0, DepthEnable),    LD_DEPTH(1, DepthWriteMask), LD_DEPTH(2, DepthFunc),
    LD_DEPTH(3, StencilEnable),  LD_DEPTH(4, StencilReadMask), LD_DEPTH(5, StencilWriteMask),
    LD_FACE(6, FrontFace), LD_FACE(10, BackFace),
    LD_FIELD(offsetof(ld_recipe_s, targets), NumRenderTargets),
};
#undef LD_FACE
#undef LD_DEPTH
#undef LD_BLEND
#undef LD_FIELD
_Static_assert(offsetof(ld_recipe_s, slope) == 12 && offsetof(ld_recipe_s, stencil) == 16 && offsetof(ld_recipe_s, targets) == 36, "ld_state_fields");
#define LD_EACH_FIELD(f) for (const ld_state_field* f = ld_state_fields; f < ld_state_fields + sizeof ld_state_fields / sizeof *ld_state_fields; f++)

static void ld_recipe_state_of(ld_recipe_s* to, const D3D12_GRAPHICS_PIPELINE_STATE_DESC* desc, const render_state_t* draw)
{
    memset(to, 0, sizeof *to);
    LD_EACH_FIELD(f) ((u8*)to)[f->recipe] = ((const u8*)desc)[f->desc];      /* the lowest byte comes first */
    to->slope = desc->RasterizerState.SlopeScaledDepthBias;
    if (desc->BlendState.IndependentBlendEnable)
        for (u32 more = 0; more < 3u && more + 1u < to->targets; more++) {
            const D3D12_RENDER_TARGET_BLEND_DESC* const own = &desc->BlendState.RenderTarget[more + 1u];
            to->more_mask[more] = own->RenderTargetWriteMask; to->more_blend[more] = own->BlendEnable ? 1u : 0u;
        }
    to->fp16 = draw->rt_fp16 ? 1u : 0u; to->bounds = draw->depth_bounds ? 1u : 0u;
    if (!(to->topology = (u8)draw->topology)) return;
    to->smooth = draw->wide_smooth ? 1u : 0u;
    to->size8 = (u16)draw->wide_size8; to->w = (u16)draw->wide_w; to->h = (u16)draw->wide_h;
}

/* The description as apply_render_state and build_pso make it, and in `draw` what ld_create_pso and ld_wide_gs read.
 * layout: room for the 16 vertex attributes, which lie packed, four floats each. */
static void ld_recipe_state_to(const ld_recipe_s* from, u32 inputs, D3D12_GRAPHICS_PIPELINE_STATE_DESC* desc, D3D12_INPUT_ELEMENT_DESC layout[16], render_state_t* draw)
{
    static const D3D12_PRIMITIVE_TOPOLOGY_TYPE shape[] = { D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE, D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT };
    memset(desc, 0, sizeof *desc);
    LD_EACH_FIELD(f) ((u8*)desc)[f->desc] = ((const u8*)from)[f->recipe];
    desc->RasterizerState.SlopeScaledDepthBias = from->slope;
    desc->RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    desc->PrimitiveTopologyType = shape[from->topology < 3u ? from->topology : 0u];
    desc->DSVFormat = DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
    desc->SampleDesc.Count = 1; desc->SampleMask = ~0u;
    desc->pRootSignature = g.rootsig_x;

    const u32 targets = from->targets < 8u ? from->targets : 8u;
    desc->BlendState.IndependentBlendEnable = targets > 1u;
    for (u32 t = 0; t < targets; t++) {
        desc->RTVFormats[t] = from->fp16 ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R8G8B8A8_UNORM;
        if (!t || t > 3u) continue;
        D3D12_RENDER_TARGET_BLEND_DESC blend = desc->BlendState.RenderTarget[0];
        blend.BlendEnable = from->more_blend[t - 1u]; blend.RenderTargetWriteMask = from->more_mask[t - 1u];
        desc->BlendState.RenderTarget[t] = blend;
    }

    UINT used = 0;
    for (u32 left = inputs & 0xFFFFu; left; left &= left - 1u, used++) {
        D3D12_INPUT_ELEMENT_DESC* const one = &layout[used]; memset(one, 0, sizeof *one);
        one->SemanticName = "ATTR"; one->SemanticIndex = (UINT)__builtin_ctz(left);
        one->Format = DXGI_FORMAT_R32G32B32A32_FLOAT; one->AlignedByteOffset = 16u * used;
    }
    if (used) { desc->InputLayout.NumElements = used; desc->InputLayout.pInputElementDescs = layout; }

    memset(draw, 0, sizeof *draw);
    draw->rt_count = from->targets; draw->rt_fp16 = from->fp16; draw->depth_bounds = from->bounds;
    draw->topology = from->topology; draw->wide_smooth = from->smooth;
    draw->wide_size8 = from->size8; draw->wide_w = from->w; draw->wide_h = from->h;
}
#undef LD_EACH_FIELD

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
/* The recipe of the pipeline that is made now. 0: it does not say everything. Made again from it, the description must be the same. */
static int ld_recipe_whole(ld_recipe* r, const D3D12_GRAPHICS_PIPELINE_STATE_DESC* pd, const render_state_t* rs)
{
    *r = *s_recipe_now;
    ld_recipe_state_of(&r->s, pd, rs);
    D3D12_GRAPHICS_PIPELINE_STATE_DESC again; D3D12_INPUT_ELEMENT_DESC il[16]; render_state_t none;
    ld_recipe_state_to(&r->s, r->v.inputs, &again, il, &none);
    return !memcmp(&again.BlendState, &pd->BlendState, sizeof again.BlendState) && !memcmp(&again.RasterizerState, &pd->RasterizerState, sizeof again.RasterizerState) &&
        !memcmp(&again.DepthStencilState, &pd->DepthStencilState, sizeof again.DepthStencilState) && again.InputLayout.NumElements == pd->InputLayout.NumElements &&
        !memcmp(again.RTVFormats, pd->RTVFormats, sizeof again.RTVFormats) && again.DSVFormat == pd->DSVFormat;
}
static void ld_recipe_note(const D3D12_GRAPHICS_PIPELINE_STATE_DESC* pd, const render_state_t* rs)
{
    if (!s_recipe_now) return;
    if (!s_met) {
        s_met = (u64*)calloc(LD_MET_MOST * 2u, sizeof *s_met); if (!s_met) return;
        FILE* f = ld_met_open("rb");
        if (f) { ld_recipe r; while (fread(&r, sizeof r, 1, f) == 1) ld_met_add(ld_recipe_hash(&r, sizeof r)); fclose(f); }
    }
    ld_recipe r;
    if (!ld_recipe_whole(&r, pd, rs)) {
        static u32 n; if (PS3_LOG_FIRST(n, 8)) fprintf(stderr, "[recipe] a pipeline that a recipe cannot say: not noted\n");
        return;
    }
    if (!ld_met_add(ld_recipe_hash(&r, sizeof r))) return;
    FILE* f = ld_met_open("ab");
    if (f) { fwrite(&r, sizeof r, 1, f); fclose(f); }
}
#endif
