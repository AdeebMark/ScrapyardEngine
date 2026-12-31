/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* How a texture is drawn anew, 2 or 4 times as wide. The upscaler's picture (Real-ESRGAN, 4 times) knows edges, but it shifts colours, paints fine
 * structure over and makes patterns out of the traces of compression. So nothing is taken from it as it is:
 *
 *   - Averaged back to its old size, the new picture is the old one (put_back). What the old one says stays; new is only what lies between its texels.
 *   - What is new there is held to what the finest waves of the old one show around that place (fence): much at an edge, little on an even wall.
 *   - Where the upscaler leaves a rough surface smooth, grain fills up what is missing (fill_up).
 *   - Hollows are darker and tops lighter by the normal map that goes best with the picture, never more than the picture's own contrast allows.
 *   - A normal map is two slopes, not colours. Both go to the upscaler in one picture; further relief comes out of the colour picture it is drawn with,
 *     as far as the makers' own relief follows that picture (relief_of).
 */
#pragma once
#include "blocks.h"
#include <map>
#include <string>

/* What can be set, for trials: hd_make ... --taste sharp=.5,grain=0 */
struct Taste {
    float sharp = .35f;         /* how much finer the edges are drawn than the upscaler does */
    float edge = 1.8f;          /* the fence for colours, in shares of the finest waves the old picture has there */
    float still = 1.2f;         /* and this many steps of 255 anywhere */
    float grain = .9f;          /* share of the missing roughness that is filled up */
    float finer = .8f;          /* a surface's waves of half the length are about this strong */
    float weave = .2f;          /* on a rough surface without edges the upscaler sees slanted threads: this share of what it draws there makes room for grain */
    float depth = .2f;          /* hollows darker, tops lighter, by the normal map */
    float wide = 1.5f;             /* how much of the hollows some six texels wide goes into that */
    float held = .8f;           /* and never more than this share of the contrast the picture has around there */
    float level = 12;            /* places larger than about this many texels stay as bright as they were */
    float loose = 1;          /* share of that where the picture knows nothing of the relief (many roads) */
    float relief = 2.f;          /* the fence for slopes */
    float drawn = 1.f;          /* relief out of the colour picture */
    float bare = .05f;          /* slope given to a rough surface whose normal map is even there */
    float far_ = .35f;          /* how much of the relief that averaging takes away the smaller levels keep */
    bool set(const std::string& list)
    {
        const std::map<std::string, float*> all = { { "sharp", &sharp }, { "edge", &edge }, { "still", &still }, { "grain", &grain }, { "finer", &finer }, { "weave", &weave }, { "depth", &depth }, { "loose", &loose }, { "wide", &wide }, { "level", &level }, { "held", &held }, { "relief", &relief }, { "drawn", &drawn }, { "bare", &bare }, { "far", &far_ } };
        for (size_t at = 0; at < list.size();) {
            const size_t is = list.find('=', at), end = std::min(list.size(), list.find(',', at)); const auto one = all.find(list.substr(at, is - at));
            if (is == list.npos || one == all.end()) return false;
            *one->second = (float)atof(&list[is + 1]); at = end + 1;
        }
        return true;
    }
};
inline Taste taste;

/* ---- one channel of a picture as numbers ---- */
struct Ends { bool x = true, y = true; };             /* does the picture go on at its other side (ground, walls) or end there (signs, parts of a car) */
struct Field {
    int w = 0, h = 0; std::vector<float> v;
    Field() = default;
    Field(int W, int H, float all = 0) : w(W), h(H), v((size_t)W * H, all) {}
    float* row(int y) { return &v[(size_t)y * w]; }
    const float* row(int y) const { return &v[(size_t)y * w]; }
    size_t size() const { return v.size(); }
    template <class F> Field& each(F f) { for (size_t i = 0; i < v.size(); i++) v[i] = f(i); return *this; }
};
inline int beyond(int i, int n, bool goes_on)         /* the texel that stands for one outside: from the other side, or mirrored */
{
    if (n == 1) return 0;
    if (goes_on) { i %= n; return i < 0 ? i + n : i; }
    const int turn = 2 * n - 1; i %= turn + 1; if (i < 0) i += turn + 1; return i < n ? i : turn - i;
}
inline Field channel(const Image& im, int c) { Field f(im.w, im.h); return f.each([&](size_t i) { return (float)im.px[i * 4 + c]; }); }
inline Field light(const Field* c) { Field f(c->w, c->h); return f.each([&](size_t i) { return .3f * c[0].v[i] + .59f * c[1].v[i] + .11f * c[2].v[i]; }); }

