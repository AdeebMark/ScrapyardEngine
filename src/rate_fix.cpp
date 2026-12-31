/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
#include "rate_calypso.h"
#include "rate_fix.h"
#include "ppu_recomp.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
extern "C" int tm_fps_mode(void)
{
    static const int v = [] {
#if defined(TM_TITLE_BCES01400)
        const char* e = getenv("TM_FPS"); const int n = e ? atoi(e) : 0;
        if (n > 0 && n <= 30) return 30;
        if (n == 60) return 60;
        if (n > 0) {
            const char* l = getenv("RSX_FPS_LIMIT"); const double have = l ? atof(l) : 0;
            if (!(have >= 20 && have < n)) { char s[16]; snprintf(s, sizeof s, "%d", n); _putenv_s("RSX_FPS_LIMIT", s); }
        }
        return 0;
#else
        return 30;
#endif
    }();
    return v;
}
/* 1 = frames may be shorter than 1/30 s and the correction is on. */
static bool on()
{
    static const bool v = [] { const char* o = getenv("TM_RATE_FIX"); return tm_fps_mode() != 30 && !(o && atoi(o) == 0); }();
    return v;
}
static double guest_double(uint32_t ea)
{
    uint64_t b; double d; memcpy(&b, vm_base + ea, 8); b = __builtin_bswap64(b); memcpy(&d, &b, 8); return d;
}
static float guest_float(uint32_t ea) { const uint32_t b = vm_read32(ea); float f; memcpy(&f, &b, 4); return f; }
static void put_float(uint32_t ea, float f) { uint32_t b; memcpy(&b, &f, 4); vm_write32(ea, b); }
constexpr uint32_t NOW = 0x017B0CF0u, FRAME = 0x017B0DF0u;      /* seconds, doubles: the time, this frame's length */
/* Pauses. The PS3 gives every one a whole number of 1/30 s. A frame of any other length ends it a little late, and in a
 * row of shots each would add that: what the last one was late (never a whole frame) is taken off this one. EARLY: a
 * frame that is just on time must not miss it by the last digit of a float. */
constexpr double EARLY = 0.001;
static double whole(double pause) { return std::ceil(pause * 30.0 - 0.02) / 30.0; }
static bool just_over(double late) { return late >= 0.0 && late < guest_double(FRAME); }
extern "C" double tm_rate_pause(double s, uint32_t at)
{
    if (!on() || !(s > 0.0 && s < 3600.0)) return s;
    const double left = guest_float(at);
    return just_over(-left) ? whole(s) + left : whole(s) - EARLY;
}
extern "C" double tm_rate_moment(double when, uint32_t at)
{
    if (!on()) return when;
    const double now = guest_double(NOW), pause = when - now, old = guest_float(at);
    if (!(pause > 0.0 && pause < 3600.0)) return when;
    return just_over(now - old) ? old + whole(pause) : now + whole(pause) - EARLY;
}
/* This frame's length in 1/30 s, at most 1: a slow frame did one share on the PS3 too. */
static double part() { const double p = guest_double(FRAME) * 30.0; return p > 0.001 && p < 1.0 ? p : 1.0; }
extern "C" double tm_rate_keep(double k) { return on() && k > 0.0 && k < 1.0 ? std::pow(k, part()) : k; }
extern "C" double tm_rate_share(double s) { return on() && s > 0.0 && s < 1.0 ? 1.0 - std::pow(1.0 - s, part()) : s; }
extern "C" double tm_rate_step(double s) { return on() ? s * part() : s; }
static bool s_count = true;                                     /* this frame completes a 1/30 s */
extern "C" int tm_rate_skip(void) { return on() && !s_count; }
extern "C" uint64_t tm_rate_count(uint64_t v, int by) { return on() && !s_count ? v - (int64_t)by : v; }
/* A controller's strong motor fades by at most 20 a frame: only in a frame that completes a 1/30 s. A rise comes at once. */
extern "C" uint64_t tm_rate_fall(uint64_t less) { return on() && !s_count && (int32_t)less > 0 ? 0 : less; }
extern "C" void tm_rate_way(void* vr)                         /* guest byte order */
{
    if (!on()) return;
    const float p = (float)part(); uint32_t w[4]; memcpy(w, vr, 16);
    for (uint32_t& x : w) { float f; uint32_t b = __builtin_bswap32(x); memcpy(&f, &b, 4); f *= p; memcpy(&b, &f, 4); x = __builtin_bswap32(b); }
    memcpy(vr, w, 16);
}
extern "C" void tm_rate_vshare(void* vr)
{
    if (!on()) return;
    uint32_t w[4]; memcpy(w, vr, 16); float f; const uint32_t b = __builtin_bswap32(w[0]); memcpy(&f, &b, 4);
    f = (float)tm_rate_share(f); uint32_t o; memcpy(&o, &f, 4); for (uint32_t& x : w) x = __builtin_bswap32(o);
    memcpy(vr, w, 16);
}
/* func_0062D8E0, the title's third smoothing: it makes its share (f1) and least step (f28) right for a frame of f27 sixtieths of a
 * second, but only when that is more than one. Here for shorter frames too. */
