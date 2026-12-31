/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
#pragma once
/* The replay in the world (replay_world.cpp), as replay.cpp and camera.cpp see it. */
#include <cstdint>
#include <string>
struct ReplayPanel;
enum { WORLD_PAUSE = 1, WORLD_SLOWER = 2, WORLD_FASTER = 4, WORLD_NEXT = 8, WORLD_BEFORE = 16, WORLD_FREE = 32, WORLD_CLOSE = 64 };
bool world_kept();                       /* a match is recorded and its results page is open */
bool world_playing();                    /* it is played, or about to be */
bool world_wanted();                     /* about to be: "Battle" has to be chosen */
void world_play(); void world_forget();
bool world_running();                    /* its vehicles are there: loading is done */
bool world_over();                       /* the last recorded moment has passed; the title's own results come some seconds later */
bool world_from_file(); std::string world_about(); std::string world_map_name(const std::string& map) /* "suburbs": SUNSPRINGS */;      /* map, result, opponents, time */
bool world_open(const std::wstring& path); bool world_open_bytes(const uint8_t* p, size_t n); std::string world_map(); bool world_opening();      /* a file: true while the menus are gone through */
bool world_setup_right(); void world_go(); const std::string& world_look();      /* the page has the file's choices; the vehicle page is left; mood=<name> or a design's lines with ; */
std::string tm_arena_look();             /* arena.cpp: the same words for the match that runs */
void world_save(const char* map, const char* result, int kills, int deaths);
void world_ask(int what);
void world_panel(ReplayPanel& p);
void world_pad(uint16_t* button, bool record);      /* the player's controller: kept while it is recorded, given back while it is played */
bool world_camera(const double look[4], double turn_x, double turn_y, double dt, uint32_t cam, double place[4][3], bool& cut);
