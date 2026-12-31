/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/*
 * The game's shader programs, out of the player's own files, and TM_PREPARE: every shader made before play.
 *
 * The programs are in two places: the models (.ngp) inside the disc's archives (.psarc), and the game's program file.
 * The archives are 12 GB, the programs a few megabytes, so nothing is unpacked but the blocks that are looked at.
 * The formats, as they were read off the files (all numbers big endian):
 *
 *   archive   0 "PSAR"   12 u32 bytes of the head with its tables   16 u32 bytes of a file's row (30)   20 u32 files
 *             24 u32 bytes of a block (65536)   32 the rows, then a u16 for every block: its packed size, 0 = lies there unpacked
 *   row       16 u32 its first block   20 u40 its size   25 u40 where it lies.   File 0 names the others, a line each.
 *   model     16 link to { u16 pairs, 4 link to a table of links, one per pair }
 *   pair      10 u16 vertex program, 12 u16 pixel program: that far behind the pair, and 48 more
 *   program   "CGB\0"   8 u16 bytes of code   10 u8 0 vertex, 1 pixel   11 u8 3   32 the code
 *   A link counts from where it stands; 0 = there is none.
 *
 * The files may be damaged or changed: a number out of one is only used after it was held against the file's size.
 */
#ifdef _WIN32
#include "disc_archive.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <stdint.h>
#include <stdio.h>
#include <string>
#include <string.h>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>
#include "ps3emu/ps3types.h"
extern "C" {
#include "rsx_fp_decompiler.h"
#include "rsx_live_draw.h"
}

namespace {
constexpr uint64_t SEED = 1469598103934665603ull;
constexpr uint32_t kProgramHead = 32;

/* ---- the programs found: one for each kind and hash ---- */
class Programs {
public:
    using Key = std::pair<bool, uint64_t>;      /* pixel program?, hash */

    /* A pixel program carries numbers of its model, which its hash leaves out and the renderer does not take from here.
     * Which copy stays must not hang on the order of reading: the shortest, among those the first by its bytes. */
    void offer(Key key, Bytes&& code)
    {
        const auto [at, is_new] = all_.try_emplace(key);
        const auto rank = [](const Bytes& b) { return std::pair<size_t, const Bytes&>(b.size(), b); };
        if (is_new || rank(code) < rank(at->second)) at->second = std::move(code);
    }
    void take(Programs& other) { for (auto& [key, code] : other.all_) offer(key, std::move(code)); other.all_.clear(); }
    const std::map<Key, Bytes>& all() const { return all_; }

    /* What the head of a program says of its whole length; nothing: that is no program. */
    static std::optional<uint32_t> length(const uint8_t* head)
    {
        const uint32_t code = (uint32_t)big<2>(head + 8);
        const bool good = big<4>(head) == 0x43474200u && head[10] < 2 && head[11] == 3 && code && code % 16 == 0;
        return good ? std::optional(kProgramHead + code) : std::nullopt;
    }
    void add(std::span<const uint8_t> program)
    {
        const bool pixel = program[10] == 1; Bytes code(program.begin() + kProgramHead, program.end());
        if (!pixel)                              /* the renderer has vertex programs as words of this machine */
            for (size_t i = 0; i < code.size(); i += 4) { const uint32_t word = (uint32_t)big<4>(&code[i]); memcpy(&code[i], &word, 4); }
        const uint64_t hash = pixel ? rsx_fp_structural_hash(code.data(), (uint32_t)code.size(), SEED) : rsx_fp_hash_words(code.data(), (uint32_t)code.size(), SEED);
        if (hash) offer({ pixel, hash }, std::move(code));
    }

private:
    std::map<Key, Bytes> all_;
};

/* Every program of a model. false: a part of it could not be read. */
bool read_model(Packed& model, Programs& out)
{
    const auto top = model.link(16); const auto head = top ? model.look<2>(*top) : std::nullopt;
    const auto table = head ? model.link(*top + 4) : std::nullopt;
    if (!table) return !model.broken() && (!head || !big<2>(head->data()));      /* a model may have none */
    bool whole = true; Bytes program;
    for (uint64_t left = big<2>(head->data()), slot = *table; left; left--, slot += 4) {
        const auto pair = model.link(slot); const auto places = pair ? model.look<4>(*pair + 10) : std::nullopt;
        if (!places) { whole = false; continue; }
        for (const int which : { 0, 2 }) {
            const uint64_t at = *pair + 48 + big<2>(places->data() + which);
            const auto start = model.look<kProgramHead>(at); const auto length = start ? Programs::length(start->data()) : std::nullopt;
            if (length) program.resize(*length);
            if (length && model.copy(at, program)) out.add(program); else whole = false;
        }
    }
    return whole && !model.broken();
}

/* The game's program file has them somewhere among its data: whatever looks like the head of one and fits. */
bool read_program_file(const char* path, Programs& out)
{
    std::ifstream in(path, std::ios::binary | std::ios::ate); const std::streamoff size = in ? (std::streamoff)in.tellg() : 0;
    if (size <= 0 || size >= 1 << 28) return false;
    std::string all((size_t)size, '\0'); in.seekg(0);
    if (!in.read(all.data(), size)) return false;
    using namespace std::string_view_literals; bool any = false;
    for (size_t at = all.find("CGB\0"sv); at != all.npos && all.size() - at >= kProgramHead; at = all.find("CGB\0"sv, at + 4)) {
        const uint8_t* const p = (const uint8_t*)all.data() + at; const auto length = Programs::length(p);
        if (length && *length <= all.size() - at) { out.add({ p, *length }); any = true; }
    }
    return any;
}

/* ---- the whole reading: first the archives' lists of files, then the models, both shared among some threads ---- */
class Reading {
public:
    Counted counted; Programs programs; std::vector<std::unique_ptr<Archive>> archives;

