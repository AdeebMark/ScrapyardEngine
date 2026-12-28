/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The engine and the translated game code as two files: the engine (twistedmetal.exe) comes ready built and holds nothing of the game;
 * the game code (game_code.dll) is translated and compiled on the player's PC from their own copy, with clang alone, no Visual Studio.
 *
 * Neither imports the other by a file name (the exe may be renamed for tests). Each brings a table of what it gives and one of what it
 * needs, by name, and the engine fills in both when it loads the DLL. A needed function is a jump through a slot
 * (made by tools/kit_link.py: engine side at our build, game side on the player's PC). Data the inlined code reads all the time is
 * a copy in the DLL (vm_base and the like: fixed once the game runs). Thread-local data stays the engine's: the DLL uses the engine's
 * index and the same distances in the block, which are in kit\\engine.txt. */
#pragma once
#include <stdint.h>
#define TM_CODE_MAGIC 0x31304B4954455953ull
typedef struct { void** slot; const char* name; } tm_link_need;
typedef struct { void* what; const char* name; } tm_link_give;
typedef struct {
    uint64_t magic; const char* id;                     /* of the engine it was made for (kit/engine.txt) */
    const tm_link_need* need; const tm_link_give* give; /* both end with a null */
    void (**ctor)(void); void (**ctor_end)(void);
    unsigned* tls_index;
    uint8_t** vm_base; int* vm_inline_ok; int* vm_inline_st_ok; uint32_t* vm_size; uint32_t* inject_base;
    const unsigned char** coh_bits; volatile int* spu_direct;
    const void* functions; const uint64_t* function_count;
} tm_code_table;