extern "C" void tm_rate_over60(ppu_context* ctx)
{
    const double p = ctx->fpr[27], s = ctx->fpr[1]; if (!on() || !(p > 0.0 && p < 1.0)) return;
    if (s > 0.0 && s < 1.0) ctx->fpr[1] = 1.0 - std::pow(1.0 - s, p);
    ctx->fpr[28] *= p;
}
extern "C" void tm_rate_inl60(const double* frame, double* share, double* step)
{
    const double p = *frame; if (!on() || !(p > 0.0 && p < 1.0)) return;
    if (*share > 0.0 && *share < 1.0) *share = 1.0 - std::pow(1.0 - *share, p);
    *step *= p;
}
/* A car's turning is kept as the angle of one frame, and moves towards the wanted one by at least 0.001 for each 1/60 s. The angle of a
 * shorter frame is smaller, the step was not in proportion: at 60 the full turning rate came in 2/3 of the time, at 100 in 1/3. The step
 * goes with the square of the frame's length, right at two sixtieths, and what the last frame left is an angle of that frame's length. */
extern "C" void tm_rate_turn(const double* frame, double* share, double* step, double* now)
{
    static uint32_t s_no; static double s_this, s_last;         /* this frame's length and the one before it, for all cars */
    const double p = *frame; if (!on() || !(p > 0.0)) return;
    const uint32_t no = vm_read32(0x017B0DE0u);
    if (no != s_no) { s_last = no == s_no + 1 ? s_this : 0.0; s_this = p; s_no = no; }
    if (s_last > 0.0 && p / s_last > 0.1 && p / s_last < 10.0) *now *= p / s_last;
    if (p < 2.0) *step *= p * 0.5;
    tm_rate_inl60(frame, share, step);
}
/* Breaking free by pressing a button again and again (func_001CE120 frozen, func_001CEF88 held): a press adds length * length * 5 / the time
 * since the last press, length being this frame's. A press is one press at any rate: always what it adds in a frame of 1/30 s. */
extern "C" double tm_rate_press(double add) { const double p = part(); return on() ? add / (p * p) : add; }
/* The title keeps the buttons of the last 40 frames (36 bytes each at a pad's object, +0x5A4 the newest, +0x5B0 how many) and counts frames in them. At 30
 * that is 1.3 s, at 180 only 0.2 s. So the same is kept here for longer, each with its frame's length. */
