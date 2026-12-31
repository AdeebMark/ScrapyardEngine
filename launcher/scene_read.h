/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* A scene of the title read from its files, for the pictures the launcher draws on the player's PC: maps (map_plan.cpp) and vehicles (car_picture.cpp). All numbers in the files are big-endian; an offset counts from its own address.
 * .ngp   +14 the list (type 9) of the scenes; the first is the map. Node types: top of tools/arena_map.py, and
 *        04 a scene: +0C the node;  0D one of several states: +10 whole, then smashed;  02 a place without turning: +08 where, +18 the node;  11 a size: +08 three factors, +18 where, +28 the node
 *        06 a shape: +08 its record;  08, 12, 19 effects and lamps
 * record +00 where the whole numbers of its points count from, +0C their step, +14 the material, then one of two kinds:
 *        read as it lies: +20 indices, +24 points, +2C place of the indices, +30 streams of 12 bytes { u16 what, u16 type, u8 step, 3 bytes, u32 place }:
 *             the last byte but one before the place says where: 1 in the .ngp, 0 in the .vram; the indices lie where the points do
 *        in a block of its own: +1C place in the .pgm of a block { indices, points, .., indices' offset from here, streams with offsets from here }
 * what: 0 the point, 8 the first place on the picture; type: 2 float, 3 half, 5 whole number.
 * material and pass: tools/hd/game_pictures.h; pass 1 of leaves and wires has a picture of the holes. A material without a coloured picture is only there for shadows and hiding. */
#pragma once
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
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
struct Turn { double r[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 }, p[3] = {}; };      /* rows, as in the files: point * r + p */
Turn under(const Turn& over, const double r[9], const double p[3])
{
    Turn o; for (int i = 0; i < 3; i++) for (int c = 0; c < 3; c++) { o.r[3 * i + c] = 0; for (int k = 0; k < 3; k++) o.r[3 * i + c] += r[3 * i + k] * over.r[3 * k + c]; }
    for (int c = 0; c < 3; c++) o.p[c] = p[0] * over.r[c] + p[1] * over.r[3 + c] + p[2] * over.r[6 + c] + over.p[c]; return o;
}
struct Pixel { float c[4]; };
struct Level { int w, h; std::vector<Pixel> px; };
struct Texture { std::vector<Level> levels; Pixel mean{}; bool cut = false; };
struct Material { const Texture* a = nullptr; const Texture* b = nullptr; const Texture* mask = nullptr; const Texture* holes = nullptr; Pixel layer[4]{}; bool pierced = false; };      /* b: a second layer, half and half; mask: how much of four layers; holes: where leaves and wires are */
struct Shape { std::vector<uint32_t> index; std::vector<float> at, uv; const Material* m = nullptr; float low[3], high[3]; };

struct Reader {
    bool whole = false;      /* a picture in its full size, not a small one of it */
    bool car = false;      /* a vehicle's file: the place of a value stands two bytes earlier, and of several coloured pictures the largest is the paint */
    Bytes common; std::unordered_set<uint32_t> in_common; const Texture* tread = nullptr;      /* pictures all vehicles share (globals/texshare.stt), and the records of those that lie there */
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
            const int w = be16(g, rec + 8), h = be16(g, rec + 10); const uint64_t at = be(g, rec + 20); const Bytes& src = in_common.count(rec) ? common : g[rec + 14] ? g : vram; if (!w || !h || w > 2048 || h > 2048 || (w & (w - 1)) || (h & (h - 1)) || at + (uint64_t)w * h > src.size()) return nullptr;
            Level l{ w, h, std::vector<Pixel>((size_t)w * h) };
            for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { uint32_t q = 0; int to = 0; for (int b = 0; 1 << b < std::max(w, h); b++) { if (1 << b < w) q |= (x >> b & 1) << to++; if (1 << b < h) q |= (y >> b & 1) << to++; } const float v = src[at + q] / 255.f; l.px[(size_t)y * w + x] = { v, v, v, v }; }
            t->levels.push_back(std::move(l)); shrink(*t); return t.get(); }
        const int f = g[rec] & 0x9F; int w = be16(g, rec + 8), h = be16(g, rec + 10), n = whole || g[rec] & 0x20 ? 1 : std::max<int>(1, g[rec + 1]); uint64_t at = be(g, rec + 20); const Bytes& src = in_common.count(rec) ? common : g[rec + 14] ? g : vram; const int bs = f == 0x86 ? 8 : 16;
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
        auto& r = materials[m]; if (r) return r->a || r->mask ? r.get() : nullptr; r = std::make_unique<Material>(); const uint32_t has = be16(g, m);
        if (car && has == 1 && tread) { r->a = tread; return r.get(); }
        if (!has || has > 127 || be16(g, m + 2) || has == 0x31 || (car && (has == 1 || has == 3))) return nullptr;      /* 31: beams of light and flames; a vehicle's 01 and 03: seen through, and what blurs a wheel */
        uint32_t pass = 0; for (int k : { 3, 0, 4 }) if (!pass && has >> k & 1) pass = to(m + 4 + 4 * k); if (!pass) return nullptr;
        const uint32_t data = pass + be16(g, pass + 14); std::vector<std::pair<int, uint32_t>> colours; if (data > pass + 1024) return nullptr;
        for (uint32_t q = pass + 16; q + 8 <= data; q += 8) if (!be16(g, q + 2)) { const uint32_t at = data + be16(g, q + (car ? 4 : 6)), t = to(at); if (t && be(g, at + 8) & 0x00F00000 && !(car && g[t + 3])) colours.push_back({ (int)be16(g, q), t }); }
        if (car) { std::stable_sort(colours.begin(), colours.end(), [&](auto& a, auto& b) { return be16(g, a.second + 8) * be16(g, a.second + 10) > be16(g, b.second + 8) * be16(g, b.second + 10); }); if (colours.size() > 1) colours.resize(1); }
        const auto last = std::find_if(colours.begin(), colours.end(), [](auto& c) { return c.first == 3; });
        if (colours.size() == 5 && last != colours.end()) { r->mask = texture(last->second); colours.erase(last); for (int i = 0; i < 4; i++) if (const Texture* t = texture(colours[i].second)) r->layer[i] = t->mean; }
        if (const uint32_t p = has & 2 ? to(m + 8) : 0) { const uint32_t d = p + be16(g, p + 14); for (uint32_t q = p + 16; q + 8 <= d && d < p + 1024; q += 8) if (!be16(g, q + 2)) if (const uint32_t t = to(d + be16(g, q + (car ? 4 : 6))); t) { if (car) r->pierced = true; else if (g[t] == 0x81) r->holes = texture(t); } }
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

void save(const fs::path& to, const Bytes& rgba, int w, int h, bool jpeg)
{
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED); bool ok = false; const fs::path part = to.wstring() + L".part"; { IWICImagingFactory* f = nullptr; IWICStream* s = nullptr; IWICBitmapEncoder* e = nullptr; IWICBitmapFrameEncode* p = nullptr; IPropertyBag2* bag = nullptr;
        const int n = jpeg ? 3 : 4; Bytes row((size_t)w * h * n); for (size_t i = 0; i < (size_t)w * h; i++) { row[i * n] = rgba[i * 4 + 2]; row[i * n + 1] = rgba[i * 4 + 1]; row[i * n + 2] = rgba[i * 4]; if (n == 4) row[i * n + 3] = rgba[i * 4 + 3]; }
        GUID kind = jpeg ? GUID_WICPixelFormat24bppBGR : GUID_WICPixelFormat32bppBGRA; const GUID want = kind;
        ok = SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) && SUCCEEDED(f->CreateStream(&s)) && SUCCEEDED(s->InitializeFromFilename(part.c_str(), GENERIC_WRITE)) && SUCCEEDED(f->CreateEncoder(jpeg ? GUID_ContainerFormatJpeg : GUID_ContainerFormatPng, nullptr, &e))
            && SUCCEEDED(e->Initialize(s, WICBitmapEncoderNoCache)) && SUCCEEDED(e->CreateNewFrame(&p, &bag)) && SUCCEEDED(p->Initialize(bag)) && SUCCEEDED(p->SetSize(w, h)) && SUCCEEDED(p->SetPixelFormat(&kind)) && kind == want && SUCCEEDED(p->WritePixels(h, w * n, (UINT)row.size(), row.data())) && SUCCEEDED(p->Commit()) && SUCCEEDED(e->Commit());
        for (IUnknown* u : { (IUnknown*)bag, (IUnknown*)p, (IUnknown*)e, (IUnknown*)s, (IUnknown*)f }) if (u) u->Release(); }
    if (SUCCEEDED(co)) CoUninitialize(); std::error_code ec; if (ok) fs::rename(part, to, ec); if (!ok || ec) { fs::remove(part, ec); throw std::runtime_error("a picture could not be written"); }
}
}
