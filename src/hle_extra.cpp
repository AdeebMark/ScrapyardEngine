/*
 * Imports Twisted Metal actually reaches that ps3recomp does not implement.
 *
 * An unregistered NID returns CELL_OK with untouched out-params, which is
 * fine until the missing call is the one that *runs other code*. That is
 * exactly what stalls this title: the engine's FIOS file scheduler builds
 * its mutexes and condition variables inside a sys_ppu_thread_once
 * initialiser. With thread_once faked, the initialiser never runs, the
 * scheduler's lwmutex/lwcond structs stay zeroed, and the game's own
 * diagnostics start printing:
 *
 *     attempt to lock invalid mutex '(null)'
 *     wait for invalid cond 'fios worker cond'      (forever)
 *
 * So thread_once has to be real. The other two here are cheap and were
 * being faked next to it.
 */
#include "../launcher/version.h"
#include "ppu_recomp.h"
#include "region.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <atomic>
#include <mutex>
#include <algorithm>
#include <map>
#include <thread>
#include <chrono>
#include <string_view>

/* 1: the lift comes from BCUS98106 and this file's by-address hooks apply.
 * CMakeLists.txt sets it from TM_TITLE; without it, the original behaviour is
 * kept. */
#ifndef TM_US_ADDRESS_HOOKS
#define TM_US_ADDRESS_HOOKS 1
#endif

extern "C" int sceNpTrophyAbortHandle(int);
extern "C" {
void     ps3_hle_register_ctx(uint32_t nid, const char* name, void (*fn)(ppu_context*));
void     vm_write32(uint64_t a, uint32_t v);
uint64_t ppu_guest_call(uint32_t opd, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                        uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7);
int32_t  cellGcmMapEaIoAddress(uint32_t ea, uint32_t io, uint32_t size);
}

/* sysPrxForUser 0xA3E3BE68 — sys_ppu_thread_once(once_ctrl, init_opd).
 *
 * `once_ctrl` points at one guest word: 0 = not run yet, 1 = done. Run the
 * initialiser exactly once, on the calling thread, then flip the word.
 *
 * ponytail: one global lock rather than a per-control-word CAS. Correct for
 * any number of threads and initialisers, and it serialises them — if some
 * title's two initialisers ever need to run concurrently, make it a
 * per-address lock. */
static void sys_ppu_thread_once(ppu_context* ctx)
{
    const uint32_t ctrl = (uint32_t)ctx->gpr[3];
    const uint32_t opd  = (uint32_t)ctx->gpr[4];
    static std::mutex once_lock;

    bool run = false;
    {
        std::lock_guard<std::mutex> g(once_lock);
        if (ctrl && vm_read32(ctrl) == 0) {
            vm_write32(ctrl, 1);
            run = true;
        }
    }
    if (run && opd) {
        fprintf(stderr, "[sysprx] sys_ppu_thread_once: running init opd=0x%08X\n", opd);
        ppu_guest_call(opd, 0, 0, 0, 0, 0, 0, 0, 0);
    }
    ctx->gpr[3] = 0;   /* CELL_OK */
}

/* sysPrxForUser 0x42B23552 — sys_prx_register_library(lib).
 * Registers a static library's export table with the loader. Nothing here
 * resolves exports through the guest loader, so acknowledging is enough. */
static void sys_prx_register_library(ppu_context* ctx)
{
    ctx->gpr[3] = 0;
}

/* cellGcmSys 0x626E8518 — cellGcmMapEaIoAddressWithFlags(ea, io, size, flags).
 * Same mapping as cellGcmMapEaIoAddress; the flags select RSX page attributes
 * the software command processor does not model. */
static void cellGcmMapEaIoAddressWithFlags(ppu_context* ctx)
{
    const uint32_t ea = (uint32_t)ctx->gpr[3], io = (uint32_t)ctx->gpr[4];
    const uint32_t size = (uint32_t)ctx->gpr[5], flags = (uint32_t)ctx->gpr[6];
    fprintf(stderr, "[cellGcmSys] MapEaIoAddressWithFlags(ea=0x%08X, io=0x%08X, "
                    "size=0x%X, flags=0x%X)\n", ea, io, size, flags);
    ctx->gpr[3] = (uint64_t)(int64_t)cellGcmMapEaIoAddress(ea, io, size);
}

static void sys_lwcond_create(ppu_context* ctx);
static void cellSpursTasksetAttribute2Initialize(ppu_context* ctx);
static uint64_t g_edge_bytes;    /* total inflated, for progress */
static uint32_t g_edge_dst;      /* where the inflated contents.dat landed */
static uint32_t g_tasksets[8];    /* every taskset the title creates */
static int      g_ntasksets;
static void cellSpursCreateTaskset2(ppu_context* ctx);
static void cellSpursAttributeEnableSystemWorkload(ppu_context* ctx);
static void sys_spu_printf_initialize(ppu_context* ctx);
static void cellVideoOutGetDeviceInfo(ppu_context* ctx);
static void cellNetCtlGetState(ppu_context* ctx);
static void cellNetCtlGetInfo_hook(ppu_context* ctx);
static void sceNpManagerGetStatus_hook(ppu_context* ctx);
static void sceNp2Init_hook(ppu_context* ctx);
static void sceNpManagerGetNpId_hook(ppu_context* ctx);
static void ucs2_to_utf8(ppu_context* ctx);
static void utf8_to_ucs2(ppu_context* ctx);
#include "net/players_net.h"
static void net_dialog_over(ppu_context* ctx);
static void net_user_name(ppu_context* ctx);
static void cellSpursTaskAttribute2Initialize(ppu_context* ctx);
static void cellSpursCreateTask2(ppu_context* ctx);
static void cellSpursJoinTask2(ppu_context* ctx);
static void cellSpursDestroyTaskset2_guest(ppu_context* ctx);
static void probe_cellSpursSendSignal(ppu_context* ctx);
static void probe_cellGcmGetFlipStatus(ppu_context* ctx);
static void probe_EventFlagWait(ppu_context* ctx);
static void tm_jq_push_job(ppu_context* ctx);
extern "C" ppu_context* g_tm_postfx_ctx;   /* TEMP: SpuPostFX thread (generated code) */
#pragma comment(linker, "/alternatename:g_tm_postfx_ctx=?g_tm_postfx_ctx@@3PEAUppu_context@@EA")
static void tm_jq_push_job_list(ppu_context* ctx);
static void tm_jq_port_push(ppu_context* ctx);
static void tm_jq_port_sync(ppu_context* ctx);
static void tm_jq_port_try_sync(ppu_context* ctx);
static void tm_jq_sync(ppu_context* ctx);

extern "C" void tm_vdec_register(void);   /* src/vdec_hle.cpp */
extern "C" void rsx_live_draw_set_mlaa(uint32_t flag_ea);   /* ps3recomp rsx_live_draw.c */
extern "C" void ps3_hle_register(unsigned int nid, const char* name, void* handler);
extern "C" int32_t cellSpursBarrierInitialize(uint64_t taskset, uint64_t barrier, uint32_t total);
extern "C" int32_t cellSpursGetTasksetInfo(uint64_t taskset, uint64_t info);

/* ---------------------------------------------------------------------------
 * TM_NO_MLAA=1: skip the game's SPU MLAA (Edge post, edgepost-mlaa-task).
 *
 * Each frame the render thread (func_006588D4) calls func_0065EAC0, which
 * kicks the MLAA SPURS tasks on the context at 0x01928FE0 (set up by
 * func_0065E950 through Edge's init, func_00C3E9D8) and waits for their
 * completion word before the frame is published (label 0x42). Its first
 * instruction reads one byte, 0x00F5B1D8: 0 makes it return at once. The byte
 * is 1 in the ELF's data and nothing in the game writes it, so it is a build
 * option, with MLAA's two parameters (0x40, 0x10) right behind it.
 *
 * TM_GPU_MLAA (default on, =0 off): the SPU pass is off and the renderer does
 * the same kind of antialiasing on the graphics card (rsx_live_draw_set_mlaa).
 * The SPU tasks took ~3.5 ms of every frame, with everything waiting for them.
 * The renderer looks at the byte each frame: 1 = the SPU pass, 0 = the card's.
 *
 * TM_NO_MLAA is off by default: frames come out without antialiasing. It is for test runs,
 * where the lifted SPU MLAA is the slowest part of a frame, and for telling
 * MLAA apart from the renderer when an image is wrong.
 * ------------------------------------------------------------------------- */
#if defined(TM_TITLE_BCES01010) || defined(TM_TITLE_BCES01400)
static void tm_apply_no_mlaa(void)
{
    const char* e = getenv("TM_NO_MLAA");
    const char* gpu = getenv("TM_GPU_MLAA");
    const bool off = e && *e && *e != '0', on_gpu = !off && !(gpu && *gpu == '0');
    if (!off && !on_gpu) return;
    /* BCES01400 is the same build: same path at the same address, its own id */
#if defined(TM_TITLE_BCES01400)
    static const char path[] = "e:/packages/RT_BCES01400/RTApp/MLAA.cpp";
#else
    static const char path[] = "e:/packages/RT_BCES01010/RTApp/MLAA.cpp";
#endif
    const uint32_t flag = 0x00F5B1D8u, path_ea = 0x00CD81B8u;
    for (uint32_t i = 0; i < sizeof path - 1; i++)
        if (vm_read8(path_ea + i) != (uint8_t)path[i]) {
            fprintf(stderr, "[tm] TM_NO_MLAA: not the expected executable, left alone\n");
            return;
        }
    if (vm_read8(flag) != 1u) {
        fprintf(stderr, "[tm] TM_NO_MLAA: MLAA flag at 0x%08X is %u, not 1; left alone\n",
                flag, vm_read8(flag));
        return;
    }
    vm_write8(flag, 0);
    if (on_gpu) rsx_live_draw_set_mlaa(flag);
    fprintf(stderr, "[tm] SPU MLAA off (0x%08X = 0)%s\n", flag, on_gpu ? ", antialiasing on the graphics card" : "");
}
#else
static void tm_apply_no_mlaa(void)
{
    if (getenv("TM_NO_MLAA")) fprintf(stderr, "[tm] TM_NO_MLAA: only known for BCES01010\n");
}
#endif

void tm_voice_register(void);      /* voice.cpp */
extern "C" void tm_hle_register_extra(void)
{
    tm_apply_no_mlaa();   /* the ELF is loaded; no guest thread runs yet */
    tm_vdec_register();
    tm_voice_register();
    ps3_hle_register_ctx(0xA3E3BE68u, "sys_ppu_thread_once",      sys_ppu_thread_once);
    ps3_hle_register_ctx(0x42B23552u, "sys_prx_register_library", sys_prx_register_library);
    ps3_hle_register_ctx(0x626E8518u, "cellGcmMapEaIoAddressWithFlags",
                         cellGcmMapEaIoAddressWithFlags);
    ps3_hle_register_ctx(0xDA0EB71Au, "sys_lwcond_create", sys_lwcond_create);

    ps3_hle_register_ctx(0xC2ACDF43u, "_cellSpursTasksetAttribute2Initialize",
                         cellSpursTasksetAttribute2Initialize);
    ps3_hle_register_ctx(0x4A6465E3u, "cellSpursCreateTaskset2", cellSpursCreateTaskset2);
    ps3_hle_register_ctx(0x9DCBCB5Du, "cellSpursAttributeEnableSystemWorkload",
                         cellSpursAttributeEnableSystemWorkload);
    ps3_hle_register_ctx(0x45FE2FCEu, "_sys_spu_printf_initialize", sys_spu_printf_initialize);

    ps3_hle_register_ctx(0x1E930EEFu, "cellVideoOutGetDeviceInfo", cellVideoOutGetDeviceInfo);
    ps3_hle_register_ctx(0x8B3EBA69u, "cellNetCtlGetState", cellNetCtlGetState);
    ps3_hle_register_ctx(0x1E585B5Du, "cellNetCtlGetInfo", cellNetCtlGetInfo_hook);
    ps3_hle_register_ctx(0xA7BFF757u, "sceNpManagerGetStatus", sceNpManagerGetStatus_hook);
    ps3_hle_register_ctx(0x41251F74u, "sceNp2Init", sceNp2Init_hook);
    ps3_hle_register_ctx(0xFE37A7F4u, "sceNpManagerGetNpId", sceNpManagerGetNpId_hook);
    ps3_hle_register_ctx(0x2AD091C6u, "UCS2stoUTF8s", ucs2_to_utf8);
    ps3_hle_register_ctx(0xFDBF6AC5u, "UTF8stoUCS2s", utf8_to_ucs2);
    pnet::version("scrapyard " SCRAPYARD_VERSION);      /* the online server lets only one version in */
    if (pnet::on()) { pnet::title_register(); ps3_hle_register_ctx(0x0F1F13D3u, "cellNetCtlNetStartDialogUnloadAsync", net_dialog_over); ps3_hle_register_ctx(0x938013A0u, "cellSysutilGetSystemParamString", net_user_name); }

    ps3_hle_register_ctx(0x8ADADF65u, "_cellSpursTaskAttribute2Initialize",
                         cellSpursTaskAttribute2Initialize);
    ps3_hle_register_ctx(0xE14CA62Du, "cellSpursCreateTask2", cellSpursCreateTask2);
    { const char* e = getenv("TM_JOIN_TASK2");      /* =0: both as before, "done" at once */
      if (!(e && e[0] == '0')) {
          ps3_hle_register_ctx(0xA7A94892u, "cellSpursJoinTask2", cellSpursJoinTask2);
          ps3_hle_register_ctx(0x1EBCF459u, "cellSpursDestroyTaskset2", cellSpursDestroyTaskset2_guest);
      } }
    ps3_hle_register_ctx(0xE0A6DBE4u, "_cellSpursSendSignal", probe_cellSpursSendSignal);
    ps3_hle_register_ctx(0x72A577CEu, "cellGcmGetFlipStatus", probe_cellGcmGetFlipStatus);
    ps3_hle_register_ctx(0x373523D4u, "cellSpursEventFlagWait", probe_EventFlagWait);
    ps3_hle_register_ctx(0x90E392CFu, "cellSpursJq push job", tm_jq_push_job);
    ps3_hle_register_ctx(0x9396BE1Du, "cellSpursJq sync", tm_jq_sync);
    ps3_hle_register_ctx(0x4E1A17A6u, "cellSpursJq port push", tm_jq_port_push);
    ps3_hle_register_ctx(0x1B6EEA7Eu, "cellSpursJq push job list", tm_jq_push_job_list);
    ps3_hle_register_ctx(0x634B1502u, "cellSpursJobQueuePortSync", tm_jq_port_sync);
    ps3_hle_register_ctx(0x80A0264Cu, "cellSpursJobQueuePortTrySync", tm_jq_port_try_sync);
    /* The post-FX library init creates its taskset, a barrier for its six
     * tasks and the tasks themselves, then reads the taskset's workload id
     * back. Neither call is in the generated table. */
#if defined(TM_TITLE_BCES01400)
    /* cellMusicFinalize: leaving the audio options (func_0034F8C0) waits here until
     * the "finalized" callback sets the title's music state to 6. There is no
     * custom music, so nothing ever called back and the game stood still. */
    ps3_hle_register_ctx(0x7BE4DC31u, "cellMusicFinalize", [](ppu_context* ctx) {
        vm_write32(0x00F3DA9C, 6);
        ctx->gpr[3] = 0;
    });
#endif
    ps3_hle_register(0x7FDF4FEFu, "cellSpursBarrierInitialize",
                     (void*)cellSpursBarrierInitialize);
    ps3_hle_register(0x48BD97C7u, "sceNpTrophyAbortHandle", (void*)sceNpTrophyAbortHandle);
    ps3_hle_register(0x9FCB567Bu, "cellSpursGetTasksetInfo", (void*)cellSpursGetTasksetInfo);
}

/* ---------------------------------------------------------------------------
 * sys_lwcond_create (sysPrxForUser 0xDA0EB71A) — fix the struct layout.
 *
 * The PS3 ABI is
 *     struct sys_lwcond_t { sys_lwmutex_t *lwmutex; u32 lwcond_queue; }
 * with a 32-bit guest pointer, so the mutex EA is the FIRST 4 bytes.
 * ps3recomp models it as a big-endian 64-bit EA at +0x00 with the queue id at
 * +0x08. Nothing notices while only the runtime touches the struct — but this
 * game does touch it. Its FIOS wrapper is 24 bytes:
 *
 *     +0x00 vtable   +0x08 name   +0x10 sys_lwcond_t
 *
 * and Cond::wait (guest 0x0077A2E0) validates with
 * `if (*(u32*)(this + 0x10) == 0) print("wait for invalid cond '%s'")`.
 * Against the be64 layout that word is the high half of the EA: always zero.
 * So every FIOS wait short-circuits, the two media threads spin instead of
 * blocking, one of them keeps the scheduler lwmutex, and the main thread
 * deadlocks behind it. That is the whole hang.
 *
 * Write the mutex EA into BOTH words. The first satisfies the guest ABI and
 * the game's check; the second doubles as the queue id and makes the runtime's
 * `(u32)vm_read64(lwcond + 0)` in sys_lwcond_wait still truncate to the mutex,
 * so its wait keeps working unmodified.
 *
 * ponytail: the real fix is the layout in ps3recomp's ppu_sysprx.cpp, which
 * would also need its sys_lwcond_wait to read +0x00 as 32-bit. Doing it here
 * keeps the change inside this repo; upstream it when the runtime is touched.
 * ------------------------------------------------------------------------- */
static void sys_lwcond_create(ppu_context* ctx)
{
    const uint32_t lwcond  = (uint32_t)ctx->gpr[3];
    const uint32_t lwmutex = (uint32_t)ctx->gpr[4];
    vm_write32(lwcond + 0x00, lwmutex);   /* guest ABI: 32-bit lwmutex pointer */
    vm_write32(lwcond + 0x04, lwmutex);   /* lwcond_queue; keeps the be64 read valid */
    ctx->gpr[3] = 0;
}

/* ---------------------------------------------------------------------------
 * cellSpurs "2" taskset API.
 *
 * The runtime implements the v1 taskset path (cellSpursCreateTaskset), which
 * builds the real big-endian CellSpursTaskset the lifted SPU side reads and
 * sets the init flag cellSpursCreateTask gates on. This game uses the v2 API
 * instead, so that flag was never set and every task creation came back
 *
 *     [cellSpurs] CreateTask REJECT no-init (taskset=... elf=...)
 *
 * The v2 entry points differ from v1 only in carrying their options in an
 * attribute struct rather than as arguments, and the runtime's v1 ignores
 * those options anyway — so forward to it.
 * ------------------------------------------------------------------------- */
extern "C" int32_t cellSpursCreateTaskset(void* spurs, void* taskset, uint64_t args,
                                          const void* priority, uint32_t maxContention);

/* CellSpursTasksetAttribute2, 512 bytes:
 *   +0x00 revision  +0x04 name  +0x08 args  +0x10 priority[8]
 *   +0x18 max_contention  +0x1C enable_clear_ls  +0x20 task_name_buffer */
#define TSA2_SIZE      512
#define TSA2_ARGS      0x08
#define TSA2_PRIORITY  0x10
#define TSA2_MAXCONT   0x18

/* _cellSpursTasksetAttribute2Initialize(attr, revision) */
static void cellSpursTasksetAttribute2Initialize(ppu_context* ctx)
{
    const uint32_t attr = (uint32_t)ctx->gpr[3];
    const uint32_t revision = (uint32_t)ctx->gpr[4];
    if (!attr) { ctx->gpr[3] = (uint64_t)(int64_t)(int32_t)0x80410901; return; }
    for (uint32_t o = 0; o < TSA2_SIZE; o += 4) vm_write32(attr + o, 0);
    vm_write32(attr + 0x00, revision);
    vm_write32(attr + TSA2_PRIORITY + 0, 0x01010101);   /* priority[0..7] = 1 */
    vm_write32(attr + TSA2_PRIORITY + 4, 0x01010101);
    vm_write32(attr + TSA2_MAXCONT, 8);
    fprintf(stderr, "[cellSpurs] TasksetAttribute2Initialize(attr=0x%08X, rev=%u)\n",
            attr, revision);
    ctx->gpr[3] = 0;
}

/* cellSpursJoinTask2(taskset, task, s32* exitCode): comes back when the task has exited. Havok's PPU side joins its SPU
 * task before it goes on with the job queue and the agent tracks the two share, so an answer that comes too early lets
 * both write there at once. */
extern "C" int spu_taskset2_await(uint32_t taskset_ea, uint32_t task, uint32_t wait_ms, uint32_t* code);   /* ps3recomp spu_workload.c */
static void cellSpursJoinTask2(ppu_context* ctx)
{
    const uint32_t taskset = (uint32_t)ctx->gpr[3], task = (uint32_t)ctx->gpr[4], exit_code = (uint32_t)ctx->gpr[5];
    static std::atomic<int> s_given_up{0};
    uint32_t code = 0;
    ctx->gpr[3] = 0;
    switch (spu_taskset2_await(taskset, task, 2000, &code)) {
    case 1:
        if (exit_code) vm_write32(exit_code, code);
        break;
    case -2:
        ctx->gpr[3] = 0x80410905u;                 /* CELL_SPURS_TASK_ERROR_SRCH */
        break;
    case 0:
        if (s_given_up++ < 8) fprintf(stderr, "[cellSpurs] JoinTask2: task %u of taskset 0x%08X has not exited after 2 s, no longer waited for\n", task, taskset);
        break;
    }
}
/* cellSpursDestroyTaskset2(taskset): the title calls it at the end of every level. What the runtime keeps about a taskset
 * goes with it, or the tables are full after a few levels: 16 of these tasksets, 64 SPURS ports, 128 queues. */
extern "C" int32_t cellSpursDestroyTaskset2(void* taskset);
extern "C" void spurs_taskset2_made(uint32_t taskset_ea);   /* cellSpurs.c: gives back what the last level left open */
static void cellSpursDestroyTaskset2_guest(ppu_context* ctx)
{
    const uint32_t taskset = (uint32_t)ctx->gpr[3];
    g_ntasksets = (int)(std::remove(g_tasksets, g_tasksets + g_ntasksets, taskset) - g_tasksets);   /* the order stays: the newest is the last */
    ctx->gpr[3] = (uint64_t)(int64_t)cellSpursDestroyTaskset2((void*)(uintptr_t)taskset);
}
/* cellSpursCreateTaskset2(spurs, taskset, attr) */
extern "C" void spu_taskset2_register(uint32_t ea);   /* runtime spu_workload.c */
extern "C" int64_t sys_event_flag_create(ppu_context* ctx);   /* runtime sys_event.c */
extern "C" void spu_taskset_start_pending(uint32_t taskset_ea);   /* runtime spu_workload.c */
static void cellSpursCreateTaskset2(ppu_context* ctx)
{
    const uint32_t spurs = (uint32_t)ctx->gpr[3], taskset = (uint32_t)ctx->gpr[4];
    const uint32_t attr = (uint32_t)ctx->gpr[5];
    const uint64_t args = attr ? vm_read64(attr + TSA2_ARGS) : 0;
    const uint32_t maxcont = attr ? vm_read32(attr + TSA2_MAXCONT) : 8;
    if (g_ntasksets < (int)(sizeof g_tasksets / sizeof *g_tasksets))
        g_tasksets[g_ntasksets++] = taskset;
    fprintf(stderr, "[cellSpurs] CreateTaskset2(spurs=0x%08X, taskset=0x%08X, attr=0x%08X) "
                    "args=0x%llX maxContention=%u -> v1 CreateTaskset\n",
            spurs, taskset, attr, (unsigned long long)args, maxcont);
    /* CellSpursTaskset2 is 0x2900 bytes and the SDK zeroes all of it; the v1
     * call below only initializes the first 0x1900. The rest is per-task state
     * the SPU-side taskset2 code scans (128 x 16 bytes at +0x1980), and left as
     * whatever the heap held before -- texture data, here -- a Havok SPU task
     * looped over it forever and the physics step waited on that task. */
    if (taskset)
        for (uint32_t o = 0; o < 0x2900; o += 4) vm_write32(taskset + o, 0);
    if (taskset) spurs_taskset2_made(taskset);
    if (taskset) spu_taskset2_register(taskset);
    const int32_t rc = cellSpursCreateTaskset(
        (void*)(uintptr_t)spurs, (void*)(uintptr_t)taskset, args,
        attr ? (const void*)(uintptr_t)(attr + TSA2_PRIORITY) : nullptr, maxcont);
    /* The taskset header after task_info[128] (0x80 + 128 * 0x30): size at +0x1890. The SPU-side
     * taskset2 calls refuse a taskset whose size is below sizeof(Taskset2) --
     * Havok's join-all loop retried forever on that error. It used to pass by
     * luck, on whatever heap bytes sat there. */
    if (taskset && rc == 0) vm_write32(taskset + 0x1890, 0x2900);
    /* ...and its two lv2 event flags at +0x1898/+0x189C. The SPU-side
     * cellSpursCreateTask2 -- Havok's master task recreates its workers from
     * the SPU every step -- returns INVAL when both ids are 0, and the master
     * retried that forever. The scratch id slot is the taskset's unused tail. */
    if (taskset && rc == 0) {
        for (uint32_t k = 0; k < 2; k++) {
            ppu_context t = *ctx;
            t.gpr[3] = taskset + 0x28F0; t.gpr[4] = 0; t.gpr[5] = 0;
            if (sys_event_flag_create(&t) == 0)
                vm_write32(taskset + 0x1898 + 4 * k, vm_read32(taskset + 0x28F0));
        }
        vm_write32(taskset + 0x28F0, 0);
        fprintf(stderr, "[cellSpurs] Taskset2 0x%08X event flags %u/%u\n", taskset,
                vm_read32(taskset + 0x1898), vm_read32(taskset + 0x189C));
    }
    fprintf(stderr, "[cellSpurs] CreateTaskset2 -> rc=0x%08X lr=0x%08X\n", (uint32_t)rc, (uint32_t)ctx->lr);  /* TEMP */
    ctx->gpr[3] = (uint64_t)(int64_t)rc;
}
/* cellSpursAttributeEnableSystemWorkload(attr, priority[8], maxSpu, isPreemptible[8]).
 * Reserves an SPU for the system workload. The runtime schedules workloads on
 * the host, so there is nothing to reserve — acknowledging is the whole job. */
static void cellSpursAttributeEnableSystemWorkload(ppu_context* ctx)
{
    ctx->gpr[3] = 0;
}

/* _sys_spu_printf_initialize(agent, ...): registers the SPU printf relay. SPU
 * printf output has nowhere to arrive from here; succeed so the CRT continues. */
static void sys_spu_printf_initialize(ppu_context* ctx)
{
    ctx->gpr[3] = 0;
}

/* ---------------------------------------------------------------------------
 * The game's own logger, on the host.
 *
 * Twisted Metal routes its boot trace through one function, guest 0x0034ACAC,
 * as log(level, fmt, ...). Its output never reaches the console here, so the
 * whole boot is invisible past the handful of lines that go through printf
 * directly — and this binary kept 731 Class::method strings and 359 source
 * paths, so that trace is the best instrument available for finding where boot
 * gives up.
 *
 * ppu_register_function overrides a guest address with a host implementation,
 * so replace it: read the format string out of guest memory and render it with
 * the PPC64 argument registers. Enabled with TM_GAMELOG=1.
 * ------------------------------------------------------------------------- */

static const char* tm_gstr(uint32_t ea, char* buf, size_t cap)
{
    if (!ea) return "(null)";
    size_t i = 0;
    /* The title's localised text is UTF-16BE, so an ASCII read stops on the
     * leading zero byte and reports every string as empty. Detect that and
     * transcode the Latin-1 range, which covers every name we look at. */
    if ((vm_read32(ea & ~3u) >> ((3 - (ea & 3)) * 8) & 0xFF) == 0) {
        for (; i + 1 < cap; i++) {
            const uint32_t a = ea + i * 2;
            const uint32_t hi = (vm_read32(a & ~3u) >> ((3 - (a & 3)) * 8)) & 0xFF;
            const uint32_t lo = (vm_read32((a + 1) & ~3u) >> ((3 - ((a + 1) & 3)) * 8)) & 0xFF;
            if (!hi && !lo) break;
            buf[i] = hi ? '?' : (char)lo;
        }
        buf[i] = 0;
        return buf;
    }
    for (; i + 1 < cap; i++) {
        uint32_t w = vm_read32((ea + i) & ~3u);
        char c = (char)((w >> ((3 - ((ea + i) & 3)) * 8)) & 0xFF);
        if (!c) break;
        buf[i] = c;
    }
    buf[i] = 0;
    return buf;
}

/* Render the guest's printf-style call. Only the conversions this title's log
 * strings actually use are handled; anything else prints its own spec back so
 * the line stays readable rather than silently losing an argument. */
static void tm_game_log(ppu_context* ctx)
{
    char fmt[512], sbuf[256];
    tm_gstr((uint32_t)ctx->gpr[4], fmt, sizeof fmt);

    int argi = 5;                       /* r5..r10 hold the varargs */
    int fargi = 1;                      /* f1..f13 hold varargs floats */
    /* TM_GAMELOG=2 prefixes each line with the guest address that logged it,
     * which is the only practical way to locate a message in a stripped
     * binary whose string references the static cross-reference misses. */
    if (getenv("TM_GAMELOG") && atoi(getenv("TM_GAMELOG")) > 1)
        fprintf(stderr, "[game @%08X] ", (uint32_t)ctx->lr - 4);
    else
        fprintf(stderr, "[game] ");
    for (const char* p = fmt; *p; p++) {
        if (*p != '%') { fputc(*p, stderr); continue; }
        /* The Ui state machine's format strings start "!@#$%^&* %s::onEnter",
         * so a scan that skips forward to the next conversion character walks
         * straight over "^&* " and consumes the class name as the argument to
         * a spec that was never there. Only accept a run of real printf flags,
         * width, precision and length modifiers; anything else is literal. */
        const char* spec = p;
        const char* q = p + 1;
        while (*q && strchr("-+ #0123456789.hlLqjzt'", *q)) q++;
        if (*q == '%') { fputc('%', stderr); p = q; continue; }
        if (!*q || !strchr("diouxXeEfgGcspn", *q)) { fputc('%', stderr); continue; }
        p = q;
        uint64_t a = (argi <= 10) ? ctx->gpr[argi++] : 0;
        switch (*p) {
        case 's': fprintf(stderr, "%s", tm_gstr((uint32_t)a, sbuf, sizeof sbuf)); break;
        case 'p': fprintf(stderr, "0x%08X", (uint32_t)a); break;
        case 'c': fprintf(stderr, "%c", (char)a); break;
        case 'e': case 'E': case 'f': case 'g': case 'G':
            /* A varargs float consumes its GPR slot *and* is passed in f1..f13,
             * so the argi bump above is right and the value comes from the FPR.
             * The Ui state machine timestamps every transition with %f, which is
             * how long each legal screen has been up. */
            fprintf(stderr, "%g", fargi <= 13 ? ctx->fpr[fargi++] : 0.0); break;
        case 'd': case 'i': fprintf(stderr, "%d", (int32_t)a); break;
        case 'u': fprintf(stderr, "%u", (uint32_t)a); break;
        case 'o': fprintf(stderr, "%o", (uint32_t)a); break;
        case 'x': fprintf(stderr, "%x", (uint32_t)a); break;
        case 'X': fprintf(stderr, "%X", (uint32_t)a); break;
        default:  fwrite(spec, 1, (size_t)(p - spec + 1), stderr); break;
        }
    }
    fflush(stderr);
    ctx->gpr[3] = 0;
}

#if TM_US_ADDRESS_HOOKS
/* Replaces the lifted body, which tools/post_lift.py renames to _lifted. The
 * lifter emits direct C++ calls, so a rename is the only way to intercept one;
 * ppu_register_function redirects indirect dispatch only. */
void func_0034ACAC(ppu_context* ctx)
{
    static int on = -1;
    if (on < 0) on = getenv("TM_GAMELOG") ? 1 : 0;
    if (on) tm_game_log(ctx);
    ctx->gpr[3] = 0;
}

/* The title's other logger, same log(level, fmt, ...) shape. Everything the
 * FIOS layer, the ArchiveLoader and the WorldLoader say goes here rather than
 * through 0x0034ACAC -- including the "Failed to load %s!" that ends the boot. */
void func_00980B20_lifted(ppu_context* ctx);

