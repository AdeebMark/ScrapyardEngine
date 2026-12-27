/* From Calypso (github.com/TheEvilMF/Calypso, src/twistedmetal/src/../ps3recomp/libs/video/rsx_live_draw.h), MIT, (c) 2026 Calypso contributors; its addresses and
 * object fields are the US release's with update 1.06, here they are the UK release's (BCES01400 v01.01). No game data in here. */
#pragma once
/* What the renderer draws for the new cars. Until it can, newcars_draw.cpp answers 0 and the hooks draw with the program's own particles. */
#include <stdint.h>
extern "C" {
/* A tornado as a body of dust in the title's scene (rsx_storm.h), worked out by the title's hooks for each of its frames. Feet, z up, seconds. */
typedef struct rsx_storm {
    float foot[3], seed;                /* the middle of its foot, on the ground; 0..1: its own pattern */
    float high, narrow, wide, skirt;    /* its height; its radius at the foot, on top, and of the dust on the ground */
    float lean[2], wind, turn;          /* how far off its top is; how far its middle winds; turns a second */
    float age, up, gone, thick;         /* since it began; 0..1: how much of it stands, how much of it has come apart; how dense */
    float speed[2], burst, ended;       /* over the ground, a second; 1 -> 0: it has just caught or thrown somebody; since it ended (its pieces come down) */
    float flash[2][4];                  /* lightning inside: where, how bright (0 none) */
    float bolt[2];                      /* a number for the way of each flash, a new one for a new flash */
    float path[16][4];                  /* where it went, the newest first: a place, how fresh 1 -> 0 */
    float hill[2];                      /* how steeply the ground rises under it, feet a foot, in x and in y */
    float lit[2];                       /* 0..1: how much of the sunlight reaches it between the houses, its foot and its top */
    float car[3];                       /* the middle of the car it belongs to: whoever drives that one sees it through the dust, and the funnel before him */
} rsx_storm;
#define RSX_STORMS 6
void rsx_live_draw_storms_prepare(void);             /* one may come: its pipelines are made on a thread of their own */
int  rsx_live_draw_storms(uint32_t frame, const rsx_storm* s, int n);      /* all storms of the title's frame with that number (0x0190FD04 while it is worked out). 1: they are drawn; 0: they cannot be, the hooks draw them with particles */
/* The skull with two horns that the Dragula shoots, its lightning, whom it holds, its end; and the jet of the car's turbine (rsx_skull.h). Feet, z up, seconds. */
typedef struct rsx_skull {
    float at[3], way[3], turn;            /* its middle; the way it flies (length 1); its turn round the upright axis, radians */
    float age, there;                     /* since the shot; 0..1 how much of it is there (it grows out of the front) */
    float jaw;                            /* 0 shut .. 1 wide open */
    float whip[3], whip_on;               /* the far end of the lightning; 0..1 its strength */
    float held[3], held_size, pull;       /* the caught car's middle and size (0 = nobody); 0 = just touched .. 1 = hangs under the skull */
    float boom;                           /* since the explosion, below 0 = not yet */
    uint32_t seed;                        /* one for its whole life */
    float floor, hill[2], held_floor;     /* z of the ground under it; how steeply the ground rises there, feet a foot, in x and in y; z of the ground under the held car */
    float lit;                            /* how much of the sunlight reaches it between the houses, 0..1 */
} rsx_skull;
typedef struct rsx_jet { float at[3], way[3], length, heat, age; uint32_t seed; } rsx_jet;      /* the turbine: the middle of its lens, the way of the fire, how long the jet is, heat 0..1 */
#define RSX_SKULLS 8
#define RSX_JETS 8
void rsx_live_draw_skulls_prepare(void);             /* one may come: its file and pipelines are read and made on a thread of their own */
int  rsx_live_draw_skulls(uint32_t frame, const rsx_skull* s, int n, const rsx_jet* j, int m);      /* all of the title's frame with that number. 1: they are drawn; 0: they cannot be, the hooks draw them with particles */
}
