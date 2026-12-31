/*
 * ps3recomp - integrated PPU boot harness (first-boot attempt).
 *
 * Links the whole PPU runtime half into one executable and starts executing
 * the recompiled game's entry point:
 *
 *   lifted code (ppu_recomp.c) + loader (ppu_loader.cpp) + HLE bridge
 *   (ppu_hle.cpp + generated NID table) + HLE libs (cellGcmSys, rsx_commands)
 *
 * It loads the real EBOOT image, registers the lifted functions and the HLE
 * NID handlers, then dispatches the entry. Execution runs real game boot
 * code until it reaches a function outside the lifted subset (logged by the
 * unlifted stub), an unimplemented firmware import (logged by ps3_hle_call),
 * or an lv2 syscall (logged by lv2_syscall) -- telling us exactly what to
 * implement next.
 *
 * This proves the integration builds + runs; a full-image build additionally
 * needs the lifter to split output into multiple TUs (88 MB single-file
 * otherwise).
 */
#include "renderer.h"
#include "ppu_recomp.h"
#include "region.h"
#include <thread>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

extern "C" {
uint32_t ppu_load_elf(const char* path);
void     ppu_recomp_register(void);
void     ppu_hle_init(void);
void     ppu_sysprx_register(void);
void     ppu_fs_register(void);
void     tm_hle_register_extra(void);   /* src/hle_extra.cpp */
void     tm_init_title_metadata(void);  /* src/hle_extra.cpp */
void     tm_fbdump_tick(void);          /* src/hle_extra.cpp */
void     tm_ef_kick_tick(void);         /* src/hle_extra.cpp */
void     tm_loaddone_tick(void);        /* src/hle_extra.cpp */
void     tm_netskip_tick(void);         /* src/hle_extra.cpp */
void     tm_overscan_tick(void);        /* src/hle_extra.cpp */
void     tm_key_prompts_init(void);     /* src/key_prompts.cpp */
void     tm_fifowatch_tick(void);       /* src/hle_extra.cpp */
void     tm_memdump_tick(void);         /* src/hle_extra.cpp */
int      ppu_run(uint32_t entry_opd, uint32_t stack_top);
extern const char* ppu_vfs_root;   /* host dir that PS3 mount points map into */
/* Optional hook: load real system PRX modules (libsre = cellSpurs/cellSync) into
 * guest RAM and register their exports. Weak default is a no-op; a title that
 * links a lifted PRX defines a strong version. Called after the lifted function
 * table is registered and vm_base is live, before the game runs. */
void     ps3_load_prx_modules(void) __attribute__((weak));
void     ps3_load_prx_modules(void) {}
}

#include <string.h>
#include <stdlib.h>
#include <signal.h>

#ifdef _WIN32
#include <io.h>
#include <windows.h>
/* Last-chance crash reporter: vm_base accesses are bounds-guarded, so a real
 * access violation means a HOST pointer deref (e.g. a bad function pointer or a
 * runtime-struct walk). Print the faulting address and the RIP as a module
 * offset (RVA) so it can be symbolized with llvm-symbolizer against the PDB. */
extern "C" uint32_t    g_last_hle_nid;    /* ppu_hle.cpp breadcrumb */
extern "C" const char* g_last_hle_name;

extern "C" __declspec(thread) ppu_context* g_active_ctx;
static LONG WINAPI tm_crash_filter(EXCEPTION_POINTERS* ep)
{
    EXCEPTION_RECORD* er = ep->ExceptionRecord;
    fprintf(stderr, "\n[CRASH] code=0x%08lX rip=%p\n",
            (unsigned long)er->ExceptionCode, er->ExceptionAddress);
    fprintf(stderr, "[CRASH] last HLE NID 0x%08X (%s)\n",
            g_last_hle_nid, g_last_hle_name ? g_last_hle_name : "");
    if (er->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && er->NumberParameters >= 2)
        fprintf(stderr, "[CRASH] %s fault address 0x%llX\n",
                er->ExceptionInformation[0] ? "write" : "read",
                (unsigned long long)er->ExceptionInformation[1]);
    if (g_active_ctx) fprintf(stderr, "[CRASH] guest ctr=0x%08X lr=0x%08X r3=0x%08X\n",
          (uint32_t)g_active_ctx->ctr, (uint32_t)g_active_ctx->lr, (uint32_t)g_active_ctx->gpr[3]);
    HMODULE mod = NULL;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                       GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)er->ExceptionAddress, &mod);
    fprintf(stderr, "[CRASH] module=%p rva=0x%llX  (llvm-symbolizer --obj=twistedmetal.exe 0x%llX)\n",
            (void*)mod, (unsigned long long)((char*)er->ExceptionAddress - (char*)mod),
            (unsigned long long)((char*)er->ExceptionAddress - (char*)mod));
    /* Host call stack (RVAs) so the lifted caller can be symbolized. */
    void* frames[24];
    USHORT n = RtlCaptureStackBackTrace(0, 24, frames, NULL);
    for (USHORT i = 0; i < n; i++) {
        HMODULE m = NULL;
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                           GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)frames[i], &m);
        if (m == mod)
            fprintf(stderr, "[CRASH]   #%-2u rva=0x%llX\n", i,
                    (unsigned long long)((char*)frames[i] - (char*)m));
    }
    fflush(stderr);
    return EXCEPTION_EXECUTE_HANDLER;
}
#endif

#ifdef _WIN32
/* abort()/exit(3) reporter: the recompiled CRT (or a failed invariant) can call
 * abort() — Windows turns that into exit code 3 with no message. Capture a host
 * backtrace (RVAs) + the last HLE NID so the aborting caller can be symbolized. */
static void tm_abort_handler(int)
{
    fprintf(stderr, "\n[ABORT] SIGABRT raised; last HLE NID 0x%08X (%s)\n",
            g_last_hle_nid, g_last_hle_name ? g_last_hle_name : "");
    void* frames[32];
    USHORT n = RtlCaptureStackBackTrace(0, 32, frames, NULL);
    HMODULE self = NULL;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                       GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)&tm_abort_handler, &self);
    for (USHORT i = 0; i < n; i++) {
        HMODULE m = NULL;
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                           GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)frames[i], &m);
        if (m == self)
            fprintf(stderr, "[ABORT]   #%-2u rva=0x%llX\n", i,
                    (unsigned long long)((char*)frames[i] - (char*)m));
    }
    fflush(stderr);
    _exit(3);
}
#endif

/* Derive the VFS root (the dir containing PS3_GAME) from the EBOOT path
 * <root>/PS3_GAME/USRDIR/EBOOT.elf  -> <root>. $PS3_VFS_ROOT overrides. */
static char s_vfs_root[1024];
static void derive_vfs_root(const char* eboot)
{
    const char* env = getenv("PS3_VFS_ROOT");
    if (env && *env) { ppu_vfs_root = env; return; }
    strncpy(s_vfs_root, eboot, sizeof s_vfs_root - 1);
    for (char* p = s_vfs_root; *p; p++) if (*p == '\\') *p = '/';
    /* strip three trailing components: EBOOT.elf / USRDIR / PS3_GAME */
    for (int i = 0; i < 3; i++) { char* s = strrchr(s_vfs_root, '/'); if (s) *s = 0; }
    if (!s_vfs_root[0]) strcpy(s_vfs_root, ".");
    ppu_vfs_root = s_vfs_root;
}

#ifdef _WIN32
static char s_cache_open[1200];      /* there while a copy of the game uses the cache: when this PC was started */
static void tm_cache_closed(void) { if (s_cache_open[0]) DeleteFileA(s_cache_open); }
/* The title keeps blocks of its archives in a 2 GB file of its own on /dev_hdd1 (cache.dat, cache.idx). Two copies
 * of the game on one PC wrote into the same one: each then read the other's blocks, could not unpack them and
 * waited for them for ever. The first copy keeps <root>/cache, every further one gets <root>/cache_copy_<n>.
 * A block that cannot be unpacked leaves a mark, and the next start makes the file anew. Not every damaged block is packed: after the PC
 * had stopped in the middle of a match a map came without its scene, black, at every start and without a word (2026-12-27). So the cache is
 * made anew as well when the PC has been started again since a copy that never came to its end. */
static char s_cache_mark[1200];
extern "C" void tm_cache_damaged(void)
{
    FILE* f = s_cache_mark[0] ? fopen(s_cache_mark, "w") : nullptr;
    if (!f) return;
    fclose(f);
    fprintf(stderr, "[cache] a block is damaged: the file cache is made anew at the next start\n");
}
static void tm_cache_init(void)
{
    char root[1100]; const char* set = getenv("PS3_HDD1_ROOT");
    if (set && *set) snprintf(root, sizeof root, "%s", set);
    else {
        int n = 1;
        for (; n < 9; n++) {          /* held until the process ends */
            char name[64]; snprintf(name, sizeof name, "Local\\ScrapyardEngine.Cache.%d", n);
            const HANDLE m = CreateMutexA(NULL, TRUE, name);
            if (m && GetLastError() != ERROR_ALREADY_EXISTS) break;
            if (m) CloseHandle(m);
        }
        if (n == 1) snprintf(root, sizeof root, "%s", ppu_vfs_root);
        else {
            snprintf(root, sizeof root, "%s/cache_copy_%d", ppu_vfs_root, n);
            CreateDirectoryA(root, NULL);
            _putenv_s("PS3_HDD1_ROOT", root);
            fprintf(stderr, "[cache] copy %d of the game on this PC: its own file cache in %s\n", n, root);
        }
    }
    char dir[1150]; snprintf(dir, sizeof dir, "%s/cache", root); CreateDirectoryA(dir, NULL);
    snprintf(s_cache_mark, sizeof s_cache_mark, "%s/damaged.txt", dir);
    snprintf(s_cache_open, sizeof s_cache_open, "%s/open.txt", dir);
    FILETIME ft; GetSystemTimeAsFileTime(&ft);
    const long long begun = (long long)(((unsigned long long)ft.dwHighDateTime << 32 | ft.dwLowDateTime) / 10000000ull) - (long long)(GetTickCount64() / 1000);
    long long was = 0; bool cut = false;
    if (FILE* f = fopen(s_cache_open, "r")) { cut = fscanf(f, "%lld", &was) != 1 || llabs(was - begun) > 120; fclose(f); }      /* an empty one is damaged itself */
    const bool damaged = cut || GetFileAttributesA(s_cache_mark) != INVALID_FILE_ATTRIBUTES;
    const auto open = [&] { if (FILE* f = fopen(s_cache_open, "w")) { fprintf(f, "%lld\n", begun); fflush(f); FlushFileBuffers((HANDLE)_get_osfhandle(_fileno(f))); fclose(f); } atexit(tm_cache_closed); };
    if (!damaged) { open(); return; }
    bool gone = true;
    static const char* const files[] = {"cache.idx", "cache.dat"};
    for (const char* f : files) {
        char p[1250]; snprintf(p, sizeof p, "%s/TMX_FILECACHE/FIOSCACHE/%s", dir, f);
        if (!DeleteFileA(p) && GetLastError() != ERROR_FILE_NOT_FOUND && GetLastError() != ERROR_PATH_NOT_FOUND) gone = false;
    }
    if (gone) { DeleteFileA(s_cache_mark); open(); }
    fprintf(stderr, "[cache] the file cache %s: %s\n", cut ? "was in use when this PC stopped" : "was damaged", gone ? "made anew" : "could not be deleted");
}
#endif

