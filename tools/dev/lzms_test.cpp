/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* src/lzms.cpp against wimlib, on Linux (package libwim15t64): random blocks of many kinds, damaged ones too, and whole packets.
 *   clang++ -std=c++20 -O2 -g -fsanitize=address,undefined tools/dev/lzms_test.cpp -o lzms_test -ldl && ./lzms_test <seed> <blocks> [files] */
#include "../../src/lzms.cpp"
#include <cstdio>
#include <cstdlib>
#include <dlfcn.h>
#include <random>
int main(int argc, char** argv)
{
    void* w = dlopen("libwim.so.15", RTLD_NOW); if (!w) { puts("no libwim"); return 1; }
    auto mk = (int (*)(int, size_t, unsigned, void**))dlsym(w, "wimlib_create_compressor"); auto go = (size_t (*)(const void*, size_t, void*, size_t, void*))dlsym(w, "wimlib_compress"); auto rm = (void (*)(void*))dlsym(w, "wimlib_free_compressor");
    std::mt19937 r((unsigned)atoi(argv[1])); std::vector<std::vector<uint8_t>> files;
    for (int i = 3; i < argc; i++) { FILE* f = fopen(argv[i], "rb"); if (!f) return 1; std::vector<uint8_t> b(40u << 20); b.resize(fread(b.data(), 1, b.size(), f)); fclose(f); files.push_back(b); }
    void* c = nullptr; int packed = 0, bad = 0, most = atoi(argv[2]); size_t bytes = 0;
    for (int n = 0; n < most; n++) {
        if (n % 200 == 0) { if (c) rm(c); if (mk(3, 65536, 1 + r() % 100, &c)) return 1; }
        const uint32_t size = r() % 3 ? 1 + r() % 65536 : 1 + r() % 200; std::vector<uint8_t> d(size); const int kind = r() % 6;
        if (kind == 0 && !files.empty()) { const auto& f = files[r() % files.size()]; if (f.size() < size) continue; memcpy(d.data(), &f[r() % (f.size() - size + 1)], size); }
        else if (kind == 1) { const uint8_t ops[] = { 0x48, 0x8B, 5, 0x0D, 0x8D, 0x4C, 0xE8, 0xE9, 0xF0, 0x83, 0xFF, 0x15, 0, 0, 0, 1 }; for (auto& x : d) x = ops[r() % 16]; }
        else if (kind == 2) { const int step = 1 << r() % 5; for (uint32_t i = 0; i < size; i++) d[i] = (uint8_t)((i % step) * 37 + (i / step) * (i % step + 1) + (r() % 50 == 0 ? r() : 0)); }
        else if (kind == 3) { const int m = 2 + r() % 40; for (uint32_t i = 0; i < size; i++) d[i] = i > 100 && r() % 9 ? d[i - 1 - r() % 3 * 32] : (uint8_t)(r() % m); }
        else if (kind == 4) { for (auto& x : d) { x = 0; while (x < 255 && r() % 2) x++; } }
        else for (uint32_t i = 0; i < size; i++) d[i] = i >= 7 && r() % 200 ? d[i - 7] : (uint8_t)r();
        std::vector<uint8_t> p(size), o(size); const size_t k = go(d.data(), size, p.data(), size - 1, c); if (!k) continue; p.resize(k); packed++; bytes += size;
        if (!block(p.data(), k, o.data(), size) || o != d) { if (++bad < 10) printf("wrong: kind %d size %u packed %zu\n", kind, size, k); }
        for (int q = 0; q < 3; q++) p[r() % k] ^= 1 << r() % 8; block(p.data(), k, o.data(), size);      /* damaged: any answer, but no step outside */
        if (n % 50 == 0) { auto s = lzms_wrap(d.data(), size); std::vector<uint8_t> b(size); if (!lzms_unpack(s.data(), s.size(), b.data(), size) || b != d) { bad++; puts("wrong: whole packet"); } }
    }
    printf("%d packed blocks, %zu MB, %d wrong\n", packed, bytes >> 20, bad); return bad != 0;
}
