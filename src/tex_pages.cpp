/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The title's pager of detailed textures (TexPageMgr, func_003BF560, once a frame): 28 MB of video memory kept packed.
 * State (+0x6A58): 2 choose, 3 mark what goes, 4 move the rest together, 5 load.
 *
 * Its fault, func_003BF038: the pages that may go are sorted by age (clock 0x017B0DE4 minus the page's +0x24). A page of age 0 is counted but not put
 * into the list. The count is then taken off the number of pages, so pages that are still there are forgotten, and the pool grows past its end over the
 * map's own textures: the pink or purple ground. At 30 pictures a second no page is left within the tick it was last used in; without a limit some are.
 * So such a page is made one tick older before the choice. TM_TEXPAGE_FIX=0 = as the title does; TM_TEXPAGE_LOG=1 prints every step. */
#include "ppu_recomp.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

void func_003BF560_lifted(ppu_context* ctx);

static void older(uint32_t m)
{
    const uint32_t raw = vm_read32(0x017B0DE4u); float f; memcpy(&f, &raw, 4);
    if (!(f >= 1.f && f < 2147483648.f)) return;
    const uint32_t now = (uint32_t)f, sets = vm_read32(m + 0x6A74);
    unsigned n = 0;
    for (uint32_t s = 0; s < sets && s < 64; s++) {
        const uint32_t pages = vm_read32(m + 4 + s * 0x160 + 0x140), count = vm_read32(m + 4 + s * 0x160 + 0x144);
        for (uint32_t i = 0; pages && i < count; i++)
            if (vm_read32(pages + i * 0x30 + 0x1C) == 1 && vm_read32(pages + i * 0x30 + 0x24) == now) { vm_write32(pages + i * 0x30 + 0x24, now - 1); n++; }
    }
    static unsigned said; if (n && said++ < 3) fprintf(stderr, "[texpage] %u pages used in this very tick (%u) made one older\n", n, now);
}

void func_003BF560(ppu_context* ctx)
{
    static const bool say = getenv("TM_TEXPAGE_LOG") != nullptr;
    static const bool fix = [] { const char* e = getenv("TM_TEXPAGE_FIX"); return !e || atoi(e) != 0; }();
    const uint32_t m = (uint32_t)ctx->gpr[3], was = vm_read32(m + 0x6A58);
    if (fix && was == 2) older(m);
    func_003BF560_lifted(ctx);
    const uint32_t now = vm_read32(m + 0x6A58), top = vm_read32(m + 0x6A54) - vm_read32(m + 0x5A48), left = vm_read32(m + 0x6A5C);
    if (top > 0x1C00000u && now == 5) { static unsigned n; if (n++ < 4) fprintf(stderr, "[texpage] PAST THE END of the pool: %07X\n", top); }
    if (!say) return;
    uint32_t sum = 0; const uint32_t n = (uint16_t)vm_read16(m + 0x6A66);
    for (uint32_t i = 0; i < n && i < 1024; i++) { const uint32_t it = vm_read32(m + 0x5A4C + 4 * i); sum += vm_read32(it + 0x10) + vm_read32(it + 0x14); }
    static uint32_t last[3]; const uint32_t v[3] = { now, top, left };
    if (!memcmp(last, v, sizeof v)) return;
    memcpy(last, v, sizeof v);
    fprintf(stderr, "[texpage] state %u -> %u, top %07X left %07X in %u pages %07X, victims %u, tick %08X\n", was, now, top, left, n, sum, vm_read16(m + 0x6A6A), vm_read32(0x017B0DE4u));
}
