/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Wide windows and the field of view.
 *
 *   TM_WIDE=auto     the picture in a match gets the window's shape
 *          =21:9     that shape (64:27, as such screens really are), =32:9, or any a:b or number; off, 0 or nothing: 16:9
 *   TM_FOV=60..160   how much the camera sees, in percent of the title's own
 *
 * The title works everything out from one number, the shape of its picture (height / width), and always draws 1280 x 704. With
 * another number there it draws a wider view into the same picture, squeezed; the renderer draws that out again and squeezes what
 * lies over the view beforehand (rsx_live_draw_wide). What does not come right by itself is put right here:
 *   - a lens is given by its angle across, and the height follows from the shape: a wide shape would cut off top and bottom;
 *   - what stands on the screen is worked out for the shape of the view, but drawn as in 16:9;
 *   - marks at a place in the world are drawn as flat things, so their x must lie further out before the squeeze.
 * Only in a match with one view: menus and split screen fill 16:9. The fields of a camera are described in camera.cpp. */
#if defined(TM_TITLE_BCES01400)
#include "wide_view.h"
#include "ppu_recomp.h"
#include <algorithm>
#include <atomic>
#include <bit>
#include <math.h>
#include <optional>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <string.h>

extern "C" void rsx_live_draw_output_size(uint32_t* w, uint32_t* h);
extern "C" void rsx_live_draw_wide(float share);
extern "C" { extern volatile int g_tm_gpu_postfx; }
#define TM_LIFTED(address) void func_##address##_lifted(ppu_context* ctx)
TM_LIFTED(0066E8C8); TM_LIFTED(0066E970); TM_LIFTED(0066ED08); TM_LIFTED(0066EEB8); TM_LIFTED(006AE664); TM_LIFTED(006AE888); TM_LIFTED(001390E8);
#undef TM_LIFTED
void func_006AE290(ppu_context* ctx);      /* (which split screen): gives every view's camera its shape and works it out */

