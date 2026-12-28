/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* My Arena's editor in the game: F12 in a challenge match (or F1, page GAME). The match stands still and the photo camera (camera.cpp) flies; what
 * the middle of the picture points at can be taken, carried, turned and put down. docs/my-arena.md
 *
 * The scene moves at once: the title keeps the .ngp of a map in memory as it is in the file, and arena_map::Live says which words
 * of it a change makes different. The collision, the pick-ups and the start places are read when a match loads, so saving writes the
 * design (arena.cpp) and presses Restart in the title's pause menu. Nothing is written without that. */
#if defined(TM_TITLE_BCES01400)
#include "ppu_recomp.h"
#include "editor.h"
#include "game_menu.h"
#include <algorithm>
#include <atomic>
#include <math.h>
#include <memory>
#include <mutex>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <thread>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

extern "C" { void rsx_live_draw_output_size(uint32_t* w, uint32_t* h); int rsx_live_draw_menu_set(const void* rgba, uint32_t w, uint32_t h, float shade); void rsx_live_draw_menu_on(int on); int cellPad_keyboard_active(void); extern volatile int g_rsx_window_menu; }
void tm_draw_distance_set(uint32_t at, float own);      /* draw_distance.cpp */
void tm_photo_note(const char* what);                    /* camera.cpp */
int tm_menu_list(int& count);                            /* menu_mouse.cpp */

