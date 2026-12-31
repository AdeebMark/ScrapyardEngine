/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Low latency (RSX_REFLEX). Included once, by rsx_live_draw.c.
 *
 * A title reads the controller, works out its frame and hands it over; when the card or the screen is behind, the finished
 * frame waits, and what was read is old by then. The wait belongs in front of the reading. On a GeForce card its driver knows
 * how long that has to be: NVIDIA Reflex, through NVAPI with Direct3D and through VK_NV_low_latency2 with Vulkan. On other
 * cards only the wait of our own frame limit (rsx_present_modes.h) goes there.
 *
 *   RSX_REFLEX=0 off (default), 1 on, 2 on and the graphics card's clock kept up ("boost")
 *   RSX_REFLEX_LOG=1: every 1200 frames how long a frame took from its start to its Present and to the end of its
 *                    drawing on the card
 *
 * A frame gets its number when it starts, on the title's thread (rsx_reflex_input). Where it is handed over the number is
 * put down at its display buffer (rsx_reflex_flip_request), and there the thread that shows the buffer finds it.
 *
 * The nv_ structures, their members' names, the kinds of marks and the function numbers are those of NVIDIA's nvapi.h and
 * nvapi_interface.h (MIT, Copyright (c) 2019-2026 NVIDIA CORPORATION & AFFILIATES); the library comes with the driver. */
#ifndef RSX_REFLEX_H
#define RSX_REFLEX_H

typedef struct {
    u32 version; u8 bLowLatencyMode, bLowLatencyBoost; u32 minimumIntervalUs; u8 bUseMarkersToOptimize, bUseMinQueueTime, rsvd[30];
} nv_sleep_mode;
typedef struct { u32 version; u64 frameID; int markerType; u64 rsvd0; u8 rsvd[56]; } nv_marker;
typedef struct {
    u32 version;
    struct {
        u64 frameID, inputSampleTime, simStartTime, simEndTime, renderSubmitStartTime, renderSubmitEndTime, presentStartTime, presentEndTime;
        u64 driverStartTime, driverEndTime, osRenderQueueStartTime, osRenderQueueEndTime, gpuRenderStartTime, gpuRenderEndTime;
        u32 gpuActiveRenderTimeUs, gpuFrameTimeUs; u8 rsvd[120];
    } frameReport[64];
    u8 rsvd[32];
} nv_latency;
enum { SIMULATION_START, SIMULATION_END, RENDERSUBMIT_START, RENDERSUBMIT_END, PRESENT_START, PRESENT_END };
_Static_assert(sizeof(nv_sleep_mode) == 44 && sizeof(nv_marker) == 88 && sizeof(nv_latency) == 8 + 64 * 240 + 32, "as in nvapi.h");