struct Pad { uint32_t at; int n; uint32_t frame; struct { float dt; uint8_t b[36]; } was[2048]; };
static Pad s_pads[8];
static Pad* pad_of(uint32_t at, bool make)
{
    for (Pad& p : s_pads) { if (p.at == at) return &p; if (!p.at) { if (!make) return nullptr; p.at = at; return &p; } }
    return nullptr;
}
extern "C" void tm_rate_pad(ppu_context* ctx)
{
    if (!on()) return;
    const uint32_t at = (uint32_t)ctx->gpr[30], i = vm_read32(at + 0x5A4u), no = vm_read32(0x017B0DE0u); if (i >= 40) return;
    Pad* p = pad_of(at, true); if (!p) return;
    auto& w = p->was[p->n++ & 2047]; w.dt = no == p->frame && p->n > 1 ? 0.f : (float)guest_double(FRAME); p->frame = no;
    memcpy(w.b, vm_base + at + 36u * i, 36);
}
/* func_005B0150(pad, button, most frames held, most frames let go, 0; f1 pressed is more, f2 let go is at most): pressed in this frame, before that let go
 * for at most 17 frames, before that held for at most 9. This is how the turbo starts: gas twice. */
extern "C" int tm_rate_twice(ppu_context* ctx)
{
    if (!on() || ctx->gpr[7] != 0) return 0;
    const Pad* p = pad_of((uint32_t)ctx->gpr[3], false); const uint32_t b = (uint32_t)ctx->gpr[4] + 1; if (!p || p->n < 4 || b >= 35) return 0;
    const double held = ((int32_t)ctx->gpr[5] + 1) / 30.0 + EARLY, gone = ((int32_t)ctx->gpr[6] + 1) / 30.0 + EARLY; const float yes = (float)ctx->fpr[1], no = (float)ctx->fpr[2];
    const int most = p->n < 2047 ? p->n : 2047; int j = 1; double t = 0;
    const auto at = [&](int k) -> const auto& { return p->was[(p->n - 1 - k) & 2047]; }; const auto v = [&](int k) { return at(k).b[b] * 0.00392157f; };
    ctx->gpr[3] = 0;
    if (!at(0).b[b] || v(1) > no) return 1;
    for (; j < most && !(v(j) > yes); j++) if ((t += at(j).dt) > gone) return 1;
    for (t = 0; j < most && v(j) > no; j++) if ((t += at(j).dt) > held) return 1;
    ctx->gpr[3] = j < most; return 1;
}
/* The secret codes (func_005AD4F0 and two like it): a pause of 30 frames after a press ends the code (a 0 is put behind what was entered). Here a second. */
extern "C" unsigned long long tm_rate_code(unsigned long long ended, unsigned long long still, unsigned long long at)
{
    static struct { uint32_t at, code, frame; double t; } s[24]; if (!on() || !(still & 0xFF)) return ended;
    const uint32_t a = (uint32_t)at, no = vm_read32(0x017B0DE0u); const double dt = guest_double(FRAME);
    for (auto& e : s) {
        if (e.at && e.at != a) continue;
        if (e.at != a || e.code != (uint32_t)still || no - e.frame > 1) { e.at = a; e.code = (uint32_t)still; e.t = 30 * dt; } else if (no != e.frame) e.t += dt;
        e.frame = no; return e.t < 1.0 - EARLY ? still : ended;
    }
    return ended;
}
/* A value that wanders by a random factor each frame gets as far in a second with n times as many factors, each to the power 1 / sqrt(n). */
extern "C" double tm_rate_wander(double f) { return on() && f > 0.0 ? std::pow(f, std::sqrt(part())) : f; }
/* What comes after the dash (func_0008ED70), and falling: speed = share * speed + push, worked out anew each frame. What a
 * frame of 1/30 s does is cut into parts that give the same when done one after the other: share^p, and the push times
 * (1 - share^p) / (1 - share). Corrected by reading; what made the dash too fast was the push of 40 units in each frame
 * (8EFCC in tools/rate_places_uk.txt). */
