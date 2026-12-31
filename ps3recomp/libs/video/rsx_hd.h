/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Pictures from a folder in the place of the title's own textures (HD textures). Part of rsx_live_draw.c.
 *
 * LD_HD_TEXTURES=<folder>: files <name>_<w>x<h>.dds (BC7, BC5 = normal map, BC1, BC3, all levels in the file) that stand for the title's
 * texture of that name (hd_name of its bytes, 16 hex digits) and that width and height. alias.txt, "<name>_<w>x<h> <name>_<w>x<h>" a line:
 * the first is shown by the second's picture; the title keeps a level's textures at half size and streams the full ones in for what is near.
 *
 * LD_MOD_TEXTURES=<folder>|<folder>: the same from mods (src/mods.cpp of the game); they go before the pack, the first one wins, and they
 * work without it.
 *
 * The title's texture is shown until its picture has been read, on threads, so no frame waits. Only flat DXT textures have one. */
#ifndef RSX_HD_H
#define RSX_HD_H

/* The name of a texture: FNV-1a, in steps of 8 bytes, over all its levels. Over 2 MB that takes too long, so of every KiB 64 bytes count, at a
 * place that moves on by 200 from one to the next, and the last 64 of all. tools/hd makes the same names. texture_content_hash is another
 * thing: it only has to notice changes, and may be changed; this may not, packs are made with it. */
static u64 hd_name_on(u64 name, const u8* b, u32 n)
{
    for (; n >= 8u; b += 8, n -= 8u) { u64 step; memcpy(&step, b, 8); name = (name ^ step) * 1099511628211ull; }
    while (n--) name = (name ^ *b++) * 1099511628211ull;
    return name;
}
static u64 hd_name(const u8* b, u32 n)
{
    u64 name = 1469598103934665603ull;
    if (n <= 2u << 20) return hd_name_on(name, b, n);
    for (u32 kib = 0; kib < n >> 10; kib++) name = hd_name_on(name, b + (kib << 10) + kib * 200u % 960u, 64u);
    return hd_name_on(name, b + n - 64u, 64u);
}

/* ---- what the folders hold ---- */
typedef struct { u64 name; u32 size; } hd_key;                   /* size = w << 16 | h */
typedef struct { hd_key key; u32 from, pic; } hd_known;          /* what is shown by which picture; from: of two for one key the lower goes */
enum { HD_FOLDERS = 17, HD_ALIASES = 1000 };                     /* sixteen mods and the pack; an alias goes after every picture of that key */
static struct {
    struct { hd_key key; u32 folder; } *pic; u32 n;              /* the files */
    hd_known* known; u32 n_known, room;                          /* sorted by key, each key once */
    char folder[HD_FOLDERS][MAX_PATH]; u32 n_folder;
    volatile LONG flip;
} s_hd;
/* What is on the card, one place for each file of s_hd.pic. The title moves its streamed textures about all the time, and each new address is a
 * new entry of the texture table: with a picture for each entry one story match filled 8 GB (2026-12-27). So a picture is there once.
 * The table here holds one reference, each entry that shows it another one. RSX thread, but for `there`. */
static struct hd_card { ID3D12Resource* tex; u32 users; ULONGLONG since; volatile LONG there; u8 kind; } *s_hd_card;
static int s_hd_on = -1;                                          /* -1 = the folder has not been looked at */