namespace {
using namespace arena_map;
constexpr double DEG = 57.29577951308232;
const char* const TYPES[18] = { "SILVER MISSILES", "FIRE MISSILE", "SLIM MISSILE", "KIND 3 (SHOWS NOTHING)", "ORANGE BUNDLE", "REMOTE CAR", "RED LIGHT BALL", "TURBO", "HEALTH", "KIND 9 (SHOWS NOTHING)", "FLAMING CLOWN HEAD", "SMALL DEVICE WITH LIGHTS",
    "KIND 12 (SHOWS NOTHING)", "SNIPER RIFLE", "LARGE PURPLE MISSILE", "THREE SMALL MISSILES", "KIND 16 (SHOWS NOTHING)", "SHOTGUN" };      /* as in launcher/ui/text.js */
const char* const KIND_NAMES[KINDS] = { "THING", "PICK-UP", "START PLACE" };

struct Mark { float x, y; uint8_t kind, look /* 0 as the map has it, 1 changed, 2 pointed at, 3 held */; uint32_t colour; float size; };
struct View { std::vector<Mark> marks; EditorPanel panel; double shape = 16 / 9.; };
std::mutex s_view_lock; View s_view; uint32_t s_view_no;
std::atomic<bool> s_on{ false }; std::atomic<int> s_acts{ 0 };

/* What has been read for the map: on a thread of its own, about a second. */
struct Loaded { std::string map; std::unique_ptr<Live> live; Info info; std::string error; uint32_t base = 0; };
std::shared_ptr<Loaded> s_have; std::atomic<bool> s_busy{ false }; std::mutex s_have_lock;

std::vector<Edit> s_edit, s_begun; std::vector<std::vector<Edit>> s_undo; std::string s_name;
int s_kind = MOVE, s_at = -1; bool s_held; double s_away, s_grip[3] /* from the point that is carried to the thing's place */; ULONGLONG s_note_until; std::string s_note; bool s_leave_asked; ULONGLONG s_leave_until;
std::atomic<ULONGLONG> s_restart{ 0 };

void say(const std::string& what, int ms = 3500) { s_note = what; s_note_until = GetTickCount64() + ms; }
uint32_t swap(uint32_t v) { return _byteswap_ulong(v); }

/* Where the title has the scene: the first thing's node is looked for, and all the others have to be where they belong then. */
uint32_t find_scene(const Live& l)
{
    const auto& all = l.objects(); if (all.empty()) return 0; const uint32_t first = all[0].nodes[0], n = l.size(); uint32_t sign[14]; for (int i = 0; i < 14; i++) sign[i] = swap(l.word(first + 4 * i));
    for (uint64_t a = 0x30000000u; a < 0x50000000u;) {
        MEMORY_BASIC_INFORMATION m; if (!VirtualQuery(vm_base + a, &m, sizeof m)) break;
        const uint64_t lo = a, hi = std::min<uint64_t>(0x50000000u, (uint64_t)((uint8_t*)m.BaseAddress + m.RegionSize - vm_base)); a = hi; if (m.State != MEM_COMMIT || !(m.Protect & (PAGE_READWRITE | PAGE_READONLY))) continue;
        for (uint64_t w = (lo + 3) & ~3ull; w + sizeof sign <= hi; w += 4) {
            if (*(const uint32_t*)(vm_base + w) != sign[0] || memcmp(vm_base + w, sign, sizeof sign) || w < 0x30000000ull + first) continue;
            const uint32_t base = (uint32_t)w - first; if (base + (uint64_t)n > 0x50000000u) continue; bool ok = true;
            for (const Object& o : all) for (uint32_t k : o.nodes) for (int i = 0; i < 14 && ok; i++) { MEMORY_BASIC_INFORMATION q; if (!i && (!VirtualQuery(vm_base + base + k, &q, sizeof q) || q.State != MEM_COMMIT)) { ok = false; break; } ok = vm_read32(base + k + 4 * i) == l.word(k + 4 * i); }
            if (ok) return base; } }
    return 0;
}
void load(const std::string& map, const std::vector<Edit>& now)
{
    if (s_busy.exchange(true)) return; { std::lock_guard<std::mutex> l(s_have_lock); s_have.reset(); }
    std::thread([map, now] {
        auto h = std::make_shared<Loaded>(); h->map = map; const char* root = getenv("PS3_VFS_ROOT"); const std::string usr = std::string(root ? root : "input") + "/PS3_GAME/USRDIR"; const DWORD t = GetTickCount();
        try { h->live.reset(new Live(usr, map)); h->info = info(usr, map); h->live->set(now); h->base = find_scene(*h->live); if (!h->base) h->error = "THE SCENE WAS NOT FOUND IN MEMORY"; }
        catch (const std::exception& e) { h->error = e.what(); }
        fprintf(stderr, "[editor] %s: %zu things, scene at %08X, %lu ms%s%s\n", map.c_str(), h->live ? h->live->objects().size() : 0, h->base, GetTickCount() - t, h->error.empty() ? "" : ": ", h->error.c_str());
        { std::lock_guard<std::mutex> l(s_have_lock); s_have = h; } s_busy = false;
    }).detach();
}
void write(Loaded& h) { if (h.base) for (const Word& w : h.live->set(s_edit)) if (w.distance) { float f; memcpy(&f, &w.value, 4); tm_draw_distance_set(h.base + w.at, f); } else *(volatile uint32_t*)(vm_base + h.base + w.at) = swap(w.value); }

/* ---- the things ---- */
int count(const Loaded& h, int k) { return (int)(k == MOVE ? h.live->objects().size() : k == PICKUP ? h.info.pickups.size() : h.info.ways.size()); }
Edit* edit_of(int k, int i) { for (Edit& e : s_edit) if (e.kind == k && e.id == i) return &e; return nullptr; }
bool usable(const Loaded& h, int k, int i) { return k == MOVE ? !h.live->objects()[i].state || edit_of(k, i) : k == PICKUP || h.info.ways[i].type == 1 || h.info.ways[i].type == 2; }
const float* own(const Loaded& h, int k, int i) { return k == MOVE ? h.live->objects()[i].place + 9 : k == PICKUP ? h.info.pickups[i].at : h.info.ways[i].at; }
void place(const Loaded& h, int k, int i, double p[3]) { const float* o = own(h, k, i); const Edit* e = edit_of(k, i); for (int j = 0; j < 3; j++) p[j] = !e ? o[j] : k == MOVE ? o[j] + e->v[j] : e->v[j]; }
/* the middle of what is seen of it */
void middle(const Loaded& h, int k, int i, double p[3])
{
    place(h, k, i, p); if (k != MOVE) { p[2] += 4; return; }
    const Object& o = h.live->objects()[i]; const Edit* e = edit_of(k, i); const double a = e ? e->v[3] / DEG : 0, x = o.middle[0] - o.place[9], y = o.middle[1] - o.place[10];
    p[0] += x * cos(a) - y * sin(a); p[1] += x * sin(a) + y * cos(a); p[2] += o.middle[2] - o.place[11];
}
double size(const Loaded& h, int k, int i) { return k == MOVE ? std::max(2.f, h.live->objects()[i].radius) : 6; }
int type_of(const Loaded& h, int i) { const Edit* e = edit_of(PICKUP, i); const int t = e ? (int)e->v[3] : h.info.pickups[i].type; return t; }
/* The ground there, as high as the nearest way points say (mapedit.js ground_at). */
double ground(const Loaded& h, double x, double y, double z)
{
    double r[3] = { 1e30, 1e30, 1e30 }, up[3] = {}; for (const Point& w : h.info.ways) { double d = hypot(w.at[0] - x, w.at[1] - y) + 3 * fabs(w.at[2] - z), u = w.at[2]; for (int i = 0; i < 3; i++) if (d < r[i]) { std::swap(d, r[i]); std::swap(u, up[i]); } }
    double sum = 0, by = 0; for (int i = 0; i < 3; i++) if (r[i] < 1e29) { const double k = 1 / (r[i] * r[i] + 1); sum += k * up[i]; by += k; } return by ? sum / by : z;
}
void remember() { s_undo.push_back(s_edit); if (s_undo.size() > 100) s_undo.erase(s_undo.begin()); s_leave_asked = false; }
bool put(Loaded& h, int k, int i, const double p[3], double last)      /* to this place; last: the turn, or the kind of pick-up */
{
    const std::vector<Edit> was = s_edit; Edit* e = edit_of(k, i); if (!e) { s_edit.push_back({ k, i, {} }); e = &s_edit.back(); } const float* o = own(h, k, i);
    for (int j = 0; j < 3; j++) e->v[j] = std::max(-20000., std::min(20000., k == MOVE ? p[j] - o[j] : p[j]));
    e->v[3] = k == MOVE ? remainder(last, 360) : k == PICKUP ? last : 0;
    if (text(k, s_edit).size() > LONGEST) { s_edit = was; say("THE DESIGN IS FULL: NO MORE CHANGES OF THIS KIND"); return false; } return true;
}
double last_of(const Loaded& h, int k, int i) { const Edit* e = edit_of(k, i); return e ? e->v[3] : k == PICKUP ? h.info.pickups[i].type : 0; }
bool same(const std::vector<Edit>& a, const std::vector<Edit>& b) { for (int k = 0; k < KINDS; k++) if (text(k, a) != text(k, b)) return false; return true; }

bool project(const EditorEye& c, const double p[3], double& x, double& y, double& z)
{
    double d[3], r = 0, u = 0; z = 0; for (int i = 0; i < 3; i++) { d[i] = p[i] - c.at[i]; r += d[i] * c.right[i]; u += d[i] * c.up[i]; z += d[i] * c.ahead[i]; } if (z < 1) return false; x = r / (z * c.across); y = u / (z * c.high); return fabs(x) < 1.1 && fabs(y) < 1.1;
}
/* What the middle of the picture points at: the ray has to pass through it; of those the one it meets best, small and near first. */
int pointed(const Loaded& h, const EditorEye& c)
{
    int best = -1; double least = 1e30;
    for (int i = 0, n = count(h, s_kind); i < n; i++) if (usable(h, s_kind, i)) {
        double p[3], along = 0, all = 0; middle(h, s_kind, i, p); for (int j = 0; j < 3; j++) { const double d = p[j] - c.at[j]; along += d * c.ahead[j]; all += d * d; } if (along < 3 || along > 3000) continue;
        const double off = sqrt(std::max(0., all - along * along)), r = std::max(size(h, s_kind, i), along * .02); if (off > r) continue;
        const double score = (off / r + .15) * (r + 20) + along * .05; if (score < least) { least = score; best = i; } }
    return best;
}

/* ---- the picture over the scene: drawn on a thread of its own ---- */
struct Sheet {
    int w = 0, h = 0; std::vector<uint8_t> px; std::vector<int> used;      /* rows that are not empty */
    void clear(int w_, int h_) { if (w != w_ || h != h_) { w = w_; h = h_; px.assign((size_t)w * h * 4, 0); used.assign(h, 0); return; } for (int y = 0; y < h; y++) if (used[y]) { memset(&px[(size_t)y * w * 4], 0, (size_t)w * 4); used[y] = 0; } }
    void put(int x, int y, uint32_t c, double a) { if (x < 0 || y < 0 || x >= w || y >= h || a <= 0) return; a = std::min(1., a); uint8_t* p = &px[((size_t)y * w + x) * 4]; used[y] = 1; for (int i = 0; i < 4; i++) p[i] = (uint8_t)lround((i < 3 ? (c >> (16 - 8 * i) & 255) : 255) * a + p[i] * (1 - a)); }
    void diamond(double cx, double cy, double r, uint32_t c, double a) { for (int y = (int)(cy - r - 2); y <= cy + r + 2; y++) for (int x = (int)(cx - r - 2); x <= cx + r + 2; x++) { const double d = (fabs(x + .5 - cx) + fabs(y + .5 - cy) - r) * .707; put(x, y, 0x0b0d0f, a * std::clamp(1.8 - d, 0., 1.)); put(x, y, c, a * std::clamp(.5 - d, 0., 1.)); } }
    void ring(double cx, double cy, double r, double wide, uint32_t c, double a) { for (int y = std::max(0, (int)(cy - r - wide)); y <= std::min(h - 1., cy + r + wide); y++) { const double dy = y + .5 - cy, o = (r + wide) * (r + wide) - dy * dy; if (o < 0) continue; const double in = std::max(0., (r - wide) * (r - wide) - dy * dy), a0 = sqrt(in), a1 = sqrt(o);
        for (int s = -1; s <= 1; s += 2) for (int x = (int)(cx + (s < 0 ? -a1 : a0)) - 1; x <= (int)(cx + (s < 0 ? -a0 : a1)) + 1; x++) put(x, y, c, a * std::clamp(wide * .5 + .5 - fabs(hypot(x + .5 - cx, dy) - r), 0., 1.)); } }
};
void painter()
{
    Sheet s; PerfPicture panel; EditorPanel of; int pw = 0, ph = 0; uint32_t seen = 0; bool shown = false;
    for (;;) {
        Sleep(16); if (!s_on || tm_game_menu_open()) { if (shown && !tm_game_menu_open()) rsx_live_draw_menu_on(0); shown = false; seen = 0; if (!s_on) Sleep(50); continue; }
        View v; { std::lock_guard<std::mutex> l(s_view_lock); if (s_view_no == seen) continue; seen = s_view_no; v = s_view; }
        uint32_t w = 0, h = 0; rsx_live_draw_output_size(&w, &h); if (w < 64 || h < 64 || w > 4096 || h > 4096) continue;
        s.clear((int)w, (int)h); const double k = std::max(1., h / 900.);
        if (panel.rgba.empty() || !(of == v.panel) || pw != (int)w || ph != (int)h) { panel = editor_panel_draw(v.panel, (int)w, (int)h); of = v.panel; pw = (int)w; ph = (int)h; }
        const double cx = w / 2., cy = h / 2., half_h = std::min<double>(h, w / v.shape) / 2, half_w = std::min<double>(w, half_h * 2 * v.shape) / 2;      /* the picture in the window: there may be bars */
        for (const Mark& m : v.marks) { const double x = cx + m.x * half_w, y = cy - m.y * half_h;
            if (m.look >= 2) { s.ring(x, y, std::clamp<double>(m.size * half_h, 12 * k, h * .4), (m.look == 3 ? 2.5 : 1.5) * k, m.look == 3 ? 0xffc857 : 0xffffff, .9); s.diamond(x, y, 6 * k, m.colour, 1); }
            else s.diamond(x, y, (m.look ? 5 : m.kind ? 5 : 3.5) * k, m.colour, m.look || m.kind ? .95 : .55); }
        for (int i = 4; i < 11; i++) for (int j = 0; j < 2; j++) for (int q = (int)(i * k); q < (int)((i + 1) * k); q++) { const int a = (int)cx + j - 1, b = (int)cy + j - 1; s.put(a + q, b, 0xffffff, .9); s.put(a - q, b, 0xffffff, .9); s.put(a, b + q, 0xffffff, .9); s.put(a, b - q, 0xffffff, .9); }
        const int x0 = ((int)w - panel.w) / 2, y0 = (int)h - panel.h - (int)(14 * k);
        for (int y = 0; y < panel.h; y++) { const int to = y0 + y; if (to < 0 || to >= (int)h) continue; s.used[to] = 1; for (int x = 0; x < panel.w; x++) { if (x0 + x < 0 || x0 + x >= (int)w) continue; const uint8_t* f = &panel.rgba[((size_t)y * panel.w + x) * 4]; uint8_t* p = &s.px[((size_t)to * w + x0 + x) * 4]; for (int i = 0; i < 4; i++) p[i] = (uint8_t)std::min(255, f[i] + p[i] * (255 - f[3]) / 255); } }
        if (s_on && !tm_game_menu_open() && rsx_live_draw_menu_set(s.px.data(), w, h, 0)) { rsx_live_draw_menu_on(1); shown = true; }
    }
}
uint32_t colour_of(const Loaded& h, int k, int i, bool changed)
{
    if (k == MOVE) return changed ? 0xff8a24 : 0xadb4bc; if (k == START) return h.info.ways[i].type == 1 ? 0x4db2ff : 0xff5a4d;
    static const uint32_t c[6] = { 0xffd54a, 0xff7043, 0x7ce07c, 0x66d9ff, 0xd08bff, 0xff8ac2 }; return c[type_of(h, i) % 6];
}
}      // namespace

