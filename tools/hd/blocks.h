/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The blocks of 4 x 4 texels a graphics card reads: DXT1, 3, 5 into pictures; pictures into BC7 (mode 6: seven bits and a shared one for each
 * end, sixteen steps between them, alpha along) and pairs of numbers into BC5. Layouts: the Khronos Data Format Specification. */
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <stdint.h>
#include <string.h>
#include <vector>

struct Image {                                  /* red, green, blue, alpha; rows one behind the other */
    int w = 0, h = 0; std::vector<uint8_t> px;
    Image() = default;
    Image(int W, int H) : w(W), h(H), px((size_t)W * H * 4) {}
    uint8_t* at(int x, int y) { return &px[((size_t)y * w + x) * 4]; }
    const uint8_t* at(int x, int y) const { return &px[((size_t)y * w + x) * 4]; }
};
inline uint8_t to_byte(float v) { return (uint8_t)(std::clamp(v, 0.f, 255.f) + .5f); }

/* ---- DXT -> picture; kind: the last digit of its name ---- */
inline Image from_dxt(std::span<const uint8_t> in, int kind, int w, int h)
{
    Image out(w, h); const int size = kind == 1 ? 8 : 16; const uint8_t* b = in.data();
    for (int by = 0; by < h; by += 4) for (int bx = 0; bx < w; bx += 4, b += size) {
        const uint8_t* c = b + size - 8; uint32_t pick; memcpy(&pick, c + 4, 4); uint64_t a_bits = 0; memcpy(&a_bits, b, 8);
        const int ends[2] = { c[0] | c[1] << 8, c[2] | c[3] << 8 }; const bool four = kind != 1 || ends[0] > ends[1]; int colour[4][4], alpha[8];
        for (int e = 0; e < 2; e++) { const int v = ends[e]; colour[e][0] = (v >> 11) * 255 / 31; colour[e][1] = (v >> 5 & 63) * 255 / 63; colour[e][2] = (v & 31) * 255 / 31; colour[e][3] = 255; }
        for (int i = 0; i < 4; i++) {
            const int p = colour[0][i], q = colour[1][i];
            colour[2][i] = four ? (2 * p + q) / 3 : (p + q) / 2; colour[3][i] = four ? (p + 2 * q) / 3 : 0;
        }
        if (kind == 5) {
            const int p = alpha[0] = b[0], q = alpha[1] = b[1], steps = p > q ? 7 : 5; alpha[6] = 0; alpha[7] = 255;
            for (int i = 1; i < steps; i++) alpha[1 + i] = ((steps - i) * p + i * q) / steps;
            a_bits >>= 16;
        }
        for (int i = 0; i < 16; i++) {
            const int x = bx + i % 4, y = by + i / 4; if (x >= w || y >= h) continue;
            uint8_t* o = out.at(x, y); const int* from = colour[pick >> 2 * i & 3]; for (int k = 0; k < 4; k++) o[k] = (uint8_t)from[k];
            if (kind == 3) o[3] = (uint8_t)((a_bits >> 4 * i & 15) * 17); else if (kind == 5) o[3] = (uint8_t)alpha[a_bits >> 3 * i & 7];
        }
    }
    return out;
}