extern "C" void tm_rate_push(void* share, void* push)
{
    if (!on()) return;
    uint32_t w[4]; memcpy(w, share, 16); float s; uint32_t b = __builtin_bswap32(w[0]); memcpy(&s, &b, 4);
    const double p = part(), was = s; if (p >= 1 || !(was >= 0) || was > 1) return;
    const double now = was > 0 ? std::pow(was, p) : 0, by = was > 0.9999 ? p : (1 - now) / (1 - was);
    s = (float)now; memcpy(&b, &s, 4); for (uint32_t& x : w) x = __builtin_bswap32(b); memcpy(share, w, 16);
    memcpy(w, push, 16);
    for (uint32_t& x : w) { float f; b = __builtin_bswap32(x); memcpy(&f, &b, 4); f = (float)(f * by); memcpy(&b, &f, 4); x = __builtin_bswap32(b); }
    memcpy(push, w, 16);
}
/* A camera that follows a car goes a share of the way to it in each frame. It works after the physics but before the car's node (vehicle + 8; what is
 * drawn goes by the same) gets its new place: what it sees is where the step before brought the car. So its share is made for that step: with the
 * frame's own length the car went up and down before the camera on a slope when long and short frames came in turn (follow, vfollow). */
static double s_took, s_took_before; static uint32_t s_took_in;                             /* the physics' last step and the one before, in 1/30 s */
static void took(double seconds) { s_took_before = s_took; s_took = seconds * 30.0; s_took_in = vm_read32(0x017B0DE0u); }
static double follow(double s)
{
    if (!on() || !(s > 0.0 && s < 1.0)) return s;
    if (!(s_took_before > 0) || vm_read32(0x017B0DE0u) - s_took_in > 1) return tm_rate_share(s);
    const double w = std::fmin(1.0, s_took_before); return s * w / (1.0 - s + s * w);        /* stays as far behind a moving car as at 30 */
}
extern "C" double tm_rate_follow(double s) { return follow(s); }
extern "C" void tm_rate_vfollow(void* vr)
{
    uint32_t w[4]; memcpy(w, vr, 16); float f; const uint32_t b = __builtin_bswap32(w[0]); memcpy(&f, &b, 4);
    f = (float)follow(f); uint32_t o; memcpy(&o, &f, 4); for (uint32_t& x : w) x = __builtin_bswap32(o);
    memcpy(vr, w, 16);
}
/* The length of a frame, for everything (func_004DF010, before the title adds it to its clocks). With long and short frames in turn whatever moves went
 * a long and a short way in turn, though the pictures are shown at nearly even times, and the title evened out the physics alone, so that shots, the
 * helicopter and the effects moved to and fro against the vehicles. Here all of them get the same evened out length; the sum stays the time that passed. */
extern "C" void tm_rate_frame(void)
{
    static const bool off = [] { const char* o = getenv("TM_RATE_FIX"); return o && atoi(o) == 0; }();
    static double even, owed; const double real = guest_double(FRAME); if (off || !(real > 0.0)) return;
    double step = real;
    if (!(even > 0.0) || real > even * 8 || real < even / 8 || std::fabs(owed) > 0.1) { even = real; owed = 0; }
    else {
        even += 0.25 * (real - even); owed += real;
        step = std::fmax(even * 0.5, std::fmin(even * 1.5, even + 0.2 * (owed - even))); owed -= step;
    }
    uint64_t b; memcpy(&b, &step, 8); b = __builtin_bswap64(b); memcpy(vm_base + FRAME, &b, 8);
}
/* The physics (func_00116AD8) does not take a frame's length as it is but smooths it, and there a long frame counts for more than a short one: with
 * frames of 9 and 18 ms in turn everything moved 22% faster than its own speed, at 45 with a long one now and then 28%, at 30 3%. The length is even
 * already, so it is taken as it is. */
