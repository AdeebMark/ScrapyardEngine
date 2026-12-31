/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The replay: every match is filmed as it is seen and heard, and can be watched on its results screen (F4, SELECT or a click).
 *
 * The card gives a picture for every 1/60 s of play as NV12 (ps3recomp rsx_tape.h), a thread here packs it with the card's own
 * encoder into replays\last.mp4 (replay_film.cpp); the sound is the title's finished mix (sound_extra). The clock runs
 * only while vehicles move, so pauses are not in it. The next match takes the file's place; "save" keeps a copy of its own name.
 * While the film plays the title goes on underneath with an idle controller; its sound is replaced (on more than two speakers
 * only the front pair). Wrecks: whenever somebody's kills in the title's table of results go up.
 * On the results page of a challenge F3 (triangle) plays the match again in the world: replay_world.cpp; keys and panel are here.
 * TM_EDIT_MAP=<map>: a match on that map is opened the same way, and My Arena's editor in it (the launcher's "Edit in the game").
 * TM_REPLAY_OPEN=<file>: that replay is played at the start. The title can only load a match from its own menus: open_file() presses
 * the buttons, and a page of ours lies over the picture (without sound) until the vehicles stand there. When a replay is over
 * another page asks what to do (again, main menu, quit) in place of the title's "you win".
 * The list REPLAYS (main menu, EXTRAS; tm_replay_list): the film of the last match and every replay file, to be watched, kept or deleted. It is such
 * a page too; a file is then opened as with TM_REPLAY_OPEN, from the page of the title below the list.
 *   TM_REPLAY=0: nothing is filmed. TM_REPLAY_TEST=<file>: testing, its text is read as keys whenever it changes. */
#if defined(_WIN32) && defined(TM_TITLE_BCES01400)
#include "ppu_recomp.h"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "perf_panel.h"
#include "bench.h"
#include "replay_film.h"
#include "replay_world.h"
#include "replay_file.h"
#include "our_sounds.h"
bool tm_online_page(std::string* title, std::string* note); void tm_online_cancel(void);      /* online_go.cpp */
extern "C" int tm_story_match(void); extern "C" void tm_replay_story_page(void); extern "C" int tm_menu_mouse_focus(void); extern "C" void tm_menu_mouse_page(char* name, int size); extern "C" void tm_camera_pad(const uint16_t* b);

extern "C" {
typedef int (*rsx_tape_want_fn)(uint32_t, uint32_t, uint32_t*, uint32_t*, long long*);
typedef void (*rsx_tape_got_fn)(int, const uint8_t*, uint32_t, uint32_t, long long);
void rsx_live_draw_tape(rsx_tape_want_fn want, rsx_tape_got_fn got); void rsx_live_draw_tape_free(int slot);
int rsx_live_draw_screen_set(const uint8_t* nv12, uint32_t w, uint32_t h, uint32_t pitch); int rsx_live_draw_panel_set(const uint8_t* rgba, uint32_t w, uint32_t h);
void rsx_live_draw_screen_on(int film, int panel); void rsx_live_draw_output_size(uint32_t* w, uint32_t* h);
void sound_extra(void (*add)(float* stereo, float* front, unsigned frames));
extern int (*g_rsx_window_key_hook)(int key); extern void (*cellPad_taken_hook)(uint32_t port, uint16_t* button); int cellPad_keyboard_active(void); void ps3_host_quit(const char* why);
}