/* ---- picture -> BC7 ---- */
class Bc7 {
public:
    static void block(const uint8_t (&px)[16][4], uint8_t* out)
    {
        Try best; float v[4][16], mid[4] = {};
        for (int c = 0; c < 4; c++) { for (int i = 0; i < 16; i++) mid[c] += v[c][i] = px[i][c]; mid[c] /= 16; }

        /* the line through the block along which it varies most */
        float spread[4][4] = {}, line[4];
        for (int a = 0; a < 4; a++) for (int b = a; b < 4; b++) { float s = 0; for (int i = 0; i < 16; i++) s += (v[a][i] - mid[a]) * (v[b][i] - mid[b]); spread[a][b] = spread[b][a] = s; }
        const int widest = (int)(std::max_element(&spread[0][0], &spread[0][0] + 16, [](float a, float b) { return a < b; }) - &spread[0][0]) / 4;
        for (int c = 0; c < 4; c++) line[c] = spread[widest][c];
        for (int turn = 0; turn < 6; turn++) {
            float n[4], most = 0; for (int a = 0; a < 4; a++) { n[a] = 0; for (int b = 0; b < 4; b++) n[a] += spread[a][b] * line[b]; most = std::max(most, std::abs(n[a])); }
            if (most < 1e-4f) break;
            for (int c = 0; c < 4; c++) line[c] = n[c] / most;
        }
        float length = 0; for (float l : line) length += l * l;
        float low = 0, high = 0;
        if (length > 1e-8f) for (int i = 0; i < 16; i++) { float t = 0; for (int c = 0; c < 4; c++) t += (v[c][i] - mid[c]) * line[c]; low = std::min(low, t / length); high = std::max(high, t / length); }
        float ends[2][4]; for (int c = 0; c < 4; c++) { ends[0][c] = mid[c] + low * line[c]; ends[1][c] = mid[c] + high * line[c]; }

        /* steps for these ends, then the best ends for those steps, as long as it gets better */
        for (int turn = 0; turn < 4; turn++) {
            if (!improve(v, ends, best) || best.error < 24) break;
            float aa = 0, ab = 0, bb = 0, a_[4] = {}, b_[4] = {};
            for (int i = 0; i < 16; i++) { const float b = step[best.pick[i]] / 64.f, a = 1 - b; aa += a * a; ab += a * b; bb += b * b; for (int c = 0; c < 4; c++) { a_[c] += a * v[c][i]; b_[c] += b * v[c][i]; } }
            const float det = aa * bb - ab * ab; if (det < 1e-3f) break;
            for (int c = 0; c < 4; c++) { ends[0][c] = (bb * a_[c] - ab * b_[c]) / det; ends[1][c] = (aa * b_[c] - ab * a_[c]) / det; }
        }

        /* the first texel's step is kept in three bits: it has to be in the lower half */
        const bool turned = best.pick[0] > 7; Writer w(out); w.put(64, 7);
        for (int c = 0; c < 4; c++) for (int e = 0; e < 2; e++) w.put(best.ends[e ^ (int)turned][c] >> 1, 7);
        for (int e = 0; e < 2; e++) w.put(best.ends[e ^ (int)turned][0] & 1, 1);
        for (int i = 0; i < 16; i++) w.put(turned ? 15 - best.pick[i] : best.pick[i], i ? 4 : 3);
        w.end();
    }
    static void read(const uint8_t* in, uint8_t (&px)[16][4])       /* mode 6 only: what the above writes */
    {
        uint64_t b[2]; memcpy(b, in, 16); int at = 7;
        const auto get = [&](int n) { uint64_t v = at < 64 ? b[0] >> at : b[1] >> (at - 64); if (at < 64 && at + n > 64) v |= b[1] << (64 - at); at += n; return (int)(v & ((1u << n) - 1)); };
        int e[2][4]; for (int c = 0; c < 4; c++) for (int k = 0; k < 2; k++) e[k][c] = get(7) << 1;
        for (int k = 0; k < 2; k++) { const int low = get(1); for (int& v : e[k]) v |= low; }
        for (int i = 0; i < 16; i++) { const int s = step[get(i ? 4 : 3)]; for (int c = 0; c < 4; c++) px[i][c] = (uint8_t)(((64 - s) * e[0][c] + s * e[1][c] + 32) >> 6); }
    }

private:
    static constexpr int step[16] = { 0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64 };
    struct Try { int ends[2][4] = {}; uint8_t pick[16] = {}; float error = 1e30f; };
    struct Writer {
        uint8_t* out; uint64_t b[2] = {}; int at = 0;
        explicit Writer(uint8_t* o) : out(o) {}
        void put(int v, int n) { const int k = at >> 6, s = at & 63; b[k] |= (uint64_t)v << s; if (s + n > 64) b[1] |= (uint64_t)v >> (64 - s); at += n; }
        void end() { memcpy(out, b, 16); }
    };
    /* The ends rounded to what can be written, with each of the four pairs of shared lowest bits; keeps the best in `best`. */
    static bool improve(const float (&v)[4][16], const float (&ends)[2][4], Try& best)
    {
        const float before = best.error;
        for (int low = 0; low < 4; low++) {
            Try t; float from[4], dir[4], length = 0;
            for (int e = 0; e < 2; e++) for (int c = 0; c < 4; c++) { const int bit = low >> e & 1; t.ends[e][c] = std::clamp((int)((ends[e][c] - bit) * .5f + .5f), 0, 127) << 1 | bit; }
            for (int c = 0; c < 4; c++) { from[c] = (float)t.ends[0][c]; dir[c] = (float)(t.ends[1][c] - t.ends[0][c]); length += dir[c] * dir[c]; }
            const float per = length > 0 ? 15 / length : 0; alignas(32) float along[16] = {}, error[16] = {}; alignas(32) int k[16];
            for (int c = 0; c < 4; c++) for (int i = 0; i < 16; i++) along[i] += (v[c][i] - from[c]) * dir[c];
            for (int i = 0; i < 16; i++) k[i] = (int)(std::min(15.f, std::max(0.f, along[i] * per)) + .5f);
            alignas(32) float s[16]; for (int i = 0; i < 16; i++) s[i] = step[k[i]] / 64.f;
            for (int c = 0; c < 4; c++) for (int i = 0; i < 16; i++) { const float d = std::floor(from[c] + s[i] * dir[c] + .5f) - v[c][i]; error[i] += d * d; }
            t.error = 0; for (float e : error) t.error += e;
            if (t.error < best.error) { for (int i = 0; i < 16; i++) t.pick[i] = (uint8_t)k[i]; best = t; }
        }
        return best.error < before;
    }
};