static double s_real;
extern "C" double tm_rate_real(double s) { s_real = s; return s; }
extern "C" double tm_rate_even(double s)
{
    static const bool off = [] { const char* o = getenv("TM_RATE_FIX"); return o && atoi(o) == 0; }();
    if (off || !(s_real > 0.0)) { took(0); return s; }
    took(guest_double(FRAME)); return s_real;
}
/* What lies on the ground to be picked up turns by one matrix, by the same small step each frame (func_0015CFD0; the
 * step is another matrix, made once at the start). The step gets this frame's part of its angle. */
static void turn_pickups()
{
    constexpr uint32_t M = 0x011EA950u; static const uint32_t at[4] = { M, M + 4, M + 0x10, M + 0x14 };
    static float own[4], put[4]; static double angle;
    float is[4]; for (int i = 0; i < 4; i++) is[i] = guest_float(at[i]);
    if (memcmp(is, put, sizeof is)) {                           /* the title's own */
        memcpy(own, is, sizeof is);
        const bool turn = std::fabs(is[0] - is[3]) < 1e-6f && std::fabs(is[1] + is[2]) < 1e-6f && std::fabs(is[0] * is[0] + is[1] * is[1] - 1) < 1e-4f;
        angle = turn ? std::atan2(std::fabs(is[1]), is[0]) : 0;
    }
    if (angle == 0) return;
    const float c = (float)std::cos(angle * part()), s = (float)std::sin(angle * part());
    put[0] = put[3] = c; put[1] = std::copysign(s, own[1]); put[2] = std::copysign(s, own[2]);
    for (int i = 0; i < 4; i++) put_float(at[i], put[i]);
}
/* func_0008E0D0: while its wheels are within about 3.1 units of the ground, a car loses a tenth of its speed away from it
 * (f2) each frame; f1 is what is kept, +0x80 on the stack the rest of 1. A jump starts with 70 units a second: on the PS3
 * the next frame is the only one that near, with short frames there are many, and it lost more: 12.4 units high at 60
 * and 13.1 at 100, not 15.8. So a car that leaves fast loses what the PS3's frames would take, no more. And a little
 * less: the title adds gravity after the first frame of the jump, a whole 1/30 s without it at 30. */
extern "C" void tm_rate_ground(ppu_context* ctx)
{
    if (!on()) return;
    struct Leaving { uint32_t body; double used, top, seen; }; static Leaving all[32];
    const uint32_t body = (uint32_t)ctx->gpr[31]; const double up = ctx->fpr[2], p = part(), now = guest_double(NOW);
    Leaving* l = nullptr; for (Leaving& x : all) if (x.body == body) l = &x;
    if (l && (up < 20 || now - l->seen > 0.1 || now < l->seen)) { l->body = 0; l = nullptr; }
    double part_now = p;
    if (up >= 20) {
        if (!l) { l = &all[0]; for (Leaving& x : all) if (!x.body) { l = &x; break; } *l = { body, 0, 0, now }; }
        l->top = std::fmax(l->top, up); l->seen = now;
        const double frames = std::fmax(1.0, std::floor(3.1 * 30 / l->top)), late = 126.0 * (1 - p) / 30;     /* 126: gravity */
        const double most = std::fmax(0.0, frames - late / (l->top * 0.10536));                                 /* -ln 0.9 */
        part_now = std::fmax(0.0, std::fmin(p, most - l->used)); l->used += part_now;
    }
    const float kept = (float)std::pow(0.9, part_now), rest = 1.0f - kept; uint32_t b; memcpy(&b, &rest, 4);
    ctx->fpr[1] = kept; vm_write32((uint32_t)ctx->gpr[1] + 0x80u, b);
}
/* The game's own scripts (tea/<name>.tvm3) run once a picture. The scenes before and after a story event count their
 * pictures there, n = 1 + n, and each view of a scene lasts 135 to 265 of them: 4.5 to 8.8 s at 30, but half of that
 * at 60. The program behind such an addition is always "n = ; make a float of n"; other additions in the scripts are
 * not touched (they go on to the next view). sum: what comes out; vm: +4 the program, in 16-bit words; sp + 0x70: where it is. */
