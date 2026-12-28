/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The runtime entry points a lifted job refers to: enough to link spu_fastloop_test.c. */
#include "spu_context.h"
SPU_THREAD_LOCAL void (*g_spu_trampoline_fn)(spu_context*);
volatile int g_spu_direct = 0;            /* a block ends by naming the next function */
uint8_t g_spu_stack_reset_hint[1024];
void spu_indirect_branch(spu_context* ctx) { (void)ctx; }
void spu_img_restore(spu_context* ctx, int32_t img) { ctx->image_id = img; }
void spu_drain_call(spu_context* ctx, uint32_t pc) { (void)ctx; (void)pc; g_spu_trampoline_fn = 0; }
void spu_stop(spu_context* ctx) { (void)ctx; }
void spu_halt(spu_context* ctx) { (void)ctx; }
u128 spu_rdch(spu_context* ctx, uint32_t ch) { u128 r = {0}; (void)ctx; r._u32[0] = ch; return r; }
uint32_t spu_rchcnt(spu_context* ctx, uint32_t ch) { (void)ctx; (void)ch; return 1; }
void spu_wrch(spu_context* ctx, uint32_t ch, u128 v) { (void)ctx; (void)ch; (void)v; }
void spu_register_function(uint32_t a, void (*fn)(spu_context*)) { (void)a; (void)fn; }
