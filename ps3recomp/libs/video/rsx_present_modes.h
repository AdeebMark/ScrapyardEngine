/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* How finished frames reach the screen, and how many a second. Included once, by rsx_live_draw.c.
 *
 *   RSX_VSYNC=off   as soon as a frame is ready, whole pictures only (no tearing); the default for flip snapshots
 *            =on    with the screen's step
 *            =half  with every second step
 *            =vrr   as soon as it is ready and the screen follows (G-Sync, FreeSync). On a screen without
 *                   variable refresh this shows tearing.
 *   LD_PRESENT_INTERVAL (0, 1), the older measuring switch, goes before RSX_VSYNC.
 *   RSX_FPS_LIMIT=<n>  at most n frames a second (20 or more; 0 or unset: no limit of ours).
 */
#ifndef RSX_PRESENT_MODES_H
#define RSX_PRESENT_MODES_H

enum { LD_SHOW_NOW, LD_SHOW_VSYNC, LD_SHOW_HALF, LD_SHOW_VRR, LD_SHOW_MODES };
static const struct { const char *setting, *says; UINT steps, flags; } ld_show[LD_SHOW_MODES] = {
    [LD_SHOW_NOW]   = { "off",  "at once, whole pictures", 0, 0 },
    [LD_SHOW_VSYNC] = { "on",   "vsync",                   1, 0 },
    [LD_SHOW_HALF]  = { "half", "vsync, half rate",        2, 0 },
    [LD_SHOW_VRR]   = { "vrr",  "variable refresh",        0, DXGI_PRESENT_ALLOW_TEARING },
};
static struct {
    volatile int mode;          /* LD_SHOW_* + 1; 0 = not asked for yet. The game's menu changes it while frames are shown */
    int host;                   /* the host's choice in the same way, below the settings */
    int tearing;                /* the system can do it, and the swap chain is made for it: variable refresh needs that */
} s_show;

static int ld_show_named(const char* setting)      /* -1 = there is no such one */
{
    int m = LD_SHOW_MODES - 1;
    while (m >= 0 && strcmp(ld_show[m].setting, setting)) m--;
    return m;
}
static void ld_show_take(int mode, const char* from)
{
    if (mode == LD_SHOW_VRR && !s_show.tearing) { mode = LD_SHOW_NOW; from = "variable refresh is not possible here"; }
    s_show.mode = mode + 1;
    fprintf(stderr, "[present] %s (%s)\n", ld_show[mode].says, from);
}
static int ld_present_mode(void)
{
    if (!s_show.mode) {
        const char* const old = getenv("LD_PRESENT_INTERVAL"); const char* const set = getenv("RSX_VSYNC");
        const int named = set && *set ? ld_show_named(set) : -1;
        if (set && *set && named < 0) fprintf(stderr, "[present] RSX_VSYNC=%s: off, on, half or vrr\n", set);
        if (old)                ld_show_take(atoi(old) ? LD_SHOW_VSYNC : LD_SHOW_NOW, "LD_PRESENT_INTERVAL");
        else if (named >= 0)    ld_show_take(named, "RSX_VSYNC");
        else if (s_show.host)   ld_show_take(s_show.host - 1, "set by the host");
        else                    ld_show_take(LD_SHOW_VSYNC, "default");
    }
    return s_show.mode - 1;
}
/* From the game's menu, while running. */
void rsx_live_draw_set_vsync(const char* how) { const int m = ld_show_named(how); ld_show_take(m < 0 ? LD_SHOW_NOW : m, "from the menu"); }
/* The host's choice, used unless a setting says otherwise. cellGcmSys asks for 0 with flip snapshots and in
 * present-each-flip mode, so that the thread that walks the commands does not wait for the screen. Before the first frame. */
void rsx_live_draw_set_present_interval(int interval) { s_show.host = (interval ? LD_SHOW_VSYNC : LD_SHOW_NOW) + 1; }

static UINT ld_present_interval(void) { return ld_show[ld_present_mode()].steps; }
static UINT ld_present_flags(void)    { return ld_show[ld_present_mode()].flags; }

/* What the swap chain is made with; ld_tearing_ask comes before it is made. */
static UINT ld_swap_flags(void) { return s_show.tearing ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0u; }
static void ld_tearing_ask(IDXGIFactory4* factory)
{
    IDXGIFactory5* newer; BOOL yes = FALSE;
    s_show.tearing = 0;
    if (factory->lpVtbl->QueryInterface(factory, &IID_IDXGIFactory5, (void**)&newer) != S_OK) return;
    const HRESULT asked = newer->lpVtbl->CheckFeatureSupport(newer, DXGI_FEATURE_PRESENT_ALLOW_TEARING, &yes, sizeof yes);
    s_show.tearing = asked == S_OK && yes;
    newer->lpVtbl->Release(newer);
}

