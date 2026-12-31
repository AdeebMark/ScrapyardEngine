/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Included by rsx_live_draw.c: what one draw learns about its state, kept for the next.
 *
 * A title sends thousands of draws a frame, and most of them change a few registers. The
 * renderer used to work out everything again for each: size, inputs and hash of the vertex
 * program, five walks over the fragment program, 16 texture units decoded five times, all
 * render state hashed byte by byte. Here each part is kept until something it is made from
 * changes (rsx_dispatch counts register changes; a fragment program lives in guest memory and
 * is compared with a copy at every draw).
 *
 * The pipeline keys do not change: a combination not met before goes through get_pso_full,
 * and only its answer is kept. LD_DRAW_MEMO=0: off. LD_DRAW_VERIFY=1: work out both, compare,
 * and report the differences (slow). */

volatile int g_ld_draw_memo = 1;

static u32 ld_low_bit(u32 v) { unsigned long i = 0; _BitScanForward(&i, v); return (u32)i; }

static int ld_verify(void)
{
    static int on = -1;
    if (on < 0) on = getenv("LD_DRAW_VERIFY") ? 1 : 0;
    return on;
}

/* ---- fragment texture units --------------------------------------------- */
typedef struct {
    rsx_dsp_texture t;
    u64 skey;                                  /* sampler_key */
    int bias;                                  /* with finer pictures, or not (rsx_upscale.h) */
    u32 smp;                                   /* sampler slot, SMP_DEFAULT = not looked up */
    u32 smp_now;                               /* the one last used: another for a texture shown by a picture (rsx_hd.h) */
    u32 slot, slot_frame, slot_gen;            /* texture slot found this frame */
} ld_unit;
static ld_unit s_unit[RSX_DSP_NUM_TEXTURES];
/* The part of the units' state a pipeline is made from. */
static struct {
    u32 cube, volume, unnorm, shadow;
    u16 dim[16][2];
    u8  gamma[16], expand[16];
    rsx_fp_shadow_desc sd[16];
} s_units_key;
static u64 s_units_hash;
static u32 s_units_on, s_units_zeta_dim, s_units_x32;

static void ld_units_refresh(void)
{
    u32 dirty = g.rsx.tex_dirty;
    if (!dirty) return;
    g.rsx.tex_dirty = 0;
    static int gamma_on = -1, expand_on, shadow_mode;
    if (gamma_on < 0) {
        const char* e = getenv("LD_TEX_GAMMA");
        expand_on = !getenv("LD_TEX_NO_EXPAND");
        shadow_mode = ld_fp_constants_buffered() ? ld_shadow_depth16() : 0;
        gamma_on = !(e && *e ? e[0] == '0' : !ld_srgb_on());
    }
    int changed = 0;
    for (; dirty; dirty &= dirty - 1u) {
        const u32 u = ld_low_bit(dirty), bit = 1u << u;
        ld_unit* n = &s_unit[u];
        rsx_dsp_texture* t = &n->t;
        rsx_dsp_get_texture(&g.rsx, u, t);
        n->smp = SMP_DEFAULT;
        n->slot_frame = 0xFFFFFFFFu;
        const u32 base = t->format & TEX_FMT_BASE_MASK;
        const int on = t->enabled != 0;
        const int unnorm = on && (t->format & TEX_FMT_UNNORM) && t->width && t->height;
        u8 gm = 0, ex = 0;
        rsx_fp_shadow_desc sd;
        memset(&sd, 0, sizeof sd);
        int cand = 0;
        if (on) {
            n->skey = sampler_key(t);
            if (gamma_on)  gm = rsx_texture_gamma_mask(t->format, t->remap, t->filter, t->wrap);
            if (expand_on) ex = rsx_texture_expand_mask(t->format, t->remap, t->filter, t->wrap);
            cand = shadow_mode && (base == TEX_FMT_DEPTH24_D8 ? shadow_mode >= 2 : (base >= 0x91 && base <= 0x93));
            if (cand) rsx_fp_shadow_desc_from_texture(&sd, t->format, t->dimension, t->cubemap, t->mipmaps,
                                                      t->filter, t->wrap, t->control0);
        }
        const u16 w = unnorm ? (u16)t->width : 0, h = unnorm ? (u16)t->height : 0;
#define LD_BIT(mask, v) do { const u32 m_ = (v) ? (mask) | bit : (mask) & ~bit; \
                             if (m_ != (mask)) { (mask) = m_; changed = 1; } } while (0)
        LD_BIT(s_units_key.cube, on && t->cubemap);
        LD_BIT(s_units_key.volume, ld_tex_is_volume(t));
        LD_BIT(s_units_key.unnorm, unnorm);
        LD_BIT(s_units_key.shadow, cand);
        LD_BIT(s_units_on, on);
        LD_BIT(s_units_zeta_dim, unnorm && ld_tex_reads_zeta_depth(t->format));
        LD_BIT(s_units_x32, on && base == RSX_TEX_FMT_X32_FLOAT);
#undef LD_BIT
        if (s_units_key.dim[u][0] != w || s_units_key.dim[u][1] != h || s_units_key.gamma[u] != gm ||
            s_units_key.expand[u] != ex || memcmp(&s_units_key.sd[u], &sd, sizeof sd)) {
            s_units_key.dim[u][0] = w; s_units_key.dim[u][1] = h;
            s_units_key.gamma[u] = gm; s_units_key.expand[u] = ex;
            s_units_key.sd[u] = sd;
            changed = 1;
        }
    }
    if (changed) {
        _Static_assert(sizeof s_units_key % 8 == 0, "hashed eight bytes at a time");
        s_units_hash = rsx_fp_hash_words(&s_units_key, sizeof s_units_key, 1469598103934665603ull);
    }
}