namespace {
double now() { static LARGE_INTEGER hz; LARGE_INTEGER q; if (!hz.QuadPart) QueryPerformanceFrequency(&hz); QueryPerformanceCounter(&q); return (double)q.QuadPart / hz.QuadPart; }
std::wstring folder() { wchar_t e[MAX_PATH]; const DWORD n = GetModuleFileNameW(nullptr, e, MAX_PATH); std::wstring p(e, n < MAX_PATH ? n : 0); return p.substr(0, p.rfind(L'\\') + 1) + L"replays"; }
std::wstring last_film() { return folder() + L"\\last.mp4"; }

/* ---- filming ---- */
struct Job { enum { PICTURE, SOUND, CLOSE, BEGIN } what; int slot; const uint8_t* px; uint32_t w, h; double at; std::vector<float> mix; };
std::mutex s_lock; std::condition_variable s_wake; std::deque<Job> s_jobs;      /* for the packing thread */
std::atomic<int> s_closing{ 0 } /* the film is being finished */; std::atomic<double> s_story_page{ 0 } /* when a page after a story match was last seen; 0: none */;
std::atomic<bool> s_filming{ false }, s_ready{ false } /* the file is whole */, s_offer{ false }, s_page{ false } /* a results page is open */;
bool s_armed;                                    /* a match was loaded, nothing has moved yet */
std::mutex s_clock_lock; double s_clock, s_seen, s_moved; long long s_step; uint32_t s_w, s_h; double s_sound_at;
std::mutex s_marks_lock; std::vector<double> s_marks; int s_kills = -1;

double clock_now()                               /* under s_clock_lock: seconds of play so far */
{
    const double t = now(); if (t - s_moved < .1) s_clock += std::min(.1, t - s_seen);
    s_seen = t; return s_clock;
}
void film_size(uint32_t out_w, uint32_t out_h) { const double k = std::min({ 1., 1080. / out_h, 2560. / out_w }); s_w = std::max(16u, (uint32_t)(out_w * k / 16 + .5) * 16u); s_h = std::max(16u, (uint32_t)(out_h * k / 2 + .5) * 2u); }
int want(uint32_t out_w, uint32_t out_h, uint32_t* w, uint32_t* h, long long* stamp)
{
    if (!s_filming || !out_w || !out_h) return 0;
    std::lock_guard<std::mutex> l(s_clock_lock); const double t = clock_now(); if (now() - s_moved >= .1) return 0;
    if (t * 60 < s_step - .25) return 0;     /* pictures come in uneven pairs (8 and 25 ms) at times: none is lost for that, the film shows them evenly */
    const long long step = std::max(s_step + 1, (long long)(t * 60 + .5)); if (!s_w) film_size(out_w, out_h);
    s_step = step; *w = s_w; *h = s_h; *stamp = step; return 1;
}
void got(int slot, const uint8_t* px, uint32_t w, uint32_t h, long long stamp) { { std::lock_guard<std::mutex> l(s_lock); s_jobs.push_back({ Job::PICTURE, slot, px, w, h, stamp / 60., {} }); } s_wake.notify_one(); }
void film_sound(const float* mix, unsigned n)
{
    double at;
    { std::lock_guard<std::mutex> l(s_clock_lock); if (now() - s_moved >= .1) return; const double t = clock_now(); if (fabs(s_sound_at - t) > .06) s_sound_at = t; at = s_sound_at; s_sound_at += n / 48000.; }
    { std::lock_guard<std::mutex> l(s_lock); if (s_jobs.size() < 2000) s_jobs.push_back({ Job::SOUND, -1, nullptr, 0, 0, at, std::vector<float>(mix, mix + 2 * (size_t)n) }); } s_wake.notify_one();
}
void pack()
{
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    std::unique_ptr<FilmWriter> film; bool failed = true /* until a match begins: a last picture may come after the end */; long long pictures = 0; double sound_end = 0, last = 0; const std::wstring part = folder() + L"\\last.part";
    std::vector<float> mix; double mix_at = 0; const auto flush = [&] { if (film && !mix.empty()) film->sound(mix.data(), (int)mix.size() / 2, mix_at); mix.clear(); };
    for (;;) {
        Job j; { std::unique_lock<std::mutex> l(s_lock); s_wake.wait(l, [] { return !s_jobs.empty(); }); j = std::move(s_jobs.front()); s_jobs.pop_front(); }
        const auto open = [&] { CreateDirectoryW(folder().c_str(), nullptr); film = std::make_unique<FilmWriter>(); pictures = 0; sound_end = 0;
                if (!film->open(part, (int)j.w, (int)j.h, 60)) { fprintf(stderr, "[replay] cannot film: %s\n", film->how.c_str()); film.reset(); failed = true; } else fprintf(stderr, "[replay] filming %ux%u with %s\n", j.w, j.h, film->how.c_str()); };
        if (j.what == Job::PICTURE) {
            if (!film && !failed) open();
            if (film) { film->video(j.px, j.at); pictures++; last = j.at; } rsx_live_draw_tape_free(j.slot);
        } else if (j.what == Job::SOUND) {      /* gathered to 1024 frames; a hole in time becomes silence, an overlap is cut */
            if (!film) continue;
            double at = j.at; const int n = (int)j.mix.size() / 2; const int hole = (int)std::lround((at - sound_end) * 48000);
            if (hole <= -n) continue;
            if (mix.empty()) mix_at = sound_end;
            if (hole > 0) mix.insert(mix.end(), (size_t)std::min(hole, 48000 * 5) * 2, 0.f);
            const int cut = std::max(0, -hole);
            mix.insert(mix.end(), j.mix.begin() + 2 * (size_t)cut, j.mix.end()); sound_end = at + n / 48000.; if (mix.size() >= 2048) flush();
        } else {
            flush(); const double t0 = now();
            if (film) { const bool ok = film->close() && pictures > 60; const std::string how = film->how; film.reset();
                if (ok && MoveFileExW(part.c_str(), last_film().c_str(), MOVEFILE_REPLACE_EXISTING)) { s_ready = true; fprintf(stderr, "[replay] %.1f s, %lld pictures, sound to %.1f s, closed in %.0f ms\n", last, pictures, sound_end, 1e3 * (now() - t0)); }
                else { fprintf(stderr, "[replay] no film: %s, %lld pictures\n", how.c_str(), pictures); DeleteFileW(part.c_str()); s_offer = false; } }
            else if (j.what == Job::CLOSE) s_offer = false;
            if (j.what == Job::CLOSE) s_closing = 0;
            failed = j.what != Job::BEGIN; if (!failed && j.w) open();      /* while the map loads: it takes half a second */
        }
    }
}
void send(Job j) { { std::lock_guard<std::mutex> l(s_lock); s_jobs.push_back(std::move(j)); } s_wake.notify_one(); }
void stop_filming() { if (s_filming.exchange(false)) s_closing = 1, send({ Job::CLOSE, -1, nullptr, 0, 0, 0, {} }); }

/* ---- pages over the picture ---- */
enum Cover { NO_COVER, LOADING, OVER, LEAVING, LIST };
std::atomic<int> s_cover{ NO_COVER }, s_focus{ 0 }; std::atomic<bool> s_leave{ false } /* to the main menu */; enum { AGAIN, RESULTS, MENU, QUIT };
std::vector<int> choices() { return world_from_file() ? std::vector<int>{ AGAIN, MENU, QUIT } : std::vector<int>{ AGAIN, RESULTS, MENU, QUIT }; }
enum { UP = 2048, DOWN = 4096, OK = 8192 };

/* ---- watching ---- */
std::atomic<int> s_ask{ 0 }; std::atomic<double> s_ask_at{ -1 }; std::atomic<bool> s_playing{ false }, s_swallow{ false }; std::atomic<uint32_t> s_panel_w{ 0 }, s_panel_h{ 0 };
enum { OPEN = 1, CLOSE = 2, PAUSE = 4, BACK = 8, ON = 16, NEXT = 32, BEFORE = 64, SLOWER = 128, FASTER = 256, SAVE = 512, WORLD = 1024, REMOVE = 16384 };
std::atomic<double> s_touched{ 0 };      /* the replay in the world: when a key was pressed */
std::mutex s_ear_lock; std::deque<float> s_ear; double s_ear_at, s_pos, s_pos_when; bool s_loud;      /* sound decoded ahead, and the film's place for it */
void beside(float* mix, float* front, unsigned n)
{
    if (s_cover && s_cover != LIST) { std::fill(mix, mix + 2 * (size_t)n, 0.f); if (front) std::fill(front, front + 2 * (size_t)n, 0.f); return; }
    if (!s_playing) tm_our_sounds_mix(mix, front, n);
    if (s_playing) {
        std::lock_guard<std::mutex> l(s_ear_lock); std::fill(mix, mix + 2 * (size_t)n, 0.f);
        if (s_loud) { const double want_at = s_pos + (now() - s_pos_when);
            if (s_ear_at < want_at - .06) { size_t k = std::min(s_ear.size(), (size_t)((want_at - s_ear_at) * 48000) * 2); s_ear.erase(s_ear.begin(), s_ear.begin() + k); s_ear_at += k / 96000.; }
            if (s_ear_at < want_at + .06) { const size_t k = std::min(s_ear.size(), (size_t)n * 2); std::copy(s_ear.begin(), s_ear.begin() + k, mix); s_ear.erase(s_ear.begin(), s_ear.begin() + k); s_ear_at += k / 96000.; } }
        if (front) std::copy(mix, mix + 2 * (size_t)n, front);
    } else if (s_filming) film_sound(mix, n);
}
bool can_open() { return s_ready && !s_playing && !s_filming && (s_offer || now() - s_moved > .5); }
bool save_film()
{
    SYSTEMTIME t; GetLocalTime(&t); wchar_t f[64]; swprintf(f, 64, L"\\%04d-%02d-%02d %02d-%02d-%02d.mp4", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    const bool ok = CopyFileW(last_film().c_str(), (folder() + f).c_str(), TRUE); fprintf(stderr, "[replay] %s\n", ok ? "a copy is kept" : "the copy could not be made"); return ok;
}
void show_panel(const ReplayPanel& p) { uint32_t w = 0, h = 0; rsx_live_draw_output_size(&w, &h); if (!h) return; const PerfPicture o = replay_panel_draw(p, (int)std::min<uint32_t>(h, w * 9 / 16)); if (rsx_live_draw_panel_set(o.rgba.data(), (uint32_t)o.w, (uint32_t)o.h)) { s_panel_w = o.w; s_panel_h = o.h; } }
bool xbox() { const char* e = getenv("TM_PAD_STYLE"); return e && !_stricmp(e, "xbox"); }

void test_keys();
void watch()
{
    FilmReader film; if (!film.open(last_film())) { fprintf(stderr, "[replay] the film cannot be opened\n"); s_offer = s_ready = false; return; }
    std::vector<double> marks; { std::lock_guard<std::mutex> l(s_marks_lock); marks = s_marks; }
    fprintf(stderr, "[replay] watching: %dx%d, %.1f s, %zu wrecks\n", film.w, film.h, film.length, marks.size());
    std::deque<FilmReader::Piece> ahead; const double speeds[] = { .25, .5, 1, 2 }; int speed = 2; bool paused = false, over = false, fresh = true; double pos = 0, skip = 0, touched = now(), told = 0, t = now(); std::string note; double note_until = 0; long long shown = 0;
    { std::lock_guard<std::mutex> l(s_ear_lock); s_ear.clear(); s_ear_at = 0; s_pos = 0; s_pos_when = t; s_loud = false; } s_playing = true;
    const auto jump = [&](double to) { pos = skip = std::clamp(to, 0., std::max(0., film.length - .1)); film.seek(pos); ahead.clear(); over = false; fresh = true; std::lock_guard<std::mutex> l(s_ear_lock); s_ear.clear(); s_ear_at = pos; };
    for (;;) {
        test_keys(); const int ask = s_ask.exchange(0); const double at = s_ask_at.exchange(-1);
        if (ask || at >= 0) touched = now();
        if (ask & CLOSE || s_filming) break;
        if (ask & PAUSE) { if (over) { jump(0); paused = false; } else paused = !paused; }
        if (ask & (BACK | ON)) jump(pos + (ask & ON ? 5 : -5));
        if (ask & (NEXT | BEFORE)) { double to = -1; for (double m : marks) { const double s = std::max(0., m - 4); if (ask & NEXT ? s > pos + .5 && to < 0 : s < pos - 2) to = s; } if (to >= 0) jump(to); else if (ask & BEFORE) jump(0); }
        if (ask & (SLOWER | FASTER)) { speed = std::clamp(speed + (ask & FASTER ? 1 : -1), 0, 3); std::lock_guard<std::mutex> l(s_ear_lock); s_ear.clear(); s_ear_at = pos; if (speeds[speed] == 1) { film.seek(pos); ahead.clear(); skip = pos; } }
        if (ask & SAVE) { note = save_film() ? "SAVED" : "NOT SAVED"; note_until = now() + 2.5; }
        if (at >= 0) jump(at * film.length);
        while (!over && ahead.size() < 6) {
            FilmReader::Piece p; if (!film.next(p) || p.kind == p.END) { over = ahead.empty(); if (p.kind != p.END && !over) over = true; break; }
            if (p.kind == p.PICTURE) { if (p.at >= skip - .009) ahead.push_back(std::move(p)); }
            else if (p.kind == p.SOUND && speeds[speed] == 1) { std::lock_guard<std::mutex> l(s_ear_lock); if (s_ear.empty()) s_ear_at = p.at; if (s_ear.size() < 48000 * 2 * 10) s_ear.insert(s_ear.end(), p.stereo.begin(), p.stereo.end()); }
        }
        const double n = now(); if (!paused && !over && !fresh) pos += std::min(.1, n - t) * speeds[speed]; t = n;
        { std::lock_guard<std::mutex> l(s_ear_lock); s_pos = pos; s_pos_when = n; s_loud = !paused && !over && !fresh && speeds[speed] == 1; }
        FilmReader::Piece best; while (!ahead.empty() && (ahead.front().at <= pos + .002 || fresh)) { best = std::move(ahead.front()); ahead.pop_front(); if (fresh) { fresh = false; break; } }
        if (best.kind == best.PICTURE) { rsx_live_draw_screen_set(best.nv12.data(), (uint32_t)film.w, (uint32_t)film.h, (uint32_t)film.w); shown++; }
        const bool panel = paused || over || n - touched < 4 || n < note_until;
        if (panel && n - told > .1) { told = n; ReplayPanel p; p.offer = false; p.keys = cellPad_keyboard_active(); p.xbox = xbox(); p.paused = paused || over; p.at = pos; p.length = film.length; p.speed = speeds[speed]; p.marks = marks; if (n < note_until) p.note = note; show_panel(p); }
        if (shown) rsx_live_draw_screen_on(1, panel && s_panel_w);
        Sleep(ahead.size() < 4 && !over ? 0 : 2);
    }
    rsx_live_draw_screen_on(0, 0); s_swallow = true; s_playing = false; s_panel_w = 0; fprintf(stderr, "[replay] closed at %.1f s, %lld pictures shown\n", pos, shown);
}
void test_keys()
{
    static const char* const f = getenv("TM_REPLAY_TEST"); static FILETIME last; WIN32_FILE_ATTRIBUTE_DATA a; if (!f || !GetFileAttributesExA(f, GetFileExInfoStandard, &a) || !CompareFileTime(&a.ftLastWriteTime, &last)) return;
    last = a.ftLastWriteTime; if (FILE* o = fopen(f, "r")) { int v = 0; if (fscanf(o, "%d", &v) == 1) s_ask |= v; fclose(o); }
}
/* TM_EDIT_MAP: 1 = through the menus, 2 = the match is being loaded, 0 = the editor is open, or there is nothing to open. */
std::atomic<int> s_edit{ 0 }, s_edit_right{ 0 }; int s_edit_map; std::string s_edit_about;
/* The editor has saved: 1 = Restart is being chosen in the pause menu (editor_press), 2 = the match is being loaded, 0 = it runs. */
std::atomic<int> s_again{ 0 }; std::mutex s_again_lock; std::string s_again_about;
std::atomic<bool> s_covered{ false };
/* ---- the list REPLAYS ---- */
std::atomic<bool> s_list{ false } /* it is open */, s_list_film{ false } /* the film was chosen: host() shows it */, s_open_again{ false } /* a file is opened from the menus, not at the start (open_file) */; std::atomic<int> s_wheel{ 0 };
std::mutex s_list_lock; std::vector<ReplayItem> s_items; int s_list_first; bool s_film_there;      /* the mouse asks from another thread */
int list_rows() { return (int)s_items.size() + s_film_there; }
void list_read()
{
    std::vector<ReplayItem> all; replay_list(folder() + L"\\matches", false, all); replay_list(folder() + L"\\kept", true, all); const bool film = GetFileAttributesW(last_film().c_str()) != INVALID_FILE_ATTRIBUTES;
    std::lock_guard<std::mutex> l(s_list_lock); s_items = std::move(all); s_film_there = film; s_focus = std::clamp<int>(s_focus, 0, std::max(0, list_rows() - 1));
}
ReplayLine list_line(const ReplayItem& i)
{
    ReplayLine l; const auto of = [&](const char* k) { const auto m = i.head.find(k); return m == i.head.end() ? std::string() : m->second.substr(0, 24); };
    l.kept = i.kept; l.bad = i.bad; l.map = world_map_name(of("map")); const std::string r = of("result"), made = of("made"); l.result = i.bad ? "DAMAGED" : r == "won" ? "WON" : r == "lost" ? "LOST" : r == "tie" ? "TIE" : "";
    if (!i.bad) { const int s = std::clamp(atoi(of("secs").c_str()), 0, 5999), n = std::clamp(atoi(of("others").c_str()), 0, 15); char b[64]; snprintf(b, sizeof b, "%d OPPONENT%s   %d:%02d", n, n == 1 ? "" : "S", s / 60, s % 60); l.about = b; }
    l.made = made.size() >= 16 ? made.substr(0, 10) + "  " + made.substr(11, 2) + ":" + made.substr(14, 2) : made; return l;
}
std::string list_keep(const ReplayItem& i)
{
    if (i.kept) return "THIS ONE IS KEPT ALREADY"; const std::wstring dir = folder() + L"\\kept", name = i.path.substr(i.path.rfind(L'\\') + 1), stem = name.substr(0, name.size() - 9); CreateDirectoryW(dir.c_str(), nullptr);
    for (int n = 1; n < 100; n++) { if (MoveFileExW(i.path.c_str(), (dir + L"\\" + stem + (n > 1 ? L" (" + std::to_wstring(n) + L")" : L"") + L".syreplay").c_str(), 0)) return "KEPT: IT IS NOT DELETED BY ITSELF ANY MORE"; if (GetLastError() != ERROR_ALREADY_EXISTS) break; }
    return "IT COULD NOT BE KEPT";
}
/* One round of the open list (host's thread): what was pressed, then the picture when anything changed. */
void list_page(bool fresh)
{
    static std::string note, drawn; static double note_until; static int sure; static double opened; const double n = now(); int a = s_ask.exchange(0); int wheel = s_wheel.exchange(0);
    if (fresh) { a = wheel = 0; s_focus = 0; s_list_first = 0; note.clear(); drawn.clear(); sure = -1; opened = n; list_read(); fprintf(stderr, "[replay] the list: %zu files%s\n", s_items.size(), s_film_there ? " and the film" : ""); }
    const int rows = list_rows(); int f = s_focus; const auto say = [&](const std::string& s) { note = s; note_until = n + 3; };
    if (a & UP) f = f ? f - 1 : rows - 1; if (a & DOWN) f = f + 1 < rows ? f + 1 : 0; f = std::clamp(f - wheel, 0, std::max(0, rows - 1)); s_focus = f;
    { std::lock_guard<std::mutex> l(s_list_lock); if (!wheel || f < s_list_first || f >= s_list_first + REPLAY_LINES) s_list_first = std::clamp(s_list_first, f - REPLAY_LINES + 1, f); s_list_first = std::clamp(s_list_first, 0, std::max(0, rows - REPLAY_LINES)); }
    if (sure >= 0 && (f != sure || a & (OK | SAVE | CLOSE) || n > note_until)) { sure = -1; note.clear(); if (a & CLOSE) a = 0; }      /* "delete?" was answered with something else */
    if (!note.empty() && n > note_until) note.clear();
    if (a & CLOSE) { s_list = false; return; }
    const bool film = s_film_there && !f; const ReplayItem* i = rows && !film ? &s_items[(size_t)f - s_film_there] : nullptr;
    if (a & OK && film) { s_list_film = true; return; }
    if (a & OK && i) {
        if (i->bad) say("THIS REPLAY IS DAMAGED"); else if (const std::wstring path = i->path; world_open(path)) { s_open_again = true; s_list = false; return; } else say("THIS REPLAY COULD NOT BE OPENED"); }
    if (a & SAVE && film) say(save_film() ? "A COPY OF THE FILM IS KEPT IN THE FOLDER REPLAYS" : "THE FILM COULD NOT BE COPIED");
    else if (a & SAVE && i) { say(list_keep(*i)); list_read(); i = nullptr; }
    if (a & REMOVE && film) say("THE NEXT MATCH'S FILM TAKES ITS PLACE");
    else if (a & REMOVE && i) { if (sure != f) { sure = f; say(cellPad_keyboard_active() ? "DELETE IT FOR GOOD?   DEL AGAIN  YES      ESC  NO" : xbox() ? "DELETE IT FOR GOOD?   Y AGAIN  YES      B  NO" : "DELETE IT FOR GOOD?   TRIANGLE AGAIN  YES      CIRCLE  NO"); note_until = n + 6; }
        else { sure = -1; const bool gone = DeleteFileW(i->path.c_str()) != 0; say(gone ? "DELETED" : "IT COULD NOT BE DELETED"); fprintf(stderr, "[replay] deleted from the list: %s\n", gone ? "yes" : "no"); list_read(); } }
    ReplayListPage p; p.first = s_list_first; p.focus = s_focus; p.note = note; p.keys = cellPad_keyboard_active(); p.xbox = xbox(); if (s_film_there) { ReplayLine l; l.map = "FILM OF THE LAST MATCH"; p.lines.push_back(l); } for (const ReplayItem& e : s_items) p.lines.push_back(list_line(e));
    uint32_t ow = 0, oh = 0; rsx_live_draw_output_size(&ow, &oh); if (!oh) ow = 1280, oh = 720; oh = std::min({ oh, ow * 9 / 16, 1440u }) & ~1u; ow = (oh * 16 / 9 + 1) & ~1u;
    std::string key = std::to_string(ow) + "," + std::to_string(p.first) + "," + std::to_string(p.focus) + "," + std::to_string(p.keys) + "," + note; for (const ReplayLine& l : p.lines) key += "|" + l.map + l.made + (l.kept ? "k" : ""); if (key == drawn) return;
    const std::vector<uint8_t> px = replay_list_draw(p, (int)ow, (int)oh); if (rsx_live_draw_screen_set(px.data(), ow, oh, ow)) { drawn = key; rsx_live_draw_screen_on(1, 0); }
}
/* What lies over the picture now; true = the page is up. */
bool cover()
{
    std::string go_title, go_note; const bool online = tm_online_page(&go_title, &go_note);
    static int was = NO_COVER, chosen = -1; static double began, drawn; static int step, focus = -1, keys = -1; static uint32_t w, h; static bool done;      /* done: this end has been answered */
    const bool editing = s_edit != 0, loading = online || editing || s_again || world_opening() || world_wanted() || (world_playing() && !world_running()); const double n = now(); static bool ran; if (world_running()) { if (!ran) done = false; ran = true; } else if (!world_kept()) ran = false;
    int want = s_leave ? LEAVING : loading ? LOADING : (world_over() || (ran && world_kept())) && !done ? OVER : s_list ? LIST : NO_COVER;
    if (want == LIST) { list_page(was != LIST); if (s_list && !s_list_film) { was = s_cover = LIST; s_panel_w = 0; s_swallow = true; return true; } if (s_list_film) { was = s_cover = NO_COVER; s_swallow = true; return true; } want = world_opening() ? LOADING : NO_COVER; was = LIST; }
    if (want == OVER) {
        const std::vector<int> all = choices(); const int a = was == OVER ? s_ask.exchange(0) : (s_ask = 0); if (was != OVER) { s_focus = 0; chosen = -1; }
        if (chosen < 0) { if (a & UP) s_focus = (s_focus + (int)all.size() - 1) % (int)all.size(); if (a & DOWN) s_focus = (s_focus + 1) % (int)all.size(); if (a & (OK | WORLD)) { chosen = a & WORLD ? AGAIN : all[(size_t)s_focus % all.size()]; fprintf(stderr, "[replay] at the end: %s\n", chosen == AGAIN ? "again" : chosen == RESULTS ? "the results" : chosen == MENU ? "main menu" : "quit"); } }
        if (tm_bench_on() && chosen == -1) { chosen = tm_bench_more() ? MENU : -2; if (chosen == -2) tm_bench_stop("done"); }
        if (chosen == QUIT) { chosen = -2; ps3_host_quit("replay"); std::thread([] { Sleep(20000); TerminateProcess(GetCurrentProcess(), 0); }).detach(); }
        if (chosen >= 0 && world_kept() && s_page) {      /* the title has opened its results: it can be left now */
            if (chosen == AGAIN) { world_play(); want = LOADING; } else if (chosen == MENU) { s_leave = true; want = LEAVING; } else want = NO_COVER;
            done = true; ran = false; chosen = -1; }
    } else if (want == LOADING && online) { if (s_ask.exchange(0) & CLOSE) tm_online_cancel();
    } else if (want == LOADING && editing) { int menus = 1; if (s_ask.exchange(0) & CLOSE && s_edit.compare_exchange_strong(menus, 0)) { fprintf(stderr, "[editor] opening the map was cancelled\n"); s_leave = true; want = LEAVING; }
    } else if (want == LOADING && s_again) s_ask = 0;
    else if (want == LOADING && s_ask.exchange(0) & CLOSE && !world_running()) { if (world_opening() || world_wanted()) { world_forget(); fprintf(stderr, "[replay] opening the replay was cancelled\n"); s_leave = !s_page; want = s_leave ? LEAVING : NO_COVER; if (s_page) done = true; } }
    if (want != was) { began = drawn = 0; focus = -1; }
    if (want == LOADING || want == LEAVING) { if (!began) began = n; if (n - began > 120) { s_leave = false; s_edit = 0; s_again = 0; want = NO_COVER; } }      /* never for good */
    const bool wait = want != OVER || chosen != -1; if (want && (n - drawn > .4 || (!wait && focus != s_focus) || keys != cellPad_keyboard_active())) {
        uint32_t ow = 0, oh = 0; rsx_live_draw_output_size(&ow, &oh); if (!oh) ow = 1280, oh = 720; oh = std::min({ oh, ow * 9 / 16, 1440u }) & ~1u; ow = (oh * 16 / 9 + 1) & ~1u;
        const bool moves = wait || focus != s_focus || keys != cellPad_keyboard_active() || w != ow || h != oh; w = ow; h = oh; focus = s_focus; keys = cellPad_keyboard_active(); step++;
        if (moves) { ReplayPage p; p.keys = keys; p.xbox = xbox(); p.step = step; p.focus = focus; p.about = want == LEAVING || online ? "" : editing ? s_edit_about : world_about();
            if (tm_bench_on()) { p.title = "BENCHMARK"; p.about = tm_bench_about(); p.note = "ESC  STOP"; }
            else if (want == LEAVING) { p.title = "MAIN MENU"; p.note = " "; } else if (want == LOADING) p.title = online ? go_title : editing ? "OPENING THE MAP" : s_again ? "LOADING YOUR DESIGN" : "LOADING REPLAY"; else if (wait) { p.title = chosen == -2 ? "GOODBYE" : "ONE MOMENT"; p.note = " "; }
            else { p.title = "REPLAY OVER"; for (int c : choices()) p.items.push_back(c == AGAIN ? "WATCH AGAIN" : c == RESULTS ? "MATCH RESULTS" : c == MENU ? "MAIN MENU" : "QUIT GAME"); }
            if (online && want == LOADING) p.note = go_note;
            else if (s_again) { std::lock_guard<std::mutex> l(s_again_lock); p.about = s_again_about; p.note = " "; }
            else if (editing) { if (s_edit == 2) p.note = " "; }
            else if (world_opening() || want != LOADING || !world_playing() || world_wanted()) ; else p.note = " ";      /* the match is being loaded: too late to cancel */
            const std::vector<uint8_t> px = replay_page_draw(p, (int)w, (int)h); if (!rsx_live_draw_screen_set(px.data(), w, h, w)) { drawn = 0; focus = -1; was = want; s_cover = want; return true; } }
        drawn = n;
    }
    if (want) rsx_live_draw_screen_on(1, 0); else if (was) rsx_live_draw_screen_on(0, 0);
    was = want; s_cover = want; if (want) { s_panel_w = 0; s_swallow = true; } return want != NO_COVER;
}
/* The story has films and pages of its own between two matches, and nothing loads before them: the offer ends with the page it belongs to.
 * A lost match tells nobody (the won one: records.cpp): a page of the title is open there, with the player's vehicle destroyed
 * or without a pause (the pause menu is such a page too). */
bool s_lost;
bool wrecked()      /* the vehicle of the player who sits here (the same test as in cheats.cpp) */
{
    const uint32_t n = std::min(vm_read32(0x012A22DCu), 16u);
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t car = vm_read32(0x012A2290u + 4u * i); if (car < 0x10000u || car >= 0x50000000u) continue;
        const uint32_t who = vm_read32(car + 0x4218u); if (who < 0x10000u || who >= 0x50000000u || (vm_read32(who + 0x8E84u) & 0x13u) != 0x11u) continue;
        const uint32_t health = vm_read32(car + 0x28u); return !health || health >> 31;      /* a float: 0 or below */
    }
    return false;
}
void story_pages()
{
    if (s_story_page) { if (s_playing) s_story_page = now(); if (now() - s_story_page > 1) { s_story_page = 0; s_lost = s_page = s_offer = false; s_ask = 0; } }
    static double open; const double n = now();
    char page[40] = ""; tm_menu_mouse_page(page, sizeof page);
    if (!tm_story_match() || page[0] != '#' || ((vm_read8(0x017B0D18u) || vm_read8(0x017B0D1Au)) && !wrecked())) { open = 0; return; }
    if (s_filming) { if (!open) open = n; if (n - open > 1.5) { fprintf(stderr, "[replay] a story match is over, page %s\n", page); tm_replay_story_page(); s_lost = true; } }
    else if (s_lost && s_story_page) s_story_page = n;
}
void host()
{
    bool on = false, s_world_was = false; int keys = -1, badge = -1 /* the second it shows */;
    for (;; Sleep(30)) {
        test_keys(); story_pages(); const bool film = s_offer && can_open(), world = s_page && world_kept(), offer = film || world;
        if (cover()) { s_covered = true; on = false; keys = -1; s_world_was = true; badge = -1; if (s_list_film) { s_covered = false; watch(); s_list_film = false; } continue; }
        if (world_playing()) {
            if (const int a = s_ask.exchange(0)) { int w = 0; const struct { int from, to; } t[] = { { PAUSE, WORLD_PAUSE }, { SLOWER, WORLD_SLOWER }, { FASTER, WORLD_FASTER }, { NEXT, WORLD_NEXT }, { BEFORE, WORLD_BEFORE }, { WORLD, WORLD_FREE }, { CLOSE, WORLD_CLOSE } }; for (const auto& e : t) if (a & e.from) w |= e.to; world_ask(w); s_touched = now(); }
            ReplayPanel p; world_panel(p); const bool show = !world_wanted() && (p.paused || now() - s_touched < 4); if (show) { p.offer = false; p.world = true; p.keys = cellPad_keyboard_active(); p.xbox = xbox(); show_panel(p); badge = -1; }
            else if (badge != (int)p.at) { badge = (int)p.at; p.badge = true; show_panel(p); }      /* always to be seen that this is no match */
            rsx_live_draw_screen_on(0, show ? 1 : 2); on = false; keys = -1; s_world_was = true; if (!show) s_panel_w = 0; continue;
        }
        if (s_world_was) { s_world_was = false; rsx_live_draw_screen_on(0, 0); s_panel_w = 0; } s_covered = false;
        if (offer) { const int k = cellPad_keyboard_active() | (film ? 2 : 0) | (world ? 4 : 0); if (!on || k != keys) { ReplayPanel p; p.film = film; p.world = world; p.keys = k & 1; p.xbox = xbox(); show_panel(p); keys = k; } }
        if (offer != on) { on = offer; rsx_live_draw_screen_on(0, on); if (!on) s_panel_w = 0; }
        const int a = s_ask.exchange(0); if (a & OPEN && can_open()) { on = false; watch(); } else if (a & WORLD && s_page && world_kept()) { s_touched = now() + 8; world_play(); }
    }
}

/* A file or a map to edit is opened: from the main menu to the match as a player goes, ONE PLAYER, CHALLENGE, the match's own choices (replay_world.cpp puts them in), any vehicle. */
void open_file(uint16_t* b)
{
    static std::string at; static double since, pressed, began; static uint32_t hold; if (s_open_again.exchange(false)) { at = "?"; began = 0; hold = 0; } char name[40]; tm_menu_mouse_page(name, sizeof name); const double n = now();
    if (at != name) { at = name; since = n; hold = 0; fprintf(stderr, "[replay] page \"%s\"\n", name); if (!began && (at == "MainMenu" || at == "OptionsMenu")) began = n; }
    const bool edit = s_edit != 0;
    if (began && n - began > 60) { if (edit) s_edit = 0; else world_forget(); fprintf(stderr, "[replay] the replay could not be opened: it stopped at \"%s\"\n", name); return; }
    if (hold) { if (n - pressed < .1) { b[2] = (uint16_t)(hold & 255); b[3] = (uint16_t)(hold >> 8); b[hold == 0x4000 ? 14 : hold == 0x2000 ? 13 : hold == 0x40 ? 11 : 10] = 255; } else if (n - pressed > .45) hold = 0; return; }
    const auto press = [&](uint32_t k) { hold = k; pressed = n; }; const auto choose = [&](int item) { const int f = tm_menu_mouse_focus(); if (f >= 0) press(f == item ? 0x4000 : f < item ? 0x40 : 0x10); };
    if (n - since < .5) return;
    if (at == "OptionsMenu") press(0x2000);      /* the list was opened there */
    else if (at == "MainMenu") choose(0); else if (at == "_1pModes") choose(2);
    else if (at == "GameSetup_1P") { if (edit ? s_edit_right > 10 : world_setup_right()) press(0x4000); }
    else if (at == "carsel_MP") { if (n - since > 1.2) { if (!edit) world_go(); press(0x4000); } }
    else if (began && !at.empty() && n - since > 3) press(0x4000);      /* a message */
}

/* From the results page to the main menu: its last word, "Quit", then back from whatever page comes. */
void leave(uint16_t* b)
{
    static double began, pressed; static uint32_t hold; static std::string at, results; char name[40]; tm_menu_mouse_page(name, sizeof name); const double n = now(); if (!began || n - pressed > 60) { began = n; hold = 0; at = "?"; results = name; }
    if (at != name) { at = name; pressed = n; fprintf(stderr, "[replay] leaving: page \"%s\", focus %d\n", name, tm_menu_mouse_focus()); if (at == "MainMenu") { began = 0; if (tm_bench_on() && tm_bench_next()) s_open_again = true; s_leave = false; return; } }
    if (hold && n - pressed < .1) { b[2] = (uint16_t)(hold & 255); b[3] = (uint16_t)(hold >> 8); b[hold == 0x4000 ? 14 : hold == 0x20 ? 8 : hold == 0x80 ? 9 : 13] = 255; return; }
    if (n - pressed < .5) return;
    const int focus = tm_menu_mouse_focus(); hold = s_page ? at == results ? focus >= 0 && focus < 2 ? 0x20u : 0x4000u : focus > 0 ? 0x80u : 0x4000u /* "are you sure": yes is the first */ : at.empty() ? 0 : 0x2000u; if (hold) pressed = n;
}
int (*s_key_next)(int); void (*s_pad_next)(uint32_t, uint16_t*);
int on_key(int k)
{
    if (tm_bench_on()) { if (k == VK_ESCAPE) tm_bench_stop("stopped"); return 1; }
    if (s_cover) {
        const struct { int key, ask; } keys[] = { { VK_UP, UP }, { 'W', UP }, { VK_DOWN, DOWN }, { 'S', DOWN }, { VK_RETURN, OK }, { VK_SPACE, OK }, { VK_F3, WORLD }, { VK_ESCAPE, CLOSE }, { VK_BACK, CLOSE } }; for (const auto& e : keys) if (e.key == k) { s_ask |= e.ask; return 1; }
        if (s_cover == LIST && (k == 'K' || k == VK_DELETE)) { s_ask |= k == 'K' ? SAVE : REMOVE; return 1; }
        if (k != VK_F9 && k != VK_F10 && k != VK_F11) return 1;
    }
    if (world_playing()) {
        const struct { int key, ask; } keys[] = { { VK_SPACE, PAUSE }, { VK_RETURN, PAUSE }, { 'C', NEXT }, { 'V', BEFORE }, { 'F', WORLD }, { '1', SLOWER }, { '2', FASTER }, { VK_ESCAPE, CLOSE }, { VK_BACK, CLOSE } };
        for (const auto& e : keys) if (e.key == k) { s_ask |= e.ask; return 1; }
        if (k != VK_F6 && k != VK_F7 && k != VK_F9 && k != VK_F10 && k != VK_F11) return 1;
    }
    if (k == VK_F3) { if (!s_playing && s_page && world_kept()) s_ask |= WORLD; return 1; }
    if (k == VK_F4) { if (s_playing) s_ask |= CLOSE; else if (can_open()) s_ask |= OPEN; return 1; }
    if (s_playing) {
        const struct { int key, ask; } keys[] = { { VK_SPACE, PAUSE }, { VK_RETURN, PAUSE }, { VK_LEFT, BACK }, { VK_RIGHT, ON }, { VK_UP, NEXT }, { VK_DOWN, BEFORE }, { 'Q', SLOWER }, { 'E', FASTER }, { 'S', SAVE }, { VK_ESCAPE, CLOSE }, { VK_BACK, CLOSE } };
        for (const auto& e : keys) if (e.key == k) { s_ask |= e.ask; return 1; }
        if (k != VK_F9 && k != VK_F10 && k != VK_F11) return 1;
    }
    return s_key_next ? s_key_next(k) : 0;
}
void on_pad(uint32_t port, uint16_t* b)          /* the keyboard comes this way too, as a controller */
{
    static uint32_t was[8]; const uint32_t is = b[2] | b[3] << 8, fresh = port < 8 ? is & ~was[port] : 0; if (port < 8) was[port] = is;
    if (tm_online_page(nullptr, nullptr)) { if (s_pad_next) s_pad_next(port, b); return; }      /* online_go.cpp presses, and blanks what the player does */
    if (s_cover == OVER || s_cover == LIST || s_leave) {
        if (!cellPad_keyboard_active()) { const struct { uint32_t b; int ask; } keys[] = { { 0x10, UP }, { 0x40, DOWN }, { 0x4000, OK }, { 0x1000, s_cover == LIST ? REMOVE : WORLD }, { 0x2000, s_cover == LIST ? CLOSE : 0 }, { 0x8000, s_cover == LIST ? SAVE : 0 } }; for (const auto& e : keys) if (fresh & e.b) s_ask |= e.ask; }
        b[2] = b[3] = 0; b[4] = b[5] = b[6] = b[7] = 128; for (int i = 8; i < 20; i++) b[i] = 0; s_swallow = true; if (s_leave && port == 0) leave(b); return;
    }
    if (s_edit) { b[2] = b[3] = 0; b[4] = b[5] = b[6] = b[7] = 128; for (int i = 8; i < 20; i++) b[i] = 0; s_swallow = true; if (port == 0 && s_edit == 1) open_file(b); return; }
    if (s_again) { b[2] = b[3] = 0; b[4] = b[5] = b[6] = b[7] = 128; for (int i = 8; i < 20; i++) b[i] = 0; s_swallow = true; if (s_again == 1 && s_pad_next) s_pad_next(port, b); return; }
    if (world_playing()) {
        tm_camera_pad(b); static double since, pressed; const double n = now();
        if (!cellPad_keyboard_active()) { const struct { uint32_t b; int ask; } keys[] = { { 0x4000, PAUSE }, { 0x400, BEFORE }, { 0x800, NEXT }, { 0x1000, WORLD }, { 0x80, SLOWER }, { 0x20, FASTER }, { 0x2000, CLOSE } }; if (!tm_bench_on()) for (const auto& e : keys) if (fresh & e.b) s_ask |= e.ask; }
        b[2] = b[3] = 0; b[4] = b[5] = b[6] = b[7] = 128; for (int i = 8; i < 20; i++) b[i] = 0; s_swallow = true;
        if (world_opening()) { if (port == 0) open_file(b); return; }
        if (!world_wanted()) { since = 0; if (port == 0) world_pad(b, false); return; }
        if (!since) since = pressed = n;      /* "Battle", the first word of the page, is chosen the way a player does it */
        if (n - since > 12) { world_forget(); since = 0; fprintf(stderr, "[replay] the match could not be started again\n"); return; }
        if (port == 0 && n - pressed > .35) { const int focus = tm_menu_mouse_focus(); static int told = -9; if (focus != told) fprintf(stderr, "[replay] focus %d\n", told = focus); if (focus > 0) { b[2] = 0x80; b[9] = 255; } else { b[3] = 0x40; b[14] = 255; } if (n - pressed > .47) pressed = n; }
        return;
    }
    if (!cellPad_keyboard_active()) {
        if (s_playing) { const struct { uint32_t b; int ask; } keys[] = { { 0x4000, PAUSE }, { 0x80, BACK }, { 0x20, ON }, { 0x10, NEXT }, { 0x40, BEFORE }, { 0x400, SLOWER }, { 0x800, FASTER }, { 0x8000, SAVE }, { 0x2000, CLOSE }, { 0x1, CLOSE } }; for (const auto& e : keys) if (fresh & e.b) s_ask |= e.ask; }
        else if (fresh & 1 && s_offer && can_open()) s_ask |= OPEN;
        else if (fresh & 0x1000 && s_page && world_kept()) s_ask |= WORLD;
    }
    if (port == 0 && !s_playing) world_pad(b, true);
    if (s_playing || s_swallow) { if (!s_playing && !is) s_swallow = false; b[2] = b[3] = 0; b[4] = b[5] = b[6] = b[7] = 128; for (int i = 8; i < 20; i++) b[i] = 0; }
    else if (s_pad_next) s_pad_next(port, b);
}
bool s_on;
}

