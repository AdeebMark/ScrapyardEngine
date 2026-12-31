/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
#include "rsx_moves.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <immintrin.h>

namespace moves {
/* ---- matrices ---- */
bool turned_round(const Matrix& of, Matrix& to)
{
    /* by the six 2 x 2 parts of the upper two rows and the six of the lower two */
    const auto& a = of.at; double u[6], l[6]; static const int c[6][2] = { { 0, 1 }, { 0, 2 }, { 0, 3 }, { 1, 2 }, { 1, 3 }, { 2, 3 } };
    for (int i = 0; i < 6; i++) { const int p = c[i][0], q = c[i][1]; u[i] = a[0][p] * a[1][q] - a[0][q] * a[1][p]; l[i] = a[2][p] * a[3][q] - a[2][q] * a[3][p]; }
    const double whole = u[0] * l[5] - u[1] * l[4] + u[2] * l[3] + u[3] * l[2] - u[4] * l[1] + u[5] * l[0];
    if (!(std::fabs(whole) > 1e-60)) return false;
    const double k = 1.0 / whole; Matrix r;
    for (int row = 0; row < 2; row++) {      /* the two upper rows go with the lower parts, and the other way round */
        const double *x = a[1 - row], *y = a[3 - row]; const double s = row ? -k : k;
        r.at[0][row] = s * (x[1] * l[5] - x[2] * l[4] + x[3] * l[3]); r.at[1][row] = -s * (x[0] * l[5] - x[2] * l[2] + x[3] * l[1]);
        r.at[2][row] = s * (x[0] * l[4] - x[1] * l[2] + x[3] * l[0]); r.at[3][row] = -s * (x[0] * l[3] - x[1] * l[1] + x[2] * l[0]);
        r.at[0][2 + row] = s * (y[1] * u[5] - y[2] * u[4] + y[3] * u[3]); r.at[1][2 + row] = -s * (y[0] * u[5] - y[2] * u[2] + y[3] * u[1]);
        r.at[2][2 + row] = s * (y[0] * u[4] - y[1] * u[2] + y[3] * u[0]); r.at[3][2 + row] = -s * (y[0] * u[3] - y[1] * u[1] + y[2] * u[0]);
    }
    to = r; return true;
}
Matrix after(const Matrix& first, const Matrix& then)
{
    Matrix r; __m256d row[4]; for (int i = 0; i < 4; i++) row[i] = _mm256_loadu_pd(then.at[i]);
    for (int i = 0; i < 4; i++) {
        __m256d sum = _mm256_mul_pd(_mm256_broadcast_sd(&first.at[i][0]), row[0]);
        for (int j = 1; j < 4; j++) sum = _mm256_add_pd(sum, _mm256_mul_pd(_mm256_broadcast_sd(&first.at[i][j]), row[j]));
        _mm256_storeu_pd(r.at[i], sum);
    }
    return r;
}
static Matrix wide(const float way[4][3])
{
    Matrix r; for (int i = 0; i < 4; i++) { for (int j = 0; j < 3; j++) r.at[i][j] = way[i][j]; r.at[i][3] = i == 3; } return r;
}

/* ---- what the title says ----
 * Each of its four tables: the picture's number, how many players, then for each player a camera, where its part of the picture is, and whether
 * it jumped; behind that the way of every number. */
enum : uint32_t { kTable = 0x2D70, kUsualPlace = 0x01912290 /* BCES01400 */, kCamera = 0x20, kShown = 0x140, kFov = 0x328, kNearest = 0x330, kFarthest = 0x334, kPart = 0xD20, kJumped = 0xD60, kWays = 0xD70 };
static uint32_t whole(const uint8_t* p) { uint32_t v; memcpy(&v, p, 4); return _byteswap_ulong(v); }
static float number(const uint8_t* p) { const uint32_t v = whole(p); float f; memcpy(&f, &v, 4); return f; }

static bool looks_right(const uint8_t* t, uint32_t frame)
{
    const uint8_t* c = t + kCamera; const float fov = number(c + kFov);
    return frame - whole(t) <= 4 && whole(t + 4) - 1 <= 3 && fov > 5 && fov < 170 && number(c + kNearest) > 0 && number(c + kNearest) < number(c + kFarthest);
}
Table::Answer Table::read(const uint8_t* memory, uint32_t frame, const Moves& drawn, Scene& to)
{
    if (!place_ && frame > 8) {              /* another edition of the title has them a little beside */
        for (uint32_t off = 0; off <= 0x2000 && !place_; off += 16)
            for (const uint32_t at : { kUsualPlace + off, kUsualPlace - off }) {
                int good = 0; while (good < 4 && looks_right(memory + at + good * kTable, frame)) good++;
                if (good == 4) { place_ = at; fprintf(stderr, "[upscale] the title's cameras are at 0x%08X\n", at); break; }
            }
    }
    if (!place_) return none;
    /* The title is often a picture further than the number says. Most of the world is drawn with the camera's matrix as it is: the table that has it is the one. */
    int which = 4; for (int i = 0; i < 4 && which == 4; i++) {
        const uint8_t* t = memory + place_ + i * kTable; float m[16]; for (int j = 0; j < 16; j++) m[j] = number(t + kCamera + kShown + j * 4);
        if (looks_right(t, frame + 1) && drawn.drawn_with(m)) { which = i; frame = whole(t); }
    }
    if (which == 4) for (which = 0; which < 4 && whole(memory + place_ + which * kTable) != frame;) which++;
    if (which == 4) return none;
    alignas(16) uint8_t t[kTable]; const uint8_t* from = memory + place_ + which * kTable; memcpy(t, from, sizeof t);
    if (whole(from) != frame) return torn;
    const int views = (int)whole(t + 4); if (views < 1 || views > 4) return torn;

    const uint8_t* c = t + kCamera; to.frame = frame; to.views = views; to.cut = t[kJumped] != 0;
    for (int i = 0; i < 16; i++) { const float f = number(c + kShown + i * 4); if (!(std::fabs(f) < 1e9f)) return torn; to.shown.at[i / 4][i % 4] = f; }
    if (!turned_round(to.shown, to.back)) return torn;
    float* const part[4] = { &to.x, &to.y, &to.w, &to.h }; for (int i = 0; i < 4; i++) *part[i] = (float)(whole(t + kPart + i * 4) & 0x7FFFFF);      /* written as 2^23 + n */
    if (to.w < 16 || to.h < 16 || to.x + to.w > 1280 || to.y + to.h > 704) return torn;
    to.fov = number(c + kFov); to.nearest = number(c + kNearest); to.farthest = number(c + kFarthest);
    /* The eye is what every depth on the middle of the screen starts from; the directions are the ones x, y and w grow in. */
    for (int i = 0; i < 3; i++) to.eye[i] = (float)(to.back.at[2][i] / to.back.at[2][3]);
    for (int d = 0; d < 3; d++) { const int column = d < 2 ? d : 3; double s = 0; for (int i = 0; i < 3; i++) s += to.shown.at[i][column] * to.shown.at[i][column]; s = 1 / std::sqrt(s); for (int i = 0; i < 3; i++) to.look[d][i] = (float)(to.shown.at[i][column] * s); }

    to.highest = 1; to.any = false;
    for (int n = 0; n < kNumbers; n++) {
        static const float still[4][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 }, { 0, 0, 0 } }; float (*w)[3] = to.way[n]; bool good = n > 1;      /* 1 is what the title does not blur, not a thing */
        for (int i = 0; i < 12; i++) { w[i / 3][i % 3] = number(t + kWays + n * 64 + (i / 3) * 16 + (i % 3) * 4); good = good && std::fabs(w[i / 3][i % 3]) < 1e6f; }      /* a free one can hold anything */
        if (!good) memcpy(w, still, sizeof still);
        to.goes[n] = memcmp(w, still, sizeof still) != 0; if (to.goes[n]) { to.any = true; to.highest = n; }
    }
    return here;
}
bool Scene::stands_like(const Scene& before) const { return any && before.frame && goes == before.goes && !memcmp(way, before.way, sizeof way); }

