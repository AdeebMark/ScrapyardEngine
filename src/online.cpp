/*
 * Matches with other PCs at any frame rate (European build).
 *
 * The title moves other players' vehicles towards what their owners send, and turns their gunners, only in frames of at
 * least 8 ms: on the console that meant "not while paused". Above 125 frames a second it meant never. The vehicles' step
 * takes any frame time, so its limit becomes 0.5 ms; the gunners' has 60 a second written into it and runs that often.
 *
 * Found and first solved by Calypso (tm_online.cpp, MIT) in the US build 1.06; the addresses here are of BCES01400, each
 * the same distance in front of the same function (000623C0, 00122A20, 0018AB90, 00167440, 00167658).
 * The length checks of packets (tm_answer_fits, tm_piece_fits) are Calypso's too: US 1.06 007254C0, 0072617C, 0073A690.
 */
#include <algorithm>
#include <cstdint>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "ppu_recomp.h"

#ifdef TM_TITLE_BCES01400
static float rf(uint32_t a) { const uint32_t u = vm_read32(a); float f; memcpy(&f, &u, 4); return f; }

void tm_online_frame(void)      /* once a frame, src/camera.cpp; the first one does it */
{
    static bool done; if (done) return; done = true;
    static const uint32_t at[5] = { 0x000622E0u, 0x00122944u, 0x0018AAC0u, 0x00167428u, 0x00167640u };
    int n = 0; for (uint32_t a : at) if (vm_read32(a) == 0x3C03126Fu) { vm_write32(a, 0x3A03126Fu); n++; }
    fprintf(stderr, "[online] frame time limits: %d of 5\n", n);
}

/* The title copies what another PC sent by the length that stands in the packet, without a look at its own room. tools/post_lift.py puts
 * these before the three copies: an answer to a search (007133F0, 007140AC; 300 bytes of room) and a piece of a longer message (007285C0;
 * r29: the whole, its length at +0xC). A piece that lies outside is not copied. */
void tm_answer_fits(ppu_context* ctx) { if ((uint32_t)ctx->gpr[5] > 300u) ctx->gpr[5] = 300; }
void tm_piece_fits(ppu_context* ctx)
{
    const uint32_t at = vm_read32((uint32_t)ctx->gpr[1] + 0x94u), all = vm_read32((uint32_t)ctx->gpr[29] + 0xCu); if (at > all || (uint32_t)ctx->gpr[5] > all - at) ctx->gpr[5] = 0;
}

static bool gunner_turn(uint32_t player)
{
    static float left[32]; player &= 31u;
    const uint32_t frames = vm_read32(0x00F4A2C8u); const int n = frames ? (int)vm_read32(frames + 0x254u) : 1;
    const float dt = rf(0x017B0D08u) * rf(0x017B0D14u), step = (float)std::max(1, std::min(n, 4)) / 60.0f;
    if (!(dt < step * 0.99f)) { left[player] = 0; return true; }
    if ((left[player] += dt) >= step) { left[player] = std::min(left[player] - step, step); return true; }
    const uint32_t f = 0x01543B00u + player * 480u + 0x1D0u; const uint8_t b = vm_read8(f);   /* what it does in every frame: the first packet is taken */
    if (player < 16u && (b >> 5 & 3) == 1) vm_write8(f, (uint8_t)((b & ~0x60) | 0x40));
    return false;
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

void func_00167440_lifted(ppu_context* ctx);
void func_00167658_lifted(ppu_context* ctx);
void func_00167440(ppu_context* ctx) { if (gunner_turn((uint32_t)ctx->gpr[4])) func_00167440_lifted(ctx); }
void func_00167658(ppu_context* ctx) { if (gunner_turn((uint32_t)ctx->gpr[4])) func_00167658_lifted(ctx); }
#else
void tm_online_frame(void) {}
void tm_online_car(uint32_t) {}
#endif
