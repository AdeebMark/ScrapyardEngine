/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Every shader and pipeline of a list, made before the title runs (rsx_live_draw_prepare; rsx_recipes.h says what the
 * list is). The compiled shaders go to the disk cache; the driver keeps its part of a pipeline in a store of its own,
 * which belongs to the program's path and to the driver's version. What was met while playing (met.rec) is made too.
 * It can be stopped at any moment and goes on where it was. Included by rsx_live_draw.c behind build_pso.
 *
 * The order: the list is read into three collections of recipes and a row of wishes (which three belong together); one
 * thread writes the texts of the shaders; then all threads compile, and last they make the pipelines. */
#ifndef RSX_PREPARE_H
#define RSX_PREPARE_H

/* Recipes of one kind, each of them once. `place` finds one by its bytes: number + 1, 0 = free. */
enum { AHEAD_MOST = 65535, AHEAD_PLACES = 2 * (AHEAD_MOST + 1) };
typedef struct { u8* row; u32* place; u32 n, bytes; } ahead_kind;
typedef struct { char* text; u32 len; u64 hash; ID3DBlob* code; } ahead_shader;
typedef struct { u16 vertex, pixel, state; ID3DBlob* wide; } ahead_wish;     /* wide: the geometry shader of lines and points */
enum { AHEAD_VERTEX, AHEAD_PIXEL, AHEAD_STATE, AHEAD_KINDS };
static struct {
    const rsx_prepare_program* program; u32 n_programs;
    ahead_kind kind[AHEAD_KINDS]; ahead_shader* shader[AHEAD_STATE];
    ahead_wish* wish; u32 n_wishes;
    void (*work)(u32); u32 jobs; volatile LONG next, done;
    volatile LONG compiled, failed, left_out;
} s_ahead;

static const void* ahead_row(int kind, u32 i) { return s_ahead.kind[kind].row + (size_t)i * s_ahead.kind[kind].bytes; }
#define AHEAD_V(i) ((const ld_recipe_v*)ahead_row(AHEAD_VERTEX, i))
#define AHEAD_P(i) ((const ld_recipe_p*)ahead_row(AHEAD_PIXEL, i))
#define AHEAD_S(i) ((const ld_recipe_s*)ahead_row(AHEAD_STATE, i))

static int ahead_make_room(void)
{
    static const u32 bytes[AHEAD_KINDS] = { sizeof(ld_recipe_v), sizeof(ld_recipe_p), sizeof(ld_recipe_s) };
    for (int k = 0; k < AHEAD_KINDS; k++) {
        ahead_kind* const c = &s_ahead.kind[k]; c->bytes = bytes[k];
        c->row = malloc((size_t)AHEAD_MOST * c->bytes); c->place = calloc(AHEAD_PLACES, sizeof(u32));
        if (!c->row || !c->place) return 0;
    }
    return (s_ahead.wish = calloc(AHEAD_MOST, sizeof(ahead_wish))) != NULL;
}
/* The number of a recipe in its collection, where it is put if it is new; AHEAD_MOST: no room. */
static u32 ahead_number(int kind, const void* recipe)
{
    ahead_kind* const c = &s_ahead.kind[kind]; u32 at = (u32)(ld_recipe_hash(recipe, c->bytes) >> 13) % AHEAD_PLACES;
    while (c->place[at]) {
        if (memcmp(ahead_row(kind, c->place[at] - 1u), recipe, c->bytes) == 0) return c->place[at] - 1u;
        if (++at == AHEAD_PLACES) at = 0;
    }
    if (c->n == AHEAD_MOST) return AHEAD_MOST;
    memcpy(c->row + (size_t)c->n * c->bytes, recipe, c->bytes);
    c->place[at] = c->n + 1u;
    return c->n++;
}
static void ahead_want(const ld_recipe_v* v, const ld_recipe_p* p, const ld_recipe_s* s)
{
    if (s->targets < 1u || s->targets > 4u || s->topology > 2u || s_ahead.n_wishes == AHEAD_MOST) return;
    const u32 vertex = ahead_number(AHEAD_VERTEX, v), pixel = ahead_number(AHEAD_PIXEL, p), state = ahead_number(AHEAD_STATE, s);
    if (vertex < AHEAD_MOST && pixel < AHEAD_MOST && state < AHEAD_MOST)
        s_ahead.wish[s_ahead.n_wishes++] = (ahead_wish){ .vertex = (u16)vertex, .pixel = (u16)pixel, .state = (u16)state };
}
static const rsx_prepare_program* ahead_program(int vertex, u64 hash)     /* sorted by kind and hash */
{
    u32 a = 0, b = s_ahead.n_programs;
    while (a < b) {
        const u32 m = (a + b) / 2u; const rsx_prepare_program* q = &s_ahead.program[m];
        if (q->vertex != vertex ? q->vertex < vertex : q->hash < hash) a = m + 1u; else b = m;
    }
    if (a == s_ahead.n_programs) return NULL;
    const rsx_prepare_program* const found = &s_ahead.program[a];
    return found->vertex == vertex && found->hash == hash ? found : NULL;
}
/* A program that reads its position gets another text for a scaled picture (RSX_RENDER_SCALE), and which target a draw
 * has is not in the recipe: the text for both. */