/* ---- the things without a number ----
 * When a thing is drawn it is not known yet where the camera is in this picture, so nor whether the thing goes its own way. The kind it
 * is of (same shape, same program, same object of the title) tells: did one of that kind go its own way lately, or is one of it new? Then
 * all of that kind get a number in the next picture, those with the same matrix the same one. */
enum { kMostDraws = 4096, kSlots = 8192, kMostKinds = 3000, kRemember = 60, kSpare = 16 /* above the title's highest: it may take some more */, kNewOnes = 24, kNobody = 0xFFFF };
struct Draw { float m[4][4]; float place[3], step[3]; uint16_t kind; uint8_t number, mine; bool alone; };
struct Kind {
    uint64_t name = 0; uint32_t alone_until = 0; float far = 0; bool wants = false;
    struct { uint32_t picture = 0; int at = 0, n = 0; } in[2];
};
struct Picture { uint32_t id = 0; bool whole = false; std::vector<Draw> draws; std::vector<uint16_t> kinds, by_kind; };

struct Moves::Inside {
    Picture pic[2]; int now = 0; uint32_t count = 0;
    std::vector<Kind> kinds; std::vector<uint16_t> slots = std::vector<uint16_t>(kSlots, kNobody);
    std::array<bool, kNumbers> titles{}; int highest = 1, roof = 1, coming = 1, hold = 0;
    int next = kNumbers - 1, lowest = kNumbers, unnumbered = 0; uint16_t first[kNumbers]; std::array<uint8_t, 512> shared{};
    /* for end */
    __m128 follow[kNumbers][4]; std::vector<int> partner; std::vector<std::array<float, 3>> from;
    struct Pair { float d; int a, b; }; std::vector<Pair> pairs;