namespace {
/* a float of the title's memory, read and written like a variable */
struct Number {
    uint32_t at;
    operator float() const { return std::bit_cast<float>(vm_read32(at)); }
    void operator=(double v) const { vm_write32(at, std::bit_cast<uint32_t>((float)v)); }
};
struct Camera {
    uint32_t at;
    explicit operator bool() const { return at >= 0x10000u && at < 0x50000000u; }
    Number shape() const { return { at + 0x320u }; }
    Number across() const { return { at + 0x324u }; }               /* degrees */
    Number high() const { return { at + 0x328u }; }                 /* degrees */
    Number high_tangent() const { return { at + 0x32Cu }; }         /* of half of it */
    bool from_across() const { return vm_read8(at + 0x338u) != 0; }  /* the height follows from the angle across */
    void work_out() const { vm_write8(at + 0x339u, 1); }
    void stand_still() const { memcpy(vm_base + at + 0x100u, vm_base + at + 0x140u, 0x40); }      /* the picture before = this one: no motion blur */
};
constexpr Number kShape{ 0x01A05D80u }, kViewShape{ 0x01A05D84u };                       /* the picture's, one view's */
constexpr Number kStandOff[] = { { 0x00138924u }, { 0x000D86A0u } };                      /* how far before the camera the screen's 3D parts stand */
constexpr uint32_t kSplit = 0x01A05D10u;                                                /* 0 = one view */
constexpr double kOwn = 9.0 / 16.0, kDegrees = 180.0 / 3.14159265358979323846;

struct Wish { enum Kind : int { OFF, WINDOW, FIXED } kind = OFF; float wide = 0; };      /* wide: width / height */
std::atomic<Wish> s_wish; std::atomic<float> s_wish_lens{ 1 };
double s_lens = 1;                 /* the field of view in force: tangents times this */
bool s_all_again;                  /* every camera's matrix must be made anew, though its angle stays */
bool s_changed;                    /* the next picture is the first one with another shape or lens */

/* By how much more the view sees to the sides than 16:9: 1 = it is 16:9. */
double widening()
{
    const double now = kShape;
    return now > 0.05 && now < kOwn - 0.0005 ? kOwn / now : 1.0;
}
bool same(double a, double b) { return fabs(a - b) <= 0.001; }

Wish wish_from(const char* text)
{
    const std::string s = text ? text : "";
    if (s == "auto") return { Wish::WINDOW };
    if (s == "21:9") return { Wish::FIXED, 64.0f / 27.0f };
    double w = 0, h = 1; const int parts = sscanf(s.c_str(), "%lf:%lf", &w, &h);
    const double wide = parts >= 1 && h > 0 ? w / h : 0;
    return wide > 1.7 && wide < 3.7 ? Wish{ Wish::FIXED, (float)wide } : Wish{};
}

/* The shape the picture should have now. */
double shape_wanted(uint64_t since_driving_ms, bool paused)
{
    static bool in_match; const Wish wish = s_wish;
    if (since_driving_ms < 300) in_match = true;
    else if (since_driving_ms > 700 && !paused) in_match = false;
    /* with the effects on the processor nothing tells the renderer where the view ends and what lies over it begins */
    if (wish.kind == Wish::OFF || !in_match || !g_tm_gpu_postfx || vm_read32(kSplit)) return kOwn;
    uint32_t w = 0, h = 0; rsx_live_draw_output_size(&w, &h);
    double wide = wish.wide;
    if (w && h) { const double window = (double)w / h; if (wish.kind == Wish::WINDOW || fabs(window - wide) < 0.05) wide = window; }      /* a few pixels beside it: no bars for that */
    if (wide <= 0) return kOwn;
    const double shape = std::max(1.0 / wide, 0.27);
    return shape > kOwn - 0.006 ? kOwn : shape;
}

/* The title has just worked out how high a camera sees. */
void put_lens_right(Camera cam)
{
    const double more = widening() * s_lens;
    if (more == 1.0 && !s_all_again) return;
    if (!cam || !cam.from_across()) return;
    const double shape = cam.shape();
    if (!same(shape, kShape) && !same(shape, kViewShape)) return;      /* mirrors, missiles, the screen's own cameras */
    const double tangent = tan(cam.across() / 2 / kDegrees) * shape * more;
    if (!(tangent > 0 && tangent < 100)) return;
    cam.high_tangent() = tangent; cam.high() = atan(tangent) * 2 * kDegrees;
    if (s_all_again) cam.work_out();
}

/* An x on the screen that is about to be worked out for a view: taken from the middle of its rectangle outwards by the
 * widening. The rectangle is x, y, width, height, each a float with 2^23 on top. */
class Outward {
public:
    Outward(Camera cam, uint32_t rect, uint32_t x) : x_{ x }, by_(widening())
    {
        on_ = by_ != 1.0 && x && rect && cam && same(cam.shape(), kShape);
        if (on_) middle_ = (Number{ rect } - kTop) + (Number{ rect + 8 } - kTop) / 2;
    }
    std::optional<float> put() const
    {
        if (!on_) return std::nullopt;
        x_ = middle_ + (x_ - middle_) * by_;
        return (float)x_;
    }
private:
    static constexpr double kTop = 1 << 23;
    Number x_; double by_, middle_ = 0; bool on_;
};
thread_local std::optional<float> s_mark;      /* x of the last place in the world that was looked up by name */
}