static void ahead_scales(const ld_recipe_v* v, const ld_recipe_p* p, const ld_recipe_s* s)
{
    const rsx_prepare_program* const program = ahead_program(0, p->prog); const u32 scale = ld_scene_scale();
    ld_recipe_p r = *p; r.scale = 1u; ahead_want(v, &r, s);
    if (scale > 1u && program && rsx_fp_reads_wpos(program->code, program->size)) { r.scale = (u8)scale; ahead_want(v, &r, s); }
}
/* The list lies in the exe or in a file as it was written, so its rows are copied out one by one. 0: it is not one. */
static int ahead_read_list(const u8* list, u32 size)
{
    ld_recipe_head head; if (!list || size < sizeof head) return 0;
    memcpy(&head, list, sizeof head); if (memcmp(head.magic, "SPL1", 4)) return 0;
    const u8* const vertex = list + sizeof head; const u64 to_pixel = (u64)head.nv * sizeof(ld_recipe_v), to_state = to_pixel + (u64)head.np * sizeof(ld_recipe_p);
    const u64 to_link = to_state + (u64)head.ns * sizeof(ld_recipe_s), end = to_link + (u64)head.nl * sizeof(ld_recipe_link);
    if (sizeof head + end != size) return 0;
    for (u64 at = to_link; at < end; at += sizeof(ld_recipe_link)) {
        ld_recipe_link three; ld_recipe r; memcpy(&three, vertex + at, sizeof three);
        const int known = three.v < head.nv && three.p < head.np && three.s < head.ns; if (!known) continue;
        memcpy(&r.v, vertex + three.v * sizeof r.v, sizeof r.v);
        memcpy(&r.p, vertex + to_pixel + three.p * sizeof r.p, sizeof r.p);
        memcpy(&r.s, vertex + to_state + three.s * sizeof r.s, sizeof r.s);
        ahead_scales(&r.v, &r.p, &r.s);
    }
    return 1;
}
static u32 ahead_read_met(void)            /* what was met while playing; how many */
{
    FILE* f = ld_met_open("rb"); u32 n = 0; ld_recipe r; if (!f) return 0;
    for (; fread(&r, sizeof r, 1, f) == 1; n++) ahead_scales(&r.v, &r.p, &r.s);
    fclose(f); return n;
}
/* The text of a shader, into `out`; its length, 0 without one: the program is not in the player's files, or does not translate. */
static u32 ahead_text(int kind, u32 i, char* out, u32 room)
{
    static rsx_fp_constant_block constants; const rsx_prepare_program* q;
    if (kind == AHEAD_VERTEX) {
        if (!(q = ahead_program(1, AHEAD_V(i)->prog)) || ld_recipe_text_v(AHEAD_V(i), q->code, q->size, out, room) <= 0) return 0;
    } else {
        if (!(q = ahead_program(0, AHEAD_P(i)->prog)) || rsx_fp_collect_constants(q->code, q->size, &constants) < 0) return 0;
        if (ld_recipe_text_p(AHEAD_P(i), q->code, q->size, constants.count, out, room) <= 0) return 0;
    }
    return (u32)strlen(out);
}
static int ahead_texts(void)               /* one thread: the translators keep their state in globals */
{
    static char out[256 * 1024];
    for (int kind = AHEAD_VERTEX; kind <= AHEAD_PIXEL; kind++) {
        const u32 all = s_ahead.kind[kind].n; ahead_shader* const row = s_ahead.shader[kind] = calloc(all ? all : 1u, sizeof *row); if (!row) return 0;
        for (u32 i = 0; i < all; i++) {
            const u32 len = ahead_text(kind, i, out, sizeof out); if (!len || !(row[i].text = malloc(len + 1u))) continue;
            memcpy(row[i].text, out, len + 1u); row[i].len = len; row[i].hash = fnv1a(out, len, 1469598103934665603ull);
        }
    }
    return 1;
}
static void ahead_compile(u32 job)         /* the vertex shaders first, then the pixel shaders */
{
    const u32 vertices = s_ahead.kind[AHEAD_VERTEX].n; const int pixel = job >= vertices; const u8 stage = pixel ? 'P' : 'V';
    ahead_shader* const s = pixel ? &s_ahead.shader[AHEAD_PIXEL][job - vertices] : &s_ahead.shader[AHEAD_VERTEX][job];
    if (!s->text) { InterlockedIncrement(&s_ahead.left_out); return; }
    if ((s->code = shader_disk_cache_load(stage, s->text, s->len, s->hash)) != NULL) return;
    s->code = ld_async_compile(stage, s->text, s->len, s->hash);
    InterlockedIncrement(s->code ? &s_ahead.compiled : &s_ahead.failed);
}
static D3D12_SHADER_BYTECODE ahead_code(ID3DBlob* b) { D3D12_SHADER_BYTECODE c = {0}; if (b) { c.pShaderBytecode = b->lpVtbl->GetBufferPointer(b); c.BytecodeLength = b->lpVtbl->GetBufferSize(b); } return c; }
static void ahead_pipeline(u32 job)        /* made and given back: the driver keeps what it needs */
{
    const ahead_wish w = s_ahead.wish[job]; ID3DBlob *const vertex = s_ahead.shader[AHEAD_VERTEX][w.vertex].code, *const pixel = s_ahead.shader[AHEAD_PIXEL][w.pixel].code;
    if (!vertex || !pixel) { InterlockedIncrement(&s_ahead.left_out); return; }
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d; D3D12_INPUT_ELEMENT_DESC inputs[16]; render_state_t rs;
    ld_recipe_state_to(AHEAD_S(w.state), AHEAD_V(w.vertex)->inputs, &d, inputs, &rs);
    d.VS = ahead_code(vertex); d.PS = ahead_code(pixel); if (w.wide) d.GS = ahead_code(w.wide);
    ID3D12PipelineState* const made = ld_create_pso(&d, &rs, "prepared");
    if (made) made->lpVtbl->Release(made); else InterlockedIncrement(&s_ahead.failed);
}
static void ahead_wide(void)               /* lines and points need a geometry shader; it is kept for the whole run */
{
    for (ahead_wish* w = s_ahead.wish; w < s_ahead.wish + s_ahead.n_wishes; w++) {
        const char* const text = s_ahead.shader[AHEAD_VERTEX][w->vertex].text; if (!AHEAD_S(w->state)->topology || !text) continue;
        D3D12_GRAPHICS_PIPELINE_STATE_DESC d; D3D12_INPUT_ELEMENT_DESC inputs[16]; render_state_t rs;
        ld_recipe_state_to(AHEAD_S(w->state), AHEAD_V(w->vertex)->inputs, &d, inputs, &rs);
        w->wide = ld_wide_gs(text, &rs);
    }
}
static DWORD WINAPI ahead_worker(LPVOID arg)
{
    (void)arg;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    for (LONG i; (i = InterlockedIncrement(&s_ahead.next) - 1) < (LONG)s_ahead.jobs; InterlockedIncrement(&s_ahead.done)) s_ahead.work((u32)i);
    return 0;
}
static void ahead_run(const char* phase, void (*work)(u32), u32 jobs, void (*say)(void*, const char*, u32, u32), void* u)
{
    HANDLE t[64]; SYSTEM_INFO si; GetSystemInfo(&si);
    u32 n = si.dwNumberOfProcessors > 1u ? si.dwNumberOfProcessors - 1u : 1u, made = 0; if (n > 63u) n = 63u;
    s_ahead.work = work; s_ahead.jobs = jobs; s_ahead.next = s_ahead.done = 0;
    while (n--) if ((t[made] = CreateThread(NULL, 0, ahead_worker, NULL, 0, NULL)) != NULL) made++;
    if (!made) ahead_worker(NULL);
    do say(u, phase, (u32)s_ahead.done, jobs); while (made && WaitForMultipleObjects(made, t, TRUE, 200) == WAIT_TIMEOUT);
    while (made) CloseHandle(t[--made]);
    say(u, phase, jobs, jobs);
}

