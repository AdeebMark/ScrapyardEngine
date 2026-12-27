#ifndef RSX_PRESENT_MODES_H
#define RSX_PRESENT_MODES_H
/* How finished frames reach the screen, and how many a second. Included once, by rsx_live_draw.c.
 * The variable refresh path and the frame limiter are from Calypso (MIT, Copyright (c) 2026 Calypso
 * contributors, github.com/TheEvilMF/Calypso); the settings and their names are ours.
 *
 *   RSX_VSYNC=off   as soon as a frame is ready, whole pictures only (no tearing); the default for flip snapshots
 *            =on    with the screen's step
 *            =half  with every second step
 *            =vrr   as soon as it is ready and the screen follows (G-Sync, FreeSync). On a screen without
 *                   variable refresh this shows tearing.
 *   LD_PRESENT_INTERVAL (0, 1), the older measuring switch, goes before RSX_VSYNC.
 *   RSX_FPS_LIMIT=<n>  at most n frames a second (20 or more; 0 or unset: no limit of ours).
 */
enum { LD_SHOW_NOW = 0, LD_SHOW_VSYNC = 1, LD_SHOW_HALF = 2, LD_SHOW_VRR = 3 };
static int s_present_interval_host = -1;   /* rsx_live_draw_set_present_interval; -1 = none */
static int s_tearing;                      /* the system can do it and the swap chain is made for it */

static volatile int s_show_mode = -1;       /* asked for once, or put there by the host while running */
static int ld_present_mode(void)
{
    if (s_show_mode >= 0) return s_show_mode;
    const char *e = getenv("LD_PRESENT_INTERVAL"), *v = getenv("RSX_VSYNC"), *why = "default";
    int m = s_present_interval_host == 0 ? LD_SHOW_NOW : LD_SHOW_VSYNC;
    if (s_present_interval_host >= 0) why = "set by the host";
    if (v && *v) {
        why = "RSX_VSYNC";
        if (!strcmp(v, "on")) m = LD_SHOW_VSYNC; else if (!strcmp(v, "half")) m = LD_SHOW_HALF;
        else if (!strcmp(v, "vrr")) m = LD_SHOW_VRR; else if (!strcmp(v, "off")) m = LD_SHOW_NOW;
        else { fprintf(stderr, "[present] RSX_VSYNC=%s: off, on, half or vrr\n", v); why = "default"; }
    }
    if (e) { m = atoi(e) ? LD_SHOW_VSYNC : LD_SHOW_NOW; why = "LD_PRESENT_INTERVAL"; }
    if (m == LD_SHOW_VRR && !s_tearing) { m = LD_SHOW_NOW; why = "variable refresh is not possible here"; }
    static const char* const name[] = { "at once, whole pictures", "vsync", "vsync, half rate", "variable refresh" };
    fprintf(stderr, "[present] %s (%s)\n", name[m], why);
    return s_show_mode = m;
}
/* While running (a settings menu): off, on, half or vrr. */
void rsx_live_draw_set_vsync(const char* how)
{
    int m = !strcmp(how, "on") ? LD_SHOW_VSYNC : !strcmp(how, "half") ? LD_SHOW_HALF : !strcmp(how, "vrr") && s_tearing ? LD_SHOW_VRR : LD_SHOW_NOW;
    s_show_mode = m;
    fprintf(stderr, "[present] now %s\n", m == LD_SHOW_VSYNC ? "vsync" : m == LD_SHOW_HALF ? "vsync, half rate" : m == LD_SHOW_VRR ? "variable refresh" : "at once, whole pictures");
}
static UINT ld_present_interval(void) { const int m = ld_present_mode(); return m == LD_SHOW_VSYNC ? 1u : m == LD_SHOW_HALF ? 2u : 0u; }
static UINT ld_present_flags(void) { return ld_present_mode() == LD_SHOW_VRR ? DXGI_PRESENT_ALLOW_TEARING : 0u; }
static UINT ld_swap_flags(void) { return s_tearing ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0u; }