static u32 s_vtex_mask;
static u32 ld_vertex_texture_mask(void)
{
    if (!g_ld_draw_memo) return vertex_texture_mask();
    if (g.rsx.vtex_dirty) { g.rsx.vtex_dirty = 0; s_vtex_mask = vertex_texture_mask(); }
    else if (ld_verify() && s_vtex_mask != vertex_texture_mask())
        fprintf(stderr, "[draw-verify] vertex texture mask\n");
    return s_vtex_mask;
}

/* ---- render state and surface ------------------------------------------- */
static struct {
    u32 gen, prim, have;
    render_state_t rs;
    u64 hash;                                  /* of rs without the alpha reference */
    float alpha_ref;
    rsx_dsp_surface sf;
    u32 sf_gen;                                /* counts changes of sf */
} s_rs;

static void ld_rs_refresh(void)
{
    if (s_rs.have && s_rs.gen == g.rsx.gen_rs && s_rs.prim == g.rsx.current_primitive) return;
    rsx_dsp_surface sf;
    memset(&sf, 0, sizeof sf);
    rsx_dsp_get_surface(&g.rsx, &sf);
    if (!s_rs.have || memcmp(&sf, &s_rs.sf, sizeof sf)) { memcpy(&s_rs.sf, &sf, sizeof sf); s_rs.sf_gen++; }
    decode_render_state(&s_rs.rs);
    s_rs.alpha_ref = rsx_fp_alpha_ref(s_rs.rs.alpha_ref_raw, s_rs.rs.alpha_ref_format);
    union { render_state_t rs; u64 w[(sizeof(render_state_t) + 7) / 8]; } k;
    k.w[sizeof k.w / 8 - 1] = 0;
    memcpy(&k.rs, &s_rs.rs, sizeof k.rs);
    k.rs.alpha_ref_raw = k.rs.alpha_ref_format = 0;
    s_rs.hash = rsx_fp_hash_words(k.w, sizeof k.w, 1469598103934665603ull);
    s_rs.gen = g.rsx.gen_rs; s_rs.prim = g.rsx.current_primitive; s_rs.have = 1;
}

/* ---- vertex programs ---------------------------------------------------- */
typedef struct {
    u64 hash;
    u32 instrs, txl, branch_bits;
    u32 const_lo, const_hi;                    /* constants it reads; all with an address register */
    u64 reads[8]; int reads_known;             /* the same, one bit each */
    rsx_vertex_layout_plan plan;
} ld_vp_info;
static ld_vp_info s_vp_info[1024];
static struct { u32 gen, at; u64 hash; } s_vp_start[RSX_DSP_VP_INSTR];
static const ld_vp_info* s_vp;                 /* the draw's */

