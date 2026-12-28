/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
#pragma once
/* My Arena's editor in the game (editor.cpp), as camera.cpp, arena.cpp and perf_panel.cpp see it. */
#include <string>
#include <vector>
#include "arena_map.h"
#include "perf_panel.h"
/* What the photo camera sees with: its place, forward, right and up, the tangents of half its view across and upwards. */
struct EditorEye { double at[3], ahead[3], right[3], up[3], across, high; };
/* Keys and buttons of the editor. */
enum EditorAct { ED_TAKE = 1, ED_GROUND = 2, ED_OWN = 4, ED_UNDO = 8, ED_KIND = 16, ED_TYPE_LESS = 32, ED_TYPE_MORE = 64, ED_SAVE = 128, ED_LEAVE = 256 };
bool editor_on(); void editor_open(); void editor_close();
void editor_act(int act);                                       /* from any thread */
/* A frame, on the title's thread. turn and reach: -1 to 1 while held. True: the editor is to be left (saved: the match is to be started again). */
bool editor_frame(const EditorEye& eye, double turn, double reach, double dt, bool front, bool& saved);
/* The buttons that choose Restart in the pause menu, for the controller of the first player; 0 = none now. */
unsigned editor_press();
void editor_loaded();                                           /* a match is loaded */

struct EditorPanel { std::string head, about, note; bool keys = true, xbox = false, held = false; int kind = 0; bool operator==(const EditorPanel&) const = default; };
PerfPicture editor_panel_draw(const EditorPanel& p, int screen_w, int screen_h);      /* perf_panel.cpp */

/* arena.cpp: the design in use and the map that is loaded. False: `why` says what is in the way. */
bool arena_edit_now(std::string& map, std::vector<arena_map::Edit>& all, std::string& name, std::string& why);
/* Writes the changes into the design in use, or into a new one, and uses it from the next load. The design's name, "" when it could not be written. */
std::string arena_edit_save(const std::string& map, const std::vector<arena_map::Edit>& all);