/* ---- sixteen numbers of 0..255 -> the 8 bytes of one BC5 channel, the way with eight steps ---- */
inline void bc5_channel(const float (&v)[16], uint8_t* out)
{
    float high = *std::max_element(v, v + 16), low = *std::min_element(v, v + 16); uint64_t best = 0; float least = 1e30f;
    for (int turn = 0; turn < 3; turn++) {
        const int a = std::clamp((int)std::lround(high), 0, 255), b = std::clamp((int)std::lround(low), 0, 255); if (a <= b) { if (!turn) { best = (uint64_t)a | (uint64_t)a << 8; } break; }
        uint64_t bits = (uint64_t)a | (uint64_t)b << 8; float error = 0, ss = 0, sr = 0, rr = 0, vs = 0, vr = 0;
        for (int i = 0; i < 16; i++) {
            const int k = std::clamp((int)std::lround((a - v[i]) * 7 / (a - b)), 0, 7); const float r = k / 7.f, s = 1 - r, d = s * a + r * b - v[i];
            error += d * d; ss += s * s; sr += s * r; rr += r * r; vs += v[i] * s; vr += v[i] * r;
            bits |= (uint64_t)(k == 0 ? 0 : k == 7 ? 1 : k + 1) << (16 + 3 * i);
        }
        if (error < least) { least = error; best = bits; }
        const float det = ss * rr - sr * sr; if (det < 1e-3f) break;
        high = (rr * vs - sr * vr) / det; low = (ss * vr - sr * vs) / det;
    }
    memcpy(out, &best, 8);
}

/* ---- the file: head of a .dds with a DX10 part, then the levels ---- */
enum class Kind : uint32_t { bc5 = 83, bc7 = 98 };
inline int levels_of(int w, int h) { int n = 1; while ((w | h) >> n) n++; return n; }
inline size_t blocks_of(int w, int h) { return (size_t)((w + 3) / 4) * ((h + 3) / 4); }
inline std::vector<uint8_t> dds_head(int w, int h, Kind kind)
{
    std::vector<uint8_t> b(148); const auto put = [&](size_t at, uint32_t v) { memcpy(&b[at], &v, 4); };
    memcpy(b.data(), "DDS ", 4); put(4, 124); put(8, 0xA1007 /* caps, height, width, format, levels, size */); put(12, (uint32_t)h); put(16, (uint32_t)w); put(20, (uint32_t)blocks_of(w, h) * 16); put(28, (uint32_t)levels_of(w, h));
    put(76, 32); put(80, 4); memcpy(&b[84], "DX10", 4); put(108, 0x401008 /* texture, levels */); put(128, (uint32_t)kind); put(132, 3 /* two dimensions */); put(140, 1);
    return b;
}
inline size_t dds_bytes(int w, int h) { size_t n = 148; for (int m = 0; m < levels_of(w, h); m++) n += blocks_of(std::max(1, w >> m), std::max(1, h >> m)) * 16; return n; }
inline void add_level(std::vector<uint8_t>& file, const Image& im)
{
    size_t at = file.size(); file.resize(at + blocks_of(im.w, im.h) * 16); uint8_t px[16][4];
    for (int y = 0; y < im.h; y += 4) for (int x = 0; x < im.w; x += 4, at += 16) {
        for (int i = 0; i < 16; i++) memcpy(px[i], im.at(std::min(x + i % 4, im.w - 1), std::min(y + i / 4, im.h - 1)), 4);
        Bc7::block(px, &file[at]);
    }
}
/* The level of a BC7 file whose width is `w`, or its largest when that is smaller; an empty picture: it is something else. */
inline Image level_of(std::span<const uint8_t> file, int want)
{
    uint32_t head[5], kind; if (file.size() < 148) return {};
    memcpy(head, file.data(), 20); memcpy(&kind, &file[128], 4); int w = (int)head[4], h = (int)head[3]; if (kind != (uint32_t)Kind::bc7 || w < 1 || h < 1 || w > 16384 || h > 16384 || file.size() < dds_bytes(w, h)) return {};
    size_t at = 148; while (w > want && w > 1) { at += blocks_of(w, h) * 16; w = std::max(1, w / 2); h = std::max(1, h / 2); }
    Image out(w, h); uint8_t px[16][4];
    for (int y = 0; y < h; y += 4) for (int x = 0; x < w; x += 4, at += 16) {
        if ((file[at] & 127) != 64) return {};
        Bc7::read(&file[at], px); for (int i = 0; i < 16; i++) if (x + i % 4 < w && y + i / 4 < h) memcpy(out.at(x + i % 4, y + i / 4), px[i], 4);
    }
    return out;
}