static void ld_vp_const_range(const u8* uc, u32 instrs, u32* lo, u32* hi, u64 reads[8], int* known)
{
    memset(reads, 0, 64); *known = 0;
    u32 a = 511u, b = 0u;
    for (u32 i = 0; i < instrs; i++) {
        u32 d[4];
        memcpy(d, uc + i * 16u, 16);
        const u32 src0 = d[2] >> 23, src1 = d[2] >> 6, src2 = d[3] >> 21;
        if ((src0 & 3u) != 3u && (src1 & 3u) != 3u && (src2 & 3u) != 3u) continue;
        if ((d[3] >> 1) & 1u) { *lo = 0; *hi = 511u; return; }
        const u32 c = (d[1] >> 12) & 511u;
        if (c < a) a = c;
        if (c > b) b = c;
        reads[c >> 6] |= 1ull << (c & 63u);
    }
    *known = 1;
    if (a > b) a = b;
    *lo = a; *hi = b;
}

static const ld_vp_info* ld_vp_now(void)
{
    const u32 start = rsx_dsp_vp_start(&g.rsx);
    if (start >= RSX_DSP_VP_INSTR) return NULL;
    if (s_vp_start[start].gen == g.rsx.gen_vp && s_vp_info[s_vp_start[start].at].hash == s_vp_start[start].hash)
        return &s_vp_info[s_vp_start[start].at];
    const u8* uc = (const u8*)(g.rsx.vp + start * 4);
    const u32 instrs = rsx_vp_program_size_instrs(uc, (RSX_DSP_VP_INSTR - start) * 16);
    if (!instrs) return NULL;
    const u64 hash = rsx_fp_hash_words(uc, instrs * 16, 1469598103934665603ull);
    const u32 at = (u32)(hash ^ (hash >> 21)) % (sizeof s_vp_info / sizeof s_vp_info[0]);
    ld_vp_info* v = &s_vp_info[at];
    if (v->hash != hash || v->instrs != instrs) {
        v->hash = hash; v->instrs = instrs;
        v->txl = vp_txl_unit_mask(uc, instrs);
        v->branch_bits = rsx_vp_uses_branch_bits(uc, instrs * 16) != 0;
        ld_vp_const_range(uc, instrs, &v->const_lo, &v->const_hi, v->reads, &v->reads_known);
        rsx_vp_input_analysis in = {0xFFFFu, 0};
        if (rsx_vp_analyze_inputs(uc, instrs * 16, &in) != (int)instrs || !in.exact) in.input_mask = 0xFFFFu;
        ld_layout_plan_get(in.input_mask, &v->plan);
    }
    s_vp_start[start].gen = g.rsx.gen_vp;
    s_vp_start[start].at = at;
    s_vp_start[start].hash = hash;
    return v;
}

/* ---- fragment programs -------------------------------------------------- */
typedef struct {
    u32 loc, off, size, units, n_const, version;
    u64 hash;                                  /* without the inline constants */
    u8* code;                                  /* copy of the guest bytes */
    u16* at;                                   /* offset of each constant in code */
    u32 (*val)[4];                             /* the constants, decoded */
} ld_fp_info;
static ld_fp_info s_fp_info[4096];
static u32 s_fp_version;
static const ld_fp_info* s_fp;                 /* the draw's */

