/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The map editor's work on the files. What they hold is written down in tools/arena_map.py, which does the same (tools/dev/arena_same_test.py
 * compares the two). Everything is made on this PC from the player's own files; the result is a map of the game: never share it. */
#include "arena_map.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
extern "C" int tm_inflate(uint8_t* out, uint32_t out_cap, const uint8_t* src, uint32_t src_len);

namespace arena_map {
const char* const KEYS[KINDS] = { "move", "pickup", "start" };
namespace {
namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;
[[noreturn]] void bad(const std::string& why) { throw std::runtime_error(why); }
struct Close { void operator()(FILE* f) const { fclose(f); } }; using File = std::unique_ptr<FILE, Close>;
File open(const std::string& p, const char* how) { File f(fopen(p.c_str(), how)); if (!f) bad(p + " cannot be opened"); return f; }

uint32_t be(const uint8_t* p, int n = 4) { uint32_t v = 0; while (n--) v = v << 8 | *p++; return v; }
uint64_t be5(const uint8_t* p) { return (uint64_t)p[0] << 32 | be(p + 1); }
void put(uint8_t* p, uint64_t v, int n) { while (n--) { p[n] = (uint8_t)v; v >>= 8; } }
float real(const uint8_t* p) { const uint32_t v = be(p); float f; memcpy(&f, &v, 4); return f; }
void put_real(uint8_t* p, double d) { const float f = (float)d; uint32_t v; memcpy(&v, &f, 4); put(p, v, 4); }

struct Archive {      /* PSARC 1.4 */
    std::string path; uint32_t toc, files, block; int width; Bytes table; std::vector<uint32_t> sizes; std::vector<std::string> names;
    explicit Archive(const std::string& p) : path(p)
    {
        File f = open(p, "rb"); uint8_t h[32];
        if (fread(h, 1, 32, f.get()) != 32 || memcmp(h, "PSAR", 4) || memcmp(h + 8, "zlib", 4) || be(h + 16) != 30) bad(p + ": not an archive of the game");
        toc = be(h + 12); files = be(h + 20); block = be(h + 24); width = block <= 65536 ? 2 : block <= 1u << 24 ? 3 : 4;
        if (toc < 32 || toc > 64u << 20 || !block || block > 1u << 24 || !files || files > (toc - 32) / 30) bad(p + ": damaged");
        table.resize(toc - 32); if (fread(table.data(), 1, table.size(), f.get()) != table.size()) bad(p + ": ends too early");
        for (size_t i = 30ull * files; i + width <= table.size(); i += width) sizes.push_back(be(&table[i], width));
        const Bytes n = read(0); for (size_t i = 0; i <= n.size();) { size_t e = i; while (e < n.size() && n[e] != '\n') e++; names.emplace_back((const char*)n.data() + i, e - i); i = e + 1; }
    }
    const uint8_t* row(size_t i) const { return &table[30 * i]; }
    Bytes read(size_t i) const
    {
        size_t first = be(row(i) + 16); const uint64_t size = be5(row(i) + 20); if (size > 512u << 20) bad(path + ": damaged");
        Bytes out(size), in; File f = open(path, "rb"); if (_fseeki64(f.get(), (long long)be5(row(i) + 25), SEEK_SET)) bad(path + ": damaged");
        for (uint64_t at = 0; at < size; at += block) {
            if (first >= sizes.size()) bad(path + ": damaged");
            const uint32_t want = (uint32_t)std::min<uint64_t>(block, size - at), z = sizes[first++], n = z ? z : want; in.resize(n);
            if (n > block || fread(in.data(), 1, n, f.get()) != n) bad(path + ": ends too early");
            if (z && in[0] == 0x78 && tm_inflate(&out[at], want, in.data(), n) == (int)want) continue;
            if (n != want) bad(path + ": a block cannot be unpacked");
            memcpy(&out[at], in.data(), n); }      /* kept as it is */
        return out;
    }
    size_t member(const char* ending) const
    {
        const size_t n = strlen(ending); for (size_t i = 0; i < names.size() && i + 1 < files; i++) if (names[i].size() >= n && !_stricmp(names[i].c_str() + names[i].size() - n, ending)) return i + 1;
        bad(path + ": no " + ending);
    }
    /* A copy in which some members are others of the same length; they go to its end, not packed. */
    void write(const std::string& out, const std::map<size_t, Bytes>& changed) const
    {
        const std::string part = out + ".part"; std::error_code ec; fs::remove(part, ec);
        if (!fs::copy_file(path, part, ec)) bad("no room for the changed map, or its folder cannot be written to");
        try {
            File f = open(part, "r+b"); auto write = [&](const void* p, size_t n) { if (fwrite(p, 1, n, f.get()) != n) bad("no room for the changed map"); };
            for (auto& [i, d] : changed) {
                if (d.size() != be5(row(i) + 20)) bad("a member must keep its length");
                if (_fseeki64(f.get(), 0, SEEK_END)) bad(part + " cannot be written"); const uint64_t at = (uint64_t)_ftelli64(f.get()); Bytes z;
                for (size_t k = 0; k < d.size(); k += block) {
                    const size_t n = std::min<size_t>(block, d.size() - k); size_t len = n; z.resize(z.size() + width);
                    if (n < block && n + 11 < block && n + 11 < 65536) {      /* a short last block as a zlib stream that packs nothing: plain bytes might look like one */
                        uint32_t a = 1, b = 0; for (size_t j = 0; j < n; j++) { a = (a + d[k + j]) % 65521; b = (b + a) % 65521; }
                        const uint8_t head[7] = { 0x78, 0x01, 1, (uint8_t)n, (uint8_t)(n >> 8), (uint8_t)~n, (uint8_t)(~n >> 8) }; uint8_t tail[4]; put(tail, b << 16 | a, 4);
                        write(head, 7); write(&d[k], n); write(tail, 4); len = n + 11;
                    } else write(&d[k], n);
                    put(&z[z.size() - width], len == block ? 0 : len, width); }
                uint8_t to[5]; put(to, at, 5);
                if (_fseeki64(f.get(), 32 + 30ll * i + 25, SEEK_SET)) bad(part + " cannot be written"); write(to, 5);
                if (_fseeki64(f.get(), 32 + 30ll * files + (long long)width * be(row(i) + 16), SEEK_SET)) bad(part + " cannot be written"); write(z.data(), z.size()); }
            if (fflush(f.get())) bad("no room for the changed map"); f.reset();
            const Archive again(part); for (auto& [i, d] : changed) if (again.read(i) != d) bad("the changed map came out wrong");
            fs::rename(part, out);
        } catch (...) { fs::remove(part, ec); throw; }
    }
};

using Place = std::array<double, 12>;      /* three rows, then the place */
using Three = std::array<double, 3>;
Three point(const Place& m, const Three& p) { Three o; for (int c = 0; c < 3; c++) o[c] = p[0] * m[c] + p[1] * m[3 + c] + p[2] * m[6 + c] + m[9 + c]; return o; }
Three back(const Place& m, const Three& p) { Three o; for (int r = 0; r < 3; r++) o[r] = (p[0] - m[9]) * m[3 * r] + (p[1] - m[10]) * m[3 * r + 1] + (p[2] - m[11]) * m[3 * r + 2]; return o; }
void quaternion(const Place& m, double q[4])
{
    auto a = [&](int r, int c) { return m[3 * c + r]; }; const double t = a(0, 0) + a(1, 1) + a(2, 2);
    if (t > 0) { const double s = sqrt(t + 1) * 2; q[0] = (a(2, 1) - a(1, 2)) / s; q[1] = (a(0, 2) - a(2, 0)) / s; q[2] = (a(1, 0) - a(0, 1)) / s; q[3] = s / 4; return; }
    int i = 0; for (int k = 1; k < 3; k++) if (a(k, k) > a(i, i)) i = k;
    const int j = (i + 1) % 3, k = (i + 2) % 3; const double s = sqrt(std::max(0.0, a(i, i) - a(j, j) - a(k, k) + 1)) * 2; if (!(s > 0)) bad("an object cannot be turned");
    q[i] = s / 4; q[j] = (a(j, i) + a(i, j)) / s; q[k] = (a(k, i) + a(i, k)) / s; q[3] = (a(k, j) - a(j, k)) / s;
}

struct Level {
    Archive ar; size_t n_hkx, n_ngp; Bytes col, sc; std::vector<uint32_t> bodies; std::vector<Object> objects;
    uint32_t end; std::unordered_map<uint32_t, std::vector<std::pair<int, uint32_t>>> parents;      /* node -> (type, what holds it) */
    std::unordered_set<uint32_t> places; std::map<uint32_t, float> far0;      /* the map's own distances of versions already changed */