void func_00980B20(ppu_context* ctx)
{
    static int on = -1;
    if (on < 0) on = getenv("TM_GAMELOG") ? 1 : 0;
    if (on) tm_game_log(ctx);
    func_00980B20_lifted(ctx);
}

/* And a third, log(channel, fmt, ...), used by the Ui state machine -- the
 * "!@#$%^&* UiLegal_N::onEnter() triggered at [%f]" line every legal screen
 * prints comes through here, timestamp and all. */
void func_004740EC_lifted(ppu_context* ctx);

void func_004740EC(ppu_context* ctx)
{
    static int on = -1;
    if (on < 0) on = getenv("TM_GAMELOG") ? 1 : 0;
    if (on) tm_game_log(ctx);
    func_004740EC_lifted(ctx);
}
#elif defined(TM_TITLE_BCES01010)
/* The same three loggers in BCES01010, found through the format strings they
 * are passed; tools/post_lift.py --title BCES01010 renames their bodies. */
void func_0034AE6C(ppu_context* ctx)   /* BCUS98106 0x0034ACAC */
{
    static int on = -1;
    if (on < 0) on = getenv("TM_GAMELOG") ? 1 : 0;
    if (on) tm_game_log(ctx);
    ctx->gpr[3] = 0;
}

void func_00981860_lifted(ppu_context* ctx);

void func_00981860(ppu_context* ctx)   /* BCUS98106 0x00980B20 */
{
    static int on = -1;
    if (on < 0) on = getenv("TM_GAMELOG") ? 1 : 0;
    if (on) tm_game_log(ctx);
    func_00981860_lifted(ctx);
}

void func_004747BC_lifted(ppu_context* ctx);

void func_004747BC(ppu_context* ctx)   /* BCUS98106 0x004740EC */
{
    static int on = -1;
    if (on < 0) on = getenv("TM_GAMELOG") ? 1 : 0;
    if (on) tm_game_log(ctx);
    func_004747BC_lifted(ctx);
}

/* TM_FREECHECK=1: the title's dlmalloc free(mspace, mem). The lifted body
 * aborts on a chunk below the heap, a chunk not marked in use, a size that
 * does not move forward, or a next chunk that says this one is free -- a
 * double free or an overwritten header. Linux runs end in that abort, from
 * several FIOS paths, so check the same conditions first and, when one would
 * fail, print the chunk, its neighbourhood, the caller chain and every recent
 * free of the same address. The body then runs and aborts as before. */
void func_00976FD4_lifted(ppu_context* ctx);
extern "C" void ppu_dump_guest_stack(ppu_context* ctx, const char* tag);

namespace {
struct TmFreeRec { uint32_t mem, lr, caller, tid; };
TmFreeRec s_free_ring[262144];
std::atomic<uint32_t> s_free_seq{0};
}

static uint32_t tm_frame_caller(const ppu_context* ctx)
{
    const uint32_t sp = (uint32_t)ctx->gpr[1];
    const uint32_t back = sp ? vm_read32(sp + 4) : 0;    /* 64-bit back chain, low word */
    return back > sp ? vm_read32(back + 0x14) : 0;       /* that frame's saved LR, low word */
}

void func_00976FD4(ppu_context* ctx)
{
    static int on = -1;
    if (on < 0) on = getenv("TM_FREECHECK") ? 1 : 0;
    const uint32_t m = (uint32_t)ctx->gpr[3], mem = (uint32_t)ctx->gpr[4];
    if (!on || !mem) { func_00976FD4_lifted(ctx); return; }

    const uint32_t p = mem - 8, least = vm_read32(m + 0x10);
    const uint32_t head = p >= least ? vm_read32(p + 4) : 0;
    const uint32_t size = head & ~7u, next = p + size;
    const uint32_t nhead = next > p ? vm_read32(next + 4) : 0;
    const char* why = p < least       ? "chunk below the heap"
                    : !(head & 2u)    ? "chunk not in use (double free?)"
                    : !(next > p)     ? "size does not move forward"
                    : !(nhead & 1u)   ? "next chunk says this one is free"
                    : nullptr;
    const uint32_t lr = (uint32_t)ctx->lr, caller = tm_frame_caller(ctx);
    if (why) {
        static std::atomic<int> said{0};
        if (said++ < 3) {
            fprintf(stderr, "[freecheck] %s: mspace=0x%08X mem=0x%08X prev_size=0x%08X head=0x%08X"
                            " next=0x%08X next_head=0x%08X lr=0x%08X caller=0x%08X tid=%llu\n",
                    why, m, mem, p >= least ? vm_read32(p) : 0, head, next, nhead, lr, caller,
                    (unsigned long long)ctx->thread_id);
            for (uint32_t a = (p - 0x40) & ~15u; a < p + 0x60; a += 16)
                fprintf(stderr, "[freecheck]   %08X: %08X %08X %08X %08X\n", a,
                        vm_read32(a), vm_read32(a + 4), vm_read32(a + 8), vm_read32(a + 12));
            const uint32_t end = s_free_seq.load();
            const uint32_t n = end < 262144u ? end : 262144u;
            for (uint32_t i = 0; i < n; i++) {
                const TmFreeRec& r = s_free_ring[(end - 1 - i) & 262143u];
                if (r.mem == mem)
                    fprintf(stderr, "[freecheck]   freed %u frees ago: lr=0x%08X caller=0x%08X tid=%u\n",
                            i + 1, r.lr, r.caller, r.tid);
            }
            ppu_dump_guest_stack(ctx, "freecheck");
            fflush(stderr);
        }
    }
    const uint32_t seq = s_free_seq.fetch_add(1);
    s_free_ring[seq & 262143u] = TmFreeRec{ mem, lr, caller, (uint32_t)ctx->thread_id };
    func_00976FD4_lifted(ctx);
}
#endif /* TM_US_ADDRESS_HOOKS */

/* ---------------------------------------------------------------------------
 * Title metadata from PARAM.SFO.
 *
 * ps3recomp's cellGame defaults to the placeholder id "BLES00000" and exposes
 * cellGame_init_from_paramsfo() for the harness to call -- but nothing calls
 * it, so the title reported itself as "Unknown Title" / BLES00000 and built its
 * game-data and patch-overlay paths under /dev_hdd0/game/BLES00000. Point it at
 * the disc's own PARAM.SFO so the id, title and versions are the real ones.
 * ------------------------------------------------------------------------- */
extern "C" void cellGame_init_from_paramsfo(const char* sfo_path);
extern "C" const char* ppu_vfs_root;

extern "C" void tm_init_title_metadata(void)
{
    char path[1024];
    snprintf(path, sizeof path, "%s/PS3_GAME/PARAM.SFO",
             ppu_vfs_root && *ppu_vfs_root ? ppu_vfs_root : ".");
    cellGame_init_from_paramsfo(path);
}

/* ---------------------------------------------------------------------------
 * cellVideoOutGetDeviceInfo (0x1E930EEF) — advertise refresh rates.
 *
 * The runtime fills the four available modes (480p/576p/720p/1080p) but writes
 * the struct with a memset plus three byte fields per mode, which leaves
 * CellVideoOutDisplayMode.refreshRates zero on every one. A title scanning the
 * mode table for one that supports the rate it wants finds none, and this game
 * then settles for `Configure: resId=4` — 480p — before failing its renderer
 * init at 1280x720.
 *
 * Layout (all big-endian in guest memory):
 *   CellVideoOutDeviceInfo  +0x00 portType  +0x01 colorSpace  +0x02 latency u16
 *                           +0x04 availableModeCount  +0x05 state
 *                           +0x06 rgbOutputRange  +0x07 reserved[5]
 *                           +0x0C colorInfo (20 bytes)  +0x20 availableModes[32]
 * The colour info was missing here, so the title read the table from its third
 * entry on, never found 720p and rendered to a 720x576 display buffer.
 *   CellVideoOutDisplayMode +0x00 resolutionId +0x01 scanMode +0x02 conversion
 *                           +0x03 aspect  +0x04 reserved[2]  +0x06 refreshRates u16
 * ------------------------------------------------------------------------- */
extern "C" void vm_write8(uint64_t a, uint8_t v);
extern "C" void vm_write16(uint64_t a, uint16_t v);

#define VO_RES_1080   1
#define VO_RES_720    2
#define VO_RES_480    4
#define VO_RES_576    5
#define VO_SCAN_PROGRESSIVE 1
#define VO_ASPECT_16_9      2
/* 59.94Hz | 60Hz — what an NTSC HDMI display reports. The device advertises a
 * capability set; cellVideoOutGetState separately reports the mode in use. */
#define VO_RATES  (0x0001 | 0x0004)

static void cellVideoOutGetDeviceInfo(ppu_context* ctx)
{
    const uint32_t videoOut = (uint32_t)ctx->gpr[3];
    const uint32_t info = (uint32_t)ctx->gpr[5];
    if (!info)     { ctx->gpr[3] = (uint64_t)(int64_t)(int32_t)0x8002B221; return; }
    if (videoOut)  { ctx->gpr[3] = (uint64_t)(int64_t)(int32_t)0x8002B220; return; }

    for (uint32_t o = 0; o < 0x20 + 32 * 8; o += 4) vm_write32(info + o, 0);

    /* TM_VIDEO_MODES overrides the advertised set (comma-separated resolution
     * ids) so the title's mode negotiation can be probed without a rebuild.
     * A real display reports what it supports; this is that knob. */
    uint8_t modes[32] = { VO_RES_480, VO_RES_576, VO_RES_720, VO_RES_1080 };
    uint32_t n = 4;
    if (const char* env = getenv("TM_VIDEO_MODES")) {
        n = 0;
        for (const char* p = env; *p && n < 32; ) {
            modes[n++] = (uint8_t)strtoul(p, (char**)&p, 0);
            while (*p == ',' || *p == ' ') p++;
        }
        if (!n) { modes[0] = VO_RES_720; n = 1; }
    }
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t m = info + 0x20 + i * 8;
        vm_write8(m + 0, modes[i]);
        vm_write8(m + 1, VO_SCAN_PROGRESSIVE);
        vm_write8(m + 2, 0);                 /* conversion: none */
        vm_write8(m + 3, VO_ASPECT_16_9);
        vm_write16(m + 6, VO_RATES);
    }

    vm_write8(info + 0x00, 1);   /* portType = HDMI */
    vm_write8(info + 0x01, 0);   /* colorSpace = RGB */
    vm_write16(info + 0x02, 0);  /* latency */
    vm_write8(info + 0x04, (uint8_t)n);
    vm_write8(info + 0x05, 2);   /* state = connected */
    vm_write8(info + 0x06, 1);   /* rgbOutputRange = full */

    fprintf(stderr, "[cellVideoOut] GetDeviceInfo -> %u modes, refreshRates=0x%04X each\n",
            n, VO_RATES);
    ctx->gpr[3] = 0;
}

/* Everything up to the #endif targets BCUS98106 functions by address
 * (tools/post_lift.py renames them to _lifted). */
#if TM_US_ADDRESS_HOOKS
/* ---------------------------------------------------------------------------
 * Guest call tracing (TM_TRACE=1).
 *
 * tools/post_lift.py renames the lifted bodies of the functions in its TRACE
 * table to _lifted; these definitions take the original names, log the
 * arguments and the return value, and call through. It is the only way to see
 * inside a guest function — the lifter emits direct calls, so nothing else can
 * hook one — and it is how the renderer-init failure is being narrowed down.
 * ------------------------------------------------------------------------- */
/* Declared in ppu_recomp.h with C++ linkage, like every lifted function. */

static int tm_trace_on(void)
{
    static int on = -1;
    if (on < 0) on = getenv("TM_TRACE") ? 1 : 0;
    return on;
}

/* TM_TRACE=2 adds the FIOS mutex/ctor chatter, which is thousands of lines per
 * second and buries the handful of calls that say where the boot actually is. */
static int tm_trace_verbose(void)
{
    static int v = -1;
    if (v < 0) { const char* e = getenv("TM_TRACE"); v = e ? atoi(e) : 0; }
    return v >= 2;
}

static void tm_trace(const char* name, void (*body)(ppu_context*), ppu_context* ctx)
{
    if (!tm_trace_on()) { body(ctx); return; }
    static int depth = 0;
    const uint32_t a3 = (uint32_t)ctx->gpr[3], a4 = (uint32_t)ctx->gpr[4],
                   a5 = (uint32_t)ctx->gpr[5];
    /* The lifter sets ctx->lr to the guest return address before every call,
     * so lr-4 names the exact guest instruction that called this. */
    fprintf(stderr, "[trace]%*s-> %s(0x%08X, 0x%08X, 0x%08X) from 0x%08X\n",
            depth * 2, "", name, a3, a4, a5, (uint32_t)ctx->lr - 4);
    depth++;
    body(ctx);
    depth--;
    fprintf(stderr, "[trace]%*s<- %s = 0x%08X (%d)\n", depth * 2, "", name,
            (uint32_t)ctx->gpr[3], (int32_t)ctx->gpr[3]);
    fflush(stderr);
}

/* FIOS Mutex ctor: r4 is the name, which is the whole point of watching it. */
void func_00779C18(ppu_context* ctx)
{
    char nm[64];
    if (tm_trace_verbose())
        fprintf(stderr, "[trace] Mutex::ctor(this=0x%08X, name='%s')\n",
                (uint32_t)ctx->gpr[3], tm_gstr((uint32_t)ctx->gpr[4], nm, sizeof nm));
    func_00779C18_lifted(ctx);
}
void func_0076CB00(ppu_context* ctx) { tm_trace("fiosWorkerSetup", func_0076CB00_lifted, ctx); }
void func_0076756C(ppu_context* ctx)
{ if (tm_trace_verbose()) tm_trace("elemCtor?", func_0076756C_lifted, ctx); else func_0076756C_lifted(ctx); }

/* The FIOS base constructor: it stamps "FIOS obj ...." on every object the
 * engine builds, so tracing it enumerates exactly what does get constructed. */
void func_007556B4(ppu_context* ctx)
{
    if (tm_trace_on()) {
        char nm[64];
        const uint32_t t = (uint32_t)ctx->gpr[4];
        fprintf(stderr, "[trace] fiosBaseCtor(this=0x%08X, name=0x%08X '%s')\n",
                (uint32_t)ctx->gpr[3], t,
                (t >= 0x10000 && t < 0xF00000) ? tm_gstr(t, nm, sizeof nm) : "?");
    }
    func_007556B4_lifted(ctx);
}
void func_0076C534(ppu_context* ctx) { tm_trace("fiosSchedCtor", func_0076C534_lifted, ctx); }
void func_0076CDF4(ppu_context* ctx) { tm_trace("createSchedForMedia", func_0076CDF4_lifted, ctx); }
void func_0077A088(ppu_context* ctx)
{ if (tm_trace_verbose()) tm_trace("Mutex::lock", func_0077A088_lifted, ctx); else func_0077A088_lifted(ctx); }
void func_00671698(ppu_context* ctx) { tm_trace("renderInit", func_00671698_lifted, ctx); }

/* Front-end path: does the title reach the UI load, the legal screens and the
 * intro movie? Each name comes from the format string the function logs. */
void func_0020C26C_lifted(ppu_context* ctx);
void func_0020C33C_lifted(ppu_context* ctx);
void func_0020C478_lifted(ppu_context* ctx);
void func_0035FBFC_lifted(ppu_context* ctx);
void func_0035FD84_lifted(ppu_context* ctx);
void func_003609AC_lifted(ppu_context* ctx);
void func_00474110_lifted(ppu_context* ctx);
void func_006AC648_lifted(ppu_context* ctx);
extern "C" void tm_records_load(int again);    /* src/records.cpp */
extern "C" int tm_world_load(int match);       /* src/replay_world.cpp: 1 = the match is a replay */
extern "C" void tm_replay_load(int match);     /* src/replay.cpp */
extern "C" void tm_arena_load(void);           /* src/arena.cpp */
extern "C" void tm_perf_panel_load(void);      /* src/perf_panel.cpp */
extern "C" void tm_draw_distance_load(void);   /* src/draw_distance.cpp */
#include "sound_out.h"   /* sound_part: one log line about the sound of what is over now */
extern "C" volatile int tm_match_loaded = 0;   /* menu_mouse.cpp: a controller that goes missing pauses a match */
extern "C" void tm_roam_load(int match); extern "C" int tm_roam_on(void);      /* src/free_roam.cpp */
void func_0020C26C(ppu_context* ctx) { tm_match_loaded = 1; tm_perf_panel_load(); tm_roam_load(1); sound_part("match"); tm_draw_distance_load(); const int again = tm_world_load(1); tm_records_load(again); if (!again) tm_arena_load(); tm_replay_load(again ? 2 : !tm_roam_on()); tm_trace("WorldLoader::loadGame", func_0020C26C_lifted, ctx); }
void func_0020C33C(ppu_context* ctx) { tm_match_loaded = 0; tm_roam_load(0); tm_world_load(0); tm_replay_load(0); sound_part("menus"); tm_trace("WorldLoader::loadUi", func_0020C33C_lifted, ctx); }
void func_0020C478(ppu_context* ctx) { tm_trace("WorldLoader::loadCinema", func_0020C478_lifted, ctx); }
void func_0035FBFC(ppu_context* ctx) { tm_trace("ArchiveLoader::waitIO", func_0035FBFC_lifted, ctx); }
void func_0035FD84(ppu_context* ctx) { tm_trace("ArchiveLoader::load", func_0035FD84_lifted, ctx); }
void func_003609AC(ppu_context* ctx) { tm_trace("ArchiveLoader::thread", func_003609AC_lifted, ctx); }
void func_00474110(ppu_context* ctx) { tm_trace("UiLegal_1::onEnter", func_00474110_lifted, ctx); }
/* The rest of the legal-screen sequence. UiLegal_1 enters; whether its
 * update() advances to 2/3/4 is what says if the front end is running or
 * just sitting there, and the intro movie is on the far side of it. */
void func_00474198_lifted(ppu_context* ctx);
void func_0047447C_lifted(ppu_context* ctx);
void func_00474710_lifted(ppu_context* ctx);
void func_00474A68_lifted(ppu_context* ctx);
void func_00475150_lifted(ppu_context* ctx);
void func_00475450_lifted(ppu_context* ctx);
static bool tm_skip_intro_on(void);
/* update() runs every frame; only its first calls are informative. */
void func_00474198(ppu_context* ctx)
{
    /* TM_SKIP_INTRO: UiLegal_1's duration is +0x84 (see func_005BA908). */
    if (tm_skip_intro_on()) vm_write32((uint32_t)ctx->gpr[3] + 0x84, 0);
    static int n = 0;
    if (tm_trace_on() && (n++ < 3 || tm_trace_verbose()))
        tm_trace("UiLegal_1::update", func_00474198_lifted, ctx);
    else
        func_00474198_lifted(ctx);
}
void func_0047447C(ppu_context* ctx) { tm_trace("UiLegal_2::onEnter", func_0047447C_lifted, ctx); }
void func_00474710(ppu_context* ctx) { tm_trace("UiLegal_3::onEnter", func_00474710_lifted, ctx); }
void func_00474A68(ppu_context* ctx) { tm_trace("UiLegal_4::onEnter", func_00474A68_lifted, ctx); }
void func_00475150(ppu_context* ctx) { tm_trace("UiLegal_Health::onEnter", func_00475150_lifted, ctx); }
void func_00475450(ppu_context* ctx) { tm_trace("UiLegal_ESRB::onEnter", func_00475450_lifted, ctx); }
/* The Ui state machine itself: which state it enters, how often it ticks,
 * and the timer each screen sets. Legal_4 enters and never leaves, and
 * these say whether the driver stops calling it or the transition never
 * fires. update() runs per frame, so it is verbose-only. */
void func_005BA908_lifted(ppu_context* ctx);
void func_005BB358_lifted(ppu_context* ctx);
void func_005CAEA0_lifted(ppu_context* ctx);
/* r4 is the state being entered. Most Ui classes are not in the trace table, so
 * print the object's vtable and its first slots: matching a slot against a known
 * onEnter (UiLegal_3's is 0x00474710) names the slot, and the same slot then
 * names every other state the machine walks into -- including whatever it does
 * instead of the intro movie. */
/* The UI state machine pointer, captured from UiState::enter(machine, new,
 * prev). tm_force_state() needs it to drive a transition itself. */
static uint32_t g_ui_machine = 0;
/* TM_SKIP_INTRO=1 (launcher option): skip the boot legal screens (Sony,
 * Santa Monica, Eat Sleep Play, Havok, ...), about 30 s. Every UiLegal_* state
 * times itself from two floats it sets in onEnter: UiLegal_2..havok keep the
 * duration at +0x80 and the start time at +0x84 (update leaves when
 * now - start > duration); UiLegal_1 uses +0x80 as a first-update flag and
 * +0x84 as the duration. Zeroing both before each update makes any of them
 * move on at its next frame, through the game's own transition. The intro
 * movie after them is already skipped by its own guards. */
static uint32_t g_skip_legal_state = 0;
static bool tm_skip_intro_on(void)
{
    static int on = -1;
    if (on < 0) { const char* e = getenv("TM_SKIP_INTRO"); on = (e && e[0] != '0') ? 1 : 0; }
    return on != 0;
}
void func_005BA908(ppu_context* ctx)
{
    g_ui_machine = (uint32_t)ctx->gpr[3];
    if (tm_skip_intro_on()) {
        const uint32_t st = (uint32_t)ctx->gpr[4];
        const uint32_t vt = st ? vm_read32(st) : 0;
        const uint32_t d3 = vt ? vm_read32(vt + 12) : 0;   /* slot 3 = onEnter descriptor */
        const uint32_t on_enter = d3 ? vm_read32(d3) : 0;
        g_skip_legal_state = (on_enter >= TM_LEGAL_ENTER_LO && on_enter <= TM_LEGAL_ENTER_HI) ? st : 0;
        if (g_skip_legal_state) {
            fprintf(stderr, "[skip-intro] legal screen 0x%08X (onEnter 0x%06X) skipped\n", st, on_enter);
            fflush(stderr);
        }
    }
    if (tm_trace_on()) {
        const uint32_t st = (uint32_t)ctx->gpr[4];
        const uint32_t vt = st ? vm_read32(st) : 0;
        fprintf(stderr, "[trace] UiState::enter state=0x%08X vtable=0x%08X [", st, vt);
        /* The vtable holds PPC64 function descriptors, so the slot value is
         * not the code address -- dereference it to get the entry point, which
         * is what names the state against the lifted functions. */
        for (uint32_t i = 0; i < 10 && vt; i++) {
            const uint32_t d = vm_read32(vt + i * 4);
            fprintf(stderr, " %08X", d ? vm_read32(d) : 0);
        }
        fprintf(stderr, " ]\n");
    }
    tm_trace("UiState::enter", func_005BA908_lifted, ctx);
}
/* TM_FORCESTATE=<vtable hex>[,seconds] drives the state machine into the state
 * built on that vtable. Two of them reach WorldLoader::loadCinema and so the
 * campaign intro movies: 0x00CEF810 (onEnter 0x004822E8) and 0x00CF1420
 * (onEnter 0x004D30D8). The menu cannot be operated yet -- it renders black and
 * takes no pad input -- so this is the only way to exercise the movie path.
 * The transition is issued from inside UiState::update so it happens on the UI
 * thread with a live stack, and that update is skipped for the one frame. */
static uint32_t tm_find_state(uint32_t vt)
{
    for (uint32_t a = 0x17E00000u; a < 0x18400000u; a += 4)
        if (vm_read32(a) == vt) return a;
    return 0;
}

/* TM_FORCESTATE=list prints every UI state object that actually exists. Only
 * some of the 93 vtables in the image are ever instantiated, so forcing one by
 * vtable finds nothing unless the title built it. A UI state is recognisable
 * without knowing its class: vtable slot 4 always resolves to 0x005CB92C. */
static void tm_list_states(void)
{
    int n = 0;
    for (uint32_t a = 0x17E00000u; a < 0x18400000u; a += 4) {
        const uint32_t vt = vm_read32(a);
        if (vt < TM_UI_VT_LO || vt >= TM_UI_VT_HI || (vt & 3)) continue;
        const uint32_t d4 = vm_read32(vt + 16);
        if (d4 < 0x00E00000u || d4 >= 0x00F80000u) continue;
        if (vm_read32(d4) != TM_UISTATE_SLOT4) continue;
        const uint32_t d3 = vm_read32(vt + 12), d0 = vm_read32(vt + 0);
        fprintf(stderr, "[states] obj=0x%08X vtable=0x%08X onEnter=0x%06X update=0x%06X\n",
                a, vt, d3 ? vm_read32(d3) : 0, d0 ? vm_read32(d0) : 0);
        n++;
    }
    fprintf(stderr, "[states] %d live UI state objects\n", n);
    fflush(stderr);
}

extern "C" void ps3_indirect_call(ppu_context* ctx);
static uint32_t g_forced_state = 0;

static bool tm_force_state(ppu_context* ctx)
{
    static int armed = -1;
    static uint32_t vt = 0, secs = 150;
    static int done = 0;
    if (armed < 0) {
        const char* e = getenv("TM_FORCESTATE");
        armed = e ? 1 : 0;
        if (e) { vt = (uint32_t)strtoul(e, nullptr, 16);
                 const char* c = strchr(e, 44);
                 if (c) secs = (uint32_t)strtoul(c + 1, nullptr, 0); }
    }
    static clock_t t0 = 0;
    if (!t0) t0 = clock();   /* runs even without TM_FORCESTATE */
    const uint32_t el = t0 ? (uint32_t)((clock() - t0) / CLOCKS_PER_SEC) : 0;

    if (armed && !done && g_ui_machine && el >= secs) {
        done = 1;
        { const char* e = getenv("TM_FORCESTATE");
          if (e && strcmp(e, "list") == 0) { tm_list_states(); return false; } }
        const uint32_t st = tm_find_state(vt);
        g_forced_state = st;
        fprintf(stderr, "[forcestate] vtable 0x%08X -> state 0x%08X (machine 0x%08X)\n",
                vt, st, g_ui_machine);
        fflush(stderr);
        if (st) {
            ctx->gpr[3] = g_ui_machine;
            ctx->gpr[4] = st;
            ctx->gpr[5] = 0;
            func_005BA908_lifted(ctx);
            return true;
        }
    }

    /* TM_FORCECALL=<guest address>[,seconds] then invokes that function on the
     * state object -- the campaign select screen stores the chosen character in
     * its own fields, so its "select" handler (0x0048266C) needs nothing but
     * `this` to start the campaign and, with it, the intro cinematic. */
    static int carmed = -1;
    static uint32_t cfn = 0, csecs = 0;
    static int cdone = 0;
    if (carmed < 0) {
        const char* e = getenv("TM_FORCECALL");
        carmed = e ? 1 : 0;
        if (e) { cfn = (uint32_t)strtoul(e, nullptr, 16);
                 const char* c = strchr(e, 44);
                 csecs = c ? (uint32_t)strtoul(c + 1, nullptr, 0) : secs + 10; }
    }
    if (carmed && !cdone && g_forced_state && el >= csecs) {
        cdone = 1;
        fprintf(stderr, "[forcecall] 0x%08X(this=0x%08X)\n", cfn, g_forced_state);
        fflush(stderr);
        ctx->gpr[3] = g_forced_state;
        ctx->gpr[4] = 0;
        ctx->ctr = cfn;
        ps3_indirect_call(ctx);
        return true;
    }

    /* TM_FORCEWORLD=<seconds> runs the transition the movie itself performs
     * when it finishes. func_001DB6B8 (the movie object's update) ends with
     *
     *     if (*(u8*)0x00F3810C) func_0010EC08(*(u32*)0x00F4A248);
     *     else                  func_0010EB0C(*(u32*)0x00F4A248);
     *
     * and func_0010EB0C is the only caller of WorldLoader::loadGame, which is
     * what loads the world whose script is attractModeScript. The intro is
     * 565 MB and cannot be played to its end here, so the movie never reaches
     * this by itself. */
    static int warmed = -1;
    static uint32_t wsecs = 0;
    static int wdone = 0;
    if (warmed < 0) {
        const char* e = getenv("TM_FORCEWORLD");
        warmed = e ? 1 : 0;
        wsecs = e ? (uint32_t)strtoul(e, nullptr, 0) : 0;
    }
    if (warmed && !wdone && el >= wsecs) {
        wdone = 1;
        const uint32_t mgr  = vm_read32(TM_WORLD_MGR);
        const uint32_t flag = vm_read8(TM_WORLD_FLAG);
        /* TM_FORCEWORLD=<secs>,game takes the loadGame branch whatever the flag
         * says. The byte at 0x00F3810C selects "back to the UI" (0x0010EC08)
         * over "load the next world" (0x0010EB0C), and it reads 1 at the menu,
         * so honouring it just reloads the shell. */
        const char* wa = getenv("TM_FORCEWORLD");
        const int want_game = wa && strstr(wa, "game") != nullptr;
        const uint32_t fn   = (flag && !want_game) ? TM_FN_TO_UI : TM_FN_NEXT_WORLD;
        fprintf(stderr, "[forceworld] flag=%u -> func_%08X(0x%08X)\n", flag, fn, mgr);
        fflush(stderr);
        /* func_0010EB0C switches on a level type at mgr+0x5454 and only reaches
         * WorldLoader::loadGame for 1, 4 or 6 -- anything else returns without
         * loading. At the menu it holds none of those, so set one first.
         * TM_FORCEWORLD=<secs>,game,<n> picks it; default 1. */
        if (mgr) {
            if (want_game) {
                uint32_t lt = 1;
                const char* c = wa ? strrchr(wa, 44) : nullptr;
                if (c && c[1] >= '0' && c[1] <= '9') lt = (uint32_t)strtoul(c + 1, nullptr, 0);
                fprintf(stderr, "[forceworld] levelType %u -> %u, gate 0x%08X=%u\n",
                        vm_read32(mgr + 0x5454), lt, TM_LEVEL_GATE, vm_read32(TM_LEVEL_GATE));
                vm_write32(mgr + 0x5454, lt);
            }
            /* TM_FORCEWORLD=<secs>,direct skips the dispatcher entirely and
             * calls WorldLoader::loadGame(0x00F01FC8) -- the exact call
             * func_0010EB0C makes on its first branch. Going through the
             * dispatcher depends on a level type that the menu does not hold
             * and that func_003C2AD4 may rewrite before it is read. */
            /* TM_FORCEWORLD=<secs>,attract loads the world whose script is
             * AttractModeScript. WorldLoader::loadGame takes a script *factory*
             * -- the 0x00F01FC8 the game passes is a PPC64 function descriptor
             * in .opd (entry 0x002B8F38), not a world name -- so the attract
             * world is the same call with the descriptor of
             * AttractModeScript::create (func_000120C4) at 0x00EFD8A8. */
            if (wa && strstr(wa, "attract")) {
                fprintf(stderr, "[forceworld] WorldLoader::loadGame(0x00EFD8A8)"
                                " = AttractModeScript::create\n");
                fflush(stderr);
                ctx->gpr[3] = TM_OPD_ATTRACT;
                ctx->ctr = TM_FN_LOADGAME;
                ps3_indirect_call(ctx);
                return true;
            }
            if (wa && strstr(wa, "direct")) {
                fprintf(stderr, "[forceworld] direct WorldLoader::loadGame(0x00F01FC8)\n");
                fflush(stderr);
                ctx->gpr[3] = TM_OPD_SCRIPT;
                ctx->ctr = TM_FN_LOADGAME;
                ps3_indirect_call(ctx);
                return true;
            }
            ctx->gpr[3] = mgr;
            ctx->ctr = fn;
            ps3_indirect_call(ctx);
            return true;
        }
    }
    return false;
}

#if defined(TM_TITLE_BCES01400)
/* The story's results screen, update(this). It posts the score to a ranking server that no
 * longer exists, then opens "Attempt to Record Score To Ranking Server Failed" and shows a
 * line about it. Its requests are at +0xEC, +0xF0 and +0xF4 (-1 = none), their state (4 =
 * failed) and error in 16-byte entries. 0x8002A423 is an error the title itself passes over
 * without a word. The four lines about the ranking are the texts of the widget at +0xD0.
 * TM_RANK_MSG=1 leaves everything as it was. */
