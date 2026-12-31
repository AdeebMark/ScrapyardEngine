/*
 * ps3recomp - Track B live NV4097 draw path (LAYER 2 -> live backend)
 *
 * The offline capture-replay harness (libs/video/tests/replay_main.c) proved a
 * full NV4097 -> D3D12 draw pipeline: the rsx_dispatch register-file model
 * feeds an NV40 VP/FP -> HLSL decompiler and a PSO/sampler/texture engine that
 * renders real geometry into a color surface. This module lifts that engine out
 * of the harness so the LIVE FIFO consumer (yakuza/import_overrides.cpp
 * yz_rsx_method) can drive it with the game's own method stream, rendering into
 * a D3D12 present surface.
 *
 * Data flow (live):
 *   game (t1) writes NV methods to the FIFO ring
 *     -> yz_rsx_method(method, arg)                         [existing hook]
 *        -> rsx_live_draw_method(method, arg)               [this module]
 *           -> rsx_dispatch_method(...)  (register file + BEGIN/END/DRAW/FLIP)
 *              -> sink callbacks -> D3D12 PSO + draw into the flip surface
 *   flip method (0xE944) -> rsx_live_draw_present(buffer_id) -> Present()
 *
 * The whole path is gated by the RSX_DRAW env flag (see docs/FLAGS.md): when
 * unset/"0" the live draw engine is inert and the runtime keeps its existing
 * (null / clear-color) present, so this is a pure add-on with a kill switch.
 *
 * Clean-room: method numbers/semantics from envytools rnndb + Mesa nv30 +
 * psdevwiki; RPCS3 consulted only as a read-only fact oracle. No GPL code.
 *
 * Windows/D3D12 only; a no-op stub compiles elsewhere.
 */

#ifndef PS3RECOMP_RSX_LIVE_DRAW_H
#define PS3RECOMP_RSX_LIVE_DRAW_H

#include "ps3emu/ps3types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Guest-memory resolver: given an RSX location (0 = RSX local VRAM,
 * 1 = main/IO memory) and a byte offset, return a host pointer to at least
 * `min_bytes` of readable guest memory, or NULL if the region is invalid.
 * The runtime supplies this (it owns the vm_base map + the gcm local carve).
 * The replay harness supplies its own arena-backed version. */
typedef const u8* (*rsx_live_guest_ptr_fn)(void* user, u32 location, u32 offset,
                                           u32 min_bytes);

/* Whether the live draw path is enabled this run (reads RSX_DRAW once).
 * Cheap; safe to call from the hot method hook. */
int  rsx_live_draw_enabled(void);

/* Bring up the D3D12 device + swap chain bound to an existing HWND (the
 * runtime already opens the present window). Returns 0 on success. Safe to
 * call when disabled (returns 0 and stays inert). `hwnd` is an HWND cast to
 * void* to keep this header windows.h-free. */
int  rsx_live_draw_init(void* hwnd, u32 width, u32 height,
                        rsx_live_guest_ptr_fn guest_ptr, void* guest_user);

/* Seed the dispatcher's register file / transform program from a captured or
 * live initial context (optional; the live path can also just stream). */
void rsx_live_draw_seed_registers(const u32* regs, u32 count);
void rsx_live_draw_seed_transform_program(const u32* words, u32 count);
void rsx_live_draw_seed_transform_constants(const u32* words, u32 count);

/* Register a scanout buffer from sys_rsx_context_attribute(0x104). A flip's
 * argument indexes this table; it is not necessarily the current render
 * target when the frame is submitted. */
void rsx_live_draw_set_display_buffer(u32 buffer_id, u32 location, u32 offset,
                                      u32 pitch, u32 width, u32 height);

/* Feed one NV method write. No-op when disabled or uninitialized. */
void rsx_live_draw_method(u32 method, u32 arg);
int  rsx_live_draw_upload_run(u32 method, const u8* src, u32 count);
/* The same for any run of the 3D engine's methods; step 4, or 0 (non-incrementing). */
int  rsx_live_draw_run(u32 method, u32 step, const u8* src, u32 count);