/* Host-provided symbols the runtime + HLE libs need. */
extern "C" uint8_t* vm_base = nullptr;
extern "C" { extern const uint8_t* volatile g_spu_static_lo; extern const uint8_t* volatile g_spu_static_hi; }   /* spu_workload.c */
extern "C" uint32_t ppu_vm_size;   /* defined in ppu_loader.cpp (OOB guard) */
extern "C" void lv2_init_syscalls(void);   /* runtime/syscalls/lv2_register.c */

/* Guest-callback dispatch + RSX vblank/flip driver.
 *
 * g_ps3_guest_caller (defined NULL by libs/system/cellSysutil.c) is the hook the
 * HLE runtime uses to call back into recompiled code -- cellSysutil events and
 * the GCM vblank/flip handlers. ppu_guest_call (ppu_loader.cpp) does the OPD ->
 * dispatch. On real hardware the RSX fires a vblank interrupt ~60x/s that drives
 * the game's frame loop; with no RSX we synthesize it from a host timer thread
 * calling cellGcmTickVBlank()/TickFlip(), which invoke the registered handlers.
 * Without this the game inits, registers its handlers, and then waits forever
 * for a vblank that never comes. */
/* ps3_guest_caller_fn and g_ps3_guest_caller (libs/system/cellSysutil.c) come
 * from the runtime's header, where a guest callback takes 8 arguments. Declared
 * here by hand with 4, they left arguments 5 to 8 indeterminate. */
#include "ps3emu/guest_call.h"
extern "C" uint64_t ppu_guest_call(uint32_t, uint64_t, uint64_t, uint64_t, uint64_t,
                                   uint64_t, uint64_t, uint64_t, uint64_t);
extern "C" void cellGcmTickVBlank(void);
extern "C" void cellGcmTickFlip(void);
extern "C" void tm_replay_quit(void);              /* replay.cpp: the film is finished first */
extern "C" void ps3_host_quit(const char* why);   /* cellSysutil.c */
extern "C" unsigned rsx_live_draw_get_frames(void);  /* rsx_live_draw.c */
extern "C" void cellGcm_poke_vblank_handler(void);   /* cellGcmSys.c */
extern "C" void cellGcm_set_flip_period(unsigned long long ns);
#include "rate_fix.h"
#include "../launcher/version.h"   /* SCRAPYARD_SERVER */
extern "C" uint64_t ppu_timebase_now(void);          /* sys_timer.c */
/* Mark a vblank+flip tick pending WITHOUT running guest code -- the handlers are
 * delivered on the main guest thread (ppu_gcm_pump at HLE boundaries), serialized
 * with guest execution so the ticker thread never races it. */
extern "C" void cellGcm_request_tick(void);
extern "C" void cellGcm_rsx_process_fifo(void);   /* cellGcmSys.c: drain get->put */
extern "C" int  cellGcm_take_flip_pending_synced(void);
/* GCM_PRESENT_EACH_FLIP (default 1): the walker stops at every flip in the
 * FIFO and the loops below present it, instead of presenting only when the
 * FIFO happens to be drained to put (3-5 scenes drawn per one shown).
 * 0 = the old gate. cellGcmSys.c, cellGcm_set_present_each_flip. */
extern "C" void cellGcm_set_present_each_flip(int on);
extern "C" int  cellGcm_take_flip_pending_each(void);
/* GCM_PRESENT_SNAPSHOT (default 1; 0 = present only when the FIFO is drained
 * to put): the walker is left alone; at each flip the renderer records a copy
 * of the flipped buffer and the loop below presents the newest copy. Without
 * it every flip the title had already queued commands behind was never shown:
 * in heavy fights 30 frames a second were finished and 20-24 presented. It
 * needs GCM_SEMA_ACQUIRE=1; without that wait half of the flips are buffers
 * the title's composite has not reached yet (run87).
 * GCM_PRESENT_EACH_FLIP also defaults to 0: stopping the walker at each flip
 * showed every frame but broke the composite (run83/86). */
extern "C" void cellGcm_set_present_snapshot(int on);
extern "C" int  rsx_live_draw_present_snapshot(void);
static int s_tm_present_snapshot;
static void tm_present_each_flip_init(void)
{
    const char* e = getenv("GCM_PRESENT_EACH_FLIP");
    const int each = e ? atoi(e) != 0 : 0;
    const char* sn = getenv("GCM_PRESENT_SNAPSHOT");
    const char* sema = getenv("GCM_SEMA_ACQUIRE");
    s_tm_present_snapshot = !each && (sn ? atoi(sn) != 0 : sema && atoi(sema) == 1);
    cellGcm_set_present_each_flip(each);
    cellGcm_set_present_snapshot(s_tm_present_snapshot);
}
extern "C" uint32_t cellGcm_flip_request_count(void);