void func_004D4780_lifted(ppu_context* ctx);
extern "C" void tm_records_story(ppu_context* ctx, uint32_t menu);      /* src/records.cpp */
void func_004D4780(ppu_context* ctx)
{
    static const bool show = [] { const char* e = getenv("TM_RANK_MSG"); return e && atoi(e) != 0; }();
    const uint32_t menu = (uint32_t)ctx->gpr[3];
    if (!show && menu)
        for (uint32_t o = 0xEC; o <= 0xF4; o += 4) {
            const uint32_t i = vm_read32(menu + o), e = 0x011DB498u + 16 * i;
            if (i < 32 && vm_read32(e + 0x4DB0) == 4) vm_write32(e + 0x4DB4, 0x8002A423u);
        }
    if (!show) tm_records_story(ctx, menu);
    func_004D4780_lifted(ctx);
    if (show || !menu) return;
    const uint32_t lines = vm_read32(menu + 0xD0), list = lines ? vm_read32(lines + 0x18) : 0;
    for (int k = 0; list && k < 4; k++) {
        const uint32_t w = vm_read32(list + 4 * k);
        for (uint32_t o = 2; w && o <= 6; o += 2) vm_write16(w + o, (uint16_t)(vm_read16(w + o) | 4));   /* hidden, as 0x5BD9E8 does it */
    }
}
#endif

extern "C" void tm_menu_mouse_manager(uint32_t mgr);   /* src/menu_mouse.cpp */
extern "C" void tm_menu_mouse_rows(ppu_context* ctx, uint32_t mgr);
void func_005BB358(ppu_context* ctx)
{ if (tm_force_state(ctx)) return;
  const uint32_t mgr = (uint32_t)ctx->gpr[3];
  if (g_skip_legal_state) {   /* TM_SKIP_INTRO: end the legal screen now */
      vm_write32(g_skip_legal_state + 0x80, 0);
      vm_write32(g_skip_legal_state + 0x84, 0);
  }
  static int n = 0;
  if (tm_trace_on() && (n++ < 4 || tm_trace_verbose())) tm_trace("UiState::update", func_005BB358_lifted, ctx);
  else func_005BB358_lifted(ctx);
  tm_menu_mouse_rows(ctx, mgr); tm_menu_mouse_manager(mgr); }
void func_005CAEA0(ppu_context* ctx) { tm_trace("UiState::setTimer", func_005CAEA0_lifted, ctx); }
/* The state the machine enters straight after UiLegal_4 and leaves again for
 * the main menu. It calls into the 0x006Axxxx MoviePlayer, which is where
 * the intro video lives -- so this is where the movie is meant to start
 * and where it gives up. update() is per frame, so it is capped. */
void func_004AA780_lifted(ppu_context* ctx);
void func_004AAA98_lifted(ppu_context* ctx);
void func_006AD8E8_lifted(ppu_context* ctx);
void func_006ADA38_lifted(ppu_context* ctx);
void func_004B6270_lifted(ppu_context* ctx);
void func_004B6580_lifted(ppu_context* ctx);
/* IntroMovie::onEnter guards the movie on three reads before it will start one:
 *
 *     p = *(u32*)0x00F42288;        if (!p) skip
 *     q = *(u32*)(p + 0x3AB8);      if (!q) skip
 *     b = *(u8 *)0x0120AC25;        if (!b) skip
 *
 * It takes the skip branch and falls straight through to the main menu, so
 * printing all three says which one is zero. */
void func_004AA780(ppu_context* ctx)
{
    const uint32_t p = vm_read32(TM_INTRO_P);
    const uint32_t q = p ? vm_read32(p + TM_INTRO_Q_OFF) : 0;
    const uint32_t b = vm_read8(TM_INTRO_B);
    fprintf(stderr, "[intro] guards: [0x00F42288]=0x%08X  +0x3AB8=0x%08X  "
                    "[0x0120AC25]=%u  -> %s\n", p, q, b,
            (p && q && b) ? "plays" : "SKIPPED");
    fflush(stderr);
    tm_trace("IntroMovie::onEnter", func_004AA780_lifted, ctx);
}
void func_004AAA98(ppu_context* ctx)
{ static int n = 0;
  if (tm_trace_on() && (n++ < 6 || tm_trace_verbose())) tm_trace("IntroMovie::update", func_004AAA98_lifted, ctx);
  else func_004AAA98_lifted(ctx); }
void func_006AD8E8(ppu_context* ctx) { tm_trace("MoviePlayer::a", func_006AD8E8_lifted, ctx); }
void func_006ADA38(ppu_context* ctx) { tm_trace("MoviePlayer::b", func_006ADA38_lifted, ctx); }
void func_004AA5D8_lifted(ppu_context* ctx);
/* Called from IntroMovie::update once its timer expires, as (7, 0x00CBECA0).
 * If that pointer is a movie name this is the call that should start one. */
void func_004AA5D8(ppu_context* ctx)
{
    if (tm_trace_on()) {
        char b[128];
        fprintf(stderr, "[trace] introTail(%d, 0x%08X '%s')\n", (int)ctx->gpr[3],
                (uint32_t)ctx->gpr[4], tm_gstr((uint32_t)ctx->gpr[4], b, sizeof b));
        fflush(stderr);
    }
    func_004AA5D8_lifted(ctx);
}
extern "C" uint32_t tm_key_prompt_text(uint32_t ea);   /* src/key_prompts.cpp */
void func_0034F060_lifted(ppu_context* ctx);
uint32_t tm_online_room_text(ppu_context* ctx);   /* src/online_people.cpp */
uint32_t tm_main_menu_text(ppu_context* ctx);     /* src/main_menu.cpp */
uint32_t tm_our_car_text(uint32_t table, uint32_t id);      /* src/our_cars.cpp */
/* stringTable::get(table, id). IntroMovie::onEnter asks it for ids 0x400 and
 * 0x401 and hands both to Movie::c, which is what would name the file to play.
 * Both come back empty, so print the id, the returned pointer and its first
 * bytes to see whether the table is unpopulated or the lookup misses. */
void func_0034F060(ppu_context* ctx)
{
    const uint32_t tbl = (uint32_t)ctx->gpr[3], id = (uint32_t)ctx->gpr[4];
#if defined(_WIN32) && defined(TM_TITLE_BCES01400)
    if (const uint32_t t = tm_online_room_text(ctx)) { ctx->gpr[3] = t; return; }      /* place and ping in a room */
    if (const uint32_t t = tm_main_menu_text(ctx)) { ctx->gpr[3] = t; return; }
    if (const uint32_t t = tm_our_car_text(tbl, id)) { ctx->gpr[3] = t; return; }
#endif
    func_0034F060_lifted(ctx);
    ctx->gpr[3] = tm_key_prompt_text((uint32_t)ctx->gpr[3]);   /* key names while the keyboard plays */
    if (tm_trace_on()) {
        const uint32_t r = (uint32_t)ctx->gpr[3];
        char sb[64]; char hex[64] = {0};
        for (int i = 0; i < 8 && r; i++) {
            const uint32_t w = vm_read32((r + i) & ~3u);
            snprintf(hex + i * 3, 4, "%02X ",
                     (unsigned)((w >> ((3 - ((r + i) & 3)) * 8)) & 0xFF));
        }
        fprintf(stderr, "[trace] strTable(0x%08X, 0x%X) = 0x%08X '%s' [%s]\n",
                tbl, id, r, tm_gstr(r, sb, sizeof sb), hex);
        fflush(stderr);
    }
}

/* The last call IntroMovie::onEnter makes, with two heap pointers that look
 * like strings -- if this is "play this movie", they name it. */
void func_004B6270(ppu_context* ctx)
{
    if (tm_trace_on()) {
        char a[128], b[128];
        fprintf(stderr, "[trace] Movie::c('%s', '%s') from 0x%08X\n",
                tm_gstr((uint32_t)ctx->gpr[4], a, sizeof a),
                tm_gstr((uint32_t)ctx->gpr[5], b, sizeof b), (uint32_t)ctx->lr - 4);
    }
    tm_trace("Movie::c", func_004B6270_lifted, ctx);
}
void func_004B6580(ppu_context* ctx) { tm_trace("Movie::d", func_004B6580_lifted, ctx); }



void func_006AC648(ppu_context* ctx) { tm_trace("MoviePlayer::openFile", func_006AC648_lifted, ctx); }
/* The chain that would actually play an intro: the ArchiveLoader building the
 * movies path from "%smovies", the attract script, the id->filename table
 * holding c1.avi/ep_1.avi/..., and the one caller of MoviePlayer::openFile.
 * Whichever of these never runs is where the intro is lost. */
void func_0036255C_lifted(ppu_context* ctx);
void func_000120C4_lifted(ppu_context* ctx);
void func_00059F6C_lifted(ppu_context* ctx);
void func_001DB604_lifted(ppu_context* ctx);
void func_0036255C(ppu_context* ctx) { tm_trace("ArchiveLoader::moviesPath", func_0036255C_lifted, ctx); }
void func_000120C4(ppu_context* ctx) { tm_trace("attractScript", func_000120C4_lifted, ctx); }
void func_00059F6C(ppu_context* ctx) { tm_trace("movieNameForId", func_00059F6C_lifted, ctx); }
void func_00799B5C_lifted(ppu_context* ctx);
void func_00799B5C(ppu_context* ctx) { tm_trace("movie video-stream path", func_00799B5C_lifted, ctx); }
void func_001DB604(ppu_context* ctx) { tm_trace("playMovieFile", func_001DB604_lifted, ctx); }
void func_002B8F38_lifted(ppu_context* ctx);
void func_002B8F38(ppu_context* ctx) { tm_trace("scriptFactory", func_002B8F38_lifted, ctx); }
void func_0020C7F8_lifted(ppu_context* ctx);
void func_0020C7F8(ppu_context* ctx) { tm_trace("world::0020C7F8", func_0020C7F8_lifted, ctx); }
void func_003A82C8_lifted(ppu_context* ctx);
/* The world constructor. It receives the world's script factory in r9 --
 * WorldLoader::loadGame stores that pointer at +0x3F8 and func_0020C7F8 passes
 * it straight through. TM_ATTRACT=<n> substitutes the descriptor of
 * AttractModeScript::create (func_000120C4, .opd entry 0x00EFD8A8) on the nth
 * world construction, so the world is built with the attract script instead of
 * whatever it was going to use. */
void func_003A82C8(ppu_context* ctx)
{
    static int want = -1;
    if (want < 0) { const char* e = getenv("TM_ATTRACT"); want = e ? atoi(e) : 0; }
    if (want) {
        static int n = 0;
        n++;
        if (n >= want) {
            fprintf(stderr, "[attract] world ctor #%d: factory 0x%08X -> 0x00EFD8A8\n",
                    n, (uint32_t)ctx->gpr[9]);
            fflush(stderr);
            ctx->gpr[9] = TM_OPD_ATTRACT;
        }
    }
    tm_trace("world::003A82C8", func_003A82C8_lifted, ctx);
}
void func_0079A634_lifted(ppu_context* ctx);
/* The movie video stream. It returns 155 without decoding whenever
 * *(this+0xC0) -- the vdec handle -- is zero. */
void func_0079A634(ppu_context* ctx)
{
    tm_trace("vid::0079A634", func_0079A634_lifted, ctx);
}
void func_00799EF0_lifted(ppu_context* ctx);
void func_00799EF0(ppu_context* ctx) { tm_trace("vid::00799EF0", func_00799EF0_lifted, ctx); }
void func_0079A1D8_lifted(ppu_context* ctx);
void func_0079A1D8(ppu_context* ctx) { tm_trace("vid::0079A1D8", func_0079A1D8_lifted, ctx); }
void func_009B2574_lifted(ppu_context* ctx);
/* The cinema load hangs here. func_00606CE4 calls this at 0x00606ED4 right
 * after naming the bank "shell", so this is the BRB audio bank unload, and it
 * waits on a mixer that runs as a SPURS job whose PM was never lifted. A movie
 * does not need the shell bank torn down, so TM_SKIP_BANKUNLOAD=1 returns
 * success without doing it, to see what the load does next.
 * Off by default since the mixer runs: the unload finishes now. Skipping it left
 * the shell bank in BRB's bank list while the next car bank was loaded over it;
 * that cut the list there, and sounds asked for by name in the banks behind it
 * (weapons, global: Outlaw's siren, Sweet Tooth's jingle and robot) never played. */
void func_009B2574(ppu_context* ctx)
{
    static int skip = -1;
    if (skip < 0) { const char* e = getenv("TM_SKIP_BANKUNLOAD"); skip = e && *e != '0'; }
    if (skip) {
        static int n = 0;
        if (n++ < 4) { fprintf(stderr, "[skip] bank unload 0x009B2574(0x%08X)\n",
                               (uint32_t)ctx->gpr[3]); fflush(stderr); }
        ctx->gpr[3] = 0;
        return;
    }
    { static int n = 0;
      if (n++ < 12) { fprintf(stderr, "[brb-list] unload 0x%08X\n", (uint32_t)ctx->gpr[3]); fflush(stderr); } }
    tm_trace("cw::009B2574", func_009B2574_lifted, ctx);
}
/* BRB's list append (func_009BBFB8, r3 = node, r4 = &head): clears
 * node->next (+0x30), walks to the tail through func_009B3F68 and links the node
 * there. Appending a node that is ALREADY in the list makes it point at itself,
 * and the next append walks the cycle forever. TM_SKIP_BANKUNLOAD leaves the
 * shell bank registered, so reloading shell re-appended it and the match load
 * hung registering "hsemi" with the main thread spinning here. Skip a node
 * that is already present; everything else goes through untouched. */
void func_009BBFB8_lifted(ppu_context* ctx);
extern "C" PPU_THREAD_LOCAL void (*g_trampoline_fn)(void*);
void func_009BBFB8(ppu_context* ctx)
{
    const uint32_t node = (uint32_t)ctx->gpr[3], headp = (uint32_t)ctx->gpr[4];
    const uint64_t lr = ctx->lr;
    uint32_t n = headp ? vm_read32(headp) : 0;
    int steps = 0;
    for (; n && steps < 100000; steps++) {
        if (n == node) {
            static int k = 0;
            if (k++ < 8) { fprintf(stderr, "[brb-list] 0x%08X already listed -- not re-appended\n", node); fflush(stderr); }
            ctx->lr = lr;
            return;
        }
        if (!vm_read32(n + 0x30)) break;
        ctx->gpr[3] = n;
        func_009B3F68(ctx);
        while (g_trampoline_fn) { void (*tf)(void*) = g_trampoline_fn; g_trampoline_fn = 0; tf((void*)ctx); }
        n = (uint32_t)ctx->gpr[3];
    }
    ctx->gpr[3] = node; ctx->gpr[4] = headp; ctx->lr = lr;
    { static int k = 0;
      if (k++ < 60) { fprintf(stderr, "[brb-list] append 0x%08X to list 0x%08X, %d there\n", node, headp, n ? steps + 1 : 0); fflush(stderr); } }
    func_009BBFB8_lifted(ctx);
}
/* TEMP diag: how far the BRB driver gets each tick. */
static volatile long g_brb_cb, g_brb_proc, g_brb_poll, g_brb_poll_done;
void func_009CF718_lifted(ppu_context* ctx);
/* TM_BRB_SILENT=1: the BRB driver's per-block callback returns without mixing.
 * Its mixing waits on WWS SPU jobs that never report completion, and it takes
 * BRB's global lock first, so the driver thread blocked mid-callback HOLDING
 * that lock -- every later BRB call (bank unload, bank allocation) then waited
 * on it forever. Silent audio, but the rest of BRB's bookkeeping proceeds.
 * ponytail: stand-in until the WWS job completion path is fixed. */
/* Under TM_BRB_SILENT no voice is ever serviced, so a bank never becomes
 * free to unload by the driver's hand and CommonBank::Unload sleep-polls here
 * forever. Nothing reads those voices; report the bank free. */
void func_009BBE60_lifted(ppu_context* ctx);
void func_009BBE60(ppu_context* ctx)
{
    static int silent = -1;
    if (silent < 0) silent = getenv("TM_BRB_SILENT") ? 1 : 0;
    if (silent) { ctx->gpr[3] = 1; return; }
    func_009BBE60_lifted(ctx);
}
/* TM_BRB_PARK=1: under TM_BRB_SILENT the driver has nothing to do, and with mixing skipped its
 * loop spins reading fields of objects mixing would have set up (145 M null
 * reads in ten minutes). Park the thread instead. */
void func_009D7B08_lifted(ppu_context* ctx);
void func_009D7B08(ppu_context* ctx)
{
    static int silent = -1;
    if (silent < 0) silent = getenv("TM_BRB_PARK") ? 1 : 0;
    if (silent) { for (;;) std::this_thread::sleep_for(std::chrono::seconds(1)); }
    func_009D7B08_lifted(ctx);
}
void func_009CF718(ppu_context* ctx)
{
    static int silent = -1;
    if (silent < 0) silent = getenv("TM_BRB_SILENT") ? 1 : 0;
    g_brb_cb++;
    if (silent) { ctx->gpr[3] = 0; return; }
    func_009CF718_lifted(ctx);
}
void func_009D9590_lifted(ppu_context* ctx);
void func_009D9590(ppu_context* ctx) { g_brb_proc++; func_009D9590_lifted(ctx); }
void func_009D4200_lifted(ppu_context* ctx);
void func_009D4200(ppu_context* ctx) { g_brb_poll++; func_009D4200_lifted(ctx); g_brb_poll_done++; }
extern "C" void tm_brb_counters_tick(void)
{
    static int tk = 0;
    if (!getenv("TM_BRBDRV") || (tk++ % 60)) return;
    fprintf(stderr, "[brbcnt] cb=%ld proc=%ld poll=%ld poll_done=%ld\n",
            g_brb_cb, g_brb_proc, g_brb_poll, g_brb_poll_done);
    fflush(stderr);
}
void func_009B2784_lifted(ppu_context* ctx);
void func_009B2784(ppu_context* ctx) { tm_trace("cw::009B2784", func_009B2784_lifted, ctx); }
void func_00606F78_lifted(ppu_context* ctx);
void func_00606F78(ppu_context* ctx) { tm_trace("cw::00606F78", func_00606F78_lifted, ctx); }
void func_00606CE4_lifted(ppu_context* ctx);
void func_00606CE4(ppu_context* ctx) { tm_trace("cw::00606CE4", func_00606CE4_lifted, ctx); }
void func_0036168C_lifted(ppu_context* ctx);
void func_0036168C(ppu_context* ctx) { tm_trace("cw::0036168C", func_0036168C_lifted, ctx); }
void func_00361750_lifted(ppu_context* ctx);
void func_00361750(ppu_context* ctx) { tm_trace("cw::00361750", func_00361750_lifted, ctx); }
void func_005F8FF4_lifted(ppu_context* ctx);
void func_005F8FF4(ppu_context* ctx) { tm_trace("cw::005F8FF4", func_005F8FF4_lifted, ctx); }
void func_00606B6C_lifted(ppu_context* ctx);
void func_00606B6C(ppu_context* ctx) { tm_trace("cw::00606B6C", func_00606B6C_lifted, ctx); }
void func_00607670_lifted(ppu_context* ctx);
void func_00607670(ppu_context* ctx) { tm_trace("cw::00607670", func_00607670_lifted, ctx); }
void func_0060E500_lifted(ppu_context* ctx);
void func_0060E500(ppu_context* ctx) { tm_trace("cw::0060E500", func_0060E500_lifted, ctx); }
void func_00617730_lifted(ppu_context* ctx);
void func_00617730(ppu_context* ctx) { tm_trace("cw::00617730", func_00617730_lifted, ctx); }
void func_007675D0_lifted(ppu_context* ctx);
void func_007675D0(ppu_context* ctx) { tm_trace("cw::007675D0", func_007675D0_lifted, ctx); }
void func_0076B66C_lifted(ppu_context* ctx);
void func_0076B66C(ppu_context* ctx) { tm_trace("cw::0076B66C", func_0076B66C_lifted, ctx); }
void func_004BDA30_lifted(ppu_context* ctx);
void func_004BDA30(ppu_context* ctx) { tm_trace("cw::004BDA30", func_004BDA30_lifted, ctx); }
void func_00681630_lifted(ppu_context* ctx);
void func_00681630(ppu_context* ctx) { tm_trace("cw::00681630", func_00681630_lifted, ctx); }
void func_005A0AA0_lifted(ppu_context* ctx);
void func_005A0AA0(ppu_context* ctx) { tm_trace("cw::005A0AA0", func_005A0AA0_lifted, ctx); }
void func_005A9034_lifted(ppu_context* ctx);
void func_005A9034(ppu_context* ctx) { tm_trace("cw::005A9034", func_005A9034_lifted, ctx); }
void func_005A92A0_lifted(ppu_context* ctx);
void func_005A92A0(ppu_context* ctx) { tm_trace("cw::005A92A0", func_005A92A0_lifted, ctx); }
void func_006A1FC8_lifted(ppu_context* ctx);
void func_006A1FC8(ppu_context* ctx) { tm_trace("cw::006A1FC8", func_006A1FC8_lifted, ctx); }
void func_001111EC_lifted(ppu_context* ctx);
void func_001111EC(ppu_context* ctx) { tm_trace("cw::001111EC", func_001111EC_lifted, ctx); }
void func_003C00FC_lifted(ppu_context* ctx);
void func_003C00FC(ppu_context* ctx) { tm_trace("cw::003C00FC", func_003C00FC_lifted, ctx); }
void func_006107E8_lifted(ppu_context* ctx);
void func_006107E8(ppu_context* ctx) { tm_trace("cw::006107E8", func_006107E8_lifted, ctx); }
void func_005B1D64_lifted(ppu_context* ctx);
void func_005B1D64(ppu_context* ctx) { tm_trace("cw::005B1D64", func_005B1D64_lifted, ctx); }
void func_000CBC3C_lifted(ppu_context* ctx);
void func_000CBC3C(ppu_context* ctx) { tm_trace("cw::000CBC3C", func_000CBC3C_lifted, ctx); }
void func_003499E0_lifted(ppu_context* ctx);
void func_003499E0(ppu_context* ctx) { tm_trace("cw::003499E0", func_003499E0_lifted, ctx); }
void func_003A87C4_lifted(ppu_context* ctx);
/* The cinema world setup hangs here, at the virtual call on *(this+0x144)
 * slot 5. Resolve and print that target so the hang has a guest address. */
void func_003A87C4(ppu_context* ctx)
{
    const uint32_t self = (uint32_t)ctx->gpr[3];
    const uint32_t obj  = self ? vm_read32(self + 0x144) : 0;
    const uint32_t vt   = obj ? vm_read32(obj) : 0;
    const uint32_t desc = vt ? vm_read32(vt + 0x14) : 0;
    fprintf(stderr, "[cinema] this=0x%08X *(+0x144)=0x%08X vtable=0x%08X"
                    " slot5=0x%08X -> 0x%08X\n",
            self, obj, vt, desc, desc ? vm_read32(desc) : 0);
    fflush(stderr);
    tm_trace("cin::003A87C4", func_003A87C4_lifted, ctx);
}
void func_003A9050_lifted(ppu_context* ctx);
void func_003A9050(ppu_context* ctx) { tm_trace("cin::003A9050", func_003A9050_lifted, ctx); }
void func_003AA034_lifted(ppu_context* ctx);
void func_003AA034(ppu_context* ctx) { tm_trace("cin::003AA034", func_003AA034_lifted, ctx); }
void func_003BE230_lifted(ppu_context* ctx);
void func_003BE230(ppu_context* ctx) { tm_trace("cin::003BE230", func_003BE230_lifted, ctx); }
void func_003BE810_lifted(ppu_context* ctx);
void func_003BE810(ppu_context* ctx) { tm_trace("cin::003BE810", func_003BE810_lifted, ctx); }
void func_004DDCE0_lifted(ppu_context* ctx);
void func_004DDCE0(ppu_context* ctx) { tm_trace("cin::004DDCE0", func_004DDCE0_lifted, ctx); }
void func_004DDD04_lifted(ppu_context* ctx);
void func_004DDD04(ppu_context* ctx) { tm_trace("cin::004DDD04", func_004DDD04_lifted, ctx); }
void func_004DDFD0_lifted(ppu_context* ctx);
void func_004DDFD0(ppu_context* ctx) { tm_trace("cin::004DDFD0", func_004DDFD0_lifted, ctx); }
void func_00667DF8_lifted(ppu_context* ctx);
void func_00667DF8(ppu_context* ctx) { tm_trace("cin::00667DF8", func_00667DF8_lifted, ctx); }
void func_00669F8C_lifted(ppu_context* ctx);
void func_00669F8C(ppu_context* ctx) { tm_trace("cin::00669F8C", func_00669F8C_lifted, ctx); }
void func_003C24B4_lifted(ppu_context* ctx);
void func_003C24B4(ppu_context* ctx) { tm_trace("setup::003C24B4", func_003C24B4_lifted, ctx); }
void func_003A8A20_lifted(ppu_context* ctx);
void func_003A8A20(ppu_context* ctx) { tm_trace("setup::003A8A20", func_003A8A20_lifted, ctx); }
void func_004DCB4C_lifted(ppu_context* ctx);
void func_004DCB4C(ppu_context* ctx) { tm_trace("setup::004DCB4C", func_004DCB4C_lifted, ctx); }
void func_003A78C8_lifted(ppu_context* ctx);
void func_003A78C8(ppu_context* ctx) { tm_trace("setup::003A78C8", func_003A78C8_lifted, ctx); }
void func_003622B0_lifted(ppu_context* ctx);
void func_003622B0(ppu_context* ctx) { tm_trace("setup::003622B0", func_003622B0_lifted, ctx); }
void func_0005A028_lifted(ppu_context* ctx);
void func_0005A028(ppu_context* ctx) { tm_trace("avi::0005A028", func_0005A028_lifted, ctx); }
void func_0005A82C_lifted(ppu_context* ctx);
void func_0005A82C(ppu_context* ctx) { tm_trace("avi::0005A82C", func_0005A82C_lifted, ctx); }
void func_003D40E0_lifted(ppu_context* ctx);
void func_003D40E0(ppu_context* ctx) { tm_trace("avi::003D40E0", func_003D40E0_lifted, ctx); }
void func_003D7BE0_lifted(ppu_context* ctx);
void func_003D7BE0(ppu_context* ctx) { tm_trace("avi::003D7BE0", func_003D7BE0_lifted, ctx); }
void func_003F1AF0_lifted(ppu_context* ctx);
void func_003F1AF0(ppu_context* ctx) { tm_trace("avi::003F1AF0", func_003F1AF0_lifted, ctx); }
void func_003F33D0_lifted(ppu_context* ctx);
void func_003F33D0(ppu_context* ctx) { tm_trace("avi::003F33D0", func_003F33D0_lifted, ctx); }
void func_0066DD48_lifted(ppu_context* ctx);
extern "C" void tm_camera_lens(uint32_t cam);      /* src/wide_view.cpp */
void func_0066DD48(ppu_context* ctx) { const uint32_t cam = (uint32_t)ctx->gpr[3]; tm_trace("avi::0066DD48", func_0066DD48_lifted, ctx); tm_camera_lens(cam); }
void func_002997B8_lifted(ppu_context* ctx);
void func_002997B8(ppu_context* ctx) { tm_trace("avi::002997B8", func_002997B8_lifted, ctx); }
void func_0056EF3C_lifted(ppu_context* ctx);
void func_0056EF3C(ppu_context* ctx) { tm_trace("avi::0056EF3C", func_0056EF3C_lifted, ctx); }
void func_0056F7B0_lifted(ppu_context* ctx);
void func_0056F7B0(ppu_context* ctx) { tm_trace("avi::0056F7B0", func_0056F7B0_lifted, ctx); }
void func_00692924_lifted(ppu_context* ctx);
void func_00692924(ppu_context* ctx) { tm_trace("avi::00692924", func_00692924_lifted, ctx); }
void func_00693600_lifted(ppu_context* ctx);
void func_00693600(ppu_context* ctx) { tm_trace("avi::00693600", func_00693600_lifted, ctx); }
void func_00693AD0_lifted(ppu_context* ctx);
void func_00693AD0(ppu_context* ctx) { tm_trace("avi::00693AD0", func_00693AD0_lifted, ctx); }
void func_00081D88_lifted(ppu_context* ctx);
void func_00081D88(ppu_context* ctx) { tm_trace("avi::00081D88", func_00081D88_lifted, ctx); }
void func_001DB6B8_lifted(ppu_context* ctx);
void func_001DB6B8(ppu_context* ctx) { tm_trace("avi::001DB6B8", func_001DB6B8_lifted, ctx); }
void func_001DB4FC_lifted(ppu_context* ctx);
/* The constructor that installs vtable 0x00CE78E0, whose slot 0 is
 * playMovieFile. playMovieFile has no static callers -- it is only ever
 * reached through this vtable -- so whether this ctor runs says whether the
 * object that can play a movie is ever built at all. */
void func_001DB4FC(ppu_context* ctx) { tm_trace("movieObj::ctor", func_001DB4FC_lifted, ctx); }

void func_0014BCA8_lifted(ppu_context* ctx);
void func_0020C698_lifted(ppu_context* ctx);
void func_0014BCA8(ppu_context* ctx) { tm_trace("boot::seq", func_0014BCA8_lifted, ctx); }
void func_0020C698(ppu_context* ctx) { tm_trace("WorldLoader::setup", func_0020C698_lifted, ctx); }
void func_00360B90_lifted(ppu_context* ctx);
void func_00360C3C_lifted(ppu_context* ctx);
void func_00360E84_lifted(ppu_context* ctx);
void func_00360EBC_lifted(ppu_context* ctx);
void func_00360F68_lifted(ppu_context* ctx);
void func_00360F88_lifted(ppu_context* ctx);
void func_0064BA08_lifted(ppu_context* ctx);
void func_0036204C_lifted(ppu_context* ctx);
void func_00360B90(ppu_context* ctx) { tm_trace("AL::b90", func_00360B90_lifted, ctx); }
/* ArchiveLoader's open-and-read helper. r4 is the path it is after, and
 * naming the one call that returns 0 is the whole point of watching it. */
void func_00360C3C(ppu_context* ctx)
{
    char nm[192];
    if (tm_trace_on()) {
        const uint32_t a3 = (uint32_t)ctx->gpr[3];
        fprintf(stderr, "[trace] AL::c3c path=%s  arg0=0x%08X [",
                tm_gstr((uint32_t)ctx->gpr[4], nm, sizeof nm), a3);
        for (uint32_t o = 0; o < 0x20; o += 4) fprintf(stderr, " %08X", vm_read32(a3 + o));
        fprintf(stderr, " ]\n");
        /* Is the contents.dat we inflated still where the title parses it? */
        if (g_edge_dst) {
            fprintf(stderr, "[trace]   contents.dat @0x%08X:", g_edge_dst);
            for (uint32_t o = 0; o < 0x30; o += 4) fprintf(stderr, " %08X", vm_read32(g_edge_dst + o));
            fprintf(stderr, "\n");
        }
    }
    tm_trace("AL::c3c", func_00360C3C_lifted, ctx);
}
void func_00360E84(ppu_context* ctx) { tm_trace("AL::e84", func_00360E84_lifted, ctx); }
void func_00360EBC(ppu_context* ctx) { tm_trace("AL::ebc", func_00360EBC_lifted, ctx); }
void func_00360F68(ppu_context* ctx) { tm_trace("AL::f68", func_00360F68_lifted, ctx); }
void func_00360F88(ppu_context* ctx) { tm_trace("AL::f88", func_00360F88_lifted, ctx); }
ppu_context* g_tm_main_ctx;   /* TEMP: main thread, for TM_MAINSTACK */
void func_0064BA08(ppu_context* ctx)
{ g_tm_main_ctx = ctx;
  { static long n = 0; const uint32_t o = (uint32_t)ctx->gpr[3];  /* TEMP: render gates */
    if ((n++ % 50) == 0) fprintf(stderr, "[frame] #%ld obj=0x%08X +250=%u +251=%u +252=%u +88=%u\n", n, o,
        vm_read8(o + 0x250), vm_read8(o + 0x251), vm_read8(o + 0x252), vm_read8(o + 0x88)); }
  { static int f3 = -1; if (f3 < 0) f3 = getenv("TM_FORCE3D") ? 1 : 0;   /* TEMP probe */
    if (f3) { vm_write8((uint32_t)ctx->gpr[3] + 0x252, 1); if (f3 && getenv("TM_FORCE3D")[0] == '2') vm_write8((uint32_t)ctx->gpr[3] + 0x88, 1); } }
  if (tm_trace_verbose()) tm_trace("updateLoadBar::frame", func_0064BA08_lifted, ctx); else func_0064BA08_lifted(ctx); }

/* The two writers of the load-complete byte at 0x0190FC89. The boot sequence
 * and the loading-screen thread both spin until one of them runs, so knowing
 * whether either is ever reached separates "the load is unfinished" from "the
 * load finished and nobody said so". */