void tm_edit_again(const char* design);      /* replay.cpp: its loading page lies over the restart; nullptr = no longer */
static bool s_save_asked; static ULONGLONG s_save_until;
bool editor_on() { return s_on; }
void editor_act(int a) { s_acts |= a; }
void editor_open()
{
    static bool once; if (!once) { once = true; std::thread(painter).detach(); }
    std::string map, why; s_edit.clear(); s_undo.clear(); s_held = false; s_at = -1; s_leave_asked = s_save_asked = false; s_note.clear(); s_acts = 0;
    if (!arena_edit_now(map, s_edit, s_name, why)) { fprintf(stderr, "[editor] not here: %s\n", why.c_str()); MessageBeep(MB_ICONERROR); std::string t = "NO MAP EDITOR HERE: " + why; for (char& c : t) c = (char)toupper((unsigned char)c); tm_photo_note(t.c_str()); return; }
    s_begun = s_edit; load(map, s_edit); s_on = true; fprintf(stderr, "[editor] on: %s, design \"%s\", %zu changes\n", map.c_str(), s_name.c_str(), s_edit.size());
}
void editor_close()      /* the match goes on as it was loaded: its collision never changed */
{
    if (!s_on) return; std::shared_ptr<Loaded> h; { std::lock_guard<std::mutex> l(s_have_lock); h = s_have; } if (h && h->error.empty()) { s_edit = s_begun; write(*h); } s_on = false; fprintf(stderr, "[editor] off\n");
}
bool editor_frame(const EditorEye& c, double turn, double reach, double dt, bool front, bool& saved)
{
    saved = false; std::shared_ptr<Loaded> h; { std::lock_guard<std::mutex> l(s_have_lock); h = s_have; } int act = s_acts.exchange(0); if (!front) act = 0; const ULONGLONG t = GetTickCount64();
    static bool clicked, was_front; static ULONGLONG looked; const bool click = (GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) & 0x8000) != 0;
    if (front && was_front && t - looked < 250 && click && !clicked) { act |= ED_TAKE; fprintf(stderr, "[editor] a click\n"); } clicked = click; was_front = front; looked = t;      /* not the click that brought the window to the front */
    View v; v.shape = c.across / c.high; EditorPanel& p = v.panel; p.keys = cellPad_keyboard_active() != 0; { static const char* const st = getenv("TM_PAD_STYLE"); p.xbox = st && !strcmp(st, "xbox"); }
    const bool ready = h && h->error.empty();
    const bool asked = s_save_asked && t < s_save_until; if (act && !(act & ED_SAVE)) { s_save_asked = false; if (asked) s_note_until = 0; if (asked && act & ED_LEAVE) act &= ~ED_LEAVE; }      /* "not now" */
    if (act & ED_LEAVE) { if (!ready || same(s_edit, s_begun) || (s_leave_asked && t < s_leave_until)) return true; s_leave_asked = true; s_leave_until = t + 4000; say("NOT SAVED YET. ONCE MORE: LEAVE WITHOUT SAVING", 4000); }
    if (!ready) { p.head = h ? "THE EDITOR CANNOT BE USED HERE" : "READING THE MAP"; if (h) for (char ch : h->error) p.about += (char)toupper((unsigned char)ch); }
    else {
        if (act & ED_KIND && !s_held) { s_kind = (s_kind + 1) % KINDS; s_at = -1; }
        if (act & ED_UNDO) { if (s_held) s_held = false; if (s_undo.empty()) say("NOTHING TO UNDO", 1500); else { s_edit = s_undo.back(); s_undo.pop_back(); write(*h); } }
        if (!s_held) s_at = pointed(*h, c);
        if (act & ED_TAKE && s_at >= 0) {
            fprintf(stderr, "[editor] %s %s %d\n", s_held ? "put down" : "taken", KIND_NAMES[s_kind], s_at);
            if (s_held) s_held = false;
            else { remember(); double m[3], q[3]; middle(*h, s_kind, s_at, m); place(*h, s_kind, s_at, q); s_away = 0; for (int j = 0; j < 3; j++) s_away += (m[j] - c.at[j]) * c.ahead[j]; for (int j = 0; j < 3; j++) s_grip[j] = q[j] - (c.at[j] + c.ahead[j] * s_away); s_held = true; } }
        if (s_at >= 0) {
            double q[3], last = last_of(*h, s_kind, s_at); place(*h, s_kind, s_at, q); bool moved = false;
            if (s_held) {
                s_away = std::max(5., std::min(3000., s_away * exp(reach * 1.2 * dt))); double m0[3], m1[3]; for (int j = 0; j < 3; j++) q[j] = c.at[j] + c.ahead[j] * s_away + s_grip[j]; middle(*h, s_kind, s_at, m0);
                if (s_kind == MOVE && turn) { double q0[3]; place(*h, s_kind, s_at, q0); const double a = turn * 90 * dt / DEG, x = q0[0] - m0[0], y = q0[1] - m0[1]; last += a * DEG; m1[0] = x * cos(a) - y * sin(a) - x; m1[1] = x * sin(a) + y * cos(a) - y; for (int j = 0; j < 2; j++) { s_grip[j] += m1[j]; q[j] += m1[j]; } }      /* round its middle */
                moved = true; }
            else if (s_kind == MOVE && turn) { static ULONGLONG since; if (t - since > 400) remember(); since = t; double m[3]; middle(*h, s_kind, s_at, m); const double a = turn * 90 * dt / DEG, x = q[0] - m[0], y = q[1] - m[1]; last += a * DEG; q[0] = m[0] + x * cos(a) - y * sin(a); q[1] = m[1] + x * sin(a) + y * cos(a); moved = true; }
            if (s_kind == PICKUP && act & (ED_TYPE_LESS | ED_TYPE_MORE)) { if (!s_held) remember(); last = ((int)last + (act & ED_TYPE_MORE ? 1 : 17)) % 18; moved = true; }
            if (act & ED_GROUND) { if (!s_held) remember(); const float* o = own(*h, s_kind, s_at); const double z = ground(*h, q[0], q[1], q[2]) + o[2] - ground(*h, o[0], o[1], o[2]); q[2] = z; s_held = false; moved = true; }
            if (moved && put(*h, s_kind, s_at, q, last) && s_kind == MOVE) write(*h);
            if (act & ED_OWN) { if (!s_held) remember(); s_held = false; s_edit.erase(std::remove_if(s_edit.begin(), s_edit.end(), [&](const Edit& e) { return e.kind == s_kind && e.id == s_at; }), s_edit.end()); write(*h); }
        }
        if (act & ED_SAVE) { s_held = false; if (same(s_edit, s_begun)) say("NOTHING HAS CHANGED"); else if (!asked) { s_save_asked = true; s_save_until = t + 8000; const char* const y = p.keys ? "ENTER" : p.xbox ? "Y" : "TRIANGLE", * const no = p.keys ? "ESC" : p.xbox ? "B" : "CIRCLE"; say((std::string("THE MATCH WILL LOAD AGAIN FROM THE START. ") + y + ": SAVE AND LOAD, " + no + ": NOT NOW").c_str(), 8000); fprintf(stderr, "[editor] asked: save and load again?\n"); } else { s_save_asked = false; const std::string n = arena_edit_save(h->map, s_edit); if (n.empty()) say("THE DESIGN COULD NOT BE SAVED"); else { fprintf(stderr, "[editor] saved \"%s\", %zu changes\n", n.c_str(), s_edit.size()); s_begun = s_edit; saved = true; s_restart = t; tm_edit_again(n.c_str()); return true; } } }
        for (int k = 0; k < KINDS; k++) if (k == s_kind) for (int i = 0, n = count(*h, k); i < n; i++) if (usable(*h, k, i)) {
            double m[3], x, y, z; middle(*h, k, i, m); if (!project(c, m, x, y, z)) continue; const bool at = i == s_at, ch = edit_of(k, i) != nullptr; if (!at && !ch && z > (k == MOVE ? 500 : 1500)) continue;
            v.marks.push_back({ (float)x, (float)y, (uint8_t)k, (uint8_t)(at ? s_held ? 3 : 2 : ch), colour_of(*h, k, i, ch), (float)(size(*h, k, i) / (z * c.high)) }); }
        std::stable_sort(v.marks.begin(), v.marks.end(), [](const Mark& a, const Mark& b) { return a.look < b.look; });
        if (s_at >= 0) { double m[3], d = 0; middle(*h, s_kind, s_at, m); for (int j = 0; j < 3; j++) d += (m[j] - c.at[j]) * (m[j] - c.at[j]); char b[160]; const Edit* e = edit_of(s_kind, s_at);
            const std::string what = s_kind == PICKUP ? std::string("PICK-UP: ") + TYPES[std::clamp(type_of(*h, s_at), 0, 17)] : s_kind == START ? h->info.ways[s_at].type == 1 ? "START OF THE PLAYER" : "START OF AN OPPONENT" : "THING " + std::to_string(s_at);
            snprintf(b, sizeof b, "%s%s", what.c_str(), s_held ? "  -  HELD" : e ? "  -  CHANGED" : ""); p.head = b; }
        else p.head = std::string("POINT AT A ") + KIND_NAMES[s_kind];
        char b[160]; snprintf(b, sizeof b, "%s   -   %zu CHANGES%s", s_name.empty() ? "NEW DESIGN" : s_name.c_str(), s_edit.size(), same(s_edit, s_begun) ? "" : ", NOT SAVED"); for (char* q = b; *q; q++) *q = (char)toupper((unsigned char)*q); p.about = b;
        p.held = s_held; p.kind = s_kind;
    }
    if (t < s_note_until) p.note = s_note;
    { std::lock_guard<std::mutex> l(s_view_lock); s_view = std::move(v); if (!++s_view_no) s_view_no = 1; }
    return false;
}

