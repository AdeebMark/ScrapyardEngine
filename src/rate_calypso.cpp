/* See rate_calypso.h: after Calypso (MIT, docs/licenses/Calypso-MIT.txt; places mostly by Simon SAR). */
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include "ppu_recomp.h"
#include "rate_calypso.h"
static double k = 1, passed, since;                 /* this picture's part of 1/30 s; 1/30 s so far; seconds from the last picture with tick */
static double phase;                                /* how far into the running 1/30 s */
static bool rules, tick = true; static uint32_t behind;
static float get(uint32_t at) { const uint32_t w = vm_read32(at); float f; memcpy(&f, &w, 4); return f; }
static void put(uint32_t at, double x) { const float f = (float)x; uint32_t w; memcpy(&w, &f, 4); vm_write32(at, w); }
extern "C" {
void tm_cal_clock(double part, int on, int now, double seconds)
{
    static double sum; static uint32_t pictures, thirtieths;
    /* TM_RATE_CAL=0: without these places, to compare. Not in a network game, where all must play the same. */
    static const bool without = [] { const char* o = getenv("TM_RATE_CAL"); return o && atoi(o) == 0 && !getenv("PS3_NET_LAN"); }();
    if (without) on = 0;
    rules = on; k = on ? part : 1; tick = !on || now; passed += k; pictures++; phase = on ? phase + k : 0; if (tick) phase = std::max(0.0, phase - 1);
    sum += seconds; if (tick) { since = on ? sum : 0; sum = 0; thirtieths++; }
    behind = pictures - thirtieths;
}
int tm_cal_tick(void) { return tick; }
double tm_cal_part(double x) { return k == 1 ? x : (double)(float)(x * k); }
double tm_cal_over(double x) { return k == 1 ? x : (double)(float)(x / k); }
double tm_cal_keep(double x) { return k == 1 || !(x > 0) ? x : (double)(float)std::pow(x, k); }
double tm_cal_mix(double x) { return k == 1 || !(x > 0 && x < 1) ? x : (double)(float)(1 - std::pow(1 - x, k)); }
void tm_cal_vector(int rule, void* v)
{
    if (k == 1) return;
    uint32_t w[4]; memcpy(w, v, 16);
    for (uint32_t& x : w) {
        uint32_t b = __builtin_bswap32(x); float f; memcpy(&f, &b, 4);
        f = (float)(rule == '*' ? tm_cal_part(f) : rule == '/' ? tm_cal_over(f) : rule == '^' ? tm_cal_keep(f) : tm_cal_mix(f));
        memcpy(&b, &f, 4); x = __builtin_bswap32(b);
    }
    memcpy(v, w, 16);
}
uint64_t tm_cal_wait(uint64_t n) { return k == 1 || n <= 1 || n > 100000 ? n : (uint64_t)((double)n / k + 0.5); }
uint64_t tm_cal_number(uint64_t n) { return (uint32_t)((uint32_t)n - behind); }
uint64_t tm_cal_undo(uint64_t r, int64_t n) { return tick ? r : r - (uint64_t)n; }
uint64_t tm_cal_tick_r(uint64_t a, uint64_t b) { return tick ? a : b; }
double tm_cal_tick_f(double a, double b) { return tick ? a : b; }
double tm_cal_rest(double sum, double step) { return k == 1 ? sum : (double)(float)(sum + step * (k - 1)); }
double tm_cal_since(double s) { return since > 0 ? since : s; }
double tm_cal_halfway(double sum, double wanted)
{
    const double old = sum - wanted; return k == 1 ? sum : (double)(float)(2 * (old + (wanted - old) * (1 - std::pow(0.5, k))));
}
/* One or two pictures mean the next ones, at any rate. More are a time: the number of the 1/30 s then, in sixteenths, with the highest bit set. */
uint64_t tm_cal_later(uint64_t due, uint64_t now)
{
    const int32_t wait = (int32_t)((uint32_t)due - (uint32_t)now);
    return wait <= 2 || !rules ? due : 0x80000000u | (uint32_t)((passed + wait) * 16);
}
uint64_t tm_cal_due(uint64_t due)
{
    if (!((uint32_t)due >> 31)) return due;
    return passed + k / 2 >= ((uint32_t)due & 0x7FFFFFFFu) / 16.0 ? 0u : 0xFFFFFFFFu;
}
double tm_cal_blow(double speed, double enough, uint64_t who)
{
    struct Heard { uint32_t who; double last, next; }; static Heard all[8]; static uint32_t place;
    if (!rules || !(speed >= enough)) return speed;
    Heard* h = std::find_if(all, all + 8, [who](const Heard& x) { return x.who == (uint32_t)who; });
    if (h == all + 8) { h = all + place++ % 8; *h = { (uint32_t)who, -1, 0 }; }
    if (passed == h->last) return speed;                    /* all touches of the first picture are heard */
    if (passed < h->next - 1e-6) return 0;
    h->last = passed; h->next = (passed < h->next + 1 ? h->next : passed) + 1; return speed;
}
void tm_cal_path(uint64_t path_r, uint64_t shot_r)
{
    if (!rules) return;
    const uint32_t path = (uint32_t)path_r, shot = (uint32_t)shot_r, body = vm_read32(shot + 0x3D4);
    const double last = (double)(int32_t)vm_read32(path + 0x70) - 2, now = std::min((double)vm_read32(path + 0x74) - 1 + phase, last);
    const auto part = [path](double t, uint32_t at) {
        t = std::max(t, 0.0); const uint32_t i = (uint32_t)t, from = path + 0x1D0 + i * 0x50 + at; const double f = t - i, a = get(from);
        return f > 0 ? a + (get(from + 0x50) - a) * f : a; };
    double look[3][3]; bool turns = true;
    for (uint32_t j = 0; j < 3; j++) { put(shot + 0x100 + 4 * j, part(now - k, 0x30 + 4 * j)); put(body + 0x40 + 4 * j, part(now, 0x30 + 4 * j)); }
    for (uint32_t i = 0; i < 3; i++) {
        double size = 0; for (uint32_t j = 0; j < 3; j++) { look[i][j] = part(now, 0x10 * i + 4 * j); size += look[i][j] * look[i][j]; }
        turns &= size > .95; for (double& x : look[i]) x /= std::sqrt(size);
    }
    if (turns) for (uint32_t i = 0; i < 3; i++) for (uint32_t j = 0; j < 3; j++) put(body + 0x10 + 0x10 * i + 4 * j, look[i][j]);
}
}
