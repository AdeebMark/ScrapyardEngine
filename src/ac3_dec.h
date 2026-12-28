/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* AC-3 decoder for the story videos (see ac3_dec.cpp). */
#pragma once
#include <stdint.h>

#define AC3_FRAME_SAMPLES 1536
#define AC3_MAX_CHANNELS  6

struct Ac3Dec { float delay[6][256]; uint32_t rng; };

void ac3_dec_init(Ac3Dec* d);
/* Size in bytes of the frame that starts at p (0 = no AC-3 frame there). */
int  ac3_frame_info(const uint8_t* p, int size, int* channels, int* rate);
/* Decodes one frame into out[1536 * channels], interleaved in the stream's own
 * order (3/2 + LFE: L C R Ls Rs LFE), +-1.0 full scale. Returns the number of
 * channels, 0 on a bad frame (out may then be partly written). */
int  ac3_decode_frame(Ac3Dec* d, const uint8_t* p, int size, float* out);
