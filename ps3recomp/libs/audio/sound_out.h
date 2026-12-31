/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* What plays the title's sound on Windows (cellAudio.c is the title's side of it): takes a block of 256 samples out of every port that runs, mixes them for as many
 * loudspeakers as there are, and gives them to the device (sound_device.h). The device sets the pace; without one the clock does, so the title goes on all the same. */
#ifndef SOUND_OUT_H
#define SOUND_OUT_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* What the thread that plays tells the title: `place` writes into its memory which block of a port is next, `gone` comes behind every block. */
typedef struct { void (*place)(uint32_t index_at, uint32_t block); void (*gone)(void); } sound_title;
int      sound_out_start(const sound_title* title);      /* 0: it runs */
void     sound_out_stop(void);
void     sound_port_start(int port, void* ring, uint32_t channels, uint32_t blocks, float level, uint32_t index_at, uint64_t taken);      /* index_at: where the title reads which block is next; taken: blocks played before */
void     sound_port_stop(int port);
uint64_t sound_port_taken(int port);                     /* blocks, all together */
void     sound_ring_clear(void* ring, uint32_t bytes);

/* For the program around the title. Off Windows there is nothing behind these. */
#ifdef _WIN32
void sound_prepare(void);                  /* as early as possible: looks for the loudspeakers, a sleeping headset takes Windows seconds */
void sound_part(const char* name);         /* a new part of the evening ("menus", "match"; a literal): the log sums up the one before, gaps and reserve */
typedef void sound_extra_fn(float* stereo, float* front, unsigned frames);
void sound_extra(sound_extra_fn* add);     /* our own sounds on top: called for every mixed block at 48 kHz; front is the front pair of a larger set of speakers, else NULL. Runs in the thread that plays, so no waiting in it */
#else
typedef void sound_extra_fn(float* stereo, float* front, unsigned frames);
static inline void sound_prepare(void) {}
static inline void sound_part(const char* name) { (void)name; }
static inline void sound_extra(sound_extra_fn* add) { (void)add; }
#endif
#ifdef __cplusplus
}
namespace sound { void say(const char* form, ...); }     /* a line for the log, written by another thread: a busy disk must not hold the sound up */
#endif
#endif
