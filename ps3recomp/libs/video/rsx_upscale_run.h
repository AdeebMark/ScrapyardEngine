/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The library's life: opened, made for the sizes of now, made again for others, given up when it fails. All of it beside the game, on a thread of its own. */
#ifndef RSX_UPSCALE_RUN_H
#define RSX_UPSCALE_RUN_H
#include "rsx_upscale_engine.h"
#include <functional>
namespace up {
/* Between two pictures. True: the next one can be made with it. first: done before anything else, once, on that thread. */
bool ready(ID3D12Device* dev, ID3D12CommandQueue* queue, const up_sizes& want, const std::function<bool()>& first, void (*say)(const char*, unsigned));
bool draw(const up_frame& f);
bool chosen();                               /* there is one for this run */
const char* name();
bool again();                                /* it was left out because the game stopped with it: true, and from now on it may */
}
#endif
