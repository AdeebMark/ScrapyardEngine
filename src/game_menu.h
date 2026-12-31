/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
#pragma once
/* The settings menu in the game (game_menu.cpp): its picture is made by menu_draw in perf_panel.cpp. */
#include <string>
#include <vector>
#include "crosshair_draw.h"
#include "perf_panel.h"
struct MenuRow { std::string name, value; bool less = true, more = true /* there is a value before, behind */, restart = false /* counts from the next start */, waiting = false /* changed, and not in use yet */, action = false; };
struct MenuShape { bool drawn = false /* else the game's own */; crosshair::Design design; };
struct MenuView {
    std::vector<std::string> tabs, buttons; std::vector<MenuRow> rows; int tab = 0, row = 0 /* -1: a button is chosen */, button = 0;
    std::string about, note; double opacity = .9, size = 1; bool full = false, keys = true, xbox = false;
    std::vector<MenuShape> shapes; int shape = -1, shape_first = 0 /* the first line of tiles to be seen */; double shape_k = 1 /* pixels for a length of 1, as in the match */;      /* page CROSSHAIR: under its rows */
};
struct MenuHit { enum { TAB, ROW, LESS, MORE, BUTTON, SHAPE } what; int index, x0, y0, x1, y1; };      /* pixels of the picture */
constexpr int MENU_ROWS = 11, SHAPES_WIDE = 8, SHAPES_HIGH = 4;
PerfPicture menu_draw(const MenuView& v, int screen_w, int screen_h, std::vector<MenuHit>* hits);
extern "C" {
void tm_game_menu_boot(void);          /* first thing in main(): the environment as it came, and the wait for the copy that started this one */
void tm_game_menu_init(void);          /* after every other user of the window's and the controller's hooks */
int  tm_game_menu_open(void);
void tm_game_menu_show(void);
}