static int hd_order(const hd_key* a, const hd_key* b)
{
    if (a->name != b->name) return a->name < b->name ? -1 : 1;
    return (a->size > b->size) - (a->size < b->size);
}
static int hd_order_known(const void* a, const void* b)
{
    const hd_known *x = a, *y = b; const int o = hd_order(&x->key, &y->key);
    return o ? o : (x->from > y->from) - (x->from < y->from);
}
/* The picture for a key, looked for in the first n that are known: its place in s_hd.pic + 1; 0 = none. */
static u32 hd_picture_of(const hd_key* key, u32 n)
{
    u32 low = 0, high = n;
    while (low < high) {
        const u32 mid = (low + high) / 2u; const int o = hd_order(key, &s_hd.known[mid].key);
        if (!o) return s_hd.known[mid].pic + 1u;
        if (o < 0) high = mid; else low = mid + 1u;
    }
    return 0;
}
/* "0123456789ABCDEF_512x256" -> the key, and where the text goes on; NULL: not a key. */
static const char* hd_key_read(const char* s, hd_key* key)
{
    u32 side[2]; char* end;
    key->name = 0;
    for (int i = 0; i < 16; i++, s++) {
        const char c = *s; const int v = c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1;
        if (v < 0) return NULL;
        key->name = key->name << 4 | (u64)v;
    }
    for (int i = 0; i < 2; i++, s = end) {
        if (*s++ != "_x"[i] || *s < '1' || *s > '9') return NULL;
        side[i] = (u32)strtoul(s, &end, 10);
        if (side[i] > 4096u) return NULL;
    }
    key->size = side[0] << 16 | side[1];
    return s;
}
static int hd_know(const hd_key* key, u32 from, u32 pic)
{
    if (s_hd.n_known == s_hd.room) {
        const u32 room = s_hd.room ? s_hd.room * 2u : 8192u; void* more = realloc(s_hd.known, room * sizeof *s_hd.known);
        if (!more) return 0;
        s_hd.known = more; s_hd.room = room;
    }
    s_hd.known[s_hd.n_known++] = (hd_known){ *key, from, pic };
    return 1;
}
static void hd_sort(void)                                         /* and of each key only the first */
{
    if (!s_hd.n_known) return;
    qsort(s_hd.known, s_hd.n_known, sizeof *s_hd.known, hd_order_known);
    u32 last = 0;
    for (u32 i = 1; i < s_hd.n_known; i++) if (hd_order(&s_hd.known[i].key, &s_hd.known[last].key)) s_hd.known[++last] = s_hd.known[i];
    s_hd.n_known = last + 1u;
}
static void hd_folder(const char* path, size_t len)
{
    if (!len || len >= MAX_PATH - 48u || s_hd.n_folder == HD_FOLDERS) return;
    memcpy(s_hd.folder[s_hd.n_folder], path, len); s_hd.folder[s_hd.n_folder++][len] = 0;
}
static u32 hd_folder_files(u32 folder)
{
    char what[MAX_PATH + 8]; WIN32_FIND_DATAA file; u32 n = 0;
    snprintf(what, sizeof what, "%s\\*.dds", s_hd.folder[folder]);
    const HANDLE look = FindFirstFileExA(what, FindExInfoBasic, &file, FindExSearchNameMatch, NULL, FIND_FIRST_EX_LARGE_FETCH);
    if (look == INVALID_HANDLE_VALUE) return 0;
    do {
        hd_key key; const char* rest = hd_key_read(file.cFileName, &key);
        if (rest && !_stricmp(rest, ".dds") && hd_know(&key, folder, 0)) n++;
    } while (FindNextFileA(look, &file));
    FindClose(look);
    return n;
}
static void hd_folder_aliases(u32 folder)
{
    char line[MAX_PATH + 16]; hd_key half, full;
    snprintf(line, sizeof line, "%s\\alias.txt", s_hd.folder[folder]);
    FILE* const f = fopen(line, "r");
    while (f && fgets(line, sizeof line, f)) {
        const char* rest = hd_key_read(line, &half);
        while (rest && (*rest == ' ' || *rest == '\t')) rest++;
        if (!rest || !hd_key_read(rest, &full)) continue;
        const u32 pic = hd_picture_of(&full, s_hd.n);             /* the files are the first s_hd.n, and in order */
        if (pic && !hd_know(&half, HD_ALIASES + folder, pic - 1u)) break;
    }
    if (f) fclose(f);
}
static void hd_list(void)
{
    s_hd_on = 0;
    const char *mods = getenv("LD_MOD_TEXTURES"), *pack = getenv("LD_HD_TEXTURES");
    for (; mods && *mods && s_hd.n_folder < HD_FOLDERS - 1; mods += *mods == '|') { const size_t len = strcspn(mods, "|"); if (strncmp(mods, "0", len) || len != 1) hd_folder(mods, len); mods += len; }
    if (pack && strcmp(pack, "0")) hd_folder(pack, strlen(pack));
    for (u32 i = 0; i < s_hd.n_folder; i++) fprintf(stderr, "[hd] %u pictures in %s\n", hd_folder_files(i), s_hd.folder[i]);
    hd_sort();
    s_hd.n = s_hd.n_known;
    if (!s_hd.n || !(s_hd.pic = malloc(s_hd.n * sizeof *s_hd.pic)) || !(s_hd_card = calloc(s_hd.n, sizeof *s_hd_card))) { s_hd.n = s_hd.n_known = 0; return; }
    for (u32 i = 0; i < s_hd.n; i++) { s_hd.pic[i].key = s_hd.known[i].key; s_hd.pic[i].folder = s_hd.known[i].from; s_hd.known[i].pic = i; }
    for (u32 i = 0; i < s_hd.n_folder; i++) hd_folder_aliases(i);
    hd_sort();
    s_hd_on = 1;
    fprintf(stderr, "[hd] %u pictures, %u smaller ones that show them (F7 switches)\n", s_hd.n, s_hd.n_known - s_hd.n);
}
/* ---- reading one (any thread) ---- */
enum { HD_LEVELS = 14 };
typedef struct {
    ID3D12Resource* up;                                           /* the picture as the card wants to copy it, a level at each `at` */
    struct { u32 w, h, row, rows, pitch; UINT64 at; } lv[HD_LEVELS];      /* row: bytes of a row of blocks in the file, pitch: in `up` */
    u32 n, pic;                                                   /* levels; its place in s_hd.pic + 1; without `up`: it was on the card already */
    const struct hd_kind* kind;
    UINT64 bytes;
} hd_read_pic;
/* The kinds of picture there are: what DDS calls them, bytes of a block of 4x4, and what the shaders are told (texcache_t.hd). */
static const struct hd_kind { DXGI_FORMAT fmt; char old_name[5]; u8 block, hd; } hd_kinds[] = {
    { DXGI_FORMAT_BC7_UNORM, "", 16, 1 }, { DXGI_FORMAT_BC5_UNORM, "", 16, 2 }, { DXGI_FORMAT_BC1_UNORM, "DXT1", 8, 3 }, { DXGI_FORMAT_BC3_UNORM, "DXT5", 16, 4 },
};
/* The head of a DDS file: its words are 0 "DDS ", 3 height, 4 width, 7 levels, 21 the kind, or "DX10" and then 32 the kind's DXGI number and
 * 20 bytes more before the picture. Where the picture begins; 0 = none that can be shown. */