extern "C" uint64_t tm_rate_script(uint64_t sum, uint64_t vm, uint64_t sp)
{
    if (!on() || s_count) return sum;
    const uint32_t at = vm_read32((uint32_t)vm + 4u) + vm_read32((uint32_t)sp + 0x70u) * 2u;
    const uint32_t n = vm_read16(at + 2u);
    const bool counts = vm_read16(at) == 0x000Fu && vm_read16(at + 4u) == 0x0008u && (vm_read16(at + 6u) & 0x7FFFu) == 131u
                        && vm_read16(at + 8u) == 1u && vm_read16(at + 10u) == (0x4000u | n);
    return counts ? sum - 1u : sum;
}
/* A damage number (func_0013B708, its first list): the title draws it and then takes 4 from its height (+0x18; -1 = none of its own), here once in
 * 1/30 s. r5, where it is drawn, goes on in the pictures between. At 30 nothing changes. */
static double s_into;                                           /* how far into the running 1/30 s */
extern "C" void tm_rate_rise(ppu_context* ctx)
{
    if (!on() || vm_read32((uint32_t)ctx->gpr[29] + 0x18u) == 0xFFFFFFFFu) return;
    ctx->gpr[5] += (int64_t)std::lround(4.0 * ((s_count ? 0.0 : 1.0) - s_into));
}
/* The clock also counts in whole milliseconds (one clock for the match, one for the menus) and drops the rest of each
 * frame: 33 of 33.3 at 30, but 3 of 3.9 at 256. Here the rest is kept, and a second brings 990 as at 30. And it adds
 * the vblanks up in one float, which has no room for short frames after some hours: that sum is kept as a double. */
extern "C" void tm_rate_clock(void)
{
#if defined(TM_TITLE_BCES01400)
    if (!on()) { tm_cal_clock(1, 0, 1, 0); return; }
    static double rest[2], sum, thirtieth; static float given;
    thirtieth += part(); s_count = thirtieth >= 0.999; if (s_count) thirtieth = std::fmax(0.0, thirtieth - 1.0); s_into = std::fmin(thirtieth, 1.0);
    tm_cal_clock(part(), 1, s_count, guest_double(FRAME));
    static const uint32_t clock[2] = { 0x017B0CF0u, 0x017B0D60u };
    for (int i = 0; i < 2; i++) {
        const uint32_t c = clock[i];                            /* +0 seconds, +8 before, +10 ms, +14 before, +28 / +2A stopped */
        if (vm_read8(c + 0x28u) | vm_read8(c + 0x2Au)) continue;
        const double ms = (guest_double(c) - guest_double(c + 8u)) * 990.0;
        if (!(ms > 0.0 && ms < 33.0)) continue;                 /* a slow frame: as the title counts it */
        rest[i] += ms; const double n = std::floor(rest[i]); rest[i] -= n;
        vm_write32(c + 0x10u, vm_read32(c + 0x14u) + (uint32_t)n);
    }
    const float now = guest_float(0x017B0DE4u), step = guest_float(0x017B0E08u);
    if (std::fabs(now - step - given) > 1.0f + given * 1e-6f) sum = now; else sum += step;   /* set by somebody else: start from there */
    given = (float)sum; put_float(0x017B0DE4u, given);
    turn_pickups();
#endif
}
#if defined(TM_TITLE_BCES01400)
/* The RSX asks for the next frame and gives the interval in vblanks: it starts at once when that much time has passed
 * since the last start, or else with a vblank. 0 = at once. 0x019305B8: the title wants the vblank in any case. */
void func_00677390_lifted(ppu_context* ctx);
void func_00677390(ppu_context* ctx)
{
    if (!tm_fps_mode() && !vm_read8(0x019305B8u)) ctx->gpr[3] = 0;
    func_00677390_lifted(ctx);
}
#endif
