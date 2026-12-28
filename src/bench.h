/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
#pragma once
/* The benchmark (bench.cpp), as replay.cpp, replay_world.cpp and camera.cpp see it. */
#include <string>
extern "C" int tm_bench_on(void);
bool tm_bench_next();                    /* opens the recording of the next map; false = none is left */
bool tm_bench_more();                    /* there is one after this */
std::string tm_bench_about();            /* "MAP 2 OF 3" */
void tm_bench_stop(const char* why);     /* by the player (Esc), or because it cannot go on: what is known is written, the game ends */
/* Which picture is shown at a moment of a recording: 0 the player's, 1 and 2 from behind others, 3 a flight over the map. */
int bench_part(double t, double length);
constexpr int BENCH_PARTS = 4;
