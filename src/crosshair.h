/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* A crosshair of the player's own in place of the title's: src/crosshair.cpp. */
#pragma once
#include <string>
#include <vector>
namespace crosshair { struct Design; }
bool tm_crosshair_design(const std::string& name, crosshair::Design* d);      /* false: there is none of that name */
std::vector<std::string> tm_crosshair_names(void);      /* the ready-made ones and the files */
void tm_crosshair_set(const char* name);                /* "" = the title's own; any thread */
void tm_crosshair_size(int percent);
void tm_crosshair_init(void);
void tm_crosshair_place(unsigned object, unsigned view);      /* the title places one of its own; the title's thread */
bool tm_crosshair_takes(unsigned object, unsigned view);                             /* ours is drawn instead of this one */
unsigned tm_crosshair_mark(void);                       /* goes into the HUD's marks: which place belongs to this frame */
