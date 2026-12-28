/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The HUD of a match: which parts are drawn, how large, how solid, how far from the edges. src/hud.cpp.
 * Every option can be changed while playing, from any thread; the next frame has it. */
#pragma once
enum tm_hud_option {
    TM_HUD_ALL,         /* 0/1  everything at once (F2 in the game)               */
    TM_HUD_MAP,         /* 0/1  the map                                           */
    TM_HUD_HEALTH,      /* 0/1  health and turbo                                  */
    TM_HUD_WEAPONS,     /* 0/1  weapons, special                                  */
    TM_HUD_SCORES,      /* 0/1  scores, clock, energy                             */
    TM_HUD_AIM,         /* 0/1  crosshair, targets                                */
    TM_HUD_NAMES,       /* 0/1  names, arrows and health of the others            */
    TM_HUD_MESSAGES,    /* 0/1  kills, pick-ups and other texts                   */
    TM_HUD_BUTTONS,     /* 0/1  the button to press, on the weapons               */
    TM_HUD_SIZE,        /* 50..150 percent                                        */
    TM_HUD_ALPHA,       /* 10..100 percent                                        */
    TM_HUD_EDGE,        /* 0..25   percent of the picture, inwards from the edges */
    TM_HUD_OPTIONS
};
#ifdef __cplusplus
extern "C" {
#endif
void tm_hud_init(void);                 /* once, before the title runs: reads the settings (the names above) */
int  tm_hud_get(int option);
void tm_hud_set(int option, int value); /* a value out of range goes to the nearest one */
int  tm_hud_changes(void);              /* counts up with every change */
void tm_hud_begin(void* ctx, unsigned function), tm_hud_end(void* ctx);      /* around a function that draws a part (its address) */
#ifdef __cplusplus
}
#endif
