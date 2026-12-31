/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Which vehicles a match may have, and what each opponent drives: match_cars.cpp. */
#pragma once
#include <cstdint>
struct ppu_context;
bool tm_match_car_allowed(uint32_t number);
void tm_match_car_written(ppu_context* ctx, uint32_t player);
void tm_match_car_loaded(ppu_context* ctx, uint32_t player);
void tm_match_cars_accept(uint32_t page);
void tm_match_cars_default(ppu_context* ctx, uint32_t page);
bool tm_match_cars_hint(ppu_context* ctx, uint32_t page);
void tm_match_cars_frame(uint32_t menu, const char* page);
void tm_match_cars_list(ppu_context* ctx);
void tm_room_car_gone(ppu_context* ctx, uint32_t page, int was);
bool tm_extra_on(uint32_t number);      /* dlc.cpp: this vehicle of the extra content is switched on (others: yes) */
