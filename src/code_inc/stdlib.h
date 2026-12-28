/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
#pragma once
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
char* getenv(const char*); int atoi(const char*); double atof(const char*); unsigned long strtoul(const char*, char**, int); unsigned long long strtoull(const char*, char**, int); long strtol(const char*, char**, int); void* malloc(size_t); void* calloc(size_t, size_t); void free(void*); void* _aligned_malloc(size_t, size_t); void _aligned_free(void*); void abort(void);
#ifdef __cplusplus
}
#endif
