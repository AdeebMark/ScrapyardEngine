/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The HD textures, made on the player's own PC out of the player's own game. Nothing of it leaves the PC.
 *
 *   hd_make make --game <USRDIR> --hd <folder> --upscaler <realesrgan-ncnn-vulkan.exe> [--card <MB>] [--only <regex>] [--taste name=value,..]
 *       finds the textures in the game's files (game_pictures.h) and draws each anew (redraw.h) into <folder>\pack, where rsx_hd.h finds them.
 *       It may be ended at any moment and goes on with what is missing. recipe.txt in the pack: all is made.
 *       Lines for the launcher: "@step <n> 3 <name>", "@part <done> <of>", "@failed <why>".
 *   hd_make list --game <USRDIR> --to <folder>      only what is found: uses.txt, alias.txt
 *   hd_make originals --game <USRDIR> --names <file> --to <folder>      the title's own textures of these names as .dds, with their uses.txt, for trial
 *   hd_make trial --from <folder of .dds> --uses <uses.txt> --big <folder> --to <folder> --upscaler <exe>
 *       for work on the recipe: the originals from a folder; the upscaler's pictures stay in --big and are used again.
 *
 * The graphics card never waits: while it works on one block of textures, the next is got ready and the one before is finished on the processor.
 * All of it steps back behind everything else on the PC. Ends with 0 = done, 3 = the graphics card, 4 = no room, 6 = already at work, 1 = else. */
#define NOMINMAX
#include <windows.h>
#include <wincodec.h>
#include "game_pictures.h"
#include "redraw.h"
#include <chrono>
#include <condition_variable>
#include <deque>
#include <regex>
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "advapi32.lib")
namespace fs = std::filesystem;
using Lock = std::unique_lock<std::mutex>;

constexpr int kRim = 8;                                     /* texels around what the upscaler gets: what lies behind the edge belongs to the picture, or there are seams on the ground */
constexpr int kTile = 136;                                  /* the upscaler takes a picture in pieces of this size, which goes evenly into 128, 256, 512 and 1024 with the rim. Against 256: an eighth faster, 1.9 GB of the card in place of 4.5 */
constexpr int64_t kBlockTexels = 6 << 20; constexpr size_t kBlockPictures = 48;
constexpr uint64_t kSpare = 3ull << 29;                     /* bytes that stay free on the drive */
static const char* const kRecipe = "5";                     /* 3 = the packs made until 2026-12-30: complete too; 4 = a trial of 2026-12-31, softer on the ground */

struct Failed { int code; std::string why; };
static void say(const char* text, ...)
{
    static std::mutex gate; std::lock_guard hold(gate); va_list a; va_start(a, text); vprintf(text, a); va_end(a); putchar('\n'); fflush(stdout);
}