static u32 hd_head(const u32 word[37], u32 len, hd_read_pic* p)
{
    const u32 w = word[4], h = word[3]; const int new_head = !memcmp(&word[21], "DX10", 4); const u32 begin = new_head ? 148u : 128u;
    if (len <= 148u || memcmp(word, "DDS ", 4) || !w || !h || (w | h) % 4u || w > 8192u || h > 8192u) return 0;
    for (u32 i = 0; i < sizeof hd_kinds / sizeof *hd_kinds && !p->kind; i++)
        if (new_head ? word[32] == (u32)hd_kinds[i].fmt : hd_kinds[i].old_name[0] && !memcmp(&word[21], hd_kinds[i].old_name, 4)) p->kind = &hd_kinds[i];
    if (!p->kind) return 0;
    UINT64 file = begin;
    for (u32 left = max(word[7], 1u), lw = w, lh = h; left && p->n < HD_LEVELS; left--, lw = max(lw / 2u, 1u), lh = max(lh / 2u, 1u)) {
        const u32 row = (lw + 3u) / 4u * p->kind->block, rows = (lh + 3u) / 4u, pitch = (row + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1u) & ~(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1u);
        file += (UINT64)row * rows;
        if (file > len) break;                                    /* a file cut short: the levels that are whole */
        const UINT64 at = (p->bytes + D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT - 1u) & ~(UINT64)(D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT - 1u);
        p->lv[p->n].w = lw; p->lv[p->n].h = lh; p->lv[p->n].row = row; p->lv[p->n].rows = rows; p->lv[p->n].pitch = pitch; p->lv[p->n].at = at;
        p->n++; p->bytes = at + (UINT64)pitch * rows;
        if (lw == 1u && lh == 1u) break;
    }
    return p->n ? begin : 0;
}
static int hd_bytes(HANDLE f, void* to, u32 n) { DWORD got = 0; return ReadFile(f, to, n, &got, NULL) && got == n; }
/* The levels go from the file straight to where the card copies them from. Only one whose rows want a gap behind them (narrower than 64 texels, or an
 * odd width) goes through memory of its own: that place is slow to read back. */