void func_0064C410_lifted(ppu_context* ctx);
void func_0010E57C_lifted(ppu_context* ctx);
void func_0064C410(ppu_context* ctx) { tm_trace("loadBar::finish", func_0064C410_lifted, ctx); }
void func_0010E57C(ppu_context* ctx) { tm_trace("setLoadDone", func_0010E57C_lifted, ctx); }
void func_0036204C(ppu_context* ctx) { tm_trace("AL::204c", func_0036204C_lifted, ctx); }



void func_00670C10(ppu_context* ctx) { tm_trace("f_00670C10", func_00670C10_lifted, ctx); }
void func_00671560(ppu_context* ctx) { tm_trace("f_00671560", func_00671560_lifted, ctx); }
void func_006A9430(ppu_context* ctx) { tm_trace("f_006A9430", func_006A9430_lifted, ctx); }
#else
/* Other titles: what the rest of this file expects from the block above. */
ppu_context* g_tm_main_ctx = nullptr;   /* TEMP: main thread, for TM_MAINSTACK */
extern "C" void tm_brb_counters_tick(void) {}
#endif /* TM_US_ADDRESS_HOOKS */
/* SpuPostFX thread context for TM_MAINSTACK; only hand-edited lifted code sets it. */
extern "C" ppu_context* g_tm_postfx_ctx = nullptr;

/* ---------------------------------------------------------------------------
 * cellNetCtlGetState (0x8B3EBA69) — report a state instead of an error.
 *
 * ps3recomp deliberately FAILS this call when offline, because LittleBigPlanet
 * polls it forever waiting for IPObtained and only leaves the loop on ret < 0.
 * Twisted Metal does the opposite: it treats the error as "not ready yet" and
 * retries, so it spun here 704,666 times in a two-minute run and its frame loop
 * never completed a flip.
 *
 * Real hardware returns CELL_OK with state = Disconnected when there is simply
 * no connection; NOT_INITIALIZED is for a missing cellNetCtlInit, which this
 * title does call. Report the truth and let the game go offline.
 * ------------------------------------------------------------------------- */
#define CELL_NET_CTL_STATE_Disconnected 0
#define CELL_NET_CTL_STATE_IPObtained   3

/* Reporting Disconnected truthfully is not enough: the title's network-init
 * loop at 0x00282730 leaves only when the state reads IPObtained. Neither a
 * Disconnected state nor an error return breaks it -- both land in the same
 * retry, which is where the boot sat logging "Initializing network hardware,
 * N unsuccessful attempts" forever, making the legal screens the last thing
 * it ever showed. Report IPObtained so the loop completes and the boot goes
 * on; TM_NET_STATE overrides it for testing the other paths. */
static void cellNetCtlGetState(ppu_context* ctx)
{
    const uint32_t state = (uint32_t)ctx->gpr[3];
    if (!state) { ctx->gpr[3] = (uint64_t)(int64_t)(int32_t)0x80130102; return; }
    static int want = -1;
    if (want < 0) { const char* e = getenv("TM_NET_STATE");
                    want = e ? atoi(e) : CELL_NET_CTL_STATE_IPObtained; }
    vm_write32(state, (uint32_t)want);
    static long long n = 0;
    if (n++ < 3) fprintf(stderr, "[cellNetCtl] GetState() -> OK, state=%d\n", want);
    ctx->gpr[3] = 0;
}

/* cellNetCtlGetInfo (0x1E585B5D): forwarded to the runtime, with
 * TM_NETINFO_DBG=1 logging each distinct caller (LR) per info code, to find
 * which game code polls the link state. */
extern "C" int32_t cellNetCtlGetInfo(int32_t code, void* info);
static void cellNetCtlGetInfo_hook(ppu_context* ctx)
{
    const int32_t code = (int32_t)ctx->gpr[3];
    const uint32_t info = (uint32_t)ctx->gpr[4];
    static int dbg = -1;
    if (dbg < 0) dbg = getenv("TM_NETINFO_DBG") ? 1 : 0;
    if (dbg) {
        static std::mutex m; static std::map<uint64_t, int> seen;
        std::lock_guard<std::mutex> g(m);
        const uint64_t k = ((uint64_t)(uint32_t)code << 32) | (uint32_t)ctx->lr;
        if (seen[k]++ == 0)
            fprintf(stderr, "[netinfo] code=%d lr=0x%08X\n", code, (uint32_t)ctx->lr);
    }
    /* Code 4 is CELL_NET_CTL_INFO_LINK. The runtime answers "disconnected"
     * when PS3_NET_ONLINE is unset, while cellNetCtlGetState above has to say
     * IPObtained to get the boot past its network-init loop. The title's
     * CheckEthernetDisconnected() (UK 0x0029F2E8) polls the link every frame,
     * reads 0 as an unplugged cable and keeps raising its "lost connection"
     * handling over the menus. Report a connected link so the two agree and
     * nothing online starts unless a player picks an online mode.
     * TM_NET_LINK=0 restores the runtime's answer. */
    static int link = -1;
    if (link < 0) { const char* e = getenv("TM_NET_LINK"); link = e ? atoi(e) : 1; }
    if (code == 4 && info && link) {
        vm_write32(info, 1u);  /* CELL_NET_CTL_LINK_CONNECTED */
        ctx->gpr[3] = 0;
        return;
    }
    if (info && code >= 16 && code <= 18 && pnet::on()) {      /* on the players' network: address, mask, router */
        const uint32_t a = pnet::address(3000); char s[16] = "255.255.0.0"; if (code == 16) snprintf(s, sizeof s, "%u.%u.%u.%u", a >> 24, a >> 16 & 255, a >> 8 & 255, a & 255); if (code == 18) strcpy(s, "10.77.0.1");
        for (uint32_t i = 0; i < 16; i++) vm_write8(info + i, i < strlen(s) ? (uint8_t)s[i] : 0); ctx->gpr[3] = 0; return; }
    ctx->gpr[3] = (uint64_t)(int64_t)cellNetCtlGetInfo(code, (void*)(uintptr_t)info);
}

/* The console's "connect to PSN" page, on the players' network: given up, there is no PSN. { size, result } */
static void net_dialog_over(ppu_context* ctx) { if (const uint32_t r = (uint32_t)ctx->gpr[3]) vm_write32(r + 4, 0x80130190u); ctx->gpr[3] = 0; }
extern "C" int32_t cellSysutilGetSystemParamString(int32_t id, uint32_t buf_ea, uint32_t bufsize);
/* The user's name (the title shows it to the others): on the players' network the one the server has given him. */
static void net_user_name(ppu_context* ctx)
{
    const int32_t id = (int32_t)ctx->gpr[3]; const uint32_t to = (uint32_t)ctx->gpr[4], size = (uint32_t)ctx->gpr[5];
    if (id != 0x131 || !to || !size) { ctx->gpr[3] = (uint64_t)(int64_t)cellSysutilGetSystemParamString(id, to, size); return; }
    const std::string s = pnet::name(3000); for (uint32_t i = 0; i < size; i++) { vm_write8(to + i, i < s.size() && i + 1 < size ? (uint8_t)s[i] : 0); if (i >= s.size()) break; } ctx->gpr[3] = 0;
}

/* sceNpManagerGetStatus (0xA7BFF757): report the player signed in to PSN.
 * The runtime answers NOT_INITIALIZED (its sceNpInit is not the one this
 * title reaches) or OFFLINE, and the title's NPMgr::Check_NP_Status then
 * tears its online layer down and raises "Exit game network" over the menus.
 * The owner wants the game to see itself online for now; TM_NP_ONLINE=0
 * gives the runtime's answer back. */
extern "C" int32_t sceNpManagerGetStatus(int32_t* s);
static void sceNpManagerGetStatus_hook(ppu_context* ctx)
{
    const uint32_t status = (uint32_t)ctx->gpr[3];
    static int on = -1;
    if (on < 0) { const char* e = getenv("TM_NP_ONLINE"); on = e ? atoi(e) : 1; }
    if (!on) {
        ctx->gpr[3] = (uint64_t)(int64_t)sceNpManagerGetStatus((int32_t*)(uintptr_t)status);
        return;
    }
    if (!status) { ctx->gpr[3] = (uint64_t)(int64_t)(int32_t)0x8002AA03; return; }
    vm_write32(status, 3u);  /* SCE_NP_MANAGER_STATUS_ONLINE */
    static long long n = 0;
    if (n++ < 2) fprintf(stderr, "[sceNp] ManagerGetStatus() -> ONLINE (TM_NP_ONLINE)\n");
    ctx->gpr[3] = 0;
}

/* sceNp2Init (0x41251F74): the title's NP start-up. The runtime has no entry
 * for it, so its NP layer never initialised and every later NP call
 * (GetNpId, Basic, Score...) answered NOT_INITIALIZED. Start the runtime's
 * NP layer here and report success. */
extern "C" int32_t sceNpInit(uint32_t poolSize, void* poolPtr);
static void sceNp2Init_hook(ppu_context* ctx)
{
    const int32_t r = sceNpInit((uint32_t)ctx->gpr[3], (void*)(uintptr_t)(uint32_t)ctx->gpr[5]);
    fprintf(stderr, "[sceNp2] Init -> runtime sceNpInit 0x%08X\n", (uint32_t)r);
    ctx->gpr[3] = 0;
}

/* cellL10n's UCS2stoUTF8s and UTF8stoUCS2s (source, its length, destination, its length; both lengths in units, in and out):
 * the title takes names and chat in from the keyboard in one form and sends them in the other.
 * They convert as many units as they are told to, the zeros behind a text included, and the title counts on that: its
 * chat hands the two lengths of the first conversion on to the second, and lengths that ended with the text left no room
 * for the closing zero there (boxes behind every message). What stands behind the first zero is nobody's text; it is not
 * read, zeros are written in its place. */
enum { L10N_OK = 0, L10N_BAD_SOURCE = 1, L10N_SOURCE_CUT = 2, L10N_NO_ROOM = 3 };
struct TmText                                      /* one conversion: the place read, the place written, the units left */
{
    ppu_context* ctx;
    const uint32_t src = (uint32_t)ctx->gpr[3], src_len = (uint32_t)ctx->gpr[4], dst = (uint32_t)ctx->gpr[5], dst_len = (uint32_t)ctx->gpr[6];
    const uint32_t have = src_len ? vm_read32(src_len) : 0, room = dst_len ? vm_read32(dst_len) : 0;
    const uint32_t unit;                           /* bytes of a unit of the destination */
    uint32_t taken = 0, given = 0;
    TmText(ppu_context* c, uint32_t dst_unit) : ctx(c), unit(dst_unit) {}
    void put(uint32_t v)
    {
        if (dst && unit == 2) vm_write16(dst + 2 * given, (uint16_t)v);
        else if (dst) vm_write8(dst + given, (uint8_t)v);
        given++;
    }
    void finish(uint32_t result)
    {
        if (result == L10N_OK && taken < have) {   /* the text ended before the length did */
            for (uint32_t left = std::min(have - taken, room - given); left; left--) put(0);
            taken = have;
        } else if (given < room) { put(0); given--; }        /* closed, but not counted */
        if (src_len) vm_write32(src_len, taken);
        if (dst_len) vm_write32(dst_len, given);
        ctx->gpr[3] = result;
    }
};
static void ucs2_to_utf8(ppu_context* ctx)
{
    TmText t(ctx, 1);
    uint32_t result = L10N_OK;
    while (t.src && t.taken < t.have) {
        const uint32_t c = vm_read16(t.src + 2 * t.taken);
        if (!c) break;
        const uint32_t more = (c >= 0x80) + (c >= 0x800);                    /* bytes behind the first one */
        if (t.room - t.given <= more) { result = L10N_NO_ROOM; break; }
        static const uint8_t lead[3] = { 0x00, 0xC0, 0xE0 };
        t.put(lead[more] | c >> 6 * more);
        for (uint32_t k = more; k-- > 0;) t.put(0x80 | (c >> 6 * k & 0x3F));
        t.taken++;
    }
    t.finish(result);
}
static void utf8_to_ucs2(ppu_context* ctx)
{
    TmText t(ctx, 2);
    uint32_t result = L10N_OK;
    while (t.src && t.taken < t.have) {
        const uint32_t first = vm_read8(t.src + t.taken);
        if (!first) break;
        uint32_t more = 0, c = first;
        if (first >= 0x80) {
            if (first < 0xC0 || first >= 0xF0) { result = L10N_BAD_SOURCE; break; }   /* no first byte, or no UCS-2 */
            more = first < 0xE0 ? 1 : 2;
            c = first & (0x3Fu >> more);
        }
        if (more >= t.have - t.taken) { result = L10N_SOURCE_CUT; break; }
        if (t.given == t.room) { result = L10N_NO_ROOM; break; }
        for (uint32_t k = 1; k <= more; k++) c = c << 6 | (vm_read8(t.src + t.taken + k) & 0x3F);
        t.put(c);
        t.taken += more + 1;
    }
    t.finish(result);
}

/* sceNpManagerGetNpId (0xFE37A7F4): the runtime's version writes through the
 * guest address as if it were a host pointer, so fill the 36-byte SceNpId in
 * guest memory here: online id (16 chars + NUL), opt/reserved zero. The name is
 * PS3_NP_ONLINE_ID (launcher: Online), else "Player". */
extern "C" const char* np_psnr_identity(void);
static void sceNpManagerGetNpId_hook(ppu_context* ctx)
{
    const uint32_t id = (uint32_t)ctx->gpr[3];
    if (!id) { ctx->gpr[3] = (uint64_t)(int64_t)(int32_t)0x8002AA03; return; }
    const char* own = getenv("PS3_NP_ONLINE_ID") ? np_psnr_identity() : nullptr;
    const std::string net = pnet::on() ? pnet::name(1500) : std::string();      /* there the server has the last word */
    const char* name = !net.empty() ? net.c_str() : own && *own ? own : "Player";
    for (uint32_t i = 0; i < 36; i++) vm_write8(id + i, 0);
    for (uint32_t i = 0; i < 16 && name[i]; i++) vm_write8(id + i, (uint8_t)name[i]);
    static long long n = 0;
    if (n++ < 2) fprintf(stderr, "[sceNp] ManagerGetNpId() -> \"%s\"\n", name);
    ctx->gpr[3] = 0;
}

/* ---------------------------------------------------------------------------
 * cellSpurs "2" task API — the same gap as the taskset, one level down.
 *
 * The runtime implements the 7-argument v1 cellSpursCreateTask; this title
 * creates its tasks through cellSpursCreateTask2, which was unregistered and so
 * faked CELL_OK without creating anything. RPCS3 does not implement it either
 * (only a commented prototype), so the argument order comes from the game's own
 * call site at guest 0x00A1C2A0: r3=taskset, r4=&taskId, r5=elf, r6=argument,
 * r7=attribute — the SDK's
 *
 *   cellSpursCreateTask2(taskset, taskId, elf, argument, attribute)
 *
 * CellSpursTaskAttribute2 is 256 bytes: revision +0x00, sizeContext +0x04,
 * eaContext +0x08 (u64), lsPattern +0x10 (4 words), name +0x20. Unpack it onto
 * the v1 call, which takes context/size/lsPattern/argument as separate guest
 * EAs. A null attribute means the SDK defaults, i.e. no context and no pattern.
 * ------------------------------------------------------------------------- */
extern "C" int32_t cellSpursCreateTask(void* taskset, void* taskId, void* elf,
                                       void* context, uint32_t sizeContext,
                                       uint32_t lsPattern_ea, uint32_t argument_ea);

#define TA2_SIZE       256
#define TA2_SIZECTX    0x04
#define TA2_EACTX      0x08
#define TA2_LSPATTERN  0x10

static void cellSpursTaskAttribute2Initialize(ppu_context* ctx)
{
    const uint32_t attr = (uint32_t)ctx->gpr[3];
    const uint32_t revision = (uint32_t)ctx->gpr[4];
    if (!attr) { ctx->gpr[3] = (uint64_t)(int64_t)(int32_t)0x80410901; return; }
    for (uint32_t o = 0; o < TA2_SIZE; o += 4) vm_write32(attr + o, 0);
    vm_write32(attr + 0x00, revision);
    ctx->gpr[3] = 0;
}

static void cellSpursCreateTask2(ppu_context* ctx)
{
    const uint32_t taskset = (uint32_t)ctx->gpr[3], taskId = (uint32_t)ctx->gpr[4];
    const uint32_t elf = (uint32_t)ctx->gpr[5], argument = (uint32_t)ctx->gpr[6];
    const uint32_t attr = (uint32_t)ctx->gpr[7];

    const uint32_t sizeContext = attr ? vm_read32(attr + TA2_SIZECTX) : 0;
    const uint32_t eaContext   = attr ? (uint32_t)vm_read64(attr + TA2_EACTX) : 0;
    const uint32_t lsPattern   = attr ? attr + TA2_LSPATTERN : 0;

    static int n_ct2 = 0; if (n_ct2 < 300 && ++n_ct2) fprintf(stderr, "[cellSpurs] CreateTask2(taskset=0x%08X, elf=0x%08X, arg=0x%08X, "
                    "attr=0x%08X ctx=0x%08X/%u) -> v1 CreateTask\n",
            taskset, elf, argument, attr, eaContext, sizeContext);

    const int32_t rc = cellSpursCreateTask((void*)(uintptr_t)taskset,
                                           (void*)(uintptr_t)taskId,
                                           (void*)(uintptr_t)elf,
                                           (void*)(uintptr_t)eaContext,
                                           sizeContext, lsPattern, argument);
    ctx->gpr[3] = (uint64_t)(int64_t)rc;
}

/* Probe: _cellSpursSendSignal (0xE0A6DBE4). The SPU task parks in WAIT_SIGNAL
 * (taskset syscall 2) waiting for this, while a PPU thread blocks in
 * cellSpursEventFlagWait for that task to set the flag. Logging it answers
 * whether the PPU side ever sends the signal at all. Forwards to the runtime. */
extern "C" int32_t _cellSpursSendSignal(void* taskset, uint32_t taskId);


/* Probe: cellGcmGetFlipStatus (0x72A577CE).
 *
 * The renderer's frame wait (func_006755D0) polls this up to 25,000 times with
 * a 40 us sleep between -- a second per frame if the flip never completes --
 * and then gives up and draws anyway. Counting the polls per completion says
 * whether flips are arriving at 60 Hz or not at all, which is the difference
 * between a slow port and a renderer that never gets a frame out. */
extern "C" uint32_t cellGcmGetFlipStatus(void);

static void probe_cellGcmGetFlipStatus(ppu_context* ctx)
{
    const uint32_t st = cellGcmGetFlipStatus();
    ctx->gpr[3] = (uint64_t)st;

    static long long polls = 0, waits = 0, done = 0, worst = 0, run = 0;
    polls++;
    if (st == 0) { done++; if (run > worst) worst = run; run = 0; }
    else         { waits++; run++; }
    if ((polls % 20000) == 0)
        fprintf(stderr, "[flip] %lld polls: %lld DONE, %lld WAITING, "
                        "longest wait run %lld\n", polls, done, waits, worst);
}

static void probe_cellSpursSendSignal(ppu_context* ctx)
{
    const uint32_t ts = (uint32_t)ctx->gpr[3], tid = (uint32_t)ctx->gpr[4];
    fprintf(stderr, "[cellSpurs] SendSignal(taskset=0x%08X, task=%u)\n", ts, tid);
    ctx->gpr[3] = (uint64_t)(int64_t)_cellSpursSendSignal((void*)(uintptr_t)ts, tid);
}

/* ---------------------------------------------------------------------------
 * TM_FBDUMP=<seconds> — write the guest display buffer to a BMP.
 *
 * This title does not present by drawing into the backbuffer. It renders its
 * scene into a 1280x704 surface and then composites with the RSX 2D engine:
 *
 *   [NV3089] 676x448 src=0xC1190000 -> dst=0xC0010000 at 22,16
 *
 * dst 0xC0010000 is local-memory offset 0x10000 — display buffer 0, the one
 * cellGcmSetDisplayBuffer registered — so the finished, letterboxed frame is
 * assembled in GUEST MEMORY. The D3D12 backend presents its own backbuffer and
 * never reads that, which is why the window stays dark however well the draws
 * translate. Dumping it is the direct way to see what the title actually
 * produced.
 * ------------------------------------------------------------------------- */
extern "C" uint8_t* vm_base;

static void tm_write_bmp(const char* path, const uint8_t* argb, uint32_t w, uint32_t h,
                         uint32_t pitch)
{
    const uint32_t rowsz = ((w * 3 + 3) / 4) * 4;
    const uint32_t dataz = rowsz * h;
    uint8_t hdr[54] = {0};
    hdr[0] = 'B'; hdr[1] = 'M';
    *(uint32_t*)(hdr + 2) = 54 + dataz;
    *(uint32_t*)(hdr + 10) = 54;
    *(uint32_t*)(hdr + 14) = 40;
    *(int32_t*)(hdr + 18) = (int32_t)w;
    *(int32_t*)(hdr + 22) = (int32_t)h;         /* positive: bottom-up */
    *(uint16_t*)(hdr + 26) = 1;
    *(uint16_t*)(hdr + 28) = 24;
    *(uint32_t*)(hdr + 34) = dataz;

    FILE* f = fopen(path, "wb");
    if (!f) return;
    fwrite(hdr, 1, sizeof hdr, f);
    uint8_t* row = (uint8_t*)calloc(1, rowsz);
    for (int y = (int)h - 1; y >= 0; y--) {
        const uint8_t* src = argb + (size_t)y * pitch;
        for (uint32_t x = 0; x < w; x++) {
            /* Guest stores big-endian A8R8G8B8: bytes are A,R,G,B. */
            row[x * 3 + 0] = src[x * 4 + 3];   /* B */
            row[x * 3 + 1] = src[x * 4 + 2];   /* G */
            row[x * 3 + 2] = src[x * 4 + 1];   /* R */
        }
        fwrite(row, 1, rowsz, f);
    }
    free(row);
    fclose(f);
}

extern "C" void tm_fbdump_tick(void)
{
    static int secs = -1;
    if (secs < 0) { const char* e = getenv("TM_FBDUMP"); secs = e ? atoi(e) : 0; }
    if (!secs || !vm_base) return;

    static unsigned long long t0 = 0, next = 0;
    const unsigned long long now = (unsigned long long)time(NULL);
    if (!t0) { t0 = now; next = now + (unsigned)secs; return; }
    if (now < next) return;
    next = now + (unsigned)secs;

    /* Local memory base 0xC0000000; display buffer 0 at offset 0x10000,
     * 720x480 with the 5120-byte pitch cellGcmSetDisplayBuffer reported. */
    /* TM_TEXDUMP=<offset>[,w,h] aims the dump at any local-memory surface
     * -- the bound texture, say -- instead of the display buffer. */
    uint32_t off = 0x00010000u, w = 720, h = 480, pitch = 5120;
    if (const char* t = getenv("TM_TEXDUMP")) {
        off = (uint32_t)strtoul(t, 0, 0);
        if (const char* c = strchr(t, ',')) {
            w = (uint32_t)strtoul(c + 1, 0, 0);
            const char* c2 = strchr(c + 1, ',');
            h = c2 ? (uint32_t)strtoul(c2 + 1, 0, 0) : w;
            pitch = w * 4;
        }
    }

    static int n = 0;
    char path[64];
    snprintf(path, sizeof path, "fb_%03d.bmp", n++);
    tm_write_bmp(path, vm_base + 0xC0000000u + off, w, h, pitch);
    fprintf(stderr, "[fbdump] wrote %s from local memory 0x%08X %ux%u\n",
            path, off, w, h);
}

/* TM_EF_KICK=<secs> — diagnostic: set SPURS event flag bit 0 after N seconds.
 *
 * A PPU thread blocks in cellSpursEventFlagWait on flag 0x400EDA00 pattern
 * 0x0001 while the Edge Zlib task idles in WAIT_SIGNAL. If that wait is the
 * decompressor announcing readiness, satisfying it should let the loader go on
 * and submit its first job — which is the question this answers. It is a probe,
 * not a fix: nothing here decompresses anything. */
extern "C" int32_t cellSpursEventFlagSet(void* eventFlag, uint16_t bits);

/* TM_LOADDONE=<secs> -- probe: set the load-complete byte at 0x0190FC89.
 *
 * The boot sequence sits in updateLoadBar (func_0064C23C) until that byte goes
 * non-zero, and while it does, the only thing rendering is the load bar -- so
 * the front end can run its legal-screen state machine (it does, all the way to
 * UiLegal_4) without a single vertex reaching the backend. Its two writers,
 * func_0064C410 and func_0010E57C, are never reached. Setting it by hand says
 * whether that byte is really the gate or just a symptom. A probe, not a fix.
 */
/* TM_FIFOWATCH=1 -- print the RSX control register once a second.
 *
 * put/get/ref is the whole question when nothing draws: if `put` is not moving,
 * the title is not submitting commands and the backend is blameless; if `put`
 * runs ahead of `get`, the drain is behind. The register lives at a fixed guest
 * EA (ps3recomp's VM_HLE_INJECT_BASE + 0x2000) so the recompiled code can reach
 * it through vm_base, which means we can read it the same way. */
#define GCM_CONTROL_EA 0x20002000u

/* TM_MEMDUMP=<hex guest address>[,<count>] prints that many bytes once a
 * second. The menu draws sample textures at main-memory addresses such as
 * 0x0AB55580; if those bytes are zero the geometry is fine and the artwork
 * simply never arrived, which is a different bug from the renderer dropping
 * the draws. */
/* TM_BRB_ACK=1: brb_StartSession (func_009D16B8) creates the primary output
 * object obj = [[[TOC-0x60F8]-0x7FFC]], then polls up to 10 s for the driver
 * thread to acknowledge it: [[obj+0x14]+0x24] catching up to [[obj+0x10]+0x10].
 * The driver (brbDriver, woken by its sys_timer on queue 2) never does, so
 * StartSession reports FATAL, s_pPrimaryOutput stays NULL, and every later BRB
 * call -- including registering a loaded sound bank -- loops in its error path.
 * That is what froze the match load after "Loaded global".
 * ponytail: stands in for the driver's ack; find why the driver never gives it. */
static void tm_brb_ack_tick(void)
{
    static int on = -1;
    if (on < 0) on = getenv("TM_BRB_ACK") ? 1 : 0;
    if (!on || !vm_base) return;
    const uint32_t r30 = vm_read32(TM_TOC - 0x60F8u);
    if (!r30) return;
    const uint32_t r27 = vm_read32(r30 - 0x7FFCu);
    const uint32_t obj = r27 ? vm_read32(r27) : 0;
    if (!obj) return;
    const uint32_t req = vm_read32(obj + 0x10), ack = vm_read32(obj + 0x14);
    if (!req || !ack) return;
    const uint32_t want = vm_read32(req + 0x10);
    if (vm_read32(ack + 0x24) == want) return;
    vm_write32(ack + 0x24, want);
    static int n = 0;
    if (n++ < 4) { fprintf(stderr, "[brb-ack] obj=0x%08X ack+0x24 <- 0x%08X\n", obj, want); fflush(stderr); }
}

/* TEMP TM_HEAPWALK=1: every 10 s, walk the title's 15 MB dlmalloc heap at
 * 0x40000000 and print the biggest in-use (size, first payload word) groups.
 * The first payload word is a vtable for most objects, which names the owner. */
#include <map>
static void tm_heapwalk_tick(void)
{
    static int on = -1; if (on < 0) on = getenv("TM_HEAPWALK") ? 1 : 0;
    static int tk = 0;
    if (!on || !vm_base || (tk++ % 600) != 599) return;
    const uint32_t base = 0x40000000u, end = base + 0xF00000u;
    for (uint32_t start = base; start < base + 0x400; start += 8) {
        std::map<uint32_t, std::pair<uint32_t, uint32_t>> g;   /* size -> (count, bytes) */
        std::map<uint32_t, uint32_t> last;                      /* size -> last chunk */
        uint32_t a = start, n = 0, used = 0;
        while (a + 8 <= end) {
            const uint32_t sz = vm_read32(a + 4) & ~7u;
            if (sz < 16 || a + sz > end) break;
            const uint32_t nx = a + sz;
            const int inuse = nx + 8 <= end ? (vm_read32(nx + 4) & 1) : 0;
            if (inuse) { g[sz].first++; g[sz].second += sz; used += sz; last[sz] = a; }
            a = nx; n++;
        }
        if (n < 20) continue;
        fprintf(stderr, "[heapwalk] start=0x%08X chunks=%u used=%u stop=0x%08X\n", start, n, used, a);
        std::multimap<uint32_t, uint32_t> top;
        for (auto& e : g) top.emplace(e.second.second, e.first);
        int i = 0;
        for (auto it = top.rbegin(); it != top.rend() && i < 8; ++it, ++i) {
            const uint32_t c = last[it->second];
            fprintf(stderr, "[heapwalk]   size=%7u count=%4u bytes=%8u last@%08X:",
                    it->second, g[it->second].first, it->first, c + 8);
            for (uint32_t o = 8; o < 8 + 0x40; o += 4) fprintf(stderr, " %08X", vm_read32(c + o));
            fprintf(stderr, "\n");
        }
        fflush(stderr);
        return;
    }
    fprintf(stderr, "[heapwalk] no consistent chunk chain found; head:");
    for (uint32_t i = 0; i < 0x200; i += 4) {
        if (!(i & 31)) fprintf(stderr, "\n[heapwalk] %08X:", base + i);
        fprintf(stderr, " %08X", vm_read32(base + i));
    }
    fprintf(stderr, "\n");
}
extern "C" void tm_pool_tick(void);
extern "C" void tm_memdump_tick(void)
{
    tm_heapwalk_tick();
    tm_pool_tick();
    tm_brb_ack_tick();
    tm_brb_counters_tick();
    /* TEMP: BRB driver state, once a second */
    { static int on = -1; if (on < 0) on = getenv("TM_BRBDRV") ? 1 : 0;
      static int tk = 0;
      if (on && vm_base && (tk++ % 60) == 0) {
          const uint32_t d = TM_BRB_DRV;
          const uint32_t p70 = vm_read32(d + 0x70);
          fprintf(stderr, "[brbdrv] +58=%08X +68=%08X +6C=%08X +70=%08X *70=%08X%08X +78=%08X +80=%08X +04=%08X +0C=%08X\n",
                  vm_read32(d + 0x58), vm_read32(d + 0x68), vm_read32(d + 0x6C), p70,
                  p70 ? vm_read32(p70) : 0, p70 ? vm_read32(p70 + 4) : 0,
                  vm_read32(d + 0x78), vm_read32(d + 0x80), vm_read32(d + 0x04), vm_read32(d + 0x0C));
          fflush(stderr); } }
    static int on = -1;
    static uint32_t addr = 0, count = 32;
    if (on < 0) {
        const char* e = getenv("TM_MEMDUMP");
        on = e ? 1 : 0;
        if (e) { addr = (uint32_t)strtoul(e, nullptr, 16);
                 const char* c = strchr(e, 44);
                 if (c) count = (uint32_t)strtoul(c + 1, nullptr, 0); }
    }
    if (!on || !addr) return;
    static int tick = 0;
    if ((tick++ % 60) != 0) return;
    uint32_t nz = 0;
    fprintf(stderr, "[memdump] 0x%08X:", addr);
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t w = vm_read32((addr + i) & ~3u);
        const uint32_t b = (w >> ((3 - ((addr + i) & 3)) * 8)) & 0xFF;
        if (b) nz++;
        if (i < 32) fprintf(stderr, " %02X", (unsigned)b);
    }
    fprintf(stderr, "   (%u/%u non-zero)\n", nz, count);
    fflush(stderr);
}

