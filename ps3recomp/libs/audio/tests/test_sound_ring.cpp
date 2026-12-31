/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Tries sound_ring.h without a device: clang -std=c++20 -O2 test_sound_ring.cpp && a.exe. Says what went wrong, or "ok". */
#include "../sound_ring.h"
#include <cstdio>
using namespace sound;
static int bad; static void is(bool good, const char* what) { if (!good) { bad++; printf("WRONG: %s\n", what); } }
static constexpr uint32_t kCh = 8, kBlocks = 8, kBytes = kFrames * kCh * 4; static constexpr uint64_t kMs = 1000000;
struct Ring {
    std::vector<float> mem; Port port;
    Ring() : mem(kFrames * kCh * kBlocks) { port.ring = (char*)mem.data(); port.channels = kCh; port.blocks = kBlocks; for (uint32_t i = 0; i < kBlocks; i++) clear(port.block(i), kBytes); }
    void write(uint64_t n, float v = .5f) { std::fill_n((float*)port.block(n), kFrames * kCh, v); }
};
int main()
{
    { Ring r; float* b = (float*)r.port.block(0); is(!written(b, kBytes), "a cleared block is not written"); is(std::fabs(b[31]) < 1e-30f, "the mark cannot be heard");
      std::fill_n(b, kFrames * kCh - 32, .1f); is(!written(b, kBytes), "all but the last line is not finished"); r.write(0, 0); is(written(b, kBytes), "written silence is written"); }
    { Ring r; uint64_t now = kMs; is(r.port.plan(now, true).step == Step::take && !r.port.plan(now, true).wait, "a port that has not begun holds nobody up");
      for (int i = 0; i < 7; i++) r.write(i);
      for (uint64_t n = 0; n < 40; n++) { is(r.port.plan(now, true).step == Step::take, "full: take"); r.port.gone(Was::sound); r.write(n + 7); now += 5 * kMs; }
      is(r.port.keeps_full, "it keeps its ring full");
      while (r.port.plan(now, true).step == Step::take) r.port.gone(Was::sound);
      is(written(r.port.block(r.port.taken), kBytes), "the last written block stays, so that the title finds its place"); is(r.port.plan(now, true).wait, "worth waiting for");
      const uint64_t place = r.port.taken; is(r.port.plan(now + 900 * kMs, true).step == Step::patch && r.port.taken == place, "still ours in its place"); is(r.port.plan(now + 1100 * kMs, true).step == Step::drop, "after a second the title stands still"); }
    { Ring r; r.write(0); r.port.plan(kMs, true); r.port.gone(Was::sound); const Port::Plan a = r.port.plan(2 * kMs, true); is(a.step == Step::take && a.wait, "a film: wait for the block that is read next"); is(!r.port.plan(400 * kMs, true).wait, "the film is over"); }
    { Patch p(2); float b[kFrames * 2], last = 0, most = 0, step = 0; auto tone = [&](uint32_t from) { for (uint32_t i = 0; i < kFrames; i++) b[i * 2] = b[i * 2 + 1] = std::sin((from + i) * 6.2831853f / 130); };
      for (uint32_t n = 0; n < 12; n++) { tone(n * kFrames); if (n == 6 || n == 7) p.missing(b); else p.heard(b); for (uint32_t i = 0; i < kFrames; i++) { step = std::max(step, std::fabs(b[i * 2] - last)); last = b[i * 2]; if (n == 6) most = std::max(most, std::fabs(last)); } }
      is(step < .1f, "no click"); is(most > .7f, "it goes on, not silent"); for (int i = 0; i < 6; i++) p.missing(b); is(b[100] == 0, "and fades away"); }
    { Pulls p; p.begin(480, 4096, 0); p.gave(2048); p.saw(1568, 10 * kMs); is(p.can_wait(1568, 11 * kMs), "just pulled: it can wait"); is(p.can_wait(1568, 19 * kMs), "enough for the next one"); is(!p.can_wait(300, 19 * kMs), "too little left"); is(!p.can_wait(1200, 45 * kMs), "it left some out: they come at once"); }
    if (!bad) printf("ok\n"); return bad != 0;
}
