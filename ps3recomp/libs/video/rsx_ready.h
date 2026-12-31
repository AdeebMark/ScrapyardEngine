/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Pipelines met in earlier sessions, made again in the background as soon as the title draws, and kept: a match finds them ready.
 *
 * The driver's store and our prepared shaders make a pipeline cheap, not free: its two texts are written anew, the driver looks it up, the draw waits. The first picture of a
 * match asks for 80 at once, 20 to 30 ms in one frame, and every effect seen for the first time in a session has its own small stop. What a pipeline is made of is known since
 * the last time: <shader cache>\ready.rec keeps the key of each (it is made of contents only, so it is the same in every session), the names of its two shaders and its state.
 * Two threads of low priority make them all, from the shaders ld_preload_thread has read into memory; a draw that is faster than they are makes its own, as before.
 *
 * The texts are not looked at again, so the list is good for one build of the program only (its link time): another one begins a new list. Lines and points (they need a third
 * shader) and what a recipe cannot say are left out. LD_READY=0: off. Included by rsx_live_draw.c behind rsx_recipes.h. */
#ifndef RSX_READY_H
#define RSX_READY_H

enum { READY_MOST = 8192, READY_PLACES = 32768, READY_THREADS = 2 };
enum { READY_WAITS = 0, READY_AT_WORK, READY_MADE, READY_GONE };
typedef struct { char magic[4]; u32 build, bytes, zero; } ld_ready_head;
typedef struct { u64 key, vs, ps; u32 vs_length, ps_length; u16 inputs, zero[3]; ld_recipe_s s; } ld_ready_row;
_Static_assert(sizeof(ld_ready_row) == 88, "written to a file as it is");
typedef struct { ld_ready_row row; volatile LONG state; ID3D12PipelineState* pso; } ld_ready_one;
static struct {
    ld_ready_one* one; u16* place; u32 n; volatile LONG on;          /* on: the table stands and changes no more */
    volatile LONG next, made, left_out, taken, stop; HANDLE thread; int asked;
} s_ready;