/* Before the swap chain is made. */
static void ld_tearing_ask(IDXGIFactory4* factory)
{
    IDXGIFactory5* f5 = NULL; BOOL can = FALSE;
    if (SUCCEEDED(factory->lpVtbl->QueryInterface(factory, &IID_IDXGIFactory5, (void**)&f5))) {
        if (FAILED(f5->lpVtbl->CheckFeatureSupport(f5, DXGI_FEATURE_PRESENT_ALLOW_TEARING, &can, sizeof can))) can = FALSE;
        f5->lpVtbl->Release(f5);
    }
    s_tearing = can != FALSE;
}

/* The refresh rate of the screen the window is on; 0 = unknown. */
static double ld_screen_hz(void)
{
    static double hz; static ULONGLONG asked;
    const ULONGLONG now = GetTickCount64();
    if (asked && now - asked < 2000) return hz;
    asked = now;
    DEVMODEA dm; memset(&dm, 0, sizeof dm); dm.dmSize = sizeof dm;
    MONITORINFOEXA mi; memset(&mi, 0, sizeof mi); mi.cbSize = sizeof mi;
    HMONITOR mon = s_ld_hwnd ? MonitorFromWindow(s_ld_hwnd, MONITOR_DEFAULTTOPRIMARY) : NULL;
    hz = mon && GetMonitorInfoA(mon, (MONITORINFO*)&mi) && EnumDisplaySettingsA(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm) &&
         dm.dmDisplayFrequency > 30 ? (double)dm.dmDisplayFrequency : 0.0;
    return hz;
}

/* 0 = none. With variable refresh a limit stays 4 under the screen's rate: above it the frames tear. */
static volatile double s_fps_own = -1.0;
void rsx_live_draw_set_fps_limit(double fps) { s_fps_own = fps >= 20.0 ? fps : 0.0; fprintf(stderr, "[present] now at most %.0f frames a second (0 = no limit)\n", s_fps_own); }
static double ld_fps_limit(void)
{
    double own = s_fps_own;
    if (own < 0.0) {
        const char* e = getenv("RSX_FPS_LIMIT"); own = e ? atof(e) : 0.0;
        if (!(own >= 20.0)) own = 0.0;
        s_fps_own = own;
        if (own > 0.0) fprintf(stderr, "[present] at most %.0f frames a second (RSX_FPS_LIMIT)\n", own);
    }
    if (ld_present_mode() != LD_SHOW_VRR) return own;
    const double hz = ld_screen_hz(), top = hz > 0.0 ? hz - 4.0 : 0.0;
    return top > 0.0 && (own <= 0.0 || own > top) ? top : own;
}

/* Sleeps to 1 ms before the moment, then spins. One caller only: in front of Present, or the title's frame start. */
static void ld_fps_limit_wait(void)
{
    static LONGLONG next, qpf; static HANDLE tmr;
    const double fps = ld_fps_limit();
    if (fps <= 0.0) return;
    if (!qpf) {
        LARGE_INTEGER f; QueryPerformanceFrequency(&f); qpf = f.QuadPart;
        tmr = CreateWaitableTimerExW(NULL, NULL, 0x00000002 /* high resolution */, TIMER_ALL_ACCESS);
    }
    const double period = (double)qpf / fps;
    LARGE_INTEGER q; QueryPerformanceCounter(&q);
    if (!next || q.QuadPart > next + (LONGLONG)(period * 2.0)) next = q.QuadPart;   /* far behind: start over */
    if (q.QuadPart < next) {
        const LONGLONG left = next - q.QuadPart, ms = qpf / 1000;
        if (tmr && left > 2 * ms) {
            LARGE_INTEGER due; due.QuadPart = -(LONGLONG)((double)(left - ms) * 1e7 / (double)qpf);
            if (SetWaitableTimer(tmr, &due, 0, NULL, NULL, FALSE)) WaitForSingleObject(tmr, INFINITE);
        }
        do { _mm_pause(); QueryPerformanceCounter(&q); } while (q.QuadPart < next);
    }
    next += (LONGLONG)period;
}

/* The host's choice, used unless RSX_VSYNC or LD_PRESENT_INTERVAL is set. cellGcmSys asks for 0 with
 * flip snapshots and in present-each-flip mode, so that the thread that walks the commands does not
 * wait for the screen. Call before the first present. */
void rsx_live_draw_set_present_interval(int interval) { s_present_interval_host = interval ? 1 : 0; }
#endif