static void harness_guest_caller(uint32_t opd, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                 uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{ ppu_guest_call(opd, a0, a1, a2, a3, a4, a5, a6, a7); }

/* Frames presented at a guest flip. ps3recomp's smoke title reads this counter
 * for its verdict; otherwise it says whether the game loop is advancing. */
#include <atomic>
static std::atomic<unsigned> g_frames_presented{0};
extern "C" unsigned ppu_boot_frames_presented(void) { return g_frames_presented.load(); }
static void tm_count_presented_frame(void) { g_frames_presented.fetch_add(1); }

#ifdef _WIN32
/* RSX present backend (libs/video/rsx_d3d12_backend.c). Driven on the vblank
 * thread so the D3D12 device + window message pump live on one thread. */
extern "C" int  rsx_d3d12_backend_init(uint32_t w, uint32_t h, const char* title);
extern "C" void rsx_d3d12_backend_present(void);
extern "C" int  rsx_d3d12_backend_pump_messages(void);

/* The generic D3D12 backend presents on every tick, so a guest flip is
 * recognised by the flip request counter moving. */
static void tm_note_flips(void)
{
    static uint32_t last = 0;
    const uint32_t fc = cellGcm_flip_request_count();
    if (fc != last) { last = fc; tm_count_presented_frame(); }
}

/* Live NV4097->D3D12 engine (libs/video/rsx_live_draw.c, from caner /
 * canersaka's Yakuza: Dead Souls port). Selected with RSX_LIVE_DRAW=1. It
 * binds a swap chain to a window the null backend opens and then owns
 * presentation, so the generic rsx_d3d12_backend is left out of the picture
 * entirely rather than run alongside it. */
extern "C" int   rsx_live_draw_enabled(void);
extern "C" int   rsx_live_draw_init(void* hwnd, uint32_t w, uint32_t h,
                                    const uint8_t* (*guest_ptr)(void*, uint32_t,
                                                                uint32_t, uint32_t),
                                    void* user);
extern "C" int   rsx_null_backend_init(uint32_t w, uint32_t h, const char* title);
extern "C" int   rsx_null_backend_pump_messages(void);
extern "C" void* rsx_null_backend_get_hwnd(void);
extern "C" void  tm_window_identity(void);                               /* window_icon.cpp */
extern "C" void  tm_set_window_icon(void* hwnd, const char* vfs_root);   /* window_icon.cpp */
extern "C" void  rsx_null_backend_suppress_present(int on);
extern "C" void  cellGcm_backend_state_unused(int on);
extern "C" uint32_t cellGcmResolveLocated(int local, uint32_t offset);
extern "C" uint32_t cellGcmResolveIO(uint32_t offset);
extern "C" uint32_t rsx_live_draw_get_frames(void);
extern "C" uint32_t rsx_live_draw_get_last_draws(void);
extern "C" void     rsx_live_draw_flush(void);
extern "C" void     rsx_live_draw_present(uint32_t buffer_id);
extern "C" int      rsx_live_draw_debug_dump_surface(uint32_t location, uint32_t offset,
                                                    const char* path);
extern "C" void     rsx_live_draw_a010_probe_begin(void);

/* Resolve (location, offset) to host memory for the engine. location 0 is RSX
 * local VRAM, 1 is main/IO memory; the engine promises its callers the whole
 * min_bytes span is readable, so validate the interval, not just its start. */
static const uint8_t* tm_live_guest_ptr(void* user, uint32_t location,
                                        uint32_t offset, uint32_t min_bytes)
{
    (void)user;
    if (!vm_base) return nullptr;
    /* The engine's `location` comes straight from the RSX DMA context selector,
     * so it is authoritative -- use it rather than a heuristic.
     * cellGcmResolveOffset() prefers VRAM for any page the guest ever derived
     * from a local EA, which is right for a title that keeps its data there and
     * wrong here: it was mapping this title's MAIN-memory textures into local
     * memory, where they read as garbage, every decode failed, and the engine
     * fell back to its 1x1 white texture -- which is exactly the flat white the
     * geometry came out in. Ask the IO table for main memory. */
    uint32_t ea;
    if (location == 0) {
        ea = cellGcmResolveLocated(1, offset);          /* RSX local VRAM */
    } else {
        ea = cellGcmResolveIO(offset);                  /* main, via the IO table */
        if (!ea) ea = cellGcmResolveLocated(0, offset); /* unmapped: old behaviour */
    }
    const bool ok = ea && ea != 0xFFFFFFFFu &&
                    (uint64_t)ea + min_bytes <= 0x100000000ull;
    /* TM_LIVE_PTR_DBG=1: the engine falls back to a 1x1 white texture whenever a
     * resolve fails, so a failing callback and a missing texture look identical
     * from the picture. Count both sides. */
    { static int dbg = -1;
      if (dbg < 0) dbg = getenv("TM_LIVE_PTR_DBG") ? 1 : 0;
      if (dbg) {
          static long long okc[2] = {0,0}, failc[2] = {0,0}, n = 0;
          const int li = (location == 0) ? 0 : 1;
          if (ok) okc[li]++; else failc[li]++;
          if ((++n % 100000) == 0)
              fprintf(stderr, "[ptr] local ok=%lld fail=%lld | main ok=%lld fail=%lld"
                              " (last loc=%u off=0x%08X n=%u ea=0x%08X)\n",
                      okc[0], failc[0], okc[1], failc[1],
                      location, offset, min_bytes, ea), fflush(stderr);
      } }
    if (!ok) return nullptr;
    return (const uint8_t*)vm_base + ea;
}

/* The walker waits on cellGcm's kick event instead of a 1 ms Sleep: the title's
 * flush sets it when put moves (hle_extra.cpp, TM_GCM_FLUSH), so an idle walker
 * takes the new put at once. TM_FLUSH_KICK=0 brings the sleep back. */
extern "C" void cellGcm_fifo_kick_wait(unsigned ms);
static int s_flush_kick = -1;
extern "C" int tm_flush_kick_on(void)
{
    if (s_flush_kick < 0) { const char* e = getenv("TM_FLUSH_KICK"); s_flush_kick = e ? atoi(e) != 0 : 1; }
    return s_flush_kick;
}

/* TM_FPS: 30 = the title's own rate, 60 = twice that, both held by the title itself (below). Not set or 0: no
 * limit, every frame starts when the one before is done; any other number: the same, with that limit
 * (RSX_FPS_LIMIT). tm_fps_mode() in src/rate_fix.cpp.
 *
 * Without a limit three things of the title's are taken off: the wait for a vblank (func_00677390 is told an
 * interval of 0, rate_fix.cpp), the flip that ends on the 60 Hz beat (cellGcm_set_flip_period) and the shortest
 * frame its clock knows (here).
 *
 * The frame manager holds the vblank interval of a frame (2 = 30 fps) at +0x254
 * and hands it to the RSX every frame; a level start writes 2 again, so this is
 * called over and over. The clock at 0x4DF010 measures the real length of a
 * frame, but counts it in vblanks as at least 2.0: that floor becomes 0.5, or
 * everything timed in vblanks would run at double speed (0.5 and not 1.0: a frame
 * that makes up for a late one is shorter than a vblank, tm_catchup). */
static bool s_fps60;
static void tm_fps_tick(void)
{
#if defined(TM_TITLE_BCES01400)
    const int fps = tm_fps_mode();
    if (fps == 30) return;
    s_fps60 = fps == 60;
    const uint32_t mgr = vm_read32(0x00F4A2C8u);
    if (mgr < 0x01000000u || mgr >= 0x02000000u || vm_read32(mgr + 0x254u) != 2u) return;
    if (vm_read32(0x004DEFECu) == 0x40000000u) vm_write32(0x004DEFECu, fps ? 0x3F000000u : 0x3C800000u);   /* 0.5; 1/64 */
    vm_write32(mgr + 0x254u, 1u);
    static int said;
    if (!said++) fprintf(stderr, "[tm] %s (TM_FPS=30 = the title's own 30)\n", fps ? "60 fps mode" : "no limit on the frame rate");
#endif
}

/* TM_UNLOCK_ALL=1: every vehicle, special weapon, sidearm and upgrade can be chosen.
 *
 * The title has two switches of its own, both 1 in its data and never written: 0x00F32500
 * (vehicles are locked until earned, func_00182A1C) and 0x00F32501 (the rest, func_00182BE0,
 * func_001827A8). With both 0 it takes everything as earned. The list of what the player really
 * earned is not touched, so nothing of this gets into the save. */
static void tm_unlock_tick(void)
{
#if defined(TM_TITLE_BCES01400)
    static int on = -1;
    if (on < 0) { const char* e = getenv("TM_UNLOCK_ALL"); on = e && *e == '1'; }
    if (!on || vm_read8(0x00F32500u) != 1 || vm_read8(0x00F32501u) != 1) return;
    vm_write8(0x00F32500u, 0); vm_write8(0x00F32501u, 0);
    fprintf(stderr, "[tm] everything unlocked (TM_UNLOCK_ALL)\n");
#endif
}

/* <switch>=ab for a switch in this table: on and off in turn, 3 s each, inside one match
 * (two matches differ by more than what is measured). A [tm-ab] line every 30 s gives the
 * frame times of each half; the first 0.4 s after a switch is left out. */
extern "C" volatile int g_tm_jq_prio, g_tm_jq_wake1, g_tm_gpu_postfx, g_ld_postfx_direct, g_ld_draw_memo, g_tm_jq_sync_nb, g_tm_nosleep;
extern "C" { extern volatile int g_tm_draw_distance; void tm_draw_distance_init(void); }   /* src/draw_distance.cpp */
static volatile int s_catchup = 1;   /* TM_CATCHUP: tm_catchup */
#include "sound_out.h"
extern "C" void cellPad_early(void);
extern "C" void tm_arena_init(void);      /* src/arena.cpp */
extern "C" void tm_cheats_init(void);     /* src/cheats.cpp */
extern "C" void tm_replay_init(void);     /* src/replay.cpp */
extern "C" void tm_bench_init(void);      /* src/bench.cpp */
extern "C" void tm_trophies_init(const char* vfs_root);      /* src/trophies.cpp */
int tm_ping(void); extern "C" void tm_online_people_init(void);   /* src/online_people.cpp */
extern "C" void tm_online_go_init(void);  /* src/online_go.cpp */
extern "C" void tm_camera_init(void);     /* src/camera.cpp */
extern "C" void tm_game_options_init(void);      /* src/game_options.cpp */
extern "C" void tm_hud_init(void);        /* src/hud.cpp */
extern "C" void tm_dlc_init(void);        /* src/dlc.cpp */
void tm_read_ahead_init(void);   /* src/read_ahead.cpp */
extern "C" void tm_sound_mix_init(void);   /* src/sound_mix.c */
extern "C" void tm_our_cars_init(void);   /* src/our_cars.cpp */
extern "C" void tm_text_entry_init(void);  /* src/text_entry.cpp */
extern "C" void tm_chat_init(void);  /* src/chat.cpp */
extern "C" { void tm_game_menu_boot(void); void tm_game_menu_init(void); }      /* src/game_menu.cpp */
extern "C" void tm_perf_panel_start(int fps);
extern "C" void rsx_live_draw_title_fps(double fps);
extern "C" void rsx_reflex_input(void);
extern "C" void (*cellPad_read_hook)(void);
extern "C" void cellPad_quiet(void);
extern "C" void tm_sound_install(void);   /* hle_extra.cpp */
static volatile int s_ab_mark;   /* TM_AB_MARK=ab: only the marks, for something switched from outside at the same moments */
static const struct { const char* name; volatile int* on; } s_ab_table[] = { { "TM_AB_MARK", &s_ab_mark }, { "TM_CATCHUP", &s_catchup }, { "TM_JQ_SYNC_NB", &g_tm_jq_sync_nb }, { "TM_NOSLEEP", &g_tm_nosleep }, { "TM_JQ_PRIO", &g_tm_jq_prio }, { "TM_JQ_WAKE1", &g_tm_jq_wake1 }, { "TM_GPU_POSTFX", &g_tm_gpu_postfx },
                 { "LD_POSTFX_DIRECT", &g_ld_postfx_direct }, { "LD_DRAW_MEMO", &g_ld_draw_memo },
                 { "TM_DRAW_DISTANCE", &g_tm_draw_distance } };
#include "ps3emu/ps3_ftrace.h"
static DWORD WINAPI tm_ab_thread(LPVOID arg)
{
    const auto& sw = s_ab_table[(uintptr_t)arg];
    unsigned n[2] = {}; double ms[2] = {};
    for (int k = 1;; k++) {
        const int on = k & 1;
        *sw.on = on;
        fprintf(stderr, "[tm-ab] %s now %d\n", sw.name, on);
        Sleep(400);
        const uint32_t f0 = rsx_live_draw_get_frames(); const uint64_t t0 = ppu_timebase_now();
        const uint64_t ft0 = PS3_FT_ON() ? ps3_ft_now() : 0;
        Sleep(2600);
        if (ft0) ps3_ft_span(PS3_FT_SWITCH, (uint32_t)(uintptr_t)arg, on, 0, ft0, ps3_ft_now());   /* tools/dev/ftrace_ab.py */
        n[on] += rsx_live_draw_get_frames() - f0; ms[on] += (double)(ppu_timebase_now() - t0) / 79800.0;
        if (k % 10 == 0) {
            fprintf(stderr, "[tm-ab] %s: off %.2f ms a frame (%u), on %.2f ms (%u)\n", sw.name,
                    ms[0] / (n[0] ? n[0] : 1), n[0], ms[1] / (n[1] ? n[1] : 1), n[1]);
            fflush(stderr); n[0] = n[1] = 0; ms[0] = ms[1] = 0;
        }
    }
}
static void tm_ab_start(void)
{
    for (size_t i = 0; i < sizeof s_ab_table / sizeof *s_ab_table; i++)
        if (const char* e = getenv(s_ab_table[i].name)) {
            if (!strcmp(e, "ab")) CreateThread(NULL, 0, tm_ab_thread, (LPVOID)(uintptr_t)i, 0, NULL);
            else *s_ab_table[i].on = atoi(e) != 0;
        }
    tm_draw_distance_init();
}

/* TM_CATCHUP (60 fps mode; default 1, 0 = off): a late frame is made up for.
 *
 * The title times each frame from the moment the last one was released, so a frame that
 * came 3 ms late moved every later one by 3 ms: 17.3 ms a frame on average with nearly all
 * work well under 16.7. Here the time a release came late is added to the title's own timer
 * (+0x18, the time it has already counted), so the next release is due that much earlier,
 * at most 4 ms a frame; more than one frame of delay is forgotten.
 * start (+0x10) minus counted (+0x18) is the release moment, whoever reads the timer. */
static void tm_catchup(void)
{
    static uint64_t epoch, due;
    const uint64_t start = vm_read64(TM_PACE_TIMER + 0x10), counted = vm_read64(TM_PACE_TIMER + 0x18);
    const int64_t tick = 79800000 / 60;
    if (start == ~0ull) return;
    const uint64_t at = start - counted;
    if ((int64_t)(at - epoch) < 8000 && (int64_t)(epoch - at) < 8000) return;   /* same frame (0.1 ms) */
    if (counted > (uint64_t)tick) return;                          /* seen in the middle of a reset */
    epoch = at;
    int64_t late = (int64_t)(at - (due + tick));                   /* due: when the last one should have come */
    if (!s_catchup || !s_fps60 || late <= 0 || late > tick) { due = at; return; }
    due = at - late;
    const int64_t pay = late < 319200 ? late : 319200;             /* 4 ms */
    if (vm_read64(TM_PACE_TIMER + 0x10) != start || vm_read64(TM_PACE_TIMER + 0x18) != counted) return;
    vm_write64(TM_PACE_TIMER + 0x18, counted + (uint64_t)pay);
    epoch = at - (uint64_t)pay;
}

/* TM_CLOCK_LOG=1: every 5 s, the title's own time (vblanks counted, 0x017B0DE4) against real time. */
static void tm_clock_log(void)
{
#if defined(TM_TITLE_BCES01400)
    static int on = -1; static uint64_t t0; static float v0;
    if (on < 0) on = getenv("TM_CLOCK_LOG") != nullptr;
    if (!on) return;
    const uint64_t now = ppu_timebase_now();
    if (now - t0 < 5 * 79800000ull) return;
    const uint32_t bits = vm_read32(0x017B0DE4u); float v; memcpy(&v, &bits, 4);
    if (t0) fprintf(stderr, "[tm-clock] title time / real time = %.4f\n", (v - v0) / ((double)(now - t0) / 79800000.0 * 60.0));
    t0 = now; v0 = v;
#endif
}

/* TM_PACE (default 1; 0 = off): release a frame when its time is up.
 *
 * At each frame the RSX sends the title a user interrupt with a vblank
 * interval N (2 = 30 fps) and waits on label 0x400. The title clears the label
 * at once when N/60 s have passed since the last release; otherwise its vblank
 * handler does, at the first vblank past (N-1)/60 + 10 ms. One late frame
 * therefore puts the releases out of phase with the vblanks, and the next one
 * waits up to 43 ms with everything ready -- and here the vblanks come from
 * the thread that draws, so they are also late themselves. This runs the
 * title's own handler at the moment N/60 s have passed; the handler still
 * decides.
 *
 * TM_PACE=ab measures it: on and off in turn, 10 s each, and every 20 s a
 * [tm-pace-ab] line with the time between presented frames in each half. */
static bool s_pace_ab;
static DWORD WINAPI tm_pace_thread(LPVOID)
{
    struct { unsigned n, late, slow, pokes; double ms; } st[2] = {};
    uint32_t last_frame = rsx_live_draw_get_frames();
    uint64_t frame_at = 0, phase_at = ppu_timebase_now();
    int on = 1;
    HANDLE timer = CreateWaitableTimerExW(NULL, NULL, 0x2 /* high resolution */, TIMER_ALL_ACCESS);
    for (;;) {
        LARGE_INTEGER due; due.QuadPart = -5000;    /* 0.5 ms */
        if (timer && SetWaitableTimer(timer, &due, 0, NULL, NULL, FALSE))
            WaitForSingleObject(timer, 10);
        else
            Sleep(1);
        tm_fps_tick();
        tm_unlock_tick();
        tm_netskip_tick();  /* here too: at a slow start the FIFO loop below can stay busy past the legal screens */
        tm_catchup();
        tm_clock_log();
        const uint32_t n = vm_read32(TM_PACE_PENDING);
        const uint64_t start = vm_read64(TM_PACE_TIMER + 0x10);
        if (s_pace_ab) {
            const uint64_t now = ppu_timebase_now();
            const uint32_t frame = rsx_live_draw_get_frames();
            if (frame != last_frame) {
                const double ms = (double)(now - frame_at) / 79800.0;
                if (frame_at && ms < 500.0) {   /* not a load */
                    st[on].n += frame - last_frame; st[on].ms += ms;
                    if (ms > 40.0) st[on].late++;
                    if (ms > 60.0) st[on].slow++;
                }
                last_frame = frame; frame_at = now;
            }
            if (now - phase_at > 798000000ull) {
                phase_at = now; frame_at = 0; on = !on;
                if (on) {
                    for (int k = 0; k < 2; k++)
                        fprintf(stderr, "[tm-pace-ab] %s: %u frames, %.2f ms avg, %u over 40, %u over 60, %u pokes\n",
                                k ? "on " : "off", st[k].n, st[k].n ? st[k].ms / st[k].n : 0.0,
                                st[k].late, st[k].slow, st[k].pokes);
                    memset(st, 0, sizeof st);
                }
            }
            if (!on) continue;
        }
        if (!n || n > 4 || start == ~0ull) continue;
        const int64_t ticks = (int64_t)(vm_read64(TM_PACE_TIMER + 0x18) + ppu_timebase_now() - start);
        if (ticks < (int64_t)(n * 79800000ull / 60u)) continue;
        cellGcm_poke_vblank_handler();
        st[on].pokes++;
        static unsigned long long pokes;
        if (++pokes == 1 || pokes % 5000 == 0)
            fprintf(stderr, "[tm-pace] %llu releases asked for on time\n", pokes);
    }
}

static DWORD WINAPI vblank_ticker(LPVOID)
{
    /* Size the backend to the surface the GAME renders, not to the video mode.
     *
     * Twisted Metal draws into 1280x704 surfaces (its tiles and every RT the
     * backend reports are 1280x704) while configuring video-out as 720x480 and
     * compositing later. RT_DISPLAY_BY_SIZE, which is what rescues a title that
     * renders into a surface cellGcmSetDisplayBuffer never registered, only
     * treats a surface as the backbuffer when its clip EQUALS the backend size
     * -- so a backend opened at 1280x720 misses 1280x704 by sixteen rows, every
     * draw stays classified offscreen, render_frame() is never called and the
     * window shows nothing but the clear.
     *
     * TM_RSX_W / TM_RSX_H override it; the default matches this title. */
    uint32_t rsx_w = 1280, rsx_h = 704;
    if (rsx_live_draw_enabled()) rsx_h = 720;   /* the title's 720p display buffer, 1:1 */
    if (const char* e = getenv("TM_RSX_W")) rsx_w = (uint32_t)strtoul(e, 0, 0);
    if (const char* e = getenv("TM_RSX_H")) rsx_h = (uint32_t)strtoul(e, 0, 0);
    /* RSX_LIVE_DRAW=1 selects the live NV4097->D3D12 engine: the null backend
     * opens the window, the engine binds its swap chain to that HWND and takes
     * over presentation. Otherwise the generic D3D12 backend runs as before. */
    const int live = rsx_live_draw_enabled();
    int rsx_ok = 0;
    if (live) {
        tm_window_identity();
        rsx_ok = (rsx_null_backend_init(rsx_w, rsx_h, "Twisted Metal (ps3recomp)") == 0);
        if (rsx_ok) {
            tm_set_window_icon(rsx_null_backend_get_hwnd(), ppu_vfs_root);
            const int r = rsx_live_draw_init(rsx_null_backend_get_hwnd(), rsx_w, rsx_h,
                                             tm_live_guest_ptr, nullptr);
            if (r == 0) {
                rsx_null_backend_suppress_present(1);
                cellGcm_backend_state_unused(1);   /* the live engine draws; that backend is only the window */
                /* YZ_RSX_A010_PROBE=1 turns on the engine's own periodic surface
                 * readback. It samples from inside the frame, after the draws and
                 * before the next clear, which is the timing every hand-rolled
                 * dump from the ticker kept getting wrong. */
                if (getenv("YZ_RSX_A010_PROBE")) rsx_live_draw_a010_probe_begin();
                fprintf(stderr, "[rsx] live-draw engine up (%s); GDI present suppressed\n", tm_renderer_vulkan() ? "Vulkan" : "D3D12");
            } else {
                fprintf(stderr, "[rsx] live-draw init FAILED (%d) -- GDI present only\n", r);
            }
        }
    } else {
        rsx_ok = (rsx_d3d12_backend_init(rsx_w, rsx_h, "Twisted Metal (ps3recomp)") == 0);
    }
    fprintf(stderr, "[rsx] backend init %s\n", rsx_ok ? "OK -- window open" : "FAILED");
    /* The game's frame pacing (vblank/flip handlers -> display frame counter) must
     * advance at ~60Hz regardless of how long present() blocks. On a hidden/occluded
     * window DXGI Present throttles hard, which previously stalled these ticks and
     * paced the game's main loop to ~0.5fps. Drive the ticks off REAL elapsed time
     * and catch up in a bounded burst so present latency never slows the game. */
    tm_present_each_flip_init();
    { const int fps = tm_fps_mode();                            /* 0 = no limit */
      if (!fps) cellGcm_set_flip_period(0);
      rsx_live_draw_title_fps(fps); cellPad_read_hook = rsx_reflex_input;   /* RSX_REFLEX */
      if (live && rsx_ok) tm_perf_panel_start(fps ? fps : 60); }                         /* F10, RSX_SHOW_FPS: src/perf_panel.cpp */
    /* In timebase ticks (79.8 MHz), 1/60 s apart. GetTickCount64 with a 16 ms
     * step ran the title at 62.5 Hz: 31.2 fps where a PS3 gives 30. */
    const uint64_t tick_len = 79800000ull / 60u;
    uint64_t next_tick = ppu_timebase_now();
    ULONGLONG quit_at = 0;
    for (;;) {
        if (quit_at && GetTickCount64() >= quit_at) TerminateProcess(GetCurrentProcess(), 0);
        if (tm_flush_kick_on()) cellGcm_fifo_kick_wait(1); else Sleep(1);
        /* Drain the GCM FIFO as fast as we wake (~1ms), decoupled from the 60Hz
         * present/flip tick. The game's _jsGcmFifoFinish reference-wait spins on
         * control->ref expecting the RSX to advance it promptly; draining only at
         * 60Hz lets that wait time out (JSGcmFifo.cpp:142 ref-mismatch assert), so
         * keep control->get/ref tracking control->put with ~1ms latency. */
        if (rsx_ok) cellGcm_rsx_process_fifo();
        tm_fbdump_tick();   /* TM_FBDUMP=<secs>: snapshot the guest framebuffer */
        tm_ef_kick_tick();  /* TM_EF_KICK=<secs>: probe the stalled SPURS wait */
        tm_loaddone_tick(); /* TM_LOADDONE=<secs>: probe the load-complete byte */
        tm_netskip_tick();  /* skip the boot-time online login (TM_NET_AUTOLOGIN=1 keeps it) */
        tm_overscan_tick(); /* no black TV border (TM_OVERSCAN=1 keeps it) */
        tm_fifowatch_tick();/* TM_FIFOWATCH=1: watch the RSX put/get/ref */
        tm_memdump_tick();  /* TM_MEMDUMP=<addr>[,n]: watch guest bytes */
        ULONGLONG now = GetTickCount64();
        const uint64_t tb_now = ppu_timebase_now();
        int fired = 0;
        while ((long long)(tb_now - next_tick) >= 0 && fired < 240) {
            cellGcm_request_tick();   /* no guest code here -- delivered on main thread */
            if (rsx_ok) cellGcm_rsx_process_fifo();
            next_tick += tick_len;           /* 60 Hz */
            fired++;
        }
        if (fired >= 240) next_tick = tb_now;   /* fell too far behind -> resync */
        if (rsx_ok) {
            /* The live engine presents through its own swap chain on the null
             * backend's window, so pump that window's messages instead. */
            if ((live ? rsx_null_backend_pump_messages()
                      : rsx_d3d12_backend_pump_messages()) != 0) {
                /* Window closed: end the game too (it used to run on without a
                 * window). ps3_host_quit asks the title to exit, waits for a
                 * save in flight, then exits; the timer below is the backstop
                 * if the process teardown itself hangs. */
                rsx_ok = 0;
                tm_replay_quit();
                ps3_host_quit("window closed");
                quit_at = GetTickCount64() + 20000;
            }
            if (!live) tm_note_flips();
            if (getenv("TM_PACETRACE")) {
                static ULONGLONG s_win=0; static int s_pf=0, s_pres=0; static ULONGLONG s_presms=0;
                s_pf += fired; s_pres++;
                ULONGLONG t0=GetTickCount64(); if (!live) rsx_d3d12_backend_present(); ULONGLONG t1=GetTickCount64();
                s_presms += (t1-t0);
                if (s_win==0) s_win=now;
                if (now - s_win >= 1000) {
                    fprintf(stderr,"[PACE] process_fifo=%d/s  present=%d/s  present_total=%llums/s (avg %llums)\n",
                            s_pf, s_pres, s_presms, s_pres? s_presms/s_pres:0);
                    s_pf=0; s_pres=0; s_presms=0; s_win=now;
                }
            } else {
                /* The live engine self-presents on the guest's flip method, so
                 * there is nothing to drive from here when it owns the window. */
                if (!live) rsx_d3d12_backend_present();
                else {
                    /* Present on the GUEST's flip, not on our tick. Upstream
                     * self-presents on flip method 0xE944 (established from
                     * Yakuza); this title flips elsewhere, and presenting every
                     * 60Hz tick showed whatever the surface happened to hold --
                     * usually a freshly cleared one, which is why every dump came
                     * back as a flat clear colour while 73k groups were drawing.
                     * take_flip_pending_synced() is true only once the drain has
                     * consumed everything up to put, i.e. the FIFO holds exactly
                     * one completed frame. */
                    const int flipped = cellGcm_take_flip_pending_each();
                    /* Dump BEFORE presenting. At this point the FIFO has been
                     * drained to put, so the frame's draws are complete and the
                     * next frame has not cleared anything yet -- every earlier
                     * sample was taken after the present and read a surface the
                     * guest had already begun reusing. */
                    if (flipped) {
                      static int armed = -1; static uint32_t secs = 0;
                      static int done = 0; static ULONGLONG t0 = 0;
                      if (armed < 0) { const char* e = getenv("TM_LIVE_DUMP");
                          armed = e ? 1 : 0;
                          secs = e ? (uint32_t)strtoul(e, nullptr, 0) : 0; }
                      /* Count flips rather than seconds: the guest stalls at an
                       * unpredictable point and a wall-clock deadline kept
                       * landing after flips had already stopped. TM_LIVE_DUMP is
                       * now "dump on the Nth presented frame that carried
                       * geometry". */
                      /* TM_LIVE_DUMP=<n>: dump the first presented frame that
                       * carried at least n draws. Wall-clock deadlines kept
                       * landing after the guest had stopped flipping, and a flip
                       * count caught frames with a single draw in them. */
                      (void)t0;
                      /* Sample several qualifying frames, not one: which frame a
                       * single dump lands on is arbitrary, and a frame whose
                       * geometry happens to be offscreen looks the same as a
                       * broken renderer. */
                      static int shot = 0;
                      static uint32_t skip = 0;
                      if (armed && !done && rsx_live_draw_get_last_draws() >= (secs ? secs : 1u)
                          && (skip++ % 60) == 0) {
                          if (++shot >= 5) done = 1;
                          static const uint32_t offs[] = {
                              0x00AB0000u, 0x00AB1400u, 0x01BE0000u, 0x01F50000u,
                              0x01F51400u, 0x01870000u, 0x01190000u, 0x00010000u };
                          fprintf(stderr, "[live] dump #%d (last_draws=%u)\n", shot,
                                  rsx_live_draw_get_last_draws());
                          for (unsigned k = 0; k < sizeof offs / sizeof offs[0]; k++) {
                              char path[64];
                              snprintf(path, sizeof path, "surf_%d_%08X.ppm", shot, offs[k]);
                              rsx_live_draw_debug_dump_surface(0, offs[k], path);
                          }
                          fflush(stderr);
                      } }
                    if (s_tm_present_snapshot) {
                        /* The gate above still runs (its bookkeeping is the
                         * walker's old behaviour); what is shown is the newest
                         * flip snapshot, whenever there is a new one. */
                        if (rsx_live_draw_present_snapshot()) tm_count_presented_frame();
                    } else if (flipped) { rsx_live_draw_present(0); tm_count_presented_frame(); }
                    /* TM_LIVE_DUMP=<secs>,<hex offset>: ask the engine to write
                     * one of its tracked surfaces out, so "is it drawing" is
                     * answerable from its own resources rather than a readback
                     * of the generic backend that is not even running. */

                    /* Is the engine actually receiving the stream? Frames only
                     * advance when it sees a flip; draws only when geometry
                     * reaches it. Both zero means the feed is not connected. */
                    static ULONGLONG last = 0;
                    const ULONGLONG now = GetTickCount64();
                    if (now - last >= 2000) {
                        last = now;
                        fprintf(stderr, "[live] frames=%u last_draws=%u\n",
                                rsx_live_draw_get_frames(),
                                rsx_live_draw_get_last_draws());
                        fflush(stderr);
                    }
                }
            }
        }
    }
    return 0;
}

extern "C" uint32_t    g_last_hle_nid;
extern "C" const char* g_last_hle_name;
#include <tlhelp32.h>
/* When the boot wedges, snapshot every other thread's instruction pointer as a
 * module RVA (symbolize with llvm-symbolizer) so a guest spin/wait is pinned to
 * an exact lifted function -- the HLE breadcrumb only covers HLE calls. */
/* Snapshot every other thread's RIP. For threads in the boot module (lifted
 * guest code) print the RVA (symbolizable) + a couple of stack-return RVAs;
 * for threads parked in a DLL (OS waits / FMOD) print the module name so they
 * are not mistaken for guest spins. Called twice so the caller can diff which
 * guest thread is genuinely parked (same RIP) vs. still progressing. */
static void dump_threads(const char* label, HMODULE self)
{
    fprintf(stderr, "[WATCHDOG] %s; last HLE call = 0x%08X (%s)\n",
            label, g_last_hle_nid, g_last_hle_name ? g_last_hle_name : "");
    /* Module range from the PE headers, so the per-address in-module test below
     * is a range compare instead of a loader-lock-taking API call. */
    const uint64_t self_lo = (uint64_t)self;
    uint64_t self_hi = self_lo + 0x10000000ull;
    {   const IMAGE_DOS_HEADER* dh = (const IMAGE_DOS_HEADER*)self;
        if (dh->e_magic == IMAGE_DOS_SIGNATURE) {
            const IMAGE_NT_HEADERS* nh =
                (const IMAGE_NT_HEADERS*)((const char*)self + dh->e_lfanew);
            if (nh->Signature == IMAGE_NT_SIGNATURE)
                self_hi = self_lo + nh->OptionalHeader.SizeOfImage;
        } }
    DWORD me = GetCurrentThreadId(), pid = GetCurrentProcessId();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    THREADENTRY32 te; te.dwSize = sizeof te;
    if (snap != INVALID_HANDLE_VALUE && Thread32First(snap, &te)) {
        do {
            if (te.th32OwnerProcessID != pid || te.th32ThreadID == me) continue;
            HANDLE th = OpenThread(THREAD_GET_CONTEXT | THREAD_SUSPEND_RESUME,
                                   FALSE, te.th32ThreadID);
            if (!th) continue;
            /* NOTHING that can take a process-wide lock may run while the target
             * is SUSPENDED: fprintf takes the CRT stdio lock and
             * GetModuleHandleExA takes the loader lock, so if the suspended
             * thread happened to hold either, the watchdog deadlocks AND never
             * resumes it -- freezing the process it was meant to diagnose.
             * Capture raw values here, resume, then symbolize and print. */
            uint64_t rip = 0, rvas[20]; int nrva = 0; bool got = false;
            SuspendThread(th);
            CONTEXT ctx; ctx.ContextFlags = CONTEXT_CONTROL;
            if ((got = !!GetThreadContext(th, &ctx))) {
                rip = ctx.Rip;
                /* Scan the suspended thread's stack for boot-module return
                 * addresses to reconstruct the lifted call chain — done for ALL
                 * threads (even when RIP is parked in ntdll inside a CriticalSection
                 * call), since that's exactly where the busy-spin's lwmutex churn
                 * lands the main thread. Map RVAs -> func_ names via symrva.py.
                 * (some false positives expected — these are stack-scan hits.)
                 * The in-module test is a plain range compare against the PE's
                 * SizeOfImage: no API call, so no loader lock. */
                uint64_t* sp = (uint64_t*)ctx.Rsp;
                /* Bound the scan to the committed stack region so we never read
                 * past the guard page (VirtualQuery gives this region's end;
                 * it takes no lock the suspended thread could be holding). */
                MEMORY_BASIC_INFORMATION mbi;
                uint64_t region_end = (uint64_t)sp + 0x8000;
                if (VirtualQuery((LPCVOID)sp, &mbi, sizeof mbi))
                    region_end = (uint64_t)mbi.BaseAddress + mbi.RegionSize;
                int maxk = (int)((region_end - (uint64_t)sp) / 8);
                if (maxk > 0x20000 / 8) maxk = 0x20000 / 8;
                for (int k = 0; k < maxk && nrva < 20; k++) {
                    uint64_t v = sp[k];
                    if (v >= self_lo && v < self_hi) rvas[nrva++] = v - self_lo;
                }
            }
            ResumeThread(th);
            CloseHandle(th);
            if (got) {
                if (rip >= self_lo && rip < self_hi) {
                    fprintf(stderr, "[WATCHDOG]   tid %5lu BOOT rip rva=0x%llX\n",
                            (unsigned long)te.th32ThreadID,
                            (unsigned long long)(rip - self_lo));
                } else {
                    HMODULE m = NULL; char path[MAX_PATH] = "?";
                    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                       GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                       (LPCSTR)rip, &m);
                    if (m) GetModuleFileNameA(m, path, sizeof path);
                    const char* base = strrchr(path, '\\');
                    fprintf(stderr, "[WATCHDOG]   tid %5lu in %s\n",
                            (unsigned long)te.th32ThreadID, base ? base + 1 : path);
                }
                for (int k = 0; k < nrva; k++)
                    fprintf(stderr, "[WATCHDOG]       tid %5lu ret rva=0x%llX\n",
                            (unsigned long)te.th32ThreadID, (unsigned long long)rvas[k]);
            }
        } while (Thread32Next(snap, &te));
    }
    if (snap != INVALID_HANDLE_VALUE) CloseHandle(snap);
    fflush(stderr);
}

