/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* See lzms.h. The packet: 24 bytes (mark 0A 51 E5 C0, size of this head, a check byte, the method, sizes of the whole and of a block), then the blocks,
 * each behind its packed size; a block as long packed as unpacked is there as it is. In a block a range coder reads words from the front
 * (which kind of item comes) and Huffman codes read words from the back (what is in it); both learn as they go.
 * Tested against another program for the format with random blocks of many kinds and damaged ones: tools/dev/lzms_test.cpp. */
#include "lzms.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cstring>

namespace {
constexpr uint32_t BLOCK = 65536, MOST_BLOCK = 1u << 26; constexpr int LONGEST = 15, LENGTHS = 54, OFFSETS = 799;
uint32_t le16(const uint8_t* p) { return p[0] | p[1] << 8; }
uint32_t le32(const uint8_t* p) { return le16(p) | le16(p + 2) << 16; }
void put32(uint8_t* p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> 8 * i); }

/* Where the slots of offsets and lengths begin: so many steps of 1, of 2, of 4 ... */
struct Slots {
    std::array<uint32_t, OFFSETS + 1> off{}; std::array<uint32_t, LENGTHS + 1> len{};
    Slots()
    {
        const auto fill = [](auto& to, std::initializer_list<int> runs, uint32_t end) { size_t at = 0; uint32_t base = 0, step = 1; for (int n : runs) { while (n--) to[at++] = base += step; step <<= 1; } to[at] = end; };
        fill(off, { 9, 0, 9, 7, 10, 15, 15, 20, 20, 30, 33, 40, 42, 45, 60, 73, 80, 85, 95, 105, 6 }, 0x7FFFFFFF);
        fill(len, { 27, 4, 6, 4, 5, 2, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 1 }, 0x400108AB);
    }
};
const Slots& slots() { static const Slots s; return s; }