/* Publish the FIFO bounds associated with the next flip method.  The live
 * consumer calls this only for driver-queue methods; ordinary method traffic
 * pays no extra synchronization cost. */
void rsx_live_draw_set_fifo_position(u32 get, u32 put);

/* Record an NV308A inline-to-memory write that overlaps a registered color
 * surface.  Guest memory changes are deliberately tracked separately from
 * actual D3D render-target mutations. */
void rsx_live_draw_note_inline_transfer(u32 dma, u32 offset, u32 value);
/* 1:1 NV3089 blit whose source is a live GPU surface: copy it on the GPU.
 * Addresses are location-relative byte offsets of the rect's top-left.
 * Returns 1 when handled (the guest-memory copy still runs regardless). */
int  rsx_live_draw_blit(u32 src_loc, u32 src_abs, u32 src_pitch,
                        u32 dst_loc, u32 dst_abs, u32 dst_pitch, u32 w, u32 h);
/* NV3089 copies with one end in main memory (LD_NV3089_GUEST, default on),
 * called around the guest-memory copy. Rectangles are in 32-bit transfer
 * pixels; `offset` is the location-relative byte of the top-left one.
 * guest_read, before the copy: a local source that is a live colour surface
 * or a written zeta is read back into guest memory in the guest's layout.
 * `dst_location` is where the copy goes; only local -> main does anything.
 * guest_wrote, after the copy: a local destination that is a live surface is
 * uploaded from guest memory. `src_location` is where the copy came from;
 * only main -> local does anything. */
void rsx_live_draw_guest_read(u32 location, u32 offset, u32 pitch, u32 w, u32 h,
                              u32 dst_location);
void rsx_live_draw_guest_wrote(u32 location, u32 offset, u32 pitch, u32 w, u32 h,
                               u32 src_location);
/* Scaled NV3089 blit from a live surface onto a display buffer's origin: the
 * flip presents that surface when the buffer has none of its own. */
void rsx_live_draw_note_resolve(u32 src_loc, u32 src_abs, u32 dst_loc, u32 dst_abs);
/* Scaled NV3089 resolve from a live surface into a display buffer, copied on
 * the GPU (1:1 in host pixels). Returns 1 when copied. */
int rsx_live_draw_resolve_blit(u32 src_loc, u32 src_abs, u32 src_pitch, u32 ds, u32 dt,
                               u32 dst_loc, u32 dst_abs, u32 dst_pitch,
                               u32 out_x, u32 out_y, u32 out_w, u32 out_h);

/* Block until the GPU finishes all queued draws (RSX SET_REFERENCE / sync
 * fence). Mirrors RPCS3 nv406e::set_reference's sync() so REF advances only
 * after the GPU has really caught up. */
void rsx_live_draw_flush(void);

/* Wait until no helper thread reads guest memory for a draw any more. Call
 * before anything that lets the title reuse that memory (a label release, a
 * reference, a report, a flip) or writes to it. FIFO thread only. */
void rsx_live_draw_guest_sync(void);
/* The count of visible pixels starts anew / its number belongs into report `index` (rsx_zpass.h; 0 = nobody counts). */
void rsx_live_draw_zpass_clear(void);
int  rsx_live_draw_zpass_report(u32 index);
/* RSX thread, between drain passes that have nothing to do. */
void rsx_live_draw_idle(void);
/* The scene's hand-over to main memory on helper threads (LD_HANDOVER=1), see
 * rsx_live_draw.c. All three on the RSX thread. */
int  rsx_live_draw_handover_copy(u32 offset, u32 pitch, u32 w, u32 h, u32 dst_ea, u32 dst_pitch);
int  rsx_live_draw_handover_then(void (*fn)(u32), u32 arg);
void rsx_live_draw_handover_join(u32 ea, u32 bytes);
/* fn(ctx, begin, end) over [0, n), in pieces of `grain` on the helper threads
 * and this one; done when it returns. FIFO thread only. */
void rsx_live_draw_parallel(void (*fn)(void*, u32, u32), void* ctx, u32 n, u32 grain);

/* Present the given display buffer id (called from the flip path). */
void rsx_live_draw_present(u32 buffer_id);
/* Present interval chosen by the host (1 = vsync, 0 = immediate), used unless
 * LD_PRESENT_INTERVAL is set. Call before the first present. */