static DWORD WINAPI hang_watchdog(LPVOID)
{
    HMODULE self = NULL;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                       GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)&hang_watchdog, &self);
    /* Keep sampling: the two-shot version could only ever see the first 15s, so
     * a wedge later in the boot (the cviewer scene load) was never captured.
     * TM_WATCHDOG_SECS=0 disables; default is a sample every 20s. */
    const char* e = getenv("TM_WATCHDOG_SECS");
    int period = e ? atoi(e) : 20;
    if (period <= 0) return 0;
    for (int n = 1; ; n++) {
        Sleep((DWORD)period * 1000);
        char label[32];
        snprintf(label, sizeof label, "%ds sample", n * period);
        dump_threads(label, self);
    }
}
#endif

/* The flat VM treats every address as valid RAM, so it must span every region
 * the PS3 memory map uses. The game's heap maps at 0x20000000+ and reaches
 * ~0x50000000, but sys_ppu_thread_create allocates thread stacks in the PS3
 * stack region at 0xD0000000-0xDFFFFFFF (vm.h: VM_STACK_BASE). Without covering
 * that, every spawned thread's stack access is OOB (reads 0 / writes dropped)
 * and the thread crashes. Size to include the stack region: ~3.75 GB, lazily
 * committed by the OS (only touched pages are backed). */
