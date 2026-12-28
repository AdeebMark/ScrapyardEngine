/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Profile-guided builds, recording half (cmake -DTM_PGO=GEN, tools/dev/README.md):
 * creating the file <LLVM_PROFILE_FILE>.go writes the counters gathered so far to
 * LLVM_PROFILE_FILE and removes the .go file. The game is usually ended from outside,
 * so the profiler's own write at exit cannot be relied on. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string>
extern "C" int __llvm_profile_write_file(void);
static DWORD WINAPI pgo_thread(void*)
{
    const char* f = getenv("LLVM_PROFILE_FILE");
    if (!f || !*f) return 0;
    const std::string go = std::string(f) + ".go";
    for (;; Sleep(200))
        if (GetFileAttributesA(go.c_str()) != INVALID_FILE_ATTRIBUTES) {
            const int r = __llvm_profile_write_file();
            fprintf(stderr, "[pgo] profile written to %s (%d)\n", f, r); fflush(stderr);
            DeleteFileA(go.c_str());
        }
}
static const HANDLE s_pgo = CreateThread(NULL, 0, pgo_thread, NULL, 0, NULL);