void rsx_live_draw_set_present_interval(int interval);
/* The rate the title holds by itself (30, 60), for low latency (rsx_reflex.h). */
void rsx_live_draw_title_fps(double fps);
/* Low latency: the title starts a frame (before it reads the controllers) / hands one over. */
void rsx_reflex_frame_begin(void);
void rsx_reflex_input(void);   /* the controllers are read: calls it once a frame */
void rsx_reflex_flip_request(u32 buffer);
/* The performance display, drawn by the host (rsx_overlay.h). */
/* The replay (rsx_tape.h): finished frames as NV12 for the host, and a film of the host's over the window. */
typedef int  (*rsx_tape_want_fn)(u32 out_w, u32 out_h, u32* w, u32* h, long long* stamp);      /* 1: keep this frame, w a multiple of 16, h even */
typedef void (*rsx_tape_got_fn)(int slot, const u8* nv12, u32 w, u32 h, long long stamp);      /* rows of w bytes; give the slot back */
void rsx_live_draw_tape(rsx_tape_want_fn want, rsx_tape_got_fn got);
void rsx_live_draw_tape_free(int slot);
int  rsx_live_draw_screen_set(const u8* nv12, u32 w, u32 h, u32 pitch);
int  rsx_live_draw_panel_set(const u8* rgba, u32 w, u32 h);
void rsx_live_draw_screen_on(int film, int panel);      /* panel 2: at the top instead of the bottom */
int  rsx_live_draw_overlay_level(void);
int  rsx_live_draw_overlay_set(const void* rgba, u32 w, u32 h, int corner);
u32  rsx_live_draw_frame_times(float* out, u32 most);
int  rsx_live_draw_video_memory(u64* used);
u32  rsx_live_draw_frame_count(void);              /* frames shown since the start */
double rsx_live_draw_fps_limit(void);             /* the chosen frame limit, 0 = none */
u64  rsx_live_draw_card(void);                     /* LUID of the card that draws, 0 = none yet */
void rsx_live_draw_output_size(u32* w, u32* h);
/* Flip snapshots: the FIFO walker records a copy of the flipped display
 * buffer at each flip (no wait); the host presents the newest one. See
 * cellGcm_set_present_snapshot. present_snapshot returns 1 when it presented. */
void rsx_live_draw_flip_snapshot(u32 buffer_id);
int  rsx_live_draw_present_snapshot(void);
/* FSR 1 when the output is larger than the picture (RSX_FSR, F9). Windows only. */
int  rsx_live_draw_fsr_enabled(void);
void rsx_live_draw_set_fsr(int on);
/* MLAA on the GPU for a picture the title uploads, while the guest byte at
 * flag_ea (its switch for its own SPU pass) is 0. 0 = never. */
void rsx_live_draw_set_mlaa(u32 flag_ea);

/* The title's post-processing as shaders on the picture it uploads, instead of
 * its SPU jobs (rsx_live_postfx.h). begin: takes the particle layers; 0 = not now, run
 * the jobs (the first call makes the shaders). submit: this frame's parameters, before the title
 * releases the RSX to upload the picture at ea_picture; they stay in use until
 * the next submit (NULL = leave pictures alone). Split screen: two views, one above the other in
 * a picture 1024 wide, each with its own constants and its own upload. brightness: 1 and 64 means of log2(1 + luminance), 4 across
 * and 16 down, when new ones have come back from the card. */
typedef struct {
    u32 ea_picture, flare_on;                                             /* flare_on: bit v = in view v */
    float ao[2][48], motion[2][48], mix[2][48], flare[48], fin[2][48];    /* the shaders' constants, by view; 44-47 are set by the renderer */
    u8 dirs[4096], mats[2][8192], table[4096];          /* dirs, mats: 32-bit words, this PC's byte order */
} rsx_postfx_params;
int  rsx_live_draw_postfx_begin(u32 width, u32 views);   /* 1280, 1 or 1024, 2; 704 rows in all */
void rsx_live_draw_postfx_layers(u32 ea_light1, u32 ea_light2, u32 ea_depth, u32 ea_particles);
void rsx_live_draw_postfx_submit(const rsx_postfx_params* p);
int  rsx_live_draw_postfx_brightness(float out[64]);
/* Main-memory address the next rsx_live_draw_guest_wrote comes from. */
void rsx_live_draw_guest_wrote_src(u32 ea);