    void look_for_archives(const std::filesystem::path& top)
    {
        std::error_code no; using Walk = std::filesystem::recursive_directory_iterator;
        for (Walk it(top, std::filesystem::directory_options::follow_directory_symlink | std::filesystem::directory_options::skip_permission_denied, no), end; !no && it != end; it.increment(no)) {
            if (it.depth() >= 8) it.disable_recursion_pending();
            std::error_code odd; if (it->is_directory(odd) || _wcsicmp(it->path().extension().c_str(), L".psarc")) continue;
            archives.push_back(std::make_unique<Archive>(it->path().string(), counted));
        }
    }
    template <class Tell> void run(Tell&& tell)
    {
        std::vector<std::vector<uint32_t>> models(archives.size());
        share(archives.size(), [&](size_t i, Programs&) { if (!list_models(*archives[i], models[i])) complain(*archives[i], "cannot be read, or is not an archive of the game"); }, [](size_t) {});
        struct Job { uint32_t archive, file; }; std::vector<Job> jobs;
        for (uint32_t a = 0; a < models.size(); a++) for (const uint32_t file : models[a]) jobs.push_back({ a, file });
        share(jobs.size(), [&](size_t i, Programs& mine) {
            const Archive& archive = *archives[jobs[i].archive]; Packed model(archive, jobs[i].file);
            if (!read_model(model, mine)) complain(archive, "a part is damaged");
        }, [&](size_t done) { tell((double)done / (double)jobs.size()); });
    }
    void complain(const std::string& file, const char* what)
    {
        std::lock_guard<std::mutex> one(mutex_);
        if (std::find(bad_.begin(), bad_.end(), file) != bad_.end()) return;
        bad_.push_back(file);
        if (bad_.size() <= 12) fprintf(stderr, "[gamefiles] %s: %s\n", file.c_str(), what);
    }
    bool complete() const { return bad_.empty(); }

private:
    void complain(const Archive& a, const char* what) { complain(a.path(), what); }

    static bool list_models(Archive& archive, std::vector<uint32_t>& out)
    {
        if (!archive.open()) return false;
        Packed list(archive, 0); std::string names((size_t)list.size(), '\0');
        if (!list.size() || !list.copy(0, { (uint8_t*)names.data(), names.size() })) return false;
        uint32_t file = 1;
        for (size_t from = 0; from < names.size() && file < archive.files(); file++) {
            const size_t end = std::min(names.find('\n', from), names.size());
            if (end - from > 4 && !_strnicmp(&names[end - 4], ".ngp", 4)) out.push_back(file);
            from = end + 1;
        }
        return true;
    }
    /* work(i, own programs) for every i below n; meanwhile this thread tells how many are done. */
    template <class Work, class Tell> void share(size_t n, Work&& work, Tell&& tell)
    {
        std::atomic<size_t> next{0}, done{0}; const unsigned most = std::clamp(std::thread::hardware_concurrency(), 1u, THREADS);
        const auto worker = [&] {
            Programs mine; SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);      /* everything else waits for these */
            for (size_t i; (i = next++) < n; done++)
                try { work(i, mine); } catch (const std::exception& e) { complain("a file of the game", e.what()); }
            std::lock_guard<std::mutex> one(mutex_); programs.take(mine);
        };
        std::vector<std::jthread> threads;
        try { while (threads.size() < std::min<size_t>(most, n)) threads.emplace_back(worker); }
        catch (const std::system_error&) { if (threads.empty()) worker(); }
        for (size_t seen; (seen = done) < n; Sleep(10)) tell(seen);
    }
    static constexpr unsigned THREADS = 8;
    std::mutex mutex_; std::vector<std::string> bad_;
};