#define VM_SIZE    0x100010000ull /* full 32-bit guest space + 64K guard (top-edge reads), demand-committed */
#define STACK_TOP  0x0FF00000u   /* main-thread stack, below the 0x10000000 segment */

#ifndef _WIN32
#include <pthread.h>
#include <sys/mman.h>
#include <time.h>

/* Host stack for the main guest thread. On Windows /STACK:268435456 gives it
 * to the main thread; here the main thread only has ulimit -s (8 MB by
 * default), far too little for lifted call chains. Same size as the threads
 * sys_ppu_thread_create starts (PPU_HOST_STACK_BYTES). */
#define TM_MAIN_STACK_BYTES (256u * 1024u * 1024u)

/* The RSX backend: Vulkan when the runtime is built with PS3RECOMP_RSX_VULKAN
 * (its window, guest programs and frame dumps are set by the backend's own
 * PS3RECOMP_VK_* variables), otherwise the null backend -- no window, headless
 * software rendering. TM_RSX=null picks the null backend in a Vulkan build. */
extern "C" int  rsx_null_backend_init(uint32_t w, uint32_t h, const char* title);
extern "C" void rsx_null_backend_present(void);
extern "C" int  rsx_null_backend_pump_messages(void);
#if defined(PS3RECOMP_RSX_VULKAN)
extern "C" int  rsx_vulkan_backend_init(uint32_t w, uint32_t h, const char* title);
extern "C" void rsx_vulkan_backend_present(void);
extern "C" void rsx_vulkan_backend_present_begin(void);
extern "C" void rsx_vulkan_backend_present_finish(void);
extern "C" int  rsx_vulkan_backend_pump_messages(void);
#endif

