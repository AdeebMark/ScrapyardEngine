/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
#pragma once
/* As the processor does them (the compiler puts one instruction in place of each); only exp2f is a function of the engine. */
#ifdef __cplusplus
extern "C" {
#endif
float tm_code_exp2f(float);
double sqrt(double); float sqrtf(float);
double fabs(double); float fabsf(float);
double floor(double); float floorf(float);
double ceil(double); float ceilf(float);
double trunc(double); float truncf(float);
double rint(double); float rintf(float);
double nearbyint(double); float nearbyintf(float);
double log2(double); float log2f(float);
double fma(double, double, double); float fmaf(float, float, float); double copysign(double, double); float copysignf(float, float); double ldexp(double, int); float ldexpf(float, int); double frexp(double, int*); float frexpf(float, int*); double pow(double, double); float powf(float, float); double exp2(double);
#ifdef __cplusplus
}
#endif
#define exp2f(x) tm_code_exp2f(x)
#define signbit(x) __builtin_signbit(x)
#define isnan(x) __builtin_isnan(x)
#define isinf(x) __builtin_isinf(x)
#define isfinite(x) __builtin_isfinite(x)
#define INFINITY __builtin_inff()
#define NAN __builtin_nanf("")
#define HUGE_VAL __builtin_inf()
#define HUGE_VALF __builtin_inff()
