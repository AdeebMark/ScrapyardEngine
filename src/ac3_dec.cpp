/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* AC-3 (A/52) decoder for the sound of the story videos.
 *
 * Written from the public specification, ETSI TS 102 366 v1.2.1 (clause numbers
 * below are its); no code from another decoder. One 1536-sample frame in, float
 * samples out, in the stream's own channel order. Plain C++, no dependency:
 * Windows no longer ships an AC-3 decoder of its own on every PC. */
#include "ac3_dec.h"

#include <math.h>
#include <string.h>

namespace {

/* ---- tables of clause 6.2.3, 4.4 -------------------------------------- */

const uint8_t kBndTab[50] = {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15,
    16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 31, 34, 37,
    40, 43, 46, 49, 55, 61, 67, 73, 79, 85, 97, 109, 121, 133, 157, 181,
    205, 229,
};
const uint8_t kLogAdd[256] = {
    64, 63, 62, 61, 60, 59, 58, 57, 56, 55, 54, 53, 52, 52, 51, 50, 49, 48, 47, 47, 46, 45, 44, 44,
    43, 42, 41, 41, 40, 39, 38, 38, 37, 36, 36, 35, 35, 34, 33, 33, 32, 32, 31, 30, 30, 29, 29, 28,
    28, 27, 27, 26, 26, 25, 25, 24, 24, 23, 23, 22, 22, 21, 21, 21, 20, 20, 19, 19, 19, 18, 18, 18,
    17, 17, 17, 16, 16, 16, 15, 15, 15, 14, 14, 14, 13, 13, 13, 13, 12, 12, 12, 12, 11, 11, 11, 11,
    10, 10, 10, 10, 10, 9, 9, 9, 9, 9, 8, 8, 8, 8, 8, 8, 7, 7, 7, 7, 7, 7, 6, 6,
    6, 6, 6, 6, 6, 6, 5, 5, 5, 5, 5, 5, 5, 5, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4,
    4, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 2, 2, 2, 2, 2, 2, 2, 2, 2,
    2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
};
const uint8_t kBapTab[64] = {
    0, 1, 1, 1, 1, 1, 2, 2, 3, 3, 3, 4, 4, 5, 5, 6,
    6, 6, 6, 7, 7, 7, 7, 8, 8, 8, 8, 9, 9, 9, 9, 10,
    10, 10, 10, 11, 11, 11, 11, 12, 12, 12, 12, 13, 13, 13, 13, 14,
    14, 14, 14, 14, 14, 14, 14, 15, 15, 15, 15, 15, 15, 15, 15, 15,
};
const uint16_t kHth0[50] = {
    0x4d0, 0x4d0, 0x440, 0x400, 0x3e0, 0x3c0, 0x3b0, 0x3b0, 0x3a0, 0x3a0,
    0x3a0, 0x3a0, 0x3a0, 0x390, 0x390, 0x390, 0x380, 0x380, 0x370, 0x370,
    0x360, 0x360, 0x350, 0x350, 0x340, 0x340, 0x330, 0x320, 0x310, 0x300,
    0x2f0, 0x2f0, 0x2f0, 0x2f0, 0x300, 0x310, 0x340, 0x390, 0x3e0, 0x420,
    0x460, 0x490, 0x4a0, 0x460, 0x440, 0x440, 0x520, 0x800, 0x840, 0x840,
};
const uint16_t kHth1[50] = {
    0x4f0, 0x4f0, 0x460, 0x410, 0x3e0, 0x3d0, 0x3c0, 0x3b0, 0x3b0, 0x3a0,
    0x3a0, 0x3a0, 0x3a0, 0x3a0, 0x390, 0x390, 0x390, 0x380, 0x380, 0x380,
    0x370, 0x370, 0x360, 0x360, 0x350, 0x350, 0x340, 0x340, 0x320, 0x310,
    0x300, 0x2f0, 0x2f0, 0x2f0, 0x2f0, 0x300, 0x320, 0x350, 0x390, 0x3e0,
    0x420, 0x450, 0x4a0, 0x490, 0x460, 0x440, 0x480, 0x630, 0x840, 0x840,
};
const uint16_t kHth2[50] = {
    0x580, 0x580, 0x4b0, 0x450, 0x420, 0x3f0, 0x3e0, 0x3d0, 0x3c0, 0x3b0,
    0x3b0, 0x3b0, 0x3a0, 0x3a0, 0x3a0, 0x3a0, 0x3a0, 0x3a0, 0x3a0, 0x3a0,
    0x390, 0x390, 0x390, 0x390, 0x380, 0x380, 0x380, 0x370, 0x360, 0x350,
    0x340, 0x330, 0x320, 0x310, 0x300, 0x2f0, 0x2f0, 0x2f0, 0x300, 0x310,
    0x330, 0x350, 0x3c0, 0x410, 0x470, 0x4a0, 0x460, 0x440, 0x450, 0x4e0,
};

const uint16_t* const kHth[3] = { kHth0, kHth1, kHth2 };
const int kSlowDec[4]  = { 0x0f, 0x11, 0x13, 0x15 };
const int kFastDec[4]  = { 0x3f, 0x53, 0x67, 0x7b };
const int kSlowGain[4] = { 0x540, 0x4d8, 0x478, 0x410 };
const int kDbPerBit[4] = { 0x000, 0x700, 0x900, 0xb00 };
const int kFloor[8]    = { 0x2f0, 0x2b0, 0x270, 0x230, 0x1f0, 0x170, 0x0f0, -2048 };
const int kBitRate[19] = { 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224,
                           256, 320, 384, 448, 512, 576, 640 };
const int kFrontChans[8] = { 2, 1, 2, 3, 3, 4, 4, 5 };
/* Mantissa bits of the ungrouped quantizers (bap 3 and 5..15). */
const int kMantBits[16] = { 0, 0, 0, 3, 0, 4, 5, 6, 7, 8, 9, 10, 11, 12, 14, 16 };

struct Tables {
    uint8_t mask_band[256];          /* bin -> band (masktab) */
    float   window[256];             /* first half of the 512-point window */
    float   pow2neg[64];             /* 2^-n */
    float   c1[128], s1[128];        /* xcos1/xsin1 (512) */
    float   c2[64],  s2[64];         /* xcos2/xsin2 (256) */
    float   fc[64],  fs[64];         /* e^(+j 2 pi k / 128) */
    uint8_t rev[128];