void tm_wide_step(ppu_context* ctx, uint64_t since_driving_ms, bool paused)
{
    const double now = kShape; if (!(now > 0.05 && now < 2)) return;      /* the title has not set it up yet */
    const double shape = shape_wanted(since_driving_ms, paused), lens = s_wish_lens;
    const bool other_shape = fabs(shape - now) > 0.0002, other_lens = lens != s_lens;
    if (!other_shape && !other_lens) return;
    if (other_lens) {
        s_lens = lens; for (const Number& n : kStandOff) n = 1 / lens;      /* they keep their size */
        fprintf(stderr, "[wide] field of view %.0f %%\n", lens * 100);
    }
    kShape = shape;
    s_all_again = other_lens;
    { static thread_local ppu_context before; before = *ctx; ctx->gpr[3] = vm_read32(kSplit); func_006AE290(ctx); *ctx = before; }
    s_all_again = false; s_changed = true;
    if (other_shape) { rsx_live_draw_wide((float)(shape / kOwn)); fprintf(stderr, "[wide] the view is %.3f : 1 now, before %.3f : 1\n", 1 / shape, 1 / now); }
}
void tm_wide_drawn(uint32_t cameras, uint32_t step, uint32_t views, bool paused)
{
    const bool still = s_changed; s_changed = s_changed && paused;      /* a paused match is drawn again and again from the same two places */
    const bool wide = widening() * s_lens != 1.0;
    for (uint32_t v = 0; v < std::min(views, 4u); v++) {
        const Camera cam{ cameras + v * step };
        if (still) cam.stand_still();
        const double high = cam.high_tangent(), shape = cam.shape();
        if (wide && shape > 0.01 && high > 0) cam.across() = atan(high / shape) * 2 * kDegrees;      /* what is left out as not in view goes by this */
    }
}
extern "C" void tm_camera_options(const char* wide, const char* fov)
{
    s_wish = wish_from(wide);
    const int percent = fov ? atoi(fov) : 0; s_wish_lens = percent >= 60 && percent <= 160 ? percent / 100.0f : 1.0f;
}

/* The three ways the title sets a lens: by the angle across, by the angle up and down, and (hle_extra.cpp has its wrapper) by the tangent. */
void func_0066E8C8(ppu_context* ctx) { const Camera cam{ (uint32_t)ctx->gpr[3] }; func_0066E8C8_lifted(ctx); put_lens_right(cam); }
void func_0066E970(ppu_context* ctx) { const Camera cam{ (uint32_t)ctx->gpr[3] }; func_0066E970_lifted(ctx); put_lens_right(cam); }
extern "C" void tm_camera_lens(uint32_t cam) { put_lens_right({ cam }); }

/* The shape of the view, asked for by what lies over it (the radar, texts), to come out square. */
void func_006AE664(ppu_context* ctx)
{
    func_006AE664_lifted(ctx);
    if (widening() != 1.0 && !vm_read32(kSplit)) ctx->fpr[1] = kOwn;
}
/* The screen's 3D parts (health, turbo, d-pad, arrows) get their places before the camera from the shape. */
void func_006AE888(ppu_context* ctx)
{
    std::optional<float> kept;
    if (widening() != 1.0 && !vm_read32(kSplit)) { kept = (float)kViewShape; kViewShape = kOwn; }
    func_006AE888_lifted(ctx);
    if (kept) kViewShape = *kept;
}
/* Places of the world on the screen: (camera, .., rectangle, x, ..) and (camera, x y z, .., rectangle). */
void func_0066ED08(ppu_context* ctx)
{
    const Outward x({ (uint32_t)ctx->gpr[3] }, (uint32_t)ctx->gpr[7], (uint32_t)ctx->gpr[8]);
    func_0066ED08_lifted(ctx); x.put();
}
void func_0066EEB8(ppu_context* ctx)
{
    const Outward x({ (uint32_t)ctx->gpr[3] }, (uint32_t)ctx->gpr[6], (uint32_t)ctx->gpr[4]);
    func_0066EEB8_lifted(ctx); s_mark = x.put();
}
/* Names, bars and damage numbers. This holds x inside the 16:9 rectangle; a car beside it keeps its name there. */
void func_001390E8(ppu_context* ctx)
{
    const uint32_t place = (uint32_t)ctx->gpr[3]; s_mark.reset();
    func_001390E8_lifted(ctx);
    const bool in_picture = (uint32_t)ctx->gpr[3] == 1 && Number{ place + 8 } == 1.0f;
    if (s_mark && in_picture) Number{ place } = *s_mark;
    s_mark.reset();
}
#else
extern "C" void tm_camera_options(const char*, const char*) {}
#endif
