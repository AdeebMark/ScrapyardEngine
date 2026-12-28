/* What the places of tools/rate_places_calypso_uk.txt call. After tm_rate.h and tm_rate.cpp of Calypso
 * (MIT, Copyright (c) 2026 Calypso contributors: docs/licenses/Calypso-MIT.txt), whose list of places is mostly the work of
 * Simon SAR. Written anew for this program's clock (rate_fix.cpp); the rules are theirs. */
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
double   tm_cal_part(double x);                     /* a step per picture */
double   tm_cal_keep(double x);                     /* what is kept per picture */
double   tm_cal_mix(double x);                      /* a share of the way per picture */
double   tm_cal_over(double x);                     /* a step made of what one picture brought */
void     tm_cal_vector(int rule, void* v);          /* the same for all four parts of a vector: '*' '^' '~' '/' */
uint64_t tm_cal_wait(uint64_t pictures);            /* a number of pictures to wait */
uint64_t tm_cal_number(uint64_t picture);           /* the picture's number: the number of 1/30 s */
int      tm_cal_tick(void);                         /* a new 1/30 s begins with this picture */
uint64_t tm_cal_undo(uint64_t r, int64_t n);        /* n was added: only with a new 1/30 s */
uint64_t tm_cal_tick_r(uint64_t a, uint64_t b);     /* a with a new 1/30 s, else b */
double   tm_cal_tick_f(double a, double b);
double   tm_cal_rest(double sum, double step);      /* a sum has taken a whole picture's step: only its part */
double   tm_cal_since(double seconds);              /* the time since a thing ran that runs with tick */
double   tm_cal_halfway(double sum, double wanted); /* sum = old + wanted, and the title takes half of it */
uint64_t tm_cal_later(uint64_t due, uint64_t now);  /* a task waits for this number of the picture ... */
uint64_t tm_cal_due(uint64_t due);                  /* ... and that is compared */
double   tm_cal_blow(double speed, double enough, uint64_t who);  /* a sound for each hard touch, once in 1/30 s */
void     tm_cal_path(uint64_t path, uint64_t shot); /* the coffin between two places of its way */
void     tm_cal_clock(double part, int on, int tick, double seconds);  /* once a picture, from tm_rate_clock */
#ifdef __cplusplus
}
#endif
