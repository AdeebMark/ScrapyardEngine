/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* A map drawn without the game: its scene tree (.ngp), the shapes in it, their pictures (.vram). All numbers in the files are big-endian; an offset counts from its own address.
 *
 * .ngp   +14 the list (type 9) of the scenes; the first is the map. Node types: top of tools/arena_map.py, and
 *        04 a scene: +0C the node;  0D one of several states: +10 whole, then smashed;  02 a place without turning: +08 where, +18 the node;  11 a size: +08 three factors, +18 where, +28 the node
 *        06 a shape: +08 its record;  08, 12, 19 effects and lamps
 * record +00 where the whole numbers of its points count from, +0C their step, +14 the material, then one of two kinds:
 *        read as it lies: +20 indices, +24 points, +2C place of the indices, +30 streams of 12 bytes { u16 what, u16 type, u8 step, 3 bytes, u32 place }:
 *             the last byte but one before the place says where: 1 in the .ngp, 0 in the .vram; the indices lie where the points do
 *        in a block of its own: +1C place in the .pgm of a block { indices, points, .., indices' offset from here, streams with offsets from here }
 * what: 0 the point, 8 the first place on the picture; type: 2 float, 3 half, 5 whole number.
 * material and pass: tools/hd/hd_from_files.py; pass 1 of leaves and wires has a picture of the holes. A material without a coloured picture is only there for shadows and hiding. */
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "map_plan.h"
#include "../src/arena_map.h"
#include <windows.h>
#include <wincodec.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
namespace fs = std::filesystem;
namespace {
using Bytes = std::vector<uint8_t>;
constexpr int VERSION = 5, GROUND = 3600, BIGGEST = 224, LOOK = 208, ATLAS = 4096;
struct Turn { double r[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 }, p[3] = {}; };      /* rows, as in the files: point * r + p */
Turn under(const Turn& over, const double r[9], const double p[3])
{
    Turn o; for (int i = 0; i < 3; i++) for (int c = 0; c < 3; c++) { o.r[3 * i + c] = 0; for (int k = 0; k < 3; k++) o.r[3 * i + c] += r[3 * i + k] * over.r[3 * k + c]; }
    for (int c = 0; c < 3; c++) o.p[c] = p[0] * over.r[c] + p[1] * over.r[3 + c] + p[2] * over.r[6 + c] + over.p[c]; return o;
}
struct Pixel { float c[4]; };
struct Level { int w, h; std::vector<Pixel> px; };
struct Texture { std::vector<Level> levels; Pixel mean{}; bool cut = false; };
struct Material { const Texture* a = nullptr; const Texture* b = nullptr; const Texture* mask = nullptr; const Texture* holes = nullptr; Pixel layer[4]{}; };      /* b: a second layer, half and half; mask: how much of four layers; holes: where leaves and wires are */
struct Shape { std::vector<uint32_t> index; std::vector<float> at, uv; const Material* m = nullptr; float low[3], high[3]; };

struct Reader {
    bool whole = false;      /* a picture in its full size, not a small one of it */
    Bytes g, pgm, vram; std::unordered_map<uint32_t, std::unique_ptr<Texture>> textures; std::unordered_map<uint32_t, std::unique_ptr<Material>> materials; std::unordered_map<uint32_t, std::unique_ptr<Shape>> shapes;
    static uint32_t be(const Bytes& b, uint64_t o) { return o + 4 <= b.size() ? (uint32_t)b[o] << 24 | b[o + 1] << 16 | b[o + 2] << 8 | b[o + 3] : 0; }
    static uint32_t be16(const Bytes& b, uint64_t o) { return o + 2 <= b.size() ? b[o] << 8 | b[o + 1] : 0; }
    static float real(const Bytes& b, uint64_t o) { const uint32_t v = be(b, o); float f; memcpy(&f, &v, 4); return std::isfinite(f) ? f : 0; }
    static float half(uint32_t v) { const int e = v >> 10 & 31; const float m = (float)(v & 1023); const float f = e == 31 ? 0 : e ? ldexpf(m + 1024, e - 25) : ldexpf(m, -24); return v & 0x8000 ? -f : f; }
    uint32_t to(uint32_t at) const { const int32_t v = (int32_t)be(g, at); const int64_t k = (int64_t)at + v; return v && k > 0 && k + 64 < (int64_t)g.size() ? (uint32_t)k : 0; }
    bool node(uint32_t o) const { return o && !(o & 3) && g[o] && g[o] < 0x1C && !g[o + 3] && (g[o] == 4 || !(be(g, o + 4) & ((g[o] == 0x0D || g[o] == 0x0B) ? 0xFFFF : 0xFFFFFFFF))); }

    static void shrink(Texture& t)      /* every smaller size */
    {
        while (t.levels.back().w > 1 || t.levels.back().h > 1) { const Level& o = t.levels.back(); Level s{ std::max(1, o.w / 2), std::max(1, o.h / 2), {} }; s.px.resize((size_t)s.w * s.h);
            for (int y = 0; y < s.h; y++) for (int x = 0; x < s.w; x++) for (int i = 0; i < 4; i++) { float v = 0; for (int k = 0; k < 4; k++) v += o.px[(size_t)std::min(o.h - 1, 2 * y + k / 2) * o.w + std::min(o.w - 1, 2 * x + k % 2)].c[i]; s.px[(size_t)y * s.w + x].c[i] = v / 4; } t.levels.push_back(std::move(s)); }
    }
    const Texture* texture(uint32_t rec)
    {
        auto& t = textures[rec]; if (t) return t->levels.empty() ? nullptr : t.get(); t = std::make_unique<Texture>();
        if (g[rec] == 0x81) {      /* one byte a point, in the order of a Z curve */
            const int w = be16(g, rec + 8), h = be16(g, rec + 10); const uint64_t at = be(g, rec + 20); const Bytes& src = g[rec + 14] ? g : vram; if (!w || !h || w > 2048 || h > 2048 || (w & (w - 1)) || (h & (h - 1)) || at + (uint64_t)w * h > src.size()) return nullptr;
            Level l{ w, h, std::vector<Pixel>((size_t)w * h) };
            for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { uint32_t q = 0; int to = 0; for (int b = 0; 1 << b < std::max(w, h); b++) { if (1 << b < w) q |= (x >> b & 1) << to++; if (1 << b < h) q |= (y >> b & 1) << to++; } const float v = src[at + q] / 255.f; l.px[(size_t)y * w + x] = { v, v, v, v }; }
            t->levels.push_back(std::move(l)); shrink(*t); return t.get(); }
        const int f = g[rec] & 0x9F; int w = be16(g, rec + 8), h = be16(g, rec + 10), n = whole || g[rec] & 0x20 ? 1 : std::max<int>(1, g[rec + 1]); uint64_t at = be(g, rec + 20); const Bytes& src = g[rec + 14] ? g : vram; const int bs = f == 0x86 ? 8 : 16;
        if (f < 0x86 || f > 0x88 || !w || !h || w > 4096 || h > 4096) return nullptr;
        const auto size = [&] { return (uint64_t)((w + 3) / 4) * ((h + 3) / 4) * bs; }; while (n > 1 && std::max(w, h) > 128) { at += size(); w = std::max(1, w / 2); h = std::max(1, h / 2); n--; }
        if (at + size() > src.size()) return nullptr;
        Level l{ w, h, std::vector<Pixel>((size_t)w * h) }; const uint8_t* b = &src[at]; int clear = 0, solid = 0;
        for (int y = 0; y < h; y += 4) for (int x = 0; x < w; x += 4, b += bs) {
            const uint8_t* c = b + bs - 8; const int v[2] = { c[0] | c[1] << 8, c[2] | c[3] << 8 }; float p[4][3]; for (int i = 0; i < 2; i++) { p[i][0] = (v[i] >> 11) / 31.f; p[i][1] = (v[i] >> 5 & 63) / 63.f; p[i][2] = (v[i] & 31) / 31.f; }
            const bool four = bs == 16 || v[0] > v[1]; for (int i = 0; i < 3; i++) { p[2][i] = four ? (2 * p[0][i] + p[1][i]) / 3 : (p[0][i] + p[1][i]) / 2; p[3][i] = four ? (p[0][i] + 2 * p[1][i]) / 3 : 0; }
            uint64_t bits = 0; for (int i = 0; i < 6; i++) bits |= (uint64_t)b[2 + i] << 8 * i;
            for (int i = 0; i < 16; i++) { const int k = c[4 + i / 4] >> i % 4 * 2 & 3; float a = four || k < 3 ? 1.f : 0.f;
                if (f == 0x87) a = (b[i / 2] >> i % 2 * 4 & 15) / 15.f; else if (f == 0x88) { const int q = (int)(bits >> 3 * i & 7), a0 = b[0], a1 = b[1]; a = (q == 0 ? a0 : q == 1 ? a1 : a0 > a1 ? ((8 - q) * a0 + (q - 1) * a1) / 7 : q < 6 ? ((6 - q) * a0 + (q - 1) * a1) / 5 : q == 6 ? 0 : 255) / 255.f; }
                if (x + i % 4 < w && y + i / 4 < h) { l.px[(size_t)(y + i / 4) * w + x + i % 4] = { p[k][0], p[k][1], p[k][2], a }; clear += a < .1f; solid += a > .85f; } } }
        const int all = w * h; t->cut = clear > all / 50 && solid > all / 50 && clear + solid > all * 6 / 10;      /* holes, not a layer of shine */
        for (auto& p : l.px) for (int i = 0; i < 4; i++) t->mean.c[i] += p.c[i] / all;
        t->levels.push_back(std::move(l));
        shrink(*t);
        return t.get();
    }
    const Material* material(uint32_t m)
    {
        auto& r = materials[m]; if (r) return r->a || r->mask ? r.get() : nullptr; r = std::make_unique<Material>(); const uint32_t has = be16(g, m); if (!has || has > 127 || be16(g, m + 2) || has == 0x31) return nullptr;      /* 31: beams of light and flames */
        uint32_t pass = 0; for (int k : { 3, 0, 4 }) if (!pass && has >> k & 1) pass = to(m + 4 + 4 * k); if (!pass) return nullptr;
        const uint32_t data = pass + be16(g, pass + 14); std::vector<std::pair<int, uint32_t>> colours; if (data > pass + 1024) return nullptr;
        for (uint32_t q = pass + 16; q + 8 <= data; q += 8) if (!be16(g, q + 2)) { const uint32_t at = data + be16(g, q + 6), t = to(at); if (t && be(g, at + 8) & 0x00F00000) colours.push_back({ (int)be16(g, q), t }); }
        const auto last = std::find_if(colours.begin(), colours.end(), [](auto& c) { return c.first == 3; });
        if (colours.size() == 5 && last != colours.end()) { r->mask = texture(last->second); colours.erase(last); for (int i = 0; i < 4; i++) if (const Texture* t = texture(colours[i].second)) r->layer[i] = t->mean; }
        if (const uint32_t p = has & 2 ? to(m + 8) : 0) { const uint32_t d = p + be16(g, p + 14); for (uint32_t q = p + 16; q + 8 <= d && d < p + 1024; q += 8) if (!be16(g, q + 2)) if (const uint32_t t = to(d + be16(g, q + 6)); t && g[t] == 0x81) r->holes = texture(t); }
        for (auto& c : colours) if (const Texture* t = texture(c.second)) { if (!r->a) r->a = t; else if (!r->b) r->b = t; }
        return r->a || r->mask ? r.get() : nullptr;
    }
    const Shape* shape(uint32_t leaf)
    {
        auto& s = shapes[leaf]; if (s) return s->index.empty() ? nullptr : s.get(); s = std::make_unique<Shape>(); const uint32_t p = to(leaf + 8), m = p ? to(p + 0x14) : 0; if (!m) return nullptr;
        if (!(s->m = material(m))) return nullptr;
        struct Stream { uint32_t what, type, step; uint64_t at; bool scene; }; std::vector<Stream> st; uint32_t ni, nv; uint64_t ia; const bool own = be(g, p + 0x34) != 0; const Bytes& f = own ? g : pgm; const uint64_t o = own ? 0 : be(g, p + 0x1C);
        if (own) { ni = be(g, p + 0x20); nv = be(g, p + 0x24); ia = be(g, p + 0x2C); } else { ni = be(pgm, o); nv = be(pgm, o + 4); ia = o + 0xC + be(pgm, o + 0xC); }
        for (int i = 0; i < 12; i++) { const uint64_t q = (own ? p + 0x30 : o + 0x10) + 12 * i; const uint32_t a = be(f, q), b = be(f, q + 4); if (!b || (a & 0xFFFF) > 9) break; st.push_back({ a >> 16, a & 0xFFFF, b >> 24, own ? (uint64_t)be(f, q + 8) : q + 8 + be(f, q + 8), (b >> 8 & 0xFF) == 1 }); }
        const Bytes& fi = own && (st.empty() || !st[0].scene) ? vram : f;
        if (ni < 3 || !nv || nv > 65535 || ni > 1u << 20 || ia + 2ull * ni > fi.size()) return nullptr;
        const auto read = [&](uint32_t what, int n, std::vector<float>& to) {
            for (auto& x : st) if (x.what == what) { const int w = x.type == 2 ? 4 : x.type == 3 || x.type == 5 ? 2 : 0; const Bytes& b = own && !x.scene ? vram : f; if (!w || x.step < (uint32_t)(n * w) || x.at + (uint64_t)x.step * (nv - 1) + n * w > b.size()) return false;
                to.resize((size_t)nv * n); for (uint32_t i = 0; i < nv; i++) for (int k = 0; k < n; k++) { const uint64_t q = x.at + (uint64_t)x.step * i + k * w; to[(size_t)i * n + k] = w == 4 ? real(b, q) : x.type == 3 ? half(be16(b, q)) : (float)(int16_t)be16(b, q) * real(g, p + 0xC) + real(g, p + 4 * k); } return true; }
            return false; };
        std::vector<uint32_t> index(ni / 3 * 3); for (size_t i = 0; i < index.size(); i++) if ((index[i] = be16(fi, ia + 2 * i)) >= nv) return nullptr;
        if (!read(0, 3, s->at)) return nullptr; if (!read(8, 2, s->uv)) s->uv.assign((size_t)nv * 2, 0.f);
        for (int k = 0; k < 3; k++) { s->low[k] = 1e9f; s->high[k] = -1e9f; for (uint32_t i = 0; i < nv; i++) { s->low[k] = std::min(s->low[k], s->at[3 * i + k]); s->high[k] = std::max(s->high[k], s->at[3 * i + k]); } }
        s->index = std::move(index); return s.get();
    }
    /* Every shape under a node, with its place in the map. leave: nodes that are not gone into. */
    template <class F> void walk(uint32_t o, const Turn& t, const std::unordered_set<uint32_t>& leave, F&& found, int deep = 0) const
    {
        if (deep > 60 || !node(o) || leave.count(o)) return; const int k = g[o], n = g[o + 1]; const auto go = [&](uint32_t at, const Turn& u) { if (const uint32_t c = to(at)) walk(c, u, leave, found, deep + 1); };
        static const double ONE[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 }; double r[9], p[3]; const auto three = [&](uint32_t at, double* v, int c) { for (int i = 0; i < c; i++) v[i] = real(g, at + 4 * i); };
        switch (k) {
        case 6: found(o, t); return;
        case 0x0E: three(o + 8, r, 9); three(o + 0x2C, p, 3); return go(o + 0x38, under(t, r, p));
        case 2: three(o + 8, p, 3); return go(o + 0x18, under(t, ONE, p));
        case 0x11: { double f[3]; three(o + 8, f, 3); three(o + 0x18, p, 3); for (int i = 0; i < 9; i++) r[i] = i % 4 ? 0 : f[i / 4]; return go(o + 0x28, under(t, r, p)); }
        case 0x0C: if (n & 0x80) return; [[fallthrough]];      /* only in other kinds of matches */
        case 0x10: case 0x0F: case 4: return go(o + 0xC, t);
        case 5: case 7: return go(o + 8, t);
        case 3: return go(o + 0x10, t);
        case 9: case 0x0A: for (int i = 0; i < n + (k == 0x0A && !g[o + 2]); i++) go(o + 8 + 4 * i, t); return;
        case 0x0B: case 0x1A: for (int i = 0; i <= n; i++) go(o + 8 + 4 * i, t); return;
        case 0x0D: return go(o + 0x10, t);      /* whole; the others are what is left when it is smashed */
        case 1: { const uint32_t a = o + 0x18 + be(g, o + 0x18); return go(a + 12, t); }      /* the nearest version */
        } }
};

/* A drawing without perspective. right, down: what one step in the map is on the picture; near: grows towards the eye. */
struct Canvas {
    int w, h; std::vector<float> deep, px; double right[3], down[3], nearer[3], x0 = 0, y0 = 0; std::vector<float> limit; int cell = 1, across = 0;      /* limit: per cell, nothing nearer than this is drawn */
    Canvas(int w, int h) : w(w), h(h), deep((size_t)w * h, -1e30f), px((size_t)w * h * 3) {}
    void draw(const Shape& s, const Turn& t)
    {
        const size_t n = s.at.size() / 3; static thread_local std::vector<float> v; v.resize(n * 6);
        for (size_t i = 0; i < n; i++) { double q[3]; for (int c = 0; c < 3; c++) q[c] = s.at[3 * i] * t.r[c] + s.at[3 * i + 1] * t.r[3 + c] + s.at[3 * i + 2] * t.r[6 + c] + t.p[c];
            const auto by = [&](const double* a) { return a[0] * q[0] + a[1] * q[1] + a[2] * q[2]; }; v[6 * i] = (float)(by(right) - x0); v[6 * i + 1] = (float)(by(down) - y0); v[6 * i + 2] = (float)by(nearer); for (int c = 0; c < 3; c++) v[6 * i + 3 + c] = (float)q[c]; }
        const Material& m = *s.m; const Texture* first = m.mask ? m.mask : m.a;
        for (size_t f = 0; f < s.index.size(); f += 3) {
            const float *a = &v[6 * s.index[f]], *b = &v[6 * s.index[f + 1]], *c = &v[6 * s.index[f + 2]]; const float lx = std::min({ a[0], b[0], c[0] }), hx = std::max({ a[0], b[0], c[0] }), ly = std::min({ a[1], b[1], c[1] }), hy = std::max({ a[1], b[1], c[1] });
            if (!(hx >= 0 && hy >= 0 && lx < w && ly < h)) continue; const int ax = std::max(0, (int)ceilf(lx - .5f)), bx = std::min(w - 1, (int)floorf(hx - .5f)), ay = std::max(0, (int)ceilf(ly - .5f)), by = std::min(h - 1, (int)floorf(hy - .5f)); if (ax > bx || ay > by) continue;
            const float area = (b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1]); if (fabsf(area) < 1e-6f) continue; const float *ua = &s.uv[2 * s.index[f]], *ub = &s.uv[2 * s.index[f + 1]], *uc = &s.uv[2 * s.index[f + 2]];
            double e[3], k[3], up[3]; for (int i = 0; i < 3; i++) { e[i] = b[3 + i] - a[3 + i]; k[i] = c[3 + i] - a[3 + i]; } up[0] = e[1] * k[2] - e[2] * k[1]; up[1] = e[2] * k[0] - e[0] * k[2]; up[2] = e[0] * k[1] - e[1] * k[0];
            const double len = sqrt(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]) + 1e-12, side = up[0] * nearer[0] + up[1] * nearer[1] + up[2] * nearer[2] < 0 ? -1 : 1; const float light = (float)(.52 + .62 * std::max(0., side * (up[0] * -.42 + up[1] * .36 + up[2] * .83) / len));
            const float spread = fabsf((ub[0] - ua[0]) * (uc[1] - ua[1]) - (uc[0] - ua[0]) * (ub[1] - ua[1])) * first->levels[0].w * first->levels[0].h / fabsf(area); const int lv = std::clamp((int)lroundf(.5f * log2f(std::max(spread, 1e-6f))), 0, (int)first->levels.size() - 1);
            const auto look = [&](const Texture& x, float tu, float tv) -> const Pixel& { const Level& l = x.levels[std::min<size_t>(lv, x.levels.size() - 1)]; const int i = (int)((tu - floorf(tu)) * l.w) % l.w, j = (int)((tv - floorf(tv)) * l.h) % l.h; return l.px[(size_t)j * l.w + i]; };
            for (int y = ay; y <= by; y++) for (int x = ax; x <= bx; x++) {
                const float X = x + .5f, Y = y + .5f, q = ((b[0] - X) * (c[1] - Y) - (c[0] - X) * (b[1] - Y)) / area, r = ((c[0] - X) * (a[1] - Y) - (a[0] - X) * (c[1] - Y)) / area, z = 1 - q - r; if (q < 0 || r < 0 || z < 0) continue;
                const float d = q * a[2] + r * b[2] + z * c[2]; const size_t at = (size_t)y * w + x; if (d <= deep[at] || (across && d > limit[(size_t)(y / cell) * across + x / cell])) continue; const float tu = q * ua[0] + r * ub[0] + z * uc[0], tv = q * ua[1] + r * ub[1] + z * uc[1]; float o[3];
                const Pixel& p = look(*first, tu, tv);
                if (m.mask) { const float all = p.c[0] + p.c[1] + p.c[2] + p.c[3] + 1e-3f; for (int i = 0; i < 3; i++) { o[i] = 0; for (int j = 0; j < 4; j++) o[i] += p.c[j] / all * m.layer[j].c[i]; } }
                else { if (m.holes ? look(*m.holes, tu, tv).c[0] < .4f : first->cut && p.c[3] < .4f) continue; for (int i = 0; i < 3; i++) o[i] = m.b ? (p.c[i] + m.b->mean.c[i]) / 2 : p.c[i]; }
                deep[at] = d; for (int i = 0; i < 3; i++) px[3 * at + i] = o[i] * light * (m.holes ? 2.f : 1.f);      /* leaves let light through in the game */ } }
    }
    /* Half the size: r, g, b, a of 8 bits; behind: for a picture without holes. */
    Bytes halved(int& ow, int& oh, const float* behind) const
    {
        ow = w / 2; oh = h / 2; Bytes o((size_t)ow * oh * 4);
        for (int y = 0; y < oh; y++) for (int x = 0; x < ow; x++) { float c[3] = {}; int n = 0; for (int k = 0; k < 4; k++) { const size_t at = (size_t)(2 * y + k / 2) * w + 2 * x + k % 2; if (deep[at] > -1e29f) { n++; for (int i = 0; i < 3; i++) c[i] += px[3 * at + i]; } else if (behind) for (int i = 0; i < 3; i++) c[i] += behind[i]; }
            uint8_t* q = &o[((size_t)y * ow + x) * 4]; const int by = behind ? 4 : n; for (int i = 0; i < 3; i++) q[i] = by ? (uint8_t)std::clamp(c[i] / by * 255 * 1.12f, 0.f, 255.f) : 0; q[3] = behind ? 255 : (uint8_t)(n * 255 / 4); }
        return o;
    }
};
void save(const fs::path& to, const Bytes& rgba, int w, int h, bool jpeg)
{
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED); bool ok = false; const fs::path part = to.wstring() + L".part"; { IWICImagingFactory* f = nullptr; IWICStream* s = nullptr; IWICBitmapEncoder* e = nullptr; IWICBitmapFrameEncode* p = nullptr; IPropertyBag2* bag = nullptr;
        const int n = jpeg ? 3 : 4; Bytes row((size_t)w * h * n); for (size_t i = 0; i < (size_t)w * h; i++) { row[i * n] = rgba[i * 4 + 2]; row[i * n + 1] = rgba[i * 4 + 1]; row[i * n + 2] = rgba[i * 4]; if (n == 4) row[i * n + 3] = rgba[i * 4 + 3]; }
        GUID kind = jpeg ? GUID_WICPixelFormat24bppBGR : GUID_WICPixelFormat32bppBGRA; const GUID want = kind;
        ok = SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) && SUCCEEDED(f->CreateStream(&s)) && SUCCEEDED(s->InitializeFromFilename(part.c_str(), GENERIC_WRITE)) && SUCCEEDED(f->CreateEncoder(jpeg ? GUID_ContainerFormatJpeg : GUID_ContainerFormatPng, nullptr, &e))
            && SUCCEEDED(e->Initialize(s, WICBitmapEncoderNoCache)) && SUCCEEDED(e->CreateNewFrame(&p, &bag)) && SUCCEEDED(p->Initialize(bag)) && SUCCEEDED(p->SetSize(w, h)) && SUCCEEDED(p->SetPixelFormat(&kind)) && kind == want && SUCCEEDED(p->WritePixels(h, w * n, (UINT)row.size(), row.data())) && SUCCEEDED(p->Commit()) && SUCCEEDED(e->Commit());
        for (IUnknown* u : { (IUnknown*)bag, (IUnknown*)p, (IUnknown*)e, (IUnknown*)s, (IUnknown*)f }) if (u) u->Release(); }
    if (SUCCEEDED(co)) CoUninitialize(); std::error_code ec; if (ok) fs::rename(part, to, ec); if (!ok || ec) { fs::remove(part, ec); throw std::runtime_error("the pictures of the map could not be written"); }
}
/* Many small pictures in one, in rows. */
struct Sheet {
    int x = 0, y = 0, high = 0; Bytes px = Bytes((size_t)ATLAS * 256 * 4);
    std::pair<int, int> add(const Bytes& p, int w, int h)
    {
        if (x + w + 1 > ATLAS) { x = 0; y += high + 1; high = 0; } high = std::max(high, h); while (px.size() < (size_t)ATLAS * (y + high) * 4) px.resize(px.size() * 2);
        for (int r = 0; r < h; r++) memcpy(&px[((size_t)(y + r) * ATLAS + x) * 4], &p[(size_t)r * w * 4], (size_t)w * 4); const std::pair<int, int> at{ x, y }; x += w + 1; return at;
    }
    int height() const { return std::max(1, y + high); }
};
struct Part { const Shape* s; Turn t; };
/* some files have points that no surface uses, far away */
void corners(const Part& p, const double* a, double& lo, double& hi) { for (uint32_t q : p.s->index) { const size_t i = 3 * (size_t)q; double v = 0; for (int c = 0; c < 3; c++) v += a[c] * (p.s->at[i] * p.t.r[c] + p.s->at[i + 1] * p.t.r[3 + c] + p.s->at[i + 2] * p.t.r[6 + c] + p.t.p[c]); lo = std::min(lo, v); hi = std::max(hi, v); } }
}

