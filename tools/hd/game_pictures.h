/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Every texture the game can draw, looked up in the player's own files, and what each is for.
 *
 * Nothing is copied out: a texture is kept as the place where it lies (archive, file, offset) and read again when its turn comes.
 * What the files look like, as read off them (numbers big endian):
 *
 *   model (.ngp)   beside it .vram (for the graphics card), .dram (full size of what is streamed in), .ptb, .ptr
 *   texture        24 bytes in the model, the PS3's own record: 0 u8 format, 1 u8 levels, 2 u8 dimensions, 3 u8 cube, 4 u32 order of the
 *                  colours, 8 u16 width, 10 u16 height, 12 u16 depth, 14 u8 0 = card, 1 = the model itself, 16 u32 row, 20 u32 offset
 *   .ptb           "nptb", 12 u32 rows, from 16 rows of 48: record of the half size, record of the full size, 0, 0, bytes of the top level, bytes of
 *                  the others, offset of the top level in the .dram. In play the two parts lie one behind the other, and so they are named here.
 *   .ptr           4 u32 how many words of the model lead into globals/texshare.stt, 8, 12, 16 u32 words of other lists before it, from 24 the lists
 *   materials      16 link to { u16, u16 materials, link, links to them }; a material { u16 which of 7 passes, 0, links to these }; a pass { link,
 *                  14 u16 where its data is, from 16 rows of 8: u16, u8 0 = a picture, u8 0 = in this pass, u16 place in the data }; a picture's data
 *                  { link to its texture, 0, u32 how it is read: 0x00F00000 = as a colour, else as numbers }
 */
#pragma once
#include "../../src/disc_archive.h"
#include <algorithm>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <stdio.h>
#include <thread>

/* ---- names ---- */
struct Key {
    uint64_t name = 0; uint16_t w = 0, h = 0;
    auto operator<=>(const Key&) const = default;
    std::string text() const { char b[48]; snprintf(b, sizeof b, "%016llX_%ux%u", (unsigned long long)name, w, h); return b; }
    int side() const { return std::max(w, h); }
    int64_t texels() const { return (int64_t)w * h; }
    static std::optional<Key> of(const std::string& s)
    {
        Key k; unsigned long long n; unsigned w, h; int end = 0;
        if (s.size() < 20 || sscanf(s.c_str(), "%16llx_%ux%u%n", &n, &w, &h, &end) != 3 || w > 4096 || h > 4096 || !w || !h || (s[end] && s[end] != '.')) return std::nullopt;
        k.name = n; k.w = (uint16_t)w; k.h = (uint16_t)h; return k;
    }
};
/* As the renderer names what it is about to draw (hd_name in rsx_hd.h). The bytes may lie in two parts. */
inline uint64_t name_of(std::span<const uint8_t> b)
{
    uint64_t name = 1469598103934665603ull;
    const auto on = [&](const uint8_t* at, size_t n) {
        for (; n >= 8; at += 8, n -= 8) { uint64_t step; memcpy(&step, at, 8); name = (name ^ step) * 1099511628211ull; }
        while (n--) name = (name ^ *at++) * 1099511628211ull;
    };
    if (b.size() <= 2u << 20) on(b.data(), b.size());
    else {
        for (size_t kib = 0; kib < b.size() >> 10; kib++) on(&b[(kib << 10) + kib * 200 % 960], 64);
        on(&b[b.size() - 64], 64);
    }
    return name;
}

/* ---- one texture ---- */
enum class Pack : uint8_t { dxt1 = 0x86, dxt3 = 0x87, dxt5 = 0x88 };
inline int block_bytes(Pack p) { return p == Pack::dxt1 ? 8 : 16; }
inline size_t level_bytes(Pack p, int w, int h) { return (size_t)((w + 3) / 4) * ((h + 3) / 4) * block_bytes(p); }

