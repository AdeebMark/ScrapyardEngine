/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Release selection. The default is the US release (BCUS98106) upstream
 * targets; configure with -DTM_REGION=UK for the UK release (BCES01400 v01.01).
 *
 * TM_ADDR(us, uk) picks a guest address for the release being built. Function
 * symbols need no macro: tools/post_lift.py --region uk renames the lifted UK
 * functions to the US names. tools/region_uk.json records how each UK address
 * was found. A UK value of 0 means "not located": the code using it is a
 * diagnostic that then never fires. */
#pragma once

#if defined(TM_REGION_UK)
#define TM_ADDR(us, uk) (uk)
#else
#define TM_ADDR(us, uk) (us)
#endif

#define TM_TOC             TM_ADDR(0x00F21930u, 0x00F21968u)
#define TM_WORLD_FLAG      TM_ADDR(0x00F3810Cu, 0x00F3819Cu)  /* u8: back to UI vs next world */
#define TM_WORLD_MGR       TM_ADDR(0x00F4A248u, 0x00F4A2C8u)  /* u32: world manager */
#define TM_FN_TO_UI        TM_ADDR(0x0010EC08u, 0x0010ECC8u)
#define TM_FN_NEXT_WORLD   TM_ADDR(0x0010EB0Cu, 0x0010EBCCu)
#define TM_OPD_ATTRACT     TM_ADDR(0x00EFD8A8u, 0x00EFD8B0u)  /* AttractModeScript::create */
#define TM_OPD_SCRIPT      TM_ADDR(0x00F01FC8u, 0x00F01FC8u)  /* loadGame's usual factory */
#define TM_LEVEL_GATE      TM_ADDR(0x01541648u, 0x015416C8u)
#define TM_INTRO_P         TM_ADDR(0x00F42288u, 0x00F42308u)
#define TM_INTRO_Q_OFF     TM_ADDR(0x3AB8u, 0x3ABCu)
#define TM_INTRO_B         TM_ADDR(0x0120AC25u, 0x0120ACA5u)
#define TM_UISTATE_SLOT4   TM_ADDR(0x005CB92Cu, 0x005CC67Cu)
#define TM_UI_VT_LO        0x00CE0000u
#define TM_UI_VT_HI        TM_ADDR(0x00CF2000u, 0x00CF3000u)
#define TM_HEAP_LR_MSPACE  TM_ADDR(0x004DBBCCu, 0x004DC8F4u)
#define TM_HEAP_LR_2       TM_ADDR(0x004DBBD8u, 0x004DC900u)
#define TM_PARTICLE_POOL   TM_ADDR(0x019307A4u, 0x01930824u)
#define TM_PARTICLE_COUNT  TM_ADDR(0x019307D0u, 0x01930850u)
#define TM_CULL_JOB_BIN    TM_ADDR(0x00E3BD80u, 0u)
#define TM_FN_LOADGAME     TM_ADDR(0x0020C26Cu, 0x0020C3DCu)  /* WorldLoader::loadGame */
/* u8 next to TM_INTRO_B: when set, the last legal screen goes straight to the
 * intro instead of opening "Initializing Twisted Metal Online" (UK 0x004753E0).
 * US address assumed from the same +0x80 shift as TM_INTRO_B. */
#define TM_NET_SKIP        TM_ADDR(0x0120AC24u, 0x0120ACA4u)
/* onEnter entry points of the legal/boot screens (UiLegal_1 .. UiLegal_ESRB,
 * havok and HealthWarning included), contiguous in the image. TM_SKIP_INTRO
 * uses the range to recognise them. */
#define TM_LEGAL_ENTER_LO  TM_ADDR(0x00474110u, 0x004747E0u)
#define TM_LEGAL_ENTER_HI  TM_ADDR(0x00475450u, 0x00476110u)
#define TM_LOAD_DONE      TM_ADDR(0x0190FC89u, 0x0190FD09u)  /* u8 set by loadBar::finish */
/* The title's frame pacing (vblank handler UK 0x00677288, user handler
 * 0x00677390): u32 vblank interval a frame waits for, and the timer it is
 * measured with (+0x10 start, +0x18 accumulated, timebase ticks). */
#define TM_PACE_PENDING    TM_ADDR(0u, 0x019306F8u)
#define TM_PACE_TIMER      TM_ADDR(0u, 0x019306D8u)
/* Diagnostics only. UK values assume the +0x80 bss shift seen everywhere else. */
#define TM_BRB_DRV         TM_ADDR(0x01AA8700u, 0x01AA8780u)
#define TM_QUERY_COUNT     TM_ADDR(0x0190E7D8u, 0x0190E858u)
