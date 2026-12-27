/* Part of rsx_live_draw.c: what DLSS asks of this renderer (rsx_upscale.h). */
static void ld_ups_unbind(void) { g_ld_list_epoch++; }
static void ld_ups_nothing(void) { }
static void ld_ups_mark(u32 tag) { (void)tag; }
static void ld_ups_call(void (*f)(ID3D12GraphicsCommandList* l, const void* data), const void* data, uint32_t bytes) { (void)bytes; f(g.list, data); }
static ID3D12Resource* ld_ups_depth(void)              /* the depth buffer of the scene */
{
    for (u32 i = 0; i < g.n_zdepths; i++)
        if (g.zdepths[i].tex && g.zdepths[i].location == 0u && g.zdepths[i].offset == 0x1870000u && g.zdepths[i].k == ld_scene_scale()) return g.zdepths[i].tex;
    return NULL;
}
static volatile LONG s_ups_flip;                       /* F6 */
void rsx_live_draw_toggle_dlss(void) { if (pf_ups_wanted()) InterlockedExchange(&s_ups_flip, 1); }
/* The title's frame ends where it flips, not where it is presented: a present may come late, with the next scene
 * begun, or once for two frames. Without flip snapshots the present is all there is. */
static void ld_frame_over(void)
{
    s_ld_flips++; g.rsx.gen_rs++; ld_hud_frame();
    if (ld_step_used()) { ld_step_phase(0); s_step_done = 0; if (s_step_a) ld_step_twins(0, 0); }
    ups_frame_over();
}
static void ld_ups_present(void)
{
    extern u8* vm_base;
    static int off, kind, quality;
    static u32 seen;
    if (seen == s_ld_flips) ld_frame_over();
    seen = s_ld_flips;
    if (!pf_ups_wanted() || !vm_base) return;
    const ups_host_t h = { g.dev, vm_base, ld_ups_unbind, ld_ups_mark, retire_texture, ld_ups_nothing, g.queue, ld_ups_call, NULL };
    if (InterlockedExchange(&s_ups_flip, 0)) {
        if (!off) rsx_upscale_get(&kind, &quality);
        off = !off;
        rsx_upscale_set(off ? UPS_OFF : kind, quality);
        const char* const u = getenv("LD_UPSCALER"); char say[16];
        snprintf(say, sizeof say, "%s %s", u && !strcmp(u, "fsr") ? "FSR" : u && !strcmp(u, "xess") ? "XESS" : "DLSS", off ? "OFF" : "ON"); rsx_live_draw_notice(say, 2500);
    }
    ups_scene_size(ld_scene_scale() * 4u);
    ups_present(&h, g_ld_frames, ReadAcquire(&s_pf.state) < 0 ? 0u : ld_render_scale() * 4u, ReadAcquire(&s_pf.state) == 2);
}