    uint32_t slot_of(uint64_t name) const { uint32_t i = (uint32_t)(name >> 40) % kSlots; while (slots[i] != kNobody && kinds[slots[i]].name != name) i = (i + 1) % kSlots; return i; }
    void tidy()                              /* what has not been seen for a while goes */
    {
        std::vector<uint16_t> to(kinds.size(), kNobody); std::vector<Kind> left; const Picture& last = pic[now ^ 1];
        for (size_t i = 0; i < kinds.size(); i++) if (kinds[i].in[now ^ 1].picture == last.id || kinds[i].alone_until > count) { to[i] = (uint16_t)left.size(); left.push_back(kinds[i]); }
        kinds.swap(left); std::fill(slots.begin(), slots.end(), (uint16_t)kNobody); for (size_t i = 0; i < kinds.size(); i++) slots[slot_of(kinds[i].name)] = (uint16_t)i;
        for (Draw& d : pic[now ^ 1].draws) d.kind = to[d.kind];
        for (uint16_t& k : pic[now ^ 1].kinds) k = to[k];
    }
    static uint32_t mix(const float m[4][4]) { uint64_t h = 0; for (int i = 0; i < 8; i++) { uint64_t w; memcpy(&w, (const char*)m + i * 8, 8); h = _mm_crc32_u64(h, w); } return (uint32_t)h; }
    void pair_up(const Kind& k, const Scene& s, bool stopped, float reach);
    void plan(std::vector<std::pair<float, uint16_t>>& wanting);
};
Moves::Moves() : in_(std::make_unique<Inside>()) {}
Moves::~Moves() = default;
void Moves::forget() { in_->pic[0].whole = in_->pic[1].whole = false; }

void Moves::begin()
{
    Inside& s = *in_; if (s.pic[s.now].whole) s.now ^= 1;      /* one that never came to its end is drawn over */
    if (s.kinds.size() > kMostKinds) s.tidy();
    Picture& p = s.pic[s.now]; p.id = ++s.count; p.whole = false; p.draws.clear(); p.kinds.clear();
    s.next = kNumbers - 1; s.lowest = s.roof + kSpare + 1; s.unnumbered = 0; s.shared.fill(0); s.titles.fill(false); s.highest = 1;
}
void Moves::title_draws(uint32_t n) { n %= kNumbers; in_->titles[n] = true; in_->highest = std::max(in_->highest, (int)n); }

uint32_t Moves::thing(uint64_t shape, uint32_t number, const uint32_t matrix[16])
{
    Inside& s = *in_; Picture& p = s.pic[s.now]; if (p.draws.size() >= kMostDraws) return number;
    const uint64_t name = (shape + number * 0x9E3779B97F4A7C15ull) * 0xD6E8FEB86659FD93ull; const uint32_t slot = s.slot_of(name);
    if (s.slots[slot] == kNobody) { if (s.kinds.size() >= kSlots * 3 / 4) return number; s.slots[slot] = (uint16_t)s.kinds.size(); s.kinds.emplace_back().name = name; }
    const uint16_t at = s.slots[slot]; Kind& k = s.kinds[at]; auto& here = k.in[s.now];
    if (here.picture != p.id) { here = { p.id, 0, 0 }; p.kinds.push_back(at); }
    here.n++;
    Draw& d = p.draws.emplace_back(); memcpy(d.m, matrix, sizeof d.m); d.kind = at; d.number = (uint8_t)number; d.mine = 0; d.alone = false;
    if (!k.wants) return number;
    for (uint32_t i = Inside::mix(d.m);; i++) {
        uint8_t& who = s.shared[i % s.shared.size()];
        if (!who) { if (s.next < s.lowest) { s.unnumbered++; return number; } who = (uint8_t)s.next--; s.first[who] = (uint16_t)(p.draws.size() - 1); }
        else { const Draw& o = p.draws[s.first[who]]; if (o.number != number || memcmp(o.m, d.m, sizeof d.m)) continue; }
        return d.mine = who;
    }
}
bool Moves::drawn_with(const float m[16]) const { for (const Draw& d : in_->pic[in_->now].draws) if (d.number < 2 && !memcmp(d.m, m, sizeof d.m)) return true; return false; }
int Moves::stands_for(uint32_t n) const { const Inside& s = *in_; return (int)n > s.next && n < kNumbers && !s.titles[n] ? s.pic[s.now].draws[s.first[n]].number : -1; }

