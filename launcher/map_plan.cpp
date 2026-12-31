/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* A map drawn without the game: its scene tree, the shapes in it, their pictures. How the files are made: scene_read.h. */
#include "map_plan.h"
#include "scene_read.h"
namespace {
constexpr int VERSION = 5, GROUND = 3600, BIGGEST = 224, LOOK = 208, ATLAS = 4096;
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