static int ld_fp_fill(ld_fp_info* f, u32 loc, u32 off)
{
    free(f->code);
    memset(f, 0, sizeof *f);
    const u8* p = guest_ptr(loc, off, 16);
    if (!p) return 0;
    const u32 size = rsx_fp_program_size(p, 0x8000);
    if (!size || !(p = guest_ptr(loc, off, size))) return 0;
    /* one block: code, constants, their offsets */
    u8* code = (u8*)malloc(size + size + size / 8u + 64u);
    if (!code) return 0;
    memcpy(code, p, size);
    rsx_fp_constant_block* cb = &g.fp_constants;
    if (rsx_fp_program_size(code, size) != size || rsx_fp_collect_constants(code, size, cb) < 0) { free(code); return 0; }
    f->val = (u32(*)[4])(code + size);
    f->at = (u16*)(code + size + cb->count * 16u);
    if (rsx_fp_constant_offsets(code, size, f->at, cb->count) != cb->count) { free(code); return 0; }
    memcpy(f->val, cb->values, cb->count * 16u);
    f->hash = rsx_fp_structural_hash(code, size, 1469598103934665603ull);
    if (!f->hash) { free(code); return 0; }
    f->units = rsx_fp_texture_units(code, size);
    f->n_const = cb->count;
    f->loc = loc; f->off = off; f->size = size;
    f->version = ++s_fp_version;
    f->code = code;
    return 1;
}

static const ld_fp_info* ld_fp_now(void)
{
    u32 loc = 0;
    const u32 off = rsx_dsp_fragment_program(&g.rsx, &loc);
    ld_fp_info* f = &s_fp_info[((off >> 6) * 0x9E3779B1u ^ loc) >> 20];
    if (!f->code || f->loc != loc || f->off != off) return ld_fp_fill(f, loc, off) ? f : NULL;
    const u8* p = guest_ptr(loc, off, f->size);
    if (!p) return NULL;
    if (!memcmp(p, f->code, f->size)) return f;
    /* Usually only constants: the title patches them in place for every object. */
    u32 from = 0;
    for (u32 i = 0; i <= f->n_const; i++) {
        const u32 to = i < f->n_const ? f->at[i] : f->size;
        if (memcmp(p + from, f->code + from, to - from)) return ld_fp_fill(f, loc, off) ? f : NULL;
        from = to + 16u;
    }
    for (u32 i = 0; i < f->n_const; i++) {
        u8 now[16];
        memcpy(now, p + f->at[i], 16);
        if (!memcmp(now, f->code + f->at[i], 16)) continue;
        memcpy(f->code + f->at[i], now, 16);
        for (u32 c = 0; c < 4; c++) f->val[i][c] = rsx_fp_sanitize_constant_word(rsx_fp_read_word(now + c * 4u));
    }
    f->version = ++s_fp_version;
    return f;
}

/* ---- pipelines ---------------------------------------------------------- */
typedef struct { u64 id; ID3D12PipelineState* pso; ld_pso_metadata meta; } ld_pso_memo;
static ld_pso_memo s_pso_memo[8192];
typedef struct {
    u64 vp, fp, units, rs;
    u32 vtex, branch, ctrl, packer, layout, packed, x32, pad;
    u32 zdim[16][2];                           /* only when a unit's divisor is a zeta snapshot's size */
} ld_pso_inputs;
static u64 s_pso_id;                           /* of the draw; 0 = no memo */

static ID3D12PipelineState* get_pso_full(const rsx_vertex_layout_plan* masked_layout, int packed_payload);