/* Blurred along x and y. A short bell curve as it is; a long one as three runs of a sliding mean, which cost the same at any length. */
inline Field blur(const Field& in, float sigma, Ends ends)
{
    Field out(in.w, in.h), mid(in.w, in.h); const bool sliding = sigma >= 2.5f;
    const int reach = sliding ? std::max(1, (int)std::lround((std::sqrt(4 * sigma * sigma + 1) - 1) / 2)) : (int)std::ceil(2.5f * sigma), pad = sliding ? 3 * reach : reach;
    std::vector<float> bell((size_t)2 * reach + 1); float sum = 0;
    if (!sliding) { for (int i = -reach; i <= reach; i++) sum += bell[i + reach] = std::exp(-.5f * i * i / (sigma * sigma)); for (float& b : bell) b /= sum; }

    {   /* along the rows */
        std::vector<float> a((size_t)in.w + 2 * pad), b(a.size()); std::vector<int> from(a.size()); for (int i = 0; i < (int)a.size(); i++) from[i] = beyond(i - pad, in.w, ends.x);
        for (int y = 0; y < in.h; y++) {
            const float* r = in.row(y); float* o = mid.row(y); for (size_t i = 0; i < a.size(); i++) a[i] = r[from[i]];
            if (!sliding) { memset(o, 0, in.w * sizeof *o); for (int k = 0; k <= 2 * reach; k++) { const float s = bell[k]; const float* q = &a[k]; for (int x = 0; x < in.w; x++) o[x] += s * q[x]; } continue; }
            size_t n = a.size(); const float per = 1.f / (2 * reach + 1);
            for (int run = 0; run < 3; run++, n -= 2 * reach, a.swap(b)) { double s = 0; for (int i = 0; i < 2 * reach; i++) s += a[i]; for (size_t i = 0; i + 2 * reach < n; i++) { s += a[i + 2 * reach]; b[i] = (float)s * per; s -= a[i]; } }
            memcpy(o, a.data(), in.w * sizeof *o); a.resize((size_t)in.w + 2 * pad); b.resize(a.size());
        }
    }
    /* along the columns, whole rows at a time */
    const auto at = [&](const Field& f, int y) { return f.row(beyond(y, in.h, ends.y)); };
    if (!sliding) { for (int y = 0; y < in.h; y++) { float* o = out.row(y); for (int k = -reach; k <= reach; k++) { const float s = bell[k + reach]; const float* q = at(mid, y + k); for (int x = 0; x < in.w; x++) o[x] += s * q[x]; } } return out; }
    const float per = 1.f / (2 * reach + 1); std::vector<float> s(in.w);
    for (int run = 0; run < 3; run++) {
        std::fill(s.begin(), s.end(), 0.f); for (int k = -reach; k <= reach; k++) { const float* q = at(mid, k); for (int x = 0; x < in.w; x++) s[x] += q[x]; }
        for (int y = 0; y < in.h; y++) { float* o = out.row(y); const float *in_ = at(mid, y + reach + 1), *gone = at(mid, y - reach); for (int x = 0; x < in.w; x++) { o[x] = s[x] * per; s[x] += in_[x] - gone[x]; } }
        if (run < 2) std::swap(mid, out);
    }
    return out;
}
inline Field shrink(const Field& in, int k)           /* means of k x k */
{
    if (k == 1) return in;
    Field out(in.w / k, in.h / k); const float per = 1.f / (k * k);
    for (int y = 0; y < out.h * k; y++) { const float* r = in.row(y); float* o = out.row(y / k); for (int x = 0; x < out.w; x++) { float s = 0; for (int i = 0; i < k; i++) s += r[x * k + i]; o[x] += s * per; } }
    return out;
}
/* k times as wide, along a smooth curve through the four nearest (Catmull and Rom's). */
inline Field grow(const Field& in, int k, Ends ends)
{
    if (k == 1) return in;
    struct Spot { int from; float s[4]; }; std::vector<Spot> spots(k);
    for (int i = 0; i < k; i++) {
        const float p = (i + .5f) / k - .5f, whole = std::floor(p), t = p - whole, t2 = t * t, t3 = t2 * t;
        spots[i] = { (int)whole - 1, { (-t3 + 2 * t2 - t) / 2, (3 * t3 - 5 * t2 + 2) / 2, (-3 * t3 + 4 * t2 + t) / 2, (t3 - t2) / 2 } };
    }
    Field wide(in.w * k, in.h), out(in.w * k, in.h * k); std::vector<float> line((size_t)in.w + 6);
    for (int y = 0; y < in.h; y++) {
        const float* r = in.row(y); float* o = wide.row(y); for (int x = -3; x < in.w + 3; x++) line[x + 3] = r[beyond(x, in.w, ends.x)];
        for (int i = 0; i < k; i++) { const Spot& s = spots[i]; const float* q = &line[3 + s.from]; for (int x = 0; x < in.w; x++) o[x * k + i] = q[x] * s.s[0] + q[x + 1] * s.s[1] + q[x + 2] * s.s[2] + q[x + 3] * s.s[3]; }
    }
    for (int y = 0; y < out.h; y++) {
        const Spot& s = spots[y % k]; const float* r[4]; for (int j = 0; j < 4; j++) r[j] = wide.row(beyond(y / k + s.from + j, in.h, ends.y));
        float* o = out.row(y); for (int x = 0; x < out.w; x++) o[x] = r[0][x] * s.s[0] + r[1][x] * s.s[1] + r[2][x] * s.s[2] + r[3][x] * s.s[3];
    }
    return out;
}
inline void put_back(Field& fine, const Field& old, int k, Ends ends, int times)      /* brought back to its old size it is the old one again */
{
    for (; times; times--) { Field off = shrink(fine, k); off.each([&](size_t i) { return old.v[i] - off.v[i]; }); const Field more = grow(off, k, ends); for (size_t i = 0; i < fine.size(); i++) fine.v[i] += more.v[i]; }
}
inline Field without(const Field& a, const Field& b) { Field f(a.w, a.h); return f.each([&](size_t i) { return a.v[i] - b.v[i]; }); }
inline Field waves(const Field& a, float shorter_than, Ends ends) { return without(a, blur(a, shorter_than, ends)); }
inline Field squares(const Field& a, const Field* b = nullptr) { Field f(a.w, a.h); return f.each([&](size_t i) { return a.v[i] * a.v[i] + (b ? b->v[i] * b->v[i] : 0.f); }); }
inline void root(Field& f) { for (float& v : f.v) v = std::sqrt(std::max(0.f, v)); }