/* Which card and driver the pipelines are made for: the driver's own store is only good for these. The text stands in
 * prepared.txt on the players' PCs: another form of it means that everything is made again. */
static int ahead_card(char* out, size_t room)
{
    char exe[MAX_PATH] = ""; DXGI_ADAPTER_DESC1 about; LARGE_INTEGER driver = {0};
    if (!ld_card(&about, &driver)) return 0;
    GetModuleFileNameA(NULL, exe, sizeof exe);
    const unsigned part[4] = { HIWORD(driver.HighPart), LOWORD(driver.HighPart), HIWORD(driver.LowPart), LOWORD(driver.LowPart) };
    snprintf(out, room, "%ls | driver %u.%u.%u.%u | %s", about.Description, part[0], part[1], part[2], part[3], exe);
    return 1;
}

int rsx_live_draw_prepare(const rsx_prepare_program* programs, u32 n_programs, const void* list, u32 list_size, int only_check,
                          void (*say)(void* u, const char* phase, u32 done, u32 all), void* u)
{
    if (g.ready) return -1;
    _putenv_s("LD_SHADER_PRELOAD", "0");
    g.width = 1280u; g.height = 720u; g.fp_constant_mode = 'B';
    IDXGIFactory4* factory = NULL;
    if (FAILED(CreateDXGIFactory1(&IID_IDXGIFactory4, (void**)&factory))) return -1;
    const int made = rsx_d3d12_create_device(factory, &g.dev, "shader preparation", DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE);
    factory->lpVtbl->Release(factory);
    if (made < 0 || !shader_disk_cache_prepare()) return -1;
    /* <shader cache>\prepared.txt: the card, driver and program it was done for, and the list. */
    char card[1024], now[1200], was[1200] = "", path[MAX_PATH];
    if (!ahead_card(card, sizeof card)) return -1;
    snprintf(now, sizeof now, "%s | scale %u/%u | list %016llx", card, ld_scene_scale(), ld_render_scale(), (unsigned long long)fnv1a(list, list_size, 1469598103934665603ull));
    if (snprintf(path, sizeof path, "%s\\prepared.txt", g_ld_shader_disk_dir) >= (int)sizeof path) return -1;
    FILE* f = fopen(path, "rb");
    if (f) { was[fread(was, 1, sizeof was - 1u, f)] = 0; fclose(f); }
    if (only_check) return !was[0] ? 2 : strcmp(was, now) ? 1 : 0;
    if (f && !DeleteFileA(path)) return -1;
    g.dev->lpVtbl->CreateCommandAllocator(g.dev, D3D12_COMMAND_LIST_TYPE_DIRECT, &IID_ID3D12CommandAllocator, (void**)&g.alloc);
    if (g.alloc) g.dev->lpVtbl->CreateCommandList(g.dev, 0, D3D12_COMMAND_LIST_TYPE_DIRECT, g.alloc, NULL, &IID_ID3D12GraphicsCommandList, (void**)&g.list);
    ld_depth_bounds_init();                /* asks a command list */
    if (!g.list || make_root_signature() != 0 || !ahead_make_room()) return -1;

    s_ahead.program = programs; s_ahead.n_programs = n_programs;
    if (!ahead_read_list(list, list_size)) fprintf(stderr, "[prepare] the list of pipelines is missing or damaged\n");
    const u32 own = s_ahead.n_wishes, met = ahead_read_met(), vertices = s_ahead.kind[AHEAD_VERTEX].n, pixels = s_ahead.kind[AHEAD_PIXEL].n;
    fprintf(stderr, "[prepare] %u pipelines of the list, %u met while playing; %u vertex, %u pixel shaders\n", own, met, vertices, pixels);
    if (!s_ahead.n_wishes) return -1;
    say(u, "text", 0, 1);
    if (!ahead_texts()) return -1;
    ahead_run("shaders", ahead_compile, vertices + pixels, say, u);
    const LONG no_program = InterlockedExchange(&s_ahead.left_out, 0), bad = InterlockedExchange(&s_ahead.failed, 0);
    ahead_wide();
    ahead_run("pipelines", ahead_pipeline, s_ahead.n_wishes, say, u);
    fprintf(stderr, "[prepare] shaders: %u in all, %ld compiled now, %ld without their program, %ld failed; pipelines: %u, %ld skipped, %ld failed\n",
            vertices + pixels, s_ahead.compiled, no_program, bad, s_ahead.n_wishes, s_ahead.left_out, s_ahead.failed);
    if (g.dev->lpVtbl->GetDeviceRemovedReason(g.dev) != S_OK || s_ahead.left_out == (LONG)s_ahead.n_wishes) return -1;
    if ((f = fopen(path, "wb")) != NULL) { fputs(now, f); fclose(f); }
    return 0;
}
#undef AHEAD_V
#undef AHEAD_P
#undef AHEAD_S
#endif
