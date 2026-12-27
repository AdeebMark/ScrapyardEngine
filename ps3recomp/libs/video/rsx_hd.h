/* Pictures from a folder in the place of the title's own textures (HD textures). Part of rsx_live_draw.c.
 *
 * The file format, the names, the reading of the DDS files and the way small pictures stand for full ones (alias.txt) come from Calypso
 * (rsx_hd.h, rsx_evil_pack.h; MIT, (c) 2026 Calypso contributors). The loading is our own: always on threads, so no frame waits.
 *
 * LD_HD_TEXTURES=<folder>: files <hash>_<w>x<h>.dds (BC7, BC5 = normal map, BC1, BC3, all levels in the file), named after the title's
 * texture they stand for: hd_name_hash of its bytes, its width and height. alias.txt: "<name of a small one> <name of the full one>";
 * the title keeps a level's textures at half size and streams the full ones in for what is near.
 *
 * LD_MOD_TEXTURES=<folder>|<folder>: the same from mods (src/mods.cpp of the game); they go before the pack, the first one wins, and they
 * work without it.
 *
 * The title's texture is shown until its picture has been read. Only flat DXT textures have one. */
#ifndef RSX_HD_H
#define RSX_HD_H

/* The name of a texture: FNV-1a over 64-bit words of all its levels; over 2 MB 64 bytes out of each 1024. tools/hd/hd_from_files.py has
 * the same. Not texture_content_hash, which only has to notice changes. */
static u64 hd_name_hash(const u8* src, u32 span)
{
    u64 h = 1469598103934665603ull, w;
    u32 i = 0;
#define HD_WORD(at) (memcpy(&w, src + (at), 8), h = (h ^ w) * 1099511628211ull)
    if (span > 2097152u) {
        for (u32 b = 0; b + 1024u <= span; b += 1024u) {
            const u32 at = b + ((b >> 10) * 200u) % 960u / 8u * 8u;
            for (u32 k = 0; k < 64u; k += 8u) HD_WORD(at + k);
        }
        for (u32 k = span - 64u; k + 8u <= span; k += 8u) HD_WORD(k);
        return h;
    }
    for (; i + 8u <= span; i += 8u) HD_WORD(i);
#undef HD_WORD
    for (; i < span; i++) h = (h ^ src[i]) * 1099511628211ull;
    return h;
}

/* ---- what the folder holds ---- */
typedef struct { u64 hash; u32 size, dir; } hd_name;              /* size = w << 16 | h; dir: its folder, s_hd.dir[] */
typedef struct { hd_name half, full; } hd_alias;                 /* `half` first: hd_order compares both kinds */
static struct { hd_name* pic; hd_alias* al; u32 n, n_al, n_dir; char dir[17][MAX_PATH]; volatile LONG flip; } s_hd;
/* What is on the card, one place for each of s_hd.pic. The title moves its streamed textures about all the time, and each new address is a
 * new entry of the texture table: with a picture for each entry one story match filled 8 GB (2026-12-27). So a picture is there once.
 * The table here holds one reference, each entry that shows it another one. RSX thread, but for `there`. */
static struct hd_card { ID3D12Resource* tex; u32 users; ULONGLONG since; volatile LONG there; u8 kind; } *s_hd_card;
static int s_hd_on = -1;                                          /* -1 = the folder has not been looked at */