    Tables()
    {
        memset(mask_band, 0, sizeof mask_band);
        for (int b = 0; b < 50; b++)
            for (int i = kBndTab[b]; i < (b < 49 ? kBndTab[b + 1] : 253); i++) mask_band[i] = (uint8_t)b;
        /* Table 6.33 is a Kaiser-Bessel derived window, alpha 5: computed, the
         * printed values are the same rounded to five digits. */
        const double pi = 3.14159265358979323846;
        double sum = 0, acc = 0, k[257];
        for (int i = 0; i <= 256; i++) {
            const double r = 2.0 * i / 256.0 - 1.0;
            const double x = pi * 5.0 * sqrt(r * r < 1.0 ? 1.0 - r * r : 0.0) * 0.5;
            double t = 1, s = 1;
            for (int n = 1; n < 60; n++) { t *= (x / n) * (x / n); s += t; }
            k[i] = s; sum += s;
        }
        for (int i = 0; i < 256; i++) { acc += k[i]; window[i] = (float)sqrt(acc / sum); }
        for (int i = 0; i < 64; i++) pow2neg[i] = (float)ldexp(1.0, -i);
        for (int i = 0; i < 128; i++) {
            const double a = 2 * pi * (8 * i + 1) / (8.0 * 512);
            c1[i] = (float)-cos(a); s1[i] = (float)-sin(a);
            int r = 0; for (int b = 0; b < 7; b++) if (i & (1 << b)) r |= 64 >> b;
            rev[i] = (uint8_t)r;
        }
        for (int i = 0; i < 64; i++) {
            const double a = 2 * pi * (8 * i + 1) / (4.0 * 512);
            c2[i] = (float)-cos(a); s2[i] = (float)-sin(a);
            fc[i] = (float)cos(2 * pi * i / 128); fs[i] = (float)sin(2 * pi * i / 128);
        }
    }
};
const Tables& T() { static const Tables t; return t; }

inline int imin(int a, int b) { return a < b ? a : b; }
inline int imax(int a, int b) { return a > b ? a : b; }

/* ---- bits -------------------------------------------------------------- */

struct Bits {
    const uint8_t* p; int pos, end; bool over;
    uint32_t get(int n)
    {
        if (n == 0) return 0;
        if (pos + n > end) { over = true; pos = end; return 0; }
        uint32_t v = 0;
        for (int left = n; left > 0; ) {
            const int avail = 8 - (pos & 7), take = left < avail ? left : avail;
            v = (v << take) | ((p[pos >> 3] >> (avail - take)) & ((1u << take) - 1));
            pos += take; left -= take;
        }
        return v;
    }
    void skip(int n) { if (pos + n > end) { over = true; pos = end; } else pos += n; }
};

/* ---- inverse transform (clause 6.9.4) ----------------------------------- */

/* In-place inverse complex FFT of n = 128 or 64 points, unscaled. */
void ifft(float* re, float* im, int n)
{
    const Tables& t = T();
    const int sh = n == 128 ? 0 : 1;
    for (int i = 0; i < n; i++) {
        const int j = t.rev[i] >> sh;
        if (j > i) { float a = re[i]; re[i] = re[j]; re[j] = a; a = im[i]; im[i] = im[j]; im[j] = a; }
    }
    for (int len = 2; len <= n; len <<= 1) {
        const int half = len >> 1, step = 128 / len;
        for (int s = 0; s < n; s += len)
            for (int k = 0; k < half; k++) {
                const float wr = t.fc[k * step], wi = t.fs[k * step];
                float* ar = &re[s + k]; float* ai = &im[s + k];
                float* br = ar + half;  float* bi = ai + half;
                const float xr = *br * wr - *bi * wi, xi = *br * wi + *bi * wr;
                *br = *ar - xr; *bi = *ai - xi; *ar += xr; *ai += xi;
            }
    }
}

/* Coefficients X[0], X[stride], ... (2n of them) -> y[0..n), clause steps 2-4. */
void half_transform(const float* X, int stride, int n, const float* c, const float* s,
                    float* yr, float* yi)
{
    for (int k = 0; k < n; k++) {
        const float a = X[(2 * n - 2 * k - 1) * stride], b = X[2 * k * stride];
        yr[k] = a * c[k] - b * s[k];
        yi[k] = b * c[k] + a * s[k];
    }
    ifft(yr, yi, n);
    for (int k = 0; k < n; k++) {
        const float r = yr[k], i = yi[k];
        yr[k] = r * c[k] - i * s[k];
        yi[k] = i * c[k] + r * s[k];
    }
}

/* One block of one channel: 256 coefficients -> 256 samples, overlap in delay. */
void imdct(const float* X, bool split, float* delay, float* pcm)
{
    const Tables& t = T();
    const float* w = t.window;
    float x[512];
    if (!split) {
        float yr[128], yi[128];
        half_transform(X, 1, 128, t.c1, t.s1, yr, yi);
        for (int n = 0; n < 64; n++) {
            x[2 * n]           = -yi[64 + n]      * w[2 * n];
            x[2 * n + 1]       =  yr[64 - n - 1]  * w[2 * n + 1];
            x[128 + 2 * n]     = -yr[n]           * w[128 + 2 * n];
            x[128 + 2 * n + 1] =  yi[128 - n - 1] * w[128 + 2 * n + 1];
            x[256 + 2 * n]     = -yr[64 + n]      * w[256 - 2 * n - 1];
            x[256 + 2 * n + 1] =  yi[64 - n - 1]  * w[256 - 2 * n - 2];
            x[384 + 2 * n]     =  yi[n]           * w[128 - 2 * n - 1];
            x[384 + 2 * n + 1] = -yr[128 - n - 1] * w[128 - 2 * n - 2];
        }
    } else {
        float r1[64], i1[64], r2[64], i2[64];
        half_transform(X,     2, 64, t.c2, t.s2, r1, i1);
        half_transform(X + 1, 2, 64, t.c2, t.s2, r2, i2);
        for (int n = 0; n < 64; n++) {
            x[2 * n]           = -i1[n]          * w[2 * n];
            x[2 * n + 1]       =  r1[64 - n - 1] * w[2 * n + 1];
            x[128 + 2 * n]     = -r1[n]          * w[128 + 2 * n];
            x[128 + 2 * n + 1] =  i1[64 - n - 1] * w[128 + 2 * n + 1];
            x[256 + 2 * n]     = -r2[n]          * w[256 - 2 * n - 1];
            x[256 + 2 * n + 1] =  i2[64 - n - 1] * w[256 - 2 * n - 2];
            x[384 + 2 * n]     =  i2[n]          * w[128 - 2 * n - 1];
            x[384 + 2 * n + 1] = -r2[64 - n - 1] * w[128 - 2 * n - 2];
        }
    }
    for (int n = 0; n < 256; n++) { pcm[n] = 2.0f * (x[n] + delay[n]); delay[n] = x[256 + n]; }
}

/* ---- exponents and bit allocation (clauses 6.1, 6.2) --------------------- */

enum { CPL = 5, LFE = 6, NCH = 7 };   /* 0..4 = full-bandwidth channels */

struct Delta { int mode, nseg; int off[8], len[8], ba[8]; };

int calc_lowcomp(int a, int b0, int b1, int bin)
{
    if (bin < 20) {
        if (b0 + 256 == b1) return bin < 7 ? 384 : 320;
        return b0 > b1 ? imax(0, a - 64) : a;
    }
    return imax(0, a - 128);
}

struct AllocParams { int sdecay, fdecay, sgain, dbknee, floor; };

void bit_alloc(const AllocParams& p, const uint8_t* exp, int start, int end, int fscod,
               int fgain, int snroffset, int fastleak, int slowleak, const Delta* d, uint8_t* bap)
{
    const Tables& t = T();
    int psd[256], bnd[51], excite[50], mask[50];
    for (int i = start; i < end; i++) psd[i] = 3072 - (exp[i] << 7);

    const int b0 = t.mask_band[start], b1 = t.mask_band[end - 1] + 1;
    for (int b = b0, i = start; b < b1; b++) {
        const int last = imin(b < 49 ? kBndTab[b + 1] : 253, end);
        int v = psd[i++];
        for (; i < last; i++) {
            const int c = v - psd[i], a = imin((c < 0 ? -c : c) >> 1, 255);
            v = (c >= 0 ? v : psd[i]) + kLogAdd[a];
        }
        bnd[b] = v;
    }
    bnd[b1] = 0;   /* read by the last lowcomp step only, where it does not count */

    int begin = b0;
    if (b0 == 0) {
        const bool lfe = b1 == 7;
        int low = calc_lowcomp(0, bnd[0], bnd[1], 0);
        excite[0] = bnd[0] - fgain - low;
        low = calc_lowcomp(low, bnd[1], bnd[2], 1);
        excite[1] = bnd[1] - fgain - low;
        begin = 7;
        for (int b = 2; b < 7; b++) {
            const bool next = !(lfe && b == 6);
            if (next) low = calc_lowcomp(low, bnd[b], bnd[b + 1], b);
            fastleak = bnd[b] - fgain;
            slowleak = bnd[b] - p.sgain;
            excite[b] = fastleak - low;
            if (next && bnd[b] <= bnd[b + 1]) { begin = b + 1; break; }
        }
        for (int b = begin; b < imin(b1, 22); b++) {
            if (!(lfe && b == 6)) low = calc_lowcomp(low, bnd[b], bnd[b + 1], b);
            fastleak = imax(fastleak - p.fdecay, bnd[b] - fgain);
            slowleak = imax(slowleak - p.sdecay, bnd[b] - p.sgain);
            excite[b] = imax(fastleak - low, slowleak);
        }
        begin = 22;
    }
    for (int b = begin; b < b1; b++) {
        fastleak = imax(fastleak - p.fdecay, bnd[b] - fgain);
        slowleak = imax(slowleak - p.sdecay, bnd[b] - p.sgain);
        excite[b] = imax(fastleak, slowleak);
    }

    for (int b = b0; b < b1; b++) {
        if (bnd[b] < p.dbknee) excite[b] += (p.dbknee - bnd[b]) >> 2;
        mask[b] = imax(excite[b], kHth[fscod][b]);
    }
    if (d && d->mode == 1) {
        int b = b0;
        for (int s = 0; s < d->nseg; s++) {
            b += d->off[s];
            const int delta = (d->ba[s] >= 4 ? d->ba[s] - 3 : d->ba[s] - 4) * 128;
            for (int k = 0; k < d->len[s]; k++, b++) if (b < b1) mask[b] += delta;
        }
    }
    for (int b = b0, i = start; b < b1; b++) {
        const int last = imin(b < 49 ? kBndTab[b + 1] : 253, end);
        const int m = (imax(0, mask[b] - snroffset - p.floor) & 0x1fe0) + p.floor;
        for (; i < last; i++) bap[i] = kBapTab[imin(63, imax(0, (psd[i] - m) >> 5))];
    }
}

/* ngrps groups of three differences, each used for grpsize bins. */
bool read_exponents(Bits& b, int absexp, int ngrps, int grpsize, uint8_t* out, int room)
{
    int e = absexp, n = 0;
    for (int g = 0; g < ngrps; g++) {
        const int v = (int)b.get(7);
        if (v >= 125) return false;
        const int d[3] = { v / 25, (v % 25) / 5, v % 5 };
        for (int i = 0; i < 3; i++) {
            e += d[i] - 2;
            if (e < 0 || e > 24) return false;
            for (int k = 0; k < grpsize; k++) if (n < room) out[n++] = (uint8_t)e;
        }
    }
    return true;
}

/* ---- mantissas (clause 6.3) ---------------------------------------------- */

struct Mantissas {
    Bits& b;
    int n1 = 0, n2 = 0, n4 = 0;
    float q1[3], q2[3], q4[2];
    explicit Mantissas(Bits& bits) : b(bits) {}
    static float sym(int code, int levels) { return (float)(2 * code - (levels - 1)) / (float)levels; }
    float next(int bap)
    {
        switch (bap) {
        case 1:
            if (!n1) { const int g = (int)b.get(5); q1[0] = sym(g / 9, 3); q1[1] = sym(g % 9 / 3, 3); q1[2] = sym(g % 3, 3); n1 = 3; }
            return q1[3 - n1--];
        case 2:
            if (!n2) { const int g = (int)b.get(7); q2[0] = sym(g / 25, 5); q2[1] = sym(g % 25 / 5, 5); q2[2] = sym(g % 5, 5); n2 = 3; }
            return q2[3 - n2--];
        case 3: return sym((int)b.get(3), 7);
        case 4:
            if (!n4) { const int g = (int)b.get(7); q4[0] = sym(g / 11, 11); q4[1] = sym(g % 11, 11); n4 = 2; }
            return q4[2 - n4--];
        case 5: return sym((int)b.get(4), 15);
        default: {
            const int bits = kMantBits[bap];
            const int v = (int)(b.get(bits) << (32 - bits)) >> (32 - bits);
            return (float)v / (float)(1 << (bits - 1));
        }
        }
    }
};

}  // namespace

