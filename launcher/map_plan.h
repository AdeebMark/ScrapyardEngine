/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Pictures of a map from above and of its things, drawn from the player's own files for the map page (mapedit.js). They stay on this PC. */
#pragma once
#include <string>
namespace map_plan {
/* Writes <dir>\<map>-ground.jpg, -things.png (from above) and -looks.png (from the side), unless they are there and of these files. JSON text that says where in them everything is. Throws std::runtime_error. */
std::string make(const std::string& usrdir, const std::string& map, const std::string& dir);
/* The game's own drawing of a map with its name on it, as <dir>\<map>-photo.jpg, unless it is there. False: the player's files are not there. */
bool photo(const std::string& usrdir, const std::string& map, const std::string& dir);
}
