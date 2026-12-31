/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The sound streams (music, voices, surroundings: .xvag) are read ahead.
 *
 * The title reads them in pieces of 5 to 8 KB, each at the moment it is needed, and the thread that asks waits for the disk every time. On a hard
 * disk that is busy (a map loads, Windows updates) one piece can take longer than the sound lasts. So a thread of our own reads the whole file as
 * soon as the title opens it. The pieces stay in Windows' own file cache: no memory of ours, and Windows gives it back when a program needs it. The
 * title reads as before and gets the same bytes. The file opened last goes first (a voice does not wait for the rest of a song), 256 KB at a time.
 *
 * TM_SOUND_AHEAD=0: off.
 * TM_DISK_SLOW=<ms>: a test: every read of a stream takes so much longer, ours too, except of what was read ahead already.
 * [streams] line, every half minute: how long the title waited for its pieces. */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <deque>
#include <memory>
#include <mutex>
#include <condition_variable>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

extern "C" void (*g_ppu_fs_open_hook)(int fd, const char* guest, const char* host);                 /* ppu_fs.cpp */
extern "C" void (*g_ppu_fs_read_hook)(int fd, uint64_t at, uint64_t size, int done);

namespace {
struct Stream { std::string path; uint64_t read = 0; bool over = false; ULONGLONG last = 0; };      /* read: so far from the front */
using Ref = std::shared_ptr<Stream>;
constexpr size_t PIECE = 256 << 10; constexpr ULONGLONG AGAIN_MS = 60000;      /* opened again after a minute: read again, the cache may have let go of it */
std::mutex s_m; std::condition_variable s_cv; std::deque<Ref> s_todo; std::unordered_map<std::string, Ref> s_all; std::unordered_map<int, Ref> s_fd;
int s_slow, s_on; LARGE_INTEGER s_hz;
struct { int reads, late; double sum, worst; ULONGLONG since; } s_c;
thread_local LARGE_INTEGER t_began;

void ahead()
{
    std::vector<char> room(PIECE); std::unordered_map<Stream*, HANDLE> open;
    std::unique_lock<std::mutex> hold(s_m);
    for (;;) {
        s_cv.wait(hold, [] { return !s_todo.empty(); });
        const Ref s = s_todo.back(); hold.unlock();
        HANDLE& h = open[s.get()];
        if (!h) h = CreateFileA(s->path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
        DWORD n = 0; const bool ok = h != INVALID_HANDLE_VALUE && ReadFile(h, room.data(), (DWORD)PIECE, &n, nullptr) && n;
        if (ok && s_slow) Sleep((DWORD)s_slow);
        if (!ok) { if (h != INVALID_HANDLE_VALUE) CloseHandle(h); open.erase(s.get()); }
        hold.lock();
        s->read += n;
        if (!ok) { s->over = true; for (auto i = s_todo.begin(); i != s_todo.end(); ++i) if (*i == s) { s_todo.erase(i); break; } }
    }
}

void opened(int fd, const char* guest, const char* host)
{
    const size_t n = strlen(guest); const bool stream = n > 5 && !_stricmp(guest + n - 5, ".xvag");
    std::lock_guard<std::mutex> hold(s_m);
    if (!stream) { s_fd.erase(fd); return; }
    Ref& s = s_all[host]; const ULONGLONG now = GetTickCount64();
    if (!s || (s->over && now - s->last > AGAIN_MS)) { s = std::make_shared<Stream>(); s->path = host; if (s_on) { s_todo.push_back(s); s_cv.notify_one(); } }
    s->last = now; s_fd[fd] = s;
}

void reads(int fd, uint64_t at, uint64_t size, int done)
{
    if (!done) {
        Ref s; bool have = false;
        { std::lock_guard<std::mutex> hold(s_m); const auto i = s_fd.find(fd); if (i != s_fd.end()) { s = i->second; have = s->over ? s_on != 0 : at + size <= s->read; } }
        t_began.QuadPart = 0; if (!s) return;
        QueryPerformanceCounter(&t_began); if (s_slow && !have) Sleep((DWORD)s_slow);
        return;
    }
    if (!t_began.QuadPart) return;
    LARGE_INTEGER t; QueryPerformanceCounter(&t); const double ms = 1e3 * (double)(t.QuadPart - t_began.QuadPart) / (double)s_hz.QuadPart; const ULONGLONG now = GetTickCount64();
    std::lock_guard<std::mutex> hold(s_m);
    if (!s_c.since) s_c.since = now;
    s_c.reads++; s_c.late += ms >= 5; s_c.sum += ms; if (ms > s_c.worst) s_c.worst = ms;
    if (now - s_c.since < 30000) return;
    fprintf(stderr, "[streams] %.0f s: %d pieces, %.1f ms waited for all of them, the longest %.1f, %d of 5 ms and more (%s)\n",
            (now - s_c.since) / 1000.0, s_c.reads, s_c.sum, s_c.worst, s_c.late, s_on ? "read ahead" : "not read ahead");
    s_c = {}; s_c.since = now;
}
}

void tm_read_ahead_init(void)
{
    const char* a = getenv("TM_SOUND_AHEAD"), * d = getenv("TM_DISK_SLOW"); s_on = !a || atoi(a); s_slow = d ? atoi(d) : 0;
    if (s_slow < 0 || s_slow > 1000) s_slow = 0;
    if (!s_on && !s_slow) return;
    QueryPerformanceFrequency(&s_hz); g_ppu_fs_open_hook = opened; g_ppu_fs_read_hook = reads;
    if (s_on) { std::thread t(ahead); SetThreadDescription(t.native_handle(), L"sound read ahead"); t.detach(); }
}