struct Range {
    const uint8_t *p, *e; uint32_t range = 0xFFFFFFFF, code;
    Range(const uint8_t* in, size_t n) : p(in + 4), e(in + n), code(le16(in) << 16 | le16(in + 2)) {}
    template <int STATES> struct Kind { uint32_t state = 0; struct { uint32_t zeros = 48; uint64_t last = 0x55555555; } p[STATES]; };
    template <int STATES> int bit(Kind<STATES>& k)
    {
        auto& c = k.p[k.state]; if (range <= 0xFFFF) { range <<= 16; code <<= 16; if (p < e) { code |= le16(p); p += 2; } }
        const uint32_t bound = (range >> 6) * std::clamp(c.zeros, 1u, 63u); const int b = code >= bound; if (b) { range -= bound; code -= bound; } else range = bound;
        c.zeros += (uint32_t)(c.last >> 63) - (uint32_t)b; c.last = c.last << 1 | (uint32_t)b; k.state = (k.state << 1 | (uint32_t)b) & (STATES - 1); return b;
    }
};
struct Bits {
    const uint8_t *b, *p; uint64_t have = 0; int n = 0;
    Bits(const uint8_t* in, size_t size) : b(in), p(in + size) {}
    void need(int k) { while (n < k) { uint32_t w = 0; if (p > b) { p -= 2; w = le16(p); } have |= (uint64_t)w << (48 - n); n += 16; } }
    uint32_t take(int k) { if (!k) return 0; need(k); const uint32_t v = (uint32_t)(have >> (64 - k)); have <<= k; n -= k; return v; }
};
struct Huffman {
    int syms, every, left = 0; std::vector<uint32_t> freq; std::vector<uint16_t> table;      /* of the next 15 bits: symbol << 4 | length */
    Huffman(int n, int again) : syms(n), every(again), freq((size_t)n, 1), table(1u << LONGEST) { build(); }
    void build()
    {
        left = every; if (syms < 2) { std::fill(table.begin(), table.end(), (uint16_t)1); return; }
        std::vector<std::pair<uint32_t, uint32_t>> s((size_t)syms); for (int i = 0; i < syms; i++) s[i] = { freq[i], (uint32_t)i }; std::sort(s.begin(), s.end());
        /* two rows, leaves and joined ones, both in order; of equal ones the leaf goes first */
        std::vector<uint32_t> sum, up((size_t)syms - 1); size_t leaf = 0, node = 0;
        while ((int)sum.size() < syms - 1) { uint32_t v = 0; for (int k = 0; k < 2; k++) if (leaf < s.size() && (node >= sum.size() || s[leaf].first <= sum[node])) v += s[leaf++].first; else { v += sum[node]; up[node++] = (uint32_t)sum.size(); } sum.push_back(v); }
        int count[LONGEST + 2] = {}; count[1] = 2; std::vector<int> deep(sum.size());
        for (int i = (int)sum.size() - 2; i >= 0; i--) { int d = deep[i] = deep[up[i]] + 1; if (d >= LONGEST) { d = LONGEST; do d--; while (!count[d]); } count[d]--; count[d + 1] += 2; }
        std::vector<uint8_t> len((size_t)syms); size_t at = 0; for (int l = LONGEST; l; l--) for (int k = count[l]; k; k--) len[s[at++].second] = (uint8_t)l;
        uint32_t t = 0; for (int l = 1; l <= LONGEST; l++) if (count[l]) for (int i = 0; i < syms; i++) if (len[i] == l) for (uint32_t k = 1u << (LONGEST - l); k && t < table.size(); k--) table[t++] = (uint16_t)(i << 4 | l);
    }
    uint32_t get(Bits& b)
    {
        b.need(LONGEST); const uint16_t t = table[b.have >> (64 - LONGEST)]; b.have <<= t & 15; b.n -= t & 15; const uint32_t s = t >> 4; freq[s]++;
        if (!--left) { build(); for (uint32_t& f : freq) f = (f >> 1) + 1; } return s;
    }
};
/* Calls and addresses in x86 code were made absolute before packing. */
void x86(uint8_t* d, int32_t size)
{
    if (size <= 17) return;
    std::vector<int32_t> used(65536, -65536); int32_t last = -1024;
    for (int32_t i = 1; i < size - 16;) {      /* the first byte is never looked at */
        const uint8_t* p = d + i; int n = 0, reach = 1023;
        switch (p[0]) {
        case 0x48: if ((p[1] == 0x8B && (p[2] == 0x05 || p[2] == 0x0D)) || (p[1] == 0x8D && (p[2] & 7) == 5)) n = 3; break;
        case 0x4C: if (p[1] == 0x8D && (p[2] & 7) == 5) n = 3; break;
        case 0xE8: n = 1; reach >>= 1; break;
        case 0xE9: i += 5; continue;
        case 0xF0: if (p[1] == 0x83 && p[2] == 0x05) n = 3; break;
        case 0xFF: if (p[1] == 0x15) n = 2; break;
        }
        if (!n) { i++; continue; }
        uint8_t* a = d + i + n; if (i - last <= reach) put32(a, le32(a) - (uint32_t)i);
        const uint16_t target = (uint16_t)((uint32_t)i + le16(a)); i += n + 3; if (i - used[target] <= 65535) last = i; used[target] = i; i++;
    }
}
bool block(const uint8_t* in, size_t n, uint8_t* out, uint32_t size)
{
    if (n < 4 || n & 1) return false;
    const Slots& S = slots(); int offs = 1; while (offs < OFFSETS && S.off[offs] <= size - 1) offs++;
    Range r(in, n); Bits b(in, n); Range::Kind<16> kind; Range::Kind<32> match; Range::Kind<64> lz, lz_rep[2], dl, dl_rep[2];
    Huffman literal(256, 1024), lz_off(offs, 1024), length(LENGTHS, 512), dl_off(offs, 1024), power(8, 512);
    uint32_t near[4] = { 1, 2, 3, 4 }; uint64_t dnear[4] = { 1, 2, 3, 4 }; int before = 0; uint32_t at = 0;
    const auto number = [&](Huffman& h, const auto& base) { const uint32_t s = h.get(b); return base[s] + b.take(std::bit_width(base[s + 1] - base[s]) - 1); };
    const auto shift = [](auto& q) { q[3] = q[2]; q[2] = q[1]; q[1] = q[0]; };
    while (at < size) {
        if (!r.bit(kind)) { out[at++] = (uint8_t)literal.get(b); before = 0; continue; }
        if (!r.bit(match)) {
            uint32_t o; if (!r.bit(lz)) { o = number(lz_off, S.off); shift(near); }
            else { const int k = !r.bit(lz_rep[0]) ? 0 : !r.bit(lz_rep[1]) ? 1 : 2, s = before == 1; o = near[k + s]; near[k + s] = near[k]; for (int j = k; j > 0; j--) near[j] = near[j - 1]; }
            near[0] = o; before = 1; const uint32_t l = number(length, S.len); if (l > size - at || o > at) return false;
            for (uint32_t i = 0; i < l; i++, at++) out[at] = out[at - o];
        } else {
            uint64_t v; if (!r.bit(dl)) { const uint64_t w = power.get(b); v = w << 32 | number(dl_off, S.off); shift(dnear); }
            else { const int k = !r.bit(dl_rep[0]) ? 0 : !r.bit(dl_rep[1]) ? 1 : 2, s = before == 2; v = dnear[k + s]; dnear[k + s] = dnear[k]; for (int j = k; j > 0; j--) dnear[j] = dnear[j - 1]; }
            dnear[0] = v; before = 2; const uint32_t l = number(length, S.len), w = (uint32_t)(v >> 32); const uint64_t span = 1ull << w, o = (v & 0xFFFFFFFF) << w; if (l > size - at || o + span > at) return false;
            for (uint32_t i = 0; i < l; i++, at++) out[at] = (uint8_t)(out[at - o] + out[at - span] - out[at - o - span]);
        }
    }
    x86(out, (int32_t)size); return true;
}
}