struct TmBackend {
    const char* name;
    int  (*init)(uint32_t, uint32_t, const char*);
    void (*present)(void);
    int  (*pump)(void);
    /* The same present in two halves (rsx_vulkan_backend.h): the first
     * under the walker lock, the second beside the walker. NULL: present
     * does it all. */
    void (*present_begin)(void);
    void (*present_finish)(void);
};

static TmBackend tm_pick_backend(void)
{
#if defined(PS3RECOMP_RSX_VULKAN)
    const char* e = getenv("TM_RSX");
    if (!e || strcmp(e, "null") != 0)
        return { "Vulkan", rsx_vulkan_backend_init, rsx_vulkan_backend_present,
                 rsx_vulkan_backend_pump_messages, rsx_vulkan_backend_present_begin,
                 rsx_vulkan_backend_present_finish };
#endif
    return { "null", rsx_null_backend_init, rsx_null_backend_present,
             rsx_null_backend_pump_messages, nullptr, nullptr };
}

static uint64_t tm_now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

/* POSIX vblank clock with vblank_ticker's cadence on Windows: drain the FIFO on
 * every wake (~1 ms), 60 Hz ticks caught up in bounded bursts and delivered on
 * the main guest thread (cellGcm_request_tick), present on the game's flip
 * once the FIFO has drained up to put. */
/* How the RSX side's work is spread over host threads.
 *
 * The title moves put into its other ring segment and at once starts writing
 * its next frame over the segment it left, JUMP out of it included. The RSX
 * takes that JUMP within microseconds; a walker that is busy elsewhere reads
 * the new frame's data as commands instead (the boot desync at 0x0FD00000).
 *
 * With a backend that presents in two halves (Vulkan), the walker gets a
 * thread of its own: it drains and delivers the 60 Hz beats, and waits on
 * cellGcm's kick event rather than a 1 ms sleep, which the title's flush sets
 * when put moves (func_0077DEC0, hle_extra.cpp). This thread keeps the
 * window: it pumps it, and presents with only the first half under the
 * walker lock (s_rsx_mu); the GPU wait, the readback and the window blit run
 * beside the walker. Boots without the flush wrapper (TM_FLUSH_SYNC_MS=0)
 * that run the next frame's data: 9 of 12 on one thread, 0 of 36 this way.
 *
 * TM_PRESENT_THREAD=0 keeps everything on this thread as before;
 * TM_FLUSH_KICK=0 brings the 1 ms sleep back. */
extern "C" void cellGcm_fifo_kick_wait(unsigned ms);
static pthread_mutex_t s_rsx_mu = PTHREAD_MUTEX_INITIALIZER;
static int tm_env_int(const char* name, int def) { const char* e = getenv(name); return e ? atoi(e) : def; }
static int s_flush_kick;   /* read by hle_extra.cpp's flush wrapper */
extern "C" int tm_flush_kick_on(void) { return s_flush_kick; }

struct TmRsxLock {
    bool on;
    explicit TmRsxLock(bool o) : on(o) { if (on) pthread_mutex_lock(&s_rsx_mu); }
    ~TmRsxLock() { if (on) pthread_mutex_unlock(&s_rsx_mu); }
};

static void tm_walker_wait(void)
{
    if (s_flush_kick) { cellGcm_fifo_kick_wait(1); return; }
    const struct timespec one_ms = {0, 1000000};
    nanosleep(&one_ms, NULL);
}

static void tm_drain(int rsx_ok, bool locked)
{
    if (!rsx_ok) return;
    TmRsxLock l(locked);
    cellGcm_rsx_process_fifo();
}

/* Drain, title probes, then the 60 Hz beats caught up in bounded bursts. */
static void tm_walker_step(int rsx_ok, bool locked, uint64_t* next_tick)
{
    tm_drain(rsx_ok, locked);
    tm_fbdump_tick();
    tm_ef_kick_tick();
    tm_loaddone_tick();
    tm_fifowatch_tick();
    tm_memdump_tick();
    const uint64_t now = tm_now_ms();
    int fired = 0;
    while ((int64_t)(now - *next_tick) >= 0 && fired < 240) {
        cellGcm_request_tick();
        tm_drain(rsx_ok, locked);
        *next_tick += 16;
        fired++;
    }
    if (fired >= 240) *next_tick = now;
}

/* With `split`, only the half that reads the flipped surface holds the
 * walker lock. */
static void tm_present_if_flipped(const TmBackend& be, bool split)
{
    {
        TmRsxLock l(split);
        if (!cellGcm_take_flip_pending_each()) return;
        if (split) be.present_begin();
        else       be.present();
    }
    if (split) be.present_finish();
    tm_count_presented_frame();
}

static volatile int s_walker_rsx_ok;
static void* tm_walker_thread(void*)
{
    uint64_t next_tick = tm_now_ms();
    for (;;) {
        tm_walker_wait();
        tm_walker_step(s_walker_rsx_ok, true, &next_tick);
    }
    return nullptr;
}

static void* tm_frame_clock(void*)
{
    uint32_t rsx_w = 1280, rsx_h = 704;
    if (rsx_live_draw_enabled()) rsx_h = 720;   /* the title's 720p display buffer, 1:1 */
    if (const char* e = getenv("TM_RSX_W")) rsx_w = (uint32_t)strtoul(e, 0, 0);
    if (const char* e = getenv("TM_RSX_H")) rsx_h = (uint32_t)strtoul(e, 0, 0);
    const TmBackend be = tm_pick_backend();
    int rsx_ok = (be.init(rsx_w, rsx_h, "Twisted Metal (ps3recomp)") == 0);
    fprintf(stderr, "[rsx] %s backend init %s\n", be.name, rsx_ok ? "OK" : "FAILED");
    const bool split = be.present_begin && be.present_finish && tm_env_int("TM_PRESENT_THREAD", 1);
    tm_present_each_flip_init();
    s_flush_kick = tm_env_int("TM_FLUSH_KICK", split ? 1 : 0);

    if (split) {
        s_walker_rsx_ok = rsx_ok;
        pthread_t t;
        if (pthread_create(&t, nullptr, tm_walker_thread, nullptr) == 0) {
            pthread_detach(t);
            fprintf(stderr, "[rsx] walker on its own thread, present beside it (flush kick %d)\n",
                    s_flush_kick);
            for (;;) {
                const struct timespec one_ms = {0, 1000000};
                nanosleep(&one_ms, NULL);
                if (!rsx_ok) continue;
                if (be.pump() != 0) { rsx_ok = 0; s_walker_rsx_ok = 0; continue; }
                tm_present_if_flipped(be, true);
            }
        }
        fprintf(stderr, "[rsx] walker thread not started; presenting on this thread\n");
    }

    uint64_t next_tick = tm_now_ms();
    for (;;) {
        tm_walker_wait();
        tm_walker_step(rsx_ok, false, &next_tick);
        if (rsx_ok) {
            if (be.pump() != 0) { rsx_ok = 0; continue; }
            tm_present_if_flipped(be, false);
        }
    }
    return nullptr;
}

extern "C" void tm_gstacks_start(void);   /* src/tm_gstacks.cpp: TM_GSTACKS=<secs> */

struct TmGuestRun { uint32_t entry; int rc; };

static void* tm_guest_main(void* p)
{
    TmGuestRun* run = (TmGuestRun*)p;
    run->rc = ppu_run(run->entry, STACK_TOP);
    return nullptr;
}
#endif

#ifdef _WIN32
/* Demand-paging for the flat VM: reserve the full 4 GB guest space up front (no
 * commit cost) and commit each 64 KB page on first access. This makes EVERY
 * 32-bit guest offset valid -- a garbage guest pointer reads as zero instead of
 * crashing the process (essential now that the recompiled engine runs deep and
 * worker threads touch incomplete state). Out-of-arena faults fall through to
 * the crash reporter. */
static LONG WINAPI vm_commit_veh(EXCEPTION_POINTERS* ep)
{
    if (ep->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION) {
        ULONG_PTR fault = ep->ExceptionRecord->ExceptionInformation[1];
        uintptr_t base  = (uintptr_t)vm_base;
        if (vm_base && fault >= base && fault < base + VM_SIZE) {
            void* page = (void*)(fault & ~(uintptr_t)0xFFFF);
            if (VirtualAlloc(page, 0x10000, MEM_COMMIT, PAGE_READWRITE))
                return EXCEPTION_CONTINUE_EXECUTION;
        }
    }
    return EXCEPTION_CONTINUE_SEARCH;
}
#endif

#ifdef _WIN32
extern "C" { int tm_restore_plan(int argc, char** argv); void tm_high_perf_init(void); }   /* src/high_perf.cpp */
int tm_prepare(const char* root, const char* eboot, bool only_check);                      /* src/game_shaders.cpp */
#endif