static ld_ready_head ld_ready_head_now(void)
{
    ld_ready_head h = { { 'R', 'D', 'Y', '1' }, 0, sizeof(ld_ready_row), 0 };
    const u8* const base = (const u8*)GetModuleHandleA(NULL);
    h.build = ((const IMAGE_NT_HEADERS*)(base + ((const IMAGE_DOS_HEADER*)base)->e_lfanew))->FileHeader.TimeDateStamp;
    return h;
}
static int ld_ready_path(char path[MAX_PATH]) { return shader_disk_cache_prepare() && snprintf(path, MAX_PATH, "%s\\ready.rec", g_ld_shader_disk_dir) < MAX_PATH; }
static u32 ld_ready_place(u64 key) { return (u32)(key ^ (key >> 31)) & (READY_PLACES - 1u); }
static ld_ready_one* ld_ready_find(u64 key)
{
    for (u32 at = ld_ready_place(key); s_ready.place[at]; at = (at + 1u) & (READY_PLACES - 1u))
        if (s_ready.one[s_ready.place[at] - 1u].row.key == key) return &s_ready.one[s_ready.place[at] - 1u];
    return NULL;
}
static int ld_ready_code(u32 stage, u64 hash, u32 length, D3D12_SHADER_BYTECODE* code)      /* it stays in memory for the whole run */
{
    for (u32 i = (u32)(hash ^ (hash >> 32)) & s_preload_mask; s_preload[i].data; i = (i + 1u) & s_preload_mask) {
        shader_disk_cache_header hd; if (s_preload[i].hash != hash || s_preload[i].stage != stage) continue;
        memcpy(&hd, s_preload[i].data, sizeof hd); if (hd.source_length != length || !hd.blob_length) continue;
        code->pShaderBytecode = s_preload[i].data + sizeof hd + length; code->BytecodeLength = hd.blob_length; return 1;
    }
    return 0;
}
static DWORD WINAPI ld_ready_maker(LPVOID arg)
{
    (void)arg; SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    for (LONG i; !LD_READ_FLAG(s_ready.stop) && (i = InterlockedIncrement(&s_ready.next) - 1) < (LONG)s_ready.n;) {
        ld_ready_one* const o = &s_ready.one[i]; if (InterlockedCompareExchange(&o->state, READY_AT_WORK, READY_WAITS) != READY_WAITS) continue;
        D3D12_GRAPHICS_PIPELINE_STATE_DESC d; D3D12_INPUT_ELEMENT_DESC inputs[16]; render_state_t rs;
        ld_recipe_state_to(&o->row.s, o->row.inputs, &d, inputs, &rs);
        o->pso = ld_ready_code('V', o->row.vs, o->row.vs_length, &d.VS) && ld_ready_code('P', o->row.ps, o->row.ps_length, &d.PS) ? ld_create_pso(&d, &rs, "ready") : NULL;
        InterlockedIncrement(o->pso ? &s_ready.made : &s_ready.left_out);
        InterlockedExchange(&o->state, o->pso ? READY_MADE : READY_GONE);
    }
    return 0;
}
static DWORD WINAPI ld_ready_main(LPVOID arg)
{
    (void)arg; char path[MAX_PATH]; const ld_ready_head now = ld_ready_head_now(); ld_ready_head was = {0}; u32 n = 0; LARGE_INTEGER t0;
    while (!LD_READ_FLAG(s_preload_ready)) { if (LD_READ_FLAG(s_ready.stop)) return 0; Sleep(20); }
    if (!ld_ready_path(path)) return 0;
    FILE* f = fopen(path, "rb");
    if (f && fread(&was, sizeof was, 1, f) == 1 && !memcmp(&was, &now, sizeof now))
        for (; n < READY_MOST && fread(&s_ready.one[n].row, sizeof(ld_ready_row), 1, f) == 1;) {
            const ld_ready_row* const r = &s_ready.one[n].row; if (r->s.targets < 1u || r->s.targets > 4u || r->s.topology || ld_ready_find(r->key)) continue;
            u32 at = ld_ready_place(r->key); while (s_ready.place[at]) at = (at + 1u) & (READY_PLACES - 1u);
            s_ready.place[at] = (u16)++n;
        }
    if (f) fclose(f);
    if ((!n || n == READY_MOST) && (f = fopen(path, "wb")) != NULL) { fwrite(&now, sizeof now, 1, f); fclose(f); }      /* a new list, or one too long */
    s_ready.n = n; InterlockedExchange(&s_ready.on, 1); QueryPerformanceCounter(&t0);
    HANDLE second = n ? CreateThread(NULL, 0, ld_ready_maker, NULL, 0, NULL) : NULL;
    ld_ready_maker(NULL); if (second) { WaitForSingleObject(second, INFINITE); CloseHandle(second); }
    fprintf(stderr, "[ready] %u pipelines of earlier sessions: %ld made ahead in %.1f s, %ld without their shaders, %ld taken meanwhile\n",
            n, s_ready.made, ld_ms_since(t0.QuadPart) / 1000.0, s_ready.left_out, s_ready.taken);
    return 0;
}
/* The renderer stands: begin. RSX thread, asked at every new pipeline. */
static void ld_ready_begin(void)
{
    if (s_ready.asked) return;
    s_ready.asked = 1; { const char* e = getenv("LD_READY"); if (e && *e == '0') return; } { const char* e = getenv("LD_SHADER_PRELOAD"); if (e && *e == '0') return; }
    if (!ld_fp_constants_buffered() || !shader_disk_cache_prepare()) return;
    s_ready.one = (ld_ready_one*)calloc(READY_MOST, sizeof *s_ready.one); s_ready.place = (u16*)calloc(READY_PLACES, sizeof *s_ready.place);
    if (s_ready.one && s_ready.place) s_ready.thread = CreateThread(NULL, 0, ld_ready_main, NULL, 0, NULL);
}
static ID3D12PipelineState* ld_ready_take(u64 key)      /* RSX thread. NULL: make it */
{
    if (!LD_READ_FLAG(s_ready.on)) return NULL;
    ld_ready_one* const o = ld_ready_find(key); if (!o) return NULL;
    if (InterlockedCompareExchange(&o->state, READY_GONE, READY_WAITS) == READY_WAITS) return NULL;
    if (InterlockedCompareExchange(&o->state, READY_GONE, READY_MADE) != READY_MADE) return NULL;
    ID3D12PipelineState* const pso = o->pso; o->pso = NULL; InterlockedIncrement(&s_ready.taken); return pso;
}
/* A pipeline made in a draw, for the next session. RSX thread. */
static void ld_ready_note(u64 key, u64 vs, u32 vs_length, u64 ps, u32 ps_length, const D3D12_GRAPHICS_PIPELINE_STATE_DESC* pd, const render_state_t* rs)
{
    static u32 written; ld_recipe r; char path[MAX_PATH];
    if (!LD_READ_FLAG(s_ready.on) || !s_recipe_now || rs->topology || rs->depth_bounds > 1u || written + s_ready.n >= READY_MOST || ld_ready_find(key) || !ld_recipe_whole(&r, pd, rs)) return;
    const ld_ready_row row = { .key = key, .vs = vs, .ps = ps, .vs_length = vs_length, .ps_length = ps_length, .inputs = r.v.inputs, .s = r.s };
    FILE* f = ld_ready_path(path) ? fopen(path, "ab") : NULL; if (f) { fwrite(&row, sizeof row, 1, f); fclose(f); written++; }
}
static void ld_ready_end(void)      /* the device is about to go away */
{
    InterlockedExchange(&s_ready.stop, 1); if (s_ready.thread) { WaitForSingleObject(s_ready.thread, 2000); CloseHandle(s_ready.thread); s_ready.thread = NULL; }
    for (u32 i = 0; LD_READ_FLAG(s_ready.on) && i < s_ready.n; i++)
        if (InterlockedCompareExchange(&s_ready.one[i].state, READY_GONE, READY_MADE) == READY_MADE) { s_ready.one[i].pso->lpVtbl->Release(s_ready.one[i].pso); s_ready.one[i].pso = NULL; }
}
#endif
