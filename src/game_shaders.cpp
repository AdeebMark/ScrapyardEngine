/*
 * The game's shader programs, out of the player's own files, and TM_PREPARE: every shader made before play.
 *
 * The reader (everything down to tm_gamefiles_programs) is Calypso's tm_gamefiles.cpp, https://github.com/TheEvilMF/Calypso,
 * MIT, Copyright (c) 2026 Calypso contributors (docs/licenses/Calypso-MIT.txt); only the hashes are our renderer's.
 *
 * They lie in the model files (.ngp) inside the archives (.psarc) of the disc and in the game's program file, as Cg wrote them. Only the 64 KB blocks that hold a
 * table or a program are read and unpacked: about 20 MB of 12 GB.
 *   Archive (big endian): "PSAR", version, "zlib", u32 length of what comes before the data, u32 30, u32 entries, u32 65536; per entry 16 bytes hash, u32 first block,
 *            u40 size, u40 place; then u16 packed size (0 = not packed, 65536) of every block. Entry 0 is the list of the names, in the order of the others.
 *   Model:   +10 points to {u16 pairs, .., +4 points to pairs x pointer}; a pair: +A, +C u16 place of its vertex and fragment program, 30 behind that. A pointer is
 *            relative to where it stands; 0 = none.
 *   Program: "CGB", +8 u16 size, +A u8 1 = fragment, +B u8 3, code from +20.
 * No number in a file is trusted: places and sizes are checked against the file before anything is read or reserved, and what does not fit is left out.
 */
#ifdef _WIN32
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <mutex>
#include <new>
#include <stdint.h>
#include <stdio.h>
#include <string>
#include <string.h>
#include <system_error>
#include <thread>
#include <vector>
#include "ps3emu/ps3types.h"
extern "C" {
#include "rsx_fp_decompiler.h"
#include "rsx_live_draw.h"
}
extern "C" int tm_inflate(uint8_t* out, uint32_t out_cap, const uint8_t* src, uint32_t src_len);

namespace {
constexpr uint32_t BLOCK = 65536; constexpr uint64_t SEED = 1469598103934665603ull;
uint32_t b16(const uint8_t* p) { return (uint32_t)p[0] << 8 | p[1]; }
uint32_t b32(const uint8_t* p) { return b16(p) << 16 | b16(p + 2); }
uint64_t b40(const uint8_t* p) { return (uint64_t)p[0] << 32 | b32(p + 1); }

struct Program { uint64_t hash; int vertex; std::vector<uint8_t> code; };
struct Reader {
    std::mutex mx; std::vector<Program> found; std::vector<std::string> archives; std::atomic<uint32_t> next{0}, done{0}, bad{0}, blocks{0}; std::atomic<uint64_t> read{0};

