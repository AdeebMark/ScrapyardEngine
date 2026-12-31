/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Any number of frames a second, at the pace of 30. The title looks at its clocks once a frame: at the PS3's 30 frames
 * a pause of 0.12 s between two shots therefore lasted 4 whole frames, 0.133 s, and with shorter frames it ends earlier.
 * Other code takes a share of the way to a target, or a fixed step, once a frame: twice as much in a second at 60.
 * Put into the lifted code by tools/rate_fix.py. TM_RATE_FIX=0 = as it was. */
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
int tm_fps_mode(void);                  /* TM_FPS: 30, 60, or 0 = no limit (or one that the renderer holds, RSX_FPS_LIMIT) */
void tm_rate_frame(void);               /* 0x4DF08C: the frame's length is known and about to be used: evened out */
void tm_rate_clock(void);               /* after the title's frame clock has run */
double tm_rate_moment(double when, uint32_t at);  /* "may shoot again at", about to be stored at `at`: a whole number of 1/30 s from now */
double tm_rate_pause(double seconds, uint32_t at);/* the same for a pause that is counted down frame by frame */
double tm_rate_share(double share);     /* a share of the way (or of a speed) that is taken once a frame: for this frame's length */
double tm_rate_keep(double part);       /* the part of a value that is kept each frame */
double tm_rate_step(double step);       /* a fixed step each frame */
uint64_t tm_rate_count(uint64_t v, int by); /* a whole number that was just changed by `by`, once a frame: only once in 1/30 s */
void tm_rate_way(void* vr);              /* a vector register: a way for each frame, made this frame's part of it */
void tm_rate_push(void* share, void* push);     /* speed = share * speed + push, worked out once a frame */
void tm_rate_vshare(void* vr);           /* the same for a share that all four parts of a vector register hold */
double tm_rate_follow(double share);     /* a share of the way to a moving car: for the step the physics took in this frame */
void tm_rate_vfollow(void* vr);          /* the same in all four parts of a vector register */
struct ppu_context;
void tm_rate_ground(struct ppu_context* ctx); /* 0x8E218: a car near the ground loses speed away from it */
unsigned long long tm_rate_fall(unsigned long long less); /* how much weaker the vibration gets in this frame */
void tm_rate_pad(struct ppu_context* ctx);  /* 0x5AFFA4: a controller's buttons of this frame, kept with the frame's length */
int  tm_rate_skip(void);                  /* 1 = not in this frame: a block that belongs in one frame of each 1/30 s */
int  tm_rate_twice(struct ppu_context* ctx); /* 0x5B0150: is this button pressed twice in a row; 1 = answered here, in r3 */
unsigned long long tm_rate_code(unsigned long long ended, unsigned long long still, unsigned long long at); /* the secret codes: time between two presses */
void tm_rate_over60(struct ppu_context* ctx); /* 0x62D950: a smoothing that the title made right for any rate up to 60 only */
void tm_rate_inl60(const double* frame, double* share, double* step);  /* the same smoothing where the compiler wrote it out in place */
void tm_rate_turn(const double* frame, double* share, double* step, double* now);  /* how far a car turns in a frame (car + 0x29CC) */
double tm_rate_press(double add);        /* what one press of a button adds, in which the frame's length counts twice */
double tm_rate_wander(double factor);    /* a value is multiplied by a random factor near 1 once a frame */
uint64_t tm_rate_script(uint64_t sum, uint64_t vm, uint64_t sp); /* 0x3552CC: an addition in a script of the game; its counters of pictures go on once in 1/30 s */
void tm_rate_rise(struct ppu_context* ctx); /* 0x13BCA0: a damage number goes up by 4 once in 1/30 s; where it is drawn in between */
double tm_rate_real(double seconds);     /* the physics: this frame's real length ... */
double tm_rate_even(double seconds);     /* ... and the step it takes: just that, not smoothed by the title */
#ifdef __cplusplus
}
#endif