/* ---- files; the program's own character set is UTF-8 (hd_make.manifest) ---- */
static Bytes read_file(const std::string& path)
{
    Bytes b; FILE* f = fopen(path.c_str(), "rb"); if (!f) return b;
    _fseeki64(f, 0, SEEK_END); b.resize((size_t)std::max<int64_t>(0, _ftelli64(f))); _fseeki64(f, 0, SEEK_SET);
    if (fread(b.data(), 1, b.size(), f) != b.size()) b.clear();
    fclose(f); return b;
}
static bool write_file(const std::string& path, const void* data, size_t n)      /* under another name until it is whole and on the drive */
{
    const std::string part = path + ".part"; HANDLE f = CreateFileA(part.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr); if (f == INVALID_HANDLE_VALUE) return false;
    DWORD got = 0; const bool ok = WriteFile(f, data, (DWORD)n, &got, nullptr) && got == n && FlushFileBuffers(f); CloseHandle(f);
    if (ok && MoveFileExA(part.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
    DeleteFileA(part.c_str()); return false;
}
static uint64_t room_at(const std::string& dir) { ULARGE_INTEGER n; if (const char* made = getenv("HD_FREE_MB")) return strtoull(made, nullptr, 10) << 20; return GetDiskFreeSpaceExA(dir.c_str(), &n, nullptr, nullptr) ? n.QuadPart : ~0ull; }
static std::string text_of(const std::string& path) { const Bytes b = read_file(path); std::string s(b.begin(), b.end()); while (!s.empty() && (unsigned char)s.back() <= ' ') s.pop_back(); return s; }
static void clear(const std::string& dir) { std::error_code no; fs::remove_all(fs::u8path(dir), no); }
static void folder(const std::string& dir) { std::error_code no; fs::create_directories(fs::u8path(dir), no); }

/* ---- PNG, through Windows ---- */
template <class T> struct Com { T* p = nullptr; ~Com() { if (p) p->Release(); } T** operator&() { return &p; } T* operator->() const { return p; } operator T*() const { return p; } };
static IWICImagingFactory* png()
{
    thread_local struct Mine { Com<IWICImagingFactory> f; Mine() { CoInitializeEx(nullptr, COINIT_MULTITHREADED); CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)); } } mine;
    return mine.f;
}
static std::wstring wide(const std::string& s) { std::wstring w(MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0), 0); MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), (int)w.size()); return w; }
static bool write_png(const std::string& path, const Image& im)      /* without alpha */
{
    std::vector<uint8_t> bgr((size_t)im.w * im.h * 3); for (size_t i = 0; i < bgr.size() / 3; i++) for (int c = 0; c < 3; c++) bgr[i * 3 + c] = im.px[i * 4 + 2 - c];
    Com<IWICStream> out; Com<IWICBitmapEncoder> e; Com<IWICBitmapFrameEncode> f; WICPixelFormatGUID as = GUID_WICPixelFormat24bppBGR;
    return png() && SUCCEEDED(png()->CreateStream(&out)) && SUCCEEDED(out->InitializeFromFilename(wide(path).c_str(), GENERIC_WRITE)) && SUCCEEDED(png()->CreateEncoder(GUID_ContainerFormatPng, nullptr, &e)) &&
        SUCCEEDED(e->Initialize(out, WICBitmapEncoderNoCache)) && SUCCEEDED(e->CreateNewFrame(&f, nullptr)) && SUCCEEDED(f->Initialize(nullptr)) && SUCCEEDED(f->SetSize(im.w, im.h)) && SUCCEEDED(f->SetPixelFormat(&as)) && as == GUID_WICPixelFormat24bppBGR &&
        SUCCEEDED(f->WritePixels(im.h, im.w * 3, (UINT)bgr.size(), bgr.data())) && SUCCEEDED(f->Commit()) && SUCCEEDED(e->Commit());
}
static Image read_png(const std::string& path, int w, int h)         /* the upscaler's picture of w x h texels, without its rim; empty: it is not that */
{
    Com<IWICBitmapDecoder> d; Com<IWICBitmapFrameDecode> f; Com<IWICFormatConverter> c; UINT W = 0, H = 0; const int rim = 4 * kRim;
    if (!png() || FAILED(png()->CreateDecoderFromFilename(wide(path).c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &d)) || FAILED(d->GetFrame(0, &f)) || FAILED(f->GetSize(&W, &H)) ||
        (int)W != 4 * w + 2 * rim || (int)H != 4 * h + 2 * rim || FAILED(png()->CreateFormatConverter(&c)) || FAILED(c->Initialize(f, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) return {};
    Image im(4 * w, 4 * h); const WICRect inside = { rim, rim, im.w, im.h };
    return SUCCEEDED(c->CopyPixels(&inside, im.w * 4, (UINT)im.px.size(), im.px.data())) ? im : Image();
}
static Image rimmed(const Image& im, Ends ends)
{
    Image out(im.w + 2 * kRim, im.h + 2 * kRim);
    for (int y = 0; y < out.h; y++) for (int x = 0; x < out.w; x++) memcpy(out.at(x, y), im.at(beyond(x - kRim, im.w, ends.x), beyond(y - kRim, im.h, ends.y)), 4);
    return out;
}

/* ---- the upscaler ---- */
class Upscaler {
public:
    explicit Upscaler(std::string exe) : exe_(std::move(exe))
    {
        job_ = CreateJobObjectA(nullptr, nullptr); JOBOBJECT_EXTENDED_LIMIT_INFORMATION how = {}; how.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;      /* it ends with us, however we end */
        SetInformationJobObject(job_, JobObjectExtendedLimitInformation, &how, sizeof how);
    }
    ~Upscaler() { CloseHandle(job_); }
    bool run(const std::string& in, const std::string& out, int tile) const
    {
        std::string line = "\"" + exe_ + "\" -i \"" + in + "\" -o \"" + out + "\" -n realesrgan-x4plus -s 4 -f png -t " + std::to_string(tile);
        STARTUPINFOW how = { sizeof how }; how.dwFlags = STARTF_USESHOWWINDOW | STARTF_USESTDHANDLES; how.wShowWindow = SW_HIDE; PROCESS_INFORMATION it; std::wstring w = wide(line);
        if (!CreateProcessW(nullptr, w.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, nullptr, &how, &it)) { say("the upscaler did not start (%lu)", GetLastError()); return false; }
        AssignProcessToJobObject(job_, it.hProcess);
        typedef LONG(WINAPI * Later)(HANDLE, int); if (const auto later = (Later)GetProcAddress(LoadLibraryA("gdi32.dll"), "D3DKMTSetProcessSchedulingPriorityClass")) later(it.hProcess, 0);      /* games and the desktop go first on the card */
        ResumeThread(it.hThread); WaitForSingleObject(it.hProcess, INFINITE); DWORD code = 1; GetExitCodeProcess(it.hProcess, &code); CloseHandle(it.hThread); CloseHandle(it.hProcess);
        if (code) say("the upscaler ended with %lu", code);
        return code == 0;
    }
private:
    std::string exe_; HANDLE job_;
};
/* Back at its old size it is the old picture, at most a little tinted. A card without memory gives black or torn ones and no error. */
static bool of_this(const Image& im, const Image& big)
{
    double off = 0;
    for (int y = 0; y < im.h; y++) for (int x = 0; x < im.w; x++) for (int c = 0; c < 3; c++) { int s = 0; for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) s += big.at(4 * x + i, 4 * y + j)[c]; off += std::abs(s / 16. - im.at(x, y)[c]); }
    return off < 40. * im.w * im.h * 3;
}

/* ---- the work ---- */
struct Task { const Picture* what; enum { colour, hud, numbers, relief } as = colour; int k = 2, x_in = 3; Ends ends; bool own_layout = false, second = false, asked = true; float reach = 0; int tries = 0; Image im, to_big, to_big2; };

class Maker {
public:
    std::string pack, work, big;                            /* big: where the upscaler's pictures stay (trials) */
    std::function<Image(const Picture&)> original;
    const Upscaler* upscaler = nullptr; int threads = 4; uint64_t room_kept = kSpare;

    Maker(const std::vector<Picture>& all) { for (const Picture& p : all) by_key_[p.key] = &p; }

    struct Result { int made = 0, even = 0; std::vector<std::string> left; };
    Result run(std::vector<const Picture*> todo)
    {
        /* what is drawn with colours comes after them: its relief is taken out of the finished ones */
        std::stable_sort(todo.begin(), todo.end(), [](const Picture* a, const Picture* b) { return (a->use == 'N') < (b->use == 'N'); });
        for (const Picture* p : todo) all_texels_ += p->key.texels();
        MEMORYSTATUSEX m = { sizeof m }; GlobalMemoryStatusEx(&m); memory_ = (int64_t)(m.ullAvailPhys * 2 / 5);
        for (int turn = 0; turn < 2 && !todo.empty(); turn++) {
            std::vector<Task> tasks; for (const Picture* p : todo) { Task t; t.what = p; t.tries = turn; tasks.push_back(std::move(t)); }
            again_.clear(); pass(tasks); todo.swap(again_); if (turn == 0 && !todo.empty()) { say("%zu textures once more, in smaller pieces", todo.size()); tile_ = kTile / 2; }
        }
        for (const Picture* p : todo) result_.left.push_back(p->key.text());
        return result_;
    }
    std::atomic<int64_t> done_texels{0}; int64_t before_texels = 0;       /* for the progress line; before: made in earlier runs */

private:
    void pass(std::vector<Task>& tasks)
    {
        waiting_.clear(); ready_.clear(); prepared_ = gpu_done_ = false; blocks_out_ = 0; unfinished_ = 0; for (const Task& t : tasks) unfinished_ += t.what->use != 'N';
        std::vector<std::thread> crew; const auto guarded = [&](auto f) { return [this, f] { try { f(); } catch (const Failed& e) { stop(e); } catch (const std::bad_alloc&) { stop({ 1, "There is too little memory. Close other programs and start this again: it goes on from there." }); } catch (const std::exception& e) { stop({ 1, e.what() }); } }; };
        crew.emplace_back(guarded([&] { prepare(tasks); })); crew.emplace_back(guarded([&] { draw(); }));
        for (int i = 0; i < threads; i++) crew.emplace_back(guarded([&] { finish(); }));
        { Lock l(gate_); auto last = std::chrono::steady_clock::now() - std::chrono::hours(1); const auto start = std::chrono::steady_clock::now();
            while (finishers_out_ < threads && !failed_) {
                news_.wait_for(l, std::chrono::seconds(1)); const int64_t all = all_texels_ + before_texels; printf("@part %lld 1000\n", (long long)std::min<int64_t>(999, 1000 * (before_texels + done_texels) / std::max<int64_t>(1, all))); fflush(stdout);
                if (const auto now = std::chrono::steady_clock::now(); now - last > std::chrono::minutes(1)) { last = now; const double s = std::chrono::duration<double>(now - start).count(); say("  %d made, %.0f s", result_.made, s); }
            } finishers_out_ = 0; }
        for (auto& t : crew) t.join();
        if (failed_) throw *failed_;
    }
    void stop(const Failed& e) { { Lock l(gate_); if (!failed_) failed_ = e; } news_.notify_all(); }
    void check() const { if (failed_) throw *failed_; }        /* under the gate */

    struct Block { std::string in, out; std::vector<Task*> tasks; };

    /* 1: a block of originals is read, looked at and laid out for the upscaler */
    void prepare(std::vector<Task>& tasks)
    {
        size_t next = 0; int number = 0;
        while (next < tasks.size()) {
            { Lock l(gate_); news_.wait(l, [&] { return failed_ || blocks_out_ < 3; }); check(); blocks_out_++; }      /* one with the card, one ready, one being finished */
            Block b; const std::string at = work + "\\" + std::to_string(number++); b.in = at + "_in"; b.out = big.empty() ? at + "_out" : big; clear(b.in); folder(b.in); if (big.empty()) clear(b.out); folder(b.out);
            size_t end = next; int64_t texels = 0; while (end < tasks.size() && end - next < kBlockPictures && (end == next || texels + tasks[end].what->key.texels() <= kBlockTexels)) texels += tasks[end++].what->key.texels();
            if (room_at(work) < kSpare / 2) throw Failed{ 4, "" };
            std::atomic<size_t> i{ next }; std::vector<std::thread> crew; std::atomic<bool> full{ false };
            for (int t = 0; t < std::max(1, threads / 2); t++) crew.emplace_back([&] { for (size_t n; (n = i++) < end;) if (!look(tasks[n], b)) full = true; });
            for (auto& t : crew) t.join();
            if (full) throw Failed{ room_at(work) < kSpare / 2 ? 4 : 1, "A file could not be written in " + work + ". A virus scanner may be in the way. Start this again: it goes on from there." };
            for (; next < end; next++) if (tasks[next].what) b.tasks.push_back(&tasks[next]);
            { Lock l(gate_); waiting_.push_back(std::move(b)); } news_.notify_all();
        }
        { Lock l(gate_); prepared_ = true; } news_.notify_all();
    }
    void skip(Task& t, bool even_) { { Lock l(gate_); unfinished_ -= t.what->use != 'N'; if (even_) result_.even++; else again_.push_back(t.what); } if (even_) done_texels += t.what->key.texels(); t.what = nullptr; news_.notify_all(); }
    bool look(Task& t, const Block& b)
    {
        const Picture& p = *t.what; t.im = original(p); if (!t.im.w) { say("not readable: %s", p.key.text().c_str()); skip(t, false); return true; }
        const Image& im = t.im; t.ends = ends_of(im); t.k = p.times; const int x = x_of(im); const bool by_number = p.use == 'N' || p.use == 'M';
        t.as = x >= 0 ? Task::relief : by_number ? Task::numbers : p.use == 'C' ? Task::colour : Task::hud;
        if (t.as == Task::relief) {
            t.x_in = x; const Slopes s = slopes_of(im, x); if (even(s)) { skip(t, true); return true; }      /* nothing in it to make finer */
            double red = 0; for (size_t i = 0; i < im.px.size(); i += 4) red += im.px[i]; t.own_layout = x != 3 || !by_number || red < 120. * im.w * im.h || too_steep(s) > .08f;      /* else BC5, twice as fine */
            const Field a = waves(s.x, 1, t.ends), c = waves(s.y, 1, t.ends); double q = 0; const Field f = blur(squares(a, &c), 1.6f, t.ends); for (float v : f.v) q += v > .012f * .012f; t.asked = q > .01 * f.size(); t.reach = reach_of(s);
            t.to_big = Image(im.w, im.h); for (size_t i = 0; i < s.x.size(); i++) { uint8_t* o = &t.to_big.px[i * 4]; o[0] = to_byte(128 + t.reach * s.x.v[i]); o[1] = to_byte(128 + t.reach * .5f * (s.x.v[i] + s.y.v[i])); o[2] = to_byte(128 + t.reach * s.y.v[i]); o[3] = 255; }
        } else {
            t.to_big = im; const Alpha a = alpha_of(im); t.second = t.as != Task::numbers && (a == Alpha::holes || (t.as == Task::hud && a != Alpha::none));
            if (t.second) { t.to_big2 = im; for (size_t i = 0; i < im.px.size(); i += 4) for (int c = 0; c < 3; c++) t.to_big2.px[i + c] = im.px[i + 3]; }
        }
        const auto give = [&](const Image& i, const char* tail) { const std::string n = "\\" + p.key.text() + tail + ".png"; return (!big.empty() && fs::exists(fs::u8path(big + n))) || write_png(b.in + n, rimmed(i, t.ends)); };
        return !t.asked || (give(t.to_big, "") && (!t.second || give(t.to_big2, "_a")));
    }

    /* 2: the card */
    void draw()
    {
        for (;;) {
            Block b; { Lock l(gate_); news_.wait(l, [&] { return failed_ || prepared_ || !waiting_.empty(); }); check(); if (waiting_.empty()) { gpu_done_ = true; l.unlock(); news_.notify_all(); return; } b = std::move(waiting_.front()); waiting_.pop_front(); }
            const fs::path in = fs::u8path(b.in);
            while (!fs::is_empty(in)) {
                const bool ok = upscaler->run(b.in, b.out, tile_); size_t missing = 0;
                for (const auto& f : fs::directory_iterator(in)) { std::error_code no; const fs::path o = fs::u8path(b.out) / f.path().filename(); if (fs::exists(o, no) && fs::file_size(o, no) > 0) fs::remove(f.path(), no); else missing++; }
                if (!missing) break;
                if (room_at(b.out) < kSpare / 2) throw Failed{ 4, "" };
                say("%zu pictures did not come back%s, pieces of %d", missing, ok ? "" : " (it failed)", tile_.load()); if (tile_ < 80) throw Failed{ 3, "The graphics card stopped. It has too little free memory, or its driver was reset. Close other programs and start this again: it goes on from there." };
                tile_ = tile_ / 2;
            }
            clear(b.in); { Lock l(gate_); outs_[b.out] = b.tasks.size(); for (Task* t : b.tasks) ready_.push_back({ t, b.out }); if (b.tasks.empty()) { outs_.erase(b.out); blocks_out_--; } } news_.notify_all();
        }
    }

    /* 3: the processor makes the texture of it */
    void finish()
    {
        for (;;) {
            Task* t; std::string from; int64_t need;
            {
                Lock l(gate_); news_.wait(l, [&] { return failed_ || !ready_.empty() || gpu_done_; }); check();
                if (ready_.empty()) { finishers_out_++; l.unlock(); news_.notify_all(); return; }
                t = ready_.front().first; from = ready_.front().second; ready_.pop_front(); need = t->what->key.texels() * (64 + 110 * t->k * t->k);
                news_.wait(l, [&] { return failed_ || ((t->what->use != 'N' || !unfinished_) && (!busy_ || memory_ >= need)); }); check(); memory_ -= need; busy_++;
            }
            const Picture& p = *t->what; const Bytes file = made(*t, from); const std::string to = pack + "\\" + p.key.text() + ".dds"; bool ok = !file.empty();
            if (ok && !write_file(to, file.data(), file.size())) throw Failed{ room_at(pack) < kSpare / 2 ? 4 : 1, "A file could not be written in " + pack + ". A virus scanner may be in the way. Start this again: it goes on from there." };
            if (big.empty()) for (const char* tail : { "", "_a" }) DeleteFileA((from + "\\" + p.key.text() + tail + ".png").c_str());
            t->im = t->to_big = t->to_big2 = Image(); if (ok) done_texels += p.key.texels();
            { Lock l(gate_); memory_ += need; busy_--; unfinished_ -= p.use != 'N'; if (ok) result_.made++; else again_.push_back(&p); if (!--outs_[from]) { outs_.erase(from); blocks_out_--; if (big.empty()) clear(from); } }
            news_.notify_all();
        }
    }
    Bytes made(const Task& t, const std::string& from)
    {
        const Picture& p = *t.what; const Image& im = t.im; Image b, b2;
        if (t.asked) { b = read_png(from + "\\" + p.key.text() + ".png", im.w, im.h); if (!b.w || !of_this(t.to_big, b)) return {}; }
        if (t.second) { b2 = read_png(from + "\\" + p.key.text() + "_a.png", im.w, im.h); if (!b2.w || !of_this(t.to_big2, b2)) return {}; }
        if (t.as == Task::numbers) return file_of_colour(redraw_numbers(im, b, t.k), nullptr);
        if (t.as == Task::relief) {
            std::vector<Painted> pictures; for (const Key& c : p.with) { if (pictures.size() == 4) break; const Image i = level_of(read_file(pack + "\\" + c.text() + ".dds"), im.w * t.k); if (!i.w) continue; const Field rgb[3] = { channel(i, 0), channel(i, 1), channel(i, 2) }; Painted q{ light(rgb) }; q.natural = natural(q.l, ends_of(i)); for (float& v : q.l.v) v /= 255; pictures.push_back(std::move(q)); }
            return file_of_relief(relief_of(slopes_of(im, t.x_in), b, t.reach, pictures, t.k, t.ends, p.close || p.with.empty()), t.own_layout ? &im : nullptr, t.x_in, t.ends);
        }
        std::vector<Slopes> relief; for (const Key& n : p.with) { if (relief.size() == 5) break; const auto it = by_key_.find(n); const Image i = it == by_key_.end() ? Image() : original(*it->second); if (const int x = i.w ? x_of(i) : -1; x >= 0) if (Slopes s = slopes_of(i, x); !even(s)) relief.push_back(std::move(s)); }
        return file_of_colour(redraw_colour(im, b, t.second ? &b2 : nullptr, relief, t.k, t.as == Task::colour), t.as == Task::colour ? &im : nullptr);
    }

    std::map<Key, const Picture*> by_key_; std::mutex gate_; std::condition_variable news_; std::optional<Failed> failed_; std::deque<Block> waiting_; std::deque<std::pair<Task*, std::string>> ready_; std::map<std::string, size_t> outs_;
    bool prepared_ = false, gpu_done_ = false; int blocks_out_ = 0, unfinished_ = 0, busy_ = 0, finishers_out_ = 0; std::atomic<int> tile_{ kTile }; int64_t memory_ = 0, all_texels_ = 0; std::vector<const Picture*> again_; Result result_;
};

/* ---- what is asked for ---- */
struct Args { std::string what; std::map<std::string, std::string> with; std::string operator[](const char* n) const { const auto i = with.find(n); return i == with.end() ? "" : i->second; } };
static void write_list(const Pictures& p, const std::string& dir)
{
    std::string s; char b[32]; for (const char u : { 'C', 'N', 'M', 'U' }) for (const Picture& q : p.all) if (q.use == u) { snprintf(b, sizeof b, "%c%d%s ", u, q.times, u == 'N' && q.close ? "c" : ""); s += b + q.key.text(); for (const Key& w : q.with) s += " " + w.text(); s += "\n"; }
    write_file(dir + "\\uses.txt", s.data(), s.size());
}
static void write_alias(const Pictures& p, const std::string& dir) { std::string s; for (const auto& [a, b] : p.half) s += a.text() + " " + b.text() + "\n"; if (!write_file(dir + "\\alias.txt", s.data(), s.size())) throw Failed{ 1, "A file could not be written in " + dir + "." }; }
static bool whole(const std::string& path)               /* as long as its head says: a power cut leaves empty and short ones */
{
    HANDLE f = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr); if (f == INVALID_HANDLE_VALUE) return false;
    uint32_t h[5] = {}; DWORD got = 0; LARGE_INTEGER n = {}; const bool ok = ReadFile(f, h, sizeof h, &got, nullptr) && got == sizeof h && GetFileSizeEx(f, &n); CloseHandle(f);
    return ok && !memcmp(h, "DDS ", 4) && h[3] - 1 < 16384 && h[4] - 1 < 16384 && (uint64_t)n.QuadPart == dds_bytes((int)h[4], (int)h[3]);
}
static void step_back()                                   /* everything else on this PC goes first, and it does not fall asleep in the middle */
{
    SetPriorityClass(GetCurrentProcess(), IDLE_PRIORITY_CLASS); SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED);
    typedef LONG(NTAPI * Set)(HANDLE, int, void*, ULONG); ULONG low = 1; if (const auto set = (Set)GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtSetInformationProcess")) set(GetCurrentProcess(), 33 /* the drive */, &low, sizeof low);
}
static Failed no_room(const std::string& dir, uint64_t need)
{
    const auto gb = [](uint64_t n) { return std::to_string(std::max<uint64_t>(1, (n + (1ull << 30) - 1) >> 30)); };
    return { 4, "Not enough room for the HD textures. It needs " + gb(need) + " GB more on drive " + dir.substr(0, 2) + ". There are " + std::to_string(room_at(dir) >> 30) + " GB. Make some room: it goes on by itself." };
}
static bool upscaler_works(const Upscaler& u, const std::string& work)      /* one small picture: no Vulkan, no card, an old driver show here and not after an hour */
{
    const std::string in = work + "\\try_in", out = work + "\\try_out"; clear(in); clear(out); folder(in); folder(out);
    Image im(32, 32); for (size_t i = 0; i < im.px.size(); i += 4) { im.px[i] = 150; im.px[i + 1] = (uint8_t)(60 + i / 64); im.px[i + 2] = 40; im.px[i + 3] = 255; }
    bool ok = write_png(in + "\\try.png", rimmed(im, {})); if (!ok) throw Failed{ room_at(work) < kSpare / 2 ? 4 : 1, "A file could not be written in " + work + "." };
    ok = u.run(in, out, 64); const Image big = read_png(out + "\\try.png", 32, 32); ok = big.w && of_this(im, big); clear(in); clear(out); return ok;
}
static int threads_for_us() { return std::max(1, (int)std::thread::hardware_concurrency() / 2); }