/* levels/<map>.rtt: a head of 128 bytes (+04 the format, +08 the size), then the picture, upside down; <map>nam.rtt: the map's name, for the red stripe. */
bool map_plan::photo(const std::string& usrdir, const std::string& map, const std::string& dir)
{
    const fs::path to = fs::path(dir) / (map + "-photo.jpg"); std::error_code ec; if (fs::exists(to, ec)) return true; const Texture* t[2] = {}; Reader r[2];
    for (int i = 0; i < 2; i++) {
        FILE* f = _wfopen((fs::path(usrdir) / "levels" / (map + (i ? "nam.rtt" : ".rtt"))).c_str(), L"rb"); if (!f) return false; Bytes b(1 << 20); b.resize(fread(b.data(), 1, b.size(), f)); fclose(f); if (b.size() < 256) return false;
        /* the same as a record of a texture in a map: format, sizes, one level, where it lies */
        r[i].whole = true; r[i].g.assign(64, 0); r[i].g[0] = 0x80 | b[4]; r[i].g[1] = 1; memcpy(&r[i].g[8], &b[8], 4); r[i].g[23] = 128; r[i].vram = std::move(b); if (!(t[i] = r[i].texture(0))) return false; }
    const Level &a = t[0]->levels[0], &n = t[1]->levels[0]; Bytes o((size_t)a.w * a.h * 4, 255); const float shrunk = .66f, left = a.w * (1 - shrunk) / 2, big = shrunk * a.h / n.h;
    int top = n.h, end = 0; for (int y = 0; y < n.h; y++) for (int x = 0; x < n.w; x++) if (n.px[(size_t)(n.h - 1 - y) * n.w + x].c[3] > .3f) { top = std::min(top, y); end = y + 1; }
    const float up = std::max(12.f, a.h * .28f - (end - top) * big / 2) - top * big;      /* the letters round the stripe, never over the edge */
    for (int y = 0; y < a.h; y++) for (int x = 0; x < a.w; x++) {
        const Pixel& p = a.px[(size_t)(a.h - 1 - y) * a.w + x]; float c[4] = {}; const float u = (x - left) / shrunk * n.w / a.w, v = (y - up) / shrunk * n.h / a.h;
        for (int k = 0; k < 4; k++) { const int i = (int)(u + (k & 1) * .7f), j = (int)(v + (k >> 1) * .7f); if (u >= 0 && v >= 0 && i < n.w && j < n.h) { const Pixel& q = n.px[(size_t)(n.h - 1 - j) * n.w + i]; for (int e = 0; e < 3; e++) c[e] += q.c[e] * q.c[3] / 4; c[3] += q.c[3] / 4; } }
        for (int e = 0; e < 3; e++) o[((size_t)y * a.w + x) * 4 + e] = (uint8_t)std::clamp((p.c[e] * (1 - c[3]) + c[e]) * 255, 0.f, 255.f); }
    fs::create_directories(dir, ec); save(to, o, a.w, a.h, true); return true;
}