/* The draw's pipeline when its combination of state is known, else NULL. */
static ID3D12PipelineState* ld_pso_known(const rsx_vertex_layout_plan* layout, int packed)
{
    s_pso_id = 0; s_fp = NULL;
    static int ctrl_auto = -1;
    if (ctrl_auto < 0) ctrl_auto = getenv("RSX_FP_CTRL_AUTO") ? 1 : 0;
    if (!s_vp || ctrl_auto || !ld_fp_constants_buffered()) return NULL;
    s_fp = ld_fp_now();
    if (!s_fp) return NULL;
    ld_units_refresh();
    ld_rs_refresh();
    ld_pso_inputs k;
    u32 bytes = offsetof(ld_pso_inputs, zdim);
    k.vp = s_vp->hash; k.fp = s_fp->hash; k.units = s_units_hash; k.rs = s_rs.hash;
    k.vtex = ld_vertex_texture_mask();
    k.branch = s_vp->branch_bits ? rsx_dsp_reg(&g.rsx, 0x1FF8u) : 0u;
    k.ctrl = rsx_dsp_shader_control(&g.rsx);
    k.packer = rsx_dsp_reg(&g.rsx, 0x1FECu) ^ ((rsx_dsp_reg(&g.rsx, 0x0208u) & 0x1Fu) << 24);
    k.layout = layout ? layout->mask | 0x10000u : 0u;
    k.packed = packed ? 1u : 0u;
    k.x32 = 0; k.pad = 0;
    for (u32 m = s_units_x32; m; m &= m - 1u) {
        const u32 u = ld_low_bit(m);
        if (ld_x32_surface(&s_unit[u].t) >= 0) k.x32 |= 1u << u;
    }
    if (s_units_zeta_dim) {                    /* as in get_pso_full: the snapshot's size */
        memset(k.zdim, 0, sizeof k.zdim);
        for (u32 m = s_units_zeta_dim; m; m &= m - 1u) {
            const u32 u = ld_low_bit(m);
            const rsx_dsp_texture* t = &s_unit[u].t;
            for (u32 zi = 0; zi < g.n_zdepths; zi++) {
                const zdepth_t* z = &g.zdepths[zi];
                if (z->location != t->location || z->offset != t->offset) continue;
                if (z->snapshot && (z->had_write || z->snapshot_valid) && z->snapshot_w >= t->width &&
                    z->snapshot_h >= t->height) { k.zdim[u][0] = z->snapshot_w; k.zdim[u][1] = z->snapshot_h; }
                break;
            }
        }
        bytes = sizeof k;
    }
    s_pso_id = rsx_fp_hash_words(&k, bytes, 1469598103934665603ull) | 1u;
    const ld_pso_memo* e = &s_pso_memo[(s_pso_id >> 17) & 8191u];
    if (e->id != s_pso_id) return NULL;
    g.fp_constants.count = s_fp->n_const;
    memcpy(g.fp_constants.values, s_fp->val, s_fp->n_const * 16u);
    g.fp_alpha_ref = s_rs.alpha_ref;
    g_ld_current_pso = e->meta;
    g_ld_current_pso.vp_start = rsx_dsp_vp_start(&g.rsx);   /* the same program may sit elsewhere */
    g_ld_current_pso.fp_location = s_fp->loc;
    g_ld_current_pso.fp_offset = s_fp->off;
    return e->pso;
}

static ID3D12PipelineState* get_pso(const rsx_vertex_layout_plan* layout, int packed)
{
    if (!g_ld_draw_memo) { s_fp = NULL; return get_pso_full(layout, packed); }
    ID3D12PipelineState* pso;
    { LD_SCOPE(LD_T_PSO); pso = ld_pso_known(layout, packed); }
    if (pso && !ld_verify()) return pso;
    const u64 id = s_pso_id;
    const ld_pso_metadata meta = g_ld_current_pso;
    ID3D12PipelineState* full = get_pso_full(layout, packed);
    if (pso) {                                 /* LD_DRAW_VERIFY */
        static u64 n, bad;
        n++;
        const int diff = (full != pso) | (memcmp(&meta, &g_ld_current_pso, sizeof meta) != 0) << 1 |
            (g.fp_constants.count != s_fp->n_const ||
             memcmp(g.fp_constants.values, s_fp->val, s_fp->n_const * 16u) != 0) << 2 |
            (memcmp(&g.fp_alpha_ref, &s_rs.alpha_ref, 4) != 0) << 3 |
            (s_fp->units != rsx_fp_texture_units(guest_ptr(s_fp->loc, s_fp->off, s_fp->size), s_fp->size)) << 4;
        if (diff && ++bad <= 40u)
            fprintf(stderr, "[draw-verify] frame %u: differs (%X): key %016llx, kept %016llx, fp %u:0x%X\n", g_ld_frames,
                    diff, (unsigned long long)g_ld_current_pso.key, (unsigned long long)meta.key, s_fp->loc, s_fp->off);
        if ((n & 0xFFFFFu) == 0)
            fprintf(stderr, "[draw-verify] %llu draws compared, %llu different\n", (unsigned long long)n, (unsigned long long)bad);
    }
    if (full && id && s_fp) {
        ld_pso_memo* e = &s_pso_memo[(id >> 17) & 8191u];
        e->id = id; e->pso = full; e->meta = g_ld_current_pso;
    }
    return full;
}