int main(int argc, char** argv)
{
#ifdef _WIN32
    if (tm_restore_plan(argc, argv)) return 0;
#endif
    if (argc < 2) { printf("usage: %s <EBOOT.elf>\n", argv[0]); return 2; }
#ifdef _WIN32
    tm_game_menu_boot();
#endif

#ifdef _WIN32
    /* Defaults for the working setup, so a plain launch reaches the menu:
     * live renderer, subchannel-1 shaders, the load-complete release, and the
     * network reported online with real host sockets (PSN status/ID are
     * answered in hle_extra.cpp). Any value the user sets wins; set one to 0
     * to turn it off. TM_DEFAULTS=0 skips all of them. */
    { const char* d = getenv("TM_DEFAULTS");
      if (!d || d[0] != '0') {
          /* The player's choices (the launcher will write them): settings.ini
           * beside the exe, one NAME=value a line, # for a comment. A variable
           * already set in the environment wins over the file, and the file
           * over the defaults below. */
          { char path[MAX_PATH];
            const DWORD n = GetModuleFileNameA(NULL, path, sizeof path);
            char* slash = n && n < sizeof path ? strrchr(path, '\\') : nullptr;
            FILE* ini = nullptr;
            if (slash && (size_t)(slash - path) + sizeof "\\settings.ini" <= sizeof path) {
                strcpy(slash, "\\settings.ini");
                ini = fopen(path, "r");
            }
            if (ini) {
                char line[1024];
                while (fgets(line, sizeof line, ini)) {
                    char* name = line;
                    if ((unsigned char)name[0] == 0xEF) name += 3;          /* UTF-8 mark */
                    while (*name == ' ' || *name == '\t') name++;
                    name[strcspn(name, "\r\n")] = 0;
                    char* eq = strchr(name, '=');
                    if (*name == '#' || !eq || eq == name) continue;
                    *eq = 0;
                    if (!strcmp(name, "TM_REPLAY")) continue;               /* up to 0.3.0 the switch of the films, which are TM_FILM now: whoever had them off would have no 3D replay */
                    if (!getenv(name)) _putenv_s(name, eq + 1);
                }
                fclose(ini);
                fprintf(stderr, "[boot] settings read from %s\n", path);
            } }
          /* On unless TM_ONLINE=0 (owner, 2026-12-30), with TM_ONLINE_SERVER=host[:port] (launcher: Online): the LAN mode over the players' network
           * (src/net/players_net.h). Without it the LAN mode stays in the PC's own network. */
          { const char *on = getenv("TM_ONLINE"), *server = getenv("TM_ONLINE_SERVER");
            if ((!on || *on != '0') && !getenv("PS3_NET_LAN")) _putenv_s("PS3_NET_LAN", server && *server ? server : SCRAPYARD_SERVER);
            /* Among others the game must run at the same speed on every PC, whatever its frame rate. */
            if (const char* lan = getenv("PS3_NET_LAN"); lan && *lan) _putenv_s("TM_RATE_FIX", "1"); }
          tm_high_perf_init();
          tm_dlc_init();
          /* TM_HD=1: the pictures made by tools/hd/setup_hd.py (hd\pack beside build\) in the place of the game's textures. */
          { const char* e = getenv("TM_HD"); char path[MAX_PATH];
            const DWORD n = GetModuleFileNameA(NULL, path, sizeof path);
            char* slash = n && n < sizeof path ? strrchr(path, '\\') : nullptr;
            if (e && *e == '1' && !getenv("LD_HD_TEXTURES") && slash && (size_t)(slash - path) + sizeof "\\..\\hd\\pack" <= sizeof path) {
                strcpy(slash, "\\..\\hd\\pack");
                _putenv_s("LD_HD_TEXTURES", path);
            } }
          /* TM_UPSCALER=dlss|fsr|xess|off with TM_UPSCALE=native|quality|performance: see docs/settings.md. */
          { const char *u = getenv("TM_UPSCALER"), *q = getenv("TM_UPSCALE");
            if (u && *u) { if (!getenv("LD_UPSCALER") && (!strcmp(u, "dlss") || !strcmp(u, "fsr") || !strcmp(u, "xess"))) { _putenv_s("LD_UPSCALER", u); if (!getenv("LD_UPSCALE_QUALITY")) _putenv_s("LD_UPSCALE_QUALITY", q && *q ? q : "native"); }
                           _putenv_s("TM_DLSS", ""); } }
          /* TM_HDR=auto|off, TM_HDR_WHITE, TM_HDR_PEAK (nits), TM_HDR_HIGHLIGHTS (percent): ps3recomp rsx_hdr.h. */
          { static const char* const hdr[][2] = { { "TM_HDR", "LD_HDR" }, { "TM_HDR_WHITE", "LD_HDR_WHITE" }, { "TM_HDR_PEAK", "LD_HDR_PEAK" }, { "TM_HDR_HIGHLIGHTS", "LD_HDR_HIGHLIGHTS" } };
            for (auto& one : hdr) if (const char* e = getenv(one[0]); e && *e && !getenv(one[1])) _putenv_s(one[1], e); }
          /* TM_DLSS=native|quality|balanced|performance (0 = off): the older name, NVIDIA DLSS only. */
          { const char* e = getenv("TM_DLSS");
            if (e && *e && *e != '0' && strcmp(e, "off") && !getenv("LD_UPSCALER")) {
                _putenv_s("LD_UPSCALER", "dlss");
                _putenv_s("LD_UPSCALE_QUALITY", strcmp(e, "1") ? e : "native");
            } }
          static const char* defs[][2] = {
              {"RSX_LIVE_DRAW", "1"}, {"GCM_SUBCH1_3D", "1"}, {"TM_LOADDONE", "60"},
              {"PS3_NET_ONLINE", "1"},
              {"PS3_BORDERLESS", "1"},           /* over the whole screen; F11 */
              {"PAD_KEYBOARD_LAYOUT", "twin"},   /* WASD drives, arrows = d-pad only */
              /* The title moves through its command ring by itself; the runtime's
               * rescue for rings that do not threw away the end of a frame. */
              {"GCM_TITLE_RECYCLE", "0"},
              /* Hand the card its work in parts while a frame is recorded; it used
               * to get all of it at the end, and the RSX thread then waited. */
              {"LD_HANDOVER", "1"},          /* the scene goes to the SPU post-processing on helper threads */
              {"LD_SUBMIT_DRAWS", "700"},
              /* The runtime turns verbose logging ON whenever stderr is
               * redirected: every SPURS job then prints two flushed lines
               * through one FILE lock and the menu ran at ~1 fps with a
               * captured log. PS3_VERBOSE=1 brings it back. */
              {"PS3_VERBOSE", "0"},
              /* The sound mix is one SPURS policy-module run a block, on one
               * lane: start it when the title asks (not at the next 1 ms pass,
               * and not for nothing), a step above the job workers. */
              {"SPURS_IDLE_PROBE", "0"}, {"PS3RECOMP_SPURS_STORE_WAKE", "1"},
              {"PS3RECOMP_SPURS_WORKER_WAKE", "1"},   /* a dispatch wakes only its worker */
              {"SPURS_PM_PRIO", "1"} };
          /* On Linux through Wine (its ntdll says so). Measured there only: the
           * card gets its work in small pieces, one more frame may be under way,
           * and short sleeps wait on a timer instead of spinning. */
          if (HMODULE nt = GetModuleHandleA("ntdll.dll"); nt && GetProcAddress(nt, "wine_get_version")) {
              static const char* wine[][2] = { {"LD_SUBMIT_DRAWS", "50"}, {"LD_FRAMES", "2"}, {"PS3_USLEEP_WAIT_US", "60"} };
              for (auto& kv : wine)
                  if (!getenv(kv[0])) _putenv_s(kv[0], kv[1]);
          }
          /* Windows, measured 2026-12-30 (benchmark, suburbs and Metro Square; notes): a
           * second frame under way gives 23% more fps where the processor has room, for
           * about 0.6 GB of memory, so not on a PC with less than 8 GB. The title's
           * sleeps of 60 us and more wait on a timer: spinning took more than half a
           * core all the time, a seventh of a processor with four. The drawing helpers
           * spin only shortly where there are few processors (four: 41 -> 54 fps with both). */
          { MEMORYSTATUSEX ms = { sizeof ms }; SYSTEM_INFO si = {}; GetSystemInfo(&si);
            if (!getenv("LD_FRAMES") && GlobalMemoryStatusEx(&ms) && ms.ullTotalPhys > (7ull << 30)) _putenv_s("LD_FRAMES", "2");
            if (!getenv("PS3_USLEEP_WAIT_US")) _putenv_s("PS3_USLEEP_WAIT_US", "60");
            if (!getenv("LD_POOL_SPIN") && si.dwNumberOfProcessors < 12) _putenv_s("LD_POOL_SPIN", "100"); }
          for (auto& kv : defs)
              if (!getenv(kv[0])) _putenv_s(kv[0], kv[1]);
          /* The sound mix has one thread and must finish a block every 10.7 ms;
           * a job worker on the other half of its core slows it. On four cores
           * or more the last core is the mix's, the job workers use the rest.
           * TM_SOUND_CORE=0 turns it off. */
          const char* sc = getenv("TM_SOUND_CORE");
          SYSTEM_LOGICAL_PROCESSOR_INFORMATION lp[256]; DWORD len = sizeof lp;
          DWORD_PTR pmask = 0, smask = 0, core = 0; int cores = 0;
          if (!(sc && sc[0] == '0') && !getenv("SPURS_PM_AFFINITY") && !getenv("TM_JQ_AFFINITY") &&
              GetProcessAffinityMask(GetCurrentProcess(), &pmask, &smask) &&
              GetLogicalProcessorInformation(lp, &len)) {
              for (DWORD i = 0; i < len / sizeof lp[0]; i++)
                  if (lp[i].Relationship == RelationProcessorCore && (lp[i].ProcessorMask & pmask)) {
                      cores++;
                      if (lp[i].ProcessorMask > core) core = lp[i].ProcessorMask;
                  }
              if (cores >= 4) {   /* was 8; on 4 cores a match kept 60 fps with it and lost far less sound */
                  char m[32];
                  snprintf(m, sizeof m, "%llx", (unsigned long long)core);
                  _putenv_s("SPURS_PM_AFFINITY", m);
                  snprintf(m, sizeof m, "%llx", (unsigned long long)(pmask & ~core));
                  _putenv_s("TM_JQ_AFFINITY", m);
                  /* The main thread and the drawing thread keep off it too: on its other half they made the mix 10% slower. */
                  if (cores >= 6 && !getenv("PS3_BUSY_AFFINITY")) _putenv_s("PS3_BUSY_AFFINITY", m);
              }
          }
      } }
    /* TM_PING=1: only measure the way to other players (the launcher's list of rooms). */
    { const char* p = getenv("TM_PING"); if (p && *p == '1') return tm_ping(); }
    /* testing what the launcher makes of it: TM_TEST_CRASH=crash|abort|end:<seconds> */
    if (const char* e = getenv("TM_TEST_CRASH")) if (const char* t = strchr(e, ':')) std::thread([e, t] { Sleep(1000 * atoi(t + 1)); if (*e == 'c') *(volatile int*)16 = 1; else if (*e == 'a') abort(); else TerminateProcess(GetCurrentProcess(), 5); }).detach();
    tm_renderer_choose();      /* TM_RENDERER=vulkan */
    /* TM_PREPARE=1: make every shader ahead and end; =check: only say whether that is done. */
    { const char* p = getenv("TM_PREPARE");
      if (p && *p && *p != '0') { derive_vfs_root(argv[1]); const int made = tm_prepare(ppu_vfs_root, argv[1], !strcmp(p, "check")); tm_renderer_save(); return made; } }

#pragma comment(lib, "winmm.lib")
    /* Windows 11 ignores timeBeginPeriod for a process whose window is hidden
     * or covered and that plays no sound: every short wait then takes up to
     * 15.6 ms, and loading before the sound starts took a minute instead of
     * ten seconds. Ask for the real resolution, and for no power saving
     * (EcoQoS) either. TM_TIMER_KEEP=0: leave both to Windows. */
    { const char* e = getenv("TM_TIMER_KEEP");
      if (!(e && *e == '0')) {
          PROCESS_POWER_THROTTLING_STATE st = {};
          st.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
          st.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED |
                           0x4 /* ..._IGNORE_TIMER_RESOLUTION */;
          st.StateMask = 0;
          const BOOL ok = SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling,
                                                &st, sizeof st);
          fprintf(stderr, "[boot] keep the 1 ms timer when the window is covered: %s\n",
                  ok ? "on" : "refused by Windows");
      } }
    cellPad_early();          /* the prompts want to know which controller there is */
    atexit(cellPad_quiet);   /* no motor goes on turning */
    tm_sound_install();
    sound_prepare();   /* a headset that was asleep can need seconds */
    timeBeginPeriod(1);   /* 1ms timer resolution: the default ~15.6ms granularity
                           * inflates every sub-15ms wait (the game's event polls,
                           * usleeps) and throttled the whole title. */
    SetUnhandledExceptionFilter(tm_crash_filter);
    AddVectoredExceptionHandler(0 /*last*/, [](EXCEPTION_POINTERS* ep)->LONG{
        if (ep->ExceptionRecord->ExceptionCode == 0xC00000FDu /*STACK_OVERFLOW*/) {
            fprintf(stderr,"\n[STACKOVERFLOW] infinite recursion detected; backtrace (RVAs):\n");
            HMODULE mod=GetModuleHandleA(0); void* fr[62]; USHORT n=RtlCaptureStackBackTrace(0,62,fr,0);
            for(USHORT i=0;i<n;i++) fprintf(stderr," %llX",(unsigned long long)((char*)fr[i]-(char*)mod));
            fprintf(stderr,"\n"); fflush(stderr); ExitProcess(7);
        }
        return EXCEPTION_CONTINUE_SEARCH; });
    { ULONG g=256*1024; SetThreadStackGuarantee(&g); }  /* reserve stack so the SO handler can run */
    signal(SIGABRT, tm_abort_handler);
    setvbuf(stdout, NULL, _IONBF, 0);   /* unbuffered: don't lose prints on kill */