/* Every program of the files below `root` and of the program file `eboot`. tell: 0..1 of the reading. Nothing: none could be read. */
template <class Tell> std::optional<Programs> read_programs(const char* root, const char* eboot, Tell&& tell)
{
    const auto begun = std::chrono::steady_clock::now(); Reading r; const std::filesystem::path top = root && *root ? root : ".";
    for (const char* const part : { "PS3_GAME", "game" }) r.look_for_archives(top / part);
    if (r.archives.empty()) { fprintf(stderr, "[gamefiles] no archives of the game below %s\n", top.string().c_str()); return std::nullopt; }
    r.run(tell);
    if (!eboot || !read_program_file(eboot, r.programs)) r.complain(eboot ? eboot : "the game's program", "holds no shader programs");
    fprintf(stderr, "[gamefiles] %zu programs in %zu archives and the game's program: %.1f MB read, %u blocks unpacked, %.2f s%s\n", r.programs.all().size(), r.archives.size(),
            (double)r.counted.bytes / 1e6, (unsigned)r.counted.blocks, std::chrono::duration<double>(std::chrono::steady_clock::now() - begun).count(),
            r.complete() ? "" : "; not everything could be read");
    if (r.programs.all().empty()) return std::nullopt;
    return std::move(r.programs);
}
}

/* TM_PREPARE=1: no window and no game. Reads the programs, makes every shader and pipeline of the list
 * (data/shaders.spl, inside the exe; TM_SHADER_LIST=<file> = another one) and ends. TM_PREPARE=check: only looks whether that is done.
 * On stdout, for the launcher: "prepare <phase> <done> <all>", at last "prepared ready|stale|never|failed".
 * Result: 0 ready, 1 stale, 2 never, 3 failed. */
int tm_prepare(const char* root, const char* eboot, bool only_check)
{
    static const auto end = [](int r) { static const char* const w[] = { "ready", "stale", "never", "failed" }; printf("prepared %s\n", w[r]); fflush(stdout); return r; };
    static const auto say = [](void*, const char* phase, u32 done, u32 all) { printf("prepare %s %u %u\n", phase, done, all); fflush(stdout); };
    std::vector<uint8_t> file; const void* list = nullptr; u32 size = 0;
    if (const char* path = getenv("TM_SHADER_LIST")) {
        if (FILE* f = fopen(path, "rb")) { uint8_t b[65536]; for (size_t n; (n = fread(b, 1, sizeof b, f)) != 0;) file.insert(file.end(), b, b + n); fclose(f); }
        list = file.data(); size = (u32)file.size();
    } else if (HRSRC r = FindResourceA(nullptr, "SHADER_LIST", MAKEINTRESOURCEA(10))) {      /* 10 = RCDATA */
        list = LockResource(LoadResource(nullptr, r)); size = SizeofResource(nullptr, r);
    }
    std::optional<Programs> read; std::vector<rsx_prepare_program> programs;      /* vertex programs last, each kind by its hash */
    if (!only_check) try {
        read = read_programs(root, eboot, [](double part) { say(nullptr, "programs", (u32)(part * 1000), 1000); });
        if (!read) return end(3);
        for (const bool pixel : { true, false })
            for (const auto& [key, code] : read->all())
                if (key.first == pixel) programs.push_back({ key.second, code.data(), (u32)code.size(), !pixel });
    } catch (const std::exception& e) { fprintf(stderr, "[gamefiles] %s\n", e.what()); return end(3); }      /* no memory */
    const int r = rsx_live_draw_prepare(programs.data(), (u32)programs.size(), list, size, only_check, say, nullptr);
    return end(r < 0 ? 3 : r);
}
#else
int tm_prepare(const char*, const char*, bool) { return 3; }
#endif