extern "C" void tm_fifowatch_tick(void)
{
    static int on = -1;
    if (on < 0) on = getenv("TM_FIFOWATCH") ? 1 : 0;
    if (!on || !vm_base) return;
    static unsigned long long next = 0;
    const unsigned long long now = (unsigned long long)time(NULL);
    if (now < next) return;
    next = now + 1;
    const uint32_t put = vm_read32(GCM_CONTROL_EA + 0);
    const uint32_t get = vm_read32(GCM_CONTROL_EA + 4);
    const uint32_t ref = vm_read32(GCM_CONTROL_EA + 8);
    fprintf(stderr, "[fifo] put=0x%08X get=0x%08X ref=0x%08X", put, get, ref);

    /* When get stops moving while put runs ahead, the drain has stalled on a
     * command it will not step over. Print it: this title maps every IO offset
     * at a constant +0x11000000 (cellGcmInit ioAddr, and both MapEaIoAddress
     * calls agree), so the word at `get` is directly readable. */
    static uint32_t last_get = 0xFFFFFFFFu;
    if (get == last_get && get != put) {
        const uint32_t ea = get + 0x11000000u;
        fprintf(stderr, "  STALLED, words at get:");
        for (int i = 0; i < 6; i++) fprintf(stderr, " %08X", vm_read32(ea + i * 4));
    }
    last_get = get;
    /* TEMP: how much of the last 16 KB the title wrote before put is zero. */
    { uint32_t zeros = 0; const uint32_t pe = put + 0x11000000u;
      for (uint32_t i = 1; i <= 4096; i++) if (!vm_read32(pe - 4 * i)) zeros++;
      fprintf(stderr, "  zeros-before-put=%u/4096 tail:", zeros);
      for (int i = 8; i >= 1; i--) fprintf(stderr, " %08X", vm_read32(pe - 4 * i)); }
    /* The title syncs on RSX labels (cellGcmGetLabelAddress). ps3recomp puts
     * them at a fixed guest base, 16 bytes apart, so the ones the FIFO's
     * SEMAPHORE_RELEASE writes are readable here. If these never move, the
     * title's wait can never succeed however the FIFO behaves. */
    fprintf(stderr, "  labels:");
    for (int i = 0; i < 4; i++) fprintf(stderr, " %u", vm_read32(0x20000000u + i * 0x10u));
    fprintf(stderr, " [64]=%u", vm_read32(0x20000000u + 64 * 0x10u));
    fprintf(stderr, "\n");
    fflush(stderr);
}

extern "C" void tm_loaddone_tick(void)
{
    static int secs = -1;
    if (secs < 0) { const char* e = getenv("TM_LOADDONE"); secs = e ? atoi(e) : 0; }
    if (!secs || !vm_base) return;
    static unsigned long long t0 = 0;
    const unsigned long long now = (unsigned long long)time(NULL);
    if (!t0) { t0 = now; return; }
    if (now - t0 < (unsigned)secs) return;
    static int done = 0;
    /* Keep writing it. The cinema load path re-clears this byte, so a
     * one-shot poke released the spin once and it stalled again. */
    const int first = !done;
    done = 1;
    vm_write8(TM_LOAD_DONE, 1);
    if (first) fprintf(stderr, "[probe] set load-complete byte 0x%08X = 1 after %d s\n", TM_LOAD_DONE, secs);
    fflush(stderr);
}

/* Skip the automatic online login at boot. With the network reported online
 * the last legal screen opens "Initializing Twisted Metal Online", which can
 * only fail now that the servers are gone ("Unable to contact the Twisted
 * Metal server"). Holding TM_NET_SKIP set until the menu is up sends the boot
 * straight to the intro and the main menu; after 120 s it is left alone so
 * the menu's NETWORK LOG IN still tries. TM_NET_AUTOLOGIN=1 keeps the old
 * behaviour. */
extern "C" void tm_netskip_tick(void)
{
    static int on = -1;
    if (on < 0) { const char* e = getenv("TM_NET_AUTOLOGIN"); on = (e && e[0] == '1') ? 0 : 1; }
    if (!on || !vm_base) return;
    static unsigned long long t0 = 0;
    const unsigned long long now = (unsigned long long)time(NULL);
    if (!t0) { t0 = now; return; }
    const unsigned long long el = now - t0;
    if (el > 120) return;   /* from the start: loading now reaches the legal screens within 5 s */
    static int said = 0;
    vm_write8(TM_NET_SKIP, 1);
    if (!said++) { fprintf(stderr, "[net] holding skip-online byte 0x%08X = 1 (TM_NET_AUTOLOGIN=1 to disable)\n", TM_NET_SKIP); fflush(stderr); }
}

/* The title shrinks its picture inside a black border for TVs that cut the
 * edges off: 40 pixels left and right, 24 top and bottom at 720p, set in GPU
 * init (left, right, top, bottom at 0x00F710D4). It uses no border itself in
 * one of its 1080 modes. A window shows every pixel, so there is none, whatever the
 * save says: the option that sets it is off (menu_mouse.cpp, first_row).
 * TM_OVERSCAN=1 keeps the border. */
extern "C" void tm_overscan_tick(void)
{
#if defined(TM_TITLE_BCES01400)
    static int keep = -1;
    if (keep < 0) { const char* e = getenv("TM_OVERSCAN"); keep = e && *e && *e != '0'; }
    if (keep || !vm_base) return;
    const uint32_t b = 0x00F710D4u;
    if (!(vm_read32(b) | vm_read32(b + 4) | vm_read32(b + 8) | vm_read32(b + 12))) return;
    for (uint32_t i = 0; i < 4; i++) vm_write32(b + i * 4, 0);
    static int said;
    if (!said++) fprintf(stderr, "[tm] TV border off (TM_OVERSCAN=1 keeps it)\n");
#endif
}

extern "C" void tm_ef_kick_tick(void)
{
    static int secs = -1;
    if (secs < 0) { const char* e = getenv("TM_EF_KICK"); secs = e ? atoi(e) : 0; }
    if (!secs) return;
    static unsigned long long t0 = 0;
    const unsigned long long now = (unsigned long long)time(NULL);
    if (!t0) { t0 = now; return; }
    if (now - t0 < (unsigned)secs) return;
    static int done = 0;
    if (done) return;
    done = 1;
    const uint32_t flag = 0x400EDA00u;
    /* A PPU-side Set on an SPU2PPU flag is recorded as "owed bits" for the SPU
     * to collect rather than applied, so events stays 0 and the waiter keeps
     * blocking. The waiter polls the guest events word directly, so write it. */
    vm_write16(flag + 0x00 /* EF_EVENTS */, 0x0001);
    fprintf(stderr, "[TM_EF_KICK] wrote events=0x0001 to flag 0x%08X\n", flag);
}

/* Probe: cellSpursEventFlagWait (0x373523D4). Logs the guest return address so
 * the waiting function can be identified, then forwards to the runtime. */
extern "C" int32_t cellSpursEventFlagWait(void* eventFlag, void* bits, uint32_t mode);

static void probe_EventFlagWait(ppu_context* ctx)
{
    const uint32_t ea = (uint32_t)ctx->gpr[3], b = (uint32_t)ctx->gpr[4];
    const uint32_t mode = (uint32_t)ctx->gpr[5];
    static int n = 0;
    if (n++ < 6)
        fprintf(stderr, "[probe] EventFlagWait(flag=0x%08X, bits=0x%08X, mode=%u) from guest 0x%08X\n",
                ea, b, mode, (uint32_t)ctx->lr - 4);
    ctx->gpr[3] = (uint64_t)(int64_t)cellSpursEventFlagWait(
        (void*)(uintptr_t)ea, (void*)(uintptr_t)b, mode);
}

#if TM_US_ADDRESS_HOOKS
/* ---------------------------------------------------------------------------
 * One JobQueue of BCUS98106 is not served by the tm_jq_* hooks: SPURS' own job
 * policy module (pm_B3523C4B17650EF8, image 41) runs it on the spurs_pm_worker
 * threads. Its jobs are whole SPU ELFs: the module GETs the load segment (for
 * the one at file 0x00E5DB80, EA 0x00E6DC00 and 0x22800 bytes) to LS 0x4000
 * and branches into it. Those ELFs are lifted, at their link address 0x4000,
 * but nothing said the bytes the module had just loaded were one of those
 * images, so every branch into them missed the lifted lookup and the job ran
 * in the interpreter: 16 million steps a second, 40% of all the CPU the
 * port used in the menus and in a match (SPU_INTERP_STATS).
 * TM_BIGJOB_LIFT=0 leaves it interpreted.
 * ------------------------------------------------------------------------- */
extern "C" void spu_overlay_register_region(uint32_t content_ea, uint32_t span, int image_id);
static const int s_tm_bigjob_lift = [] {
    const char* e = getenv("TM_BIGJOB_LIFT");
    if (e && atoi(e) == 0) return 0;
    /* The five SPU ELFs linked at 0x4000 (entry 0x4080), images 7-11 of
     * src/gen/spu_workloads.c: load-segment EA, its memory size, image, and
     * the size of its CODE (to the highest instruction reachable from its
     * entries, as ps3recomp tools/lift_jobmods.py computes it).
     *
     * Scrapyard: register the code span only (TM_BIGJOB_SPAN=full for the
     * whole segment). A job DMAs its own data into the segment above its code;
     * with the whole segment registered, that GET looked like a different load
     * into the span and cleared the module's residency, and from then on every
     * branch of the job ran in the interpreter (~10M steps/s in a match, ~8% of
     * the CPU; SPU_OVL_TRACE / SPU_INTERP_STATS). */
    static const struct { uint32_t ea, span, code; int image; } jobs[] = {
        { TM_ADDR(0x00E58F00u, 0x00E59200u), 0x15780u, 0x10704u, 7 },    /* spu_0006_at_00E48E80 */
        { TM_ADDR(0x00E6DC00u, 0x00E6DF00u), 0x22800u, 0x1BFF4u, 8 },    /* spu_0007_at_00E5DB80 */
        { TM_ADDR(0x00E8F580u, 0x00E8F880u), 0x1E300u, 0x17904u, 9 },    /* spu_0008_at_00E7F500 */
        { TM_ADDR(0x00EACB00u, 0x00EACE00u), 0x1AB00u, 0x13E64u, 10 },   /* spu_0009_at_00E9CA80 */
        { TM_ADDR(0x00EC7180u, 0x00EC7480u), 0x07C00u, 0x05FA4u, 11 },   /* spu_0010_at_00EB7100 */
    };
    const char* sp = getenv("TM_BIGJOB_SPAN");
    const bool full = sp && !strcmp(sp, "full");
    for (const auto& j : jobs) spu_overlay_register_region(j.ea, full ? j.span : j.code, j.image);
    fprintf(stderr, "[bigjob] 5 job-module ELFs registered, %s spans\n", full ? "full-segment" : "code-only");
    return 1;
}();
#endif

#if defined(TM_TITLE_BCES01010) || TM_US_ADDRESS_HOOKS
#if TM_US_ADDRESS_HOOKS
#define TM_GCM_FLUSH        func_0077D180
#define TM_GCM_FLUSH_LIFTED func_0077D180_lifted
#else
#define TM_GCM_FLUSH        func_0077DEC0
#define TM_GCM_FLUSH_LIFTED func_0077DEC0_lifted
#endif
/* ---------------------------------------------------------------------------
 * The title's command-buffer flush, guest 0x0077DEC0 (BCES01010) / 0x0077D180
 * (BCUS98106, the same function 0xD40 lower): a sync, then
 * put = offset of ctx->current. Nothing else in its frame loop waits for the
 * RSX to take that put, because an idle RSX parked at the old put follows it
 * within microseconds.
 *
 * The title runs two ring segments. Each ends, at put, with a JUMP to the other
 * one; the flush that moves put into the other segment is what releases it, and
 * right after it the title starts writing the next frame over the segment it
 * just left. Our walker drains every millisecond or so, and a small boot frame
 * is written in less: about one run in three it covered the JUMP before the
 * walker took it, the walker read vertex-program words as commands and ended up
 * in unmapped IO at 0x0FD00000 (captures/tl-1, 2026-10-16).
 *
 * So, when the flush moves put while the walker is parked at the old one, wait
 * for the walker to leave it, as the RSX would have. The walker's thread also
 * builds Vulkan pipelines, so it can take tens of milliseconds to get there
 * when a frame brings new shaders: 5 ms left the boot desync at 5 runs in 12,
 * 100 ms took it to 0 in 12 with no change in frame rate. Bounded by
 * TM_FLUSH_SYNC_MS (default 100; 0 turns it off), because with
 * GCM_SEMA_ACQUIRE=1 the walker can be waiting on a label this very thread
 * writes later. A walker that is busy elsewhere is not waited for.
 *
 * BCUS98106 on Windows loses the same race: the drain there woke from a
 * Sleep(1). The frame it skips to put is the first one that carries the
 * NV4097_NOTIFY the SpuPostFX thread starts its pass on, and that thread
 * counts its passes itself (a ring of four parameter blocks): one lost notify
 * and every later frame is composed from another frame's block, and label
 * 0x420 never again holds the value the RSX acquires.
 * ------------------------------------------------------------------------- */
extern "C" void* cellGcm_fifo_kick_event(void);
extern "C" int SetEvent(void* h);
extern "C" int tm_flush_kick_on(void);
/* The second way to lose the segment: a walker that is BUSY in it. A frame ends
 * with its flush leaving put on a JUMP to the start of the other segment, and
 * the next thing the title writes is the frame after next, over that other
 * segment. On the console the RSX has long left it. Here a frame can take the
 * walker hundreds of milliseconds (a new shader, the 0x420 acquire), the title
 * gets two frames ahead, and the walker goes on reading a segment that now
 * holds a later frame: no bad word, no resync, just the rest of frame N+2 in
 * the place of frame N's -- its NOTIFY and acquire with it, which leaves the
 * SpuPostFX thread two passes off for good (seen as the NOTIFY of frame 0x18
 * followed by the acquire of frame 0x1A).
 *
 * So the end-of-frame flush waits until the walker is out of the segment the
 * title writes next. TM_FLUSH_FRAME_MS bounds it (default 10000; 0 = off). */
extern "C" uint32_t cellGcm_fifo_walker_offset(void);   /* get, or the return offset inside a CALL */
static bool tm_flush_in_seg(uint32_t io, uint32_t seg) { return io >= seg && io - seg < 0x00600000u; }
static void tm_flush_frame_wait(uint32_t lr)
{
    static int ms = -1;
    if (ms < 0) { const char* e = getenv("TM_FLUSH_FRAME_MS"); ms = e ? atoi(e) : 10000; }
    if (ms <= 0) return;
    const uint32_t put = vm_read32(GCM_CONTROL_EA + 0);
    if (put < 0x0F100000u || put >= 0x0FD00000u) return;
#if TM_US_ADDRESS_HOOKS
    /* BCUS98106: a frame is flushed three times (0x0066114C, 0x006611E0, then
     * 0x006757AC from the end of the frame), and only its small boot frames
     * leave the JUMP at put. The call site says which flush this is. */
    if (lr != TM_ADDR(0x006757ACu, 0x006764FCu)) return;
    const uint32_t next = put >= 0x0F700000u ? 0x0F100000u : 0x0F700000u;   /* segment written next */
#else
    (void)lr;
    const uint32_t w = vm_read32(put + 0x40000000u);            /* io 0x0F100000 is ea 0x4F100000 */
    if ((w & 0xE0000003u) != 0x20000000u) return;               /* not the end of a frame */
    const uint32_t tgt = w & 0x1FFFFFFCu;
    const uint32_t next = tgt >= 0x0F700000u ? 0x0F700000u : 0x0F100000u;   /* segment written next */
    if (tgt < 0x0F100000u || tgt >= 0x0FD00000u || tm_flush_in_seg(put, next)) return;
#endif
    if (!tm_flush_in_seg(cellGcm_fifo_walker_offset(), next)) return;
    static unsigned long long n_wait, n_late, total_us;
    const auto t0 = std::chrono::steady_clock::now();
    bool late = false;
    while (tm_flush_in_seg(cellGcm_fifo_walker_offset(), next)) {
        if (std::chrono::steady_clock::now() - t0 >= std::chrono::milliseconds(ms)) { late = true; break; }
        std::this_thread::sleep_for(std::chrono::microseconds(100));
    }
    n_wait++;
    total_us += (unsigned long long)std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - t0).count();
    if (late && n_late++ < 8)
        fprintf(stderr, "[tm-flush] frame end at put 0x%08X: walker still in segment 0x%08X (get 0x%08X) after %d ms\n",
                put, next, cellGcm_fifo_walker_offset(), ms);
    if (n_wait == 1 || (n_wait & 255) == 0)
        fprintf(stderr, "[tm-flush] %llu frame ends waited for the walker to leave the next segment, %.1f ms each, %llu gave up\n",
                n_wait, (double)total_us / 1000.0 / (double)n_wait, n_late);
}

void TM_GCM_FLUSH_LIFTED(ppu_context* ctx);
static void tm_gcm_flush_sync(ppu_context* ctx);
void TM_GCM_FLUSH(ppu_context* ctx)
{
    tm_gcm_flush_sync(ctx);
    tm_flush_frame_wait((uint32_t)ctx->lr);
}
static void tm_gcm_flush_sync(ppu_context* ctx)
{
    const uint32_t old_put = vm_read32(GCM_CONTROL_EA + 0);
    TM_GCM_FLUSH_LIFTED(ctx);
    /* Wake the walker the moment put moves (boot_main.cpp, TM_FLUSH_KICK). */
    if (tm_flush_kick_on() && vm_read32(GCM_CONTROL_EA + 0) != old_put)
        SetEvent(cellGcm_fifo_kick_event());
    static int ms = -1;
    if (ms < 0) { const char* e = getenv("TM_FLUSH_SYNC_MS"); ms = e ? atoi(e) : 100; }
    if (ms <= 0) return;
    if (vm_read32(GCM_CONTROL_EA + 0) == old_put) return;      /* put did not move */
    if (vm_read32(GCM_CONTROL_EA + 4) != old_put) return;      /* walker not parked there */
    const auto t0 = std::chrono::steady_clock::now();
    static unsigned long long n_wait, n_late;
    n_wait++;
    for (;;) {
        if (vm_read32(GCM_CONTROL_EA + 4) != old_put) break;
        if (std::chrono::steady_clock::now() - t0 >= std::chrono::milliseconds(ms)) {
            if (n_late++ < 4) fprintf(stderr, "[tm-flush] walker still at old put 0x%08X after %d ms\n", old_put, ms);
            break;
        }
        std::this_thread::yield();
    }
    if (n_wait == 1 || (n_wait & 4095) == 0)
        fprintf(stderr, "[tm-flush] %llu flushes waited for the walker to leave the old put, %llu gave up (%d ms)\n",
                n_wait, n_late, ms);
}
#endif

/* The Edge decompressor's completion wait, per title: BCUS98106 0x0099790C;
 * BCES01010 0x0099864C, the only caller of cellSpursEventFlagWait in that
 * binary, at the same +0xD40 shift as the logger next to it. */
#if TM_US_ADDRESS_HOOKS
#define TM_EDGE_WAIT        func_0099790C
#define TM_EDGE_WAIT_LIFTED func_0099790C_lifted
#define TM_EDGE_ISDONE        func_009978F8
#define TM_EDGE_ISDONE_LIFTED func_009978F8_lifted
#elif defined(TM_TITLE_BCES01010)
#define TM_EDGE_WAIT        func_0099864C
#define TM_EDGE_WAIT_LIFTED func_0099864C_lifted
#define TM_EDGE_ISDONE        func_00998638
#define TM_EDGE_ISDONE_LIFTED func_00998638_lifted
#endif
#ifdef TM_EDGE_WAIT
/* ---------------------------------------------------------------------------
 * The Edge decompressor's completion wait, guest 0x0099790C (BCUS98106).
 *
 * Decoded from the lifted code: wait(this, request, ...) computes its event-flag
 * bit as `1 << ((request - (this + 0x2C04)) / sizeof(request))`, then loops
 * cellSpursEventFlagWait while `*(u32*)(request + 0x28)` is non-zero. So
 * `request` is a submitted decompression request and `+0x28` is its busy flag,
 * which the SPU task clears on completion.
 *
 * That means work IS queued and the wait is legitimate — the SPU side simply
 * never runs it. Dumping the request is the way to learn its layout, which is
 * what an HLE inflate would need. TM_REQDUMP=1.
 * ------------------------------------------------------------------------- */
#define REQ_DST     0x00
#define REQ_SRC     0x0C
#define REQ_SRCLEN  0x10
#define REQ_DSTLEN  0x18
#define REQ_BUF     0x14
#define REQ_DSTLEN2 0x24
#define REQ_PART_DST 0x1C   /* no in-place buffer: copy a slice of the block here */
#define REQ_PART_OFF 0x20   /* ...starting this far into the inflated block */
#define REQ_PART_LEN 0x24   /* ...this many bytes */
#define REQ_BUSY    0x28

extern "C" int tm_inflate(uint8_t* out, uint32_t out_cap, const uint8_t* src, uint32_t src_len);

/* The lifted Edge SPU task parks in WAIT_SIGNAL the instant it starts and
 * nothing in the runtime ever wakes it -- the title never calls
 * _cellSpursSendSignal, so whatever it does kick the task with, we do not model
 * it. This is the one point where the title is provably blocked on a queued
 * request, so kick the task here and give it a moment to answer. If it does
 * not, fall back to inflating on the host. */
extern "C" void spu_taskset_signal_task(uint32_t taskset_ea, uint32_t taskId);
extern "C" int tm_inflate_selftest(void);
extern "C" void tm_cache_damaged(void);

void TM_EDGE_WAIT_LIFTED(ppu_context* ctx);

/* Inflate a queued request on the host and clear its busy flag. Returns 1 if
 * it did. Both the completion wait and isDone() land here, from the main
 * thread and from FIOS's, so serialize: the inflate is in place and a second
 * pass over the same request would read its own output as the source. */
static int tm_edge_service(uint32_t req)
{
    static std::mutex m;
    std::lock_guard<std::mutex> lock(m);
    if (!req || !vm_read32(req + REQ_BUSY)) return 0;
    {
        const uint32_t dst    = vm_read32(req + REQ_DST);
        const uint32_t src    = vm_read32(req + REQ_SRC);
        const uint32_t srclen = vm_read32(req + REQ_SRCLEN);
        uint32_t dstlen       = vm_read32(req + REQ_DSTLEN);
        if (!dstlen) dstlen   = vm_read32(req + REQ_DSTLEN2);

        /* Edge decompresses IN PLACE: the request's +0x14 buffer holds the
         * compressed file (the +0x0C source points 0x45 bytes into it) and the
         * title parses the inflated result back out of that same buffer, not
         * out of +0x00. Writing to +0x00 left it parsing the still-compressed
         * bytes, which is why every member name came out empty or garbage.
         * Inflate to the host first so the source survives being overwritten. */
        const uint32_t inplace = vm_read32(req + REQ_BUF);
        if (src && srclen && dstlen && vm_base && (inplace || dst)) {
            /* Attribute the load time: how much of the wall clock between two
             * requests is actually spent inflating, and how much is the title
             * getting back here. A full archive is ~2900 blocks, so a hundred
             * milliseconds of round trip per block is ten minutes of loading. */
            using clk = std::chrono::steady_clock;
            static clk::time_point last;
            static double gap_ms = 0, work_ms = 0;
            const clk::time_point t0 = clk::now();
            if (last.time_since_epoch().count())
                gap_ms += std::chrono::duration<double, std::milli>(t0 - last).count();

            uint8_t* tmp = (uint8_t*)malloc(dstlen);
            int n = tmp ? tm_inflate(tmp, dstlen, vm_base + src, srclen) : -1;
            work_ms += std::chrono::duration<double, std::milli>(clk::now() - t0).count();
            last = clk::now();
            { static long long m = 0;
              if (++m % 512 == 0)
                  fprintf(stderr, "[edge] %lld blocks: %.1f ms/block round trip, "
                                  "%.2f ms/block inflating (%.0f%%)\n",
                          m, gap_ms / m, work_ms / m, 100.0 * work_ms / (gap_ms ? gap_ms : 1)); }
            /* TEMP TM_GUARD=lo:hi -- report an inflate whose output overlaps a guarded range. */
            { static uint32_t glo = 1, ghi = 0;
              if (glo == 1) { const char* e = getenv("TM_GUARD"); glo = 0;
                  if (e) { glo = (uint32_t)strtoul(e, nullptr, 16); const char* c = strchr(e, ':'); ghi = c ? (uint32_t)strtoul(c + 1, nullptr, 16) : 0; } }
              const uint32_t d0 = inplace ? inplace : dst;
              if (ghi && n > 0 && d0 < ghi && d0 + (uint32_t)n > glo)
                  fprintf(stderr, "[guard] edge inflate req=0x%08X writes 0x%08X..0x%08X (%d bytes, inplace=%d dstlen=%u)\n",
                          req, d0, d0 + (uint32_t)n, n, inplace ? 1 : 0, dstlen); }
            /* A request with no in-place buffer wants a slice of the block:
             * FIOS streaming an archive member (suburbs.pgm) asks for one 64K
             * block per request and keeps only [+0x20, +0x20 + +0x24), copied
             * to +0x1C. +0x00 is then a fixed scratch address in the title's
             * data, not the destination -- writing the whole block there
             * clobbered it and left the streamed geometry unloaded. */
            const uint32_t pdst = inplace ? 0 : vm_read32(req + REQ_PART_DST);
            const uint32_t poff = vm_read32(req + REQ_PART_OFF);
            const uint32_t plen = vm_read32(req + REQ_PART_LEN);
            if (n >= 0) {
                if (inplace)     memcpy(vm_base + inplace, tmp, (size_t)n);
                else if (pdst) { if (poff < (uint32_t)n) memcpy(vm_base + pdst, tmp + poff, std::min<size_t>(plen, (size_t)n - poff)); }
                else             memcpy(vm_base + dst,     tmp, (size_t)n);
            }
            free(tmp);
            static long long done = 0;
            if (n >= 0) {
                g_edge_dst = inplace ? inplace : dst;
                vm_write32(req + REQ_BUSY, 0);   /* the wait loop polls this */
                g_edge_bytes += (uint64_t)n;
                /* Track where the archive lands in RSX local memory. The UI
                 * samples a texture at local offset 0x2ACD800; knowing the
                 * inflated range says whether the loader ever writes there. */
                { const uint32_t d = inplace ? inplace : dst;
                  static uint32_t lo = 0xFFFFFFFFu, hi = 0;
                  static long long nloc = 0;
                  /* Same for main memory: the menu samples textures at
                   * 0x0AB55580 and friends, and those bytes read back as all
                   * zero, so record whether the archive writes anywhere near
                   * them. */
                  if (d < 0xC0000000u) {
                      static uint32_t mlo = 0xFFFFFFFFu, mhi = 0;
                      static long long nmain = 0;
                      if (d < mlo) mlo = d;
                      if (d + (uint32_t)n > mhi) mhi = d + (uint32_t)n;
                      if ((++nmain % 256) == 0)
                          fprintf(stderr, "[edge] main-memory writes: %lld blocks, "
                                          "0x%08X..0x%08X\n", nmain, mlo, mhi);
                  }
                  if (d >= 0xC0000000u) {
                      /* The UI texture sits 0x40000 below the lowest address
                       * the archive has been seen to write, so print the first
                       * destinations: if the stream is meant to start there and
                       * the opening blocks go missing, this shows it. */
                      if (nloc < 8)
                          fprintf(stderr, "[edge] local write #%lld -> 0x%08X + %d\n",
                                  nloc, d, n);
                      if (d < lo) lo = d;
                      if (d + (uint32_t)n > hi) hi = d + (uint32_t)n;
                      if ((++nloc % 256) == 0)
                          fprintf(stderr, "[edge] local-memory writes: %lld blocks, "
                                          "0x%08X..0x%08X\n", nloc, lo, hi);
                  } }
                /* A full archive load is thousands of 64K blocks; report
                 * progress periodically rather than capping and going quiet. */
                if (done++ < 4 || (done % 512) == 0)
                    fprintf(stderr, "[edge] inflated request 0x%08X: %u -> %d bytes "
                                    "(src 0x%08X -> dst 0x%08X) [#%lld, %llu MB total]\n",
                            req, srclen, n, src, inplace ? inplace : dst,
                            done, (unsigned long long)(g_edge_bytes >> 20));
                /* Fall through to the lifted body rather than returning: with the
                 * busy flag already clear it skips the event-flag wait but still
                 * runs the post-processing after it, which the caller depends on. */
                return 1;
            }
            static int warned = 0;
#ifdef _WIN32
            if (!warned) tm_cache_damaged();      /* boot_main.cpp */
#endif
            if (warned++ < 4)
                fprintf(stderr, "[edge] inflate FAILED for request 0x%08X "
                                "(src 0x%08X len %u -> dst 0x%08X cap %u); waiting instead\n",
                        req, src, srclen, dst, dstlen);
        }
    }
    return 0;
}

void TM_EDGE_WAIT(ppu_context* ctx)
{
    const uint32_t self = (uint32_t)ctx->gpr[3];
    const uint32_t req  = (uint32_t)ctx->gpr[4];

    static int on = -1;
    if (on < 0) { const char* e = getenv("TM_EDGE_HLE"); on = e ? atoi(e) : 1; }

    { static long long dumped = 0;
      if (getenv("TM_REQDUMP") && req && dumped++ < 4) {
          fprintf(stderr, "[edge] request 0x%08X raw:' + B + 'n", req);
          for (uint32_t o = 0; o < 0x40; o += 0x10)
              fprintf(stderr, "    +%02X: %08X %08X %08X %08X' + B + 'n", o,
                      vm_read32(req + o), vm_read32(req + o + 4),
                      vm_read32(req + o + 8), vm_read32(req + o + 12));
      } }

    { static long long calls = 0;
      if (getenv("TM_REQDUMP") && calls++ < 40)
          fprintf(stderr, "[edge] enter #%lld req=0x%08X busy=%u dst=0x%08X src=0x%08X "
                          "srclen=%u dstlen=%u/%u\n", calls, req,
                  req ? vm_read32(req + REQ_BUSY) : 0,
                  req ? vm_read32(req + REQ_DST) : 0,
                  req ? vm_read32(req + REQ_SRC) : 0,
                  req ? vm_read32(req + REQ_SRCLEN) : 0,
                  req ? vm_read32(req + REQ_DSTLEN) : 0,
                  req ? vm_read32(req + REQ_DSTLEN2) : 0); }

    if (req && getenv("TM_SPU_KICK")) {
        const char* ms = getenv("TM_SPU_KICK_MS");
        const int spins = (ms ? atoi(ms) : 200) / 5;
        /* Signalling a taskset with nothing parked is a no-op, so poke them all
         * rather than guess which one owns the Edge task. */
        for (int i = 0; i < g_ntasksets; i++)
            for (uint32_t t = 0; t < 4; t++)
                spu_taskset_signal_task(g_tasksets[i], t);
        for (int i = 0; i < spins && vm_read32(req + REQ_BUSY); i++)
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        if (!vm_read32(req + REQ_BUSY)) {
            static int said = 0;
            if (said++ < 4) fprintf(stderr, "[edge] SPU task serviced request 0x%08X\n", req);
            ctx->gpr[3] = 0;
            return;
        }
    }

    if (on && req && tm_edge_service(req)) {
        TM_EDGE_WAIT_LIFTED(ctx);
        return;
    }
    (void)self;
    TM_EDGE_WAIT_LIFTED(ctx);
}

/* isDone(this, request), BCES01010 0x00998638: returns busy == 0. FIOS's
 * archive reader polls it instead of calling the wait, so a request it
 * queued was never inflated: its streamed geometry (suburbs.pgm) stayed
 * whatever the buffer held before. Service the request here too. */
#ifdef TM_EDGE_ISDONE
void TM_EDGE_ISDONE_LIFTED(ppu_context* ctx);
void TM_EDGE_ISDONE(ppu_context* ctx)
{
    static int on = -1;
    if (on < 0) { const char* e = getenv("TM_EDGE_HLE"); on = e ? atoi(e) : 1; }
    if (on) tm_edge_service((uint32_t)ctx->gpr[4]);
    TM_EDGE_ISDONE_LIFTED(ctx);
}
#endif
#endif /* TM_EDGE_WAIT */

/* BCUS98106 by-address hooks: heap, pool. Meaningless on another binary,
 * where these addresses are other functions. */
#if TM_US_ADDRESS_HOOKS
/* TEMP TM_ALLOCTRACE=<size>: log the guest call chain of memalign requests of
 * exactly that size (the heap fills with 66200-byte blocks). */
void func_004DBEC4_lifted(ppu_context* ctx);
void func_004DBEC4(ppu_context* ctx)
{
    static long want = -1;
    if (want < 0) { const char* e = getenv("TM_ALLOCTRACE"); want = e ? atol(e) : 0; }
    if (want && ((long)(uint32_t)ctx->gpr[3] == want || (long)(uint32_t)ctx->gpr[4] == want)) {
        static long n = 0;
        if (n++ < 40) {
            fprintf(stderr, "[alloc] %ld lr=%08X", want, (uint32_t)ctx->lr);
            uint32_t sp = (uint32_t)ctx->gpr[1];
            for (int i = 0; i < 40 && sp; i++) {
                sp = vm_read32(sp + 4);           /* back chain (low word of 64-bit slot) */
                if (!sp) break;
                fprintf(stderr, " <%08X", vm_read32(sp + 0x14));   /* saved LR at +0x10 */
            }
            fprintf(stderr, "\n"); fflush(stderr);
        }
    }
    func_004DBEC4_lifted(ctx);
}

