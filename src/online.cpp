/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/*
 * Matches with other PCs at any frame rate, and what they may send us (European build). Written from the title's own code.
 *
 * 1. Short frames. Five routines for other players' vehicles begin with a comparison: is this frame shorter than 8 ms, then go home. It
 *    was made for the pause, where a frame lasts nothing. The number stands in front of each routine, so it can be changed there.
 *    - Three of them move the vehicle itself. They work with any frame time, so only a pause has to stop them: 0.5 ms.
 *    - Two turn the gunner (00167440, 00167658). They count with the frame's time or with the time between two pictures of the screen,
 *      whichever is longer, so in shorter frames they would turn him too fast. For these the number is a switch: a clock, one for all
 *      players, opens it as often as that time has passed. A closed routine still takes note of a new packet: it does so in front of the
 *      comparison.
 * 2. Lengths. In three places the title copies as many bytes as a packet says, into room of a fixed size. tools/post_lift.py calls us in
 *    front of these copies; what does not fit is left out.
 */
#include <algorithm>
#include <cstdint>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "ppu_recomp.h"

#ifdef TM_TITLE_BCES01400
namespace {
float rf(uint32_t at) { float v; const uint32_t bits = vm_read32(at); memcpy(&v, &bits, sizeof v); return v; }
void put(uint32_t at, float v) { uint32_t bits; memcpy(&bits, &v, sizeof bits); vm_write32(at, bits); }

constexpr float TITLES = 0.008f, PAUSED_ONLY = 0.0005f, CLOSED = 1000.0f;      /* seconds */
constexpr uint32_t VEHICLES[] = { 0x000622E0u, 0x00122944u, 0x0018AAC0u }, GUNNERS[] = { 0x00167428u, 0x00167640u };
bool s_known;      /* all five numbers are the ones we expect */

/* The time of a frame, and the shortest one the gunner's routines count with: pictures of the screen for each frame, by 60. */
float frame_time() { constexpr uint32_t CLOCK = 0x017B0CF0u; return rf(CLOCK + 0x18u) * rf(CLOCK + 0x24u); }
float gunner_time() { const uint32_t screen = vm_read32(0x00F4A2C8u); return screen ? (float)(int32_t)vm_read32(screen + 0x254u) / rf(0x00F42B24u) : 0.0f; }

void look_at_limits()
{
    s_known = true;
    for (uint32_t at : VEHICLES) s_known &= rf(at) == TITLES;
    for (uint32_t at : GUNNERS) s_known &= rf(at) == TITLES;
    if (s_known) for (uint32_t at : VEHICLES) put(at, PAUSED_ONLY);
    fprintf(stderr, "[online] other players' vehicles in short frames: %s\n", s_known ? "yes" : "no, this is not the code we know");
}

void gunner_clock()
{
    static float waited; const float step = gunner_time();
    waited += frame_time(); const bool turn = waited >= step;
    if (turn) waited = std::min(waited - step, step);      /* what is over counts for the next time, but never more than once */
    for (uint32_t at : GUNNERS) put(at, turn ? PAUSED_ONLY : CLOSED);
}

/* Register 5 is the length of a copy. */
void copy_at_most(ppu_context* ctx, uint32_t room) { if ((uint32_t)ctx->gpr[5] > room) ctx->gpr[5] = room; }
}

void tm_online_frame(void)      /* src/camera.cpp, once a frame */
{
    static bool begun; if (!begun) { begun = true; look_at_limits(); }
    if (s_known) gunner_clock();
}

/* An answer to the search for games (007133F0, 007140AC): it goes to +0x1F8 of the routine's stack, and its next variable is at +0x330. */
void tm_answer_fits(ppu_context* ctx) { copy_at_most(ctx, 0x330u - 0x1F8u); }

/* A piece of a longer message (007285C0). The message's record is in register 29, its whole length at +0xC; where the piece belongs is at
 * +0x94 of the stack. */
void tm_piece_fits(ppu_context* ctx)
{
    const uint32_t whole = vm_read32((uint32_t)ctx->gpr[29] + 0xCu), place = vm_read32((uint32_t)ctx->gpr[1] + 0x94u);
    copy_at_most(ctx, whole - std::min(whole, place));
}

/* TM_NET_POS=<file>: where every vehicle is, ten times a second: ms of the PC's clock, player, place, health. The files of two
 * copies on one PC show whether both see the same (tools/dev/lan_compare.py). */
static void meet(uint32_t n, uint32_t body)      /* TM_NET_MEET=<file>, for tests: when the file is there, this player stands behind the other one, facing him */
{
    static const char* go = getenv("TM_NET_MEET"); static uint32_t other; if (!go || !*go) return;
    const uint32_t me = vm_read32(0x015416D4u); if (n != me) { if (n < 8u) other = body; return; }
    if (!other || (vm_read32(0x017B0DE0u) & 15u)) return;
    FILE* f = fopen(go, "r"); if (!f) return; fclose(f); remove(go);
    for (uint32_t k = 0xF0u; k < 0x170u; k += 4) vm_write32(body + k, vm_read32(other + k));
    for (uint32_t k = 0; k < 3; k++) { const float back = -25.0f * rf(other + 0x100u + 4 * k); for (uint32_t row : { 0x120u, 0x130u, 0x140u }) { const float v = rf(other + row + 4 * k) + back; uint32_t u; memcpy(&u, &v, 4); vm_write32(body + row + 4 * k, u); }
        vm_write32(body + 0x1B0u + 4 * k, 0); vm_write32(body + 0x1C0u + 4 * k, 0); }
    fprintf(stderr, "[online] test: player %u stands behind the other\n", n);
}
uint64_t tm_online_seen[16];      /* when each player's vehicle last moved, ms of steady_clock (online_go.cpp) */
void tm_online_car(uint32_t car)
{
    static const char* const lan = getenv("PS3_NET_LAN"); if (lan && *lan) if (const uint32_t owner = vm_read32(car + 0x4218u)) if (const uint32_t p = vm_read32(owner + 0x950Cu); p < 16u) tm_online_seen[p] = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    static FILE* f; static bool read; if (!read) { read = true; const char* e = getenv("TM_NET_POS"); if (e && *e) f = fopen(e, "w"); }
    if (!f) return;      /* both are for tests with this file */
    const uint32_t who = vm_read32(car + 0x4218u), body = vm_read32(car + 0x5A78u); if (!who || !body) return;
    const uint32_t n = vm_read32(who + 0x950Cu); static long long next[16]; if (n > 15) return; meet(n, body);
    const long long now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    if (now < next[n]) return; next[n] = now - now % 100 + 100;
    fprintf(f, "%lld %u %.3f %.3f %.3f %.2f\n", now, n, rf(body + 0x120u), rf(body + 0x124u), rf(body + 0x128u), rf(car + 0x28u)); fflush(f);
}

/* Not changed any more. The names stay hooks (tools/post_lift.py), so that nobody has to translate the game's code again. */
void func_00167440_lifted(ppu_context* ctx); void func_00167440(ppu_context* ctx) { func_00167440_lifted(ctx); }
void func_00167658_lifted(ppu_context* ctx); void func_00167658(ppu_context* ctx) { func_00167658_lifted(ctx); }
#else
void tm_online_frame(void) {}
void tm_online_car(uint32_t) {}
#endif