struct Place { uint32_t file = 0, row = 0; uint64_t from = 0; };         /* file: of Pictures::files; row 0: not in an archive */
struct Picture {
    Key key; Pack pack = Pack::dxt1; Place place;
    char use = 'U';                     /* C a colour, N numbers beside a colour (most are normal maps), M numbers alone, U no material has it: HUD, menus */
    int times = 2; bool close = false;  /* as wide in the pack; of a car or a driver */
    std::vector<Key> with;              /* C: the numbers it is drawn with, N: the colours; the most frequent first */
};

struct Pictures {
    std::vector<std::string> files; std::vector<Picture> all; std::map<Key, Key> half;       /* half -> the full one whose picture it gets */
    std::vector<std::string> unreadable;
};

class Finder {
public:
    using Say = std::function<void(int done, int of)>;
    Finder(std::string game, int most, std::function<bool(const std::string&)> wanted) : game_(std::move(game)), most_(most), wanted_(std::move(wanted)) {}

    Pictures find(int threads, const Say& say)
    {
        namespace fs = std::filesystem; Pictures out; struct Job { uint64_t bytes; std::string path, name; bool archive; }; std::vector<Job> jobs;
        for (const auto& e : fs::recursive_directory_iterator(fs::u8path(game_))) {
            if (!e.is_regular_file()) continue;
            std::string ext = lower(e.path().extension().u8string()), rel = lower(fs::relative(e.path(), fs::u8path(game_)).u8string()); std::replace(rel.begin(), rel.end(), '\\', '/');
            const bool archive = ext == ".psarc"; if (!archive && ext != ".rtt" && ext != ".dds") continue;
            if (wanted_ && (!archive || !wanted_(rel))) continue;
            const auto u = e.path().u8string(); jobs.push_back({ e.file_size(), std::string(u.begin(), u.end()), rel, archive });
        }
        std::sort(jobs.begin(), jobs.end(), [](const Job& a, const Job& b) { return a.bytes != b.bytes ? a.bytes > b.bytes : a.name < b.name; });      /* the longest first, or one thread ends long after the others */
        for (const auto& j : jobs) out.files.push_back(j.path);
        { FILE* f = fopen((game_ + "/globals/texshare.stt").c_str(), "rb"); if (f) { uint8_t b[65536]; for (size_t n; (n = fread(b, 1, sizeof b, f)) > 0;) shared_.insert(shared_.end(), b, b + n); fclose(f); shared_file_ = (uint32_t)out.files.size(); out.files.push_back(game_ + "/globals/texshare.stt"); } }

        std::vector<Found> found(jobs.size()); std::atomic<size_t> next{0}; std::mutex gate; int done = 0; std::vector<std::thread> crew;
        for (int t = 0; t < std::max(1, threads); t++) crew.emplace_back([&] {
            for (size_t i; (i = next++) < jobs.size();) {
                Found& f = found[i]; f.close = near_by(jobs[i].name);
                f.whole = jobs[i].archive ? archive(jobs[i].path, (uint32_t)i, f) : loose(jobs[i].path, jobs[i].name, (uint32_t)i, f);
                std::lock_guard hold(gate); if (say) say(++done, (int)jobs.size());
            } });
        for (auto& t : crew) t.join();
        for (size_t i = 0; i < jobs.size(); i++) if (!found[i].whole) out.unreadable.push_back(jobs[i].name);
        settle(found, out); return out;
    }

private:
    struct Material { std::vector<std::pair<Key, bool>> pictures; };      /* read as a colour? */
    struct Found { std::map<Key, std::pair<Pack, Place>> pictures; std::vector<Material> materials; std::map<Key, Key> half; bool close = false, whole = true; };
    struct Record {
        Pack pack; bool cube, card; int levels, w, h; uint32_t row, offset; bool linear;
        uint64_t bytes() const         /* all levels, as the renderer counts them */
        {
            uint64_t n = 0; const int lv = linear ? 1 : std::min(levels ? levels : 1, 14);
            for (int m = 0, a = w, b = h; m < lv; m++, a = std::max(1, a / 2), b = std::max(1, b / 2)) { n += level_bytes(pack, a, b); if (a == 1 && b == 1) break; }
            return n;
        }
    };