static int hd_order(const void* a, const void* b)
{
    const hd_name *x = a, *y = b;
    return x->hash != y->hash ? (x->hash < y->hash ? -1 : 1) : x->size < y->size ? -1 : x->size > y->size;
}
static int hd_order_dir(const void* a, const void* b) { const int o = hd_order(a, b); return o ? o : (int)((const hd_name*)a)->dir - (int)((const hd_name*)b)->dir; }
static const hd_name* hd_picture_of(const hd_name* k)
{
    const hd_name* p = s_hd.n ? bsearch(k, s_hd.pic, s_hd.n, sizeof *k, hd_order) : NULL;
    if (p || !s_hd.n_al) return p;
    const hd_alias* a = bsearch(k, s_hd.al, s_hd.n_al, sizeof *a, hd_order);
    return a ? bsearch(&a->full, s_hd.pic, s_hd.n, sizeof *k, hd_order) : NULL;
}
static int hd_room(void** v, u32 n, u32* cap, size_t each)
{
    if (n < *cap) return 1;
    void* p = realloc(*v, (*cap ? *cap * 2u : 4096u) * each);
    if (!p) return 0;
    *v = p; *cap = *cap ? *cap * 2u : 4096u;
    return 1;
}
static void hd_list(void)
{
    s_hd_on = 0;
    for (int k = 0; k < 2; k++) {                                 /* the mods' folders, then the pack */
        const char* e = getenv(k ? "LD_HD_TEXTURES" : "LD_MOD_TEXTURES");
        while (e && *e && strcmp(e, "0") && s_hd.n_dir < 17u - (u32)!k) {
            const char* z = k ? NULL : strchr(e, '|'); const size_t l = z ? (size_t)(z - e) : strlen(e);
            if (l && l < MAX_PATH - 48) { memcpy(s_hd.dir[s_hd.n_dir], e, l); s_hd.dir[s_hd.n_dir++][l] = 0; }
            e = z ? z + 1 : NULL;
        }
    }
    if (!s_hd.n_dir) return;
    char path[MAX_PATH + 48], line[128];
    unsigned long long a, b; unsigned w, h, fw, fh;
    u32 cap = 0;
    WIN32_FIND_DATAA fd;
    for (u32 d = 0; d < s_hd.n_dir; d++) {
        const u32 had = s_hd.n;
        snprintf(path, sizeof path, "%s\\*.dds", s_hd.dir[d]);
        HANDLE f = FindFirstFileA(path, &fd);
        if (f != INVALID_HANDLE_VALUE) {
            do {
                if (sscanf(fd.cFileName, "%16llX_%ux%u.dds", &a, &w, &h) != 3 || !w || !h || w > 4096 || h > 4096) continue;
                if (!hd_room((void**)&s_hd.pic, s_hd.n, &cap, sizeof *s_hd.pic)) break;
                const hd_name n = { a, w << 16 | h, d };
                s_hd.pic[s_hd.n++] = n;
            } while (FindNextFileA(f, &fd));
            FindClose(f);
        }
        fprintf(stderr, "[hd] %u pictures in %s\n", s_hd.n - had, s_hd.dir[d]);
    }
    if (!s_hd.n) return;
    qsort(s_hd.pic, s_hd.n, sizeof *s_hd.pic, hd_order_dir);
    u32 kept = 1;                                                 /* of two with one name the first folder's */
    for (u32 i = 1; i < s_hd.n; i++) if (hd_order(&s_hd.pic[i], &s_hd.pic[kept - 1u])) s_hd.pic[kept++] = s_hd.pic[i];
    s_hd.n = kept;
    cap = 0;
    for (u32 d = 0; d < s_hd.n_dir; d++) {
        snprintf(path, sizeof path, "%s\\alias.txt", s_hd.dir[d]);
        FILE* t = fopen(path, "r");
        while (t && fgets(line, sizeof line, t)) {
            if (sscanf(line, "%16llX_%ux%u %16llX_%ux%u", &a, &w, &h, &b, &fw, &fh) != 6 || w > 4096 || h > 4096 || fw > 4096 || fh > 4096) continue;
            const hd_alias n = { { a, w << 16 | h, 0 }, { b, fw << 16 | fh, 0 } };
            if (!bsearch(&n.full, s_hd.pic, s_hd.n, sizeof n.full, hd_order)) continue;
            if (!hd_room((void**)&s_hd.al, s_hd.n_al, &cap, sizeof *s_hd.al)) break;
            s_hd.al[s_hd.n_al++] = n;
        }
        if (t) fclose(t);
    }
    if (s_hd.n_al) qsort(s_hd.al, s_hd.n_al, sizeof *s_hd.al, hd_order);
    s_hd_card = calloc(s_hd.n, sizeof *s_hd_card);
    if (!s_hd_card) { s_hd.n = 0; return; }
    s_hd_on = 1;
    fprintf(stderr, "[hd] %u pictures, %u smaller ones that show them (F7 switches)\n", s_hd.n, s_hd.n_al);
}