/* ---- the two rules for what is new ---- */
/* The strength allowed for `more` (channels of one picture, k times as fine as `allowed`): soft, a little over the fence is not cut hard. */
inline void fence(std::span<Field> more, const Field& allowed, int k, Ends ends)
{
    Field have(more[0].w, more[0].h); for (const Field& m : more) for (size_t i = 0; i < have.size(); i++) have.v[i] += m.v[i] * m.v[i];
    Field share = blur(shrink(have, k), 1.6f, ends); share.each([&](size_t i) { const float a = allowed.v[i] * allowed.v[i]; return std::sqrt(a / (a + std::max(0.f, share.v[i]) + 1e-12f)); });
    share = grow(share, k, ends); for (Field& m : more) for (size_t i = 0; i < m.size(); i++) m.v[i] *= std::clamp(share.v[i], 0.f, 1.f);
}
/* How rough a surface is around each texel, its edges left out: of four squares beside each other the calmest. */
inline Field roughness(const Field& fine_waves, float around, Ends ends)
{
    const Field all = blur(squares(fine_waves), around, ends); Field calm(all.w, all.h); const int off = std::max(1, (int)std::lround(around * 1.4f));
    for (int y = 0; y < all.h; y++) {
        const float *up = all.row(beyond(y - off, all.h, ends.y)), *down = all.row(beyond(y + off, all.h, ends.y)); float* o = calm.row(y);
        for (int x = 0; x < all.w; x++) { const int l = beyond(x - off, all.w, ends.x), r = beyond(x + off, all.w, ends.x); o[x] = std::sqrt(std::max(0.f, std::min(std::min(up[l], up[r]), std::min(down[l], down[r])))); }
    }
    return blur(calm, around * .7f, ends);
}
inline Field grain(int w, int h, int k, uint32_t seed, Ends ends)      /* even noise of about 1, no waves longer than two texels of the old size; w x h: the new size */
{
    Field all(w, h); float part = 1, sum = 0;
    for (int size = k / 2; size >= 1; size /= 2, part *= .8f) {        /* the longer waves first */
        Field n(w / size, h / size); uint64_t s = seed * 0x9E3779B97F4A7C15ull + size + 1;
        for (float& v : n.v) { float t = 0; for (int i = 0; i < 3; i++) { s ^= s << 13; s ^= s >> 7; s ^= s << 17; t += (float)(s >> 40) * (1.f / (1 << 23)) - 1; } v = t; }
        n = grow(waves(n, .8f, ends), size, ends); double q = 0; for (float v : n.v) q += v * v; const float per = part / (float)std::sqrt(q / n.size() + 1e-9);
        for (size_t i = 0; i < all.size(); i++) all.v[i] += per * n.v[i];
        sum += part * part;
    }
    for (float& v : all.v) v /= std::sqrt(sum); return all;
}

