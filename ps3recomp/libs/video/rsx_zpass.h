/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
#ifndef RSX_ZPASS_H
#define RSX_ZPASS_H
/* How many pixels of a draw were visible (NV4097 0x17C8 clear, 0x17CC count, GET_REPORT type 1). Included once, by rsx_live_draw.c.
 *
 * Twisted Metal draws an unseen square where a light is and divides the pixels that passed the depth test by the square's size: that is how
 * strong the light's lens flare gets. Always answering "65535" made the flares white discs, and they shone through mountains.
 * The card counts each such draw; the numbers are there when it has passed the frame, one to three frames later, and go to the
 * report then (gcm_report_store). Until then a report keeps what it had. RSX_ZPASS=0: the old answer.
 * All of it on the RSX thread. */
#define ZP_ROOM 128u
extern void gcm_report_store(u32 index, u32 value);
static struct {
    int state;                                                   /* 0 not made, 1 made, -1 not possible */
    ID3D12QueryHeap* heap; ID3D12Resource* back; const u64* seen;
    u32 round, open;                                             /* the count that is running; its draw's slot + 1 */
    struct { u32 round, k; u64 fence; } draw[ZP_ROOM];
    struct { u32 round, index; u64 fence; } want[ZP_ROOM];
    u32 d0, d1, w0, w1;                                          /* first and one past the last, both rings */
} s_zp;
static int zp_ready(void)
{
    if (s_zp.state) return s_zp.state > 0;
    if (!g.ready) return 0;
    const char* e = getenv("RSX_ZPASS"); s_zp.state = -1;
    if (e && atoi(e) == 0) return 0;
    D3D12_QUERY_HEAP_DESC q = {0}; q.Type = D3D12_QUERY_HEAP_TYPE_OCCLUSION; q.Count = ZP_ROOM;
    D3D12_HEAP_PROPERTIES hp = {0}; hp.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC rd = {0}; rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; rd.Width = 8u * ZP_ROOM; rd.Height = 1; rd.DepthOrArraySize = 1; rd.MipLevels = 1; rd.SampleDesc.Count = 1; rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    void* at = NULL;
    if (FAILED(g.dev->lpVtbl->CreateQueryHeap(g.dev, &q, &IID_ID3D12QueryHeap, (void**)&s_zp.heap)) ||
        FAILED(g.dev->lpVtbl->CreateCommittedResource(g.dev, &hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COPY_DEST, NULL, &IID_ID3D12Resource, (void**)&s_zp.back)) ||
        FAILED(s_zp.back->lpVtbl->Map(s_zp.back, 0, NULL, &at))) { fprintf(stderr, "[zpass] the card cannot count: reports say \"visible\"\n"); return 0; }
    s_zp.seen = (const u64*)at; s_zp.state = 1; return 1;
}
/* Reports whose frame the card has passed. */
static void zp_poll(void)
{
    if (s_zp.w0 == s_zp.w1) return;
    const u64 done = g.fence->lpVtbl->GetCompletedValue(g.fence);
    for (; s_zp.w0 != s_zp.w1; s_zp.w0++) {
        const u32 w = s_zp.w0 % ZP_ROOM, round = s_zp.want[w].round; if (s_zp.want[w].fence > done) break;
        double n = 0; u32 draws = 0;
        for (; s_zp.d0 != s_zp.d1; s_zp.d0++) {
            const u32 d = s_zp.d0 % ZP_ROOM; if ((s32)(s_zp.draw[d].round - round) > 0) break;
            if (s_zp.draw[d].round == round) draws++, n += (double)s_zp.seen[d] / (s_zp.draw[d].k * s_zp.draw[d].k);      /* in the title's pixels */
        }
        { static int log = -1; static u32 said; if (log < 0) log = getenv("RSX_ZPASS_LOG") != NULL; if (log && said++ < 40000) fprintf(stderr, "[zpass] report %u: %.1f from %u draws\n", s_zp.want[w].index, n, draws); }
        gcm_report_store(s_zp.want[w].index, (u32)(n + 0.5));
    }
}
void rsx_live_draw_zpass_clear(void) { s_zp.round++; if (s_zp.state > 0) zp_poll(); }
int rsx_live_draw_zpass_report(u32 index)      /* 1 = the answer will come; 0 = nobody counts */
{
    if (!zp_ready()) return 0;
    zp_poll(); if (s_zp.w1 - s_zp.w0 >= ZP_ROOM) return 1;
    const u32 w = s_zp.w1++ % ZP_ROOM; s_zp.want[w].round = s_zp.round; s_zp.want[w].index = index; s_zp.want[w].fence = g.fence_value + 1u; return 1;
}
/* Around one draw of the title into a target that is k times the title's size each way. */
static void zp_before(u32 k)
{
    s_zp.open = 0; if (!(rsx_dsp_reg(&g.rsx, 0x17CC) & 1u) || !zp_ready()) return;
    if (s_zp.d1 - s_zp.d0 >= ZP_ROOM) s_zp.d0++;                    /* draws nobody asked about */
    const u32 d = s_zp.d1++ % ZP_ROOM; s_zp.draw[d].round = s_zp.round; s_zp.draw[d].k = k ? k : 1u; s_zp.draw[d].fence = g.fence_value + 1u; s_zp.open = d + 1u;
    g.list->lpVtbl->BeginQuery(g.list, s_zp.heap, D3D12_QUERY_TYPE_OCCLUSION, d);
}
static void zp_after(void)
{
    if (!s_zp.open) return;
    const u32 d = s_zp.open - 1u; s_zp.open = 0;
    g.list->lpVtbl->EndQuery(g.list, s_zp.heap, D3D12_QUERY_TYPE_OCCLUSION, d);
    g.list->lpVtbl->ResolveQueryData(g.list, s_zp.heap, D3D12_QUERY_TYPE_OCCLUSION, d, 1, s_zp.back, 8u * d);
}
#endif