bool lzms_unpack(const uint8_t* in, size_t n, uint8_t* out, size_t size)
{
    if (n < 24 || le32(in) != 0xC0E5510A || in[4] != 24 || in[7] != 5 || le32(in + 8) != size || le32(in + 12)) return false;
    const uint32_t most = le32(in + 16); if (!most || most > MOST_BLOCK || le32(in + 20)) return false;
    size_t p = 24, at = 0;
    while (at < size) {
        if (n - p < 4) return false; const uint32_t k = le32(in + p), u = (uint32_t)std::min<size_t>(most, size - at); p += 4; if (!k || k > u || k > n - p) return false;
        if (k == u) memcpy(out + at, in + p, u); else if (!block(in + p, k, out + at, u)) return false; p += k; at += u;
    }
    return p == n;
}
std::vector<uint8_t> lzms_wrap(const uint8_t* in, size_t n)
{
    std::vector<uint8_t> o(24); const uint8_t head[8] = { 0x0A, 0x51, 0xE5, 0xC0, 24, 0, 0, 5 }; memcpy(o.data(), head, 8); put32(&o[8], (uint32_t)n); put32(&o[12], (uint32_t)((uint64_t)n >> 32)); put32(&o[16], BLOCK);
    uint32_t c = 0xFFFFFFFF; for (int i = 0; i < 24; i++) if (i != 6) { c ^= o[i]; for (int k = 0; k < 8; k++) c = c >> 1 ^ (c & 1 ? 0xEDB88320u : 0); } o[6] = (uint8_t)~c;
    for (size_t at = 0; at < n; at += BLOCK) { const size_t u = std::min<size_t>(BLOCK, n - at), p = o.size(); o.resize(p + 4 + u); put32(&o[p], (uint32_t)u); memcpy(&o[p + 4], in + at, u); }
    return o;
}