/* ---- looking at a picture ---- */
inline Ends ends_of(const Image& im)                  /* it goes on where the step over its edge is like the steps inside */
{
    const Field c[3] = { channel(im, 0), channel(im, 1), channel(im, 2) }, l = light(c); double over[2] = {}, inside[2] = {};
    for (int y = 0; y < l.h; y++) { const float* r = l.row(y); const int n = l.w; over[0] += std::abs(r[0] - r[n - 1]); inside[0] += (std::abs(r[1] - r[0]) + std::abs(r[2] - r[1]) + std::abs(r[n - 1] - r[n - 2]) + std::abs(r[n - 2] - r[n - 3])) / 4; }
    const int n = l.h; const float *r[6] = { l.row(0), l.row(1), l.row(2), l.row(n - 1), l.row(n - 2), l.row(n - 3) };
    for (int x = 0; x < l.w; x++) { over[1] += std::abs(r[0][x] - r[3][x]); inside[1] += (std::abs(r[1][x] - r[0][x]) + std::abs(r[2][x] - r[1][x]) + std::abs(r[3][x] - r[4][x]) + std::abs(r[4][x] - r[5][x])) / 4; }
    return { over[0] < 2 * inside[0] + 2.5 * l.h, over[1] < 2 * inside[1] + 2.5 * l.w };
}
enum class Alpha { none, holes, numbers };            /* solid; a cut-out (leaves, fences); gloss and the like */
inline Alpha alpha_of(const Image& im)
{
    size_t low = 0, high = 0, solid = 0; const size_t n = im.px.size() / 4; for (size_t i = 3; i < im.px.size(); i += 4) { low += im.px[i] < 24; high += im.px[i] > 231; solid += im.px[i] > 252; }
    return solid == n ? Alpha::none : low * 50 > n && high * 12 > n && (low + high) * 5 > n * 4 ? Alpha::holes : Alpha::numbers;
}
/* A surface that is rough all over alike, without lines: stone, earth, rust. In waves that are spread evenly the fourth power is about three times the square of the second. */
inline bool natural(const Field& l, Ends ends)
{
    if (!ends.x || !ends.y) return false;
    const Field b = waves(l, l.w > 600 ? 3.f : 1.5f, ends); double two = 0, four = 0, along = 0, down = 0;
    for (int y = 0; y < b.h; y++) { const float *r = b.row(y), *u = b.row(beyond(y + 1, b.h, true)); for (int x = 0; x < b.w; x++) { const double q = r[x] * r[x], dx = r[beyond(x + 1, b.w, true)] - r[x], dy = u[x] - r[x]; two += q; four += q * q; along += dx * dx; down += dy * dy; } }
    two /= b.size(); four /= b.size(); return two > .4 && four < 8 * two * two && along < 3 * down && down < 3 * along;
}

/* ---- normal maps ---- */
struct Slopes { Field x, y; int w() const { return x.w; } int h() const { return x.h; } };      /* how steep the surface is along x and y */
/* Where the title keeps x: in alpha (most; red is empty then), in red, or -1: this is no normal map. y is in green, z in blue. */
inline int x_of(const Image& im)
{
    double mean[4] = {}, varies[4] = {}, apart = 0; const double n = (double)im.w * im.h;
    for (size_t i = 0; i < im.px.size(); i += 4) { for (int c = 0; c < 4; c++) { const double v = im.px[i + c]; mean[c] += v; varies[c] += v * v; } apart += std::abs(im.px[i] - im.px[i + 3]); }
    for (int c = 0; c < 4; c++) { mean[c] /= n; varies[c] = std::sqrt(std::max(0., varies[c] / n - mean[c] * mean[c])); }
    const auto level = [&](int c, double off) { return std::abs(mean[c] - 127.5) < off; };
    if (mean[2] < 190 || !level(1, 37)) return -1;
    if (level(3, 37) && varies[0] < 4 && (mean[0] > 240 || mean[0] < 15)) return 3;
    return level(0, 15) && varies[0] < 80 && varies[1] < 80 && (mean[3] > 250 || apart / n < 6 || varies[3] > 3) ? 0 : -1;
}
inline Slopes slopes_of(const Image& im, int x_in)
{
    Slopes s{ Field(im.w, im.h), Field(im.w, im.h) };
    for (size_t i = 0; i < s.x.size(); i++) { const uint8_t* p = &im.px[i * 4]; const float z = std::max(.25f, p[2] / 127.5f - 1); s.x.v[i] = (p[x_in] / 127.5f - 1) / z; s.y.v[i] = (p[1] / 127.5f - 1) / z; }
    return s;
}
inline float reach_of(const Slopes& s)                /* 112 steps of a picture for its steepest places, a few in a thousand left out */
{
    std::vector<float> a; a.reserve(2 * s.x.size()); for (const Field* f : { &s.x, &s.y }) for (float v : f->v) a.push_back(std::abs(v));
    const auto at = a.begin() + (ptrdiff_t)(a.size() * .997); std::nth_element(a.begin(), at, a.end()); return 112 / std::max(.08f, *at);
}
inline bool even(const Slopes& s) { for (const Field* f : { &s.x, &s.y }) { const auto [a, b] = std::minmax_element(f->v.begin(), f->v.end()); if (*b - *a > .03f) return false; } return true; }
inline float too_steep(const Slopes& s) { size_t n = 0; for (size_t i = 0; i < s.x.size(); i++) n += std::max(std::abs(s.x.v[i]), std::abs(s.y.v[i])) > 1; return (float)n / s.x.size(); }
inline Slopes gradient(const Field& f, Ends ends)
{
    Slopes g{ Field(f.w, f.h), Field(f.w, f.h) };
    for (int y = 0; y < f.h; y++) {
        const float *r = f.row(y), *up = f.row(beyond(y - 1, f.h, ends.y)), *down = f.row(beyond(y + 1, f.h, ends.y)); float *gx = g.x.row(y), *gy = g.y.row(y);
        for (int x = 0; x < f.w; x++) { gx[x] = .5f * (r[beyond(x + 1, f.w, ends.x)] - r[beyond(x - 1, f.w, ends.x)]); gy[x] = .5f * (down[x] - up[x]); }
    }
    return g;
}
/* How the relief goes with a picture around each place: slope = by * gradient, and how sure that is (-1..1). whole: over all of it; bright = high gives less than 0. */
struct Together { Field by, sure; float whole = 0; };
inline Together together(const Slopes& s, const Field& picture, Ends ends)
{
    const Slopes g = gradient(picture, ends); const Field a[2] = { waves(s.x, 1.6f, ends), waves(s.y, 1.6f, ends) }, b[2] = { waves(g.x, 1.6f, ends), waves(g.y, 1.6f, ends) };
    Field ab(s.w(), s.h()), aa = squares(a[0], &a[1]), bb = squares(b[0], &b[1]); ab.each([&](size_t i) { return a[0].v[i] * b[0].v[i] + a[1].v[i] * b[1].v[i]; });
    double sums[3] = {}; for (size_t i = 0; i < ab.size(); i++) { sums[0] += ab.v[i]; sums[1] += aa.v[i]; sums[2] += bb.v[i]; }
    Together t; t.whole = (float)(sums[0] / std::sqrt(sums[1] * sums[2] + 1e-12)); ab = blur(ab, 7, ends); aa = blur(aa, 7, ends); bb = blur(bb, 7, ends); t.by = t.sure = Field(s.w(), s.h());
    t.by.each([&](size_t i) { return ab.v[i] / (bb.v[i] + 1e-6f); }); t.sure.each([&](size_t i) { return ab.v[i] / std::sqrt(std::max(0.f, aa.v[i] * bb.v[i]) + 1e-10f); }); return t;
}

