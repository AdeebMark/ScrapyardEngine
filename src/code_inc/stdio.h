/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
#pragma once
/* The game code only ever writes to the log: tm_code_log in the engine (src/code_link.cpp). */
#include <stddef.h>
typedef struct tm_file FILE;
#define stderr ((FILE*)0)
#define stdout ((FILE*)0)
#ifdef __cplusplus
extern "C" {
#endif
void tm_code_log(const char*, ...); void tm_code_flush(void); int snprintf(char*, size_t, const char*, ...);
#ifdef __cplusplus
}
#endif
#define fprintf(f, ...) tm_code_log(__VA_ARGS__)
#define printf(...) tm_code_log(__VA_ARGS__)
#define fflush(f) tm_code_flush()