/* TM_HEAP_MB=<n>: the title's one general heap is a dlmalloc mspace over a
 * fixed 15 MB sys_memory block (func_004DBB70), and memalign traps when it is
 * full. Entering the match fills it with Havok free-list blocks (66 KB each)
 * and every later allocation -- archive TOCs, texture pager -- fails.
 * Same sequence as the lifted body, with the size as a knob.
 * ponytail: workaround until it is known why this port needs more than 15 MB. */
void func_004DBB70_lifted(ppu_context* ctx);
void func_00979450(ppu_context* ctx);
void func_004DC490(ppu_context* ctx);
void func_004DBB70(ppu_context* ctx)
{
    const char* e = getenv("TM_HEAP_MB");
    const uint32_t mb = e ? (uint32_t)atoi(e) : 15;
    if (mb <= 15) { func_004DBB70_lifted(ctx); return; }
    const uint32_t size = mb << 20, g = 0x017B0000u;
    const uint64_t lr = ctx->lr;
    ctx->gpr[3] = g + 0xB40; ctx->gpr[11] = 0x160; lv2_syscall(ctx);   /* get_user_memory_size */
    ctx->gpr[3] = size; ctx->gpr[4] = 0x400; ctx->gpr[5] = g + 0xB38;
    ctx->gpr[11] = 0x15C; lv2_syscall(ctx);                              /* sys_memory_allocate */
    fprintf(stderr, "[heap] TM_HEAP_MB=%u: allocate -> rc=0x%X base=0x%08X\n",
            mb, (uint32_t)ctx->gpr[3], vm_read32(g + 0xB38));
    if ((uint32_t)ctx->gpr[3]) { ctx->lr = lr; func_004DBB70_lifted(ctx); return; }
    ctx->gpr[3] = vm_read32(g + 0xB38); ctx->gpr[4] = size;
    ctx->lr = TM_HEAP_LR_MSPACE; func_00979450(ctx); while (g_trampoline_fn) { void (*tf)(void*) = g_trampoline_fn; g_trampoline_fn = 0; tf((void*)ctx); }  /* create_mspace_with_base */
    vm_write32(g + 0xB3C, (uint32_t)ctx->gpr[3]);
    ctx->lr = TM_HEAP_LR_2; func_004DC490(ctx); while (g_trampoline_fn) { void (*tf)(void*) = g_trampoline_fn; g_trampoline_fn = 0; tf((void*)ctx); }
    ctx->lr = lr;
}

/* TEMP diag: the match's first frame waits in func_00678CE8 for
 * [0x019307A4+0x2C] to reach 0 and never sees it. No PPU store in the image
 * writes a non-zero value there, so log whether the pool init (0x00676ED8)
 * ran, what the pool looks like at the wait, and when the word changes. */
void func_00676ED8_lifted(ppu_context* ctx);
void func_00676ED8(ppu_context* ctx)
{
    fprintf(stderr, "[pool] init(%u) lr=0x%08X\n", (uint32_t)ctx->gpr[3], (uint32_t)ctx->lr);
    fflush(stderr);
    func_00676ED8_lifted(ctx);
}
#endif /* TM_US_ADDRESS_HOOKS */
static void tm_pool_dump(const char* why)
{
    fprintf(stderr, "[pool] %s:", why);
    for (uint32_t o = 0; o < 0x40; o += 4) fprintf(stderr, " %08X", vm_read32(TM_PARTICLE_POOL + o));
    fprintf(stderr, "\n"); fflush(stderr);
}
#if TM_US_ADDRESS_HOOKS
void func_00678CE8_lifted(ppu_context* ctx);
void func_00678CE8(ppu_context* ctx)
{
    static int n = 0;
    if (vm_read32(TM_PARTICLE_COUNT) && n++ < 4) {
        char b[48]; snprintf(b, sizeof b, "wait lr=0x%08X", (uint32_t)ctx->lr); tm_pool_dump(b);
    }
    /* TM_POOL_NOWAIT=1: give up after ~200 ms instead of sleep-polling forever.
     * ponytail: stand-in until whatever leaves the word at 1 is found. */
    static int nowait = -1;
    if (nowait < 0) nowait = getenv("TM_POOL_NOWAIT") ? 1 : 0;
    if (nowait) {
        /* TM_POOL_NOWAIT=<n>: give the producer n polls of 100 us (default 0). */
        static int polls = -1; if (polls < 0) polls = atoi(getenv("TM_POOL_NOWAIT"));
        for (int i = 0; i < polls && vm_read32(TM_PARTICLE_COUNT); i++)
            std::this_thread::sleep_for(std::chrono::microseconds(100));
        return;
    }
    func_00678CE8_lifted(ctx);
}

/* ---------------------------------------------------------------------------
 * Havok hkJobQueue mode change, guest 0x00A23140 (BCUS98106): (jq, mode) ->
 * old mode. The physics step calls it with 0 at 0x00B55F68 and puts the old
 * mode back at 0x00B57454. Going to mode <= 0 it takes jq's lock (lwmutex at
 * jq+0x10, then the CellSyncMutex at jq+0 the SPU tasks use), wakes every
 * waiter, and zeroes, in the DynamicData block at [jq+0x30],
 * numRunningSpuTasks (+0x34) and lane 0 of record[t].running / .idle
 * (+0x40 / +0x50 + 48t, t < 0x13).
 * An SPU task still in its idle wait at that point owns one count in each:
 * when it gives up it decrements them (image 5 at LS 0x4950/0x3170, image 3 at
 * 0x3ED8) and leaves -1. The master (image 5, 0x43C4/0x37D0) and the PPU
 * (0x00A28208) only start a worker for a queue whose idle count is 0, so a
 * later job in queue 1 is never taken and the main thread waits at 0x00A285D4
 * for good (freeze A). The runtime's decrementer makes that idle wait far
 * longer than on hardware, which is why the reset meets live tasks here.
 * TM_HAVOK_RESET_WAIT=<ms> (default 5; 0 = lifted body only):
 *  1. outside the lock, wait up to <ms> for the tasks to go quiet
 *     (+0x34 <= 0 and no idle count > 0);
 *  2. take jq's lock the way the guest does, snapshot the counts and run the
 *     lifted body (it finds its own thread as owner and only bumps the depth,
 *     so the reset happens inside this same lock);
 *  3. if the snapshot was not quiet, put back what live tasks still own:
 *     negatives stay 0, positives are kept, so their exit decrements land on
 *     0 and not -1. A stale positive kept this way is cleared by the next
 *     quiet reset; a positive running count does not block a launch (0x37D0
 *     and 0x00A28208 test idle), a negative idle count does. */
void func_00A23140_lifted(ppu_context* ctx);

static inline void tm_guest_call(ppu_context* ctx, void (*fn)(ppu_context*), uint64_t lr)
{
    ctx->lr = lr; fn(ctx);
    while (g_trampoline_fn) { void (*tf)(void*) = g_trampoline_fn; g_trampoline_fn = 0; tf((void*)ctx); }
}

/* jq's lock as 0x00A231E4 takes it: owner tid (u64) at jq+8, depth at jq+4. */
static void tm_jq_lock(ppu_context* ctx, uint32_t jq)
{
    tm_guest_call(ctx, func_00A2DEB4, TM_ADDR(0x00A231ECull, 0x00A2402Cull));
    const uint64_t tid = ctx->gpr[3];
    if (vm_read64(jq + 0x8) == tid) { vm_write32(jq + 0x4, vm_read32(jq + 0x4) + 1); return; }
    ctx->gpr[3] = jq + 0x10; ctx->gpr[4] = 0;
    tm_guest_call(ctx, func_00C79304, TM_ADDR(0x00A23214ull, 0x00A24054ull));            /* sys_lwmutex_lock */
    for (;;) {
        ctx->gpr[3] = jq;
        tm_guest_call(ctx, func_00C78EDC, TM_ADDR(0x00A23228ull, 0x00A24068ull));        /* cellSyncMutexTryLock */
        if ((int32_t)ctx->gpr[3] == 0) break;
        std::this_thread::yield();
    }
    vm_write64(jq + 0x8, tid);
    vm_write32(jq + 0x4, 1);
}

static void tm_jq_unlock(ppu_context* ctx, uint32_t jq)
{
    const int32_t d = (int32_t)vm_read32(jq + 0x4) - 1;
    vm_write32(jq + 0x4, (uint32_t)d);
    if (d > 0) return;
    vm_write64(jq + 0x8, ~0ull);
    ctx->gpr[3] = jq;
    tm_guest_call(ctx, func_00C78E6C, TM_ADDR(0x00A2331Cull, 0x00A2415Cull));            /* cellSyncMutexUnlock */
    ctx->gpr[3] = jq + 0x10;
    tm_guest_call(ctx, func_00C7933C, TM_ADDR(0x00A2332Cull, 0x00A2416Cull));            /* sys_lwmutex_unlock */
}

void func_00A23140(ppu_context* ctx)
{
    static int wait_ms = -1;
    if (wait_ms < 0) {
        const char* e = getenv("TM_HAVOK_RESET_WAIT");
        wait_ms = e ? atoi(e) : 5;
        if (wait_ms < 0) wait_ms = 0;
        fprintf(stderr, "[havok-reset] %s (TM_HAVOK_RESET_WAIT=%d ms)\n", wait_ms ? "on" : "off", wait_ms);
    }
    const uint32_t jq = (uint32_t)ctx->gpr[3];
    const int32_t mode = (int32_t)ctx->gpr[4];
    { extern uint32_t g_tm_havok_jq; g_tm_havok_jq = jq; }   /* TM_HAVOK_DUMP */
    /* Only the mode <= 0 change resets; everything else is a plain store. */
    if (!wait_ms || mode > 0 || (int32_t)vm_read32(jq + 0x78) == mode) { func_00A23140_lifted(ctx); return; }

    enum { NT = 0x13 };
    const uint32_t blk = vm_read32(jq + 0x30);
    auto quiet = [blk]() {
        if ((int32_t)vm_read32(blk + 0x34) > 0) return false;
        for (uint32_t t = 0; t < NT; t++)
            if ((int32_t)vm_read32(blk + 0x50 + 0x30 * t) > 0) return false;
        return true;
    };
    const auto t0 = std::chrono::steady_clock::now();
    const auto deadline = t0 + std::chrono::milliseconds(wait_ms);
    while (!quiet() && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::microseconds(50));
    const long waited_us = (long)std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - t0).count();

    const uint64_t lr = ctx->lr, r2 = ctx->gpr[2], r4 = ctx->gpr[4];
    const uint32_t cr = ctx->cr;
    tm_jq_lock(ctx, jq);
    int32_t n34 = (int32_t)vm_read32(blk + 0x34), run[NT], idl[NT];
    bool live = n34 > 0;
    for (uint32_t t = 0; t < NT; t++) {
        run[t] = (int32_t)vm_read32(blk + 0x40 + 0x30 * t);
        idl[t] = (int32_t)vm_read32(blk + 0x50 + 0x30 * t);
        if (idl[t] > 0) live = true;
    }
    ctx->gpr[3] = jq; ctx->gpr[4] = r4;
    tm_guest_call(ctx, func_00A23140_lifted, lr);
    const uint64_t ret = ctx->gpr[3];
    if (live) {
        int32_t keep34 = n34 > 0 ? n34 : 0, sum = 0;
        for (uint32_t t = 0; t < NT; t++) {
            const int32_t i = idl[t] > 0 ? idl[t] : 0;
            const int32_t r = run[t] > i ? run[t] : i;
            vm_write32(blk + 0x50 + 0x30 * t, (uint32_t)i);
            vm_write32(blk + 0x40 + 0x30 * t, (uint32_t)r);
            sum += i;
        }
        if (keep34 < sum) keep34 = sum;
        vm_write32(blk + 0x34, (uint32_t)keep34);
    }
    tm_jq_unlock(ctx, jq);
    ctx->gpr[3] = ret; ctx->gpr[2] = r2; ctx->cr = cr; ctx->lr = lr;

    static unsigned n_all = 0, n_live = 0;
    n_all++;
    if (live && ++n_live <= 8)
        fprintf(stderr, "[havok-reset] reset %u: tasks alive after %ld us, counts kept: +34=%d "
                        "run[0]=%d idle[0]=%d run[1]=%d idle[1]=%d\n",
                n_all, waited_us, n34, run[0], idl[0], run[1], idl[1]);
    if (n_all == 1 || (n_all & 1023) == 0)
        fprintf(stderr, "[havok-reset] %u reset(s), %u with live tasks (last wait %ld us)\n",
                n_all, n_live, waited_us);
}
#endif /* TM_US_ADDRESS_HOOKS */
extern "C" void ppu_dump_guest_stack(ppu_context* ctx, const char* tag);
extern ppu_context* g_tm_main_ctx;
uint32_t g_tm_havok_jq = 0;   /* the Havok hkJobQueue the mode hook last saw */
extern "C" void tm_pool_tick(void)
{
    /* TM_HAVOK_DUMP=<s>: the Havok job queue's counters every <s> seconds
     * (and the main thread's guest chain), to see what a freeze waits on. */
    { static int every = -1; if (every < 0) { const char* e = getenv("TM_HAVOK_DUMP"); every = e ? (atoi(e) > 0 ? atoi(e) : 5) : 0; }
      static auto next = std::chrono::steady_clock::now();
      const uint32_t jq = g_tm_havok_jq;
      if (every && jq && vm_base && std::chrono::steady_clock::now() >= next) {
          next = std::chrono::steady_clock::now() + std::chrono::seconds(every);
          const uint32_t blk = vm_read32(jq + 0x30);
          fprintf(stderr, "[havok] jq=0x%08X mode=%d lock=%08X lw=%08X/%08X blk=0x%08X spuRunning=%d", jq,
                  (int32_t)vm_read32(jq + 0x78), vm_read32(jq), vm_read32(jq + 0x10), vm_read32(jq + 0x14), blk,
                  blk ? (int32_t)vm_read32(blk + 0x34) : 0);
          if (blk && blk < 0x40000000u) {
              for (uint32_t t = 0; t < 0x13; t++) {
                  const uint32_t r = blk + 0x30 + 0x30 * t;
                  int any = 0; for (uint32_t o = 0; o < 0x30; o += 4) any |= vm_read32(r + o) != 0;
                  if (!any) continue;
                  fprintf(stderr, " | q%u:", t);
                  for (uint32_t o = 0; o < 0x30; o += 4) fprintf(stderr, " %X", vm_read32(r + o));
              }
          }
          fprintf(stderr, "\n");
          if (g_tm_main_ctx) { uint32_t sp = (uint32_t)g_tm_main_ctx->gpr[1];
              fprintf(stderr, "[havok] main lr=0x%08X chain", (uint32_t)g_tm_main_ctx->lr);
              for (int i = 0; i < 24 && sp > 0x01000000u && sp < 0x40000000u; i++) {
                  const uint32_t nsp = vm_read32(sp + 4); if (nsp <= sp) break;
                  fprintf(stderr, " %08X", vm_read32(nsp + 0x14)); sp = nsp; }
              fprintf(stderr, "\n"); }
      } }
    /* SPURS would schedule a task an SPU created as soon as it is ready; our
     * scheduler only looks on task exit. Poll the Taskset2s every ~20 ms. */
    { static auto nx = std::chrono::steady_clock::now();
      if (std::chrono::steady_clock::now() >= nx) { nx += std::chrono::milliseconds(20);
          for (int i = 0; i < g_ntasksets; i++) spu_taskset_start_pending(g_tasksets[i]); } }
    /* TEMP TM_MAINSTACK=1: main thread's guest stack every ~30 s. */
    { static int on = -1; if (on < 0) on = getenv("TM_MAINSTACK") ? 1 : 0;
      static auto next = std::chrono::steady_clock::now();
      if (on && g_tm_main_ctx && std::chrono::steady_clock::now() >= next) {
          next += std::chrono::seconds(atoi(getenv("TM_MAINSTACK")) > 1 ? atoi(getenv("TM_MAINSTACK")) : 10); { extern volatile long g_tm_players_upd, g_tm_frame_upd; fprintf(stderr, "[upd] players=%ld frame=%ld\n", g_tm_players_upd, g_tm_frame_upd); } fprintf(stderr, "[query-count] %u\n", vm_read32(TM_QUERY_COUNT)); { uint32_t sp = (uint32_t)g_tm_main_ctx->gpr[1]; fprintf(stderr, "[mainchain] lr=0x%08X", (uint32_t)g_tm_main_ctx->lr); for (int i = 0; i < 40 && sp > 0x01000000u && sp < 0x40000000u; i++) { const uint32_t nsp = vm_read32(sp + 4); if (nsp <= sp) break; fprintf(stderr, " %08X", vm_read32(nsp + 0x14)); sp = nsp; } fprintf(stderr, "\n"); } ppu_dump_guest_stack(g_tm_main_ctx, "main"); { if (g_tm_postfx_ctx) { uint32_t sp = (uint32_t)g_tm_postfx_ctx->gpr[1]; fprintf(stderr, "[postfxchain] lr=0x%08X", (uint32_t)g_tm_postfx_ctx->lr); for (int i = 0; i < 40 && sp > 0x01000000u && sp < 0x40000000u; i++) { const uint32_t nsp = vm_read32(sp + 4); if (nsp <= sp) break; fprintf(stderr, " %08X", vm_read32(nsp + 0x14)); sp = nsp; } fprintf(stderr, "\n"); } } const ppu_context* m = g_tm_main_ctx; fprintf(stderr, "[main-fpr] f14=%g f18=%g f25=%g f13=%g f30=%g f31=%g\n", m->fpr[14], m->fpr[18], m->fpr[25], m->fpr[13], m->fpr[30], m->fpr[31]); } }
    static uint32_t last = 0; static int n = 0;
    if (!vm_base) return;
    /* TEMP TM_TS2DUMP=<taskset ea>: every ~20 s, the 128 task_exit_code states
     * (byte14:byte15) and the taskset enabled/running bitsets. */
    { static uint32_t ts = 1; if (ts == 1) { const char* e = getenv("TM_TS2DUMP"); ts = e ? (uint32_t)strtoul(e, nullptr, 16) : 0; }
      static auto nx = std::chrono::steady_clock::now();
      if (ts && g_ntasksets) ts = g_tasksets[g_ntasksets - 1];   /* the newest Taskset2 */
      if (ts && std::chrono::steady_clock::now() >= nx) { nx += std::chrono::seconds(20);
          char b[128 * 3 + 1]; int p = 0;
          for (uint32_t t = 0; t < 64; t++) { const uint32_t e = ts + 0x1980 + 16 * t;
              p += snprintf(b + p, sizeof b - p, "%X%X ", vm_read8(e + 14) & 15, vm_read8(e + 15)); }
          fprintf(stderr, "[ts2] run=%08X rdy=%08X pnd=%08X ena=%08X sig=%08X wait=%08X | ti1: %08X %08X %08X %08X %08X %08X exit:%.48s\n",
                  vm_read32(ts + 0x00), vm_read32(ts + 0x10), vm_read32(ts + 0x20), vm_read32(ts + 0x30), vm_read32(ts + 0x40), vm_read32(ts + 0x50),
                  vm_read32(ts + 0x80 + 0x30), vm_read32(ts + 0x84 + 0x30), vm_read32(ts + 0x90 + 0x30), vm_read32(ts + 0x94 + 0x30), vm_read32(ts + 0x98 + 0x30), vm_read32(ts + 0x9C + 0x30), b); } }
    /* TEMP TM_GUARD: log when the first words of the guarded range change. */
    { static uint32_t g = 1; if (g == 1) { const char* e = getenv("TM_GUARD"); g = e ? (uint32_t)strtoul(e, nullptr, 16) : 0; }
      static uint32_t prev[8]; static int k = 0;
      if (g && k < 60) { uint32_t cur[8]; for (int i = 0; i < 8; i++) cur[i] = vm_read32(g + 0x1A80 + 4 * i);
          if (memcmp(cur, prev, sizeof cur)) { k++; memcpy(prev, cur, sizeof cur);
              fprintf(stderr, "[guard-mem] 0x%08X: %08X %08X %08X %08X %08X %08X %08X %08X\n", g + 0x1A80,
                      cur[0], cur[1], cur[2], cur[3], cur[4], cur[5], cur[6], cur[7]); } } }
    /* TEMP TM_PEEK=<ea>: log the 32 bytes at ea whenever they change. */
    { static uint32_t g = 1; if (g == 1) { const char* e = getenv("TM_PEEK"); g = e ? (uint32_t)strtoul(e, nullptr, 16) : 0; }
      static uint32_t prev[8]; static int k = 0;
      if (g && k < 300) { uint32_t cur[8]; for (int i = 0; i < 8; i++) cur[i] = vm_read32(g + 4 * i);
          if (memcmp(cur, prev, sizeof cur)) { k++; memcpy(prev, cur, sizeof cur);
              fprintf(stderr, "[peek] 0x%08X: %08X %08X %08X %08X %08X %08X %08X %08X\n", g,
                      cur[0], cur[1], cur[2], cur[3], cur[4], cur[5], cur[6], cur[7]); } } }
    const uint32_t v = vm_read32(TM_PARTICLE_COUNT);
    if (v != last && n++ < 40) { char b[48]; snprintf(b, sizeof b, "change %08X->%08X", last, v); tm_pool_dump(b); }
    last = v;
}

/* Called from the guarded time-of-impact loop heads (tools/post_lift.py,
 * TOI_GUARD) when t + dt vs tEnd compares unordered: name the NaN operand. */
void tm_toi_nan(ppu_context* ctx)
{
    static int n = 0;
    if (n++ < 8) {
        fprintf(stderr, "[toi-nan] t=%g dt=%g tEnd=%g lr=0x%08X\n",
                ctx->fpr[25], ctx->fpr[18], ctx->fpr[14], (uint32_t)ctx->lr);
        fflush(stderr);
    }
}

/* TEMP diag: game frame progress, printed with TM_MAINSTACK. */
volatile long g_tm_players_upd, g_tm_frame_upd;
#if TM_US_ADDRESS_HOOKS
void func_000DB394_lifted(ppu_context* ctx);
void func_000DB394(ppu_context* ctx) { g_tm_players_upd++; func_000DB394_lifted(ctx); }
void func_0010C898_lifted(ppu_context* ctx);
void func_0010C898(ppu_context* ctx) { g_tm_frame_upd++; func_0010C898_lifted(ctx); }

/* TEMP diag: AI line-of-sight raycast; r5..r8 carry start/end as float pairs. */
void func_00514EF8_lifted(ppu_context* ctx);
void func_00514EF8(ppu_context* ctx)
{
    static long n = 0, bad = 0;
    auto f = [](uint64_t v, int hi) { uint32_t b = hi ? (uint32_t)(v >> 32) : (uint32_t)v; float x; memcpy(&x, &b, 4); return x; };
    const float sx = f(ctx->gpr[5], 1), sy = f(ctx->gpr[5], 0), sz = f(ctx->gpr[6], 1);
    const float ex = f(ctx->gpr[7], 1), ey = f(ctx->gpr[7], 0), ez = f(ctx->gpr[8], 1);
    const bool nan = sx != sx || sy != sy || sz != sz || ex != ex || ey != ey || ez != ez;
    if (nan) bad++;
    if ((++n % 20000) == 1 || (nan && bad < 6))
        fprintf(stderr, "[los] #%ld bad=%ld (%g,%g,%g)->(%g,%g,%g)\n", n, bad, sx, sy, sz, ex, ey, ez);
    func_00514EF8_lifted(ctx);
}

/* TEMP diag: world query. Log a window of calls once it has run away, to see
 * whether the same queries repeat (a cycle) or new ones keep coming. */
void func_0062EB40_lifted(ppu_context* ctx);
void func_0062EB40(ppu_context* ctx)
{
    static long n = 0;
    const long k = ++n;
    if (k >= 2000000 && k < 2000060)
        fprintf(stderr, "[query] #%ld lr=0x%08X r3=0x%08X r4=0x%08X r5=0x%08X r6=0x%08X r7=0x%08X r8=0x%08X [r3]=%08X %08X\n",
                k, (uint32_t)ctx->lr, (uint32_t)ctx->gpr[3], (uint32_t)ctx->gpr[4], (uint32_t)ctx->gpr[5],
                (uint32_t)ctx->gpr[6], (uint32_t)ctx->gpr[7], (uint32_t)ctx->gpr[8],
                ctx->gpr[3] ? vm_read32((uint32_t)ctx->gpr[3]) : 0, ctx->gpr[3] ? vm_read32((uint32_t)ctx->gpr[3] + 4) : 0);
    func_0062EB40_lifted(ctx);
}
#endif /* TM_US_ADDRESS_HOOKS */

/* TEMP diag: segment raycast loop in func_00630150 -- t (v28) += step (v27)
 * until t >= tmax (v26). Report the lanes once the loop has clearly run away. */
void tm_seg_probe(ppu_context* ctx)
{
    static long n = 0;
    if (++n != 1000000 && n != 1000001) return;
    float t[4], st[4], mx[4];
    for (int i = 0; i < 4; i++) {
        uint32_t a, b, c;
        memcpy(&a, (uint8_t*)&ctx->vr[28] + 4 * i, 4); a = __builtin_bswap32(a); memcpy(&t[i], &a, 4);
        memcpy(&b, (uint8_t*)&ctx->vr[27] + 4 * i, 4); b = __builtin_bswap32(b); memcpy(&st[i], &b, 4);
        memcpy(&c, (uint8_t*)&ctx->vr[26] + 4 * i, 4); c = __builtin_bswap32(c); memcpy(&mx[i], &c, 4);
    }
    fprintf(stderr, "[seg] iter=%ld t=(%g %g %g %g) step=(%g %g %g %g) tmax=(%g %g %g %g) cr=0x%08X\n",
            n, t[0], t[1], t[2], t[3], st[0], st[1], st[2], st[3], mx[0], mx[1], mx[2], mx[3], (uint32_t)ctx->cr);
}

/* ---------------------------------------------------------------------------
 * SPURS JobQueue (cellSpursJq). Every import of the library was a fake, so the
 * jobs the title pushes -- its visibility culling among them -- never ran: the
 * cull job's completion counter (0x019307D0) never cleared and every object's
 * visibility byte stayed 0, so the match drew no world at all.
 *
 * From the call site at 0x006789A8: push(jq, job, 0x40, tag, 1, 0, 1) hands a
 * 64-byte CellSpursJob64; sync(jq, 1 << tag, 1) runs before a tag is reused.
 * Jobs run on a pool of host workers standing in for the SPUs (binary staged
 * at LS 0, cellSpursJobMain2 context); sync waits until every job pushed on
 * the masked tags of that queue has finished. Running them on the pushing PPU
 * thread instead serialised ~1.6 s image jobs into the game's own frame.
 * ponytail: one global FIFO for all queues, 4 workers; no priorities or
 * readiness counts, add them if a title depends on them.
 * ------------------------------------------------------------------------- */
#include <condition_variable>
#include <deque>
#include <set>
#ifdef _WIN32
#include <process.h>
#include "rsx_live_draw.h"   /* rsx_live_draw_postfx_* */
#include "ps3emu/ps3_ftrace.h"   /* PS3_FTRACE: kind 16 = one JobQueue job (who = worker, a = binary, b = queue) */
#define TM_JQ_WORKER_FN static unsigned __stdcall
#else
#include <pthread.h>
#define TM_JQ_WORKER_FN static void*
#endif
extern "C" int spu_workload_dispatch_job(const uint8_t* image, uint32_t image_size,
                                         uint32_t job_ea, uint32_t job_desc_size);
struct TmJqItem { uint32_t jq, job, size, tag, bin, bin_size; bool sync, urgent; };
/* Jobs the title's main thread pushes go before the others: it waits for them several
 * times a frame, and with every worker busy on the post-FX lists more than half of that
 * wait was for a free worker. The post-FX pass has time to spare in a heavy frame.
 * Order within a queue stays. TM_JQ_PRIO=0 = plain order, =ab: boot_main.cpp switches it. */
extern "C" { volatile int g_tm_jq_prio = 1; }
static std::mutex s_jq_mx;
static std::condition_variable s_jq_done;
static std::deque<TmJqItem> s_jq_q;
static std::map<uint64_t, int> s_jq_pending;      /* (jq << 32 | tag) -> jobs queued or running */
static std::map<uint32_t, int> s_jq_running;      /* jq -> jobs a worker is running */
static volatile uint32_t s_jq_cur[16];             /* binary each worker is running, for [jq-stall] */
/* Jobs queued or running, read by the FIFO walker without s_jq_mx. An Edge
 * geometry job fills a self-JUMP hole in the command buffer with a CALL to its
 * ring segment; the walker must not give up on a park while one of them can
 * still do that (ps3recomp's g_gcm_park_hold_hook). */
static std::atomic<int> s_jq_outstanding{0};
static std::atomic<uint32_t> s_jq_ended{0};       /* jobs that have ended (tm_jq_circle) */
extern "C" int (*g_gcm_park_hold_hook)(uint32_t park_io, uint32_t put);
static int tm_jq_park_hold(uint32_t, uint32_t)
{
    return s_jq_outstanding.load(std::memory_order_relaxed) > 0;
}

/* Which jobs write the image the RSX is about to copy back from main memory
 * (ps3recomp's g_gcm_blit_wait_hook, cellGcmSys.c nv3089_wait_jobs).
 *
 * The final picture is composed by post-FX jobs over main-memory copies of
 * the frame's layers, and returns to the RSX through an NV3089 copy that
 * nothing orders after those jobs. Waiting for every job fixed the picture
 * and cost the frame rate (the next frame's Edge jobs are always there). So
 * the binaries that write that range are learned: for its first runs each
 * job binary is bracketed by a sparse checksum of the range, and one whose
 * runs change it at least half the time is a producer. A binary that merely
 * ran beside a producer changes it now and then, not half the time. The wait
 * then covers queued or running jobs of producers -- and of binaries still
 * being learned, so the picture is right from the first frame. */
#define TM_JQ_PROD_MAX 64
#define TM_JQ_PROD_LEARN_RUNS 24u
struct TmJqProd { uint32_t bin, runs, changed; int state; };   /* 0 learning, 1 producer, 2 not */
static TmJqProd s_jq_prod[TM_JQ_PROD_MAX];                     /* under s_jq_mx */
static int s_jq_prod_n;
static uint32_t s_jq_run_bin[16];                               /* under s_jq_mx: binary each worker runs */
static std::atomic<uint32_t> s_jq_watch_ea{0}, s_jq_watch_end{0};

