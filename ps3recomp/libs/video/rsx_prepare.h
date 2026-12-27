/* Every shader and pipeline of a list, made before the title runs (rsx_live_draw_prepare; rsx_recipes.h says what the
 * list is). The compiled shaders go to the disk cache; the driver keeps its part of a pipeline in a store of its own,
 * which belongs to the program's path and to the driver's version. What was met while playing (met.rec) is made too.
 * It can be stopped at any moment and goes on where it was. Included by rsx_live_draw.c behind build_pso. */
#ifndef RSX_PREPARE_H
#define RSX_PREPARE_H

typedef struct { char* text; u32 len; u64 hash; ID3DBlob* blob; u8 stage; } prep_shader;
static struct {
    const rsx_prepare_program* prog; u32 n_prog;
    ld_recipe_v* v; ld_recipe_p* p; ld_recipe_s* s; ld_recipe_link* l; u32 nv, np, ns, nl;
    u32* seen[3];                          /* recipes by their bytes: index + 1 */
    prep_shader* sh; ID3DBlob** gs;        /* nv vertex shaders, then np pixel shaders; a link's geometry shader */
    u32 jobs; int pipes; volatile LONG next, done, compiled, failed, skipped;
} g_prep;
enum { PREP_ROOM = 1u << 16 };             /* recipes of a kind, and links; the tables have twice as many places */

static u32 prep_add(int kind, void* list, u32* n, const void* r, u32 size)
{
    u32 i = (u32)(ld_recipe_hash(r, size) >> 13) & (PREP_ROOM * 2u - 1u);
    for (; g_prep.seen[kind][i]; i = (i + 1u) & (PREP_ROOM * 2u - 1u)) {
        const u32 k = g_prep.seen[kind][i] - 1u;
        if (!memcmp((const u8*)list + (size_t)k * size, r, size)) return k;
    }
    if (*n >= PREP_ROOM - 1u) return ~0u;
    memcpy((u8*)list + (size_t)*n * size, r, size);
    g_prep.seen[kind][i] = ++*n;
    return *n - 1u;
}
static void prep_link(const ld_recipe_v* v, const ld_recipe_p* p, const ld_recipe_s* s)
{
    if (s->topo > 2u || !s->nrt || s->nrt > 4u) return;
    const u32 a = prep_add(0, g_prep.v, &g_prep.nv, v, sizeof *v), b = prep_add(1, g_prep.p, &g_prep.np, p, sizeof *p), c = prep_add(2, g_prep.s, &g_prep.ns, s, sizeof *s);
    if (a == ~0u || b == ~0u || c == ~0u || g_prep.nl >= PREP_ROOM) return;
    const ld_recipe_link l = { (u16)a, (u16)b, (u16)c, 0 };
    g_prep.l[g_prep.nl++] = l;
}
static const rsx_prepare_program* prep_program(int vertex, u64 hash)     /* sorted by kind and hash */
{
    u32 a = 0, b = g_prep.n_prog;
    while (a < b) {
        const u32 m = (a + b) / 2u; const rsx_prepare_program* q = &g_prep.prog[m];
        if (q->vertex != vertex ? q->vertex < vertex : q->hash < hash) a = m + 1u; else b = m;
    }
    return a < g_prep.n_prog && g_prep.prog[a].vertex == vertex && g_prep.prog[a].hash == hash ? &g_prep.prog[a] : NULL;
}
/* A program that reads its position gets another text for a scaled picture (RSX_RENDER_SCALE), and which target a draw
 * has is not in the recipe: the text for both. */
