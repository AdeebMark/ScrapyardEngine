/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The parts of a title's HUD, one by one: hidden, see-through, moved, larger or smaller. Part of rsx_live_draw.c.
 *
 * The host writes a mark into the command list before a part is drawn and another after it: method 0x0100 (does
 * nothing on the RSX) with LD_HUD_MARK | part. Every draw between them belongs to that part (0 = none). A part with
 * nothing changed is drawn as ever, with the same pipelines; a changed one gets a vertex program that also moves the
 * place, and a pixel program that takes the alpha down. LD_HUD_MODELS stands for what is drawn in perspective over the finished picture without
 * a mark (a title's 3D gauges): only its alpha is used. Bits 8 to 15 of a mark say where the host's crosshair is in this
 * frame (rsx_live_draw_aim_at), so that it moves with the picture it belongs to. Set from any thread (rsx_live_draw_hud), taken over where a frame ends. */
#define LD_HUD_MARK  0x48550000u
#define LD_HUD_PARTS 256u
#define LD_HUD_MODELS 255u
typedef struct { float scale, dx, dy, alpha; int hidden; } ld_hud_opt;      /* place * scale + (dx, dy), in -1..1 */
static ld_hud_opt s_hud_set[LD_HUD_PARTS], s_hud_use[LD_HUD_PARTS];
static volatile LONG s_hud_on, s_hud_lock;
static int s_hud_used;
static struct { float x, y; int state; } s_aim_at[256]; static struct { float x, y; int state, on; } s_aim_now;      /* the ring; the place in the frame that ended last */
void rsx_live_draw_aim_at(unsigned mark, float x, float y, int state) { mark &= 255u; s_aim_at[mark].x = x; s_aim_at[mark].y = y; s_aim_at[mark].state = state; }      /* 0..1 of the picture, y downwards; mark 1 to 255; before the mark is written */
static u32 s_hud_draws[LD_HUD_PARTS];          /* LD_HUD_LOG=1: draws of each part, every 300 frames */

/* ax, ay: the point that stays when the size changes (-1..1, y upwards); dx, dy: the way it moves. */
void rsx_live_draw_hud(unsigned part, int hidden, float alpha, float scale, float ax, float ay, float dx, float dy)
{
    if (!part || part >= LD_HUD_PARTS) return;
    while (InterlockedExchange(&s_hud_lock, 1)) YieldProcessor();
    ld_hud_opt* const o = &s_hud_set[part];
    o->scale = scale > 0.1f && scale < 4.0f ? scale : 1.0f; o->alpha = alpha < 0.0f ? 0.0f : alpha > 1.0f ? 1.0f : alpha;
    o->dx = ax * (1.0f - o->scale) + dx; o->dy = ay * (1.0f - o->scale) + dy; o->hidden = hidden != 0;
    InterlockedExchange(&s_hud_lock, 0);
    InterlockedExchange(&s_hud_on, 1);
}
static int ld_hud_plain(const ld_hud_opt* o) { return o->hidden || (o->scale == 1.0f && o->dx == 0.0f && o->dy == 0.0f && o->alpha == 1.0f); }
static void ld_hud_frame(void)                 /* ld_frame_over */
{
    static int log = -1; static u32 frames;
    const u32 last = g.rsx.regs[0x0100 >> 2], aim = (last & 0xFFFF0000u) == LD_HUD_MARK ? last >> 8 & 255u : 0u;
    s_aim_now.on = aim != 0u; if (aim) { s_aim_now.x = s_aim_at[aim].x; s_aim_now.y = s_aim_at[aim].y; s_aim_now.state = s_aim_at[aim].state; }
    if (aim) g.rsx.regs[0x0100 >> 2] = 0;
    if (log < 0) { const char* e = getenv("LD_HUD_LOG"); log = e && *e == '1'; }
    if (log && ++frames % 300u == 0) {
        fprintf(stderr, "[hud] draws:");
        for (u32 i = 1; i < LD_HUD_PARTS; i++) if (s_hud_draws[i]) fprintf(stderr, " %u=%u", i, s_hud_draws[i]);
        fprintf(stderr, "\n"); memset(s_hud_draws, 0, sizeof s_hud_draws);
    }
    if (!s_hud_on) return;
    while (InterlockedExchange(&s_hud_lock, 1)) YieldProcessor();
    memcpy(s_hud_use, s_hud_set, sizeof s_hud_use); s_hud_used = 1;
    InterlockedExchange(&s_hud_lock, 0);
    for (u32 i = 0; i < LD_HUD_PARTS; i++) if (s_hud_use[i].scale == 0.0f) { s_hud_use[i].scale = 1.0f; s_hud_use[i].alpha = 1.0f; }      /* never set */
    g.rsx.regs[0x0100 >> 2] = 0;               /* a mark of the frame before never reaches into this one */
}
static int ld_over_now(const rsx_dsp_surface* sf);
static int ld_hud_over(void)                   /* see-through and without a look at the depth, over the finished picture */
{
    if ((rsx_dsp_reg(&g.rsx, M_DEPTH_TEST_ENABLE) & 1u) || !(rsx_dsp_reg(&g.rsx, M_BLEND_ENABLE) & 1u)) return 0;
    rsx_dsp_surface sf; rsx_dsp_get_surface(&g.rsx, &sf); return ld_over_now(&sf);
}
static const ld_hud_opt* ld_hud_now(void)      /* the part this draw belongs to, or none */
{
    const u32 m = g.rsx.regs[0x0100 >> 2];
    if (s_hud_used && s_hud_use[LD_HUD_MODELS].alpha != 1.0f && (m & 0xFFu) == 0u && ld_hud_over()) return &s_hud_use[LD_HUD_MODELS];
    return s_hud_used && (m & 0xFFFF0000u) == LD_HUD_MARK && (m & 0xFFu) != 0u ? &s_hud_use[m & 0xFFu] : NULL;
}
static int ld_hud_insert(char* text, size_t cap, const char* line, const char* more)      /* behind the line that begins like this */
{
    char* p = strstr(text, line); if (!p || !(p = strchr(p, '\n'))) return 0;
    p++; const size_t rest = strlen(p) + 1u, ml = strlen(more);
    if ((size_t)(p - text) + rest + ml > cap) return 0;
    memmove(p + ml, p, rest); memcpy(p, more, ml);
    return 1;
}
static int ld_text_hud(char* text, size_t cap)
{
    return strstr(text, "    Out.pos = float4(_p.xyz") && strstr(text, "    Out.col0 = o[1];") &&
           ld_hud_insert(text, cap, "    Out.pos = float4(_p.xyz", "    Out.pos.xy = Out.pos.xy * vp_hud.x + vp_hud.yz * Out.pos.w;\n") &&
           ld_hud_insert(text, cap, "    float4 vp_posoffset;", "    float4 vp_hud;\n");
}
/* The fading is done to the colour a pixel program gives, for many of them (icons, frames, texts) do not look at the vertex's alpha.
 * It reads the vertex program's block (vp_hud, behind 512 + 2 constants). models: only what is drawn in perspective;
 * whole: the colour is already multiplied (source factor ONE), so it goes down with the alpha. */
static int ld_text_hud_fade(char* text, size_t cap, int models, int whole)
{
    static const char block[] = "cbuffer HudFade : register(b0) { float4 hud_before[514]; float4 hud_fade; };\n";
    char *at = NULL, *end, *entry = strstr(text, "cbuffer PSConstants"); char what[96], more[640]; int n;
    for (char* p = strstr(text, "    return "); p; p = strstr(p + 1, "    return ")) at = p;
    if (!at || !entry || !strstr(text, "SV_POSITION") || !(end = strstr(at, ";\n}\n")) || end[4]) return 0;
    const size_t len = (size_t)(end - at) - 11u; if (!len || len >= sizeof what) return 0;
    memcpy(what, at + 11, len); what[len] = 0;
    const int mrt = strstr(text, "struct PSOutput") != NULL; const char* const c = mrt ? "_hud.t0" : "_hud", *const part = whole ? "" : ".a";
    n = snprintf(more, sizeof more, "    %s _hud = %s;\n    %s%s%s *= hud_fade.w;\n    return _hud;\n}\n", mrt ? "PSOutput" : "float4", what,
                 models ? "if (abs(input.position.w - 1.0) > 1e-4) " : "", c, part);
    if (n < 0 || (size_t)n >= sizeof more || (size_t)(at - text) + (size_t)n + sizeof block > cap) return 0;
    memcpy(at, more, (size_t)n + 1u);
    memmove(entry + sizeof block - 1u, entry, strlen(entry) + 1u); memcpy(entry, block, sizeof block - 1u);
    return 1;
}
static void ld_hud_window(const ld_hud_opt* o, D3D12_RECT* r, float W, float H)      /* a window (scissor) goes where its contents go */
{
    if (r->left > 0 || (float)r->right < W) {
        r->left  = (LONG)((((float)r->left  * 2.0f / W - 1.0f) * o->scale + o->dx + 1.0f) * W * 0.5f);
        r->right = (LONG)((((float)r->right * 2.0f / W - 1.0f) * o->scale + o->dx + 1.0f) * W * 0.5f + 0.999f); }
    if (r->top > 0 || (float)r->bottom < H) {
        r->top    = (LONG)((1.0f - ((1.0f - (float)r->top    * 2.0f / H) * o->scale + o->dy)) * H * 0.5f);
        r->bottom = (LONG)((1.0f - ((1.0f - (float)r->bottom * 2.0f / H) * o->scale + o->dy)) * H * 0.5f + 0.999f); }
    if (r->left < 0) r->left = 0;
    if (r->top < 0) r->top = 0;
    if ((float)r->right > W) r->right = (LONG)W;
    if ((float)r->bottom > H) r->bottom = (LONG)H;
}
