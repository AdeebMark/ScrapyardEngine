/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The pictures of the Play page, made on the player's PC from the pictures of their own copy of the game (globals/rt/textures): the clown's face out of the story's page, cut out, coloured anew, with burning hair painted by us round it; and the title's name. */
#include "car_picture.h"
#include "scene_read.h"
#include <random>
namespace {
struct P2 { float x, y; };
float step(float a, float b, float x) { x = std::clamp((x - a) / (b - a), 0.f, 1.f); return x * x * (3 - 2 * x); }
/* a picture of the title: 128 bytes ahead (+4 kind, +8 width and height), then the same as in a map, the lowest line first */
bool rtt(const fs::path& from, Reader& r, const Level*& l)
{
    FILE* f = _wfopen(from.c_str(), L"rb"); if (!f) return false; Bytes b(8 << 20); b.resize(fread(b.data(), 1, b.size(), f)); fclose(f); if (b.size() < 256) return false;
    r.whole = true; r.g.assign(64, 0); r.g[0] = 0x80 | b[4]; r.g[1] = 1; memcpy(&r.g[8], &b[8], 4); r.g[23] = 128; r.vram = std::move(b); const Texture* t = r.texture(0); if (!t) return false; l = &t->levels[0]; return true;
}
struct Sheet4 {      /* colours times cover, and cover */
    int w, h; std::vector<float> c; Sheet4(int w, int h) : w(w), h(h), c((size_t)w * h * 4) {}
    void put(int x, int y, const float* rgb, float a) { if (x < 0 || y < 0 || x >= w || y >= h || a <= 0) return; float* p = &c[((size_t)y * w + x) * 4]; for (int i = 0; i < 3; i++) p[i] = p[i] * (1 - a) + rgb[i] * a; p[3] = p[3] * (1 - a) + a; }
    void line(P2 a, P2 b, float ra, float rb, const float* rgb, float solid)
    {
        const float R = std::max(ra, rb) + 1, dx = b.x - a.x, dy = b.y - a.y, len = dx * dx + dy * dy + 1e-6f;
        for (int y = (int)floorf(std::min(a.y, b.y) - R); y <= (int)ceilf(std::max(a.y, b.y) + R); y++) for (int x = (int)floorf(std::min(a.x, b.x) - R); x <= (int)ceilf(std::max(a.x, b.x) + R); x++) {
            const float t = ((x - a.x) * dx + (y - a.y) * dy) / len; if (t < 0 || t >= 1) continue; const float r = ra + (rb - ra) * t, d = hypotf(x - a.x - dx * t, y - a.y - dy * t); put(x, y, rgb, solid * std::clamp(r + .5f - d, 0.f, 1.f)); }
    }
    Bytes out() const { Bytes o(c.size()); for (size_t i = 0; i < c.size(); i += 4) { const float a = c[i + 3]; for (int k = 0; k < 3; k++) o[i + k] = (uint8_t)(a > 0 ? std::clamp(c[i + k] / a, 0.f, 1.f) * 255 + .5f : 0); o[i + 3] = (uint8_t)(std::clamp(a, 0.f, 1.f) * 255 + .5f); } return o; }
};
/* how far a place lies inside a line drawn round (positive: inside) */
float inside(const std::vector<P2>& p, float x, float y)
{
    float d = 1e9f; bool in = false; for (size_t i = 0, j = p.size() - 1; i < p.size(); j = i++) { const P2 a = p[j], b = p[i]; if ((a.y > y) != (b.y > y) && x < (b.x - a.x) * (y - a.y) / (b.y - a.y) + a.x) in = !in; const float dx = b.x - a.x, dy = b.y - a.y, t = std::clamp(((x - a.x) * dx + (y - a.y) * dy) / (dx * dx + dy * dy), 0.f, 1.f); d = std::min(d, hypotf(x - a.x - dx * t, y - a.y - dy * t)); }
    return in ? d : -d;
}
float along(const std::vector<P2>& p, float x, float y) { float d = 1e9f; for (size_t i = 1; i < p.size(); i++) { const P2 a = p[i - 1], b = p[i]; const float dx = b.x - a.x, dy = b.y - a.y, t = std::clamp(((x - a.x) * dx + (y - a.y) * dy) / (dx * dx + dy * dy), 0.f, 1.f); d = std::min(d, hypotf(x - a.x - dx * t, y - a.y - dy * t)); } return d; }
std::vector<P2> smooth(const std::vector<P2>& p, bool round)      /* corners cut twice */
{
    std::vector<P2> o = p; for (int k = 0; k < 2; k++) { std::vector<P2> n; const size_t c = o.size(); if (!round) n.push_back(o[0]); for (size_t i = 0; i + (round ? 0 : 1) < c; i++) { const P2 a = o[i], b = o[(i + 1) % c]; n.push_back({ a.x * .75f + b.x * .25f, a.y * .75f + b.y * .25f }); n.push_back({ a.x * .25f + b.x * .75f, a.y * .25f + b.y * .75f }); } if (!round) n.push_back(o.back()); o = std::move(n); } return o;
}
/* Places on the picture of 1280 x 720 */
const std::vector<P2> FACE = { { 1012, 72 }, { 1040, 66 }, { 1072, 66 }, { 1102, 70 }, { 1126, 84 }, { 1146, 104 }, { 1164, 130 }, { 1173, 152 }, { 1175, 200 }, { 1177, 240 }, { 1178, 262 }, { 1172, 292 }, { 1156, 322 }, { 1134, 350 }, { 1108, 372 }, { 1082, 392 }, { 1048, 399 }, { 1012, 398 }, { 982, 386 }, { 970, 362 }, { 958, 332 }, { 938, 308 }, { 926, 280 }, { 925, 252 }, { 934, 216 }, { 954, 184 }, { 968, 162 }, { 984, 142 }, { 990, 110 }, { 1000, 84 } };
const std::vector<P2> LIP = { { 960, 234 }, { 973, 262 }, { 986, 296 }, { 998, 326 }, { 1014, 344 }, { 1040, 352 }, { 1070, 355 }, { 1096, 340 }, { 1120, 314 }, { 1142, 286 }, { 1158, 264 } }, UPPER = { { 976, 234 }, { 1010, 244 }, { 1050, 248 }, { 1086, 260 }, { 1112, 268 }, { 1136, 258 }, { 1158, 256 } };
}
static void clown(const Level& l, const fs::path& to)
{
    constexpr int W = 1600, H = 1040; constexpr float S = 2.62f, X0 = 1056 - 800 / S, Y0 = 232 - 540 / S; Sheet4 o(W, H); std::mt19937 dice(7); const auto rnd = [&](float a, float b) { return a + (b - a) * (dice() % 10000) / 10000.f; };
    const std::vector<P2> face = smooth(FACE, true), lip = smooth(LIP, false), upper = smooth(UPPER, false);
    /* the hair: dark red below, then orange, then yellow, every strand a bent line from the edge of the face outwards */
    static const float TONE[5][3] = { { .42f, .06f, .01f }, { .80f, .20f, .02f }, { .96f, .42f, .03f }, { 1.f, .66f, .10f }, { 1.f, .89f, .42f } };
    for (int layer = 0; layer < 5; layer++) for (int i = 0, n = layer == 0 ? 460 : layer < 3 ? 760 : layer == 3 ? 520 : 260; i < n; i++) {
        const bool left = i & 1; const float lock = floorf(rnd(0, 13)), q = std::clamp((lock + rnd(0, 1) * rnd(.3f, 1)) / 13, 0.f, 1.f); P2 p = left ? P2{ 996 - q * 36, 66 + q * 178 } : P2{ 1118 + std::min(q * 2, 1.f) * 46, 70 + q * 170 }; p = { (p.x - X0) * S, (p.y - Y0) * S };
        /* locks: what grows close together bends together, like flames blown outwards */
        const float own = sinf(lock * 12.99f + (left ? 0 : 5)) * .5f + .5f, len = (330 + 330 * own) * rnd(.45f, 1.05f) * (1 - .30f * q), wide = layer == 0 ? rnd(6, 15) : layer < 3 ? rnd(1.6f, 6) : rnd(.7f, 2.6f), k = rnd(.86f, 1.12f), stray = rnd(-1, 1) * rnd(0, 1); float up = .62f - q * 1.05f + stray * .30f;      /* how steep: up at the top, down at the ears */
        const float c[3] = { std::min(1.f, TONE[layer][0] * k), std::min(1.f, TONE[layer][1] * k), TONE[layer][2] * k }, swing = .55f + .35f * own, slow = .0085f + .004f * own; const int parts = (int)(len / 7);
        for (int s = 0; s < parts; s++) { const float t = (float)s / parts, t2 = (float)(s + 1) / parts, bend = up + swing * sinf(s * 7 * slow * (1 + stray * .15f) + lock * 2.1f) * std::min(1.f, t * 2.2f) + t * t * (.55f * own - .1f) * (stray > .2f ? 2.2f : 1), a = left ? 3.14159f + bend : -bend; const P2 e{ p.x + cosf(a) * 7, p.y + sinf(a) * 7 };
            o.line(p, e, wide * (1 - t * t) + .3f, wide * (1 - t2 * t2) + .3f, c, (layer == 0 ? .6f : .88f) * (1 - powf(t, 4)) * std::min(1.f, .25f + t * 7)); p = e; }}
    /* embers thrown from it */
    for (int i = 0; i < 900; i++) { const bool left = i & 1; const float d = powf(rnd(0, 1), .8f), x = left ? 500 - d * 480 : 1110 + d * 480, y = 120 + rnd(0, 1) * 520 + d * 60, r = rnd(.4f, 1) < .93f ? rnd(.6f, 1.8f) : rnd(2, 4.5f); const float* c = TONE[1 + dice() % 3]; const float a = rnd(0, 6.3f); o.line({ x, y }, { x + cosf(a) * r * 1.6f, y + sinf(a) * r * 1.6f }, r, r * .4f, c, rnd(.35f, .95f) * (1 - d * .5f)); }
    /* the picture is small and packed in blocks of four: smoothed where neighbours differ little, so that lines stay */
    constexpr int CX = 890, CY = 30, CW = 320, CH = 400; std::vector<Pixel> clean((size_t)CW * CH), was(clean); for (int y = 0; y < CH; y++) for (int x = 0; x < CW; x++) was[(size_t)y * CW + x] = l.px[(size_t)(l.h - 1 - CY - y) * l.w + CX + x];
    for (int round = 0; round < 2; round++) { for (int y = 0; y < CH; y++) for (int x = 0; x < CW; x++) { const Pixel& m = was[(size_t)y * CW + x]; float sum = 0, c[3] = {}; for (int j = -3; j <= 3; j++) for (int i = -3; i <= 3; i++) { const Pixel& p = was[(size_t)std::clamp(y + j, 0, CH - 1) * CW + std::clamp(x + i, 0, CW - 1)]; const float d = fabsf(p.c[0] - m.c[0]) + fabsf(p.c[1] - m.c[1]) + fabsf(p.c[2] - m.c[2]), f = expf(-(i * i + j * j) / 5.f - d * d / .035f); sum += f; for (int k = 0; k < 3; k++) c[k] += p.c[k] * f; } for (int k = 0; k < 3; k++) clean[(size_t)y * CW + x].c[k] = c[k] / sum; } was = clean; }
    for (int y = 1; y < CH - 1; y++) for (int x = 1; x < CW - 1; x++) for (int k = 0; k < 3; k++) { float v = 0; for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) v += clean[(size_t)(y + j) * CW + x + i].c[k] * (i ? 1 : 2) * (j ? 1 : 2) / 16; was[(size_t)y * CW + x].c[k] = v; }
    const auto lum = [&](int x, int y) { return was[(size_t)std::clamp(y - CY, 0, CH - 1) * CW + std::clamp(x - CX, 0, CW - 1)]; };
    const auto at = [&](float x, float y, float* c) { const int i = (int)floorf(x), j = (int)floorf(y); const float a = x - i, b = y - j; const auto w = [](float t, int k) { switch (k) { case 0: return t * (-.5f + t * (1 - .5f * t)); case 1: return 1 + t * t * (-2.5f + 1.5f * t); case 2: return t * (.5f + t * (2 - 1.5f * t)); default: return t * t * (-.5f + .5f * t); } }; c[0] = c[1] = c[2] = 0;
        for (int m = 0; m < 4; m++) for (int n = 0; n < 4; n++) { const Pixel p = lum(i + n - 1, j + m - 1); const float f = w(a, n) * w(b, m); for (int k = 0; k < 3; k++) c[k] += p.c[k] * f; } };
    std::vector<float> grain((size_t)W * H); for (float& g : grain) g = rnd(-1, 1);
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        const float u = X0 + x / S, v = Y0 + y / S; if (u < 910 || u > 1192 || v < 50 || v > 412) continue; const float in = inside(face, u, v) + grain[(size_t)y * W + x] * .25f; if (in < -7) continue; 
        const float black[3] = { .05f, .02f, .015f }; if (in < 1) { const float s = step(-7, 0, in); o.put(x, y, black, s * s * .55f); } if (in <= -.6f) continue;
        float c[3], near_[3], far_[3] = {}; at(u, v, c); at(u, v, near_); for (int k = 0; k < 8; k++) { float q[3]; const float a = k * .7854f; at(u + cosf(a) * 2.6f, v + sinf(a) * 2.6f, q); for (int i = 0; i < 3; i++) far_[i] += q[i] / 8; }
        const float L0 = .4f * c[0] + .45f * c[1] + .15f * c[2], F = .4f * far_[0] + .45f * far_[1] + .15f * far_[2], L = L0 + (L0 - F) * .9f + grain[(size_t)y * W + x] * .009f, brown = step(.10f, .22f, c[0] - c[2]);
        const float edge = step(0, 26, in), t = std::clamp((L - .07f) / .40f, 0.f, 1.12f) * (.62f + .38f * edge);
        static const float RAMP[5][4] = { { 0, .035f, .02f, .018f }, { .22f, .17f, .115f, .09f }, { .5f, .50f, .45f, .41f }, { .78f, .86f, .83f, .78f }, { 1.12f, 1.f, .99f, .96f } }; float r[3] = {}; for (int k = 0; k < 4; k++) if (t >= RAMP[k][0] && (t < RAMP[k + 1][0] || k == 3)) { const float f = (t - RAMP[k][0]) / (RAMP[k + 1][0] - RAMP[k][0]); for (int i = 0; i < 3; i++) r[i] = RAMP[k][1 + i] * (1 - f) + RAMP[k + 1][1 + i] * f; }
        const float scar[3] = { .10f + 1.05f * t, .03f + .52f * t, .01f + .18f * t }; for (int i = 0; i < 3; i++) r[i] = r[i] * (1 - brown * .85f) + scar[i] * brown * .85f;
        /* nose and lips red, the open eye glows */
        const float nx = (u - 1069.5f) / 33.5f, ny = (v - 189) / 34.5f, nd = sqrtf(nx * nx + ny * ny), nose = step(1.03f, .95f, nd), low = along(lip, u, v), high = along(upper, u, v), red = std::max(step(7.5f, 4.5f, low), step(5.5f, 3, high) * .9f) * (1 - nose);
        if (red > 0) { const float k = .16f + 1.0f * t, e[3] = { .86f * k + .02f, .07f * k + .16f * powf(t, 4), .04f * k + .13f * powf(t, 4) }; for (int i = 0; i < 3; i++) r[i] = r[i] * (1 - red) + e[i] * red; }
        if (nose > 0) { const float z = sqrtf(std::max(0.f, 1 - nd * nd)), d = std::max(0.f, -nx * .42f - ny * .62f + z * .66f), s = powf(d, 22) * .75f, rim = powf(1 - z, 2.5f) * .28f * std::clamp(ny * 2.5f, 0.f, 1.f), g = .10f + .82f * d * (.72f + .5f * std::clamp((L - .12f) / .3f, 0.f, 1.f)); const float e[3] = { std::min(1.f, .84f * g + s + rim), .055f * g + s * .72f + rim * .25f, .045f * g + s * .66f }; for (int i = 0; i < 3; i++) r[i] = r[i] * (1 - nose) + e[i] * nose; }
        const float eye = expf(-((u - 1016.5f) * (u - 1016.5f) + (v - 183) * (v - 183)) / 22) ; r[0] += eye * .9f * (.3f + t); r[1] += eye * .28f * (.2f + t);
        const float glow = step(330, 400, v) * step(30, 0, in) * .55f; r[0] += glow * (.8f - r[0] * .3f); r[1] += glow * .20f; 
        for (float& i : r) i = std::clamp(i, 0.f, 1.f); o.put(x, y, r, step(-.6f, .6f, in)); }
    save(to, o.out(), W, H, false);
}
/* The name in metal stands on black: the black that reaches it from outside, and larger dark holes, are taken away, but for a line round the letters. Twice the size. */
static void name(const Level& l, const fs::path& to)
{
    const int w = l.w, h = l.h; const auto px = [&](int x, int y) -> const Pixel& { return l.px[(size_t)(h - 1 - y) * w + x]; }; std::vector<uint8_t> out((size_t)w * h), seen(out);
    for (int i = 0; i < w * h; i++) { if (seen[i]) continue; std::vector<int> all{ i }; seen[i] = 1; const auto dark = [&](int k) { const Pixel& p = px(k % w, k / w); return std::max({ p.c[0], p.c[1], p.c[2] }) < .055f; }; if (!dark(i)) continue;
        for (size_t n = 0; n < all.size(); n++) { const int x = all[n] % w, y = all[n] / w; for (const auto& d : { std::pair{ 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } }) { const int u = x + d.first, v = y + d.second, k = v * w + u; if (u >= 0 && v >= 0 && u < w && v < h && !seen[k] && dark(k)) { seen[k] = 1; all.push_back(k); } } }
        if (all.size() > 90) for (int k : all) out[k] = 1; }
    int x0 = w, x1 = 0, y0 = h, y1 = 0; for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) if (!out[(size_t)y * w + x]) { x0 = std::min(x0, x); x1 = std::max(x1, x + 1); y0 = std::min(y0, y); y1 = std::max(y1, y + 1); }
    if (x1 <= x0) throw std::runtime_error("the name's picture is empty"); constexpr int EDGE = 5; x0 -= EDGE; y0 -= EDGE; x1 += EDGE; y1 += EDGE; const int W = (x1 - x0) * 2, H = (y1 - y0) * 2; Bytes o((size_t)W * H * 4);
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { const float u = x0 + (x + .5f) / 2 - .5f, v = y0 + (y + .5f) / 2 - .5f; const int i = (int)floorf(u), j = (int)floorf(v); float near_ = 99, c[3] = {};
        for (int b = -EDGE; b <= EDGE; b++) for (int a = -EDGE; a <= EDGE; a++) { const int X = i + a, Y = j + b; if (X >= 0 && Y >= 0 && X < w && Y < h && !out[(size_t)Y * w + X]) near_ = std::min(near_, hypotf(X - u, Y - v)); }
        for (int k = 0; k < 4; k++) { const int X = i + (k & 1), Y = j + (k >> 1); const float f = (k & 1 ? u - i : 1 - u + i) * (k >> 1 ? v - j : 1 - v + j); if (X >= 0 && Y >= 0 && X < w && Y < h) for (int e = 0; e < 3; e++) c[e] += px(X, Y).c[e] * f; }
        uint8_t* q = &o[((size_t)y * W + x) * 4]; for (int e = 0; e < 3; e++) q[e] = (uint8_t)(std::clamp(c[e] * 1.06f + (e ? .02f : .035f), 0.f, 1.f) * 255 + .5f); q[3] = (uint8_t)(step(4.2f, 2.8f, near_) * 255 + .5f); }
    save(to, o, W, H, false);
}
bool car_picture::art(const std::string& usrdir, const std::string& what, const std::string& dir)
{
    const bool face = what == "clown"; const fs::path to = fs::path(dir) / (face ? "clown-2.png" : "title-2.png"); std::error_code ec; if (fs::exists(to, ec)) return true;
    Reader r; const Level* l = nullptr; if (!rtt(fs::path(usrdir) / "globals" / "rt" / "textures" / (face ? "storybkg_st.rtt" : "esp_logo.rtt"), r, l)) return false; if (face && (l->w != 1280 || l->h != 720)) return false;
    fs::create_directories(dir, ec); face ? clown(*l, to) : name(*l, to); return true;
}
#ifdef POSTER_TEST
int main() { fs::create_directories("meta/hero/o"); fs::remove("meta/hero/o/clown-2.png"); fs::remove("meta/hero/o/title-2.png"); printf("%d ", car_picture::art("input/PS3_GAME/USRDIR", "clown", "meta/hero/o")); printf("%d\n", car_picture::art("input/PS3_GAME/USRDIR", "title", "meta/hero/o")); }
#endif
