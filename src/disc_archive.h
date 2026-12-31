/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The disc's archives (.psarc), read by many threads at once; only the blocks that are looked at are unpacked. For the shaders
 * (game_shaders.cpp) and the HD textures (tools/hd). The format is written down in game_shaders.cpp. */
#ifndef DISC_ARCHIVE_H
#define DISC_ARCHIVE_H
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <optional>
#include <span>
#include <stdint.h>
#include <string>
#include <string.h>
#include <unordered_map>
#include <vector>
extern "C" int tm_inflate(uint8_t* out, uint32_t out_cap, const uint8_t* src, uint32_t src_len);

namespace {
constexpr uint32_t kBlock = 0x10000, kRow = 30, kHead = 32;
using Bytes = std::vector<uint8_t>;

template <int N> uint64_t big(const uint8_t* at)      /* N bytes, the highest first */
{
    uint64_t v = 0;
    for (int i = 0; i < N; i++) v = v << 8 | at[i];
    return v;
}

/* ---- an archive, open for all threads at once ---- */
struct Counted { std::atomic<uint64_t> bytes{0}; std::atomic<uint32_t> blocks{0}; };
class Archive {
public:
    struct Row { uint32_t block; uint64_t size, place; };

    Archive(std::string path, Counted& counted) : path_(std::move(path)), counted_(counted) {}
    Archive(const Archive&) = delete;
    ~Archive() { if (file_ != INVALID_HANDLE_VALUE) CloseHandle(file_); }
    const std::string& path() const { return path_; }

    bool open()
    {
        file_ = CreateFileA(path_.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_RANDOM_ACCESS, nullptr);
        LARGE_INTEGER whole; std::array<uint8_t, kHead> head;
        if (file_ == INVALID_HANDLE_VALUE || !GetFileSizeEx(file_, &whole)) return false;
        size_ = (uint64_t)whole.QuadPart;
        if (!read(0, head) || memcmp(head.data(), "PSAR", 4) || big<4>(&head[16]) != kRow || big<4>(&head[24]) != kBlock) return false;
        const uint64_t tables = big<4>(&head[12]); files_ = (uint32_t)big<4>(&head[20]);
        if (tables > std::min<uint64_t>(size_, 64u << 20) || !files_ || kHead + (uint64_t)files_ * kRow > tables) return false;
        tables_.resize((size_t)(tables - kHead));
        return read(kHead, tables_);
    }
    uint32_t files() const { return files_; }
    uint64_t blocks() const { return (tables_.size() - (size_t)files_ * kRow) / 2; }
    uint32_t packed(uint64_t block) const { return (uint32_t)big<2>(&tables_[(size_t)files_ * kRow + (size_t)block * 2]); }
    Row row(uint32_t file) const { const uint8_t* r = &tables_[(size_t)file * kRow]; return { (uint32_t)big<4>(r + 16), big<5>(r + 20), big<5>(r + 25) }; }

    /* one block of `size` bytes, which lies at `place` and is number `block` of the archive */
    bool unpack(uint64_t block, uint64_t place, std::span<uint8_t> out) const
    {
        const bool done = fill(packed(block), place, out);
        if (done) counted_.blocks++;
        return done;
    }

private:
    bool fill(uint32_t packed_size, uint64_t place, std::span<uint8_t> out) const
    {
        if (!packed_size) return read(place, out);
        thread_local std::array<uint8_t, kBlock> raw; const std::span<uint8_t> in(raw.data(), packed_size);
        if (!read(place, in)) return false;
        if (in[0] == 0x78) return tm_inflate(out.data(), (uint32_t)out.size(), in.data(), packed_size) == (int)out.size();
        if (packed_size < out.size()) return false;          /* packing did not make it smaller: it lies there as it is */
        memcpy(out.data(), in.data(), out.size());
        return true;
    }
    bool read(uint64_t place, std::span<uint8_t> to) const
    {
        if (place > size_ || to.size() > size_ - place) return false;
        OVERLAPPED where = {}; where.Offset = (DWORD)place; where.OffsetHigh = (DWORD)(place >> 32); DWORD got = 0;
        counted_.bytes += to.size();
        return ReadFile(file_, to.data(), (DWORD)to.size(), &got, &where) && got == to.size();
    }
    std::string path_; Counted& counted_; HANDLE file_ = INVALID_HANDLE_VALUE; uint64_t size_ = 0; Bytes tables_; uint32_t files_ = 0;
};

/* ---- a file of an archive: its bytes are copied out, and the blocks they came from kept until it is done with ---- */
class Packed {
public:
    Packed(const Archive& archive, uint32_t file) : archive_(archive), row_(archive.row(file))
    {
        const uint64_t blocks = (row_.size + kBlock - 1) / kBlock;
        if (row_.size > 1u << 30 || row_.block > archive.blocks() || blocks > archive.blocks() - row_.block) { row_.size = 0; broken_ = true; return; }
        places_.reserve((size_t)blocks);
        for (uint64_t b = 0, at = row_.place; b < blocks; b++) {
            places_.push_back(at);
            const uint32_t n = archive.packed(row_.block + b); at += n ? n : kBlock;
        }
    }
    uint64_t size() const { return row_.size; }
    bool broken() const { return broken_; }

    bool copy(uint64_t from, std::span<uint8_t> to)
    {
        if (from > row_.size || to.size() > row_.size - from) return false;
        for (size_t done = 0; done < to.size();) {
            const uint64_t at = from + done; const size_t skip = (size_t)(at % kBlock);
            const Bytes* const block = get(at / kBlock); if (!block) return false;
            const size_t n = std::min(to.size() - done, block->size() - skip);
            memcpy(to.data() + done, block->data() + skip, n); done += n;
        }
        return true;
    }
    template <size_t N> std::optional<std::array<uint8_t, N>> look(uint64_t from)
    {
        std::array<uint8_t, N> a; return copy(from, a) ? std::optional(a) : std::nullopt;
    }
    std::optional<uint64_t> link(uint64_t from)              /* where the link at `from` leads */
    {
        const auto raw = look<4>(from); const int32_t far_ = raw ? (int32_t)big<4>(raw->data()) : 0;
        return far_ ? std::optional(from + (int64_t)far_) : std::nullopt;
    }

private:
    const Bytes* get(uint64_t block)
    {
        const auto known = blocks_.find(block); if (known != blocks_.end()) return &known->second;
        Bytes fresh((size_t)std::min<uint64_t>(kBlock, row_.size - block * kBlock));
        if (!archive_.unpack(row_.block + block, places_[(size_t)block], fresh)) { broken_ = true; return nullptr; }
        return &blocks_.emplace(block, std::move(fresh)).first->second;
    }
    const Archive& archive_; Archive::Row row_; bool broken_ = false; std::vector<uint64_t> places_; std::unordered_map<uint64_t, Bytes> blocks_;
};
}
#endif