/* START, Restart, YES, by what the title's pages show, and never faster than a player. */
unsigned editor_press()
{
    const ULONGLONG since = s_restart, t = GetTickCount64(); if (!since) return 0; static ULONGLONG began, tapped; static unsigned mask; static bool started; constexpr unsigned NOTHING = 0x80000000u, START_ = 8, RIGHT = 0x20, LEFT = 0x80, CROSS = 0x4000;
    if (began != since) { began = since; tapped = t; mask = 0; started = false; }
    if (t - since > 15000) { s_restart = 0; tm_edit_again(nullptr); fprintf(stderr, "[editor] the match was not started again: choose Restart in the pause menu\n"); return 0; }
    if (t - tapped < 100) return mask ? mask : NOTHING; if (t - tapped < 600) return NOTHING;
    int n; const int at = tm_menu_list(n); const bool paused = vm_read8(0x017B0D18u) || vm_read8(0x017B0D1Au);
    mask = at < 0 ? paused || t - tapped < (started ? 3500u : 700u) ? 0 : START_ : n > 2 ? at == 0 ? RIGHT : at == 1 ? CROSS : LEFT : n == 2 ? at ? LEFT : CROSS : 0;
    if (!mask) return NOTHING; started |= mask == START_; tapped = t; fprintf(stderr, "[editor] restart: %04X (%d of %d)\n", mask, at, n); return mask;
}
void editor_loaded() { if (s_restart.exchange(0)) fprintf(stderr, "[editor] the match starts again with the design\n"); if (s_on) s_on = false; }
#endif