static int hd_levels(HANDLE f, const hd_read_pic* p, u8* to)
{
    int ok = 1;
    for (u32 m = 0; m < p->n && ok; m++) {
        const u32 row = p->lv[m].row, rows = p->lv[m].rows; u8 *at = to + p->lv[m].at, *own;
        if (row == p->lv[m].pitch) { ok = hd_bytes(f, at, row * rows); continue; }
        ok = (own = malloc((size_t)row * rows)) != NULL && hd_bytes(f, own, row * rows);
        for (u32 y = 0; ok && y < rows; y++) memcpy(at + (size_t)y * p->lv[m].pitch, own + (size_t)y * row, row);
        free(own);
    }
    return ok;
}
static int hd_read(const char* path, hd_read_pic* p)
{
    u32 head[37]; u8* to = NULL; int ok = 0; LARGE_INTEGER len;
    memset(p, 0, sizeof *p);
    const HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    if (GetFileSizeEx(f, &len) && len.QuadPart < 64 << 20 && hd_bytes(f, head, sizeof head)) {
        const u32 begin = hd_head(head, (u32)len.QuadPart, p);
        if (begin && SetFilePointer(f, (LONG)begin, NULL, FILE_BEGIN) == begin && (p->up = ld_guest_buffer(D3D12_HEAP_TYPE_UPLOAD, p->bytes)) != NULL) {
            if (SUCCEEDED(p->up->lpVtbl->Map(p->up, 0, &(D3D12_RANGE){ 0, 0 }, (void**)&to))) { ok = hd_levels(f, p, to); p->up->lpVtbl->Unmap(p->up, 0, NULL); }
            if (!ok) { p->up->lpVtbl->Release(p->up); p->up = NULL; }
        }
    }
    CloseHandle(f);
    return ok;
}

/* ---- the threads ---- */
enum { HD_THREADS = 3, HD_JOBS = 256, HD_FREE = 0, HD_ASKED, HD_DONE };
#define HD_LATER 0xFFFFFFFFu                                      /* an entry's `job`: all places were taken, ask again */
static struct {
    SRWLOCK lock; CONDITION_VARIABLE wake;
    int up;                                                       /* threads there are, -1 = none could be made */
    u32 given, begun;                                             /* numbers of jobs; place = number % HD_JOBS */
    struct { u32 number, frame; volatile LONG state; rsx_dsp_texture t; hd_read_pic pic; } j[HD_JOBS];
} s_hdj;
static struct { u32 shown, none, dropped, no_room, shared, gone; u64 bytes; } s_hd_count;