/* The refresh rate of the screen the window is on, looked up again every other second (the window can move); 0 = unknown. */
static double ld_screen_hz(void)
{
    static ULONGLONG again; static double known;
    if (GetTickCount64() >= again) {
        MONITORINFOEXA screen = { .cbSize = sizeof screen }; DEVMODEA set = { .dmSize = sizeof set };
        known = 0.0; again = GetTickCount64() + 2000u;
        if (s_ld_hwnd && GetMonitorInfoA(MonitorFromWindow(s_ld_hwnd, MONITOR_DEFAULTTOPRIMARY), (MONITORINFO*)&screen)
                      && EnumDisplaySettingsA(screen.szDevice, ENUM_CURRENT_SETTINGS, &set) && set.dmDisplayFrequency > 30u)
            known = set.dmDisplayFrequency;
    }
    return known;
}

/* ---- the frame limit ---- */
static volatile double s_fps_most = -1.0;      /* 0 = none of ours; -1 = the setting was not read yet */
static double ld_fps_sane(double fps) { return fps >= 20.0 ? fps : 0.0; }
void rsx_live_draw_set_fps_limit(double fps)
{
    s_fps_most = ld_fps_sane(fps);
    fprintf(stderr, "[present] now at most %.0f frames a second (0 = no limit)\n", s_fps_most);
}
double rsx_live_draw_fps_limit(void) { return s_fps_most > 0.0 ? s_fps_most : 0.0; }      /* what was chosen, 0 = no limit */
/* A screen that follows the game does so only while the frames come slower than its own fastest step; a frame that comes
 * sooner tears. So with variable refresh a frame takes at least that step and a third of a millisecond, which is what the
 * times between frames scatter by: 59 on a screen of 60, 137 of 144, 222 of 240. */
#define LD_VRR_SPARE 0.000333
static double ld_fps_limit(void)               /* 0 = none */
{
    if (s_fps_most < 0.0) {
        const char* const set = getenv("RSX_FPS_LIMIT"); s_fps_most = ld_fps_sane(set ? atof(set) : 0.0);
        if (s_fps_most > 0.0) fprintf(stderr, "[present] at most %.0f frames a second (RSX_FPS_LIMIT)\n", s_fps_most);
    }
    const double chosen = s_fps_most, hz = ld_present_mode() == LD_SHOW_VRR ? ld_screen_hz() : 0.0;
    if (hz <= 0.0) return chosen;
    const double follows = 1.0 / (1.0 / hz + LD_VRR_SPARE);
    return chosen > 0.0 && chosen < follows ? chosen : follows;
}

/* The clock of the limit. Windows wakes a sleeping thread late, by how much differs between PCs and hours: `early` learns it,
 * 1 ms at most. It goes up at once when a wake came later than thought and down slowly, and only that rest is waited for awake.
 * So on a busy processor it is the whole 1 ms, on a quiet one a fraction of it. */
static struct { HANDLE timer; double tick; LONGLONG first, early; u64 frame; double fps; } s_pace;
static LONGLONG ld_pace_now(void) { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart; }
static void ld_pace_until(LONGLONG due)
{
    const LONGLONG least = (LONGLONG)(0.00015 / s_pace.tick), most = (LONGLONG)(0.001 / s_pace.tick);
    const LONGLONG wake = due - s_pace.early; LONGLONG now = ld_pace_now();
    if (s_pace.timer && wake - now > least) {
        LARGE_INTEGER in = { .QuadPart = -(LONGLONG)((double)(wake - now) * s_pace.tick * 1e7) };      /* negative: from now on, in 100 ns */
        if (SetWaitableTimer(s_pace.timer, &in, 0, NULL, NULL, FALSE) && WaitForSingleObject(s_pace.timer, 100) == WAIT_OBJECT_0) {
            now = ld_pace_now();
            const LONGLONG need = now - wake + least;
            if (need > s_pace.early) s_pace.early = need < most ? need : most;
            else { s_pace.early -= (s_pace.early - need) / 64; if (s_pace.early < least) s_pace.early = least; }
        }
    }
    while (now < due) { _mm_pause(); now = ld_pace_now(); }
}
/* In front of Present, or at the start of the title's frame (rsx_reflex.h): never both, it is one clock. Frame n is due at
 * first + n steps, so nothing is lost by rounding, and a frame that came late does not move the ones behind it. */
static void ld_fps_limit_wait(void)
{
    const double fps = ld_fps_limit();
    if (fps <= 0.0) { s_pace.fps = 0.0; return; }
    if (s_pace.tick == 0.0) {
        LARGE_INTEGER second; QueryPerformanceFrequency(&second); s_pace.tick = 1.0 / (double)second.QuadPart;
        s_pace.timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
        s_pace.early = (LONGLONG)(0.001 / s_pace.tick);
    }
    const double step = 1.0 / (fps * s_pace.tick);
    const LONGLONG due = s_pace.first + (LONGLONG)((double)++s_pace.frame * step), now = ld_pace_now();
    if (fps != s_pace.fps || (double)(now - due) > 2.0 * step) { s_pace.fps = fps; s_pace.first = now; s_pace.frame = 0; }      /* new, or too far behind */
    else ld_pace_until(due);
}
#endif