    static std::string lower(const std::u8string& s) { std::string r(s.begin(), s.end()); for (char& c : r) if (c >= 'A' && c <= 'Z') c += 32; return r; }
    static bool power_of_two(int v) { return v > 0 && v <= 4096 && !(v & (v - 1)); }
    static bool near_by(const std::string& name)      /* cars and people stand right before the camera */
    {
        const size_t end = name.find_last_of('/'); if (end == name.npos) return false;
        const size_t start = name.find_last_of('/', end - 1); const std::string dir = name.substr(start == name.npos ? 0 : start + 1, end - (start == name.npos ? 0 : start + 1));
        return dir == "cars" || dir == "rcars" || dir == "chars";
    }
    static uint32_t word(std::span<const uint8_t> b, size_t at) { return at + 4 <= b.size() ? (uint32_t)big<4>(&b[at]) : 0; }
    static uint32_t half_word(std::span<const uint8_t> b, size_t at) { return at + 2 <= b.size() ? (uint32_t)big<2>(&b[at]) : 0; }
    static size_t link(std::span<const uint8_t> b, size_t at) { const int32_t v = (int32_t)word(b, at); const int64_t to = (int64_t)at + v; return v && to > 0 && to + 24 <= (int64_t)b.size() ? (size_t)to : 0; }

    static std::optional<Record> record(std::span<const uint8_t> b, size_t at)
    {
        if (at + 24 > b.size()) return std::nullopt;
        const uint8_t* p = &b[at]; const uint8_t kind = p[0] & 0x9F;
        if (p[2] != 2 || kind < 0x86 || kind > 0x88) return std::nullopt;
        Record r{ (Pack)kind, p[3] == 1, p[14] == 0, p[1], (int)big<2>(p + 8), (int)big<2>(p + 10), (uint32_t)big<4>(p + 16), (uint32_t)big<4>(p + 20), (p[0] & 0x20) != 0 };
        return power_of_two(r.w) && power_of_two(r.h) ? std::optional(r) : std::nullopt;
    }
    static bool strict(const uint8_t* p)              /* looked for among all other bytes, so every field has to fit */
    { return p[1] >= 1 && p[1] <= 13 && p[3] <= 1 && big<2>(p + 12) <= 1 && p[14] <= 1 && p[15] == 0; }

    bool archive(const std::string& path, uint32_t file, Found& f) const
    {
        Counted counted; Archive a(path, counted); if (!a.open()) return false;
        Packed list(a, 0); std::string names((size_t)list.size(), '\0'); if (!list.copy(0, { (uint8_t*)names.data(), names.size() })) return false;
        std::map<std::string, std::map<std::string, uint32_t>> models;                      /* name without its ending -> ending -> row */
        for (size_t at = 0, row = 1; row < a.files() && at <= names.size(); row++) {
            size_t end = names.find('\n', at); if (end == names.npos) end = names.size();
            std::string n = names.substr(at, end - at); at = end + 1; while (!n.empty() && n.back() == '\r') n.pop_back();
            const size_t dot = n.find_last_of('.'); if (dot == n.npos) continue;
            std::string ext = n.substr(dot + 1); for (char& c : ext) c |= 32;
            if (ext == "ngp" || ext == "vram" || ext == "dram" || ext == "ptb" || ext == "ptr") models[n.substr(0, dot)][ext] = (uint32_t)row;
        }
        bool whole = true;
        for (const auto& [stem, parts] : models) {
            if (!parts.count("ngp")) continue;
            const auto get = [&](const char* ext) { Bytes b; if (const auto p = parts.find(ext); p != parts.end()) { Packed m(a, p->second); b.resize((size_t)m.size()); if (m.broken() || !m.copy(0, b)) { b.clear(); whole = false; } } return b; };
            const auto row = [&](const char* ext) { const auto p = parts.find(ext); return p == parts.end() ? 0u : p->second; };
            model({ get("ngp"), get("vram"), get("dram"), get("ptb"), get("ptr") }, file, { row("ngp"), row("vram"), row("dram") }, parts.count("dram") != 0, f);
        }
        return whole;
    }