static float apart(const float* a, const float* b) { float sum = 0; for (int axis = 0; axis < 3; axis++) sum += (a[axis] - b[axis]) * (a[axis] - b[axis]); return sum; }

/* Which one of the last picture is which one of this: partner[] for those of one kind, in the order they were drawn. */
void Moves::Inside::pair_up(const Kind& k, const Scene& s, bool stopped, float reach)
{
    const auto &a = k.in[now], &b = k.in[now ^ 1]; const Picture &here = pic[now], &there = pic[now ^ 1]; const int n = a.n, m = there.whole && b.picture == there.id ? b.n : 0;
    const uint16_t *A = &here.by_kind[a.at], *B = m ? &there.by_kind[b.at] : nullptr; partner.assign(n, -1); from.resize(n); if (!m) return;
    const int number = here.draws[A[0]].number; const float (*w)[3] = !stopped && s.goes[number] ? s.way[number] : nullptr;
    static thread_local std::vector<char> taken; taken.assign(m, 0); int open = 0;
    /* Nearly all have gone along with their object, and are drawn in the same order. */
    for (int i = 0, at = 0; i < n; i++) {
        const float* p = here.draws[A[i]].place; auto& f = from[i];
        for (int j = 0; j < 3; j++) f[j] = w ? p[0] * w[0][j] + p[1] * w[1][j] + p[2] * w[2][j] + w[3][j] : p[j];
        for (int look = 0; look < 4 && at + look < m; look++) if (!taken[at + look] && apart(f.data(), there.draws[B[at + look]].place) < 0.0025f) { partner[i] = at + look; taken[at + look] = 1; at += look + 1; break; }
        open += partner[i] < 0;
    }
    if (!open) return;
    /* The rest: of all pairs that can be, the closest first; one that went its own way may also have gone on as before. */
    pairs.clear(); int tried = 0;
    for (int i = 0; i < n; i++) if (partner[i] < 0 && tried++ < 200) {
        const float* p = here.draws[A[i]].place; int left = 0;
        for (int j = 0; j < m && left < 200; j++) if (!taken[j]) {
            const Draw& e = there.draws[B[j]]; float d = apart(from[i].data(), e.place); left++;
            if (e.alone) { const float on[3] = { e.place[0] + e.step[0], e.place[1] + e.step[1], e.place[2] + e.step[2] }; d = std::min(d, apart(p, on)); }
            if (d < reach * reach) pairs.push_back({ d, i, j });
        }
    }
    std::sort(pairs.begin(), pairs.end(), [](const Pair& x, const Pair& y) { return x.d < y.d; });
    for (const Pair& q : pairs) if (partner[q.a] < 0 && !taken[q.b]) { partner[q.a] = q.b; taken[q.b] = 1; }
}

/* A wheel at speed, a spinning shot: nothing on it can be followed from one picture to the next, and its light stays where it is. So it only goes where its
 * middle went. to: the way in the world. */
