/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Loads game_code.dll and ties it to the engine: see code_link.h. Only in the build with TM_ENGINE_ONLY. */
#include "code_link.h"
#include <windows.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <unordered_map>
extern "C" {
extern const tm_link_need tm_engine_needs[]; extern const tm_link_give tm_engine_gives[]; extern const char tm_engine_id[];   /* tools/kit_link.py */
extern uint8_t* vm_base; extern int vm_inline_ok, vm_inline_st_ok; extern uint32_t ppu_vm_size, ppu_hle_inject_base;
extern volatile int g_spu_direct; void spu_direct_init(void); extern const unsigned char** g_spu_coh_mirror; extern const unsigned char* g_spu_coh_bits;
extern __declspec(thread) void (*g_trampoline_fn)(void*); extern __declspec(thread) void (*g_spu_trampoline_fn)(void*);
extern unsigned _tls_index;
const void* tm_code_functions; const uint64_t* tm_code_function_count;
void tm_code_missing(void) { fputs("[code] a function of the game code was called before it was loaded\n", stderr); fflush(stderr); abort(); }
void tm_code_log(const char* f, ...) { va_list a; va_start(a, f); vfprintf(stderr, f, a); va_end(a); }
void tm_code_flush(void) { fflush(stderr); }
float tm_code_exp2f(float x) { return exp2f(x); }
}
static unsigned in_block(const void* p) {
    const char* const* blocks = (const char* const*)__readgsqword(0x58); return (unsigned)((const char*)p - blocks[_tls_index]);
}
/* TM_KIT_INFO=<file>: what the game side has to know of this engine, for tools/make_kit.py. */
static void kit_info(const char* path) {
    FILE* f = fopen(path, "wb"); if (!f) return;
    fprintf(f, "id %s\n", tm_engine_id);
    fprintf(f, "tls %u g_trampoline_fn\ntls %u g_spu_trampoline_fn\n", in_block(&g_trampoline_fn), in_block(&g_spu_trampoline_fn));
    for (auto* n = tm_engine_needs; n->name; n++) fprintf(f, "need %s\n", n->name);
    for (auto* g = tm_engine_gives; g->name; g++) fprintf(f, "give %s\n", g->name);
    fclose(f);
}
static bool fail(const char* what, const char* more = "") {
    fprintf(stderr, "[code] %s%s\n", what, more); fflush(stderr);
    if (!getenv("TM_PREPARE")) MessageBoxA(nullptr, "The game code on this PC does not fit this version.\nOpen the launcher, page Game files, and press Start.", "Scrapyard Engine", MB_ICONWARNING | MB_SETFOREGROUND);
    return false;
}
bool tm_code_load(void) {
    if (const char* k = getenv("TM_KIT_INFO")) { kit_info(k); exit(0); }
    wchar_t path[1200]; const DWORD n = GetModuleFileNameW(nullptr, path, 1100); wchar_t* s = n ? wcsrchr(path, L'\\') : nullptr; if (!s) return fail("no path");
    wcscpy(s + 1, L"game_code.dll");
    HMODULE m = LoadLibraryExW(path, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!m) { char e[32]; snprintf(e, sizeof e, "%lu", GetLastError()); return fail("game_code.dll could not be loaded: error ", e); }
    auto* t = (const tm_code_table*)GetProcAddress(m, "tm_code");
    if (!t || t->magic != TM_CODE_MAGIC) return fail("game_code.dll is not ours");
    if (strcmp(t->id, tm_engine_id)) return fail("game_code.dll was made for another engine: ", t->id);
    std::unordered_map<std::string, void*> have; have.reserve(4096);
    for (auto* g = tm_engine_gives; g->name; g++) have.emplace(g->name, g->what);
    for (auto* x = t->need; x->name; x++) { auto i = have.find(x->name); if (i == have.end()) return fail("missing in the engine: ", x->name); *x->slot = i->second; }
    have.clear(); for (auto* g = t->give; g->name; g++) have.emplace(g->name, g->what);
    for (auto* x = tm_engine_needs; x->name; x++) { auto i = have.find(x->name); if (i == have.end()) return fail("missing in the game code: ", x->name); *x->slot = i->second; }
    spu_direct_init();
    *t->tls_index = _tls_index; *t->vm_base = vm_base; *t->vm_inline_ok = vm_inline_ok; *t->vm_inline_st_ok = vm_inline_st_ok;
    *t->vm_size = ppu_vm_size; *t->inject_base = ppu_hle_inject_base; *t->spu_direct = g_spu_direct;
    g_spu_coh_mirror = t->coh_bits; *t->coh_bits = g_spu_coh_bits;
    tm_code_functions = t->functions; tm_code_function_count = t->function_count;
    for (auto* c = t->ctor; c < t->ctor_end; c++) if (*c) (*c)();
    fprintf(stderr, "[code] game_code.dll: %llu functions\n", (unsigned long long)*tm_code_function_count); fflush(stderr);
    return true;
}