/* ---- reading one (any thread) ---- */
typedef struct {
    ID3D12Resource* up;                                           /* all levels, one after another (hd_level) */
    struct { u32 w, h, row, rows; } lv[14];
    u32 pic;                                                      /* its place in s_hd.pic + 1; without `up`: it was on the card already */
    u32 n; DXGI_FORMAT fmt; u8 kind;                              /* kind (texcache_t.hd): 1 = BC7, 2 = BC5, 3 = BC1, 4 = BC3 */
    UINT64 bytes;
} hd_read_pic;

static UINT64 hd_level(const hd_read_pic* p, u32 m, UINT64* end, u32* pitch)
{
    *pitch = (p->lv[m].row + 255u) & ~255u;
    const UINT64 at = (*end + 511u) & ~(UINT64)511u;
    *end = at + (UINT64)*pitch * p->lv[m].rows;
    return at;
}
static int hd_read(const char* path, hd_read_pic* p)
{
    memset(p, 0, sizeof *p);
    FILE* f = fopen(path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    const long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    u8* b = len > 148 && len < (64 << 20) ? (u8*)malloc((size_t)len) : NULL;
    const int whole = b && fread(b, 1, (size_t)len, f) == (size_t)len;
    fclose(f);
    if (!whole || memcmp(b, "DDS ", 4)) { free(b); return 0; }
    u32 h, w, mips, dx = 0, cell = 16;
    memcpy(&h, b + 12, 4); memcpy(&w, b + 16, 4); memcpy(&mips, b + 28, 4);
    if (!memcmp(b + 84, "DX10", 4)) memcpy(&dx, b + 128, 4);
    if (dx == 98u) { p->fmt = DXGI_FORMAT_BC7_UNORM; p->kind = 1; }
    else if (dx == 83u) { p->fmt = DXGI_FORMAT_BC5_UNORM; p->kind = 2; }
    else if (dx == 71u || !memcmp(b + 84, "DXT1", 4)) { p->fmt = DXGI_FORMAT_BC1_UNORM; p->kind = 3; cell = 8; }
    else if (dx == 77u || !memcmp(b + 84, "DXT5", 4)) { p->fmt = DXGI_FORMAT_BC3_UNORM; p->kind = 4; }
    if (!p->kind || !w || !h || w > 8192 || h > 8192 || ((w | h) & 3u)) { free(b); return 0; }
    mips = mips ? mips > 14 ? 14 : mips : 1;
    const size_t first = dx ? 148u : 128u;
    size_t off = first;
    UINT64 end = 0; u32 pitch;
    for (u32 m = 0; m < mips && (m == 0 || w >> (m - 1) > 1 || h >> (m - 1) > 1); m++) {
        const u32 mw = w >> m ? w >> m : 1u, mh = h >> m ? h >> m : 1u, row = (mw + 3u) / 4u * cell, rows = (mh + 3u) / 4u;
        if (off + (size_t)row * rows > (size_t)len) break;
        p->lv[m].w = mw; p->lv[m].h = mh; p->lv[m].row = row; p->lv[m].rows = rows;
        p->n = m + 1u; off += (size_t)row * rows;
        hd_level(p, m, &end, &pitch);
    }
    u8* px = NULL; const D3D12_RANGE none = { 0, 0 };
    if (p->n && (p->up = ld_guest_buffer(D3D12_HEAP_TYPE_UPLOAD, end)) != NULL) {
        if (SUCCEEDED(p->up->lpVtbl->Map(p->up, 0, &none, (void**)&px))) {
            off = first; end = 0;
            for (u32 m = 0; m < p->n; m++) {
                const UINT64 at = hd_level(p, m, &end, &pitch);
                for (u32 y = 0; y < p->lv[m].rows; y++, off += p->lv[m].row) memcpy(px + at + (size_t)y * pitch, b + off, p->lv[m].row);
            }
            p->up->lpVtbl->Unmap(p->up, 0, NULL);
            p->bytes = end;
        } else { p->up->lpVtbl->Release(p->up); p->up = NULL; }
    }
    free(b);
    return p->up != NULL;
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
            const hd_name key = { hd_name_hash(src, span), t->width << 16 | t->height, 0 };
            const hd_name* pic = hd_picture_of(&key);
            char path[MAX_PATH + 48];
            static int lg = -1;                                   /* LD_HD_LOG=1: every texture asked for, by its name */
            if (lg < 0) lg = getenv("LD_HD_LOG") ? 1 : 0;
            if (lg) fprintf(stderr, "[hd] %s %016llX_%ux%u at %u:%08X format %02X, %u levels\n", pic ? "has" : "no ", (unsigned long long)key.hash, t->width, t->height, t->location, t->offset, t->format, t->mipmaps);
            if (pic) {
                snprintf(path, sizeof path, "%s\\%016llX_%ux%u.dds", s_hd.dir[pic->dir], (unsigned long long)pic->hash, pic->size >> 16, pic->size & 0xFFFFu);
                const u32 at = (u32)(pic - s_hd.pic);
                if (s_hd_card[at].there || hd_read(path, p)) p->pic = at + 1u;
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
static ID3D12Resource* hd_make(hd_read_pic* p)
{
    D3D12_RESOURCE_DESC rd = {0};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; rd.Width = p->lv[0].w; rd.Height = p->lv[0].h; rd.DepthOrArraySize = 1;
    rd.MipLevels = (u16)p->n; rd.Format = p->fmt; rd.SampleDesc.Count = 1;
    const D3D12_HEAP_PROPERTIES hp = { D3D12_HEAP_TYPE_DEFAULT };
    ID3D12Resource* r = NULL;                                     /* memory of its own, not ld_tex_place: that gives 16 MB back only when all in it is gone */
    if (FAILED(g.dev->lpVtbl->CreateCommittedResource(g.dev, &hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COPY_DEST, NULL,
                                                            &IID_ID3D12Resource, (void**)&r))) return NULL;
    UINT64 end = 0; u32 pitch;
    for (u32 m = 0; m < p->n; m++) {
        D3D12_TEXTURE_COPY_LOCATION src = {0}, dst = {0};
        src.pResource = p->up; src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        src.PlacedFootprint.Offset = hd_level(p, m, &end, &pitch);
        src.PlacedFootprint.Footprint.Format = p->fmt;            /* whole blocks */
        src.PlacedFootprint.Footprint.Width = (p->lv[m].w + 3u) & ~3u; src.PlacedFootprint.Footprint.Height = (p->lv[m].h + 3u) & ~3u;
        src.PlacedFootprint.Footprint.Depth = 1; src.PlacedFootprint.Footprint.RowPitch = pitch;
        dst.pResource = r; dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; dst.SubresourceIndex = m;
        g.list->lpVtbl->CopyTextureRegion(g.list, &dst, 0, 0, 0, &src, NULL);
    }
    D3D12_RESOURCE_BARRIER b = {0};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; b.Transition.pResource = r;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST; b.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    g.list->lpVtbl->ResourceBarrier(g.list, 1, &b);
    return r;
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
            c->kind = p->kind; c->users = 0; InterlockedExchange(&c->there, 1);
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
        if (first)
        if (s_hd_count.shown <= 2 || (s_hd_count.shown & (s_hd_count.shown - 1u)) == 0)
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