struct Axis { double x = 0, y = 0, z = 0; double with(const Axis& o) const { return x * o.x + y * o.y + z * o.z; } };
static Axis through(const double* row, int n, const Matrix& m) { Axis a; for (int i = 0; i < n; i++) { a.x += row[i] * m.at[i][0]; a.y += row[i] * m.at[i][1]; a.z += row[i] * m.at[i][2]; } return a; }
static bool spins(const Draw& a, const Draw& e, const Scene& s, const Matrix& back_then, const Matrix* object, Matrix& to)
{
    double turn = 0;
    for (int i = 0; i < 3; i++) {
        const double here[4] = { a.m[i][0], a.m[i][1], a.m[i][2], a.m[i][3] }, there[4] = { e.m[i][0], e.m[i][1], e.m[i][2], e.m[i][3] };
        const Axis was = through(there, 4, back_then); Axis is = through(here, 4, s.back); if (object) is = through(&is.x, 3, *object);
        const double both = is.with(is) * was.with(was); if (!(both > 0)) return false;
        turn += is.with(was) / std::sqrt(both);
    }
    if (turn > 1 + 2 * 0.97) return false;          /* the three together are 1 + 2 cos: 14 degrees */
    if (object) to = *object; else to = Matrix{ { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, 0, 1 } } };
    for (int j = 0; j < 3; j++) to.at[3][j] = e.place[j] - (a.place[0] * to.at[0][j] + a.place[1] * to.at[1][j] + a.place[2] * to.at[2][j]);
    return true;
}
/* Who gets a number in the next picture, if there are too few: something new first (most likely a shot), then what goes furthest in the picture. */
void Moves::Inside::plan(std::vector<std::pair<float, uint16_t>>& wanting)
{
    const Picture& p = pic[now]; const int room = kNumbers - 1 - (roof + kSpare); size_t all = 0; for (const auto& w : wanting) all += kinds[w.second].in[now].n;
    if ((int)all <= room) return;
    std::sort(wanting.begin(), wanting.end(), [](const auto& x, const auto& y) { return x.first > y.first; });
    std::vector<uint32_t> seen, these; int used = 0, fresh = 0;
    for (const auto& [far, at] : wanting) {
        Kind& k = kinds[at]; these.clear();
        for (int i = 0; i < k.in[now].n && (int)these.size() <= room; i++) { const uint32_t h = mix(p.draws[p.by_kind[k.in[now].at + i]].m); if (std::find(seen.begin(), seen.end(), h) == seen.end() && std::find(these.begin(), these.end(), h) == these.end()) these.push_back(h); }
        const int n = (int)these.size(); const bool is_new = far >= 1e9f; if (used + n > room || (is_new && fresh + n > kNewOnes)) { k.wants = false; continue; }
        used += n; if (is_new) fresh += n; seen.insert(seen.end(), these.begin(), these.end());
    }
}