/* A mouse report in the window's pixels (menu_mouse.cpp): 1 = it is the replay's. */
extern "C" int tm_replay_mouse(unsigned msg, int x, int y, int w, int h, int wheel)
{
    const int pw = (int)s_panel_w, ph = (int)s_panel_h, x0 = (w - pw) / 2, y0 = h - ph - h / 13; const bool in = pw && x >= x0 && x < x0 + pw && y >= y0 && y < y0 + ph;
    if (s_cover) {
        const double high = std::min((double)h, w * 9 / 16.), wide = high * 16 / 9, px = (x - w / 2.) / wide;
        if (s_cover == LIST) {
            const double at = (y - (h - high) / 2) / high - REPLAY_LINE_TOP; const int i = (int)floor(at / REPLAY_LINE_STEP); if (msg == WM_RBUTTONDOWN) s_ask |= CLOSE; if (msg == WM_MOUSEWHEEL && wheel) s_wheel += wheel > 0 ? 1 : -1;
            std::lock_guard<std::mutex> l(s_list_lock); if ((msg == WM_MOUSEMOVE || msg == WM_LBUTTONDOWN) && fabs(px) < REPLAY_LINE_WIDE / 2 && at >= 0 && i < REPLAY_LINES && at - i * REPLAY_LINE_STEP < REPLAY_LINE_HIGH && s_list_first + i < list_rows()) { s_focus = s_list_first + i; if (msg == WM_LBUTTONDOWN) s_ask |= OK; }
            return 1; }
        const double py = (y - (h - high) / 2) / high - REPLAY_ITEM_TOP; const int i = (int)floor(py / REPLAY_ITEM_STEP);
        if (s_cover == OVER && fabs(px) < REPLAY_ITEM_WIDE / 2 && py >= 0 && i < (int)choices().size() && py - i * REPLAY_ITEM_STEP < REPLAY_ITEM_HIGH) { s_focus = i; if (msg == WM_LBUTTONDOWN) s_ask |= OK; }
        return 1;
    }
    if (!s_playing) { if (msg == WM_LBUTTONDOWN && in && s_offer && can_open()) { s_ask |= OPEN; return 1; } return 0; }
    if (msg == WM_RBUTTONDOWN) s_ask |= CLOSE;
    else if (msg == WM_LBUTTONDOWN) { const double f = ((x - x0) / (double)std::max(1, pw) - REPLAY_BAR) / (1 - 2 * REPLAY_BAR); if (in && y < y0 + ph * 3 / 5) s_ask_at = std::clamp(f, 0., 1.); else if (!in) s_ask |= PAUSE; }
    return 1;
}
extern "C" void tm_replay_load(int match) { if (int menus = 1; match) { s_edit.compare_exchange_strong(menus, 2); menus = 1; s_again.compare_exchange_strong(menus, 2); } s_page = false; s_story_page = 0; if (!s_on) return; if (s_playing) s_ask |= CLOSE; s_offer = false; if (match == 2) return; if (!s_filming && s_armed) send({ Job::CLOSE, -1, nullptr, 0, 0, 0, {} });
    static const bool film = [] { const char* e = getenv("TM_FILM"); return e && *e == '1'; }();      /* costs up to a quarter of the frames: only for who wants it */
    stop_filming(); s_armed = match != 0 && film && !tm_bench_on(); if (!s_armed) return;
    uint32_t w = 0, h = 0; rsx_live_draw_output_size(&w, &h); std::lock_guard<std::mutex> l(s_clock_lock); s_w = s_h = 0; if (w && h) film_size(w, h); s_ready = false; send({ Job::BEGIN, -1, nullptr, s_w, s_h, 0, {} });
}      /* WorldLoader::loadGame / loadUi */
extern "C" void tm_replay_moved(void)            /* the match moves on (records.cpp), on the title's thread */
{
    if (!s_on) return;
    { std::lock_guard<std::mutex> l(s_clock_lock); if (s_armed) { s_clock = 0; s_step = -1; s_sound_at = 0; s_seen = now(); } s_moved = now(); }
    if (s_armed) { s_armed = false; s_ready = false; { std::lock_guard<std::mutex> l(s_marks_lock); s_marks.clear(); } s_kills = -1; s_filming = true; }
    static double looked; if (!s_filming || now() - looked < .05) return;
    looked = now(); int all = 0; for (uint32_t i = 0; i < 16; i++) all += vm_read16(0x015CEB94u + 0x54u * i + 0x10u);
    if (s_kills >= 0 && all > s_kills) { double t; { std::lock_guard<std::mutex> l(s_clock_lock); t = s_clock; } std::lock_guard<std::mutex> l(s_marks_lock); s_marks.push_back(t); }
    s_kills = all;
}
/* The story's page after a won match (records.cpp, once a frame while it is open), or a lost one (story_pages): the film is offered as long as it is there. */
extern "C" void tm_replay_results(void);
extern "C" void tm_replay_story_page(void) { if (!s_on) return; if (!s_story_page) tm_replay_results(); s_story_page = now(); }
/* The game is being closed: a film that is running is finished first (some hundredths of a second), or it could not be played. */
extern "C" void tm_replay_quit(void) { stop_filming(); for (int i = 0; s_closing && i < 300; i++) Sleep(10); }
extern "C" void tm_replay_results(void) { s_page = true; if (!s_on) return; /* a replay from the list is left through its results without the filming too */ if (s_filming) { s_offer = true; stop_filming(); } else if (s_ready) s_offer = true; }      /* a results screen */
/* The setup page is open (replay_world.cpp), on the title's thread: the map to be edited is put there. */
void tm_edit_setup(uint32_t page)
{
    if (s_edit != 1) return; const uint32_t sel = vm_read32(page + 0x1FCu); if (sel < 0x10000u || sel >= 0x50000000u) return;
    if (vm_read8(sel + 0x30u) == s_edit_map) s_edit_right++; else { s_edit_right = 0; vm_write8(sel + 0x30u, (uint8_t)s_edit_map); }
}
/* camera.cpp: 1 = the match for the editor is there or comes; the editor is open now. */
bool tm_replay_covered() { return s_covered; }
void tm_replay_list() { if (!s_cover && !s_playing && !world_playing()) { s_ask = 0; s_list = true; } }      /* the row REPLAYS (main_menu.cpp) */
int tm_edit_wanted() { return s_edit == 2 ? 1 : s_again == 2 ? 2 : 0; }      /* 2: only the loading page is to go */
void tm_edit_opened() { s_edit = 0; s_again = 0; }
void tm_edit_again(const char* design)
{
    if (!design) { s_again = 0; return; }
    { std::lock_guard<std::mutex> l(s_again_lock); s_again_about = design; for (char& c : s_again_about) c = (char)toupper((unsigned char)c); } s_again = 1;
}
extern "C" void tm_replay_init(void)
{
    static const char* const maps[9][2] = { {}, { "city", "DIESEL CITY" }, { "canals", "WATKYNS HARBOR" }, { "chase", "DIABLO PASS" }, { "times", "METRO SQUARE" }, { "arena", "BLACK ROCK STADIUM" }, { "suburbs", "SUNSPRINGS" }, { "park", "THRILLS AND SPILLS PARK" }, { "rooftops", "SKYLINE" } };
    if (const char* m = getenv("TM_EDIT_MAP"); m && *m) for (int i = 1; i < 9; i++) if (!strcmp(m, maps[i][0])) { s_edit_map = i; s_edit_about = maps[i][1]; const char* d = getenv("TM_ARENA"); if (d && *d) { std::string n = d; for (char& c : n) c = (char)toupper((unsigned char)c); s_edit_about += "   " + n; } s_edit = 1; fprintf(stderr, "[editor] going to %s\n", m); }
    const char* e = getenv("TM_REPLAY"); const wchar_t* f = _wgetenv(L"TM_REPLAY_OPEN"); if (f && !*f) f = nullptr; const char* film = getenv("TM_FILM"); const bool on = !e || *e != '0' || (film && *film == '1') || f || tm_bench_on();
    if (f && !tm_bench_on()) world_open(wcschr(f, L':') ? f : folder() + L"\\" + f);
    s_on = on; s_key_next = g_rsx_window_key_hook; g_rsx_window_key_hook = on_key; s_pad_next = cellPad_taken_hook; cellPad_taken_hook = on_pad;
    sound_extra(on ? beside : tm_our_sounds_mix); if (on) { rsx_live_draw_tape(want, got); std::thread(pack).detach(); } std::thread(host).detach();
}
#else
extern "C" { void tm_replay_init(void) {} void tm_replay_load(int) {} void tm_replay_moved(void) {} void tm_replay_results(void) {} int tm_replay_mouse(unsigned, int, int, int, int, int) { return 0; } void tm_replay_story_page(void) {} void tm_replay_quit(void) {} }
void tm_replay_list() {} void tm_edit_setup(uint32_t) {} int tm_edit_wanted() { return 0; } void tm_edit_opened() {} void tm_edit_again(const char*) {}
#endif