/* ---- the pictures ---- */
/* old: the original; big: 4 times as wide from the upscaler, big_alpha: its alpha as a grey picture, or nothing; normals: the normal maps it is drawn with. */
inline Image redraw_colour(const Image& old, const Image& big, const Image* big_alpha, std::span<const Slopes> normals, int k, bool surface /* not the HUD */)
{
    const Ends ends = ends_of(old); Field was[3], now[3], more[3]; Image out(old.w * k, old.h * k);
    for (int c = 0; c < 3; c++) {
        was[c] = channel(old, c); Field drawn = shrink(channel(big, c), 4 / k); put_back(drawn, was[c], k, ends, 2);
        now[c] = grow(was[c], k, ends); put_back(now[c], was[c], k, ends, 1);
        const Field finest = waves(drawn, .35f * k, ends); more[c] = without(drawn, now[c]); for (size_t i = 0; i < finest.size(); i++) more[c].v[i] += taste.sharp * finest.v[i];
    }
    const Field l = light(was), own = waves(l, 1, ends), want = surface ? roughness(own, 3, ends) : Field();
    {
        Field allowed = blur(squares(own), 1.6f, ends); root(allowed);
        for (size_t i = 0; i < allowed.size(); i++) {
            float& a = allowed.v[i]; const float edge = surface ? std::clamp((a / (want.v[i] + 1) - 1.2f) / .8f, 0.f, 1.f) : 1;      /* 0: as rough as everything around it, 1: something of its own */
            a = 1.732f * (taste.still + taste.edge * a * (1 - taste.weave * (1 - edge)));
        }
        fence(more, allowed, k, ends);
    }
    for (int c = 0; c < 3; c++) for (size_t i = 0; i < now[c].size(); i++) now[c].v[i] += more[c].v[i];

    if (surface && taste.grain > 0) {
        const Field lit = light(more), has = blur(shrink(squares(lit), k), 3, ends); Field missing(old.w, old.h);
        const float share = k == 4 ? std::sqrt(1 + taste.finer * taste.finer) : 1; missing.each([&](size_t i) { const float w = share * taste.finer * std::min(want.v[i], 14.f); return taste.grain * std::sqrt(std::max(0.f, w * w - has.v[i])); });
        const Field strong = grow(missing, k, ends), g = grain(out.w, out.h, k, (uint32_t)(old.w * 31 + old.px[0] + old.px[old.px.size() / 2]), ends), at = light(now);
        for (size_t i = 0; i < g.size(); i++) { const float m = 1 + std::clamp(std::max(0.f, strong.v[i]) * g.v[i] / std::max(24.f, at.v[i]), -.3f, .3f); for (Field& f : now) f.v[i] *= m; }
    }
    /* What bends outwards catches more light than a hollow, in the shade too, where the game's lamps show no relief. Of several normal maps the one that goes best with the picture. */
    if (taste.depth > 0) {
        const Field shown = waves(l, 4, ends); double power = 1e-6; for (float v : shown.v) power += v * v;
        Field f; float fits = -.02f, depth = 0;      /* one that is dark where the picture is bright would take away what there is */
        for (const Slopes& s : normals) {
            const int nw = s.w(); if (nw * old.h != s.h() * old.w) continue;
            const Slopes a = gradient(s.x, ends), b = gradient(s.y, ends); Field bend(nw, s.h()); bend.each([&](size_t i) { return a.x.v[i] + b.y.v[i]; });
            const Field near_ = blur(bend, .8f, ends), around = blur(bend, 2.4f, ends), far_off = blur(bend, 6, ends); double q = 0, mean = 0;
            bend.each([&](size_t i) { const float v = near_.v[i] + 1.5f * around.v[i] + taste.wide * far_off.v[i]; q += v * v; return v; });
            const float per = 1 / std::max(.08f, 1.2f * (float)std::sqrt(q / bend.size()));
            for (float& v : bend.v) { v *= per; v /= std::sqrt(1 + v * v); mean += v; }
            mean /= bend.size(); for (float& v : bend.v) v -= (float)mean;
            const Field sized = nw > old.w ? shrink(bend, nw / old.w) : grow(bend, old.w / nw, ends); double both = 0, own_power = 1e-6; for (size_t i = 0; i < sized.size(); i++) { both += sized.v[i] * shown.v[i]; own_power += sized.v[i] * sized.v[i]; }
            const float now_fits = (float)(both / std::sqrt(power * own_power)); if (now_fits <= fits) continue;
            const Field seen = nw == old.w ? l : nw < old.w ? shrink(l, old.w / nw) : grow(l, nw / old.w, ends);
            fits = now_fits; depth = taste.depth * (std::abs(together(s, seen, ends).whole) < .12f ? taste.loose : 1); f = nw < out.w ? grow(bend, out.w / nw, ends) : shrink(bend, nw / out.w);
        }
        if (f.w) {   /* an even wall or paint stays even: no more relief than its own picture has contrast there */
            Field much = blur(squares(waves(l, 3, ends)), 5, ends); const Field at = blur(l, 5, ends); much.each([&](size_t i) { return std::min(depth, (taste.held * std::sqrt(std::max(0.f, much.v[i])) + 1) / (.6f * std::max(24.f, at.v[i]))); });
            const Field by = grow(much, k, ends); for (size_t i = 0; i < f.size(); i++) f.v[i] *= std::max(0.f, by.v[i]);
            for (int c = 0; c < 3; c++) {
                for (size_t i = 0; i < f.size(); i++) now[c].v[i] *= 1 + f.v[i];
                const Field off = grow(blur(without(was[c], shrink(now[c], k)), taste.level, ends), k, ends); for (size_t i = 0; i < off.size(); i++) now[c].v[i] += off.v[i];      /* no place darker or lighter as a whole */
            }
        }
    }

    Field a(out.w, out.h, 255); const Alpha kind = alpha_of(old);
    if (kind != Alpha::none) {
        const Field was_a = channel(old, 3);
        if (big_alpha) { a = shrink(channel(*big_alpha, 0), 4 / k); put_back(a, was_a, k, ends, 2); }
        else {
            a = grow(was_a, k, ends);
            if (surface) {      /* gloss goes with the brightness around it: what is new in the one is new in the other, by the same rule */
                const Field lit = light(now), low = shrink(lit, k), ml = blur(low, 2.5f, ends), ma = blur(was_a, 2.5f, ends); Field la(old.w, old.h), ll(old.w, old.h); la.each([&](size_t i) { return low.v[i] * was_a.v[i]; }); ll.each([&](size_t i) { return low.v[i] * low.v[i]; });
                la = blur(la, 2.5f, ends); ll = blur(ll, 2.5f, ends); la.each([&](size_t i) { return std::clamp((la.v[i] - ml.v[i] * ma.v[i]) / (std::max(0.f, ll.v[i] - ml.v[i] * ml.v[i]) + 8), -2.5f, 2.5f); });
                const Field by = grow(la, k, ends), smooth = grow(low, k, ends); for (size_t i = 0; i < a.size(); i++) a.v[i] += by.v[i] * (lit.v[i] - smooth.v[i]);
            }
        }
    }
    for (size_t i = 0; i < a.size(); i++) { uint8_t* p = &out.px[i * 4]; for (int c = 0; c < 3; c++) p[c] = to_byte(now[c].v[i]); p[3] = to_byte(a.v[i]); }
    return out;
}
/* A picture that is read as numbers (gloss, dirt, glow) or has no outlines (sky, smoke): finer between its texels, and never beyond what lies around them. */
inline Image redraw_numbers(const Image& old, const Image& big, int k)
{
    const Ends ends = ends_of(old); Image out(old.w * k, old.h * k);
    for (int c = 0; c < 4; c++) {
        const Field was = channel(old, c); Field now = grow(was, k, ends); put_back(now, was, k, ends, 1);
        if (c < 3) { Field more = shrink(channel(big, c), 4 / k); put_back(more, was, k, ends, 2); more = without(more, now); Field allowed = blur(squares(waves(was, 1, ends)), 1.6f, ends); root(allowed); for (float& a : allowed.v) a = .4f + 1.3f * a; fence({ &more, 1 }, allowed, k, ends); for (size_t i = 0; i < now.size(); i++) now.v[i] += more.v[i]; }
        for (int y = 0; y < old.h; y++) for (int x = 0; x < old.w; x++) {
            float low = 255, high = 0; for (int j = -1; j <= 1; j++) { const float* r = was.row(beyond(y + j, old.h, ends.y)); for (int i = -1; i <= 1; i++) { const float v = r[beyond(x + i, old.w, ends.x)]; low = std::min(low, v); high = std::max(high, v); } }
            const float room = (high - low) * .1f; for (int j = 0; j < k; j++) for (int i = 0; i < k; i++) out.at(x * k + i, y * k + j)[c] = to_byte(std::clamp(now.row(y * k + j)[x * k + i], low - room, high + room));
        }
    }
    return out;
}