static void prep_scales(const ld_recipe_v* v, const ld_recipe_p* p, const ld_recipe_s* s)
{
    const rsx_prepare_program* q = prep_program(0, p->prog);
    ld_recipe_p r = *p;
    r.scale = 1u; prep_link(v, &r, s);
    if (!q || !rsx_fp_reads_wpos(q->code, q->size)) return;
    if ((r.scale = (u8)ld_scene_scale()) > 1u) prep_link(v, &r, s);
}
static int prep_load(const void* list, u32 size)
{
    g_prep.v = calloc(PREP_ROOM, sizeof *g_prep.v); g_prep.p = calloc(PREP_ROOM, sizeof *g_prep.p);
    g_prep.s = calloc(PREP_ROOM, sizeof *g_prep.s); g_prep.l = calloc(PREP_ROOM, sizeof *g_prep.l);
    for (int k = 0; k < 3; k++) if (!(g_prep.seen[k] = calloc(PREP_ROOM * 2u, sizeof(u32)))) return 0;
    if (!g_prep.v || !g_prep.p || !g_prep.s || !g_prep.l) return 0;
    ld_recipe_head h; memset(&h, 0, sizeof h);
    if (list && size >= sizeof h) memcpy(&h, list, sizeof h);
    const u64 ap = sizeof h + (u64)h.nv * sizeof(ld_recipe_v), as = ap + (u64)h.np * sizeof(ld_recipe_p), al = as + (u64)h.ns * sizeof(ld_recipe_s);
    if (memcmp(h.magic, "SPL1", 4) || al + (u64)h.nl * sizeof(ld_recipe_link) != size) {
        fprintf(stderr, "[prepare] the list of pipelines is missing or damaged\n"); memset(&h, 0, sizeof h); }
    const u8* const b = (const u8*)list;
    for (u32 i = 0; i < h.nl; i++) {
        ld_recipe_link l; ld_recipe_v v; ld_recipe_p p; ld_recipe_s s;
        memcpy(&l, b + al + (size_t)i * sizeof l, sizeof l);
        if (l.v >= h.nv || l.p >= h.np || l.s >= h.ns) continue;
        memcpy(&v, b + sizeof h + (size_t)l.v * sizeof v, sizeof v); memcpy(&p, b + ap + (size_t)l.p * sizeof p, sizeof p); memcpy(&s, b + as + (size_t)l.s * sizeof s, sizeof s);
        prep_scales(&v, &p, &s);
    }
    const u32 own = g_prep.nl; u32 met = 0;
    FILE* f = ld_met_open("rb");
    if (f) { ld_recipe r; while (fread(&r, sizeof r, 1, f) == 1) { prep_scales(&r.v, &r.p, &r.s); met++; } fclose(f); }
    fprintf(stderr, "[prepare] %u pipelines of the list, %u met while playing; %u vertex, %u pixel shaders\n", own, met, g_prep.nv, g_prep.np);
    return g_prep.nl != 0;
}
static void prep_texts(void)               /* one thread: the translators keep their state in globals */
{
    static char out[256 * 1024];
    g_prep.sh = calloc((size_t)g_prep.nv + g_prep.np, sizeof *g_prep.sh);
    for (u32 i = 0; g_prep.sh && i < g_prep.nv + g_prep.np; i++) {
        prep_shader* const s = &g_prep.sh[i]; int n = -1;
        s->stage = i < g_prep.nv ? 'V' : 'P';
        if (s->stage == 'V') {
            const ld_recipe_v* const r = &g_prep.v[i]; const rsx_prepare_program* const q = prep_program(1, r->prog);
            if (q) n = ld_recipe_text_v(r, q->code, q->size, out, sizeof out);
        } else {
            const ld_recipe_p* const r = &g_prep.p[i - g_prep.nv]; const rsx_prepare_program* const q = prep_program(0, r->prog);
            static rsx_fp_constant_block cb;
            if (q && rsx_fp_collect_constants(q->code, q->size, &cb) >= 0) n = ld_recipe_text_p(r, q->code, q->size, cb.count, out, sizeof out);
        }
        if (n <= 0) continue;
        s->len = (u32)strlen(out); s->text = malloc((size_t)s->len + 1u); if (!s->text) continue;
        memcpy(s->text, out, (size_t)s->len + 1u);
        s->hash = fnv1a(out, s->len, 1469598103934665603ull);
    }
}
static void prep_one(u32 i)
{
    if (!g_prep.pipes) {
        prep_shader* const s = &g_prep.sh[i];
        if (!s->text) { InterlockedIncrement(&g_prep.skipped); return; }
        if ((s->blob = shader_disk_cache_load(s->stage, s->text, s->len, s->hash)) != NULL) return;
        s->blob = ld_async_compile(s->stage, s->text, s->len, s->hash);
        InterlockedIncrement(s->blob ? &g_prep.compiled : &g_prep.failed);
        return;
    }
    const ld_recipe_link* const l = &g_prep.l[i];
    ID3DBlob *const vs = g_prep.sh[l->v].blob, *const ps = g_prep.sh[g_prep.nv + l->p].blob, *const gs = g_prep.gs[i];
    if (!vs || !ps) { InterlockedIncrement(&g_prep.skipped); return; }
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pd; D3D12_INPUT_ELEMENT_DESC il[16]; render_state_t rs;
    ld_recipe_state_to(&g_prep.s[l->s], g_prep.v[l->v].inputs, &pd, il, &rs);
    pd.VS.pShaderBytecode = vs->lpVtbl->GetBufferPointer(vs); pd.VS.BytecodeLength = vs->lpVtbl->GetBufferSize(vs);
    pd.PS.pShaderBytecode = ps->lpVtbl->GetBufferPointer(ps); pd.PS.BytecodeLength = ps->lpVtbl->GetBufferSize(ps);
    if (gs) { pd.GS.pShaderBytecode = gs->lpVtbl->GetBufferPointer(gs); pd.GS.BytecodeLength = gs->lpVtbl->GetBufferSize(gs); }
    ID3D12PipelineState* const pso = ld_create_pso(&pd, &rs, "prepared");
    if (pso) pso->lpVtbl->Release(pso); else InterlockedIncrement(&g_prep.failed);
}
static DWORD WINAPI prep_worker(LPVOID arg)
{
    (void)arg;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    for (LONG i; (i = InterlockedIncrement(&g_prep.next) - 1) < (LONG)g_prep.jobs; InterlockedIncrement(&g_prep.done)) prep_one((u32)i);
    return 0;
}
static void prep_run(const char* phase, int pipes, u32 jobs, void (*say)(void*, const char*, u32, u32), void* u)
{
    HANDLE t[64]; SYSTEM_INFO si; GetSystemInfo(&si);
    u32 n = si.dwNumberOfProcessors > 1u ? si.dwNumberOfProcessors - 1u : 1u, made = 0; if (n > 63u) n = 63u;
    g_prep.pipes = pipes; g_prep.jobs = jobs; g_prep.next = g_prep.done = 0;
    for (u32 i = 0; i < n; i++) if ((t[made] = CreateThread(NULL, 0, prep_worker, NULL, 0, NULL)) != NULL) made++;
    if (!made) prep_worker(NULL);
    do say(u, phase, (u32)g_prep.done, jobs); while (made && WaitForMultipleObjects(made, t, TRUE, 200) == WAIT_TIMEOUT);
    for (u32 i = 0; i < made; i++) CloseHandle(t[i]);
    say(u, phase, jobs, jobs);
}

