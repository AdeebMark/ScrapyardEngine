/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Part of rsx_live_draw.c: where the upscaler (rsx_upscale.h) comes in between two pictures. */
static ID3D12Resource* ld_ups_depth(void)              /* the depth buffer of the scene */
{
    const u32 scale = ld_scene_scale(); const zdepth_t *z = g.zdepths, *const end = z + g.n_zdepths;
    while (z < end && !(z->offset == 0x1870000u && z->k == scale && !z->location && z->tex)) z++;
    return z < end ? z->tex : NULL;
}
void rsx_live_draw_toggle_dlss(void) { ups_switch(); }  /* F6 */
/* The title's frame ends where it flips, not where it is presented: a present may come late, with the next scene
 * begun, or once for two frames. Without flip snapshots the present is all there is. */
static void ld_frame_over(void)
{
    s_ld_flips++; g.rsx.gen_rs++; ld_hud_frame();
    if (ld_two_sizes()) ld_frame_goes(LD_FRAME_NEW);
    ups_frame_over();
}
static void ld_ups_present(void)
{
    extern u8* vm_base;
    static u32 seen;
    if (seen == s_ld_flips) ld_frame_over();
    seen = s_ld_flips;
    if (!pf_ups_wanted() || !vm_base) return;
    const ups_host host = { g.dev, g.queue, vm_base, retire_texture, rsx_live_draw_notice }; const LONG chain = ReadAcquire(&s_pf.state);      /* what lays its picture out: 2 there, 0 and 1 coming, below never */
    ups_sizes size = { PF_W * ld_scene_scale(), PF_H * ld_scene_scale(), PF_W * ld_render_scale(), PF_H * ld_render_scale() }; if (chain < 0) size.w = 0;
    ups_between(&host, &size, chain == 2);
}
