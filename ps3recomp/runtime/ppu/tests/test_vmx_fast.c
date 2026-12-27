/* ppu_vmx.h's vector float ops against its per-lane forms, bit for bit (build with AVX2 + FMA). */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "../ppu_vmx.h"
static uint64_t st = 88172645463325252ull;
static uint32_t rnd(void) { st ^= st << 13; st ^= st >> 7; st ^= st << 17; return (uint32_t)(st >> 16); }
static const uint32_t edge[] = { 0, 0x80000000u, 1, 0x80000001u, 0x7FFFFF, 0x800000, 0x80800000u, 0x3F800000, 0xBF800000u, 0x7F7FFFFF,
    0xFF7FFFFFu, 0x7F800000, 0xFF800000u, 0x7FC00000, 0x7F800001, 0xFFC12345u, 0x34000000, 0x33800000 };
static void vec(uint8_t* v) { const int m = rnd() % 4; for (int i = 0; i < 4; i++) {
    uint32_t x = rnd(); if (m == 1) x = (x & 0x807FFFFFu) | ((0x70 + rnd() % 0x20) << 23);
    else if (m == 2 || (m == 3 && (rnd() & 1))) x = edge[x % (sizeof edge / 4)];
    vmx_sw(v, i, x); } }
int main(void) {
    int bad = 0; uint8_t a[16], b[16], c[16], f[16], g[16];
    for (int n = 0; n < 20000000; n++) {
        const uint32_t vscr = (n & 1) ? VMX_NJ : 0; vec(a); vec(b); vec(c);
        for (int k = 0; k < 14; k++) {
            uint32_t q = 0, w = 0;
            switch (k) {
            case 0: vmx_vaddfp(f, a, b, vscr); vmx_vaddfp_s(g, a, b, vscr); break;
            case 1: vmx_vsubfp(f, a, b, vscr); vmx_vsubfp_s(g, a, b, vscr); break;
            case 2: vmx_vmaddfp(f, a, b, c, vscr); vmx_vmaddfp_s(g, a, b, c, vscr); break;
            case 3: vmx_vmaxfp(f, a, b, vscr); vmx_vmaxfp_s(g, a, b, vscr); break;
            case 4: vmx_vminfp(f, a, b, vscr); vmx_vminfp_s(g, a, b, vscr); break;
            case 5: vmx_vrefp(f, b, vscr); vmx_vrefp_s(g, b, vscr); break;
            case 6: vmx_vrsqrtefp(f, b, vscr); vmx_vrsqrtefp_s(g, b, vscr); break;
            case 7: q = vmx_vcmpeqfp(f, a, (n & 8) ? a : b); w = vmx_vcmpeqfp_s(g, a, (n & 8) ? a : b); break;
            case 8: q = vmx_vcmpgefp(f, a, b); w = vmx_vcmpgefp_s(g, a, b); break;
            case 9: q = vmx_vcmpgtfp(f, a, b); w = vmx_vcmpgtfp_s(g, a, b); break;
            case 10: vmx_vperm(f, a, b, c); vmx_vperm_s(g, a, b, c); break;
            case 11: case 12: { _Alignas(16) uint8_t m[16]; memcpy(m, a, 16);
                if (k == 11) { vmx_lvlx(f, m, n >> 1 & 15); vmx_lvlx_s(g, m, n >> 1 & 15); }
                else { vmx_lvrx(f, m, n >> 1 & 15); vmx_lvrx_s(g, m, n >> 1 & 15); } break; }
            default: vmx_vnmsubfp(f, a, b, c, vscr); vmx_vnmsubfp_s(g, a, b, c, vscr); }
            if ((memcmp(f, g, 16) || q != w) && bad++ < 10) { printf("op %d vscr %X:", k, vscr);
                for (int i = 0; i < 4; i++) printf(" a%08X b%08X c%08X f%08X g%08X;", vmx_w(a, i), vmx_w(b, i), vmx_w(c, i), vmx_w(f, i), vmx_w(g, i)); puts(""); }
        } }
    printf("20M vectors per op, %d mismatches\n", bad); return bad != 0;
}
