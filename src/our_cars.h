/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
#pragma once
#include <stdint.h>
struct ppu_context;
bool tm_our_car_page(uint32_t asks);      /* may the page that asks from this address offer them */
bool tm_our_car_open(uint32_t number);              /* a vehicle of ours, its files are there, the extra content is on and it is too: may be chosen, opponents may get it */
bool tm_our_car_here(uint32_t number);              /* the same, also if it alone is switched off: another player or a replay may bring it */
const char* tm_our_car_name(uint32_t number);       /* its name on the screen, or none */
uint32_t tm_our_car_base(uint32_t number);          /* the title's vehicle it is in the match; any other number as it is */
uint32_t tm_our_car_number(uint32_t car);           /* its number for the words on the screen (lifted code asks); a vehicle of the title: its own */
enum { TM_ARM_NONE, TM_ARM_MONKEY, TM_ARM_GHOST, TM_ARM_ARC, TM_ARM_MAN, TM_ARM_ROCKS };
int tm_our_car_arm(uint32_t car);                   /* the special weapon of its own (our_weapons.cpp), or none */
int tm_our_arm_here(void);                          /* the same for this PC's player */
uint32_t tm_our_car_text(uint32_t table, uint32_t id);      /* the name of a vehicle as a text of the title (hle_extra.cpp), 0: not ours */
uint32_t tm_our_car_row(uint32_t car);              /* its row in the tables of driving and suspension (lifted code asks, tools/post_lift.py) */
void tm_our_car_load(ppu_context* ctx, void (*load)(ppu_context*));      /* around VehicleMgr::loadNewVehicle (replay_world.cpp has its hook) */
void tm_with_talons(ppu_context* ctx, void (*f)(ppu_context*));      /* runs f while Talons that are opponents count as opponents too */
void tm_our_cars_frame();                            /* once a frame, any time */