    void say(const std::string& file, const char* what) { if (bad++ < 12) fprintf(stderr, "[gamefiles] %s: %s\n", file.c_str(), what); }
    /* The same program lies in many models; fragment programs differ in their numbers, which the renderer does not take from here: the first in order of size and bytes stays. */
    void keep(int vertex, const uint8_t* code, uint32_t size)
    {
        std::vector<uint8_t> c(code, code + size); if (vertex) for (uint32_t i = 0; i + 4 <= size; i += 4) { const uint32_t v = b32(code + i); memcpy(&c[i], &v, 4); }
        const uint64_t h = vertex ? rsx_fp_hash_words(c.data(), size, SEED) : rsx_fp_structural_hash(c.data(), size, SEED);
        if (!h) return;
        std::lock_guard<std::mutex> l(mx); auto at = std::lower_bound(found.begin(), found.end(), h, [&](const Program& p, uint64_t v) { return p.vertex != vertex ? p.vertex > vertex : p.hash < v; });
        if (at == found.end() || at->hash != h || at->vertex != vertex) found.insert(at, Program{ h, vertex, std::move(c) });
        else if (c.size() != at->code.size() ? c.size() < at->code.size() : c < at->code) at->code = std::move(c);
    }
    bool cg(const uint8_t* p, uint64_t n)      /* a program at p, n bytes behind it */
    {
        if (n < 0x20 || memcmp(p, "CGB", 4) || p[0xB] != 3 || p[0xA] > 1) return false; const uint32_t size = b16(p + 8); if (!size || (size & 15) || 0x20ull + size > n) return false;
        keep(!p[0xA], p + 0x20, size); return true;
    }
};

struct Archive {
    Reader& r; const std::string& path; HANDLE f = INVALID_HANDLE_VALUE; uint64_t size = 0; std::vector<uint8_t> toc; uint32_t n = 0, nz = 0; const uint8_t* z = nullptr;
    ~Archive() { if (f != INVALID_HANDLE_VALUE) CloseHandle(f); }
    bool get(uint64_t at, void* to, uint32_t len)
    {
        if (at > size || len > size - at) return false; OVERLAPPED o = {}; o.Offset = (DWORD)at; o.OffsetHigh = (DWORD)(at >> 32); DWORD got = 0; r.read += len; return ReadFile(f, to, len, &got, &o) && got == len;
    }
    bool open()
    {
        f = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_RANDOM_ACCESS, nullptr); LARGE_INTEGER s; if (f == INVALID_HANDLE_VALUE || !GetFileSizeEx(f, &s)) return false; size = (uint64_t)s.QuadPart;
        uint8_t h[32]; if (!get(0, h, 32) || memcmp(h, "PSAR", 4) || b32(h + 16) != 30 || b32(h + 24) != BLOCK) return false;
        const uint32_t len = b32(h + 12); n = b32(h + 20); if (len < 62 || len > size || len > 1u << 26 || !n || n > (len - 32) / 30) return false;
        toc.resize(len - 32); if (!get(32, toc.data(), len - 32)) return false; z = toc.data() + 30ull * n; nz = (len - 32 - 30 * n) / 2; return true;
    }
    uint32_t packed(uint64_t i) const { return b16(z + 2 * i); }
};
struct Entry {      /* one file of an archive, unpacked as far as asked for */
    Archive& a; uint32_t first = 0; uint64_t size = 0; uint8_t* d = nullptr; std::vector<uint64_t> at; std::vector<bool> have; bool damaged = false;
    Entry(Archive& of, uint32_t e) : a(of)
    {
        const uint8_t* t = a.toc.data() + 30ull * e; first = b32(t + 16); size = b40(t + 20); uint64_t p = b40(t + 25); const uint64_t nb = (size + BLOCK - 1) / BLOCK;
        if (!size) return; if (size > 1ull << 30 || first > a.nz || nb > a.nz - first || p > a.size) { damaged = true; return; }
        at.resize(nb); have.resize(nb); for (uint64_t i = 0; i < nb; i++) { at[i] = p; const uint32_t k = a.packed(first + i); p += k ? k : BLOCK; }
        d = (uint8_t*)VirtualAlloc(nullptr, nb * BLOCK, MEM_RESERVE, PAGE_READWRITE); damaged = !d;
    }
    ~Entry() { if (d) VirtualFree(d, 0, MEM_RELEASE); }
    const uint8_t* need(uint64_t from, uint64_t len)
    {
        if (!d || !len || from > size || len > size - from) return nullptr; uint8_t buf[BLOCK];
        for (uint64_t b = from / BLOCK; b <= (from + len - 1) / BLOCK; b++) if (!have[b]) {
            const uint32_t k = a.packed(first + b), want = (uint32_t)std::min<uint64_t>(BLOCK, size - b * BLOCK), raw = k ? k : want; uint8_t* const out = d + b * BLOCK;
            bool ok = VirtualAlloc(out, BLOCK, MEM_COMMIT, PAGE_READWRITE) && a.get(at[b], buf, raw);
            if (ok && k && buf[0] == 0x78) ok = tm_inflate(out, want, buf, raw) == (int)want; else if (ok && (ok = raw >= want)) memcpy(out, buf, want);
            if (!ok) { damaged = true; return nullptr; }
            have[b] = true; a.r.blocks++;
        }
        return d + from;
    }
    uint64_t follow(uint64_t from) { const uint8_t* p = need(from, 4); const int32_t v = p ? (int32_t)b32(p) : 0; return v ? from + (int64_t)v : 0; }
};
void model(Entry& m)
{
    const uint64_t t = m.follow(0x10); const uint8_t* h = t ? m.need(t, 8) : nullptr; if (!h) return;
    const uint32_t pairs = b16(h); const uint64_t list = m.follow(t + 4);
    for (uint32_t i = 0; i < pairs; i++) {
        const uint64_t a = m.follow(list + 4ull * i); const uint8_t* p = a ? m.need(a, 16) : nullptr; if (!p) { m.damaged = true; continue; }
        for (const uint64_t c : { a + b16(p + 10) + 0x30, a + b16(p + 12) + 0x30 }) { const uint8_t* q = m.need(c, 0x20); const uint32_t n = 0x20 + (q ? b16(q + 8) : 0); q = q ? m.need(c, n) : nullptr; if (!q || !m.a.r.cg(q, n)) m.damaged = true; }
    }
}
void archive(Reader& r, const std::string& path)
{
    Archive a{ r, path }; if (!a.open()) { r.say(path, "cannot be read, or is not an archive of the game"); return; }
    Entry names(a, 0); const char* q = (const char*)names.need(0, names.size); const char* const end = q + names.size; if (!q) { r.say(path, "its list of files is damaged"); return; }
    bool damaged = false;
    for (uint32_t e = 1; q < end && e < a.n; e++) {
        const char* nl = (const char*)memchr(q, '\n', (size_t)(end - q)); if (!nl) nl = end;
        if (nl - q > 4 && !_strnicmp(nl - 4, ".ngp", 4)) { Entry m(a, e); model(m); damaged |= m.damaged; }
        q = nl + 1;
    }
    if (damaged) r.say(path, "a part is damaged");
}
void find(Reader& r, const std::string& dir, int depth)
{
    WIN32_FIND_DATAA d; const HANDLE h = FindFirstFileA((dir + "\\*").c_str(), &d); if (h == INVALID_HANDLE_VALUE) return;
    do { const std::string n = d.cFileName, p = dir + "\\" + n; if (n == "." || n == "..") continue;
        if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { if (depth < 8) find(r, p, depth + 1); } else if (n.size() > 6 && !_stricmp(n.c_str() + n.size() - 6, ".psarc")) r.archives.push_back(p); } while (FindNextFileA(h, &d));
    FindClose(h);
}
bool program_file(Reader& r, const char* path)      /* its programs lie one behind the other: whatever begins like one and has the right shape */
{
    FILE* f = fopen(path, "rb"); if (!f) return false; std::vector<uint8_t> b; _fseeki64(f, 0, SEEK_END); const int64_t n = _ftelli64(f); fseek(f, 0, SEEK_SET); if (n > 0 && n < 1 << 28) { b.resize((size_t)n); b.resize(fread(b.data(), 1, b.size(), f)); } fclose(f);
    uint32_t got = 0; const uint8_t *p = b.data(), *const end = p + b.size(); while (end - p >= 0x20 && (p = (const uint8_t*)memchr(p, 'C', (size_t)(end - p) - 0x1F)) != nullptr) { got += r.cg(p, (uint64_t)(end - p)); p++; }
    return got != 0;
}
}