/* Under s_jq_mx. NULL when the table is full: such a binary counts as "not". */
static TmJqProd* tm_jq_prod_find(uint32_t bin, bool add)
{
    for (int i = 0; i < s_jq_prod_n; i++) if (s_jq_prod[i].bin == bin) return &s_jq_prod[i];
    if (!add || s_jq_prod_n >= TM_JQ_PROD_MAX) return nullptr;
    TmJqProd* e = &s_jq_prod[s_jq_prod_n++];
    e->bin = bin; e->runs = 0; e->changed = 0; e->state = 0;
    return e;
}
static uint32_t tm_jq_watch_sum(void)
{
    const uint32_t ea = s_jq_watch_ea.load(std::memory_order_relaxed);
    const uint32_t end = s_jq_watch_end.load(std::memory_order_relaxed);
    uint32_t sum = 0;
    for (uint32_t a = ea & ~3u; a + 4 <= end; a += 1024) sum = sum * 31u + vm_read32(a);
    return sum;
}
static int tm_jq_blit_wait(uint32_t src_ea, uint32_t bytes)
{
    /* The range grows over the strips of one image; a copy from somewhere
     * else starts the learning over. */
    if (bytes && bytes <= (16u << 20)) {
        const uint32_t ea = s_jq_watch_ea.load(std::memory_order_relaxed);
        const uint32_t end = s_jq_watch_end.load(std::memory_order_relaxed);
        const uint32_t lo = ea && ea < src_ea ? ea : src_ea;
        const uint32_t hi = end > src_ea + bytes ? end : src_ea + bytes;
        if (!ea || hi - lo > (16u << 20)) {
            std::lock_guard<std::mutex> lk(s_jq_mx);
            s_jq_watch_ea.store(src_ea, std::memory_order_relaxed);
            s_jq_watch_end.store(src_ea + bytes, std::memory_order_relaxed);
            s_jq_prod_n = 0;
            fprintf(stderr, "[jq-prod] watching main memory 0x%08X..0x%08X for composite jobs\n",
                    src_ea, src_ea + bytes);
        } else if (lo != ea || hi != end) {
            s_jq_watch_ea.store(lo, std::memory_order_relaxed);
            s_jq_watch_end.store(hi, std::memory_order_relaxed);
        }
    }
    std::lock_guard<std::mutex> lk(s_jq_mx);
    for (const TmJqItem& q : s_jq_q) {
        const TmJqProd* e = tm_jq_prod_find(q.bin, false);
        if (!e ? s_jq_prod_n < TM_JQ_PROD_MAX : e->state != 2) return 1;
    }
    for (int w = 0; w < 6; w++) {
        if (!s_jq_run_bin[w]) continue;
        const TmJqProd* e = tm_jq_prod_find(s_jq_run_bin[w], false);
        if (!e ? s_jq_prod_n < TM_JQ_PROD_MAX : e->state != 2) return 1;
    }
    return 0;
}
extern "C" int (*g_gcm_blit_wait_hook)(uint32_t src_ea, uint32_t bytes);
extern "C" void spurs_job_set_spu_num(uint32_t n);
/* The first job a worker may run now, or -1; under s_jq_mx. A sync job starts once
 * every job pushed before it on its queue has finished: the queue is FIFO, so those
 * are the ones running. FIFO per queue, not across queues: a sync job waiting on its
 * own queue must not hold back the other queues' jobs behind it (a DeferredLighting
 * gate stalled 127 Edge and post-FX jobs while the Edge job it waited on spun on ring
 * space only they could free). */
static long tm_jq_pick(bool extra)
{
    for (int pass = g_tm_jq_prio ? 0 : 1; pass < 2; pass++) {
        uint32_t blocked[16]; int nb = 0;
        for (size_t i = 0; i < s_jq_q.size(); i++) {
            const TmJqItem& q = s_jq_q[i];
            bool skip = false;
            for (int b = 0; b < nb; b++) if (blocked[b] == q.jq) { skip = true; break; }
            if (skip) continue;
            if (q.sync && s_jq_running[q.jq] > 0) { if (nb < 16) blocked[nb++] = q.jq; continue; }
            if (pass == 0 && !q.urgent) { if (nb < 16) { blocked[nb++] = q.jq; continue; } break; }   /* its queue's later jobs stay behind it */
            /* an extra worker leaves the Edge queue alone, in order */
            if (extra && (q.jq == 0x4001B280u || q.bin == TM_ADDR(0x00D53000u, 0x00D53300u))) { if (nb < 16) blocked[nb++] = q.jq; continue; }
            return (long)i;
        }
    }
    return -1L;
}
/* Waking the workers. A push used to wake all of them (up to 16) for one job: a system
 * call each, a seventh of the title's main thread in a match, and then they all fought
 * for s_jq_mx. Now it wakes one that sleeps and may take a job that can run, and every
 * worker does the same once it has taken its own, so a list spreads by itself. Nothing
 * is lost: a worker always looks for a job before it sleeps, under the lock.
 * TM_JQ_WAKE1=0 = all, =ab: boot_main.cpp switches it. */
extern "C" { volatile int g_tm_jq_wake1 = 1; }
struct TmJqSleep { std::condition_variable cv; bool asleep = false; };
static TmJqSleep s_jq_sleep[16];                   /* asleep: under s_jq_mx */
/* May release the lock (the woken worker needs it at once). `all`: what a push or the
 * end of a job does with TM_JQ_WAKE1=0. */
static void tm_jq_wake(std::unique_lock<std::mutex>& lk, bool all)
{
    if (!g_tm_jq_wake1) {
        if (all) for (TmJqSleep& s : s_jq_sleep) if (s.asleep) { s.asleep = false; s.cv.notify_one(); }
        return;
    }
    if (s_jq_q.empty()) return;
    for (int extra = 0; extra < 2; extra++) {
        if (tm_jq_pick(extra != 0) < 0) return;    /* nothing for the six: nothing for the extra ones */
        for (int i = extra ? 6 : 0; i < (extra ? 16 : 6); i++)
            if (s_jq_sleep[i].asleep) {
                s_jq_sleep[i].asleep = false;
                lk.unlock();
                s_jq_sleep[i].cv.notify_one();
                return;
            }
    }
}
TM_JQ_WORKER_FN tm_jq_worker(void* arg)
{
    /* Workers 0-5 stand for the six SPUs. TM_JQ_EXTRA adds workers 6.. that
     * take any job except the Edge geometry ones, whose output rings and
     * labels are per SPU; they borrow an SPU number in 0-5. The post-FX
     * pass is ~0.7 CPU-seconds of jobs a frame and the walker waits for it:
     * two more workers took the menus from 6.2 to 7.3 fps on eight cores. */
    const bool tm_extra = (uintptr_t)arg >= 6;
    spurs_job_set_spu_num((uint32_t)((uintptr_t)arg % 6));
#ifdef _WIN32
    /* TM_JQ_AFFINITY=<hex>: the logical CPUs the workers may use (boot_main.cpp
     * keeps one core free of them for the sound mix). */
    if (const char* e = getenv("TM_JQ_AFFINITY"))
        SetThreadAffinityMask(GetCurrentThread(), (DWORD_PTR)strtoull(e, nullptr, 16));
#endif
    for (;;) {
        TmJqItem it;
        { std::unique_lock<std::mutex> lk(s_jq_mx);
          long idx;
          while ((idx = tm_jq_pick(tm_extra)) < 0) {
              TmJqSleep& me = s_jq_sleep[(uintptr_t)arg % 16];
              tm_jq_wake(lk, false);           /* a job this worker may not take */
              if (!lk.owns_lock()) lk.lock();
              if ((idx = tm_jq_pick(tm_extra)) >= 0) break;
              me.asleep = true;
              me.cv.wait(lk, [&] { return !me.asleep; });
          }
          it = s_jq_q[(size_t)idx]; s_jq_q.erase(s_jq_q.begin() + idx);
          s_jq_run_bin[(uintptr_t)arg % 16] = it.bin;   /* tm_jq_blit_wait: never between queue and worker */
          ++s_jq_running[it.jq];
          tm_jq_wake(lk, false); }
        /* Learning which binaries write the watched image (tm_jq_blit_wait). */
        bool prod_learn = false; uint32_t prod_before = 0;
        if (s_jq_watch_ea.load(std::memory_order_relaxed)) {
            { std::lock_guard<std::mutex> lk(s_jq_mx);
              const TmJqProd* e = tm_jq_prod_find(it.bin, true);
              prod_learn = e && e->state == 0; }
            if (prod_learn) prod_before = tm_jq_watch_sum();
        }
        s_jq_cur[(uintptr_t)arg % 16] = it.bin;
        const uint64_t ft0 = PS3_FT_ON() ? ps3_ft_now() : 0;
        int ran = spu_workload_dispatch_job(vm_base + it.bin, it.bin_size, it.job, it.size);
        if (ft0) ps3_ft_span(16, (uint32_t)(uintptr_t)arg, it.bin, it.jq, ft0, ps3_ft_now());
        s_jq_cur[(uintptr_t)arg % 16] = 0;
        const bool prod_changed = prod_learn && tm_jq_watch_sum() != prod_before;
        if (TM_CULL_JOB_BIN && it.bin == TM_CULL_JOB_BIN) { static int k = 0; if (k++ < 6) {  /* TEMP: the cull job */
            fprintf(stderr, "[jq-cull] job=0x%08X ran=%d counter=0x%08X\n", it.job, ran, vm_read32(TM_PARTICLE_COUNT)); } }
        { std::unique_lock<std::mutex> lk(s_jq_mx);
          if (prod_learn) {
              TmJqProd* e = tm_jq_prod_find(it.bin, false);
              if (e && e->state == 0) {
                  e->runs++;
                  if (prod_changed) e->changed++;
                  if (e->runs >= TM_JQ_PROD_LEARN_RUNS) {
                      /* any run that changed the image makes it a producer (TM_JQ_PROD_MIN runs out of 24, default 12) */
                      { static int mn = -1; if (mn < 0) { const char* v = getenv("TM_JQ_PROD_MIN"); mn = v ? atoi(v) : 12; }
                        e->state = e->changed >= (unsigned)mn ? 1 : 2; }
                      fprintf(stderr, "[jq-prod] job binary 0x%08X (queue 0x%08X): %u of %u runs changed "
                                      "the watched image -> %s\n", it.bin, it.jq, e->changed, e->runs,
                              e->state == 1 ? "composite producer, the copy-back waits for it"
                                            : "not a producer");
                  }
              }
          }
          s_jq_run_bin[(uintptr_t)arg % 16] = 0;
          --s_jq_pending[((uint64_t)it.jq << 32) | it.tag];
          --s_jq_running[it.jq];
          if (!g_tm_jq_wake1 && !s_jq_q.empty()) tm_jq_wake(lk, true); }   /* else its next pick wakes another */
        s_jq_outstanding.fetch_sub(1, std::memory_order_relaxed);
        s_jq_ended.fetch_add(1, std::memory_order_relaxed);
        s_jq_done.notify_all();
    }
}
/* Queues whose next pushed job must wait for every earlier job of that queue
 * (a _cellSpursJobQueuePortPushSync seen, see tm_jq_sync). Under s_jq_mx. */
static std::set<uint32_t> s_jq_sync_next;
static int tm_usleep(ppu_context* ctx, uint64_t usec);
extern "C" int (*g_sys_usleep_hook)(ppu_context* ctx, uint64_t usec);
/* wake = false: the caller pushes a list and wakes the workers itself. */
extern "C" unsigned long long ps3_ms_now(void);
static void tm_jq_circle(ppu_context* ctx);
static void tm_jq_push(ppu_context* ctx, bool sync, bool wake = true)
{
    static std::once_flag once;
    std::call_once(once, [] {    /* a job's spu_context + lifted call depth need a big stack */
        g_gcm_park_hold_hook = tm_jq_park_hold;
        g_sys_usleep_hook = tm_usleep;
        g_gcm_blit_wait_hook = tm_jq_blit_wait;
        const char* e = getenv("TM_JQ_WORKERS"); int nw = e ? atoi(e) : 4;
        if (nw > 6) nw = 6;   /* six SPUs: labels 0x80-0x85, one per SPU */
        { const char* x = getenv("TM_JQ_EXTRA"); int ne = x ? atoi(x) : 0;
          if (ne < 0) ne = 0; if (ne > 10) ne = 10;
          if (nw == 6) nw += ne; }
        for (int i = 0; i < nw; i++) {
#ifdef _WIN32
            _beginthreadex(nullptr, 16u << 20, tm_jq_worker, (void*)(uintptr_t)i, 0, nullptr);
#else
            pthread_t t;
            pthread_attr_t attr;
            pthread_attr_init(&attr);
            pthread_attr_setstacksize(&attr, 16u << 20);
            if (pthread_create(&t, &attr, tm_jq_worker, (void*)(uintptr_t)i) == 0)
                pthread_detach(t);
            pthread_attr_destroy(&attr);
#endif
        }
    });
    TmJqItem it;
    it.jq = (uint32_t)ctx->gpr[3]; it.job = (uint32_t)ctx->gpr[4];
    it.size = (uint32_t)ctx->gpr[5] ? (uint32_t)ctx->gpr[5] : 0x40;
    it.tag = (uint32_t)ctx->gpr[6] & 15;
    it.bin = (uint32_t)(vm_read64(it.job + 0) & ~1ull);
    it.bin_size = (uint32_t)vm_read16(it.job + 8) << 4;
    it.sync = sync;
    it.urgent = ctx->thread_id == 1;   /* the title's main thread */
    if (it.bin && it.bin_size) {
        /* Bounded like a real JobQueue: the deque used to grow without limit,
         * so when the title pushed faster than the workers ran, every job's
         * result (and the RSX waiting on it) arrived later and later -- the
         * menu fell from 30 fps to under 1 over a few minutes. TM_JQ_MAX
         * (default 64) caps it; the pusher waits for room, but at most 50 ms
         * per push, since a queued job may itself wait on the RSX, which may
         * wait on this thread. */
        static size_t s_max = 0, s_depth_seen = 0;
        if (!s_max) { const char* e = getenv("TM_JQ_MAX"); s_max = e ? (size_t)atoi(e) : 64; if (!s_max) s_max = (size_t)-1; }
        { std::unique_lock<std::mutex> lk(s_jq_mx);
          if (s_jq_q.size() >= s_max)
              for (int i = 0; i < 25 && !s_jq_done.wait_for(lk, std::chrono::milliseconds(2), [] { return s_jq_q.size() < s_max; }); i++)
                  if (ctx->thread_id == 1) tm_jq_circle(ctx);
          /* A PortPushSync before this push (tm_jq_sync): this job is the barrier. */
          if (s_jq_sync_next.erase(it.jq)) it.sync = true;
          s_jq_outstanding.fetch_add(1, std::memory_order_relaxed);
          ++s_jq_pending[((uint64_t)it.jq << 32) | it.tag];
          s_jq_q.push_back(it);
          if (s_jq_q.size() > s_depth_seen && s_jq_q.size() >= 32) {
              s_depth_seen = s_jq_q.size() + s_jq_q.size() / 2;   /* log at x1.5 steps */
              fprintf(stderr, "[jq] backlog reached %zu jobs\n", s_jq_q.size());
          }
          if (wake) tm_jq_wake(lk, true); }
    }
    ctx->gpr[3] = 0;
}
static void tm_jq_push_job(ppu_context* ctx) { tm_jq_push(ctx, false); }
/* _cellSpursJobQueuePortPushBody: the arguments read as PortPushJobBody2's
 * (port, job, sizeDesc, tag), then isSync in r7. Twisted Metal passes 1 in
 * both r6 and r7. */
static void tm_jq_port_push(ppu_context* ctx) { tm_jq_push(ctx, ctx->gpr[7] != 0); }
/* _cellSpursJobQueuePortPushJobListBody(port, CellSpursJobList* list, ?, tag,
 * isSync): a CellSpursJobList is { u32 numJobs; u32 sizeOfJob; u64 eaJobList },
 * numJobs descriptors of sizeOfJob bytes laid end to end. Each goes through the
 * single-job push, keyed on the same port and tag, so the port's sync waits for
 * all of them. Twisted Metal's post-FX (SpuPostFX.cpp) pushes its passes this
 * way, lists of 16 to 64 jobs over the image, the bloom and the depth copied
 * out to main memory; unhandled, the call faked CELL_OK and none of them ran. */
#ifdef _WIN32
/* TM_PFX_CAPTURE=<existing folder>: creating <folder>/go records one post-FX pass:
 * the guest memory before it (base.bin) and, after each job list, the job
 * descriptors' place and every 4 KB page that changed (NN_<job binary>.bin).
 * Files are records { u32 ea, u32 bytes, data }; a stage file starts with
 * { u32 list ea, jobs, stride, first job ea }. Game data: never commit.
 * Read them with tools/dev/pfx_capture.py. */
struct TmPfxCap { const char* dir; int state, stage; uint32_t head[4], bin; std::map<uint32_t, std::vector<uint8_t>> mem; };
static TmPfxCap s_pfx = { nullptr, -1, 0, {0}, 0, {} };
static void tm_pfx_regions(void (*fn)(uint32_t, uint32_t, FILE*), FILE* f)
{
    MEMORY_BASIC_INFORMATION mi;
    for (uint64_t a = 0x10000; a < 0xD0000000ull; ) {
        if (!VirtualQuery(vm_base + a, &mi, sizeof mi)) break;
        uint64_t end = (uint64_t)((uint8_t*)mi.BaseAddress - vm_base) + mi.RegionSize;
        if (end > 0xD0000000ull) end = 0xD0000000ull;
        const bool rd = mi.State == MEM_COMMIT && (mi.Protect & 0xFF) != PAGE_NOACCESS && !(mi.Protect & PAGE_GUARD);
        if (rd) for (uint64_t p = a; p < end; p += 0x100000)
            fn((uint32_t)p, (uint32_t)(end - p < 0x100000 ? end - p : 0x100000), f);
        a = end;
    }
}
static void tm_pfx_rec(uint32_t ea, uint32_t n, const uint8_t* d, FILE* f) { uint32_t h[2] = { ea, n }; fwrite(h, 4, 2, f); fwrite(d, 1, n, f); }
static void tm_pfx_base(uint32_t ea, uint32_t n, FILE* f)
{
    std::vector<uint8_t>& v = s_pfx.mem[ea];
    v.assign(vm_base + ea, vm_base + ea + n);
    tm_pfx_rec(ea, n, v.data(), f);
}
static void tm_pfx_diff(uint32_t ea, uint32_t n, FILE* f)
{
    std::vector<uint8_t>& v = s_pfx.mem[ea];
    if (v.size() != n) v.assign(n, 0);
    for (uint32_t o = 0; o < n; o += 4096) {
        const uint32_t k = n - o < 4096 ? n - o : 4096;
        if (memcmp(&v[o], vm_base + ea + o, k) == 0) continue;
        memcpy(&v[o], vm_base + ea + o, k);
        tm_pfx_rec(ea + o, k, &v[o], f);
    }
}
static bool tm_jq_port_idle(uint64_t port);
static void tm_pfx_wait(uint32_t port)
{
    std::unique_lock<std::mutex> lk(s_jq_mx);
    s_jq_done.wait_for(lk, std::chrono::seconds(2), [&] { return tm_jq_port_idle(port); });
}
static void tm_pfx_close_stage(uint32_t port)
{
    tm_pfx_wait(port);
    char p[512]; snprintf(p, sizeof p, "%s/%02d_%06X.bin", s_pfx.dir, s_pfx.stage++, s_pfx.bin);
    FILE* f = fopen(p, "wb"); if (!f) return;
    fwrite(s_pfx.head, 4, 4, f);
    tm_pfx_regions(tm_pfx_diff, f);
    fclose(f);
}
/* Before (after = false) and after a job list is pushed. */
static void tm_pfx_capture(uint32_t port, uint32_t list, bool after)
{
    if (s_pfx.state < 0) { s_pfx.dir = getenv("TM_PFX_CAPTURE"); s_pfx.state = s_pfx.dir && *s_pfx.dir ? 1 : 0; }
    if (!s_pfx.state) return;
    const uint32_t first = (uint32_t)vm_read64(list + 8), bin = (uint32_t)(vm_read64(first) & ~1ull);
    if (s_pfx.state == 1) {
        if (after || (bin != 0x00E30480u && bin != 0x00E28D00u)) return;   /* the pass's first stage */
        char p[512]; snprintf(p, sizeof p, "%s/go", s_pfx.dir);
        if (GetFileAttributesA(p) == INVALID_FILE_ATTRIBUTES) return;
        DeleteFileA(p);
        snprintf(p, sizeof p, "%s/base.bin", s_pfx.dir);
        FILE* f = fopen(p, "wb"); if (!f) return;
        tm_pfx_wait(port);
        tm_pfx_regions(tm_pfx_base, f);
        fclose(f);
        s_pfx.state = 2; s_pfx.stage = 0; s_pfx.bin = 0;
    }
    if (!after) {
        if (s_pfx.bin) tm_pfx_close_stage(port);
        s_pfx.bin = bin; s_pfx.head[0] = list; s_pfx.head[1] = vm_read32(list);
        s_pfx.head[2] = vm_read32(list + 4); s_pfx.head[3] = first;
    } else if (bin == 0x00E52C80u) {                                       /* the last one */
        tm_pfx_close_stage(port);
        s_pfx.mem.clear(); s_pfx.bin = 0; s_pfx.state = 1;
        fprintf(stderr, "[pfx-capture] one pass written, %d stages\n", s_pfx.stage);
    }
}
#else
static void tm_pfx_capture(uint32_t, uint32_t, bool) {}
#endif
/* TM_GPU_POSTFX (default on, =0 off, =ab in turn): the end of the post-FX pass on
 * the graphics card (steps 8-26 of docs/postfx.md: particles, exposure, bloom, lens
 * flare, final colours; ps3recomp rsx_live_postfx.h). The title's lists for them are
 * not run: their parameters go to the renderer, which does the work when the title
 * uploads the picture. The switch is read at step 8, so a pass is never split.
 * Split screen is two views of 1024x352, one above the other: half of each list's jobs,
 * with parameters of their own. Left to the SPU jobs: any other picture size, the SPU MLAA (it works on the finished picture in main memory), a recording. */
extern "C" { volatile int g_tm_gpu_postfx = -1; }
/* TM_PS3_BLUR=1 (off): motion blur as long as on the PS3 at every frame rate. The title smears a picture along the way since the
 * picture before, 1/30 s there; at 60 that way is half as long. The way is made longer by as much as the frame is shorter than
 * 1/30 s; the title's longest smear stays the limit. Only on the graphics card (TM_GPU_POSTFX). F1 changes it at once. */
extern "C" { volatile int g_tm_ps3_blur = -1; }
static float tm_blur_longer(void)
{
    if (g_tm_ps3_blur < 0) { const char* e = getenv("TM_PS3_BLUR"); g_tm_ps3_blur = e && *e == '1'; }
    uint64_t b; double dt; memcpy(&b, vm_base + 0x017B0DF0u, 8); b = _byteswap_uint64(b); memcpy(&dt, &b, 8);      /* this frame's length, real seconds */
    return g_tm_ps3_blur && dt > 0.0005 && dt < 1.0 / 30.0 ? (float)(1.0 / 30.0 / dt) : 1.0f;
}
static float tm_f32(uint32_t ea) { const uint32_t v = vm_read32(ea); float f; memcpy(&f, &v, 4); return f; }
static bool tm_gpu_postfx(uint32_t n, uint32_t stride, uint32_t first)
{
    static thread_local bool on = false;                       /* this pass; SpuPostFX is the only thread that gets here */
    static rsx_postfx_params p;
    static uint32_t views = 1, half_bloom = 0;
    if (!n || (stride != 128u && stride != 512u)) return false;
    const uint32_t bin = (uint32_t)(vm_read64(first) & ~1ull);
    const auto w = [&](uint32_t i) { return vm_read32(first + 4u * i); };
    const auto job = [&](uint32_t v) { return first + n / views * v * stride; };        /* the first one of view v */
    const auto wv = [&](uint32_t v, uint32_t i) { return vm_read32(job(v) + 4u * i); };
    const auto words = [&](uint8_t* to, uint32_t ea, uint32_t bytes) {
        for (uint32_t i = 0; i < bytes; i += 4) { const uint32_t v = vm_read32(ea + i); memcpy(to + i, &v, 4); } };
    switch (bin) {
    case 0x00E28D00u: on = false; return false;                /* another first step, not known */
    case 0x00E30480u: {                                        /* the first step: distance at half size */
        on = false;
        if (g_tm_gpu_postfx < 0) { const char* e = getenv("TM_GPU_POSTFX"); g_tm_gpu_postfx = !(e && *e == '0'); }
        const uint32_t f = vm_read32(0x00F4A450u);
        const uint32_t k = f ? vm_read32(f + 4) : 0u, width = f ? vm_read32(f + 0xC) : 0u;
        if (!g_tm_gpu_postfx || n != 16u || !((k == 1u && width == 1280u) || (k == 2u && width == 1024u)) ||
            vm_read32(f + 8) != k - 1u || vm_read32(f + 0x10) != 704u || vm_read8(0x00F5B1D8u) || getenv("TM_PFX_CAPTURE") ||
            !rsx_live_draw_postfx_begin(width, k)) {
            rsx_live_draw_postfx_submit(nullptr);              /* the uploaded picture is a finished one */
            return false;
        }
        on = true; views = k; half_bloom = 0;
        memset(&p, 0, sizeof p);
        for (uint32_t v = 0; v < views; v++) { p.ao[v][0] = tm_f32(wv(v, 13) + 12); p.ao[v][1] = tm_f32(wv(v, 13) + 16); }
        return true;
    }
    case 0x00E50080u:                                          /* ambient occlusion */
        if (!on) return false;
        for (uint32_t v = 0; v < views; v++) {
            const uint32_t a = wv(v, 13);
            p.ao[v][2] = tm_f32(a + 8); p.ao[v][3] = tm_f32(a + 12); p.ao[v][4] = tm_f32(a + 24);
        }
        words(p.dirs, w(15), 4096);
        return true;
    case 0x00E4DE00u:                                          /* its blur, twice */
        if (!on) return false;
        for (uint32_t v = 0; v < views; v++) { p.ao[v][5] = tm_f32(wv(v, 117) + 12); p.ao[v][6] = tm_f32(wv(v, 117) + 16); }
        return true;
    case 0x00E1A080u:                                          /* the layers put together */
        if (!on) return false;
        rsx_live_draw_postfx_layers(w(15), w(16), w(17), w(19));
        return true;
    case 0x00E32480u: {                                        /* motion */
        if (!on) return false;
        const float wide = views == 2u ? 1024.0f : 1280.0f, high = 704.0f / (float)views, longer = tm_blur_longer();
        for (uint32_t v = 0; v < views; v++) {
            const uint32_t q = wv(v, 15);
            const auto f = [&](uint32_t i) { return tm_f32(q + 4u * i); };
            float* const o = p.motion[v];
            for (uint32_t i = 0; i < 3; i++) {
                o[i] = f(4 + i);
                o[4 + i] = (f(8 + i) - f(4 + i)) / high; o[8 + i] = (f(12 + i) - f(4 + i)) / wide;
                o[12 + i] = f(16 + i);
            }
            for (uint32_t i = 0; i < 5; i++) o[16 + i] = f(20 + i);
            o[18] *= longer;
            o[21] = 1.0f / (f(25) - f(26)); o[22] = -f(26) * o[21];
            o[24] = 1.0f / (f(28) - f(27)); o[25] = -f(27) * o[24];
            words(p.mats[v], wv(v, 17), 8192);
        }
        return true;
    }
    case 0x00E23E00u: case 0x00E34F00u:                        /* blur by distance, by motion */
        return on;
    case 0x00E17100u: {
        if (!on) return false;
        p.ea_picture = w(15);
        for (uint32_t v = 0; v < views; v++) {
            const uint32_t a = wv(v, 13);
            p.mix[v][0] = tm_f32(a + 16); p.mix[v][1] = tm_f32(a + 20) * 16.0f; p.mix[v][2] = tm_f32(a + 24) * 16.0f;
        }
        /* What the jobs would write now, from an earlier picture; the title reads it next pass. */
        float b[64];
        if (rsx_live_draw_postfx_brightness(b))
            for (uint32_t i = 0; i < 64; i++) { uint32_t v; memcpy(&v, &b[i], 4); vm_write32(w(19) + 4u * i, v); }
        return true;
    }
    case 0x00E56200u:
        if (on && !half_bloom) half_bloom = w(14);             /* the flare's source, view 0 */
        return on;
    case 0x00E0E400u: case 0x00E26C00u:                        /* bloom: the renderer has the chain */
        return on;
    case 0x00E2BB00u:
        if (!on) return false;
        for (uint32_t i = 0; i < n; i++) p.flare_on |= vm_read32(first + i * stride + 64) == half_bloom ? 1u : views > 1u ? 2u : 1u;
        for (uint32_t i = 0; i < 32; i++) p.flare[i] = tm_f32(w(13) + 4u * i);
        p.flare[32] = tm_f32(first + 76);
        return true;
    case 0x00E52C80u: {
        if (!on) return false;
        on = false;
        const uint32_t a = w(15) + 12;
        for (uint32_t v = 0; v < views; v++) {
        float* const fin = p.fin[v];
        const uint32_t j0 = job(v), last = j0 + (n / views - 1) * stride;
        for (uint32_t i = 0; i < 12; i++) fin[i] = tm_f32(a + 4u * i);      /* gain, white, A B C D E F, tint, saturation */
        for (uint32_t i = 0; i < 3; i++) fin[12 + i] = tm_f32(wv(v, 17) + 4u * i);
        fin[16] = tm_f32(j0 + 84); fin[17] = tm_f32(j0 + 88);
        fin[18] = tm_f32(j0 + stride + 92); fin[19] = tm_f32(last + 96);
        const float x = fin[1], A = fin[2], B = fin[3], C = fin[4], D = fin[5], E = fin[6], F = fin[7];
        fin[20] = 1.0f / ((x * (A * x + C * B) + D * E) / (x * (A * x + B) + D * F) - E / F);
        }
        for (uint32_t i = 0; i < 4096; i++) p.table[i] = vm_read8(w(13) + i);
        rsx_live_draw_postfx_submit(&p);
        return true;
    }
    }
    return false;
}
static void tm_jq_push_job_list(ppu_context* ctx)
{
    const uint32_t list = (uint32_t)ctx->gpr[4];
    const uint32_t n = vm_read32(list + 0), stride = vm_read32(list + 4);
    const uint32_t first = (uint32_t)vm_read64(list + 8);
    const uint64_t port = ctx->gpr[3], tag = ctx->gpr[6];
    const bool sync = ctx->gpr[7] != 0;
    if (tm_gpu_postfx(n, stride, first)) { ctx->gpr[3] = 0; return; }
    if (n && stride) tm_pfx_capture((uint32_t)port, list, false);
    for (uint32_t i = 0; i < n && stride; i++) {
        ctx->gpr[3] = port;
        ctx->gpr[4] = first + i * stride;
        ctx->gpr[5] = stride;
        ctx->gpr[6] = tag;
        /* The list waits as a whole, its jobs run side by side. Waking all
         * workers for every job of a 160-job list made the push itself take
         * 4 ms of the post-FX chain: wake them on the first few and the last,
         * and now and then, for a push that waits for queue room. */
        tm_jq_push(ctx, sync && i == 0, i < 3 || i + 1 == n || (i & 15) == 15);
    }
    if (n && stride) tm_pfx_capture((uint32_t)port, list, true);
    ctx->gpr[3] = 0;
}
extern "C" { volatile int g_tm_jq_sync_nb = 1, g_tm_nosleep = 1; }
static bool tm_jq_port_idle(uint64_t port);
/* Two sleeps of the title's main thread (g_sys_usleep_hook, ps3recomp sys_timer.c; TM_NOSLEEP=0 = as
 * written). RTApp's main loop sleeps 1 ms every frame to let other threads run: 6% of a frame at 60 fps,
 * and here they have cores of their own. func_004DE5FC polls a job port every 150 us, which Windows
 * makes 500 or more: wait for the end of a job instead. */
extern "C" int (*g_sys_usleep_hook)(ppu_context* ctx, uint64_t usec);

/* What the player hears goes through these threads of the title: the driver and the client of its audio engine, Sony's
 * mixer for the films, and the readers of songs and speech. Late once, they are heard, while a frame that is a little
 * later is not seen; so they go before the frame's work (SOUND_FIRST=0: they do not). */
extern "C" int (*g_ppu_sound_thread)(const char* name);   /* ps3recomp sys_ppu_thread.c */
static int tm_sound_thread(const char* name)
{
    static const std::string_view starts[] = { "brb", "_cellsurMixer", "_sys_Mixer", "_sys_mixer",
                                               "snd_stream_parsing", "fios scheduler", "fios mediathread" };
    const std::string_view is(name);
    return std::any_of(std::begin(starts), std::end(starts), [&](std::string_view s) { return is.substr(0, s.size()) == s; });
}
/* The engine's driver asks every 1000 us whether the mixer is through and gives it the next blocks then, so the mixer
 * stands still for the rest of that time, up to 1.5 ms a round. Its sleep ends with the mixer's run instead. The event
 * stays set until the driver comes: a run that ended while it was busy is not missed. TM_SOUND_WAKE=0: every 1000 us. */
