/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The picture's shape and the field of view in a match: wide_view.cpp. */
#ifndef TM_WIDE_VIEW_H
#define TM_WIDE_VIEW_H
#include <stdint.h>
struct ppu_context;
extern "C" void tm_camera_options(const char* wide, const char* fov);      /* TM_WIDE, TM_FOV; also while running */
/* Once a frame, on the title's thread, in front of what works out the cameras. */
void tm_wide_step(ppu_context* ctx, uint64_t since_driving_ms, bool paused);
/* The renderer has its copies of the views' cameras now: the first one's place, how far apart they lie, how many. */
void tm_wide_drawn(uint32_t cameras, uint32_t step, uint32_t views, bool paused);
#endif