    void model(const std::array<Bytes, 5>& part, uint32_t file, const std::array<uint32_t, 3>& rows, bool has_dram, Found& f) const
    {
        const auto& [ngp, vram, dram_, ptb, ptr] = part; const Bytes& dram = has_dram ? dram_ : ngp; std::map<size_t, Key> named;
        const auto keep = [&](const Record& r, uint64_t name, Place p) { const Key k{ name, (uint16_t)r.w, (uint16_t)r.h }; f.pictures.try_emplace(k, r.pack, p); return k; };

        /* what is streamed in lies there twice: half as large for far away, and in full; the full one gets a picture and lends it to the other */
        std::set<std::array<uint32_t, 3>> halves; Bytes both;
        if (ptb.size() >= 16 && !memcmp(ptb.data(), "nptb", 4))
            for (uint64_t i = 0, n = word(ptb, 12); i < n && 16 + 48 * (i + 1) <= ptb.size(); i++) {
                const size_t at = (size_t)(16 + 48 * i); const uint32_t small_ = word(ptb, at), large = word(ptb, at + 4), top = word(ptb, at + 16), rest = word(ptb, at + 20), from = word(ptb, at + 24);
                const auto r = record(ngp, large); if (!r || small_ + 24ull > ngp.size()) continue;
                const uint32_t low = word(ngp, small_ + 20);
                if (r->cube || r->w < 64 || r->h < 64 || r->bytes() != (uint64_t)top + rest || (uint64_t)from + top > dram.size() || (uint64_t)low + rest > vram.size()) continue;
                both.assign(dram.begin() + from, dram.begin() + from + top); both.insert(both.end(), vram.begin() + low, vram.begin() + low + rest);
                const Key full = keep(*r, name_of(both), { file, has_dram ? rows[2] : rows[0], from });
                const Key little{ name_of({ vram.data() + low, rest }), (uint16_t)half_word(ngp, small_ + 8), (uint16_t)half_word(ngp, small_ + 10) };
                named[small_] = named[large] = f.half[little] = full; halves.insert({ little.w, little.h, low });
            }

        std::set<size_t> shared;                                                      /* words that lead into the file all models have together */
        if (ptr.size() >= 24) { const uint64_t n = word(ptr, 4), before = (uint64_t)word(ptr, 8) + word(ptr, 12) + word(ptr, 16), at = 24 + 4 * before; if (at + 4 * n <= ptr.size()) for (uint64_t i = 0; i < n; i++) shared.insert(word(ptr, (size_t)(at + 4 * i))); }

        for (size_t at = 0; at + 24 < ngp.size(); at += 4) {
            if (ngp[at + 2] != 2 || !strict(&ngp[at])) continue;
            const auto r = record(ngp, at); if (!r || r->cube || r->w < 64 || r->h < 64 || named.count(at)) continue;
            if (r->card && halves.count({ (uint32_t)r->w, (uint32_t)r->h, r->offset })) continue;
            const bool lent = shared.count(at + 20) != 0; if (!lent && !r->offset) continue;     /* 0: its place is not filled in, nothing draws with it */
            const Bytes& in = lent ? shared_ : r->card ? vram : ngp; const uint64_t n = r->bytes(); if (r->offset + n > in.size()) continue;
            named[at] = keep(*r, name_of({ &in[r->offset], (size_t)n }), lent ? Place{ shared_file_, 0, r->offset } : Place{ file, r->card ? rows[1] : rows[0], r->offset });
        }
        materials(ngp, named, f);
    }