/* Every program of the files below root and of the program file `eboot`, each once. share: 0..1 of the reading.
 * 0 = all read, 1 = not everything could be read, -1 = nothing. */
static int tm_gamefiles_programs(const char* root, const char* eboot, void (*add)(void* u, int vertex, const void* code, unsigned size), void (*share)(void* u, double done), void* u)
{
    try {
        Reader r; const std::string top = root && *root ? root : "."; find(r, top + "\\PS3_GAME", 0); find(r, top + "\\game", 0); if (r.archives.empty()) { fprintf(stderr, "[gamefiles] no archives of the game below %s\n", top.c_str()); return -1; }
        std::vector<std::thread> t; const unsigned nt = std::clamp(std::thread::hardware_concurrency(), 1u, 4u);
        const auto work = [&r] { SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);      /* everything else waits for these */
            for (uint32_t i; (i = r.next++) < r.archives.size(); r.done++) try { archive(r, r.archives[i]); } catch (const std::bad_alloc&) { r.say(r.archives[i], "not enough memory to read it"); } };
        try { for (unsigned i = 0; i < nt; i++) t.emplace_back(work); } catch (const std::system_error&) { if (t.empty()) work(); }
        const bool own = eboot && program_file(r, eboot); if (!own) r.say(eboot ? eboot : "the game's program", "holds no shader programs");
        for (uint32_t n; (n = r.done) < r.archives.size(); Sleep(20)) share(u, (double)n / (double)r.archives.size());
        for (std::thread& x : t) x.join();
        for (const Program& p : r.found) add(u, p.vertex, p.code.data(), (unsigned)p.code.size());
        fprintf(stderr, "[gamefiles] %zu programs in %zu archives and the game's program: %.1f MB read, %u blocks unpacked%s\n", r.found.size(), r.archives.size(), (double)r.read / 1e6, (unsigned)r.blocks, r.bad ? "; not everything could be read" : "");
        return r.found.empty() ? -1 : r.bad != 0;
    } catch (const std::exception& e) { fprintf(stderr, "[gamefiles] %s\n", e.what()); return -1; }      /* no memory, no thread */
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
    std::vector<std::vector<uint8_t>> code; std::vector<rsx_prepare_program> programs;
    if (!only_check) {
        struct Got { std::vector<std::vector<uint8_t>>& code; std::vector<rsx_prepare_program>& p; } got{ code, programs };
        const int r = tm_gamefiles_programs(root, eboot,
            [](void* u, int vertex, const void* c, unsigned n) {
                Got& g = *(Got*)u; const uint8_t* b = (const uint8_t*)c; g.code.emplace_back(b, b + n);
                g.p.push_back({ vertex ? rsx_fp_hash_words(b, n, SEED) : rsx_fp_structural_hash(b, n, SEED), nullptr, n, vertex }); },
            [](void*, double d) { say(nullptr, "programs", (u32)(d * 1000), 1000); }, &got);
        if (r < 0) return end(3);
        for (size_t i = 0; i < code.size(); i++) programs[i].code = code[i].data();
        std::sort(programs.begin(), programs.end(), [](const rsx_prepare_program& a, const rsx_prepare_program& b) { return a.vertex != b.vertex ? a.vertex < b.vertex : a.hash < b.hash; });
    }
    const int r = rsx_live_draw_prepare(programs.data(), (u32)programs.size(), list, size, only_check, say, nullptr);
    return end(r < 0 ? 3 : r);
}
#else
int tm_prepare(const char*, const char*, bool) { return 3; }
#endif
