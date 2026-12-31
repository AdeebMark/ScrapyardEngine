/*
 * ps3recomp - Track B live NV4097 draw path (implementation)
 *
 * See rsx_live_draw.h. This is the validated capture-replay D3D12 engine
 * (libs/video/tests/replay_main.c) lifted into a runtime module and driven by
 * the live FIFO consumer instead of an .rxs file:
 *   - rsx_dispatch register-file model (shared, unchanged)
 *   - NV40 VP/FP -> HLSL decompilers (shared, unchanged)
 *   - B1 render/sampler state -> D3D12 PSO + dynamic samplers + mip chains
 *
 * Differences from the harness:
 *   - guest memory comes from an injected resolver (the runtime's vm_base map),
 *     not a private arena;
 *   - present goes to a swap chain bound to the runtime's window, not a PPM
 *     readback;
 *   - the whole engine is gated behind RSX_DRAW (default ON; "0" = off).
 *
 * Clean-room: NV40 ISA/register facts from envytools rnndb + Mesa nv30 +
 * psdevwiki; RPCS3 as a read-only fact oracle only.
 */

#include "rsx_live_draw.h"
#include "rsx_present_thread.h"
#include "ps3emu/yz_runtime_config.h"
#include "ps3emu/yz_frontier_trace.h"
#include "ps3emu/log_first.h"

#if !defined(_WIN32)

/* Non-Windows: the whole path is a no-op (D3D12 is Windows-only). */
int  rsx_live_draw_enabled(void) { return 0; }
int  rsx_live_draw_init(void* hwnd, u32 w, u32 h, rsx_live_guest_ptr_fn f, void* u)
{ (void)hwnd; (void)w; (void)h; (void)f; (void)u; return 0; }
void rsx_live_draw_seed_registers(const u32* r, u32 n) { (void)r; (void)n; }
void rsx_live_draw_seed_transform_program(const u32* w, u32 n) { (void)w; (void)n; }
void rsx_live_draw_seed_transform_constants(const u32* w, u32 n) { (void)w; (void)n; }
void rsx_live_draw_set_display_buffer(
    u32 b, u32 l, u32 o, u32 p, u32 w, u32 h)
{ (void)b; (void)l; (void)o; (void)p; (void)w; (void)h; }
void rsx_live_draw_method(u32 m, u32 a) { (void)m; (void)a; }
int  rsx_live_draw_upload_run(u32 m, const u8* s, u32 n) { (void)m; (void)s; (void)n; return 0; }
int  rsx_live_draw_run(u32 m, u32 t, const u8* s, u32 n) { (void)m; (void)t; (void)s; (void)n; return 0; }
volatile int g_ld_draw_memo;
void rsx_live_draw_set_fifo_position(u32 g, u32 p) { (void)g; (void)p; }
void rsx_live_draw_note_inline_transfer(u32 d, u32 o, u32 v)
{ (void)d; (void)o; (void)v; }
int  rsx_live_draw_blit(u32 sl, u32 sa, u32 sp, u32 dl, u32 da, u32 dp, u32 w, u32 h)
{ (void)sl; (void)sa; (void)sp; (void)dl; (void)da; (void)dp; (void)w; (void)h; return 0; }
void rsx_live_draw_guest_read(u32 l, u32 o, u32 p, u32 w, u32 h, u32 d)
{ (void)l; (void)o; (void)p; (void)w; (void)h; (void)d; }
void rsx_live_draw_set_present_interval(int interval) { (void)interval; }
void rsx_live_draw_title_fps(double fps) { (void)fps; }
void rsx_reflex_frame_begin(void) {}
void rsx_reflex_input(void) {}
void rsx_reflex_flip_request(u32 buffer) { (void)buffer; }
int  rsx_live_draw_overlay_level(void) { return 0; }
void rsx_live_draw_tape(rsx_tape_want_fn w, rsx_tape_got_fn g) { (void)w; (void)g; }
void rsx_live_draw_tape_free(int s) { (void)s; }
int  rsx_live_draw_screen_set(const u8* p, u32 w, u32 h, u32 r) { (void)p; (void)w; (void)h; (void)r; return 0; }
int  rsx_live_draw_panel_set(const u8* p, u32 w, u32 h) { (void)p; (void)w; (void)h; return 0; }
void rsx_live_draw_screen_on(int f, int p) { (void)f; (void)p; }
int  rsx_live_draw_overlay_set(const void* p, u32 w, u32 h, int c) { (void)p; (void)w; (void)h; (void)c; return 0; }
int  rsx_live_draw_menu_set(const void* p, u32 w, u32 h, float s) { (void)p; (void)w; (void)h; (void)s; return 0; }
void rsx_live_draw_menu_on(int on) { (void)on; }
int  rsx_live_draw_talk_set(const void* p, u32 w, u32 h) { (void)p; (void)w; (void)h; return 0; }
void rsx_live_draw_talk_on(int on) { (void)on; }
int  rsx_live_draw_award_show(const void* p, u32 w, u32 h, float s) { (void)p; (void)w; (void)h; (void)s; return 0; }
int  rsx_live_draw_award_on(void) { return 0; }
u32  rsx_live_draw_frame_times(float* o, u32 n) { (void)o; (void)n; return 0; }
int  rsx_live_draw_video_memory(u64* u) { (void)u; return 0; }
u32  rsx_live_draw_frame_count(void) { return 0; }
u64  rsx_live_draw_card(void) { return 0; }
double rsx_live_draw_fps_limit(void) { return 0; }
void rsx_live_draw_output_size(u32* w, u32* h) { *w = *h = 0; }
void rsx_live_draw_flip_snapshot(u32 b) { (void)b; }
int  rsx_live_draw_present_snapshot(void) { return 0; }
void rsx_live_draw_guest_wrote(u32 l, u32 o, u32 p, u32 w, u32 h, u32 sl)
{ (void)l; (void)o; (void)p; (void)w; (void)h; (void)sl; }
int  rsx_live_draw_resolve_blit(u32 sl, u32 sa, u32 sp, u32 ds, u32 dt, u32 dl, u32 da,
                                u32 dp, u32 x, u32 y, u32 w, u32 h)
{ (void)sl; (void)sa; (void)sp; (void)ds; (void)dt; (void)dl; (void)da; (void)dp;
  (void)x; (void)y; (void)w; (void)h; return 0; }
void rsx_live_draw_note_resolve(u32 sl, u32 sa, u32 dl, u32 da)
{ (void)sl; (void)sa; (void)dl; (void)da; }
void rsx_live_draw_flush(void) {}
void rsx_live_draw_guest_sync(void) {}
void rsx_live_draw_zpass_clear(void) {}
int rsx_live_draw_zpass_report(u32 index) { (void)index; return 0; }
void rsx_live_draw_idle(void) {}
int rsx_live_draw_handover_copy(u32 o, u32 p, u32 w, u32 h, u32 d, u32 dp)
{ (void)o; (void)p; (void)w; (void)h; (void)d; (void)dp; return 0; }
int rsx_live_draw_handover_then(void (*fn)(u32), u32 arg) { (void)fn; (void)arg; return 0; }
void rsx_live_draw_handover_join(u32 ea, u32 bytes) { (void)ea; (void)bytes; }
void rsx_live_draw_set_mlaa(u32 ea) { (void)ea; }
int  rsx_live_draw_postfx_begin(u32 w, u32 n) { (void)w; (void)n; return 0; }
void rsx_live_draw_postfx_layers(u32 a, u32 b, u32 c, u32 d) { (void)a; (void)b; (void)c; (void)d; }
void rsx_live_draw_postfx_submit(const rsx_postfx_params* p) { (void)p; }
int  rsx_live_draw_postfx_brightness(float out[64]) { (void)out; return 0; }
void rsx_live_draw_guest_wrote_src(u32 ea) { (void)ea; }
void rsx_live_draw_parallel(void (*fn)(void*, u32, u32), void* ctx, u32 n, u32 grain)
{ (void)grain; fn(ctx, 0, n); }
void rsx_live_draw_present(u32 b) { (void)b; }
void rsx_live_draw_set_movie_mode(int on) { (void)on; }
void rsx_live_draw_present_rgba(const uint8_t* r, u32 w, u32 h) { (void)r; (void)w; (void)h; }
u32  rsx_live_draw_get_frames(void) { return 0; }
void* rsx_live_draw_get_present_thread_handle(void) { return NULL; }
u32  rsx_live_draw_get_last_draws(void) { return 0; }
double rsx_live_draw_get_present_fps(void) { return 0.0; }
void rsx_live_draw_dump_present_samples(void) {}
void rsx_live_draw_a010_probe_begin(void) {}
int  rsx_live_draw_a010_probe_active(void) { return 0; }
int  rsx_live_draw_a010_world_ready(void) { return 1; }
int  rsx_live_draw_debug_dump_surface(u32 l, u32 o, const char* p)
{ (void)l; (void)o; (void)p; return -1; }
void rsx_live_draw_set_a010_camera_matrix(const float* m) { (void)m; }
void rsx_live_draw_shutdown(void) {}

#else /* _WIN32 */

#define _CRT_SECURE_NO_WARNINGS

#include "rsx_dispatch.h"
#include "rsx_fp_decompiler.h"
#include "rsx_texture_layout.h"   /* rsx_swizzle_offset_3d */
static unsigned long long g_ld_bind_white = 0, g_ld_bind_real = 0, g_ld_bind_surf = 0;
/* Set once PS1 VRAM actually holds a drawn frame (see the PS1_PC heartbeat).
 * Every surface dump before this is an early-boot snapshot of a framebuffer the
 * PS1 has not drawn into yet -- which is what made nonblack=0 look like a broken
 * pipeline when it was the correct reading of an empty source. */
static volatile long g_ld_ps1_vram_ready = 0;
#include "rsx_restart_cuts.h"
#include "rsx_vertex_compact.h"
#include "rsx_vp_decompiler.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>

#if defined(YZ_PERF_CLEAN) || defined(_MSC_VER)
#define LD_DIAG_ENABLED(name) 0
#else
/* Cached per call site: several of these sit on per-draw paths. */
#define LD_DIAG_ENABLED(name) ({ static int _ld_diag = -1; \
    if (_ld_diag < 0) _ld_diag = getenv(name) != NULL; _ld_diag; })
#endif
#include <string.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <initguid.h>
#include <immintrin.h>
#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <dxgi1_4.h>
#include <d3dcompiler.h>
#include "rsx_d3d_api.h"
rsx_d3d_api_t g_rsx_d3d = { (D3D12CreateDevice), (D3D12SerializeRootSignature), (D3DCompile), NULL, 0 };
#include "rsx_upscale.h"
#include "rsx_vertex_formats.h"
#include "rsx_d3d12_device.h"
#include "rsx_fence_wait.h"
#include "ps3emu/ps3_ftrace.h"   /* PS3_FTRACE: the GPU fence wait */
#include <sys/stat.h>
/* A flag another thread sets, read on the draw path. An aligned load is enough: the locked
 * InterlockedCompareExchange(&x, 0, 0) that stood here first had to drain every pending store,
 * and the draw path writes to write-combined upload memory (a third of sink_end_impl). */
#define LD_READ_FLAG(x) ReadAcquire((volatile LONG const*)&(x))

#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")

/* Armed by the a010 AUTH repair only after its animation palette is resident. */
extern volatile LONG g_yz_a010_reference_camera_active;
/* Published when the Sunshine Orphanage AUTH root becomes live. */
extern volatile LONG g_yz_a010_root_active;
/* Opt-in headless gameplay-proof handshake, owned jointly with cellPad.c. */
extern volatile LONG g_yz_movement_proof_phase;
extern volatile unsigned long long g_yz_auto_start_tick;

/* ---------------------------------------------------------------------------
 * Engine state (module-static; single live RSX)
 * -----------------------------------------------------------------------*/

#define LD_SWAP_BUFFERS  2
#define MAX_SURFACES     64
/* 1024 overflowed in a Twisted Metal match (~1 eviction a frame, each a
 * decode, an upload and a new D3D resource). */
#define MAX_TEXTURES     8192   /* 4096 filled up in one Twisted Metal story match */
#define MAX_RETIRED_TEXTURES 4096
#define MAX_VTEX         64
#define MAX_SAMPLERS     256
/*
 * A full live boot carries shader pairs from startup movies, menus, and AUTH
 * into the orphanage.  The old 256-entry cap was already exhausted there,
 * causing 155/328 sampled a010 groups to return NULL from get_pso().  The
 * one-frame reference alone uses 197 pairs.  A full visible boot through
 * orphanage and into Akiyama measured 2,296 distinct requested PSO keys before
 * the first presentation stall, so use the next power of two with headroom.
 */
/* 8192 filled up in one long Twisted Metal match: every new draw was then dropped
 * (no ground, no text). See also ld_canonical_state. */
#define MAX_PSOS         32768
#define FORMER_MAX_SHADER_BLOBS 2048
#define MAX_SHADER_BLOBS 8192
#define MAX_REJECTED_PSO_KEYS 8192
#define UPLOAD_SIZE      (64u * 1024 * 1024)
#define SHADER_DISK_CACHE_MAGIC   0x43535A59u /* "YZSC" */
/* v2: OP_KIL now emits discard (was a dropped TODO) — cached v1 pixel
 * shaders would silently keep the old no-discard codegen. */
#define SHADER_DISK_CACHE_VERSION 2u
#define SHADER_DISK_CACHE_MAX_BLOB (4u * 1024u * 1024u)

#define SRV_WHITE        0
#define SRV_SURFACE_BASE 1
#define SRV_ZDEPTH_BASE  (SRV_SURFACE_BASE + MAX_SURFACES)
#define SRV_TEXTURE_BASE (SRV_ZDEPTH_BASE + MAX_SURFACES)
#define SRV_VTEX_BASE    (SRV_TEXTURE_BASE + MAX_TEXTURES)
#define SRV_HEAP_SLOTS   (SRV_VTEX_BASE + MAX_VTEX)
#define SRV_DEPTH_SOURCE_BASE SRV_HEAP_SLOTS
#define UAV_ZDEPTH_BASE   (SRV_DEPTH_SOURCE_BASE + MAX_SURFACES)
/* Per-surface copy a draw samples when it reads its own render target. */
#define SRV_FEEDBACK_BASE (UAV_ZDEPTH_BASE + MAX_SURFACES)
/* Top-left windows of a surface for smaller textures that alias it (see surface_window). */
#define LD_SWIN_PER       2
#define SRV_SURF_WIN_BASE (SRV_FEEDBACK_BASE + MAX_SURFACES)
/* Per-zeta RGBA8 copy of the depth packed as the RSX sees a Z24S8 word read
 * through an A8R8G8B8 texture (see zdepth_pack_create). */
#define UAV_ZPACK_BASE    (SRV_SURF_WIN_BASE + MAX_SURFACES * LD_SWIN_PER)
#define SRV_ZPACK_BASE    (UAV_ZPACK_BASE + MAX_SURFACES)
/* The stencil plane of each zeta, for the low byte of that packed word. */
#define SRV_STENCIL_SOURCE_BASE (SRV_ZPACK_BASE + MAX_SURFACES)
#define SRV_CPU_HEAP_SLOTS (SRV_STENCIL_SOURCE_BASE + MAX_SURFACES)
#define SRV_TABLE_SIZE   16
/* One a draw at most; a full ring means waiting for the GPU in the frame. */
#define SRV_RING_TABLES  8192
/* The last tables are for depth snapshots: they cannot flush, and a draw that
 * filled the ring left them without one (stale depth or shadow map). */
#define SRV_RING_SNAPSHOT_RESERVE 64

#define SMP_DEFAULT      0
#define SMP_CACHE_SLOTS  MAX_SAMPLERS
#define SMP_TABLE_SIZE   16
/* A shader-visible SAMPLER heap is hard-capped at 2048 descriptors by D3D12
 * (D3D12_MAX_SHADER_VISIBLE_SAMPLER_HEAP_SIZE). SMP_RING_TABLES*SMP_TABLE_SIZE
 * must stay <= 2048, else CreateDescriptorHeap fails. Identical sampler
 * tables share entries, so this is 128 unique tables between GPU flushes. */
#define SMP_RING_TABLES  128

#define CB_BLOCK_BYTES   ((512 + 3) * 16)      /* constants, viewport (2), part of the HUD (rsx_live_hud.h) */
#define CB_BLOCK_ALIGNED ((CB_BLOCK_BYTES + 255) & ~255u)
#define CB_RING_BYTES    (CB_BLOCK_ALIGNED * SRV_RING_TABLES)
#define PS_CB_RING_BYTES CB_RING_BYTES
#define LD_VARIANT_SET_CAPACITY (MAX_SHADER_BLOBS * 2u)

#define VERT_STRIDE      (16 * 4 * 4)   /* 16 attrs * float4                  */
#define VERT_BUFFER_SIZE (256u * 1024u * 1024u)
#define INDEX_BUFFER_SIZE (64u * 1024u * 1024u)
#define LD_INVALID_SURFACE 0xFFFFFFFFu

/* gcm texture format bytes (mirror rsx_dispatch.h) */
#define TEX_FMT_B8         0x81
#define TEX_FMT_A1R5G5B5   0x82
#define TEX_FMT_A4R4G4B4   0x83
#define TEX_FMT_R5G6B5     0x84
#define TEX_FMT_A8R8G8B8   0x85
#define TEX_FMT_DXT1       0x86
#define TEX_FMT_DXT23      0x87
#define TEX_FMT_DXT45      0x88
#define TEX_FMT_G8B8       0x8B
#define TEX_FMT_DEPTH24_D8 0x90
#define TEX_FMT_LINEAR     0x20
#define TEX_FMT_UNNORM     0x40
#define TEX_FMT_BASE_MASK  0x9F

typedef struct {
    u32 location, offset;
    ID3D12Resource* tex;
    u32 w, h;                 /* guest pixels */
    u32 k;                    /* host pixels per guest pixel each way (ld_render_scale) */
    u32 made_for;             /* LD_FOR_*, see ld_frame_goes */
    DXGI_FORMAT fmt;
    ID3D12Resource* fb_tex;   /* feedback copy, see surface_feedback_srv */
    u64 fb_serial;            /* last_write_serial the copy was taken at */
    u8  fb_valid;             /* fb_tex holds a copy (of fb_serial) */
    u32 pitch;                /* guest row pitch of colour target 0 (bytes), 0 = unknown */
    /* Top-left windows of the surface for smaller aliasing textures (see surface_window). */
    struct { ID3D12Resource* tex; ID3D12Resource* src; u32 w, h, wgen, used; } swin[LD_SWIN_PER];
    u32 swin_wgen;            /* bumped by every write into the surface; a window older than it is recopied */
    u64 last_write_serial;    /* production ordering across same-address views */
    u64 view_serial;          /* last_write_serial already copied into the picture it is part of (ld_view_flush) */
    u64 picture_serial;       /* that picture's last_write_serial when the two were last equal */
    u8  window;               /* a part of a bigger picture, only there to be sampled (ld_split_window) */
    u8  ct0_ghost;            /* only ever the nominal target of colourless (RT_ENABLE 0) draws, see ld_ct_no_colour */
#if !defined(YZ_PERF_CLEAN)
    u32 resource_serial;
    u32 last_write_generation;
    u32 last_write_kind;
    u32 last_create_generation;
    u32 last_draw_generation;
    u32 last_clear_generation;
    u32 last_copy_generation;
    u32 last_blit_generation;
    u32 last_resolve_generation;
    u32 last_other_generation;
    u32 last_guest_blit_generation;
    u32 last_present_copy_generation;
#endif
} surface_t;
typedef struct {
    u32 location, offset, pitch, width, height;
    int valid;
    int resolve_src;   /* surface slot + 1 a scaled blit resolves into this buffer; 0 = none */
} display_buffer_t;
typedef struct {
    u32 location, offset;
    ID3D12Resource* tex;
    ID3D12Resource* snapshot;
    u32 w, h;
    u32 k;                                /* host pixels per guest pixel each way; w, h, snapshot_* are guest pixels */
    u32 snapshot_w, snapshot_h;
    D3D12_RESOURCE_STATES snapshot_state;
    ID3D12Resource* pack;                 /* RGBA8: bytes of the Z24S8 word, A,R,G,B order */
    D3D12_RESOURCE_STATES pack_state;
    u32 pitch;                            /* guest row pitch (SURFACE_PITCH_Z), 0 = not bound yet */
    u64 write_gen;                        /* bumped by every draw and clear bound to it (rsx_live_draw_guest_read) */
    int cleared;
    int had_write;
    int snapshot_valid;
    u64 draws;
    u64 depth_test_draws;
    u64 depth_write_draws;
    u64 depth_both_draws;
    int reject_logged;
} zdepth_t;
typedef struct {
    u32 location, offset, format, width, height, pitch, remap;
    u32 cubemap;
    u32 depth;                            /* > 1: a volume (Texture3D), 0 otherwise */
    ID3D12Resource* tex;
    u64 content_hash;
    u64 sample_hash;                      /* texture_sample_hash when content_hash was taken */
    u32 changes;                          /* times the content was seen to change */
    u32 last_hash_frame;
    u64 last_use_serial;
    u32 job;                              /* rsx_hd.h: its picture has been asked for */
    u8  hd;                               /* tex is a picture of rsx_hd.h: 1 BC7, 2 BC5, 3 BC1, 4 BC3 */
    u32 pic;                              /* ... its number there + 1: shared with every other place that shows it */
} texcache_t;
typedef struct {
    u32 location, offset, format, width, height, pitch;
    ID3D12Resource* tex;
    u64 content_hash;
    u32 last_hash_frame;
} vtexcache_t;
typedef struct { u64 key; ID3D12PipelineState* pso; } psocache_t;
typedef struct {
    u64 hash;
    u32 source_length;
    char* source;
    ID3DBlob* blob;
} shader_blob_t;
typedef struct {
    shader_blob_t entries[MAX_SHADER_BLOBS];
    u32 count;
    u64 retained_source_bytes;
    u64 retained_blob_bytes;
} shader_blob_cache_t;
typedef struct {
    u32 magic;
    u32 version;
    u32 stage;
    u32 source_length;
    u32 blob_length;
    u32 reserved;
    u64 source_hash;
} shader_disk_cache_header;

typedef struct {
    int              enabled;    /* RSX_DRAW resolved                     */
    int              ready;      /* device + resources up                    */

    ID3D12Device*              dev;
    ID3D12CommandQueue*        queue;
    ID3D12CommandAllocator*    alloc;
    ID3D12GraphicsCommandList* list;
    /* The interfaces of dev/list that carry the depth bounds test
     * (ld_depth_bounds_init). Both NULL when LD_DEPTH_BOUNDS=0 or the adapter
     * has no such test; every user checks list1. */
    ID3D12Device2*              dev2;
    ID3D12GraphicsCommandList1* list1;
    ID3D12Fence*               fence;
    HANDLE                     fence_event;
    u64                        fence_value;

    IDXGISwapChain3*           swap;
    ID3D12Resource*            backbuf[LD_SWAP_BUFFERS];
    ID3D12DescriptorHeap*      rtv_heap;
    u32                        rtv_step;

    surface_t                  surfaces[MAX_SURFACES];
    u32                        n_surfaces;
    u64                        surface_write_serial;
    display_buffer_t           display_buffers[8];

    ID3D12DescriptorHeap*      dsv_heap;
    u32                        dsv_step;
    ID3D12Resource*            depth;
    int                        depth_cleared;
    zdepth_t                   zdepths[MAX_SURFACES];
    u32                        n_zdepths;

    ID3D12DescriptorHeap*      srv_cpu_heap;
    ID3D12DescriptorHeap*      srv_heap;
    u32                        srv_step, srv_ring_used;
    ID3D12Resource*            white_tex;
    texcache_t                 textures[MAX_TEXTURES];
    u32                        n_textures;
    vtexcache_t                vtex[MAX_VTEX];
    u32                        n_vtex;
    ID3D12Resource*            retired_textures[MAX_RETIRED_TEXTURES];
    u32                        n_retired_textures;
    ID3D12Resource*            upload;
    u8*                        upload_mapped;
    u32                        upload_used;

    /* Optional host-movie UI compositor. The guest keeps rendering captions
     * into its ordinary offscreen surface. Each guest flip reads back the
     * latest sparse overlay for blending over each 30 Hz host movie frame. */
    ID3D12Resource*            movie_upload;
    u8*                        movie_upload_mapped;
    ID3D12Resource*            movie_overlay_readback;
    u8*                        movie_overlay_rgba;
    u8*                        movie_overlay_mask;
    u32                        movie_overlay_pitch;
    int                        movie_overlay_valid;
    u64                        movie_overlay_frames;

    ID3D12DescriptorHeap*      smp_cpu_heap;
    ID3D12DescriptorHeap*      smp_heap;
    u32                        smp_step, smp_ring_used;
    u32                        smp_ring_slots[SMP_RING_TABLES][SMP_TABLE_SIZE];
    u64                        smp_keys[SMP_CACHE_SLOTS];
    u32                        n_samplers;

    ID3D12RootSignature*       rootsig_x;
    ID3D12RootSignature*       depth_snapshot_rootsig;
    ID3D12PipelineState*       depth_snapshot_pso;
    ID3D12RootSignature*       downsample_rootsig;
    ID3D12PipelineState*       downsample_pso[4];
    DXGI_FORMAT                downsample_fmt[4];
    psocache_t                 psos[MAX_PSOS];
    u32                        n_psos;
    shader_blob_cache_t        vs_blobs;
    shader_blob_cache_t        ps_blobs;

    ID3D12Resource*            cb;
    u8*                        cb_mapped;
    u32                        cb_used;

    /* Separate transient b1 arena for buffered fragment constants. It uses
     * the existing constant-buffer ring budget rather than changing any
     * texture or vertex upload-ring capacity. */
    ID3D12Resource*            ps_cb;
    u8*                        ps_cb_mapped;
    u32                        ps_cb_used;
    rsx_fp_constant_block      fp_constants;
    float                      fp_alpha_ref;
    char                       fp_constant_mode;

    ID3D12Resource*            vb;
    u8*                        vb_mapped;
    u32                        vb_used;
    ID3D12Resource*            ib;
    u32*                       ib_mapped;
    u32                        ib_used;

    u32                        width, height;
    rsx_live_guest_ptr_fn      guest_ptr;
    void*                      guest_user;

    rsx_dispatch               rsx;
    /*
     * Startup-selected Stage-1 isolation mode.  The hot draw path only reads
     * these bits; environment parsing is completed once in init.
     *
     * L = legacy
     * H = hoisted descriptor/base fetch
     * M = H + masked shader signature/input layout
     * C = M + compact payload/stride
     */
    u32                        vertex_features;
    char                       vertex_mode;
    char                       vertex_diag_dir[MAX_PATH];
} ld_state;

static ld_state g;

#define LD_VERTEX_HOIST_FETCH       (1u << 0)
#define LD_VERTEX_MASK_SIGNATURE    (1u << 1)
#define LD_VERTEX_COMPACT_PAYLOAD   (1u << 2)

static int ld_vertex_hoist_fetch(void)
{
    return (g.vertex_features & LD_VERTEX_HOIST_FETCH) != 0;
}

static int ld_vertex_mask_signature(void)
{
    return (g.vertex_features & LD_VERTEX_MASK_SIGNATURE) != 0;
}

static int ld_vertex_compact_payload(void)
{
    return (g.vertex_features & LD_VERTEX_COMPACT_PAYLOAD) != 0;
}

static const char* ld_vertex_mode_name(void)
{
    switch (g.vertex_mode) {
    case 'H': return "H-hoist";
    case 'M': return "M-mask";
    case 'C': return "C-compact";
    default:  return "L-legacy";
    }
}

static int ld_fp_constants_buffered(void)
{
    return g.fp_constant_mode == 'B';
}

static const char* ld_fp_constant_mode_name(void)
{
    return ld_fp_constants_buffered() ? "buffered" : "literal";
}

static int g_ld_dred_dumped = 0;
static u32 g_ld_frames = 0;
/* Bumped when what a later draw may have kept is no longer so (rsx_live_memo.h): */
static u32 g_ld_table_gen = 1;     /* surface, zeta and texture tables */
static u32 g_ld_view_gen = 1;      /* a descriptor in the CPU heap was rewritten */
static u32 g_ld_ring_epoch = 1;    /* a transient ring started over */
static u32 g_ld_list_epoch = 1;    /* the command list lost the draws' state */
static ID3D12InfoQueue* g_ld_info_queue = NULL;
static int g_ld_debug_layer_enabled = 0;

typedef struct {
    int valid;
    u64 key;
    u64 vp_hash;
    u32 vp_start, vp_instrs;
    u32 fp_location, fp_offset, fp_size, fp_control;
    u32 cube_mask, vtex_mask, txl_mask;
    u32 x32_mask;             /* units read as X32_FLOAT over an RGBA8 surface (ld_x32_units) */
    u32 input_mask, input_stride;
    u32 packed_offsets;
    u32 texel_units;          /* units addressed in texels: their sizes go behind the pixel constants */
    u16 texel_dim[16][2];
} ld_pso_metadata;

static ld_pso_metadata g_ld_current_pso;
static u64 g_ld_flip_requested = 0;
static u64 g_ld_flip_consumed = 0;
static u32 g_ld_last_requested_buffer = UINT32_MAX;
static u32 g_ld_last_consumed_buffer = UINT32_MAX;
static u32 g_ld_last_present_target = UINT32_MAX;
static u64 g_ld_last_dump_fingerprint = 0;
#if !defined(YZ_PERF_CLEAN)
static u32 g_ld_surface_generation = 0;
static u32 g_ld_surface_resource_serial = 0;
static u32 g_ld_guest_blit_generation = 0;
static u32 g_ld_present_copy_generation = 0;
static u64 g_ld_vertex_constant_ring_recycles = 0;
static u32 g_ld_frame_vertex_constant_ring_recycles = 0;
static u32 g_ld_fifo_get = 0;
static u32 g_ld_fifo_put = 0;
static volatile LONG g_ld_diag_post_movie_pending = 0;
static volatile LONG g_ld_diag_post_movie_presents = 0;

enum {
    LD_SURFACE_WRITE_NONE = 0,
    LD_SURFACE_WRITE_CREATE = 1,
    LD_SURFACE_WRITE_DRAW = 2,
    LD_SURFACE_WRITE_CLEAR = 3,
    LD_SURFACE_WRITE_COPY = 4,
    LD_SURFACE_WRITE_BLIT = 5,
    LD_SURFACE_WRITE_RESOLVE = 6,
    LD_SURFACE_WRITE_OTHER = 7
};

static void ld_surface_note_write(u32 target, u32 kind)
{
    if (target >= MAX_SURFACES)
        return;
    surface_t* surface = &g.surfaces[target];
    surface->last_write_serial = ++g.surface_write_serial;
    const u32 generation = ++g_ld_surface_generation;
    surface->swin_wgen++;
    surface->last_write_generation = generation;
    surface->last_write_kind = kind;
    switch (kind) {
    case LD_SURFACE_WRITE_CREATE:
        surface->last_create_generation = generation;
        break;
    case LD_SURFACE_WRITE_DRAW:
        surface->last_draw_generation = generation;
        break;
    case LD_SURFACE_WRITE_CLEAR:
        surface->last_clear_generation = generation;
        break;
    case LD_SURFACE_WRITE_COPY:
        surface->last_copy_generation = generation;
        break;
    case LD_SURFACE_WRITE_BLIT:
        surface->last_blit_generation = generation;
        break;
    case LD_SURFACE_WRITE_RESOLVE:
        surface->last_resolve_generation = generation;
        break;
    default:
        surface->last_other_generation = generation;
        break;
    }
}
#else
#define ld_surface_note_write(target, kind) \
    do { if ((target) < MAX_SURFACES) { \
        g.surfaces[(target)].last_write_serial = ++g.surface_write_serial; \
        g.surfaces[(target)].swin_wgen++; \
    } } while (0)
#endif

#define LD_LAYOUT_CACHE_CAP 256u
typedef struct {
    int valid;
    rsx_vertex_layout_plan plan;
} ld_layout_cache_entry;

static ld_layout_cache_entry g_ld_layout_cache[LD_LAYOUT_CACHE_CAP];
static u32 g_ld_layout_cache_count = 0;

static void ld_layout_plan_get(u32 mask, rsx_vertex_layout_plan* out)
{
    mask &= 0xFFFFu;
    for (u32 i = 0; i < g_ld_layout_cache_count; i++) {
        if (g_ld_layout_cache[i].valid &&
            g_ld_layout_cache[i].plan.mask == mask) {
            *out = g_ld_layout_cache[i].plan;
            return;
        }
    }
    rsx_vertex_layout_plan_init(out, mask);
    if (g_ld_layout_cache_count < LD_LAYOUT_CACHE_CAP) {
        ld_layout_cache_entry* entry =
            &g_ld_layout_cache[g_ld_layout_cache_count++];
        entry->valid = 1;
        entry->plan = *out;
    }
}

#define LD_RECENT_DRAW_CAP 128u
typedef struct {
    u64 serial;
    u64 pso_key;
    u64 descriptor_signature;
    u32 frame;
    u32 vp_start, vp_instrs;
    u32 fp_location, fp_offset, fp_size, fp_control;
    u32 cube_mask, vtex_mask, txl_mask, texture_mask;
    u32 primitive, vertices, target, zslot;
    u32 clip_x, clip_y, clip_w, clip_h;
    u32 srv_ring_used, sampler_ring_used, cb_used, vb_used;
} ld_recent_draw;

static ld_recent_draw g_ld_recent_draws[LD_RECENT_DRAW_CAP];
static u64 g_ld_recent_draw_total = 0;

/*
 * Isolated pre-cleanup benchmark measurement. Record only successful
 * swap-chain presents: one QPC call and fixed-ring stores, with no allocation,
 * configuration lookup, sorting, or logging in the presentation path.
 */
#define LD_PRESENT_RING_CAP 16384u
typedef struct {
    u64 present_id;
    u32 guest_frame;
    LONGLONG qpc;
    u64 process_kernel_100ns;
    u64 process_user_100ns;
    u64 present_thread_kernel_100ns;
    u64 present_thread_user_100ns;
    u32 present_thread_id;
} ld_present_sample;
static ld_present_sample g_ld_present_ring[LD_PRESENT_RING_CAP];
static u64 g_ld_present_total = 0;
static LONGLONG g_ld_qpc_frequency = 0;

/* LD_SLOWLOG=<ms>: where the RSX thread's time went in every frame (flip to
 * flip) longer than that. The parts overlap: a draw contains its fetch, its
 * pipeline and its textures; a texture its hash and its decode. */
enum { LD_T_DRAW, LD_T_FETCH, LD_T_PSO, LD_T_TEX, LD_T_HASH, LD_T_DECODE,
       LD_T_READ, LD_T_WROTE, LD_T_FLUSH, LD_T_XLATE, LD_T_DISK, LD_T_CREATE, LD_T_WAIT, LD_T_ALLOC, LD_T_N };
static const char* const s_ld_t_name[LD_T_N] =
    { "draws", "vertex fetch", "pipeline", "textures", "tex hash", "tex decode",
      "guest read", "guest write", "flush", "translate", "shader load", "create", "wait", "tex alloc" };
static struct { LONGLONG sum[LD_T_N], longest[LD_T_N], last; u32 n[LD_T_N];
                u64 refs, verts, decode_px; } s_ld_t;
static double s_ld_t_limit = -1.0;   /* 0 = off */
typedef struct { LONGLONG t0; int part; } ld_scope;
static ld_scope ld_scope_begin(int part)
{
    ld_scope k = { 0, part };
    if (s_ld_t_limit > 0.0) { LARGE_INTEGER t; QueryPerformanceCounter(&t); k.t0 = t.QuadPart; }
    return k;
}
static void ld_scope_end(ld_scope* k)
{
    if (!k->t0) return;
    LARGE_INTEGER t; QueryPerformanceCounter(&t);
    const LONGLONG d = t.QuadPart - k->t0;
    s_ld_t.sum[k->part] += d; s_ld_t.n[k->part]++;
    if (d > s_ld_t.longest[k->part]) s_ld_t.longest[k->part] = d;
}
#define LD_SCOPE(part) \
    __attribute__((cleanup(ld_scope_end))) ld_scope ld_scope_here = ld_scope_begin(part)
static void ld_slow_frame(u32 frame)
{
    if (s_ld_t_limit < 0.0) { const char* e = getenv("LD_SLOWLOG"); s_ld_t_limit = e ? atof(e) : 0.0; }
    if (s_ld_t_limit <= 0.0) return;
    LARGE_INTEGER t, f; QueryPerformanceCounter(&t); QueryPerformanceFrequency(&f);
    const double k = 1000.0 / (double)f.QuadPart, ms = (double)(t.QuadPart - s_ld_t.last) * k;
    static u32 every;
    /* one ordinary frame in 256 too, to compare with */
    if (s_ld_t.last && (ms > s_ld_t_limit || (++every & 255u) == 0)) {
        char line[1024]; int at = 0;
        for (int i = 0; i < LD_T_N; i++)
            at += snprintf(line + at, sizeof line - (size_t)at, " | %s %.1f/%u max %.1f", s_ld_t_name[i],
                           (double)s_ld_t.sum[i] * k, s_ld_t.n[i], (double)s_ld_t.longest[i] * k);
        fprintf(stderr, "[%s] frame %u %.1f ms%s | refs %llu verts %llu, decoded %.2f Mpx\n",
                ms > s_ld_t_limit ? "slow-frame" : "usual-frame", frame, ms, line,
                (unsigned long long)s_ld_t.refs, (unsigned long long)s_ld_t.verts,
                (double)s_ld_t.decode_px / 1e6);
    }
    memset(&s_ld_t, 0, sizeof s_ld_t);
    s_ld_t.last = t.QuadPart;
}
static int g_ld_present_dumped = 0;
static int g_ld_schedule_diag = 0;
#if defined(YZ_PPU_SAMPLE)
static HANDLE g_ld_present_thread_handle = NULL;
#endif

static void ld_present_measure_dump(void);
#if defined(YZ_PERF_PROFILE)
extern void spu_perf_window_begin(u32 guest_frame);
extern void spu_perf_window_dump(u32 guest_frame);
extern void spu_perf_frame_sample_record(u32 guest_frame);
extern void spu_perf_frame_sample_dump(u32 guest_start, u32 guest_end);
#endif
#if defined(YZ_PPU_SAMPLE)
extern void yz_ppu_perf_window_begin(u32 guest_frame);
extern void yz_ppu_perf_window_dump(u32 guest_frame);
#endif

static void ld_present_measure_init(void)
{
    LARGE_INTEGER frequency;
    memset(g_ld_present_ring, 0, sizeof(g_ld_present_ring));
    g_ld_present_total = 0;
    g_ld_present_dumped = 0;
    g_ld_schedule_diag = getenv("RSX_SCHEDULE_DIAG") != NULL;
    if (QueryPerformanceFrequency(&frequency))
        g_ld_qpc_frequency = frequency.QuadPart;
    else
        g_ld_qpc_frequency = 0;
}

static void ld_present_measure_record(u32 guest_frame)
{
#if defined(YZ_PPU_SAMPLE)
    if (!g_ld_present_thread_handle) {
        HANDLE duplicate = NULL;
        if (DuplicateHandle(GetCurrentProcess(), GetCurrentThread(),
                            GetCurrentProcess(), &duplicate, 0, FALSE,
                            DUPLICATE_SAME_ACCESS)) {
            HANDLE previous = (HANDLE)InterlockedCompareExchangePointer(
                (PVOID volatile*)&g_ld_present_thread_handle, duplicate, NULL);
            if (previous)
                CloseHandle(duplicate);
        }
    }
#endif
    LARGE_INTEGER now;
    if (!QueryPerformanceCounter(&now))
        return;
    const u64 present_id = g_ld_present_total + 1u;
    ld_present_sample* sample =
        &g_ld_present_ring[(present_id - 1u) & (LD_PRESENT_RING_CAP - 1u)];
    sample->present_id = present_id;
    sample->guest_frame = guest_frame;
    sample->qpc = now.QuadPart;
    if (g_ld_schedule_diag) {
        FILETIME creation = {0}, exit = {0}, kernel = {0}, user = {0};
        ULARGE_INTEGER value;
        if (GetProcessTimes(GetCurrentProcess(), &creation, &exit,
                            &kernel, &user)) {
            value.LowPart = kernel.dwLowDateTime;
            value.HighPart = kernel.dwHighDateTime;
            sample->process_kernel_100ns = value.QuadPart;
            value.LowPart = user.dwLowDateTime;
            value.HighPart = user.dwHighDateTime;
            sample->process_user_100ns = value.QuadPart;
        }
        if (GetThreadTimes(GetCurrentThread(), &creation, &exit,
                           &kernel, &user)) {
            value.LowPart = kernel.dwLowDateTime;
            value.HighPart = kernel.dwHighDateTime;
            sample->present_thread_kernel_100ns = value.QuadPart;
            value.LowPart = user.dwLowDateTime;
            value.HighPart = user.dwHighDateTime;
            sample->present_thread_user_100ns = value.QuadPart;
        }
        sample->present_thread_id = GetCurrentThreadId();
    }
    g_ld_present_total = present_id;
#if defined(YZ_PPU_SAMPLE)
    {
        static int sample_present = -1;
        static u32 sample_start = 1578u;
        static u32 sample_end = 2178u;
        if (sample_present < 0) {
            sample_present =
                getenv("PPU_SAMPLE_RUN") != NULL &&
                getenv("PPU_SAMPLE_PRESENT") != NULL;
            const char* start_text = getenv("PPU_SAMPLE_START");
            const char* frames_text = getenv("PPU_SAMPLE_FRAMES");
            if (start_text) {
                const unsigned long parsed = strtoul(start_text, NULL, 0);
                if (parsed <= UINT32_MAX)
                    sample_start = (u32)parsed;
            }
            if (frames_text) {
                unsigned long parsed = strtoul(frames_text, NULL, 0);
                if (parsed < 4u) parsed = 4u;
                if (parsed > 600u) parsed = 600u;
                sample_end = sample_start + (u32)parsed;
            }
        }
        const int game_present = guest_frame == g_ld_frames + 1u;
#if defined(YZ_PERF_PROFILE)
        if (sample_present && game_present &&
            guest_frame >= sample_start && guest_frame <= sample_end)
            spu_perf_frame_sample_record(guest_frame);
#endif
        if (sample_present && game_present && guest_frame == sample_start)
            yz_ppu_perf_window_begin(guest_frame);
        else if (sample_present && game_present && guest_frame == sample_end) {
            yz_ppu_perf_window_dump(guest_frame);
#if defined(YZ_PERF_PROFILE)
            spu_perf_frame_sample_dump(sample_start, sample_end);
#endif
        }
    }
#endif
#if defined(YZ_PERF_PROFILE)
    if (guest_frame == 1578u)
        spu_perf_window_begin(guest_frame);
    else if (guest_frame == 1582u)
        spu_perf_window_dump(guest_frame);
#endif
    /*
     * The controlled A010 benchmark ends at guest frame 2293.  Flush the
     * already-recorded fixed ring exactly at that endpoint so an unrelated
     * host-window teardown cannot truncate the authoritative raw samples.
     * This is outside the measured timestamp operation and runs once.
     */
    if (guest_frame == 2293u)
        ld_present_measure_dump();
}

static void ld_present_measure_dump(void)
{
    if (g_ld_present_dumped || g_ld_present_total == 0 ||
        g_ld_qpc_frequency <= 0)
        return;
    g_ld_present_dumped = 1;

    char path[256];
    snprintf(path, sizeof(path), "scratch\\present_qpc_%lu.csv",
             (unsigned long)GetCurrentProcessId());
    FILE* f = fopen(path, "wb");
    if (!f)
        return;

    fprintf(f, "# qpc_frequency=%lld\n", g_ld_qpc_frequency);
    if (g_ld_schedule_diag) {
        fprintf(f, "present_id,guest_frame,qpc,process_kernel_100ns,"
                   "process_user_100ns,present_thread_kernel_100ns,"
                   "present_thread_user_100ns,present_thread_id\n");
    } else {
        fprintf(f, "present_id,guest_frame,qpc\n");
    }
    const u64 first =
        g_ld_present_total > LD_PRESENT_RING_CAP
            ? g_ld_present_total - LD_PRESENT_RING_CAP + 1u : 1u;
    for (u64 present_id = first; present_id <= g_ld_present_total;
         ++present_id) {
        const ld_present_sample* sample =
            &g_ld_present_ring[(present_id - 1u) &
                               (LD_PRESENT_RING_CAP - 1u)];
        if (sample->present_id == present_id) {
            if (g_ld_schedule_diag) {
                fprintf(f, "%llu,%u,%lld,%llu,%llu,%llu,%llu,%u\n",
                        (unsigned long long)sample->present_id,
                        sample->guest_frame, sample->qpc,
                        (unsigned long long)sample->process_kernel_100ns,
                        (unsigned long long)sample->process_user_100ns,
                        (unsigned long long)sample->present_thread_kernel_100ns,
                        (unsigned long long)sample->present_thread_user_100ns,
                        sample->present_thread_id);
            } else {
                fprintf(f, "%llu,%u,%lld\n",
                        (unsigned long long)sample->present_id,
                        sample->guest_frame, sample->qpc);
            }
        }
    }
    fclose(f);
    fprintf(stderr,
            "[present-qpc] preserved %llu successful presents at %lld Hz in %s\n",
            (unsigned long long)(g_ld_present_total - first + 1u),
            g_ld_qpc_frequency, path);
}

static u64 g_ld_texture_cache_full = 0;
static u64 g_ld_texture_use_serial = 0;

static const char* ld_d3d_severity_name(D3D12_MESSAGE_SEVERITY severity)
{
    switch (severity) {
        case D3D12_MESSAGE_SEVERITY_CORRUPTION: return "corruption";
        case D3D12_MESSAGE_SEVERITY_ERROR: return "error";
        case D3D12_MESSAGE_SEVERITY_WARNING: return "warning";
        case D3D12_MESSAGE_SEVERITY_INFO: return "info";
        default: return "message";
    }
}

static void ld_drain_info_queue(const char* where)
{
    if (!g_ld_info_queue) return;
    const u64 count =
        g_ld_info_queue->lpVtbl->GetNumStoredMessages(g_ld_info_queue);
    for (u64 i = 0; i < count; i++) {
        SIZE_T bytes = 0;
        if (FAILED(g_ld_info_queue->lpVtbl->GetMessage(
                g_ld_info_queue, i, NULL, &bytes)) ||
            !bytes || bytes > 1024u * 1024u)
            continue;
        D3D12_MESSAGE* message = (D3D12_MESSAGE*)malloc(bytes);
        if (!message) break;
        if (SUCCEEDED(g_ld_info_queue->lpVtbl->GetMessage(
                g_ld_info_queue, i, message, &bytes))) {
            fprintf(stderr,
                    "[d3d-debug] where=%s frame=%u severity=%s id=%u %s\n",
                    where, g_ld_frames,
                    ld_d3d_severity_name(message->Severity),
                    (unsigned)message->ID,
                    message->pDescription
                        ? message->pDescription : "<no description>");
        }
        free(message);
    }
    if (count)
        g_ld_info_queue->lpVtbl->ClearStoredMessages(g_ld_info_queue);
}

static void ld_dump_recent_draws(void)
{
    const u64 first =
        g_ld_recent_draw_total > LD_RECENT_DRAW_CAP
            ? g_ld_recent_draw_total - LD_RECENT_DRAW_CAP + 1u : 1u;
    fprintf(stderr,
            "[draw-history] total=%llu retained=%llu..%llu\n",
            (unsigned long long)g_ld_recent_draw_total,
            (unsigned long long)first,
            (unsigned long long)g_ld_recent_draw_total);
    for (u64 serial = first; serial <= g_ld_recent_draw_total; serial++) {
        const ld_recent_draw* draw =
            &g_ld_recent_draws[(serial - 1u) & (LD_RECENT_DRAW_CAP - 1u)];
        if (draw->serial != serial) continue;
        fprintf(stderr,
                "[draw-history] serial=%llu frame=%u key=%016llX "
                "vp=%u+%u fp=%u:0x%X+%u ctrl=0x%X "
                "mask{tex=%04X cube=%04X vtex=%04X txl=%04X} "
                "prim=%u verts=%u target=%u z=%u "
                "clip=%u,%u %ux%u desc=%016llX "
                "ring{srv=%u smp=%u cb=%u vb=%u}\n",
                (unsigned long long)draw->serial, draw->frame,
                (unsigned long long)draw->pso_key,
                draw->vp_start, draw->vp_instrs,
                draw->fp_location, draw->fp_offset, draw->fp_size,
                draw->fp_control, draw->texture_mask, draw->cube_mask,
                draw->vtex_mask, draw->txl_mask, draw->primitive,
                draw->vertices, draw->target, draw->zslot,
                draw->clip_x, draw->clip_y, draw->clip_w, draw->clip_h,
                (unsigned long long)draw->descriptor_signature,
                draw->srv_ring_used, draw->sampler_ring_used,
                draw->cb_used, draw->vb_used);
    }
}

static const char* ld_dred_op_name(D3D12_AUTO_BREADCRUMB_OP op)
{
    switch (op) {
        case D3D12_AUTO_BREADCRUMB_OP_DRAWINSTANCED: return "DrawInstanced";
        case D3D12_AUTO_BREADCRUMB_OP_COPYBUFFERREGION: return "CopyBufferRegion";
        case D3D12_AUTO_BREADCRUMB_OP_COPYTEXTUREREGION: return "CopyTextureRegion";
        case D3D12_AUTO_BREADCRUMB_OP_COPYRESOURCE: return "CopyResource";
        case D3D12_AUTO_BREADCRUMB_OP_CLEARRENDERTARGETVIEW: return "ClearRTV";
        case D3D12_AUTO_BREADCRUMB_OP_CLEARDEPTHSTENCILVIEW: return "ClearDSV";
        case D3D12_AUTO_BREADCRUMB_OP_RESOURCEBARRIER: return "ResourceBarrier";
        case D3D12_AUTO_BREADCRUMB_OP_PRESENT: return "Present";
        case D3D12_AUTO_BREADCRUMB_OP_BEGINSUBMISSION: return "BeginSubmission";
        case D3D12_AUTO_BREADCRUMB_OP_ENDSUBMISSION: return "EndSubmission";
        default: return "other";
    }
}

static void ld_enable_dred(void)
{
    ID3D12DeviceRemovedExtendedDataSettings* settings = NULL;
    const HRESULT hr = D3D12GetDebugInterface(
        &IID_ID3D12DeviceRemovedExtendedDataSettings, (void**)&settings);
    if (FAILED(hr) || !settings) {
        fprintf(stderr, "[dred] settings unavailable hr=0x%08lX\n",
                (unsigned long)hr);
        return;
    }
    settings->lpVtbl->SetAutoBreadcrumbsEnablement(
        settings, D3D12_DRED_ENABLEMENT_FORCED_ON);
    settings->lpVtbl->SetPageFaultEnablement(
        settings, D3D12_DRED_ENABLEMENT_FORCED_ON);
    settings->lpVtbl->Release(settings);
    fprintf(stderr, "[dred] auto-breadcrumbs and page-fault tracking enabled\n");
}

static void ld_enable_debug_layer(void)
{
    if (!getenv("RSX_D3D_DEBUG")) return;
    ID3D12Debug* debug = NULL;
    const HRESULT hr = D3D12GetDebugInterface(
        &IID_ID3D12Debug, (void**)&debug);
    if (FAILED(hr) || !debug) {
        fprintf(stderr,
                "[d3d-debug] validation layer unavailable hr=0x%08lX\n",
                (unsigned long)hr);
        return;
    }
    debug->lpVtbl->EnableDebugLayer(debug);
    debug->lpVtbl->Release(debug);
    g_ld_debug_layer_enabled = 1;
    fprintf(stderr, "[d3d-debug] validation layer enabled\n");
}

static void ld_open_info_queue(void)
{
    if (!g_ld_debug_layer_enabled || !g.dev) return;
    const HRESULT hr = g.dev->lpVtbl->QueryInterface(
        g.dev, &IID_ID3D12InfoQueue, (void**)&g_ld_info_queue);
    if (FAILED(hr) || !g_ld_info_queue) {
        fprintf(stderr,
                "[d3d-debug] info queue unavailable hr=0x%08lX\n",
                (unsigned long)hr);
        return;
    }
    D3D12_MESSAGE_SEVERITY severities[] = {
        D3D12_MESSAGE_SEVERITY_CORRUPTION,
        D3D12_MESSAGE_SEVERITY_ERROR,
        D3D12_MESSAGE_SEVERITY_WARNING
    };
    D3D12_INFO_QUEUE_FILTER filter = {0};
    filter.AllowList.NumSeverities =
        (UINT)(sizeof(severities) / sizeof(severities[0]));
    filter.AllowList.pSeverityList = severities;
    g_ld_info_queue->lpVtbl->AddStorageFilterEntries(
        g_ld_info_queue, &filter);
    g_ld_info_queue->lpVtbl->SetMessageCountLimit(
        g_ld_info_queue, 65536u);
    fprintf(stderr,
            "[d3d-debug] info queue attached (warning/error/corruption)\n");
}

static void ld_dump_dred(const char* where, HRESULT trigger_hr)
{
    if (g_ld_dred_dumped++ || !g.dev) return;
    ld_drain_info_queue(where);
    ld_dump_recent_draws();
    const HRESULT removed = g.dev->lpVtbl->GetDeviceRemovedReason(g.dev);
    fprintf(stderr,
            "[dred] trigger=%s hr=0x%08lX removed=0x%08lX frame=%u "
            "surfaces=%u zetas=%u textures=%u psos=%u\n",
            where, (unsigned long)trigger_hr, (unsigned long)removed,
            g_ld_frames, g.n_surfaces, g.n_zdepths, g.n_textures, g.n_psos);

    ID3D12DeviceRemovedExtendedData1* dred = NULL;
    HRESULT hr = g.dev->lpVtbl->QueryInterface(
        g.dev, &IID_ID3D12DeviceRemovedExtendedData1, (void**)&dred);
    if (FAILED(hr) || !dred) {
        fprintf(stderr, "[dred] query failed hr=0x%08lX\n",
                (unsigned long)hr);
        return;
    }

    D3D12_DRED_AUTO_BREADCRUMBS_OUTPUT1 breadcrumbs = {0};
    hr = dred->lpVtbl->GetAutoBreadcrumbsOutput1(dred, &breadcrumbs);
    fprintf(stderr, "[dred] breadcrumbs hr=0x%08lX\n", (unsigned long)hr);
    if (SUCCEEDED(hr)) {
        const D3D12_AUTO_BREADCRUMB_NODE1* node =
            breadcrumbs.pHeadAutoBreadcrumbNode;
        for (u32 node_index = 0; node && node_index < 16;
             node = node->pNext, node_index++) {
            const u32 last = node->pLastBreadcrumbValue
                ? *node->pLastBreadcrumbValue : 0;
            fprintf(stderr,
                    "[dred] node=%u list=%s queue=%s count=%u last=%u\n",
                    node_index,
                    node->pCommandListDebugNameA
                        ? node->pCommandListDebugNameA : "<unnamed>",
                    node->pCommandQueueDebugNameA
                        ? node->pCommandQueueDebugNameA : "<unnamed>",
                    node->BreadcrumbCount, last);
            if (!node->pCommandHistory || !node->BreadcrumbCount) continue;
            const u32 first = last > 8 ? last - 8 : 0;
            u32 end = last + 8;
            if (end >= node->BreadcrumbCount)
                end = node->BreadcrumbCount - 1;
            for (u32 i = first; i <= end; i++) {
                const D3D12_AUTO_BREADCRUMB_OP op = node->pCommandHistory[i];
                fprintf(stderr,
                        "[dred]   op[%u]%s=%u(%s)\n",
                        i, i == last ? "*" : "",
                        (unsigned)op, ld_dred_op_name(op));
            }
        }
    }

    D3D12_DRED_PAGE_FAULT_OUTPUT1 fault = {0};
    hr = dred->lpVtbl->GetPageFaultAllocationOutput1(dred, &fault);
    fprintf(stderr,
            "[dred] page-fault hr=0x%08lX va=0x%016llX\n",
            (unsigned long)hr,
            (unsigned long long)fault.PageFaultVA);
    if (SUCCEEDED(hr)) {
        const D3D12_DRED_ALLOCATION_NODE1* lists[2] = {
            fault.pHeadExistingAllocationNode,
            fault.pHeadRecentFreedAllocationNode
        };
        const char* labels[2] = {"existing", "recent-freed"};
        for (u32 list = 0; list < 2; list++) {
            const D3D12_DRED_ALLOCATION_NODE1* allocation = lists[list];
            for (u32 i = 0; allocation && i < 16;
                 allocation = allocation->pNext, i++) {
                fprintf(stderr,
                        "[dred] %s[%u] type=%u name=%s object=%p\n",
                        labels[list], i, (unsigned)allocation->AllocationType,
                        allocation->ObjectNameA
                            ? allocation->ObjectNameA : "<unnamed>",
                        (const void*)allocation->pObject);
            }
        }
    }
    dred->lpVtbl->Release(dred);
    fflush(stderr);
}
static u64 g_ld_texture_cache_evictions = 0;
static u64 g_ld_texture_decode_fail = 0;
static u64 g_ld_zdepth_srv_binds = 0;
static u64 g_ld_zdepth_srv_reject_no_write = 0;
static u64 g_ld_vtex_binds = 0;
static u64 g_ld_vtex_uploads = 0;
static u64 g_ld_vtex_refreshes = 0;
static u64 g_ld_vtex_unsupported = 0;
static u64 g_ld_vtex_enabled = 0;
static u64 g_ld_vtex_missing_for_txl = 0;
static u64 g_ld_divider_fetches = 0;
static char g_ld_shader_disk_dir[MAX_PATH];
static int g_ld_shader_disk_ready = -1;
static u64 g_ld_shader_disk_hits[2] = {0, 0};
static u64 g_ld_shader_disk_misses[2] = {0, 0};
static u64 g_ld_shader_disk_writes[2] = {0, 0};
static u64 g_ld_shader_disk_rejects = 0;

/*
 * Profile-lane-only renderer accounting.  These counters deliberately live
 * outside ld_state so the clean benchmark lane keeps the exact same state
 * layout and hot path.  Emit only slow/interesting frames plus a sparse
 * heartbeat; the orphanage window is therefore visible without turning the
 * log itself into a benchmark cost.
 */
typedef enum {
    LD_FLUSH_PRESENT = 0,
    LD_FLUSH_GUEST_REFERENCE,
    LD_FLUSH_VERTEX_RING,
    LD_FLUSH_VERTEX_CONSTANT_RING,
    LD_FLUSH_RETIRE_QUEUE,
    LD_FLUSH_MOVIE,
    LD_FLUSH_MOVIE_PRESENT,
    LD_FLUSH_READBACK,
    LD_FLUSH_PIXEL_CONSTANT_RING,
    LD_FLUSH_DESCRIPTOR_RING,
    LD_FLUSH_SHUTDOWN,
    LD_FLUSH_REASON_COUNT
} ld_flush_reason;

#if defined(YZ_PERF_PROFILE)
typedef enum {
    LD_REJECT_WORLD = 0,
    LD_REJECT_CHARACTER,
    LD_REJECT_UI,
    LD_REJECT_OTHER,
    LD_REJECT_CLASS_COUNT
} ld_reject_class;

typedef struct {
    u64 pso_lookups;
    u64 pso_hits;
    u64 pso_misses;
    u64 pso_probes;
    u64 pso_full;
    u64 vs_blob_lookups;
    u64 vs_blob_hits;
    u64 vs_blob_misses;
    u64 vs_blob_inserts;
    u64 vs_blob_full_rejects;
    u64 ps_blob_lookups;
    u64 ps_blob_hits;
    u64 ps_blob_misses;
    u64 ps_blob_inserts;
    u64 ps_blob_full_rejects;
    u64 vs_compile_calls;
    u64 ps_compile_calls;
    u64 vs_unique;
    u64 ps_unique;
    u64 vs_post_boundary_distinct;
    u64 vs_post_boundary_repeats;
    u64 ps_post_boundary_distinct;
    u64 ps_post_boundary_repeats;
    u64 create_pso_calls;
    u64 decompile_qpc;
    u64 vs_blob_lookup_qpc;
    u64 ps_blob_lookup_qpc;
    u64 vs_compile_qpc;
    u64 ps_compile_qpc;
    u64 create_pso_qpc;
    u64 flush_qpc;
    u64 fence_wait_qpc;
    u64 flush_reason[LD_FLUSH_REASON_COUNT];
    u64 flush_reason_qpc[LD_FLUSH_REASON_COUNT];
    u64 fence_reason_qpc[LD_FLUSH_REASON_COUNT];
    u64 input_vertices;
    u64 expanded_vertices;
    u64 used_attribute_draws;
    u64 used_attribute_sum;
    u64 legacy_vertex_upload_bytes;
    u64 vertex_upload_bytes;
    u64 vertex_fetch_pack_qpc;
    u64 sink_end_qpc;
    u64 texture_upload_bytes;
    u64 texture_decode_calls;
    u64 texture_decode_qpc;
    u64 ps_constant_allocations;
    u64 ps_constant_upload_bytes;
    u64 ps_constant_upload_qpc;
    u64 ps_constant_capacity_failures;
} ld_profile_counts;

typedef struct {
    ld_profile_counts total;
    ld_profile_counts previous;
    u64 vs_hashes[MAX_SHADER_BLOBS];
    u64 ps_hashes[MAX_SHADER_BLOBS];
    u64 ps_raw_exact_hashes[LD_VARIANT_SET_CAPACITY];
    u64 ps_raw_constant_hashes[LD_VARIANT_SET_CAPACITY];
    u64 ps_exact_source_hashes[LD_VARIANT_SET_CAPACITY];
    u64 ps_constant_specialized_hashes[LD_VARIANT_SET_CAPACITY];
    u64 ps_canonical_hashes[LD_VARIANT_SET_CAPACITY];
    u32 n_ps_raw_exact_hashes;
    u32 n_ps_raw_constant_hashes;
    u32 n_vs_hashes;
    u32 n_ps_hashes;
    u32 n_ps_exact_source_hashes;
    u32 n_ps_constant_specialized_hashes;
    u32 n_ps_canonical_hashes;
    u64 ps_variant_tracking_overflow;
    u32 frame_upload_high;
    u32 frame_vb_high;
    u32 frame_retired_high;
    u32 total_upload_high;
    u32 total_vb_high;
    u32 total_retired_high;
    u32 frame_used_attribute_max;
    u32 total_used_attribute_max;
    u64 measured_frames;
    u64 compile_free_frames;
    double total_frame_ms;
    double compile_free_frame_ms;
    u64 previous_packets;
    u64 previous_groups;
    u64 previous_executed;
    u64 previous_evictions;
    u64 previous_refreshes;
    LONGLONG previous_present_qpc;
    LONGLONG qpc_frequency;
    IDXGIAdapter3* adapter;
    u64 rejected_pso_keys[MAX_REJECTED_PSO_KEYS];
    u8 rejected_pso_class_masks[MAX_REJECTED_PSO_KEYS];
    u32 n_rejected_pso_keys;
    u64 rejected_pso_requests[LD_REJECT_CLASS_COUNT];
    u32 rejected_pso_unique[LD_REJECT_CLASS_COUNT];
    u32 first_pso_full_frame;
} ld_profile_state;

static ld_profile_state g_ld_profile;

static LONGLONG ld_profile_qpc(void)
{
    LARGE_INTEGER value;
    QueryPerformanceCounter(&value);
    return value.QuadPart;
}

static void ld_profile_note_ring_highwater(void)
{
    if (g.upload_used > g_ld_profile.frame_upload_high)
        g_ld_profile.frame_upload_high = g.upload_used;
    if (g.upload_used > g_ld_profile.total_upload_high)
        g_ld_profile.total_upload_high = g.upload_used;
    if (g.vb_used > g_ld_profile.frame_vb_high)
        g_ld_profile.frame_vb_high = g.vb_used;
    if (g.vb_used > g_ld_profile.total_vb_high)
        g_ld_profile.total_vb_high = g.vb_used;
    if (g.n_retired_textures > g_ld_profile.frame_retired_high)
        g_ld_profile.frame_retired_high = g.n_retired_textures;
    if (g.n_retired_textures > g_ld_profile.total_retired_high)
        g_ld_profile.total_retired_high = g.n_retired_textures;
}
#else
static void ld_profile_note_ring_highwater(void) {}
#endif

static volatile LONG g_ld_a010_probe_active = 0;
static u32 g_ld_a010_probe_start_frame = 0;
static u32 g_ld_a010_probe_sample = 0;
static u64 g_ld_a010_probe_touched = 0;
static volatile LONG g_ld_a010_camera_ready = 0;
static volatile LONG g_ld_a010_world_ready = 0;
static u32 g_ld_a010_camera_bits[16];

static void ld_movement_camera_snapshot(LONG phase)
{
    fprintf(stderr,
            "[movement-frontier-rsx] phase=%ld frame=%u root=%ld "
            "reference_active=%ld camera_ready=%ld\n",
            phase, g_ld_frames,
            LD_READ_FLAG(g_yz_a010_root_active),
            LD_READ_FLAG(g_yz_a010_reference_camera_active),
            LD_READ_FLAG(g_ld_a010_camera_ready));
    for (u32 row = 0; row < 4u; ++row) {
        fprintf(stderr,
                "[movement-frontier-rsx-camera] phase=%ld row=%u "
                "constant=%08X/%08X/%08X/%08X "
                "fallback=%08X/%08X/%08X/%08X\n",
                phase, row,
                g.rsx.constants[108u + row][0],
                g.rsx.constants[108u + row][1],
                g.rsx.constants[108u + row][2],
                g.rsx.constants[108u + row][3],
                g_ld_a010_camera_bits[row * 4u + 0u],
                g_ld_a010_camera_bits[row * 4u + 1u],
                g_ld_a010_camera_bits[row * 4u + 2u],
                g_ld_a010_camera_bits[row * 4u + 3u]);
    }
    fflush(stderr);
}
/* Host movie presentation and the FIFO consumer live on different threads but
 * share one D3D12 command list. Normal gameplay remains single-producer and
 * bypasses this lock; the active-reader handshake closes the movie-mode
 * transition race without putting every ordinary RSX method behind an SRW
 * lock. Host-frame priority prevents a flood of guest caption commands from
 * starving Present when the window is backgrounded. */
static SRWLOCK g_ld_access_lock = SRWLOCK_INIT;
static volatile LONG g_ld_guest_active = 0;
static volatile LONG g_ld_host_waiting = 0;

static const u8* guest_ptr(u32 location, u32 offset, u32 min_bytes)
{
    if (!g.guest_ptr) return NULL;
    return g.guest_ptr(g.guest_user, location, offset, min_bytes);
}
static u64 fnv1a(const void* data, u32 n, u64 h);
static u64 ld_dump_surface_ppm(const char* path, const surface_t* surface);
static u64 live_legacy_pso_key(void);
static void ld_vertex_diag_emit(const char* reason, int dump_surface);

/* ---------------------------------------------------------------------------
 * enable gate
 * -----------------------------------------------------------------------*/
int rsx_live_draw_enabled(void)
{
    static int cached = -1;
    if (cached < 0) {
        /* Opt-in in this tree. Upstream (caner's Yakuza fork) defaults this ON
         * because that runner has no other renderer; here rsx_d3d12_backend.c
         * is still the default for every other title, so the live engine has
         * to be asked for. (The YZ_RSX_DRAW alias his scripts used went with
         * the title-hack drain; RSX_LIVE_DRAW is the one spelling.) */
        const char* e = getenv("RSX_LIVE_DRAW");
        cached = (e && e[0] != '0') ? 1 : 0;
    }
    return cached;
}

/* ---------------------------------------------------------------------------
 * B1 render/sampler state decode (identical facts to replay_main.c)
 * -----------------------------------------------------------------------*/
#define M_BLEND_ENABLE       0x0310
#define M_ALPHA_TEST_ENABLE  0x0304
#define M_ALPHA_FUNC         0x0308
#define M_ALPHA_REF          0x030C
#define M_BLEND_SFACTOR      0x0314
#define M_BLEND_DFACTOR      0x0318
#define M_BLEND_EQUATION     0x0320
#define M_BLEND_COLOR        0x031C
#define M_BLEND_COLOR2       0x037C
#define M_POLY_OFFSET_FILL   0x0A68
#define M_POLY_OFFSET_FACTOR 0x0A78   /* float: times the slope */
#define M_POLY_OFFSET_BIAS   0x0A7C   /* float: in units of the depth format */
#define M_DEPTH_FUNC         0x0A6C
#define M_DEPTH_WRITE        0x0A70
#define M_DEPTH_TEST_ENABLE  0x0A74
#define M_DEPTH_BOUNDS_TEST_ENABLE 0x0380
#define M_DEPTH_BOUNDS_MIN   0x0384   /* float */
#define M_DEPTH_BOUNDS_MAX   0x0388   /* float */
#define M_CULL_FACE          0x1830
#define M_FRONT_FACE         0x1834
#define M_CULL_FACE_ENABLE   0x183C
#define M_COLOR_MASK         0x0324
/* Stencil + scissor (raw NV4097 offsets, same convention as above; RPCS3
 * gcm_enums.h consulted as a read-only numbering oracle). */
#define M_STENCIL_TEST_ENABLE 0x0328
#define M_STENCIL_MASK        0x032C
#define M_STENCIL_FUNC        0x0330
#define M_STENCIL_FUNC_REF    0x0334
#define M_STENCIL_FUNC_MASK   0x0338
#define M_STENCIL_OP_FAIL     0x033C
#define M_STENCIL_OP_ZFAIL    0x0340
#define M_STENCIL_OP_ZPASS    0x0344
#define M_TWO_SIDED_STENCIL   0x0348
#define M_BACK_STENCIL_FUNC   0x0350
#define M_BACK_STENCIL_OP_FAIL  0x035C
#define M_BACK_STENCIL_OP_ZFAIL 0x0360
#define M_BACK_STENCIL_OP_ZPASS 0x0364
#define M_SCISSOR_HORIZONTAL  0x08C0
#define M_SCISSOR_VERTICAL    0x08C4
#define M_ZSTENCIL_CLEAR      0x1D8C

static D3D12_COMPARISON_FUNC gcm_cmp(u32 f)
{
    switch (f) {
    case 0x0200: return D3D12_COMPARISON_FUNC_NEVER;
    case 0x0201: return D3D12_COMPARISON_FUNC_LESS;
    case 0x0202: return D3D12_COMPARISON_FUNC_EQUAL;
    case 0x0203: return D3D12_COMPARISON_FUNC_LESS_EQUAL;
    case 0x0204: return D3D12_COMPARISON_FUNC_GREATER;
    case 0x0205: return D3D12_COMPARISON_FUNC_NOT_EQUAL;
    case 0x0206: return D3D12_COMPARISON_FUNC_GREATER_EQUAL;
    default:     return D3D12_COMPARISON_FUNC_ALWAYS;
    }
}
static D3D12_BLEND gcm_blend_factor(u32 f, int alpha)
{
    switch (f) {
    case 0x0000: return D3D12_BLEND_ZERO;
    case 0x0001: return D3D12_BLEND_ONE;
    case 0x0300: return alpha ? D3D12_BLEND_SRC_ALPHA : D3D12_BLEND_SRC_COLOR;
    case 0x0301: return alpha ? D3D12_BLEND_INV_SRC_ALPHA : D3D12_BLEND_INV_SRC_COLOR;
    case 0x0302: return D3D12_BLEND_SRC_ALPHA;
    case 0x0303: return D3D12_BLEND_INV_SRC_ALPHA;
    case 0x0304: return D3D12_BLEND_DEST_ALPHA;
    case 0x0305: return D3D12_BLEND_INV_DEST_ALPHA;
    case 0x0306: return alpha ? D3D12_BLEND_DEST_ALPHA : D3D12_BLEND_DEST_COLOR;
    case 0x0307: return alpha ? D3D12_BLEND_INV_DEST_ALPHA : D3D12_BLEND_INV_DEST_COLOR;
    case 0x0308: return D3D12_BLEND_SRC_ALPHA_SAT;
    case 0x8001: return D3D12_BLEND_BLEND_FACTOR;
    case 0x8002: return D3D12_BLEND_INV_BLEND_FACTOR;
    case 0x8003: return D3D12_BLEND_BLEND_FACTOR;
    case 0x8004: return D3D12_BLEND_INV_BLEND_FACTOR;
    default:     return D3D12_BLEND_ONE;
    }
}
static D3D12_BLEND_OP gcm_blend_op(u32 e)
{
    switch (e) {
    case 0x8007: return D3D12_BLEND_OP_MIN;
    case 0x8008: return D3D12_BLEND_OP_MAX;
    case 0x800A: return D3D12_BLEND_OP_SUBTRACT;
    case 0x800B: return D3D12_BLEND_OP_REV_SUBTRACT;
    default:     return D3D12_BLEND_OP_ADD;
    }
}

/* SURFACE_COLOR_TARGET selector -> number of colour targets written, A first.
 * 0 (none) and 0x02 (B alone) still bind one target: which one, and whether
 * it receives colour, is ld_ct_select's business. Anything unknown draws to A
 * only, as before. */
static u32 ld_rt_count(u32 sel)
{
    switch (sel) {
    case 0x13: return 2;
    case 0x17: return 3;
    case 0x1F: return 4;
    default:   return 1;
    }
}

/* LD_CT_SELECT (default on; 0 = every selector draws colour to A, as before).
 *
 * Twisted Metal's depth pre-pass and shadow passes set SURFACE_COLOR_TARGET to
 * 0 (no colour target) and leave colour offset A pointing at the zeta, and its
 * screen-border fill alternates between selector 1 and 2 (B alone). Drawing
 * all of those to A wrote colour where the game writes none, left an empty
 * colour surface at each zeta's address for later texture binds to find, and
 * put the border of every other frame in the wrong display buffer. */
static int ld_ct_select(void)
{
    static int on = -1;
    if (on < 0) {
        const char* e = getenv("LD_CT_SELECT");
        on = e ? atoi(e) != 0 : 1;
        fprintf(stderr, "[ct-select] LD_CT_SELECT=%d: colour target selector 0 "
                        "(no colour) and 2 (B alone) %s\n",
                on, on ? "honoured" : "drawn to A (legacy)");
    }
    return on;
}
/* Selector 0 means "no colour target" only once the game has programmed a
 * real one: the register reads 0 until the first SET_SURFACE_COLOR_TARGET,
 * and a title that never writes it must keep drawing to A. */
static int g_ld_ct_seen;
static int ld_ct_no_colour(u32 color_target)
{
    if (color_target) { g_ld_ct_seen = 1; return 0; }
    return g_ld_ct_seen && ld_ct_select();
}
/* Index into the surface's colour offsets of the target a draw or clear
 * addresses first: B for selector 2, A otherwise. */
static u32 ld_ct_first(u32 color_target)
{
    if (color_target != 0x02 || !ld_ct_select()) return 0;
    { static int said;
      if (!said) { said = 1;
          fprintf(stderr, "[ct-select] selector 0x2: drawing to colour target B\n"); } }
    return 1;
}

typedef struct {
    u32 alpha_test_enable, alpha_func, alpha_ref_raw, alpha_ref_format;
    u32 blend_enable, sf_rgb, df_rgb, sf_a, df_a, eq_rgb, eq_a;
    u32 depth_test, depth_write, depth_func;
    u32 cull_enable, cull_face, front_face;
    u32 color_mask;
    /* MRT targets B..D: per-target colour mask (0x0370, one nibble each:
     * bit0 A, bit1 R, bit2 G, bit3 B) and blend enable (0x036C, bit r). */
    u32 color_mask_mrt, blend_mrt;
    /* TM: this title renders HDR into FP16 (SURFACE_FORMAT 0xB) targets;
     * the RTV format is PSO state, so it belongs in the key. */
    u32 rt_fp16;
    /* Colour targets the draw writes (SURFACE_COLOR_TARGET: A, AB, ABC,
     * ABCD). GH3's venue pass writes A and B; the post pass then samples B.
     * With only A bound, B stayed empty and that pass painted the scene
     * black. NumRenderTargets is PSO state, so it is keyed too. */
    u32 rt_count;
    /* 0 triangles, 1 lines, 2 points: the topology class is PSO state. */
    u32 topology;
    /* Lines and points only: size in 1/8 pixel, antialiased (smooth) flag, and
     * the target's size, all constants of the widening shader (ld_wide_gs). */
    u32 wide_size8, wide_smooth, wide_w, wide_h;
    u32 scale;                /* ld_render_scale of the target: the pixel position is divided by it */
    /* Stencil is PSO state in D3D12, so it lives here and feeds the PSO key
     * like every other field. The reference value is dynamic
     * (OMSetStencilRef) and deliberately NOT part of this struct. */
    u32 stencil_enable, stencil_two_sided;
    u32 s_func, s_func_mask, s_write_mask, s_fail, s_zfail, s_zpass;
    u32 bs_func, bs_fail, bs_zfail, bs_zpass;
    /* Polygon offset, slope part (float bits, 0 = off): PSO state in D3D12.
     * The constant part goes into the viewport epilogue (ld_poly_offset). */
    u32 slope_bias;
    u32 over;                 /* over a wide view: the vertex program squeezes it towards the middle (ld_text_squeeze) */
    /* Depth bounds test enable (SET_DEPTH_BOUNDS_TEST_ENABLE), already gated
     * on LD_DEPTH_BOUNDS and adapter support. PSO state; the bounds are
     * dynamic (OMSetDepthBounds) and not here. Keep this the LAST field: the
     * byte-wise PSO keys stop before it when it is 0 (LD_RS_KEY_BYTES), so
     * draws without the test keep the keys they had before it existed. */
    u32 depth_bounds;
} render_state_t;
#define LD_RS_KEY_BYTES(rs) \
    ((rs)->depth_bounds ? sizeof(render_state_t) : offsetof(render_state_t, depth_bounds))
static int s_db_plain; static u32 ld_db_plain(float* at);      /* depth bounds by the ordinary depth test */

/* RSX points, lines, line loops and line strips. LD_LINES=0: drop them. */
static u32 ld_topology_class(u32 prim)
{
    static int on = -1;
    if (on < 0) { const char* e = getenv("LD_LINES"); on = !(e && *e == '0'); }
    return !on || prim < 1u || prim > 4u ? 0u : prim == 1u ? 2u : 1u;
}

/* SET_POLY_OFFSET_FILL: glPolygonOffset's terms. LD_POLY_OFFSET=0 ignores it,
 * as this renderer did before. Returns 1 when the offset applies. */
static int ld_poly_offset(float* slope, float* units)
{
    static int on = -1;
    if (on < 0) { const char* e = getenv("LD_POLY_OFFSET"); on = !(e && *e && atoi(e) == 0); }
    *slope = *units = 0.0f;
    if (ld_topology_class(g.rsx.current_primitive)) return 0;   /* filled polygons only */
    if (!on || !(rsx_dsp_reg(&g.rsx, M_POLY_OFFSET_FILL) & 1u)) return 0;
    const u32 f = rsx_dsp_reg(&g.rsx, M_POLY_OFFSET_FACTOR);
    const u32 b = rsx_dsp_reg(&g.rsx, M_POLY_OFFSET_BIAS);
    memcpy(slope, &f, 4);
    memcpy(units, &b, 4);
    if (*slope != *slope) *slope = 0.0f;   /* NaN */
    if (*units != *units) *units = 0.0f;
    return 1;
}

/* Values the pipeline does not use (blend factors with blending off, stencil
 * operations with the test off, ...) are whatever the title set last. They are part of
 * the PSO key, so each left-over made another copy of the same pipeline. One fixed value
 * for them; what is drawn stays the same. LD_PSO_CANON=0 = as set. */
static void ld_canonical_state(render_state_t* rs)
{
    static int on = -1;
    if (on < 0) { const char* e = getenv("LD_PSO_CANON"); on = !(e && *e == '0'); }
    if (!on) return;
    const u32 targets = rs->rt_count > 4u ? 4u : rs->rt_count;
    rs->color_mask_mrt &= targets > 1u ? (1u << (targets * 4u)) - 1u : 0u;
    rs->blend_mrt      &= targets > 1u ? (1u << targets) - 1u : 0u;
    if (!rs->blend_enable && !rs->blend_mrt)
        rs->sf_rgb = rs->df_rgb = rs->sf_a = rs->df_a = rs->eq_rgb = rs->eq_a = 0;
    if (!rs->alpha_test_enable) rs->alpha_func = 0x0207u;   /* always */
    if (!rs->depth_test)        rs->depth_func = 0x0207u;
    if (!rs->cull_enable)       rs->cull_face = 0;
    if (!rs->stencil_enable) {
        rs->stencil_two_sided = 0;
        rs->s_func = rs->s_func_mask = rs->s_write_mask = rs->s_fail = rs->s_zfail = rs->s_zpass = 0;
    }
    if (!rs->stencil_two_sided)
        rs->bs_func = rs->bs_fail = rs->bs_zfail = rs->bs_zpass = 0;
}

/* RSX_RENDER_SCALE=<1..3> (default 1): render the picture at that many times its guest size
 * each way (1280x720 -> 2560x1440, 3840x2160). Applies to targets of the display's size and of
 * half of it (scene, its depth, half-size particles, display buffers); shadow maps and other
 * textures keep theirs. All sizes and positions in this file stay guest pixels: the factor is
 * applied where a D3D12 call wants the resource's own (surface_t.k, zdepth_t.k). Pixels the
 * title moves through its own memory are taken from, or written over, k x k of them. */
static u32 ld_render_scale(void)
{
    static u32 k = 0;
    if (!k) {
        const char* e = getenv("RSX_RENDER_SCALE");
        const int v = e ? atoi(e) : 1;
        k = v < 1 ? 1u : v > 3 ? 3u : (u32)v;
        if (k > 1u) fprintf(stderr, "[render-scale] %u: %ux%u\n", k, g.width * k, g.height * k);
    }
    return k;
}
/* The scene smaller than the picture (DLSS, FSR, XeSS at Quality and below): LD_UPSCALE_QUALITY=quality|performance.
 * The factors stay whole numbers: 3 -> 2 or 1, 2 -> 1. Decided once, at the start; only where that library can run. */
/* The graphics card this device is on, and its driver's version (NULL: not asked for). */
static int ld_card(DXGI_ADAPTER_DESC1* about, LARGE_INTEGER* driver)
{
    IDXGIFactory4* system; IDXGIAdapter1* card = NULL; LUID which; int known = 0;
    if (!g.dev || CreateDXGIFactory1(&IID_IDXGIFactory4, (void**)&system) < 0) return 0;
    g.dev->lpVtbl->GetAdapterLuid(g.dev, &which);
    if (system->lpVtbl->EnumAdapterByLuid(system, which, &IID_IDXGIAdapter1, (void**)&card) >= 0) {
        known = card->lpVtbl->GetDesc1(card, about) >= 0;
        if (driver && card->lpVtbl->CheckInterfaceSupport(card, &IID_IDXGIDevice, driver) < 0) driver->QuadPart = 0;
        card->lpVtbl->Release(card);
    }
    system->lpVtbl->Release(system);
    return known;
}
static u32 ld_scene_scale(void)
{
    static u32 s;
    if (!s) {
        const u32 k = ld_render_scale(); const char *u = getenv("LD_UPSCALER"), *q = getenv("LD_UPSCALE_QUALITY"), *p = getenv("TM_GPU_POSTFX");
        s = k;
        if (k > 1u && u && q && !(p && *p == '0') && ups_possible(g.dev, u)) {
            if (!strcmp(q, "performance")) s = 1u; else if (!strcmp(q, "quality") && k == 3u) s = 2u;
        }
        if (s != k) fprintf(stderr, "[render-scale] the scene at %u, the picture at %u\n", s, k);
    }
    return s;
}
static u32 ld_scale_for(u32 w, u32 h)
{
    const u32 k = ld_render_scale();
    if (k == 1u) return 1u;
    for (u32 d = 1; d <= 2u; d++)
        if (w == g.width / d && h <= g.height / d && h * 16u >= g.height / d * 15u) return k;
    return 1u;
}
/* A smaller scene and the finished picture, in the same places of the title's memory.
 *
 * Twisted Metal has four targets of the picture's size side by side in its video memory, rows of 0x2800 bytes with two of them
 * in each: the first of the upper pair (LD_UPPER) and the first of the lower pair (LD_LOWER) take part in making the scene, and
 * later in the same frame hold the finished picture, on which effects and the HUD are drawn. When the two have different sizes
 * here, each of these places has two surfaces, one made for the scene and one for the picture. Which one the title means
 * follows from how far its frame is; the other is put aside, at a location that no search asks for. */
enum { LD_UPPER = 0x0AB0000, LD_LOWER = 0x1190000, LD_TARGETS_END = 0x22D0000, LD_PAIR_ROW = 0x2800, LD_SCENE_DEPTH = 0x1870000 };
enum { LD_FOR_BOTH, LD_FOR_SCENE, LD_FOR_PICTURE };        /* surface_t.made_for */
#define LD_PUT_ASIDE 0x80000000u
static enum {
    LD_FRAME_NEW,             /* no scene yet: what is drawn belongs to the picture */
    LD_FRAME_SCENE,           /* from the first draw with the scene's depth */
    LD_FRAME_UPLOADED,        /* the finished picture came into the lower place; the title still copies the scene out of the upper one */
    LD_FRAME_PICTURE          /* the title draws into the upper one too: the picture alone, until the frame ends */
} s_frame_part;
static u32 s_ld_flips = 1u;   /* the title's frames, see ld_frame_over */
static int ld_two_sizes(void) { return ld_scene_scale() != ld_render_scale(); }
static int ld_shared_place(u32 location, u32 offset)
{
    return location == 0u && offset >= LD_UPPER && offset < LD_LOWER + (LD_LOWER - LD_UPPER) && (offset - LD_UPPER) % LD_PAIR_ROW < LD_PAIR_ROW / 2;
}
static u32 ld_place_is_for(u32 offset)
{
    return s_frame_part == LD_FRAME_SCENE || (s_frame_part == LD_FRAME_UPLOADED && offset < LD_LOWER) ? LD_FOR_SCENE : LD_FOR_PICTURE;
}
static u32 ld_target_scale(u32 location, u32 offset, u32 w, u32 h)
{
    const u32 picture = ld_scale_for(w, h);
    if (picture == 1u || !ld_two_sizes() || location || offset < LD_UPPER || offset >= LD_TARGETS_END) return picture;
    return ld_shared_place(location, offset) && ld_place_is_for(offset) == LD_FOR_PICTURE ? picture : ld_scene_scale();
}
static void ld_frame_goes(int part)
{
    const u32 upper = ld_place_is_for(LD_UPPER), lower = ld_place_is_for(LD_LOWER);
    s_frame_part = part;
    if (upper == ld_place_is_for(LD_UPPER) && lower == ld_place_is_for(LD_LOWER)) return;
    for (surface_t* s = g.surfaces; s < g.surfaces + g.n_surfaces; s++)
        if (s->made_for != LD_FOR_BOTH) s->location = s->made_for == ld_place_is_for(s->offset) ? 0u : LD_PUT_ASIDE;
    g.rsx.gen_rs++; g_ld_list_epoch++; g_ld_table_gen++;      /* what was looked up before does not hold */
}
/* What lies over the 3D view: the title draws it after the finished picture is up (ld_postfx_uploaded says so), in the same
 * frame, into the same surface. */
static u32 s_over_from;                        /* the frame (s_ld_flips) whose view is finished */
static int g_ld_over_view;                     /* this draw lies over it */
static volatile LONG s_over_hidden;
void rsx_live_draw_hide_over(int on) { InterlockedExchange(&s_over_hidden, on); }      /* 1: photo mode, the view alone; 2: the performance display stays */
/* A wide view: the title's 1280x704 picture holds a view wider than 16:9, squeezed; it is shown drawn out
 * again, and what lies over it is squeezed towards the middle first. 1 = 16:9, less = wider. */
static volatile float s_wide = 1.0f;
void rsx_live_draw_wide(float share) { s_wide = share > 0.4f && share < 0.999f ? share : 1.0f; }
static int ld_wide_shown(void) { return s_wide < 1.0f && s_ld_flips - s_over_from <= 2u; }      /* the picture on its way to the window is such a one */
#include "rsx_live_hud.h"
static int s_over_ended;                       /* the next scene has begun before the flip was seen */
static void ld_over_begins(void) { if (s_over_from != s_ld_flips || s_over_ended) { s_over_from = s_ld_flips; s_over_ended = 0; g.rsx.gen_rs++; } }
/* Every draw: the title draws its scene into several targets at once, and never what lies over it. */
static void ld_over_ends(const rsx_dsp_surface* sf)
{
    if (s_over_from != s_ld_flips || s_over_ended || !(sf->color_target & 0x1Cu) || (sf->color_target & 3u) != 3u) return;
    s_over_ended = 1; g.rsx.gen_rs++;
    static u32 said; if (PS3_LOG_FIRST(said, 16)) fprintf(stderr, "[over] frame %u: the next scene began before the flip\n", s_ld_flips);
}
static int ld_over_now(const rsx_dsp_surface* sf)
{
    return s_over_from == s_ld_flips && !s_over_ended && !sf->color_location[0] && sf->clip_w == 1280u && (sf->color_offset[0] == LD_UPPER || sf->color_offset[0] == LD_LOWER);
}
/* In front of every draw and clear: does the title go on to the next part of its frame with it? */
static void ld_frame_step(int with_depth)
{
    rsx_dsp_surface to;
    if (s_frame_part == LD_FRAME_NEW && with_depth) {
        rsx_dsp_get_surface(&g.rsx, &to);
        if (to.zeta_offset == LD_SCENE_DEPTH && to.zeta_location == 0u) ld_frame_goes(LD_FRAME_SCENE);
    } else if (s_frame_part == LD_FRAME_UPLOADED) {
        rsx_dsp_get_surface(&g.rsx, &to);
        if (to.color_target && to.color_offset[0] < LD_LOWER && ld_shared_place(to.color_location[0], to.color_offset[0])) ld_frame_goes(LD_FRAME_PICTURE);
    }
}

/* Over a wide view everything flat goes towards the middle: x times vp_posscale.w (below 0: the draw is smaller than the
 * picture and goes in whole). Not what is drawn in perspective (w is not 1), as the screen's 3D parts went through the view's
 * own camera, and not the corners of what covers the whole picture, so that a fade still covers all of it. */
static int ld_text_squeeze(char* text, size_t cap)
{
    return ld_hud_insert(text, cap, "    Out.col0 = o[1];",
        "    { const bool flat = abs(Out.pos.w - 1.0) < 1e-4, corner = vp_posscale.w >= 0.0 && all(abs(Out.pos.xy) >= 0.9997);\n"
        "      if (flat && !corner) Out.pos.x *= abs(vp_posscale.w); }\n");
}
static u32 ld_ct_first(u32 color_target);
static void decode_render_state(render_state_t* rs)
{
    memset(rs, 0, sizeof(*rs));
    rs->topology = ld_topology_class(g.rsx.current_primitive);
    if (s_wide < 1.0f && s_over_from == s_ld_flips) { rsx_dsp_surface os; rsx_dsp_get_surface(&g.rsx, &os); rs->over = ld_over_now(&os) != 0; }
    { const ld_hud_opt* const o = ld_hud_now(); if (o && !ld_hud_plain(o)) rs->over |= o == &s_hud_use[LD_HUD_MODELS] ? 4u : 2u; }
    rs->alpha_test_enable = rsx_dsp_reg(&g.rsx, M_ALPHA_TEST_ENABLE) & 1;
    rs->alpha_func = rsx_dsp_reg(&g.rsx, M_ALPHA_FUNC);
    rs->alpha_ref_raw = rsx_dsp_reg(&g.rsx, M_ALPHA_REF);
    rsx_dsp_surface alpha_surface;
    rsx_dsp_get_surface(&g.rsx, &alpha_surface);
    rs->alpha_ref_format = alpha_surface.color_format;
    rs->rt_fp16 = alpha_surface.color_format == RSX_SURFACE_FMT_F_W16Z16Y16X16;
    rs->rt_count = ld_rt_count(alpha_surface.color_target);
    { const u32 ct = ld_ct_first(alpha_surface.color_target);
    rs->scale = ld_target_scale(alpha_surface.color_location[ct], alpha_surface.color_offset[ct], alpha_surface.clip_w ? alpha_surface.clip_w : g.width, alpha_surface.clip_h ? alpha_surface.clip_h : g.height); }
    if (rs->topology) {
        /* SET_LINE_WIDTH 0x03B8 counts eighths of a pixel, SET_POINT_SIZE
         * 0x1EE0 is a float. A size written by the vertex program (output
         * mask bit 5) is not read here. */
        u32 size8 = rsx_dsp_reg(&g.rsx, 0x03B8);
        if (rs->topology == 2u) {
            const u32 bits = rsx_dsp_reg(&g.rsx, 0x1EE0);
            float px; memcpy(&px, &bits, 4);
            size8 = px > 1.0f ? (u32)((px < 64.0f ? px : 64.0f) * 8.0f + 0.5f) : 8u;
        } else {
            rs->wide_smooth = rsx_dsp_reg(&g.rsx, 0x03BC) & 1u;
        }
        rs->wide_size8 = size8 < 8u ? 8u : size8 > 512u ? 512u : size8;
        rs->wide_w = alpha_surface.clip_w ? alpha_surface.clip_w : g.width;
        rs->wide_h = alpha_surface.clip_h ? alpha_surface.clip_h : g.height;
    }
    rs->blend_enable = rsx_dsp_reg(&g.rsx, M_BLEND_ENABLE) & 1;
    const u32 sf = rsx_dsp_reg(&g.rsx, M_BLEND_SFACTOR);
    const u32 df = rsx_dsp_reg(&g.rsx, M_BLEND_DFACTOR);
    const u32 eq = rsx_dsp_reg(&g.rsx, M_BLEND_EQUATION);
    rs->sf_rgb = sf & 0xFFFF; rs->sf_a = sf >> 16;
    rs->df_rgb = df & 0xFFFF; rs->df_a = df >> 16;
    rs->eq_rgb = eq & 0xFFFF; rs->eq_a = eq >> 16;
    rs->depth_test  = rsx_dsp_reg(&g.rsx, M_DEPTH_TEST_ENABLE) & 1;
    /* LD_NO_DEPTH=1: disable the depth test on every draw. A probe for draws
     * that vanish -- Tornado Outbreak's UI text fails its depth test here (not
     * yet understood), and this is how its menus are readable meanwhile. */
    { static int nd = -1; if (nd < 0) nd = getenv("LD_NO_DEPTH") ? 1 : 0; if (nd) rs->depth_test = 0; }
    rs->depth_write = rsx_dsp_reg(&g.rsx, M_DEPTH_WRITE) & 1;
    rs->depth_func  = rsx_dsp_reg(&g.rsx, M_DEPTH_FUNC);
    rs->cull_enable = rsx_dsp_reg(&g.rsx, M_CULL_FACE_ENABLE) & 1;
    rs->cull_face   = rsx_dsp_reg(&g.rsx, M_CULL_FACE);
    rs->front_face  = rsx_dsp_reg(&g.rsx, M_FRONT_FACE);
    /* s31 (scratch/s31_blue_emitter.md): honor the RAW register — 0 is a
     * legitimate game-written "write no color channels" (the character
     * shadow-mask depth-prime pass). rsx_dispatch_init seeds the nv40
     * reset default (0x01010101), so never-written reads as all-on. */
    rs->color_mask  = rsx_dsp_reg(&g.rsx, M_COLOR_MASK);
    { static int mrt_off = -1;
      if (mrt_off < 0) mrt_off = getenv("LD_MRT_STATE_OFF") ? 1 : 0;
      rs->color_mask_mrt = mrt_off ? 0 : rsx_dsp_reg(&g.rsx, 0x0370) & 0xFFF0u;
      rs->blend_mrt      = mrt_off ? 0 : rsx_dsp_reg(&g.rsx, 0x036C) & 0xEu; }
    /* No colour target selected: the pass writes depth/stencil only, whatever
     * the colour mask says (ld_ct_select). Folded into the mask so it reaches
     * the PSO and its key through the existing field. */
    if (ld_ct_no_colour(alpha_surface.color_target)) {
        static int said;
        if (!said) { said = 1;
            fprintf(stderr, "[ct-select] selector 0: colour writes masked "
                            "(A=%u:0x%X cmask=0x%08X)\n",
                    alpha_surface.color_location[0], alpha_surface.color_offset[0],
                    rs->color_mask); }
        rs->color_mask = 0;
    }
    { float slope, units;
      if (ld_poly_offset(&slope, &units) && slope != 0.0f) memcpy(&rs->slope_bias, &slope, 4); }
    /* Needs a bound depth buffer: the test reads the stored depth. */
    rs->depth_bounds = g.list1 && g.depth &&
        (rsx_dsp_reg(&g.rsx, M_DEPTH_BOUNDS_TEST_ENABLE) & 1);
    { float at; if (g.depth && s_db_plain) rs->depth_bounds = ld_db_plain(&at); }
    rs->stencil_enable    = rsx_dsp_reg(&g.rsx, M_STENCIL_TEST_ENABLE) & 1;
    rs->stencil_two_sided = rsx_dsp_reg(&g.rsx, M_TWO_SIDED_STENCIL) & 1;
    rs->s_func       = rsx_dsp_reg(&g.rsx, M_STENCIL_FUNC);
    rs->s_func_mask  = rsx_dsp_reg(&g.rsx, M_STENCIL_FUNC_MASK) & 0xFF;
    rs->s_write_mask = rsx_dsp_reg(&g.rsx, M_STENCIL_MASK) & 0xFF;
    rs->s_fail       = rsx_dsp_reg(&g.rsx, M_STENCIL_OP_FAIL);
    rs->s_zfail      = rsx_dsp_reg(&g.rsx, M_STENCIL_OP_ZFAIL);
    rs->s_zpass      = rsx_dsp_reg(&g.rsx, M_STENCIL_OP_ZPASS);
    rs->bs_func      = rsx_dsp_reg(&g.rsx, M_BACK_STENCIL_FUNC);
    rs->bs_fail      = rsx_dsp_reg(&g.rsx, M_BACK_STENCIL_OP_FAIL);
    rs->bs_zfail     = rsx_dsp_reg(&g.rsx, M_BACK_STENCIL_OP_ZFAIL);
    rs->bs_zpass     = rsx_dsp_reg(&g.rsx, M_BACK_STENCIL_OP_ZPASS);
    ld_canonical_state(rs);
}

/* GL stencil-op enums (the NV4097 payload) -> D3D12. Zero (never seeded by
 * the game before first use) and GL_KEEP both map to KEEP. */
static D3D12_STENCIL_OP gcm_stencil_op(u32 op)
{
    switch (op) {
    case 0x0000: return D3D12_STENCIL_OP_ZERO;      /* GL_ZERO */
    case 0x1E01: return D3D12_STENCIL_OP_REPLACE;
    case 0x1E02: return D3D12_STENCIL_OP_INCR_SAT;  /* GL_INCR (clamped) */
    case 0x1E03: return D3D12_STENCIL_OP_DECR_SAT;  /* GL_DECR (clamped) */
    case 0x150A: return D3D12_STENCIL_OP_INVERT;
    case 0x8507: return D3D12_STENCIL_OP_INCR;      /* GL_INCR_WRAP */
    case 0x8508: return D3D12_STENCIL_OP_DECR;      /* GL_DECR_WRAP */
    case 0x1E00: default: return D3D12_STENCIL_OP_KEEP;
    }
}

static void apply_render_state(D3D12_GRAPHICS_PIPELINE_STATE_DESC* pd,
                               const render_state_t* rs)
{
    D3D12_RENDER_TARGET_BLEND_DESC* b = &pd->BlendState.RenderTarget[0];
    /* nv40_3d COLOR_MASK byte layout (Mesa/nouveau nv40_3d.xml.h, MIT/X11):
     * B=[0:7] G=[8:15] R=[16:23] A=[24:31]; any nonzero byte = channel on.
     * (s31: was hardcoded ENABLE_ALL — the blue-character class' live twin.) */
    b->RenderTargetWriteMask =
        (((rs->color_mask       ) & 0xFF) ? D3D12_COLOR_WRITE_ENABLE_BLUE  : 0) |
        (((rs->color_mask >>  8 ) & 0xFF) ? D3D12_COLOR_WRITE_ENABLE_GREEN : 0) |
        (((rs->color_mask >> 16 ) & 0xFF) ? D3D12_COLOR_WRITE_ENABLE_RED   : 0) |
        (((rs->color_mask >> 24 ) & 0xFF) ? D3D12_COLOR_WRITE_ENABLE_ALPHA : 0);
    if (rs->blend_enable) {
        b->BlendEnable   = TRUE;
        b->SrcBlend      = gcm_blend_factor(rs->sf_rgb, 0);
        b->DestBlend     = gcm_blend_factor(rs->df_rgb, 0);
        b->BlendOp       = gcm_blend_op(rs->eq_rgb);
        b->SrcBlendAlpha = gcm_blend_factor(rs->sf_a, 1);
        b->DestBlendAlpha= gcm_blend_factor(rs->df_a, 1);
        b->BlendOpAlpha  = gcm_blend_op(rs->eq_a);
    }
    /* MRT targets B..D take their own colour mask and blend enable (as the
     * Vulkan backend does). Before this they inherited A's state: a pass
     * that blends or masks only A did the same to B..D. Twisted Metal's
     * deferred lighting writes its HDR colour and the alpha multiplier of
     * the encoded result through such a set. LD_MRT_STATE_OFF=1 = old. */
    { static int mrt_off = -1;
      if (mrt_off < 0) mrt_off = getenv("LD_MRT_STATE_OFF") ? 1 : 0;
      if (!mrt_off && rs->rt_count > 1) {
          pd->BlendState.IndependentBlendEnable = TRUE;
          for (u32 r = 1; r < rs->rt_count && r < 4; r++) {
              D3D12_RENDER_TARGET_BLEND_DESC* t = &pd->BlendState.RenderTarget[r];
              *t = *b;
              const u32 nib = (rs->color_mask_mrt >> (r * 4u)) & 0xFu;
              t->RenderTargetWriteMask =
                  ((nib & 1u) ? D3D12_COLOR_WRITE_ENABLE_ALPHA : 0) |
                  ((nib & 2u) ? D3D12_COLOR_WRITE_ENABLE_RED   : 0) |
                  ((nib & 4u) ? D3D12_COLOR_WRITE_ENABLE_GREEN : 0) |
                  ((nib & 8u) ? D3D12_COLOR_WRITE_ENABLE_BLUE  : 0);
              if (!((rs->blend_mrt >> r) & 1u)) t->BlendEnable = FALSE;
              else if (!t->BlendEnable) {
                  t->BlendEnable   = TRUE;
                  t->SrcBlend      = gcm_blend_factor(rs->sf_rgb, 0);
                  t->DestBlend     = gcm_blend_factor(rs->df_rgb, 0);
                  t->BlendOp       = gcm_blend_op(rs->eq_rgb);
                  t->SrcBlendAlpha = gcm_blend_factor(rs->sf_a, 1);
                  t->DestBlendAlpha= gcm_blend_factor(rs->df_a, 1);
                  t->BlendOpAlpha  = gcm_blend_op(rs->eq_a);
              }
          }
          { static u32 n;
            if (PS3_LOG_FIRST(n, 8))
                fprintf(stderr, "[mrt-state] rt=%u mask A=0x%08X mrt=0x%04X blend A=%u mrt=0x%X\n",
                        rs->rt_count, rs->color_mask, rs->color_mask_mrt,
                        rs->blend_enable, rs->blend_mrt); }
      } }
    pd->RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    if (rs->cull_enable && rs->cull_face) {
        const u32 f = rs->cull_face;
        pd->RasterizerState.CullMode = (f == 0x0404) ? D3D12_CULL_MODE_FRONT
                                     : (f == 0x0405) ? D3D12_CULL_MODE_BACK
                                                     : D3D12_CULL_MODE_NONE;
    } else {
        pd->RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    }
    /* Y-negating viewport epilogue mirrors winding; take the front sense
     * straight from the guest value (validated in B1). */
    pd->RasterizerState.FrontCounterClockwise = (rs->front_face == 0x0901);
    memcpy(&pd->RasterizerState.SlopeScaledDepthBias, &rs->slope_bias, 4);
    if (g.depth) {
        pd->DSVFormat = DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
        pd->DepthStencilState.DepthEnable = rs->depth_test ? TRUE : FALSE;
        pd->DepthStencilState.DepthWriteMask =
            rs->depth_write && rs->depth_test ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
        pd->DepthStencilState.DepthFunc = gcm_cmp(rs->depth_func);
        if (rs->stencil_enable) {
            pd->DepthStencilState.StencilEnable    = TRUE;
            pd->DepthStencilState.StencilReadMask  = (UINT8)rs->s_func_mask;
            pd->DepthStencilState.StencilWriteMask = (UINT8)rs->s_write_mask;
            pd->DepthStencilState.FrontFace.StencilFunc = gcm_cmp(rs->s_func);
            pd->DepthStencilState.FrontFace.StencilFailOp = gcm_stencil_op(rs->s_fail);
            pd->DepthStencilState.FrontFace.StencilDepthFailOp = gcm_stencil_op(rs->s_zfail);
            pd->DepthStencilState.FrontFace.StencilPassOp = gcm_stencil_op(rs->s_zpass);
            /* Two-sided off: nv40 applies the front state to both faces. */
            if (rs->stencil_two_sided) {
                pd->DepthStencilState.BackFace.StencilFunc = gcm_cmp(rs->bs_func);
                pd->DepthStencilState.BackFace.StencilFailOp = gcm_stencil_op(rs->bs_fail);
                pd->DepthStencilState.BackFace.StencilDepthFailOp = gcm_stencil_op(rs->bs_zfail);
                pd->DepthStencilState.BackFace.StencilPassOp = gcm_stencil_op(rs->bs_zpass);
            } else {
                pd->DepthStencilState.BackFace = pd->DepthStencilState.FrontFace;
            }
        } else {
            pd->DepthStencilState.StencilEnable = FALSE;
        }
    }
}

static D3D12_TEXTURE_ADDRESS_MODE gcm_wrap(u32 w)
{
    switch (w & 0xF) {
    case 1: return D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    case 2: return D3D12_TEXTURE_ADDRESS_MODE_MIRROR;
    case 3: return D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    case 4: return D3D12_TEXTURE_ADDRESS_MODE_BORDER;
    case 5: return D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    case 6:
    case 7:
    case 8: return D3D12_TEXTURE_ADDRESS_MODE_MIRROR_ONCE;
    default: return D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    }
}

#include "rsx_upscale.h"
static D3D12_SAMPLER_DESC decode_sampler(const rsx_dsp_texture* t)
{
    D3D12_SAMPLER_DESC sd = {0};
    const u32 minf = (t->filter >> 16) & 0x7;
    const u32 magf = (t->filter >> 24) & 0x7;
    const int min_linear = (minf == 2 || minf == 4 || minf == 6);
    const int mag_linear = (magf == 2);
    const int mip_linear = (minf == 5 || minf == 6);
    const int mip_present = (minf >= 3);
    D3D12_FILTER_TYPE mnf = min_linear ? D3D12_FILTER_TYPE_LINEAR : D3D12_FILTER_TYPE_POINT;
    D3D12_FILTER_TYPE mgf = mag_linear ? D3D12_FILTER_TYPE_LINEAR : D3D12_FILTER_TYPE_POINT;
    D3D12_FILTER_TYPE mpf = mip_linear ? D3D12_FILTER_TYPE_LINEAR : D3D12_FILTER_TYPE_POINT;
    sd.Filter = D3D12_ENCODE_BASIC_FILTER(mnf, mgf, mpf, D3D12_FILTER_REDUCTION_TYPE_STANDARD);
    sd.AddressU = gcm_wrap(t->wrap);
    sd.AddressV = gcm_wrap(t->wrap >> 8);
    sd.AddressW = gcm_wrap(t->wrap >> 16);
    const u32 max_lod_fx = (t->control0 >> 7)  & 0xFFF;
    const u32 min_lod_fx = (t->control0 >> 19) & 0xFFF;
    sd.MinLOD = (float)min_lod_fx / 256.0f;
    sd.MaxLOD = mip_present ? (float)max_lod_fx / 256.0f : 0.0f;
    if (sd.MaxLOD < sd.MinLOD) sd.MaxLOD = sd.MinLOD;
    sd.MaxAnisotropy = 1;
    /* Test switches (off by default): LD_LOD_BIAS=<float> adds a mip LOD bias
     * (a positive bias that removes a shimmering grid says it is aliasing);
     * LD_ANISO=<2..16> turns linear-mip samplers anisotropic. */
    { static float bias = -1000.0f; static int aniso = -1;
      if (bias < -999.0f) { const char* e = getenv("LD_LOD_BIAS"); bias = e ? (float)atof(e) : 0.0f; }
      if (aniso < 0) { const char* e = getenv("LD_ANISO"); aniso = e ? atoi(e) : 0; if (aniso > 16) aniso = 16; }
      sd.MipLODBias = bias + (g_ups_fine && mip_present ? ups_finer() : 0.0f);      /* an upscaler wants finer textures */
      if (aniso >= 2 && mip_present && min_linear) {
          sd.Filter = D3D12_FILTER_ANISOTROPIC;
          sd.MaxAnisotropy = (UINT)aniso;
      } }
    return sd;
}
/* Cache key of a sampler: exactly the fields decode_sampler reads, so two states share a descriptor only when
 * they decode alike. The previous key kept wrap bits 0-11 (U and V, none of W at bits 16-19) and shifted the 21-bit
 * LOD field of control0 left by 18, which drops its top seven bits: min LOD (control0 bits 19-30) above bit 20
 * and the W address mode were lost, so states differing only there reused another state's descriptor. */
static u64 sampler_key(const rsx_dsp_texture* t)
{
    const u64 minf    = (t->filter >> 16) & 0x7;
    const u64 magf    = (t->filter >> 24) & 0x7;
    const u64 wrap_u  = t->wrap & 0xF;
    const u64 wrap_v  = (t->wrap >> 8) & 0xF;
    const u64 wrap_w  = (t->wrap >> 16) & 0xF;
    const u64 max_lod = (t->control0 >> 7) & 0xFFF;
    const u64 min_lod = (t->control0 >> 19) & 0xFFF;
    return minf | (magf << 3) | (wrap_u << 6) | (wrap_v << 10) | (wrap_w << 14) | (max_lod << 18) | (min_lod << 30);
}

/* ---------------------------------------------------------------------------
 * descriptor heap helpers
 * -----------------------------------------------------------------------*/
static D3D12_CPU_DESCRIPTOR_HANDLE rtv_handle(u32 idx)
{
    D3D12_CPU_DESCRIPTOR_HANDLE h;
    g.rtv_heap->lpVtbl->GetCPUDescriptorHandleForHeapStart(g.rtv_heap, &h);
    h.ptr += (size_t)idx * g.rtv_step;
    return h;
}
static D3D12_CPU_DESCRIPTOR_HANDLE srv_cpu(u32 slot)
{
    D3D12_CPU_DESCRIPTOR_HANDLE h;
    g.srv_cpu_heap->lpVtbl->GetCPUDescriptorHandleForHeapStart(g.srv_cpu_heap, &h);
    h.ptr += (size_t)slot * g.srv_step;
    return h;
}
/* The same, to write a descriptor there. */
static D3D12_CPU_DESCRIPTOR_HANDLE srv_cpu_write(u32 slot) { g_ld_view_gen++; return srv_cpu(slot); }
static void srv_write(u32 slot, ID3D12Resource* tex)
{
    g.dev->lpVtbl->CreateShaderResourceView(g.dev, tex, NULL, srv_cpu_write(slot));
}
static void srv_write_zdepth(u32 slot, ID3D12Resource* tex)
{
    D3D12_SHADER_RESOURCE_VIEW_DESC sd = {0};
    sd.Format = DXGI_FORMAT_R32_FLOAT;
    sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    /* The replay-proven depth snapshot broadcasts depth to RGB. Mirror that
     * mapping directly in the native SRV and force alpha to one. */
    sd.Shader4ComponentMapping = D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(
        D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_0,
        D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_0,
        D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_0,
        D3D12_SHADER_COMPONENT_MAPPING_FORCE_VALUE_1);
    sd.Texture2D.MipLevels = 1;
    g.dev->lpVtbl->CreateShaderResourceView(
        g.dev, tex, &sd, srv_cpu_write(slot));
}
static void srv_write_depth_source(u32 slot, ID3D12Resource* tex)
{
    D3D12_SHADER_RESOURCE_VIEW_DESC sd = {0};
    sd.Format = DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
    sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    sd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    sd.Texture2D.MipLevels = 1;
    g.dev->lpVtbl->CreateShaderResourceView(
        g.dev, tex, &sd, srv_cpu_write(slot));
}
/* Stencil plane of a zeta. LD_ZPACK_STENCIL=0 binds a null view instead (reads
 * 0), which is what the packed word always held before. */
static void srv_write_stencil_source(u32 slot, ID3D12Resource* tex)
{
    static int on = -1;
    if (on < 0) { const char* e = getenv("LD_ZPACK_STENCIL"); on = e ? atoi(e) != 0 : 1; }
    D3D12_SHADER_RESOURCE_VIEW_DESC sd = {0};
    sd.Format = DXGI_FORMAT_X32_TYPELESS_G8X24_UINT;
    sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    sd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    sd.Texture2D.MipLevels = 1;
    sd.Texture2D.PlaneSlice = 1;
    g.dev->lpVtbl->CreateShaderResourceView(
        g.dev, on ? tex : NULL, &sd, srv_cpu_write(slot));
}
static void uav_write_zdepth(u32 slot, ID3D12Resource* tex)
{
    D3D12_UNORDERED_ACCESS_VIEW_DESC ud = {0};
    ud.Format = DXGI_FORMAT_R32_FLOAT;
    ud.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
    g.dev->lpVtbl->CreateUnorderedAccessView(
        g.dev, tex, NULL, &ud, srv_cpu_write(slot));
}
static void uav_write_zpack(u32 slot, ID3D12Resource* tex)
{
    D3D12_UNORDERED_ACCESS_VIEW_DESC ud = {0};
    ud.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    ud.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
    g.dev->lpVtbl->CreateUnorderedAccessView(
        g.dev, tex, NULL, &ud, srv_cpu_write(slot));
}
/* SRV over the packed depth with the texture's remap: the pack holds the
 * guest bytes s[0..3] = A,R,G,B in channels 0..3, exactly what decode_texel
 * reads before remap_comp, so remap_comp's choice becomes a component mapping. */
static void srv_write_zpack(u32 slot, ID3D12Resource* tex, u32 remap)
{
    static const u32 out2comp[4] = { 1, 2, 3, 0 };
    u32 mapping[4];
    for (u32 out = 0; out < 4; out++) {
        const u32 comp = out2comp[out];
        const u32 op = (remap >> (8 + comp * 2)) & 3;
        const u32 sel = (remap >> (comp * 2)) & 3;
        mapping[out] = op == 0 ? 4 : op == 1 ? 5 : sel;
    }
    D3D12_SHADER_RESOURCE_VIEW_DESC sd = {0};
    sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    sd.Shader4ComponentMapping = mapping[0] | (mapping[1] << 3) |
                                 (mapping[2] << 6) | (mapping[3] << 9) | (1u << 12);
    sd.Texture2D.MipLevels = 1;
    g.dev->lpVtbl->CreateShaderResourceView(g.dev, tex, &sd, srv_cpu_write(slot));
}
static void zdepth_pack_create(u32 i, u32 w, u32 h);
static D3D12_GPU_DESCRIPTOR_HANDLE srv_table(const u32 slots[SRV_TABLE_SIZE])
{
    if (g.srv_ring_used >= SRV_RING_TABLES) {
        D3D12_GPU_DESCRIPTOR_HANDLE invalid = {0};
        return invalid;
    }
    const u32 base = g.srv_ring_used++ * SRV_TABLE_SIZE;
    D3D12_CPU_DESCRIPTOR_HANDLE dst;
    D3D12_CPU_DESCRIPTOR_HANDLE src[SRV_TABLE_SIZE];
    const UINT dst_size = SRV_TABLE_SIZE;
    g.srv_heap->lpVtbl->GetCPUDescriptorHandleForHeapStart(g.srv_heap, &dst);
    dst.ptr += (size_t)base * g.srv_step;
    for (u32 i = 0; i < SRV_TABLE_SIZE; i++)
        src[i] = srv_cpu(slots[i]);
    g.dev->lpVtbl->CopyDescriptors(
        g.dev, 1, &dst, &dst_size, SRV_TABLE_SIZE, src, NULL,
        D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    D3D12_GPU_DESCRIPTOR_HANDLE h;
    g.srv_heap->lpVtbl->GetGPUDescriptorHandleForHeapStart(g.srv_heap, &h);
    h.ptr += (u64)base * g.srv_step;
    return h;
}
static int depth_snapshot_descriptors(
    u32 zindex, D3D12_GPU_DESCRIPTOR_HANDLE* out_source,
    D3D12_GPU_DESCRIPTOR_HANDLE* out_destination)
{
    if (zindex >= MAX_SURFACES || g.srv_ring_used >= SRV_RING_TABLES)
        return 0;
    const u32 base = g.srv_ring_used++ * SRV_TABLE_SIZE;
    D3D12_CPU_DESCRIPTOR_HANDLE cpu;
    g.srv_heap->lpVtbl->GetCPUDescriptorHandleForHeapStart(
        g.srv_heap, &cpu);
    cpu.ptr += (size_t)base * g.srv_step;
    g.dev->lpVtbl->CopyDescriptorsSimple(
        g.dev, 1, cpu, srv_cpu(SRV_DEPTH_SOURCE_BASE + zindex),
        D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    cpu.ptr += g.srv_step;
    g.dev->lpVtbl->CopyDescriptorsSimple(
        g.dev, 1, cpu, srv_cpu(SRV_STENCIL_SOURCE_BASE + zindex),
        D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    cpu.ptr += g.srv_step;
    g.dev->lpVtbl->CopyDescriptorsSimple(
        g.dev, 1, cpu, srv_cpu(UAV_ZDEPTH_BASE + zindex),
        D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    cpu.ptr += g.srv_step;
    g.dev->lpVtbl->CopyDescriptorsSimple(
        g.dev, 1, cpu, srv_cpu(UAV_ZPACK_BASE + zindex),
        D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

    D3D12_GPU_DESCRIPTOR_HANDLE gpu;
    g.srv_heap->lpVtbl->GetGPUDescriptorHandleForHeapStart(
        g.srv_heap, &gpu);
    gpu.ptr += (u64)base * g.srv_step;
    *out_source = gpu;
    gpu.ptr += 2u * (u64)g.srv_step;
    *out_destination = gpu;
    return 1;
}
static D3D12_CPU_DESCRIPTOR_HANDLE smp_cpu(u32 slot)
{
    D3D12_CPU_DESCRIPTOR_HANDLE h;
    g.smp_cpu_heap->lpVtbl->GetCPUDescriptorHandleForHeapStart(g.smp_cpu_heap, &h);
    h.ptr += (size_t)slot * g.smp_step;
    return h;
}
static u32 sampler_slot(const rsx_dsp_texture* t, u64 key)
{
    key |= (u64)(u32)g_ups_fine << 58;
    for (u32 i = 0; i < g.n_samplers; i++)
        if (g.smp_keys[i] == key) return 1 + i;
    if (g.n_samplers >= SMP_CACHE_SLOTS) return SMP_DEFAULT;
    D3D12_SAMPLER_DESC sd = decode_sampler(t);
    const u32 slot = 1 + g.n_samplers;
    g.dev->lpVtbl->CreateSampler(g.dev, &sd, smp_cpu(slot));
    g.smp_keys[g.n_samplers++] = key;
    return slot;
}
static D3D12_GPU_DESCRIPTOR_HANDLE sampler_table(const u32 slots[SMP_TABLE_SIZE])
{
    for (u32 i = 0; i < g.smp_ring_used; i++) {
        if (memcmp(g.smp_ring_slots[i], slots, sizeof(g.smp_ring_slots[i])) == 0) {
            D3D12_GPU_DESCRIPTOR_HANDLE cached;
            g.smp_heap->lpVtbl->GetGPUDescriptorHandleForHeapStart(
                g.smp_heap, &cached);
            cached.ptr += (u64)(i * SMP_TABLE_SIZE) * g.smp_step;
            return cached;
        }
    }
    /* The caller preflights capacity before recording render-state commands,
     * because a command-list flush here would discard that state. */
    if (g.smp_ring_used >= SMP_RING_TABLES) {
        D3D12_GPU_DESCRIPTOR_HANDLE invalid = {0};
        return invalid;
    }
    const u32 base = g.smp_ring_used++ * SMP_TABLE_SIZE;
    memcpy(g.smp_ring_slots[base / SMP_TABLE_SIZE], slots,
           sizeof(g.smp_ring_slots[0]));
    D3D12_CPU_DESCRIPTOR_HANDLE dst;
    D3D12_CPU_DESCRIPTOR_HANDLE src[SMP_TABLE_SIZE];
    const UINT dst_size = SMP_TABLE_SIZE;
    g.smp_heap->lpVtbl->GetCPUDescriptorHandleForHeapStart(g.smp_heap, &dst);
    dst.ptr += (size_t)base * g.smp_step;
    for (u32 i = 0; i < SMP_TABLE_SIZE; i++)
        src[i] = smp_cpu(slots[i]);
    g.dev->lpVtbl->CopyDescriptors(
        g.dev, 1, &dst, &dst_size, SMP_TABLE_SIZE, src, NULL,
        D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER);
    D3D12_GPU_DESCRIPTOR_HANDLE h;
    g.smp_heap->lpVtbl->GetGPUDescriptorHandleForHeapStart(g.smp_heap, &h);
    h.ptr += (u64)base * g.smp_step;
    return h;
}

/* ---------------------------------------------------------------------------
 * helper threads: the bulk copies of a draw, off the RSX thread
 *
 * A direct draw (ld_direct_draw) leaves its vertex fetch here. The RSX thread
 * waits for all of it (ld_pool_join) wherever the title may take the guest
 * memory back or the GPU may read the result: before a submit, a semaphore
 * release, a reference, a report, a flip and a 2D copy. That is as much as
 * the real RSX promises a title; `get` alone never did.
 * LD_FETCH_THREADS=<n> (default 2; 0 = everything on the RSX thread).
 * -----------------------------------------------------------------------*/
#pragma comment(lib, "synchronization.lib")
#define LD_POOL_JOBS 1024u
#define LD_POOL_CHUNK 1024u          /* vertices in one job */
typedef struct {
    void (*fn)(void*, u32, u32); void* ctx;      /* rows [first, first + count), or: */
    rsx_vertex_range_attr attr[RSX_DSP_NUM_VERTEX_ATTR];
    u32 n_attr, first, count, total;
    u8* out;                                     /* vertex 0 of the draw */
    u64* hash; volatile LONG* changed;           /* in the store: what the piece was made from (rsx_geom_store.h) */
} ld_pool_job;
static ld_pool_job s_pool_job[LD_POOL_JOBS];
static __declspec(align(64)) volatile LONG s_pool_tail;
static __declspec(align(64)) volatile LONG s_pool_head;
static __declspec(align(64)) volatile LONG s_pool_done;
static __declspec(align(64)) volatile LONG s_pool_sleepers;
static LONG s_pool_joined;                       /* RSX thread: all before it are done */
static int s_pool_threads = -1;
static u64 s_pool_n_direct, s_pool_n_other, s_pool_n_join, s_pool_n_wait;

static int geom_same(const rsx_vertex_range_attr* attr, u32 n_attr, u32 first, u32 count, u64* was, volatile LONG* changed);
static void ld_pool_run(const ld_pool_job* j)
{
    if (j->fn) { j->fn(j->ctx, j->first, j->first + j->count); return; }
    if (j->hash && geom_same(j->attr, j->n_attr, j->first, j->count, j->hash, j->changed)) return;
    /* Built in the cache and copied out whole: upload memory is write
     * combined, and a vertex is written one attribute at a time. */
    __declspec(align(64)) u8 tmp[32 * RSX_DSP_NUM_VERTEX_ATTR * 16];
    const u32 stride = j->n_attr * 16u, step = sizeof tmp / stride;
    for (u32 at = 0; at < j->count; at += step) {
        const u32 n = j->count - at < step ? j->count - at : step;
        rsx_vertex_fetch_range(j->attr, j->n_attr, j->first + at, n, j->total, tmp);
        memcpy(j->out + (size_t)(j->first + at) * stride, tmp, (size_t)n * stride);
    }
}

static int ld_pool_take(void)
{
    LONG h = s_pool_head;
    while (h != s_pool_tail) {
        const LONG got = InterlockedCompareExchange(&s_pool_head, h + 1, h);
        if (got == h) {
            ld_pool_run(&s_pool_job[(u32)h % LD_POOL_JOBS]);
            InterlockedIncrement(&s_pool_done);
            return 1;
        }
        h = got;
    }
    return 0;
}

static DWORD WINAPI ld_pool_thread(LPVOID p)
{
    (void)p;
    /* Off the core kept for a title's sound mix, like its job workers. */
    const char* e = getenv("LD_FETCH_AFFINITY");
    if (!e) e = getenv("TM_JQ_AFFINITY");
    if (e) SetThreadAffinityMask(GetCurrentThread(), (DWORD_PTR)_strtoui64(e, NULL, 16));
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    const char* sp = getenv("LD_POOL_SPIN");      /* rounds of waiting awake before it sleeps */
    const u32 spins = sp ? (u32)atoi(sp) : 3000u;
    for (;;) {
        u32 spin = 0;
        while (ld_pool_take()) spin = 0;
        for (; spin < spins && s_pool_head == s_pool_tail; spin++) _mm_pause();   /* ~40 us */
        if (s_pool_head != s_pool_tail) continue;
        InterlockedIncrement(&s_pool_sleepers);
        LONG seen = s_pool_tail;
        if (s_pool_head == seen) WaitOnAddress(&s_pool_tail, &seen, sizeof seen, INFINITE);
        InterlockedDecrement(&s_pool_sleepers);
    }
}

static int ld_pool_on(void)
{
    if (s_pool_threads < 0) {
        const char* e = getenv("LD_FETCH_THREADS");
        int n = e ? atoi(e) : 2;
        if (n < 0) n = 0;
        if (n > 8) n = 8;
        for (int i = 0; i < n; i++) {
            HANDLE h = CreateThread(NULL, 0, ld_pool_thread, NULL, 0, NULL);
            if (h) CloseHandle(h); else { n = i; break; }
        }
        s_pool_threads = n;
        fprintf(stderr, "[live-draw] %d vertex fetch threads (LD_FETCH_THREADS)\n", n);
    }
    return s_pool_threads;
}

static u64 s_pool_epoch;                         /* between two of these the title leaves the memory of its draws alone */
static void ld_pool_drain(void);
static void ld_pool_join(void) { s_pool_epoch++; ld_pool_drain(); }
static void ld_pool_drain(void)
{
    const LONG tail = s_pool_tail;
    if (s_pool_joined == tail) return;
    s_pool_n_join++;
    while (ld_pool_take()) {}
    if (s_pool_done != tail) {
        s_pool_n_wait++;
        while (s_pool_done != tail) _mm_pause();
    }
    s_pool_joined = tail;
}

/* RSX thread only. The slot is free: everything before s_pool_joined is done. */
static ld_pool_job* ld_pool_slot(void)
{
    if ((u32)(s_pool_tail - s_pool_joined) >= LD_POOL_JOBS) ld_pool_drain();
    return &s_pool_job[(u32)s_pool_tail % LD_POOL_JOBS];
}

static void ld_pool_push(void)
{
    InterlockedIncrement(&s_pool_tail);
    if (s_pool_sleepers) WakeByAddressSingle((PVOID)&s_pool_tail);
}
/* For the small jobs of draws: a wake costs this thread more than such a job does, so a
 * sleeping helper is called only once some have piled up. ld_pool_join does what is left. */
extern volatile int g_ld_draw_memo;
static void ld_pool_push_lazy(void)
{
    /* Only this thread moves the tail, so a store is enough. A locked add would wait here until everything written to the upload memory before it is out.
     * A helper that goes to sleep in this moment may miss the job: the next one wakes it, and ld_pool_join does what is left. */
    const LONG tail = s_pool_tail + 1;
    __atomic_store_n(&s_pool_tail, tail, __ATOMIC_RELEASE);
    if (!s_pool_sleepers) return;
    const LONG waiting = tail - s_pool_head;
    if (!g_ld_draw_memo || waiting == 8 || waiting == 24 || waiting == 64) WakeByAddressSingle((PVOID)&s_pool_tail);
}

void rsx_live_draw_guest_sync(void) { ld_pool_join(); }

/* fn(ctx, begin, end) over [0, n) in pieces of `grain`, on this thread and the
 * helpers; returns when all of it is done. RSX thread only. */
void rsx_live_draw_parallel(void (*fn)(void*, u32, u32), void* ctx, u32 n, u32 grain)
{
    if (!g.ready || n <= grain || !ld_pool_on()) { fn(ctx, 0, n); return; }
    for (u32 at = 0; at < n; at += grain) {
        ld_pool_job* j = ld_pool_slot();
        j->fn = fn; j->ctx = ctx; j->first = at;
        j->count = n - at < grain ? n - at : grain;
        ld_pool_push();
    }
    ld_pool_join();
}

/* ---------------------------------------------------------------------------
 * command list submit/wait (simple synchronous model, like the harness)
 * -----------------------------------------------------------------------*/
static void ld_tex_done_with(ID3D12Resource* tex);
/* LD_FRAMES=2: one more frame may be under way. The present then does not wait for its own frame but for the
 * one before it, and the two take turns with everything the processor writes for the card (ld_flush_ahead). */
typedef struct {
    ID3D12Resource *upload, *vb, *ib, *cb, *ps_cb;
    u8 *upload_mapped, *vb_mapped, *cb_mapped, *ps_cb_mapped; void* ib_mapped;
    ID3D12DescriptorHeap *srv_heap, *smp_heap;
    ID3D12Resource* retired[MAX_RETIRED_TEXTURES]; u32 n_retired;
    u64 fence;
} ld_frame_set;
static ld_frame_set s_ld_set[2];
static u32 s_ld_set_now;                         /* whose buffers are in g: 0 or 1 */
static u32 ld_geom_store_bytes(void);
static void ld_geom_turn(void);                  /* rsx_geom_store.h: the card is through with the buffers of the set that is on */
static void ld_flush(ld_flush_reason reason)
{
    LD_SCOPE(LD_T_FLUSH);
    ld_pool_join();
#if defined(YZ_PERF_PROFILE)
    const LONGLONG flush_begin = ld_profile_qpc();
    g_ld_profile.total.flush_reason[reason]++;
    ld_profile_note_ring_highwater();
#else
    (void)reason;
#endif
    const HRESULT close_hr = g.list->lpVtbl->Close(g.list);
    if (FAILED(close_hr)) {
        fprintf(stderr,
                "[d3d-fail] command-list Close hr=0x%08lX frame=%u\n",
                (unsigned long)close_hr, g_ld_frames);
        ld_dump_dred("Close", close_hr);
        g.ready = 0;
        return;
    }
    ID3D12CommandList* lists[] = {(ID3D12CommandList*)g.list};
    g.queue->lpVtbl->ExecuteCommandLists(g.queue, 1, lists);
    const u64 v = ++g.fence_value;
    const HRESULT signal_hr =
        g.queue->lpVtbl->Signal(g.queue, g.fence, v);
    if (FAILED(signal_hr)) {
        fprintf(stderr,
                "[d3d-fail] queue Signal hr=0x%08lX frame=%u\n",
                (unsigned long)signal_hr, g_ld_frames);
        ld_dump_dred("Signal", signal_hr);
        g.ready = 0;
        return;
    }
    const u64 completed = g.fence->lpVtbl->GetCompletedValue(g.fence);
    if (completed == UINT64_MAX) {
        fprintf(stderr,
                "[d3d-fail] device removed before fence wait frame=%u\n",
                g_ld_frames);
        ld_dump_dred("GetCompletedValue", DXGI_ERROR_DEVICE_REMOVED);
        g.ready = 0;
        return;
    }
    if (!rsx_fence_ready(1, completed, v)) {
        HRESULT event_hr;
        DWORD wait_result;
        DWORD wait_error;
        u64 after;
        HRESULT wait_hr;
#if defined(YZ_PERF_PROFILE)
        LONGLONG wait_begin;
        u64 wait_ticks;
        wait_begin = ld_profile_qpc();
#endif
        event_hr = g.fence->lpVtbl->SetEventOnCompletion(
            g.fence, v, g.fence_event);
        if (FAILED(event_hr)) {
            fprintf(stderr,
                    "[d3d-fail] fence SetEventOnCompletion "
                    "hr=0x%08lX frame=%u\n",
                    (unsigned long)event_hr, g_ld_frames);
            ld_dump_dred("SetEventOnCompletion", event_hr);
            g.ready = 0;
            return;
        }
        const uint64_t ft_w0 = PS3_FT_ON() ? ps3_ft_now() : 0;
        wait_result = WaitForSingleObject(g.fence_event, INFINITE);
        if (ft_w0) ps3_ft_span(PS3_FT_GPU_WAIT, 0, reason == LD_FLUSH_PRESENT, (uint32_t)reason, ft_w0, ps3_ft_now());
        wait_error =
            wait_result == WAIT_FAILED ? GetLastError() : ERROR_SUCCESS;
#if defined(YZ_PERF_PROFILE)
        wait_ticks = (u64)(ld_profile_qpc() - wait_begin);
        g_ld_profile.total.fence_wait_qpc += wait_ticks;
        g_ld_profile.total.fence_reason_qpc[reason] += wait_ticks;
#endif
        after = g.fence->lpVtbl->GetCompletedValue(g.fence);
        if (!rsx_fence_ready(
                wait_result == WAIT_OBJECT_0, after, v)) {
            fprintf(stderr,
                    "[d3d-fail] fence wait result=0x%08lX "
                    "error=%lu completed=%llu required=%llu frame=%u\n",
                    (unsigned long)wait_result,
                    (unsigned long)wait_error,
                    (unsigned long long)after,
                    (unsigned long long)v,
                    g_ld_frames);
            wait_hr = E_FAIL;
            if (wait_result == WAIT_FAILED &&
                wait_error != ERROR_SUCCESS)
                wait_hr = HRESULT_FROM_WIN32(wait_error);
            else if (after == UINT64_MAX)
                wait_hr = DXGI_ERROR_DEVICE_REMOVED;
            ld_dump_dred("FenceWait", wait_hr);
            g.ready = 0;
            return;
        }
    }
    ld_drain_info_queue("flush");
    /* Dynamic guest textures can replace a cached D3D resource while an
     * earlier draw in this command list still references the old one.  The
     * fence above is the first safe point at which those old resources may be
     * released. */
    for (u32 i = 0; i < g.n_retired_textures; i++)
        ld_tex_done_with(g.retired_textures[i]);
    g.n_retired_textures = 0;
    for (u32 k = 0; k < 2u; k++) {               /* LD_FRAMES=2: the frame before is over too */
        for (u32 i = 0; i < s_ld_set[k].n_retired; i++) ld_tex_done_with(s_ld_set[k].retired[i]);
        s_ld_set[k].n_retired = 0;
    }
    g.alloc->lpVtbl->Reset(g.alloc);
    g.list->lpVtbl->Reset(g.list, g.alloc, NULL);
    g_ld_list_epoch++;
    g.upload_used = 0;
    ld_geom_turn();
#if defined(YZ_PERF_PROFILE)
    const u64 flush_ticks = (u64)(ld_profile_qpc() - flush_begin);
    g_ld_profile.total.flush_qpc += flush_ticks;
    g_ld_profile.total.flush_reason_qpc[reason] += flush_ticks;
#endif
}

/* LD_SUBMIT_DRAWS=<n> (default 0 = off; 256 is the value tried): hand the GPU
 * what has been recorded every n draws, without waiting for it.
 *
 * Off by default. It works as intended -- Twisted Metal's match went from 3
 * to 7-8 presented frames a second -- and the presented frames came out
 * half-composited (run89). Every ring here is recycled only behind a waiting
 * flush, so this does not look like a GPU-side race; the walker simply got
 * faster, and that title's main-memory composite is only complete when the
 * walker reaches the upload late enough (the same failure as presenting at
 * each flip). See GCM_BLIT_WAIT_JOBS_MS in cellGcmSys.c.
 *
 * ld_flush is the only place commands reach the GPU, and it waits for them.
 * So a scene was recorded in full with the GPU idle, and then the walker sat
 * in the flush with the CPU idle while the GPU executed all of it -- once per
 * present, or, with the NV3089 round trip, once per scene at the read-back
 * (~12-20 ms each in Twisted Metal). Submitting as the scene goes lets the
 * two overlap: by the time something has to wait, most of the scene is done.
 *
 * A submit closes and executes the list, signals the fence, and reopens the
 * list on another allocator; the one just used cannot be reset until its
 * commands have run. Nothing else changes hands: the rings, the retired
 * resources and the upload space are still recycled only by ld_flush, whose
 * wait on the newest fence value covers every earlier submit. With no free
 * allocator the submit is skipped. Call only between draws: the reopened
 * list has no state, and every draw, clear and copy sets its own. */
#define LD_SUBMIT_ALLOCATORS 24
static ID3D12CommandAllocator* s_submit_alloc[LD_SUBMIT_ALLOCATORS];
static u64 s_submit_fence[LD_SUBMIT_ALLOCATORS];
static u32 s_submit_current;
static u64 s_submit_done, s_submit_skipped;

static int ld_submit_every(void)
{
    static int n = -1;
    if (n < 0) {
        const char* e = getenv("LD_SUBMIT_DRAWS");
        n = e ? atoi(e) : 0;
        if (n < 0) n = 0;
        fprintf(stderr, "[submit] LD_SUBMIT_DRAWS=%d: %s\n", n,
                n ? "recorded commands go to the GPU every that many draws, without waiting"
                  : "commands reach the GPU only at a waiting flush (legacy)");
    }
    return n;
}

static void ld_submit_nowait(void)
{
    if (!g.ready) return;
    if (!s_submit_alloc[0]) { s_submit_alloc[0] = g.alloc; s_submit_current = 0; }
    /* An allocator whose commands have all run (or that was never used). */
    const u64 completed = g.fence->lpVtbl->GetCompletedValue(g.fence);
    u32 pick = LD_SUBMIT_ALLOCATORS;
    for (u32 i = 0; i < LD_SUBMIT_ALLOCATORS && pick == LD_SUBMIT_ALLOCATORS; i++) {
        if (i == s_submit_current) continue;
        if (!s_submit_alloc[i]) {
            if (FAILED(g.dev->lpVtbl->CreateCommandAllocator(g.dev, D3D12_COMMAND_LIST_TYPE_DIRECT,
                    &IID_ID3D12CommandAllocator, (void**)&s_submit_alloc[i]))) {
                s_submit_alloc[i] = NULL;
                continue;
            }
            s_submit_fence[i] = 0;
        }
        if (s_submit_fence[i] <= completed) pick = i;
    }
    ld_pool_join();
    if (pick == LD_SUBMIT_ALLOCATORS) { s_submit_skipped++; return; }   /* GPU is behind: keep recording */
    if (FAILED(s_submit_alloc[pick]->lpVtbl->Reset(s_submit_alloc[pick]))) { s_submit_skipped++; return; }
    if (FAILED(g.list->lpVtbl->Close(g.list))) {
        fprintf(stderr, "[d3d-fail] command-list Close (submit) frame=%u\n", g_ld_frames);
        g.ready = 0;
        return;
    }
    ID3D12CommandList* lists[] = {(ID3D12CommandList*)g.list};
    g.queue->lpVtbl->ExecuteCommandLists(g.queue, 1, lists);
    const u64 v = ++g.fence_value;
    g.queue->lpVtbl->Signal(g.queue, g.fence, v);
    s_submit_fence[s_submit_current] = v;
    s_submit_current = pick;
    g.alloc = s_submit_alloc[pick];          /* ld_flush resets and reuses g.alloc */
    g.list->lpVtbl->Reset(g.list, g.alloc, NULL);
    g_ld_list_epoch++;
    s_submit_done++;
    if (s_submit_done == 1u || (s_submit_done & 0x3FFFu) == 0)
        fprintf(stderr, "[submit] frame %u: %llu early submits, %llu skipped (no free allocator)\n",
                g_ld_frames, (unsigned long long)s_submit_done,
                (unsigned long long)s_submit_skipped);
}

/* ---- LD_FRAMES=2 ---- */
static int ld_wait_for(u64 v)                    /* until the card has passed v; 0 = it is lost */
{
    if (g.fence->lpVtbl->GetCompletedValue(g.fence) >= v) return 1;
    const uint64_t from = PS3_FT_ON() ? ps3_ft_now() : 0;
    if (FAILED(g.fence->lpVtbl->SetEventOnCompletion(g.fence, v, g.fence_event))) { g.ready = 0; return 0; }
    WaitForSingleObject(g.fence_event, INFINITE);
    if (from) ps3_ft_span(PS3_FT_GPU_WAIT, 0, 1, (uint32_t)LD_FLUSH_PRESENT, from, ps3_ft_now());
    const u64 now = g.fence->lpVtbl->GetCompletedValue(g.fence);
    if (now >= v && now != UINT64_MAX) return 1;
    fprintf(stderr, "[d3d-fail] wait for %llu, the card is at %llu, frame=%u\n", (unsigned long long)v, (unsigned long long)now, g_ld_frames);
    ld_dump_dred("FenceWait", DXGI_ERROR_DEVICE_REMOVED); g.ready = 0; return 0;
}
/* Nothing handed to the card is still running: before something that every frame uses is written or released. */
static void ld_idle(void) { if (g.ready) ld_wait_for(g.fence_value); }

static void ld_set_take(ld_frame_set* t, int in)
{
#define LD_ONE(m) do { if (in) g.m = t->m; else t->m = g.m; } while (0)
    LD_ONE(upload); LD_ONE(vb); LD_ONE(ib); LD_ONE(cb); LD_ONE(ps_cb); LD_ONE(srv_heap); LD_ONE(smp_heap);
    LD_ONE(upload_mapped); LD_ONE(cb_mapped); LD_ONE(ps_cb_mapped);
#undef LD_ONE
    if (in) { g.vb_mapped = (void*)t->vb_mapped; g.ib_mapped = t->ib_mapped; }
    else { t->vb_mapped = (u8*)g.vb_mapped; t->ib_mapped = (void*)g.ib_mapped; }
}
static int ld_set_buffer(ID3D12Resource* like, ID3D12Resource** out, void** map)
{
    D3D12_RESOURCE_DESC d; D3D12_HEAP_PROPERTIES hp = {0}; const D3D12_RANGE none = {0, 0};
    like->lpVtbl->GetDesc(like, &d); hp.Type = D3D12_HEAP_TYPE_UPLOAD;
    return SUCCEEDED(g.dev->lpVtbl->CreateCommittedResource(g.dev, &hp, D3D12_HEAP_FLAG_NONE, &d,
               D3D12_RESOURCE_STATE_GENERIC_READ, NULL, &IID_ID3D12Resource, (void**)out)) &&
           SUCCEEDED((*out)->lpVtbl->Map(*out, 0, &none, map));
}
static void ld_set_drop(ld_frame_set* t)
{
    ID3D12Resource** const r[] = { &t->upload, &t->vb, &t->ib, &t->cb, &t->ps_cb };
    for (u32 i = 0; i < 5; i++) if (*r[i]) { (*r[i])->lpVtbl->Release(*r[i]); *r[i] = NULL; }
    if (t->srv_heap) t->srv_heap->lpVtbl->Release(t->srv_heap);
    if (t->smp_heap) t->smp_heap->lpVtbl->Release(t->smp_heap);
    memset(t, 0, sizeof *t);
}
static int ld_set_make(ld_frame_set* t)
{
    D3D12_DESCRIPTOR_HEAP_DESC a = {0}, b = {0};
    a.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV; a.NumDescriptors = SRV_RING_TABLES * SRV_TABLE_SIZE; a.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    b.Type = D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER; b.NumDescriptors = SMP_RING_TABLES * SMP_TABLE_SIZE; b.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    const int ok = ld_set_buffer(g.upload, &t->upload, (void**)&t->upload_mapped) && ld_set_buffer(g.vb, &t->vb, (void**)&t->vb_mapped) &&
        ld_set_buffer(g.ib, &t->ib, &t->ib_mapped) && ld_set_buffer(g.cb, &t->cb, (void**)&t->cb_mapped) &&
        (!g.ps_cb || ld_set_buffer(g.ps_cb, &t->ps_cb, (void**)&t->ps_cb_mapped)) &&
        SUCCEEDED(g.dev->lpVtbl->CreateDescriptorHeap(g.dev, &a, &IID_ID3D12DescriptorHeap, (void**)&t->srv_heap)) &&
        SUCCEEDED(g.dev->lpVtbl->CreateDescriptorHeap(g.dev, &b, &IID_ID3D12DescriptorHeap, (void**)&t->smp_heap));
    if (!ok) ld_set_drop(t);
    return ok;
}
/* In place of ld_flush(LD_FLUSH_PRESENT). 0 = not possible now: the caller waits as before. Every other flush
 * still waits for all there is, so what is recycled behind one of those needs no thought. What the present
 * itself changes from frame to frame (overlay, film, window size) calls ld_idle first. */
static int ld_flush_ahead(void)
{
    static int on = -1;
    if (on < 0) {
        const char* e = getenv("LD_FRAMES"); on = e && atoi(e) >= 2;
        fprintf(stderr, "[submit] LD_FRAMES=%d: a present waits for %s\n", on ? 2 : 1, on ? "the frame before it" : "its own frame");
    }
    if (!on || !g.ready) return 0;
    if (!s_ld_set[1].upload && !ld_set_make(&s_ld_set[1])) { on = 0; fprintf(stderr, "[submit] no room for a second frame's buffers\n"); return 0; }
    const u64 before = g.fence_value;
    ld_submit_nowait();
    if (!g.ready) return 1;
    if (g.fence_value == before) return 0;       /* no free allocator */
    ld_frame_set* t = &s_ld_set[s_ld_set_now];
    ld_set_take(t, 0);
    t->fence = g.fence_value; t->n_retired = g.n_retired_textures;
    memcpy(t->retired, g.retired_textures, sizeof t->retired[0] * t->n_retired); g.n_retired_textures = 0;
    s_ld_set_now ^= 1u; t = &s_ld_set[s_ld_set_now];
    ld_set_take(t, 1);
    if (!ld_wait_for(t->fence)) return 1;
    ld_drain_info_queue("flush");
    for (u32 i = 0; i < t->n_retired; i++) ld_tex_done_with(t->retired[i]);
    t->n_retired = 0;
    g.upload_used = g.vb_used = g.ib_used = g.cb_used = g.ps_cb_used = g.srv_ring_used = g.smp_ring_used = 0; g_ld_ring_epoch++;
    ld_geom_turn();
    return 1;
}

/* Public wrapper for the RSX SET_REFERENCE / sync fence: block until the GPU
 * has finished all queued draws (mirrors RPCS3 nv406e::set_reference's sync(),
 * RSXThread.cpp), so the game's REF poll advances only after the GPU has really
 * caught up. Without it our async consumer writes REF instantly and races ahead
 * of real GPU time (measured: ours skips the fence wait RPCS3 performs). Gated
 * at the call site by RSX_FENCE_SYNC. */
void rsx_live_draw_flush(void)
{
    if (g.ready) ld_flush(LD_FLUSH_GUEST_REFERENCE);
}

static void retire_texture(ID3D12Resource* tex)
{
    if (!tex) return;
    if (g.n_retired_textures >= MAX_RETIRED_TEXTURES)
        ld_flush(LD_FLUSH_RETIRE_QUEUE);
    g.retired_textures[g.n_retired_textures++] = tex;
    ld_profile_note_ring_highwater();
}

/* ---------------------------------------------------------------------------
 * texture upload (single-level + mip)
 * -----------------------------------------------------------------------*/
static u32 log2_u32(u32 v) { u32 n = 0; while (v > 1) { v >>= 1; n++; } return n; }
static u32 morton_index(u32 x, u32 y, u32 lw, u32 lh)
{
    u32 idx = 0, shift = 0;
    while (lw || lh) {
        if (lw) { idx |= (x & 1) << shift; x >>= 1; shift++; lw--; }
        if (lh) { idx |= (y & 1) << shift; y >>= 1; shift++; lh--; }
    }
    return idx;
}
static u8 remap_comp(const u8 s[4], u32 remap, u32 comp)
{
    const u32 op  = (remap >> (8 + comp * 2)) & 3;
    const u32 sel = (remap >> (comp * 2)) & 3;
    if (op == 0) return 0;
    if (op == 1) return 255;
    return s[sel];
}
static void decode_texel(u32 base_fmt, const u8* p, u32 remap, u8 d[4])
{
    u8 s[4];
    switch (base_fmt) {
    /* B8 is one channel. Broadcasting it to alpha as well is arguably more
     * faithful (the YUV movie combine shader samples each plane's .w), but
     * DO NOT do it until the USM decode actually fills those planes: while
     * they are empty it only makes the garbage VISIBLE, putting green noise
     * behind the title screen and every other movie-backed UI. Tried
     * 2026-09-01, reverted the same session. See ydkj-live-draw-rebuild. */
    case TEX_FMT_B8: s[0] = 255; s[1] = s[2] = s[3] = p[0]; break;
    case TEX_FMT_A4R4G4B4: {
        const u16 v = (u16)((p[0] << 8) | p[1]);
        s[0] = (u8)(((v >> 12) & 0xF) * 17); s[1] = (u8)(((v >> 8) & 0xF) * 17);
        s[2] = (u8)(((v >> 4) & 0xF) * 17);  s[3] = (u8)((v & 0xF) * 17); break;
    }
    case TEX_FMT_A1R5G5B5: {
        const u16 v = (u16)((p[0] << 8) | p[1]);
        /* LD_FORCE_A1_OPAQUE=1: experiment, not a fix. A PS1 15-bit pixel uses
         * the top bit as a semi-transparency FLAG, and it is clear for ordinary
         * opaque pixels -- so decoding it as A1R5G5B5 alpha gives alpha=0 for
         * essentially the whole framebuffer. If the pipeline then blends on
         * source alpha, every pixel is discarded and the surface reads black,
         * which is exactly what LD_SURF_DUMP reports for all nine surfaces.
         * This flips alpha to opaque so that theory can be tested in one run
         * instead of argued about. */
        { static int fo = -1;
          if (fo < 0) fo = getenv("LD_FORCE_A1_OPAQUE") ? 1 : 0;
          s[0] = fo ? 255 : ((v & 0x8000) ? 255 : 0); }
        s[1] = (u8)(((v >> 10) & 0x1F) * 255 / 31);
        s[2] = (u8)(((v >> 5) & 0x1F) * 255 / 31);
        s[3] = (u8)((v & 0x1F) * 255 / 31); break;
    }
    case TEX_FMT_R5G6B5: {
        const u16 v = (u16)((p[0] << 8) | p[1]);
        s[0] = 255;
        s[1] = (u8)(((v >> 11) & 0x1F) * 255 / 31);
        s[2] = (u8)(((v >> 5) & 0x3F) * 255 / 63);
        s[3] = (u8)((v & 0x1F) * 255 / 31); break;
    }
    case TEX_FMT_G8B8:
        s[0] = 255;
        s[1] = s[2] = p[0];
        s[3] = p[1];
        break;
    case RSX_TEX_FMT_W16Z16Y16X16_FLOAT: {
        /* Four big-endian halves, X Y Z W -> R G B A. Values are linear and
         * may exceed 1.0 (these are render targets), so clamp rather than
         * wrap. Decoded to 8-bit because the cache is RGBA8 throughout. */
        for (int c = 0; c < 4; c++) {
            const u16 hbits = (u16)((p[c * 2] << 8) | p[c * 2 + 1]);
            const int  exp  = (hbits >> 10) & 0x1F;
            const int  man  = hbits & 0x3FF;
            float f;
            if (exp == 0)        f = (float)man * (1.0f / 16384.0f) * (1.0f / 64.0f);
            else if (exp == 31)  f = 1.0f;
            else {
                float m = 1.0f + (float)man / 1024.0f;
                int   e = exp - 15;
                while (e > 0) { m *= 2.0f; e--; }
                while (e < 0) { m *= 0.5f; e++; }
                f = m;
            }
            if (hbits & 0x8000) f = 0.0f;   /* negative -> clamp to zero */
            if (f > 1.0f) f = 1.0f;
            /* s[] is A,R,G,B; the halves arrive X,Y,Z,W = R,G,B,A. */
            const u8 v = (u8)(f * 255.0f + 0.5f);
            if (c == 3) s[0] = v; else s[c + 1] = v;
        }
        break;
    }
    case RSX_TEX_FMT_Y16X16_FLOAT: {
        /* Two big-endian halves. Twisted Metal's sky tint is a 1024x1 LUT in
         * this format; undecoded it was bound as white. The halves are read
         * as RPCS3 presents them (first -> A and G, second -> R and B, its
         * { RED, GREEN, RED, GREEN } ARGB vector); the texture's own remap
         * then picks from those. Clamped to 8 bits like the four-half
         * format above: the cache is RGBA8 throughout. */
        u8 v[2];
        for (int c = 0; c < 2; c++) {
            const u16 hbits = (u16)((p[c * 2] << 8) | p[c * 2 + 1]);
            const int  exp  = (hbits >> 10) & 0x1F;
            const int  man  = hbits & 0x3FF;
            float f;
            if (exp == 0)        f = (float)man * (1.0f / 16384.0f) * (1.0f / 64.0f);
            else if (exp == 31)  f = 1.0f;
            else {
                float m = 1.0f + (float)man / 1024.0f;
                int   e = exp - 15;
                while (e > 0) { m *= 2.0f; e--; }
                while (e < 0) { m *= 0.5f; e++; }
                f = m;
            }
            if (hbits & 0x8000) f = 0.0f;
            if (f > 1.0f) f = 1.0f;
            v[c] = (u8)(f * 255.0f + 0.5f);
        }
        s[0] = v[0]; s[1] = v[1]; s[2] = v[0]; s[3] = v[1];
        break;
    }
    case TEX_FMT_DEPTH24_D8: s[0] = 255; s[1] = s[2] = s[3] = p[0]; break;
    default: s[0] = p[0]; s[1] = p[1]; s[2] = p[2]; s[3] = p[3]; break;
    }
    d[0] = remap_comp(s, remap, 1);
    d[1] = remap_comp(s, remap, 2);
    d[2] = remap_comp(s, remap, 3);
    d[3] = remap_comp(s, remap, 0);
}

/* The parts of a swizzled index for each column and each row: index(x, y) = xt[x] | yt[y].
 * RSX thread only; the tables hold until the next call. */
static void ld_morton_axes(u32 w, u32 h, const u32** xt, const u32** yt)
{
    static u32 tx[4096], ty[4096], have_w, have_h;
    if (have_w != w || have_h != h) {
        const u32 lw = log2_u32(w), lh = log2_u32(h);
        for (u32 x = 0; x < w; x++) tx[x] = morton_index(x, 0, lw, lh);
        for (u32 y = 0; y < h; y++) ty[y] = morton_index(0, y, lw, lh);
        have_w = w; have_h = h;
    }
    *xt = tx; *yt = ty;
}

/* One level to RGBA8, texel by texel. */
static void decode_level_plain(u32 fmt, const u8* src, int linear, u32 pitch, u32 texel,
                               u32 remap, u32 w, u32 h, u8* out)
{
    const u32 lw = log2_u32(w), lh = log2_u32(h);
    for (u32 y = 0; y < h; y++)
        for (u32 x = 0; x < w; x++)
            decode_texel(fmt, linear ? src + (size_t)y * pitch + (size_t)x * texel
                                     : src + (size_t)morton_index(x, y, lw, lh) * texel,
                         remap, out + ((size_t)y * w + x) * 4);
}

/* The same result, faster: A8R8G8B8 four texels at a time, the swizzle from tables.
 * LD_TEX_PLAIN=1 = the plain one; LD_TEX_VERIFY=1 = both, compared. */
static void decode_level(u32 fmt, const u8* src, int linear, u32 pitch, u32 texel,
                         u32 remap, u32 w, u32 h, u8* out)
{
    static int mode = -1;
    if (mode < 0) mode = getenv("LD_TEX_PLAIN") ? 1 : getenv("LD_TEX_VERIFY") ? 2 : 0;
    if (mode == 1) { decode_level_plain(fmt, src, linear, pitch, texel, remap, w, h, out); return; }
    const u32 *xt = NULL, *yt = NULL;
    if (!linear) ld_morton_axes(w, h, &xt, &yt);
    const int argb = fmt == TEX_FMT_A8R8G8B8;
    __declspec(align(16)) u8 pick[16], ones[16];
    static const u8 comp[4] = {1, 2, 3, 0};
    for (u32 i = 0; i < 16; i++) {
        const u32 op = (remap >> (8 + comp[i & 3] * 2)) & 3, sel = (remap >> (comp[i & 3] * 2)) & 3;
        pick[i] = op < 2 ? 0x80u : (u8)((i & ~3u) + sel);
        ones[i] = op == 1 ? 0xFFu : 0u;
    }
    const __m128i mp = _mm_load_si128((const __m128i*)pick), mo = _mm_load_si128((const __m128i*)ones);
    if (argb && !linear && w > 1 && h > 1) {
        /* four texels in a row are a 2x2 square */
        for (u32 y = 0; y < h; y += 2) {
            u8* d = out + (size_t)y * w * 4;
            const u8* s = src + (size_t)yt[y] * 4;
            for (u32 x = 0; x < w; x += 2) {
                const __m128i v = _mm_or_si128(_mm_shuffle_epi8(
                    _mm_loadu_si128((const __m128i*)(s + (size_t)xt[x] * 4)), mp), mo);
                _mm_storel_epi64((__m128i*)(d + x * 4), v);
                _mm_storel_epi64((__m128i*)(d + ((size_t)w + x) * 4), _mm_unpackhi_epi64(v, v));
            }
        }
    } else {
        for (u32 y = 0; y < h; y++) {
            u8* d = out + (size_t)y * w * 4;
            const u8* s = linear ? src + (size_t)y * pitch : src + (size_t)yt[y] * texel;
            u32 x = 0;
            if (argb && linear)
                for (; x + 4 <= w; x += 4)
                    _mm_storeu_si128((__m128i*)(d + x * 4), _mm_or_si128(_mm_shuffle_epi8(
                        _mm_loadu_si128((const __m128i*)(s + x * 4)), mp), mo));
            for (; x < w; x++)
                decode_texel(fmt, s + (size_t)(linear ? x : xt[x]) * texel, remap, d + x * 4);
        }
    }
    if (mode == 2) {
        static u32 n, bad;
        u8* o = (u8*)malloc((size_t)w * h * 4);
        if (o) {
            decode_level_plain(fmt, src, linear, pitch, texel, remap, w, h, o);
            if (memcmp(o, out, (size_t)w * h * 4)) bad++;
            if ((++n & (n - 1u)) == 0 || (bad && bad < 5))
                fprintf(stderr, "[tex-verify] %u levels, %u different (last fmt=0x%02X %ux%u linear=%d)\n",
                        n, bad, fmt, w, h, linear);
            free(o);
        }
    }
}

typedef struct { u32 w, h; const u8* data; u32 row_bytes, rows; } tex_level_t;

/* Texture bytes go through one upload buffer, empty again after each flush. A title that streams
 * its textures can fill it within a frame; what did not fit was left out, and the texture kept what
 * its memory held before (another texture: pink roads in Twisted Metal), for good, since its source
 * did not change any more. Now a draw that finds it nearly full flushes first (ld_upload_room), and
 * a texture cut short all the same is made again the next frame.
 * LD_UPLOAD_MB=<n>: a smaller buffer, to try this; LD_UPLOAD_ROOM=0: the old behaviour. */
static int s_ld_tex_short;
static u32 ld_upload_size(void)
{
    static u32 n;
    if (!n) { const char* e = getenv("LD_UPLOAD_MB"); const int mb = e ? atoi(e) : 0; n = mb > 0 && mb < 64 ? (u32)mb << 20 : UPLOAD_SIZE; }
    return n;
}
static int ld_upload_fixed(void)
{
    static int on = -1;
    if (on < 0) { const char* e = getenv("LD_UPLOAD_ROOM"); on = !(e && *e == '0'); }
    return on;
}
static void ld_upload_room(void)
{
    if (!ld_upload_fixed() || g.upload_used <= ld_upload_size() / 2u) return;
    static u32 n;
    if (PS3_LOG_FIRST(n, 8)) fprintf(stderr, "[tex-upload] %u MB in frame %u: flushed\n", g.upload_used >> 20, g_ld_frames);
    ld_flush(LD_FLUSH_VERTEX_RING);
}

/* Where the plain 2D textures live. A committed resource of its own costs ~0.23 ms each
 * and the first frames of a match want ~200, so they are cut out of 16 MB heaps instead,
 * and a texture that was replaced (its content changed) is kept for the next one of the
 * same shape. LD_TEX_ALLOC=0 = a committed resource each. RSX thread only. */
#define LD_TEX_HEAP  (16u << 20)
#define LD_TEX_FREE  64u
typedef struct { u32 fmt, w, h, mips, bytes; } ld_tex_shape;
static const GUID s_ld_tex_shape_id = {0x5c1d0a31, 0x7e02, 0x4c55, {0x9a, 0x10, 0x35, 0x6e, 0x21, 0x80, 0x44, 0x01}};
static const GUID s_ld_tex_heap_id  = {0x5c1d0a31, 0x7e02, 0x4c55, {0x9a, 0x10, 0x35, 0x6e, 0x21, 0x80, 0x44, 0x02}};
static struct { ID3D12Resource* tex; ld_tex_shape shape; } s_ld_tex_free[LD_TEX_FREE];
static u32 s_ld_tex_n_free;
static u64 s_ld_tex_free_bytes;

static ID3D12Resource* ld_tex_place(const D3D12_RESOURCE_DESC* rd)
{
    static int on = -1;
    if (on < 0) { const char* e = getenv("LD_TEX_ALLOC"); on = !(e && *e == '0'); }
    if (!on) return NULL;
    ID3D12Resource* tex = NULL;
    ld_tex_shape k = { (u32)rd->Format, (u32)rd->Width, rd->Height, rd->MipLevels, 0 };
    for (u32 i = 0; i < s_ld_tex_n_free; i++) {
        const ld_tex_shape* f = &s_ld_tex_free[i].shape;
        if (f->fmt != k.fmt || f->w != k.w || f->h != k.h || f->mips != k.mips) continue;
        tex = s_ld_tex_free[i].tex;
        s_ld_tex_free_bytes -= f->bytes;
        s_ld_tex_n_free--;
        memmove(&s_ld_tex_free[i], &s_ld_tex_free[i + 1], (s_ld_tex_n_free - i) * sizeof s_ld_tex_free[0]);
        D3D12_RESOURCE_BARRIER b = {0};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; b.Transition.pResource = tex;
        b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        b.Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        b.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
        g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);
        return tex;
    }
    static ID3D12Heap* heap; static u64 used;
    D3D12_RESOURCE_ALLOCATION_INFO info = {0};
    g.dev->lpVtbl->GetResourceAllocationInfo(g.dev, &info, 0, 1, rd);
    if (!info.SizeInBytes || info.SizeInBytes > LD_TEX_HEAP / 2 || !info.Alignment ||
        info.Alignment > D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT) return NULL;
    u64 at = (used + info.Alignment - 1) & ~(info.Alignment - 1);
    if (!heap || at + info.SizeInBytes > LD_TEX_HEAP) {
        /* the textures in the old one keep it alive */
        if (heap) heap->lpVtbl->Release(heap);
        heap = NULL; at = 0;
        D3D12_HEAP_DESC hd = {0};
        hd.SizeInBytes = LD_TEX_HEAP; hd.Properties.Type = D3D12_HEAP_TYPE_DEFAULT;
        hd.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES | D3D12_HEAP_FLAG_CREATE_NOT_ZEROED;
        if (FAILED(g.dev->lpVtbl->CreateHeap(g.dev, &hd, &IID_ID3D12Heap, (void**)&heap))) {
            hd.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES;     /* before Windows 10 2004 */
            if (FAILED(g.dev->lpVtbl->CreateHeap(g.dev, &hd, &IID_ID3D12Heap, (void**)&heap))) { heap = NULL; return NULL; }
        }
    }
    if (FAILED(g.dev->lpVtbl->CreatePlacedResource(g.dev, heap, at, rd, D3D12_RESOURCE_STATE_COPY_DEST, NULL,
                                                   &IID_ID3D12Resource, (void**)&tex))) return NULL;
    used = at + info.SizeInBytes;
    k.bytes = (u32)info.SizeInBytes;
    tex->lpVtbl->SetPrivateDataInterface(tex, &s_ld_tex_heap_id, (IUnknown*)heap);
    tex->lpVtbl->SetPrivateData(tex, &s_ld_tex_shape_id, sizeof k, &k);
    return tex;
}

/* The GPU no longer uses it: keep it for the next texture of its shape, or let it go. */
static void ld_tex_done_with(ID3D12Resource* tex)
{
    ld_tex_shape k; UINT n = sizeof k;
    if (FAILED(tex->lpVtbl->GetPrivateData(tex, &s_ld_tex_shape_id, &n, &k)) || n != sizeof k) {
        tex->lpVtbl->Release(tex);
        return;
    }
    while (s_ld_tex_n_free && (s_ld_tex_n_free == LD_TEX_FREE || s_ld_tex_free_bytes + k.bytes > (64u << 20))) {
        s_ld_tex_free[0].tex->lpVtbl->Release(s_ld_tex_free[0].tex);
        s_ld_tex_free_bytes -= s_ld_tex_free[0].shape.bytes;
        memmove(&s_ld_tex_free[0], &s_ld_tex_free[1], --s_ld_tex_n_free * sizeof s_ld_tex_free[0]);
    }
    s_ld_tex_free[s_ld_tex_n_free].tex = tex;
    s_ld_tex_free[s_ld_tex_n_free++].shape = k;
    s_ld_tex_free_bytes += k.bytes;
}

static ID3D12Resource* create_texture_mipped(DXGI_FORMAT fmt, const tex_level_t* lv, u32 n)
{
    if (n == 0) return NULL;
    D3D12_HEAP_PROPERTIES hp = {0}; hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC rd = {0};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rd.Width = lv[0].w; rd.Height = lv[0].h; rd.DepthOrArraySize = 1;
    rd.MipLevels = (u16)n; rd.Format = fmt; rd.SampleDesc.Count = 1;
    ID3D12Resource* tex = NULL;
    { LD_SCOPE(LD_T_ALLOC); tex = ld_tex_place(&rd); }
    if (!tex && FAILED(g.dev->lpVtbl->CreateCommittedResource(g.dev, &hp, D3D12_HEAP_FLAG_NONE, &rd,
                                                      D3D12_RESOURCE_STATE_COPY_DEST, NULL,
                                                      &IID_ID3D12Resource, (void**)&tex)))
        return NULL;
    for (u32 m = 0; m < n; m++) {
        const u32 pitch = (lv[m].row_bytes + 255) & ~255u;
        const u32 start = (g.upload_used + 511) & ~511u;
        if ((u64)start + (u64)pitch * lv[m].rows > ld_upload_size()) {
            static u32 miss;
            if (PS3_LOG_FIRST(miss, 8)) fprintf(stderr, "[tex-upload] full in frame %u: %ux%u without levels %u..%u\n", g_ld_frames, lv[0].w, lv[0].h, m, n - 1u);
            s_ld_tex_short = 1;
            break;
        }
        for (u32 y = 0; y < lv[m].rows; y++)
            memcpy(g.upload_mapped + start + (size_t)y * pitch,
                   lv[m].data + (size_t)y * lv[m].row_bytes, lv[m].row_bytes);
        D3D12_TEXTURE_COPY_LOCATION src = {0}, dst = {0};
        src.pResource = g.upload; src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        src.PlacedFootprint.Offset = start;
        src.PlacedFootprint.Footprint.Format = fmt;
        src.PlacedFootprint.Footprint.Width = lv[m].w;
        src.PlacedFootprint.Footprint.Height = lv[m].h;
        src.PlacedFootprint.Footprint.Depth = 1;
        src.PlacedFootprint.Footprint.RowPitch = pitch;
        dst.pResource = tex; dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst.SubresourceIndex = m;
        g.list->lpVtbl->CopyTextureRegion(g.list, &dst, 0, 0, 0, &src, NULL);
        g.upload_used = start + pitch * lv[m].rows;
#if defined(YZ_PERF_PROFILE)
        g_ld_profile.total.texture_upload_bytes +=
            (u64)pitch * lv[m].rows;
#endif
        ld_profile_note_ring_highwater();
    }
    D3D12_RESOURCE_BARRIER b = {0};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; b.Transition.pResource = tex;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);
    return tex;
}

/* Cubemap faces are stored face-major in guest memory. D3D12 subresources use
 * that same order: face * mip_count + mip. */
static ID3D12Resource* create_texture_cube(
    DXGI_FORMAT fmt, const tex_level_t* lv, u32 n_mips)
{
    if (!n_mips) return NULL;
    D3D12_HEAP_PROPERTIES hp = {0}; hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC rd = {0};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rd.Width = lv[0].w; rd.Height = lv[0].h; rd.DepthOrArraySize = 6;
    rd.MipLevels = (u16)n_mips; rd.Format = fmt; rd.SampleDesc.Count = 1;
    ID3D12Resource* tex = NULL;
    if (FAILED(g.dev->lpVtbl->CreateCommittedResource(
            g.dev, &hp, D3D12_HEAP_FLAG_NONE, &rd,
            D3D12_RESOURCE_STATE_COPY_DEST, NULL,
            &IID_ID3D12Resource, (void**)&tex)))
        return NULL;
    for (u32 face = 0; face < 6; face++) {
        for (u32 mip = 0; mip < n_mips; mip++) {
            const tex_level_t* level = &lv[face * n_mips + mip];
            const u32 pitch = (level->row_bytes + 255) & ~255u;
            const u32 start = (g.upload_used + 511) & ~511u;
            if ((u64)start + (u64)pitch * level->rows > UPLOAD_SIZE) {
                tex->lpVtbl->Release(tex);
                return NULL;
            }
            for (u32 y = 0; y < level->rows; y++)
                memcpy(g.upload_mapped + start + (size_t)y * pitch,
                       level->data + (size_t)y * level->row_bytes,
                       level->row_bytes);
            D3D12_TEXTURE_COPY_LOCATION src = {0}, dst = {0};
            src.pResource = g.upload;
            src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            src.PlacedFootprint.Offset = start;
            src.PlacedFootprint.Footprint.Format = fmt;
            src.PlacedFootprint.Footprint.Width = level->w;
            src.PlacedFootprint.Footprint.Height = level->h;
            src.PlacedFootprint.Footprint.Depth = 1;
            src.PlacedFootprint.Footprint.RowPitch = pitch;
            dst.pResource = tex;
            dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            dst.SubresourceIndex = face * n_mips + mip;
            g.list->lpVtbl->CopyTextureRegion(
                g.list, &dst, 0, 0, 0, &src, NULL);
            g.upload_used = start + pitch * level->rows;
#if defined(YZ_PERF_PROFILE)
            g_ld_profile.total.texture_upload_bytes +=
                (u64)pitch * level->rows;
#endif
            ld_profile_note_ring_highwater();
        }
    }
    D3D12_RESOURCE_BARRIER b = {0};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = tex;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);
    return tex;
}

/* A volume texture, RGBA8, one level: every slice uploaded in one copy. */
static ID3D12Resource* create_texture_3d_rgba(const u8* rgba, u32 w, u32 h, u32 d)
{
    D3D12_HEAP_PROPERTIES hp = {0}; hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC rd = {0};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE3D;
    rd.Width = w; rd.Height = h; rd.DepthOrArraySize = (u16)d;
    rd.MipLevels = 1; rd.Format = DXGI_FORMAT_R8G8B8A8_UNORM; rd.SampleDesc.Count = 1;
    ID3D12Resource* tex = NULL;
    const u32 row = w * 4u, pitch = (row + 255) & ~255u;
    const u32 start = (g.upload_used + 511) & ~511u;
    if ((u64)start + (u64)pitch * h * d > UPLOAD_SIZE) return NULL;
    if (FAILED(g.dev->lpVtbl->CreateCommittedResource(
            g.dev, &hp, D3D12_HEAP_FLAG_NONE, &rd,
            D3D12_RESOURCE_STATE_COPY_DEST, NULL,
            &IID_ID3D12Resource, (void**)&tex)))
        return NULL;
    for (u32 z = 0; z < d; z++)
        for (u32 y = 0; y < h; y++)
            memcpy(g.upload_mapped + start + ((size_t)z * h + y) * pitch,
                   rgba + ((size_t)z * h + y) * row, row);
    D3D12_TEXTURE_COPY_LOCATION src = {0}, dst = {0};
    src.pResource = g.upload;
    src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    src.PlacedFootprint.Offset = start;
    src.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    src.PlacedFootprint.Footprint.Width = w;
    src.PlacedFootprint.Footprint.Height = h;
    src.PlacedFootprint.Footprint.Depth = d;
    src.PlacedFootprint.Footprint.RowPitch = pitch;
    dst.pResource = tex;
    dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    dst.SubresourceIndex = 0;
    g.list->lpVtbl->CopyTextureRegion(g.list, &dst, 0, 0, 0, &src, NULL);
    g.upload_used = start + pitch * h * d;
    ld_profile_note_ring_highwater();
    D3D12_RESOURCE_BARRIER b = {0};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = tex;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);
    return tex;
}

static ID3D12Resource* create_texture_rgba(const u8* rgba, u32 w, u32 h)
{
    tex_level_t lv = { w, h, rgba, w * 4, h };
    return create_texture_mipped(DXGI_FORMAT_R8G8B8A8_UNORM, &lv, 1);
}

static u32 texture_source_span(const rsx_dsp_texture* t)
{
    const u32 base_fmt = t->format & TEX_FMT_BASE_MASK & ~(u32)TEX_FMT_UNNORM;
    const int linear = (t->format & TEX_FMT_LINEAR) != 0;
    u32 texel_size = 0, block_size = 0;
    switch (base_fmt) {
    case TEX_FMT_DXT1:  block_size = 8; break;
    case TEX_FMT_DXT23:
    case TEX_FMT_DXT45: block_size = 16; break;
    case TEX_FMT_B8: texel_size = 1; break;
    case TEX_FMT_A4R4G4B4:
    case TEX_FMT_A1R5G5B5:
    case TEX_FMT_R5G6B5:
    case TEX_FMT_G8B8: texel_size = 2; break;
    case RSX_TEX_FMT_W16Z16Y16X16_FLOAT: texel_size = 8; break;
    case RSX_TEX_FMT_Y16X16_FLOAT:
    case TEX_FMT_A8R8G8B8:
    case TEX_FMT_DEPTH24_D8: texel_size = 4; break;
    default: return 0;
    }
    if (!t->width || !t->height || t->width > 4096 || t->height > 4096 ||
        !(t->dimension == 2 || (t->dimension == 1 && t->height == 1)))   /* 1D: one row, see decode_guest_texture */
        return 0;
    u32 n_mips = t->mipmaps ? t->mipmaps : 1;
    if (n_mips > 14) n_mips = 14;
    /* A pitch-linear (LN) texture cannot carry a mip chain -- the RSX samples
     * only its base level and ignores the mipmap count in SET_TEXTURE_FORMAT.
     * Honouring that count instead walks `off += pitch * mh` through whatever
     * guest memory follows the base image and builds every lower level out of
     * it, and a minified draw then samples that garbage.
     *
     * Cherry-picked by hand from flow/live-draw 3f4bdb9, where flOw's EULA
     * showed "banded olive stripes with a ghosted second copy of the page".
     * Twisted Metal binds PS1 VRAM pitch-linear (fmt 0xE2/0xE1 carry
     * TEX_FMT_LINEAR) and shows banded green/magenta stripes, which is the same
     * symptom on the same mechanism. */
    if (linear) n_mips = 1;
    if (t->cubemap && block_size) {
        n_mips = 1;
        for (u32 d = (t->width < t->height ? t->width : t->height) / 4;
             d > 1; d >>= 1)
            n_mips++;
        if (t->mipmaps && n_mips > t->mipmaps)
            n_mips = t->mipmaps;
        if (n_mips > 14) n_mips = 14;
    }
    u32 mw = t->width, mh = t->height, span = 0;
    for (u32 m = 0; m < n_mips; m++) {
        if (block_size)
            span += ((mw + 3) / 4) * block_size * ((mh + 3) / 4);
        else {
            const u32 pitch = (m == 0 && linear && t->pitch)
                ? t->pitch : mw * texel_size;
            span += pitch * mh;
        }
        if (mw == 1 && mh == 1) break;
        mw = mw > 1 ? mw >> 1 : 1;
        mh = mh > 1 ? mh >> 1 : 1;
    }
    if (!t->cubemap) return span;
    /* RSX cube layout (as RPCS3 uploads it): each face holds the FULL mip
     * chain the format register names, down to 1x1 (a DXT level is at least
     * one block), and every face starts on a 128-byte boundary. The decode
     * paths take face_span = span / 6, so this stride decides where faces
     * 1..5 are read. The old sum stopped the DXT chain at 4x4 and did not
     * align: faces 1..5 came from the wrong place -> Twisted Metal's
     * environment reflections glowed white on rims, black on hoods.
     * LD_CUBE_OLD=1 restores the old stride. */
    static int cube_old = -1;
    if (cube_old < 0) cube_old = getenv("LD_CUBE_OLD") ? 1 : 0;
    if (cube_old) return span * 6;
    u32 full = t->mipmaps ? t->mipmaps : 1;
    if (full > 14) full = 14;
    if (linear) full = 1;
    u32 face = 0;
    mw = t->width; mh = t->height;
    for (u32 m = 0; m < full; m++) {
        if (block_size)
            face += ((mw + 3) / 4) * block_size * ((mh + 3) / 4);
        else {
            const u32 pitch = (m == 0 && linear && t->pitch)
                ? t->pitch : mw * texel_size;
            face += pitch * mh;
        }
        if (mw == 1 && mh == 1) break;
        mw = mw > 1 ? mw >> 1 : 1;
        mh = mh > 1 ? mh >> 1 : 1;
    }
    face = (face + 127u) & ~127u;
    { static u32 n;
      if (PS3_LOG_FIRST(n, 12))
          fprintf(stderr, "[cube] 0x%08X fmt=0x%02X %ux%u mips=%u face stride %u (old %u)\n",
                  t->offset, t->format, t->width, t->height, t->mipmaps, face, span); }
    return face * 6;
}

static u64 texture_bytes_hash(const u8* src, u32 span);
static u64 texture_content_hash(const rsx_dsp_texture* t, int* readable)
{
    LD_SCOPE(LD_T_HASH);
    const u32 span = texture_source_span(t);
    const u8* src = span ? guest_ptr(t->location, t->offset, span) : NULL;
    if (!src) {
        *readable = 0;
        return 0;
    }
    /* LD_TEXSRC_DBG=1: is the guest data there AT ALL?
     *
     * "Draws execute, forced green fills the screen, the sampled texture is
     * black" keeps arriving as the same question, and the decoded-RGBA dump
     * cannot answer it: that dump lives on the uncompressed path, so a DXT
     * texture -- which is most of a real game's atlas -- never reaches it.
     * Counting non-zero SOURCE bytes covers every format and separates "the
     * upload never happened" from "decode ate it". */
    { static int ts = -1; static int tsn = 0;
      if (ts < 0) ts = getenv("LD_TEXSRC_DBG") ? 1 : 0;
      if (ts && tsn < 16) {
          u32 nz = 0;
          for (u32 q = 0; q < span; q++) if (src[q]) nz++;
          char head[80]; int hn = 0;
          for (u32 q = 0; q < 16 && q < span; q++)
              hn += snprintf(head + hn, sizeof head - hn, "%02X", src[q]);
          fprintf(stderr, "[tex-src] loc=%u off=0x%08X %ux%u fmt=0x%02X mips=%u"
                          " remap=0x%08X filter=0x%08X head=%s"
                          " span=%u nonzero=%u\n",
                  t->location, t->offset, t->width, t->height,
                  t->format & 0xFF, t->mipmaps, t->remap, t->filter, head,
                  span, nz);
          fflush(stderr);
          tsn++;
      } }

    *readable = 1;
    return texture_bytes_hash(src, span);
}
/* One hash per cached texture per presented frame.  Word-at-a-time FNV is
 * deliberately cheap; this is a mutation detector, not a content ID. */
static u64 texture_bytes_hash(const u8* src, u32 span)
{
    u64 hash = 1469598103934665603ull;
    u32 i = 0;
    if (span >= 256) {
        /* Eight interleaved lanes: one lane waits out the multiply's latency
         * on every word. */
        u64 lane[8];
        for (u32 k = 0; k < 8; k++) lane[k] = hash + k;
        for (; i + 64 <= span; i += 64) {
            u64 w[8];
            memcpy(w, src + i, sizeof(w));
            for (u32 k = 0; k < 8; k++)
                lane[k] = (lane[k] ^ w[k]) * 1099511628211ull;
        }
        for (u32 k = 0; k < 8; k++) {
            hash ^= lane[k] ^ (lane[k] >> 32);
            hash *= 1099511628211ull;
        }
    }
    for (; i + 8 <= span; i += 8) {
        u64 word;
        memcpy(&word, src + i, sizeof(word));
        hash ^= word;
        hash *= 1099511628211ull;
    }
    for (; i < span; i++) {
        hash ^= src[i];
        hash *= 1099511628211ull;
    }
    return hash;
}

/* One cache line in 32 of a texture's source: enough to notice another texture
 * loaded over it, at a fraction of the memory reads (the full hash was ~1.4 ms
 * of a Twisted Metal frame). 0 = small or unreadable: hash all of it. */
#define LD_TEX_SAMPLE_MIN 16384u
static u64 texture_sample_hash(const rsx_dsp_texture* t)
{
    const u32 span = texture_source_span(t);
    if (span < LD_TEX_SAMPLE_MIN) return 0;
    const u8* src = guest_ptr(t->location, t->offset, span);
    if (!src) return 0;
    u64 hash = 1469598103934665603ull;
    for (u32 i = 0; i + 64u <= span; i += 2048u) {
        u64 w[8];
        memcpy(w, src + i, sizeof(w));
        u64 a = w[0] * 0x9E3779B97F4A7C15ull ^ w[1], b = w[2] * 0xC2B2AE3D27D4EB4Full ^ w[3];
        a ^= w[4] * 0x165667B19E3779F9ull; b ^= w[5];
        a = (a ^ (a >> 29)) + w[6]; b = (b ^ (b >> 31)) + w[7] * 0x9E3779B97F4A7C15ull;
        hash = (hash ^ a ^ (b << 1 | b >> 63)) * 1099511628211ull;
        hash ^= hash >> 32;
    }
    return hash | 1u;
}
/* LD_TEX_FULLHASH=1: hash all of every texture every frame (the old way). */
static int ld_tex_sampling(void)
{
    static int on = -1;
    if (on < 0) { const char* e = getenv("LD_TEX_FULLHASH"); on = !(e && atoi(e)); }
    return on;
}

/* The full hash that a texture gets once in eight frames although its sample is the same (texture_srv_slot) read
 * some 1.2 ms of memory a frame on the RSX thread. A thread of its own does it: asked for in one frame, the answer
 * is looked at in the next ones, and only "different" makes the RSX thread hash and decode. LD_TEX_CHECK=0: as before. */
enum { TCHK_IDLE = 0, TCHK_ASKED, TCHK_DIFFERENT };
static struct { volatile LONG state; const u8* src; u32 span; u64 expect; } s_tchk[MAX_TEXTURES];
static u32 s_tchk_q[MAX_TEXTURES];               /* a texture is in it once at most */
static volatile LONG s_tchk_put, s_tchk_go;      /* written; and shown to the thread, once a frame */
static DWORD WINAPI tchk_thread(LPVOID unused)
{
    (void)unused;
    const char* e = getenv("TM_JQ_AFFINITY");    /* off the core of a title's sound mix */
    if (e) SetThreadAffinityMask(GetCurrentThread(), (DWORD_PTR)_strtoui64(e, NULL, 16));
    for (LONG at = 0;;) {
        LONG seen = ReadAcquire(&s_tchk_go);
        if (at == seen) { WaitOnAddress(&s_tchk_go, &seen, sizeof seen, INFINITE); continue; }
        for (; at != seen; at++) {
            const u32 i = s_tchk_q[(u32)at % MAX_TEXTURES];
            WriteRelease(&s_tchk[i].state, texture_bytes_hash(s_tchk[i].src, s_tchk[i].span) == s_tchk[i].expect ? TCHK_IDLE : TCHK_DIFFERENT);
        }
    }
}
/* 1 = the thread has it (or still had it); 0 = hash it here. */
static int tchk_ask(u32 i, const rsx_dsp_texture* t, u64 expect)
{
    static int on = -1;
    if (on < 0) {
        const char* e = getenv("LD_TEX_CHECK"); on = !(e && *e == '0');
        if (on) { HANDLE h = CreateThread(NULL, 0, tchk_thread, NULL, 0, NULL); if (h) CloseHandle(h); else on = 0; }
    }
    if (!on || i >= MAX_TEXTURES) return 0;
    const LONG st = ReadAcquire(&s_tchk[i].state);
    if (st == TCHK_ASKED) return 1;
    const u32 span = texture_source_span(t);
    const u8* src = span ? guest_ptr(t->location, t->offset, span) : NULL;
    if (!src) return 0;
    s_tchk[i].src = src; s_tchk[i].span = span; s_tchk[i].expect = expect;
    WriteRelease(&s_tchk[i].state, TCHK_ASKED);
    s_tchk_q[(u32)s_tchk_put % MAX_TEXTURES] = i; s_tchk_put++;
    return 1;
}
static int tchk_different(u32 i, u64 expect)      /* the answer to a question about this very content */
{
    if (i >= MAX_TEXTURES || ReadAcquire(&s_tchk[i].state) != TCHK_DIFFERENT) return 0;
    const int is = s_tchk[i].expect == expect;
    WriteRelease(&s_tchk[i].state, TCHK_IDLE); return is;
}
static void tchk_frame(void) { if (s_tchk_go != s_tchk_put) { WriteRelease(&s_tchk_go, s_tchk_put); WakeByAddressSingle((PVOID)&s_tchk_go); } }

/* Units the fragment program must declare Texture3D: SET_TEXTURE_FORMAT
 * dimension 3 with a depth. LD_TEX_NO_3D=1 leaves them 2D (first slice only,
 * which decodes to nothing and binds white: the old behaviour). */
static int ld_tex_is_volume(const rsx_dsp_texture* t)
{
    static int off = -1;
    if (off < 0) off = getenv("LD_TEX_NO_3D") ? 1 : 0;
    return !off && t->enabled && t->dimension == 3 && !t->cubemap && t->depth > 1 &&
           t->width && t->height && t->width <= 1024 && t->height <= 1024 && t->depth <= 512;
}

/* A volume texture, level 0 only, as RGBA8. Uncompressed formats, swizzled
 * (3D Morton order, power-of-two sizes) or linear (slice after slice). The
 * effects' 3D noise (a 64x64xN A8R8G8B8 volume in Twisted Metal's match)
 * was rejected here and bound white: flat coloured squares. Anything this
 * cannot decode gets a white 1x1x1 volume, so the unit, declared Texture3D,
 * always holds a 3D view. */
static ID3D12Resource* decode_guest_texture_3d(const rsx_dsp_texture* t, u32 remap)
{
    const u32 base_fmt = t->format & TEX_FMT_BASE_MASK & ~(u32)TEX_FMT_UNNORM;
    const int linear = (t->format & TEX_FMT_LINEAR) != 0;
    const u32 w = t->width, h = t->height, d = t->depth;
    u32 texel_size = 0;
    switch (base_fmt) {
    case TEX_FMT_B8: texel_size = 1; break;
    case TEX_FMT_A4R4G4B4:
    case TEX_FMT_A1R5G5B5:
    case TEX_FMT_R5G6B5:
    case TEX_FMT_G8B8: texel_size = 2; break;
    case TEX_FMT_A8R8G8B8:
    case RSX_TEX_FMT_Y16X16_FLOAT: texel_size = 4; break;
    case RSX_TEX_FMT_W16Z16Y16X16_FLOAT: texel_size = 8; break;
    default: break;
    }
    const int pow2 = !(w & (w - 1)) && !(h & (h - 1)) && !(d & (d - 1));
    const u32 pitch = (linear && t->pitch) ? t->pitch : w * texel_size;
    const u8* src = NULL;
    if (texel_size && (linear || pow2))
        src = guest_ptr(t->location, t->offset, linear ? pitch * h * d : w * h * d * texel_size);
    u8* rgba = src ? (u8*)malloc((size_t)w * h * d * 4) : NULL;
    if (!rgba) {
        static u32 n;
        if (PS3_LOG_FIRST(n, 8))
            fprintf(stderr, "[texture-3d] cannot decode %u:0x%08X fmt=0x%02X %ux%ux%u: white volume\n",
                    t->location, t->offset, t->format, w, h, d);
        static const u8 white[4] = { 255, 255, 255, 255 };
        return create_texture_3d_rgba(white, 1, 1, 1);
    }
    u32 lw = 0, lh = 0, ld = 0;
    while ((1u << lw) < w) lw++;
    while ((1u << lh) < h) lh++;
    while ((1u << ld) < d) ld++;
    for (u32 z = 0; z < d; z++)
        for (u32 y = 0; y < h; y++)
            for (u32 x = 0; x < w; x++) {
                const u8* px = linear
                    ? src + ((size_t)z * h + y) * pitch + (size_t)x * texel_size
                    : src + (size_t)rsx_swizzle_offset_3d(x, y, z, lw, lh, ld) * texel_size;
                decode_texel(base_fmt, px, remap, rgba + (((size_t)z * h + y) * w + x) * 4);
            }
    ID3D12Resource* tex = create_texture_3d_rgba(rgba, w, h, d);
    free(rgba);
    { static u32 n;
      if (PS3_LOG_FIRST(n, 8))
          fprintf(stderr, "[texture-3d] %u:0x%08X fmt=0x%02X %ux%ux%u %s -> %s\n",
                  t->location, t->offset, t->format, w, h, d, linear ? "linear" : "swizzled",
                  tex ? "Texture3D" : "FAILED"); }
    return tex;
}

/* Half-float textures (W16_Z16_Y16_X16_FLOAT, Y16_X16_FLOAT; 2D) as RGBA16F,
 * bit for bit. The 8-bit path below clamps to 0..1: Twisted Metal's sky haze
 * is a 1024x1 table of log2 factors, all negative, which it turned into 0 =
 * no haze at all, a near-black red sky. LD_TEX_FLOAT8=1 = the old path. */
static ID3D12Resource* decode_guest_texture_half(const rsx_dsp_texture* t, u32 remap,
                                                 const u8* src, u32 n_mips, int linear, int four)
{
    const u32 texel = four ? 8u : 4u;
    u16* px[14] = {0};
    tex_level_t levels[14];
    u32 mw = t->width, mh = t->height, off = 0, n = 0;
    int oom = 0;
    for (u32 m = 0; m < n_mips; m++) {
        const u32 pitch = (m == 0 && linear && t->pitch) ? t->pitch : mw * texel;
        px[n] = (u16*)malloc((size_t)mw * mh * 8);
        if (!px[n]) { oom = 1; break; }
        const u32 *xt = NULL, *yt = NULL;
        if (!linear) ld_morton_axes(mw, mh, &xt, &yt);
        for (u32 y = 0; y < mh; y++)
            for (u32 x = 0; x < mw; x++) {
                const u8* p = src + off + (linear
                    ? (size_t)y * pitch + (size_t)x * texel
                    : (size_t)(xt[x] | yt[y]) * texel);
                #define LD_H(i) (u16)((p[(i) * 2] << 8) | p[(i) * 2 + 1])
                u16 s[4];                       /* A, R, G, B, as decode_texel */
                if (four) { s[1] = LD_H(0); s[2] = LD_H(1); s[3] = LD_H(2); s[0] = LD_H(3); }
                else      { s[0] = s[2] = LD_H(0); s[1] = s[3] = LD_H(1); }
                #undef LD_H
                static const u8 comp[4] = {1, 2, 3, 0};
                u16* d = px[n] + ((size_t)y * mw + x) * 4;
                for (u32 c = 0; c < 4; c++) {
                    const u32 op = (remap >> (8 + comp[c] * 2)) & 3;
                    d[c] = op == 0 ? 0u : op == 1 ? 0x3C00u : s[(remap >> (comp[c] * 2)) & 3];
                }
            }
        levels[n].w = mw; levels[n].h = mh; levels[n].data = (const u8*)px[n];
        levels[n].row_bytes = mw * 8; levels[n].rows = mh;
        n++;
        off += pitch * mh;
        if (mw == 1 && mh == 1) break;
        mw = mw > 1 ? mw >> 1 : 1;
        mh = mh > 1 ? mh >> 1 : 1;
    }
    ID3D12Resource* tex = (!oom && n)
        ? create_texture_mipped(DXGI_FORMAT_R16G16B16A16_FLOAT, levels, n) : NULL;
    for (u32 m = 0; m < n; m++) free(px[m]);
    return tex;
}

static ID3D12Resource* decode_guest_texture(const rsx_dsp_texture* t, u32 remap)
{
    if (ld_tex_is_volume(t))
        return decode_guest_texture_3d(t, remap);
    const u32 base_fmt = t->format & TEX_FMT_BASE_MASK & ~(u32)TEX_FMT_UNNORM;
    const int linear = (t->format & TEX_FMT_LINEAR) != 0;
    const u32 w = t->width, h = t->height;
    /* A 1D texture (dimension 1, height 1: colour ramps for materials and
     * effects) decodes as a 2D texture one row high; its shader samples it
     * with any second coordinate and gets that row. Rejecting it bound white:
     * Twisted Metal's tyres and many effects came out white or as flat
     * coloured squares. LD_TEX_NO_1D=1 rejects them again. */
    static int no_1d = -1;
    if (no_1d < 0) no_1d = getenv("LD_TEX_NO_1D") ? 1 : 0;
    const int dim_ok = t->dimension == 2 || (t->dimension == 1 && h == 1 && !no_1d);
    if (!w || !h || w > 4096 || h > 4096 || !dim_ok || (t->dimension == 1 && t->cubemap))
        return NULL;
    u32 n_mips = t->mipmaps ? t->mipmaps : 1;
    if (n_mips > 14) n_mips = 14;
    /* A pitch-linear (LN) texture cannot carry a mip chain -- the RSX samples
     * only its base level and ignores the mipmap count in SET_TEXTURE_FORMAT.
     * Honouring that count instead walks `off += pitch * mh` through whatever
     * guest memory follows the base image and builds every lower level out of
     * it, and a minified draw then samples that garbage.
     *
     * Cherry-picked by hand from flow/live-draw 3f4bdb9, where flOw's EULA
     * showed "banded olive stripes with a ghosted second copy of the page".
     * Twisted Metal binds PS1 VRAM pitch-linear (fmt 0xE2/0xE1 carry
     * TEX_FMT_LINEAR) and shows banded green/magenta stripes, which is the same
     * symptom on the same mechanism. */
    if (linear) n_mips = 1;

    if (base_fmt == TEX_FMT_DXT1 || base_fmt == TEX_FMT_DXT23 ||
        base_fmt == TEX_FMT_DXT45) {
        const DXGI_FORMAT dxgi = base_fmt == TEX_FMT_DXT1 ? DXGI_FORMAT_BC1_UNORM
                               : base_fmt == TEX_FMT_DXT23 ? DXGI_FORMAT_BC2_UNORM
                                                           : DXGI_FORMAT_BC3_UNORM;
        const u32 block = base_fmt == TEX_FMT_DXT1 ? 8 : 16;
        const u32 total = texture_source_span(t);
        const u8* src = guest_ptr(t->location, t->offset, total);
        if (!src) return NULL;
        /* LD_CUBE_DUMP=<dir>: raw guest bytes of each DXT cube, once per address. */
        if (t->cubemap) { static const char* cd = (const char*)-1; static u32 dumped[16]; static u32 nd;
          if (cd == (const char*)-1) cd = getenv("LD_CUBE_DUMP");
          int seen = 0; for (u32 i = 0; i < nd; i++) seen |= dumped[i] == t->offset;
          if (cd && !seen && nd < 16) { dumped[nd++] = t->offset;
            char fn[MAX_PATH]; snprintf(fn, sizeof fn, "%s/cube_%08X_f%02X_%ux%u_m%u_r%04X.bin", cd,
                t->offset, t->format & 0xFF, w, h, t->mipmaps, t->remap & 0xFFFF);
            FILE* f = fopen(fn, "wb"); if (f) { fwrite(src, 1, total, f); fclose(f); } } }
        if (t->cubemap) {
            n_mips = 1;
            for (u32 d = (w < h ? w : h) / 4; d > 1; d >>= 1)
                n_mips++;
            if (t->mipmaps && n_mips > t->mipmaps)
                n_mips = t->mipmaps;
            if (n_mips > 14) n_mips = 14;
            const u32 face_span = total / 6;
            tex_level_t cube_levels[6 * 14];
            u32 level = 0;
            for (u32 face = 0; face < 6; face++) {
                u32 mw = w, mh = h, off = 0;
                for (u32 mip = 0; mip < n_mips; mip++) {
                    const u32 bw = (mw + 3) / 4, bh = (mh + 3) / 4;
                    cube_levels[level].w = (mw + 3) & ~3u;
                    cube_levels[level].h = (mh + 3) & ~3u;
                    cube_levels[level].data =
                        src + (size_t)face * face_span + off;
                    cube_levels[level].row_bytes = bw * block;
                    cube_levels[level].rows = bh;
                    level++;
                    off += bw * block * bh;
                    mw = mw > 1 ? mw >> 1 : 1;
                    mh = mh > 1 ? mh >> 1 : 1;
                }
            }
            return create_texture_cube(dxgi, cube_levels, n_mips);
        }
        tex_level_t levels[14];
        u32 mw = w, mh = h, off = 0, n = 0;
        for (u32 m = 0; m < n_mips; m++) {
            const u32 bw = (mw + 3) / 4, bh = (mh + 3) / 4;
            levels[n].w = (mw + 3) & ~3u;
            levels[n].h = (mh + 3) & ~3u;
            levels[n].data = src + off;
            levels[n].row_bytes = bw * block;
            levels[n].rows = bh;
            n++;
            off += bw * block * bh;
            if (mw == 1 && mh == 1) break;
            mw = mw > 1 ? mw >> 1 : 1;
            mh = mh > 1 ? mh >> 1 : 1;
        }
        return create_texture_mipped(dxgi, levels, n);
    }

    u32 texel_size;
    switch (base_fmt) {
    case TEX_FMT_B8: texel_size = 1; break;
    case TEX_FMT_A4R4G4B4:
    case TEX_FMT_A1R5G5B5:
    case TEX_FMT_R5G6B5:
    case TEX_FMT_G8B8: texel_size = 2; break;
    case TEX_FMT_A8R8G8B8:
    case RSX_TEX_FMT_Y16X16_FLOAT:
    case TEX_FMT_DEPTH24_D8: texel_size = 4; break;
    case RSX_TEX_FMT_W16Z16Y16X16_FLOAT: texel_size = 8; break;
    default: return NULL;
    }
    if (!linear && ((w & (w - 1)) || (h & (h - 1)))) return NULL;
    const u32 span = texture_source_span(t);
    const u8* src = guest_ptr(t->location, t->offset, span);
    if (!src) return NULL;
    if (!t->cubemap && (base_fmt == RSX_TEX_FMT_W16Z16Y16X16_FLOAT ||
                        base_fmt == RSX_TEX_FMT_Y16X16_FLOAT)) {
        static int f8 = -1;
        if (f8 < 0) f8 = getenv("LD_TEX_FLOAT8") ? 1 : 0;
        if (!f8)
            return decode_guest_texture_half(t, remap, src, n_mips, linear,
                                             base_fmt == RSX_TEX_FMT_W16Z16Y16X16_FLOAT);
    }

    if (t->cubemap) {
        u32 available_mips = 1;
        for (u32 mw = w, mh = h; mw > 1 || mh > 1; available_mips++) {
            mw = mw > 1 ? mw >> 1 : 1;
            mh = mh > 1 ? mh >> 1 : 1;
        }
        if (n_mips > available_mips) n_mips = available_mips;
        const u32 face_span = span / 6;
        u8* rgba[6 * 14] = {0};
        tex_level_t cube_levels[6 * 14];
        u32 level = 0;
        int oom = 0;
        for (u32 face = 0; face < 6 && !oom; face++) {
            u32 mw = w, mh = h, off = 0;
            for (u32 mip = 0; mip < n_mips; mip++) {
                const u32 pitch = (mip == 0 && linear && t->pitch)
                    ? t->pitch : mw * texel_size;
                rgba[level] = (u8*)malloc((size_t)mw * mh * 4);
                if (!rgba[level]) {
                    oom = 1;
                    break;
                }
                const u32 lw = log2_u32(mw), lh = log2_u32(mh);
                const u8* level_src =
                    src + (size_t)face * face_span + off;
                for (u32 y = 0; y < mh; y++)
                    for (u32 x = 0; x < mw; x++) {
                        const u8* pixel = linear
                            ? level_src + (size_t)y * pitch +
                                (size_t)x * texel_size
                            : level_src +
                                (size_t)morton_index(x, y, lw, lh) *
                                    texel_size;
                        decode_texel(
                            base_fmt, pixel, remap,
                            rgba[level] + ((size_t)y * mw + x) * 4);
                    }
                cube_levels[level].w = mw;
                cube_levels[level].h = mh;
                cube_levels[level].data = rgba[level];
                cube_levels[level].row_bytes = mw * 4;
                cube_levels[level].rows = mh;
                level++;
                off += pitch * mh;
                if (mw == 1 && mh == 1) break;
                mw = mw > 1 ? mw >> 1 : 1;
                mh = mh > 1 ? mh >> 1 : 1;
            }
        }
        ID3D12Resource* resource = (!oom && level == 6 * n_mips)
            ? create_texture_cube(
                DXGI_FORMAT_R8G8B8A8_UNORM, cube_levels, n_mips)
            : NULL;
        for (u32 i = 0; i < level; i++) free(rgba[i]);
        return resource;
    }

    u8* rgba[14] = {0};
    tex_level_t levels[14];
    u32 mw = w, mh = h, off = 0, n = 0;
    int oom = 0;
    for (u32 m = 0; m < n_mips; m++) {
        const u32 pitch = (m == 0 && linear && t->pitch)
            ? t->pitch : mw * texel_size;
        rgba[n] = (u8*)malloc((size_t)mw * mh * 4);
        if (!rgba[n]) { oom = 1; break; }
        const u8* level_src = src + off;
        /* LD_PLANE_DUMP=1: write the first few big single-channel (B8) planes
         * straight out as PGM, exactly as the guest laid them down. Settles
         * "is the video decode producing an image?" without guessing from the
         * composited frame. ponytail: one-shot debug, costs nothing when off. */
        { static int pd = -1; static int pdn = 0;
          if (pd < 0) { const char* e = getenv("LD_PLANE_DUMP"); pd = e ? atoi(e) : 0; }
          if (pd && (int)g_ld_frames >= pd && m == 0 && base_fmt == TEX_FMT_B8 && mw >= 320 && pdn < 6) {
              char fn[128];
              snprintf(fn, sizeof fn, "scratch/plane_%02d_%ux%u_p%u.pgm", pdn, mw, mh, pitch);
              FILE* pf = fopen(fn, "wb");
              if (pf) {
                  fprintf(pf, "P5\n%u %u\n255\n", mw, mh);
                  for (u32 yy = 0; yy < mh; yy++)
                      fwrite(level_src + (size_t)yy * pitch, 1, mw, pf);
                  fclose(pf);
                  fprintf(stderr, "[plane-dump] %s linear=%d\n", fn, linear);
              }
              pdn++;
          } }
        decode_level(base_fmt, level_src, linear, pitch, texel_size, remap, mw, mh, rgba[n]);
        /* LD_TEXRGBA_DUMP=1: the DECODED level-0 RGBA, with a non-black count
         * and the remap that produced it.
         *
         * Forcing the fragment shader to green fills every surface completely
         * (368,640 = 720x512 and 921,600 = 1280x720), so the draws reach the
         * GPU and write every pixel -- the only thing left is that the sampled
         * texture comes back black. The guest MEMORY has content (PS1 VRAM
         * carries the BIOS boot screen), so the question is whether decode
         * preserves it. remap is applied here, and a remap that zeroes channels
         * would produce exactly this. */
        { static int td = -1; static int tdn = 0; static u32 tdf = 0;
          /* LD_TEXRGBA_DUMP=<hex fmt>: only that base format -- the 12-dump
           * cap otherwise fills with whatever decodes first. */
          if (td < 0) { const char* e = getenv("LD_TEXRGBA_DUMP");
                        td = e ? 1 : 0; tdf = e ? (u32)strtoul(e, 0, 16) : 0; }
          const int td_this = td && !(tdf > 1 && base_fmt != tdf);
          /* No size floor: the floor was picked for one title's full-screen
           * textures and silently skipped every UI atlas, which is the size
           * a 2D layer is made of. The dump is opt-in; dump what was asked. */
          if (td_this && m == 0 && tdn < 12 && mw && mh) {
              u64 nb = 0, na = 0;
              for (u32 q = 0; q < mw * mh; q++) {
                  const u8* px = rgba[n] + (size_t)q * 4;
                  if (px[0] || px[1] || px[2]) nb++;
                  if (px[3] > 0x1A) na++;
              }
              char fn[160];
              snprintf(fn, sizeof fn, "scratch/tex_%02d_%ux%u_f%02X.ppm",
                       tdn, mw, mh, base_fmt);
              FILE* tf = fopen(fn, "wb");
              if (tf) {
                  fprintf(tf, "P6\n%u %u\n255\n", mw, mh);
                  for (u32 q = 0; q < mw * mh; q++)
                      fwrite(rgba[n] + (size_t)q * 4, 1, 3, tf);
                  fclose(tf);
              }
              fprintf(stderr, "[tex-rgba] %s fmt=0x%02X remap=0x%04X linear=%d"
                              " pitch=%u nonblack=%llu/%u alpha>0x1A=%llu\n",
                      fn, base_fmt, remap, linear, pitch,
                      (unsigned long long)nb, mw * mh, (unsigned long long)na);
              tdn++;
          } }
        levels[n].w = mw;
        levels[n].h = mh;
        levels[n].data = rgba[n];
        levels[n].row_bytes = mw * 4;
        levels[n].rows = mh;
        n++;
        off += pitch * mh;
        if (mw == 1 && mh == 1) break;
        mw = mw > 1 ? mw >> 1 : 1;
        mh = mh > 1 ? mh >> 1 : 1;
    }
    ID3D12Resource* resource = (!oom && n)
        ? create_texture_mipped(DXGI_FORMAT_R8G8B8A8_UNORM, levels, n) : NULL;
    for (u32 m = 0; m < n; m++) free(rgba[m]);
    return resource;
}

static ID3D12Resource* decode_guest_texture_profiled(
    const rsx_dsp_texture* texture, u32 remap)
{
    LD_SCOPE(LD_T_DECODE);
    s_ld_t.decode_px += (u64)texture->width * texture->height;
#if defined(YZ_PERF_PROFILE)
    const LONGLONG begin = ld_profile_qpc();
    g_ld_profile.total.texture_decode_calls++;
#endif
    ID3D12Resource* result = decode_guest_texture(texture, remap);
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.texture_decode_qpc +=
        (u64)(ld_profile_qpc() - begin);
#endif
    return result;
}

static void write_texture_srv(u32 index, const texcache_t* entry)
{
    const u32 base_fmt = entry->format & TEX_FMT_BASE_MASK & ~(u32)TEX_FMT_UNNORM;
    const int compressed = base_fmt == TEX_FMT_DXT1 ||
                           base_fmt == TEX_FMT_DXT23 ||
                           base_fmt == TEX_FMT_DXT45;
    if (entry->hd) {                      /* the title's channel order, as for its own DXT texture */
        static const u32 colour[4] = { 3, 0, 1, 2 };
        /* A normal map: the title reads x from alpha and y from green; BC5 has them in red and green. The rest is 1. */
        static const u32 normal[4] = { 0, 5, 1, 5 };
        static const u32 out2comp[4] = { 1, 2, 3, 0 };
        static const DXGI_FORMAT fmt[5] = { DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_BC7_UNORM, DXGI_FORMAT_BC5_UNORM, DXGI_FORMAT_BC1_UNORM, DXGI_FORMAT_BC3_UNORM };
        D3D12_SHADER_RESOURCE_VIEW_DESC desc = {0};
        desc.Format = fmt[entry->hd]; desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        desc.Shader4ComponentMapping = 1u << 12;
        for (u32 out = 0; out < 4; out++) {
            const u32 comp = out2comp[out], op = (entry->remap >> (8 + comp * 2)) & 3, sel = (entry->remap >> (comp * 2)) & 3;
            desc.Shader4ComponentMapping |= (op == 0 ? 4u : op == 1 ? 5u : entry->hd == 2 ? normal[sel] : colour[sel]) << (out * 3);
        }
        desc.Texture2D.MipLevels = (UINT)-1;
        g.dev->lpVtbl->CreateShaderResourceView(g.dev, entry->tex, &desc, srv_cpu_write(SRV_TEXTURE_BASE + index));
    } else if (entry->cubemap) {
        static const u32 sel2d3d[4] = { 3, 0, 1, 2 };
        static const u32 out2comp[4] = { 1, 2, 3, 0 };
        u32 mapping[4];
        for (u32 out = 0; out < 4; out++) {
            const u32 comp = out2comp[out];
            const u32 op = (entry->remap >> (8 + comp * 2)) & 3;
            const u32 sel = (entry->remap >> (comp * 2)) & 3;
            mapping[out] = op == 0 ? 4 : op == 1 ? 5 : sel2d3d[sel];
        }
        D3D12_SHADER_RESOURCE_VIEW_DESC desc = {0};
        desc.Format = !compressed ? DXGI_FORMAT_R8G8B8A8_UNORM
                    : base_fmt == TEX_FMT_DXT1 ? DXGI_FORMAT_BC1_UNORM
                    : base_fmt == TEX_FMT_DXT23 ? DXGI_FORMAT_BC2_UNORM
                                                : DXGI_FORMAT_BC3_UNORM;
        desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
        desc.Shader4ComponentMapping =
            !compressed || entry->remap == 0xAAE4
            ? D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING
            : mapping[0] | (mapping[1] << 3) | (mapping[2] << 6) |
              (mapping[3] << 9) | (1u << 12);
        desc.TextureCube.MipLevels = (UINT)-1;
        g.dev->lpVtbl->CreateShaderResourceView(
            g.dev, entry->tex, &desc, srv_cpu_write(SRV_TEXTURE_BASE + index));
    } else if (compressed && entry->remap != 0xAAE4) {
        static const u32 sel2d3d[4] = { 3, 0, 1, 2 };
        static const u32 out2comp[4] = { 1, 2, 3, 0 };
        u32 mapping[4];
        for (u32 out = 0; out < 4; out++) {
            const u32 comp = out2comp[out];
            const u32 op = (entry->remap >> (8 + comp * 2)) & 3;
            const u32 sel = (entry->remap >> (comp * 2)) & 3;
            mapping[out] = op == 0 ? 4 : op == 1 ? 5 : sel2d3d[sel];
        }
        D3D12_SHADER_RESOURCE_VIEW_DESC desc = {0};
        desc.Format = base_fmt == TEX_FMT_DXT1 ? DXGI_FORMAT_BC1_UNORM
                    : base_fmt == TEX_FMT_DXT23 ? DXGI_FORMAT_BC2_UNORM
                                                : DXGI_FORMAT_BC3_UNORM;
        desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        desc.Shader4ComponentMapping = mapping[0] | (mapping[1] << 3) |
                                       (mapping[2] << 6) | (mapping[3] << 9) |
                                       (1u << 12);
        desc.Texture2D.MipLevels = (UINT)-1;
        g.dev->lpVtbl->CreateShaderResourceView(
            g.dev, entry->tex, &desc, srv_cpu_write(SRV_TEXTURE_BASE + index));
    } else {
        srv_write(SRV_TEXTURE_BASE + index, entry->tex);
    }
}

static ID3D12Resource* ld_guest_buffer(D3D12_HEAP_TYPE type, UINT64 bytes);
static void ld_barrier(ID3D12Resource* r, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to);
void rsx_live_draw_notice(const char* text, unsigned ms);
#include "rsx_hd.h"

/* Decode a guest texture descriptor into a cached SRV slot.  Unlike the old
 * descriptor-only cache, re-hash the source once per frame and refresh the
 * D3D resource when the game rewrites the same guest address. */
static u32 texture_srv_slot(const rsx_dsp_texture* t)
{
    LD_SCOPE(LD_T_TEX);
    const u32 remap = t->remap & 0xFFFF;
    static int refresh_enabled = -1;
    if (refresh_enabled < 0)
        refresh_enabled = getenv("RSX_NO_TEX_REFRESH") ? 0 : 1;

    /* A descriptor -> slot hint, so a bind does not walk the whole cache
     * (thousands of binds a frame). Only a hint: the compare below decides,
     * and a wrong one falls back to the walk. */
    static u16 hint[8192];
    const u32 depth = ld_tex_is_volume(t) ? t->depth : 0u;
    u64 hk = ((u64)t->offset << 32) ^ ((u64)t->format << 20) ^
             ((u64)t->width << 40) ^ ((u64)t->height << 8) ^ t->pitch ^
             ((u64)remap << 12) ^ ((u64)t->location << 3);
    hk *= 0x9E3779B97F4A7C15ull;
    u16* const hinted = &hint[hk >> 51];
    int hd_due = 0;
    for (u32 step = 0; step <= g.n_textures; step++) {
        const u32 i = step ? step - 1u : *hinted;
        if (i >= g.n_textures) continue;
        texcache_t* entry = &g.textures[i];
        if (entry->location != t->location || entry->offset != t->offset ||
            entry->format != t->format || entry->width != t->width ||
            entry->height != t->height || entry->pitch != t->pitch ||
            entry->remap != remap || entry->cubemap != t->cubemap ||
            entry->depth != depth)
            continue;
        *hinted = (u16)i;
        if (!entry->tex && s_hd.n && t->width) {      /* its picture was taken away (hd_frame) */
            entry->tex = decode_guest_texture_profiled(t, remap);
            if (entry->tex) write_texture_srv(i, entry);
        }
        if (entry->job && entry->last_hash_frame != g_ld_frames) hd_due = 1;
        if (refresh_enabled && entry->tex &&
            entry->last_hash_frame != g_ld_frames) {
            /* Not seen to change so far: a sample each frame, everything once
             * in eight frames (each texture on its own turn). */
            const u64 sample = ld_tex_sampling() && entry->changes < 2u ? texture_sample_hash(t) : 0;
            if (sample && sample == entry->sample_hash && !tchk_different(i, entry->content_hash) &&
                (((g_ld_frames + i) & 7u) || tchk_ask(i, t, entry->content_hash))) {
                entry->last_hash_frame = g_ld_frames;
                entry->last_use_serial = ++g_ld_texture_use_serial;
                if (hd_due) hd_take(i, t);
                return SRV_TEXTURE_BASE + i;
            }
            int readable = 0;
            const u64 hash = texture_content_hash(t, &readable);
            /* LD_TEX_RACE=1: hash the SAME source twice, back to back. The two
             * reads are microseconds apart, so they can only disagree if a
             * guest thread is writing this texture right now -- i.e. we are
             * decoding a half-written image. Pure observation; it changes
             * nothing. Counts per source so one torn texture is attributable. */
            { static int race = -1;
              if (race < 0) race = getenv("LD_TEX_RACE") ? 1 : 0;
              if (race && readable) {
                  int r2 = 0;
                  const u64 again = texture_content_hash(t, &r2);
                  static unsigned long long checks = 0, torn = 0;
                  checks++;
                  if (r2 && again != hash) torn++;
                  if ((checks % 256) == 0)
                      fprintf(stderr,
                              "[tex-race] src=%u:0x%08X %ux%u  torn %llu/%llu reads"
                              " (%.1f%%)\n",
                              t->location, t->offset, t->width, t->height,
                              (unsigned long long)torn,
                              (unsigned long long)checks,
                              100.0 * (double)torn / (double)checks);
              } }
            /* LD_FBDBG=1: account for the PS1 framebuffer specifically
             * (location 1, offset 0x400000, the 1024x512 fmt 0xE2 texture the
             * PS3 side composites). Its guest memory demonstrably fills up --
             * PS1 VRAM goes from 0 to 75,527 non-zero words -- yet
             * [tex-refresh] fires only 6 times in 90 seconds. Three different
             * things produce that, and they need different fixes: the texture
             * is rarely BOUND, the span is unreadable so `readable` is 0, or
             * the hash genuinely does not change. Count all three. */
            { static int fbd = -1;
              if (fbd < 0) fbd = getenv("LD_FBDBG") ? 1 : 0;
              if (fbd && t->location == 1u && t->offset == 0x400000u) {
                  static unsigned long long checks = 0, unread = 0, changed = 0;
                  checks++;
                  if (!readable) unread++;
                  if (readable && hash != entry->content_hash) changed++;
                  if ((checks % 64) == 0 || checks < 4)
                      fprintf(stderr, "[fbdbg] ps1fb checks=%llu unreadable=%llu"
                                      " changed=%llu span=%u %ux%u pitch=%u\n",
                              checks, unread, changed,
                              texture_source_span(t), t->width, t->height,
                              t->pitch);
              } }
            entry->last_hash_frame = g_ld_frames;
            if (readable) entry->sample_hash = sample;
            if (readable && hash != entry->content_hash) {
                entry->changes++;
                s_ld_tex_short = 0;
                ID3D12Resource* replacement =
                    decode_guest_texture_profiled(t, remap);
                if (replacement) {
                    ID3D12Resource* old = entry->tex;
                    hd_leave(entry);
                    entry->tex = replacement;
                    entry->hd = 0; entry->job = hd_ask(t); hd_due = 0;
                    entry->content_hash = hash;
                    if (s_ld_tex_short && ld_upload_fixed()) entry->content_hash = entry->sample_hash = 0;
                    write_texture_srv(i, entry);
                    retire_texture(old);
                    static u32 refresh_count = 0;
                    refresh_count++;
                    if (refresh_count <= 64 || (refresh_count & 255) == 0)
                        fprintf(stderr,
                                "[tex-refresh] n=%u frame=%u unit-src=%u:0x%08X "
                                "fmt=0x%02X %ux%u\n",
                                refresh_count, g_ld_frames, t->location, t->offset,
                                t->format, t->width, t->height);
                }
            }
        }
        entry->last_use_serial = ++g_ld_texture_use_serial;
        if (hd_due && entry->tex) hd_take(i, t);
        return entry->tex ? SRV_TEXTURE_BASE + i : SRV_WHITE;
    }

    u32 index;
    ID3D12Resource* evicted = NULL;
    const int cache_was_full = g.n_textures >= MAX_TEXTURES && !s_hd_n_empty;
    if (s_hd_n_empty) {
        index = s_hd_empty[--s_hd_n_empty];
    } else if (!cache_was_full) {
        index = g.n_textures++;
    } else {
        /*
         * A full boot plus a010 binds far more than 128 distinct guest
         * texture descriptors. Returning SRV_WHITE after the fixed cache
         * filled made the recovered orphanage render as flat green/black
         * geometry. Reuse the least-recently-used descriptor while keeping
         * its resource alive until the open command list reaches a fence.
         * The shader-visible draw table already contains a descriptor copy,
         * so rewriting this CPU cache slot cannot alter earlier draws.
         */
        g_ld_texture_cache_full++;
        index = 0;
        for (u32 i = 1; i < g.n_textures; i++)
            if (g.textures[i].last_use_serial <
                g.textures[index].last_use_serial)
                index = i;
        evicted = g.textures[index].tex;
        g_ld_texture_cache_evictions++;
        if (g_ld_texture_cache_full <= 16 ||
            (g_ld_texture_cache_full & (g_ld_texture_cache_full - 1)) == 0)
            fprintf(stderr,
                    "[texture-cache] FULL cap=%u lru-evictions=%llu\n",
                    MAX_TEXTURES,
                    (unsigned long long)g_ld_texture_cache_evictions);
    }

    texcache_t replacement;
    memset(&replacement, 0, sizeof(replacement));
    replacement.location = t->location;
    replacement.offset = t->offset;
    replacement.format = t->format;
    replacement.width = t->width;
    replacement.height = t->height;
    replacement.pitch = t->pitch;
    replacement.remap = remap;
    replacement.cubemap = t->cubemap;
    replacement.depth = ld_tex_is_volume(t) ? t->depth : 0u;
    replacement.last_hash_frame = g_ld_frames;
    replacement.last_use_serial = ++g_ld_texture_use_serial;
    {
        int readable = 0;
        replacement.sample_hash = texture_sample_hash(t);
        replacement.content_hash = texture_content_hash(t, &readable);
    }
    s_ld_tex_short = 0;
    replacement.tex = decode_guest_texture_profiled(t, remap);
    if (s_ld_tex_short && ld_upload_fixed()) replacement.content_hash = replacement.sample_hash = 0;
    if (replacement.tex) {
        texcache_t* entry = &g.textures[index];
        if (evicted) {
            hd_leave(entry);
            retire_texture(evicted);
        }
        *entry = replacement;
        entry->job = hd_ask(t);
        if (cache_was_full) g_ld_table_gen++;
        write_texture_srv(index, entry);
    } else {
        if (!cache_was_full)
            g.textures[index] = replacement;
        g_ld_texture_decode_fail++;
        if (g_ld_texture_decode_fail <= 16 ||
            (g_ld_texture_decode_fail & (g_ld_texture_decode_fail - 1)) == 0)
            fprintf(stderr,
                    "[texture-cache] decode failed n=%llu src=%u:0x%08X "
                    "fmt=0x%02X %ux%u pitch=%u dim=%u cube=%u mips=%u\n",
                    (unsigned long long)g_ld_texture_decode_fail,
                    t->location, t->offset, t->format, t->width, t->height,
                    t->pitch, (unsigned)t->dimension, (unsigned)t->cubemap,
                    (unsigned)t->mipmaps);
    }
    return replacement.tex ? SRV_TEXTURE_BASE + index : SRV_WHITE;
}

typedef struct {
    DXGI_FORMAT dxgi;
    u32 bytes_per_texel;
    u32 component_bytes;
} vertex_texture_format_t;

static int vertex_texture_format(
    const rsx_dsp_vertex_texture* vt, vertex_texture_format_t* out)
{
    if (!vt || vt->dimension != 2 || vt->cubemap)
        return 0;
    vertex_texture_format_t format = {DXGI_FORMAT_UNKNOWN, 0, 0};
    switch (vt->format & TEX_FMT_BASE_MASK) {
    case RSX_TEX_FMT_W16Z16Y16X16_FLOAT:
        format.dxgi = DXGI_FORMAT_R16G16B16A16_FLOAT;
        format.bytes_per_texel = 8;
        format.component_bytes = 2;
        break;
    case RSX_TEX_FMT_W32Z32Y32X32_FLOAT:
        format.dxgi = DXGI_FORMAT_R32G32B32A32_FLOAT;
        format.bytes_per_texel = 16;
        format.component_bytes = 4;
        break;
    case RSX_TEX_FMT_X32_FLOAT:
        format.dxgi = DXGI_FORMAT_R32_FLOAT;
        format.bytes_per_texel = 4;
        format.component_bytes = 4;
        break;
    case RSX_TEX_FMT_Y16X16_FLOAT:
        format.dxgi = DXGI_FORMAT_R16G16_FLOAT;
        format.bytes_per_texel = 4;
        format.component_bytes = 2;
        break;
    default:
        return 0;
    }
    if (out)
        *out = format;
    return 1;
}

static int vertex_texture_trace_enabled(void)
{
    static int enabled = -1;
    if (enabled < 0)
        enabled = getenv("RSX_VTEX_TRACE") ? 1 : 0;
    return enabled;
}

static u32 vertex_texture_mask(void)
{
    u32 mask = 0;
    for (u32 u = 0; u < RSX_DSP_NUM_VERTEX_TEXTURES; u++) {
        rsx_dsp_vertex_texture vt;
        rsx_dsp_get_vertex_texture(&g.rsx, u, &vt);
        if (!vt.enabled) continue;
        g_ld_vtex_enabled++;
        if (vertex_texture_format(&vt, NULL)) {
            mask |= 1u << u;
        } else {
            g_ld_vtex_unsupported++;
            static u32 warned = 0;
            if (PS3_LOG_FIRST(warned, 16) && vertex_texture_trace_enabled())
                fprintf(stderr,
                        "[vtex] enabled but unsupported unit=%u off=0x%08X "
                        "fmt=0x%02X dim=%u cube=%u %ux%u pitch=%u ctl=0x%08X\n",
                        u, vt.offset, vt.format, vt.dimension, vt.cubemap,
                        vt.width, vt.height, vt.pitch, vt.control0);
        }
    }
    return mask;
}

static u64 vertex_texture_hash(const rsx_dsp_vertex_texture* vt,
                               const u8** out_src, u32* out_pitch)
{
    vertex_texture_format_t format;
    if (!vertex_texture_format(vt, &format) || !vt->width || !vt->height ||
        vt->width > 4096 || vt->height > 4096)
        return 0;
    const u64 row_bytes64 = (u64)vt->width * format.bytes_per_texel;
    const u64 pitch64 = vt->pitch ? vt->pitch : row_bytes64;
    const u64 span64 = pitch64 * vt->height;
    if (row_bytes64 > UINT32_MAX || pitch64 < row_bytes64 ||
        pitch64 > UINT32_MAX || span64 > UINT32_MAX)
        return 0;
    const u32 pitch = (u32)pitch64;
    const u32 span = (u32)span64;
    const u8* src = span ? guest_ptr(vt->location, vt->offset, span) : NULL;
    if (out_src) *out_src = src;
    if (out_pitch) *out_pitch = pitch;
    return src ? fnv1a(src, span, 1469598103934665603ull) : 0;
}

static ID3D12Resource* decode_vertex_texture(
    const rsx_dsp_vertex_texture* vt, u64* out_hash)
{
    vertex_texture_format_t format;
    if (!vertex_texture_format(vt, &format) || !vt->width || !vt->height ||
        vt->width > 4096 || vt->height > 4096)
        return NULL;
    const u8* src = NULL;
    u32 pitch = 0;
    const u64 hash = vertex_texture_hash(vt, &src, &pitch);
    if (!src) return NULL;
    const u32 row_bytes = vt->width * format.bytes_per_texel;
    if (pitch < row_bytes)
        return NULL;
    u8* staging = (u8*)malloc((size_t)row_bytes * vt->height);
    if (!staging) return NULL;
    for (u32 y = 0; y < vt->height; y++) {
        const u8* srow = src + (size_t)y * pitch;
        u8* drow = staging + (size_t)y * row_bytes;
        const u32 components = row_bytes / format.component_bytes;
        for (u32 c = 0; c < components; c++) {
            const u8* source =
                srow + (size_t)c * format.component_bytes;
            u8* destination =
                drow + (size_t)c * format.component_bytes;
            for (u32 byte = 0; byte < format.component_bytes; byte++)
                destination[byte] =
                    source[format.component_bytes - 1u - byte];
        }
    }
    tex_level_t level = {
        vt->width, vt->height, staging, row_bytes, vt->height
    };
    ID3D12Resource* tex = create_texture_mipped(format.dxgi, &level, 1);
    free(staging);
    if (tex) {
        D3D12_RESOURCE_BARRIER b = {0};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition.pResource = tex;
        b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        b.Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        b.Transition.StateAfter = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);
        if (out_hash) *out_hash = hash;
    }
    return tex;
}

static void write_vertex_texture_srv(u32 index, ID3D12Resource* tex)
{
    rsx_dsp_vertex_texture descriptor = {0};
    vertex_texture_format_t format;
    if (index >= g.n_vtex)
        return;
    descriptor.format = g.vtex[index].format;
    descriptor.dimension = 2;
    if (!vertex_texture_format(&descriptor, &format))
        return;
    D3D12_SHADER_RESOURCE_VIEW_DESC sd = {0};
    sd.Format = format.dxgi;
    sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    sd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    sd.Texture2D.MipLevels = 1;
    g.dev->lpVtbl->CreateShaderResourceView(
        g.dev, tex, &sd, srv_cpu_write(SRV_VTEX_BASE + index));
}

static u32 vertex_texture_srv_slot(const rsx_dsp_vertex_texture* vt)
{
    for (u32 i = 0; i < g.n_vtex; i++) {
        vtexcache_t* e = &g.vtex[i];
        if (e->location != vt->location || e->offset != vt->offset ||
            e->format != vt->format || e->width != vt->width ||
            e->height != vt->height || e->pitch != vt->pitch)
            continue;
        if (e->tex && e->last_hash_frame != g_ld_frames) {
            const u64 hash = vertex_texture_hash(vt, NULL, NULL);
            e->last_hash_frame = g_ld_frames;
            if (hash && hash != e->content_hash) {
                u64 replacement_hash = 0;
                ID3D12Resource* replacement =
                    decode_vertex_texture(vt, &replacement_hash);
                if (replacement) {
                    ID3D12Resource* old = e->tex;
                    e->tex = replacement;
                    e->content_hash = replacement_hash;
                    write_vertex_texture_srv(i, e->tex);
                    retire_texture(old);
                    g_ld_vtex_refreshes++;
                }
            }
        }
        return e->tex ? SRV_VTEX_BASE + i : SRV_WHITE;
    }
    if (g.n_vtex >= MAX_VTEX) return SRV_WHITE;
    const u32 index = g.n_vtex++;
    vtexcache_t* e = &g.vtex[index];
    memset(e, 0, sizeof(*e));
    e->location = vt->location;
    e->offset = vt->offset;
    e->format = vt->format;
    e->width = vt->width;
    e->height = vt->height;
    e->pitch = vt->pitch;
    e->last_hash_frame = g_ld_frames;
    e->tex = decode_vertex_texture(vt, &e->content_hash);
    if (e->tex) {
        write_vertex_texture_srv(index, e->tex);
        g_ld_vtex_uploads++;
        if (vertex_texture_trace_enabled())
            fprintf(stderr,
                    "[vtex] upload unit-data %u:0x%08X fmt=0x%02X %ux%u pitch=%u\n",
                    vt->location, vt->offset, vt->format,
                    vt->width, vt->height, vt->pitch);
    }
    return e->tex ? SRV_VTEX_BASE + index : SRV_WHITE;
}

/* ---------------------------------------------------------------------------
 * surfaces (color RTs keyed by location/offset), rendered into then presented
 * -----------------------------------------------------------------------*/
/* fp constants are stored as raw bits; the shader reads them as floats. */
static float ld_c2f(u32 bits) { float f; memcpy(&f, &bits, sizeof f); return f; }

static u32 surface_get(u32 location, u32 offset, u32 want_w, u32 want_h,
                       DXGI_FORMAT want_fmt)
{
    if (!want_w) want_w = g.width;
    if (!want_h) want_h = g.height;
    /* Key on the DIMENSIONS as well as location/offset.
     *
     * Keying on location/offset alone meant a redeclaration of the same offset
     * at a different size STOLE the slot and recreated the D3D12 resource,
     * throwing the old contents away. ps1_netemu renders two passes at two
     * sizes -- the PS1 composite at 720x512 and the PS3 output at 1280x720 --
     * and it alternates between them, so that path fired 9,573 times in a
     * 90-second run:
     *
     *     [surfsz] live surface 0x0 redeclared 720x512 -> 1280x720 (content dropped)
     *     [surfsz] live surface 0x1401C00 redeclared 1280x720 -> 720x512 (content dropped)
     *
     * Every frame of both passes was being destroyed by the other. Giving each
     * (offset, size) its own surface lets both keep their contents.
     *
     * ponytail: two surfaces over the same guest memory do not alias, so a pass
     * that renders at one size and samples at the other will not see the
     * other's pixels. That is strictly better than the old behaviour, which saw
     * NOBODY's pixels, and it is the smaller change. If a title ever needs true
     * aliasing, the fix is one surface plus a copy on redeclare -- not going
     * back to destroying content. */
    u32 slot = MAX_SURFACES;
    for (u32 i = 0; i < g.n_surfaces; i++)
        if (g.surfaces[i].location == location && g.surfaces[i].offset == offset &&
            g.surfaces[i].w == want_w && g.surfaces[i].h == want_h &&
            g.surfaces[i].fmt == want_fmt)
            return i;
    /* Never destroy a usable render target because a malformed live command
     * briefly decoded a guest pointer as clip dimensions.  The known-good
     * orphanage stream never exceeds 1280x1024; D3D12 rejects the observed
     * 1280x16452 declaration and the old path then dereferenced a null
     * resource.  Preserve the prior surface so diagnostics can capture the
     * actual world pass while the bad command link is isolated. */
    if (want_w > 8192u || want_h > 8192u) {
        static u32 invalid_surface_logs = 0;
        if (PS3_LOG_FIRST(invalid_surface_logs, 32u))
            fprintf(stderr,
                    "[surface-guard] rejected implausible surface 0x%X "
                    "%ux%u; preserving slot=%s\n",
                    offset, want_w, want_h,
                    slot < MAX_SURFACES ? "existing" : "none");
        return slot < MAX_SURFACES ? slot : LD_INVALID_SURFACE;
    }
    if (g.n_surfaces >= MAX_SURFACES) {
        /* Out of slots is now the only way a surface can be lost, so say so
         * once rather than silently returning an invalid handle. */
        static u32 full_logs = 0;
        if (PS3_LOG_FIRST(full_logs, 8))
            fprintf(stderr, "[surfsz] surface table full (%u); dropping "
                            "%u:0x%X %ux%u\n",
                    (unsigned)MAX_SURFACES, location, offset, want_w, want_h);
        return LD_INVALID_SURFACE;
    }
    slot = g.n_surfaces;
    { static u32 new_logs = 0;
      if (PS3_LOG_FIRST(new_logs, 24))
          fprintf(stderr, "[surfsz] new live surface %u:0x%X %ux%u (slot %u)\n",
                  location, offset, want_w, want_h, slot); }
    D3D12_HEAP_PROPERTIES hp = {0}; hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC rd = {0};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    const u32 scale = ld_target_scale(location, offset, want_w, want_h);
    rd.Width = want_w * scale; rd.Height = want_h * scale; rd.DepthOrArraySize = 1;
    rd.MipLevels = 1; rd.Format = want_fmt; rd.SampleDesc.Count = 1;
    rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    D3D12_CLEAR_VALUE cv = {0}; cv.Format = rd.Format;
    surface_t* s = &g.surfaces[slot];
    ID3D12Resource* replacement = NULL;
    const HRESULT create_hr = g.dev->lpVtbl->CreateCommittedResource(
        g.dev, &hp, D3D12_HEAP_FLAG_NONE, &rd,
        D3D12_RESOURCE_STATE_RENDER_TARGET, &cv,
        &IID_ID3D12Resource, (void**)&replacement);
    if (FAILED(create_hr)) {
        static u32 surface_fail_logs = 0;
        if (PS3_LOG_FIRST(surface_fail_logs, 32)) {
            const HRESULT removed = g.dev->lpVtbl->GetDeviceRemovedReason(g.dev);
            fprintf(stderr,
                    "[surface-fail] color %u:0x%X %ux%u hr=0x%08lX "
                    "removed=0x%08lX slot=%u count=%u\n",
                    location, offset, want_w, want_h,
                    (unsigned long)create_hr, (unsigned long)removed,
                    slot, g.n_surfaces);
        }
        /* A resize failure must not poison an existing usable slot. */
        return slot < g.n_surfaces && s->tex ? slot : LD_INVALID_SURFACE;
    }
    /* Draws already recorded in the open command list can still reference
     * the old render target.  Release it only after ld_flush fences that list,
     * just like dynamic texture and zeta replacements. */
    if (s->tex)
        retire_texture(s->tex);
    if (s->fb_tex) {                 /* sized for the old resource */
        retire_texture(s->fb_tex);
        s->fb_tex = NULL;
    }
    s->fb_valid = 0;
    for (u32 j = 0; j < LD_SWIN_PER; j++)   /* windows are sized and typed for the old resource */
        if (s->swin[j].tex) { retire_texture(s->swin[j].tex); s->swin[j].tex = NULL; }
    s->tex = replacement;
    s->location = location; s->offset = offset; s->w = want_w; s->h = want_h;
    s->k = scale; s->fmt = want_fmt;
    s->made_for = ld_two_sizes() && ld_shared_place(location, offset) ? ld_place_is_for(offset) : LD_FOR_BOTH;
#if !defined(YZ_PERF_CLEAN)
    s->resource_serial = ++g_ld_surface_resource_serial;
#endif
    ld_surface_note_write(slot, LD_SURFACE_WRITE_CREATE);
    s->last_write_serial = 0;  /* allocation is not a write of usable content */
    /* RTVs for surfaces live above the swap-chain backbuffer RTVs */
    g.dev->lpVtbl->CreateRenderTargetView(g.dev, s->tex,
        NULL, rtv_handle(LD_SWAP_BUFFERS + slot));
    srv_write(SRV_SURFACE_BASE + slot, s->tex);
    if (slot == g.n_surfaces) g.n_surfaces++;
    g_ld_table_gen++; g_ld_list_epoch++;
    return slot;
}

/* A texture smaller than the colour surface it aliases reads the surface's memory texel for
 * sample, i.e. the top-left tex_w x tex_h of the surface, not the whole surface scaled into it. a title's scene
 * renders into 0x01FB0000 with SURFACE_FORMAT 0xA0B5148 (A8R8G8B8, antialias 5 = 2x2 samples), raw clip 2560x1440,
 * pitch 10240, viewport 1280x720. rsx_dsp_get_surface multiplies the clip by the sample grid (PR #281), so
 * the host surface is 5120x2880, but the game draws only its viewport, 2560x1440 samples, which is all the guest
 * memory holds (pitch 10240 = 2560 x 4 bytes; tile 7 is 0xE10000 = 10240 x 1440 bytes). The downsample then binds
 * 0x01FB0000 as a 2560x1440 A8R8G8B8 linear texture; bound to the whole 5120x2880 surface, its normalised
 * coordinates took the scene from the top-left quarter only, and every later pass (640x360 bloom chain, final
 * composite) showed the scene in a corner. On the RSX texel (x,y) of a linear texture is the byte at
 * y*pitch + x*bpp, which for an equal pitch and texel size is sample (x,y) of the surface. A 2D SRV cannot select a
 * sub-rectangle, so, the top-left w x h of the surface is copied into a w x h
 * texture of the surface's format (kept per surface and size, recopied only after the surface was written), and
 * clamp, filtering and texel size then see the texture the guest declared.
 * Returns the SRV slot, or -1 to bind the whole surface as before: equal size, a texture larger than the surface,
 * not a linear 2D texture, unknown or different texel size, or a texture pitch that differs from the surface's
 * guest pitch (the texture then does not walk the surface's rows; the old behaviour is kept, unproven either way).
 * LD_SWIN=0 = old behaviour. LD_ALIAS_DBG=1 logs each sub-rect mapping ([alias-subrect]). */
static int ld_swin_on(void)
{
    static int on = -1;
    if (on < 0) { const char* e = getenv("LD_SWIN"); on = (e && e[0] == '0') ? 0 : 1;
                  fprintf(stderr, "[swin] %s (LD_SWIN)\n", on ? "on" : "off"); }
    return on;
}
/* Guest bytes per texel of a texture format (modifier bits ignored); 0 = compressed or not listed. */
static u32 ld_tex_texel_bytes(u32 format)
{
    switch (format & TEX_FMT_BASE_MASK) {
    case RSX_TEX_FMT_B8: return 1u;
    case RSX_TEX_FMT_A1R5G5B5: case RSX_TEX_FMT_A4R4G4B4: case RSX_TEX_FMT_R5G6B5: case RSX_TEX_FMT_G8B8: return 2u;
    case RSX_TEX_FMT_A8R8G8B8: case RSX_TEX_FMT_DEPTH24_D8: case RSX_TEX_FMT_X32_FLOAT: case RSX_TEX_FMT_Y16X16_FLOAT:
        return 4u;
    case RSX_TEX_FMT_W16Z16Y16X16_FLOAT: return 8u;
    case RSX_TEX_FMT_W32Z32Y32X32_FLOAT: return 16u;
    default: return 0u;
    }
}
static u64 g_ld_swin_copies;
static int surface_window(u32 si, const rsx_dsp_texture* t, int dbg)
{
    surface_t* s = &g.surfaces[si];
    const u32 w = t->width, h = t->height;
    if (!ld_swin_on() || !s->tex || !w || !h) return -1;
    if (w == s->w && h == s->h) return -1;           /* exact-size alias: the whole surface, unchanged */
    if (w > s->w || h > s->h) return -1;
    const u32 sb = s->fmt == DXGI_FORMAT_R16G16B16A16_FLOAT ? 8u : 4u;   /* the surface formats live-draw creates */
    const u32 tb = ld_tex_texel_bytes(t->format);
    if (t->dimension != 2u || t->cubemap || !(t->format & TEX_FMT_LINEAR) || !s->pitch ||
        t->pitch != s->pitch || tb != sb) {
        if (dbg) {
            static u32 n_keep;
            if (n_keep++ < 24)
                fprintf(stderr, "[alias-subrect] keep whole surface: tex %u:0x%08X fmt=0x%02X %ux%u pitch=%u "
                        "(%u B/texel) vs surface[%u] %ux%u pitch=%u (%u B/texel)\n", t->location, t->offset,
                        t->format, w, h, t->pitch, tb, si, s->w, s->h, s->pitch, sb);
        }
        return -1;
    }
    static u32 use_clock;
    u32 k = LD_SWIN_PER;
    for (u32 j = 0; j < LD_SWIN_PER; j++)
        if (s->swin[j].tex && s->swin[j].src == s->tex && s->swin[j].w == w && s->swin[j].h == h) { k = j; break; }
    if (k == LD_SWIN_PER) {
        k = 0;
        for (u32 j = 1; j < LD_SWIN_PER; j++)
            if (!s->swin[j].tex || (s->swin[k].tex && s->swin[j].used < s->swin[k].used)) k = j;
        if (s->swin[k].tex) retire_texture(s->swin[k].tex);   /* the open command list may still read it */
        s->swin[k].tex = NULL;
        D3D12_RESOURCE_DESC rd;
        s->tex->lpVtbl->GetDesc(s->tex, &rd);              /* the surface's format and sample count */
        rd.Width = w * s->k; rd.Height = h * s->k; rd.Alignment = 0;
        rd.Flags = D3D12_RESOURCE_FLAG_NONE;
        D3D12_HEAP_PROPERTIES hp = {0};
        hp.Type = D3D12_HEAP_TYPE_DEFAULT;
        ID3D12Resource* wt = NULL;
        if (FAILED(g.dev->lpVtbl->CreateCommittedResource(g.dev, &hp, D3D12_HEAP_FLAG_NONE, &rd,
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, NULL, &IID_ID3D12Resource, (void**)&wt))) {
            static u32 n_fail;
            if (n_fail++ < 8)
                fprintf(stderr, "[swin] create failed %u:0x%X %ux%u: whole surface bound\n", s->location, s->offset,
                        w, h);
            return -1;
        }
        s->swin[k].tex = wt; s->swin[k].src = s->tex; s->swin[k].w = w; s->swin[k].h = h;
        s->swin[k].wgen = s->swin_wgen - 1u;
        srv_write(SRV_SURF_WIN_BASE + si * LD_SWIN_PER + k, wt);
        static u32 n_log;
        if (n_log++ < 16)
            fprintf(stderr, "[swin] %u:0x%X surface %ux%u pitch=%u -> window %ux%u (slot %u.%u)\n",
                    s->location, s->offset, s->w, s->h, s->pitch, w, h, si, k);
    }
    if (dbg) {
        static u32 n_hit;
        if (n_hit++ < 24)
            fprintf(stderr, "[alias-subrect] tex %u:0x%08X fmt=0x%02X %ux%u pitch=%u -> surface[%u] %ux%u "
                    "texels [0,%u)x[0,%u) (window %u)\n", t->location, t->offset, t->format, w, h, t->pitch, si,
                    s->w, s->h, w, h, k);
    }
    s->swin[k].used = ++use_clock;
    if (s->swin[k].wgen != s->swin_wgen) {
        D3D12_RESOURCE_BARRIER b[2] = {0};
        b[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b[0].Transition.pResource = s->tex;
        b[0].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        b[0].Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
        b[0].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
        b[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b[1].Transition.pResource = s->swin[k].tex;
        b[1].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        b[1].Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        b[1].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
        g.list->lpVtbl->ResourceBarrier(g.list, 2, b);
        D3D12_TEXTURE_COPY_LOCATION dst = {0}, src = {0};
        dst.pResource = s->swin[k].tex; dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        src.pResource = s->tex;         src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        D3D12_BOX box = { 0, 0, 0, w * s->k, h * s->k, 1 };
        g.list->lpVtbl->CopyTextureRegion(g.list, &dst, 0, 0, 0, &src, &box);
        b[0].Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
        b[0].Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
        b[1].Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
        b[1].Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        g.list->lpVtbl->ResourceBarrier(g.list, 2, b);
        s->swin[k].wgen = s->swin_wgen;
        if ((++g_ld_swin_copies & 0x3FFFu) == 1u)
            fprintf(stderr, "[swin] copies=%llu frame=%u\n", (unsigned long long)g_ld_swin_copies, g_ld_frames);
    }
    return (int)(SRV_SURF_WIN_BASE + si * LD_SWIN_PER + k);
}

static u32 ld_surface_texel_bytes(DXGI_FORMAT format)
{
    if (format == DXGI_FORMAT_R32G32B32A32_FLOAT) return 16u;
    if (format == DXGI_FORMAT_R16G16B16A16_FLOAT) return 8u;
    return 4u;
}

/* Exact physical-layout reads of the current target need its ordered
 * snapshot, even if a stale resource of another size shares its address.
 * Keep existing remap/reinterpretation/subrectangle routes, and let a newer
 * covering write through the same guest rows remain the sampled source. */
static int surface_feedback_matches(const surface_t* s, const rsx_dsp_texture* t,
                                    const rsx_dsp_surface* sf)
{
    const u32 base = t->format & TEX_FMT_BASE_MASK & ~(u32)TEX_FMT_UNNORM;
    u32 color = 0;
    if (s->fmt == DXGI_FORMAT_R8G8B8A8_UNORM && base == RSX_TEX_FMT_A8R8G8B8)
        color = 8;
    else if (s->fmt == DXGI_FORMAT_R16G16B16A16_FLOAT && base == RSX_TEX_FMT_W16Z16Y16X16_FLOAT)
        color = 11;
    else if (s->fmt == DXGI_FORMAT_R32G32B32A32_FLOAT && base == RSX_TEX_FMT_W32Z32Y32X32_FLOAT)
        color = 12;
    if (!color || (t->remap & 0xffffu) != 0xaae4u ||
        sf->color_format != color || sf->raster_type != 1 ||
        s->location != t->location || s->offset != t->offset ||
        !(t->format & TEX_FMT_LINEAR) || t->dimension != 2 ||
        t->cubemap || t->mipmaps > 1 || t->depth > 1 ||
        t->width != s->w || t->height != s->h)
        return 0;
    const u64 row = (u64)s->w * ld_surface_texel_bytes(s->fmt);
    const u64 sp = s->pitch ? s->pitch : row;
    const u64 tp = t->pitch ? t->pitch : row;
    if (!row || sp < row || tp != sp) return 0;
    for (u32 i = 0; i < g.n_surfaces; i++) {
        const surface_t* other = &g.surfaces[i];
        if (other == s || !other->tex || other->location != s->location ||
            other->offset != s->offset || other->fmt != s->fmt ||
            other->w < t->width || other->h < t->height ||
            other->last_write_serial <= s->last_write_serial)
            continue;
        const u64 other_row = (u64)other->w * ld_surface_texel_bytes(other->fmt);
        const u64 other_pitch = other->pitch ? other->pitch : other_row;
        if (other_pitch == sp && other_pitch >= other_row)
            return 0;
    }
    return 1;
}

/* A draw that samples its own render target. RSX reads and writes the same
 * surface in one pass (GH3's post pass reads the scene at 0x200000 while
 * drawing into 0x200000); D3D12 cannot, and the lookup used to fall back to
 * guest VRAM -- empty, so the pass painted the scene black. Snapshot the
 * target into a per-surface copy and sample that. Returns the SRV slot, or
 * SRV_WHITE if the copy cannot be made. */
/* LD_FEEDBACK_GEN (default on; 0 = copy on every such bind, sample every
 * enabled unit, as before).
 *
 * Twisted Metal's shadow pass renders ~733 draws per scene into 0:0x22D0000
 * (1472x1472, no colour written) with a texture unit left over from the
 * light pass still pointing at that address. Each of those draws copied the
 * whole 8.7 MB target for a read the program never makes: about 6.4 GB of
 * copies per scene. Two rules remove them: a feedback copy is reused while
 * the target has not been written since it was taken, and a unit the
 * fragment program does not sample is not resolved at all. */
static int ld_feedback_gen(void)
{
    static int on = -1;
    if (on < 0) {
        const char* e = getenv("LD_FEEDBACK_GEN");
        on = e ? atoi(e) != 0 : 1;
        fprintf(stderr, "[feedback] LD_FEEDBACK_GEN=%d: own-target copies %s, texture units %s\n",
                on, on ? "only after the target changed" : "on every bind (legacy)",
                on ? "resolved only when the fragment program samples them"
                   : "all resolved (legacy)");
    }
    return on;
}
static u64 g_ld_fb_copies, g_ld_fb_reused, g_ld_units_skipped;

static u32 surface_feedback_srv(u32 slot)
{
    surface_t* s = &g.surfaces[slot];
    if (!s->tex) return SRV_WHITE;
    /* Every colour write to the surface bumps last_write_serial
     * (ld_surface_note_write); unchanged since the copy = the copy is it. */
    if (s->fb_tex && s->fb_valid && s->fb_serial == s->last_write_serial && ld_feedback_gen()) {
        g_ld_fb_reused++;
        return SRV_FEEDBACK_BASE + slot;
    }
    g_ld_fb_copies++;
    if (((g_ld_fb_copies + g_ld_fb_reused) & 0xFFFFFu) == 0 || g_ld_fb_copies == 1u)
        fprintf(stderr, "[feedback] frame %u: own-target copies made=%llu reused=%llu, "
                        "unsampled units skipped=%llu\n", g_ld_frames,
                (unsigned long long)g_ld_fb_copies, (unsigned long long)g_ld_fb_reused,
                (unsigned long long)g_ld_units_skipped);
    D3D12_RESOURCE_BARRIER b[2] = {0};
    for (int k = 0; k < 2; k++) {
        b[k].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b[k].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    }
    int fresh = 0;
    if (!s->fb_tex) {
        D3D12_RESOURCE_DESC rd;
        s->tex->lpVtbl->GetDesc(s->tex, &rd);
        rd.Flags = D3D12_RESOURCE_FLAG_NONE;
        D3D12_HEAP_PROPERTIES hp = {0};
        hp.Type = D3D12_HEAP_TYPE_DEFAULT;
        if (FAILED(g.dev->lpVtbl->CreateCommittedResource(
                g.dev, &hp, D3D12_HEAP_FLAG_NONE, &rd,
                D3D12_RESOURCE_STATE_COPY_DEST, NULL,
                &IID_ID3D12Resource, (void**)&s->fb_tex))) {
            s->fb_tex = NULL;
            return SRV_WHITE;
        }
        srv_write(SRV_FEEDBACK_BASE + slot, s->fb_tex);
        fresh = 1;
    }
    b[0].Transition.pResource = s->tex;
    b[0].Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    b[0].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    b[1].Transition.pResource = s->fb_tex;
    b[1].Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    b[1].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
    g.list->lpVtbl->ResourceBarrier(g.list, fresh ? 1 : 2, b);
    g.list->lpVtbl->CopyResource(g.list, s->fb_tex, s->tex);
    b[0].Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
    b[0].Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    b[1].Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    b[1].Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    g.list->lpVtbl->ResourceBarrier(g.list, 2, b);
    s->fb_valid = 1;
    s->fb_serial = s->last_write_serial;
    return SRV_FEEDBACK_BASE + slot;
}

/* Find the live surface whose guest rows (at `pitch`) contain byte `abs`, with
 * room for a w x h rect there. Returns the slot and the rect's origin. */
static int surface_containing(u32 location, u32 abs, u32 pitch, u32 w, u32 h,
                              u32* ox, u32* oy)
{
    for (u32 i = 0; i < g.n_surfaces; i++) {
        const surface_t* s = &g.surfaces[i];
        if (!s->tex || s->location != location || abs < s->offset) continue;
        const u32 d = abs - s->offset, y = d / pitch, x = (d % pitch) / 4u;
        if (x + w <= s->w && y + h <= s->h) { *ox = x; *oy = y; return (int)i; }
    }
    return -1;
}

/* NV3089 scaled-image blit whose SOURCE is a live surface: the pixels exist
 * only on the GPU, so the guest-memory copy in cellGcmSys moves black. GH3
 * copies its 1040x592 scene out to 0x1651500 every frame, runs its post pass
 * sampling that copy, and copies it back -- all black, so attract mode showed
 * only its overlay. Do the copy on the GPU, creating a live surface for the
 * destination so later texture lookups at that address find it. 1:1 only.
 * Returns 1 when handled, <= 0 when not (reason codes in ld_blit_gpu). */
static FILE* s_csv_file;       /* defined with live_draw_csv_emit */
static int   s_csv_gate_open;

/* LD_NV3089_GUEST (default on; 0 = the GPU-only mirror above, as before).
 *
 * Twisted Metal composes its final image outside the GPU. Each frame it
 * copies layer A (0:0xAB0000), layer B (0:0x1190000), the zeta (0:0x1870000)
 * and a half-resolution corner of the HDR target to main memory with NV3089,
 * works on them there, and copies the result from main memory back into
 * 0:0x1190000, which is then scaled to the screen. Mirrored as GPU copies
 * between live surfaces, none of those pixels ever reached guest memory and
 * nothing written there ever reached a surface: the screen showed layer A
 * raw (RGBM without its multiplier, no sky).
 *
 * With the switch on, cellGcmSys' guest-memory copy is made true on both
 * sides: before it, a local source that lives on the GPU is read back into
 * guest memory (rsx_live_draw_guest_read); after it, a local destination
 * that is a live surface is uploaded from guest memory
 * (rsx_live_draw_guest_wrote). Each read-back flushes and waits for the GPU:
 * correctness first, batching per frame is a later step. */
static int ld_nv3089_guest(void)
{
    static int on = -1;
    if (on < 0) {
        const char* e = getenv("LD_NV3089_GUEST");
        on = e ? atoi(e) != 0 : 1;
        fprintf(stderr, "[nv3089-guest] LD_NV3089_GUEST=%d: NV3089 copies through main "
                        "memory %s\n",
                on, on ? "round-trip guest memory (read-back / upload)"
                       : "mirrored on the GPU only (legacy)");
    }
    return on;
}

static int zdepth_snapshot(u32 slot);

/* The live colour surface holding the guest bytes of a transfer rectangle:
 * `abs` is its top-left byte, `pitch` the guest row pitch, `w` its width in
 * 32-bit transfer pixels. An FP16 surface texel is two of those, so the
 * rectangle is matched in bytes and returned in surface texels.
 *
 * The byte must lie inside the surface's OWN rows, at the surface's own
 * pitch when it is known. Dividing the distance from any lower surface by
 * the transfer's pitch is not enough: 0:0x1BE0000 at pitch 10240 is "row 352"
 * of whatever starts at 0:0x1870000, and its read-back came from there.
 * Among the surfaces that qualify, one that starts at the address, then the
 * one written last. */
static int ld_view_parent(u32 slot, u32* ox, u32* oy);
static void ld_view_flush(u32 slot);
static void ld_view_pull(u32 slot, int in_draw);
static int ld_guest_surface(u32 location, u32 abs, u32 pitch, u32 w, u32 h,
                            u32* ox, u32* oy, u32* ow)
{
    int best = -1, best_exact = 0;
    for (u32 i = 0; i < g.n_surfaces; i++) {
        const surface_t* s = &g.surfaces[i];
        if (!s->tex || s->window || s->location != location || abs < s->offset) continue;
        if (s->pitch && s->pitch != pitch) continue;
        const u32 bpt = s->fmt == DXGI_FORMAT_R16G16B16A16_FLOAT ? 8u : 4u;
        const u32 d = abs - s->offset, y = d / pitch, xb = d % pitch;
        if ((xb % bpt) || ((w * 4u) % bpt)) continue;
        const u32 x = xb / bpt, wt = w * 4u / bpt;
        if (x + wt > s->w || y + h > s->h) continue;
        const int exact = d == 0;
        if (best >= 0 && (best_exact > exact ||
                          (best_exact == exact &&
                           s->last_write_serial <= g.surfaces[best].last_write_serial)))
            continue;
        best = (int)i; best_exact = exact; *ox = x; *oy = y; *ow = wt;
    }
    return best;
}

/* Guest byte layout of one row. RGBA8: host R,G,B,A <-> guest A,R,G,B
 * (decode_texel's order). FP16: four halves R,G,B,A, big-endian in the
 * guest. Zeta pack: already the guest's A,R,G,B bytes. */
enum { LD_GUEST_ROW_RGBA8, LD_GUEST_ROW_FP16, LD_GUEST_ROW_RAW };
static void ld_guest_row_out(u8* dst, const u8* src, u32 texels, int kind)
{
    if (kind == LD_GUEST_ROW_RAW) { memcpy(dst, src, (size_t)texels * 4u); return; }
    /* Word-wise, so the compiler vectorises both: several megabytes a frame
     * go through here. Host is little-endian. */
    if (kind == LD_GUEST_ROW_FP16) {
        for (u32 c = 0; c < texels * 4u; c++) {
            u16 v; memcpy(&v, src + 2u * c, 2);
            v = (u16)((v << 8) | (v >> 8));
            memcpy(dst + 2u * c, &v, 2);
        }
        return;
    }
    for (u32 x = 0; x < texels; x++) {       /* R,G,B,A -> A,R,G,B */
        u32 v; memcpy(&v, src + 4u * x, 4);
        v = (v << 8) | (v >> 24);
        memcpy(dst + 4u * x, &v, 4);
    }
}
static void ld_guest_row_in(u8* dst, const u8* src, u32 texels, int kind)
{
    if (kind == LD_GUEST_ROW_FP16) { ld_guest_row_out(dst, src, texels, kind); return; }  /* a swap is its own inverse */
    for (u32 x = 0; x < texels; x++) {       /* A,R,G,B -> R,G,B,A */
        u32 v; memcpy(&v, src + 4u * x, 4);
        v = (v >> 8) | (v << 24);
        memcpy(dst + 4u * x, &v, 4);
    }
}

/* The rows of one rectangle, for rsx_live_draw_parallel. */
typedef struct {
    u8* dst; const u8* src;
    u32 dst_pitch, src_pitch, texels;
    int kind, in;                    /* in: guest -> renderer order */
} ld_guest_rows;

static void ld_guest_rows_run(void* ctx, u32 begin, u32 end)
{
    const ld_guest_rows* r = (const ld_guest_rows*)ctx;
    for (u32 y = begin; y < end; y++) {
        u8* d = r->dst + (SIZE_T)y * r->dst_pitch;
        const u8* s = r->src + (SIZE_T)y * r->src_pitch;
        if (r->in) ld_guest_row_in(d, s, r->texels, r->kind);
        else       ld_guest_row_out(d, s, r->texels, r->kind);
    }
}

static ID3D12Resource* ld_guest_buffer(D3D12_HEAP_TYPE type, UINT64 bytes)
{
    D3D12_HEAP_PROPERTIES hp = {0}; hp.Type = type;
    D3D12_RESOURCE_DESC bd = {0};
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; bd.Width = bytes;
    bd.Height = 1; bd.DepthOrArraySize = 1; bd.MipLevels = 1;
    bd.Format = DXGI_FORMAT_UNKNOWN; bd.SampleDesc.Count = 1;
    bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ID3D12Resource* buffer = NULL;
    if (FAILED(g.dev->lpVtbl->CreateCommittedResource(g.dev, &hp, D3D12_HEAP_FLAG_NONE, &bd,
            type == D3D12_HEAP_TYPE_READBACK ? D3D12_RESOURCE_STATE_COPY_DEST
                                             : D3D12_RESOURCE_STATE_GENERIC_READ,
            NULL, &IID_ID3D12Resource, (void**)&buffer)))
        return NULL;
    return buffer;
}

/* Read-back buffer of rsx_live_draw_guest_read, kept between calls: every use
 * ends with a flush that waits for the GPU, so nothing still refers to it
 * when the next call starts. Released in rsx_live_draw_shutdown. */
static ID3D12Resource* s_guest_rb;
static UINT64          s_guest_rb_bytes;

/* What guest memory already holds of each resource NV3089 reads out.
 *
 * A read-back costs a GPU wait, and the first version paid one per call:
 * every blit arrives as two strips (1024 + 256 columns), four or five blits a
 * frame, menus included. Three things cut that to about one wait a frame:
 *  - a read-back covers whole surface rows, so the second strip of a blit
 *    finds its bytes already written;
 *  - each source remembers the write stamp it was read back at, and a
 *    transfer of rows that are still current does nothing;
 *  - when one source has to be read back, every other source a transfer used
 *    this frame or the last and that has changed since is read back in the
 *    same submission (the blits of a frame come in a run, after the draws).
 * Writing a source early is harmless: the bytes are the surface's own, in
 * the place the guest keeps them; if it is drawn again before its transfer,
 * the stamp differs and it is read back again. */
typedef struct {
    int kind;                 /* 0 = free, 1 = colour surface, 2 = zeta */
    u32 index;
    ID3D12Resource* res;      /* the resource read back (a recreated one is a miss) */
    u64 stamp;                /* its write stamp at that moment */
    u32 pitch;                /* guest row pitch the rows were written at */
    u32 x0, x1, y0, y1;       /* texels of it that guest memory holds */
    u32 frame;                /* last frame a transfer read it */
    /* LD_NV3089_LAG: a copy recorded but not waited for. It is delivered to
     * guest memory by a later transfer of the same source, once the list
     * that carries it has been fenced. */
    ID3D12Resource* pend_buf; /* read-back buffer of this source */
    UINT64 pend_bytes;
    int pend_issued;          /* pend_buf has a copy in flight (or landed, undelivered) */
    u64 pend_fence;           /* fence value that completes it */
    ID3D12Resource* pend_res; /* what was copied, and its stamp then */
    u64 pend_stamp;
    u32 pend_pitch, pend_base, pend_texel, pend_rb_pitch;
    int pend_row_kind;
    u32 px0, px1, py0, py1;
    /* The hand-over to helper threads (rsx_live_draw_handover_copy) */
    u32 hpitch, hx0, hx1, hy0, hy1;   /* texels its transfers have asked for */
    u32 ho_batch;                     /* s_ho.batch when its copy is in that batch */
    ID3D12Resource* ho_res; u64 ho_stamp;
    const u8* ho_px; u32 ho_rb_pitch, ho_texel, ho_x0, ho_x1, ho_y0, ho_y1;
    int ho_row_kind;
} ld_guest_src;
#define LD_GUEST_SRCS 8
static ld_guest_src s_guest_src[LD_GUEST_SRCS];
static struct {
    u64 reads, cached, flushes, batched, uploads, wait_qpc, copy_qpc;
    u64 lag_issued, lag_delivered, lag_qpc, wrote_qpc;
    u64 ahead, ahead_hit;             /* read before the title asked; found current then */
} s_guest_stats;

/* LD_NV3089_LAG (default 0). 1 = never wait for the GPU in a transfer: the
 * read-back of a source is recorded and left to complete with the frame's
 * normal submissions, and guest memory receives it at the next transfer of
 * that source -- one scene late. The default (0) is exact: guest memory holds
 * the current surface before the guest copy runs, at the price of one GPU
 * wait per scene. Whether the title tolerates the late data is what the
 * switch is for; it already composes with the previous frame's layer. */
static int ld_nv3089_lag(void)
{
    static int on = -1;
    if (on < 0) {
        const char* e = getenv("LD_NV3089_LAG");
        on = e && ld_render_scale() == 1u ? atoi(e) != 0 : 0;
        fprintf(stderr, "[nv3089-guest] LD_NV3089_LAG=%d: read-backs %s\n", on,
                on ? "delivered one transfer late, no GPU wait"
                   : "waited for (exact)");
    }
    return on;
}
static void ld_guest_src_drop(ld_guest_src* e)
{
    if (e->pend_buf) retire_texture(e->pend_buf);   /* a copy into it may still be recorded */
    memset(e, 0, sizeof(*e));
}
static void ld_guest_totals(void)
{
    LARGE_INTEGER f; QueryPerformanceFrequency(&f);
    const double ms = 1000.0 / (double)f.QuadPart;
    fprintf(stderr, "[nv3089-guest] frame %u totals: transfers read=%llu already current=%llu "
                    "GPU waits=%llu (+%llu sources batched) uploads=%llu wait=%.1f ms "
                    "copy=%.1f ms per wait | lag issued=%llu delivered=%llu %.2f ms each | "
                    "uploads %.2f ms each | read ahead=%llu used=%llu\n",
            g_ld_frames, (unsigned long long)s_guest_stats.reads,
            (unsigned long long)s_guest_stats.cached,
            (unsigned long long)s_guest_stats.flushes,
            (unsigned long long)s_guest_stats.batched,
            (unsigned long long)s_guest_stats.uploads,
            s_guest_stats.flushes ? ms * (double)s_guest_stats.wait_qpc / (double)s_guest_stats.flushes : 0.0,
            s_guest_stats.flushes ? ms * (double)s_guest_stats.copy_qpc / (double)s_guest_stats.flushes : 0.0,
            (unsigned long long)s_guest_stats.lag_issued,
            (unsigned long long)s_guest_stats.lag_delivered,
            s_guest_stats.lag_issued ? ms * (double)s_guest_stats.lag_qpc / (double)s_guest_stats.lag_issued : 0.0,
            s_guest_stats.uploads ? ms * (double)s_guest_stats.wrote_qpc / (double)s_guest_stats.uploads : 0.0,
            (unsigned long long)s_guest_stats.ahead, (unsigned long long)s_guest_stats.ahead_hit);
}

static u64 ld_guest_qpc(void)
{
    LARGE_INTEGER t; QueryPerformanceCounter(&t); return (u64)t.QuadPart;
}

/* Current resource, write stamp and size (texels) of a source, or 0 when it
 * is gone. */
static int ld_guest_src_now(int kind, u32 index, ID3D12Resource** res, u64* stamp,
                            u32* w, u32* h)
{
    if (kind == 1) {
        if (index >= g.n_surfaces || !g.surfaces[index].tex) return 0;
        *res = g.surfaces[index].tex; *stamp = g.surfaces[index].last_write_serial;
        *w = g.surfaces[index].w; *h = g.surfaces[index].h;
        return 1;
    }
    if (kind == 2) {
        if (index >= g.n_zdepths || !g.zdepths[index].pack) return 0;
        *res = g.zdepths[index].pack; *stamp = g.zdepths[index].write_gen;
        *w = g.zdepths[index].snapshot_w; *h = g.zdepths[index].snapshot_h;
        return 1;
    }
    return 0;
}

static u32 ld_guest_src_scale(int kind, u32 index)
{
    return kind == 1 ? g.surfaces[index].k : kind == 2 ? g.zdepths[index].k : 1u;
}

/* Bring a zeta's pack up to date for a read-back. A zeta that was only
 * cleared has no published snapshot (texture binds read guest memory for
 * those, on purpose), but the transfer wants what the buffer holds -- the
 * clear value -- so resolve it once and leave the flags as they were. */
static int ld_guest_zeta_ready(u32 i)
{
    zdepth_t* z = &g.zdepths[i];
    if (!z->tex || !z->snapshot || !z->pack) return 0;
    if (z->had_write || z->snapshot_valid)
        return zdepth_snapshot(1u + i) && z->pack;
    if (!z->cleared) return 0;       /* never bound to anything: no content */
    z->had_write = 1;
    const int ok = zdepth_snapshot(1u + i) && z->pack;
    z->had_write = 0; z->snapshot_valid = 0;
    return ok;
}

static int ld_handover_on(void);
/* rsx_live_postfx.h */
static int pf_layer_copy(int kind, u32 index, ID3D12Resource* res, u32 x, u32 y, u32 wt, u32 h, u32 dst_ea, u32 dst_pitch);
static int pf_direct(void);
/* LD_GUEST_LOG=<n>: every n-th frame, each copy between the card and main memory. */
static int ld_guest_log(void)
{
    static int n = -1;
    if (n < 0) { const char* e = getenv("LD_GUEST_LOG"); n = e ? atoi(e) : 0; }
    return n > 0 && g_ld_frames % (u32)n == 0;
}

/* Bring guest memory up to date for every recently used source that is not:
 * one GPU wait for all. `e` = the source a transfer is asking for (the other
 * arguments are the transfer's, for the log), NULL = none (ahead of time). */
static void ld_guest_read_batch(ld_guest_src* e, u32 location, u32 offset, u32 pitch, u32 w, u32 h)
{
    struct {
        ld_guest_src* e; ID3D12Resource* res; D3D12_RESOURCE_STATES state; DXGI_FORMAT fmt;
        int row_kind; u32 texel, rb_pitch, base, k; u64 stamp; UINT64 at;
    } job[LD_GUEST_SRCS];
    u32 n_jobs = 0;
    UINT64 total = 0;
    for (u32 k = 0; k < LD_GUEST_SRCS; k++) {
        ld_guest_src* c = &s_guest_src[k];
        if (!c->kind || c->y1 <= c->y0 || c->x1 <= c->x0) continue;
        ID3D12Resource* cres = NULL; u64 cstamp = 0; u32 cw = 0, ch = 0;
        if (!ld_guest_src_now(c->kind, c->index, &cres, &cstamp, &cw, &ch)) { ld_guest_src_drop(c); continue; }
        if (c != e) {
            if (c->frame + 1u < g_ld_frames) continue;             /* not in use any more */
            if (c->res == cres && c->stamp == cstamp) continue;    /* current */
            if (ld_handover_on()) continue;                             /* on its way to where it is wanted */
            if (c->x1 > cw || c->y1 > ch) { c->res = NULL; continue; }
        }
        if (c->kind == 2 && !ld_guest_zeta_ready(c->index)) {
            if (c == e) {
                static u32 n;
                const zdepth_t* z = &g.zdepths[c->index];
                if (PS3_LOG_FIRST(n, 8))
                    fprintf(stderr, "[nv3089-guest] frame %u read %u:0x%X/%u %ux%u: zeta #%u has no "
                                    "readable depth (written=%d snapshot=%d cleared=%d pack=%d "
                                    "%ux%u), guest memory used as is\n",
                            g_ld_frames, location, offset, pitch, w, h, c->index, z->had_write,
                            z->snapshot_valid, z->cleared, z->pack != NULL,
                            z->snapshot_w, z->snapshot_h);
            }
            continue;
        }
        /* zdepth_snapshot may have replaced nothing, but read the state after it */
        job[n_jobs].e = c;
        if (c->kind == 2) {
            const zdepth_t* z = &g.zdepths[c->index];
            job[n_jobs].res = z->pack; job[n_jobs].state = z->pack_state;
            job[n_jobs].fmt = DXGI_FORMAT_R8G8B8A8_UNORM;
            job[n_jobs].row_kind = LD_GUEST_ROW_RAW; job[n_jobs].base = z->offset;
        } else {
            const surface_t* sf = &g.surfaces[c->index];
            job[n_jobs].res = sf->tex; job[n_jobs].state = D3D12_RESOURCE_STATE_RENDER_TARGET;
            job[n_jobs].fmt = sf->fmt;
            job[n_jobs].row_kind = sf->fmt == DXGI_FORMAT_R16G16B16A16_FLOAT ? LD_GUEST_ROW_FP16
                                                                              : LD_GUEST_ROW_RGBA8;
            job[n_jobs].base = sf->offset;
        }
        job[n_jobs].texel = job[n_jobs].row_kind == LD_GUEST_ROW_FP16 ? 8u : 4u;
        const u32 sk = job[n_jobs].k = ld_guest_src_scale(c->kind, c->index);
        job[n_jobs].rb_pitch = ((c->x1 - c->x0) * sk * job[n_jobs].texel + 255u) & ~255u;   /* 256-align */
        job[n_jobs].stamp = cstamp;
        job[n_jobs].at = total;
        total += ((UINT64)job[n_jobs].rb_pitch * (c->y1 - c->y0) * sk + 511u) & ~(UINT64)511u;  /* 512-align */
        n_jobs++;
    }
    if (!n_jobs) return;
    if (!s_guest_rb || s_guest_rb_bytes < total) {
        if (s_guest_rb) s_guest_rb->lpVtbl->Release(s_guest_rb);
        s_guest_rb = ld_guest_buffer(D3D12_HEAP_TYPE_READBACK, total);
        s_guest_rb_bytes = s_guest_rb ? total : 0;
        if (!s_guest_rb) return;
    }
    for (u32 j = 0; j < n_jobs; j++) {
        const ld_guest_src* c = job[j].e;
        D3D12_RESOURCE_BARRIER b = {0};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition.pResource = job[j].res;
        b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        b.Transition.StateBefore = job[j].state;
        b.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
        g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);
        D3D12_TEXTURE_COPY_LOCATION src = {0}, dst = {0};
        src.pResource = job[j].res; src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst.pResource = s_guest_rb; dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint.Offset = job[j].at;
        dst.PlacedFootprint.Footprint.Format = job[j].fmt;
        const u32 sk = job[j].k;
        dst.PlacedFootprint.Footprint.Width = (c->x1 - c->x0) * sk;
        dst.PlacedFootprint.Footprint.Height = (c->y1 - c->y0) * sk;
        dst.PlacedFootprint.Footprint.Depth = 1;
        dst.PlacedFootprint.Footprint.RowPitch = job[j].rb_pitch;
        D3D12_BOX box = { c->x0 * sk, c->y0 * sk, 0, c->x1 * sk, c->y1 * sk, 1 };
        g.list->lpVtbl->CopyTextureRegion(g.list, &dst, 0, 0, 0, &src, &box);
        b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
        b.Transition.StateAfter = job[j].state;
        g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);
    }
    const u64 t0 = ld_guest_qpc();
    ld_flush(LD_FLUSH_READBACK);                   /* the copies complete on the GPU */
    const u64 t1 = ld_guest_qpc();
    s_guest_stats.flushes++;
    s_guest_stats.batched += n_jobs - 1u;
    s_guest_stats.wait_qpc += t1 - t0;
    if (!g.ready) return;

    u8* px = NULL; D3D12_RANGE rr = {0, (SIZE_T)total};
    if (FAILED(s_guest_rb->lpVtbl->Map(s_guest_rb, 0, &rr, (void**)&px))) return;
    for (u32 j = 0; j < n_jobs; j++) {
        ld_guest_src* c = job[j].e;
        const u32 n = c->x1 - c->x0, bytes = n * job[j].texel;
        u32 rows = 0; u64 nonzero = 0;
        /* The whole rectangle in one mapping: its rows on the helpers too. */
        ld_guest_rows gr;
        gr.dst = (u8*)guest_ptr(0u, job[j].base + c->y0 * c->pitch + c->x0 * job[j].texel,
                                (c->y1 - c->y0 - 1u) * c->pitch + bytes);
        gr.dst_pitch = c->pitch;
        gr.src = px + (SIZE_T)job[j].at; gr.src_pitch = job[j].rb_pitch;
        gr.texels = n; gr.kind = job[j].row_kind; gr.in = 0;
        const int whole = gr.dst != NULL && c->pitch >= bytes && job[j].k == 1u;
        if (whole) rsx_live_draw_parallel(ld_guest_rows_run, &gr, c->y1 - c->y0, 64u);
        for (u32 r = c->y0; r < c->y1; r++, rows++) {
            if (whole) continue;
            u8* out = (u8*)guest_ptr(0u, job[j].base + r * c->pitch + c->x0 * job[j].texel, bytes);
            if (!out) break;
            const u8* in = px + (SIZE_T)job[j].at + (SIZE_T)(r - c->y0) * job[j].k * job[j].rb_pitch;
            __declspec(align(64)) static u8 picked[8192u * 8u];      /* one of k x k (this thread only) */
            if (job[j].k > 1u && bytes <= sizeof picked) {
                const u32 step = job[j].k * job[j].texel;
                for (u32 t = 0; t < n; t++) memcpy(picked + t * job[j].texel, in + t * step, job[j].texel);
                in = picked;
            }
            ld_guest_row_out(out, in, n, job[j].row_kind);
            if (r == c->y0 + (c->y1 - c->y0) / 2u)        /* one row is enough for the log */
                for (u32 k = 0; k < bytes; k++) nonzero += in[k] != 0;
        }
        if (rows == c->y1 - c->y0) { c->res = job[j].res; c->stamp = job[j].stamp; }
        /* The first reads, then one in 512: the first ones fall in the frame
         * that created the surfaces, when they are still empty. */
        { static u32 n_log;
          n_log++;
          if (n_log <= 12u || (n_log & 511u) == 0)
              fprintf(stderr, "[nv3089-guest] frame %u read-back %s %u (0:0x%X/%u) texels %u..%u x "
                              "%u..%u of %u bytes%s: %u rows to guest memory, mid-row non-zero bytes "
                              "%llu of %u\n",
                      g_ld_frames, c->kind == 2 ? "zeta" : "surface", c->index, job[j].base,
                      c->pitch, c->x0, c->x1, c->y0, c->y1, job[j].texel,
                      c == e ? "" : " (batched)", rows, (unsigned long long)nonzero, bytes); }
        if (s_csv_file && s_csv_gate_open)
            fprintf(s_csv_file, "#guest_read,%u,0:0x%X/%u,%u..%ux%u..%u,%s=%u,rows=%u%s\n", g_ld_frames,
                    job[j].base, c->pitch, c->x0, c->x1, c->y0, c->y1,
                    c->kind == 2 ? "zeta" : "surf", c->index, rows, c == e ? "" : ",batched");
    }
    D3D12_RANGE none = {0, 0};
    s_guest_rb->lpVtbl->Unmap(s_guest_rb, 0, &none);
    s_guest_stats.copy_qpc += ld_guest_qpc() - t1;
    if (s_csv_file && s_csv_gate_open) fflush(s_csv_file);
    /* Where the time goes, once every 512 submissions. */
    if ((s_guest_stats.flushes & 511u) == 0) ld_guest_totals();
}

/* What the renderer holds of a local rectangle: 2 = a zeta, 1 = a colour
 * surface, 0 = nothing; with its index and the rectangle in its texels. */
static int ld_guest_find(u32 location, u32 offset, u32 pitch, u32 w, u32 h,
                         u32* o_index, u32* ox, u32* oy, u32* ow)
{
    int kind = 0; u32 index = 0, x = 0, y = 0, wt = w;
    /* A zeta first: the colour surface at a zeta's address, when there is
     * one, is the nominal target of colourless passes (ld_ct_select) and
     * holds nothing. The byte must be inside the zeta's own rows at the
     * zeta's own pitch (see ld_guest_surface). The pack is the Z24S8 word as
     * the guest stores it. */
    for (u32 i = 0; i < g.n_zdepths && !kind; i++) {
        const zdepth_t* z = &g.zdepths[i];
        if (z->location != location || offset < z->offset || !z->pack) continue;
        const u32 zp = z->pitch ? z->pitch : z->snapshot_w * 4u;
        if (zp != pitch) continue;
        const u32 d = offset - z->offset, zy = d / pitch, zx = (d % pitch) / 4u;
        if ((d % pitch) % 4u || zx + w > z->snapshot_w || zy + h > z->snapshot_h) continue;
        kind = 2; index = i; x = zx; y = zy; wt = w;
    }
    if (!kind) {
        const int si = ld_guest_surface(location, offset, pitch, w, h, &x, &y, &wt);
        if (si >= 0 && !(g.surfaces[si].ct0_ghost && !g.surfaces[si].last_write_serial)) {
            ld_view_pull((u32)si, 0);
            kind = 1; index = (u32)si;
        }
    }
    *o_index = index; *ox = x; *oy = y; *ow = wt;
    return kind;
}

/* The renderer has nothing to do (FIFO empty, or waiting on a label): read the
 * finished scene back now instead of when the title asks for it. Twisted Metal
 * hands its scene to SPU post-processing every frame; the RSX thread sat idle
 * for milliseconds before that and then made the SPUs wait ~2 ms for the GPU.
 * Always safe: a source drawn to after this is read again at the transfer.
 * It is "finished" when about as much was drawn as before the last hand-over
 * and nothing came since the previous call. LD_READ_AHEAD=0 = off. */
static u64 ld_packets_seen(void);
static u64 s_ra_at, s_ra_expect, s_ra_last;
static int s_ra_done;
static void ld_read_ahead_handed_over(void)
{
    s_ra_expect = ld_packets_seen() - s_ra_at;
    s_ra_at = ld_packets_seen();
    s_ra_done = 0;
}
/* ---------------------------------------------------------------------------
 * The scene's hand-over on helper threads (LD_HANDOVER=1)
 *
 * A title that post-processes on SPUs copies its finished scene from local to
 * main memory and then signals with NV4097_NOTIFY. Done in place, the FIFO
 * thread waits for the GPU and copies ~14 MB twice (into local memory, then
 * on to main memory) before it may start the next scene: 3 ms of a 20 ms
 * Twisted Metal frame. Here the GPU copies are submitted without waiting, and
 * helper threads wait for them, write the rows straight to main memory and
 * then do the NOTIFY.
 *
 * What the FIFO thread does next runs ahead of these copies. It waits for them
 * (rsx_live_draw_handover_join) where it would read what they write, before
 * the next hand-over, and before every other signal to the title except a
 * semaphore RELEASE. That exception is why the host turns this on per title.
 * Local guest memory does not get the pixels: a transfer that needs them there
 * reads them back as before.
 * -----------------------------------------------------------------------*/
#define HO_THREADS 3
#define HO_CHUNK_ROWS 44u
#define HO_CHUNKS 512
typedef struct { const u8* src; u32 src_pitch, dst_ea, dst_pitch, texels, rows; int kind; } ho_chunk;
static struct {
    int on, up;
    ID3D12Resource* rb; u8* px; UINT64 rb_bytes;
    u32 batch;                        /* number of the batch in use, 0 = none yet */
    u64 fence;                        /* the GPU copies are done at this value */
    ho_chunk chunk[HO_CHUNKS];
    volatile LONG tail, head;         /* published, claimed; both only ever grow */
    LONG first;                       /* tail when this batch began */
    volatile LONG left;               /* chunks not finished, + 1 while open */
    volatile LONG busy, open;
    volatile LONG gen;                /* wakes the helpers */
    void (*then)(u32); u32 then_arg;
    struct { u32 lo, hi; } out[16]; u32 n_out;   /* main memory written by this batch */
    u64 batches, served, joins, join_qpc;
} s_ho = { -1 };
extern void cellGcm_store_main(u32 ea, const u8* src, u32 n);   /* cellGcmSys.c: with reservation bookkeeping */

static void ho_finished(LONG n)
{
    if (InterlockedExchangeAdd(&s_ho.left, -n) != n) return;
    if (s_ho.then) s_ho.then(s_ho.then_arg);
    InterlockedExchange(&s_ho.busy, 0);
    WakeByAddressAll((PVOID)&s_ho.busy);
}

static void ho_chunk_run(const ho_chunk* c)
{
    __declspec(align(64)) u8 row[16384];
    const u32 bytes = c->texels * (c->kind == LD_GUEST_ROW_FP16 ? 8u : 4u);
    for (u32 y = 0; y < c->rows; y++) {
        const u8* in = c->src + (SIZE_T)y * c->src_pitch;
        if (c->kind != LD_GUEST_ROW_RAW) { ld_guest_row_out(row, in, c->texels, c->kind); in = row; }
        cellGcm_store_main(c->dst_ea + y * c->dst_pitch, in, bytes);
    }
}

static DWORD WINAPI ho_thread(LPVOID p)
{
    (void)p;
    const char* e = getenv("LD_FETCH_AFFINITY");
    if (!e) e = getenv("TM_JQ_AFFINITY");
    if (e) SetThreadAffinityMask(GetCurrentThread(), (DWORD_PTR)_strtoui64(e, NULL, 16));
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    HANDLE ev = CreateEventA(NULL, FALSE, FALSE, NULL);
    for (;;) {
        LONG seen = ReadAcquire(&s_ho.gen);
        const LONG h = ReadAcquire(&s_ho.head);
        if (h == ReadAcquire(&s_ho.tail)) {
            if (ReadAcquire(&s_ho.gen) == seen) WaitOnAddress(&s_ho.gen, &seen, sizeof seen, INFINITE);
            continue;
        }
        if (InterlockedCompareExchange(&s_ho.head, h + 1, h) != h) continue;
        /* The claimed chunk keeps its batch busy: nothing below is reused. */
        const u64 want = s_ho.fence;
        while (g.fence->lpVtbl->GetCompletedValue(g.fence) < want) {
            if (FAILED(g.fence->lpVtbl->SetEventOnCompletion(g.fence, want, ev))) { Sleep(1); continue; }
            WaitForSingleObject(ev, 100);
        }
        ho_chunk_run(&s_ho.chunk[(u32)h % HO_CHUNKS]);
        ho_finished(1);
    }
}

static int ld_handover_on(void)
{
    if (s_ho.on < 0) {
        const char* e = getenv("LD_HANDOVER");
        s_ho.on = e ? atoi(e) != 0 : 0;
        fprintf(stderr, "[handover] LD_HANDOVER=%d\n", s_ho.on);
    }
    if (s_ho.on && !s_ho.up) {
        s_ho.up = 1;
        for (int i = 0; i < HO_THREADS; i++) {
            HANDLE t = CreateThread(NULL, 0, ho_thread, NULL, 0, NULL);
            if (t) CloseHandle(t);
            else if (!i) s_ho.on = 0;
        }
    }
    return s_ho.on;
}

/* RSX thread. Wait for the hand-over when it writes any of [ea, ea + bytes);
 * bytes 0 = in any case. */
void rsx_live_draw_handover_join(u32 ea, u32 bytes)
{
    if (!ReadAcquire(&s_ho.busy)) return;
    if (bytes) {
        u32 i = 0;
        while (i < s_ho.n_out && (ea >= s_ho.out[i].hi || (u64)ea + bytes <= s_ho.out[i].lo)) i++;
        if (i == s_ho.n_out) return;
    }
    const u64 t0 = ld_guest_qpc();
    if (s_ho.open) { s_ho.open = 0; ho_finished(1); }
    LONG one = 1;
    for (u32 spin = 0; ReadAcquire(&s_ho.busy); spin++) {
        if (spin < 2000u) _mm_pause();
        else WaitOnAddress(&s_ho.busy, &one, sizeof one, 50);
    }
    s_ho.joins++;
    s_ho.join_qpc += ld_guest_qpc() - t0;
}

/* RSX thread. Run fn(arg) after the copies queued so far. 0 = nothing is
 * queued, the caller does it itself. */
int rsx_live_draw_handover_then(void (*fn)(u32), u32 arg)
{
    if (!ReadAcquire(&s_ho.busy) || !s_ho.open) return 0;
    s_ho.then = fn; s_ho.then_arg = arg;
    s_ho.open = 0;
    ho_finished(1);
    return 1;
}

static void ho_push(const u8* src, u32 src_pitch, u32 dst_ea, u32 dst_pitch, u32 texels, u32 rows, int kind)
{
    LONG n = 0, at = s_ho.tail;
    for (u32 y = 0; y < rows; y += HO_CHUNK_ROWS, n++) {
        ho_chunk* c = &s_ho.chunk[(u32)(at + n) % HO_CHUNKS];
        c->src = src + (SIZE_T)y * src_pitch; c->src_pitch = src_pitch;
        c->dst_ea = dst_ea + y * dst_pitch; c->dst_pitch = dst_pitch;
        c->texels = texels; c->kind = kind;
        c->rows = rows - y < HO_CHUNK_ROWS ? rows - y : HO_CHUNK_ROWS;
    }
    const u32 end = dst_ea + (rows - 1u) * dst_pitch + texels * (kind == LD_GUEST_ROW_FP16 ? 8u : 4u);
    s_ho.out[s_ho.n_out].lo = dst_ea; s_ho.out[s_ho.n_out++].hi = end;
    InterlockedExchangeAdd(&s_ho.left, n);
    InterlockedExchange(&s_ho.tail, at + n);
    InterlockedIncrement(&s_ho.gen);
    WakeByAddressAll((PVOID)&s_ho.gen);
}

/* Record and submit the copies of every source the last hand-overs used. */
static int ho_begin(void)
{
    struct { ld_guest_src* e; ID3D12Resource* res; D3D12_RESOURCE_STATES state; DXGI_FORMAT fmt; UINT64 at; u64 stamp; } job[LD_GUEST_SRCS];
    u32 n = 0; UINT64 total = 0;
    rsx_live_draw_handover_join(0, 0);
    for (u32 k = 0; k < LD_GUEST_SRCS; k++) {
        ld_guest_src* c = &s_guest_src[k];
        ID3D12Resource* res; u64 stamp; u32 rw, rh;
        if (!c->kind || c->hx1 <= c->hx0 || c->hy1 <= c->hy0 || c->frame + 1u < g_ld_frames) continue;
        if (!ld_guest_src_now(c->kind, c->index, &res, &stamp, &rw, &rh) || c->hx1 > rw || c->hy1 > rh) continue;
        if (ld_guest_src_scale(c->kind, c->index) > 1u) continue;
        if (c->kind == 2 && !ld_guest_zeta_ready(c->index)) continue;
        job[n].e = c; job[n].stamp = stamp; job[n].at = total;
        if (c->kind == 2) {
            const zdepth_t* z = &g.zdepths[c->index];
            job[n].res = z->pack; job[n].state = z->pack_state; job[n].fmt = DXGI_FORMAT_R8G8B8A8_UNORM;
            c->ho_row_kind = LD_GUEST_ROW_RAW;
        } else {
            const surface_t* sf = &g.surfaces[c->index];
            job[n].res = sf->tex; job[n].state = D3D12_RESOURCE_STATE_RENDER_TARGET; job[n].fmt = sf->fmt;
            c->ho_row_kind = sf->fmt == DXGI_FORMAT_R16G16B16A16_FLOAT ? LD_GUEST_ROW_FP16 : LD_GUEST_ROW_RGBA8;
        }
        c->ho_texel = c->ho_row_kind == LD_GUEST_ROW_FP16 ? 8u : 4u;
        c->ho_rb_pitch = ((c->hx1 - c->hx0) * c->ho_texel + 255u) & ~255u;
        total += ((UINT64)c->ho_rb_pitch * (c->hy1 - c->hy0) + 511u) & ~(UINT64)511u;
        n++;
    }
    if (!n || !g.ready) return 0;
    if (!s_ho.rb || s_ho.rb_bytes < total) {
        /* The join above: no helper reads it; the GPU finished with it before that. */
        if (s_ho.rb) s_ho.rb->lpVtbl->Release(s_ho.rb);
        s_ho.px = NULL;
        s_ho.rb = ld_guest_buffer(D3D12_HEAP_TYPE_READBACK, total);
        s_ho.rb_bytes = s_ho.rb ? total : 0;
        if (!s_ho.rb) return 0;
        if (FAILED(s_ho.rb->lpVtbl->Map(s_ho.rb, 0, NULL, (void**)&s_ho.px))) {
            s_ho.rb->lpVtbl->Release(s_ho.rb);
            s_ho.rb = NULL; s_ho.rb_bytes = 0; s_ho.px = NULL;
            return 0;
        }
    }
    s_ho.batch++;
    for (u32 j = 0; j < n; j++) {
        ld_guest_src* c = job[j].e;
        D3D12_RESOURCE_BARRIER b = {0};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition.pResource = job[j].res;
        b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        b.Transition.StateBefore = job[j].state;
        b.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
        g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);
        D3D12_TEXTURE_COPY_LOCATION src = {0}, dst = {0};
        src.pResource = job[j].res; src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst.pResource = s_ho.rb; dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint.Offset = job[j].at;
        dst.PlacedFootprint.Footprint.Format = job[j].fmt;
        dst.PlacedFootprint.Footprint.Width = c->hx1 - c->hx0;
        dst.PlacedFootprint.Footprint.Height = c->hy1 - c->hy0;
        dst.PlacedFootprint.Footprint.Depth = 1;
        dst.PlacedFootprint.Footprint.RowPitch = c->ho_rb_pitch;
        D3D12_BOX box = { c->hx0, c->hy0, 0, c->hx1, c->hy1, 1 };
        g.list->lpVtbl->CopyTextureRegion(g.list, &dst, 0, 0, 0, &src, &box);
        b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
        b.Transition.StateAfter = job[j].state;
        g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);
        c->ho_batch = s_ho.batch; c->ho_res = job[j].res; c->ho_stamp = job[j].stamp;
        c->ho_px = s_ho.px + (SIZE_T)job[j].at;
        c->ho_x0 = c->hx0; c->ho_x1 = c->hx1; c->ho_y0 = c->hy0; c->ho_y1 = c->hy1;
    }
    const u64 before = g.fence_value;
    ld_submit_nowait();
    if (g.fence_value == before) ld_flush(LD_FLUSH_READBACK);   /* no free allocator: wait here */
    if (!g.ready) return 0;
    s_ho.fence = g.fence_value;
    s_ho.first = s_ho.tail;
    s_ho.n_out = 0;
    s_ho.then = NULL;
    s_ho.left = 1; s_ho.open = 1;
    InterlockedExchange(&s_ho.busy, 1);
    s_ho.batches++;
    if (s_ho.batches == 1u || (s_ho.batches & 1023u) == 0) {
        LARGE_INTEGER f; QueryPerformanceFrequency(&f);
        fprintf(stderr, "[handover] frame %u: %llu hand-overs on the helpers (%u sources, %llu KB), %llu copies, "
                        "waited for %llu times, %.2f ms each\n", g_ld_frames, (unsigned long long)s_ho.batches, n,
                (unsigned long long)(total >> 10), (unsigned long long)s_ho.served, (unsigned long long)s_ho.joins,
                s_ho.joins ? 1000.0 * (double)s_ho.join_qpc / (double)f.QuadPart / (double)s_ho.joins : 0.0);
    }
    return 1;
}

/* An unscaled copy of a local rectangle (w, h in 32-bit pixels) to main memory
 * at dst_ea: queued for the helpers when the renderer holds the pixels. 0 =
 * not handled, the caller copies as usual. */
int rsx_live_draw_handover_copy(u32 offset, u32 pitch, u32 w, u32 h, u32 dst_ea, u32 dst_pitch)
{
    if (!g.ready || !pitch || !w || !h || w * 4u > 16384u || !ld_nv3089_guest() || ld_nv3089_lag() || !ld_handover_on())
        return 0;
    u32 index, x, y, wt;
    const int kind = ld_guest_find(0u, offset, pitch, w, h, &index, &x, &y, &wt);
    ld_guest_src* e = NULL;
    for (u32 k = 0; k < LD_GUEST_SRCS && kind; k++)
        if (s_guest_src[k].kind == kind && s_guest_src[k].index == index) e = &s_guest_src[k];
    ID3D12Resource* res; u64 stamp; u32 rw, rh;
    if (!e || !ld_guest_src_now(kind, index, &res, &stamp, &rw, &rh)) return 0;
    if (e->hpitch != pitch || e->hx1 <= e->hx0) { e->hpitch = pitch; e->hx0 = x; e->hx1 = x + wt; e->hy0 = y; e->hy1 = y + h; }
    else {
        if (x < e->hx0) e->hx0 = x;
        if (x + wt > e->hx1) e->hx1 = x + wt;
        if (y < e->hy0) e->hy0 = y;
        if (y + h > e->hy1) e->hy1 = y + h;
    }
    const int again = e->frame + 1u >= g_ld_frames;      /* used by the last frame too: a pattern */
    e->frame = g_ld_frames;
    if (ld_guest_log()) fprintf(stderr, "[guest-log] frame %u read-back kind %d surface %u at %u,%u %ux%u -> 0x%08X pitch %u\n", g_ld_frames, kind, index, x, y, wt, h, dst_ea, dst_pitch);
    if (pf_layer_copy(kind, index, res, x, y, wt, h, dst_ea, dst_pitch)) return 1;
    if (ld_guest_src_scale(kind, index) > 1u) return 0;
    if (!(ReadAcquire(&s_ho.busy) && s_ho.open)) {
        if (!again) return 0;
        if (!ho_begin()) return 0;
        ld_read_ahead_handed_over();
    } else if (s_ho.tail == s_ho.first && (e->ho_batch != s_ho.batch || e->ho_res != res || e->ho_stamp != stamp)) {
        if (!ho_begin()) return 0;           /* begun ahead of time, and drawn to since */
        ld_read_ahead_handed_over();
    } else if (s_ra_done) { s_guest_stats.ahead_hit++; ld_read_ahead_handed_over(); }
    /* (hx0.. may have grown just now: the copy's own rectangle is what it was
     * made with, so compare with that.) */
    if (e->ho_batch != s_ho.batch || e->ho_res != res || e->ho_stamp != stamp ||
        x < e->ho_x0 || x + wt > e->ho_x1 || y < e->ho_y0 || y + h > e->ho_y1 ||
        s_ho.n_out >= 16u || s_ho.tail - s_ho.first + (LONG)(h / HO_CHUNK_ROWS + 1u) > HO_CHUNKS)
        return 0;
    ho_push(e->ho_px + (SIZE_T)(y - e->ho_y0) * e->ho_rb_pitch + (SIZE_T)(x - e->ho_x0) * e->ho_texel,
            e->ho_rb_pitch, dst_ea, dst_pitch, wt, h, e->ho_row_kind);
    s_ho.served++;
    return 1;
}

void rsx_live_draw_idle(void)
{
    static int on = -1;
    if (on < 0) { const char* v = getenv("LD_READ_AHEAD"); on = v ? atoi(v) != 0 : 1; }
    if (!on || !g.ready || !ld_nv3089_guest() || ld_nv3089_lag() || pf_direct() || ld_render_scale() > 1u) return;
    const u64 seen = ld_packets_seen(), n = seen - s_ra_at;
    const int still = seen == s_ra_last;
    s_ra_last = seen;
    if (s_ra_done || !still || s_ra_expect < 200u || n * 10u < s_ra_expect * 7u) return;
    s_ra_done = 1;
    s_guest_stats.ahead++;
    if (ld_handover_on()) { if (!(ReadAcquire(&s_ho.busy) && s_ho.open)) ho_begin(); }
    else ld_guest_read_batch(NULL, 0, 0, 0, 0, 0);
}

void rsx_live_draw_guest_read(u32 location, u32 offset, u32 pitch, u32 w, u32 h,
                              u32 dst_location)
{
    LD_SCOPE(LD_T_READ);
    /* Local source on its way to main memory only: a local -> local copy is
     * done on the GPU (ld_blit_gpu), and this renderer keeps no main-memory
     * surface whose pixels guest memory lacks. */
    if (!g.ready || !pitch || !w || !h || location != 0u || dst_location != 1u ||
        !ld_nv3089_guest())
        return;
    s_guest_stats.reads++;
    u32 index = 0, x = 0, y = 0, wt = w;
    const int kind = ld_guest_find(location, offset, pitch, w, h, &index, &x, &y, &wt);
    if (!kind) {
        /* Not on the GPU: guest memory already is the source. */
        static u32 n;
        if (PS3_LOG_FIRST(n, 8))
            fprintf(stderr, "[nv3089-guest] frame %u read %u:0x%X/%u %ux%u: no live surface or "
                            "zeta, guest memory used as is\n",
                    g_ld_frames, location, offset, pitch, w, h);
        return;
    }

    /* The source's entry: its own, else a free one, else the stalest. */
    ld_guest_src* e = NULL;
    for (u32 k = 0; k < LD_GUEST_SRCS; k++)
        if (s_guest_src[k].kind == kind && s_guest_src[k].index == index) { e = &s_guest_src[k]; break; }
    if (!e) {
        e = &s_guest_src[0];
        for (u32 k = 0; k < LD_GUEST_SRCS; k++) {
            if (!s_guest_src[k].kind) { e = &s_guest_src[k]; break; }
            if (s_guest_src[k].frame < e->frame) e = &s_guest_src[k];
        }
        ld_guest_src_drop(e);
        e->kind = kind; e->index = index;
    }
    ID3D12Resource* res = NULL; u64 stamp = 0; u32 rw = 0, rh = 0;
    if (!ld_guest_src_now(kind, index, &res, &stamp, &rw, &rh)) return;
    e->frame = g_ld_frames;
    if (e->res == res && e->stamp == stamp && e->pitch == pitch &&
        x >= e->x0 && x + wt <= e->x1 && y >= e->y0 && y + h <= e->y1) {
        s_guest_stats.cached++;      /* guest memory already holds these rows */
        if (s_ra_done) { s_guest_stats.ahead_hit++; ld_read_ahead_handed_over(); }
        return;
    }
    /* Rows to read back: the transfer's rectangle joined with what the entry
     * held when that is the same layout, so after the first frame the two
     * strips and the repeats settle on one rectangle and one read-back --
     * and no more than the game reads (the HDR target gives up only its
     * 640x352 corner). */
    {
        const u32 texel = kind == 1 && g.surfaces[index].fmt == DXGI_FORMAT_R16G16B16A16_FLOAT ? 8u : 4u;
        u32 nx0 = x, nx1 = x + wt, ny0 = y, ny1 = y + h;
        /* Whole surface rows when the guest pitch has room for them. Reading
         * back only the transfer's own columns (tried for run69, to spare the
         * half of the HDR rows the blit does not copy) left the display
         * striped with layers A and B intact on the GPU, so something reads
         * those rows of local memory beyond what the transfer names. */
        if ((u64)rw * texel <= pitch) { nx0 = 0; nx1 = rw; }
        if (e->res == res && e->pitch == pitch && e->y1 > e->y0 && e->y1 <= rh && e->x1 <= rw) {
            if (e->x0 < nx0) nx0 = e->x0;
            if (e->x1 > nx1) nx1 = e->x1;
            if (e->y0 < ny0) ny0 = e->y0;
            if (e->y1 > ny1) ny1 = e->y1;
        }
        e->res = NULL;               /* (re)read below */
        e->pitch = pitch; e->x0 = nx0; e->x1 = nx1; e->y0 = ny0; e->y1 = ny1;
    }

    if (ld_nv3089_lag()) {
        const u64 t0 = ld_guest_qpc();
        /* Deliver the copy issued by an earlier transfer, if its list has
         * been executed and fenced since (every ld_flush waits). */
        if (e->pend_issued && e->pend_buf &&
            g.fence->lpVtbl->GetCompletedValue(g.fence) >= e->pend_fence) {
            const u32 n = e->px1 - e->px0, bytes = n * e->pend_texel;
            const UINT64 span = (UINT64)e->pend_rb_pitch * (e->py1 - e->py0);
            u8* px = NULL; D3D12_RANGE rr = {0, (SIZE_T)span};
            if (SUCCEEDED(e->pend_buf->lpVtbl->Map(e->pend_buf, 0, &rr, (void**)&px))) {
                for (u32 r = e->py0; r < e->py1; r++) {
                    u8* out = (u8*)guest_ptr(0u, e->pend_base + r * e->pend_pitch +
                                                 e->px0 * e->pend_texel, bytes);
                    if (!out) break;
                    ld_guest_row_out(out, px + (SIZE_T)(r - e->py0) * e->pend_rb_pitch, n,
                                     e->pend_row_kind);
                }
                D3D12_RANGE none = {0, 0};
                e->pend_buf->lpVtbl->Unmap(e->pend_buf, 0, &none);
                s_guest_stats.lag_delivered++;
            }
            e->pend_issued = 0;
        }
        /* Issue a copy of what the source holds now, unless one is in flight
         * or this very content was the last one issued (the second strip of
         * a blit). */
        if (!e->pend_issued &&
            !(e->pend_res == res && e->pend_stamp == stamp && e->pend_pitch == pitch &&
              e->px0 <= e->x0 && e->px1 >= e->x1 && e->py0 <= e->y0 && e->py1 >= e->y1) &&
            (kind != 2 || ld_guest_zeta_ready(index))) {
            ID3D12Resource* from; D3D12_RESOURCE_STATES state; DXGI_FORMAT fmt;
            if (kind == 2) {
                const zdepth_t* z = &g.zdepths[index];
                from = z->pack; state = z->pack_state; fmt = DXGI_FORMAT_R8G8B8A8_UNORM;
                e->pend_row_kind = LD_GUEST_ROW_RAW; e->pend_base = z->offset;
            } else {
                const surface_t* sf = &g.surfaces[index];
                from = sf->tex; state = D3D12_RESOURCE_STATE_RENDER_TARGET; fmt = sf->fmt;
                e->pend_row_kind = fmt == DXGI_FORMAT_R16G16B16A16_FLOAT ? LD_GUEST_ROW_FP16
                                                                          : LD_GUEST_ROW_RGBA8;
                e->pend_base = sf->offset;
            }
            e->pend_texel = e->pend_row_kind == LD_GUEST_ROW_FP16 ? 8u : 4u;
            e->pend_rb_pitch = ((e->x1 - e->x0) * e->pend_texel + 255u) & ~255u;
            const UINT64 need = (UINT64)e->pend_rb_pitch * (e->y1 - e->y0);
            if (!e->pend_buf || e->pend_bytes < need) {
                if (e->pend_buf) e->pend_buf->lpVtbl->Release(e->pend_buf);   /* nothing in flight */
                e->pend_buf = ld_guest_buffer(D3D12_HEAP_TYPE_READBACK, need);
                e->pend_bytes = e->pend_buf ? need : 0;
            }
            if (e->pend_buf) {
                D3D12_RESOURCE_BARRIER b = {0};
                b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                b.Transition.pResource = from;
                b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
                b.Transition.StateBefore = state;
                b.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
                g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);
                D3D12_TEXTURE_COPY_LOCATION src = {0}, dst = {0};
                src.pResource = from; src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
                dst.pResource = e->pend_buf; dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
                dst.PlacedFootprint.Footprint.Format = fmt;
                dst.PlacedFootprint.Footprint.Width = e->x1 - e->x0;
                dst.PlacedFootprint.Footprint.Height = e->y1 - e->y0;
                dst.PlacedFootprint.Footprint.Depth = 1;
                dst.PlacedFootprint.Footprint.RowPitch = e->pend_rb_pitch;
                D3D12_BOX box = { e->x0, e->y0, 0, e->x1, e->y1, 1 };
                g.list->lpVtbl->CopyTextureRegion(g.list, &dst, 0, 0, 0, &src, &box);
                b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
                b.Transition.StateAfter = state;
                g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);
                e->pend_issued = 1;
                e->pend_fence = g.fence_value + 1u;      /* the next ld_flush signals it */
                e->pend_res = res; e->pend_stamp = stamp; e->pend_pitch = pitch;
                e->px0 = e->x0; e->px1 = e->x1; e->py0 = e->y0; e->py1 = e->y1;
                s_guest_stats.lag_issued++;
                if ((s_guest_stats.lag_issued & 2047u) == 0) ld_guest_totals();
            }
        }
        s_guest_stats.lag_qpc += ld_guest_qpc() - t0;
        return;
    }

    ld_read_ahead_handed_over();
    ld_guest_read_batch(e, location, offset, pitch, w, h);
}

/* ---------------------------------------------------------------------------
 * Morphological antialiasing (MLAA) on the GPU
 *
 * For a title that antialiases its finished picture on SPUs (Sony's Edge
 * MLAA) and waits for it every frame: the same kind of filter as one pixel
 * shader, run on the surface the title uploads that picture into, before it
 * draws anything over it. Per pixel and side: is there an edge, how far does
 * it run each way, does the outline turn into this pixel's row at the ends;
 * the outline is then taken as straight from the middle of the turn to the
 * middle of the edge, and the neighbour is mixed in by the area it cuts off.
 * Only pixels on an edge do any work.
 *
 * rsx_live_draw_set_mlaa(ea): on while the guest byte at `ea` is 0 (the
 * title's own switch for its SPU pass, so exactly one of the two runs).
 * LD_MLAA_THRESHOLD=<0..255> (default 16), LD_MLAA_SHOW=1 paints what it mixes.
 * -----------------------------------------------------------------------*/
static u32 s_mlaa_flag_ea;
void rsx_live_draw_set_mlaa(u32 flag_ea) { s_mlaa_flag_ea = flag_ea; }

static ID3D12RootSignature* s_mlaa_rs;
static ID3D12PipelineState* s_mlaa_pso;
static const char s_mlaa_hlsl[] =
    "cbuffer C : register(b0) { int2 size; float thr; uint show; };\n"
    "Texture2D t0 : register(t0);\n"
    "#define RUN 16\n"
    "float4 vs(uint id : SV_VertexID) : SV_Position {\n"
    "    float2 q = float2((id << 1) & 2, id & 2); return float4(q * float2(2, -2) + float2(-1, 1), 0, 1); }\n"
    "float lum(int2 p) { return dot(t0.Load(int3(clamp(p, int2(0, 0), size - 1), 0)).rgb, float3(0.299, 0.587, 0.114)); }\n"
    "bool edge(int2 a, int2 b) { return abs(lum(a) - lum(b)) >= thr; }\n"
    /* From p along `dir`; `n` = the neighbour's offset across the edge.
     * Returns the pixels of edge beyond p; turn = 1 when the outline turns
     * into p's row there (and not into the neighbour's too). */
    "int run(int2 p, int2 dir, int2 n, out float turn) {\n"
    "    turn = 0; int i;\n"
    "    [loop] for (i = 0; i < RUN; i++) {\n"
    "        int2 a = p + dir * i, b = a + dir;\n"
    "        bool mine = edge(a, b), theirs = edge(a + n, b + n);\n"
    "        if (mine || theirs) { turn = (mine && !theirs) ? 1 : 0; return i; }\n"
    "        if (!edge(b, b + n)) return i;\n"
    "    }\n"
    "    return i; }\n"
    /* Area under a line from 0.5 at 0 to 0 at h, over the pixel [d, d+1]. */
    "float cut(float d, float h) { float b = min(d + 1, h); return d >= h ? 0 : 0.5 * ((b - d) - (b * b - d * d) / (2 * h)); }\n"
    "float side(int2 p, int2 along, int2 n) {\n"
    "    float t1, t2; int d1 = run(p, -along, n, t1), d2 = run(p, along, n, t2);\n"
    "    float h = (d1 + d2 + 1) * 0.5; return t1 * cut(d1, h) + t2 * cut(d2, h); }\n"
    "float4 ps(float4 pos : SV_Position) : SV_Target {\n"
    "    int2 p = int2(pos.xy); float4 c = t0.Load(int3(p, 0));\n"
    "    float l = lum(p); float3 add = 0; float total = 0;\n"
    "    static const int2 N[4] = { int2(0, -1), int2(0, 1), int2(-1, 0), int2(1, 0) };\n"
    "    [loop] for (int k = 0; k < 4; k++) {\n"
    "        int2 q = p + N[k];\n"
    "        [branch] if (all(q >= 0) && all(q < size) && abs(lum(q) - l) >= thr) {\n"
    "            float a = side(p, k < 2 ? int2(1, 0) : int2(0, 1), N[k]);\n"
    "            add += a * t0.Load(int3(q, 0)).rgb; total += a; } }\n"
    "    if (total > 1) { add /= total; total = 1; }\n"
    "    if (show) return float4(total * 2, c.g * 0.3, c.b * 0.3, c.a);\n"
    "    return float4(c.rgb * (1 - total) + add, c.a); }\n";

static int ld_mlaa_setup(void)
{
    D3D12_DESCRIPTOR_RANGE range = {0};
    range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV; range.NumDescriptors = 1;
    D3D12_ROOT_PARAMETER p[2] = {0};
    p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    p[0].Constants.Num32BitValues = 4;
    p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    p[1].DescriptorTable.NumDescriptorRanges = 1; p[1].DescriptorTable.pDescriptorRanges = &range;
    D3D12_ROOT_SIGNATURE_DESC rsd = {0};
    rsd.NumParameters = 2; rsd.pParameters = p;
    ID3DBlob *sig = NULL, *err = NULL, *vs = NULL, *ps = NULL;
    if (FAILED(D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1, &sig, &err))) {
        if (err) err->lpVtbl->Release(err);
        return 0;
    }
    HRESULT hr = g.dev->lpVtbl->CreateRootSignature(g.dev, 0, sig->lpVtbl->GetBufferPointer(sig),
                     sig->lpVtbl->GetBufferSize(sig), &IID_ID3D12RootSignature, (void**)&s_mlaa_rs);
    sig->lpVtbl->Release(sig);
    if (FAILED(hr)) return 0;
    if (FAILED(D3DCompile(s_mlaa_hlsl, sizeof(s_mlaa_hlsl) - 1u, "mlaa", NULL, NULL, "vs", "vs_5_0", 0, 0, &vs, &err)) ||
        FAILED(D3DCompile(s_mlaa_hlsl, sizeof(s_mlaa_hlsl) - 1u, "mlaa", NULL, NULL, "ps", "ps_5_0", 0, 0, &ps, &err))) {
        fprintf(stderr, "[mlaa] %s\n", err ? (const char*)err->lpVtbl->GetBufferPointer(err) : "?");
        if (err) err->lpVtbl->Release(err);
        if (vs) vs->lpVtbl->Release(vs);
        return 0;
    }
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pd = {0};
    pd.pRootSignature = s_mlaa_rs;
    pd.VS.pShaderBytecode = vs->lpVtbl->GetBufferPointer(vs); pd.VS.BytecodeLength = vs->lpVtbl->GetBufferSize(vs);
    pd.PS.pShaderBytecode = ps->lpVtbl->GetBufferPointer(ps); pd.PS.BytecodeLength = ps->lpVtbl->GetBufferSize(ps);
    pd.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    pd.SampleMask = 0xFFFFFFFFu;
    pd.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    pd.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pd.NumRenderTargets = 1; pd.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM; pd.SampleDesc.Count = 1;
    hr = g.dev->lpVtbl->CreateGraphicsPipelineState(g.dev, &pd, &IID_ID3D12PipelineState, (void**)&s_mlaa_pso);
    vs->lpVtbl->Release(vs); ps->lpVtbl->Release(ps);
    if (FAILED(hr)) { fprintf(stderr, "[mlaa] pipeline hr=0x%08lX\n", (unsigned long)hr); return 0; }
    return 1;
}

static ID3D12Resource* ld_ups_depth(void);
static void hdr_light(void* tex, u32 si);      /* rsx_hdr.h */
#include "rsx_live_postfx.h"
#include "rsx_live_ups.h"

static void ld_mlaa_run(u32 si, u32 h);
/* The second player's view at vehicle select has been finished on the card inside the whole picture, and the
 * title samples it by the address of its first pixel there (Twisted Metal: 0x01190000 + 352 rows + 256 pixels).
 * No surface begins there, so the draw read guest memory, which only has the title's own unfinished copy: the view
 * stood still in the wrong colours. It gets a surface of its own, a copy of that part. */
static void ld_split_window(u32 si, u32 x, u32 y, u32 w, u32 h)
{
    const surface_t* s = &g.surfaces[si];
    if ((!x && !y) || !s->pitch || (s->w == w && s->h == h)) return;
    const u32 pitch = s->pitch, v = surface_get(s->location, s->offset + y * pitch + x * 4u, w, h, s->fmt);
    if (v == LD_INVALID_SURFACE || v == si) return;
    if (!g.surfaces[v].last_write_serial) g.surfaces[v].window = 1;
    g.surfaces[v].pitch = pitch;
    ld_view_pull(v, 0);
}
/* A rectangle of surface `si` has just been filled from guest memory (src_ea).
 * The title uploads its picture in strips: run the picture's own passes once
 * they reach from the left edge to the right one. */
static void ld_picture_uploaded(u32 si, u32 x, u32 y, u32 w, u32 h, u32 src_ea)
{
    static u32 next_si = ~0u, next_x, next_y, next_h, next_frame, first_ea;
    surface_t* s = &g.surfaces[si];
    if (s->fmt != DXGI_FORMAT_R8G8B8A8_UNORM || s->w < 1024u) return;
    const int joined = next_si == si && next_x == x && next_y == y && next_h == h && next_frame == g_ld_frames;
    next_si = ~0u;
    { const int v = pf_split_view(src_ea);             /* its views come one by one, each whole */
      if (v >= 0 && w == s_pf.p_lay->w && h == s_pf.p_lay->h) {
          ld_postfx_uploaded(si, x, y, h, src_ea);
          /* The surface may be one of the view's own size: the whole picture gets it too,
           * and the antialiasing once both are there. */
          u32 ox, oy;
          const int whole = ld_view_parent(si, &ox, &oy);
          ld_view_flush(si);
          if (whole < 0) ld_split_window(si, x, y, w, h);
          const u32 pic = whole >= 0 ? (u32)whole : si;
          if ((u32)v + 1u == s_pf.p_lay->views && g.surfaces[pic].h >= PF_H) ld_mlaa_run(pic, PF_H);
          return;
      } }
    if (x && !joined) return;
    if (!x) first_ea = src_ea;
    if (x + w < s->w) { next_si = si; next_x = x + w; next_y = y; next_h = h; next_frame = g_ld_frames; return; }
    if (y || h * 16u < s->h * 15u) return;             /* a part of the picture, not the picture */
    ld_postfx_uploaded(si, 0, y, h, first_ea);
    if (!ups_shown()) ld_mlaa_run(si, h);      /* DLSS has smoothed it already */
}

static void ld_mlaa_run(u32 si, u32 h)
{
    static int failed;
    surface_t* s = &g.surfaces[si];
    if (!s_mlaa_flag_ea || failed) return;
    { extern u8* vm_base; if (!vm_base || vm_base[s_mlaa_flag_ea]) return; }
    if (!s_mlaa_pso && !ld_mlaa_setup()) {
        failed = 1;
        fprintf(stderr, "[mlaa] setup failed: no antialiasing\n");
        return;
    }
    const u32 copy = surface_feedback_srv(si);
    if (copy == SRV_WHITE) return;
    u32 slots[SRV_TABLE_SIZE];
    for (u32 i = 0; i < SRV_TABLE_SIZE; i++) slots[i] = SRV_WHITE;
    slots[0] = copy;
    const D3D12_GPU_DESCRIPTOR_HANDLE table = srv_table(slots);
    if (!table.ptr) return;
    static float thr = -1.0f; static u32 show;
    if (thr < 0.0f) {
        const char* e = getenv("LD_MLAA_THRESHOLD");
        thr = (float)(e ? atof(e) : 16.0) / 255.0f;
        e = getenv("LD_MLAA_SHOW"); show = e && atoi(e);
        fprintf(stderr, "[mlaa] GPU antialiasing on: surface %u, %ux%u, threshold %.0f\n", si, s->w, h, thr * 255.0f);
    }
    D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtv_handle(LD_SWAP_BUFFERS + si);
    g.list->lpVtbl->OMSetRenderTargets(g.list, 1, &rtv, FALSE, NULL);
    ID3D12DescriptorHeap* heaps[] = {g.srv_heap, g.smp_heap};
    g.list->lpVtbl->SetDescriptorHeaps(g.list, 2, heaps);
    g.list->lpVtbl->SetPipelineState(g.list, s_mlaa_pso);
    g_ld_list_epoch++;
    g.list->lpVtbl->SetGraphicsRootSignature(g.list, s_mlaa_rs);
    u32 c[4] = { s->w * s->k, h * s->k, 0, show };
    memcpy(&c[2], &thr, 4);
    g.list->lpVtbl->SetGraphicsRoot32BitConstants(g.list, 0, 4, c, 0);
    g.list->lpVtbl->SetGraphicsRootDescriptorTable(g.list, 1, table);
    D3D12_VIEWPORT vp = { 0.0f, 0.0f, (float)(s->w * s->k), (float)(h * s->k), 0.0f, 1.0f };
    D3D12_RECT sc = { 0, 0, (LONG)(s->w * s->k), (LONG)(h * s->k) };
    g.list->lpVtbl->RSSetViewports(g.list, 1, &vp);
    g.list->lpVtbl->RSSetScissorRects(g.list, 1, &sc);
    g.list->lpVtbl->IASetPrimitiveTopology(g.list, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    g.list->lpVtbl->DrawInstanced(g.list, 3, 1, 0, 0);
    ld_surface_note_write(si, LD_SURFACE_WRITE_DRAW);
}

void rsx_live_draw_guest_wrote(u32 location, u32 offset, u32 pitch, u32 w, u32 h,
                               u32 src_location)
{
    LD_SCOPE(LD_T_WROTE);
    /* Main memory into a local live surface only: what a local -> local copy
     * writes is already there (GPU copy), and a main-memory destination is
     * plain guest memory for this renderer. */
    if (!g.ready || !pitch || !w || !h || location != 0u || src_location != 1u ||
        !ld_nv3089_guest())
        return;
    if (ld_shared_place(location, offset)) {      /* the finished picture */
        pf_take_now(s_pf.src_ea);
        if (s_frame_part == LD_FRAME_SCENE) ld_frame_goes(LD_FRAME_UPLOADED);
    }
    u32 x = 0, y = 0, wt = w;
    const int di = ld_guest_surface(location, offset, pitch, w, h, &x, &y, &wt);
    if (di < 0) {
        /* No surface: a later bind of this address reads guest memory, which
         * now holds the pixels. */
        static u32 n;
        if (PS3_LOG_FIRST(n, 8))
            fprintf(stderr, "[nv3089-guest] wrote %u:0x%X/%u %ux%u: no live surface, nothing "
                            "to upload\n", location, offset, pitch, w, h);
        return;
    }
    surface_t* s = &g.surfaces[di];
    const u64 wrote_t0 = ld_guest_qpc();
    const int kind = s->fmt == DXGI_FORMAT_R16G16B16A16_FLOAT ? LD_GUEST_ROW_FP16
                                                              : LD_GUEST_ROW_RGBA8;
    const u32 texel = kind == LD_GUEST_ROW_FP16 ? 8u : 4u;
    const u32 sk = s->k, up_pitch = (wt * sk * texel + 255u) & ~255u, up_rows = h * sk;
    if (ld_guest_log()) fprintf(stderr, "[guest-log] frame %u upload 0x%08X -> surface %d (0x%X, %ux%u) at %u,%u %ux%u\n", g_ld_frames, s_pf.src_ea, di, s->offset, s->w, s->h, x, y, wt, h);
    if (pf_replaces((u32)di, h, s_pf.src_ea)) {          /* what it holds is not the picture: do not carry it over */
        ld_surface_note_write((u32)di, LD_SURFACE_WRITE_BLIT);
        s_guest_stats.uploads++;
        ld_picture_uploaded((u32)di, x, y, wt, h, s_pf.src_ea);
        ld_view_flush((u32)di);
        s_guest_stats.wrote_qpc += ld_guest_qpc() - wrote_t0;
        return;
    }
    /* Out of the upload ring (recycled only behind a waiting flush, like the
     * textures uploaded through it): a buffer of its own per upload cost
     * 0.9 ms each, about three a frame in a Twisted Metal match. The buffer
     * stays as the fallback for a full ring. */
    ID3D12Resource* up = NULL;
    u8* px = NULL;
    u32 up_at = (g.upload_used + 511u) & ~511u;
    if (g.upload_mapped && (u64)up_at + (u64)up_pitch * up_rows <= UPLOAD_SIZE) {
        px = g.upload_mapped + up_at;
        g.upload_used = up_at + up_pitch * up_rows;
        ld_profile_note_ring_highwater();
    } else {
        D3D12_RANGE none = {0, 0};
        up_at = 0;
        up = ld_guest_buffer(D3D12_HEAP_TYPE_UPLOAD, (UINT64)up_pitch * up_rows);
        if (!up) return;
        if (FAILED(up->lpVtbl->Map(up, 0, &none, (void**)&px))) { up->lpVtbl->Release(up); return; }
    }
    u32 rows = 0;
    ld_guest_rows gr;
    gr.src = sk == 1u ? guest_ptr(location, offset, (h - 1u) * pitch + w * 4u) : NULL;
    if (gr.src) {
        gr.src_pitch = pitch; gr.dst = px; gr.dst_pitch = up_pitch;
        gr.texels = wt; gr.kind = kind; gr.in = 1;
        rsx_live_draw_parallel(ld_guest_rows_run, &gr, h, 64u);
        rows = h;
    }
    for (; rows < h; rows++) {
        const u8* in = guest_ptr(location, offset + rows * pitch, w * 4u);
        if (!in) break;
        u8* out = px + (SIZE_T)rows * sk * up_pitch;
        if (sk == 1u) { ld_guest_row_in(out, in, wt, kind); continue; }
        __declspec(align(64)) static u8 one[8192u * 8u], wide[8192u * 8u * 3u];   /* every texel k x k times (this thread only) */
        if (wt > 8192u) break;
        ld_guest_row_in(one, in, wt, kind);
        for (u32 t = 0; t < wt * sk; t++) memcpy(wide + t * texel, one + t / sk * texel, texel);
        for (u32 t = 0; t < sk; t++) memcpy(out + (SIZE_T)t * up_pitch, wide, wt * sk * texel);
    }
    if (up) up->lpVtbl->Unmap(up, 0, NULL);
    if (rows) {
        D3D12_RESOURCE_BARRIER b = {0};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition.pResource = s->tex;
        b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        b.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
        b.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
        g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);
        D3D12_TEXTURE_COPY_LOCATION src = {0}, dst = {0};
        dst.pResource = s->tex; dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        src.pResource = up ? up : g.upload; src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        src.PlacedFootprint.Offset = up_at;
        src.PlacedFootprint.Footprint.Format = s->fmt;
        src.PlacedFootprint.Footprint.Width = wt * sk;
        src.PlacedFootprint.Footprint.Height = rows * sk;
        src.PlacedFootprint.Footprint.Depth = 1;
        src.PlacedFootprint.Footprint.RowPitch = up_pitch;
        g.list->lpVtbl->CopyTextureRegion(g.list, &dst, x * sk, y * sk, 0, &src, NULL);
        b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
        b.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
        g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);
        const u64 before = s->last_write_serial;
        ld_surface_note_write((u32)di, LD_SURFACE_WRITE_BLIT);
        /* The surface now holds exactly what guest memory holds in that
         * rectangle: if guest memory was current for the rest of it, it still
         * is, and the next transfer out of it needs no read-back. */
        for (u32 k = 0; k < LD_GUEST_SRCS; k++) {
            ld_guest_src* c = &s_guest_src[k];
            if (c->kind == 1 && c->index == (u32)di && c->res == s->tex && c->stamp == before &&
                c->pitch == pitch && rows == h &&
                x >= c->x0 && x + wt <= c->x1 && y >= c->y0 && y + h <= c->y1)
                c->stamp = s->last_write_serial;
        }
        s_guest_stats.uploads++;
        if (rows == h) ld_picture_uploaded((u32)di, x, y, wt, h, s_pf.src_ea);
    }
    ld_view_flush((u32)di);          /* the bytes belong to the whole picture as well */
    retire_texture(up);              /* released once the list that copies from it is fenced */
    s_guest_stats.wrote_qpc += ld_guest_qpc() - wrote_t0;
    { static u32 n;
      n++;
      if (n <= 6u || (n & 1023u) == 0)
          fprintf(stderr, "[nv3089-guest] frame %u wrote %u:0x%X/%u %ux%u -> surface %d (0x%X) at "
                          "%u,%u %ux%u texels of %u bytes: %u rows uploaded from guest memory\n",
                  g_ld_frames, location, offset, pitch, w, h, di, s->offset, x, y, wt, h,
                  texel, rows); }
    if (s_csv_file && s_csv_gate_open) {
        fprintf(s_csv_file, "#guest_wrote,%u,%u:0x%X/%u,%ux%u,surf=%d,rows=%u\n", g_ld_frames,
                location, offset, pitch, w, h, di, rows);
        fflush(s_csv_file);
    }
}

static int ld_blit_gpu(u32 src_loc, u32 src_abs, u32 src_pitch,
                       u32 dst_loc, u32 dst_abs, u32 dst_pitch, u32 w, u32 h);
int rsx_live_draw_blit(u32 src_loc, u32 src_abs, u32 src_pitch,
                       u32 dst_loc, u32 dst_abs, u32 dst_pitch, u32 w, u32 h)
{
    const int r = ld_blit_gpu(src_loc, src_abs, src_pitch, dst_loc, dst_abs, dst_pitch, w, h);
    if (s_csv_file && s_csv_gate_open) {
        fprintf(s_csv_file, "#blit,%u,%u:0x%X/%u,%u:0x%X/%u,%ux%u,gpu=%d\n", g_ld_frames,
                src_loc, src_abs, src_pitch, dst_loc, dst_abs, dst_pitch, w, h, r);
        fflush(s_csv_file);
    }
    /* LD_BLIT_DUMP=<dir>: while the CSV gate is open, read back the first four
     * blits' destination surfaces right after the copy (one frame's worth). */
    { static const char* dir = (const char*)-1; static u32 n;
      if (dir == (const char*)-1) dir = getenv("LD_BLIT_DUMP");
      if (!(s_csv_file && s_csv_gate_open)) n = 0;
      else if (dir && r == 1 && n < 4) {
          u32 dx, dy;
          const int di = surface_containing(dst_loc, dst_abs, dst_pitch, w, h, &dx, &dy);
          if (di >= 0) {
              char path[MAX_PATH * 2];
              snprintf(path, sizeof(path), "%s\\blit_f%06u_%u_dst%08X.ppm", dir, g_ld_frames, n,
                       g.surfaces[di].offset);
              ld_dump_surface_ppm(path, &g.surfaces[di]);
          }
          n++;
      } }
    return r;
}

/* A SCALED NV3089 blit out of a live surface cannot be a CopyTextureRegion.
 * The one that matters is a supersampled scene resolved into a display buffer
 * (Tornado Outbreak renders 2x2 and downsamples into its scanout in 512x512
 * tiles): the guest-memory copy moves black and the flip presented whatever
 * surface happened to be current. When such a blit lands on a display buffer's
 * origin, remember the source surface; the flip presents it (at the host
 * surface's size) when the buffer has no live surface of its own.
 * ponytail: scanout alias, not a real scaled copy -- a title that samples the
 * resolved buffer as a texture still sees black; add a draw-based scaled blit
 * then. */
/* A k x k box-filter downsample from one live surface into another, drawn as
 * a full-viewport triangle over the destination rect: a resolve cannot be a
 * CopyTextureRegion once the source holds its samples (an antialiased target
 * is kept at its sample resolution, rsx_dispatch.h). Pipelines are made on
 * first use, one per render-target format. Returns 1 when drawn. */
static int ld_downsample(u32 si, u32 sx, u32 sy, u32 k,
                         u32 di, u32 dx, u32 dy, u32 w, u32 h)
{
    const DXGI_FORMAT fmt = g.surfaces[di].fmt;
    ID3D12PipelineState* pso = NULL;
    u32 n = 0;
    for (; n < 4 && g.downsample_pso[n]; n++)
        if (g.downsample_fmt[n] == fmt) { pso = g.downsample_pso[n]; break; }
    if (!pso) {
        if (n == 4) return 0;
        static const char src[] =
            "Texture2D<float4> s : register(t0);\n"
            "cbuffer c : register(b0) { int2 so; int2 dorg; int k; };\n"
            "float4 vs(uint id : SV_VertexID) : SV_Position {\n"
            "    float2 t = float2((id << 1) & 2, id & 2);\n"
            "    return float4(t * float2(2, -2) + float2(-1, 1), 0, 1);\n"
            "}\n"
            "float4 ps(float4 p : SV_Position) : SV_Target {\n"
            "    int2 b = so + (int2(p.xy) - dorg) * k;\n"
            "    float4 a = 0;\n"
            "    for (int y = 0; y < k; y++)\n"
            "        for (int x = 0; x < k; x++) a += s.Load(int3(b + int2(x, y), 0));\n"
            "    return a / (k * k);\n"
            "}\n";
        ID3DBlob *vsb = NULL, *psb = NULL, *err = NULL;
        HRESULT hr = D3DCompile(src, sizeof(src) - 1u, "ld_downsample", NULL, NULL,
                                "vs", "vs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &vsb, &err);
        if (err) { err->lpVtbl->Release(err); err = NULL; }
        if (SUCCEEDED(hr))
            hr = D3DCompile(src, sizeof(src) - 1u, "ld_downsample", NULL, NULL,
                            "ps", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &psb, &err);
        if (err) { err->lpVtbl->Release(err); err = NULL; }
        if (SUCCEEDED(hr) && !g.downsample_rootsig) {
            D3D12_DESCRIPTOR_RANGE range = {0};
            range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
            range.NumDescriptors = 1;
            D3D12_ROOT_PARAMETER rp[2] = {0};
            rp[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
            rp[0].Constants.Num32BitValues = 5;
            rp[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
            rp[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
            rp[1].DescriptorTable.NumDescriptorRanges = 1;
            rp[1].DescriptorTable.pDescriptorRanges = &range;
            rp[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
            D3D12_ROOT_SIGNATURE_DESC rsd = {0};
            rsd.NumParameters = 2; rsd.pParameters = rp;
            ID3DBlob* sig = NULL;
            hr = D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1, &sig, &err);
            if (err) err->lpVtbl->Release(err);
            if (SUCCEEDED(hr)) {
                hr = g.dev->lpVtbl->CreateRootSignature(g.dev, 0, sig->lpVtbl->GetBufferPointer(sig),
                        sig->lpVtbl->GetBufferSize(sig), &IID_ID3D12RootSignature,
                        (void**)&g.downsample_rootsig);
                sig->lpVtbl->Release(sig);
            }
        }
        if (SUCCEEDED(hr)) {
            D3D12_GRAPHICS_PIPELINE_STATE_DESC pd = {0};
            pd.pRootSignature = g.downsample_rootsig;
            pd.VS.pShaderBytecode = vsb->lpVtbl->GetBufferPointer(vsb);
            pd.VS.BytecodeLength = vsb->lpVtbl->GetBufferSize(vsb);
            pd.PS.pShaderBytecode = psb->lpVtbl->GetBufferPointer(psb);
            pd.PS.BytecodeLength = psb->lpVtbl->GetBufferSize(psb);
            pd.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
            pd.SampleMask = 0xFFFFFFFFu;
            pd.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
            pd.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
            pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
            pd.NumRenderTargets = 1;
            pd.RTVFormats[0] = fmt;
            pd.SampleDesc.Count = 1;
            hr = g.dev->lpVtbl->CreateGraphicsPipelineState(g.dev, &pd,
                    &IID_ID3D12PipelineState, (void**)&pso);
        }
        if (vsb) vsb->lpVtbl->Release(vsb);
        if (psb) psb->lpVtbl->Release(psb);
        if (FAILED(hr) || !pso) {
            static u32 fail_logs = 0;
            if (PS3_LOG_FIRST(fail_logs, 8))
                fprintf(stderr, "[live-draw] downsample pipeline for format %u failed hr=0x%08lX\n",
                        (unsigned)fmt, (unsigned long)hr);
            return 0;
        }
        g.downsample_pso[n] = pso; g.downsample_fmt[n] = fmt;
    }
    u32 slots[SRV_TABLE_SIZE];
    for (u32 i = 0; i < SRV_TABLE_SIZE; i++) slots[i] = SRV_WHITE;
    slots[0] = SRV_SURFACE_BASE + si;
    const D3D12_GPU_DESCRIPTOR_HANDLE table = srv_table(slots);
    if (!table.ptr) return 0;

    D3D12_RESOURCE_BARRIER b = {0};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = g.surfaces[si].tex;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);
    const D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtv_handle(LD_SWAP_BUFFERS + di);
    g.list->lpVtbl->OMSetRenderTargets(g.list, 1, &rtv, FALSE, NULL);
    ID3D12DescriptorHeap* heaps[] = {g.srv_heap, g.smp_heap};
    g.list->lpVtbl->SetDescriptorHeaps(g.list, 2, heaps);
    g.list->lpVtbl->SetPipelineState(g.list, pso);
    g_ld_list_epoch++;
    g.list->lpVtbl->SetGraphicsRootSignature(g.list, g.downsample_rootsig);
    const u32 c[5] = {sx, sy, dx, dy, k};
    g.list->lpVtbl->SetGraphicsRoot32BitConstants(g.list, 0, 5, c, 0);
    g.list->lpVtbl->SetGraphicsRootDescriptorTable(g.list, 1, table);
    const D3D12_VIEWPORT vp = {(float)dx, (float)dy, (float)w, (float)h, 0.0f, 1.0f};
    const D3D12_RECT sc = {(LONG)dx, (LONG)dy, (LONG)(dx + w), (LONG)(dy + h)};
    g.list->lpVtbl->RSSetViewports(g.list, 1, &vp);
    g.list->lpVtbl->RSSetScissorRects(g.list, 1, &sc);
    g.list->lpVtbl->IASetPrimitiveTopology(g.list, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    g.list->lpVtbl->DrawInstanced(g.list, 3, 1, 0, 0);
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);
    return 1;
}

/* The copy half of a scaled resolve, done on the GPU. The host surface holds
 * the guest's grid 1:1 -- an antialiased target is kept at its sample
 * resolution (Tornado Outbreak: pitch 10240 = 2560 guest pixels, host surface
 * 2560x1440) -- so the guest position is the host position and a ds x dt
 * resolve is a k x k box downsample. Each tile lands in a live surface at the display buffer it writes
 * into, so the flip presents a snapshot taken at resolve time -- presenting
 * the source live (the alias below) showed whatever the title rendered into
 * it next, and the menu flickered to black on two frames in three.
 * Returns 1 when copied. */
/* Scaled resolve as a draw. NV3089 scales with independent 20.12 factors per
 * axis; Twisted Metal resolves its 1280x704 scene into a 642x432 rect at
 * (39,24) of a 720x480 display buffer (ds ~1.99, dt ~1.63), which no
 * CopyTextureRegion can express. Draw one triangle covering the destination
 * rect and sample the source surface with a linear clamp sampler.
 * One root signature, one PSO per destination format (cached). */
static ID3D12RootSignature* g_sblit_rs;
static struct { DXGI_FORMAT fmt; ID3D12PipelineState* pso; } g_sblit_pso[4];

static ID3D12PipelineState* ld_scaled_blit_pso(DXGI_FORMAT fmt)
{
    for (int i = 0; i < 4; i++)
        if (g_sblit_pso[i].pso && g_sblit_pso[i].fmt == fmt) return g_sblit_pso[i].pso;
    static const char src[] =
        "cbuffer C : register(b0) { float4 r; };\n"
        "Texture2D t0 : register(t0);\n"
        "SamplerState s0 : register(s0);\n"
        "struct V { float4 p : SV_Position; float2 uv : TEXCOORD0; };\n"
        "V vs(uint id : SV_VertexID) {\n"
        "    V o; float2 q = float2((id << 1) & 2, id & 2);\n"
        "    o.p = float4(q * float2(2, -2) + float2(-1, 1), 0, 1);\n"
        "    o.uv = r.xy + (r.zw - r.xy) * q; return o; }\n"
        "float4 ps(V i) : SV_Target { return t0.SampleLevel(s0, i.uv, 0); }\n";
    if (!g_sblit_rs) {
        D3D12_DESCRIPTOR_RANGE range = {0};
        range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        range.NumDescriptors = 1;
        D3D12_ROOT_PARAMETER p[2] = {0};
        p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        p[0].Constants.Num32BitValues = 4;
        p[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
        p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        p[1].DescriptorTable.NumDescriptorRanges = 1;
        p[1].DescriptorTable.pDescriptorRanges = &range;
        p[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_STATIC_SAMPLER_DESC smp = {0};
        smp.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        smp.AddressU = smp.AddressV = smp.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        smp.MaxLOD = D3D12_FLOAT32_MAX;
        smp.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_ROOT_SIGNATURE_DESC rsd = {0};
        rsd.NumParameters = 2; rsd.pParameters = p;
        rsd.NumStaticSamplers = 1; rsd.pStaticSamplers = &smp;
        ID3DBlob* sig = NULL; ID3DBlob* err = NULL;
        if (FAILED(D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1, &sig, &err))) {
            if (err) err->lpVtbl->Release(err);
            return NULL;
        }
        HRESULT hr = g.dev->lpVtbl->CreateRootSignature(g.dev, 0, sig->lpVtbl->GetBufferPointer(sig),
                         sig->lpVtbl->GetBufferSize(sig), &IID_ID3D12RootSignature, (void**)&g_sblit_rs);
        sig->lpVtbl->Release(sig);
        if (FAILED(hr)) { g_sblit_rs = NULL; return NULL; }
    }
    ID3DBlob* vs = NULL; ID3DBlob* ps = NULL; ID3DBlob* err = NULL;
    if (FAILED(D3DCompile(src, sizeof(src) - 1u, "scaled_blit", NULL, NULL, "vs", "vs_5_0", 0, 0, &vs, &err)) ||
        FAILED(D3DCompile(src, sizeof(src) - 1u, "scaled_blit", NULL, NULL, "ps", "ps_5_0", 0, 0, &ps, &err))) {
        fprintf(stderr, "[scaled-blit] shader compile failed: %s\n",
                err ? (const char*)err->lpVtbl->GetBufferPointer(err) : "?");
        if (err) err->lpVtbl->Release(err);
        if (vs) vs->lpVtbl->Release(vs);
        return NULL;
    }
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pd = {0};
    pd.pRootSignature = g_sblit_rs;
    pd.VS.pShaderBytecode = vs->lpVtbl->GetBufferPointer(vs); pd.VS.BytecodeLength = vs->lpVtbl->GetBufferSize(vs);
    pd.PS.pShaderBytecode = ps->lpVtbl->GetBufferPointer(ps); pd.PS.BytecodeLength = ps->lpVtbl->GetBufferSize(ps);
    pd.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    pd.SampleMask = 0xFFFFFFFFu;
    pd.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    pd.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    pd.RasterizerState.DepthClipEnable = TRUE;
    pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pd.NumRenderTargets = 1;
    pd.RTVFormats[0] = fmt;
    pd.SampleDesc.Count = 1;
    ID3D12PipelineState* pso = NULL;
    HRESULT hr = g.dev->lpVtbl->CreateGraphicsPipelineState(g.dev, &pd, &IID_ID3D12PipelineState, (void**)&pso);
    vs->lpVtbl->Release(vs); ps->lpVtbl->Release(ps);
    if (FAILED(hr)) { fprintf(stderr, "[scaled-blit] PSO failed hr=0x%08lX\n", (unsigned long)hr); return NULL; }
    for (int i = 0; i < 4; i++)
        if (!g_sblit_pso[i].pso) { g_sblit_pso[i].fmt = fmt; g_sblit_pso[i].pso = pso; break; }
    return pso;
}

/* Draw source surface rect (sx,sy,sw,sh, host pixels) scaled into the
 * destination surface rect (dx,dy,dw,dh). Returns 1 when recorded. */
static int ld_scaled_blit(u32 si, float sx, float sy, float sw, float sh,
                          u32 di, u32 dx, u32 dy, u32 dw, u32 dh)
{
    surface_t* s = &g.surfaces[si];
    surface_t* d = &g.surfaces[di];
    if (!s->tex || !d->tex || !s->w || !s->h || !dw || !dh) return 0;
    ID3D12PipelineState* pso = ld_scaled_blit_pso(d->fmt);
    if (!pso) return 0;
    u32 slots[SRV_TABLE_SIZE];
    for (u32 i = 0; i < SRV_TABLE_SIZE; i++) slots[i] = SRV_WHITE;
    slots[0] = SRV_SURFACE_BASE + si;
    const D3D12_GPU_DESCRIPTOR_HANDLE table = srv_table(slots);
    if (!table.ptr) return 0;

    D3D12_RESOURCE_BARRIER b = {0};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = s->tex;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);

    D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtv_handle(LD_SWAP_BUFFERS + di);
    g.list->lpVtbl->OMSetRenderTargets(g.list, 1, &rtv, FALSE, NULL);
    ID3D12DescriptorHeap* heaps[] = {g.srv_heap, g.smp_heap};
    g.list->lpVtbl->SetDescriptorHeaps(g.list, 2, heaps);
    g.list->lpVtbl->SetPipelineState(g.list, pso);
    g_ld_list_epoch++;
    g.list->lpVtbl->SetGraphicsRootSignature(g.list, g_sblit_rs);
    const float r[4] = { sx / (float)s->w, sy / (float)s->h,
                         (sx + sw) / (float)s->w, (sy + sh) / (float)s->h };
    g.list->lpVtbl->SetGraphicsRoot32BitConstants(g.list, 0, 4, r, 0);
    g.list->lpVtbl->SetGraphicsRootDescriptorTable(g.list, 1, table);
    const u32 dk = d->k;
    D3D12_VIEWPORT vp = { (float)(dx * dk), (float)(dy * dk), (float)(dw * dk), (float)(dh * dk), 0.0f, 1.0f };
    D3D12_RECT sc = { (LONG)(dx * dk), (LONG)(dy * dk), (LONG)((dx + dw) * dk), (LONG)((dy + dh) * dk) };
    g.list->lpVtbl->RSSetViewports(g.list, 1, &vp);
    g.list->lpVtbl->RSSetScissorRects(g.list, 1, &sc);
    g.list->lpVtbl->IASetPrimitiveTopology(g.list, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    g.list->lpVtbl->DrawInstanced(g.list, 3, 1, 0, 0);

    b.Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);
    ld_surface_note_write(di, LD_SURFACE_WRITE_COPY);
    { static int n = 0; if (n++ < 4)
        fprintf(stderr, "[scaled-blit] surf %u (%.0f,%.0f %.0fx%.0f) -> surf %u (%u,%u %ux%u)\n",
                si, sx, sy, sw, sh, di, dx, dy, dw, dh); }
    return 1;
}

/* ---------------------------------------------------------------------------
 * Output larger than the guest picture (borderless window, resized window)
 *
 * The swap chain follows the window's client area; the picture keeps its
 * shape, with black bars where the window has another. It is enlarged with
 * AMD's FSR 1 (EASU into a texture of the output size, then RCAS), or with a
 * plain bilinear stretch: RSX_FSR=0, or F9 while running.
 * RSX_FSR_SHARPNESS=<stops> (default 0.2; 0 = sharpest, 2 = softest).
 * -----------------------------------------------------------------------*/
#include <math.h>
#include "rsx_fsr1_hlsl.h"
static HWND s_ld_hwnd;
static u32 s_out_w, s_out_h;                  /* swap chain size */
#include "rsx_present_modes.h"
#include "rsx_reflex.h"
static int s_fsr_on = -1;
static volatile float s_fsr_stops = -1.0f;     /* RSX_FSR_SHARPNESS; -1 = not asked yet */
void rsx_live_draw_set_fsr_sharpness(float stops) { s_fsr_stops = stops >= 0.0f ? stops : 0.0f; }

int rsx_live_draw_fsr_enabled(void)
{
    if (s_fsr_on < 0) { const char* e = getenv("RSX_FSR"); s_fsr_on = e ? atoi(e) != 0 : 1; }
    return s_fsr_on;
}
void rsx_live_draw_set_fsr(int on)
{
    s_fsr_on = on != 0;
    fprintf(stderr, "[fsr] %s\n", s_fsr_on ? "on" : "off (bilinear)");
}

static void ld_output_rect(u32* x, u32* y, u32* w, u32* h);
static void ld_barrier(ID3D12Resource* r, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to);
#include "rsx_hdr.h"
/* No cover yet on surface i: its alpha is 0 from here on. */
static void hdr_uncover(u32 i)
{
    const surface_t* const s = &g.surfaces[i];
    const D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtv_handle(LD_SWAP_BUFFERS + i); const u32 w = s->w * s->k, h = s->h * s->k;
    const D3D12_VIEWPORT vp = { 0.0f, 0.0f, (float)w, (float)h, 0.0f, 1.0f }; const D3D12_RECT sc = { 0, 0, (LONG)w, (LONG)h };
    g.list->lpVtbl->OMSetRenderTargets(g.list, 1, &rtv, FALSE, NULL); g.list->lpVtbl->SetGraphicsRootSignature(g.list, s_hdr.rs);
    g.list->lpVtbl->SetPipelineState(g.list, s_hdr.alpha0); g.list->lpVtbl->RSSetViewports(g.list, 1, &vp); g.list->lpVtbl->RSSetScissorRects(g.list, 1, &sc);
    g.list->lpVtbl->IASetPrimitiveTopology(g.list, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST); g.list->lpVtbl->DrawInstanced(g.list, 3, 1, 0, 0); g_ld_list_epoch++;
}
/* The passes have put the finished picture into surface si, its light into tex. Effects over the whole picture (a blast wave) copy it from
 * there into 0xAB0000, with whatever alpha, and that one is shown: hdr_uncover after such a draw (of_view), and before it for one that leaves the alpha alone. */
static void hdr_light(void* tex, u32 si)
{
    s_hdr.light = (pf_tex*)tex; s_hdr.light_flip = s_ld_flips;
    if (!s_hdr.on || !s_hdr.alpha0) return;
    for (u32 i = 0; i < g.n_surfaces; i++) {
        const surface_t* const s = &g.surfaces[i];
        if (i != si && s->tex && !s->location && s->offset == 0xAB0000u && s->fmt == DXGI_FORMAT_R8G8B8A8_UNORM && s->w == 1280u) hdr_uncover(i);
    }
}

/* Before anything of this frame touches a back buffer. ld_idle: nothing
 * in flight uses them either. */
static void ld_follow_window_size(void)
{
    RECT rc;
    if (!s_ld_hwnd || IsIconic(s_ld_hwnd) || !GetClientRect(s_ld_hwnd, &rc)) return;
    const u32 w = (u32)rc.right, h = (u32)rc.bottom;
    const int hdr = hdr_wanted();
    if (!w || !h || (w == s_out_w && h == s_out_h && hdr == s_hdr.on)) return;
    ld_idle();
    hdr_drop();
    for (u32 i = 0; i < LD_SWAP_BUFFERS; i++)
        if (g.backbuf[i]) { g.backbuf[i]->lpVtbl->Release(g.backbuf[i]); g.backbuf[i] = NULL; }
    const HRESULT hr = g.swap->lpVtbl->ResizeBuffers(g.swap, 0, w, h, hdr ? DXGI_FORMAT_R10G10B10A2_UNORM : DXGI_FORMAT_R8G8B8A8_UNORM, ld_swap_flags());
    if (SUCCEEDED(hr)) { s_out_w = w; s_out_h = h; }
    fprintf(stderr, "[present] output now %ux%u%s\n", s_out_w, s_out_h, FAILED(hr) ? " (resize FAILED)" : "");
    for (u32 i = 0; i < LD_SWAP_BUFFERS; i++) {
        if (FAILED(g.swap->lpVtbl->GetBuffer(g.swap, i, &IID_ID3D12Resource, (void**)&g.backbuf[i]))) {
            fprintf(stderr, "[d3d-fail] no back buffer after a resize, hr=0x%08lX\n", (unsigned long)hr);
            g.ready = 0;
            return;
        }
    }
    if (SUCCEEDED(hr)) {
        if (s_hdr.on && !hdr) g.swap->lpVtbl->SetColorSpace1(g.swap, DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709);
        const int was = s_hdr.on; s_hdr.on = hdr;
        if (hdr && !hdr_take(w, h)) {            /* once; then SDR for the rest of the run */
            fprintf(stderr, "[hdr] this screen does not take HDR10: SDR\n"); s_hdr.failed = 1; s_hdr.on = 1; ld_follow_window_size(); return;
        }
        if (was != s_hdr.on) fprintf(stderr, "[hdr] frame %u: %s, white %.0f, peak %.0f nits\n", g_ld_frames, hdr ? "HDR10" : "SDR", (double)s_hdr.white, (double)hdr_peak());
    }
    for (u32 i = 0; i < LD_SWAP_BUFFERS; i++) g.dev->lpVtbl->CreateRenderTargetView(g.dev, g.backbuf[i], NULL, rtv_handle(i));
}

/* The picture's rectangle in the output: as large as fits, in its own shape. */
static void ld_output_rect(u32* x, u32* y, u32* w, u32* h)
{
    const u32 gw = ld_wide_shown() ? (u32)((float)g.width / s_wide + 0.5f) : g.width;
    *w = s_out_w; *h = (u32)(((u64)s_out_w * g.height + gw / 2) / gw);
    if (*h > s_out_h || *h + 2u >= s_out_h) { *h = s_out_h; *w = (u32)(((u64)s_out_h * gw + g.height / 2) / g.height); if (*w > s_out_w || *w + 4u >= s_out_w) *w = s_out_w; }
    if (!*w) *w = 1;
    if (!*h) *h = 1;
    *x = (s_out_w - *w) / 2; *y = (s_out_h - *h) / 2;
}

static struct {
    int failed;
    ID3D12RootSignature* rs;
    ID3D12PipelineState *easu, *rcas;
    ID3D12DescriptorHeap *srv, *rtv;          /* [0] source, [1] mid; mid */
    u32 srv_step, w, h;
    ID3D12Resource* mid;                      /* PIXEL_SHADER_RESOURCE between uses */
} s_fsr;

static ID3D12PipelineState* ld_fsr_pso(ID3DBlob* vs, const char* text, const char* entry)
{
    ID3DBlob *ps = NULL, *err = NULL;
    if (FAILED(D3DCompile(text, strlen(text), "fsr1", NULL, NULL, entry, "ps_5_0", 0, 0, &ps, &err))) {
        fprintf(stderr, "[fsr] %s: %s\n", entry, err ? (const char*)err->lpVtbl->GetBufferPointer(err) : "?");
        if (err) err->lpVtbl->Release(err);
        return NULL;
    }
    if (err) err->lpVtbl->Release(err);
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pd = {0};
    pd.pRootSignature = s_fsr.rs;
    pd.VS.pShaderBytecode = vs->lpVtbl->GetBufferPointer(vs); pd.VS.BytecodeLength = vs->lpVtbl->GetBufferSize(vs);
    pd.PS.pShaderBytecode = ps->lpVtbl->GetBufferPointer(ps); pd.PS.BytecodeLength = ps->lpVtbl->GetBufferSize(ps);
    pd.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    pd.SampleMask = 0xFFFFFFFFu;
    pd.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    pd.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pd.NumRenderTargets = 1; pd.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM; pd.SampleDesc.Count = 1;
    ID3D12PipelineState* pso = NULL;
    const HRESULT hr = g.dev->lpVtbl->CreateGraphicsPipelineState(g.dev, &pd, &IID_ID3D12PipelineState, (void**)&pso);
    ps->lpVtbl->Release(ps);
    if (FAILED(hr)) { fprintf(stderr, "[fsr] %s pipeline hr=0x%08lX\n", entry, (unsigned long)hr); return NULL; }
    return pso;
}

static int ld_fsr_setup(void)
{
    static const char head[] =
        "cbuffer C : register(b0) { uint4 c0, c1, c2, c3; uint4 o; };\n"
        "Texture2D t0 : register(t0); SamplerState s0 : register(s0);\n"
        "float4 FsrEasuRF(float2 p) { return t0.GatherRed(s0, p); }\n"
        "float4 FsrEasuGF(float2 p) { return t0.GatherGreen(s0, p); }\n"
        "float4 FsrEasuBF(float2 p) { return t0.GatherBlue(s0, p); }\n"
        "float4 FsrRcasLoadF(int2 p) { return t0.Load(int3(clamp(p, int2(0, 0), int2(o.zw) - 1), 0)); }\n"
        "void FsrRcasInputF(inout float r, inout float g, inout float b) {}\n";
    static const char tail[] =
        "float4 vs(uint id : SV_VertexID) : SV_Position {\n"
        "    float2 q = float2((id << 1) & 2, id & 2); return float4(q * float2(2, -2) + float2(-1, 1), 0, 1); }\n"
        "float4 easu(float4 p : SV_Position) : SV_Target {\n"
        "    float3 c; FsrEasuF(c, uint2(p.xy) - o.xy, c0, c1, c2, c3);\n"
        "    float2 q = (p.xy - 0.5) * asfloat(c0.xy) + asfloat(c0.zw) + 0.5; return float4(c, t0.SampleLevel(s0, q * asfloat(c1.xy), 0).a); }\n"
        "float4 rcas(float4 p : SV_Position) : SV_Target {\n"
        "    float3 c; FsrRcasF(c.r, c.g, c.b, uint2(p.xy) - o.xy, c0); return float4(c, t0.Load(int3(int2(p.xy) - int2(o.xy), 0)).a); }\n";
    D3D12_DESCRIPTOR_RANGE range = {0};
    range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV; range.NumDescriptors = 1;
    D3D12_ROOT_PARAMETER p[2] = {0};
    p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    p[0].Constants.Num32BitValues = 20;
    p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    p[1].DescriptorTable.NumDescriptorRanges = 1; p[1].DescriptorTable.pDescriptorRanges = &range;
    D3D12_STATIC_SAMPLER_DESC smp = {0};
    smp.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    smp.AddressU = smp.AddressV = smp.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    smp.MaxLOD = D3D12_FLOAT32_MAX;
    D3D12_ROOT_SIGNATURE_DESC rsd = {0};
    rsd.NumParameters = 2; rsd.pParameters = p; rsd.NumStaticSamplers = 1; rsd.pStaticSamplers = &smp;
    ID3DBlob *sig = NULL, *err = NULL, *vs = NULL;
    if (FAILED(D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1, &sig, &err))) {
        if (err) err->lpVtbl->Release(err);
        return 0;
    }
    HRESULT hr = g.dev->lpVtbl->CreateRootSignature(g.dev, 0, sig->lpVtbl->GetBufferPointer(sig),
                     sig->lpVtbl->GetBufferSize(sig), &IID_ID3D12RootSignature, (void**)&s_fsr.rs);
    sig->lpVtbl->Release(sig);
    if (FAILED(hr)) return 0;
    D3D12_DESCRIPTOR_HEAP_DESC hd = {0};
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV; hd.NumDescriptors = 4;      /* two frames (s_ld_set_now), two each */
    hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    if (FAILED(g.dev->lpVtbl->CreateDescriptorHeap(g.dev, &hd, &IID_ID3D12DescriptorHeap, (void**)&s_fsr.srv))) return 0;
    s_fsr.srv_step = g.dev->lpVtbl->GetDescriptorHandleIncrementSize(g.dev, hd.Type);
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV; hd.NumDescriptors = 1; hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    if (FAILED(g.dev->lpVtbl->CreateDescriptorHeap(g.dev, &hd, &IID_ID3D12DescriptorHeap, (void**)&s_fsr.rtv))) return 0;
    char* text = (char*)malloc(sizeof(head) + sizeof(s_fsr1_hlsl) + sizeof(tail));
    if (!text) return 0;
    strcpy(text, head); strcat(text, s_fsr1_hlsl); strcat(text, tail);
    if (SUCCEEDED(D3DCompile(text, strlen(text), "fsr1", NULL, NULL, "vs", "vs_5_0", 0, 0, &vs, &err))) {
        s_fsr.easu = ld_fsr_pso(vs, text, "easu");
        s_fsr.rcas = ld_fsr_pso(vs, text, "rcas");
        vs->lpVtbl->Release(vs);
    } else fprintf(stderr, "[fsr] vs: %s\n", err ? (const char*)err->lpVtbl->GetBufferPointer(err) : "?");
    if (err) err->lpVtbl->Release(err);
    free(text);
    return s_fsr.easu && s_fsr.rcas;
}

static u32 ld_f2u(float f) { u32 u; memcpy(&u, &f, 4); return u; }

static void ld_barrier(ID3D12Resource* r, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to)
{
    D3D12_RESOURCE_BARRIER b = {0};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = r; b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = from; b.Transition.StateAfter = to;
    g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);
}

static void ld_fsr_pass(ID3D12PipelineState* pso, u32 srv, D3D12_CPU_DESCRIPTOR_HANDLE rtv,
                        const u32 c[20], u32 x, u32 y, u32 w, u32 h)
{
    D3D12_GPU_DESCRIPTOR_HANDLE t;
    s_fsr.srv->lpVtbl->GetGPUDescriptorHandleForHeapStart(s_fsr.srv, &t);
    t.ptr += (u64)(srv + s_ld_set_now * 2u) * s_fsr.srv_step;
    g.list->lpVtbl->OMSetRenderTargets(g.list, 1, &rtv, FALSE, NULL);
    g.list->lpVtbl->SetDescriptorHeaps(g.list, 1, &s_fsr.srv);
    g.list->lpVtbl->SetGraphicsRootSignature(g.list, s_fsr.rs);
    g.list->lpVtbl->SetPipelineState(g.list, pso);
    g_ld_list_epoch++;
    g.list->lpVtbl->SetGraphicsRoot32BitConstants(g.list, 0, 20, c, 0);
    g.list->lpVtbl->SetGraphicsRootDescriptorTable(g.list, 1, t);
    const D3D12_VIEWPORT vp = { (float)x, (float)y, (float)w, (float)h, 0.0f, 1.0f };
    const D3D12_RECT sc = { (LONG)x, (LONG)y, (LONG)(x + w), (LONG)(y + h) };
    g.list->lpVtbl->RSSetViewports(g.list, 1, &vp);
    g.list->lpVtbl->RSSetScissorRects(g.list, 1, &sc);
    g.list->lpVtbl->IASetPrimitiveTopology(g.list, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    g.list->lpVtbl->DrawInstanced(g.list, 3, 1, 0, 0);
}

/* The source surface is readable and the back buffer a render target. Returns
 * 1 when recorded. Only for enlarging: the caller stretches otherwise. */
static int ld_fsr_draw(surface_t* s, u32 src_w, u32 src_h, u32 bbi, u32 x, u32 y, u32 w, u32 h)
{
    if (s_fsr.failed || !rsx_live_draw_fsr_enabled() || w < src_w || h < src_h || (w == src_w && h == src_h))
        return 0;
    if (!s_fsr.rs && !ld_fsr_setup()) {
        s_fsr.failed = 1;
        fprintf(stderr, "[fsr] setup failed: bilinear instead\n");
        return 0;
    }
    if (!s_fsr.mid || s_fsr.w != w || s_fsr.h != h) {
        ld_idle();
        if (s_fsr.mid) { s_fsr.mid->lpVtbl->Release(s_fsr.mid); s_fsr.mid = NULL; }
        D3D12_HEAP_PROPERTIES hp = {0}; hp.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC rd = {0};
        rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; rd.Width = w; rd.Height = h;
        rd.DepthOrArraySize = 1; rd.MipLevels = 1; rd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        rd.SampleDesc.Count = 1; rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        if (FAILED(g.dev->lpVtbl->CreateCommittedResource(g.dev, &hp, D3D12_HEAP_FLAG_NONE, &rd,
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, NULL, &IID_ID3D12Resource, (void**)&s_fsr.mid))) {
            s_fsr.mid = NULL; s_fsr.failed = 1;
            return 0;
        }
        s_fsr.w = w; s_fsr.h = h;
        fprintf(stderr, "[fsr] FSR 1: %ux%u -> %ux%u\n", src_w, src_h, w, h);
    }
    D3D12_CPU_DESCRIPTOR_HANDLE d, mid_rtv;
    s_fsr.srv->lpVtbl->GetCPUDescriptorHandleForHeapStart(s_fsr.srv, &d);
    d.ptr += (SIZE_T)s_ld_set_now * 2u * s_fsr.srv_step;
    g.dev->lpVtbl->CreateShaderResourceView(g.dev, s->tex, NULL, d);
    d.ptr += s_fsr.srv_step;
    g.dev->lpVtbl->CreateShaderResourceView(g.dev, s_fsr.mid, NULL, d);
    s_fsr.rtv->lpVtbl->GetCPUDescriptorHandleForHeapStart(s_fsr.rtv, &mid_rtv);
    g.dev->lpVtbl->CreateRenderTargetView(g.dev, s_fsr.mid, NULL, mid_rtv);

    /* FsrEasuCon */
    const float iw = 1.0f / (float)(s->w * s->k), ih = 1.0f / (float)(s->h * s->k);
    const float rx = (float)src_w / (float)w, ry = (float)src_h / (float)h;
    const float e[16] = { rx, ry, 0.5f * rx - 0.5f, 0.5f * ry - 0.5f,
                          iw, ih, iw, -ih,   -iw, 2.0f * ih, iw, 2.0f * ih,   0.0f, 4.0f * ih, 0.0f, 0.0f };
    u32 c[20] = {0};
    for (int i = 0; i < 16; i++) c[i] = ld_f2u(e[i]);
    ld_barrier(s_fsr.mid, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    ld_fsr_pass(s_fsr.easu, 0, mid_rtv, c, 0, 0, w, h);
    ld_barrier(s_fsr.mid, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);

    if (s_fsr_stops < 0.0f) {
        const char* v = getenv("RSX_FSR_SHARPNESS");
        rsx_live_draw_set_fsr_sharpness(v ? (float)atof(v) : 0.2f);
    }
    const float sharp = exp2f(-s_fsr_stops);  /* FsrRcasCon */
    memset(c, 0, sizeof c);
    c[0] = ld_f2u(sharp); c[16] = x; c[17] = y; c[18] = w; c[19] = h;
    ld_fsr_pass(s_fsr.rcas, 1, rtv_handle(bbi), c, x, y, w, h);
    return 1;
}

/* Present a surface whose size is not the swap chain's: draw it stretched over
 * the output rectangle (ld_output_rect). CopyResource needs identical sizes -- Twisted Metal
 * scans out a 720x480 display buffer into a 1280x704 window, and the copy put
 * it in the top-left corner. src_w/src_h: the display buffer's own size, or 0
 * for the whole surface. Returns 1 when recorded. */
static int ld_present_stretched(u32 si, u32 bbi, u32 src_w, u32 src_h)
{
    surface_t* s = &g.surfaces[si];
    if (!s->tex || !s->w || !s->h || !g.width || !g.height) return 0;
    if (!src_w || src_w > s->w) src_w = s->w;
    if (!src_h || src_h > s->h) src_h = s->h;
    ID3D12PipelineState* pso = ld_scaled_blit_pso(DXGI_FORMAT_R8G8B8A8_UNORM);
    if (!pso) return 0;
    u32 slots[SRV_TABLE_SIZE];
    for (u32 i = 0; i < SRV_TABLE_SIZE; i++) slots[i] = SRV_WHITE;
    slots[0] = SRV_SURFACE_BASE + si;
    const D3D12_GPU_DESCRIPTOR_HANDLE table = srv_table(slots);
    if (!table.ptr) return 0;
    ID3D12Resource* bb = g.backbuf[bbi];
    D3D12_RESOURCE_BARRIER bar[2] = {0};
    bar[0].Type = bar[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    bar[0].Transition.pResource = s->tex;
    bar[0].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    bar[0].Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    bar[0].Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    bar[1].Transition.pResource = bb;
    bar[1].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    bar[1].Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
    bar[1].Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    g.list->lpVtbl->ResourceBarrier(g.list, 2, bar);
    D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtv_handle(bbi);   /* [0, LD_SWAP_BUFFERS) = backbuffers */
    u32 ox, oy, ow, oh;
    ld_output_rect(&ox, &oy, &ow, &oh);
    if (ow != s_out_w || oh != s_out_h) {
        static const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        g.list->lpVtbl->ClearRenderTargetView(g.list, rtv, black, 0, NULL);
    }
    const int fsr = ld_fsr_draw(s, src_w * s->k, src_h * s->k, bbi, ox, oy, ow, oh);
    if (!fsr) {
    g.list->lpVtbl->OMSetRenderTargets(g.list, 1, &rtv, FALSE, NULL);
    ID3D12DescriptorHeap* heaps[] = {g.srv_heap, g.smp_heap};
    g.list->lpVtbl->SetDescriptorHeaps(g.list, 2, heaps);
    g.list->lpVtbl->SetPipelineState(g.list, pso);
    g_ld_list_epoch++;
    g.list->lpVtbl->SetGraphicsRootSignature(g.list, g_sblit_rs);
    const float r[4] = { 0.0f, 0.0f, (float)src_w / (float)s->w, (float)src_h / (float)s->h };
    g.list->lpVtbl->SetGraphicsRoot32BitConstants(g.list, 0, 4, r, 0);
    g.list->lpVtbl->SetGraphicsRootDescriptorTable(g.list, 1, table);
    D3D12_VIEWPORT vp = { (float)ox, (float)oy, (float)ow, (float)oh, 0.0f, 1.0f };
    D3D12_RECT sc = { (LONG)ox, (LONG)oy, (LONG)(ox + ow), (LONG)(oy + oh) };
    g.list->lpVtbl->RSSetViewports(g.list, 1, &vp);
    g.list->lpVtbl->RSSetScissorRects(g.list, 1, &sc);
    g.list->lpVtbl->IASetPrimitiveTopology(g.list, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    g.list->lpVtbl->DrawInstanced(g.list, 3, 1, 0, 0);
    }
    bar[0].Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    bar[0].Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    bar[1].Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    bar[1].Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
    g.list->lpVtbl->ResourceBarrier(g.list, 2, bar);
    { static int n = 0; if (n++ < 2)
        fprintf(stderr, "[present] surf %u %ux%u (src %ux%u) stretched to %ux%u\n",
                si, s->w, s->h, src_w, src_h, ow, oh); }
    return 1;
}

int rsx_live_draw_resolve_blit(u32 src_loc, u32 src_abs, u32 src_pitch, u32 ds, u32 dt,
                               u32 dst_loc, u32 dst_abs, u32 dst_pitch,
                               u32 out_x, u32 out_y, u32 out_w, u32 out_h)
{
    if (!g.ready || !src_pitch || !dst_pitch || !ds || !dt) return 0;
    /* Uneven or fractional factors cannot be a copy; they are drawn. */
    const int scaled = ds != dt || ds < 0x100000u || (ds & 0xFFFFFu) != 0;
    /* Source surface and the rect's guest position inside it. */
    /* The CLOSEST base at or below the address: surfaces' guest ranges
     * overlap (a stale surface at 0x0 "contains" 0x12804 too), and taking the
     * first match copied every 0x10000 tile out of that black surface. */
    int si = -1; u32 gx = 0, gy = 0;
    for (u32 i = 0; i < g.n_surfaces; i++) {
        const surface_t* s = &g.surfaces[i];
        if (!s->tex || s->location != src_loc || src_abs < s->offset) continue;
        const u32 d = src_abs - s->offset;
        if (d / src_pitch >= 2u * s->h) continue;
        if (si >= 0 && g.surfaces[si].offset > s->offset) continue;
        const u32 nx = (d % src_pitch) / 4u, ny = d / src_pitch;
        /* Two surfaces at one address (a split-screen view and the picture it is part of): the one
         * that holds the whole rect, then the one written last. */
        if (si >= 0 && g.surfaces[si].offset == s->offset) {
            const u32 rw = (u32)(((u64)out_w * ds) >> 20), rh = (u32)(((u64)out_h * dt) >> 20);
            const int in_new = nx + rw <= s->w && ny + rh <= s->h;
            const int in_old = gx + rw <= g.surfaces[si].w && gy + rh <= g.surfaces[si].h;
            if (in_old > in_new ||
                (in_old == in_new && g.surfaces[si].last_write_serial > s->last_write_serial)) continue;
        }
        si = (int)i; gx = nx; gy = ny;
    }
    if (si < 0) return 0;
    /* Destination: the display buffer this tile writes into. */
    int bi = -1;
    for (u32 b = 0; b < 8; b++) {
        const display_buffer_t* d = &g.display_buffers[b];
        if (d->valid && d->location == dst_loc && dst_abs >= d->offset &&
            dst_abs < d->offset + d->pitch * d->height) { bi = (int)b; break; }
    }
    if (bi < 0) return 0;
    const display_buffer_t* db = &g.display_buffers[bi];
    const u32 dx = (dst_abs - db->offset) % db->pitch / 4u + out_x;
    const u32 dy = (dst_abs - db->offset) / db->pitch + out_y;
    const u32 slot = surface_get(db->location, db->offset, db->width, db->height, g.surfaces[si].fmt);
    if (slot == LD_INVALID_SURFACE || (int)slot == si) return 0;
    surface_t* dst = &g.surfaces[slot];
    if (scaled) {
        /* Source extent in the blit's source units, which match host pixels
         * for a surface the host renders at its guest size. */
        u32 w = out_w, h = out_h;
        if (dx >= dst->w || dy >= dst->h) return 0;
        if (dx + w > dst->w) w = dst->w - dx;
        if (dy + h > dst->h) h = dst->h - dy;
        const float sw = (float)out_w * ((float)ds / 1048576.0f);
        const float sh = (float)out_h * ((float)dt / 1048576.0f);
        return ld_scaled_blit((u32)si, (float)gx, (float)gy, sw, sh, slot, dx, dy, w, h);
    }
    if (dst->fmt != g.surfaces[si].fmt) return 0;
    const u32 k = ds >> 20;                       /* 20.12 fixed -> integer factor */
    const u32 sx = gx, sy = gy;
    u32 w = out_w, h = out_h;
    if (dx >= dst->w || dy >= dst->h || sx >= g.surfaces[si].w || sy >= g.surfaces[si].h) return 0;
    if (dx + w > dst->w) w = dst->w - dx;
    if (dy + h > dst->h) h = dst->h - dy;
    if (sx + w * k > g.surfaces[si].w) w = (g.surfaces[si].w - sx) / k;
    if (sy + h * k > g.surfaces[si].h) h = (g.surfaces[si].h - sy) / k;
    if (!w || !h) return 0;
    if (k > 1 && g.surfaces[si].k * dst->k > 1u)
        return ld_scaled_blit((u32)si, (float)sx, (float)sy, (float)(w * k), (float)(h * k), slot, dx, dy, w, h);
    if (k > 1) {
        if (!ld_downsample((u32)si, sx, sy, k, slot, dx, dy, w, h)) return 0;
        ld_surface_note_write(slot, LD_SURFACE_WRITE_COPY);
        return 1;
    }
    if (g.surfaces[si].k != dst->k)
        return ld_scaled_blit((u32)si, (float)sx, (float)sy, (float)w, (float)h, slot, dx, dy, w, h);
    const u32 sk = dst->k;
    ID3D12Resource* s = g.surfaces[si].tex;
    D3D12_RESOURCE_BARRIER b[2] = {0};
    for (int q = 0; q < 2; q++) {
        b[q].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b[q].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        b[q].Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    }
    b[0].Transition.pResource = s;        b[0].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    b[1].Transition.pResource = dst->tex; b[1].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
    g.list->lpVtbl->ResourceBarrier(g.list, 2, b);
    D3D12_TEXTURE_COPY_LOCATION sl = {0}, dl = {0};
    sl.pResource = s;        sl.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    dl.pResource = dst->tex; dl.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    D3D12_BOX box = { sx * sk, sy * sk, 0, (sx + w) * sk, (sy + h) * sk, 1 };
    g.list->lpVtbl->CopyTextureRegion(g.list, &dl, dx * sk, dy * sk, 0, &sl, &box);
    for (int q = 0; q < 2; q++) {
        b[q].Transition.StateBefore = b[q].Transition.StateAfter;
        b[q].Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    }
    g.list->lpVtbl->ResourceBarrier(g.list, 2, b);
    ld_surface_note_write(slot, LD_SURFACE_WRITE_COPY);
    if (s_csv_file && s_csv_gate_open) {
        fprintf(s_csv_file, "#resolve,%u,%u:0x%X,%u:0x%X,%u,%u,%ux%u\n", g_ld_frames,
                src_loc, src_abs, dst_loc, dst_abs, sx, sy, w, h);
        fflush(s_csv_file);
    }
    return 1;
}

void rsx_live_draw_note_resolve(u32 src_loc, u32 src_abs, u32 dst_loc, u32 dst_abs)
{
    if (!g.ready) return;
    for (u32 b = 0; b < 8; b++) {
        display_buffer_t* d = &g.display_buffers[b];
        if (!d->valid || d->location != dst_loc || d->offset != dst_abs) continue;
        for (u32 i = 0; i < g.n_surfaces; i++) {
            const surface_t* s = &g.surfaces[i];
            if (s->tex && s->location == src_loc && s->offset == src_abs) {
                if (d->resolve_src != (int)i + 1)
                    fprintf(stderr, "[live-draw] display buffer %u resolves from surface %u (0x%X)\n",
                            b, i, s->offset);
                d->resolve_src = (int)i + 1;
                return;
            }
        }
    }
}

/* w x h guest pixels of surface si at (sx,sy) to surface di at (dx,dy), same format. */
static int ld_surface_copy(int si, u32 sx, u32 sy, int di, u32 dx, u32 dy, u32 w, u32 h);

static int ld_blit_gpu(u32 src_loc, u32 src_abs, u32 src_pitch,
                       u32 dst_loc, u32 dst_abs, u32 dst_pitch, u32 w, u32 h)
{
    if (!g.ready || !src_pitch || !dst_pitch || !w || !h) return 0;
    /* A copy with an end in main memory goes through guest memory instead
     * (rsx_live_draw_guest_read / _wrote): the CPU or an SPU works on those
     * bytes, and a live surface made here for the main-memory side would hide
     * whatever they write from later texture binds. Only local -> local stays
     * a GPU copy. */
    if (ld_nv3089_guest() && (src_loc == 1u || dst_loc == 1u)) return -6;
    u32 sx, sy, dx = 0, dy = 0;
    const int si = surface_containing(src_loc, src_abs, src_pitch, w, h, &sx, &sy);
    if (si < 0) return -1;            /* source is not a live surface */
    int di = surface_containing(dst_loc, dst_abs, dst_pitch, w, h, &dx, &dy);
    if (di < 0) {
        const u32 slot = surface_get(dst_loc, dst_abs, dst_pitch / 4u, h,
                                     g.surfaces[si].fmt);
        if (slot == LD_INVALID_SURFACE) return -2;
        di = (int)slot;
        if (w > g.surfaces[di].w || h > g.surfaces[di].h) return -3;
    }
    if (di == si) return -4;
    if (g.surfaces[di].fmt != g.surfaces[si].fmt) return -5;
    return ld_surface_copy(si, sx, sy, di, dx, dy, w, h);
}

static int ld_surface_copy(int si, u32 sx, u32 sy, int di, u32 dx, u32 dy, u32 w, u32 h)
{
    if (g.surfaces[si].k != g.surfaces[di].k)
        return ld_scaled_blit((u32)si, (float)sx, (float)sy, (float)w, (float)h, (u32)di, dx, dy, w, h) ? 1 : -7;
    const u32 sk = g.surfaces[di].k;
    ID3D12Resource* src = g.surfaces[si].tex;
    ID3D12Resource* dst = g.surfaces[di].tex;
    D3D12_RESOURCE_BARRIER b[2] = {0};
    for (int k = 0; k < 2; k++) {
        b[k].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b[k].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        b[k].Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    }
    b[0].Transition.pResource = src; b[0].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    b[1].Transition.pResource = dst; b[1].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
    g.list->lpVtbl->ResourceBarrier(g.list, 2, b);
    D3D12_TEXTURE_COPY_LOCATION s = {0}, d = {0};
    s.pResource = src; s.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    d.pResource = dst; d.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    D3D12_BOX box = { sx * sk, sy * sk, 0, (sx + w) * sk, (sy + h) * sk, 1 };
    g.list->lpVtbl->CopyTextureRegion(g.list, &d, dx * sk, dy * sk, 0, &s, &box);
    for (int k = 0; k < 2; k++) {
        b[k].Transition.StateBefore = b[k].Transition.StateAfter;
        b[k].Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    }
    g.list->lpVtbl->ResourceBarrier(g.list, 2, b);
    ld_surface_note_write((u32)di, LD_SURFACE_WRITE_COPY);
    return 1;
}

/* A target can be part of a bigger picture in the same guest memory: Twisted Metal's split-screen
 * vehicle select draws each player's 1024x352 view into the 1280x704 picture at 0x00AB0000, one at
 * its first pixel, one 256 pixels right and 352 rows down (0x00E20400), then the menu over both;
 * its cooperative story does the same at 0x01190000. Here every size has a surface of its own, so
 * the two are kept equal by copies: view -> picture when the title moves on from the view or
 * writes into it (ld_view_flush), picture -> view before the view is used and the picture is the
 * newer one (ld_view_pull). Colour pictures only: the half-float layers of the same title share
 * memory as scratch space, with nothing to keep. LD_VIEWS=0 = off. */
static int ld_view_parent(u32 slot, u32* ox, u32* oy)
{
    static int on = -1;
    if (on < 0) { const char* e = getenv("LD_VIEWS"); on = !(e && *e == '0'); }
    if (!on || slot >= g.n_surfaces) return -1;
    const surface_t* v = &g.surfaces[slot];
    if (!v->tex || v->fmt != DXGI_FORMAT_R8G8B8A8_UNORM || !v->pitch) return -1;
    int best = -1;
    for (u32 i = 0; i < g.n_surfaces; i++) {
        const surface_t* s = &g.surfaces[i];
        if (i == slot || !s->tex || s->location != v->location || s->pitch != v->pitch || s->fmt != v->fmt ||
            v->offset < s->offset || !s->last_write_serial || (s->w <= v->w && s->h <= v->h)) continue;
        const u32 d = v->offset - s->offset, y = d / v->pitch, xb = d % v->pitch;
        if (xb % 4u || xb / 4u + v->w > s->w || y + v->h > s->h) continue;
        if (best >= 0 && g.surfaces[best].last_write_serial >= s->last_write_serial) continue;
        best = (int)i; *ox = xb / 4u; *oy = y;
    }
    return best;
}

static void ld_view_flush(u32 slot)
{
    u32 x = 0, y = 0;
    if (slot >= g.n_surfaces) return;
    surface_t* v = &g.surfaces[slot];
    if (!v->last_write_serial || v->view_serial == v->last_write_serial) return;
    const int p = ld_view_parent(slot, &x, &y);
    if (p < 0) return;
    static u32 logs;
    if (PS3_LOG_FIRST(logs, 12))
        fprintf(stderr, "[live-draw] view 0x%X %ux%u is part of 0x%X %ux%u at %u,%u\n", v->offset, v->w, v->h,
                g.surfaces[p].offset, g.surfaces[p].w, g.surfaces[p].h, x, y);
    ld_surface_copy((int)slot, 0, 0, p, x, y, v->w, v->h);
    v->view_serial = v->last_write_serial;
    v->picture_serial = g.surfaces[p].last_write_serial;
}

static void ld_view_pull(u32 slot, int in_draw)
{
    u32 x = 0, y = 0;
    const int p = ld_view_parent(slot, &x, &y);
    if (p < 0) return;
    surface_t* v = &g.surfaces[slot];
    const surface_t* s = &g.surfaces[p];
    if (s->last_write_serial <= v->last_write_serial || s->last_write_serial == v->picture_serial) return;
    if (in_draw && s->k != v->k) return;      /* a scaled copy is a draw of its own */
    ld_surface_copy(p, x, y, (int)slot, 0, 0, v->w, v->h);
    v->view_serial = v->last_write_serial;
    v->picture_serial = s->last_write_serial;
}

static u32 current_surface(void)
{
    rsx_dsp_surface sf;
    rsx_dsp_get_surface(&g.rsx, &sf);
    /* Selector 2 addresses colour target B alone (ld_ct_select). */
    const u32 ct = ld_ct_first(sf.color_target);
    const u32 slot = surface_get(sf.color_location[ct], sf.color_offset[ct],
                                 sf.clip_w, sf.clip_h,
                                 sf.color_format == RSX_SURFACE_FMT_F_W16Z16Y16X16
                                     ? DXGI_FORMAT_R16G16B16A16_FLOAT
                                     : DXGI_FORMAT_R8G8B8A8_UNORM);
    if (slot != LD_INVALID_SURFACE) g.surfaces[slot].pitch = sf.color_pitch[ct];
    static u32 last = LD_INVALID_SURFACE;
    if (slot != last) { const u32 was = last; last = slot; ld_view_flush(was); ld_view_pull(slot, 0); }
    return slot;
}

/* On RSX each zeta (depth) address is distinct memory. The offline renderer's
 * s31 fix proved that sharing one D3D depth resource across all of this game's
 * shadow, scene and post-processing passes cross-contaminates later depth
 * tests. Keep the legacy shared target only as a bounded allocation fallback. */
static int honor_zeta_track(void)
{
    static int initialized = 0;
    static int enabled = 1;
    if (!initialized) {
        initialized = 1;
        enabled = getenv("RSX_NO_ZETA_TRACK") ? 0 : 1;
        fprintf(stderr, "[zetatrack] live per-zeta depth %s\n",
                enabled ? "ON" : "OFF (legacy shared target)");
    }
    return enabled;
}

static D3D12_CPU_DESCRIPTOR_HANDLE dsv_handle(u32 slot)
{
    D3D12_CPU_DESCRIPTOR_HANDLE h;
    g.dsv_heap->lpVtbl->GetCPUDescriptorHandleForHeapStart(g.dsv_heap, &h);
    h.ptr += (size_t)slot * g.dsv_step;
    return h;
}

#include "rsx_late_depth.h"
#include "rsx_zpass.h"

/* The R32F snapshot is sized from the clip of the first pass that bound the
 * zeta. A title that first binds its full-screen zeta with a smaller clip
 * (a 512x512 pass into a 1280x720 depth buffer) kept a 512x512 snapshot, and
 * every later full-size read of that depth saw 0 outside the top-left
 * corner. Grow the snapshot to the largest clip bound since, within the
 * depth resource. */
static void zdepth_pack_create(u32 i, u32 w, u32 h)
{
    zdepth_t* z = &g.zdepths[i];
    D3D12_HEAP_PROPERTIES hp = {0};
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC rd = {0};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rd.Width = w * z->k; rd.Height = h * z->k;
    rd.DepthOrArraySize = 1; rd.MipLevels = 1;
    rd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    rd.SampleDesc.Count = 1;
    rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    ID3D12Resource* pack = NULL;
    if (FAILED(g.dev->lpVtbl->CreateCommittedResource(
            g.dev, &hp, D3D12_HEAP_FLAG_NONE, &rd,
            D3D12_RESOURCE_STATE_UNORDERED_ACCESS, NULL,
            &IID_ID3D12Resource, (void**)&pack))) {
        fprintf(stderr, "[zetatrack] pack create failed #%u %ux%u\n", i, w, h);
        return;
    }
    if (z->pack) retire_texture(z->pack);
    z->pack = pack;
    z->pack_state = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    uav_write_zpack(UAV_ZPACK_BASE + i, pack);
}
static void zdepth_grow_snapshot(u32 i, u32 rt_w, u32 rt_h)
{
    zdepth_t* z = &g.zdepths[i];
    if (!z->snapshot) return;
    u32 nw = rt_w < z->w ? rt_w : z->w, nh = rt_h < z->h ? rt_h : z->h;
    if (nw < z->snapshot_w) nw = z->snapshot_w;
    if (nh < z->snapshot_h) nh = z->snapshot_h;
    if (nw == z->snapshot_w && nh == z->snapshot_h) return;
    D3D12_HEAP_PROPERTIES hp = {0};
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC rd = {0};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rd.Width = nw * z->k;
    rd.Height = nh * z->k;
    rd.DepthOrArraySize = 1;
    rd.MipLevels = 1;
    rd.Format = DXGI_FORMAT_R32_FLOAT;
    rd.SampleDesc.Count = 1;
    rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    ID3D12Resource* snap = NULL;
    if (FAILED(g.dev->lpVtbl->CreateCommittedResource(
            g.dev, &hp, D3D12_HEAP_FLAG_NONE, &rd,
            D3D12_RESOURCE_STATE_UNORDERED_ACCESS, NULL,
            &IID_ID3D12Resource, (void**)&snap))) {
        fprintf(stderr, "[zetatrack] snapshot grow failed %u:0x%X %ux%u\n",
                z->location, z->offset, nw, nh);
        return;
    }
    fprintf(stderr, "[zetatrack] snapshot %u:0x%X grown %ux%u -> %ux%u\n",
            z->location, z->offset, z->snapshot_w, z->snapshot_h, nw, nh);
    /* The open command list may still read the old one. */
    retire_texture(z->snapshot);
    z->snapshot = snap;
    z->snapshot_w = nw;
    z->snapshot_h = nh;
    z->snapshot_state = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    srv_write_zdepth(SRV_ZDEPTH_BASE + i, z->snapshot);
    uav_write_zdepth(UAV_ZDEPTH_BASE + i, z->snapshot);
    zdepth_pack_create(i, nw, nh);
    /* The depth resource still holds what the old snapshot held (a clear
     * would have invalidated both): resolve it again at the next read. */
    if (z->snapshot_valid) z->had_write = 1;
    z->snapshot_valid = 0;
}

/* Returns DSV slot 1+i. Slot 0 is the legacy shared depth fallback. */
static u32 zdepth_get(u32 location, u32 offset, u32 rt_w, u32 rt_h)
{
    if (!honor_zeta_track()) return 0;
    /* The DSV must cover the complete live framebuffer/viewport it is bound
     * with.  Some early passes declare a smaller clip than the active canvas;
     * allocating only that clip causes the D3D device to reject later
     * surface/PSO creation.  Sampling a declared-size window from this padded
     * backing remains a separate SRV concern. */
    u32 want_w = rt_w > g.width ? rt_w : g.width;
    u32 want_h = rt_h > g.height ? rt_h : g.height;
    const u32 scale = ld_target_scale(location, offset, rt_w, rt_h);
    u32 slot = MAX_SURFACES;
    for (u32 i = 0; i < g.n_zdepths; i++) {
        zdepth_t* z = &g.zdepths[i];
        if (z->location == location && z->offset == offset) {
            if (z->w >= want_w && z->h >= want_h && z->k == scale) {
                zdepth_grow_snapshot(i, rt_w, rt_h);
                return 1 + i;
            }
            slot = i;
            break;
        }
    }
    if (slot == MAX_SURFACES) {
        if (g.n_zdepths >= MAX_SURFACES) {
            fprintf(stderr, "[zetatrack] live cache full; shared fallback\n");
            return 0;
        }
        slot = g.n_zdepths;
    } else {
        zdepth_t* old = &g.zdepths[slot];
        if (want_w < old->w) want_w = old->w;
        if (want_h < old->h) want_h = old->h;
        fprintf(stderr,
                "[zetatrack] live zeta %u:0x%X outgrown %ux%u -> %ux%u\n",
                location, offset, old->w, old->h, want_w, want_h);
        if (old->tex) {
            /* Draws already recorded in the open command list may still
             * reference this DSV.  D3D12 command lists do not retain resource
             * lifetimes for the application, so release it only after the
             * next submit/fence completes. */
            retire_texture(old->tex);
            old->tex = NULL;
        }
        if (old->snapshot) {
            retire_texture(old->snapshot);
            old->snapshot = NULL;
        }
    }

    D3D12_HEAP_PROPERTIES hp = {0};
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC rd = {0};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rd.Width = want_w * scale;
    rd.Height = want_h * scale;
    rd.DepthOrArraySize = 1;
    rd.MipLevels = 1;
    rd.Format = DXGI_FORMAT_R32G8X24_TYPELESS;
    rd.SampleDesc.Count = 1;
    rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    D3D12_CLEAR_VALUE cv = {0};
    /* Optimized clear values must use the typed DSV format even though the
     * resource itself is typeless so it can also be exposed through an SRV. */
    cv.Format = DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
    cv.DepthStencil.Depth = 1.0f;
    zdepth_t* z = &g.zdepths[slot];
    HRESULT create_hr = g.dev->lpVtbl->CreateCommittedResource(
            g.dev, &hp, D3D12_HEAP_FLAG_NONE, &rd,
            D3D12_RESOURCE_STATE_DEPTH_WRITE, &cv,
            &IID_ID3D12Resource, (void**)&z->tex);
    if (FAILED(create_hr)) {
        fprintf(stderr,
                "[zetatrack] live create failed %u:0x%X hr=0x%08lX; shared fallback\n",
                location, offset, (unsigned long)create_hr);
        z->tex = NULL;
        return 0;
    }
    z->location = location;
    z->offset = offset;
    z->w = want_w;
    z->h = want_h;
    z->k = scale;
    z->had_write = 0;
    z->snapshot_valid = 0;
    z->snapshot_w = rt_w ? rt_w : want_w;
    z->snapshot_h = rt_h ? rt_h : want_h;
    if (z->snapshot_w > want_w) z->snapshot_w = want_w;
    if (z->snapshot_h > want_h) z->snapshot_h = want_h;
    D3D12_DEPTH_STENCIL_VIEW_DESC dsvd = {0};
    dsvd.Format = DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
    dsvd.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
    g.dev->lpVtbl->CreateDepthStencilView(
        g.dev, z->tex, &dsvd, dsv_handle(1 + slot));

    /* D3D12 forbids a partial CopyTextureRegion from a depth/stencil
     * resource.  Keep the replay-proven logical dimensions and resolve the
     * depth plane with a compute shader instead; that is a normal SRV read,
     * not a depth-resource copy operation. */
    D3D12_RESOURCE_DESC snapshot_rd = {0};
    snapshot_rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    snapshot_rd.Width = z->snapshot_w * scale;
    snapshot_rd.Height = z->snapshot_h * scale;
    snapshot_rd.DepthOrArraySize = 1;
    snapshot_rd.MipLevels = 1;
    snapshot_rd.Format = DXGI_FORMAT_R32_FLOAT;
    snapshot_rd.SampleDesc.Count = 1;
    snapshot_rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    HRESULT snapshot_hr = g.dev->lpVtbl->CreateCommittedResource(
            g.dev, &hp, D3D12_HEAP_FLAG_NONE, &snapshot_rd,
            D3D12_RESOURCE_STATE_UNORDERED_ACCESS, NULL,
            &IID_ID3D12Resource, (void**)&z->snapshot);
    if (FAILED(snapshot_hr)) {
        fprintf(stderr,
                "[zetatrack] live snapshot create failed %u:0x%X "
                "%ux%u hr=0x%08lX; guest fallback\n",
                location, offset, z->snapshot_w, z->snapshot_h,
                (unsigned long)snapshot_hr);
        z->snapshot = NULL;
    } else {
        z->snapshot_state = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        srv_write_depth_source(SRV_DEPTH_SOURCE_BASE + slot, z->tex);
        srv_write_stencil_source(SRV_STENCIL_SOURCE_BASE + slot, z->tex);
        srv_write_zdepth(SRV_ZDEPTH_BASE + slot, z->snapshot);
        uav_write_zdepth(UAV_ZDEPTH_BASE + slot, z->snapshot);
        zdepth_pack_create(slot, z->snapshot_w, z->snapshot_h);
    }
    g.list->lpVtbl->ClearDepthStencilView(
        g.list, dsv_handle(1 + slot),
        D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL,
        1.0f, 0, 0, NULL);
    z->cleared = 1;
    fprintf(stderr,
            "[zetatrack] live new #%u %u:0x%X backing=%ux%u "
            "clip=%ux%u canvas=%ux%u\n",
            slot, location, offset, want_w, want_h,
            rt_w, rt_h, g.width, g.height);
    if (slot == g.n_zdepths) g.n_zdepths++;
    g_ld_table_gen++; g_ld_list_epoch++;
    return 1 + slot;
}

/* Preserve the last completed depth-writing pass before the guest clears or
 * reuses its live zeta.  The replay renderer gets these bytes from its
 * captured cross-frame memory image; live rendering must explicitly retain
 * the equivalent GPU result because the guest never reads it back to CPU
 * VRAM. */
static int zdepth_snapshot(u32 slot)
{
    if (!slot) return 0;
    zdepth_t* z = &g.zdepths[slot - 1];
    if (!z->snapshot || !g.depth_snapshot_rootsig ||
        !g.depth_snapshot_pso)
        return 0;
    if (!z->had_write) return z->snapshot_valid;

    D3D12_GPU_DESCRIPTOR_HANDLE source_table, destination_table;
    if (!depth_snapshot_descriptors(
            slot - 1u, &source_table, &destination_table)) {
        fprintf(stderr,
                "[zetatrack] depth snapshot descriptor ring exhausted "
                "at frame %u\n",
                g_ld_frames);
        return z->snapshot_valid;
    }

    D3D12_RESOURCE_BARRIER bars[2] = {0};
    u32 nbar = 0;
    bars[nbar].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    bars[nbar].Transition.pResource = z->tex;
    bars[nbar].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    bars[nbar].Transition.StateBefore = D3D12_RESOURCE_STATE_DEPTH_WRITE;
    bars[nbar].Transition.StateAfter =
        D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    nbar++;
    if (z->snapshot_state != D3D12_RESOURCE_STATE_UNORDERED_ACCESS) {
        bars[nbar].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        bars[nbar].Transition.pResource = z->snapshot;
        bars[nbar].Transition.Subresource =
            D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        bars[nbar].Transition.StateBefore = z->snapshot_state;
        bars[nbar].Transition.StateAfter =
            D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        nbar++;
    }
    g.list->lpVtbl->ResourceBarrier(g.list, nbar, bars);
    if (z->pack && z->pack_state != D3D12_RESOURCE_STATE_UNORDERED_ACCESS) {
        D3D12_RESOURCE_BARRIER pb = {0};
        pb.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        pb.Transition.pResource = z->pack;
        pb.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        pb.Transition.StateBefore = z->pack_state;
        pb.Transition.StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        g.list->lpVtbl->ResourceBarrier(g.list, 1, &pb);
        z->pack_state = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    }

    ID3D12DescriptorHeap* heaps[] = {g.srv_heap, g.smp_heap};
    g.list->lpVtbl->SetDescriptorHeaps(g.list, 2, heaps);
    g.list->lpVtbl->SetPipelineState(g.list, g.depth_snapshot_pso);
    g_ld_list_epoch++;
    g.list->lpVtbl->SetComputeRootSignature(
        g.list, g.depth_snapshot_rootsig);
    g.list->lpVtbl->SetComputeRootDescriptorTable(
        g.list, 0, source_table);
    g.list->lpVtbl->SetComputeRootDescriptorTable(
        g.list, 1, destination_table);
    g.list->lpVtbl->Dispatch(
        g.list, (z->snapshot_w * z->k + 7u) / 8u,
        (z->snapshot_h * z->k + 7u) / 8u, 1);

    D3D12_RESOURCE_BARRIER uav_done = {0};
    uav_done.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    uav_done.UAV.pResource = z->snapshot;
    g.list->lpVtbl->ResourceBarrier(g.list, 1, &uav_done);

    D3D12_RESOURCE_BARRIER done[2] = {0};
    done[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    done[0].Transition.pResource = z->tex;
    done[0].Transition.Subresource =
        D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    done[0].Transition.StateBefore =
        D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    done[0].Transition.StateAfter = D3D12_RESOURCE_STATE_DEPTH_WRITE;
    done[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    done[1].Transition.pResource = z->snapshot;
    done[1].Transition.Subresource =
        D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    done[1].Transition.StateBefore =
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    done[1].Transition.StateAfter =
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    g.list->lpVtbl->ResourceBarrier(g.list, 2, done);
    z->snapshot_state = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    if (z->pack) {
        D3D12_RESOURCE_BARRIER pb[2] = {0};
        pb[0].Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        pb[0].UAV.pResource = z->pack;
        pb[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        pb[1].Transition.pResource = z->pack;
        pb[1].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        pb[1].Transition.StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        pb[1].Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        g.list->lpVtbl->ResourceBarrier(g.list, 2, pb);
        z->pack_state = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    }
    z->snapshot_valid = 1;
    z->had_write = 0;
    return 1;
}

/* ---------------------------------------------------------------------------
 * PSO cache (VP+FP+render-state keyed)
 * -----------------------------------------------------------------------*/
static u64 fnv1a(const void* data, u32 n, u64 h)
{
    const u8* p = (const u8*)data;
    for (u32 i = 0; i < n; i++) { h ^= p[i]; h *= 1099511628211ull; }
    return h;
}

static int sampler_table_needs_flush(const u32 slots[SMP_TABLE_SIZE])
{
    if (g.smp_ring_used < SMP_RING_TABLES) return 0;
    for (u32 i = 0; i < g.smp_ring_used; i++)
        if (memcmp(g.smp_ring_slots[i], slots,
                   sizeof(g.smp_ring_slots[i])) == 0)
            return 0;
    return 1;
}

static u32 shader_disk_cache_stage_index(u32 stage)
{
    return stage == 'V' ? 0u : 1u;
}

static void shader_disk_cache_progress(u64 value)
{
    if (value > 4u && (value & (value - 1u)) != 0u)
        return;
    fprintf(stderr,
            "[shader-disk-cache] hits{vs=%llu ps=%llu} "
            "misses{vs=%llu ps=%llu} writes{vs=%llu ps=%llu} "
            "rejects=%llu\n",
            (unsigned long long)g_ld_shader_disk_hits[0],
            (unsigned long long)g_ld_shader_disk_hits[1],
            (unsigned long long)g_ld_shader_disk_misses[0],
            (unsigned long long)g_ld_shader_disk_misses[1],
            (unsigned long long)g_ld_shader_disk_writes[0],
            (unsigned long long)g_ld_shader_disk_writes[1],
            (unsigned long long)g_ld_shader_disk_rejects);
}

static DWORD WINAPI ld_preload_thread(LPVOID arg);
static int shader_disk_cache_prepare(void)
{
    if (g_ld_shader_disk_ready >= 0)
        return g_ld_shader_disk_ready;
    g_ld_shader_disk_ready = 0;
    if (getenv("RSX_NO_SHADER_DISK_CACHE")) {
        fprintf(stderr, "[shader-disk-cache] disabled\n");
        return 0;
    }

    const char* override_dir = getenv("RSX_SHADER_CACHE_DIR");
    if (override_dir && override_dir[0]) {
        if (snprintf(g_ld_shader_disk_dir, sizeof(g_ld_shader_disk_dir),
                     "%s", override_dir) < 0 ||
            strlen(g_ld_shader_disk_dir) >= sizeof(g_ld_shader_disk_dir) - 1u)
            return 0;
    } else {
        CreateDirectoryA("scratch", NULL);
        snprintf(g_ld_shader_disk_dir, sizeof(g_ld_shader_disk_dir),
                 "scratch\\rsx_shader_cache_v%u",
                 SHADER_DISK_CACHE_VERSION);
    }

    if (!CreateDirectoryA(g_ld_shader_disk_dir, NULL) &&
        GetLastError() != ERROR_ALREADY_EXISTS) {
        fprintf(stderr,
                "[shader-disk-cache] cannot create '%s' error=%lu\n",
                g_ld_shader_disk_dir, (unsigned long)GetLastError());
        return 0;
    }
    const DWORD attributes = GetFileAttributesA(g_ld_shader_disk_dir);
    if (attributes == INVALID_FILE_ATTRIBUTES ||
        !(attributes & FILE_ATTRIBUTE_DIRECTORY))
        return 0;

    g_ld_shader_disk_ready = 1;
    { const char* e = getenv("LD_SHADER_PRELOAD");
      if (!(e && *e == '0')) {
          HANDLE t = CreateThread(NULL, 0, ld_preload_thread, NULL, 0, NULL);
          if (t) CloseHandle(t);
      } }
    fprintf(stderr, "[shader-disk-cache] enabled dir='%s' version=%u\n",
            g_ld_shader_disk_dir, SHADER_DISK_CACHE_VERSION);
    return 1;
}

static int shader_disk_cache_path(
    char path[MAX_PATH], u32 stage, u64 hash, u32 source_length)
{
    if (!shader_disk_cache_prepare())
        return 0;
    const int length = snprintf(
        path, MAX_PATH, "%s\\%c_%016llX_%08X.bin",
        g_ld_shader_disk_dir, (char)stage,
        (unsigned long long)hash, source_length);
    return length > 0 && length < MAX_PATH;
}

/* The whole disk cache, read into memory once by a background thread: opening
 * a file in the middle of a draw costs milliseconds (virus scanner included),
 * and one frame can ask for a dozen. LD_SHADER_PRELOAD=0: off. */
typedef struct { u64 hash; u8* data; u32 bytes, stage; } ld_preload_entry;
static ld_preload_entry* s_preload;       /* open addressing, size a power of two */
static u32 s_preload_mask;
static volatile LONG s_preload_ready;

static DWORD WINAPI ld_preload_thread(LPVOID arg)
{
    (void)arg;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    LARGE_INTEGER t0, t1, f; QueryPerformanceCounter(&t0); QueryPerformanceFrequency(&f);
    char path[MAX_PATH]; WIN32_FIND_DATAA fd; u32 n = 0, files = 0; u64 bytes = 0;
    snprintf(path, sizeof path, "%s\\*.bin", g_ld_shader_disk_dir);
    HANDLE h = FindFirstFileA(path, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do n++; while (FindNextFileA(h, &fd));
    FindClose(h);
    u32 cap = 1024; while (cap < n * 2u) cap <<= 1;
    ld_preload_entry* table = (ld_preload_entry*)calloc(cap, sizeof *table);
    if (!table) return 0;
    h = FindFirstFileA(path, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            const u32 size = fd.nFileSizeLow;
            shader_disk_cache_header hd;
            if (fd.nFileSizeHigh || size <= sizeof hd || size > 16u << 20 || files >= cap / 2u) continue;
            snprintf(path, sizeof path, "%s\\%s", g_ld_shader_disk_dir, fd.cFileName);
            FILE* file = fopen(path, "rb"); if (!file) continue;
            u8* data = (u8*)malloc(size);
            const int ok = data && fread(data, 1, size, file) == size;
            fclose(file);
            if (ok) memcpy(&hd, data, sizeof hd);
            if (!ok || hd.magic != SHADER_DISK_CACHE_MAGIC || hd.version != SHADER_DISK_CACHE_VERSION ||
                (u64)sizeof hd + hd.source_length + hd.blob_length != size) { free(data); continue; }
            u32 i = (u32)(hd.source_hash ^ (hd.source_hash >> 32)) & (cap - 1u);
            while (table[i].data) i = (i + 1u) & (cap - 1u);
            table[i].hash = hd.source_hash; table[i].data = data;
            table[i].bytes = size; table[i].stage = hd.stage;
            files++; bytes += size;
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    s_preload = table; s_preload_mask = cap - 1u;
    InterlockedExchange(&s_preload_ready, 1);
    QueryPerformanceCounter(&t1);
    fprintf(stderr, "[shader-disk-cache] %u shaders (%.0f MB) read into memory in %.1f s\n", files,
            (double)bytes / 1048576.0, (double)(t1.QuadPart - t0.QuadPart) / (double)f.QuadPart);
    return 0;
}

static ID3DBlob* ld_preload_find(u32 stage, const char* source, u32 length, u64 hash)
{
    if (!LD_READ_FLAG(s_preload_ready)) return NULL;
    for (u32 i = (u32)(hash ^ (hash >> 32)) & s_preload_mask; s_preload[i].data; i = (i + 1u) & s_preload_mask) {
        const ld_preload_entry* e = &s_preload[i];
        shader_disk_cache_header hd;
        if (e->hash != hash || e->stage != stage) continue;
        memcpy(&hd, e->data, sizeof hd);
        if (hd.source_length != length || !hd.blob_length || hd.blob_length > SHADER_DISK_CACHE_MAX_BLOB ||
            memcmp(e->data + sizeof hd, source, length) != 0) continue;
        ID3DBlob* blob = NULL;
        if (FAILED(D3DCreateBlob(hd.blob_length, &blob)) || !blob) return NULL;
        memcpy(blob->lpVtbl->GetBufferPointer(blob), e->data + sizeof hd + length, hd.blob_length);
        return blob;
    }
    return NULL;
}

static ID3DBlob* shader_disk_cache_load(
    u32 stage, const char* source, u32 source_length, u64 hash)
{
    LD_SCOPE(LD_T_DISK);
    { ID3DBlob* ready = ld_preload_find(stage, source, source_length, hash);
      if (ready) {
          shader_disk_cache_progress(++g_ld_shader_disk_hits[shader_disk_cache_stage_index(stage)]);
          return ready;
      } }
    char path[MAX_PATH];
    const u32 stage_index = shader_disk_cache_stage_index(stage);
    if (!shader_disk_cache_path(path, stage, hash, source_length))
        return NULL;

    FILE* file = fopen(path, "rb");
    if (!file) {
        const u64 value = ++g_ld_shader_disk_misses[stage_index];
        shader_disk_cache_progress(value);
        return NULL;
    }

    shader_disk_cache_header header;
    memset(&header, 0, sizeof(header));
    int valid = fread(&header, sizeof(header), 1, file) == 1 &&
        header.magic == SHADER_DISK_CACHE_MAGIC &&
        header.version == SHADER_DISK_CACHE_VERSION &&
        header.stage == stage && header.source_hash == hash &&
        header.source_length == source_length && source_length <= 256u * 1024u &&
        header.blob_length > 0 &&
        header.blob_length <= SHADER_DISK_CACHE_MAX_BLOB;
    char* stored_source = NULL;
    ID3DBlob* blob = NULL;
    if (valid) {
        stored_source = (char*)malloc(source_length ? source_length : 1u);
        valid = stored_source != NULL &&
            fread(stored_source, 1, source_length, file) == source_length &&
            memcmp(stored_source, source, source_length) == 0;
    }
    if (valid) {
        valid = SUCCEEDED(D3DCreateBlob(header.blob_length, &blob)) && blob &&
            fread(blob->lpVtbl->GetBufferPointer(blob), 1,
                  header.blob_length, file) == header.blob_length;
    }
    free(stored_source);
    fclose(file);

    if (!valid) {
        if (blob)
            blob->lpVtbl->Release(blob);
        DeleteFileA(path);
        g_ld_shader_disk_rejects++;
        const u64 value = ++g_ld_shader_disk_misses[stage_index];
        shader_disk_cache_progress(value);
        return NULL;
    }

    const u64 value = ++g_ld_shader_disk_hits[stage_index];
    shader_disk_cache_progress(value);
    return blob;
}

static void shader_disk_cache_store(
    u32 stage, const char* source, u32 source_length, u64 hash,
    ID3DBlob* blob)
{
    if (!blob || source_length > 256u * 1024u)
        return;
    const size_t blob_length = blob->lpVtbl->GetBufferSize(blob);
    if (!blob_length || blob_length > SHADER_DISK_CACHE_MAX_BLOB)
        return;

    char path[MAX_PATH], temporary[MAX_PATH];
    if (!shader_disk_cache_path(path, stage, hash, source_length))
        return;
    const int temporary_length = snprintf(
        temporary, sizeof(temporary), "%s.tmp.%lu.%lu", path,
        (unsigned long)GetCurrentProcessId(), (unsigned long)GetCurrentThreadId());
    if (temporary_length <= 0 || temporary_length >= sizeof(temporary))
        return;

    shader_disk_cache_header header;
    memset(&header, 0, sizeof(header));
    header.magic = SHADER_DISK_CACHE_MAGIC;
    header.version = SHADER_DISK_CACHE_VERSION;
    header.stage = stage;
    header.source_length = source_length;
    header.blob_length = (u32)blob_length;
    header.source_hash = hash;

    FILE* file = fopen(temporary, "wb");
    if (!file)
        return;
    const int wrote = fwrite(&header, sizeof(header), 1, file) == 1 &&
        fwrite(source, 1, source_length, file) == source_length &&
        fwrite(blob->lpVtbl->GetBufferPointer(blob), 1,
               blob_length, file) == blob_length &&
        fflush(file) == 0;
    fclose(file);
    if (!wrote || !MoveFileExA(
            temporary, path,
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileA(temporary);
        return;
    }

    const u32 stage_index = shader_disk_cache_stage_index(stage);
    const u64 value = ++g_ld_shader_disk_writes[stage_index];
    shader_disk_cache_progress(value);
}

/* LD_SRGB=0: no gamma on texture reads or target writes (see get_pso). */
static int ld_srgb_on(void)
{
    static int on = -1;
    if (on < 0) { const char* e = getenv("LD_SRGB"); on = !(e && *e && atoi(e) == 0); }
    return on;
}

/* LD_SHADOW_DEPTH16 (default 1; 0 = off; 2 = also compare DEPTH24_D8 reads).
 *
 * Twisted Metal samples its shadow map (zeta 0:0x22D0000) as DEPTH16
 * (0x92 + LN + UN) and sums the taps without comparing anything: the program
 * relies on the hardware depth comparison selected by the zfunc field of
 * TEXTURE_ADDRESS. Two things were missing. The bind took the colour surface
 * at the zeta's address (the empty nominal target of the shadow pass) because
 * only 0x90 was treated as a depth read, and the fragment program was
 * translated without the comparison, so even real depth would have been
 * summed as if it were light. Six zero taps = everything in shadow.
 *
 * DEPTH24_D8 comparison stays opt-in (=2): titles already running on this
 * path read 0x90 as plain depth with whatever zfunc they left behind. */
static int ld_shadow_depth16(void)
{
    static int mode = -1;
    if (mode < 0) {
        const char* e = getenv("LD_SHADOW_DEPTH16");
        mode = e ? atoi(e) : 1;
        if (mode < 0) mode = 0;
        fprintf(stderr, "[shadow16] LD_SHADOW_DEPTH16=%d: DEPTH16 textures %s\n",
                mode, mode ? "read the zeta snapshot, with hardware depth comparison"
                           : "handled as before (colour surface, no comparison)");
    }
    return mode;
}

/* A texture format whose read of a zeta's address is a depth read (binds the
 * zeta snapshot rather than a colour surface at that address). */
static int ld_tex_reads_zeta_depth(u32 format)
{
    const u32 base = format & TEX_FMT_BASE_MASK;
    if (base == TEX_FMT_DEPTH24_D8) return 1;
    /* DEPTH24_D8_FLOAT, DEPTH16, DEPTH16_FLOAT */
    return base >= 0x91 && base <= 0x93 && ld_shadow_depth16();
}

/* Depth-comparison descriptors of the current fragment program's texture
 * units, for rsx_fp_decompile_buffered_shadow_ex. Returns the mask of units
 * that compare (0 = translate as before; `out` is then all zero). A unit whose
 * layout the translator does not support (float depth, mip chain, mismatched
 * min/mag filter) is left without comparison instead of failing the draw. */
static u32 ld_shadow_descs(const u8* fp_uc, u32 fp_size, rsx_fp_shadow_desc out[16])
{
    memset(out, 0, 16 * sizeof(out[0]));
    const int mode = ld_shadow_depth16();
    /* The comparison exists in the buffered-constant translator only. */
    if (!mode || !ld_fp_constants_buffered()) return 0;
    u32 candidates = 0;
    rsx_dsp_texture t[RSX_DSP_NUM_TEXTURES];
    for (u32 u = 0; u < RSX_DSP_NUM_TEXTURES; u++) {
        rsx_dsp_get_texture(&g.rsx, u, &t[u]);
        if (!t[u].enabled) continue;
        const u32 base = t[u].format & TEX_FMT_BASE_MASK;
        if (base == TEX_FMT_DEPTH24_D8 ? mode >= 2 : (base >= 0x91 && base <= 0x93))
            candidates |= 1u << u;
    }
    if (!candidates) return 0;   /* the common draw: no program scan */
    candidates &= rsx_fp_texture_units(fp_uc, fp_size);
    u32 mask = 0;
    for (u32 u = 0; u < RSX_DSP_NUM_TEXTURES; u++) {
        if (!((candidates >> u) & 1u)) continue;
        rsx_fp_shadow_desc d;
        rsx_fp_shadow_desc_from_texture(&d, t[u].format, t[u].dimension,
            t[u].cubemap, t[u].mipmaps, t[u].filter, t[u].wrap, t[u].control0);
        if (d.enabled == 1) {
            out[u] = d;
            mask |= 1u << u;
            { static u32 n;
              if (PS3_LOG_FIRST(n, 4))
                  fprintf(stderr, "[shadow16] unit %u %u:0x%X fmt=0x%02X %ux%u: depth "
                                  "comparison zfunc=%u %s%s\n",
                          u, t[u].location, t[u].offset, t[u].format & 0xFF,
                          t[u].width, t[u].height, d.func,
                          d.linear ? "linear" : "nearest",
                          d.unnormalized ? " texel coordinates" : ""); }
        } else if (d.enabled) {
            static u32 n;
            if (PS3_LOG_FIRST(n, 4))
                fprintf(stderr, "[shadow16] unit %u fmt=0x%02X mips=%u filter=0x%08X: "
                                "comparison layout not supported, sampled without it\n",
                        u, t[u].format & 0xFF, t[u].mipmaps, t[u].filter);
        }
    }
    return mask;
}

/* Depth bounds on a card without them (Mesa's processor renderer has none). The title uses them with the
 * depth test off, so that test is free: the whole draw is put at the depth of the bound (viewport) and
 * compared with what is stored, nothing is written. 2 = stored depth at most *at, 3 = at least *at,
 * 0 = every depth is inside. With both ends inside the range only the far one is looked at. */
static int s_db_plain;
static u32 ld_db_plain(float* at)
{
    if (!s_db_plain || !(rsx_dsp_reg(&g.rsx, M_DEPTH_BOUNDS_TEST_ENABLE) & 1)) return 0;
    const u32 lo = rsx_dsp_reg(&g.rsx, M_DEPTH_BOUNDS_MIN), hi = rsx_dsp_reg(&g.rsx, M_DEPTH_BOUNDS_MAX);
    float mn, mx; memcpy(&mn, &lo, 4); memcpy(&mx, &hi, 4);
    const u32 kind = mx < 1.0f ? 2u : mn > 0.0f ? 3u : 0u;
    const int busy = rsx_dsp_reg(&g.rsx, M_DEPTH_TEST_ENABLE) & 1;
    if (kind && (busy || (mx < 1.0f && mn > 0.0f))) {
        static u32 n;
        if (PS3_LOG_FIRST(n, 4)) fprintf(stderr, "[depth-bounds] only in part: %.6f..%.6f, depth test %s\n", mn, mx, busy ? "on" : "off");
    }
    if (busy) return 0;
    *at = kind == 2u ? (mx > 0.0f ? mx : 0.0f) : mn < 1.0f ? mn : 1.0f;
    return kind;
}

/* A graphics PSO with the depth bounds test enabled.
 *
 * D3D12_GRAPHICS_PIPELINE_STATE_DESC has no field for the test: it lives in
 * D3D12_DEPTH_STENCIL_DESC1, which only the pipeline state stream of
 * ID3D12Device2::CreatePipelineState accepts. The stream is a packed sequence
 * of { subobject type, payload } records, each aligned to a pointer; the
 * union with a pointer gives a record that alignment and padding in C. Only
 * PSOs that need the test come through here, built from the same desc the
 * plain path uses, so every other PSO is created exactly as before. */
#define LD_PSS(T, name) \
    union { struct { D3D12_PIPELINE_STATE_SUBOBJECT_TYPE type; T v; } s; void* align; } name
typedef struct {
    LD_PSS(ID3D12RootSignature*,          root);
    LD_PSS(D3D12_SHADER_BYTECODE,         vs);
    LD_PSS(D3D12_SHADER_BYTECODE,         ps);
    LD_PSS(D3D12_SHADER_BYTECODE,         gs);
    LD_PSS(D3D12_BLEND_DESC,              blend);
    LD_PSS(UINT,                          sample_mask);
    LD_PSS(D3D12_RASTERIZER_DESC,         raster);
    LD_PSS(D3D12_DEPTH_STENCIL_DESC1,     depth);
    LD_PSS(D3D12_INPUT_LAYOUT_DESC,       layout);
    LD_PSS(D3D12_PRIMITIVE_TOPOLOGY_TYPE, topology);
    LD_PSS(struct D3D12_RT_FORMAT_ARRAY,  rt_formats);   /* no typedef in the C header */
    LD_PSS(DXGI_FORMAT,                   dsv_format);
    LD_PSS(DXGI_SAMPLE_DESC,              sample_desc);
} ld_pso_stream;
#undef LD_PSS

static HRESULT ld_create_pso_depth_bounds(
    const D3D12_GRAPHICS_PIPELINE_STATE_DESC* pd, ID3D12PipelineState** out)
{
    ld_pso_stream st;                /* zeroed for the padding; also runs on pool threads */
    memset(&st, 0, sizeof(st));
    st.root.s.type = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_ROOT_SIGNATURE;
    st.root.s.v = pd->pRootSignature;
    st.vs.s.type = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_VS;
    st.vs.s.v = pd->VS;
    st.ps.s.type = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PS;
    st.ps.s.v = pd->PS;
    st.gs.s.type = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_GS;
    st.gs.s.v = pd->GS;
    st.blend.s.type = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_BLEND;
    st.blend.s.v = pd->BlendState;
    st.sample_mask.s.type = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_MASK;
    st.sample_mask.s.v = pd->SampleMask;
    st.raster.s.type = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RASTERIZER;
    st.raster.s.v = pd->RasterizerState;
    st.depth.s.type = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL1;
    st.depth.s.v.DepthEnable      = pd->DepthStencilState.DepthEnable;
    st.depth.s.v.DepthWriteMask   = pd->DepthStencilState.DepthWriteMask;
    st.depth.s.v.DepthFunc        = pd->DepthStencilState.DepthFunc;
    st.depth.s.v.StencilEnable    = pd->DepthStencilState.StencilEnable;
    st.depth.s.v.StencilReadMask  = pd->DepthStencilState.StencilReadMask;
    st.depth.s.v.StencilWriteMask = pd->DepthStencilState.StencilWriteMask;
    st.depth.s.v.FrontFace        = pd->DepthStencilState.FrontFace;
    st.depth.s.v.BackFace         = pd->DepthStencilState.BackFace;
    st.depth.s.v.DepthBoundsTestEnable = TRUE;
    st.layout.s.type = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_INPUT_LAYOUT;
    st.layout.s.v = pd->InputLayout;
    st.topology.s.type = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PRIMITIVE_TOPOLOGY;
    st.topology.s.v = pd->PrimitiveTopologyType;
    st.rt_formats.s.type = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RENDER_TARGET_FORMATS;
    st.rt_formats.s.v.NumRenderTargets = pd->NumRenderTargets;
    for (u32 r = 0; r < 8; r++)
        st.rt_formats.s.v.RTFormats[r] = pd->RTVFormats[r];
    st.dsv_format.s.type = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL_FORMAT;
    st.dsv_format.s.v = pd->DSVFormat;
    st.sample_desc.s.type = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_DESC;
    st.sample_desc.s.v = pd->SampleDesc;
    D3D12_PIPELINE_STATE_STREAM_DESC sd;
    sd.SizeInBytes = sizeof(st);
    sd.pPipelineStateSubobjectStream = &st;
    return g.dev2->lpVtbl->CreatePipelineState(
        g.dev2, &sd, &IID_ID3D12PipelineState, (void**)out);
}

/* LD_DEPTH_BOUNDS (default on): NV4097 depth bounds test.
 *
 * Twisted Metal's deferred resolve draws full-screen passes with the depth
 * test off and tells geometry from sky with SET_DEPTH_BOUNDS_TEST_ENABLE and
 * MIN/MAX: the sun pass and the combine pass are bounded to the geometry, the
 * sky pass and a constant fill to the far plane. Without the test each pair
 * overwrote the other across the whole screen -- the sky over the buildings,
 * the constant over the accumulated light.
 *
 * Called once, after the device and the command list exist. */
static void ld_depth_bounds_init(void)
{
    /* The IIDs are spelled out here so the runtime library does not grow a
     * dependency on a dxguid.lib new enough to carry them. */
    static const GUID iid_device2 =
        { 0x30baa41e, 0xb15b, 0x475c, { 0xa0, 0xbb, 0x1a, 0xf5, 0xc5, 0xb6, 0x43, 0x28 } };
    static const GUID iid_list1 =
        { 0x553103fb, 0x1fe7, 0x4557, { 0xbb, 0x38, 0x94, 0x6d, 0x7d, 0x0e, 0x7c, 0xa7 } };
    const char* e = getenv("LD_DEPTH_BOUNDS");
    const int want = e ? atoi(e) != 0 : 1;
    int supported = 0;
    g.dev2 = NULL; g.list1 = NULL;
    if (want && !(e && atoi(e) == 2) && g.dev && g.list) {      /* 2 = as on a card without the test */
        D3D12_FEATURE_DATA_D3D12_OPTIONS2 o2;
        memset(&o2, 0, sizeof(o2));
        if (SUCCEEDED(g.dev->lpVtbl->CheckFeatureSupport(
                g.dev, D3D12_FEATURE_D3D12_OPTIONS2, &o2, sizeof(o2))))
            supported = o2.DepthBoundsTestSupported ? 1 : 0;
        if (supported) {
            g.dev->lpVtbl->QueryInterface(g.dev, &iid_device2, (void**)&g.dev2);
            g.list->lpVtbl->QueryInterface(g.list, &iid_list1, (void**)&g.list1);
        }
        if (!g.dev2 || !g.list1) {      /* all or nothing */
            if (g.dev2) g.dev2->lpVtbl->Release(g.dev2);
            if (g.list1) g.list1->lpVtbl->Release(g.list1);
            g.dev2 = NULL; g.list1 = NULL;
        }
    }
    s_db_plain = want && !g.list1;
    fprintf(stderr, "[depth-bounds] LD_DEPTH_BOUNDS=%d adapter support=%d -> depth "
                    "bounds test %s\n",
            want, supported,
            g.list1 ? "ON" : want ? "by the ordinary depth test"
                                  : "OFF (disabled)");
}

/* LD_X32_SURFACE (default on): an X32_FLOAT texture over an RGBA8 surface.
 *
 * Twisted Metal writes linear depth as a float packed into the four bytes of
 * an RGBA8 target (0:0xAB1400, 640x352) and the next pass reads that memory
 * as X32_FLOAT (0xFC) to build its half-resolution blur input. On the RSX
 * that is the same four bytes; here the bind found the RGBA8 surface and the
 * program received four UNORM channels where it expected one float, so the
 * half-resolution buffer, the bloom targets, and whatever the final
 * composite takes from them stayed black. The reinterpretation is done in
 * the fragment program: the unit is point sampled and the fetch is wrapped
 * in a helper that puts the bytes back together (guest order A,R,G,B = the
 * float's bytes, most significant first). No extra resource, no extra copy.
 *
 * Returns the surface such a unit reads, or -1. Used when the PSO is built
 * (the wrapping is baked into the HLSL and keyed) and again at bind time,
 * with the same answer. */
static int ld_x32_surface(const rsx_dsp_texture* t)
{
    static int on = -1;
    if (on < 0) {
        const char* e = getenv("LD_X32_SURFACE");
        on = e ? atoi(e) != 0 : 1;
        fprintf(stderr, "[x32] LD_X32_SURFACE=%d: X32_FLOAT textures over RGBA8 surfaces %s\n",
                on, on ? "reinterpreted as a float in the fragment program"
                       : "sampled as UNORM (legacy)");
    }
    if (!on || !t->enabled || (t->format & TEX_FMT_BASE_MASK) != RSX_TEX_FMT_X32_FLOAT ||
        t->dimension != 2 || t->cubemap)
        return -1;
    int best = -1;
    for (u32 i = 0; i < g.n_surfaces; i++) {
        const surface_t* s = &g.surfaces[i];
        if (!s->tex || s->location != t->location || s->offset != t->offset ||
            s->fmt != DXGI_FORMAT_R8G8B8A8_UNORM || s->w != t->width || s->h != t->height)
            continue;
        if (best < 0 || s->last_write_serial > g.surfaces[best].last_write_serial) best = (int)i;
    }
    return best;
}
static u32 ld_x32_units(void)
{
    u32 mask = 0;
    for (u32 u = 0; u < RSX_DSP_NUM_TEXTURES; u++) {
        rsx_dsp_texture t; rsx_dsp_get_texture(&g.rsx, u, &t);
        if (ld_x32_surface(&t) >= 0) mask |= 1u << u;
    }
    return mask;
}
/* Wrap every 2D fetch of the units in `mask` in _ld_x32(). Returns the number
 * of fetches wrapped, -1 when the buffer is too small. Same call-site walk as
 * rsx_fp_apply_unnorm_scale, which has already run: its scale sits inside the
 * call and stays there. */
static int ld_x32_apply(char* hlsl, u32 hlsl_size, u32 mask)
{
    static const char helper[] =
        "float4 _ld_x32(float4 v) {\n"
        "    uint4 b = (uint4)(saturate(v) * 255.0 + 0.5);\n"
        "    return (float4)asfloat((b.a << 24) | (b.r << 16) | (b.g << 8) | b.b);\n"
        "}\n";
    static const char open_text[] = "_ld_x32(";
    int patched = 0;
    for (u32 u = 0; u < 16; u++) {
        if (!((mask >> u) & 1u)) continue;
        char needles[2][40];
        snprintf(needles[0], sizeof needles[0], "rsx_tex[%u].Sample(rsx_samp[%u],", u, u);
        snprintf(needles[1], sizeof needles[1], "rsx_tex%u.Sample(rsx_samp[%u],", u, u);
        for (int nidx = 0; nidx < 2; nidx++) {
            for (;;) {
                char* at = strstr(hlsl, needles[nidx]);
                if (!at) break;
                char* open = strchr(at, '(');
                int depth = 0;
                char* q = open;
                for (; *q; q++) {
                    if (*q == '(') depth++;
                    else if (*q == ')') { depth--; if (!depth) break; }
                }
                if (*q != ')') return -1;
                const u32 used = (u32)strlen(hlsl);
                const u32 olen = (u32)sizeof(open_text) - 1u;
                if (used + olen + 2u > hlsl_size) return -1;
                /* close first (higher address), then open */
                memmove(q + 2, q + 1, used - (u32)(q + 1 - hlsl) + 1u);
                q[1] = ')';
                memmove(at + olen, at, used + 1u - (u32)(at - hlsl) + 1u);
                memcpy(at, open_text, olen);
                /* mark the site done so the scan moves on */
                memcpy(at + olen, "rsx_TEX", 7);
                patched++;
            }
        }
        for (char* q = hlsl; (q = strstr(q, "rsx_TEX")) != NULL; )
            memcpy(q, "rsx_tex", 7);
    }
    if (patched) {
        const u32 used = (u32)strlen(hlsl), hlen = (u32)sizeof(helper) - 1u;
        if (used + hlen + 1u > hlsl_size) return -1;
        memmove(hlsl + hlen, hlsl, used + 1u);
        memcpy(hlsl, helper, hlen);
    }
    return patched;
}

static u64 ld_hash_structural_render_state(
    const render_state_t* state, u64 hash)
{
#define LD_HASH_RENDER_FIELD(name) \
    hash = fnv1a(&state->name, sizeof(state->name), hash)
    /* Alpha payload is deliberately absent. Enable and compare mode still
     * select distinct shader/PSO behavior. Every other D3D12 render-state
     * field is listed explicitly so struct padding can never become identity. */
    LD_HASH_RENDER_FIELD(alpha_test_enable);
    LD_HASH_RENDER_FIELD(alpha_func);
    LD_HASH_RENDER_FIELD(blend_enable);
    LD_HASH_RENDER_FIELD(sf_rgb);
    LD_HASH_RENDER_FIELD(df_rgb);
    LD_HASH_RENDER_FIELD(sf_a);
    LD_HASH_RENDER_FIELD(df_a);
    LD_HASH_RENDER_FIELD(eq_rgb);
    LD_HASH_RENDER_FIELD(eq_a);
    LD_HASH_RENDER_FIELD(depth_test);
    LD_HASH_RENDER_FIELD(depth_write);
    LD_HASH_RENDER_FIELD(depth_func);
    LD_HASH_RENDER_FIELD(cull_enable);
    LD_HASH_RENDER_FIELD(cull_face);
    LD_HASH_RENDER_FIELD(front_face);
    LD_HASH_RENDER_FIELD(color_mask);
    LD_HASH_RENDER_FIELD(color_mask_mrt);
    LD_HASH_RENDER_FIELD(blend_mrt);
    LD_HASH_RENDER_FIELD(rt_fp16);
    LD_HASH_RENDER_FIELD(rt_count);
    LD_HASH_RENDER_FIELD(stencil_enable);
    LD_HASH_RENDER_FIELD(stencil_two_sided);
    LD_HASH_RENDER_FIELD(s_func);
    LD_HASH_RENDER_FIELD(s_func_mask);
    LD_HASH_RENDER_FIELD(s_write_mask);
    LD_HASH_RENDER_FIELD(s_fail);
    LD_HASH_RENDER_FIELD(s_zfail);
    LD_HASH_RENDER_FIELD(s_zpass);
    LD_HASH_RENDER_FIELD(bs_func);
    LD_HASH_RENDER_FIELD(bs_fail);
    LD_HASH_RENDER_FIELD(bs_zfail);
    LD_HASH_RENDER_FIELD(bs_zpass);
    /* Only when set, so every key without the test is what it was before. */
    if (state->slope_bias)
        LD_HASH_RENDER_FIELD(slope_bias);
    if (state->over)
        LD_HASH_RENDER_FIELD(over);
    if (state->depth_bounds)
        LD_HASH_RENDER_FIELD(depth_bounds);
    if (state->scale > 1u)
        LD_HASH_RENDER_FIELD(scale);
    if (state->topology) {   /* lines and points */
        LD_HASH_RENDER_FIELD(topology);
        LD_HASH_RENDER_FIELD(wide_size8);
        LD_HASH_RENDER_FIELD(wide_smooth);
        LD_HASH_RENDER_FIELD(wide_w);
        LD_HASH_RENDER_FIELD(wide_h);
    }
#undef LD_HASH_RENDER_FIELD
    return hash;
}

/*
 * PSO identity includes render state, but D3DCompile only consumes the final
 * generated shader text.  Keep those cache boundaries separate: one exact
 * HLSL program is compiled once and its bytecode is reused by every PSO state
 * variant that references it.  The source bytes are retained for collision-
 * safe equality; the 64-bit hash is only an index accelerator.
 */
static ID3DBlob* shader_blob_cache_find(
    shader_blob_cache_t* cache, const char* source, u32 source_length,
    u64 hash, int* post_boundary_hit, int* hash_seen)
{
    if (post_boundary_hit)
        *post_boundary_hit = 0;
    if (hash_seen)
        *hash_seen = 0;
    for (u32 i = 0; i < cache->count; i++) {
        shader_blob_t* entry = &cache->entries[i];
        if (entry->hash != hash)
            continue;
        if (hash_seen)
            *hash_seen = 1;
        if (
            entry->source_length != source_length ||
            memcmp(entry->source, source, source_length) != 0)
            continue;
        if (post_boundary_hit && i >= FORMER_MAX_SHADER_BLOBS)
            *post_boundary_hit = 1;
        entry->blob->lpVtbl->AddRef(entry->blob);
        return entry->blob;
    }
    return NULL;
}

typedef enum {
    SHADER_BLOB_INSERT_SKIPPED = 0,
    SHADER_BLOB_INSERTED,
    SHADER_BLOB_INSERT_FULL
} shader_blob_insert_result;

static shader_blob_insert_result shader_blob_cache_insert(
    shader_blob_cache_t* cache, const char* source, u32 source_length,
    u64 hash, ID3DBlob* blob)
{
    if (!blob)
        return SHADER_BLOB_INSERT_SKIPPED;
    if (cache->count >= MAX_SHADER_BLOBS)
        return SHADER_BLOB_INSERT_FULL;
    char* source_copy = (char*)malloc((size_t)source_length + 1u);
    if (!source_copy)
        return SHADER_BLOB_INSERT_SKIPPED;
    memcpy(source_copy, source, source_length);
    source_copy[source_length] = '\0';
    shader_blob_t* entry = &cache->entries[cache->count++];
    entry->hash = hash;
    entry->source_length = source_length;
    entry->source = source_copy;
    entry->blob = blob;
    blob->lpVtbl->AddRef(blob);
    cache->retained_source_bytes += source_length;
    cache->retained_blob_bytes += blob->lpVtbl->GetBufferSize(blob);
    return SHADER_BLOB_INSERTED;
}

static void shader_blob_cache_insert_accounted(
    shader_blob_cache_t* cache, const char* source, u32 source_length,
    u64 hash, ID3DBlob* blob, u32 stage, int hash_seen)
{
    const u32 count_before = cache->count;
    const shader_blob_insert_result result = shader_blob_cache_insert(
        cache, source, source_length, hash, blob);
#if defined(YZ_PERF_PROFILE)
    if (stage == 'V') {
        if (result == SHADER_BLOB_INSERTED) {
            g_ld_profile.total.vs_blob_inserts++;
            if (count_before >= FORMER_MAX_SHADER_BLOBS && !hash_seen)
                g_ld_profile.total.vs_post_boundary_distinct++;
        } else if (result == SHADER_BLOB_INSERT_FULL) {
            g_ld_profile.total.vs_blob_full_rejects++;
        }
    } else {
        if (result == SHADER_BLOB_INSERTED) {
            g_ld_profile.total.ps_blob_inserts++;
            if (count_before >= FORMER_MAX_SHADER_BLOBS && !hash_seen)
                g_ld_profile.total.ps_post_boundary_distinct++;
        } else if (result == SHADER_BLOB_INSERT_FULL) {
            g_ld_profile.total.ps_blob_full_rejects++;
        }
    }
#else
    (void)count_before;
    (void)result;
    (void)stage;
    (void)hash_seen;
#endif
}

static void shader_blob_cache_release(shader_blob_cache_t* cache)
{
    for (u32 i = 0; i < cache->count; i++) {
        shader_blob_t* entry = &cache->entries[i];
        if (entry->blob)
            entry->blob->lpVtbl->Release(entry->blob);
        free(entry->source);
    }
    memset(cache, 0, sizeof(*cache));
}

#if defined(YZ_PERF_PROFILE)
static void ld_profile_note_hlsl(
    const char* hlsl, u64 hashes[MAX_SHADER_BLOBS], u32* count, u64* unique)
{
    const size_t length = strlen(hlsl);
    const u64 hash = fnv1a(
        hlsl, (u32)length, 1469598103934665603ull);
    for (u32 i = 0; i < *count; i++)
        if (hashes[i] == hash)
            return;
    if (*count < MAX_SHADER_BLOBS)
        hashes[(*count)++] = hash;
    (*unique)++;
}

static int ld_profile_note_hash(
    u64 hash, u64 hashes[LD_VARIANT_SET_CAPACITY], u32* count)
{
    if (!hash)
        hash = 1;
    u32 slot = (u32)hash & (LD_VARIANT_SET_CAPACITY - 1u);
    for (u32 probe = 0; probe < LD_VARIANT_SET_CAPACITY; ++probe) {
        if (hashes[slot] == hash)
            return 0;
        if (hashes[slot] == 0) {
            hashes[slot] = hash;
            (*count)++;
            return 1;
        }
        slot = (slot + 1u) & (LD_VARIANT_SET_CAPACITY - 1u);
    }
    g_ld_profile.ps_variant_tracking_overflow++;
    return 0;
}

static void ld_profile_note_fp_variants(
    const u8* fp_uc, u32 fp_size, u32 fp_ctrl_key, u32 cube_mask,
    const render_state_t* state)
{
    const u64 seed = 1469598103934665603ull;
    u64 raw_constant = fnv1a(fp_uc, fp_size, seed);
    u64 raw_exact = raw_constant;
    u64 canonical = rsx_fp_structural_hash(fp_uc, fp_size, seed);
    if (!canonical)
        return;

    const u32 alpha_enable = state->alpha_test_enable ? 1u : 0u;
    const u32 alpha_func = alpha_enable ? state->alpha_func : 0u;
#define LD_HASH_FP_SOURCE_FIELD(value) do { \
    const u32 _field = (value); \
    raw_exact = fnv1a(&_field, sizeof(_field), raw_exact); \
    raw_constant = fnv1a( \
        &_field, sizeof(_field), raw_constant); \
    canonical = fnv1a(&_field, sizeof(_field), canonical); \
} while (0)
    LD_HASH_FP_SOURCE_FIELD(fp_ctrl_key);
    LD_HASH_FP_SOURCE_FIELD(cube_mask);
    LD_HASH_FP_SOURCE_FIELD(alpha_enable);
    LD_HASH_FP_SOURCE_FIELD(alpha_func);
#undef LD_HASH_FP_SOURCE_FIELD

    float alpha_ref = 0.0f;
    if (alpha_enable && alpha_func != 0x0207u) {
        alpha_ref = rsx_fp_alpha_ref(
            state->alpha_ref_raw, state->alpha_ref_format);
        raw_exact = fnv1a(
            &alpha_ref, sizeof(alpha_ref), raw_exact);
    }

    const int new_raw_constant = ld_profile_note_hash(
        raw_constant, g_ld_profile.ps_raw_constant_hashes,
        &g_ld_profile.n_ps_raw_constant_hashes);
    const int new_raw_exact = ld_profile_note_hash(
        raw_exact, g_ld_profile.ps_raw_exact_hashes,
        &g_ld_profile.n_ps_raw_exact_hashes);
    if (new_raw_constant || new_raw_exact) {
        u64 literal = rsx_fp_literal_source_hash(
            fp_uc, fp_size, seed);
        literal = fnv1a(
            &fp_ctrl_key, sizeof(fp_ctrl_key), literal);
        literal = fnv1a(
            &cube_mask, sizeof(cube_mask), literal);
        literal = fnv1a(
            &alpha_enable, sizeof(alpha_enable), literal);
        literal = fnv1a(
            &alpha_func, sizeof(alpha_func), literal);
        if (new_raw_constant)
            ld_profile_note_hash(
                literal,
                g_ld_profile.ps_constant_specialized_hashes,
                &g_ld_profile.n_ps_constant_specialized_hashes);
        if (new_raw_exact) {
            u64 exact_source = literal;
            if (alpha_enable && alpha_func != 0x0207u) {
                char alpha_literal[64];
                const int length = snprintf(
                    alpha_literal, sizeof(alpha_literal), "%.9g",
                    (double)alpha_ref);
                if (length > 0 &&
                    (u32)length < sizeof(alpha_literal))
                    exact_source = fnv1a(
                        alpha_literal, (u32)length, exact_source);
            }
            ld_profile_note_hash(
                exact_source, g_ld_profile.ps_exact_source_hashes,
                &g_ld_profile.n_ps_exact_source_hashes);
        }
    }
    ld_profile_note_hash(
        canonical, g_ld_profile.ps_canonical_hashes,
        &g_ld_profile.n_ps_canonical_hashes);
}
#endif

/* LD_ASYNC_PS (default 1; 0 = compile and create in the draw, as before).
 *
 * A pixel shader never seen on this machine takes D3DCompile 50-130 ms, and
 * the driver then takes about as long again to turn the bytecode into a
 * pipeline; the draw waited for both. A Twisted Metal match met 30-50 of
 * them, each a visible hitch. Both steps now run on a pool thread, and draws
 * with that pipeline are dropped until it is ready (a few frames, once ever:
 * the bytecode goes to our disk cache, the pipeline to the driver's). Only
 * draws repeated every frame qualify: depth-tested ones into a full-size
 * target (scene geometry), and blended ones into a screen-shaped target
 * (lights, effects, HUD). A pass that may run once (a texture built at load,
 * square) or replaces the picture (an unblended composite) still waits.
 *
 * A pipeline the driver already knows is ready in well under a millisecond,
 * so the draw waits briefly for it (LD_ASYNC_WAIT_MS a frame in all) and
 * nothing is dropped then. */
typedef struct {
    volatile LONG state;      /* 0 free, 1 working, 2 done */
    u64 key, hash, vs_hash;
    char *source, *vs_source;
    u32 length, vs_length;
    int compiled, vs_compiled;   /* came from D3DCompile here: hand it to the blob cache */
    ID3DBlob *vs, *ps;
    render_state_t rs;
    D3D12_INPUT_ELEMENT_DESC il[16];
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pd;   /* pd.PS is filled by the worker */
    ID3D12PipelineState* pso; /* NULL when done = failed (reported by the worker) */
    HANDLE done;
} ld_async_ps;
#define LD_ASYNC_PS_MAX 512   /* a match start asks for over 100 at once */
#define LD_ASYNC_WAIT_MS 6
static ld_async_ps s_async_ps[LD_ASYNC_PS_MAX];

static int ld_async_ps_on(void)
{
    static int on = -1;
    if (on < 0) { const char* e = getenv("LD_ASYNC_PS"); on = e ? atoi(e) != 0 : 1; }
    return on;
}

static double ld_ms_since(LONGLONG t0)
{
    LARGE_INTEGER t, f;
    QueryPerformanceCounter(&t); QueryPerformanceFrequency(&f);
    return (double)(t.QuadPart - t0) * 1000.0 / (double)f.QuadPart;
}

/* The driver's half of a pipeline; any thread. */
static ID3D12PipelineState* ld_create_pso(
    const D3D12_GRAPHICS_PIPELINE_STATE_DESC* pd, const render_state_t* rs,
    const char* where)
{
    static u32 create_fail_logs = 0, slow_logs = 0;
    ID3D12PipelineState* pso = NULL;
    LARGE_INTEGER t0; QueryPerformanceCounter(&t0);
    HRESULT hr = E_FAIL;
    D3D12_GRAPHICS_PIPELINE_STATE_DESC plain;
    if (rs->depth_bounds >= 2u) {                /* ld_db_plain */
        plain = *pd; pd = &plain;
        plain.DepthStencilState.DepthEnable = TRUE;
        plain.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
        plain.DepthStencilState.DepthFunc = rs->depth_bounds == 2u ? D3D12_COMPARISON_FUNC_GREATER_EQUAL : D3D12_COMPARISON_FUNC_LESS_EQUAL;
        plain.DepthStencilState.FrontFace.StencilDepthFailOp = plain.DepthStencilState.BackFace.StencilDepthFailOp = D3D12_STENCIL_OP_KEEP;
    }
    if (rs->depth_bounds == 1u && g.dev2) {
        hr = ld_create_pso_depth_bounds(pd, &pso);
        static u32 stream_logs = 0;
        if (PS3_LOG_FIRST(stream_logs, 4))
            fprintf(stderr, "[depth-bounds] PSO with depth bounds test: hr=0x%08lX%s\n",
                    (unsigned long)hr,
                    FAILED(hr) ? " (falling back to a PSO without the test)" : "");
        if (FAILED(hr)) pso = NULL;
    }
    /* Also the fallback when the stream is refused: the draw then runs
     * unbounded, as every such draw did before the test existed. */
    if (FAILED(hr))
        hr = g.dev->lpVtbl->CreateGraphicsPipelineState(
            g.dev, pd, &IID_ID3D12PipelineState, (void**)&pso);
    const double ms = ld_ms_since(t0.QuadPart);
    if (ms > 8.0 && PS3_LOG_FIRST(slow_logs, 200))
        fprintf(stderr, "[pso-slow] frame %u: the driver took %.1f ms for a pipeline (%s)\n",
                g_ld_frames, ms, where);
    if (FAILED(hr)) {
        const HRESULT removed = g.dev->lpVtbl->GetDeviceRemovedReason(g.dev);
        if (PS3_LOG_FIRST(create_fail_logs, 32))
            fprintf(stderr,
                    "[pso-fail] create hr=0x%08lX removed=0x%08lX "
                    "depth{test=%u write=%u func=%u} blend=%u "
                    "cull{enable=%u face=%u}\n",
                    (unsigned long)hr, (unsigned long)removed,
                    rs->depth_test, rs->depth_write, rs->depth_func,
                    rs->blend_enable, rs->cull_enable, rs->cull_face);
        if (removed != S_OK)
            ld_dump_dred("CreateGraphicsPipelineState", hr);
        return NULL;
    }
    return pso;
}

static ID3DBlob* ld_async_compile(u32 stage, const char* source, u32 length, u64 hash)
{
    ID3DBlob *blob = NULL, *err = NULL;
    if (FAILED(D3DCompile(source, length, stage == 'V' ? "xvs" : "xps", NULL, NULL, "main",
                          stage == 'V' ? "vs_5_0" : "ps_5_0", 0, 0, &blob, &err))) {
        static u32 n;
        if (PS3_LOG_FIRST(n, 32))
            fprintf(stderr, "[pso-fail] %s compile: %.768s\n", stage == 'V' ? "vertex" : "pixel",
                    err ? (const char*)err->lpVtbl->GetBufferPointer(err)
                        : "no compiler diagnostic");
        blob = NULL;
    }
    if (err) err->lpVtbl->Release(err);
    if (blob) shader_disk_cache_store(stage, source, length, hash, blob);
    return blob;
}

/* A compile the draw had to wait for: name what kept it out of the pool. */
static void ld_note_sync_compile(const char* stage, LONGLONG t0, const render_state_t* rs)
{
    static u32 n;
    if (!PS3_LOG_FIRST(n, 300)) return;
    rsx_dsp_surface sf;
    rsx_dsp_get_surface(&g.rsx, &sf);
    fprintf(stderr, "[pso-slow] frame %u: %s compiled in the draw, %.1f ms "
                    "(target %ux%u rt=%u fp16=%u, depth test %u, blend %u)\n",
            g_ld_frames, stage, ld_ms_since(t0), sf.clip_w, sf.clip_h, rs->rt_count,
            rs->rt_fp16, rs->depth_test, rs->blend_enable);
}

static DWORD WINAPI ld_async_ps_work(LPVOID arg)
{
    ld_async_ps* job = (ld_async_ps*)arg;
    /* Below the game's threads: over 100 of these can run at a match start. */
    const int prio = GetThreadPriority(GetCurrentThread());
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    if (!job->vs && (job->vs = ld_async_compile('V', job->vs_source, job->vs_length, job->vs_hash)) != NULL)
        job->vs_compiled = 1;
    if (!job->ps && (job->ps = ld_async_compile('P', job->source, job->length, job->hash)) != NULL)
        job->compiled = 1;
    job->pso = NULL;
    if (job->vs && job->ps) {
        job->pd.VS.pShaderBytecode = job->vs->lpVtbl->GetBufferPointer(job->vs);
        job->pd.VS.BytecodeLength = job->vs->lpVtbl->GetBufferSize(job->vs);
        job->pd.PS.pShaderBytecode = job->ps->lpVtbl->GetBufferPointer(job->ps);
        job->pd.PS.BytecodeLength = job->ps->lpVtbl->GetBufferSize(job->ps);
        job->pso = ld_create_pso(&job->pd, &job->rs, "background");
    }
    InterlockedExchange(&job->state, 2);
    SetEvent(job->done);
    SetThreadPriority(GetCurrentThread(), prio);
    return 0;
}

/* 0 = no job for this key, 1 = still working, 2 = finished: *pso is the
 * result (NULL = it cannot be built). wait_ms: how long to wait for it. */
static int ld_async_ps_take(u64 key, DWORD wait_ms, ID3D12PipelineState** pso)
{
    for (u32 i = 0; i < LD_ASYNC_PS_MAX; i++) {
        ld_async_ps* job = &s_async_ps[i];
        LONG state = InterlockedCompareExchange(&job->state, 0, 0);
        if (!state || job->key != key) continue;
        if (state == 1 && wait_ms) {
            WaitForSingleObject(job->done, wait_ms);
            state = InterlockedCompareExchange(&job->state, 0, 0);
        }
        if (state == 1) return 1;
        for (int v = 0; v < 2; v++) {
            shader_blob_cache_t* cache = v ? &g.vs_blobs : &g.ps_blobs;
            const char* src = v ? job->vs_source : job->source;
            const u32 len = v ? job->vs_length : job->length;
            const u64 hash = v ? job->vs_hash : job->hash;
            if (!(v ? job->vs_compiled : job->compiled)) continue;
            ID3DBlob* have = shader_blob_cache_find(cache, src, len, hash, NULL, NULL);
            if (have) have->lpVtbl->Release(have);
            else shader_blob_cache_insert(cache, src, len, hash, v ? job->vs : job->ps);
        }
        *pso = job->pso;
        if (job->ps) job->ps->lpVtbl->Release(job->ps);
        if (job->vs) job->vs->lpVtbl->Release(job->vs);
        free(job->source); free(job->vs_source);
        job->source = job->vs_source = NULL; job->ps = job->vs = NULL; job->pso = NULL;
        InterlockedExchange(&job->state, 0);
        return 2;
    }
    return 0;
}

/* A free slot with its own copy of the sources, or NULL. */
static ld_async_ps* ld_async_ps_slot(u64 key, const char* source, u32 length, u64 hash,
                                     const char* vs_source, u32 vs_length, u64 vs_hash)
{
    for (u32 i = 0; i < LD_ASYNC_PS_MAX; i++) {
        ld_async_ps* job = &s_async_ps[i];
        if (InterlockedCompareExchange(&job->state, 0, 0)) continue;
        if (!job->done && !(job->done = CreateEventA(NULL, TRUE, FALSE, NULL))) return NULL;
        ResetEvent(job->done);
        job->source = (char*)malloc((size_t)length + 1u);
        job->vs_source = (char*)malloc((size_t)vs_length + 1u);
        if (!job->source || !job->vs_source) {
            free(job->source); free(job->vs_source);
            job->source = job->vs_source = NULL;
            return NULL;
        }
        memcpy(job->source, source, (size_t)length + 1u);
        memcpy(job->vs_source, vs_source, (size_t)vs_length + 1u);
        job->key = key; job->hash = hash; job->length = length; job->compiled = 0;
        job->vs_hash = vs_hash; job->vs_length = vs_length; job->vs_compiled = 0;
        return job;
    }
    return NULL;
}

/* The device is about to go away: let the workers finish. */
static void ld_async_ps_drain(void)
{
    for (u32 i = 0; i < LD_ASYNC_PS_MAX; i++)
        if (InterlockedCompareExchange(&s_async_ps[i].state, 0, 0) == 1)
            WaitForSingleObject(s_async_ps[i].done, 2000);
}

static u32 vp_txl_unit_mask(const u8* ucode, u32 instrs)
{
    u32 mask = 0;
    for (u32 i = 0; i < instrs; i++) {
        const u8* p = ucode + i * 16;
        const u32 d1 = (u32)p[4] | ((u32)p[5] << 8) |
                       ((u32)p[6] << 16) | ((u32)p[7] << 24);
        if (((d1 >> 22) & 0x1Fu) != 0x19u) continue;
        const u32 d2 = (u32)p[8] | ((u32)p[9] << 8) |
                       ((u32)p[10] << 16) | ((u32)p[11] << 24);
        mask |= 1u << ((d2 >> 8) & 3u);
    }
    return mask;
}

/* D3D12 draws every line and point one pixel wide; the RSX has a size for
 * both. A geometry shader makes each a quad. Its vertex layout is the vertex
 * shader's own VSOutput, cut out of the source. NULL = one pixel is right (or
 * the shader failed: the thin line is still drawn). LD_WIDE_LINES=0: off. */
static ID3DBlob* ld_wide_gs(const char* vs_hlsl, const render_state_t* rs)
{
    static struct { u64 hash; ID3DBlob* blob; } have[64];
    static u32 n_have;
    static int on = -1;
    if (on < 0) { const char* e = getenv("LD_WIDE_LINES"); on = !(e && *e == '0'); }
    if (!on || rs->wide_size8 <= 8u) return NULL;
    const char* begin = strstr(vs_hlsl, "struct VSOutput {");
    const char* end = begin ? strstr(begin, "};") : NULL;
    if (!end) return NULL;
    static const char line_body[] =
        /* Cut the part behind the eye off first: its x/w is mirrored. */
        "[maxvertexcount(4)] void main(line VSOutput v[2], inout TriangleStream<VSOutput> o) {\n"
        "  float4 a = v[0].pos, b = v[1].pos; const float e = 1e-4;\n"
        "  if (a.w < e && b.w < e) return;\n"
        "  if (a.w < e) a = lerp(a, b, (e - a.w) / (b.w - a.w));\n"
        "  else if (b.w < e) b = lerp(b, a, (e - b.w) / (a.w - b.w));\n"
        "  float2 d = (b.xy / b.w - a.xy / a.w) * VP * 0.5;\n"
        "  float l = length(d); if (!(l > 0.0)) return;\n"
        /* An aliased line is widened along its minor axis, a smooth one across. */
        "  float2 n = SMOOTH ? float2(-d.y, d.x) / l : abs(d.x) >= abs(d.y) ? float2(0, 1) : float2(1, 0);\n"
        "  n *= SIZE / VP; VSOutput q;\n"
        "  q = v[0]; q.pos = a + float4(n * a.w, 0, 0); o.Append(q); q.pos = a - float4(n * a.w, 0, 0); o.Append(q);\n"
        "  q = v[1]; q.pos = b + float4(n * b.w, 0, 0); o.Append(q); q.pos = b - float4(n * b.w, 0, 0); o.Append(q);\n"
        "}\n";
    static const char point_body[] =
        "[maxvertexcount(4)] void main(point VSOutput v[1], inout TriangleStream<VSOutput> o) {\n"
        "  float4 c = v[0].pos; if (!(c.w > 0.0)) return;\n"
        "  float2 h = SIZE / VP * c.w; VSOutput q = v[0];\n"
        "  q.pos = c + float4(-h.x, h.y, 0, 0); o.Append(q); q.pos = c + float4(h.x, h.y, 0, 0); o.Append(q);\n"
        "  q.pos = c + float4(-h.x, -h.y, 0, 0); o.Append(q); q.pos = c + float4(h.x, -h.y, 0, 0); o.Append(q);\n"
        "}\n";
    char src[4096];
    const int len = snprintf(src, sizeof src,
        "%.*s};\n#define SIZE (%u.0/8.0)\n#define SMOOTH %s\n#define VP float2(%u.0, %u.0)\n%s",
        (int)(end - begin), begin, rs->wide_size8, rs->wide_smooth ? "true" : "false",
        rs->wide_w, rs->wide_h, rs->topology == 1u ? line_body : point_body);
    if (len <= 0 || len >= (int)sizeof src) return NULL;
    const u64 hash = fnv1a(src, (size_t)len, 1469598103934665603ull);
    for (u32 i = 0; i < n_have; i++) if (have[i].hash == hash) return have[i].blob;
    if (n_have == 64u) return NULL;
    ID3DBlob *blob = shader_disk_cache_load('G', src, (u32)len, hash), *err = NULL;
    if (!blob) {
        if (SUCCEEDED(D3DCompile(src, (size_t)len, "xgs", NULL, NULL, "main", "gs_5_0", 0, 0, &blob, &err)))
            shader_disk_cache_store('G', src, (u32)len, hash, blob);
        else {
            blob = NULL;
            fprintf(stderr, "[pso-fail] geometry compile: %.768s\n",
                    err ? (const char*)err->lpVtbl->GetBufferPointer(err) : "no compiler diagnostic");
        }
        if (err) err->lpVtbl->Release(err);
    }
    fprintf(stderr, "[wide] %s %.3g px on %ux%u: %s\n", rs->topology == 1u ? "lines" : "points",
            rs->wide_size8 / 8.0, rs->wide_w, rs->wide_h, blob ? "ready" : "failed, drawn thin");
    have[n_have].hash = hash; have[n_have++].blob = blob;
    return blob;
}

#include "rsx_recipes.h"   /* what a pipeline is made of, for the preparation ahead of play */
#include "rsx_ready.h"     /* those of earlier sessions, made while the menus run */

static ID3D12PipelineState* build_pso(
    const char* vs_hlsl, const char* ps_hlsl, const render_state_t* rs,
    const rsx_vertex_layout_plan* masked_layout, int packed_offsets,
    u64 key, int* async)   /* *async in: may go to a pool thread; out: 1 fast, 2 slow job started */
{
    ID3DBlob *vs = NULL, *ps = NULL, *err = NULL;
    static u32 compile_fail_logs = 0;
    ld_async_ps* job = NULL;
    const int allow_async = *async;
    *async = 0;
    const u32 vs_length = (u32)strlen(vs_hlsl);
    const u32 ps_length = (u32)strlen(ps_hlsl);
    const u64 vs_hash = fnv1a(
        vs_hlsl, vs_length, 1469598103934665603ull);
    const u64 ps_hash = fnv1a(
        ps_hlsl, ps_length, 1469598103934665603ull);
#if defined(YZ_PERF_PROFILE)
    ld_profile_note_hlsl(
        vs_hlsl, g_ld_profile.vs_hashes, &g_ld_profile.n_vs_hashes,
        &g_ld_profile.total.vs_unique);
    ld_profile_note_hlsl(
        ps_hlsl, g_ld_profile.ps_hashes, &g_ld_profile.n_ps_hashes,
        &g_ld_profile.total.ps_unique);
    g_ld_profile.total.vs_blob_lookups++;
    const LONGLONG vs_lookup_begin = ld_profile_qpc();
#endif
    int vs_post_boundary_hit = 0;
    int vs_hash_seen = 0;
    vs = shader_blob_cache_find(
        &g.vs_blobs, vs_hlsl, vs_length, vs_hash,
        &vs_post_boundary_hit, &vs_hash_seen);
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.vs_blob_lookup_qpc +=
        (u64)(ld_profile_qpc() - vs_lookup_begin);
#endif
    HRESULT vs_hr = S_OK;
    if (vs) {
#if defined(YZ_PERF_PROFILE)
        g_ld_profile.total.vs_blob_hits++;
        if (vs_post_boundary_hit)
            g_ld_profile.total.vs_post_boundary_repeats++;
#endif
    } else {
#if defined(YZ_PERF_PROFILE)
        g_ld_profile.total.vs_blob_misses++;
#endif
        vs = shader_disk_cache_load('V', vs_hlsl, vs_length, vs_hash);
        if (vs) {
            shader_blob_cache_insert_accounted(
                &g.vs_blobs, vs_hlsl, vs_length, vs_hash, vs,
                'V', vs_hash_seen);
        } else if (allow_async &&
                   (job = ld_async_ps_slot(key, ps_hlsl, ps_length, ps_hash,
                                           vs_hlsl, vs_length, vs_hash)) != NULL) {
            /* compiled by the worker */
        } else {
            LARGE_INTEGER t0; QueryPerformanceCounter(&t0);
#if defined(YZ_PERF_PROFILE)
            g_ld_profile.total.vs_compile_calls++;
            const LONGLONG compile_begin = ld_profile_qpc();
#endif
            vs_hr = D3DCompile(
                vs_hlsl, vs_length, "xvs", NULL, NULL, "main",
                "vs_5_0", 0, 0, &vs, &err);
            ld_note_sync_compile("vertex shader", t0.QuadPart, rs);
#if defined(YZ_PERF_PROFILE)
            g_ld_profile.total.vs_compile_qpc +=
                (u64)(ld_profile_qpc() - compile_begin);
#endif
            if (SUCCEEDED(vs_hr)) {
                shader_disk_cache_store(
                    'V', vs_hlsl, vs_length, vs_hash, vs);
                shader_blob_cache_insert_accounted(
                    &g.vs_blobs, vs_hlsl, vs_length, vs_hash, vs,
                    'V', vs_hash_seen);
            }
        }
    }
    if (FAILED(vs_hr)) {
        if (PS3_LOG_FIRST(compile_fail_logs, 32)) {
            const char* msg = err ? (const char*)err->lpVtbl->GetBufferPointer(err)
                                  : "no compiler diagnostic";
            fprintf(stderr, "[pso-fail] vertex compile: %.768s\n", msg);
        }
        if (err) err->lpVtbl->Release(err); return NULL;
    }
    if (err) {
        err->lpVtbl->Release(err);
        err = NULL;
    }
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.ps_blob_lookups++;
    const LONGLONG ps_lookup_begin = ld_profile_qpc();
#endif
    int ps_post_boundary_hit = 0;
    int ps_hash_seen = 0;
    ps = shader_blob_cache_find(
        &g.ps_blobs, ps_hlsl, ps_length, ps_hash,
        &ps_post_boundary_hit, &ps_hash_seen);
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.ps_blob_lookup_qpc +=
        (u64)(ld_profile_qpc() - ps_lookup_begin);
#endif
    HRESULT ps_hr = S_OK;
    if (ps) {
#if defined(YZ_PERF_PROFILE)
        g_ld_profile.total.ps_blob_hits++;
        if (ps_post_boundary_hit)
            g_ld_profile.total.ps_post_boundary_repeats++;
#endif
    } else {
#if defined(YZ_PERF_PROFILE)
        g_ld_profile.total.ps_blob_misses++;
#endif
        ps = shader_disk_cache_load('P', ps_hlsl, ps_length, ps_hash);
        if (ps) {
            shader_blob_cache_insert_accounted(
                &g.ps_blobs, ps_hlsl, ps_length, ps_hash, ps,
                'P', ps_hash_seen);
        } else if (job || (allow_async &&
                   (job = ld_async_ps_slot(key, ps_hlsl, ps_length, ps_hash,
                                           vs_hlsl, vs_length, vs_hash)) != NULL)) {
            /* compiled by the worker */
        } else {
            LARGE_INTEGER t0; QueryPerformanceCounter(&t0);
#if defined(YZ_PERF_PROFILE)
            g_ld_profile.total.ps_compile_calls++;
            const LONGLONG compile_begin = ld_profile_qpc();
#endif
            ps_hr = D3DCompile(
                ps_hlsl, ps_length, "xps", NULL, NULL, "main",
                "ps_5_0", 0, 0, &ps, &err);
            ld_note_sync_compile("pixel shader", t0.QuadPart, rs);
#if defined(YZ_PERF_PROFILE)
            g_ld_profile.total.ps_compile_qpc +=
                (u64)(ld_profile_qpc() - compile_begin);
#endif
            if (SUCCEEDED(ps_hr)) {
                shader_disk_cache_store(
                    'P', ps_hlsl, ps_length, ps_hash, ps);
                shader_blob_cache_insert_accounted(
                    &g.ps_blobs, ps_hlsl, ps_length, ps_hash, ps,
                    'P', ps_hash_seen);
            }
        }
    }
    if (FAILED(ps_hr)) {
        if (PS3_LOG_FIRST(compile_fail_logs, 32)) {
            const char* msg = err ? (const char*)err->lpVtbl->GetBufferPointer(err)
                                  : "no compiler diagnostic";
            fprintf(stderr, "[pso-fail] pixel compile: %.768s\n", msg);
        }
        if (err) err->lpVtbl->Release(err);
        vs->lpVtbl->Release(vs); return NULL;
    }
    if (err) {
        err->lpVtbl->Release(err);
        err = NULL;
    }
    if (allow_async && !job)
        job = ld_async_ps_slot(key, ps_hlsl, ps_length, ps_hash, vs_hlsl, vs_length, vs_hash);
    D3D12_INPUT_ELEMENT_DESC il_local[16];
    D3D12_INPUT_ELEMENT_DESC* il = job ? job->il : il_local;
    const u32 input_count =
        masked_layout ? masked_layout->count : RSX_DSP_NUM_VERTEX_ATTR;
    for (u32 slot = 0; slot < input_count; slot++) {
        const u32 attr =
            masked_layout ? masked_layout->attrs[slot] : slot;
        D3D12_INPUT_ELEMENT_DESC e = {
            "ATTR", attr, DXGI_FORMAT_R32G32B32A32_FLOAT, 0,
            masked_layout && !packed_offsets ? attr * 16u : slot * 16u,
            D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0
        };
        il[slot] = e;
    }
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pd = {0};
    pd.pRootSignature = g.rootsig_x;
    if (vs) {
        pd.VS.pShaderBytecode = vs->lpVtbl->GetBufferPointer(vs);
        pd.VS.BytecodeLength = vs->lpVtbl->GetBufferSize(vs);
    }
    if (ps) {
        pd.PS.pShaderBytecode = ps->lpVtbl->GetBufferPointer(ps);
        pd.PS.BytecodeLength = ps->lpVtbl->GetBufferSize(ps);
    }
    pd.InputLayout.pInputElementDescs = input_count ? il : NULL;
    pd.InputLayout.NumElements = input_count;
    apply_render_state(&pd, rs);
    pd.SampleMask = 0xFFFFFFFFu;
    pd.PrimitiveTopologyType =
        rs->topology == 1u ? D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE :
        rs->topology == 2u ? D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT :
                             D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    if (rs->topology) {
        pd.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        ID3DBlob* gs = ld_wide_gs(vs_hlsl, rs);   /* kept for the whole run */
        if (gs) {
            pd.GS.pShaderBytecode = gs->lpVtbl->GetBufferPointer(gs);
            pd.GS.BytecodeLength = gs->lpVtbl->GetBufferSize(gs);
        }
    }
    pd.NumRenderTargets = rs->rt_count ? rs->rt_count : 1;
    for (u32 r = 0; r < pd.NumRenderTargets; r++)
        pd.RTVFormats[r] = rs->rt_fp16 ? DXGI_FORMAT_R16G16B16A16_FLOAT
                                       : DXGI_FORMAT_R8G8B8A8_UNORM;
    pd.SampleDesc.Count = 1;
    ld_recipe_note(&pd, rs);
    ld_ready_note(key, vs_hash, vs_length, ps_hash, ps_length, &pd, rs);
    if (job) {
        *async = vs && ps ? 1 : 2;
        job->vs = vs; job->ps = ps; job->rs = *rs; job->pd = pd; job->pso = NULL;
        InterlockedExchange(&job->state, 1);
        if (!QueueUserWorkItem(ld_async_ps_work, job, WT_EXECUTELONGFUNCTION))
            ld_async_ps_work(job);
        if (*async == 2) {
            static u32 n; n++;
            if (n <= 4u || (n & (n - 1u)) == 0)
                fprintf(stderr, "[async-ps] frame %u: %u pixel shaders sent to a background compile\n",
                        g_ld_frames, n); }
        return NULL;
    }
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.create_pso_calls++;
    const LONGLONG create_begin = ld_profile_qpc();
#endif
    ld_scope create_scope = ld_scope_begin(LD_T_CREATE);
    ID3D12PipelineState* pso = ld_create_pso(&pd, rs, "in the draw");
    ld_scope_end(&create_scope);
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.create_pso_qpc +=
        (u64)(ld_profile_qpc() - create_begin);
#endif
    vs->lpVtbl->Release(vs); ps->lpVtbl->Release(ps);
    return pso;
}

static int ld_current_vertex_layout(rsx_vertex_layout_plan* layout)
{
    const u32 start = rsx_dsp_vp_start(&g.rsx);
    if (start >= RSX_DSP_VP_INSTR) {
        ld_layout_plan_get(0xFFFFu, layout);
        return 0;
    }
    const u8* vp_uc = (const u8*)(g.rsx.vp + start * 4);
    const u32 vp_instrs = rsx_vp_program_size_instrs(
        vp_uc, (RSX_DSP_VP_INSTR - start) * 16);
    rsx_vp_input_analysis analysis = {0xFFFFu, 0};
    if (!vp_instrs ||
        rsx_vp_analyze_inputs(
            vp_uc, vp_instrs * 16, &analysis) != (int)vp_instrs ||
        !analysis.exact)
        analysis.input_mask = 0xFFFFu;
    ld_layout_plan_get(analysis.input_mask, layout);
    return vp_instrs != 0;
}

/* LD_PSO_DBG=1: name the first bail-out of each kind in get_pso(). Every exit
 * there returns NULL silently and the caller only counts drop{pso=N}, so a
 * title whose draws ALL die in this function has no way to say which gate
 * rejected them. One line per distinct reason, so a stuck title prints a
 * handful of lines rather than one per draw. */
static void ld_pso_bail(int* said, const char* reason)
{
    static int dbg = -1;
    if (dbg < 0) dbg = getenv("LD_PSO_DBG") ? 1 : 0;
    if (!dbg || *said) return;
    *said = 1;
    fprintf(stderr, "[pso-bail] %s\n", reason);
    fflush(stderr);
}
/* g.psos by key: slot -> index + 1, open addressing. Entries are never removed. */
#define LD_PSO_SLOTS (MAX_PSOS * 2u)
static u32 s_pso_slot[LD_PSO_SLOTS];
static u32 ld_pso_slot_of(u64 key) { return (u32)((key ^ (key >> 29)) & (LD_PSO_SLOTS - 1u)); }
static int ld_pso_find(u64 key)
{
    for (u32 at = ld_pso_slot_of(key); s_pso_slot[at]; at = (at + 1u) & (LD_PSO_SLOTS - 1u))
        if (g.psos[s_pso_slot[at] - 1u].key == key) return (int)s_pso_slot[at] - 1;
    return -1;
}
/* The caller has checked that there is room. */
static void ld_pso_add(u64 key, ID3D12PipelineState* pso)
{
    u32 at = ld_pso_slot_of(key);
    while (s_pso_slot[at]) at = (at + 1u) & (LD_PSO_SLOTS - 1u);
    g.psos[g.n_psos].key = key;
    g.psos[g.n_psos].pso = pso;
    s_pso_slot[at] = ++g.n_psos;
    if ((g.n_psos & 1023u) == 0)
        fprintf(stderr, "[pso-cache] frame %u: %u of %u pipelines%s\n", g_ld_frames, g.n_psos, MAX_PSOS,
                g.n_psos == MAX_PSOS ? " -- FULL, new draws are dropped from here on" : "");
}
#define LD_PSO_BAIL(reason) \
    do { static int _said_ = 0; ld_pso_bail(&_said_, (reason)); } while (0)

#include "rsx_live_memo.h"

static ID3D12PipelineState* get_pso_full(
    const rsx_vertex_layout_plan* masked_layout, int packed_payload)
{
    LD_SCOPE(LD_T_PSO);
    memset(&g_ld_current_pso, 0, sizeof(g_ld_current_pso));
    const u32 start = rsx_dsp_vp_start(&g.rsx);
    if (start >= RSX_DSP_VP_INSTR) { LD_PSO_BAIL("no vertex program uploaded (vp start out of range)"); return NULL; }
    const u8* vp_uc = (const u8*)(g.rsx.vp + start * 4);
    const u32 vp_instrs = rsx_vp_program_size_instrs(vp_uc, (RSX_DSP_VP_INSTR - start) * 16);
    if (!vp_instrs) { LD_PSO_BAIL("vertex program has zero instructions"); return NULL; }

    u32 fp_loc = 0;
    const u32 fp_off = rsx_dsp_fragment_program(&g.rsx, &fp_loc);
    const u8* fp_uc = guest_ptr(fp_loc, fp_off, 16);
    if (!fp_uc) { LD_PSO_BAIL("fragment program address does not resolve to guest memory"); return NULL; }
    const u32 fp_size = rsx_fp_program_size(fp_uc, 0x10000);
    if (!fp_size) {
        /* No END-bit instruction in 64 KB: the bytes at (location, offset) are
         * not a fragment program. Almost always the LOCATION is wrong, not the
         * offset -- the same class of bug caner hit in Yakuza with textures --
         * so report the register the guest actually wrote and the head of what
         * we read, which is what says local-vs-main. */
        static int said = 0;
        if (!said && getenv("LD_PSO_DBG")) {
            said = 1;
            fprintf(stderr,
                    "[pso-bail] fragment program size reads as zero: "
                    "reg=0x%08X -> loc=%u off=0x%08X, first words "
                    "%08X %08X %08X %08X\n",
                    rsx_dsp_reg(&g.rsx, 0x08E4 /* M_FP_ACTIVE_PROGRAM */), fp_loc, fp_off,
                    rsx_fp_read_word(fp_uc + 0), rsx_fp_read_word(fp_uc + 4),
                    rsx_fp_read_word(fp_uc + 8), rsx_fp_read_word(fp_uc + 12));
            /* All-zero here has two very different causes: the offset resolved
             * into the wrong memory, or nothing ever wrote the buffer. Scan
             * forward for the first non-zero byte -- a hit a few hundred bytes
             * on means the region IS populated and the offset is wrong; no hit
             * across 64 KB means the producer never ran. */
            {
                const u8* q = guest_ptr(fp_loc, fp_off, 0x10000);
                u32 i = 0;
                if (q) { while (i < 0x10000u && !q[i]) i++; }
                if (!q)
                    fprintf(stderr, "[pso-bail]   (64 KB window not mapped)\n");
                else if (i == 0x10000u)
                    fprintf(stderr, "[pso-bail]   64 KB from here is entirely "
                                    "zero -- nothing ever wrote this buffer\n");
                else
                    fprintf(stderr, "[pso-bail]   first non-zero byte at "
                                    "+0x%X -- the region is populated, the "
                                    "offset is wrong\n", i);
            }
            fflush(stderr);
        }
        return NULL;
    }
    /* re-resolve with the true size to validate the whole program is mapped */
    fp_uc = guest_ptr(fp_loc, fp_off, fp_size);
    if (!fp_uc) { LD_PSO_BAIL("fragment program is not fully mapped in guest memory"); return NULL; }

    /* Fragment output register mode (fp16 h0 vs fp32 r0) is driven by the
     * SHADER_CONTROL word bit 0x40 (same fix as the replay harness — the
     * AUTO heuristic returned stale fp32 scratch for h0-writing materials);
     * fold the deciding bit into the cache key so a program reused under a
     * different export mode gets its own PSO. Kill-switch RSX_FP_CTRL_AUTO=1
     * restores the old heuristic for the A/B. */
    static int ctrl_auto = -1;
    if (ctrl_auto < 0) ctrl_auto = getenv("RSX_FP_CTRL_AUTO") ? 1 : 0;
    const u32 fp_ctrl = ctrl_auto ? RSX_FP_CTRL_AUTO : rsx_dsp_shader_control(&g.rsx);
    u32 cube_mask = 0, vol_mask = 0;
    /* Only the units this program samples: the others still hold what earlier draws left
     * there, and every mix of left-overs made another shader and another pipeline (about
     * 1,000 a minute in a Twisted Metal match). LD_PSO_CANON=0 = all units. */
    static int all_units = -1;
    if (all_units < 0) { const char* e = getenv("LD_PSO_CANON"); all_units = e && *e == '0'; }
    const u32 fp_units = all_units ? 0xFFFFu : rsx_fp_texture_units(fp_uc, fp_size);
    for (u32 unit = 0; unit < RSX_DSP_NUM_TEXTURES; unit++) {
        if (!((fp_units >> unit) & 1u)) continue;
        rsx_dsp_texture texture;
        rsx_dsp_get_texture(&g.rsx, unit, &texture);
        if (texture.enabled && texture.cubemap)
            cube_mask |= 1u << unit;
        if (ld_tex_is_volume(&texture))
            vol_mask |= 1u << unit;   /* declared Texture3D (decode_guest_texture_3d) */
    }
    const u32 vtex_mask = vertex_texture_mask();
    const u32 txl_mask = vp_txl_unit_mask(vp_uc, vp_instrs);
    if (txl_mask && !(txl_mask & vtex_mask)) {
        g_ld_vtex_missing_for_txl++;
        static u32 warned = 0;
        if (PS3_LOG_FIRST(warned, 32) && vertex_texture_trace_enabled()) {
            fprintf(stderr,
                    "[vtex] TXL shader has no supported binding txl=0x%X "
                    "bound=0x%X start=%u instrs=%u\n",
                    txl_mask, vtex_mask, start, vp_instrs);
            for (u32 u = 0; u < RSX_DSP_NUM_VERTEX_TEXTURES; u++) {
                if (!((txl_mask >> u) & 1u)) continue;
                const u32 base = 0x0900 + u * 0x20;
                fprintf(stderr,
                        "[vtex] raw u%u off=%08X fmt=%08X wrap=%08X "
                        "ctl0=%08X ctl3=%08X filter=%08X rect=%08X\n",
                        u, rsx_dsp_reg(&g.rsx, base),
                        rsx_dsp_reg(&g.rsx, base + 4),
                        rsx_dsp_reg(&g.rsx, base + 8),
                        rsx_dsp_reg(&g.rsx, base + 12),
                        rsx_dsp_reg(&g.rsx, base + 16),
                        rsx_dsp_reg(&g.rsx, base + 20),
                        rsx_dsp_reg(&g.rsx, base + 24));
            }
        }
    }

    render_state_t rs;
    decode_render_state(&rs);
    if (rsx_fp_collect_constants(
            fp_uc, fp_size, &g.fp_constants) < 0) {
        LD_PSO_BAIL("fragment program constant collection failed");
        return NULL;
    }
    g.fp_alpha_ref = rsx_fp_alpha_ref(
        rs.alpha_ref_raw, rs.alpha_ref_format);

    u64 key = rsx_fp_hash_words(
        vp_uc, vp_instrs * 16, 1469598103934665603ull);
    const u64 vp_hash = key;
    if (ld_fp_constants_buffered())
        key = rsx_fp_structural_hash(fp_uc, fp_size, key);
    else
        key = fnv1a(fp_uc, fp_size, key);
    if (!key) {
        LD_PSO_BAIL("shader hash collapsed to zero");
        return NULL;
    }
    const u32 fp_ctrl_key = fp_ctrl & 0x4Eu;   /* 32-bit exports, depth export */
    key = fnv1a(&fp_ctrl_key, sizeof(fp_ctrl_key), key);
    key = fnv1a(&cube_mask, sizeof(cube_mask), key);
    if (vol_mask) key = fnv1a(&vol_mask, sizeof(vol_mask), key);   /* unchanged keys without volumes */
    key = fnv1a(&vtex_mask, sizeof(vtex_mask), key);
    /* BRB/CLB outcomes are baked into the program (rsx_vp_set_branch_bits). */
    const int vp_branch_bits_used = rsx_vp_uses_branch_bits(vp_uc, vp_instrs * 16);
    const u32 vp_branch_bits = vp_branch_bits_used ? rsx_dsp_reg(&g.rsx, 0x1FF8u) : 0;
    if (vp_branch_bits_used)
        key = fnv1a(&vp_branch_bits, sizeof(vp_branch_bits), key);
    /* Texel-addressed (RSX_TEX_FMT_UNNORM) units need their coordinates divided
     * by the texture size in the shader -- D3D12 has no unnormalised addressing
     * mode. The sizes go with the pixel constants (g_ld_current_pso.texel_dim);
     * only with literal constants are they part of the HLSL and of the key. */
    u32 unnorm_mask = 0;
    u32 unnorm_dim[16][3] = {{0}};
    for (u32 uu = 0; uu < 16; uu++) {
        if (!((fp_units >> uu) & 1u)) continue;
        rsx_dsp_texture ut; rsx_dsp_get_texture(&g.rsx, uu, &ut);
        if (!ut.enabled || !(ut.format & TEX_FMT_UNNORM)) continue;
        if (!ut.width || !ut.height) continue;
        unnorm_mask |= 1u << uu;
        unnorm_dim[uu][0] = ut.width;
        unnorm_dim[uu][1] = ut.height;
        /* A depth texture bound to a zeta's snapshot reads that host
         * resource, which is as large as the largest pass that used the zeta
         * (bounded by the zeta), not as large as the texture. Texel
         * coordinates address the resource, so divide by its size: a texture
         * smaller than the zeta then reads its top-left corner, as it does in
         * VRAM, instead of a stretched copy of the whole depth buffer. */
        if (ld_tex_reads_zeta_depth(ut.format)) {
            for (u32 zi = 0; zi < g.n_zdepths; zi++) {
                const zdepth_t* z = &g.zdepths[zi];
                if (z->location != ut.location || z->offset != ut.offset)
                    continue;
                /* Only when the bind will take the snapshot (it has, or
                 * will copy, a depth-writing pass); a zeta that was only
                 * cleared is read from guest memory at texture size. */
                if (z->snapshot && (z->had_write || z->snapshot_valid) &&
                    z->snapshot_w >= ut.width &&
                    z->snapshot_h >= ut.height) {
                    unnorm_dim[uu][0] = z->snapshot_w;
                    unnorm_dim[uu][1] = z->snapshot_h;
                }
                break;
            }
        }
    }
    key = fnv1a(&unnorm_mask, sizeof(unnorm_mask), key);
    if (unnorm_mask && !ld_fp_constants_buffered()) key = fnv1a(unnorm_dim, sizeof(unnorm_dim), key);
    /* Hardware depth comparison (ld_shadow_descs) is baked into the HLSL, so
     * func/filter/addressing of every comparing unit is PSO identity. Hashed
     * only when a unit compares: all other keys stay what they were. The
     * on-disk shader cache is keyed by the HLSL source itself, so a program
     * translated both ways gets two entries and needs no version bump. */
    rsx_fp_shadow_desc shadow[16];
    const u32 shadow_mask = ld_shadow_descs(fp_uc, fp_size, shadow);
    if (shadow_mask) key = fnv1a(shadow, sizeof(shadow), key);
    /* Per-unit texture gamma (sRGB) and sign expansion (SET_TEXTURE_ADDRESS
     * UNSIGNED_REMAP_BIASED: fetches re-centred to -1..1, as normal maps
     * need), as rsx_draw_engine.c does. The live renderer passed NULL for
     * both, so a unit-flagged normal map came back 0..1: noisy lighting, a
     * fine grid and blown-out highlights on Twisted Metal's cars.
     * LD_TEX_NO_EXPAND=1 turns expansion off.
     *
     * Gamma has two halves and a title sets both: textures are decoded to
     * linear on read, and SET_SHADER_PACKER makes the ROP encode integer
     * targets back to sRGB on write. Twisted Metal's G-buffer relies on it:
     * its programs write pow-decoded normals, so without the write half a
     * flat road's (0.5, 0.5, 1) was stored as (0.21, 0.21, 1) and leaned away
     * from the sun: no sunlight on the ground, so no cast shadows either.
     * LD_SRGB=0 turns both off (as before); LD_TEX_GAMMA=0/1 the read half. */
    u8 gamma_masks[RSX_DSP_NUM_TEXTURES] = {0}, expand_masks[RSX_DSP_NUM_TEXTURES] = {0};
    u32 gamma_units = 0, expand_units = 0;
    { static int no_gamma = -1, no_expand = -1;
      if (no_gamma < 0) { const char* e = getenv("LD_TEX_GAMMA");
                          no_gamma = e && *e ? e[0] == '0' : !ld_srgb_on(); }
      if (no_expand < 0) no_expand = getenv("LD_TEX_NO_EXPAND") ? 1 : 0;
      for (u32 u = 0; u < RSX_DSP_NUM_TEXTURES; u++) {
          rsx_dsp_texture t;
          rsx_dsp_get_texture(&g.rsx, u, &t);
          if (!t.enabled) continue;
          if (!no_gamma)  gamma_masks[u]  = rsx_texture_gamma_mask(t.format, t.remap, t.filter, t.wrap);
          if (!no_expand) expand_masks[u] = rsx_texture_expand_mask(t.format, t.remap, t.filter, t.wrap);
      }
      gamma_units  = rsx_fp_texture_gamma_units(fp_uc, fp_size, gamma_masks);
      expand_units = rsx_fp_texture_expand_units(fp_uc, fp_size, expand_masks);
      for (u32 u = 0; u < RSX_DSP_NUM_TEXTURES; u++) {
          if (!(gamma_units  & (1u << u))) gamma_masks[u]  = 0;
          if (!(expand_units & (1u << u))) expand_masks[u] = 0;
      }
      if (gamma_units)  key = fnv1a(gamma_masks, sizeof gamma_masks, key);
      if (expand_units) key = fnv1a(expand_masks, sizeof expand_masks, key);
      { static u32 n;
        if ((gamma_units || expand_units) && PS3_LOG_FIRST(n, 6))
            fprintf(stderr, "[tex-remap] program uses gamma units 0x%X, sign-expand units 0x%X\n",
                    gamma_units, expand_units); } }
    const u32 srgb_output = ld_srgb_on() && rsx_fp_srgb_output_enabled(
        rsx_dsp_reg(&g.rsx, 0x1FECu), fp_ctrl,
        rsx_dsp_reg(&g.rsx, 0x0208u) & 0x1Fu);
    if (srgb_output) {
        static const u32 srgb_tag = 0x42475253u;   /* "SRGB" */
        key = fnv1a(&srgb_tag, sizeof(srgb_tag), key);
    }
    /* Units whose fetch is wrapped to rebuild a float from RGBA8 bytes
     * (ld_x32_surface): baked into the HLSL, so identity. Only when set. */
    const u32 x32_mask = ld_x32_units();
    if (x32_mask) {
        static const u32 x32_tag = 0x32335858u;   /* "XX32" */
        key = fnv1a(&x32_tag, sizeof(x32_tag), key);
        key = fnv1a(&x32_mask, sizeof(x32_mask), key);
    }
    if (masked_layout) {
        static const u32 masked_layout_tag = 0x314B534Du; /* "MSK1" */
        const u32 payload_stride =
            packed_payload ? masked_layout->stride : VERT_STRIDE;
        key = fnv1a(
            &masked_layout_tag, sizeof(masked_layout_tag), key);
        key = fnv1a(
            &masked_layout->mask, sizeof(masked_layout->mask), key);
        key = fnv1a(
            &payload_stride, sizeof(payload_stride), key);
        key = fnv1a(
            &packed_payload, sizeof(packed_payload), key);
    }
    if (ld_fp_constants_buffered())
        key = ld_hash_structural_render_state(&rs, key);
    else
        key = fnv1a(&rs, LD_RS_KEY_BYTES(&rs), key);
#if defined(YZ_PERF_PROFILE)
    ld_profile_note_fp_variants(
        fp_uc, fp_size, fp_ctrl_key, cube_mask, &rs);
#endif
    { static int stats = -1;
      if (stats < 0) stats = getenv("LD_PSO_STATS") ? 1 : 0;
      if (stats && ld_pso_find(key) < 0) {
          const u64 seed = 1469598103934665603ull;
          const u32 lay = masked_layout ? masked_layout->mask : 0u;
          const u64 fp = rsx_fp_structural_hash(fp_uc, fp_size, seed);
          fprintf(stderr, "[pso-new] key=%016llX vp=%016llX fp=%016llX lay=%04X unnorm=%016llX shadow=%016llX "
                  "gamma=%016llX expand=%016llX x32=%X srgb=%u cube=%X vol=%X branch=%X rs=%016llX topo=%u size=%u smooth=%u "
                  "mask=%08X/%04X slope=%08X blend=%u/%X %X,%X st=%u %X,%X,%X\n",
                  (unsigned long long)key, (unsigned long long)vp_hash, (unsigned long long)fp, lay,
                  (unsigned long long)(unnorm_mask ? fnv1a(unnorm_dim, sizeof unnorm_dim, seed) : 0),
                  (unsigned long long)(shadow_mask ? fnv1a(shadow, sizeof shadow, seed) : 0),
                  (unsigned long long)(gamma_units ? fnv1a(gamma_masks, sizeof gamma_masks, seed) : 0),
                  (unsigned long long)(expand_units ? fnv1a(expand_masks, sizeof expand_masks, seed) : 0),
                  x32_mask, srgb_output, cube_mask, vol_mask, vp_branch_bits,
                  (unsigned long long)ld_hash_structural_render_state(&rs, seed), rs.topology, rs.wide_size8, rs.wide_smooth,
                  rs.color_mask, rs.color_mask_mrt, rs.slope_bias, rs.blend_enable, rs.blend_mrt, rs.sf_rgb, rs.df_rgb,
                  rs.stencil_enable, rs.s_func, rs.s_func_mask, rs.s_write_mask);
      } }
    g_ld_current_pso.valid = 1;
    g_ld_current_pso.key = key;
    g_ld_current_pso.vp_hash = vp_hash;
    g_ld_current_pso.vp_start = start;
    g_ld_current_pso.vp_instrs = vp_instrs;
    g_ld_current_pso.fp_location = fp_loc;
    g_ld_current_pso.fp_offset = fp_off;
    g_ld_current_pso.fp_size = fp_size;
    g_ld_current_pso.fp_control = fp_ctrl;
    g_ld_current_pso.cube_mask = cube_mask;
    g_ld_current_pso.x32_mask = x32_mask;
    g_ld_current_pso.vtex_mask = vtex_mask;
    if (ld_fp_constants_buffered()) {
        g_ld_current_pso.texel_units = unnorm_mask & ~cube_mask & ~vol_mask;
        for (u32 u = 0; u < 16u; u++) for (u32 c = 0; c < 2u; c++) g_ld_current_pso.texel_dim[u][c] = (u16)unnorm_dim[u][c];
    }
    g_ld_current_pso.txl_mask = txl_mask;
    g_ld_current_pso.input_mask =
        masked_layout ? masked_layout->mask : 0xFFFFu;
    g_ld_current_pso.input_stride =
        masked_layout && packed_payload
            ? masked_layout->stride : VERT_STRIDE;
    g_ld_current_pso.packed_offsets =
        masked_layout && packed_payload;

#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.pso_lookups++;
#endif
    { const int at = ld_pso_find(key);
      if (at >= 0) {
#if defined(YZ_PERF_PROFILE)
          g_ld_profile.total.pso_hits++;
#endif
          return g.psos[at].pso;
      } }
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.pso_misses++;
#endif
    { ID3D12PipelineState* ready = NULL;
      const int st = ld_async_ps_take(key, 0, &ready);
      if (st == 1) return NULL;                    /* still being built */
      if (st == 2) {
          if (g.n_psos >= MAX_PSOS) {
              if (ready) ready->lpVtbl->Release(ready);
              return NULL;
          }
          ld_pso_add(key, ready);
          return ready;
      } }
    ld_ready_begin();
    if (g.n_psos < MAX_PSOS) { ID3D12PipelineState* const ready = ld_ready_take(key); if (ready) { ld_pso_add(key, ready); return ready; } }
    if (g.n_psos >= MAX_PSOS) {
#if defined(YZ_PERF_PROFILE)
        g_ld_profile.total.pso_full++;
#endif
        LD_PSO_BAIL("PSO cache full (MAX_PSOS)");
        return NULL;
    }

    static char vs_hlsl[256 * 1024];
    static char ps_hlsl[256 * 1024];
    ID3D12PipelineState* pso = NULL;
#if defined(YZ_PERF_PROFILE)
    const LONGLONG decompile_begin = ld_profile_qpc();
#endif
    ld_scope xlate_scope = ld_scope_begin(LD_T_XLATE);
    static ld_recipe recipe;                   /* the texts are made from it, here and in the preparation (rsx_recipes.h) */
    memset(&recipe, 0, sizeof recipe);
    recipe.v.prog = vp_hash; recipe.v.branch_bits = vp_branch_bits;
    recipe.v.start = rsx_vp_branches(vp_uc, vp_instrs * 16) ? start : 0u;
    recipe.v.inputs = (u16)(masked_layout ? masked_layout->mask : 0xFFFFu); recipe.v.vtex = (u8)vtex_mask;
    recipe.p.prog = rsx_fp_structural_hash(fp_uc, fp_size, 1469598103934665603ull); recipe.p.ctrl = ld_recipe_ctrl(fp_ctrl);
    recipe.p.cube = (u16)cube_mask; recipe.p.vol = (u16)vol_mask; recipe.p.x32 = (u16)x32_mask; recipe.p.unnorm = (u16)g_ld_current_pso.texel_units;
    recipe.p.srgb = srgb_output != 0; recipe.p.alpha = rs.alpha_test_enable ? (u8)(rs.alpha_func - 0x1FFu) : 0u;
    recipe.p.scale = rs.scale > 1u && rsx_fp_reads_wpos(fp_uc, fp_size) ? (u8)rs.scale : 1u;
    memcpy(recipe.p.gamma, gamma_masks, 16); memcpy(recipe.p.expand, expand_masks, 16);
    if (shadow_mask) memcpy(recipe.p.shadow, shadow, sizeof recipe.p.shadow);
    int vi, fi;
    if (masked_layout)
        vi = ld_recipe_text_v(&recipe.v, vp_uc, vp_instrs * 16, vs_hlsl, sizeof(vs_hlsl));
    else {
        rsx_vp_set_branch_base(start);
        rsx_vp_set_branch_bits(vp_branch_bits);
        vi = rsx_vp_decompile_ex(vp_uc, vp_instrs * 16, vtex_mask, vs_hlsl, sizeof(vs_hlsl));
    }
    if (vi > 0 && (rs.over & 2u) && !ld_text_hud(vs_hlsl, sizeof vs_hlsl)) { static u32 said; if (PS3_LOG_FIRST(said, 4)) fprintf(stderr, "[hud] a vertex program is not in the expected form: drawn as it is\n"); }
    if (vi > 0 && (rs.over & 1u) && !ld_text_squeeze(vs_hlsl, sizeof vs_hlsl)) { static u32 said; if (PS3_LOG_FIRST(said, 4)) fprintf(stderr, "[wide] a vertex program is not in the expected form: drawn as it is\n"); }
    s_recipe_now = masked_layout && packed_payload && ld_fp_constants_buffered() && !ctrl_auto && !rs.over ? &recipe : NULL;
    if (ld_fp_constants_buffered()) {
        fi = ld_recipe_text_p(&recipe.p, fp_uc, fp_size, g.fp_constants.count, ps_hlsl, sizeof(ps_hlsl));
    } else {
        fi = rsx_fp_decompile_ex(
            fp_uc, fp_size, fp_ctrl, cube_mask,
            ps_hlsl, sizeof(ps_hlsl));
        if (fi > 0 && rs.alpha_test_enable &&
            rsx_fp_apply_alpha_test(
                ps_hlsl, sizeof(ps_hlsl), rs.alpha_func,
                g.fp_alpha_ref) < 0)
            fi = -1;
        if (fi > 0 && rsx_fp_apply_unnorm_scale(
                ps_hlsl, sizeof(ps_hlsl), unnorm_mask,
                unnorm_dim, cube_mask, 0u) < 0)
            fi = -1;
    }
    if (!ld_fp_constants_buffered()) {
        if (fi > 0 && x32_mask && ld_x32_apply(ps_hlsl, sizeof(ps_hlsl), x32_mask) < 0) fi = -1;
        if (fi > 0 && rs.scale > 1u && rsx_fp_apply_wpos_scale(ps_hlsl, sizeof(ps_hlsl), rs.scale) < 0) fi = -1;
        if (fi > 0 && srgb_output && rsx_fp_apply_srgb_output(ps_hlsl, sizeof(ps_hlsl)) < 0) fi = -1;
    }
    if (fi > 0 && (rs.over & 6u) && !ld_text_hud_fade(ps_hlsl, sizeof ps_hlsl, (rs.over & 4u) != 0, rs.sf_rgb == 1u)) { static u32 said; if (PS3_LOG_FIRST(said, 4)) fprintf(stderr, "[hud] a pixel program is not in the expected form: it does not fade\n"); }
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.decompile_qpc +=
        (u64)(ld_profile_qpc() - decompile_begin);
#endif
    /* LD_FORCE_GREEN=1: make every fragment program return solid green.
     *
     * The same trick as LD_CLEAR_TEST, applied one stage later. Clears are
     * visible on these surfaces and draws are not, while the engine reports
     * 18,452 groups executed with zero drops and the GPU state cannot discard
     * anything (viewport 0,0 720x512, scissor full, depth test off, colour mask
     * all channels, blend off, cull off). Two possibilities remain and they need
     * opposite fixes: the draws reach the GPU and the SAMPLED DATA is black, or
     * they never reach it and the accounting is wrong. Green separates them. */
    { static int fg = -1;
      /* LD_FORCE_GREEN=<pso key hex> limits it to one PSO. */
      static u64 gk = 0;
      if (fg < 0) { const char* e = getenv("LD_FORCE_GREEN"); fg = e ? 1 : 0;
                    gk = e ? _strtoui64(e, 0, 16) : 0; if (gk == 1) gk = 0; }
      if (fg && fi > 0 && (!gk || gk == live_legacy_pso_key())) {
          /* The emulated alpha test discards before the return, so replacing
           * only the return still showed nothing for a failing alpha. */
          for (char* d = strstr(ps_hlsl, "discard;"); d; d = strstr(d, "discard;"))
              memcpy(d, "        ", 8);
          char* r = strstr(ps_hlsl, "    return ");
          if (r) {
              char* semi = strchr(r, ';');
              if (semi) {
                  const char rep[] = "    return float4(0,1,0,1);";
                  const size_t rl = sizeof(rep) - 1;
                  const size_t old = (size_t)(semi + 1 - r);
                  const size_t used = strlen(ps_hlsl);
                  if (used - old + rl + 1 <= sizeof(ps_hlsl)) {
                      memmove(r + rl, semi + 1, used - (size_t)(semi + 1 - ps_hlsl) + 1);
                      memcpy(r, rep, rl);
                  }
              }
          }
      } }
    /* LD_FORCE_COL0=1: every vertex program outputs white COLOR0 -- separates
     * "the VS computes a wrong colour" from everything downstream of it. */
    /* LD_FORCE_COL0=<pso key hex> limits it to one PSO. */
    { static int fc = -1; static u64 fk = 0;
      if (fc < 0) { const char* e = getenv("LD_FORCE_COL0"); fc = e ? 1 : 0;
                    fk = e ? _strtoui64(e, 0, 16) : 0; if (fk == 1) fk = 0; }
      char* c0 = fc && vi > 0 && (!fk || fk == live_legacy_pso_key())
                 ? strstr(vs_hlsl, "Out.col0 = o[1];") : NULL;
      if (c0) memcpy(c0, "Out.col0=1+0*_p;", 16); }   /* same length, in place */
    /* LD_HLSL_DUMP=<dir>: files named by the PSO key the draw CSV prints. */
    { static const char* hd = (const char*)-1;
      if (hd == (const char*)-1) hd = getenv("LD_HLSL_DUMP");
      if (hd) {
        char fn[MAX_PATH]; FILE* f;
        snprintf(fn, sizeof fn, "%s/hlsl_%016llx.vs.txt", hd, (unsigned long long)live_legacy_pso_key());
        f = fopen(fn, "wb"); if (f) { fputs(vi > 0 ? vs_hlsl : "<vp fail>", f); fclose(f); }
        snprintf(fn, sizeof fn, "%s/hlsl_%016llx.ps.txt", hd, (unsigned long long)live_legacy_pso_key());
        f = fopen(fn, "wb"); if (f) { fputs(fi > 0 ? ps_hlsl : "<fp fail>", f); fclose(f); }
      } }
    int async = 0;
    if (vi > 0 && fi > 0 && (rs.depth_test || rs.blend_enable) && ld_async_ps_on()) {
        rsx_dsp_surface asf;
        rsx_dsp_get_surface(&g.rsx, &asf);
        async = rs.depth_test ? asf.clip_w >= 1024u
                              : asf.clip_w > 1024u && asf.clip_w > asf.clip_h;
    }
    ld_scope_end(&xlate_scope);
    if (vi > 0 && fi > 0)
        pso = build_pso(
            vs_hlsl, ps_hlsl, &rs, masked_layout, packed_payload, key, &async);
    if (async) {
        static u32 at_frame = 0xFFFFFFFFu;
        static double left_ms;
        if (at_frame != g_ld_frames) { at_frame = g_ld_frames; left_ms = LD_ASYNC_WAIT_MS; }
        DWORD wait = async == 1 && left_ms >= 1.0 ? (DWORD)left_ms : 0;
        LARGE_INTEGER t0; QueryPerformanceCounter(&t0);
        ld_scope wait_scope = ld_scope_begin(LD_T_WAIT);
        const int st = ld_async_ps_take(key, wait, &pso);
        ld_scope_end(&wait_scope);
        if (wait) left_ms -= ld_ms_since(t0.QuadPart);
        if (st != 2) return NULL;
    }

    ld_pso_add(key, pso);
    return pso;
}

/* LD_DRAWSNAP=<prefix>: when <prefix>.go appears, delete it and write every
 * draw of the next whole frame to <prefix>_<n>.txt: PSO key, target, textures
 * (with a hash of their first bytes), pixel constants and vertex constants.
 * Two of these around one change in the game (a paint colour) show which draw
 * and which values belong to it. */
/* Raw texels of a 2D resource (rows packed), read back at once. */
static void ld_dump_raw(const char* path, ID3D12Resource* rt, D3D12_RESOURCE_STATES state,
                        u32 w, u32 h, DXGI_FORMAT fmt, u32 texel)
{
    if (!rt || !w || !h) return;
    const u32 pitch = (w * texel + 255) & ~255u;
    D3D12_HEAP_PROPERTIES hp = {0}; hp.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC bd = {0};
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; bd.Width = (UINT64)pitch * h;
    bd.Height = 1; bd.DepthOrArraySize = 1; bd.MipLevels = 1;
    bd.SampleDesc.Count = 1; bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ID3D12Resource* rb = NULL;
    if (FAILED(g.dev->lpVtbl->CreateCommittedResource(g.dev, &hp, D3D12_HEAP_FLAG_NONE, &bd,
            D3D12_RESOURCE_STATE_COPY_DEST, NULL, &IID_ID3D12Resource, (void**)&rb))) return;
    D3D12_RESOURCE_BARRIER b = {0};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = rt;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = state;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);
    D3D12_TEXTURE_COPY_LOCATION src = {0}, dst = {0};
    src.pResource = rt; src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    dst.pResource = rb; dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    dst.PlacedFootprint.Footprint.Format = fmt;
    dst.PlacedFootprint.Footprint.Width = w;
    dst.PlacedFootprint.Footprint.Height = h;
    dst.PlacedFootprint.Footprint.Depth = 1;
    dst.PlacedFootprint.Footprint.RowPitch = pitch;
    g.list->lpVtbl->CopyTextureRegion(g.list, &dst, 0, 0, 0, &src, NULL);
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
    b.Transition.StateAfter = state;
    g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);
    ld_flush(LD_FLUSH_READBACK);
    u8* px = NULL; D3D12_RANGE rr = {0, (SIZE_T)pitch * h}, wr = {0, 0};
    if (g.ready && SUCCEEDED(rb->lpVtbl->Map(rb, 0, &rr, (void**)&px))) {
        FILE* f = fopen(path, "wb");
        if (f) { for (u32 y = 0; y < h; y++) fwrite(px + (SIZE_T)y * pitch, texel, w, f); fclose(f); }
        rb->lpVtbl->Unmap(rb, 0, &wr);
    }
    rb->lpVtbl->Release(rb);
}

/* LD_DRAWSNAP_IMG=1: the snapshot also writes every pass's target as raw
 * texels when the pass ends: <prefix>_<file>_d<next draw>_<offset>_<w>x<h>.
 * rgba8 / .rgba16f, and the depth buffer of a depth-only shadow pass as .r32f. */
static void ld_drawsnap_pass(const char* pre, u32 n_file, u32 n_draw, u32 target)
{
    char fn[MAX_PATH * 2];
    const surface_t* s = &g.surfaces[target];
    for (u32 i = 0; i < g.n_zdepths; i++) {
        zdepth_t* z = &g.zdepths[i];
        if (z->location != s->location || z->offset != s->offset) continue;
        if (!zdepth_snapshot(1u + i)) return;
        snprintf(fn, sizeof fn, "%s_%u_d%04u_%08X_%ux%u.r32f", pre, n_file, n_draw, z->offset,
                 z->snapshot_w * z->k, z->snapshot_h * z->k);
        ld_dump_raw(fn, z->snapshot, z->snapshot_state, z->snapshot_w * z->k, z->snapshot_h * z->k,
                    DXGI_FORMAT_R32_FLOAT, 4);
        return;
    }
    const int fp16 = s->fmt == DXGI_FORMAT_R16G16B16A16_FLOAT;
    snprintf(fn, sizeof fn, "%s_%u_d%04u_%08X_%ux%u.%s", pre, n_file, n_draw, s->offset,
             s->w * s->k, s->h * s->k, fp16 ? "rgba16f" : "rgba8");
    ld_dump_raw(fn, s->tex, D3D12_RESOURCE_STATE_RENDER_TARGET, s->w * s->k, s->h * s->k, s->fmt, fp16 ? 8 : 4);
}

static void ld_drawsnap_source(FILE* out);
static void ld_drawsnap(u32 target, u32 prim, u32 n_tri)
{
    static const char* pre = (const char*)-1;
    static FILE* out; static u32 at_frame, seen_frame, n_file, n_draw; static ULONGLONG next;
    if (pre == (const char*)-1) pre = getenv("LD_DRAWSNAP");
    if (!pre) return;
    if (seen_frame != g_ld_frames) {                /* first draw of a frame */
        seen_frame = g_ld_frames;
        /* A present can fall mid-frame: go on until a whole frame is in. */
        const int more = out && n_draw < 3000 && g_ld_frames - at_frame < 6;
        if (out && !more) { fclose(out); out = NULL;
                   fprintf(stderr, "[drawsnap] %s_%u.txt: %u draws\n", pre, n_file, n_draw); }
        const ULONGLONG now = GetTickCount64();
        if (!out && now >= next) {
            next = now + 250;
            char fn[MAX_PATH]; snprintf(fn, sizeof fn, "%s.go", pre);
            if (DeleteFileA(fn)) {
                snprintf(fn, sizeof fn, "%s_%u.txt", pre, ++n_file);
                out = fopen(fn, "w"); at_frame = g_ld_frames; n_draw = 0;
            }
        }
    }
    if (!out) return;
    { static int img = -1; static u32 last;
      if (img < 0) img = getenv("LD_DRAWSNAP_IMG") ? 1 : 0;
      if (img && n_draw && last != target) { ld_drawsnap_pass(pre, n_file, n_draw, last);
                                             if (!g.ready) return; }
      last = target; }
    fprintf(out, "D %u key=%016llx tgt=%u:0x%08X prim=%u tris=%u st=%u/ref%02X/w%02X/zp%X\n", n_draw++,
            (unsigned long long)live_legacy_pso_key(), g.surfaces[target].location,
            g.surfaces[target].offset, prim, n_tri,
            rsx_dsp_reg(&g.rsx, M_STENCIL_TEST_ENABLE) & 1, rsx_dsp_reg(&g.rsx, M_STENCIL_FUNC_REF) & 0xFF,
            rsx_dsp_reg(&g.rsx, M_STENCIL_MASK) & 0xFF, rsx_dsp_reg(&g.rsx, M_STENCIL_OP_ZPASS));
    {
        rsx_dsp_surface sf; rsx_dsp_get_surface(&g.rsx, &sf);
        #define LD_R(o) rsx_dsp_reg(&g.rsx, (o))
        fprintf(out, " s srgb=%X mask=%08X/%04X blend=%u/%X %08X>%08X eq=%08X k=%08X z=%u/%u/%X zeta=%08X fmt=%u "
                     "poly=%u/%g/%g zmm=%X bounds=%u/%g/%g cull=%u/%X/%X sfn=%X/%02X/%X/%X sc=%08X/%08X vp=%08X/%08X\n",
                LD_R(0x1FEC), LD_R(M_COLOR_MASK), LD_R(0x0370), LD_R(M_BLEND_ENABLE) & 1, LD_R(0x036C),
                LD_R(M_BLEND_SFACTOR), LD_R(M_BLEND_DFACTOR), LD_R(M_BLEND_EQUATION), LD_R(M_BLEND_COLOR),
                LD_R(M_DEPTH_TEST_ENABLE) & 1, LD_R(M_DEPTH_WRITE) & 1, LD_R(M_DEPTH_FUNC),
                sf.zeta_offset, sf.depth_format,
                LD_R(M_POLY_OFFSET_FILL), ld_c2f(LD_R(M_POLY_OFFSET_FACTOR)), ld_c2f(LD_R(M_POLY_OFFSET_BIAS)),
                LD_R(0x1D78), LD_R(M_DEPTH_BOUNDS_TEST_ENABLE) & 1,
                ld_c2f(LD_R(M_DEPTH_BOUNDS_MIN)), ld_c2f(LD_R(M_DEPTH_BOUNDS_MAX)),
                LD_R(M_CULL_FACE_ENABLE) & 1, LD_R(M_CULL_FACE), LD_R(M_FRONT_FACE),
                LD_R(M_STENCIL_FUNC), LD_R(M_STENCIL_FUNC_MASK) & 0xFF, LD_R(M_STENCIL_OP_FAIL),
                LD_R(M_STENCIL_OP_ZFAIL),
                LD_R(M_SCISSOR_HORIZONTAL), LD_R(M_SCISSOR_VERTICAL), LD_R(0x0A00), LD_R(0x0A04));
        #undef LD_R
    }
    for (u32 u = 0; u < 16; u++) {
        rsx_dsp_texture t; rsx_dsp_get_texture(&g.rsx, u, &t);
        if (!t.enabled) continue;
        const u8* p = guest_ptr(t.location, t.offset, 64);
        fprintf(out, " t%u %u:0x%08X fmt=%02X %ux%u h=%08X remap=%08X filter=%08X wrap=%08X gamma=%X\n",
                u, t.location, t.offset,
                t.format & 0xFF, t.width, t.height,
                p ? (u32)fnv1a(p, 64, 1469598103934665603ull) : 0u, t.remap, t.filter, t.wrap,
                rsx_texture_gamma_mask(t.format, t.remap, t.filter, t.wrap));
    }
    ld_drawsnap_source(out);
    for (u32 i = 0; i < g.fp_constants.count; i++) {
        const u32* v = g.fp_constants.values[i];
        fprintf(out, " p%u %g %g %g %g\n", i, ld_c2f(v[0]), ld_c2f(v[1]), ld_c2f(v[2]), ld_c2f(v[3]));
    }
    for (u32 i = 0; i < RSX_DSP_NUM_CONSTANTS; i++) {
        float v[4]; memcpy(v, (const u8*)g.rsx.constants + i * 16u, 16);
        if (v[0] != 0 || v[1] != 0 || v[2] != 0 || v[3] != 0)
            fprintf(out, " v%u %g %g %g %g\n", i, v[0], v[1], v[2], v[3]);
    }
}

static int ld_upload_pixel_constants(u32* out_offset)
{
    if (out_offset)
        *out_offset = 0;
    if (!ld_fp_constants_buffered())
        return 1;
    if (!g.ps_cb || !g.ps_cb_mapped)
        return 0;

    /* HLSL uses a one-element placeholder array for programs with no inline
     * constants so fp_alpha retains a valid 16-byte slot. */
    const u32 value_slots =
        g.fp_constants.count ? g.fp_constants.count : 1u;
    u32 n_texel = 0;
    for (u32 m = g_ld_current_pso.texel_units; m; m &= m - 1u) n_texel++;
    const u32 data_bytes = (value_slots + 1u + n_texel) * 16u;
    u32 offset = 0;
    u32 allocation_bytes = 0;
    int plan = rsx_fp_constant_ring_plan(
        g.ps_cb_used, PS_CB_RING_BYTES, data_bytes,
        &offset, &allocation_bytes);
    if (plan < 0) {
#if defined(YZ_PERF_PROFILE)
        g_ld_profile.total.ps_constant_capacity_failures++;
#endif
        return 0;
    }
    if (plan == 0) {
        ld_flush(LD_FLUSH_PIXEL_CONSTANT_RING);
        if (!g.ready)
            return 0;
        g.ps_cb_used = 0; g_ld_ring_epoch++;
        plan = rsx_fp_constant_ring_plan(
            g.ps_cb_used, PS_CB_RING_BYTES, data_bytes,
            &offset, &allocation_bytes);
        if (plan != 1) {
#if defined(YZ_PERF_PROFILE)
            g_ld_profile.total.ps_constant_capacity_failures++;
#endif
            return 0;
        }
    }

#if defined(YZ_PERF_PROFILE)
    const LONGLONG upload_begin = ld_profile_qpc();
#endif
    u8* destination = g.ps_cb_mapped + offset;
    memset(destination, 0, data_bytes);
    if (g.fp_constants.count)
        memcpy(
            destination, g.fp_constants.values,
            (size_t)g.fp_constants.count * 16u);
    memcpy(
        destination + value_slots * 16u,
        &g.fp_alpha_ref, sizeof(g.fp_alpha_ref));
    { float* texel = (float*)(destination + (value_slots + 1u) * 16u);   /* fp_texel */
      for (u32 u = 0; u < 16u; u++) if (g_ld_current_pso.texel_units >> u & 1u) {
          texel[0] = (float)(1.0 / (double)g_ld_current_pso.texel_dim[u][0]);
          texel[1] = (float)(1.0 / (double)g_ld_current_pso.texel_dim[u][1]);
          texel += 4;
      } }
    g.ps_cb_used += allocation_bytes;
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.ps_constant_allocations++;
    g_ld_profile.total.ps_constant_upload_bytes += data_bytes;
    g_ld_profile.total.ps_constant_upload_qpc +=
        (u64)(ld_profile_qpc() - upload_begin);
#endif
    if (out_offset)
        *out_offset = offset;
    return 1;
}

/* ---------------------------------------------------------------------------
 * Draw accumulation sink (mirrors the harness sink)
 * -----------------------------------------------------------------------*/
typedef struct { float a[16][4]; } vtx_t;
typedef struct { u32 first, count; } batch_t;
/* Ranges in one BEGIN/END. A command covers at most 256 vertices, so the old
 * limit of 256 cut a mesh off at 65,536 indices: Twisted Metal's Metro Square
 * has larger ones (two ranges a frame were lost; packets[qfull] counts them). */
#define LD_MAX_BATCHES 4096u

typedef struct {
    /* INLINE_ARRAY source for this primitive, or NULL. The stream is the
     * vertices themselves, in guest byte order, so the fetch path reads it
     * with the same big-endian decoders it uses for a vertex array -- only
     * the base pointer differs. inl_off[i] is attribute i's byte offset
     * within one inline vertex; the attributes are packed in ascending
     * index order, which is what makes the offsets derivable at all (an
     * inline stream carries no per-array offset registers). */
    const u8* inl; u32 inl_bytes, inl_stride; u32 inl_off[16];
    batch_t arr[LD_MAX_BATCHES]; u32 n_arr;
    batch_t idx[LD_MAX_BATCHES]; u32 n_idx;
    u32     n_packets;
    vtx_t*  verts; u32 n_verts, cap_verts;
    u32     n_immediate;
    rsx_vertex_ref* refs; u32 n_refs, cap_refs;
    u32     n_source_refs;
    int     refs_remapped;
    rsx_vertex_remap ref_remap;
    u8* compact_verts; u64 compact_capacity;
    rsx_vertex_layout_plan layout;
    rsx_vertex_fetch_plan fetch_plan;
    int     fetch_ok;
    /* Primitive-restart cut points (s25 port of the replay-harness fix):
     * a guest index equal to the RSX restart sentinel is a cut marker, not
     * a vertex reference (RPCS3 RSXThread.cpp:398); fetch_batches records
     * the n_verts position at each one and the STRIP/FAN expansion must
     * not bridge across a cut. */
    u32*    cuts; u32 n_cuts, cap_cuts;
} draw_ctx;

static draw_ctx dc;

static void dc_reset(void)
{
    dc.n_arr = dc.n_idx = dc.n_verts = dc.n_refs = 0;
    dc.n_immediate = 0;
    dc.n_source_refs = 0;
    dc.refs_remapped = 0;
    dc.n_packets = 0;
    dc.n_cuts = 0;
    dc.fetch_ok = 1;
    dc.inl = NULL; dc.inl_bytes = dc.inl_stride = 0;
}
static void push_vert(const vtx_t* v)
{
    if (dc.n_verts >= dc.cap_verts) {
        u32 nc = dc.cap_verts ? dc.cap_verts * 2 : 4096;
        vtx_t* nv = (vtx_t*)realloc(dc.verts, (size_t)nc * sizeof(vtx_t));
        if (!nv) { dc.fetch_ok = 0; return; }
        dc.verts = nv; dc.cap_verts = nc;
    }
    dc.verts[dc.n_verts++] = *v;
}

static void push_compact_ref(u32 vertex_id, u32 base_index)
{
    if (dc.n_refs >= dc.cap_refs) {
        const u32 next_capacity = dc.cap_refs ? dc.cap_refs * 2u : 4096u;
        rsx_vertex_ref* refs = (rsx_vertex_ref*)realloc(
            dc.refs, (size_t)next_capacity * sizeof(*refs));
        if (!refs) {
            dc.fetch_ok = 0;
            return;
        }
        dc.refs = refs;
        dc.cap_refs = next_capacity;
    }
    dc.refs[dc.n_refs].vertex_id = vertex_id;
    dc.refs[dc.n_refs].base_index = base_index;
    dc.n_refs++;
}

/* Room for `extra` more references, so a batch can append without a check
 * per reference. */
static int reserve_compact_refs(u32 extra)
{
    const u64 need = (u64)dc.n_refs + extra;
    if (need <= dc.cap_refs) return 1;
    u64 capacity = dc.cap_refs ? dc.cap_refs : 4096u;
    while (capacity < need) capacity *= 2u;
    if (capacity > UINT32_MAX) return 0;
    rsx_vertex_ref* refs = (rsx_vertex_ref*)realloc(
        dc.refs, (size_t)capacity * sizeof(*refs));
    if (!refs) return 0;
    dc.refs = refs;
    dc.cap_refs = (u32)capacity;
    return 1;
}

static int reserve_compact_vertices(u64 bytes)
{
    if (bytes <= dc.compact_capacity)
        return 1;
    if (bytes > SIZE_MAX)
        return 0;
    u64 next_capacity = dc.compact_capacity ? dc.compact_capacity : 1u << 20;
    while (next_capacity < bytes) {
        if (next_capacity > SIZE_MAX / 2u)
            return 0;
        next_capacity *= 2u;
    }
    u8* vertices = (u8*)realloc(
        dc.compact_verts, (size_t)next_capacity);
    if (!vertices)
        return 0;
    dc.compact_verts = vertices;
    dc.compact_capacity = next_capacity;
    return 1;
}

static int reserve_legacy_vertices(u32 count)
{
    if (count <= dc.cap_verts)
        return 1;
    u32 next_capacity = dc.cap_verts ? dc.cap_verts : 4096u;
    while (next_capacity < count) {
        if (next_capacity > UINT32_MAX / 2u)
            return 0;
        next_capacity *= 2u;
    }
    vtx_t* vertices = (vtx_t*)realloc(
        dc.verts, (size_t)next_capacity * sizeof(*vertices));
    if (!vertices)
        return 0;
    dc.verts = vertices;
    dc.cap_verts = next_capacity;
    return 1;
}

static float ld_be_f32(const u8* p)
{
    const u32 v = ((u32)p[0] << 24) | ((u32)p[1] << 16) |
                  ((u32)p[2] << 8) | (u32)p[3];
    float f;
    memcpy(&f, &v, 4);
    return f;
}

static float ld_be_f16(const u8* p)
{
    const u16 h = (u16)((p[0] << 8) | p[1]);
    const u32 sign = (u32)(h >> 15) << 31;
    const u32 exp = (h >> 10) & 0x1F;
    const u32 man = h & 0x3FF;
    u32 out;
    if (exp == 0)
        out = sign;
    else if (exp == 31)
        out = sign | 0x7F800000u | (man << 13);
    else
        out = sign | ((exp + 112) << 23) | (man << 13);
    float f;
    memcpy(&f, &out, 4);
    return f;
}

static int fetch_attr(u32 i, u32 base, u32 vertex_id, u32 base_index,
                      float out[4])
{
    rsx_dsp_vertex_attr a;
    rsx_dsp_get_vertex_attr(&g.rsx, i, &a);
    if (!a.type || !a.size) return 0;
    out[0] = out[1] = out[2] = 0.0f;
    out[3] = 1.0f;
    const u32 elem_size = rsx_vertex_attrib_size(a.type, a.size);
    const u32 stride = a.stride ? a.stride : elem_size;
    const u32 divider_mask = rsx_dsp_reg(&g.rsx, 0x1FC0);
    if (a.frequency >= 2)
        g_ld_divider_fetches++;
    const u32 source_element = rsx_vertex_element_index(
        vertex_id, base_index, a.frequency,
        (divider_mask >> i) & 1u);
    const u8* p;
    if (dc.inl) {
        /* Inline vertices ignore the array offset and the data base: the
         * stream IS the array, packed at the declared stride. */
        const u64 at = (u64)source_element * dc.inl_stride + dc.inl_off[i];
        if (at + elem_size > dc.inl_bytes) return 0;
        p = dc.inl + at;
    } else {
        p = guest_ptr(
            a.location,
            rsx_dsp_resolve_vertex_offset(base, a.offset) + source_element * stride,
            elem_size);
    }
    if (!p) return 0;
    for (u32 c = 0; c < a.size && c < 4; c++) {
        switch (a.type) {
        case RSX_VTX_TYPE_FLOAT:
            out[c] = ld_be_f32(p + c * 4);
            break;
        case RSX_VTX_TYPE_HALF:
            out[c] = ld_be_f16(p + c * 2);
            break;
        case RSX_VTX_TYPE_UNORM8:
            out[c] = p[c] / 255.0f;
            break;
        case RSX_VTX_TYPE_UINT8:
            out[c] = (float)p[c];
            break;
        case RSX_VTX_TYPE_SNORM16: {
            const s16 v = (s16)((p[c * 2] << 8) | p[c * 2 + 1]);
            out[c] = v / 32767.0f;
            break;
        }
        case RSX_VTX_TYPE_SINT16: {
            const s16 v = (s16)((p[c * 2] << 8) | p[c * 2 + 1]);
            out[c] = (float)v;
            break;
        }
        case RSX_VTX_TYPE_CMP32: {
            const u32 w = ((u32)p[0] << 24) | ((u32)p[1] << 16) |
                          ((u32)p[2] << 8) | (u32)p[3];
            s32 x = (s32)(w & 0x7FF);          if (x & 0x400) x -= 0x800;
            s32 y = (s32)((w >> 11) & 0x7FF); if (y & 0x400) y -= 0x800;
            s32 z = (s32)((w >> 22) & 0x3FF); if (z & 0x200) z -= 0x400;
            out[0] = (float)x / 1023.0f;
            out[1] = (float)y / 1023.0f;
            out[2] = (float)z / 511.0f;
            out[3] = 1.0f;
            return 1;
        }
        default:
            return 0;
        }
    }
    return 1;
}

static void fetch_one(u32 base, u32 vertex_id, u32 base_index)
{
    vtx_t v;
    for (u32 i = 0; i < 16; i++) {
        rsx_dsp_vertex_attr a;
        rsx_dsp_get_vertex_attr(&g.rsx, i, &a);
        if (a.type && a.size &&
            fetch_attr(i, base, vertex_id, base_index, v.a[i])) continue;
        if (i == 0) { dc.fetch_ok = 0; return; }
        rsx_vertex_fetch_default(&g.rsx, i, v.a[i]);
    }
    push_vert(&v);
}

static void fetch_batches(void)
{
    const u32 base = rsx_dsp_vertex_data_base_offset(&g.rsx);
    for (u32 r = 0; r < dc.n_arr && dc.fetch_ok; r++)
        for (u32 i = 0; i < dc.arr[r].count && dc.fetch_ok; i++)
            fetch_one(base, dc.arr[r].first + i, 0);
    if (!dc.n_idx) return;
    const u32 base_index = rsx_dsp_vertex_data_base_index(&g.rsx);
    rsx_dsp_index_array ia; rsx_dsp_get_index_array(&g.rsx, &ia);
    /* Restart sentinel handling, same rule as the replay harness (RPCS3
     * RSXThread.cpp:398 "if (value == restart) continue" + rsx_methods.h
     * restart_index_enabled()/restart_index()): record a cut, never fetch
     * the phantom vertex. Kill-switch RSX_NO_RESTART shared with the
     * harness for byte-exact A/B. */
    static int s_no_restart = -1;
    if (s_no_restart < 0) s_no_restart = getenv("RSX_NO_RESTART") ? 1 : 0;
    const int restart_en = !s_no_restart && rsx_dsp_restart_index_enabled(&g.rsx, ia.is_u32);
    const u32 restart_val = rsx_dsp_restart_index(&g.rsx);
    for (u32 r = 0; r < dc.n_idx && dc.fetch_ok; r++)
        for (u32 i = 0; i < dc.idx[r].count && dc.fetch_ok; i++) {
            const u32 esz = ia.is_u32 ? 4 : 2;
            const u8* ip = guest_ptr(ia.location, ia.offset + (dc.idx[r].first + i) * esz, esz);
            if (!ip) { dc.fetch_ok = 0; return; }
            const u32 index = ia.is_u32
                ? (((u32)ip[0] << 24) | ((u32)ip[1] << 16) | ((u32)ip[2] << 8) | ip[3])
                : (u32)((ip[0] << 8) | ip[1]);
            if (restart_en && index == restart_val) {
                if (!rsx_restart_cut_push(&dc.cuts, &dc.n_cuts, &dc.cap_cuts,
                                          dc.n_verts)) {
                    dc.fetch_ok = 0;
                    return;
                }
                continue;
            }
            fetch_one(base, index, base_index);
        }
}

static void fetch_batches_hoisted(
    const rsx_vertex_layout_plan* layout, int packed_payload)
{
    for (u32 batch = 0; batch < dc.n_arr && dc.fetch_ok; batch++)
        for (u32 i = 0; i < dc.arr[batch].count && dc.fetch_ok; i++)
            push_compact_ref(dc.arr[batch].first + i, 0);

    if (dc.n_idx && dc.fetch_ok) {
        const u32 base_index = rsx_dsp_vertex_data_base_index(&g.rsx);
        rsx_dsp_index_array index_array;
        rsx_dsp_get_index_array(&g.rsx, &index_array);
        const u32 element_size = index_array.is_u32 ? 4u : 2u;
        static int no_restart = -1;
        if (no_restart < 0)
            no_restart = getenv("RSX_NO_RESTART") ? 1 : 0;
        const int restart_enabled =
            !no_restart &&
            rsx_dsp_restart_index_enabled(&g.rsx, index_array.is_u32);
        const u32 restart_value = rsx_dsp_restart_index(&g.rsx);

        for (u32 batch = 0; batch < dc.n_idx && dc.fetch_ok; batch++) {
            const u32 first = dc.idx[batch].first;
            const u32 count = dc.idx[batch].count;
            const u64 start64 =
                (u64)index_array.offset + (u64)first * element_size;
            const u64 bytes64 = (u64)count * element_size;
            const u8* contiguous = NULL;
            if (count && start64 <= UINT32_MAX &&
                bytes64 <= UINT32_MAX &&
                start64 + bytes64 <= 0x100000000ull) {
                contiguous = guest_ptr(
                    index_array.location, (u32)start64, (u32)bytes64);
            }
            /* The usual case: 16-bit indices in one mapping. */
            u32 done = 0;
            if (contiguous && !index_array.is_u32 && reserve_compact_refs(count)) {
                rsx_vertex_ref* out = dc.refs + dc.n_refs;
                for (; done < count; done++) {
                    u16 be;
                    memcpy(&be, contiguous + (size_t)done * 2u, 2);
                    const u32 index = (u16)((be << 8) | (be >> 8));
                    if (restart_enabled && index == restart_value) break;
                    out->vertex_id = index;
                    out->base_index = base_index;
                    out++;
                }
                dc.n_refs = (u32)(out - dc.refs);
            }
            for (u32 i = done; i < count && dc.fetch_ok; i++) {
                const u32 source_offset =
                    index_array.offset + (first + i) * element_size;
                const u8* source = contiguous
                    ? contiguous + (size_t)i * element_size
                    : guest_ptr(
                        index_array.location, source_offset, element_size);
                if (!source) {
                    dc.fetch_ok = 0;
                    break;
                }
                const u32 index = index_array.is_u32
                    ? (((u32)source[0] << 24) |
                       ((u32)source[1] << 16) |
                       ((u32)source[2] << 8) | source[3])
                    : (u32)((source[0] << 8) | source[1]);
                if (restart_enabled && index == restart_value) {
                    if (!rsx_restart_cut_push(
                            &dc.cuts, &dc.n_cuts, &dc.cap_cuts,
                            dc.n_refs)) {
                        dc.fetch_ok = 0;
                        break;
                    }
                    continue;
                }
                push_compact_ref(index, base_index);
            }
        }
    }

    if (!dc.fetch_ok)
        return;
    dc.n_source_refs = dc.n_refs;
    if (packed_payload && dc.n_refs > 1) {
        u32 unique_refs = dc.n_refs;
        if (rsx_vertex_remap_build(
                &dc.ref_remap, dc.refs, dc.n_refs, &unique_refs)) {
            dc.refs_remapped = unique_refs < dc.n_refs;
            dc.n_refs = unique_refs;
        }
    }
    dc.layout = *layout;
    rsx_vertex_fetch_plan_init(
        &dc.fetch_plan, &g.rsx, layout,
        (rsx_vertex_guest_ptr_fn)g.guest_ptr, g.guest_user);
    rsx_vertex_fetch_plan_set_inline(&dc.fetch_plan, &g.rsx, dc.inl, dc.inl_bytes);
    rsx_vertex_fetch_plan_prepare(&dc.fetch_plan, dc.refs, dc.n_refs);
    for (u32 slot = 0; slot < layout->count; slot++) {
        const u32 attr = layout->attrs[slot];
        if (dc.fetch_plan.attr[attr].desc.frequency >= 2)
            g_ld_divider_fetches += dc.n_refs;
    }
    if (packed_payload) {
        const u64 required = (u64)dc.n_refs * layout->stride;
        if (!reserve_compact_vertices(required)) {
            dc.fetch_ok = 0;
            return;
        }
        if (!rsx_vertex_fetch_many(
                &dc.fetch_plan, dc.refs, dc.n_refs, dc.compact_verts)) {
            dc.fetch_ok = 0;
            return;
        }
    } else {
        /*
         * H and M deliberately retain the complete legacy payload.  With an
         * all-attribute layout, slot order is register order, so the helper
         * writes exactly the original attribute*16 byte offsets.
         */
        if (!reserve_legacy_vertices(dc.n_refs)) {
            dc.fetch_ok = 0;
            return;
        }
        /* Legacy treats an absent ATTR0 as a failed group, even though other
         * absent attributes use their RSX current/default value. */
        if (dc.n_refs &&
            (!dc.fetch_plan.attr[0].desc.type ||
             !dc.fetch_plan.attr[0].desc.size)) {
            dc.fetch_ok = 0;
            return;
        }
        for (u32 i = 0; i < dc.n_refs; i++) {
            if (!rsx_vertex_fetch_one(
                    &dc.fetch_plan, &dc.refs[i],
                    (u8*)&dc.verts[i])) {
                dc.fetch_ok = 0;
                return;
            }
        }
    }
    dc.n_verts = dc.n_refs;
}

static const float* dc_vertex_attr(
    u32 vertex, u32 attr, float fallback[4])
{
    if (!ld_vertex_compact_payload())
        return dc.verts[vertex].a[attr];
    const s8 slot = dc.layout.slot_by_attr[attr];
    if (slot >= 0 && vertex < dc.n_verts)
        return (const float*)(
            dc.compact_verts + (u64)vertex * dc.layout.stride +
            (u32)slot * 16u);
    if (dc.n_immediate && vertex < dc.n_verts)
        return dc.verts[vertex].a[attr];
    memcpy(fallback, dc.fetch_plan.attr[attr].default_value, 16);
    return fallback;
}

/* Diagnostic-only counterpart to dc_vertex_attr().  Compact rendering omits
 * attributes the active vertex program does not read, but the legacy replay
 * fingerprint contains all sixteen RSX attributes.  Re-fetch an omitted,
 * enabled attribute from the original guest reference so a CSV hash compares
 * the producer bytes rather than the two renderers' different upload layouts. */
static const float* dc_vertex_attr_canonical(
    u32 vertex, u32 attr, float fallback[4])
{
    if (dc.n_immediate || !ld_vertex_compact_payload())
        return dc.verts[vertex].a[attr];
    const s8 slot = dc.layout.slot_by_attr[attr];
    if (slot >= 0 && vertex < dc.n_verts)
        return (const float*)(
            dc.compact_verts + (u64)vertex * dc.layout.stride +
            (u32)slot * 16u);

    const rsx_vertex_fetch_attr* fetch = &dc.fetch_plan.attr[attr];
    if (vertex < dc.n_verts && fetch->desc.type && fetch->desc.size &&
        fetch->elem_size) {
        const rsx_vertex_ref* ref = &dc.refs[vertex];
        const u32 element = rsx_vertex_element_index(
            ref->vertex_id, ref->base_index, fetch->desc.frequency,
            (dc.fetch_plan.divider_mask >> attr) & 1u);
        const u64 offset =
            (u64)rsx_dsp_resolve_vertex_offset(dc.fetch_plan.base_offset,
                                               fetch->desc.offset) +
            (u64)element * fetch->stride;
        if (offset <= UINT32_MAX) {
            const u8* source = guest_ptr(
                fetch->desc.location, (u32)offset, fetch->elem_size);
            if (source && rsx_vertex_decode_element(
                    fetch->desc.type, fetch->desc.size,
                    source, fallback))
                return fallback;
        }
    }
    memcpy(fallback, fetch->default_value, 16);
    return fallback;
}

/* primitive ids = raw NV4097 VERTEX_BEGIN_END arg (rsx_dispatch stores it raw;
 * matches the replay harness). These were off by one (4/5/6/7), which dropped
 * EVERY quad/triangle draw through the switch's default: return -> black. */
#define PRIM_TRIANGLES       5
#define PRIM_TRIANGLE_STRIP  6
#define PRIM_TRIANGLE_FAN    7
#define PRIM_QUADS           8

/* Live-draw activity counters (verification: is real geometry flowing, or only
 * clears?). Reported per presented frame in rsx_live_draw_present. */
/* DRAW_ARRAYS/DRAW_INDEX_ARRAY writes are packets. Multiple packets between a
 * single BEGIN/END are deliberately coalesced into one D3D12 DrawInstanced,
 * so comparing packet count directly with executed D3D draws was invalid.
 * Keep two independently balanced ledgers instead:
 *
 *   packets_seen = packets_queued + packets_movie + packets_queue_full
 *   groups_seen  = groups_executed + every group_drop_* outcome
 *
 * An END with no accepted packet is counted separately as groups_empty and is
 * not a render attempt. This makes every early return explicit. */
typedef struct ld_stats {
    unsigned long long packets_seen;
    unsigned long long packets_queued;
    unsigned long long packets_movie;
    unsigned long long packets_queue_full;
    unsigned long long groups_seen;
    unsigned long long groups_empty;
    unsigned long long groups_executed;
    unsigned long long group_drop_fetch;
    unsigned long long group_drop_degenerate;
    unsigned long long group_drop_primitive;
    unsigned long long group_drop_alloc;
    unsigned long long group_drop_pso;
    unsigned long long group_drop_ring;
    unsigned long long group_drop_surface;
    unsigned long long clears;
    unsigned long long clear_drop_surface;
    unsigned long long implicit_depth_clears;
} ld_stats;

static ld_stats g_ld_stats;
static u64 ld_packets_seen(void) { return g_ld_stats.packets_seen; }
static int g_ld_skip_cur;   /* current draw matched LD_SKIP_PSO(_FILE) */
static unsigned long long g_ld_drop_prim_by[16];


void rsx_live_draw_a010_probe_begin(void)
{
    if ((!getenv("RSX_A010_PROBE") &&
         !getenv("RSX_A010_SURFACE_DUMP")) || !g.ready)
        return;
    /*
     * Targeted surface readbacks submit and fence the open D3D12 list. When
     * surface capture alone is requested, defer that cost until AUTH confirms
     * that both the character palette and verified camera are synchronized.
     * Explicit RSX_A010_PROBE retains its scene-open diagnostic behavior.
     */
    if (!getenv("RSX_A010_PROBE") &&
        LD_READ_FLAG(g_yz_a010_reference_camera_active) == 0)
        return;
    if (g_yz_runtime_config.a010_start_reference) {
        /* Deterministic visual-verification camera derived from the shipped
         * cam_Came_000_002.cmt frame 612. Install it on the RSX thread as soon
         * as the a010 probe opens so a later blocked PPU scene update cannot
         * prevent the reference matrix from reaching the first world draws. */
        static const float reference_matrix_612[16] = {
             3.18890834f,   -0.000270011135f,  0.08452246f,   5.81511511f,
            -0.0102274104f,  5.65674844f,      0.403935942f, -18.5085361f,
             0.0264371686f,  0.0712562195f,   -0.997207931f,  9.99292802f,
             0.0264345249f,  0.0712490938f,   -0.99710821f,  10.0919287f,
        };
        static const float reference_matrix_874[16] = {
             6.80647601f,   -0.00327668415f,  0.611324803f, -36.9135075f,
             0.00523179535f, 12.1491076f,     0.00686819648f, -38.8146474f,
             0.0894642733f,  0.000524588748f,-0.996090306f, -11.7467763f,
             0.0894553268f,  0.000524536289f,-0.995990697f, -11.6456016f,
        };
        const float* reference_matrix =
            g_yz_runtime_config.a010_reference_874
                ? reference_matrix_874 : reference_matrix_612;
        rsx_live_draw_set_a010_camera_matrix(reference_matrix);
    }
    CreateDirectoryA("scratch\\a010_probe", NULL);
    g_ld_a010_probe_start_frame = g_ld_frames;
    g_ld_a010_probe_sample = 0;
    g_ld_a010_probe_touched = 0;
    InterlockedExchange(&g_ld_a010_world_ready, 0);
    InterlockedExchange(&g_ld_a010_probe_active, 1);
    fprintf(stderr,
            "[a010-probe] BEGIN live_frame=%u surfaces=%u packets=%llu groups=%llu\n",
            g_ld_frames, g.n_surfaces, g_ld_stats.packets_seen,
            g_ld_stats.groups_seen);
    fflush(stderr);
}

int rsx_live_draw_a010_probe_active(void)
{
    return LD_READ_FLAG(g_ld_a010_probe_active) != 0;
}

int rsx_live_draw_a010_world_ready(void)
{
    return LD_READ_FLAG(g_ld_a010_world_ready) != 0;
}

static unsigned long long ld_groups_accounted(void)
{
    return g_ld_stats.groups_executed + g_ld_stats.group_drop_fetch +
           g_ld_stats.group_drop_degenerate + g_ld_stats.group_drop_primitive +
           g_ld_stats.group_drop_alloc + g_ld_stats.group_drop_pso +
           g_ld_stats.group_drop_ring + g_ld_stats.group_drop_surface;
}

#if defined(YZ_PERF_PROFILE)
static double ld_profile_ticks_ms(u64 ticks)
{
    return g_ld_profile.qpc_frequency
        ? (double)ticks * 1000.0 / (double)g_ld_profile.qpc_frequency
        : 0.0;
}

static void ld_profile_present(u32 frame)
{
    const LONGLONG now = ld_profile_qpc();
    const double frame_ms = ld_profile_ticks_ms(
        (u64)(now - g_ld_profile.previous_present_qpc));
    const ld_profile_counts* total = &g_ld_profile.total;
    const ld_profile_counts* previous = &g_ld_profile.previous;
#define LD_PROFILE_DELTA(field) (total->field - previous->field)
    const u64 packets =
        g_ld_stats.packets_seen - g_ld_profile.previous_packets;
    const u64 groups =
        g_ld_stats.groups_seen - g_ld_profile.previous_groups;
    const u64 executed =
        g_ld_stats.groups_executed - g_ld_profile.previous_executed;
    const u64 evictions =
        g_ld_texture_cache_evictions - g_ld_profile.previous_evictions;
    const u64 refreshes =
        g_ld_vtex_refreshes - g_ld_profile.previous_refreshes;
    const u64 used_attribute_draws =
        LD_PROFILE_DELTA(used_attribute_draws);
    const double used_attribute_average = used_attribute_draws
        ? (double)LD_PROFILE_DELTA(used_attribute_sum) /
              (double)used_attribute_draws
        : 0.0;
    const int compile_free =
        LD_PROFILE_DELTA(vs_compile_calls) == 0 &&
        LD_PROFILE_DELTA(ps_compile_calls) == 0;
    g_ld_profile.measured_frames++;
    g_ld_profile.total_frame_ms += frame_ms;
    if (compile_free) {
        g_ld_profile.compile_free_frames++;
        g_ld_profile.compile_free_frame_ms += frame_ms;
    }
    /*
     * The two matched visual-validation windows are deliberately small.
     * Emit one aggregate line per presented frame there so an improvement
     * below the generic 250 ms slow-frame threshold remains measurable.
     * Scene identity is still established by the run driver's asset marker
     * and screenshots; these values are only run-local capture locators.
     */
    const int matched_window =
        (frame >= 2240u && frame <= 2300u) ||
        (frame >= 4800u && frame <= 4900u);
    const int emit =
        frame <= 16u || matched_window || (frame & 63u) == 0u ||
        frame_ms >= 250.0 ||
        LD_PROFILE_DELTA(pso_misses) != 0 ||
        LD_PROFILE_DELTA(pso_full) != 0 ||
        LD_PROFILE_DELTA(flush_reason[LD_FLUSH_VERTEX_RING]) != 0 ||
        LD_PROFILE_DELTA(flush_reason[LD_FLUSH_RETIRE_QUEUE]) != 0 ||
        LD_PROFILE_DELTA(
            flush_reason[LD_FLUSH_PIXEL_CONSTANT_RING]) != 0 ||
        LD_PROFILE_DELTA(ps_constant_capacity_failures) != 0;

    if (emit) {
        DXGI_QUERY_VIDEO_MEMORY_INFO memory = {0};
        if (g_ld_profile.adapter)
            g_ld_profile.adapter->lpVtbl->QueryVideoMemoryInfo(
                g_ld_profile.adapter, 0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL,
                &memory);
        fprintf(stderr,
                "[rsx-perf] frame=%u dt_ms=%.3f "
                "pso{look=%llu hit=%llu miss=%llu miss_total=%llu "
                "probes=%llu full=%llu cached=%u capacity=%u mem_kb=%.1f} "
                "reject{requests=%llu unique=%u "
                "world=%llu/%u character=%llu/%u "
                "ui=%llu/%u other=%llu/%u} "
                "hlsl{vs_lookup=%llu vs_hit=%llu vs_compile=%llu "
                "vs_new=%llu vs_unique=%u ps_lookup=%llu ps_hit=%llu "
                "ps_compile=%llu ps_new=%llu ps_unique=%u} "
                "time_ms{decompile=%.3f vs_compile=%.3f ps_compile=%.3f "
                "create_pso=%.3f flush=%.3f fence=%.3f draw_cpu=%.3f} "
                "vertex{path=%s used_avg=%.3f used_draws=%llu used_max=%u "
                "legacy_mb=%.3f actual_mb=%.3f fetch_pack_ms=%.3f} "
                "vb_sync{flushes=%llu flush_ms=%.3f wait_ms=%.3f} "
                "frame{compile_free=%u} "
                "draw{packets=%llu groups=%llu exec=%llu "
                "input_v=%llu expanded_v=%llu vb_mb=%.3f} "
                "flush{present=%llu ref=%llu vb=%llu retire=%llu "
                "movie=%llu movie_present=%llu readback=%llu} "
                "tex{cached=%u evict=%llu refresh=%llu upload_mb=%.3f "
                "decode=%llu decode_ms=%.3f upload_hi_mb=%.3f "
                "retired_hi=%u} "
                "rings{vb_hi_mb=%.3f upload_total_hi_mb=%.3f "
                "vb_total_hi_mb=%.3f retired_total_hi=%u} "
                "vram{usage_mb=%.1f budget_mb=%.1f reservation_mb=%.1f}\n",
                frame, frame_ms,
                (unsigned long long)LD_PROFILE_DELTA(pso_lookups),
                (unsigned long long)LD_PROFILE_DELTA(pso_hits),
                (unsigned long long)LD_PROFILE_DELTA(pso_misses),
                (unsigned long long)total->pso_misses,
                (unsigned long long)LD_PROFILE_DELTA(pso_probes),
                (unsigned long long)LD_PROFILE_DELTA(pso_full),
                g.n_psos,
                MAX_PSOS,
                (double)sizeof(g.psos) / 1024.0,
                (unsigned long long)total->pso_full,
                g_ld_profile.n_rejected_pso_keys,
                (unsigned long long)
                    g_ld_profile.rejected_pso_requests[LD_REJECT_WORLD],
                g_ld_profile.rejected_pso_unique[LD_REJECT_WORLD],
                (unsigned long long)
                    g_ld_profile.rejected_pso_requests[LD_REJECT_CHARACTER],
                g_ld_profile.rejected_pso_unique[LD_REJECT_CHARACTER],
                (unsigned long long)
                    g_ld_profile.rejected_pso_requests[LD_REJECT_UI],
                g_ld_profile.rejected_pso_unique[LD_REJECT_UI],
                (unsigned long long)
                    g_ld_profile.rejected_pso_requests[LD_REJECT_OTHER],
                g_ld_profile.rejected_pso_unique[LD_REJECT_OTHER],
                (unsigned long long)LD_PROFILE_DELTA(vs_blob_lookups),
                (unsigned long long)LD_PROFILE_DELTA(vs_blob_hits),
                (unsigned long long)LD_PROFILE_DELTA(vs_compile_calls),
                (unsigned long long)LD_PROFILE_DELTA(vs_unique),
                g_ld_profile.n_vs_hashes,
                (unsigned long long)LD_PROFILE_DELTA(ps_blob_lookups),
                (unsigned long long)LD_PROFILE_DELTA(ps_blob_hits),
                (unsigned long long)LD_PROFILE_DELTA(ps_compile_calls),
                (unsigned long long)LD_PROFILE_DELTA(ps_unique),
                g_ld_profile.n_ps_hashes,
                ld_profile_ticks_ms(LD_PROFILE_DELTA(decompile_qpc)),
                ld_profile_ticks_ms(LD_PROFILE_DELTA(vs_compile_qpc)),
                ld_profile_ticks_ms(LD_PROFILE_DELTA(ps_compile_qpc)),
                ld_profile_ticks_ms(LD_PROFILE_DELTA(create_pso_qpc)),
                ld_profile_ticks_ms(LD_PROFILE_DELTA(flush_qpc)),
                ld_profile_ticks_ms(LD_PROFILE_DELTA(fence_wait_qpc)),
                ld_profile_ticks_ms(LD_PROFILE_DELTA(sink_end_qpc)),
                ld_vertex_mode_name(),
                used_attribute_average,
                (unsigned long long)used_attribute_draws,
                g_ld_profile.frame_used_attribute_max,
                (double)LD_PROFILE_DELTA(legacy_vertex_upload_bytes) /
                    (1024.0 * 1024.0),
                (double)LD_PROFILE_DELTA(vertex_upload_bytes) /
                    (1024.0 * 1024.0),
                ld_profile_ticks_ms(
                    LD_PROFILE_DELTA(vertex_fetch_pack_qpc)),
                (unsigned long long)
                    LD_PROFILE_DELTA(
                        flush_reason[LD_FLUSH_VERTEX_RING]),
                ld_profile_ticks_ms(
                    LD_PROFILE_DELTA(
                        flush_reason_qpc[LD_FLUSH_VERTEX_RING])),
                ld_profile_ticks_ms(
                    LD_PROFILE_DELTA(
                        fence_reason_qpc[LD_FLUSH_VERTEX_RING])),
                compile_free ? 1u : 0u,
                (unsigned long long)packets,
                (unsigned long long)groups,
                (unsigned long long)executed,
                (unsigned long long)LD_PROFILE_DELTA(input_vertices),
                (unsigned long long)LD_PROFILE_DELTA(expanded_vertices),
                (double)LD_PROFILE_DELTA(vertex_upload_bytes) /
                    (1024.0 * 1024.0),
                (unsigned long long)
                    LD_PROFILE_DELTA(flush_reason[LD_FLUSH_PRESENT]),
                (unsigned long long)
                    LD_PROFILE_DELTA(flush_reason[LD_FLUSH_GUEST_REFERENCE]),
                (unsigned long long)
                    LD_PROFILE_DELTA(flush_reason[LD_FLUSH_VERTEX_RING]),
                (unsigned long long)
                    LD_PROFILE_DELTA(flush_reason[LD_FLUSH_RETIRE_QUEUE]),
                (unsigned long long)
                    LD_PROFILE_DELTA(flush_reason[LD_FLUSH_MOVIE]),
                (unsigned long long)
                    LD_PROFILE_DELTA(flush_reason[LD_FLUSH_MOVIE_PRESENT]),
                (unsigned long long)
                    LD_PROFILE_DELTA(flush_reason[LD_FLUSH_READBACK]),
                g.n_textures,
                (unsigned long long)evictions,
                (unsigned long long)refreshes,
                (double)LD_PROFILE_DELTA(texture_upload_bytes) /
                    (1024.0 * 1024.0),
                (unsigned long long)
                    LD_PROFILE_DELTA(texture_decode_calls),
                ld_profile_ticks_ms(
                    LD_PROFILE_DELTA(texture_decode_qpc)),
                (double)g_ld_profile.frame_upload_high /
                    (1024.0 * 1024.0),
                g_ld_profile.frame_retired_high,
                (double)g_ld_profile.frame_vb_high /
                    (1024.0 * 1024.0),
                (double)g_ld_profile.total_upload_high /
                    (1024.0 * 1024.0),
                (double)g_ld_profile.total_vb_high /
                    (1024.0 * 1024.0),
                g_ld_profile.total_retired_high,
                (double)memory.CurrentUsage / (1024.0 * 1024.0),
                (double)memory.Budget / (1024.0 * 1024.0),
                (double)memory.CurrentReservation / (1024.0 * 1024.0));
        fprintf(stderr,
                "[shader-cache-perf] frame=%u "
                "vs{count=%u capacity=%u lookups=%llu hits=%llu "
                "misses=%llu inserts=%llu full_rejects=%llu "
                "compile_calls=%llu lookup_ms=%.3f compile_ms=%.3f "
                "post2048_distinct=%llu post2048_repeats=%llu "
                "source_bytes=%llu blob_bytes=%llu} "
                "ps{count=%u capacity=%u lookups=%llu hits=%llu "
                "misses=%llu inserts=%llu full_rejects=%llu "
                "compile_calls=%llu lookup_ms=%.3f compile_ms=%.3f "
                "post2048_distinct=%llu post2048_repeats=%llu "
                "source_bytes=%llu blob_bytes=%llu}\n",
                frame,
                g.vs_blobs.count, MAX_SHADER_BLOBS,
                (unsigned long long)total->vs_blob_lookups,
                (unsigned long long)total->vs_blob_hits,
                (unsigned long long)total->vs_blob_misses,
                (unsigned long long)total->vs_blob_inserts,
                (unsigned long long)total->vs_blob_full_rejects,
                (unsigned long long)total->vs_compile_calls,
                ld_profile_ticks_ms(total->vs_blob_lookup_qpc),
                ld_profile_ticks_ms(total->vs_compile_qpc),
                (unsigned long long)total->vs_post_boundary_distinct,
                (unsigned long long)total->vs_post_boundary_repeats,
                (unsigned long long)g.vs_blobs.retained_source_bytes,
                (unsigned long long)g.vs_blobs.retained_blob_bytes,
                g.ps_blobs.count, MAX_SHADER_BLOBS,
                (unsigned long long)total->ps_blob_lookups,
                (unsigned long long)total->ps_blob_hits,
                (unsigned long long)total->ps_blob_misses,
                (unsigned long long)total->ps_blob_inserts,
                (unsigned long long)total->ps_blob_full_rejects,
                (unsigned long long)total->ps_compile_calls,
                ld_profile_ticks_ms(total->ps_blob_lookup_qpc),
                ld_profile_ticks_ms(total->ps_compile_qpc),
                (unsigned long long)total->ps_post_boundary_distinct,
                (unsigned long long)total->ps_post_boundary_repeats,
                 (unsigned long long)g.ps_blobs.retained_source_bytes,
                 (unsigned long long)g.ps_blobs.retained_blob_bytes);
        const u32 collapsed_by_constants =
            g_ld_profile.n_ps_constant_specialized_hashes >=
                    g_ld_profile.n_ps_canonical_hashes
                ? g_ld_profile.n_ps_constant_specialized_hashes -
                      g_ld_profile.n_ps_canonical_hashes
                : 0;
        const u32 collapsed_by_alpha =
            g_ld_profile.n_ps_exact_source_hashes >=
                    g_ld_profile.n_ps_constant_specialized_hashes
                ? g_ld_profile.n_ps_exact_source_hashes -
                      g_ld_profile.n_ps_constant_specialized_hashes
                : 0;
        fprintf(
            stderr,
            "[fp-constant-perf] frame=%u mode=%s "
            "variants{exact_source=%u constant_specialized=%u "
            "canonical=%u collapsed_constants=%u collapsed_alpha=%u "
            "tracking_overflow=%llu} "
            "cb{allocations=%llu upload_bytes=%llu upload_ms=%.3f "
            "ring_used=%u ring_capacity=%u capacity_failures=%llu "
            "flushes=%llu flush_ms=%.3f wait_ms=%.3f}\n",
            frame, ld_fp_constant_mode_name(),
            g_ld_profile.n_ps_exact_source_hashes,
            g_ld_profile.n_ps_constant_specialized_hashes,
            g_ld_profile.n_ps_canonical_hashes,
            collapsed_by_constants, collapsed_by_alpha,
            (unsigned long long)
                g_ld_profile.ps_variant_tracking_overflow,
            (unsigned long long)
                LD_PROFILE_DELTA(ps_constant_allocations),
            (unsigned long long)
                LD_PROFILE_DELTA(ps_constant_upload_bytes),
            ld_profile_ticks_ms(
                LD_PROFILE_DELTA(ps_constant_upload_qpc)),
            g.ps_cb_used, PS_CB_RING_BYTES,
            (unsigned long long)
                LD_PROFILE_DELTA(ps_constant_capacity_failures),
            (unsigned long long)LD_PROFILE_DELTA(
                flush_reason[LD_FLUSH_PIXEL_CONSTANT_RING]),
            ld_profile_ticks_ms(LD_PROFILE_DELTA(
                flush_reason_qpc[LD_FLUSH_PIXEL_CONSTANT_RING])),
            ld_profile_ticks_ms(LD_PROFILE_DELTA(
                fence_reason_qpc[LD_FLUSH_PIXEL_CONSTANT_RING])));
        fflush(stderr);
    }

    g_ld_profile.previous = g_ld_profile.total;
    g_ld_profile.previous_packets = g_ld_stats.packets_seen;
    g_ld_profile.previous_groups = g_ld_stats.groups_seen;
    g_ld_profile.previous_executed = g_ld_stats.groups_executed;
    g_ld_profile.previous_evictions = g_ld_texture_cache_evictions;
    g_ld_profile.previous_refreshes = g_ld_vtex_refreshes;
    g_ld_profile.previous_present_qpc = now;
    g_ld_profile.frame_upload_high = 0;
    g_ld_profile.frame_vb_high = 0;
    g_ld_profile.frame_retired_high = 0;
    g_ld_profile.frame_used_attribute_max = 0;
#undef LD_PROFILE_DELTA
}
#endif

static int ld_target_trace_enabled(void)
{
    static int enabled = -1;
    if (enabled < 0) enabled = getenv("RSX_TARGET_TRACE") ? 1 : 0;
    return enabled;
}

static void ld_trace_target(const char* event, u32 target, u32 mask)
{
    if (!ld_target_trace_enabled()) return;
    rsx_dsp_surface sf;
    rsx_dsp_get_surface(&g.rsx, &sf);
    fprintf(stderr,
            "[rsx-target] frame=%u event=%s target=%u loc=%u off=0x%08X "
            "fmt=0x%X pitch=%u clip=%u,%u+%ux%u mask=0x%02X\n",
            g_ld_frames, event, target, sf.color_location[0], sf.color_offset[0],
            sf.color_format, sf.color_pitch[0], sf.clip_x, sf.clip_y,
            sf.clip_w, sf.clip_h, mask);
}

/* Movie mode: while a host-decoded movie owns the window
 * (rsx_live_draw_present_rgba), do not make the default boot process the
 * guest's otherwise invisible RSX stream.  That experiment materially changes
 * CRI/movie handoff scheduling and regressed the proven title/menu path.
 * RSX_MOVIE_TRACK keeps the state-tracking experiment available for a
 * focused post-movie A/B once the transition itself is deterministic. */
static volatile int g_ld_movie_mode = 0;
static int g_ld_movie_track_rsx = -1;
static int g_ld_movie_composite_ui = -1;

#if defined(YZ_PERF_PROFILE)
static int ld_vp_has_indexed_constants(const u8* ucode, u32 instrs)
{
    for (u32 i = 0; i < instrs; i++) {
        const u8* p = ucode + i * 16u + 12u;
        const u32 d3 = (u32)p[0] | ((u32)p[1] << 8) |
                       ((u32)p[2] << 16) | ((u32)p[3] << 24);
        if ((d3 >> 1) & 1u)
            return 1;
    }
    return 0;
}

static ld_reject_class ld_classify_rejected_pso(u32 target)
{
    const u32 start = g_ld_current_pso.vp_start;
    const u8* vp_uc = start < RSX_DSP_VP_INSTR
        ? (const u8*)(g.rsx.vp + start * 4)
        : NULL;
    if (vp_uc && ld_vp_has_indexed_constants(
            vp_uc, g_ld_current_pso.vp_instrs))
        return LD_REJECT_CHARACTER;

    render_state_t rs;
    decode_render_state(&rs);
    if (target < g.n_surfaces) {
        const surface_t* surface = &g.surfaces[target];
        int scanout = 0;
        for (u32 i = 0; i < 8; i++) {
            const display_buffer_t* display = &g.display_buffers[i];
            if (display->valid &&
                display->location == surface->location &&
                display->offset == surface->offset) {
                scanout = 1;
                break;
            }
        }
        if (scanout && !rs.depth_test && rs.blend_enable)
            return LD_REJECT_UI;
        if (rs.depth_test ||
            surface->offset == 0x00E40000u ||
            surface->offset == 0x01800000u)
            return LD_REJECT_WORLD;
    }
    return LD_REJECT_OTHER;
}

static void ld_profile_note_rejected_pso(void)
{
    if (!g_ld_current_pso.valid || g.n_psos < MAX_PSOS)
        return;

    rsx_dsp_surface rsx_surface;
    rsx_dsp_get_surface(&g.rsx, &rsx_surface);
    u32 target = LD_INVALID_SURFACE;
    for (u32 i = 0; i < g.n_surfaces; i++) {
        if (g.surfaces[i].location == rsx_surface.color_location[0] &&
            g.surfaces[i].offset == rsx_surface.color_offset[0]) {
            target = i;
            break;
        }
    }
    const ld_reject_class draw_class = ld_classify_rejected_pso(target);
    const u8 class_bit = (u8)(1u << (u32)draw_class);
    g_ld_profile.rejected_pso_requests[draw_class]++;

    u32 key_index = g_ld_profile.n_rejected_pso_keys;
    for (u32 i = 0; i < g_ld_profile.n_rejected_pso_keys; i++) {
        if (g_ld_profile.rejected_pso_keys[i] ==
            g_ld_current_pso.key) {
            key_index = i;
            break;
        }
    }
    if (key_index == g_ld_profile.n_rejected_pso_keys) {
        if (key_index >= MAX_REJECTED_PSO_KEYS)
            return;
        g_ld_profile.rejected_pso_keys[key_index] =
            g_ld_current_pso.key;
        g_ld_profile.rejected_pso_class_masks[key_index] = 0;
        g_ld_profile.n_rejected_pso_keys++;
    }
    if (!(g_ld_profile.rejected_pso_class_masks[key_index] & class_bit)) {
        g_ld_profile.rejected_pso_class_masks[key_index] |= class_bit;
        g_ld_profile.rejected_pso_unique[draw_class]++;
    }

    if (!g_ld_profile.first_pso_full_frame) {
        g_ld_profile.first_pso_full_frame = g_ld_frames;
        const u32 surface_offset = target < g.n_surfaces
            ? g.surfaces[target].offset
            : 0;
        fprintf(stderr,
                "[pso-capacity] reached count=%u capacity=%u "
                "movie=%d orphanage_world_ready=%d "
                "first_rejected_key=%016llx class=%u "
                "surface=0x%08X frame_locator=%u\n",
                g.n_psos, MAX_PSOS, g_ld_movie_mode,
                LD_READ_FLAG(g_ld_a010_world_ready) != 0,
                (unsigned long long)g_ld_current_pso.key,
                (u32)draw_class, surface_offset, g_ld_frames);
        fflush(stderr);
    }
}
#endif

static int ld_movie_composite_ui_enabled(void)
{
    if (g_ld_movie_composite_ui < 0)
        g_ld_movie_composite_ui = getenv("RSX_MOVIE_COMPOSITE_UI") ? 1 : 0;
    return g_ld_movie_composite_ui;
}

static void ld_movie_reset_rings(void)
{
    g.vb_used = 0;
    g.ib_used = 0;
    g.cb_used = 0; g_ld_ring_epoch++;
    g.ps_cb_used = 0; g_ld_ring_epoch++;
    g.srv_ring_used = 0; g_ld_ring_epoch++;
    g.smp_ring_used = 0;
    g.depth_cleared = 0;
}

static int ld_movie_overlay_ensure(void)
{
    if (g.movie_upload && g.movie_upload_mapped &&
        g.movie_overlay_readback && g.movie_overlay_rgba &&
        g.movie_overlay_mask)
        return 1;

    g.movie_overlay_pitch = (g.width * 4 + 255) & ~255u;
    const UINT64 rb_size = (UINT64)g.movie_overlay_pitch * g.height;
    D3D12_HEAP_PROPERTIES hp = {0};
    D3D12_RESOURCE_DESC bd = {0};
    hp.Type = D3D12_HEAP_TYPE_READBACK;
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    bd.Width = rb_size;
    bd.Height = 1;
    bd.DepthOrArraySize = 1;
    bd.MipLevels = 1;
    bd.Format = DXGI_FORMAT_UNKNOWN;
    bd.SampleDesc.Count = 1;
    bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (FAILED(g.dev->lpVtbl->CreateCommittedResource(
            g.dev, &hp, D3D12_HEAP_FLAG_NONE, &bd,
            D3D12_RESOURCE_STATE_COPY_DEST, NULL,
            &IID_ID3D12Resource, (void**)&g.movie_overlay_readback))) {
        fprintf(stderr, "[movie-ui] readback allocation failed\n");
        return 0;
    }
    g.movie_overlay_rgba = (u8*)malloc((size_t)g.width * g.height * 4);
    g.movie_overlay_mask = (u8*)malloc((size_t)g.width * g.height);
    if (!g.movie_overlay_rgba || !g.movie_overlay_mask) {
        free(g.movie_overlay_rgba);
        free(g.movie_overlay_mask);
        g.movie_overlay_rgba = NULL;
        g.movie_overlay_mask = NULL;
        g.movie_overlay_readback->lpVtbl->Release(g.movie_overlay_readback);
        g.movie_overlay_readback = NULL;
        fprintf(stderr, "[movie-ui] CPU overlay allocation failed\n");
        return 0;
    }

    /* Do not reuse the general guest upload ring for host frames. Guest draw
     * commands recorded between flips can still reference that memory; a
     * dedicated upload buffer lets host presentation append to the same
     * command list without a second fence/wait on every movie frame. */
    hp.Type = D3D12_HEAP_TYPE_UPLOAD;
    if (FAILED(g.dev->lpVtbl->CreateCommittedResource(
            g.dev, &hp, D3D12_HEAP_FLAG_NONE, &bd,
            D3D12_RESOURCE_STATE_GENERIC_READ, NULL,
            &IID_ID3D12Resource, (void**)&g.movie_upload))) {
        free(g.movie_overlay_rgba);
        free(g.movie_overlay_mask);
        g.movie_overlay_rgba = NULL;
        g.movie_overlay_mask = NULL;
        g.movie_overlay_readback->lpVtbl->Release(g.movie_overlay_readback);
        g.movie_overlay_readback = NULL;
        fprintf(stderr, "[movie-ui] host upload allocation failed\n");
        return 0;
    }
    D3D12_RANGE no_read = {0, 0};
    if (FAILED(g.movie_upload->lpVtbl->Map(
            g.movie_upload, 0, &no_read, (void**)&g.movie_upload_mapped))) {
        g.movie_upload->lpVtbl->Release(g.movie_upload);
        g.movie_upload = NULL;
        free(g.movie_overlay_rgba);
        free(g.movie_overlay_mask);
        g.movie_overlay_rgba = NULL;
        g.movie_overlay_mask = NULL;
        g.movie_overlay_readback->lpVtbl->Release(g.movie_overlay_readback);
        g.movie_overlay_readback = NULL;
        fprintf(stderr, "[movie-ui] host upload map failed\n");
        return 0;
    }
    return 1;
}

/* Start movies from a known transparent guest surface. This removes the stale
 * pre-movie frame before the game begins drawing captions, while leaving the
 * swap chain entirely owned by the 30 Hz host presenter. */
static void ld_movie_overlay_begin(void)
{
    g.movie_overlay_valid = 0;
    g.movie_overlay_frames = 0;
    if (!ld_movie_overlay_ensure()) return;

    ld_flush(LD_FLUSH_MOVIE);
    const float transparent[4] = {0, 0, 0, 0};
    for (u32 i = 0; i < g.n_surfaces; i++) {
        g.list->lpVtbl->ClearRenderTargetView(
            g.list, rtv_handle(LD_SWAP_BUFFERS + i), transparent, 0, NULL);
        ld_surface_note_write(i, LD_SURFACE_WRITE_OTHER);
    }
    if (g.n_surfaces) ld_flush(LD_FLUSH_MOVIE);
    ld_movie_reset_rings();
    fprintf(stderr, "[movie-ui] compositor armed (%ux%u, %u guest surfaces)\n",
            g.width, g.height, g.n_surfaces);
    fflush(stderr);
}

/* Capture the guest's latest offscreen result without presenting it. The
 * guest target is not a true transparent overlay: depending on the auth
 * sequence it can contain black, a fade, or a complete rendered scene.
 * Extract only low-saturation bright glyphs from the subtitle-safe lower band
 * and synthesize a small dark outline. The decoded movie therefore remains the
 * background even when the guest rendered an opaque full-screen image. */
static void ld_movie_capture_overlay(void)
{
    if (!ld_movie_overlay_ensure()) return;
    const u32 target = current_surface();
    if (target == LD_INVALID_SURFACE) {
        g.movie_overlay_valid = 0;
        return;
    }
    ID3D12Resource* rt = g.surfaces[target].tex;
    D3D12_RESOURCE_BARRIER b = {0};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = rt;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);

    D3D12_TEXTURE_COPY_LOCATION src = {0}, dst = {0};
    src.pResource = rt;
    src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    dst.pResource = g.movie_overlay_readback;
    dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    dst.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    dst.PlacedFootprint.Footprint.Width = g.width;
    dst.PlacedFootprint.Footprint.Height = g.height;
    dst.PlacedFootprint.Footprint.Depth = 1;
    dst.PlacedFootprint.Footprint.RowPitch = g.movie_overlay_pitch;
    g.list->lpVtbl->CopyTextureRegion(g.list, &dst, 0, 0, 0, &src, NULL);

    b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);
    ld_flush(LD_FLUSH_MOVIE);

    const SIZE_T rb_size = (SIZE_T)g.movie_overlay_pitch * g.height;
    u8* mapped = NULL;
    D3D12_RANGE rr = {0, rb_size};
    if (FAILED(g.movie_overlay_readback->lpVtbl->Map(
            g.movie_overlay_readback, 0, &rr, (void**)&mapped))) {
        g.movie_overlay_valid = 0;
        return;
    }
    for (u32 y = 0; y < g.height; y++)
        memcpy(g.movie_overlay_rgba + (size_t)y * g.width * 4,
               mapped + (size_t)y * g.movie_overlay_pitch,
               (size_t)g.width * 4);
    D3D12_RANGE wr = {0, 0};
    g.movie_overlay_readback->lpVtbl->Unmap(
        g.movie_overlay_readback, 0, &wr);

    const u64 total = (u64)g.width * g.height;
    const u32 band_y0 = g.height * 52 / 100;
    const u32 band_y1 = g.height * 96 / 100;
    const u32 band_x0 = g.width * 5 / 100;
    const u32 band_x1 = g.width * 95 / 100;
    const u64 band_pixels =
        (u64)(band_y1 - band_y0) * (band_x1 - band_x0);
    u64 glyph_pixels = 0;
    memset(g.movie_overlay_mask, 0, (size_t)total);

    for (u32 y = band_y0; y < band_y1; y++) {
        for (u32 x = band_x0; x < band_x1; x++) {
            const u64 i = (u64)y * g.width + x;
            const u8* p = g.movie_overlay_rgba + i * 4;
            const int hi = p[0] > p[1]
                ? (p[0] > p[2] ? p[0] : p[2])
                : (p[1] > p[2] ? p[1] : p[2]);
            const int lo = p[0] < p[1]
                ? (p[0] < p[2] ? p[0] : p[2])
                : (p[1] < p[2] ? p[1] : p[2]);
            if (hi < 145 || hi - lo > 52)
                continue;
            int coverage = (hi - 96) * 255 / 159;
            if (coverage < 64) coverage = 64;
            if (coverage > 255) coverage = 255;
            g.movie_overlay_mask[i] = (u8)coverage;
            glyph_pixels++;
        }
    }

    /* A value of 1 denotes the synthetic outline; 64..255 are glyph
     * coverage. Work from a copy condition (>=64) so dilation does not grow
     * recursively. */
    if (glyph_pixels >= 8 && glyph_pixels < band_pixels / 6) {
        for (u32 y = band_y0; y < band_y1; y++) {
            for (u32 x = band_x0; x < band_x1; x++) {
                const u64 i = (u64)y * g.width + x;
                if (g.movie_overlay_mask[i] < 64)
                    continue;
                const u32 ya = y > 1 ? y - 2 : 0;
                const u32 yb = y + 2 < g.height ? y + 2 : g.height - 1;
                const u32 xa = x > 1 ? x - 2 : 0;
                const u32 xb = x + 2 < g.width ? x + 2 : g.width - 1;
                for (u32 oy = ya; oy <= yb; oy++)
                    for (u32 ox = xa; ox <= xb; ox++) {
                        u8* m = &g.movie_overlay_mask[(u64)oy * g.width + ox];
                        if (!*m) *m = 1;
                    }
            }
        }
    }
    g.movie_overlay_valid =
        glyph_pixels >= 8 && glyph_pixels < band_pixels / 6;
    g.movie_overlay_frames++;
    if (g.movie_overlay_frames <= 16 ||
        (g.movie_overlay_frames & 63) == 0 ||
        (!g.movie_overlay_valid && glyph_pixels)) {
        fprintf(stderr,
                "[movie-ui] overlay=%llu glyphs=%llu/%llu %s\n",
                (unsigned long long)g.movie_overlay_frames,
                (unsigned long long)glyph_pixels,
                (unsigned long long)band_pixels,
                g.movie_overlay_valid ? "accepted" : "rejected");
        fflush(stderr);
    }

    /* A guest flip still marks a new texture-generation boundary even though
     * the guest surface is not sent to the swap chain. */
    g_ld_frames++;
    ld_movie_reset_rings();
}

static void sink_begin(void* u, const rsx_dispatch* r, u32 prim) { (void)u; (void)r; (void)prim; dc_reset(); }
/* Immediate positions latch the current attribute values at that point in the
 * stream. Their payload is independent of array formats and guest addresses.
 * Keep a bounded complete group; never draw a truncated allocation prefix. */
static void sink_immediate_vertex(void* user,const rsx_dispatch* r)
{
    (void)user;g_ld_stats.packets_seen++;
    if(g_ld_movie_mode && !ld_movie_composite_ui_enabled()) {g_ld_stats.packets_movie++;return;}
    dc.n_packets++;
    if(!dc.fetch_ok)return;
    if(dc.n_immediate>=4096u) {dc.fetch_ok=0;return;}
    vtx_t vertex;
    for(u32 attr=0;attr<16;attr++) {
        rsx_dsp_vertex_default(r,attr,vertex.a[attr]);
        const u32 base=(0x1C00u+attr*16u)>>2;
        if(r->seen[base] || r->seen[base+1] || r->seen[base+2] || r->seen[base+3])
            memcpy(vertex.a[attr],r->regs+base,16);
    }
    push_vert(&vertex);
    if(dc.fetch_ok) {dc.n_immediate++;g_ld_stats.packets_queued++;}
}
static void sink_draw_arrays(void* u, const rsx_dispatch* r, u32 first, u32 count)
{
    (void)u; (void)r; g_ld_stats.packets_seen++;
    if (g_ld_movie_mode && !ld_movie_composite_ui_enabled()) {
        g_ld_stats.packets_movie++;
        return;
    }
    dc.n_packets++;
    if (dc.n_arr >= LD_MAX_BATCHES) { g_ld_stats.packets_queue_full++; return; }
    dc.arr[dc.n_arr].first = first; dc.arr[dc.n_arr].count = count; dc.n_arr++;
    g_ld_stats.packets_queued++;
}
/* INLINE_ARRAY arrives as one finished stream instead of a (first, count)
 * range, so plan the layout here -- offsets and stride come from the VTXFMT
 * declaration -- and queue it as an ordinary consecutive batch. Everything
 * downstream (topology, textures, PSO, upload) is then identical to a draw
 * out of a vertex array, because by then it IS one. */
static void sink_inline_array(void* u, const rsx_dispatch* r,
                              const u8* data, u32 bytes)
{
    (void)u; (void)r;
    g_ld_stats.packets_seen++;
    if (g_ld_movie_mode && !ld_movie_composite_ui_enabled()) {
        g_ld_stats.packets_movie++;
        return;
    }

    if(dc.n_immediate) {dc.n_packets++;dc.fetch_ok=0;return;}

    const u32 stride = rsx_vertex_inline_layout(&g.rsx, dc.inl_off);
    if (!stride || bytes < stride) { g_ld_stats.packets_queue_full++; return; }

    dc.inl = data; dc.inl_bytes = bytes; dc.inl_stride = stride;
    dc.n_packets++;
    if (dc.n_arr >= LD_MAX_BATCHES) { g_ld_stats.packets_queue_full++; return; }
    dc.arr[dc.n_arr].first = 0; dc.arr[dc.n_arr].count = bytes / stride;
    dc.n_arr++;
    g_ld_stats.packets_queued++;
}

static void sink_draw_index(void* u, const rsx_dispatch* r, u32 first, u32 count)
{
    (void)u; (void)r; g_ld_stats.packets_seen++;
    if (g_ld_movie_mode && !ld_movie_composite_ui_enabled()) {
        g_ld_stats.packets_movie++;
        return;
    }
    dc.n_packets++;
    if (dc.n_idx >= LD_MAX_BATCHES) { g_ld_stats.packets_queue_full++; return; }
    dc.idx[dc.n_idx].first = first; dc.idx[dc.n_idx].count = count; dc.n_idx++;
    g_ld_stats.packets_queued++;
}

void rsx_live_draw_set_a010_camera_matrix(const float* matrix16)
{
    if (!matrix16) {
        InterlockedExchange(&g_ld_a010_camera_ready, 0);
        return;
    }
    memcpy(g_ld_a010_camera_bits, matrix16, sizeof(g_ld_a010_camera_bits));
    MemoryBarrier();
    InterlockedExchange(&g_ld_a010_camera_ready, 1);
}

/* Hash the same pre-cubemap/pre-VTF PSO inputs used by the reference replay's
 * RSX_DRAW_CSV.  Keeping this legacy key lets a live draw be matched directly
 * to the known-good a010 capture even though the current live PSO key contains
 * additional feature masks. */
static u64 live_legacy_pso_key(void)
{
    const u32 start = rsx_dsp_vp_start(&g.rsx);
    if (start >= RSX_DSP_VP_INSTR)
        return 0;
    const u8* vp_uc = (const u8*)(g.rsx.vp + start * 4);
    const u32 vp_instrs = rsx_vp_program_size_instrs(
        vp_uc, (RSX_DSP_VP_INSTR - start) * 16);
    if (!vp_instrs)
        return 0;

    u32 fp_loc = 0;
    const u32 fp_off = rsx_dsp_fragment_program(&g.rsx, &fp_loc);
    const u8* fp_uc = guest_ptr(fp_loc, fp_off, 16);
    if (!fp_uc)
        return 0;
    const u32 fp_size = rsx_fp_program_size(fp_uc, 0x10000);
    if (!fp_size)
        return 0;
    fp_uc = guest_ptr(fp_loc, fp_off, fp_size);
    if (!fp_uc)
        return 0;

    u64 key = fnv1a(vp_uc, vp_instrs * 16, 1469598103934665603ull);
    key = fnv1a(fp_uc, fp_size, key);
    const u32 fp_ctrl_key = rsx_dsp_shader_control(&g.rsx) & 0x4Eu;
    key = fnv1a(&fp_ctrl_key, sizeof(fp_ctrl_key), key);
    render_state_t rs;
    decode_render_state(&rs);
    key = fnv1a(&rs, LD_RS_KEY_BYTES(&rs), key);
    /* Same shadow-compare identity as get_pso, so two programs that differ
     * only in it do not share an LD_HLSL_DUMP file name. */
    rsx_fp_shadow_desc shadow[16];
    if (ld_shadow_descs(fp_uc, fp_size, shadow))
        key = fnv1a(shadow, sizeof(shadow), key);
    return key;
}

/* Hash the canonical sixteen-attribute vertex stream in source occurrence
 * order.  Compact mode may deduplicate the uploaded payload, so hashing its
 * packed bytes directly is not comparable with the legacy replay renderer.
 * Re-expanding through the remap and applying the RSX defaults produces the
 * same vtx_t byte stream on both paths and places the producer/consumer
 * boundary immediately after guest-memory vertex decoding. */
static u64 live_decoded_vertex_hash(u64 attr_hash[16])
{
    u64 hash = 1469598103934665603ull;
    for (u32 attr = 0; attr < 16; attr++)
        attr_hash[attr] = 1469598103934665603ull;
    const u32 count = dc.n_source_refs ? dc.n_source_refs : dc.n_verts;
    for (u32 occurrence = 0; occurrence < count; occurrence++) {
        const u32 vertex = dc.refs_remapped
            ? rsx_vertex_remap_index(&dc.ref_remap, occurrence)
            : occurrence;
        for (u32 attr = 0; attr < 16; attr++) {
            float fallback[4];
            const float* value =
                dc_vertex_attr_canonical(vertex, attr, fallback);
            hash = fnv1a(value, 16u, hash);
            attr_hash[attr] = fnv1a(value, 16u, attr_hash[attr]);
        }
    }
    return hash;
}

/* RSX_DRAW_CSV=path: uncapped per-draw fingerprints for direct comparison
 * with the working RPCS3 .rxs replay.  Default-off and renderer-neutral. */
/* The open RSX_DRAW_CSV and its gate, for marker rows from outside a draw
 * (rsx_live_draw_blit notes each 2D copy where it falls in the draw stream). */
static FILE* s_csv_file;
static int   s_csv_gate_open = 1;

static void live_draw_csv_emit(u32 prim, u32 n_tri, const char* outcome)
{
#if defined(YZ_PERF_CLEAN) && !defined(YZ_PERF_PROFILE)
    (void)prim;
    (void)n_tri;
    (void)outcome;
#else
    static int inited = 0;
    static FILE* file = NULL;
    static u64 draw = 0;
    /* RSX_DRAW_CSV_FROM=<frame>: skip rows before that frame. Logging every
     * draw from boot slows a 10-minute run to an hour. */
    { static long from = -1;
      if (from < 0) { const char* e = getenv("RSX_DRAW_CSV_FROM"); from = e ? atol(e) : 0; }
      if ((long)g_ld_frames < from) return; }
    /* RSX_DRAW_CSV_GATE=<file>: rows only while <file> exists (polled every
     * 512 draws), so a capture can be switched on when the scene of interest
     * is on screen instead of guessing its frame number. */
    { static const char* gate = (const char*)-1; static int open_gate = 0; static unsigned poll;
      if (gate == (const char*)-1) gate = getenv("RSX_DRAW_CSV_GATE");
      if (gate) {
          if ((poll++ & 511u) == 0) { struct stat st; open_gate = stat(gate, &st) == 0; }
          s_csv_gate_open = open_gate;
          if (!open_gate) return;
      } }
    static int a010_only = -1;
    if (a010_only < 0) a010_only = getenv("RSX_DRAW_CSV_A010_ONLY") != NULL;
    if (a010_only) {
        if (LD_READ_FLAG(g_yz_a010_root_active) == 0)
            return;
    }
    if (!inited) {
        inited = 1;
        const char* path = getenv("RSX_DRAW_CSV");
        if (path && path[0]) {
            file = fopen(path, "w");
            s_csv_file = file;
            if (file) {
                fprintf(file,
                    "draw,frame,outcome,surf,prim,verts,source_verts,decoded_hash,"
                    "pso_key,regs_hash,vp_hash,"
                    "const_hash,blend,dtest,dwrite,dfunc,cull,cullface,"
                    "frontface,cmask,vpx,vpy,vpw,vph,sclx,scly,sclz,"
                    "trnx,trny,trnz,clipw,cliph,zeta_off,zeta_pitch,zeta_loc,"
                    "seen_vtex,seen_vtxfmt,seen_freqdiv,"
                    "attr0_hash,attr1_hash,attr2_hash,attr3_hash,"
                    "attr4_hash,attr5_hash,attr6_hash,attr7_hash,"
                    "attr8_hash,attr9_hash,attr10_hash,attr11_hash,"
                    "attr12_hash,attr13_hash,attr14_hash,attr15_hash,"
                    "active_attr_mask,used_attr_mask,tex\n");
                fprintf(stderr, "[live-diff] RSX_DRAW_CSV armed: %s\n", path);
            } else {
                fprintf(stderr, "[live-diff] cannot open RSX_DRAW_CSV: %s\n",
                        path);
            }
            fflush(stderr);
        }
    }
    if (!file)
        return;

    const u32 target = current_surface();
    const u32 surf = target < g.n_surfaces ? g.surfaces[target].offset : 0;
    /* LD_DRAW_DUMP=<dir> [LD_DRAW_DUMP_EVERY=k, default 10]: in the first
     * gated frame, read back each k-th draw's target BEFORE it is recorded,
     * named by frame-relative index -- bisects which draw changes a surface. */
    { static const char* dir = (const char*)-1; static u32 every, frame = ~0u, idx, dumped_frame = ~0u;
      if (dir == (const char*)-1) { dir = getenv("LD_DRAW_DUMP");
          const char* e = getenv("LD_DRAW_DUMP_EVERY"); every = e ? (u32)atoi(e) : 10; if (!every) every = 10; }
      if (frame != g_ld_frames) { frame = g_ld_frames; idx = 0; }
      if (dir && target < g.n_surfaces && (dumped_frame == ~0u || dumped_frame == frame) &&
          (idx % every) == 0) {
          dumped_frame = frame;
          char path[MAX_PATH * 2];
          snprintf(path, sizeof(path), "%s\\draw_f%06u_i%04u_%08X.ppm", dir, frame, idx, surf);
          ld_dump_surface_ppm(path, &g.surfaces[target]);
      }
      idx++; }
    const u64 regs_hash = fnv1a(
        g.rsx.regs, RSX_DSP_NUM_REGS * sizeof(g.rsx.regs[0]),
        1469598103934665603ull);
    const u64 vp_hash = fnv1a(
        g.rsx.vp, sizeof(g.rsx.vp), 1469598103934665603ull);
    const u64 const_hash = fnv1a(
        g.rsx.constants, sizeof(g.rsx.constants), 1469598103934665603ull);
    render_state_t rs;
    decode_render_state(&rs);
    rsx_dsp_viewport vp;
    rsx_dsp_get_viewport(&g.rsx, &vp);
    rsx_dsp_surface sf;
    rsx_dsp_get_surface(&g.rsx, &sf);

    u32 seen_vtex = 0, seen_vtxfmt = 0;
    for (u32 i = 0; i < 32; i++)
        seen_vtex += g.rsx.seen[(0x0900u >> 2) + i];
    for (u32 i = 0; i < 16; i++)
        seen_vtxfmt += g.rsx.seen[(0x1740u >> 2) + i];
    const u32 seen_freqdiv = g.rsx.seen[0x1FC0u >> 2];
    u64 attr_hash[16];
    const u64 decoded_hash = live_decoded_vertex_hash(attr_hash);
    u32 active_attr_mask = 0;
    for (u32 attr = 0; attr < 16; attr++)
        if (dc.fetch_plan.attr[attr].desc.type &&
            dc.fetch_plan.attr[attr].desc.size)
            active_attr_mask |= 1u << attr;

    fprintf(file,
        "%llu,%u,%s,0x%X,%u,%u,%u,%016llx,"
        "%016llx,%016llx,%016llx,%016llx,"
        "%u,%u,%u,0x%X,%u,0x%X,0x%X,0x%08X,"
        "%u,%u,%u,%u,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,"
        "%u,%u,0x%X,%u,%u,%u,%u,%u",
        (unsigned long long)draw++, g_ld_frames, outcome, surf, prim, n_tri,
        dc.n_source_refs ? dc.n_source_refs : dc.n_verts,
        (unsigned long long)decoded_hash,
        (unsigned long long)live_legacy_pso_key(),
        (unsigned long long)regs_hash, (unsigned long long)vp_hash,
        (unsigned long long)const_hash,
        rs.blend_enable, rs.depth_test, rs.depth_write, rs.depth_func,
        rs.cull_enable, rs.cull_face, rs.front_face, rs.color_mask,
        vp.x, vp.y, vp.w, vp.h,
        vp.scale[0], vp.scale[1], vp.scale[2],
        vp.translate[0], vp.translate[1], vp.translate[2],
        sf.clip_w, sf.clip_h, sf.zeta_offset, sf.zeta_pitch, sf.zeta_location,
        seen_vtex, seen_vtxfmt, seen_freqdiv);
    for (u32 attr = 0; attr < 16; attr++)
        fprintf(file, ",%016llx", (unsigned long long)attr_hash[attr]);
    fprintf(file, ",0x%04X,0x%04X,",
            active_attr_mask, dc.layout.mask & 0xFFFFu);
    /* Enabled fragment texture units, so a pass that samples a surface (or an
     * empty copy of one) is visible in the row: unit:loc:offset:fmt:WxH. */
    for (u32 u = 0; u < 16; u++) {
        rsx_dsp_texture t; rsx_dsp_get_texture(&g.rsx, u, &t);
        if (t.enabled)
            fprintf(file, "%u:%u:%X:%02X:%ux%u ", u, t.location, t.offset,
                    t.format & 0xFF, t.width, t.height);
    }
    if (rs.blend_enable)
        fprintf(file, "bf=%X/%X/%X/%X eq=%X/%X ", rs.sf_rgb, rs.df_rgb, rs.sf_a, rs.df_a,
                rs.eq_rgb, rs.eq_a);
    fprintf(file, "at=%u/0x%X/0x%X ", rs.alpha_test_enable, rs.alpha_func, rs.alpha_ref_raw);
    /* Depth bounds as the game wrote them (enable/min/max, raw float bits),
     * whether or not the host applies the test (LD_DEPTH_BOUNDS). */
    fprintf(file, "db=%u/%08X/%08X ", rsx_dsp_reg(&g.rsx, M_DEPTH_BOUNDS_TEST_ENABLE) & 1,
            rsx_dsp_reg(&g.rsx, M_DEPTH_BOUNDS_MIN), rsx_dsp_reg(&g.rsx, M_DEPTH_BOUNDS_MAX));
    fprintf(file, "sc=%08X/%08X ", rsx_dsp_reg(&g.rsx, M_SCISSOR_HORIZONTAL), rsx_dsp_reg(&g.rsx, M_SCISSOR_VERTICAL));
    if (rs.stencil_enable)
        fprintf(file, "st=%X/%X/%X/%X/%X/%X ref=%X ", rs.s_func, rs.s_func_mask, rs.s_write_mask, rs.s_fail, rs.s_zfail, rs.s_zpass, rsx_dsp_reg(&g.rsx, M_STENCIL_FUNC + 4));
    /* Inline draws (HUD sprites): the largest vertex-colour alpha byte, attr 3
     * as UB4 -- an element faded to 0 is drawn but invisible. */
    if (dc.inl && dc.inl_stride) {
        rsx_dsp_vertex_attr va; rsx_dsp_get_vertex_attr(&g.rsx, 3, &va);
        if (va.type == RSX_VTX_TYPE_UNORM8 && va.size == 4) {
            u32 amax = 0;
            for (u32 o = dc.inl_off[3] + 3; o < dc.inl_bytes; o += dc.inl_stride)
                if (dc.inl[o] > amax) amax = dc.inl[o];
            fprintf(file, "va=%u ", amax);
        }
        /* ...and the xy bounding box of attr 0 when it is float (screen-space HUD). */
        rsx_dsp_vertex_attr p0; rsx_dsp_get_vertex_attr(&g.rsx, 0, &p0);
        if (p0.type == RSX_VTX_TYPE_FLOAT && p0.size >= 2) {
            float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
            for (u32 o = dc.inl_off[0]; o + 8 <= dc.inl_bytes; o += dc.inl_stride) {
                u32 xb = (dc.inl[o] << 24) | (dc.inl[o+1] << 16) | (dc.inl[o+2] << 8) | dc.inl[o+3];
                u32 yb = (dc.inl[o+4] << 24) | (dc.inl[o+5] << 16) | (dc.inl[o+6] << 8) | dc.inl[o+7];
                float x, y; memcpy(&x, &xb, 4); memcpy(&y, &yb, 4);
                if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y;
            }
            fprintf(file, "bb=%.0f,%.0f-%.0f,%.0f ", x0, y0, x1, y1);
        }
    }
    fprintf(file, "A=%u:%X/%u fmt=%u rt=%u ", sf.color_location[0], sf.color_offset[0], sf.color_pitch[0], sf.color_format, sf.raster_type);
    fprintf(file, "ct=0x%X B=%u:%X C=%u:%X D=%u:%X ", sf.color_target,
            sf.color_location[1], sf.color_offset[1], sf.color_location[2], sf.color_offset[2],
            sf.color_location[3], sf.color_offset[3]);
    fputc('\n', file);
    fflush(file);
#endif
}

/* RSX_A010_GEOM: trace one stable orphanage mesh.  This is draw 520 from
 * the healthy a010 reference: a 270-vertex triangle strip on the main world
 * surface with PSO 7d9f....  The model-initialization repair now reproduces
 * this exact tuple in the live stream.  Keeping the tuple exact makes the gate
 * quiet outside a010 while allowing capture/playback only after known-good
 * world geometry has actually reached the backend. */
static void live_a010_geom_trace(u32 prim, u32 n_tri)
{
    static int enabled = -1;
    static u32 logged = 0;
    static u32 reference_logged = 0;
    if (enabled < 0)
        enabled = getenv("RSX_A010_GEOM") ? 1 : 0;
    if (prim != PRIM_TRIANGLE_STRIP || n_tri != 270)
        return;

    const u32 target = current_surface();
    const u32 surf =
        target < g.n_surfaces ? g.surfaces[target].offset : 0;
    const u64 key = live_legacy_pso_key();
    if (surf != 0x01800000u || key != 0x7d9f528329f20c52ull)
        return;
    /*
     * This topology/PSO/surface tuple is the stable Kiryu mesh measured in
     * the healthy a010 capture. Reaching this point means vertex fetch has
     * completed and the scene has produced real world geometry, rather than
     * only clears and fullscreen post-processing draws.
     */
    if (InterlockedCompareExchange(&g_ld_a010_world_ready, 1, 0) == 0) {
        fprintf(stderr,
                "[a010-world-ready] frame=%u surface=0x%X "
                "pso=%016llx vertices=%u\n",
                g_ld_frames, surf, (unsigned long long)key, n_tri);
        fflush(stderr);
    }
    if (!enabled)
        return;
    if (LD_READ_FLAG(g_yz_a010_reference_camera_active) != 0) {
        if (reference_logged >= 8)
            return;
        reference_logged++;
    } else {
        if (logged >= 8)
            return;
        logged++;
    }

    float mn[4] = {1e30f, 1e30f, 1e30f, 1e30f};
    float mx[4] = {-1e30f, -1e30f, -1e30f, -1e30f};
    u32 nan_count = 0;
    for (u32 vi = 0; vi < dc.n_verts; vi++) {
        float fallback[4];
        const float* p = dc_vertex_attr(vi, 0, fallback);
        for (u32 k = 0; k < 4; k++) {
            if (p[k] != p[k]) {
                nan_count++;
                continue;
            }
            if (p[k] < mn[k]) mn[k] = p[k];
            if (p[k] > mx[k]) mx[k] = p[k];
        }
    }

    const u32 base = rsx_dsp_vertex_data_base_offset(&g.rsx);
    const u32 base_index = rsx_dsp_vertex_data_base_index(&g.rsx);
    rsx_dsp_index_array ia;
    rsx_dsp_get_index_array(&g.rsx, &ia);
    rsx_dsp_vertex_attr a0, a7;
    rsx_dsp_get_vertex_attr(&g.rsx, 0, &a0);
    rsx_dsp_get_vertex_attr(&g.rsx, 7, &a7);

    fprintf(stderr,
        "[a010-geom] match=%u frame=%u fetched=%u expanded=%u cuts=%u "
        "pos=[%.6g %.6g %.6g %.6g]-[%.6g %.6g %.6g %.6g] nan=%u "
        "decoded_hash=%016llx\n",
        logged, g_ld_frames, dc.n_verts, n_tri, dc.n_cuts,
        mn[0], mn[1], mn[2], mn[3], mx[0], mx[1], mx[2], mx[3],
        nan_count,
        (unsigned long long)fnv1a(
            ld_vertex_compact_payload()
                ? (const void*)dc.compact_verts
                : (const void*)dc.verts,
            ld_vertex_compact_payload()
                ? (u32)((u64)dc.n_verts * dc.layout.stride)
                : (u32)((u64)dc.n_verts * sizeof(vtx_t)),
            1469598103934665603ull));
    fprintf(stderr,
        "[a010-geom] base=0x%X base_index=%u "
        "idx(loc=%u off=0x%X u32=%u first=%u count=%u) "
        "a0(type=%u size=%u stride=%u loc=%u off=0x%X freq=%u) "
        "a7(type=%u size=%u stride=%u loc=%u off=0x%X freq=%u)\n",
        base, base_index,
        ia.location, ia.offset, ia.is_u32,
        dc.n_idx ? dc.idx[0].first : 0,
        dc.n_idx ? dc.idx[0].count : 0,
        a0.type, a0.size, a0.stride, a0.location, a0.offset, a0.frequency,
        a7.type, a7.size, a7.stride, a7.location, a7.offset, a7.frequency);

    for (u32 slot = 108; slot <= 115; slot++) {
        const u32* c = rsx_dsp_constant(&g.rsx, slot);
        union { u32 u; float f; } v[4];
        for (u32 k = 0; k < 4; k++) v[k].u = c[k];
        fprintf(stderr,
            "[a010-geom] c%u=(%.6g %.6g %.6g %.6g) "
            "raw=%08X/%08X/%08X/%08X\n",
            slot, v[0].f, v[1].f, v[2].f, v[3].f,
            v[0].u, v[1].u, v[2].u, v[3].u);
    }
    {
        const u32* c = rsx_dsp_constant(&g.rsx, 467);
        union { u32 u; float f; } v[4];
        for (u32 k = 0; k < 4; k++) v[k].u = c[k];
        fprintf(stderr,
            "[a010-geom] c467=(%.6g %.6g %.6g %.6g)\n",
            v[0].f, v[1].f, v[2].f, v[3].f);
    }
    {
        float camera[4][4];
        float c467[4];
        for (u32 row = 0; row < 4; row++)
            memcpy(camera[row], rsx_dsp_constant(&g.rsx, 108u + row),
                   sizeof(camera[row]));
        memcpy(c467, rsx_dsp_constant(&g.rsx, 467), sizeof(c467));
        rsx_dsp_viewport vp;
        rsx_dsp_get_viewport(&g.rsx, &vp);
        float sx_min = 1e30f, sy_min = 1e30f;
        float sx_max = -1e30f, sy_max = -1e30f;
        float w_min = 1e30f, w_max = -1e30f;
        u32 finite = 0, in_front = 0, in_view = 0;
        for (u32 vi = 0; vi < dc.n_verts; vi++) {
            float p_fallback[4], weight_fallback[4], bone_fallback[4];
            const float* p = dc_vertex_attr(vi, 0, p_fallback);
            const float* weight =
                dc_vertex_attr(vi, 1, weight_fallback);
            const float* bone =
                dc_vertex_attr(vi, 7, bone_fallback);
            const float pw = p[3] != 0.0f ? p[3] : 1.0f;
            /*
             * Exact transform used by healthy PSO 7d9f...: ATTR7 selects
             * four 3-row bone matrices at c112+, ATTR1.yzw supplies weights
             * 1..3, and weight 0 is implicit.  The old probe incorrectly
             * treated c112..c115 as one fixed 4x4 matrix.
             */
            const float influence[4] = {
                c467[1] - weight[1] - weight[2] - weight[3],
                weight[1], weight[2], weight[3]
            };
            float skin[3][4] = {{0}};
            for (u32 inf = 0; inf < 4; inf++) {
                const u32 base_slot =
                    (u32)(bone[inf] * c467[0]);
                for (u32 row = 0; row < 3; row++) {
                    const float* palette = (const float*)
                        rsx_dsp_constant(
                            &g.rsx, (112u + base_slot + row) & 511u);
                    for (u32 lane = 0; lane < 4; lane++)
                        skin[row][lane] +=
                            influence[inf] * palette[lane];
                }
            }
            const float r7x =
                p[0]*skin[0][0] + p[1]*skin[0][1] +
                p[2]*skin[0][2] + pw*skin[0][3];
            const float r7y =
                p[0]*skin[1][0] + p[1]*skin[1][1] +
                p[2]*skin[1][2] + pw*skin[1][3];
            const float r7z =
                p[0]*skin[2][0] + p[1]*skin[2][1] +
                p[2]*skin[2][2] + pw*skin[2][3];
            const float r4w =
                c467[2] * (p[0] + p[1] + p[2]) + pw;
            const float cx =
                r7x*camera[0][0] + r7y*camera[0][1] +
                r7z*camera[0][2] + r4w*camera[0][3];
            const float cy =
                r7x*camera[1][0] + r7y*camera[1][1] +
                r7z*camera[1][2] + r4w*camera[1][3];
            const float cw =
                r7x*camera[3][0] + r7y*camera[3][1] +
                r7z*camera[3][2] + r4w*camera[3][3];
            if (cx != cx || cy != cy || cw != cw || cw == 0.0f)
                continue;
            finite++;
            if (cw > 0.0f) in_front++;
            if (cw < w_min) w_min = cw;
            if (cw > w_max) w_max = cw;
            const float sx = (cx / cw) * vp.scale[0] + vp.translate[0];
            const float sy = (cy / cw) * vp.scale[1] + vp.translate[1];
            if (sx < sx_min) sx_min = sx;
            if (sx > sx_max) sx_max = sx;
            if (sy < sy_min) sy_min = sy;
            if (sy > sy_max) sy_max = sy;
            if (cw > 0.0f && sx >= 0.0f && sx < (float)vp.w &&
                sy >= 0.0f && sy < (float)vp.h)
                in_view++;
        }
        fprintf(stderr,
                "[a010-clip] frame=%u finite=%u/%u front=%u view=%u "
                "screen=[%.3f %.3f]-[%.3f %.3f] w=[%.6g %.6g] "
                "viewport=%ux%u\n",
                g_ld_frames, finite, dc.n_verts, in_front, in_view,
                sx_min, sy_min, sx_max, sy_max, w_min, w_max,
                vp.w, vp.h);
        if (LD_READ_FLAG(g_yz_a010_reference_camera_active) != 0) {
            static LONG acceptance_written = 0;
            if (InterlockedCompareExchange(
                    &acceptance_written, 1, 0) == 0) {
                FILE* acceptance =
                    fopen("scratch\\a010_acceptance.txt", "a");
                if (acceptance) {
                    fprintf(acceptance,
                            "reference-mesh frame=%u finite=%u/%u "
                            "front=%u view=%u screen=%.3f,%.3f,"
                            "%.3f,%.3f viewport=%u,%u\n",
                            g_ld_frames, finite, dc.n_verts,
                            in_front, in_view, sx_min, sy_min,
                            sx_max, sy_max, vp.w, vp.h);
                    fclose(acceptance);
                }
            }
        }
    }
    fflush(stderr);
}

typedef enum {
    LD_COMPACT_EXPAND_OK = 1,
    LD_COMPACT_EXPAND_DEGENERATE = 0,
    LD_COMPACT_EXPAND_ALLOC = -1,
    LD_COMPACT_EXPAND_PRIMITIVE = -2
} ld_compact_expand_result;

static void compact_vertex_copy(
    u8* destination, u32 destination_vertex, u32 source_vertex)
{
    if (!dc.layout.stride)
        return;
    memcpy(
        destination + (u64)destination_vertex * dc.layout.stride,
        dc.compact_verts + (u64)source_vertex * dc.layout.stride,
        dc.layout.stride);
}

static ld_compact_expand_result expand_compact_topology(
    u32 prim, u8** expanded, u32* expanded_vertices, int* owned)
{
    *expanded = dc.compact_verts;
    *expanded_vertices = 0;
    *owned = 0;
    const u32 segment_count = dc.n_cuts + 1;
    switch (prim) {
    case PRIM_TRIANGLES:
        *expanded_vertices = dc.n_verts - dc.n_verts % 3;
        break;
    case PRIM_TRIANGLE_STRIP: {
        if (dc.n_verts < 3)
            return LD_COMPACT_EXPAND_DEGENERATE;
        u32 total = 0;
        for (u32 segment = 0; segment < segment_count; segment++) {
            u32 begin, count;
            rsx_restart_segment_bounds(
                dc.cuts, dc.n_cuts, dc.n_verts, segment, &begin, &count);
            if (count >= 3) total += (count - 2) * 3;
        }
        if (!total)
            return LD_COMPACT_EXPAND_DEGENERATE;
        *expanded_vertices = total;
        if (!dc.layout.stride)
            break;
        *expanded = (u8*)malloc((size_t)total * dc.layout.stride);
        if (!*expanded)
            return LD_COMPACT_EXPAND_ALLOC;
        *owned = 1;
        u32 write = 0;
        for (u32 segment = 0; segment < segment_count; segment++) {
            u32 begin, count;
            rsx_restart_segment_bounds(
                dc.cuts, dc.n_cuts, dc.n_verts, segment, &begin, &count);
            if (count < 3) continue;
            for (u32 i = 0; i + 2 < count; i++) {
                if (i & 1) {
                    compact_vertex_copy(*expanded, write++, begin + i + 1);
                    compact_vertex_copy(*expanded, write++, begin + i);
                    compact_vertex_copy(*expanded, write++, begin + i + 2);
                } else {
                    compact_vertex_copy(*expanded, write++, begin + i);
                    compact_vertex_copy(*expanded, write++, begin + i + 1);
                    compact_vertex_copy(*expanded, write++, begin + i + 2);
                }
            }
        }
        break;
    }
    case PRIM_TRIANGLE_FAN: {
        if (dc.n_verts < 3)
            return LD_COMPACT_EXPAND_DEGENERATE;
        u32 total = 0;
        for (u32 segment = 0; segment < segment_count; segment++) {
            u32 begin, count;
            rsx_restart_segment_bounds(
                dc.cuts, dc.n_cuts, dc.n_verts, segment, &begin, &count);
            if (count >= 3) total += (count - 2) * 3;
        }
        if (!total)
            return LD_COMPACT_EXPAND_DEGENERATE;
        *expanded_vertices = total;
        if (!dc.layout.stride)
            break;
        *expanded = (u8*)malloc((size_t)total * dc.layout.stride);
        if (!*expanded)
            return LD_COMPACT_EXPAND_ALLOC;
        *owned = 1;
        u32 write = 0;
        for (u32 segment = 0; segment < segment_count; segment++) {
            u32 begin, count;
            rsx_restart_segment_bounds(
                dc.cuts, dc.n_cuts, dc.n_verts, segment, &begin, &count);
            if (count < 3) continue;
            for (u32 i = 1; i + 1 < count; i++) {
                compact_vertex_copy(*expanded, write++, begin);
                compact_vertex_copy(*expanded, write++, begin + i);
                compact_vertex_copy(*expanded, write++, begin + i + 1);
            }
        }
        break;
    }
    case PRIM_QUADS: {
        const u32 quads = dc.n_verts / 4;
        if (!quads)
            return LD_COMPACT_EXPAND_DEGENERATE;
        *expanded_vertices = quads * 6;
        if (!dc.layout.stride)
            break;
        *expanded = (u8*)malloc(
            (size_t)*expanded_vertices * dc.layout.stride);
        if (!*expanded)
            return LD_COMPACT_EXPAND_ALLOC;
        *owned = 1;
        u32 write = 0;
        for (u32 quad = 0; quad < quads; quad++) {
            const u32 base = quad * 4;
            compact_vertex_copy(*expanded, write++, base);
            compact_vertex_copy(*expanded, write++, base + 1);
            compact_vertex_copy(*expanded, write++, base + 2);
            compact_vertex_copy(*expanded, write++, base + 2);
            compact_vertex_copy(*expanded, write++, base + 3);
            compact_vertex_copy(*expanded, write++, base);
        }
        break;
    }
    default:
        return LD_COMPACT_EXPAND_PRIMITIVE;
    }
    return *expanded_vertices
        ? LD_COMPACT_EXPAND_OK : LD_COMPACT_EXPAND_DEGENERATE;
}

static u32 topology_index_count(u32 prim)
{
    const u32 segment_count = dc.n_cuts + 1;
    switch (prim) {
    case PRIM_TRIANGLES:
        return dc.n_source_refs - dc.n_source_refs % 3u;
    case PRIM_TRIANGLE_STRIP:
    case PRIM_TRIANGLE_FAN: {
        u32 total = 0;
        for (u32 segment = 0; segment < segment_count; segment++) {
            u32 begin, count;
            rsx_restart_segment_bounds(
                dc.cuts, dc.n_cuts, dc.n_source_refs,
                segment, &begin, &count);
            (void)begin;
            if (count >= 3) total += (count - 2) * 3;
        }
        return total;
    }
    case PRIM_QUADS:
        return (dc.n_source_refs / 4) * 6;
    case 1u: /* points */
        return dc.n_source_refs;
    case 2u: /* lines */
        return dc.n_source_refs & ~1u;
    case 3u: /* line loop */
    case 4u: { /* line strip */
        u32 total = 0;
        for (u32 segment = 0; segment < segment_count; segment++) {
            u32 begin, count;
            rsx_restart_segment_bounds(
                dc.cuts, dc.n_cuts, dc.n_source_refs,
                segment, &begin, &count);
            (void)begin;
            if (count >= 2) total += (count - 1 + (prim == 3u && count > 2)) * 2;
        }
        return total;
    }
    default:
        return 0;
    }
}

static u32 topology_vertex_index(u32 occurrence)
{
    return dc.refs_remapped
        ? rsx_vertex_remap_index(&dc.ref_remap, occurrence)
        : occurrence;
}

/* LD_LINES_LOG=1: each kind of point / line draw once, with its state. */
static void ld_lines_note(u32 prim)
{
    static int on = -1;
    if (on < 0) on = getenv("LD_LINES_LOG") ? 1 : 0;
    if (!on || prim < 1u || prim > 4u) return;
    static struct { u32 prim, vp, fp, n; } seen[64];
    static u32 n_seen;
    u32 loc = 0;
    const u32 fp = rsx_dsp_fragment_program(&g.rsx, &loc), vp = rsx_dsp_vp_start(&g.rsx);
    for (u32 i = 0; i < n_seen; i++)
        if (seen[i].prim == prim && seen[i].vp == vp && seen[i].fp == fp) {
            seen[i].n++;
            if ((seen[i].n & (seen[i].n - 1u)) || seen[i].n < 64u) return;
            fprintf(stderr, "[lines] frame %u kind %u (prim %u): %u draws so far, now %u refs\n",
                    g_ld_frames, i, prim, seen[i].n, dc.n_source_refs);
            return;
        }
    if (n_seen == 64u) return;
    seen[n_seen].prim = prim; seen[n_seen].vp = vp; seen[n_seen].fp = fp; seen[n_seen++].n = 1;
    rsx_dsp_surface sf; rsx_dsp_get_surface(&g.rsx, &sf);
    #define LD_R(o) rsx_dsp_reg(&g.rsx, (o))
    fprintf(stderr, "[lines] frame %u kind %u: prim %u refs %u vp %u fp %u:%08X tgt %08X/%X zeta %08X "
                    "psize %g ptparams %X sprite %X outmask %X lwidth %X smooth %X blend %u z %u/%u/%X mask %08X",
            g_ld_frames, n_seen - 1u, prim, dc.n_source_refs, vp, loc, fp, sf.color_offset[0], sf.color_target,
            sf.zeta_offset, ld_c2f(LD_R(0x1EE0)), LD_R(0x1EE4), LD_R(0x1EE8), LD_R(0x1FF4), LD_R(0x03B8),
            LD_R(0x03BC), LD_R(M_BLEND_ENABLE) & 1, LD_R(M_DEPTH_TEST_ENABLE) & 1, LD_R(M_DEPTH_WRITE) & 1,
            LD_R(M_DEPTH_FUNC), LD_R(M_COLOR_MASK));
    #undef LD_R
    for (u32 u = 0; u < 16; u++) {
        rsx_dsp_texture t; rsx_dsp_get_texture(&g.rsx, u, &t);
        if (t.enabled) fprintf(stderr, " t%u=%u:%08X/%ux%u/%02X", u, t.location, t.offset, t.width, t.height, t.format >> 8 & 0xFF);
    }
    fprintf(stderr, "\n");
}

static void write_topology_indices(u32 prim, u32* indices)
{
    u32 write = 0;
    const u32 segment_count = dc.n_cuts + 1;
    switch (prim) {
    case 1u:
    case 2u: {
        const u32 count = topology_index_count(prim);
        for (u32 i = 0; i < count; i++) indices[write++] = topology_vertex_index(i);
        break;
    }
    case 3u:
    case 4u:
        for (u32 segment = 0; segment < segment_count; segment++) {
            u32 begin, count;
            rsx_restart_segment_bounds(
                dc.cuts, dc.n_cuts, dc.n_source_refs,
                segment, &begin, &count);
            if (count < 2) continue;
            for (u32 i = 0; i + 1 < count; i++) {
                indices[write++] = topology_vertex_index(begin + i);
                indices[write++] = topology_vertex_index(begin + i + 1u);
            }
            if (prim == 3u && count > 2) {
                indices[write++] = topology_vertex_index(begin + count - 1u);
                indices[write++] = topology_vertex_index(begin);
            }
        }
        break;
    case PRIM_TRIANGLES: {
        const u32 count =
            dc.n_source_refs - dc.n_source_refs % 3u;
        if (dc.refs_remapped && count <= dc.ref_remap.occurrence_capacity) {
            memcpy(indices, dc.ref_remap.occurrence_to_unique,
                   (size_t)count * sizeof(u32));
            break;
        }
        for (u32 occurrence = 0; occurrence < count; occurrence++)
            indices[write++] = topology_vertex_index(occurrence);
        break;
    }
    case PRIM_TRIANGLE_STRIP:
        for (u32 segment = 0; segment < segment_count; segment++) {
            u32 begin, count;
            rsx_restart_segment_bounds(
                dc.cuts, dc.n_cuts, dc.n_source_refs,
                segment, &begin, &count);
            if (count < 3) continue;
            for (u32 i = 0; i + 2 < count; i++) {
                indices[write++] = topology_vertex_index(
                    begin + i + (i & 1u));
                indices[write++] = topology_vertex_index(
                    begin + i + 1u - (i & 1u));
                indices[write++] = topology_vertex_index(begin + i + 2u);
            }
        }
        break;
    case PRIM_TRIANGLE_FAN:
        for (u32 segment = 0; segment < segment_count; segment++) {
            u32 begin, count;
            rsx_restart_segment_bounds(
                dc.cuts, dc.n_cuts, dc.n_source_refs,
                segment, &begin, &count);
            if (count < 3) continue;
            for (u32 i = 1; i + 1 < count; i++) {
                indices[write++] = topology_vertex_index(begin);
                indices[write++] = topology_vertex_index(begin + i);
                indices[write++] = topology_vertex_index(begin + i + 1u);
            }
        }
        break;
    case PRIM_QUADS:
        for (u32 quad = 0; quad < dc.n_source_refs / 4; quad++) {
            const u32 base = quad * 4;
            indices[write++] = topology_vertex_index(base);
            indices[write++] = topology_vertex_index(base + 1u);
            indices[write++] = topology_vertex_index(base + 2u);
            indices[write++] = topology_vertex_index(base + 2u);
            indices[write++] = topology_vertex_index(base + 3u);
            indices[write++] = topology_vertex_index(base);
        }
        break;
    }
}

/* The usual draw of a title that culls on the SPUs: an indexed triangle list
 * over a compact run of vertices. Its indices go straight to the index buffer
 * (the smallest one becomes the draw's base vertex) and the whole run is
 * fetched by the helper threads, so nothing is collected, deduplicated or
 * decoded here. 0 = not such a draw: the general path takes it.
 * LD_DIRECT_DRAW=0 turns it off. */
static struct {
    rsx_vertex_range_attr attr[RSX_DSP_NUM_VERTEX_ATTR];
    u32 n_attr, count, lowest;
} s_direct;

static int ld_direct_enabled(void)
{
    static int on = -1;
    if (on < 0) {
        const char* e = getenv("LD_DIRECT_DRAW");
        on = !(e && *e == '0') && ld_vertex_compact_payload() && ld_pool_on() > 0;
        /* these read the vertices on the CPU */
        static const char* const diag[] = { "RSX_A010_GEOM", "LD_DRAWSNAP", "RSX_DRAW_CSV",
            "RSX_VERTEX_DIAG_DIR", "LD_TRACE_PSO", "RSX_NO_RESTART" };
        for (u32 i = 0; i < sizeof diag / sizeof diag[0]; i++) if (getenv(diag[i])) on = 0;
        fprintf(stderr, "[live-draw] direct draws %s (LD_DIRECT_DRAW)\n", on ? "on" : "off");
    }
    return on;
}

/* LD_DRAWSNAP: where the vertices and the indices of a draw come from. */
static void ld_drawsnap_source(FILE* out)
{
    rsx_dsp_index_array ia; rsx_dsp_get_index_array(&g.rsx, &ia);
    u64 n = 0; u32 lo = UINT32_MAX, hi = 0;
    for (u32 b = 0; b < dc.n_idx; b++) for (u32 i = 0; i < dc.idx[b].count; i++, n++) {
        const u32 esz = ia.is_u32 ? 4u : 2u; const u8* q = guest_ptr(ia.location, ia.offset + (dc.idx[b].first + i) * esz, esz); if (!q) continue;
        const u32 v = ia.is_u32 ? (u32)q[0] << 24 | (u32)q[1] << 16 | (u32)q[2] << 8 | q[3] : (u32)q[0] << 8 | q[1]; if (v < lo) lo = v; if (v > hi) hi = v; }
    fprintf(out, " i %u:0x%08X u%u batches=%u first=%u n=%llu lo=%u hi=%u base=%u+0x%X arr=%u/%u,%u inl=%u imm=%u\n", ia.location, ia.offset, ia.is_u32 ? 32u : 16u, dc.n_idx, dc.n_idx ? dc.idx[0].first : 0u,
            (unsigned long long)n, lo, hi, rsx_dsp_vertex_data_base_index(&g.rsx), rsx_dsp_vertex_data_base_offset(&g.rsx), dc.n_arr, dc.n_arr ? dc.arr[0].first : 0u, dc.n_arr ? dc.arr[0].count : 0u, dc.inl_bytes, dc.n_immediate);
    for (u32 a = 0; a < RSX_DSP_NUM_VERTEX_ATTR; a++) { rsx_dsp_vertex_attr d; rsx_dsp_get_vertex_attr(&g.rsx, a, &d); if (d.type && d.size) fprintf(out, " a%u %u:0x%08X type=%u size=%u stride=%u freq=%u\n", a, d.location, d.offset, d.type, d.size, d.stride, d.frequency); }
    /* LD_DRAWSNAP_VTX=<file>: the first attribute's vertices and the indices as they are now: draw, address, bytes, data (twice) */
    { static const char* vf = (const char*)-1; static FILE* o; static u32 nth; if (vf == (const char*)-1) vf = getenv("LD_DRAWSNAP_VTX");
      rsx_dsp_vertex_attr d; rsx_dsp_get_vertex_attr(&g.rsx, 0, &d);
      if (vf && n && lo <= hi && d.stride && hi < 65536u) { if (!o) o = fopen(vf, "wb");
          const u32 at = rsx_dsp_vertex_data_base_offset(&g.rsx) + d.offset, bytes = (hi + 1u) * d.stride, ib = (u32)n * (ia.is_u32 ? 4u : 2u); const u8* v = guest_ptr(d.location, at, bytes); const u8* q = guest_ptr(ia.location, ia.offset, ib);
          if (o && v && q) { const u32 h[5] = { nth, at, bytes, ia.offset, ib }; fwrite(h, 4, 5, o); fwrite(v, 1, bytes, o); fwrite(q, 1, ib, o); fflush(o); } }
      nth++; }
}

#include "rsx_geom_store.h"
static void ld_direct_commit(u8* out, u64* hash, volatile LONG* changed);
static void ld_direct_verify(u32 prim, const rsx_vertex_layout_plan* layout, u32 n, const u32* emitted);
static u32 s_direct_no[16];                      /* why a draw was not taken (LD_GEOM_STATS) */
#define LD_NOT(why) do { s_direct_no[why]++; return 0; } while (0)
/* Indexed triangles always; quads and draws without an index list with LD_DIRECT_MORE (default 1). */
static int ld_direct_draw(u32 prim, const rsx_vertex_layout_plan* layout)
{
    static int more = -1, verify;
    if (more < 0) { const char* e = getenv("LD_DIRECT_MORE"); more = !(e && *e == '0'); verify = getenv("LD_DIRECT_VERIFY") != NULL; }
    const int quads = prim == PRIM_QUADS;
    if (prim != PRIM_TRIANGLES && !(quads && more)) LD_NOT(0);
    if (dc.n_immediate || dc.inl) LD_NOT(1);
    if (dc.n_arr ? dc.n_idx || !more : !dc.n_idx) LD_NOT(2);
    if (!dc.fetch_ok || !layout->count || !ld_direct_enabled()) LD_NOT(3);
    u64 n = 0;
    for (u32 b = 0; b < dc.n_idx; b++) n += dc.idx[b].count;
    for (u32 b = 0; b < dc.n_arr; b++) n += dc.arr[b].count;
    if (n < (quads ? 4u : 3u) || (u64)g.ib_used + n * 6u + 32u > INDEX_BUFFER_SIZE) LD_NOT(4);

    const u32 divider_mask = rsx_dsp_reg(&g.rsx, 0x1FC0);
    rsx_dsp_vertex_attr desc[RSX_DSP_NUM_VERTEX_ATTR];
    for (u32 slot = 0; slot < layout->count; slot++) {
        const u32 attr = layout->attrs[slot];
        rsx_dsp_get_vertex_attr(&g.rsx, attr, &desc[slot]);
        if (!desc[slot].type || !desc[slot].size) {
            if (attr == 0) LD_NOT(5);
            continue;
        }
        if (desc[slot].type < RSX_VTX_TYPE_SNORM16 || desc[slot].type > RSX_VTX_TYPE_UINT8 ||
            desc[slot].size > 4u ||
            !rsx_vertex_freq_plain(desc[slot].frequency, (divider_mask >> attr) & 1u)) LD_NOT(6);
    }

    rsx_dsp_index_array ia;
    rsx_dsp_get_index_array(&g.rsx, &ia);
    const u32 esz = ia.is_u32 ? 4u : 2u;
    /* Quads are written as triangles below: from here, for the ring cannot be read back quickly. */
    static u32* quad; static u64 quad_cap;
    if (quads && n > quad_cap) { u32* q = (u32*)realloc(quad, (size_t)(n + 4096u) * 4u); if (!q) LD_NOT(4); quad = q; quad_cap = n + 4096u; }
    u32* const ring = (u32*)((u8*)g.ib_mapped + g.ib_used);
    u32* out = quads ? quad : ring;
    u32 lo = UINT32_MAX, hi = 0;
    for (u32 b = 0; b < dc.n_idx; b++) {
        const u32 count = dc.idx[b].count;
        if (!count) continue;
        const u64 start = (u64)ia.offset + (u64)dc.idx[b].first * esz;
        if (start + (u64)count * esz > 0x100000000ull) return 0;
        const u8* in = guest_ptr(ia.location, (u32)start, count * esz);
        if (!in) return 0;
        u32 i = 0;
        if (!ia.is_u32) {
            const __m128i swap = _mm_setr_epi8(1, 0, 3, 2, 5, 4, 7, 6, 9, 8, 11, 10, 13, 12, 15, 14);
            __m128i mn = _mm_set1_epi16(-1), mx = _mm_setzero_si128();
            for (u32 k = 64u; k < count * 2u && k <= 512u; k += 64u) _mm_prefetch((const char*)in + k, _MM_HINT_T0);
            for (; i + 8u <= count; i += 8u) {
                if (!(i & 31u) && i + 288u < count) _mm_prefetch((const char*)in + i * 2u + 576u, _MM_HINT_T0);
                const __m128i v = _mm_shuffle_epi8(_mm_loadu_si128((const __m128i*)(in + i * 2u)), swap);
                mn = _mm_min_epu16(mn, v); mx = _mm_max_epu16(mx, v);
                _mm_storeu_si128((__m128i*)(out + i), _mm_cvtepu16_epi32(v));
                _mm_storeu_si128((__m128i*)(out + i + 4u), _mm_cvtepu16_epi32(_mm_srli_si128(v, 8)));
            }
            if (i) {
                const u32 l = (u32)_mm_cvtsi128_si32(_mm_minpos_epu16(mn)) & 0xFFFFu;
                const u32 h = 0xFFFFu - ((u32)_mm_cvtsi128_si32(_mm_minpos_epu16(
                    _mm_xor_si128(mx, _mm_set1_epi16(-1)))) & 0xFFFFu);
                if (l < lo) lo = l;
                if (h > hi) hi = h;
            }
        }
        for (; i < count; i++) {
            u32 v;
            if (ia.is_u32) { memcpy(&v, in + i * 4u, 4); v = _byteswap_ulong(v); }
            else v = ((u32)in[i * 2u] << 8) | in[i * 2u + 1u];
            out[i] = v;
            if (v < lo) lo = v;
            if (v > hi) hi = v;
        }
        out += count;
    }
    if (dc.n_idx && rsx_dsp_restart_index_enabled(&g.rsx, ia.is_u32)) {
        const u32 r = rsx_dsp_restart_index(&g.rsx);
        if (r >= lo && r <= hi) LD_NOT(7);
    }
    for (u32 b = 0; b < dc.n_arr; b++) {
        const u32 first = dc.arr[b].first, count = dc.arr[b].count;
        if (!count) continue;
        if ((u64)first + count > 0xFFFFFu) LD_NOT(8);
        for (u32 i = 0; i < count; i++) out[i] = first + i;
        out += count;
        if (first < lo) lo = first;
        if (first + count - 1u > hi) hi = first + count - 1u;
    }
    const u32 base_index = dc.n_arr ? 0u : rsx_dsp_vertex_data_base_index(&g.rsx);      /* as push_compact_ref has it */
    const u64 last = (u64)base_index + hi, run = (u64)hi - lo + 1u;
    if (last > 0xFFFFFu || run > n * 2u + 256u) LD_NOT(9);
    if ((u64)g.vb_used + run * layout->stride > VERT_BUFFER_SIZE) LD_NOT(10);

    const u32 base = rsx_dsp_vertex_data_base_offset(&g.rsx);
    for (u32 slot = 0; slot < layout->count; slot++) {
        rsx_vertex_range_attr* a = &s_direct.attr[slot];
        const rsx_dsp_vertex_attr* d = &desc[slot];
        rsx_vertex_fetch_default(&g.rsx, layout->attrs[slot], a->value);
        a->src = NULL;
        a->type = (u8)d->type; a->size = (u8)d->size;
        if (!d->type || !d->size) continue;
        const u32 size = rsx_vertex_attrib_size(d->type, d->size);
        a->stride = d->stride ? d->stride : size;
        const u64 at = (u64)rsx_dsp_resolve_vertex_offset(base, d->offset) +
                       ((u64)base_index + lo) * a->stride;
        const u64 bytes = (run - 1u) * a->stride + size;
        if (at + bytes > 0x100000000ull) return 0;
        a->src = guest_ptr(d->location, (u32)at, (u32)bytes);
        if (!a->src) return 0;
    }
    if (quads) {
        u32* o = ring;
        for (u64 k = 0; k + 4u <= n; k += 4u, o += 6) { const u32 a = quad[k], b = quad[k + 1], c = quad[k + 2], d = quad[k + 3]; o[0] = a; o[1] = b; o[2] = c; o[3] = c; o[4] = d; o[5] = a; }
    }
    s_direct.n_attr = layout->count;
    s_direct.count = (u32)run;
    s_direct.lowest = lo;
    dc.layout = *layout;
    dc.n_source_refs = (u32)n;
    dc.n_refs = dc.n_verts = (u32)run;
    dc.refs_remapped = 0;
    if (verify) ld_direct_verify(prim, layout, (u32)n, ring);
    return 1;
}

/* LD_GEOM_STATS=1: how much of the geometry is the same as in the frame before (every 300 frames; slow). */
static void ld_geom_stats(u32 prim, int direct, const void* vertices, u32 vertex_bytes, u32 n_vertices)
{
    static int on = -1;
    static struct { u64 key, hash; u32 frame; } seen[65536];
    static struct { u64 draws, verts, bytes, met, same, same_bytes; } c[2][12]; static u32 since;
    if (on < 0) on = getenv("LD_GEOM_STATS") != NULL;
    if (!on) return;
    ld_geom_say();
    u64 key = 1469598103934665603ull, hash = key;
    const u64 id[] = { prim, (u64)direct, n_vertices, dc.n_arr ? dc.arr[0].first : 0u, dc.n_idx ? dc.idx[0].first : 0u, rsx_dsp_vertex_data_base_offset(&g.rsx), rsx_dsp_vertex_data_base_index(&g.rsx) };
    for (u32 i = 0; i < sizeof id / 8u; i++) key = (key ^ id[i]) * 1099511628211ull;
    for (u32 a = 0; a < RSX_DSP_NUM_VERTEX_ATTR; a++) { rsx_dsp_vertex_attr d; rsx_dsp_get_vertex_attr(&g.rsx, a, &d); if (d.type && d.size) key = (key ^ ((u64)d.offset << 8 | a)) * 1099511628211ull; }
    if (direct) { for (u32 a = 0; a < s_direct.n_attr; a++) if (s_direct.attr[a].src) hash ^= texture_bytes_hash(s_direct.attr[a].src, (s_direct.count - 1u) * s_direct.attr[a].stride + 4u) + a; }
    else hash = texture_bytes_hash((const u8*)vertices, vertex_bytes);
    const u32 k = direct ? 1u : 0u, p = prim < 12u ? prim : 0u, at = (u32)(key >> 48);
    c[k][p].draws++; c[k][p].verts += n_vertices; c[k][p].bytes += vertex_bytes;
    if (seen[at].key == key && g_ld_frames - seen[at].frame <= 2u && g_ld_frames != seen[at].frame) { c[k][p].met++; if (seen[at].hash == hash) { c[k][p].same++; c[k][p].same_bytes += vertex_bytes; } }
    seen[at].key = key; seen[at].hash = hash; seen[at].frame = g_ld_frames;
    if (g_ld_frames - since < 300u) return;
    const double f = (double)(g_ld_frames - since); since = g_ld_frames;
    for (u32 d = 0; d < 2u; d++) for (u32 i = 0; i < 12u; i++) if (c[d][i].draws)
        fprintf(stderr, "[geometry] frame %u, %s, primitive %u: %.0f draws, %.0f vertices, %.0f KB a frame; met again %.0f%%, unchanged %.0f%% (%.0f%% of the bytes)\n", g_ld_frames, d ? "helpers" : "drawing thread", i,
                c[d][i].draws / f, c[d][i].verts / f, c[d][i].bytes / f / 1024.0, 100.0 * c[d][i].met / c[d][i].draws, 100.0 * c[d][i].same / c[d][i].draws, c[d][i].bytes ? 100.0 * c[d][i].same_bytes / c[d][i].bytes : 0.0);
    fprintf(stderr, "[geometry] not for the helpers, a frame: kind %.0f, immediate %.0f, mixed %.0f, off %.0f, size %.0f, no position %.0f, format %.0f, restart %.0f, range %.0f, sparse %.0f, full %.0f\n", s_direct_no[0] / f, s_direct_no[1] / f, s_direct_no[2] / f, s_direct_no[3] / f, s_direct_no[4] / f, s_direct_no[5] / f, s_direct_no[6] / f, s_direct_no[7] / f, s_direct_no[8] / f, s_direct_no[9] / f, s_direct_no[10] / f);
    memset(s_direct_no, 0, sizeof s_direct_no);
    memset(c, 0, sizeof c);
}

/* The draw is certain now: hand its vertices, at out, to the helpers. */
static void ld_direct_commit(u8* out, u64* hash, volatile LONG* changed)
{
    const u32 total = s_direct.count;
    for (u32 at = 0; at < total; at += LD_POOL_CHUNK) {
        ld_pool_job* j = ld_pool_slot();
        j->fn = NULL;
        memcpy(j->attr, s_direct.attr, s_direct.n_attr * sizeof j->attr[0]);
        j->n_attr = s_direct.n_attr;
        j->first = at; j->total = total;
        j->count = total - at < LD_POOL_CHUNK ? total - at : LD_POOL_CHUNK;
        j->out = out; j->hash = hash ? hash + at / LD_POOL_CHUNK : NULL; j->changed = changed;
        ld_pool_push_lazy();
    }
}

/* LD_DIRECT_VERIFY=1: every direct draw also the old way, corner for corner, before it is drawn (slow). */
static void ld_direct_verify(u32 prim, const rsx_vertex_layout_plan* layout, u32 n, const u32* emitted)
{
    static u8* mine; static u64 cap; static u32* old; static u64 old_cap; static u64 draws, wrong, corners;
    const u64 need = (u64)s_direct.count * layout->stride + 64u;
    const u32 count = topology_index_count(prim);
    if (need > cap) { mine = (u8*)realloc(mine, (size_t)need * 2u); cap = need * 2u; }
    if (count > old_cap) { old = (u32*)realloc(old, (size_t)count * 8u); old_cap = (u64)count * 2u; }
    if (!mine || !old) return;
    ld_direct_commit(mine, NULL, NULL); ld_pool_drain();
    dc.n_refs = dc.n_verts = dc.n_source_refs = 0;
    fetch_batches_hoisted(layout, 1);
    int bad = !dc.fetch_ok || dc.n_source_refs != n || topology_index_count(prim) != count;
    if (!bad) {
        write_topology_indices(prim, old);
        for (u32 i = 0; i < count && !bad; i++)
            bad = memcmp(mine + (u64)(emitted[i] - s_direct.lowest) * layout->stride, dc.compact_verts + (u64)old[i] * layout->stride, layout->stride) != 0;
    }
    draws++; corners += count; wrong += bad != 0;
    if ((bad && wrong <= 20u) || (draws & 0x3FFFu) == 0)
        fprintf(stderr, "[direct-verify] %llu draws, %llu corners, %llu draws DIFFERENT%s (kind %u, %s)\n", (unsigned long long)draws, (unsigned long long)corners, (unsigned long long)wrong, bad ? ", this one too" : "", prim, dc.n_arr ? "no index list" : "indexed");
    dc.fetch_ok = 1; dc.layout = *layout; dc.n_source_refs = n; dc.n_refs = dc.n_verts = s_direct.count; dc.refs_remapped = 0;
}

/* LD_DIRECT_VERIFY=1, too: what the draw finds at its place, and what a fresh conversion gives (rsx_geom_store.h). */
static void ld_geom_verify(const geom_place* p, u32 stride)
{
    static u8* mine; static u64 cap, draws[2], wrong[2]; const u64 need = (u64)s_direct.count * stride; const int shared = !p->commit;
    if (p->ring) return;
    if (need > cap) { u8* m = (u8*)realloc(mine, (size_t)need * 2u); if (!m) return; mine = m; cap = need * 2u; }
    ld_pool_drain(); rsx_vertex_fetch_range(s_direct.attr, s_direct.n_attr, 0, s_direct.count, s_direct.count, mine);
    const int bad = memcmp(mine, g.vb_mapped + p->at, (size_t)need) != 0; draws[shared]++; wrong[shared] += bad;
    if ((bad && wrong[shared] <= 20u) || ((draws[0] + draws[1]) & 0x3FFFu) == 0)
        fprintf(stderr, "[store-verify] %llu draws from the store, %llu DIFFERENT; %llu as a draw before, %llu DIFFERENT\n", (unsigned long long)draws[0], (unsigned long long)wrong[0], (unsigned long long)draws[1], (unsigned long long)wrong[1]);
}

/* A surface or a zeta lives at this address. */
static int ld_address_is_target(u32 location, u32 offset)
{
    for (u32 i = 0; i < g.n_surfaces; i++)
        if (g.surfaces[i].offset == offset && g.surfaces[i].location == location) return 1;
    for (u32 i = 0; i < g.n_zdepths; i++)
        if (g.zdepths[i].offset == offset && g.zdepths[i].location == location) return 1;
    return 0;
}

static void sink_end_impl(void* user, const rsx_dispatch* r)
{
    LD_SCOPE(LD_T_DRAW);
    (void)user; (void)r;
    if (g_ld_movie_mode && !ld_movie_composite_ui_enabled()) return;
    if (!dc.n_packets) { g_ld_stats.groups_empty++; return; }
    g_ld_stats.groups_seen++;
    if (ld_two_sizes()) ld_frame_step(rsx_dsp_reg(&g.rsx, M_DEPTH_TEST_ENABLE) & 1u);
    if (g_ups_on) ups_draw_begins(&g.rsx);
    /*
     * a010's native per-mesh constant builder can overwrite the otherwise
     * valid reconstructed camera with NaNs after the ordinary camera upload.
     * Repair at the last measured boundary, immediately before the draw
     * consumes the constants. Once the synchronized a010 reference is armed,
     * replace finite-but-wrong native uploads too: the measured failure
     * matrix is finite, yet projects the model thousands of pixels offscreen.
     */
    if (LD_READ_FLAG(g_ld_a010_camera_ready) != 0) {
        int camera_has_nan = 0;
        for (u32 slot = 108; slot <= 111 && !camera_has_nan; slot++)
            for (u32 lane = 0; lane < 4; lane++) {
                const u32 bits = g.rsx.constants[slot][lane];
                if ((bits & 0x7F800000u) == 0x7F800000u &&
                    (bits & 0x007FFFFFu) != 0) {
                    camera_has_nan = 1;
                    break;
                }
            }
        if (camera_has_nan || g_yz_runtime_config.a010_start_reference ||
            LD_READ_FLAG(g_yz_a010_reference_camera_active) != 0) {
            for (u32 i = 0; i < 16; i++)
                g.rsx.constants[108 + i / 4][i % 4] =
                    g_ld_a010_camera_bits[i];
            g.rsx.gen_const++;
            static u64 repairs = 0;
            repairs++;
            if (repairs <= 16 || (repairs & (repairs - 1)) == 0) {
                fprintf(stderr,
                        "[a010-rsx-camera-repair] n=%llu frame=%u "
                        "c108=%08X/%08X/%08X/%08X\n",
                        (unsigned long long)repairs, g_ld_frames,
                        g.rsx.constants[108][0], g.rsx.constants[108][1],
                        g.rsx.constants[108][2], g.rsx.constants[108][3]);
                fflush(stderr);
            }
        }
    }
    /* A polygon is a convex fan around its first vertex -- what the register-
     * file engine (rsx_draw_engine.c) and the null backend already make of one.
     * Left unmapped it was dropped outright: Twisted Metal's legal screens
     * submit 16-vertex polygons. */
    const u32 prim = g.rsx.current_primitive == 10u /* POLYGON */
        ? PRIM_TRIANGLE_FAN : g.rsx.current_primitive;
    const int memo = g_ld_draw_memo;
    rsx_vertex_layout_plan used_layout;
    s_vp = memo ? ld_vp_now() : NULL;
    if (s_vp) used_layout = s_vp->plan;
    else ld_current_vertex_layout(&used_layout);
    /* Whole vertices from the start of the ring: one buffer view for every draw of a layout. */
    if (memo && ld_vertex_compact_payload() && used_layout.stride) {
        const u32 rest = g.vb_used % used_layout.stride;
        if (rest) g.vb_used += used_layout.stride - rest;
    }
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.used_attribute_draws++;
    g_ld_profile.total.used_attribute_sum += used_layout.count;
    if (used_layout.count > g_ld_profile.frame_used_attribute_max)
        g_ld_profile.frame_used_attribute_max = used_layout.count;
    if (used_layout.count > g_ld_profile.total_used_attribute_max)
        g_ld_profile.total_used_attribute_max = used_layout.count;
    const LONGLONG fetch_pack_begin = ld_profile_qpc();
#endif
    ld_scope fetch_scope = ld_scope_begin(LD_T_FETCH);
    const int direct = ld_direct_draw(prim, &used_layout);
    if (direct) s_pool_n_direct++; else s_pool_n_other++;
    if (((s_pool_n_direct + s_pool_n_other) & 0x3FFFFu) == 0)
        fprintf(stderr, "[live-draw] draws: %llu direct, %llu other; %llu joins, %llu waited\n",
                (unsigned long long)s_pool_n_direct, (unsigned long long)s_pool_n_other,
                (unsigned long long)s_pool_n_join, (unsigned long long)s_pool_n_wait);
    if (direct) {
        /* fetched by the helper threads */
    } else if (dc.n_immediate) {
        if(dc.n_arr || dc.n_idx || dc.inl)dc.fetch_ok=0;
        dc.layout=used_layout;
        dc.n_source_refs=dc.n_immediate;
        if(dc.fetch_ok && ld_vertex_compact_payload()) {
            if(!reserve_compact_vertices((u64)dc.n_immediate*used_layout.stride))dc.fetch_ok=0;
            if(dc.fetch_ok)for(u32 vertex=0;vertex<dc.n_immediate;vertex++)
                for(u32 slot=0;slot<used_layout.count;slot++)
                    memcpy(dc.compact_verts+(u64)vertex*used_layout.stride+slot*16u,
                           dc.verts[vertex].a[used_layout.attrs[slot]],16u);
        }
    } else if (ld_vertex_compact_payload()) {
        fetch_batches_hoisted(&used_layout, 1);
    } else if (ld_vertex_hoist_fetch()) {
        rsx_vertex_layout_plan legacy_layout;
        ld_layout_plan_get(0xFFFFu, &legacy_layout);
        fetch_batches_hoisted(&legacy_layout, 0);
    } else {
        fetch_batches();
    }
    if (!dc.n_source_refs)
        dc.n_source_refs = dc.n_verts;
    ld_scope_end(&fetch_scope);
    s_ld_t.refs += dc.n_source_refs; s_ld_t.verts += dc.n_verts;
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.vertex_fetch_pack_qpc +=
        (u64)(ld_profile_qpc() - fetch_pack_begin);
#endif
    if (!dc.n_verts || !dc.fetch_ok) { g_ld_stats.group_drop_fetch++; return; }

    /* Preserve validated occurrence order while allowing repeated compact
     * vertex references to share one fetched and uploaded payload. */
    int indexed = 0;
    ld_lines_note(prim);
    if (direct || ld_topology_class(prim))
        indexed = 1;
    else if (!rsx_vertex_topology_plan(prim, dc.refs_remapped, &indexed)) {
        g_ld_stats.group_drop_primitive++;
        g_ld_drop_prim_by[prim & 15u]++;   /* which primitive (drop{prim} breakdown) */
        return;
    }
    u32 n_tri = indexed
        ? topology_index_count(prim)
        : dc.n_source_refs - dc.n_source_refs % 3;

    if (!n_tri) {
        g_ld_stats.group_drop_degenerate++;
        return;
    }

    live_a010_geom_trace(prim, n_tri);

    const u32 vertex_stride =
        ld_vertex_compact_payload() ? used_layout.stride : VERT_STRIDE;
    const u32 uploaded_vertices = indexed ? dc.n_verts : n_tri;
    const void* vertex_data = ld_vertex_compact_payload()
        ? (const void*)dc.compact_verts : (const void*)dc.verts;
    const u64 draw_vb_bytes = (u64)uploaded_vertices * vertex_stride;
    const u64 draw_ib_bytes = indexed ? (u64)n_tri * sizeof(u32) : 0;
    const u64 vb_capacity = VERT_BUFFER_SIZE;
    if (draw_vb_bytes > vb_capacity || draw_ib_bytes > INDEX_BUFFER_SIZE) {
        live_draw_csv_emit(prim, n_tri, "drop_vbring_oversize");
        g_ld_stats.group_drop_ring++;
        return;
    }
    if ((u64)g.vb_used + draw_vb_bytes > vb_capacity ||
        (u64)g.ib_used + draw_ib_bytes > INDEX_BUFFER_SIZE) {
        /*
         * The replay-proven renderer recycles this upload ring mid-frame.
         * Live used to drop every remaining draw instead, which discarded
         * 181/184 sampled a010 groups after the orphanage workload filled the
         * 256K-vertex ring.  We are still before this draw's memcpy, so it is
         * safe to submit/wait and reuse every transient draw ring here.
         */
        ld_flush(LD_FLUSH_VERTEX_RING);
        g.vb_used = 0;
        g.ib_used = 0;
        g.cb_used = 0; g_ld_ring_epoch++;
        g.ps_cb_used = 0; g_ld_ring_epoch++;
        g.srv_ring_used = 0; g_ld_ring_epoch++;
        g.smp_ring_used = 0;
    }
    ld_geom_stats(prim, direct, vertex_data, (u32)draw_vb_bytes, dc.n_refs);
    if (draw_vb_bytes && !direct)
        memcpy(
            g.vb_mapped + g.vb_used, vertex_data,
            (size_t)draw_vb_bytes);
    if (indexed && !direct)
        write_topology_indices(
            prim, (u32*)((u8*)g.ib_mapped + g.ib_used));

    ld_upload_room();
    if (!g.ready) return;
    if (s_over_from == s_ld_flips) { rsx_dsp_surface os; rsx_dsp_get_surface(&g.rsx, &os); ld_over_ends(&os); }
    ID3D12PipelineState* pso = get_pso(
        ld_vertex_mask_signature() ? &used_layout : NULL,
        ld_vertex_compact_payload());
    if (!pso) {
#if defined(YZ_PERF_PROFILE)
        ld_profile_note_rejected_pso();
#endif
        live_draw_csv_emit(prim, n_tri, "drop_pso");
        g_ld_stats.group_drop_pso++;
        return;   /* no fallback in live path */
    }
    u32 vertex_cb_offset = 0;
    int vertex_cb_plan = rsx_vertex_constant_ring_plan(
        g.cb_used, CB_RING_BYTES, CB_BLOCK_ALIGNED, &vertex_cb_offset);
    if (vertex_cb_plan == 0) {
#if !defined(YZ_PERF_CLEAN)
        g_ld_vertex_constant_ring_recycles++;
        g_ld_frame_vertex_constant_ring_recycles++;
        yz_frontier_trace_emit(
            YZ_FT_PARITY_CB_RECYCLE, g_ld_frames, g_ld_last_present_target,
            g.cb_used, CB_RING_BYTES, CB_BLOCK_ALIGNED,
            (u32)g_ld_stats.groups_executed,
            g_ld_fifo_get, g_ld_fifo_put);
#endif
        ld_flush(LD_FLUSH_VERTEX_CONSTANT_RING);
        if (!g.ready)
            return;
        g.cb_used = 0; g_ld_ring_epoch++;
        vertex_cb_plan = rsx_vertex_constant_ring_plan(
            g.cb_used, CB_RING_BYTES, CB_BLOCK_ALIGNED,
            &vertex_cb_offset);
    }
    if (vertex_cb_plan != 1) {
        live_draw_csv_emit(prim, n_tri, "drop_cbring_invalid");
        g_ld_stats.group_drop_ring++;
        return;
    }
    g.cb_used = vertex_cb_offset;
    u32 ps_cb_offset = 0;
    if (!ld_upload_pixel_constants(&ps_cb_offset)) {
        live_draw_csv_emit(prim, n_tri, "drop_ps_cbring");
        g_ld_stats.group_drop_ring++;
        return;
    }

    static struct { u32 sf_gen, table_gen, target, zslot, n_mrt, mrt[4]; } tg;   /* the last draw's targets */
    if (memo) ld_rs_refresh();
    const int same_targets = memo && tg.sf_gen == s_rs.sf_gen && tg.table_gen == g_ld_table_gen;
    const u32 target = same_targets ? tg.target : current_surface();
    if (target == LD_INVALID_SURFACE) {
        live_draw_csv_emit(prim, n_tri, "drop_surface");
        g_ld_stats.group_drop_surface++;
        return;
    }
    ld_drawsnap(target, prim, n_tri);
    /* LD_SKIP_SAMPLING=<hex offset>: drop draws that sample a texture at that
     * offset. Debug only -- removing a post-process pass shows whether the
     * scene under it has any colour at all. */
    { static int64_t skip = -2;
      if (skip == -2) { const char* e = getenv("LD_SKIP_SAMPLING"); skip = e ? (int64_t)strtoul(e, 0, 16) : -1; }
      if (skip >= 0)
          for (u32 u = 0; u < 16; u++) {
              rsx_dsp_texture st; rsx_dsp_get_texture(&g.rsx, u, &st);
              if (st.enabled && st.offset == (u32)skip) return;
          } }
    /* LD_TRACE_PSO=<hex key>: raw vertex attributes + unit-0 texels of the
     * first three draws with that CSV pso_key. */
    { static u64 tk = 1; static int tn;
      if (tk == 1) { const char* e = getenv("LD_TRACE_PSO"); tk = e ? _strtoui64(e, 0, 16) : 0; }
      if (tk && live_legacy_pso_key() == tk && tn >= 3) {
          static u32 every;
          if (dc.inl && (++every % 60) == 0)
              fprintf(stderr, "[pso-trace] frame=%u col=%02X%02X%02X%02X\n", g_ld_frames,
                      dc.inl[16], dc.inl[17], dc.inl[18], dc.inl[19]);
      }
      /* LD_TRACE_PSO_FROM=<frame>: the first three draws at or after that
       * frame -- a PSO's first uses can predate the data it later draws. */
      static long tfrom = -1;
      if (tfrom < 0) { const char* e = getenv("LD_TRACE_PSO_FROM"); tfrom = e ? atol(e) : 0; }
      if (tk && tn < 3 && live_legacy_pso_key() == tk && (long)g_ld_frames >= tfrom) {
          tn++;
          if (dc.inl) {
              fprintf(stderr, "[pso-trace] inline stride=%u bytes=%u:", dc.inl_stride, dc.inl_bytes);
              for (u32 k = 0; k < dc.inl_bytes && k < 6 * dc.inl_stride; k++)
                  fprintf(stderr, "%s%02X", (k % dc.inl_stride) ? "" : " |", dc.inl[k]);
              fprintf(stderr, "\n");
          }
          for (u32 ai = 0; ai < 16; ai++) {
              rsx_dsp_vertex_attr va; rsx_dsp_get_vertex_attr(&g.rsx, ai, &va);
              if (!va.type) continue;
              fprintf(stderr, "[pso-trace] attr%u type=%u size=%u stride=%u loc=%u off=0x%X:",
                      ai, va.type, va.size, va.stride, va.location, va.offset);
              for (u32 vi = 0; vi < 6; vi++) {
                  const u8* p = guest_ptr(va.location, va.offset + vi * va.stride, 16);
                  if (!p) break;
                  fprintf(stderr, " |");
                  for (u32 k = 0; k < (va.type == RSX_VTX_TYPE_FLOAT ? 4u * va.size : 4u) && k < 16; k++)
                      fprintf(stderr, "%02X", p[k]);
              }
              fprintf(stderr, "\n");
          }
          /* The raw array registers and base (the attrN lines above print the
           * decoded offset only), and the constant colour a disabled attr3
           * feeds -- the two things a draw that vanishes is usually missing. */
          fprintf(stderr, "[pso-trace] vdata base_offset=0x%X base_index=%u raw attr0 off=0x%08X fmt=0x%08X\n",
                  rsx_dsp_vertex_data_base_offset(&g.rsx), rsx_dsp_vertex_data_base_index(&g.rsx),
                  rsx_dsp_reg(&g.rsx, 0x1680), rsx_dsp_reg(&g.rsx, 0x1740));
          { float d3[4]; rsx_dsp_vertex_default(&g.rsx, 3, d3);
            fprintf(stderr, "[pso-trace] attr3 const=%g %g %g %g\n", d3[0], d3[1], d3[2], d3[3]); }
          /* Every non-zero transform constant (raw words), so the VS can be
           * evaluated offline against exactly what this draw saw. */
          for (u32 q = 0; q < 512; q++) {
              const u32* w = g.rsx.constants[q];
              if (!(w[0] | w[1] | w[2] | w[3])) continue;
              fprintf(stderr, "[pso-const] %u %08X %08X %08X %08X\n", q, w[0], w[1], w[2], w[3]);
          }
          for (u32 ai = 0; ai < 16; ai++) {   /* the constant value each attribute falls back to */
              float d[4]; rsx_dsp_vertex_default(&g.rsx, ai, d);
              fprintf(stderr, "[pso-vdef] %u %g %g %g %g\n", ai, d[0], d[1], d[2], d[3]);
          }
          { u32 fl = 0; const u32 fo = rsx_dsp_fragment_program(&g.rsx, &fl);
            const u8* fp = guest_ptr(fl, fo, 16 * 16);
            if (fp) { fprintf(stderr, "[pso-trace] fp %u:0x%X:", fl, fo);
                      for (u32 k = 0; k < 16 * 16; k++) fprintf(stderr, "%s%02X", (k & 15) ? "" : " ", fp[k]);
                      fprintf(stderr, "\n"); } }
          rsx_dsp_texture t0; rsx_dsp_get_texture(&g.rsx, 0, &t0);
          const u8* tp = guest_ptr(t0.location, t0.offset, 32);
          if (tp) { { rsx_dsp_texture t1; rsx_dsp_get_texture(&g.rsx, 1, &t1); fprintf(stderr, "[pso-trace] outmask=0x%X inmask=0x%X tex0 fmt=0x%X remap=0x%X wrap=0x%X border=0x%08X filter=0x%X tex1 remap=0x%X wrap=0x%X:", rsx_dsp_reg(&g.rsx, 0x1FF4), rsx_dsp_reg(&g.rsx, 0x1FF0), t0.format, t0.remap, t0.wrap, rsx_dsp_reg(&g.rsx, 0x1A1C), t0.filter, t1.remap, t1.wrap); }
                    for (u32 k = 0; k < 32; k++) fprintf(stderr, "%02X", tp[k]);
                    fprintf(stderr, "\n"); }
      } }
    /* LD_FORCE_VA=1: debug -- inline draws whose UB4 vertex colour (attr 3)
     * has alpha 0 everywhere get alpha 255, to see what a faded-out element is. */
    { static int fva = -1; if (fva < 0) fva = getenv("LD_FORCE_VA") ? 1 : 0;
      if (fva && dc.inl && dc.inl_stride) {
          rsx_dsp_vertex_attr va; rsx_dsp_get_vertex_attr(&g.rsx, 3, &va);
          if (va.type == RSX_VTX_TYPE_UNORM8 && va.size == 4) {
              u32 amax = 0;
              for (u32 o = dc.inl_off[3] + 3; o < dc.inl_bytes; o += dc.inl_stride)
                  if (dc.inl[o] > amax) amax = dc.inl[o];
              if (!amax)
                  for (u32 o = dc.inl_off[3] + 3; o < dc.inl_bytes; o += dc.inl_stride)
                      ((u8*)dc.inl)[o] = 255;
          } } }
    /* LD_SKIP_PSO=<hex key>[,<hex key>...] (up to 32): drop draws with those
     * CSV pso_keys (the LD_HLSL_DUMP file names). Debug only. */
    { static int init = 0; static u32 nk = 0; static u64 keys[1024];
      /* LD_SKIP_PSO_FILE=<path>: the same list read from a file, re-read
       * every 500 ms, so draws can be switched off while the game runs. */
      static const char* skip_file = (const char*)-1; static ULONGLONG next_read;
      if (skip_file == (const char*)-1) skip_file = getenv("LD_SKIP_PSO_FILE");
      if (skip_file && GetTickCount64() >= next_read) {
          next_read = GetTickCount64() + 500;
          static char buf[32768]; memset(buf, 0, sizeof buf); FILE* f = fopen(skip_file, "rb");
          if (f) { fread(buf, 1, sizeof buf - 1, f); fclose(f); }
          u32 n = 0; const char* e = buf;
          while (*e && n < 1024) {
              while (*e && !isxdigit((unsigned char)*e)) e++;
              if (!*e) break;
              char* end; const u64 k = _strtoui64(e, &end, 16);
              if (end == e) break;
              if (k) keys[n++] = k; e = end; }
          if (n != nk) fprintf(stderr, "[skip-pso] %u keys from %s\n", n, skip_file);
          nk = n; init = 1; }
      if (!init) { init = 1; const char* e = getenv("LD_SKIP_PSO");
        while (e && *e && nk < 32) { char* end; const u64 k = _strtoui64(e, &end, 16);
          if (end == e) break; if (k) keys[nk++] = k; e = *end ? end + 1 : end; } }
      /* Do not return early: that skips the draw's bookkeeping and froze the
       * renderer. The draw runs with an empty scissor instead (below). */
      g_ld_skip_cur = 0;
      { rsx_dsp_surface os; rsx_dsp_get_surface(&g.rsx, &os); g_ld_over_view = ld_over_now(&os); }
      if (nk) { const u64 k = live_legacy_pso_key();
        for (u32 i = 0; i < nk; i++) if (keys[i] == k) { g_ld_skip_cur = 1; break; } } }
    /* MRT: colour targets B..D, resolved (and created) here, before any of
     * this draw's commands are recorded. They share A's format and clip. */
    u32 mrt[4] = { target, 0, 0, 0 };
    u32 n_mrt = 1;
    if (same_targets) { memcpy(mrt, tg.mrt, sizeof mrt); n_mrt = tg.n_mrt; }
    else {
        rsx_dsp_surface msf;
        rsx_dsp_get_surface(&g.rsx, &msf);
        const u32 want = ld_rt_count(msf.color_target);
        /* Each distinct MRT layout once: offsets and pitches of A..D. */
        if (want > 1) { static u64 seen[32]; static u32 ns;
          u64 h = 1469598103934665603ull;
          for (u32 r = 0; r < want; r++) { h = (h ^ msf.color_offset[r]) * 1099511628211ull;
                                           h = (h ^ msf.color_pitch[r]) * 1099511628211ull; }
          int dup = 0; for (u32 i = 0; i < ns; i++) dup |= seen[i] == h;
          if (!dup && ns < 32) { seen[ns++] = h;
            fprintf(stderr, "[mrt-layout] ct=0x%X fmt=%u clip=%ux%u", msf.color_target, msf.color_format,
                    msf.clip_w, msf.clip_h);
            for (u32 r = 0; r < want; r++)
                fprintf(stderr, " %c=%u:0x%08X/%u", 'A' + r, msf.color_location[r], msf.color_offset[r],
                        msf.color_pitch[r]);
            fprintf(stderr, "\n"); } }
        for (u32 r = 1; r < want; r++) {
            const u32 s = surface_get(msf.color_location[r], msf.color_offset[r],
                                      msf.clip_w, msf.clip_h,
                                      msf.color_format == RSX_SURFACE_FMT_F_W16Z16Y16X16
                                          ? DXGI_FORMAT_R16G16B16A16_FLOAT
                                          : DXGI_FORMAT_R8G8B8A8_UNORM);
            if (s == LD_INVALID_SURFACE || s == target) break;
            mrt[n_mrt++] = s;
        }
    }
    live_draw_csv_emit(prim, n_tri, "execute");
    if (rsx_live_draw_a010_probe_active() && target < 64)
        g_ld_a010_probe_touched |= 1ull << target;
    { static u32 last_target = LD_INVALID_SURFACE;
      if (target != last_target) { ld_trace_target("draw", target, 0); last_target = target; } }
    rsx_dsp_surface sf;
    rsx_dsp_viewport vp;
    if (memo) sf = s_rs.sf; else rsx_dsp_get_surface(&g.rsx, &sf);
    rsx_dsp_get_viewport(&g.rsx, &vp);
    const u32 current_zslot = same_targets ? tg.zslot : g.depth
        ? zdepth_get(sf.zeta_location, sf.zeta_offset, sf.clip_w, sf.clip_h)
        : 0;
    if (memo && !same_targets) {               /* after the calls: they may have made one */
        tg.sf_gen = s_rs.sf_gen; tg.table_gen = g_ld_table_gen;
        tg.target = target; tg.zslot = current_zslot; tg.n_mrt = n_mrt;
        memcpy(tg.mrt, mrt, sizeof mrt);
    }
    u32 slots[SRV_TABLE_SIZE], smp_slots[SMP_TABLE_SIZE];
    u32 surf_used[SRV_TABLE_SIZE], n_surf_used = 0;
    u32 zdepth_used[SRV_TABLE_SIZE], n_zdepth_used = 0;
    u32 texture_mask = 0;
    for (u32 u = 0; u < SRV_TABLE_SIZE; u++) slots[u] = SRV_WHITE;
    for (u32 u = 0; u < SMP_TABLE_SIZE; u++) smp_slots[u] = SMP_DEFAULT;
    /* Units the bound fragment program has a fetch for (get_pso, just above,
     * validated the program and recorded where it is). All of them when the
     * switch is off or the program cannot be read. */
    u32 fp_sampled_units = 0xFFFFFFFFu;
    if (memo && s_fp && ld_feedback_gen()) fp_sampled_units = s_fp->units;
    else if (ld_feedback_gen() && g_ld_current_pso.valid && g_ld_current_pso.fp_size) {
        const u8* fp_now = guest_ptr(g_ld_current_pso.fp_location, g_ld_current_pso.fp_offset,
                                     g_ld_current_pso.fp_size);
        if (fp_now) fp_sampled_units = rsx_fp_texture_units(fp_now, g_ld_current_pso.fp_size);
    }
    /* A draw that samples its own zeta while not writing depth (deferred
     * lighting reading the scene depth it also depth-tests against, soft
     * particles) reads the snapshot: the zeta does not change during such a
     * draw, so that is what RSX returns. Before, it fell back to guest VRAM,
     * which the host-side depth never reaches (depth 0). A draw that writes
     * the zeta it reads keeps that fallback. */
    const int self_zeta_read = current_zslot &&
        !((rsx_dsp_reg(&g.rsx, M_DEPTH_TEST_ENABLE) & 1u) &&
          (rsx_dsp_reg(&g.rsx, M_DEPTH_WRITE) & 1u));
    /* LD_UNITS=1: every enabled texture unit of every draw that samples PS1
     * VRAM, once per distinct combination.
     *
     * ps1_netemu's display composite is a Cg program picked from seven
     * (CG_fp_gradient / orientation / mofix / smart / upscale / upscale_smart /
     * sharpen) and its uniforms are texture0, texture1 and hwidth -- TWO
     * textures. Every probe here so far has looked at unit 0 only, so "the
     * renderer reads the right bytes" was never actually tested for the second
     * one. This lists them. */
    { static int lu = -1; static u32 seen[8]; static int ns;
      if (lu < 0) lu = getenv("LD_UNITS") ? 1 : 0;
      if (lu) {
          u32 key = 0; int ps1 = 0;
          for (u32 q = 0; q < SRV_TABLE_SIZE; q++) {
              rsx_dsp_texture tq; rsx_dsp_get_texture(&g.rsx, q, &tq);
              if (!tq.enabled) continue;
              key = key * 31u + (tq.offset ^ (tq.format << 8) ^ (q << 24));
              if (tq.location == 1u && tq.offset >= 0x400000u &&
                  tq.offset < 0x480000u) ps1 = 1;
          }
          if (ps1) {
              int fresh = 1;
              for (int z = 0; z < ns; z++) if (seen[z] == key) fresh = 0;
              if (fresh && ns < 8) {
                  seen[ns++] = key;
                  fprintf(stderr, "[units] draw sampling PS1 VRAM:");
                  for (u32 q = 0; q < SRV_TABLE_SIZE; q++) {
                      rsx_dsp_texture tq; rsx_dsp_get_texture(&g.rsx, q, &tq);
                      if (!tq.enabled) continue;
                      fprintf(stderr, " u%u[%u:0x%08X fmt=0x%02X %ux%u p=%u]",
                              q, tq.location, tq.offset, tq.format,
                              tq.width, tq.height, tq.pitch);
                  }
                  fprintf(stderr, "\n");
              }
          }
      } }
    if (memo) ld_units_refresh();
    for (u32 u = 0; u < SRV_TABLE_SIZE; u++) {
        ld_unit* const kept = memo ? &s_unit[u] : NULL;
        if (kept) {
            if (!((s_units_on >> u) & 1u)) continue;
            if (((fp_sampled_units >> u) & 1u) && kept->slot_frame == g_ld_frames && kept->slot_gen == g_ld_table_gen && kept->bias == g_ups_fine) {
                /* The same texture as for an earlier draw of this frame, and no surface at its address. */
                texture_mask |= 1u << u;
                slots[u] = kept->slot; smp_slots[u] = kept->smp_now;
                if (kept->slot == SRV_WHITE) g_ld_bind_white++; else g_ld_bind_real++;
                continue;
            }
        }
        rsx_dsp_texture t;
        if (kept) t = kept->t; else rsx_dsp_get_texture(&g.rsx, u, &t);
        /* LD_PS1_BUF0=1 -- DIAGNOSTIC, not a fix. Force a 24-bit PS1 VRAM
         * bind at buffer 1 (offset 0x4003C0) to sample buffer 0 (0x400000).
         *
         * After the intro FMV both the driven and undriven paths end on a blank
         * screen, and during it every bind is 0x4003C0 while the content that
         * exists -- the decoded FMV frame -- sits in buffer 0. That is the shape
         * of a display flip parked on the buffer the game is not drawing into.
         * If forcing buffer 0 puts a picture back on screen the flip is the bug;
         * if the screen stays blank it is not. Nothing else distinguishes those
         * two, and the override is one line. */
        { static int fb0 = -1;
          if (fb0 < 0) fb0 = getenv("LD_PS1_BUF0") ? 1 : 0;
          if (fb0 && t.location == 1u && t.offset == 0x4003C0u)
              t.offset = 0x400000u; }
        if (!t.enabled) continue;
        texture_mask |= 1u << u;
        /* Enabled but not sampled by this program (a unit left over from an
         * earlier pass): leave it on the white default. Resolving it costs a
         * cache lookup at best and a whole-surface copy at worst
         * (ld_feedback_gen). */
        if (!((fp_sampled_units >> u) & 1u)) { g_ld_units_skipped++; continue; }
        /* X32_FLOAT over an RGBA8 surface (ld_x32_surface): bind that
         * surface, point sampled -- the program rebuilds the float from the
         * four bytes, and a filtered byte is not a byte. */
        if ((g_ld_current_pso.x32_mask >> u) & 1u) {
            const int xs = ld_x32_surface(&t);
            if (xs >= 0) {
                rsx_dsp_texture pt = t;
                pt.filter = (pt.filter & ~((7u << 16) | (7u << 24))) | (1u << 16) | (1u << 24);
                smp_slots[u] = sampler_slot(&pt, sampler_key(&pt));
                g_ld_bind_surf++;
                if ((u32)xs == target) { slots[u] = surface_feedback_srv(target); continue; }
                slots[u] = SRV_SURFACE_BASE + (u32)xs;
                int seen = 0;
                for (u32 k = 0; k < n_surf_used; k++) if (surf_used[k] == (u32)xs) seen = 1;
                if (!seen && n_surf_used < SRV_TABLE_SIZE) surf_used[n_surf_used++] = (u32)xs;
                continue;
            }
        }
        if (kept) {
            if (kept->smp == SMP_DEFAULT || kept->bias != g_ups_fine) kept->smp = sampler_slot(&t, kept->skey);
            kept->bias = g_ups_fine;
            smp_slots[u] = kept->smp_now = kept->smp;
        } else smp_slots[u] = sampler_slot(&t, sampler_key(&t));
        if (kept && !ld_address_is_target(t.location, t.offset)) {
            slots[u] = texture_srv_slot(&t);
            if (slots[u] == SRV_WHITE) g_ld_bind_white++; else g_ld_bind_real++;
            if (hd_slot(slots[u])) smp_slots[u] = kept->smp_now = hd_sampler(&t);
            kept->slot = slots[u]; kept->slot_frame = g_ld_frames; kept->slot_gen = g_ld_table_gen;
            continue;
        }
        /* Pick WHICH surface at this offset to sample.
         *
         * Matching on (location, offset) alone was fine when only one surface
         * could exist per offset. Now that surfaces are keyed on size too --
         * they have to be, or the two passes destroy each other's contents --
         * several can, and taking the first match by offset takes an arbitrary
         * one. ps1_netemu composites the PS1 framebuffer into a 720x512 surface
         * at offset 0x0 and then upscales into a 1280x720 output; the upscale
         * pass samples offset 0x0 and was getting the EMPTY 1280x720 surface
         * that happens to sit earlier in the table.
         *
         * Prefer the surface whose dimensions match what the texture
         * descriptor actually declares; failing that, the most recently drawn
         * one, which is the only other defensible answer. */
        int sampled = -1;
        /* An address can be both a colour target and a zeta (a shadow map
         * pass that binds the same memory as both, colour writes masked).
         * A depth-format read of an address with a written host zeta is a
         * depth read: try the zeta first. Before, the colour surface at the
         * same address was taken (zeros). */
        int zeta_pref = 0;
        /* LD_ZETA_AS_ARGB (default on): Twisted Metal's deferred lights read
         * the scene Z24S8 through an A8R8G8B8 texture and rebuild depth from
         * the bytes; the colour surface at that address is an empty ghost. */
        static int zeta_argb = -1;
        if (zeta_argb < 0) { const char* e = getenv("LD_ZETA_AS_ARGB"); zeta_argb = e ? atoi(e) : 1; }
        if (zeta_argb &&
            (t.format & TEX_FMT_BASE_MASK & ~(u32)TEX_FMT_UNNORM) == TEX_FMT_A8R8G8B8)
            for (u32 i = 0; i < g.n_zdepths; i++)
                if (g.zdepths[i].location == t.location &&
                    g.zdepths[i].offset == t.offset && g.zdepths[i].pack &&
                    (g.zdepths[i].had_write || g.zdepths[i].snapshot_valid)) {
                    zeta_pref = 2;
                    break;
                }
        /* DEPTH16 too (ld_shadow_depth16): a shadow map read through 0x92. */
        if (!zeta_pref && ld_tex_reads_zeta_depth(t.format))
            for (u32 i = 0; i < g.n_zdepths; i++)
                if (g.zdepths[i].location == t.location &&
                    g.zdepths[i].offset == t.offset &&
                    (g.zdepths[i].had_write || g.zdepths[i].snapshot_valid)) {
                    zeta_pref = 1;
                    break;
                }
        const int current_feedback = !zeta_pref &&
            surface_feedback_matches(&g.surfaces[target], &t, &sf);
        if (!zeta_pref && !current_feedback) { u32 best_gen = 0;
          for (u32 i = 0; i < g.n_surfaces; i++) {
              const surface_t* sf_i = &g.surfaces[i];
              if (sf_i->location != t.location || sf_i->offset != t.offset ||
                  i == target)
                  continue;
              /* The nominal colour target of colourless passes holds nothing
               * the game drew (ld_ct_select): not a texture source. */
              if (sf_i->ct0_ghost && !sf_i->last_write_serial)
                  continue;
              if (sf_i->w == t.width && sf_i->h == t.height) { sampled = (int)i; break; }
              if (sampled < 0 || sf_i->last_draw_generation > best_gen) {
                  sampled = (int)i;
                  best_gen = sf_i->last_draw_generation;
              }
          } }
        if (sampled >= 0) ld_view_pull((u32)sampled, 1);
        /* LD_TEXLOG_PSO=<hex key>: what each unit of that PSO binds (first 6 draws). */
        { static u64 lk = 1; static u32 n_lk;
          if (lk == 1) { const char* e = getenv("LD_TEXLOG_PSO"); lk = e ? _strtoui64(e, 0, 16) : 0; }
          if (lk && live_legacy_pso_key() == lk && n_lk < 6 * 16) {
              n_lk++;
              if (u == 0 || n_lk == 1)
                  for (u32 ci = 0; ci < g.fp_constants.count && ci < 14; ci++)
                      fprintf(stderr, "[texlog]   c%u = (%g %g %g %g)\n", ci,
                              ld_c2f(g.fp_constants.values[ci][0]), ld_c2f(g.fp_constants.values[ci][1]),
                              ld_c2f(g.fp_constants.values[ci][2]), ld_c2f(g.fp_constants.values[ci][3]));
              fprintf(stderr, "[texlog] unit %u: tex %u:0x%08X fmt=0x%02X %ux%u remap=0x%04X zeta_pref=%d "
                              "feedback=%d surface=%d", u, t.location, t.offset, t.format & 0xFF,
                      t.width, t.height, t.remap & 0xFFFF, zeta_pref, current_feedback, sampled);
              if (sampled >= 0)
                  fprintf(stderr, " (%ux%u dxgi=%d)", g.surfaces[sampled].w, g.surfaces[sampled].h,
                          (int)g.surfaces[sampled].fmt);
              fprintf(stderr, " target=%d (dxgi=%d)\n", (int)target, (int)g.surfaces[target].fmt);
          } }
        /* LD_UVDBG=1: the texture coordinates of the draw that samples the PS1
         * framebuffer. Placed here rather than in fetch_batches because that
         * function is not on this draw's path -- probing it printed nothing at
         * all, which is how that was established.
         *
         * This is the last unmeasured link: the PS3 side binds all 1024x512 of
         * PS1 VRAM as ONE texture, so which part reaches the screen is decided
         * entirely by these UVs, and every pixel the PS1 draws lives at
         * x >= 640 while columns 0..639 are black. */
        { static int uvd = -1;
          if (uvd < 0) uvd = getenv("LD_UVDBG") ? 1 : 0;
          if (uvd && t.location == 1u && t.offset == 0x400000u) {
              static unsigned long n = 0;
              if (PS3_LOG_FIRST(n, 4)) {
                  const u32 vbase = rsx_dsp_vertex_data_base_offset(&g.rsx);
                  fprintf(stderr, "[uvdbg] unit=%u ps1fb %ux%u pitch=%u fmt=0x%02X"
                                  " base=0x%X target=%u\n",
                          u, t.width, t.height, t.pitch, t.format,
                          vbase, target);
                  /* The GPU state that can silently discard a draw. Clears are
                   * visible on these surfaces and the draws are not, so one of
                   * these is throwing the fragments away. */
                  { const u32 sch = rsx_dsp_reg(&g.rsx, M_SCISSOR_HORIZONTAL);
                    const u32 scv = rsx_dsp_reg(&g.rsx, M_SCISSOR_VERTICAL);
                    fprintf(stderr, "[uvdbg]   vp=(%u,%u %ux%u) scale=(%.2f %.2f)"
                                    " xlate=(%.2f %.2f) scissor=(%u+%u, %u+%u)"
                                    " depth_test=%u zwrite=%u zfunc=0x%X"
                                    " colmask=0x%08X blend=%u cull=%u/%u"
                                    " surf=%ux%u\n",
                            vp.x, vp.y, vp.w, vp.h,
                            vp.scale[0], vp.scale[1],
                            vp.translate[0], vp.translate[1],
                            sch & 0xFFFFu, sch >> 16, scv & 0xFFFFu, scv >> 16,
                            rsx_dsp_reg(&g.rsx, M_DEPTH_TEST_ENABLE) & 1u,
                            rsx_dsp_reg(&g.rsx, 0x0A78) & 1u,
                            rsx_dsp_reg(&g.rsx, 0x0A7C),
                            rsx_dsp_reg(&g.rsx, M_COLOR_MASK),
                            rsx_dsp_reg(&g.rsx, M_BLEND_ENABLE) & 1u,
                            rsx_dsp_reg(&g.rsx, 0x1918) & 1u,
                            rsx_dsp_reg(&g.rsx, 0x090C),
                            sf.clip_w, sf.clip_h);
                    /* The PS1 framebuffer's fragment program unpacks the
                     * sampled value arithmetically (NV40 has no integer ops):
                     *
                     *   r0 = sample(tex0, tc0 * (1/1024, 1/512))
                     *   r0 = r0 * fp_constants[0].x + fp_constants[0].y
                     *   r0 = floor(r0) / 8.0
                     *   r0 = sign-preserving truncate
                     *   r0 = r0 * fp_constants[1].x + fp_constants[1].y
                     *
                     * So the output depends entirely on those two constants.
                     * Wrong or absent, it produces exactly the repeating stripe
                     * pattern the composite currently shows. */
                    fprintf(stderr, "[uvdbg]   fp_const count=%u mode=%c"
                                    " c0=(%.6f %.6f %.6f %.6f)"
                                    " c1=(%.6f %.6f %.6f %.6f)\n",
                            g.fp_constants.count, g.fp_constant_mode,
                            ld_c2f(g.fp_constants.count > 0u ? g.fp_constants.values[0][0] : 0u),
                            ld_c2f(g.fp_constants.count > 0u ? g.fp_constants.values[0][1] : 0u),
                            ld_c2f(g.fp_constants.count > 0u ? g.fp_constants.values[0][2] : 0u),
                            ld_c2f(g.fp_constants.count > 0u ? g.fp_constants.values[0][3] : 0u),
                            ld_c2f(g.fp_constants.count > 1u ? g.fp_constants.values[1][0] : 0u),
                            ld_c2f(g.fp_constants.count > 1u ? g.fp_constants.values[1][1] : 0u),
                            ld_c2f(g.fp_constants.count > 1u ? g.fp_constants.values[1][2] : 0u),
                            ld_c2f(g.fp_constants.count > 1u ? g.fp_constants.values[1][3] : 0u));
                  }
                  for (u32 vi = 0; vi < 4; vi++) {
                      float pos[4] = {0,0,0,1}, tc[4] = {0,0,0,1};
                      const int okp = fetch_attr(0, vbase, vi, 0, pos);
                      const int okt = fetch_attr(8, vbase, vi, 0, tc);
                      fprintf(stderr, "[uvdbg]   v%u pos%s(%.1f %.1f) tc%s(%.4f %.4f)\n",
                              vi, okp ? "" : "!", pos[0], pos[1],
                              okt ? "" : "!", tc[0], tc[1]);
                  }
              }
          } }
        if (sampled < 0 && LD_DIAG_ENABLED("LD_ALIAS_DBG")) {
            static u32 n_dbg = 0;
            if (PS3_LOG_FIRST(n_dbg, 24)) {
                fprintf(stderr, "[alias-miss] tex %u:0x%08X fmt=0x%02X %ux%u target=%u surf:",
                        t.location, t.offset, t.format, t.width, t.height, target);
                for (u32 i = 0; i < g.n_surfaces; i++)
                    fprintf(stderr, " [%u]%u:0x%08X %ux%u", i, g.surfaces[i].location,
                            g.surfaces[i].offset, g.surfaces[i].w, g.surfaces[i].h);
                fprintf(stderr, "\n");
            }
        }
        if (sampled < 0 && !zeta_pref && g.surfaces[target].location == t.location &&
            g.surfaces[target].offset == t.offset) {
            /* Reads its own render target: sample a copy of it. */
            slots[u] = surface_feedback_srv(target);
            g_ld_bind_surf++;
        } else if (sampled >= 0) {
            /* LD_ALIAS_DBG also reports the HIT. A texture that aliases a render
             * surface when it should not is exactly as interesting as one that
             * fails to alias when it should, and only the miss was visible --
             * so a title whose every bind resolves to a surface (binds[real=0
             * surf=N] in the frame stats) had no way to show WHY. Guitar Hero
             * III does that: every bind lands on a surface and not one real
             * texture is ever created, so the screen stays black. */
            static int alias_dbg = -1;
            if (alias_dbg < 0) alias_dbg = getenv("LD_ALIAS_DBG") != NULL;
            if (alias_dbg) {
                static u32 n_hit = 0;
                if (PS3_LOG_FIRST(n_hit, 24))
                    fprintf(stderr, "[alias-hit] tex %u:0x%08X fmt=0x%02X %ux%u "
                            "-> surface[%d] %u:0x%08X %ux%u" "\n",
                            t.location, t.offset, t.format, t.width, t.height,
                            sampled, g.surfaces[sampled].location,
                            g.surfaces[sampled].offset,
                            g.surfaces[sampled].w, g.surfaces[sampled].h);
            }
            {   /* a smaller texture reads the surface's top-left samples, texel for sample */
                const int sw = surface_window((u32)sampled, &t, alias_dbg);
                if (sw >= 0) { slots[u] = (u32)sw; g_ld_bind_surf++; continue; }
            }
            slots[u] = SRV_SURFACE_BASE + sampled;
            g_ld_bind_surf++;
            int seen = 0;
            for (u32 k = 0; k < n_surf_used; k++) if (surf_used[k] == (u32)sampled) seen = 1;
            if (!seen && n_surf_used < SRV_TABLE_SIZE) surf_used[n_surf_used++] = (u32)sampled;
        } else {
            int sampled_depth = -1;
            /* Mirror the replay-proven depth-RT contract: address and format
             * must match, and the pass must have executed a depth-writing draw.
             * Clear-only zetas intentionally fall through to guest VRAM. */
            int packed_depth = -1;
            if (zeta_pref == 2)
                for (u32 i = 0; i < g.n_zdepths; i++)
                    if (g.zdepths[i].location == t.location &&
                        g.zdepths[i].offset == t.offset &&
                        (current_zslot != 1 + i || self_zeta_read)) {
                        if (zdepth_snapshot(1 + i) && g.zdepths[i].pack) packed_depth = (int)i;
                        break;
                    }
            if (packed_depth >= 0) {
                srv_write_zpack(SRV_ZPACK_BASE + packed_depth, g.zdepths[packed_depth].pack,
                                t.remap & 0xFFFF);
                slots[u] = SRV_ZPACK_BASE + packed_depth;
                g_ld_zdepth_srv_binds++;
                { static unsigned long n = 0;
                  if (++n <= 4)
                      fprintf(stderr, "[zetatrack] zeta #%d %u:0x%X read as A8R8G8B8 (remap 0x%04X)\n",
                              packed_depth, t.location, t.offset, t.remap & 0xFFFF); }
                continue;
            }
            if (ld_tex_reads_zeta_depth(t.format))
                for (u32 i = 0; i < g.n_zdepths; i++)
                    if (g.zdepths[i].location == t.location &&
                        g.zdepths[i].offset == t.offset &&
                        (current_zslot != 1 + i || self_zeta_read)) {
                        if (zdepth_snapshot(1 + i))
                            sampled_depth = (int)i;
                        else {
                            g_ld_zdepth_srv_reject_no_write++;
                            if (!g.zdepths[i].reject_logged &&
                                rsx_live_draw_a010_probe_active()) {
                                g.zdepths[i].reject_logged = 1;
                                fprintf(stderr,
                                    "[zetatrack] a010 reject #%u %u:0x%X "
                                    "draws=%llu dtest=%llu dwrite=%llu "
                                    "both=%llu snapshot=%d\n",
                                    i, g.zdepths[i].location,
                                    g.zdepths[i].offset,
                                    (unsigned long long)g.zdepths[i].draws,
                                    (unsigned long long)
                                        g.zdepths[i].depth_test_draws,
                                    (unsigned long long)
                                        g.zdepths[i].depth_write_draws,
                                    (unsigned long long)
                                        g.zdepths[i].depth_both_draws,
                                    g.zdepths[i].snapshot_valid);
                            }
                        }
                        break;
                    }
            if (sampled_depth >= 0) {
                slots[u] = SRV_ZDEPTH_BASE + sampled_depth;
                g_ld_zdepth_srv_binds++;
                int seen = 0;
                for (u32 k = 0; k < n_zdepth_used; k++)
                    if (zdepth_used[k] == (u32)sampled_depth) seen = 1;
                if (!seen && n_zdepth_used < SRV_TABLE_SIZE)
                    zdepth_used[n_zdepth_used++] = (u32)sampled_depth;
            } else {
                slots[u] = texture_srv_slot(&t);
                if (hd_slot(slots[u])) smp_slots[u] = hd_sampler(&t);
                if (slots[u] == SRV_WHITE) g_ld_bind_white++; else g_ld_bind_real++;
            }
        }
    }

    const u32 vtex_mask = ld_vertex_texture_mask();
    u32 vtex_slots[SRV_TABLE_SIZE];
    for (u32 u = 0; u < SRV_TABLE_SIZE; u++)
        vtex_slots[u] = SRV_WHITE;
    /* Resolve and upload every vertex texture before recording this draw's
     * graphics state.  Cache refresh can retire a texture and flush the open
     * command list; doing that after SetPipelineState/root bindings silently
     * loses those bindings on the replacement list. */
    for (u32 u = 0; u < RSX_DSP_NUM_VERTEX_TEXTURES; u++) {
        if (!((vtex_mask >> u) & 1u)) continue;
        rsx_dsp_vertex_texture vt;
        rsx_dsp_get_vertex_texture(&g.rsx, u, &vt);
        vtex_slots[u] = vertex_texture_srv_slot(&vt);
        if (vtex_slots[u] != SRV_WHITE)
            g_ld_vtex_binds++;
        else
            g_ld_vtex_unsupported++;
    }
    const u32 required_srv_tables = 1u + (vtex_mask != 0);
    if (g.srv_ring_used + required_srv_tables > SRV_RING_TABLES - SRV_RING_SNAPSHOT_RESERVE ||
        sampler_table_needs_flush(smp_slots)) {
        /* Every descriptor referenced by the old command list is consumed
         * before recycling its shader-visible heap entries. Texture upload
         * commands recorded while resolving slots are also completed here;
         * no render-state command for this draw has been recorded yet. */
        ld_flush(LD_FLUSH_DESCRIPTOR_RING);
        if (!g.ready) return;
        g.srv_ring_used = 0; g_ld_ring_epoch++;
        g.smp_ring_used = 0;
    }
    if (g_ups_sun) { ups_numbers(g.list, ld_ups_depth()); g_ld_list_epoch++; }
    /* Behind a smaller scene its depth buffer does not fit the target. */
    const int z_fits = !current_zslot || g.zdepths[current_zslot - 1u].k == g.surfaces[target].k;
    const int z_late = !z_fits && (rsx_dsp_reg(&g.rsx, M_DEPTH_TEST_ENABLE) & 1u) && ld_late_depth(current_zslot, &g.surfaces[target]);

    D3D12_RESOURCE_BARRIER bar = {0};
    bar.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    bar.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    for (u32 k = 0; k < n_surf_used; k++) {
        bar.Transition.pResource = g.surfaces[surf_used[k]].tex;
        bar.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
        bar.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        g.list->lpVtbl->ResourceBarrier(g.list, 1, &bar);
    }
    D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtv_handle(LD_SWAP_BUFFERS + target);
    D3D12_CPU_DESCRIPTOR_HANDLE dsv; int have_dsv = 0;
    if (g.depth) {
        dsv = dsv_handle(z_late ? LD_LATE_DEPTH : current_zslot);
        have_dsv = z_fits || z_late;
        if (!z_fits) { }
        else if (current_zslot) {
            zdepth_t* z = &g.zdepths[current_zslot - 1];
            if (!z->cleared) {
                g.list->lpVtbl->ClearDepthStencilView(
                    g.list, dsv,
                    D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL,
                    1.0f, 0, 0, NULL);
                z->cleared = 1;
                z->had_write = 0;
                g_ld_stats.implicit_depth_clears++;
            }
        } else if (!g.depth_cleared) {
            g.list->lpVtbl->ClearDepthStencilView(g.list, dsv,
                D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL, 1.0f, 0, 0, NULL);
            g.depth_cleared = 1;
            g_ld_stats.implicit_depth_clears++;
        }
    }
    /* What the list already has. Anyone else who sets state on it bumps the epoch. */
    static struct {
        u32 epoch, n_mrt, mrt[4], zslot, have_dsv, stride, stencil, topology;
        ID3D12PipelineState* pso;
        u64 cb, ps_cb;
        D3D12_GPU_DESCRIPTOR_HANDLE table, smp;
        D3D12_VIEWPORT vp; D3D12_RECT sc; float blend[4];
    } on;
    const int fresh = !memo || on.epoch != g_ld_list_epoch;   /* set everything */
    on.epoch = memo ? g_ld_list_epoch : 0u;
#define LD_SETS(field, value) (fresh || memcmp(&on.field, &(value), sizeof on.field)) && (memcpy(&on.field, &(value), sizeof on.field), 1)
    if (fresh || on.n_mrt != n_mrt || memcmp(on.mrt, mrt, sizeof mrt) || on.zslot != current_zslot || on.have_dsv != (u32)have_dsv) {
        on.n_mrt = n_mrt; memcpy(on.mrt, mrt, sizeof mrt); on.zslot = current_zslot; on.have_dsv = (u32)have_dsv;
        D3D12_CPU_DESCRIPTOR_HANDLE rtvs[4];
        rtvs[0] = rtv;
        for (u32 r = 1; r < n_mrt; r++)
            rtvs[r] = rtv_handle(LD_SWAP_BUFFERS + mrt[r]);
        g.list->lpVtbl->OMSetRenderTargets(g.list, n_mrt, rtvs, FALSE,
                                           have_dsv ? &dsv : NULL);
    }
    ID3D12DescriptorHeap* heaps[] = {g.srv_heap, g.smp_heap};
    if (fresh) g.list->lpVtbl->SetDescriptorHeaps(g.list, 2, heaps);
    static struct { u32 view_gen, ring_epoch, slots[SRV_TABLE_SIZE]; D3D12_GPU_DESCRIPTOR_HANDLE h; } last_srv;
    static struct { u32 ring_epoch, slots[SMP_TABLE_SIZE]; D3D12_GPU_DESCRIPTOR_HANDLE h; } last_smp;
    if (!memo || last_srv.view_gen != g_ld_view_gen || last_srv.ring_epoch != g_ld_ring_epoch ||
        memcmp(last_srv.slots, slots, sizeof slots)) {
        last_srv.h = srv_table(slots);
        memcpy(last_srv.slots, slots, sizeof slots);
        last_srv.view_gen = g_ld_view_gen; last_srv.ring_epoch = g_ld_ring_epoch;
    }
    if (!memo || last_smp.ring_epoch != g_ld_ring_epoch || memcmp(last_smp.slots, smp_slots, sizeof smp_slots)) {
        last_smp.h = sampler_table(smp_slots);
        memcpy(last_smp.slots, smp_slots, sizeof smp_slots);
        last_smp.ring_epoch = g_ld_ring_epoch;
    }
    const D3D12_GPU_DESCRIPTOR_HANDLE table = last_srv.h, stbl = last_smp.h;
    D3D12_GPU_DESCRIPTOR_HANDLE vtex_table = {0};
    if (vtex_mask)
        vtex_table = srv_table(vtex_slots);
    u64 descriptor_signature =
        rsx_fp_hash_words(slots, sizeof(slots), 1469598103934665603ull);
    descriptor_signature =
        rsx_fp_hash_words(smp_slots, sizeof(smp_slots), descriptor_signature);
    if (vtex_mask)
        descriptor_signature =
            rsx_fp_hash_words(vtex_slots, sizeof(vtex_slots), descriptor_signature);

    const float W = sf.clip_w ? (float)sf.clip_w : (float)g.width;
    const float H = sf.clip_h ? (float)sf.clip_h : (float)g.height;
    /* The guest viewport is in pixels; an antialiased surface's clip is in
     * samples (aa_sx x aa_sy per pixel), so map NDC over the pixel extent. */
    const float Wv = W / (float)sf.aa_sx;
    const float Hv = H / (float)sf.aa_sy;
    float xf[12] = {1, 1, 1, 0, 0, 0, 0, 0, 1, 0, 0, 1};
    if (vp.scale[0] != 0.0f || vp.translate[0] != 0.0f) {
        xf[0] = vp.scale[0] / (Wv * 0.5f);
        xf[1] = -(vp.scale[1] / (Hv * 0.5f));
        xf[2] = vp.scale[2];
        xf[4] = (vp.translate[0] - Wv * 0.5f) / (Wv * 0.5f);
        xf[5] = -((vp.translate[1] - Hv * 0.5f) / (Hv * 0.5f));
        xf[6] = vp.translate[2];
    }
    /* Polygon offset, constant part: a shift of the final depth, in steps of
     * the guest's depth format (SURFACE_FORMAT depth: 1 = Z16). D3D12's own
     * DepthBias is relative to the depth's exponent on our D32F buffer. */
    { float slope, units;
      if (ld_poly_offset(&slope, &units))
          xf[6] += units / (sf.depth_format == 1u ? 65535.0f : 16777215.0f); }
    if (g_ups_on) ups_shift(xf, Wv, Hv);
    float squeeze = 1.0f;
    int of_view = 0;      /* what reads the view's own picture or depth (turbo's blur, a blast wave) belongs to the view: it keeps its place and stays in a photo.
                           * One of these copies the whole picture into the surface that is shown; without it that one still holds the scene before its light. */
    if (g_ld_over_view && (s_wide < 1.0f || s_over_hidden || s_hdr.on)) {
        for (u32 u = 0; u < 16u; u++) if ((fp_sampled_units >> u) & 1u) {
            rsx_dsp_texture ot; rsx_dsp_get_texture(&g.rsx, u, &ot);
            of_view |= ot.enabled && ot.location == 0u && (ot.offset == LD_SCENE_DEPTH || ot.offset == LD_UPPER || ot.offset == LD_LOWER); }
        if (s_over_hidden && !of_view) g_ld_skip_cur = 1;
    }
    if (g_ld_over_view && s_wide < 1.0f) {
        squeeze = of_view ? 1.0f : s_wide;
        xf[3] = squeeze;
        if (squeeze < 1.0f && prim == PRIM_QUADS && dc.n_verts == 4u) {      /* smaller than the picture: goes in whole, also with a corner in the picture's (an arrow to an opponent) */
            float lo[2] = { 1e30f, 1e30f }, hi[2] = { -1e30f, -1e30f }, fb[4];
            for (u32 v = 0; v < 4u; v++) { const float* a = dc_vertex_attr(v, 0u, fb); for (int c = 0; c < 2; c++) { if (a[c] < lo[c]) lo[c] = a[c]; if (a[c] > hi[c]) hi[c] = a[c]; } }
            const float ow = hi[0] - lo[0], oh = hi[1] - lo[1];
            if (hi[0] > 4.0f || hi[1] > 4.0f ? ow < 1240.0f && oh < 680.0f : ow < 1.94f && oh < 1.94f) xf[3] = -squeeze;      /* in pixels, or -1..1 */
        }
    }
    const ld_hud_opt* const hud = ld_hud_now();
    if (hud) {
        s_hud_draws[hud - s_hud_use]++;
        if (hud->hidden) g_ld_skip_cur = 1;
        xf[8] = hud->scale; xf[9] = hud->dx; xf[10] = hud->dy; xf[11] = hud->alpha;
    }
    /* The constants: the lines of four slots (64 bytes) in which the program reads something, and the block of the draw before when nothing it reads
     * would differ. The rest of a block is old data no shader looks at: ld_vp_const_range takes the slots from the same fields as the translation
     * (emit_src), and a program with an address register gets all. It was all from the lowest to the highest, 2 KB a draw where 130 bytes are read. Whole
     * lines, for upload memory is write combined: one that stays half full goes out slowly. */
    static struct { u32 gen, ring_epoch, at; float xf[12]; u64 lines[2]; } last_cb;
    u64 lines[2] = { ~0ull, ~0ull };
    if (s_vp && s_vp->reads_known) { lines[0] = s_vp->lines[0]; lines[1] = s_vp->lines[1]; }
    if (!memo || last_cb.gen != g.rsx.gen_const || last_cb.ring_epoch != g_ld_ring_epoch || (lines[0] & ~last_cb.lines[0]) ||
        (lines[1] & ~last_cb.lines[1]) || memcmp(last_cb.xf, xf, sizeof xf)) {
        u8* cbdst = g.cb_mapped + g.cb_used;
        for (u32 w = 0; w < 2u; w++)
            for (u64 m = lines[w]; m; m &= m - 1u) {
                const u32 at = (w * 64u + (u32)__builtin_ctzll(m)) * 64u;
                memcpy(cbdst + at, (const u8*)g.rsx.constants + at, 64);
            }
        __declspec(align(64)) float tail[16] = {0};
        memcpy(tail, xf, sizeof xf);
        memcpy(cbdst + 512 * 16, tail, sizeof tail);
        last_cb.gen = g.rsx.gen_const; last_cb.ring_epoch = g_ld_ring_epoch; last_cb.at = g.cb_used;
        last_cb.lines[0] = lines[0]; last_cb.lines[1] = lines[1];
        memcpy(last_cb.xf, xf, sizeof xf);
        g.cb_used += CB_BLOCK_ALIGNED;
    }
    static D3D12_GPU_VIRTUAL_ADDRESS cb_va, ps_va, vb_va, ib_va;
    static const ID3D12Resource* va_of;
    if (va_of != g.cb) {                          /* another frame's buffers (LD_FRAMES) */
        va_of = g.cb;
        cb_va = g.cb->lpVtbl->GetGPUVirtualAddress(g.cb);
        if (g.ps_cb) ps_va = g.ps_cb->lpVtbl->GetGPUVirtualAddress(g.ps_cb);
        vb_va = g.vb->lpVtbl->GetGPUVirtualAddress(g.vb);
        ib_va = g.ib->lpVtbl->GetGPUVirtualAddress(g.ib);
    }
    const u64 cb_at = cb_va + last_cb.at, ps_at = ps_va + ps_cb_offset;

    if (LD_SETS(pso, pso)) g.list->lpVtbl->SetPipelineState(g.list, pso);
    if (fresh) g.list->lpVtbl->SetGraphicsRootSignature(g.list, g.rootsig_x);
    if (LD_SETS(cb, cb_at)) g.list->lpVtbl->SetGraphicsRootConstantBufferView(g.list, 0, cb_at);
    if (ld_fp_constants_buffered() && (LD_SETS(ps_cb, ps_at)))
        g.list->lpVtbl->SetGraphicsRootConstantBufferView(g.list, 4, ps_at);
    if (LD_SETS(table, table)) g.list->lpVtbl->SetGraphicsRootDescriptorTable(g.list, 1, table);
    if (LD_SETS(smp, stbl)) g.list->lpVtbl->SetGraphicsRootDescriptorTable(g.list, 2, stbl);
    if (vtex_mask)
        g.list->lpVtbl->SetGraphicsRootDescriptorTable(
            g.list, 3, vtex_table);

    D3D12_VIEWPORT dvp = {0, 0, W, H, 0.0f, 1.0f};
    D3D12_RECT sc = {
        0, 0,
        (LONG)(g.surfaces[target].w ? g.surfaces[target].w : g.width),
        (LONG)(g.surfaces[target].h ? g.surfaces[target].h : g.height)
    };
    /* Guest scissor, intersected with the surface rect. The nv40 reset value
     * is a full-window 4096x4096; never-written regs read 0 here, so an
     * unwritten scissor means "no scissor". A WRITTEN zero width or height is
     * a real, empty scissor and must clip everything: GH3's gameplay venue
     * sits under a ViewportElement whose clip window is off-screen (scissor
     * x=1039 w=0), and drawing it full-screen painted its never-rendered
     * texture over the whole scene. */
    {
        const u32 sh = rsx_dsp_reg(&g.rsx, M_SCISSOR_HORIZONTAL);
        const u32 sv = rsx_dsp_reg(&g.rsx, M_SCISSOR_VERTICAL);
        /* The scissor is in pixels too: scale it to the sample grid. */
        const LONG ax = (LONG)sf.aa_sx, ay = (LONG)sf.aa_sy;
        const LONG sx = (LONG)(sh & 0xFFFFu) * ax, sw = (LONG)(sh >> 16) * ax;
        const LONG sy = (LONG)(sv & 0xFFFFu) * ay, svh = (LONG)(sv >> 16) * ay;
        const int written = g.rsx.seen[M_SCISSOR_HORIZONTAL >> 2] != 0 ||
                            g.rsx.seen[M_SCISSOR_VERTICAL >> 2] != 0;
        if (written) {
            if (sx > sc.left)            sc.left   = sx;
            if (sy > sc.top)             sc.top    = sy;
            if (sx + sw  < sc.right)     sc.right  = sx + sw;
            if (sy + svh < sc.bottom)    sc.bottom = sy + svh;
            if (hud && (hud->scale != 1.0f || hud->dx != 0.0f || hud->dy != 0.0f)) ld_hud_window(hud, &sc, W, H);
            if (squeeze < 1.0f && (sc.left > 0 || (float)sc.right < W)) {      /* the window goes where its contents go */
                sc.left  = (LONG)(W * 0.5f + ((float)sc.left - W * 0.5f) * squeeze);
                sc.right = (LONG)(W * 0.5f + ((float)sc.right - W * 0.5f) * squeeze + 0.999f); }
            if (sc.right  < sc.left)     sc.right  = sc.left;
            if (sc.bottom < sc.top)      sc.bottom = sc.top;
        }
    }
    if (g.surfaces[target].k > 1u) {
        const LONG k = (LONG)g.surfaces[target].k;
        dvp.Width *= (float)k; dvp.Height *= (float)k;
        sc.left *= k; sc.top *= k; sc.right *= k; sc.bottom *= k;
    }
    if (g_ld_skip_cur) { sc.right = sc.left; sc.bottom = sc.top; }   /* LD_SKIP_PSO */
    { float at; if (have_dsv && ld_db_plain(&at)) dvp.MinDepth = dvp.MaxDepth = at; }
    if (LD_SETS(vp, dvp)) g.list->lpVtbl->RSSetViewports(g.list, 1, &dvp);
    if (LD_SETS(sc, sc)) g.list->lpVtbl->RSSetScissorRects(g.list, 1, &sc);
    /* Blend constant (dynamic), for the CONSTANT_COLOR/ALPHA factors: A8R8G8B8,
     * or 16 bits a channel over two registers on a half-float target. */
    {
        const u32 c  = rsx_dsp_reg(&g.rsx, M_BLEND_COLOR);
        const u32 c2 = rsx_dsp_reg(&g.rsx, M_BLEND_COLOR2);
        float k[4];
        if (sf.color_format == RSX_SURFACE_FMT_F_W16Z16Y16X16) {
            k[0] = (float)(c & 0xFFFFu) / 65535.0f;  k[1] = (float)(c >> 16) / 65535.0f;
            k[2] = (float)(c2 & 0xFFFFu) / 65535.0f; k[3] = (float)(c2 >> 16) / 65535.0f;
        } else {
            k[0] = (float)((c >> 16) & 0xFFu) / 255.0f; k[1] = (float)((c >> 8) & 0xFFu) / 255.0f;
            k[2] = (float)(c & 0xFFu) / 255.0f;         k[3] = (float)(c >> 24) / 255.0f;
        }
        if (LD_SETS(blend, k)) g.list->lpVtbl->OMSetBlendFactor(g.list, k);
    }
    /* Dynamic stencil reference (kept out of the PSO key on purpose). */
    { u32 ref = rsx_dsp_reg(&g.rsx, M_STENCIL_FUNC_REF) & 0xFFu;
      if (g_ups_on) ref = ups_number(&g.rsx, ref, s_vp ? s_vp->hash : 0u, s_vp && s_vp->reads_known ? s_vp->reads : NULL);
      if (LD_SETS(stencil, ref)) g.list->lpVtbl->OMSetStencilRef(g.list, ref); }
    /* Dynamic depth bounds, for a PSO built with the test (the same condition
     * as render_state_t.depth_bounds). The DSV of the current zeta is bound
     * above whether or not the depth test is on -- these draws run with it
     * off -- and the test reads that buffer. Saturated into the depth range
     * as the hardware does; NaN reads as 0. A PSO without the test ignores
     * the values, so nothing resets them. */
    if (g.list1 && have_dsv &&
        (rsx_dsp_reg(&g.rsx, M_DEPTH_BOUNDS_TEST_ENABLE) & 1)) {
        const u32 lo = rsx_dsp_reg(&g.rsx, M_DEPTH_BOUNDS_MIN);
        const u32 hi = rsx_dsp_reg(&g.rsx, M_DEPTH_BOUNDS_MAX);
        float mn, mx;
        memcpy(&mn, &lo, sizeof(mn));
        memcpy(&mx, &hi, sizeof(mx));
        mn = mn > 0.0f ? (mn < 1.0f ? mn : 1.0f) : 0.0f;
        mx = mx > 0.0f ? (mx < 1.0f ? mx : 1.0f) : 0.0f;
        if (mx < mn) mx = mn;        /* D3D12 requires min <= max */
        g.list1->lpVtbl->OMSetDepthBounds(g.list1, mn, mx);
        { static u32 n;
          if (PS3_LOG_FIRST(n, 6))
              fprintf(stderr, "[depth-bounds] frame %u draw to %u:0x%X zeta slot %u: "
                              "bounds %.6f..%.6f (raw %08X/%08X) dtest=%u\n",
                      g_ld_frames, g.surfaces[target].location, g.surfaces[target].offset,
                      current_zslot, mn, mx, lo, hi,
                      rsx_dsp_reg(&g.rsx, M_DEPTH_TEST_ENABLE) & 1); }
    }

    /* The whole ring as one buffer when this draw starts on a whole vertex of it. */
    geom_place place = { g.vb_used, 1, 1, NULL, NULL };
    if (direct) place = ld_geom_place(vertex_stride, g.vb_used);
    const int whole = memo && vertex_stride && place.at % vertex_stride == 0;
    const u32 first_vertex = whole ? place.at / vertex_stride : 0u;
    const u32 view = whole ? vertex_stride : 0u;       /* 0 = a view of its own */
    if (vertex_stride && (fresh || !whole || on.stride != view)) {
        D3D12_VERTEX_BUFFER_VIEW vbv;
        vbv.BufferLocation = vb_va + (whole ? 0u : place.at);
        vbv.StrideInBytes = vertex_stride;
        vbv.SizeInBytes = whole ? (VERT_BUFFER_SIZE + ld_geom_store_bytes()) / vertex_stride * vertex_stride : (u32)draw_vb_bytes;
        g.list->lpVtbl->IASetVertexBuffers(g.list, 0, 1, &vbv);
    }
    if (vertex_stride) on.stride = view;
    { const u32 topology = ld_topology_class(prim) == 1u ? D3D_PRIMITIVE_TOPOLOGY_LINELIST :
                           ld_topology_class(prim) == 2u ? D3D_PRIMITIVE_TOPOLOGY_POINTLIST :
                                                           D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
      if (LD_SETS(topology, topology)) g.list->lpVtbl->IASetPrimitiveTopology(g.list, (D3D_PRIMITIVE_TOPOLOGY)topology); }
    if (fresh) {
        D3D12_INDEX_BUFFER_VIEW ibv;
        ibv.BufferLocation = ib_va;
        ibv.SizeInBytes = INDEX_BUFFER_SIZE;
        ibv.Format = DXGI_FORMAT_R32_UINT;
        g.list->lpVtbl->IASetIndexBuffer(g.list, &ibv);
    }
    {
        const u64 serial = ++g_ld_recent_draw_total;
        ld_recent_draw* draw =
            &g_ld_recent_draws[(serial - 1u) & (LD_RECENT_DRAW_CAP - 1u)];
        memset(draw, 0, sizeof(*draw));
        draw->serial = serial;
        draw->frame = g_ld_frames;
        draw->pso_key = g_ld_current_pso.key;
        draw->descriptor_signature = descriptor_signature;
        draw->vp_start = g_ld_current_pso.vp_start;
        draw->vp_instrs = g_ld_current_pso.vp_instrs;
        draw->fp_location = g_ld_current_pso.fp_location;
        draw->fp_offset = g_ld_current_pso.fp_offset;
        draw->fp_size = g_ld_current_pso.fp_size;
        draw->fp_control = g_ld_current_pso.fp_control;
        draw->cube_mask = g_ld_current_pso.cube_mask;
        draw->vtex_mask = g_ld_current_pso.vtex_mask;
        draw->txl_mask = g_ld_current_pso.txl_mask;
        draw->texture_mask = texture_mask;
        draw->primitive = prim;
        draw->vertices = n_tri;
        draw->target = target;
        draw->zslot = current_zslot;
        draw->clip_x = sf.clip_x;
        draw->clip_y = sf.clip_y;
        draw->clip_w = sf.clip_w;
        draw->clip_h = sf.clip_h;
        draw->srv_ring_used = g.srv_ring_used;
        draw->sampler_ring_used = g.smp_ring_used;
        draw->cb_used = g.cb_used;
        draw->vb_used = place.at;
    }
    zp_before(g.surfaces[target].k);
    if (indexed) {
        if (direct) {
            static int verify = -1; if (verify < 0) verify = getenv("LD_DIRECT_VERIFY") != NULL;
            if (place.commit) ld_direct_commit(g.vb_mapped + place.at, place.hash, place.changed);
            if (verify) ld_geom_verify(&place, vertex_stride);
        }
        g.list->lpVtbl->DrawIndexedInstanced(
            g.list, n_tri, 1, g.ib_used / 4u, (INT)first_vertex - (direct ? (INT)s_direct.lowest : 0), 0);
    } else {
        g.list->lpVtbl->DrawInstanced(g.list, n_tri, 1, first_vertex, 0);
    }
    zp_after();
    if (of_view && s_hdr.on && s_hdr.alpha0 && g.surfaces[target].fmt == DXGI_FORMAT_R8G8B8A8_UNORM) { hdr_uncover(target); s_hdr.copies++; s_hdr.copy_flip = s_ld_flips; }
    if (ld_ct_no_colour(sf.color_target)) {
        /* Nothing reached the colour surface (its write mask is 0): do not
         * record a write, and if nothing else ever wrote it, mark it so the
         * texture loop above does not take it for the content at its
         * address -- there it shadowed the zeta that lives at the same
         * offset. Any real write clears the condition by itself. */
        if (!g.surfaces[target].last_write_serial)
            g.surfaces[target].ct0_ghost = 1;
    } else if (!rsx_dsp_reg(&g.rsx, M_COLOR_MASK) && ld_feedback_gen()) {
        /* Colour mask 0 (stencil and depth-only passes): the colour surface
         * is what it was, so copies taken of it stay good. One mask covers
         * all targets here (apply_render_state). */
    } else {
        ld_surface_note_write(target, LD_SURFACE_WRITE_DRAW);
        for (u32 r = 1; r < n_mrt; r++)
            ld_surface_note_write(mrt[r], LD_SURFACE_WRITE_DRAW);
    }
    if (current_zslot) {
        render_state_t depth_state;
        if (memo) depth_state = s_rs.rs; else decode_render_state(&depth_state);
        zdepth_t* z = &g.zdepths[current_zslot - 1];
        z->draws++;
        z->write_gen++;
        z->pitch = sf.zeta_pitch;
        if (depth_state.depth_test) z->depth_test_draws++;
        if (depth_state.depth_write) z->depth_write_draws++;
        if (depth_state.depth_test && depth_state.depth_write)
            z->depth_both_draws++;
        /* A write-enable bit alone does not prove that this draw produced a
         * usable depth map.  With depth testing disabled RSX does not execute
         * the depth pass represented by this tracked zeta. */
        if (depth_state.depth_test && depth_state.depth_write)
            z->had_write = 1;
        /* A stencil-only draw changes the packed word of a depth map that is
         * already usable. */
        if (z->snapshot_valid && depth_state.stencil_enable && depth_state.s_write_mask)
            z->had_write = 1;
    }
    g_ld_stats.groups_executed++;
    /* The draw is recorded in full; nothing of it is pending on the list. */
    { static u32 since_submit;
      const int every = ld_submit_every();
      if (every && ++since_submit >= (u32)every) { since_submit = 0; ld_submit_nowait(); } }
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.input_vertices += dc.n_source_refs;
    g_ld_profile.total.expanded_vertices += n_tri;
    g_ld_profile.total.legacy_vertex_upload_bytes +=
        (u64)(prim == PRIM_TRIANGLES ? n_tri : dc.n_source_refs) *
        VERT_STRIDE;
    g_ld_profile.total.vertex_upload_bytes += draw_vb_bytes;
#endif

    for (u32 k = 0; k < n_surf_used; k++) {
        bar.Transition.pResource = g.surfaces[surf_used[k]].tex;
        bar.Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        bar.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
        g.list->lpVtbl->ResourceBarrier(g.list, 1, &bar);
    }
    /* A guest-side failure can occur before the next flip even though useful
     * orphanage draws have already reached internal world targets.  Preserve
     * a few progressively later surface snapshots directly from the draw
     * stream so presentation is not a prerequisite for visual diagnosis. */
    if (LD_DIAG_ENABLED("RSX_A010_EAGER_DUMP") &&
        LD_READ_FLAG(g_ld_a010_world_ready) != 0) {
        static u64 eager_origin = 0;
        static u32 eager_sample = 0;
        if (!eager_origin)
            eager_origin = g_ld_stats.groups_executed;
        if (eager_sample < 4u &&
            g_ld_stats.groups_executed >=
                eager_origin + (u64)eager_sample * 32u) {
            CreateDirectoryA("scratch\\a010_probe", NULL);
            for (u32 i = 0; i < g.n_surfaces; i++) {
                const u32 off = g.surfaces[i].offset;
                if (off != 0x00E40000u && off != 0x01800000u &&
                    off != 0x02D10000u && off != 0x02710000u &&
                    off != 0x01440000u)
                    continue;
                char path[256];
                snprintf(path, sizeof(path),
                         "scratch\\a010_probe\\eager_%03u_group_%08llu_"
                         "surface_%02u_off_%08X.ppm",
                         eager_sample,
                         (unsigned long long)g_ld_stats.groups_executed,
                         i, off);
                ld_dump_surface_ppm(path, &g.surfaces[i]);
            }
            fprintf(stderr,
                    "[a010-eager-dump] sample=%u groups=%llu surfaces=%u\n",
                    eager_sample,
                    (unsigned long long)g_ld_stats.groups_executed,
                    g.n_surfaces);
            eager_sample++;
            fflush(stderr);
        }
    }
    if (place.ring) g.vb_used += (u32)draw_vb_bytes;
    g.ib_used += (u32)draw_ib_bytes;
    ld_profile_note_ring_highwater();
}

static void sink_end(void* user, const rsx_dispatch* r)
{
#if defined(YZ_PERF_PROFILE)
    const LONGLONG begin = ld_profile_qpc();
#endif
    sink_end_impl(user, r);
#if defined(YZ_PERF_PROFILE)
    g_ld_profile.total.sink_end_qpc += (u64)(ld_profile_qpc() - begin);
#endif
}

/* The part of a w x h target (guest pixels, drawn at k times) a CLEAR_SURFACE may write: the
 * scissor inside the surface clip, as for a draw; rsx_draw_engine.c eng_clear_rect has the same
 * rule. 0 = nothing, 1 = all of it, 2 = `out`. Twisted Metal's split screen puts two 1024x352
 * views into one picture and then clears the two 256x352 corners beside them: cleared whole, the
 * picture was black behind the HUD, and the second view's depth clear took the first view's
 * depth. A clip smaller than the target alone stays a whole clear. LD_RECT_CLEAR=0 = always
 * whole, as before. */
static int ld_clear_rect(u32 w, u32 h, u32 k, D3D12_RECT* out)
{
    static int on = -1;
    if (on < 0) { const char* e = getenv("LD_RECT_CLEAR"); on = !(e && *e == '0'); }
    if (!on || (!g.rsx.seen[M_SCISSOR_HORIZONTAL >> 2] && !g.rsx.seen[M_SCISSOR_VERTICAL >> 2])) return 1;
    rsx_dsp_surface sf;
    rsx_dsp_get_surface(&g.rsx, &sf);
    const u32 cw = sf.clip_w && sf.clip_w < w ? sf.clip_w : w, ch = sf.clip_h && sf.clip_h < h ? sf.clip_h : h;
    const u32 hr = rsx_dsp_reg(&g.rsx, M_SCISSOR_HORIZONTAL), vr = rsx_dsp_reg(&g.rsx, M_SCISSOR_VERTICAL);
    const u32 x0 = (hr & 0xFFFFu) * sf.aa_sx, y0 = (vr & 0xFFFFu) * sf.aa_sy;
    u32 x1 = x0 + (hr >> 16) * sf.aa_sx, y1 = y0 + (vr >> 16) * sf.aa_sy;
    if (x1 > cw) x1 = cw;
    if (y1 > ch) y1 = ch;
    if (x0 >= x1 || y0 >= y1) return 0;
    if (!x0 && !y0 && x1 == cw && y1 == ch) return 1;
    out->left = (LONG)(x0 * k); out->top = (LONG)(y0 * k);
    out->right = (LONG)(x1 * k); out->bottom = (LONG)(y1 * k);
    static u32 logs;
    if (PS3_LOG_FIRST(logs, 8))
        fprintf(stderr, "[live-draw] clear limited to %u,%u..%u,%u of a %ux%u target\n", x0, y0, x1, y1, w, h);
    return 2;
}

static void sink_clear(void* user, const rsx_dispatch* r, u32 mask)
{
    (void)user; (void)r;
    if (g_ld_movie_mode && !ld_movie_composite_ui_enabled()) return;
    g_ld_stats.clears++;
    if (ld_two_sizes()) ld_frame_step(mask & RSX_CLEAR_DEPTH);
    const u32 target = current_surface();
    if (target == LD_INVALID_SURFACE) { g_ld_stats.clear_drop_surface++; return; }
    if (rsx_live_draw_a010_probe_active() && target < 64)
        g_ld_a010_probe_touched |= 1ull << target;
    if (ld_target_trace_enabled()) {
        static u32 last_clear_target = LD_INVALID_SURFACE;
        const int changed = target != last_clear_target;
        if (changed) {
            ld_trace_target("clear-target", target, mask);
            last_clear_target = target;
        }
        /* A broken scene can issue tens of thousands of clears. Preserve the
         * opening sequence and a periodic heartbeat without turning tracing
         * itself into a scheduler perturbation. Target changes are always
         * emitted above. */
        if (g_ld_stats.clears <= 256 || (g_ld_stats.clears & 1023) == 0) {
            const u32 z = rsx_dsp_clear_zstencil(&g.rsx);
            fprintf(stderr,
                    "[rsx-clear] frame=%u n=%llu target=%u mask=0x%02X "
                    "argb=0x%08X z24=0x%06X stencil=0x%02X\n",
                    g_ld_frames, g_ld_stats.clears, target, mask,
                    rsx_dsp_clear_color(&g.rsx), z >> 8, z & 0xFF);
        }
    }
    if (s_csv_file && s_csv_gate_open) {
        fprintf(s_csv_file, "#clear,%u,0x%X,mask=0x%02X,scissor=0x%08X/0x%08X,cmask=0x%08X,argb=0x%08X\n",
                g_ld_frames, g.surfaces[target].offset, mask,
                rsx_dsp_reg(&g.rsx, M_SCISSOR_HORIZONTAL), rsx_dsp_reg(&g.rsx, M_SCISSOR_VERTICAL),
                rsx_dsp_reg(&g.rsx, M_COLOR_MASK), rsx_dsp_clear_color(&g.rsx));
        fflush(s_csv_file);
    }
    D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtv_handle(LD_SWAP_BUFFERS + target);
    if (mask & (RSX_CLEAR_COLOR_R | RSX_CLEAR_COLOR_G | RSX_CLEAR_COLOR_B | RSX_CLEAR_COLOR_A)) {
        const u32 c = rsx_dsp_clear_color(&g.rsx);
        float col[4] = { ((c >> 16) & 0xFF) / 255.0f, ((c >> 8) & 0xFF) / 255.0f,
                         (c & 0xFF) / 255.0f, ((c >> 24) & 0xFF) / 255.0f };
        /* LD_CLEAR_TEST=1: clear to magenta instead of the guest's colour.
         *
         * This validates the MEASUREMENT, not the renderer. LD_SURF_DUMP
         * reports nonblack=0 for every surface, and every conclusion drawn from
         * that depends on the readback actually being able to see a non-black
         * pixel. If magenta clears still read back as 0, the readback is broken
         * and those conclusions are void. Establish that X would be visible
         * before concluding X never happens. */
        { static int ct = -1;
          if (ct < 0) ct = getenv("LD_CLEAR_TEST") ? 1 : 0;
          if (ct) { col[0] = 1.0f; col[1] = 0.0f; col[2] = 1.0f; col[3] = 1.0f; } }
        D3D12_RECT rc;
        const int part = ld_clear_rect(g.surfaces[target].w, g.surfaces[target].h, g.surfaces[target].k, &rc);
        if (part) {
            g.list->lpVtbl->ClearRenderTargetView(g.list, rtv, col, part == 2 ? 1u : 0u, part == 2 ? &rc : NULL);
            ld_surface_note_write(target, LD_SURFACE_WRITE_CLEAR);
        }
    }
    if ((mask & (RSX_CLEAR_DEPTH | RSX_CLEAR_STENCIL)) && g.depth) {
        rsx_dsp_surface sf;
        rsx_dsp_get_surface(&g.rsx, &sf);
        const u32 zslot = zdepth_get(sf.zeta_location, sf.zeta_offset,
                                     sf.clip_w, sf.clip_h);
        D3D12_RECT rc;
        int part = zslot ? ld_clear_rect(sf.clip_w, sf.clip_h, g.zdepths[zslot - 1].k, &rc) : 1;
        if (!part) return;
        if (zslot && !g.zdepths[zslot - 1].cleared) part = 1;   /* nothing in it yet to keep */
        D3D12_CPU_DESCRIPTOR_HANDLE dsv = dsv_handle(zslot);
        D3D12_CLEAR_FLAGS clear_flags = (D3D12_CLEAR_FLAGS)0;
        if (mask & RSX_CLEAR_DEPTH)
            clear_flags = (D3D12_CLEAR_FLAGS)(clear_flags | D3D12_CLEAR_FLAG_DEPTH);
        if (mask & RSX_CLEAR_STENCIL)
            clear_flags = (D3D12_CLEAR_FLAGS)(clear_flags | D3D12_CLEAR_FLAG_STENCIL);
        /* ZSTENCIL_CLEAR_VALUE is laid out as the zeta is: depth24 << 8 |
         * stencil8 for Z24S8, a bare depth16 for Z16 (SURFACE_FORMAT depth
         * field 1). Read as Z24S8, a Z16 surface's 0xFFFF -- its far plane --
         * would clear it to 255/16777215, nearly the near plane, and every
         * LESS or LEQUAL draw into it would then fail. The nv40 reset
         * 0xFFFFFF00 seeded by rsx_dispatch_init clears to 1.0 / 0. Same
         * decode as the draw engine's clear. */
        {
            const u32 zs = rsx_dsp_reg(&g.rsx, M_ZSTENCIL_CLEAR);
            const int z16 = sf.depth_format == 1u;
            const float cd = !zs ? 1.0f
                           : z16 ? (float)(zs & 0xFFFFu) / 65535.0f
                                 : (float)(zs >> 8) / 16777215.0f;
            g.list->lpVtbl->ClearDepthStencilView(g.list, dsv,
                clear_flags, cd, z16 ? (UINT8)0 : (UINT8)(zs & 0xFFu), part == 2 ? 1u : 0u, part == 2 ? &rc : NULL);
        }
        if (zslot) {
            g.zdepths[zslot - 1].cleared = 1;
            g.zdepths[zslot - 1].write_gen++;
            g.zdepths[zslot - 1].pitch = sf.zeta_pitch;
            if ((mask & RSX_CLEAR_DEPTH) && part == 2) {
                g.zdepths[zslot - 1].had_write = 1;   /* the rest still counts: resolve at the next read */
                g.zdepths[zslot - 1].snapshot_valid = 0;
            } else if (mask & RSX_CLEAR_DEPTH) {
                g.zdepths[zslot - 1].had_write = 0;
                /* Each guest zeta owns a distinct live resource.  A clear
                 * invalidates its older published image; do not resolve it
                 * speculatively.  The first later texture consumer resolves
                 * the newly written pass exactly once. */
                g.zdepths[zslot - 1].snapshot_valid = 0;
            }
        } else {
            if (mask & RSX_CLEAR_DEPTH)
                g.depth_cleared = 1;
        }
    }
}

static void sink_flip(void* user, const rsx_dispatch* r, u32 arg)
{
    (void)user; (void)r;
    const u32 buffer_id = arg & 7u;
    g_ld_flip_requested++;
    g_ld_last_requested_buffer = buffer_id;
    if (g_ld_movie_mode) {
        if (ld_movie_composite_ui_enabled()) ld_movie_capture_overlay();
        g_ld_flip_consumed++;
        g_ld_last_consumed_buffer = buffer_id;
        return;
    }
    rsx_live_draw_present(buffer_id);
    g_ld_flip_consumed++;
    g_ld_last_consumed_buffer = buffer_id;
}

/* ---------------------------------------------------------------------------
 * device / resource setup
 * -----------------------------------------------------------------------*/
static int make_root_signature(void)
{
    D3D12_DESCRIPTOR_RANGE xrange = {0};
    xrange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    xrange.NumDescriptors = SRV_TABLE_SIZE;
    D3D12_DESCRIPTOR_RANGE srange = {0};
    srange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
    srange.NumDescriptors = SMP_TABLE_SIZE;
    D3D12_DESCRIPTOR_RANGE vrange = {0};
    vrange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    vrange.NumDescriptors = RSX_DSP_NUM_VERTEX_TEXTURES;
    vrange.BaseShaderRegister = 16;
    D3D12_ROOT_PARAMETER xp[5] = {0};
    xp[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    xp[0].Descriptor.ShaderRegister = 0;
    xp[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;      /* rsx_live_hud.h: the fading in the pixel programs */
    xp[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    xp[1].DescriptorTable.NumDescriptorRanges = 1;
    xp[1].DescriptorTable.pDescriptorRanges = &xrange;
    xp[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    xp[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    xp[2].DescriptorTable.NumDescriptorRanges = 1;
    xp[2].DescriptorTable.pDescriptorRanges = &srange;
    xp[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    xp[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    xp[3].DescriptorTable.NumDescriptorRanges = 1;
    xp[3].DescriptorTable.pDescriptorRanges = &vrange;
    xp[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
    xp[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    xp[4].Descriptor.ShaderRegister = 1;
    xp[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_STATIC_SAMPLER_DESC vsmp[RSX_DSP_NUM_VERTEX_TEXTURES] = {0};
    for (u32 i = 0; i < RSX_DSP_NUM_VERTEX_TEXTURES; i++) {
        vsmp[i].Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
        vsmp[i].AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        vsmp[i].AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        vsmp[i].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        vsmp[i].MaxLOD = D3D12_FLOAT32_MAX;
        vsmp[i].ShaderRegister = i;
        vsmp[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
    }
    D3D12_ROOT_SIGNATURE_DESC rsd = {0};
    rsd.NumParameters = 5; rsd.pParameters = xp;
    rsd.NumStaticSamplers = RSX_DSP_NUM_VERTEX_TEXTURES;
    rsd.pStaticSamplers = vsmp;
    rsd.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
    ID3DBlob* sig = NULL; ID3DBlob* err = NULL;
    if (FAILED(D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1, &sig, &err))) {
        if (err) err->lpVtbl->Release(err); return -1;
    }
    HRESULT hr = g.dev->lpVtbl->CreateRootSignature(g.dev, 0, sig->lpVtbl->GetBufferPointer(sig),
                                                    sig->lpVtbl->GetBufferSize(sig),
                                                    &IID_ID3D12RootSignature, (void**)&g.rootsig_x);
    sig->lpVtbl->Release(sig);
    return SUCCEEDED(hr) ? 0 : -1;
}

static int make_depth_snapshot_pipeline(void)
{
    static const char source[] =
        "Texture2D<float> depth_source : register(t0);\n"
        "Texture2D<uint2> stencil_source : register(t1);\n"
        "RWTexture2D<float> depth_destination : register(u0);\n"
        "RWTexture2D<unorm float4> pack_destination : register(u1);\n"
        "[numthreads(8, 8, 1)]\n"
        "void main(uint3 id : SV_DispatchThreadID) {\n"
        /* No look at the size: a write beside the texture does nothing, and Wine's compiler has no GetDimensions for this kind. */
        "    float d = depth_source.Load(int3(id.xy, 0));\n"
        "    depth_destination[id.xy] = d;\n"
        "    uint z = (uint)round(saturate(d) * 16777215.0);\n"
        "    pack_destination[id.xy] = float4((z >> 16) & 255, (z >> 8) & 255, z & 255,\n"
        "                                     stencil_source.Load(int3(id.xy, 0)).g) / 255.0;\n"
        "}\n";
    ID3DBlob* shader = NULL;
    ID3DBlob* errors = NULL;
    HRESULT hr = D3DCompile(
        source, sizeof(source) - 1u, "depth_snapshot_compute", NULL, NULL,
        "main", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
        &shader, &errors);
    if (FAILED(hr)) {
        fprintf(stderr,
                "[zetatrack] depth snapshot shader compile failed "
                "hr=0x%08lX: %s\n",
                (unsigned long)hr,
                errors ? (const char*)errors->lpVtbl->GetBufferPointer(errors)
                       : "<no diagnostics>");
        if (errors) errors->lpVtbl->Release(errors);
        return -1;
    }
    if (errors) errors->lpVtbl->Release(errors);

    D3D12_DESCRIPTOR_RANGE ranges[2] = {0};
    ranges[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    ranges[0].NumDescriptors = 2;   /* t0 depth, t1 stencil */
    ranges[0].BaseShaderRegister = 0;
    ranges[1].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
    ranges[1].NumDescriptors = 2;   /* u0 depth R32F, u1 packed RGBA8 */
    ranges[1].BaseShaderRegister = 0;
    D3D12_ROOT_PARAMETER parameters[2] = {0};
    for (u32 i = 0; i < 2; ++i) {
        parameters[i].ParameterType =
            D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        parameters[i].DescriptorTable.NumDescriptorRanges = 1;
        parameters[i].DescriptorTable.pDescriptorRanges = &ranges[i];
        parameters[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    }
    D3D12_ROOT_SIGNATURE_DESC description = {0};
    description.NumParameters = 2;
    description.pParameters = parameters;
    ID3DBlob* serialized = NULL;
    ID3DBlob* signature_errors = NULL;
    hr = D3D12SerializeRootSignature(
        &description, D3D_ROOT_SIGNATURE_VERSION_1,
        &serialized, &signature_errors);
    if (FAILED(hr)) {
        fprintf(stderr,
                "[zetatrack] depth snapshot root signature failed "
                "hr=0x%08lX: %s\n",
                (unsigned long)hr,
                signature_errors
                    ? (const char*)signature_errors->lpVtbl->GetBufferPointer(
                          signature_errors)
                    : "<no diagnostics>");
        if (signature_errors)
            signature_errors->lpVtbl->Release(signature_errors);
        shader->lpVtbl->Release(shader);
        return -1;
    }
    if (signature_errors)
        signature_errors->lpVtbl->Release(signature_errors);
    hr = g.dev->lpVtbl->CreateRootSignature(
        g.dev, 0, serialized->lpVtbl->GetBufferPointer(serialized),
        serialized->lpVtbl->GetBufferSize(serialized),
        &IID_ID3D12RootSignature, (void**)&g.depth_snapshot_rootsig);
    serialized->lpVtbl->Release(serialized);
    if (FAILED(hr)) {
        shader->lpVtbl->Release(shader);
        return -1;
    }

    D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline = {0};
    pipeline.pRootSignature = g.depth_snapshot_rootsig;
    pipeline.CS.pShaderBytecode = shader->lpVtbl->GetBufferPointer(shader);
    pipeline.CS.BytecodeLength = shader->lpVtbl->GetBufferSize(shader);
    hr = g.dev->lpVtbl->CreateComputePipelineState(
        g.dev, &pipeline, &IID_ID3D12PipelineState,
        (void**)&g.depth_snapshot_pso);
    shader->lpVtbl->Release(shader);
    return SUCCEEDED(hr) ? 0 : -1;
}

int rsx_live_draw_init(void* hwnd, u32 width, u32 height,
                       rsx_live_guest_ptr_fn guest_fn, void* guest_user)
{
    if (!rsx_live_draw_enabled()) return 0;
    /* The live renderer paces presents its own way; the shared ring has no
     * half here. */
    if (rsx_present_thread_requested()) rsx_present_thread_unsupported("live draw", NULL);
    if (g.ready) return 0;
    ld_present_measure_init();
#if defined(YZ_PERF_PROFILE)
    memset(&g_ld_profile, 0, sizeof(g_ld_profile));
    {
        LARGE_INTEGER frequency;
        QueryPerformanceFrequency(&frequency);
        g_ld_profile.qpc_frequency = frequency.QuadPart;
        g_ld_profile.previous_present_qpc = ld_profile_qpc();
    }
#endif
    g.width = width; g.height = height;
    g.guest_ptr = guest_fn; g.guest_user = guest_user;
    {
        const char* requested = getenv("RSX_FP_CONSTANT_MODE");
        char mode = 'B';
        if (requested && requested[0]) {
            if ((requested[0] == 'L' || requested[0] == 'l') &&
                (!requested[1] ||
                 _stricmp(requested, "literal") == 0))
                mode = 'L';
            else if ((requested[0] == 'B' || requested[0] == 'b') &&
                     (!requested[1] ||
                      _stricmp(requested, "buffered") == 0))
                mode = 'B';
            else
                fprintf(
                    stderr,
                    "[rsx-fp-constants] unknown "
                    "RSX_FP_CONSTANT_MODE='%s'; using buffered\n",
                    requested);
        }
        g.fp_constant_mode = mode;
        fprintf(
            stderr,
            "[rsx-fp-constants] mode=%s (startup-selected) "
            "d3dcompile_flags1=0x0 d3dcompile_flags2=0x0\n",
            ld_fp_constant_mode_name());
    }
    {
        const char* requested = getenv("RSX_VERTEX_MODE");
        const char* old_path = getenv("RSX_VERTEX_PATH");
        char mode = 'C';
        if (requested && requested[0] && !requested[1]) {
            mode = (char)toupper((unsigned char)requested[0]);
        } else if (!requested && old_path) {
            mode = strcmp(old_path, "compact") == 0 ? 'C' : 'L';
        }
        switch (mode) {
        case 'L':
            g.vertex_features = 0;
            break;
        case 'H':
            g.vertex_features = LD_VERTEX_HOIST_FETCH;
            break;
        case 'M':
            g.vertex_features =
                LD_VERTEX_HOIST_FETCH | LD_VERTEX_MASK_SIGNATURE;
            break;
        case 'C':
            g.vertex_features =
                LD_VERTEX_HOIST_FETCH | LD_VERTEX_MASK_SIGNATURE |
                LD_VERTEX_COMPACT_PAYLOAD;
            break;
        default:
            fprintf(stderr,
                    "[rsx-vertex] unknown RSX_VERTEX_MODE='%s'; "
                    "using C\n",
                    requested ? requested : "");
            mode = 'C';
            g.vertex_features =
                LD_VERTEX_HOIST_FETCH | LD_VERTEX_MASK_SIGNATURE |
                LD_VERTEX_COMPACT_PAYLOAD;
            break;
        }
        g.vertex_mode = mode;
#if !defined(YZ_PERF_CLEAN)
        const char* diag_dir = getenv("RSX_VERTEX_DIAG_DIR");
        if (diag_dir && diag_dir[0]) {
            strncpy(
                g.vertex_diag_dir, diag_dir,
                sizeof(g.vertex_diag_dir) - 1u);
            g.vertex_diag_dir[sizeof(g.vertex_diag_dir) - 1u] = '\0';
        }
#endif
        fprintf(stderr,
                "[rsx-vertex] mode=%s features=0x%X "
                "(startup-selected)\n",
                ld_vertex_mode_name(), g.vertex_features);
    }
    g_ld_flip_requested = 0;
    g_ld_flip_consumed = 0;
    g_ld_last_requested_buffer = UINT32_MAX;
    g_ld_last_consumed_buffer = UINT32_MAX;
    g_ld_last_present_target = UINT32_MAX;
#if !defined(YZ_PERF_CLEAN)
    g_ld_surface_generation = 0;
    g_ld_surface_resource_serial = 0;
    g_ld_guest_blit_generation = 0;
    g_ld_present_copy_generation = 0;
    g_ld_vertex_constant_ring_recycles = 0;
    g_ld_frame_vertex_constant_ring_recycles = 0;
    g_ld_fifo_get = 0;
    g_ld_fifo_put = 0;
    InterlockedExchange(&g_ld_diag_post_movie_pending, 0);
    InterlockedExchange(&g_ld_diag_post_movie_presents, 0);
#endif
    g_ld_last_dump_fingerprint = 0;
    memset(g_ld_layout_cache, 0, sizeof(g_ld_layout_cache));
    g_ld_layout_cache_count = 0;

    ld_enable_debug_layer();
    ld_enable_dred();
    IDXGIFactory4* factory = NULL;
    if (FAILED(CreateDXGIFactory1(&IID_IDXGIFactory4, (void**)&factory))) return -1;
    /* The high-performance adapter first, then the default one, then WARP
     * (rsx_d3d12_device.h); D3D12CreateDevice(NULL) alone is the integrated
     * GPU on a dual-GPU laptop. */
    if (rsx_d3d12_create_device(factory, &g.dev, "live renderer",
                                DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE) < 0) {
        factory->lpVtbl->Release(factory); return -1;
    }
#if defined(YZ_PERF_PROFILE)
    {
        LUID luid = {0};
        g.dev->lpVtbl->GetAdapterLuid(g.dev, &luid);
        factory->lpVtbl->EnumAdapterByLuid(
            factory, luid, &IID_IDXGIAdapter3,
            (void**)&g_ld_profile.adapter);
    }
#endif
    ld_open_info_queue();
    D3D12_COMMAND_QUEUE_DESC qd = {0};
    g.dev->lpVtbl->CreateCommandQueue(g.dev, &qd, &IID_ID3D12CommandQueue, (void**)&g.queue);
    g.dev->lpVtbl->CreateCommandAllocator(g.dev, D3D12_COMMAND_LIST_TYPE_DIRECT,
                                          &IID_ID3D12CommandAllocator, (void**)&g.alloc);
    g.dev->lpVtbl->CreateCommandList(g.dev, 0, D3D12_COMMAND_LIST_TYPE_DIRECT, g.alloc, NULL,
                                     &IID_ID3D12GraphicsCommandList, (void**)&g.list);
    if (g.queue) g.queue->lpVtbl->SetName(g.queue, L"rsx-live-queue");
    if (g.list) g.list->lpVtbl->SetName(g.list, L"rsx-live-list");
    ld_depth_bounds_init();
    g.dev->lpVtbl->CreateFence(g.dev, 0, D3D12_FENCE_FLAG_NONE, &IID_ID3D12Fence, (void**)&g.fence);
    g.fence_event = CreateEventA(NULL, FALSE, FALSE, NULL);

    /* swap chain bound to the runtime's HWND */
    DXGI_SWAP_CHAIN_DESC1 scd = {0};
    scd.Width = width; scd.Height = height; scd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    scd.SampleDesc.Count = 1; scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    scd.BufferCount = LD_SWAP_BUFFERS; scd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    ld_tearing_ask(factory); scd.Flags = ld_swap_flags();
    IDXGISwapChain1* sc1 = NULL;
    if (FAILED(g_rsx_d3d.create_swapchain ? g_rsx_d3d.create_swapchain((IUnknown*)g.queue, (HWND)hwnd, &scd, &sc1)
            : factory->lpVtbl->CreateSwapChainForHwnd(factory, (IUnknown*)g.queue, (HWND)hwnd, &scd, NULL, NULL, &sc1))) {
        factory->lpVtbl->Release(factory); return -1;
    }
    sc1->lpVtbl->QueryInterface(sc1, &IID_IDXGISwapChain3, (void**)&g.swap);
    sc1->lpVtbl->Release(sc1);
    s_ld_hwnd = (HWND)hwnd; s_out_w = width; s_out_h = height;
    /* The window does its own Alt+Enter (borderless, rsx_null_backend.c). */
    factory->lpVtbl->MakeWindowAssociation(factory, (HWND)hwnd, DXGI_MWA_NO_ALT_ENTER);
    factory->lpVtbl->Release(factory);

    /* RTV heap: [0..1] backbuffers, [2..] surface cache */
    D3D12_DESCRIPTOR_HEAP_DESC hd = {0};
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    hd.NumDescriptors = LD_SWAP_BUFFERS + MAX_SURFACES;
    g.dev->lpVtbl->CreateDescriptorHeap(g.dev, &hd, &IID_ID3D12DescriptorHeap, (void**)&g.rtv_heap);
    g.rtv_step = g.dev->lpVtbl->GetDescriptorHandleIncrementSize(g.dev, D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    for (u32 i = 0; i < LD_SWAP_BUFFERS; i++) {
        g.swap->lpVtbl->GetBuffer(g.swap, i, &IID_ID3D12Resource, (void**)&g.backbuf[i]);
        g.dev->lpVtbl->CreateRenderTargetView(g.dev, g.backbuf[i], NULL, rtv_handle(i));
    }

    /* upload arena */
    D3D12_HEAP_PROPERTIES hp = {0}; hp.Type = D3D12_HEAP_TYPE_UPLOAD;
    D3D12_RESOURCE_DESC bd = {0};
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; bd.Width = UPLOAD_SIZE;
    bd.Height = 1; bd.DepthOrArraySize = 1; bd.MipLevels = 1;
    bd.Format = DXGI_FORMAT_UNKNOWN; bd.SampleDesc.Count = 1;
    bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    g.dev->lpVtbl->CreateCommittedResource(g.dev, &hp, D3D12_HEAP_FLAG_NONE, &bd,
        D3D12_RESOURCE_STATE_GENERIC_READ, NULL, &IID_ID3D12Resource, (void**)&g.upload);
    D3D12_RANGE rr = {0, 0};
    g.upload->lpVtbl->Map(g.upload, 0, &rr, (void**)&g.upload_mapped);

    bd.Width = (u64)VERT_BUFFER_SIZE + ld_geom_store_bytes();
    g.dev->lpVtbl->CreateCommittedResource(g.dev, &hp, D3D12_HEAP_FLAG_NONE, &bd,
        D3D12_RESOURCE_STATE_GENERIC_READ, NULL, &IID_ID3D12Resource, (void**)&g.vb);
    g.vb->lpVtbl->Map(g.vb, 0, &rr, (void**)&g.vb_mapped);

    bd.Width = INDEX_BUFFER_SIZE;
    g.dev->lpVtbl->CreateCommittedResource(g.dev, &hp, D3D12_HEAP_FLAG_NONE, &bd,
        D3D12_RESOURCE_STATE_GENERIC_READ, NULL, &IID_ID3D12Resource, (void**)&g.ib);
    g.ib->lpVtbl->Map(g.ib, 0, &rr, (void**)&g.ib_mapped);

    bd.Width = CB_RING_BYTES;
    g.dev->lpVtbl->CreateCommittedResource(g.dev, &hp, D3D12_HEAP_FLAG_NONE, &bd,
        D3D12_RESOURCE_STATE_GENERIC_READ, NULL, &IID_ID3D12Resource, (void**)&g.cb);
    g.cb->lpVtbl->Map(g.cb, 0, &rr, (void**)&g.cb_mapped);

    bd.Width = PS_CB_RING_BYTES;
    g.dev->lpVtbl->CreateCommittedResource(
        g.dev, &hp, D3D12_HEAP_FLAG_NONE, &bd,
        D3D12_RESOURCE_STATE_GENERIC_READ, NULL,
        &IID_ID3D12Resource, (void**)&g.ps_cb);
    if (g.ps_cb)
        g.ps_cb->lpVtbl->Map(
            g.ps_cb, 0, &rr, (void**)&g.ps_cb_mapped);

    /* SRV heaps */
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    hd.NumDescriptors = SRV_CPU_HEAP_SLOTS; hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    g.dev->lpVtbl->CreateDescriptorHeap(g.dev, &hd, &IID_ID3D12DescriptorHeap, (void**)&g.srv_cpu_heap);
    hd.NumDescriptors = SRV_RING_TABLES * SRV_TABLE_SIZE;
    hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    g.dev->lpVtbl->CreateDescriptorHeap(g.dev, &hd, &IID_ID3D12DescriptorHeap, (void**)&g.srv_heap);
    g.srv_step = g.dev->lpVtbl->GetDescriptorHandleIncrementSize(g.dev, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

    /* sampler heaps */
    D3D12_DESCRIPTOR_HEAP_DESC shd = {0};
    shd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER;
    shd.NumDescriptors = SMP_CACHE_SLOTS + 1; shd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    g.dev->lpVtbl->CreateDescriptorHeap(g.dev, &shd, &IID_ID3D12DescriptorHeap, (void**)&g.smp_cpu_heap);
    shd.NumDescriptors = SMP_RING_TABLES * SMP_TABLE_SIZE;
    shd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    g.dev->lpVtbl->CreateDescriptorHeap(g.dev, &shd, &IID_ID3D12DescriptorHeap, (void**)&g.smp_heap);
    g.smp_step = g.dev->lpVtbl->GetDescriptorHandleIncrementSize(g.dev, D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER);
    /* Fail init (fall back to null present) rather than crash later if any
     * shader-visible/CPU descriptor heap didn't create -- e.g. an over-limit
     * sampler heap would return NULL here and fault in sampler_table. */
    if (!g.srv_cpu_heap || !g.srv_heap || !g.smp_cpu_heap || !g.smp_heap) {
        fprintf(stderr, "[live-draw] descriptor heap alloc failed "
                "(srv_cpu=%p srv=%p smp_cpu=%p smp=%p)\n",
                (void*)g.srv_cpu_heap, (void*)g.srv_heap,
                (void*)g.smp_cpu_heap, (void*)g.smp_heap);
        return -1;
    }
    {
        D3D12_SAMPLER_DESC def = {0};
        def.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        def.AddressU = def.AddressV = def.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        def.MaxLOD = D3D12_FLOAT32_MAX; def.MaxAnisotropy = 1;
        g.dev->lpVtbl->CreateSampler(g.dev, &def, smp_cpu(SMP_DEFAULT));
    }

    /* depth */
    D3D12_DESCRIPTOR_HEAP_DESC dhd = {0};
    dhd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
    dhd.NumDescriptors = 2 + MAX_SURFACES;                /* the last: LD_LATE_DEPTH */
    g.dev->lpVtbl->CreateDescriptorHeap(g.dev, &dhd, &IID_ID3D12DescriptorHeap, (void**)&g.dsv_heap);
    g.dsv_step = g.dev->lpVtbl->GetDescriptorHandleIncrementSize(
        g.dev, D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
    {
        D3D12_HEAP_PROPERTIES dhp = {0}; dhp.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC drd = {0};
        drd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        drd.Width = width; drd.Height = height; drd.DepthOrArraySize = 1;
        drd.MipLevels = 1; drd.Format = DXGI_FORMAT_D32_FLOAT_S8X24_UINT; drd.SampleDesc.Count = 1;
        drd.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
        D3D12_CLEAR_VALUE dcv = {0}; dcv.Format = drd.Format; dcv.DepthStencil.Depth = 1.0f;
        if (SUCCEEDED(g.dev->lpVtbl->CreateCommittedResource(g.dev, &dhp, D3D12_HEAP_FLAG_NONE, &drd,
                D3D12_RESOURCE_STATE_DEPTH_WRITE, &dcv, &IID_ID3D12Resource, (void**)&g.depth))) {
            D3D12_CPU_DESCRIPTOR_HANDLE dh;
            g.dsv_heap->lpVtbl->GetCPUDescriptorHandleForHeapStart(g.dsv_heap, &dh);
            g.dev->lpVtbl->CreateDepthStencilView(g.dev, g.depth, NULL, dh);
        } else {
            g.depth = NULL;
        }
    }

    if (make_root_signature() != 0 ||
        make_depth_snapshot_pipeline() != 0)
        return -1;

    static const u8 white[4] = {255, 255, 255, 255};
    g.white_tex = create_texture_rgba(white, 1, 1);
    if (g.white_tex) srv_write(SRV_WHITE, g.white_tex);

    /* dispatcher + sink */
    rsx_dispatch_sink sink = {0};
    sink.user = &g;
    sink.clear = sink_clear;
    sink.begin = sink_begin;
    sink.end = sink_end;
    sink.draw_arrays = sink_draw_arrays;
    sink.inline_array = sink_inline_array;
    sink.draw_index_array = sink_draw_index;
    sink.flip = sink_flip;
    sink.immediate_vertex = sink_immediate_vertex;
    rsx_dispatch_init(&g.rsx, &sink);

    g.ready = 1;
    g.enabled = 1;
    return 0;
}

#include "rsx_prepare.h"   /* the whole list of pipelines, before the title runs */

void rsx_live_draw_seed_registers(const u32* regs, u32 count)
{
    if (g.ready) rsx_dispatch_seed_registers(&g.rsx, regs, count);
}
void rsx_live_draw_seed_transform_program(const u32* words, u32 count)
{
    if (g.ready) rsx_dispatch_seed_transform_program(&g.rsx, words, count);
}
void rsx_live_draw_seed_transform_constants(const u32* words, u32 count)
{
    if (g.ready) rsx_dispatch_seed_transform_constants(&g.rsx, words, count);
}

void rsx_live_draw_set_display_buffer(
    u32 buffer_id, u32 location, u32 offset, u32 pitch, u32 width, u32 height)
{
    if (buffer_id >= 8) return;
    display_buffer_t* display = &g.display_buffers[buffer_id];
    display->location = location;
    display->offset = offset;
    display->pitch = pitch;
    display->width = width;
    display->height = height;
    display->valid = width && height;
    display->resolve_src = 0;
    fprintf(stderr,
            "[live-draw] display buffer %u = loc%u:0x%08X pitch=%u %ux%u\n",
            buffer_id, location, offset, pitch, width, height);
}

/* A run of transform program / constant words in one call; 0 = not taken, feed the words one
 * by one. Also not while a movie or the debug layer needs the per-word lock. */
int rsx_live_draw_run(u32 method, u32 step, const u8* src, u32 count)
{
    static int trace = -1;
    if (trace < 0) trace = getenv("RSX_VERTEX_STATE_TRACE") ? 1 : 0;
    if (!g_ld_draw_memo || trace || ld_movie_composite_ui_enabled() || g_ld_debug_layer_enabled ||
        g_ld_movie_mode || !g.ready) return 0;
    rsx_dispatch_run(&g.rsx, method, step, src, count);
    return 1;
}

int rsx_live_draw_upload_run(u32 method, const u8* src, u32 count)
{
    if (ld_movie_composite_ui_enabled() || g_ld_debug_layer_enabled || g_ld_movie_mode || !g.ready) return 0;
    return rsx_dispatch_upload_run(&g.rsx, method, src, count);
}

void rsx_live_draw_method(u32 method, u32 arg)
{
    /* Bounded ingress trace for the a010 live-vs-capture comparison.  Keep the
     * raw method (including its FIFO subchannel bits) visible: if an SPU-built
     * command list binds NV4097 on a different subchannel, feeding the raw
     * 0x2xxx-shifted method into the canonical dispatcher silently stores the
     * state in the wrong register bank. */
    static int state_trace = -1;
    static u32 state_trace_lines = 0;
    if (state_trace < 0)
        state_trace = getenv("RSX_VERTEX_STATE_TRACE") ? 1 : 0;
    if (state_trace && state_trace_lines < 512) {
        const u32 canonical = method & 0x1FFCu;
        const int vertex_texture =
            canonical >= 0x0900u && canonical < 0x0980u;
        const int vertex_format =
            canonical >= 0x1740u && canonical < 0x1780u;
        const int frequency_divider = canonical == 0x1FC0u;
        if (vertex_texture || vertex_format || frequency_divider) {
            fprintf(stderr,
                    "[rsx-vstate] frame=%u raw=0x%04X sub=%u canonical=0x%04X "
                    "arg=0x%08X\n",
                    g_ld_frames, method & 0xFFFFu, (method >> 13) & 7u,
                    canonical, arg);
            fflush(stderr);
            state_trace_lines++;
        }
    }

    const int composite = ld_movie_composite_ui_enabled();
    const int serialized = composite || g_ld_debug_layer_enabled;
    if (serialized) {
        for (;;) {
            if (g_ld_movie_mode || g_ld_host_waiting) {
                while (g_ld_host_waiting)
                    SwitchToThread();
                AcquireSRWLockExclusive(&g_ld_access_lock);
                if (!g.ready) {
                    ReleaseSRWLockExclusive(&g_ld_access_lock);
                    return;
                }
                if (g_ld_movie_mode && !composite) {
                    if (g_ld_movie_track_rsx < 0)
                        g_ld_movie_track_rsx =
                            getenv("RSX_MOVIE_TRACK") ? 1 : 0;
                    if (!g_ld_movie_track_rsx) {
                        ReleaseSRWLockExclusive(&g_ld_access_lock);
                        return;
                    }
                }
                rsx_dispatch_method(&g.rsx, method, arg);
                ReleaseSRWLockExclusive(&g_ld_access_lock);
                return;
            }
            InterlockedIncrement(&g_ld_guest_active);
            MemoryBarrier();
            if (!g_ld_movie_mode && !g_ld_host_waiting) {
                if (g.ready)
                    rsx_dispatch_method(&g.rsx, method, arg);
                InterlockedDecrement(&g_ld_guest_active);
                return;
            }
            InterlockedDecrement(&g_ld_guest_active);
        }
    }

    if (!g.ready) return;
    if (g_ld_movie_mode) {
        if (g_ld_movie_track_rsx < 0)
            g_ld_movie_track_rsx = getenv("RSX_MOVIE_TRACK") ? 1 : 0;
        if (!g_ld_movie_track_rsx) return;
    }
    rsx_dispatch_method(&g.rsx, method, arg);
}

void rsx_live_draw_set_movie_mode(int on)
{
    static unsigned long long suppressed_at_start = 0;
    const int composite = ld_movie_composite_ui_enabled();
    const int serialized = composite || g_ld_debug_layer_enabled;
    if (on && rsx_live_draw_a010_probe_active()) {
        fprintf(stderr,
                "[a010-probe] END movie-mode live_frame=%u elapsed_frames=%u "
                "surfaces=%u samples=%u touched=0x%016llX\n",
                g_ld_frames, g_ld_frames - g_ld_a010_probe_start_frame,
                g.n_surfaces, g_ld_a010_probe_sample,
                (unsigned long long)g_ld_a010_probe_touched);
        fflush(stderr);
        InterlockedExchange(&g_ld_a010_probe_active, 0);
    }
    if (serialized) {
        InterlockedExchange(&g_ld_host_waiting, 1);
        if (on) InterlockedExchange((volatile LONG*)&g_ld_movie_mode, 1);
        while (LD_READ_FLAG(g_ld_guest_active) != 0)
            SwitchToThread();
        AcquireSRWLockExclusive(&g_ld_access_lock);
    }
    if (on) {
        suppressed_at_start = g_ld_stats.packets_movie;
        if (composite) ld_movie_overlay_begin();
        else g_ld_movie_mode = 1;
    } else {
        if (composite) {
            g.movie_overlay_valid = 0;
            /* Do not expose a partially rendered auth/fade surface between
             * the last host movie frame and the next clean guest scene. */
            ld_flush(LD_FLUSH_MOVIE);
            const float black[4] = {0, 0, 0, 1};
            for (u32 i = 0; i < g.n_surfaces; i++) {
                g.list->lpVtbl->ClearRenderTargetView(
                    g.list, rtv_handle(LD_SWAP_BUFFERS + i), black, 0, NULL);
                ld_surface_note_write(i, LD_SURFACE_WRITE_OTHER);
            }
            if (g.n_surfaces) ld_flush(LD_FLUSH_MOVIE);
            ld_movie_reset_rings();
            InterlockedExchange((volatile LONG*)&g_ld_movie_mode, 0);
            fprintf(stderr, "[movie-ui] compositor disarmed after %llu guest overlays\n",
                    (unsigned long long)g.movie_overlay_frames);
            fflush(stderr);
        } else {
            g_ld_movie_mode = 0;
        }
        if (!composite && g_ld_movie_track_rsx > 0) {
            fprintf(stderr,
                    "[live-draw] movie handoff: tracked RSX state, suppressed %llu guest draw packets\n",
                    g_ld_stats.packets_movie - suppressed_at_start);
            fflush(stderr);
        }
#if !defined(YZ_PERF_CLEAN)
        if (g.vertex_diag_dir[0]) {
            InterlockedExchange(&g_ld_diag_post_movie_presents, 0);
            InterlockedExchange(&g_ld_diag_post_movie_pending, 1);
        }
#endif
    }
    ld_vertex_diag_emit(on ? "movie-begin" : "movie-end", 0);
    if (serialized) {
        ReleaseSRWLockExclusive(&g_ld_access_lock);
        InterlockedExchange(&g_ld_host_waiting, 0);
    }
}

u32 rsx_live_draw_get_frames(void) { return g_ld_frames; }

void rsx_live_draw_set_fifo_position(u32 get, u32 put)
{
#if defined(YZ_PERF_CLEAN)
    (void)get;
    (void)put;
#else
    g_ld_fifo_get = get;
    g_ld_fifo_put = put;
#endif
}

void rsx_live_draw_note_inline_transfer(u32 dma, u32 offset, u32 value)
{
#if defined(YZ_PERF_CLEAN)
    (void)dma;
    (void)offset;
    (void)value;
#else
    if (!g.ready || !yz_frontier_trace_is_armed())
        return;
    const u32 location = dma == 0xFEED0000u ? 0u :
                         dma == 0xFEED0001u ? 1u : UINT32_MAX;
    if (location == UINT32_MAX)
        return;
    for (u32 i = 0; i < g.n_surfaces; ++i) {
        surface_t* surface = &g.surfaces[i];
        const u64 begin = surface->offset;
        const u64 end = begin + (u64)surface->w * surface->h * 4u;
        if (surface->location != location || offset < begin || offset >= end)
            continue;
        surface->last_guest_blit_generation = ++g_ld_guest_blit_generation;
        yz_frontier_trace_emit(
            YZ_FT_PARITY_GUEST_BLIT, i, location,
            surface->last_guest_blit_generation, offset, value,
            g_ld_fifo_get, g_ld_fifo_put, surface->last_write_generation);
    }
#endif
}

void* rsx_live_draw_get_present_thread_handle(void)
{
#if defined(YZ_PPU_SAMPLE)
    return (void*)InterlockedCompareExchangePointer(
        (PVOID volatile*)&g_ld_present_thread_handle, NULL, NULL);
#else
    return NULL;
#endif
}

static u32 g_ld_last_frame_draws = 0;
/* Draws in the last COMPLETED frame (title-bar telemetry: distinguishes
 * "presenting fresh content" from "flipping a static image" -- the dead
 * journal-consumer limp state renders ~0 draws/frame while flips tick). */
u32 rsx_live_draw_get_last_draws(void) { return g_ld_last_frame_draws; }

double rsx_live_draw_get_present_fps(void)
{
    const u64 total = g_ld_present_total;
    if (total < 2u || g_ld_qpc_frequency <= 0)
        return 0.0;

    const u64 available =
        total < LD_PRESENT_RING_CAP ? total : LD_PRESENT_RING_CAP;
    const ld_present_sample* newest =
        &g_ld_present_ring[(total - 1u) & (LD_PRESENT_RING_CAP - 1u)];
    if (newest->present_id != total)
        return 0.0;

    const ld_present_sample* oldest = newest;
    u64 intervals = 0;
    for (u64 back = 1u; back < available; ++back) {
        const u64 present_id = total - back;
        const ld_present_sample* candidate =
            &g_ld_present_ring[(present_id - 1u) &
                               (LD_PRESENT_RING_CAP - 1u)];
        if (candidate->present_id != present_id)
            break;
        oldest = candidate;
        intervals = back;
        const double elapsed =
            (double)(newest->qpc - oldest->qpc) /
            (double)g_ld_qpc_frequency;
        /*
         * Keep at least a 15-second view and about 30 intervals when possible;
         * cap at 30 seconds so sub-1-FPS operation still updates usefully.
         */
        if (elapsed >= 30.0 || (elapsed >= 15.0 && intervals >= 30u))
            break;
    }

    const LONGLONG ticks = newest->qpc - oldest->qpc;
    return intervals != 0u && ticks > 0
        ? (double)intervals * (double)g_ld_qpc_frequency / (double)ticks
        : 0.0;
}

void rsx_live_draw_dump_present_samples(void)
{
    ld_present_measure_dump();
}

static void ld_draw_rects(u32 bbi, const D3D12_RECT* back, const D3D12_RECT* on_rects, UINT count)
{
    D3D12_RESOURCE_BARRIER b = {0};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = g.backbuf[bbi];
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);
    static const float dark[4] = { 0.0f, 0.0f, 0.0f, 1.0f }, ink[4] = { 1.0f, 0.85f, 0.2f, 1.0f };
    g.list->lpVtbl->ClearRenderTargetView(g.list, rtv_handle(bbi), dark, 1, back);
    /* 16 at a time: with about 60 in one call the graphics driver ran over its own stack. */
    for (UINT i = 0; i < count; i += 16)
        g.list->lpVtbl->ClearRenderTargetView(g.list, rtv_handle(bbi), ink, count - i < 16 ? count - i : 16, on_rects + i);
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
    g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);
}

#include "rsx_overlay.h"
#include "rsx_tape.h"

/* A few words at the bottom of the picture for some time (a switch was pressed).
 * Same way as the counter: rectangles, no font. Small letters are drawn as capitals; a long text gets smaller. */
static char s_notice[80];
static volatile ULONGLONG s_notice_end;

void rsx_live_draw_notice(const char* text, unsigned ms)
{
    s_notice_end = 0;
    snprintf(s_notice, sizeof s_notice, "%s", text);
    s_notice_end = GetTickCount64() + ms;
}

static void ld_draw_notice(u32 bbi)
{
    if (!s_notice_end || GetTickCount64() >= s_notice_end) return;
    static const struct { char c; u8 row[7]; } GLYPH[] = {   /* 5 x 7, bit 4 = left */
        { 'D', { 30, 17, 17, 17, 17, 17, 30 } }, { 'L', { 16, 16, 16, 16, 16, 16, 31 } },
        { 'C', { 14, 17, 16, 16, 16, 17, 14 } }, { 'O', { 14, 17, 17, 17, 17, 17, 14 } },
        { 'H', { 17, 17, 17, 31, 17, 17, 17 } }, { 'N', { 17, 25, 21, 19, 17, 17, 17 } }, { 'F', { 31, 16, 16, 30, 16, 16, 16 } }, { 'S', { 15, 16, 16, 14, 1, 1, 30 } },
        { 'E', { 31, 16, 16, 30, 16, 16, 31 } }, { 'R', { 30, 17, 17, 30, 20, 18, 17 } }, { 'X', { 17, 17, 10, 4, 10, 17, 17 } },
        { 'A', { 14, 17, 17, 31, 17, 17, 17 } }, { 'B', { 30, 17, 17, 30, 17, 17, 30 } }, { 'G', { 14, 17, 16, 23, 17, 17, 15 } }, { 'I', { 14, 4, 4, 4, 4, 4, 14 } }, { 'J', { 7, 2, 2, 2, 2, 18, 12 } },
        { 'K', { 17, 18, 20, 24, 20, 18, 17 } }, { 'M', { 17, 27, 21, 21, 17, 17, 17 } }, { 'P', { 30, 17, 17, 30, 16, 16, 16 } }, { 'Q', { 14, 17, 17, 17, 21, 18, 13 } }, { 'T', { 31, 4, 4, 4, 4, 4, 4 } },
        { 'U', { 17, 17, 17, 17, 17, 17, 14 } }, { 'V', { 17, 17, 17, 17, 17, 10, 4 } }, { 'W', { 17, 17, 17, 21, 21, 21, 10 } }, { 'Y', { 17, 17, 10, 4, 4, 4, 4 } }, { 'Z', { 31, 1, 2, 4, 8, 16, 31 } },
        { '0', { 14, 17, 19, 21, 25, 17, 14 } }, { '1', { 4, 12, 4, 4, 4, 4, 14 } }, { '2', { 14, 17, 1, 2, 4, 8, 31 } }, { '3', { 31, 2, 4, 2, 1, 17, 14 } }, { '4', { 2, 6, 10, 18, 31, 2, 2 } },
        { '5', { 31, 16, 30, 1, 1, 17, 14 } }, { '6', { 6, 8, 16, 30, 17, 17, 14 } }, { '7', { 31, 1, 2, 4, 8, 8, 8 } }, { '8', { 14, 17, 17, 14, 17, 17, 14 } }, { '9', { 14, 17, 17, 15, 1, 2, 12 } },
        { '.', { 0, 0, 0, 0, 0, 12, 12 } }, { ':', { 0, 12, 12, 0, 12, 12, 0 } } };
    const LONG n = (LONG)strnlen(s_notice, sizeof s_notice); LONG u = (LONG)(s_out_h / 180u); while (u > 1 && (n * 6 + 5) * u > (LONG)s_out_w) u--; if (u < 1) u = 1;
    const LONG w = (n * 6 + 5) * u, x0 = ((LONG)s_out_w - w) / 2, y0 = (LONG)s_out_h - 30 * u;
    if (!n || x0 < 0 || y0 < 0) return;
    const D3D12_RECT back = { x0, y0, x0 + w, y0 + 13 * u };
    static D3D12_RECT on[sizeof s_notice * 7 * 3];
    UINT count = 0;
    for (LONG i = 0; i < n; i++)
        for (u32 k = 0; k < sizeof GLYPH / sizeof GLYPH[0]; k++) {
            if (GLYPH[k].c != toupper((unsigned char)s_notice[i])) continue;
            for (LONG r = 0; r < 7; r++)
                for (LONG c = 0; c < 5; c++) {
                    if (!(GLYPH[k].row[r] >> (4 - c) & 1)) continue;
                    LONG e = c + 1;
                    while (e < 5 && GLYPH[k].row[r] >> (4 - e) & 1) e++;
                    const LONG x = x0 + (3 + i * 6) * u, y = y0 + (3 + r) * u;
                    const D3D12_RECT one = { x + c * u, y, x + e * u, y + u };
                    on[count++] = one;
                    c = e;
                }
        }
    ld_draw_rects(bbi, &back, on, count);
}

/* Present a host-decoded RGBA8 frame to the window: copy it straight into the
 * swap-chain backbuffer (both R8G8B8A8_UNORM at the swap size) and Present.
 * The frame is clamped to the backbuffer size. Call from a single thread with
 * movie mode on (so guest draws don't touch g.list). */
void rsx_live_draw_present_rgba(const uint8_t* rgba, u32 w, u32 h)
{
    const int composite = ld_movie_composite_ui_enabled();
    const int serialized = composite || g_ld_debug_layer_enabled;
    if (serialized) {
        InterlockedExchange(&g_ld_host_waiting, 1);
        AcquireSRWLockExclusive(&g_ld_access_lock);
    }
    if (!g.ready || !rgba) {
        if (serialized) {
            ReleaseSRWLockExclusive(&g_ld_access_lock);
            InterlockedExchange(&g_ld_host_waiting, 0);
        }
        return;
    }
    if (composite && !ld_movie_overlay_ensure()) {
        ReleaseSRWLockExclusive(&g_ld_access_lock);
        InterlockedExchange(&g_ld_host_waiting, 0);
        return;
    }
    if (w > g.width)  w = g.width;
    if (h > g.height) h = g.height;
    const u32 pitch = (w * 4 + 255) & ~255u;          /* D3D12 copy pitch align */
    if ((UINT64)pitch * h > UPLOAD_SIZE) {
        if (serialized) {
            ReleaseSRWLockExclusive(&g_ld_access_lock);
            InterlockedExchange(&g_ld_host_waiting, 0);
        }
        return;
    }

    u8* host_upload = composite ? g.movie_upload_mapped : g.upload_mapped;
    for (u32 y = 0; y < h; y++) {
        u8* dstrow = host_upload + (size_t)y * pitch;
        memcpy(dstrow, rgba + (size_t)y * w * 4, (size_t)w * 4);
        if (composite && g.movie_overlay_valid && g.movie_overlay_rgba &&
            g.movie_overlay_mask) {
            const u8* ov = g.movie_overlay_rgba + (size_t)y * g.width * 4;
            const u8* mask =
                g.movie_overlay_mask + (size_t)y * g.width;
            for (u32 x = 0; x < w; x++, ov += 4) {
                const int coverage = mask[x];
                if (!coverage) continue;
                u8* out = dstrow + (size_t)x * 4;
                if (coverage == 1) {
                    out[0] = (u8)((out[0] * 64 + 127) / 255);
                    out[1] = (u8)((out[1] * 64 + 127) / 255);
                    out[2] = (u8)((out[2] * 64 + 127) / 255);
                    continue;
                }
                const int white = ov[0] > ov[1]
                    ? (ov[0] > ov[2] ? ov[0] : ov[2])
                    : (ov[1] > ov[2] ? ov[1] : ov[2]);
                for (int c = 0; c < 3; c++) {
                    const int v =
                        (white * coverage +
                         out[c] * (255 - coverage) + 127) / 255;
                    out[c] = (u8)v;
                }
                out[3] = 255;
            }
        }
    }

    const u32 bbi = g.swap->lpVtbl->GetCurrentBackBufferIndex(g.swap);
    ID3D12Resource* bb = g.backbuf[bbi];

    D3D12_RESOURCE_BARRIER b = {0};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = bb;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
    g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);

    D3D12_TEXTURE_COPY_LOCATION dst = {0}, src = {0};
    dst.pResource = bb; dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; dst.SubresourceIndex = 0;
    src.pResource = composite ? g.movie_upload : g.upload;
    src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    src.PlacedFootprint.Offset = 0;
    src.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    src.PlacedFootprint.Footprint.Width = w;
    src.PlacedFootprint.Footprint.Height = h;
    src.PlacedFootprint.Footprint.Depth = 1;
    src.PlacedFootprint.Footprint.RowPitch = pitch;
    g.list->lpVtbl->CopyTextureRegion(g.list, &dst, 0, 0, 0, &src, NULL);

    b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
    g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);

    ld_draw_overlay(bbi);
    ld_draw_talk(bbi);
    ld_draw_menu(bbi);
    ld_draw_award(bbi);
    ld_draw_notice(bbi);
    hdr_finish(bbi, 0);
    ld_flush(LD_FLUSH_MOVIE_PRESENT);
    {
        const HRESULT present_hr = g.swap->lpVtbl->Present(g.swap, ld_present_interval(), ld_present_flags());
        ov_frame_shown();
        if (SUCCEEDED(present_hr))
            ld_present_measure_record(g_ld_frames);
        else {
            fprintf(stderr,
                    "[d3d-fail] movie Present hr=0x%08lX frame=%u\n",
                    (unsigned long)present_hr, g_ld_frames);
            ld_dump_dred("MoviePresent", present_hr);
            g.ready = 0;
        }
    }
    if (serialized) {
        ReleaseSRWLockExclusive(&g_ld_access_lock);
        InterlockedExchange(&g_ld_host_waiting, 0);
    }
}

/* Env-gated (RSX_DUMP) framebuffer dump: read the current color surface back
 * and write a binary PPM. Self-contained -- creates + releases its own readback
 * buffer, so no init/struct changes. Uses g.list which ld_flush leaves open. */
/* Readback texel -> 8-bit RGB.  This title renders HDR into FP16 targets, so a
 * dump has to tone it down rather than reinterpret the bytes.  Reinhard keeps
 * the whole range visible without pretending to match the guest tonemapper. */
static void ld_dump_texel_rgb(const u8* p, int fp16, u8* out)
{
    if (!fp16) { out[0] = p[0]; out[1] = p[1]; out[2] = p[2]; return; }
    for (int c = 0; c < 3; c++) {
        const u16 h = (u16)(p[c * 2] | (p[c * 2 + 1] << 8));
        const int ex = (h >> 10) & 0x1F, ma = h & 0x3FF;
        float f;
        if (ex == 0)       f = (float)ma * (1.0f / 16384.0f) * (1.0f / 64.0f);
        else if (ex == 31) f = 65504.0f;
        else { f = 1.0f + (float)ma / 1024.0f;
               int k = ex - 15;
               while (k > 0) { f *= 2.0f; k--; }
               while (k < 0) { f *= 0.5f; k++; } }
        if (h & 0x8000) f = 0.0f;
        f = f / (1.0f + f);                          /* Reinhard */
        out[c] = (u8)(f * 255.0f + 0.5f);
    }
}

/* --record: when set, ld_dump_surface_ppm appends to this ffmpeg pipe instead
 * of opening `path`, and skips its per-dump diagnostics (every frame goes
 * through here while recording). */
static FILE* g_ld_record_to;

static u64 ld_dump_surface_ppm(const char* path, const surface_t* surface)
{
    ID3D12Resource* rt = surface ? surface->tex : NULL;
    if (!rt) return UINT64_MAX;
    const u32 width = surface->w * surface->k;
    const u32 height = surface->h * surface->k;
    if (!width || !height) return UINT64_MAX;
    const int fp16 = surface->fmt == DXGI_FORMAT_R16G16B16A16_FLOAT;
    const u32 texel = fp16 ? 8u : 4u;
    const u32 pitch = (width * texel + 255) & ~255u;             /* 256-align */
    const UINT64 rb_size = (UINT64)pitch * height;

    D3D12_HEAP_PROPERTIES hp = {0}; hp.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC bd = {0};
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; bd.Width = rb_size;
    bd.Height = 1; bd.DepthOrArraySize = 1; bd.MipLevels = 1;
    bd.Format = DXGI_FORMAT_UNKNOWN; bd.SampleDesc.Count = 1;
    bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ID3D12Resource* rb = NULL;
    if (FAILED(g.dev->lpVtbl->CreateCommittedResource(g.dev, &hp, D3D12_HEAP_FLAG_NONE, &bd,
            D3D12_RESOURCE_STATE_COPY_DEST, NULL, &IID_ID3D12Resource, (void**)&rb)))
        return UINT64_MAX;

    D3D12_RESOURCE_BARRIER b = {0};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = rt;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);

    D3D12_TEXTURE_COPY_LOCATION src = {0}, dst = {0};
    src.pResource = rt; src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; src.SubresourceIndex = 0;
    dst.pResource = rb; dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    dst.PlacedFootprint.Footprint.Format = surface->fmt;
    dst.PlacedFootprint.Footprint.Width = width;
    dst.PlacedFootprint.Footprint.Height = height;
    dst.PlacedFootprint.Footprint.Depth = 1;
    dst.PlacedFootprint.Footprint.RowPitch = pitch;
    g.list->lpVtbl->CopyTextureRegion(g.list, &dst, 0, 0, 0, &src, NULL);

    b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);

    ld_flush(LD_FLUSH_READBACK);                   /* copy completes on the GPU */

    u64 nonblack = UINT64_MAX;
    u64 fingerprint = 1469598103934665603ull;
    u8* px = NULL; D3D12_RANGE rr = {0, (SIZE_T)rb_size};
    if (SUCCEEDED(rb->lpVtbl->Map(rb, 0, &rr, (void**)&px))) {
        nonblack = 0;
        if (!g_ld_record_to) {   /* raw texels, to tell an FP16 target from 8-bit data read as one */
            const u8* r0 = px + (SIZE_T)(height / 4) * pitch + (width / 4) * texel;
            fprintf(stderr, "[dump-raw] %s fmt=%d texel=%u bytes:", path, (int)surface->fmt, texel);
            for (u32 bi = 0; bi < 16; bi++) fprintf(stderr, " %02X", r0[bi]);
            fprintf(stderr, "\n");
        }
        FILE* f = g_ld_record_to ? g_ld_record_to : fopen(path, "wb");
        if (f) {
            fprintf(f, "P6\n%u %u\n255\n", width, height);
            for (u32 y = 0; y < height; y++) {
                const u8* row = px + (SIZE_T)y * pitch;
                for (u32 x = 0; x < width; x++) {
                    const u8* pixel = row + x * texel;
                    u8 rgb[3]; ld_dump_texel_rgb(pixel, fp16, rgb);
                    if (rgb[0] || rgb[1] || rgb[2])
                        nonblack++;
                    fingerprint = fnv1a(rgb, 3, fingerprint);
                    fwrite(rgb, 1, 3, f);  /* RGBA->RGB */
                }
            }
            if (f != g_ld_record_to) {
                fclose(f);
                fprintf(stderr, "[live-draw] wrote %s\n", path);
            }
        } else {
            for (u32 y = 0; y < height; y++) {
                const u8* row = px + (SIZE_T)y * pitch;
                for (u32 x = 0; x < width; x++) {
                    const u8* pixel = row + x * texel;
                    u8 rgb[3]; ld_dump_texel_rgb(pixel, fp16, rgb);
                    if (rgb[0] || rgb[1] || rgb[2])
                        nonblack++;
                    fingerprint = fnv1a(rgb, 3, fingerprint);
                }
            }
        }
        D3D12_RANGE wr = {0, 0};
        rb->lpVtbl->Unmap(rb, 0, &wr);
        g_ld_last_dump_fingerprint = fingerprint;
    }
    rb->lpVtbl->Release(rb);
    return nonblack;
}

#if !defined(YZ_PERF_CLEAN)
static void ld_parity_capture_surface(
    const char* directory, const char* phase, u32 serial,
    u32 buffer_id, u32 target)
{
    if (!directory || !directory[0] || target >= g.n_surfaces)
        return;
    surface_t* surface = &g.surfaces[target];
    char path[MAX_PATH * 2];
    snprintf(
        path, sizeof(path),
        "%s\\%s_%03u_flip_%llu_buf_%u_surface_%u_write_%u_kind_%u.ppm",
        directory, phase, serial,
        (unsigned long long)g_ld_flip_requested,
        buffer_id, target, surface->last_write_generation,
        surface->last_write_kind);
    const u64 nonblack = ld_dump_surface_ppm(path, surface);
    fprintf(
        stderr,
        "[parity-capture] phase=%s serial=%u flip=%llu buffer=%u "
        "surface=%u resource=%u write=%u kind=%u draw=%u clear=%u "
        "copy=%u blit=%u resolve=%u other=%u guest_blit=%u "
        "present_copy=%u get=%08X put=%08X cb=%u vb=%u srv=%u "
        "groups=%llu drop_ring=%llu cb_recycles=%llu frame_cb_recycles=%u "
        "hash=%016llX nonblack=%s%llu path=%s\n",
        phase, serial, (unsigned long long)g_ld_flip_requested,
        buffer_id, target, surface->resource_serial,
        surface->last_write_generation, surface->last_write_kind,
        surface->last_draw_generation, surface->last_clear_generation,
        surface->last_copy_generation, surface->last_blit_generation,
        surface->last_resolve_generation, surface->last_other_generation,
        surface->last_guest_blit_generation,
        surface->last_present_copy_generation,
        g_ld_fifo_get, g_ld_fifo_put, g.cb_used, g.vb_used,
        g.srv_ring_used,
        (unsigned long long)g_ld_stats.groups_executed,
        (unsigned long long)g_ld_stats.group_drop_ring,
        (unsigned long long)g_ld_vertex_constant_ring_recycles,
        g_ld_frame_vertex_constant_ring_recycles,
        (unsigned long long)g_ld_last_dump_fingerprint,
        nonblack == UINT64_MAX ? "unknown:" : "",
        (unsigned long long)(nonblack == UINT64_MAX ? 0 : nonblack),
        path);
    fflush(stderr);
}
#endif

int rsx_live_draw_debug_dump_surface(
    u32 location, u32 offset, const char* path)
{
    if (!g.ready || !path || !path[0]) return -1;
    for (u32 i = 0; i < g.n_surfaces; i++) {
        const surface_t* surface = &g.surfaces[i];
        if (surface->location != location || surface->offset != offset)
            continue;
        const u64 nonblack = ld_dump_surface_ppm(path, surface);
        if (nonblack == UINT64_MAX) return -1;
        fprintf(stderr,
                "[live-replay-boundary] surface=%u:%08X index=%u "
                "size=%ux%u fmt=%d nonblack=%llu path=%s\n",
                location, offset, i, surface->w, surface->h, (int)surface->fmt,
                (unsigned long long)nonblack, path);
        fflush(stderr);
        return 0;
    }
    fprintf(stderr,
            "[live-replay-boundary] missing surface=%u:%08X path=%s\n",
            location, offset, path);
    return 1;
}

static void ld_vertex_diag_emit(const char* reason, int dump_surface)
{
    if (!g.ready || !g.vertex_diag_dir[0])
        return;
    rsx_dsp_surface state_surface;
    rsx_dsp_get_surface(&g.rsx, &state_surface);
    u32 current = LD_INVALID_SURFACE;
    for (u32 i = 0; i < g.n_surfaces; i++) {
        if (g.surfaces[i].location == state_surface.color_location[0] &&
            g.surfaces[i].offset == state_surface.color_offset[0]) {
            current = i;
            break;
        }
    }
    const u32 presented = g_ld_last_present_target;
    const surface_t* presented_surface =
        presented < g.n_surfaces ? &g.surfaces[presented] : NULL;
    char attrs[80];
    size_t used = 0;
    attrs[0] = '\0';
    for (u32 attr = 0; attr < 16; attr++) {
        if (!(g_ld_current_pso.input_mask & (1u << attr)))
            continue;
        const int written = snprintf(
            attrs + used, sizeof(attrs) - used,
            "%s%u", used ? "," : "", attr);
        if (written < 0 || (size_t)written >= sizeof(attrs) - used)
            break;
        used += (size_t)written;
    }
    const UINT64 d3d_messages = g_ld_info_queue
        ? g_ld_info_queue->lpVtbl->GetNumStoredMessages(g_ld_info_queue)
        : 0;
#if defined(YZ_PERF_PROFILE)
    const u64 pso_lookups = g_ld_profile.total.pso_lookups;
    const u64 pso_hits = g_ld_profile.total.pso_hits;
    const u64 pso_misses = g_ld_profile.total.pso_misses;
    const u64 pso_full = g_ld_profile.total.pso_full;
#else
    const u64 pso_lookups = 0, pso_hits = 0, pso_misses = 0, pso_full = 0;
#endif
    fprintf(stderr,
            "[rsx-vertex-state] reason=%s mode=%s frame=%u "
            "flip{requested=%llu last_req=%u consumed=%llu last_cons=%u} "
            "surface{present=%u off=0x%08X size=%ux%u current=%u} "
            "draw{packets=%llu groups=%llu exec=%llu "
            "drop_fetch=%llu drop_pso=%llu drop_ring=%llu} "
            "pso{look=%llu hit=%llu miss=%llu full=%llu "
            "cached=%u capacity=%u} "
            "vp{hash=%016llX start=%u instrs=%u mask=0x%04X "
            "attrs=[%s] stride=%u packed=%u} "
            "d3d{debug=%d queued_messages=%llu}\n",
            reason ? reason : "unknown", ld_vertex_mode_name(), g_ld_frames,
            (unsigned long long)g_ld_flip_requested,
            g_ld_last_requested_buffer,
            (unsigned long long)g_ld_flip_consumed,
            g_ld_last_consumed_buffer,
            presented,
            presented_surface ? presented_surface->offset : 0,
            presented_surface ? presented_surface->w : 0,
            presented_surface ? presented_surface->h : 0,
            current,
            (unsigned long long)g_ld_stats.packets_seen,
            (unsigned long long)g_ld_stats.groups_seen,
            (unsigned long long)g_ld_stats.groups_executed,
            (unsigned long long)g_ld_stats.group_drop_fetch,
            (unsigned long long)g_ld_stats.group_drop_pso,
            (unsigned long long)g_ld_stats.group_drop_ring,
            (unsigned long long)pso_lookups,
            (unsigned long long)pso_hits,
            (unsigned long long)pso_misses,
            (unsigned long long)pso_full,
            g.n_psos, MAX_PSOS,
            (unsigned long long)g_ld_current_pso.vp_hash,
            g_ld_current_pso.vp_start,
            g_ld_current_pso.vp_instrs,
            g_ld_current_pso.input_mask,
            attrs,
            g_ld_current_pso.input_stride,
            g_ld_current_pso.packed_offsets,
            g_ld_debug_layer_enabled,
            (unsigned long long)d3d_messages);
    if (dump_surface && presented_surface && g.vertex_diag_dir[0]) {
        char path[MAX_PATH * 2];
        snprintf(
            path, sizeof(path), "%s\\last_present_surface.ppm",
            g.vertex_diag_dir);
        const u64 nonblack =
            ld_dump_surface_ppm(path, presented_surface);
        fprintf(stderr,
                "[rsx-vertex-surface] mode=%s target=%u "
                "pixels=%llu nonblack=%s%llu path=%s\n",
                ld_vertex_mode_name(), presented,
                (unsigned long long)presented_surface->w *
                    presented_surface->h,
                nonblack == UINT64_MAX ? "unknown:" : "",
                (unsigned long long)(
                    nonblack == UINT64_MAX ? 0 : nonblack),
                path);
    }
    fflush(stderr);
}

/* Flip snapshots (GCM_PRESENT_SNAPSHOT, see cellGcm_set_present_snapshot).
 *
 * Twisted Metal draws ~11 scenes a second and the old present gate (FIFO
 * drained to put) showed ~3 of them. Stopping the FIFO walker at each flip to
 * present showed all of them and broke the picture: the title's composite
 * goes through main memory and depends on the walker's pacing. So the walker
 * is left exactly as it was, and at each flip it only RECORDS a copy of the
 * flipped display buffer into one of a small ring of textures -- no flush, no
 * wait. The host's present loop then shows the newest copy whenever it gets
 * control. A copy overwritten before it was shown is a coalesced flip.
 *
 * The ring entries are ordinary live surfaces under locations no guest
 * address has (LD_SNAP_LOCATION + k), so the present path -- stretch, dumps,
 * recording -- takes them like any other surface and no texture or blit
 * lookup can ever match them. */
#define LD_SNAP_RING 3u
#define LD_SNAP_LOCATION 0x50u
static struct { u32 slot, buffer_id; u64 seq; } s_snap[LD_SNAP_RING];
static u32 s_snap_newest;
static u64 s_snap_seq, s_snap_shown_seq, s_snap_presented, s_snap_coalesced;
static u32 s_snap_uncounted;                                  /* shown at their flip, not yet reported to the host */
static void ld_snapshot_show(void);
/* LD_SHOW_AT_FLIP (default 1): a finished frame is shown the moment the walker reaches its flip. 0: when the
 * walker has run out of commands, as before. At high rates the title has queued part of the next frame by then, so
 * the walker went on with that one first: the finished frame came late and the next right behind it, 0-2 ms and
 * 22 ms in turn instead of 12 and 12. Off with LD_SHOW_AT_FLIP=ab every 3 s, for comparing within one run. */
static int ld_show_at_flip(void)
{
    static int on = -1; static LONGLONG qpf;
    if (on < 0) { const char* e = getenv("LD_SHOW_AT_FLIP"); on = !e ? 1 : !strcmp(e, "ab") ? 2 : atoi(e) != 0; LARGE_INTEGER f; QueryPerformanceFrequency(&f); qpf = f.QuadPart; }
    if (on < 2) return on;
    LARGE_INTEGER q; QueryPerformanceCounter(&q); const int now = (int)(q.QuadPart / (qpf * 3) & 1); static int was = -1;
    if (now != was) { was = now; if (PS3_FT_ON()) { const uint64_t t = ps3_ft_now(); ps3_ft_span(PS3_FT_SWITCH, 77, (u32)now, 0, t, t); } }
    return now;
}
static u32 g_ld_present_force_target = LD_INVALID_SURFACE;

void rsx_live_draw_flip_snapshot(u32 buffer_id)
{
    ld_slow_frame(g_ld_frames);
    if (g.ready) ld_frame_over();
    if (!g.ready || buffer_id >= 8 || !g.display_buffers[buffer_id].valid) return;
    /* The surface a present of this buffer would show (same choice as
     * rsx_live_draw_present, minus its last-resort fallback). */
    const display_buffer_t* display = &g.display_buffers[buffer_id];
    u32 src = LD_INVALID_SURFACE;
    for (u32 i = 0; i < g.n_surfaces; i++)
        if (g.surfaces[i].tex && g.surfaces[i].location == display->location &&
            g.surfaces[i].offset == display->offset) { src = i; break; }
    if (src == LD_INVALID_SURFACE && display->resolve_src > 0 &&
        (u32)display->resolve_src <= g.n_surfaces)
        src = (u32)display->resolve_src - 1u;
    if (src == LD_INVALID_SURFACE || !g.surfaces[src].tex) return;
    const u32 k = (u32)(s_snap_seq % LD_SNAP_RING);
    const u32 w = g.surfaces[src].w, h = g.surfaces[src].h;
    const DXGI_FORMAT fmt = g.surfaces[src].fmt;
    const u32 slot = surface_get(LD_SNAP_LOCATION + k, 0u, w, h, fmt);
    /* surface_get may have grown the table; index again, never keep pointers */
    if (slot == LD_INVALID_SURFACE || slot == src || !g.surfaces[slot].tex ||
        g.surfaces[slot].w != w || g.surfaces[slot].h != h || g.surfaces[slot].fmt != fmt)
        return;
    D3D12_RESOURCE_BARRIER b[2] = {0};
    for (int i = 0; i < 2; i++) {
        b[i].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b[i].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        b[i].Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    }
    b[0].Transition.pResource = g.surfaces[src].tex;
    b[0].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    b[1].Transition.pResource = g.surfaces[slot].tex;
    b[1].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
    g.list->lpVtbl->ResourceBarrier(g.list, 2, b);
    g.list->lpVtbl->CopyResource(g.list, g.surfaces[slot].tex, g.surfaces[src].tex);
    for (int i = 0; i < 2; i++) {
        b[i].Transition.StateBefore = b[i].Transition.StateAfter;
        b[i].Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    }
    g.list->lpVtbl->ResourceBarrier(g.list, 2, b);
    ld_surface_note_write(slot, LD_SURFACE_WRITE_COPY);
    if (s_snap_seq != s_snap_shown_seq) s_snap_coalesced++;   /* the previous one was never shown */
    s_snap[k].slot = slot; s_snap[k].buffer_id = buffer_id; s_snap[k].seq = ++s_snap_seq;
    s_snap_newest = k;
    if (ld_show_at_flip()) ld_snapshot_show();
}

/* Present the newest flip snapshot, if there is one that has not been shown. */
static void ld_snapshot_show(void)
{
    if (!g.ready || s_snap_seq == s_snap_shown_seq) return;
    const u32 k = s_snap_newest;
    if (s_snap[k].slot >= g.n_surfaces || !g.surfaces[s_snap[k].slot].tex) {
        s_snap_shown_seq = s_snap_seq;
        return;
    }
    s_snap_shown_seq = s_snap_seq;
    g_ld_present_force_target = s_snap[k].slot;
    rsx_live_draw_present(s_snap[k].buffer_id);
    g_ld_present_force_target = LD_INVALID_SURFACE;
    s_snap_presented++;
    if (s_snap_presented == 1ull || (s_snap_presented % 600ull) == 0)
        fprintf(stderr, "[flip-present] %llu flips presented, %llu coalesced (snapshots)\n",
                (unsigned long long)s_snap_presented, (unsigned long long)s_snap_coalesced);
    s_snap_uncounted++;
}
/* The host's loop, between two drains. Returns 1 for each frame that was presented since, one a call. */
int rsx_live_draw_present_snapshot(void)
{
    ld_snapshot_show();
    if (!s_snap_uncounted) return 0;
    s_snap_uncounted--; return 1;
}

void rsx_live_draw_present(u32 buffer_id)
{
    if (!g.ready) return;

    /* LD_SURF_DUMP=<dir>: dump EVERY live surface once, with its non-black
     * count, at LD_SURF_DUMP_FRAME (default 1200).
     *
     * LD_FRAME_DUMP only reads back the presented surface, which answers "is
     * the screen black" (it is: nonblack=0 on every frame) but not WHERE the
     * pixels stop. ps1_netemu composites PS1 VRAM into a 720x512 surface and
     * then upscales into the presented 1280x720 one, so the interesting
     * question is which of those is already empty. */
    { static int done = 0; const char* sd = getenv("LD_SURF_DUMP");
      u32 at = 1200; { const char* fe = getenv("LD_SURF_DUMP_FRAME");
                       if (fe) at = (u32)strtoul(fe, 0, 0); }
      /* LD_SURF_DUMP_ON_VRAM=1 waits for PS1 VRAM to hold a drawn frame instead
       * of firing at a frame number. Needs PS1_PC=1, which is what samples it. */
      int gate;
      { static int onv = -1;
        if (onv < 0) onv = getenv("LD_SURF_DUMP_ON_VRAM") ? 1 : 0;
        gate = onv ? (g_ld_ps1_vram_ready != 0) : (g_ld_frames >= at);
        /* LD_SURF_DUMP_GATE=<file>: fire when <file> appears instead. */
        static const char* gf = (const char*)-1;
        if (gf == (const char*)-1) gf = getenv("LD_SURF_DUMP_GATE");
        /* Re-arms when the file goes away, so each appearance dumps once. */
        if (gf && sd) { FILE* f = fopen(gf, "rb"); gate = f != NULL; if (f) fclose(f);
                        if (!gate) done = 0; } }
      if (sd && sd[0] && !done && gate) {
          done = 1;
          for (u32 i = 0; i < g.n_surfaces; i++) {
              char path[MAX_PATH * 2];
              snprintf(path, sizeof(path), "%s\\f%06u_surf_%02u_%08X_%ux%u.ppm",
                       sd, g_ld_frames, i, g.surfaces[i].offset,
                       g.surfaces[i].w, g.surfaces[i].h);
              const u64 nb = ld_dump_surface_ppm(path, &g.surfaces[i]);
              fprintf(stderr, "[surf-dump] slot=%u %u:0x%08X %ux%u nonblack=%llu"
                              " draw_gen=%u clear_gen=%u\n",
                      i, g.surfaces[i].location, g.surfaces[i].offset,
                      g.surfaces[i].w, g.surfaces[i].h,
                      (unsigned long long)(nb == UINT64_MAX ? 0 : nb),
                      g.surfaces[i].last_draw_generation,
                      g.surfaces[i].last_clear_generation);
          }
      } }
    /* LD_FRAME_DUMP=<dir> [+ LD_FRAME_DUMP_EVERY=<n>, default 300]: write the
     * PRESENTED surface to a .ppm every n flips. The engine could already dump
     * a surface, but only at shutdown or behind the parity harness -- neither
     * reachable when a title is simply left running, which is exactly when you
     * want to see what is on screen. PrintWindow and CopyFromScreen both come
     * back white for a D3D12 swapchain, so a readback here is the only way to
     * answer "what is it actually drawing?". */
    /* The dump itself runs once the presented surface is known (below): a
     * title that scans out through cellResc never matches a registered display
     * buffer and presents the fallback surface, so matching here dumped nothing. */
    static int dump_every = -1; static const char* dump_dir; static unsigned dump_n;
    if (dump_every < 0) { dump_dir = getenv("LD_FRAME_DUMP");
                          const char* e = getenv("LD_FRAME_DUMP_EVERY");
                          dump_every = (dump_dir && dump_dir[0]) ? (e ? atoi(e) : 300) : 0;
                          if (dump_every <= 0 && dump_dir && dump_dir[0]) dump_every = 300; }
    /* LD_FRAME_DUMP_FROM=<frame>: start dumping there (dense captures of a
     * late scene, e.g. frames for a GIF, without thousands of early files). */
    static long dump_from = -1;
    if (dump_from < 0) { const char* e = getenv("LD_FRAME_DUMP_FROM"); dump_from = e ? atol(e) : 0; }
    const int dump_now = dump_every > 0 && (long)g_ld_frames >= dump_from &&
                         (dump_n++ % (unsigned)dump_every) == 0;
    /* A flip names a registered display buffer. The current color target may
     * be an offscreen shadow/postprocess surface at that instant; copying it
     * caused a010 to present black despite executing the scene's draws. */
    u32 target = LD_INVALID_SURFACE;
    /* A flip snapshot stands in for the display buffer it was copied from
     * (rsx_live_draw_present_snapshot). */
    if (g_ld_present_force_target != LD_INVALID_SURFACE &&
        g_ld_present_force_target < g.n_surfaces)
        target = g_ld_present_force_target;
    if (target == LD_INVALID_SURFACE && buffer_id < 8 && g.display_buffers[buffer_id].valid) {
        const display_buffer_t* display = &g.display_buffers[buffer_id];
        for (u32 i = 0; i < g.n_surfaces; i++) {
            if (g.surfaces[i].location == display->location &&
                g.surfaces[i].offset == display->offset) {
                target = i;
                break;
            }
        }
    }
    if (target == LD_INVALID_SURFACE && buffer_id < 8 &&
        g.display_buffers[buffer_id].valid && g.display_buffers[buffer_id].resolve_src > 0 &&
        (u32)g.display_buffers[buffer_id].resolve_src <= g.n_surfaces)
        target = (u32)g.display_buffers[buffer_id].resolve_src - 1;   /* see note_resolve */
    if (target == LD_INVALID_SURFACE) {
        target = current_surface();
        static u32 fallback_logs = 0;
        if (PS3_LOG_FIRST(fallback_logs, 32))
            fprintf(stderr,
                    "[live-draw] flip %u has no registered/rendered scanout; "
                    "falling back to current surface %u\n",
                    buffer_id, target);
    }
    if (target == LD_INVALID_SURFACE) {
        fprintf(stderr, "[live-draw] frame present skipped: no color surface\n");
        return;
    }
    g_ld_last_present_target = target;
    if (dump_now) {
        char path[MAX_PATH * 2];
        snprintf(path, sizeof(path), "%s\\frame_%06u.ppm", dump_dir, dump_n - 1u);
        const u64 nb = ld_dump_surface_ppm(path, &g.surfaces[target]);
        fprintf(stderr, "[frame-dump] %s %ux%u nonblack=%llu\n", path,
                g.surfaces[target].w, g.surfaces[target].h,
                (unsigned long long)(nb == UINT64_MAX ? 0 : nb));
        fflush(stderr);
    }
    /* LD_RECORD=<out.mp4> (boot_main's --record): every presented frame, as
     * PPM, into an ffmpeg pipe -- ffmpeg's image2pipe reads concatenated PPMs
     * as a stream. Fragmented MP4 so a run that is killed rather than exiting
     * still leaves a playable file. Frames are stamped at a fixed 30 fps, so
     * playback speed is only right when the title presents at 30.
     * ponytail: one blocking GPU readback per frame; a ring of readback
     * buffers if recording ever has to run at full speed. */
    { static FILE* rec = (FILE*)-1;
      if (rec == (FILE*)-1) {
          const char* out = getenv("LD_RECORD");
          rec = NULL;
          if (out && out[0]) {
              char cmd[MAX_PATH * 2];
              snprintf(cmd, sizeof(cmd),
                       "ffmpeg -loglevel error -y -f image2pipe -framerate 30 -c:v ppm -i - "
                       "-vf \"scale=trunc(iw/2)*2:trunc(ih/2)*2\" -pix_fmt yuv420p "
                       "-movflags frag_keyframe+empty_moov \"%s\"", out);
              rec = _popen(cmd, "wb");
              fprintf(stderr, "[record] %s -> %s\n", rec ? "ffmpeg" : "FAILED to start ffmpeg", out);
          }
      }
      if (rec) {
          g_ld_record_to = rec;
          ld_dump_surface_ppm(NULL, &g.surfaces[target]);
          g_ld_record_to = NULL;
          fflush(rec);
      } }
    const u32 current = current_surface();
    surface_t* presented_surface = &g.surfaces[target];
    /* LD_PRESENT_DBG=1: is this surface actually finished? A surface whose last
     * clear is NEWER than its last draw has been wiped and not redrawn -- that
     * presents as a black frame. Counting them separates "we present the wrong
     * buffer" from "we present the right buffer too early". */
    { static int dbg = -1;
      if (dbg < 0) dbg = getenv("LD_PRESENT_DBG") ? 1 : 0;
      if (dbg) {
          static unsigned long long n = 0, blank = 0;
          n++;
          if (presented_surface->last_draw_generation <
              presented_surface->last_clear_generation) blank++;
          if ((n % 256) == 0)
              /* Also say WHICH surface. Surfaces are now keyed on size as well
               * as offset, so several exist at once and "we present the wrong
               * one" is a live possibility -- the PS1 composite is 720x512 and
               * the PS3 output 1280x720. */
              fprintf(stderr,
                      "[present] %llu/%llu presents showed a surface cleared "
                      "after its last draw (%.1f%%); target=%u %u:0x%X %ux%u"
                      " draw_gen=%u clear_gen=%u\n",
                      (unsigned long long)blank, (unsigned long long)n,
                      100.0 * (double)blank / (double)n,
                      target, presented_surface->location,
                      presented_surface->offset,
                      presented_surface->w, presented_surface->h,
                      presented_surface->last_draw_generation,
                      presented_surface->last_clear_generation);
      } }
#if !defined(YZ_PERF_CLEAN)
    presented_surface->last_present_copy_generation =
        ++g_ld_present_copy_generation;
    yz_frontier_trace_emit(
        YZ_FT_PARITY_FLIP, buffer_id, target,
        (u32)g_ld_flip_requested,
        presented_surface->last_draw_generation,
        presented_surface->last_clear_generation,
        g_ld_fifo_get, g_ld_fifo_put, current);
    yz_frontier_trace_emit(
        YZ_FT_PARITY_SURFACE, target, presented_surface->last_write_kind,
        presented_surface->last_write_generation,
        presented_surface->last_draw_generation,
        presented_surface->last_clear_generation,
        presented_surface->last_copy_generation,
        presented_surface->last_blit_generation,
        presented_surface->last_resolve_generation);
    yz_frontier_trace_emit(
        YZ_FT_PARITY_SURFACE_AUX, target,
        presented_surface->resource_serial,
        presented_surface->last_create_generation,
        presented_surface->last_other_generation,
        presented_surface->last_guest_blit_generation,
        presented_surface->offset, presented_surface->location,
        presented_surface->last_present_copy_generation);
    yz_frontier_trace_emit(
        YZ_FT_PARITY_RENDER, target, current,
        (u32)g_ld_stats.groups_executed,
        (u32)g_ld_stats.group_drop_ring,
        g.cb_used, g.vb_used, g.srv_ring_used,
        presented_surface->last_present_copy_generation);
#endif
    { static u32 last_present_target = LD_INVALID_SURFACE;
      if (target != last_present_target) {
          ld_trace_target("present", target, buffer_id);
          last_present_target = target;
      } }
    ID3D12Resource* srcimg = presented_surface->tex;
    ld_follow_window_size();
    if (!g.ready) return;
    const u32 bbi = g.swap->lpVtbl->GetCurrentBackBufferIndex(g.swap);
    ID3D12Resource* bb = g.backbuf[bbi];

    /* A surface of another size than the swap chain is drawn stretched instead
     * of copied (CopyResource needs identical sizes). LD_PRESENT_STRETCH=0
     * restores the 1:1 copy. */
    static int stretch_on = -1;
    if (stretch_on < 0) { const char* e = getenv("LD_PRESENT_STRETCH"); stretch_on = e ? atoi(e) : 1; }
    u32 src_w = 0, src_h = 0;
    if (buffer_id < 8 && g.display_buffers[buffer_id].valid && !g.display_buffers[buffer_id].resolve_src) {
        src_w = g.display_buffers[buffer_id].width; src_h = g.display_buffers[buffer_id].height;
    }
    if ((s_out_w != g.width || s_out_h != g.height || ld_wide_shown() ||
         presented_surface->k > 1u || (stretch_on && (presented_surface->w != g.width || presented_surface->h != g.height))) &&
        ld_present_stretched(target, bbi, src_w, src_h)) {
        /* drawn over the whole backbuffer */
    } else {
    D3D12_RESOURCE_BARRIER bar[2] = {0};
    bar[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    bar[0].Transition.pResource = srcimg;
    bar[0].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    bar[0].Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    bar[0].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    bar[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    bar[1].Transition.pResource = bb;
    bar[1].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    bar[1].Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
    bar[1].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
    g.list->lpVtbl->ResourceBarrier(g.list, 2, bar);

    g.list->lpVtbl->CopyResource(g.list, bb, srcimg);

    bar[0].Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
    bar[0].Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    bar[1].Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    bar[1].Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
    g.list->lpVtbl->ResourceBarrier(g.list, 2, bar);
    }

    ld_draw_aim(bbi);          /* part of the match: in the film too */
    tape_take(bbi);
    ld_draw_screen(bbi);
    ld_draw_overlay(bbi);
    ld_draw_talk(bbi);
    ld_draw_menu(bbi);
    ld_draw_award(bbi);
    ld_draw_notice(bbi);
    hdr_finish(bbi, 1);
    /* a frame that is read back right after this is waited for */
    if (s_hdr.back_out || s_tp.slot >= 0 || !ld_flush_ahead()) ld_flush(LD_FLUSH_PRESENT);
    hdr_dump();
    tape_give();
    {
        if (!rx_owns_limit()) ld_fps_limit_wait();
        const u64 rx_id = rx_present_begin(buffer_id);
        const HRESULT present_hr = g.swap->lpVtbl->Present(g.swap, ld_present_interval(), ld_present_flags());
        rx_present_end(rx_id);
        ov_frame_shown();
        if (PS3_FT_ON()) { const uint64_t t = ps3_ft_now(); ps3_ft_span(PS3_FT_PRESENT, 0, buffer_id, 0, t, t); }
        if (SUCCEEDED(present_hr))
            ld_present_measure_record(g_ld_frames + 1u);
        else {
            fprintf(stderr,
                    "[d3d-fail] Present hr=0x%08lX frame=%u "
                    "target=%u size=%ux%u window=%ux%u\n",
                    (unsigned long)present_hr, g_ld_frames,
                    target, g.surfaces[target].w, g.surfaces[target].h,
                    g.width, g.height);
            ld_dump_dred("Present", present_hr);
            g.ready = 0;
        }
    }
#if !defined(YZ_PERF_CLEAN)
    if (LD_READ_FLAG(g_ld_diag_post_movie_pending) != 0) {
        const LONG post_movie_present =
            InterlockedIncrement(&g_ld_diag_post_movie_presents);
        if (post_movie_present == 32 &&
            InterlockedCompareExchange(
                &g_ld_diag_post_movie_pending, 0, 1) == 1) {
            char path[MAX_PATH * 2];
            snprintf(
                path, sizeof(path),
                "%s\\semantic_checkpoint_surface.ppm",
                g.vertex_diag_dir);
            const u64 nonblack =
                ld_dump_surface_ppm(path, &g.surfaces[target]);
            fprintf(stderr,
                    "[rsx-vertex-surface] reason=post-movie-32 "
                    "mode=%s target=%u pixels=%llu "
                    "nonblack=%s%llu path=%s\n",
                    ld_vertex_mode_name(), target,
                    (unsigned long long)g.surfaces[target].w *
                        g.surfaces[target].h,
                    nonblack == UINT64_MAX ? "unknown:" : "",
                    (unsigned long long)(
                        nonblack == UINT64_MAX ? 0 : nonblack),
                    path);
            fflush(stderr);
        }
    }
#endif

    { static unsigned long long packets_at_last_frame = 0;
      g_ld_last_frame_draws = (u32)(g_ld_stats.packets_seen - packets_at_last_frame);
      packets_at_last_frame = g_ld_stats.packets_seen; }
    g_ld_frames++;
    tchk_frame();
    hd_frame();
    tex_frame();
    ld_ups_present();
#if defined(YZ_PERF_PROFILE)
    ld_profile_present(g_ld_frames);
#endif
#if !defined(YZ_PERF_CLEAN)
    /* Autonomous parity capture.  Scalar records remain circular and cheap.
     * Readback begins only after two alternating display surfaces stop
     * receiving writes while FIFO progress continues, and again for the first
     * 16 held-movement presentations.  The latter continues counting to 120
     * without readback so validation does not materially alter movement. */
    {
        static int parity_enabled = -1;
        static char parity_dir[MAX_PATH * 2];
        static u32 observed_write[MAX_SURFACES];
        static u8 observed_valid[MAX_SURFACES];
        static u32 prior_target = LD_INVALID_SURFACE;
        static u32 prior_get;
        static u32 prior_put;
        static u32 dialogue_stable;
        static u64 dialogue_targets;
        static int dialogue_armed;
        static u32 dialogue_captures;
        static u32 movement_frames;
        static u32 movement_captures;
        if (parity_enabled < 0) {
            const char* enabled = getenv("RSX_PARITY_DIAG");
            const char* directory = getenv("RSX_VALIDATION_DIR");
            parity_enabled = enabled && *enabled && directory && *directory;
            if (parity_enabled) {
                strncpy(parity_dir, directory, sizeof(parity_dir) - 1u);
                parity_dir[sizeof(parity_dir) - 1u] = '\0';
            }
        }
        if (parity_enabled) {
            const LONG movement_phase = LD_READ_FLAG(g_yz_movement_proof_phase);
            const u64 elapsed = g_yz_auto_start_tick
                ? GetTickCount64() - g_yz_auto_start_tick : 0;
            surface_t* surface = &g.surfaces[target];
            const int fifo_progress =
                g_ld_fifo_get != prior_get || g_ld_fifo_put != prior_put;
            const int alternating =
                prior_target != LD_INVALID_SURFACE && prior_target != target;
            const int unchanged = observed_valid[target] &&
                observed_write[target] == surface->last_write_generation;

            if (!dialogue_armed && !dialogue_captures &&
                movement_phase == 0 &&
                ((g_ld_frame_vertex_constant_ring_recycles != 0 &&
                  elapsed >= 300000ull) || elapsed >= 420000ull)) {
                if (g_ld_frame_vertex_constant_ring_recycles != 0) {
                    dialogue_armed = 1;
                    fprintf(
                        stderr,
                        "[parity-diag] DIALOGUE HIGH-DRAW TRIGGER "
                        "elapsed_ms=%llu frame_recycles=%u total_recycles=%llu "
                        "drop_ring=%llu frame=%u flip=%llu\n",
                        (unsigned long long)elapsed,
                        g_ld_frame_vertex_constant_ring_recycles,
                        (unsigned long long)
                            g_ld_vertex_constant_ring_recycles,
                        (unsigned long long)g_ld_stats.group_drop_ring,
                        g_ld_frames,
                        (unsigned long long)g_ld_flip_requested);
                    fflush(stderr);
                } else if (fifo_progress && alternating && unchanged) {
                    dialogue_stable++;
                    if (target < 64u)
                        dialogue_targets |= 1ull << target;
                } else if (fifo_progress) {
                    dialogue_stable = 0;
                    dialogue_targets = target < 64u ? 1ull << target : 0;
                }
                if (dialogue_stable >= 12u &&
                    dialogue_targets &&
                    (dialogue_targets & (dialogue_targets - 1u)) != 0) {
                    dialogue_armed = 1;
                    fprintf(
                        stderr,
                        "[parity-diag] DIALOGUE TRIGGER elapsed_ms=%llu "
                        "stable=%u targets=%016llX drop_ring=%llu "
                        "frame=%u flip=%llu\n",
                        (unsigned long long)elapsed, dialogue_stable,
                        (unsigned long long)dialogue_targets,
                        (unsigned long long)g_ld_stats.group_drop_ring,
                        g_ld_frames,
                        (unsigned long long)g_ld_flip_requested);
                    fflush(stderr);
                }
            }
            if (dialogue_armed && dialogue_captures < 16u) {
                const u32 capture = ++dialogue_captures;
                ld_parity_capture_surface(
                    parity_dir, "dialogue", capture, buffer_id, target);
                if (capture == 16u) {
                    dialogue_armed = 0;
                    yz_frontier_trace_dump(5u);
                    fprintf(
                        stderr,
                        "[parity-diag] DIALOGUE COMPLETE captures=16 "
                        "frame=%u flip=%llu\n",
                        g_ld_frames,
                        (unsigned long long)g_ld_flip_requested);
                    fflush(stderr);
                }
            }

            if (movement_phase == 4) {
                movement_frames++;
                if (movement_captures < 16u) {
                    const u32 capture = ++movement_captures;
                    ld_parity_capture_surface(
                        parity_dir, "movement", capture, buffer_id, target);
                    if (capture == 16u)
                        yz_frontier_trace_dump(6u);
                }
                if (movement_frames == 120u) {
                    yz_frontier_trace_dump(7u);
                    fprintf(
                        stderr,
                        "[parity-diag] MOVEMENT 120 COMPLETE "
                        "captures=16 frame=%u flip=%llu groups=%llu "
                        "drop_ring=%llu\n",
                        g_ld_frames,
                        (unsigned long long)g_ld_flip_requested,
                        (unsigned long long)g_ld_stats.groups_executed,
                        (unsigned long long)g_ld_stats.group_drop_ring);
                    fflush(stderr);
                }
            }

            observed_write[target] = surface->last_write_generation;
            observed_valid[target] = 1;
            prior_target = target;
            prior_get = g_ld_fifo_get;
            prior_put = g_ld_fifo_put;
        }
    }
    /* Capture the actual presented surface at acknowledged input boundaries.
     * This is independent of desktop visibility/focus and is inert unless the
     * promotion controller explicitly enables RSX_MOVEMENT_PROOF. */
    {
        static int movement_capture = -1;
        static char movement_dir[MAX_PATH * 2];
        if (movement_capture < 0) {
            const char* enabled = getenv("RSX_MOVEMENT_PROOF");
            const char* directory = getenv("RSX_VALIDATION_DIR");
            movement_capture = enabled && directory && *directory;
            if (movement_capture) {
                strncpy(movement_dir, directory,
                        sizeof(movement_dir) - 1u);
                movement_dir[sizeof(movement_dir) - 1u] = '\0';
            }
        }
        if (movement_capture) {
            const LONG phase = LD_READ_FLAG(g_yz_movement_proof_phase);
            static u64 next_probe_tick;
            static u32 probe_serial;
            static u64 probe_delay_ms;
            static u64 probe_interval_ms;
            static int probe_configured;

            if (!probe_configured) {
                const char* delay = getenv("RSX_MOVEMENT_PROOF_DELAY_MS");
                const char* interval = getenv("RSX_MOVEMENT_PROBE_INTERVAL_MS");
                probe_delay_ms = delay && *delay
                    ? _strtoui64(delay, NULL, 10) : 780000ull;
                probe_interval_ms = interval && *interval
                    ? _strtoui64(interval, NULL, 10) : 0ull;
                if (probe_interval_ms && probe_interval_ms < 30000ull)
                    probe_interval_ms = 30000ull;
                probe_configured = 1;
            }

            /* A time threshold alone cannot distinguish authored camera work
             * from playable Akiyama.  In visual-arm mode, retain occasional
             * renderer-surface probes while dialogue input continues.  The
             * proof is armed only after one of these images visibly shows the
             * gameplay HUD, avoiding timing-dependent false positives. */
            if (phase == 0 && probe_interval_ms && g_yz_auto_start_tick) {
                const u64 now = GetTickCount64();
                const u64 elapsed = now - g_yz_auto_start_tick;
                if (elapsed >= probe_delay_ms &&
                    (!next_probe_tick || now >= next_probe_tick)) {
                    char path[MAX_PATH * 2];
                    const u32 serial = ++probe_serial;
                    snprintf(path, sizeof(path),
                             "%s\\frontier_probe_%03u.ppm",
                             movement_dir, serial);
                    {
                        const u64 nonblack =
                            ld_dump_surface_ppm(path, &g.surfaces[target]);
                        fprintf(stderr,
                                "[movement-proof] frontier-probe serial=%u "
                                "elapsed_ms=%llu frame=%u nonblack=%s%llu "
                                "path=%s\n",
                                serial, (unsigned long long)elapsed,
                                g_ld_frames,
                                nonblack == UINT64_MAX ? "unknown:" : "",
                                (unsigned long long)(
                                    nonblack == UINT64_MAX ? 0 : nonblack),
                                path);
                        fflush(stderr);
                    }
                    next_probe_tick = now + probe_interval_ms;
                }
            }
            const char* name = NULL;
            LONG next_phase = phase;
            if (phase == 1) {
                name = "movement_before.ppm";
                next_phase = 2;
            } else if (phase == 3) {
                name = "camera_after.ppm";
                next_phase = 4;
            } else if (phase == 5) {
                name = "movement_after_60s.ppm";
                next_phase = 6;
            }
            if (name) {
                char path[MAX_PATH * 2];
                snprintf(path, sizeof(path), "%s\\%s", movement_dir, name);
                ld_movement_camera_snapshot(phase);
                {
                    const u64 nonblack =
                        ld_dump_surface_ppm(path, &g.surfaces[target]);
                    fprintf(stderr,
                            "[movement-proof] capture phase=%ld frame=%u "
                            "flip=%llu nonblack=%s%llu path=%s\n",
                            phase, g_ld_frames,
                            (unsigned long long)g_ld_flip_requested,
                            nonblack == UINT64_MAX ? "unknown:" : "",
                            (unsigned long long)(
                                nonblack == UINT64_MAX ? 0 : nonblack),
                            path);
                    fflush(stderr);
                }
                InterlockedCompareExchange(
                    &g_yz_movement_proof_phase, next_phase, phase);
                if (next_phase == 6) {
                    fprintf(stderr,
                            "[movement-proof] COMPLETE sustained_ms=60000 "
                            "camera_ms=5000 frame=%u\n", g_ld_frames);
                    fflush(stderr);
                }
            }
        }
    }
    /* Narrow validation readback for the four user-visible orphanage shots.
     * This captures the renderer's actual presented surface and therefore is
     * independent of desktop focus, window visibility, and screenshot APIs.
     * It is inert unless the validation controller supplies both variables. */
    {
        static int validation_capture = -1;
        static u32 validation_dumped = 0;
        static u64 validation_origin = UINT64_MAX;
        static char validation_dir[MAX_PATH * 2];
        if (validation_capture < 0) {
            const char* enabled = getenv("RSX_VALIDATION_CAPTURE");
            const char* directory = getenv("RSX_VALIDATION_DIR");
            validation_capture = enabled && directory && *directory;
            if (validation_capture) {
                strncpy(validation_dir, directory,
                        sizeof(validation_dir) - 1u);
                validation_dir[sizeof(validation_dir) - 1u] = '\0';
            }
        }
        /* The a010 file-lifetime gate is the authoritative scene boundary in
         * clean production builds.  The older exact-mesh gate was useful for
         * a geometry experiment but is not guaranteed to occur in every
         * authored camera block, so using it for validation can miss the
         * entire scene even while valid draws are being presented. */
        if (validation_capture && validation_origin == UINT64_MAX &&
            LD_READ_FLAG(g_yz_a010_root_active) != 0) {
            validation_origin = g_ld_flip_requested;
            fprintf(stderr,
                    "[validation-capture] a010 origin flip=%llu frame=%u\n",
                    (unsigned long long)validation_origin, g_ld_frames);
        }
        if (validation_capture && validation_origin != UINT64_MAX) {
            /* Scene-open itself is a 43-flip black/fade interval.  Preserve
             * the original four-shot spacing after that measured lead-in so
             * the promotion run lands on the outdoor ground, children,
             * over-shoulder hair, and face close-up rather than the fade,
             * sink, and pre-pickup phone shots. */
            static const u64 offsets[] = {43, 128, 302, 316};
            static const char* labels[] = {
                "background-ground", "children-eyes", "hair", "face-eyes"
            };
            for (u32 i = 0; i < sizeof(offsets) / sizeof(offsets[0]); ++i) {
                const u64 requested = validation_origin + offsets[i];
                if (!(validation_dumped & (1u << i)) &&
                    g_ld_flip_requested >= requested) {
                    char path[MAX_PATH * 2];
                    snprintf(path, sizeof(path),
                             "%s\\orphanage_gpu_%s_flip_%llu.ppm",
                             validation_dir, labels[i],
                             (unsigned long long)requested);
                    const u64 nonblack =
                        ld_dump_surface_ppm(path, &g.surfaces[target]);
                    fprintf(stderr,
                            "[validation-capture] label=%s requested_flip=%llu "
                            "actual_flip=%llu frame=%u target=%u "
                            "nonblack=%s%llu path=%s\n",
                            labels[i], (unsigned long long)requested,
                            (unsigned long long)g_ld_flip_requested,
                            g_ld_frames, target,
                            nonblack == UINT64_MAX ? "unknown:" : "",
                            (unsigned long long)(
                                nonblack == UINT64_MAX ? 0 : nonblack),
                            path);
                    validation_dumped |= 1u << i;
                }
            }
        }
    }
#endif
    /* First 32 frames verbatim, then every 32nd: keeps the log bounded while
     * making the TRUE frame count measurable from the log. (The old hard cap
     * at 32 made "stalls at frame ~32" unfalsifiable from the .err alone.) */
    if (g_ld_frames <= 32 || (g_ld_frames & 31) == 0) {
        /* drop{prim} by RSX primitive: 1 points 2 lines 3 line loop 4 line strip
         * 9 quad strip 10 polygon (5-8 are drawn). */
        unsigned long long dp = 0;
        for (int i = 0; i < 16; i++) dp += g_ld_drop_prim_by[i];
        if (dp)
            fprintf(stderr, "[live-draw] frame %u drop{prim} by primitive: points=%llu lines=%llu "
                    "lineloop=%llu linestrip=%llu quadstrip=%llu polygon=%llu other=%llu\n", g_ld_frames,
                    g_ld_drop_prim_by[1], g_ld_drop_prim_by[2], g_ld_drop_prim_by[3], g_ld_drop_prim_by[4],
                    g_ld_drop_prim_by[9], g_ld_drop_prim_by[10],
                    dp - g_ld_drop_prim_by[1] - g_ld_drop_prim_by[2] - g_ld_drop_prim_by[3]
                       - g_ld_drop_prim_by[4] - g_ld_drop_prim_by[9] - g_ld_drop_prim_by[10]);
    }
    if (g_ld_frames <= 32 || (g_ld_frames & 31) == 0)
        fprintf(stderr,
                "[live-draw] frame %u packets[seen=%llu queued=%llu movie=%llu qfull=%llu] "
                "groups[seen=%llu exec=%llu empty=%llu drop{fetch=%llu degen=%llu prim=%llu "
                "alloc=%llu pso=%llu ring=%llu surface=%llu}] clears[guest=%llu badsurf=%llu implicitZ=%llu] "
                "textures[cached=%u/%u full=%llu decodefail=%llu depthSRV=%llu rejectZ=%llu] "
                "vtex[cached=%u enabled=%llu binds=%llu uploads=%llu refresh=%llu "
                "unsupported=%llu missingTXL=%llu] divider=%llu "
                "balance[p=%s g=%s] binds[white=%llu real=%llu surf=%llu] (cumulative)\n",
                g_ld_frames,
                g_ld_stats.packets_seen, g_ld_stats.packets_queued,
                g_ld_stats.packets_movie, g_ld_stats.packets_queue_full,
                g_ld_stats.groups_seen, g_ld_stats.groups_executed,
                g_ld_stats.groups_empty, g_ld_stats.group_drop_fetch,
                g_ld_stats.group_drop_degenerate, g_ld_stats.group_drop_primitive,
                g_ld_stats.group_drop_alloc, g_ld_stats.group_drop_pso,
                g_ld_stats.group_drop_ring, g_ld_stats.group_drop_surface,
                g_ld_stats.clears, g_ld_stats.clear_drop_surface,
                g_ld_stats.implicit_depth_clears,
                g.n_textures, MAX_TEXTURES,
                (unsigned long long)g_ld_texture_cache_full,
                (unsigned long long)g_ld_texture_decode_fail,
                (unsigned long long)g_ld_zdepth_srv_binds,
                (unsigned long long)g_ld_zdepth_srv_reject_no_write,
                g.n_vtex,
                (unsigned long long)g_ld_vtex_enabled,
                (unsigned long long)g_ld_vtex_binds,
                (unsigned long long)g_ld_vtex_uploads,
                (unsigned long long)g_ld_vtex_refreshes,
                (unsigned long long)g_ld_vtex_unsupported,
                (unsigned long long)g_ld_vtex_missing_for_txl,
                (unsigned long long)g_ld_divider_fetches,
                g_ld_stats.packets_seen == g_ld_stats.packets_queued +
                    g_ld_stats.packets_movie + g_ld_stats.packets_queue_full ? "ok" : "BAD",
                g_ld_stats.groups_seen == ld_groups_accounted() ? "ok" : "BAD",
                g_ld_bind_white, g_ld_bind_real, g_ld_bind_surf);
    /* [fps] heartbeat: direct frame-rate logging, one line per ~5s wall.
     * Exists because pace repeatedly had to be inferred from frame-counter
     * arithmetic and log ordering, and two such inferences were wrong in one
     * night (s42). Volume-bounded per LESSONS #6c. */
    { static ULONGLONG fps_t0 = 0; static u32 fps_f0 = 0;
      ULONGLONG now = GetTickCount64();
      if (fps_t0 == 0) { fps_t0 = now; fps_f0 = g_ld_frames; }
      else if (now - fps_t0 >= 5000) {
          /* PS1_PC=1: the R3000 state block (0x76C080) on the same heartbeat.
           *
           * READ +0x124 (instructions retired), NOT +0x108. The interpreter
           * loads PC from +0x108 on entry (lwz r26, 0x108(r23) at 0x001066CC)
           * and writes it back only in its epilogue (stw r26, 0x108(r23) at
           * 0x00106964) -- and it has not returned, because it is entered once
           * and loops internally. So +0x108 is stale from boot: 280,000 reads
           * across 14 samples gave 0xBFC00000 every time while +0x124 climbed
           * past a billion. Reading that as "stuck at the reset vector" would
           * be wrong twice over -- the epilogue does `ori r26, r26, 0x80`
           * first, so a real exit there could not even write 0xBFC00000.
           *
           * +0x124 is updated from inside the loop and is the honest progress
           * signal. Finding the LIVE pc needs the interpreter's register, not
           * this field. */
          { static int pc_on = -1;
            if (pc_on < 0) pc_on = getenv("PS1_PC") ? 1 : 0;
            if (pc_on) {
                extern uint32_t vm_read32(uint64_t);
                /* One read of +0x108 cannot tell a reset loop from a field that
                 * is simply not live between interpreter entries -- both look
                 * like a constant 0xBFC00000. So sample it hard: 20000 reads,
                 * and report how many DISTINCT values appear plus the lowest
                 * and highest. A live PC sweeps; a dead field does not. */
                uint32_t lo = 0xFFFFFFFFu, hi = 0, prev = 0, chg = 0;
                for (int k = 0; k < 20000; k++) {
                    uint32_t v = vm_read32(0x76C080u + 0x108u);
                    if (v < lo) lo = v;
                    if (v > hi) hi = v;
                    if (k && v != prev) chg++;
                    prev = v;
                }
                /* The PS1 GPU command ring. func_0010F658 pushes one 0x100-byte
                 * packet per GP0 batch (header 3 at +0, payload from +0x10) and
                 * advances a write offset; the four GPU SPUs consume it. If this
                 * offset never moves, the R3000 is not producing draw commands
                 * at all, and no amount of SPU-side work will help.
                 *
                 *   ring_off_ptr = *(TOC-0x794C)   (TOC = 0x1C3D30)
                 *   ring_base    = *(TOC-0x7918)
                 * from func_0010F658's first two instructions. */
                uint32_t roff_p = vm_read32(0x1BC3E4u);
                uint32_t rbase  = vm_read32(0x1BC418u);
                uint32_t roff   = roff_p ? vm_read32(roff_p) : 0xFFFFFFFFu;
                /* Each GPU SPU polls its OWN local store at 0x15010 for that
                 * offset (it reports that address to the PPU through its
                 * outbound mailbox during init), and a raw SPU's local store is
                 * aliased into guest memory at 0xE0000000 + n*0x100000 -- so
                 * these four reads see exactly what the SPU sees. If they match
                 * `off`, the kick landed and the SPUs are simply not reacting;
                 * if they do not, the kick is being lost. Opposite problems. */
                /* +0x15010 is the offset the PPU publishes to this SPU;
                 * +0x15020 is how far the SPU has actually CONSUMED (its work
                 * loop at 0x3158 advances it by 0x100 per packet under the same
                 * 0x007FFFFF mask the PPU uses, and stores it back). The pair
                 * separates "the SPUs are not being told" from "the SPUs are
                 * told and not working" from "both are fine and the problem is
                 * downstream in compositing". */
                uint32_t ls[4], cons[4];
                for (int n = 0; n < 4; n++) {
                    uint32_t w = 0xE0000000u + (uint32_t)n * 0x100000u;
                    ls[n]   = vm_read32(w + 0x15010u);
                    cons[n] = vm_read32(w + 0x15020u);
                }
                /* The scheduler's own state. func_00105FA8 hands the
                 * interpreter a budget at +0x120; when that is permanently zero
                 * the interpreter spins without executing. These are the fields
                 * it works from, so a frozen run says WHICH state it froze in
                 * rather than just that it froze. */
                fprintf(stderr, "[ps1] pc=0x%08X(chg=%u) exited=%u total=%u"
                                " cost=%u budget=%d reason=%d evhead=0x%08X"
                                " ring[off=0x%08X] pub[%06X %06X %06X %06X]"
                                " done[%06X %06X %06X %06X]\n",

                        lo, chg,
                        vm_read32(0x76C080u + 0x110u),
                        vm_read32(0x76C080u + 0x124u),
                        vm_read32(0x76C080u + 0x114u),
                        (int32_t)vm_read32(0x76C080u + 0x120u),
                        (int32_t)vm_read32(0x76C080u + 0x138u),
                        vm_read32(0x76C080u + 0x540u),
                        roff, ls[0], ls[1], ls[2], ls[3],
                        cons[0], cons[1], cons[2], cons[3]);
                /* Does PS1 VRAM actually have pixels in it?
                 *
                 * The texture the PS3 side binds for the PS1 framebuffer is
                 * location 1 (RSX local), offset 0x400000, 1024x512 fmt 0xE2 --
                 * exactly PS1 VRAM. Everything upstream of here is now known
                 * good (the four GPU SPUs consume every packet the R3000
                 * produces), so this is the first place the picture can go
                 * missing: either the SPUs are not writing pixels, or they are
                 * and our compositing drops them. Count non-zero words rather
                 * than guessing from a window capture -- PrintWindow on a D3D12
                 * swapchain cannot tell "black" from "capture failed". */
                { const u8* fb = guest_ptr(1u, 0x400000u, 1024u * 512u * 2u);
                  /* The guest EA of PS1 VRAM, once. Watching 0xC0400000 --
                   * derived from cellGcmSys's localAddress -- caught no writes
                   * at all from either the PPU store path or SPU DMA, which is
                   * either a real finding or a wrong address. This says which,
                   * instead of assuming. */
                  { static int shown = 0;
                    extern uint8_t* vm_base;
                    if (!shown && fb && vm_base) { shown = 1;
                        fprintf(stderr, "[ps1] VRAM guest EA = 0x%08X\n",
                                (u32)(size_t)(fb - vm_base)); } }
                  if (!fb) fprintf(stderr, "[ps1] vram: not mapped\n");
                  else {
                      u32 nz = 0, first = 0xFFFFFFFFu, n = 1024u * 512u / 2u;
                      const u32* w32 = (const u32*)fb;
                      for (u32 i = 0; i < n; i++)
                          if (w32[i]) { nz++; if (first == 0xFFFFFFFFu) first = i * 4u; }
                      fprintf(stderr, "[ps1] vram nonzero=%u/%u first=+0x%X\n",
                              nz, n, first == 0xFFFFFFFFu ? 0u : first);
                      /* PS1_EVENTS=1: the three kernel events the BIOS polls.
                       *
                       * The BIOS parks at 0xBFC53840 calling TestEvent
                       * (B-table 0x0B, trampoline 0xBFC58B60) on three
                       * descriptors loaded from PS1 kernel RAM 0x0000B21C,
                       * 0x0000B224 and 0x0000B228. Reading their event CLASS
                       * says what it is waiting for; the PS1 CD class is
                       * 0xF0000003.
                       *
                       * PS1 RAM base is *(TOC-0x79D4) = 0x00770780, and the
                       * interpreter reads PS1 memory with lwbrx -- PS1 RAM is
                       * stored LITTLE-endian in guest memory, so every read
                       * here has to be byte-swapped. Reading it big-endian
                       * would produce plausible-looking nonsense. */
                      { static int ev = -1; static int ev_done = 0;
                        if (ev < 0) ev = getenv("PS1_EVENTS") ? 1 : 0;
                        static int ev_beats = 0;
                        if (ev && !ev_done && ++ev_beats >= 3) {
                            ev_done = 1;
                            const u32 ram = vm_read32(0x001BC35Cu);
                            #define PS1LE(a) __builtin_bswap32(vm_read32((ram) + (u32)(a)))
                            const u32 tot_evcb = PS1LE(0x0120);
                            const u32 tot_size = PS1LE(0x0124);
                            fprintf(stderr, "[ps1ev] ram=0x%08X  EvCB tbl=0x%08X size=%u\n",
                                    ram, tot_evcb, tot_size);
                            /* All FIVE slots CdInit fills, not just the three
                             * the poll loop reads: -0x4de8/-0x4de4/-0x4de0/
                             * -0x4ddc/-0x4dd8 = 0xB218..0xB228. All zero means
                             * CdInit never ran; a mix means it ran partway. */
                            static const u32 slot[5] = { 0xB218u, 0xB21Cu, 0xB220u,
                                                         0xB224u, 0xB228u };
                            for (int k = 0; k < 5; k++) {
                                const u32 h = PS1LE(slot[k]);
                                fprintf(stderr, "[ps1ev]   slot 0x%04X handle=0x%08X",
                                        slot[k], h);
                                if ((h >> 24) == 0xF1u && tot_evcb) {
                                    const u32 idx = h & 0xFFFFu;
                                    const u32 cb  = (tot_evcb & 0x1FFFFFu) + idx * 0x1Cu;
                                    fprintf(stderr, "  idx=%u class=0x%08X status=0x%08X"
                                                    " spec=0x%08X mode=0x%08X",
                                            idx, PS1LE(cb + 0), PS1LE(cb + 4),
                                            PS1LE(cb + 8), PS1LE(cb + 12));
                                }
                                fprintf(stderr, "\n");
                            }
                            /* Dump the whole EvCB table. The table pointer
                             * itself is valid (0xA000E028, 448 bytes = 16
                             * entries of 0x1C), so the PS1 kernel IS up and
                             * events CAN be opened. Whether any ARE distinguishes
                             * "CdInit specifically never ran" from "nothing ever
                             * opens an event", which are very different faults.
                             * EvCB layout: class +0, status +4, spec +8,
                             * mode +0xC, func +0x10. */
                            { const u32 tb = tot_evcb & 0x1FFFFFu;
                              const u32 n = tot_size / 0x1Cu;
                              u32 live = 0;
                              for (u32 i = 0; i < n && i < 32; i++) {
                                  const u32 cb = tb + i * 0x1Cu;
                                  const u32 cls = PS1LE(cb + 0);
                                  const u32 st  = PS1LE(cb + 4);
                                  if (!cls && !st) continue;
                                  live++;
                                  fprintf(stderr, "[ps1ev]   EvCB[%2u] class=0x%08X"
                                                  " status=0x%08X spec=0x%08X"
                                                  " mode=0x%08X func=0x%08X\n",
                                          i, cls, st, PS1LE(cb + 8),
                                          PS1LE(cb + 12), PS1LE(cb + 16));
                              }
                              fprintf(stderr, "[ps1ev]   %u of %u EvCB entries in use\n",
                                      live, n); }
                            #undef PS1LE
                        } }
                      /* PS1_GP0HIST=1: which GP0 PRIMITIVES the ring actually
                       * carries, as a histogram over the last 64 packets.
                       *
                       * "The menu draws but nothing 3D does" is a statement
                       * about primitive TYPES, and no counter here reported
                       * those -- packets, groups and VRAM pixels all count the
                       * same whether the PS1 is drawing a textured rectangle or
                       * a gouraud triangle. GP0 opcodes: 0x20-0x3F polygons,
                       * 0x40-0x5F lines, 0x60-0x7F rectangles, 0x80+ transfers,
                       * 0x00-0x1F misc/state. If the 3D is missing because the
                       * polygons never reach the ring, that is upstream in the
                       * R3000; if they reach it, it is the rasteriser or the
                       * composite. Opposite halves of the pipeline. */
                      { static int gh = -1;
                        if (gh < 0) gh = getenv("PS1_GP0HIST") ? 1 : 0;
                        if (gh && rbase && roff >= 0x4000u) {
                            unsigned cls[8] = {0}; unsigned pk_types[8] = {0};
                            for (u32 k = 1; k <= 64u; k++) {
                                const u32 pk = rbase + ((roff - k * 0x100u) & 0x007FFFFFu);
                                pk_types[vm_read32(pk) & 7u]++;
                                for (u32 q = 0; q < 60u; q++) {
                                    const u32 w = vm_read32(pk + 0x10u + q * 4u);
                                    if (!w) continue;
                                    cls[(w >> 24) >> 5]++;   /* opcode/0x20 */
                                }
                            }
                            /* PS1 VRAM comes out solid 0x83E0 -- R=0, G=31,
                             * B=0, mask bit set -- across the full 640-pixel
                             * display width, fully written (207 DMA writes per
                             * 64-byte block). Something paints the screen
                             * green. GP0 0x02 is Fill Rectangle and its colour
                             * word is right here in the ring, so print the
                             * fills: if the guest asks for green, the bug is
                             * upstream in the R3000; if it asks for something
                             * else, our SPU rasteriser is packing the colour
                             * wrong. Opposite halves of the pipeline. */
                            for (u32 k = 1; k <= 64u; k++) {
                                const u32 pk = rbase + ((roff - k * 0x100u) & 0x007FFFFFu);
                                for (u32 q = 0; q < 58u; q++) {
                                    const u32 w = vm_read32(pk + 0x10u + q * 4u);
                                    if ((w >> 24) != 0x02u) continue;
                                    fprintf(stderr, "[gp0fill] pkt+0x%X"
                                                    " cmd=%08X xy=%08X wh=%08X\n",
                                            0x10u + q * 4u, w,
                                            vm_read32(pk + 0x14u + q * 4u),
                                            vm_read32(pk + 0x18u + q * 4u));
                                    break;
                                }
                            }
                            fprintf(stderr, "[gp0hist] last 64 pkts types[");
                            for (int q = 0; q < 8; q++) fprintf(stderr, "%u ", pk_types[q]);
                            fprintf(stderr, "] words: misc=%u POLY=%u line=%u"
                                            " rect=%u xfer=%u %u %u %u\n",
                                    cls[0], cls[1], cls[2], cls[3],
                                    cls[4], cls[5], cls[6], cls[7]);
                        } }
                      /* PS1_RINGDUMP=1: the last few GP0 command packets.
                       *
                       * func_0010F658 writes one 0x100-byte packet per batch:
                       * a type word at +0 (it writes 3 in one variant and 2 in
                       * another) and the payload from +0x10. The four GPU SPUs
                       * consume every packet and never DMA a pixel to VRAM, so
                       * the question is what these packets actually contain --
                       * PS1 GP0 drawing commands, or only state and sync. */
                      { static int rd2 = -1; static int shown = 0;
                        if (rd2 < 0) rd2 = getenv("PS1_RINGDUMP") ? 1 : 0;
                        if (rd2 && shown < 3 && rbase && roff >= 0x300u) {
                            shown++;
                            for (int k = 3; k >= 1; k--) {
                                const u32 pk = rbase + ((roff - (u32)k * 0x100u) & 0x007FFFFFu);
                                fprintf(stderr, "[ring] pkt@0x%08X type=%u:", pk,
                                        vm_read32(pk));
                                for (u32 q = 0; q < 12; q++)
                                    fprintf(stderr, " %08X", vm_read32(pk + 0x10u + q * 4u));
                                fprintf(stderr, "\n");
                            }
                        } }
                      { static u32 rdy = 0;
                        if (!rdy) { const char* re = getenv("PS1_VRAM_READY");
                                    rdy = re ? (u32)strtoul(re, 0, 0) : 20000u; }
                        if (nz >= rdy) g_ld_ps1_vram_ready = 1; }
                      /* PS1_FBDUMP=<path>: write PS1 VRAM out as a PPM.
                       *
                       * This exists because "the window is black" was an
                       * ASSUMPTION for a long stretch of this port: PrintWindow
                       * on a D3D12 swapchain returns black whether the page is
                       * black or the capture simply failed, so every screenshot
                       * was unfalsifiable. This reads the pixels the PS1 itself
                       * produced, straight out of guest memory, with no D3D and
                       * no window involved. 1024x512, 16-bit 1-5-5-5, pitch
                       * 2048 -- the format the [tex-refresh] line reports. */
                      /* ONE dump, taken once the framebuffer has at least
                       * PS1_FBDUMP_MIN non-zero words (default 20000).
                       *
                       * It used to write a 1.5 MB PPM on every heartbeat, and
                       * that instrumentation was itself most of the
                       * "nondeterminism" this port was chasing: runs carrying
                       * the periodic dump reached 0-7,127 non-zero words, while
                       * clean runs reach 75,527 every time. Measuring the thing
                       * was changing it. One dump, gated on content. */
                      { const char* dp = getenv("PS1_FBDUMP");
                        static int dumped = 0;
                        u32 want = 20000;
                        { const char* mn = getenv("PS1_FBDUMP_MIN");
                          if (mn) want = (u32)strtoul(mn, 0, 0); }
                        if (dp && !dumped && nz >= want) {
                            dumped = 1;
                            char path[512];
                            snprintf(path, sizeof path, "%s", dp);
                            FILE* f = fopen(path, "wb");
                            if (f) {
                                fprintf(f, "P6\n1024 512\n255\n");
                                for (u32 y = 0; y < 512; y++) {
                                    const u8* row = fb + (size_t)y * 2048u;
                                    for (u32 x = 0; x < 1024; x++) {
                                        u16 p = (u16)(row[x * 2] | (row[x * 2 + 1] << 8));
                                        u8 rgb[3];
                                        rgb[0] = (u8)(((p >> 10) & 0x1F) * 255 / 31);
                                        rgb[1] = (u8)(((p >> 5)  & 0x1F) * 255 / 31);
                                        rgb[2] = (u8)(( p        & 0x1F) * 255 / 31);
                                        fwrite(rgb, 1, 3, f);
                                    }
                                }
                                fclose(f);
                            }
                        } }
                  } }
                (void)hi; (void)rbase;
            } }
          fprintf(stderr, "[fps] %.1f (frames %u..%u over %.1fs)\n",
                  (g_ld_frames - fps_f0) * 1000.0 / (double)(now - fps_t0),
                  fps_f0, g_ld_frames, (now - fps_t0) / 1000.0);
          fps_t0 = now; fps_f0 = g_ld_frames;
      } }
    /* RSX_DUMP_EVERY=N: also dump every Nth frame, not just the first 8 --
     * a title whose content starts after the boot clears is invisible otherwise. */
    static int ld_dump_every = -1;
    if (ld_dump_every < 0) { const char* e = getenv("RSX_DUMP_EVERY"); ld_dump_every = e ? atoi(e) : 0; }
    if (LD_DIAG_ENABLED("RSX_DUMP") &&
        (g_ld_frames <= 8 || (ld_dump_every > 0 && (g_ld_frames % (u32)ld_dump_every) == 0))) {
        /* Dump the presented color surface (RENDER_TARGET state -> safe). */
        const u32 cur = current_surface();
        if (cur != LD_INVALID_SURFACE) {
            char path[256];
            snprintf(path, sizeof(path), "scratch\\ld_frame_%02u.ppm", g_ld_frames);
            ld_dump_surface_ppm(path, &g.surfaces[cur]);
        }
    }
#if !defined(YZ_PERF_CLEAN)
    if (rsx_live_draw_a010_probe_active()) {
        const u32 elapsed = g_ld_frames - g_ld_a010_probe_start_frame;
        const int targeted = getenv("RSX_A010_SURFACE_DUMP") != NULL;
        u32 sample_every = 16u;
        const char *sample_every_env = getenv("RSX_A010_SURFACE_EVERY");
        if (sample_every_env) {
            const int parsed = atoi(sample_every_env);
            if (parsed > 0 && parsed <= 64)
                sample_every = (u32)parsed;
        }
        /* Loading consumes roughly 150 fast flips before a010. Sampling every
         * 16 frames spans the load and complete AUTH window while keeping the
         * synchronous readbacks from becoming the scene's clock. */
        const int world_ready =
            LD_READ_FLAG(g_ld_a010_world_ready) != 0;
        /* Targeted readbacks are intentionally expensive: each surface dump
         * submits and fences the open D3D12 list.  Do not perturb the producer
         * while it is still assembling the first a010 world command chain;
         * begin targeted capture only after a real scene mesh was observed. */
        const int capture_once =
            targeted && getenv("RSX_A010_CAPTURE_ONCE") != NULL;
        const int explicit_probe_fallback =
            capture_once && getenv("RSX_A010_PROBE") != NULL &&
            elapsed >= 192u;
        /* The exact healthy-mesh tuple is the strongest capture gate, but a
         * broken natural scene may never produce it. An explicitly requested
         * one-shot probe therefore gets one bounded fallback after 192 scene
         * flips, late enough to be past a010's loading/transition frames. */
        if ((!targeted || world_ready || explicit_probe_fallback) &&
            (elapsed % sample_every) == 0 &&
            (!targeted || elapsed <= 208u ||
             (capture_once && g_ld_a010_probe_sample == 0u))) {
            u64 mask = g_ld_a010_probe_touched;
            const u32 cur = current_surface();
            if (targeted) {
                mask = 0;
                for (u32 i = 0; i < g.n_surfaces && i < 64; i++) {
                    const u32 off = g.surfaces[i].offset;
                    /* Working a010 replay: 0xE40000 and 0x1800000 carry
                     * 1,481/1,727 scene draws; 0x2D10000 and 0x2710000 are
                     * the two depth-derived color passes; 0x1440000 is the
                     * final seven-draw composite. */
                    if (off == 0x00E40000u || off == 0x01800000u ||
                        off == 0x02D10000u || off == 0x02710000u ||
                        off == 0x01440000u ||
                        i == target)
                        mask |= 1ull << i;
                }
            } else if (cur < 64) {
                mask |= 1ull << cur;
            }
            fprintf(stderr,
                    "[a010-probe] SAMPLE n=%u live_frame=%u elapsed=%u "
                    "present=%u current=%u buffer=%u touched=0x%016llX "
                    "surfaces=%u targeted=%d\n",
                    g_ld_a010_probe_sample, g_ld_frames, elapsed, target, cur,
                    buffer_id, (unsigned long long)mask, g.n_surfaces,
                    targeted);
            for (u32 i = 0; i < g.n_surfaces && i < 64; i++) {
                if (!(mask & (1ull << i))) continue;
                char path[256];
                snprintf(path, sizeof(path),
                         "scratch\\a010_probe\\sample_%03u_frame_%05u_"
                         "surface_%02u_off_%08X.ppm",
                         g_ld_a010_probe_sample, g_ld_frames, i,
                         g.surfaces[i].offset);
                ld_dump_surface_ppm(path, &g.surfaces[i]);
                fprintf(stderr,
                        "[a010-probe] SURFACE sample=%u index=%u location=%u "
                        "offset=0x%08X size=%ux%u role=%s\n",
                        g_ld_a010_probe_sample, i, g.surfaces[i].location,
                        g.surfaces[i].offset, g.surfaces[i].w,
                        g.surfaces[i].h,
                        i == target ? "present" : "offscreen");
            }
            g_ld_a010_probe_touched = 0;
            g_ld_a010_probe_sample++;
            fflush(stderr);
            if (capture_once) {
                FILE* acceptance =
                    fopen("scratch\\a010_acceptance.txt", "a");
                if (acceptance) {
                    fprintf(acceptance,
                            "surface-capture sample=%u frame=%u mask=%016llX\n",
                            g_ld_a010_probe_sample - 1u, g_ld_frames,
                            (unsigned long long)mask);
                    fclose(acceptance);
                }
                InterlockedExchange(&g_ld_a010_probe_active, 0);
            }
        }
        if (elapsed >= 640 &&
            (!capture_once || g_ld_a010_probe_sample != 0u)) {
            fprintf(stderr,
                    "[a010-probe] END frame-cap live_frame=%u samples=%u\n",
                    g_ld_frames, g_ld_a010_probe_sample);
            fflush(stderr);
            InterlockedExchange(&g_ld_a010_probe_active, 0);
        }
    }
#endif

    /* new frame: reset per-frame ring cursors */
    g.vb_used = 0; g.ib_used = 0; g.cb_used = 0; g_ld_ring_epoch++; g.ps_cb_used = 0; g_ld_ring_epoch++;
    g.srv_ring_used = 0; g_ld_ring_epoch++; g.smp_ring_used = 0;
#if !defined(YZ_PERF_CLEAN)
    g_ld_frame_vertex_constant_ring_recycles = 0;
#endif
    g.depth_cleared = 0;
    /* Per-zeta resources model persistent RSX memory.  Do not mark them
     * uncleared at a host-frame boundary: the implicit-clear branch would
     * erase depth rendered in an earlier frame and demote had_write before a
     * later pass can sample that zeta.  Only an actual guest depth clear may
     * clear/demote a tracked zeta (sink_clear does that above). */
}

void rsx_live_draw_shutdown(void)
{
    if (!g.ready) return;
    ld_vertex_diag_emit("shutdown", 1);
    ld_present_measure_dump();
    /* let the GPU drain, then release. (Best-effort; process teardown also
     * reclaims.) */
    ld_flush(LD_FLUSH_SHUTDOWN);
#if defined(YZ_PERF_PROFILE)
    fprintf(stderr,
            "[rsx-perf-summary] frames=%u "
            "pso{look=%llu hit=%llu miss=%llu probes=%llu full=%llu "
            "cached=%u capacity=%u mem_kb=%.1f} "
            "reject{requests=%llu unique=%u "
            "world=%llu/%u character=%llu/%u "
            "ui=%llu/%u other=%llu/%u} "
            "hlsl{vs_lookup=%llu vs_hit=%llu vs_compile=%llu vs_unique=%u "
            "ps_lookup=%llu ps_hit=%llu ps_compile=%llu ps_unique=%u} "
            "time_ms{decompile=%.3f vs_compile=%.3f ps_compile=%.3f "
            "create_pso=%.3f flush=%.3f fence=%.3f draw_cpu=%.3f} "
            "vertex{path=%s used_avg=%.3f used_max=%u "
            "legacy_mb=%.3f actual_mb=%.3f fetch_pack_ms=%.3f} "
            "vb_sync{flushes=%llu flush_ms=%.3f wait_ms=%.3f} "
            "frame{count=%llu avg_ms=%.3f compile_free=%llu "
            "compile_free_avg_ms=%.3f} "
            "draw{input_v=%llu expanded_v=%llu vb_mb=%.3f} "
            "tex{cached=%u evictions=%llu upload_mb=%.3f "
            "decode=%llu decode_ms=%.3f} "
            "high{upload_mb=%.3f vb_mb=%.3f retired=%u}\n",
            g_ld_frames,
            (unsigned long long)g_ld_profile.total.pso_lookups,
            (unsigned long long)g_ld_profile.total.pso_hits,
            (unsigned long long)g_ld_profile.total.pso_misses,
            (unsigned long long)g_ld_profile.total.pso_probes,
            (unsigned long long)g_ld_profile.total.pso_full,
            g.n_psos,
            MAX_PSOS,
            (double)sizeof(g.psos) / 1024.0,
            (unsigned long long)g_ld_profile.total.pso_full,
            g_ld_profile.n_rejected_pso_keys,
            (unsigned long long)
                g_ld_profile.rejected_pso_requests[LD_REJECT_WORLD],
            g_ld_profile.rejected_pso_unique[LD_REJECT_WORLD],
            (unsigned long long)
                g_ld_profile.rejected_pso_requests[LD_REJECT_CHARACTER],
            g_ld_profile.rejected_pso_unique[LD_REJECT_CHARACTER],
            (unsigned long long)
                g_ld_profile.rejected_pso_requests[LD_REJECT_UI],
            g_ld_profile.rejected_pso_unique[LD_REJECT_UI],
            (unsigned long long)
                g_ld_profile.rejected_pso_requests[LD_REJECT_OTHER],
            g_ld_profile.rejected_pso_unique[LD_REJECT_OTHER],
            (unsigned long long)g_ld_profile.total.vs_blob_lookups,
            (unsigned long long)g_ld_profile.total.vs_blob_hits,
            (unsigned long long)g_ld_profile.total.vs_compile_calls,
            g_ld_profile.n_vs_hashes,
            (unsigned long long)g_ld_profile.total.ps_blob_lookups,
            (unsigned long long)g_ld_profile.total.ps_blob_hits,
            (unsigned long long)g_ld_profile.total.ps_compile_calls,
            g_ld_profile.n_ps_hashes,
            ld_profile_ticks_ms(g_ld_profile.total.decompile_qpc),
            ld_profile_ticks_ms(g_ld_profile.total.vs_compile_qpc),
            ld_profile_ticks_ms(g_ld_profile.total.ps_compile_qpc),
            ld_profile_ticks_ms(g_ld_profile.total.create_pso_qpc),
            ld_profile_ticks_ms(g_ld_profile.total.flush_qpc),
            ld_profile_ticks_ms(g_ld_profile.total.fence_wait_qpc),
            ld_profile_ticks_ms(g_ld_profile.total.sink_end_qpc),
            ld_vertex_mode_name(),
            g_ld_profile.total.used_attribute_draws
                ? (double)g_ld_profile.total.used_attribute_sum /
                      (double)g_ld_profile.total.used_attribute_draws
                : 0.0,
            g_ld_profile.total_used_attribute_max,
            (double)g_ld_profile.total.legacy_vertex_upload_bytes /
                (1024.0 * 1024.0),
            (double)g_ld_profile.total.vertex_upload_bytes /
                (1024.0 * 1024.0),
            ld_profile_ticks_ms(
                g_ld_profile.total.vertex_fetch_pack_qpc),
            (unsigned long long)
                g_ld_profile.total.flush_reason[LD_FLUSH_VERTEX_RING],
            ld_profile_ticks_ms(
                g_ld_profile.total
                    .flush_reason_qpc[LD_FLUSH_VERTEX_RING]),
            ld_profile_ticks_ms(
                g_ld_profile.total
                    .fence_reason_qpc[LD_FLUSH_VERTEX_RING]),
            (unsigned long long)g_ld_profile.measured_frames,
            g_ld_profile.measured_frames
                ? g_ld_profile.total_frame_ms /
                      (double)g_ld_profile.measured_frames
                : 0.0,
            (unsigned long long)g_ld_profile.compile_free_frames,
            g_ld_profile.compile_free_frames
                ? g_ld_profile.compile_free_frame_ms /
                      (double)g_ld_profile.compile_free_frames
                : 0.0,
            (unsigned long long)g_ld_profile.total.input_vertices,
            (unsigned long long)g_ld_profile.total.expanded_vertices,
            (double)g_ld_profile.total.vertex_upload_bytes /
                (1024.0 * 1024.0),
            g.n_textures,
            (unsigned long long)g_ld_texture_cache_evictions,
            (double)g_ld_profile.total.texture_upload_bytes /
                (1024.0 * 1024.0),
            (unsigned long long)
                g_ld_profile.total.texture_decode_calls,
            ld_profile_ticks_ms(
                g_ld_profile.total.texture_decode_qpc),
            (double)g_ld_profile.total_upload_high / (1024.0 * 1024.0),
            (double)g_ld_profile.total_vb_high / (1024.0 * 1024.0),
            g_ld_profile.total_retired_high);
    fprintf(stderr,
            "[shader-cache-summary] "
            "vs{count=%u capacity=%u lookups=%llu hits=%llu "
            "misses=%llu inserts=%llu full_rejects=%llu "
            "compile_calls=%llu lookup_ms=%.3f compile_ms=%.3f "
            "post2048_distinct=%llu post2048_repeats=%llu "
            "source_bytes=%llu blob_bytes=%llu} "
            "ps{count=%u capacity=%u lookups=%llu hits=%llu "
            "misses=%llu inserts=%llu full_rejects=%llu "
            "compile_calls=%llu lookup_ms=%.3f compile_ms=%.3f "
            "post2048_distinct=%llu post2048_repeats=%llu "
            "source_bytes=%llu blob_bytes=%llu}\n",
            g.vs_blobs.count, MAX_SHADER_BLOBS,
            (unsigned long long)g_ld_profile.total.vs_blob_lookups,
            (unsigned long long)g_ld_profile.total.vs_blob_hits,
            (unsigned long long)g_ld_profile.total.vs_blob_misses,
            (unsigned long long)g_ld_profile.total.vs_blob_inserts,
            (unsigned long long)g_ld_profile.total.vs_blob_full_rejects,
            (unsigned long long)g_ld_profile.total.vs_compile_calls,
            ld_profile_ticks_ms(g_ld_profile.total.vs_blob_lookup_qpc),
            ld_profile_ticks_ms(g_ld_profile.total.vs_compile_qpc),
            (unsigned long long)
                g_ld_profile.total.vs_post_boundary_distinct,
            (unsigned long long)
                g_ld_profile.total.vs_post_boundary_repeats,
            (unsigned long long)g.vs_blobs.retained_source_bytes,
            (unsigned long long)g.vs_blobs.retained_blob_bytes,
            g.ps_blobs.count, MAX_SHADER_BLOBS,
            (unsigned long long)g_ld_profile.total.ps_blob_lookups,
            (unsigned long long)g_ld_profile.total.ps_blob_hits,
            (unsigned long long)g_ld_profile.total.ps_blob_misses,
            (unsigned long long)g_ld_profile.total.ps_blob_inserts,
            (unsigned long long)g_ld_profile.total.ps_blob_full_rejects,
            (unsigned long long)g_ld_profile.total.ps_compile_calls,
            ld_profile_ticks_ms(g_ld_profile.total.ps_blob_lookup_qpc),
            ld_profile_ticks_ms(g_ld_profile.total.ps_compile_qpc),
            (unsigned long long)
                g_ld_profile.total.ps_post_boundary_distinct,
            (unsigned long long)
                g_ld_profile.total.ps_post_boundary_repeats,
            (unsigned long long)g.ps_blobs.retained_source_bytes,
            (unsigned long long)g.ps_blobs.retained_blob_bytes);
    fprintf(
        stderr,
        "[fp-constant-summary] mode=%s "
        "variants{exact_source=%u constant_specialized=%u canonical=%u "
        "collapsed_constants=%u collapsed_alpha=%u "
        "tracking_overflow=%llu} "
        "cb{allocations=%llu upload_bytes=%llu upload_ms=%.3f "
        "ring_capacity=%u capacity_failures=%llu "
        "flushes=%llu flush_ms=%.3f wait_ms=%.3f}\n",
        ld_fp_constant_mode_name(),
        g_ld_profile.n_ps_exact_source_hashes,
        g_ld_profile.n_ps_constant_specialized_hashes,
        g_ld_profile.n_ps_canonical_hashes,
        g_ld_profile.n_ps_constant_specialized_hashes >=
                g_ld_profile.n_ps_canonical_hashes
            ? g_ld_profile.n_ps_constant_specialized_hashes -
                  g_ld_profile.n_ps_canonical_hashes
            : 0,
        g_ld_profile.n_ps_exact_source_hashes >=
                g_ld_profile.n_ps_constant_specialized_hashes
            ? g_ld_profile.n_ps_exact_source_hashes -
                  g_ld_profile.n_ps_constant_specialized_hashes
            : 0,
        (unsigned long long)
            g_ld_profile.ps_variant_tracking_overflow,
        (unsigned long long)
            g_ld_profile.total.ps_constant_allocations,
        (unsigned long long)
            g_ld_profile.total.ps_constant_upload_bytes,
        ld_profile_ticks_ms(
            g_ld_profile.total.ps_constant_upload_qpc),
        PS_CB_RING_BYTES,
        (unsigned long long)
            g_ld_profile.total.ps_constant_capacity_failures,
        (unsigned long long)g_ld_profile.total.flush_reason[
            LD_FLUSH_PIXEL_CONSTANT_RING],
        ld_profile_ticks_ms(g_ld_profile.total.flush_reason_qpc[
            LD_FLUSH_PIXEL_CONSTANT_RING]),
        ld_profile_ticks_ms(g_ld_profile.total.fence_reason_qpc[
            LD_FLUSH_PIXEL_CONSTANT_RING]));
    fflush(stderr);
#endif
    if (g_ld_shader_disk_ready > 0) {
        fprintf(stderr,
                "[shader-disk-cache-summary] hits{vs=%llu ps=%llu} "
                "misses{vs=%llu ps=%llu} writes{vs=%llu ps=%llu} "
                "rejects=%llu\n",
                (unsigned long long)g_ld_shader_disk_hits[0],
                (unsigned long long)g_ld_shader_disk_hits[1],
                (unsigned long long)g_ld_shader_disk_misses[0],
                (unsigned long long)g_ld_shader_disk_misses[1],
                (unsigned long long)g_ld_shader_disk_writes[0],
                (unsigned long long)g_ld_shader_disk_writes[1],
                (unsigned long long)g_ld_shader_disk_rejects);
    }
    ld_ready_end();
    ld_async_ps_drain();
    for (u32 i = 0; i < g.n_psos; i++) if (g.psos[i].pso) g.psos[i].pso->lpVtbl->Release(g.psos[i].pso);
    shader_blob_cache_release(&g.vs_blobs);
    shader_blob_cache_release(&g.ps_blobs);
    for (u32 i = 0; i < g.n_textures; i++) if (g.textures[i].tex) g.textures[i].tex->lpVtbl->Release(g.textures[i].tex);
    for (u32 i = 0; i < g.n_vtex; i++) if (g.vtex[i].tex) g.vtex[i].tex->lpVtbl->Release(g.vtex[i].tex);
    for (u32 i = 0; i < g.n_surfaces; i++) if (g.surfaces[i].tex) g.surfaces[i].tex->lpVtbl->Release(g.surfaces[i].tex);
    for (u32 i = 0; i < g.n_zdepths; i++) {
        if (g.zdepths[i].tex)
            g.zdepths[i].tex->lpVtbl->Release(g.zdepths[i].tex);
        if (g.zdepths[i].snapshot)
            g.zdepths[i].snapshot->lpVtbl->Release(
                g.zdepths[i].snapshot);
    }
    if (g.movie_upload) g.movie_upload->lpVtbl->Release(g.movie_upload);
    if (g.movie_overlay_readback) g.movie_overlay_readback->lpVtbl->Release(g.movie_overlay_readback);
    if (g.movie_overlay_rgba) free(g.movie_overlay_rgba);
    if (g.movie_overlay_mask) free(g.movie_overlay_mask);
    if (g.white_tex) g.white_tex->lpVtbl->Release(g.white_tex);
    if (g.depth) g.depth->lpVtbl->Release(g.depth);
    if (g.ps_cb) g.ps_cb->lpVtbl->Release(g.ps_cb);
    if (g.depth_snapshot_pso)
        g.depth_snapshot_pso->lpVtbl->Release(g.depth_snapshot_pso);
    for (u32 i = 0; i < 4; i++)
        if (g.downsample_pso[i]) g.downsample_pso[i]->lpVtbl->Release(g.downsample_pso[i]);
    if (g.downsample_rootsig)
        g.downsample_rootsig->lpVtbl->Release(g.downsample_rootsig);
    if (g.depth_snapshot_rootsig)
        g.depth_snapshot_rootsig->lpVtbl->Release(
            g.depth_snapshot_rootsig);
    if (g.rootsig_x) g.rootsig_x->lpVtbl->Release(g.rootsig_x);
    if (g.swap) g.swap->lpVtbl->Release(g.swap);
    if (g_ld_info_queue) {
        g_ld_info_queue->lpVtbl->Release(g_ld_info_queue);
        g_ld_info_queue = NULL;
    }
#if defined(YZ_PERF_PROFILE)
    if (g_ld_profile.adapter) {
        g_ld_profile.adapter->lpVtbl->Release(g_ld_profile.adapter);
        g_ld_profile.adapter = NULL;
    }
#endif
    if (s_guest_rb) { s_guest_rb->lpVtbl->Release(s_guest_rb); s_guest_rb = NULL; s_guest_rb_bytes = 0; }
    if (s_ld_set[1].upload) ld_set_drop(&s_ld_set[s_ld_set_now ^ 1u]);      /* the other one is in g */
    memset(s_ld_set, 0, sizeof s_ld_set); s_ld_set_now = 0;
    for (u32 k = 0; k < LD_SUBMIT_ALLOCATORS; k++) {
        /* g.alloc is one of them (or none, if no early submit ever ran) */
        if (s_submit_alloc[k] && s_submit_alloc[k] != g.alloc)
            s_submit_alloc[k]->lpVtbl->Release(s_submit_alloc[k]);
        s_submit_alloc[k] = NULL; s_submit_fence[k] = 0;
    }
    s_submit_current = 0;
    for (u32 k = 0; k < LD_GUEST_SRCS; k++)
        if (s_guest_src[k].pend_buf) s_guest_src[k].pend_buf->lpVtbl->Release(s_guest_src[k].pend_buf);
    memset(s_guest_src, 0, sizeof(s_guest_src));
    if (g.list1) g.list1->lpVtbl->Release(g.list1);
    if (g.dev2) g.dev2->lpVtbl->Release(g.dev2);
    if (g.dev) g.dev->lpVtbl->Release(g.dev);
    memset(&g, 0, sizeof(g));
    if (dc.verts) { free(dc.verts); dc.verts = NULL; dc.cap_verts = 0; }
    if (dc.refs) { free(dc.refs); dc.refs = NULL; dc.cap_refs = 0; }
    if (dc.compact_verts) {
        free(dc.compact_verts);
        dc.compact_verts = NULL;
        dc.compact_capacity = 0;
    }
    if (dc.cuts) { free(dc.cuts); dc.cuts = NULL; dc.cap_cuts = 0; }
}

#endif /* _WIN32 */