    static void materials(std::span<const uint8_t> b, const std::map<size_t, Key>& named, Found& f)
    {
        const size_t table = b.size() > 64 ? link(b, 16) : 0; if (!table) return;
        for (uint32_t i = 0, n = half_word(b, table + 2); i < n; i++) {
            const size_t m = link(b, table + 8 + 4 * i); if (!m) continue;
            size_t pass = 0; for (const int k : { 3, 0, 4 }) if (!pass && half_word(b, m) >> k & 1) pass = link(b, m + 4 + 4 * k);      /* the one that draws it in a match */
            if (!pass) continue;
            Material out; const size_t data = pass + half_word(b, pass + 14);
            for (size_t row = pass + 16; row < data && row + 8 <= b.size(); row += 8) {
                if (b[row + 2] || b[row + 3]) continue;
                const size_t at = data + half_word(b, row + 4), to = at + 12 <= b.size() ? link(b, at) : 0; const auto k = to ? named.find(to) : named.end();
                if (k != named.end()) out.pictures.push_back({ k->second, (word(b, at + 8) & 0x00F00000) != 0 });
            }
            if (!out.pictures.empty()) f.materials.push_back(std::move(out));
        }
    }

    /* A texture in a file of its own: the game's .rtt (its head has the texture's format at 4, width and height at 8, levels at 14) or a .dds; 128 bytes of head. */
    bool loose(const std::string& path, const std::string& name, uint32_t file, Found& f) const
    {
        Bytes b; { FILE* in = fopen(path.c_str(), "rb"); if (!in) return false; fseek(in, 0, SEEK_END); const long n = ftell(in); fseek(in, 0, SEEK_SET); b.resize(n > 0 ? n : 0); const bool ok = fread(b.data(), 1, b.size(), in) == b.size(); fclose(in); if (!ok) return false; }
        if (b.size() < 128) return true;
        Record r{}; const auto little = [&](size_t at) { uint32_t v; memcpy(&v, &b[at], 4); return v; };
        if (name.ends_with(".rtt")) {
            const uint8_t kind = (0x80 | b[4]) & 0x9F; if (b[15] != 2 || big<2>(&b[12]) > 1 || kind < 0x86 || kind > 0x88) return true;
            r = { (Pack)kind, false, true, b[14], (int)big<2>(&b[8]), (int)big<2>(&b[10]), 0, 0, (b[4] & 0x20) != 0 };
        } else {
            if (memcmp(b.data(), "DDS ", 4) || memcmp(&b[84], "DXT", 3) || (little(112) & 0x200) || (b[87] != '1' && b[87] != '3' && b[87] != '5')) return true;
            r = { b[87] == '1' ? Pack::dxt1 : b[87] == '3' ? Pack::dxt3 : Pack::dxt5, false, true, (int)std::clamp(little(28), 1u, 14u), (int)little(16), (int)little(12), 0, 0, false };
        }
        if (!power_of_two(r.w) || !power_of_two(r.h) || r.w < 64 || r.h < 64 || 128 + r.bytes() > b.size()) return true;
        const Key k{ name_of({ &b[128], (size_t)r.bytes() }), (uint16_t)r.w, (uint16_t)r.h }; f.pictures.try_emplace(k, r.pack, Place{ file, 0, 128 });
        /* skies, smoke, light, noise, tables: no drawings with outlines. They get only what lies between their texels, like a picture read as numbers. */
        const std::string base = name.substr(name.find_last_of('/') + 1); static const char* const soft[] = { "sky_", "cloud", "puff", "dust", "splash", "flash", "blast_edges", "headlight", "spectrum", "explo_", "depth", "noise", "videolines", "bump", "skid" };
        bool is_soft = false; for (const char* s : soft) is_soft |= base.find(s) != base.npos;
        for (size_t at = base.find("_nm"); at != base.npos; at = base.find("_nm", at + 1)) { const char c = at + 3 < base.size() ? base[at + 3] : ' '; is_soft |= !isalnum((unsigned char)c) && c != '_'; }
        if (is_soft) f.materials.push_back({ { { k, false } } });
        return true;
    }