static int make(const Args& a)
{
    char path[1024]; if (!GetFullPathNameA(a["hd"].c_str(), sizeof path, path, nullptr)) return 2;
    const std::string hd = path, pack = hd + "\\pack"; std::string work = hd + "\\make"; folder(pack);
    const HANDLE lock = CreateFileA((hd + "\\make.lock").c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, 0, nullptr); if (lock == INVALID_HANDLE_VALUE) throw Failed{ 6, "The textures are being made already. Only one can work in " + hd + "." };
    const std::string recipe = text_of(pack + "\\recipe.txt"); std::set<Key> have; uint64_t bytes = 0;
    for (const auto& f : fs::directory_iterator(fs::u8path(pack))) {
        const auto u = f.path().filename().u8string(); const std::string n(u.begin(), u.end()), full = pack + "\\" + n; if (n.ends_with(".part")) { DeleteFileA(full.c_str()); continue; }
        const auto k = n.ends_with(".dds") ? Key::of(n) : std::nullopt; if (!k) continue;
        if (whole(full)) { have.insert(*k); bytes += f.file_size(); } else { say("damaged, made anew: %s", n.c_str()); DeleteFileA(full.c_str()); }
    }
    if ((recipe == "3" || recipe == kRecipe) && a["only"].empty() && !have.empty()) { say("%zu HD textures are ready", have.size()); return 0; }

    for (const char c : hd) if (c & 0x80) { const char* plain = getenv("ProgramData"); if (plain) work = std::string(plain) + "\\ScrapyardEngine\\hd" + std::to_string(std::hash<std::string>()(hd) % 100000); break; }      /* the upscaler cannot write into a folder with letters this PC's old character set lacks */
    clear(work); folder(work); const Upscaler upscaler(a["upscaler"]);
    if (!upscaler_works(upscaler, work)) throw Failed{ 3, "This graphics card cannot make HD textures. It needs a card and a driver with Vulkan. A new driver from the maker of your card may help. The game plays without HD textures." };
    say("the upscaler runs");

    say("@step 2 3 reading the textures"); const int card = atoi(a["card"].c_str()); std::function<bool(const std::string&)> only; if (const std::string o = a["only"]; !o.empty()) only = [r = std::regex(o)](const std::string& n) { return std::regex_search(n, r); };
    MEMORYSTATUSEX m = { sizeof m }; GlobalMemoryStatusEx(&m); const int readers = (int)std::clamp<uint64_t>(m.ullAvailPhys / (400ull << 20), 1, std::min(8, threads_for_us()));
    const Pictures found = Finder(a["game"], card > 0 && card < 7000 ? 2 : 4, only).find(readers, [](int d, int of) { printf("@part %d %d\n", d, of); fflush(stdout); });
    for (const auto& u : found.unreadable) say("damaged: %s", u.c_str());
    if (found.all.empty()) throw Failed{ 1, "No textures were found in " + a["game"] + "." };
    say("%zu textures in the game's files, %zu of them made", found.all.size(), have.size());

    std::vector<const Picture*> todo; uint64_t need = 0; Maker maker(found.all);
    for (const Picture& p : found.all) if (have.count(p.key)) maker.before_texels += p.key.texels(); else { todo.push_back(&p); need += dds_bytes(p.key.w * p.times, p.key.h * p.times); }
    if (need && room_at(hd) < need + kSpare) throw no_room(hd, need + kSpare - std::min(room_at(hd), need + kSpare));
    say("@step 3 3 redrawing the textures"); if (!only) write_alias(found, pack);
    Reader reader(found); maker.pack = pack; maker.work = work; maker.upscaler = &upscaler; maker.threads = threads_for_us();
    maker.original = [&](const Picture& p) { const Bytes b = reader.read(p); return b.empty() ? Image() : from_dxt(b, (int)p.pack - (p.pack == Pack::dxt1 ? 0x85 : p.pack == Pack::dxt3 ? 0x84 : 0x83), p.key.w, p.key.h); };
    Maker::Result r; try { r = maker.run(todo); } catch (const Failed& e) { if (e.code == 4) throw no_room(hd, need > bytes ? need - bytes : kSpare); throw; }
    for (const auto& l : r.left) say("left as it is: %s", l.c_str());
    if (r.left.size() > 20 + found.all.size() / 50) throw Failed{ 1, "Too many textures could not be made. Restart the PC and start this again." };
    clear(work); say("%d made, %d are even and need none", r.made, r.even);
    if (!only) { write_file(pack + "\\recipe.txt", (std::string(kRecipe) + "\n").data(), 2); clear(hd + "\\make"); }
    say("done"); return 0;
}
static int trial(const Args& a)
{
    std::vector<Picture> all; const Bytes b = read_file(a["uses"]); const std::string s(b.begin(), b.end());
    for (size_t at = 0; at < s.size();) {
        const size_t end = std::min(s.size(), s.find('\n', at)); std::vector<std::string> w; for (size_t i = at; i < end;) { size_t e = std::min(end, s.find_first_of(" \r", i)); if (e > i) w.push_back(s.substr(i, e - i)); i = e + 1; } at = end + 1;
        const auto k = w.size() > 1 && w[0].size() > 1 ? Key::of(w[1]) : std::nullopt; if (!k) continue;
        Picture p; p.key = *k; p.use = w[0][0]; p.times = w[0][1] - '0'; p.close = w[0].size() > 2; for (size_t i = 2; i < w.size(); i++) if (const auto q = Key::of(w[i])) p.with.push_back(*q); all.push_back(p);
    }
    const Upscaler upscaler(a["upscaler"]); Maker maker(all); maker.pack = a["to"]; maker.work = a["to"] + "_work"; maker.big = a["big"]; maker.upscaler = &upscaler; maker.threads = std::max(1, (int)std::thread::hardware_concurrency() * 3 / 4); folder(maker.pack); folder(maker.big);
    const std::string from = a["from"]; maker.original = [&](const Picture& p) { const Bytes f = read_file(from + "\\" + p.key.text() + ".dds"); return f.size() < 128 ? Image() : from_dxt({ &f[128], f.size() - 128 }, f[87] - '0', p.key.w, p.key.h); };
    std::vector<const Picture*> todo; for (const Picture& p : all) todo.push_back(&p);
    const auto r = maker.run(todo); clear(maker.work); say("%d made, %d even, %zu failed", r.made, r.even, r.left.size()); return r.left.empty() ? 0 : 1;
}
static int originals(const Args& a)
{
    const Pictures found = Finder(a["game"], 4, {}).find(threads_for_us(), {}); const std::string names = " " + text_of(a["names"]) + " "; Pictures some; folder(a["to"]); Reader reader(found);
    for (const Picture& p : found.all) {
        const size_t at = names.find(p.key.text()); if (at == names.npos) continue;
        const Bytes b = reader.read(p); if (b.empty()) { say("not readable: %s", p.key.text().c_str()); continue; }
        Bytes f(128); const auto word = [&](int i, uint32_t v) { memcpy(&f[i * 4], &v, 4); }; memcpy(f.data(), "DDS ", 4); memcpy(&f[84], p.pack == Pack::dxt1 ? "DXT1" : p.pack == Pack::dxt3 ? "DXT3" : "DXT5", 4);
        word(1, 124); word(2, 0x81007); word(3, p.key.h); word(4, p.key.w); word(5, (uint32_t)b.size()); word(19, 32); word(20, 4); word(27, 0x1000);
        f.insert(f.end(), b.begin(), b.end()); if (!write_file(a["to"] + "\\" + p.key.text() + ".dds", f.data(), f.size())) return 1;
        some.all.push_back(p);
    }
    write_list(some, a["to"]); say("%zu textures", some.all.size()); return 0;
}
int main(int n, char** v)
{
    Args a; if (n > 1) a.what = v[1]; for (int i = 2; i + 1 < n; i += 2) if (!strncmp(v[i], "--", 2)) a.with[v[i] + 2] = v[i + 1];
    if (!taste.set(a["taste"])) { say("unknown taste"); return 2; }
    try {
        if (a.what == "make" && !a["game"].empty() && !a["hd"].empty() && !a["upscaler"].empty()) { step_back(); return make(a); }
        if (a.what == "trial") return trial(a);
        if (a.what == "originals") return originals(a);
        if (a.what == "list") { const Pictures p = Finder(a["game"], 4, {}).find(threads_for_us(), {}); folder(a["to"]); write_list(p, a["to"]); write_alias(p, a["to"]); say("%zu textures", p.all.size()); return 0; }
        say("hd_make make --game <USRDIR> --hd <folder> --upscaler <exe> [--card <MB>] [--only <regex>]"); return 2;
    } catch (const Failed& e) { say("@failed %s", e.why.c_str()); return e.code; }
    catch (const std::exception& e) { say("@failed It stopped: %s. Start this again: it goes on from there.", e.what()); return 1; }
}