std::string map_plan::make(const std::string& usrdir, const std::string& map, const std::string& dir)
{
    const fs::path to(dir), from = fs::path(usrdir) / "levels" / (map + ".psarc"); std::error_code ec; fs::create_directories(to, ec); char stamp[96]; snprintf(stamp, sizeof stamp, "%d %llu %lld\n", VERSION, (unsigned long long)fs::file_size(from), (long long)fs::last_write_time(from).time_since_epoch().count());
    const fs::path told = to / (map + ".json"), ground = to / (map + "-ground.jpg"), things = to / (map + "-things.png"), looks = to / (map + "-looks.png");
    if (FILE* f = _wfopen(told.c_str(), L"rb")) { std::string s; char b[4096]; for (size_t n; (n = fread(b, 1, sizeof b, f));) s.append(b, n); fclose(f); if (!s.compare(0, strlen(stamp), stamp) && s.back() == '}' && fs::exists(ground) && fs::exists(things) && fs::exists(looks)) return s.substr(strlen(stamp)); }
    const arena_map::Info info = arena_map::info(usrdir, map); Reader r; r.g = arena_map::member(usrdir, map, ".ngp"); r.pgm = arena_map::member(usrdir, map, ".pgm"); r.vram = arena_map::member(usrdir, map, ".vram");
    const uint32_t list = r.to(0x14), root = list ? r.to(list + 8) : 0; if (!root || info.ways.empty()) throw std::runtime_error("the scene of the map is of another kind");
    std::unordered_set<uint32_t> own; for (auto& x : info.objects) own.insert(x.nodes.begin(), x.nodes.end());

    /* the ground: everything that cannot be moved, except what hangs over the streets */
    double lo[2] = { 1e9, 1e9 }, hi[2] = { -1e9, -1e9 }; for (auto& w : info.ways) for (int i = 0; i < 2; i++) { lo[i] = std::min<double>(lo[i], w.at[i]); hi[i] = std::max<double>(hi[i], w.at[i]); }
    const double edge = .06 * std::max(hi[0] - lo[0], hi[1] - lo[1]) + 60; for (int i = 0; i < 2; i++) { lo[i] -= edge; hi[i] += edge; } const double scale = GROUND / std::max(hi[0] - lo[0], hi[1] - lo[1]);
    std::string out; char b[200];
    { Canvas c((int)((hi[0] - lo[0]) * scale) * 2, (int)((hi[1] - lo[1]) * scale) * 2); const double k = scale * 2; const double R[3] = { k, 0, 0 }, D[3] = { 0, -k, 0 }, N[3] = { 0, 0, 1 }; memcpy(c.right, R, sizeof R); memcpy(c.down, D, sizeof D); memcpy(c.nearer, N, sizeof N); c.x0 = lo[0] * k; c.y0 = -hi[1] * k;
      /* over a street everything higher than a vehicle needs is left out: the streets are what the player wants to see */
      c.cell = 8; c.across = c.w / c.cell + 1; const int cells = c.h / c.cell + 1; std::vector<float> top((size_t)c.across * cells, -1e30f);
      for (auto& w : info.ways) for (uint32_t n : w.next) if (n < info.ways.size()) { const auto& e = info.ways[n]; const double len = hypot(e.at[0] - w.at[0], e.at[1] - w.at[1]); if (len > 1500) continue;
          for (double f = 0; f <= 1; f += 12 / std::max(len, 12.)) { const double x = (w.at[0] + (e.at[0] - w.at[0]) * f) * k - c.x0, y = -(w.at[1] + (e.at[1] - w.at[1]) * f) * k - c.y0, z = w.at[2] + (e.at[2] - w.at[2]) * f, wide = 40 * k;
              for (int j = std::max(0, (int)((y - wide) / c.cell)); j <= std::min(cells - 1, (int)((y + wide) / c.cell)); j++) for (int i = std::max(0, (int)((x - wide) / c.cell)); i <= std::min(c.across - 1, (int)((x + wide) / c.cell)); i++)
                  if (hypot((i + .5) * c.cell - x, (j + .5) * c.cell - y) < wide + c.cell) { float& v = top[(size_t)j * c.across + i]; v = std::max(v, (float)z + 45); } } }
      for (float& v : top) if (v < -1e29f) v = 1e30f; c.limit = std::move(top);
      r.walk(root, {}, own, [&](uint32_t leaf, const Turn& t) {
          if (const Shape* s = r.shape(leaf)) c.draw(*s, t); });
      int w, h; const float behind[3] = { .05f, .06f, .07f }; const Bytes px = c.halved(w, h, behind); save(ground, px, w, h, true); snprintf(b, sizeof b, "{\"ground\":[%.2f,%.2f,%.6f,%d,%d],\"things\":[", lo[0], hi[1], scale, w, h); out = b; }

    /* the things: each one from above as it lies in the map, and from the side */
    Sheet above, side; const double s2 = sqrt(.5), tilt = .5, flat = sqrt(1 - tilt * tilt);
    const double top[3][3] = { { 1, 0, 0 }, { 0, -1, 0 }, { 0, 0, 1 } }, slant[3][3] = { { s2, s2, 0 }, { s2 * tilt, -s2 * tilt, -flat }, { s2 * flat, -s2 * flat, tilt } };
    for (size_t i = 0; i < info.objects.size(); i++) {
        const auto& x = info.objects[i]; std::vector<Part> parts; for (uint32_t o : x.nodes) r.walk(o, {}, {}, [&](uint32_t leaf, const Turn& t) { if (const Shape* s = r.shape(leaf)) parts.push_back({ s, t }); });
        out += i ? ",[" : "["; if (parts.empty()) { out += "]"; continue; }
        for (int view = 0; view < 2; view++) {
            const auto& a = view ? slant : top; double l[2] = { 1e9, 1e9 }, h[2] = { -1e9, -1e9 }; for (auto& p : parts) for (int c = 0; c < 2; c++) corners(p, a[c], l[c], h[c]); const double big = std::max({ h[0] - l[0], h[1] - l[1], .5 }); if (big > 6000) break;
            const double k = view ? LOOK / big : std::min(BIGGEST * std::max(1., big / 400) / big, 6.); Canvas c(std::max(2, (int)ceil((h[0] - l[0]) * k) * 2 + 2), std::max(2, (int)ceil((h[1] - l[1]) * k) * 2 + 2)); for (int q = 0; q < 3; q++) { c.right[q] = a[0][q] * k * 2; c.down[q] = a[1][q] * k * 2; c.nearer[q] = a[2][q]; } c.x0 = l[0] * k * 2 - 1; c.y0 = l[1] * k * 2 - 1;
            for (auto& p : parts) c.draw(*p.s, p.t); int w, hh; const Bytes px = c.halved(w, hh, nullptr); const auto at = (view ? side : above).add(px, w, hh);
            if (view) snprintf(b, sizeof b, ",%d,%d,%d,%d", at.first, at.second, w, hh); else snprintf(b, sizeof b, "%d,%d,%d,%d,%.2f,%.2f,%.4f", at.first, at.second, w, hh, l[0] - x.place[9], -l[1] - x.place[10], k); out += b; }      /* its left upper corner from the thing's place, points a unit */
        out += "]"; }
    save(things, above.px, ATLAS, above.height(), false); save(looks, side.px, ATLAS, side.height(), false); out += "]}";
    const fs::path part = told.wstring() + L".part"; FILE* f = _wfopen(part.c_str(), L"wb"); bool ok = f && fputs(stamp, f) >= 0 && fputs(out.c_str(), f) >= 0; if (f) ok &= !fclose(f); if (ok) fs::rename(part, told, ec); return out;
}
