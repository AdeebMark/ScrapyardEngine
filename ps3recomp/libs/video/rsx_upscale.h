/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* DLSS, FSR and XeSS for the live renderer: what it has to tell and to ask while it draws.
 *
 * With one of them the scene is drawn a part of a pixel aside, each time another one. When it is complete the library gets it with its
 * depth and with how far every pixel has moved (rsx_moves.h), and makes the finished picture from it and the ones before.
 * LD_UPSCALER=dlss|fsr|xess chooses it for the whole run; it is opened beside the game, until then the picture is the usual one. */
#ifndef RSX_UPSCALE_H
#define RSX_UPSCALE_H
#include <stdint.h>
#ifdef __d3d12_h__
#include "rsx_dispatch.h"
#endif
#ifdef __cplusplus
extern "C" {
#endif
void ups_frame_number(uint32_t waited_for);      /* the title has numbered the picture it is about to finish (cellGcmSys.c) */

#ifdef __d3d12_h__
typedef struct {
    ID3D12Device* dev; ID3D12CommandQueue* queue; const uint8_t* memory;      /* the title's */
    void (*retire)(ID3D12Resource*);             /* let go of when no picture on its way uses it */
    void (*say)(const char* text, unsigned ms);  /* on the screen */
} ups_host;
/* Sizes in pixels of the scene and of the finished picture. */
typedef struct { uint32_t w, h, out_w, out_h; } ups_sizes;

int   ups_possible(ID3D12Device* dev, const char* name);      /* in this build, its file is there, and the card may do */
void  ups_switch(void);                          /* off and on again, any thread */
/* Between two pictures. drawn: scenes come already (else the library is only opened); sizes->w = 0: no place for it now. */
void  ups_between(const ups_host* host, const ups_sizes* sizes, int drawn);

extern int g_ups_on;                             /* 0: none of the rest needs to be called */
extern int g_ups_fine;                           /* the draw at hand takes finer pictures, by ups_finer() levels */
extern int g_ups_sun;                            /* the draw at hand writes over the numbers in the stencil: ups_numbers before it */
float ups_finer(void);
void  ups_draw_begins(const rsx_dispatch* r);
void  ups_shift(float transform[8], float w, float h);        /* w, h: of its target, in the title's pixels */
void  ups_offset(float* x, float* y);            /* this scene's, in the title's pixels */
/* What to write into the stencil. reads: the constants the vertex program uses, a bit each; NULL: not known. */
uint32_t ups_number(const rsx_dispatch* r, uint32_t stencil, uint64_t program, const uint64_t* reads);
void  ups_numbers(ID3D12GraphicsCommandList* l, ID3D12Resource* depth);      /* depth: DEPTH_WRITE before and after. All that is bound for drawing is gone behind it */
void  ups_blur_matrices(uint8_t* table);         /* the title's motion blur has a matrix for each number: ours blur like the object they belong to */
/* light, linear and with nothing over it, becomes to. light and depth: NON_PIXEL_SHADER_RESOURCE, to: UNORDERED_ACCESS. 0: nothing was done, to is as it was. */
int   ups_run(ID3D12GraphicsCommandList* l, ID3D12Resource* light, ID3D12Resource* depth, ID3D12Resource* to, float exposure);
int   ups_shown(void);                           /* that was so for the picture at hand */
void  ups_scene_over(void);
void  ups_frame_over(void);
#endif
#ifdef __cplusplus
}
#endif
#endif