static DWORD WINAPI hd_thread(LPVOID unused)
{
    (void)unused;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    for (;;) {
        AcquireSRWLockExclusive(&s_hdj.lock);
        while (s_hdj.begun == s_hdj.given) SleepConditionVariableSRW(&s_hdj.wake, &s_hdj.lock, INFINITE, 0);
        const u32 k = ++s_hdj.begun % HD_JOBS;
        ReleaseSRWLockExclusive(&s_hdj.lock);
        const rsx_dsp_texture* t = &s_hdj.j[k].t;
        hd_read_pic* p = &s_hdj.j[k].pic;
        memset(p, 0, sizeof *p);
        const u32 span = texture_source_span(t);
        const u8* src = span ? guest_ptr(t->location, t->offset, span) : NULL;
        if (src) {
            const hd_key key = { hd_name(src, span), t->width << 16 | t->height };
            const u32 pic = hd_picture_of(&key, s_hd.n_known);
            static int lg = -1;                                   /* LD_HD_LOG=1: every texture asked for, by its name */
            if (lg < 0) lg = getenv("LD_HD_LOG") ? 1 : 0;
            if (lg) fprintf(stderr, "[hd] %s %016llX_%ux%u at %u:%08X format %02X, %u levels\n", pic ? "has" : "no ", (unsigned long long)key.name, t->width, t->height, t->location, t->offset, t->format, t->mipmaps);
            if (pic) {
                char path[MAX_PATH + 48]; const hd_key* const file = &s_hd.pic[pic - 1u].key;
                snprintf(path, sizeof path, "%s\\%016llX_%ux%u.dds", s_hd.folder[s_hd.pic[pic - 1u].folder], (unsigned long long)file->name, file->size >> 16, file->size & 0xFFFFu);
                if (s_hd_card[pic - 1u].there || hd_read(path, p)) p->pic = pic;
            }
        }
        InterlockedExchange(&s_hdj.j[k].state, HD_DONE);
    }
}
static int hd_possible(const rsx_dsp_texture* t)
{
    if (s_hd_on < 0) hd_list();
    const u32 f = t->format & TEX_FMT_BASE_MASK & ~(u32)TEX_FMT_UNNORM;
    return s_hd_on && !t->cubemap && t->dimension == 2 && t->width >= 16u && t->height >= 16u && !ld_tex_is_volume(t) &&
           (f == TEX_FMT_DXT1 || f == TEX_FMT_DXT23 || f == TEX_FMT_DXT45);
}
/* The number of the job for an entry; 0 = this texture can have no picture. */
static u32 hd_ask(const rsx_dsp_texture* t)
{
    if (!hd_possible(t) || s_hdj.up < 0) return 0;
    while (s_hdj.up < HD_THREADS) {
        HANDLE th = CreateThread(NULL, 0, hd_thread, NULL, 0, NULL);
        if (!th) { if (!s_hdj.up) { s_hdj.up = -1; return 0; } break; }
        CloseHandle(th); s_hdj.up++;
    }
    u32 number = s_hdj.given + 1u;
    if (!number || number == HD_LATER) number = 1u;
    const u32 k = number % HD_JOBS;
    if (s_hdj.j[k].state != HD_FREE) return HD_LATER;
    s_hdj.j[k].number = number; s_hdj.j[k].frame = g_ld_frames; s_hdj.j[k].t = *t; s_hdj.j[k].state = HD_ASKED;
    AcquireSRWLockExclusive(&s_hdj.lock); s_hdj.given = number; ReleaseSRWLockExclusive(&s_hdj.lock);
    WakeConditionVariable(&s_hdj.wake);
    return number;
}
static void hd_free_place(u32 k)
{
    if (s_hdj.j[k].pic.up) { s_hdj.j[k].pic.up->lpVtbl->Release(s_hdj.j[k].pic.up); s_hdj.j[k].pic.up = NULL; }
    s_hdj.j[k].number = 0;
    InterlockedExchange(&s_hdj.j[k].state, HD_FREE);
}

