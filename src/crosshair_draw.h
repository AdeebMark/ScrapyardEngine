/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* A crosshair as one line of text, and its picture. Needs nothing of the game (tested alone: launcher/tests/test_crosshair.py).
 *
 *   SYX1:arms=1,len=10,wide=2,gap=5,ring=0,...,colour=FFFFFF,hit=FF3020            what is not named has its default
 *
 * Lengths are in 1/720 of the picture's height. launcher/ui/crosshair.js reads, writes and draws the same: change both. */
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
namespace crosshair {
enum { ARMS, LEN, WIDE, GAP, RING, RWIDE, RSHAPE, CUTS, DOT, EDGE, ALPHA, SIZE, NUMBERS };
struct Number { const char* name; int def, lo, hi; };
constexpr Number NUMBER[NUMBERS] = {
    { "arms", 1, 0, 6 },      /* 0 none, 1 plus, 2 X, 3 T, 4 three, 5 left and right, 6 an arrow up */
    { "len", 10, 1, 60 }, { "wide", 2, 1, 20 }, { "gap", 5, 0, 40 },
    { "ring", 0, 0, 60 },     /* its radius, 0 none */
    { "rwide", 2, 1, 20 }, { "rshape", 0, 0, 2 } /* circle, square, diamond */, { "cuts", 0, 0, 2 } /* none, up down left right, the corners */,
    { "dot", 0, 0, 20 }, { "edge", 1, 0, 4 } /* the dark outline */, { "alpha", 100, 10, 100 }, { "size", 48, 8, 200 } /* of a picture */ };
struct Design {
    int n[NUMBERS]; uint32_t colour = 0xFFFFFF, hit = 0xFF3020; bool turns = true;      /* turns: takes the colour `hit` on a target */
    int pic = 0; std::vector<uint8_t> px;                                               /* a picture instead: pic * pic, RGBA with 4 bits each */
    Design() { for (int i = 0; i < NUMBERS; i++) n[i] = NUMBER[i].def; }
};
inline bool hex6(const std::string& s, uint32_t* v) { if (s.size() != 6 || s.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) return false; *v = (uint32_t)strtoul(s.c_str(), nullptr, 16); return true; }
inline bool parse(const std::string& text, Design* out)
{
    size_t p = text.find("SYX1:"); if (p == std::string::npos) return false;
    const size_t e = text.find_first_of(" \t\r\n", p); const std::string t = text.substr(p + 5, e == std::string::npos ? e : e - p - 5); Design d;
    for (size_t i = 0; i < t.size();) {
        size_t q = t.find(',', i); if (q == std::string::npos) q = t.size();
        const std::string one = t.substr(i, q - i); i = q + 1; const size_t s = one.find('='); if (s == std::string::npos) return false;
        const std::string k = one.substr(0, s), v = one.substr(s + 1);
        if (k == "colour") { if (!hex6(v, &d.colour)) return false; }
        else if (k == "hit") { if (v == "none") d.turns = false; else if (!hex6(v, &d.hit)) return false; }
        else if (k == "pic") {
            const size_t dot = v.find('.'); if (dot == std::string::npos) return false;
            const std::string side = v.substr(0, dot), b = v.substr(dot + 1); if (side != "25" && side != "64") return false;
            d.pic = atoi(side.c_str()); const size_t want = (size_t)d.pic * d.pic * 2; if (b.size() != (want * 4 + 2) / 3) return false;      /* base64url without the = */
            uint32_t bits = 0; int have = 0; d.px.clear();
            for (char c : b) { const int x = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '-' ? 62 : c == '_' ? 63 : -1; if (x < 0) return false;
                bits = bits << 6 | (uint32_t)x; have += 6; if (have >= 8) { have -= 8; d.px.push_back((uint8_t)(bits >> have)); } }
            if (d.px.size() != want) return false; }
        else for (int m = 0; m < NUMBERS; m++) if (k == NUMBER[m].name) {
            if (v.empty() || v.size() > 4 || v.find_first_not_of("0123456789") != std::string::npos) return false;
            d.n[m] = std::min(std::max(atoi(v.c_str()), NUMBER[m].lo), NUMBER[m].hi); }
    }
    *out = d; return true;
}
struct Picture { int w = 0, h = 0; std::vector<uint8_t> rgba; };      /* colour times alpha */
constexpr int MOST = 1024;                                            /* pixels a side */
/* k: pixels for a length of 1. on: a target is under it. */
inline Picture draw(const Design& d, double k, bool on)
{
    Picture o; const bool turned = on && d.turns; const uint32_t c = turned ? d.hit : d.colour; const double rgb[3] = { double(c >> 16 & 255), double(c >> 8 & 255), double(c & 255) }, alpha = d.n[ALPHA] / 100.;
    const auto put = [&](int x, int y, const double* v, double a) { uint8_t* q = &o.rgba[((size_t)y * o.w + x) * 4]; for (int i = 0; i < 3; i++) q[i] = (uint8_t)std::floor(v[i] * alpha + .5); q[3] = (uint8_t)std::floor(a * 255 * alpha + .5); };
    if (d.pic) {
        const int n = std::min(std::max((int)std::floor(d.n[SIZE] * k + .5), 4), MOST), s = d.pic; o.w = o.h = n; o.rgba.assign((size_t)n * n * 4, 0);
        for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) {      /* the mean of what lies under the pixel */
            const double x0 = (double)x * s / n, x1 = (double)(x + 1) * s / n, y0 = (double)y * s / n, y1 = (double)(y + 1) * s / n; double sum[4] = {}, all = 0;
            for (int v = (int)y0; v < s && v < y1; v++) for (int u = (int)x0; u < s && u < x1; u++) {
                const double part = (std::min(x1, u + 1.) - std::max(x0, (double)u)) * (std::min(y1, v + 1.) - std::max(y0, (double)v)); if (part <= 0) continue;
                const uint8_t* q = &d.px[((size_t)v * s + u) * 2]; const double r = (q[0] >> 4) * 17, g = (q[0] & 15) * 17, b = (q[1] >> 4) * 17, a = (q[1] & 15) / 15., light = std::max(r, std::max(g, b)) / 255; all += part;
                sum[0] += part * a * (turned ? rgb[0] * light : r); sum[1] += part * a * (turned ? rgb[1] * light : g); sum[2] += part * a * (turned ? rgb[2] * light : b); sum[3] += part * a; }
            if (all > 0) { for (double& v : sum) v /= all; put(x, y, sum, sum[3]); } }
        return o;
    }
    const auto px = [&](int v, int least) { return (double)std::max((int)std::floor(v * k + .5), least); };
    const int arms = d.n[ARMS]; const double w = px(d.n[WIDE], 1), len = px(d.n[LEN], 1), edge = d.n[EDGE] ? px(d.n[EDGE], 1) : 0, R = d.n[RING] ? px(d.n[RING], 1) : 0, rw = px(d.n[RWIDE], 1), dot = d.n[DOT] ? px(d.n[DOT], 1) : 0, cut = R * .3;
    const double gap = arms == 6 && !d.n[GAP] ? -w / 2 : px(d.n[GAP], 0), h = std::sqrt(.5), l = std::sqrt(.75);
    const double way[7][4][2] = { {}, { { 0, -1 }, { 0, 1 }, { -1, 0 }, { 1, 0 } }, { { -h, -h }, { h, -h }, { -h, h }, { h, h } }, { { -1, 0 }, { 1, 0 }, { 0, 1 } }, { { 0, 1 }, { -l, -.5 }, { l, -.5 } }, { { -1, 0 }, { 1, 0 } }, { { -h, h }, { h, h } } };
    const int ways[7] = { 0, 4, 4, 3, 3, 2, 2 };
    double reach = dot / 2; if (arms) reach = std::max(reach, gap + len + w); if (R > 0) reach = std::max(reach, (R + rw) * (d.n[RSHAPE] ? 1.4143 : 1.)); reach += edge + 1;
    const int odd = (int)(arms ? w : dot > 0 ? dot : 0) & 1, n = std::min((int)std::ceil(reach) * 2 + odd, MOST - 1 + odd); o.w = o.h = n; o.rgba.assign((size_t)n * n * 4, 0);      /* lines begin and end between two pixels */
    const auto cover = [](double s) { return std::min(std::max(.5 - s, 0.), 1.); };
    for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) {
        const double x = i + .5 - n / 2., y = j + .5 - n / 2.; double s = 1e9;      /* how reach outside */
        for (int a = 0; a < ways[arms]; a++) { const double u = x * way[arms][a][0] + y * way[arms][a][1], v = std::fabs(x * way[arms][a][1] - y * way[arms][a][0]); s = std::min(s, std::max(std::max(gap - u, u - gap - len), v - w / 2)); }
        if (R > 0) { const double X = std::fabs(x), Y = std::fabs(y), r = d.n[RSHAPE] == 1 ? std::max(X, Y) : d.n[RSHAPE] == 2 ? (X + Y) * h : std::sqrt(x * x + y * y); double q = std::fabs(r - R) - rw / 2;
            if (d.n[CUTS] == 1) q = std::max(q, cut - std::min(X, Y)); else if (d.n[CUTS] == 2) q = std::max(q, cut - std::fabs(X - Y) * h); s = std::min(s, q); }
        if (dot > 0) s = std::min(s, std::sqrt(x * x + y * y) - dot / 2);
        const double in = cover(s), all = edge > 0 ? std::max(in, cover(s - edge)) : in; if (all <= 0) continue;
        const double v[3] = { rgb[0] * in, rgb[1] * in, rgb[2] * in }; put(i, j, v, all); }
    return o;
}
/* The ready-made ones. In crosshair.js too; the test compares them. */
struct Ready { const char *name, *code; };
constexpr Ready READY[] = {
    { "Cross", "SYX1:" }, { "Cross and dot", "SYX1:len=8,gap=6,dot=3" }, { "Small cross", "SYX1:len=5,gap=2" }, { "Closed cross", "SYX1:len=12,gap=0" },
    { "Heavy cross", "SYX1:len=9,wide=4,gap=7" }, { "Long lines", "SYX1:len=30,wide=1,gap=8" }, { "X", "SYX1:arms=2,len=9,wide=3,gap=5" }, { "T", "SYX1:arms=3,len=10,gap=5,dot=2" },
    { "Three lines", "SYX1:arms=4,len=10,wide=3,gap=6" }, { "Wings", "SYX1:arms=5,len=18,gap=8,dot=3" }, { "Arrow", "SYX1:arms=6,len=14,wide=3,gap=0" }, { "Dot", "SYX1:arms=0,dot=5" },
    { "Large dot", "SYX1:arms=0,dot=10" }, { "Circle", "SYX1:arms=0,ring=18" }, { "Circle and dot", "SYX1:arms=0,ring=18,dot=4" }, { "Circle and cross", "SYX1:len=10,gap=14,ring=18,dot=2" },
    { "Broken circle", "SYX1:arms=0,ring=20,rwide=3,cuts=1,dot=3" }, { "Quarters", "SYX1:arms=0,ring=20,rwide=3,cuts=2" }, { "Brackets", "SYX1:arms=0,ring=18,rwide=2,rshape=1,cuts=1,dot=3" },
    { "Square", "SYX1:arms=0,ring=14,rshape=1,dot=2" }, { "Diamond", "SYX1:arms=0,ring=14,rshape=2,dot=3" }, { "Hunter", "SYX1:len=14,wide=2,gap=16,ring=22,cuts=2,dot=3" } };
}