struct Painted { Field l; bool natural = false; };    /* the brightness, 0 to 1, of a finished colour picture that is drawn with the relief */
/* big: the upscaler's picture with x in red and y in blue around 128, `reach` steps for a slope of 1; empty: it was not asked. close: a car or a person, whose even places are paint, glass and skin. */
inline Slopes relief_of(const Slopes& old, const Image& big, float reach, const std::vector<Painted>& pictures, int k, Ends ends, bool close)
{
    const int w = old.w(), h = old.h(); Slopes now{ grow(old.x, k, ends), grow(old.y, k, ends) }; Field more[2] = { Field(w * k, h * k), Field(w * k, h * k) };
    Field own; { const Field a = waves(old.x, 1, ends), b = waves(old.y, 1, ends); own = blur(squares(a, &b), 1.6f, ends); root(own); }
    if (big.w) for (int c = 0; c < 2; c++) {
        Field f = shrink(channel(big, c ? 2 : 0), 4 / k); for (float& v : f.v) v = (v - 128) / reach;
        put_back(f, c ? old.y : old.x, k, ends, 2); f = without(f, c ? now.y : now.x);
        const Field sure = grow([&] { Field s(w, h); return s.each([&](size_t i) { return std::clamp(own.v[i] / .03f - .4f, 0.f, 1.f); }); }(), k, ends);      /* waves as small as the steps of the compression are no relief */
        for (size_t i = 0; i < f.size(); i++) more[c].v[i] = f.v[i] * std::clamp(sure.v[i], 0.f, 1.f);
    }
    const Painted *best = nullptr, *ground = nullptr; Together how; std::vector<Field> sized(pictures.size());
    for (size_t i = 0; i < pictures.size(); i++) {
        const Field& l = pictures[i].l; if (l.w * h != l.h * w) continue;
        sized[i] = l.w >= w * k ? shrink(l, l.w / (w * k)) : grow(l, w * k / l.w, ends);
        Together t = together(old, shrink(sized[i], k), ends); if (pictures[i].natural && !ground) ground = &pictures[i];
        if (std::abs(t.whole) > std::max(.06f, std::abs(how.whole))) { how = std::move(t); best = &pictures[i]; }
    }
    if (best) {
        const Field& l = sized[best - pictures.data()]; const Slopes g = gradient(without(l, grow(shrink(l, k), k, ends)), ends); Field by(w, h);
        by.each([&](size_t i) { return (float)k * taste.drawn * how.by.v[i] * std::clamp((std::abs(how.sure.v[i]) - .08f) / .3f, 0.f, 1.f); }); by = grow(by, k, ends);
        for (size_t i = 0; i < by.size(); i++) { more[0].v[i] += by.v[i] * g.x.v[i]; more[1].v[i] += by.v[i] * g.y.v[i]; }
    }
    { Field allowed = own; for (float& a : allowed.v) a *= taste.relief; fence(more, allowed, k, ends); }
    if (ground && !close && ends.x && ends.y && taste.bare > 0) {      /* a rough floor whose normal map has only its joints lay there like paper */
        const Field& l = sized[ground - pictures.data()]; const Slopes g = gradient(waves(l, 2.5f * k, ends), ends); double q = 0; for (size_t i = 0; i < g.x.size(); i++) q += g.x.v[i] * g.x.v[i] + g.y.v[i] * g.y.v[i];
        const float by = std::min(6.f * k, taste.bare / (float)std::sqrt(q / g.x.size() + 1e-9)); Field rough = blur(squares(waves(old.x, 3, ends)), 5, ends); { const Field b = blur(squares(waves(old.y, 3, ends)), 5, ends); for (size_t i = 0; i < b.size(); i++) rough.v[i] += b.v[i]; }
        rough.each([&](size_t i) { const float b = taste.bare * taste.bare; return b / (b + 4 * std::max(0.f, rough.v[i])); }); const Field bare = grow(rough, k, ends);
        for (size_t i = 0; i < bare.size(); i++) { const float m = by * std::clamp(bare.v[i], 0.f, 1.f); more[0].v[i] -= m * g.x.v[i]; more[1].v[i] -= m * g.y.v[i]; }
    }
    for (int c = 0; c < 2; c++) { Field& f = c ? now.y : now.x; for (size_t i = 0; i < f.size(); i++) f.v[i] += more[c].v[i]; }
    return now;
}