/* ---- on the RSX thread ---- */
/* Room on the card: an eighth of what Windows gives this program stays free. Asked for once a frame. */
static int hd_card_has(UINT64 bytes)
{
    static IDXGIAdapter3* a; static int tried; static u32 frame = ~0u; static INT64 left;
    if (!tried) {
        tried = 1;
        IDXGIFactory4* f = NULL; LUID id; g.dev->lpVtbl->GetAdapterLuid(g.dev, &id);
        if (SUCCEEDED(CreateDXGIFactory1(&IID_IDXGIFactory4, (void**)&f))) {
            if (FAILED(f->lpVtbl->EnumAdapterByLuid(f, id, &IID_IDXGIAdapter3, (void**)&a))) a = NULL;
            f->lpVtbl->Release(f);
        }
    }
    if (!a) return 1;
    if (frame != g_ld_frames) {
        frame = g_ld_frames;
        DXGI_QUERY_VIDEO_MEMORY_INFO v;
        left = SUCCEEDED(a->lpVtbl->QueryVideoMemoryInfo(a, 0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &v))
             ? (INT64)(v.Budget - v.Budget / 8u) - (INT64)v.CurrentUsage : (INT64)1 << 40;
    }
    if (left < (INT64)bytes) return 0;
    left -= (INT64)bytes;
    return 1;
}
/* An entry of the texture table no longer shows its picture (its own reference goes with retire_texture). */
static void hd_leave(texcache_t* e)
{
    if (!e->pic) return;
    struct hd_card* c = &s_hd_card[e->pic - 1u];
    e->pic = 0;
    if (c->users && !--c->users) c->since = GetTickCount64();
}
static void hd_card_drop(struct hd_card* c)
{
    InterlockedExchange(&c->there, 0);
    retire_texture(c->tex); c->tex = NULL; s_hd_count.gone++;
}
/* No room: the pictures nothing shows go at once. */
static int hd_card_clear(void)
{
    int n = 0;
    for (u32 i = 0; i < s_hd.n; i++) if (s_hd_card[i].tex && !s_hd_card[i].users) { hd_card_drop(&s_hd_card[i]); n++; }
    return n;
}
/* The picture on the card, filled from what a thread has read. In memory of its own, not ld_tex_place: that gives 16 MB back only when all in it is gone. */
static ID3D12Resource* hd_make(const hd_read_pic* p)
{
    ID3D12Resource* made = NULL; ID3D12GraphicsCommandList* const l = g.list;
    const D3D12_HEAP_PROPERTIES card = { .Type = D3D12_HEAP_TYPE_DEFAULT };
    const D3D12_RESOURCE_DESC what = { .Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = p->lv[0].w, .Height = p->lv[0].h, .DepthOrArraySize = 1,
                                       .MipLevels = (u16)p->n, .Format = p->kind->fmt, .SampleDesc.Count = 1 };
    if (g.dev->lpVtbl->CreateCommittedResource(g.dev, &card, D3D12_HEAP_FLAG_NONE, &what, D3D12_RESOURCE_STATE_COPY_DEST, NULL, &IID_ID3D12Resource, (void**)&made) < 0) return NULL;
    for (u32 m = 0; m < p->n; m++) {
        const D3D12_TEXTURE_COPY_LOCATION level = { .pResource = made, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = m };
        const D3D12_TEXTURE_COPY_LOCATION from = { .pResource = p->up, .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = { p->lv[m].at,
            { p->kind->fmt, (p->lv[m].w + 3u) & ~3u, (p->lv[m].h + 3u) & ~3u, 1, p->lv[m].pitch } } };      /* whole blocks */
        l->lpVtbl->CopyTextureRegion(l, &level, 0, 0, 0, &from, NULL);
    }
    ld_barrier(made, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    return made;
}
/* Once a frame for a texture in use with a job: its picture, if it is there now. A few a frame, so that a new place in a level costs
 * no long frame. The caller has just seen that the title's texture is still the one that was asked for. */
static void hd_take(u32 index, const rsx_dsp_texture* t)
{
    static u32 frame; static UINT64 made;
    texcache_t* e = &g.textures[index];
    const u32 k = e->job % HD_JOBS;
    if (e->job == HD_LATER || s_hdj.j[k].number != e->job) { e->job = hd_ask(t); return; }
    if (s_hdj.j[k].state != HD_DONE) return;
    if (frame != g_ld_frames) { frame = g_ld_frames; made = 0; }
    hd_read_pic* p = &s_hdj.j[k].pic;
    if (!p->pic) { s_hd_count.none++; e->job = 0; hd_free_place(k); return; }
    struct hd_card* c = &s_hd_card[p->pic - 1u];
    if (!c->tex && !p->up) { hd_free_place(k); e->job = hd_ask(t); return; }      /* it was there when the thread looked, and has gone since */
    const int first = !c->tex;
    if (first) {
        if (made && made + p->bytes > (12u << 20)) return;
        const int room = hd_card_has(p->bytes);
        if (!room && hd_card_clear()) return;                     /* tried again in the next frame */
        if (room && (c->tex = hd_make(p)) != NULL) {
            made += p->bytes;
            retire_texture(p->up); p->up = NULL;                  /* once the card has copied from it */
            /* retire_texture may have had to flush: that is fine, the copy is then done */
            c->kind = p->kind->hd; c->users = 0; InterlockedExchange(&c->there, 1);
            s_hd_count.bytes += p->bytes;
        }
    } else s_hd_count.shared++;
    e->job = 0;
    if (c->tex) {
        ID3D12Resource* old = e->tex;
        hd_leave(e);
        c->tex->lpVtbl->AddRef(c->tex); c->users++;
        e->tex = c->tex; e->hd = c->kind; e->pic = (u32)(c - s_hd_card) + 1u;
        write_texture_srv(index, e);
        retire_texture(old);
        if (first) s_hd_count.shown++;
        if (first && (s_hd_count.shown <= 2 || (s_hd_count.shown & (s_hd_count.shown - 1u)) == 0))
            fprintf(stderr, "[hd] %u shown (%llu MB read), %u textures without a picture, frame %u\n", s_hd_count.shown, (unsigned long long)(s_hd_count.bytes >> 20), s_hd_count.none, g_ld_frames);
    } else if (!s_hd_count.no_room++) fprintf(stderr, "[hd] the graphics card is full: further textures stay as the game has them\n");
    hd_free_place(k);
}
/* A sampler for a picture. It has all its levels; the title's own range would stop a texture it gave none at level 0, which is four
 * times as large here: slow and flickering in the distance. */
static u32 hd_sampler(const rsx_dsp_texture* t)
{
    rsx_dsp_texture s = *t;
    const u32 minf = (s.filter >> 16) & 7u;
    s.filter = (s.filter & ~(7u << 16)) | ((minf == 2u || minf == 4u || minf == 6u ? 6u : 3u) << 16);
    s.control0 |= 0xFFFu << 7;
    return sampler_slot(&s, sampler_key(&s));
}
static int hd_slot(u32 slot)
{
    return s_hd_on > 0 && slot >= SRV_TEXTURE_BASE && slot < SRV_TEXTURE_BASE + MAX_TEXTURES && g.textures[slot - SRV_TEXTURE_BASE].hd;
}

/* Slots given up by hd_frame, for texture_srv_slot to use before new ones. */
static u32 s_hd_empty[MAX_TEXTURES], s_hd_n_empty;
static void hd_give_up(u32 i)
{
    texcache_t* e = &g.textures[i];
    hd_leave(e);
    retire_texture(e->tex);
    if (e->hd) s_hd_count.dropped++;
    memset(e, 0, sizeof *e);                                      /* width 0: no texture finds it */
    s_hd_empty[s_hd_n_empty++] = i;
}
/* The title's own textures, too: the table used to keep every one ever seen, and a title that streams its textures to ever new
 * places filled the card with them (Twisted Metal: 2 GB after one match, 5 after three, never given back). What no draw has used for
 * LD_TEX_KEEP seconds (60; 0 = kept for ever, as before) goes, a few a frame. */
static u32 s_tex_let_go;
static void tex_frame(void)
{
    static int keep = -1; static u32 mark[128], n_mark, at; static ULONGLONG next;
    if (keep < 0) { const char* e = getenv("LD_TEX_KEEP"); keep = e && *e ? atoi(e) : 60; if (keep > 120) keep = 120; if (keep < 0 || getenv("RSX_NO_TEX_REFRESH")) keep = 0; }
    if (!keep) return;
    const ULONGLONG now = GetTickCount64();
    if (now >= next) {                                            /* mark: the number of the frame at each of the last seconds */
        /* A stop longer than a second (loading) counts as one: nothing was drawn in it. */
        next = now + 1000; mark[n_mark++ & 127u] = g_ld_frames;
        static u32 told;
        if (s_tex_let_go && n_mark - told >= 30u) { told = n_mark;
            fprintf(stderr, "[texture-cache] %u textures in use, %u let go so far\n", g.n_textures - s_hd_n_empty, s_tex_let_go);
            if (s_hd_count.shown) fprintf(stderr, "[hd] %u pictures on the card, shown at a new place without reading %u times\n", s_hd_count.shown - s_hd_count.gone, s_hd_count.shared); }
    }
    if (n_mark <= (u32)keep) return;
    const u32 old = mark[(n_mark - 1u - (u32)keep) & 127u];
    for (u32 c = 0, gone = 0; c < 128u && gone < 8u && g.n_textures && s_hd_n_empty < MAX_TEXTURES; c++, at++) {
        if (at >= g.n_textures) at = 0;
        const texcache_t* e = &g.textures[at];
        if (e->tex && e->width && (int)(e->last_hash_frame - old) < 0) { hd_give_up(at); s_tex_let_go++; gone++; }
    }
}
/* Before a frame's first draw. */
static void hd_frame(void)
{
    if (s_hd_on < 0 || !s_hd.n) return;
    const u32 k = g_ld_frames % HD_JOBS;                          /* a picture nobody came for */
    if (s_hdj.j[k].state == HD_DONE && g_ld_frames - s_hdj.j[k].frame > 1200u) hd_free_place(k);
    if (InterlockedExchange(&s_hd.flip, 0)) {
        s_hd_on = !s_hd_on;
        /* What was being read is wanted by nobody now, and its places are given back at once: else nothing is read for 1200 frames. */
        for (u32 i = 0; i < HD_JOBS; i++) {
            if (s_hdj.j[i].state == HD_DONE) hd_free_place(i);
            else if (s_hdj.j[i].state != HD_FREE) s_hdj.j[i].frame = g_ld_frames - 1201u;
        }
        for (u32 i = 0; i < g.n_textures; i++) {
            texcache_t* e = &g.textures[i];
            if (s_hd_on && e->tex && !e->hd && !e->cubemap && !e->depth) e->job = HD_LATER;
            else if (!s_hd_on) {
                e->job = 0;
                if (e->hd) { hd_leave(e); retire_texture(e->tex); e->tex = NULL; e->hd = 0; }      /* texture_srv_slot makes the title's own again */
            }
        }
        rsx_live_draw_notice(s_hd_on ? "HD ON" : "HD OFF", 2500);
        fprintf(stderr, "[hd] %s\n", s_hd_on ? "on" : "off");
    }
    /* What a level before this one used stays in the table until it is full (8192): with pictures that would fill the card.
     * A part of the table each frame, all of it in about 4 s. */
    static u32 at, pic;
    const ULONGLONG now = GetTickCount64();
    for (u32 c = 0; c < 32u; c++, pic++) {                        /* what nothing has shown for 20 s */
        if (pic >= s_hd.n) pic = 0;
        struct hd_card* h = &s_hd_card[pic];
        if (h->tex && !h->users && (now - h->since > 20000u || !s_hd_on)) hd_card_drop(h);
    }
    for (u32 c = 0; c < 32u && g.n_textures && s_hd_n_empty < MAX_TEXTURES; c++, at++) {
        if (at >= g.n_textures) at = 0;
        const texcache_t* e = &g.textures[at];
        if (e->hd && e->tex && g_ld_frames - e->last_hash_frame > 1800u) hd_give_up(at);
    }
}
int  rsx_live_draw_hd_state(void) { return s_hd_on >= 0 && s_hd.n ? s_hd_on : -1; }      /* -1: nothing to switch */
void rsx_live_draw_toggle_hd(void) { if (s_hd_on >= 0 && s_hd.n) InterlockedExchange(&s_hd.flip, 1); }
#endif