    int32_t word(uint32_t at) const { return (int32_t)be(&sc[at]); }
    explicit Level(const std::string& path) : ar(path), n_hkx(ar.member(".hkx")), n_ngp(ar.member(".ngp")), col(ar.read(n_hkx)), sc(ar.read(n_ngp)), end((uint32_t)(sc.size() & ~3ull)) { find_bodies(); find_objects(); }
    void find_bodies()
    {
        static const uint8_t magic[8] = { 0x57, 0xE0, 0xE0, 0x57, 0x10, 0xC0, 0xC0, 0x10 }; const size_t n = col.size();
        if (n < 256 || memcmp(col.data(), magic, 8) || memcmp(&col[40], "hk_2010.1.0", 11)) bad("the collision file is of another kind");
        uint32_t names = 0, s[7] = {}; bool have = false;
        for (uint32_t i = 0; i < be(&col[20]) && 64 + 48ull * (i + 1) <= n; i++) { const uint8_t* h = &col[64 + 48 * i];
            if (!strncmp((const char*)h, "__classnames__", 19)) names = be(h + 20); if (!strncmp((const char*)h, "__data__", 19)) { have = true; for (int k = 0; k < 7; k++) s[k] = be(h + 20 + 4 * k); } }
        if (!names || !have || (uint64_t)s[0] + s[4] > n) bad("the collision file is damaged");
        for (uint64_t o = (uint64_t)s[0] + s[3]; o + 12 <= (uint64_t)s[0] + s[4]; o += 12) {
            const int32_t a = (int32_t)be(&col[o]); const uint64_t nm = (uint64_t)names + be(&col[o + 8]);
            if (a >= 0 && nm + 13 <= n && !memcmp(&col[nm], "hkpRigidBody", 13) && (uint64_t)s[0] + a + 0x170 <= n) bodies.push_back(s[0] + a); }
    }
    Place body(uint32_t b) const { Place p; for (int r = 0; r < 4; r++) for (int c = 0; c < 3; c++) p[3 * r + c] = real(&col[b + 0xF0 + 16 * r + 4 * c]); return p; }
    Place node(uint32_t o) const { Place p; for (int k = 0; k < 12; k++) p[k] = real(&sc[o + 8 + 4 * k]); return p; }
    /* What holds a node, by the word at `at` that names it. */
    bool holder(uint32_t at, int& type, uint32_t& who) const
    {
        const uint32_t i = at / 4;
        if (i >= 3 && be(&sc[at - 12]) == 0x10000000 && !word(at - 8) && !word(at - 4)) { type = 0x10; who = at - 12; return true; }
        if (i >= 14 && be(&sc[at - 0x38]) == 0x0E010000 && places.count(at - 0x38)) { type = 0x0E; who = at - 0x38; return true; }
        if (i >= 2 && (be(&sc[at - 8]) == 0x07000000 || be(&sc[at - 8]) == 0x05010000) && !word(at - 4)) { type = sc[at - 8]; who = at - 8; return true; }
        if (i >= 3 && sc[at - 12] == 0x0C && !sc[at - 10] && !sc[at - 9]) { type = 0x0C; who = at - 12; return true; }
        if (i >= 4 && be(&sc[at - 16]) == 0x03010000 && !word(at - 4)) { type = 3; who = at - 16; return true; }
        if (i >= 3 && be(&sc[at - 12]) == 0x0F010000 && !word(at - 8)) { type = 0x0F; who = at - 12; return true; }
        for (uint32_t k = 2; k < std::min(i, 259u); k++) {      /* lists: 09, 0A from +08; 0B, 1A from +0C, and perhaps another node at +08; an 0B may have a number in the upper half of +04 */
            const uint32_t h = at - 4 * k; const uint8_t t = sc[h], n = sc[h + 1], f = sc[h + 2]; if (sc[h + 3] || word(h + 4) && (t != 0x0B || word(h + 4) & 0xFFFF)) continue;
            if ((t == 9 || t == 0x0A) && f < 3 && k - 2 < n + (t == 0x0A && !f ? 1u : 0u) || (t == 0x0B && !f || t == 0x1A && f == 1) && k - 2 <= n) { type = t; who = h; return true; } }
        for (uint32_t k = 7; k < std::min(i, 64u); k++) { const uint32_t h = at - 4 * k;
            if (sc[h] == 1 && sc[h + 1] >= 1 && sc[h + 1] <= 16 && !sc[h + 2] && !sc[h + 3] && !word(h + 4)) {
                const int32_t first = word(h + 24), d = (int32_t)(at - 12 - h - 0x18) - first; if (first >= 4 * sc[h + 1] && first <= 0x60 && d >= 0 && d < 16 * sc[h + 1] && !(d & 15)) { type = 1; who = h; return true; } } }
        return false;
    }
    /* Fills `parents` for these nodes and everything over them: one pass over the file for each level of the tree. */
    void climb(std::vector<uint32_t> row)
    {
        std::vector<uint8_t> want(end / 4); std::vector<uint32_t> next;
        while (!row.empty()) {
            std::fill(want.begin(), want.end(), 0); for (uint32_t o : row) { want[o / 4] = 1; parents[o]; } next.clear();
            for (uint32_t at = 0; at < end; at += 4) { const int32_t v = word(at); if (!v || v & 3) continue; const int64_t to = (int64_t)at + v; if (to <= 0 || to >= end || !want[to / 4]) continue;
                int t; uint32_t who; if (holder(at, t, who)) { parents[(uint32_t)to].push_back({ t, who }); next.push_back(who); } }
            std::sort(next.begin(), next.end()); next.erase(std::unique(next.begin(), next.end()), next.end()); row.clear(); for (uint32_t o : next) if (!parents.count(o)) row.push_back(o); }
    }
    std::map<uint32_t, int> above(uint32_t o) const      /* node -> type */
    {
        std::map<uint32_t, int> out; std::vector<uint32_t> todo{ o };
        while (!todo.empty()) { const uint32_t n = todo.back(); todo.pop_back(); const auto it = parents.find(n); if (it != parents.end()) for (auto [t, p] : it->second) if (p != o && out.emplace(p, t).second) todo.push_back(p); }
        return out;
    }
    void find_objects()
    {
        using Key = std::array<float, 3>; auto key = [](const Place& p) { return Key{ (float)p[9] + 0.f, (float)p[10] + 0.f, (float)p[11] + 0.f }; };
        std::map<Key, std::vector<uint32_t>> at, nodes;
        for (uint32_t b : bodies) { const Place p = body(b); if (std::max({ fabs(p[9]), fabs(p[10]), fabs(p[11]) }) > .01) at[key(p)].push_back(b); }
        for (uint32_t o = 0; o + 0x3C <= end; o += 4) {
            if (be(&sc[o]) != 0x0E010000 || word(o + 4)) continue; const Place p = node(o); bool ok = true;
            for (int r = 0; r < 9; r += 3) { const double s = p[r] * p[r] + p[r + 1] * p[r + 1] + p[r + 2] * p[r + 2]; ok &= s > 1e-3 && s < 1e4; }
            const int64_t child = (int64_t)o + 0x38 + word(o + 0x38); if (!ok || child <= 0 || child >= end) continue;
            places.insert(o); if (at.count(key(p))) nodes[key(p)].push_back(o); }
        std::vector<uint32_t> all; for (auto& [k, n] : nodes) all.insert(all.end(), n.begin(), n.end()); climb(all);
        for (auto& [k, ns] : nodes) {
            const Place m = node(ns[0]); auto near = [&](const Place& p) { for (int i = 0; i < 12; i++) if (fabs(m[i] - p[i]) > 1e-3) return false; return true; };
            const auto& bs = at[k]; bool ok = true; for (uint32_t o : ns) ok &= near(node(o)); for (uint32_t b : bs) ok &= near(body(b));
            float r = -1, mid[3] = {}; bool state = true; for (uint32_t o : ns) { for (auto [t, q] : parents[o]) if (t == 0x10 && real(&sc[q + 0x1C]) > r) { r = real(&sc[q + 0x1C]); for (int i = 0; i < 3; i++) mid[i] = real(&sc[q + 0x10 + 4 * i]); } bool under = false; for (auto [q, t] : above(o)) { ok &= t != 0x0E; under |= t == 0x0C && sc[q + 1] & 0x80; } state &= under; }
            if (!ok || r < 0) continue;
            Object x; for (int i = 0; i < 12; i++) x.place[i] = (float)m[i]; x.nodes = ns; x.bodies = bs; x.radius = r; for (int i = 0; i < 3; i++) x.middle[i] = mid[i]; x.state = state; objects.push_back(x); }
        std::sort(objects.begin(), objects.end(), [](const Object& a, const Object& b) { return a.nodes[0] < b.nodes[0]; });
    }
    std::map<uint32_t, uint32_t>* was = nullptr;      /* what stood there before, when somebody wants to go back */
    void set(uint32_t at, double v) { if (was) was->emplace(at, be(&sc[at])); put_real(&sc[at], v); }
    void move(const Edit& e)
    {
        const Object& x = objects.at((size_t)e.id); Place m, to; for (int i = 0; i < 12; i++) m[i] = x.place[i];
        const double a = e.v[3] * 3.14159265358979323846 / 180, c = cos(a), s = sin(a);
        for (int r = 0; r < 9; r += 3) { to[r] = m[r] * c - m[r + 1] * s; to[r + 1] = m[r] * s + m[r + 1] * c; to[r + 2] = m[r + 2]; }
        for (int i = 0; i < 3; i++) to[9 + i] = m[9 + i] + e.v[i];
        double q[4]; quaternion(to, q);
        for (uint32_t b : x.bodies) {
            const Place old = body(b); for (int r = 0; r < 4; r++) for (int i = 0; i < 3; i++) put_real(&col[b + 0xF0 + 16 * r + 4 * i], to[3 * r + i]);
            for (uint32_t w : { 0x130u, 0x140u }) { uint8_t* p = &col[b + w]; const Three n = point(to, back(old, { real(p), real(p + 4), real(p + 8) })); for (int i = 0; i < 3; i++) put_real(p + 4 * i, n[i]); }
            for (uint32_t w : { 0x150u, 0x160u }) for (int i = 0; i < 4; i++) put_real(&col[b + w + 4 * i], q[i]); }
        std::set<uint32_t> own; std::map<uint32_t, int> over; std::vector<std::pair<Three, double>> moved;
        for (uint32_t o : x.nodes) { for (int i = 0; i < 12; i++) set(o + 8 + 4 * i, to[i]); for (auto [t, p] : parents[o]) if (t == 0x10) own.insert(p); for (auto& p : above(o)) over.insert(p); }
        auto ball = [&](uint32_t b) { return Three{ real(&sc[b + 0x10]), real(&sc[b + 0x14]), real(&sc[b + 0x18]) }; };
        for (uint32_t b : own) { const Three n = point(to, back(m, ball(b))); for (int i = 0; i < 3; i++) set(b + 0x10 + 4 * i, n[i]); moved.push_back({ n, real(&sc[b + 0x1C]) }); }
        for (auto [b, t] : over) if (t == 1) for (int i = 0; i < sc[b + 1]; i++) {      /* drawn by the distance from the middle of its old group: from as far as before, but round the new place */
            const uint32_t v = b + 0x18 + (uint32_t)word(b + 0x18) + 16 * i; if (v + 16 > end) break; const uint32_t child = v + 12 + (uint32_t)word(v + 12); if (!over.count(child) && !own.count(child) && std::find(x.nodes.begin(), x.nodes.end(), child) == x.nodes.end()) continue;
            const float was = far0.emplace(v, real(&sc[v + 4])).first->second; const double dx = real(&sc[b + 8]) - to[9], dy = real(&sc[b + 12]) - to[10], dz = real(&sc[b + 16]) - to[11];
            set(v + 4, std::max((double)real(&sc[v + 4]), was + sqrt(dx * dx + dy * dy + dz * dz))); }
        for (auto [b, t] : over) {      /* what holds it must still hold it */
            if (t != 0x10 || own.count(b)) continue; const Three p = ball(b); double need = 0;
            for (auto& [n, r] : moved) need = std::max(need, sqrt((p[0] - n[0]) * (p[0] - n[0]) + (p[1] - n[1]) * (p[1] - n[1]) + (p[2] - n[2]) * (p[2] - n[2])) + r);
            if (need > real(&sc[b + 0x1C])) set(b + 0x1C, need * 1.0001); }
    }
};
Bytes whole(const std::string& p) { File f = open(p, "rb"); Bytes b; uint8_t t[65536]; for (size_t n; (n = fread(t, 1, sizeof t, f.get())) > 0;) { b.insert(b.end(), t, t + n); if (b.size() > 4u << 20) bad(p + ": too large"); } return b; }
std::string level(const std::string& usrdir, const std::string& map) { return usrdir + "/levels/" + map + ".psarc"; }
std::vector<Point> points(const std::string& p)
{
    const Bytes b = whole(p); std::vector<Point> v; for (size_t o = 0; o + 64 <= b.size(); o += 64) { Point q; for (int i = 0; i < 3; i++) q.at[i] = real(&b[o + 4 * i]); q.type = b[o + 18]; for (int i = 0; i < 5; i++) { const uint32_t to = be(&b[o + 32 + 2 * i], 2); q.next[i] = i < b[o + 30] && 64ull * to + 64 <= b.size() ? to : (uint32_t)(o / 64); } v.push_back(q); } return v;
}
}      // namespace

bool parse(int kind, const std::string& value, std::vector<Edit>& to)
{
    if (value.size() > LONGEST) return false;
    const int most = kind == START ? 3 : 4; std::vector<Edit> got; std::set<int> ids; const char* p = value.c_str();
    while (*p) {
        Edit e{ kind, 0, {} }; char* q; if (*p < '0' || *p > '9') return false; const long id = strtol(p, &q, 10); if (id > 9999 || !ids.insert((int)id).second) return false; e.id = (int)id;
        for (int i = 0; i < most; i++) { if (*q != ':') return false; p = q + 1; if (!strchr("-0123456789", *p) || !*p) return false; char* n; e.v[i] = strtod(p, &n); if (n == p || !(fabs(e.v[i]) <= 20000) || (size_t)(n - p) != strspn(p, "-.0123456789")) return false; q = n; }
        if (kind == PICKUP && (e.v[3] != floor(e.v[3]) || e.v[3] < 0 || e.v[3] > 17)) return false;
        got.push_back(e); if (*q == ',' && q[1]) p = q + 1; else if (*q) return false; else break; }
    to.insert(to.end(), got.begin(), got.end()); return true;
}
std::string text(int kind, const std::vector<Edit>& all)
{
    std::string o; for (const Edit& e : all) if (e.kind == kind) { o += (o.empty() ? "" : ",") + std::to_string(e.id);
        for (int i = 0; i < (kind == START ? 3 : 4); i++) { char b[32]; snprintf(b, sizeof b, "%.2f", e.v[i]); std::string n = b; while (n.back() == '0') n.pop_back(); if (n.back() == '.') n.pop_back(); o += ":" + (n == "-0" ? "0" : n); } }
    return o;
}
Info info(const std::string& usrdir, const std::string& map)
{
    Info i; { Level l(level(usrdir, map)); i.objects = std::move(l.objects); } i.pickups = points(usrdir + "/pts/" + map + ".pkp"); i.ways = points(usrdir + "/pts/" + map + ".pts"); return i;
}
std::vector<uint8_t> member(const std::string& usrdir, const std::string& map, const char* ending)
{
    const Archive a(level(usrdir, map)); const size_t e = strlen(ending); for (auto& x : a.names) if (x.size() >= e && !_stricmp(x.c_str() + x.size() - e, ending)) return a.read(a.member(ending)); return {};
}
void make_level(const std::string& usrdir, const std::string& map, const std::vector<Edit>& all, const std::string& out)
{
    Level l(level(usrdir, map));
    for (const Edit& e : all) if (e.kind == MOVE) { if (e.id < 0 || (size_t)e.id >= l.objects.size()) bad("the map has no object " + std::to_string(e.id)); l.move(e); }
    l.ar.write(out, { { l.n_hkx, std::move(l.col) }, { l.n_ngp, std::move(l.sc) } });
}
struct Live::In { Level l; std::map<uint32_t, uint32_t> was; In(const std::string& p) : l(p) { l.was = &was; } };
Live::Live(const std::string& usrdir, const std::string& map) : in(new In(level(usrdir, map))) {}
Live::~Live() = default;
const std::vector<Object>& Live::objects() const { return in->l.objects; }
uint32_t Live::size() const { return in->l.end; }
uint32_t Live::word(uint32_t at) const { return be(&in->l.sc[at]); }
std::vector<Word> Live::set(const std::vector<Edit>& all)
{
    Level& l = in->l; std::map<uint32_t, uint32_t> before, own; own.swap(in->was); for (auto [at, v] : own) { before[at] = be(&l.sc[at]); put(&l.sc[at], v, 4); }
    std::set<uint32_t> far; for (auto& [at, v] : l.far0) far.insert(at + 4); l.far0.clear();
    for (const Edit& e : all) if (e.kind == MOVE && e.id >= 0 && (size_t)e.id < l.objects.size()) l.move(e);
    for (auto& [at, v] : l.far0) far.insert(at + 4);
    for (auto [at, v] : in->was) before.emplace(at, v);
    std::vector<Word> out; for (auto [at, v] : before) if (const uint32_t now = be(&l.sc[at]); now != v) out.push_back({ at, now, far.count(at) != 0 }); return out;
}
void make_points(const std::string& usrdir, const std::string& map, int kind, const std::vector<Edit>& all, const std::string& out)
{
    Bytes b = whole(usrdir + "/pts/" + map + (kind == PICKUP ? ".pkp" : ".pts"));
    for (const Edit& e : all) if (e.kind == kind) {
        const size_t o = 64ull * (size_t)e.id; if (e.id < 0 || o + 64 > b.size() || (kind == START && !b[o + 18])) bad("the map has no " + std::string(KEYS[kind]) + " " + std::to_string(e.id));
        for (int i = 0; i < 3; i++) put_real(&b[o + 4 * i], e.v[i]); if (kind == PICKUP) b[o + 18] = (uint8_t)e.v[3]; }
    const std::string part = out + ".part"; { File f = open(part, "wb"); if (fwrite(b.data(), 1, b.size(), f.get()) != b.size() || fflush(f.get())) bad("no room for the changed map"); } fs::rename(part, out);
}
}      // namespace arena_map