/* Movie playback: while on, the guest method stream is ignored so a host-decoded
 * movie can own the window without the guest's draws racing g.list. */
void rsx_live_draw_set_movie_mode(int on);

/* Present a host-decoded RGBA8 frame (w*h*4, row pitch w*4) straight to the
 * swap-chain backbuffer. Call from one thread with movie mode on. */
void rsx_live_draw_present_rgba(const uint8_t* rgba, u32 w, u32 h);

/* Count of REAL game frames the live-draw engine has presented (the game's own
 * 0xE944 flips carrying accumulated draws) -- distinct from the null backend's
 * per-vblank "flips" present count, which keeps ticking even when t1 has stalled
 * and stopped producing. Cheap; safe to poll from the title path. */
u32  rsx_live_draw_get_frames(void);

/* Profile-only access to the host thread that consumes the live FIFO and
 * presents game frames. Returns NULL outside the instrumented sampler build.
 * The opaque handle keeps windows.h out of this public header. */
void* rsx_live_draw_get_present_thread_handle(void);

/* Draws in the last completed frame (title-bar telemetry). */
u32  rsx_live_draw_get_last_draws(void);

/* Informational rolling presented FPS for the window title. The benchmark
 * recomputes its selected interval from the preserved raw QPC samples. */
double rsx_live_draw_get_present_fps(void);

/* End-only persistence hook used by the window-close path. Safe to call more
 * than once; it writes the fixed QPC ring at most once per renderer run. */
void rsx_live_draw_dump_present_samples(void);

/* Bounded live AUTH diagnostic. The null-backend window starts it from a
 * private WM_APP message immediately before New Game is confirmed. */
#define RSX_LIVE_DRAW_WM_A010_PROBE (0x8000u + 0x2A0u)
void rsx_live_draw_a010_probe_begin(void);

/* Supply/clear a010's reconstructed view-projection matrix. The live backend
 * uses it only when a draw's c108..c111 rows are NaNs, preserving finite
 * constant uploads and all rendering outside the scoped AUTH repair. */
void rsx_live_draw_set_a010_camera_matrix(const float* matrix16);
int  rsx_live_draw_a010_probe_active(void);
/* Becomes true after the first real orphanage character mesh has reached the
 * live draw sink. AUTH playback uses this to avoid outrunning asynchronous
 * model submission while the scene is still visually empty. */
int  rsx_live_draw_a010_world_ready(void);

/* Offline differential-test hook.  Dumps one tracked render surface without
 * changing its state/lifetime contract.  The production title never calls
 * this; capture replay uses it to compare the live backend against the
 * independent replay renderer at the same guest surface boundary. */
int  rsx_live_draw_debug_dump_surface(u32 location, u32 offset,
                                      const char* path);

/* Make every shader and pipeline of a list without a window and without the title (rsx_prepare.h).
 * programs: the title's shader programs, sorted by vertex (0 first), then hash: vertex programs in host
 * words with rsx_fp_hash_words, fragment programs as they lie in the file with rsx_fp_structural_hash.
 * list: "SPL1" (rsx_recipes.h). say: progress, from the calling thread. 0 = done.
 * only_check: is it done for this list, card, driver and program? 0 yes, 1 not any more, 2 never. < 0 = no card or no folder. */
typedef struct { u64 hash; const u8* code; u32 size; int vertex; } rsx_prepare_program;
int  rsx_live_draw_prepare(const rsx_prepare_program* programs, u32 n_programs, const void* list, u32 list_size, int only_check,
                           void (*say)(void* u, const char* phase, u32 done, u32 all), void* u);

/* Release all D3D12 resources. */
void rsx_live_draw_shutdown(void);

#ifdef __cplusplus
}
#endif
#endif /* PS3RECOMP_RSX_LIVE_DRAW_H */