#else
    setvbuf(stdout, NULL, _IONBF, 0);   /* same: redirected stdout is block-buffered */
#endif

#if defined(TM_TITLE_BCES01010) || defined(TM_TITLE_BCES01400)
    /* The image the menu shows comes back from the SPU post-FX, and each frame
     * opens with an RSX semaphore acquire on the post-FX label (0x42). Unless
     * the walker blocks there, it copies the image back before the jobs ran
     * over it: the raw light accumulation, a saturated orange. The lifted jobs
     * take about a second a frame, so the bound (ps3recomp's
     * GCM_SEMA_ACQUIRE_MS) is generous; it only matters for a label nothing
     * services, like the flip label during the load before the legal screens.
     * Either variable set in the environment wins. */
    {
        static const char* const defaults[][2] = {
            { "GCM_SEMA_ACQUIRE", "1" }, { "GCM_SEMA_ACQUIRE_MS", "5000" } };
        for (const auto& d : defaults)
            if (!getenv(d[0])) {
#ifdef _WIN32
                _putenv_s(d[0], d[1]);
#else
                setenv(d[0], d[1], 0);
#endif
            }
    }
#endif

    /* Flat VM: one host buffer, guest addr -> vm_base + addr. This maps the
     * FULL 32-bit guest space uniformly (page 0, the 0x60000000..0xD0000000
     * range, everything) -- which native-VA mapping can't on Windows, because
     * the OS reserves the low 64 KB and DLLs occupy parts of the mid range.
     * On real PS3 those addresses are RAM, and the game writes to them (its
     * null-object inits land on page 0); calloc backs them so the game runs.
     * HLE functions that take guest pointers must translate via vm_base /
     * vm_write* (which also byte-swap) -- a raw *guest_ptr would deref the host
     * buffer's offset incorrectly. */
#ifdef _WIN32
    /* Reserve the full 4 GB guest space; pages commit on first touch via the VEH. */
    AddVectoredExceptionHandler(1, vm_commit_veh);
    vm_base = (uint8_t*)VirtualAlloc(NULL, VM_SIZE, MEM_RESERVE, PAGE_READWRITE);
    ppu_vm_size = 0;   /* full 32-bit space backed -> OOB guard unnecessary */
#else
    /* The same space as on Windows: 4 GB + 64 KB reserved in one block, each
     * page supplied by the kernel on first touch (MAP_NORESERVE: nothing is
     * committed up front). Every 32-bit guest address is valid and reads zero. */
    {
        void* m = mmap(nullptr, VM_SIZE, PROT_READ | PROT_WRITE,
                       MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        vm_base = (m == MAP_FAILED) ? nullptr : (uint8_t*)m;
    }
    ppu_vm_size = 0;   /* full 32-bit space backed -> OOB guard unnecessary */
#endif
    if (!vm_base) { printf("vm alloc failed\n"); return 1; }

    uint32_t entry = ppu_load_elf(argv[1]);
#if defined(TM_TITLE_BCES01400)
    /* the read-only segment: SPU tasks and jobs in it are recognised without hashing them again */
    { g_spu_static_hi = vm_base + 0x00ED19E8u; g_spu_static_lo = vm_base + 0x00010000u; }
#endif
    if (!entry) { printf("load failed\n"); return 1; }

    derive_vfs_root(argv[1]);
    printf("[boot] VFS root: %s\n", ppu_vfs_root);
#ifdef _WIN32
    tm_cache_init();
#endif
    tm_key_prompts_init();   /* button prompts follow the device in use */
    tm_cheats_init(); tm_camera_init(); tm_bench_init(); tm_replay_init(); tm_online_go_init(); tm_online_people_init(); tm_hud_init(); tm_game_options_init(); tm_chat_init(); tm_game_menu_init(); tm_text_entry_init();
    tm_trophies_init(ppu_vfs_root);
    tm_read_ahead_init(); tm_sound_mix_init();
    tm_our_cars_init();      /* before the mods: their files win */
    tm_arena_init();         /* a design of the Arena Designer: how the map looks, the numbers of the match */

#ifdef TM_ENGINE_ONLY
    { bool tm_code_load(void); if (!tm_code_load()) return 3; }   /* the translated game code: code_link.cpp */
#endif
    fprintf(stderr,"[boot-dbg] before ppu_recomp_register\n"); fflush(stderr);
    ppu_recomp_register();   /* lifted function table -> address map */
    fprintf(stderr,"[boot-dbg] after ppu_recomp_register; before ps3_load_prx_modules\n"); fflush(stderr);
    ps3_load_prx_modules();  /* real system PRX (libsre) -> guest RAM + exports */
    fprintf(stderr,"[boot-dbg] after prx; before ppu_hle_init\n"); fflush(stderr);
    ppu_hle_init();          /* firmware import NID -> HLE handlers */
    tm_hle_register_extra(); /* first registration wins the ctx lookup */
    ppu_sysprx_register();   /* boot-critical CRT (sys_initialize_tls, ...) */
    ppu_fs_register();       /* cellFs VFS over the real game directory */
    tm_init_title_metadata();/* real TITLE_ID/TITLE from the disc PARAM.SFO */
    fprintf(stderr,"[boot-dbg] before lv2_init_syscalls\n"); fflush(stderr);
    lv2_init_syscalls();     /* real lv2 syscall table (semaphore/memory/fs/...) */
    fprintf(stderr,"[boot-dbg] after lv2_init_syscalls\n"); fflush(stderr);

    /* Install the guest-callback hook and start the synthetic RSX vblank driver
     * so the game's frame loop advances (it no-ops until the game registers its
     * vblank/flip handlers during init). */
    g_ps3_guest_caller = harness_guest_caller;
#ifdef _WIN32
    CreateThread(NULL, 4u * 1024 * 1024, vblank_ticker, NULL, 0, NULL);
    CreateThread(NULL, 0, hang_watchdog, NULL, 0, NULL);
    tm_ab_start();
    { const char* e = getenv("TM_PACE");
      s_pace_ab = e && !strcmp(e, "ab");
      if (TM_PACE_PENDING && !(e && *e == '0')) CreateThread(NULL, 0, tm_pace_thread, NULL, 0, NULL); }
#else
    {
        pthread_t clock_thread;
        pthread_attr_t attr;
        pthread_attr_init(&attr);
        pthread_attr_setstacksize(&attr, 4u * 1024 * 1024);
        if (pthread_create(&clock_thread, &attr, tm_frame_clock, nullptr) == 0)
            pthread_detach(clock_thread);
        else
            fprintf(stderr, "[boot] frame clock thread could not be created\n");
        pthread_attr_destroy(&attr);
    }
    tm_gstacks_start();
#endif

    printf("\n[boot] dispatching entry OPD 0x%08X (stack top 0x%08X)\n\n", entry, STACK_TOP);
#ifdef _WIN32
    fprintf(stderr, "[boot] MAIN guest thread tid=%lu\n", (unsigned long)GetCurrentThreadId());
    int rc = ppu_run(entry, STACK_TOP);
#else
    TmGuestRun run = { entry, 0 };
    {
        pthread_t guest_thread;
        pthread_attr_t attr;
        pthread_attr_init(&attr);
        pthread_attr_setstacksize(&attr, TM_MAIN_STACK_BYTES);
        const int err = pthread_create(&guest_thread, &attr, tm_guest_main, &run);
        pthread_attr_destroy(&attr);
        if (err != 0) {
            fprintf(stderr, "[boot] main guest thread could not be created (%d)\n", err);
            return 1;
        }
        pthread_join(guest_thread, nullptr);
    }
    int rc = run.rc;
#endif
    printf("\n[boot] ppu_run returned %d (entry function unwound)\n", rc);
    return 0;
}