/* ---- all levels of a file ---- */
inline Image halved(const Image& in)
{
    Image out(std::max(1, in.w / 2), std::max(1, in.h / 2)); const int right = in.w > 1, down = in.h > 1;
    for (int y = 0; y < out.h; y++) for (int x = 0; x < out.w; x++) { const uint8_t *a = in.at(x << right, y << down), *b = in.at((x << right) + right, y << down), *c = in.at(x << right, (y << down) + down), *d = in.at((x << right) + right, (y << down) + down); for (int i = 0; i < 4; i++) out.at(x, y)[i] = (uint8_t)((a[i] + b[i] + c[i] + d[i] + 2) >> 2); }
    return out;
}
/* old: levels as small as it and smaller go over into its own, so that nothing glitters far away */
inline std::vector<uint8_t> file_of_colour(const Image& top, const Image* old)
{
    std::vector<uint8_t> file = dds_head(top.w, top.h, Kind::bc7); file.reserve(dds_bytes(top.w, top.h)); add_level(file, top); Image now = top, was; float mine = 1;
    while (now.w > 1 || now.h > 1) {
        now = halved(now); if (old && now.w == old->w) was = *old; else if (was.w) { was = halved(was); }
        if (!was.w) { add_level(file, now); continue; }
        Image both = now; for (size_t i = 0; i < both.px.size(); i++) if (i % 4 != 3) both.px[i] = to_byte(mine * now.px[i] + (1 - mine) * was.px[i]);
        add_level(file, both); mine *= .8f;
    }
    return file;
}
/* As BC5 (red = x, green = y); or, for what the title reads in another way, BC7 with everything where it was: `as` is the original then and x_in the place of x. */
inline std::vector<uint8_t> file_of_relief(Slopes s, const Image* as, int x_in, Ends ends)
{
    const int W = s.w(), H = s.h(), rest_in = x_in ? 0 : 3; std::vector<uint8_t> file = dds_head(W, H, as ? Kind::bc7 : Kind::bc5); file.reserve(dds_bytes(W, H)); Field rest; bool same = false;
    if (as) { const Field a = channel(*as, rest_in); if (!x_in) { double d = 0; for (size_t i = 3; i < as->px.size(); i += 4) d += std::abs(as->px[i] - as->px[i - 3]); same = d < 6. * a.size(); } rest = grow(a, W / as->w, ends); }
    Field power = squares(s.x, &s.y);
    for (int m = 0;; m++) {
        const int w = s.w(), h = s.h(); Field x = s.x, y = s.y;
        /* averaged slopes are flatter than what they stand for, and the ground would shine like glass far away: part of that is given back, place by place */
        if (m) for (size_t i = 0; i < x.size(); i++) { const float left = x.v[i] * x.v[i] + y.v[i] * y.v[i], g = std::min(1.6f, std::pow(std::max(1.f, power.v[i] / (left + 1e-5f)), taste.far_ / 2)); x.v[i] *= g; y.v[i] *= g; }
        if (as) {
            Image q(w, h); for (size_t i = 0; i < x.size(); i++) { const float z = 1 / std::sqrt(1 + x.v[i] * x.v[i] + y.v[i] * y.v[i]); uint8_t* p = &q.px[i * 4]; p[x_in] = to_byte(127.5f + 127.5f * z * x.v[i]); p[1] = to_byte(127.5f + 127.5f * z * y.v[i]); p[2] = to_byte(127.5f + 127.5f * z); p[rest_in] = same ? p[x_in] : to_byte(rest.v[i]); }
            add_level(file, q);
        } else {
            size_t at = file.size(); file.resize(at + blocks_of(w, h) * 16);
            for (int by = 0; by < h; by += 4) for (int bx = 0; bx < w; bx += 4) for (const Field* f : { &x, &y }) { float v[16]; for (int i = 0; i < 16; i++) v[i] = 127.5f + 127.5f * std::clamp(f->row(std::min(h - 1, by + i / 4))[std::min(w - 1, bx + i % 4)], -1.f, 1.f); bc5_channel(v, &file[at]); at += 8; }
        }
        if (w == 1 && h == 1) return file;
        const auto half = [&](Field& f) { Field o(std::max(1, f.w / 2), std::max(1, f.h / 2)); const int right = f.w > 1, down = f.h > 1; for (int j = 0; j < o.h; j++) for (int i = 0; i < o.w; i++) { const float *a = f.row(j << down) + ((size_t)i << right), *b = f.row((j << down) + down) + ((size_t)i << right); o.row(j)[i] = (a[0] + a[right] + b[0] + b[right]) / 4; } f = std::move(o); };
        half(s.x); half(s.y); half(power); if (as) half(rest);
    }
}