/* ---- frame ---------------------------------------------------------------- */

void ac3_dec_init(Ac3Dec* d) { memset(d, 0, sizeof *d); d->rng = 0x1234567u; }

int ac3_frame_info(const uint8_t* p, int size, int* channels, int* rate)
{
    if (size < 8 || p[0] != 0x0B || p[1] != 0x77) return 0;
    const int fscod = p[4] >> 6, code = p[4] & 63, bsid = p[5] >> 3;
    if (fscod == 3 || code > 37 || bsid > 8) return 0;
    const int kbps = kBitRate[code >> 1];
    int words = 0;
    if (fscod == 0) words = kbps * 2;
    else if (fscod == 1) words = kbps * 96000 / 44100 + (code & 1);
    else words = kbps * 3;
    const int acmod = p[6] >> 5;
    Bits b = { p, 51, size * 8, false };
    if ((acmod & 1) && acmod != 1) b.skip(2);
    if (acmod & 4) b.skip(2);
    if (acmod == 2) b.skip(2);
    if (channels) *channels = kFrontChans[acmod] + (int)b.get(1);
    if (rate) *rate = fscod == 0 ? 48000 : fscod == 1 ? 44100 : 32000;
    return words * 2;
}

int ac3_decode_frame(Ac3Dec* D, const uint8_t* p, int size, float* out)
{
    int channels = 0;
    const int bytes = ac3_frame_info(p, size, &channels, nullptr);
    if (!bytes || bytes > size) return 0;
    const Tables& t = T();
    Bits b = { p, 32, bytes * 8, false };

    const int fscod = (int)b.get(2);
    b.skip(6 + 5 + 3);
    const int acmod = (int)b.get(3);
    if ((acmod & 1) && acmod != 1) b.skip(2);
    if (acmod & 4) b.skip(2);
    if (acmod == 2) b.skip(2);
    const bool lfeon = b.get(1) != 0;
    for (int i = 0; i < (acmod == 0 ? 2 : 1); i++) {
        b.skip(5);
        if (b.get(1)) b.skip(8);
        if (b.get(1)) b.skip(8);
        if (b.get(1)) b.skip(7);
    }
    b.skip(2);
    if (b.get(1)) b.skip(14);
    if (b.get(1)) b.skip(14);
    if (b.get(1)) b.skip(((int)b.get(6) + 1) * 8);

    const int nf = kFrontChans[acmod];
    /* State that lasts for one frame: block 0 always sends all of it. */
    bool cplinu = false, chincpl[5] = {}, phsflginu = false, phsflg[18] = {}, remat[4] = {};
    int cplbegf = 0, cplendf = 0, nsub = 0, nbnd = 0, sub2bnd[18] = {};
    float cplco[5][18] = {};
    float gain[2] = { 1.0f, 1.0f };
    int start[NCH] = {}, end[NCH] = {}, bw[5] = {};
    uint8_t exp[NCH][256], bap[NCH][256];
    memset(exp, 0, sizeof exp); memset(bap, 0, sizeof bap);
    AllocParams ap = {};
    int csnr = 0, fsnr[NCH] = {}, fg[NCH] = {}, cplfleak = 0, cplsleak = 0;
    Delta dl[NCH]; memset(dl, 0, sizeof dl);
    for (int c = 0; c < NCH; c++) dl[c].mode = 2;

    for (int blk = 0; blk < 6; blk++) {
        bool split[5] = {}, dith[5] = {};
        for (int c = 0; c < nf; c++) split[c] = b.get(1) != 0;
        for (int c = 0; c < nf; c++) dith[c] = b.get(1) != 0;
        for (int i = 0; i < (acmod == 0 ? 2 : 1); i++)
            if (b.get(1)) {
                const int v = (int)b.get(8), x = (int8_t)v >> 5, y = 32 | (v & 31);
                gain[i] = (float)ldexp(y / 64.0, x + 1);
            }
        if (acmod != 0) gain[1] = gain[0];

        if (b.get(1)) {                                 /* cplstre */
            cplinu = b.get(1) != 0;
            for (int c = 0; c < 5; c++) chincpl[c] = false;
            if (cplinu) {
                for (int c = 0; c < nf; c++) chincpl[c] = b.get(1) != 0;
                phsflginu = acmod == 2 ? b.get(1) != 0 : false;
                cplbegf = (int)b.get(4); cplendf = (int)b.get(4);
                nsub = 3 + cplendf - cplbegf;
                if (nsub < 1) return 0;
                nbnd = 1; sub2bnd[0] = 0;
                for (int s = 1; s < nsub; s++) { if (!b.get(1)) nbnd++; sub2bnd[s] = nbnd - 1; }
            }
        } else if (blk == 0) return 0;

        if (cplinu) {
            bool any = false;
            for (int c = 0; c < nf; c++)
                if (chincpl[c] && b.get(1)) {
                    any = true;
                    const int master = 3 * (int)b.get(2);
                    for (int k = 0; k < nbnd; k++) {
                        const int e = (int)b.get(4), m = (int)b.get(4);
                        cplco[c][k] = (e == 15 ? m / 16.0f : (m + 16) / 32.0f) * t.pow2neg[e + master];
                    }
                }
            if (acmod == 2 && phsflginu && any)
                for (int k = 0; k < nbnd; k++) phsflg[k] = b.get(1) != 0;
        }
        if (acmod == 2 && b.get(1)) {                   /* rematstr */
            const int n = !cplinu || cplbegf > 2 ? 4 : cplbegf > 0 ? 3 : 2;
            for (int k = 0; k < n; k++) remat[k] = b.get(1) != 0;
        }

        /* exponents */
        int strat[NCH] = {};
        if (cplinu) strat[CPL] = (int)b.get(2);
        for (int c = 0; c < nf; c++) strat[c] = (int)b.get(2);
        if (lfeon) strat[LFE] = (int)b.get(1);
        for (int c = 0; c < nf; c++)
            if (strat[c] && !chincpl[c]) { bw[c] = (int)b.get(6); if (bw[c] > 60) return 0; }
        start[CPL] = 37 + 12 * cplbegf; end[CPL] = 37 + 12 * (cplendf + 3);
        for (int c = 0; c < nf; c++) end[c] = chincpl[c] ? start[CPL] : 37 + 3 * (bw[c] + 12);
        end[LFE] = 7;
        if (cplinu && strat[CPL]) {
            const int gs = 1 << (strat[CPL] - 1), a = (int)b.get(4) << 1;
            if (!read_exponents(b, a, (end[CPL] - start[CPL]) / (3 * gs), gs, &exp[CPL][start[CPL]], 256 - start[CPL])) return 0;
        }
        for (int c = 0; c < nf; c++)
            if (strat[c]) {
                const int gs = 1 << (strat[c] - 1), n = (end[c] - 1 + 3 * (gs - 1)) / (3 * gs);
                exp[c][0] = (uint8_t)b.get(4);
                if (!read_exponents(b, exp[c][0], n, gs, &exp[c][1], 255)) return 0;
                b.skip(2);                              /* gainrng */
            }
        if (lfeon && strat[LFE]) {
            exp[LFE][0] = (uint8_t)b.get(4);
            if (!read_exponents(b, exp[LFE][0], 2, 1, &exp[LFE][1], 6)) return 0;
        }

        /* bit allocation parameters */
        if (b.get(1)) {
            ap.sdecay = kSlowDec[b.get(2)]; ap.fdecay = kFastDec[b.get(2)];
            ap.sgain = kSlowGain[b.get(2)]; ap.dbknee = kDbPerBit[b.get(2)];
            ap.floor = kFloor[b.get(3)];
        }
        if (b.get(1)) {
            csnr = (int)b.get(6);
            if (cplinu) { fsnr[CPL] = (int)b.get(4); fg[CPL] = ((int)b.get(3) + 1) * 128; }
            for (int c = 0; c < nf; c++) { fsnr[c] = (int)b.get(4); fg[c] = ((int)b.get(3) + 1) * 128; }
            if (lfeon) { fsnr[LFE] = (int)b.get(4); fg[LFE] = ((int)b.get(3) + 1) * 128; }
        }
        if (cplinu && b.get(1)) { cplfleak = (int)b.get(3); cplsleak = (int)b.get(3); }
        if (b.get(1)) {                                 /* deltbaie */
            int mode[NCH] = {};
            if (cplinu) mode[CPL] = (int)b.get(2);
            for (int c = 0; c < nf; c++) mode[c] = (int)b.get(2);
            for (int i = cplinu ? -1 : 0; i < nf; i++) {
                const int c = i < 0 ? (int)CPL : i;
                if (mode[c] == 3) return 0;
                if (mode[c] == 0) continue;             /* keep the previous one */
                dl[c].mode = mode[c];
                if (mode[c] != 1) continue;
                dl[c].nseg = (int)b.get(3) + 1;
                for (int s = 0; s < dl[c].nseg; s++) {
                    dl[c].off[s] = (int)b.get(5); dl[c].len[s] = (int)b.get(4); dl[c].ba[s] = (int)b.get(3);
                }
            }
        }
        if (b.get(1)) { const int n = (int)b.get(9); b.skip(n * 8); }
        if (b.over) return 0;

        bool silent = csnr == 0;
        for (int c = 0; c < nf; c++) if (fsnr[c]) silent = false;
        if ((cplinu && fsnr[CPL]) || (lfeon && fsnr[LFE])) silent = false;
        if (silent) memset(bap, 0, sizeof bap);
        else for (int c = 0; c < NCH; c++) {
            if ((c == CPL && !cplinu) || (c == LFE && !lfeon) || (c < CPL && c >= nf)) continue;
            bit_alloc(ap, exp[c], start[c], end[c], fscod, fg[c], (((csnr - 15) << 4) + fsnr[c]) * 4,
                      (cplfleak << 8) + 768, (cplsleak << 8) + 768, c == LFE ? nullptr : &dl[c], bap[c]);
        }

        /* mantissas */
        float coef[NCH][256];
        memset(coef, 0, sizeof coef);
        Mantissas m(b);
        auto noise = [&]() {                            /* uniform, +-0.707 */
            D->rng = D->rng * 1664525u + 1013904223u;
            return (float)(int32_t)D->rng * (0.70710678f / 2147483648.0f);
        };
        bool got_cpl = false;
        for (int c = 0; c < nf; c++) {
            for (int i = 0; i < end[c]; i++) {
                const int q = bap[c][i];
                coef[c][i] = (q ? m.next(q) : dith[c] ? noise() : 0.0f) * t.pow2neg[exp[c][i]];
            }
            if (cplinu && chincpl[c] && !got_cpl) {
                got_cpl = true;
                for (int i = start[CPL]; i < end[CPL]; i++)
                    if (bap[CPL][i]) coef[CPL][i] = m.next(bap[CPL][i]) * t.pow2neg[exp[CPL][i]];
            }
        }
        if (lfeon) for (int i = 0; i < 7; i++)
            if (bap[LFE][i]) coef[LFE][i] = m.next(bap[LFE][i]) * t.pow2neg[exp[LFE][i]];
        if (b.over) return 0;

        /* coupling (6.4) */
        if (cplinu)
            for (int c = 0; c < nf; c++) {
                if (!chincpl[c]) continue;
                for (int s = 0; s < nsub; s++) {
                    float g = cplco[c][sub2bnd[s]] * 8.0f;
                    if (acmod == 2 && c == 1 && phsflginu && phsflg[sub2bnd[s]]) g = -g;
                    for (int i = start[CPL] + 12 * s, e = i + 12; i < e; i++)
                        coef[c][i] = g * (bap[CPL][i] ? coef[CPL][i]
                                          : dith[c] ? noise() * t.pow2neg[exp[CPL][i]] : 0.0f);
                }
            }
        /* rematrixing (6.5) */
        if (acmod == 2) {
            static const int lo[5] = { 13, 25, 37, 61, 253 };
            const int n = !cplinu || cplbegf > 2 ? 4 : cplbegf > 0 ? 3 : 2;
            const int stop = cplinu ? start[CPL] : imin(end[0], end[1]);
            for (int k = 0; k < n; k++)
                if (remat[k])
                    for (int i = lo[k]; i < imin(k == n - 1 ? 253 : lo[k + 1], stop); i++) {
                        const float l = coef[0][i], r = coef[1][i];
                        coef[0][i] = l + r; coef[1][i] = l - r;
                    }
        }

        for (int o = 0; o < channels; o++) {
            const int c = o < nf ? o : (int)LFE;
            const float g = gain[acmod == 0 && c == 1 ? 1 : 0];
            for (int i = 0; i < 256; i++) coef[c][i] *= g;
            float pcm[256];
            imdct(coef[c], c < 5 && split[c], D->delay[c < 5 ? c : 5], pcm);
            float* q = out + blk * 256 * channels + o;
            for (int i = 0; i < 256; i++) q[i * channels] = pcm[i];
        }
    }
    return channels;
}