/* ---- NVAPI, in the shape the Vulkan layer has it too (rsx_low_latency_t) ---- */
static struct {
    int (__cdecl* sleep)(void* device);
    int (__cdecl* call[3])(void* device, void* about);
} s_nv;
enum { NV_SET_MODE, NV_MARK, NV_LATENCY };
static int nv_ask(int which, void* about, size_t size)      /* the structure's version is its size and a 1 above; 0 = fine */
{
    *(u32*)about = (u32)size | 1u << 16;
    return s_nv.call[which] ? s_nv.call[which](g.dev, about) : -1;
}
static int nv_can(void)
{
    static const u32 number[] = { [NV_SET_MODE] = 0xac1ca9e0u, [NV_MARK] = 0xd9984c05u, [NV_LATENCY] = 0x1a587f9cu };
    const HMODULE driver = LoadLibraryExA("nvapi64.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    void* (__cdecl* const find)(u32) = driver ? (void* (__cdecl*)(u32))(void*)GetProcAddress(driver, "nvapi_QueryInterface") : NULL;
    int (__cdecl* const initialize)(void) = find ? (int (__cdecl*)(void))find(0x0150e828u) : NULL;
    if (!initialize || initialize()) return 0;
    for (u32 i = 0; i < 3u; i++) s_nv.call[i] = (int (__cdecl*)(void*, void*))find(number[i]);
    s_nv.sleep = (int (__cdecl*)(void*))find(0x852cd1d2u);
    return s_nv.sleep && s_nv.call[NV_SET_MODE] && s_nv.call[NV_MARK];
}
static int nv_set(int on, int boost, unsigned min_interval_us)
{
    nv_sleep_mode m = { .bLowLatencyMode = on != 0, .bLowLatencyBoost = boost != 0, .minimumIntervalUs = min_interval_us, .bUseMarkersToOptimize = on != 0 };
    return !nv_ask(NV_SET_MODE, &m, sizeof m);
}
static void nv_sleep(void) { s_nv.sleep(g.dev); }
static void nv_mark(unsigned long long frame, int type) { nv_marker m = { .frameID = frame, .markerType = type }; nv_ask(NV_MARK, &m, sizeof m); }
static unsigned nv_report(double* ms)
{
    static nv_latency all; unsigned known = 0;
    memset(&all, 0, sizeof all);
    if (nv_ask(NV_LATENCY, &all, sizeof all)) return 0;
    for (u32 i = 0; i < 64u; i++) {
        const u64 from = all.frameReport[i].simStartTime, to = all.frameReport[i].gpuRenderEndTime;      /* microseconds */
        if (from && to > from) { *ms += (double)(to - from) / 1000.0; known++; }
    }
    return known;
}
static const rsx_low_latency_t s_nvapi = { .can = nv_can, .set = nv_set, .sleep = nv_sleep, .mark = nv_mark, .report = nv_report };

/* ---- the frames ---- */
#define RX_FRAMES 64u                             /* more than are ever under way */
static struct {
    const rsx_low_latency_t* driver;              /* NULL = this card or driver has no Reflex */
    volatile LONG asked, mode;                    /* 0, 1, 2 as the setting and as it is in force; -1 = not yet */
    double fps;                                   /* the rate the driver was told to hold */
    int log;
    volatile LONG64 frame;                        /* the one the title works on; the first is 1 */
    volatile LONG64 in_buffer[8];                 /* the one each display buffer holds */
    volatile LONG handed_over;                    /* since the controllers were last looked at */
    u64 finished, shown;                          /* the last one handed over, and shown */
    LONGLONG start[RX_FRAMES];
    struct { double sum, most; u32 n; } to_present;
} s_rx = { .asked = -1, .mode = -1 };

static double s_title_fps;                        /* the rate the title holds by itself; 0 = none, or unknown */
void rsx_live_draw_title_fps(double fps) { s_title_fps = fps; }
static LONG rx_mode_of(int v) { return v <= 0 ? 0 : v == 1 ? 1 : 2; }
void rsx_reflex_set(int mode) { InterlockedExchange(&s_rx.asked, rx_mode_of(mode)); }

static void rx_mark(u64 frame, int type) { if (s_rx.driver && frame && (s_rx.mode > 0 || s_rx.log)) s_rx.driver->mark(frame, type); }

/* The rate the driver holds in place of whoever would hold it at the frame's end: the lowest there is, 0 = none. Our own limit
 * as it is; the title's and the screen's one higher, as rounding must not make the driver the slower one. */
static double rx_lower(double a, double b) { return a <= 0.0 || (b > 0.0 && b < a) ? b : a; }
static double rx_fps(void)
{
    const UINT steps = ld_present_interval(); const double hz = steps ? ld_screen_hz() / steps : 0.0;
    const double others = rx_lower(s_title_fps, hz);
    return rx_lower(ld_fps_limit(), others > 0.0 ? others + 1.0 : 0.0);
}
static void rx_enter(LONG mode, double fps)
{
    s_rx.fps = fps;
    if (s_rx.driver && !s_rx.driver->set(mode > 0, mode == 2, mode > 0 && fps > 0.0 ? (unsigned)(1e6 / fps + 0.5) : 0u)) {
        fprintf(stderr, "[reflex] the driver refused: not used\n"); s_rx.driver = NULL;
    }
    if (mode != s_rx.mode) {
        if (s_rx.driver) fprintf(stderr, "[reflex] NVIDIA Reflex %s\n", mode == 2 ? "on, boost" : mode ? "on" : "off");
        else if (mode)   fprintf(stderr, "[reflex] no NVIDIA Reflex here: %s\n", ld_fps_limit() > 0.0 ? "the frame limit waits at the start of a frame" : "nothing to do without a frame limit");
    }
    s_rx.mode = mode;
}
/* The frame limit waits at the frame's start then, not in front of Present. */
static int rx_owns_limit(void) { return s_rx.mode > 0; }

/* On the title's own thread, in front of all it does for a frame. */
void rsx_reflex_frame_begin(void)
{
    if (!g.dev || !g.ready) return;
    if (s_rx.mode < 0) {
        const char *set = getenv("RSX_REFLEX"), *log = getenv("RSX_REFLEX_LOG");
        const rsx_low_latency_t* const has = g_rsx_d3d.foreign ? g_rsx_d3d.latency : &s_nvapi;      /* NVAPI wants Microsoft's device */
        s_rx.driver = has && has->can() ? has : NULL; s_rx.log = log && atoi(log);
        InterlockedCompareExchange(&s_rx.asked, rx_mode_of(set ? atoi(set) : 0), -1);
    }
    const LONG mode = s_rx.asked; const double fps = mode > 0 ? rx_fps() : 0.0;
    if (mode != s_rx.mode || fps != s_rx.fps) rx_enter(mode, fps);
    if (mode > 0) { if (s_rx.driver) s_rx.driver->sleep(); else ld_fps_limit_wait(); }

    const u64 frame = (u64)InterlockedIncrement64(&s_rx.frame); LARGE_INTEGER now;
    QueryPerformanceCounter(&now); s_rx.start[frame % RX_FRAMES] = now.QuadPart;
    rx_mark(frame, SIMULATION_START);
}
/* The host calls this wherever the title reads its controllers. This title does so at the top of its frame, so the first time
 * after a frame was handed over is the start of the next one, and no address in the title is needed. */
void rsx_reflex_input(void) { if (s_rx.handed_over && InterlockedExchange(&s_rx.handed_over, 0)) rsx_reflex_frame_begin(); }

/* The title hands its frame over, to be shown from this display buffer. */
void rsx_reflex_flip_request(u32 buffer)
{
    const u64 frame = (u64)s_rx.frame;
    if (frame && buffer < 8u) {
        InterlockedExchange64(&s_rx.in_buffer[buffer], (LONG64)frame);
        if (frame != s_rx.finished) rx_mark(s_rx.finished = frame, SIMULATION_END);
    }
    InterlockedExchange(&s_rx.handed_over, 1);
}

/* Around Present. The frame's number; 0 = none, or shown before. */
static u64 rx_present_begin(u32 buffer)
{
    const u64 frame = buffer < 8u ? (u64)s_rx.in_buffer[buffer] : 0u;
    if (frame <= s_rx.shown) return 0;
    rx_mark(frame, RENDERSUBMIT_END); rx_mark(frame, PRESENT_START);
    return s_rx.shown = frame;
}
static void rx_present_end(u64 frame)
{
    if (!frame) return;
    rx_mark(frame, PRESENT_END); rx_mark(frame + 1u, RENDERSUBMIT_START);
    if (!s_rx.log) return;
    LARGE_INTEGER now, second; QueryPerformanceCounter(&now); QueryPerformanceFrequency(&second);
    const double ms = 1e3 * (double)(now.QuadPart - s_rx.start[frame % RX_FRAMES]) / (double)second.QuadPart;
    s_rx.to_present.sum += ms; if (ms > s_rx.to_present.most) s_rx.to_present.most = ms;
    if (++s_rx.to_present.n == 1200u) {
        double drawn = 0.0; const unsigned known = s_rx.driver ? s_rx.driver->report(&drawn) : 0u;
        fprintf(stderr, "[reflex] mode %ld, 1200 frames: handed over %.2f ms after their start (the slowest %.1f), drawn %.2f ms after it (the driver's figures, %u frames)\n",
                (long)s_rx.mode, s_rx.to_present.sum / 1200.0, s_rx.to_present.most, known ? drawn / known : 0.0, known);
        memset(&s_rx.to_present, 0, sizeof s_rx.to_present);
    }
}
#endif
