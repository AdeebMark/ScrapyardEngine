/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Vehicles drawn without the game. A vehicle's .ngp: +1C number of scenes, +20 their places; the body is the scene with a number from 900 to 930. Its nodes are those of a map (scene_read.h), but a part that can come off (05) names its node at +10. */
#include "car_picture.h"
#include "scene_read.h"
#include <thread>
namespace {
struct V3 { float x = 0, y = 0, z = 0; };
V3 operator+(V3 a, V3 b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; } V3 operator-(V3 a, V3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; } V3 operator*(V3 a, float k) { return { a.x * k, a.y * k, a.z * k }; }
float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; } V3 cross(V3 a, V3 b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; } V3 unit(V3 a) { return a * (1 / (sqrtf(dot(a, a)) + 1e-12f)); }
struct Face { V3 p[3], n[3]; float u[3][2]; const Material* m; };
/* Where the wheels stand that the title only places while it drives: the numbers of their parts (front left, rear left, front right, rear right), then from the middle outwards, ahead, up. */
struct Wheels { const char* name; uint32_t part[4]; double out, front, rear, up; };
constexpr Wheels WHEELS[] = { { "trapper", { 0x1C0, 0x200, 0x240, 0x280 }, 3.05, 7.1, -5.7, -3.45 } };
struct Car {
    const Wheels* wheels = nullptr; Texture rubber;
    /* Axel's tyres are drawn by the title from numbers, not from a picture: a tread of our own, by the place on the tyre */
    static Pixel tread(V3 p)
    {
        const float y = p.y + .02f, z = p.z - .14f, r = sqrtf(y * y + z * z), x = fabsf(fabsf(p.x) - 3.8f) / 1.32f, turn = atan2f(z, y) / 6.2831853f + .5f, half = fabsf(p.x) < 3.8f ? .5f : 0.f, v = turn * 23 + half + std::min(x, 1.f) * .5f, k = v - floorf(v);
        const bool lug = r > 4.15f && ((x < .1f) || (k > .1f && k < .62f)), ring = r < 4.1f && (fabsf(r - 3.95f) < .035f || fabsf(r - 3.62f) < .03f); const float grain = .94f + .12f * ((((int)(p.y * 211) * 7919 ^ (int)(p.z * 197) * 104729) & 0xFFFF) % 97) / 97.f, c = (lug ? .215f : r > 4.15f ? .07f : ring ? .24f : .165f) * grain;
        return { { c * 1.04f, c, c * .95f, lug ? .16f : .05f } };
    }
    Reader r; std::vector<Face> faces; V3 low{ 1e9f, 1e9f, 1e9f }, high{ -1e9f, -1e9f, -1e9f };
    void add(const Shape& s, const Turn& t)
    {
        const size_t n = s.at.size() / 3; std::vector<V3> p(n), q(n); for (size_t i = 0; i < n; i++) { double v[3]; for (int c = 0; c < 3; c++) v[c] = s.at[3 * i] * t.r[c] + s.at[3 * i + 1] * t.r[3 + c] + s.at[3 * i + 2] * t.r[6 + c] + t.p[c]; p[i] = { (float)v[0], (float)v[1], (float)v[2] }; }
        /* the way a point faces: the faces round its place that turn less than 40 degrees away */
        std::unordered_map<uint64_t, std::vector<V3>> round; const auto key = [&](V3 a) { return (uint64_t)(uint32_t)lroundf(a.x * 500) * 73856093ull ^ (uint64_t)(uint32_t)lroundf(a.y * 500) * 19349663ull << 7 ^ (uint64_t)(uint32_t)lroundf(a.z * 500) * 83492791ull << 14; };
        std::vector<V3> fn; for (size_t f = 0; f < s.index.size(); f += 3) { const V3 k = cross(p[s.index[f + 1]] - p[s.index[f]], p[s.index[f + 2]] - p[s.index[f]]); fn.push_back(k); for (int i = 0; i < 3; i++) round[key(p[s.index[f + i]])].push_back(k); }
        for (size_t f = 0; f < s.index.size(); f += 3) { Face o; o.m = s.m; const V3 k = fn[f / 3]; if (dot(k, k) < 1e-14f) continue; const V3 ku = unit(k);
            for (int i = 0; i < 3; i++) { const uint32_t at = s.index[f + i]; o.p[i] = p[at]; o.u[i][0] = s.uv[2 * at]; o.u[i][1] = s.uv[2 * at + 1]; V3 sum{}; for (const V3& a : round[key(p[at])]) if (dot(unit(a), ku) > .76f) sum = sum + a; o.n[i] = unit(sum);
                low = { std::min(low.x, p[at].x), std::min(low.y, p[at].y), std::min(low.z, p[at].z) }; high = { std::max(high.x, p[at].x), std::max(high.y, p[at].y), std::max(high.z, p[at].z) }; }
            faces.push_back(o); }
    }
    void walk(uint32_t o, const Turn& t, int deep = 0)
    {
        const Bytes& g = r.g; if (deep > 60 || !o || o & 3 || !g[o] || g[o] > 0x1C || g[o + 3]) return; const int k = g[o], n = g[o + 1]; const auto be = [&](uint32_t at) { return Reader::be(g, at); };
        static const double ONE[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 }; double m[9], p[3]; const auto three = [&](uint32_t at, double* v, int c) { for (int i = 0; i < c; i++) v[i] = Reader::real(g, at + 4 * i); }; const auto go = [&](uint32_t at, const Turn& u) { if (const uint32_t c = r.to(at)) walk(c, u, deep + 1); };
        switch (k) {
        case 6: if (const Shape* s = r.shape(o)) { if (s->m->a && (s->m->a->mean.c[1] < .98f) && (s->m->a != &rubber || s->high[2] > 4)) add(*s, t); } return;
        case 0x0E: three(o + 8, m, 9); three(o + 0x2C, p, 3); return go(o + 0x38, under(t, m, p));
        case 2: three(o + 8, p, 3); return go(o + 0x18, under(t, ONE, p));
        case 0x11: { double f[3]; three(o + 8, f, 3); three(o + 0x18, p, 3); for (int i = 0; i < 9; i++) m[i] = i % 4 ? 0 : f[i / 4]; return go(o + 0x28, under(t, m, p)); }
        case 5: if (wheels) for (int i = 0; i < 4; i++) if (be(o + 8) >> 16 == wheels->part[i]) { const double s = i < 2 ? 1 : -1, turn[9] = { s, 0, 0, 0, s, 0, 0, 0, 1 }, at[3] = { -s * wheels->out, i % 2 ? wheels->rear : wheels->front, wheels->up }; return go(o + 0x10, under(t, turn, at)); } [[fallthrough]];
        case 3: return go(o + 0x10, t);
        case 0x10: case 0x0F: case 4: case 0x0C: return go(o + 0xC, t);
        case 7: return go(o + 8, t);
        case 9: case 0x0A: for (int i = 0; i < n + (k == 0x0A && !g[o + 2]); i++) go(o + 8 + 4 * i, t); return;
        case 0x0B: case 0x1A: go(o + 8, t); return;
        case 0x0D: return go(o + 0x10, t);
        case 0x1C: for (int i = 0; i < n; i++) go(o + 0xC + 4 * i, t); return;
        case 1: { const uint32_t a = o + 0x18 + be(o + 0x18); return go(a + 12, t); } }
    }
    Car(const std::string& usrdir, const std::string& folder, const std::string& name)
    {
        const std::string way = "../cars/" + name; r.whole = r.car = true; for (auto& w : WHEELS) if (name == w.name) wheels = &w; if (name == "axel") { rubber.levels.push_back({ 1, 1, { Pixel{} } }); r.tread = &rubber; } r.g = arena_map::member(folder, way, ".ngp"); r.vram = arena_map::member(folder, way, ".vram"); if (r.g.size() < 256) throw std::runtime_error("no vehicle");
        if (FILE* f = _wfopen((fs::path(usrdir) / "globals" / "texshare.stt").c_str(), L"rb")) { uint8_t b[65536]; for (size_t n; (n = fread(b, 1, sizeof b, f));) r.common.insert(r.common.end(), b, b + n); fclose(f); }
        /* .ptr: a sign, how many places lie outside, 0, two more counts, 0, then the words' places in the .ngp, the outside ones last; +20 of a picture's record is its place */
        const Bytes ptr = arena_map::member(folder, way, ".ptr"); for (uint64_t i = 6ull + Reader::be(ptr, 12) + Reader::be(ptr, 16); 4 * i + 4 <= ptr.size(); i++) r.in_common.insert(Reader::be(ptr, 4 * i) - 20);
        const uint32_t n = std::min(200u, Reader::be(r.g, 0x1C)); uint32_t body = 0; size_t most = 0;
        for (uint32_t i = 0; i < n; i++) if (const uint32_t s = r.to(0x20 + 4 * i)) { const uint32_t no = Reader::be(r.g, s + 4) >> 16; if (no < 900 || no > 930) continue; faces.clear(); walk(s, {}); if (faces.size() > most) { most = faces.size(); body = s; } }
        if (!body) throw std::runtime_error("no body"); faces.clear(); low = { 1e9f, 1e9f, 1e9f }; high = { -1e9f, -1e9f, -1e9f }; walk(body, {});
    }
};
struct Bit { float deep = 0; V3 n, c; float shine = 0; };
/* The picture, twice as large as wanted; whole: the size of the vehicle on it. */
struct Studio {
    int w, h; std::vector<Bit> px; V3 eye, right, up, ahead, mid; float zoom = 1, cx = 0, cy = 0; static constexpr int M = 1400; std::vector<float> dark; V3 sun, sr, su; float span = 1;
    Studio(int w, int h) : w(w), h(h), px((size_t)w * h) {}
    template <class F> void tri(const float a[3][2], int W, int H, F&& at)
    {
        const float lx = std::min({ a[0][0], a[1][0], a[2][0] }), hx = std::max({ a[0][0], a[1][0], a[2][0] }), ly = std::min({ a[0][1], a[1][1], a[2][1] }), hy = std::max({ a[0][1], a[1][1], a[2][1] }), area = (a[1][0] - a[0][0]) * (a[2][1] - a[0][1]) - (a[2][0] - a[0][0]) * (a[1][1] - a[0][1]); if (fabsf(area) < 1e-7f || !(hx >= 0 && hy >= 0 && lx < W && ly < H)) return;
        for (int y = std::max(0, (int)ceilf(ly - .5f)); y <= std::min(H - 1, (int)floorf(hy - .5f)); y++) for (int x = std::max(0, (int)ceilf(lx - .5f)); x <= std::min(W - 1, (int)floorf(hx - .5f)); x++) {
            const float X = x + .5f, Y = y + .5f, q = ((a[1][0] - X) * (a[2][1] - Y) - (a[2][0] - X) * (a[1][1] - Y)) / area, r = ((a[2][0] - X) * (a[0][1] - Y) - (a[0][0] - X) * (a[2][1] - Y)) / area, z = 1 - q - r; if (q >= 0 && r >= 0 && z >= 0) at(x, y, q, r, z); }
    }
    static Pixel look(const Texture& t, float u, float v, float lv)
    {
        const Level& l = t.levels[std::clamp((int)lv, 0, (int)t.levels.size() - 1)]; const float x = (u - floorf(u)) * l.w - .5f, y = (v - floorf(v)) * l.h - .5f; const int i = (int)floorf(x), j = (int)floorf(y); const float a = x - i, b = y - j; Pixel o{};
        for (int k = 0; k < 4; k++) { const Pixel& p = l.px[(size_t)((j + (k >> 1) + l.h) % l.h) * l.w + (i + (k & 1) + l.w) % l.w]; const float f = (k & 1 ? a : 1 - a) * (k >> 1 ? b : 1 - b); for (int c = 0; c < 4; c++) o.c[c] += p.c[c] * f; } return o;
    }
    void draw(const Car& car, float yaw, float pitch, float away, float fill, V3 light)
    {
        mid = (car.low + car.high) * .5f; const float size = sqrtf(dot(car.high - car.low, car.high - car.low)), A = yaw * 3.14159265f / 180, P = pitch * 3.14159265f / 180; const V3 from{ sinf(A) * cosf(P), cosf(A) * cosf(P), sinf(P) };
        eye = mid + from * (size * away); ahead = from * -1; right = unit(cross(ahead, { 0, 0, 1 })); up = cross(right, ahead);
        const auto place = [&](V3 p, float* o) { const V3 d = p - eye; const float z = dot(d, ahead); o[0] = dot(d, right) / z; o[1] = -dot(d, up) / z; return z; };
        float lo[2] = { 1e9f, 1e9f }, hi[2] = { -1e9f, -1e9f }, o[2]; for (auto& f : car.faces) for (auto& p : f.p) { place(p, o); for (int i = 0; i < 2; i++) { lo[i] = std::min(lo[i], o[i]); hi[i] = std::max(hi[i], o[i]); } }
        zoom = std::min(w * fill / (hi[0] - lo[0]), h * fill / (hi[1] - lo[1])); cx = w * .5f - (lo[0] + hi[0]) / 2 * zoom; cy = h * .5f - (lo[1] + hi[1]) / 2 * zoom;
        for (auto& f : car.faces) { float s[3][2], z[3]; for (int i = 0; i < 3; i++) { z[i] = place(f.p[i], s[i]); s[i][0] = s[i][0] * zoom + cx; s[i][1] = s[i][1] * zoom + cy; } const Texture* t = f.m->a ? f.m->a : f.m->mask; const V3 fn = cross(f.p[1] - f.p[0], f.p[2] - f.p[0]);
            const float area = fabsf((s[1][0] - s[0][0]) * (s[2][1] - s[0][1]) - (s[2][0] - s[0][0]) * (s[1][1] - s[0][1])) + 1e-6f, tex = fabsf((f.u[1][0] - f.u[0][0]) * (f.u[2][1] - f.u[0][1]) - (f.u[2][0] - f.u[0][0]) * (f.u[1][1] - f.u[0][1])) * t->levels[0].w * t->levels[0].h, lv = .5f * log2f(std::max(tex / area, 1e-6f)) + .3f;
            const float turn = dot(fn, eye - f.p[0]) < 0 ? -1.f : 1.f;
            tri(s, w, h, [&](int x, int y, float a, float b, float c) { const float d = a / z[0] + b / z[1] + c / z[2]; Bit& p = px[(size_t)y * w + x]; if (d <= p.deep) return; const float A = a / z[0] / d, B = b / z[1] / d, C = c / z[2] / d;
                const float u = f.u[0][0] * A + f.u[1][0] * B + f.u[2][0] * C, v = f.u[0][1] * A + f.u[1][1] * B + f.u[2][1] * C; const Pixel q = t == &car.rubber ? Car::tread(f.p[0] * A + f.p[1] * B + f.p[2] * C) : look(*t, u, v, lv); if (f.m->pierced && q.c[3] < .4f) return;
                p.deep = d; p.n = unit(f.n[0] * A + f.n[1] * B + f.n[2] * C) * turn; p.c = { q.c[0], q.c[1], q.c[2] }; p.shine = f.m->pierced ? .1f : q.c[3]; }); }
        /* what the lamp does not reach */
        sun = unit(right * light.x + up * light.y + ahead * light.z); sr = unit(cross(sun, { 0, 0, 1 })); su = cross(sr, sun); span = M * .5f / (size * .62f); dark.assign((size_t)M * M, -1e9f);
        for (auto& f : car.faces) { float s[3][2], z[3]; for (int i = 0; i < 3; i++) { const V3 d = f.p[i] - mid; s[i][0] = dot(d, sr) * span + M / 2; s[i][1] = dot(d, su) * span + M / 2; z[i] = dot(d, sun); } tri(s, M, M, [&](int x, int y, float a, float b, float c) { float& p = dark[(size_t)y * M + x]; p = std::max(p, a * z[0] + b * z[1] + c * z[2]); }); }
    }
    float lit(V3 p, int soft) const { const V3 d = p - mid; const float x = dot(d, sr) * span + M / 2, y = dot(d, su) * span + M / 2, z = dot(d, sun) + .09f; int n = 0, all = 0; for (int j = -soft; j <= soft; j++) for (int i = -soft; i <= soft; i++) { const int a = (int)x + i * 3, b = (int)y + j * 3; all++; n += a < 0 || b < 0 || a >= M || b >= M || dark[(size_t)b * M + a] < z; } return (float)n / all; }
    V3 way(int x, int y) const { return unit(right * ((x + .5f - cx) / zoom) - up * ((y + .5f - cy) / zoom) + ahead); }
    V3 point(int x, int y, float deep) const { return eye + (right * ((x + .5f - cx) / zoom) - up * ((y + .5f - cy) / zoom) + ahead) * (1 / deep); }
    /* the colours, half the size, r g b a; a shadow lies on the ground below */
    Bytes finish(V3 warm, V3 cool, V3 rim, float ground, bool shadow) const
    {
        std::vector<float> out((size_t)w * h * 4); std::vector<std::thread> t; const int n = std::clamp((int)std::thread::hardware_concurrency() / 2, 1, 8);
        for (int k = 0; k < n; k++) t.emplace_back([&, k] { for (int y = k; y < h; y += n) for (int x = 0; x < w; x++) { float* o = &out[((size_t)y * w + x) * 4]; const Bit& b = px[(size_t)y * w + x]; const V3 d = way(x, y);
            if (!b.deep) { if (!shadow) continue; const float k2 = (ground - eye.z) / d.z; if (d.z >= 0 || k2 <= 0) continue; const V3 p = eye + d * k2; float s = 1 - lit(p, 4); 
                float under = 0; for (int i = 0; i < 24; i++) { const float a = i * 2.39996f, R = .35f * sqrtf(i + .5f); const V3 q = p + V3{ cosf(a) * R, sinf(a) * R, .5f + .02f * i } - eye; const float z = dot(q, ahead); const int X = (int)(dot(q, right) / z * zoom + cx), Y = (int)(-dot(q, up) / z * zoom + cy); if (X >= 0 && Y >= 0 && X < w && Y < h) { const float D = px[(size_t)Y * w + X].deep; under += D > 0 && fabsf(1 / D - z) < 1.6f; } }
                const float room = std::clamp(std::min({ x, w - 1 - x, h - 1 - y }) / (.07f * w), 0.f, 1.f); o[3] = std::min(1.f, s * .62f + under / 24 * .75f) * room * room * (3 - 2 * room); continue; }
            const V3 p = point(x, y, b.deep); const V3 N = b.n; float open = 0; for (int i = 0; i < 20; i++) { const float a = i * 2.39996f, z0 = 1 - (i + .5f) / 20, r0 = sqrtf(1 - z0 * z0), R = .15f + .055f * i; const V3 t1 = unit(cross(N, fabsf(N.z) < .9f ? V3{ 0, 0, 1 } : V3{ 1, 0, 0 })), t2 = cross(N, t1); const V3 q = p + (t1 * (cosf(a) * r0) + t2 * (sinf(a) * r0) + N * z0) * R - eye;
                const float z = dot(q, ahead); const int X = (int)(dot(q, right) / z * zoom + cx), Y = (int)(-dot(q, up) / z * zoom + cy); const float D = X >= 0 && Y >= 0 && X < w && Y < h ? px[(size_t)Y * w + X].deep : 0; open += D > 0 && z - 1 / D > .04f && z - 1 / D < 1.4f ? 0 : 1; }
            open = .25f + .75f * powf(open / 20, 1.4f); const float s = lit(p + N * .05f, 1), l = std::max(0.f, dot(N, sun)) * s, sky = .5f + .5f * N.z; const V3 R = d - N * (2 * dot(d, N)); const float edge = powf(1 - std::max(0.f, -dot(N, d)), 3.f), gloss = b.shine, spot = powf(std::max(0.f, dot(R, sun)), 38.f) * s, band = std::max(0.f, R.z) * (.35f + .65f * (R.z > .25f && R.z < .7f)); const float back = std::max(0.f, dot(N, right * .8f + up * .35f + ahead * .5f));
            const float A[3] = { b.c.x * b.c.x, b.c.y * b.c.y, b.c.z * b.c.z }, W[3] = { warm.x, warm.y, warm.z }, C[3] = { cool.x, cool.y, cool.z }, E[3] = { rim.x, rim.y, rim.z };
            for (int c = 0; c < 3; c++) { const float v = A[c] * (W[c] * l * 2.5f + C[c] * (.25f + .75f * sky) * open + E[c] * back * open * .8f) + (W[c] * spot * 1.2f + C[c] * band * .30f * open + E[c] * edge * .25f * open) * (.12f + .88f * gloss); o[c] = v; } o[3] = 1; } });
        for (auto& x : t) x.join();
        const int W = w / 2, H = h / 2; Bytes r((size_t)W * H * 4); const auto tone = [](float v) { v *= 1.15f; v = v * (2.51f * v + .03f) / (v * (2.43f * v + .59f) + .14f); return powf(std::clamp(v, 0.f, 1.f), 1 / 2.2f); };
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { float c[3] = {}, a = 0; for (int k = 0; k < 4; k++) { const float* q = &out[((size_t)(2 * y + k / 2) * w + 2 * x + k % 2) * 4]; for (int i = 0; i < 3; i++) c[i] += tone(q[i]) * q[3]; a += q[3]; } uint8_t* q = &r[((size_t)y * W + x) * 4]; for (int i = 0; i < 3; i++) q[i] = (uint8_t)(a > 0 ? c[i] / a * 255 + .5f : 0); q[3] = (uint8_t)(a / 4 * 255 + .5f); }
        return r;
    }
};
}
/* As it stands on the page of the extras */
bool car_picture::car(const std::string& usrdir, const std::string& folder, const std::string& name, const std::string& dir)
{
    const fs::path from = fs::path(folder) / "cars" / (name + ".psarc"), to = fs::path(dir) / ("card-" + name + "-1.png"); std::error_code ec, no; if (!fs::exists(from, ec)) return false; if (fs::exists(to, ec) && fs::last_write_time(to, ec) > fs::last_write_time(from, no) && !ec && !no) return true;
    constexpr int W = 900, H = 540; const Car c(usrdir, folder, name); Studio s(W * 2, H * 2); s.draw(c, -38, 11, 1.6f, .9f, { -.5f, .75f, -.6f }); const Bytes px = s.finish({ 1, .93f, .82f }, { .42f, .47f, .55f }, { 1.3f, .5f, .15f }, c.low.z, true);
    fs::create_directories(dir, ec); save(to, px, W, H, false); return true;
}
#ifdef CAR_TEST
int main() { for (const char* n : { "trapper", "spectre", "crazy8", "brimston", "manslaug" }) printf("%d", car_picture::car("input/PS3_GAME/USRDIR", std::string("build/vehicles/") + n + "/files", n, "meta/hero/o")); printf("%d\n", car_picture::car("input/PS3_GAME/USRDIR", "input/PS3_GAME/USRDIR", "axel", "meta/hero/o")); }
#endif
