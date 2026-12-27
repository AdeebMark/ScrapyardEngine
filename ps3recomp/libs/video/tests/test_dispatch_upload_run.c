/* rsx_dispatch_upload_run against rsx_dispatch_method word by word: random runs in and around
 * the transform program and constant windows, the whole dispatcher compared after each. */
#include "../rsx_dispatch.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned long long st = 88172645463325252ull;
static u32 rnd(void) { st ^= st << 13; st ^= st >> 7; st ^= st << 17; return (u32)(st >> 16); }
int main(void) {
    rsx_dispatch *a = calloc(1, sizeof *a), *b = calloc(1, sizeof *b);
    int taken = 0, bad = 0;
    rsx_dispatch_init(a, NULL); rsx_dispatch_init(b, NULL);
    for (int r = 0; r < 60000 && bad < 5; r++) {
        static const u32 base[] = { 0x0B80, 0x1EFC, 0x1F00, 0x1E9C, 0x0B70, 0x1EF0 };
        const u32 m = base[rnd() % 6] + (rnd() % 34) * (rnd() & 4), n = rnd() % 40;
        u8 w[160];
        for (int i = 0; i < 160; i++) w[i] = (u8)rnd();
        if (rnd() & 1) { w[0] = w[1] = 0; w[2] &= 1; }            /* a load slot in range, mostly */
        if (!(rnd() & 7)) { rsx_dispatch_method(a, 0x1E9C, rnd() % 520); b->regs[0x1E9C >> 2] = a->regs[0x1E9C >> 2]; b->seen[0x1E9C >> 2]++; }
        if (!rsx_dispatch_upload_run(b, m, w, n)) continue;
        taken++;
        for (u32 i = 0; i < n; i++)
            rsx_dispatch_method(a, m + i * 4, (u32)w[i * 4] << 24 | w[i * 4 + 1] << 16 | w[i * 4 + 2] << 8 | w[i * 4 + 3]);
        if (memcmp(a, b, sizeof *a)) { bad++; printf("differs: method %04X count %u\n", m, n); memcpy(b, a, sizeof *a); }
    }
    printf("%d runs taken, %d different\n", taken, bad);
    /* rsx_dispatch_run: any methods, incrementing or not. */
    for (int r = 0; r < 200000 && bad < 5; r++) {
        const u32 n = 1 + rnd() % 40, step = rnd() & 7 ? 4 : 0;
        const u32 m = (rnd() & 15 ? rnd() % 0x2000 : rnd() % 0xFF00) & ~3u;
        u8 w[160];
        for (int i = 0; i < 160; i++) w[i] = rnd() & 3 ? 0 : (u8)(rnd() & 3);
        rsx_dispatch_run(b, m, step, w, n);
        for (u32 i = 0; i < n; i++)
            rsx_dispatch_method(a, m + i * step, (u32)w[i * 4] << 24 | w[i * 4 + 1] << 16 | w[i * 4 + 2] << 8 | w[i * 4 + 3]);
        if (memcmp(a, b, sizeof *a)) { bad++; printf("run differs: method %04X step %u count %u\n", m, step, n); memcpy(b, a, sizeof *a); }
    }
    printf("method runs: %d different\n", bad);
    return bad != 0 || taken < 1000;
}
