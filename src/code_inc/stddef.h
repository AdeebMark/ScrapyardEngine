/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
#pragma once
typedef unsigned long long size_t; typedef long long ptrdiff_t, intptr_t; typedef unsigned long long uintptr_t;
#ifndef __cplusplus
typedef unsigned short wchar_t;
#endif
#undef NULL
#ifdef __cplusplus
#define NULL 0
#else
#define NULL ((void*)0)
#endif
#define offsetof(t, m) __builtin_offsetof(t, m)
