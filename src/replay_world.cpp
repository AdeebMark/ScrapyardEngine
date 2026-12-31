/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The replay in the world: a challenge match of one player is recorded as it is played (every vehicle's place, its health, every shot)
 * and can be played again in the title itself, with a camera that goes anywhere: F3 on the results page (triangle on a controller).
 * It is also kept as a file (replay_file.cpp): TM_REPLAY_SAVE=0 none, TM_REPLAY_KEEP=<n> the newest n (10; 0 = all). TM_REPLAY_OPEN=<file> plays one:
 * replay.cpp goes through the menus, the page that sets a challenge up gets the choices of the file, the rest is as after a match.
 *
 * To play it the match is started again as "Battle" does it: whole vehicles, whole scenery, the same line-up (func_001D9B1C is asked
 * for the recorded vehicles). Then every vehicle's Havok body is put where the recording has it before each step, with its speed, so
 * the title's own physics carries it to the next place; the shots of the title are held back (func_001EBD80) and the recorded ones
 * fired at their time; nobody can be hurt until the recording says so. Guest addresses of vehicles are the same after a new start.
 *
 * A vehicle (func_001CC2B8 r3, 0xD1B0 bytes each): +0x28 health, +0x68 kind, +0x4218 its player (+0x950C number, +0x8E84 sort), +0x5A78 body;
 * body +0xF0 turn (right, forward, up; 16 bytes each), +0x120 place, +0x130 / +0x140 centre of mass before / after the step, +0x150 / +0x160
 * turn as quaternions, +0x1B0 speed, +0x1C0 turning speed. The match's clock 0x017B0CF0: seconds (double), +0x24 how fast it goes, +0x28 stopped.
 * TM_WORLD_LOG=<file>: testing, what was recorded and how far the title was from it. */
#if defined(_WIN32) && defined(TM_TITLE_BCES01400)
#include "ppu_recomp.h"
#include "match_cars.h"
#include "our_cars.h"
#include "our_weapons.h"
extern "C" int tm_network_match(void);      /* menu_mouse.cpp: with players on other machines */
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>
#include <string>
#include <thread>
#include "perf_panel.h"
#include "replay_file.h"
#include "replay_world.h"
#include "bench.h"

void func_001EBD80_lifted(ppu_context* ctx); void func_002AF3AC_lifted(ppu_context* ctx); void func_001D9B1C_lifted(ppu_context* ctx);
static uint32_t kind_of(uint32_t vehicle) { return tm_our_car_number(vehicle); }      /* its number in the title's table; ours: our_cars.cpp */
extern "C" void rsx_live_draw_hide_over(int on);

namespace {
constexpr int N = REPLAY_BODY; constexpr uint32_t CAR = REPLAY_CAR, CLOCK = 0x017B0CF0u, STOPPED = CLOCK + 0x28u, RECORDS = 0x01667B80u, FLAGS = RECORDS + 0x137u, FLAGS_EACH = 0x180u, POOL = 0x012AB3E0u;
struct Driver : ReplayDriver { uint32_t now = 0; bool dead = false; Shot told{}; bool was = false; };      /* car: where it was recorded, now: where it is */
Driver s_who[16]; std::vector<Fired> s_fired; std::vector<double> s_wrecks;
enum { OFF, RECORD, KEPT, OPEN /* a file: on the way through the menus */, WAIT /* the match is being started again */, PLAY }; std::atomic<int> s_state{ OFF };
std::vector<ReplayPad> s_pad; std::mutex s_pad_lock; size_t s_pad_at;
double s_length, s_t; uint32_t s_frame; double s_start; bool s_begun; size_t s_next; int s_deep; double s_late; FILE* s_log;
std::atomic<int> s_ask{ 0 }; std::atomic<bool> s_paused{ false }; int s_speed = 2; const double k_speeds[] = { .25, .5, 1, 2, 4 };
int s_view = -1 /* own */; bool s_free, s_cut = true; double s_eye[3], s_yaw, s_pitch, s_seen_yaw; float s_last_picture[16]; std::atomic<double> s_told_at{ 0 }, s_told_speed{ 1 };

float rf(uint32_t a) { const uint32_t v = vm_read32(a); float f; memcpy(&f, &v, 4); return f; }
void wf(uint32_t a, float f) { uint32_t v; memcpy(&v, &f, 4); vm_write32(a, v); }
double rd(uint32_t a) { const uint64_t v = vm_read64(a); double f; memcpy(&f, &v, 8); return f; }
bool there(uint32_t p) { return p >= 0x10000u && p < 0x50000000u; }
void unit(float* q, int n) { double l = 0; for (int i = 0; i < n; i++) l += q[i] * q[i]; l = sqrt(l); if (l > 1e-6) for (int i = 0; i < n; i++) q[i] = (float)(q[i] / l); }
Shot between(const std::vector<Shot>& v, double t)
{
    size_t i = std::lower_bound(v.begin(), v.end(), t, [](const Shot& s, double x) { return s.t < x; }) - v.begin(); i = std::clamp<size_t>(i, 1, v.size() - 1);
    const Shot &a = v[i - 1], &b = v[i]; double jumped = 0; for (int j = 12; j < 15; j++) jumped += (b.f[j] - a.f[j]) * (b.f[j] - a.f[j]);
    float k = (float)std::clamp((t - a.t) / std::max(1e-4f, b.t - a.t), 0., 1.); if (jumped > 40 * 40) k = k < 1 ? 0.f : 1.f;      /* it was put somewhere else */
    Shot o; o.t = (float)t; o.health = k < 1 ? a.health : b.health; for (int j = 0; j < N; j++) o.f[j] = a.f[j] + (b.f[j] - a.f[j]) * k;
    for (int q : { 24, 28 }) { double d = 0; for (int j = 0; j < 4; j++) d += a.f[q + j] * b.f[q + j]; for (int j = 0; j < 4; j++) o.f[q + j] = a.f[q + j] * (1 - k) + b.f[q + j] * (d < 0 ? -k : k); unit(o.f + q, 4); }
    unit(o.f, 3); unit(o.f + 4, 3); unit(o.f + 8, 3); return o;
}
std::mutex s_about_lock; std::map<std::string, std::string> s_about;      /* the file's readable lines */
int s_setup[REPLAY_SETUP]; bool s_setup_known; std::atomic<int> s_setup_right{ 0 }; std::atomic<bool> s_go{ false } /* the menus are done, the line-up comes next */; std::string s_look; bool s_from_file;
bool again() { return s_state == WAIT || s_state == PLAY || (s_state == OPEN && s_go); }
int driver_of(uint32_t p) { for (int i = 0; i < 16; i++) if (s_who[i].car && p >= s_who[i].car && p < s_who[i].car + CAR) return i; return -1; }
constexpr uint32_t STACK[4] = { 0x84, 0x8C, 0x9C, 0xAC };
void fire(ppu_context* ctx, const Fired& f)
{
    const int who = driver_of((uint32_t)f.r[2]); if (who < 0 || s_who[who].dead || !s_who[who].was) return;
    const auto here = [](uint64_t p) -> uint64_t { const int d = driver_of((uint32_t)p); return d < 0 || !s_who[d].was ? 0 : s_who[d].now + ((uint32_t)p - s_who[d].car); };
    static thread_local ppu_context keep; memcpy(&keep, ctx, sizeof keep); const uint32_t sp = ((uint32_t)ctx->gpr[1] - 0x400u) & ~15u; vm_write64(sp, ctx->gpr[1]); ctx->gpr[1] = sp;
    for (int i = 1; i < 8; i++) ctx->gpr[3 + i] = f.r[i]; ctx->gpr[3] = POOL; for (int i = 0; i < 4; i++) vm_write64(sp + STACK[i] - 4u, f.s[i]);
    ctx->gpr[5] = here(f.r[2]); ctx->gpr[7] = here(f.r[4]); ctx->gpr[9] = here(f.r[6]);      /* a target that is not a vehicle: another object by now */
    for (int k = 0; k < 4; k++) { const uint32_t at = f.have[k] ? sp + 0x200u + 16u * k : 0; for (int j = 0; j < 4; j++) vm_write32(sp + 0x200u + 16u * k + 4u * j, f.v[k][j]); if (!k) ctx->gpr[10] = at; else vm_write64(sp + (k == 3 ? 0x88u : 0x68u + 8u * k), at); }
    ctx->fpr[1] = f.f1; ctx->fpr[2] = f.f2; s_deep++; tm_our_shot(ctx, func_001EBD80_lifted); s_deep--; const int slot = (int32_t)ctx->gpr[3]; memcpy(ctx, &keep, sizeof keep);
    if (s_log) fprintf(s_log, "fired %.3f kind %u slot %d\n", f.t, (unsigned)f.r[1], slot);
}
void step(ppu_context* ctx)      /* once a frame, with its first vehicle */
{
    const uint32_t frame = vm_read32(0x017B0DE0u); if (frame == s_frame) return; s_frame = frame; const double now = rd(CLOCK);
    if (!s_begun) { s_begun = true; s_start = now; }
    s_t = now - s_start;
    if (s_state != PLAY) return;
    while (s_next < s_fired.size() && s_fired[s_next].t <= s_t) fire(ctx, s_fired[s_next++]);
    s_told_at = std::min(s_t, s_length);
    if (s_t > s_length + 1.5) {      /* it is over, and the title has not opened its results: the others give up */
        bool lost = false; for (const Driver& d : s_who) lost |= d.mine && d.dead;
        if (!lost) for (Driver& d : s_who) if (d.now && !d.mine && !d.dead) { d.dead = true; vm_write8(FLAGS + FLAGS_EACH * (uint32_t)(&d - s_who), vm_read8(FLAGS + FLAGS_EACH * (uint32_t)(&d - s_who)) & ~4u); vm_write32(d.now + 0x28u, 0); } }
}
void finish() { if (s_state == PLAY || s_state == WAIT) { wf(CLOCK + 0x24u, 1); if (s_paused.exchange(false)) vm_write8(STOPPED, 0); rsx_live_draw_hide_over(0); } }
void end_soon() { s_t = s_length + 2; s_start = rd(CLOCK) - s_t; s_speed = 3; s_view = -1; s_free = false; }
}

void func_001EBD80(ppu_context* ctx)      /* every shot of every weapon: r3 the pool, r4 kind, r5 who, r6 player, r7 target, r9 weapon, r10 place, stack +0x74 direction, +0x7C speed, +0x8C another place or none, more; gives a slot or -1 */
{
    const int state = s_state; if (s_deep || (state != RECORD && state != PLAY)) { tm_our_shot(ctx, func_001EBD80_lifted); return; }
    if (state == PLAY) { ctx->gpr[3] = (uint64_t)-1; return; }
    Fired f{}; f.t = s_t; const uint32_t sp = (uint32_t)ctx->gpr[1]; for (int i = 0; i < 8; i++) f.r[i] = ctx->gpr[3 + i]; for (int i = 0; i < 4; i++) f.s[i] = vm_read32(sp + STACK[i]);
    for (int k = 0; k < 4; k++) { const uint32_t p = k == 3 ? f.s[1] : k ? vm_read32(sp + 0x6Cu + 8u * k) : (uint32_t)ctx->gpr[10]; f.have[k] = there(p); if (f.have[k]) for (int j = 0; j < 4; j++) f.v[k][j] = vm_read32(p + 4u * j); }
    f.f1 = ctx->fpr[1]; f.f2 = ctx->fpr[2]; s_deep++; tm_our_shot(ctx, func_001EBD80_lifted); s_deep--;
    if ((int32_t)ctx->gpr[3] < 0 || s_fired.size() > 200000) return;
    if (driver_of((uint32_t)f.r[2]) >= 0 && (driver_of((uint32_t)f.r[6]) >= 0 || !f.r[6])) s_fired.push_back(f);
    else { static int n; if (n++ < 20) fprintf(stderr, "[world] a shot of kind %u is not kept: from %08X, weapon %08X\n", (unsigned)f.r[1], (unsigned)f.r[2], (unsigned)f.r[6]); }
}
void func_002AF3AC(ppu_context* ctx)      /* (record, kind, colours, colours and paint): who drives what. The title draws a new line-up each time */
{
    const uint32_t at = (uint32_t)ctx->gpr[3] - RECORDS, i = at / FLAGS_EACH;
    if (again() && at % FLAGS_EACH == 0 && i < 16 && s_who[i].kind) { ctx->gpr[4] = s_who[i].kind; ctx->gpr[5] = s_who[i].paint[0]; ctx->gpr[6] = s_who[i].paint[1]; }
    else if (!again() && at % FLAGS_EACH == 0 && i < 16) tm_match_car_written(ctx, i);      /* match_cars.cpp */
    func_002AF3AC_lifted(ctx);
}
void func_001D9B1C(ppu_context* ctx)      /* VehicleMgr::loadNewVehicle(kind, player) */
{
    const uint32_t i = (uint32_t)ctx->gpr[5] & 0xFFu; if (again() && i < 16 && s_who[i].kind) ctx->gpr[4] = s_who[i].kind;
    if (!again()) tm_match_car_loaded(ctx, i);      /* match_cars.cpp */
    if (i > 15) { ctx->gpr[3] = 0; return; }      /* there are 16 places; the title does not look */
    tm_our_car_load(ctx, func_001D9B1C_lifted);      /* our_cars.cpp */
}
extern "C" void tm_world_car(ppu_context* ctx, uint32_t car)      /* cheats.cpp: once a frame for every vehicle, before the title moves it */
{
    const int state = s_state; if (state != RECORD && state != PLAY) return;
    step(ctx); const uint32_t who = vm_read32(car + 0x4218u), body = vm_read32(car + 0x5A78u); if (!there(who) || !there(body)) return;
    const uint32_t i = vm_read32(who + 0x950Cu) & 15u; Driver& d = s_who[i]; const float health = rf(car + 0x28u); const uint32_t flags = FLAGS + FLAGS_EACH * i;
    if (state == RECORD) {
        if (tm_network_match() || vm_read32(0x0120AC74u) > 1u || s_t > 1800) { if (s_state.exchange(OFF) == RECORD) fprintf(stderr, "[world] not recorded: more than one player, or too long\n"); return; }
        if (!d.car) { d.car = d.now = car; d.kind = kind_of(car); const uint32_t r = RECORDS + FLAGS_EACH * i; d.paint[0] = (uint64_t)vm_read32(r + 0xE4u) << 32 | vm_read32(r + 0xE8u); d.paint[1] = (uint64_t)vm_read32(r + 0xECu) << 32 | vm_read32(r + 0xF0u); } d.mine = (vm_read32(who + 0x8E84u) & 0x13u) == 0x11u;
        if (d.car != car) return;
        if (d.way.empty() || s_t >= d.way.back().t + 1 / 62.) { Shot s; s.t = (float)s_t; s.health = health; for (int k = 0; k < N; k++) s.f[k] = rf(body + 0xF0u + 4u * k); if (!d.way.empty() && d.way.back().health > 0 && health <= 0) s_wrecks.push_back(s_t); d.way.push_back(s); }
        return;
    }
    if (d.way.size() < 2) return;
    if (!d.was) { d.was = true; if (const uint32_t r = RECORDS + FLAGS_EACH * i; vm_read32(r + 0xE4u) != d.paint[0] >> 32 || vm_read32(r + 0xF0u) != (uint32_t)d.paint[1]) fprintf(stderr, "[world] player %u has other paint\n", i); if (d.kind != kind_of(car) || (!s_from_file && d.car != car)) fprintf(stderr, "[world] player %u: vehicle %u at %08X, recorded %u at %08X\n", i, kind_of(car), car, d.kind, d.car); d.now = car; }
    if (d.now != car) return;
    if (d.dead) return;
    const Shot o = s_t < d.way.back().t ? between(d.way, s_t) : d.way.back();
    const auto place = [&](float speed) { for (int k = 0; k < N; k++) if ((k < 32 && (k >= 24 || (k & 3) != 3)) || (k >= 48 && k < 56 && (k & 3) != 3)) wf(body + 0xF0u + 4u * k, k < 32 ? o.f[k] : o.f[k] * speed); };
    if (s_t > o.t + .1 && o.health > 0) { if (s_t > s_length && o.t > s_length - .5 && health > 0) place(0); return; }      /* after the end it stays where it was: the results come some seconds later than they did */
    if (s_log && d.told.t > 0) { double off = 0, went = 0; for (int j = 12; j < 15; j++) { const double a = rf(body + 0xF0u + 4u * j) - o.f[j], b = o.f[j] - d.told.f[j]; off += a * a; went += b * b; } fprintf(s_log, "car %u %.3f off %.4f went %.4f health %.1f %.1f\n", i, s_t, sqrt(off), sqrt(went), health, o.health); }
    d.told = o; if (health <= 0) { d.dead = true; return; }
    if (o.health <= 0) { d.dead = true; vm_write8(flags, vm_read8(flags) & ~4u); vm_write32(car + 0x28u, 0); if (s_log) fprintf(s_log, "wreck %u %.3f\n", i, s_t); return; }
    vm_write8(flags, vm_read8(flags) | 4u); wf(car + 0x28u, o.health);
    place(1);
}
/* A match is loaded (hle_extra.cpp): 1 = it is the replay's. */
extern "C" int tm_roam_on(void);      /* free_roam.cpp: not kept */
extern "C" int tm_world_load(int match)
{
    static const bool off = [] { const char* e = getenv("TM_REPLAY"); return e && *e == '0'; }(); static const bool logged = [] { const char* e = getenv("TM_WORLD_LOG"); if (e) s_log = fopen(e, "w"); return s_log != nullptr; }(); (void)logged;
    if (!match && s_state == OPEN) return 0;      /* the menus themselves */
    finish(); { std::lock_guard<std::mutex> l(s_pad_lock); s_pad_at = 0; if (!(match && (s_state == WAIT || s_state == OPEN))) s_pad.clear(); } s_begun = false; s_t = 0; s_next = 0; s_frame = 0; const bool again = match && (s_state == WAIT || s_state == OPEN);
    for (Driver& d : s_who) { d.dead = d.was = false; d.now = 0; d.told = {}; if (!again) { d.car = d.kind = 0; d.way.clear(); d.way.shrink_to_fit(); } }
    s_go = false; if (again) { s_paused = false; s_speed = 2; s_view = -1; s_free = false; s_cut = true; s_told_at = 0; s_told_speed = 1; s_state = PLAY; fprintf(stderr, "[world] playing: %.1f s, %zu shots, %zu wrecks\n", s_length, s_fired.size(), s_wrecks.size()); return 1; }
    s_fired.clear(); s_wrecks.clear(); s_from_file = false; s_state = match && !off && !tm_roam_on() ? RECORD : OFF; if (match) fprintf(stderr, "[world] 3D recording %s\n", s_state == RECORD ? "on" : "off"); return 0;
}
/* Before the results page is made: a replay shows the numbers of the match itself. */
constexpr uint32_t ROWS = 0x015CEB94u, ROW = REPLAY_ROW; uint8_t s_rows[16 * ROW];
extern "C" void tm_world_rows(void)
{
    if (s_state == RECORD) memcpy(s_rows, vm_base + ROWS, sizeof s_rows);
    else if (s_state == PLAY) { if (!s_from_file) memcpy(vm_base + ROWS, s_rows, sizeof s_rows); else for (uint32_t i = 0; i < 16; i++) {      /* of a file only numbers are taken: damage done and received, kills and deaths */
        for (uint32_t k = 0; k < 8; k += 4) { uint32_t w; memcpy(&w, s_rows + i * ROW + k, 4); w = _byteswap_ulong(w); float v; memcpy(&v, &w, 4); if (v >= 0 && v < 1e6f) vm_write32(ROWS + i * ROW + k, w); }
        memcpy(vm_base + ROWS + i * ROW + 0x10u, s_rows + i * ROW + 0x10u, 4); } }
}
/* The results page of a challenge is open (replay.cpp). */
extern "C" void tm_world_results(void)
{
    if (s_state == RECORD) for (uint32_t i = 0; i < 16; i++) { Driver& d = s_who[i]; if (d.way.empty() || d.way.back().health <= 0 || !(s_rows[i * ROW + 0x12u] | s_rows[i * ROW + 0x13u])) continue;      /* wrecked at the very end: nothing moved it any more */
        Shot s = d.way.back(); s.t += .02f; s.health = 0; s_wrecks.push_back(s.t); d.way.push_back(s); }
    if (s_state == RECORD) { s_length = s_t; s_state = s_length > 3 && !s_who[0].way.empty() ? KEPT : OFF; size_t n = 0; for (const Driver& d : s_who) n += d.way.size() * sizeof(Shot); fprintf(stderr, "[world] recorded: %.1f s, %zu shots, %zu wrecks, %.1f MB\n", s_length, s_fired.size(), s_wrecks.size(), n / 1048576.); }
    else if (s_state == PLAY) { finish(); s_state = KEPT; if (s_log) fflush(s_log); fprintf(stderr, "[world] over at %.1f s\n", s_t); }
}
/* ---- files: replays\\matches\\ holds what is kept by itself, replays\\kept\\ what the player wants to keep or got from somebody ---- */
namespace {
constexpr uint32_t CHOICES[REPLAY_SETUP] = { 0x1FC /* map */, 0x204 /* its variation */, 0x20C /* opponents */, 0x214, 0x228, 0x230, 0x238, 0x240 };      /* Selectors of the page (func_003E2D9C): the choice at +0x30, how many at +0x20 */
int number(const char* name, int def) { const char* e = getenv(name); return e && *e ? atoi(e) : def; }
}
void tm_edit_setup(uint32_t page);      /* replay.cpp */
extern "C" void tm_world_setup(uint32_t page)      /* menu_mouse.cpp: the page "GameSetup_1P" is open, once an update, on the title's thread */
{
    tm_edit_setup(page); const bool put = s_state == OPEN; int got[REPLAY_SETUP]; bool right = true;
    for (int i = 0; i < REPLAY_SETUP; i++) {
        const uint32_t sel = vm_read32(page + CHOICES[i]); if (!there(sel)) return;
        if (put && vm_read8(sel + 0x30u) != s_setup[i]) { right = false; if (s_setup[i] < vm_read8(sel + 0x20u)) vm_write8(sel + 0x30u, (uint8_t)s_setup[i]); }
        got[i] = vm_read8(sel + 0x30u); }
    if (put) { s_setup_right = right ? s_setup_right + 1 : 0; return; }
    memcpy(s_setup, got, sizeof got); s_setup_known = true;
}
bool world_setup_right() { return s_setup_right > 10; }
void world_go() { s_go = true; }
const std::string& world_look() { return s_look; }
static bool open_match(std::unique_ptr<ReplayMatch> m, const std::string& why)      /* before the title runs, or in its main menu */
{
    if (!why.empty()) { fprintf(stderr, "[world] the replay is not opened: %s\n", why.c_str()); return false; }
    for (int i = 0; i < 16; i++) (ReplayDriver&)s_who[i] = std::move(m->who[i]);
    s_fired = std::move(m->fired); s_wrecks = std::move(m->wrecks); s_pad = std::move(m->pad); memcpy(s_rows, m->rows, sizeof s_rows); memcpy(s_setup, m->setup, sizeof s_setup); s_length = m->length; s_from_file = s_setup_known = true;
    s_look = !m->head["mood"].empty() ? "mood=" + m->head["mood"] : m->head["design"]; { std::lock_guard<std::mutex> l(s_about_lock); s_about = m->head; } s_state = OPEN; fprintf(stderr, "[world] a replay is opened: %s, %.1f s, %zu shots\n", m->head["map"].c_str(), s_length, s_fired.size()); return true;
}
bool world_open(const std::wstring& path) { auto m = std::make_unique<ReplayMatch>(); const std::string why = replay_read(path, *m); return open_match(std::move(m), why); }
bool world_open_bytes(const uint8_t* p, size_t n) { auto m = std::make_unique<ReplayMatch>(); const std::string why = replay_read(std::vector<uint8_t>(p, p + n), *m); return open_match(std::move(m), why); }
std::string world_map() { std::lock_guard<std::mutex> l(s_about_lock); return s_about["map"]; }
/* The results of a challenge are known (records.cpp): the match goes into a file of its own. */
void world_save(const char* map, const char* result, int kills, int deaths)
{
    static const bool on = number("TM_REPLAY_SAVE", 1) != 0; if (s_state != KEPT || s_from_file) return;
    if (!s_setup_known && on) { fprintf(stderr, "[world] not saved: how the match was set up is not known\n"); return; }
    auto m = std::make_shared<ReplayMatch>(); int others = 0; for (int i = 0; i < 16; i++) { m->who[i] = s_who[i]; others += s_who[i].car && !s_who[i].mine; }
    m->fired = s_fired; m->wrecks = s_wrecks; { std::lock_guard<std::mutex> l(s_pad_lock); m->pad = s_pad; } memcpy(m->rows, s_rows, sizeof s_rows); memcpy(m->setup, s_setup, sizeof s_setup); m->length = s_length;
    SYSTEMTIME t; GetLocalTime(&t); char made[32], b[32]; snprintf(made, sizeof made, "%04d-%02d-%02d %02d-%02d-%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    m->head["made"] = made; m->head["map"] = map; m->head["result"] = result; m->head["kills"] = std::to_string(kills); m->head["deaths"] = std::to_string(deaths); m->head["others"] = std::to_string(others); snprintf(b, sizeof b, "%.1f", s_length); m->head["secs"] = b;
    { std::lock_guard<std::mutex> l(s_about_lock); s_about = m->head; } if (!on) return;
    const std::string look = tm_arena_look(); if (!look.compare(0, 5, "mood=")) m->head["mood"] = look.substr(5); else m->head["design"] = look;
    const std::string name = std::string(made) + " " + map + " " + result + ".syreplay";
    std::thread([m, name] {
        wchar_t e[MAX_PATH]; const DWORD n = GetModuleFileNameW(nullptr, e, MAX_PATH); std::wstring dir(e, n < MAX_PATH ? n : 0); dir = dir.substr(0, dir.rfind(L'\\') + 1) + L"replays"; CreateDirectoryW(dir.c_str(), nullptr); dir += L"\\matches"; CreateDirectoryW(dir.c_str(), nullptr);
        const ULONGLONG t0 = GetTickCount64(); const std::wstring to = dir + L"\\" + std::wstring(name.begin(), name.end()); const std::string why = replay_write(to, *m); if (!why.empty()) { fprintf(stderr, "[world] not saved: %s\n", why.c_str()); return; }
        WIN32_FILE_ATTRIBUTE_DATA a{}; GetFileAttributesExW(to.c_str(), GetFileExInfoStandard, &a); const int gone = replay_thin(dir, number("TM_REPLAY_KEEP", 10));
        fprintf(stderr, "[world] saved: %s, %.2f MB, %llu ms, %d older ones deleted\n", name.c_str(), a.nFileSizeLow / 1048576., GetTickCount64() - t0, gone); }).detach();
}
bool world_kept() { return s_state == KEPT; }
bool world_running() { return s_state == PLAY && s_begun; }
bool world_over() { return s_state == PLAY && s_begun && s_t > s_length + .15; }
bool world_from_file() { return s_from_file; }
std::string world_map_name(const std::string& map)
{
    static const std::map<std::string, const char*> maps = { { "suburbs", "SUNSPRINGS" }, { "park", "THRILLS AND SPILLS PARK" }, { "rooftops", "SKYLINE" }, { "city", "DIESEL CITY" }, { "canals", "WATKYNS HARBOR" }, { "chase", "DIABLO PASS" }, { "times", "METRO SQUARE" }, { "arena", "BLACK ROCK STADIUM" } };
    const auto i = maps.find(map); return i == maps.end() ? "CHALLENGE" : i->second;
}
std::string world_about()
{
    std::lock_guard<std::mutex> l(s_about_lock); 
    const auto of = [](const char* k) { const auto i = s_about.find(k); return i == s_about.end() ? std::string() : i->second; }; if (s_about.empty()) return "";
    const std::string r = of("result"); char b[64]; snprintf(b, sizeof b, "   %s OPPONENTS   %d:%02d", of("others").substr(0, 2).c_str(), (int)s_length / 60, (int)s_length % 60);
    return world_map_name(of("map")) + (r == "won" ? "   WON" : r == "lost" ? "   LOST" : r == "tie" ? "   TIE" : "") + b;
}
bool world_playing() { return s_state == PLAY || s_state == WAIT || s_state == OPEN; }
bool world_opening() { return s_state == OPEN; }
bool world_wanted() { return s_state == WAIT; }
void world_play() { int k = KEPT; if (s_state.compare_exchange_strong(k, WAIT)) fprintf(stderr, "[world] the match is started again\n"); }
void world_forget() { int k = WAIT; s_state.compare_exchange_strong(k, KEPT); k = OPEN; if (s_state.compare_exchange_strong(k, OFF)) s_go = false; }
void world_pad(uint16_t* b, bool record)      /* the title's thread or another one of it: s_t is only read */
{
    std::lock_guard<std::mutex> l(s_pad_lock);
    if (record) { if (s_state == RECORD && s_begun && (s_pad.empty() || memcmp(s_pad.back().b, b, sizeof s_pad.back().b)) && s_pad.size() < 400000) { ReplayPad p; p.t = (float)s_t; memcpy(p.b, b, sizeof p.b); s_pad.push_back(p); } return; }
    if (s_state != PLAY || !s_begun || s_pad.empty() || s_paused || s_t > s_length) return;
    while (s_pad_at + 1 < s_pad.size() && s_pad[s_pad_at + 1].t <= s_t) s_pad_at++;
    if (s_pad[s_pad_at].t > s_t) return; memcpy(b, s_pad[s_pad_at].b, sizeof s_pad[0].b); b[2] &= ~9;      /* no START, no SELECT */
}
void world_ask(int what) { if (s_state == PLAY) s_ask |= what; }
void world_panel(ReplayPanel& p) { p.at = s_told_at; p.length = s_length; p.speed = s_told_speed; p.paused = s_paused; p.marks = s_wrecks; }

/* Before the title's clock runs (camera.cpp). */
extern "C" void tm_world_clock(void)
{
    if (s_state != PLAY || !s_begun) return;
    const int ask = s_ask.exchange(0);
    if (ask & WORLD_PAUSE) { s_paused = !s_paused; if (!s_paused) vm_write8(STOPPED, 0); }
    if (ask & (WORLD_SLOWER | WORLD_FASTER)) s_speed = std::clamp(s_speed + (ask & WORLD_FASTER ? 1 : -1), 0, 4);
    if (ask & WORLD_FREE) { s_free = !s_free; s_cut = true; }
    if (ask & (WORLD_NEXT | WORLD_BEFORE)) { s_free = false; s_cut = true; const int way = ask & WORLD_NEXT ? 1 : -1; for (int n = 0; n < 17; n++) { s_view += way; if (s_view > 15) s_view = -1; if (s_view < -1) s_view = 15; if (s_view < 0 || (s_who[s_view].now && !s_who[s_view].mine && !s_who[s_view].dead)) break; } }
    if (ask & (WORLD_NEXT | WORLD_BEFORE | WORLD_FREE)) fprintf(stderr, "[world] camera: %s %d at %.1f s\n", s_free ? "free, was at player" : "player", s_view, s_t);
    if (ask & WORLD_CLOSE) { s_paused = false; vm_write8(STOPPED, 0); end_soon(); }
    if (s_paused) vm_write8(STOPPED, 1);
    wf(CLOCK + 0x24u, (float)k_speeds[s_speed]); s_told_speed = k_speeds[s_speed];
}
/* The benchmark's: the same way at the same moment of the recording, whatever the frame rate. Everything comes from the recorded ways, nothing from what the title makes of them. */
namespace {
bool bench_camera(double dt, double place[4][3], bool& cut)
{
    static int was = -1, seen = -1; static double yaw, mid[3], wide; const std::string map = world_map(); const bool round = map == "suburbs" || map == "times" /* open sky */; const int part = s_t < s_length ? bench_part(s_t, s_length) : BENCH_PARTS - 1; if (!part) { was = 0; cut = true; return false; }
    const auto where = [](const Driver& d, double t) { return between(d.way, std::clamp(t, (double)d.way.front().t, (double)d.way.back().t)); };
    cut = part != was; double eye[3], y, p;
    if (part < 3) {
        if (cut) {      /* the one with the most shots in this part, and not the same again */
            const double from = s_t, to = s_t + .14 * s_length; int most = -1, best = -1; for (int i = 0; i < 16; i++) { const Driver& d = s_who[i]; if (d.mine || d.way.size() < 2 || d.way.back().t < to || (part == 2 && i == seen)) continue; int n = 0; for (const Fired& f : s_fired) n += f.t >= from && f.t < to && driver_of((uint32_t)f.r[2]) == i; if (n > most) most = n, best = i; }
            seen = best; }
        if (seen < 0) { was = part; cut = true; return false; }
        const Driver& d = s_who[seen]; double fx = 0, fy = 0; for (int k = 0; k <= 8; k++) { const Shot s = where(d, s_t - .1 * k); const double w = exp(-.35 * k); fx += w * s.f[4]; fy += w * s.f[5]; }      /* behind it, a little late */
        const Shot s = where(d, s_t); if (hypot(fx, fy) > .2) yaw = atan2(fy, fx); y = yaw; p = -.22; for (int i = 0; i < 3; i++) eye[i] = s.f[12 + i]; eye[2] += 3.2; eye[0] -= 24 * cos(y) * cos(p); eye[1] -= 24 * sin(y) * cos(p); eye[2] -= 24 * sin(p);
    } else if (!round) {
        if (cut) {      /* above the one that gets furthest: walls and ceilings are never far, so along a way that is free */
            double most = -1; seen = -1; for (int i = 0; i < 16; i++) { const Driver& d = s_who[i]; if (d.way.size() < 2 || d.way.back().t < s_t + 2) continue; double went = 0; Shot a = where(d, s_t); for (double t = s_t + 1; t < s_length; t += 1) { const Shot b = where(d, t); went += hypot(b.f[12] - a.f[12], b.f[13] - a.f[13]); a = b; } if (went > most) most = went, seen = i; } }
        if (seen < 0) { was = part; cut = true; return false; }
        const auto smooth = [&](double t, double o[3]) { o[0] = o[1] = o[2] = 0; for (int k = -6; k <= 6; k++) { const Shot s = where(s_who[seen], t + .2 * k); for (int i = 0; i < 3; i++) o[i] += s.f[12 + i] / 13; } }; double to[3]; smooth(s_t, eye); smooth(s_t + 1.8, to);
        if (hypot(to[0] - eye[0], to[1] - eye[1]) > 2) yaw = atan2(to[1] - eye[1], to[0] - eye[0]); else if (cut) yaw = 0; static double turned; if (cut) turned = yaw; turned += remainder(yaw - turned, 6.283185307179586) * (1 - exp(-3 * dt)); y = turned; p = -.16; eye[2] += 9;
} else {
        if (cut) {      /* round the middle of where they all drive */
            std::vector<float> at[3]; for (const Driver& d : s_who) for (size_t i = 0; i < d.way.size(); i += 30) if (d.way[i].t > .6 * s_length) for (int j = 0; j < 3; j++) at[j].push_back(d.way[i].f[12 + j]);
            for (int j = 0; j < 3; j++) { std::sort(at[j].begin(), at[j].end()); mid[j] = at[j].empty() ? 0 : at[j][at[j].size() / 2]; } std::vector<double> reach; for (size_t i = 0; i < at[0].size(); i++) reach.push_back(fabs(at[0][i] - mid[0]) + fabs(at[1][i] - mid[1])); std::sort(reach.begin(), reach.end()); wide = reach.empty() ? 150 : std::clamp(reach[reach.size() * 2 / 3] * .6, 90., 260.); }
        const double k = std::clamp((s_t / s_length - .68) / .32, 0., 1.), turn = .6 + 4.2 * k, high = 85 - 45 * k; eye[0] = mid[0] + wide * cos(turn); eye[1] = mid[1] + wide * sin(turn); eye[2] = mid[2] + high; y = turn + 3.141592653589793 - .35; p = -atan2(high, wide * 1.15); }
    was = part; const double cy = cos(y), sy = sin(y), cp = cos(p), sp = sin(p), m[4][3] = { { sy, -cy, 0 }, { cy * cp, sy * cp, sp }, { -cy * sp, -sy * sp, cp }, { eye[0], eye[1], eye[2] } }; memcpy(place, m, sizeof m); return true;
}
}
/* The camera of this picture: 0 = the title's own. place: right, forward, up, position. */
bool world_camera(const double look[4] /* side, ahead, up, fast */, double turn_x, double turn_y, double dt, uint32_t cam, double place[4][3], bool& cut)
{
    if (tm_bench_on() && s_state == PLAY && s_begun) return bench_camera(dt, place, cut);
    if (s_state != PLAY || !s_begun || (s_view < 0 && !s_free)) { s_cut = true; return false; }
    cut = s_cut; const bool fresh = s_cut; s_cut = false;
    if (s_free) {
        if (fresh) { for (int i = 0; i < 3; i++) s_eye[i] = rf(cam + 0xF0u + 4u * i); s_yaw = atan2(rf(cam + 0xD4u), rf(cam + 0xD0u)); s_pitch = asin(std::clamp<double>(rf(cam + 0xD8u), -1, 1)); }
        s_yaw -= turn_x; s_pitch = std::clamp(s_pitch + turn_y, -1.55, 1.55);
    } else {
        const Driver& d = s_who[s_view]; const uint32_t body = d.now ? vm_read32(d.now + 0x5A78u) : 0; if (!there(body)) { s_view = -1; return false; }
        const double fx = rf(body + 0x100u), fy = rf(body + 0x104u), to = atan2(fy, fx); if (fresh) { s_seen_yaw = to; s_yaw = 0; s_pitch = 0; }
        if (hypot(fx, fy) > .3) s_seen_yaw += remainder(to - s_seen_yaw, 6.283185307179586) * (1 - exp(-4 * dt * (s_paused ? 0 : 1)));      /* round it: the look goes around the vehicle */
        s_yaw -= turn_x; s_pitch = std::clamp(s_pitch + turn_y, -1.2, .25); const double y = s_seen_yaw + s_yaw, p = -.22 + s_pitch, back = 24;
        double at[3]; for (int i = 0; i < 3; i++) at[i] = rf(body + 0x120u + 4u * i); at[2] += 3.2;
        s_eye[0] = at[0] - back * cos(y) * cos(p); s_eye[1] = at[1] - back * sin(y) * cos(p); s_eye[2] = at[2] - back * sin(p);
        const double cy = cos(y), sy = sin(y), cp = cos(p), sp = sin(p), m[4][3] = { { sy, -cy, 0 }, { cy * cp, sy * cp, sp }, { -cy * sp, -sy * sp, cp }, { s_eye[0], s_eye[1], s_eye[2] } }; memcpy(place, m, sizeof m); return true;
    }
    const double cy = cos(s_yaw), sy = sin(s_yaw), cp = cos(s_pitch), sp = sin(s_pitch), m[3][3] = { { sy, -cy, 0 }, { cy * cp, sy * cp, sp }, { -cy * sp, -sy * sp, cp } }; memcpy(place, m, sizeof m);
    for (int i = 0; i < 3; i++) place[3][i] = s_eye[i] += 60 * look[3] * dt * (m[0][i] * look[0] + m[1][i] * look[1] + (i == 2 ? look[2] : 0));
    return true;
}
#else
extern "C" { void tm_world_car(void*, unsigned) {} int tm_world_load(int) { return 0; } void tm_world_results(void) {} void tm_world_rows(void) {} void tm_world_clock(void) {} }
#endif