extern "C" void (*g_spurs_sound_ran)(void);               /* ps3recomp cellSpurs.c */
extern "C" int ppu_prof_snapshot(int idx, unsigned* tid, unsigned* cia, const char** name);
static HANDLE s_mixer_done;                               /* none: TM_SOUND_WAKE=0 */
static void tm_mixer_ran(void) { SetEvent(s_mixer_done); }
static bool tm_is_sound_driver(const ppu_context* ctx)
{
    unsigned tid, cia;
    const char* name = nullptr;
    if (!ppu_prof_snapshot((int)ctx->thread_id - 1, &tid, &cia, &name) || !name || strncmp(name, "brbDriver", 9)) return false;
    fprintf(stderr, "[sound] the driver is thread %u, woken by the mixer\n", tid);
    return true;
}
static bool tm_sound_driver_wait(ppu_context* ctx)
{
    if (!s_mixer_done) return false;
    static thread_local const bool driver = tm_is_sound_driver(ctx);
    if (driver) WaitForSingleObject(s_mixer_done, 1);
    return driver;
}
static int tm_usleep(ppu_context* ctx, uint64_t usec)
{
    if (usec == 1000 && ctx->thread_id != 1 && tm_sound_driver_wait(ctx)) return 1;
#if defined(TM_TITLE_BCES01400)
    if (!g_tm_nosleep || ctx->thread_id != 1) return 0;
    const uint32_t lr = (uint32_t)ctx->lr;
    if (lr == 0x0064D088u && usec == 1000) return 1;
    if (lr == 0x004DE618u && usec == 150) {
        const uint64_t port = vm_read32((uint32_t)ctx->gpr[31] + 4);
        std::unique_lock<std::mutex> lk(s_jq_mx);
        s_jq_done.wait_for(lk, std::chrono::microseconds(500), [&] { return tm_jq_port_idle(port); });
        return 1;
    }
#endif
    return 0;
}
/* Before the title starts: its sound threads are made long before the first job. */
extern "C" void tm_sound_install(void)
{
    const char* e = getenv("TM_SOUND_WAKE");
    g_ppu_sound_thread = tm_sound_thread;
    if (!e || *e != '0') s_mixer_done = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (s_mixer_done) g_spurs_sound_ran = tm_mixer_ran;
    g_sys_usleep_hook = tm_usleep;
}
/* Waits until done() holds; the title's main thread looks at the circle below every 2 ms. */
template <class F> static void tm_jq_wait_all(ppu_context* ctx, std::unique_lock<std::mutex>& lk, F done)
{
    if (ctx->thread_id != 1) { s_jq_done.wait(lk, done); return; }
    while (!s_jq_done.wait_for(lk, std::chrono::milliseconds(2), done)) tm_jq_circle(ctx);
}
static void tm_jq_sync(ppu_context* ctx)
{
    const uint64_t jq = (uint32_t)ctx->gpr[3];
    const uint32_t mask = (uint32_t)ctx->gpr[4];
    /* NID 0x9396BE1D is _cellSpursJobQueuePortPushSync: on hardware a barrier
     * pushed INTO the queue, returning at once. Blocking the PPU here (as this
     * used to) keeps it from the cellGcmFlush right after (DeferredLighting,
     * lr 0x00647D6C), so the RSX never reaches the Edge holes, never frees ring
     * space, and the Edge jobs the sync waits for spin forever (mode B).
     * TM_JQ_PUSHSYNC=0 restores the blocking wait. */
    { static int on = -1; if (on < 0) { const char* e = getenv("TM_JQ_PUSHSYNC"); on = e ? atoi(e) : 1; }
#if defined(TM_TITLE_BCES01400)
      /* The main thread's other callers (occlusion, twice; light manager; depth pass) take each
       * descriptor new from the frame's memory, so nothing is written over while it waits in the
       * queue, and where the title does need the results it asks for them itself (PortTrySync,
       * func_004DE5FC). Blocking costs 1.5 of 16.7 ms a frame; TM_JQ_SYNC_NB=0 = block.
       * Kept on by the owner's choice (2026-12-25), with one open fault: one match in ~20 lost
       * its place in the command lists and the picture stopped. 4 runs each way did not repeat
       * it, so whether this is the cause is not known. If the picture stops, keep meta/run.log
       * ([FIFOBRANCH] lines) and compare with =0. */
      const uint32_t lr = (uint32_t)ctx->lr;
      const bool more = g_tm_jq_sync_nb && (lr == 0x0067CA40u || lr == 0x0067CA58u || lr == 0x006796BCu || lr == 0x0066D10Cu);
#else
      const bool more = false;
#endif
      if (on && (more || (uint32_t)ctx->lr == TM_ADDR(0x00647D6Cu, 0x00648ABCu))) {   /* only the DeferredLighting gate: other callers reuse static descriptors */
          std::lock_guard<std::mutex> lk(s_jq_mx);
          s_jq_sync_next.insert((uint32_t)jq);
          ctx->gpr[3] = 0;
          return;
      } }
    std::unique_lock<std::mutex> lk(s_jq_mx);
    auto done = [&] {
        for (uint32_t t = 0; t < 16; t++)
            if ((mask >> t & 1) && s_jq_pending[(jq << 32) | t] > 0) return false;
        return true;
    };
    /* A sync that has waited 5 s says what it waits for, once per call. */
    bool over = false;
    for (int i = 0; i < 2500 && !(over = s_jq_done.wait_for(lk, std::chrono::milliseconds(2), done)); i++)
        if (ctx->thread_id == 1) tm_jq_circle(ctx);
    if (!over) {
        static int n = 0;
        if (n++ < 8) {
            fprintf(stderr, "[jq-stall] sync jq=0x%08X mask=0x%X lr=0x%08X queued=%zu",
                    (uint32_t)jq, mask, (uint32_t)ctx->lr, s_jq_q.size());
            if (!s_jq_q.empty())
                fprintf(stderr, " front={jq=0x%08X tag=%u bin=0x%08X sync=%d}", s_jq_q.front().jq,
                        s_jq_q.front().tag, s_jq_q.front().bin, (int)s_jq_q.front().sync);
            for (auto& kv : s_jq_pending)
                if (kv.second > 0) fprintf(stderr, " pending[jq=0x%08X tag=%u]=%d",
                                           (uint32_t)(kv.first >> 32), (uint32_t)kv.first, kv.second);
            for (auto& kv : s_jq_running)
                if (kv.second > 0) fprintf(stderr, " running[jq=0x%08X]=%d", kv.first, kv.second);
            for (int w = 0; w < 6; w++)
                if (s_jq_cur[w]) fprintf(stderr, " worker%d=bin 0x%08X", w, s_jq_cur[w]);
            fputc(10, stderr);
        }
        tm_jq_wait_all(ctx, lk, done);
    }
    ctx->gpr[3] = 0;
}
/* cellSpursJobQueuePortSync(port) waits for every job pushed through the
 * port, whatever its tag; PortTrySync(port) answers without waiting. Twisted
 * Metal polls TrySync (sleeping while the answer is non-zero), then calls
 * PortSync. Both were unregistered and faked CELL_OK, so the title never
 * waited for its jobs. */
static bool tm_jq_port_idle(uint64_t port)
{
    for (uint32_t t = 0; t < 16; t++)
        if (s_jq_pending[(port << 32) | t] > 0) return false;
    return true;
}
static void tm_jq_port_sync(ppu_context* ctx)
{
    const uint64_t port = (uint32_t)ctx->gpr[3];
    std::unique_lock<std::mutex> lk(s_jq_mx);
    tm_jq_wait_all(ctx, lk, [&] { return tm_jq_port_idle(port); });
    ctx->gpr[3] = 0;
}
/* put = offset of the title's CellGcmContextData.current (guest pointer to the
 * context at 0x01A222C0), when the walker sits idle at the current put. */
extern "C" int32_t cellGcmAddressToOffset(uint32_t address, uint32_t* offset);
static void tm_jq_publish_put(ppu_context* ctx)
{
    const uint32_t gctx = vm_read32(TM_ADDR(0x01A222C0u, 0x01A22340u));
    if (!gctx) return;
    const uint32_t begin = vm_read32(gctx + 0), end = vm_read32(gctx + 4), cur = vm_read32(gctx + 8);
    if (!begin || cur < begin || cur > end) return;
    /* The runtime takes the out pointer as a GUEST address and writes there
     * big-endian. A host variable's address, cut to 32 bits, is a random
     * place in the title's memory: up to 0.3.0 this call wrote the put offset
     * over Havok's contacts in some sessions, and the physics job then read
     * the command buffer and could spin for ever (a match froze). The word
     * lies in the calling thread's own stack, below r1's 288-byte red zone. */
    const uint32_t out = ((uint32_t)ctx->gpr[1] - 0x200u) & ~15u;
    if (cellGcmAddressToOffset(cur, (uint32_t*)(uintptr_t)out) != 0) return;
    const uint32_t off = vm_read32(out);
    const uint32_t put = vm_read32(GCM_CONTROL_EA + 0), get = vm_read32(GCM_CONTROL_EA + 4);
    if (off == put || get != put) return;
    /* Forward within the segment the walker is in, or on into the other one: the title has two of 6 MB (tm_flush_frame_wait)
     * and ends a frame with a JUMP from one to the start of the other, where it writes the next frame. The walker then stands
     * on that JUMP. Up to 0.3.1 only the first case was allowed (as 1 MB segments), and the wait is always the second one. */
    const auto seg = [](uint32_t io) { return io >= 0x0F100000u && io < 0x0FD00000u ? (io - 0x0F100000u) / 0x00600000u + 1u : 0u; };
    if (!seg(off) || !seg(put)) return;
    if (seg(off) == seg(put)) { if (off < put) return; }
    else {
        const uint32_t w = vm_read32(put + 0x40000000u), to = w & 0x1FFFFFFCu;         /* io 0x0F100000 is ea 0x4F100000 */
        if ((w & 0xE0000003u) != 0x20000000u || seg(to) != seg(off) || to > off) return;
    }
    std::atomic_thread_fence(std::memory_order_release);
    vm_write32(GCM_CONTROL_EA + 0, off);
    SetEvent(cellGcm_fifo_kick_event());
    static unsigned long n = 0;
    if (++n <= 6 || (n & 1023) == 0)
        fprintf(stderr, "[jq-flush] PPU waits on jobs: put 0x%08X -> 0x%08X (#%lu)\n", put, off, n);
}
/* The circle: the main thread waits for its jobs, Edge jobs among them wait for room in their ring, only the RSX makes room, and
 * our walker stands idle at a put the title has not moved since. The title does not send its commands before the jobs end, so
 * nobody goes on until the runtime halts the jobs after 30 s (seen 2027-01-01, 5 s into an online match in 0.3.1 with three
 * workers; the fewer workers, the likelier: with four or more not seen yet). On the console the RSX still runs behind an earlier put. It is a circle only when, for TM_JQ_CIRCLE_MS
 * (default 4, 0 = never) without a break, the main thread has waited, the walker has stood at the same put with nothing to do and no
 * job has ended: an Edge job takes well under one millisecond. Then put goes to where the title has written. Under s_jq_mx. */
static void tm_jq_circle(ppu_context* ctx)
{
    static int limit = -1; if (limit < 0) { const char* e = getenv("TM_JQ_CIRCLE_MS"); limit = e ? atoi(e) : 4; }
    static uint64_t since = 0, last = 0; static uint32_t at = 0, ended = 0; static bool told = false; static int says = 0;
    const uint64_t now = (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();     /* GetTickCount64 goes in steps of 16 */
    const uint32_t put = vm_read32(GCM_CONTROL_EA + 0), get = vm_read32(GCM_CONTROL_EA + 4), n = s_jq_ended.load(std::memory_order_relaxed);
    const auto edge = s_jq_running.find(0x4001B280u);
    if (put != get || edge == s_jq_running.end() || edge->second <= 0) { since = 0; last = now; return; }
    if (!since || put != at || n != ended || now - last > 50) { since = last = now; at = put; ended = n; told = false; return; }
    last = now;
    const uint64_t ms = now - since;
    if (limit && ms >= (uint64_t)limit) { tm_jq_publish_put(ctx); if (vm_read32(GCM_CONTROL_EA + 0) != put) { since = 0; if (says++ < 20) fprintf(stderr, "[jq-circle] the jobs and the drawing waited for each other for %llu ms: opened at put 0x%08X\n", (unsigned long long)ms, put); return; } }
    if (ms >= 1000 && !told) {
        told = true;
        const uint32_t gctx = vm_read32(TM_ADDR(0x01A222C0u, 0x01A22340u));
        fprintf(stderr, "[jq-circle] standing for %llu ms: put=get=0x%08X, title at 0x%08X (0x%08X..0x%08X) lr=0x%08X, %zu queued, %d Edge running, labels", (unsigned long long)ms, put,
                gctx ? vm_read32(gctx + 8) : 0, gctx ? vm_read32(gctx) : 0, gctx ? vm_read32(gctx + 4) : 0, (uint32_t)ctx->lr, s_jq_q.size(), edge->second);
        for (uint32_t i = 0; i < 6; i++) fprintf(stderr, " %08X", vm_read32(0x20000800u + 16 * i));
        for (int w = 0; w < 16; w++) if (s_jq_cur[w]) fprintf(stderr, " worker%d=%08X", w, s_jq_cur[w]);
        fputc(10, stderr);
    }
}
static void tm_jq_port_try_sync(ppu_context* ctx)
{
    const uint64_t port = (uint32_t)ctx->gpr[3];
    std::lock_guard<std::mutex> lk(s_jq_mx);
    /* CELL_SPURS_JQ_ERROR_BUSY as ps3recomp's cellSpursJq.h names it; the
     * title only tests for non-zero. */
    ctx->gpr[3] = tm_jq_port_idle(port) ? 0 : 0x80410A05u;
    if (ctx->gpr[3] && ctx->thread_id == 1) tm_jq_circle(ctx);     /* the title asks again and again, without a cellGcmFlush first */
}

/* ---------------------------------------------------------------------------
 * Scrapyard Engine: stand-ins for five runtime calls that upstream PR #2's
 * boot_main/hle_extra make but ps3recomp master (v0.20.0) does not have yet
 * (they come from runtime work its author has not published). Each behaves
 * as the feature's default, "off":
 *   - GCM_PRESENT_EACH_FLIP / GCM_PRESENT_SNAPSHOT (both default 0) cannot
 *     be turned on; asking for them prints a note once.
 *   - cellGcm_take_flip_pending_each falls back to the synced gate those
 *     modes replace.
 *   - cellGcm_fifo_walker_offset reads the walker's get from the control
 *     registers (it cannot see the return offset inside a CALL).
 * They are bound with /alternatename, so a runtime that defines the real
 * functions wins without any change here.
 * ------------------------------------------------------------------------- */
extern "C" int cellGcm_take_flip_pending_synced(void);
extern "C" void tm_compat_set_present_each_flip(int on)
{
    if (on) fprintf(stderr, "[scrapyard] GCM_PRESENT_EACH_FLIP needs a newer ps3recomp; left off\n");
}
extern "C" void tm_compat_set_present_snapshot(int on)
{
    if (on) fprintf(stderr, "[scrapyard] GCM_PRESENT_SNAPSHOT needs a newer ps3recomp; left off\n");
}
extern "C" int tm_compat_take_flip_pending_each(void) { return cellGcm_take_flip_pending_synced(); }
extern "C" int tm_compat_present_snapshot(void) { return 0; }
extern "C" uint32_t tm_compat_fifo_walker_offset(void) { return vm_read32(GCM_CONTROL_EA + 4); }
#ifdef _MSC_VER
#pragma comment(linker, "/alternatename:cellGcm_set_present_each_flip=tm_compat_set_present_each_flip")
#pragma comment(linker, "/alternatename:cellGcm_set_present_snapshot=tm_compat_set_present_snapshot")
#pragma comment(linker, "/alternatename:cellGcm_take_flip_pending_each=tm_compat_take_flip_pending_each")
#pragma comment(linker, "/alternatename:rsx_live_draw_present_snapshot=tm_compat_present_snapshot")
#pragma comment(linker, "/alternatename:cellGcm_fifo_walker_offset=tm_compat_fifo_walker_offset")
#endif

/* Hook slot PR #2 fills that ps3recomp master does not have yet:
 * g_gcm_blit_wait_hook (not published). A runtime without it never calls it,
 * so an empty slot here changes nothing; a runtime that defines it wins.
 * g_gcm_park_hold_hook comes from ps3recomp PR #870 (docs/ps3recomp-uk-menu.patch). */
extern "C" int (*tm_compat_blit_wait_hook)(uint32_t, uint32_t) = nullptr;
#ifdef _MSC_VER
#pragma comment(linker, "/alternatename:g_gcm_blit_wait_hook=tm_compat_blit_wait_hook")
#endif


/* Scrapyard diag: Havok getAgentType (UK 0x00AF7730, r5 = hkpCollisionInput):
 * logs each change of the input's table switch [input+0x60] (nonzero = the
 * agent table without the SPU-only agents) with the caller, to see when the
 * PPU flips it relative to the SPU tasks that read the same input. */
extern "C" unsigned long long ps3_ms_now(void);
extern "C" void tm_havok_input_seen(uint32_t input, uint32_t lr)
{
    static uint32_t last_in = 0, last_v = 0xFFFFFFFFu; static int n = 0;
    const uint32_t v = vm_read32(input + 0x60);
    if (input == last_in && v == last_v) return;
    if (n++ < 40)
        fprintf(stderr, "[havok-input] t=%llu input=0x%08X [+0x60] %08X -> %08X lr=0x%08X\n",
                ps3_ms_now(), input, last_in == input ? last_v : 0xFFFFFFFFu, v, lr);
    last_in = input; last_v = v;
}

/* Scrapyard diag: Havok top-level agent create (UK 0x00AF7FD8) for pairs with
 * a list-shape body. r9 = agent type, [sp+0x74] = the contact manager the
 * caller (0x00B60D90) got from the response-type factory. The create picks
 * the PPU track when collA/collB forceCollideOntoPpu (+0x11) or the manager
 * type [mgr+8] is nonzero, else the SPU track. Quality bytes are the
 * broadphase handle's +0x1A; the dispatcher quality table (+0x1AB0, 10 wide)
 * gives the quality info whose first word is "predictive". */
extern "C" void tm_havok_create_seen(uint32_t a, uint32_t b, uint32_t agent, uint32_t mgr, uint32_t lr, uint32_t input)
{
    static std::mutex mu; std::lock_guard<std::mutex> g(mu);
    /* Once: the PPU dispatcher's agent3 tables (32x32 bytes: normal at
     * +0xEB0, predictive at +0x12B0; getAgentType 0x00AF7730), first 17
     * columns of each row, to compare with the SPU task's 17x17 copies. */
    { static bool done = false;
      const uint32_t disp = input ? vm_read32(input) : 0;
      if (!done && disp) {
          done = true;
          fprintf(stderr, "[havok-tables] input=0x%08X disp=0x%08X [input+0x60]=%08X\n", input, disp, vm_read32(input + 0x60));
          for (uint32_t t = 0; t < 2; t++) {
              const uint32_t base = disp + (t ? 0x12B0u : 0xEB0u);
              fprintf(stderr, "[havok-tables] %s (+0x%X):", t ? "pred" : "normal", t ? 0x12B0u : 0xEB0u);
              for (uint32_t r = 0; r < 17; r++) {
                  fprintf(stderr, " |");
                  for (uint32_t c = 0; c < 17; c++) fprintf(stderr, " %u", vm_read8(base + r * 32 + c));
              }
              fprintf(stderr, "\n");
          }
      } }
    static int n = 0; if (n >= 60) return;
    const uint32_t sa = a ? vm_read32(a) : 0, sb = b ? vm_read32(b) : 0;
    const uint32_t ta = sa ? vm_read32(sa + 0xC) : 0xFF, tb = sb ? vm_read32(sb + 0xC) : 0xFF;
    if (ta != 9u && tb != 9u) return;
    n++;
    const uint32_t mtype = mgr ? vm_read32(mgr + 8) : 0xFFFFFFFFu;
    const uint32_t fa = vm_read8(a + 0x11), fb = vm_read8(b + 0x11);
    fprintf(stderr, "[havok-create] t=%llu types(%u,%u) agent=%u mgr=0x%08X vt=%08X type=%08X forcePpu(%u,%u) quality(%u,%u) -> %s track lr=0x%08X\n",
            ps3_ms_now(), ta, tb, agent, mgr, mgr ? vm_read32(mgr) : 0, mtype, fa, fb,
            vm_read8(a + 0x1A), vm_read8(b + 0x1A), (fa | fb | (mtype != 0)) ? "PPU" : "SPU", lr);
}

/* Scrapyard fix: Havok per-pair PPU/SPU track (TM_HAVOK_TRACK_FIX, default on;
 * =0 off). Called from a LOCAL edit of the gitignored lift (func_00AF7FD8,
 * right after "or r19, r10, r0" at 0x00AF80A0, which picks the track:
 * forceCollideOntoPpu of either collidable | contact manager type != 0).
 * The dispatcher's predictive agent table (+0x12B0, 32x32) sends every
 * list/collection-vs-convex child pair to agent 1, the bridge to an old
 * agent2 (hkpListAgent): PPU code only, no SPU code (the SPU's table entry
 * calls 0). The normal table sends the same pairs to agents 4/5, which have
 * SPU code only. So a predictive pair whose shapes expand into such
 * children (the dynamic list-shape car vs the level MOPP: agent 6, quality
 * CRITICAL vs FIXED = predictive) can only work on the PPU track, while
 * non-predictive ones must stay on the SPU track. Here it went to the SPU:
 * the task built agent-1 records (null call at LS 0xEACC, or a size-0 record
 * and an endless walk) and the match froze. Every predictive agent (1, 2, 3,
 * 6, 10) has PPU code, so moving these pairs to the PPU is safe.
 * Test: a child of A vs a level triangle (type 3) or of a triangle vs B maps
 * to agent 1 in the predictive table. Returns 1 to force the PPU track. */
/* The other direction: agents 4/5 (non-predictive list/collection vs convex)
 * have SPU code only (PPU create OPD 0 at disp+0x16B0+agent*64). A pair that
 * needs one but got the PPU track (contact manager type != 0 or a USER /
 * MODIFIER forceCollideOntoPpu flag) made the PPU call a null create (lr
 * 0x00AF82DC, from func_00B2BD2C) and froze. Such a pair stays on the SPU
 * track, unless a collidable has FORCE_PPU_SHAPE (2): then its shape cannot
 * run on the SPU at all, and it is only logged.
 * Takes the track the game picked (r19) and returns the one to use. */
extern "C" uint32_t tm_havok_track_fix(uint32_t a, uint32_t b, uint32_t input, uint32_t agent, uint32_t track, uint32_t mgr)
{
    static int on = -1;
    if (on < 0) { const char* e = getenv("TM_HAVOK_TRACK_FIX"); on = !(e && e[0] == '0');
                  fprintf(stderr, "[havok] per-pair PPU/SPU track fix: %s (TM_HAVOK_TRACK_FIX)\n", on ? "on" : "off"); }
    if (!on || !input || agent == 1u) return track;
    const uint32_t disp = vm_read32(input);
    const uint32_t sa = a ? vm_read32(a) : 0, sb = b ? vm_read32(b) : 0;
    if (!disp || !sa || !sb || agent >= 16u) return track;
    const uint32_t ta = vm_read32(sa + 0xC), tb = vm_read32(sb + 0xC);
    if (ta >= 32u || tb >= 32u) return track;
    static std::atomic<int> n_spu{0}, n_ppu{0}, n_keep{0};
    const bool predictive = vm_read32(input + 0x60) != 0;
    /* Agent whose PPU create OPD is 0 (SPU-only: 4, 5). */
    auto no_ppu = [&](uint32_t ag) { return ag < 16u && vm_read32(disp + 0x16B0u + ag * 64u) == 0; };
    if (track) {
        /* The pair's own agent, or (non-predictive) the agent a child of A or B
         * gets against a level triangle when the PPU creates the children right
         * away (func_00AF83DC from the create: the kind-2 freeze). */
        const uint32_t norm = disp + 0xEB0u;
        const uint32_t ca = vm_read8(norm + ta * 32u + 3u), cb = vm_read8(norm + 3u * 32u + tb);
        const bool needs_spu = no_ppu(agent) || (!predictive && (no_ppu(ca) || no_ppu(cb)));
        const uint32_t fa = vm_read8(a + 0x11), fb = vm_read8(b + 0x11);
        const uint32_t mtype = mgr ? vm_read32(mgr + 8) : 0xFFFFFFFFu;
        if (!needs_spu) {
            if (!predictive && n_keep.fetch_add(1) < 30)
                fprintf(stderr, "[havok] PPU-track pair types(%u,%u) agent %u non-predictive, children %u/%u: forcePpu(%u,%u) mgr type=%08X (kept)\n",
                        ta, tb, agent, ca, cb, fa, fb, mtype);
            return track;
        }
        const bool shape_ppu = ((fa | fb) & 2u) != 0;
        if (n_spu.fetch_add(1) < 40)
            fprintf(stderr, "[havok] pair types(%u,%u) agent %u children %u/%u %s needs SPU code but got the PPU track: forcePpu(%u,%u) mgr=0x%08X type=%08X -> %s\n",
                    ta, tb, agent, ca, cb, predictive ? "pred" : "normal", fa, fb, mgr, mtype, shape_ppu ? "kept (shape is PPU-only)" : "SPU track");
        return shape_ppu ? track : 0;
    }
    if (!predictive) return track;
    const uint32_t pred = disp + 0x12B0u;
    const bool bad = vm_read8(pred + ta * 32u + 3u) == 1u || vm_read8(pred + 3u * 32u + tb) == 1u;
    if (!bad) return track;
    if (n_ppu.fetch_add(1) < 20)
        fprintf(stderr, "[havok] pair types(%u,%u) agent %u predictive -> PPU track (coll 0x%08X / 0x%08X)\n", ta, tb, agent, a, b);
    return 1;
}

/* Scrapyard diag: every root collidable at its first Havok agent create (UK
 * 0x00AF7FD8: r4 = collA, r6 = collB). hkpCollidable: shape +0, motion +8,
 * ownerOffset +0x10, forceCollideOntoPpu +0x11, shapeSizeOnSpu +0x12. Shape
 * type at shape+0xC (9 = list). Logs each (type, ppu flag, spu size) combo
 * a few times, and every collidable whose shape is a list. */
#include <mutex>
#include <unordered_set>
#include <unordered_map>
extern "C" void tm_havok_coll_seen(uint32_t a, uint32_t b)
{
    static std::mutex mu; static std::unordered_set<uint32_t> seen; static std::unordered_map<uint32_t, int> combos;
    std::lock_guard<std::mutex> g(mu);
    /* Pairs that involve a list-shape body: both collidables' broadphase
     * handle (+0x14 id, +0x18 type/offset, +0x1A quality, +0x1C collision
     * filter info) and the owners' motion type byte (entity+0xE8). */
    { static uint32_t listc = 0; static int np = 0;
      for (uint32_t c : { a, b }) { const uint32_t sh = c ? vm_read32(c) : 0; if (sh && vm_read32(sh + 0xC) == 9u) listc = c; }
      if (listc && (a == listc || b == listc) && np < 40) {
          np++;
          const uint32_t o = a == listc ? b : a;
          auto own = [](uint32_t c) { return c + (uint32_t)(int32_t)(int8_t)vm_read8(c + 0x10); };
          const uint32_t osh = o ? vm_read32(o) : 0;
          fprintf(stderr, "[havok-pair] t=%llu list coll=0x%08X bp %08X %08X filter=%08X motion=%u | other coll=0x%08X type=%u bp %08X %08X filter=%08X motion=%u forcePpu=%u\n",
                  ps3_ms_now(), listc, vm_read32(listc + 0x14), vm_read32(listc + 0x18), vm_read32(listc + 0x1C), vm_read8(own(listc) + 0xE8),
                  o, osh ? vm_read32(osh + 0xC) : 0xFFu, vm_read32(o + 0x14), vm_read32(o + 0x18), vm_read32(o + 0x1C), vm_read8(own(o) + 0xE8), vm_read8(o + 0x11));
      } }
    for (uint32_t c : { a, b }) {
        if (!c || !seen.insert(c).second) continue;
        const uint32_t sh = vm_read32(c), type = sh ? vm_read32(sh + 0xC) : 0xFFu;
        /* TM_HAVOK_LIST_PPU=1 (experiment, OFF by default: the PPU then asked
         * for agent 5 -- SPU-only, PPU create 0 -- and froze the same way): a body whose shape is an
         * hkpListShape (type 9) collides on the PPU (forceCollideOntoPpu |=
         * FORCE_PPU_SHAPE_REQUEST). The SPU's agent table has no code for the
         * list agent (agent 1: PPU vtable, word0 0), so a list body touching
         * level triangles on the SPU killed the Havok task (null call at LS
         * 0xEACC, or a size-0 record and an endless loop): the in-match freeze.
         * Every pair with a list shape maps to an agent with PPU code. */
        { static int on = -1;
          if (on < 0) { const char* e = getenv("TM_HAVOK_LIST_PPU"); on = (e && e[0] == '1');
                        fprintf(stderr, "[havok] list-shape bodies collide on the PPU: %s (TM_HAVOK_LIST_PPU)\n", on ? "on" : "off"); }
          if (on && type == 9u) {
              vm_write8(c + 0x11, vm_read8(c + 0x11) | 2u);
              fprintf(stderr, "[havok] list body 0x%08X -> forceCollideOntoPpu=%u\n", c, vm_read8(c + 0x11));
          } }
        const uint32_t ppu = vm_read8(c + 0x11), sz = vm_read16(c + 0x12);
        const uint32_t key = (type & 0xFF) << 24 | ppu << 16 | (sz ? 1u : 0u);
        int& n = combos[key];
        if (n++ < 3 || type == 9u) {
            fprintf(stderr, "[havok-coll] t=%llu coll=0x%08X shape=0x%08X type=%u forcePpu=%u spuSize=%u owner=0x%08X | shape:",
                    ps3_ms_now(), c, sh, type, ppu, sz, c + (uint32_t)(int32_t)(int8_t)vm_read8(c + 0x10));
            for (uint32_t o = 0; sh && o < 0x40; o += 4) fprintf(stderr, " %08X", vm_read32(sh + o));
            fprintf(stderr, "\n");
        }
    }
}

/* Scrapyard: safety net for the Havok kind-2 freeze. The PPU agent dispatcher
 * (UK func_00AF82A8) creates the agent named by byte 1 of a record from
 * [disp + 0x16B0 + agent*64] (create OPD). Agents 4/5 (list/collection vs
 * convex, non-predictive) have create 0 on the PPU (SPU-only), so a pair that
 * reaches the PPU with one of them calls NULL and Havok's job queue never
 * finishes. When the create is 0, use another agent and write it into the
 * record so later processing uses the same agent. TM_HAVOK_PPU_AGENT_FIX=0
 * turns it off. Returns the agent to use.
 *
 * Which agent: TM_HAVOK_PPU_AGENT_ALT (default 0, Havok's null agent: create
 * stores 0 and returns, process is a bare blr, so that pair simply does not
 * collide). It was 6, the PPU list agent, and that corrupted memory: caught
 * 2026-12-21 (meta/run_play2.log, PPU_WWATCH on OPD 0x00F08AC8) -- agent 6's
 * process, func_00AED180 (OPD 0x00F0F5F0, same class as agent 6's table
 * slots 0x00F0F5E0/E8, listed together at 0x00F1F844), called a NULL method
 * of the shape (lr 0x00AED984: [[r27]+8] = 0, the shape is not a list),
 * went on with garbage and stored float vectors (7E9DAD80 7E9DAD80 7FFE0000 0)
 * over guest memory from 0x00010000 up: the RSX FIFO (picture stops), OPDs
 * such as 0x00F08AC8 (crash, "guest_call OPD 0x00F08AC8"; the match-end
 * freeze in the notes went through the same OPD). */
extern "C" uint32_t tm_havok_ppu_agent_fix(uint32_t record, uint32_t disp)
{
    static int on = -1;
    static uint32_t alt = 0;
    if (on < 0) { const char* e = getenv("TM_HAVOK_PPU_AGENT_FIX"); on = !(e && e[0] == '0');
                  const char* a = getenv("TM_HAVOK_PPU_AGENT_ALT"); alt = a ? (uint32_t)atoi(a) & 31u : 0u;
                  fprintf(stderr, "[havok] PPU agent create fallback (no PPU code -> agent %u): %s (TM_HAVOK_PPU_AGENT_FIX/_ALT)\n", alt, on ? "on" : "off"); }
    const uint32_t agent = vm_read8(record + 1);
    if (!on || !disp || agent >= 32u) return agent;
    if (vm_read32(disp + 0x16B0u + agent * 64u) != 0) return agent;
    if (vm_read32(disp + 0x16B0u + alt * 64u) == 0) return agent;
    static std::atomic<int> n{0};
    if (n.fetch_add(1) < 20)
        fprintf(stderr, "[havok] PPU asked to create agent %u (no PPU code) for record 0x%08X: using agent %u\n", agent, record, alt);
    vm_write8(record + 1, (uint8_t)alt);
    return alt;
}