void Moves::end(const Scene& s, const Matrix& last, bool stopped, float seconds, float points_w, float points_h, Result& to)
{
    Inside& in = *in_; Picture& p = in.pic[in.now]; const Picture& then = in.pic[in.now ^ 1]; to.drawn = (int)p.draws.size(); to.alone = 0; to.unnumbered = in.unnumbered; to.given = kNumbers - 1 - in.next;
    /* the title's own numbers: the camera's way, and with it the object's */
    const Matrix camera = after(s.back, last); Matrix way[kNumbers]; enum : uint8_t { open, goes_along, settled }; uint8_t state[kNumbers] = {};
    for (int n = 0; n < kNumbers; n++) {
        way[n] = s.goes[n] && !stopped ? after(after(s.back, wide(s.way[n])), last) : camera;
        for (int i = 0; i < 4; i++) in.follow[n][i] = _mm256_cvtpd_ps(_mm256_loadu_pd(way[n].at[i]));
    }
    for (Draw& d : p.draws) {                /* where they are in the world */
        const __m256d x = _mm256_cvtps_pd(_mm_loadu_ps(d.m[3])); __m256d r = _mm256_mul_pd(_mm256_permute4x64_pd(x, 0x00), _mm256_loadu_pd(s.back.at[0]));
        r = _mm256_add_pd(r, _mm256_mul_pd(_mm256_permute4x64_pd(x, 0x55), _mm256_loadu_pd(s.back.at[1]))); r = _mm256_add_pd(r, _mm256_mul_pd(_mm256_permute4x64_pd(x, 0xAA), _mm256_loadu_pd(s.back.at[2])));
        r = _mm256_add_pd(r, _mm256_mul_pd(_mm256_permute4x64_pd(x, 0xFF), _mm256_loadu_pd(s.back.at[3]))); double q[4]; _mm256_storeu_pd(q, r); for (int j = 0; j < 3; j++) d.place[j] = (float)(q[j] / q[3]);
    }
    p.by_kind.resize(p.draws.size()); { int at = 0; for (const uint16_t k : p.kinds) { auto& h = in.kinds[k].in[in.now]; h.at = at; at += h.n; h.n = 0; } }
    for (size_t i = 0; i < p.draws.size(); i++) { auto& h = in.kinds[p.draws[i].kind].in[in.now]; p.by_kind[h.at + h.n++] = (uint16_t)i; }

    Matrix back_then; const bool can_back = turned_round(last, back_then); std::vector<std::pair<float, uint16_t>> wanting; const float reach = std::min(3.0f + 900.0f * seconds, 40.0f);
    for (const uint16_t at : p.kinds) {
        Kind& k = in.kinds[at]; const auto& h = k.in[in.now]; in.pair_up(k, s, stopped, reach); bool is_new = false; k.far *= 0.9f;
        for (int i = 0; i < h.n; i++) {
            Draw& d = p.draws[p.by_kind[h.at + i]]; const Draw* e = in.partner[i] < 0 ? nullptr : &then.draws[then.by_kind[k.in[in.now ^ 1].at + in.partner[i]]]; float off = 0;
            if (e) {
                /* How far beside it lands if it goes along with its object: its middle, and points a foot and a half from it. */
                const float w = std::max(e->m[3][3], 1.0f), sx = std::clamp(e->m[3][0] / w, -2.0f, 2.0f), sy = std::clamp(e->m[3][1] / w, -2.0f, 2.0f); const __m128* f = in.follow[d.number]; float most = 0, middle = 0;
                for (int r = 0; r < 4; r++) {
                    const __m128 m = _mm_loadu_ps(d.m[r]); __m128 q = _mm_mul_ps(_mm_shuffle_ps(m, m, 0x00), f[0]); q = _mm_add_ps(q, _mm_mul_ps(_mm_shuffle_ps(m, m, 0x55), f[1])); q = _mm_add_ps(q, _mm_mul_ps(_mm_shuffle_ps(m, m, 0xAA), f[2]));
                    q = _mm_sub_ps(_mm_add_ps(q, _mm_mul_ps(_mm_shuffle_ps(m, m, 0xFF), f[3])), _mm_loadu_ps(e->m[r])); float v[4]; _mm_storeu_ps(v, q);
                    const float x = (v[0] - sx * v[3]) * points_w * 0.5f, y = (v[1] - sy * v[3]) * points_h * 0.5f, l = std::sqrt(x * x + y * y) / w; if (r < 3) most = std::max(most, l); else middle = l;
                }
                off = middle + 1.5f * most;
            } else is_new = true;
            if (off > 0.1f) { d.alone = true; for (int j = 0; j < 3; j++) d.step[j] = d.place[j] - e->place[j]; k.far = std::max(k.far, off); k.alone_until = in.count + kRemember; to.alone++; }
            if (!d.mine || state[d.mine] == settled || in.titles[d.mine] || s.goes[d.mine]) continue;      /* the title took that number in this very picture: its own */
            if (!d.alone) { if (!state[d.mine]) { way[d.mine] = way[d.number]; state[d.mine] = goes_along; } continue; }
            state[d.mine] = settled; Matrix now, old; for (int r = 0; r < 16; r++) { now.at[r / 4][r % 4] = d.m[r / 4][r % 4]; old.at[r / 4][r % 4] = e->m[r / 4][r % 4]; }
            const Matrix object = wide(s.way[d.number]); Matrix q;
            if (can_back && spins(d, *e, s, back_then, s.goes[d.number] && !stopped ? &object : nullptr, q)) way[d.mine] = after(after(s.back, q), last);
            else way[d.mine] = turned_round(now, q) ? after(q, old) : way[d.number];
        }
        k.wants = is_new || k.alone_until > in.count; if (k.wants) wanting.push_back({ is_new ? 1e9f : k.far, at });
    }
    /* the title's highest number of the last second or so */
    const int highest = std::max(in.highest, s.highest); if (highest >= in.roof || --in.hold < 0) { in.roof = highest >= in.roof ? highest : std::max(in.coming, highest); in.coming = 1; in.hold = 60; } else in.coming = std::max(in.coming, highest);
    in.plan(wanting); p.whole = true;

    /* What is left when nothing moves is 0, not a difference of two large numbers. Depth is 0 to 1 on the card and -1 to 1 with the title. */
    for (int n = 0; n < kNumbers; n++) {
        double d[4][4]; for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) d[i][j] = way[n].at[i][j] - (i == j);
        for (int j = 0; j < 4; j++) { to.px[n][0][j] = (float)d[0][j]; to.px[n][1][j] = (float)d[1][j]; to.px[n][2][j] = (float)(2 * d[2][j]); to.px[n][3][j] = (float)(d[3][j] - d[2][j]); }
    }
}
}