    /* All archives together: which texture is what, with whom, and how large it gets. */
    void settle(const std::vector<Found>& found, Pictures& out) const
    {
        std::map<Key, std::pair<Pack, Place>> every; std::set<Key> close, colour;
        for (const auto& f : found) { for (const auto& [k, v] : f.pictures) every.try_emplace(k, v); for (const auto& [a, b] : f.half) out.half[a] = b; }
        const auto full = [&](Key k) { for (int i = 0; i < 4; i++) if (const auto h = out.half.find(k); h != out.half.end()) k = h->second; return k; };
        for (auto& [a, b] : out.half) b = full(a);
        for (const auto& f : found) {
            if (f.close) for (const auto& [k, v] : f.pictures) close.insert(full(k));
            for (const auto& m : f.materials) for (const auto& [k, is_colour] : m.pictures) if (is_colour) colour.insert(full(k));
        }
        std::map<Key, std::map<Key, int>> numbers, back;                                 /* numbers -> colours beside them, how often; and the other way */
        for (const auto& f : found) for (const auto& m : f.materials) {
            std::set<Key> c, n; for (const auto& [k, is_colour] : m.pictures) { const Key q = full(k); (colour.count(q) ? c : n).insert(q); }
            for (const Key& a : n) { auto& to = numbers[a]; for (const Key& b : c) { to[b]++; back[b][a]++; } }
        }
        const auto often = [](const std::map<Key, int>& of, size_t most) {
            std::vector<std::pair<Key, int>> v(of.begin(), of.end()); std::stable_sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
            std::vector<Key> r; for (size_t i = 0; i < v.size() && i < most; i++) r.push_back(v[i].first); return r; };
        for (const auto& [k, v] : every) {
            if (out.half.count(k)) continue;
            Picture p{ k, v.first, v.second }; p.close = close.count(k) != 0; const auto n = numbers.find(k);
            if (colour.count(k)) { p.use = 'C'; if (const auto b = back.find(k); b != back.end()) p.with = often(b->second, 6); }
            else if (n != numbers.end()) { p.use = n->second.empty() ? 'M' : 'N'; p.with = often(n->second, 8); }
            /* four times all of the levels' 512s would fill a card of 8 GB: only what is small, or close by */
            if ((p.use == 'C' || p.use == 'N') && most_ >= 4 && (k.side() <= 256 || (k.side() <= 512 && p.close))) p.times = 4;
            out.all.push_back(std::move(p));
        }
    }

    std::string game_; int most_; std::function<bool(const std::string&)> wanted_; Bytes shared_; uint32_t shared_file_ = 0;
};

/* The top level of a texture, out of the game's files. The archives stay open. */
class Reader {
public:
    explicit Reader(const Pictures& p) : pictures_(p), archives_(p.files.size()) {}
    Bytes read(const Picture& p)
    {
        Bytes b(level_bytes(p.pack, p.key.w, p.key.h)); const std::string& path = pictures_.files[p.place.file];
        if (!p.place.row) { FILE* f = fopen(path.c_str(), "rb"); const bool ok = f && !_fseeki64(f, (int64_t)p.place.from, SEEK_SET) && fread(b.data(), 1, b.size(), f) == b.size(); if (f) fclose(f); return ok ? b : Bytes(); }
        const Archive* a; { std::lock_guard hold(gate_); auto& at = archives_[p.place.file]; if (!at) { at = std::make_unique<Archive>(path, counted_); if (!at->open()) { at.reset(); return {}; } } a = at.get(); }
        Packed m(*a, p.place.row); return !m.broken() && m.copy(p.place.from, b) ? b : Bytes();
    }
private:
    const Pictures& pictures_; std::vector<std::unique_ptr<Archive>> archives_; std::mutex gate_; Counted counted_;
};