/* Which card and driver the pipelines are made for: the driver's own store is only good for these. */
static int prep_card(char* out, size_t cap)
{
    IDXGIFactory4* f = NULL; IDXGIAdapter1* a = NULL; DXGI_ADAPTER_DESC1 d; LARGE_INTEGER v; char exe[MAX_PATH] = "";
    if (FAILED(CreateDXGIFactory1(&IID_IDXGIFactory4, (void**)&f))) return 0;
    LUID id = {0}; g.dev->lpVtbl->GetAdapterLuid(g.dev, &id);
    int ok = SUCCEEDED(f->lpVtbl->EnumAdapterByLuid(f, id, &IID_IDXGIAdapter1, (void**)&a)) && SUCCEEDED(a->lpVtbl->GetDesc1(a, &d));
    if (ok) {
        if (FAILED(a->lpVtbl->CheckInterfaceSupport(a, &IID_IDXGIDevice, &v))) v.QuadPart = 0;
        GetModuleFileNameA(NULL, exe, sizeof exe);
        snprintf(out, cap, "%ls | driver %u.%u.%u.%u | %s", d.Description, HIWORD(v.HighPart), LOWORD(v.HighPart), HIWORD(v.LowPart), LOWORD(v.LowPart), exe);
    }
    if (a) a->lpVtbl->Release(a);
    f->lpVtbl->Release(f);
    return ok;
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
    if (!prep_card(card, sizeof card)) return -1;
    snprintf(now, sizeof now, "%s | scale %u/%u | list %016llx", card, ld_scene_scale(), ld_render_scale(), (unsigned long long)fnv1a(list, list_size, 1469598103934665603ull));
    if (snprintf(path, sizeof path, "%s\\prepared.txt", g_ld_shader_disk_dir) >= (int)sizeof path) return -1;
    FILE* f = fopen(path, "rb");
    if (f) { was[fread(was, 1, sizeof was - 1u, f)] = 0; fclose(f); }
    if (only_check) return !was[0] ? 2 : strcmp(was, now) ? 1 : 0;
    if (f && !DeleteFileA(path)) return -1;
    g.dev->lpVtbl->CreateCommandAllocator(g.dev, D3D12_COMMAND_LIST_TYPE_DIRECT, &IID_ID3D12CommandAllocator, (void**)&g.alloc);
    if (g.alloc) g.dev->lpVtbl->CreateCommandList(g.dev, 0, D3D12_COMMAND_LIST_TYPE_DIRECT, g.alloc, NULL, &IID_ID3D12GraphicsCommandList, (void**)&g.list);
    ld_depth_bounds_init();                /* asks a command list */
    if (!g.list || make_root_signature() != 0) return -1;
    g_prep.prog = programs; g_prep.n_prog = n_programs;
    if (!prep_load(list, list_size)) return -1;
    say(u, "text", 0, 1);
    prep_texts();
    if (!g_prep.sh || !(g_prep.gs = calloc(g_prep.nl, sizeof *g_prep.gs))) return -1;
    prep_run("shaders", 0, g_prep.nv + g_prep.np, say, u);
    const LONG no_program = g_prep.skipped, bad = g_prep.failed; g_prep.skipped = 0;
    for (u32 i = 0; i < g_prep.nl; i++) {  /* lines and points; kept for the whole run */
        const ld_recipe_link* const l = &g_prep.l[i]; const ld_recipe_s* const s = &g_prep.s[l->s];
        D3D12_GRAPHICS_PIPELINE_STATE_DESC pd; D3D12_INPUT_ELEMENT_DESC il[16]; render_state_t rs;
        if (!s->topo || !g_prep.sh[l->v].text) continue;
        ld_recipe_state_to(s, g_prep.v[l->v].inputs, &pd, il, &rs);
        g_prep.gs[i] = ld_wide_gs(g_prep.sh[l->v].text, &rs);
    }
    prep_run("pipelines", 1, g_prep.nl, say, u);
    fprintf(stderr, "[prepare] shaders: %u in all, %ld compiled now, %ld without their program, %ld failed; pipelines: %u, %ld skipped, %ld failed\n",
            g_prep.nv + g_prep.np, g_prep.compiled, no_program, bad, g_prep.nl, g_prep.skipped, g_prep.failed - bad);
    if (g.dev->lpVtbl->GetDeviceRemovedReason(g.dev) != S_OK || g_prep.skipped == (LONG)g_prep.nl) return -1;
    if ((f = fopen(path, "wb")) != NULL) { fputs(now, f); fclose(f); }
    return 0;
}
#endif
